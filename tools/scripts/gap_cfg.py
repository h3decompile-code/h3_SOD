"""A function's branch gaps against its disassembly (UI coverage rounds, re/notes/branch_coverage.md).

  asm <func>              the function's disassembly (dumpbin of the GOG exe) with each block's start marked:
                          '###' a gap still open / test, '---' a gap with another reason, blank a reached block
  only <func> <edge>...   the open / test gaps that no path from the entry reaches once the given edges are removed,
                          i.e. the blocks reachable only through them (a network arm, a flag the stands never set).
                          An edge: <block hex>:t (its conditional jump taken) or :f (its fall-through), or a pattern
                          re:<regex>:t|f over a block's last two instructions (joined by ' ; ') or reb:<regex>:t|f
                          over the whole block. Indirect jumps' targets (switch cases) count as reachable.
<func> is a name as branch_gaps.csv has it or a GOG address. Options: --dumpbin <VS dumpbin.exe> (default: VS 2019's
14.29 x86), --exe <GOG exe> (default H3_GOG_EXE).
Example: python -I tools/scripts/gap_cfg.py only displayVCWinLoss "re:test bl,bl ; je:f" "re:test bl,bl ; jne:t"
"""
import argparse
import csv
import gzip
import os
import re
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..')).replace(chr(92), '/')
DUMPBIN = 'C:/Program Files (x86)/Microsoft Visual Studio/2019/Community/VC/Tools/MSVC/14.29.30133/bin/Hostx86/x86/dumpbin.exe'


def load(key, dumpbin, exe):
    gap = {}
    fn = None
    for r in csv.DictReader(open(ROOT + '/re/audit/branch_gaps.csv', encoding='utf-8')):
        if r['name'] == key or r['func'] == key:
            fn = int(r['func'], 16)
            gap[int(r['block'], 16)] = r['reason']
    if fn is None:
        fn = int(key, 16)
    blocks = {}
    for r in csv.DictReader(gzip.open(ROOT + '/re/coverage/gog_blocks.csv.gz', 'rt')):
        if int(r['func'], 16) == fn:
            blocks[int(r['start'], 16)] = int(r['size'], 16)
    bl = sorted(blocks)
    ins = {}
    runs = []
    s = e = bl[0]
    for a in bl:  # each contiguous run on its own (a sweep over the jump tables between them loses sync)
        if a != e:
            runs.append((s, e))
            s = a
        e = a + blocks[a]
    runs.append((s, e))
    for s, e in runs:
        t = subprocess.run([dumpbin, '/nologo', '/disasm:nobytes', '/range:0x%X,0x%X' % (s, e - 1), exe],
                           capture_output=True, text=True).stdout
        for line in t.splitlines():
            m = re.match(r'\s+([0-9A-F]{8}): (.*)$', line)
            if m:
                ins[int(m.group(1), 16)] = re.sub(r'\s+', ' ', m.group(2).strip())
    return fn, gap, blocks, bl, ins


def cfg(blocks, bl, ins):
    succ, last2, full = {}, {}, {}
    order = sorted(ins)
    for k, b in enumerate(bl):
        tx = [ins[a] for a in order if b <= a < b + blocks[b]]
        nxt = bl[k + 1] if k + 1 < len(bl) and bl[k + 1] == b + blocks[b] else None
        last = tx[-1] if tx else ''
        last2[b] = ' ; '.join(tx[-2:])
        full[b] = ' ; '.join(tx)
        mj = re.match(r'(j\w+) ([0-9A-F]{8})$', last)
        if mj:
            tgt = int(mj.group(2), 16)
            succ[b] = [('t', tgt)] if mj.group(1) == 'jmp' else [('t', tgt)] + ([('f', nxt)] if nxt else [])
        elif last.startswith('ret') or last.startswith('jmp'):
            succ[b] = []
        else:
            succ[b] = [('f', nxt)] if nxt else []
    return succ, last2, full


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('mode', choices=['asm', 'only'])
    ap.add_argument('func')
    ap.add_argument('edges', nargs='*')
    ap.add_argument('--dumpbin', default=DUMPBIN)
    ap.add_argument('--exe', default=os.environ.get('H3_GOG_EXE', ''))
    a = ap.parse_args()
    fn, gap, blocks, bl, ins = load(a.func, a.dumpbin, a.exe)
    if a.mode == 'asm':
        for addr in sorted(ins):
            if addr in blocks:
                g = gap.get(addr)
                mark = '   ' if g is None else ('###' if g in ('open', 'test') else '---')
                print('%s %08x %s' % (mark, addr, g or ''))
            print('      %08x  %s' % (addr, ins[addr]))
        return
    succ, last2, full = cfg(blocks, bl, ins)
    removed = set()
    for e in a.edges:
        if e.startswith('reb:') or e.startswith('re:'):
            body = e.split(':', 1)[1]
            pat, side = body.rsplit(':', 1)
            text = full if e.startswith('reb:') else last2
            removed |= {(b, side) for b in bl if re.search(pat, text[b])}
        else:
            addr, side = e.split(':')
            removed.add((int(addr, 16), side))
    preds = {b: 0 for b in bl}
    for b in bl:
        for _, x in succ[b]:
            if x in preds:
                preds[x] += 1
    roots = [b for b in bl if preds[b] == 0] + [fn]
    seen = set(roots)
    st = list(roots)
    while st:
        b = st.pop()
        for side, x in succ.get(b, []):
            if (b, side) in removed or x in seen or x not in succ:
                continue
            seen.add(x)
            st.append(x)
    u = [b for b in bl if b not in seen and gap.get(b) in ('open', 'test')]
    print('removed edges %d, gaps reachable only through them: %d of %d' %
          (len(removed), len(u), sum(1 for v in gap.values() if v in ('open', 'test'))))
    print(' '.join('%08x' % b for b in u))


if __name__ == '__main__':
    main()
