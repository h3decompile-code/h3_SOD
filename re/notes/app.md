# h3_game: the game on our code (`src/app/`)

The first executable that runs the reimplementation as a game (2026-10-30). It is not a port by itself: it is the
platform layer and the wiring of the ported subsystems, with oldmain's menu loop ported from homm3-decomp.

## Running it

```
set H3_ORIGINAL_DIR=<workdir>\Original
set H3_GOG_EXE=<workdir>\Reference\GOG_Complete\Heroes3_GOG_Complete.exe
build\Release\src\h3_game.exe [--scale 2] [--map "A Hard Journey.h3m"]
```

Options (`src/app/main.cpp`): `--game DIR` (the game folder, default `H3_ORIGINAL_DIR`), `--exe FILE` (the exe whose
data sections hold the constant tables, default `H3_GOG_EXE`, else `<game>\_HD3_Data\Heroes3.exe`), `--user DIR` (our
writable folder; default `h3_user` next to the exe), `--scale N`, `--map FILE` (the lobby's map selected first),
`--script FILE`, `--log FILE`, `--hidden`, `--time-limit MS`, `-- ...` (the game's own command line,
interpretCommandLine).

Without `--game` the game folder is the exe's own folder or the current folder when it holds `Data\H3bitmap.lod`,
then `H3_ORIGINAL_DIR`, then the build's path; without `--exe` the tables come from `H3_GOG_EXE`, else the game
folder's English exe (`HEROES3.EXE` of GOG Complete, 2 732 032 bytes, or HD Mod's regenerated one, 2 826 240 bytes),
else the build's reference copy. A missing game or exe is told in a message box (not with `--hidden` / `--script`).
**A binary to give away**: `tools\build_portable.cmd` builds `build\Portable\src\h3_game.exe` with
`-DH3_GAME_PORTABLE=ON` (no path of the build machine inside; one file, the MSVC runtime linked in). It is put into
an installed English Complete / SoD 3.2 game's folder and started there; other languages are not supported yet.

The game folder is only read: the maps come from `<game>\Maps`; saved games and generated maps would go to the per-user
folder. The exe is only read as data (h3/res/exe_image.h); nothing of the game folder is run. The registry the
preferences read and write is in memory (`StartupHost`): the installed game's key is never touched.

### The script mode (unattended checks)

`--script FILE` feeds input as a player would (`Platform::RunScript`); each step waits until the game took the previous
events from the input queue:
```
wait 800          # milliseconds
click 640 60      # a left click at the client position (800 x 600)
rclick X Y        # a right click
rdown X Y / rup X Y  # the right button held / released (a quick view stays up between them)
hold N               # Shift 1, Ctrl 4, Alt 0x20 (decimal sum) held down until the next hold; 0 lets go
move X Y
key 0x1c          # a scan code (Enter 0x1c, Escape 0x01, E 0x12, H 0x23, D 0x20, arrows 0x48/0x50/0x4b/0x4d)
shot FILE.bmp     # the screen (with the pointer) as a 24-bit BMP
log TEXT
quit
```
A run that was checked (2026-10-30): main menu → New Game → Single → the lobby with the test maps → Begin on
"A Hard Journey.h3m" → the first turn's timed event → the hero's route (arrows) and walk (a resource picked up) → the
town screen (Rampart) and the hero screen → end turn with the "heroes can still move" question → seven computer turns
→ day 2 with the day's income. Crashes print the module offsets of the stack's code addresses; the link map
(`build\Release\src\h3_game.map`) names them.

## What is ours and what is ported

- **Platform** (`platform.*`, ours): a Win32 window, the RGB565 800x600 buffer the window manager draws into blitted
  with GDI (`StretchDIBits`, BI_BITFIELDS) on robAppBlit; the message pump feeds `InputManager::KeyboardMessage` /
  `MouseMessage` (the ported handlers of the window procedure); `timeGetTime` with `timeBeginPeriod(1)`; the software
  pointer (the pointer sets' DEFs and the exe's hot spot table `g_mouseHotSpots`, GOG 0x67ff50; drawn over the
  presented frame, not into the game's surface; cyan colour key as the original's pointer surface).
