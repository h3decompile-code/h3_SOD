"""Instruction-by-instruction comparison of matched ENG and RUS functions (output of ExportInstructions.java).

Addresses in operands are translated into "ENG names" through the function and data maps, so a shift of code/data produces no differences.
The remainder is classified:
  same     — no differences after code normalization (the pair was marked non-identical because of unmatched references);
  string   — only references to strings differ (different text);
  const    — the same instructions, only immediate values differ (coordinates, sizes, character codes);
  calls    — only the targets of calls/references differ (a different function or data);
  code     — insertions/deletions of instructions — a real change of logic.
Usage: python -I diff_builds.py <eng_rus_map.csv> <data_map.csv> <ins_eng.jsonl> <ins_rus.jsonl> <out_dir>
Output: <out_dir>/pairs.csv (summary) and <out_dir>/pairs.txt (hunks with the original text of both builds).
"""
import csv, difflib, json, os, re, sys

map_csv, data_csv, ins_e, ins_r, out_dir = sys.argv[1:6]
rows = list(csv.DictReader(open(map_csv, encoding='utf-8')))
f_er = {int(r['eng'], 16): int(r['rus'], 16) for r in rows}
f_re = {v: k for k, v in f_er.items()}
d_re = {int(r['rus'], 16): int(r['eng'], 16) for r in csv.DictReader(open(data_csv, encoding='utf-8'))}

def load(p):
    out = {}
    for l in open(p, encoding='utf-8'):
        j = json.loads(l)
        if not j.get('missing'): out[int(j['query'], 16)] = j
    return out

E, R = load(ins_e), load(ins_r)
IMG = (0x400000, 0x700000)
HEX = re.compile(r'0x[0-9a-fA-F]+')

learned = {}  # rus -> eng, learned from aligned instructions (see learn())

def norm(fn, rus):
    """List of (normalized text, original text) for the instructions of the function."""
    addrs = [int(i[0], 16) for i in fn['ins']]
    lo, hi = min(addrs), max(addrs) + 16
    out = []
    for a, text, refs in fn['ins']:
        toks = []
        for to, s in refs:
            t = int(to, 16)
            if s is not None: toks.append('S' + json.dumps(s, ensure_ascii=False))
            elif lo <= t < hi: toks.append('J')  # jump inside the function
            elif rus:
                e = f_re.get(t, d_re.get(t, learned.get(t)))
                toks.append(f'{e:x}' if e is not None else f'?{t:x}')
            else:
                toks.append(f'{t:x}')
        body = HEX.sub(lambda m: 'A' if IMG[0] <= int(m.group(0), 16) < IMG[1] else m.group(0), text)
        out.append((body + ' |' + ','.join(toks), f'{a}: {text}' + (' ; ' + ', '.join(x for x in toks if x.startswith('S')) if any(x.startswith('S') for x in toks) else '')))
    return out

def classify(ops, ne, nr):
    kinds = set()
    for tag, i1, i2, j1, j2 in ops:
        if tag == 'equal': continue
        if tag != 'replace' or (i2 - i1) != (j2 - j1): kinds.add('code'); continue
        for a, b in zip(ne[i1:i2], nr[j1:j2]):
            ta, ra = a[0].split(' |', 1)
            tb, rb = b[0].split(' |', 1)
            if ta.split(' ')[0] != tb.split(' ')[0]: kinds.add('code')
            elif ta != tb: kinds.add('const')
            elif any(x.startswith('S') for x in (ra + rb).split(',')) and ra != rb: kinds.add('string')
            else: kinds.add('calls')
    if not kinds: return 'same'
    for k in ('code', 'const', 'calls', 'string'):
        if k in kinds: return k

pairs = [(r, int(r['eng'], 16), int(r['rus'], 16)) for r in rows if r['identical'] == 'False']
pairs = [(r, e, ru) for r, e, ru in pairs if e in E and ru in R]

def diff(e, ru):
    ne, nr = norm(E[e], False), norm(R[ru], True)
    sm = difflib.SequenceMatcher(None, [x[0] for x in ne], [x[0] for x in nr], autojunk=False)
    return ne, nr, sm, sm.get_opcodes()

def learn():
    """Votes for address pairs (eng, rus): the same instruction, a reference at the same position, the RUS address not yet matched.
    Only one-to-one pairs are accepted."""
    votes = collections.defaultdict(collections.Counter)
    for r, e, ru in pairs:
        ne, nr, sm, ops = diff(e, ru)
        for tag, i1, i2, j1, j2 in ops:
            if tag != 'replace' or i2 - i1 != j2 - j1: continue
            for a, b in zip(ne[i1:i2], nr[j1:j2]):
                ta, ra = a[0].split(' |', 1)
                tb, rb = b[0].split(' |', 1)
                ra, rb = ra.split(','), rb.split(',')
                if ta != tb or len(ra) != len(rb): continue
                for x, y in zip(ra, rb):
                    if y.startswith('?') and not x.startswith(('S', 'J', '?')) and x:
                        votes[int(y[1:], 16)][int(x, 16)] += 1
    rev = collections.defaultdict(set)
    for y, c in votes.items():
        for x in c: rev[x].add(y)
    n = 0
    for y, c in votes.items():
        if len(c) == 1:
            x = next(iter(c))
            if len(rev[x]) == 1 and y not in learned: learned[y] = x; n += 1
    return n

import collections
while learn(): pass

os.makedirs(out_dir, exist_ok=True)
with open(os.path.join(out_dir, 'learned_refs.csv'), 'w', newline='', encoding='utf-8') as f:
    w = csv.writer(f); w.writerow(['eng', 'rus', 'kind'])
    for y, x in sorted(learned.items(), key=lambda kv: kv[1]):
        w.writerow([f'0x{x:08x}', f'0x{y:08x}', 'func' if x in E or x in f_er or (0x401000 <= x < 0x639000) else 'data'])

summary, txt = [], open(os.path.join(out_dir, 'pairs.txt'), 'w', encoding='utf-8')
for r, e, ru in pairs:
    ne, nr, sm, ops = diff(e, ru)
    kind = classify(ops, ne, nr)
    nchg = sum(max(i2 - i1, j2 - j1) for t, i1, i2, j1, j2 in ops if t != 'equal')
    summary.append(dict(eng=r['eng'], rus=r['rus'], name=R[ru]['name'], method=r['method'], confidence=r['confidence'],
                        kind=kind, changed=nchg, n_eng=len(ne), n_rus=len(nr), ratio=f'{sm.ratio():.3f}'))
    txt.write(f"=== {r['eng']} -> {r['rus']} {R[ru]['name']} [{kind}, {r['method']}/{r['confidence']}, ratio {sm.ratio():.3f}]\n")
    for tag, i1, i2, j1, j2 in ops:
        if tag == 'equal': continue
        for x in ne[i1:i2]: txt.write(f'  - {x[1]}\n')
        for x in nr[j1:j2]: txt.write(f'  + {x[1]}\n')
        txt.write('  ~\n')
txt.close()
with open(os.path.join(out_dir, 'pairs.csv'), 'w', newline='', encoding='utf-8') as f:
    w = csv.DictWriter(f, fieldnames=list(summary[0].keys()))
    w.writeheader(); w.writerows(summary)
print(len(learned), 'reference pairs learned;', len(summary), 'pairs:', dict(collections.Counter(s['kind'] for s in summary)))
