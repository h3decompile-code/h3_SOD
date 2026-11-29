# HD+ handlers: the `<HD+.Settings>` fields, the save tail, the RNG (block A0b, part 1)

Block A0b of `docs/hd-options-plan.md`, part 1 (HD+ logic and the save tail). Part 2 (HD.TE's 99 visit hooks, the
`mod.HWrules.*` reads of wzx_HW) is not done here. No `src/` change.

Outputs:

| File | What |
|---|---|
| `re/patchmap/hd_plus_handlers.csv` | the 225 HD+ injections of `hd_injections.csv`: the handler (HD_SOD.dll offset; image base 0x01000000 in the HD Ghidra project), the `<HD+.Settings>` fields it reads (`fN` in the handler itself, `fN(via d)` in a function it calls d levels down) and writes, the data patches' bytes |
| `re/patchmap/injection_overrides.csv` | section "A0b part 1": 51 HD+ rows with a `basis` (the 26 field readers get `HD+.Settings.fN` options; RNG, save / load and visited-bitmask rows get notes) |
| `tests/difftest/hd_stand.cpp` | `H3_HD_HOOKS=<file>` (`hd::DumpPatchObjects`): patcher_x86's patch objects and every hook's bridge code, the source of the handler addresses |
| `docs/hd-options-plan.md` 5.1 | registry rows for the 14 fields |
| `tools/scripts/hd_hook_handlers.py` | the dump -> one row per hook object (address, stand id, owner, handler module and offset) |
| `tools/scripts/ghidra/HdPlusProbe.java` | Ghidra modes `strings`, `dec`, `refs`, `asm`, `reach` (the field references per handler) on a copy of the HD DLL project |

The map itself (`injection_map.csv`, `injection_points.csv`) is not regenerated in this branch: A0a regenerated it on
its own branch; whoever merges second re-runs `python -I tools/scripts/hd_injection_map.py <repo>` (it passes with these
overrides: 56 HD+ rows get the A0b basis, 32 carry fields; unknown kind 0, unknown option 0).

## Summary

- **180 of the 183 HD+ hooks are tied to a handler** in HD_SOD.dll (145 distinct functions): 179 by the stand's
  hook scan, 0x5b3450 (the system options window, installed later in the game) from the static installer (+0x9a050).
  The 42 HD+ patches are data patches (their bytes listed). Not tied: 0x46f300 (the combat options window) and
  0x4f3370 (checkEndGame), installed later in the game, and 0x603190 (heroWindowManager::updateScreen, not installed
  by HD+ in the stand at start-up).
- **Only 26 injections (27 hook rows) read a field.** Nearly all of them are network, lobby, turn timer or quick-battle
  replay code: the timers (fields 6-9), the replay buttons (5), the online protection (0) and game id (1-4), PvP
  neutrals (11) and the game restart (12, 13). **No adventure, town, AI or combat rule reads a field**: HD+'s game-logic
  hooks (berserk, faerie dragon, mirror image, the swapper, getSpellLevel, luck, aiValueOfEvent, recruit, the visits,
  new day, readObject...) act whenever `<HD+> = 1`. So `rules.hdPlus` alone gates them; the fields are lobby /
  network / timer options.
- **The save tail** (game::save HiHook, written after the original's last byte): `"HD3\0"`, HD's version, the timer
  fields and per-player clocks, the visited bitmask (layout below). It does not depend on any field but field 6.
  An optional online prefix before SavedGameHeader exists only with field 0 in an online game.
- **HD+'s RNG** is HD_SOD's own MSVC CRT generator (its own `holdrand`), seeded with the battle seed in doCombat; HD+
  routes 18 cosmetic or combat Range call sites and one rand call site (safeRandom) to it. No field reads it.

## How the handlers were tied

1. **Static installs are encrypted.** HD+'s installer is `FUN_0109a670` (HD_SOD's `Start` calls it when `HD+.On` is
   set). It creates the patcher instance "HD+" under a name decoded at run time (`FUN_010a1750`) and calls about 200
   one-line install functions (`FUN_0109c2b0`, `FUN_01078490`, `FUN_01085c50`...). Their hook addresses and handler
   pointers are decrypted in place just before (`(*(DAT_01114698 + 0xa00))()`) and encrypted again after
   (`DAT_011148e0 + 0xa00`): the static code shows wrong addresses (0x406fa4 for 0x406f60...). Only the literal data
   patches and the HD.TE / late installs in `FUN_0109a670` itself are readable statically.
