"""Histogram of shifts: H3API address + delta = the address actually used in our exe."""
import bisect, collections, csv, struct, sys
exe, sym, W = sys.argv[1], sys.argv[2], 0x40000
d = open(exe, 'rb').read()
text = d[0x1000:0x1000 + 0x238000]
calls = collections.Counter()
for i in range(len(text) - 5):
    if text[i] == 0xE8:
        t = (0x401000 + i + 5 + struct.unpack_from('<i', text, i + 1)[0]) & 0xffffffff
        if 0x401000 <= t < 0x639000: calls[t] += 1
absr = collections.Counter(struct.unpack_from('<I', d, i)[0] for i in range(0x1000, len(d) - 4))
absr = {a: c for a, c in absr.items() if 0x639000 <= a < 0x6ac000 and c >= 2}
ct, at = sorted(calls), sorted(absr)
rows = list(csv.DictReader(open(sym, encoding='utf-8')))
def hist(kinds, targets):
    h = collections.Counter(); n = 0
    for r in rows:
        if r['kind'] not in kinds: continue
        a = int(r['address'], 16); n += 1
        lo, hi = bisect.bisect_left(targets, a - W), bisect.bisect_right(targets, a + W)
        for t in targets[lo:hi]: h[t - a] += 1
    return n, h
for kinds, tg, label in ((('func',), ct, 'functions vs CALL targets'), (('global_ptr', 'data', 'vtable'), at, 'data vs abs refs')):
    n, h = hist(kinds, tg)
    print(f"{label}: {n} entries; top deltas:")
    for dl, c in h.most_common(8): print(f"   delta {dl:+#x}: {c} hits")
