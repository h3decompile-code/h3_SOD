"""Parity map (docs/parity-plan.md, P1): what h3_game can reach of the original, and how each piece is checked.

Our side: the call graph of callgraph_audit.py's parser over src/h3 and src/app, walked from h3_game's entry
(`main` in src/app/main.cpp). Calls are resolved by name (a name with more than 4 definitions is narrowed to the
caller's file or module), so the walk over-approximates: it is the set a normal game *may* reach. Lambdas handed to
host callbacks are inside their enclosing function, so their calls are followed.

The original's side: every original claimed by a reached function (function level), or by a reached module (module
level), and the direct callees of those originals (the original's call graph, re/match/features_gog.jsonl).

The check each original has:
  logic       a diff test reaches its blocks in the loaded GOG exe (re/coverage/hits.csv.gz: a block and the first
              test that reached it) with a test other than the E2E menu cases
  e2e         only the E2E menu cases (Zz_E2EMenuCase, run by Diff_E2EMenu: the 800 x 600 surface and the whole state
              compared after every step) reach it
  host-record a host-effect record compares its sample / music / video / dialog requests (none exist yet: P2)
  none        no test reaches it (or it has no port of ours)
hits.csv.gz keeps only the first test per block, so `e2e` counts the functions no other test reaches.

Outputs (re/audit/):
  parity_map.csv        one row per reachable original: original, original_eng, name, unit, tier, reach (claimed:
                        ported by a reached function or module; callee: only a callee of one), our_function, file,
                        check, blocks, reached, tests (up to 3), fingerprint (re/audit/fingerprints.csv score: the
                        decomp's constants missing in our port), open_calls (missing_calls rows of this original)
  parity_rows.csv       the missing_calls rows whose original h3_game reaches (the P1 work list): tier, kind, status,
                        rule, original, callee, our function and file, why
  parity_summary.md     counts by decomp unit and by check

Usage:
  python -I tools/scripts/parity_map.py [--root <repo>] [--decomp <homm3-decomp-src>] [--out <dir>]
"""
import argparse
import collections
import csv
import gzip
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import callgraph_audit as ca  # noqa: E402

E2E_TESTS = ('Zz_E2EMenuCase', 'Diff_E2EMenu')
ENTRY = ('src/app/main.cpp', 'main')


def reach_from_entry(src):
    entry = [f for f in src.funcs if f.file == ENTRY[0] and f.qname == ENTRY[1]]
    if not entry:
        raise SystemExit('no entry %s in %s' % (ENTRY[1], ENTRY[0]))
    seen, todo = {}, list(entry)
    while todo:
        fn = todo.pop()
        if id(fn) in seen:
            continue
        seen[id(fn)] = fn
        todo.extend(src.callees(fn))
    return list(seen.values())


NOTICE = [  # (callee name pattern, what the player would notice), first match wins
    (r'waitEndSample|waitSample', 'no wait for the sample: the next step starts before the sound ends (timing)'),
    (r'launchSample|loadPlaySample|playSample|memorySample|getSampleInfo|GetSample|sample::sample',
     'a sample is not played (silence)'),
    (r'stopSample|stopAllSamples|clearMemSample|trimLoopingSounds', 'a sample or a loop keeps playing / is not freed'),
    (r'startMP3|switchAmbientMusic|AIMusic|resumeStream', 'the music does not switch, stop or resume'),
    (r'adjust\w*Volumes', 'a volume change is not applied'),
    (r'video|Bink|Smack|smack', 'a video is not paused, resumed or restarted'),
    (r'pollSound', 'sound streams stall during a long step'),
    (r'fizzle|Fizzle|fade|Fade', 'no fade / fizzle transition'),
    (r'completeDraw|redraw|Redraw|refresh|Refresh|updateScreen|UpdateScreen|draw|Draw|paint|blit', 'a stale picture: '
     'the screen or a panel is not redrawn'),
    (r'Radar|radar', 'the minimap is stale'),
    (r'Locator|locator', 'the hero / town lists are stale'),
    (r'[Cc]ursor|[Pp]ointer|mouse|Mouse|Hover|hover', 'the pointer shape, visibility or hover is wrong'),
    (r'[Rr]ollover|[Hh]elp[Tt]ext|statusbar|StatusBar', 'the status-bar text is missing'),
    (r'[Dd]ialog|[Mm]essage|[Pp]opup|[Mm]sg', 'a message or dialog is not shown'),
    (r'[Bb]utton|[Tt]oggle|[Ii]mage', 'a button or its picture is not updated'),
    (r'[Ww]indow|~|::open|::close|widget|Widget|[Bb]order', 'a window or widget is built, shown or freed differently'),
    (r'send|Send|net|Net|transmit|DPlay', 'network play only: a remote player misses an update'),
]