- **Startup** (`game_data.*`): `h3::game::EarlySetup` end to end (preferences, archives, the 57-step chain, the object
  templates, the AI's teams and artifact effects, the command line, the video and sound directories, initVars), then
  the constant tables the subsystems read from the exe (heroes, levels, towns, combat, attack, building masks, puzzle;
  the puzzle pieces' PCX) and oldmain's palettes (game.pal, Players.pal 16-bit and 24-bit). With the GOG exe every ENG
  HD table address goes through `h3::res::GogFromEng`.
- **oldmain** (`oldmain.cpp`, ported 1:1 where it is logic): the menu loop with GamSelBk.pcx, TMainMenu, doNewGame
  (TGameTypeWindow → doSinglePlayerWindow → the lobby), doLoadGame (the load mode), then the game.
- **normalDialog** (`App::RunNormalDialog`): normalDialog 0x4f6570 / doNormalDialog 0x4f6990 with
  normalDialogHandler / eventWindowHandler / waitHandler (kb.cpp): the ported layout (`h3/ui/normal_dialog.h`) run
  modally (doDialog, doQuickView for popups), the timeout, the choice buttons.
- **newMap** (`new_game.cpp`): the lobby's `LobbyHost::NewMap` is game::newMap(path, name, faces, version) 0x4c0520:
  TGzFile over the map and the ported `map::NewMap` with its context (the tables, the texts in the steps' shapes, the
  library from earlySetup). The context lives with the game (perWeek and the AI read it).
- **The game** (`adventure.cpp`): setupFirstPlayer, the adventure window opened (advManager::open), the first
  doNewTurn, then `play::RunGame` (the original's nextPlayer loop). A computer's turn is `play::AiTurn` (philAI::doAI).
  A local human's turn is the adventure screen: `screens::ExecutiveDialog` over the window manager and an adventure
  manager whose `Main` is **the ported advManager::main** (`adv::AdvMain`, `h3/adv/adv_manager.h`, 2026-10-30) with
  processKeyPress, processSelect, processDeSelect, processMapSelect and processRadarSelect. `InputHost` carries the
  handlers' calls: doAdvCommand's arms, setHeroContext / setTownContext, doEvent, processSearch, viewPuzzle and
  checkCastSpell go to `play::HumanTurn`'s commands; the screen's to the ported adventure window (knobs, locators, the
  sleep and elevation images, processRightSelect) and map view (completeDraw, updateRadar, screenScroll,
  checkScreenScroll); processHover is the ported `advmap::ProcessHover` with `adv::SeedTo` for its search. The
  input's advManager fields are copied from and to the turn's context (`session.adv`), the view and the bottom view
  around each handler call (`Game::PullInput` / `PushInput`). The route's arrows are `advmap::ShowRoute` over the path
  the context's buildPath left in g_searchArray. The visits' windows are `ScreenVisitWindows` (recruit, markets,
  tavern, meeting, garrison, Hill Fort, university, puzzle, altar) plus the town screen (`TownManager` over the
  executive) and the hero screen (`RunHeroView`).
- **What the input does in the game** (checked by script runs, 2026-10-30): a map click seeds the route (the arrows
  with "Show Path" on), the second click walks it, a visit's window follows; the keypad / arrow keys step the hero
  (Ctrl scrolls); Enter views the current town or hero; Space visits the hero's cell; D digs; P the puzzle; T the
  next town; the radar click and drag move the view; the pointer at the screen's edge scrolls (checkScreenScroll);
  Esc / N / L ask and leave to the main menu (g_gameCommand 108 / 101 / 102: all three go to the main menu here);
  S saves (`play::SaveFromState` into `<user>\games\h3_game.GM1`, loaded back from the load screen); the end turn
  button asks "heroes can still move" with the option on; next hero, sleep, the knobs, the elevation toggle, the
  cast-spell button (the ported TSpellbookWindow in the adventure context, then `HumanTurn::CastSpell`).
- **The walk on the screen**: `HumanTurn::stepShown` redraws after every step of a human's walk with the "Walk Speed"
  pause (40..200 ms a step); the input poll (`HumanTurn::interrupt`: a key or a mouse button) stops the walk. A
  computer's step (`AdvStepWorld::computerStepped` → `AiTurnHooks::onHeroStep`) is drawn the same way when the local
  human sees the hero's cell and "Blackout Computer" is off. Both are ours: the original animates each step's frames
  inside moveHero (the cursor sequences, getMoveShowIt) — not ported.

## The input's port and its test

`h3/adv/adv_manager.*` ports advManager::main 0x4087b0 with processKeyPress 0x408c40, processSelect 0x4097e0,
processDeSelect 0x409a70, processMapSelect 0x40a5d0, processRadarSelect 0x40a0c0 and playerData::nextTown 0x4bab40
(GOG). The exe expands several helpers inside them; the port expands them the same way, so they issue the same calls:
hideRoute (the move button's broadcast, the destination dropped, completeDraw and updateScreen), reseed,
forceNewHover, checkDimHero, checkDimNextHeroBut, overrideBottomView, getMapCenter and advManager::updateScreen's
tick. Where homm3-decomp's source and the exe differ the exe was followed: the keypad's step reads g_currentPlayer's
hero (not the local player's), its checkDimHero runs after the move with the next-hero button's refresh, the town
buttons have no check against the town count, the hero buttons read past the heroes array into the tavern heroes,
processRadarSelect's drag clamps y with the map's width and the radar's y bound with its width (both the original's
typos), the radar's quotient is the FPU's double of a float, the kingdom overview's town -1 calls town::view on NULL.
What the exe does through a NULL (SLEEP without a next hero, a hero cell with hero -1) is refused (`refused`).

`Diff_AdvManagerInput` (`tests/difftest/diff_adv_manager.cpp`): after newMap on both sides, the image's own main runs
over a random message (keys, mouse moves, the widgets' select / deselect / right select of every button id and the
help band, other ids) and random state (the local and current players and their flags, current heroes and towns,
the advManager fields, the options, g_gameOver, the turn timer, the solo flags, the chat focus, the knobs, the hover
cell at objects with its visibility, the search cell's visited bit, the radar drag's events). Every function the
handlers call is trapped on the image's side (69 entries) and recorded with its arguments; the game's queries
(isMobile, nextHero, validMove, the dialogs' answers, moveHero's and doAdvCommand's cells, ...) answer from a script
both sides share. Compared: the call records in order, the result, the rewritten message, the advManager's fields,
g_gameCommand, the visibility bit, the players' flags and the heroes' targets and sleep. H3_FULL: 398 maps (14
skipped by newMap), 238800 cases alike, nextTown 15920 alike; every call kind met (garrisonQuickView 26 times the
rarest).

Fixed 2026-10-30: the lobby ran only part of playerData::init, so the players' hero slots past their count stayed 0
(the model's default) and the adventure window's empty hero buttons showed hero 0 (Orrin). `map::InitPlayerData`
ports playerData::init 0x4b9e20 for the model's fields (every hero and town slot -1, ...) and the lobby calls it;
`Diff_PlayerDataInit` compares it with the image's. The campaign briefing's own init (campaignbrief.cpp) must call it
too when campaigns are wired into the game.

Fixed 2026-10-30: the treasure chest's choice showed a third icon. The recorded normalDialog calls
(`game::EndGameDialog::args`) are in normalDialog's own order - type, x, y, two icons, special, timeout, the third
icon - and the game read special/timeout as the third icon (the chest's special 1, the "or" between gold and
experience, became a resource icon). `screens::NormalDialogFromCall` converts a record in that order;
`Diff_UiNormalDialog` now builds every box from such a record (every fifth one the chest's call) and compares it with
the image's normalDialog called with the record's values. The other visits' dialogs pass special -1 and no third icon,
so only the chest showed it.

## Hooks added to the engine

- `adv::VisitWorld::humanQuickCombat` / `play::AiTurnHooks::humanQuickCombat` (unset by default: the old refusal): a
  battle with a human side is fought as the computers' quick combat (aiQuickCombat for both sides) and reported with a
  message. **Not the original's behaviour** — a stand-in until the combat screen is ported; the diff tests never set
  it.
- `play::HumanTurn::Services` is public (the town screen's services world over the turn's worlds).
- `ui::advmap::AdvWindow::SetRolloverLine` (public): the rollover line set, drawn and updated (processHover's
  drawRolloverText).
- `play::HumanTurn::ContextWorld` / `StepWorld` / `Visit` (public: the input host reaches the context, validMove and
  doEvent), `HumanTurn::stepShown` (after each step of a human's walk), `adv::AdvStepWorld::computerStepped` with
  `play::AiTurnHooks::onHeroStep` (after each computer step). All unset in the diff tests.

## Not done / differences (the list to work through)

- The input's windows still stubs: the kingdom overview (game::overview: nothing opens, the screen is redrawn), the
  scenario info (showScenInfo), the replay of the other players' moves (playRecordedEvents), Dimension Door's and the
  town gate's windows (the door is left at once, the first town taken); the View Earth / View Air spells cast from the
  book do not open the view world window yet (their mana is spent). Network play is not modelled.
- The keypad's step is `HumanTurn::MoveHero` to the neighbouring cell (the original's moveHero(dir) without a path:
  the same step when validMove allows it).
- The walk and the computer's moves are shown step by step, not with the original's frames (see above).
- **Combat**: no combat screen; human battles are quick combat (see the hook). The prompts before guards are the visit
  windows' (MonsterJoin) where ported.
- **Saves**: the load mode lists `<user>\games` (copy saves there; the game folder's `games` is not read).
  `LobbyHost::LoadGame` is `play::LoadIntoState` (game::load + the templates and sprites); a save written with HD Mod
  and SoD_SP (the test saves) is refused by the plain load and then read in its dialect and written back plain
  first (`ReadSavedGame(HdSodSp)` → `SaveGame` → `LoadSaveData`, as the diff tests do) — not the original's behaviour,
  a compatibility step. A loaded game goes on with its current player (no setupFirstPlayer / first doNewTurn). Checked:
  an Astralium 2.0 save (month 2) loads and shows; on it the computers' turns refuse (startTurn, findAllDestinations —
  the AI's known refusals on that map), the loop then passes the turn on. Saving from the game: the S key and the
  system options' save (`<user>\games\h3_game.GM1`; saveGame 0x418160's file dialog and naming are not ported).
  The system options' load, quit, restart and main menu set g_gameCommand and oldmain runs it (the load screen, the
  end of the program, the same scenario's newMap again; a campaign scenario's restart goes back to the main menu).
- The tutorial, multiplayer/hot seat.
- The menus' other paths (2026-10-31, `app/campaign.cpp`, `app/oldmain.cpp`, `app/new_game.cpp`):
  - **The random map** from the lobby: `LobbyHost::GenerateRandomMap` is h3/rmg's GenerateRandomMap (seed time(), the
    game's RNG) writing `<user>\random_maps\random_map_N.h3m`; the lobby then begins it like any map (checked: a
    generated map starts and shows).
  - **The high scores**: the tables reset from CampHigh.txt, then `<user>\DATA\HiScore.dat` (else the game folder's,
    read only); writeHighScores writes the per-user folder's. The main menu's High Scores opens THighScoreWindow (each
    creature's sprite: objects.txt's last record of the monster).
  - **Campaigns**: New Game, Campaign: the set chooser, the campaign window, the briefing; Begin resets the game from
    the scenario's header and runs newMap over the scenario's gzip member with the campaign's callbacks
    (WireNewMapCampaign). The custom campaigns list `<game>\Maps\*.h3c`. Checked: Long Live the Queen's first scenario
    starts with its event. After the game (oldmain's end): a defeat is lostGame (a stub); a campaign's win runs
    completeCurrentMap on the game the scenario left, then the next scenario's briefing (Begin starts it at once) or,
    at the campaign's end, showCongrats' score with addScoreToHighScore and its name dialog, then the high scores; a
    scenario's win the same with its map score. play::GameState keeps how the game ended (set by ~AiTurn from the
    turn's EndGameState). Not checked end to end by a script (no scripted win yet); the pieces are diff-tested.
  - **The credits**: creditsWait with the menu's background video replaced by a 15-frames-per-second tick.
  - Stubs recorded: the congratulations screen (congratsWait), the campaigns' videos (prologues, epilogues, the ends),
    lostGame's screen, the won scenario's save (saveGame(1)).
- **Sound, music, video**: every call is recorded as a stub (`App::Stub`, printed at exit): startMP3, launchSample,
  loadPlaySample, videoOpen/videoPlay. The intro videos are skipped; the main menu's animated background is the static
  GamSelBk.pcx.
- The level-up window (TLevelUpWindow) is a normalDialog choice of the two skills. extendedDialog (the events' and
  the AI's gifts' rewards) is ported (`App::RunExtendedDialog`, 2026-11-01).
- The creature window (game::viewArmy), the split window, the morale/luck boxes, the thieves' guild from a town,
  the university / town gate / skeleton transformer windows, buyBuild's purchase window
  from the hall are `ScreenHost` stubs in the app (the screens call them; most are ported elsewhere and need wiring).
- The first doNewTurn's messages are shown before the map is drawn the first time (completeDraw is still disabled
  then).
- `checkForArtifactWin` of the visits' artifact context is 0 (not wired to the victory context); the town screen's and
  the visit windows' artifact contexts are rebuilt per screen.
- No full-screen mode, no HD resolutions (the renderer is ours: GDI, 800x600, integer scale).


## The combat screen in the game (2026-10-30, `app/combat.cpp`)

A battle with a human side is played on the combat screen: `VisitWorld::humanCombat` (set by the one hook in
`adventure.cpp`) leads to `app::RunHumanBattle`, which builds setupCombat's inputs from the game (the heroes, the army
groups, the defending town, the site, the players), runs SetupCombat and OpenBattle with the combat view (the window
and the pictures open in the view's battleOpened), then the combat manager over the executive until checkWin, and
writes the armies and the players' gold back. The adventure side is `Visit::HumanCombat` (doCombat's visible branch:
checkLevel, notifyMonsterDefeated, the hero-defeat victory, the necromancy message, heroLoses, mobilize, checkEndGame;
notifyHeroDefeated is not ported). Checked by a script run on map_ru.h3m: the hero attacks the pikemen next to it, the
battle opens, a griffin flies, the mage shoots, auto combat plays the rest, the hero loses and the map comes back.
Stubs: the sounds and music, viewArmy; aiArrangeArmyForCombat for a computer side is not called. The quick-combat
stand-in (humanQuickCombat) stays unset.
Since 2026-11-01: the results window (with its video and music as stubs) after the battle, then Eagle Eye's and the
loot's pages as messages; the options window (writePrefs not done: the registry is the installed game's); the spell
book (TSpellbookWindow in the combat context); getControl's button states (surrender, retreat, auto, the spell book,
wait). Checked by script runs on map_ru.h3m: the options window and the spell book open, the surrender button is dimmed
against monsters, auto combat plays the battle to the results window ("losecombat", the casualties of both sides) and
the map comes back. The hero there knows no combat spell: the casts are covered by Diff_CombatSequence_Spell.

## The end-to-end test's changes (2026-11-01, re/notes/e2e_menu.md)

`src/app` is the `h3app` library (`main.cpp` makes `h3_game`); `Options::headless` and `Options::mapsDir`;
`Platform::headless` with `feeder`, `clock`, `qualifiers`, `presented`, `Feed`, `SetMouse`, `Frame`;
`StartupHost::clock`, `fixedDesktop`, `PresetValue`; `App::onNormalDialog`, `onExtendedDialog`, `mapAnimCounter`,
`redrawMapView`, `timeSeconds`; `Ui::IdlePoll` (the loops that wait for input mark their poll). Fixed by what the test
found: the lobby's setup options, bonuses and chosen heroes, setupOrigData's fields into the game (new_game.cpp); the
start of a game as oldmain's (advManager::open's resetAllPlayerVisibility, mobilizeCurrHero and setHeroContext, then
checkForTimeEvent / checkForTownEvent: no doNewTurn); extendedDialog; the normal dialog's choice ids (0x7809/0x780a);
the bottom view (bvResMsg, the visits' overrideBottomView before a question, doNewTurn's new-turn view); handleMapEvent
(adv::MapEvent instead of a stub); showRoute's button and updateScreen; the context functions' buttons; heroView's
adventure part around the hero screen; the walk's redraw (the map, the radar, the hero's bar).

