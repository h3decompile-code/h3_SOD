"""Name porting of homm3-decomp (github.com/sushi-shi/homm3-decomp, CC0) to ENG SoD 3.2 HD (the reference build) and RUS SoD 3.2.

Inputs (paths relative to the project root, by default two levels above this script):
  Reference/homm3-decomp/   homm3-decomp tables. Addresses are GOG Complete 4.0, ImageBase 0x400000: in match_baseline.tsv,
                            functions.tsv, runtime-functions.tsv, zlib-map.tsv, vtables.tsv these are RVAs,
                            in docs/matching/function-name-review.tsv (windows_va) they are VAs.
  re/match/gog_<b>_map.csv  function matching GOG -> build <b> (match_builds.py received the GOG features first,
                            so the column eng = GOG, rus = the target build), gog_<b>_data_map.csv — the same for data,
                            features_{gog,<b>}.jsonl — Ghidra function boundaries.
  re/h3api/h3api_symbols.csv (ENG), h3api_symbols_rus.csv (RUS) — the current H3API names.
  re/classes/game_classes_plan.csv, vftables.csv — our classes by vftable (RUS addresses).
  exe (optional, for byte-by-byte verification): Reference/GOG_Complete/Heroes3_GOG_Complete.exe,
  Reference/SoD32_ENG_HD/Heroes3_ENG_HD.exe, Original/Heroes3.exe (read only).

homm3-decomp functions that are not in the map (Ghidra merged them with neighbors or found no pair) are ported by the shift of
a neighboring matched function if the bytes match (differences are allowed only in absolute addresses and rel32).
vftables are verified by slots: every GOG slot ported through the function map must match the slot in the build.

Output (re/match): homm3decomp_functions_<b>.csv, homm3decomp_vtables_<b>.csv, homm3decomp_runtime_<b>.csv.
undname.exe (VS) is looked up via --undname, the UNDNAME variable, PATH or vswhere; without it the demangled column is empty.

Usage: python -I tools/scripts/port_homm3decomp.py [--root <project root>] [--stats <summary.json>]
"""
import argparse, bisect, collections, csv, glob, json, os, re, shutil, struct, subprocess, sys, tempfile

BASE = 0x400000
RANK = {'': 0, 'none': 0, 'low': 1, 'medium': 2, 'high': 3}
BUILDS = ('eng', 'rus')


def hx(a):
    return '' if a is None else f'0x{a:08x}'


def read_tsv(path, header=True):
    rows = [l.rstrip('\n').split('\t') for l in open(path, encoding='utf-8') if not l.startswith('#') and l.strip()]
    if not header:
        return rows
    return [dict(zip(rows[0], r)) for r in rows[1:]]


def read_csv(path):
    return list(csv.DictReader(open(path, encoding='utf-8')))


def read_jsonl(path):
    out = {}
    for line in open(path, encoding='utf-8'):
        f = json.loads(line)
        out[int(f['entry'], 16)] = f
    return out


# ---------------------------------------------------------------- PE

class Image:
    def __init__(self, path):
        b = open(path, 'rb').read()
        pe = struct.unpack_from('<I', b, 0x3c)[0]
        nsec, optsz = struct.unpack_from('<H', b, pe + 6)[0], struct.unpack_from('<H', b, pe + 20)[0]
        self.base = struct.unpack_from('<I', b, pe + 24 + 28)[0]
        self.size = struct.unpack_from('<I', b, pe + 24 + 56)[0]
        self.secs = []
        for i in range(nsec):
            o = pe + 24 + optsz + 40 * i
            vsize, va, rsize, roff = struct.unpack_from('<IIII', b, o + 8)
            ch = struct.unpack_from('<I', b, o + 36)[0]
            self.secs.append((self.base + va, max(vsize, rsize), roff, rsize, ch))
        self.b = b
        self._dw = None

    def read(self, va, n):
        for sva, ssz, roff, rsize, _ in self.secs:
            if sva <= va and va + n <= sva + ssz:
                off = va - sva
                return self.b[roff + off:roff + off + n] if off + n <= rsize else None
        return None

    def u32(self, va):
        d = self.read(va, 4)
        return None if d is None else struct.unpack('<I', d)[0]

    def is_code(self, va):
        return any(s <= va < s + z and ch & 0x20000020 for s, z, _, _, ch in self.secs)

    def in_image(self, va):
        return self.base + 0x1000 <= va < self.base + self.size

    def dword_index(self):
        """Positions of aligned dwords in data (not code) -> for searching vftables by slots."""
        if self._dw is None:
            self._dw = collections.defaultdict(list)
            for sva, ssz, roff, rsize, ch in self.secs:
                if ch & 0x20000020:
                    continue
                for off in range(0, rsize - 3, 4):
                    v = struct.unpack_from('<I', self.b, roff + off)[0]
                    if self.is_code(v):
                        self._dw[v].append(sva + off)
        return self._dw


def equivalent(g, gva, t, tva, size):
    """The bytes of GOG@gva and of the build@tva are equal up to 4-byte fields that in both images are an absolute
    address inside the image or a rel32 operand of call/jmp/jcc to code (like bytes_equivalent in match_builds.py)."""
    a, b = g.read(gva, size), t.read(tva, size)
    if a is None or b is None:
        return False
    i = 0
    while i < size:
        if a[i] == b[i]:
            i += 1
            continue
        ok = False
        for s in range(max(0, i - 3), i + 1):
            if s + 4 > size:
                continue
            va_, vb_ = struct.unpack_from('<I', a, s)[0], struct.unpack_from('<I', b, s)[0]
            if g.in_image(va_) and t.in_image(vb_):
                ok = True
            else:
                op = a[s - 1] if s >= 1 else 0
                if op in (0xE8, 0xE9) or (s >= 2 and a[s - 2] == 0x0F and 0x80 <= op <= 0x8F):
                    ra, rb = struct.unpack_from('<i', a, s)[0], struct.unpack_from('<i', b, s)[0]
                    ok = g.is_code((gva + s + 4 + ra) & 0xffffffff) and t.is_code((tva + s + 4 + rb) & 0xffffffff)
            if ok:
                i = s + 4
                break
        if not ok:
            return False
    return True


