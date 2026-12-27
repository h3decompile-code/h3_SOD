# The integration: one game state, the headless loop, the end-to-end tests (2026-10-27)

## The shared state (`src/h3/play/game_state.*`)

`map::NewMapGame` was already the model the ported subsystems share (newMap, the adventure turn and the AI, the
visits, towns, heroes, the calendar, victory and loss). `play::GameState` makes it the whole game:

- `game` — the shared model;
- `rest` — a `save::SaveGameState` holding what game::save writes that the model does not own yet: SGameSetupOptions
  except the town types (+0x10), heroMaybe (+0x1a0 .. +0x1c4), difficulty, handicaps and bonuses; the campaign record
  except its two indices; the save name; game+0x1f454, +0x1f4d4, +0x1f644, the cheater flag; playerData bytes
  +0x30, +0x3d, +0x70..+0x87, +0x88; the seer huts' +0x12 byte and the boats' position stack bits; the empty vectors'
  buffer flags; HD Mod / SoD_SP blocks;
- the session's globals game::save / game::load touch (the current player, [0x69955c]).

`ToSaveState` writes every field the model owns over `rest` (the list of owned fields is that function);
`FromSaveState` is the inverse (every saved record becomes a play record). Notes:

- playerData: `PutPlayerRecord`/`GetPlayerRecord` (PlayerState, PlayerTowns, VisitState::Player).
- The quests' run-time fields (Quest::target, monster, defeatedBy, killer) are the save's quest tails.
- A VC6 vector keeps its buffer once it had one: a list's buffer flag is `rest`'s or "not empty".
- newMap and game::load copy every creature bank from a temporary (`vector::resize` / push_back): VC6's vector copy
  allocates a buffer even for no artifacts, so every bank has one (save_read in load mode; `ResetObjectExtras` after
  newMap). This decides NULL writes and so the file's CRC.
- After a load, what NewfullMap::loadMapObjects (GOG 0x504b70) sets up besides the data: rebuildObjectTypeIndex of
  the loaded templates (setObjectType finds templates through the library's index: without it perMonth's monsters
  took template 0) and the templates' sprites (`MapResources`).
- During play every event record goes into `playRecords` (perDay's cover of darkness wrote its shroud records into
  newMap's list before: the order in the save was wrong).

`play::CategoryStatCall` (game_calls.h) is setSpecialRumour's getCategoryStats as a real call (the port in
`ui/screens/thieves_guild`), replacing the rumour's callback.

## The headless loop (`src/h3/play/headless.*`)

`RunDays`: each day the players 0..7 in order (skipping the dead and those with neither heroes nor towns) get their
turn through a hook, then game::perDay with perWeek and perMonth. The AI's turn (philAI::doAI with every world it
needs) is still assembled by the test stand (`Diff_E2E_AiDays`): the worlds are built from the shared state, but the
valuation worlds keep copies (EventStand, ArtifactValueStand, the search world) refreshed at the points listed below.
Building those worlds in `src/h3/play` (an `AiTurn` that owns them and refreshes them itself) is the next step.

## The end-to-end tests (`tests/difftest/diff_e2e.cpp`, `Diff_E2E_AiDays` in `diff_object_visit.cpp`)

The image's game::save of its own game object (its loop run with the screen calls patched) against SaveFromState of
the shared state, byte for byte with the write calls (NULL writes included). Only what the original leaves undefined is
taken from the image: the stack bits of packed points (heroes, boats, the lists, the event records, the grail guess),
a monster quest's heap bits, the seer huts' reward bytes the reader does not write (as the newMap and load tests do).
A difference is named by `e2etest::FirstDifference` (each part written on its own).

- `Diff_E2E_NewMapDays`: newMap and N days of perDay (sample 9, H3_FULL 30, `H3_E2E_DAYS`).
- `Diff_E2E_SaveDays`: user saves loaded on both sides, then the days.
- `Diff_E2E_AiDays`: every player a computer player; each day each living player's doAI on both sides (startTurn,
  getTurnAIVars, the moves with the real visits of the ported object types and the monsters' fights, endTurn with
  purchases and hiring), then perDay. After each turn: the RNG after startTurn / turnVars / endTurn, the game before
  endTurn, the dialogs, visit flags, the model calls, the hero context, g_aiPlayers and the whole game; after each day
  the saves. Sample: every 4th sampled map, 3 days; H3_FULL: all maps, 7 days.

