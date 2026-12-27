"""The writable globals a call closure of the exe writes and reads (AI-20, re/notes/ai-20.md).

Inputs: re/match/features_gog.jsonl (each function's direct calls) and the CSV of
tools/scripts/ghidra/ExportGlobalAccess.java run on /Heroes3_GOG_Complete.exe (every instruction's reference into a
writable block, with its access kind). The closure follows direct calls only (virtual calls and writes through
pointers - g_aiPlayers through `this`, heap objects - are not seen: the note lists those by reading).

Usage: python -I tools/scripts/ai_globals.py <global_access.csv> [--roots 0x525e80,...] [--stop 0x4ad470,...]
       [--decomp <homm3-decomp-src>] [--written]
Prints one line per global: address, name (from homm3-decomp's DATA(...) lines when found), the counts of writing,
read-write and reading functions in the closure, and the writers.
"""
import argparse
import bisect
import collections
import csv
import glob
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def load_features():
    feat = {}
    with open(os.path.join(ROOT, 're', 'match', 'features_gog.jsonl'), encoding='utf-8') as f:
        for line in f:
            d = json.loads(line)
            feat[int(d['entry'], 16)] = d
    return feat


def decomp_names(base):
    names = {}
    files = glob.glob(os.path.join(base, 'src', '**', '*.cpp'), recursive=True)
    files += glob.glob(os.path.join(base, 'include', '**', '*.h'), recursive=True)
    for path in files:
        with open(path, encoding='utf-8', errors='replace') as f:
            text = f.read()
        for m in re.finditer(r'DATA\(0x([0-9a-fA-F]+)\)\s*\n?\s*([^;={(]*)', text):
            decl = ' '.join(m.group(2).split())
            nm = re.findall(r'([A-Za-z_][A-Za-z0-9_:]*)\s*(?:\[.*)?$', decl)
            names.setdefault(int(m.group(1), 16), nm[0] if nm else decl[:40])
    return names


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('access')
    ap.add_argument('--roots', default='0x525e80')  # philAI::doAI
    ap.add_argument('--stop', default='')
    ap.add_argument('--written', action='store_true', help='only globals written in the closure')
    ap.add_argument('--decomp', default=os.path.join(ROOT, 'Reference', 'homm3-decomp-src'),
                    help='the homm3-decomp clone (names of the globals); a worktree passes the main folder\'s')
    args = ap.parse_args()
    feat = load_features()
    stop = {int(x, 16) for x in args.stop.split(',') if x}
    seen, todo = set(), [int(x, 16) for x in args.roots.split(',')]
    while todo:
        f = todo.pop()
        if f in seen or f not in feat or f in stop:
            continue
        seen.add(f)
        for c in feat[f]['calls']:
            try:
                todo.append(int(c, 16))
            except ValueError:
                pass
    print('# closure: %d functions' % len(seen), file=sys.stderr)
    acc = collections.defaultdict(lambda: collections.defaultdict(set))
    with open(args.access, encoding='utf-8') as f:
        for r in csv.DictReader(f):
            fn = int(r['func'], 16)
            if fn in seen:
                acc[int(r['target'], 16)][r['kind']].add(fn)
    names = decomp_names(args.decomp)
    keys = sorted(names)

    def name(a):
        i = bisect.bisect_right(keys, a) - 1
        if i >= 0 and a - keys[i] < 0x1000:
            return names[keys[i]] + ('' if a == keys[i] else '+%x' % (a - keys[i]))
        return '?'

    for t in sorted(acc):
        a = acc[t]
        writers = a['W'] | a['RW']
        if args.written and not writers:
            continue
        print('%08x %-36s W%d RW%d R%d | %s' % (t, name(t)[:36], len(a['W']), len(a['RW']), len(a['R']),
                                               ' '.join('%06x' % w for w in sorted(writers))[:200]))


if __name__ == '__main__':
    main()
