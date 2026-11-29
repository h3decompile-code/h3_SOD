# Model facade pilot (phase 4 of docs/architecture-plan.md)

2026-11-27. The first proof of the plan's model layer (3.4):
one typed facade over two storages, `Limits` as data, one rules area moved onto it. No behaviour change: the classic
side is the same code paths on the same records, diff-tested as before.

## 1. What was built

| File | What |
|---|---|
| `src/h3/model/limits.h` | `model::Limits` (the compat catalogue's 3.2 fields plus `heroesPerPlayer`), `Limits::Classic()`, `FitsClassic()` |
| `src/h3/model/ids.h` | the pilot's enums: `Resource`, `Building` (bit numbers), `SecondarySkill`, `HeroFlag`, `SpecialtyKind`. Placeholders for phase 2's content enums (`src/h3/content`, a parallel session): when those land these become aliases |
| `src/h3/model/extended.h` | the extended storage for the pilot's types: `ext::Game` (limits, players, heroes, towns, mines, difficulty, day), `ext::Player`, `ext::Hero`, `ext::Town`, `ext::Mine`; vectors sized by `Limits`, ids and counts `int32_t`, -1 = none |
| `src/h3/model/game.h` / `.cpp` | the facade: `model::Game` (a handle: `Classic(ClassicStore)` or `Extended(ext::Game&)`), the views `Player`, `Hero`, `Town`, `Mine`, `Range<View>` for iteration, `ClassicOf(map::NewMapGame&)`, `ToExtended(const Game&)` (classic -> extended, never back) |
| `src/h3/adv/economy.*` | the pilot's rules on the facade: `EconomyContext` is now `{model::Game game; specialties; levels}`, `EconomyOf(NewMapGame&, ...)` builds it; `NumOfGivenArtifact`, `GoldIncome(model::Town)`, `GeneratedGold(model::Hero)`, `ComputeDailyGold`, `CalculateProduction` and the new `AddIncomeToResources` (perDay's step after calculateProduction, moved out of `new_day.cpp`) read only the facade |
| callers | `new_day.cpp`, `ai_start_turn.cpp`, `ai_end_turn.cpp`, `ui/screens/overview.cpp`, `quick_views.cpp`, `thieves_guild.cpp`: 11-12 lines of hand-filled context each became one `EconomyOf(g, ...)` |
| `tests/unit/test_model.cpp` | `Model_Limits`, `Model_HeroView`, `Model_ClassicExtendedEquivalence`, `Model_TwelvePlayers`, `Model_FacadeTiming` |
| `tests/difftest/diff_hero_state.cpp` | the economy stand (`EconomyCase`) builds a `ClassicStore` over its own arrays; the comparisons against the image are unchanged |
| `re/audit/limits.csv`, `quirks.csv` | regenerated: 1759 -> 1742 limit sites (18 of the economy's 19 rows gone, the left one is a resource range read as army slots; the two `ClassicStore` array pointers are new `layout` rows, correctly "stay"); one new out-of-range site, `Player::HeroAt` (reviewed, rule `refuse`, see 3) |
| `tools/scripts/callgraph_audit.py` | skips `src/h3/model/` (see 3.7) |

### The shape

- **Views hold a record pointer per storage** (`Hero{HeroState*, ext::Hero*}`, `Town`, `Mine`); a `Player` resolves
  its pointers once in `Game::PlayerAt`, because the classic player is spread over several game-object arrays
  (playersInfo, `isDead` +0x1f636, `handicap` +0x1f6a8). Each scalar accessor is one branch on which pointer is set.
  No virtual calls, no templates over the storage: the rules stay ordinary functions, compiled once.
- **Inner collections are spans** (`Hero::Body()`, `ArmyTypes()`, `ArmyCounts()`, `Town::ArmyTypes()`,
  `Player::Incomes()`): the extended storage keeps the classic element type (`game::HeroArtifact`, `int32_t`), so the
  branch is taken once per collection, not once per element. The first version had per-element accessors
  (`BodyArtifact(slot)`) and cost twice the old code; the spans took a third of that back (section 5).
- **Classic accessors reproduce the original's load**: `Mine::Owner()` is the byte as signed (`movsx`: 0xFF is -1,
  0x80..0xFE are negative), `Town::Type()` the unsigned byte, `Town::MysticPondCount()` the unsigned byte,
  `Hero::SkillLevel()` the signed byte (the out-of-range windows index it). So a rule written against the facade keeps
  the comparisons of the code it replaces; the extended side stores plain `int32_t` with -1 for none.
