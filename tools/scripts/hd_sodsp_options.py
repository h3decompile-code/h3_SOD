"""SoD_SP's runtime options per hook handler, and the exe bytes SoD_SP writes without patcher_x86.

SoD_SP installs its hooks unconditionally (behind its version check) and checks its [options] (SoD_SP.ini) inside the
handlers. The options are 40 bytes at 0x10066688 + i (preferred image base), their key names a table of 40 string
pointers at 0x1005abb0 (the ini loader FUN_10025d90 reads them in a loop: key = table[i], value -> byte[i]; SoD_SP
1.19.3.x).

Inputs: the SoD_SP.dll copy (for the name table) and the Ghidra pseudocode of the DLL. With the pseudocode of every
function (block A0a: `re/notes/hd-sodsp-handlers.md` says how it is made) the options are followed through any helper
a handler calls; with the older handlers-only file (sodsp_handlers.c) only through the handlers in it.

Outputs:
  re/patchmap/sodsp_handler_options.csv  handler, the options it reads (directly or through the functions it calls;
                                         the options dialog FUN_10033bc0 is not followed: it shows and writes all of
                                         them), and the other SoD_SP state it uses (`state`: STATE below).
                                         Handlers: SoD_SP.dll's handlers of re/patchmap/hd_option_map.csv plus the
                                         stubs the direct jumps below lead to.
  re/patchmap/sodsp_direct_writes.csv    (full pseudocode only) the exe bytes SoD_SP's install code writes itself
                                         (VirtualProtect + store, FUN_10037020's jump): patcher_x86 does not see
                                         them, so they are not in hd_sodsp_patches.csv.

Usage: python -I tools/scripts/hd_sodsp_options.py <repo root> <SoD_SP.dll> <pseudocode.c>
"""
import bisect
import collections
import csv
import json
import re
import struct
import sys

OPT_BASE, OPT_COUNT, NAMES_VA = 0x10066688, 40, 0x1005abb0
SETTINGS_DIALOG = {'10033bc0'}  # SoD_SP's options dialog: reads every option to show it, writes them back
# SoD_SP state that is not an [options] byte (block A0a, re/notes/hd-sodsp-handlers.md).
STATE = {
    0x1006666d: 'ini:Development',  # SoD_SP.ini [other] Development (default 0): the "in development" fixes
    0x1006666e: 'save:extended',  # the game is in SoD_SP's extended save format (map header version 0x1f)
    0x10066684: 'save:version',  # the SoD_SP version that wrote the game's SoD_SP event (0 = none)
    0x10065980: 'save:findMe',  # FindMe event reveal state 0..2 (kept in the SoD_SP event)
    0x10065900: 'save:quickSpells',  # the quick-spell panel's 10 slots (kept in the SoD_SP event)
}
for _i in range(40):
    STATE[0x100666b0 + _i] = 'map:optionLock'  # options locked by the map maker (2 = not locked)
for _i in range(11):
    STATE[0x100666d8 + _i] = 'map:feature%d' % _i  # the map maker's features (Unleashed editor)
IS_MULTIPLAYER = re.compile(r'0x4ce950\b|FUN_10038c60\b')  # game::isMultiplayer (FUN_10038c60 calls it)


def pe_reader(path):
    d = open(path, 'rb').read()
    e = struct.unpack_from('<I', d, 0x3c)[0]
    ns = struct.unpack_from('<H', d, e + 6)[0]
    osz = struct.unpack_from('<H', d, e + 20)[0]
    base = struct.unpack_from('<I', d, e + 24 + 28)[0]
    secs = []
    for i in range(ns):
        o = e + 24 + osz + 40 * i
        vs, va, rs, rp = struct.unpack_from('<IIII', d, o + 8)
        secs.append((va, max(vs, rs), rp))

    def at(vaddr):
        rva = vaddr - base
        for va, sz, rp in secs:
            if va <= rva < va + sz:
                return rva - va + rp
        raise ValueError(hex(vaddr))
    return d, at


def load_exe_functions(root):
    """ENG HD function entries -> homm3-decomp name (for the direct writes' sites)."""
    names = {}
    for r in csv.DictReader(open(root + '/re/match/homm3decomp_functions_eng.csv', encoding='utf-8')):
        names[int(r['address'], 16)] = r['name']
    st = []
    for line in open(root + '/re/match/features_eng.jsonl', encoding='utf-8'):
        f = json.loads(line)
        a = int(f['entry'], 16)
        st.append((a, int(f['size']), names.get(a, f['name'])))
    st.sort()
    starts = [s[0] for s in st]

    def name(a):
        i = bisect.bisect_right(starts, a) - 1
        if i < 0 or a >= st[i][0] + st[i][1]:
            return ''
        return '%s+0x%x' % (st[i][2], a - st[i][0]) if a != st[i][0] else st[i][2]
    return name


