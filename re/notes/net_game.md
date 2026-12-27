# The game side of a network game (2026-11-06, round `net-remote`)

Scope: remote.cpp's game side (what a network game does with the remote players' messages), the adventure manager's
network handlers and the not_planned "network (no multiplayer)" rows outside the lobby (the lobby and the multiplayer
window are the `net-mpwindow` block's).

## Modules

| Module | Original | Test |
|---|---|---|
| `net/save_diff` | diff.cpp: CDiffMaker (constructor, countSameBytes inlined, findNextSame, makeDiff), CDiffFile::apply | `Diff_NetSaveDiff` |
| `net/net_game` | remote.cpp: initRemote, remoteCleanup's network part, createDPlayObject, dpsd, initConnection, testIfLobbyLaunched, handleMPlayerLaunch, lobbyLaunchConnect, updateCurrentPlayers, handlePlayerDrop (getPlayerPos / getPriorPlayer), handleNewHost, onPlayerDropUpdateMsg, handlePlayerDead / Won / Lost, handleNormalWinMsg, CNetMsgHandler (checkHandleNet, handleNetMsg, copy, getAbortPopupMsg), CNetMsgHandlerPause's overrides, the three waits' handleMessage (CWaitForReadyPlayersDlg, CLevelPickWaitDlg with onHeroLevelUpdate, CWaitForRemoteBattleDlg); advmgr.cpp: CAdvMgrNetMsgHandler (handleNetMsg with the trade request, the gifts), popupPlayerTurnInfo, startLocalPlayerTurn (forceNewHover inlined), loadRemote; cursor.cpp: processMapChangeNew with every on* arm, onMoveHero, onHideHero, sendMapChange; kb.cpp: handleRemoteDeadPlayerExit, getNextHumanPlayer; game.cpp: playerData::assignNetInfo / clearNetInfo, getGamePosFromDPID, getLocalPlayerGamePos, onSameTeam; netmsg.h: CMCClaimGarrison; struct.h: CNetPlayerInfo | `Diff_NetGame` |

The state is the image's own: `NetGameState` holds the raw player records (0x168 bytes each), the disabled flags,
the teams, the calendar and every global these functions touch; everything else is a `NetGameHost` call named after
the original's callee (marked "not ported (the host's)" for the call-graph audit). The transmissions are the host's
too: transmitRemoteData / CDPlayHeroes::transmitRemoteData(DPID) down to sendIt (`net/remote` has them for a real
session).

## How Diff_NetGame traps the image (difftest/call_trap.h)

- A generic trap: a jump at the callee into a thunk (`mov eax, trap; jmp Common`) that hands ecx, edx and the stack
  arguments to a C++ handler and pops the callee's arguments for thiscall / stdcall / fastcall. A thunk without a patch
  serves a vtable slot or an IAT entry.
