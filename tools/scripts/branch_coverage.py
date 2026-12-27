"""Branch coverage of the original's ported functions (the verification block, docs/status.md).

The diff tests run the image's functions next to ours; this tool tells which basic blocks of the original functions we
claim to port no test ever reaches, so every branch of the original (including the rare values) gets a test case or a
written reason.

Data (re/coverage/, committed, gzip):
  gog_blocks.csv.gz   every basic block of the GOG exe's functions (Ghidra SimpleBlockModel, ExportBasicBlocks.java):
                      func,start,size,flow,ins,calls  (hex without 0x; calls: the block's call targets; flow: C conditional jump, J jump, X switch, R return,
                      F fall-through)
  gog_cmps.csv.gz     the functions' comparisons with a constant (layer 2, boundary values): func,addr,mnem,op,imm,bits
  hits.csv.gz         the blocks the diff tests reached (merged H3_COVERAGE outputs): block,test (the first test),
                      compared (1: a case compared it without a refusal of ours; 0: reached only in cases ours
                      refused; empty: the run did not say, an H3_COVERAGE file without the column)
  test_refusals.csv.gz per test, from the coverage runs' logs (`refusals`): test,refused (the refusal counts its stand
                      printed, summed),log. The stand-in for `compared` where the harness's value is missing, and the
                      check of a `compared` 1 outside the combat tests (refusals there are not all noted).

Outputs (re/audit/):
  branch_gaps.csv     one row per block of a ported function that no test reaches: func,name,tier,block,size,flow,
                      calls (what the block calls),reason,note. reason: open (not triaged yet), test (a case is planned or being written), dead
                      (no path of the exe reaches it), unreachable (no game state the exe can hold reaches it), crash
                      (the original crashes or reads unknown memory there: a refusal of ours), host (the stand's host
                      replaces it: drawing, sound, input, files, network), eh (exception unwinding), error (an error
                      path: a C++ throw, a fatal error, out of memory, a pure call), visible (a branch only the visible
                      game takes inside a logic function: a message, a sound, an animation; the hidden-game tests cannot
                      reach it, the visible stands must)
  branch_coverage.md  the summary: per tier and per function.
Input (re/audit/, by hand):
  branch_triage.csv   func,from,to,reason,note: a reason for the blocks of a function in [from, to] (both empty: the whole
                      function). Applied to rows that are open or auto-tagged; a row edited in branch_gaps.csv wins.

Strict coverage (docs/parity-plan.md P4 item 2): a block counts as covered only when a test compared it without a
refusal of ours, and the `host` / `visible` reasons are tags, not exemptions: those blocks are open work for the twin
play (P2) and the host-effect records. The report's "Strict coverage" section gives both measures.

Usage:
  python -I tools/scripts/branch_coverage.py import <ghidra blocks.csv> <ghidra cmps.csv>
  python -I tools/scripts/branch_coverage.py starts            # build/coverage/gog_block_starts.txt for h3_difftest
  python -I tools/scripts/branch_coverage.py hits <run.csv>... [--replace]   # merge H3_COVERAGE outputs
  python -I tools/scripts/branch_coverage.py refusals <run log>... # per-test refusals from the runs' stdout logs
  python -I tools/scripts/branch_coverage.py report            # rewrite branch_gaps.csv (keeps reasons) and the summary
  python -I tools/scripts/branch_coverage.py boundary          # tests/difftest/boundary_values.inc (layer 2)
  python -I tools/scripts/branch_coverage.py --check [--ports <ports.csv>]  # fails on a gap of a ported function
                                                               # not in the list (ctest audit_branches)
Run a coverage pass: tools/scripts/run_coverage.ps1 (the sampled suite, or H3_FULL) then `hits` and `report`.
"""
import collections
import re
import csv
import gzip
import io
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..')).replace('\\', '/')
COV = ROOT + '/re/coverage/'
AUDIT = ROOT + '/re/audit/'
REASONS = ('open', 'test', 'dead', 'unreachable', 'crash', 'error', 'host', 'eh', 'visible')
# Automatic first triage of an `open` row by what the block calls (the note says `auto:`; a person may change it).
AUTO = [
    ('error', re.compile(r'(CxxThrowException|_amsg_exit|^_?abort$|^_?exit$|FatalError|fatalError|'
                         r'MessageBoxA|ErrorDialog|errorDialog|outOfMemory|OutOfMemory|_purecall)')),
    ('visible', re.compile(r'(Sample|sample|Sound|sound|MP3|mp3|Music|music|Video|video|Bink|bink|Smack|smack|'
                           r'DirectDraw|DirectSound|Blit|blit|Redraw|redraw|Draw|draw|Refresh|refresh|'
                           r'updateScreen|UpdateScreen|setCursor|SetCursor|Paint|paint|'
                           r'^net|::net|Net[A-Z]|transmit|Transmit|send[A-Z]|Send[A-Z]|DPlay|dplay|'
                           r'combatMessage|formatString|basic_string|operator_delete|operator_new|spellEffect|'
                           r'Message|message|Dialog|dialog|Window|window|Animat|animat|Cursor|cursor|delay|Delay|'
                           r'getArmyName|getName|showMass|playAnim|Wait|wait|Flash|flash|Quick|quick)')),
]
GAP_FIELDS = ['func', 'name', 'tier', 'block', 'size', 'flow', 'calls', 'reason', 'note']


