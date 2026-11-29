"""Runs h3_game hidden over saved games and maps and collects the computer turns' refusals.

usage: python -I tools/scripts/h3game_sweep.py <list.txt> <out.csv> [--days N] [--limit-ms N] [--jobs N]
                                                [--exe h3_game.exe] [--runs DIR]
list lines: "save|<path of a .GM1>" (loaded from the lobby's first entry) or "map|<file name in <game>\\Maps>" (a new
game with the lobby's defaults). After the start the script ends the human's turn (E, Enter) 2 x days times; the
computers play in between. Each run gets its own user folder <runs>/rNNNN (the save is copied there), a log and, when
the exe was built with the refusal trace (see re/notes/ai_refusal_sweep.md), trace.txt. One CSV row per run: the
refused turns ("pN: step"), crashes, the end line and other refusals of the log.

The game folder is H3_ORIGINAL_DIR (default <repo>/Original), the tables' exe H3_GOG_EXE (default
<repo>/Reference/GOG_Complete/Heroes3_GOG_Complete.exe). Runs are at Idle priority and killed after the time limit.
"""
import csv
import os
import re
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GAME = os.environ.get("H3_ORIGINAL_DIR", os.path.join(REPO, "Original"))
GOG = os.environ.get("H3_GOG_EXE", os.path.join(REPO, "Reference", "GOG_Complete", "Heroes3_GOG_Complete.exe"))
IDLE = 0x40  # IDLE_PRIORITY_CLASS

LOAD = ["wait 1500", "click 620 130", "wait 800", "click 650 70", "wait 1500", "click 200 134", "wait 300",
        "click 495 553", "wait 6000"]
NEW = ["wait 1500", "click 620 70", "wait 800", "click 650 70", "wait 2500", "click 495 553", "wait 6000"]


def script_for(kind, days):
    lines = list(LOAD if kind == "save" else NEW)
    for _ in range(2 * days):  # E ends the turn, Enter answers "heroes can still move" or closes a message
        lines += ["key 0x12", "wait 1000", "key 0x1c", "wait 2000"]
    lines.append("quit")
    return "\n".join(lines) + "\n"


def run_one(exe, runs, idx, kind, src, limit_ms, days):
    work = os.path.join(runs, "r%04d" % idx)
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(os.path.join(work, "games"))
    args = [exe, "--game", GAME, "--user", work]
    if kind == "save":
        shutil.copy(src, os.path.join(work, "games", os.path.basename(src)))
    else:
        args += ["--map", src]
    sp = os.path.join(work, "script.txt")
    with open(sp, "w") as f:
        f.write(script_for(kind, days))
    log = os.path.join(work, "game.log")
    args += ["--script", sp, "--hidden", "--log", log, "--time-limit", str(limit_ms)]
    env = dict(os.environ, H3_ORIGINAL_DIR=GAME, H3_GOG_EXE=GOG, H3_REFUSE_TRACE=os.path.join(work, "trace.txt"))
    t0 = time.time()
    status = "ok"
    try:
        p = subprocess.Popen(args, env=env, creationflags=IDLE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            p.wait(timeout=limit_ms / 1000 + 60)
            if p.returncode != 0:
                status = "exit %d" % p.returncode
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
            status = "timeout"
    except OSError as e:
        status = "oserror " + str(e)
    text = ""
    if os.path.exists(log):
        with open(log, encoding="utf-8", errors="replace") as f:
            text = f.read()
    refusals = re.findall(r"a computer's turn not reproduced \(player (\d+)\): (.*)", text)
    other = re.findall(r"(?:not reproduced|failed|refused)[^\n]*", text)
    return {
        "idx": idx, "kind": kind, "src": src, "status": status, "secs": int(time.time() - t0),
        "days": len(set(re.findall(r"day (\d+/\d+/\d+):", text))),
        "refusals": " ;; ".join("p%s: %s" % r for r in refusals),
        "crash": " ;; ".join(re.findall(r"crash: .*", text)[:2]),
        "ended": " ;; ".join(re.findall(r"the game ended: .*", text)[:1]),
        "other": " ;; ".join(sorted(set(o for o in other if "computer's turn" not in o))[:4]),
    }


def main():
    lst, out = sys.argv[1], sys.argv[2]
    opts = {"--days": "5", "--limit-ms": "150000", "--jobs": "2",
            "--exe": os.path.join(REPO, "build", "Release", "src", "h3_game.exe"),
            "--runs": os.path.join(os.path.dirname(os.path.abspath(out)), "runs")}
    a = sys.argv[3:]
    for i in range(0, len(a) - 1, 2):
        opts[a[i]] = a[i + 1]
    items = []
    with open(lst, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if "|" in line:
                items.append(tuple(line.split("|", 1)))
    fields = ["idx", "kind", "src", "status", "secs", "days", "refusals", "crash", "ended", "other"]
    with open(out, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=fields)
        w.writeheader()
        with ThreadPoolExecutor(int(opts["--jobs"])) as ex:
            futs = [ex.submit(run_one, opts["--exe"], opts["--runs"], i, k, s, int(opts["--limit-ms"]),
                              int(opts["--days"])) for i, (k, s) in enumerate(items)]
            for fu in futs:
                r = fu.result()
                w.writerow(r)
                f.flush()
                print("%d %s %s days=%s %s" % (r["idx"], r["status"], os.path.basename(r["src"]), r["days"],
                                               r["refusals"][:200]), flush=True)


if __name__ == "__main__":
    main()
