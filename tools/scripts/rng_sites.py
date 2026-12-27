"""RNG call-site audit: every call of the game's random number generator in the original and in our port.

The original (GOG HEROES3.EXE) has one generator, the CRT's rand (holdrand in the per-thread data). It is reached by
  random     0x50b230  random(min, max), __fastcall (ECX = min, EDX = max); homm3-decomp's sRandom shares its code
  safeRandom 0x50b1d0  random, or the clock in a network game
  rand       0x617e5c  the CRT's rand, called directly (`rand() % n`, the RMG, TPickANumber::pick, ...)
  sRand      0x50c5f0  srand + g_randomSeed
  srand      0x617e4f  the CRT's srand, called directly (the RMG's constructor, the kb window)
A site is one CALL instruction to one of them, outside the wrappers themselves (random's and safeRandom's own call of
rand, sRand's of srand).

Our side: every call of h3::Random (Range, Next, Seed), MultiplayerRandom, the combat screen's SafeRandom, the sound
manager's host Random, SRand, and std::rand (always a finding: a generator apart from the game's).

Matching: per original caller function, its sites (in address order) are matched in order with the RNG calls of our
functions that claim that original (`// <name> GOG 0x...` above the definition, see callgraph_audit.py), by range. A
`rng: GOG 0x<site>` comment on our call's line (or the line above) binds it to that site explicitly. Statuses:
  matched      the same range on both sides (or the range is a register / an expression on one side: `unchecked`)
  range        both ranges are constants and differ
  missing      an original site no RNG call of our port answers (the port inlines it in another function, or the
               call really is missing: triage)
  unported     the caller is not attributed to one of our functions (module-level port, UI, or not ported)
  extra        our call that no original site of the functions it claims answers
  crt          our call of std::rand (never the game's generator)
Rows are triaged in re/audit/rng_triage.csv (site or our file:function key, verdict, note); `--check` fails on a row
whose status is missing / range / extra / crt and which has no triage verdict.

The original's sites come from re/audit/rng_sites_gog.csv, extracted once from the Ghidra project:
  ExportInstructions.java over the callers (the functions whose features_gog.jsonl calls name a target), then
  python -I tools/scripts/rng_sites.py --from-ghidra <out.jsonl>

Outputs: re/audit/rng_sites.csv (one row per site), re/audit/rng_summary.md.

Usage:
  python -I tools/scripts/rng_sites.py [--root <repo>] [--decomp <homm3-decomp-src>] [--check]
  python -I tools/scripts/rng_sites.py --from-ghidra <callers.jsonl>      (rewrites re/audit/rng_sites_gog.csv)
  python -I tools/scripts/rng_sites.py --where 0x<GOG address>             (the site row(s) of one address)
"""
import argparse
import collections
import csv
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import callgraph_audit as cg  # noqa: E402

TARGETS = {0x50b230: 'random', 0x50b1d0: 'safeRandom', 0x617e5c: 'rand', 0x50c5f0: 'sRand', 0x617e4f: 'srand'}
# The wrappers' own calls of the CRT are no sites.
WRAPPERS = {0x50b230, 0x50b1d0, 0x50c5f0}
SEEDS = {'sRand', 'srand'}

REG32 = ('EAX', 'EBX', 'ECX', 'EDX', 'ESI', 'EDI', 'EBP', 'ESP')


def hexa(v):
    return '0x%08x' % v


def num(s):
    s = s.strip()
    neg = s.startswith('-')
    t = s[1:] if neg else s
    try:
        v = int(t, 16) if t.lower().startswith('0x') else int(t, 10)
    except ValueError:
        return None
    return -v if neg else v


def s32(v):
    v &= 0xffffffff
    return v - (1 << 32) if v & 0x80000000 else v


# ---------------------------------------------------------------- the original's sites (from the Ghidra export)

