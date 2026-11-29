"""The progress measure of docs/handoff.md: original functions our code names in comments.

Usage: python -I tools/scripts/progress_count.py [REV]   (default HEAD)

Counts the distinct original function addresses written in comments under src/h3 and src/app at REV (read with
`git show`, so any commit can be counted without a checkout). An address counts when it is a function start of
re/match/gog_eng_map.csv: an ENG address directly, a GOG one through the map (column `rus` holds GOG there).
Divide by ~6300 (all real functions of the exe, ~5400 game + ~900 CRT/STL/zlib) for the percent.
"""
import csv
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
REV = sys.argv[1] if len(sys.argv) > 1 else 'HEAD'


def main():
    eng, gog_to_eng = set(), {}
    with open(os.path.join(ROOT, 're', 'match', 'gog_eng_map.csv'), encoding='utf-8') as f:
        for r in csv.DictReader(f):
            e, g = int(r['eng'], 16), int(r['rus'], 16)
            eng.add(e)
            gog_to_eng[g] = e
    files = subprocess.run(['git', '-C', ROOT, 'ls-tree', '-r', '--name-only', REV, 'src/h3', 'src/app'],
                           capture_output=True, text=True).stdout.split()
    found = set()
    for name in files:
        if not name.endswith(('.cpp', '.h', '.inc')) or name.endswith('gog_map.inc'):
            continue
        text = subprocess.run(['git', '-C', ROOT, 'show', f'{REV}:{name}'], capture_output=True).stdout
        for line in text.decode('utf-8', 'replace').splitlines():
            i = line.find('//')
            if i < 0:
                continue
            for m in re.finditer(r'0x0*([4-6][0-9a-fA-F]{5})\b', line[i:]):
                a = int(m.group(1), 16)
                if a in eng:
                    found.add(a)
                elif a in gog_to_eng:
                    found.add(gog_to_eng[a])
    print(REV, len(found), f'(~{100 * len(found) / 6300:.0f}% of ~6300)')


if __name__ == '__main__':
    main()
