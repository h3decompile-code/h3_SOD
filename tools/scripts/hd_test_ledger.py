"""The HD Mod / SoD_SP test ledger: for every injection of re/patchmap/injection_map.csv, our port's state and the
automatic tests that check it (the rule of 2026-12-23: every HD / SoD_SP function is tested automatically).

One row per injection (address, patch id) in re/patchmap/hd_test_ledger.csv:

  scope     in        a module of this line: SoD_SP, HD.SoD, HD, HD.True32, HD.MCR, H3.LodTable, HD.Pack.SuperRus (and the small
                      modules whose option the mod has: H3.TextColor, H3.CombatAnimation)
            later     HD+, HD.TE, wzx_HW (postponed, 2026-12-16) and the other small packs; an injection
                      of theirs that the mod reproduces is "in"
  status    done      ported; `tests` names the tests that check it
            not yet   not ported
            not needed  HD's own plumbing or a guard our port does not need (the map's kind not_needed); `note` says why
            in progress  another worker has it (the rules file names the block)
            out of scope / later  (scope later)
  compare   hd        a stand test compares ours with the running HD / SoD_SP modules (h3_hdstand, both option states)
            own       only our own tests (unit, smoke, screenshots): no comparison with running HD yet
            asm       proved from the disassembly (unreachable in a playable state); `note` names the proof
  tests     test names joined by ';': TEST(...) names of tests/ (h3_hdstand, h3_difftest, h3_unit) or `smoke:<exe>`
  stand     the HD stand's folder (Reference/HD_Stand/<folder>)
  states    the option states compared ("0/1", "1": the setting is always on in HD, "-" none)

Where the state comes from, in this order (later wins within a level, an address beats the rest):
  1. tests/difftest/hd_options.h: the injections each ported option reproduces (PortedSodSpOptions, PortedHdOptions)
     and LoadedInjections (SoD_SP's fixes without an option): done.
  2. re/patchmap/hd_test_rules.csv: manual rules (match: 0x<eng>[@<module>[#<patch id>]] | patch:<patch id> | opt:<options column, exact> | optre:<regex on it> |
     ported:<an option of hd_options.h, or SoD_SP.loaded> |
     fn:<regex on the original function> | block:<plan block of hd_render_features.csv> | feature:<its feature> |
     kind:<map kind> | module:<module>): status, compare, tests, stand, states, note. A rule that leaves `tests` empty
     keeps the tests found so far; status "-" keeps the status.
  3. The map's kind not_needed: not needed. Anything else: not yet.

Usage:
  python -I tools/scripts/hd_test_ledger.py [--root .]           write the ledger and print the summary
  python -I tools/scripts/hd_test_ledger.py [--root .] --check   exit 1 when the written ledger is stale, a done row
                                                                 names no test or a test that does not exist, or a
                                                                 rule matches nothing
"""
import argparse
import collections
import csv
import io
import os
import re
import sys

IN_SCOPE = {'SoD_SP', 'HD.SoD', 'HD', 'HD.True32', 'HD.MCR', 'H3.LodTable', 'HD.Pack.SuperRus'}
LATER = {'HD+': 'postponed (2026-12-16)', 'HD.TE': 'postponed (2026-12-16): tournament parts',
         'wzx_HW': 'postponed (2026-12-16)',
         'HD.Af': 'the network game only: the message 0x8a4 by which a computer tells the others that it repaired the map; '
                  'the repair itself is done (0x005ff5e0)'}
COLUMNS = ['eng', 'patch_id', 'module', 'hook', 'function', 'options', 'kind', 'block', 'scope', 'status', 'compare',
           'tests', 'stand', 'states', 'source', 'note']
STATUSES = {'done', 'not yet', 'not needed', 'in progress', 'out of scope', 'later'}
COMPARES = {'hd', 'own', 'asm', ''}


def read_csv(path):
    with open(path, encoding='utf-8', newline='') as f:
        return list(csv.DictReader(line for line in f if not line.startswith('#')))


def parse_hd_options(path):
    """{option name: [eng addresses]} of PortedSodSpOptions / PortedHdOptions, and LoadedInjections."""
    text = open(path, encoding='utf-8').read()
    text = re.sub(r'//[^\n]*', '', text)

    def body(fn):
        m = re.search(r'inline const std::vector<\w+>& ' + fn + r'\(\) \{(.*?)\n\}', text, re.S)
        if not m:
            raise SystemExit('hd_options.h: no ' + fn)
        return m.group(1)

    options = {}
    for fn, prefix in (('PortedSodSpOptions', 'SoD_SP.'), ('PortedHdOptions', '')):
        for m in re.finditer(r'\{"([^"]+)",[^{]*?\{([^}]*)\}\}', body(fn)):
            # one HD setting can have several entries, one per option of ours
            options.setdefault(prefix + m.group(1), []).extend(int(x, 16) for x in re.findall(r'0x[0-9a-fA-F]+', m.group(2)))
    loaded = [int(x, 16) for x in re.findall(r'0x[0-9a-fA-F]+', body('LoadedInjections'))]
    return options, loaded


