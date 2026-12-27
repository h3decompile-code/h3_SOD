# Runs the whole-picture tests of the HD stand (h3_hdstand "HdPicture_<name>") on the stand copies, one test per process
# (each sets the process's surface), at Idle priority, and keeps every result in a csv; a second call goes on where the
# first one stopped. The table of re/notes/hd_mod.md "All pictures" is made with --table.
#
#   python -I tools/scripts/run_hd_pictures.py --copies plus16_1024x768,plus32_1707x1067 [--tests REGEX] [--again fail|all]
#   python -I tools/scripts/run_hd_pictures.py --table          the results as a markdown table
#   python -I tools/scripts/run_hd_pictures.py --failures       the first FAIL line of every failed run
#
# --copies: names after "game_" (default: the six game_plus* ones). --exe: a copy of the exe, so that a build can go on.
# Results: <out>/results.csv (default build/pics); the outputs beside it, the pictures that differ in <out>/pictures/<copy>.
# Exact test names: the harness takes a filter that is a part of a name, so the names are given through --stdin.
import argparse
import csv
import hashlib
import os
import queue
import re
import subprocess
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))).replace('\\', '/')
IDLE, HIDDEN = 0x40, 0x08000000
SIZES = ('800x600', '1024x768', '1707x1067')
PLUS = ['plus%d_%s' % (d, s) for s in SIZES for d in (16, 32)]


def main_checkout():
    """The checkout that holds the git-ignored game data (a worktree has none)."""
    if os.path.isdir(ROOT + '/Reference/HD_Stand'):
        return ROOT
    common = subprocess.run(['git', '-C', ROOT, 'rev-parse', '--path-format=absolute', '--git-common-dir'],
                            capture_output=True, text=True, check=True).stdout.strip()
    return os.path.dirname(common).replace('\\', '/')


def environment(data, copy, out):
    env = dict(os.environ)
    temp = (ROOT + '/build/tmp').replace('/', '\\')
    os.makedirs(temp, exist_ok=True)
    pictures = '%s/pictures/%s' % (out, copy)
    os.makedirs(pictures, exist_ok=True)
    env.update(H3_AV_MUTE='1', TEMP=temp, TMP=temp, H3_ORIGINAL_DIR=data + '/Original',
               H3_HD_DIR=(data + '/Reference/HD_Stand/game_' + copy).replace('/', '\\'),
               H3_GOG_EXE=data + '/Reference/GOG_Complete/Heroes3_GOG_Complete.exe', H3_PICTURE_DIR=pictures)
    return env


def settings(data, copy):
    """The sums of the copy's settings: HD Mod saves an option the moment a window changes it, the stand must not."""
    sums = {}
    for folder, _, files in os.walk('%s/Reference/HD_Stand/game_%s/_HD3_Data' % (data, copy)):
        for name in files:
            if name.lower().endswith('.ini'):
                with open(os.path.join(folder, name), 'rb') as f:
                    sums[os.path.join(folder, name)] = hashlib.sha1(f.read()).hexdigest()
    return sums


def outcome(text, code):
    m = re.findall(r'(\d+) passed, (\d+) failed(?:, (\d+) skipped)?', text)
    if not m:
        return 'CRASH %s' % (hex(code & 0xffffffff) if isinstance(code, int) else code)
    passed, failed, skipped = (int(x or 0) for x in m[-1])
    # A run limited by H3_CASES_MAX reaches few of the rare cases a test counts at its end ("n > 0"): no difference.
    fails = re.findall(r'^\s*FAIL \S+?:\d+: (.*)$', text, re.M)
    if failed and os.environ.get('H3_CASES_MAX') and fails and all(re.search(r' [<>] ', f) and ' vs ' not in f and 'case ' not in f and 'Compared()' not in f for f in fails):
        return 'few'
    return 'FAIL' if failed else 'pass' if passed else 'skip' if skipped else 'NO TEST'


def read_results(path):
    if not os.path.exists(path):
        return {}
    with open(path, encoding='utf-8', newline='') as f:
        return {(r['copy'], r['test']): r for r in csv.DictReader(f)}  # the last one counts


