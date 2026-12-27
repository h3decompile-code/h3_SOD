"""Which of HD Mod's injections does a test of the HD stand really compare?

Each injection of a list is left out of the image alone (H3_HD_DROP) and the test runs again in a process of its own: a
row counts as compared when the test, which passes with everything in place, then fails (or the image crashes, or the
test hangs). The results are kept in a CSV (one line per injection and test), and a run goes on where the last one stopped.

  python -I tools/scripts/hd_drop_check.py --exe build/Release/tests/h3_hdstand.exe --stands <folder of the stand copies>
      --rows rows.txt --test HdPicture_MapDraw --copy game_pic16_1024x768 [--options hiresmap=1] [--env NAME=VALUE]
      [--workers 3] [--timeout 300] [--out re/patchmap/hd_drop_proof.csv]

rows.txt: one hexadecimal address a line (the rest of the line is ignored).
"""
import argparse
import concurrent.futures
import csv
import os
import re
import subprocess
import sys
import threading
import time

IDLE = 0x40
NO_WINDOW = 0x08000000


def run(args, drop):
    env = dict(os.environ)
    env['H3_HD_DIR'] = os.path.join(args.stands, args.copy).replace('/', '\\')
    env['H3_AV_MUTE'] = '1'
    for item in args.env:
        name, value = item.split('=', 1)
        env[name] = value
    if args.options:
        env['H3_HD_OPTIONS'] = args.options
    if drop:
        env['H3_HD_DROP'] = drop
    start = time.time()
    try:
        p = subprocess.run([args.exe, args.test], env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, timeout=args.timeout, creationflags=IDLE | NO_WINDOW)
        text = p.stdout.decode('utf-8', 'replace')
        m = re.search(r'(\d+) passed, (\d+) failed, (\d+) skipped', text)
        if not m:
            result = 'crash'
        elif int(m[2]):
            result = 'fail'
        elif int(m[1]):
            result = 'pass'
        else:
            result = 'skip'
    except subprocess.TimeoutExpired as e:
        text, result = (e.stdout or b'').decode('utf-8', 'replace'), 'hang'
    first = next((l.strip() for l in text.splitlines() if re.search(r'FAIL|fault|\.cpp', l)), '')
    return result, time.time() - start, first, text


def main():
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe', required=True)
    ap.add_argument('--stands', required=True)
    ap.add_argument('--rows', required=True)
    ap.add_argument('--test', required=True)
    ap.add_argument('--copy', required=True)
    ap.add_argument('--options', default='')
    ap.add_argument('--env', action='append', default=[])
    ap.add_argument('--workers', type=int, default=3)
    ap.add_argument('--timeout', type=int, default=300)
    ap.add_argument('--out', default='re/patchmap/hd_drop_proof.csv')
    args = ap.parse_args()
    args.exe = os.path.abspath(args.exe)
    rows = [l.split()[0].lower() for l in open(args.rows, encoding='utf-8') if l.strip().startswith('0x')]
    key = (args.test, args.copy, args.options)
    done = {}
    if os.path.exists(args.out):
        with open(args.out, encoding='utf-8', newline='') as f:
            for r in csv.DictReader(f):
                done[(r['test'], r['copy'], r['options'], r['eng'])] = r['result']
    base, seconds, first, text = run(args, '')
    print(f'{args.test} on {args.copy} {args.options}: {base} in {seconds:.0f} s {first}')
    if base != 'pass':
        print(text[-3000:])
        return 1
    todo = [a for a in rows if key + (a,) not in done]
    lock = threading.Lock()
    fresh = not os.path.exists(args.out)
    with open(args.out, 'a', encoding='utf-8', newline='') as f:
        w = csv.writer(f)
        if fresh:
            w.writerow(['eng', 'test', 'copy', 'options', 'result'])

        def one(a):
            result, _, line, _ = run(args, a)
            with lock:
                w.writerow([a, args.test, args.copy, args.options, result])
                f.flush()
                done[key + (a,)] = result
                print(a, result, line[:150], flush=True)

        with concurrent.futures.ThreadPoolExecutor(args.workers) as pool:
            list(pool.map(one, todo))
    passed = [a for a in rows if done.get(key + (a,)) in ('pass', 'skip')]
    print(f'{len(rows) - len(passed)} of {len(rows)} compared; not noticed: {" ".join(passed)}')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