- **Bounds come from the game, not from 8**: `game.IsPlayer(owner)`, `game.IsHero(id)`, `game.IsTown(i)`,
  `for (Player p : game.Players())`. The catalogue's `refuse-past-limit` rule is literally `!game.IsPlayer(x)`:
  in a classic game it is the same `x >= 8` the code had, in a 12-player game `x >= 12`.
- **A player's own lists** (heroes +0x08 / count +0x01, towns +0x40 / count +0x3e) keep the record's count and give
  `std::optional` per entry: an entry past the storage's slots is refused.
- **Tables stay outside the model** (`specialties`, the Estates window): they are content (phase 2) and compat
  (phase 3), not game state.
- **The handle is like `std::span`**: `const Game&` does not make the records const. One view type instead of a
  const and a mutable twin halved the facade's size; the price is that constness no longer documents which rules write.

## 2. What the tests show

- **Diff tests (classic side)**: `Diff_Economy_Production` (calculateProduction, computeDailyGold, GoldIncome,
  GetGeneratedGold, numOfGivenArtifact on 4000 random economies, Estates levels outside 0..3 included) and
  `Diff_Economy_NullListIds` (-1 in a player's lists: the image faults, ours refuses) run unchanged against the image,
  plus every test that reaches perDay / the AI turn / the overview and thieves' guild screens through the sampled
  suite (results in section 5).
- **`Model_ClassicExtendedEquivalence`** (3000 random economies with hacked owners, mine types, Estates levels, pond
  counts and -1 town entries): the classic records and their `ToExtended` copy give the same computeDailyGold and
  numOfGivenArtifact for players -1..8, the same calculateProduction result (0 or refused), the same incomes and the same
  resources after `AddIncomeToResources`. The extended storage therefore runs the diff-tested rules, not a second
  implementation.
- **`Model_TwelvePlayers`**: an `ext::Game` with `Limits::players = 12` and 20 heroes: player 11's mines, Castle
  (capitol, silo) and Estates hero, player 10's AI gold at difficulty 2 and 4 and its weekly AI bonus, a dead player 9
  left alone, `IsPlayer(12)` false, computeDailyGold(12) refused, a hero owned by player 12 refuses calculateProduction.
  No line of the economy names 8.

## 3. What worked, what did not

Worked:
- The rules' diff is small and mechanical: `players[size_t(i)].income[k] += v` -> `p.AddIncome(Resource(k), v)`,
  `owner >= map::kPlayerCount` -> `!g.IsPlayer(owner)`, `std::array<uint8_t, 8> dragons` -> a vector of
  `g.PlayerCount()`. Every `limits.csv` row of `economy.cpp` (15) and the 4 `economy.h` rows are gone.
- The callers got simpler: the hand-made projection (`EconomyContext` with copies of `isDead`, `handicap`,
  `difficulty`, `day`) was a per-area mini-model; the facade replaces it with one call. There are ~100 such
  `*World` / `*Context` structs in `src/h3`, 79 files with an `std::array<..., 8>`: this is where the facade pays off.
- The equivalence test (classic vs `ToExtended`) is a cheap, strong check that needs no image: write it for every
  module that moves.
- A hidden out-of-range read surfaced: `p.heroes[i]` for `i < heroCount` read past the 8-slot `std::array` when a
  hacked save holds a count above 8 (undefined behaviour in our port; the original reads playerData's next fields).
  The facade's `Player::HeroAt` refuses it now. No test or real save reaches it (the diff stands use counts 0..8);
  the overlay is not modelled - a candidate row for `re/audit/quirks.csv` (`overlaid`, rule `refuse`).

Did not work as planned / to change in the plan:
1. **`limits.csv` placement is wrong for projection structs.** `EconomyContext`'s `std::array<..., kPlayerCount>`
   rows were classified `layout` ("stay"), but they were copies, not the game object's layout: they disappear when the
   rules move. Expect the same for the other `*World` / `*Context` structs: reclassify a `layout` row as `record`
   unless the struct is a real layout-true record (`static_assert` on its size or a `+0x..` offset per field).
2. **The resource loops `k < 7` were counted as army slots** (`limits.csv`, economy.cpp lines 149 and 162 before the move): the scanner keys on `7`.
   Resources are content (seven fixed by the formats), not a structural limit; the facade uses `kClassicResourceCount`
   and the extended `Player` keeps `std::array<int32_t, 7>`. Recommendation: drop `resources` from `Limits` or keep it
   informational; a mod adding a resource is a content and format change, not a count change.
3. **The facade must grow per module.** The plan reads as if `Game / Player / Hero / Town / ...` were designed up
   front. In practice each accessor is cheap (one line per storage) but needs the field's original load semantics
   (signed or unsigned byte, wrap-around) decided once, from the asm or the existing port. Grow the facade with each
   module, never ahead of a rule that reads it; review the semantics in the module's PR.
4. **Snapshots vs live state.** Some areas get a copied projection (`game::HeroWorld` for getMobility, built by
   `map::HeroWorldOf` and held in contexts for a whole turn). Moving them onto live views can change *when* a value is
   read (a town built after the snapshot). The economy had no such issue (its copies were made right before the call);
   for getMobility and the pathfinder each snapshot site must be checked against the original (the original always
   reads live memory, so a live view is the 1:1 choice, but our snapshot may hide a port difference that the diff
   tests currently accept). This is why the pilot is the economy and not getMobility.
5. **`ClassicStore` is a bag of pointers** into `NewMapGame` and, in the diff stands, into the test's own arrays.
   It lets stands that never build a `NewMapGame` use the facade (needed: about half of the economy's stands build
   their own arrays). Keep it; when `NewMapGame` becomes the only owner of the game state (plan 3.4), `ClassicOf` is the
   only constructor the game uses.
6. **Extended storage per module, not per type.** `ext::Hero` holds only what the economy reads (id, owner, level,
   flags, skills, body artifacts, army). Adding modules adds fields; the file format for extended games (plan 3.4) is
   best designed after two or three modules have moved, not now.
7. **The call-graph audit resolves calls by name** and narrows a name with more than 4 definitions to the caller's
   file (`Sources.callees`). The facade's small accessors (`Town`, `Hero`, `Owner`, `At`, ...) pushed common names over
   that limit and cut the walks of 7 unrelated ports (town screen, garrison window, pathfinder, eraseObj), which then
   lost marks they used to reach. `tools/scripts/callgraph_audit.py` now skips `src/h3/model/` (`SKIP_DIRS`): the
   facade ports no original function. Expect the same for any infrastructure layer with generic names (compat,
   phase 3).

## 4. Cost of the remaining modules (from re/audit/limits.csv)

Rows to move (placement `logic`, `const`, `record`; `layout` / `codec` stay, `ui` goes with phase 8):

| module | rows | functions | files |
|---|---:|---:|---:|
| adv | 419 | 239 | 51 |
| game | 216 | 93 | 28 |
| combat | 183 | 132 | 31 |
| map | 114 | 39 | 13 |
| play | 70 | 35 | 7 |
| town | 60 | 37 | 8 |
| rmg | 25 | 14 | 5 |
| res, core, mod | 4 | 4 | 4 |
| **all** | **1091** | **593** | **147** |

By limit: players 348, battle stacks per side 119, resources 94 (see 3.2: mostly not a limit), army slots 83,
artifact slots / backpack 68, town types 65, spells 64, buildings 54, heroes 45, artifacts 41, secondary skills 39,
hero classes 25, town lists 23, creature types 12, object types 9, map size 2.

The pilot: the facade itself (about 550 lines with the extended storage and the conversion; 320 lines of unit tests) plus 5 functions,
20 `limits.csv` rows and 6 callers, about one session including the equivalence and 12-player tests and the sampled
suite. The next modules reuse the facade and grow it. Estimate, at the pilot's pace of about 5-8 functions per hour of
editing plus one sampled-suite run (about 1.5 h on this machine) per module step:

- **players in adv + play** (the plan's first proof, 254 + 70 rows, ~150 functions): 3-4 sessions; most of the work is
  replacing the per-area `*World` projections (visits, AI turn, ownership, new week) with the facade.
- **combat stacks per side** (119 rows in combat, one pattern, `StackRef` exists): 1-2 sessions; the battle has its
  own record (`combatManager`), so it needs a `Battle` view, not `Game`.
- **game, town, rmg** (301 rows): 3 sessions; town types / buildings / artifact slots are mostly content ids
  (phase 2) rather than counts - many rows close by using the content enums, not `Limits`.
- **map** (114 logic rows; 99 codec stay): 1 session.
- **ui** (346 rows): with phase 8; the classic screens stay classic-only.

Total for the logic: about 8-10 sessions, sequential per module (each touches shared headers: `game.h`,
`extended.h`). The 12-player test mod of the plan needs players in adv + play plus the extended `Player` records of
the turn loop (`play`), i.e. the first 3-4 of those sessions.

## 5. Risks

- **Performance.** Measured on one random 8-player economy (156 heroes, Release x86, Idle machine with other
  sessions running, 20000 calls, three rounds; a temporary unit test that compiled the pre-pilot `economy.cpp` next
  to the new one, not committed):

  | calculateProduction | per call |
  |---|---:|
  | before the pilot (raw records) | 4.1-5.9 us |
  | facade, per-element accessors (first version) | 8.4-9.5 us (about 2x) |
  | facade, spans for the inner collections | 8.4-9.4 us classic, 8.3-8.7 us extended (about 1.6x) |

  The remaining cost is the views built per loop step (`Range` makes a `Player` with five pointers, `std::optional`
  per list entry, `IsHero` re-reading the vector size) and the `dragons` vector allocated per call. For the economy
  (once per day) it does not matter; `Model_FacadeTiming` keeps printing the numbers. Hot paths (the pathfinder,
  `getMobility` inside path costs, the battle AI's stack loops) must be measured before they move; if the factor
  shows there, give the hot rule a template over the storage (`template <class G>`) keeping the facade's names, or
  hoist the storage branch out of the loop (a span per collection, as done here), rather than give up the facade.
- **Out-of-range reads through the facade.** The classic records keep the neighbouring fields only where the record
  is layout-true in our port (`HeroState`, `TownState`); `map::PlayerState` and `PlayerTowns` are *not* - they are
  `std::array`s in plain structs, so a read past them never read the original's neighbours (section 3, heroCount > 8).
  The facade makes this explicit: an accessor either returns what the original reads (a classic layout-true record or
  a compat window) or refuses. Rule for the next modules: every facade accessor that takes an index states which of
  the two it does, and a record that is not layout-true refuses past its slots.
- **Semantics drift between storages.** The extended storage could quietly diverge (an `int32_t` where the classic is
  a byte that wraps). Mitigation: the classic-vs-`ToExtended` equivalence test per module, with hacked values.
- **Merge friction with phase 2.** `model/ids.h` duplicates a few content ids; on merge they become aliases of
  `h3::content` (no behaviour, a rename).
- **Constness.** The handle-style views make every rule able to write; review discipline (or a later `ConstGame`
  handle) replaces the type system here.

## 6. Results

- Build (Release x86, `tools/build_release.cmd`): clean, no new warnings in the touched files.
- h3_unit: 35 passed, 0 failed (the 5 new `Model_*` tests included; equivalence: 3000 economies, 593 refused on both
  sides).
- `Diff_Economy_Tables`, `Diff_Economy_Production` (3938 runs, 0 not reproduced), `Diff_Economy_NullListIds`: green.
- Sampled diff suite in one process (Idle, `H3_AV_MUTE=1`, watchdog, PID-only kill): **530 passed, 0 failed,
  6 skipped** - the same as master before the pilot.
- `callgraph_audit.py --check` (with `src/h3/model/` skipped, see 3.7) and `branch_coverage.py --check` pass;
  `oor_sites.py --check`: 500 sites, 0 new, 0 gone.
