"""Fixed-count audit: every place in src/ that bakes in one of the original's engine limits.

Input for phase 4 of docs/architecture-plan.md (section 3.4 "model"): the classic storage keeps the exe's layouts (8
player records, 156 hero records, 48-entry town lists, a 144-cell map, 7 army slots, 21 battle stacks per side...),
while the rules should read the limits from a `Limits` object so the extended storage can change them. This script
finds the candidates and says for each whether it belongs to a classic record / format (must stay as it is) or to
logic (should read `Limits`).

A site is one code line (comments are ignored) matching a limit's pattern:
  named      a named constant of the limit (kPlayerCount, kHeroCount, kStacksPerSide...)
  literal    the bare number in a context that names the thing (`p < 8` with a player word on the line, `[156]`,
             `0x9c` with a hero word...)
  mask       a byte / bitset player mask (`bitset<8>`, `uint8_t ...mask/visited/alliance...`, `1 << player`)
  def        the constant's own definition

Placement (where the line sits):
  layout     inside a struct whose body documents exe offsets (`+0x..` comments, offsetof / sizeof asserts): a
             layout-true record of the classic storage - must stay
  codec      the map / save / campaign / network readers and writers: the original formats - must stay
  record     inside a plain struct (no offsets): model state with a fixed width - should become dynamic in the
             extended storage (or be split: classic record + facade)
  logic      inside a function: a loop bound, a check, a local array - should read `Limits`
  const      a namespace-scope constant definition - becomes a `Limits` field (classic value) or stays as the
             classic layout's constant
  ui         the same in src/h3/ui or src/app: screens built for the original counts (8 flags, 7 slots...) - follow
             `Limits` where a screen can grow, else stay classic-only

Output: re/audit/limits.csv (one row per site) and a per-module summary on stdout (`--summary` writes it as markdown
to the given file).

Usage:
  python -I tools/scripts/limits_audit.py [--root <repo>] [--out <csv>] [--summary <md>]
"""
import argparse
import csv
import os
import re
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from oor_sites import strip_code, scan_functions, module_of  # noqa: E402

def count_form(values, upper=()):
    """The literal used as a count: a bound (`< v`, `>= v`, `<= u`, `> u` for the last index u), an array size
    (`[v]`), a template argument (`, v>`), a stride (`* v`, `v *`). Equality is left out (ids, not counts)."""
    v = '|'.join(values)
    u = '|'.join(upper) if upper else None
    alts = [rf"(?<![<>=!])(<|>=)\s*({v})\b", rf"\[\s*({v})\s*\]", rf",\s*({v})\s*>", rf"(?<![+\-])\*\s*({v})\b",
            rf"\b({v})\s*\*(?!\s*\))"]
    if u:
        alts.append(rf"(?<![<>=!])(<=|>)\s*({u})\b")
    return '|'.join(alts)


