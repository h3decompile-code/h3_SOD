# Compat catalogue: out-of-range sites and fixed limits (input for phases 3 and 4)

2026-11-27, round `adoring-raman`. A survey; no behaviour change in `src/`.
Plan: `docs/architecture-plan.md` 3.3 "compat" (one out-of-range layer + `compat/quirks.csv`) and 3.4 "model"
(classic layout-true storage and an extended dynamic storage behind one facade; `Limits` as data).

Outputs:

| File | What | Made by |
|---|---|---|
| `re/audit/quirks.csv` | 499 out-of-range sites in `src/`: our function, the original, the table and index, what the original does, what ours does, the tests, the proposed rule for the extended storage. 68 rows reviewed by hand (the central helpers, the crash markers, the saved current player), the rest classified from the code and its comments (`status` auto) | `tools/scripts/oor_sites.py` |
| `re/audit/limits.csv` | 1759 sites that bake in an engine limit (8 players, 156 heroes, 48 towns per player, 144 map size, 7 army slots, 21 stacks per side, creature / spell / artifact / skill / class / town-type / building / object / resource counts, artifact slots and backpack, byte player masks): placement (classic layout / codec / plain record / constant / logic / UI) and the action | `tools/scripts/limits_audit.py` |

Recheck after a change: `python -I tools/scripts/oor_sites.py --check` lists sites that are new (not catalogued) or
gone; `python -I tools/scripts/oor_sites.py` regenerates the catalogue and keeps the curated columns of every
`reviewed` row (a reviewed row whose key vanished is printed for a re-review). `limits_audit.py` is regenerated as a
whole (it has no curated columns yet).

## 1. What the survey found

### 1.1 Out-of-range sites (quirks.csv)

Kinds: `model` 20 (a helper's definition: where a read past a table is modelled), `helper` 130 (calls of those
helpers), `guard` 100 (a range check whose branch refuses), `refusal` 151 (a refusal whose comment names an
out-of-range value), `fault` 13 (crash markers), `note` 85 (documented reads whose port is plain table access, e.g. a
signed-char index into a 256-entry window, or the comment above a declaration).

What the original does (`original_does`; several joined with `+`): static exe bytes 169, static or unknown memory
(`static+heap`, the helpers' usual split) 65, records laid over (`overlaid`, game-object arrays: players, heroes,
towns) 52, faults 34, static / unknown / fault by pointer (`static+heap+faults`, the OorRead model) 34, the next fields
of the same table (`adjacent`, `static+adjacent+heap`: spell masteries past 0..3, keymaster colours) 32, unknown
memory only 14, a constant result 11, not classified (`?`, rule `review`) 59.

What ours does: refuses 253, emulates 127, emulates and refuses the unknown-memory part 106, crash marker 13.

Proposed rule for the extended storage: `static-exe-byte` 305, `refuse-past-limit` 65, `refuse` 50, `constant` 11,
`defined-value` 9, `review` 59.

| module | sites | static-exe-byte | refuse-past-limit | defined-value | constant | refuse | review |
|---|---:|---:|---:|---:|---:|---:|---:|
| combat | 147 | 118 | 9 | 0 | 3 | 2 | 15 |
| ui/screens | 88 | 32 | 10 | 0 | 1 | 27 | 18 |
| adv | 87 | 47 | 15 | 9 | 3 | 6 | 7 |
| game | 45 | 42 | 3 | 0 | 0 | 0 | 0 |
| map | 28 | 12 | 10 | 0 | 1 | 2 | 3 |
| ui/combat | 28 | 18 | 1 | 0 | 2 | 1 | 6 |
| ui/menu | 26 | 11 | 2 | 0 | 1 | 6 | 6 |
| town | 17 | 8 | 7 | 0 | 0 | 1 | 1 |
| app, campaign, play, ui/advmap, av | 33 | 17 | 8 | 0 | 0 | 5 | 3 |

