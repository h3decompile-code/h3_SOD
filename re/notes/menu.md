# The main menu and the lobby (`src/h3/ui/menu/*`, tests `tests/difftest/diff_main_menu.cpp`)

Addresses are GOG. homm3-decomp's `mainmenu.cpp`, `gametypewindow.cpp`, `singleselectionwindow.cpp`,
`singleselectionpopups.cpp`, `newgame.cpp` and `hiscore.cpp` are the source; every function was checked by a diff test
that runs the image's window and ours over the same state with the same input (`scrstand::Screens`).

## The main menu and the game type window (`main_menu.*`)

- `TMainMenu` 0x4fb2a0 / ~ 0x4fb660 / doModal 0x4fb6e0 / `mainMenuHandler` 0x4fb710; `TGameTypeWindow` 0x4d54c0 /
  ~ 0x4d5890 / doModal 0x4d5910 / `gameTypeWindowHandler` 0x4d5940.
- **homm3-decomp's `g_mainMenuButtonRects` (0x63ff28) initializer is another build's**: the exe has
  {540,5,207,121}, {520,114,226,120}, {520,224,239,106}, {520,334,173,110}, {586,464,114,102}. Data initializers of the
  decompilation are not proven by its code matching - check tables against the exe.
- The handlers read the hover with `findWidget(mouseX, mouseY)` (the comment in homm3-decomp about swapped arguments
  does not hold for GOG: the unswapped call matches).
- The disk-space check (`getAvailableDiskSpace` < 5 MB: quit), the CD notices (`g_noCdRom`, drive 5/6 the wrong
  edition), the quit question (normalDialog type 2, accepted 0x7805), the right-click help (Help.txt blocks 0 and 1).
- Not modelled: the DirectPlay lobby start (`g_lobbyLaunched`: refused).

## The scenario selection window (`lobby.*`, TSingleSelectionWindow 0x1970 bytes)

