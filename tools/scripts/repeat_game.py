#!/usr/bin/env python3
"""A live game recorded in ours and repeated on the original with its real mods (re/notes/paragon-replay.md).

  python -I tools/scripts/repeat_game.py record <save> <script> [--out folder] [--limit seconds]
      h3_game plays the script (h3_game --script's lines, after the save's load) hidden, with the real clock, and records.
  python -I tools/scripts/repeat_game.py repeat <recording's folder> [--segment N] [--ms N] [--sides original,ours,original]
      each segment on each side (a side named twice runs twice: --ms N,N,N gives each its frame rate), then compared with
      the first side. Two processes at a time, hidden, at Idle priority.
      --since N: only the segments from N on. A segment that goes astray after its save's load, where the player's game went on
      without one, is played again from the player's last load.
  python -I tools/scripts/repeat_game.py wrong <recording> --segment N
      the comparison's own test: N (with a battle and a hero's step and visit) repeated with one value of ours wrong at a time; each must be named.
  python -I tools/scripts/repeat_game.py tree --settings <h3_mod.ini>
      a recording's file with several ways and a load in the middle: made by the game, every way repeated on both sides.
  python -I tools/scripts/repeat_game.py chain --settings <h3_mod.ini> [--map "Elbow Room.h3m"]
      the test of the whole chain: a new game on a small map (in the stand's Maps) saved, a day played over that save by
      tests/replay/elbow_room_day.txt (options, town, recruit, tavern, a hero's walk, an exchange, a visible battle by hand
      and by auto combat, the turn's end) and recorded, then repeated on ours and twice on the original, at 1 and 17 ms a
      frame. It fails when ours does not repeat its own hashes or the original does not agree with itself; what differs
      between the original and ours is listed only.

Exit code: 0 all the same, 1 a difference, 2 a run failed.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
IDLE = 0x40
NEW = ["wait 1500", "click 620 70", "wait 800", "click 650 70", "wait 2500", "click 495 553", "wait 5000",
       "key 0x1c", "wait 700", "key 0x1f", "wait 1500", "key 0x1c", "wait 2000"]  # Single, Begin, the map's message, save
LOAD = ["wait 1500", "click 660 190", "wait 800", "click 640 70", "wait 1500", "click 200 134", "wait 300", "click 510 553"]


def environment(minutes):
    return dict(os.environ, H3_AV_MUTE="1", H3_REPLAY_MINUTES=str(minutes))


def slower(steps, times):
    """The menus are gone through by the clock: a busy computer needs longer waits."""
    return [re.sub(r"^wait (\d+)$", lambda m: "wait %d" % (int(m[1]) * times), s) for s in steps]


def new_game(a, seed, times=1):
    """A new game on a.map saved in its first turn; the save's path."""
    user = os.path.join(a.out, "new")
    shutil.rmtree(a.out, ignore_errors=True)
    os.makedirs(os.path.join(user, "games"))
    os.makedirs(os.path.join(user, "H3SOD_Data"))
    shutil.copy(a.settings, os.path.join(user, "H3SOD_Data", "h3_mod.ini"))
    script = os.path.join(user, "script.txt")
    with open(script, "w", encoding="ascii") as f:
        f.write("\n".join(slower(NEW, times)) + "\nquit\n")
    subprocess.run([a.h3_game, "--game", a.game, "--user", user, "--map", a.map, "--script", script, "--hidden", "--nosound", "--log",
                    os.path.join(user, "game.log"), "--resolution", "800x600", "--seed", str(seed), "--time-limit", "120000"],
                   env=environment(a.minutes), creationflags=IDLE, timeout=180)
    saves = os.listdir(os.path.join(user, "games"))
    if not saves and times < 9:
        return new_game(a, seed, times * 3)
    return os.path.join(user, "games", saves[0]) if saves else None