def h(v):
    return '0x%08x' % v


def read_gz(name):
    with gzip.open(COV + name, 'rt', encoding='utf-8', newline='') as f:
        return list(csv.DictReader(f))


def write_gz(name, fields, rows):
    buf = io.StringIO()
    w = csv.writer(buf, lineterminator='\n')
    w.writerow(fields)
    w.writerows(rows)
    os.makedirs(COV, exist_ok=True)
    # mtime 0: the same content gives the same bytes (no spurious git changes)
    with open(COV + name, 'wb') as raw, gzip.GzipFile(fileobj=raw, mode='wb', mtime=0, filename='') as g:
        g.write(buf.getvalue().encode('utf-8'))


def cmd_import(blocks_csv, cmps_csv):
    rows = []
    for r in csv.DictReader(open(blocks_csv, encoding='utf-8')):
        s, e = int(r['start'], 16), int(r['end'], 16)
        rows.append((int(r['func'], 16), s, e - s, r['flow'], int(r['ins']), r.get('calls', '')))
    rows.sort()
    write_gz('gog_blocks.csv.gz', ['func', 'start', 'size', 'flow', 'ins', 'calls'],
             [('%x' % f, '%x' % s, '%x' % n, fl, i, c) for f, s, n, fl, i, c in rows])
    cm = []
    for r in csv.DictReader(open(cmps_csv, encoding='utf-8')):
        cm.append((int(r['func'], 16), int(r['addr'], 16), r['mnem'], r['op'], int(r['imm']), int(r['bits'])))
    cm.sort()
    write_gz('gog_cmps.csv.gz', ['func', 'addr', 'mnem', 'op', 'imm', 'bits'],
             [('%x' % f, '%x' % a, m, o, i, b) for f, a, m, o, i, b in cm])
    print('blocks %d (functions %d), comparisons %d' % (len(rows), len({r[0] for r in rows}), len(cm)))
    cmd_starts()


def load_blocks():
    """{func: [(start, size, flow, ins, calls)]}"""
    out = collections.defaultdict(list)
    for r in read_gz('gog_blocks.csv.gz'):
        out[int(r['func'], 16)].append((int(r['start'], 16), int(r['size'], 16), r['flow'], int(r['ins']),
                                        r.get('calls') or ''))
    return out


def cmd_starts():
    starts = sorted({b[0] for bl in load_blocks().values() for b in bl})
    os.makedirs(ROOT + '/build/coverage', exist_ok=True)
    with open(ROOT + '/build/coverage/gog_block_starts.txt', 'w', newline='\n') as f:
        f.write(''.join('%x\n' % a for a in starts))
    print('build/coverage/gog_block_starts.txt: %d block starts' % len(starts))


