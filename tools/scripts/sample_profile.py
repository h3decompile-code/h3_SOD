"""A sampling profiler for one h3_difftest run (where a slow test spends its time).

    python -I tools/scripts/sample_profile.py "Diff_Name" [--ms 5] [--top 40] [--out log] [--exe path]

Starts `h3_difftest <filter>` (BelowNormal priority, the environment as given; the game paths as run_suite.ps1 sets
them must be in it), finds the harness's reserved child, and every --ms milliseconds suspends its busiest thread,
reads EIP and the top of its stack, and resumes it. At the end it prints:
- self time by function (where EIP was): our functions from the linker map (build/Release/tests/h3_difftest.map),
  the image's (GOG exe at 0x400000) named through H3API's ENG names and src/h3/res/gog_map.inc;
- inclusive time of our functions: those with a return address on the stack (a scan of the stack's top words, so a
  stale word can count a function that is no longer running: read it as an upper bound).
Diagnostics only: it changes nothing in the run but its speed.
"""
import argparse
import bisect
import collections
import csv
import ctypes
import ctypes.wintypes as wt
import os
import re
import subprocess
import sys
import time

k32 = ctypes.WinDLL('kernel32', use_last_error=True)
TH32CS_SNAPPROCESS, TH32CS_SNAPTHREAD = 2, 4
THREAD_ALL = 0x0002 | 0x0008 | 0x0040 | 0x0010  # suspend/resume, get context, query information
PROCESS_VM_READ, PROCESS_QUERY = 0x0010, 0x0400


class PROCESSENTRY32W(ctypes.Structure):
    _fields_ = [('dwSize', wt.DWORD), ('cntUsage', wt.DWORD), ('th32ProcessID', wt.DWORD),
                ('th32DefaultHeapID', ctypes.c_void_p), ('th32ModuleID', wt.DWORD), ('cntThreads', wt.DWORD),
                ('th32ParentProcessID', wt.DWORD), ('pcPriClassBase', ctypes.c_long), ('dwFlags', wt.DWORD),
                ('szExeFile', ctypes.c_wchar * 260)]


class THREADENTRY32(ctypes.Structure):
    _fields_ = [('dwSize', wt.DWORD), ('cntUsage', wt.DWORD), ('th32ThreadID', wt.DWORD),
                ('th32OwnerProcessID', wt.DWORD), ('tpBasePri', ctypes.c_long), ('tpDeltaPri', ctypes.c_long),
                ('dwFlags', wt.DWORD)]


k32.CreateToolhelp32Snapshot.restype = wt.HANDLE
k32.OpenThread.restype = wt.HANDLE
k32.OpenProcess.restype = wt.HANDLE


def children(pid):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
    e = PROCESSENTRY32W()
    e.dwSize = ctypes.sizeof(e)
    out = []
    ok = k32.Process32FirstW(snap, ctypes.byref(e))
    while ok:
        if e.th32ParentProcessID == pid and e.szExeFile.lower() == 'h3_difftest.exe':  # not its conhost
            out.append(e.th32ProcessID)
        ok = k32.Process32NextW(snap, ctypes.byref(e))
    k32.CloseHandle(snap)
    return out


def threads(pid):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0)
    e = THREADENTRY32()
    e.dwSize = ctypes.sizeof(e)
    out = []
    ok = k32.Thread32First(snap, ctypes.byref(e))
    while ok:
        if e.th32OwnerProcessID == pid:
            out.append(e.th32ThreadID)
        ok = k32.Thread32Next(snap, ctypes.byref(e))
    k32.CloseHandle(snap)
    return out


def cpu_time(h):
    c, x, kt, ut = (wt.FILETIME() for _ in range(4))
    if not k32.GetThreadTimes(h, ctypes.byref(c), ctypes.byref(x), ctypes.byref(kt), ctypes.byref(ut)):
        return 0
    return (ut.dwHighDateTime << 32 | ut.dwLowDateTime) + (kt.dwHighDateTime << 32 | kt.dwLowDateTime)


# WOW64_CONTEXT: flags 0, debug registers 4..28, FloatSave 28..140, segments 140..156, Edi..Eax 156..180,
# Ebp 180, Eip 184, SegCs 188, EFlags 192, Esp 196, SegSs 200, ExtendedRegisters 204..716.
CTX = ctypes.c_ubyte * 716
# Leaf helpers whose time belongs to their caller (the allocator, the CRT's memory functions, redzone's wrappers).
LEAF = re.compile(r'^(_memcpy|_memset|_memmove|_memcmp|_malloc|_free|__malloc_base|__free_base|_calloc|_realloc|'
                  r'\?\?2@|\?\?3@|\?\?_U@|\?\?_V@|\?Alloc@\?A0x[0-9a-f]+@redzone|\?Free@\?A0x[0-9a-f]+@redzone|_strlen)')


