"""Minimize a divergence of the end-to-end monkey player (parity P2, re/notes/parity-p2.md).

The monkey case (tests/difftest/diff_e2e_menu.cpp, Case::monkeySeed) writes its step list when the two games diverge
(`case<N>_seed<S>.steps`). This script replays shorter lists (H3_E2E_REPLAY) in the case's child program and keeps
the shortest one that still shows the same divergence: first the prefix up to the divergence, then ddmin (delta
debugging) over the remaining steps. The result is a step list to save as a regression case
(tests/difftest/e2e_repros/, replayed by Diff_E2EMenu's repro cases).

Usage (from the repository root; the environment as for the diff tests):
  python -I tools/scripts/e2e_minimize.py --case 34 --steps build/e2e_monkey/case34_seed1.steps --out repro.steps
  [--signature REGEX] [--timeout 900] [--exe build/Release/tests/h3_difftest.exe]

Each replay runs at Idle priority under a time limit; on a time-out only the started process tree is killed
(taskkill /T /F /PID).
"""
import argparse
import os
import re
import struct
import subprocess
import sys
import tempfile

IDLE_PRIORITY_CLASS = 0x40
DIFF = re.compile(r"^\s+DIFF: (.*)$")


def child_exe(exe, tmp):
    """A copy of the test program without IMAGE_DLLCHARACTERISTICS_NX_COMPAT (as Diff_E2EMenu makes it)."""
    data = bytearray(open(exe, "rb").read())
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    at = pe + 24 + 70
    data[at + 1] &= 0xFE
    out = os.path.join(tmp, "h3_e2e_min_child.exe")
    open(out, "wb").write(bytes(data))
    return out


def parse_steps(path):
    head, steps = [], []
    for line in open(path, encoding="utf-8", errors="replace"):
        line = line.rstrip("\r\n")
        if not line:
            continue
        (head if line.startswith("#") else steps).append(line)
    return head, steps


def run(exe, case, steps, timeout, tmp, env):
    """Replays `steps`; returns (the first DIFF text or None, the step number it came at or None)."""
    path = os.path.join(tmp, "candidate.steps")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(steps) + "\n")
    e = dict(env)
    e["H3_E2E_MENU_CASE"] = str(case)
    e["H3_E2E_REPLAY"] = path
    e["H3_E2E_MONKEY_OUT"] = tmp  # a diverging replay writes its list again: not into the repository
    e.pop("H3_DIFFTEST_CHILD", None)
    p = subprocess.Popen([exe, "--gog", "Zz_E2EMenuCase"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                         env=e, creationflags=IDLE_PRIORITY_CLASS, text=True, errors="replace")
    try:
        out, _ = p.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        subprocess.run(["taskkill", "/T", "/F", "/PID", str(p.pid)], capture_output=True)
        p.communicate()
        return None, None
    step_no = None
    for line in out.splitlines():
        m = re.match(r"^\s+\[e2e\] step (\d+) ", line)
        if m:
            step_no = int(m.group(1))
        d = DIFF.match(line)
        if d:
            return d.group(1), step_no
    return None, None


def default_signature(diff):
    """The divergence's kind: its first part's name and, for host effects or a refusal, the record's first words; a
    state difference (anywhere in the line) by its first field."""
    m = re.search(r"state: (?:game[+.][^ ]* )?([A-Za-z_][\w\[\].]*)", diff)
    if m:
        return "state: .*" + re.escape(m.group(1))
    first = diff.split("; ")[0]
    kind = first.split(":")[0]
    m = re.search(r"first difference at \d+: image (\S+ \S+ \S+)", diff)
    if kind.startswith("host effects") and m and not m.group(1).startswith("- "):
        return re.escape(kind) + ".*" + re.escape(m.group(1))
    m = re.search(r" / ours (\S+ \S+ \S+)", diff)
    if kind.startswith("host effects") and m:
        return re.escape(kind) + ".*ours " + re.escape(m.group(1))
    return re.escape(kind)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--case", type=int, required=True)
    ap.add_argument("--steps", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--signature")
    ap.add_argument("--timeout", type=int, default=900)
    ap.add_argument("--exe", default=os.path.join("build", "Release", "tests", "h3_difftest.exe"))
    a = ap.parse_args()
    env = dict(os.environ)
    env.setdefault("H3_AV_MUTE", "1")
    tmp = tempfile.mkdtemp(prefix="h3_e2e_min_")
    exe = child_exe(a.exe, tmp)
    head, steps = parse_steps(a.steps)
    print(f"{len(steps)} steps", flush=True)
    diff, at = run(exe, a.case, steps, a.timeout, tmp, env)
    if not diff:
        print("the full list does not diverge: nothing to minimize")
        return 1
    sig = re.compile(a.signature or default_signature(diff))
    print(f"divergence: {diff}\nsignature: {sig.pattern}", flush=True)

    def fails(candidate):
        d, _ = run(exe, a.case, candidate, a.timeout, tmp, env)
        ok = bool(d and sig.search(d))
        print(f"  {len(candidate)} steps: {'reproduced' if ok else 'not reproduced'}", flush=True)
        return ok

    # The prefix up to the step that diverged (the case's own steps before the monkey's are counted in `at`; cut
    # from the end until it stops reproducing).
    while len(steps) > 1 and fails(steps[:-1]):
        steps = steps[:-1]
    # ddmin over the rest.
    n = 2
    while len(steps) >= 2:
        chunk = max(1, len(steps) // n)
        reduced = False
        for i in range(0, len(steps), chunk):
            complement = steps[:i] + steps[i + chunk:]
            if complement and fails(complement):
                steps, n, reduced = complement, max(n - 1, 2), True
                break
        if not reduced:
            if n >= len(steps):
                break
            n = min(len(steps), n * 2)
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(head + [f"# minimized: {diff[:200]}"] + steps) + "\n")
    print(f"minimized to {len(steps)} steps: {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