- The image runs over a fake g_game (players at +0x20ad0, disabled +0x1f636, the calendar +0x1f63e, the cheater flag
  +0x1f69c, the teams +0x1f879, the victory condition +0x1f89c, the setup's file +0x1f6d9 / path +0x1f7d4, the heroes
  +0x21620, the towns' vector +0x21610), fake managers (adventure +0x44 window, +0xec last hover, +0x394 / +0x398 the
  bottom views; sound +0x84; window manager +0x38 the dialog's answer) and a fake g_dPlay with CDPlayHeroes' own
  vtable 0x640d04 whose DirectPlay calls are trapped at their addresses (isHost reads +0x56, getLastError +0x40;
  enumPlayers / enumSessions fill the image's own CAutoArray through its add).
- The transmissions run the image's own code down to the trapped `CDPlayHeroes::sendIt` (the message as sent, with
  the sender stamped, and the destination id) and `compressMsg` (null: sent as it is); our host reproduces that chain.
- Inlined callees are compared through their own callees (the image inlines remoteCleanup into handlePlayerDead,
  receiveChat into the waits, overrideBottomView into popupPlayerTurnInfo, updateRadar / completeDraw / updateScreen
  into the visibility arms, getLocation into onMoveHero, the CHourGlass into its users: startMouseThread /
  stopMouseThread are its traps).
- Each round: a random state, a script (queued messages, the session's ids, the host flag, the dialogs' answers,
  the loads, the transfers, the win/loss results, the window state, the lobby's settings), one of 25 functions; the
  call logs, results, states, heroes, the parked message and the dialogs' fields must agree. 8000 rounds, ~5 s.

## Found

- handlePlayerDrop from CAdvMgrNetMsgHandler's RS_PLAYER_DROPPED arm gets CPlayerDroppedMsg's game position, not a
  DirectPlay id (ported as is).
- CWaitForRemoteBattleDlg never frees the combat-init message it reads (its CMessageKill spares it).
- handleNewHost / handlePlayerDrop's getPriorPlayer loops forever without a human seat (the port refuses after a
  full turn; the stand keeps this machine's player human and in the session).
- lobbyLaunchConnect writes the player name with strncpy(21) and a NUL at [21]: one byte past g_config's field (+0xd4);
  initRemote's strcpy of a 21-character name does the same.
- The hourglass's explicit stop leaves its thread flag armed: its destructor stops the mouse thread a second time
  (onPlayerDropUpdateMsg, loadRemote).
- createDPlayObject keeps the new session in g_dPlay when its init fails.
- makeDiff's records can outgrow its max(old, new) + 5000 buffer (a heap overrun: refused); the headers' three
  padding bytes are stack garbage in the image.

## The rest of the network game (2026-11-07, round `net-finish`)

| Module | Original | Test |
|---|---|---|
| `ui/net_dialogs` | remote.cpp's dialogs: CAnimatedDlg (9), waitForReadyToPlayMsg, CLevelPickWaitDlg's constructor and waitForLevels, CWaitForRemoteBattleDlg's constructor and wait, CGameTransferSmack (8), CGameTransferDlg (2) | `Diff_NetDialogs_Animated`, `_Waits`, `_Transfer` |
| `net/net_combat` | CCombatInitMsg::read / write, advManager::sendHeroTownData / receiveHeroTownData / doNetCombat, combatManager::handleCombatPlayerDrop | `Diff_NetCombat` |
| `net/save_transfer` | game::transmitSaveGame, game::receiveSaveGame | `Diff_NetSaveTransfer` |
| `ui/screens/hero_meeting` | the trade: TSwapWindow::updateArrows, CSwapMgrNetMsgHandler::handleNetMsg, swapManager::sendHeroUpdate, CHeroUpdateMsg, the trade's arms of the constructor, open, close, main, onWidgetDeselect, canModHero | `Diff_HeroMeetingNet` |
| `ui/screens/adv_popup` | CAdvPopup's network popup latch and pump (constructor, destructor, windowHandler) | `Diff_TownBuyBuild` (network cases) |

- TextDialog's calcDimensions is virtual now (`CalcDims`): CAnimatedDlg and CGameTransferDlg override it.
- The waits' message loops are Diff_NetGame's; Diff_NetDialogs replaces the image's handleMessage by the animation's
  tick and an exit after n messages (ours: `NetStep`). The waits' CNetMsgHandlerPause member (parking the session's
  handler) is the session's: our dialogs call h3/net's loops directly.
- The records of CCombatInitMsg go through h3/save's writers and a new `save::LoadNetCombatRecords` (hero / town /
  army load at version 42).
- The save transfer's host names each callee of the originals (files, gzip, sounds, the transfer view, the transport).
  Diff_NetSaveTransfer runs both images' functions with every callee trapped over a script (a virtual file system,
  messages, a clock with timeouts, prompt answers).
- `tests/difftest/net_stub_host.h`: a NetGameHost that does nothing (generated from the interface), for the tests'
  hosts.

### Found

- receiveHeroTownData sets the owners' gold only for an owner above 0 (player 0's is never set).
- sendHeroTownData without a town or a hero sends the constructor's object: town::town / hero::hero leave most fields
  uninitialized, so those records are stack garbage on the wire (the receiver ignores them by the flags); hero::hero
  also resets the hero screen's g_heroScreenWindow / g_heroScreenArmySlot (not modelled).
- CSwapMgrNetMsgHandler's default arm passes the message to the base, which destroys it, then destroys it again (a
  double free: refused). CHeroUpdateMsg carries the heroes' biography std::string objects: a pointer of the other
  machine (a biography that is not empty is refused on receipt).
- transmitSaveGame counts the blocks with `totalBlocks % fileSize` (not `fileSize % payload`); a broadcast transfer
  whose receivers time out clears player 127's record (`m_players[toWho]`: refused); a resend request past the save
  copies from outside it (refused). The diff's header padding is stack garbage, so its CRC differs from run to run.
- receiveSaveGame restores m_playSounds through a char local; the drop of the sender returns without destroying the
  message.
- checkCombatCheatCode takes the line in ECX (no stack arguments).

## Left