def load_map(path):
    starts, names = [], []
    rx = re.compile(r'^\s*0001:[0-9a-f]+\s+(\S+)\s+([0-9a-f]{8})\s+f\b')
    with open(path, encoding='latin-1') as f:
        for line in f:
            m = rx.match(line)
            if m:
                starts.append(int(m.group(2), 16))
                names.append(m.group(1))
    order = sorted(range(len(starts)), key=lambda i: starts[i])
    return [starts[i] for i in order], [names[i] for i in order]


def load_image_names(root):
    """GOG address -> name: H3API's ENG function names moved by gog_map.inc's code ranges."""
    ranges = []
    with open(os.path.join(root, 'src', 'h3', 'res', 'gog_map.inc'), encoding='utf-8') as f:
        txt = f.read()
    code = txt[txt.index('kGogCode'):]
    code = code[:code.index('};')]
    for a, b, d in re.findall(r'\{0x([0-9a-f]+), 0x([0-9a-f]+), (-?\d+)\}', code):
        ranges.append((int(a, 16), int(b, 16), int(d)))
    eng = {}
    for p in ('re/h3api/h3api_symbols.csv',):
        try:
            with open(os.path.join(root, p), encoding='utf-8') as f:
                for r in csv.DictReader(f):
                    if r.get('kind') == 'func':
                        eng[int(r['address'], 16)] = r['name']
        except OSError:
            pass
    try:
        with open(os.path.join(root, 're', 'match', 'gog_eng_map.csv'), encoding='utf-8') as f:
            for r in csv.DictReader(f):
                a = int(r['eng'], 16)
                if a not in eng and r.get('eng_name'):
                    eng[a] = r['eng_name']
    except (OSError, KeyError, ValueError):
        pass
    starts, names = [], []
    for a, n in eng.items():
        for lo, hi, d in ranges:
            if lo <= a < hi:
                starts.append(a + d)
                names.append(n)
                break
    order = sorted(range(len(starts)), key=lambda i: starts[i])
    return [starts[i] for i in order], [names[i] for i in order]


def lookup(table, addr):
    starts, names = table
    i = bisect.bisect_right(starts, addr) - 1
    return names[i] if i >= 0 else None


def demangle(names):
    exe = None
    base = r'C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Tools\MSVC'
    if os.path.isdir(base):
        for v in sorted(os.listdir(base), reverse=True):
            p = os.path.join(base, v, 'bin', 'Hostx64', 'x86', 'undname.exe')
            if os.path.exists(p):
                exe = p
                break
    if not exe:
        return {n: n for n in names}
    out = {}
    names = list(names)
    for i in range(0, len(names), 50):
        chunk = names[i:i + 50]
        r = subprocess.run([exe, '0x2000'] + chunk, capture_output=True, text=True, errors='replace')
        got = re.findall(r'is :- "(.*)"', r.stdout)
        for n, g in zip(chunk, got if len(got) == len(chunk) else chunk):
            out[n] = g
    return out


