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
| `covered_via.csv` | callees covered by a checked `covers: ... via A -> B` chain (below) |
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
  nothing, functions that claim F, overrides of a host interface's virtual) a function claiming C, or a callback
  member whose comment names C is called (`w.aiEquip(hero)` with `// aiEquipArtifacts(hero) 0x433b40` on the member;
  also when the member is passed on, `Call(w.host->castSpell, spell)`), or C is in `implicit.csv`, or an `Inlined
  here` comment names C (not for sound/video), or a `host:` marker names C and a callback the port calls. A plain
  comment naming C gives no credit (since 2026-11-30). Calls resolve by name and by how they are called (`F(` free
  functions and the caller's class, preferring the caller's namespace; `x.F(` methods; `Q::F(` Q's class or
  namespace; `std::make_unique<T>(` and, since 2026-12-14, a local `T name(...)` / `T name;` / `T name{...}` call T's
  constructor only, a method of class T named T), so a free call no longer reaches same-named host methods or another
  module's function of the same name;
  the walk stops 4 calls deep (by-name member calls reach any class's method of that name, and the long chains gave
  false credit); a same-named method counts as an override of the port only when it claims no other original. A
  function claiming another original G is a leaf (G's callees are G's own audit), unless G is no direct callee of F
  and shares callees with F (GOG inlined G into F): then the walk goes through it like a helper's body.
  `--explain <GOG>` prints, for each callee of one original, what covers it and the call path.
- **Status** of a missing row: `unreached` (C is ported, this port does not reach it: the likeliest real omission),
  `unported` (C is ported nowhere), `near` (the port reaches the module porting C, not the function: usually our split
  differs from the original's), `mentioned` (C is only named in some unrelated comment), `host` / `covers` (a `host:`
  or `covers:` marker that does not check out).
- **Tier** (from the callee's name and homm3-decomp unit): 1 init/clear/reset/load, 2 state writes, 3 other logic and
  constructors, 4 UI and destructors, 5 sound/video, 6 network/debug/cheats. Rows are sorted tier, status, level.

## The marking convention

Every port names its original's address in the comment right above the function (not only in the module's header
list): `// advManager::doCombat GOG 0x4ad470: ...`. Then, for each callee of the original:

- **Called**: nothing more to do when the port calls our port of it (which carries its address).
- **Keep the claim's line free of marker words**: a comment line holding an address and a marker word (`skips`,
  `kNotReproduced`, `refuses`, `partial`, ...) marks a gap instead of claiming the address (readBlackBox and
  doEventWarriorTomb stayed unclaimed for this). Put the reason for a refusal on the next line.
- **Inlined**: name it with its address in a comment inside the port that says so: `// Inlined here: armyGroup::load
  GOG 0x44aa40`. The word `inlined` is the marker; a plain comment that only names the callee gives no credit (the
  strict rule, 2026-11-30, docs/parity-plan.md: a comment never stands in for a call). A sound/video callee (tier 5)
  cannot be inlined: it needs a call, `host:` or a gap marker. A callback member stands for the original its comment
  names (calling it covers that original).
- **Done by the host** (`host:`): `// host: <callback> — launchSample GOG 0x59a590` (a qualified name is fine:
  `w.host->eventSample`, `HumanTurn::eventSample`; the last name counts). The audit checks that the callback exists (a
  function or a callback member of that name) and that the port reaches a call of it; otherwise the row stays missing
  with the status `host`. Use it where the effect (a sample, a redraw, a dialog) is the host's and the port calls the
  host's callback, e.g. the level-up's `levelUp` callback that plays `nwherolv.82m`.
- **Covered through a chain** (`covers:`, 2026-12-11): `// covers: launchSample GOG 0x59a590 via EraseAndFizzle ->
  FizzleCenter -> FizzleCenterSound -> LaunchSample` (the address and `via` with the whole chain on one comment line,
  inside the port or in its header comment). For a call the port does issue, but deeper than the 4-call walk follows
  or through a port of another original that the walk treats as a leaf (GOG calls fizzleCenter directly, so
  `Visit::FizzleCenter` is a leaf of doCustomArtifact and its sample is not counted). The audit checks the chain: its
  first link is called from the port's reach, each link calls the next (by name), and the last link claims the callee
  (or is a callback member whose comment names it). A chain that holds covers the row (`covered_via.csv`, with the
  comment); a broken one stays a missing row with the status `covers` and what breaks (`X does not call Y`). The
  links are our function names (the last `::` part counts). A `covers:` line claims nothing, also at file level.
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