def reg_value(ins, i, reg):
    """The value the nearest write before instruction i leaves in `reg` (int or a short text), within the block."""
    for j in range(i - 1, max(-1, i - 40), -1):
        t = ins[j][1]
        op = t.split(' ', 1)[0]
        if op in ('CALL', 'RET'):
            return '?'
        args = t.split(' ', 1)[1] if ' ' in t else ''
        dst = args.split(',', 1)[0].strip()
        if dst != reg and not (op in ('XOR',) and args.startswith(reg + ',')):
            if op in ('CDQ',) and reg == 'EDX':
                return '?'
            if op in ('DIV', 'IDIV', 'MUL') and reg in ('EAX', 'EDX'):
                return '?'
            continue
        src = args.split(',', 1)[1].strip() if ',' in args else ''
        if op == 'MOV':
            v = num(src)
            if v is not None:
                return s32(v)
            if src in REG32:
                inner = reg_value(ins, j, src)
                return inner if isinstance(inner, int) else src.lower()
            return 'mem'
        if op == 'XOR' and src == reg:
            return 0
        if op == 'OR' and num(src) == 0xffffffff:
            return -1
        if op == 'LEA':
            m = re.fullmatch(r'\[(E[A-Z]{2}) \+ (-?0x[0-9a-f]+)\]', src)
            if m:
                base = reg_value(ins, j, m.group(1))
                if isinstance(base, int):
                    return s32(base + num(m.group(2)))
                return '%s%+d' % (m.group(1).lower(), num(m.group(2)))
            return 'lea'
        if op in ('INC', 'DEC', 'ADD', 'SUB', 'SHL', 'SAR', 'SHR', 'NEG', 'AND', 'IMUL', 'MOVSX', 'MOVZX', 'POP'):
            # Not folded: the write may sit in a loop the scan does not see.
            return op.lower()
        return '?'
    return '?'


def rand_modulus(ins, i):
    """`rand() % n` / `rand() & m` right after the call: (lo, hi) or (None, text)."""
    pending = {}
    for j in range(i + 1, min(len(ins), i + 9)):
        t = ins[j][1]
        op = t.split(' ', 1)[0]
        args = t.split(' ', 1)[1] if ' ' in t else ''
        if op == 'MOV' and ',' in args:
            d, s = [x.strip() for x in args.split(',', 1)]
            v = num(s)
            pending[d] = v if v is not None else s
        if op in ('IDIV', 'DIV'):
            src = args.strip()
            v = pending.get(src)
            if v is None and src in REG32:
                v = reg_value(ins, j, src)
            if isinstance(v, int):
                return 0, v - 1
            return None, '%% %s' % (src if not isinstance(v, str) or v in REG32 else src)
        if op == 'AND' and args.startswith('EAX,'):
            v = num(args.split(',', 1)[1])
            if v == 0x80000001:
                return 0, 1
            if v is not None and (v & (v + 1)) == 0:
                return 0, v
        if op in ('CALL', 'RET') or op.startswith('J'):
            break
    return None, 'raw'


def push_arg(ins, i):
    for j in range(i - 1, max(-1, i - 6), -1):
        t = ins[j][1]
        if t.startswith('PUSH '):
            v = num(t[5:])
            return str(s32(v)) if v is not None else t[5:].strip()
        if t.startswith('CALL'):
            break
    return '?'