def known_tests(root):
    """Every TEST / TEST_PARTS name under tests/ and the smoke executables of tests/CMakeLists.txt."""
    names = set()
    for d, _, files in os.walk(os.path.join(root, 'tests')):
        for f in files:
            if f.endswith(('.cpp', '.h')):
                src = open(os.path.join(d, f), encoding='utf-8', errors='replace').read()
                names.update(re.findall(r'^\s*TEST(?:_PARTS)?\((\w+)\)', src, re.M))
                # tests/difftest/hd_picture_windows.cpp's macros: a window with HD alone and with SoD_SP, the map's tests
                for x in re.findall(r'^HD_PICTURE\((\w+),', src, re.M):
                    names.update(('HdPicture_%s_Hd' % x, 'HdPicture_%s_SodSp' % x))
                names.update('HdPicture_Map' + x for x in re.findall(r'^HD_MAP\((\w+),', src, re.M))
    cm = open(os.path.join(root, 'tests', 'CMakeLists.txt'), encoding='utf-8').read()
    names.update('smoke:' + x for x in re.findall(r'add_executable\((h3_\w+_smoke)\b', cm))
    return names


def test_exists(name, tests):
    if name.endswith('*'):
        return any(t.startswith(name[:-1]) for t in tests)
    return name in tests


def rule_matcher(rule):
    m = rule['match']
    if m.startswith('0x'):
        a, _, mod = m.partition('@')  # 0x<eng>@<module>[#<patch id>]: that module's injection at the address only
        mod, _, patch = mod.partition('#')
        a = int(a, 16)
        return 3, lambda r: r['_eng'] == a and (not mod or r['module'] == mod) and (not patch or r['patch_id'] == patch)
    kind, _, val = m.partition(':')
    if kind == 'patch':  # one injection of several by the same module at one address
        return 4, lambda r: r['patch_id'] == val
    if kind == 'opt':
        return 1, lambda r: r['options'] == val
    if kind == 'ported':
        return 1, lambda r: val in r.get('_ported_as', ())
    if kind == 'optre':
        rx = re.compile(val)
        return 1, lambda r: bool(rx.search(r['options']))
    if kind == 'fn':
        rx = re.compile(val)
        return 2, lambda r: bool(rx.search(r['function']))
    if kind in ('block', 'feature', 'kind', 'module', 'subsystem', 'point'):
        key = {'block': 'block', 'feature': '_feature', 'kind': 'kind', 'module': 'module', 'subsystem': '_subsystem',
               'point': '_point'}[kind]
        return 0, lambda r: r[key] == val
    raise SystemExit('hd_test_rules.csv: bad match ' + m)


def build(root):
    imap = read_csv(os.path.join(root, 're', 'patchmap', 'injection_map.csv'))
    feats = {(r['eng'], r['patch_id']): r for r in read_csv(os.path.join(root, 're', 'patchmap',
                                                                          'hd_render_features.csv'))}
    options, loaded = parse_hd_options(os.path.join(root, 'tests', 'difftest', 'hd_options.h'))
    rules = read_csv(os.path.join(root, 're', 'patchmap', 'hd_test_rules.csv'))
    by_addr = collections.defaultdict(list)
    for name, addrs in options.items():
        for a in addrs:
            by_addr[a].append(name)
    loaded = set(loaded)

    rows = []
    for x in imap:
        f = feats.get((x['eng'], x['patch_id']), {})
        r = {'eng': x['eng'], 'patch_id': x['patch_id'], 'module': x['module'], 'hook': x['hook'],
             'function': x['original'] or x['eng_function'], 'options': x['options'], 'kind': x['kind'],
             'block': f.get('block', ''), 'scope': 'in', 'status': 'not yet', 'compare': '', 'tests': '',
             'stand': '', 'states': '', 'source': '', 'note': '',
             '_eng': int(x['eng'], 16), '_feature': f.get('feature', ''), '_subsystem': x['subsystem'],
             '_point': x['point']}
        if x['module'] not in IN_SCOPE:
            r['scope'] = 'later'
            r['status'] = 'later'
            r['note'] = LATER.get(x['module'], 'a small pack of its own: later')
        if x['kind'] == 'not_needed' and r['scope'] == 'in':
            r['status'] = 'not needed'
            r['note'] = x['note']
            r['source'] = 'map kind'
        names = by_addr.get(r['_eng'], [])
        if names or r['_eng'] in loaded:
            r['scope'] = 'in'
            r['status'] = 'done'
            r['source'] = 'hd_options.h ' + (' '.join(names) if names else 'LoadedInjections')
            r['_ported_as'] = names or ['SoD_SP.loaded']
        rows.append(r)

    # rules: by level (module/block/kind/option < function < address), file order within a level
    compiled = []
    for i, rule in enumerate(rules):
        level, pred = rule_matcher(rule)
        compiled.append((level, i, rule, pred))
    hits = collections.Counter()
    for level, i, rule, pred in sorted(compiled, key=lambda t: (t[0], t[1])):
        only_ported = rule.get('when', '') == 'ported'
        only_open = rule.get('when', '') == 'open'
        for r in rows:
            if not pred(r):
                continue
            if only_ported and r['status'] != 'done':
                continue
            if only_open and r['status'] == 'done' and r['source'].startswith('hd_options.h'):
                continue
            hits[i] += 1
            if rule['status'] and rule['status'] != '-':
                r['status'] = rule['status']
                r['scope'] = 'later' if r['status'] in ('later', 'out of scope') else 'in'
            for k in ('compare', 'tests', 'stand', 'states', 'note'):
                if rule.get(k):
                    r[k] = rule[k]
            r['source'] = (r['source'] + '; ' if r['source'] and level < 3 and r['source'].startswith('hd_options')
                           else '') + 'rule ' + rule['match']
    return rows, rules, hits