def chain(a):
    out = a.out
    # The day's battle is played by hand: HD's quick combat is the player's setting, a saved game does not bring its own.
    with open(a.settings, encoding="cp1251", newline="") as f:
        settings = re.sub(r"(?m)^quickCombat=1", "quickCombat=0", f.read())
    a.settings = out + "_settings.ini"
    with open(a.settings, "w", encoding="cp1251", newline="") as f:
        f.write(settings)
    for seed in range(a.seed, a.seed + 5):  # the heroes and the monsters are random: a game in which the script reaches all it is for
        a.out = out
        a.save = new_game(a, seed)
        if not a.save:
            print("FAIL: no save of the new game on", a.map)
            return 2
        a.out = os.path.join(out, "live")
        if record(a):
            return 2
        lines = os.path.join(a.out, "recording")
        a.recording = as_folder(os.path.join(lines, sorted(n for n in os.listdir(lines) if n.endswith(".h3r"))[-1]), a.h3_game, "tip")
        text = ""
        for name in segments_of(a.recording):
            with open(os.path.join(a.recording, name), encoding="cp1251", errors="replace") as f:
                text += f.read()
        missing = [what for what, place in (("a move in a battle", "\nat B"), ("a spell's target", "\nat S"), ("a town", "\nat T"), ("the next day", "\nat M1 2 "))
                   if place not in text]
        # A click with Shift that opens the window of a split, in a town, the hero's screen and the meeting window; SoD_SP's Ctrl+Z.
        splits = re.findall(r"(?m)^at ([TW])2 .*\nin click \d+ \d+ 1\nat W3 ", text)
        if splits.count("T") < 1 or splits.count("W") < 2:
            missing.append("the three splits with Shift")
        if not re.search(r"(?m)^at B.*\nin key 0x2c 4$", text):
            missing.append("Ctrl+Z")
        if not missing:
            break
        print("seed %d: the day was without %s" % (seed, ", ".join(missing)))
    else:
        print("FAIL: no game reached all that is tested")
        return 2
    a.join, a.out, a.segment, a.sides, a.ms, a.shots = False, os.path.join(out, "repeated"), 0, "original,original,ours", "1,17,1", False
    a.failures, a.save_of = [], ""
    if repeat(a) == 2:
        return 2
    print("FAIL: " + "; ".join(a.failures) if a.failures else "OK: ours repeats its recording, the original agrees with itself")
    return 1 if a.failures else 0


# SoD_SP's keys: F9 saves with no window, Shift+F9 opens the list of saves, where the first one is taken.
QUICK_SAVE = ["key 0x43", "wait 1500"]
LOAD_HERE = ["hold 1", "key 0x43", "hold 0", "wait 3000", "click 200 134", "wait 600", "click 510 553", "wait 6000"]
WALK = ["key 0x14", "wait 500", "click 640 227", "wait 600", "click 402 312", "wait 700", "click 402 312", "wait 3000"]
TOWN = ["key 0x14", "wait 500", "key 0x1c", "wait 2500", "key 0x01", "wait 1500"]
END_TURN = ["key 0x12", "wait 1000", "key 0x1c", "wait 1000", "until MW", "wait 1500"]


def play(a, user, folder, steps, more):
    script = os.path.join(user, "script.txt")
    with open(script, "w", encoding="ascii") as f:
        f.write("\n".join(steps) + "\nquit\n")
    return subprocess.run([a.h3_game, "--game", a.game, "--user", user, "--script", script, "--hidden", "--nosound", "--log", os.path.join(user, "game.log"),
                           "--resolution", "800x600", "--record", folder, "--time-limit", str(int(a.limit * 1000))] + more,
                          env=environment(a.minutes), creationflags=IDLE, timeout=a.limit + 60).returncode


def ways_of(recording, h3_game):
    """The saves of a recording's file: (number, name, the block it follows, how many steps lead to it, automatic)."""
    tool = os.path.join(os.path.dirname(h3_game), "h3_replay_file.exe")
    told = subprocess.run([tool, "list", recording], check=True, creationflags=IDLE, stdout=subprocess.PIPE).stdout.decode("cp1251", "replace")
    found = re.findall(r"(?m)^(\d+) \w+ day \d+ after (\d+), (\d+) steps(, automatic)?: (.*?)\r?$", told)
    return [(m[0], m[4], int(m[1]), int(m[2]), bool(m[3])) for m in found]


def as_saved(a, exe, only=None):
    """What the player's game saved at a segment's end against each side's state there, field by field: the recorded sums say only
    that something differs. [(segment, side, what differs)], the save's name apart. `only`: these segments; none: all of them."""
    told = []
    names = segments_of(a.recording)
    for name, after in zip(names, names[1:]):
        if only is not None and name not in only:
            continue
        with open(os.path.join(a.recording, after), encoding="cp1251", errors="replace") as f:
            save = next(line[5:].strip() for line in f if line.startswith("save "))
        for side in ("0_original", "1_ours"):
            folder = os.path.join(a.out, name[:8], side)
            last = sorted(n for n in os.listdir(folder) if re.fullmatch(r"\d+\.bin", n))[-1]
            text = subprocess.run([exe, "save", os.path.join(a.recording, save), os.path.join(folder, last)], stdout=subprocess.PIPE,
                                  env=environment(a.minutes), creationflags=IDLE).stdout.decode("cp1251", "replace")
            lines = [line.strip() for line in text.splitlines()]
            if not lines or lines[-1] not in ("SAME", "DIFFERENT"):
                told.append((name, side, "not compared: " + (lines[-1] if lines else "no answer")))
            told += [(name, side, line) for line in lines[:-1] if line and line != "save name"]
    return told


