# Content enums and ContentDb (phase 2, first slice)

Phase 2 of `docs/architecture-plan.md` (3.2 "content"), first slice: identifier enums, a `ContentDb` facade over the
existing tables, and one pilot module converted. No behaviour change.

## What was generated

`tools/scripts/gen_content_ids.py` writes two checked-in files:

- `src/h3/content/ids.h` - 14 open enums, `IdTraits<E>` (the original table size, the type name) and the helpers
  `Raw(id)`, `FromRaw<E>(int32)`, `InOriginalRange(id)`, `IdName(id)`;
- `src/h3/content/ids_names.cpp` - `IdName` per enum (the first name of each value; "" for an unnamed value).

| Enum | Names | Original rows | Notes |
|---|---|---|---|
| `CreatureId` | 151 | 150 | `None = -1` |
| `SpellId` | 82 | 81 | 0..9 adventure, 10..69 combat, 70..80 creature abilities; `None = -1` |
| `ArtifactId` | 145 | 144 | 141..143 (`MagicWand`, `GoldTowerArrow`, `MonstersPower`, unused rows) added |
| `HeroId` | 165 | 156 | 156..162 the campaign portraits of akHeroTraits |
| `HeroClass` | 18 | 18 | |
| `TownType` | 10 | 9 | `Neutral = -1` |
| `BuildingId` | 73 | 44 | generic names 0..43 plus per-town aliases (`CastleLighthouse = 17`, ...) |
| `ObjectType` | 232 | 232 | `None = -1`, `Nothing = 0`; type 1 has no name anywhere (H3API, the Dreamcast enum) |
| `SecondarySkill` | 29 | 28 | `None = -1` |
| `SecondarySkillLevel` | 4 | 4 | |
| `PrimarySkill` | 4 | 4 | |
| `Terrain` | 10 | 10 | |
| `Resource` | 9 | 7 | campaign bonus values `WoodAndOre = -3`, `AllSpecial = -2` |
| `PlayerColor` | 8 | 8 | |
| `MagicAnimation` | 83 | 83 | added by the combat conversion (`re/notes/enums-combat.md`): H3API eMagicAnimation |
| `BattleAction` | 13 | 13 | added by the combat conversion: H3API eBattleAction |
| `SpecialtyType` | 8 | 8 | added by the combat conversion: H3API eHeroSpecialty |

Source of the names: H3API's `H3Constants/*.hpp` (MIT; the git-ignored copy in `tools/h3api-src` of the main checkout;
the script finds it from a worktree too, or `--h3api DIR`). The build does not need H3API: the output is checked in.
`--check` reports stale files (exit 1). Fixes over H3API live in the script's tables:
- `VALUE_FIXES`: H3API's `ORIS = 100` (a typo; Oris is hero 110).
- `RENAMES`: H3API spellings and ambiguous names (`VILAGE_HALL`, `WHARF` -> `Shipyard`, `WHARF2` -> `Ship` (the boat
  the shipyard builds, building 20), `DWELL1U` -> `Dwelling1Upgraded`, `NO_OBJ` -> `None`, `UNDEFINED` -> `None`...).
- `EXTRA`: names H3API lacks (artifacts 141..143, `ObjectType::Nothing`, the Dungeon / Conflux artifact merchants).
- `UNNAMED`: original rows with no name in any source (object type 1).
The script fails when an original row 0..count-1 has no name, when two constants of one enum share a name, or on an
entry it cannot parse - so a new H3API version cannot silently drop a name.

`docs/glossary.md` (phase 1) did not exist on master when this started; the naming rules below are this slice's own and
should move into the glossary when it lands.

## Naming rules

1. One `enum class <Thing>Id : int32_t` (or the plain domain noun where "Id" adds nothing: `TownType`, `HeroClass`,
   `ObjectType`, `Terrain`, `Resource`, `PlayerColor`, `PrimarySkill`, `SecondarySkill`) per identifier domain, in
   namespace `h3::content`. Values are the original's numbers - never renumbered, because maps and saves store them.
2. Constants are PascalCase from the game's English names (H3API's UPPER_SNAKE converted), e.g. `ArrowTower`,
   `TitansLightningBolt`, `ArmageddonsBlade`. Numbers stay in a name only where the game has no better one
   (`MageGuild1..5`, `Dwelling1..7`, `Special17/21/22/23`, `Decor27..29`).
3. The "no id" sentinel is `None = -1` where the original uses -1.
4. Aliases share a value: per-town building names carry the town as prefix (`StrongholdFreelancersGuild = 21`), so the
   generic name (`Special21`) and the town's name both work and never collide with other enums' names (`Castle` the
   building vs `TownType::Castle`). `IdName` returns the first (generic) name.
