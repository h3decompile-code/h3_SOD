# Branch coverage of the original (the verification block)

Goal: no branch of an original function we claim to port goes untested, including the ones taken only at rare or
out-of-range values. Three layers: coverage of the original's basic blocks (a gate), boundary values in the random
generators, per-function fingerprints against homm3-decomp (a triage list).

## Layer 1: which blocks of the original the diff tests reach

- `tools/scripts/ghidra/ExportBasicBlocks.java` (headless, `-readOnly`, on `/Heroes3_GOG_Complete.exe`) exports every
  basic block (SimpleBlockModel) with its flow and call targets, and every comparison with a constant.
  `branch_coverage.py import` stores them in `re/coverage/gog_blocks.csv.gz` (162290 blocks, 11515 functions) and
  `gog_cmps.csv.gz` (19705 comparisons).
- `tests/difftest/coverage.{h,cpp}`: with `H3_COVERAGE=<out.csv>` (GOG only) h3_difftest arms an `int3` at every block
  start of the loaded image (`H3_COVERAGE_BLOCKS`, default `build/coverage/gog_block_starts.txt` from
  `branch_coverage.py starts`). A vectored handler registered first restores the byte on the first hit, records the
  block with the test that reached it, and resumes at the same address: one exception per block, no change in what
  the image does. The file is rewritten after every test, so a crash keeps what was reached.