def load_hits():
    if not os.path.exists(COV + 'hits.csv.gz'):
        return {}
    return {int(r['block'], 16): r['test'] for r in read_gz('hits.csv.gz')}


def load_compared():
    """{block: '1' | '0' | ''} from hits.csv.gz's `compared` column ('' everywhere for an older file)."""
    if not os.path.exists(COV + 'hits.csv.gz'):
        return {}
    return {int(r['block'], 16): r.get('compared') or '' for r in read_gz('hits.csv.gz')}


def cmd_hits(paths, replace):
    hits = {} if replace else load_hits()
    compared = {} if replace else load_compared()
    disarmed = set()
    for p in paths:
        for r in csv.DictReader(open(p, encoding='utf-8')):
            a = int(r['block'], 16)
            if r['test'] == '!disarmed':
                disarmed.add(a)
                continue
            c = r.get('compared') or ''
            # Compared once is enough (its test is then the one that compared it); a refused hit only fills an unknown.
            if c == '1' and compared.get(a, '') != '1':
                hits[a] = r['test']
            hits.setdefault(a, r['test'])
            if c == '1' or (c == '0' and compared.get(a, '') == ''):
                compared[a] = c
    write_gz('hits.csv.gz', ['block', 'test', 'compared'],
             sorted(('%x' % a, t, compared.get(a, '')) for a, t in hits.items()))
    print('hits: %d blocks reached (%d disarmed, not reached before the disarm)' % (len(hits), len(disarmed - set(hits))))


# A stand's refusal counts in its stdout: `refused 12`, `12 refused`, `3 not reproduced`, `refused: why: 4`,
# `refused at file.cpp:120: 4`, `(refused at the end 2)`. A line naming a refusal without a number counts as one.
REFUSAL_LINE = re.compile(r'refus|not reproduced', re.I)
REFUSAL_COUNTS = [re.compile(r'(\d+)\s+(?:refused|not reproduced|refusals?)\b', re.I),
                  re.compile(r'\brefused(?:\s+(?:at the end|by op))?\s+(\d+)', re.I),
                  re.compile(r'\brefused\b[^,;()]*:\s*(\d+)\s*$', re.I)]


def refusal_count(line):
    nums = [int(m.group(1)) for rx in REFUSAL_COUNTS for m in rx.finditer(line)]
    return sum(nums) if nums else 1


def load_test_refusals():
    p = COV + 'test_refusals.csv.gz'
    return {r['test']: int(r['refused']) for r in read_gz('test_refusals.csv.gz')} if os.path.exists(p) else {}


def cmd_refusals(paths):
    """Per test, the refusals its stand printed, from coverage-run logs; the newest log of a test wins."""
    per = {}
    for p in sorted(paths, key=os.path.getmtime):
        cur, got = None, {}
        for line in open(p, encoding='utf-8', errors='replace'):
            m = re.match(r'^\[ RUN\s*\] (\S+)', line)
            if m:
                cur = m.group(1)
                got[cur] = got.get(cur, 0)
                continue
            if cur and REFUSAL_LINE.search(line) and not line.startswith('['):
                got[cur] += refusal_count(line)
        for t, n in got.items():
            per[t] = (n, os.path.basename(p))
    write_gz('test_refusals.csv.gz', ['test', 'refused', 'log'], sorted((t, n, lg) for t, (n, lg) in per.items()))
    print('test_refusals: %d tests, %d with refusals' % (len(per), sum(1 for n, _ in per.values() if n)))


PORTS = AUDIT + 'ports.csv'


def ported():
    """{gog: (name, level, our_function, file)} from the call-graph audit's ports.csv.

    A row with `claims` 0 (a same-named function the audit's virtual-override expansion added) never decides the
    tier while a claiming row exists: valueOfTown (AI logic, Eval::Town) was filed under ui through ScreenWorld::Town
    and TownManager::Town."""
    out, claimed = {}, set()
    for r in csv.DictReader(open(PORTS, encoding='utf-8')):
        g = int(r['original'], 16)
        claims = r.get('claims', '1') != '0'
        if g in claimed and not claims:
            continue
        if g not in out or r['level'] == 'function':
            out[g] = (r['original_name'], r['level'], r['our_function'], r['file'])
            if claims:
                claimed.add(g)
    return out


