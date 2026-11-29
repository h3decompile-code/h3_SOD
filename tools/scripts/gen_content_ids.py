"""Generate the content identifier enums: src/h3/content/ids.h and src/h3/content/ids_names.cpp.

Phase 2 of docs/architecture-plan.md (section 3.2 "content"): every game identifier (creature, spell, artifact, hero,
town type, building, object type, skill, terrain, resource, player colour...) gets an open `enum class X : int32_t`
whose values equal the original's numbers. "Open" means any int32 value is representable (static_cast), because maps
and saves carry out-of-range ids and the game must keep the original's behaviour for them; the named constants only
cover the original's rows.

Source of the names: the H3API constants (RoseKavalier, MIT; git-ignored copy in tools/h3api-src of the main
checkout), converted from UPPER_SNAKE to PascalCase, plus the fixes in RENAMES / EXTRA below (H3API spellings that
are wrong or ambiguous, building aliases per town). See re/notes/content-enums.md for the naming rules.

The output is checked in; the build does not need H3API. Usage:
  python -I tools/scripts/gen_content_ids.py [--h3api DIR] [--check]
--check compares instead of writing (exit 1 when the files are stale).
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT_H = ROOT / "src" / "h3" / "content" / "ids.h"
OUT_CPP = ROOT / "src" / "h3" / "content" / "ids_names.cpp"

# (enum, H3API file under include/h3api/H3Constants, H3API enum name, original table size, what it is).
ENUMS = [
    ("CreatureId", "H3CstCreatures.hpp", "eCreatures", 150,
     "creature type (crtraits.txt rows; army slots, map monsters, dwellings)"),
    ("SpellId", "H3CstSpells.hpp", "eSpell", 81,
     "spell (sptraits.txt: 0..9 adventure, 10..69 combat, 70..80 creature abilities)"),
    ("ArtifactId", "H3CstArtifact.hpp", "eArtifacts", 144, "artifact (artraits.txt rows)"),
    ("HeroId", "H3CstHeroes.hpp", "eHeroIdentity", 156,
     "hero (hotraits.txt rows; 156..162 are the campaign portraits of akHeroTraits)"),
    ("HeroClass", "H3CstHeroes.hpp", "eHeroClasses", 18, "hero class (hctraits.txt rows)"),
    ("SpecialtyType", "H3CstHeroes.hpp", "eHeroSpecialty", 8, "hero specialty kind (HeroSpecialty::type)"),
    ("TownType", "H3CstTowns.hpp", "eTownType", 9, "town type (faction)"),
    ("BuildingId", "H3CstTowns.hpp", "eBuildings", 44,
     "town building (the bit number in town::built / buildable; 0..43)"),
    ("ObjectType", "H3CstObjects.hpp", "eObjectTypes", 232, "adventure map object type (NewmapCell::type)"),
    ("SecondarySkill", "H3CstSkills.hpp", "eSecondary", 28, "secondary skill (sstraits.txt rows)"),
    ("SecondarySkillLevel", "H3CstSkills.hpp", "eSecSkillLevel", 4, "secondary skill mastery"),
    ("PrimarySkill", "H3CstSkills.hpp", "ePrimarySkills", 4, "primary skill"),
    ("Terrain", "H3CstTerrain.hpp", "eTerrainType", 10, "terrain type"),
    ("Resource", "H3CstResources.hpp", "eResource", 7, "resource"),
    ("PlayerColor", "H3CstPlayers.hpp", "ePlayerColors", 8, "player (colour index)"),
    ("MagicAnimation", "H3CstCombat.hpp", "eMagicAnimation", 83,
     "combat magic animation (the spell table's animation; combatManager::spellEffect's effect)"),
    ("BattleAction", "H3CstCombat.hpp", "eBattleAction", 13, "battle action (the combat command's type)"),
]

# H3API name -> our name, per enum (applied before the PascalCase conversion is checked).
RENAMES = {
    "BuildingId": {
        "VILAGE_HALL": "VillageHall", "WHARF": "Shipyard", "WHARF2": "Ship", "MARKET": "Marketplace",
        "SPEC17": "Special17", "SPEC21": "Special21", "SPEC22": "Special22", "SPEC23": "Special23",
        "HORDE1": "Horde1", "HORDE1U": "Horde1Upgraded", "HORDE2": "Horde2", "HORDE2U": "Horde2Upgraded",
        "DECOR27": "Decor27", "DECOR28": "Decor28", "DECOR29": "Decor29",
        "BRIMSTONECLOUDS": "BrimstoneClouds",
        **{f"MAGE_GUILD{i}": f"MageGuild{i}" for i in range(1, 6)},
        **{f"DWELL{i}": f"Dwelling{i}" for i in range(1, 8)},
        **{f"DWELL{i}U": f"Dwelling{i}Upgraded" for i in range(1, 8)},
    },
    "CreatureId": {"UNDEFINED": "None"},
    "SecondarySkillLevel": {"NONE": "None"},
    "MagicAnimation": {
        "DISRUPTIVERAY_RAY": "DisruptingRay", "DISRUPTIVERAY_BURST": "DisruptingRayBurst", "ICERAY_BURST": "IceBoltBurst",
        "FIREWALL_1": "FireWall1", "FIREWALL_2": "FireWall2", "FIREWALL_3": "FireWall3",
        "FORCEFIELD_2": "ForceField2", "FORCEFIELD_3": "ForceField3", "FROSTRING": "FrostRing",
        "DISPELFIREWALL_1": "DispelFireWall1", "DISPEL_FIREWALL_2": "DispelFireWall2",
        "DISPEL_FIREWALL_3": "DispelFireWall3", "DISPEL_FORCEFIELD_2": "DispelForceField2",
        "DISPEL_FORCEFIELD_3": "DispelForceField3", "MAGICCHANNEL_SUCK": "MagicChannelSuck",
        "MAGICCHANNEL_SPEW": "MagicChannelSpew", "MAGICBOLT_BURST": "MagicBoltBurst",
    },
    "ObjectType": {"NO_OBJ": "None", "BORDERGUARD": "BorderGuard", "RANDOM_DWELLING_LVL": "RandomDwellingLevel"},
}

# H3API values that are wrong (enum -> {H3API name: right value}).
VALUE_FIXES = {
    "HeroId": {"ORIS": 110},  # H3API has 100 (Oris is hotraits.txt's hero 110, a Battle Mage)
}

# Constants H3API lacks (enum -> [(name, value, comment)]).
EXTRA = {
    "ArtifactId": [
        ("MagicWand", 141, "unused rows of artraits.txt (H3API stops at 140; names as VCMI's)"),
        ("GoldTowerArrow", 142, ""),
        ("MonstersPower", 143, ""),
    ],
    "ObjectType": [
        ("Nothing", 0, "an empty cell (homm3-decomp's NOTHING; H3API names only -1)"),
    ],
    "BuildingId": [
        ("DungeonArtifactMerchant", 17, "H3API: 'same for Dungeon and Conflux'"),
        ("ConfluxArtifactMerchant", 17, ""),
    ],
}

# Original rows with no name anywhere (the Dreamcast enum leaves object type 1 unnamed too): IdName gives "".
UNNAMED = {"ObjectType": {1}}

# Building aliases sit in H3API's per-town sections (/* CASTLE */ ...): they get the town as a prefix, because the
# plain names collide (Castle the building 9 / the town type) and differ per town for the same number.
SECTIONED = {"BuildingId"}

ENTRY = re.compile(r"^\s*([A-Za-z_][A-Za-z0-9_]*)\s*(?:=\s*([^,/]+?))?\s*,?\s*(?://\s*(.*))?$")
SECTION = re.compile(r"^\s*/\*\s*([A-Za-z ]+?)\s*\*/\s*$")


def pascal(name: str) -> str:
    return "".join(p[:1].upper() + p[1:].lower() for p in name.split("_") if p)


def parse_enum(text: str, enum: str) -> list[tuple[str, int, str, str]]:
    """[(h3api name, value, section, comment)] of `enum <enum>` in text."""
    m = re.search(r"\benum\s+" + re.escape(enum) + r"\b[^{]*\{", text)
    if not m:
        raise SystemExit(f"enum {enum} not found")
    body = text[m.end():text.index("}", m.end())]
    body = re.sub(r"/\*\*.*?\*/", "", body, flags=re.S)  # multi-line doc comments (/** ... */) inside the body
    out, nxt, section, known = [], 0, "", {}
    for line in body.splitlines():
        s = SECTION.match(line)
        if s:
            section = s.group(1).strip()
            continue
        line_nc = re.sub(r"/\*.*?\*/", "", line)
        if not line_nc.strip() or line_nc.strip().startswith("//"):
            continue
        e = ENTRY.match(line_nc)
        if not e:
            raise SystemExit(f"{enum}: cannot parse {line!r}")
        name, val, comment = e.group(1), e.group(2), (e.group(3) or "").strip()
        if val is None:
            v = nxt
        else:
            val = val.strip()
            v = known[val] if val in known else int(val, 0)
        known[name] = v
        out.append((name, v, section, comment))
        nxt = v + 1
    return out


def build(h3api: Path) -> list[dict]:
    enums = []
    for name, fname, h3enum, count, what in ENUMS:
        text = (h3api / "include" / "h3api" / "H3Constants" / fname).read_text(encoding="utf-8", errors="replace")
        rows = []
        for h3name, v, section, comment in parse_enum(text, h3enum):
            v = VALUE_FIXES.get(name, {}).get(h3name, v)
            ours = RENAMES.get(name, {}).get(h3name) or pascal(h3name)
            if name in SECTIONED and section:
                ours = pascal(section.replace(" ", "_")) + ours
            rows.append((ours, v, comment))
        rows += EXTRA.get(name, [])
        if name not in SECTIONED:
            rows.sort(key=lambda r: r[1])  # stable: aliases keep H3API's order
        seen = {}
        for ours, v, _ in rows:
            if not re.match(r"^[A-Za-z_][A-Za-z0-9_]*$", ours):
                raise SystemExit(f"{name}: bad identifier {ours!r}")
            if ours in seen:
                raise SystemExit(f"{name}: duplicate name {ours} ({seen[ours]} and {v})")
            seen[ours] = v
        # Every original row must have a name (the names table needs one per value).
        values = {v for _, v, _ in rows}
        missing = [i for i in range(count) if i not in values and i not in UNNAMED.get(name, set())]
        if missing:
            raise SystemExit(f"{name}: no name for {missing[:10]}...")
        enums.append({"name": name, "count": count, "what": what, "rows": rows})
    return enums


HEADER = """\
#pragma once
// GENERATED by tools/scripts/gen_content_ids.py from the H3API constants - do not edit by hand; change the generator
// (its RENAMES / EXTRA tables) and rerun it. Naming rules and how modules convert: re/notes/content-enums.md.
//
// Content identifiers (docs/architecture-plan.md, 3.2). Each is an OPEN enum: the values equal the original's
// numbers (formats and saves keep them as they are), and any int32 is representable with FromRaw / static_cast,
// because maps and saves carry out-of-range ids whose behaviour must stay the original's. The named constants cover
// the original's rows; IdTraits<E>::kOriginalCount is the original table's size, InOriginalRange() the check.
#include <cstdint>
#include <string_view>
#include <type_traits>

