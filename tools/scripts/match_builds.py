"""Matching of functions of two builds (ENG SoD 3.2 -> RUS SoD 3.2) by features from ExportFunctionFeatures.java.

Stages (repeated until a fixed point), from reliable to less reliable:
  masked_unique  — the hash of the code with masked addresses is unique in both builds;
  string_unique  — the function is the only one that references the string, in both builds;
  callgraph      — alignment of the call lists of an already matched pair;
  gap            — functions between two matched neighbors (the function order is preserved);
  shape_unique   — a unique sequence of mnemonics.
Output: a matching CSV and a map of data addresses (by votes from matched pairs).
"""
import collections, csv, difflib, json, sys

eng_path, rus_path, out_map, out_data = sys.argv[1:5]
eng_exe, rus_exe = (open(p, 'rb').read() for p in sys.argv[5:7])

def load(p):
    fs = [json.loads(l) for l in open(p, encoding='utf-8')]
    for f in fs: f['a'] = int(f['entry'], 16)
    return {f['a']: f for f in fs}

E, R = load(eng_path), load(rus_path)
is_funclet = lambda f: f['name'].startswith(('Unwind@', 'Catch@'))
m_er, m_re, why = {}, {}, {}
CONF = {'masked_unique': 'high', 'string_unique': 'high', 'callgraph_masked': 'high', 'gap_masked': 'high',
        'callgraph_shape': 'medium', 'gap_shape': 'medium', 'shape_unique': 'medium',
        'callgraph_pos': 'low', 'gap_size': 'low'}

def link(e, r, method):
    if e in m_er or r in m_re: return False
    if rejected.get(e, (None,))[0] == r: return False  # the pair was already rejected by order
    m_er[e], m_re[r], why[e] = r, e, method
    return True

def uniq_index(D, key):
    idx = collections.defaultdict(list)
    for a, f in D.items(): idx[key(f)].append(a)
    return {k: v[0] for k, v in idx.items() if len(v) == 1}

def stage_unique(key, method, min_instr=1):
    ue, ur, n = uniq_index(E, key), uniq_index(R, key), 0
    for k, e in ue.items():
        if k in ur and E[e]['ninstr'] >= min_instr and link(e, ur[k], method): n += 1
    return n

def stage_strings():
    def idx(D):
        s2f = collections.defaultdict(set)
        for a, f in D.items():
            for s in set(f['strings']):
                if len(s) >= 4: s2f[s].add(a)
        return {s: next(iter(v)) for s, v in s2f.items() if len(v) == 1}
    se, sr, n = idx(E), idx(R), 0
    votes = collections.defaultdict(collections.Counter)
    for s, e in se.items():
        if s in sr: votes[e][sr[s]] += 1
    for e, c in votes.items():
        r, k = c.most_common(1)[0]
        # Strings must point in the same direction without contradictions.
        if len(c) == 1 and link(e, r, 'string_unique'): n += 1
    return n

def similar(e, r):
    fe, fr = E[e], R[r]
    if fe['masked'] == fr['masked']: return 'masked'
    if fe['shape'] == fr['shape']: return 'shape'
    if min(fe['size'], fr['size']) / max(fe['size'], fr['size'], 1) >= 0.8: return 'size'
    return None

def is_local(x):  # calls to imports come as "EXTERNAL:..." or "?"
    return x != '?' and ':' not in x

def stage_callgraph():
    n = 0
    for e, r in list(m_er.items()):
        ce = [int(x, 16) for x in E[e]['calls'] if is_local(x) and int(x, 16) in E]
        cr = [int(x, 16) for x in R[r]['calls'] if is_local(x) and int(x, 16) in R]
        if not ce or not cr: continue
        if len(ce) == len(cr):
            pairs = list(zip(ce, cr))
        else:
            sm = difflib.SequenceMatcher(a=[E[x]['masked'] for x in ce], b=[R[x]['masked'] for x in cr], autojunk=False)
            pairs = [(ce[b.a + i], cr[b.b + i]) for b in sm.get_matching_blocks() for i in range(b.size)]
        for a, b in pairs:
            if a in m_er or b in m_re: continue
            s = similar(a, b)
            if s == 'masked': n += link(a, b, 'callgraph_masked')
            elif s == 'shape': n += link(a, b, 'callgraph_shape')
            elif s == 'size' and len(ce) == len(cr): n += link(a, b, 'callgraph_pos')
    return n