def direct_writes(funcs_text):
    """(installer, eng, size, what, target) for every VirtualProtect store and FUN_10037020 jump in the install code."""
    rows = []
    for fn, body in funcs_text.items():
        lines = body.split('\n')
        for j, line in enumerate(lines):
            m = re.search(r'FUN_10037020\(&_?DAT_00([0-9a-f]{6}),(0x1[0-9a-f]{7})\)', line)
            if m:
                rows.append((fn, int(m.group(1), 16), 5, 'jmp', int(m.group(2), 16)))
                continue
            m = re.search(r'VirtualProtect\(&_?DAT_00([0-9a-f]{6}),(\d+),0x[48]0,', line)
            if not m:
                continue
            a, n = int(m.group(1), 16), int(m.group(2))
            vals = []
            for k in range(j + 1, min(j + 14, len(lines))):
                if re.search(r'VirtualProtect\(&_?DAT_00', lines[k]):
                    break
                mm = re.search(r'\b_?DAT_00([0-9a-f]{6}) = ([^;]+);', lines[k])
                if mm:
                    vals.append((int(mm.group(1), 16), mm.group(2).strip()))
            if vals and vals[0][0] == a and vals[0][1] in ('0xe9', '-0x17') and n == 5 and len(vals) > 1:
                rel = int(vals[1][1], 0) & 0xffffffff
                rows.append((fn, a, 5, 'jmp', (a + 5 + rel) & 0xffffffff))
            else:
                what = '; '.join('[0x%x] = %s' % v for v in vals) or 'restores a saved value'
                rows.append((fn, a, n, what, 0))
    return sorted(set(rows), key=lambda r: (r[1], r[0]))


def main(root, dll, decomp):
    d, at = pe_reader(dll)
    names = []
    for i in range(OPT_COUNT):
        p = struct.unpack_from('<I', d, at(NAMES_VA + 4 * i))[0]
        o = at(p)
        names.append(d[o:d.index(b'\0', o)].decode('latin1'))
    funcs, text = {}, {}
    cur = None
    for line in open(decomp, encoding='utf-8', errors='replace'):
        m = re.match(r'^// (\S+) @ ([0-9a-f]{8})$', line.strip())
        if m:
            cur = funcs.setdefault(m.group(2), {'opts': set(), 'calls': set(), 'reads': set()})
            text[m.group(2)] = ''
            ent = m.group(2)
            continue
        if cur is None:
            continue
        text[ent] += line
        for mo in re.finditer(r'\b_?DAT_(1006[0-9a-f]{4})\b(?:\)\[(\d+|0x[0-9a-f]+)\])?', line):
            a = int(mo.group(1), 16)
            if mo.group(2):
                a += int(mo.group(2), 0)
            if OPT_BASE <= a < OPT_BASE + OPT_COUNT:
                cur['opts'].add(names[a - OPT_BASE])
            elif a in STATE:
                cur['reads'].add(STATE[a])
        if IS_MULTIPLAYER.search(line):
            cur['reads'].add('game:isMultiplayer')
        for mc in re.finditer(r'\b(?:FUN|LAB)_(1[0-9a-f]{7})\b', line):
            cur['calls'].add(mc.group(1))

    def follow(entry, key, seen):
        f = funcs.get(entry)
        if not f or entry in seen:
            return set()
        if entry in SETTINGS_DIALOG and seen:
            return {'settings:dialog'} if key == 'reads' else set()
        out = set(f[key])
        for c in f['calls']:
            out |= follow(c, key, seen | {entry})
        return out

    full = len(funcs) > 400  # the whole DLL, not the handlers-only file
    handlers = set()
    if full:
        for r in csv.DictReader(open(root + '/re/patchmap/hd_option_map.csv', encoding='utf-8')):
            if r['dll'] == 'SoD_SP.dll' and r['handler']:
                handlers.add(r['handler'].lower())
        writes = direct_writes(text)
        handlers |= {'%08x' % w[4] for w in writes if w[3] == 'jmp'}
    else:
        handlers = set(funcs)
    with open(root + '/re/patchmap/sodsp_handler_options.csv', 'w', newline='', encoding='utf-8') as fo:
        w = csv.writer(fo, lineterminator='\n')
        w.writerow(['handler', 'options', 'state'])
        for e in sorted(handlers):
            w.writerow([e, ' '.join(sorted(follow(e, 'opts', set()))), ' '.join(sorted(follow(e, 'reads', set())))])
    if full:
        exe_name = load_exe_functions(root)
        with open(root + '/re/patchmap/sodsp_direct_writes.csv', 'w', newline='', encoding='utf-8') as fo:
            w = csv.writer(fo, lineterminator='\n')
            w.writerow(['eng', 'size', 'original', 'write', 'stub', 'stub_options', 'installer'])
            for fn, a, n, what, tgt in writes:
                stub = '%08x' % tgt if tgt else ''
                w.writerow(['0x%08x' % a, n, exe_name(a), what if not tgt else 'jmp 0x%08x' % tgt, stub,
                            ' '.join(sorted(follow(stub, 'opts', set()))) if stub else '', fn])
        print(len(writes), 'direct writes')
    c = collections.Counter(o for e in handlers for o in follow(e, 'opts', set()))
    print(len(handlers), 'handlers;', sum(1 for e in handlers if follow(e, 'opts', set())), 'read an option')
    print('option names:', ' '.join(names))
    print(dict(c.most_common()))


if __name__ == '__main__':
    main(*sys.argv[1:4])
