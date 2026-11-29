# The model facade, second step: the turn loop, the players' end-of-game rules, the town growth

2026-11-27. Follows `re/notes/model-facade-pilot.md` (the
economy). Goal: move `src/h3/play` (turn order, nextPlayer, the day loop, elimination, victory and loss) and the parts
of `src/h3/game` they use onto the facade and `Limits`, toward the plan's first structural proof (a game with more than
8 players), with no behaviour change on the classic storage.

## 1. What moved

| Area | Rules now on the facade (both storages) | Classic entry points (unchanged signatures, delegate) |
|---|---|---|
| turn order (`play/next_player`) | `NextOfKind`, `AdvanceTurn` (nextPlayer's humans-then-computers order with perDay at the wrap, a callback), `FirstHuman` (setupFirstPlayer) | `NextPlayer` (its perDay and network checks are the `newDay` callback), `SetupFirstPlayer` |
| the turn's start (`NextPlayer`) | the refill loops over the player's heroes, tavern heroes and towns' garrison heroes iterate `Player::HeroAt` / `TavernHeroes()` / `TownAt` | the refill itself (`CalcMaxMovement` on `HeroState`) stays classic |
| the day loop (`play/headless`) | `TakesTurn(model::Game, p)`, `RunDays(model::Game, days, hooks, perDay, setCurrent, r)` | `TakesTurn(NewMapGame)`, `RunDays(GameState, NewDayContext, ...)` |
| players (`game/victory`) | `IsHuman`, `IsLastHuman`, `NextHumanPlayer` (modulo the player count), `OnSameTeam`, `TeamHasHuman` (the inlined isHumanAlly loop), `EnemyCount` (getEnemyCount), `PlayerLossStep` + `StepCountdown` (checkPlayerLoss's decision for one player) | the `NewMapGame` overloads; `CheckEndGame` iterates `model::Player`s and applies `PlayerLossStep`; `AppliesToPlayer`, `HumanAllyOrComputer`, `CheckForArtifactWin`, `CheckForGrailBuildingWin`, `TeamNames`, `LocalPlayerGamePos`, `PlayerDead` and the other player bounds read the game's count (`Model(g).IsPlayer`) |
| growth (`adv/new_week`) | `HasGivenArtifact(model::Game, ...)`, `LegionBonus`, `CastleGrowthBonus`, `AssembledLegionBonus`, `GrowthRate`, `IncreasePopulation` on `model::Town` | the `TownState` overloads; `GrowthWorld` holds a `model::Game` instead of four record pointers (9 construction sites: `model::GameOf(g)`); `ai_start_turn`'s second copy of hasGivenArtifact now calls the facade's one |
| artifacts (`game/hero_state`) | `WearsArtifact(body, slots, ...)` over a span (the facade's `Hero::Body()`) | `WearsArtifact(HeroState)` delegates |
| bookkeeping (`play/game_state`) | `KeepDeathCountdowns` (the six `for q < 8` copies of the countdowns into the save records) | |

The facade grew (each accessor with the classic load semantics, decided from the code it replaces):
- `ClassicStore::teams` (the map header's team bytes, mapInfo +0x0d); `Game::TeamOf(p)`, `Player::Team()` (signed byte;
  unbounded above on the classic side, as `Team(h, p)` read `raw[0x0d + p]`).
- `Player`: `SetDead`, `SetHuman`, `CurrentHero` / `SetCurrentHero`, `SetCurrentTown`, `TavernHeroes()` (span of 2).
- `Town`: `BuiltBit` / `BuiltIncludedBit` (a computed bit number), `VisitingHero`, `Recruits()` (int16 span),
  `DwellingBonus()` (int32 span).
- `Game::PlayerAt` tolerates a store that binds only some arrays (a stand's or a screen's world): unbound fields are
  null and must not be read there.
- `model::GameOf(NewMapGame&)` and a const overload (the views are handles: the const one is for read-only rules).
- `ids.h`: `kTavernHeroSlots`, `kDwellingGrades` (named, not limits).
- Extended storage: `ext::Player` gets team, current hero / town, tavern heroes, `deathCountDown`; `ext::Town` gets
  visiting hero, recruits, dwelling bonus (`kDwellingGrades * Limits::armySlots`); `ext::Game` gets week and month.
  `ToExtended` copies them.

No behaviour change on the classic storage, with two reviewed exceptions in hacked data, both the pilot's rule (a list
entry past the record's slots is refused, it used to read past our `std::array`):
- `NextPlayer`'s refill with a hero count above 8: now refused ("nextPlayer: a hero list entry past the slots"); was a
  read past `PlayerState::heroes` (undefined behaviour in our port; the original reads playerData's next fields).
- `CheckForGrailBuildingWin` with a town count above 48: refused; was a read past `PlayerTowns::towns`.
`HasGivenArtifact` already refused both. `oor_sites.py --check` lists the moved guards (3 gone, 1 new: the same
refusals in their new form) - not regenerated here, see 5.

## 2. Tests

- `tests/unit/test_model_play.cpp`:
  - `ModelPlay_ClassicExtendedEquivalence`: 2000 random classic games (hacked: town types 9..208, visiting heroes past
    the heroes, -1 town entries, hero counts above 8, team bytes 0xFF) and their `ToExtended` copies give the same
    isHuman / isLastHuman / nextHumanPlayer / takesTurn / enemyCount (players -2..9), onSameTeam, teamHasHuman,
    firstHuman, `AdvanceTurn` from every player (next player and the days passed), `NextOfKind`, `PlayerLossStep`
    for every countdown -1..7, hasGivenArtifact (players -1..8), getGrowthRate of every level -1..15 (46922 of
    221459 refused on both sides) and the recruits after increasePopulation. A hero count above 8 is skipped (375
    players): `ToExtended` keeps the slots only, the classic side reads the overlay or refuses (the pilot's 3).
  - `ModelPlay_TwelvePlayerDays`: an extended 12-player game (teams p % 4, humans 2 and 9, player 11 with the Statue
    of Legion) runs 14 whole days through `play::RunDays(model::Game, ...)`: every living player's turn, checkEndGame's
    sweep with `PlayerLossStep` at each turn's end and the current player's countdown, perDay with
    calculateProduction + the income and a new week's increasePopulation. Checked: players 8..11 take all 14 turns;
    player 5 (hero and town lost on day 1) is eliminated at the end of its turn; player 7 (town lost on day 1) is
    eliminated after its seven-day countdown (8 turns); the daily income is constant for player 11 and frozen for the
    dead player 5; two weeks of growth (town 11 by its rate, the now neutral town 5 by half); the statue's share in
    town 11's rate; nextPlayer's order over 12 players (9, then the computers 0..11, then 2) with one perDay per cycle;
    `NextHumanPlayer` wrapping modulo 12; `EnemyCount` before and after the eliminations; a player 12 refused.
  - `ModelPlay_FacadeTiming` (printed).
- The classic side's diff tests run unchanged (Diff_NewWeek_*, the victory stands, Diff_E2E_Human*, the AI turn
  stands): results in 6.

## 3. Performance (Release x86, while the sampled suite ran on the machine: noisy)

Measured as the pilot did: the pre-facade code compiled next to the new one in a temporary unit test (noinline, the
same random classic game; not committed), three rounds, two runs.

| rule | raw (before) | facade, classic | facade, extended |
|---|---:|---:|---:|
| getGrowthRate (per call, a town and level) | 0.025-0.056 us | 0.041-0.073 us (1.2-1.8x) | 0.038-0.140 us |
| takesTurn + isHuman (per player) | 3.1-4.5 ns | 13-20 ns (about 4x) | 10-21 ns |

- getGrowthRate is the hottest moved rule (the AI's town valuations call it per town and dwelling: ai_end_turn,
  ai_player, ai_event); a few thousand calls per AI turn cost tens of microseconds more. The factor matches the pilot's
  1.6x; its causes are the same (views built per call, `std::optional<model::Hero>`, `IsHero` re-reading the size).
- takesTurn / isHuman: +10-15 ns per call; the cost is the `Player` view (six pointers resolved per `PlayerAt`) and,
  for the `NewMapGame` overloads, the `ClassicStore` built per call. Their callers are visits, the UI, the turn loop
  and the end-of-game checks (never the pathfinder or the battle AI's loops): acceptable. If a hot caller appears,
  give `Game` per-field shortcuts (`IsHumanAt(p)`) or build the `model::Game` once per world (as `GrowthWorld` now
  does) rather than per call.

## 4. What still blocks a playable 12-player game

The moved rules run on 12 players; the game around them does not:
- **The state.** `ext::Game` holds only what the moved rules read. `NextPlayer`, `PerDay` / perWeek / perMonth, the AI
  turn and the visits take `map::NewMapGame` / `GameState`, whose players are `std::array<..., 8>` (players,
  playerTowns, isDead, handicap; the save records `rest.players`). The next steps: perDay's remaining steps (mines,
  dwellings, the week's monsters, the month's plague) onto the facade; `ext::Game` gets the date, the map and the full
  hero record; then `NextPlayer` can drive either storage.
- **Per-player context arrays** (copies of the 8 records, the pilot's 3.1): `EndGameState::deathCountDown` / `isLocal`,
  `HeroContextWorld::isLocal`, `VictoryContext::playerColors`, `visits.players` (puzzle pieces, gardens, springs),
  the keymasters' `std::array<uint8_t, 8>`, `AiTurn`'s `std::array<adv::AiPlayerState, 8>` and `values[8][7]`. Each
  becomes a facade field of the player (extended: `ext::Player`; classic: the record it copies).
- **Masks.** The visibility bit per player (`session.visibilityBit = 1u << p`, the map cells' vision bytes), the
  timed / town events' player byte (`EventDue`), the AI's player bits (`ai_turn.cpp` `uint8_t(1u << p)`): 8 bits in the
  formats. They need the extended map storage (a wider vision mask) and an extended event record.
- **Adventure map (adv)**: 386 logic rows (186 players); ownership, visits and the pathfinder's player loops are next.
- **AI**: `AiTurn::Refresh` copies 8 players into its worlds (11 rows); the AI's own records per player.
- **UI**: the lobby and menus (88 rows), the 8 flag colours (sprites: content), the adventure screen's player rows.
- **Saves and maps**: the save codec (`ToSaveState` / `FromSaveState`: 8 playerData records) and the .h3m's 8 player
  blocks and team bytes stay classic; an extended game needs the extended file format (plan 3.4), designed now that
  three areas (economy, turn loop, growth) have moved.

## 5. Corrections to re/audit/limits.csv

Regenerated: 1742 -> 1708 rows. This step removed 46 rows (victory.cpp 28, human_turn 6, next_player 6, headless 2,
ai_start_turn 2, new_week 2) and added 1 (`ValidTownType(model::Town)`: a town type, content). The other changes are
master's since the last regeneration (12 new rows in the control API's `game_control.cpp`, `content_db.cpp`,
`town_rules.cpp`; 1 gone in `town_rules.cpp`). Misclassified rows seen:
- `play/next_player.h` 59-60 (`TurnData::playerColors`, `resourceNames`): `layout` -> text tables (content), like
  `game/victory.h` 114-115 (`record`).
- `play/game_state.cpp` 327, 446 (`ToSaveState` / `FromSaveState` loops over the save's 8 playerData records):
  `logic` -> `codec` (stay).
- `play/next_player.cpp` 270, 273 (`EventDue`: the event's player byte): `logic` -> `codec` (the .h3m field).
- `play/next_player.cpp` 425, 747 (the visibility bit `1u << p`): a map-cell vision mask, the extended map's work,
  not `read Limits`.
- `GiveTimeEventReward`'s `resources[7]` and `ai_turn.cpp`'s `cost[7]`: resources are content (the pilot's 3.2).
- `GiveEventReward`'s buildings / town types and `ArmyName`'s creature types: content ids (phase 2's enums).
- `game/victory.cpp` 1039 (`PlayerDataName`'s colour table bound `owner < 8`): the colour names are content (8 flag
  colours); a 12-player game needs four more colours, not a bigger limit.
`re/audit/quirks.csv` (oor_sites.py) is not regenerated in this step: the check lists 3 gone and 1 new rows of this
step (the moved refusals) and 7 new rows of master's content_db - regenerate once on master after the merges.

## 6. Results

- Build (Release x86, `tools/build_release.cmd`): clean.
- h3_unit (with the game data): 50 passed, 0 failed, 0 skipped, incl. the three `ModelPlay_*` tests.
- Sampled diff suite in one process (Idle, `H3_AV_MUTE=1`, watchdog with a PID-only kill): 528 passed, 2 failed,
  6 skipped. The two are Diff_SoundManager and Diff_MouseManager (image '<end>' vs port 'get_sample N', "hide 1 vs
  2"): the known stand bug of this base (Diff_ObjectVisit's patches undone front to back left the image's
  hidePointer / showPointer / launchSample stubs; fixed on master in 23bc2d33). Both pass alone and with their
  neighbours on this branch; every test of the moved rules passed.
- `callgraph_audit.py --check`, `branch_coverage.py --check`, `literal_audit.py --check` (h3/model's new numbers named:
  `kTavernHeroSlots`, `kDwellingGrades`; three modules went down, baseline updated) pass.
