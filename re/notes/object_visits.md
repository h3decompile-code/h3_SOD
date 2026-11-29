# Adventure-object visits (advManager::dispatchEvent)

`advManager::dispatchEvent` 0x4a84f0 (GOG; ENG 0x4a8160) and its arms, ported into `src/h3/adv/object_visit*.cpp`
(entry `h3::adv::DispatchEvent`, `object_visit.h`). Tests (`tests/difftest/diff_object_visit.cpp`):
- `Diff_ObjectVisits`: random visits of random heroes to every object entrance of the test maps, computer and
  human, dialog answers and aiValueOfEvent from equal scripted streams; dialogs, visit flags, hero context and the whole
  game compared after each visit. A refusal of ours is undone (snapshot) and the image is not run.
- `Diff_AiMoveVisits`: philAI's moveHero (the AI move stand) with doAIEvent's dispatchEvent for real on both sides for
  the ported types (the image's own dispatchEvent through the `g_imageVisit` hook of `ai_move_stand.h`, ours through
  the stand's `events.dispatchEvent`); aiValueOfEvent and the valuations for real (ours from the round's copies).

## Shape of the port
- `VisitWorld` carries the game, the hero context (mobilize/demobilize), the ownership context, the victory context,
  the level world, the texts and callbacks for what is not ported here (aiValueOfEvent, aiEquipArtifacts, the
  adjacent monster's fight, valueOfWarFactory). Every function returns 0 or `kNotReproduced` with `w.refused` naming
  the arm that refused.
- Human dialogs (`normalDialog`) are recorded (`game::EndGameDialog`: text + the eleven arguments) and answered by
  `w.answer` (the window manager's `m_dialogReturn`). The bottom-view message (`bvResMsg`), the shipyard window and the
  reward window (`extendedDialog`) are recorded too with pseudo types −100, −101, −102.
- `DispatchEventPorted(type, human)` says which (type, side) pairs are ported; the rest refuse.

## Arms ported
- Primary-skill objects, arena, library, schools of magic/war, every boost (buoy, swan pond, faerie ring, mermaid,
  fountain of youth, oasis, rally flag, watering hole, fountain of fortune, idol, temple, stables, magic spring and
  well), lean-to, mystical garden, water wheel, windmill, border guard/keymaster/border gate, lighthouse, observatory,
  pillar of fire, hut of magi, eye of magi, sanctuary, monolith exit.
- Pickups and treasures: eraseObj (+ the erase record), campfire, resource (guards via battle), flotsam, sea chest,
  survivor, scholar, treasure chest, ocean bottle, sign, corpse, wagon, warrior's tomb, spell scroll, artifact (free,
  skill, pay, guarded), witch hut, tree of knowledge, learning stone, the three shrines.
- Moves: boat, anchor (+ checkAdjacentMon), monoliths one/two way, whirlpool (doWhirlpool), subterranean gate, cover
  of darkness.
- Owned objects: mines (guards), dwellings (AI), garrisons (AI), shipyard, refugee camp (AI), sirens, prison, pyramid.
- Pandora's box (doEventBlackBox, giveBlackBoxReward with addReward/showRewards).
- Creature banks: doEventCreatureBank, doEventDragonCity, doEventUndeadLair (derelict ship, crypt, shipwreck),
  creatureBankEvent.
- Computer purchases: university, hill fort, war machine factory, black market (`ai_town_visit.cpp` exports), obelisk
  (aiAttemptPuzzleGuess); a human's obelisk (viewPuzzle) and altar of sacrifice (below).
- Battles: `Visit::DoCombat` = advManager::doCombat for two computer sides (aiQuickCombat, checkForHeroDefeatWin,
  checkEndGame, the turn-duration pause of g_goSolo), `FightArmy`, `CombatMonsterEvent` (combatMonsterEvent's stack
  split with the reorder table 0x63df94).

- Wandering monsters (`object_visit_monsters.cpp`): doEventWanderingMonster / doWanderingMonsterResult with
  getLikeModifier, the force modifier (aiApproximateStrength), Diplomacy (+1 for a human on the easiest difficulty),
  monstersJoin / monstersSellOut (aiBribeMonsters) / monstersFlee / monstersFight / monstersGiveReward,
  NewfullMap::notifyMonsterDefeated (the monster quests' killer). `h3::adv::WanderingMonster` is also the fight of a
  monster next to a step (checkAdjacentMon, adv_step's callback).
- Heroes and towns (`object_visit_heroes.cpp`): doEventHero (exchangeSpells, aiFriendlyHeroMeeting, the town of a hero
  in a gate, the battle) and townEvent (entering an own town: aiEnterTown; capture of an empty town with heroLoses of
  the garrison hero, claimTown, destroyExtraCapitol, the loss/victory checks; the battle against the garrison, the
  garrison hero or the visiting hero with the garrison merged; giveSpells and the totals' victories). townEvent's left
  side is getCurrHero, not the visiting hero. A hero met at a monolith/gate exit.
- Seer huts and quest guards (`object_visit_quests.cpp`): doSeerEvent (getValue for the AI: `AiSeerHutValue`,
  h3/adv/ai_event.h), TQuestGuard::doEvent, the nine classes' proposal/progress dialogs (normalDialog or the extended
  window with pictures), takePayment, giveReward, getRewardType/Extra, the empty hut's rand() % 3.
- The Cartographer for a human (makeTerrainVisible).
- A human's town screen (town::view) is recorded as a window of type −103 in which the human does nothing.

## A human player's windows (VisitWindows, 2026-10-29)
The visits call `VisitWorld::windows` (`h3::adv::VisitWindows`, object_visit.h) for the windows a human opens; the
game runs the real ones through `h3::ui::screens::ScreenVisitWindows` (visit_windows.h), Diff_ObjectVisits records
them on both sides (pseudo types -104 recruit, -105 tavern, -106 market, -107 swap, -108 thieves' guild; the image's
calls are patched to recorders). Ported:
- dwellings (doEventCreatureGenerator's human prompt, advevent 35/36 with crgen1/crgen4 names; the free creatures
  of level 0 join, genrltxt 423/424/426; generatorEvent repeats that loop without the join lines - a mixed
  dwelling of the local player shows "no creatures" for the joined ones - then recruitUnit over the hero's army,
  view only for another owner);
- the refugee camp (advevent 44/112 with g_quickViewText; recruitEvent: hero::belongsToHuman is false for a hero of
  no owner, whose aiRecruitRefugees reads player -1: refused);
- the war machine factory (advevent 157; recruitUnit over the hero with the three machines on one stock of 4000);
- the map tavern (doMapTavern: doTavern with g_mapTavern, then hero::hire at the tavern's point: `adv::MapHire`);
- the trading post, the freelancer's guild and the black market (doMarket's entry points; the markets' globals
  persist in ScreenVisitWindows: the trading post keeps the previous g_marketHero);
- the heroes' meeting (heroSwap: RunHeroSwap, the swap window's clicks from the screens block);
- the Den of Thieves (advevent 142, TThievesGuildWindow(99)).
Window tests: Diff_MapRecruitWindow (new, scripted input over the armyGroup and hero constructors), and the existing
Diff_TownTavern (map form), Diff_TownMarketWindows (every source), Diff_HeroMeeting, Diff_TownThievesGuild.

## The rest of the human windows (2026-10-30)
Diff_ObjectVisits records them (pseudo types -109 garrison, -110 join over an army, -111 join over one stack, -112
hill fort, -113 university; the image's entry points or dispatchEvent's calls patched to recorders), the windows
themselves are compared by `tests/difftest/diff_map_windows.cpp` on the screens' stand:
- the garrison window and doMonsterJoinDialog (`src/h3/ui/screens/garrison_window.*`, Diff_MapGarrisonWindow):
  type_garrison_base_window over townManager's strips without a town (GarrisonManager keeps g_townManager's fields
  across windows); the visits open it for a garrison (after the battle of another team's: refused for a human), the
  overflow of joining or bought monsters and of a seer's creatures (one stack), a Pandora's box's creatures and the
  own mine's guards ("leave guards", flag 1).
- the Hill Fort (`hill_fort.*`, Diff_MapHillFortWindow): THillFortWindow with hillFortWindowHandler over
  h3/town/upgrade.h; the window works on getCurrHero (the current player's current hero), not the visiting hero.
- the university (`university_window.*`, Diff_MapUniversityWindow): the map's (then the info flag) and the
  Conflux's picture.
- the puzzle window (`puzzle_window.*`, Diff_MapPuzzleWindow): TPuzzleWindow and updatePuzzle only (see below).
- the guards' prompts of a human (mine 84/187, dwelling genrltxt 422 with gArmySizeNames, a customised resource or
  scroll: the treasure's message if any, a customised artifact: the message or genrltxt 421 over the guards' list,
  fightForArtifact: 421 and on a decline advevent 11) and the human's lines after a won battle (the mine cleared 85,
  the resource's bottom-view line, advevent 8 for a scroll or artifact). VisitTexts::armySizes is new (Arraytxt's
  gArmySizeNames; the play loop's VisitTexts must fill it for human visits).
Findings:
- type_monster_join_window passes its join flag on as selectArmy's owner-cell flag: the join window's selection
  lines are townCommand 33/34 ("garrison/visiting hero") instead of 12/32.
- The hill fort's "free" (genrltxt 345) is cut at ten characters by the resource text's terminator; a gold cost of
  ten digits or more runs on into the resource's number; "not available" (346) runs over the resource text.
- The garrison windows leave their two strips in g_townManager (leaked) and set m_townToView to NULL.
- On the screens' stand the right-click help popups (CHeroWindowEx::processRightSelect) are the image's
  normalDialog(text, 4): the stand now records ours (UiHost::HelpPopup) as dialogs too.
- H3_FULL Diff_ObjectVisits (2026-10-30): 1 of 38886 visits parted: Crimson and CloverA.h3m round 0, a computer
  hero meeting (hero 112 of player 4 meets the allied hero 37 of player 2: the image gives it the Inexhaustible Cart
  of Ore, 0x70, in body slot 9, ours does not). Fixed (it was the stand's): aiSwapArtifacts values an artifact for
  the receiving hero with its owner's AI resource values (the income effect), and Round::Prepare
  (tests/difftest/ai_turn_stand.h) wrote only the current player's g_aiPlayers entry into the image: the other
  players' entries kept earlier rounds' values while ours were 0. The other players now get the current player's
  resource values on both sides. (It reproduces with H3_FULL=1 H3_NEWMAP_ONLY="Crimson and Clover" alone.)

## The obelisk's puzzle and the Altar of Sacrifice for a human (2026-10-30)
- The obelisk (`Visit::Obelisk`, `Visit::ViewPuzzle`): a new obelisk shows advevent 96, then advManager::viewPuzzle
  0x41a7f0: demobilizeCurrHero(0, 1), game::setupPuzzlePieces(pos, 0) (sRand, the board) with pos =
  game::getLocalPlayerGamePos (g_localGamePos or the hot-seat rule: `VictoryContext::localGamePos`, not
  g_netLocalGamePos), then `VisitWindows::Puzzle(pos's alignment = playersInfo.townType, the board, the map has
  obelisks)`. A scan of viewPuzzle's calls shows nothing else changing the game: the mouse, the sample, the board
  under the window (puzzleDraw: completeDraw at getPuzzleOrigin with the grail's mark, Colorize, the fizzle, the
  gems; pixels, not ported), redrawAdvScreen, switchAmbientMusic and setEnvironmentOrigin (the sounds) unless the
  world view is open. ScreenVisitWindows::Puzzle runs TPuzzleWindow with updatePuzzle(1) and, with obelisks,
  updatePuzzle(0) (the pieces' tables: SetPuzzleTables).
- The Altar of Sacrifice (`Visit::AltarOfSacrifice`, `src/h3/ui/screens/sacrifice_window.*`): for a human
  type_sacrifice_window(hero, getLocalPlayerGamePos) run modally, reseed, setInfoFlag(sacrifice, g_netLocalGamePos);
  a computer does nothing. The window: the artifact mode for the classes outside Inferno, Necropolis and Dungeon,
  the creature mode for the classes of Inferno and later towns (both for Stronghold, Fortress, Conflux); artifacts
  are worth 1000 / 1500 / 3000 / 6000 by class, creatures AI value / 40 * 5 each, both times the hero's experience
  factor (Learning); the sacrifice's experience goes through hero::giveExperience(total, 1, 1) (the visit's
  GiveExperience: the level-up window, the level limit). Findings kept as the original has them:
  - hero::getEquippedArtifacts(1) counts nothing (its war-machine test is inverted): "sacrifice all" is enabled only
    by a backpack artifact (it still offers the worn ones when clicked);
  - Escape does nothing in the window (the OK button's only hotkey is Enter); exitDialog runs only on an expired turn
    timer and returns just the held artifact: the artifacts put on the altar are lost then; OK returns them;
  - sacrificing artifacts destroys the held artifact too (its value was counted when it was picked up);
  - the creature mode keeps one creature only when every other slot is offered to its limit (getMaxAmount).
- Tests: `Diff_MapSacrificeWindow` (tests/difftest/diff_map_windows.cpp: random heroes of every class, worn and
  backpack artifacts, armies, Learning; clicks on the doll, the backpack and its arrows, the altar, the army slots,
  the slider and the buttons, ending with OK or Enter; hero::giveExperience recorded on both sides, creatureClick's
  centerWindow of the stand's fake creature window skipped; H3_FULL 300 windows, 79 sacrifices). Diff_ObjectVisits
  records the windows as types -114 (puzzle: the alignment, the board, obelisks) and -115 (altar: the hero, the
  player); the image's viewPuzzle is replaced by its own demobilizeCurrHero and setupPuzzlePieces plus the record,
  the altar's constructor, doModal and destructor by the record.

## Not ported (refused)
- Every battle with a human side (the combat screen). The puzzle's board under the window (puzzleDraw /
  completeDraw, Colorize, the fizzle) is not drawn: pixels only.
- H3_FULL Diff_ObjectVisits (2026-10-29) showed two computer townEvent visits parting; both were master's defects
  that the new random path reached (with the human windows' visits skipped and the random stream unchanged they
  stayed): the empty town's garrison hero lost through heroLoses did not model hero::deallocate's mobilizeCurrHero
  (now `Visit::HeroLosesInPlay`, as the battles do), and the victory checks took g_currentPlayer for the local
  player's record (`VictoryContext::currentPlayer`; checkForTotalCreatures counts g_currentPlayer's heroes and
  towns). H3_FULL now green (1249 human windows).
- townEvent without a current hero (the original dereferences NULL); a hero meeting itself / defending a town against
  itself (only the test makes these: the original's armies alias).

## Findings (heroes, monsters, towns, quests)
- The AI path of doCombat (aiQuickCombat) never calls notifyMonsterDefeated / notifyHeroDefeated: a computer that kills
  a quest's monster in battle does not satisfy the quest; joining, bribing and fleeing monsters do notify.
- monstersGiveReward's dialogs show the empty string 0x691210, not g_text.
- TSeerReward::giveReward's mana: a sum below 0 adds the hero's own mana again; the creature quest's takePayment
  lowers the quest's counts as it dismisses smaller stacks.
- doSeerEvent checks the proposal by the local player's bit, TQuestGuard::doEvent by the hero owner's.
- The resource quest's proposal and the progress of the artifact, creature and resource quests have no time limit.
- In the test the image's checkEndGame acts only with g_thisNetGotAdventureControl: VictoryContext::adventureControl
  is read from the image. heroLoses' and claimTown's checkEndGame are counted on both sides; convertObject's DEF is a
  stand-in (FakeDefLoad) so the image's resource cache stays clean. Diff_ObjectVisits' aiValueOfEvent is scripted in
  the image, so townEvent's aiEnterTown does nothing on both sides there (it runs for real in Diff_AiMoveVisits).

## sRand's seed
Every sRand of a visit (combatMonsterEvent, creatureBankEvent, the obelisk's guess, checkLevel) writes
`VisitWorld::level->lastSeed`; the caller keeps the game's `lastSeed` in step (the AI move host already keeps the
seed in the level world during a move). Comparing values to decide which one is newer is wrong: a level-up can give the
same seed as before the visit.

## Findings
- creatureBankEvent's reward creatures and doEventUndeadLair use `hero::belongsToHuman()`, not the dispatch's
  humanPlayer: a computer-owned hero visited "as a human" gets the computer's path in the lairs.
- doEventDragonCity: a computer at an EMPTY utopia still asks aiValueOfEvent and fights the (empty) guards when it says
  yes; only a human is stopped by the "emptied" message.
- hero::deallocate(gameLoaded) calls `mobilizeCurrHero(0, 0, 1)` and `hideRoute(0, 0, 0)` before the hero leaves its
  owner's list: a dying current hero gets its context set (cursor type, mobility) first. `OwnershipContext::mobilize`
  models it (set by the visits' battles only; elsewhere unset = not modelled).
- The test must not call the image's ResourceManager (initializeAdventureEventText etc.): it fills the image's
  resource cache and later loader tests compare that cache. The texts are given as stand-ins instead.