2. **The stand's hook scan.** `H3_HD_HOOKS=<file>` (new, `hd::DumpPatchObjects`) writes, after HD has started:
   the loaded modules and their bases, patcher_x86's last patch object at every injection address
   (`Patcher::GetLastPatchAt`, vtable +8) with the blocks it points to, the code each hooked address jumps to, and
   every PUSH imm32 of a patch object found in the bridge memory with the object's address, id and owner name
   (object +0x14 -> instance, instance +4 -> name). The bridges show the handler:
   - LoHook: `54 9c 81 ec 80 00 00 00 ... 68 <object> 68 <handler> e8 <dispatch>`: the handler is the PUSH after the
     object;
   - HiHook: `60 68 <object> e8 <patcher> 58 61 58 51 68 <object> e8 <handler>`: the CALL after the second push.
   HiHook objects: +0x04 address, +0x14 instance, +0x18 size/type, +0x1c id, +0x20 default function (the chain's next
   bridge), +0x24 original, +0x2c user data, +0x30 hook type / subtype / call type bytes.
   1334 hook objects, every HiHook and LoHook of the process; the patch ids differ from the reference install's dump
   (installation order), so they were matched to `hd_injections.csv` by address and owner, in id order where one
   address has several HD+ hooks (0x405dc0, 0x408710, 0x4ad160, 0x4bca60, 0x5d3640...). Ten HD+ HiHooks exist only as
   created-but-not-applied objects (0x4c6ca0, 0x4d7c90, 0x4d8330, 0x4fdce0, 0x4fe870, 0x4feae0, 0x4fef70, 0x532d60,
   0x606cb0, 0x606ef0: HD+ applies them at run time; not in the dump, not in the map).
3. **Which field.** `FUN_010965c0` reads `<HD+.Settings>` into HD_SOD globals at start-up, `FUN_01096310` writes them
   back (table below). Ghidra (a copy of `Reference/HD_Stand/ghidra`) followed every handler and the functions it
   calls five levels down and listed the instructions that reference a field's global, its mirrored HD variable name
   string (`"HD+.PvP"`, `"HD+.TimerWaitOk"`, `"HD+.ReplayableQB"`; all copies in the DLL's bytes, also where Ghidra has
   no defined string) or field 0's name decoder `FUN_010a0210`. Not followed: calls through HD+'s encrypted function
   pointer tables (`(*(PTR_... + 0x800))()`) and virtual calls; the handlers that read fields were decompiled and
   read by hand.

Reproducing: run the stand at Idle priority with a PID watchdog (`H3_HD_DIR` = a scratch copy of
`Reference/HD_Stand/game_logic`, filter `NoSuchTest`, `H3_HD_HOOKS=<file>`), then `hd_hook_handlers.py`; for the
fields, `HdPlusProbe.java reach` with the handlers (HD_SOD offsets + 0x01000000) and a markers file listing the field
globals of the table below, the name strings' addresses and `FUN_010a0210` / `0x01114df8` for field 0.

## The 14 fields

`<HD+.Settings> = 0, 0, 0, 0, 0, 1, 0, 60000, 60000, 0, 0, 0, 1, 0` in the stand copy (`Reference/HD_Stand/game_logic`).
HD+ sets fields 6 = 0, 7 = 8 = 60000 before reading; the reader is `FUN_010965c0`, the writer `FUN_01096310`.