- (2026-11-08: the transport, the session in h3_game, victory.cpp's, the system options' and the combat screen's
  arms are done - see the next section; the lobby and the network turns are left.) Wiring into h3_game: it had no
  DirectPlay transport (initConnection fails in the multiplayer window), so g_remoteOn
  is never set there and the network arms are reached only by the diff tests. Still refusing with g_remoteOn:
  victory.cpp's PlayerDead / CheckEndGame (the network's handlePlayerDead / Won / Lost broadcasts), the system
  options' quick-combat broadcast, the combat screen's safeRandom network branch, the network lobby (singleselection
  window, chat, header transfer: the lobby block), the window manager's doQuickView pump. A block of its own: a
  transport (DirectPlay through the system's dplayx.dll or our own sockets) and a NetGameHost over the app.
- The combat's `host` g_remoteOn arms (doCombat's remote arm with CWaitForRemoteBattleDlg, the combat screen's
  network waits) stay triaged `host` until that wiring.


## The transport and the wiring into h3_game (2026-11-08, round `wonderful-bun`)

| Piece | What | Test |
|---|---|---|
| `net/transport` | our own DirectPlay (host code): IDirectPlay4A / IDirectPlayLobby3A over a session server of ours; the in-process network (one process) and TCP (127.0.0.1:47625 by default, `H3_NET_BIND` / `H3_NET_PORT`) | h3_unit `Transport_LocalSession`, `_HostMigration`, `_TcpWrapper`; `Diff_NetLoopback` |
| `app/net` | h3_game's session: g_dPlay (the ported CDPlayHeroes) over the transport, remote.cpp's globals (`NetGameState`), the ComHost / RemoteHost / NetGameHost the network code calls; `H3_NET=local` picks the in-process network | (through the multiplayer window) |
| `ui/screens/system_options` | updateSystemOptions' network arm, doModal's CCombatTypeMsg | `Diff_MapSystemOptions` (a third with g_remoteOn) |
| `game/victory`, `adv/ownership` | sendPlayerWon / sendPlayerLost, CNormalWinMsg, playerDead's handleRemoteDeadPlayerExit / CMCDeadPlayer, the claims' and hero::deallocate's map changes | `Diff_VictoryConditions` (a quarter with g_remoteOn) |
| `ui/combat/combat_screen` | safeRandom's network branch (the clock) | `Diff_CombatScreen_Idle` (a third with g_remoteOn) |
| difftest `combat_stand` | every fourth hidden battle of the attack / move / cast tests is a network one (isQuickCombat's network arm) | `Diff_CombatAttack_*` |

What the transport keeps from DirectPlay: InitializeConnection with a compound address (its INet element is the host),
EnumSessions (each session, then the time-out call; available / all / password filters), Open (create / join with the
password and the player limit), players and groups with ids, guaranteed in-order sends to a player, a group or every
other player, the system messages in DirectPlay's layouts (create / destroy player, host, session lost, chat), the
session description, player names, data and addresses, the receive queue (peek, to / from filters, buffer too small),
host migration in-process (DPSESSION_MIGRATEHOST); a TCP host's server leaves with the host (the others get
DPSYS_SESSIONLOST). Never a lobby launch (DPERR_NOTLOBBIED). Our compound address format is our own ("H3NA").

Found:
- transmitRemoteData GOG 0x5545f0 is fastcall (the message in ECX, toWho in EDX, the two flags on the stack).
- updateSystemOptions' first broadcast goes out before the message's widget id is set (the stack's word): no widget of
  the window matched it in 30 network windows.
- sendMapChange is called unconditionally by the claims (it checks adventure control and g_remoteOn itself); the
  image's map changes are stack objects: a mine's / town's id is a signed char with three stack bytes after it, and
  a type_point's unused bits are the stack's.
- The newmap stand writes g_remoteOn as its "network 2" global: a test that sets g_remoteOn must set it there.

Left (each a block of its own):
- The network lobby: TSingleSelectionWindow's g_remoteOn arms (the host's and the clients' message handlers, the
  chat pane, the header transfer CNewPlayerUpdateProc / t_map_list_update, CHostWaitDlg, the version check, the
  positions and faces), ~45 functions now in `re/audit/not_planned.csv`. h3_game's multiplayer window hosts, joins and
  searches over TCP; the lobby still refuses with g_remoteOn (`lobby.cpp` constructor).
- The network turns in h3_game: game::nextPlayer's network arms (CTurnUpdateMsg, transmitSaveGame to the next human,
  the time limit and checkEndGame after perDay, the solo mode's question), the adventure loop without control
  (CAdvMgrNetMsgHandler over the session, receiveSaveGame and loadRemote), doNetCombat in app/combat; then a test of
  two h3_game processes (or the E2E stand twice) playing a turn, a battle and a save transfer.
