"""Branch gaps that sit behind a VC6 std::string test on a string the same code just zeroed (UI round 6).

VC6's inlined std::string constructor / assign into a fresh object writes `mov dword ptr [R+4],Z` (Z a register
zeroed by `xor Z,Z`) and, with no call in between, reads it back and tests it: `mov X,dword ptr [R+4] ; cmp X,Z ;
je/jne`. The arm taken when the pointer is not NULL (the shared-buffer reference-count arms, _Tidy of the old
buffer) can never run. This script finds those tests in the functions of branch_gaps.csv and lists the open / test
gaps that only those arms reach (gap_cfg's reachability with the arm's edge removed).

  python -I tools/scripts/fresh_string_arms.py [--tier ui] [--reason test] [--func <name or addr>] [--csv out.csv]

The --csv output has branch_triage.csv's columns (func, from, to, reason dead, note). Read each function's asm
(gap_cfg.py asm) before adding its rows: the script checks the straight-line code only.
"""
import argparse
import csv
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gap_cfg  # noqa: E402

ROOT = gap_cfg.ROOT
BAD = re.compile(r'^(call|ret|jmp|j\w+|rep|repne|repe)\b')


NORETURN = {'0060AB3B', '0060AB86'}  # std::_Xlen / _Xran (throw): their blocks do not fall through


def find_tests(fn, blocks, bl, ins):
    """(block, dead side, register, store address) for each test of a just-zeroed string pointer."""
    order = sorted(ins)
    pos = {a: i for i, a in enumerate(order)}
    starts = set(bl)
    # predecessors of each block start (jumps and fall-throughs; a no-return call does not fall through)
    preds = {b: [] for b in bl}
    for k, b in enumerate(bl):
        tx = [a for a in order if b <= a < b + blocks[b]]
        if not tx:
            continue
        last = ins[tx[-1]]
        mj = re.match(r'(j\w+) ([0-9A-F]{8})$', last)
        if mj and int(mj.group(2), 16) in preds:
            preds[int(mj.group(2), 16)].append(tx[-1])
        nxt = b + blocks[b]
        mc = re.match(r'call ([0-9A-F]{8})$', last)
        falls = not (last.startswith('jmp') or last.startswith('ret') or (mc and mc.group(1) in NORETURN))
        if falls and nxt in preds:
            preds[nxt].append(tx[-1])

    def writes(t, r):
        if re.match(r'(mov|lea|add|sub|and|or|xor|shl|shr|sar|imul|movzx|movsx|neg|not|xchg) %s,' % r, t):
            return True
        return bool(re.match(r'(pop|inc|dec|neg|not) %s$' % r, t))

    def back(a, obj, zero, want, depth, seen):
        """True when every path backwards from the instruction before `a` meets `want` first."""
        if depth > 200 or (a, want) in seen:
            return depth <= 200
        seen.add((a, want))
        i = pos[a] - 1
        while True:
            if order[i + 1] in starts:  # the instruction at order[i+1] starts a block: follow its predecessors
                ps = preds.get(order[i + 1], [])
                if not ps:
                    return False
                return all(back_from(p, obj, zero, want, depth + 1, seen) for p in ps)
            if i < 0:
                return False
            if check(order[i], obj, zero, want, depth, seen) is not None:
                return check(order[i], obj, zero, want, depth, seen)
            i -= 1

    def back_from(a, obj, zero, want, depth, seen):
        r = check(a, obj, zero, want, depth, seen)
        if r is not None:
            return r
        return back(a, obj, zero, want, depth, seen)

    def check(a, obj, zero, want, depth, seen):
        t = ins[a]
        if want == 'store' and re.match(r'mov dword ptr \[%s\+4\],%s$' % (obj, zero), t):
            return back(a, obj, zero, 'xor', depth + 1, seen)
        if want == 'xor' and t == 'xor %s,%s' % (zero, zero):
            return True
        if t.startswith('call') or t.startswith('ret'):
            return False
        if writes(t, zero) or (want == 'store' and writes(t, obj)):
            return False
        if want == 'store' and re.search(r'dword ptr \[%s\+4\]' % obj, t) and t.startswith('mov dword ptr'):
            return False
        return None

    out = []
    for b in bl:
        tx = [a for a in order if b <= a < b + blocks[b]]
        if len(tx) < 3:
            continue
        last = [ins[a] for a in tx[-3:]]
        m1 = re.match(r'mov (\w+),dword ptr \[(\w+)\+4\]$', last[0])
        m2 = re.match(r'cmp (\w+),(\w+)$', last[1])
        m3 = re.match(r'(je|jne) ([0-9A-F]{8})$', last[2])
        if not (m1 and m2 and m3) or m2.group(1) != m1.group(1):
            continue
        reg, obj, zero = m1.group(1), m1.group(2), m2.group(2)
        if zero == obj or not re.match(r'e[a-ds][xip]$', zero):
            continue
        if not back(tx[-3], obj, zero, 'store', 0, set()):
            continue
        dead = 'f' if m3.group(1) == 'je' else 't'
        out.append((b, dead, obj, '%08x' % tx[-3]))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tier', default='ui')
    ap.add_argument('--reason', default='test')
    ap.add_argument('--func')
    ap.add_argument('--csv')
    ap.add_argument('--exe', default=os.environ.get('H3_GOG_EXE', ''))
    a = ap.parse_args()
    funcs = {}
    for r in csv.DictReader(open(ROOT + '/re/audit/branch_gaps.csv', encoding='utf-8')):
        if r['tier'] == a.tier and r['reason'] in a.reason.split(','):
            if a.func and a.func not in (r['name'], r['func']):
                continue
            funcs.setdefault(r['func'], r['name'])
    rows = []
    for f, name in sorted(funcs.items()):
        fn, gap, blocks, bl, ins = gap_cfg.load(f, gap_cfg.DUMPBIN, a.exe)
        if not bl:
            continue
        tests = find_tests(fn, blocks, bl, ins)
        if not tests:
            continue
        succ, last2, full = gap_cfg.cfg(blocks, bl, ins)
        removed = {(b, side) for b, side, _, _ in tests}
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
        # switch tables: every block a jump table may reach counts as reachable (as gap_cfg does)
        for b in bl:
            if re.search(r'jmp dword ptr \[', full[b]):
                seen |= set(bl)
        dead = sorted(b for b in bl if b not in seen and gap.get(b) in ('open', 'test'))
        if not dead:
            continue
        stores = ', '.join('%08x (tested at %s, [%s+4])' % (b, s, o) for b, _, o, s in tests)
        print('%s %s: %d gaps behind %s' % (f, name, len(dead), stores))
        for d in dead:
            print('    %08x' % d)
            rows.append(('0x%08x' % int(f, 16), '0x%08x' % d, '0x%08x' % d, 'dead',
                         '%s: VC6 std::string inlined into a string this code just zeroed ([%s+4] set to 0 and tested at %s, '
                         'read back and tested with no call between): the not-NULL arm (the shared buffer\'s '
                         'reference count, _Tidy) never runs (fresh_string_arms.py, uitest6)'
                         % (name, tests[0][2], tests[0][3])))
    if a.csv:
        with open(a.csv, 'w', newline='', encoding='utf-8') as fp:
            w = csv.writer(fp)
            w.writerow(['func', 'from', 'to', 'reason', 'note'])
            w.writerows(rows)
    print('%d rows' % len(rows))


if __name__ == '__main__':
    main()