# ---------------------------------------------------------------- names

CONV_RE = re.compile(r'__(thiscall|cdecl|stdcall|fastcall)\b')


def find_undname(arg):
    for c in (arg, os.environ.get('UNDNAME'), shutil.which('undname')):
        if c and os.path.isfile(c):
            return c
    roots = []
    pf = os.environ.get('ProgramFiles(x86)') or os.environ.get('ProgramFiles')
    if pf:
        vswhere = os.path.join(pf, 'Microsoft Visual Studio', 'Installer', 'vswhere.exe')
        if os.path.isfile(vswhere):
            try:
                out = subprocess.run([vswhere, '-all', '-products', '*', '-property', 'installationPath'],
                                     capture_output=True, text=True, timeout=60).stdout
                roots += [l.strip() for l in out.splitlines() if l.strip()]
            except OSError:
                pass
        roots += glob.glob(os.path.join(pf, 'Microsoft Visual Studio', '*', '*'))
    for r in roots:
        hits = sorted(glob.glob(os.path.join(r, 'VC', 'Tools', 'MSVC', '*', 'bin', 'Host*', 'x86', 'undname.exe')))
        if hits:
            return hits[-1]
    return None


def undname_batch(exe, names, flags=None):
    """Line-by-line undname mode (a file as input). Returns a list of the same length; '' = not parsed."""
    if not exe or not names:
        return [''] * len(names)
    fd, tmp = tempfile.mkstemp(suffix='.txt')
    try:
        with os.fdopen(fd, 'w', encoding='ascii', errors='replace', newline='\n') as f:
            f.write('\n'.join(names) + '\n')
        cmd = [exe] + ([flags] if flags else []) + [tmp]
        out = subprocess.run(cmd, capture_output=True, text=True, errors='replace').stdout.splitlines()
    finally:
        os.remove(tmp)
    if len(out) != len(names):  # just in case, one at a time
        out = []
        for n in names:
            o = subprocess.run([exe] + ([flags] if flags else []) + [n], capture_output=True, text=True,
                               errors='replace').stdout
            m = re.search(r'is :- "(.*)"', o)
            out.append(m.group(1) if m else n)
    return [o.strip() if o.strip() != n else '' for o, n in zip(out, names)]


def anon_fix(dec):
    # VC6 encodes the anonymous namespace as ?%<path to .cpp><hash>; undname does not understand it.
    return re.sub(r'\?%[^@]*', '?A0x0', dec)


def c_name(dec):
    """Name and calling convention of a C symbol (without '?')."""
    m = re.fullmatch(r'@(.+)@(\d+)', dec)
    if m:
        return m.group(1), '__fastcall'
    m = re.fullmatch(r'_(.+)@(\d+)', dec)
    if m:
        return m.group(1), '__stdcall'
    if dec.startswith('__h3cg$'):  # homm3-decomp internal names for compiler-generated code
        return dec, ''
    if dec.startswith('_'):
        return dec[1:], '__cdecl'
    return dec, ''


def ghidra_name(qual):
    q = qual.replace("`anonymous namespace'", 'anonymous_namespace')
    return re.sub(r'\s+', '_', q.strip())


def split_top(q):
    """Splits 'A<x::y>::B::m' at '::' outside <> and (); 'operator<<' etc. is always the last part."""
    parts, depth, cur, i = [], 0, '', 0
    while i < len(q):
        if not cur and q.startswith('operator', i):
            cur = q[i:]
            break
        c = q[i]
        if c in '<(':
            depth += 1
        elif c in '>)':
            depth -= 1
        if depth == 0 and q.startswith('::', i):
            parts.append(cur)
            cur, i = '', i + 2
            continue
        cur += c
        i += 1
    parts.append(cur)
    return parts


def first_conv(full):
    depth = 0
    for i, c in enumerate(full):
        if c == '(':
            depth += 1
        elif c == ')':
            depth -= 1
        elif depth == 0 and full.startswith('__', i):
            m = CONV_RE.match(full, i)
            if m:
                return m.group(0)
    m = CONV_RE.search(full)
    return m.group(0) if m else ''


def kind_of(dec, qual):
    if dec.startswith('??0'):
        return 'ctor'
    if dec.startswith('??1'):
        return 'dtor'
    if dec.startswith('??_G'):
        return 'scalar_deleting_dtor'
    if dec.startswith('??_E'):
        return 'vector_deleting_dtor'
    if dec.startswith('??'):
        return 'operator'
    if dec.startswith('__h3cg$'):
        return 'compiler_generated'
    if dec.startswith('?'):
        return 'method' if len(split_top(qual)) > 1 else 'function'
    return 'function'