def from_ghidra(root, jsonl):
    rows = []
    for line in open(jsonl, encoding='utf-8'):
        d = json.loads(line)
        if d.get('missing'):
            continue
        entry = int(d['entry'], 16)
        if entry in WRAPPERS:
            continue
        ins = d['ins']
        for i, x in enumerate(ins):
            if not x[1].startswith('CALL 0x'):
                continue
            tgt = int(x[1][5:], 16)
            kind = TARGETS.get(tgt)
            if not kind:
                continue
            lo = hi = ''
            if kind in ('random', 'safeRandom'):
                lo, hi = reg_value(ins, i, 'ECX'), reg_value(ins, i, 'EDX')
            elif kind == 'rand':
                a, b = rand_modulus(ins, i)
                lo, hi = (a, b) if a is not None else ('rand', b)
            else:
                lo = push_arg(ins, i)
            ctx = ' | '.join(y[1] for y in ins[max(0, i - 3):i])
            rows.append({'site': hexa(int(x[0], 16)), 'caller': hexa(entry), 'kind': kind, 'lo': lo, 'hi': hi,
                         'asm': ctx})
    rows.sort(key=lambda r: r['site'])
    out = root + '/re/audit/rng_sites_gog.csv'
    with open(out, 'w', newline='', encoding='utf-8') as f:
        w = csv.DictWriter(f, ['site', 'caller', 'kind', 'lo', 'hi', 'asm'], lineterminator='\n')
        w.writeheader()
        w.writerows(rows)
    print('%d original sites -> %s' % (len(rows), out))
    return 0


# ---------------------------------------------------------------- our sites

OUR_PATTERNS = [
    # (regex at the call, kind, index of lo, index of hi) - indices into the call's argument list
    (re.compile(r'(?:\.|->)\s*Range\s*\('), 'range', 0, 1),
    (re.compile(r'\bMultiplayerRandom\s*\('), 'range', 1, 2),
    (re.compile(r'\bSafeRandom\s*\('), 'range', 2, 3),
    (re.compile(r'\bhost_\s*\.\s*Random\s*\('), 'range', 0, 1),
    (re.compile(r'(?:\.|->)\s*Next\s*\(\s*\)'), 'next', None, None),
    (re.compile(r'(?:\.|->)\s*Seed\s*\('), 'seed', 0, None),
    (re.compile(r'\bSRand\s*\('), 'seed', 1, None),
    (re.compile(r'\bstd::rand\s*\(\s*\)'), 'crt', None, None),
]
SKIP_OURS = {'src/h3/core/random.h', 'src/h3/core/random.cpp'}
# Functions whose calls are definitions or forwarding, not sites (the wrappers themselves).
SKIP_FUNCS = {'Av::Random', 'SafeRandom', 'SRand', 'MultiplayerRandom'}
TAG = re.compile(r'\brng:\s*(?:GOG\s*)?((?:0x[0-9a-fA-F]{6,8}[\s,]*)+)')
CONST = re.compile(r'\b(?:constexpr|const)\s+(?:[\w:]+\s+)+?(k[A-Z]\w*)\s*=\s*(-?(?:0x[0-9a-fA-F]+|\d+))\b')
CONSTS = {}


def split_args(code, k):
    """Arguments of the call whose '(' is at code[k]."""
    depth, cur, args = 0, [], []
    for c in code[k:]:
        if c in '([{':
            depth += 1
            if depth == 1:
                continue
        elif c in ')]}':
            depth -= 1
            if depth == 0:
                args.append(''.join(cur).strip())
                return args
        elif c == ',' and depth == 1:
            args.append(''.join(cur).strip())
            cur = []
            continue
        cur.append(c)
    return args


def eval_expr(s):
    s = s.strip()
    if not s:
        return ''
    t = re.sub(r'\b(int|int32_t|uint32_t|int16_t|int8_t)\s*\(([^()]*)\)', r'\2', s)
    t = re.sub(r'\b(?:\w+::)*(k[A-Z]\w*)\b', lambda m: str(CONSTS.get(m.group(1), m.group(0))), t)
    t = re.sub(r'(?<=\d)[uUlL]+\b', '', t)
    if re.fullmatch(r'[\d\sxXa-fA-F+\-*()]+', t) and not re.search(r'[a-fA-F]', re.sub(r'0[xX][0-9a-fA-F]+', '', t)):
        try:
            return int(eval(t, {'__builtins__': {}}))  # digits and + - * only
        except Exception:
            pass
    return re.sub(r'\s+', '', s)


MAX_REACH = 3


