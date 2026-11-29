# Call-graph completeness audit

Why: in `h3_game.exe` empty hero slots were drawn as hero 0 (Orrin) because the lobby's port called only part of
`playerData::init` and silently skipped the rest. No diff test caught it: the tests start from state the original exe
prepared. Such omissions are found systematically by comparing, for every ported function, the original's callees with
what our port calls.

Script: `tools/scripts/callgraph_audit.py` (Python only, ~5 s). Outputs in `re/audit/`:

| File | What |
|---|---|
| `missing_calls.csv` | every unmarked missing call: tier, kind, status, level, our function, file:line, original (GOG + name), callee (GOG, ENG, name), why |
| `marked_calls.csv` | the deliberate gaps found by their markers (below) |
| `ports.csv` | original -> our function (or module) |
| `summary.md` | counts by tier and status, the top of the list |
| `baseline.csv` | the accepted missing rows (original + callee); `--check` fails on any row not in it |
| `implicit.csv` | callees our types do implicitly (hand-kept, each with its reason) |

## How it works

- **The original's call graph**: direct calls of every GOG function from `re/match/features_gog.jsonl` (a Ghidra
  export). Indirect and virtual calls are not in it, so a virtual call is never flagged. Names from homm3-decomp's
  `VA(...)` markers (`src/*.cpp` only: `src/editor` and `src/campaign_editor` are other executables), else
  `re/match/homm3decomp_*.csv`. CRT, STL, EH and other compiler plumbing are ignored.