Seams the AI test found and closed: the valuations' copies of the players, towns, visit flags, obelisks and keymasters
were not refreshed after a visit or a fight (a second hero valued with the first one's stale world); the puzzle's
obelisk and extra-piece copies were never set; two copies of sRand's seed (game.lastSeed and HeroLevelWorld's);
g_puzzlePiecesRemoved in two places (VisitState and the puzzle world).

## Where it stands

H3_FULL, 7 days (2026-10-27, `1775667`):
- `Diff_E2E_AiDays`: 391 maps after newMap, 12459 AI turns, 2450 days saved alike, 324 games alike all 7 days;
  13 games part inside a turn (11 in the first round of moves, before endTurn; 2 in the model calls) — not found yet;
  no save difference left. Refusals met: the moves (11), findAllDestinations (3), getTurnAIVars (3), giveArtifact (3),
  buyBuilding (3), aiEnterTown, aiMarkDangerZones, aiSetHeroBonuses (1 each); perWeek's rumour (28: a category 9 on
  the first attempt reads setSpecialRumour's uninitialized frame); 28 visits of the War Machine Factory go to the model
  (its valueOfWarFactory is scripted in the visit tests).
- `Diff_E2E_NewMapDays`: 391 maps, 2715 days saved alike, 369 maps alike all 7 days (the others stop at refusals:
  newMap's own on 21 maps, the rumour on 22).
- `Diff_E2E_SaveDays`: 209 saves loaded alike, 1404 days saved alike, 191 alike all 7 days (18 stop at the rumour).

setSpecialRumour fixed: category 9 has no case in getCategoryStats, so a living player's value is what the previous
attempt's sort left in the slot (value[8] and index[8] are setSpecialRumour's locals) — reproduced; only a 9 on the
first attempt stays refused.

Not done in this block: the ~14 places that refuse skill / mastery levels above expert (docs/handoff.md); human
players' turns; the end of a game in the loop (checkEndGame is counted in the image's AI test, not run).

# Part 2 (2026-10-27, round `integration`)

## The AI turn in `src/h3/play` (`ai_turn.*`)

`play::AiTurn` builds every world philAI::doAI reads from one `GameState` and the game's tables (`AiData`: the hero,
level and town tables, the creature and building data, genrltxt, the puzzle tables and visit texts, newMap's context,
aiGetValueOfArtifact's effect and combat tables, the hero price, the game object's address for hire's uninitialized
slot). What persists from turn to turn is `AiSession` (g_aiPlayers, the advManager's context fields, the hourglass,
aiHeroMoveActive, the visibility bit, type_AI_player's attack bonuses, the valuations' battlefield, g_oneUseEvents).
What is not ported goes to `AiTurnHooks` (visits of unported types, handleMapEvent, processSearch, the dialogs'
answers, checkEndGame) with observers for the test's logs and RNG probes. `AiTurn::Refresh` renews every copy the
valuations keep (players, towns, garrisons, AI resource and magus hut values, visit flags, keymasters of the search
worlds, obelisks and puzzle pieces, quests' run-time fields, the hero and search worlds) after startTurn, endTurn,
every purchase or hiring (playersChanged), every visit and every fight. `play::AiTurns` is RunDays' turn hook for a
game of computer players. `Diff_E2E_AiDays` runs on it; the stand keeps only the image's side and the comparisons.

Found on the way: the stand read aiGetValueOfArtifact's resource values from g_aiPlayers +0 instead of +0x60 (wrong
until the first refresh); newMap leaves playerData's AI block (+0x128..+0x167) as the previous game left it — the E2E
stand adopts it from the image (`AdoptGarbage`).

## The 13 games that parted inside a turn

All gone with AiTurn: with every copy refreshed from the shared state (the search worlds' keymasters and the puzzle's
obelisks were snapshots before) no H3_FULL game parts inside a turn any more.

## Out-of-range values (closed)