## The adventure screen's windows and the turn timer (2026-11-01)

Ported and diff-tested (h3/ui/screens/, h3/adv/turn_duration, h3/ui/advmap/adv_hover), wired in `adventure.cpp`:
- **The turn timer** (`h3/adv/turn_duration.*`, CTurnDuration): the lobby's duration (setDuration), game::nextPlayer's
  clear and start (`TurnHooks::turnDurationClear/Start`), oldmain's start, advManager::main's expiry (the notice, the
  turn passed on), normalDialog's timeout rules (no timeout without the timer; 15 s when the turn is about to expire)
  and its expiry, CAdvPopup's expiry, the warnings in the chat line every 60 ms (pollSound's arm: `App::onPoll`).
  `Diff_TurnDuration` runs every method against g_turnDuration.
- **advManager::open** runs game::resetAllPlayerVisibility before setInitialMapOrigin.
- **The right-click quick views**: quickInfo's text (`QuickInfoText`, the popup at its cell; `Diff_AdvMapHover` runs
  the image's quickInfo on every case), TQuickHeroWindow, TQuickTownWindow (town and garrison), TQuickCreatureWindow
  and advManager's heroQuickView / townQuickView / garrisonQuickView / monsterQuickView (`quick_views.*`;
  `Diff_MapQuickViews` pixel for pixel, `Diff_MapQuickViewLevels` the callers' choices). The town and hero screens'
  quick windows (App::QuickHero / QuickTown) too.
