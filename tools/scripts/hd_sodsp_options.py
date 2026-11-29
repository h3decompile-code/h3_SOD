"""SoD_SP's runtime options per hook handler.

SoD_SP installs all its hooks unconditionally and checks its [options] (SoD_SP.ini) inside the handlers. The options
are 40 bytes at 0x10066688 + i (preferred image base), their key names a table of 40 string pointers at 0x1005abb0
(the ini loader FUN_10025d90 reads them in a loop: key = table[i], value -> byte[i]; SoD_SP 1.19.3.x).

Inputs: the SoD_SP.dll copy (for the name table), the Ghidra pseudocode of the handlers (DecompileFunction.java over
the handler column of re/patchmap/hd_option_map.csv). Output: re/patchmap/sodsp_handler_options.csv — handler, the
options it reads (directly or through a decompiled function it calls).

Usage: python -I tools/scripts/hd_sodsp_options.py <repo root> <SoD_SP.dll> <handlers.c>
"""
import collections
import csv
import re
import struct
import sys

OPT_BASE, OPT_COUNT, NAMES_VA = 0x10066688, 40, 0x1005abb0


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


def main(root, dll, decomp):
    d, at = pe_reader(dll)
    names = []
    for i in range(OPT_COUNT):
        p = struct.unpack_from('<I', d, at(NAMES_VA + 4 * i))[0]
        o = at(p)
        names.append(d[o:d.index(b'\0', o)].decode('latin1'))
    funcs = {}
    cur = None
    for line in open(decomp, encoding='utf-8', errors='replace'):
        m = re.match(r'^// (\S+) @ ([0-9a-f]{8})$', line.strip())
        if m:
            cur = funcs.setdefault(m.group(2), {'opts': set(), 'calls': set()})
            continue
        if cur is None:
            continue
        for mo in re.finditer(r'\bDAT_(1006[0-9a-f]{4})\b(?:\)\[(\d+|0x[0-9a-f]+)\])?', line):
            a = int(mo.group(1), 16)
            if mo.group(2):
                a += int(mo.group(2), 0)
            if OPT_BASE <= a < OPT_BASE + OPT_COUNT:
                cur['opts'].add(names[a - OPT_BASE])
        for mc in re.finditer(r'\b(?:FUN|LAB)_(1[0-9a-f]{7})\b', line):
            cur['calls'].add(mc.group(1))

    def opts(entry, seen):
        f = funcs.get(entry)
        if not f or entry in seen:
            return set()
        out = set(f['opts'])
        for c in f['calls']:
            out |= opts(c, seen | {entry})
        return out

    with open(root + '/re/patchmap/sodsp_handler_options.csv', 'w', newline='', encoding='utf-8') as fo:
        w = csv.writer(fo)
        w.writerow(['handler', 'options'])
        for e in sorted(funcs):
            w.writerow([e, ' '.join(sorted(opts(e, set())))])
    c = collections.Counter(o for e in funcs for o in opts(e, set()))
    print(len(funcs), 'handlers;', sum(1 for e in funcs if opts(e, set())), 'read an option')
    print('option names:', ' '.join(names))
    print(dict(c.most_common()))


if __name__ == '__main__':
    main(*sys.argv[1:4])