def tier_of(name, file):
    """The call-graph audit's tiers, simplified: logic first."""
    sys.path.insert(0, HERE)
    import callgraph_audit as ca
    n = name or ''
    if ca.NET_NAME.search(n) or '/net' in file:
        return 'net/debug'
    if ca.SOUND_NAME.search(n) or '/sound' in file or '/video' in file:
        return 'sound/video'
    if file.startswith('src/h3/ui/') or file.startswith('src/app/') or ca.UI_NAME.search(n.split('::')[-1]):
        return 'ui'
    return 'logic'


_NAMES = None


def callee_names(calls):
    """A block's call targets by name (homm3-decomp / Ghidra names; imports as they are)."""
    global _NAMES
    if _NAMES is None:
        sys.path.insert(0, HERE)
        import callgraph_audit as ca
        decomp = None
        for cand in (ROOT + '/Reference/homm3-decomp-src', ROOT + '/../../../Reference/homm3-decomp-src'):
            if os.path.isdir(cand):
                decomp = cand
                break
        _NAMES = ca.Original(ROOT, decomp)
    out = []
    for c in calls.split():
        if all(ch in '0123456789abcdef' for ch in c):
            out.append(_NAMES.label(int(c, 16)) or c)
        else:
            out.append(c)
    return ' '.join(out)


def gaps(blocks, hits, ports, names=False):
    rows = []
    for g, (name, level, who, file) in sorted(ports.items()):
        tr = tier_of(name, file)
        for s, n, fl, ins, calls in blocks.get(g, []):
            if s not in hits:
                rows.append({'func': h(g), 'name': name, 'tier': tr, 'block': h(s), 'size': n, 'flow': fl,
                             'calls': callee_names(calls) if names else calls})
    return rows


def load_gap_list():
    p = AUDIT + 'branch_gaps.csv'
    if not os.path.exists(p):
        return {}
    return {(r['func'], r['block']): r for r in csv.DictReader(open(p, encoding='utf-8'))}


def load_triage():
    """{func: [(from, to, reason, note)]} from re/audit/branch_triage.csv."""
    out = collections.defaultdict(list)
    p = AUDIT + 'branch_triage.csv'
    if os.path.exists(p):
        for r in csv.DictReader(open(p, encoding='utf-8')):
            lo = int(r['from'], 16) if r['from'] else 0
            hi = int(r['to'], 16) if r['to'] else 0xffffffff
            out[int(r['func'], 16)].append((lo, hi, r['reason'], r['note']))
    return out


def triage_for(triage, row):
    b = int(row['block'], 16)
    # The narrowest range holding the block wins (a one-block row overrides a range of the function).
    best = None
    for lo, hi, reason, note in triage.get(int(row['func'], 16), []):
        if lo <= b <= hi and (best is None or hi - lo < best[0]):
            best = (hi - lo, reason, note)
    return best[1:] if best else None


def auto_regions(rows):
    """A run of adjacent not-reached blocks of one function is usually one branch's body. When its calls are all of one
    automatic kind (and at least one block calls), its blocks without calls (the conditions and string clean-ups in
    between) get that reason too."""
    by_fn = collections.defaultdict(list)
    for r in rows:
        by_fn[r['func']].append(r)
    for fn_rows in by_fn.values():
        fn_rows.sort(key=lambda r: int(r['block'], 16))
        run = []
        for r in fn_rows + [None]:
            if r is not None and run and int(run[-1]['block'], 16) + int(run[-1]['size']) == int(r['block'], 16):
                run.append(r)
                continue
            if run:
                kinds = {x['reason'] for x in run if x['calls']}
                if len(kinds) == 1 and next(iter(kinds)) in ('visible', 'error') and \
                        all(x['note'].startswith('auto:') for x in run if x['calls']):
                    kind = next(iter(kinds))
                    for x in run:
                        if not x['calls'] and x['reason'] == 'open':
                            x['reason'], x['note'] = kind, 'auto: in a %s region' % kind
            run = [r] if r is not None else []