- `game::SpellWord` / `SpellCostAt` / `SpellEffectAt` / `SpellAiValueAt`: pH3Spell[spell] read past cost[3],
  effect[3], aiValue[3] as the original's unchecked index does — the record's next fields (power, effects, chances,
  AI values, the next records' target, sound name address, animation, flags, level, school), the exe data around the
  table (`SpellTableEdges`: 0x400 bytes before and after; after the table come its pointer and the sound names). Only
  the texts' heap pointers (+0x10, +0x14, +0x78..+0x87) stay refused. Used by SpellCost, CanSummonBoat,
  InIdentifyRange (Visions) and the Tower's land mines.
- 256-entry exe windows `[level + 128]` for Estates (0x63ea18), Mysticism (0x63e9c8) and Eagle Eye (0x63ea28):
  GeneratedGold, SpellPointsRestored, EagleEyeChance.
- ExperienceForLevel of a level 0..-63 reads the 64 words before g_experienceForLevel (the specialty table's pointers
  0x679c80/0x679c84 and the globals before them): heroes of level 0 on custom maps.
- Tests: hacked school levels (Diff_Pathfinder_Magic), Estates (Diff_Economy_Production), vision power
  (Diff_HeroSkills), `Diff_HeroState_MysticismLevels` (0..5, 7, 22, 100, 127, −1, −2, −100, −128).

Still refusing (left for a combat block): the combat AI and the cast paths with a mastery above expert
(`combat/ai_consider.cpp`, `ai_enchant.cpp`, `ai_melee.cpp`, `ai_spell_value.cpp`, `auto_combat.cpp`,
`cast_spell.cpp` CastSpell, `spell_effects.cpp`): they index effect[], aiValue[] and their own four-entry .rdata
tables (kTurns, kTargets, kStrikes, kCounts, kBerserkRadius, ...) with the mastery; each needs SpellEffectAt /
SpellAiValueAt and an exe window per table, and diff tests with hacked levels.

## AI turn refusals

Closed: getTurnAIVars and aiSetHeroBonuses (level 0 experience), giveArtifact (the assembly question to the local
player — genrltxt 733, normalDialog type 2 with the artifact's icon — now asked through the dialog hooks; the
"acquire artifact" victory checked by game::CheckForArtifactWin instead of refused), buyBuilding (a hero standing in a
cell RefreshMapItemAppearance recalculates is lifted and put back), the War Machine Factory (`adv::AiWarFactoryValue`,
valueOfWarFactory 0x525120; no visit goes to the model any more), most "moves" (they were giveArtifact's).

Left (H3_FULL, 7 days):
- buyCreatures: doSwap (3): normalizeAlignment's bitset<9>::test(-1) for a neutral creature with the Angelic
  Alliance — the original throws std::out_of_range there (a crash): stays refused.
- aiMarkDangerZones (1): aiQuickCombat's division by a stack's zero speed (the original faults): stays refused.
- findAllDestinations (3): not diagnosed yet (Break In One Day: pathfinder's Directions; Magic Apprentice:
  aiValueOfEvent's swap value of an enemy town).
- aiEnterTown: the hero is the town's garrison hero (2): not diagnosed yet.
- perWeek's rumour, category 9 on the first attempt: reads setSpecialRumour's uninitialized frame. In the original that
  slot holds whatever the previous call at that depth left (game::doNewTurn's stack), and the image under test holds
  the stand's: it cannot be emulated from the game state — stays refused.

## Numbers

H3_FULL `Diff_E2E_AiDays` (7 days): before 391 maps, 12459 turns, 324 games alike all 7 days, 13 games parted inside a
turn, 27 refusals, 28 War Machine Factory visits to the model; after 391 maps, 13738 turns, 2644 days saved alike,
351 games alike all 7 days, none parts, 9 refusals (+31 rumour stops), 0 visits to the model, 536 battles.
H3_FULL with 30 days (the default): `Diff_E2E_SaveDays` 209 saves, 5286 days saved alike, 147 alike all 30 days (62
stop at the rumour); `Diff_E2E_NewMapDays` 391 maps, 10449 days saved alike, 300 alike all 30 days (91 stop at the rumour, 21 at newMap's own refusals). Sampled suite: 275 passed, 0 failed, 3 skipped; h3_unit 19 passed.

# Part 3: the logic refusals (2026-10-29, round `logic-refusals`)

## Masteries past expert in combat and spell casting (closed)

The cast paths and the combat AI no longer refuse a school level above expert (a hacked map or save: a hero's
school level is 0..127, getSpellSchoolLevel never goes below 0):
- effect[mastery] / aiValue[mastery] through `combat::MasteryEffect` / `MasteryAiValue` (game::SpellEffectAt /
  SpellAiValueAt): CastSpell and its helpers (damage spells, Cure, Disrupting Ray, Resurrection / Animate Dead,
  Sacrifice, Fire Wall, Land Mine, Earthquake, the elementals), ApplySpell, spellCastWorkChance (Hypnotize, Clone,
  Resurrection), the combat AI (considerSpell and its parts, the enchantment values, the spellcaster's damage, area and
  Chain Lightning values, the melee's spell threat), getRawSpellValue, the auto combat (type_monster_data's spell
  amounts and enchantment values), the adventure spells Dimension Door (casts per day) and Summon Boat (chance).
- The spells' own mastery tables as 256-entry exe windows (`CombatConstants`, `MasteryAt`): g_berserkRadius
  (GOG 0x642264), chainLightning's strikes (0x642274), the Quicksand and Land Mine counts (two tables, 0x642214 and
  0x642224: one shared table before was wrong past expert), the AI's g_hypnotizeTurns (0x660858, .data: past it
  g_walking* (-1 outside a walk animation), the direction tables, then string literals) and g_chainLightningTargets
  (0x63b7c8). Diff_Combat_HeroFactors checks the windows against the image.
- markAreaEffect with a huge radius (a table read past its end): the loops are clipped to the grid's points
  (x -4..15, y 1..20), same order and result; a radius whose bounds overflow is refused.
- Still refused, as the original reads a heap pointer: effect[] / aiValue[] words that land on the spell's text
  pointers (+0x10, +0x14, +0x78..+0x87): aiValue at masteries 4..7, effect at 17..20 and the like (the auto combat's
  simulation is refused as a whole when one is read, `Sim::unknownRead`).
- Generators: the combat tests draw a school level one time in six from {4, 5, 7, 22, 100, 127, -1, -128}
  (`combat_stand::SchoolLevel`, one draw as before: the sequences are unchanged).

Refusals in the combat tests, the same generators before and after (sample): CastSpell 799 -> 772; area effect 237 ->
131; type_spellvalue 7275 -> 4616; hasRangedAdvantage 498 -> 414; enchantment values 175 -> 146; considerSpell 210 ->
196; setNextArmy 171 -> 158; combat loop 165 -> 161; combat start 95 -> 86; auto combat estimates 562 -> 483, values
153 -> 126, quick battles 103 -> 90. All 44 combat tests green.

## Terrain costs past the tables (partly)

calcTerrainCost indexes g_terrainCost (0x63e510, with g_roadCostRow after it) and g_masteryTerrainCost (0x6778ac,
.data; past it a type descriptor and strings) unchecked. `HeroConstants::terrainCost` / `masteryMoveCost` are exe
windows; CalcTerrainCost reads them when given (a Pathfinding level, terrain or road type past the table, a Fly or
Water Walk mastery past expert), and _ftol keeps the low word of a huge diagonal cost. Used by the hero's step and
isMobile; Diff_TerrainCost_Synthetic draws such masteries and checks the window against the image's memory.
The pathfinder still refuses them: with the windows Diff_Pathfinder_Synthetic parts from the image (its records' 16-bit
costs and points left with huge costs; not ported yet).

## AI refusals

- aiEnterTown with the town's garrison hero (2): closed. The original has no case for it; town::getArmy is then the
  hero's army, so in buyCreatures doSwap's and doPurchase's two armies are one (`AiDoSwap(.., sourceIsArmy)`, the same
  AiArmy as both arguments of AiDoPurchase). Found by the E2E test: with the refusal simply lifted Arrogance.h3m parted
  in hero 96's army.
- Left, as the original crashes: buyCreatures / doSwap (3, std::out_of_range of bitset<9>::test(-1) in
  normalizeAlignment for a neutral creature with the Angelic Alliance), aiMarkDangerZones (1, aiQuickCombat divides by
  a stack's zero speed), perWeek's rumour category 9 on the first attempt (setSpecialRumour's uninitialized frame).
- findAllDestinations (3): all the original's own failures, stay refused. Break In One Day: valuing an enemy town,
  aiValueOfCombat's initializeCreatures divides by the speed of a stack with speed 0 (the original faults, as in
  aiMarkDangerZones). Magic Apprentice v3.4 (ENG and RUS): aiValueOfEvent's swap value with a town army
  (getSwapValue): two stacks trade places for ever (huge wrapping values make both trades look good), the original
  spins in doBestSwap (AiSwapValue's kSwapLimit).

## Numbers (H3_FULL)

`Diff_E2E_AiDays` (7 days): before (part 2) 13738 turns, 351 games alike all 7 days, 9 refusals (aiEnterTown 2,
findAllDestinations 3, doSwap 3, aiMarkDangerZones 1) + 31 rumour stops; after 13812 turns, 2657 days saved alike,
353 games alike all 7 days, 7 refusals, all the original's crashes or hangs (findAllDestinations 3, doSwap 3,
aiMarkDangerZones 1) + 31 rumour stops, no difference. `Diff_E2E_NewMapDays` (30 days): 391 maps, 10449 days saved
alike, 300 alike all 30 days, 21 newMap refusals and 91 rumour stops (unchanged). `Diff_E2E_SaveDays` (30 days): 209
saves, 5286 days saved alike, 147 alike all days, 62 rumour stops (unchanged). Sampled suite: 275 passed, 0 failed,
3 skipped; h3_unit 19 passed. H3_FULL of the combat, AI quick-combat, adventure-spell and terrain-cost tests: 47
passed, 0 failed.

## newMap's own refusals (21 maps, unchanged; each is the original's crash or an unknown read)

From Diff_NewMap_UserMaps / Diff_H3m_Objects (H3_FULL):
- loadMap (7): 5 maps with more seer huts than seerhut names: TSeerHut::read takes rand() % (names - huts), a
  division by zero at the first hut past the names (the GOG exe crashes; HD Mod fixes it: to be part of the HD mode);
  2 Chinese maps whose object refers to a template past the list (the original reads past the vector) or ends the
  stream (Diff_H3m_Objects now prints the object's template type).
- setWeeklyRecruits (2, tutorial maps): no free hero of the class the tutorial wants: the original writes
  heroOwner[156] and then sets up "hero 156", a hero record over the game object's fields after the heroes.
- processOnMapHeroes (4), randomizeEvents (2), starting bonuses (2), newMap end (2), not loaded (2): not diagnosed in
  this block.

# Part 4: newMap's own refusals, the pathfinder past the cost tables, Navigation past expert (2026-10-29, round `newmap-refusals`)

## newMap's 21 refusals (H3_FULL `Diff_E2E_NewMapDays`)

Diagnosed with a temporary trace of every `return kNotReproduced / std::nullopt` (a forced-include macro in a
separate build directory; `Diff_E2E_NewMapDays` now prints each map it skips and why).

Closed (9 maps):
- randomizeEvents (1 of 2, ASTRALIUM.h3m): a two-way monolith of subtype 8. The monolith cases index the teleport
  pools with the cell's signed subtype (`colour << 4`) unchecked; the pools are one run of 4-byte vectors from
  game+0x4e67c: slots 0..7 two-way, 8..15 one-way exits, 16 whirlpools, 17 gates, 18 gate pairs (`PushTeleport`). Slot
  19 holds the event record pointers and slot 20 the 8-byte monster identifiers, past them the game object ends: a
  slot outside 0..18 stays refused (the same map's one-way monolith of subtype 21 then stops it).
- processOnMapHeroes (4): heroes at (0,0,0) (the setups' x, y and z are signed bitfields). The cell left of them is
  cell −1: its type (+0x1e) is the dword 8 bytes before the cell array, the heap block's header, which Windows encodes
  with the heap's random key, so it is never a town (2^-32); emulated as "not a town". Cells further outside refused.
  The fourth (God Eater III) then met a hero setup with a secondary skill id past 0..27: giveSS (0x4e22d0) writes the
  level at +0xC9 + id and the order at +0xE5 + id, inside the record for any signed byte, re-reading what it wrote;
  done on the record's bytes (`GiveSecondarySkillBytes`).
- starting bonuses (2): a bonus artifact with the "acquire artifact" victory and an active player: newMap now calls
  game::CheckForArtifactWin (a met condition, which calls checkEndGame inside newMap, stays refused; none met).
  Diff_NewMapTail_UserMaps wires the same check (its one refusal, Taiji.h3m, is elsewhere and predates this block).

Left (12 + 2 that are not refusals), each the original's crash, hang or heap read:
- loadMap, seer huts (5: ASTRALIUM 2.0, Paragon Ultimate Edition x2, The Last Crusade, Rise of the Sun King): more huts
  than seer names, rand() % 0 in TSeerHut::read — the GOG exe faults (HD Mod fixes it: for the HD mode).
- loadMap, Chinese maps (2: Demon Realm, Legend of Fairy Sword IV): every object before matched the image's own
  readObject byte for byte; then both read a template index of 0xe8e1 / 0xe7e8 from the stream (the bytes look like
  GBK text) with 1017 / 1713 templates: the original reads ~4 MB past the template vector in the heap.
- setWeeklyRecruits, tutorial (2: Riddle #8, Crimson and Clover): no free hero of the class the tutorial wants, so
  getNewHero gives 156. "Hero 156" is game+0x4df18.. (heroAvailability, the pool masks, the artifact flags, ..., the
  sign, mine and generator vectors); its knowledge (+0x479) is byte 1 of the mine vector's end pointer (game+0x4e391),
  a heap address, and getMaxMana's result is written to heroAvailability[24..25]: not reproducible.
- newMap end (2: Hoard(Allies), Peacemaker): setCannedRumour draws r = 256 with all 256 rumours free and copies
  g_cannedRumours[256] — the dword after the table, unused .bss, 0 in the image (checked): strcpy from NULL faults.
- randomizeEvents (1: ASTRALIUM): the one-way monolith of subtype 21 above (past the game object).
- "not loaded" (2: Reunion (very hard), Тест 216): version 0x33 (WoG) maps; the header reader refuses them exactly as
  the original's does. Now counted as "header refused (as the original)".

## The pathfinder with costs past the tables

seedPosition's terrain costs read `HeroConstants`' windows (a Pathfinding level, Fly or Water Walk mastery past the
tables) instead of refusing. The cost functions were already exact; the parting came from the records: costs of up
to ~1.7e9 (Pathfinding 100, Fly 127) are kept in 16-bit fields, a wrapped cost makes a way round a loop look cheaper
again and again, and the original does not end:
- seedPosition: refused past 64 pops per record (`popLimit`; sound searches take a few);
- buildPath: the walk (record, previous order) repeats when the parents form a cycle of equal orders — the original
  loops for ever (pushing until memory runs out when the costs are under the limit); a record met again before the
  order falls is refused.
Generators: Diff_Pathfinder_* draw Pathfinding, Fly, Water Walk and Navigation levels past expert one time in six
(`HackedLevel`, one draw as before).

## Navigation past expert

getNavigationFactor indexes g_moveConstants.m_sea[] with the signed skill byte. The structure (0x698ae8) gives
land[21] before the table and the stables bonus (0x698ae4) before that, then the equestrian's gloves, boots of speed,
ocean guidance, sea captain's hat and lighthouse bonuses: levels -22..8 are emulated (`game::SeaMovement`); further
out are UI state and heap pointers (g_currentHero), refused. Diff_HeroState_Movement draws levels 4..8, -1, -5, -21,
-22.

## Numbers (H3_FULL)

`Diff_E2E_NewMapDays` (30 days): before 391 maps after newMap, 10449 days saved alike, 300 alike all 30 days, 21 newMap
refusals, 91 rumour stops; after 398 maps, 10659 days saved alike, 307 alike all 30 days, 12 newMap refusals + 2
WoG headers, 91 rumour stops, no difference. `Diff_E2E_SaveDays` (30 days): before 209 saves, 5286 days alike, 147
alike all days, 62 rumour stops; after: the same (nothing in this block touches loading). `Diff_E2E_AiDays` (7 days):
before 13812 turns, 353 games alike all 7 days, 7 refusals + 31 rumour stops; after 398 maps, 14066 turns, 2691 days
saved alike, 357 games alike all 7 days, 9 refusals (findAllDestinations 4, doSwap 3, aiMarkDangerZones 2: one more of
each of the first and last on the maps newMap now runs, at the same points as the known crashes; not diagnosed map by
map) + 32 rumour stops, no difference. Pathfinder H3_FULL: 8 tests green (synthetic 2867 searches, AI synthetic 3029,
maps 2028, AI maps 1840). Sampled suite: 275 passed, 0 failed, 3 skipped; h3_unit 19 passed.

# Part 5: the end-to-end tests toward 100% (2026-10-29, round `sad-burnell`)

## setSpecialRumour's uninitialized frame (the 91 maps and 62 saves that stopped at "the rumour")

Every map and save that stopped early in `Diff_E2E_NewMapDays` / `Diff_E2E_SaveDays` stopped at perWeek's special
rumour: the first attempt drew category 9, which has no case in getCategoryStats, so a living player's value is
setSpecialRumour's uninitialized `value[8]` (GOG 0x4cd170: `[ebp-0x38]`; the frame starts right below perWeek's
`esp` P, value[k] at P-0x40+4k). A probe (the image's getCategoryStats entered through a thunk that prints the
incoming array, the stack below the caller filled with a pattern first) showed what is there:
- nothing from above perDay: every slot is written inside perWeek's own subtree;
- value[7] (P-0x24): 0x61d365, _getptd's return address from SetLastError (perWeek's rumour roll random(1,100) ->
  rand -> _getptd, P-0x10..P-0x24: rand's and _getptd's return addresses, the pushed bounds 1/100, the last error);
- value[6] (P-0x28) and value[5] (P-0x2c): written by Windows inside SetLastError/TlsGetValue: perWeek's ebp and a
  word that changes from process to process (0xa721a33b, 0xf29745e4, 0x00000088 in three runs);
- value[0..4]: what the deepest earlier callees left: setRecruits' last call (return address 0x4c8679 and the hero id
  pushed before it), generator::grow's call (return 0x4b8ad0) and its callee's saved ebp (a stack address) and pushed
  `this` (a heap address), or other paths' words (-1, 0x2265a3aa, ...), depending on the map.
So the leader is decided by heap and stack addresses, Windows' own frame words and a per-process value: it is not
deterministic from the exe and the game state, and it differs between two runs of the original on the same save.
The port stays refused there by itself; `RumourContext::uninitializedStats` / `NewMapContext::uninitializedStats`
(nullopt: refused) lets a caller supply the array. The E2E tests take it from the image's own run — as they already
take the stack bits of packed points and the heap bits of monster quests — through `e2etest::RumourFrame` (a thunk on
the image's getCategoryStats keeping the first call's incoming array of each perDay): `Diff_E2E_NewMapDays` and
`Diff_E2E_SaveDays` now run the image's perDay first, `Diff_E2E_AiDays` runs it early from our rumour's request
(without touching `play::RunDays`). `Diff_NewMapTail_Rumours` writes chosen arrays (ties, negatives, −1, large
values) into the image's frame (its address learnt from the first call) and gives ours the same.

The playable engine needs a choice here later (any array is "a possible original"): not made in this block.
Made 2026-12-26 (`src/app/new_game.cpp`): eight different values. Equal ones, the zeros used until then, draw a second category each time.

## The AI refusals, map by map (`Diff_E2E_AiDays`, H3_FULL)

`H3_MAP_TRACE=1` prints each map and each refusal; `H3_IMAGE_ON_REFUSAL=1` then also runs the image's doAI (does the
original fault there too?). Diagnosed with temporary stderr traces on every refusal of the AI files (not committed).
Fixed (ports that refused where the original reads deterministic data):
- God Eater III, player 3 (aiMarkDangerZones): an enemy hero's empty slot (type −1) with a count of 0x02000100;
  experienceValueOfStack (GOG 0x4ca3b0) reads `akCreatureTypeTraits[-1].hitPoints`, static .data before the table
  (0x6703b8 − 0x28: −1). `CombatConstants::hitPointsBefore` (records −8..−1, checked against the image in
  Diff_Combat_Layout). The image's doAI ran there without a fault.
- Клинки Тумана (findAllDestinations, then the moves): keymaster tents, border guards and gates of colour 19.
  game::borderTentVisitFlags[subtype] is indexed unchecked: 8..13 read the cartographer masks (0x100, 0xbf, 0x40),
  14..16 the cartographers' flags, 17..19 the padding before the sign vector (the constructor never writes it; the
  game object is allocated at startup: 0); the tent's visit writes there. `adv::KeymasterBytePtr` /
  `KeymasterByte` (visit_state.h, `VisitState::padding4e375`), used by aiValueOfEvent (`AiEventWorld::visits`), the
  pathfinder (`SearchWorld::visits`), the hero's step (adv_step) and the visits (object_visit.cpp). The same map's
  monoliths of subtypes past 7: the pathfinder and the teleport (object_visit_moves.cpp) now index the pools as
  randomizeEvents' PushTeleport (slots 8..15 one-way exits, 16 whirlpools, 17 gates, 18 gate pairs).
Left, all the original's own crashes or hangs (8):
- buyCreatures / doSwap (4: Almighty fairies 2, Return of the KING CHI, Save a dying world 1.2, God Eater III
  player 6): normalizeAlignment's bitset<9>::test(-1) for a neutral creature with the Angelic Alliance throws
  std::out_of_range (the image's run under H3_IMAGE_ON_REFUSAL ends the process).
- findAllDestinations (3): Break In One Day (aiValueOfCombat's initializeCreatures divides by a stack's zero speed:
  type 147, the first aid tent), Magic Apprentice v3.4 ENG and RUS (doBestSwap spins).
- aiMarkDangerZones (1): Reversal 1.3 (the same division by zero speed: type 148, the ammo cart).

## Longer runs (`H3_E2E_DAYS`)

- NewMapDays 60 days: qzw.h3m stopped at day 34: a map rumour longer than m_currentRumour (char[0x12d]): strcpy runs
  on over the canned rumours' used flags (+0x4e546), deterministic: `map::StoreRumourText` keeps the buffer's 0x12d
  chars and writes the tail and the NUL into the flags; the save writes the C string through them
  (`map::RumourCString`), the load stores it the same way, the tavern shows it. Refused only when the NUL would land
  past the flags. Diff_NewMapTail_Rumours draws such texts one time in eight.
- AiDays 21 days: two buyBuilding refusals (Corruption.h3m day 17, Last Chance Allies.h3m day 13): a fort / capitol
  built with a hero standing on the town's entrance; game::convertObject reads the cell through getMapObject /
  getMapExtraInfo, which give a hero's cell the object it obscures (hero +0x0c when +0x06 is set, +0x14):
  `map::CellObjectType` / `CellObjectData` take the heroes (RefreshMapItemAppearance passes them).

## What is left

- `Diff_E2E_NewMapDays`: 6424….h3m (a Chinese map), day 6: the original faults in setCannedRumour (GOG 0x4ccf8c,
  strcpy from NULL: all 256 canned rumours free and r = 256 reads the dword after the table); ours refuses there too.
- newMap's own 12 refusals + 2 WoG headers (Part 4) — all the original's crashes, hangs or heap reads.
- Diff_NewMapTail_UserMaps' Taiji.h3m: an artifact search that never ends (every artifact of classes 2..16 banned):
  the original hangs (docs/findings.md); stays refused.
- The playable engine's choice for setSpecialRumour's frame (above).

## Numbers (H3_FULL)

- `Diff_E2E_NewMapDays` (30 days): before 398 maps, 10659 days saved alike, 307 alike all 30 days, 91 rumour stops;
  after 398 maps, 11916 days saved alike, 397 alike all 30 days, 104 special rumours sorted the image's frame, 1
  stop (the original's setCannedRumour fault).
- `Diff_E2E_SaveDays` (30 days): before 209 saves, 5286 days alike, 147 alike all days, 62 rumour stops; after 6270
  days alike, 209 of 209 alike all 30 days (77 frames).
- `Diff_E2E_AiDays` (7 days): before 14066 turns, 2691 days saved alike, 357 games alike all 7 days, 9 refusals + 32
  rumour stops; after 14125 turns, 2730 days saved alike, 390 games alike all 7 days, 8 refusals (all the
  original's), 32 frames, no difference.
- `Diff_NewMapTail_Rumours`: 11938 runs, 310 with category 9 on the first attempt, all alike.
- Longer: NewMapDays 90 days 397 of 398 maps alike every day (35736 days saved alike); SaveDays 60 days 209 of 209;
  AiDays 21 days 42335 turns, 8190 days saved alike, 390 of 398 games alike every day, the same 8 refusals.
- Sampled suite: 276 passed, 0 failed, 3 skipped; h3_unit green. Pathfinder H3_FULL: 8 green.
