"""Narrows an order-dependent diff test's chain down to the earlier tests that break it.

    python -I tools/scripts/order_bisect.py TARGET [EARLIER ...] [--chain <out>.order.txt] [--exe path]
                                            [--minutes 30] [--log path]

The runner (run_suite.py) writes each order-dependent test's chain - the items its worker process ran before it - to
<out>.order.txt. This script runs `h3_difftest --stdin` with a subset of that chain followed by TARGET, in one fresh
process, and keeps the subsets after which TARGET still fails (ddmin, delta debugging: halves, then quarters, ...,
then single tests). The result is a minimal list of earlier tests (usually one or two) after which TARGET fails;
`h3_difftest --stdin` with that list and TARGET reproduces it, and H3_DATA_TRACE / H3_GLOBALS_TRACE / H3_CACHE_TRACE
on that run name what the earlier test leaves.

The environment is the suite's: H3_ORIGINAL_DIR and H3_GOG_EXE from the exe's checkout (falling back to the main
checkout's, as run_suite.ps1 does), H3_AV_MUTE=1, Idle priority.
"""
import argparse
import os
import re
import subprocess
import sys

IDLE_PRIORITY_CLASS = 0x40
CREATE_NO_WINDOW = 0x08000000


def suite_env(root):
    env = dict(os.environ)
    env.setdefault('H3_AV_MUTE', '1')
    common = None
    try:
        common = subprocess.run(['git', '-C', root, 'rev-parse', '--path-format=absolute', '--git-common-dir'],
                                capture_output=True, text=True).stdout.strip()
    except OSError:
        pass
    main = os.path.dirname(common) if common else root
    for var, rel in (('H3_ORIGINAL_DIR', 'Original'),
                     ('H3_GOG_EXE', os.path.join('Reference', 'GOG_Complete', 'Heroes3_GOG_Complete.exe'))):
        if var in env:
            continue
        here = os.path.join(root, rel)
        env[var] = here if os.path.exists(here) else os.path.join(main, rel)
    return env


def run(args, env, earlier, target, log):
    """True when TARGET fails (or the process dies while it runs) after EARLIER in one process."""
    names = list(earlier) + [target]
    p = subprocess.Popen([args.exe, '--stdin'], cwd=args.root, env=env, stdin=subprocess.PIPE,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         creationflags=IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW)
    try:
        out, _ = p.communicate(('\n'.join(names) + '\n').encode(), timeout=args.minutes * 60)
    except subprocess.TimeoutExpired:
        subprocess.run(['taskkill', '/T', '/F', '/PID', str(p.pid)], capture_output=True)
        out, _ = p.communicate()
        out += b'\n[order_bisect] TIMEOUT\n'
    text = out.decode('latin-1')
    if log:
        log.write(f'===== {len(earlier)} earlier: {" ".join(earlier)}\n{text}\n')
        log.flush()
    t = re.escape(target)
    if re.search(rf'^\[  OK  \] {t} ', text, re.M) or re.search(rf'^\[ SKIP \] {t}:', text, re.M):
        return False
    started = re.search(rf'^\[ RUN  \] {t}\s*$', text, re.M)
    failed = re.search(rf'^\[ FAIL \] {t} ', text, re.M)
    if failed or started:  # a FAIL line, or the process ended (fault, timeout) inside TARGET
        return True
    # It never reached TARGET: an earlier test broke the process; not this chain's answer.
    print(f'[order_bisect] the process ended before {target} (exit {p.returncode}); counted as passing')
    return False


def ddmin(items, fails):
    """A 1-minimal subset of ITEMS for which fails(subset) holds (Zeller's ddmin, order kept)."""
    n = 2
    while len(items) >= 2:
        size = len(items) // n
        chunks = [items[i:i + size] for i in range(0, len(items), size)] if size else [[x] for x in items]
        reduced = False
        for c in chunks:
            if fails(c):
                items, n, reduced = c, 2, True
                break
        if not reduced:
            for i in range(len(chunks)):
                rest = [x for j, c in enumerate(chunks) if j != i for x in c]
                if rest and fails(rest):
                    items, n, reduced = rest, max(n - 1, 2), True
                    break
        if not reduced:
            if n >= len(items):
                break
            n = min(len(items), 2 * n)
    return items


def main():
    root0 = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    ap = argparse.ArgumentParser()
    ap.add_argument('target')
    ap.add_argument('earlier', nargs='*')
    ap.add_argument('--chain', default='', help="the runner's <out>.order.txt: TARGET's chain from there")
    ap.add_argument('--exe', default=os.path.join(root0, 'build', 'Release', 'tests', 'h3_difftest.exe'))
    ap.add_argument('--minutes', type=float, default=30, help="one run's limit")
    ap.add_argument('--log', default='', help='every run\'s output appended here')
    args = ap.parse_args()
    args.exe = os.path.abspath(args.exe)
    args.root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(args.exe))))
    env = suite_env(args.root)
    earlier = list(args.earlier)
    if args.chain:
        with open(args.chain, encoding='utf-8') as f:
            for line in f:
                name, _, rest = line.partition(':')
                if name.strip() == args.target:
                    earlier += rest.split()
    if not earlier:
        print('[order_bisect] no earlier tests (give them or --chain)')
        return 2
    log = open(args.log, 'a', encoding='utf-8') if args.log else None
    runs = [0]

    def fails(subset):
        runs[0] += 1
        r = run(args, env, subset, args.target, log)
        print(f'[order_bisect] run {runs[0]}: {len(subset)} earlier -> {"FAIL" if r else "pass"}'
              f'{"  " + " ".join(subset) if len(subset) <= 6 else ""}')
        sys.stdout.flush()
        return r

    if run(args, env, [], args.target, log):
        print(f'[order_bisect] {args.target} fails alone: not order-dependent')
        return 1
    if not fails(earlier):
        print(f'[order_bisect] {args.target} passes after the whole chain ({len(earlier)} tests): not reproduced')
        return 1
    found = ddmin(earlier, fails)
    print(f'[order_bisect] {args.target} fails after: {" ".join(found)}  ({runs[0]} runs)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