def cmd_report():
    blocks, hits, ports = load_blocks(), load_hits(), ported()
    old = load_gap_list()
    triage = load_triage()
    rows = gaps(blocks, hits, ports, names=True)
    for r in rows:
        o = old.get((r['func'], r['block']))
        r['reason'] = o['reason'] if o else 'open'
        r['note'] = o['note'] if o else ''
        if r['note'].startswith('auto:'):
            r['reason'], r['note'] = 'open', ''  # automatic tags are recomputed every time
        tri = triage_for(triage, r)
        if tri and r['reason'] == 'open':
            r['reason'], r['note'] = tri
        elif r['reason'] == 'open' and r['tier'] == 'logic' and r['calls']:
            # Only when every call of the block is such a call: a branch that also does logic stays open.
            for reason, rx in AUTO:
                if all(rx.search(c) for c in r['calls'].split()):
                    r['reason'], r['note'] = reason, 'auto: ' + r['calls'][:80]
                    break
    auto_regions(rows)
    order = {'logic': 0, 'ui': 1, 'sound/video': 2, 'net/debug': 3}
    rows.sort(key=lambda r: (order[r['tier']], r['func'], r['block']))
    with open(AUDIT + 'branch_gaps.csv', 'w', newline='', encoding='utf-8') as f:
        w = csv.DictWriter(f, GAP_FIELDS, lineterminator='\n')
        w.writeheader()
        w.writerows(rows)
    write_summary(blocks, hits, ports, rows)
    print('branch_gaps.csv: %d blocks not reached in %d ported functions' % (len(rows), len({r['func'] for r in rows})))


def write_summary(blocks, hits, ports, rows):
    per = collections.defaultdict(lambda: [0, 0, 0])  # tier: functions, blocks, reached
    perfn = []
    nob = 0
    for g, (name, level, who, file) in ports.items():
        bl = blocks.get(g)
        if not bl:
            nob += 1
            continue
        tr = tier_of(name, file)
        reached = sum(1 for b in bl if b[0] in hits)
        per[tr][0] += 1
        per[tr][1] += len(bl)
        per[tr][2] += reached
        perfn.append((tr, len(bl) - reached, len(bl), g, name, who))
    reasons = collections.Counter((r['tier'], r['reason']) for r in rows)
    with open(AUDIT + 'branch_coverage.md', 'w', encoding='utf-8', newline='\n') as f:
        f.write('# Branch coverage of the ported functions\n\n')
        f.write('Generated by `tools/scripts/branch_coverage.py report` from `re/coverage/hits.csv.gz` (the blocks the '
                'diff tests reach in the loaded GOG exe, H3_COVERAGE) and `re/audit/ports.csv`. The gaps are in '
                '`re/audit/branch_gaps.csv`; reasons are explained in the script.\n\n')
        tf, tb, th = (sum(v[i] for v in per.values()) for i in range(3))
        f.write('All ported functions with blocks: %d (%d without a Ghidra function); blocks %d, reached %d (%.1f%%).\n\n'
                % (tf, nob, tb, th, 100.0 * th / max(tb, 1)))
        f.write('| tier | functions | blocks | reached | % | not reached |\n|---|---:|---:|---:|---:|---:|\n')
        for t in ('logic', 'ui', 'sound/video', 'net/debug'):
            fn, b, r = per[t]
            f.write('| %s | %d | %d | %d | %.1f | %d |\n' % (t, fn, b, r, 100.0 * r / max(b, 1), b - r))
        strict_section(f, blocks, hits, ports, rows)
        f.write('\n## Gaps by reason\n\n| tier | reason | blocks |\n|---|---|---:|\n')
        for (t, rs), n in sorted(reasons.items()):
            f.write('| %s | %s | %d |\n' % (t, rs, n))
        f.write('\n## Functions never reached (logic)\n\n')
        never = sorted((x for x in perfn if x[0] == 'logic' and x[1] == x[2]), key=lambda x: -x[2])
        f.write('%d functions; the largest:\n\n| original | name | blocks | our function |\n|---|---|---:|---|\n'
                % len(never))
        for t, miss, n, g, name, who in never[:60]:
            f.write('| %s | %s | %d | %s |\n' % (h(g), name, n, who))
        f.write('\n## Partly reached logic functions, most blocks missing first\n\n'
                '| original | name | missing | blocks | our function |\n|---|---|---:|---:|---|\n')
        part = sorted((x for x in perfn if x[0] == 'logic' and 0 < x[1] < x[2]), key=lambda x: -x[1])
        for t, miss, n, g, name, who in part[:120]:
            f.write('| %s | %s | %d | %d | %s |\n' % (h(g), name, miss, n, who))


