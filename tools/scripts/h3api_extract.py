"""Extracts addresses from the H3API sources: functions (XXXCALL_N), ctor/dtor, vtable, globals.

The function name is taken from the wrapper method that contains the call (H3Font::GetMaxLineWidth -> 0x4B56F0).
Output: CSV with the columns kind,address,name,convention,nargs,confidence,source,aliases.
"""
import collections, csv, os, re, sys

root, out = sys.argv[1], sys.argv[2]
TEXT = (0x401000, 0x638BDA)

CALL = re.compile(r'\b(THISCALL|STDCALL|FASTCALL|CDECL|VA_CDECL)_(\d+)\s*\(\s*([^,]+?)\s*,\s*(0x[0-9A-Fa-f]+)\s*([,)])')
CTOR = re.compile(r'_H3API_CTOR_DTOR_\s*\(\s*([^,]+?)\s*,\s*([^)]+?)\s*\)')
VTBL = re.compile(r'_H3API_VTABLE_\s*\(\s*(0x[0-9A-Fa-f]+)\s*\)')
INFO = re.compile(r'_H3API_GET_INFO_\s*\(\s*(0x[0-9A-Fa-f]+)\s*,\s*([\w:]+)\s*\)')
DATA = re.compile(r'\b(ValueAt|PtrAt|IntAt|WordAt|ByteAt|StrAt|DwordAt|StructAt|ArrayAt)\s*(?:<\s*([\w:\s*]+?)\s*>)?\s*\(\s*(0x[0-9A-Fa-f]+)\s*\)')
CLASS = re.compile(r'\b(?:struct|class|union)\s+(?:_H3API_\w+\s+)?(\w+)\s*(?:final\s*)?(?::[^{;]*)?$')
FUNC = re.compile(r'([~\w]+(?:\s*::\s*[~\w]+)*)\s*\([^;{}]*\)\s*(?:const\s*)?(?:noexcept\s*)?(?::[^{;]*)?$')
NS = re.compile(r'\bnamespace\s+(\w+)\s*$')
KW = {'if', 'for', 'while', 'switch', 'return', 'sizeof', 'catch', 'else', 'do'}
CONV = {'THISCALL': '__thiscall', 'STDCALL': '__stdcall', 'FASTCALL': '__fastcall', 'CDECL': '__cdecl', 'VA_CDECL': '__cdecl'}

def strip_comments(s):
    # Comments are replaced with spaces of the same length so as not to shift line numbers and positions.
    # Preprocessor directives (#pragma pack(...) etc.) are blanked out too: they prevent recognizing the struct header.
    return re.sub(r'//[^\n]*|/\*.*?\*/|^[ \t]*#[^\n]*', lambda m: re.sub(r'[^\n]', ' ', m.group(0)), s, flags=re.S | re.M)