def helper_reach(src):
    """For each function claiming no original: the originals of the claimed functions that call it (by name, at most
    MAX_REACH calls up through other unclaimed helpers)."""
    by_name = collections.defaultdict(list)
    for f in src.funcs:
        by_name[f.name].append(f)
    callers = collections.defaultdict(list)  # id(callee) -> caller funcs
    for f in src.funcs:
        for n in f.calls:
            for g in by_name.get(n, ()):
                if g is not f:
                    callers[id(g)].append(f)
    reach = {}
    for f in src.funcs:
        if f.claims:
            continue
        got, frontier, seen = set(), [f], {id(f)}
        for _ in range(MAX_REACH):
            nxt = []
            for h in frontier:
                for c in callers.get(id(h), ()):
                    if id(c) in seen:
                        continue
                    seen.add(id(c))
                    if c.claims:
                        got |= set(c.claims)
                    else:
                        nxt.append(c)
            frontier = nxt
        reach[id(f)] = got
    return reach


def read_tag(raw, line):
    """The `rng: GOG 0x.. 0x..` tag of a call: on its line, or in the block of comment lines right above it (the
    addresses may wrap onto the following comment lines)."""
    if 1 <= line <= len(raw):
        t = TAG.search(raw[line - 1])
        if t:
            return [int(x, 16) for x in re.findall(r'0x[0-9a-fA-F]+', t.group(1))]
    block = []
    ln = line - 1
    while ln >= 1 and raw[ln - 1].strip().startswith('//') and len(block) < 6:
        block.insert(0, raw[ln - 1])
        ln -= 1
    for k, text in enumerate(block):
        t = TAG.search(text)
        if t:
            got = re.findall(r'0x[0-9a-fA-F]+', t.group(1))
            for more in block[k + 1:]:
                body = more.strip()[2:].strip()
                if not re.fullmatch(r'(0x[0-9a-fA-F]+[\s,]*)+(\(.*)?', body):
                    break
                got += re.findall(r'0x[0-9a-fA-F]+', body.split('(')[0])
            return [int(x, 16) for x in got]
    return None


def read_consts(root, rels):
    seen = collections.defaultdict(set)
    for rel in rels:
        code, _ = cg.strip_source(open(os.path.join(root, rel), encoding='utf-8', errors='replace').read())
        for m in CONST.finditer(code):
            seen[m.group(1)].add(num(m.group(2)))
    CONSTS.clear()
    CONSTS.update({k: next(iter(v)) for k, v in seen.items() if len(v) == 1})  # one value everywhere only


def our_sites(root, src):
    reach = helper_reach(src)
    read_consts(root, sorted({f.file for f in src.funcs}))
    by_file = collections.defaultdict(list)
    for f in src.funcs:
        by_file[f.file].append(f)
    rows = []
    for rel in sorted(by_file):
        if rel in SKIP_OURS:
            continue
        text = open(os.path.join(root, rel), encoding='utf-8', errors='replace').read()
        code, _ = cg.strip_source(text)
        raw = text.split('\n')
        starts = [0]
        for m in re.finditer('\n', code):
            starts.append(m.end())
        funcs = sorted(by_file[rel], key=lambda f: f.line)
        for pat, kind, li, hi in OUR_PATTERNS:
            for m in pat.finditer(code):
                pos = m.start()
                line = code.count('\n', 0, pos) + 1
                fn = None
                for f in funcs:
                    if f.line <= line <= f.end:
                        if fn is None or f.line >= fn.line:
                            fn = f
                if fn is not None and fn.qname.split('::')[-1] in {x.split('::')[-1] for x in SKIP_FUNCS} and \
                        any(fn.qname.endswith(x) for x in SKIP_FUNCS):
                    continue
                if kind in ('range', 'seed'):
                    k = code.index('(', m.end() - 1)
                    args = split_args(code, k)
                    lo = eval_expr(args[li]) if li is not None and li < len(args) else ''
                    hv = eval_expr(args[hi]) if hi is not None and hi < len(args) else ''
                    if kind == 'range':
                        # `Range(a, b)` of h3::Random only; skip other classes' Range members.
                        if len(args) != (2 if li == 0 else len(args)):
                            continue
                elif kind == 'next':
                    tail = code[m.end():m.end() + 40]
                    mm = re.match(r'\s*%\s*([^;),?:&|+\-<>=\]]+)', tail)
                    ma = re.match(r'\s*&\s*(0x[0-9a-fA-F]+|\d+)', tail)
                    if mm:
                        v = eval_expr(mm.group(1))
                        lo, hv = (0, v - 1) if isinstance(v, int) else ('rand', '%' + str(v))
                    elif ma:
                        lo, hv = 0, num(ma.group(1))
                    else:
                        lo, hv = 'rand', 'raw'
                else:
                    lo, hv = 'crt', ''
                tag = read_tag(raw, line)
                own = sorted(fn.claims) if fn else []
                rows.append({'file': rel, 'line': line, 'function': fn.qname if fn else '',
                             'claims': own or (sorted(reach.get(id(fn), ())) if fn else []), 'helper': not own,
                             'kind': kind, 'lo': lo, 'hi': hv, 'tag': tag})
    # Keep the source order (a `Range` and a `Next` on one line: by column is not needed for matching).
    rows.sort(key=lambda r: (r['file'], r['line']))
    return rows