CLOSED = ('dead', 'unreachable', 'crash', 'error', 'eh')
# The tests whose port side is the combat module (h3/combat, h3/ui/combat): every refusal there is noted
# (h3/core/refusal.h), so the harness's per-segment `compared` is exact for them. Elsewhere a refusal may return
# nullopt without a note: a `compared` 1 counts only when the test printed no refusal either (test_refusals).
TRACED = re.compile(r'Combat|Battle|Siege')  # reasons that close a gap; host, visible, test, open do not


def strict_section(f, blocks, hits, ports, rows):
    """P4 item 2: covered = compared without a refusal; host / visible gaps are open work."""
    compared = load_compared()
    refused = load_test_refusals()

    def kind(b):
        c = compared.get(b, '')
        t = hits.get(b)
        if c == '0':
            return 'refused'
        if c == '1' and (TRACED.search(t or '') or refused.get(t) == 0):
            return 'compared'
        if t not in refused:
            return 'unknown'
        return 'compared' if refused[t] == 0 else 'refused'

    per = collections.defaultdict(collections.Counter)
    for g, (name, level, who, file) in ports.items():
        bl = blocks.get(g)
        if not bl:
            continue
        tr = tier_of(name, file)
        for b in bl:
            per[tr]['blocks'] += 1
            if b[0] in hits:
                per[tr][kind(b[0])] += 1
    gap = collections.Counter((r['tier'], r['reason'] in CLOSED) for r in rows)
    tags = collections.Counter((r['tier'], r['reason']) for r in rows)
    f.write('\n## Strict coverage (docs/parity-plan.md P4 item 2)\n\n'
            'A block counts only when a test compared it without a refusal of ours. The harness writes `compared` per '
            'block (coverage.h Segment): 1 when it was reached between two refusal::Clear calls (or in a test\'s last '
            'segment) with no refusal noted by ours, 0 when every such segment refused. The 1 counts for the combat '
            'tests (TRACED: every refusal of the combat module is noted); for the others only when the test also '
            'printed no refusal (test_refusals.csv.gz). Where hits.csv.gz has no `compared` value, the block counts '
            'when the first test that reached it printed no refusal: a lower bound. `unknown`: the first test is in no '
            'log. Open work: not reached blocks whose reason is not dead / unreachable / crash / '
            'error / eh (so `host`, `visible`, `test` and `open` are open, for P2).\n\n')
    f.write('| tier | blocks | reached (today) | % | compared | % | first test refused | unknown | open gaps | '
            'of them host / visible |\n|---|---:|---:|---:|---:|---:|---:|---:|---:|---|\n')
    for t in ('logic', 'ui', 'sound/video', 'net/debug'):
        c = per[t]
        reached = c['compared'] + c['refused'] + c['unknown']
        f.write('| %s | %d | %d | %.1f | %d | %.1f | %d | %d | %d | %d / %d |\n' % (
            t, c['blocks'], reached, 100.0 * reached / max(c['blocks'], 1), c['compared'],
            100.0 * c['compared'] / max(c['blocks'], 1), c['refused'], c['unknown'], gap[(t, False)],
            tags[(t, 'host')], tags[(t, 'visible')]))