New game, load game and the random map's panel are ported; the network lobby (chat, host, header transfer) and the
save mode (advManager's SaveGame) are refused. The window is `CAdvPopup` with `doDialogDraw(heroWindowHandler,
update)`; its constructor scans the folder (`maps`, `games`, `random_maps`) and reads every header.

Findings:
- `getHeader` (0x583170) runs `setupOrigData` and `initNewGame(1,0,0,0)` **for every map file**: the RNG advances by
  setupOrigData's hero initialisation and pickAlignment's draws per file; the game's map header is the last file's.
- `applyHeaderToGame` / `NewSMapHeader::assignData` copies only `CMapHeaderData` (0x2d0 bytes): the game header's
  allowed heroes (+0x2f0) stay those of the last header read (the last file `getHeaders` scanned).
- `playerData::init` in the constructor resets each player's name to genrltxt 469 (`clearNetInfo`).
- `getHeroInPos` reads `availableHeroes[heroIndex]` with heroIndex -1: the count field before the array.
- `rebuildRandomMapPlayerSetup` builds a `NewSMapHeader` on the stack: the constructor leaves the hero level limit,
  the conditions' data and the slots' main towns as the stack had them (the port: 0); those bytes survive into the
  game header even after the generated map's header is read over it. The tests mask them
  (`UndefinedHeaderByte`) once the random setup was applied.
- The load list reads each save's header into `getHeaders`' stack row (`GameSelectionHeadersStruct temp`, reused for
  every file): the bytes the save does not hold are the stack's (masked in the load test as well).
- `SavedGameHeader::load`: the slots' AI strategy is a `char` read into the int field (sign-extended). The port's
  `save::ReadMapHeader` wrote only the low byte in the load mode; fixed (2026-10-30).
- `getRandomMapName` picks the oldest of random_map_1..15 by `_finddata_t::time_write`.
- `generateRandomMap` draws the "random" counts with plain `rand()`: humans `seated + rand() % (9 - seated)`, teams
  `rand() % n + 1`, monsters `rand() % 3 - 1`; with no computers the computer teams become... the human count
  (`if (computerTeamCount > computerPlayerCount) computerTeamCount = humanPlayerCount`).
- `onDeleteFile` deletes through `chdir("games")` + `DeleteFileA` (the tests hook the image's import: nothing is
  deleted).
- `drawBasicMapInfo` dates the row with `m_headersA[currentMap]` (the source list) while the name comes from the
  filtered list (the size filter makes them differ: ported as it is).

What the window hands on (diff-tested as calls on both sides): `game::newMap(path, name, heroFaces, version)` with the
setup options, the players' names / human / local flags, g_localGamePos, g_netLocalGamePos, g_curWatchPlayer,
g_mapVisibilityBit, g_curPlayerBit, g_currentPlayer, g_completeDrawEnabled, g_numHumanPlayers, g_turnDuration,
g_mapName, g_startingHeroOverrides, g_newMapStartingBonus; `game::loadGame(file, 0, 0)` with the seats after it;
`TRandomMapRequest::generate(path)` with the request's 0x50 bytes (the port: `rmg::GeneratorRequest`).

The tests' folder: a copy of the test top-level maps, a sample of saves and fifteen random_map_N.h3m in the
temporary directory (removed at exit); the image reads it as its current directory, ours through `LobbyHost`.

## The high scores (`high_scores.*`)

THighScoreWindow 0x4e9880 / ~ 0x4e9dc0 / update 0x4e9e50 / highScoreWindowHandler 0x4ea1d0 (viewHiScore 0x4e9110 makes
it and runs doModal). The tables are highScoreManager's (`g_highScoreManager` 0x6993cc: `m_highScores[2][11]` at +0x38,
0x64 each: name 41, land 41, score +0x54, days +0x58, difficulty +0x5c, cheated +0x60; `m_highScoreType` +0x8d0);
`g_highScoreRanks` 0x67f1f4 highlights the row added last. Each row's creature is `getMonType(score, table)`'s, its
sprite `NewfullMap::findObjectType(MONSTER, creature)->m_imageName` (the reverse search over objects.txt's records: the
port takes the table's last record of the creature; the test answers the image's lookup from the same table). The
creatures animate on any message 200 ms after the last frame. Reset asks (normalDialog type 2), `resetHighScores`
(CampHigh.txt, every other field 0) and `writeHighScores` (DATA\HiScore.dat: the test runs the image in the lobby's
temporary folder). A name of 41 characters has no terminator: drawn on into the land (the port joins them).

## The campaign selection (`campaign_window.*`)

TCampaignWindow 0x45ea40 / ~ 0x45f210 / doModal 0x45f2c0 / campaignWindowHandler 0x45f2f0; SCampaign::selectCampaign
0x489590. Tables `g_campaignFileNames` 0x66cadc and `g_campaignPreviews` 0x66c498 (checked against the exe); the names
are Help.txt block 12 (`g_campaignWindowHelp`, entry campaign + 1). What unlocks what: RoE 1 and 5 after 0, 2, 4; 3
after 1 and 5; 6 after 3. AB: the sealed row 11 needs every other AB campaign. SoD: 17 after 13..16, 18 after 17, 19
after 18. The destructor closes only the first six previews' videos (the original's loop bound).
The installed Russian LODs have no `camp1ab7.pcx`: the AB screen shows the resource manager's error box in the original
(the port refuses those cases).

## The custom campaigns (`custom_campaign.*`)

TCustomCampaignWindow 0x4827b0 / ~ 0x482f10 / loadCampaignList 0x482fd0 / updateList 0x483330 / onWidgetDeselect
0x4835c0 / acceptSelection 0x483670 and the button / slider handlers. The .h3c files of Maps with at least one map,
sorted by name (`std::string <`, VC6's sort); `selectCampaign(20, file)`. updateList's loop runs while
`i < size + firstVisible` (the original reads past the list once scrolled: refused).

## The lobby's right-click popups (`lobby_popups.*`, 2026-10-31)

processRightSelect 0x5822d0 (LobbyWindow::ProcessRightSelect): the file rows take the click; the advanced options'
hero (362..369), town (370..377) and bonus (378..385) hotspots and the allies' line (387) open CHeroDlg / CTownDlg /
CBonusDlg / CTeamAlignmentDlg (CSingleSelPopup: a TDialogBox of type 0x12 that a right button up ends); the rest is
CHeroWindowEx's help. A random hero or town shows CBonusDlg with the 8-bit picture (CBitmapWidget); the bonus popup's
sprite is ScnrStar.def's frame (artifact 9, gold 8, resource the town type with Conflux as Inferno, random 10; a frame
-1 becomes 0); CSpriteWidget takes `frame % frames`. getResourceBonusCaption / Description: Rampart, Tower,
Inferno/Conflux, Dungeon have their lines (693..696 / 689..692), the others 90 / 94. getBaseCreature is
kTownCreatures. The test right-clicks with a mouse move between the button's down and up: the popup's loop flushes the
queue as it starts (the move is lost on both sides), a real player holds the button.
Found while testing: the list's up keys with no row selected (an empty filtered list, currentMap -1) make
setCurrentMap read m_selectionHeaders[-2]: the image crashes; the port refuses, the test avoids it.

## addScoreToHighScore (`high_scores.*`, 2026-10-31)

addScoreToHighScore 0x4e91d0: the rank (a cheater - game::m_isCheater == 1, or the campaign's cheater flag for the
campaigns' table - always takes the 11th row), the rows from the rank moved down, CHSInputDlg (284, 194, 232 x 212,
HighName.pcx, genrltxt 97, the 40-character CHighScoreEdit with the local player's name, mubchck.def okay with Enter;
an empty name is not taken), the row written (the land strcpy'd: a longer map name is refused), g_highScoreRanks,
writeHighScores, g_showHighScore := 1. The edit's keys are scan codes through inputManager::asciiConvert (the test
types real scan codes; ASCII codes as scan codes convert differently on the two sides).

## The campaign set chooser (`campaign_window.*`, TCampaignSetWindow)

campaign.cpp: constructor 0x456ec0, the plates' callbacks, doModal 0x4574a0, handleMessage 0x4574d0. The Armageddon's
Blade plate only with g_videoGameState 3 (0x69923c holds a pointer to the int: `int& g_videoGameState`). **The exe's
exit plate rectangle is {582, 464, 126, 108}** (0x63bbf0; homm3-decomp's initializer has 576).

## The campaign briefing (`campaign_brief.*`, TCampaignBrief)

The briefing of a new campaign or of the next scenario (viewFromGame false; the in-game view is refused). Each
scenario's preview is its map header read at the scenario's gzip member (loadScenario) and initNewGame(difficulty,
scenario, header) after setupOrigData; getAvailableScenarios marks the regions; a conquered region (completed) is not
available. The regions are bitmapBorders whose size becomes the picture's, drawn into a z-buffer (non-zero pixels) for
the right-click help (the region's description; ids past the regions: g_campaignBriefHelp, Help.txt block 11).
Six flashes of 125 ms before the first select. The start option's icons: spell and scroll SpellBon.def frame = the
spell, artifact ArtifBon.def frame = the artifact, creature twcrport.def creature + 2, primary skills PSkilBon.def
the largest, secondary SSkilBon.def skill * 3 + level - 1, resource BoRes.def (wood and ore 7, rare 8), building the
exe's g_campaignBuildingIconNames[town][building] PCX; crossover: the first hero's large portrait of the choice's
pool (none: hpl000kn.pcx; **a pool index of -1 makes the image read the pools before the vector and crash** - the test
gives won scenarios their pool); hero option: the hero's large portrait (random: CBONN1A3.pcx). Begin: the current map,
the prologue (not for campaign 2's scenario 2), resetGame, applyBriefingChoice (the setup's town types), the starting
bonuses memset to 3 (0x03030303 each), the option player's name strcpy'd from the network name (the bytes after the
terminator stay), g_localGamePos, startScenario. A scenario without a start option makes getPlayer a call through a
null pointer (refused).

## The credits (`main_menu.*`, creditsWait 0x4edda0)

The staff text (Credits.txt) drawn once into a 328-wide surface filled with colour 1 (the key), scrolled up two pixels
per video frame over a copy of the screen at (460, 10); the legal text in the chat colour over the last 435 lines.

## The seats' names (`lobby.*`, CEnterNameEdit)

A click on the local player's name (345 + seat) shows its edit (353 + seat) over the seat's panel piece with the
focus; Enter or losing the focus hides it and runs onNameChange: the seat's name and the network name strcpy'd,
writePrefs (LobbyHost::WritePrefs; the test records the image's), the name widget, the row redrawn. Enter's path runs
onNameChange twice (setFocus(-1) inside it kills the edit's focus again), as the original.

## Not ported yet (refused or not reached)

- The briefing's in-game view (TCampaignBrief(0, 1) from game::showScenInfo in a campaign): refused.
- (Ported since this list was written: the network lobby (lobby_net.*), the save mode, CScenarioInfoDlg
  (h3/ui/screens/scenario_info), congratsWait / showCongrats / lostGame (app/campaign.cpp).)

## UI coverage round 2 (2026-11-13)

- setupScenarioOptions: a network client reads no folder - the random maps are asked for (CHeadersRequestMsg) and
  the scenario only reset (setupOrigData); the host and the save window read theirs.
- A saved game's row: SavedGameHeader::load(0) copies the opened file name into the saved header's own setup, and the
  row's setup is a copy of it (both go out in CGameHeaderInfoMsg).
- The load mode's advanced options (a loaded multiplayer game): drawHeroAdvancedOption draws the saved setup's town,
  starting hero (getHeroName's load arm: the slot's custom name, the setups' name, the hero record's) and bonus
  without arrows; the hero popup is CHeroDlg of the saved starting hero. SGameSetupOptions' alignments are ints.
- m_gameVersion (+0x1874) is the running exe's product version (getGameVersion, inlined into the constructor).

## UI test rows round 2 (2026-11-14)

- congratsWait (h3::ui::menu::CongratsWait) and lostGame's wait (LostGameWait) are ported with their video loops:
  congratsWait redraws its five columns on each new video frame (videoNeedsUpdate, then videoDrawRects); lostGame's
  presses end the defeat video only when g_firstTimeThrough is 0, and the music is waited for only when the video
  was not ended by the player (App::LostGame's host part, not cloned).
- textEntryWidget's m_type (+0x68) is never written by any code of the exe: the scrolled arms (type 3: draw's cut to
  the field, setupDisplayString's display start) follow operator new's leftover word. The port starts it at 0.
- eventWindowHandler's timeout answer is 9999 (0x270f), and exitNormalDialog's random choice is CHOICE_1 / CHOICE_2
  (0x7809 / 0x780a).
- getCampaignName of a file that does not load (gone, or a version below 4) is the header's empty name: load's
  result is not checked there.