The baseline's `rule` column says where an accepted row came from: `old` (accepted before 2026-11-30), `strict` (a
comment used to cover it), `reach` (the narrowed call resolution and leaf rule exposed it), `host` (a `host:` marker
that does not check out), `later` (accepted afterwards). The P1 inventory (re/notes/parity-p1.md) works down the
non-`old` rows; a fix removes its row, a reworded comment (`Inlined here:` / `host:`) moves it to covered or marked.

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

### Tier-3 `near` rows (wave 10 block C, AUD-NEAR-10, 2026-12-15)

All 491 tier-3 `near` rows (409 logic, 82 constructor) are explained; 0 are left. Most were callees ported only at
module level: function-level claims now sit on their ports (the ai_event `Eval` evaluators, the AI purchasers and
spell values, the hero factors in battle_end.h / damage.h / hero_magic.h / hero_level.h, the RMG painters' and
zones' constructors, ...). The rest got `Inlined here:` (host-supplied localPlayer, formatString as Format/snprintf,
getCell's cell index, small reads), `covers:` chains, `host:` lines (GameTime::get as `Time`, the market, the disk
space) and a few gap markers. implicit.csv: memError (every site tests a failed `new`), searchArray's constructor,
baseManager's constructor, victor's freeimage, TRmgMapPosition's constructor.