- The combat's remaining `host` g_remoteOn rows: processNextAction's network arms, getCommand, doVictory, and the
  isQuickCombat blocks past the sides' flags (the stand's random sides rarely have both flags; a network battle with
  the players' words clear would turn visible).

## The network lobby and h3_game's lobby session (2026-11-09, round `wonderful-bun`, round 2)

Ported (`src/h3/ui/menu/lobby_net.*`, the network arms of `lobby.cpp` and `lobby_popups.cpp`): TSingleSelectionWindow's
g_remoteOn arms - the message dispatch (handleNetMsg) and its handlers (new player, setup, positions, faces, towns,
bonuses, clicks, sorts, filter, scroll, ping, chat, set-as-host, new host, bad version, the header transfer's file
names / init / end / confirmation, the game transmit), the popups' handler (CSingleSelectionNetMsgHandler), the chat
pane (CChatWidget, CChatSlider, CSingleSelectionChatEdit, turnChatOn / Off, updateNameLists), the header transfer to a
joining player (CNewPlayerUpdateMan, CNewPlayerUpdateProc, t_map_list_update), the version check, and the broadcasts
of the host's own changes (sortMaps, setCurrentMap, setFilter, the advanced options, the seats, the duration).
`LobbyNetHost` is the lobby's outside world (g_dPlay, the clock, the save transfer, CHostWaitDlg).

Tests: `Diff_LobbyNetworkHost` (the lobby hosts; seed 7601) and `Diff_LobbyNetworkClient` (the lobby joins a peer's
session; seed 7701). The image's lobby runs with its own CDPlayHeroes (constructed in a static buffer as g_dPlay) on
our transport; a passive peer (our DPlayHeroes) queues a scripted message stream before the window opens; the screens,
the lobby's state and every message the peer receives are compared (stack padding masked: the image's messages are
stack objects). H3_FULL: 30 lobbies each.

Found:
- The image's getGameVersion reads the running exe's product version: under the test exe it is empty, in the game
  "4.0" (LobbyNetHost::GameVersion).
- CNetPlayerInfo's default version is g_videoGameState; the computer seats' names are genrltxt 469.
- GameTime::elapsedSince is signed (a ping from the future is negative).
- CNewPlayerUpdateProc::finish sends End, Filter, Scroll, the setup, the panel's click (129/128/130), the difficulty's
  click (107 + n), the positions, then checks and sends the faces - in that order.
- Sorting waits while headers are being sent; updatePlayerPositions marks only this seat local in a network game;
  a client without maps draws "receiving map headers" (General) at 433,46 and updates the whole screen.
- CSingleSelectionChatEdit keeps CChatEdit's keys (Enter sends, Escape clears); the lobby redraws the chat after a
  right-click popup (displayChat).
- updateAllyEnemyFlags uses game::onSameTeam (a negative team is never the same).

h3_game (`src/app/net_lobby.*`): `AppNetLobby` serves LobbyNetHost and the save transfer's SaveTransferHost over the
session (the per-user folder's files for ".\DATA\RMT*.BIN", "data\orig.dat", "data\diff.dat"; gzip and the CRT handles;
the drops). NetSession::ReceiveSaveGame / TransmitSaveGame run h3/net/save_transfer. After the multiplayer window the
lobby world gets the session, the chat and its host (`NetSession::AttachLobby`); remoteCleanup detaches them. One
session per App, one in-process network for every `H3_NET=local` session of a process.
play::NextPlayer has nextPlayer's network arms behind TurnHooks (CTurnUpdateMsg before a computer's turn, the game
sent to a remote human with the drop's retry, the time-limit check after perDay); h3_game binds the first two.

Left (for the next block):
- The serialized map header (NewSMapHeader::save / load, CGameHeaderInfoMsg / CNewMapHeaderInfoMsg): a header row
  sent to a joining client and the begun game's header (beginNewGame) - the lobby refuses them; h3_game's
  SendNewMapHeader is a recorded stub. Without it a client cannot begin a new map in h3_game (a saved game transfers the
  whole save instead; not run end to end yet).