- Rules for stands under coverage (all current ones follow them):
  - read the image's code bytes through `cov::Byte` / `cov::ReadCode` (an armed block start reads as 0xCC);
    trampolines copy the original bytes;
  - a vectored handler added later with `first = 1` (`CallGuarded`'s FaultHandler) must pass coverage breakpoints on
    (`cov::Owns`);
  - exception dispatch writes below ESP: a stand that fills the stack with a pattern before calling the image calls
    `cov::Visit(entry)` first (newmap_stand, diff_newmap, diff_newmap_heroes, diff_town_state);
  - a child h3_difftest (Diff_E2EMenu's cases) inherits `H3_COVERAGE` and writes `<out>.<pid>.csv`
    (`H3_COVERAGE_OWNER`).
- Run: `tools/scripts/run_coverage.ps1 [-Full] [-Filter ...] -Cov build/coverage/x.csv -Out build/coverage/x.txt`,
  then `branch_coverage.py hits <x.csv> <x.csv>.*.csv [--replace]` and `branch_coverage.py report`.
  Never two runs in one worktree at a time. H3_FULL with coverage is ~2x slower than without: 100 minutes did not
  finish the suite, so it was run in passes (a filter of the tests not yet done) and the tail in sample mode.
- Validation: the sample with coverage gives the same result as without it (330 passed, 0 failed, 5 skipped), the same
  counters and the same per-test times.

## Results (2026-11-04)

| tier | functions | blocks | sample | sample + H3_FULL + E2E children |
|---|---:|---:|---:|---:|
| logic | 1477 | 49025 | 83.2% | 86.8% |
| ui | 962 | 49863 | 70.9% | 73.4% |
| sound/video | 18 | 438 | 32.2% | 32.2% |
| net/debug | 46 | 938 | 73.3% | 76.9% |
| all ported | 2503 | 100264 | 76.7% | 79.8% |

`re/audit/branch_gaps.csv` lists every block of a ported function that no test reached, with a reason (the script's
docstring explains them). Automatic tags: `error` (the block calls only throw / fatal-error functions), `visible`
(only messages, sounds, drawing, animation: the hidden-game stands cannot reach them, the visible stands must), and the
call-less blocks inside such a run. By-hand reasons go in `re/audit/branch_triage.csv` (function or address range).
ctest `audit_branches` (`branch_coverage.py --check`) fails when a ported function gains a gap not in the list:
a new port must come with its coverage run, or its gaps added with a reason.

Logic gaps by reason: open 4065, test 1208, visible 1179, error 32, host 10.

### Triaged so far (logic)

- Never reached at all (16 functions): the stands replace them with recorders (buyBuild, townGate, heroSwap,
  viewPuzzle, doTownTavern) or no stand gets there (dimensionDoor, town::operator=, the RMG's addObject and
  placeMonolithBorderGuard, handleMapEvent, campaignComplete, getBoatsBuilt). Each needs a direct diff test.
- Battles with a human side (doCombat, creatureBankEvent, combatManager::open / getControl): the E2E stands skip them.
- Sieges (army::attackWall with levels destroyed): no stand runs a siege.
- oldmain: only the default start runs (Diff_E2EMenu).

### Divergences found

- `Diff_H3m_NewMapRandom` failed in H3_FULL on master: a monolith of subtype 10 indexes slot 18, the gates' exits, and
  pushes its packed point with randomizeEvents' stack bits. The port was right; the test compared that point with
  the stack bits. Fixed in the test.
- `Diff_E2E_HumanDays` failed in H3_FULL on master: `Врата Грома2.h3m` (map 252), day 6, a computer's turn (player 5):
  we asked "assemble the combination?" (genrltxt 733, Ring of the Magi), the image did not. hero::giveArtifact asks
  only `game::getLocalPlayerGamePos()` (outside a hot-seat game g_localGamePos), and assembles silently for a computer
  owner; our AiTurn passed the current player as that local player. g_localGamePos outlives a map (the last human turn
  sets it), so the result depended on the maps run before (bisected with `H3_NEWMAP_FROM`/`TO`/`LIST`: map 16 and
  later ones needed). Fixed: `OwnershipContext::localGamePos` (AiTurn: `game::LocalPlayerGamePos` from its victory
  context, set by `AiTurn::SetLocalGamePos`), used by the town visit's and the pickups' giveArtifact. The E2E stand
  now sets g_localGamePos per map to a player drawn from the map's stream, so the branch is reached on every map and
  no longer depends on the order. H3_FULL HumanDays: 398 maps, all alike.

## Layer 2: boundary values

`branch_coverage.py boundary` writes `tests/difftest/boundary_values.inc`: per ported function (GOG) the constants
its comparisons use (1816 functions, 6936 constants). `bv::Field(functions, lo, hi)` replaces one draw in four by
K - 1, K, K + 1 of a constant of the named functions, or a type limit, kept inside [lo, hi]. Wired so far:
Diff_Combat_Damage's `RandomStack` (creature type, count, hexes travelled over the damage functions). The other
generators are the next step: town state, hero state, object visits, the RMG options.

## Layer 3: fingerprints

`tools/scripts/fingerprints.py` compares homm3-decomp's body of each ported function with ours: integer literals
(image addresses and trivial values left out) and branch counts. Outputs `re/audit/fingerprints.{csv,md}`: 2725
functions, 1034 with a score above zero (372 in logic). Noisy: a helper or a named constant moves a literal out of the
function. Use it to pick functions for a closer read, not as a gate.

## What is left

1. Triage the 4065 open logic blocks (the partly reached functions in `branch_coverage.md`, most missing first):
   per branch, a test case or a reason.
2. Direct diff tests for the never-reached functions above; a human-side battle and a siege in the stands.
3. Wire `bv::Field` into the other random generators, then rerun coverage and compare.
4. UI (13274 open blocks), sound/video, net/debug.

## Combat and AI files (2026-11-06, round `cov-combat-ai`)

Automatic triage from a CFG of the exported instructions (ExportInstructions.java on a copy of the Ghidra project):
blocks dominated by the "not quick" edge of `combatManager::isQuickCombat` (GOG 0x46a4a0) or by the target of the
inlined tutorial test (`g_game +0x1f69d`) are `visible`; blocks dominated by `g_remoteOn != 0` are `host`; inlined
std::sort past 16 elements on lists bounded by the 7 army slots and army::getName's negative-type arm are
`unreachable`; STL vector internals are `test` with a note. A triage range must stop at every other gap, not only at
open ones: `report` resets `auto:` rows to open before it applies the triage. Details in `docs/status.md`.

## The adventure decomp files' logic gaps (2026-11-06)

Scope: the open logic gaps of events.cpp, mapcell.cpp, hero.cpp, seerhut.cpp, advmgr.cpp, event_record.cpp,
town.cpp, kb.cpp, cursor.cpp, advspells.cpp, victorylossconditions.cpp, victor*.cpp, search.cpp, path.cpp (1607 blocks
at `06e87b1`, functions mapped through `re/decomp/left.csv`).

New tests:
- `tests/difftest/read_sites.h`: a MemoryMapFile that logs every read the image makes with its call site and two
  callers (the image's EBP chain; the read is built with a frame pointer). One cut per (site, callers) at the start of
  its first read reaches each loader's short-read exit and the callers' checks of the failure.
- `Diff_LoadGame_CutAtReads` (game::load, the three smallest saves, current and old versions, one made a campaign
  with a player's death record), `Diff_H3m_CutAtReads` (loadMap, small and spread maps), `Diff_SaveGame_FailAtWrites`
  (game::save with the first write of each site returning 0 and -1; the image's FakeWrite logs its sites the same way).
- Diff_ObjectVisits draws artifact prices, guards and resources; Diff_VictoryConditions draws every campaign and the
  (campaign, scenario, hero, artifact) cases of checkForDefeatedHeroLoss; Diff_LoadGame_Errors loads a death record.

Divergences found and fixed:
- doEventArtifact's price order (jump table 0x49fa6c): 1 = 2000 gold, 2 = Wisdom, 3 = Leadership (ours had 1 Wisdom,
  2 Leadership, 3 2000 gold; the AI's aiValueOfEvent had it right). payForArtifact with a resource past the seven names
  reads the exe's pointers beyond g_resourceNames: refused.
- The original's loaders that do not check their reads (TSeerHut::load, TQuestGuard::load, the quests' loads,
  readMapHeroSetups) go on with stack garbage after a short read; a cut there crashed the image (a garbage artifact id
  in setDefaultText, a garbage skill count writing past the hero setup). Ours refuses them now (`Reader::Unchecked`,
  readMapHeroSetups' filled locals) and the load stand no longer runs the image on what ours refuses.

Triage (`re/audit/branch_triage.csv`, one row per block, the scratch classifier's rules):
- error: C++ throws (bitset::_Xran, _Xlen, memError, ...) and the range check before them, operator new returning NULL.
- dead: the signed-remainder fix-up of a non-negative bit index, VC6 string internals of a temporary (c_str of an
  empty string, a shared reference count), push_back's middle-insert arm, the growth's sign check, base-class vtable
  functions no object uses (type_quest::save, type_event_record::load/save), checkLevel's timeout arm with a false flag.
- unreachable: artifacts that are no combination's part (their "worn inside a combination" check), secondary-skill
  specialties no hero has (Luck, Leadership, Scouting), multiplayer only (isMultiplayer, CTurnDuration, g_remoteOn),
  getTown/getHero of -1 where the id is never -1, a hero at the invalid point.
- host: the Victor image library's GDI and global-memory arms. visible: type_dialog_icon::set's captions.
- test (reachable, needs a case): the human player's input arms (doAdvCommand, processSearch, ...), movement arms,
  object visits' crafted cells, STL internals of the readers when the lists are not empty before a read, the replay
  of records a human's turn does not see, quest text variants, a few rare states per function.

## Round 2: the unreachable review, combat/AI files (2026-11-06, round `cov2-combat-unreach`)

- Every `unreachable` logic row was checked for a crafted input (hacked map/save/campaign/network values):
  - inlined getHero / getTown(-1) null arms: `dead` when the same register is tested just before (`TEST r,r; JL`,
    `CMP AL,0xff; JZ`, `CMP r,-1; JZ`) or is a loop counter; else `crash`: a hacked save reaches it (-1 inside
    playerData's hero list +8 / town list +0x40 within the count, a hero cell's extraInfo -1, a town cell without a
    town record, a town event's town byte -1, a capture/upgrade-town condition at a non-town, a hero record's own id
    -1) and the original dereferences NULL right after. Exceptions: type_record_move_hero / hide_hero::load store the
    NULL and go on (`test`, now tested; ours refused the save: fixed), computeDailyGold's hero-list arm is shadowed by
    numOfGivenArtifact which faults first (kept unreachable), setDefaultText's hero comes from the map as a byte;
  - the inlined player-index guard (outside 0..7 reads player 0): `dead` on loop counters and constants; kept where
    the index is g_netLocalGamePos or a seat a caller computes; getPlayerName's own guard is `test` (direct case);
  - army::getName's negative-type arm: `crash` (a type < -1 with a count in a hacked map; the battle reads the
    creature tables before their start; ours refuses at Deploy);
  - CTurnDuration / g_remoteOn arms: `host` (network play);
  - kept: std::sort past 16 on 7-slot lists, combination parts of the exe's table, specialties of the exe's table,
    VC6 string reference counts, a hero at the invalid point, Fly's minimum cost.
- Crash tests: run the image under `throwcatch::CallGuarded`, require EXCEPTION_ACCESS_VIOLATION and ours refusing;
  coverage records the block (its int3 fires before the fault).
- Edge dominance for `visible`: remove the not-quick edges of `CALL 0x46a4a0; TEST AL,AL; Jcc` from the function's
  CFG; gap blocks no longer reachable from the entry are visible (95 rows of the combat files).
- Left (to-do): the crash rows without a test yet (playerDead, campaign bonuses, victory checks, generator/claim,
  searchArray portals, setupShipyards, perWeek, town::swapHeroes/hire/placeInMap), raiseSkeletons' RoE arm and
  canCastResurrect's getResurrectionSize (`test` with notes), and the combat/AI files' open rows (193) and test rows
  (combatManager::open/getControl human arms, initiateSpell/viewSpells, the STL internals).

## Round 2: the adventure decomp files' test/open logic gaps (2026-11-06, round `cov2-adventure`)

Scope: the logic gaps with reason `test` or `open` of the functions of events.cpp, kb.cpp, advspells.cpp, mapcell.cpp,
seerhut.cpp, event_record.cpp, cursor.cpp and hero.cpp (1361 blocks at `60508de`; by file: events 535, kb 288,
advspells 169, mapcell 132, seerhut 86, event_record 71, cursor 57, hero 23).

New cases:
- `Diff_E2E_HumanSpells` (`E2eGames(true, true)` in diff_object_visit.cpp): the human E2E games on another quarter of
  the maps (offset 2), two days, 4..11 commands per round. Before each command the current hero learns spells 0..9 and
  gets drawn mana (the spells' costs ±1, -1, 999, 32767), movement (0, 1, 199..201, 299..301, the maximum, -1),
  Dimension Door casts (0..5, -1, 127) and Air / Water / Earth levels (written to the image's hero too); three
  commands in four press the spell button, Dimension Door is aimed within three cells of the hero and Town Portal is
  preferred; one cast in six runs with the boat's flag set (a hacked save's hero "in a boat" on land), cleared after
  the comparison. ~50 s sampled (60 s under coverage).
- Diff_ObjectVisits: event objects (type 26, which carry no entrance flag) visited through advManager::handleMapEvent
  on both sides with the one-time bit toggled; black boxes (RandomBlackBox: guards, experience, mana, morale, luck,
  resources, primary skills with their signed boundaries, the lists rewritten and shortened in place, the message
  emptied, one box in four with every reward), creature dwellings (RandomDwellingData: creatures, stocks with the
  int16 limits, owners), seer hut rewards (RandomSeerReward: every reward type with its boundaries) and satisfiable
  quests (SatisfiableQuest: no deadline, a reachable level, nothing asked, the hero, its owner) drawn on both sides;
  one visit in four goes to events, boxes, dwellings, seer huts, quest guards or artifacts.
- Stand fix (e2e_human.cpp): castSpell has two calls of viewWorld; CallPatch takes the first call in its range, so the
  second (View Air) ran the image's real viewWorld and faulted in Bitmap16Bit::FillRect. Both are patched now.

Divergences: none; every drawn case compared alike.

Triage from the instructions (`dumpbin /disasm /range:` on the GOG exe; scratch classifiers over the dump):
- dead: clear()'s copy loop (`mov eax,X; cmp eax,X; je`: erase(begin, end) moves an empty range); the growth's sign
  guard before operator new; push_back's in-place insert arm (`mov R,END; sub R,P; sar; cmp R,1; jae` with P a copy of
  END: the copy-backward branch and the fill of [P, end)); the resize arms of a non-empty list in readBlackBox (always
  a fresh local tempBox), loadBlackBox (fresh copies after clear + resize) and loadQuestGuardList (resize after the
  clear in NewfullMap::load); the exhausted search for the last occupied backpack entry after the entry at the index
  was checked occupied (removeArtifact, removeBackpackArtifact, addToBackpack, transferArtifacts); string reference
  counts (giveExperience, offerCombinationArtifactAssembly).
- unreachable: getExperienceBonusFactor's Learning specialty (no hero of the exe's table 0x678420 has it);
  obscureCell / restoreCell's getTown(-1) (a town cell's data is its id).
- error: initializeHeroSpecificAbilitiesTable's failed text load.

Left (needs its own block): advManager::doCombat's and creatureBankEvent's human side (setupCombat and the combat
manager's loop: a hidden human battle stand), oldmain's campaign / high-score / lobby flows (Diff_E2EMenu scripts),
moveHero's boat boarding and obscured cells (a crafted boat next to a human hero), summonBoat / skuttleBoat (water next
to the hero, boats in view), heroSwap (the swap window and the network message), the replay of a player-death record,
the hot-seat arms of checkEndGame / playerDead, the remaining STL arms of lists that do hold elements before a read
(game::loadRecordedEvents over a game with records, ~NewfullMap with filled lists, initMainClasses).
Results: scope 1361 -> 1164 test/open blocks; reached in the final sampled run: townGate 68/70, dimensionDoor 41/44,
handleMapEvent 22/24, castSpell 13/17, payForArtifact 13/13, generatorEvent 12/21, recordTeleport 12/14,
giveBlackBoxReward 10/16 and smaller ones (212 of the 1361 in that run). Sampled suite with coverage 372 passed, 0
failed, 5 skipped; logic 87.8% -> 88.4%.

## Round 2: rmg / game / townmgr / advmgr / customcampaign and the LOD/text/gzip readers (2026-11-06, round `cov2-rmg-game-town`)

Scope: the logic gaps with reason `test` or `open` of the functions from homm3-decomp's rmg*.cpp, game.cpp,
townmgr.cpp, advmgr.cpp, customcampaign.cpp, gzinflatebuf.cpp, text.cpp, lodfile.cpp, resourcemanager.cpp and
textresource.cpp (1269 blocks at `60508de`; none of them is `open` now, 948 stay `test` with the input they need).

zlib 1.1.3's inflate, ported literally (`src/h3/res/zinflate.*`), now under TGzInflateBuf, gzread and the LOD and
network uncompress. The earlier one-shot decoder (`h3/res/inflate`, kept for a few tests) agreed with the game only
on good data. What the game's inflate does on damaged data and the old decoder did not:
- a distance past the start of the output is no error: the copy reads the window's calloc'ed end (zeros);
- an incomplete literal/length or distance code is an error unless its longest code is one bit; a missing
  end-of-block code is not checked;
- it decodes ahead of the caller's output into its 32K window, a symbol only when all of its table's lookup bits
  (9/6 dynamic, 9/5 fixed) or the fast loop's ten input bytes are there - this decides how far a cut stream gets and
  in which call (which TGzInflateBuf underflow, which gzread) a corrupt spot shows;
- a cut stored block gives its bytes (the old decoder gave none and sent gzread's model into a buffer-doubling loop).
Not reproduced: CVE-2002-0059 (a dynamic block whose trees need more than MANY = 1440 entries: Z_MEM_ERROR, then
1.1.3 frees the code lengths twice).

New tests and what they reach:
- `Diff_GzInflateBuf_Malformed`: the image's TGzInflateBuf ctor / xsgetn / dtor over a fake source streambuf (VC6
  basic_streambuf's 13 slots; xsgetn and seekoff are the two it calls), TDataError caught by throw_catch.h. The raw
  mode (no magic) is found by a `throw false` the ctor catches itself: the stand stops at the throw and does the
  catch's work (one put-back unless the source was empty, m_ok = 0), then the reads and the dtor run in the image.
  Reads ours marks Endless() (after the stream end with input left the original loops forever) are not asked.
- `Diff_ZlibInflate_Stream`: inflate in random input/output pieces with every flush kind over damaged zlib and raw
  streams, uncompress with exact/short/large buffers, the fixed tables against the image's .data.
- `Diff_Gzip`: cuts anywhere and damaged deflate data.
- `Diff_Texts_Damaged`: every earlySetup text loader with its file missing (the LODs hidden through
  LODFile::opened, ours an empty LodSet), empty, cut, with rows of fewer cells, empty rows or extra lines, put on
  disk under g_resourcePath (ResourceManager::SetPath), which loadText / loadSpreadsheet read before the LODs.
  A file shorter than a loader takes reads past the line / row vector in the original (no count checks): not run.
  MessageBoxA hooked (reportMissingTypedResource's box: an unhooked run hangs on a real dialog).
- `Diff_LodFile_Open`: LODFile's ctor / open / getItemIndex / read / clear / dtor over malformed archives.
  Entries past a short read are, in the original, copies of resize's `T()`, which VC6 leaves uninitialized for a
  POD (stack garbage): not compared.
- `Diff_TownBuyBuild`: townManager::buyBuild with its real TBuyBuildWindow on the screens' stand (the recorder
  taken off; the entry's coverage int3 put back, its handler restores the byte again on a hit).
- `Diff_LoadGame_OverLarger`: loads over a bigger game (grown pools, rumours, longer texts, then empty rumours).

Port bugs fixed: the inflate differences above (TGzInflateBuf, gzread, LOD and network uncompress);
initializeDwellingText refused a row without cells; LodArchive::Open reset the header before its unchecked read (the
original keeps the constructor's "LOD"/500/0 or the previous open's bytes); LodArchive::FindIndex on a closed archive
read past its entries.

Found, not compared: the original's TTextResource parse corrupts its heap on a Credits.txt whose quoted multi-line
cell gets CR LF lines inserted (ours parses it safely).

Triage method: dumpbin /disasm of the GOG exe (VS 2019's, `/range:a,b`) per block. Dead: c_str of an empty string,
erase of an empty tail, resize of a vector a new object always holds empty, push_back growth the widget counts never
meet, the pools' shrink arms (NewfullMap::load clears them before game::load reads them), rows without cells (an empty
line gives one empty cell). Error: new returning NULL, Z_MEM_ERROR. A `test` row in branch_gaps.csv keeps its reason
through `report` (triage applies to `open` rows only): set it back to `open` before `report` when the triage changes.

## Round 3: the crash rows, hacked values, viewSpells (2026-11-07, round `cov3-logic`)

Crash tests: the original dereferences getHero / getTown(-1)'s NULL; the image runs under
`throwcatch::CallGuarded` and must fault with EXCEPTION_ACCESS_VIOLATION, ours must refuse (`throwcatch::g_faultAt`
now keeps the fault's EIP for the messages). 39 of the 81 crash blocks without a test are reached now (4 more proven unreachable):
- `Diff_VictoryNullListIds` (newMap stand): checkForArtifactWin (the campaigns' own scenarios and the plain loop),
  checkForTotalCreatures (hero and town loops), checkForUpgradedTown at a point without a town,
  checkForGrailBuildingWin, playerDead (the -1 the first hero it deallocates), game::claimGenerator (the old owner's
  list: the inlined removeBonus; the new owner's: generator::updateBonus), game::claimTown (a dwelling of the town's
  owner).
- `Diff_Campaign_BonusNullIds`: getCampaignBonusHero(-3), the creature bonus (its town scenario, its hero list after
  a chosen hero with a full army, its town list), the building bonus (the every-town scenario, the first town).
- `Diff_Campaign_CompleteMap`: one case in eight with -1 in the first human player's hero or town list.
- `Diff_Campaign_Start`: one round in four puts -1 first or last in every player's hero list and gives the pools
  artifacts the scenario takes (giveCrossoverArtifacts' offer); a refusal of ours counts only when the same call
  without the -1 runs; otherwise both run (the image guarded) and compare.
- `Diff_LoadGame_Errors`: a save with a hero cell whose data is -1 (setupShipyards' restoreCell on NULL);
  `LoadStand::LoadFault`.
- `Diff_NewWeek_UserMaps`: last on every map, perWeek over a hero cell -1 or a living player's town list with -1.
  Ours asks the image's getCategoryStats (the rumours) on that path: guarded there too, a fault is a refusal.
- Pathfinder: `SearchArray::refusedOnNull` (ours, diagnostic) marks a refusal at the original's NULL (a getHero /
  getTown of -1 as the first undefined step); RunWorld then runs the image's seedPosition guarded. The synthetic
  worlds get a monolith exit holding a hero cell -1, or a Town Portal hero whose list starts with -1, one in six:
  enterTown, checkTownPortal (both arms), enterLith.
- `Diff_TownNullHeroIds`: town::placeInMap(-1), removeGarrisonHero and hire of a hero record whose own id is -1,
  swapHeroes without a visiting or a garrison hero.
- `Diff_Economy_NullListIds`: nextHero's second loop (the current hero last, the -1 first).
- `Diff_CombatAttack_LuckMorale`: getNecromancyFactor over the owner's town list with -1.
- `Diff_NewMapNullTown`: a capture-town victory at no town (validateVictoryLossConditions; the condition's bytes
  found by the image's read sites, an upgrade-town condition rewritten to capture-town); `MapRun::RunImageFaulting`.

Other cases: `Diff_CombatHuman_ViewSpells` (combatManager::viewSpells against ours with TSpellbookWindow and DoModal
stubbed: no hero, a spell cast with and without the debug flag, the anti-magic garrison, the Orb of Inhibition,
cursed ground, the Recanter's Cloak; the stand's WriteWorld does not write the debug flags +0x13d74, the test does);
`Diff_AiHireHeroes` gives heroes without an owner a hex-edited Knowledge (replaceRecruit's inlined getMaxMana
clamps) every third round.

Triage: `branch_triage.csv` held a stale `unreachable` row next to the round-2 `crash` row for 60 blocks (a merge
union; the stale one won in `report`); dropped, and the gap rows set back to open so the crash reason applies.
Proven unreachable instead of crash: claimTown's second generator sweep (the first reads the same lists and faults
first), checkForArtifactWin's combination loop (the plain loop over the same list faults first), generator::initialize's
two sweeps (the town lists at map load come from newMap itself). host: the force-feedback mouse's set-up
(t_initializer, 48 blocks) and getDriveArchivePath (the CD drives, 17). test with the input named:
SavedGameHeader::load's open-by-name arms (a save file on disk), randomizeEvents' black-box arms (a map with 65531+
black boxes, the cell index read as a negative short).

Port bugs fixed:
- getCampaignBonusHero(-3): a -1 before any hero is passed over in the original (no best yet: NULL becomes the best
  and the next hero replaces it without a comparison); ours refused every -1. Diff-tested (both run and compare).
- PlaceHeroInPlay indexed the heroes without a range check: a hero record whose own id is -1 (removeGarrisonHero,
  swapHeroes) was undefined behaviour in ours, not a refusal.
- TownHire placed the hero by the record's index; the original places newHero->m_id (a hacked record's id names
  another hero). From the asm; the case where the id names another hero has no diff test yet.

Found, not fixed (left as follow-ups, the probes are not in the suite):
- A header with a hex-edited victory type (the rest read misaligned): in 17 of 182 cases the image's header read
  faults at GOG 0x54d195 (function 0x54d120) where ours returns -1 (a clean failure). Ours should refuse there, or the
  fault is a divergence of the reader: to examine.
- Diff_NewMap_UserMaps with a hex-edited Knowledge (<= 0 or > 99) on a third of the heroes before the nine days: the
  image throws a C++ exception and aborts in a later step of the days (the throw's return address 0x5d305b, inside
  townManager::doSkeletonTransformer's range by the block table; not pinned down). perDay's clamp arm (0x4c83fd)
  stays `test`.

Left crash rows (38 blocks, each needs its stand): army::getName's negative creature type in the battle (16: a
battle stand with a stack of type < -1), advManager::moveHero / validMove / processMapSelect / setTownContext /
doEventHero / townEvent (the adventure input stands), game::processOnMapHeroes, checkForTownEvent,
giveTimeEventReward, nextPlayer, convertObject, hero::deallocate (a boat whose hero is -1),
NewfullMap::calculateCellExtra, town::destroyExtraCapitol, getLegionBonus, placeStartingHero.

Results: the sampled suite with coverage 387 passed, 0 failed, 5 skipped (the tests changed after it: rerun alike,
5 passed); h3_unit 21/21; `branch_coverage.py --check` passes; `callgraph_audit.py --check` fails on 30 rows of
`src/h3/ui/menu/multiplayer_window.cpp` that already fail on the base commit `aef626c` (the network worker's area).
Logic coverage 88.3% -> 89.1% (46586 -> 47011 blocks); logic gaps: test 2964 -> 2739, open 461 -> 373, crash 38,
unreachable 221.

## Round 4: hacked header reads, the crash rows' stands (2026-11-07, round `unruffled-sutherland`)

The two hacked-value divergences round 3 left:
- **Victory type** (round 3: the image faults at GOG 0x54d195 in 17 of 182 probes, ours returned -1). A hex-edited
  victory type reads the rest of the header misaligned. Two things fault in the original:
  - the hero placeholder count (a dword read after the allowed heroes) becomes huge: the loop pushes one byte per
    count (vector<HeroId>::insert GOG 0x54d120); the growth asks VC6's operator new for ever larger blocks until it
    returns NULL and the copy into it faults at 0x54d195. Where depends on the test process's heap: the growth to
    2^28 entries (1 GB next to the 512 MB block) always failed, the ones to 2^26 and 2^27 failed or not with the
    heap's fragmentation (H3_GROWTH_PROBE prints the image's outcome per power of two). Ours: counts above
    `kPlaceholderGrowthLimit` (2^24) return `kHeaderRefused`; a count that runs past the end of the data returns -1
    at once (every later read returns 0, the custom heroes' count stays 0, the closing 31-byte read fails) without
    building the vector; a stream error (-1 reads) fills the rest with the last byte.
  - a length-prefixed string (the custom heroes' names) gets a length of ~4 GB: readLengthPrefixedString (GOG
    0x485d90) resizes the string (VC6 _Grow) and zero-fills `length` bytes with `rep stos` at 0x485e31 into what the
    allocation gave: a fault, or (seen in the stand) a heap overwritten so far that the next malloc faulted in the
    image's small-block heap. Ours: `kHeaderRefusedUnsafe` (also for a player slot's hero list past 0x10000 and a
    slot name past its buffer); a test must not run the image there.
  - `Diff_H3m_HeaderHacked`: every 9th map (every map with H3_FULL), the victory type set to 0..13, 0x7f, 0x80,
    0xfe and a random byte (the type's position found by the 0xFE probe on our reader), the placeholder count set
    to 0x10000, 0x10001, 2^20, a random 24-bit value, and on every fourth of those maps 2^24 + 1, 0x7fffffff,
    0x80000000, 0xffffffff and a random dword. 187 cases: 130 read alike, 31 failed alike, 22 image faults where
    ours refused, 3 counts in the heap-dependent range where the image ran through (allowed up to 2^28), 1 unsafe
    case not run. The image runs under CallGuarded; after a fault the test frees the vector's old block (it holds
    up to 512 MB).
- **Hex-edited Knowledge in the days** (round 3: the image threw near 0x5d305b): not reproduced. With the heroes
  written through `WriteHero`, perDay runs alike on all 398 maps under H3_FULL (Knowledge <= 0 or > 99 on a third of
  the heroes; perDay's getMaxMana clamps both ways); round 3's probe most likely wrote the field by hand at a wrong
  offset. Diff_NewMap_UserMaps now gives every third map those values. `throwcatch::g_throwFrom` keeps the
  throwing site of an image throw for such probes.

The crash rows (38 at the start; the original dereferences getHero / getTown(-1)'s NULL or reads past a table):
- army::getName's "" arm for a creature type below 0 (16 rows): **not a crash** — getArmyName returns "" and the
  attacks read the stack's own copy of its traits. New `Diff_CombatAttack_NegativeType` (doAttack(dir),
  doAttack(target), rangeAttack(), rangeAttack(target) with the attacker, the target or both of a type -2 .. INT_MIN):
  ours runs in 628 of 691 cases and compares alike with the image; where ours refuses (a read of the table before
  its start) the image runs guarded (31 faults). Diff_CombatAttack_Abilities gives a third of the targets such a
  type (the ability messages). 7 of the 16 sites reached; the rest are `test` (each message site's own case).
- town::destroyExtraCapitol: -1 first in the owner's town list (Diff_TownRules; 28 cases, the image faults, ours
  refuses).
- town::getLegionBonus: **not a crash** (the hero pointer is tested): a town's entrance cell made a hero cell -1 in
  Diff_NewWeek_UserMaps' getGrowthRate loop (431 towns alike).
- hero::deallocate: the row is the inlined restoreCell of a hero standing on a town entrance whose kept cell data
  is -1 (not a boat): Diff_HeroLossAndTownClaim (15 cases, the image faults, ours refuses).
- game::convertObject: destroyExtraCapitol over the town's own entrance cell whose data is -1 (Diff_TownRules;
  5 cases, the image faults, ours refuses).
- game::processOnMapHeroes (both rows): a hero setup id -1 on and off the map (Diff_NewMapHeroes_Maps).
- Proven unreachable from the asm: advManager::validMove 0x481e97 (getMapObject of the same hero cell, called at
  0x481e86, faults first), NewfullMap::calculateCellExtra 0x505a8e (the inlined getMapObject reads [NULL+6] at
  0x505a67 first).
- `Diff_TownNullHeroIds`: town::hire of a record whose own id names another hero (round 3's port fix, now
  diff-tested: both run and the games compare whole; 7 alike, 3 refused by ours where the target hero is placed).

Left crash rows (each needs its stand): advManager::moveHero (3), processMapSelect, setTownContext, doEventHero,
townEvent (the image's real advManager functions run only in the E2E stands), game::nextPlayer,
giveTimeEventReward (campaign 8 map 0 on its day), checkForTownEvent,
TCampaignBrief::ScenarioStruct::placeStartingHero. The logic `test` / `open` rows of the big files (step 3 of the
brief) were not started.

Results: the sampled suite with coverage 391 passed, 0 failed, 5 skipped; `branch_coverage.py --check` and
`callgraph_audit.py --check` pass. Logic coverage 89.1% (46992 -> 47007 blocks); logic gaps: crash 38 -> 12,
unreachable 221 -> 223, test 2739 -> 2748 (the getName sites and getLegionBonus moved from crash), open 372.

## Round 5: the last crash rows, loads over a bigger game, old one-byte hero ids (2026-11-07, round `great-chandrasekhar`)

The 12 crash rows round 4 left (the original dereferences getHero / getTown(-1)'s NULL; the image runs under
`throwcatch::CallGuarded` and must fault with an access violation where ours refuses):
- `Diff_E2E_HumanCrashProbes` (new; `E2eGames(true, false, true)`): every sampled map, one day, one probe per map,
  the kinds in turn, a skipped kind tried again on the next maps (up to three times):
  - 0 `setTownContext(-1)` (0x41788b; the image faults at 0x4178a4);
  - 1 a move onto a town cell -1 next to the hero (moveHero 0x480e42; faults at 0x480e5b);
  - 2 a move onto a hero cell -1: the image faults in NewmapCell::getMapObject (0x4fce58) before doEventHero, ours
    refuses in moveHero (kept as a crash case, it reaches no new block);
  - 3 a town cell naming one of the player's towns at a point where no town stands (townEvent's getTownId -1,
    0x4ab019; faults at 0x4ab056);
  - 4 -1 appended to the other players' town lists at the end of a human turn (nextPlayer's garrison sweep 0x4c7473);
  - 5 the first town event's town byte 0xff, due on day 1 or every day (checkForTownEvent's two date arms 0x4cdae2,
    0x4cdb26, in the next player's doNewTurn);
  - 6 campaign 8's scenario 0 on day 36 (g_inCampaign, the campaign index and map, the date) with a due time event and
    -1 in the first human's town list: giveTimeEventReward's population event (0x4cd8a8);
  - 7 no crash: the first doNewTurn's messages on both sides (a new week or month of every kind, the hacked week type
    3, the death countdown -1..127, a custom player name).
  The moves first seed the route towards a blocked cell (showRoute on both sides: the search runs to its end, so the
  move's seedTo does not search the hacked cell again), then hack the cell; the target is never south of the hero
  (a step south onto a trigger needs enterableFromNorth).
- `Diff_AdvManagerInput`: one case in 25 (its own stream) clicks a hero cell -1 while the local player's current hero
  stands on the other level (processMapSelect 0x40aa55): 66 cases, the image faulted, ours refused.
- `Diff_ObjectVisits`: one subterranean gate visit in two with the paired exit made a hero cell -1:
  getUndergroundGateExit returns it without reading the hero, doEventHero's getHero(-1) is NULL (0x4a281b); 10 cases;
  the map ends after the case.
- Proven unreachable (homm3-decomp and the asm): moveHero 0x480d9e (validMoveWithEvent, called first for the same
  trigger cell, reads getHero(-1)->m_flags for a hero in a boat) and 0x480e99 (the first getTown(-1)'s owner read at
  0x480e5b faults first).
- placeStartingHero 0x487082 stays `crash` with a corrected note: getStartingHeroId never returns -1 itself; with no
  hero to hire it returns heroArray[0] of its uninitialized stack array (unknown memory). A campaign pass with every
  heroMayBeHiredBy cleared showed the image running on with the stack's value (or faulting elsewhere) where ours
  refuses (createTownHeroes, placeCrossoverHeroes): not a comparable case, the pass was dropped.

Port bugs fixed:
- `play::NextPlayer`'s garrison sweep indexed the towns by a town list entry without a range check (a hacked save's
  -1: undefined behaviour in ours); now refused at the original's NULL (0x4c7473).
- `GiveTimeEventReward`'s campaign population event did the same (0x4cd8a8); the refusal now goes up through
  CheckForTimeEvent / CheckForTownEvent / StartEvents / DoNewTurn (they ignored a failure of the time events before).

The big files' test rows (step 2):
- NewfullMap::load clears every list before its readers (loadMapObjects, loadBlackBoxList, loadTreasureList,
  loadMonsterList, loadQuestGuardList, loadTimedEventList, loadTownEventList; read() likewise before readMapObjects),
  so resize(count)'s shrink arm (count compared unsigned below a size of 0) never runs: 10 erase blocks
  `unreachable`. `Diff_LoadGame_OverLarger` now grows the treasures, monster messages, black boxes, town and timed
  events and the records too, and loads the grown save with those lists (and the quest guards) empty over it: the
  count-0 arms of a list allocated before (14 blocks).
- SCampaign::load clears m_mapScores and m_carryOverHeroes first: their erase arms (4 blocks) `unreachable`;
  m_carryoverArtifact is not cleared (its shrink arms stay `test`: a campaign save over a game with more pools).
- `Diff_LoadGame_OldVersions`: every other load below version 25 gives the setup's starting heroes, the players'
  tavern heroes and a player slot's hero (and portrait) the bytes 0x80 / 0x81 / 0xff (loadHeroId's 0x92 / 0x9c / -1):
  NewSMapHeader::load and SGameSetupOptions::load arms (8 blocks). playerData::load's and loadHeroId's own rows were not
  reached at first; with the current heroes and the first town's garrison and visiting heroes too they are (12 blocks in all).
- Left `test` (each needs its own stand): the human-side battles (doCombat 210, creatureBankEvent 96,
  combatManager::open 61, getControl 32), sieges (attackWall 69), oldmain's command-line / registry variants (272), the
  never-reached heroSwap / viewPuzzle / doTownTavern / addObject (direct diff tests), the RMG situations, the STL
  internals rows; the 11 army::getName "" sites (rangeAttack, doPostAttack, computeAttackerBonus, processNextAction
  message arms: a type below 0 or above 150 with the ability that prints the message).

Results: the sampled suite with coverage 392 passed, 0 failed, 5 skipped (Diff_LoadGame_OldVersions rerun after its last
change: passed); `branch_coverage.py --check` and `callgraph_audit.py --check` pass. Logic coverage 89.1% -> 89.2%
(47007 -> 47062 blocks); logic gaps: crash 12 -> 1, test 2748 -> 2689, unreachable 223 -> 238, open 372.

## Round 6: human-side battles, heroSwap / viewPuzzle / doTownTavern / addObject (2026-11-08, round `jolly-greider`)

The human-side battles (step 1 of the brief):
- `Diff_ObjectVisits` lets the image's advManager::doCombat take its visible branch. At its call sites (namespace `hb`
  in tests/difftest/diff_object_visit.cpp): combatManager::setupCombat keeps its arguments (the heroes, the right
  player and town, the seed, the layout, the two army pointers; a stand-in g_combatManager when the stand has none);
  executive::callManager records the battle as a window of type -120 (both armies as they enter the battle, after
  aiArrangeArmyForCombat) and applies the outcome our side drew: both heroes' records (WriteHero), the right army, the
  combatManager's m_winner (+0x13d48) and necromancy fields (+0x13d4c, +0x13d50), g_combatRetreated and
  g_combatSurrendered; game::waitForPlayer records its gate's normalDialog (g_blackoutPlayer, g_numHumanPlayers and
  g_remoteOn drawn / read alike); the AI music and showComputerScreen are no-ops; hero::checkLevel's TLevelUpWindow is
  recorded (type -110) with doModal answered from the script (ours: HeroLevelWorld::levelUpWindow).
- Our side: `VisitWorld::humanCombat` = OurHumanBattle: the same record, then an outcome from its own stream (winner 0
  / 1 / -1 as 5 / 3 / 2 in ten, a defeated hero's retreat or surrender, the winners' stacks thinned or lost with one
  kept, the losers' armies gone unless they fled, experience for a winning hero up to 2^30, necromancy of types -1,
  150..209 and in the table).
- The inlined heroLoses reaches hero::deallocate's mobilizeCurrHero; setHeroContext of a local human current player
  calls m_advWindow->drawWindow (+0x44, vtable slot 5) without a check: `FakeAdvWindow` gives the image's advManager a
  window of no-op slots while each visit runs (it faulted at 0x417f5c before).
- The visit stand's hero context had no local flags (`hc.isLocal` all 0): ours never saw a local human there. Filled
  from the players' +0xe1 each round, with `hc.localPlayer`, g_aiHeroMoveActive (hideRoute's debug arm) alike, and
  the victory context's getPlayerName defaults (the colours, the empty-name sentinel).
- The fighting objects (monsters, creature banks and their kin, mines, garrisons, heroes, towns, the pyramid) take
  two of the eight type picks.

Port bugs fixed (all diff-tested by the stand above):
- doCombat's draw: heroLoses(left) before heroLoses(right) (ours: right first);
- g_combatRetreated / g_combatSurrendered: the combat screen's result (`HumanBattleResult::retreated / surrendered`,
  src/app/combat.cpp) reaches heroLoses (the tavern pool and the kept army), cleared after it as finishHeroes does;