def stage_gaps():
    n = 0
    es, rs = sorted(E), sorted(R)
    epos, rpos = {a: i for i, a in enumerate(es)}, {a: i for i, a in enumerate(rs)}
    anchors = sorted((epos[e], rpos[r]) for e, r in m_er.items())
    for (ei, ri), (ej, rj) in zip(anchors, anchors[1:]):
        if not (ej > ei and rj > ri): continue  # crossing anchors — order violated, skip
        ge, gr = es[ei + 1:ej], rs[ri + 1:rj]
        if not ge or not gr: continue
        if len(ge) == len(gr):
            for a, b in zip(ge, gr):
                s = similar(a, b)
                if s: n += link(a, b, 'gap_' + s)
        else:
            sm = difflib.SequenceMatcher(a=[E[x]['shape'] for x in ge], b=[R[x]['shape'] for x in gr], autojunk=False)
            for blk in sm.get_matching_blocks():
                for i in range(blk.size):
                    a, b = ge[blk.a + i], gr[blk.b + i]
                    n += link(a, b, 'gap_masked' if E[a]['masked'] == R[b]['masked'] else 'gap_shape')
    return n

rejected = {}

def enforce_order():
    """Keeps only the pairs from the longest increasing (by RUS) chain when sorted by ENG.
    The function order is preserved within the same compilation, so the pairs that drop out are false."""
    import bisect
    pairs = sorted(m_er.items())
    tails, tails_i, prev = [], [], [None] * len(pairs)
    for i, (_, r) in enumerate(pairs):
        k = bisect.bisect_left(tails, r)
        if k == len(tails): tails.append(r); tails_i.append(i)
        else: tails[k] = r; tails_i[k] = i
        prev[i] = tails_i[k - 1] if k else None
    keep, i = set(), tails_i[-1] if tails_i else None
    while i is not None: keep.add(pairs[i][0]); i = prev[i]
    n = 0
    for e, r in pairs:
        if e not in keep:
            rejected[e] = (r, why[e]); del m_er[e], m_re[r], why[e]; n += 1
    return -n

def bytes_equivalent(e, r, size):
    """Compares the raw bytes of function ENG@e and RUS@r. Differences are allowed only in 4-byte fields
    that in both builds are an absolute address inside the image or a rel32 operand of call/jmp/jcc."""
    fe, fr = e - 0x400000, r - 0x400000
    a, b = eng_exe[fe:fe + size], rus_exe[fr:fr + size]
    if len(a) != size or len(b) != size: return False
    i = 0
    while i < size:
        if a[i] == b[i]: i += 1; continue
        ok = False
        for s in range(max(0, i - 3), i + 1):  # look for a 4-byte field covering the difference
            if s + 4 > size: continue
            va, vb = int.from_bytes(a[s:s + 4], 'little'), int.from_bytes(b[s:s + 4], 'little')
            absok = 0x400000 <= va < 0x700000 and 0x400000 <= vb < 0x700000
            op = a[s - 1] if s >= 1 else 0
            relok = (op in (0xE8, 0xE9) or (s >= 2 and a[s - 2] == 0x0F and 0x80 <= op <= 0x8F)) and \
                    0x401000 <= (e + s + 4 + int.from_bytes(a[s:s + 4], 'little', signed=True)) & 0xffffffff < 0x639000
            if absok or relok:
                i = s + 4; ok = True; break
        if not ok: return False
    return True

def stage_predict_verify():
    n = 0
    es = sorted(E)
    pairs = sorted(m_er.items())
    import bisect
    keys = [p[0] for p in pairs]
    for e in es:
        if e in m_er or is_funclet(E[e]): continue
        i = bisect.bisect_left(keys, e)
        if i == 0 or i >= len(pairs): continue
        (pe, pr), (ne, nr) = pairs[i - 1], pairs[i]
        for delta in {pr - pe, nr - ne}:
            r = e + delta
            if r in m_re or not (pr < r < nr): continue
            if bytes_equivalent(e, r, E[e]['size']) and link(e, r, 'delta_verified'):
                n += 1; break
    return n

