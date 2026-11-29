"""Ports H3API symbols from the ENG build to RUS using the results of match_builds.py.

Functions via the function map; vtables/globals/data via the data map (voting), otherwise by the local shift of
the nearest neighbors from the data map, checking that in RUS the address really has absolute references to it.
Confidence = the minimum of the H3API confidence and the matching confidence.
"""
import bisect, collections, csv, struct, sys

sym_eng, fmap, dmap, rus_exe, out = sys.argv[1:6]
RANK = {'none': 0, 'low': 1, 'medium': 2, 'high': 3}
fm = {int(r['eng'], 16): r for r in csv.DictReader(open(fmap, encoding='utf-8'))}
# Optional 7th argument: map additions from the instruction-by-instruction comparison (extend_map.py -> eng_rus_map_extra.csv):
# drop — the pair is removed, fix/add — the pair is set (fix replaces the previous pair of this RUS function).
if len(sys.argv) > 6:
    n = collections.Counter()
    for r in csv.DictReader(open(sys.argv[6], encoding='utf-8')):
        e, ru = int(r['eng'], 16), int(r['rus'], 16)
        if r['action'] == 'drop':
            fm.pop(e, None)
        else:
            for k in [k for k, v in fm.items() if int(v['rus'], 16) == ru]: fm.pop(k)
            fm[e] = dict(eng=r['eng'], rus=r['rus'], method=r['method'], confidence=r['confidence'])
        n[r['action']] += 1
    print('extra map applied:', dict(n))
dm = {int(r['eng'], 16): (int(r['rus'], 16), int(r['votes']), float(r['agree'])) for r in csv.DictReader(open(dmap, encoding='utf-8'))}
dkeys = sorted(dm)
d = open(rus_exe, 'rb').read()
absrefs = collections.Counter(struct.unpack_from('<I', d, i)[0] for i in range(0x1000, len(d) - 4))

def map_data(a):
    if a in dm and dm[a][2] >= 0.8: return dm[a][0], 'data_vote', 'high'
    i = bisect.bisect_left(dkeys, a)
    near = [dkeys[j] for j in (i - 1, i) if 0 <= j < len(dkeys)]
    deltas = {dm[k][0] - k for k in near}
    for dl in deltas:
        if absrefs[a + dl] > 0:
            return a + dl, 'data_neighbor_delta', ('medium' if len(deltas) == 1 else 'low')
    return None, 'unmapped', 'none'

rows, stats = [], collections.Counter()
for r in csv.DictReader(open(sym_eng, encoding='utf-8')):
    a = int(r['address'], 16)
    if r['kind'] == 'func':
        m = fm.get(a)
        if not m: stats['func_unmapped'] += 1; continue
        ra, how, conf = int(m['rus'], 16), m['method'], m['confidence']
    else:
        ra, how, conf = map_data(a)
        if ra is None: stats[r['kind'] + '_unmapped'] += 1; continue
    final = min(r['confidence'], conf, key=lambda c: RANK[c])
    stats[f"{r['kind']}_{final}"] += 1
    rows.append(dict(r, address=f'0x{ra:08x}', confidence=final,
                     source=f"{r['source']} | eng {r['address']} via {how}"))

with open(out, 'w', newline='', encoding='utf-8') as f:
    w = csv.DictWriter(f, fieldnames=['kind', 'address', 'name', 'convention', 'nargs', 'confidence', 'type', 'source', 'aliases'])
    w.writeheader(); w.writerows(rows)
print(len(rows), 'symbols ->', out)
for k, v in sorted(stats.items()): print(f'  {k}: {v}')