- The adventure without control (a remote human's turn): CAdvMgrNetMsgHandler GOG 0x405e30 over the session in the
  adventure's loop, receiveSaveGame, advManager::loadRemote GOG 0x41a100 / startLocalPlayerTurn into the running
  adventure (the App's state reloaded in place), the NetGameState player mirror kept in step with the game's records.
  h3_game stops the game loop with a recorded stub at a remote human's turn.
- checkForTimeLimitExpired and checkEndGame after perDay in a network game (a recorded stub in h3_game).
- doNetCombat in app/combat, the solo mode's question.
- The two-instance test `E2E_NetLobby` (tests/difftest/diff_net_e2e.cpp) reaches the lobby on both sides (host:
  main menu 643,65 -> multiplayer 646,181 -> TCP/IP 578,271 -> Host 578,157 -> the name dialog's OK 342,353; guest:
  ... TCP/IP -> Search 578,271 -> a key '1' -> OK 342,353) and leaves. Next: begin (a saved game first, until the map
  header is ported) -> a turn each -> a battle -> the game handed back; compare the two Apps' states with each other.
  The window globals of both games are swapped by the test (h3::ui::WindowGlobals): a new g_ window global must
  register there. H3_NETE2E_SHOTS=<folder> writes each step's screens. The players' names show "Player": the
  registry preset "Network Default Name" is not what the multiplayer window reads (to check).

## The network game from the lobby to play (2026-11-10, round `net-game-turns`)

| Piece | Original | Test |
|---|---|---|
| `ui/menu/lobby_net` | CGameHeaderInfoMsg (constructor, read, write: a list row with NewSMapHeader::save / load, the raw setup, m_wasHuman, the heroes' availability, the title, the description, the file time, SavedGameHeader::save / load), CNewMapHeaderInfoMsg (read, write), onGameHeaderInfoMsg, onNewMapHeaderInfo, handleRequests and the load mode's rows of CNewPlayerUpdateProc::tick, beginNewGame's header send | `Diff_LobbyNetworkHost` (header requests; the load window as host: every save's row whole; the begun game's header captured through the image's own write), `Diff_LobbyNetworkClient` (scripted rows and the begun header) |
| `save/save_read` | LoadMapHeaderAt / LoadSavedGameHeaderAt: NewSMapHeader::load and SavedGameHeader::load inside a message | the same |
| `play/next_player` | nextPlayer's checkForTimeLimitExpired + checkEndGame after perDay in a network game; the solo mode's question | `E2E_NetLobby` (two days each) |
| `combat/battle_loop`, `ui/combat/combat_manager` | combatManager::main's session part (RS_COMBAT_MAIN with its seed, RS_CHAT_MSG, RS_COMBAT_END_PLACEMENT, RS_PLAYER_DROPPED; without control only processCombatMsg), processNextAction's CCombatMainMsg, the placement button's CEndPlacementPhaseMsg (`LoopNet`) | `E2E_NetLobby` (the battle) |
| `adv/object_visit_combat` | doCombat's network arm (sendHeroTownData to a remote human defender; a computer's remote battle as a hook), the right hero's level-ups by its player (CHeroLevelUpdateMsg / CLevelPickWaitDlg), finishHeroes, `NetDefenderCombat` (doNetCombat's doCombat) | `E2E_NetLobby` |
| `app/adventure`, `app/net`, `app/combat` | computeAdvNetControl, waitForReadyToPlayMsg + CCombatTypeMsg (runGame), the adventure without control (`Game::RemoteTurn`, `NetPoll` over CAdvMgrNetMsgHandler), the game received and loaded (loadRemote / startLocalPlayerTurn on the reopened screen), doNetCombat, the battle's session hooks | `E2E_NetLobby` |

`E2E_NetLobby` (tests/difftest/diff_net_e2e.cpp) now runs two parts, each with two fresh h3_game Apps on fibers:
1. a new map ("A Warm and Familiar Place", two players, alone in the test's maps folder): the lobby, Begin, the game
   sent to the guest, the wait for ready players, the host's start message, two days of turns (the "your turn" popup
   answered, the two games compared at every hand-over: the date, the turn, every hero's place, army and experience,
   the players' resources), then the host's game is saved;
2. the saved game: both go through Load Game -> multiplayer; the load window hosts (the rows with their saved headers
   cross), Begin loads and sends it, a turn each, then a battle - the host's hero is put next to the guest's (a test
   teleport, `App::testTeleport`) and attacks: both combat screens, the defender's placement ended over the session,
   defends from both sides, the host's retreat, the same winner on both machines, the winner's CHeroLevelUpdateMsg
   answered by the host's wait - and the turns go on with the battle's outcome.

`H3_NET_TRACE=1` logs every game message of a session (`net> type to seat n` / `net< type`) and the combat manager's
decisions; `H3_NETE2E_THROW=1` prints the stack's code addresses at every C++ throw (look them up in h3_difftest.map);
`H3_NETE2E_SHOTS=<folder>` keeps each step's screens.

### How h3_game runs a network game
- The lobby gets this machine's CNetPlayerInfo (g_thisNetPlayerInfo) after the multiplayer window; its messages are
  stamped with the lobby's seat.
- runGame: `Game::Run` syncs the session's mirror (`NetSync`: the players' records, the dead flags, the calendar, the
  teams, the seats), computes the control, waits for the players (the ported dialog), sends CCombatTypeMsg. The screen
  opens for this machine's seat (`ScreenPlayer`), the watched player is g_localGamePos.