- the necromancy message: game::isLocalHuman(leftPlayer) (ours compared with the local player);
- a remote human defender (isHuman but not isLocalHuman: sendHeroTownData, the network battle) refuses;
- the "under attack" message (genrltxt 48 with 49 / 50 / 430 and getPlayerName) through waitForPlayer's gate;
- CTurnDurationPause: the solo seat's local flag reaches HeroContextWorld::isLocal and HeroLevelWorld::localHuman
  (copies of the flags); the pause ends at doCombat's return, after checkEndGame;
- creature banks: setupCombat's alternateLayout (surrounded) reaches the combat screen (`HumanBattle::alternateLayout`,
  StartInputs::surrounded);
- viewPuzzle (the obelisk visit and the human turn's P key): game::getPuzzleOrigin's sRand(y * 81901 + x * 67843 +
  79451) and two sRandom(-2, 2) with obelisks on the map (`adv::PuzzleOrigin`); the E2E stand's ImgViewPuzzle calls
  the image's getPuzzleOrigin too (a type_point returned through a hidden pointer).
Ported: creatureBankEvent's human branch, Pandora's guarded battle for a human (advevent 16 first), the pyramid's
battle and messages for a human (advevent 106 with the spell, 109 / 108 or the spell's icon).

The never-reached functions (step 2):
- advManager::heroSwap: every other Diff_HeroMeeting case calls it (the swap manager on the image's heap, g_executive
  the stand's buffer, redrawAdvScreen recorded once). Left: the network trade arm (g_remoteOn) and memError.
- advManager::viewPuzzle: Diff_ObjectVisits runs the image's own (namespace `vp`): TPuzzleWindow's constructor records
  the window as PuzzleRecord, updatePuzzle answers the pieces off the board (48: releaseFizzleSource's arm),
  drawAdventureMapGems, CSprite::DrawTile, Bitmap16Bit::Colorize (0x44e940), releaseFizzleSource, doModal and the
  destructor are stand-ins; the inlined puzzleDraw reads the arrow tileset (+0xb0) and the screen bitmap (window
  manager +0x40): zeroed stand-ins between the constructor and the destructor.
- townManager::doTownTavern: the E2E town session's Hire step calls it over the stand-in townManager (m_townWindow
  +0x118 a no-op window, the garrison strip +0x11c a stand-in, m_heroStrip +0x120 empty; the new strip's block freed
  after the call); redrawTownScreen and drawIcons no-ops at its call sites.
- t_abstract_random_generator::addObject (0x5371c0): `dead`. An exe scan finds no call or jump to it, only the base
  class's vtable slot; type_random_map_generator's vtable has 0x5402a0 there, and the base vptr is stored only in the
  base constructor and destructor (0x53611a, 0x5363d4), which make no virtual call.

Triage: the network arms (host) of doCombat 0x4ad71f..0x4ae180 and 0x4ae366..0x4ae428, heroSwap 0x4aae53..0x4aaf81 and
getControl 0x4783c5..0x478445; getControl's window arms 0x478585..0x4787f6 visible; the memError arms error. The
report applies triage only to rows that are open: rows still `test` under a narrower triage row of another reason
were set back to open (89 of them had waited since round 2).

Results: the sampled suite with coverage 392 passed, 0 failed, 5 skipped; h3_unit 21/21; `branch_coverage.py --check` and
`callgraph_audit.py --check` pass. Logic coverage 89.2% -> 89.6% (47062 -> 47296 blocks); logic gaps: test 2689 -> 2213,
visible 1340 -> 1443 (89 rows whose by-block triage already said visible: attackWall's shown-battle path,
processNextAction's and doPostAttack's message arms; getControl's window arms), host 261 -> 395 (the network arms of
doCombat, heroSwap and getControl, left to the network worker), dead 359 (addObject), open 372 -> 374.

## UI round 1: townmgr / tradpost / swapmgr / recruit / university_window (2026-11-10, round `covui-town`)

Scope: the `tier=ui` gaps of the five files' functions (4322 blocks, all `open`).

Method for a UI file:
1. `tools/scripts/ui_gap_classifier.py --dumpbin <dumpbin.exe> --files src/a.cpp,src/b.cpp >> re/audit/branch_triage.csv`.
   Window constructors are runs of `new widget` + `m_widgets.push_back`; per function the tool builds the CFG from
   the disassembly (each contiguous run of blocks disassembled on its own: a linear sweep over the jump tables loses
   sync) and marks the gaps reachable only through a dead edge: the NULL edge after operator new (eax or its copy
   tested; `error`), the "not at the end" arm of the inlined insert (`(end - end) >> 2 >= 1`), its growth arm where the
   constructor's reserve covers the push, the other gaps between an insert's capacity test and its end label, a reserve
   over a non-empty vector (`dead`). 3344 of the 4322 blocks here (77%).
2. Only then the real branches (stderr lists them per function): cases in the screen stands, or a reason by hand.

Stand techniques added (tests/difftest/diff_town_screen.cpp):
- aimed clicks: our TownManager is opened once as a probe before either side runs (game, screens, rand restored);
  its z-buffer gives points of the drawn buildings. Random clicks over the panorama hit a given building too rarely:
  the sampled run had never clicked a dwelling, the fort or the tavern from townManager::main;
- the windows of other blocks (university, skeleton transformer, Castle Gate) are recorded at their doModal call
  sites inside the manager's functions (`CallTo`: E8 rel32), so doUniversity / doSkeletonTransformer / doTownGate run;
- ours runs first; `ScreenWorld::Crash` marks a refusal where the original faults and the image is not run;
- one wide `FillNewFrom` range over townmgr.cpp..tradpost.cpp (unset hover latches of several windows).

Divergences fixed: see docs/status.md ("UI coverage 1"). The original's own fault: `redrawTownScreen` reads
`m_srcStrip->m_group` with `m_divideStatus` still set after setupTown cleared the strips (GOG 0x5d54bc).

Left `test` (560): TThievesGuildWindow::setupThievesGuild 77 (72 are vector capacity arms that depend on the players
shown), townManager::main 65 (the shipyard, TOWN_CHEAT_BUILD_ALL, single arms), setBonusDisplay 46 (external
dwellings), buildObj, recruitUnit::main (the creature window), doTownGate's move, the hall's grail, the meeting's
combination artifacts; each row's note names the input. `host` 104: the network arms.

Results: the sampled suite with coverage 405 passed, 0 failed, 5 skipped; UI coverage 74.8% -> 75.4%; UI gaps:
open 14356 -> 10033, dead 39 -> 2197, error 6 -> 1157, host 0 -> 104, test 72 -> 632.

## Round 7: the combat and AI files' test / open rows (2026-11-10, round `cov7-combat-ai`)

Scope: the logic gaps with reason `test`, `open` or `crash` of the functions of ai_player.cpp (215), army.cpp (149),
cmbtmgr.cpp (95), command.cpp (79), spells.cpp (71), philai.cpp (50), ai_combat.cpp (36), ai.cpp (30) and
ai_tactical.cpp (22): 747 blocks at `c7f81c3` (functions mapped through `re/decomp/left.csv`).

Port bugs fixed:
- **The visible army::attackWall(wall, levelsDestroyed)** (GOG 0x445fd0 after isQuickCombat) was not ported: a shown
  siege ran the hidden path (the wall damaged at once, no shot). Now `ui::WallShotFrames` (h3/ui/combat/
  combat_missiles.cpp) through `BattleView::WallShot`: the shooting pose from the angle to the section's impact point
  (the straight pair of missile offsets, then the pose's), the attack cycle (drawFrame(1, 1, 0, cycle / frames, 1, 1)
  per frame), shootBallisticMissile, the rock of a miss (CSGRCK.DEF) or the explosion (SGEXPL.DEF) with damageWall on
  frame 5 (a miss damages nothing), a last frame, then the shooter's Berserk cancelled (cancelSpellType(1); the hidden
  path does not cancel it). `Diff_CombatSequence_Wall` (ScreenTest mode 7): army::attackWall(hex) of the catapult, a
  Cyclops and a Cyclops King in sieges of every fortification, the hero's Ballistics 0..3, wall levels 0..3, Berserk
  on the shooter one case in three; the state, the RNG, the clock, the frames and the screen match.
- **combatManager::open in a quick combat** clears g_config.m_showCombatMouseHex (GOG 0x6987c0) at its start and puts
  it back only on its visible path: the option stays off after a quick combat that opens the combat manager
  (`StartGlobals::mouseHexCleared`; the mouse manager's m_noChangePointer likewise stays 1). h3_game has no
  quick-combat battle through the combat manager yet: the caller that gets one must clear its option.

New cases:
- `Diff_CombatStart` opens one battle in three with the image's whole combatManager::open (GOG 0x462a20) instead of
  its parts: stopAllSamples, loadIcons, inputManager::flush and the chat manager's timeouts are stubs, the three saved
  screens and the CNetMsgHandlerPause are freed after the call, open's own fields are checked (the manager's id,
  priority, status and name, the grid shades, the pow effect, no window, g_combatActive, the option above). Half of
  them are network games (g_remoteOn, the owner's quick-combat word set): isQuickCombat's network arm in its six
  inlined copies. There nextArmy's m_thisNetHasControl (+0x132b4) is the network seat's and is not compared.
- `Diff_CombatHuman_AreaSpells`: initiateSpell with Frost Ring, Fireball, Inferno, Meteor Shower, Berserk, Force
  Field and Fire Wall under random grid options; setCombatGrid, markAreaHighlights (a __fastcall), both
  updateMouseGrid and mouseManager::getPosition are stand-ins (drawing and the hover marks).
- Generator biases (`combat_stand::g_bias`, applied at the end of RandomWorld from its own stream): many stacks
  hypnotized or berserk; single-hex stacks on the edge columns; stacks of one creature; zero speed, damage, shots,
  retaliations; war machines, arrow towers (off the grid) and Wights / Wraiths among the stacks with dead stacks to
  remove and a siege. `Diff_Combat_Biased`, `Diff_CombatAi_Biased` and `Diff_CombatLoop_Biased` run the registered
  random battle tests again under them (`test::CaseDivisor`). No divergence under any bias.
- `Diff_CombatCov_CancelSpellType` (every kind), `Diff_CombatCov_IsComputerAction` (a quick combat),
  `Diff_CombatAutoResolve` with a side without creatures or with one stack (one battle in six; alike).

Triage (the instructions from `dumpbin /disasm`, a scratch classifier): dead - the fall-through after `je X` + `jne Y`
on the same flags (considerGarrisoning, aiEnterTown), erase(end, end)'s copy loop and its tail (aiShutDown, initClean,
removeAura, removeBinding, getBerserkTargets), the growth's sign guard before operator new (setSpellInfluence), the
signed remainder's fix-up of a direction table value (doAttack, getMultiHeadDirections; the table 0x660878 holds
0..7); error - operator new returning NULL and memError in open.

Left (each needs its own case; the notes in branch_gaps.csv name them):
- open's visible arms with a tactics phase (the AI side's formation flag, the placement help, the dimmed buttons):
  the E2E menu stand with a Tactics hero; attackWall's dx == 0 arm and the attack cycle from the sprite's frame count;
