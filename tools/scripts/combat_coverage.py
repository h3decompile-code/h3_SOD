"""The combat functions' blocks by compared hits (re/tasks/combat.md COV-1, docs/parity-plan.md P4 table).

Combat functions: the ported functions (re/audit/ports.csv) whose port lives in src/h3/combat, src/h3/ui/combat or
src/app/combat.cpp. Per function: blocks, reached, compared (a case compared it without a refusal of ours), and the
not-compared blocks with their reason from re/audit/branch_gaps.csv (not reached) or `refused` (reached only in cases
ours refused) or `unknown` (the hit has no compared value).

A `refused` or `unknown` block may have a reason in re/audit/combat_refused_triage.csv (func,from,to,reason,note:
the blocks of func in [from, to], both inclusive; empty from/to: all of the function's refused / unknown blocks): it
is then counted as `refused: <reason>` / `unknown: <reason>` (COV-2: none may be left without one).

Usage: python -I tools/scripts/combat_coverage.py [--list out.csv]
"""
import csv
import gzip
import io
import os
import sys
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
COMBAT_DIRS = ('src/h3/combat/', 'src/h3/ui/combat/', 'src/app/combat.cpp')


def read_gz(name):
    with gzip.open(os.path.join(ROOT, 're', 'coverage', name), 'rb') as f:
        return list(csv.DictReader(io.TextIOWrapper(f, encoding='utf-8')))


def main(argv):
    funcs = {}
    for r in csv.DictReader(open(os.path.join(ROOT, 're', 'audit', 'ports.csv'), encoding='utf-8')):
        if r['file'].replace('\\', '/').startswith(COMBAT_DIRS):
            funcs[int(r['original'], 16)] = r['original_name']
    blocks = {}
    for r in read_gz('gog_blocks.csv.gz'):
        f = int(r['func'], 16)
        if f in funcs:
            blocks[int(r['start'], 16)] = f
    hits = {int(r['block'], 16): r.get('compared') or '' for r in read_gz('hits.csv.gz')}
    gaps = {}
    for r in csv.DictReader(open(os.path.join(ROOT, 're', 'audit', 'branch_gaps.csv'), encoding='utf-8')):
        gaps[int(r['block'], 16)] = r['reason']
    triage = {}
    tp = os.path.join(ROOT, 're', 'audit', 'combat_refused_triage.csv')
    if os.path.exists(tp):
        for r in csv.DictReader(open(tp, encoding='utf-8')):
            lo = int(r['from'], 16) if r['from'] else 0
            hi = int(r['to'], 16) if r['to'] else 0xffffffff
            triage.setdefault(int(r['func'], 16), []).append((lo, hi, r['reason']))

    def triaged(f, b):
        for lo, hi, reason in triage.get(f, []):
            if lo <= b <= hi:
                return reason
        return None

    total, reached, compared = len(blocks), 0, 0
    reasons = Counter()
    rows = []
    for b, f in sorted(blocks.items()):
        c = hits.get(b)
        if c is not None:
            reached += 1
        if c == '1':
            compared += 1
            continue
        why = gaps.get(b, 'open') if c is None else ('refused' if c == '0' else 'unknown')
        if c is not None and triaged(f, b):
            why += ': ' + triaged(f, b)
        reasons[why] += 1
        rows.append(('%08x' % f, funcs[f], '%08x' % b, why))
    print('combat functions %d, blocks %d, reached %d (%.1f%%), compared %d (%.1f%%)'
          % (len(funcs), total, reached, 100.0 * reached / total, compared, 100.0 * compared / total))
    for why, n in reasons.most_common():
        print('  not compared, %s: %d' % (why, n))
    if '--list' in argv:
        out = argv[argv.index('--list') + 1]
        with open(out, 'w', newline='', encoding='utf-8') as f:
            w = csv.writer(f)
            w.writerow(['func', 'name', 'block', 'why'])
            w.writerows(rows)


if __name__ == '__main__':
    main(sys.argv[1:])
