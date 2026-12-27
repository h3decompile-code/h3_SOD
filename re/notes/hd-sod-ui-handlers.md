# HD.SoD and HD.TE UI handlers: what each option does (research block R-UI)

Research block **HD-R-UI** (`re/tasks/hd.md`) for group B of `docs/hd-options-plan.md`. No `src/` change.
A0a (SoD_SP) and A0b (HD+, HD.TE's visit hooks, wzx_HW) covered the other modules; this note covers HD.SoD's and
HD.TE's `ui_extension` and `option_branch` injections and the HD.SoD / HD.TE `event` ones A0a / A0b did not read.

Outputs:

| File | What |
|---|---|
| `re/patchmap/injection_map.csv`, `injection_points.csv` | regenerated against master of 2026-12-16 (`our_port` / `our_file` / `port_status` refreshed: 367 status changes, mostly `ported (module)` -> `ported`; 1029 points) and again after the overrides |
| `re/patchmap/injection_overrides.csv` | section "R-UI": the rows whose kind, option or note this research changes, each with a `basis` |
| `docs/hd-options-plan.md` | 3.3 (group B) and 7 corrected |

## Verdict table (what each part is, and whether we need it)

One row per HD.SoD option or feature group (HD.TE's UI groups at the end). Injections: HD.SoD (or HD.TE) rows of
`injection_map.csv`. Ini: the key in `#default#sod.ini`; "built-in" = no ini key, HD's HdCommon default (on).
Logic = changes game state or a generated map; screen = only what is shown / input. Needed: **keep** (part of the
HD experience players expect, or logic we must match), **optional** (cosmetic; cheap, do when the block is open),
**not needed** (launcher, platform, NoCD, our own code already covers it). Only keep and optional rows get a spec
below.

| Option / group | What the player sees | Ini | Inj. | Logic / screen | Needed | Why |
|---|---|---|---|---|---|---|
| HD.UI.Ext.TownMgr bit 1 + Town.ShowAvailableCreatures + AvailableInsteadGrowth | town screen: Ctrl / Alt buy all, buy-all icon, QAM on slots, Space swaps heroes, G / B / F10, wheel, "available" counts | UI.Ext.TownMgr.AvailableInsteadGrowth; rest built-in | 4 + 2 + 2 (garrison) | **logic** | keep | the most used HD shortcuts; changes resources / armies |
| QAM (quick army management) | Shift / Ctrl / Alt splits, gather, dismiss, transfer in every army slot | UI.QuickArmyManagementMode (0 / 1) | shared helper (in TownMgr / HeroDlg / AdvMgr / SwapMgr rows) | **logic** | keep | shared prerequisite of B3 / B5 |
| HD.UI.Ext.SwapMgr | hero meeting: transfer / exchange all armies and artifacts buttons | built-in | 3 (+2 HiRezCore) | **logic** | keep | standard HD convenience |
| HD.UI.Ext.HeroDlg | hero screen: backpack window, Alt to backpack, artifact menu, wheel heroes, QAM | built-in | 2 | **logic** | keep | backpack is a visible HD feature |
| HD.UI.Ext.AdvMgr bit 1 | adventure map: dig confirmation, clickable bottom-panel army, hero / town list reorder, R / G / B / F5, wheel | built-in | 10 | **logic** (army, saved list order) | keep | list reorder is saved: needed for save parity with HD games |
| HD.UI.Ext.AdvMgr bit 2 | 8-hero / 7-town lists with bars and extra buttons | needs UI.HiRezCore | 19 | screen (HD sizes) | keep (in C1) | part of the high-resolution adventure screen |
| HD.UI.Ext.AdvMgr bit 4 (HD.TE) | hover: movement points of heroes; RMB on a map artifact shows it | built-in | 5 | screen | optional | info only |
| HD.UI.Ext.SpellBook | spell book at 800x600 with 24 spells per spread | built-in | 122 | screen | keep | very visible HD change; mostly table patches |
| HD.UI.Ext.SpellScroll | scrolls show their spell's picture | built-in | 15 | screen | optional | cosmetic |
| HD.UI.Ext.CombatOptionsDlg | combat options: main menu / load / restart buttons | built-in | 3 | **logic** (leaves battle) | keep | game flow; cheap |
| HD.UI.Ext.CombatMgr bit 1 | extra combat status line at HD size | needs UI.HiRezCore | 4 | screen (HD sizes) | keep (in C4) | HD layout |
| HD.UI.Ext.CombatMgr bit 2 (HD.TE) | Q = finish battle automatically, AskQB question, reach / shadow hover, click own stack | built-in (+ HD.Option.AskQB) | 7 | **logic** | keep | changes battle results; must match HD |
| HD.UI.CombatMgr.CursorShadowAlwaysOn | hex shadow under the cursor always on | built-in | 3 | screen | optional | cosmetic |
| HD.UI.Ext.ArtMerchantDlg (+ Fix.Crit...Backpack) | artifact merchant: wheel, extra slot, sell from it | built-in | 4 + 2 | **logic** (bit 2 sells) | keep | changes gold / artifacts |
| HD.UI.Ext.LvlUpDlg | level-up: double click picks the skill | built-in | 2 | screen | optional | small convenience |
| HD.UI.RecruitDlg.AutoSet (+ .Max) | recruit window opens with 1 or max | UI.RecruitDlg.AutoSet, .Max | 2 | screen | keep | ini option players set |
| HD.UI.Ext.TownPortalDlg | Town Portal: HD's own town list | built-in | 2 | screen | optional | the original dialog works |
| Town Portal confirmation (always on) | "teleport to <town>?" | none | 2 | screen | optional | the original has none; harmless |
| HD.UI.Ext.TextEditBox | keyboard layout in text boxes, clipboard, Ctrl+arrows | built-in | 2 | screen | keep | Russian input needs the layout part |
| HD.UI.MainMenu.ShowSysMenu | F5 / middle mouse button: system options from the main menu | built-in | 3 | screen | optional | our own settings window replaces it |
| HD.UI.MsgBox.DblClickSelect | double click selects in choice boxes | built-in | 1 | screen | optional | small convenience |
| HD.UI.MapGrid | grid lines on the map | built-in (toggled in game) | 1 | screen | optional | cosmetic |
| HD.Fix.Cosmetic | small layout / colour fixes (university, quick views, hill fort, combat sub-windows) | built-in | 37 | screen | optional | cosmetic |
| HD.Fix.Crit.MapsOver5000 | map list does not crash with > 5000 maps | built-in | 5 | screen (crash fix) | keep | our lobby must not crash either (may be free in our code) |
| HD.Fix.Crit.ScenarioMgr.MapTime | correct map date in the lobby | built-in | 2 | screen | optional | display fix |
| HD.Fix.Crit.MpNotMeTownQV | town quick view in multiplayer for others' towns | built-in | 1 | screen | keep | multiplayer fix |
| HD.Fix.KingdomOverview.MultiDwelling | dwelling counts in kingdom overview | built-in | 2 | screen | optional | display fix |
| always-on viewArmy / quest log / drawSelector / fonts | right army owner, quest log redraw, slot highlight, cham.fnt | none | ~6 | screen | optional | small fixes |
| always-on isLocalHuman / getHeroBoat guards | (crash guards) | none | 2 | logic guard | optional | original crashes there; decide with the out-of-range rule |
| always-on playRecordedEvents / newMap replay | HD's enemy-turn replay | none | 3 | logic (replay) | keep (A7 / H3) | already planned there |
| radar 144 px (always on, HiRezCore / 32 bpp) | bigger mini map | UI.HiRezCore | 4 | screen (HD sizes) | keep (in C1) | HD layout |
| HD.UI.HiRezCore, HD.Rez.*, HD.Misc.Misc, fonts, fades, VwDraw* | high resolution, 32-bit drawing, transitions | UI.HiRezCore, UI.DarkTransitions | ~1100 | screen | keep (group C) | not group B |
| HD.Option.AsyncSounds, MusicPatch | sound threading, music | ini Sound.* | 19 | host | keep (D) | not group B |
| HD.Fix.Crit.TextFilesBugs, LodNotFoundExeptionOff | text / LOD loading robustness | built-in | 4 | system | keep (D1) | our VFS |
| HD.Fix.RMG.StartingHeroInPrison, RMG.AnyUnknownErrors, ReplayTurn.AI7Days, RandHeroRandCreatures, Tavern.Rumors | RMG / replay / map start fixes | built-in | 7 | logic | keep (A7) | already planned |
| HD.Option.NoCD | no CD check | NoCD | 3 | platform | **not needed** | we have no CD check |
| HD.Fix.DiskFreeSpaceCheckOff | no disk space check | built-in | 1 | platform | **not needed** | our save code has none |
| HD.Fix.Crit.FirstStart | first start of the exe | built-in | 1 | launcher | **not needed** | our app starts on its own |
| HD.Sys.WriteToIniInsteadRegistry | settings in the ini, not the registry | built-in | 5 | platform | **not needed** | our settings file |
| HD.Fix.DefFrame.Draw.ExceptionHandlerOn | SEH around def drawing | built-in | 4 | platform | **not needed** | no-op row (C5) |
| HD.Fix.Crit.DoubleDeleteNetMsg | crash fix in net message cleanup | built-in | 1 | platform | **not needed** | our net code owns its memory |
| always-on vfs (pcx / def loaders), ddSetFullScreenStatus, CRT hooks | HD's resource and window plumbing | none | ~11 | host | **not needed** | our VFS / window |
| HD.TE ScenarioMgr: lobby RMG options | template, teams, road types, size up to 144 | UI.Ext.ScenarioMgr.Settings | 13 | **logic** (RMG) | keep | generated maps differ |
| HD.TE ScenarioMgr.Folders | folders for maps / saves in the lobby | UI.Ext.ScenarioMgr.Folders | 17 | file location | keep | ini option, default 1 |
| HD.TE TownMgr bit 2 | rename a town | built-in | 4 | **logic** (saved name) | optional | rarely used |
| HD.TE BattleSaver / TournamentSaver | auto save before battles / tournament folder | Misc.BattleSaver, Misc.TournamentSaver | 9 + 1 | a file | keep (B7) | ini options |
| HD.TE ShowTimer | network turn timer | built-in (HD+) | 16 | screen (network) | keep (B7 / E) | online games |
| HD.TE system options: SkipMapMsgs, QuickCombat check boxes | check boxes in system options | UI.AdvMgr.SkipMapMsgs | 4 | screen | keep (B0) | our settings window shows the same |

## How the handlers were read

Statically. HD_SOD.dll's two installers are plain code: HD.SoD `FUN_0103c0b0`, HD.TE `FUN_010ba530` (image base
0x01000000 in our Ghidra copy). Each installer reads the option with `FUN_01004b30("<name>")` (HdCommon's variable
table) before it installs the hooks, so the gate of every hook is in the installer; a handler that also reads a
variable at run time is noted. Patcher calls: `+0x1c` HiHook (the handler calls the original through
`(*hook+0x2c)`), `+0x68` LoHook (returns 0 to skip, the return address at context `+0x20`), `FUN_01004e00` /
`FUN_01004e20` byte / asm patches. Handlers were decompiled with `HdPlusProbe.java dec` on a private copy of the
stand's Ghidra project (`Reference/HD_Stand/ui_research/`, outside the repository; dumps `handlers_d1.c` HD.SoD,
`handlers_te.c` HD.TE). Feature names come from `_HD3_Data/Lang/#en.ini` (the texts the handlers print) and the ini
keys from `#default#sod.ini`.

