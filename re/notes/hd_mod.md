# HD Mod and SoD_SP: injections, options, the HD stand

The scouting block for the HD Mod / SoD_SP mod (decision 2026-10-26: their behaviour becomes our mod with
options, each option diff-tested in both states against the original exe with HD loaded; the rendering is our own,
sound and video are not cloned). Inputs: the patcher dump of a running game (`re/patchmap/hd_sodsp_patches.csv`,
2951 injections at ENG HD addresses) and copies of the HD/SoD_SP DLLs outside `Original\` (never versioned).

## Files

| File | What |
|---|---|
| `re/patchmap/hd_injections.csv` | one row per injection: ENG address, kind, patcher instance (module), the function it lands in (ENG, GOG, RUS entry, offset), name, homm3-decomp unit, subsystem, **option**, condition, installing DLL, handler, ported / diff-tested marks |
| `re/patchmap/hd_functions.csv` | one row per hooked function (793): all modules, kinds and options touching it, ported / tested, whether a HiHook replaces it at the entry |
| `re/patchmap/hd_options.csv` | one row per option (117): injections, functions, ported functions, modules, subsystems, the named functions |
| `re/patchmap/hd_option_map.csv` | the install sites found in the plugins' code: address, instance, DLL, installer function, patcher method, handler, the setting condition as written in the code, the condition inherited from callers |
| `re/patchmap/sodsp_handler_options.csv` | SoD_SP's hook handlers and the [options] each reads at run time |
| `re/patchmap/stand_installs.csv`, `tools/scripts/hd_stand_installs.py` | the run-time install conditions: the stand run once per setting variant, which injections each leaves out (`hd-injection-map.md` "Unknowns") |
| `re/patchmap/injection_map.csv`, `injection_points.csv` | each injection's home in our code, its kind (option branch, modifier, event, UI, render, ...) and the variation points: `re/notes/hd-injection-map.md`, `tools/scripts/hd_injection_map.py` |
| `tools/scripts/hd_patch_functions.py` | builds the first three (needs the two maps) |
| `tools/scripts/hd_dll_options.py` | builds `hd_option_map.csv` from the plugins' pseudocode |
| `tools/scripts/hd_sodsp_options.py` | builds `sodsp_handler_options.csv` (SoD_SP.dll's option name table + handlers' pseudocode) |
| `tools/scripts/ghidra/ExportDllExeRefs.java` | per DLL function: the exe addresses in its instructions and the strings it references |
| `tests/difftest/hd_stand.*`, `hd_main.cpp`, `hd_diff_*.cpp` | the HD stand `h3_hdstand` and its diff tests |
| `src/h3/mod/options.h` | the mod's options (group A: "Group A: the options done") |
| `src/h3/mod/sodsp_movement.*` | SoD_SP's movement records (hero +0x1b1/+0x1b9) and the options that read them |
| `tests/difftest/hd_options.h` | the stand's option switches: SoD_SP's bytes, the ported options and their injections |

Regenerating (paths of the DLL copies are arguments, never in the repository):
1. Copy the game's HD files (`*.dll`, `_HD3_Data\`) to a folder outside `Original\` (here `Reference\HD_Stand\game`,
   git-ignored).
2. Import the DLLs into a Ghidra project of their own (not `re\ghidra`) with `ExportDllExeRefs.java <out dir>` as a
   post-script; decompile every function that holds an injection address (`DecompileFunction.java <addrs> <out.c> 900`;
   the HD_SOD.dll installer is 49 KB of code and needs the long timeout) into `<dir>\<dll>.<n>.c`.
3. `python -I tools/scripts/hd_dll_options.py <repo> <dir>`; decompile the SoD_SP handlers listed in the map's handler
   column, `python -I tools/scripts/hd_sodsp_options.py <repo> <SoD_SP.dll> <handlers.c>`;
   `python -I tools/scripts/hd_patch_functions.py <repo>`.

## How the options were tied to the injections

The plugins install everything through patcher_x86 (`PatcherInstance` vtable: +0 WriteByte, +4 WriteWord, +8 WriteDword,
+0x10 WriteHexPatch, +0x18 WriteLoHook, +0x1c WriteHiHook, ...), each group under a condition on a setting read just
before from HD's shared variables (`HdCommon_Get("HD.UI.Ext.CombatMgr")`), e.g. in HD_SOD.dll:

    puVar2 = (uint *)FUN_01004b30("HD.UI.Ext.CombatMgr");
    if ((*puVar2 & 2) != 0) {
      (**(code **)(*DAT_01119bbc + 0x1c))(DAT_01119bbc,0x493f10,1,1,1,FUN_010b4570);

`hd_dll_options.py` follows the block structure of the pseudocode (the condition stack, the variables holding a
setting, the patcher instance each call goes to, installers called under a condition) and writes each install site
with its condition. Result: **2624 of 2951 injections have an install site** of the same instance; **1555 are tied to a
named setting**, 600 are installed unconditionally, 469 under a condition that is not a setting (exe version flags,
"is the pack loaded"), 327 have no install site in the static code (below).

SoD_SP is different: it installs all its hooks unconditionally and checks its 40 `[options]` inside the handlers (bytes
at its image +0x66688 + index, names in a pointer table at +0x5abb0, the ini loader 0x10025d90). 97 of its 227
handlers read an option directly; `hd_sodsp_options.py` lists which.

Not found statically: HD.True32 (175 injections) and 146 of HD+'s — their install code holds no exe addresses
(generated or table-driven; the dwords appear nowhere in the DLLs' files). **Tied at run time (2026-11-27)**: the
stand run once per setting variant (`tools/scripts/hd_stand_installs.py`, `stand_installs.csv`) shows HD.True32
installed only with `<Graphics.Mode>` 4 or 5 and HD+ only with `<HD+> = 1` (wzx_HW and 58 of HD.TE's hooks too);
`hd-injection-map.md` "Unknowns" has the details. The text below keeps the earlier plan for reference: The stand's patcher dump has them all with
their instance; the next step is to read each patch's handler through patcher_x86's API (`Patcher::GetFirstPatchAt`,
`HiHook::GetDefaultFunc`/the bridge) in the stand and attribute it to the module that holds the handler.

## Numbers

2951 injections land in 793 functions of the exe (166 more in .rdata/.data tables, 4 in other DLLs' code).
**470 of the 793 functions are already ported** in `src/h3` (their ENG, RUS or GOG entry appears in our address
comments; 27 more are ambiguous), 236 are named in the diff tests.

| Module (patcher instance) | Injections | Functions | Ported | Setting | Always | Other condition | Not found |
|---|---|---|---|---|---|---|---|
| HD.SoD | 1429 | 416 | 217 | 1329 | 98 | 2 | 0 |
| SoD_SP | 269 | 187 | 134 | 112 | 0 | 154 | 3 |
| HD+ | 225 | 135 | 84 | 12 | 51 | 16 | 146 |
| HD.TE | 224 | 133 | 78 | 82 | 142 | 0 | 0 |
| wzx_HW (HW_SOD.dll, online lobby) | 211 | 108 | 67 | 3 | 187 | 21 | 0 |
| HD.Pack.SuperRus (MegaPack_Rus SUPER_RUS.DLL) | 179 | 11 | 3 | 0 | 0 | 178 | 1 |
| HD.True32 | 176 | 62 | 36 | 1 | 0 | 0 | 175 |
| H3.LodTable (SoD_SP pack) | 102 | 18 | 12 | 0 | 102 | 0 | 0 |
| HD (_HD3_.dll) | 96 | 8 | 2 | 1 | 0 | 94 | 1 |
| HD.MCR, HD.scx2, HD.Af, H3.TextColor, HD.Suits, H3.CombatAnimation, ExchangeHeroesCastle | 40 | 28 | 17 | 15 | 20 | 4 | 1 |

By subsystem (injections / functions / ported functions): adventure 729/208/178, ui-screens 645/111/25,
combat 321/76/34, town 173/60/51, data tables 169, startup 167/33/7, game 147/60/47, graphics 133/76/31,
ui-core 129/35/33, resources 127/29/24, rmg 56/23/20, network 45/26/0, campaign 34/10/1, adventure-ai 20/10/8,
sound-video 17/15/2, combat-ai 12/8/8.

## The option catalogue

Grouped by what our mod has to do. Counts: injections / functions / of them ported. The values are from
`_HD3_Data\Settings\sod.ini` (missing keys take `#default#sod.ini`) and `SoD_SP.ini`.