LIMITS = [
    # (limit, Limits field, classic value, named regex, literal regex (count form), context regex for the literal)
    ('players', 'players', 8,
     r"\bk(Num|Max)?Players?(Count)?\b|\bkPlayerCount\b|\bkNumPlayers\b",
     count_form(['8'], ['7']),
     r"player|owner|colou?r|alliance|team|\bwho\b|\bp\s*(<|>)|\bpl\b|\bpos\b"),
    ('heroes', 'heroes', 156,
     r"\bkHeroCount\b|\bkNumHeroes\b",
     count_form(['156', '0x9c'], ['155', '0x9b']),
     r"hero"),
    ('town list per player / towns', 'townsPerPlayer', 48,
     r"\bkPlayerTownCapacity\b|\bkTownCount\b|\bkMaxTowns\b",
     count_form(['48', '0x30'], ['47', '0x2f']),
     r"town"),
    ('map size', 'maxMapSize', 144,
     r"\bkExtraLargeMapWidth\b|\bkMaxMapSize\b|\bkMapSizeMax\b",
     count_form(['144', '0x90'], ['143', '0x8f']),
     r"map|width|height|mapSize"),
    ('resources', 'resources', 7,
     r"\bkResourceCount\b",
     count_form(['7'], ['6']),
     r"resource|\bres\b|gold|cost"),
    ('army slots', 'armySlots', 7,
     r"\bkArmySlots?\b|\bkArmySize\b",
     count_form(['7'], ['6']),
     r"army|armies|slot|stack|types?\b|counts?\b|troop|garrison|creature|group"),
    ('battle stacks per side', 'stacksPerSide', 21,
     r"\bkStacksPerSide\b|\bkMaxStacks\b",
     count_form(['20', '21', '42', '0x15', '0x2a'], ['19', '0x13']),
     r"stack|side|army|redraw"),
    ('creature types', 'creatureTypes', 150,
     r"\bkCreatureCount\b|\bkCreatureNameLimit\b|\bkCreatureAnimationCount\b|\bkCreatureUpgradeCount\b",
     count_form(['150', '0x96'], ['149', '0x95']),
     r"creature|monster|type"),
    ('spells', 'spells', 70,
     r"\bkSpellCount\b|\bkHeroSpellCount\b|\bkSpellSlots\b",
     count_form(['70', '81', '0x46', '0x51'], ['69', '80']),
     r"spell"),
    ('artifacts', 'artifacts', 144,
     r"\bkArtifactCount\b|\bkCombinationArtifactCount\b",
     count_form(['144', '141', '0x90', '0x8d'], ['143', '140']),
     r"artifact|\bart\b"),
    ('artifact slots / backpack', 'artifactSlots', 19,
     r"\bkArtifactSlotCount\b|\bkBodySlots\b|\bkBackpackS(ize|lots)\b|\bkPrimaryArtifactSlots\b|"
     r"\bkArtifactPositionCount\b",
     count_form(['19', '64'], ['18', '63']),
     r"artifact|backpack|slot|worn"),
    ('secondary skills', 'secondarySkills', 28,
     r"\bkSecondarySkillCount\b|\bkMaxSecondarySkills\b",
     count_form(['28', '0x1c', '8'], ['27']),
     r"skill"),
    ('hero classes', 'heroClasses', 18,
     r"\bkHeroClassCount\b",
     count_form(['18', '0x12'], ['17']),
     r"class"),
    ('town types', 'townTypes', 9,
     r"\bkTownTypeCount\b|\bkWallTownCount\b",
     count_form(['9'], ['8']),
     r"town\w*type|faction|alignment|\btt\b|\.type\b.*town|town.*\.type\b"),
    ('buildings', 'buildings', 44,
     r"\bkBuildingCount\b|\bkBuildingMaskCount\b|\bkMapBuildingCount\b",
     count_form(['44', '41'], ['43', '40']),
     r"building"),
    ('object types', 'objectTypes', 232,
     r"\bkObjectTypeCount\b",
     count_form(['232', '0xe8'], ['231']),
     r"object"),
]
# a literal that matches several limits (7: army slots / resources; 8: players / skills) goes to the first whose
# context matches; the others are skipped on that line
EXCLUSIVE = True
MASK_RE = re.compile(r"\bbitset<\s*8\s*>|\buint8_t\s+\w*([pP]layer\w*[mM]ask|[vV]isitedBy|[vV]isitors|[pP]layers|"
                     r"[aA]llies|[oO]wners|[aA]lliance[sM]\w*|[sS]eenBy)\b|"
                     r"\b1u?\s*<<\s*\(?\s*(player|owner|p|pl|colou?r|who|cur|local)\w*\b")
CODEC_FILES = re.compile(r"src/h3/(save|campaign|net)/|src/h3/map/h3m_|_codec|_read\.|_write\.|serial")