| Field | Stored in | Meaning | Read by (injection: handler) |
|---|---|---|---|
| 0 | HD var `HD+.Option2` (name decoded by `FUN_010a0210`) | **online protection**: with an online game (`DAT_0111a804`: two or more players with keys) the saved game and the random map get HD+'s signed block, and a player who leaves loses ("ProtectedLeftGame") | handleCombatPlayerDrop 0x479e30: +0x8aeb0; handlePlayerDrop 0x556820: +0x8b110; SavedGameHeader::save 0x4bc290: +0x8bfb0; type_random_map_generator::writeMap 0x54b0e0: +0x8d040; the lobby (0x588a70, 0x58bfb0) |
| 1-4 | `DAT_0111897c`, `..980`, `..984`, `..988` | **the online game's 128-bit id**: received from the host in the lobby, logged with the game in `games\` (`FUN_01089380`), XOR-obfuscated into the save's online prefix. State, not an option | SavedGameHeader::save 0x4bc290; the lobby window 0x579ce0 (field 1 through `FUN_010891a0`); 0x588a70, 0x58bfb0 |
| 5 | HD var `HD+.ReplayableQB` | **quick battle replay**: the combat results window gets "apply / replay" buttons, the battle is fought again. The reader ignores the field and sets the variable to 1; the writer saves the variable | TCombatResultsWindow 0x46fe20: +0x895b0; doVictory 0x477254, 0x4772f4 and doCombat 0x4ad2f7, 0x4ae121: +0x89810; doCombat 0x4ad160: +0x89da0 |
| 6 | `DAT_0111893a` (byte) = HD var `HD+.TimerWaitOk` | **turn timer type**: 0 Classic, 1 Chess (start + turn + combat) (`"Classic"`, `"Chess (start + turn + combat)"` at 0x01114888). With 1 the turn info popup and the original turn-duration rule step aside for HD+'s chess clock | popupPlayerTurnInfo 0x419d36: +0x8dab0; startLocalPlayerTurn 0x419ea3: +0x845b0, 0x419ea8: +0x8daf0; TLevelUpWindow 0x4f8f10: +0x8d9f0; CTurnDuration::isExpired 0x557e40: +0x8d9b0; CScenarioInfoDlg 0x567540: +0x8df10; game::save / load 0x4be0b0 / 0x4bca60; the lobby 0x579ce0, 0x587fd0, 0x588a70, 0x58bfb0 |
| 7 | `DAT_01118940` | chess timer: **start time**, ms (the lobby clamps it to 1..99 minutes) | the lobby (0x579ce0, 0x587fd0, 0x588a70, 0x58bfb0); the save tail |
| 8 | `DAT_01118944` | chess timer: **time per turn**, ms (1..99 minutes) | as field 7; the save tail recomputes the current player's clock from it |
| 9 | `DAT_01118948` | chess timer: **time per battle**, ms | as field 7 |
| 10 | - | not read; the writer stores `HD+.TimerWaitOk` (= field 6) there | - |
| 11 | HD var `HD+.PvP` | **PvP neutrals**: in a network game or a hot seat (game type 3), a battle of a human against a neutral army is commanded on the neutral side by another human player of another team (`DAT_011148d0`; combatManager +0x54ac / +0x53c5) | doCombat 0x4ad160: +0x89da0, 0x4adf71: +0x89cb0; the lobby |
| 12 | `DAT_020bb19c` | **restart day**: a day number (1-based; kept as month·100 + week·10 + day; a missing field reads as 6, below 1 as 1) | HD+'s game restart `FUN_01081170` (re-opens the lobby and regenerates the map), called by the network message handlers CAdvMgrNetMsgHandler 0x405dc0: +0x83790, CSwapMgrNetMsgHandler 0x5aee50: +0x83d80, TSingleSelectionWindow::handleNetMsg 0x588a70: +0x83dc0, combatManager::main 0x473d27: +0x83730; the lobby |
| 13 | `DAT_020bb198` | **restart allowed** (the switch of field 12) | as field 12 |

The meanings come from the decompiled code (names, strings, what the handlers do); none was tried in a game, and the
network ones (0-4, 11-13) cannot be on the stand (no network).

Fields 0, 6, 11 are the three HD shared variables the injection map found mirrored (`HD+.Option2`, `HD+.TimerWaitOk`,
`HD+.PvP`); `HD+.ReplayableQB` is field 5's variable, which follows no flip because the reader forces it to 1.
`HD+.QuickBattle` (read by shutDown's hook +0x89920, written in doCombat's replay) is not a field.

Single player: fields 0-4, 12, 13 act only in network games; 6-9 only with turn timers (network, hot seat); 11 in
network and hot seat; 5 in every game (the replay buttons). A single-player rules run with `HD+.On` therefore meets
only field 5.

## The handlers that read no field