def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    ap = argparse.ArgumentParser()
    ap.add_argument('filter')
    ap.add_argument('--ms', type=float, default=5)
    ap.add_argument('--top', type=int, default=40)
    ap.add_argument('--out', default=os.path.join(os.environ.get('TEMP', '.'), 'h3_profile_run.txt'))
    ap.add_argument('--exe', default=os.path.join(root, 'build', 'Release', 'tests', 'h3_difftest.exe'))
    args = ap.parse_args()
    ours = load_map(os.path.splitext(args.exe)[0] + '.map')
    image = load_image_names(root)
    our_lo, our_hi = 0x20000000, 0x21000000
    ctypes.WinDLL('winmm').timeBeginPeriod(1)
    log = open(args.out, 'wb')
    p = subprocess.Popen([args.exe, args.filter], cwd=root, stdout=log, stderr=subprocess.STDOUT,
                         creationflags=0x00004000 | 0x08000000)  # BELOW_NORMAL, no window
    child = None
    while child is None and p.poll() is None:
        c = children(p.pid)
        child = c[0] if c else None
        time.sleep(0.05)
    if child is None:
        print('no child process')
        return 1
    hproc = k32.OpenProcess(PROCESS_VM_READ | PROCESS_QUERY, False, child)
    selfc, incl, samples = collections.Counter(), collections.Counter(), 0
    callers = collections.Counter()  # leaf (system, memcpy, ...) <- the nearest return address into named code
    handles, busiest, last_pick = {}, None, 0.0
    ctx = CTX()
    stack = (ctypes.c_uint32 * 1024)()
    nread = ctypes.c_size_t()
    t0 = time.monotonic()
    while p.poll() is None:
        now = time.monotonic()
        if busiest is None or now - last_pick > 2:
            for tid in threads(child):
                if tid not in handles:
                    h = k32.OpenThread(THREAD_ALL, False, tid)
                    if h:
                        handles[tid] = (h, cpu_time(h))
            best, gain = None, -1
            for tid, (h, prev) in list(handles.items()):
                cur = cpu_time(h)
                if cur - prev > gain:
                    best, gain = tid, cur - prev
                handles[tid] = (h, cur)
            busiest, last_pick = best, now
        if busiest is None:
            time.sleep(args.ms / 1000)
            continue
        h = handles[busiest][0]
        if k32.Wow64SuspendThread(h) == 0xFFFFFFFF:
            busiest = None
            continue
        ctypes.memset(ctx, 0, 716)
        ctypes.c_uint32.from_buffer(ctx, 0).value = 0x10001 | 0x10002
        ok = k32.Wow64GetThreadContext(h, ctypes.byref(ctx))
        eip = ctypes.c_uint32.from_buffer(ctx, 184).value
        esp = ctypes.c_uint32.from_buffer(ctx, 196).value
        got = 0
        if ok:
            if k32.ReadProcessMemory(hproc, ctypes.c_void_p(esp), stack, ctypes.sizeof(stack), ctypes.byref(nread)):
                got = nread.value // 4
            else:  # near the stack's top: read less
                if k32.ReadProcessMemory(hproc, ctypes.c_void_p(esp), stack, 1024, ctypes.byref(nread)):
                    got = nread.value // 4
        k32.ResumeThread(h)
        if ok:
            samples += 1
            if our_lo <= eip < our_hi:
                selfc['ours ' + (lookup(ours, eip) or hex(eip))] += 1
            elif 0x401000 <= eip < 0x700000:
                selfc['image ' + (lookup(image, eip) or hex(eip & ~0xff))] += 1
            else:
                selfc['system'] += 1
            leaf = None
            if not (our_lo <= eip < our_hi or 0x401000 <= eip < 0x700000):
                leaf = 'system'
            elif our_lo <= eip < our_hi and LEAF.search(lookup(ours, eip) or ''):
                leaf = lookup(ours, eip)
            if leaf:
                for i in range(got):
                    v = stack[i]
                    n = lookup(ours, v) if our_lo <= v < our_hi else lookup(image, v) if 0x401000 <= v < 0x700000 else None
                    if n and not LEAF.search(n):
                        callers[f'{leaf} <- {n}'] += 1
                        break
            seen = set()
            for v in [eip] + [stack[i] for i in range(got)]:
                if our_lo <= v < our_hi:
                    n = lookup(ours, v)
                    if n and n not in seen:
                        seen.add(n)
                        incl[n] += 1
                elif 0x401000 <= v < 0x700000:
                    n = lookup(image, v)
                    if n and 'image ' + n not in seen:
                        seen.add('image ' + n)
                        incl['image ' + n] += 1
        time.sleep(args.ms / 1000)
    wall = time.monotonic() - t0
    log.close()
    names = {n.split(' ', 1)[1] for n in selfc if n.startswith('ours ')} | {n for n in incl if not n.startswith('image ')}
    names |= {n.partition(' <- ')[2] for n in callers}
    dm = demangle(sorted(names))
    print(f'{samples} samples in {wall:.1f} s (exit {p.returncode}); run output in {args.out}')
    print('--- self ---')
    for n, c in selfc.most_common(args.top):
        k, _, rest = n.partition(' ')
        print(f'{100 * c / samples:5.1f}%  {k:5} {dm.get(rest, rest)[:150]}')
    print('--- leaf callers (system code, memcpy/memset/malloc/free <- the nearest named caller on the stack) ---')
    for n, c in callers.most_common(args.top):
        leaf, _, caller = n.partition(' <- ')
        print(f'{100 * c / samples:5.1f}%  {dm.get(leaf, leaf)[:40]} <- {dm.get(caller, caller)[:140]}')
    print('--- inclusive (stack scan, an upper bound) ---')
    for n, c in incl.most_common(args.top * 2):
        print(f'{100 * c / samples:5.1f}%  {dm.get(n, n)[:150]}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