def tree(a):
    """A file with several ways: a new game saved, played on and saved; the first save loaded in the same game and played another way
    over the end of the day; the game started again, a save loaded and a third way played. Every way is repeated on both sides."""
    shutil.rmtree(a.out, ignore_errors=True)
    user, folder = os.path.join(a.out, "user"), os.path.join(a.out, "recording")
    os.makedirs(os.path.join(user, "games"))
    os.makedirs(os.path.join(user, "H3SOD_Data"))
    shutil.copy(a.settings, os.path.join(user, "H3SOD_Data", "h3_mod.ini"))
    begin = slower(NEW[:7], 2) + ["key 0x1c", "wait 1500"]
    first = begin + QUICK_SAVE + WALK + QUICK_SAVE + TOWN + LOAD_HERE + TOWN + QUICK_SAVE + END_TURN + QUICK_SAVE
    ran = play(a, user, folder, first, ["--map", a.map, "--seed", str(a.seed)])
    games = os.path.join(user, "games")
    second = sorted(n for n in os.listdir(games) if n.startswith("QUICKSAVE"))[1:2]  # saved after the walk; alone in the list of saves
    for n in os.listdir(games):
        if n not in second:
            path = os.path.join(games, n)
            shutil.rmtree(path) if os.path.isdir(path) else os.remove(path)
    if ran or not second or play(a, user, folder, slower(LOAD, 3) + ["wait 4000"] + TOWN + QUICK_SAVE, []):
        print("FAIL: the game did not run")
        return 2
    files = [n for n in os.listdir(folder) if n.endswith(".h3r")]
    if len(files) != 1:
        print("FAIL: %d files, one game" % len(files))
        return 2
    recording = os.path.join(folder, files[0])
    ways = [w for w in ways_of(recording, a.h3_game) if w[3]]
    for number, name, after, steps, automatic in ways:
        print("way to %s %s: after block %d, %d steps%s" % (number, name, after, steps, ", automatic" if automatic else ""))
    begun, whole, exe = a.out, 0, a.exe
    a.join, a.segment, a.sides, a.ms, a.shots = False, 0, "original,ours", "1", False
    failures = []
    for number, name, after, steps, automatic in ways:
        if automatic:
            continue
        print("==== the way to %s %s" % (number, name))
        a.out, a.recording, a.save_of, a.exe = os.path.join(begun, "way_" + number), recording, number, exe
        whole += 1
        a.failures = []
        if repeat(a) == 2:
            return 2
        other = as_saved(a, exe)
        print("  the saves on this way against both sides: " + ("; ".join("%s %s: %s" % o for o in other[:6]) or "the same"))
        # A new game has no entry of SoD_SP's in the map's events before its first load, and the sum counts it: the fields say more.
        sums = [f for f in a.failures if f.endswith("the state is not the recorded one")]
        failures += [f for f in a.failures if other or f not in sums] + ["%s: %s: %s" % o for o in other]
        if sums and not other:
            print("  NOTE: a recorded sum is another one, every field is the same: " + "; ".join(sums))
    if whole < a.ways:
        failures.append("%d ways, not %d" % (whole, a.ways))
    print("FAIL: " + "; ".join(failures) if failures else "OK: %d ways of one file" % whole)
    return 1 if failures else 0


def as_folder(recording, h3_game, save=""):
    """A recording's file (.h3r) as the folder of text this script and h3_turnpass read; a folder stays itself. Without `save`: the way
    to the last save ("tip": all that was played last)."""
    if os.path.isdir(recording):
        return recording
    folder = recording[: -len(".h3r")] + "_text"
    shutil.rmtree(folder, ignore_errors=True)
    tool = os.path.join(os.path.dirname(h3_game), "h3_replay_file.exe")
    subprocess.run([tool, "unpack", recording, folder] + ([save] if save else []), check=True, creationflags=IDLE)
    return folder


def recorded_turns(folder, names):
    """The computers' turns of these segments: (day, player, generator, state, file)."""
    turns = []
    for name in names:
        with open(os.path.join(folder, name), encoding="cp1251", errors="replace") as f:
            turns += re.findall(r"(?m)^turn (\d+) (\d+) computer rng (\w+) state (\w+) file (\S+)", f.read())
    return turns


def recorded_heroes(folder, names):
    """(day, player) -> the heroes' aggressiveness as that computer's turn began."""
    now, found = [], {}
    for name in names:
        with open(os.path.join(folder, name), encoding="utf-8", errors="replace") as f:
            for line in f:
                if line.startswith("heroes "):
                    now = line.split()[1:]
                elif line.startswith("set hero "):
                    i, bits = line[9:].strip().split("=")
                    now[int(i)] = bits
                elif line.startswith("turn ") and now:
                    found[tuple(line.split()[1:3])] = list(now)
    return found


def marked_turns(folder):
    """The run's checkpoints at the computers' turns: (day, player) -> the state's hash and the file of its bytes."""
    with open(os.path.join(folder, "events.txt"), encoding="cp1251", errors="replace") as f:
        marks = [line for line in f if line.startswith("mark ")]
    found = [(i, re.match(r"mark turn d=(\d+) p=(\d+) computer (\w+)", line)) for i, line in enumerate(marks)]
    return {(m[1], m[2]): (m[3], os.path.join(folder, "%04d.bin" % i)) for i, m in found if m}


