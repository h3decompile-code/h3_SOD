# HD.TE's visit hooks and wzx_HW's rules (block A0b, part 2)

Block A0b of `docs/hd-options-plan.md`, part 2. Part 1 (HD+ handlers, the save tail, the RNG) is
`hd-plus-handlers.md`. No `src/` change.

Outputs:

| File | What |
|---|---|
| `re/patchmap/injection_overrides.csv` | section "A0b part 2": 100 HD.TE rows (the 99 always-on visit hooks + startLocalPlayerTurn) and 189 wzx_HW rows (every wzx_HW injection), each with a `basis` |
| `re/patchmap/injection_map.csv`, `injection_points.csv` | regenerated (`hd_injection_map.py`: unknown kind 0, unknown option 0) |
| `tools/scripts/ghidra/HdPlusProbe.java` | `strings` takes an optional regex (used for HW_SOD.dll's strings) |

## Summary

- **HD.TE's 99 visit hooks are not the turn timer.** They are `HD.UI.AdvMgr.SkipMapMsgs` (the system options'
  "Show object messages" check box, HD's default 1): 94 HiHooks on the `NormalDialog` (0x4f6c00) call inside each
  visit, three LoHooks that skip a yes/no question, two code patches that remember a spell / skill id for the text.
  The handlers read the variable at run time; the hooks are installed always (HD.TE's installer `FUN_010ba530`, no
  condition), which is why the injection map saw them as "always". **None changes game state**: with the variable
  set, the message goes to the adventure status bar for 7 s instead of a modal box (the box only had OK), and the
  three skipped questions open a window the player can still close. They belong to block B0, not B7.
- **wzx_HW's rules are gated by HW_SOD.dll's own flags**, whose bit mask is `mod.HWrules.InGameFeatures`. All flags
  are 0 at start (bss). They are set **in the ordinary lobby too**, not only in a HeroesWorld online game: the
  "HW Rules" dialog (button 6999 of the scenario selection window, offered in single player) sets the HW-rules flag,
  and picking a random map template whose name starts with `_mir`, `mir`, `mt` or `h<digit>` sets the mirror flag.
  A map made with SoD_SP's map editor features can also start them (A0a: map feature 7). The flags are saved in
  wzx_HW's save chunk and restored on load.
- **Yes, some wzx_HW changes act with every flag 0** (`InGameFeatures = 0`), i.e. in every game with `<HD+> = 1`:
  the two monolith switch bytes (AI path search and the exit pools), the Dimension Door refusal fix, Town Gate's z
  term, fog revealed at once in four places, the starting hero for AI players (the same as HD+'s patch), the Quick
  Combat option set to 1 on every load, the save chunk (4106 bytes) and the save header version check (older
  saves refused). List below. So these are part of `rules.hdPlus` (risk 8 of the plan), not of E2.

## How the handlers were tied

As part 1: the stand at Idle priority with a PID watchdog (`H3_HD_DIR` = a scratch copy of
`Reference/HD_Stand/game_logic` with `<HD+> = 1`, filter `NoSuchTest`, `H3_HD_HOOKS=<file>`, `H3_HD_JUMPS=1`), then
`hd_hook_handlers.py`: 1333 hook objects; HD.TE's 192 hooks and wzx_HW's 210 got a handler. HD.TE's installer and
wzx_HW's are not encrypted, so the static code confirms every address and handler: HD.TE `FUN_010ba530` (HD_SOD.dll),
wzx_HW `Start` (`0x10006cc0`) and the install functions it calls (`FUN_10005eb0`, `FUN_10002ce0`, `FUN_1001b130`,
`FUN_10029660`, `FUN_10021070`, `FUN_10029240`, `FUN_10006bd0`, `FUN_10006c50`). The two HD.TE code patches
(0x4a52b9, 0x4a7d0e) have no handler in the scan (they are `FUN_01004e20` "mov dword [var], esi" patches, found
statically). Handlers were decompiled on copies of `Reference/HD_Stand/ghidra` (HD_SOD.dll at 0x01000000, HW_SOD.dll
at 0x10000000) and `re/ghidra` (the ENG exe, for the hooked code), with `HdPlusProbe.java` (`dec`, `asm`, `refs`,
`reach` with the HW flag bytes as markers, `strings` with a regex).

## HD.TE: the visit hooks

| Hooks | Handler (HD_SOD) | What, with `SkipMapMsgs` != 0 | With 0 |
|---|---|---|---|
| 94 HiHooks on the `CALL NormalDialog` of the visits (artifact, campfire, idol, cover of darkness, creature bank, defense tower, dragon utopia, flotsam x4, fountains, garden, lean-to, library, magic spring / well, mercenary camp, mine, mystical garden, oasis, power school, prison, pyramid, rally flag, sea chest, skeleton, shrine x3, siren, spell scroll, stables, temple, training grounds, tree of knowledge, wagon, warrior tomb, water wheel, watering hole, windmill, witch hut, undead lair, seer hut, dispatchEvent x18, doCombat) | +0xb2870 | no box: `FUN_010b1fe0` puts the text on the adventure status bar (advManager +0x398 = 6, +0x39c = now + 7000 ms, the icon in +0x3a0 / +0x3a4, 0x415d40); some sites build their own line (warrior tomb's artifact, shrine / witch hut's first text line, spell scroll, pyramid, magic well / spring points); unknown sites call the original box with the last two arguments -1 / -770 | the original box |
| LoHook 0x4a17b7 (doEventCreatureGenerator) | +0xb1ea0 | skips the "recruit?" question of the 1- and 4-creature dwellings (to 0x4a1917); a dwelling whose creatures join free and are present keeps it | original |
| LoHook 0x4a42e9 (doEventRefugeeCamp) | +0xb1fa0 | skips the "recruit?" question (to 0x4a4370) | original |
| LoHook 0x4aa2b4 (dispatchEvent, war machine factory, text 157) | +0xb1f60 | skips the "visit?" question (to 0x4aa2f5) | original |
| Code patches 0x4a52b9 (shrine), 0x4a7d0e (witch hut) | (installer) | store the spell / skill id (ESI) in HD variables 0x01119d58 / 0x01119d50 for the status line | no effect |

The installer also creates (not applied) a HiHook on 0x4f6c00 itself (+0xb3080) and hooks the system options window
(0x5b1aa0, 0x5b3450; the check box text at 0x5b2dd5, "Show object messages"). `settings-ui.md` calls the option "Skip
repeated map messages": it is every hooked visit message, first visits included (the label is to fix in the R block).

Game state: unchanged in both states. The skipped questions only lead to a window (recruit, war machine factory)
that changes nothing until the player buys; the AI never takes these paths. Besides the status bar the handlers
only call 0x50d7b0 (the mouse manager) with 1. For B0 the test is UI: the status-bar text and the
absence of the box, the visit's results compared as usual.

The 100th always-on HD.TE adventure hook, startLocalPlayerTurn 0x419ea8 (+0x9a5c0), runs after the original: in a
network game that is not a hot seat it autosaves "TURN_BEGIN" (or "TURN_BEGIN_non_continuable") and flags the save
for HD+'s chess clock. A file only (group E).

## wzx_HW: the flags

`mod.HWrules.InGameFeatures` is not read by any rule: it is the bit mask HW_SOD.dll builds from its flag bytes
(`FUN_10001530` / `FUN_1001b300`) and sets as the HD variable, and decodes back on load (`FUN_100016f0`). `Start` sets
it to 0. The rules test the bytes:

| Flag | Mask bit | Set by | Gates |
|---|---|---|---|
| fc0 `DAT_10048fc0` | 0 | the HW Rules dialog (`FUN_1001f030`, button 6999 of TSingleSelectionWindow, offered when not in a network game or as the host; bit 0x40000000 of the dialog's result), the network lobby; the newMap HiHook clears it when newMap's fourth argument is set | the HW rules: town structures refused (Castle / Conflux 0x15, 0x28, 0x25, 0x2a, 0x2b), creatures 0x3f, 0x77, 0x79, 0x83 not recruited / upgraded, neutral stacks never join or sell out, necromancy (always skeletons, part of the factor skipped), "can't enter here", combat first-round button refusals, Dimension Door / Town Gate limits, hero level-up skills, new-turn rule |
| fc1 `DAT_10048fc1` | 1 | `textWidget::setText` HiHook (+0x24f60): the template name widget 0x1b5a of the lobby shows a name starting with `_mir`, `mir`, `mt` or `h` + digit | the mirror template: the RMG generates half a map and mirrors it (31 RMG hooks), mirrored creature banks / monsters / monoliths, weekly / monthly growth, towns, heroes, combat terrain |
| fc3 `DAT_10048fc3` | 2 | the lobby (`FUN_1002b160`, `FUN_1002b680`, `FUN_1002bba0`) | starting hero, experience cap, RMG prison heroes |
| fc4 `DAT_10048fc4` | 6, 7 (value 1..3) | the lobby (`FUN_1001f6a0`, `FUN_10029090`, `FUN_1001b2c0`) | one-way monoliths both ways (dispatchEvent, getRandomLithExit, enterLith, the RMG's monolith pairs) |
| fc2, fc8, fc9, fca | 3, 4, 5, 8 | the lobby | lobby, hero faces and the town screen only |

`reach` (depth 3, markers = the flag bytes) on all 194 wzx_HW handlers, then the first test of each handler read by
hand: every rule handler tests its flag first and, when it is 0, calls the original unchanged or returns to the
original code (`injection_overrides.csv` gives the flag per row). The handlers that test no flag are the next
section.

## wzx_HW: what acts with every flag 0 (`<HD+> = 1`)

| Injection | What | Kind |
|---|---|---|
| 0x4c1f8b (byte) | game::randomizeEvents' switch: type 43 (one-way entrance) takes type 44's case: the entrances join `lith_exits[subtype]` (saved pools) and get the pool index as `extraInfo`. getRandomLithExit still wants type 44 cells, but it also counts HERO cells of the pool: a foreign hero standing on an entrance can now be the destination | rule |
| 0x56b270 (byte) | searchArray::enter_trigger's switch: type 44 (exit) takes type 43's case: the AI path search (search types >= `const_AI_enemy_search`) seeds every exit of the colour from an exit, as if it were an entrance, and refuses landing on it. Visiting an exit still does nothing with fc4 = 0, so the AI can plan a teleport that does not happen | AI rule |
| 0x41d3a4 / 0x41d4c3 (LoHooks) | Dimension Door to a refused cell (wrong terrain): the hook 0x41d40d (applied only on that path, removed at the end) jumps over the movement and mana cost and the cast count (the original charges them) | rule fix |
| 0x41d8eb / 0x41d901 (LoHooks) | Town Gate's nearest town (basic / novice): + 3 x \|dz\| on the squared distance (the original has no z term) | rule |
| 0x4a3d9a (prison), 0x4d7c4b (hero::placeInMap), 0x4e259b (hero::giveSS, Scouting), 0x4e2c70 (hero::equipArtifact, Speculum / Spyglass) | game::setVisibility around the hero at once (the original reveals on the next move) | fog of war (saved) |
| 0x4c9e03 (LoHook) | createTownHeroes jumps over the isHuman test: the lobby's starting hero applies to AI players too. HD+'s data patch NOPs the same 8 bytes: one effect, both installed with `<HD+> = 1` | rule (already HD+'s) |
| 0x4bca60 (HiHook) | game::load: `[0x6987cc]` (g_config.m_quickCombat, the System Options' Quick Combat) = 1 before the original (`MOV dword ptr [0x006987cc],0x1`), then the HW flags from the chunk. Every load turns Quick Combat on; whether HD resets it later was not checked in a game | setting |
| 0x4bc538 (byte) + 0x4bc55a (LoHook) | SavedGameHeader::load: the version limit 0x2a becomes 0x2d; the LoHook accepts 0x2a, and 0x2d followed by a dword 1..2 (read as 0x2a: HW's saves); **every other version fails the load**, the original's 0x10-0x12 and 0x19-0x29 included | compatibility |
| 0x4be0b0 (HiHook), 0x4beb40 / 0x4bd880 (LoHooks) | the save chunk (below) | save format |
| 0x54a49f (LoHook) | writeMapHeader: EAX = [[EBP-0x10]] x 4 before the read of the 0x68277c table (the original uses [EBP+8]): another entry of the RMG header text table. Not checked what text | RMG text |
| 0x475b19 | the combat log's "next round" line gets " {(N)}" | UI |
| 0x418167, 0x5776e0 | hot seat: a message after an autosave | UI |
| 0x51ff00, 0x52dda0, 0x5bb500 | kingdom overview / quest log item state, the numeric keypad in text boxes | UI |
| 0x405160, 0x4c7ca0 (perDay), 0x538294 | no-op wrappers (perDay's "income rule" the plan guessed is not there) | none |
| 0x4ee010, 0x4c02c2, 0x4a7ea0 (+0x4f30), 0x54c50c, 0x4bfb30 (+0x29da0) | bookkeeping: file name, HW per-game tables, the visited monolith, the RMG seed; the lobby's per-player gold bonus (0 unless HW's lobby set it) added to the gold after newMap | HW state |
| the 48 lobby / network rows | scenario selection, hero faces, chat, the HW Rules dialog, the template name | UI (E2) |

### The save chunk (game::save LoHook 0x4beb40, game::load LoHook 0x4bd880)

Written at game::save's success exit, i.e. **right after the original's last byte and before HD+'s tail** (HD+'s
HiHook writes after the original returns). This corrects part 1's "HD+'s bytes come right after the original's":
with `<HD+> = 1` the order is original | wzx_HW chunk | HD+ tail.

| Bytes | Block (registration order, `FUN_10020710`) |
|---|---|
| 4 | N = 11 (the reader masks the top byte) |
| 8 | `DAT_10048050` |
| 8 | `DAT_10048058` |
| 32 | `DAT_10048f94`: per-player HW flags |
| 4 | `DAT_10048f90`: InGameFeatures |
| 4 | `DAT_10048fb4` (monolith masks) |
| 4 | `DAT_10048fb4` again (registered twice; `DAT_10048fb8` is not saved) |
| 4 | `DAT_10048fbc` |
| 2 | `DAT_10048fcb` = 0x30, `DAT_10048fcc` |
| 192 | `DAT_100477e0` |
| 3840 | `DAT_10048090`: 0x30 x 80-bit tables (newMap's `FUN_10029440`) |
| 4 | `DAT_10048fd5`: the RMG seed |

4106 bytes in all, written whatever the flags. The reader first zeroes every block, then reads N and N blocks; a
short read (no chunk: a save of the original or of HD without HD+) leaves them 0; N is not checked against the 11
registered blocks (a foreign tail with a large N indexes past the list).

**For the X block:** a save written with `rules.hdPlus` must carry this chunk byte for byte before HD+'s tail, and
a save of ours with `<HD+> = 1` semantics must not put anything between the original's end and it.

## Open

- In a game on the stand (not done here, static reading only): whether HD resets the Quick Combat option after
  wzx_HW's load hook; the RMG header text 0x54a49f changes; the AI's monolith paths with 0x56b270.
- The meanings of fc2, fc8, fc9, fca and of the HW blocks 1, 2, 5-9 are lobby / HW state; for E2.
- The plan's registry: `rules.hwRules` (= InGameFeatures) is a lobby rule group, reachable offline; the ungated
  list above goes under `rules.hdPlus`.
