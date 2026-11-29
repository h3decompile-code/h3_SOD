"""A diagnostic build that names the source line of every refusal, and the classification of its traces.

  python -I tools/scripts/refusal_trace.py apply      # rewrites src/ in place (undo: git checkout -- src)
  python -I tools/scripts/refusal_trace.py classify <runs dir> [depth]

apply: every `return std::nullopt;`, `return kNotReproduced;` and `return map::kNotReproduced;` in h3/adv, h3/game,
h3/combat, h3/play and h3/map, and the pathfinder's `bad = true;`, first call H3TraceRefuse(__FILE__, __LINE__), which
appends "file:line" to the file named by H3_REFUSE_TRACE; h3_game's refused computer turn appends "<step>:-<player>".
Build, copy build/Release/src/h3_game.exe away, `git checkout -- src`, build again. Line numbers in the traces are one
more than in the clean source (the declaration put on top of each file).

classify: for each run directory's trace.txt, the lines before each refused turn (the deepest refusal first), counted by
(step, lines) over all runs (h3game_sweep.py writes trace.txt next to each run's log).
"""
import collections
import glob
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def apply():
    decl = "void H3TraceRefuse(const char*, int);"
    files = []
    for d in ("adv", "game", "combat", "play", "map"):
        files += glob.glob(os.path.join(REPO, "src", "h3", d, "*.cpp"))
    for p in files:
        with open(p, encoding="utf-8", newline="") as f:
            s = f.read()
        nl = "\r\n" if "\r\n" in s else "\n"
        t = s
        for ret in ("return std::nullopt;", "return map::kNotReproduced;", "return kNotReproduced;"):
            t = t.replace(ret, "{ H3TraceRefuse(__FILE__, __LINE__); " + ret + " }")
        if p.endswith("pathfinder.cpp"):
            t = re.sub(r"(?<![!\w])bad = true;", "{ bad = true; H3TraceRefuse(__FILE__, __LINE__); }", t)
        if p.endswith(os.path.join("adv", "ai_move.cpp")):
            t += (nl + "#include <cstdio>" + nl + "#include <cstdlib>" + nl +
                  "void H3TraceRefuse(const char* f, int l) {" + nl +
                  "    static const char* path = std::getenv(\"H3_REFUSE_TRACE\");" + nl +
                  "    if (!path) return;" + nl +
                  "    if (FILE* o = std::fopen(path, \"a\")) {" + nl +
                  "        std::fprintf(o, \"%s:%d%c\", f, l, 10);" + nl +
                  "        std::fclose(o);" + nl + "    }" + nl + "}" + nl)
        if t != s:
            with open(p, "w", encoding="utf-8", newline="") as f:
                f.write(decl + nl + t)
    p = os.path.join(REPO, "src", "app", "adventure.cpp")
    with open(p, encoding="utf-8", newline="") as f:
        s = f.read()
    nl = "\r\n" if "\r\n" in s else "\n"
    o = "        if (r == map::kNotReproduced)" + nl
    if o not in s:
        sys.exit("adventure.cpp: the refused turn's line was not found")
    s = s.replace(o, "        if (r == map::kNotReproduced) H3TraceRefuse(turn.failed() ? turn.failed() : \"?\", -int(p));"
                  + nl + o, 1)
    with open(p, "w", encoding="utf-8", newline="") as f:
        f.write(decl + nl + s)


def classify(root, depth):
    agg = collections.Counter()
    runs = collections.defaultdict(set)
    for d in sorted(os.listdir(root)):
        t = os.path.join(root, d, "trace.txt")
        if not os.path.exists(t):
            continue
        buf = []
        with open(t, encoding="utf-8", errors="replace") as f:
            for line in f.read().split("\n"):
                if not line:
                    continue
                m = re.match(r"(.*):(-\d+|0)$", line)
                if m and not m.group(1).startswith(".."):
                    key = (m.group(1),) + tuple(x.split("\\")[-1] for x in buf[-depth:])
                    agg[key] += 1
                    runs[key].add(d)
                    buf = []
                else:
                    buf.append(line)
    for k, v in agg.most_common():
        print(v, k, sorted(runs[k])[:6])


if __name__ == "__main__":
    if len(sys.argv) >= 2 and sys.argv[1] == "apply":
        apply()
    elif len(sys.argv) >= 3 and sys.argv[1] == "classify":
        classify(sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 6)
    else:
        sys.exit(__doc__)