def demangle_all(exe, decs):
    """decorated -> (qual_raw, ghidra_name, demangled, convention, kind)."""
    cpp = sorted({d for d in decs if d.startswith('?')})
    fixed = [anon_fix(d) for d in cpp]
    full = dict(zip(cpp, undname_batch(exe, fixed)))
    only = dict(zip(cpp, undname_batch(exe, fixed, '0x1000')))
    out = {}
    for d in decs:
        if d.startswith('?'):
            q = only.get(d) or ''
            if not q:  # undname was not found / could not parse it: the name stays decorated, Ghidra will parse it itself
                out[d] = (d, d, '', '', kind_of(d, d))
                continue
            f = full.get(d, '').replace('A0x0::', "`anonymous namespace'::")
            out[d] = (q, ghidra_name(q), f, first_conv(f), kind_of(d, q))
        else:
            n, conv = c_name(d)
            out[d] = (n, n, '', conv, kind_of(d, n))
    return out


# ---------------------------------------------------------------- comparison with H3API

CTOR_LIKE = {'construct', 'constructor', 'create', 'init', 'initiate', 'initialize'}
DTOR_LIKE = {'destroy', 'destructor', 'dtor'}


def method_key(qual):
    parts = split_top(qual)
    cls = parts[-2] if len(parts) > 1 else ''
    m = parts[-1]
    m = re.sub(r'_maybe$', '', m)
    m = re.sub(r'_[0-9A-Fa-f]{8}$', '', m)
    if re.match(r'v[A-Z]', m):
        m = m[1:]
    cls_simple = re.sub(r'<.*', '', cls)
    if m.startswith('~'):
        return 'dtor', ''
    if cls_simple and m == cls_simple:
        return 'ctor', ''
    low = re.sub(r'[^a-z0-9]', '', m.lower())
    if low in CTOR_LIKE:
        return 'ctor_like', low
    if low in DTOR_LIKE:
        return 'dtor_like', low
    return 'method', low


def same_meaning(h3_name, qual, kind):
    hk, hm = method_key(h3_name)
    if kind == 'ctor':
        return hk in ('ctor', 'ctor_like')
    if kind in ('dtor', 'scalar_deleting_dtor', 'vector_deleting_dtor'):
        return hk in ('dtor', 'dtor_like')
    _, dm = method_key(qual)
    if not hm or not dm:
        return False
    if hm == dm:
        return True
    a, b = sorted((hm, dm), key=len)
    return len(a) >= 4 and a in b


# ---------------------------------------------------------------- address porting

class Transfer:
    """GOG VA -> address in the build: the match_builds map + verified shifts of neighbors."""

    def __init__(self, fmap, gog_feat, gimg, timg):
        self.res = {g: dict(t=r['t'], method=r['method'], conf=r['conf']) for g, r in fmap.items()}
        self.keys = sorted(self.res)
        self.used = {r['t'] for r in self.res.values()}
        self.gstarts = sorted(gog_feat)
        self.gfeat = gog_feat
        self.gimg, self.timg = gimg, timg

    def containing_gog(self, va):
        i = bisect.bisect_right(self.gstarts, va) - 1
        if i >= 0:
            g = self.gstarts[i]
            if g < va < g + max(self.gfeat[g]['size'], 1):
                return g
        return None

    def locate(self, va, size):
        if va in self.res:
            return self.res[va], None
        if not (self.gimg and self.timg):
            return None, 'no_exe'
        i = bisect.bisect_left(self.keys, va)
        prev = self.keys[i - 1] if i > 0 else None
        nxt = self.keys[i] if i < len(self.keys) else None
        lo = self.res[prev]['t'] if prev is not None else 0
        hi = self.res[nxt]['t'] if nxt is not None else 1 << 32
        deltas = []
        g = self.containing_gog(va)
        if g is not None and g in self.res:
            deltas.append((self.res[g]['t'] - g, 'inside_delta'))
        if prev is not None:
            deltas.append((lo - prev, 'neighbor_delta'))
        if nxt is not None:
            deltas.append((hi - nxt, 'neighbor_delta'))
        reason, seen = 'no_anchor', set()
        for d, how in deltas:
            if d in seen:
                continue
            seen.add(d)
            t = va + d
            if not (lo < t < hi):
                reason = 'order'
                continue
            if t in self.used:
                reason = 'target_taken'
                continue
            if equivalent(self.gimg, va, self.timg, t, size):
                rec = dict(t=t, method=how + '_verified', conf='high' if size >= 5 else 'medium')
                self.res[va] = rec
                bisect.insort(self.keys, va)
                self.used.add(t)
                return rec, None
            reason = 'bytes_differ'
        rec, why = self.search(va, size)
        return (rec, None) if rec else (None, why if reason in ('no_anchor', 'order', 'bytes_differ') else reason)

    @staticmethod
    def _hits(img, anchor, lo, check, limit=4):
        hits = []
        for sva, ssz, roff, rsize, ch in img.secs:
            if not ch & 0x20000020:
                continue
            data = img.b[roff:roff + rsize]
            j = data.find(anchor)
            while j >= 0 and len(hits) <= limit:
                if check(sva + j - lo):
                    hits.append(sva + j - lo)
                j = data.find(anchor, j + 1)
        return hits

    def search(self, va, size, min_size=12):
        """Search for the body across the whole code of the build (the linker lays out template COMDATs differently): the longest stretch
        without addresses is the anchor, candidates are verified byte by byte. The body must be unique both in GOG and in the build
        (the linker may have folded identical bodies of different functions into one copy with /OPT:ICF)."""
        if size < min_size:
            return None, 'too_small'
        a = self.gimg.read(va, size)
        if a is None:
            return None, 'no_bytes'
        mask = [False] * size
        for s in range(size - 3):
            v = struct.unpack_from('<I', a, s)[0]
            op = a[s - 1] if s else 0
            if self.gimg.in_image(v) or op in (0xE8, 0xE9) or (s >= 2 and a[s - 2] == 0x0F and 0x80 <= op <= 0x8F):
                for k in range(s, s + 4):
                    mask[k] = True
        best, cur = (0, 0), None
        for i in range(size + 1):
            if i < size and not mask[i]:
                cur = i if cur is None else cur
            elif cur is not None:
                if i - cur > best[1] - best[0]:
                    best = (cur, i)
                cur = None
        lo, hi = best
        if hi - lo < 8:
            return None, 'too_generic'
        anchor = a[lo:hi]
        own = self._hits(self.gimg, anchor, lo, lambda g: equivalent(self.gimg, va, self.gimg, g, size))
        if own != [va]:
            return None, 'duplicate_in_gog'
        hits = self._hits(self.timg, anchor, lo, lambda t: equivalent(self.gimg, va, self.timg, t, size))
        free = [t for t in hits if t not in self.used]
        if not hits:
            return None, 'not_found'
        if len(hits) > 1:
            return None, 'ambiguous'
        if not free:
            return None, 'target_taken'
        rec = dict(t=free[0], method='search_verified', conf='high' if size >= 32 else 'medium')
        self.res[va] = rec
        bisect.insort(self.keys, va)
        self.used.add(free[0])
        return rec, None