- **The quest log** (`quest_log.*`; the log lines `QuestLogText` compared with the image's on the test maps).
- **The adventure options** (`adventure_options.*`) and **the system options** (`system_options.*`, g_config and
  writePrefs) with doAdventureOptions / doSystemOptions; g_gameCommand's arms in oldmain (above).
- **The view world** (`view_world.*`) over the view's drawing; `ViewWorldReveal` fixed (View Earth 3, View Air 5).
- Checked in h3_game by script runs: day 2 starts without the "days left" message; the quick views of a hero, a town
  and a map cell; both options windows; the restart; the view world.


## The adventure screen's windows, part 2: the kingdom overview and the spells' windows (2026-11-02)

Ported and diff-tested (h3/ui/screens/overview.*, map_pick.*), wired in `adventure.cpp`:
- **The kingdom overview** (`overview.*`): game::overview, setupDynamicStuff (the four hero or town rows),
  setupNewOverviewType, processIconSelect, the slider's callback, updateBackpack, getLastBackpackIndex and
  TOverviewWindow (constructor with the flaggable passes, the strip's icons and paging, doRollover, windowHandler with
  the artifact pages, the backpack arrows and the paging keys). Its globals live in `OverviewState` (the page, the
  tops and the hero roster outlive the window: `Game::overview`). `Diff_MapKingdomOverview` runs the image's
  game::overview (trimLoopingSounds and demobilizeCurrHero recorded, the hero screen / creature window / morale and
  luck / quick recruit recorded, the recruit dialogs and the spellbook real on both sides) and ours on the same game and
  input: screens, blits, dialogs, calls, every changed game byte, the overview's globals, the rand state.
  - Kept from the original: the dwelling pass assigns the class (`m_genClass = 17`: every owned dwelling becomes an
    object 17, and a type-20 dwelling shows as a level 1 generator of its subtype); row 3's backpack arrows are stored
    at [9], [10] but the clearing loops walk [row * 2 + i] (they stay in the window, are drawn again, never deleted);
    the paging keys move the top past the list's ends without the slider (a top below 0 reads the globals before
    the roster: refused, the original shows garbage or crashes on getHero(-1) / getTown(-1)); decrementBackpackStart
    takes the modulo of the last index, not the count.
  - homm3-decomp is wrong here (the image draws otherwise): the hall icon frames (town hall 1, city hall 2, capitol
    3), the town name is left-justified, the hero name's widget id is 186 (no rollover), the left backpack arrow is
    hsbtns3.def and the right one hsbtns5.def.
  - Refused (counted in the test): a DEF frame the sprite lacks (odd skill levels: the original's
    CSpriteFrame::Draw reads past the frame table and crashes; the test runs ours first and skips the image then), a
    hero class past the table, rows of the roster's surroundings.