- **Our side**: a light C++ parser over `src/h3` and `src/app` (definitions, calls by name, comments by line). An
  original is attributed to our code by the addresses in comments:
  - `function`: the address is in the comment block right above a definition, on its signature lines, or above its
    declaration in a header;
  - `name`: the address is in a file-level comment (a module's header list) and a function of that module has the
    original's name (`advManager::moveHero` -> `MoveHero`); group comments over several declarations are split the
    same way;
  - `module`: only a file-level comment: the whole module (a header and its .cpp files; a .cpp without a header joins
    the longest header stem that prefixes it) is the port.
- **Addresses**: `GOG 0x..`, `ENG 0x..`, `RUS 0x..` name the build. A bare address is GOG when a GOG function starts
  there, unless it is the ENG twin of the address right before it (`moveHero 0x4805e0 (0x47ff00)`) or the name before
  it fits the ENG function; otherwise ENG, translated with `re/match/gog_eng_map.csv`. In a module whose header says
  "Reference is ENG SoD 3.2 HD" or "ENG addresses, RUS in parentheses" (the old modules) a bare address is ENG, and
  one in parentheses right after another address is its RUS twin; after any address read as ENG a parenthesized twin
  is RUS too (`save 0x49ae60 (0x49afb0)`).
- **Coverage** of a callee C of an original F: our port of F reaches (through our call graph: helpers that claim
  nothing, functions that claim F, overrides of a host interface's virtual) a function claiming C, or a comment inside
  the port or a helper it reaches names C, or a callback member whose comment names C is called (`w.aiEquip(hero)`
  with `// aiEquipArtifacts(hero) 0x433b40` on the member; also when the member is passed on, `Call(w.host->castSpell,
  spell)`), or C is in `implicit.csv`. A function claiming another original G is a leaf (G's callees are G's own
  audit) only when F calls G directly; when GOG inlines G into F (G is no direct callee of F) the walk goes through it
  like a helper's body.
- **Status** of a missing row: `unreached` (C is ported, this port does not reach it: the likeliest real omission),
  `unported` (C is ported nowhere), `near` (the port reaches the module porting C, not the function: usually our split
  differs from the original's), `mentioned` (C is only named in some unrelated comment).
- **Tier** (from the callee's name and homm3-decomp unit): 1 init/clear/reset/load, 2 state writes, 3 other logic and
  constructors, 4 UI and destructors, 5 sound/video, 6 network/debug/cheats. Rows are sorted tier, status, level.

## The marking convention

Every port names its original's address in the comment right above the function (not only in the module's header
list): `// advManager::doCombat GOG 0x4ad470: ...`. Then, for each callee of the original:

- **Called**: nothing more to do when the port calls our port of it (which carries its address).
- **Keep the claim's line free of marker words**: a comment line holding an address and a marker word (`skips`,
  `kNotReproduced`, `refuses`, `partial`, ...) marks a gap instead of claiming the address (readBlackBox and
  doEventWarriorTomb stayed unclaimed for this). Put the reason for a refusal on the next line.
- **Inlined**: name it with its address in a comment inside the port: `// Inlined here: armyGroup::load GOG 0x44aa40`,
  `// (the human battle: the host's humanCombat runs combatManager::setupCombat GOG 0x4639f0)`. A callback member
  stands for the original its comment names.
- **Deliberately left out**: a comment with a marker word and the callee's address:
  - `// not ported: <name> <GOG addr> — <reason>` (UI only, sound, video, network, platform, the real-time timer...)
  - `// stub: ...` in the function's header comment: the whole port is a stub, all callees are marked;
  - `// partial: <what is left> <addr>`, `skips`, `left out`, `ui only`, `headless`, `refuses`/`kNotReproduced`
    with the address also count as markers.
  Marked rows go to `marked_calls.csv` with the comment as the reason.
- **Implicit**: a callee whose whole effect our types give for free (`armyGroup::initialize` = `map::Army{}`) goes to
  `re/audit/implicit.csv` with its reason. Keep it short: a callee that writes state into an existing object is not
  implicit (the port must reset it explicitly where the original calls it).

## The rule for workers (also in docs/handoff.md)

Before reporting a block, run

    python -I tools/scripts/callgraph_audit.py --check

It fails when a missing row is not in `re/audit/baseline.csv` (a new or changed port skips a callee without calling or
marking it). For each new row: port the call, or mark the gap as above; only a row that is a false positive of the
script (wrong attribution) may be accepted with `--update-baseline`, saying so in the report. Rows that disappear
(fixed or marked) are fine; refresh the baseline with `--update-baseline` after a block so it only shrinks. ctest
runs the same check (`audit_callgraph`, when Python is found).

## Triage of the first run (2026-10-31)

First run: 2297 originals attributed (1457 to functions, 840 to whole modules only), 4693 of our functions; 5008
unmarked missing rows, 18 marked. Tier 1: 2 unreached, 8 unported, 48 near; tier 2: 65 unreached, 130 unported, 299
near. Tier 1 was triaged completely, tier 2 `unreached` at the function level by sampling.

### Real omissions found (fixed in this block)

1. **`App::ResetGame`** (`src/app/campaign.cpp`, game::resetGame GOG 0x4cecb0, the campaign scenario start) reset
   only each player's name and human flag instead of `playerData::init` (hero/town slots −1, counts, AI fields) — the
   same bug as the lobby's Orrin; and it kept the keymaster tents' visit flags (`memset(borderTentVisitFlags)`) of
   the previous game. Now `map::InitPlayerData` per player and `visits.keymasters = {}`.
2. **The campaign brief** (`src/h3/ui/menu/campaign_brief.cpp`, TCampaignBrief's constructor GOG 0x4590c0) did the
   same partial `playerData::init` ("the rest is not the lobby's"). Now `map::InitPlayerData`.

### Open omissions and gaps after the second triage (2026-11-01)

The first run's open list is closed or moved to the owning blocks below; tier 1 and tier 2 are triaged completely (see
"Second triage").

- **`CTurnDuration`** and **`advManager::open`'s visibility reset**: done by the adventure-windows block (its branch:
  `CTurnDuration` ported and wired, `resetAllPlayerVisibility` in open); the rows go when it is merged.
- **`oldmain`'s restart arm** (`app/oldmain.cpp`; TMainMenu::RESTART_ID = g_gameCommand 107, set by the scenario
  info's and the adventure options' restart): resetGame, then for a campaign CampaignHeaderStruct::load,
  SCampaign::applyBriefingChoice GOG 0x48b2e0 (`campaign::ApplyBriefingChoice` exists), the chosen player human and
  local, setupFirstPlayer and CampaignHeaderStruct::startScenario GOG 0x4894e0 (`App::StartScenario`); for a standard
  game the players' names and flags and the alignments kept, then newMap. Not wired: h3_game leaves the game to the
  main menu for every g_gameCommand (101 new game, 102 load, 107 restart, 108 main menu; `app/adventure.cpp` says
  so), where oldmain goes straight to that arm. A block of its own (app/oldmain.cpp, app/adventure.cpp).