Everything else under `<HD+> = 1` acts unconditionally. Of the 180 tied hooks 153 read no field, among them every
game-logic hook the H2 / H3 blocks port: combat (army::fly 0x4b4b84, getBerserkTargets / goBerserk, berserkAttack,
doSpellAI, removeObstacle, castSpell / mirrorImage, processNextAction, doVictory's aftermath, the 0x4b352f path hook
behind SoD_SP's BerserkAI), the adventure and turn hooks (doEventHero, doEventMine, townEvent, nextPlayer, doNewTurn,
checkForTimeEvent / checkForTownEvent, setupOrigData, setupFirstPlayer, calcCellExtra, newMap, replaceRecruit,
createTownHeroes, recruitUnit::main), the AI (the creature swapper 0x42c778 / 0x42c830 / 0x42c8ad), hero::getSpellLevel
0x4e52f0, the replay records (playRecordedEvents, clearEventRecords, type_record_player_death::replay), the market
windows, the RMG hooks. `hd_plus_handlers.csv` has every handler; its behaviour is for the porting block.

The 42 data patches: 27 `WriteDword`s repoint the rollover texts, quickInfo, the kingdom view, setupCastle,
recruitUnit::update, townManager::main and processDeSelect from the current player to the local one (the address of
the local player index 0x6977dc, or HD+'s pointer 0x01118a04 to the local player's record, which the game::load
LoHook 0x4bd8c4 sets); NOP runs in aiValueOfEvent (17 + 17), luckIncreaseValue (15 + 2), findCombatPath (20 + 3),
TViewArmyWindow (11 + 5 + 5), createTownHeroes (8), WinMain (6); bytes `CA`, `53` in doAftermath; `0xffffef9f`
(a mask) in readObject and the witch hut writer; `74 18` in initializeZones; chooseFaerieDragonSpell's two bytes 8;
a 2-byte patch at 0x4cb25a in the save transfer (the installer passes 120000).

## The save tail

### Written (game::save 0x4be0b0, HiHook, handler +0x8c4b0)

After the original game::save returns, into the same stream (TGzFile opened by game::saveGame; game::save is the last
writer, so this is **the end of the gzip stream**). The game::save chain is wzx_HW (outermost) -> SoD_SP -> HD+ ->
the original, so HD+'s bytes come after the original's - and after wzx_HW's 4106-byte chunk, which wzx_HW's
LoHook 0x4beb40 writes at the original's success exit (part 2, `hd-te-wzx-handlers.md`).

