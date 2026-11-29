# The end-to-end test from the main menu (Diff_E2EMenu)

Block of 2026-11-01 (round `e2e-from-menu`). Why: hand play found bugs by playing `h3_game` that no test caught
(empty hero slots drawn as Orrin; a third icon in the treasure chest's dialog). The diff tests start from state the
original exe prepared, so the seams between our subsystems and the app (the lobby → newMap → the game loop → the
screens) were never compared with the original. This test drives both whole games from the main menu with the same
input and compares them after every step.

## The stand (`tests/difftest/e2e_menu_stand.*`)

Two whole games in one process, each on its own fiber:

- **The image**: its C++ static initializers (`__xc_a..__xc_z`, GOG 0x65e000..0x65f1e8: _cinit's second `_initterm`),
  its own `earlySetup` with the real `initMainClasses` (every manager), then `oldmain` itself: the main menu, the game
  type window, the lobby, newMap, `advManager::open`, the executive's main loop with the adventure manager, its
  dialogs, the town and hero screens, the computers' turns. Only the outside world is replaced:
  - the registry and the desktop (`prefstand::FakeHost`; both sides get the same registry: the defaults a first run
    writes, with "First Time" 0 - the first run plays the intro and times the Bink video, whose benchmark divides by
    the frame rate of a video that did not play);
  - the screen: `g_initWin` (0x6aac70) references a buffer, so `heroWindowManager::open`'s bitmap is it; the RGB 565
    masks and the resource manager's colours as `initGraphics` sets them; `robAppBlit` is counted;
  - `process1WindowsMessage` is the stand's poll; `pollSound` returns; the pointer's drawing (setPointer, hide, show)
    is skipped and `mouseCoords` gives the stand's pointer; `GetKeyState` the stand's qualifiers;
  - video (videoOpen/Play/NextFrame/DrawCurrentFrame/Pause/Resume/Close/Restart/Playing/NeedsUpdate/DrawRects: nothing
    plays), sound (soundManager::open, startMP3, stopAllSamples, serviceSounds, launchSample, loadPlaySample:
    recorded), the DirectPlay lobby (`testIfLobbyLaunched` 0);
  - IFC20.dll (the force-feedback mouse) as without the device: `CImmEnclosure` is constructed and destroyed, its
    `Initialize` fails; `TImmMouseEffect` throws and catches `t_create_failure` as on every machine without the mouse;
  - the files: the image's current directory is the stand's folder (maps\ with the case's map, games\,
    random_maps\); `DATA\...` reads go to the game folder (read only: a creation there is refused, a read-write open
    reads), `DeleteFileA` there is refused; `MessageBoxA` recorded; `ExitProcess` and `shutDown` end the side;
  - `time()` (GOG 0x6198e0) returns a fixed date (as ours: `App::timeSeconds`).
- **Ours**: h3_game's `App` (`src/app`, now the `h3app` library; `main.cpp` alone makes `h3_game`) with
  `Options::headless`: no window, `Platform::feeder` instead of the message loop, `Platform::clock`, the stand's
  qualifiers; its own user folder (`<stand>\ours`: a generated map or a save must not be seen by the other side), the
  stand's maps folder (`Options::mapsDir`), the same registry (`StartupHost::PresetValue`) and a fixed desktop.

**Input**: each step's messages (a click: move, down, up; a key: down, up) go through each side's window procedure
handlers - the image's `keyboardMessageHandler` 0x4ec0e0 / `mouseMessageHandler` 0x4ec290, ours `Platform::Feed`.

**Waiting**: a side yields to the controller when it polls in a loop that waits for input with its queue drained -
the image: `process1WindowsMessage` called from `heroWindowManager::doDialog`, `doDialogDraw`, `doQuickView` or
`executive::mainLoop` (the call site by `_ReturnAddress`; the executive's loop only while `g_currentPlayer` is a local
human: it runs the computers' turns too), ours: `Ui::IdlePoll` (the same loops: `DoDialog`, `DoDialogDraw`,
`DoQuickView`, `ExecutiveDialog`). A side that polls 400000 times with nothing to do outside such a loop is taken as
waiting (reported).

**Time** (`Clock` in the stand): reading a clock does not move it; each side's time advances 1 ms per poll outside an
idle loop (the delay loops) and every 20000 reads without a poll; at each step both clocks are set to the later of
the two plus 500 ms. So what time decides (the animation tick, the bottom view's and the dialogs' timeouts) is decided
by the same clock at a step's start, and the number of clock reads of a side does not matter.

**Child process**: `Diff_E2EMenu` runs each case in a child (`Zz_E2EMenuCase`, `H3_E2E_MENU_CASE`), a copy of the
test program without `IMAGE_DLLCHARACTERISTICS_NX_COMPAT`: with DEP on, Windows refuses the SEH handlers of the
image (it is private memory, not a loaded module) and any C++ exception of the image (a missing archive, the
force-feedback mouse, ...) kills the process. DEP's policy on this machine is OptIn, so the copy runs without it. The
child also starts with oldmain's globals untouched by other tests.

## What is compared after each step

- **The screen** (the 800 x 600 surface the window manager draws into), pixel for pixel. The pointer is not part of
  it on either side.
- **The dialogs**: every `normalDialog` (all 12 arguments) and `extendedDialog` (text, rewards, x, y, timeout) call
  since the last step, in order (the image's are recorded through trampolines at their entries).
- **The CRT rand** (the image's `_getptd()->_holdrand` against our game's `Random`).
- **The whole game state** (`wholecmp::CompareGame`) once ours has a game. After newMap, once: `e2etest::AdoptGarbage`
  (the stack bits newMap leaves, as the E2E tests) and the town records' bytes `town::town` leaves and newMap does not
  write (portalCount and the mage guild's slots past `guildSpells[level] + 1`: processOnMapTowns copies one stack
  object into every town, so these are the image's stack bytes).
- **The animation tick** (advManager +0x100): the original's walk and the computers' visible moves draw each step's
  frames inside moveHero (not ported: re/notes/app.md), so the tick may drift in such a step. Where it differs, ours
  takes the image's and both maps are drawn again at that tick (the image's `advManager::completeDraw` 0x40f3f0 and
  `heroWindow::drawWindow` 0x5ff020 of the windows over the adventure window; ours `App::redrawMapView`) before the
  screens are compared; each alignment is printed ("note: animation tick aligned").

Diagnostics: `H3_E2E_SHOTS=<folder>` (PPM screens of a step that differs; with `H3_E2E_SHOTS_ALL` every step),
`H3_E2E_TRACE` (the stand's milestones, both sides' dialog nesting and the image's event records),
`H3_E2E_CALLS=a,b,...` (image functions recorded with their return address, the rand and the current player, through
a register-saving thunk), `H3_E2E_WATCH=<offset>` with `H3_WATCH_WRITE` (the writers of a dword of the image's game
object), `H3_E2E_HERO=<id>`, `H3_E2E_KEEP` (the stand's folder kept), `H3_E2E_MENU_ONLY=<case>`,
`H3_E2E_MENU_LIMIT=<seconds>`.

## The cases

| Case | Script | Sample | H3_FULL |
|---|---|---|---|
| A Hard Journey | main menu, new game, single, begin, the first day's event, a hover, the route and the walk to the sulfur (the bottom view's message), the treasure chest's choice (gold), the town screen (T, Enter, Esc), the hero screen (H, Enter, Esc), end turn with the "heroes can still move" question, the computers' turns | 2 days | 6 days |
| Ina the mage | the lobby's advanced options (difficulty 3, the first seat's town and bonus), begin, the start messages | begin | begin |
| Knee Deep in the Dead (RUS) | the walk into a zombie, a visible battle by hand and auto combat, the results, the level-up, the hero screen | battle | battle |
| the random map | the random map's panel in the lobby | lobby | lobby |
| A Hard Journey (save/load) | begin, the walk to the sulfur, S (the save window, its default name, Save, the "saved" message), L (g_gameCommand 102: oldmain's load arm, the game type window, the lobby's load list), the loaded game's days | 1 day | 2 days |
| A Hard Journey (restart) | begin, the walk, O, Restart, yes (g_gameCommand 107: oldmain's restart arm), the restarted game's start message and days | 1 day | 2 days |
| Long Live the Queen (opt-in: `H3_E2E_MENU_ONLY=5`) | new game, campaign, RoE, the first campaign, its first bonus, Begin, the start messages, the chat's nwcredpill (checkEndGame(1)), oldmain's end of the game (completeCurrentMap, saveGame(1)'s save window and message), the next scenario's briefing, its bonus and Begin | - | - |
| Campaign endings (case 13, coverage round 17) | the hot seat lobby left; RoE campaign 0 won, 1, 2, 4, 5 marked completed in both games, Song for the Father won (oldmain's campaign-3 arm), its scored save loaded (the RoE window, the secret campaign's briefing cancelled and begun, campaign 6 won), the SoD set: campaign 15 won, 13, 14, 16, 17 marked, campaign 18's first five scenarios (re/notes/cov17-logic.md) | yes | yes |
| Tutorial (case 14) | maps\tutorial.tut copied from RUS/Good Witch, Bad Witch: doNewGame's tutorial arm, a day | 1 day | 1 day |
| Campaign restart (case 15, opt-in: `H3_E2E_MENU_ONLY=15`) | the first RoE scenario restarted (oldmain's RESTART_ID arm in a campaign), then won; open: 5 pixels of the map behind the start messages | - | - |

The two bugs found by hand fail the test when reintroduced (checked by hand): the lobby without
`map::InitPlayerData` (players' hero slots 0 instead of -1 in the state; the hero buttons drawn with Orrin), and
`NormalDialogFromCall` reading special/timeout as the third icon (the chest's dialog's arguments and its screen with
a third icon).

## What it found (fixed)

The seams no test compared:

1. **The lobby's setup options never reached the game** (`play::SetSetupOptions`): the original's lobby edits
   `game::m_setup` in place and newMap reads it there; ours kept it in `LobbyGame::setup`, so newMap ran with
   difficulty 0 (the human's starting resources were the easy ones), no town choices, no starting bonuses.
2. **`g_newMapStartingBonus` and `g_startingHeroOverrides`** (`NewMapGame::lobbyBonus`, `start.lobbyHeroes`: the same
   globals as `LobbyGame::newMapStartingBonus` / `startingHeroOverrides`) were not given to newMap: the bonus 0
   (artifact) instead of 3 (random) changed the RNG's draws at once.
3. **setupOrigData's other fields were dropped** (`play::ApplyOrigData`, `LobbyGame::origData`; `map::ApplyOrigData`
   now writes the obelisks' and cartographers' visits and the week's and month's types): a second game from the menu
   kept the previous game's week/month types, obelisk and cartographer visits; also the grail's finder, isCheater,
   game+0x1f454, the name at +0x1f4d5, +0x1f644.
4. **game::game's defaults**: `HeroExtra`'s constructor (GOG 0x4ce4b0) builds every `type_artifact` of the hero
   setups as {-1, -1} (`ScenarioState()`); SCampaign's indices -1 / 21 (`NewMapGame`); the cartographer masks 0x100,
   0xbf, 0x40 (`VisitState`).
5. **The start of a new game**: h3_game ran doNewTurn first; the original runs `advManager::open`
   (`resetAllPlayerVisibility`, `setInitialMapOrigin`'s `mobilizeCurrHero`, `setHeroContext` of the first hero) and
   only `checkForTimeEvent` / `checkForTownEvent` (`play::StartEvents`), then the executive's loop.
   `resetAllPlayerVisibility` was an open audit gap (re/notes/audit.md); on Ina the mage it adds 29 shroud records.
6. **extendedDialog** (the events' and the AI's gifts' rewards) was shown as a normalDialog with the first two
   rewards: ported (`App::RunExtendedDialog`: pages of eight icons, the 256x128 box with the text at (25, 30)).
7. **The normal dialog's choice**: h3_game's handler took 0x7803/0x7804 for `DIALOG_RETURN_CHOICE_1/2` (they are
   0x7809/0x780a, the icons' frames): a chest's or a level-up's choice could not be picked; the level-up answer read
   0x7804 too.
8. **The bottom view**: the visits' `bvResMsg` was only recorded (`VisitWorld::bottomViewMessage`); 12 visits call
   `overrideBottomView(BOTTOM_VIEW_DEFAULT, -1)` and `updBottomView(0, 1, 1)` before a human's question
   (`VisitWorld::bottomViewDefault`: arena, schools, treasure chest, pyramid, mine, dwelling, custom resource and
   artifact, fightForArtifact, creature bank, dragon utopia); doNewTurn's new-turn view ("day N", 3 seconds;
   `TurnHooks::newTurnScreen`).
9. **advManager::handleMapEvent** (GOG 0x4a0ed0) was a stub in h3_game: ported (`adv::MapEvent`; the computers'
   turns use it through `AiTurnHooks::portedMapEvent`).
10. **The adventure screen's parts of the context functions**: showRoute's move button (changeButton) and its
    `advManager::updateScreen` (the animation tick and a poll) instead of a full window redraw; setHeroContext's
    and setTownContext's spell, sleep and move buttons; heroView's adventure part (`HumanTurn::HeroScreenOpen`/`Close`:
    the hero demobilized, reseed, its maximum movement) around the hero screen; the walk's step redraws the map, the
    radar and the hero's bar (`updateHeroLocator(-1, 1, 1)` after each moveHero) - a full window redraw drew the chat
    edit's background over the rollover line.
11. **The lobby without a map or a seat**: Begin showed nothing (a refusal); the original says
    `GENERAL_TEXT_NO_MAPS_TO_PLAY` (530) / `GENERAL_TEXT_MULTIPLAYER_POSITION_REQUIRED` (531).

12. **A soft lock on a message event (a hand-play report, 2026-11-02)**: the campaign CRAG.H3C (HD's MegaPack), the
    first scenario, day 2: Crag Hack steps on a map event at (50, 66, 0) (template 238; a message, no guards, no
    rewards, human players only, cancelled after the visit). The original's handleMapEvent / giveBlackBoxReward
    (events.cpp) shows a human's non-empty message through extendedDialog(msg, rewards, -1, -1, 0) even without
    rewards: the 256x128 box with the text and OK. Our visit records it as the rewards window (type -102, the text
    then `\x01` and the rewards; the record matched the image), but the screen's answer (app/adventure.cpp) handed
    every record but -100 to normalDialog: a box of type -102 with no button and three icons of resource 0 (wood).
    The shipyard's record (-101) had the same fate. Fixed: `App::ShowRecordedDialog` dispatches on
    `h3::adv::ClassifyRecordedDialog` (h3/adv/recorded_dialog.h): the rewards window through extendedDialog, the
    shipyard through doShipyard's window, the town screen through town::view, a normalDialog type only when its box
    has a button (`h3::ui::NormalDialogClosable`); anything else is logged, never shown. `App::RunNormalDialog`
    refuses a type without a button too. Tests: `Diff_RecordedDialogs` (no game data: every record type through the
    App's dispatch; fails on the old code), the object visits' comparisons check every record of ours is showable,
    and Diff_E2EMenu fails on any box of ours without a button. Audit of the other call sites (the visits'
    Dialog/DialogArgs, the human turn's prompts, the combat manager's, the screens' NormalDialog): types 1, 2, 4, 7,
    10 or the windows above; nothing else found.

Also: `Diff_H3m_Scenario` starts its image game object as zeroed memory (not game::game's), so its ScenarioState starts
with zeroed hero setups too.

## Block 2 (2026-11-02): oldmain's g_gameCommand arms, saving and the end of a game

What the new scripts found and the block fixed (`src/app`, `src/h3/ui/menu`):

1. **The save window** (TSingleSelectionWindow(2)) refused: ported (CSaveGameEdit with its keys, saveValid with the
   overwrite question, backupGameHeaders around the list, the save strip and the 16-row list); `App::SaveGame` is
   saveGame 0x418160 (the suffix by the humans, disableButtons / redrawAdvScreen / enableButtons) and
   `App::WriteSavedGame` game::saveGame 0x4beea0 (games\ path, m_saveFileName unless an automatic name). h3_game
   wrote every save to `h3_game.GM1` before.
2. **game::loadGame's draws**: setupOrigData first (hero::initialize draws), NewfullMap::loadMapObjects' default CObject
   (one random(0, 255)) and each object's animation offset random(0, 255), the quests' type_quest rand(); the
   monster identifiers and the scenario towns cleared. The objects' "random byte" `AdoptLoadGarbage` copied is these
   draws (the adoption stays harmless).
3. **The adventure window's statics** (previousLevel, previousImage, the last hover) were reset per game: the second
   game's elevation button showed the recoloured icon.
4. **The restart** read the lobby's copy of the setup (the starting heroes -1, the bonuses random) where the original
   reads game::m_setup with newMap's resolved heroes and bonuses; the bonus was read as int32 (it is char[8]: the
   read ran past the setup). resetGame left the previous lobby's setupOrigData rest to newMap.
5. **checkEndGame never acted in h3_game**: g_thisNetGotAdventureControl (computeAdvNetControl in runGame) was never
   set, and a game over did not end the game's loop (the human screen now stops on g_gameOver).
6. **The campaign briefing's flash** used `+= 125` for GameTime::nextFrameTime (a late frame caught up several flashes).
7. The game's SCampaign record (`rest.campaignInfo`) never followed `App::campaignState` (a .CGM save had none); the
   briefing's setupOrigData and choice now reach the game (`CampaignBriefHost::CampaignChanged`).

The stand: `binkw32!BinkPause` and `mss32!AIL_stream_status` stubbed (the campaign window and briefing call them
directly); the scenario prologue/epilogue playback (TCampaignBrief::MapTextStruct::play 0x488fb0: video, speech and
the scrolling subtitles) runs on both sides since 2026-11-20 (h3_game plays it since decomp-left71; no sound device
on either side); `GetDiskFreeSpaceA` is hooked to a fixed answer (re/notes/e2e-case13.md).

## Open (found, not fixed in this block)

- **A campaign scenario's start** (case 6): closed in coverage round 11 - the case now plays the whole first RoE
  campaign (three scenarios won by nwcredpill, saved, the next briefing, the congratulations, the high scores) and runs
  in the sample. Fixed on the way: the briefing's setup (select's scenario setup, the difficulty buttons) is game::m_setup
  in the original - `App::GameSetupChanged` mirrors it into the game state; the save / load window's setup edits the same
  (`LobbyHost::GameSetupWritten`, ours after each update round and the restore; the windows start from `App::GameSetup`
  after a game); the save window's constructor resets g_newMapStartingBonus / g_startingHeroOverrides, which the game
  model keeps as copies (`App::SaveGame`); `HumanTurn::CheckEndGame` (the cheats' check) did not write
  checkPlayerLoss's countdowns back (the second scenario's "last town" warning: the save held -1 instead of 7). Adopted
  as undefined: the campaign header's stack bytes (`UndefinedHeaderByte`, after every briefing), the hero setups'
  position bits outside x / y / z, a neutral town's +0x32. The case then loads the last won scenario's save from the
  main menu (the campaign load list, runGame skipped as scored, the next set's campaign window): ours listed no campaign
  saves at all (the lobby read a dialogReturn field nothing set, not the window manager's: g_selectionCampaignMode never
  1), and the scored load kept the save's local flags where the lobby's seats are the game's (oldmain now copies them).
- **A restart inside a campaign scenario**: oldmain's campaign RESTART_ID arm (getCampaignFileName, the header's load,
  applyBriefingChoice, CampaignHeaderStruct::startScenario) matches in the game state, but now and then the visible
  hero behind the next start messages is drawn at another frame (the animation tick the stand aligns after a restart):
  left out of case 6.
- **A route left pending over the end of a turn**: the next day the original shows the move button enabled, ours
  dimmed (the human turn's start does not run showRoute's button part; the restart script uses a hover instead).
- **The last campaign** (20, never true: the sets end at 19) and the dialogReturn path: after the final campaign the
  original goes back to runGame with the scored scenario while the last window's dialogReturn is not CANCEL;
  h3_game stops that loop after a hundred rounds.

- **The computers' heroes' `destZ`** after their turns: the image leaves 1 (an underground target, x and y -1), ours 0,
  on several maps (Ina the mage day 1, player 3's hero 40, with a teleport; Theophobia; MissionImpossible). The AI tests
  (Diff_E2E_AiDays) do not show it, so it is something the app's turn does differently (the visible move's context, the
  hero context on a computer's turn); to trace with `H3_E2E_CALLS` on aiChooseDestination 0x42e0b0 / attemptStep
  0x42fc50 / buildPath and `H3_E2E_HERO`.
- **The week's start** (A Hard Journey, day 7 → week 2): the image shows the new week's message, ours does not, and an
  event record's byte differs.
- **A boat built or summoned during play** (MissionImpossible): the boat record's stack bytes (+0x07, +0x19, +0x20)
  are the image's stack (as `AdoptRecordBits` adopts for newMap's boats) - a play-time adoption is needed.
- **Lord Rings**: the days' loop goes another way after the first end turn (the image waits in another state).
- **The computers' visible moves move the view** (the hot-seat case, RUS/Arrogance, day 2): the image's AI steps that
  the watched player sees recentre m_radarOrigin (moveHero's frames, not ported); h3_game's `Game::ComputerStep` draws
  the step centred on the hero and puts the origin back. The next human's handover (waitForPlayer's blackout) then
  shows another part of the map's edge, and the image's bottom view went from the new turn's view to the default one
  meanwhile (more clock reads). The hot-seat case stops after one day.
- **The random map**: the original's generator reads uninitialized heap and stack memory (re/notes/rmg.md), so the
  same seed gives another map in the image; comparing a generated game needs the image's `operator new` zeroed and its
  stack cleared during the generation, as `Diff_RmgGenerate` does.
- Not covered by the script yet: the town's actions (build, recruit); the in-game scenario information
  (CScenarioInfoDlg) and the new game / main menu arms (101, 108: the main menu itself runs them); a hero
  spell in battle (Christian's book is empty), the damage estimates (the info level option is 0).

## The visible battle (block of 2026-11-02, worktree `town-screen-1eb61f`)

Case 2, `RUS/Knee Deep in the Dead.h3m` (a standard map: Christian with a spell book between four zombies two cells
away): the route to the eastern zombie and the walk into its guarded cell, the battle's opening, the swordsmen's move,
the archers' aim (the hint line) and shot (good morale), the spell book (empty) and Escape, wait, defend, auto combat
(the steps then only move the pointer: a key or a click would stop it) to the end, the results window, the level-up
window (the first skill, OK), checkEndGame's "you lost your last town" message, the hero screen. Everything alike at
every step, including **the whole combat manager** (`Checker::BattleDiff`: our battle serialized by
`combat_stand::SerializeBattle` over a copy of the image's `g_combatManager` GOG 0x6993d0, so a field the model does
not hold compares as the image's own; left out with the reasons: the creature record's text pointers, the stacks'
loaded pictures and sounds, the dead lists past their count (the image's heap bytes), the update rectangle and the
containers, which are compared by content where the model keeps them).

Diagnostics added: `H3_E2E_MAP=<path under Maps>` (another map for a case's script), `H3_E2E_FIND_GUARDS` (the
monsters around the first player's heroes after the start), `H3_E2E_POLLS` (every poll outside an idle loop with the
clock, the image's with its call site), `H3_E2E_CALLS` now also prints the first stack argument (and the dword it
points to: a message's id) and the input queue's length, `H3_E2E_BATTLE_ALL` / `H3_E2E_BATTLE_DUMP` (every differing
range of the combat manager / chosen fields), the clocks printed when they differ after a step.

What the battle found (fixed): the frame clock - in a visible battle `resetCycleTimers` and `army::initClean` read
`timeGetTime` when they run (after the fade in, after each action), not the battle's start time, and processNextAction's
visible start (clearCombatMessages, updateGrid, a frame) and its resetMouse at every exit; the auto combat's input
(main reads the pointer's moves off the queue while the computer plays); the walk's frames (animateMove, the route's
arrows cleared per step, checkAdjacentMon's and doEventWanderingMonster's redraws with the monster facing the hero);
good and bad morale's animations; `army::army`'s defaults; doVictory's order around the results window;
executive::callManager's return to the map; h3_game never ran checkEndGame in a human's turn
(`g_thisNetGotAdventureControl` unset) and recorded its messages without showing them. Details: `docs/status.md`.