def triage(r):
    """The P1 columns of a missing row: its block (our module), the path (normal / net / campaign / rmg / editor),
    what the player would notice, and a size (S: wire an existing port; M: a host callback or a port's branch to
    add; L: a callee to port)."""
    f = r['file'].split(':')[0]
    parts = f.split('/')
    if f.startswith('src/app/'):
        block = 'app/' + parts[2].split('.')[0]
    elif len(parts) >= 4:
        stem = parts[-1].split('.')[0]
        for pre in ('object_visit', 'adv_', 'combat_', 'battle_', 'ai_', 'town_', 'hero_', 'net_'):
            if stem.startswith(pre):
                stem = pre.rstrip('_') + '*'
                break
        block = '/'.join(parts[2:-1]) + '/' + stem
    else:
        block = f
    text = ' '.join((f, r['our_function'], r['original_name']))
    if re.search(r'/net/|net_|Net|DPlay|dxplay|CNet|CMP|Chat|chat|transfer', text):
        path = 'net'
    elif re.search(r'campaign|Campaign', text):
        path = 'campaign'
    elif re.search(r'/rmg/|random_generator|t_abstract', text):
        path = 'rmg'
    else:
        path = 'normal'
    notice = ''
    if r['tier'] in (1, 2):
        notice = 'state: %s is not done (a divergence the logic tests see only where they reach it)' % r['callee_name']
    elif r['tier'] == 3:
        notice = 'logic: %s is skipped on this path' % r['callee_name']
    for pat, what in NOTICE:
        if re.search(pat, r['callee_name']):
            if r['tier'] >= 4 or 'network' in what:
                notice = what
            break
    if not notice:
        notice = 'ui: %s is not done' % r['callee_name']
    if r['status'] in ('unported', 'mentioned'):
        size = 'L'
    elif r['tier'] == 5 or r['status'] == 'host':
        size = 'M'
    else:
        size = 'S'
    return {'block': block, 'path': path, 'notice': notice, 'size': size}