- A remote human's turn (`RemoteTurn`): the platform pumped as an idle loop, each queued message to
  CAdvMgrNetMsgHandler; RS_GAME_TRANSMIT_INIT is taken apart: receiveSaveGame and the sender's death now, then the
  adventure screen ends, `RunAdventure` loads the received file (the lobby's seats kept) and opens the screen again,
  which runs the rest of advManager::loadRemote (orig.dat, startLocalPlayerTurn: CTurnUpdateMsg, the timer, the popup,
  doNewTurn).
- The battle: the attacker's Visit::HumanCombat sends the sides (h3/net's SendHeroTownData) and runs its combat
  screen; the defender's machine gets RS_COMBAT_INIT in its wait, h3/net's DoNetCombat receives the copies, which
  stand in the game's records while `NetDefenderCombat` runs the battle (finishHeroes 0) and are taken out again
  (the original fights with the copies and frees them). Both loops exchange CCombatMainMsg (the machine in control
  seeds the action with the clock and sends it; the other takes the action and the seed).

### Found
- NewSMapHeader::save / load were ported already (h3/save's SaveMapHeader, ReadMapHeader); only the messages were
  missing.
- A new game's row carries the SavedGameHeader its constructor left: past the magic and the version it is the
  stack's, and the garbage also decides how many bytes the save writes (43 more in one case). The lobby tests compare
  such a row up to the saved header's version; the load mode's rows are compared whole.
- beginNewGame sends CNewMapHeaderInfoMsg to seat 0 only (toWho 0), and the receiver reads it into a local and drops
  it (only setupOrigData follows).
- nextPlayer plays the humans first, then the computers (at the machine of the last human), then perDay; the game
  goes to the next human only - to everyone, with orig.dat, when the sender holds the last human.
- popupPlayerTurnInfo's dialog comes back every 15 s until it is answered (or the turn timer expires).
- readPrefs takes the registry's values only when "Music Volume" is there: otherwise the defaults, and the network
  name is "Player" (the two lobby players' names of the earlier test).
- The auto combat button is dimmed when both sides are human.
- h3_game: the new-map context's texts were built once per process and pointed into the first App's database (a
  second pair of Apps crashed in the quest log's scan); the lobby could not begin as host ("define your position":
  no CNetPlayerInfo of this machine); the transfer's waits advanced the test clock past their time-outs.
- tools/scripts/run_suite.ps1 / run_coverage.ps1 killed only the parent on a time-out: the harness restarts itself,
  and the surviving child kept the exe locked (fixed: the leftover processes of the same exe are killed too).

### Left
- Diff tests against the image for the new logic arms: combatManager::main's session part and processNextAction's
  send, nextPlayer's network arms (time limit, hand-over, solo question), doCombat's network arm. They are exercised
  by `E2E_NetLobby` between two games of ours only.
- The adventure without control: the screen's own commands (scrolling, the views, the chat line) are not run during a
  remote human's turn (the picture stays, input is dropped); the other machine's map changes (CAdvMgrNetMsgHandler ->
  processMapChangeNew: moveHero, claimMine, eraseObject, ... are recorded stubs of `NetSession`) do not reach this
  machine's game: it is updated when the game arrives. The same for setVisibility, the trade (heroSwap) and gifts.
- A computer's attack on a remote human (CWaitForRemoteBattleDlg::wait and the result's receiveHeroTownData):
  `VisitWorld::NetBattle::remoteBattle` is unset in h3_game (the visit refuses).
- resetRound's CEndPlacementPhaseMsg when the computer ends the placement; handleCombatPlayerDrop's checkWin for a
  dropped defender (the battle hook's resetCycleTimers / checkWin are empty); a dropped attacker leaves the battle
  through `LoopStep::Exit` without the manager's exit message.
- loadRemote reopens the adventure screen instead of reloading under it; the transfer's view (CGameTransferSmack /
  CGameTransferDlg) and CHostWaitDlg are not shown.
- The solo mode itself (the computer playing the local seat) is not wired in h3_game: only nextPlayer's question.
- Three or more machines, a drop in the middle of a game, and two real processes over TCP are not tested (the test
  uses the in-process network).

## The network game against the image (2026-11-13, round `net-verify`)

| Piece | Original | Test |
|---|---|---|
| `adv/object_visit_combat` | advManager::doCombat GOG 0x4ad470's network arms: g_combatControlNetPos and sendHeroTownData to a remote human defender, the remote battle of a computer's attack (CWaitForRemoteBattleDlg, receiveHeroTownData and the records copied back: `Visit::RemoteBattle`), the level-ups' exchange of two humans (CHeroLevelUpdateMsg to g_netLocalGamePos, CLevelPickWaitDlg) | `Diff_ObjectVisits_Net` |
| `net/net_combat` | CHeroLevelUpdateMsg (`HeroLevelUpdateMessage`, its constructor inlined in doCombat) | the same |
| `play/next_player` | nextPlayer's remote hand-over (adventure control, toWho / makeOrig from g_playerDrop and isLastHuman, the retry after a drop, updateRadar, g_playerTurn), CTurnUpdateMsg, checkForTimeLimitExpired + checkEndGame after perDay, setupFirstPlayer's g_playerTurn | `Diff_E2E_NetDays` |
| `net/net_game` | computeAdvNetControl GOG 0x41a660 (was h3_game's) | `Diff_NetAdvControl` |
| tests only | the DirectPlay wrappers' arrays and destructors, the message queue's growth | `Diff_DPlay`, `Diff_RemoteSession` |

How the image runs:
- `Diff_ObjectVisits_Net`: Diff_ObjectVisits_Crafted's stand with humans of another machine (human, not local).
  g_remoteOn stays 0 for the visit; doCombat's own read of it (the level-ups' exchange, `mov eax, [g_remoteOn]` at
  doCombat + 0xec1) has its operand pointed at a test global (only the operand: a coverage run arms the opcode byte),
  waitForPlayer's gate reads the test's flag. doCombat's network callees are trapped at its call sites:
  sendHeroTownData (the sides as passed), CWaitForRemoteBattleDlg's constructor (its CCombatInitMsg member built as
  the constructors do) and wait (the scripted message read by the image's own readMessage, or none), CLevelPickWaitDlg
  (m_playerDropped scripted), transmitRemoteData (the bytes), the dialogs' bases' destructors. receiveHeroTownData,
  the copies and CCombatInitMsg's destructor run for real. Ours: `VisitWorld::NetBattle` recording the same.
- `Diff_E2E_NetDays`: Diff_E2E_HumanDays' games with some humans at another machine (their turns are empty here);
  g_remoteOn on both sides for nextPlayer only; transmitRemoteData, transmitSaveGame (scripted: sent, not sent, not
  sent with a drop) and the updateRadar call trapped; the three flags and the loss condition compared after each
  hand-over; a time limit a few days ahead in one game in three.

Found:
- doCombat's remote battle jumps past `g_completeDrawEnabled = 1` (ours set it); the right army is the right hero's
  own (a garrison hero's too: town::getArmy), so the received copy goes into the hero.
- nextPlayer's player loop is bounded by 8 (`cmp ecx, 8`), not game +0x1f634 (homm3-decomp's g_mapHeaderPlayerCount),
  and g_netLocalGamePos is 8 when checkForTimeLimitExpired records the loss after perDay: the loser is 8, not the old
  player (from the asm 0x4c717d..0x4c71e0, 0x5f2f5e; the sample does not tell them apart - doNewTurn's own check
  overwrites the loser for the next local human). The retry after a drop jumps back to nextPlayer's start (the
  end-of-turn checks again): the same as homm3-decomp's recursive call.
