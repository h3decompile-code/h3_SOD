"""What of homm3-decomp is not ported yet, function by function and file by file.

Usage: python -I tools/scripts/decomp_left.py [ROOT]

Reads the decompilation's VA(address, size) tags (Reference/homm3-decomp-src: src/*.cpp and include/*.h), its
per-function match scores (config/match_baseline.tsv: MAX, 100 means the C++ compiles to the retail bytes) and our
call-graph audit's ports (re/audit/ports.csv: the GOG originals a function of ours claims). Writes
  re/decomp/left.csv    every decomp function: GOG address, size, file:line, name, exact, ported (yes / no / not
                        planned), our function (or the reason from re/audit/not_planned.csv)
  re/decomp/summary.md  per decomp file: functions, bytes, what is left, the non-exact ones left
Run `python -I tools/scripts/callgraph_audit.py --check` first so ports.csv is current.
"""
import csv
import glob
import os
import re
import sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DECOMP = os.path.join(ROOT, 'Reference', 'homm3-decomp-src')
OUT = os.path.join(ROOT, 're', 'decomp')

# The subsystems we do not port as code (docs/handoff.md): the network and the sound/video playback (their calls
# from the game stay 1:1).
NOT_PLANNED = {'remote.cpp', 'dxplay.cpp', 'multiplayerwindow.cpp', 'netlobby.cpp', 'netmsg.cpp', 'soundmgr.cpp',
               'binkmanager.cpp'}

VA_RE = re.compile(r'\bVA\((0x[0-9a-fA-F]+),\s*(0x[0-9a-fA-F]+)\)')
MACRO_RE = re.compile(r'^\s*(VA|DC_ADDRESS|MAC_ADDRESS|[A-Z_]+_ADDRESS)\(')


def match_scores():
    scores = {}
    with open(os.path.join(DECOMP, 'config', 'match_baseline.tsv'), encoding='utf-8') as f:
        for line in f:
            if line.startswith('#'):
                continue
            p = line.rstrip('\n').split('\t')
            if len(p) >= 6 and p[5].startswith('0x'):
                scores[int(p[5], 16) + 0x400000] = float(p[3])
    return scores


def our_ports():
    ports = {}
    with open(os.path.join(ROOT, 're', 'audit', 'ports.csv'), encoding='utf-8') as f:
        for r in csv.DictReader(f):
            ports.setdefault(int(r['original'], 16), r['our_function'])
    return ports


def function_status():
    """re/audit/not_planned.csv: per function, 'not planned' (with the reason) or 'ported' where the audit cannot
    attribute the port (no Ghidra function at the address)."""
    out = {}
    path = os.path.join(ROOT, 're', 'audit', 'not_planned.csv')
    if os.path.exists(path):
        with open(path, encoding='utf-8') as f:
            for r in csv.DictReader(f):
                out[int(r['gog'], 16)] = (r['status'], r['reason'])
    return out


def decomp_functions():
    files = sorted(glob.glob(os.path.join(DECOMP, 'src', '*.cpp')) + glob.glob(os.path.join(DECOMP, 'include', '*.h')))
    seen = set()
    for path in files:
        rel = os.path.relpath(path, DECOMP).replace('\\', '/')
        lines = open(path, encoding='utf-8', errors='replace').read().splitlines()
        for i, line in enumerate(lines):
            m = VA_RE.search(line)
            if not m:
                continue
            va, size = int(m.group(1), 16), int(m.group(2), 16)
            if va in seen:
                continue
            seen.add(va)
            # The name: the tag's own line when it follows a declaration, else the next line that is not a tag.
            name = line[:m.start()].strip()
            if not name or name.startswith('//'):
                for nxt in lines[i + 1:i + 6]:
                    if nxt.strip() and not MACRO_RE.match(nxt) and not nxt.strip().startswith('//'):
                        name = nxt.strip()
                        break
            yield va, size, rel, i + 1, name.split('{')[0].strip()[:120]


def main():
    scores, ports, status = match_scores(), our_ports(), function_status()
    os.makedirs(OUT, exist_ok=True)
    per_file = {}
    rows = []
    for va, size, rel, line, name in decomp_functions():
        exact = scores.get(va)
        st, reason = status.get(va, ('', ''))
        ported = va in ports or st == 'ported'
        not_planned = not ported and st == 'not planned'
        rows.append([f'0x{va:08x}', size, f'{rel}:{line}', name, '' if exact is None else f'{exact:g}',
                     'yes' if ported else 'not planned' if not_planned else 'no',
                     ports.get(va, '') or reason])
        s = per_file.setdefault(os.path.basename(rel), [0, 0, 0, 0, [], 0, 0])
        s[0] += 1
        s[1] += size
        if not ported:
            s[2] += 1
            s[3] += size
            if not_planned:
                s[5] += 1
                s[6] += size
            elif exact is not None and exact < 100:
                s[4].append(f'0x{va:08x}')
    rows.sort()
    with open(os.path.join(OUT, 'left.csv'), 'w', encoding='utf-8', newline='\n') as f:
        w = csv.writer(f, lineterminator='\n')
        w.writerow(['gog', 'size', 'decomp', 'name', 'match_max', 'ported', 'our_function'])
        w.writerows(rows)
    total = [sum(s[k] for s in per_file.values()) for k in range(4)]
    planned = [sum(s[k] for n, s in per_file.items() if n not in NOT_PLANNED) for k in range(4)]
    # The functions re/audit/not_planned.csv marks are not planned either.
    planned[2] -= sum(s[5] for n, s in per_file.items() if n not in NOT_PLANNED)
    planned[3] -= sum(s[6] for n, s in per_file.items() if n not in NOT_PLANNED)
    with open(os.path.join(OUT, 'summary.md'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('# What of homm3-decomp is left to port (generated by tools/scripts/decomp_left.py)\n\n')
        f.write(f'All tagged functions: {total[0]} ({total[1]} bytes); not ported: {total[2]} ({total[3]} bytes).\n')
        f.write(f'Without the network and sound files ({", ".join(sorted(NOT_PLANNED))}): not ported {planned[2]} '
                f'({planned[3]} bytes).\n\n')
        f.write('"Ported" means a function of ours claims the GOG address (re/audit/ports.csv; module-level claims count).\n')
        f.write('Non-exact: match MAX below 100 in the decompilation; read the asm for these.\n\n')
        f.write('| decomp file | functions | bytes | left | left bytes | non-exact left |\n|---|---:|---:|---:|---:|---|\n')
        for n, s in sorted(per_file.items(), key=lambda kv: -kv[1][3]):
            if s[2] == 0:
                continue
            mark = ' (not planned)' if n in NOT_PLANNED else ''
            f.write(f'| {n}{mark} | {s[0]} | {s[1]} | {s[2]} | {s[3]} | {" ".join(s[4])} |\n')
    print(f'{total[0]} functions, {total[2]} not ported ({total[3]} bytes); planned: {planned[2]} ({planned[3]} bytes)')


if __name__ == '__main__':
    main()