def struct_layout_flags(lines, codes):
    """Per line: 'layout' / 'record' / '' for lines inside a struct/class body (outside member function bodies)."""
    out = [''] * len(lines)
    stack = []  # [kind, start, has_offsets]
    pending_type = False
    for i, code in enumerate(codes):
        s = code.strip()
        if re.match(r'^(template\s*<.*>\s*)?(struct|class|union)\s+\w+[^;(]*(\{|$)', s) and not s.endswith(';'):
            pending_type = True
        if stack and stack[-1][0] == 'type':
            out[i] = stack[-1]
        for ch in code:
            if ch == '{':
                if pending_type:
                    stack.append(['type', i, False])
                    pending_type = False
                else:
                    stack.append(['block', i, False])
            elif ch == '}' and stack:
                stack.pop()
        if stack and stack[-1][0] == 'type' and re.search(r'//.*\+0x[0-9a-fA-F]+|offsetof\(|0x[0-9a-fA-F]+:',
                                                          lines[i]):
            stack[-1][2] = True
    # resolve: a struct is a layout when any of its lines documents an offset
    res = [''] * len(lines)
    for i, v in enumerate(out):
        if v:
            res[i] = 'layout' if v[2] else 'record'
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', default=os.path.join(os.path.dirname(__file__), '..', '..'))
    ap.add_argument('--out', default=None)
    ap.add_argument('--summary', default=None)
    a = ap.parse_args()
    root = os.path.abspath(a.root)
    rows = []
    compiled = [(n, f, v, re.compile(nr), re.compile(lr), re.compile(cr, re.I)) for n, f, v, nr, lr, cr in LIMITS]
    for dp, _, fns in os.walk(os.path.join(root, 'src')):
        for fn in sorted(fns):
            if not fn.endswith(('.cpp', '.h', '.inc')):
                continue
            path = os.path.join(dp, fn)
            rel = os.path.relpath(path, root).replace('\\', '/')
            lines = open(path, encoding='utf-8', errors='replace').read().split('\n')
            codes = [strip_code(l) for l in lines]
            owner = scan_functions(lines)
            struct = struct_layout_flags(lines, codes)
            for i, code in enumerate(codes):
                if not code.strip():
                    continue
                found, taken = [], set()
                for name, field, value, nr, lr, cr in compiled:
                    if nr.search(code):
                        form = 'def' if re.search(r'\bconstexpr\s+\w+\s+(' + nr.pattern + r')\s*=', code) else 'named'
                        found.append((name, field, value, form))
                    elif cr.search(code):
                        spans = [m.span() for m in lr.finditer(code)]
                        if spans and not all(s in taken for s in spans):
                            taken.update(spans)
                            found.append((name, field, value, 'literal'))
                if MASK_RE.search(code) and not any(f[0] == 'players' for f in found):
                    found.append(('players', 'players', 8, 'mask'))
                elif MASK_RE.search(code):
                    found = [(n, f, v, 'mask' if n == 'players' and form != 'def' else form)
                             for n, f, v, form in found]
                for name, field, value, form in found:
                    fname = owner[i][0]
                    if CODEC_FILES.search(rel):
                        place = 'codec'
                    elif fname:
                        place = 'logic'
                    elif struct[i]:
                        place = struct[i]
                    else:
                        place = 'const'
                    if place in ('logic', 'const', 'record') and (rel.startswith('src/h3/ui/') or
                                                                   rel.startswith('src/app/')):
                        place = 'ui'
                    action = {
                        'layout': 'stay (classic record)',
                        'codec': 'stay (classic format)',
                        'record': 'facade + dynamic in extended storage',
                        'logic': 'read Limits',
                        'const': 'Limits field (classic value)' if form == 'def' else 'read Limits',
                        'ui': 'read Limits where the screen can grow; else classic-only',
                    }[place]
                    rows.append({
                        'module': module_of(rel), 'file': rel, 'line': i + 1, 'function': fname, 'limit': name,
                        'limits_field': 'Limits::' + field, 'classic': value, 'form': form, 'place': place,
                        'action': action, 'code': code.strip()[:160],
                    })
    out = a.out or os.path.join(root, 're', 'audit', 'limits.csv')
    fields = ['module', 'file', 'line', 'function', 'limit', 'limits_field', 'classic', 'form', 'place', 'action',
              'code']
    with open(out, 'w', encoding='utf-8', newline='') as f:
        w = csv.DictWriter(f, fieldnames=fields, lineterminator='\n')
        w.writeheader()
        w.writerows(rows)
    # summary: module x place, module x limit
    mods = defaultdict(lambda: defaultdict(int))
    lims = defaultdict(lambda: defaultdict(int))
    for r in rows:
        mods[r['module']][r['place']] += 1
        lims[r['module']][r['limit']] += 1
    places = ['layout', 'codec', 'record', 'const', 'logic', 'ui']
    md = ['| module | sites | ' + ' | '.join(places) + ' | top limits |', '|---|---:|' + '---:|' * len(places) + '---|']
    for m in sorted(mods, key=lambda m: -sum(mods[m].values())):
        top = ', '.join(f'{k} {v}' for k, v in sorted(lims[m].items(), key=lambda kv: -kv[1])[:4])
        md.append(f'| {m} | {sum(mods[m].values())} | ' + ' | '.join(str(mods[m].get(p, 0)) for p in places) +
                  f' | {top} |')
    tot = defaultdict(int)
    for r in rows:
        tot[r['place']] += 1
    md.append(f'| **all** | **{len(rows)}** | ' + ' | '.join(f'**{tot.get(p, 0)}**' for p in places) + ' | |')
    text = '\n'.join(md)
    if a.summary:
        open(a.summary, 'w', encoding='utf-8').write(text + '\n')
    print(f'{len(rows)} sites -> {out}')
    print(text)
    return 0


if __name__ == '__main__':
    sys.exit(main())