- getControl (20), processNextAction's visible tails and getName "" message arms (19), getCommand (6), initiateSpell's
  Magic Mirror own-stack checks (15): the visible human battle loop;
- the AI files (ai_player 215, philai 50, ai_combat 36, ai 30, ai_tactical 22; none reached this round): most rows are
  STL internals (a list with spare capacity or reallocated, a never-allocated vector: an empty side does not reach
  them, the lists are reserved); the open rows need one exact state each (a hero stat above 99, an event's artifact
  guard, a hypnotized Pit Lord, a counterstroke on a stack without the spell's list, ...);
- army.cpp's and command.cpp's remaining open rows: the fire shield against an arrow tower, the first aid tent's
  Wights, automateCatapult's keep, resetRound's timed obstacles, checkWin's draw, doVictory's necromancy cap.

Results: the sampled suite with coverage 409 passed, 1 failed, 5 skipped - the failure is Diff_RmgGenerate's request
#93 ("the port threw bad allocation"), not reproduced: the test alone under coverage, the combat tests followed by it, and the whole sampled suite without coverage (411 passed, 0 failed, 5 skipped) pass - the 32-bit test process ran out of address space once late in the coverage run (this round adds about three times the combat cases before it); watch it in the next coverage runs; `branch_coverage.py --check` and
`callgraph_audit.py --check` pass; h3_unit 21 passed, 3 skipped. Scope 747 -> 592 test/open blocks (attackWall 57 of
70, open 33 of 61 (and 6 error rows), initiateSpell 12, getControl 8, raiseSkeletons 4, getCommand 3 and single blocks; 25 triaged dead
or error). Logic coverage 89.8% -> 90.1% (47109 -> 47280 blocks); logic gaps: test 2420 -> 2286, open 367 -> 346,
dead 322 -> 339, error 433 -> 439, visible 1339 -> 1308, host 243 -> 235.

## Round 7: events / kb / mapcell / seerhut / event_record / advspells / hero / artifact / findpath (2026-11-10, round `cov7-events`)

Scope: the logic gaps with reason `test`, `open` or `crash` of the functions of events.cpp, kb.cpp, mapcell.cpp,
seerhut.cpp, event_record.cpp, advspells.cpp, hero.cpp, artifact.cpp and findpath.cpp (933 blocks at `c7f81c3`: events
312, kb 284, mapcell 108, seerhut 69, event_record 61, advspells 46, hero 23, findpath 18, artifact 12).

New cases:
- `Diff_ObjectVisits_Crafted` (`ObjectVisits(true)` in diff_object_visit.cpp): the visit stand on its own stream (seed
  7919, 5 rounds of 16 visits a map), three visits in four to the types whose arms the plain draws meet too rarely:
  - the visitor's player (one round in two) and each other player (one in three) are local humans (+0xe1 / +0xe2 on
    both sides before the round's worlds are built): the local human's messages, the defender's "under attack" gate
    (genrltxt 48 with 49 / 50 / 430), the necromancy message, heroLoses' route and cursor;
  - guarded artifacts (price 6) with 1..3 guards (the won fight: checkLevel, advevent 8, giveArtifact) and a defender
    of -2, -256, 151, 200, 255 (the "" name arms; a human is asked before any table read, a decline ends it);
  - Tactics 0..3 on the visitor and the met hero (the defender's aiArrangeArmyForCombat);
  - a full army one visit in three (the join arms without room), mana 990..999 one in four;
  - dwellings: one creature in stock, first-level creatures (they join for free: the "no room" lines), a creature
    past the names;
  - shipyards without a boat position and no current hero (advevent 189), or the boat cell made a trigger of another
    object (the type tests, getBoatsBuilt);
  - seer huts: always a satisfiable quest and a drawn reward; one in two a mana reward that passes 999, Diplomacy
    raised from basic, or creatures for a full army;
  - creature banks: one creature as the reward (the singular name), now and then past the names, one guard in all;
  - enemy towns get a garrison hero (a hero of the town's owner off the map into the garrison, as Round::Randomize
    does for the player's own towns): doCombat's heroLoses(-1) of the garrison's hero.
- `Diff_E2E_HumanSpells`: one command in three puts a boat on a free water cell within three cells of the hero (both
  sides' createBoat as a remote move); Scuttle Boat then aims at it and Summon Boat finds it; Summon Boat is cast one
  time in three with the hero's cell made water (a hacked map's hero at sea without a boat: the "already at sea" arm).
- The E2E games (`Diff_E2E_AiDays`, `HumanDays`, `HumanSpells`): half of the replays at the end get a
  type_record_player_death appended to the image's records (its vftable found by its replay slot) and to ours, the
  dead player 0..7, -1, 8, 127 or -128; three in four of those replays are not interrupted, so the record is drawn.
  The dialogs, the game and the saved games compare alike.

Port bugs fixed:
- advManager::doCombat's human branch: g_completeDrawEnabled is 1 from the "under attack" message / setupCombat to
  the end of finishHeroes and is put back before the last mobilizeCurrHero (ours left what setHeroContext set while a
  local human watched).
- type_record_player_death was refused by the save mapping (`FromRecord`), so a save carrying one could not be
  played: `PlayRecord::kPlayerDeath` (save type 10 both ways), its replay builds genrltxt 6 with getPlayerName of the
  signed player byte for the host's dialog (`ReplayWorld::playerDefeated(player, text)`), its undo is empty.
- A bare play::AiTurn (the E2E stand's replay; the app sets the same through next_player / human_turn) had no
  colour names in its victory context: getPlayerName of a computer still named genrltxt 469 gave "" where the
  original writes the colour into the name (found by Diff_E2E_HumanCrashProbes with the appended death record).
Stand fix: a refused visit restores the hero context's and the level world's copies of the local flags (the solo
seat's pause clears a seat that was a local human before).

Triage: 12 rows (10 of them `test`) proven dead from the instructions (a scratch classifier over `dumpbin /disasm`): the
fall-through of `mov a,b; cmp a,b; je` (the copy of an empty range in erase(begin, end)) and the blocks only it leads
to, in clearEventRecords, loadRecordedEvents, searchArray::clear, loadMapLayer, readBlackBox and loadBlackBox.

Left (each needs its own stand or belongs to another block):
- doCombat's and heroSwap's network arms (0x4ad71f..0x4ae180, 0x4ae33e..0x4ae428, heroSwap 0x4aae53..0x4aaf81: 126
  rows still `test` in branch_gaps.csv): the network worker's doNetCombat block;
- doCombat's checkEndGame arms (the hero-defeat victory on a draw, the loss condition's hero killed): the visit stand
  undoes a game that ends (the image's end screens are not run there);
- oldmain (272): the campaign, high-score, video, load-game and multiplayer flows of the menu (Diff_E2EMenu scripts);
- the readers' STL arms of lists that hold elements before a read (mapcell 100, seerhut loads 32, event_record,
  initMainClasses), the quest texts' variants (a crafted map per quest class), the dwellings' "" names after an
  accepted prompt (the original reads the creature table past its end there: ours refuses), generatorEvent's second
  "no room" pass, townEvent's and combatMonsterEvent's second and third creature types, castSpell's getCurrHero NULL
  arms, InitializeArtifactTraitsTable's load errors.

Results: the sampled suite with coverage 404 passed, 1 failed, 5 skipped (Diff_E2E_HumanCrashProbes: the colour names
above; after the fix the visit / E2E / victory tests rerun under coverage 10 passed, 0 failed); h3_unit 24/24;
`branch_coverage.py --check` and `callgraph_audit.py --check` pass. Logic coverage 89.8% -> 90.1% (47109 -> 47257
blocks); logic gaps: test 2420 -> 2300, dead 322 -> 332, visible 1339 -> 1301 (the local human's arms the crafted
visits reach), open 367, crash 1. Of the scope's 933 rows 101 are reached and 12 are dead: events 54 (fightForArtifact
16/16, doCombat 22, creatureBankEvent 5, doEventShipyard 5, the dwellings 3, others 3), advspells 27 (skuttleBoat
22/25, summonBoat 4, dimensionDoor 1), event_record 11 (type_record_player_death::replay 9/11, claim_town::replay
2/2), seerhut 9 (giveReward 8/9, doSeerEvent 1); kb, mapcell, hero, artifact and findpath 0 (see Left).

## Round 7: rmg / game / advmgr / customcampaign / cursor / remote / town / resourcemanager (2026-11-10, round `cov7-rmg-game`)

Scope: the logic gaps with reason `test`, `open` or `crash` of the functions from homm3-decomp's rmg*.cpp, game.cpp
(and include/game.h), advmgr.cpp, customcampaign.cpp, cursor.cpp, remote.cpp, town.cpp and resourcemanager.cpp: 956
blocks at `c7f81c3` (rmg.cpp 322, game.cpp 205, advmgr 149, customcampaign 126, cursor 57, rmg_voronoi 21, remote 21,
game.h 18, town 14, resourcemanager 13, rmg_terrain 10).

The random map generator:
- `Diff_RmgCustomTemplates` (new, tests/difftest/diff_rmg_generate.cpp): the generator over a modified `rmg.txt`.
  The game reads the text from its data directory before the LODs (template mods replace this file), so the stand
  puts the file under g_resourcePath (ResourceManager::SetPath, the image's cached copy purged) and ours parses the
  same bytes. A case is one template of the shipped file, fitted to every map size (a template for small maps runs
  on a large one and the other way), at three levels: as shipped; its cells redrawn within the shipped ranges; with
  boundary values (zone kinds and sizes, town counts and kinds, mines, terrains, monster strength and kinds,
  treasure bands 0 .. 100000 with low > high, connection values, wide / border-guard flags, extra connections
  between the template's zones: monoliths). The request's player counts are redrawn until the template seats them.
  Cases from 100000 on are "wide": one whole-template change (every zone without monsters / without treasure /
  with three mines of each kind / of size 1 / with towns everywhere, every connection a border guard of value 0,
  every free zone a junction) and a monster strength outside the lobby's -2..2. Cases from 200000 on are damaged
  texts: an empty `rmg.txt`, its header rows alone, rows of one cell before and between the template's rows, an
  empty `rand_trn.txt`, its header rows alone, a rule list cut by a row that starts with a space, a rule row
  without cells. The image and ours compare as in Diff_RmgGenerate: every stage checkpoint, the result, the stream
  byte for byte, the RNG, the progress reports; a generation both sides give up or both fault in counts as alike.
  A map version past 2 or a water content past 3 (the lobby never sends them) stays a refusal of ours
  (NotReproduced).
- A situation search: `H3_RMG_WATCH=<file of block addresses>` under H3_COVERAGE makes Diff_RmgGenerate /
  Diff_RmgCustomTemplates print, after each request, the watched blocks it reached first (an armed block start
  reads 0xCC in the image until its first hit) with the request written out; `H3_RMG_IMAGE_ONLY` runs the image
  alone (twice as fast), `H3_RMG_COUNT` / `H3_RMG_FROM` / `H3_RMG_SEED` pick the stream. The cases found are kept
  in the test (`kCustomCases`, `kChosenRequests`) and run in every sample.
  Searches run: 1500 + 1200 + 60 custom cases and 4000 plain requests (two more streams), the image alone. They
  reached 39 of the generator's 318 gap blocks (12 + 2 custom cases and 2 plain requests kept: placeBorderGuard,
  placeAdditionalTowns, createSubterraneanGate, placeMonolithBorderGuard, placeZoneTreasures, the text readers'
  arms, joinExtraZones' first connection of a zone, ...); plain random requests are exhausted (4000 more gave 3
  blocks), the rest needs chosen situations or modified object tables (e.g. tryPlaceMine's fallback needs a mine
  no terrain recommends).

Other new cases:
- `Diff_H3m_HeaderHacked`: every byte the header reader takes alone before the victory type (the player slots:
  flags, towns, the main hero, the slot's hero list) set to 0x80, 0x81 and 0xff: an RoE map's hero bytes 0x80 / 0x81
  become the heroes 0x92 / 0x9c, 0xff is "none" (readMapPlayerSlot's arms). 1702 cases in the sample, all alike
  (1488 read, 49 failed alike, the rest image faults where ours refuses).
- `Diff_LoadGame_OldVersions`: the victory condition "defeat a hero" and the loss condition "lose a hero" with the
  one-byte hero ids 0x80 / 0x81 / 0xff below version 25, "build the grail" with each coordinate saved as 0xff, a
  player slot for a human only and one nobody can play, a main town with its position bytes, a slot without a hero,
  a header without teams (NewSMapHeader::load, loadVictoryCondition, loadLossCondition); a campaign save's versions
  carry campaign blocks of other sizes in turn (SCampaign::load's resize arms over the previous load's vectors).
- `Diff_Campaign_ScenarioStart`: the scripted campaigns' own heroes in the crossover pools (hero 151 in campaign
  8's scenario 3: the portrait and +4 attack / defence; hero 155 in campaign 7's scenarios 6 and 7: the patrol
  radius), hex-edited primary skills on a pool hero (99, 100, 127, -128, -1, 0: the retained skills' clamps), the
  scenario's crossover creature plane drawn on both sides; SCampaign::campaignComplete compared after every start
  and every completed map. `Diff_Campaign_Files`: every campaign loaded a second time into the loaded header
  (CampaignHeaderStruct::load's arms that delete the scenarios it holds).
- The human E2E stand (`Diff_E2E_HumanDays` / `HumanSpells` / `HumanCrashProbes`): one dig in three with the grail
  put under the hero on both sides (processSearch's found arms: the owner, the two messages, giveArtifact);
  game::getBoatsBuilt compared every day; the new-turn probe takes the first week of a month every other time (the
  month's messages: its kind and creature).
- `Diff_E2EMenu`'s save / load case: four broken saves (a version past 42, one between the RoE and AB ranges, a
  file shorter than the magic, a header that ends after the version block) in both sides' games folders before the
  load window opens: SavedGameHeader::load(0)'s failing arms with the file it opened itself; both sides list only
  the good save (the screens compare pixel for pixel).

Port bug fixed:
- `play::DoNewTurn`: a week type past 2 (a hex-edited save) formats no week message, and the original's dialog
  shows what g_text (0x6973d8) still holds: the death countdown's message of the same call (0x4cc987 formats it
  into the same buffer). Ours showed an empty text. Found by the new-turn probe on "Back For Revenge.h3m"; ours now
  keeps the countdown's text for that dialog. With no countdown this turn the original shows whatever the game
  formatted last: not modelled (empty), the stand's g_text is empty there.

Ported: game::nextPlayer's "player's turn" window between human players (0x4c7748: g_blackoutPlayer with more than
one human player; getName, which renames a default-named player, into genrltxt 14, then game::waitForPlayer's
dialog normalDialog(text, 1, -1, -1, 10, player)); ours refused it headless before. The human E2E stand turns the
window on in every third game with one to three human players counted; the image's waitForPlayer is replaced at
nextPlayer's call by its gate and its dialog (the black screen, the logo and the sound are not run).

Triage (from the asm; a scratch classifier over dumpbin's listing with a CFG per function, each rule checked by
eye on several functions; `re/audit/branch_triage.csv`, one row per block):
- dead, push_back's in-place insert arms (VC6 vector::insert(end(), 1, x) inlined): the insert position is a copy
  of the vector's end (P's last write before the capacity check is `mov P,END` or both come from the same load),
  so the copy-backward branch ((END - P) / size >= 1), the fill of [P, end) and, in the reallocation arm, the copy
  of [P, end) never run: game::recordMonsterIdentifier, type_random_map::addObject, type_black_box_spells_def::
  generate, appendZonePositions, joinExtraZones, subdivideRmgNoiseRegion, initializeCrossoverHero's list,
  fillZoneArea (the compiler folded END - P to 0 there);
- dead, TRmgVoronoi::createEdge's second push_back (21 blocks): the edge vector's size is even at entry and its
  capacity a power of two from the constructor's 8, so the first push_back does every reallocation;
- dead, clear()'s copy loop (`mov A,B; cmp A,B; je`: erase(begin, end) over the empty range [end, end)):
  game::loadMap (5), playerData::init, setupShipyards, TCampaignStartHeroOption::read (round 2's note called it a
  reallocation copy: wrong), completeCurrentMap, applyBriefingChoice, TRmgMapItem::clear, TRmgTreasureGroup::addGuard;
- dead, the growth's sign guard before operator new (joinExtraZones, subdivideRmgNoiseRegion); the fall-through
  after a call of bitset::_Xran (0x41b410 throws: buildOutline, buildOverlapPriorities, decorateMapCell); the
  signed-remainder fix-up of rand() % n (tryPlaceMine, carveBranchingPaths) and of a loop counter's bit index
  (writeRmgObjectPrototype, readMapHeroSetups);
- dead, generator::initialize's inlined setOwner arm (13 blocks): m_owner is set to -1 a few instructions before
  the `old owner >= 0` test (round 2 expected a flagged dwelling to reach it);
- error, NewSMapHeader::save's 20 blocks: the inlined bitset<8>::_Xran behind the team loop's range check;
- host, the blocks only `g_remoteOn != 0` reaches (network play): pollRemote (14), transmitRemoteData (2),
  advManager::setHeroContext (11), advManager::main (5), advManager::moveHero (25);
- t_abstract_random_generator::addObject's 35 rows were still `test` under round 6's `dead` triage row (a `test`
  row survives `report`): reopened so the triage applies.

Left `test` (each names its input in branch_gaps.csv): the human player's input arms of advManager::doAdvCommand /
processKeyPress / processDeSelect / processMapSelect (the view-town, view-hero, select and shipyard commands, the
walk interrupted by input: the E2E human stand drives other commands), moveHero's boat and obscured-cell arms,
setupFirstPlayer's hot-seat arm,
game::saveGame's autosave and network names, SavedGameHeader::load's open failure (a C++ throw the image catches
itself: the stand would have to do the catch's work), doNewTurn's getName arms for a local player that is not
human, the null (never-allocated) VC6 vector / string arms, the RMG situations no searched request met,
ResourceManager::Close (the game's exit), initializeCrossoverHero's remaining arms.

Results: the sampled suite with coverage 405 passed, 0 failed, 5 skipped; h3_unit 24/24 (through run_suite);
`branch_coverage.py --check` and `callgraph_audit.py --check` pass. Of the 956 blocks: 124 reached, 165 dead, 57 host,
20 error, 590 left (582 `test`, 7 `open`, 1 `crash`; by file: rmg 185, advmgr 119, game 112, customcampaign 88,
cursor 32, town 14, resourcemanager 13, game.h 12, rmg_terrain 10, remote 5). Logic coverage 89.8% -> 90.0%
(47109 -> 47239 blocks); logic gaps: test 2420 -> 2070, open 367 -> 351, dead 322 -> 487, host 243 -> 300, error
433 -> 453, crash 1.
Stand lesson: Diff_H3m_HeaderHacked's new cases leaked the image's placeholder vector (up to 16 MB per case) and
Diff_RmgGenerate later died of std::bad_alloc in the full suite only; found by running the suite's quarters in
parallel with H3_LOG_EXCEPTIONS (the frames resolve through h3_difftest.map). Three heavy h3_difftest processes at
once did not cause it.

## Round 8: the logic tier's crash / test / open rows (2026-11-13, round `cov8-logic`)

Scope: the logic gaps with reason `crash` (1), `test` (1811) and `open` (332) at `1edf6d0`; the brief: the crash row
first, then rows a hacked or rare value takes, the AI files through AI turns.

New cases (`tests/difftest/diff_cov8_logic.cpp` and existing stands):
- `Diff_Cov8_PlaceStartingHeroNoFreeHero` - **the last logic crash row** (TCampaignBrief::ScenarioStruct::
  placeStartingHero 0x487082). With no free hero for the owner in either pass, getStartingHeroId (0x4bb400) returns
  element `Random(1, 0) - 1 = 0` of its stack array, never written. The stand fills the stack with 0xFF before it
  calls the image's placeStartingHero directly (the entry blocks of both functions marked with `cov::Visit` first, so
  no coverage int3 writes its context over the pattern): the slot reads -1, getHero(-1) is NULL and hero::initialize
  faults; ours (StartingHeroId -1, PlaceStartingHero refuses) must refuse. Both kinds of "no free hero" (every hero
  owned / in the tavern pool; free heroes nobody of the owner may hire).
- `Diff_Cov8_RecordTeleportGrowth`: game::recordTeleport (0x49cf50) into the records vector in the states the play
  stands never leave it in: never allocated, a full buffer of one, a full buffer of 2..64 (doubled), spare room. The
  pushed record against `adv::TeleportRecord` (split out of TeleportTo: player, hero, the source's x / y / z bits,
  facing twice, destination); the old record pointers kept in order. 13 of the 14 `test` rows; the doubled size's
  sign check is dead.
- `Diff_ConditionTexts`: towns without a name (VC6's empty string has no buffer: the "" arms at 0x63a608), the
  defeat-hero / lose-hero id -1, and where ours refuses (a town or hero that is not there) the image now runs under
  CallGuarded (the NULL arms fault on the name read: 387 of 457 refusals faulted, 70 ran on over a table read). All
  9 victory and 3 loss rows.
- `Diff_Combat_Damage`: one hero in eight with a hex-edited attack of 100..127 (getEstimatedDamage's ballista clamp
  at 99, 2 rows; its other 5 rows are formatRounded's string internals: dead).
- `Diff_AiDoAi`: one round in ten with g_limitPlayer set (doAI returns at once for another player; the turn's probes
  must stay empty on both sides); one round in two gives the player's heroes primary skills of 100..127 (with values
  below 1 drawn too, the next test, Diff_TownRecruit, faulted in the stand's memcpy - not explained, not drawn). The
  last-hero choice's clamp at 99 (0x52607d) stays `open`: after a full AI turn no hero has movement left, so
  the loop meets edited heroes only in turns the limit stops.
- `Diff_CombatAttack_Abilities` (its own stream): one attacker in four hypnotized, attackers and targets of one
  creature: checkSpecialAttack's and doPostAttack's `1 - side` arms of a hypnotized attacker (3 rows).
- `Diff_AiValueOfEvent` (its own stream): a map artifact that is not customized made "defended" one time in three
  (price field 6 with a guard type, also past the creature table, and a count): the guard fight's valuation
  (armyGroup, aiValueOfCombat; 710 cells, alike; 3 rows).
- `Diff_LoadGame_OverLarger`: each save made a campaign save (H3SVC) with long crossover pools, results and assigned
  heroes, then the same with shorter lists over it: 7 pairs, alike. SCampaign::load's shrink-arm rows belong to
  its old-version reader (version < 0x1c), not reached.

Triage from the asm (`dumpbin /disasm` of the GOG exe, a scratch script over the listing; one triage row per block):
- error: the trait-table loaders' load failures (artraits, objnames, camptext, walls, crbanks, crtraits (also shorter
  than 0x2cc bytes), hotraits, hctraits, sstraits, sptraits, objects.txt), operator new returning NULL for the tables,
  the exceptions built and thrown there; inlined std::bitset range checks (_Xran) and std::string growth past npos
  (_Xlen) in 13 functions.
- dead: philAI::doAI's inlined incrementHourGlass runs right after getTurnAIVars, which clears the counter on entry
  (0x52796f): the heroCount 2 / 3 extra steps and the clamp at 9 never run (the copy in moveHero is reachable);
  auto_ptr resets to the pointer it already owns (objnames, camptext); a one-word bitset compare's back jump;
  recordTeleport's doubled-size sign check; c_str() of paths and formatRounded results that are never empty; the
  shared reference counts of those temporaries.

Not done (each needs its own stand or belongs elsewhere): oldmain (272, the menu flows), advManager::doCombat /
heroSwap's network arms (the network worker), doAdvCommand / moveHero / processSearch input arms, the STL growth
arms of the AI files' vectors (`test`: a vector with spare capacity or reallocated; no game decision), the VC6 string
reference-count arms of temporaries that may be copies (not proven dead one by one), doEventShipyard / generator
messages with empty texts (a hacked map's empty message: reachable), valueOfMine's division by zero (flag-all-mines
victory with an empty mines vector: needs a proof or a crash stand), SCampaign::load's old-version shrink arms.

Results: the sampled suite with coverage 416 passed, 0 failed, 5 skipped; h3_unit 24/24 (through run_suite);
`branch_coverage.py --check` and `callgraph_audit.py --check` pass. Logic coverage 90.7% (47555 -> 47593 blocks);
logic gaps: crash 1 -> 0, open 332 -> 251, test 1811 -> 1797, error 459 -> 505, dead 514 -> 528. Port divergences:
none found (every drawn case compared alike); one refactor (adv::TeleportRecord split out of TeleportTo).

## UI round 2: the combat screen (2026-11-13, round `covui-combat`)

Scope: the `tier=ui` gaps of homm3-decomp's `cmbtmgr.cpp`, `combatcontrolsubwindow.cpp`, `command.cpp`, `drawing.cpp`,
`spells.cpp`, `spellbookwindow.cpp`, `combatresultswindow.cpp`, `combatwindow.cpp`, `combatoptionswindow.cpp`
(~1515 `open`/`test` rows at `1edf6d0`).

1. `ui_gap_classifier.py` over the nine files: 374 rows (230 dead, 144 error) - the creature, hero, control,
   placement, options and results windows' constructors.
2. `Diff_CombatInput` (new; `diff_combat_input.cpp`, mode 8 of ScreenTest): processCombatMsg over random input with
   both combat windows; see `re/notes/combat.md` "The combat screen's input". It reached processCombatMsg (138 -> 23),
   rightClick (40 -> 0), the hero panels (update / show / unShow: 59 -> 0), processRightSelect, the creature panels'
   update, checkChangeHighlighter, setupGridForArmy, resetMouse's inlined copies, combatMessage(command)
   (138 -> 78), and the visible branches of resetRound / army::resetRound / army::newTurn /
   chooseFaerieDragonSpell in the logic tier.
3. `Diff_CombatScreen_Ballistic` calls shootMissile, shootAnimatedMissile and getMissileStartingPosition directly
   (77 + 13 + 5 rows; isQuickCombat's network arms through g_remoteOn and the players' flags; flights without a
   step draw an ungrabbed bitmap: heap garbage, the screens made alike there). The inlined GetNumFrames(0) == 0 arms:
   `unreachable` (every missile DEF has its first sequence; the frame would be -1).
4. Function-wide reasons for the rest (`branch_triage.csv`, one row per function, naming the input): `dead` the base
   bar's destructor (only its scalar deleting destructor in the vtable calls it) and the log's COW string arms;
   `host` CCombatChatEdit::sendChat; `test` (801 rows) with the input each needs - the spell targeting dialogs
   (setCombatGrid, spellTargetMessage, getFailureReason, displayFailureReason, updateSpellTarget: ours collects clicks
   without doDialog(handleCastSpell...)), castSpell / showSpellMessage / doBolt / showMassSpell / armageddon /
   damageMessage's arms the spell and attack sequences do not take (and their inlined VC6 string arms), main (the
   executive's loop), the chat line, the spell book's handler (Diff_HeroSpellbook's), the drawing's clip and extent
   arms, the results / options windows' rare arms.

Results: the nine files' UI rows: open 0 (reached ~520, dead 241, error 144, host 22, unreachable 6, test 801).
UI coverage 75.7% -> 76.4% (43534 -> 43975 blocks), logic 90.7% -> 90.8%.

## UI round 2: the adventure map and its windows (2026-11-13, round `covui-adv`)

Scope: the `tier=ui` open / test gaps of the adventure-side files of homm3-decomp (advmgr, adventuremapwindow,
viewwrld, overview, sacrifice_window, viewarmywindow, hero, spellbookwindow, levelupwindow, questlogwindow,
systemoptionswindow, towngatewindow, bottomviewsubwindow, armygrp, game, event_record, seerhut, events, kb (the end of
the game), kbwin, wingraph, inputmgr, window, winmgr, cursor and the small windows; not the town screens, the combat
screen or the menus): 4400 blocks at `1edf6d0`.

Method (round 1's plus two stand tools):
1. `ui_gap_classifier.py` over the files: 1646 blocks dead / error (the NULL arms of `new widget`, the inlined
   vector inserts and reserves).
2. `scrstand::Screens::generator` + `scrstand::WidgetClicker` (tests/difftest/screen_stand.h): with ours run first,
   the stand's feeder asks the generator for the next message once the script is used up and queues it for the image
   too, so the image replays exactly what ours consumed. WidgetClicker aims moves, clicks, drags and right clicks at
   the widgets of our topmost window (whatever window is open at that moment: a recruit dialog the overview opened,
   the view world's radar) and ends with tail keys that close what the clicks opened. A test that ran the image first
   must swap the order to use it (the altar of sacrifice did).
3. `H3_WATCHDOG=<seconds>` (main.cpp) prints the stuck thread's return addresses; `build/Release/tests/h3_difftest.map`
   names them (a hang of ours in a generated case was found this way: an overview case stuck in a recruit dialog that
   closes on Escape, not on the overview's Enter).
4. `run_coverage.ps1 -ExePath <copy>`: a long coverage pass on a copy of the exe, so the build goes on.

New cases: checkAdvCheatCode in the human E2E games (Diff_E2E_HumanCheats, all 16 codes, near misses, without a
current hero, the flags' both states, the line's string unshared / shared / frozen / with a larger buffer: every block
but the empty cheater text and _Xlen); advManager::viewWorld's whole window (Diff_MapViewWorldWindow); aimed input in
the kingdom overview and the altar of sacrifice; the Animate SpellBook option (videoPlay recorded by the screen stand);
a hero in a boat in the map and view-world drawing (advstand::BoatHero).

Triage by hand: the Win32 window procedure, WinMain, the message pump, the wait loops' pump, the menus and the
DirectDraw blits are `host` (h3_game's platform layer; the harness guards USER32 window calls); displayVCWinLoss /
displayLCWinLoss's remoteCheck arms and the adventure manager's network handler are `host` (h3/net); memError and
_Xlen blocks `error`. Everything else left is `test`, one note per function naming the input it needs (the notes are
in branch_triage.csv): the end-of-game screens (h3_game's, no engine port), the adventure window's own main loop,
synthetic cells for the hover and the drawing, quests for the quest log, campaign heroes in the hero screen, more
morale / luck sources.

Results: UI coverage 75.7% -> 76.4% (43534 -> 43957 of 57520 blocks); UI `open` 9891 -> 5493 (the scope: 0 open but
the menu / combat functions of the shared files: creditsWait, doCampaignWindow, army::*); the scope's gaps: dead 997,
error 748, host 349, unreachable 3, test 1880.


## UI round 2: the main menu, the lobby, the campaign screens and the end of a game (2026-11-13, round `covui-menu`)

Scope: the `tier=ui` gaps of the lobby files (singleselectionwindow, singleselectionpopups, the header's inlines),
scenarioinfo, campaignbrief, campaignwindow, campaign, customcampaignwindow, customcampaign, multiplayerwindow,
textntry, hiscore, mainmenu, gametypewindow, newgame, rmg_terrain (TRmgTerrainPainter) and kb.cpp's doCampaignWindow,
doSinglePlayerWindow, congratsWait, showCongrats, lostGame, creditsWait, displayVCWinLoss, displayLCWinLoss: 3812 rows.

Method, after round 1's classifier (1119 rows: 791 dead, 328 error; CScenarioInfoDlg's 276 are all widget `new` /
insert arms):
- `tools/scripts/gap_cfg.py asm <func>` prints the disassembly with the gap marks; `only <func> <edges>` lists the gaps
  reachable only through the given edges - a flag tested in several places (displayVCWinLoss's remoteCheck is
  `[ebp+0Ch]` loaded into bl or al: 76 of its 84 gaps; TCampaignBrief's viewFromGame: 43 of 74).
- The VC6 std::string copy constructor inlined into a by-value getter (getCampaignName / Description,
  getRegionDescription, SCampaign::getCampaignFileName: the same 21 blocks at the same offsets): the npos clamp and
  the copy-onto-itself arm are dead, a NULL buffer with a size is dead, the copy into a new buffer runs only for a
  saturated reference count (unreachable), the empty source is the real arm (a crafted custom campaign for the
  description and the region text; the name is never empty: load puts genrltxt 509 there).
- Out-of-line destructors with no direct caller (~CHSInputDlg, ~CHotSeatDlg, ~THighScoreWindow): their callers inline
  them, so only the scalar deleting destructor (never used: the objects live on the stack) and the EH funclets call
  them (`eh`). TRmgTerrainPainter's out-of-line destructor: only auto_ptr's destructor in TTerrainPlacementOp's
  constructor's unwinding (`error`); its constructor's resize over the fresh vector (`dead`).
- The keypad's high-byte codes in textEntryWidget::getCharPressed: onKeyPress's asciiConvert masks the keypad's table
  values (0x4700..) to 0 and Windows' scan codes stay below 0x100, so only direct callers with such codes reach them
  (`test`). Sending such codes to the entries made ours read past the 128-entry scan table (the original reads past
  its table too): the widget test does not send them.

Stand techniques added:
- Diff_E2EMenu cases 7-9 (the end of a single scenario by the chat cheats, the campaign menus); the E2E stand
  redirects the image's DATA\HiScore.dat to the stand's folder (a refusal showed the image's fileError box).
- The network lobby: the lobby's m_gameVersion (+0x1874, empty in the stand: getGameVersion reads the test exe's
  product version) written after both constructors; the peer scripts' version strings; the client's tail of host
  changes and errors; a popup first; the random map panel as the host; the load mode's advanced options.

Divergences fixed: see docs/status.md ("UI coverage 2").

Left: `test` 1878 rows with the input named per function; the large groups: the network lobby's arms the scripts do
not reach (messages in other states, the game's transfer, the popups' handler), the save window from the game
(TSingleSelectionWindow(2)), the campaign briefing's in-game view (not ported) and region clicks, the multiplayer
window's modem / direct connections, a finished campaign's congratulations, crafted custom campaigns.

## The last open rows of the logic and UI tiers (2026-11-13, round `cov-open-rows`)

Scope: every `open` row of `tier=logic` (265) and `tier=ui` (441) at `d8bb782`.

New cases (`tests/difftest/diff_cov_open_rows.cpp`) and extended stands:
- `Diff_CovOpen_ResourceModes`: the resource manager in modes 0 and 1 (the h3pbitma / h3abp_bm installations: the
  archives the reference installation lacks are not open, so every lookup walks past them, also the fallbacks of a
  missing name), with SaturatedGraphicsEasterEgg set while resources load (the Fisher-Price adjustment at load time:
  16-bit pictures, palettes, 24-bit palettes, sprites; from the archives and from the data folder: a 24-bit ZSoft PCX
  and a palette on disk) and a font read from the data folder. Names already in the image's cache are not asked.
- `Diff_CovOpen_PaletteCycle` (TPalette16::Cycle's positive steps), `Diff_CovOpen_ZBufferDraw` (Bitmap816::zBufferDraw's
  clips at all four edges of the 800 x 600 z-buffer).
- `Diff_UiWidgets`: SetPalette to picture / icon / button widgets, SetIconSequence (sequences the DEF has), an icon's
  own DEF again, new 16-bit pictures (the same and other names). Its 16-bit picture pool was always empty: the pool
  read the pixels after releasing the resource (a use-after-free in the test); 30 pictures now, all alike.
- `Diff_UiBitmap16`: Colorize with black and white (the top == 0 and saturation == 0 arms).

Triage from the asm (`branch_triage.csv`, one row per block, 632 rows): `ui_gap_classifier.py` over the scope's files
(the NULL arms of operator new, the inlined vector inserts and reserves of TDialogBox / CTextDialog / button), then by
hand per function from the disassembly and homm3-decomp:
- VC6 std::string arms: `c_str()` of a string without a buffer (63A608h) is `dead` where the text is a formatString
  result or a path (never empty) and `test` where it is map data (an unnamed town, an empty event text);
  `operator=("")` never copies (`_Grow(0)` is false: `dead`); the shared-buffer arm of a local assigned from a
  temporary is `dead` (its count is 0 when it dies), of a copy of a long-lived string (trait names, member texts) it is
  `test` with a common note (shareable or frozen at 0xFF is the source's state, no game-visible effect).
- `host`: DirectPlay's init, the network chat / messages / wait dialogs (h3/net), GDI palette uploads of the Victor
  library, the force-feedback mouse, the video manager's animation headers, file-system failures between two opens.
- `unreachable` from the installation's data: no default.pal / dfault24.pcx / default.fnt in any archive (their
  found-after-the-walk arms), the puzzle pieces inside 608 x 544, the market value table without zeros.
- `crash`: iconWidget's frame % 0 for a sequence the DEF lacks (setIconFrame, main, the random-frame walks); ours
  keeps the frame instead of faulting (IconWidget::SetIconFrame).
- `test` (352 rows) names the input each needs: sieges (arrow towers, wall sections, timed obstacles), hypnotized /
  berserk stacks, AI valuations at rare values (the grail and transport victories, the village hall, empty town
  lists), the turn timer's warnings, the human-player messages of town events, slider / icon / button input arms,
  modded DEF types (compact frames, unknown sprite types), 1-bit and 4-plane PCX files on disk, the executive's loop.

Results: logic and UI `open` 0 (logic 265 -> 0, ui 441 -> 0; reached 4 + 74 blocks); logic 91.2% -> 91.3%, ui 78.3% ->
78.4%. Divergences: none in the game code (every new case compared alike); the widget test's pool bug above.

## UI test rows: menu / lobby / campaign (2026-11-13, round `uitest-menu`)

Scope: the `test` rows covui-menu left in the lobby, multiplayer, campaign and end-of-game functions (~1750 counted by
function name at `d8bb782`) -> ~930. Summary and fixes: docs/status.md ("UI test rows: the menu, the lobby...").

Techniques:
- `Screens::PostHook(k)`: a marker in the input script; each side's feeder calls `onHook(image?, k)` when it reaches
  it. LobbyCases keeps `timed` batches of peer messages and sends batch k into that side's transport then - the only
  way to reach CSingleSelectionNetMsgHandler (a popup's loop polls the network) and the window's handlers in states
  the pre-queued script cannot set up (the advanced options shown, a filtered list, after the host's launch).
- An image fault the port refuses: a jump over the faulting instructions into a naked stub that records it
  (`g_imageSetNextPlayerNull`, `g_imageHoverNull`); a case where the image faulted and ours did not refuse fails.
- Coverage of fast tests: run them with -Full under coverage (the hits merge); raise the sample's count only where a
  test takes seconds.
- Crafted data in LobbyRoot: human-only copies of the test maps (player 0's canBeComputer cleared through the gzip
  reader/writer), a second copy of each LOD campaign (equal names, a longer custom list).

Left (test): the lobby's host broadcast of every widget id and the hero arrows of seats without a player
(onWidgetDeselect ~65), handleNetMsg's transfer / wait-dialog arms (~35: CLaunchingGameMsg and
CGameTransmitPendingMsg open the image's wait loop), setHumanSlot's multiplayer seat search past full seats,
doCampaignWindow's AB set (the installed LODs lack camp1ab7.pcx) and begun custom campaigns, h3_game's end-of-game
screens (congratsWait / lostGame / showCongrats / getCampaignName need a finished campaign in an E2E run),
textEntryWidget::getCharPressed's high-byte codes (only direct callers), the multiplayer window's modem / direct
results the fake DirectPlay does not draw.

## UI test rows, round 2: adventure / hero / town windows (2026-11-14, round `uitest2-adv`)

Scope and results: docs/status.md ("UI test rows, round 2").

Techniques:
- `gap_cfg.py asm <func>` with a small summary (each `###` block with the two instructions before and after it)
  sorts a function's rows into kinds quickly: the VC6 COW string arms (`test al,al ; je` / `cmp al,0FFh` / `dec al`
  and `mov eax,63A608h` c_str arms of a function's own temporaries), the inlined vector insert arms
  (`ui_gap_classifier.py` finds them in any function, not only constructors: setupThievesGuild's 42), the `cmp
  reg,-1 ; jne ; xor reg,reg` NULL arms of getHero / getTown (crash when the next block reads through it), the
  bounded getArmyName arms (`mov eax,691210h` after `cmp eax,96h ; jg`) and the info flags' range arms.
- `gap_cfg.py only <func> "re:jge 005FA421:t"` proves a group dead: vwDrawGround's 41 map-edge rows hang off a second
  test of the width / height the entry already returned on.
- Callers of a function from `re/coverage/gog_blocks.csv.gz` (the `calls` column) plus `dumpbin /range` of the call
  sites: getArmyMorale / getArmyLuck are only ever called with mode -1; type_cell_adjuster's out-of-line destructor
  only by EH funclets.
- Image statics that outlive a test: a function-local static caching pointers into the purged resources (the
  spellbook's levelStrings) breaks a later test; clear its guard bit in the stand.
- Image objects built for a window test: createQuest (fastcall type, flag) and the type_quest fields; a VC6
  vector<std::string> of names for TSeerHut::getName (`[0x69fab8]`).
- A stand that restores an entry patch takes the coverage int3 out: `cov::Visit(entry)` before the call.

Left in the scope (921 `test` rows at the end, from 1702): townManager::main (the shipyard's createBoat and the
build-all cheat need map objects), doTownGate (the Castle Gate's move), the adventure window's own main loop
(advManager::open / processHover / doAdventureOptions / doSystemOptions: other layouts, bottom views, the sleep and
quest log buttons), the hot-seat blackout (game::waitForPlayer / showComputerScreen / cancelComputerScreen /
showHeroesLogo: the UI half is not ported, h3/play/next_player.cpp names it), the hero screen's campaign heroes and
dismissal, the recruit dialog's creature window, showRewards and the quest object texts of rarer quests, the
mage guild's library row, the level-up window's turn timer, bounded getArmyName arms of hacked creature types (the
icons' frames are missing first), valueOfTown's AI bonus.

## UI test rows 2: menu / lobby / campaign (2026-11-14, round `uitest2-menu`)

Scope: the `test` rows uitest-menu left in the menu, lobby, campaign and end-of-game functions plus the shared input
they use (counted by name: 1021 at `f0762a6`) -> 783. Summary and fixes: docs/status.md ("UI test rows 2: ...").

Stands added:
- `tests/difftest/diff_menu_edges.cpp`: direct diff tests of inputManager::asciiConvert (every code, every shift /
  control / alt state), forceMouseMove and the keyboard handler with GetKeyState hooked (the qualifiers), a busy and a
  full ring, textEntryWidget::getCharPressed (the keypad's high-byte codes, the braces, negative codes),
  normalDialogHandler / eventWindowHandler (an App subclass with the test's clock and turn timer; the image's
  GameTime::get and turnDuration::isExpired patched to read the same values; the CRT rand seeded alike).
- Diff_UiTextEntryKeys: Diff_UiWidgets' scenes in an entry mode (narrow entries, long texts, typing).
- Diff_MainMenuCongratsWait / Diff_MainMenuLostGame (the video loops ported into h3::ui::menu; the image's video,
  Sleep, the sound service and AIL_stream_status stubbed; the script's use compared at videoClose);
  Diff_MainMenuCredits runs past the text's end (g_smallFont 0x698a08 set: the legal text).
- Diff_MainMenuCampaignName; Diff_MainMenuCampaignBrief's gone / old (version 3) campaign files (the image's file name
  in SCampaign +0x14 changed in place, an older copy in another folder made through GzWriter).
- Diff_MouseManager: unchanged positions, the pointer at the screen's edges, the re-entry guard, a disabled pointer.
- The lobby scripts: a seat's town then its hero's arrows and the row's popups; runs of list-down keys; the load
  window in the campaign mode (the window manager's dialogReturn 101 when it opens).

Triage from the asm (branch_triage.csv): textEntryWidget's m_type (+0x68) has no writer in the exe (operator new's
leftover word): its scrolled arms unreachable; the ring indices' and rand's signed-remainder fix-ups dead; the entry
constructor's shared-buffer assignment dead; creditsWait's NULL bitmaps error.

Left (test, by function): the network lobby's arms (onWidgetDeselect's host broadcast ~40, handleNetMsg's transfer and
wait dialogs ~35, the header transfer's timing t_map_list_update ~18, the seats of joining / loaded multiplayer
players: setHumanSlot / setNewPlayerSlot ~45, onMapFileNameMsg / onGameHeaderInfo(Init)Msg ~45), doCampaignWindow's AB
set and custom-campaign begin (31: the E2E stand's custom list), initializeCrossoverHero's rarer campaigns (22), the
multiplayer window's modem / direct arms (~35), normalDialogHandler's network abort arm (14: the App has no network
message handler hook there), the save window's and the random map thread's arms (the ctor 15, generateRandomMap 16,
setupScenarioOptions 15). Diff_LobbySaveGame crashed once under coverage with H3_FULL after Diff_LobbyLoadGame (alone
it passes; not reproduced without coverage): watch it.

## net/debug round 2 (2026-11-14, round `cov-net2`)

The tier's 310 `test` rows -> 78. Patterns that settled most rows from the asm:
- VC6 `vector::insert(pos, 1, x)` inlined: find what `pos` is. push_back passes the end (`edi = [vec+8]` right before
  the size checks), so the 'elements after the position' arms (the fill of [pos, end), the backward move) are dead;
  an insert guarded by `index < size` (searchArray::pushPoint 0x4b1f37) never takes the 'fewer after than inserted'
  arm. The growth's `size + max(size, 1) < 0` clamp is dead. A NULL-begin growth after an earlier push of the same
  call is dead.
- `mov eax,ecx; cmp eax,ecx; je` (or `lea eax,[ecx]; cmp eax,ecx`): an inlined erase(end, end) / clear: the loop is dead.
- An out-of-line method only reachable through a vtable of a class nothing instantiates (CMPEdit: only its derived
  edits are made and they inline the body): dead. An out-of-line destructor whose only callers are `jmp`s from the
  unwind funclets (0x62xxxx-0x63xxxx): eh.
- tools: `gap_cfg.py asm <func>` for the marks; the scratch `triage.py` of this round set the reason of given blocks
  in branch_triage.csv *and* branch_gaps.csv (report keeps a non-open row's reason, so triage rows alone do not
  change an existing `test` row) - restrict such edits to your own blocks.
- Stand tools: `Screens::ExpireTurn` + `PostHook` (the turn timer's expiry at a script point); the image's
  GameTime reads are ordered by `uistand::g_clockCallers` (Diff_UiNormalDialog finds doNormalDialog's reads by
  their return addresses, isClose's included).

## UI test rows: the combat screen (2026-11-14, round `uitest2-combat`)

Scope: the combat screen's `tier=ui` `test` rows (combatManager, TCombatWindow and sub-windows, CCombatChatEdit, the
results / options windows, viewArmy, the spell book): 616 at `f0762a6` -> 307. Summary: docs/status.md.

Techniques:
- A drawing primitive the game calls with constants (doBolt: two call sites, both splitFrequency 0) is tested
  directly over every argument it takes: the port is checked on each arm, not only on the callers' constants. Avoid
  only the arguments the original never finishes with (stated in the test).
- Mode 9 of ScreenTest (`combat_ui2.h`) is the place for direct calls of the combat screen's primitives on a battle
  both sides drew; its census prints the data facts the GetNumFrames triage relies on (which creature DEFs lack which
  sequences: only the war machines 145..148 lack 0, 1, 7..13; 143 lacks 8..10; every sprite has 2..5; the spells'
  effect frames; the moat bands).
- Message functions: the inlined VC6 std::string arms around `msg = formatString(...)` / `msg += ...` are triaged by
  the pattern (a fresh temporary into a fresh local: npos clamp, this == &rhs, null buffers, the copy arm of a frozen
  or empty source, the destructors' shared arms) - `unreachable` with the site named. getName's '' arm (type < 0 or
  > 150) is `crash`: army::initialize copied the traits from past the heap table's ends first.
- Separate random streams per new case kind (`std::mt19937(it * K + c)`) keep the existing cases of a test as they
  were.

Left: see docs/status.md (main's visible turns, the target dialogs, the drawing's extent arms, the spell book's pages).