Real differences fixed (diff-tested by their callers' tests): SCampaign::campaignComplete (App::EndOfGame was false
for no map scores; now campaign::CampaignComplete), writeHighScores' fileError box when HiScore.dat cannot be
written (the host's WriteHighScores), the hero list's town rollover type name (town::getTypeName: a signed char + 1),
the pit lord's scratch demon gets army::army's members (ConstructStack, no read member differed).

Audit lessons: an `Inlined here:` credits only the addresses on its own line (not a continuation line); an address in
the comment block above a definition claims it even in an explanatory sentence (ai_melee's fire shield, adv_cheat's
inlined list); the `Type name;` constructor rule now also sees the first statement of a body.

### Tier-3 `mentioned` rows and the lobby constructor's claim (wave 11 block A, AUD-MENT-11, 2026-12-15)

The 10 tier-3 `mentioned` rows are explained, no behaviour change:

- NewfullMap::zCell GOG 0x408770 in drawHeroPart / drawHeroPartShadow / drawBoatPart / drawBoatPartShadow /
  drawUnderlay / drawAdvObjShadow: getCell inlined in each original; CellOfPoint does it (`Inlined here:` in
  DrawHeroPart, DrawBoatPart, DrawUnderlay, DrawAdvObjShadow).
- TPoint<int>::operator+= GOG 0x4fa540 in recalcLineShape: it sat on an `Inlined here:` continuation line, which
  credits nothing; now on its own line (Step).
- CampaignHeaderStruct::freeData GOG 0x4887e0 in selectCampaign and loadCampaignList: memory only (the header's
  stream and bytes); `not ported:` at SelectCampaign and LoadCampaignList, as at Campaign::~Campaign.
- TRuntimeError::TRuntimeError GOG 0x49a0c0 in TGzInflateBuf's constructor: the TAllocationFailure of a failed
  512-byte new[]; `not ported:` (std::vector throws bad_alloc).

TSingleSelectionWindow::TSingleSelectionWindow GOG 0x579960 is claimed on LobbyWindow::LobbyWindow (it was claimed
only by src/app/win_wrappers' module comment). The callees the claim brought in: the window's members' constructors
(NewSMapHeader, SGameSetupOptions, SavedGameHeader: localHeader's SelectionHeader; CNetPlayerHandlerPlayer: the
seats' records), CLogFile::log GOG 0x404df0 (a bare ret in retail), getCurrentScenario (the host's
campaignScenarioCompleted), stopMouseThread's setPointer (`host: MouseThread`), the TFileVersionInfo destructor
(AppNetLobby::GameVersion's local). Four tier-4 widget constructors built through std::make_unique (bitmapBorder,
iconWidget, CHotspotWidget, textWidget) went into the baseline, as wave 10's BlacksmithWindow ones did.

getAvailableDiskSpace GOG 0x50c7a0 (GF-DISK-11) is ported as app::GetAvailableDiskSpace; it was a constant
0x7fffffff in App. Diff_AvailableDiskSpace compares it with the image (its GetDiskFreeSpaceA import hooked).
### Tier-1 and tier-2 `near` rows (wave 11 block B, AUD-NEAR-11, 2026-12-15)

All 5 rows explained, no real difference:
- CampaignHeaderStruct::loadScenario GOG 0x488810 -> load GOG 0x488880: load() returns true at once when the stream is
  set; the brief's constructor loaded the file (a failed load leaves the brief), so ReadScenarioHeader inlines it.
- townManager::doTownGate GOG 0x5d8480 -> setCommandAndText GOG 0x5c77a0: part of the inlined changeTown(1), which the
  town screen's TownManager::ChangeTown runs after Game::CastleGate returns (marked `ui only`, as the mouse threads).
- townManager::buyBuild -> town::getBuildCost GOG 0x5c1180: RunBuyBuild calls BuildCostList; the address now sits on
  its declaration (it was only in town_rules.h's module list).
- handleCastSpell -> army::setInsideAreaEffect GOG 0x43efe0: ClearAreaHighlights (the inlined clearAreaHighlights) is
  setInsideAreaEffect(0) over every stack without creatureImmobilized (0x200000 = kStackGone): no pose for 0,
  MarkRedraw = markCreatureEffect. `Inlined here:`.
- THallWindow::windowHandler -> town::canBuildDock GOG 0x5bf4e0: the hall's inline `boatX == kNoDock` now calls
  game::TownCanBuildDock (same result).

On original-freeze, `--decomp` listed 54 tier-1/2 `near` rows (51 after the same 5 edits there): they are the ones
the earlier triages explained with markers on master only (freeze takes behaviour fixes); none is open on master.

### Tier-4 rows: UI, host and destructors (wave 13 block B, AUD-UI-13, 2026-12-16)

All 688 tier-4 rows of the 2026-12-15 run (642 ui `near`, 17 `mentioned`, 3 `host`, 1 `unreached`, 25 destructor
`near`) are resolved; tiers 1-4 are empty, tier 5/6 went from 121 to 112 rows (none new).

Script rules added (each explains a whole class of rows the parser could not see; `callgraph_audit.py`):
- a constructor's initializer list calls the base and member constructors (kind `ctor`);
- base classes are parsed: an unqualified call in a method finds the class's and its bases' members first, and a
  `Base::F(` of a class that inherits F resolves to the bases' F (C++ qualified lookup);
- a local `T name(...)` or `std::make_unique<T>` runs `~T` at the scope's end (kind `dtor`);
- typed locals (`T x`, `T* x`, `T& x`): `x.F(` resolves to T's, its bases' and (a virtual call) its derived classes'
  F (kind `r:T`), else to any method;
- a class with no constructor of its own (`using Base::Base`, or the compiler's) runs its bases' constructors.

implicit.csv rows added: widget::~widget, CampaignHeaderStruct::~CampaignHeaderStruct, type_progress_bar's
destructor, TSubWindow::TSubWindow, the spellbook / view-army / sacrifice windows' destructors, textWidget::dim (the
folded empty function), Bitmap16Bit::~Bitmap16Bit, TRmgVoronoi::~TRmgVoronoi, type_random_map::~type_random_map,
GameSelectionHeadersStruct::operator= (all our defaulted or compiler-generated members).

Most rows were module-level addresses the name match attached to the wrong function (`open`, `main`, `update`,
`setText` of several classes in one header): the addresses now sit on their definitions. The rest are marked: the
window manager's and the mouse's calls through the host (`host:` lines), the turn hooks' screen updates, retail's
inlined helpers (`Inlined here:`, checked against the call sites in the GOG exe where the decompilation calls a
helper retail inlines: THeroScreenWindow::windowHandler's updateSlot, TOverviewWindow::windowHandler's
updateFlaggableIcons, TMultiPlayerWindow::OnSearch's deleteWidgets).

Real differences fixed (master and freeze):
- AdvWindow::~AdvWindow did not delete its widgets (TAdventureMapWindow's destructor calls deleteWidgets);
- ResourceDisplay::Update / Clear now draw through SubWindow::Draw as TResourceDisplay's do;
- Game::OpenScreen (advManager::open GOG 0x406fd0): setNoDialogMenus(localHuman), showProgressBar and the fade out
  before the screen, the fade in after it outside hot seat were missing;
- advManager::bvMessage GOG 0x416210 from the network lobby's save transfer reached only the log: App::bvMessage now
  shows it on the adventure screen's bottom view while the screen is open.

On original-freeze (`--decomp`) the same marks, script rules and fixes were carried (a 3-way apply; the freeze's
literals kept). The new rules exposed 7 rows there that master had marked earlier but the freeze lacked
(game::isLocalHuman, armyGroup::hasCreatures twice, getNumArmies, getLocalPlayerGamePos, getCreatureTotal, oldmain's
GetPalette / GetPalette24): master's marks were copied. Tier 4 is empty there too; the freeze baseline is 150 rows.

### Tier-5 and tier-6 rows (wave 13 block A, AUD-AVNET-13, 2026-12-16)

All 121 rows explained. Real differences fixed (h3_game, master and freeze):
- App::DoNormalDialog: videoPause GOG 0x5977a0 / videoResume GOG 0x597850 around the box, as normalDialog does (a
  playing video went on under the box). Diff_UiNormalDialogVideoPause.
- the messages nextPlayer / doNewTurn record without an answer (the new week's or month's, the death countdown's,
  waitForPlayer's without its screen) were never shown: AiTurnHooks::messageRecorded now shows each (normalDialog).
- doAI's first call, pollSound GOG 0x4ed490 (AiTurnSteps::pollSound).
- advManager::open's adjustSoundVolumes GOG 0x59a0c0 (Game::OpenScreen).
- doCombat's turnOffAIMusic GOG 0x4c6fd0 before a computer's attack on a local human ("under attack"): the battle was
  silent (m_playSounds stayed 0 from the computer's turn).
- processSearch's switchAmbientMusic GOG 0x59a1e0 after a human's Grail messages (SearchHooks::ambientMusic).
- the network chat: CChatManager::systemMsg GOG 0x553aa0, playerDropMsg GOG 0x553b60 and receiveChat GOG 0x554a20
  reached NetSession, which only logged them; they now go into the adventure chat (NetSession::Adventure hooks).

The rest are markers: the dialogs the logic records and the host shows (`host: answer` / `RunNormalDialog` /
`HelpPopup` / `rightClickHelp`, `ui only:` where the caller shows the returned text), the samples the combat screen
plays (`host: playSample / playSound / waitSound / WaitResourceSound / StackAdded`), the save transfer's video
(`host: SmackSetup / SmackStart / Close`), constructors the audit cannot follow (base initializers, inherited
constructors, locals' destructors: `Inlined here:`), the debug FPS chat line (m_debugShowFps, never set in retail) and
the CD drive's archive path (`not ported:`). sample::sample GOG 0x566da0 is claimed on SampleResource's constructor,
CChatEdit::CChatEdit GOG 0x5541a0 on ChatEdit's.

## The literal baseline of the replay viewer (2026-12-27)

`src/app/replay` came after the baseline and had none. Its numbers with a meaning got names (the pointers' frames, the key codes, the hashes, the
battle laboratory's odds and the file formats in `src/app/control`); the rest is accepted, since the rule is wrong for it:
- `pictures.cpp` (about 450): the corners of the signs drawn by the program, in a square of side 1. They are the drawing itself, as a
  .def file is; a name for each corner would say nothing.
- `panel_draw.cpp`, `panel_rows.cpp` (about 150): insets of one to four pixels inside a rectangle that has a name, and the size of one sign at its only place.
- `packing.cpp`, `store.cpp`, `file_tool.cpp`: the number of a word in a line, the bytes of a field at the line that reads or writes it.
The module may only go down from there, as every other.