Helpers used below: `FUN_01004eb0(vk)` = key held (0x10 Shift, 0x11 Ctrl, 0x12 Alt, 0xa0 LShift, 0xa2 LCtrl);
`0x4f6c00` normalDialog, result `0x7805` = Yes; window messages type 0x200 subtype 0xc LMB down, 0xd click, 0xe RMB,
type 4 mouse move, type 1/2 key down/up (DirectInput scan codes: 0x10 Q, 0x13 R, 0x22 G, 0x30 B, 0x39 Space, 0x3f F5,
0x44 F10), 0x20a wheel (HD turns it into the window's prev/next button clicks).

## The main result: game logic inside UI hooks

Most of group B is screen only. These are not, and they need the game-state path (our commands, the network message
for the action, the save) and a logic diff test, not only a screen test:

| Option | What changes game state | Why it matters |
|---|---|---|
| HD.UI.Ext.TownMgr (bit 1) | buy all available creatures (Ctrl), buy all non-upgraded (Alt), the "buy all" icon (levels 6..0); garrison / visitor slot moves with modifiers (QAM); Space swaps visiting and garrison hero; commands 10 / 11 move one creature | resources, armies, heroes; HD refuses commands 4 / 7 / 9 on another player's hero in multiplayer (the original's check is weaker) |
| HD.UI.Ext.SwapMgr | transfer / exchange all armies and artifacts (Ctrl / Shift / Alt variants, backpack only, doll only); the last stack move leaves 1 creature | armies, artifacts |
| HD.UI.Ext.HeroDlg | backpack window: Alt equips directly, Alt-click a worn slot sends it to the backpack; army slot QAM | artifacts, armies |
| HD.UI.Ext.AdvMgr (bit 1) | bottom panel army slots: QAM, swap / merge stacks; after an army change the hero's max movement (+0x49) is recomputed (0x4e5000); Alt-click in the hero list swaps the hero with the first, LShift / LCtrl / Alt move towns in the town list | army; **hero and town list order are saved** (player data), so a reordered list changes the save bytes |
| HD.UI.Ext.ArtMerchantDlg (bit 2) | an extra slot shows the hero's spell-book-slot artifact / scroll; selling it adds gold (player +0x9c) and removes the artifact | resources, artifacts |
| HD.UI.Ext.CombatOptionsDlg | three new buttons in the combat options: main menu, load, restart the map (each after a confirmation) | leaves the battle: game flow |
| HD.UI.Ext.CombatMgr (HD.TE, bit 2) | Q (when quick combat is possible): "QuickFinishBattle" -> the rest of the battle runs as auto-combat for the human side (doSpellAI skipped for that side; after 30 rounds the auto mode stops and the combat round counter +0x13d6c is set to 1); LMB on another own stack in the tactics phase sends button 0x8fc (placement "next creature") clicks until that stack is active (= N original clicks, R-LEFT); `HD.Option.AskQB`: doCombat asks "use quick combat?" for a battle with a human and turns quick combat off for that battle on No | the battle's result; the round counter write is a rule change |
| HD.UI.Ext.ScenarioMgr (HD.TE, RMG part) | the lobby's random map options grow: template choice, teams setup, road types (dirt / gravel / cobble check boxes), map size up to 144, settings remembered in `UI.Ext.ScenarioMgr.Settings`; createRoads picks the road type from the check boxes, writeMapHeader writes the team section from the teams setup | **the generated map differs**: RMG logic (block A7 / RMG tests), not UI |
| HD.UI.Ext.TownMgr (HD.TE, bit 2) | an edit field over the town name (widget 0x97) | the town's name (saved) |
| HD.UI.Ext.ScenarioMgr.Folders | save / load in sub-folders of `games`/`maps`; game::saveGame gets the folder path | where the file goes; the save format is unchanged (SavedGameHeader::save returns -1 for a folder entry) |

