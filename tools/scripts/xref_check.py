"""Checks whether the H3API addresses fit the given exe: counts direct CALL rel32 to functions and absolute references to data."""
import csv, struct, sys, collections
exe, sym = sys.argv[1], sys.argv[2]
d = open(exe, 'rb').read()
BASE, TEXT_RAW, TEXT_VA, TEXT_SZ = 0x400000, 0x1000, 0x401000, 0x238000
text = d[TEXT_RAW:TEXT_RAW + TEXT_SZ]
calls = collections.Counter()
for i in range(len(text) - 5):
    if text[i] == 0xE8:
        calls[(TEXT_VA + i + 5 + struct.unpack_from('<i', text, i + 1)[0]) & 0xffffffff] += 1
abs_refs = collections.Counter(struct.unpack_from('<I', d, i)[0] for i in range(0, len(d) - 4))
res = collections.defaultdict(lambda: [0, 0])
for r in csv.DictReader(open(sym, encoding='utf-8')):
    a = int(r['address'], 16)
    hit = calls[a] > 0 if r['kind'] == 'func' else abs_refs[a] > 0
    res[r['kind']][0 if hit else 1] += 1
for k, (h, m) in res.items(): print(f"{k:11s} referenced={h:4d} unreferenced={m:4d}")
