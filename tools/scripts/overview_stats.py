"""Summary of functions.csv + intersection with the HD/SoD_SP patch map."""
import csv, bisect, collections, re, sys
fn = list(csv.DictReader(open(sys.argv[1], encoding='utf-8')))
pm = list(csv.DictReader(open(sys.argv[2], encoding='utf-8')))
kinds = collections.Counter()
for f in fn:
    n = f['name']
    k = ('auto FUN_' if n.startswith('FUN_') else 'Unwind/Catch' if re.match(r'(Unwind|Catch)@', n)
         else 'thunk' if f['thunk'] == 'true' else 'class member' if f['namespace'] not in ('Global', '') else 'named (lib/FID/import)')
    kinds[k] += 1
print("functions by name origin:"); [print(f"  {k:24s} {v}") for k, v in kinds.most_common()]
starts = sorted((int(f['address'], 16), int(f['size']), f['name']) for f in fn)
keys = [s[0] for s in starts]
touched = collections.defaultdict(set); outside = collections.Counter()
for p in pm:
    a = int(p['address'], 16); i = bisect.bisect_right(keys, a) - 1
    if i >= 0 and a < starts[i][0] + starts[i][1]: touched[p['module']].add(starts[i][0])
    else: outside[p['module']] += 1
allf = set().union(*touched.values())
print(f"\nfunctions touched by any patch: {len(allf)} of {len(fn)} ({100*len(allf)/len(fn):.1f}%)")
for m, s in sorted(touched.items(), key=lambda x: -len(x[1])): print(f"  {m:32s} {len(s):5d} funcs")
print("patches outside known functions (data/tables):", dict(outside))
