# SoD_SP handlers, naked stubs and the save chunk (block A0a)

Block A0a of `docs/hd-options-plan.md`. The 154 SoD_SP injections of `re/patchmap/injection_map.csv` whose handler
reads no SoD_SP option directly (the "install gate" rows: 151 plus 3 the stand installs only under another setting)
are classified, the two option groups without a patcher_x86 hook (FixTurretBug, FixCreaturesOverflow) are traced, and
SoD_SP's save chunk is documented. No `src/` change. SoD_SP 1.19.3.15 (the stand's copy).

## Method and files

- The pseudocode of the whole DLL: `tools/scripts/ghidra/DecompileAllWithRefs.java` over a private copy of the stand's
  Ghidra project (`Reference/HD_Stand/ghidra`, program `/SoD_SP.dll`), entries 0x10001000..0x10050000, with functions
  first made at the labels the install code jumps to (0x1000ddb0, 0x1000f150, the stubs 0x10003f90, 0x10003fd0,
  0x10004010, 0x1000f020, 0x1000f080, 0x1000f0d0, 0x1000f110, 0x1000c790, 0x1000c7e0, 0x10023680). Output (outside the
  repository): `Reference/HD_Stand/a0a/sodsp_all.c` (685 functions in the game code, each with a `// data refs:`
  line: the decompiler drops the option reads inside the PUSHAD/POPAD stubs), recipe `run_decompile.cmd` next to it.
- `tools/scripts/hd_sodsp_options.py <repo> <SoD_SP.dll> <sodsp_all.c>` now follows each handler through every helper
  it calls (not only through other handlers), skips the options dialog FUN_10033bc0 (it shows and writes all 40
  options), and writes
  - `re/patchmap/sodsp_handler_options.csv`: handler, options, `state` (SoD_SP state other than the [options] bytes:
    `ini:Development`, `map:feature<i>`, `map:optionLock`, `save:extended`, `save:version`, `save:findMe`,
    `save:quickSpells`, `settings:dialog`, `game:isMultiplayer`). 240 handlers (227 before, plus the direct-jump stubs
    and the label handlers), 112 read an option.
  - `re/patchmap/sodsp_direct_writes.csv`: the 100 exe writes SoD_SP's install code makes itself (below).
- `re/patchmap/injection_overrides.csv`, section "A0a": one row per gate address (153 addresses, 154 injections) with
  a `basis` naming the option, the state or "loaded only", the SoD_SP handler, and a note on what the handler does.
  The map is regenerated (`hd_injection_map.py`). `hd_injections.csv` was not regenerated: `hd_patch_functions.py`
  also refreshes its "ported / mentioned" columns from today's `src/`, which is noise for this block; the map reads
  `sodsp_handler_options.csv` itself for the gate rows.

## The 154 gate injections

| Basis | Inj. | What |
|---|---|---|
| loaded only | 97 | behaviour of the loaded pack: adventure 16, game 11, combat 10, hero 5, town 4, ai 3, rmg 1; UI 37; render 5, system 4, sound 1 (5 of them act in single player games only: `game::isMultiplayer` false) |
| save format | 19 | the extended save: game::save / load, NewSMapHeader save / read, the three pools, initNewGame, readHeroData, the scenario list (below) |
| map maker's feature | 10 | flags the map sets through the Unleashed editor (below): cheat codes off (2), feature 2 (2), HD's tavern hook (2), HD's quest log hook, Advanced Dialogs (2 + the processMapSelect stub) |
| settings UI | 9 | SoD_SP's options dialog opened from the main menu, high score, campaign, scenario selection, hero screen, game type and adventure map windows |
| ini [other] Development | 6 | `SoD_SP.ini [other] Development` (default 0, not in the options dialog): loadMap's game kind, getNewHeroId's reseed, doVictory's revived creature, the view-army and data-table hooks |
| save:findMe | 5 | drawAdvObj (5 sites): hidden events drawn translucent / revealed, the per-game FindMe state (map feature 0 turns it off) |
| options through helpers | 4 | combatManager::processCombatMsg / processNextAction: BattleQueuePanel, BattleQueueText (FUN_100161a0, FUN_10015990: the queue refresh); game::newMap +0x18e: NagaBank (FUN_10016ea0); doWhirlpool: FixCreaturesOverflow (the handler at the label 0x1000f150) |
| QuickSpellPanel | 4 | handleCastSpell / handleCastWallSpell HiHooks (the cast target goes to the armed quick-spell slot: options set to QuickSpellPanel, kind ui_extension), the spellbook's two hooks (the armed slot) |
| hover state | 1 | getEstimatedDamage +0x103: the CombatCoordinates / ShowHitPoints / ShowMoveSequence hover state |

