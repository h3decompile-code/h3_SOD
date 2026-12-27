"""The diff suite in parallel, hang- and crash-proof (the runner run_suite.ps1 calls; also usable on its own).

    python -I tools/scripts/run_suite.py [--filter "Diff_A|Diff_B"] [--out path] [--workers K] [--hang-minutes 30]
                                         [--minutes 0] [--exe path] [--times path] [--serial "Diff_X|Diff_Y"]

How it works:
- `h3_difftest --list [filter]` gives the selected tests (the filter, H3_SKIP and H3_FROM applied as in one run).
- K worker processes `h3_difftest --stdin` (Idle priority, each with its own %TEMP%) take the tests from one work
  queue, longest first by the times of earlier runs (the times file; separate tables for the sampled and the H3_FULL
  run). A worker gets the next name when it prints the previous test's result line.
- A test without a result line for --hang-minutes (or --hang-factor x its last time, whichever is longer) is HUNG - of
  processor time when it goes on computing (hang_judge.py: other sessions' builds may leave it a tenth of a processor): the
  worker's process tree is killed (`taskkill /T /F /PID`, only the PIDs this runner started and their children), a
  new worker takes the rest of the queue. A worker that ends while a test runs (an image fault, an abort) records the
  test as CRASHED and is replaced the same way. A hung test is not retried; <out>.<test>.dmp is its minidump.
- A test that FAILED or CRASHED in a worker runs once more alone, in a fresh harness process (--no-retry: not). If it
  passes there, it failed only after the other tests its worker ran before it (state left in the image or in our
  side by an earlier test): it counts as passed, its fresh-process output replaces the worker's, and the summary lists
  it on an "order-dependent: ..." line (the worker's failing output stays in <out>.w<N>.txt). A failure there too is
  a real failure, recorded with the worker's output. Order-dependent tests are a separate count on the summary line
  ("..., D order-dependent"); each one's chain - the items its worker process ran before it - goes to <out>.order.txt
  (`name: earlier1 earlier2 ...`), which tools/scripts/order_bisect.py narrows down to the earlier tests that break it.
  --strict-order: exit 4 when nothing failed but some test passed only alone.
- Tests named by --serial (substrings, '|'-separated) run after the others, alone, in one worker.
- The runner and all its workers sit in one job object that kills them all if the runner itself ends.

Output (--out): each test's lines in the order of the registry, then "[ FAIL ] name (HUNG...)" / "(CRASHED...)" for
those, a "hung: ..." / "crashed: ..." line and the summary "N passed, M failed, K skipped, D order-dependent" (hung and
crashed tests count as failed; order-dependent ones as passed, D of the N), as the old one-process run ends with. Each worker's raw output is in <out>.w<N>.txt and
its stderr in <out>.w<N>.err. Exit code: 0 all passed, 1 failures, 4 (--strict-order) order-dependent tests, 77 the harness skipped (no reference
exe), 2 error.
"""
import argparse
import ctypes
import ctypes.wintypes as wt
import json
import os
import queue
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # python -I leaves it out
from hang_judge import Judge, TreeCpu  # noqa: E402

IDLE_PRIORITY_CLASS = 0x40
CREATE_NO_WINDOW = 0x08000000
SKIP_CODE = 77
RESTART_CODE = 78  # a worker that leaves the test sent to a fresh process (tests/test.h kRestartCode)

RE_RUN = re.compile(rb'^\[ RUN  \] (\S+)')
RE_OK = re.compile(rb'^\[  OK  \] (\S+) ([0-9.]+) s')
RE_FAIL = re.compile(rb'^\[ FAIL \] (\S+) \((\d+)\) ([0-9.]+) s')
RE_SKIP = re.compile(rb'^\[ SKIP \] ([^\s:]+):')
RE_PART_SUM = re.compile(rb'^\[part-sum\] (\S+) (-?\d+) (-?\d+)')
RE_PART_ANY = re.compile(rb'^\[part-any\] ([01]) (.*?)\r?$')
RE_MISS = re.compile(rb'^\[ MISS \] (\S+)')


