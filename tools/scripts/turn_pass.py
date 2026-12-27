#!/usr/bin/env python3
"""Passes the turn on saved games on the original with its real mods and on ours, and compares the two
(re/notes/paragon-replay.md).

  python -I tools/scripts/turn_pass.py <save>... [--turns N] [--seed N] [--quick 0|1] [--ms N] [--shots]
         [--seeds A,B,C] [--tempers N] [--next auto|none|<save>] [--out folder] [--game folder] [--exe path] [--minutes N] [--script file] [--summary]

A save is copied into the stand's folder (made by replay_stand.py) and into ours; the given file is only read.
For information, never a failure: the first night is set beside the player's own next save, a computer after another. That
save was played from another seed and after other actions of the evening. "auto" takes the first save of the next day by the names <month><week><day>.GM1 of
the test saves. --seeds passes the turn once from each seed and says how much the original's night depends on the seed.
Both processes are hidden and run at Idle priority. Exit code: 0 all the same, 1 a difference, 2 a run failed.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from repeat_game import fresh_settings, fresh_sodsp, shipped_sodsp  # noqa: E402

LOAD = ["click 660 190", "click 640 70", "click 200 130", "click 510 553"]  # Load, Single, the first row, Load
IDLE = 0x40


def next_save(path):
    """The first save of the next day: 717_3.GM1 -> 721.GM1 beside it or in a folder beside its folder."""
    m = re.match(r"(\d+)(\d)(\d)(?:_\d+)?\.GM1$", os.path.basename(path), re.I)
    if not m:
        return None
    month, week, day = (int(x) for x in m.groups())
    day += 1
    if day > 7:
        week, day = week + 1, 1
    if week > 4:
        month, week = month + 1, 1
    name = "%d%d%d.GM1" % (month, week, day)
    here = os.path.dirname(os.path.abspath(path))
    around = [here, os.path.dirname(here)]
    around += [e.path for folder in list(around) for e in os.scandir(folder) if e.is_dir()]
    return next((os.path.join(f, name) for f in around if os.path.isfile(os.path.join(f, name))), None)


def main():
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    p = argparse.ArgumentParser()
    p.add_argument("saves", nargs="+")
    p.add_argument("--turns", type=int, default=1)
    p.add_argument("--seed", type=int, default=12345)
    p.add_argument("--tempers", type=int, help="the seed of the heroes' aggressiveness, one for both sides (default: --seed); -1: each side's own")
    p.add_argument("--seeds", help="several, by commas: one pass of the turns from each")
    p.add_argument("--next", default="auto", help="the player's next save: auto, none or a file")
    p.add_argument("--quick", type=int, default=1)
    p.add_argument("--sodsp", default="", help="options of SoD_SP other than the shipped ones, on both sides: disablePlague=0,disableWeeklyGrowth=0")
    p.add_argument("--ms", type=int, default=1)
    p.add_argument("--shots", action="store_true")
    p.add_argument("--out", default=os.path.join(root, "build", "turn_pass"))
    p.add_argument("--game", default=os.path.join(root, "build", "replay_game"))
    p.add_argument("--exe", default=os.path.join(root, "build", "Release", "tests", "replay", "h3_turnpass.exe"))
    p.add_argument("--minutes", type=float, default=20)
    p.add_argument("--script", help="steps after the load, before the end-turn policy")
    p.add_argument("--summary", action="store_true", help="the first difference of each save only")
    a = p.parse_args()
    env = dict(os.environ, H3_REPLAY_MINUTES=str(a.minutes), H3_AV_MUTE="1", H3_STAND_SODSP=a.sodsp)
    sys.stdout.reconfigure(errors="replace")
    worst = 0
    os.makedirs(a.out, exist_ok=True)
    own = os.path.join(a.out, "h3_turnpass_%d.exe" % os.getpid())  # a build may replace the exe meanwhile
    shutil.copy(a.exe, own)
    a.exe = own
    seeds = [int(x) for x in a.seeds.split(",")] if a.seeds else [a.seed]
    night = lambda *args: subprocess.run([a.exe, "night", *args], env=env, stdout=subprocess.PIPE).stdout.decode("cp1251", "replace").splitlines()
    originals = []
    for save, seed in [(save, seed) for save in a.saves for seed in seeds]:
        # the folder's name too: two folders hold saves of one name
        name = os.path.basename(os.path.dirname(os.path.abspath(save))) + "_" + os.path.splitext(os.path.basename(save))[0]
        if len(seeds) > 1:
            name += "_seed%d" % seed
        out = os.path.join(a.out, name)
        shutil.rmtree(out, ignore_errors=True)
        sides = {s: os.path.join(out, s) for s in ("original", "ours")}
        fresh_settings(a.game, a.quick)
        options = shipped_sodsp(a.game)
        for one in filter(None, a.sodsp.split(",")):
            key, value = one.split("=")
            if "sodsp." + key.lower() not in [k.lower() for k in options]:
                sys.exit("no option of SoD_SP: " + key)
            options = {k: v for k, v in options.items() if k.lower() != "sodsp." + key.lower()}
            options["sodsp." + key] = value
        fresh_sodsp(a.game, options)
        games = os.path.join(a.game, "games")
        shutil.rmtree(games, ignore_errors=True)
        os.makedirs(games)
        for side in sides.values():
            os.makedirs(side)
        shutil.copy(save, games)
        steps = list(LOAD)
        if a.script:
            with open(a.script, encoding="ascii") as f:
                steps += f.read().splitlines()
        script = os.path.join(out, "script.txt")
        with open(script, "w", encoding="ascii") as f:
            f.write("\n".join(steps) + "\n")
        options = ["--game", a.game, "--turns", str(a.turns), "--seed", str(seed), "--tempers", str(seed if a.tempers is None else a.tempers), "--quick", str(a.quick),
                   "--ms", str(a.ms)] + (["--shots"] if a.shots else [])
        start = time.time()
        running = []
        for side, folder in sides.items():
            log = open(os.path.join(folder, "stderr.txt"), "wb")
            running.append((side, subprocess.Popen([a.exe, "run", side, script, folder] + options, env=env, stdout=subprocess.PIPE,
                                                   stderr=log, creationflags=IDLE)))
        lines = []
        failed = False
        for side, process in running:
            text = process.communicate()[0].decode("utf-8", "replace")
            lines += [line for line in text.splitlines() if line.startswith(side)]
            failed |= process.returncode != 0
        done = subprocess.run([a.exe, "compare", sides["original"], sides["ours"]], env=env, stdout=subprocess.PIPE)
        result = done.stdout.decode("cp1251", "replace")
        with open(os.path.join(out, "compare.txt"), "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n" + result)
        print(f"== {name}: {time.time() - start:.0f} s, " + (result.splitlines() or ["no comparison"])[-1])
        for line in lines:
            print("  " + line)
        if done.returncode or failed:
            shown = [line for line in result.splitlines() if not line.startswith("same ")]
            for line in shown[: 8 if a.summary else 60]:
                print("  " + line[:400])
        after = next_save(save) if a.next == "auto" else None if a.next == "none" else a.next
        if after:
            told = night(sides["original"], sides["ours"], after)
            with open(os.path.join(out, "next_save.txt"), "w", encoding="utf-8") as f:
                f.write("\n".join(told) + "\n")
            print("  the night beside %s (for information; whole in next_save.txt):" % os.path.basename(after))
            for line in told:
                if not line.startswith(" "):
                    print("    " + line)
            originals = [] if seed == seeds[0] else originals
            for other, folder in originals:
                counts = [(line.split(":")[0], int(line.rsplit(" ", 1)[1])) for line in night(folder, sides["original"], after)
                          if line.startswith("player ")]
                if not counts:
                    continue
                print("    the original from seed %d against %d: %d things differ%s" % (other, seed, sum(n for _, n in counts),
                      "".join(", %s: %d" % (who, n) for who, n in counts if n)))
            originals.append((seed, sides["original"]))
        sys.stdout.flush()
        worst = max(worst, done.returncode, 2 if failed else 0)
    os.remove(own)
    return worst


if __name__ == "__main__":
    sys.exit(main())
