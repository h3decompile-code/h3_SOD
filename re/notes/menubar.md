# The Windows menu bar and its commands (2026-11-25, round `menubar`)

The last seven homm3-decomp functions without a port (docs/handoff.md, "Resume here" item 2), now ported and
diff-tested; their `re/audit/not_planned.csv` rows say `ported`.

| GOG | ENG | original | ours |
|---|---|---|---|
| 0x4f4350 | 0x4f49e0 | handleAppSpecificMenuCommands | `adv::HandleAppSpecificMenuCommands` (src/h3/adv/menu_cheat.h), `play::HumanTurn::MenuCommand` (human_cheat.cpp) |
| 0x4f4b50 | 0x4f51e0 | cleanUpMenus | `ui::CleanUpMenus` (src/h3/ui/menubar.h), `App::CloseMenuBar` |
| 0x4f8060 | 0x4f86f0 | appCommand | `ui::AppCommand`, `App::MenuCommand` (src/app/app_menu.cpp) |
| 0x4f8140 | 0x4f87d0 | appAbout | `ui::AppAbout`, `AboutProc` (app_menu.cpp) |
| 0x4f8180 | 0x4f8810 | kbChangeMenu | `ui::KbChangeMenu`, `App::KbChangeMenu` (UiHost) |
| 0x4f8220 | 0x4f88b0 | setMenus | `ui::SetMenus` (with setNoDialogMenus 0x4f81e0: `ui::SetNoDialogMenus`, `App::SetNoDialogMenus`) |
| 0x466a70 | 0x466650 | combatManager::placeAllObstacles | `combat::PlaceAllObstacles` (src/h3/combat/battle_start.h) |

## What the asm says (dumpbin of the GOG exe, checked against the homm3-decomp source)

- handleAppSpecificMenuCommands (fastcall, idItem in ECX): jump table 0x4f4abc for 0x9c7b..0x9cd0 (victory, defeat,
  view all, exit, reveal, movement, resources; every other id there falls to the ranges), 0x4f4b14 for 0xb799..0xb79e,
  0x4f4b38 for the spell arms (0 all, 1..4 a school bit, 5..9 a level; 10.. only the 999 mana). Results: 0 for the
  table arms, the army range and the combat arms; 1 for the skill / artifact / spell ranges and for any other id.
  The number of levels the reveal walks is the header's underground byte + 1 (not a 0/1 test). The resources and army
  arms read through g_currentPlayer without a null check (ours refuses). Defeat does not mark the game; victory does.
  The skill and spell arms take the combat manager's hero of the acting side when its status is 1 (the side unchecked:
  ours refuses outside 0..1); the artifact arm never does. The spell arm marks the game only with a hero.
- setMenus reads the table's byte +5 when g_inSetupDialog, +4 otherwise (homm3-decomp names them the other way round;
  every row has both equal). The last matching row wins; no match: row 0 (command 0, greyed). Separators (id 0) match
  row 0, so a modal dialog's EnableMenuItem(menu, 0, MF_GRAYED) is in the trace.
- setNoDialogMenus tail-jumps to setMenus; the UI stand traps it (`ret`): Diff_MenuBar puts its code back from the exe.
- appCommand is fastcall (window, message) + (wParam, lParam), ret 8; appAbout is stdcall (a DLGPROC).
- placeAllObstacles: the masks as setupAndLoadObstacles makes them, TPickANumber(0, 90), each fitting shape to
  placeObstacle 0x466010 (our PlaceRandomObstacle), its result unused.
- The menu resources (RT_MENU of the exe): 0x6e File/Quit, Display/Full Screen (F4), Help/On Line Manual, About; 0x6f
  the cheat menu (free artifacts 0xafc8.., creatures 0xa028.., skills 0xa410.., spells 0xb3b0..); 0x70 / 0x71 the
  combat screen's (the debug toggles 0xb798.. with /nwcgrail).

## h3_game

- The menus are the exe's own resources: App::Run loads the exe as a data file (LoadLibraryExA,
  LOAD_LIBRARY_AS_DATAFILE) before earlySetup; initVars' LoadMenuA goes through StartupHost::loadMenu. Headless (the
  E2E stand) there is no menu bar: UiHost::MenuBar() is null and the calls do nothing.