# ---------------------------------------------------------------- matching

def same_range(o, u):
    """'yes', 'unchecked' or 'no'."""
    ol, oh, ul, uh = o['lo'], o['hi'], u['lo'], u['hi']
    if u['kind'] == 'crt':
        return 'no'
    if o['kind'] in SEEDS or u['kind'] == 'seed':
        return 'unchecked' if (o['kind'] in SEEDS) == (u['kind'] == 'seed') else 'no'
    vals = [ol, oh, ul, uh]
    if all(isinstance(v, int) for v in vals):
        return 'yes' if (ol, oh) == (ul, uh) else 'no'
    if isinstance(ol, int) and isinstance(ul, int) and ol != ul:
        return 'no'
    if o['kind'] in ('random', 'safeRandom') and ul == 'rand':
        return 'no'  # random(a, b) is a Range(a, b) or a Next() % (b - a + 1), never a raw draw
    return 'unchecked'


def parse_orig(root):
    rows = []
    for r in csv.DictReader(open(root + '/re/audit/rng_sites_gog.csv', encoding='utf-8')):
        for k in ('lo', 'hi'):
            v = num(r[k]) if r[k] not in ('', '?') else None
            r[k] = v if v is not None and re.fullmatch(r'-?(0x[0-9a-fA-F]+|\d+)', r[k].strip()) else r[k]
        r['site_i'], r['caller_i'] = int(r['site'], 16), int(r['caller'], 16)
        rows.append(r)
    return rows


def fill(row, u, verdict):
    row.update(our_site='%s:%d' % (u['file'], u['line']), our_function=u['function'], our_lo=u['lo'], our_hi=u['hi'])
    row['status'] = {'yes': 'matched', 'unchecked': 'matched', 'no': 'range'}[verdict]
    if verdict == 'unchecked':
        row['note'] = 'range unchecked'