- game::setupFirstPlayer sets g_playerTurn (the full run of Diff_E2E_NetDays found ours did not).
- Stand fixes: Diff_ObjectVisits wrote a battle's right army into the defending hero only without `townArmy`; a
  garrison hero's army is the town's army (app/combat.cpp writes it always). A refused visit now restores the AI
  blocks too (a valuation before a refusal recomputed the visitor's supply).

Left:
- A computer's attack on a remote human in h3_game is wired (RemoteBattleWaitDialog, NetSession::ReadCombatInit) but
  not run end to end: E2E_NetLobby's battle is human against human.
- doNetCombat's battle at the defender's machine (finishHeroes 0) is compared in parts: Diff_NetCombat traps doCombat,
  Diff_ObjectVisits runs doCombat with finishHeroes 1 only.

## HD Mod in a network game (2026-12-25)

`h3/ui/menu/hd_lobby_net.cpp`, `h3/mod/net_rules.*`; HD on = as the mod, off = the original. The tournament part and
simultaneous turns are left out. Which "tournament" rows act in an ordinary game: `re/tasks/mods-tournament-gates.md`.

- **HD+'s version check** (0x01096f30, 0x01097130). Messages 0x410 (a new player) and 0x40f (the host's seats) get a
  12-byte mark {4, 0x15, 0} at the end. A message without it: 0x416 with a text goes to **every** player (so other guests
  are thrown out too), then a window; a guest also leaves. The text holds `%s` twice, filled by the receiver.
  `onBadVersionMsg` therefore takes a text of any length (HD's is longer than the original's message).
  HD's own version string (`HD.Version.CStr`) was not found; ours says "4.0 RC33", the number of its other texts.