Corrections for the next blocks:
- The four handleCastSpell / handleCastWallSpell hooks listed in A1 as SoD_SP-loaded combat fixes: two are the
  quick-spell panel (UI, B1); 0x5a365d and 0x5a37b9 are patcher jumps over 9 bytes and 0x5a36a5 a LoHook, loaded only.
- processNextAction and processCombatMsg are the battle queue refresh (B1), not combat logic.
- The movement records (hero +0x49 = getMobility) are written by more gate hooks than group A has: doEventAnchor,
  doEventHero (same owner), doEvent, town::view, and FUN_10004ba0 (the player's heroes in boats) from dispatchEvent
  +0x1013 and town::createBuilding (building 17). A3 adds them to `hdopt::LoadedInjections` with the rest.
- giveExperience +0x195 is an experience overflow guard (near 0x7fd4a34b) that knows its source through bits of
  DAT_10066678 set by three gate HiHooks (newMap's processOnMapHeroes call, the Tree of Knowledge, the cheat code).
- randomizeEvents (2), getRandomLith and enterLith handle monolith subtypes above 7 (WoG editor maps): single player
  only.
- monstersGiveReward / doWanderingMonsterResult: the monster index is 12 bits (4096 customised wandering monsters) when
  it is inside the pool; with the direct writes of readMonsterData (0x1000 / 0xfff) this is a map format extension.

## SoD_SP state that is not an option

- `SoD_SP.ini [other] Development` (byte 0x1006666d, read by the ini loader FUN_10025d90): the fixes "in
  development". It is an ini key outside the 40 [options]; the overrides give these rows the option
  `SoD_SP.Development` (a registry row when its block comes).
- The map maker's settings (Unleashed editor), from the map or the save, reset on new game / load / leaving a game
  (oldmain +0x1aab, FUN_1000da40):
  - option locks: 40 bytes at 0x100666b0, 0 / 1 = the option forced to that value, 2 = not locked (applied over the
    ini values when the map or save is read);
  - 11 feature flags at 0x100666d8. Read by the gate hooks: 0 FindMe off, 1 cheat codes off, 2 advManager::open's call
    and the app menu commands (except 0x9ccc) off, 3 HD's tavern window hook allowed, 7 wzx_HW's rules object started
    (HD plugin API `wzx_HW`, method +0x44), 8 HD's quest log hook allowed, 10 Advanced Dialogs (Alt + right click)
    off. 4 is read by the quick-spell code; 5, 6, 9 are not read by the gate hooks (5 and 6 do not force the extended
    save).
- Per game, kept in the save: the FindMe reveal state (0..2, cycled by a button), the quick-spell panel's 10 slots.

## The naked stubs: direct jumps, not patcher hooks

SoD_SP writes some exe bytes itself (`VirtualProtect` + store, or FUN_10037020 which writes `E9 rel32`), so they are
not in patcher_x86's dump nor in `hd_sodsp_patches.csv`. All are installed whenever SoD_SP is loaded (FUN_10005b00
after its version check); the options are read at run time inside the stubs.

| Site (ENG) | Original | Stub | Option | Behaviour |
|---|---|---|---|---|
| 0x41e39e | combatManager::chooseBallistaTarget+0x8e | 0x10003f90 | FixTurretBug | the original `call 0x443ab0; fdivr qword [ebp-8]` (army::computeDefenderDamageReduction): with the option `fmul` instead of `fdivr` |
| 0x41e4da | combatManager::chooseBallistaTarget+0x1ca | 0x10003fd0 | FixTurretBug | the same |
| 0x46593e | combatManager::keepAttack+0x28e | 0x10004010 | FixTurretBug | the same on `[ebp-0x2c]` |
| 0x44aa4f | armyGroup::swap+0x1f | 0x1000f020 | FixCreaturesOverflow | the count moved through `mov di, word [..+0x1c]` / `movsx eax, di`: with the option 32 bits |
| 0x42d922 | aiArrangeArmy+0x42 | 0x1000f080 | FixCreaturesOverflow | `mov dx, word [esi+0x1c]` / `mov word [ebp-0x1c], dx`: with the option 32 bits |
| 0x42da39 | aiArrangeArmy+0x159 | 0x1000f0d0 | FixCreaturesOverflow | `movsx ecx, word [ebp-0x1c]`: with the option the dword |
| 0x42dad9 | aiArrangeArmy+0x1f9 | 0x1000f110 | FixCreaturesOverflow | the same |
| 0x4ac790 | advManager::doWhirlpool (HiHook, patcher) | 0x1000f150 | FixCreaturesOverflow | the weakest stack chosen by a 64-bit count * HP (the original 32-bit product overflows), halved |
| 0x4b37a5 | searchArray::findCombatPath+0x645 | 0x1000c790 | BerserkAI | |
| 0x422440 | combatManager::berserkAttack | 0x1000c7e0 | BerserkAI | |
| 0x40a6dd | advManager::processMapSelect+0x1ad | 0x10023680 | (map feature 10) | Advanced Dialogs |
| 0x4ec490 | mouseMessageHandler+0x120 | 0x10006230 | | |

Every stub first calls FUN_10038c60 = `game::isMultiplayer` (0x4ce950): in a multiplayer game FixTurretBug and
BerserkAI take the original instructions; the four FixCreaturesOverflow stubs jump to the hook that was at the site
before (HD.TE's LoHooks at the same four addresses, installed with `<HD+> = 1`: the stub saved its target when the
site already held `E9`) and apply the option themselves only when there was none. So FixTurretBug acts in single
player games only, and FixCreaturesOverflow's four stubs act in a multiplayer game only when no other hook held the
site (with `<HD+> = 1` HD.TE's code runs there instead). The A4 criterion runs single player.

On the HD stand (block A4) none of the seven FixTurretBug / FixCreaturesOverflow stubs is in force: the turret
stubs' `E9 rel32` are constants computed for SoD_SP's preferred base 0x10000000, which `_HD3_.dll` holds in the stand
process (the three sites keep the file's bytes), and with `<HD+> = 1` HD.TE's LoHooks sit over the four
FixCreaturesOverflow sites (HD.TE moves the whole count there whatever the option). The option runs write SoD_SP's
jumps again (`tests/difftest/hd_options.h`, `InstallSodSpStubs`). keepAttack in the regenerated exe differs from GOG's
in that one instruction only (`fdivr` / `fmul [ebp-0x2c]`, besides data addresses).

The other direct writes (`sodsp_direct_writes.csv`, 100 rows with the function and the bytes): object indexes read
as unsigned words (`movsx` -> `movzx`, 0xbf -> 0xb7: recordEraseObject, doEventWanderingMonster, dispatchEvent,
eraseObj, convertObject, getTriggerCell, calcCellExtra, the AI puzzle tile, the shroud record load / save), the map
reading limits (readBlackBoxData and readEventData 0x400: 1024 events and Pandora's boxes; readMonsterData
0x1000 / 0xfff: 4096 customised monsters), loadSignPool's count as an unsigned byte (+0x6e `movzx`), getSpecialTerrain,
doEventArena, teleportTo, appCommand, robAppBlit, NewSMapHeader::readString, the battle pcx names table, the
multiplayer windows and senders stubbed out (`ret`), the high score window, the view army / tavern / hero screen bytes
(some restored at run time by the hero screen and tavern hooks). Not followed: writes through pointers computed at run
time (the pcx table at `[0x484162]`, FUN_10002c20's `lpAddress`, FUN_10017430's two-byte patches, FUN_10036f00).
**These sites are a gap of the injection map** (it covers patcher_x86's dump only): a follow-up adds
`sodsp_direct_writes.csv` as an input of `hd_injection_map.py` (SoD_SP rows "direct write", kind by site).

## The save chunk

SoD_SP keeps its per-game data in the save in two places, both inside the game's own records (no tail):

### 1. The extended format (counts and the header version)

`DAT_1006666e` (`save:extended`) marks the game. game::save's HiHook (0x4be0b0, FUN_1001c670) decides when it is not
yet set: if the garrison pool (game +0x4e3ac, 64-byte records), the mine pool (+0x4e38c, 64 bytes) and the sign pool
(+0x4e37c, 20 bytes) all hold fewer than 256 entries, no map feature other than 5 / 6 is on and no option is locked,
the save stays in the plain format (with the SoD_SP event, below); otherwise the game becomes extended for good. In
the extended format:

- NewSMapHeader::save +0x25 (0x4c4bf5) writes the map header version as **0x1f** (31) instead of 0x1c; the readers
  take it as SoD: NewSMapHeader::read +0x109, initNewGame +0x25c, TSingleSelectionWindow::getHeader +0x29a (the
  `== 0x1c` check sets ZF), readHeroData +0x38c (the game's version field), setCurrentMap / onBeginGame (0x1f passed
  on as 0x1c), update (the list's kind 3 shown as 1). game::load +0xf9 (0x4bcb59) sets the flag again when the header
  read is 0x1f.
- The pool counts are dwords instead of bytes: saveMinePool / saveGarrisonPool +0x2d write `int32 count`
  (FUN_1001c0f0), loadMinePool / loadGarrisonPool +0x13 read it (FUN_1001c1d0) and +0x43 / +0x63 clear its sign bit;
  saveSignPool +0x37 writes a dword, loadSignPool +0x23 / +0x71 read a dword when the event's SoD_SP version is
  above 0x49c (older SoD_SP saves keep the byte, read unsigned through the direct write at +0x6e).

Our reader already reads this dialect (`SaveDialect::HdSodSp`, `SaveGameState::sodSpCounts`) but takes it from the
caller; the header version 0x1f is the marker that tells the two apart.

### 2. The SoD_SP event (a fake global timed event)

SoD_SP appends one record to the map's global timed events (`NewfullMap` events, game +0x1fbf0, 0x34-byte
TTimedEvent) before the original game::save runs (FUN_1001a760; an older SoD_SP event at the end of the list is
removed first). In the file it is the last element of the timed event list (`NewfullMap::loadTimedEventList`: a dword
count, then each event, after the quest guards and before the town events):

| Field (TTimedEvent::save) | Value |
|---|---|
| message: int16 length, bytes | the blob, base64-encoded three times (alphabet `A-Za-z0-9+/`, `=` padding, a `\n` after every 72 characters and at the end): 96 bytes -> 244 characters |
| resources: 7 x int32 (28 bytes) | the signature `fe 3c ac 8b 98 30 a8 05 9c 9a e5 10 ab 4c c9 85 73 ae b5 72` then 8 zero bytes (strncpy of a 20-character string into 28 bytes) |
| players, humans, computers: 3 bytes | 0, 0, 0 (applies to nobody, never fires) |
| first day: uint16 | 0 |
| repeat period: uint16 | 0x04a6 (1190) |

The 96-byte blob (FUN_1001b420 builds it, the bytes marked "noise" are random to vary the text):

| Offset | Size | Field |
|---|---|---|
| 0x00 | 1 | noise |
| 0x01 | 4 | SoD_SP version that wrote it (0x1229ab = 1.19.3.15; `save:version`) |
| 0x05 | 1 | noise |
| 0x06 | 4 | n1 = 40 |
| 0x0a | 40 | the option locks, each `lock + 3 * random` (read back `% 3`; 2 = not locked) |
| 0x32 | 4 | n2 = 11 |
| 0x36 | 11 | the map features, each `flag + 2 * random` (read back `& 1`) |
| 0x41 | 30 | the 10 quick-spell slots, 3 bytes each: spell, "has a target stack", then the target stack's index (combatManager +0x54cc + index * 0x548: `hexcell::getArmy` of the target) or else the target hex (read when the version is above 0x122937) |
| 0x5f | 1 | the FindMe state (read `% 3`, when the version is above 0x12299c) |

Recognised on load (NewfullMap::load +0x331 HiHook 0x4fe541, FUN_1001ae80; FUN_1001a6e0): the list is not empty and its last
event has computers = humans = 0, first day = 0, players = 0, a non-empty message, and either period 0 or period
>= 0x493 with the resources matching the signature (`_strcmpi`). The blob's sizes are checked before use; the locks
replace the matching ini options (`!= 2`), feature 7 starts wzx_HW's rules, HeroFusion sets a game flag
(`[0x660428] + 0xd40`). The event stays in the event list in memory (the game skips it: nobody's event).

Checked on the 209 test saves (`Original/games`): every one has the event (length 244, version 0x1229ab, period
0x4a6) and map header version 31; their map locks FixPrimaryOverflow to 0 and sets feature 9, which makes them
extended (dword counts), as our reader assumes.

### 3. The map's own blob (h3m)

The same encoding comes from the map: NewfullMap::readResourceData +0xbd (0x4ffbdd, FUN_1001a990, under
`readResourceData`'s `k < 4000` check) takes the guard message of a Random Resource object (type 0x4c, subtype 13,
template `AVWdwrx0.def`, the editor's marker) as the blob, decodes it, applies the locks and features, keeps it for
game::newMap (FUN_1001acd0: per-cell records `int count` x 16 bytes, hero bytes at hero +0x8f for the 156 heroes) and
clears the message. Header: offsets at +0x0b (locks block), +0x10 (features block), +0x15 (the hero block, 0x138
bytes), +0x1a (the cell records). That hook reads DisablePlague and is not a gate row (A2 / A6 own it).

### For A2 and the format-compatibility rule

- To write a save the SoD_SP stand reads back the same: keep the event (we can carry the decoded fields and re-encode;
  the noise bytes make byte-for-byte equality impossible against the image unless the random source is the same:
  FUN_1004132a is `rand` of SoD_SP's own CRT, per-thread state, not the game's) and the extended format when the stand would
  choose it.
- A plain SoD save loaded with SoD_SP and saved again gets the event appended (plain format kept while the pools are
  small and the map sets nothing).
- Saves written by our plain game (no event) load in SoD_SP as "no SoD_SP data" (version 0, nothing locked).

## Next

- A follow-up block: `sodsp_direct_writes.csv` into `hd_injection_map.py` (the 100 direct writes as map rows).
- A1 / A3 / A4 take their rows from the overrides above; A2 takes the save chunk and the map blob; B1 the battle
  queue and quick-spell hooks; `SoD_SP.Development` and the map maker's features need registry rows in
  `docs/hd-options-plan.md` section 4.

## The options dialog (FUN_10033bc0, its click handler FUN_10034e90)

Opened by F12 (scan code 0x58; Ctrl + F12: the colours) from the main menu, high score, campaign, scenario selection, hero,
game type and adventure windows and in a battle. Ours: `hd_mod.md` "SoD_SP's own option windows".

- **A click acts at once**: the handler flips the option's byte (0x10066688 + i) as the box is clicked; there is no
  OK / Cancel. After the dialog closes the map's locks are written over the bytes once more.
- **Locks**: a click on an option whose lock (0x100666b0 + i) is not 2 only shows a message.
- **No multiplayer test**, neither in the dialog nor at its callers: a client can change its own bytes in a network
  game (nothing is sent). Ours keeps the options closed there.
- **In a battle** (combatManager +0x132fc set) option 31 (AnchorBug) cannot be clicked.
- **Side effects of a click**: 22 BattleQueuePanel tells its object, 23 BattleQueueText redraws the queue in
  a battle, 29 AIMinimap reinstalls its patch, 33 NagaBank writes the bank table again (FUN_10016ea0), 37 HeroFusion
  writes the Border Gate's blocksLanding byte. Every other option is only read where it acts.
- **The ini** is written by the dialog's own button only (id 30000, after a yes / no question; FUN_10026430: all 40
  bytes, a locked option's forced value too). Without it a change lasts until the program ends, over the games played
  meanwhile. Ours does the same in this window (the Mods window writes h3_mod.ini with every change), and never
  writes a locked value.