def build(root, decomp):
    orig = cg.Original(root, decomp)
    src = cg.Sources(orig, root, ['src/h3', 'src/app'])
    osites = parse_orig(root)
    ours = our_sites(root, src)
    claimed = collections.defaultdict(list)  # GOG caller -> our sites claiming it
    for i, u in enumerate(ours):
        for g in u['claims']:
            claimed[g].append(i)
    fn_ported = set()
    for f in src.funcs:
        fn_ported |= set(f.claims)
    used = set()
    out = []
    by_caller = collections.defaultdict(list)
    for o in osites:
        by_caller[o['caller_i']].append(o)
    rows_by_site = {}
    tagged = set()
    for u in ours:
        tagged |= set(u['tag'] or ())
    for caller in sorted(by_caller):
        sites = by_caller[caller]
        cands = [i for i in claimed.get(caller, []) if not ours[i]['tag']]
        for o in sites:
            match, verdict = None, ''
            if o['site_i'] in tagged:  # filled by the tag pass below
                row = {'site': o['site'], 'caller': o['caller'], 'caller_name': orig.label(caller),
                       'kind': o['kind'], 'lo': o['lo'], 'hi': o['hi'], 'our_site': '', 'our_function': '',
                       'our_lo': '', 'our_hi': '', 'status': 'missing', 'note': '', '_o': o}
                out.append(row)
                rows_by_site[o['site_i']] = row
                continue
            # In order: the first free candidate with the same range, else one whose range is unchecked (a register
            # or an expression on one side); a constant mismatch only in the second pass. A helper (a function
            # claiming no original, attributed through its callers) may answer several sites, after the free ones.
            for want in ('yes', 'unchecked'):
                fit = [i for i in cands if i not in used and same_range(o, ours[i]) == want]
                fit += [i for i in cands if i in used and ours[i]['helper'] and same_range(o, ours[i]) == want]
                if fit:
                    match, verdict = fit[0], want
                    break
            row = {'site': o['site'], 'caller': o['caller'], 'caller_name': orig.label(caller), 'kind': o['kind'],
                   'lo': o['lo'], 'hi': o['hi'], 'our_site': '', 'our_function': '', 'our_lo': '', 'our_hi': '',
                   'status': '', 'note': '', '_o': o}
            if match is not None:
                used.add(match)
                fill(row, ours[match], verdict)
            else:
                row['status'] = 'missing' if caller in fn_ported else 'unported'
            out.append(row)
            rows_by_site[o['site_i']] = row
    # Explicit tags: `rng: GOG 0x<site> ...` binds our call to those sites (an inlined copy of a callee, a shared
    # helper, a lambda standing for several arms). A site already answered keeps its match and notes the tag.
    for i, u in enumerate(ours):
        for t in u['tag'] or ():
            row = rows_by_site.get(t)
            if row is None:
                continue
            used.add(i)
            if not row['our_site']:
                fill(row, u, same_range(row['_o'], u))
                row['note'] = (row['note'] + '; ' if row['note'] else '') + 'tagged'
            else:
                row['note'] = (row['note'] + '; ' if row['note'] else '') + 'also %s:%d' % (u['file'], u['line'])
    # Second pass: an original whose sites stayed missing may be answered by a candidate with a differing constant.
    for row in out:
        if row['status'] != 'missing':
            continue
        caller = int(row['caller'], 16)
        for i in claimed.get(caller, []):
            if i not in used and not ours[i]['tag'] and ours[i]['kind'] != 'crt':
                used.add(i)
                u = ours[i]
                row.update(our_site='%s:%d' % (u['file'], u['line']), our_function=u['function'], our_lo=u['lo'],
                           our_hi=u['hi'], status='range')
                break
    for i, u in enumerate(ours):
        if i in used:
            continue
        out.append({'site': '', 'caller': ';'.join(hexa(g) for g in u['claims']),
                    'caller_name': ';'.join(orig.label(g) for g in u['claims']), 'kind': u['kind'], 'lo': '',
                    'hi': '', 'our_site': '%s:%d' % (u['file'], u['line']), 'our_function': u['function'],
                    'our_lo': u['lo'], 'our_hi': u['hi'], 'status': 'crt' if u['kind'] == 'crt' else 'extra',
                    'note': ('tag %s names no original site' % u['tag']) if u['tag'] else ''})
    for r in out:
        r.pop('_o', None)
    return out, osites, ours


FIELDS = ['site', 'caller', 'caller_name', 'kind', 'lo', 'hi', 'our_site', 'our_function', 'our_lo', 'our_hi',
          'status', 'verdict', 'note']
OPEN = {'missing', 'range', 'extra', 'crt'}