- **`App::EndOfGame` against oldmain's end of a game**: completeCurrentMap, the congratulations, the next campaign
  window and the briefing match; differences: the won scenario's save (saveGame(1)), the epilogue and the campaigns'
  end videos are stubs; a scenario whose map score is already set skips the game (g_gameResultCampaignMapScored) in
  the original, not here; after the last campaign (19) the original falls through to its dialogReturn check where
  ours returns to the menu; lostGame's screen is a stub.
- **The start of a new game**: oldmain runs game::checkForTimeEvent and checkForTownEvent (and newday.wav) for NEW_GAME,
  RESTART and g_runStartEventsOnEntry; doNewTurn does not run there (startLocalPlayerTurn only in the network paths).
  h3_game ran play::DoNewTurn: fixed by the end-to-end-from-the-menu block on its branch (play::StartEvents,
  Diff_E2EMenu).
- **The human's first aid tent and catapult** (`combat/battle_loop.cpp` AutomateFirstAidTent, AutomateCatapult):
  the original returns 0 when !isComputerAction() and the hero has First Aid / Ballistics (the human aims them
  himself); ours always automated them. Fixed by the combat screen block on its branch (d566b22); the rows go when
  it is merged.
- **The cheats** (`checkAdvCheatCode` 0x402450): the host's, empty in h3_game; marked.
- Tier 1/2 rows left in the baseline: those in the other sessions' files at the time (the adventure manager and
  windows, `ui/combat`, `app/`, `window.h`, `next_player`, `battle_end`, `human.cpp`): UI callees (updateRadar,
  setEnvironmentOrigin, setHeroContext/setInitialMapOrigin of open), the network (sendIt, sendChat, setMenus), the
  loads' `near` rows of earlySetup's table initializers (`EarlySetup` reaches the modules; each table is diff-tested
  by Diff_EarlySetup*), resetRound in the combat managers (hidden and visible), and the rows listed above.

### Second triage (2026-11-01, worktree `audit-triage`)

Script fixes (fewer false rows, more precise attribution): the ENG-reference modules' bare addresses and RUS twins,
callback members passed on, the row names the function that claims the original, the inlined-original walk (above),
and a mechanical pass that put the GOG address on the function a module-level comment named (1472 -> 1681 originals
attributed to functions). Unmarked rows: 5007 -> 3577; tier 1: 60 -> 33, tier 2: 494 -> 75.

Real omissions fixed (diff-tested):
1. **advManager::doCombat's human branch never ran NewfullMap::notifyHeroDefeated** GOG 0x505d20: the "defeat a
   hero" quests never learned which players beat the hero. `adv::NotifyHeroDefeated`, new `Diff_NotifyDefeated`.
2. **A standard game's campaign record** (h3_game): NewMapGame's campaign 0 / map 0 instead of SCampaign()'s 21 / -1
   (saved as such). New `Diff_FreshGameCampaign`.