namespace h3::content {

template <class E>
struct IdTraits;  // kOriginalCount, kTypeName

"""

FOOTER = """\
template <class E>
constexpr int32_t Raw(E id) {
    static_assert(std::is_enum_v<E>);
    return static_cast<int32_t>(id);
}
template <class E>
constexpr E FromRaw(int32_t value) {
    static_assert(std::is_enum_v<E>);
    return static_cast<E>(value);
}
// True inside the original table (0 .. kOriginalCount - 1); everything else is an out-of-range id that keeps the
// original's behaviour (the compat layer, phase 3), never clamped.
template <class E>
constexpr bool InOriginalRange(E id) {
    return Raw(id) >= 0 && Raw(id) < IdTraits<E>::kOriginalCount;
}

// The constant's name ("Archangel"), the first one when several share a value; empty for a value with no name.
"""


def render_h(enums: list[dict]) -> str:
    out = [HEADER]
    for e in enums:
        out.append(f"// {e['what']}; original rows 0..{e['count'] - 1}.\n")
        out.append(f"enum class {e['name']} : int32_t {{\n")
        for ours, v, comment in e["rows"]:
            c = f"  // {comment}" if comment else ""
            out.append(f"    {ours} = {v},{c}\n")
        out.append("};\n")
        out.append(f"template <>\nstruct IdTraits<{e['name']}> {{\n"
                   f"    static constexpr int32_t kOriginalCount = {e['count']};\n"
                   f"    static constexpr std::string_view kTypeName = \"{e['name']}\";\n}};\n\n")
    out.append(FOOTER)
    for e in enums:
        out.append(f"std::string_view IdName({e['name']} id);\n")
    out.append("\n}  // namespace h3::content\n")
    return "".join(out)


def render_cpp(enums: list[dict]) -> str:
    out = ["// GENERATED by tools/scripts/gen_content_ids.py - do not edit by hand.\n",
           "#include \"h3/content/ids.h\"\n\nnamespace h3::content {\n"]
    for e in enums:
        first = {}
        for ours, v, _ in e["rows"]:
            first.setdefault(v, ours)
        out.append(f"\nstd::string_view IdName({e['name']} id) {{\n    switch (Raw(id)) {{\n")
        for v in sorted(first):
            out.append(f"    case {v}: return \"{first[v]}\";\n")
        out.append("    default: return {};\n    }\n}\n")
    out.append("\n}  // namespace h3::content\n")
    return "".join(out)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--h3api", type=Path, default=None, help="H3API source (default: tools/h3api-src of the repo "
                    "or of the main checkout when run from a worktree)")
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    h3api = a.h3api
    if h3api is None:
        for cand in (ROOT / "tools" / "h3api-src", ROOT.parents[2] / "tools" / "h3api-src"):
            if (cand / "include").is_dir():
                h3api = cand
                break
    if h3api is None or not (h3api / "include").is_dir():
        print("H3API source not found (pass --h3api)", file=sys.stderr)
        return 2
    enums = build(h3api)
    files = {OUT_H: render_h(enums), OUT_CPP: render_cpp(enums)}
    stale = False
    for path, text in files.items():
        # read_text's universal newlines also turn the CRLF of a git checkout into "\n".
        old = path.read_text(encoding="utf-8") if path.exists() else None
        if old == text:
            continue
        stale = True
        if not a.check:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8", newline="\n")
            print(f"wrote {path.relative_to(ROOT)}")
    if a.check and stale:
        print("content ids are stale: rerun tools/scripts/gen_content_ids.py", file=sys.stderr)
        return 1
    for e in enums:
        print(f"{e['name']:20} {len(e['rows']):4} names, original rows {e['count']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