CONF['delta_verified'] = 'high'
log = []
log.append(('masked_unique', stage_unique(lambda f: f['masked'], 'masked_unique')))
log.append(('string_unique', stage_strings()))
log.append(('order_filter', enforce_order()))
for it in range(10):
    got = stage_callgraph() + stage_gaps()
    if it == 1: got += stage_unique(lambda f: f['shape'], 'shape_unique', min_instr=8)
    log.append((f'iter{it}', got))
    if not got and it > 1: break
log.append(('order_filter_final', enforce_order()))
# Rejected pairs must not "come back to life" in a repeated pass: repeat the propagation without them.
for it in range(5):
    got = stage_callgraph() + stage_gaps()
    got += enforce_order()
    log.append((f'reprop{it}', got))
    if got <= 0: break
log.append(('predict_verify', stage_predict_verify()))

# Data map: data references of pairs with identical masked code are aligned by position.
dvotes = collections.defaultdict(collections.Counter)
for e, r in m_er.items():
    if r not in R: continue  # the address was verified by bytes, but Ghidra has no separate function there in RUS
    de, dr = E[e]['data'], R[r]['data']
    if E[e]['masked'] == R[r]['masked'] and len(de) == len(dr):
        for a, b in zip(de, dr): dvotes[int(a, 16)][int(b, 16)] += 1
with open(out_data, 'w', newline='', encoding='utf-8') as f:
    w = csv.writer(f); w.writerow(['eng', 'rus', 'votes', 'agree'])
    for a in sorted(dvotes):
        b, v = dvotes[a].most_common(1)[0]
        w.writerow([f'0x{a:08x}', f'0x{b:08x}', v, f'{v / sum(dvotes[a].values()):.2f}'])

with open(out_map, 'w', newline='', encoding='utf-8') as f:
    w = csv.writer(f); w.writerow(['eng', 'rus', 'method', 'confidence', 'eng_name', 'eng_source', 'eng_size', 'rus_size', 'identical'])
    for e in sorted(m_er):
        r = m_er[e]
        w.writerow([f'0x{e:08x}', f'0x{r:08x}', why[e], CONF[why[e]], E[e]['name'], E[e]['source'],
                    E[e]['size'], R[r]['size'] if r in R else '', why[e] == 'delta_verified' or (r in R and E[e]['masked'] == R[r]['masked'])])

with open(out_map.replace('.csv', '_rejected.csv'), 'w', newline='', encoding='utf-8') as f:
    w = csv.writer(f); w.writerow(['eng', 'rejected_rus', 'method', 'eng_name', 'final_rus'])
    for e, (r, mth) in sorted(rejected.items()):
        w.writerow([f'0x{e:08x}', f'0x{r:08x}', mth, E[e]['name'], f'0x{m_er[e]:08x}' if e in m_er else ''])

real_e = [a for a, f in E.items() if not is_funclet(f)]
real_r = [a for a, f in R.items() if not is_funclet(f)]
matched_real = [e for e in m_er if not is_funclet(E[e])]
print('stages:', log)
print(f'ENG functions: {len(E)} (real {len(real_e)}), RUS: {len(R)} (real {len(real_r)})')
print(f'matched: {len(m_er)} total, real {len(matched_real)} = {100 * len(matched_real) / len(real_e):.1f}% of ENG real')
print('by confidence:', dict(collections.Counter(CONF[why[e]] for e in matched_real)))
print('identical code among matched real:', sum(why[e] == 'delta_verified' or (m_er[e] in R and E[e]['masked'] == R[m_er[e]]['masked']) for e in matched_real))
print('matched at RUS addresses without a Ghidra function (merged there):', sum(m_er[e] not in R for e in m_er))
named = [a for a, f in E.items() if f['source'] == 'IMPORTED']
print(f'H3API-named ENG functions: {len(named)}, matched: {sum(a in m_er for a in named)}',
      dict(collections.Counter(CONF[why[a]] for a in named if a in m_er)))
print('data map entries:', len(dvotes))