def kill_on_close_job():
    """Puts this process (and so every process it starts later) into a job that is killed when the runner ends."""
    try:
        k32 = ctypes.WinDLL('kernel32', use_last_error=True)

        class BasicLimit(ctypes.Structure):
            _fields_ = [('PerProcessUserTimeLimit', ctypes.c_int64), ('PerJobUserTimeLimit', ctypes.c_int64),
                        ('LimitFlags', wt.DWORD), ('MinimumWorkingSetSize', ctypes.c_size_t),
                        ('MaximumWorkingSetSize', ctypes.c_size_t), ('ActiveProcessLimit', wt.DWORD),
                        ('Affinity', ctypes.c_size_t), ('PriorityClass', wt.DWORD), ('SchedulingClass', wt.DWORD)]

        class IoCounters(ctypes.Structure):
            _fields_ = [(n, ctypes.c_uint64) for n in ('r', 'w', 'o', 'rb', 'wb', 'ob')]

        class ExtLimit(ctypes.Structure):
            _fields_ = [('Basic', BasicLimit), ('Io', IoCounters), ('ProcessMemoryLimit', ctypes.c_size_t),
                        ('JobMemoryLimit', ctypes.c_size_t), ('PeakProcessMemoryUsed', ctypes.c_size_t),
                        ('PeakJobMemoryUsed', ctypes.c_size_t)]

        k32.CreateJobObjectW.restype = wt.HANDLE
        job = k32.CreateJobObjectW(None, None)
        info = ExtLimit()
        info.Basic.LimitFlags = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
        k32.SetInformationJobObject(wt.HANDLE(job), 9, ctypes.byref(info), ctypes.sizeof(info))
        k32.GetCurrentProcess.restype = wt.HANDLE
        if not k32.AssignProcessToJobObject(wt.HANDLE(job), wt.HANDLE(k32.GetCurrentProcess())):
            print(f'[runner] no job object ({ctypes.get_last_error()}): workers may outlive a killed runner')
        return job  # kept open for the runner's lifetime
    except Exception as e:  # noqa: BLE001 - the runner works without it
        print(f'[runner] no job object: {e}')
        return None


def write_dump(pid, path):
    """A small minidump (threads, stacks, the memory they point to, global data) of a hung worker, before it is killed."""
    try:
        k32, dbg = ctypes.WinDLL('kernel32', use_last_error=True), ctypes.WinDLL('dbghelp', use_last_error=True)
        k32.OpenProcess.restype = k32.CreateFileW.restype = wt.HANDLE
        k32.CreateFileW.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD, ctypes.c_void_p, wt.DWORD, wt.DWORD, wt.HANDLE]
        dbg.MiniDumpWriteDump.argtypes = [wt.HANDLE, wt.DWORD, wt.HANDLE, wt.DWORD] + [ctypes.c_void_p] * 3
        k32.CloseHandle.argtypes = [wt.HANDLE]
        invalid = ctypes.c_void_p(-1).value
        process = k32.OpenProcess(0x1F0FFF, False, pid)  # PROCESS_ALL_ACCESS
        file = k32.CreateFileW(path, 0x40000000, 0, None, 2, 0x80, None)  # GENERIC_WRITE, CREATE_ALWAYS
        # MiniDumpWithDataSegs | WithIndirectlyReferencedMemory | WithThreadInfo
        ok = process and file != invalid and dbg.MiniDumpWriteDump(process, pid, file, 0x1 | 0x40 | 0x1000,
                                                                   None, None, None)
        error = ctypes.get_last_error() & 0xffffffff
        if file != invalid:
            k32.CloseHandle(file)
        if process:
            k32.CloseHandle(process)
        print(f'[runner] dump of the hung worker: {path}' if ok else f'[runner] no dump of the hung worker: {error:#x}')
    except Exception as e:  # noqa: BLE001 - the run goes on without it
        print(f'[runner] no dump of the hung worker: {e}')


