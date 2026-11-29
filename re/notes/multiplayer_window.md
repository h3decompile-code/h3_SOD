# The multiplayer setup window and the hot seat (2026-11-06)

Round `net-mpwindow`. homm3-decomp `multiplayerwindow.cpp` / `.h` (every function at match 100 except
onSearch 89.8: its body is the same statement list) and `kb.cpp` doMultiPlayerWindow.

## Ported

| Module | Original | Test |
|---|---|---|
| `ui/menu/multiplayer_window` | TMultiPlayerWindow (constructor with deleteTempSaveGame and CHeroSessions' constructor, destructor, goSessionList, goMainMenu, update with getSessionInfo, onWidgetDeselect with onIPX / onModem / onDirect, windowHandler with checkSessions / refreshSessions, joinSession, hostSession, initRemote, onHost with onModemHost, onDirectHost, onModemJoin, onDirectJoin, onJoin, onTCP, onSearch, onHotSeat), sliderGames, getIPAddress, CMPEdit / CMPInputEdit / CHotSeatEdit / CMultiPlayerWindowEdit, CMPInputDlg, CHotSeatDlg, doMultiPlayerWindow | `Diff_MultiPlayerWindow` |
| `ui/menu/hot_seat.h` | CHotSeatMan (addPlayer, getName), CNetPlayerInfo | (both tests) |
| `ui/menu/lobby` | the hot seat's arms: setupNewGameMode / setupLoadGameMode (the roster seated and deleted), setHumanSlot's multiplayer arm, onPlayerPosClick with CNetPlayerHandler::setNextPlayer, updatePlayerPositions with assignNetInfo / clearNetInfo inlined, the watched player, Back's remoteCleanup, onBeginGame's two-player check, the handicap text buttons | `Diff_LobbyHotSeat` |
| `app/oldmain.cpp` | doNewGame's and doLoadGame's multiplayer arms (the window, then the lobby) | (E2E menu) |

## How the test traps the image

- Both windows run over the screens' stand (screen_stand.h): screens, blits (with checksums), pointers and message
  boxes are compared.
- DirectPlay: each side's CDPlayHeroes (the image's object built by CDPlayLobby's constructor with CDPlayHeroes'
  vtable; the port's `net::DPlayHeroes`) over the fake of `dplay_fake.h`; a derived fake enumerates up to 17 sessions
  (with and without the 0xfa separator, closed / full / password flags) and opens with success, DPERR_USERCANCEL,
  DPERR_INVALIDPASSWORD or other errors.
- remote.cpp's game side (initRemote GOG 0x554410 and initConnection GOG 0x5556e0, both fastcall; remoteCleanup GOG
  0x5544b0) are entry-patched on the image and the port's host does the same: initConnection creates the session
  object when there is none and draws its result; remoteCleanup clears the protocol and, with g_remoteOn, drops the
  object and the player's info. The objects are not deleted (no COM releases on either side).
- The platform: IAT slots swapped (GOG): Sleep 0x63a0a8, CreateEventA 0x63a0cc (fails: CHourGlass's mouse thread does
  not start), DeleteFileA 0x63a198, GetKeyState 0x63a294 (Shift drawn from the seed), ShowCursor 0x63a314,
  ShellExecuteA 0x63a250 and the ten WSOCK32 ordinals 0x63a360..0x63a384; _chdir GOG 0x6194d0 and shutDown GOG
  0x4f3690 entry-patched. The port's host calls the same recorders, so the logs are one format.
- g_smallFont (0x698a08) must be set in the stand: update() draws the session rows with it.

## Found

- update() returns without updating the screen when a row past the sessions is reached (currentIndex past the end
  after a refresh shrank the list): the rows drawn so far stay unblitted.
- checkSessions compares the elapsed time unsigned: a clock before the timer refreshes at once.
- getIPAddress leaves sockaddr_in's sin_zero uninitialized (the test logs only its first 8 bytes) and does not close
  the socket on a failure; gethostbyname's null is read through (refused).
- CHotSeatDlg::onOK makes a new CHotSeatMan without freeing an old one; its name bytes after each terminator are the
  heap's (the test compares the names as strings).
- onSearch asks for a password it never uses; a failed reconnection after it leaves g_dPlay null while the session
  timer may still run (the next refresh would call through null: refused).
- CNetPlayerHandler::setNextPlayer writes through a null seat player when the same seat is clicked twice with an
  assigned position and no player there (refused); CNetPlayerHandler's constructor gives each human seat record its
  index as colour (the order setNextPlayer walks).
- The hot seat's thisNetPlayerInfo takes game player 0's name (not the config's).

## Not covered / left

- The network protocols in h3_game: the app's host has no DirectPlay transport, so initConnection fails there (the
  window's "connection initialization" message); the window itself is diff-tested over the fake.
- The network lobby (TSingleSelectionWindow with g_remoteOn: its message handlers, the header transfer, the chat and
  CHostWaitDlg: 62 functions of singleselectionwindow.cpp and swapmgr.cpp's chat) stays not planned row by row: the
  lobby constructor still refuses g_remoteOn. A block of its own, next to the net-remote block's game side.
- The game loop's hot-seat parts (the next player's hot-seat window in nextPlayer) are the human-turn code's.
