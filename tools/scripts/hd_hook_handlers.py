"""The handler each patcher_x86 hook calls, from the HD stand's H3_HD_HOOKS dump (hd::DumpPatchObjects).

    python -I tools/scripts/hd_hook_handlers.py <hooks dump> <out.csv>

The dump's "bridge" lines hold the bridge code from each PUSH <hook object> on: a LoHook bridge pushes the handler
right after the object (68 <obj> 68 <handler> e8 ...), a HiHook bridge calls it after a second push of the object
(... 51 68 <obj> e8 <handler>). The result has one row per hook object: the hooked address, the stand's patch id,
the owner (patcher instance), the handler's module and offset. Patch ids differ from the reference install's dump
(installation order): match rows of hd_injections.csv by address and owner (re/notes/hd-plus-handlers.md).
"""
import collections
import csv
import re
import sys


def main(dump, out_csv):
    mods, objs, cands = [], {}, collections.defaultdict(set)
    for line in open(dump):
        if line.startswith('module '):
            _, n, b, s = line.split()
            mods.append((int(b, 16), int(b, 16) + int(s, 16), n))
            continue
        m = re.match(r'bridge (\w+) obj (\w+) at (\w+) id (\d+) owner (.*?) new \d code (.*)', line)
        if not m:
            continue
        x, o, at, pid, owner = int(m.group(1), 16), m.group(2), m.group(3), int(m.group(4)), m.group(5)
        c = bytes(int(h, 16) for h in m.group(6).split())
        objs[o] = (at, pid, owner)

        def module(v):
            for b, e, n in mods:
                if b <= v < e:
                    return n, v - b
            return None, None
        if c[5] == 0x68 and c[10] == 0xe8:  # LoHook: PUSH handler, CALL dispatch
            n, off = module(int.from_bytes(c[6:10], 'little'))
            if n and n != 'patcher_x86.dll':
                cands[o].add((n, off, 'lo'))
        if c[5] == 0xe8:  # HiHook: CALL handler
            n, off = module((x + 10 + int.from_bytes(c[6:10], 'little', signed=True)) & 0xffffffff)
            if n and n != 'patcher_x86.dll':
                cands[o].add((n, off, 'hi'))
    with open(out_csv, 'w', newline='') as f:
        w = csv.writer(f, lineterminator='\n')
        w.writerow(['eng', 'patch_id', 'owner', 'obj', 'handler_module', 'handler_offset', 'how'])
        for o, (at, pid, owner) in sorted(objs.items(), key=lambda t: (t[1][0], t[1][1])):
            for n, off, how in sorted(cands.get(o, [])) or [('', 0, '')]:
                w.writerow(['0x' + at, pid, owner, o, n, '%x' % off if n else '', how])
    print('hook objects', len(objs), 'without a handler', sum(1 for o in objs if o not in cands))


if __name__ == '__main__':
    main(*sys.argv[1:3])
