"""Makes re/tasks/mods-state.md: every option and function of HD Mod 5.0 RC76 and SoD_SP with its state in our game.

The options are read from src/h3/mod/builtin_options.cpp (their tests from re/tasks/mods-option-matrix.md), the functions
without a switch from re/tasks/mods-state-functions.csv. Nothing is taken on trust: a row's code file must exist (an
option's field must be read somewhere besides the option list), and a test must be a TEST of tests/. An option counts as
compared with the mod only through a test that h3_hdstand has: one of its own (Hd*, Hd_*), or an ordinary diff test if
tests/difftest/hd_options.h knows the option (then the whole test runs in both states with the mod's code kept).

    python -I tools/scripts/mods_state.py --stand <list>      <list>: h3_hdstand --list, --list Diff_, --list Hd_
"""
import argparse
import csv
import glob
import re
import sys

STATES = [("compared", "works, compared with the mod's own code"), ("own", "works, not compared"),
          ("development", 'shown as "in development"'), ("missing", "missing")]
# Options whose test on the stand does not compare what the option does, with the reason.
NOT_COMPARED = {
    "fixRmgAnyUnknownErrors": "only a real fault of the generator shows it; read from the code",
    "smoothWalk": "HD has it with its OpenGL output only, which the stand cannot run; the steps are worked out by hand",
}


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--stand", required=True)
    ap.add_argument("--out", default="re/tasks/mods-state.md")
    args = ap.parse_args()
    stand = {l.strip().rstrip("+") for l in read(args.stand).splitlines() if l.strip()}
    tests = {f.replace("\\", "/"): read(f) for f in glob.glob("tests/**/*.cpp", recursive=True)}
    known = {n for t in tests.values() for n in re.findall(r"\bTEST\w*\(\s*(\w+)", t)} | stand
    code = {f.replace("\\", "/"): read(f) for ext in ("cpp", "h") for f in glob.glob("src/**/*." + ext, recursive=True)}
    stand_options = read("tests/difftest/hd_options.h")
    errors = []

    def found(name, among):
        base = name.rstrip("*")
        return any(n == base or (name.endswith("*") and n.startswith(base)) for n in among)

    matrix = {}
    for line in read("re/tasks/mods-option-matrix.md").splitlines():
        c = [x.strip() for x in line.split("|")]
        if len(c) > 8 and c[1].startswith("`"):
            matrix[c[1].strip("`")] = (c[3].split(), re.sub(r"\s*\+\d+$", "", c[6]))

    rows = []
    text = read("src/h3/mod/builtin_options.cpp")
    groups = {"SodSpRow": "SoD_SP", "SodSpColorRow": "SoD_SP", "HdRow": "HD"}
    seen = set()
    for m in re.finditer(r'(SodSpRow|SodSpColorRow|HdRow)\(\s*"(\w+)",\s*&\w+::(\w+)([^;]*);', text):
        key, field, rest = m.group(2), m.group(3), m.group(4)
        if key in seen:
            continue
        seen.add(key)
        strings = [s for s in re.findall(r'"([^"]*)"', rest) if " " in s or s[:1].isupper()]
        title = strings[0] if strings and not strings[0].startswith("H3") else ""
        if m.group(1) == "SodSpColorRow":
            title = next((s for s in strings if " " in s), key)
        readers = [f for f, t in code.items() if re.search(r"\b" + field + r"\b", t) and "builtin_options" not in f]
        if not readers:
            errors.append(f"{key}: nothing reads the field {field}")
        named = [f for f in readers if any(f.endswith(n) for n in matrix.get(key, ([], ""))[0])]
        readers = named or [f for f in readers if "mod_store" not in f and "net_rules" not in f] or readers
        readers.sort(key=lambda f: f.endswith("mod/options.h"))
        names = [t.strip(" `") for t in matrix.get(key, ([], ""))[1].split(",") if t.strip()]
        names = [n for n in names if re.match(r"^(Hd|Diff)", n)]
        names = [n.split(" ")[0] for n in names]
        for n in names:
            if not found(n, known):
                errors.append(f"{key}: no test {n}")
        own = [n for n in names if n.startswith("Hd") and found(n, stand)]
        switched = re.search(r"&[SH]::" + field + r"\b", stand_options) is not None
        diff = [n for n in names if n.startswith("Diff") and switched and found(n, stand)]
        state = "compared" if (own or diff) and key not in NOT_COMPARED else "own"
        if re.search(r"inDevelopment\s*=\s*true", rest):
            state = "development"
        proof = (own + diff)[:3] or names[:2]
        rows.append([groups[m.group(1)], title or key, "option `" + key + "`", state, readers[0] if readers else "-",
                     ", ".join(proof) or "-", NOT_COMPARED.get(key, "")])
    options = len(rows)

    for r in csv.DictReader(open("re/tasks/mods-state-functions.csv", encoding="utf-8"), delimiter="|"):
        if r["code"] != "-" and r["code"] not in code:
            errors.append(f"{r['what']}: no file {r['code']}")
        names = [t.strip() for t in r["tests"].split(",") if t.strip() != "-" and not t.strip().startswith("smoke:")]
        for n in names:
            if not found(n, known):
                errors.append(f"{r['what']}: no test {n}")
        if r["state"] == "compared" and not any(found(n, stand) for n in names):
            errors.append(f"{r['what']}: compared, but the stand has none of {names}")
        rows.append([r["mod"], r["what"], r["key"], r["state"], r["code"], r["tests"], r["note"]])

    if errors:
        print("\n".join(errors))
        sys.exit(1)

    count = {s: [sum(r[3] == s for r in rows[:options]), sum(r[3] == s for r in rows[options:])] for s, _ in STATES}
    out = [read("re/tasks/mods-state-head.md").rstrip(), "", "## The counts", "",
           "| State | Options | Functions without an option | Together |", "|---|---|---|---|"]
    for s, name in STATES:
        out.append(f"| {name} | {count[s][0]} | {count[s][1]} | {sum(count[s])} |")
    out.append(f"| all | {options} | {len(rows) - options} | {len(rows)} |")
    for s, name in reversed(STATES):
        part = [r for r in rows if r[3] == s]
        if not part:
            continue
        out += ["", "## " + name[:1].upper() + name[1:], "", "| Mod | What | Key or option | Code | Proof | Note |",
                "|---|---|---|---|---|---|"]
        for r in part:
            out.append("| " + " | ".join([r[0], r[1], r[2], r[4], r[5], r[6]]) + " |")
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    print({s: sum(v) for s, v in count.items()}, "options", options, "functions", len(rows) - options)


main()