def recorded_options(recording, head):
    """The mods' options in a segment's head: key -> text; empty: the recording does not say."""
    for line in head:
        if line.startswith("options "):
            with open(os.path.join(recording, line[8:].strip()), encoding="cp1251", errors="replace") as f:
                return dict(option.rstrip("\r\n").split("=", 1) for option in f if "=" in option)
    return {}


def other_options(recording, segment, folder):
    """The options the recording was made with that are not the ones of our side of the stand (the mods as shipped, with the packs)."""
    def read(path):
        with open(path, encoding="cp1251", errors="replace") as f:
            return dict(line.rstrip("\r\n").split("=", 1) for line in f if "=" in line)
    with open(os.path.join(recording, segment), encoding="cp1251", errors="replace") as f:
        name = re.search(r"(?m)^options (\S+)", f.read())
    if not name:
        return []
    was, now = read(os.path.join(recording, name[1])), read(os.path.join(folder, "options.txt"))
    return ["%s=%s/%s" % (k, was.get(k, "-"), now.get(k, "-")) for k in sorted(set(was) | set(now))
            if was.get(k) != now.get(k) and k != "hd.quickCombat"]  # quick combat goes with the config words


def jump(a):
    """A computer's turn started from its own state in the recording: do the computers after it play as they did there?"""
    turns = recorded_turns(a.recording, segments_of(a.recording))
    heroes = recorded_heroes(a.recording, segments_of(a.recording))
    bad = 0
    os.makedirs(a.out, exist_ok=True)
    for day, player, rng, _, file in turns[a.first:a.first + a.count]:
        out = os.path.join(a.out, file[:-4])
        shutil.rmtree(out, ignore_errors=True)
        games = os.path.join(a.stand, "games")
        shutil.rmtree(games, ignore_errors=True)
        os.makedirs(games)
        os.makedirs(out)
        shutil.copy(os.path.join(a.recording, file), games)
        fresh_settings(a.stand)
        fresh_sodsp(a.stand, shipped_sodsp(a.stand))
        script = os.path.join(out, "script.txt")
        with open(script, "w", encoding="ascii") as f:
            f.write("\n".join(LOAD) + "\n")
        subprocess.run([a.exe, "run", "ours", script, out, "--game", a.stand, "--turns", "1", "--turn-rng", rng, "--turn-player", player] +
                       (["--heroes", " ".join(heroes[(day, player)])] if (day, player) in heroes else []),
                       env=environment(a.minutes), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=IDLE)
        marks = marked_turns(out)
        # Not by the hashes: a load gives SoD_SP's own event new noise.
        def told_of(turn):
            if turn[:2] not in marks:
                return "not reached"
            done = subprocess.run([a.exe, "state", os.path.join(a.recording, turn[4]), marks[turn[:2]][1]], env=environment(a.minutes),
                                  stdout=subprocess.PIPE)
            return "same" if done.returncode == 0 else "DIFFERENT (%s)" % done.stdout.decode("cp1251", "replace").split("\n")[0].strip()[:120]
        after = [t for t in turns if t[0] == day and int(t[1]) >= int(player)]
        told = ["%s %s" % (t[1], told_of(t)) for t in after]
        bad += any(not t.endswith("same") for t in told)
        print("day %s, from player %s: %s" % (day, player, ", ".join(told)))
    return 1 if bad or not turns else 0


def record(a):
    shutil.rmtree(a.out, ignore_errors=True)
    user = os.path.join(a.out, "user")
    os.makedirs(os.path.join(user, "games"))
    os.makedirs(os.path.join(user, "H3SOD_Data"))
    shutil.copy(a.save, os.path.join(user, "games"))
    shutil.copy(a.settings, os.path.join(user, "H3SOD_Data", "h3_mod.ini"))
    script = os.path.join(a.out, "script.txt")
    with open(a.script, encoding="ascii") as f:
        steps = f.read()
    with open(script, "w", encoding="ascii") as f:
        f.write("\n".join(slower(LOAD, 3)) + "\n" + steps + "\nquit\n")
    log = os.path.join(a.out, "game.log")
    process = subprocess.run([a.h3_game, "--game", a.game, "--user", user, "--script", script, "--hidden", "--nosound", "--log", log,
                              "--resolution", "800x600", "--record", os.path.join(a.out, "recording"),
                              "--time-limit", str(int(a.limit * 1000))], env=environment(a.minutes), creationflags=IDLE,
                             timeout=a.limit + 60)
    print("recorded:", ", ".join(sorted(os.listdir(os.path.join(a.out, "recording")))) if process.returncode == 0 else "FAILED")
    return 0 if process.returncode == 0 else 2


QUICK_COMBAT = 9  # configStruct's word (h3/game/prefs.h)