| Bytes | Value |
|---|---|
| 4 | `"HD3\0"` (0x0110a3e4) |
| 4 | HD's version (`HD.Version.Dword`) |
| 1 | field 6 (`DAT_0111893a`: 0 classic, 1 chess) |
| 4 | only if field 6 != 0: the chess clock's paused time (`DAT_0111893c`, or `DAT_01118490` when that is 0) |
| 4 x 3 | only if field 6 != 0: fields 7, 8, 9 (ms) |
| 4 x 8 | only if field 6 != 0: the eight players' clocks (`DAT_0111894c`); the current player's is recomputed when the save is made during the turn (saveGame's flag `DAT_0111926c`): turn duration - elapsed - field 8 + 5000 |
| 4 | `HD+.TimerWaitOk` |
| 1 | the local player (0x4ce6e0) |
| 4 | N: the visited bitmask's length (`DAT_020bb0f0`) |
| N | the visited bitmask (`DAT_020bb0ec`): a byte per object index (bits 13-24 of the object's setup dword), a bit per player who visited it; set by the dispatchEvent LoHook 0x4aa22c, shown by the setRolloverText / quickInfo LoHooks 0x40cb24 / 0x415478, cleared by newMap 0x4bfb30 and game::load 0x4bca60 |

### Read (game::load 0x4bca60, HiHook, handler +0x8bbc0; the other HD+ hook +0x99190 clears the bitmask first)

After the original game::load: 4 bytes compared with `"HD3"` (case-insensitive), the version (must be above
0x33931f), field 6 (also into `HD+.TimerWaitOk`); if field 6 != 0: the paused time only if the version is at least
0x3d09dc, fields 7, 8, 9, the 32 bytes of clocks; then (marks `DAT_0111893b`) the dword `TimerWaitOk` and the player
byte are read and dropped, N and the bitmask. Anything short (no tail: a save of the plain game or of HD without HD+)
leaves field 6 = 0 and fields 7-9 = 0. So a tail-less save loads in HD+, and an HD+ save loads in the original (the
original stops reading before the tail).

### The optional online prefix (SavedGameHeader::save 0x4bc290, handler +0x8bfb0)

Written **before** the original SavedGameHeader, i.e. at the start of game::save's stream, only when field 0 is set,
the online table `DAT_0111a804` has two or more players and a stream check passes (`FUN_0108c380`): 8 bytes 0xcc,
dword 0x15, the local player (byte), 17 bytes (fields 1-4 and `DAT_0111898c`, each byte XOR (i·4) ^ 0xbc ^ (i & 1) ^
((i+1) % 3)), the player count ^ 0xce, per player its id ^ 0x1c and 16 key bytes ^ 0x82. The reader
(SavedGameHeader::load LoHook 0x4bc515, +0x8b890, after the HiHook 0x4bc410 noted the call) reads 8 bytes: two
0xcccccccc dwords start the prefix (version 0x0c..0x15 accepted), anything else goes back to the original's read
(the handler stores the 8 bytes into the original's buffer and resumes at 0x4bc526). The random map file gets the same
block (writeMap 0x54b0e0, +0x8d040: 0xcccccccc, 0x15, the keys, then two XOR-ed dwords after the map), read back by
NewSMapHeader::read's hooks 0x4c4050 / 0x4c4134.

The other HD+ save / load hooks write nothing: game::saveGame 0x4beb60 (+0x83440) and the ten LoHooks of
game::save, saveBoatPool, SavedGameHeader::save, saveObjectVector and NewfullMap::save (+0x83120) record the stream
position of each section when the file is HD+'s transfer save; saveGame 0x418261 (+0x8c410) flags the save for the
clock; the receiveSaveGame LoHook 0x4cc161 does nothing in the handler's switch.

**For the X block (save extension chunk):** HD+'s tail is appended after everything; ours must not sit between the
original's bytes and it, and a save we write with `rules.hdPlus` on must carry it byte for byte (it is only HD's
version, the timer state and the bitmask; with field 6 = 0 it is 4 + 4 + 1 + 4 + 1 + 4 + N bytes).

## HD+'s RNG

- **random 0x50c7c0** (Range), HiHook +0x988f0, behind SoD_SP's outermost HiHook (+0xa1d0) that chooses it or the
  original by `OriginalRNG`. By the call site (the return address - 5) it calls HD_SOD's own Range `FUN_010cae00`
  (`max == min` -> max; `max < min` -> min; else `rand() % (max - min + 1) + min` with HD_SOD's CRT `rand`, signed) for
  combatManager::open +0xcf, +0x63a; processMoveThenAttack +0x24d; processNextAction +0x32b, +0x49f, +0x5a9, +0x67b,
  +0xdf6; resetCycleTimers +0x4c; iconWidget::nextRandomFrame +0x116, nextRandomSiegeEngineFrame +0x9c;
  soundManager::setMusicVolume +0x148; resetBoltAngle +0x19c; drawBolt +0x38; doBolt +0x2c2, +0x332, +0x353, +0x37a.
  combatMonsterEvent +0x132 and +0x1fc and every other caller get the original.
- **rand 0x61842c**, HiHook +0x98870: only the call from safeRandom 0x50b3c0 (return 0x50b3e4) takes HD_SOD's
  `rand` (`FUN_010da42c`: holdrand = holdrand · 0x343fd + 0x269ec3, (holdrand >> 16) & 0x7fff); the others the original.
- **The seed**: doCombat's HiHook (+0x89da0) computes the battle seed when it is -1 (the XOR of the map name's dwords
  `FUN_01089ac0(game + 0x1fb40)`, the map width 0x6783c8 and the position mix), calls the game's srand 0x50c7b0 and
  seeds HD_SOD's generator (`FUN_010da44d`, holdrand). creatureBankEvent's HiHook (+0x89c20) also hashes the map name.
- So HD+'s generator is a second stream next to the game's (for H1: a stream of its own in core's RNG streams, seeded
  per battle; the game's stream no longer advances for the 18 drawing / combat call sites).

## Open

- The three untied hooks (two late installs; 0x603190) and the ten created-but-not-applied HD+ HiHooks: their handlers are
  in the scan's objects (`hd_plus_handlers.csv` lists the applied ones only); when HD+ applies them is not known.
- What each of the 153 no-field handlers does is for the porting blocks (H2, H3, B3, B5, E1); the CSV gives the entry.
- Part 2 of A0b: HD.TE's visit hooks (the turn timer's pause is the guess: the HD.TE timer hooks read field 6 too,
  e.g. `FUN_010867b0` on 0x603190), wzx_HW's `mod.HWrules.*`.