Everything else below is screen only (layout, hover texts, confirmation dialogs that only cancel, key shortcuts that
press existing buttons).

**QAM** (quick army management, `UI.QuickArmyManagementMode` 0 / 1, `#en.ini` QAM.HD.*): one shared helper set in
HD_SOD.dll (`FUN_010c9e40` garrison / town slots, `FUN_010ca180` hero screen slots, `FUN_010c95d0` move one creature,
`FUN_010c8a90` / `FUN_010c8af0` swap / merge) used by TownMgr, HeroDlg, AdvMgr and SwapMgr: Shift = smart
proportional split, Ctrl = split one, Alt = gather all of the type, Ctrl+Shift = one to each empty slot, Alt+Shift =
dismiss, Ctrl+Alt = transfer, Ctrl+Alt+Shift = transfer all but one. G and B (`FUN_010cab00`, `FUN_010ca980`) are
keyboard versions of the same. It is a prerequisite of B3 and B5, not part of one of them.

## Per option (HD.SoD)

Gate: the installer's condition. "logic" = changes game state (see above), "screen" = only what is shown.
Our target: `injection_map.csv` `our_port` (file). Test plan: on the HD stand with the option 0 and 1 (the
installer's reads are at start-up, so one stand run per state), B0's method (16 bpp, `HiRezCore = 0`, 800x600)
unless noted.

### Always installed (no option; "always on with the pack")

| Hook | Handler | Behaviour | Kind |
|---|---|---|---|
| 0x41d4e0 / 0x41d98b townGate (LoHooks) | 01037b20 | Town Portal: when the spell's school level is < 2 (the first hook stores the level), asks `TownPortalConfirmation %s` (the town's name); No jumps to 0x41da95 (no teleport, no mana spent) | screen (a confirmation that only cancels; the spell is not cast on No). Our HumanTurn::TownGate (play/human_turn.cpp) |
| 0x5af150 swapManager::drawSelector | 0101eda0 | while a stack is picked (0x6a3d68 != 0), outlines every slot the stack may go to (empty or same type) | screen; SwapManager::DrawSelector |
| 0x52e910 doQuestLog | 0100c240 | HD's own window 0x0100b070 in the original's place (SoD_SP's map switch 8 keeps the original); the adventure map redrawn after when called from 0x409a2d | screen; DoHdQuestLog |
| 0x4c6910 game::viewArmy | 0103be50 | with no hero given, finds the hero (or visitor) owning the army pointer; for another player's hero passes the "not own" flags (no dismiss / no split) | screen; ScreenHost::ViewArmyOf |
| 0x4baa40 isLocalHuman | 0103b9e0 | `isLocalHuman(NULL)` returns 0 (log line) instead of reading through NULL | crash guard (option_branch: the original crashes); IsLocalHuman |
| 0x4ce5c0 getHeroBoat | 010486a0 | with the "create" flag and no boat found returns a static zeroed boat object (byte +0x24 = 1) instead of NULL | crash guard; FindSummonableBoat. Open: which caller reaches it |
| 0x49d410 playRecordedEvents | 0103ba80 | replaced (the original is not called): HD's replay of the other players' moves (`FUN_0104a2a0`) | game.replay:instead (A7 / H3; A0b notes the HD+ side) |
| 0x4c02aa newMap | 0103bd00 | calls 0x49d2a0 (clears the replay records) and returns 1 | host |
| 0x401f65 / 0x471e6d | 0101ebe0 | "cham.fnt" used for the adventure / combat status bars when the font exists | screen (font) |
| 0x40a077, 0x5fccd6, 0x5fccee, 0x5fd156 | 01016290 / 01016250 / 01016270 / 010162d0 | the radar / view-world mini map scaled to 144 px; the handlers act only with `HD.UI.HiRezCore` or `HD.Option.ColorMode >= 4` | **render, C1** (moved out of the UI blocks) |

### HD.UI.Ext.SpellBook (122) -> B2

0x59c0f0 HiHook `01013c10` (spellbook ctor): the book becomes 800x600, centred (window flag `0x1c | 2` when the
screen is at least 817x617), `SpelBk2.pcx`, status bar `HD_TStat.pcx`; widgets 0xe1-0xe6, 0xea-0xec, 0xe7-0xe9 and
0x7801 moved. 45 ctor byte patches and 58 windowHandler patches: **24 spell slots per spread** (ids 0x1d5..0x1ec,
count 0x18) instead of 12, and the click ranges for them; 18 gotoPage patches (page count). Screen only: the cast goes
through the original code. Target SpellbookWindow (ui/screens/spellbook.*). Test: the page / slot / hit-area state
per click script, the spell id under each slot for heroes with 0, 12, 13, 24, 25, 70 spells; the cast result
unchanged.

### HD.UI.Ext.SpellScroll (14 + 1) -> B2

Handlers 01039c20..0103ab80: everywhere an artifact icon is drawn (hero screen doll and backpack, hero meeting,
kingdom overview, sacrifice, market, dialogs' icons `DialogIcon::Set`, `IconWidget::SetIconFrame`, the waiting
screen) a spell scroll (artifact 1 with a spell) is drawn with its spell's frame from `SpScrArt.def` (the widget's
def swapped to HD's `DAT_01116ac0`, frame = the scroll's spell id from the artifact's second dword). 0x5229ff /
0x51e21a / 0x51e241 / 0x51e452 / 0x51e476 (kingdom overview) push `def.SpScrArt` instead of `artifact.def` for scroll
slots. Screen only. Test: icon frame per slot with scrolls of several spells.

### HD.UI.Ext.TownMgr bit 1 (8) + HD.Town.ShowAvailableCreatures (2) + UI.Ext.TownMgr.AvailableInsteadGrowth -> B5

- 0x5d3640 townManager::main `0100f670`: hover texts (Town.Growth / Available / Recruit / BuyAllAvailable); on the
  creature panel: plain click opens the recruit window (when the dwelling is built), **Ctrl buys all available**,
  **Alt buys all non-upgraded** (`FUN_0100c9c0` flag 0 / 1; no confirmation with Ctrl); the "buy all" icon (frame 8):
  plain -> HD's dialog `FUN_0100e1c0`, Ctrl / Alt for levels 6..0; garrison / visitor slots with modifiers -> QAM
  `FUN_010c9e40`; keys G, B (town), F10 (`FUN_0100f5c0`), **Space swaps visiting and garrison hero** (0x5d5550,
  0x5d5620, 0x5be850: the original swap path); wheel -> buttons 0x98 / 0x99.
- 0x5c7800 `010109b0`, 0x5d0d10 `010105f0`: garrison window handler: QAM.
- 0x5d5010 GarrisonBaseWindow::doCommand `01010c60`: in a network game commands 4 / 7 / 9 are refused for another
  player's hero; commands 10 / 11 -> `FUN_010c95d0` (move one creature).
- 0x5c3fdd (tiny.fnt count on the creature panel), 0x5c5f40 setBonusDisplay: "available" instead of "growth" when
  `UI.Ext.TownMgr.AvailableInsteadGrowth` = 1.

Logic (purchases, armies, hero swap) through the original primitives. Targets TownManager::Main
(ui/screens/town_screen.cpp), GarrisonBaseWindow::* (garrison_window.cpp), TownScreenWindow::SetBonusDisplay. Test:
click scripts on the stand in both states, then **the game state compared** (resources, town / hero armies, which
hero is visiting) with the logic diff (Diff_TownBuyBuild style), plus the screen.

### HD.UI.Ext.SwapMgr (3 + 2 HiRezCore) -> B5

0x5b0100 swapManager::main `01030860` (the decompiler timed out on it; read from the asm-level calls and `#en.ini`
SwapMgr.*): TransferOne / TransferArmy / ExchangeArmy / TransferArts / ExchangeArts with Ctrl (doll only) / Shift
(backpack only), HeroL / HeroR. 0x5ae780 `010302a0` enables the new arrow buttons 0x1ae-0x1b4, 400, 0x1c2 /
0x1b8-0x1be, 0x192, 0x1c4 by ownership. 0x5b10b0 swapMons `01012bd0`: moving the last stack leaves one creature
(through `FUN_010c95d0`). Logic. Targets SwapManager::Main / SwapMons, SwapWindow::UpdateArrows
(ui/screens/hero_meeting.cpp). The two HiRezCore rows are layout (C4). Test: the meeting's armies and artifacts after
each button, both heroes own / one foreign (network).

### HD.UI.Ext.HeroDlg (2) -> B5

0x4dd540 `01012140`: own hero only; wheel = previous / next hero (0x4d / 0x4e); backpack window `FUN_01034120`
(Alt equips directly; picking puts the artifact on the cursor and removes it from the backpack); Alt-click a worn
slot -> backpack; Shift-click / Shift-RMB a slot -> the artifact menu `FUN_01010ea0`; army slots 0x44-0x4a -> QAM
`FUN_010ca180`. 0x4de980 `01033c70`: adds the `bckpck.def` button (id 8000). Logic (artifacts, army). Target
HeroScreenWindow (ui/screens/hero_screen.*).

### HD.UI.Ext.AdvMgr (15 bit 1 / bit 4, 19 bit 2 with HiRezCore) -> B3

Bit 1 (HD.SoD): 0x402e70 RMB `0101ccf0`, 0x408710 main `0101da00`, 0x4089dc `0101d850`, 0x409740 select
`0101c290`, 0x4099d0 deselect `0101bef0`, 0x40e1cc / 0x40eb47 hover `0101d330`, 0x40ebf0 processSearch `0101ac00`,
patches 0x452708 (3 NOPs) and 0x452723 (`add edi, 8`).
- Dig: asks `WantDigAsk` when the hero still has full movement (screen: a confirmation that only cancels).
- Bottom panel army slots (ids 2000-2007) clickable: QAM, swap / merge stacks (`FUN_010c8a90` / `FUN_010c8af0`),
  double click = view army; after an army change the hero's max movement is recomputed (0x4e5000). **Logic.**
- Hero list: Alt-click swaps the hero with the first; town list: LShift / LCtrl move up / down, Alt swaps with the
  first. **Logic** (the order is the player's hero / town list, saved).
- Keys: R toggles `HD.DimDoor.ShowRect`; G, B (QAM); F5 / Shift-RMB -> `FUN_0101b490` (map grid, replay buttons);
  wheel over the town list scrolls; RMB on the lists = quick views.
Bit 2 (needs HiRezCore): 8-hero / 7-town lists with mobility / mana bars and the buttons iam_view, iam_turn (replay),
iam_puz, iam_dig, iam008 (quit to menu after a confirmation): only at HD sizes -> **C1**.
Bit 4 (HD.TE): 0x40e1cc / 0x40eb47 hover over the hero list -> `MovementPoints2` (current / max) in the status bar;
0x408955 RMB on the hero list -> `MovementPoints1` box; 0x413720 quickInfo / 0x40b158 setRolloverText: an artifact on
the map (object type 5) in a visible cell shows its picture and name (`%s (%s)`). Screen.
Targets: adv_manager.cpp (ProcessSelect / ProcessDeSelect / main), ui/advmap/adv_hover.cpp, adv_window.*. Test:
the hover strings; for the army / list part the player's hero and town lists and armies compared after the clicks,
and a save written after a reorder equal to the stand's.

### HD.UI.Ext.CombatOptionsDlg (3) -> B1

0x46df00 `01020870`: buttons somain / soload / sorstrt (load disabled in a network game, restart disabled when the
map file is missing); 0x46f300 `01020d10`: confirmation, then `FUN_01020cb0(0x66 / 0x6c / 0x6b)` (main menu / load /
restart); 0x1f7 quits through 0x4f3d20; 0x4f0506 oldmain LoHook `01021870` keeps the registers for the restart.
Game flow (leaves the battle). Targets CombatOptionsWindow (ui/combat/combat_options.cpp), StartEvents
(play/next_player.cpp).

### HD.UI.Ext.CombatMgr bit 1 (3, HiRezCore) -> C4

0x471d20 the combat window at HD size and an extra status line (`hd_tstat.pcx`, 0x318 wide, y = 600); 0x4729d0
combatMessage writes into it. HD sizes only.

### HD.UI.Ext.TextEditBox -> B6

Bit 1 0x4ec7c0 `01038e20`: characters through the keyboard layout (ToAscii). Bit 2 0x5bb500 `01021bd0`: clipboard
Ctrl+V / Shift+Ins paste, Ctrl+C / Ctrl+Ins copy, Ctrl+Backspace, Ctrl+Left / Right. Screen.

### Smaller HD.SoD options

| Option | Hooks / behaviour | Kind / block |
|---|---|---|
| HD.UI.Ext.LvlUpDlg | 0x4f8f10 adds widget 7000; 0x4f9e10 `010387c0`: double click (< 300 ms) on a skill choice 0x7da-0x7dd = choose + OK; LMB / RMB on 0x7d1 -> 0x4e1a70 (hero info) | screen, B5 |
| HD.UI.RecruitDlg.AutoSet (+ .Max) | 0x5502a0 `01038d30`: on open the count = max (`AutoSet.Max` = 1) or 1; 0x550d40 `01038b20`: keeps the count after a purchase / creature switch, refreshes the town | screen (the purchase is the player's), B5 |
| HD.UI.MainMenu.ShowSysMenu | 0x4fbda0, 0x4d5b50, 0x456fd0 `01039080`: the middle button's release (message 0x309, 0x208) or F5 opens the system options from the main menu / game type menu / campaign choice, five buttons removed (block B6) | screen, B6 |
| HD.UI.MsgBox.DblClickSelect | 0x4f6c00 `0101b330`: for dialog styles 7 / 10 a double click selects | screen, B6 |
| HD.UI.MapGrid | 0x40f509 `01037ce0`: 32 px grid lines when `HD.DrawMapGrid` != 0 | screen, B0 |
| HD.UI.Ext.TownPortalDlg | 0x41d6db, 0x5d88a0 `01037a30`: HD's own town list dialog (`FUN_01036ce0`) instead of the original's; the chosen town goes into the original's return | screen, B3 |
| HD.UI.Ext.ArtMerchantDlg | bit 1 0x5ee360 `01035ce0`: wheel; bit 2 0x5e5b30 `010356e0` the extra slot 0x466 / 0x467, 0x5ee360 `01035d50` **sells from it (gold +, artifact removed)**, 0x5ec280 `01035a20`, vtable slot 0x643ac4 `01036430`; + Fix.Crit.ArtMerchantDlg.Backpack 0x5e5b30 `010356b0` | logic (bit 2), B5 |
| HD.Fix.Cosmetic (33 + 4) | patches 0x402f00 / 0x402f49, 0x46b2ce..0x46b918 (combat sub-window layout values), `hd_cbar.pcx`, `hd_copla.pcx`, 0x5cec51, 0x5d52cf (13 NOPs), 0x57b521 / 5cb / 675; hooks University player colour (0x5ef8d0), quick town view layout (0x530cb0), quick views +5 px with `HD_QVBK.pcx` (0x530600 / 0x52efb0), hill fort colours (0x4e76b0), quick creature window colours (0x52fdd3) | screen; B1 (combat part), B5 (rest) |
| HD.Fix.Crit.MapsOver5000 | 0x582e3b / 0x583053 `010365d0`, 0x582ee1 / 0x582efd `010365f0`, 0x582ff1 `01036640`: the lobby's header array grows (`FUN_01049500`, element 0x118) | crash fix, B4 |
| HD.Fix.Crit.ScenarioMgr.MapTime | 0x5844a9 `01037df0` (map time from the lobby's +0x1034 / +0x1044), 0x58447f `01037e30` | screen, B4 |
| HD.Fix.Crit.MpNotMeTownQV | 0x5d4659 `EB 5B` | screen, B5 |
| HD.Fix.KingdomOverview.MultiDwelling | 0x520da0 (3 bytes), 0x520dc6 `01038df0`: dwellings (object type 0x14) counted with +0x50 | screen, B5 |
| HD.Fix.RMG.StartingHeroInPrison | `01034790` picks the prison hero excluding heroes chosen in the lobby (`DAT_011167e8`, filled by `01034870` per player, rebuilt by `010348c0`) | RMG logic, A7 (already) |
| HD.Fix.Crit.ReplayTurn.AI7DaysExpireLose | `01037c60`: the replay records 0x49a3c0 / 0x49b1c0 / 0x49b460 skipped for players >= 8 | A7 (already) |
| HD.Fix.Crit.RMG.AnyUnknownErrors | `01039290`: SEH around generateRandomMap | A7 (already) |

## Per option (HD.TE)

| Option | Hooks / behaviour | Kind / block |
|---|---|---|
| HD.UI.Ext.CombatMgr (bit 2, 7 + BattleSaver row) | 0x473a00 combatManager::main `010b3e70`: Ctrl / Shift held = show the hovered enemy's reach (`FUN_010b3cb0`, drawn by 0x4939d3 drawBackground `010b3a00`); LMB on another own stack (not a war machine 0x91-0x96) sends button 0x8fc clicks until it is active (R-LEFT: 0x8fc is the tactics-phase "next creature" button and the loop runs only in the tactics phase: equal to N original clicks, no rule change); Q = "QuickFinishBattle" (when quick combat is possible); 0x4ad160 doCombat `010b3580`: with `HD.Option.AskQB` asks per battle and clears quick combat for it on No; 0x422f20 doSpellAI `010b3430`: skipped for the human side while finishing; 0x475c20 checkWin `010b4f20`: after round 30 of an auto-finish the mode stops and the round counter (+0x13d6c) is set to 1; 0x4786b0 processNextAction `010b3c20`: a flag off during the action; 0x493f10 updateMouseGrid `010b4570` (replaced: two-hex creatures' hover shadow) and 0x474330 checkSetMouseDirection `010b4a40` (attack target hexes) | **logic** (Q, AskQB, checkWin, doSpellAI) + screen (hover); B1 with a logic diff (Diff_CombatAutoResolve style) |
| HD.UI.Ext.ScenarioMgr (13 + HD+ row) | lobby ctor 0x579ce0 `010bda90`: RMG template choice (`RmgTTBk.pcx`, "Template"), "TeamsSetup", "RoadType" (dirt / gravel / cobble `ChkBlue.def`); 0x57d4a0 `010b1d00`: the RMG options from `UI.Ext.ScenarioMgr.Settings` (map size up to 0x90 = 144); 0x54878b createRoads `010c4400`: the road type from the check boxes; 0x54a8b3 writeMapHeader `010b1720`: writes 8 + the 8 team bytes, skips to 0x54aa19; lobby update / toggle / hide / right-select / ally flags / net message hooks | **RMG logic** (roads, teams, size) + lobby screen; RMG part to A7 / the RMG tests, the rest B4 |
| HD.UI.Ext.ScenarioMgr.Folders (17) | `_chdir` 0x619aa0 `010b6990`, getHeaders 0x582fea / 0x582ffa (`FM_Dir.m` / `FM_Dir.s` folder lists, `<HD3FMDir>\` entries), setMapHeaders, update, sortMaps, setFilter, highlightFile, setCurrentMap, drawBasicMapInfo, `type_text_scroller::setText` 0x5baa90 (hides `<HD3FMDir>\`); saveGame 0x418261 / game::saveGame 0x4bece1 (the save goes into the current folder), SavedGameHeader::save 0x4bc290 (-1 for a folder entry), loadGame 0x4bf05d patch | file location only; the save bytes are the original's; B4 |
| HD.Misc.TournamentSaver | in the lobby ctor: with a tournament game (param 2) saves go to `.\games\<name>` | file location, B7 |
| HD.Misc.BattleSaver (9) | moveHero 0x47ff00 `010881e0`, doCombat 0x4ad160 `010887e0`, dimensionDoor / doEvent / doAdvCommand LoHooks: before a battle `game::saveGame("BATTLE")` (or `BATTLE_non_continuable`); TGzFile ctor / dtor | a file; B7 |
| HD.UI.ShowTimer (15 + 1) | the CTurnDuration hooks, popupPlayerTurnInfo, poll remote, the waiting screen: shows the network turn timer (`HD+.TimerWaitOk`) | screen (network), B7 |
| HD.UI.Ext.TownMgr (bit 2) | 0x5c38d0 `010bfc70`: an edit field (widget 0x1b59, 127 chars) over the town name; 0x5d3640 `010bfdf0`, 0x5d382f / 0x5d590d `010bfc20` redraw it | **logic** (the town name, saved), B5 |
| HD.UI.AdvMgr.SkipMapMsgs (system options) | 0x5b1aa0 / 0x5b3450 `010b3200` / `010b3260`: the check box, written to the ini; 0x4f6c00 `010b3080` (A0b part 2) | screen, B0 |
| HD.QuickCombat (system options) | 0x5b1aa0 `01099ff0`, 0x5b3450 `0109a050`: a "quick combat" check box (button 0xed) written to the ini | the option itself (B1 strip / settings) |

## Plan corrections (applied to `docs/hd-options-plan.md`)

1. **B3 and B5 carry logic.** The army / artifact / purchase / list-order actions need the game-state path and logic
   diff tests (state after a click script compared with the stand's, a save after a reorder compared byte for byte),
   and in multiplayer they must go through our net commands (the handlers call the original primitives; whether
   those send the network messages for every shortcut is open, see below; the ownership checks HD adds must be
   kept). B5 grows from L to L+ (3 parts: town; hero
   and meeting; market and overview).
2. **QAM is a shared prerequisite** (`UI.QuickArmyManagementMode`): one helper module used by B3 and B5, first part
   of B5 (or its own S block before both).
3. **B1 holds HD.TE's quick-finish battle** (Q, AskQB, checkWin's round reset, doSpellAI skip): a combat rule change
   with a logic diff, not only a screen test. The round counter write is the one place where HD changes a battle
   value directly.
4. **B4's RMG options are RMG logic**: template choice, teams, road types and the 144 size change the generated map;
   that part goes with A7 / the RMG tests (Diff_Rmg* in both states), the lobby screen stays in B4.
5. **HD-size-only parts move to group C**: AdvMgr bit 2 (lists, buttons) -> C1; CombatMgr bit 1 -> C4; SwapMgr's 2
   HiRezCore rows -> C4; the four always-on radar hooks -> C1 (render).
6. **B2 is smaller than its count**: 122 SpellBook injections are one ctor + table patches for 24 slots (M, not L);
   SpellScroll is a sprite swap in 11 places (S).
7. B0 keeps MapGrid + SkipMapMsgs; HD.SoD's always-on Town Portal confirmation and the dig confirmation go to B3.

## Open

- **Closed by R-LEFT** (`hd-logic-specs.md` section 9): FUN_01029b90 is screen only (the meeting window's widgets);
  FUN_01030860 changes armies / artifacts only through the original primitives and ends every such action with
  010304e0 (updates + sendHeroUpdate 0x5aff80), gated by its own canModHero copy (01030590); HeroL / HeroR make that
  hero current (player +4, saved) and close. Button 0x8fc is the tactics-phase "next creature" button: the loop runs
  only in the tactics phase and equals N clicks of the original's button. getHeroBoat's parameter is `occupied`, not
  "create": the dummy is reached only by a hero whose boat flag has no boat (crafted map / save). Network: town and
  adventure shortcuts are turn-local (the turn's save transfer carries them); the meeting's live trade sends the
  original's CHeroUpdateMsg after every HD action.
- writeMapHeader 0x54a8b3 skips 0x54a8b3..0x54aa19: confirm against our `Generator::WriteMapHeader` that the skipped
  part is only the team section (else RMG output changes more).