def fresh_sodsp(stand, options):
    """SoD_SP's settings file of the stand with the options the recording was made with (`sodsp.cloneBug` is its CloneBug). The
    stand's copy came from an installation whose owner had changed some: with those the original plays by other rules than the
    recorded game. The file as it was is kept as SoD_SP.ini.start."""
    ini = os.path.join(stand, "_HD3_Data", "Packs", "SoD_SP", "SoD_SP.ini")
    if not os.path.exists(ini + ".start"):
        shutil.copy2(ini, ini + ".start")
    with open(ini + ".start", "rb") as f:
        data = f.read()
    wanted = {k[6:].lower(): v for k, v in options.items() if k.startswith("sodsp.")}
    wanted.update({k[5:]: v for k, v in list(wanted.items()) if k.startswith("color")})  # colorHitPoints: HitPoints
    known = set()

    def line(m):
        key = m[2].decode("ascii").lower()
        known.add(key)
        return m[1] + m[2] + m[3] + (wanted[key].encode("ascii") if key in wanted else m[4])
    data = re.sub(rb"(?m)^([ \t]*)(\w+)([ \t]*=[ \t]*)([^\r\n]*)", line, data)
    lost = sorted(k for k in wanted if k not in known and k != "combatanimation" and "color" + k not in wanted and k[5:] not in known)
    if lost:
        print("  NOTE: SoD_SP.ini has no line for: " + ", ".join(lost))
    with open(ini, "wb") as f:
        f.write(data)


def shipped_sodsp(stand):
    """SoD_SP's options as its archive ships them (ours are the same): the untouched pack beside the installed one; else nothing changes."""
    ini = os.path.join(stand, "_HD3_Data", "Packs", "SoD_SP 1.19.3.15", "SoD_SP.ini")
    if not os.path.exists(ini):
        return {}
    with open(ini, "rb") as f:
        found = re.findall(rb"(?m)^[ \t]*(\w+)[ \t]*=[ \t]*([01])[ \t]*\r?$", f.read())
    return {"sodsp." + k.decode("ascii"): v.decode("ascii") for k, v in found if k != b"CheckUpdate"}


def fresh_settings(stand, quick=None, hd_quick=None):
    """The stand's settings as replay_stand.py made them: HD saves what a run changed, and the next one would start with it.
    `quick`: the game's word of the quick combat option; `hd_quick`: HD's own, which it writes over the game's as a battle begins."""
    ini = os.path.join(stand, "_HD3_Data", "Settings", "sod.ini")
    with open(ini + ".start", "rb") as f:
        data = f.read()
    if quick is not None:
        for key in (b"Quick Combat", b"HD.QuickCombat"):
            data = re.sub(rb"(?m)^<" + re.escape(key) + rb">[^\r\n]*", b"", data)
        data = data.split(b"\0")[0].rstrip() + b"\r\n<Quick Combat> = %d\r\n<HD.QuickCombat> = %d\r\n" % (quick, quick if hd_quick is None else hd_quick)
    with open(ini, "wb") as f:
        f.write(data)


def segments_of(folder):
    with open(os.path.join(folder, "line.txt"), encoding="ascii") as f:
        return f.read().split("\n")[1:-1]


def was_loaded(recording, segment):
    """The player's own game loaded the save this segment starts from; else it went on from there."""
    with open(os.path.join(recording, segment), encoding="cp1251", errors="replace") as f:
        return "\nloaded\n" in f.read()


def since_load(a, segment):
    """The segments from the player's last load to this one, which the player's game played without a load between them."""
    names = segments_of(a.recording)
    first = last = names.index(segment)
    while first and not was_loaded(a.recording, names[first]):
        first -= 1
    return names[first:last + 1]