def child_of(pid):
    """The process that runs the tests: the harness starts itself again with the exe's address range reserved, and some
    tests start programs of their own (Diff_E2EMenu): the last of the line."""
    while True:
        child = largest_child(pid)
        if child is None:
            return pid
        pid = child


def largest_child(pid):
    try:
        out = subprocess.run(['powershell', '-NoProfile', '-Command',
                              f'(Get-CimInstance Win32_Process -Filter "ParentProcessId={pid}" | '
                              'Sort-Object WorkingSetSize -Descending | Select-Object -First 1).ProcessId'],
                             capture_output=True, timeout=60, creationflags=CREATE_NO_WINDOW).stdout
        return int(out)
    except (OSError, ValueError, subprocess.TimeoutExpired):
        return None


def kill_tree(pid):
    subprocess.run(['taskkill', '/T', '/F', '/PID', str(pid)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   creationflags=CREATE_NO_WINDOW)


class Worker:
    def __init__(self, wid, gen, args, env, events, tmp_root):
        self.wid, self.gen = wid, gen
        self.current = None  # the test sent to it and not finished yet
        self.running = False  # the current test printed its [ RUN  ] line
        self.sent_at = 0.0
        self.started = False  # printed a [ RUN  ] line since its start
        self.done = False
        self.closed_at = None  # when its input was closed (the queue is empty): it should end soon
        self.history = []  # the items this process ran before the current one, in order (order-dependence chains)
        self.tmp = os.path.join(tmp_root, f'w{wid}_{gen}')
        os.makedirs(self.tmp, exist_ok=True)
        wenv = dict(env, TEMP=self.tmp, TMP=self.tmp)
        self.raw = open(f'{args.out}.w{wid}.txt', 'ab')
        self.err = open(f'{args.out}.w{wid}.err', 'ab')
        self.raw.write(f'=== worker {wid} start {gen} ===\n'.encode())
        self.proc = subprocess.Popen([args.exe, '--stdin'], cwd=args.root, env=wenv, stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=self.err,
                                     creationflags=IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW)
        self.judge = Judge(TreeCpu(self.proc._handle).seconds)
        threading.Thread(target=self._read, args=(events,), daemon=True).start()

    def _read(self, events):
        for line in iter(self.proc.stdout.readline, b''):
            events.put((self, line))
        events.put((self, None))

    def send(self, name):
        self.current, self.sent_at, self.running = name, time.monotonic(), False
        self.judge.start()
        try:
            self.proc.stdin.write(name.encode() + b'\n')
            self.proc.stdin.flush()
        except OSError:
            pass  # it died; its end of output comes as an event

    def close_input(self):
        self.closed_at = time.monotonic()
        try:
            self.proc.stdin.close()
        except OSError:
            pass


def load_times(path, mode):
    try:
        with open(path, encoding='utf-8') as f:
            return json.load(f).get(mode, {})
    except (OSError, ValueError):
        return {}


SEED = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'suite_times_seed.json')


def parse_log_times(paths):
    """Each test's time from harness outputs (old one-process runs or this runner's): the last one seen wins."""
    out = {}
    for p in paths:
        cur = None
        with open(p, 'rb') as f:
            for line in f:
                m = RE_RUN.match(line)
                if m and cur is None:
                    cur = m.group(1).decode('latin-1')
                    continue
                for rx in (RE_OK, RE_FAIL):
                    m = rx.match(line)
                    if m and m.group(1).decode('latin-1') == cur:
                        out[cur] = float(m.group(m.lastindex))
                        cur = None
                if RE_SKIP.match(line) and RE_SKIP.match(line).group(1).decode('latin-1') == cur:
                    cur = None
    return out