Tests: 473 rows name diff tests; 339 by the function (TEST blocks naming our function or the original's), 134 only
by the test files that include the module's header (`tests_by` include: weaker), 26 none.

Not in the catalogue: the other ~1500 `kNotReproduced` / `Refuse` uses (dialogs whose answer is not modelled, network,
callers passing a callee's refusal on, file errors). The scanner counts a passing-on refusal (`if (!r) return
Refuse("")`) only when the comment right above it names the out-of-range value.

### 1.2 The mechanisms in use today (the `model` rows)

| Mechanism | Where | Table / index | Original | Ours |
|---|---|---|---|---|
| `game::CreatureRowAt` (+ `CreatureRowI32`, `CreatureInfoAt`, `CreatureLevelAt`), `combat::CreatureStatsAt` | `game/hero_level.cpp`, `combat/battle_stack.cpp` | akCreatureTypeTraits[type], type from army slots / map subtypes | windows after (150..181) and before (-8..-1) the table, advmgr's DEF-name tables (-596), the .data block 555..603, read-only sections; writable / unmapped memory elsewhere | emulates from `HeroTables::creatureWindow*` / `exe`; nullptr / nullopt (refused) for unknown memory |
| `game::SpellWord` (+ `SpellCostAt`, `SpellEffectAt`, `SpellAiValueAt`) | `game/spells.*` | pH3Spell[spell] + offset, mastery past 0..3 | the record's next fields, next records, exe data around the table; text fields are heap pointers | emulates; nullopt for heap words |
| 256-entry `[x + 128]` windows (`MasteryAt`, `scouting`, `estates`, `mysticism`, `townNativeTerrain`, ...) and `*Before[]` rows | `game/hero_level.h`, `combat/battle_stack.h`, `game/hero_state.h` | signed-char indexes (levels, masteries, town types) | static exe bytes around the table | emulates for -128..127, refuses further out |
| `game::ExtendSpecialtiesPastTable` | `game/heroes.cpp` | g_heroSpecificAbilities[hero id], ids 156..255 (save byte) | 156..164 hero.cpp .data; 165..255 laid over akHeroTraits 0..39 as loaded (HOTRAITS counts; name = heap pointer) | 256-row table; heap dwords flagged `kUnknownSpecialtyDword` |
| `adv::KeymasterBytePtr` / `KeymasterByte` | `adv/visit_state.h` | game+0x4e364 + colour (map subtype) | 8..23 read/write the game object's next fields (cartographer masks, cartographers, padding); 20 uncertain; 24.. heap pointers | emulates 0..19, 21..23; refuses 20 and the rest |
| `town::DeathCreatureAt` | `town/transformer.cpp` | g_deathCreature[type] (145 entries) | .rdata past the table | emulates; nullopt for unknown memory |
| `combat::OorRead`, `GogAddress`, `LoadOorSiegeRows`, `HeroSpriteRead` | `combat/battle_start.*` | town type outside 0..8 (siege rows), hero class outside 0..17 (battle sprites) | Runs (static never-written region), Faults (pointer < 0x10000 or >= 0x80000000), Unknown | Runs emulated, Unknown refused, Faults -> `originalFaults`; GOG addresses only |
| `ui::PastTableVideo` | `ui/menu/map_text_play.cpp` | video table past its end | static bytes / run-time writes | emulates the static part |
| `ui::RouteArrayPtr` | `ui/advmap/adv_cells.cpp` | route array past its end (heap) | heap | nullptr (refused) |
| crash markers: `ScreenWorld::Crash`, `StartResult::originalFaults`, `town::kOriginalFaults` | `ui/screens/screen.h`, `combat/battle_start.h`, `town/market.*` | town type outside 0..8 in the town screen, siege / sprite Faults, the guild's divide by zero | faults | refused + `crashed`; the diff tests skip the image |
| `App::LoadGame` current-player guard | `app/new_game.cpp` | m_players[cur], cur = SavedGameHeader::m_currentPlayer | player records laid over the game object (8 over m_towns, 9..515 over the heroes, -1..-372 over the world map); single player faults, hot seat partly runs | refuses outside 0..7 (a known divergence for hot seat) |

Everything else is per function: an inline range check that refuses (`guard`), or plain indexing documented as the
original's (`note`). The same check is written many times (e.g. `owner < 0 || owner >= 8 / kPlayerCount` 34 times in
`src/`, 24 of them in `adv`), each with its own refusal text.

### 1.3 Fixed limits (limits.csv)

| module | sites | layout | codec | record | const | logic | ui | top limits |
|---|---:|---:|---:|---:|---:|---:|---:|---|
| adv | 448 | 29 | 0 | 4 | 12 | 403 | 0 | players 206, resources 58, army slots 53, artifact slots / backpack 25 |
| game | 235 | 19 | 0 | 15 | 29 | 172 | 0 | players 37, artifact slots / backpack 34, town types 31, artifacts 24 |
| map | 234 | 21 | 99 | 3 | 14 | 97 | 0 | players 80, heroes 37, artifacts 23, spells 18 |
| combat | 195 | 12 | 0 | 4 | 5 | 174 | 0 | battle stacks per side 121, spells 27, army slots 15, players 12 |
| ui/screens | 127 | 7 | 0 | 0 | 0 | 0 | 120 | army slots 46, artifact slots / backpack 22, players 13, resources 12 |
| ui/menu | 95 | 7 | 0 | 0 | 0 | 0 | 88 | players 88 |
| play | 72 | 2 | 0 | 3 | 0 | 67 | 0 | players 48, buildings 10, resources 5, town types 4 |
| town | 65 | 5 | 0 | 2 | 4 | 54 | 0 | resources 24, players 14, town types 10, army slots 9 |
| app | 55 | 0 | 0 | 0 | 0 | 0 | 55 | players 48 |
| campaign | 55 | 0 | 55 | 0 | 0 | 0 | 0 | players 22, artifact slots / backpack 13, heroes 10 |
| ui/advmap | 51 | 4 | 0 | 0 | 0 | 0 | 47 | players 34, hero classes 9 |
| ui/combat | 38 | 2 | 0 | 0 | 0 | 0 | 36 | battle stacks per side 33 |
| rmg | 33 | 8 | 0 | 1 | 2 | 22 | 0 | players 14 |
| net | 32 | 0 | 32 | 0 | 0 | 0 | 0 | players 29 |
| save | 20 | 0 | 20 | 0 | 0 | 0 | 0 | players 8 |
| res, core, mod | 4 | 0 | 0 | 0 | 1 | 3 | 0 | |
| **all** | **1759** | **116** | **206** | **32** | **67** | **992** | **346** | |

By limit: players 658 (logic 338, UI 175, codec 84, layout 51), army slots 161, battle stacks per side 154 (118 in
combat logic: `side * 20 + i`, `< 20`, `std::array<..., 20>`), resources 135, artifact slots / backpack 108, spells
87, town types 87, heroes 86, artifacts 64, buildings 59, secondary skills 57, hero classes 35, town lists 34, object
types 20, creature types 12, map size 2. Creature types and the map size are almost free already: the logic uses
`creatures.size()` and the map's own width; the creature count lives in the tables.

Placement means: `layout` and `codec` stay (classic records and formats); `record` (plain structs with a fixed width,
e.g. `std::array<AiPlayerState, 8>`) become dynamic in the extended storage; `logic` and `const` read `Limits`; `ui`
follows `Limits` only where a screen can grow (else the screen is classic-only and an extended game needs a new one).
The `layout` count is low because many records assert their offsets outside the struct (`static_assert` after it) or
in the `kGame*` offset constants: the classifier counts such a struct as `record`; fix by hand when the module moves.

## 2. Rules for the extended storage (the `rule` column)

| Rule | Meaning in the extended storage | Classic storage |
|---|---|---|
| `static-exe-byte` | the original read static bytes of the exe: the compat layer serves the same bytes from the exe snapshot (content cache), relative to the **original** table (open question 4) | unchanged |
| `constant` | the original's result is fixed (a NULL getPlayer, -1, an empty string): the same constant | unchanged |
| `defined-value` | the original reads neighbouring game state that the extended storage does not have (keymaster colours 8..23): a defined value (read: "not visited" / 0; write: dropped), documented per site | unchanged (overlay emulated) |
| `refuse-past-limit` | an index into a game-object array (players, heroes, towns, town types): valid up to `Limits`, past it refused (no neighbours to read); the classic storage keeps the overlay where it is modelled | as today |
| `refuse` | the original reads the heap or faults: refused (or reported as the original's crash) in both storages | as today |
| `review` | not classified from the code: decide when the module moves | - |

## 3. Proposed API

### 3.1 compat (phase 3)

```cpp
namespace h3::compat {

// What the original's read at an address outside a table gives (today's combat::OorRead).
enum class Outcome : uint8_t { Value, Unknown, Fault };
template <class T> struct Read {
    Outcome outcome = Outcome::Unknown;
    T value{};  // meaningful for Outcome::Value only
    explicit operator bool() const { return outcome == Outcome::Value; }
};

// One catalogue row; generated as an enum from compat/quirks.csv (QuirkId::CreatureRowPastTable, ...).
enum class QuirkId : uint16_t;

// The exe image as the original process sees it: only the regions no code writes at run time.
class Image {
public:
    Image(const res::ExeImage& exe, Build build);              // GOG reference; RUS / ENG through gog_map
    Outcome Classify(uint32_t va) const;                         // today's GogAddress
    Read<uint8_t>  U8(uint32_t va) const;
    Read<int32_t>  I32(uint32_t va) const;
    Read<uint32_t> U32(uint32_t va) const;
    Read<std::string_view> CString(uint32_t va) const;           // a string pointer field's target
    std::span<const uint8_t> Static(uint32_t va, size_t n) const;  // empty unless all n bytes are static
};

// The exe's tables with their out-of-range neighbourhood. In-range rows come from ContentDb (phase 2, mods overlay
// them); past the original table the Image answers.
enum class Table : uint16_t { CreatureTraits, SpellTraits, HeroSpecialties, HeroTraits, HeroClassTraits,
                              DeathCreature, ExperienceLadder, CombatHeroSprites, SiegeRows, /* ... */ };
enum class Window : uint16_t { Scouting, Estates, Mysticism, ArcheryValue, FirstAidValue, BerserkRadius,
                               ChainStrikes, TownNativeTerrain, MasteryMoveCost, /* ... */ };
class Tables {
public:
    Read<std::span<const uint8_t>> Row(Table t, int64_t index) const;           // CreatureRowAt
    Read<int32_t> I32(Table t, int64_t index, int64_t offset) const;           // CreatureRowI32, SpellWord
    Read<uint32_t> Pointer(Table t, int64_t index, int64_t offset) const;      // + Image::Classify of the target
    Read<int32_t> At(Window w, int32_t index) const;                           // MasteryAt / [x + 128]
};

// Game-object overlays (classic storage only): an index past a game-object array reads the next fields.
class Overlay {
public:
    explicit Overlay(model::ClassicGame& g);
    uint8_t* KeymasterByte(int32_t colour);       // KeymasterBytePtr
    // later: PlayerRecord(int32_t index) for the saved current player outside 0..7 (hot seat)
};

// One reporting path for "not reproduced" and "the original crashes here".
// (C++20, phase 1: std::source_location replaces the __LINE__ arguments.)
struct Verdict { bool refused = false; bool originalFaults = false; QuirkId id{}; std::source_location where; };
[[nodiscard]] Verdict Refuse(QuirkId id, std::source_location where = std::source_location::current());
[[nodiscard]] Verdict Fault(QuirkId id, std::source_location where = std::source_location::current());
// Refuse: today's Refuse / kNotReproduced / nullopt; Fault: today's Crash / originalFaults / kOriginalFaults.

// The extended storage's answer for a site (the `rule` column).
enum class Rule : uint8_t { StaticExeByte, Constant, DefinedValue, RefusePastLimit, Refuse };
Rule RuleOf(QuirkId id);

}  // namespace h3::compat
```

The existing helpers stay as thin wrappers over this API during the move (one commit per helper, diff tests green),
then the callers switch module by module.

### 3.2 Limits and player sets (phase 4)

```cpp
namespace h3::model {

struct Limits {
    int32_t players = 8;            // m_players, player masks
    int32_t heroes = 156;           // hero records (a save's byte id reaches 255: compat)
    int32_t townsPerPlayer = 48;    // playerData's town list
    int32_t maxMapSize = 144;
    int32_t armySlots = 7;
    int32_t stacksPerSide = 21;     // combatManager's records per side (much logic loops over 20)
    int32_t creatureTypes = 150, spells = 70, combatSpells = 81, artifacts = 144, secondarySkills = 28;
    int32_t heroClasses = 18, townTypes = 9, buildings = 44, objectTypes = 232, resources = 7;
    int32_t artifactSlots = 19, backpack = 64, keymasterColours = 8;

    static const Limits& Classic();
    bool FitsClassic() const;       // every count <= the classic one: the classic storage (and format) is used
};

// Replaces uint8_t player masks and bitset<8> in logic; the classic records keep their bytes.
class PlayerSet {
public:
    explicit PlayerSet(int32_t players);
    bool Has(PlayerId p) const;
    void Set(PlayerId p, bool on = true);
    uint8_t ToClassicByte() const;                  // asserts FitsClassic
    static PlayerSet FromClassicByte(uint8_t bits);
};

// Iteration instead of `for (int p = 0; p < 8; ++p)`: game.Players(), game.Heroes(), army.Slots(),
// battle.Stacks(side). combat::StackRef {side, index} exists already (battle.h, ai_targets.h encodes it with
// kStacksPerSide); the flat `side * 20 + i` arrays (redraw, vanish, massSpellTarget, ...) move to it.

}  // namespace h3::model
```

The rules get `const Limits&` through the contexts they already take (`CombatContext`, the visit / AI worlds); no
global.

## 4. Order of the moves

Phase 3 (compat), each step behaviour-preserving with the sampled suite, the full suite per finished module:

1. **The layer itself**: `compat::Image` (from `GogAddress` + `LoadOorSiegeRows`), `compat::Tables` (from
   `CreatureRowAt` family, `SpellWord` family, the `[x + 128]` windows, `DeathCreatureAt`,
   `ExtendSpecialtiesPastTable`), `compat::Refuse` / `Fault` (from `ScreenWorld::Crash`, `originalFaults`,
   `kOriginalFaults`). Old names become wrappers. `QuirkId` generated from `quirks.csv` (the 20 `model` rows first).
2. **game** (45 sites, all `static-exe-byte` or `refuse-past-limit`, no `review`): the easiest proof.
3. **combat** (147 + ui/combat 28): mostly `CreatureStatsAt` callers and mastery windows; 15 `review` rows.
4. **adv** (87): creature rows, keymaster overlay (the only `defined-value` sites), player guards.
5. **town, map, play, campaign, av** (61).
6. **ui/screens, ui/menu, ui/advmap** (120): the most refusals and `review` rows; last because phase 8 reworks
   the screens anyway.

Phase 4 (Limits): `Limits` + `PlayerSet` first (no callers), then

1. **combat** stacks per side (121 logic sites in one module, one pattern): the existing `StackRef` and
   `battle.Stacks(side)` instead of `side * 20 + i` and `< 20`.
2. **play** and **adv** players (48 + 206): `game.Players()`, `PlayerSet` for masks.
3. **game, town, rmg** (the remaining logic: town types, artifact slots, resources).
4. **ui** last (346 sites), together with phase 8; the classic screens stay classic-only.
5. `layout` / `codec` rows never move; their constants become `Limits::Classic()` values or stay as layout constants
   next to the record.

The first proof of the extended storage (the plan's 12-player test mod) needs only steps 1-2 of phase 4 plus the
player records in the extended storage.

## 5. Open questions (with a recommendation)

1. **Plan question 4: out-of-range ids with mod-extended tables.** Recommendation: "past the table" is measured
   against the **original** table. Ids `0..N_orig-1` are the original rows (mods may overlay them), ids a mod adds are
   valid rows, and any other id behaves as in the original at that same id (static exe bytes, unknown memory, fault).
   A mod row therefore shadows the original's out-of-range behaviour at its id; maps that use such ids (hacked
   armies with types 150..181, 555, -596, hero ids 156..255) change only when that mod is active, and the lobby says so.
   Measuring past the *extended* table would give the bytes no meaning (they would no longer be the original's).
   Corollary: mods should allocate new ids outside the ranges the catalogue shows in use (e.g. creatures 150..181 and
   555..603, heroes 156..255), or accept the shadowing knowingly.
2. **Game-object indices past `Limits` in the extended storage** (players, heroes, towns): refuse, since there are no
   neighbouring records (`refuse-past-limit`). Recommendation: yes; the classic storage keeps the overlays.
3. **Keymaster colours 8..23** (`defined-value`, 9 sites): in an extended game the colour aliases nothing.
   Recommendation: read 0 (not visited), drop the write, log once.
4. **The saved current player outside 0..7 in a hot seat** (refused today, a known divergence): the model needs the
   whole game object as one overlay. Recommendation: keep the refusal in the mod version; reopen only if a real save
   needs it.
5. **RUS / ENG builds**: the OorRead rows and the creature windows are GOG addresses (RUS partly). Recommendation:
   `compat::Image` keeps GOG as the reference and translates through `gog_map`, RUS later with the Russian build.
6. **59 `review` rows and 134 include-only test links**: classify when the module moves (step 4 of phase 3); the
   scanner's heuristics (keywords in the comment window) are a start, not a verdict.
7. **UI under larger limits** (8 flags in the lobby, 7 army slots, 21 stacks on screen): recommendation: the classic
   screens stay classic-only; an extended game needs its own screens (phase 8 / 10), so `ui` rows move last.

## 6. Caveats of the scanners

- `oor_sites.py` is keyword-driven: a refusal is a candidate when its comment window speaks of out-of-range values; a
  site with no such comment is missed, and some candidates are ordinary refusals. Function names come from a light
  brace scan (lambdas count as their enclosing function); the original from `re/audit/ports.csv`, else the nearest
  `name 0x..` in the comments. Keys are `file|function|kind|code` (not line numbers), so a moved line keeps its row.
- `limits_audit.py` counts a bare number only in a count form (`< 8`, `>= 7`, `[156]`, `, 21>`, `* 20`) and with a
  word on the line naming the thing; equality is left out (ids). Expect some noise (a `< 7` for creature levels, a
  `* 20` stride) and misses (a count passed through a variable).