def load_blocks(root):
    blocks = collections.defaultdict(list)
    with gzip.open(root + '/re/coverage/gog_blocks.csv.gz', 'rt', encoding='utf-8', newline='') as f:
        for r in csv.DictReader(f):
            blocks[int(r['func'], 16)].append(int(r['start'], 16))
    hits = {}
    with gzip.open(root + '/re/coverage/hits.csv.gz', 'rt', encoding='utf-8', newline='') as f:
        for r in csv.DictReader(f):
            hits[int(r['block'], 16)] = r['test']
    return blocks, hits


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', default=os.path.normpath(os.path.join(HERE, '..', '..')))
    ap.add_argument('--decomp', default=None)
    ap.add_argument('--out', default=None)
    a = ap.parse_args()
    root = a.root.replace('\\', '/')
    decomp = a.decomp
    if decomp is None:
        for cand in (root + '/Reference/homm3-decomp-src', root + '/../../../Reference/homm3-decomp-src'):
            if os.path.isdir(cand):
                decomp = cand
                break
    out = (a.out or root + '/re/audit').replace('\\', '/') + '/'
    orig = ca.Original(root, decomp)
    src = ca.Sources(orig, root, ['src/h3', 'src/app'])
    rows, _, ports, fn_claims, mod_claims = ca.audit(orig, src)

    reached = reach_from_entry(src)
    reached_modules = {f.module for f in reached}
    claimed = {}  # GOG -> (our function, file)
    for f in reached:
        for g in f.claims:
            claimed.setdefault(g, (f.qname, '%s:%d' % (f.file, f.line)))
    for g, mods in mod_claims.items():
        hit = sorted(m for m in mods if m in reached_modules)
        if hit and g not in claimed:
            claimed[g] = ('module ' + hit[0], src.module_where.get((hit[0], g), hit[0]))
    claimed = {g: v for g, v in claimed.items() if not orig.ignored(g)}
    callee_only = {}
    for g in claimed:
        for c in orig.calls.get(g, []):
            if c not in claimed and not orig.ignored(c) and c not in callee_only:
                callee_only[c] = g
    # A callee ported somewhere h3_game does not reach still has a counterpart (the port's home).
    any_port = {}
    for g, fs in fn_claims.items():
        f = fs[0]
        any_port[g] = (f.qname, '%s:%d' % (f.file, f.line))
    for g, mods in mod_claims.items():
        m = sorted(mods)[0]
        any_port.setdefault(g, ('module ' + m, src.module_where.get((m, g), m)))

    blocks, hits = load_blocks(root)
    fp = {}
    p = root + '/re/audit/fingerprints.csv'
    if os.path.exists(p):
        for r in csv.DictReader(open(p, encoding='utf-8')):
            fp[int(r['original'], 16)] = r['score']
    open_calls = collections.Counter(int(r['original'], 16) for r in rows)

    reach_set = set(claimed) | set(callee_only)
    out_rows = []
    for g in sorted(reach_set):
        bl = blocks.get(g, [])
        tests = collections.Counter(hits[b] for b in bl if b in hits)
        nreached = sum(tests.values())
        port = claimed.get(g) or any_port.get(g) or ('', '')
        if not port[0]:
            check = 'none'
        elif any(t not in E2E_TESTS for t in tests):
            check = 'logic'
        elif tests:
            check = 'e2e'
        else:
            check = 'none'
        tr, kind = ca.tier(orig, g)
        out_rows.append({
            'original': ca.hexa(g), 'original_eng': ca.hexa(orig.gog2eng[g]) if g in orig.gog2eng else '',
            'name': orig.label(g), 'unit': orig.unit.get(g, ''), 'tier': '%d %s' % (tr, kind),
            'reach': 'claimed' if g in claimed else 'callee',
            'our_function': port[0], 'file': port[1], 'check': check, 'blocks': len(bl), 'reached': nreached,
            'tests': ' '.join(t for t, _ in tests.most_common(3)), 'fingerprint': fp.get(g, ''),
            'open_calls': open_calls.get(g, 0),
        })
    fields = ['original', 'original_eng', 'name', 'unit', 'tier', 'reach', 'our_function', 'file', 'check', 'blocks',
              'reached', 'tests', 'fingerprint', 'open_calls']
    ca.write_csv(out + 'parity_map.csv', out_rows, fields)

    prow = [r for r in rows if int(r['original'], 16) in claimed]
    base = {}
    p = root + '/re/audit/baseline.csv'
    if os.path.exists(p):
        base = {r['original'] + ' ' + r['callee']: r.get('rule', '') for r in csv.DictReader(open(p, encoding='utf-8'))}
    for r in prow:
        r.update(triage(r))
        r['rule'] = r['rule'] or base.get(r['original'] + ' ' + r['callee'], '') or 'later'
    # The P1 work list: sound/video, UI, init and state writes, and logic calls the port does not reach.
    prow = [r for r in prow if r['tier'] in (1, 2, 4, 5) or (r['tier'] == 3 and r['status'] in ('unreached', 'mentioned',
                                                                                                 'unported'))]
    prow.sort(key=lambda r: (r['path'] != 'normal', r['block'], -int(r['tier'] == 5), r['tier'], r['status'],
                             r['file'], r['original'], r['callee']))
    ca.write_csv(out + 'parity_rows.csv', prow, ['block', 'path', 'tier', 'kind', 'status', 'rule', 'our_function',
                                                 'file', 'original', 'original_name', 'callee', 'callee_name',
                                                 'notice', 'size', 'why'])

    by_unit = collections.defaultdict(collections.Counter)
    for r in out_rows:
        u = r['unit'] or '(no decomp unit)'
        by_unit[u][r['check']] += 1
        by_unit[u]['total'] += 1
        if r['our_function'] == '':
            by_unit[u]['unported'] += 1
    rows_unit = collections.defaultdict(collections.Counter)
    for r in prow:
        u = orig.unit.get(int(r['original'], 16), '') or '(no decomp unit)'
        rows_unit[u]['t%s' % r['tier']] += 1
    with open(out + 'parity_summary.md', 'w', encoding='utf-8', newline='\n') as f:
        f.write('# Parity map summary\n\nGenerated by `tools/scripts/parity_map.py` (docs/parity-plan.md, P1); '
                'the triage is in `re/notes/parity-p1.md`.\n\n')
        f.write('- our functions h3_game may reach (from `main`, by name): %d of %d\n' % (len(reached), len(src.funcs)))
        f.write('- originals reachable: %d (ported by a reached function or module: %d; only a callee of one: %d)\n'
                % (len(out_rows), len(claimed), len(callee_only)))
        tot = collections.Counter(r['check'] for r in out_rows)
        f.write('- checks: logic %d, e2e only %d, host-record %d, none %d\n' % (
            tot['logic'], tot['e2e'], tot['host-record'], tot['none']))
        f.write('- open missing-call rows of reachable originals: %d (by tier: %s)\n\n' % (
            len(prow), ', '.join('%d: %d' % (k, v) for k, v in sorted(collections.Counter(
                r['tier'] for r in prow).items()))))
        f.write('| decomp unit | originals | logic | e2e only | host-record | none | no port | open rows t1-t6 |\n'
                '|---|---:|---:|---:|---:|---:|---:|---|\n')
        for u in sorted(by_unit, key=lambda k: -by_unit[k]['total']):
            c, rc = by_unit[u], rows_unit[u]
            f.write('| %s | %d | %d | %d | %d | %d | %d | %s |\n' % (
                u, c['total'], c['logic'], c['e2e'], c['host-record'], c['none'], c['unported'],
                ' '.join(str(rc['t%d' % t]) for t in range(1, 7))))
        f.write('\n## Work-list rows by block (`parity_rows.csv`)\n\nTiers 1, 2, 4 and 5 in full, tier 3 where the '
                'port does not reach the callee (`unreached`, `mentioned`, `unported`); `near` rows (the port reaches '
                'the module, not the function) are counted apart. Size: S wire an existing port, M a host callback '
                'or a branch to add, L a callee to port.\n\n')
        f.write('| block | path | rows | t5 sound | t4 ui | t1-2 state | t3 logic | near | strict / reach | S / M / L |\n'
                '|---|---|---:|---:|---:|---:|---:|---:|---|---|\n')
        blk = collections.defaultdict(collections.Counter)
        for r in prow:
            c = blk[(r['block'], r['path'])]
            c['rows'] += 1
            c['t%d' % r['tier']] += 1
            c['near'] += r['status'] == 'near'
            c[r['rule'] or 'old'] += 1
            c[r['size']] += 1
        for (b, p), c in sorted(blk.items(), key=lambda kv: (kv[0][1] != 'normal', -kv[1]['t5'], -kv[1]['rows'])):
            f.write('| %s | %s | %d | %d | %d | %d | %d | %d | %d / %d | %d / %d / %d |\n' % (
                b, p, c['rows'], c['t5'], c['t4'], c['t1'] + c['t2'], c['t3'], c['near'], c['strict'], c['reach'],
                c['S'], c['M'], c['L']))
    print('reached functions %d; reachable originals %d (claimed %d, callees %d); checks %s; open rows %d' % (
        len(reached), len(out_rows), len(claimed), len(callee_only), dict(tot), len(prow)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
