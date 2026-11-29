# The combat module on content enums and named constants (phase 2, second slice)

2026-11-27. `src/h3/combat` and `src/h3/ui/combat` converted from numeric
literals to the `h3::content` enums, named flags and named limits, following `re/notes/content-enums.md` ("How
other modules convert"). **No behaviour change, proven by identical machine code** (below), plus h3_unit and the
sampled diff suite.

## What changed

- **Generator** (`tools/scripts/gen_content_ids.py`): three enums the battle needs, from H3API -
  `MagicAnimation` (eMagicAnimation 0..82: the spell table's animation, `SpellEffect`'s effect),
  `BattleAction` (eBattleAction 0..12: the combat command type, `nextAction`), `SpecialtyType` (eHeroSpecialty
  0..7: `HeroSpecialty::type`); renames for H3API's run-together names (`DISRUPTIVERAY_RAY` -> `DisruptingRay`,
  `FIREWALL_2` -> `FireWall2`, ...); the parser skips multi-line `/** */` comments inside an enum body.
- **`src/h3/combat/combat_ids.h`**: the content enums brought into `h3::combat` by using-declarations (`Raw` is
  found by ADL - a using-declaration of `Raw` hid the test stands' own `Raw<T>(va)`), `FromRaw`; the battle's
  fixed counts `kSides` (2), `kSideStacks` (20, the loops), `kHexRows` (11), `kHeroArmySlots` (7) next to
  battle_stack.h's `kStacksPerSide` (21), `kHexCount` (187), `kHexColumns` (17); `kSignedByteBias` (the skill
  tables' `[level + 128]`); `SpellSchool` bits; `SpecialTerrain` (BattleField::specialTerrain 0..9);
  `SiegeLevel`; `DrawbridgeState` (siegeKind 0 / 1 / 3); the gate hexes `kDrawbridgeHex` 96, `kGateHex` 95,
  `kFortressGateHex` 94; `kPercentMax`; `IsSpell(spell, id)`. battle_stack.h: `IsCreature(stack, id)`, its
  `kSpell...` duration indices derived from `SpellId`.
- **The module's files** (five groups worked in parallel, each proved on its own): creature, spell, artifact,
  hero, skill, mastery, primary skill, terrain, town, building, object type, specialty, magic animation and battle
  action literals -> enums (`switch (FromRaw<CreatureId>(type))` with the `default:` untouched; comparisons on the
  raw fields `type == Raw(CreatureId::Ballista)` / `IsCreature`); the local id tables (`kSp...`, `kGriffin`,
  `kEffect...`, `AbilitySpell`, turn.h's creature constants, ui/combat's ~60 id constants) now derive from the
  enums; bit flags named (`SpellTrait` and `CancelSpellKind` in spell_effects.h, `SpellInfoFlag` in
  ai_spell_value.h, the cell attribute bits, the combat-path cell fields in combat_path.h / ai_targets.h, the
  local flag copies in ui/combat switched to `combat::CreatureFlag`); per-side arrays sized by `kSides`,
  `kSides * kSideStacks`, `kHeroArmySlots`; siege's `WallTargetIndex`; text, sound, frame and hex codes whose
  meaning the code or the decompilation states got local `constexpr` names. Balance numbers stayed where they are
  (some got a local name; no table moved). Every function keeps its `// orig:` / address traceability.
- Comments corrected on the way (the code was right): hero 0x9b is Xeron (not Gelu), artifact 0x86 is the Power of
  the Dragon Father, 0x53 in spellCastWorkChance is the Recanter's Cloak, creature 0x85 is the Crystal Dragon.

## The proof: `tools/scripts/asm_equal.py`

Compiles each source file with the build's own command line twice - from a copy of `src/` at the commit before the
step (`git archive 70af8099 src`) and from the tree - and compares `dumpbin /disasm` of the two objects, normalised
for the anonymous-namespace hash, local label numbers and a parameter type that became a content enum (the same
int32); the unreferenced COMDAT copies of `Raw` / `FromRaw` / `IsCreature` / `IsSpell` are dropped. A changed
immediate is caught (checked by changing one constant: `cmp eax,14h` -> `15h`). Only cl.exe runs, so it can run
next to a build.

Result: **every TU of `src` that depends on a changed file (137: combat, ui/combat, adv, play, town, app, ...)
gives the same machine code.** Lessons for the next modules (all found by the check):
- `Raw(...)` is a constexpr function, but MSVC still counts its calls when deciding what to inline: in a big
  function (CastSpell, ChooseMeleeTarget, GroupMorale) inline `Raw(...)` calls changed the inlining / frame size.
  A `constexpr int32_t kX = Raw(Id::X);` constant is always safe; a helper taking the enum converts with
  `static_cast<int32_t>`.
- Re-reading a field through a helper (`IsCreature(t, ...)` instead of the local copy `tt == ...`) changes register
  allocation: keep the expression's shape, substitute only the literal.
- Files whose refusals record `__LINE__` (ui/combat's `Refuse(s)`, combat_bolts' `refusedAt`) must keep their line
  numbers: an added line changes the code (and a diff test's refusal line). They were edited in place.
- A bare enum constant returned into `std::optional<int32_t>` instantiates another constructor: write
  `int32_t(k...)`.

## Counts (`re/audit/literals_summary.md`, literal_audit.py)

| module | unnamed | id | bit | limit | balance | unclassified | named | limit rows |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| h3/combat before | 2488 | 811 | 118 | 141 | 566 | 705 | 1108 | 27 |
| h3/combat after | 942 | 125 | 20 | 63 | 337 | 250 | 887 | 7 |
| h3/ui/combat before | 1176 | 314 | 8 | 41 | 105 | 185 | 527 | 5 |
| h3/ui/combat after | 957 | 180 | 5 | 15 | 102 | 143 | 474 | 2 |

`named` went down too: the local id tables now derive from the enums (`kSpShield = Raw(SpellId::Shield)` has no
literal). Also in this branch: literal_audit.py counts a generated enum's own value-name definitions
(`case N: return "Name";` in a `// GENERATED by` file) as named - h3/content 877 -> 0, its own commit.

What is left in combat: exe addresses (88) and record layout offsets (57) by design; battle_stack.cpp's field
visitor offsets; balance numbers whose name was not certain; hex directions, stack `state` values, AI tuning
factors, cursor frames. ui/combat: mostly UI geometry (487) and colours.

## Open points (for a later step)

- Shared names now defined locally in several files: `kPrimarySkillCap` (99), the cell attribute bits (cast_spell,
  movement, combat_path, ui combat_screen), the tower hexes (0xfb / 0xfe / 0xff; human.h has them), the wall
  section indices and `kWallSections` (18), `kEffectDelay` (100), `kMoraleLuckLimit` (3), the creature flags not
  in `CreatureFlag` yet (flying 1<<1, catapult 1<<5, shoots-ray 1<<11, fireball 1<<20), map kinds (`mapKind`
  1 AB / 2 SoD), difficulty levels. Moving them into combat_ids.h / battle_stack.h is a rename across files, to be
  proved the same way.
- `townBuilt2` bits 21 / 22 in battle_start's town bonuses use the neutral `BuildingId::Special21 / Special22`: the
  code (and homm3-decomp) gives attack for 21 and defense for 22 in a Fortress, which looks swapped against the
  Glyphs of Fear / Blood Obelisk names - the behaviour is the original's, the naming of that mask is unclear.
- `mine.type` 6 / 4 read as `Resource::Gold` / `Crystal` (the mine's resource) in the battlefield terrain choice.