def cmd_check():
    blocks, hits, ports = load_blocks(), load_hits(), ported()
    old = load_gap_list()
    bad = [r for r in old.values() if r['reason'] not in REASONS]
    new = [r for r in gaps(blocks, hits, ports) if (r['func'], r['block']) not in old]
    if bad:
        print('FAIL: %d gap rows with an unknown reason (allowed: %s)' % (len(bad), ', '.join(REASONS)))
        for r in bad[:20]:
            print('  %s %s %s' % (r['func'], r['block'], r['reason']))
    if new:
        fns = collections.Counter((r['func'], r['name']) for r in new)
        print('FAIL: %d not reached block(s) of ported functions are not in re/audit/branch_gaps.csv. Run the coverage '
              'pass (tools/scripts/run_coverage.ps1, then `hits` and `report`), add cases or give reasons:' % len(new))
        for (g, name), n in fns.most_common(40):
            print('  %s %s: %d block(s)' % (g, name, n))
    if bad or new:
        return 1
    c = collections.Counter(r['reason'] for r in old.values())
    print('branch check passed: %d gaps listed (%s)' % (len(old), ', '.join('%s %d' % kv for kv in sorted(c.items()))))
    return 0


def cmd_boundary():
    """tests/difftest/boundary_values.inc: per ported function, the constants its comparisons test (layer 2)."""
    ports = ported()
    per = collections.defaultdict(set)
    for r in read_gz('gog_cmps.csv.gz'):
        g, v, bits = int(r['func'], 16), int(r['imm']), int(r['bits'])
        if g not in ports or 0x400000 <= (v & 0xffffffff) < 0x700000:
            continue  # unported, or an image address (a pointer test)
        if r['mnem'] == 'TEST' or r['mnem'] == 'AND':
            per[g].add(v)  # a bit mask: the mask itself is the interesting value
            continue
        if bits == 8:
            v = ((v + 0x80) & 0xff) - 0x80
        elif bits == 16:
            v = ((v + 0x8000) & 0xffff) - 0x8000
        per[g].add(v)
    with open(ROOT + '/tests/difftest/boundary_values.inc', 'w', encoding='utf-8', newline='\n') as f:
        f.write('// Generated by tools/scripts/branch_coverage.py boundary: the constants each ported original function '
                'compares with\n// (`cmp x, K`, `test x, K`, switch chains `sub x, K; jcc`), from the Ghidra export '
                're/coverage/gog_cmps.csv.gz.\n// {GOG address, {constants as 32-bit values}}; see boundary.h.\n')
        for g in sorted(per):
            vals = sorted(per[g])
            f.write('{0x%08x, {%s}},\n' % (g, ', '.join('0x%x' % (v & 0xffffffff) for v in vals)))
    print('boundary_values.inc: %d functions, %d constants' % (len(per), sum(len(v) for v in per.values())))


def main(argv):
    global PORTS
    if '--ports' in argv:  # another ports.csv (ctest: the one the audit wrote into the build folder)
        k = argv.index('--ports')
        PORTS = argv[k + 1]
        argv = argv[:k] + argv[k + 2:]
    if not argv or argv[0] in ('-h', '--help'):
        print(__doc__)
        return 0
    if argv[0] == '--check':
        return cmd_check()
    if argv[0] == 'import':
        cmd_import(argv[1], argv[2])
    elif argv[0] == 'starts':
        cmd_starts()
    elif argv[0] == 'hits':
        cmd_hits([a for a in argv[1:] if a != '--replace'], '--replace' in argv)
    elif argv[0] == 'refusals':
        cmd_refusals(argv[1:])
    elif argv[0] == 'report':
        cmd_report()
    elif argv[0] == 'boundary':
        cmd_boundary()
    else:
        print('unknown command %s' % argv[0])
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