def save_times(path, mode, measured):
    try:
        with open(path, encoding='utf-8') as f:
            data = json.load(f)
    except (OSError, ValueError):
        data = {}
    table = data.setdefault(mode, {})
    table.update(measured)
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as f:
        json.dump(data, f, indent=0, sort_keys=True)


def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    ap = argparse.ArgumentParser()
    ap.add_argument('--filter', default='')
    ap.add_argument('--out', default=os.path.join(tempfile.gettempdir(), 'h3_suite.txt'))
    ap.add_argument('--workers', type=int, default=0, help='0: min(6, cores/3)')
    ap.add_argument('--hang-minutes', type=float, default=30)
    ap.add_argument('--hang-factor', type=float, default=3,
                    help="a test's hang limit is also at least this many times its last time")
    ap.add_argument('--minutes', type=float, default=0, help='overall limit, 0: none')
    ap.add_argument('--exe', default=os.path.join(root, 'build', 'Release', 'tests', 'h3_difftest.exe'),
                    help="the harness; its checkout (4 levels up) is the workers' current directory")
    ap.add_argument('--times', default='', help="default: <the exe's checkout>/build/suite_times.json")
    ap.add_argument('--serial', default='', help="tests (substrings, '|') run alone after the others")
    ap.add_argument('--part-seconds', type=float, default=300,
                    help='a partable test (--list marks it "+") is split into parts of about this many seconds')
    ap.add_argument('--no-retry', action='store_true',
                    help='do not rerun a failed or crashed test alone in a fresh process')
    ap.add_argument('--strict-order', action='store_true',
                    help='exit 4 when every test passed but some only alone (order-dependent)')
    ap.add_argument('--max-parts', type=int, default=16, help='0 or 1: never split')
    ap.add_argument('--seed', nargs='+', metavar='LOG',
                    help='only write the times of these harness outputs into the times file (H3_FULL: the full table)')
    args = ap.parse_args()
    args.exe = os.path.abspath(args.exe)
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(args.exe))))
    args.root = root
    if not args.times:
        args.times = os.path.join(root, 'build', 'suite_times.json')
    if args.workers <= 0:
        args.workers = max(1, min(6, (os.cpu_count() or 2) // 3))

    full = os.environ.get('H3_FULL', '') not in ('', '0')
    mode = 'full' if full else 'sample'
    if args.seed:
        seeded = parse_log_times(args.seed)
        save_times(args.times, mode, seeded)
        print(f'[runner] {len(seeded)} times ({mode}) written to {args.times}')
        return 0
    t_start = time.monotonic()
    job = kill_on_close_job()  # noqa: F841 - must stay referenced
    env = dict(os.environ)

    listing = subprocess.run([args.exe, '--list'] + ([args.filter] if args.filter else []), cwd=root, env=env,
                             capture_output=True, creationflags=CREATE_NO_WINDOW)
    if listing.returncode != 0:
        print(f'[runner] {args.exe} --list failed: exit {listing.returncode}')
        return 2
    order = [n for n in listing.stdout.decode('latin-1').splitlines() if n]
    if any(not re.fullmatch(r'\w+\+?', n) for n in order):
        # An older harness takes "--list" for a filter and runs nothing: run_suite.ps1 falls back to one process.
        print(f'[runner] {args.exe} has no --list (an older harness)')
        return 3
    partable = {n[:-1] for n in order if n.endswith('+')}
    order = [n.rstrip('+') for n in order]
    index = {n: i for i, n in enumerate(order)}
    times = dict(load_times(SEED, mode), **load_times(args.times, mode))  # the committed seed, then this checkout's
    default_time = sorted(times.values())[len(times) // 2] if times else 30.0
    est = {n: float(times.get(n, default_time)) for n in order}
    # A long partable test runs as parts "Name@i/K" (test::PartSpec), each part a queue item of its own.
    items_of = {}
    for n in order:
        k = 1
        if n in partable and args.max_parts > 1:
            k = max(1, min(args.max_parts, int(-(-est[n] // args.part_seconds))))
        items_of[n] = [n] if k == 1 else [f'{n}@{i}/{k}' for i in range(k)]
        for it in items_of[n]:
            est[it] = est[n] / k
    serial_keys = [s for s in args.serial.split('|') if s]
    serial = [it for n in order if any(k in n for k in serial_keys) for it in items_of[n]]
    serial_set = set(serial)
    all_items = [it for n in order for it in items_of[n]]
    parallel = sorted((it for it in all_items if it not in serial_set),
                      key=lambda it: (-est[it], index[it.split('@')[0]], it))
    pending = list(parallel)
    split = [n for n in order if len(items_of[n]) > 1]
    print(f'[runner] {len(order)} tests ({mode}), {len(all_items)} queue items ({len(split)} tests split), '
          f'{args.workers} workers, hang limit {args.hang_minutes:g} min, {len(serial)} serial; '
          f'times known for {sum(1 for n in order if n in times)}')
    sys.stdout.flush()

    for suffix in ('.txt', '.err'):
        for w in range(max(args.workers, 1)):
            try:
                os.remove(f'{args.out}.w{w}{suffix}')
            except OSError:
                pass
    # Short names: the original opens files with OpenFile, which refuses a path of 128 characters or more, and the
    # tests add up to 38 of their own (\h3_difftest_uit7pcx_<pid>\u7_10.pcx).
    tmp_root = os.path.join(tempfile.gettempdir(), f'hs{os.getpid()}')
    if len(tmp_root) + len('\\w0_10') + 38 >= 128:
        print(f'[runner] WARNING: %TEMP% is too long ({len(tmp_root)}): the original cannot open the test files there')
    events = queue.Queue()
    blocks = {}  # test -> its output lines
    result = {}  # test -> ('OK'|'FAIL'|'SKIP'|'HUNG'|'CRASHED'|'MISS'|'NOT RUN', detail)
    ran_after = {}  # test -> the items its worker process ran before it (the chain that may have broken it)
    measured = {}
    header = []
    gens = {}
    workers = []
    startup_failures = 0
    restarts = 0  # workers that stopped for a fresh process (RESTART_CODE)
    harness_skip = False
    serial_phase = False

    def start_worker(wid):
        gens[wid] = gens.get(wid, 0) + 1
        w = Worker(wid, gens[wid], args, env, events, tmp_root)
        workers.append(w)
        feed(w)
        return w

    def feed(w):
        if pending:
            w.send(pending.pop(0))
        else:
            w.current = None
            w.close_input()

    def finish(name, status, detail, elapsed=None):
        result[name] = (status, detail)
        if elapsed is not None and status in ('OK', 'FAIL'):
            measured[name] = round(elapsed, 1)
        done = len(result)
        print(f'[{done}/{len(all_items)}] {status:7} {name} {detail}')
        sys.stdout.flush()

    def replace(w, status, detail):
        nonlocal startup_failures
        name = w.current
        w.done = True
        if name and not w.running and status == 'CRASHED':
            # It ended before the test started (at its own start, or after the previous test's result line): the test
            # goes back to the queue, unless this keeps happening.
            startup_failures += 1
            if startup_failures <= 3:
                pending.insert(0, name)
                name = None
        if name:
            blocks.setdefault(name, []).append(f'[ FAIL ] {name} ({status}: {detail})\n'.encode())
            ran_after[name] = list(w.history)
            finish(name, status, detail)
        if pending:
            start_worker(w.wid)

    for wid in range(min(args.workers, len(pending))):
        start_worker(wid)
    if not workers and serial:
        serial_phase = True
        pending = list(serial)
        start_worker(0)

    timed_out = False
    while True:
        live = [w for w in workers if not w.done]
        if not live:
            if not serial_phase and serial and not harness_skip:
                serial_phase = True
                pending = list(serial)
                start_worker(0)
                continue
            break
        try:
            w, line = events.get(timeout=5)
        except queue.Empty:
            w, line = None, None
        now = time.monotonic()
        if w is not None and not w.done:
            if line is None:  # its output ended: the process exited
                rc = w.proc.wait()
                w.raw.write(f'=== exit {rc} ===\n'.encode())
                w.raw.flush()
                if rc == SKIP_CODE and not w.started:
                    harness_skip = True
                    pending.clear()
                    w.done = True
                elif rc == RESTART_CODE and w.current and not w.running:
                    # It left the test sent to it to a fresh process (address space too low for it): the test goes back
                    # to the front of the queue, for a fresh worker.
                    restarts += 1
                    pending.insert(0, w.current)
                    w.current = None
                    w.done = True
                    start_worker(w.wid)
                elif w.current:
                    replace(w, 'CRASHED', f'exit code 0x{rc & 0xffffffff:08X}')
                else:
                    w.done = True
            else:
                w.raw.write(line)
                cur = w.current
                m = RE_RUN.match(line)
                # Only the sent test's own RUN line starts its block: Diff_E2EMenu's child processes print theirs
                # (Zz_E2EMenuCase) inside it.
                if m and not w.running and cur and m.group(1).decode('latin-1') == cur:
                    w.started = w.running = True
                    startup_failures = 0
                    blocks[cur] = [line]
                elif cur is None or not w.running:
                    if not w.started and len(header) < 50 and w.wid == 0 and gens[0] == 1:
                        header.append(line)
                else:
                    blocks[cur].append(line)
                    for rx, status in ((RE_OK, 'OK'), (RE_FAIL, 'FAIL'), (RE_SKIP, 'SKIP')):
                        m = rx.match(line)
                        if m and m.group(1).decode('latin-1') == cur:
                            elapsed = float(m.group(m.lastindex)) if status in ('OK', 'FAIL') else None
                            ran_after[cur] = list(w.history)
                            w.history.append(cur)
                            finish(cur, status, f'{elapsed:.1f} s' if elapsed is not None else '', elapsed)
                            feed(w)
                            break
                m = RE_MISS.match(line)
                if m and not w.running and m.group(1).decode('latin-1') == w.current:
                    blocks[w.current] = [line]
                    w.history.append(w.current)
                    finish(w.current, 'MISS', '')
                    feed(w)
        # Hang check: a test past its limit since it was sent.
        for w in [w for w in workers if not w.done and w.current]:
            limit = max(args.hang_minutes * 60, args.hang_factor * est.get(w.current, 0))
            why = w.judge.hung(limit)
            if why:
                write_dump(child_of(w.proc.pid), os.path.abspath(f'{args.out}.{w.current.replace("/", "of")}.dmp'))
                kill_tree(w.proc.pid)
                w.raw.write(f'=== killed: {w.current} hung ===\n'.encode())
                w.raw.flush()
                w.running = True  # recorded even if it hung before its RUN line
                replace(w, 'HUNG', f'{why}, killed')
        # A worker whose input was closed prints its summary and ends; one that does not within 5 min is killed.
        for w in [w for w in workers if not w.done and not w.current and w.closed_at and now - w.closed_at > 300]:
            kill_tree(w.proc.pid)
            w.raw.write(b'=== killed: did not end after its last test ===\n')
            w.done = True
        if args.minutes and now - t_start > args.minutes * 60:
            timed_out = True
            for w in workers:
                if not w.done:
                    kill_tree(w.proc.pid)
                    w.done = True
            break

    for w in workers:
        try:
            w.proc.wait(timeout=30)
        except subprocess.TimeoutExpired:
            kill_tree(w.proc.pid)
        w.raw.close()
        w.err.close()

    # A failed or crashed item once more, alone, in a fresh process (up to K at a time).
    order_dependent = []
    retry = [it for it in all_items if result.get(it, ('',))[0] in ('FAIL', 'CRASHED')]
    if retry and not args.no_retry and not timed_out:
        print(f'[runner] {len(retry)} failed or crashed: each once more alone in a fresh process')
        sys.stdout.flush()
        lock = threading.Lock()

        def rerun(it):
            tmp = os.path.join(tmp_root, f'r{retry.index(it)}')
            os.makedirs(tmp, exist_ok=True)
            limit = max(args.hang_minutes * 60, args.hang_factor * est.get(it, 0))
            p = subprocess.Popen([args.exe, '--stdin'], cwd=args.root, env=dict(env, TEMP=tmp, TMP=tmp),
                                 stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                 creationflags=IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW)
            try:
                out, _ = p.communicate(it.encode() + b'\n', timeout=limit)
            except subprocess.TimeoutExpired:
                kill_tree(p.pid)
                p.communicate()
                return
            lines, status, elapsed = [], None, None
            for line in out.splitlines(keepends=True):
                m = RE_RUN.match(line)
                if m and not lines and m.group(1).decode('latin-1') == it:
                    lines = [line]
                    continue
                if not lines or status:
                    continue
                lines.append(line)
                for rx, st in ((RE_OK, 'OK'), (RE_FAIL, 'FAIL'), (RE_SKIP, 'SKIP')):
                    m = rx.match(line)
                    if m and m.group(1).decode('latin-1') == it:
                        status = st
                        elapsed = float(m.group(m.lastindex)) if st != 'SKIP' else None
            with lock:
                if status in ('OK', 'SKIP'):
                    blocks[it] = lines
                    result[it] = (status, 'passed alone in a fresh process')
                    if elapsed is not None:
                        measured[it] = round(elapsed, 1)
                    order_dependent.append(it)
                print(f'[retry] {status or "no result":7} {it}')
                sys.stdout.flush()

        threads, todo = [], list(retry)
        while todo or threads:
            threads = [t for t in threads if t.is_alive()]
            while todo and len(threads) < max(args.workers, 1):
                t = threading.Thread(target=rerun, args=(todo.pop(0),), daemon=True)
                t.start()
                threads.append(t)
            time.sleep(0.5)
    shutil.rmtree(tmp_root, ignore_errors=True)

    for it in all_items:
        if it not in result:
            result[it] = ('NOT RUN', 'TIMEOUT' if timed_out else ('harness skip' if harness_skip else ''))
    if harness_skip and not any(st in ('OK', 'FAIL') for st, _ in result.values()):
        with open(args.out, 'wb') as f:
            f.writelines(header)
            f.write(b'[runner] the harness skipped (SKIP)\n')
        print('[runner] the harness skipped (SKIP)')
        return SKIP_CODE

    # A split test's result: the worst of its parts; with every part run, its NEED_* checks over all parts.
    final = {}  # test -> (status, detail, combined lines)
    for n in order:
        its = items_of[n]
        if len(its) == 1:
            final[n] = result[n] + ([],)
            continue
        sts = [result[it][0] for it in its]
        secs = sum(measured.get(it, 0.0) for it in its)
        lines = []
        bad = [f'{it.split("@")[1]} {result[it][0]}' for it in its if result[it][0] not in ('OK', 'SKIP')]
        sums, anys = {}, {}
        for it in its:
            for line in blocks.get(it, []):
                m = RE_PART_SUM.match(line)
                if m:
                    v = sums.setdefault(m.group(1).decode('latin-1'), [0, int(m.group(3))])
                    v[0] += int(m.group(2))
                m = RE_PART_ANY.match(line)
                if m:
                    key = m.group(2).decode('latin-1')
                    anys[key] = anys.get(key, False) or m.group(1) == b'1'
        if not bad and not all(st == 'SKIP' for st in sts):
            for key, (v, lo) in sums.items():
                if v < lo:
                    bad.append(f'{key} {v} < {lo}')
            for key, ok in anys.items():
                if not ok:
                    bad.append(key)
        for b in bad:
            lines.append(f'  FAIL (parts): {b}\n'.encode())
        if bad:
            kind = next((k for k in ('HUNG', 'CRASHED', 'NOT RUN', 'MISS') if k in sts), 'FAIL')
            lines.append(f'[ FAIL ] {n} ({len(bad)}) {secs:.1f} s\n'.encode())
            final[n] = (kind, f'{len(its)} parts: ' + '; '.join(bad), lines)
        elif all(st == 'SKIP' for st in sts):
            lines.append(f'[ SKIP ] {n}: every part skipped\n'.encode())
            final[n] = ('SKIP', '', lines)
        else:
            lines.append(f'[  OK  ] {n} {secs:.1f} s ({len(its)} parts)\n'.encode())
            final[n] = ('OK', '', lines)
        if not any(st in ('HUNG', 'CRASHED', 'NOT RUN', 'MISS') for st in sts):
            measured[n] = round(secs, 1)
        for it in its:
            measured.pop(it, None)

    count = {k: [n for n in order if final[n][0] == k] for k in ('OK', 'FAIL', 'SKIP', 'HUNG', 'CRASHED', 'MISS',
                                                                   'NOT RUN')}
    failed = count['FAIL'] + count['HUNG'] + count['CRASHED'] + count['MISS'] + count['NOT RUN']
    wall = time.monotonic() - t_start
    with open(args.out, 'wb') as f:
        f.writelines(header)
        for n in order:
            for it in items_of[n]:
                f.writelines(blocks.get(it, []))
                if result[it][0] == 'NOT RUN':
                    f.write(f'[ FAIL ] {it} (NOT RUN: {result[it][1]})\n'.encode())
            f.writelines(final[n][2])
        f.write(b'\n')
        if order_dependent:
            names = sorted(order_dependent, key=lambda it: all_items.index(it))
            f.write(f'order-dependent (failed after other tests, passed alone): {" ".join(names)}\n'.encode())
        for k in ('HUNG', 'CRASHED', 'MISS', 'NOT RUN'):
            if count[k]:
                f.write(f'{k.lower()}: {" ".join(count[k])}\n'.encode())
        f.write(f'[runner] {args.workers} workers, {len(all_items)} queue items, wall {wall / 60:.1f} min'
                f'{" TIMEOUT" if timed_out else ""}\n'.encode())
        f.write(f'{len(count["OK"])} passed, {len(failed)} failed, {len(count["SKIP"])} skipped, '
                f'{len(order_dependent)} order-dependent\n'.encode())
    # The chains: each order-dependent test after the items its worker process ran before it, as a ready input for
    # `h3_difftest --stdin` (or tools/scripts/order_bisect.py, which narrows the chain down to the tests that matter).
    chains = f'{args.out}.order.txt'
    try:
        os.remove(chains)
    except OSError:
        pass
    if order_dependent:
        with open(chains, 'w', encoding='utf-8') as f:
            for it in sorted(order_dependent, key=lambda it: all_items.index(it)):
                f.write(f'{it}: {" ".join(ran_after.get(it, []))}\n')
    save_times(args.times, mode, measured)
    print(f'[runner] wall {wall / 60:.1f} min; {len(count["OK"])} passed, {len(failed)} failed '
          f'(hung {len(count["HUNG"])}, crashed {len(count["CRASHED"])}, not run {len(count["NOT RUN"])}), '
          f'{len(count["SKIP"])} skipped; order-dependent {len(order_dependent)}'
          + (f' (chains: {chains})' if order_dependent else '')
          + (f'; {restarts} worker restarts (address space)' if restarts else ''))
    if failed:
        return 1
    return 4 if order_dependent and args.strict_order else 0


if __name__ == '__main__':
    sys.exit(main())
