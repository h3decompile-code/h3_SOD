"""Parses 'patcher_x86 dump.txt' (HD Mod) into CSV: address, length, type, patch id, module."""
import csv, re, sys, collections

src, dst = sys.argv[1], sys.argv[2]
rx = re.compile(r'\(([0-9A-F]{8}) ([0-9A-F]{2}) (Patch|HiHook|LoHook)\s+(\d+) - ([^)]+)\)')
rows = []
for line in open(src, encoding='cp1251', errors='replace'):
    for m in rx.finditer(line):
        a, n, kind, pid, mod = m.groups()
        rows.append((f"0x{int(a,16):08x}", int(n, 16), kind, int(pid), mod.strip()))
rows.sort()
with open(dst, 'w', newline='', encoding='utf-8') as f:
    w = csv.writer(f); w.writerow(['address', 'size', 'kind', 'patch_id', 'module']); w.writerows(rows)
c = collections.Counter(r[4] for r in rows)
print(len(rows), "patches,", len({r[0] for r in rows}), "addresses ->", dst)
for k, v in c.most_common(): print(f"  {k:32s} {v}")
