"""Signatures of native functions from the call sites in H3API.

H3API calls the game's functions with the XXXCALL_N(ret, 0xADDR, args...) macros. The argument types are deduced by a template, i.e. this is exactly
the prototype with which H3API calls the address. re/h3api/sigs/sigs.cpp replaces the macros with h3sig::Call<ret, __LINE__,
__COUNTER__, conv, args...>, cl compiles single_header in library mode, and dumpbin /symbols gives the demangled
instantiations. Here they are reduced to addresses (by the call line in single_header).

Usage: python -I h3api_sigs.py <sigs_symbols.txt> <single_header/H3API.hpp> <out.csv>
Output: address(ENG),convention,return,args,nsites,conflict,source
"""
import collections, csv, re, sys

sym_path, hdr_path, out_path = sys.argv[1:4]
CONV = {1: '__thiscall', 2: '__stdcall', 3: '__fastcall', 4: '__cdecl'}
MACRO = {'THISCALL': 1, 'STDCALL': 2, 'FASTCALL': 3, 'CDECL': 4}

def split_args(s):
    """Splits a list of template arguments at top-level commas."""
    out, depth, cur = [], 0, ''
    for ch in s:
        if ch in '<(': depth += 1
        elif ch in '>)': depth -= 1
        if ch == ',' and depth == 0:
            out.append(cur.strip()); cur = ''
        else: cur += ch
    if cur.strip(): out.append(cur.strip())
    return out

def norm(t):
    t = re.sub(r'\b(struct|class|union|enum)\s+', '', t)
    return re.sub(r'\s+', ' ', t).replace(' *', '*').replace(' &', '&').strip()

inst = {}
for line in open(sym_path, encoding='utf-8', errors='replace'):
    m = re.search(r'\| \?\?\$Call@\S+ \((.*)\)\s*$', line)
    if not m: continue
    d = m.group(1)
    mm = re.search(r'h3sig::Call<(.*)>\(unsigned int', d)
    if not mm: continue
    targs = split_args(mm.group(1))
    ret, ln, ctr, conv, args = targs[0], int(targs[1]), int(targs[2]), int(targs[3]), targs[4:]
    inst[ctr] = dict(ret=norm(ret), line=ln, conv=conv, args=[norm(a) for a in args])

hdr = open(hdr_path, encoding='utf-8', errors='replace').read().split('\n')
CALL = re.compile(r'\b(THISCALL|STDCALL|FASTCALL|CDECL)_(\d+)\s*\(\s*([^,]+?)\s*,\s*(0x[0-9A-Fa-f]+)')

# Not names: literals, types and keywords (ALL_CAPS — macros/constants — are cut off separately).
NOT_NAMES = {'nullptr', 'true', 'false', 'int', 'char', 'short', 'long', 'unsigned', 'signed', 'float', 'double',
             'void', 'bool', 'sizeof', 'const'}

def arg_names(k, m):
    """Parameter names from the expressions at the call site: a simple identifier -> name, otherwise empty."""
    text = '\n'.join(hdr[k - 1:k + 8])[m.end():]
    depth, cur, out = 0, '', []
    for ch in text:
        if ch in '([{': depth += 1
        elif ch in ')]}':
            if depth == 0: break
            depth -= 1
        if ch == ',' and depth == 0: out.append(cur.strip()); cur = ''
        else: cur += ch
    out.append(cur.strip())
    out = out[1:]  # the first element is empty (between the address and the first comma)
    names = []
    for e in out:
        e = re.sub(r'^(&|\*)', '', e).strip()
        e = re.sub(r'^m_', '', e) if re.fullmatch(r'm_\w+', e) else e
        ok = re.fullmatch(r'[A-Za-z_]\w*', e) and e not in NOT_NAMES and not re.fullmatch(r'[A-Z0-9_]+', e)
        names.append(e if ok else '')
    return names
sites, miss = collections.defaultdict(list), []
for ctr, r in sorted(inst.items()):
    # __LINE__ inside a multi-line call is the start or the end line; search back up to 6 lines.
    hit = None
    for k in range(r['line'], max(0, r['line'] - 6), -1):
        cands = [m for m in CALL.finditer(hdr[k - 1]) if MACRO[m.group(1)] == r['conv'] and int(m.group(2)) == len(r['args'])]
        if cands: hit = (k, cands[0]); break
    if not hit:
        miss.append(r); continue
    k, m = hit
    sites[int(m.group(4), 16)].append(dict(r, src=f'H3API.hpp:{k}', names=arg_names(k, m)))

GENERIC = {'int', 'unsigned int', 'char', 'unsigned char', 'short', 'unsigned short', 'long', 'unsigned long', 'bool'}
rows = []
for addr, ss in sorted(sites.items()):
    keys = collections.Counter((s['ret'], s['conv'], tuple(s['args'])) for s in ss)
    # On a mismatch, choose the variant with more "meaningful" types (pointers/structs instead of int).
    best = max(keys, key=lambda k: (sum(a not in GENERIC for a in k[2]) + (k[0] not in GENERIC), keys[k]))
    names = [''] * len(best[2])
    for s in ss:
        for i, n in enumerate(s['names'][:len(names)]):
            if not names[i] and n and n not in names: names[i] = n
    rows.append(dict(address=f'0x{addr:08x}', convention=CONV[best[1]], ret=best[0], args='; '.join(best[2]),
                     argnames='; '.join(names), nsites=len(ss), conflict=len(keys) > 1, source=ss[0]['src']))

FIELDS = ['address', 'convention', 'ret', 'args', 'argnames', 'nsites', 'conflict', 'source']
with open(out_path, 'w', newline='', encoding='utf-8') as f:
    w = csv.DictWriter(f, fieldnames=FIELDS)
    w.writeheader(); w.writerows(rows)
print(f'{len(inst)} instantiations, {len(rows)} addresses, {sum(r["conflict"] for r in rows)} with conflicting sites,'
      f' {len(miss)} unmatched (non-literal address) -> {out_path}')

# Optional: porting to RUS via h3api_symbols_rus.csv (the source column contains "eng 0x...").
if len(sys.argv) > 5:
    rus_syms, rus_out = sys.argv[4:6]
    by_eng = {r['address']: r for r in rows}
    out = []
    for r in csv.DictReader(open(rus_syms, encoding='utf-8')):
        m = re.search(r'eng (0x[0-9a-f]+)', r['source'])
        if r['kind'] != 'func' or not m or m.group(1) not in by_eng: continue
        s = dict(by_eng[m.group(1)], eng_address=m.group(1), address=r['address'], name=r['name'])
        out.append(s)
    with open(rus_out, 'w', newline='', encoding='utf-8') as f:
        w = csv.DictWriter(f, fieldnames=['address', 'name', 'eng_address'] + FIELDS[1:])
        w.writeheader(); w.writerows(out)
    print(f'{len(out)} RUS functions with signatures -> {rus_out}')