def row_key(r):
    """Triage key: the original site, else our file and function (line numbers move)."""
    if r['site']:
        return r['site']
    return '%s|%s|%s,%s' % (r['our_site'].split(':')[0], r['our_function'], r['our_lo'], r['our_hi'])


def load_triage(root):
    p = root + '/re/audit/rng_triage.csv'
    t = {}
    if os.path.exists(p):
        for r in csv.DictReader(open(p, encoding='utf-8')):
            t[r['key']] = r
    return t


def main():
    ap = argparse.ArgumentParser()
    here = os.path.dirname(os.path.abspath(__file__))
    ap.add_argument('--root', default=os.path.normpath(os.path.join(here, '..', '..')))
    ap.add_argument('--decomp', default=None)
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--from-ghidra', default=None)
    ap.add_argument('--where', default=None)
    a = ap.parse_args()
    root = a.root.replace('\\', '/')
    if a.from_ghidra:
        return from_ghidra(root, a.from_ghidra)
    decomp = a.decomp
    if decomp is None:
        for cand in (root + '/Reference/homm3-decomp-src', root + '/../../../Reference/homm3-decomp-src'):
            if os.path.isdir(cand):
                decomp = cand
                break
    rows, osites, ours = build(root, decomp)
    triage = load_triage(root)
    for r in rows:
        t = triage.get(row_key(r))
        r['verdict'] = t['verdict'] if t else ''
        if t and t.get('note'):
            r['note'] = (r['note'] + '; ' if r['note'] else '') + t['note']
    if a.where:
        v = int(a.where, 16)
        for r in rows:
            if r['site'] and (int(r['site'], 16) == v or int(r['caller'], 16) == v):
                print(r)
        return 0
    with open(root + '/re/audit/rng_sites.csv', 'w', newline='', encoding='utf-8') as f:
        w = csv.DictWriter(f, FIELDS, lineterminator='\n')
        w.writeheader()
        for r in rows:
            w.writerow({k: r.get(k, '') for k in FIELDS})
    st = collections.Counter(r['status'] for r in rows)
    kinds = collections.Counter(o['kind'] for o in osites)
    untriaged = [r for r in rows if r['status'] in OPEN and not r['verdict']]
    verdicts = collections.Counter((r['status'], r['verdict']) for r in rows if r['verdict'])
    lines = ['# RNG call sites (generated by tools/scripts/rng_sites.py)', '',
             'Original sites: %d (%s). Our RNG calls: %d.' % (
                 len(osites), ', '.join('%s %d' % kv for kv in sorted(kinds.items())), len(ours)), '',
             '| status | rows |', '|---|---|']
    for k in ('matched', 'range', 'missing', 'unported', 'extra', 'crt'):
        lines.append('| %s | %d |' % (k, st.get(k, 0)))
    lines += ['', 'Triage verdicts (re/audit/rng_triage.csv):', '']
    for (s, v), n in sorted(verdicts.items()):
        lines.append('- %s / %s: %d' % (s, v, n))
    lines += ['', 'Untriaged open rows: %d' % len(untriaged), '']
    with open(root + '/re/audit/rng_summary.md', 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')
    print('original sites %d (%s); our calls %d' % (len(osites), dict(kinds), len(ours)))
    print('  ' + ', '.join('%s %d' % (k, st.get(k, 0)) for k in ('matched', 'range', 'missing', 'unported', 'extra',
                                                                 'crt')))
    print('  untriaged open rows: %d' % len(untriaged))
    if a.check and untriaged:
        print('\nFAIL: %d RNG row(s) without a triage verdict in re/audit/rng_triage.csv:' % len(untriaged))
        for r in untriaged[:60]:
            print('  %-8s %s %s (%s,%s) ours %s %s (%s,%s)' % (r['status'], r['site'], r['caller_name'], r['lo'],
                                                               r['hi'], r['our_site'], r['our_function'],
                                                               r['our_lo'], r['our_hi']))
        return 1
    if a.check:
        print('check passed')
    return 0


if __name__ == '__main__':
    sys.exit(main())