def render(rows):
    out = io.StringIO()
    w = csv.writer(out, lineterminator='\n')
    w.writerow(COLUMNS)
    for r in rows:
        w.writerow([r[c] for c in COLUMNS])
    return out.getvalue()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', default='.')
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    root = a.root
    rows, rules, hits = build(root)
    tests = known_tests(root)
    problems = []
    for i, rule in enumerate(rules):
        if not hits[i]:
            problems.append('rule %d (%s) matches nothing' % (i + 2, rule['match']))
        for t in filter(None, rule.get('tests', '').split(';')):
            if not test_exists(t, tests):
                problems.append('rule %s: no test %s' % (rule['match'], t))
    for r in rows:
        if r['status'] not in STATUSES:
            problems.append('%s %s: status %r' % (r['eng'], r['patch_id'], r['status']))
        if r['compare'] not in COMPARES:
            problems.append('%s %s: compare %r' % (r['eng'], r['patch_id'], r['compare']))
        if r['status'] == 'done':
            ts = [t for t in r['tests'].split(';') if t]
            if r['compare'] == 'asm':
                if not r['note']:
                    problems.append('%s %s (%s): asm proof without a note' % (r['eng'], r['patch_id'], r['function']))
            elif not ts:
                problems.append('%s %s (%s, %s): done without a test' % (r['eng'], r['patch_id'], r['function'],
                                                                         r['options']))
            if not r['compare']:
                problems.append('%s %s (%s): done without a compare kind' % (r['eng'], r['patch_id'], r['function']))
        if r['status'] == 'not needed' and not r['note']:
            problems.append('%s %s: not needed without a reason' % (r['eng'], r['patch_id']))
    text = render(rows)
    path = os.path.join(root, 're', 'patchmap', 'hd_test_ledger.csv')
    if a.check:
        old = open(path, encoding='utf-8', newline='').read() if os.path.exists(path) else ''
        if old != text:
            problems.append('re/patchmap/hd_test_ledger.csv is stale: rerun tools/scripts/hd_test_ledger.py')
    else:
        with open(path, 'w', encoding='utf-8', newline='') as f:
            f.write(text)

    inn = [r for r in rows if r['scope'] == 'in']
    st = collections.Counter(r['status'] for r in inn)
    cmp_ = collections.Counter(r['compare'] or '-' for r in inn if r['status'] == 'done')
    print('injections %d, in scope %d, later %d' % (len(rows), len(inn), len(rows) - len(inn)))
    print('in scope: ' + ', '.join('%s %d' % kv for kv in sorted(st.items())))
    print('done, compared: ' + ', '.join('%s %d' % kv for kv in sorted(cmp_.items())))
    fn_done = {(r['function']) for r in inn if r['status'] == 'done'}
    fn_hd = {(r['function']) for r in inn if r['status'] == 'done' and r['compare'] in ('hd', 'asm')}
    print('original functions with a done injection: %d, all checked against HD: %d' % (
        len(fn_done), len({f for f in fn_hd if all(r['compare'] in ('hd', 'asm') for r in inn
                                                       if r['function'] == f and r['status'] == 'done')})))
    for p in problems[:60]:
        print('GAP ' + p)
    if len(problems) > 60:
        print('... %d more' % (len(problems) - 60))
    print('%d problems' % len(problems))
    return 1 if (a.check and problems) else 0


if __name__ == '__main__':
    sys.exit(main())