- **The cell picking windows** (`map_pick.*`): TDimensionDoorWindow and TSkuttleBoatWindow (the hovered cell, the
  spell's pointer, the pick, Escape / right click, the map's animation through completeDraw(0) + updateScreen(0, 0));
  `Diff_MapDimensionDoorWindow`. inMapArea's bug (x tested against the widget's y + width) is kept.
- **The town gate** (`map_pick.*`): TTownGateWindow for Town Portal (the spell's title and scroll) and Inferno's Castle
  Gate (setWinText 24, the hall's picture); `Diff_MapTownGateWindow`.
- **View Earth / View Air**: the cast's viewWorld(spell, level) runs the view world window over the reveal
  (`Diff_AdvViewWorld` now draws with the spells' reveals: its generator still used 0..2).
- Wiring: `play::HumanTurn::SpellWindows` takes the windows as callbacks (viewWorld, pickCell, pickTown: called where
  the original runs them, after the checks); `ScreenHost::TownGate` returns the town viewed afterwards (the town screen
  changes to it); `App::onTownGate` runs the Castle Gate's window and `HumanTurn::TownCastleGate`.
- Checked in h3_game by script runs (A Hard Journey): the overview (heroes, towns, a town's portrait opens the town
  screen); View Air (expert: heroes, towns and artifacts through the shroud); Dimension Door (the pointer, the jump, the
  mana); Town Portal (the window, a town chosen, the jump). Not checked in h3_game: the Castle Gate (no Inferno town
  with the gate in the run; the window and the move are diff-tested), Scuttle Boat.
- `H3_GAME_TEST_SPELLS=1` (a script-run aid, not the game's): the human players' heroes get a spell book, the ten
  adventure spells, expert magic schools and 999 spell points.
- Not ported yet: the scenario info (game::showScenInfo 0x513740, CScenarioInfoDlg 0x567290 with
  CScenarioPlayerInfoWidget::draw 0x5693a0, updateAllyEnemyFlags 0x5698c0, processRightSelect 0x5699c0: ~700 lines,
  the lobby's pieces are LobbyWindow's members), saveGame's file dialog, the replay.