def scan(path, rel, sink):
    src = strip_comments(open(path, encoding='utf-8', errors='replace').read())
    # Block stack: (kind, name). Kind: ns/class/func/block.
    stack, last = [], 0
    events = []
    for m in re.finditer(r'[{};]', src):
        ch, head = m.group(0), src[last:m.start()]
        if ch == '{':
            h = ' '.join(head.split())
            h = re.sub(r'\btemplate\s*<[^{]*?>\s*', '', h)
            if (mm := NS.search(h)): stack.append(('ns', mm.group(1)))
            elif (mm := CLASS.search(h)) and '(' not in h: stack.append(('class', mm.group(1)))
            elif (mm := FUNC.search(h)) and mm.group(1).split('::')[-1] not in KW and not any(k == 'func' for k, _ in stack):
                stack.append(('func', mm.group(1).replace(' ', '')))
            else: stack.append(('block', None))
        elif ch == '}' and stack: stack.pop()
        last = m.end()
        events.append((m.start(), list(stack)))
    # For each match, find the stack state at its position.
    import bisect
    pos = [e[0] for e in events]
    def ctx(at):
        i = bisect.bisect_left(pos, at) - 1
        st = events[i][1] if i >= 0 else []
        # If the character at events[i] is '{', the stack already includes the opened block; this is exactly what is needed.
        cls = [n for k, n in st if k == 'class']
        fn = next((n for k, n in reversed(st) if k == 'func'), None)
        if fn and cls and '::' not in fn: fn = '::'.join(cls) + '::' + fn
        return fn, '::'.join(cls)
    line = lambda at: src.count('\n', 0, at) + 1
    for m in CALL.finditer(src):
        fn, _ = ctx(m.start())
        sink.append(dict(kind='func', address=int(m.group(4), 16), name=fn, convention=CONV[m.group(1)],
                         nargs=int(m.group(2)), source=f'{rel}:{line(m.start())}', wrapper=fn))
    for m in CTOR.finditer(src):
        _, cls = ctx(m.start())
        if not cls: continue  # the macro definition itself in H3Config.hpp
        for addr, suffix in ((m.group(1), cls.split('::')[-1]), (m.group(2), '~' + cls.split('::')[-1])):
            if re.fullmatch(r'0x[0-9A-Fa-f]+', addr.strip()):
                sink.append(dict(kind='func', address=int(addr, 16), name=f'{cls}::{suffix}', convention='__thiscall',
                                 nargs=None, source=f'{rel}:{line(m.start())}', wrapper='CTOR_DTOR'))
    for m in VTBL.finditer(src):
        _, cls = ctx(m.start())
        sink.append(dict(kind='vtable', address=int(m.group(1), 16), name=f'{cls}::vftable', source=f'{rel}:{line(m.start())}'))
    for m in INFO.finditer(src):
        sink.append(dict(kind='global_ptr', address=int(m.group(1), 16), name='p' + m.group(2).split('::')[-1],
                         type=m.group(2), source=f'{rel}:{line(m.start())}'))
    for m in DATA.finditer(src):
        fn, _ = ctx(m.start())
        sink.append(dict(kind='data', address=int(m.group(3), 16), name=None, type=(m.group(2) or m.group(1)),
                         source=f'{rel}:{line(m.start())}', wrapper=fn))

found = []
for dp, _, files in os.walk(root):
    for f in files:
        if f.endswith(('.cpp', '.hpp', '.inl')):
            p = os.path.join(dp, f)
            scan(p, os.path.relpath(p, root).replace('\\', '/'), found)

by = collections.defaultdict(list)
for r in found: by[(r['kind'], r['address'])].append(r)

rows = []
for (kind, addr), rs in sorted(by.items(), key=lambda x: x[0][1]):
    if kind == 'func' and not (TEXT[0] <= addr < TEXT[1]): continue
    names = [r['name'] for r in rs if r.get('name')]
    cnt = collections.Counter(names)
    # A wrapper that calls several different addresses is weak evidence for the name.
    def single(r):
        wr = r.get('wrapper')
        return wr == 'CTOR_DTOR' or not wr or len({x['address'] for x in found if x.get('wrapper') == wr and x['kind'] == 'func'}) == 1
    # A name from a wrapper with a single call outweighs the number of votes (UpgradeStack vs H3Creature::HasUpgrade).
    ranked = sorted(cnt, key=lambda n: (any(single(r) for r in rs if r.get('name') == n), cnt[n]), reverse=True)
    name = ranked[0] if ranked else None
    conf = 'high'
    if kind == 'func':
        if name and not any(single(r) for r in rs if r.get('name') == name): conf = 'low'
        if not name: conf = 'none'
    rows.append(dict(kind=kind, address=f'0x{addr:08x}', name=name or '', convention=rs[0].get('convention', ''),
                     nargs=rs[0].get('nargs') if rs[0].get('nargs') is not None else '', confidence=conf,
                     type=rs[0].get('type', ''), source=rs[0]['source'],
                     aliases=';'.join(sorted(set(names) - {name}))))

# Low-confidence names that coincide with the high-confidence name of another address get a suffix.
taken = collections.Counter(r['name'] for r in rows if r['name'])
for r in rows:
    if r['name'] and taken[r['name']] > 1: r['name'] = f"{r['name']}_{r['address'][2:].upper()}"

with open(out, 'w', newline='', encoding='utf-8') as f:
    w = csv.DictWriter(f, fieldnames=['kind', 'address', 'name', 'convention', 'nargs', 'confidence', 'type', 'source', 'aliases'])
    w.writeheader(); w.writerows(rows)
c = collections.Counter((r['kind'], r['confidence']) for r in rows)
print(len(rows), 'entries ->', out)
for k, v in sorted(c.items()): print(' ', k, v)
