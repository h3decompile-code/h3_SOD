"""Branch gaps that set a register to NULL (a lookup's "not found" arm) and read through it next (UI round 6).

The game's getHero(id) / getTown(id) and similar lookups are inlined as `cmp X,0FFFFFFFFh ; jne` with the arm
`xor R,R` (or `mov R,0`): NULL for id -1. When the code after the join dereferences R (directly, through a copy, or
through R plus a small offset - a field of the record) before testing it, the original faults on that arm: a
crafted save's -1 inside a list. This script follows R from such an arm through straight-line code (unconditional
jumps followed; it stops at a conditional jump, a call that does not take R in ecx, a test of R or an overwrite) and
lists the open / test gaps whose only way on is that read.

  python -I tools/scripts/null_read_arms.py [--tier ui] [--reason test] [--func <name or addr>] [--csv out.csv]

The --csv output has branch_triage.csv's columns (reason crash). Read each function's asm (gap_cfg.py asm) before
adding the rows: only the arm block itself is listed.
"""
import argparse
import csv
import os
import pickle
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gap_cfg  # noqa: E402

ROOT = gap_cfg.ROOT
CACHE = ROOT + '/build/coverage/asm_cache.pickle'
REGS = ('eax', 'ebx', 'ecx', 'edx', 'esi', 'edi')


def load_cached(f, exe):
    cache = {}
    if os.path.exists(CACHE):
        try:
            cache = pickle.load(open(CACHE, 'rb'))
        except Exception:
            cache = {}
    if f not in cache:
        fn, gap, blocks, bl, ins = gap_cfg.load(f, gap_cfg.DUMPBIN, exe)
        cache[f] = (fn, blocks, bl, ins)
        pickle.dump(cache, open(CACHE, 'wb'))
    fn, blocks, bl, ins = cache[f]
    return fn, blocks, bl, ins


def follow(ins, order, pos, start, regs, limit=40):
    """Taint from `start`: 'crash' when a tainted register (NULL plus a small offset) is read through, else None."""
    t = set(regs)
    i = pos[start]
    steps = 0
    while i < len(order) and steps < limit:
        a = order[i]
        x = ins[a]
        steps += 1
        if not t:
            return None
        # a read or write through a tainted base: [R], [R+imm], [R+imm+...]
        for r in list(t):
            if re.search(r'\[%s(\+[0-9A-F]+h?)?\]' % r, x) and not x.startswith('lea'):
                return 'crash: %08x %s' % (a, x)
        if re.match(r'repne scas|rep movs|repe cmps', x) and ('edi' in t or 'esi' in t):
            return 'crash: %08x %s' % (a, x)
        m = re.match(r'(\w+) (\w+),(.*)$', x)
        if x.startswith('test') or x.startswith('cmp'):
            ops = re.findall(r'\b(e[a-ds][xip])\b', x)
            if any(o in t for o in ops):
                return None
        mj = re.match(r'jmp ([0-9A-F]{8})$', x)
        if mj:
            tgt = int(mj.group(1), 16)
            if tgt not in pos:
                return None
            i = pos[tgt]
            continue
        if x.startswith('j') or x.startswith('ret'):
            return None
        if x.startswith('call'):
            if 'ecx' in t and not x.startswith('call dword ptr'):
                return None  # the callee gets NULL in ecx: not claimed here
            t -= {'eax', 'ecx', 'edx'}
            i += 1
            continue
        if m:
            op, dst, src = m.group(1), m.group(2), m.group(3)
            srcs = re.findall(r'\b(e[a-ds][xip])\b', src)
            if dst in REGS:
                if op == 'mov' and src in t:
                    t.add(dst)
                elif op == 'lea' and re.match(r'\[(\w+)\+[0-9A-F]+h?\]$', src) and \
                        re.match(r'\[(\w+)', src).group(1) in t:
                    t.add(dst)
                elif op == 'add' and dst in t and re.match(r'[0-9A-F]+h?$', src):
                    pass
                elif op == 'xor' and src == dst:
                    t.discard(dst)
                else:
                    t.discard(dst)
        elif re.match(r'(pop|inc|dec|not|neg) (\w+)$', x):
            t.discard(x.split()[1])
        i += 1
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tier', default='ui')
    ap.add_argument('--reason', default='test')
    ap.add_argument('--func')
    ap.add_argument('--csv')
    ap.add_argument('--exe', default=os.environ.get('H3_GOG_EXE', ''))
    a = ap.parse_args()
    gaps = {}
    names = {}
    for r in csv.DictReader(open(ROOT + '/re/audit/branch_gaps.csv', encoding='utf-8')):
        if r['tier'] == a.tier and r['reason'] in a.reason.split(','):
            if a.func and a.func not in (r['name'], r['func']):
                continue
            gaps.setdefault(r['func'], set()).add(int(r['block'], 16))
            names[r['func']] = r['name']
    rows = []
    for f in sorted(gaps):
        fn, blocks, bl, ins = load_cached(f, a.exe)
        order = sorted(ins)
        pos = {x: i for i, x in enumerate(order)}
        for b in sorted(gaps[f]):
            if b not in blocks:
                continue
            tx = [x for x in order if b <= x < b + blocks[b]]
            if not tx or len(tx) > 3:
                continue
            m = re.match(r'(?:xor (\w+),\1|mov (\w+),0)$', ins[tx[0]])
            if not m:
                continue
            reg = m.group(1) or m.group(2)
            # the block is entered by `cmp ..,0FFFFFFFFh ; jne` falling through (or `je` to it)
            k = pos[tx[0]]

            def cmp_before(j):
                # the flags of the jump at order[j] come from `cmp ..,0FFFFFFFFh` (moves and pushes between)
                for q in range(j - 1, max(j - 6, -1), -1):
                    t = ins[order[q]]
                    if re.match(r'cmp .*,0FFFFFFFFh$', t):
                        return True
                    if not re.match(r'(mov|push|lea) ', t):
                        return False
                return False

            jumpers = [pos[x] for x in order if re.match(r'je %08X$' % b, ins[x])]
            entered = (k >= 1 and ins[order[k - 1]].startswith('jne') and cmp_before(k - 1)) or any(
                cmp_before(j) for j in jumpers)
            if not entered:
                continue
            res = follow(ins, order, pos, order[pos[tx[0]] + 1], {reg})
            if not res:
                continue
            print('%s %s %08x: %s' % (f, names[f], b, res))
            rows.append(('0x%08x' % int(f, 16), '0x%08x' % b, '0x%08x' % b, 'crash',
                         '%s: an id -1 (cmp -1) gives NULL in %s and the code after the join reads through it '
                         '(%s, no test between): the original faults (null_read_arms.py, uitest6)'
                         % (names[f], reg, res.split(': ', 1)[1])))
    if a.csv:
        with open(a.csv, 'w', newline='', encoding='utf-8') as fp:
            w = csv.writer(fp)
            w.writerow(['func', 'from', 'to', 'reason', 'note'])
            w.writerows(rows)
    print('%d rows' % len(rows))


if __name__ == '__main__':
    main()