- Windows calls: Platform::Menus() (MenuApi). Setting or removing the menu keeps the client area's size (the window grows
  or shrinks by the bar). Full screen (the D3D11 output's borderless mode): setFullScreenStatus's kbChangeMenu(0)
  through Platform::fullscreenChanged (before the switch, after the switch back).
- The bar is hidden by default (release-1's feedback): Platform::showMenuBar (h3_game --menu) only gates the window's
  SetMenu; the menus are still loaded, switched and checked, so every call the exe makes still happens. What the
  player loses without the bar: Full Screen and On Line Manual have keys (F4, F1, KeyCommand) and Quit has the game's
  own buttons, the window's close box and Alt+F4; **About** (the exe's dialog 0x67) and the cheat / combat debug menus
  (0x6f / 0x71 with /nwcgrail) are menu-only: --menu brings them back.
- WM_COMMAND is queued and run by Pump after the dispatch (as the close question), so a command's own windows pump
  normally. The keyboard handler's F1 / F4 (App::KeyCommand) post Help / Full Screen the same way.
- kbChangeMenu callers: oldmain after initSystem, advManager::open (the menus loaded again: a multiplayer game's plain
  ones, else the cheat ones with /nwcgrail), the executive's return to the adventure manager, combatManager::open of a
  visible battle (the game menu, the three debug items unchecked), recruitUnit open / close (the saved menu
  g_recruitSavedMenu 0x69d5f4), swapManager::open. cleanUpMenus at App's end.
- The game's commands run in a local human's turn (Game::MenuCommand: HumanTurn::MenuCommand in the turn's worlds,
  the screen's parts as hooks); in a battle on the screen App::battleMenuWorld gives the combat manager's part
  (its side and heroes, debug flags, m_backgroundDrawn, cheatKillSide, placeAllObstacles, drawFrame). Outside a human
  turn only Exit is run (the rest is logged as not reproduced). The idle combat manager's flags live in App (the next
  battle's initNonVisualVars clears them).
- Script step `menu <id>` (h3_game --script): a WM_COMMAND posted to the window. Checked: `-- /nwcgrail` loads the
  cheat menus, a resources command at the main menu is logged as no human turn, Exit closes the game.
- Help is WinHelpA(".\\HEROES3.HLP", HELP_FINDER) as the original (Windows 10 has no WinHlp32: its own message).
- setFullScreenStatus / ddSetFullScreenStatus (see "Follow-up" below): the platform's borderless fullscreen on both
  outputs; windowed only where getDesktopInfo accepts the desktop (ours always does).
- Not ported: mouseManager::showSystemCursor around the About box (the platform's pointer: Windows shows its cursor
  over the box itself).

## Tests

- Diff_MenuBar_Change / _Enable / _CleanUp / _AppCommand / _Commands (tests/difftest/diff_menubar.cpp, GOG): the
  image's USER32 menu imports and its callees (showSystemCursor, setFullScreenStatus, normalDialog, pollSound,
  checkEndGame, drawFrame, updateResourceDisplay, updBottomView) traced on both sides over random menu trees and a fake
  game (players, heroes as HeroToBytes records, the managers).
- Diff_CombatStart: on the started battles that do not run to their end (own random stream; the image's sRand seed put
  back after), the combat arms 0xb798..0xb79e, cheatKillSide of either side and placeAllObstacles against the image,
  then the whole battle and the obstacles compared again.
- Diff_E2E_HumanCheats: one cheat command in three is a menu command (E2eMenu): every adventure arm on real games, the
  skill and spell arms also on a combat manager's hero (status 1, a random side).
- h3_unit MenuBar_ExeMenus (the four menus from the GOG exe, greyed and enabled through real HMENUs) and
  MenuBar_AppCommand.
- Coverage: every block of the seven reached but one: handleAppSpecificMenuCommands 0x4f48cb (the skill arm's
  signed-remainder fix-up, dead: the range check keeps idItem - 0xa410 non-negative; `re/audit/branch_triage.csv`).

## Follow-up: the colour-mode message on the main menu (2026-11-25)

A hand test: Display / Full Screen on the main menu showed "This game runs in 65536 color mode..." with torn
pieces of the menu picture over the box's lower part.

- Cause of the message: our setFullScreenStatus hook answered false whenever the output was GDI (the default), in both
  directions. The original (wingraph.cpp) fails only when g_fullScreenChangesDisabled 0x6989d4 is set (never written)
  or when ddSetFullScreenStatus 0x601a00 switches to windowed and getDesktopInfo 0x601460 rejects the desktop (not 16
  bits per pixel); full screen always switches. The original reaches the message only under that condition (windowed
  requested on a 32-bit desktop; it also starts in full screen there, earlySetup's forced prefs).
- Fix: the hook is that logic (same state: true; windowed on a rejected desktop: full screen kept, false; the prefs'
  fullScreen written). The platform answers getDesktopInfo honestly for our outputs: StartupHost::DesktopDeviceCaps
  reports 16 bits per pixel (both outputs convert the 16-bit screen to any desktop; the real width and height kept), so
  windowed is always accepted and earlySetup no longer forces full screen on a 32-bit desktop. Platform::SetFullscreen
  now works on the GDI output too (borderless over the monitor, the screen letterboxed by StretchDIBits, the pointer
  mapped through the same viewport). Checked in h3_game (GDI, hidden): two Full Screen commands switch to full screen
  (the monitor's size) and back (816x659: 800x600 with the frame and the menu), no message.
- The torn pieces are the original's drawing, not a backing-rectangle bug: this data's main-menu video 33 is
  Credits.smk, the 556x100 strip at y 370 (Av::CampaignVideoY). With a video playing, heroWindow::open (our
  Window::Open, its video arm diff-tested in uitest8) draws the window and then videoDrawCurrentFrame 0x597740:
  SmackDoFrame decodes the current delta frame straight into the screen buffer over the box's lower part, and the
  box's updateScreen shows it. The original avoids it only where it pauses the video around its own main-menu boxes
  (the quit question, the high scores); appCommand's message has no pause. Left 1:1; with the fix above the message
  does not come up in h3_game.