def repeat(a):
    a.recording = as_folder(a.recording, a.h3_game, a.save_of)
    names = segments_of(a.recording)
    if a.segment:
        names = [n for n in names if int(n[4:8]) == a.segment]
    since = getattr(a, "since", 0)
    names = [n for n in names if int(n[4:8]) >= since]
    if a.join:  # the whole line without the loads between its segments
        parts = []
        for n in names:
            if was_loaded(a.recording, n) or not parts:  # the player's game was loaded there too
                parts.append([])
            parts[-1].append(n)
        names = [",".join(part) for part in parts]
    sides = a.sides.split(",")
    ms = (a.ms.split(",") * len(sides))[: len(sides)]
    stands = a.stand.split(",")
    worst, verdicts, counts, together = 0, [], {}, set()
    os.makedirs(a.out, exist_ok=True)
    own = os.path.join(a.out, "h3_turnpass_%d.exe" % os.getpid())  # a build may replace the exe meanwhile
    shutil.copy(a.exe, own)
    a_exe, a.exe = a.exe, own
    for name in names:  # it grows: see `together`
        place = name.split(",")[-1][:8] if name in together else name[:8]
        with open(os.path.join(a.recording, name.split(",")[0]), encoding="cp1251", errors="replace") as f:
            head = f.read().split("\nat ", 1)[0].splitlines()
        for n in name.split(","):
            with open(os.path.join(a.recording, n), encoding="cp1251", errors="replace") as f:
                lost = [line.strip() for line in f if line.startswith("# not recorded: ")]
            if lost:
                print("  NOTE: %s: the player did what is not repeated, %d times; the first: %s" % (n, len(lost), lost[0][2:]))
        save = next(line[5:].strip() for line in head if line.startswith("save "))
        config = dict(word.split("=") for line in head if line.startswith("config ") for word in line.split()[1:])
        quick = int(config.get(str(QUICK_COMBAT), 1))
        mods = recorded_options(a.recording, head)
        hd_quick = int(mods["hd.quickCombat"]) if "hd.quickCombat" in mods else None
        folders, started, lines, failed = [], [], [], False
        begin = time.time()

        def finish(index, process):
            text = process.communicate()[0].decode("utf-8", "replace")
            lines.append("  %d %s" % (index, " ".join(t.strip() for t in text.split("\n") if t.startswith((sides[index], "not repeated:")))))
            return process.returncode != 0

        for i, (side, step) in enumerate(zip(sides, ms)):
            out = os.path.join(a.out, place, "%d_%s" % (i, side))
            shutil.rmtree(out, ignore_errors=True)
            os.makedirs(out)
            folders.append(out)
            stand = stands[sides[:i].count("original") % len(stands)] if side == "original" else stands[0]
            if side == "original":
                while any(s == stand and p.poll() is None for _, p, s in started):  # a stand is one game's folder
                    failed |= finish(*started.pop(0)[:2])
                fresh_settings(stand, quick, hd_quick)
                fresh_sodsp(stand, mods)
                games = os.path.join(stand, "games")
                shutil.rmtree(games, ignore_errors=True)
                os.makedirs(games)
                shutil.copy(os.path.join(a.recording, save), os.path.join(games, save[5:]))  # "NNNN_name": the save knows its name
            if len(started) == 2:
                failed |= finish(*started.pop(0)[:2])
            options = ["--game", stand, "--ms", step] + (["--shots"] if a.shots else [])
            options += [] if hd_quick is None else ["--quick", str(hd_quick)]
            started.append((i, subprocess.Popen([a.exe, "repeat", side, a.recording, name, out] + options, env=environment(a.minutes),
                                                stdout=subprocess.PIPE, stderr=open(os.path.join(out, "stderr.txt"), "wb"),
                                                creationflags=IDLE), stand))
        for i, process, _ in started:
            failed |= finish(i, process)
        print("== %s: %.0f s" % (name, time.time() - begin))
        print("\n".join(lines))
        if not all(os.path.exists(os.path.join(folder, "events.txt")) for folder in folders):  # the segment is refused
            verdicts.append((name, "DIFFERS: " + next((line.strip() for line in lines if "not repeated:" in line), "a side did not start")))
            worst = 2
            continue
        failing = worst
        for i in range(1, len(folders)):
            done = subprocess.run([a.exe, "compare", folders[0], folders[i]], env=environment(a.minutes), stdout=subprocess.PIPE)
            text = done.stdout.decode("cp1251", "replace")
            with open(os.path.join(folders[i], "compare.txt"), "w", encoding="utf-8") as f:
                f.write(text)
            shown = [line for line in text.splitlines() if not line.startswith("same ")]
            print("  0 / %d: %s" % (i, "\n    ".join(line[:300] for line in shown[-1:] + shown[:-1][:40])))
            worst = max(worst, done.returncode)
            if sides[i] != sides[0]:
                verdict = next((line[8:] for line in shown if line.startswith("VERDICT ")), "DIFFERS: no comparison")
                for side, folder in ((sides[0], folders[0]), (sides[i], folders[i])):  # both may lose the way at the same step: nothing agrees after it
                    with open(os.path.join(folder, "events.txt"), encoding="cp1251", errors="replace") as f:
                        ends = [line.strip() for line in f if line.startswith("end ")]
                    if not ends or not ends[-1].startswith("end steps done"):
                        verdict = "DIFFERS: %s did not play to the end: %s" % (side, ends[-1][4:] if ends else "no end")
                verdicts.append((name, verdict))
                inside = re.search(r"inside: (\d+) battles, (\d+) actions, (\d+) blows, (\d+) draws in them; (\d+) steps of heroes, (\d+) visits, (\d+) levels", text)
                drawn = re.search(r"(?m)^draws after the start: (\d+)", text)
                counts[name] = [int(v) for v in list(inside.groups() if inside else []) + ([drawn[1]] if inside and drawn else [])]
            if done.returncode and sides[i] == sides[0]:
                a.failures.append("%s: %s differs from itself" % (name, sides[0]))
        # A load selects the hero the game likes, the player may have had another. So a segment the player's game went on with, without
        # a load, that loses its way or ends in another state than the save says is played again from the player's last load.
        if a.sides == "original,ours" and "," not in name and not was_loaded(a.recording, name):
            astray = "did not play to the end" in verdicts[-1][1] or any(not o[2].startswith("records: ") for o in as_saved(a, a_exe, [name]))
            group = since_load(a, name)
            if astray and len(group) > 1:
                print("  NOTE: after a load it does not go the player's way; played again together with the segments since the player's load")
                verdicts.pop()
                counts.pop(name)
                worst = failing
                together.add(",".join(group))
                names.insert(names.index(name) + 1, ",".join(group))
                continue
        for v in [v for v in verdicts[:-1] if name in together and set(v[0].split(",")) <= set(name.split(","))]:  # inside this one
            verdicts.remove(v)
            counts.pop(v[0])
        for side, folder in zip(sides, folders):  # the driver's own complaints: ours only, the original has other bytes
            with open(os.path.join(folder, "events.txt"), encoding="cp1251", errors="replace") as f:
                complaints = [line.strip() for line in f if line.startswith("in # ") or line.startswith("end lost")]
            for line in complaints:
                print("  %s: %s" % (side, line))
                a.failures.append("%s: %s: %s" % (name, side, line))
            if side == "ours":
                told = other_options(a.recording, name.split(",")[0], folder)
                if told:
                    print("  NOTE: the recording was made with other options than the stand has (recorded / stand): " + ", ".join(told[:12]))
                marks, turns = marked_turns(folder), recorded_turns(a.recording, name.split(","))
                other = ["day %s player %s" % t[:2] for t in turns if marks.get(t[:2], ("",))[0] != t[3]]
                print("  ours: %d computers' turns of the recording, %d not the same%s" % (len(turns), len(other), "".join(": " + o for o in other[:3])))
                a.failures += ["%s: a computer's turn: %s" % (name, o) for o in other[:3]]
        worst = max(worst, 2 if failed else 0)
    os.remove(own)
    if verdicts:
        other = ["%s: %s" % v for v in verdicts if not v[1].startswith("AGREES")]
        counted = [sum(c[k] for c in counts.values() if len(c) > k) for k in range(8)]
        print("compared: %d battles, %d actions in them, %d blows, %d draws in battles; %d steps of heroes, %d visits, %d levels; %d draws in all" % tuple(counted))
        if a.sides == "original,ours" and not a.segment and not a.join:
            ran = [n for n in segments_of(a.recording) if int(n[4:8]) >= since]
            saved = as_saved(a, a_exe, ran)
            other += ["the game's own save after %s against %s: %s" % o for o in saved]
            print("the %d saves of the player's game against both sides, field by field: %d differences" % (len(ran) - 1, len(saved)))
        print("DIFFERS: " + "\n  ".join(other) if other else "AGREES: %d segments" % sum(len(v[0].split(",")) for v in verdicts))
    a.verdicts, a.quick = verdicts, [] if hd_quick is None else ["--quick", str(hd_quick)]  # of the last segment, for `wrong`
    return worst


