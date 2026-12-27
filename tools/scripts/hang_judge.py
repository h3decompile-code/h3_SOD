"""When a test program is hung: judged by the processor time of its whole tree, not by the clock alone.

The tests run at Idle priority. While other sessions build at a higher one, a program that computes all the time may get
a tenth of a processor or less: Diff_E2EAiBattles (5 min alone) was killed as hung at 30 and 60 min although it went on
step by step, and in the same hour Diff_RmgGenerate took 1484 s instead of 130 s. So a test past its limit is hung when
- its tree used the limit in processor time (it spins), or
- its tree used next to none lately (it waits: a dialog, a deadlock), or
- WALL_FACTOR times the limit passed on the clock.
"""
import ctypes
import ctypes.wintypes as wt
import time

IDLE_WINDOW = 600.0  # seconds looked back at
IDLE_CPU = 1.0       # less processor time than this in the window: the tree waits
WALL_FACTOR = 8      # as the case launcher of diff_e2e_menu.cpp


class TreeCpu:
    """The processor time of a process and of everything it starts (a job object of its own, inside the runner's)."""

    class _Accounting(ctypes.Structure):
        _fields_ = [('user', ctypes.c_int64), ('kernel', ctypes.c_int64), ('periodUser', ctypes.c_int64),
                    ('periodKernel', ctypes.c_int64), ('faults', wt.DWORD), ('total', wt.DWORD), ('active', wt.DWORD),
                    ('terminated', wt.DWORD)]

    def __init__(self, process_handle):
        self.k32 = ctypes.WinDLL('kernel32', use_last_error=True)
        self.k32.CreateJobObjectW.restype = wt.HANDLE
        self.job = self.k32.CreateJobObjectW(None, None)
        if not self.k32.AssignProcessToJobObject(wt.HANDLE(self.job), wt.HANDLE(int(process_handle))):
            self.close()

    def seconds(self):
        """None without a job object: the clock decides alone."""
        a = self._Accounting()
        if not self.job or not self.k32.QueryInformationJobObject(wt.HANDLE(self.job), 1, ctypes.byref(a),
                                                                  ctypes.sizeof(a), None):
            return None
        return (a.user + a.kernel) / 1e7

    def close(self):
        if self.job:
            self.k32.CloseHandle(wt.HANDLE(self.job))
        self.job = None


class Judge:
    """One per program; start() at every test, hung(limit) from time to time (at least once a minute)."""

    def __init__(self, cpu, clock=time.monotonic):
        self.cpu, self.clock = cpu, clock
        self.start()

    def start(self):
        self.t0, self.c0 = self.clock(), self.cpu()
        self.seen = [(self.t0, self.c0)]

    def hung(self, limit):
        """None, or why the test is taken as hung."""
        now, used = self.clock(), self.cpu()
        wall = now - self.t0
        if used is None or self.c0 is None:
            return f'no result for {limit / 60:g} min' if wall > limit else None
        if now - self.seen[-1][0] >= 5:
            self.seen.append((now, used))
        while len(self.seen) > 1 and self.seen[1][0] <= now - IDLE_WINDOW:
            self.seen.pop(0)
        if wall <= limit:
            return None
        spent = used - self.c0
        text = f'no result for {wall / 60:.0f} min, {spent:.0f} s of processor time'
        if spent >= limit:
            return text
        if now - self.seen[0][0] >= min(IDLE_WINDOW, limit) and used - self.seen[0][1] < IDLE_CPU:
            return text + ', waiting'
        return text if wall > WALL_FACTOR * limit else None


def _self_test():
    t, c = [0.0], [0.0]

    def run(rate, limit=1800.0):
        t[0] = c[0] = 0.0
        j = Judge(lambda: c[0], lambda: t[0])
        while True:
            t[0] += 30
            c[0] += 30 * rate
            why = j.hung(limit)
            if why:
                return t[0]
    assert 1800 <= run(1.0) <= 1860   # spins on a free machine: at the limit
    assert 1800 <= run(0.0) <= 1860   # waits: at the limit
    assert 17900 <= run(0.1) or run(0.1) > 8 * 1800  # a tenth of a processor: goes on
    assert 3570 <= run(0.5) <= 3660   # half a processor: at the limit of processor time
    j = Judge(lambda: None, lambda: t[0])
    t[0] += 1801
    assert j.hung(1800)
    print('hang_judge: ok')


if __name__ == '__main__':
    _self_test()