Inlined copies replaced by one port each (all equivalent to the callee; the diff tests of their callers pass):
armyGroup::add (`game::ArmyGroupAdd`, 4 copies), armyGroup::swap (`game::ArmyGroupSwap`, 3), hero::addToBackpack
(`game::AddToBackpack(h, art, slot)`, 4 copies incl. game::GiveArtifact's), hero::getPrimarySkillTotal (6),
town::isLegalBuilding (`game::IsLegalBuilding`, 7 sites), town::hasBuilding, hero::addSpell, visitedArena /
setVisitedArena, LossConditionStruct::heroKilled (ownership.cpp had its own checkForDefeatedHeroLoss), hero::hire's
copy of PlaceHeroInPlay.

Checked and named (`Inlined here`, an address on the port, or a marker), by class:
- tier 2 `unreached`: giveSS (LearnSecondarySkill), castSpell / tradeResources / heroLoses / claimTown callbacks,
  setDefaultText (the quest's virtual), the legacy SCampaign::load, removeGarrisonHero (doAI inlines
  determineHeroToMove's arm), changeGeneratorBonus (refused at map read: the towns are not modelled there),
  getCastleGrowthBonus, getMarketValue, getSpellLevel, getResurrectionSize, offsetToFront, findResurrectionTarget;
- tier 2 `unported`: the combat helpers ported under names only (canCastSpells, inCastle, isOutsidePlacementBoundry,
  calcNumLevelArchers, placeObstacle, computeSpellDamage, setMassSpellInfluence, markBerserkAreaEffect,
  summonElemental, ableToSummonElemental, addArmy, the AI spellcaster's getDamageValue / getMassDamageEffect /
  getAttackSkillValue / setMeleeEnemies), payForArtifact, rehomeCampaignHeroSetup, markCrossoverHeroes, setMapSize,
  canBuildDock, TRmgMapItem::write; UI / network / platform callees marked (updateRadar, setEnvironmentOrigin,
  setNetMsgHandler, kbChangeMenu, transmitSaveGame, sendHeroUpdate, sendHeroTownData, assignNetInfo, executive's
  managers, the resource manager's path and cache, TRmgTreasureGroup::reset's scratch terrain);
- tier 2 `near`: the claim functions in play (claimMine/Generator/Shipyard, heroKilled), the record writers
  (recordClaimMine/ClaimTown/EraseObject), getBuildCost(Array), removeArtifact(id), generator::grow, placeInMap; the
  remaining `near` rows are originals our ports split differently (the AI's value helpers, the combat simulation's
  kill / inflictMeleeDamage, army::moveTo, castCaliphSpell) — their callers' diff tests compare the whole result;
- the campaign brief: CampaignHeaderStruct::loadScenario / startScenario and ScenarioStruct::loadMapHeader /
  startScenario named on the brief's reader and the host's StartScenario;
- tier 3 `unreached` (193 function-level rows): pure reads (isHuman, getCell, isValid, formatString, GameTime::get,
  getCreatureTotal, ...) and the shared RNG / army helpers named under other modules (TPickANumber, sRand,
  armyGroup::dismiss); checked: checkForTotalCreatures / checkForTotalResources (doAIEvent's and perDay's copies match
  the original for their callers' contexts; named).

### False-positive classes (handled by the script or marked)

- Host callbacks (`steps.startTurn`, `w.humanCombat`, `hooks.autosave`): named with addresses at the call or on the
  member.
- The save reader inlines the original's per-list loaders (`ReadFullMap`, `LoadSavedGameData`, `ReadHero`,
  `ReadTown`): `// Inlined here:` lists added.
- The network client's arm of the lobby (`setupOrigData` in setupNewGameMode/LoadGameMode/ScenarioOptions): marked.
- UI-only callees in logic ports (`townManager::newStrips`, `army::loadResources`): marked.
- Lazy allocation and value-type construction (`searchArray::init/close`, `armyGroup::initialize`, the RMG scratch
  clears, string interning): `implicit.csv`.

### Limits

- Virtual and indirect calls of the original are invisible (no rows), and our calls resolve by name (a common name
  may over-cover).
- 619 originals are attributed to whole modules only (840 before the second triage): their rows are coarse. Putting each address above its function
  makes the audit precise; do that when touching a module.
- A mention counts as coverage: a comment naming a callee that the code does not really do hides a gap. Name a callee
  only where the port really does it.