# A value made wrong on purpose in ours (oracle_engine.cpp, MakeWrong) and what the comparison must name; how many events of its sort in.
WRONG = [("health", 9, "top creature's lost health"), ("count", 9, " count "), ("cell", 9, " cell "), ("shots", 9, " shots "), ("retaliations", 9, "retaliations"),
         ("spell", 9, "spell's rounds"), ("morale", 9, " morale "), ("luck", 9, " luck "), ("mirror", 9, "magic mirror"), ("wall", 9, "wall levels"),
         ("round", 9, "battle round"), ("mana", 9, "spell points"), ("experience", 9, "experience"), ("obstacle", 9, "obstacle"),
         ("generator", 9, "generator"), ("choice", 9, " does "), ("damage", 3, "damage "), ("movement", 1, "movement"), ("gold", 1, "resource 6"),
         ("tavern", 1, "player 0 word"), ("week", 1, "week type"), ("month", 1, "month type")]


def wrong(a):
    """The comparison's own test: one segment repeated on both sides, then on ours once for each kind of value with that value wrong:
    each must be named, as the first thing that differs."""
    a.sides, a.ms, a.join, a.shots, a.failures = "original,ours", "1", False, False, []
    exe = a.exe
    if repeat(a) == 2 or not a.verdicts or not a.verdicts[0][1].startswith("AGREES"):
        print("FAIL: the segment does not agree by itself")
        return 2
    segment = a.verdicts[0][0]
    original = os.path.join(a.out, segment.split(",")[-1][:8], "0_original")  # joined: under the last one's name
    unseen = []
    for kind, at, name in WRONG:
        out = os.path.join(a.out, "wrong_" + kind)
        shutil.rmtree(out, ignore_errors=True)
        os.makedirs(out)
        env = environment(a.minutes)
        env["H3_REPLAY_WRONG"] = "%s:%d" % (kind, at)
        subprocess.run([exe, "repeat", "ours", a.recording, segment, out, "--game", a.stand.split(",")[0], "--ms", "1"] + a.quick, env=env,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=IDLE)
        text = subprocess.run([exe, "compare", original, out], env=env, stdout=subprocess.PIPE).stdout.decode("cp1251", "replace")
        first = re.search(r"inside, the first of \d+: (.*)|VERDICT (.*)", text)
        inside = re.search(r"(?m)^    (?:battle|the map).*(?:\n .*)?", text)
        told = inside[0] if inside else first[0] if first else "nothing"
        seen = "VERDICT DIFFERS" in text and name in told
        print("  %-12s %s: %s" % (kind, "named" if seen else "NOT NAMED", " ".join(told.split())[:170]))
        unseen += [] if seen else [kind]
    print("FAIL: not named: " + ", ".join(unseen) if unseen else "OK: %d wrong values, each named" % len(WRONG))
    return 1 if unseen else 0


