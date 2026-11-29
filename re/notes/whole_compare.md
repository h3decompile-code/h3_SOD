# Whole-structure comparison of the game state (wholecmp)

Block of 2026-10-31 (worktree `whole-struct-compare`). Why: `h3_game.exe` drew empty hero slots as hero 0 because the
lobby ported only part of `playerData::init`, and the lobby's diff test compared only the fields its author chose, so
the hero slots were never compared. The E2E tests compare saves byte for byte, which misses what a save does not hold.

## The helper

`tests/difftest/whole_compare.{h,cpp}`, namespace `wholecmp`.

- **Our side** goes through the mapping the save tests prove: `play::ToSaveState` → `savetest::ImageGame` (the image's
  layout in our memory) → `PutUnsaved` (the fields a saved game does not hold: the hero setups with their biographies,
  the disabled shrines and spells, game+0x90, the town setups, the tutorial byte, game+0x4e375..0x4e377, NewfullMap's
  hero placeholders, quest list and random dwellings, the monster identifiers, the players' shipyards).
- **Both game objects** are flattened by one layout table (`GameLayout()` and the record layouts) into pointer-free
  regions: a vector slot becomes its element count and its elements a region of their own, a string its length and
  its characters, a pointer to an object its "present" bit and the object a region (CObject pointers become indices).
  Every byte is compared unless the layout names it, with its reason.
- **The globals** the game uses are a region too: the current player, [0x69955c], the campaign flag, the map size,
  the week and month types and creatures, sRand's seed, aiExamineMap's statistics, newMap's flag, the lobby heroes
  and bonuses, and the tile vision buffer (`kGlobals`; `Options::globals = false` leaves them out).
- **The fields the shared model does not own** (`play::GameState::rest`): with a `GameState` they are compared; with
  only a `NewMapGame` they are read from the image (equal by construction) — except playerData's records when the test
  gives them (`Options::playerRecords`: the lobby's and the briefing's init writes them).
- Two ways to compare: `CompareGame` (equal states), `FlattenImage`/`FlattenOurs` before and after +
  `CompareChanges` (every byte either side changed must end equal: stands that keep only part of the image's game
  equal to ours, the lobby and the campaign briefing).
- `H3_WHOLE_DUMP=1`: every difference counted by place (indices left out) with an example, and the places the
  "unheld" rule excepted, printed at the end of the run (`[whole]`, `[unheld]` lines). `H3_WHOLE=0` turns the whole
  compare of `MapRun::Compare` off (debugging only). A pointer of the image that does not point at readable memory
  becomes a region named "(unreadable n bytes at <address>: state, protect)", i.e. a difference, not a crash. An
  object whose layout runs past the readable memory (a smaller object at the end of a committed heap page) keeps its
  readable prefix and ignores the rest.
- Quests: the layout reads 0x60 bytes, but only the creature quest is that large (experience, primary skills, be hero,
  belong to player 0x44, defeat hero 0x4c, defeat monster and artifacts 0x50, resources 0x5c). The bytes past the
  quest's class (by its vtable) are the heap's and ignored. Before 2026-11-03 they were read: when a small quest sat
  in the last bytes of the image's last committed heap page, the read faulted and the quest showed as "unreadable" —
  heap-layout dependent (Diff_NewMap_UserMaps' Attitude.h3m, Diff_E2E_SaveDays' GM1 saves, about one full run in
  three after the ai/spells/hero/armygrp block's tests shifted the image's heap).

## The exceptions (each with its reason in the layout)

Explicit:
- VC6 containers' allocator byte and pointers (the count is compared; the contents are their own region), pointers'
  values (the pointee is compared).
- NewfullMap+0x20 (the templates' DEF pointers: resource cache objects; Diff_NewMap compares them by name) and
  +0xdc..+0xf5b (the object library: earlySetup's, compared by Diff_EarlySetupFull and the library tests).
- The stack bits of packed points outside x:10, y:10, z:4: the heroes' position words, the monoliths', whirlpools',
  gates' and shipyards' points, the monster identifiers', the players' puzzle guesses, the event records' points (the
  original copies its callers' type_point slots).
- A cell's bytes +0x0a..+0x0b (not initialized by the original). All cells' draw lists are one region
  (`fullMap.cells.draws`: per cell with draws its index, count and entries).
- A map template's index +0x42 (CObjectType's copy constructor leaves it; only the library's templates get one).
- A town record's alignment padding (+0x0a, +0x15, +0x35..+0x37, +0x42..+0x43, +0xc1..+0xc3).
- A town setup's bitset<48> top bytes (+0x0e..+0x0f, +0x16..+0x17), its fort byte with custom buildings, its masks
  without; a hero placeholder's power for a hero other than -1; a random dwelling's factions when its town is set.
- The event records: the padding after the player byte (+0x05..+0x07), each class's alignment padding and the bytes
  past the class's size (move/teleport 0x18, claim 0x10, hide boat 0x18, show boat 0x20, erase 0x18, hide hero 0x10,
  show hero 0x1c, player death 0x0c, shroud 0x18; homm3-decomp event_record.h).

The "unheld" rule: our state is laid out twice, over memory filled with 0x00 and with 0xff; a byte that differs is one
the mapping does not write — neither the model nor the save holds it. Its places (newMap over the 52 sampled maps):
- the records' alignment gaps: objects +0x07, +0x0b; templates +0x12..+0x13, +0x41; treasures +0x11..+0x13; black
  boxes +0x11..+0x13, +0x4d..+0x4f, +0x5a..+0x5b; events +0x2f; town events +0x2f, +0x35..+0x37, +0x4e..+0x4f; random
  dwellings +0x09..+0x0b; signs, garrisons, rumours +0x01..+0x03 / +0x11..+0x13; mines +0x03, +0x3f; dwellings
  +0x02..+0x03, +0x59..+0x5b; boats +0x0b, +0x11..+0x13, +0x1d..+0x1f, +0x25..+0x27; creature banks +0x59..+0x5b;
  town setups +0x1a..+0x1b (and +0x06.., +0x55.., +0x6d.. where the reader does not write them);
- the quest objects: +0x05..+0x07 and the bytes past the type's fields (+0x44.. for types 1, 2, 8..10, past +0x4c for
  3, past +0x4d for 4, past +0x50 for 5, past +0x5c for 7): the allocation's previous contents;
- game-level: +0x00 (game::newGameWin, a heroWindow* with no located access), +0x91..+0x93, +0x1f456..+0x1f457,
  the campaign record's padding, the save name after its terminator, the grail's +7, +0x1f69e..+0x1f69f, NewfullMap
  +0xd9..+0xdb, +0x20acc..+0x20acf, the rumour text after its terminator, +0x4e646..+0x4e647, +0x4e674..+0x4e67b
  (armyWindow, and earlySetup's viewFrame: no game logic reads them), +0x4e7cc..+0x4e7cf (past the last member).
A new unheld place is printed by `H3_WHOLE_DUMP`; a field that should be in the model goes into it instead (as
`visits.padding4e375` did: the model held it but the mapping did not write it).

## The tests switched

- `MapRun::Compare` (newmap_stand.cpp): after its categories, the whole game object and the globals. Its first call
  after `Run()` gives our model the garbage newMap leaves in the image's game (`e2etest::AdoptGarbage`), as the E2E
  tests did. Every test built on MapRun is switched by it: the visits (`Diff_ObjectVisits` family through
  `Diff_E2E_AiDays` / `Diff_E2E_HumanDays`), the town actions (`Diff_Town*`), the AI tests, the new week, the
  ownership tests, the campaign starts, the adventure moves and windows.
- `Diff_NewMap_UserMaps` (its own comparers): the whole compare after them.
- `Diff_E2E_NewMapDays` / `Diff_E2E_SaveDays`: the whole compare after each day's save compare.
- `Diff_LobbyNewGame` / `Diff_LobbyRandomMap` / `Diff_LobbyLoadGame` and `Diff_MainMenuCampaignBrief`: changed bytes.
- `Diff_PlayerDataInit`: the whole 0x168-byte record (it compared chosen fields).

## What it found

- **playerData::init** (h3m_random.cpp `InitPlayerData`, the lobby and the campaign briefing): the port skipped the
  puzzle guess (x, y, z set to all ones), the visit flags (gardens, springs, corpses, lean-tos), the extra puzzle
  pieces, the starting hero count, **the death countdown (-1; h3_game left 0, so every human player's new turn showed
  the "days left" message)**, the town row's bytes past the model's 48 slots, placement help (1), quick combat, the
  income row and the rest of the AI block, clearNetInfo's DirectPlay id; and its strcpy of the default name left the
  bytes after the terminator, where the port zeroed them. The campaign briefing did only the name and the human flag
  (the hero slots stayed 0 there too). Fixed; `LobbyWorld::playerRecords` gives the lobby the saved game's records
  (h3_game: `state.rest.players`).
- **The campaign record's defaults**: `save::CampaignInfo` now starts as SCampaign::SCampaign (GOG 0x489500) leaves
  it (map index -1, campaign 21, -1 in the briefing choice, the region count and the crossover index): game::game and
  game::load's stack SavedGameHeader construct it so, and the load assigns it to the game even for a save without a
  campaign (ours left zeros).
- Test stands (not the engine): both sides now start from the same values where the original keeps a previous
  game's: the visits' state and the week/month globals before newMap (`MapRun::Run`, `Diff_NewMap_UserMaps`), the
  players' income row (part of the AI block newMap leaves; `AdoptGarbage`), the fields neither a save nor the load
  touch (`AdoptUnsaved`: hero setups, disabled shrines/spells, sRand's seed, the lobby globals, ...), the bytes
  game::load leaves as its allocation had them (`AdoptLoadGarbage`: CObject's random byte, quest value bytes past the
  type's read, move records' restore facing, the header's undefined bytes), a fresh boat record's stack fields
  (`AdoptRecordBits` in `MapRun::Compare`). Stands that keep copies in their own worlds now mirror them into the
  shared model (the AI stands' puzzle guesses, visit flags and obelisks; the town services' campaign flag; the lobby's
  local flags are ScreenWorld's; the briefing's map index is CampaignState's).

## Cost

About 18 ms per comparison (laying our state out twice, flattening three game objects, the per-byte compare). The
sampled suite does ~19 000 of them: ~22 min instead of ~17-20. `H3_WHOLE_DUMP` adds the per-place counts (slow).
The obvious saving left, caching the unheld masks per place instead of the second layout, does not hold: which bytes
the mapping writes depends on the state (a quest object's type decides how many of its bytes are written, a vector's
size which elements exist), so a mask cached by place would need the state's own key; the second layout stays.

## Later switches (2026-11-01, worktree `audit-triage`)

- The screen windows' stand (`tests/difftest/screen_stand.*`): `Screens::SyncGame` snapshots both game objects and
  `CompareHeroes` (called by the town screen, hero screen, map windows and visit windows tests after each run) then
  compares every byte either side changed (`CompareChanges`), after the heroes' own compare.
- `Diff_FreshGameCampaign`: the campaign record of game::game's fresh object against our default state (the record
  only: h3_game never plays a fresh game object; newMap and load are compared whole by their tests).
- The combat stands already compared the whole combat manager (`combattest::DiffWorld`: every field of
  combatManager, the containers by content); the damage tests (`Diff_Combat_Damage`, `Diff_CombatAttack_*` values)
  compare returned values of functions that write nothing.
- Not switched yet: the .h3m object readers (`Diff_H3m_Objects`, `Diff_H3m_*Synthetic`): they compare every list and
  every record field by field (`CompareLists`, `CompareTowns`, ...), not the game object; switching them means a
  NewMapGame around the read lists and a changed-bytes compare of the image's NewfullMap. A follow-up.