5. Open range: any int32 converts in and out (`FromRaw`, `Raw`); `InOriginalRange` says whether a row of the original
   table exists. Code never clamps an id to the named range - an out-of-range id follows the original's behaviour
   (today's per-site code, phase 3's compat layer).
6. Counts are `IdTraits<E>::kOriginalCount` (the original table size); they are not engine limits for the extended
   storage (phase 4's `Limits` decides those).

## ContentDb

`src/h3/content/content_db.{h,cpp}`: a non-owning facade over `game::GameDatabase` (+ optional `game::HeroTables`).
- In-table lookups by id: `Creature`, `Spell`, `Artifact`, `Hero`, `Class`, `Skill`, `Object` return a pointer into
  the loaded table or nullptr (not loaded / outside the table); `BuildingCost` defers to `game::BuildCost`.
- Out-of-range paths, each deferring to today's code with no change: `CreatureAsRead` (`game::CreatureInfoAt`, the
  exe's rows past / before the table; refused without `HeroTables`), `SpellWord` / `SpellCost` (`game::SpellWord`,
  `SpellCostAt`), `Specialty` (the table, then the rows 156..255 past it from `ExtendSpecialtiesPastTable`, appended
  or in `heroSpecialtiesPast`), `HeroPortrait` (`game::HeroPortraitName`, 163 rows).
- The tables did not move. `h3_unit` `ContentIds_*` / `ContentDb_Lookups` check the values, the open range and the
  lookups.

## The pilot: `src/h3/town/town_rules.cpp`

Town rules (hasCapitol, canEverBuild, the hall's setup, upgraded dwelling ids, destroyExtraCapitol, updateShipyard):
small, and almost all its numbers were building / town-type / object-type ids. Converted:
- the file's 21 named int constants (`kShipyard = 6`, `kExtra0 = 21`, `kStronghold = 6`, `kBoatObject = 8`...) ->
  `BuildingId` / `TownType` / `ObjectType`;
- the hall table (`g_townSpecStructScreen`, 9 x 18 bytes) -> `BuildingId` entries, one commented row per town;
- `switch (type)` with `case 0..8` -> `switch (TownType)`; `Included(t, 39)` -> `Included(t, B::Dwelling3Upgraded)`;
  the mage-guild chain, `UpgradedDwellingId`'s 18/19/24/25/+7.
The public interface keeps `int32_t` building ids (callers pass any int from a map); `Built` / `Included` /
`BuildingBit` have enum overloads inside the file. Proof of no behaviour change: `Diff_TownRules` (hall setup for every
town type and building state, canEverBuild for all 64 bits, updateShipyard, destroyExtraCapitol, upgradedDwelling over
ids -1..64) and the sampled suite.

### Counts (literal audit)

`tools/scripts/literal_audit.py` is phase 1's (not on master yet); it was run read-only from that session's working copy
on this branch before and after. `src/h3/town/town_rules.cpp`:

| | before | after |
|---|---|---|
| unnamed literals (ratchet count) | 52 | 22 |
| of them `identifier` | 33 | 1 |
| named literals in the file (constants, the hall table) | 183 | 13 |

The 13 named left are the hall's slot counts per town (`kHallSlotCount`, a count, not ids) and the table width. The
22 unnamed left: 13 hall slot indices (`put(14, ...)`: positions in the hall, not ids), the frame numbers 2 / 3, the
64-bit building mask width, the boat cell sentinel `0xff`, the 7-resource loops (phase 4 `Limits`), a bit flag
(`0x1000`, the cell's flag) and the `x ? 2 : 3` frame choice that the audit's heuristic calls `identifier`.

## How other modules convert

1. `#include "h3/content/ids.h"`; in a .cpp, `using B = content::BuildingId;` (or the enum you need) keeps lines short.
2. Replace a literal id with the named constant. Comparisons with a raw field stay explicit: `cell.objectType ==
   Raw(ObjectType::Boat)` - the records keep their raw layout (classic storage) until phase 4's facade.
3. Switches over a domain: `switch (content::FromRaw<TownType>(type))` with a `default:` that keeps today's handling of
   other values (out-of-range ids must behave as before - never add a range check that was not there).
4. Local tables of ids (hall slots, creature lists) become arrays of the enum; arithmetic over ids gets a named step
   (`kDwellingUpgradeStep = Raw(Dwelling1Upgraded) - Raw(Dwelling1)`).
5. Keep public signatures on `int32_t` until the module's typed facade (phase 4/5); add enum overloads locally.
6. Lookups into the tables go through `ContentDb` where the module already has a `GameDatabase`; the out-of-range
   behaviour stays the deferred function's.
7. Prove with the module's diff tests + the sampled suite, record the literal audit counts before / after.
8. A new id name (H3API lacks it) goes into the generator's `EXTRA` / `RENAMES`, never by hand into `ids.h`.