def target_func_state(tfeat, tstarts, t):
    if t in tfeat:
        return 'start', tfeat[t]['size']
    i = bisect.bisect_right(tstarts, t) - 1
    if i >= 0 and tstarts[i] < t < tstarts[i] + tfeat[tstarts[i]]['size']:
        return f'inside {hx(tstarts[i])}', None
    return 'none', None


def size_class(tfeat, tstarts, t, tsize, size):
    """Size comparison of homm3-decomp (the function inventory) and the Ghidra function in the build:
    yes; catch — the difference is only in catch blocks/funclets (in Ghidra these are separate Catch@/Unwind@); data — the inventory is
    longer, but there are no other functions inside (jump tables and data after the code); split — another Ghidra function
    starts inside; merged — the Ghidra function is longer (merged with the next one); '' — there is no Ghidra function at the address."""
    if tsize is None or size is None:
        return ''
    if tsize == size:
        return 'yes'
    if tsize > size:
        return 'merged'
    k, funclet = bisect.bisect_right(tstarts, t), False
    while k < len(tstarts) and tstarts[k] < t + size:
        if tfeat[tstarts[k]]['name'].startswith(('Catch@', 'Unwind@')):
            funclet = True
        else:
            return 'split'
        k += 1
    return 'catch' if funclet else 'data'


# ---------------------------------------------------------------- main