- **The random map page** (0x010bfe80, message 0x8a3; +0x14 the seat, +0x18 the kind, +0x1c the data): 2 teams, 5 the
  template's line, 6 the kinds of roads, 8 the emptied list (the host opened a folder), 3 "keep the settings" (nobody
  sends it). The guest shows them; what a guest says of the page is dropped by the host.
- **The turn's save** (0x0109a5c0): `TURN_BEGIN` after the "your turn" window, in a network game only.
- **The waits** (0x55521b, 0x5555b9, 0x555626, 0x578e43): counted unsigned (`mod::NetWaited`).
- **The heroes' faces** (wzx_HW 0x10005290, 0x10025550): no two seats of a town with one hero, computers' seats too.
- `onPlayerDropUpdateMsg` and `onGameTransmitInitMsg` (0x556b19, 0x589ed2): HD+ renews its pointer to the watched player;
  ours reads the player itself (`mod::ShownPlayer`), nothing to renew.
- HD.Af's three network branches (0x405dc0, 0x473d27, 0x5aee50) answer message 0x8a4 / 1, which only the map transfer of
  simultaneous turns sends: they go with it.

### Messages during the player's own turn (found here, HD off too)

`advManager::main` handles the session's messages on every pass (`m_netMsgHandler->checkHandleNet(0, 0)`). Our input world
never set `netMsgHandler` and `remoteOn`, so the player whose turn it was read them only after the end of the turn: a chat
line came late and a player who left was noticed late. `AdvMain` itself was right and compared with the original; the host
that fills its world was not. `Game::InputWorld` sets both now; `NetPair::Chat` and `GuestLeavesInHostTurn`
(`diff_net_e2e.cpp`) check it.

### A guest that could not join (our TCP transport, found here by two running games)

The window of games asks the host for the list every second, each time over a new connection. Two faults of
`h3/net/transport.cpp` lost the host from the list after a few seconds, and "join" then did nothing (4 of 6 tries):

- a closed connection was remembered by its address (`Core::closed`) for good; a new connection at the same address was
  taken for closed at once. `Wire` forgets the address now;
- `TcpPipe::Close` freed the socket while its reading thread could still call `recv`; Windows gives the number to the next
  connection, and the old thread took its answer. The socket is freed with the pipe now.

`accept` failing once also ended the host's listening; it goes on now (not seen to happen). Test:
`Transport_TcpListAgainAndAgain`.

### The transfer file's name after weeks without a restart (the original's fault)

`generateUniqueSystemID` (inlined into 0x50b260 GOG) sums the machine's running time three times into a signed number and
takes remainders of it. When a sum passes 2^31 (from about 8 days, always from 25 on) the name of the file the game is
sent in gets characters like '>' and a zero, and the host cannot start a network game. The port is exact; our registry is
in memory, so the name is made at every start: `StartupHost::TimeMs` keeps the time small enough. Found on a machine that
had run for 30 days.

### A guest who never saved a game

The received game goes to `DATA\RMT..RC.BIN` of the player's folder. That folder was made by the first save only, so a guest
without one could not take the host's game. `AppNetLobby` makes it.

### The players' options

HD passes one rule outside the tournament part: "replay a battle" (message 0x8a2 / 4; "ask about quick combat" becomes
its opposite). Everything else could run apart silently. Ours, message 0x9001 (`kRsNetOptions`: +0x14 the game begins,
+0x18 a save-extension chunk with the entries `rules` and `net.mods`):

- our mark {"HM3O", 1, 0} after the same two messages when a mod that changes the game is on; a side without it is refused;
- the host sends its mods and rules to a joining player, to all when it becomes the host, and at Begin;
- a mod only one side has, or another version: the guest leaves with the names; other values: the guest sees the list
  ("the host's / yours") and plays by the host's. At Begin the list goes to the chat if it changed since;
- both sides then play by the host's values (`App::UseNetRules` -> `ApplyNetRules`: the running game's copy of the rules;
  the player's own settings stay). They win over a saved game's rules at both sides alike;
- an option of the player's own screen, sound or files (`kPersonalHd` in `net_rules.cpp`) is not passed. **A new option
  counts as a rule until it is put on that list.**