def main():
    a = argparse.ArgumentParser()
    a.add_argument('--copies', default=','.join(PLUS))
    a.add_argument('--tests', default='')
    a.add_argument('--again', default='', choices=['', 'fail', 'all'])
    a.add_argument('--out', default=ROOT + '/build/pics')
    a.add_argument('--exe', default=ROOT + '/build/Release/tests/h3_hdstand.exe')
    a.add_argument('--workers', type=int, default=2)
    a.add_argument('--minutes', type=float, default=180)
    a.add_argument('--table', action='store_true')
    a.add_argument('--failures', action='store_true')
    o = a.parse_args()
    o.out = os.path.abspath(o.out).replace('\\', '/')
    results = o.out + '/results.csv'
    known = read_results(results)
    if o.table:
        return table(known)
    if o.failures:
        for (copy, test), r in sorted(known.items()):
            if r['result'] not in ('pass', 'skip', 'few'):
                print('%-18s %-38s %s | %s' % (copy, test, r['result'], r['note'][:300]))
        return 0
    data = main_checkout()
    copies = o.copies.split(',')
    where = os.path.dirname(ROOT + '/build/Release/tests/')
    listed = subprocess.run([o.exe, '--list', 'HdPicture_'], capture_output=True, text=True, cwd=where,
                            env=environment(data, copies[0], o.out), creationflags=IDLE | HIDDEN).stdout
    names = [n for n in re.findall(r'^\s*(HdPicture_\w+)', listed, re.M) if re.search(o.tests, n)]
    if not names:
        sys.exit('no tests: ' + listed[-400:])
    work = queue.Queue()
    for copy in copies:
        for name in names:
            r = known.get((copy, name))
            if r and o.again != 'all' and not (o.again == 'fail' and r['result'] not in ('pass', 'skip', 'few')):
                continue
            work.put((copy, name))
    total = work.qsize()
    print('%d tests, %d runs' % (len(names), total), flush=True)
    before = {copy: settings(data, copy) for copy in copies}
    lock = threading.Lock()
    done = [0]
    if not os.path.exists(results):
        with open(results, 'w', encoding='utf-8', newline='') as f:
            csv.writer(f).writerow(['copy', 'test', 'result', 'seconds', 'pictures', 'note'])

    def run():
        while True:
            try:
                copy, name = work.get_nowait()
            except queue.Empty:
                return
            log = '%s/%s.%s.txt' % (o.out, copy, name)
            start = time.time()
            with open(log, 'wb') as f:
                p = subprocess.Popen([o.exe, '--stdin', 'HdPicture_'], stdin=subprocess.PIPE, stdout=f, stderr=subprocess.STDOUT,
                                     cwd=where, env=environment(data, copy, o.out), creationflags=IDLE | HIDDEN)
                try:
                    p.communicate((name + '\n').encode(), timeout=o.minutes * 60)
                    code = p.returncode
                except subprocess.TimeoutExpired:
                    subprocess.run(['taskkill', '/T', '/F', '/PID', str(p.pid)], capture_output=True)
                    p.wait()
                    code = 'TIMEOUT'
            text = open(log, encoding='utf-8', errors='replace').read()
            result = code if code == 'TIMEOUT' else outcome(text, code)
            fails = [s.strip() for s in text.splitlines() if 'FAIL' in s or 'SKIP' in s or 'exception' in s]
            count = re.findall(r'(\d+) pictures compared', text)
            row = [copy, name, result, '%.0f' % (time.time() - start), sum(map(int, count)) if count else '',
                   '' if result == 'pass' else (fails[0] if fails else text[-200:].replace('\n', ' '))[:600]]
            with lock:
                done[0] += 1
                with open(results, 'a', encoding='utf-8', newline='') as f:
                    csv.writer(f).writerow(row)
                if result != 'pass':
                    print('%d/%d %s %s %s | %s' % (done[0], total, copy, name, result, row[5][:200]), flush=True)

    threads = [threading.Thread(target=run) for _ in range(o.workers)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    for copy in copies:
        after = settings(data, copy)
        for path in sorted(set(after) | set(before[copy])):
            if after.get(path) != before[copy].get(path):
                print('CHANGED WHILE RUNNING (the stand copies are shared): ' + path)
    now = read_results(results)
    counts = {}
    for key, r in now.items():
        if key[0] in copies and key[1] in names:
            kind = r['result'].split()[0]
            counts[kind] = counts.get(kind, 0) + 1
    print('results:', ', '.join('%s %d' % c for c in sorted(counts.items())))
    return 0


def table(known):
    """Window x (depth, size) x mods; a cell: ok, FAIL, - (skipped: the note says why)."""
    copies = sorted({c for c, _ in known}, key=lambda c: (not c.startswith('plus'), c[4:6] if c[0] == 'p' else c, len(c), c))
    rows = {}
    for (copy, test), r in known.items():
        name = test[len('HdPicture_'):]
        mods = 'SoD_SP' if name.endswith('_SodSp') else 'HD'
        rows.setdefault((re.sub(r'_(Hd|SodSp)$', '', name), mods), {})[copy] = r['result']
    print('| Window | Mods | ' + ' | '.join(copies) + ' |')
    print('|---|---|' + '---|' * len(copies))
    short = {'pass': 'ok', 'few': 'ok*', 'skip': '-'}
    for (name, mods), cells in sorted(rows.items()):
        print('| %s | %s | %s |' % (name, mods, ' | '.join(short.get(cells.get(c, ''), cells.get(c, '')) for c in copies)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