def main():
    release = os.path.join(ROOT, "build", "Release")
    p = argparse.ArgumentParser()
    sub = p.add_subparsers(dest="command", required=True)
    r = sub.add_parser("record")
    r.add_argument("save")
    r.add_argument("script")
    r.add_argument("--out", default=os.path.join(ROOT, "build", "recorded"))
    r.add_argument("--limit", type=float, default=300)
    r.add_argument("--game", default=os.path.join(ROOT, "build", "replay_game"))
    r.add_argument("--settings", required=True, help="the h3_mod.ini to play with")
    r.add_argument("--h3-game", default=os.path.join(release, "src", "h3_game.exe"))
    r.add_argument("--minutes", type=float, default=20)
    for command in ("repeat", "wrong"):
        c = sub.add_parser(command)
        c.add_argument("recording", help="a recording's file (.h3r) or its folder of text")
        c.add_argument("--save-of", default="", help="of a file: the way to this save (a hash, a name, a number of h3_replay_file list; tip)")
        c.add_argument("--h3-game", default=os.path.join(release, "src", "h3_game.exe"))
        c.add_argument("--segment", type=int, default=0)
        c.add_argument("--since", type=int, default=0, help="only this segment and those after it: the ones before were repeated already")
        c.add_argument("--join", action="store_true",
                       help="play through the saves instead of loading them: a load selects a hero where the player had a town")
        c.add_argument("--sides", default="original,ours")
        c.add_argument("--ms", default="1")
        c.add_argument("--shots", action="store_true")
        c.add_argument("--out", default=os.path.join(ROOT, "build", "repeated"))
        c.add_argument("--stand", default=os.path.join(ROOT, "build", "replay_game"),
                       help="the original's folder (replay_stand.py); two, by a comma: two originals run at the same time")
        c.add_argument("--exe", default=os.path.join(release, "tests", "replay", "h3_turnpass.exe"))
        c.add_argument("--minutes", type=float, default=20)
    t = sub.add_parser("chain")
    t.add_argument("--map", default="Elbow Room.h3m")
    t.add_argument("--seed", type=int, default=4, help="the first to try; 4 reaches everything on Elbow Room")
    t.add_argument("--script", default=os.path.join(ROOT, "tests", "replay", "elbow_room_day.txt"))
    t.add_argument("--settings", required=True, help="the h3_mod.ini to play with")
    t.add_argument("--out", default=os.path.join(ROOT, "build", "chain"))
    t.add_argument("--game", default=os.path.join(ROOT, "build", "replay_game"))
    t.add_argument("--stand", default=os.path.join(ROOT, "build", "replay_game"))
    t.add_argument("--h3-game", default=os.path.join(release, "src", "h3_game.exe"))
    t.add_argument("--exe", default=os.path.join(release, "tests", "replay", "h3_turnpass.exe"))
    t.add_argument("--limit", type=float, default=300)
    t.add_argument("--minutes", type=float, default=3)
    w = sub.add_parser("tree")
    w.add_argument("--map", default="Elbow Room.h3m")
    w.add_argument("--seed", type=int, default=4)
    w.add_argument("--ways", type=int, default=4, help="the saves that have steps before them")
    w.add_argument("--settings", required=True, help="the h3_mod.ini to play with")
    w.add_argument("--out", default=os.path.join(ROOT, "build", "tree"))
    w.add_argument("--game", default=os.path.join(ROOT, "build", "replay_game"))
    w.add_argument("--stand", default=os.path.join(ROOT, "build", "replay_game"))
    w.add_argument("--h3-game", default=os.path.join(release, "src", "h3_game.exe"))
    w.add_argument("--exe", default=os.path.join(release, "tests", "replay", "h3_turnpass.exe"))
    w.add_argument("--limit", type=float, default=300)
    w.add_argument("--minutes", type=float, default=3)
    j = sub.add_parser("jump")
    j.add_argument("recording")
    j.add_argument("--first", type=int, default=0)
    j.add_argument("--count", type=int, default=4)
    j.add_argument("--stand", default=os.path.join(ROOT, "build", "replay_game"))
    j.add_argument("--out", default=os.path.join(ROOT, "build", "jumped"))
    j.add_argument("--exe", default=os.path.join(release, "tests", "replay", "h3_turnpass.exe"))
    j.add_argument("--minutes", type=float, default=3)
    a = p.parse_args()
    a.failures = []
    if a.command == "jump":
        a.recording = as_folder(a.recording, os.path.join(release, "src", "h3_game.exe"))
    sys.stdout.reconfigure(errors="replace")
    return {"record": record, "repeat": repeat, "chain": chain, "tree": tree, "jump": jump, "wrong": wrong}[a.command](a)


if __name__ == "__main__":
    sys.exit(main())