def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--root', default=os.path.normpath(os.path.join(here, '..', '..')))
    ap.add_argument('--decomp', default='Reference/homm3-decomp')
    ap.add_argument('--match-dir', default='re/match')
    ap.add_argument('--out-dir', default='re/match')
    ap.add_argument('--h3api-dir', default='re/h3api')
    ap.add_argument('--classes-dir', default='re/classes')
    ap.add_argument('--gog-exe', default='Reference/GOG_Complete/Heroes3_GOG_Complete.exe')
    ap.add_argument('--eng-exe', default='Reference/SoD32_ENG_HD/Heroes3_ENG_HD.exe')
    ap.add_argument('--rus-exe', default='Original/Heroes3.exe')
    ap.add_argument('--undname', default=None)
    ap.add_argument('--stats', default=None, help='where to write the summary (JSON)')
    a = ap.parse_args()
    P = lambda p: p if os.path.isabs(p) else os.path.join(a.root, p)
    D = lambda p: os.path.join(P(a.decomp), p)

    # --- homm3-decomp
    baseline = read_tsv(D('config/match_baseline.tsv'), header=False)  # unit fn cur max hist rva src_hash
    census = {int(r['rva'], 16) + BASE: int(r['size']) for r in read_tsv(D('config/retail/functions.tsv'))}
    runtime = read_tsv(D('config/retail/runtime-functions.tsv'))
    zlib = read_tsv(D('config/retail/zlib-map.tsv'))
    vtables = read_tsv(D('config/retail/vtables.tsv'))
    review = read_tsv(D('docs/matching/function-name-review.tsv'))
    for r in baseline:
        assert int(r[5], 16) < BASE, 'match_baseline: RVAs were expected'
    zlib_funcs = {int(r['rva'], 16) + BASE: r for r in zlib if r['kind'] == 'func'}

    # --- GOG function names: va -> record
    names = {}
    for unit, dec, _cur, _max, _hist, rva, _hash in baseline:
        va = int(rva, 16) + BASE
        names[va] = dict(va=va, dec=dec, unit=unit, src='zlib' if va in zlib_funcs else 'baseline', label='',
                         size=census.get(va), name_kind='')
    # runtime: the name is the runtime-map label if it is a real one; otherwise the symbol of the first COFF section; a piece of a foreign section gets _partN
    first_of_section, part_no = {}, collections.Counter()
    for r in sorted(runtime, key=lambda r: int(r['rva'], 16)):
        va = int(r['rva'], 16) + BASE
        label, sym = r['name'], r['symbol']
        sec = re.split(r'[;, ]+', r['sections'])[0]
        placeholder = re.match(r'(cxx|crt)_|cinit\d+_', label) is not None
        if not placeholder:
            dec, nk = label, ('exact' if label == sym else 'label')
        elif sec not in first_of_section:
            dec, nk = sym, 'section'
        else:
            part_no[sec] += 1
            dec, nk = sym, f'part{part_no[sec]}'
        first_of_section.setdefault(sec, va)
        names[va] = dict(va=va, dec=dec, unit=f"{r['library']}:{r['member']}", src='runtime', label=label,
                         size=int(r['size']), name_kind=nk, library=r['library'], member=r['member'], symbol=sym)

    und = find_undname(a.undname)
    print('undname:', 'found' if und else 'NOT FOUND (demangled column will be empty)')
    dm = demangle_all(und, [n['dec'] for n in names.values()])
    for n in names.values():
        q, gname, full, conv, kind = dm[n['dec']]
        if n['src'] == 'runtime':
            if re.fullmatch(r'_\$E\d+', n['dec']):  # dynamic object initializer: $E<n> is unique only within an .obj
                gname = q = re.sub(r'\.obj$', '', n['member']) + '_' + n['dec'][1:]
            if n['name_kind'].startswith('part'):
                gname = gname + '_' + n['name_kind']
        n.update(qual=q, name=gname, demangled=full, conv=conv, kind=kind)

    # --- review: direct VAs and names without a VA
    rv_va, rv_name = collections.defaultdict(list), collections.defaultdict(list)
    for r in review:
        (rv_va[int(r['windows_va'], 16)] if r['windows_va'] else rv_name[r['reviewed_name']]).append(r['decision'])
    by_qual = collections.defaultdict(list)
    for n in names.values():
        if n['src'] != 'runtime':
            by_qual[n['qual']].append(n['va'])
    review_hits = collections.Counter()
    for va, ds in rv_va.items():
        if va in names:
            names[va]['review'] = '/'.join(sorted(set(ds)))
            review_hits['by_va'] += 1
        else:
            review_hits['va_not_in_baseline'] += 1
    # Rows without a VA are declarations without their own body in the exe (inlined by the compiler): nothing to port.
    for nm, ds in rv_name.items():
        review_hits['without_va'] += len(ds)
        review_hits['without_va_name_in_baseline'] += len(ds) if nm in by_qual else 0
    for n in names.values():
        if n.get('review') and n['src'] == 'baseline':
            n['src'] = 'review'

    # --- project data
    gog_feat = read_jsonl(P(os.path.join(a.match_dir, 'features_gog.jsonl')))
    exe = {}
    for key, path in (('gog', a.gog_exe), ('eng', a.eng_exe), ('rus', a.rus_exe)):
        exe[key] = Image(P(path)) if os.path.isfile(P(path)) else None
        print(f'{key} exe:', 'ok' if exe[key] else 'missing (byte verification off)')
    h3 = {'eng': read_csv(P(os.path.join(a.h3api_dir, 'h3api_symbols.csv'))),
          'rus': read_csv(P(os.path.join(a.h3api_dir, 'h3api_symbols_rus.csv')))}
    h3f = {b: {int(r['address'], 16): r for r in h3[b] if r['kind'] == 'func'} for b in BUILDS}
    h3v = {b: {int(r['address'], 16): r['name'].replace('::vftable', '') for r in h3[b] if r['kind'] == 'vtable'}
           for b in BUILDS}
    plan = read_csv(P(os.path.join(a.classes_dir, 'game_classes_plan.csv')))
    plan_func = {int(r['address'], 16): r for r in plan if r['kind'] == 'func'}
    plan_vt = {int(r['address'], 16): r['name'].replace('::vftable', '') for r in plan if r['kind'] == 'vtable'}
    our_vt = {int(r['address'], 16): r for r in read_csv(P(os.path.join(a.classes_dir, 'vftables.csv')))}

    tr, tfeat, tstarts, dmaps = {}, {}, {}, {}
    for b in BUILDS:
        fm = {int(r['eng'], 16): dict(t=int(r['rus'], 16), method=r['method'], conf=r['confidence'])
              for r in read_csv(P(os.path.join(a.match_dir, f'gog_{b}_map.csv')))}
        tfeat[b] = read_jsonl(P(os.path.join(a.match_dir, f'features_{b}.jsonl')))
        tstarts[b] = sorted(tfeat[b])
        tr[b] = Transfer(fm, gog_feat, exe['gog'], exe[b])
        dmaps[b] = {int(r['eng'], 16): (int(r['rus'], 16), float(r['agree']))
                    for r in read_csv(P(os.path.join(a.match_dir, f'gog_{b}_data_map.csv')))}

    stats = {'inputs': dict(baseline=len(baseline), runtime=len(runtime), zlib_funcs=len(zlib_funcs),
                            zlib_data=sum(r['kind'] == 'data' for r in zlib), vtables=len(vtables),
                            review_rows=len(review), census=len(census), review_hits=dict(review_hits),
                            review_decisions=dict(collections.Counter(r['decision'] for r in review)))}
    out_dir = P(a.out_dir)
    os.makedirs(out_dir, exist_ok=True)

    # porting into both builds (RUS is needed for ENG too: the classes in re/classes are marked up by RUS addresses)
    located, unmapped = {b: {} for b in BUILDS}, {b: {} for b in BUILDS}
    for b in BUILDS:
        for va in sorted(names):
            rec, why = tr[b].locate(va, names[va]['size'] or 1)
            if rec:
                located[b][va] = rec
            else:
                unmapped[b][va] = why

    for b in BUILDS:
        timg, gimg = exe[b], exe['gog']
        st = collections.defaultdict(collections.Counter)
        rows = []
        for va, rec in located[b].items():
            n = names[va]
            t = rec['t']
            state, tsize = target_func_state(tfeat[b], tstarts[b], t)
            size_match = size_class(tfeat[b], tstarts[b], t, tsize, n['size'])
            code = '' if not (gimg and timg) else ('equal' if equivalent(gimg, va, timg, t, n['size'] or 1) else 'differs')
            h = h3f[b].get(t)
            rus_t = located['rus'].get(va, {}).get('t')
            pl = plan_func.get(rus_t) if rus_t is not None else None
            note = [f"runtime_{n['name_kind']}"] if n['src'] == 'runtime' else []
            if pl and pl['type'] in ('ctor', 'dtor'):
                ok = (pl['type'] == 'ctor' and n['kind'] == 'ctor') or \
                     (pl['type'] == 'dtor' and n['kind'] in ('dtor', 'scalar_deleting_dtor', 'vector_deleting_dtor'))
                note.append(f"plan_{pl['type']}_{'agrees' if ok else 'mismatch'}")
            if h:
                dec = 'same' if same_meaning(h['name'], n['qual'], n['kind']) else 'differs'
            else:
                dec = 'new'
            rows.append(dict(address=hx(t), gog_address=hx(va), decorated=n['dec'], name=n['name'],
                             demangled=n['demangled'], convention=n['conv'], kind=n['kind'], source=n['src'],
                             review=n.get('review', ''), unit=n['unit'], method=rec['method'], confidence=rec['conf'],
                             gog_size=n['size'] if n['size'] is not None else '', target_size=tsize if tsize else '',
                             size_match=size_match, code=code, target_func=state,
                             h3api_name=h['name'] if h else '', h3api_confidence=h['confidence'] if h else '',
                             class_plan_name=pl['name'] if pl else '', decision=dec, note=';'.join(note)))
        # conflicts: several names for one address; one decorated name at several addresses
        by_t, by_dec = collections.defaultdict(set), collections.defaultdict(set)
        for r in rows:
            by_t[r['address']].add(r['name'])
            by_dec[(r['decorated'], r['name'])].add(r['address'])
        for r in rows:
            why = []
            if len(by_t[r['address']]) > 1:
                why.append('several_names_one_address')
            if len(by_dec[(r['decorated'], r['name'])]) > 1:
                why.append('one_name_several_addresses')
            if why:
                r['decision'] = 'conflict'
                r['note'] = ';'.join(filter(None, [r['note']] + why))
        rows.sort(key=lambda r: int(r['address'], 16))
        cols = ['address', 'gog_address', 'decorated', 'name', 'demangled', 'convention', 'kind', 'source', 'review',
                'unit', 'method', 'confidence', 'gog_size', 'target_size', 'size_match', 'code', 'target_func',
                'h3api_name', 'h3api_confidence', 'class_plan_name', 'decision', 'note']
        with open(os.path.join(out_dir, f'homm3decomp_functions_{b}.csv'), 'w', newline='', encoding='utf-8') as f:
            w = csv.DictWriter(f, fieldnames=cols)
            w.writeheader()
            w.writerows(rows)

        for r in rows:
            s = r['source']
            st['by_source'][s] += 1
            st['decision'][r['decision']] += 1
            st[f'decision_{s}'][r['decision']] += 1
            st['confidence'][r['confidence']] += 1
            st['method'][r['method']] += 1
            st['target_func'][r['target_func'].split()[0]] += 1
            st['size_match'][r['size_match'] or 'n/a'] += 1
            st['code'][r['code'] or 'n/a'] += 1
            for x in r['note'].split(';'):
                if x:
                    st['note'][x] += 1
        for va, why in unmapped[b].items():
            st['unmapped_' + names[va]['src']][why] += 1
            st['unmapped_gog_ghidra'][('gog_func_start' if va in gog_feat else 'not_gog_func_start')] += 1
        h3_at = {int(r['address'], 16) for r in rows}
        st['h3api_funcs']['total'] = len(h3f[b])
        st['h3api_funcs']['with_homm3_name'] = sum(1 for x in h3f[b] if x in h3_at)
        stats[b] = {k: dict(v) for k, v in st.items()}
        stats[b]['examples_differs'] = [(r['address'], r['h3api_name'], r['name']) for r in rows
                                        if r['decision'] == 'differs']
        stats[b]['examples_same'] = [(r['address'], r['h3api_name'], r['name']) for r in rows
                                     if r['decision'] == 'same']
        stats[b]['h3api_without_homm3'] = [(hx(x), h3f[b][x]['name']) for x in sorted(h3f[b]) if x not in h3_at]
        stats[b]['conflicts'] = [(r['address'], r['name'], r['note']) for r in rows if r['decision'] == 'conflict']
        stats[b]['plan_mismatch'] = [(r['address'], r['class_plan_name'], r['name']) for r in rows
                                     if 'mismatch' in r['note']]
        stats[b]['unmapped_examples'] = [(hx(va), names[va]['name'], names[va]['src'], why)
                                         for va, why in sorted(unmapped[b].items())]
        stats[b]['code_differs'] = [(r['address'], r['name'], r['method']) for r in rows if r['code'] == 'differs']

    # --- vftable
    def map_slot(b, s):
        rec = located[b].get(s) or tr[b].res.get(s)
        if rec is None and s in census:
            rec, _ = tr[b].locate(s, census[s])
        return rec['t'] if rec else None

    # Pass 1 — an address from the data map whose known slots all matched (GOG slots ported through the function map).
    # Pass 2 — the remaining tables between already found neighbors (in .rdata they lie in the same order): the neighbors' shift,
    # the data map or the single full match when searching by slots. If there is no full match, a partial one:
    # the linker folds slot 0 (??_G) and small methods (/OPT:ICF) differently in different builds.
    vt_dec = {}
    for v in vtables:  # the class name from vtables.tsv is the middle of the symbol ??_7<class>@@6B@ (or a whole local ??_S...)
        c = v['class']
        vt_dec[c] = c if c.startswith('??_') else f'??_7{c}@@6B@'
    vt_q = dict(zip(vt_dec.values(), undname_batch(und, [anon_fix(d) for d in vt_dec.values()], '0x1000')))
    vt_name = {}
    for c, d in vt_dec.items():
        q = re.sub(r"::`(local )?vftable'(\{for `[^']*'\})?$", '', vt_q.get(d) or '')
        vt_name[c] = ghidra_name(q) if q else c

    vt_res = {b: {} for b in BUILDS}
    vt_order = sorted(int(v['rva'], 16) + BASE for v in vtables)
    vt_n = {int(v['rva'], 16) + BASE: int(v['function_count']) for v in vtables}
    for b in BUILDS:
        timg, gimg = exe[b], exe['gog']
        info = {}
        for gva in vt_order:
            gslots = [gimg.u32(gva + 4 * i) for i in range(vt_n[gva])] if gimg else []
            mslots = [map_slot(b, s) if s is not None else None for s in gslots]
            info[gva] = [(i, t) for i, t in enumerate(mslots) if t is not None]

        def score(gva, c):
            return sum(1 for i, t in info[gva] if timg.u32(c + 4 * i) == t) if timg else 0

        taken, res = set(), vt_res[b]
        for gva in vt_order:
            dm_ = dmaps[b].get(gva)
            if dm_ and dm_[1] >= 0.8 and dm_[0] not in taken:
                sc = score(gva, dm_[0])
                if not timg or (info[gva] and sc == len(info[gva])):
                    res[gva] = dict(t=dm_[0], method='data_map' if timg else 'data_map_unverified', eq=sc,
                                    known=len(info[gva]))
                    taken.add(dm_[0])
        for _ in range(3):
            for idx, gva in enumerate(vt_order):
                if gva in res or not timg:
                    continue
                known = info[gva]
                prev = next((g for g in reversed(vt_order[:idx]) if g in res), None)
                nxt = next((g for g in vt_order[idx + 1:] if g in res), None)
                lo = res[prev]['t'] if prev else 0
                hi = res[nxt]['t'] if nxt else 1 << 32
                deltas = collections.Counter(res[g]['t'] - g for g in (prev, nxt) if g)
                cands = [(gva + d, 'neighbor_delta') for d, _ in deltas.most_common()]
                dm_ = dmaps[b].get(gva)
                if dm_ and dm_[1] >= 0.8:
                    cands.append((dm_[0], 'data_map'))
                if known:
                    i0, t0 = known[0]
                    hits = sorted({p - 4 * i0 for p in timg.dword_index().get(t0, [])})
                    hits = [c for c in hits if lo < c < hi and c not in taken and score(gva, c) == len(known)]
                    if len(hits) == 1 and len(known) >= 2:
                        cands.append((hits[0], 'slot_search'))
                cands = [(c, h) for c, h in cands if lo < c < hi and c not in taken]
                ev = [(c, h, score(gva, c)) for c, h in cands]
                pick = next(((c, h, sc) for c, h, sc in ev if known and sc == len(known)), None)
                if pick is None:
                    agree = len(deltas) == 1 and prev and nxt
                    pick = next(((c, h + '_partial', sc) for c, h, sc in ev if h != 'slot_search' and
                                 ((sc >= 1 and 2 * sc >= len(known)) or (not known and agree))), None)
                if pick:
                    res[gva] = dict(t=pick[0], method=pick[1], eq=pick[2], known=len(known))
                    taken.add(pick[0])
        for gva in vt_order:
            res.setdefault(gva, None)

    for b in BUILDS:
        st = collections.Counter()
        rows = []
        for v in vtables:
            gva, n = int(v['rva'], 16) + BASE, int(v['function_count'])
            res = vt_res[b][gva]
            if not res:
                st['unmapped'] += 1
                continue
            rus = vt_res['rus'][gva]
            rus_t = rus['t'] if rus else None
            ours = our_vt.get(rus_t) if rus_t is not None else None
            our_slots = int(ours['slots']) if ours else None
            row = dict(address=hx(res['t']), gog_address=hx(gva), class_name=v['class'], name=vt_name[v['class']],
                       decorated=vt_dec[v['class']], slots=n,
                       slots_verified=f"{res['eq']}/{res['known']}" if exe[b] else '', method=res['method'],
                       h3api_class=h3v[b].get(res['t'], ''), rus_address=hx(rus_t) if b != 'rus' else '',
                       our_class=plan_vt.get(rus_t, '') if rus_t is not None else '',
                       our_slots=our_slots if our_slots is not None else '',
                       slots_match='' if our_slots is None else ('yes' if our_slots == n else 'no'))
            rows.append(row)
            st['mapped'] += 1
            st['method_' + res['method']] += 1
            st['slots_fully_verified'] += int(res['known'] > 0 and res['eq'] == res['known'])
            st['slots_match_' + (row['slots_match'] or 'no_our_vtable')] += 1
            if row['our_class']:
                st['our_class_auto' if re.search(r'_[0-9A-F]{8}$', row['our_class']) else 'our_class_named'] += 1
        tcount = collections.Counter(r['address'] for r in rows)
        st['duplicate_targets'] = sum(1 for c in tcount.values() if c > 1)
        rows.sort(key=lambda r: int(r['address'], 16))
        cols = ['address', 'gog_address', 'class_name', 'name', 'decorated', 'slots', 'slots_verified', 'method',
                'h3api_class', 'rus_address', 'our_class', 'our_slots', 'slots_match']
        if b == 'rus':
            cols.remove('rus_address')
        with open(os.path.join(out_dir, f'homm3decomp_vtables_{b}.csv'), 'w', newline='', encoding='utf-8') as f:
            w = csv.DictWriter(f, fieldnames=cols, extrasaction='ignore')
            w.writeheader()
            w.writerows(rows)
        covered = {vt_res['rus'][int(v['rva'], 16) + BASE]['t'] for v in vtables if vt_res['rus'][int(v['rva'], 16) + BASE]}
        stats[b]['vtables'] = dict(st)
        stats[b]['vtables']['our_vftables_total'] = len(our_vt)
        stats[b]['vtables']['our_vftables_covered'] = sum(1 for x in our_vt if x in covered)
        stats[b]['vtables_slot_mismatch'] = [(r['address'], r['class_name'], r['slots'], r['our_class'], r['our_slots'])
                                            for r in rows if r['slots_match'] == 'no']
        stats[b]['vtables_partial'] = [(r['address'], r['class_name'], r['slots_verified'], r['method']) for r in rows
                                       if r['slots_verified'] and r['slots_verified'].split('/')[0] != r['slots_verified'].split('/')[1]]
        stats[b]['vtables_unmapped'] = [(hx(int(v['rva'], 16) + BASE), v['class']) for v in vtables
                                        if not vt_res[b][int(v['rva'], 16) + BASE]]
        stats[b]['our_vtables_not_covered'] = [(hx(x), plan_vt.get(x, '')) for x in sorted(our_vt) if x not in covered]

    # --- runtime (CRT/STL) + zlib
    for b in BUILDS:
        timg, gimg = exe[b], exe['gog']
        rows, st = [], collections.Counter()
        fun_rows = {int(r['gog_address'], 16): r for r in read_csv(os.path.join(out_dir, f'homm3decomp_functions_{b}.csv'))}
        for va, n in sorted(names.items()):
            if n['src'] not in ('runtime', 'zlib'):
                continue
            fr = fun_rows.get(va)
            if n['src'] == 'zlib':
                z = zlib_funcs[va]
                lib, obj, label, nk = 'zlib-1.1.3', z['unit'], '', 'exact'
            else:
                lib, obj, label, nk = n['library'], n['member'], n['label'], n['name_kind']
            rows.append(dict(address=fr['address'] if fr else '', gog_address=hx(va), kind='func', name=n['name'],
                             decorated=n['dec'], label=label, name_kind=nk, library=lib, object=obj, size=n['size'],
                             method=fr['method'] if fr else '', confidence=fr['confidence'] if fr else '',
                             code=fr['code'] if fr else '', h3api_name=fr['h3api_name'] if fr else ''))
            st[f"{lib}_{'mapped' if fr else 'unmapped'}"] += 1
            if fr and fr['h3api_name']:
                st['with_h3api_name'] += 1
        dkeys = sorted(dmaps[b])
        for z in zlib:
            if z['kind'] != 'data':
                continue
            va, size = int(z['rva'], 16) + BASE, int(z['size'])
            cands = []
            if va in dmaps[b]:
                cands.append((dmaps[b][va][0], 'data_map'))
            j = bisect.bisect_left(dkeys, va)
            for k in (j - 1, j):
                if 0 <= k < len(dkeys):
                    c = va + dmaps[b][dkeys[k]][0] - dkeys[k]
                    if all(c != x for x, _ in cands):
                        cands.append((c, 'neighbor_delta'))
            got = None
            for c, how in cands:
                if gimg and timg:
                    if equivalent(gimg, va, timg, c, size):
                        got = (c, how + '_verified', 'high')
                        break
                elif how == 'data_map':
                    got = (c, how, 'medium')
                    break
            n, _ = c_name(z['name'])
            rows.append(dict(address=hx(got[0]) if got else '', gog_address=hx(va), kind='data', name=n,
                             decorated=z['name'], label='', name_kind='exact', library='zlib-1.1.3', object=z['unit'],
                             size=size, method=got[1] if got else '', confidence=got[2] if got else '',
                             code='equal' if got and got[1].endswith('verified') else '', h3api_name=''))
            st[f"zlib_data_{'mapped' if got else 'unmapped'}"] += 1
        rows.sort(key=lambda r: (r['address'] == '', int(r['address'], 16) if r['address'] else int(r['gog_address'], 16)))
        cols = ['address', 'gog_address', 'kind', 'name', 'decorated', 'label', 'name_kind', 'library', 'object', 'size',
                'method', 'confidence', 'code', 'h3api_name']
        with open(os.path.join(out_dir, f'homm3decomp_runtime_{b}.csv'), 'w', newline='', encoding='utf-8') as f:
            w = csv.DictWriter(f, fieldnames=cols)
            w.writeheader()
            w.writerows(rows)
        stats[b]['runtime'] = dict(st)
        stats[b]['runtime_name_kinds'] = dict(collections.Counter(r['name_kind'] for r in rows))
        stats[b]['runtime_h3api'] = [(r['address'], r['h3api_name'], r['name']) for r in rows if r['h3api_name']]

    for b in BUILDS:
        s = stats[b]
        print(f'== {b}: functions {sum(s["by_source"].values())} {s["by_source"]}')
        print('   decision', s['decision'], '| conf', s['confidence'], '| code', s['code'], '| size', s['size_match'])
        print('   target_func', s['target_func'], '| h3api', s['h3api_funcs'])
        print('   unmapped', {k: v for k, v in s.items() if k.startswith('unmapped_') and isinstance(v, dict)})
        print('   vtables', s['vtables'])
        print('   runtime', s['runtime'])
    if a.stats:
        with open(a.stats, 'w', encoding='utf-8') as f:
            json.dump(stats, f, ensure_ascii=False, indent=1)


if __name__ == '__main__':
    main()