### A. Game logic — diff-tested 1:1 in both states (the first targets)

Status after the two group A blocks (2026-10-30): "Group A: the options done" below lists what is ported, how each
is tested, and what is left with the reason ("Group A, part 2").

SoD_SP `[options]` (run-time bytes; the reference install's value in brackets):
- FixPrimaryOverflow [0] 24/15/15 (seer rewards, Arena, Library, Garden, School of War... clamps primary skills at
  127); FixResourcesOverflow [1] 5/5/5 (hero::giveResource, game::perDay, giveTimeEventReward, marketplace) — **done:
  `h3::mod::Options::sodsp.fixResourcesOverflow`, diff-tested on the HD stand**; FixCreaturesOverflow [1],
  FixTurretBug [1] (handlers not tied yet: read through helpers).
- DisablePlague [1] 3/3/3, DisableDoubleGrowth [1] 1/1/1, DisableWeeklyGrowth [1] 1/1/1 (game::perMonth/perWeek,
  NewfullMap::load).
- MovementBugs [1] 6/6/6, AdmiralBugFix [0] 2/2/2, HeroFusion [0] 21/13/11, Hireable [1] 2/2/2, Vanish [1] 1/1/1,
  CreaturesSplit [1] 2/1/1, EventBug [1] 2/1/0, NagaBank [0] 1/1/1, OriginalRNG [1] 8/3/3, CombatObstacles [1] 3/2/2.
- Combat: Earthquake [1] 1/1/1, CloneBug [1] 2/1/0, AnchorBug [1] 3/2/1, EnchantersFix [0] 2/1/1,
  AIMagicMirror [1] 2/1/1; AI: AICheats [1] 4/4/4, BerserkAI [1] 2/1/1, QCoverflow [1] 4/4/4, AINecromancy [1] 2/1/1,
  FastBattleBugs [1] 2/2/2, AIMinimap [1] 2/2/1.
- 154 more SoD_SP injections are installed under its install-time gate only (fixes without an option, or reading an
  option through a helper): to be tied one handler at a time.

HD's gameplay fixes (`HD.Fix.*`, default 1): Crit.Tavern.Rumors (game::setCannedRumour), Crit.RandHeroRandCreatures
(hero::initialize), Crit.ReplayTurn.AI7DaysExpireLose, Crit.MapsOver5000, Crit.RMG.AnyUnknownErrors,
RMG.StartingHeroInPrison (3/3/2), KingdomOverview.MultiDwelling, Crit.ArtMerchantDlg.Backpack, Crit.MpNotMeTownQV,
Crit.DoubleDeleteNetMsg, Crit.TextFilesBugs (GetText/GetSpreadsheet), LodNotFoundExeptionOff, DiskFreeSpaceCheckOff,
Crit.FirstStart, Crit.ScenarioMgr.MapTime; `HD.Fix.Cosmetic` 37/13/5 (combat and town screen details).
HD+ (ini `<HD+> = 1`, HD variable **`HD+.On`**: every HD+ injection is installed only with it — and all of wzx_HW
and 58 of HD.TE's; the stand, 2026-11-27): quick-combat and replay rules, the timers; 225 injections. Its run-time
settings `<HD+.Settings>` (14 fields, the reference install's `0, 0, 0, 0, 0, 1, 0, 60000, 60000, 0, 0, 0, 1, 0`) install nothing:
the handlers read them; three are mirrored in HD's variables: field 0 = `HD+.Option2`, field 6 = `HD+.TimerWaitOk`,
field 11 = `HD+.PvP`; also `HD+.ReplayableQB` (1), `HD.UI.ReplayOwnTurn` (1), `HD.QuickCombat` (`<HD.QuickCombat>`, 1:
installs nothing either), `HD.Option.AskQB` (0 with HD+, 1 without). Which handler reads which field: to tie.
HD.TE (tournament extensions): 224, mostly the turn timer, chat and hot-seat flow; 58 need `<HD+> = 1` (the timer
`HD.UI.ShowTimer` 16, the battle saver 7, 30 of the "always" ones), the 99 hooks in the object visits are installed
without HD+ too (purpose to confirm per handler).
HD.Af (6, always: adventure-map window, net handlers, combat main, playRecordedEvents), HD.Suits (2, always:
advManager::main, the hero screen; `HD.UI.Suits`), H3.CombatAnimation's loadArmies hook (besides TurboAnimation),
ExchangeHeroesCastle's town-screen hook.
`HD.Misc.BattleSaver` [1] (save before each battle), `HD.Misc.TournamentSaver` [0], `HD.Misc.RenameRandMap`,
`HD.UI.Tavern.InviteHero` [1], `HD.UI.RecruitDlg.AutoSet` [1], ExchangeHeroesCastle (pack; heroSwap in towns).

### B. UI extensions — behaviour of our screens (tested as screen logic, not pixels)

`HD.UI.Ext.SpellBook` 122/3/2, `.AdvMgr` 34/27/20 (bits 1, 2, 4), `.ScenarioMgr` 31/25/5 (+`.Folders` 17),
`.CombatMgr` 17/12/6, `.SpellScroll` 17/13/9, `.TownMgr` 10/7/7 (+`Town.ShowAvailableCreatures`,
`UI.Ext.TownMgr.AvailableInsteadGrowth` [1]), `.ArtMerchantDlg` 6/3/2, `.SwapMgr` 5/4/2, `.CombatOptionsDlg`,
`.TownPortalDlg`, `.HeroDlg`, `.LvlUpDlg`, `.TextEditBox`; `HD.UI.ShowTimer` 18/17/4, `HD.UI.MapGrid`,
`HD.UI.MsgBox.DblClickSelect`, `HD.UI.MainMenu.ShowSysMenu`, `HD.UI.CombatMgr.CursorShadowAlwaysOn`,
`HD.UI.AdvMgr.SkipMapMsgs` [1], `UI.QuickArmyManagementMode` [0]; SoD_SP's QuickSpellPanel, BattleQueuePanel,
BattleQueueText, SpellDetails, ResourcesFormat, CombatRMBTextbox, CombatCoordinates, AdventureCoordinates,
ShowHitPoints, ShowMoveSequence, RealKills, TurboAnimation (H3.CombatAnimation) and the H3.TextColor colours.

### C. High resolution and the picture — our own renderer as a mod (not cloned)

`HD.UI.HiRezCore` [1] **1030 injections / 313 functions / 161 ported**: every window's layout moved for
`Graphics.Resolution` (the reference install: 1707x1067); plus `HD.Rez.X/Y`-dependent layouts (town screens, 64 injections) and
`HD.UI.HiRezCore.DlgExtraFlags`. HD.True32 (176, 32-bit colour: the whole 2D pipeline, `hd_true32_functions.csv`;
installed only with **`<Graphics.Mode>` 4 or 5** = HD variable `HD.Option.ColorMode`, `HD.BPP` 32; modes 0-3 run at
16 bpp; 6 and 7 are not valid), HD.MCR (scaling filters, threads; only with `<Graphics.Mode> = 5`), HD.scx2 (system
cursors), `HD.Misc.Misc` 27 (sprite drawing), `HD.Fix.DefFrame.Draw.ExceptionHandlerOn` (an SEH guard in four
sprite-drawing functions: not needed by our drawing, a no-op option), `HD.Fix.Font.HighlightedText` (4) and
`HD.Fix.Font.NegativeShift` (2) (font drawing fixes), H3.TextColor's hooks (fonts; one inside another DLL), HD's
`Graphics.*`, `UI.DarkTransitions`, `UI.ClipCursor` (these and `Graphics.SystemCursors`, `Graphics.Threads`,
`Sys.CPU.ReduceUsage` change no installed injection: read at run time). The *logic* inside HiRezCore's hooks (which window gets which
coordinates, hit testing) matters for input: our UI must reproduce the hit areas at a given resolution; the pixels
are ours.

### D. System and resources

H3.LodTable 102 (SoD_SP: the LOD table grown beyond 8 archives; the resource manager), HD.SoD's resource loaders
(packs `_HD3_Data\Packs\*`, `Common`; 98 unconditional injections in ResourceManager::Get*/Open), `HD.Option.NoCD`,
`HD.Sys.WriteToIniInsteadRegistry` (settings in ini instead of the registry), `HD.Option.AsyncSounds`
(18: sound, not cloned — our sound mod), `HD.Option.MusicPatch`, `Sound.NewerLibraries` (probably the ini name of
`HD.Option.NewSoundLibs`, which hooks soundManager::open — not checked), HD.Pack.SuperRus (179, the
Russian MegaPack's text and layout fixes: our Russian build), HD (`_HD3_.dll`: 85 data-table patches by exe version).

### E. Network and online

wzx_HW (211, HeroesWorld online lobby with simultaneous turns; loaded only with `<HD+> = 1`: none of its injections
is installed without it; among them two bytes of switch tables that make one-way monoliths work both ways for the
path search and the exit pools - `hd-injection-map.md` "Unknowns"), the network parts of HD.TE and HD+ (45 injections
in 26 network functions, none ported). Last.

## The HD stand (`h3_hdstand`)

Runs: the stand loads `<copy>\_HD3_Data\Heroes3.exe` (the exe HD regenerates) at 0x400000 with `ref::LoadReference`,
then starts HD Mod in the same process as the game would start it, and runs the HD diff tests:

1. Safety first: user32's MessageBox* entries are patched to log and answer the first button; ws2_32 `connect`,
   WinINet, urlmon and ShellExecute fail (SoD_SP's update check is also off in the copy's SoD_SP.ini).
2. `_HD3_.dll`'s DllMain (0x10076d50) starts HD only if the exe's two `_HD3_` IAT slots 0x63a3c4 and 0x63a3c8 hold the
   same function (as the Windows loader leaves them): the stand binds them from a mapping of the DLL that runs no code
   (`DONT_RESOLVE_DLL_REFERENCES`) before the real load.
3. Before that, the stand loads patcher_x86 and puts its own stub on WinMain 0x4f80c0 (patcher hooks chain, so HD's
   later WinMain hook calls the stub as the original: the game does not run).
4. DllMain patches the exe entry 0x61a884 to a bridge that calls HD's start-up (`_HD3_` 0x100765b0: folders from the
   current directory, settings, the exe version flags, the module loaders) and hooks WinMain with HD's main start
   (0x10075140: HD_SOD.dll's `Start`, the packs and plugins, all the patches). The stand calls the start-up itself and
   then WinMain.
5. The compatibility pack comes from `<name>` on the command line (HD3_Launcher passes it); the stand returns
   `Heroes3.exe <#sod_en>` from GetCommandLineA (`H3_HD_COMPAT` overrides): `#sod_en` autodetects SoD 3.2 by the
   entry RVA 0x21a884 and selects `sod.ini`.

Result: 17 instances, **2891 of the 2951 patches of the real game** are in place (checked by re-reading the dump through
patcher_x86's SaveDump, `H3_HD_DUMP=<path>`). Missing: 57 data patches of `HD` and 3 hooks of HD+ that HD writes later
in the game; 3 SoD_SP hooks on a system DLL sit at that DLL's address in this process. The first option test,
`HdSodSp_FixResourcesOverflow_GiveResource`, flips SoD_SP's option byte and `h3::mod` together over 10000 random cases
(single player, remote, hot seat): theirs and ours agree; the option changed the result in 650 of them.

Running (watchdog as for every diff test; the stand needs nothing of `Original\` but reading):

    set H3_HD_DIR=<copy of the game folder with HD>
    set H3_ORIGINAL_DIR=<game folder>        (read only; the ref image's data paths)
    build\Release\tests\h3_hdstand.exe [filter]

Not in ctest (it needs the copy; HD's patches change the image for the whole process). Limits: one process = one set
of HD settings (the ini of the copy is read once at start-up); SoD_SP options are run-time bytes and can be flipped per
case, HD's install-time settings need one run per setting state (two copies of the Settings folder, or two runs with a
switched `sod.ini`). HD's handlers that touch the window, DirectDraw or sound are not exercised by logic tests.

## Group A: the options done (2026-10-30)

### How an option is tested: the patch modes and option runs

The image with every HD/SoD_SP injection in place cannot be compared with our code until every injection on the way
is ported (newMap alone meets dozens: HD's text fixes, HD+'s RNG, SoD_SP's...). So the stand records, after HD has
started, the file's bytes and HD's bytes of every injection of `re/patchmap/hd_injections.csv`
(`hd::SnapshotPatches`; several patches at one address: the longest) and switches between them:
`hd::UseOriginal(keep)` writes the original's bytes everywhere but at the `keep` injections (HD's bytes there),
`hd::UseHd()` puts everything back, `hd::OriginalWith` does it for a scope. Stay as HD made them: H3.LodTable's
patches (they move the LOD table the stand fills: `ref::SetRefLodArray`), the import address table (HD's API hooks
through it; the file holds unbound thunks there), data HD changed without the patcher and objects HD's start-up
created (the resource cache: the DEF reference counts are not compared on the stand, `nmtest::g_ignoreDefRefs`).

`h3_hdstand` links every diff test of `h3_difftest`. `H3_HD_OPTIONS=<name>=<0|1>,...[,mp=1]` runs them (give their
filter; the default filter is `Hd`, the stand's own tests) with the image as the original but the injections the mod
ports for the listed options (`hdopt::PortedSodSpOptions`, `PortedHdOptions`) and those of SoD_SP's fixes without an
option the mod has (`hdopt::LoadedInjections`); SoD_SP's option bytes set as listed (the others 0, OriginalRNG 1: the
game's own rand(), not HD+'s), ours the same with `Options::SodSp::loaded`; HD's install-time settings are on when
their injections are kept and off when undone (one run per state, no second settings copy needed); `mp=1` is the hot
seat on both sides (`mod::Multiplayer()`, game::isMultiplayer). `h3::mod::Changes()` counts what each option changed;
the stand prints the counts after a run, to show the option was exercised. Where the ordinary generators never reach
an option's case, they draw such values on the HD stand only (`#ifdef H3_HD_STAND`: primary skills near 127 in
Diff_ObjectVisits with `H3_HD_SKILL_BIAS`, the town owners in hero_stand.h, random creature codes in Diff_NewMapHeroes' setups); the GOG
run's streams are unchanged.

The logic runs use a copy of the HD folder without MegaPack_Rus (`Reference/HD_Stand/game_logic`, its sod.ini's
`<Packs>` = ExchangeHeroesCastle, SoD_SP): the pack replaces the game's text tables (ARTRAITS, HCTRAITS, ...) with its
own and our side reads Original's LODs (group D).

Running (watchdog as always; `opts` empty runs the stand's own tests):

    set H3_HD_DIR=<...>\Reference\HD_Stand\game_logic
    set H3_HD_OPTIONS=FixPrimaryOverflow=1,Vanish=1
    build\Release\tests\h3_hdstand.exe "Diff_ObjectVisits|Diff_HeroState"

### Done (each diff-tested in both states; the changed counts are from the runs)

| Option | Injections ported | Where | Test |
|---|---|---|---|
| SoD_SP DisablePlague, DisableDoubleGrowth | 0x4c8c1e | perMonth's Range(1, 10): `mod::MonthRoll` | HdSodSp_Growth_PerWeekPerMonth (H3_FULL: 398 maps, 1592 weeks, 333 months, single player and hot seat); Diff_NewWeek_UserMaps |
| SoD_SP DisableWeeklyGrowth | 0x4c848e | perWeek's Range(1, 4): `mod::WeekRoll` | the same |
| SoD_SP loaded: monster growth | 0x4c8872 | perWeek's wandering monsters: `SodSpGrowMonster` (always on with the pack) | the same (13290 monsters grew otherwise) |
| SoD_SP Hireable (+ its single-player fix) | 0x4d7bf0, 0x4a3d14 | hero::placeInMap, the prison: `mod::MarkHeroHired` | HdSodSp_Hireable_NewMapPlaceHero; Diff_ObjectVisits |
| SoD_SP FixResourcesOverflow | 0x4e38a6 of 5 | hero::giveResource (`game::GiveResource`, every visit through `adv::GiveResource`) | HdSodSp_FixResourcesOverflow_GiveResource; Diff_ObjectVisits, Diff_HeroSkills |
| SoD_SP FixPrimaryOverflow | 17 of 24 | the primary-skill visitors, Arena, Library, the schools, Scholar, Pandora/events, seer huts, applySpecialBuildingEffect, equipArtifact: `mod::AddPrimary` | Diff_ObjectVisits, Diff_HeroState_* (35 changed) |
| SoD_SP MovementBugs | 0x4e4d40 of 6 | getMobility's lighthouses: `mod::LighthouseCounts` | Diff_HeroState_* (13457 changed) |
| SoD_SP Vanish | 0x4ac5f5 | combatMonsterEvent's survivors: `mod::VanishCountsAll` | Diff_ObjectVisits |
| SoD_SP Earthquake | 0x465656 | damageWall: `mod::EarthquakeKeepsStack` | the combat tests (21 changed) |
| SoD_SP EnchantersFix | 0x447da5, 0x447e53 | castEnchanterSpell's target test (combat/next_army.cpp) | the combat loop, AI and auto-combat tests (351 changed) |
| SoD_SP FixCreaturesOverflow (A4) | 0x4ac790 + SoD_SP's 4 direct stubs | armyGroup::swap and aiArrangeArmy's 16-bit counts: `mod::CreatureCount16`; doWhirlpool's 64-bit weakest stack: `mod::WhirlpoolWide` | HdSodSp_FixCreaturesOverflow_Swap (1959 of 5000), Diff_AiArrangeArmyForCombat (38), Diff_ObjectVisits_Crafted (4); the stubs written by the run (`hdopt::InstallSodSpStubs`) |
| SoD_SP FixTurretBug (A4) | SoD_SP's 3 direct stubs | keepAttack and chooseBallistaTarget: `mod::TowerReducedDamage`, a product in both states (the GOG exe already multiplies; the stub makes HD's regenerated exe do it) | Diff_CombatAttack_Attacks, Diff_CombatLoop: with 1 the image's tower shots come closer (Diff_CombatLoop passes, 21 -> 18 failures), see `docs/status.md` |
| HD.Fix.Crit.RandHeroRandCreatures | 0x4d91c0 | hero::initialize(setup)'s army (map/newmap_heroes.cpp) | Diff_NewMapHeroes_* (1056 changed) |
| SoD_SP AnchorBug (A1) | 0x465e70, 0x4941fe, 0x494523 | setupAndLoadObstacles' HiHook: 40 shapes move the bit 0x01 from the anchor to a cell (`AnchorBugMove`, combat/battle_start.cpp; `mod::AnchorMoveOf`, the handler's jump table read from the DLL); drawFrame's two inlined obstacle draws shift such an obstacle back to the anchor's place (`DrawObstacleAt`, ui/combat/combat_screen.cpp) | Diff_CombatStart (341 changed; the same 9 arrow-tower siege cases fail in both states); the drawing half: no stand test reaches it (the combat screen tests are GOG-only) |
| SoD_SP AIMagicMirror (A1) | SoD_SP's link of castSpell's HiHook chain 0x5a0140 | a computer hero's single-target spell at an enemy under Magic Mirror turned by the mirror's roll with SoD_SP's own rand (`mod::AiMagicMirrorRoll`) onto a TPickANumber stack of its side (`AiMagicMirror`, combat/cast_spell.cpp); HD_SOD's / HD.TE's links of the chain stay the original | the combat runs (2 changed); the stand installs SoD_SP's link alone (`hdopt::InstallSodSpCastSpellLink`) and seeds both rands from the game generator (`mod::SodSpRandFollowsGame`) |
| SoD_SP.ini Development (A1, doVictory only) | 0x476e12 (loaded) | the "one creature kept" pass skips clones and summoned stacks (combat/battle_end.cpp) | the combat runs (527 changed) |
| SoD_SP loaded: combat fixes (A1) | 0x43a2c0, 0x446bcd, 0x464df1, 0x476143, 0x47617b, 0x5a365d, 0x5a36a5, 0x5a37b9 (+ 0x463606, 0x475c51: SoD_SP's own state only) | Clone not considered without a free slot (ai_enchant.cpp); newTurn in the wait phase without regeneration (next_army.cpp, turn.cpp); getCommand: no path for a First Aid Tent, View Army on an own stack (human.cpp); Force Field's cells shown, as the attacker's in single player (ui/combat/combat_manager.cpp) | the combat runs (Clone 154, wait newTurn 104, own stack 5, tent 1); Force Field's cells: the combat UI is not on the stand |

### Group A, part 2 (2026-10-30, round `hd-options-a2`)

Each diff-tested in both states on the HD stand (option runs of the ordinary diff tests; where a test already fails on
the stand without options — see "The stand's own failures" below — the criterion is that both states fail the same
cases). The counts are what `h3::mod::Changes()` printed for the option.

| Option | Injections ported | Where | Test (changed) |
|---|---|---|---|
| FixPrimaryOverflow: checkLevel | 0x4dab67 + newMap's 0x4bfcf7 | hero::checkLevel's level-up skill: `mod::LevelUpPrimary`; off inside processOnMapHeroes (SoD_SP's flag bit 1, `mod::ProcessingMapHeroesScope` around the call in map/newmap.cpp) | Diff_ObjectVisits with H3_HD_SKILL_BIAS, Diff_NewMap_UserMaps (6489) |
| FixPrimaryOverflow: initNonVisualVars | 0x463976, 0x4639a4, 0x4639d2, 0x4639fc, 0x463a2f, 0x463a64 | the defender's town bonuses (combat/battle_start.cpp): `mod::SkipTownCombatBonus`; the Fortress' +2 attack and +2 defense test the *other* skill (SoD_SP's slip, ported) | Diff_CombatStart with H3_HD_SKILL_BIAS (5) |
| FixResourcesOverflow: perDay | 0x4c7ead | the income loop (adv/new_day.cpp): `mod::AddIncome` (the handler's helper 0x10039060: a positive resource wrapped by a positive income is 2^31-1, turned negative by a negative one is 0) | Diff_NewMap_UserMaps' nine days (326; resources near 2^31 drawn on the HD stand) |
| FixResourcesOverflow: time events | 0x4cd43e | play/next_player.cpp's GiveTimeEventReward: `mod::AddResource` | Diff_E2E_NewMapDays (no event met such resources) |
| FixResourcesOverflow: market | 0x5ed47b, 0x5ee360 | town/market.cpp: the trade window's inverted purchase (`AddResource`), the sell window (`mod::FixSoldResource`, only when g_localGamePos is the current player: `MarketWorld::localGamePos`) | Diff_TownMarket with H3_HD_RES_BIAS (the sell window: see below) |
| MovementBugs: Summon Boat onto an event | 0x4b2855 | the pathfinder's boat step (adv/pathfinder.cpp): `mod::NoBoatSummonOnEvent` | Diff_Pathfinder_* (8) |
| MovementBugs: seer's luck reward | 0x573ed2 | TSeerReward::getValue's case 4 (adv/ai_event.cpp): luckIncreaseValue instead of the fall-through (`mod::SeerLuckRewardFixed`) | Diff_AiValueOfEvent |
| MovementBugs: Angel Wings | 0x480158 | advManager::moveHero's next step cost (adv/adv_step.cpp): fly level 3 (`mod::AngelWingsFlyNext`; HeroFusion's half of the condition is not ported) | Diff_AiMove* |
| MovementBugs: unowned heroes, deallocate | 0x4c7196, 0x4da26b | SoD_SP's movement records (below) | Diff_E2E_NewMapDays, Diff_Ownership |
| AdmiralBugFix | 0x4a0cfb, 0x49e334 | boarding and landing with the Admiral's Hat (adv/object_visit_moves.cpp): the share by the records (`mod::AdmiralShare`) | Diff_ObjectVisits (not met: no hero with the hat boarded) |
| AINecromancy | 0x426ee0, 0x426fe4 | aiQuickCombat's doAftermath (combat/auto_combat.cpp): the loser's adjustArmy after the rest (`mod::AiNecromancyLoserLast`) | Diff_CombatAutoResolve, Diff_ObjectVisits, Diff_AiMove* (87) |
| FastBattleBugs | 0x425ad9, 0x4265af | type_monster_data::castEnchantment's mass copy (total = value * number) and doGeneralMelee (a side valued 0 or below loses) — only the out-of-line doGeneralMelee (simulateCombat's call 0x426dd6); chooseMelee inlines its own copy | the same (647116 / 836) |
| AICheats | 0x42b146, 0x43020e, 0x4b2991, 0x56b344 | the amplifier's value counts Death Knights (adv/ai_end_turn.cpp); aiAttemptMove's fly step without Fly but with Water Walk (adv/ai_move.cpp); the pathfinder's fly-or-water-walk choice by the one spell the hero has; no Town Portal from cursed ground (adv/pathfinder.cpp) | Diff_Ai*, Diff_Pathfinder_* (5 / 0 / 40998 / 22) |
| NagaBank | 0x47a460 | the bank table after crbanks.txt (game/adventure_data.cpp): the Naga Bank's gems become sulfur — the game's table already has sulfur, so nothing changes with the game's data | Diff_CreatureBanks, Diff_ObjectVisits |
| HD.Fix.Crit.Tavern.Rumors | 0x4ccc40 | game::setCannedRumour (map/newmap_tail.cpp): the text of the rumour marked used (the original copies the one at the random number's index; HD_SOD 0x01048290, found with the jump scan): `Options::Hd::fixTavernRumours` | Diff_NewMap_UserMaps, Diff_NewMapTail_* (1474) |

Final check: one option run with all of part 2's options at 1 and one at 0 (with H3_HD_SKILL_BIAS and H3_HD_RES_BIAS) over
Diff_Ai*, Diff_Pathfinder*, Diff_Combat*, Diff_ObjectVisits, Diff_NewMap*, Diff_Town*, Diff_HeroState*,
Diff_E2E_NewMapDays, Diff_Ownership, Diff_CreatureBanks: 110 passed, 7 failed in each, the same failing cases (the
stand's own: the arrow towers in four combat tests, Diff_AiArtifactEffects, one Diff_AiMoveVisits case, the sell
window with large resources). GOG sampled suite: 292 passed, 0 failed, 4 skipped; h3_unit 16 passed, 3 skipped.

#### SoD_SP's movement records (`h3/mod/sodsp_movement.*`)

With the pack loaded SoD_SP keeps the hero's land and sea maxima in the unused second dwords of the catapult's and the
spellbook's artifact slots (hero +0x1b1, +0x1b9; ours `bodyArtifacts[16].extra`, `[17].extra`), so they are saved
with the game. Written whatever the options by: hero::initialize(setup) 0x4d91c5, game::nextPlayer's three refills
(the player's heroes 0x4c70b0, its tavern heroes 0x4c7103, its towns' garrison heroes 0x4c717b) and its sweep of every
hero without an owner 0x4c7196, the stables (doEventStables 0x4a5d32, the Castle's 0x5bddde: a hero in a boat gets the
bonus to its points but no more to its maximum). The sea record is getMobility(sea) plus, on land without the
Admiral's Hat, the Sea Captain's Hat's bonus and with the Necklace of Ocean Guidance the necklace's too (SoD_SP's
formula, ported as written). Read by AdmiralBugFix and MovementBugs (the unowned heroes' movement, hero::deallocate in
a boat: land * movement / sea, a division the handler does not guard). These seven injections are among
`hdopt::LoadedInjections` (kept in every option run, as `Options::SodSp::loaded` is on our side).

#### Left, with the reason

- QCoverflow (0x44a950 armyGroup::getAIValue, 0x42443b, 0x426390, 0x4274d4): getAIValue's ~35 callers are inlined sums
  in ~15 files of `adv/`, `combat/`, `ui/` (and some sums that are not getAIValue look the same): a shared
  `ArmyAiValue` helper, call site by call site against homm3-decomp's callers, is a refactor of its own. The other
  three hooks are in the quick battle (type_AI_combat_data): ready to port with it.
- BerserkAI (0x4b352f): SoD_SP's handler only decides whether HD+'s LoHook at the same address runs (it skips to the
  instruction the original reaches anyway); HD+'s handler is not tied.
- CloneBug (0x5a70c1): with the option SoD_SP calls the original target directly, past HD+'s HiHook at the same call
  site; with it off HD+'s handler runs (not tied) — an option-0 run would need HD+'s behaviour.
- (done in A1, see the table above) AIMagicMirror (combatManager::castSpell HiHooks of HD_SOD and SoD_SP, a chain with HD.TE), AnchorBug
  (setupAndLoadObstacles 0x465e70 and two drawFrame hooks: obstacles and drawing): combat hooks in HD's chains, next.
- AIMinimap (game::showHeroesLogo 0x4ca440 skipped for the computer's turn; WinMain's setting): the screen only.
- EventBug (advManager::handleMapEvent, not ported), HeroFusion (21 injections across moves, visits, newMap, the saves:
  SoD_SP's own hero merging), DisablePlague's and HeroFusion's save chunk (NewfullMap::load 0x4fe541).
- FixTurretBug and FixCreaturesOverflow: no hook handler reads them; they sit in naked code stubs of SoD_SP
  (FixTurretBug: +0x3f90/+0x3fd0/+0x4010, an FMUL or FDIVR around the call 0x443ab0; FixCreaturesOverflow:
  +0xf020/+0xf080/+0xf0d0/+0xf110/+0xf150, a 32-bit count read instead of a 16-bit one). The stand's jump scan
  (`H3_HD_JUMPS=1`) follows each injection through its patcher bridge to the handler's module; these stubs are not among
  the targets it resolves (710 bridges end in patcher_x86's own dispatch): next, read the handler each patcher_x86
  hook object stores.
- OriginalRNG, CreaturesSplit, CombatObstacles: they choose between the original and HD+'s replacements; HD+'s
  handlers are still to tie (the jump scan resolves 148 HD_SOD.dll and 45 HD_TC2.dll targets). The outermost
  HiHooks on Range 0x50c7c0 and rand 0x61842c are SoD_SP's (+0xa1d0, +0xa5c0), which chain to HD+'s; the
  doCombat/battle-start hooks of these options end in patcher_x86's dispatch (+0xf080) in the scan.
- HD.Fix.RMG.StartingHeroInPrison (HD_SOD 0x01034790 replaces type_random_map_generator::selectPrisonHero: a random
  hero neither used nor one of the players' starting heroes; 0x010348c0 fills that list in generateToFile from what
  the lobby's 0x01034870 recorded per player): the generator's tests would need the lobby's record modelled (HD's
  static array, zero at start-up: hero 0 then counts as chosen).
- HD.Fix.*: as before (Crit.TextFilesBugs with the resources, the generator's two, the
  UI and network ones).
- The market's sell window (0x5ee360) is ported but every sale differs on the stand with any option (the window's
  `selected` after a sale): an HD change outside the patcher's injections not found yet (`H3_HD_IMAGE_DIFFS=2` lists
  what differs from the file; the trade window passes).

#### The stand's own failures (without any option)

Diff_CombatStart and the other combat tests: the arrow towers' shots (the ENG image, as before). Diff_AiArtifactEffects
(artifact 2's effect objects: HD's start-up), Diff_AiDoAi (one map), Diff_AiMoveHero and Diff_AiMoveVisits (one case
each). Fixed in this block: the three efficiency tables' first entry HD sets at start-up (0x678344, 0x678370,
0x67839c, outside the patcher) is undone with the injections now — Diff_TownMarket, Diff_AiValueOfEvent and
Diff_AiPlayerReserveDemand pass on the stand.

#### The stand's new switches

`H3_HD_IMAGE_DIFFS=1` (2: the data sections too) lists the image's bytes that differ from the file after the patch
mode; `H3_HD_JUMPS=1` prints each injection's handler module and offset; `H3_HD_RES_BIAS` draws resources near 2^31
in the AI/town stand (as `H3_HD_SKILL_BIAS` draws primary skills near 127, now also in the combat stand).

### Found on the way (not HD's)

- The ENG image itself (h3_difftest --eng, no HD) fails Diff_CombatAttack_Attacks and Diff_CombatLoop (the arrow
  towers' rangeAttack: type 149); the GOG run passes. To look at with the ENG/GOG differences.
- Diff_ObjectVisits read g_currentPlayer at its GOG address in the Hill Fort record (fixed: every ENG run failed on
  the Hill Fort).
- HD's crash reporter ("That should not have happened...", Send report / Not send report) once showed on the reference
  desktop from a faulting stand run (2026-10-30). The stand now (`hd::InstallSafetyHooks`, before HD loads): user32's
  DialogBox*/CreateDialog* and comctl32's TaskDialog* refused (logged); the process's unhandled-exception filter is
  the stand's (prints, ends the process) and SetUnhandledExceptionFilter is refused to everyone else (HD calls it
  twice at start-up); AddVectoredExceptionHandler accepts only the stand's own handlers (ntdll's
  RtlAddVectoredExceptionHandler through a trampoline: kernel32's export is forwarded there); CreateProcess*/WinExec
  refused; WinHTTP, WSAConnect/sendto/name lookups, HttpSendRequest, MAPISendMail refused besides the earlier
  MessageBox*, connect, WinINet, urlmon and ShellExecute. SetErrorMode turns off the system's fault boxes. A fault now
  ends the run silently (exit 0xC0000005, nothing on screen, HD_CRASH_LOG.TXT not written).
- The fault itself: a full Diff_ObjectVisits with primary skills drawn near 127 meets an AI monster battle after
  which the image's mobilizeCurrHero redraws through setHeroContext without an adventure window (0x417ebc). The
  skills near 127 are drawn only with `H3_HD_SKILL_BIAS` (sampled runs); the full run without it passes (398 maps,
  38942 visits, 1589 battles under FixPrimaryOverflow=1).

## Plan

1. ~~Tie the remaining 327 injections at run time in the stand~~ — done 2026-11-27 by their install conditions
   (`hd_stand_installs.py`). Left: which `HD+.Settings` field each HD+ handler reads, and the 153 SoD_SP handlers
   without a direct option (decompile their helpers).
2. Group A, function by function where the function is already ported (most are): add the option to
   `h3::mod::Options` and its injections to `hdopt::PortedSodSpOptions` / `PortedHdOptions`, then option runs of the
   ordinary diff tests in both states (HD's install-time settings: their injections kept or undone, no settings copy
   needed). Done for 11 options in part 1 and 14 option parts in part 2; the rest is listed in "Group A, part 2" with
   the reasons.
3. Group B with the screens (screen logic tests), group D with the resource manager and the Russian build, group C
   is our renderer mod (no diff tests of pixels), group E last.
4. ~~Fold `GiveResource`~~ — done: the visits' `adv::GiveResource` goes through `game::GiveResource`.

From the h3_game refusal sweep (2026-11-18, `ai_refusal_sweep.md`): the plain original hangs in the AI's creature
swapper on huge armies (doSwap / getSwapValue never end: a test save, Paragon, Magic Apprentice) and throws on the Angelic
Alliance with a creature of no town; HD+ hooks valueOfAddingArmy (0x42c830 HiHook, 0x42c778 / 0x42c8ad LoHooks),
which likely cures both. Extended editors' monolith subtypes and seer huts past the names: Astralium, Paragon UE, the
test campaign maps.
