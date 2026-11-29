"""Extends the ENG↔RUS matching with the results of the instruction-by-instruction comparison (diff_builds.py).

New pairs:
  twin_unique  — an unmatched RUS function that has exactly one free ENG twin with the same masked code
                 (and the code is unique in RUS): the same function, the linker put it in a different place;
  learned_ref  — a pair of addresses that consistently stand at the same position of aligned instructions (learned_refs.csv).
Fixes: a pair from the map is doubtful if the RUS code matches another ENG function. If that one is free and unique,
the pair is replaced (fix), otherwise it is discarded (drop).
Output: map_extra.csv (action: add/fix/drop) and, for ENG addresses with an H3API name, symbols_extra.csv + signatures_extra.csv.
Usage: python -I extend_map.py <match_dir> <diff_dir> <h3api_dir>
"""
import collections, csv, json, os, sys

match_dir, diff_dir, h3_dir = sys.argv[1:4]
load = lambda p: {int(json.loads(l)['entry'], 16): json.loads(l) for l in open(p, encoding='utf-8')}
E, R = load(os.path.join(match_dir, 'features_eng.jsonl')), load(os.path.join(match_dir, 'features_rus.jsonl'))
rows = list(csv.DictReader(open(os.path.join(match_dir, 'eng_rus_map.csv'), encoding='utf-8')))
er = {int(r['eng'], 16): int(r['rus'], 16) for r in rows}
re_ = {v: k for k, v in er.items()}
funclet = lambda f: f['name'].startswith(('Unwind@', 'Catch@'))
eh, rh = collections.defaultdict(list), collections.defaultdict(list)
for a, f in E.items(): eh[f['masked']].append(a)
for a, f in R.items(): rh[f['masked']].append(a)

out = []
# 1. Fixes of doubtful pairs (non-identical code, while the RUS code matches another ENG function).
for r in rows:
    e, ru = int(r['eng'], 16), int(r['rus'], 16)
    if r['identical'] == 'True' or funclet(E[e]): continue
    tw = [t for t in eh.get(R[ru]['masked'], []) if t != e]
    if not tw: continue
    free = [t for t in tw if t not in er]
    if len(tw) == 1 and free and len(rh[R[ru]['masked']]) == 1:
        out.append(dict(action='fix', eng=f'0x{free[0]:08x}', rus=r['rus'], method='twin_unique', confidence='high',
                        note=f"was {r['eng']} ({r['method']}/{r['confidence']})"))
        er.pop(e); er[free[0]] = ru; re_[ru] = free[0]
    else:
        out.append(dict(action='drop', eng=r['eng'], rus=r['rus'], method=r['method'], confidence=r['confidence'],
                        note='RUS code equals other ENG functions: ' + ' '.join(f'0x{t:08x}' for t in tw)))
        er.pop(e); re_.pop(ru, None)

# 2. New pairs.
learned = {int(x['rus'], 16): int(x['eng'], 16) for x in csv.DictReader(open(os.path.join(diff_dir, 'learned_refs.csv'), encoding='utf-8'))}
for a in sorted(R):
    if a in re_ or funclet(R[a]): continue
    l = learned.get(a)
    if l is not None and l in E and l not in er:
        same = E[l]['masked'] == R[a]['masked']
        out.append(dict(action='add', eng=f'0x{l:08x}', rus=f'0x{a:08x}', method='learned_ref',
                        confidence='high' if same else 'medium', note='same code' if same else 'code differs'))
        er[l] = a; re_[a] = l
        continue
    free = [t for t in eh.get(R[a]['masked'], []) if t not in er]
    if len(free) == 1 and len(rh[R[a]['masked']]) == 1:
        out.append(dict(action='add', eng=f'0x{free[0]:08x}', rus=f'0x{a:08x}', method='twin_unique', confidence='high', note='same code'))
        er[free[0]] = a; re_[a] = free[0]

with open(os.path.join(match_dir, 'eng_rus_map_extra.csv'), 'w', newline='', encoding='utf-8') as f:
    w = csv.DictWriter(f, fieldnames=['action', 'eng', 'rus', 'method', 'confidence', 'note'])
    w.writeheader(); w.writerows(out)
print(dict(collections.Counter(o['action'] for o in out)), '->', os.path.join(match_dir, 'eng_rus_map_extra.csv'))

# 3. H3API names and signatures for new/fixed pairs.
sym = {int(r['address'], 16): r for r in csv.DictReader(open(os.path.join(h3_dir, 'h3api_symbols.csv'), encoding='utf-8')) if r['kind'] == 'func'}
sig = {int(r['address'], 16): r for r in csv.DictReader(open(os.path.join(h3_dir, 'h3api_signatures.csv'), encoding='utf-8'))}
srows, grows = [], []
for o in out:
    if o['action'] == 'drop': continue
    e, ru = int(o['eng'], 16), int(o['rus'], 16)
    if e not in sym: continue
    s = dict(sym[e]); s['address'] = o['rus']
    s['source'] = f"{s['source']} | eng {o['eng']} via {o['method']}"
    srows.append(s)
    if e in sig:
        g = dict(sig[e]); g['eng_address'] = o['eng']; g['address'] = o['rus']; g['name'] = s['name']
        grows.append(g)
with open(os.path.join(h3_dir, 'h3api_symbols_rus_extra.csv'), 'w', newline='', encoding='utf-8') as f:
    w = csv.DictWriter(f, fieldnames=['kind', 'address', 'name', 'convention', 'nargs', 'confidence', 'type', 'source', 'aliases'])
    w.writeheader(); w.writerows(srows)
with open(os.path.join(h3_dir, 'h3api_signatures_rus_extra.csv'), 'w', newline='', encoding='utf-8') as f:
    w = csv.DictWriter(f, fieldnames=['address', 'name', 'eng_address', 'convention', 'ret', 'args', 'argnames', 'nsites', 'conflict', 'source'])
    w.writeheader(); w.writerows(grows)
print(len(srows), 'H3API names,', len(grows), 'signatures for new pairs')
