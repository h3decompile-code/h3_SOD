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
| SoD_SP FixPrimaryOverflow | 17 of 24 | the primary-skill visitors, Arena, Library, the schools, Scholar, Pandora/events, seer huts, applySpecialBuildingEffect (not at the Hall of Valhalla: the hook 0x5be143, handler 0x1000eb60, tests BL while the attack is in AL, so 127 goes to -128 there with the mod too), equipArtifact: `mod::AddPrimary` | Diff_ObjectVisits, Diff_HeroState_* (35 changed) |
| SoD_SP MovementBugs | 0x4e4d40 of 6 | getMobility's lighthouses: `mod::LighthouseCounts` | Diff_HeroState_* (13457 changed) |
| SoD_SP Vanish | 0x4ac5f5 | combatMonsterEvent's survivors: `mod::VanishCountsAll` | Diff_ObjectVisits |
| SoD_SP Earthquake | 0x465656 | damageWall: `mod::EarthquakeKeepsStack` | the combat tests (21 changed) |
| SoD_SP EnchantersFix | 0x447da5, 0x447e53 | castEnchanterSpell's target test (combat/next_army.cpp) | the combat loop, AI and auto-combat tests (351 changed) |
| SoD_SP FixCreaturesOverflow (A4) | 0x4ac790 + SoD_SP's 4 direct stubs | armyGroup::swap and aiArrangeArmy's 16-bit counts: `mod::CreatureCount16`; doWhirlpool's 64-bit weakest stack: `mod::WhirlpoolWide` | HdSodSp_FixCreaturesOverflow_Swap (1959 of 5000), Diff_AiArrangeArmyForCombat (38), Diff_ObjectVisits_Crafted (4); the stubs written by the run (`hdopt::InstallSodSpStubs`) |
| SoD_SP FixTurretBug (A4) | SoD_SP's 3 direct stubs | keepAttack and chooseBallistaTarget: `mod::TowerReducedDamage`, a quotient while a mod is loaded, as HD's regenerated exe; a product with the option in single player and without mods (the GOG exe) | Diff_CombatAttack_Attacks, Diff_CombatLoop: pass with 0 and 1 ("The stand's old baseline") |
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
| FixResourcesOverflow: market | 0x5ed47b, 0x5ee360 | town/market.cpp: the trade window's inverted purchase (`AddResource`), the sell window (`mod::FixSoldResource`, only when g_localGamePos is the current player: `MarketWorld::localGamePos`) | Diff_TownMarket with H3_HD_RES_BIAS (all five windows, both states) |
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

- (done in A5, see "Block A5" below) QCoverflow (0x44a950 armyGroup::getAIValue, 0x42443b, 0x426390, 0x4274d4).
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
- The market's sell window (0x5ee360): the chain also holds HD's own sale (HD.UI.Ext.ArtMerchantDlg bit 2, 0x01035d50:
  it sells itself and chooses the next artifact), which made every sale differ on the stand. An option run without that
  option takes HD.SoD's link out (hd_main.cpp); `H3_HD_IMAGE_DIFFS=2` lists what differs from the file.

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

### Block A5: SoD_SP's QCoverflow and the quick battle's zero-speed guard (2026-12-19)

Spec: `re/notes/hd-logic-specs.md` 5. Field `Options::SodSp::qcOverflow`; helpers in `h3/mod/options.h`.

| Injection | Where | Helper |
|---|---|---|
| 0x44a950 getAIValue (splice HiHook: only the 46 real calls) | the five helpers `ai_event` ArmyValue, `ai_artifact` HeroArmyAiValue (also `ai_move`'s ArmyAiValue and doWanderingMonsterResult), `auto_combat` ArmyAiValue, `thieves_guild` ArmyAiValue, `ai_creatures` AiValue; the loops of purchaseBuilding (`ai_end_turn`), combatMonsterEvent's second call (`object_visit_combat`), aiBribeMonsters (`object_visit_monsters`), type_spellvalue (`ai_spell_value`) and valueOfSirens' new army (`ai_event` Sirens: its 2nd and 3rd call, the 3rd from the inlined valueOfExperience - missing from the spec's list) | `mod::QcOverflowArmyValue`: negative -> 0x7ffffe0b |
| 0x42443b initializeCreatures' push_back | `auto_combat.cpp` InitializeCreatures, after each stack's add | `mod::QcOverflowTotal`: negative -> 0x7fffffff |
| 0x426390 getAttack (splice; its 12 calls are all real) | `auto_combat.cpp` Sim::Attack | `mod::QcOverflowAttack`: negative with the side's total > 0 -> 0x7fffffff |
| 0x4274d4 aiValueOfCombat's adjustArmy(1) | `auto_combat.cpp` AiValueOfCombat | `mod::QcOverflowKeepCounts` (single player): no surviving count above its value before the call |
| 0x42437d (loaded, no option) initializeCreatures' `idiv edi` | `auto_combat.cpp` InitializeCreatures | `mod::ZeroSpeedDivisorGuard`: divisor 0 -> 1, the numerator taken with 0 (ours refused before) |

The 46 calls were mapped by function (a call scan of the GOG exe against homm3-decomp's VA ranges): every one now
ends in `QcOverflowArmyValue`; the sums the exe inlines (moraleArmyValue, the artifact totals, ExperienceValueOfStack,
the Hill Fort's upgrade difference) stay raw. The quick battle's `d.total` add is done as uint32 (it was a signed
overflow).

Stand: `H3_HD_ARMY_BIAS` (new, `tests/difftest/hd_army_bias.h`, stand only; the GOG streams unchanged) gives one army in
four of Diff_AiValueOfEvent, Diff_AiArtifactValue, Diff_AiTurn*'s casters, the auto-combat tests' armies and
Diff_ObjectVisits' visitor a stack of Azure Dragons past 2^31 - 1 (one stack, two that pass it together, two that each
wrap), or a negative count (not in the visits and the AI turn). Runs `H3_HD_OPTIONS=QCoverflow=0/1` with the bias over
Diff_Ai*, Diff_CombatAutoResolve, Diff_ObjectVisits*: 0 and 1 give the same results - 22 passed (Diff_AiValueOfEvent,
Diff_AiTurnVars, Diff_AiQuickCombatAftermath among them), the same failing cases in Diff_AiArtifactEffects, Diff_AiDoAi,
Diff_AiMoveHero, Diff_AiMoveVisits (the known ones), Diff_AiEndTurn (makeGift's windows), Diff_AiEnterTown,
Diff_AiChooseDestinationObjects, Diff_AiArtifactValue and Diff_CombatAutoResolve (below). Changed with 1:
Diff_AiValueOfEvent getAIValue 1350, getAttack 3998, initializeCreatures 2165, adjustArmy 983 (aiValueOfEvent values
the monsters through aiValueOfCombat: every quick-battle hook is compared with the image there); Diff_AiMoveVisits /
TurnVars / QuickCombatAftermath getAIValue 5526, initializeCreatures 151, adjustArmy 14350. Before the fix of
valueOfSirens' second call the "on" run failed 4 Sirens values of Diff_AiValueOfEvent.

Not verified on the stand:
- Diff_ObjectVisits, _Crafted, _Net: the stand's image faults at 0x50b230 (Range, called from 0x4ae5cd) right at the
  start, with or without the bias and in both states - and so does master's build (`H3_HD_OPTIONS=Vanish=0`): a stand
  regression since part 2 (it passed then), not this block's. Fixed and compared in HD-S4 (below).
- The quick battle's own tests (Diff_CombatAutoResolve, Diff_CombatAiValueOfCombat) and Diff_AiArtifactValue's spell
  cases fail on the stand without options, the bias or this block (master's build too), and the image's values change
  from run to run with the same input (ours stay the same; the GOG runs pass): something the image reads in the quick
  battle's / spell values' path is not deterministic on the stand (HD-S4: the spell texts read past the arrays; fixed,
  both states equal). Undoing HD's three jumps outside the recorded
  injections (0x4e5c10 hero::getHitPointBonus +0x90, 0x4eea79, 0x601bcf) did not change it. For the stand session.
- The zero-speed guard: no creature of speed 0 is drawn (the free rows 122..128 have fight value 0 and the image
  divides by the stack value later); checked against the handler's bytes (h3_unit `SodSp_QcOverflow_Helpers`).

### Block A7: HD's fixes of the map generator and the turn replay (2026-12-20)

Spec: `re/notes/hd-logic-specs.md` 6. Fields of `Options::Hd` (all default off = the original); helpers in
`h3/mod/options.h`, the dummy boat in `h3/mod/hd_sod.h`. HD.Fix.RMG.StartingHeroInPrison was done with HD-S3.

| Option (stand name) | Injections | Ours |
|---|---|---|
| `fixRmgAnyUnknownErrors` (HD.Fix.Crit.RMG.AnyUnknownErrors) | 0x5866f2 | `ui/menu/lobby.cpp` GenerateRandomMap: `rmg::NotReproduced` caught, HD's message (`kHdRmgUnknownError`, #en.ini RMG.UnknownError) instead of the crash; -1 |
| `fixReplayAi7Days` (HD.Fix.Crit.ReplayTurn.AI7DaysExpireLose) | 0x49d5b1 | `adv/event_replay.cpp`: hero records (move, hide / show hero) of a player outside 0..7 are skipped (`mod::ReplaySkips`); never runs under `sodReplay` |
| `sodReplay` (HD.SoD.PlayRecordedEvents) | HiHook 0x49d410 (handler 0x0103ba80, body 0x0104a2a0, loop 0x0103bb50) | `PlayRecordedEvents`: every record of a player >= 8 (as a byte) skipped in the undo and the replay; the vision array saved and restored; draw against `game::getLocalPlayerGamePos` (taken before the undo; the original: g_netLocalGamePos); interrupted by Esc only (`ReplayWorld::eventKey`), process1WindowsMessage after every poll while not interrupted; blackoutComputer restored as the dword; with no hero or town and no heroes, towns[0] only when >= 0; a current hero < -1 taken as none |
| `sodTownPortalConfirm` (HD.SoD.TownPortalConfirmation) | 0x41d4e0, 0x41d98b | `play/human_turn.cpp` TownGate: below level 2 (`kTownGatePickLevel`) a yes/no question "Do you really want to teleport to {%s}?" before the teleport; no = nothing cast (`app/adventure.cpp` asks with NormalDialog type 2) |
| `sodHeroBoatDummy` (HD.SoD.GetHeroBoat) | 0x4ce5c0 | `adv/ownership.cpp` and `adv/adv_step.cpp`: getHeroBoat's NULL becomes HD's static zero boat (`mod::HeroBoatOrDummy`); in the anchor step ours still refuses (recordShowBoat would store the heap distance of HD's static) |

Stand: new link `InstallHdSodReplayLink` (`tests/difftest/hd_options.h`): the chain at 0x49d410 also runs HD+ 1712 and
HD.Af (HD.Af.RepareFunc rewrites the heroes after the replay), so the "on" run jumps straight to HD.SoD's handler with
the RepareFunc read made 0. The image's HD loop has its getEvent / process1WindowsMessage immediates redirected to the
test's input (`e2ehuman::RedirectHdCalls`, key Esc on every third interrupting input); the Town Portal handler's
NormalDialog immediate trapped (`HdPortalTraps`, yes / no in turn). `H3_HD_REPLAY_BIAS` (stand only) gives one record in
five a player of 8, 9, 0x7f, 0x80 or 0xff on both sides (the "off" state crashes the original on them: UB at 0x4d7941,
so it runs without the bias). The replay's AiTurn now gets g_localGamePos from the image (HD's draw reads it).

Runs over Diff_E2E_* (13 tests run, 3 GOG-only skipped): off (all five 0) 8 passed, 5 failed - the stand's known
failures; on (all 1), with or without the bias: the same 8 / 5 and the same failing cases except Sands of Blood's Town
Portal: the image's townGate reads an uninitialized frame word for the movement cost (HD's entry LoHook leaves its
stack there, a different value every run), ours 9 - not reproducible, not ours to copy. Carpe Diem's known failure moves
one step (the refused portal changes the actions after it) and The Lone Knight's known one is not reached. Changed with
1: Town Portal question 6, replay skips 118 (6415 with the bias); every replay at the end of the games alike in both
states (e.g. Diff_E2E_AiDays 12 with 8 interrupted, Diff_E2E_HumanDays 17, Diff_E2E_HumanSpells 6).

Not verified on the stand:
- AnyUnknownErrors: HD's handler is an SEH filter over real faults; ours catches our own refusal - no diff test.
- GetHeroBoat's dummy: no E2E case reaches getHeroBoat's NULL; unit test only (`Hd_A7_HeroBoatDummy`).
- The Town Portal text: HD's stand texts are Russian (HD.Ini.Txt); the cases compare the town name in the question.

Deferred to HD-A7b (`re/tasks/hd.md`, after A2: map start and save code): newMap +0xca's second clearEventRecords,
setupShipyards' off-map restore, the restore / obscure guards, writeMapHeader +0x302. HD.Misc.RenameRandMap stays with B4.

### Block HD-S4: the stand's Diff_ObjectVisits* fault and the varying quick battle (2026-12-20)

Neither was an HD module state. Two causes, both in the tests / the stand:

- Raw GOG addresses in tests that also run on the ENG stand. `ImgTurnOnAiMusic` called Range at GOG 0x50b230 (ENG
  0x50c7c0): the Diff_ObjectVisits* fault. The same kind: operator delete GOG 0x60ab30 (the Diff_CombatAttack_Path
  crash), g_inCampaign 0x69774c, checkCombatCheatCode 0x472010 (mid-TCombatWindow ctor on ENG: the
  Diff_CombatCheatCode crash), g_generalText, g_followPlayerMode, g_remoteOn, g_mpNetProtocol, g_localGamePos, control,
  g_dPlay, g_turnDuration, g_buildAllBuildings (the A7 E2E "cheat nwczion" failure), saturated and a few calls in
  diff_combat_input / _screen / _start / _move. Now `ref::Addr{ENG, 0}` (GOG translated by the map; RUS not used by
  these tests). 0x434b98 in diff_ai_move.cpp has no map entry and stays.
- `hd_main.cpp` never called `h3::game::SetSpellTextSource` (the GOG runner does). With a hacked school level 5 the
  original reads m_AI_value[5] / m_manaCost[5] past the arrays, into the spell record's text pointers: on the image
  these are HD's heap pointers, different every run, and ours read stand-ins. Now the stand sets
  `e2ehuman::ImageSpellText` (and opens the town-past tables as main.cpp does). That made Diff_CombatAi_SpellValue,
  _Biased, Diff_CombatAutoResolve, Diff_CombatAiValueOfCombat and Diff_AiArtifactValue's spell cases vary.
- The x87 state after HD's start-up is clean (control 027f, tags ffff); the stand still resets it before each test.

Runs: Diff_CombatAiValueOfCombat with QCoverflow=1 and the bias 4 of 4 passed (no AV at 0x40f7d3); the varying tests
pass twice in a row. QCoverflow=0 / 1 with `H3_HD_ARMY_BIAS` over Diff_Ai|Diff_Combat|Diff_ObjectVisits (Diff_CombatStart
left out, below): both 85 passed, 11 failed, 17 skipped, the same 139 failure lines in both states; Diff_ObjectVisits,
_Crafted, _Net, _Quests, Diff_CombatAutoResolve, Diff_CombatAiValueOfCombat, Diff_AiArtifactValue, Diff_AiValueOfEvent
and Diff_AiQuickCombatAftermath pass in both. Changed with 1: aiValueOfCombat's adjustArmy 23432, getAIValue 9979,
getAttack 18273, initializeCreatures 10315 results. Of the 11 failures, 9 fail the same way on the plain ENG image
(`h3_difftest --eng`, no HD): Diff_CombatAttack_Attacks, _Ai_BallistaTarget, _Loop, _Biased, _Loop_Biased,
_Targeted, Diff_AiArtifactEffects, Diff_AiEndTurn, Diff_AiChooseDestinationObjects (ENG/GOG differences, see "Found on
the way"). Two fail only on the stand, the same in both states: Diff_AiDoAi (Jedi Strikes Back round 0 player 7 and
Breaking Wind and Waves player 2: the RNG and a hero's position after endTurn) and Diff_AiMoveVisits (Jedi Strikes Back
player 7's exploreMode) - an HD injection in the AI's turn, not looked at.

Diff_CombatStart: alone (QCoverflow=0, with the bias or without) it fails the same 6 cases as the plain ENG image
(arrow-tower damage, action 7: ENG/GOG). After the other Combat tests in one process it also differs in it 10 / 22 / 58
(`cm+...` 01/00, rng) and then the image faults in getAIValue (0x44a975) under TCombatResultsWindow, alike in both
states: state an earlier test leaves (an order dependence of the stand run), left out of the comparison and for later. (Found
and fixed in Block T1: Diff_CombatLoop's g_config combat options.)

### Block A7b: A7's map-start and load hooks (2026-12-20)

Handlers decompiled from the stand's HD_SOD.dll (a private copy of `Reference/HD_Stand/ui_research/ghidra`,
`HdPlusProbe.java dec`). Fields of `Options::Hd` (default off = the original) and SoD_SP's loaded fix:

| Option (stand name) | Injections | Ours |
|---|---|---|
| `sodNewMapClearRecords` (HD.SoD.NewMapClearRecords) | LoHook 0x4c02aa (handler 0x0103bd00) | `map::ClearNewMapRecords` after newMap in `App::NewMapWith` (the path overload only; the campaign calls newMap(stream) itself): shroud, show-hero and play records dropped after the GF-IO-26 check |
| `sodShipyardsOffMap` (HD.SoD.ShipyardsOffMap) | LoHook 0x4bc92b (handler 0x01048370) | `save/load_game.cpp` Shipyards: a hero whose packed location is outside the map: m_valid = 0 whatever it was, the loop's cell gets type / entrance bit / data, a town (98) with data != -1 loses its visitor without the entrance test (data past the towns refused) |
| `sodCellGuards` (HD.SoD.CellGuards) | HiHooks 0x4d7950 / 0x4d7840 (0x01048b30, 0x01048cb0) | `mod::HdCellOutside` (x, y outside 0..size - 1, z outside 0..(char)underground: nothing done): restoreCell by the packed location, obscureCell by the object's own shorts. Applied in map::ObscureCell / RestoreCell (boats), the loader's Shipyards, victory's and newMap's hero obscureCell |
| SoD_SP loaded | LoHook 0x54a4a2 (0x10004f20) | `rmg::TownChoiceName`: the description's town by `(char)m_townChoices[p]` instead of p; a low byte outside 0..8 refused (reads past the nine names) |

Not here: the hero restoreCell / obscureCell of the adventure code (adv/ownership.cpp RestoreHeroCell,
adv/pathfinder.cpp ObscureCell / RestoreCell, the hover's adjuster) - A3 edits adv/ at the same time (HD-A7c).

Stand: the map stand calls newMap(stream), so with the option it runs HD's handler on the image right after it
(`newmap_stand.cpp`); Diff_LoadGame_Errors has three new hacked-save cases per save (a hero's saved location and a
boat's 0..2 cells past the right edge, a hero's own x past it; the original writes the cell the location indexes).
Runs (H3_HD_OPTIONS, all three 0 / all three 1) over Diff_LoadGame_Errors, Diff_LoadGame_UserSaves,
Diff_NewMap_UserMaps, Diff_SaveGame_Maps, Diff_E2E_NewMapDays: 5 passed, 0 failed in both; 21 off-map cases compared in
each; with 1: records cleared 52, cell guards 14, shipyards' hero 7. The town names: unit test only (the generator's diff
tests are GOG-only; the injection is among the loaded ones).

HD-S4's stand-only failures (Diff_AiDoAi, Diff_AiMoveVisits; looked at in A7b): a bisection of the kept injections
(H3_HD_DROP over LoadedInjections, QCoverflow=0 run) names one: 0x4d91c5, SoD_SP's movement records in
hero::initialize(setup) (handler 0x10015230; ours `mod::RecordAfterInitialize`). With it undone both differences go (the
tests then stop short of their coverage counts). The first difference: Jedi Strikes Back round 0 player 7, hero 23 -
ours casts Fly (flyPower 1, 15 spell points spent) and moves to x 0x2a, the image does not (x 0x33). Something on the
AI's path reads the records (+0x1b1 / +0x1b9, the catapult's and spellbook's extra dwords) differently on the two sides:
open (task HD-S5).

The tail (2026-12-20, after A3): the guards in the adventure code's own hero copies too -
`adv::RestoreHeroCell` (hero::deallocate's inlined restoreCell; packed location), the pathfinder's `Search::RestoreCell`
/ `ObscureCell` (packed location / x, y, z) and the hover's adjuster (`AdjustedCell`: an off-map invisible hero, a
trigger's hero or boat with an off-map packed location: the cell read as it is, where the original changes the map).
Stand, `HD.SoD.CellGuards` 0 and 1 over Diff_Pathfinder_*, Diff_LoadGame_Errors, Diff_E2E_NewMapDays: equal (10 / 0
with 1, the guard changed 21 results).

HD-S5 solved there: the stand's patcher dump has two sites more than `re/patchmap/hd_injections.csv` (made from the
reference dump): wzx_HW's HiHook on hero::fly 0x4e5c10 and H3.TextColor's LoHook 0x601bcf. They were never undone; the
first left the image's mana and flight level unchanged (Diff_Pathfinder_Magic's fly cases failed in every option run,
and the AI's Fly in Jedi Strikes Back differed; undoing 0x4d91c5 only moved the AI off that path).
`hd::SnapshotPatches` now takes both as injections undone in the original mode: Diff_AiDoAi, Diff_AiMoveVisits,
Diff_Pathfinder_Magic pass in an option run.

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

## The stand pieces HD-S1..S3 (2026-12-19)

Three pieces the option blocks A2, A3 and A7 need (`re/tasks/hd.md` HD-S1..S3); the stand's own tests
`HdStand_DirectWrites`, `HdStand_SodSpGameState`, `HdStand_RmgPrisonHero` (tests/difftest/hd_diff_stand.cpp, in the
default "Hd" filter) check them.

**HD-S1, SoD_SP's direct writes.** `hd::SnapshotPatches` reads `re/patchmap/sodsp_direct_writes.csv` as a second list
(85 distinct sites of its 100 rows) and records per site the file's bytes, the bytes after LoadHd and SoD_SP's bytes
as its installers write them in the game (parsed from the list's write column: 68 sites; the other 17 write a value
computed at run time or jump to a naked stub and are not modelled). `UseOriginal(keep)` restores the file's bytes at
every site after the injections and writes SoD_SP's bytes at the modelled sites in `keep`; `UseHd` puts back what
LoadHd left; the bytes under an injection in HD's state (kept or never undone) are left to it, as in the game where the
module loaded later wrote over SoD_SP's (keeping one of the 8 shared addresses keeps both, the injection wins); `hd::DirectWritesOf(option)` gives a keep set from the `stub_options` column ("SoD_SP.loaded" for the 76
unconditional sites). `hdopt::InstallSodSpStubs` stays for the seven naked stubs. Finding: **on the stand SoD_SP's
installers do not take effect** - each site is unprotected with `VirtualProtect(..., PAGE_EXECUTE_WRITECOPY, ...)`,
which Windows refuses for the image the stand maps as private memory (the game's exe is a mapped image file), so the
store is skipped (FUN_100050c0 and the other installers: `if (VirtualProtect(...)) [site] = value`). Only the 8 sites
under other modules' injections (HD.TE's four FixCreaturesOverflow LoHooks, HD+'s 0x422440, 0x4b37a5, 0x50e250,
0x5549e0) differ from the file after LoadHd. So "off" runs already saw the original there; what was missing is the
"on" state, which a block now gets by keeping the sites (A2 / A3: `DirectWritesOf("SoD_SP.loaded")` or single sites).
Probe: NewSMapHeader::readString with a 0x10000-byte string - the original consumes 4 bytes and returns, with
SoD_SP's write at 0x4c5d0b kept it reads all 65540 (ours equals the original).

**HD-S2, SoD_SP's per-game state.** `hdopt::SodSpGameState` (hd_options.h) = the 40 option bytes, the session state
`h3::mod::SodSpSession` (new `src/h3/mod/sodsp_state.h`: locks[40], features[11], the experience-guard markers,
EventBug's hero, the save version, extended, the 10 quick-spell slots, FindMe, HeroFusion's traits byte) and SoD_SP's
CRT rand state (its per-thread data +0x18). Each global's RVA is checked by a byte signature of code that uses it (the
reset FUN_1000da40, the experience guard, EventBug's handler, the blob decode, the turret stub, srand +0x4134b,
NewfullMap::load's HeroFusion store); a failed signature refuses the run. `hd_main.cpp` captures the run's start state
after LoadHd and the option run's bytes and applies it before every test on both sides (`hdopt::BeginSodSpCase`, also
callable per case; `BeginSodSpCase(true)` keeps the session, as SoD_SP keeps a map's locks for the session); with
HeroFusion on in an option run the traits byte is written per test and restored after it. Rand sync at game::save:
`hdopt::SetSodSpSaveSeed` (the stand sets 0x1229ab) makes save_stand's `ImageSave` seed the image's SoD_SP rand and our
`SaveGame` start with `mod::SodSpBeginSave` (SoD_SP's rand at the same seed; no effect when unset, the game's case).
The full compare (the state block after newMap / loadGame / game::save on both sides and the save bytes with the event
text) needs A2's port of the event and the blob; the helper is what A2's tests call per case.

**HD-S3, HD's lobby record.** `hdopt::LobbyHeroes` (RAII) sets HD_SOD's `int32[8]` at +0x116ac4 (checked through the
exclusion handler's `cmp [ecx*4 + record], -1` at +0x348f3) and ours, `mod::RmgLobbyHeroes()`, to a case's record
(`LobbyHeroes::ForCase`: all -1, the start-up zeros, or 1..8 seats with a hero 0..155) and restores both. The rule is
ported with it (HD.Fix.RMG.StartingHeroInPrison, `Options::Hd::fixRmgStartingHeroInPrison`, the three injections in
`hdopt::PortedHdOptions`): `rmg::SelectPrisonHeroFrom` (the original, or HD's ascending choice with Range(0, n-1) among
the heroes neither disabled nor excluded), `rmg::PrisonExclusionFrom` in GenerateToFile, `LobbyRecordedHero` in the
lobby's seat loop. The generator's diff tests (Diff_RmgGenerate, Diff_RmgGenerateFile, Diff_RmgLoadGenerated,
Diff_E2E_AiGamesRmg, Diff_LobbyRandomMap) are GOG-only and skip on the ENG stand, so `HdStand_RmgPrisonHero` reaches the
three hooks directly: the lobby handler (+0x34870) against `LobbyRecordedHero` (indexes past 15 read the record's later
fields alike), generateToFile's exclusion (+0x348c0) and selectPrisonHero (0x54b5f0) kept and undone, against ours with
the image's rand: 1000 sampled cases (4000 with H3_FULL), half in each state, all equal; the hook chose another hero
than the original in 356, none was left in 135.

Runs (2026-12-19): the stand's "Hd" tests 7 passed. The sampled option groups (Diff_Ai, Pathfinder, Combat,
ObjectVisits, NewMap, Town, HeroState, E2E_NewMapDays, Ownership, CreatureBanks, SaveGame, H3m) with every ported option
off: 104 tests up to Diff_ObjectVisits, where the stand crashes as on master (AV at 0x50b230); the same 36 tests fail
as on master d95d8736, with the same counts except two that vary run to run on master too (Diff_CombatStart's it 245
failed in 3 of 5 master runs alone; Diff_CombatLoop 12 / 13). Diff_CombatAiValueOfCombat sometimes ends in an AV at
0x40f7d3 (2 of 4 master runs with the options on): resumed past it with H3_FROM. With every ported option on (and HD.Fix.RMG.StartingHeroInPrison):
105 tests up to the same crash; the same 22 tests fail as on master, with the same counts except Diff_CombatAi_Biased
(106 / 108) and Diff_CombatStart (10 / 12), whose image values vary run to run on master too. The GOG sampled suite
(2 workers) on the branch: 656 passed, 0 failed, 7 skipped (Diff_GfIo15_EditedTables and Diff_LobbyStartingOptions failed once in the queue and passed alone: order-dependent).

## Block A2, part 1: SoD_SP's save chunk, map start and experience guard (2026-12-20)

Spec: `re/notes/hd-logic-specs.md` 3 (its status line lists what is done and what is open). All of it runs with
SoD_SP loaded only (`mod::SodSpLoaded()`); with the pack off every path is the original's.

**Save.** `save/sodsp_save.{h,cpp}`: the base64 x3 codec (SoD_SP's quirks: '=' decodes to 0, the 72-character lines,
the pad rules), the 96-byte blob (FUN_1001b420: the locks / features with SoD_SP's rand noise, the quick spells, FindMe),
the event (the signature in the resource bytes, period 0x4a6) and `SodSpPrepareSave`, the HiHook 0x4be0b0 decision on a
copy of the state: plain (SoD_SP's last event dropped and a new one appended) or extended (header 0x1f, dword pool
counts; on the save that first turns a game extended with a non-zero version no event change). The image keeps the
appended event in its live game; ours saves from a state the hook does not own, so `mod::SodSpSession::liveEvents /
liveDropped` model the live list (cleared at a new game, a load, `SodSpNewLiveGame`). `SaveGame` runs it; the body is
now `SaveGameData`, which the tests' plain writes and state comparisons call (a comparison must not change the
session). **Load.** `SaveDialect::SodSp` and `LoadSavedGameData` with the pack loaded: dword mine / garrison counts
(`& 0x7fffffff`) once extended, the sign pool's dword only past event version 0x49c (else the unsigned byte of the
direct write 0x4b8dde), the event decoded after the full map (`SodSpDecodeEvent`, with the handler's offset quirk past
version 0x122937), applied by `SodSpAfterLoad` (locks into the option bytes through `mod::SodSpOptionField`, features,
quick spells, FindMe; extended set on header 0x1f and never cleared, as the HiHook 0x4bcb59). Resets: game start
(App::LoadGame, NewMap: `SodSpResetOnGameStart`), game end (after game.Run: `SodSpResetOnGameEnd`, LoHook 0x4f051b).

**Map start** (`mod/sodsp_map.h`): the map's AI tactic for computer seats (0x4bfee3), HeroExtra::reset's pre-clear
(0x4b8150), the 48+ seer names with SoD_SP's off-by-one (0x574d5c / 0x574df2), the WoG monolith subtypes skipped in
single player (0x4c1313 / 0x4c140c), the random relic's def and masks of id + 1 after a roll above 127 (0x4c9c07 /
0x4c9700: the handler formats "ava%04d.msk" with the new id and reads its colors and shadow masks) with the movzx index
(0x4c9662), loadMap's Development kind (0x4c2145). **Experience guard** (LoHook 0x4e37b5 in giveExperience,
`SodSpExperienceGuard` in game/hero_level.cpp, with FUN_10039e80's learnable-skill count): near the 32-bit limit the
level jumps or the gain is cut; the markers are `ProcessingMapHeroesScope` (bit 0), `CheatExperienceScope` (0x4025f5)
and `TreeExperienceScope` (0x4a65ff).

**Stand.** `hdopt::InstallSodSpSaveLink` (the generalized `HiHookLink`; the handler returns the original's result as a
byte, so `ImageSave` compares `al` with the link in force), the new sites in `hdopt::LoadedInjections`, the event list
in the exe's heap for the image's game (`savetest::ImageGame`), `HdStand_SodSpSaveCodec` (750 cases) and
`HdStand_SodSpSaveBlob` (500) against the DLL's functions, `Diff_HeroExperienceLimit` with near-limit cases, banned
skills and the markers when the pack is loaded (50 cases, 33 changed by the guard). `hd_main` re-applies the option
run's code state after every Hd* test (those switch the injections: later tests saw HD+'s save tail otherwise).

Also on the stand: SoD_SP's relic flag (0x10069a48, signature-checked) is part of `SodSpGameState` and of
`SodSpSession::relicFlag`, so a test starts with the run's flag on both sides; Diff_E2E_SaveDays and
Diff_E2E_FailedLoadDays start each save / cut with `BeginSodSpCase` (as loaded from the menu: an earlier case's
extended format stays set otherwise, the load hook never clears it, and the image then misreads a plain save's counts
and faults); the whole-game compare applies the live-event model to ours (`SodSpApplyLiveEvents`).

Runs (2026-12-20): `H3_HD_OPTIONS=DisablePlague=0` over HdStand_*, Diff_SaveGame*, Diff_LoadGame*,
Diff_HeroExperienceLimit, Diff_NewMap*, Diff_H3m*, Diff_E2E_NewMapDays / SaveDays / FailedLoadDays: 72 passed, 1
failed, 6 skipped. The failure, Diff_H3m_ObjectsSynthetic (`pastGenerator4 > 0`), and Diff_H3m_QuestsSynthetic (left
out: an AV in the test's stand code, a null game global) fail the same on master's stand build. Off: the GOG sample (2
workers) 656 passed, 1 failed, 6 skipped: Diff_CombatTargeted hung in the queue (no result for 30 min) and passes alone
(44.8 s); h3_unit x86 132 passed, 0 failed, 1 skipped; x64 checks passed; callgraph_audit passed.

Open (part 2): the map maker's blob (decoder 0x4ffbdd, applier 0x4bfcbe: one user map carries one, "C-_Shadows_of_the_Forest RUS.h3m", seen
2026-12-25; the largest piece),
the map-limit direct writes (1024 boxes / events, 4096 monsters, readString, shroud), getNewHeroId's reseed
(Development), the lobby's 0x1f hooks, the newMap reset 0x4bfb30 (a chain, not on the stand), the artifact-quest pair
(A3).

## Block A2, part 2: map limits, lobby 0x1f, resets, getNewHeroId's reseed, the map maker's blob (2026-12-20)

Spec: `re/notes/hd-logic-specs.md` 3. Everything with SoD_SP loaded only; off = the original.

**Map-limit direct writes.** `mod::MapReaderLimits()` (mod/sodsp_map.h): 1024 Pandora's boxes / events (0x500392,
0x5010ba), 4096 monster messages with the 12-bit index (0x501c56, 0x501c74) and the "does not grow" keep mask
0xfffbffff (0x501d2e: bits 27..30 kept). ReadString (0x4c5d0b): any positive length is read whole; from 1 MiB on ours
reports the length undefined (the image's malloc fails on the stand's heap at ~23 MB and faults in its memset; no map
writes such a string). The shroud record: load takes the word count unsigned (0x49b970 movzx), save with a count of
0x8000+ writes one change (0x49baa2 `je`: the loop's movsx exit test ends it). **Lobby 0x1f**
(`mod::SodSpEditionVersion`): NewSMapHeader::read, initNewGame, getHeader, setCurrentMap and onBeginGame take 0x1f as
SoD; update's version icon is frame 3 (the LoHook 0x5849ca skips `neg; sbb; and` and the `add eax,2` after them makes
3). **Resets** (FUN_1000dee0 / FUN_1000e020): also clear g_buildAllBuildings (ENG 0x6aaac4) at newMap and loadGame;
HeroFusion's traits byte from option 37 waits for A6's option field; the rest is SoD_SP's adventure-screen dialog state
(UI) and HD+'s query (deferred). **getNewHeroId's reseed** (Development, HiHook 0x4bb2a0): rand() once (twice for
class 18), srand(GetTickCount()) around the original, the state put back: `mod::SodSpHeroSeed()` (the app sets
GetTickCount; the stand fixes both sides' seed through SoD_SP's IAT slot +0x55008, `hdopt::InstallSodSpTickCount`).

**Map maker's blob** (`mod/sodsp_blob.{h,cpp}`): `map::SodSpBlobMarker` (a Random Resource at (mapWidth, 0, 0) on the
2 x 2 type 0x4c / 13 template "AVWdwrx0.def" with passability 0x7f3fffffffff) makes ReadTreasurePrefix hand the
message to `mod::SodSpTakeMapBlob`: base64 x3 (FUN_10017d40's rules: '=' is 0, other bytes skipped, the pad count
cuts the size), the handler's signed / unsigned checks with 32-bit wrapping, features & 1, locks % 3 (FUN_1001a540),
the option bytes of locks != 2; the message emptied and no TreasureData appended; a second marker while a blob is held
is an ordinary resource; checks that read outside the decoded block are not reproduced. NewMap after randomizeEvents:
the hero level seeds (o3 + 2h + 1, 156 heroes), then the blob is freed. **Not ported: the 16-byte object records**
(FUN_100196f0's type checks and FUN_10019f00's per-type writes with their game / SoD_SP rand draws, ~1300 decompiled
lines): a blob with records stops NewMap as not reproduced. NagaBank's table re-set before randomizeEvents is implicit
(ours reads the option where a bank is set up).

**Stand.** The new sites in `hdopt::LoadedInjections` (map limits, readString, shroud, the six lobby LoHooks),
getNewHeroId's HiHook with the Development option, `HdSodSp_MapBlobDecoder` (the DLL's handler 0x1001a990 called with
a crafted LoHook context: 3913 cases, 1850 markers taken, 1453 blobs kept, 0 differences), HdStand_DirectWrites checks
ours' readString with and without the pack, Diff_H3m_Strings no longer gives the image lengths it cannot allocate, and
`ReapplyOptionRun` restores ours' options too (older HdSodSp tests leave `Options{}` behind: the tests after them ran
with SoD_SP off on our side).

Also on the stand: Diff_H3m_ObjectsSynthetic's full lists hold 4096+ monster messages with SoD_SP loaded (at 4000 the
image appended past the test's block and freed it: a heap fault), Diff_LoadGame_PoisonedRecords compares the negative
shroud counts with two changes too (the unsigned count reads them, both fail at the data's end), `H3_HD_DROP` leaves
kept injections out of an option run (bisecting).

Runs (2026-12-20): `H3_HD_OPTIONS=Development=0` over Diff_H3m_*, Diff_LoadGame_*, Diff_SaveGame_*, Diff_Lobby*,
Diff_MainMenu*, Diff_NewMap*, Diff_HeroState_Recruits, HdSodSp_*, HdStand_*: 72 passed, 3 failed, 40 skipped, then
PoisonedRecords fixed and passing; the other two fail the same with master's stand build
(HdSodSp_FixResourcesOverflow_GiveResource needs its option in the run; Diff_H3m_ObjectsSynthetic `pastGenerator4 >
0`); Diff_H3m_QuestsSynthetic left out as before. Diff_E2E_NewMapDays / SaveDays / FailedLoadDays and
Diff_HeroExperienceLimit 4 / 0. `Development=1`: Diff_HeroState_Recruits (getNewHeroId with the reseed) and HdStand_*
6 / 0. Off: the GOG sample (2 workers) 656 passed, 0 failed, 7 skipped, 1 order-dependent; h3_unit x86 139 / 0;
x64 checks passed; callgraph_audit passed.

Open: the blob's object records (HD-A2), HeroFusion's traits byte at the resets (A6), the artifact-quest pair (A3).

## Block A2, part 3: the map maker's blob records (2026-12-20)

Spec: `re/notes/hd-logic-specs.md` 3 (the per-type list, now checked against the decompile and the asm). New module
`map/sodsp_records.{h,cpp}`: `SodSpRecordCheck` (FUN_100196f0), `SodSpRecordApply` (FUN_10019f00 with FUN_10019570,
FUN_10018500 / 100183d0 / 10018640 / 10018dc0, FUN_100190c0, FUN_1003b3c0) and `ApplySodSpRecords` (the handler's
loop: GetMapItem 0x4086d0 with no bounds check, GetEntrance 0x4fd0f0 for a cell that is not a trigger);
`mod::SodSpMapBlobRecords` copies the records out of the blob. NewMap applies them after randomizeEvents, before the
hero seeds: the refusal of a blob with records is gone (only records past the decoded data, a cell outside the cell
array and the cases below stop it as not reproduced).

What the DLL does that the spec's summary did not say:
- The artifact test keeps an artifact of the wrong class when no artifact 7..140 has a class of the mask (banned or
  not); out of range or banned clears it. Survivor (86) and tomb (108) fail the record on an invalid one; the sea chest
  (82) clears it and fails; the others clear it and pass.
- Flotsam (29) and survivor (86) write the cell data even when it is unset (-1); the campfire's resource drops the data's
  bits 8 and up; the wagon's amount may stay negative (only > 5 is cleared).
- Banks (16, 24, 25, 84, 85): FUN_1003b3c0 copies the level's guards, resources and reward creature from the bank table
  and splits the guards as initializeCreatureBank does (from slot 0 each time), no upgrade, artifacts kept. Bank type
  16 then sets stack 2 to stack 0 or its upgrade (byte 13: 0 plain, 1 upgraded, else as it was when a level is given;
  never for the Dragon Fly Hive). Derelict Ship / Crypt / Shipwreck: another level drops the reward artifacts; at the
  reward level a given artifact replaces the first one, an open one is drawn only when the bank has none.
- Dragon Utopia (25): level 0 draws each open slot; levels 1..3 test only byte 10 for all four slots (open: all drawn;
  else all four bytes written, 0xff included); no size check on the bank's four artifacts. Draws and the black
  market's re-rolls ban the given artifacts in artifactBanned for the rest of the game.
- Black market (7): the market index is the whole cell data, unchecked; two equal bytes (two open ones too) make a pair.
- University (104): the DLL's draw is broken and kept: divisor n + 1 (n = skills neither banned nor given, less one per
  draw), and the search counts the unavailable skills it passes, so a draw writes the count it reached at the position
  it reached (possibly a later university or past the list) and marks that count used; a k never reached writes nothing.

Not reproduced (the DLL reads or writes outside its data): a black market or university index past its list, a
university draw past the list, a bank level outside 0..3 or a bank type past the table, a Dragon Utopia bank with fewer
than four artifacts, an upgrade test of a creature past the tables, an artifact search that never ends.

**Stand.** `HdSodSp_MapBlobRecords`: FUN_100196f0 / FUN_10019f00 called directly (thiscall record, cell) on crafted cells
and game state (the game object, the artifact / spell / creature tables and the bank table of the image replaced for
the test; the lists' VC6 vectors, the banks' artifacts in the exe's heap) against ours, all 18 record types and others,
both generators seeded per case: 60000 cases (`H3_FULL=1`), 2985 refused by ours (the cases above), 795 with game
rolls, 398 with SoD_SP rolls, 0 differences (sample 15000, 0). The unit test `SodSpBlob_Records` covers the loop (the
trigger cell, a cell with no object, a cell outside the array). `HdSodSp_FixResourcesOverflow_GiveResource` keeps its
option's injections itself (`hd::OriginalWith`): an option run without that option left the image's giveResource the
original (not a stand bug: the test relied on the run).

Runs (2026-12-20): `H3_HD_OPTIONS=Development=0` over Diff_H3m_*, Diff_NewMap*, Diff_LoadGame*, Diff_SaveGame*,
Diff_E2E_NewMapDays / SaveDays / FailedLoadDays, Diff_HeroExperienceLimit, HdStand_*, HdSodSp_*: 78 passed, 1 failed
(Diff_H3m_ObjectsSynthetic `pastGenerator4 > 0`, as on master), 6 skipped; Diff_H3m_QuestsSynthetic left out (it faults
in test code on the stand, as before). Off: the GOG sample (2 workers) 657 passed, 0 failed, 6 skipped, 0
order-dependent; h3_unit x86 140 / 0, x64 checks passed (h3_unit 138 / 0); callgraph_audit passed.

Open: HeroFusion's traits byte at the resets (A6), the artifact-quest pair (A3); a whole newMap over a crafted map with
a blob is not compared (no user map carries one; the records are compared function by function).

## Block A3: SoD_SP adventure (2026-12-20)

Spec: `re/notes/hd-logic-specs.md` 4 (and the Development artifact-quest item of 3). All of it runs with SoD_SP loaded
only (`mod::SodSpLoaded()`; EventBug and Development by their option bytes); with the pack off every path is the
original's. New module `mod/sodsp_adventure.{h,cpp}` (the WoG monolith exits); helpers in `mod/options.h` and
`mod/sodsp_movement.{h,cpp}`.

**EventBug** (option 28, `Options::SodSp::eventBug`): `mod::EventBugClearUnder` after giveBlackBoxReward in
`Visit::MapEvent` (LoHook 0x4a0c22): single player, the hero visible, the object under it a one-time event (type 26,
setup bit 0x80000) - the "object under" record (+0x0c / +0x14) cleared. Its HiHook 0x4a0c1a is UI (B1).

**Spells** (play/human_turn.cpp): dimensionDoor charges `SpellCostAt(level)` with no minimum clamp; townGate charges
the cost at the cast-time terrain before teleportTo (`adv::HeroSpellCost & 0xffff`) and skips the later useSpell;
skuttleBoat records the boat's hide (`adv::RecordBoat`, now a free function) before restoreCell.

**Monsters, banks, monoliths.** The 12-bit custom-monster index (`mod::MonsterRecordIndex`) in both monster-message
sites and the save read's past-check; creatureBankEvent +0x6a7: a creature bank of type 0x22 (a hero's cell under it)
calls mobilizeCurrHero before the bank is marked empty. WoG monolith subtypes > 7 (`mod::WogLithExits`, single player):
the exits are the map's cells of the same type and subtype in cell order (z, y, x), a hero cell counted by the object
under it; `Visit::Monolith` / `RandomLith` draw over that list (SoD_SP's getRandomLith slip kept: the result pointer
tested against 0x6f, so whirlpools are not excluded there; the excluded cell 0xfffffffe), the pathfinder's enterLith
(whirlpools excluded) over the same list.

**Maximum movement** (hero +0x49 = getMobility, six hooks; `mod::RefreshMaxMovement`, `RefreshBoatHeroesMax`):
doEventAnchor (the landing, getMobility(land)), doEventHero (the other hero of the same owner after a human's meeting),
doEvent (after dispatchEvent, the visiting hero), the Lighthouse (every boat hero of the current player, getMobility(1)),
town::view's visitor branch (`adv::TownViewEnd` through `HeroContextWorld::maxMovementAgain`: the AI stand calls
TownViewEnd directly, so the refresh lives there, not in the human turn's TownClose), town::createBuilding of the Castle
Lighthouse (building 0x11) for the local player's boat heroes.

**Hero, army, terrain, direct writes.** equipArtifact / removeArtifact write only the id in slots 0 and 3
(`mod::SodSpArtifactSlotKeepsExtra`); splitArmy's zero limit becomes 1; getSpecialTerrain with setup -1 reads hero 0
(direct write 0x4fd496); the object index read unsigned (`mod::ObjectIndex`: eraseObj 0x4aa82e and recordEraseObject
0x49c021, the AI puzzle tile 0x52cd26..0x52cd36); doEventArena's other answer (0x49e4ed) returns with no +2 and no mark.

**Development's artifact quests** (HiHooks 0x641890 / 0x641898): `adv::QuestArtifactsMissing` - with Development each
required copy needs an owned copy (a hero copy losing the first backpack entry, else the first body slot, of each found
artifact; the spell scroll is never removed), an empty list is never met; `QuestIsSatisfied` and the progress dialog use
it. SoD_SP's dialog chooses the text column by the dword at type_quest +0x04: the seer-hut byte and three bytes of
operator new's heap garbage after it (the constructor and type_quest::load write only the byte). Ours takes them as
zero; the stand zeroes the image's (`ai_turn_stand.h`), else a quest guard showed the seer's text.

**Stand.** `hdopt::LoadedInjections` keeps the A3 hooks and the direct-write sites (the direct writes are not in force on
the stand unless kept, see HD-S1); `EventBug` joins `PortedSodSpOptions`; Development's injections gain the quest pair.
Unit tests `SodSpAdventure_WogLithExits`, `_SmallFixes`, `_DevelopmentArtifactQuest`.

Runs (2026-12-20): `H3_HD_OPTIONS=Development=0` and `Development=1,EventBug=1` over Diff_ObjectVisits*, Diff_AiMove*,
Diff_AiValue*, Diff_AiEquip*, Diff_AiArrange*, Diff_E2E_HumanDays / HumanSpells, Diff_Pathfinder_*, Diff_TownBuy*,
Diff_HeroState_*, Diff_MapTownGate, Diff_CreatureBanks, Diff_Artifacts, Diff_VisitGen_*, HdStand_*, HdSodSp_*: in both
states the same failures, all as on master's stand: Diff_AiMoveVisits (Jedi Strikes Back exploreMode), Diff_E2E_HumanDays
/ HumanSpells (the image's timed events one more), Diff_Pathfinder_Magic (hero::fly), Diff_VisitGen_Pyramids (a spell
name; explained and put right 2026-12-25, `docs/status.md`); the group run faults in the image at 0x4e61b2 (hero::isMobile of NULL) in Diff_VisitGen_NetCombat / TownEvent
after Diff_E2E_* (master too; both pass alone and in the Diff_VisitGen group). The mod's changes noted on the stand:
the artifact slot's second dword 157, getSpecialTerrain's hero 0 16, splitArmy's limit 8, the maximum movement 216, the
arena's other answer 6, the WoG monolith exits 1-2, Development's artifact quests 1-3; EventBug, the spells' costs,
skuttleBoat's record, the 12-bit monster index, creatureBankEvent and the unsigned object index were not reached by the
stand's cases (the unit tests cover them). Off: the GOG sample (2 workers) 656 passed, 0 failed, 7 skipped, 0
order-dependent; h3_unit x86 142 / 0, x64 checks passed (h3_unit 141 / 0); callgraph_audit passed.

Open: crafted maps for EventBug, WoG monoliths and >= 0x8000 objects (the stand's user maps hardly reach them).

## Block A6: SoD_SP HeroFusion (2026-12-20)

Spec: `re/notes/hd-logic-specs.md` 5 "HeroFusion". Option 37 is `Options::SodSp::heroFusion` (`SodSpOptionField` case
37: a map's or save's lock sets it like the others); helpers in `mod/sodsp_fusion.h`: `HeroFusionOn` (the option with
SoD_SP loaded: the shipyard's and canLand's hooks), `HeroFusionSp` (and single player: the rest), `BlocksLanding`.

**The traits byte.** SoD_SP writes the Border Gate's (type 212) blocksLanding from the option at newMap / loadGame
entry and after a save's event. Ours keeps it as `SodSpSession::fusionTraits` (A2's field): `SodSpResetOnGameStart`
sets it from the option, `SodSpApplyLoadedEvent` again after the locks. The shared object table is not written:
`mod::BlocksLanding(type, tableValue)` returns the session byte for type 212 while SoD_SP is loaded and is used by every
reader of `cannotEnter` (hero::canLand and moveHero's tests in `adv/adv_step.cpp`, testPossibleDirections' push test,
enter_trigger's default and CanFlyOnTile in `adv/pathfinder.cpp`, the AI's danger grid and location value
(`adv/ai_move.cpp` CannotEnter), the keyboard's canLand (`play/human_turn.cpp`), the cursor (`ui/advmap/adv_hover.cpp`)).
The start-up write (0x41b79d, set only when on) needs nothing more: before a game nothing reads it.

**The guards** (each in the ported function): splitArmy onto the same army and slot returns without the window
(`ui/screens/split_window.cpp`); doEventHero skips heroSwap for a hero meeting itself (human branch; the AI branch and
the other cases still refuse); dispatchEvent's prison: a visitor standing on the prison (x, y; not z) frees no one, a
human gets SoD_SP's message (Lang `prison_fusion`, English text as default: `mod::PrisonFusionText`, host-settable);
doEventShipyard: the current player's current hero on the boat cell gets "cannot build" (before the trigger test, no
multiplayer test); getRandomLith's counting loop skips whirlpool exits holding a hero (the picking loop is not hooked,
so the draw is skewed as in SoD_SP); testPossibleDirections: a destination of type HERO is skipped when the current
player's current hero (`SearchWorld::currentHero`, a live pointer set by `PlaySearchWorld`) is in a boat and the cell is
water with a hero out of a boat on it; a Border Gate whose keymaster the current player visited skips the blocksLanding
test, else SoD_SP's other test reads advManager::getCell of the source record's address taken as a point: modelled as
cell (0, 0, 0), getCell's answer to an invalid point (the address decodes to a valid one only by chance), and a hero
there skips the direction (seen on the stand: God Eater III has a hero at (0, 0, 0)); validMove's hero arm (a boat
hero onto a hero out of a boat; a flier with normalMoveOnly checks its own cell, after restoreCell of the hero shown
there - SoD_SP's side effect kept); canLand at moveHero's two isFlying(1) calls and seedPosition's: a hero on a Border
Gate can land; the Angel Wings' fly level 3 also with HeroFusion onto a hero's cell (`AngelWingsFlyNext(destType)`).

**Stand.** `HeroFusion` joins `PortedSodSpOptions` with its 11 injections and the start-up write 0x41b79d (many tests call
InitializeAdvObjectTypeTraitsTable in the image, which rebuilds the table with the byte 0: the AI move test's danger
map differed until it was kept); splitArmy's HiHook 0x449b60 (a chain with
HD+'s link) gets SoD_SP's link alone (`InstallSodSpSplitLink`); an option run with HeroFusion=1 starts with the traits
byte 1 on both sides (`Start().session.fusionTraits`); Diff_Pathfinder_Tables compares the image's table with
`BlocksLanding`. Unit test `SodSpAdventure_HeroFusion`.

Runs (2026-12-20): `H3_HD_OPTIONS=HeroFusion=0` and `=1` over Diff_Pathfinder_*, Diff_AiMove*, Diff_ObjectVisits*,
Diff_SplitWindow, Diff_HeroMeeting*, Diff_AdvMapControl*, Diff_AdvMapHover*, Diff_HeroState_Movement, Diff_AiDangerGrid,
Diff_AiChooseDestination*, HdSodSp_* (29 tests; Diff_AiMoveVisits and Diff_Pathfinder_Magic skipped: they fail on
master's stand): off 28 / 1, on 27 / 2. Both states: Diff_AiChooseDestinationObjects (Save_a_dying_world's Angelic
Alliance throw at 0x434838: the image threw, ours refused; independent of the option). On only: Diff_AiMoveHero's AI-16
coverage assert (no cast in the water / rock ring layouts once the AI chooses otherwise; image and ours agree). The
mod's changes noted: the traits byte 33, a visited gate 946, the (0, 0, 0) test 82, the whirlpool count 8; the prison,
shipyard, heroSwap, splitArmy, validMove, canLand and Angel Wings guards were not reached (task HD-A6b). Off: the GOG
sample (2 workers) 656 passed, 0 failed, 7 skipped, 0 order-dependent; h3_unit x86 137 / 0 / 10 skipped, x64 checks
passed (h3_unit 145 / 0); callgraph_audit passed.

## Block A6b: HeroFusion's guards on crafted states (2026-12-20)

The guards A6 ported but the stand's cases did not reach, on crafted states:
- `Diff_VisitGen_HeroFusion` (diff_visit_targeted.cpp, target "HD-A6b HeroFusion"): the visitor's record put on the
  prison's own cell (a third of the time on the other level of an underground map), a human's shipyard visit with the
  current hero on the boat cell (or elsewhere), a human hero of the local player's team meeting itself (HeroFusion on;
  skipped otherwise). Required arms: the prison under a human's and an AI's hero. The stand hands SoD_SP's
  `prison_fusion` text (its loaded language pack: SoD_SP's std::string at +0x67468) to `mod::PrisonFusionText`, so the
  dialog compares in the Russian install.
- `Diff_AiMoveHero`'s validMove probe: next to another hero, one probe in three (its own stream) is a boat hero onto a
  water cell holding a hero out of a boat, or a flier (flyPower 0..2) moving by keyboard onto a hero; the mover's
  visibility and the source cell (restoreCell's side effect) compared, then both cells and records put back.
- `Diff_AiMoveHero`, a map's last round with SoD_SP loaded (its own stream): a hero wearing the Angel Wings whose record
  stands on a Border Gate steps onto a hero of its player put next to it. The flier lands on that hero's cell (both
  heroes there), so the three cells and both records are put back on both sides after.
- Unit `SodSpAdventure_HeroFusionSelfSplit`: splitArmy onto the same army and slot returns before the window.

Runs: `H3_HD_OPTIONS=HeroFusion=0` and `=1` over Diff_VisitGen_HeroFusion and Diff_AiMoveHero: all pass. Changes noted
with the option on: the prison under the hero 560, heroSwap with itself 558, a boat under the hero 67, validMove from a
boat onto a hero 2, the Angel Wings 3, the Border Gate blocks landing 10, the (0, 0, 0) test 82. Not reached: the
canLand overrides (0x480728 / 0x48087e / 0x56bb5c read the map cell under a flying hero, a Border Gate only between
restoreCell and obscureCell) and the search's boat-onto-a-hero skip (0x4b25b2).
GOG sample (2 workers) 657 passed, 0 failed, 7 skipped, 0 order-dependent; h3_unit x86 139 / 0 / 10 skipped, x64
checks passed; callgraph_audit passed.
## HD-R part 1: the options registry and the options in the game (2026-12-20)

Until now only the tests filled `h3::mod::Current()`: in h3_game every HD / SoD_SP option was off. The decision
(2026-12-20): real options in the game, no reading of the player's sod.ini / SoD_SP.ini, no import step.

**Registry** (`src/h3/mod/builtin_options.{h,cpp}`): one row per ported field of `Options` (23 SoD_SP, 11 HD), each
with its key, its Options field (pointer to member), its value in the group's shipped preset, `midGame` (the plan's
5.1 column; HD.SoD's guards and its question also mid-game), the layout group and the label / hint in English and
Russian (named after what the switch does when on, settings-ui.md 10.5). The rows form two built-in groups, declared
as packages of the existing mods' options store (`mod_store.h`; the manifest is built in C++ and validated by
`ValidateManifest` under a stand-in id, the real ids `sodsp` / `hd` are reserved for the game):
- `sodsp` (SoD_SP): the group's switch is `Options::SodSp::loaded` (the pack's fixes without an option); groups
  Creature growth, Overflows, Adventure map, Combat, Computer players, and Development as an advanced row.
- `hd` (HD Mod): the switch is "HD Mod is loaded"; its five Fix settings, and HD.SoD's always-on hooks as rows (the
  Town Portal question a normal row, the five guards advanced), all on in HD's preset.
Both groups start switched off (the default is the original); their start values and Defaults are the shipped presets
(`sodsp`: SoD_SP 1.19.3's SoD_SP.ini, checked against the stand copy; `hd`: HD's defaults). The combined presets
Original / HD Mod / HD Mod + SoD_SP (`ApplyBuiltinPreset`, `CurrentBuiltinPreset`) set both groups. Every row is a
`rule`, lockable. The store got `ModDecl::builtin` / `defaultEnabled`: built-in groups are listed first, ignore the
global "Mods on" switch, start off, and write `Enabled=1` only when switched on; a package's default preset is now
set directly at load (an inactive package took nothing through ApplyPreset).

**h3_mod.ini**: `[Mod.sodsp]` / `[Mod.sodsp.Rules]`, `[Mod.hd]` / `[Mod.hd.Rules]` (the store's sections: Enabled,
Preset, Custom, the values that differ from the defaults). A bad value is reported and the row keeps its start value.

**Applied to the game** (`src/app/mods.cpp`, not in the headless stands, whose tests set the options themselves):
`ApplyBuiltinOptions` at start-up and when a group switches, `ApplyBuiltinOption` on each change event of the store
(so a field a map's SoD_SP lock set stays as the map set it, for the session, as SoD_SP keeps its option bytes);
`mod::MultiplayerProbe` reads the game's mode (g_remoteOn of the net session, or the lobby's netProtocol 3: hot seat).
A new game (`App::NewMapWith`, `LoadGame`, `StartScenario`) ends the previous game's copy of the rules (a mid-game
change goes back to the menu value), applies a switch that waited, and takes the new copy (`ModsBeforeGame`):
the rules are fixed for the game from its start, `midGame` rows stay changeable in single player. A map's SoD_SP lock
shows its row locked ("Set by the map", `BuiltinLockedBy` through `ModStore::lockedBy`). NagaBank: the original reads
crbanks.txt once at start-up (before h3_mod.ini here), so h3_game keeps the table as read and redoes SoD_SP's step
(`game::ApplySodSpNagaBank`) for each new game (`BuildNewMapContext`).

**Not done here**: the options are not sent over the network (the store's rules are per game; since 2026-12-24 a save
carries them, `docs/save-extension.md`; SoD_SP's own save event carries its locks, which apply);
hd-d2's sound option fields get their rows after its merge (`BuiltinRows`, and the field lists of
`tests/unit/test_builtin_options.cpp`).

`tests/options_smoke.cpp` (ctest `options_smoke`): h3_game hidden on A Hard Journey, a new game through the menus,
three runs - no h3_mod.ini: "options: SoD_SP off" and no option change noted; h3_mod.ini with both groups on:
"options: SoD_SP on" and the new game notes HD.SoD's second clearEventRecords (the log lists `mod::Changes()` after
newMap); the window run (part 2) switches HD Mod on by a click and h3_mod.ini has it. Note for hand-written ini files:
a missing key is the declared default (off), not the preset's value - the game writes every value that differs.

Tests: `tests/unit/test_builtin_options.cpp` (6: the packages validate with every text in both languages; every
ported field has exactly one row and every ported SoD_SP option byte is a row; the store drives Current() - off at
start, a switch, single changes, the other group untouched, values kept while off; the combined presets; the ini
round trip with a bad value; the game's copy, the switch waiting for the next game, a map lock kept and shown).

## HD-R part 2: the SoD_SP and HD Mod tabs in the game's window (2026-12-20)

The two built-in groups are the first two tabs of the existing Mods window (`src/h3/ui/mods/mods_window.*`), opened
as before from the main menu's button and the system options window's (settings-ui.md 10.2: like System Options).
Each tab is generated from the registry: the combined set row "Game options set" (Original / HD Mod / HD Mod +
SoD_SP / Custom, arrows; greyed in a running game, its hint says why), the group's switch ("SoD_SP on" / "HD Mod on",
the group's own texts `switch.label` / `switch.hint`), the group's preset row (its shipped values, Custom after a
change; Defaults = the chosen preset), the rows by group with their Russian / English labels and hints (the first
sentence in the status bar, all of it on a right click), the gold mark on a row that differs from the original,
"Show advanced options" for HD.SoD's guards and SoD_SP's Development. A switched-off group shows its message ("SoD_SP
is off: the game plays as the original..."). In a game the balance rows are greyed ("set at the start of the game"),
the `midGame` rows stay live in single player, and a row a map's SoD_SP lock set says "Set by the map"
(`ModsWindow::NeedsText` asks `ModStore::lockedBy`). Every change writes h3_mod.ini at once. Screen check:
`h3_options_smoke --window` (the HD Mod tab, its switch clicked, the ini written); a screenshot of the SoD_SP tab was
looked at by hand (the rows, the set, the switch, the message, Defaults and Return in place).


## Block D2: HD's sound settings (2026-12-20)

Handlers and HD's bytes: `re/notes/hd-render-system.md` 2.6 (corrected here: the
launched samples' maxTime is -1, not edx as left; open's `[vtable + 0x2c]` is patcher_x86's default-function getter).
Fields of `Options::Hd` (default off = the original); registry rows: HD-R's, after the merge.

| Option (stand name) | Injections | Ours |
|---|---|---|
| `asyncSounds` (HD.Option.AsyncSounds) | 17 addresses (18 rows): the waits' and loadPlaySample's hooks, castSpell's / attackWall's call-site hooks and NOPs, open's music call, H3WavFile's release slot | `av/sound_manager.cpp`: WaitSample, ClearMemSample, WaitEndSample return at once; LoadPlaySample = the battle state + LaunchSample(name, -1, 3), no sample back; `NoteSampleRelease` (called by `Av::DisposeSample` before each release): 1 -> 2 on a "battle*" sample; `av::HdBattleMusicState` / `HdSkipCombatMusic`. `combat/cast_spell.cpp` ScatterObstacles: no OpenSoundResource / WaitResourceSound / CloseSoundResource, LaunchSound per placement. `ui/combat/combat_missiles.cpp` WallShotFrames: the hit sample by `CombatScreen::launchSound` (new), no waitSound. `app/combat.cpp` battleOpened: startMP3 of the combat music skipped while the state is 1 |
| `musicPatch` (HD.Option.MusicPatch) | 0x684af8 | nothing: HD writes 44100 Hz / 16 bits / stereo over the ENG exe's 22050 / mono, which is the GOG reference's (and ours') format |
| `newSoundLibs` (HD.Option.NewSoundLibs) | 0x599b31 | nothing: the Miles version check our playback does not have |

Found on the way (HD's, no effect): the castSpell NOPs also skip TPickANumber's destructor (a leak of its buffer per
Quicksand / Land Mine cast); the attackWall NOP also drops `pop esi` / `pop ebx`, so attackWall(wall, levels) returns
with its caller's registers wrong - its one caller (ENG 0x445be0) pops its own right after. The state 2 path (the
combat music restarted by HD.UI.HiRezCore's combatManager::main hook with HD's own rand) starts the battle's
music when the opening sound has ended: launchSample's waiter thread releases the sample itself (clearMemSample inlined,
ENG 0x59aa9d); ours: `av::HdStartsCombatMusic` (2026-12-25; before, a battle with HD on had no music).

**Tests.** Stand `HdSound_AsyncSounds` (tests/difftest/hd_diff_sound.cpp): the image's loadPlaySample (7 names / music
volumes / start states), the waits and clearMemSample (on), H3WavFile's release through the image's vftable slot (5
cases) with the injections kept and undone, the image's callees trapped and written as the lines ours' fakes make
(tests/hd_sound_fake.h); HD's state at HD_SOD.dll +0x116b30 against ours: 27 cases equal in both states.
`HdSound_MusicPatch`: off 22050 Hz mono, on 44100 / 16 / stereo = `SoundState`'s defaults. Unit `HdSound_*` (3).
Option runs `H3_HD_OPTIONS=HD.Option.AsyncSounds=0` / `=1` over Diff_CombatAttack_CastSpell, _Siege,
Diff_CombatHuman_AreaSpells: 3 passed, 2 skipped (the screen sequences: GOG only) in both - the game state does not
change. (The first run's filter had `Diff_CombatLoop$`, which the stand's substring filter does not match; run again
with Diff_CombatLoop, _Loop_Biased, Diff_CombatStart and the Diff_CombatHuman_ tests: 7 passed, 3 failed, 1 skipped
in both states, the same failure lines - Diff_CombatLoop / _Loop_Biased / CombatStart's ENG/GOG cases of HD-S4.) Not compared against the image: castSpell's / attackWall's call sites in a visible battle (the
screen tests that run them silence every sound call, on GOG too, and do not run on the stand); ported from the asm and
HD's bytes read on the stand (`H3_HD_IMAGE_DIFFS`).

## Block A6c: HeroFusion's canLand overrides and the search's skip (2026-12-20)

Why A6b did not reach them: moveHero's two canLand calls (0x480728 in the HERO case,
0x48087e in the default case) read the cell under the hero *before* it moves, and only when the flier's route ends at
the step (`!isFlying || atTarget`); in play that cell shows HERO (obscureCell), so type 212 there needs a hero off its
record. seedPosition's call (0x56bb5c) reads the hero's cell after restoreCell, so a flier standing on a Border Gate's
entrance reaches it in play (the synthetic worlds only drew that state about once in 400 searches). The search's skip
(0x4b25b2) needs a hero out of a boat on a water cell, which play does not make. Crafts (own streams, both sides):
- `Diff_AiMoveHero`, A6b's Angel Wings step (now every player of a map's last round, not one in two): two in three
  also show the flier's own cell as a Border Gate entrance and end its route on b (0x480728); half of those show an
  entrance of an object one cannot enter (Resource, Artifact, ...) over b (the default case, 0x48087e). step() runs
  moveHero only, so nothing is visited; the cells and records are put back as before.
- `Diff_Pathfinder_Synthetic` / `_AiSynthetic`: one world in six, the searching hero out of a boat flies (flyPower or
  the Angel Wings) from a Border Gate's entrance (0x56bb5c); one in four, the current player's current hero
  (`SearchWorld::currentHero`, the image's playerData +4, now written for synthetic worlds: -1 otherwise) is in a boat
  and 2..7 water cells hold heroes out of a boat (0x4b25b2).
- Found on the way (test harness): a world whose buildPath ours refuses (a wrapped cost's cycle) went on with the
  image's path from the previous call and ours from the refused walk; the craft's worlds showed it (path size 0/2). Such
  a world is now dropped after the refusal, as a refused seedPosition already was.

Runs on the stand over Diff_AiMoveHero, Diff_Pathfinder_* and Diff_VisitGen_HeroFusion: HeroFusion=0 and =1 both 10
passed. With 1: "canLand on a Border Gate" 183 (9 HERO-case steps, 4 default-case steps, the rest seeds), "a boat onto a
hero's water cell" 3619, and A6b's changes as before.
## Block T1: Diff_CombatStart's order dependence on the stand (2026-12-20)

Bisected (`H3_HD_OPTIONS=QCoverflow=0`, the stand's Diff_Combat list in halves, then a
snapshot of the image's .data at the start of Diff_CombatStart alone and after Diff_CombatLoop): Diff_CombatLoop's
commanded battles write g_config's combat options (ENG 0x6987a8 +0x3c auto creatures, +0x40 auto spells, +0x44
catapult, +0x48 ballista, +0x4c first aid tent; `human_stand::WriteOptions`) and left the last battle's values. Diff_
CombatStart runs with g_goSolo on, and `(m_autoCombatOn || g_goSolo) && m_combatAutoSpells` gives a human side's first
action to the AI's spell choice (combatManager +0x3c nextAction 1, extra the spell): "it 10 ... cm+3c 01/00", the RNG
after it, and later the image's fault in getAIValue under TCombatResultsWindow. The GOG suite never showed it (its
workers order the tests by time; not looked into further). Fix: Diff_CombatLoop puts the options back at its end, and
Diff_CombatStart turns them off for its run (a fresh process's and ours' values) and restores them after.

Runs: the stand's full Diff_Combat list twice: Diff_CombatStart shows in both exactly what it shows alone - the 6 arrow-
tower cases (action 7) that fail on the plain ENG image too (ENG/GOG), no image fault.
GOG (both blocks): Diff_Pathfinder_*, Diff_AiMoveHero, Diff_CombatLoop*, Diff_CombatStart, Diff_CombatTargeted,
Diff_CombatHuman_*: 19 passed; h3_unit x86 151 / 0 / 1, x64 checks passed. D2's GOG sample: 657 / 0 / 7, 0 order-dependent.
## Block B0: the UI test pilot (2026-12-21)

Handlers decompiled on a scratch copy of
`Reference/HD_Stand/ui_research/ghidra` (program HD_SOD.dll at 0x01000000) with `HdPlusProbe.java` (`dec`, `asm`;
`asm` now makes a function at a bare label in memory, as `dec` did: 0x010b2870 is one).

### The UI test method for B1-B6

HD's UI hooks call the image's own window code (bitmaps, dialog items, the bottom view), so the stand compares at
the narrowest level where both sides do the same thing, in this order of preference:

1. **Pixels of HD's handler.** When a handler only draws into a bitmap (the grid, a frame, a shadow, a font fix),
   call HD's handler itself on the stand (`GetModuleHandleA("HD_SOD.dll") + rva`; a LoHook handler is
   `int __stdcall (hook, context)`, a HiHook's takes the hook first and the original's arguments) with the image's
   globals it reads pointed at stand-ins: the window manager (ENG 0x6992d0) whose +0x40 is a Bitmap16Bit over a test
   buffer (`RefBitmap` of hd_diff_ui.cpp: width +0x24, height +0x28, pitch +0x2c, map +0x30), the channel masks
   (ENG 0x694db8 / 0x694db0 / 0x694db4 = 565: `<Graphics.Mode>` 0-3 is 16 bpp, HD.True32 is not involved because only
   its own injections draw in 32 bits), HD's own variables through its store (`thiscall HD_SOD+0x4b30(*(HD_SOD+0x1167c4),
   name)` -> `int*`, the same call HD's code makes: set the run-time toggles, `HD.DrawMapGrid`...) and HD's view growth
   (HD_SOD 0x01116b2c / 0x011168a4: 0 for 800x600 without `UI.HiRezCore`; the reference install's 907 / 467 too).
   Ours draws into a `Bitmap16::Reference` of a copy of the same random screen; every pixel compared. Restore every
   global after the call. Example: `HdUi_MapGrid` (tests/difftest/hd_diff_ui.cpp).
2. **The state HD's handler leaves**, where its drawing goes through the window system (dialog items, fonts, the
   bottom view's widgets): trap the image's callees the handler reaches (`calltrap::Traps`, as hd_diff_sound.cpp
   does: mouse manager, updBottomView, timeGetTime...), give it a stand-in advManager buffer at ENG 0x6992b8, run the
   image's caller with the injection kept (`hdstand::OriginalWith({inj})`) and compare what it left (advManager
   +0x398..+0x3a8: the bottom view override, the deadline minus the clock, the icon type and value, the text; the
   widget ids and rectangles it created) with ours' `BottomViewState` / widget specs. Pixels of the original's own
   drawing of that state are already compared on GOG (Diff_AdvWindow and the uitest scenarios: same code on both
   builds), so a state match plus the GOG pixel tests covers the screen. The GOG UI stand (ui_stand.h) has GOG
   addresses only; moving it to ENG is not needed for B0 and is the fallback if a block meets a handler that builds
   its own window.
3. **Strings** for hover and status texts (compare the text, not its drawing).

Running: `H3_HD_DIR=<...>\Reference\HD_Stand\game_logic`, `H3_ORIGINAL_DIR`, then
`build\Release\tests\h3_hdstand.exe HdUi_` at Idle priority under a watchdog (`H3_AV_MUTE=1`). A UI option is a
field of `Options::Hd` (or SodSp) with its injections in `hdopt::PortedHdOptions` (tests/difftest/hd_options.h) and a
registry row (section `adventure`, `interface`, ...: `BuiltinRows` + the field list of
tests/unit/test_builtin_options.cpp). HD's run-time toggles that are not ini settings (`HD.DrawMapGrid`) are not
options: a session variable in `h3::mod` (`HdDrawMapGrid`).

### Part 1: HD.UI.MapGrid (done)

- HD: `UI.MapGrid == 1` installs LoHook 0x40f509 (handler 0x01037ce0). 0x40f509 is completeDraw's join after the
  river / road / underlay passes (the puzzle map's `jnz` lands there), before the object shadows: the grid is under
  the objects and the shroud. Handler: while `HD.DrawMapGrid` != 0, `DrawShadow` (ENG 0x44e2c0, ours
  `Bitmap16::Darken`) of the rows y = 40, 72, .. < dy + 552 (x 8, width dx + 592, height 1) and then the columns x =
  32, 64, .. < dx + 600 (y 8, width 1, height dy + 544) on the window manager's screen; returns 1.
- `HD.DrawMapGrid` starts at 0 and is flipped only by HD's adventure-map popup menu (0x0101b490, button 0xf
  "mapgrid.def", listed when `UI.MapGrid` is 1), which `HD.UI.Ext.AdvMgr` bits 1 / 2 install (0x408710 -> 0x0101da00,
  0x4089dc -> 0x0101d850): block B3 brings the button. Until then the option only installs the drawing.
- Shipped: `#default#sod.ini` has no `UI.MapGrid` (0; `#default#default.ini` has 1): the row's preset value is off.
- Ours: `Options::Hd::mapGrid`, `mod::HdDrawMapGrid()`, `ui::advmap::DrawMapGrid` called by CompleteDraw at the same
  place; row `mapGrid` (section "Adventure map"); `hdopt::PortedHdOptions` lists 0x40f509.
- Tests: stand `HdUi_MapGrid` - HD's handler against ours, 12 screens (800x600 and 1707x1067 with HD's growth, the
  toggle off and on, three random screens each), every pixel; unit `HdUi_MapGridToggle`.

### Part 2: HD.UI.AdvMgr.SkipMapMsgs (visit logic done 2026-12-21; the status bar and options check box open)

HD.TE's installer 0x010ba530 (always, no setting; the handlers read `HD.UI.AdvMgr.SkipMapMsgs` at run time, HD's
default 1, the reference install's sod.ini 1):
- 93 call-site HiHooks on the visits' `CALL normalDialog` (ENG 0x4f6c00, `__fastcall (text, style, x, y, t1, s1, t2,
  s2, par, time, t3, s3)`) -> 0x010b2870. With the variable 0: the original call. Else: HD's two
  type_dialog_icon records (0x01119d54, 0x01119d4c) are emptied (two String inits, +0x28 = -1, +4 = -1, +0 = -1) and
  set from (t1, s1) / (t2, s2) where not -1 (type_dialog_icon::set ENG 0x4f5540, GOG 0x4f4eb0, ours
  `DialogIcon::Set`), mouseManager::TurnOn(1) (ENG 0x50d7b0 on 0x6992b0), then by the return address:
  0x4a4b7a / 0x4a4b34 sprintf(0x0110be14, row 0x51 of the table at *(0x6a6cb0)+0x1c); 0x4a7a00 (d54 +0x28 = 0,
  *d4c = -1; 0x0110be1c, row 0x6c); 0x4a53e8 / 0x4a5517 (icon set(9, the spell id the code patch 0x4a52b9 stored),
  the text's first line, type 0x7d9, value 0); 0x4a5bee (0x0110be44, row 0x5d, t1, s1); 0x4a7e25 (icon set(0x14,
  skill * 3 + 3), first line, 0x7d9); 0x4ac21d (fixed string 0x010fcf3f); 0x4ae34c (0x0110be2c with *(0x67dcf0 +
  0xc0)); 0x4a3f65 / 0x4a411c (0x0110be24, row 0x3f); 0x4a34a1 / 0x4a3361 (magic well / spring: "PSKILL.def",
  d54[0] = 1000, d54 +0x28 = 5, the points (x2 at the spring) minus the hero's +0x18 word, row 0x184 of
  *(0x6a5dc4)+0x1c, type 1000); 0x49f536 / 0x49f1fa / 0x49f2fb (fixed string 0x010fcf4d). Every other site calls
  normalDialog with t3 = -1, s3 = -770, which HD's HiHook on normalDialog (0x010b3080, applied in the dump) turns into
  the generic line: t1 == -1 ? status(text, -1, s1) : status(the text's first line, 1000, s1).
- status(text, type, value, 7000) = 0x010b1fe0: advManager +0x398 = 6 (kResMsg), +0x39c = timeGetTime + 7000,
  +0x3a0 = type, +0x3a4 = value, +0x3a8 = text, updBottomView(1, 1, 1).
- HiHook 0x450ef0 (TBottomViewResourceMessage's constructor) -> 0x010b20a0: types 0..6 the original; else HD's layout
  of the two icon records (types -1, 1000, 0x3f0, 0x7d9; Reference/HD_Stand/ui_research/handlers_te.c line 1309).
- LoHooks: 0x4a17b7 -> 0x010b1ea0 (a creature generator of cell type 0x11 / 0x14 whose creature is in the table and
  that is not a free-joining one with creatures present: TurnOn(1), continue at 0x4a1917, no question);
  0x4a42e9 -> 0x010b1fa0 (refugee camp: to 0x4a4370); 0x4aa2b4 -> 0x010b1f60 (war machine factory, text 157: to
  0x4aa2f5).
- The system options window: 0x5b1aa0 -> 0x010b3200 (check box 0xf2 = SkipMapMsgs ^ 1, text at 0x5b2dd5 "Show object
  messages" / Russian), 0x5b3450 -> 0x010b3260 (the click writes the variable and the ini).
- Test (method 2): the visits' cases on the stand with the 93 hooks kept and the callees trapped (the mouse manager,
  updBottomView, timeGetTime), a stand-in advManager; compare the bottom view fields and the dialog log with ours.

Done (2026-12-21):
- 94 hooked sites, not 93 (the injection map's 99 HD.TE rows: 94 call sites, three LoHooks, two code patches); all
  are message boxes of type 1. 0x4a4b7a / 0x4a4b34 / 0x4a411c / 0x49f2fb are handled by 0x010b2870 but not hooked.
- `Options::Hd::skipMapMessages`, row `skipMapMessages` (section adventure, NOT shipped until the status bar shows
  HD's line: without part 3 the messages would vanish). Ours: `Visit::MapMessage(engSite, ...)` at each hooked site
  (src/h3/adv/object_visit_hd.cpp; site 0 = an unhooked call, the plain box), the special cases above 1:1 (the
  well / spring points use g_currentPlayer's current hero, `getIntelligencePower` and `_ftol` as HD does);
  `Visit::HdSkipsQuestion` for the three LoHooks (dwelling: kind 0x11 / 0x14, creature < 150, skipped unless a
  level-0 creature with creatures present; refugee camp; war machine factory). The line is recorded as
  `HdStatusRecord` (-140: type, value, both icons' resource / qualifier, the first icon's frame where it is not
  type_dialog_icon::set's own, its sprite and caption) and passed to `VisitWorld::hdStatus` (the host; not wired yet).
- Test: Diff_ObjectVisits on the stand with `H3_HD_OPTIONS=HD.UI.AdvMgr.SkipMapMsgs=1` and `=0`: the 99 injections
  kept in both states and HD's variable set (hd_main.cpp); the image's status function 0x010b1fe0 trapped and
  recorded the same way (diff_object_visit.cpp `hdline`), normalDialog's entry (the stand's) calls HD's own
  0x010b3080 for the generic line. The dialog logs and the whole game state after the visit are compared.
- Open (part 3): TBottomViewResourceMessage's hook 0x010b20a0 (HD's layout of types -1 / 1000 / 0x3f0 / 0x7d9) in
  ui/advmap/adv_window.cpp, `VisitWorld::hdStatus` in the app (adventure.cpp, ai_turn hooks: advManager +0x398 = 6
  for 7000 ms), the system options check box 0xf2 (label, frame = option ^ 1, the click toggles and saves the option,
  the right-click popup); then ship the row on as HD does.

## Block B1 part 1: HD's combat screen conveniences (2026-12-21)

Handlers decompiled with `HdPlusProbe.java` on a scratch copy of
`Reference/HD_Stand/ui_research/ghidra` (C in `Reference/HD_Stand/ui_research/handlers_te.c`, lines 1648-2420).
All the hooks below are HD.TE's and are installed only under `HD.UI.Ext.CombatMgr & 2` (the reference stand: `1 , 1`,
all installed). Several share an entry with other modules: doCombat 0x4ad160 (SoD_SP, HD+), doSpellAI
0x422f20 (HD+), main 0x473a00 (HD.SoD, HD+, SoD_SP), 0x4786b0 (SoD_SP); checkWin's 0x475c20 is alone (it is the
injection in `hdopt::PortedHdOptions`).

### The quick finish (logic, ported)

HD's variables (HD_SOD rvas): finishing 0x119eb4, "mine" player 0x119aa8, "other" player 0x119ab0, mine hero
0x119994, other hero 0x119ccc, other is human 0x119cd8, the reach overlay 0x119da4.

- doCombat HiHook 0x4ad160 -> 0x010b3580 (RET 0x30): clears the state; picks "mine" = the local human's side
  (getPlayerID 0x4ce6e0; the left hero's owner, then the right player), else the human side, left first; "other" =
  the opposite player, `otherHuman` = isHuman(other). If mine is the left hero: advMgr+0x398 = 3 and
  updBottomView(0,1,1) (not ported: adventure code). **AskQB**: `g_remoteOn` (0x69959c) && quick combat (0x6987cc)
  && `HD.Option.AskQB` && mine && !otherHuman -> normalDialog(GENRLTXT line 0x23f + "?" (line 0 if the table is
  shorter), type 2); not Yes -> quick combat 0 for this battle, the original, quick combat 1 again.
- combatManager::main HiHook 0x473a00 -> 0x010b3e70 (RET 0xc): key down Q (scan 0x10) with mine && !otherHuman && quick
  combat 0 -> normalDialog(HD's text `QuickFinishBattle`, type 2); Yes -> finishing = 1, quick combat = 1 (the rest of
  the battle runs hidden: the AI plays every stack). After the original: if it returned FORWARD (2, the battle
  closed): clear the old hex list (ENG 0x696a08), writePrefs (0x50c370), and if finishing: finishing = 0, quick combat
  = 0, writePrefs again.
- checkWin HiHook 0x475c20 -> 0x010b4f20: quick combat && finishing && round (cm+0x13d6c) > 30 -> finishing = 0, quick combat
  = 0, round = 1 (the battle comes back to the player), then the original.
- doSpellAI HiHook 0x422f20 -> 0x010b3430: no spell this round, not tactics, the current stack not a siege weapon
  (flag 0x40), the AI would cast for the side (no player, not a human by game::isHuman, auto spells under auto combat
  or the solo seat, or quick combat), the side's player human (game::isHuman, not the battle's notAi copy the
  original reads), and finishing: cm+0x3c = 0, return 0 (no spell for the human's hero while finishing).
  HD tests all of EAX after `call 0x4ce600` (`test eax,eax`) where game::isHuman sets only AL: EAX still holds the
  player index times 45 (`lea eax,[eax+eax*4]; lea eax,[eax+eax*8]`), whose upper bytes are non-zero for players 6
  and 7 (270, 315). So HD takes players 6 and 7 as human whatever their flag: a quick finish also skips the spell
  turns of a computer teal / pink side. Ours emulates it (`HdQuickFinishSkipsSpellAi`); found by the stand test.
  The doCombat handler stores the result as a byte, no such effect there.

Ours: `src/h3/combat/hd_quick_finish.{h,cpp}` (state `HdQuickFinishState`, all under
`Options::Hd::extCombatMgr`, AskQB under `askQuickBattle`); calls in `app/combat.cpp` (battle entry, AskQB,
refresh of the hidden flag at the end), `ui/combat/combat_manager.cpp` (Main wraps the original main),
`combat/battle_loop.cpp` (CheckWin), `combat/ai_retreat.cpp` (DoSpellAi). Our battle's hidden flag is fixed at the
start (`BattleField::hidden`), so `HdRefreshHidden` recomputes it from the stored `HiddenBattleInput` whenever HD's
quick-combat word changes; the end-of-battle reset is applied after the results window, as in the original where
doVictory runs inside checkWin before HD's reset in main.

Texts: `QuickFinishBattle` is HD's (`#en.ini` "Finish with {Quick Combat}?", `#ru.ini` Russian); ours has the English
text only (`kHdQuickFinishBattleEn`) until HD's language files are read (group D).

Tests: unit `HdCombat_QuickFinishSequence`, `HdCombat_DoCombatSides`; stand (method 1: HD's handler called directly,
callees trapped) `HdCombat_QuickFinishCheckWin`, `HdCombat_QuickFinishSpellAi`, `HdCombat_DoCombatAskQb`,
`HdCombat_QuickFinishKey`, and the print test `HdCombat_CursorShadowBytes`.

### HD.UI.CombatMgr.CursorShadowAlwaysOn (ported)

combatManager::open saves g_config.showCombatMouseHex (0x46262e `mov ecx,[0x698810]`), clears it (0x462636) and puts
it back only on the visible path (0x462be5), so the original leaves the hex shadow option off after every quick combat
(until the player sets it again; writePrefs saves the 0). HD NOPs all three (the stand shows 6 + 9 + 5 bytes of 0x90,
checked by `HdCombat_CursorShadowBytes`). Ours: `Options::Hd::cursorShadowAlwaysOn`, `StartGlobals::mouseHexCleared`
is not set with it (combat/battle_start.cpp OpenBattle); app/combat.cpp now applies `mouseHexCleared` to g_config
(it was recorded but not applied: the original's clear was missing in the app).

### Not ported (left for part 1b / later)

- Bit 2's mouse parts (UI): the Ctrl / Shift reach display (main's key up / down, the helper 0x010b3cb0,
  drawBackground HiHook 0x4939d3 -> 0x010b3a00, processNextAction 0x010b3c20 clears the flag 0x01114944 during an
  action), the two-hex hover shadow (updateMouseGrid 0x493f10 -> 0x010b4570), the attack hexes
  (checkSetMouseDirection 0x474330 -> 0x010b4a40), the pointer reset on mouse move in tactics (main: msg 4 ->
  SetCursor(0,0) via 0x50cea0).
- The tactics stack pick (main, msg 0x200 / 0xc, quick combat 0, tactics, the side's player a local human): a click
  on an own stack (0x464380 square, 1..0xb9; 0x4e7230 creature; not the current one; type not 0x91-0x94 / 0x96)
  sends {0x200, 0xd, 0x8fc} (the Wait button) to the original main until that stack is current, redraws the whole
  screen and swallows the click.
- doCombat's bottom view for the local left hero (adventure code, another worker's files).
- HD.Fix.Cosmetic's combat part (22 patches 0x46b2ce..0x46bbc4: button positions in the combat bar ctors and the
  pictures hd_cbar.pcx / hd_copla.pcx) and HD.UI.Ext.CombatOptionsDlg (0x46df00 -> 0x01020870, 0x46f300 ->
  0x01020d10, LoHook 0x4f0506 -> 0x01021870; defs somain / soload / sorstrt): the pictures load since block D1.
- UI.Battle.ShowAlwaysHeroInfo: hooks 0x46c9c0 and 0x473a00, installed on a screen wider than 955 ("Block C4").

## Block D1 part 1: HD's loose files (2026-12-22)

Ours: `res/overlay.*` (the index and the .bmp decoders), asked by `res/loader.cpp`.
Options `Options::Hd::commonFiles`, `defFallback`, `lodNotFoundOff`, all three in HD's preset.

**The index** ("HD.Files", `_HD3_.dll`'s FileTree): filled once at start, folder by folder, file name -> path, names
compared without case; a later folder replaces an earlier one's path. The order: `_HD3_Data\Common`;
`Common\Fix.Cosmetic` (with HD.Fix.Cosmetic); `Common\Rus.Fonts` (`_HD3_.dll` 0x10073360: SoD, HD.Language begins with `#ru`);
`Compability\<exe version>`; the `<Packs>` in their order. A lookup drops the path in front of the name
(0x1006a910). Our app has them all but `Compability` (since 2026-12-26: Fix.Cosmetic, about 25 archive names, follows
`Options::Hd::cosmetic`; Rus.Fonts follows `commonFiles` on a Russian game; checked against the real HD's pictures of
the system options and the save window). `Compability\#sod_ru` holds only the archives h3ab_*. The packs are part 2.

**The hooks (always on in HD):**

| Hook | Handler | What it does |
|---|---|---|
| GetBitmap816 0x55aa10 | 0x01014510 | cache; then the name's first 12 characters with the last three replaced by `bmp`; a readable 8-bit .bmp is the picture, else the original function |
| loadBitmap16 call 0x55b22a in GetBitmap16 | 0x010146d0 | the same name rule after the cache; 24-bit .bmp only |
| GetSprite 0x55ca26 (after the cache) | 0x01015270 | the file of the DEF's own name; `""` and `".def"` mean default.def; else the archives |
| fopen 0x619691 | 0x01014420 | any name the index holds: the loaders' "file on disk" branch reads HD's file (cham.fnt). `rmg.txt` -> HD.File.RMG is part 2 |

**The .bmp decoders** (0x010d68b0 8-bit, 0x010d3e30 24-bit): "BM", no compression, the exact bit count (a 32-bit file
is refused), positive sizes (a top-down picture is refused); rows padded to 4 bytes; the palette always read at 0x36
and always 565; resource type 0 (8-bit), so the colour cheat skips these pictures. The 24-bit one stores pixel (x, y)
at `y * width + x` while the row size is padded: an odd width comes out slanted. Reproduced.

**What Common replaces:** 7 archive names (crdeflt.DEF, default.def, GARRIPOP, HPSRAND4, SCSelBck, TRARROWL,
TRARROWR); every other file only adds a name. Two of its .bmp are 24-bit (HD_TPMag, HD_TPMa4), the rest
8-bit. 17 have names past 12 characters (advmap_*, aresbar*...): the hooks' cut name never finds them, HD's own code
opens them.

**HD.Misc.Misc, GetSprite part** (0x55c9c0 -> 0x010147d0; the message calls 0x55caa4 / 0x55cb23 do nothing): a missing
DEF is default.def. A DEF just loaded gets frames of its first group swapped when the wrong one is there: spells.def
3 <-> 5 (Sp04VwEr), CPRSMALL.def 62 <-> 63 (CPrS060N), FlagPort.def 19 <-> 39 (Flag088S) and 14 <-> 40 (Flag050I).

**HD.Fix.LodNotFoundExeptionOff** (0x55a5e6, 0x55a6a1): a missing additional archive is skipped; a missing required
one (h3sprite.lod / h3bitmap.lod) still stops the start.

**Not reproduced (HD reads undefined memory or never returns):** a .bmp cut short (ours: zeros), a DEF of the three
fixed names with fewer frames, no default.def anywhere (HD calls itself without end; ours: no sprite), HD's kept
default.def pointer after its release.

**In the app** the three options are read from h3_mod.ini before the archives open (`App::ApplyFileOptions`). A switch
in the running game reaches what is loaded after it. Without `_HD3_Data` the index is empty; with the HD group off the
loaders never ask it; the diff tests have no overlay at all.

**A missing picture with the spell book on** (ours, not HD's): `SpellbookWindow` asks `res::HasPcx8` for both pictures
and opens the original's book without them. HD goes the original's "could not find" path instead: a message and the
placeholder picture under its 24-spell layout.

Found on the way: HD's tp_sel.def has an empty frame with size 0, which our DEF parser refused; the original loads it.
Fixed in `res/def.cpp` (a size-0 frame is refused only when it has pixels to copy from undefined memory).

An h3_mod.ini written by an earlier build with the HD group on has no value for the new rows, and the store reads a
missing value as off (`ModStore::ApplyIniValues`): the player picks HD's preset again to get them.

Tests: `tests/difftest/hd_diff_resources.cpp` on the 16-bpp stand, both states, 0 differ: HdResources_Index (18594
names), _Bitmaps (1324 loads; 114 of Common's 131 pictures through HD's hooks), _Sprites (452 loads, the frame fixes and missing names among them), _Font,
_CraftedBmp (300 made files: depths, odd widths, refused headers), _LodNotFound (6144 sets of missing archives). Unit:
Overlay_*. In the game (hidden window, HD group on): the book opens with HD's 800 x 600 picture.

## Block D1 part 2: the packs and the text fixes (2026-12-23)

Ours: `res/lodset.*` (`AddPackFolder`), `res/overlay.h` (`LooseFiles`: the packs' index over Common's), `res/loader.cpp`,
`mod/hd_packs.*` (the packs as entries of the Mods window), `app/{mods,game_data,app,campaign,new_game}.cpp`.

**H3.LodTable.dll** (102 injections; SoD_SP's pack brings it): 101 of them only put the address of its own table in the
place of the original's: the archive objects 0x69d8a8 (8 of 400 bytes) -> +0x20db8 (1000), the lists 0x69e570 (4 modes x 3
of `{count, items}`) -> +0x14778 (arrays of 1000, the same contents). The LoHook 0x4eea79 in oldmain (-> +0x15a0) goes over
`<Packs>` and gives each folder to +0x1310:
- a file (no folder, no subfolders) counts when the text after its last dot begins with `lod` or `pac`, in any case
  (`.lodx` too); a name whose only dot is the first character does not;
- LODFile::open of `GetFullPathName(<bare name>)`, that is a path in the current folder. HD's fopen hook takes only the name
  from it and opens the path HD's index has for that name. So two packs with an archive of one name both open the later pack's
  (the earlier one's is never read), and a name the index leaves out (a leading dot) does not open;
- what does not open is left out and its number is used again; the first number is 9 (the counter starts at
  8 and is raised before use), the last one that gets into the lists 999. HD's exe has 512 open files in its C library,
  so it stops earlier in fact;
- the number goes to the front of the sprite and the bitmap list of all four modes, not of the mixed one: the archive opened
  last answers first, inside a pack too (files in the folder's order: by name on NTFS).

**When.** earlySetup has read the game's tables (`*traits.txt`, `crbanks.txt`, the texts) before oldmain opens the packs: a
table in a pack's archive changes nothing. A loose file counts from the start, the tables included.

**Loose files.** The packs' folders follow Common's in HD's index, in the `<Packs>` order; the later one wins for each name.
The fopen hook 0x619691 answers every fopen of the game by the file's name alone: the loaders' disk branch, the game's own
archives (a loose `h3bitmap.lod` in a pack is opened instead of the game's), maps, saves and `maps\*.h3c`. There is no way
back when the index's file does not open. A pack's `.pcx`: the probe is an fopen and passes, but the picture's reader opens
the game folder's path through kernel32 and does not find it: a 0 x 0 picture. Reproduced; no known pack has one.

**HD.Fix.Crit.TextFilesBugs** (HiHooks; only on a file just loaded, one reference):
- GetText 0x55bfe0 (-> 0x010349f0), `genrltxt.txt`: the reference is GetText("GENRLTXT.RUS"), a file of Common, kept in the
  cache. Fewer lines than it: the message RunWithAB and shutDown. Each line whose order of `%s` and `%d` differs takes the
  reference's line (past the reference's end: its first line). `%%`, `%i` do not count.
- GetSpreadsheet 0x55c2b0 (-> 0x010353b0; it faults on a table that does not exist, ours returns none), `crtraits.txt` with more than 25 columns: the column whose cell in row 1 begins with
  "Plural2" (at c) is moved right by exchanging neighbours from c - 1 while the column is below columns - c. `hctraits.txt`: from
  row 2 the first comma of cell 1 becomes a point.

**HD.Misc.Misc, setGameDefaults** 0x50b690 (-> 0x010384a0), after the original: full screen from HD's ini (shipped 0),
combat speed 2, no spells in automatic combat, the grid, the mouse hex, the shaded hexes and the army information on,
firstTimeThrough 0.

**In our game.** Each folder of `_HD3_Data\Packs` with something but DLLs in it is an entry of the Mods window ("HD pack: ..."
in the description): its switch (off until the player turns it on; a restart) and "Place in the order" 1 .. 9 (equal numbers by
name; the larger wins). Kept in h3_mod.ini; HD's own ini is not read. In force only with the HD group on. As HD, a folder
whose name begins with `SuperFix_Common` is not offered. The packs' DLLs are never loaded. Rows `textFilesBugs` (page
"Files", with the three of part 1) and `firstRunDefaults` of the HD group, on in the preset, from the next start.

**Not reproduced:** a pack's `.snd` / `.vid`, which HD opens and never reads ("The single rows"); HD.File.RMG (the template picked in HD.TE's list: postponed; a pack's own `rmg.txt` works); HD writing a save into a
pack that holds a file of that name (ours reads such a file and never writes it); the sending of a map to network players
reads the game's file; a save or a network game does not note the
packs in use (HD does not either).

Tests on the 16-bpp stand (`tests/difftest/hd_diff_resources.cpp`), 0 differences in each:
- `HdResources_LodTable`: the 101 address sites (49 slots, 52 lists); HD's folder loader over made pack folders (limits, a file
  that does not open, one name in two packs) and ours: 1321 names, 63408 lookups, 7712 answered by packs, 3836 decoded objects.
- `HdResources_PackLoose`: 435 loads over 7 orders of made packs and the 6 real folders of the stand with loose files (161 names).
- `HdResources_TextFiles`: 300 made sets of the three files, both states, and the shipped ones. Skipped when an earlier test
  left a text file in the image's cache (the `HdUi_` group does): run the `HdResources_` group in a process of its own.
- `HdResources_GameDefaults`: 300 made registries, both states.
Own tests: `Overlay_PackArchives`, `Overlay_PackFilesAndTexts`, `HdPacks_*` (the entries, the order, the switches).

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

## Block B2: spell book and scroll (2026-12-21, part 1: HD.UI.Ext.SpellBook)

HD_SOD handlers decompiled on a scratch copy of `Reference/HD_Stand/ui_research/ghidra`
(`HdPlusProbe.java dec`; outputs kept git-ignored in `Reference/HD_Stand/ui_research/handlers_b2_spellbook.c` and
`handlers_b2_spellscroll.c`). The patched bytes come from the stand's image: `H3_HD_IMAGE_SAVE=<path>` (new,
tests/difftest/hd_main.cpp) writes 0x401000..0x700000 of the patched image as one file (H3_HD_IMAGE_DIFFS prints only
32 bytes per range).

### HD.UI.Ext.SpellBook (done: `Options::Hd::spellBook`, row `spellBook`, section "interface")

- **Constructor HiHook 0x59c0f0 -> HD_SOD 0x01013c10**: calls the original constructor, then the window's type (+0x10)
  = 2 (0x1e when HD's screen is at least 817 x 617), x / y = HD's centring offsets (0 at 800 x 600), 800 x 600, item 200
  (the picture) 800 x 600, then by id (heroWindow::GetItem 0x5ff5b0): 0xe1 (0x2c9, 0x58), 0xe2 .. 0xe6 the school tabs'
  borders (0x2c8; 0x57, 0xcd, 0x10c, 0x91, 0x149), 0xea (0x61, 0x4d), 0xeb (0x1e7, 0x4b), 0xe7 (0x137, 0x1cf), 0xe8
  (0x1bc, 0x1d0), 0xe9 (0x21c, 0x1d0), 0x7801 (0x27a, 0x1d2), then again 0xea (0x57, 0x28), 0xeb (0x2ab, 0x24), 0xec
  (0x71, 0x22). The heading (0xec) is not re-shown elsewhere; the second places of 0xea / 0xeb stay.
- **45 constructor patches**: the picture `SpelBk2.pcx` (HD_SOD string) instead of `Spelback.pcx` and the
  SetPlayerColors call 0x59c260 replaced by `add esp, 4` (no player colours); the six widget loops (level icons, spell
  icons, names; page 0 and 1): ids 0x5c9 / 0x5d5, 0x1d5 / 0x1e1, 0x2ed / 0x2f9 (each page 12), rows from 52 (names
  117) step 96 to < 436 (names < 501), columns from 107 / 421 (names 99 / 413) step 96 (was 86) to < 395 / 709 (names
  < 387 / 701), names 96 wide (was 86); the status bar `HD_TStat.pcx` at (4, 578) 792 x 19 (was `spelroll.pcx` at
  (8, 569) 605 x 19).
- **18 gotoPage patches**: 24 slots (`page * 24`; the school's first page still loses two slots to the heading:
  22, then pages from `page * 24 - 2`), the slot's spell stored as a byte at +0x7c (`mov byte [eax], bl`), read back
  with `movzx`; the empty-slot stores stay dword stores of -1 that advance one byte, so an empty slot reads 255 (the
  last one writes 3 bytes past the 24, still inside the original's 12-dword array).
- **58 windowHandler patches**: the slot ids 0x1d5 .. 0x1ec in the right click, the click (a new range test before
  the original jump table at 0x59d6d6; the old ids 0xd5 .. 0xe0 still reach the old slot arm but no widget has them)
  and the rollover; the slot's spell read as a byte; the ten reads of `Animate SpellBook` (ENG 0x6987d8) become
  `mov eax, 0` (no page-turn videos); the early return shortened (`push 2; pop eax; jmp` to the shared epilogue).
- Ours: `ui/screens/spellbook.cpp` (`SpellbookLayoutOf(hd)`, `SpellbookHdMoves()`, `HdLayout()`, `perPage`,
  `spell0`, the 255 empty slot). The cast goes through the original path (the click returns the slot's spell as
  before). The pictures `SpelBk2` and `HD_TStat` are HD's loose files (`_HD3_Data\Common\*.bmp`): our resource manager
  reads them since block D1 ("Block D1" below). Without the files ours opens the original's book, HD draws the
  original's placeholder in its layout.
- Tests (stand, `tests/difftest/hd_diff_ui.cpp`): `HdUi_SpellBookTables` - the constructor's immediates (ids, rows,
  columns, steps, ends, name width, picture and status bar names, the player-colour call, the status bar rectangle)
  read from the image with only the option's injections kept, against `SpellbookLayoutOf(true)`, and the original's
  bytes against `SpellbookLayoutOf(false)`; `HdUi_SpellBookHook` - HD's handler on a stand-in window (the original's
  body a stub through the hook object's default function, the widgets a linked list the image's GetItem walks), 20
  random placements: the window and every widget against ours' rules.
- **The whole book** (`tests/difftest/diff_hd_spellbook.cpp`, `Diff_HdSpellbook`, GOG): HD's machine code for the
  option, its 121 patches of the constructor, gotoPage and windowHandler (`re/patchmap/hd_spellbook_bytes.csv`, taken
  from the running HD; `HdUi_SpellBookBytes` compares the file with the HD stand), written into the GOG image, whose
  three functions are the same code 0x300 lower. The screens' stand then runs both books with the same input and
  compares every screen update's pixels, the dialogs, the window's return and the handler calls: 0 / 1 / 12 / 13 / 22 ..
  25 / 48 / 70 spells, all pages, the five school tabs, hovers (status text), clicks, right clicks, keys. 480 books in
  the full set (120 in the sample), 0 differ; a control shift by one pixel is seen every time. Three address bytes are
  resolved by the test; the constructor hook's moves and the pictures' decoding come from ours there (they are compared
  with HD's own code by `HdUi_SpellBookHook` and `HdResources_Bitmaps`). `H3_BOOK_SHOT=<folder>` saves the opened books.
  `Diff_HdSpellbookNoPictures`: without the pictures the original's book, pixel by pixel.
- Not compared: the window type 0x1e of screens of at least 817 x 617 (ours is 800 x 600), 32-bit colour.

- **In Russian** (2026-12-22, `H3_BOOK_SHOT`, the Russian LOD files): HD's own code draws the costs of neighbouring spells
  nearly touching, and a name of two lines ("Оживление мертвецов") pushes the cost out of its box. Ours is equal pixel by
  pixel (10 books of 10): it is HD's look, not an error of ours.

### HD.UI.Ext.SpellScroll (done 2026-12-24: every window)

Handlers (HiHooks unless noted; decompiled in `handlers_b2_spellscroll.c`): 0x4db200 updateSlot -> 0x01039d00 (the
hero screen doll: item `slot + 2` / `slot + 0x15` gets HD's def `DAT_01116ac0` (SpScrArt) and frame = the slot's spell,
hero +0x131 + slot * 8, when the slot's artifact is 1; restores `DAT_011167e4` (artifact.def) first), 0x4db460
updateBackpack -> 0x01039c20 (items 0x28 .. 0x2c, hero +0x1d4 / +0x1d8), 0x4eb0d0 iconWidget::setIconFrame ->
0x0103a790 (by the window's handler address: the market 0x562f52, the sacrifice and swap windows), 0x4f5540
type_dialog_icon::set -> 0x0103ab80 (type 8 with value low word 1: the icon's def "def.SpScrArt", +0x28 = spell),
0x50cea0 mouseManager::setPointer -> 0x01039f30 (the dragged scroll's cursor), LoHooks 0x51e21a / 0x51e241 / 0x51e452 /
0x51e476 / 0x5229ff -> 0x0103a9a0 (kingdom overview: `def.SpScrArt` pushed for scroll slots), 0x562ad0 sacrifice
updateSlot -> 0x0103a6d0, 0x5af290 / 0x5af4e0 swapManager -> 0x0103a1d0 / 0x0103a0d0, 0x5ea9d0 sell artifact ->
0x0103a370, 0x5ff3a0 broadcastMessage -> 0x0103a410. `SpScrArt` is no file: HD_SOD 0x01039830
builds the def at run time from `SpellScr.def` (44 x 44 frames), so this part never waited for D1. Files
beyond this block's set: market_window.cpp, sacrifice_window.cpp, computer_screen.cpp, window.cpp.

Ported 2026-12-23:
- The pictures: `ui/hd_spell_scroll.{h,cpp}` (HdSpellScrollPictures / HdSpellScrollDef / HdSpellScrollArt). Per
  SpellScr.def frame: the frame drawn (CSprite::Draw, tblit) over a picture of the DEF's size filled with 0x2082
  (32 bits 0x201010); a 45 x 44 picture filled with 0; the frame resampled into (0, 5, 45, 34) with HD's cubic
  B-spline 0x010d5110 (weights 0x010d5000; doubles, results chopped; the 16-bit path samples at y * scale - 0.5, the
  32-bit one at + 0.5); sharpened 0.18 (0x010d48a0, the inner pixels, each channel clamped, 565 fields in 16 bits);
  rows 0..4 and 39..43 filled with the key 3; 0x010d5820 twice (columns 4.. and 0x29.. moved one left, the vacated
  pixel 3; HD's last column is the larger of its two bounds). The frames are pictures (type 0x12): `res::DefFrame::bitmap`,
  drawn by SpriteDraw as Bitmap16Bit::Draw with the key 3 (HD's CSpriteFrame::Draw HiHook 0x47be90 -> 0x01039b90).
- Stand: HdResources_SpellScroll (game_ui, 16 bits) and HdTrue32_SpellScroll (game_tc32, 32 bits): HD's builder run
  on the stand against ours, all 71 pictures byte for byte. Found on the way: the stand never runs the image's CRT
  initializers, so the image's general-RLE decoder had run code 0 and drew SpellScr's frames as all shadow; the test
  calls `uistand::PrepareImageDecoders` first (as the GOG stands do). HD's builder also points artifact.def's vtable at
  HD's no-op one (artifact.def is never released); the test puts the image's back.
- The hero screen (HiHooks 0x4db200 -> 0x01039d00, 0x4db460 -> 0x01039c20): `HeroScreenWindow::UpdateSlot` /
  `UpdateBackpack` around the original: both widgets of the slot (and the five backpack widgets) get artifact.def back,
  then a scroll's widget shows def.SpScrArt's frame of its spell (the highlight widget when the dragged artifact fits
  the slot). HD writes the widget's sprite field; ours sets `IconWidget::hdSprite` (drawn instead, not owned).
  Compared with HD since 2026-12-24 (below).
- The messages' pictures, the altar and the pointer: "single rows" below (2026-12-23).

Ported 2026-12-24, the rest; the row `spellScroll` is in force and on, as HD ships it:
- **The hero meeting** (0x5af290 -> 0x0103a1d0, 0x5af4e0 -> 0x0103a0d0): `SwapManager::UpdateSlot` / `UpdateBackpack` around the
  original, for both heroes' worn slots and the five backpack cells. The scroll held there is under the pointer too
  (`App::HeldArtifact`).
- **The artifact merchant's selling window** (0x5ea9d0 -> 0x0103a370, the worn slots) and heroWindow::broadcastMessage
  (0x5ff3a0 -> 0x0103a410): HD's hook acts only for four callers, by the return address of the calls 0x5eaaa0 (the slot),
  0x5ec6b1, 0x5ee723 (the backpack's cells) and 0x5ee5e6 (the offered artifact's icon); ours is `SetArtifactFrame` in those four
  places. A backpack cell's spell is read at `(first + cell) % max(5, count)`.
- **The kingdom overview** (LoHooks 0x51e21a / 0x51e241 the backpack's icons, 0x51e452 / 0x51e476 the worn ones, 0x5229ff the
  backpack's arrows, all -> 0x0103a9a0): the icon is made with def.SpScrArt and the spell as its frame.
- **The held scroll was invisible**: `SpriteDrawPointer` knew no picture frames. CSprite::DrawPointer 0x47b7d0 takes the width
  and height from the frame's +0x28 and +0x2c, which are a picture's height (44) and row size: HD draws the pointer without
  the picture's last column, ours too. HD's rows go on past the picture's end into whatever memory follows; ours end with
  it. HdResources_SpellScroll and HdTrue32_SpellScroll now compare each frame drawn as a widget and as the pointer, over noise
  and partly outside the surface; HdAdv_SpellScrollPointer compared only the frame's number.
- **No pointer in a hero meeting** (a bug of the original's port, HD or not): the walk hides the pointer and doEventHero GOG
  0x4a2800 shows it (setPointer(0, 1), showPointer(1) when either hero is a human's); ours had left the two calls out as
  "ui only". `Visit::HeroMeet` makes them; the visit tests now record them at the image's call sites.
- Diff_MapKingdomOverview kept our spell book's page and hover latch from a case ours refused and the image never ran; it puts
  them back (seen with more scrolls in the backpacks, on GOG too).

### SoD_SP SpellDetails (done 2026-12-23, part 2)

LoHooks in getSpellDescription: 0x59bfbe -> SoD_SP+0xaa10 (when on and the spell is not a damage spell: spells 11 and
13 take the damage branch 0x59bfca; for the spells 2, 6-9, 0x1b-0x21, 0x25-0x28, 0x2b-0x37, 0x3c, 0x42-0x45 a line
from SoD_SP's texts is appended, with the hero's spell specialty (table 0x679c80, type 3) adding +2 / +3 for 0x2f /
0x2e; 0x1d computes a value through 0x4e59d0) and 0x59c002 -> SoD_SP+0xace0 (the damage value doubled for spell 13 or
x1.5 for spell 15 with that spell's specialty). Decompiled in `Reference/HD_Stand/sodsp_handlers.c` line 3866.

Ported as `Options::SodSp::spellDetails` (option byte 18, SoD_SP.dll +0x6669a; row
`spellDetails`, section "interface", shipped on as SoD_SP.ini `SpellDetails = 1`): `SpellDescriptionOf` in
`ui/screens/spellbook.cpp` (the original getSpellDescription GOG 0x59baa0 with both hooks). Findings from the asm:
- the 12 texts are SoD_SP's Lang json strings (keys elementals .. fire_shield, std::strings at +0x66908, 0x18 each);
  ours are `spellbook.sodsp.*` in `lang/*.json`, copied from SoD_SP 1.19.3.15's eng.json / rus.json;
- the value is power_factor * power + effect[mastery] (uint32, power = the hero's power clamped 1..99, unchecked
  mastery); visions and the elementals print power * value; Dimension Door / Town Portal print 200 at mastery > 2
  (unsigned) else 300; the percentage reductions print 100 - value; Fire Shield prints the sorcery-adjusted value
  (0x4e59d0 with no target);
- the +2 / +3 specialty bonus for 0x2f / 0x2e is written to EAX and then overwritten before use: dead in SoD_SP, so not
  ported; the damage specialty (0x59c002): Fire Wall x2, Magic Arrow + damage / 2 (signed), for a hero whose
  specialty row (by the dword hero id; the past heroes' table by the `unknown` bits) is type 3 with that spell;
- the roll (right-click while choosing) text is never extended.
Stand: `HdUi_SodSpSpellDetails` (game_ui): SoD_SP's 12 texts checked against ours in the game's language, then 3000
cases (`H3_FULL=1`; 750 in the sample) of random heroes (a third spell specialists), power -128..127, every spell, magic
ground or not, roll and not, the option on in 3/4: the image's getSpellDescription under SoD_SP against ours, 0 differ
(1584 with details, 408 specialty cases). Not seen in the game: the hidden test window types the cheat in the system's
Russian layout, so no hero with spells was at hand for a screenshot of the popup (the popup is the standard text box).

## Block B0 part 3: SkipMapMsgs in play (2026-12-21)

Asm of 0x010b20a0 / 0x010b3200 / 0x010b3260 / 0x010b1520 from a scratch copy of
`Reference/HD_Stand/ui_research/ghidra` (`HdPlusProbe.java asm`); the decompiler drops the thiscall arguments, the
asm is the reference here.

### HD.TE's fixed hooks: `Options::Hd::loaded`

The bottom view's hook and the system options' check box are installed by HD.TE whatever its settings, so they are
not tied to `skipMapMessages`: `Options::Hd::loaded` = the HD group switched on in the registry (set by
`ApplyBuiltinOptions` as `sodsp.loaded` is; no row). With it, the game's own resource messages of type -1 get HD's
layout too.

### TBottomViewResourceMessage's hook 0x450ef0 -> 0x010b20a0 (ported: ui/advmap/adv_window.cpp `HdStatusLayout`)

`__stdcall(hook, this, parent, res, quantity, message)`, RET 0x18. Types 0..6: the original with its arguments. Else:
if icon 0's caption String is null, `String::assign(" ", 1)` on it; the original with res = 0, quantity = 0 (the
default function is `__stdcall(hook)`, the original `thiscall(parent, res, qty, msg)`); then on the parent's widgets
0x834 (T, the message), 0x837 (I, resour82.def), 0x836 (Q, "0"), all rectangles absolute (TSubWindow::addWidget moved
them; view = this +4..+0x10):
- type -1: T = (vx + 4, vy + 4, vw - 8, vh - 8), its font disposed and replaced by tiny.fnt, justification (+0x4c) 5; I and
  Q sendMessage(6, 6) (active and drawn cleared). Done.
- else I's sprite disposed and replaced by GetSprite(icon 0's name), frame (+0x34) = icon 0's frame. Without icon 1
  (record +0 == -1): I = ((176 - w0) / 2 + vx, vy - 12 + (166 - h0) / 2, w0, h0). With it: J = new iconWidget(0, 0, 0,
  0, 0x839, icon 1's name, frame, 0, 0, 0, 0x10) (its size = the sprite's), pushed into m_widgets and addWidget(J, -1);
  gap = (176 - w0 - w1) / 3; I = (vx + gap, (166 - h0) / 2 + vy, w0, h0), J = (vx + 2 gap + I.w, (166 - h1) / 2 + vy,
  w1, h1). C division (truncation) everywhere.
- type 0x3f0: T.setText(icon 0's caption), Q hidden (6, 6); else Q.setText(icon 0's caption).
- without icon 1: Q = (vx, I.y + I.h, 176, vy + 166 - T.y); with it: Q = (vx, max(I bottom, J bottom), 88, vy + 166 -
  T.y) and K = new textWidget(0, 0, 1, 1, icon 1's caption, Q's font name, 1, 0x838, 1, 0, 0), pushed, added, then (vx
  + 88, Q.y, 88, Q.h).
- I.y, Q.y (and J.y, K.y) += 8.
- type 0x7d9: Q = (vx + 4, vy + 4, vw - 8, vh - 8), justification 5 (centred both ways); I hidden (6, 6).
A missing sprite or a null name makes HD read through null: ours refuses.

The records are HD's statics (HD_SOD 0x01119d54 / 0x01119d4c, 0x4c bytes: +0 type, +4 qualifier, +8 name String
(ptr +0xc), +0x18 caption String (ptr +0x1c), +0x28 frame); ours keeps them in `BottomViewState::hdIcons`, made by
`MakeHdStatusRecords` from the visit's `HdStatusMessage` (FUN_010b1520's reset, `DialogIcon::Set`, HD's own writes).

### The status line in the app

`VisitWorld::hdStatus` -> `AiTurnHooks::hdStatus` -> app/adventure.cpp: `ShowPointer(true)` (mouseManager::showPointer
GOG 0x50d5b0 = ENG 0x50d7b0), the records, `ui::advmap::HdStatus` (FUN_010b1fe0: override = 6, deadline = now +
7000, type, value, text, updBottomView(1, 1, 1); no resource display update) and the log line "HD status line (type
.., value ..): text".

### The system options check box (ported: ui/screens/system_options.cpp)

- 0x5b2dd5 asm patch `mov edx, text` (HD's "mov edx, %d" through the patcher's asm writer: a 6-byte jump to the
  assembled `C7 C2 imm32`, listed as a LoHook in the patcher dump): the sixth label (genrltxt 578, animate spellbook) becomes HD_SOD 0x0110da30
  (Russian, cp1251) or "Show object messages" by HD.Language at install (ours: `SystemOptionsWorld::russian` = the
  game's language).
- 0x5b1aa0 -> 0x010b3200 `__stdcall(hook, this)`: the original, then GetItem(0xf2)->sendMessage(4, SkipMapMsgs ^ 1).
- 0x5b3450 -> 0x010b3260 `__stdcall(hook, this, msg)`, before the original: (0x200, 13, 0xf2) flips the variable,
  writes `UI.AdvMgr.SkipMapMsgs` to HD's main ini (FUN_01006f90 / FUN_01007c20(key, 0, value) / FUN_01007130), sets the
  frame, draws the window (vtable +0x14 (1, 0xffff0001, 0xffff)), returns 1; (0x200, 14, 0xf2) sets the window manager's
  +0x38 to -1 and shows the popup "{text}\n\n" (normalDialog type 4, the other arguments -1 / 0), returns 1; the rest
  goes to the original. Ours sets the `skipMapMessages` row and saves h3_mod.ini (`App::SetHdSkipMapMessages`).

### Shipped

`skipMapMessages` is shipped on (`#default#sod.ini` UI.AdvMgr.SkipMapMsgs=1); the HD preset test checks it and
`hd.loaded`.

### Tests

- Stand (method 2) `HdUi_StatusLayout`: HD's handler with every callee trapped (GetItem, sendMessage, GetFont,
  GetSprite, the widget constructors, the vector insert, addWidget, String::assign) and a stub original, 240 random
  cases over the types -1, 1000, 0x3f0, 0x7d9, 7, 99, -2, 0, 3, 6, one and two icons, null captions: every widget's
  rectangle, cleared flags, font, colour, text, sprite / frame, the new widgets' constructor arguments, the caption fill,
  against `HdStatusLayout`.
- Stand `HdUi_ObjectMessagesBox`: the label patch and both handlers (HD's ini writes trapped) for SkipMapMsgs 0 / 1 and
  both languages, against ours' texts and rules; GOG `Diff_MapSystemOptionsHdBox`: our window follows them (label,
  frame, click through `setSkipMapMessages`, popup) and is the original's with the group off.
- In play `hd_status_smoke` (tests/hd_status_smoke.cpp): h3_game with the HD group on walks the hero to the nearest
  campfire / windmill / ... : skipMapMessages off opens a message box, on shows no box and logs the HD status line.

## Block C1 part 1: the screen's size and the adventure screen (2026-12-22)

Design: `docs/hires-layout.md`. Ours: `ui::Layout()` (h3/ui/layout.h), the window manager's canvases, the option
`Options::Hd::resolution` (row `resolution`, off = 800x600, applied at the next start), `h3_game --resolution WxH`.

### HD's numbers (all from `_HD3_.dll`'s variables, _HD3_.dll 0x1000xxxx start-up, read by HD_SOD 0x0103c0b0)

- HD.Rez, HD.Stretch = Rez - 800x600, HD.Center = Stretch / 2; HD.MapView.Width = ceil((W - 208) / 32), Height =
  ceil((H - 56) / 32), CX / CY = the middle cell (the left / upper of two). 800x600: 19 x 17, 9, 8; 1024x768: 26 x 23,
  12, 11; 1707x1067: 47 x 32, 23, 15.
- The adventure window (0x401510 -> HD_SOD 0x01019190): the map widget 0 and the chat text 0x25 grow by Stretch; the
  chat edit 0x26 (with its text box, +0x5c / +0x62) and the rollover 200 widen and move down; every widget with x > 599
  and y < 0x23f moves right. The heights of the right panel stay: HD fills the rest with its frame.
- The resource bar (builder 0x0103ae30, mode 2): (3, 0x23f + dy, 0x31a + dx, 0x16), HD's picture hd_aresb.pcx; the
  date at x 0x254, width W - 0x290, aligned right from 912 wide (or 830 wide and 664 high), else at 0x25f + dx.
  A slip of HD's: the hint boxes over the seven resource icons (1009..1015) all get one x, so they lie over the first
  icon and the others have no hint: 7 (`push 7` at 0x0103af86), 3 in the small bar (0x0103b0c9), 0x10 in the town's and
  the overview's (0x0103b3ca, 0x0103b507). Ours does the same with HD on.
- Every constant of the view (571 patches of HD.SoD under UI.HiRezCore): the centre cell where the original has 9 / 8,
  the cells where it has 19 / 17, the map rectangle 592x544 / 608x544 plus Stretch, the scroll edges at the screen's.
- The fizzles of a picked object: the 0xe0 square in the middle of the view's cells.
- The Dimension Door keeps its reach: HD.DimDoor.CX0 = CX - 10, CX1 = CX0 + 20, CY0 = CY - 9, CY1 = CY0 + 19
  (0x01015b30, strict on both sides), only in the Dimension Door's window. HD.DimDoor.ShowRect (set while this window or
  the scuttle boat's is open, 0x010161f0 / 0x01016220, and toggled by R) draws that rectangle on the map (`HdDimDoorRect`; compared by HdAdv_DimDoorRect and HdPicture_MapDraw).
- game::getPuzzleOrigin gets -CX / -CY too. The computer's guess calls it (0x52cfd9) for its 19 x 17 board, and
  HD moves only the two result constants of matchPuzzle with it, so at HD's sizes the computer's guess of the grail's
  place differs from the original's. Ours does the same through the layout (h3/adv/puzzle.cpp; decision of 2026-12-23: HD
  on = as HD, off = the original); at 800x600 the constants are the original's.

### Ours' differences from HD's picture

Replaced by part 2 below: with `_HD3_Data` the pictures are HD's; without it (or with `commonFiles` off) the frame is the
game's AdvMap.pcx with its middle repeated and the 800x600 windows have diboxbck.pcx tiled and darkened round them.

### Tests

- Stand copies `Reference/HD_Stand/game_c1_<800x600|1024x768|1707x1067>` (game_ui with <UI.HiRezCore> = 1 and the
  size): `H3_HD_DIR=<copy> h3_hdstand HdLayout_`: HD's variables, 31 constants in the image's code, the adventure
  window's widgets through HD's handler, the resource bar through HD's builder with the image's constructors trapped.
- `h3_layout_smoke <h3_game.exe>`: one game at the three sizes, the generator's draws and the autosaves equal.
- Unit: test_layout.cpp, BuiltinOptions_Resolution.

## Block C1 part 2: HD's look of every screen at large sizes (2026-12-22)

HD_SOD.dll at base 0x01000000 (Ghidra C and asm). "Large" = W >= 0x328 and H >= 0x260 (808 x 608: room for a 4-pixel
border); a few places ask 817 x 617. **No screen is scaled and only two grow: the adventure screen and View World.** The
rest stay 800x600 (or their own size) in the middle; HD draws something round them and gives some of them 800x600
pictures of its own, laid out for a window that is not cut by the screen's edge. (`hirez.town_scale` belongs to the 2x
modules, not to this.)

### What is drawn round a window

The window's type word gets HD's flags (open 0x0101f4a0, close 0x0101f230, drawing 0x0101fa50): 2 save what is under it,
4 HD's flags valid, 8 the border (hd_fr_*, 4 pixels), 0x10 the shadow (8 pixels right and down), 0x20 the whole screen
covered by hd_frame.pcx with a hole in the middle, 0x40 the screen behind dimmed, 0x80 no update on close, 0x100 none on
open, 0x200 skip. Ours: `Window::hdLook` (`HdLook` in ui/window.h) with `WindowManager::OpenLook / ShowLook / CloseLook`.

| Screen | Type, large / not | Place and pictures on a large screen |
|---|---|---|
| Town 0x5c38d0 -> 0x0101fd90 | 0x15c / 0x124 | hd_towns.pcx (widget 0x94), status hd_tstat.pcx (4, 0x242, 0x318, 0x12) |
| Combat 0x010218b0 | 0x5e / 0x26 | centred (HD's own bar: below) |
| Overview 0x51ff00 -> 0x01012dd0 | 0x9e / 0x24 | hd_ovcas.pcx; status 0x24 and 0x25 at (4, 0x242, 0x2e4, 0x13) |
| Mage guild 0x5ccd80 -> 0x010153d0 | - | hd_tpmag.pcx; ids 1 and 4..0x41 down 0x16, exit x + 1, title bar hd_thbcs.pcx (0, 0, 800, 0x17) and TCommand line 14 |
| Hall 0x5c9be0 (GOG) | - | hd_thbcs (Castle), hd_thbrm (Rampart, Stronghold, Fortress, Conflux), hd_thbtw (others); status y 0x242 |
| Castle 0x5d86f0 (GOG) | - | hd_tpca8 / hd_tpca7; status y 0x242 |
| Thieves' guild 0x5c8190 (GOG) | 0x1e | hd_tpran.pcx at Center + TpRank: a 32nd of the screen up and left of the centre; status (4, 0x242) |
| Puzzle 0x01013f90 | shadow | hd_puzzl.pcx, 800 x 0x246 at ((CX - 9) * 32, (CY - 8) * 32), always; no resource bar |
| View World 0x01020190 | whole | W x H, every widget + dx, hd_vwrld.pcx (0x1bd high with the long lists), map 592 + dx x 544 + dy |
| Swap, HD's spell book | 0x1e | centred; the swap's status hd_tstat |
| Hero screen, dialogs | the original's | centred (0x01013b50) |
| Menus: main, game type, campaigns, campaign text | 0x24 | hd_frame |

An earlier note called ENG 0x51ff00 the hero screen: it is the kingdom overview.

- **Resource bar** (0x0103ac30 picks the mode by the caller, 0x0103ae30 builds): adventure 2 (part 1); overview 3 =
  hd_kresb.pcx in (5, 0x22a, 0x2e2, 0x16), spacing 0x50; town, hall, castle 4 = hd_kres4.pcx, spacing 0x65; mage guild,
  thieves' guild and puzzle: hidden. Ours `ResourceDisplay::HdBar`. The adventure bar is as wide as its picture
  (0x01005390): with the wide date it leaves the last 50 pixels out. That black box is where HD+ draws the button of its
  online lobby (0x01059830); ours has no lobby: the bar goes on to the screen's edge with
  the narrow date box, as HD's does below 912 pixels (`ScreenLayout::WideDate`; the stand sets `cornerButton` and compares
  HD's own picture).
- **Long lists** (HD.UI.Ext.AdvMgr bit 2, 0x01019320, H >= 664): 8 heroes, 7 towns, the first ids 15 / 20 / 25 / 32 / 39
  moved, five small buttons, the bottom view 64 lower. Ours `AdvLists` (ui/layout.h).
- **The composed pictures** (0x0101dc20): AdvMap.pcx from advmap_*.bmp, hd_aresb / aresbar from aresbar2_*.bmp, AdRollvr
  from adrollvr_b.bmp, hd_frame from hd_fr_*.bmp. Ours `HdPictures`, equal pixel by pixel.
- **The border's tiles** off the map: the original adds 16 before the remainder by 4; HD writes CX + 2 / CY + 2 (ENG
  0x412ad0, 0x412ac0). Without it the tiles more than 16 cells off the map are black (part 1 had that).
- **Fades** (0x0103b8f0): on a large screen none but the two of advManager::open.
- **Combat's side panels**: hero 0x01039610, creature 0x01039510: beside the field, x = max(1 - (w + 6), -centerX) and
  min(w + 0x2d7, 800 - w + centerX); with room for the whole panel y = max(-4, -centerY) and min(y + 4, 600 + centerY);
  the hero's right panel CHrPo2.pcx where w / 2 + x (the field's x) > W / 2, so up to W = 1689 only: wider, both panels
  share CHrPop.pcx and its palette, and showing the right panel redraws the left one's frame in the right hero's
  colours (HD's; ours the same). Ours `SubWindow::beside`.
- **Message boxes** (0x0103bd90, 0x0103bdf0): the text may be 200 pixels high plus dy / 2 before it gets a scroll bar (the
  original: 200). The 200 is a variable of HD's (0x011145d0): extendedDialog without rewards makes it 456, with rewards 200
  again, and it holds for every message box after that. The width stays. A box higher than 600 or wider than 800 is centred on
  the whole screen.

### Not ported, on purpose or left

- HD.UI.Ext.CombatMgr's bigger combat bar (66 pixels from H = 664, the field 11 pixels higher) and HD_CBar / HD_CoPla
  (HD.Fix.Cosmetic): done in block C4.

  (HD.Fix.Cosmetic): other blocks (ported since, at 800x600 too).
- Left of this block: the custom campaign's window (12, 4, 0x305, 0x24b, type 0x12, hd_camcu.pcx), the scenario
  information (hd_gselp.pcx), the place of the save transfer's progress (y 0x1d3 with the long lists), the bytes at ENG
  0x52c703 (HD skips 20 bytes of the puzzle window's constructor: not identified).
- Block B3: the lists' reordering keys, the clicks of the bottom view and their dialogs' places, HD.DimDoor.ShowRect.

### Tests

- Stand `h3_hdstand HdLayout_` on `game_c1_<size>`, 6 tests: the variables (with PuzzDlg, CampInfo), the constants (with
  the border's tiles and the status lines of hall, castle, thieves' guild), the adventure window, the bar, `LongLists` (62
  widgets through HD's handler: order, ids, rectangles) and `Pictures` (five composed pictures, both palettes).
- Not run on the stand: the town, overview, mage guild and View World handlers; their numbers are from the disassembly
  and were checked in play by eye (h3_game hidden at 1024x768, 1707x1067, 1920x1080).
- Unit: test_layout.cpp. In play: `h3_layout_smoke`.
- In play, `h3_repaint_smoke` (ctest `repaint_smoke`, three sizes): what a closed window leaves on the screen. A map with
  three long messages added to day 1 against the same map without them, then each window over the map and over the
  town, and scrolling. A pixel is left over when it is the same in every picture after the window and was in none
  before it; compared exactly except in two boxes: the hero (demobilizeCurrHero / mobilizeCurrHero change whether
  drawCursorAlpha draws it again at half strength) and the pointer (the recruit window sets the default set's arrow).
  The battle's windows are not in it; they were checked once by a script with the same rule.
- Found with it: `UpdateRadar` wrote the second row of a radar block 0x320 pixels further, not one row of the surface:
  on every screen wider than 800 half the radar's lines stayed old and the view's frame left a trail when scrolling
  (maps S, M, L; XL has one row a block).
- A message wider than 800 is a whole-screen box too (a very long word widens it): in the centred 800x600 it stood
  outside the canvas and its text ran over the screen's edges, which its saved background does not cover.

## Block C1 leftovers: the radar's frame, the custom campaigns, the scenario information, the save transfer (2026-12-23)

HD_SOD.dll read on a scratch copy of `Reference/HD_Stand/ui_research/ghidra`
(`HdPlusProbe.java dec / asm / refs`); the image's side with the same script on `re/ghidra` (`/Heroes3_ENG_HD.exe`).

### The radar's view frame (updateRadar's HiHook 0x412ba0 -> HD_SOD 0x01016790)

HD's handler replaces updateRadar whole (always on with HD.SoD, at every size): a 16-bit branch (byte 0x5fa22b * 8 ==
16) and a 32-bit one that convert through a 144-pixel cache and its own scalers (0x010d5a30 / 0x010d6380); the radar's
cells look like the original's on the game's map sizes but are not the same (see "View World and the last 32-bit rows"). Its tail (0x0101790c, the same at 0x01018bf4) is the view frame:

cells are not the original's (see "The adventure screen against the running HD"). Its tail (0x0101790c, the same at 0x01018bf4) is the view frame:

- cell = _ftol(inViewWorld ? g_viewWorldScaleFloat : 32.0f) (0x0110dc98); cellsW = float((ResX - 0xc0) / cell),
  cellsH = float((ResY - 0x28) / cell) (fidiv, stored as floats);
- frameW = _ftol(cellsW * 144.0 / mapW + 0.5), frameH likewise (0x0110dc80, 0x0110dc40; mapW loaded as an unsigned
  qword); none when both reach 0x120; each clamped to 0x120;
- not in View World: 0x0100c2c0(frameW, frameH) builds it now; the origin (10-bit signed) gives destX = x * 0x90 /
  mapW (unsigned), or for x < 0 srcX = -x * 0x90 / mapW and frameW -= srcX; the same for y; then w = min(frameW, 0x90 -
  destX), h likewise; in View World both are clamped to 0x90 and only then built, so that frame stays closed;
- Bitmap816::Draw (ENG 0x44fa80) of (srcX, srcY, w, h) at (rect + dest), index 0 transparent; updateScreen if asked.
- 0x0100c2c0 clears its 0x120-pixel 8-bit bitmap (0x011168d8, radar_h's palette, made at start-up by 0x0101dba0) and,
  for sizes under 0x201, copies the non-zero pixels of radar_h.bmp (288 x 1) to rows 0 and h - 1 and of radar_v.bmp
  (1 x 288) to columns 0 and w - 1 (0x010d6dd0: the source's corner moves by a negative target place). A dashed line,
  five pixels of colour 10 and one gap.
- radar.def's frame is not drawn. At 800x600 HD's frame is 19 x 18 on an extra large map (radar.def's) but 76 x 70 on a
  small one, 38 x 35 on a medium one, 25 x 23 on a large one.

Ours: `HdRadarFrameAt` (ui/advmap/adv_radar.cpp), `HdPictures::DrawRadarFrame` (radar_h / radar_v loaded with the other
pictures; without them radar.def's frame stays). In force with HD's pictures (`Ui::hd`). At 800x600 too since "HD at 800x600" (below).

### The custom campaigns' window (TCustomCampaignWindow, ENG 0x4820d0)

HD.UI.HiRezCore, at every size: the constructor's heroWindow call (0x482102 -> 0x01014020) gets (CenterX + 12, CenterY
+ 4, 0x305, 0x24b, 0x12); the picture (0x482152) is hd_camcu.pcx (773 x 587), its size 0x305 x 0x24b (0x48215d /
0x482158); `jmp` 0x482191 skips the picture's direct Bitmap816::Draw to the screen; Begin and Back at y 0x210 (0x482242,
0x4822a0, was 0x217); the counts' column x 0x11 (0x482469, was 0x1a); the slider at y 0x58, 0x1df high (0x482627,
0x482620, was 0x5c, 0x1e0); the title (0x4821dd) from HD's language file (SelectCampaign: "Select a Campaign" in
#en.ini, translated in the others); ours takes it from the same file. Type 0x12 has no bit 4, so HD's open handler leaves it alone: the game's own background save and shadow.

### The scenario information (CScenarioInfoDlg, ENG 0x567540)

HD.UI.HiRezCore, at every size: type 2 -> 0x12 (0x567562: the game's shadow), the base constructor's hook (0x567576 ->
0x01013b50) keeps the place ((x, y) + Center by default; HD_SOD 0x01114600 / 0x011145dc are set only by B3's panel), the
right half's GSelPop1.pcx (393, 0, 370 x 585) becomes hd_gselp.pcx (763 x 585) at (0, 0) (0x567626, 0x567632, 0x567639);
its left part is index 0. The selection window's own patches (TSingleSelectionWindow, 0x579d04..0x58561d) belong to B4.

### The save transfer's video (game::transmitSaveGame / receiveSaveGame)

CGameTransferSmack::setup's x 0x26e + Stretch.X (0x4cb06d, 0x4cbb79, HiRezCore) and, under the long lists, y 0x1d3
(0x4cb068, 0x4cbb74; was 403). Ours `net::SaveTransferVideoX / Y`. The app's SmackSetup draws nothing yet, so this is
the place only.

### Ours on a large screen only

The three windows took HD's look on a large screen only; since "HD at 800x600" (below) at every size. Left of C1: ENG 0x52c703 (puzzle
constructor's 20 bytes), HD's bigger combat bar and HD_CBar / HD_CoPla (their own blocks).

### Tests

- Stand `HdLayout_Leftovers` on `game_c1_<size>`: HD's custom-campaign handler run with the original's arguments, the
  patched bytes of both windows and of the save transfer against ours, and the radar frame of 0x0100c2c0 at seven sizes
  against `DrawRadarFrame`, pixel by pixel.
- Unit `Layout_HdRadarFrame`: the frame's place and size worked out from the code by hand (800x600 to 4000x4000, a
  cut, View World).

## Block B1 part 1b: the hover parts of HD.UI.Ext.CombatMgr bit 2 (2026-12-21)

Handlers' asm read with `HdPlusProbe.java asm` on a scratch copy of
`Reference/HD_Stand/ui_research/ghidra` (the decompiler drops the cells of the `hexcell::getArmy` calls and the
vector's insert position; the C in `handlers_te.c` 1784-2350 and 8664 is a guide only). All hang on the existing
`Options::Hd::extCombatMgr` (no HD key of their own). Ours: `src/h3/ui/combat/hd_hover.{h,cpp}`, the state
`combat::HdCombatHover` (combat/hd_quick_finish.h).

HD's variables (HD_SOD rvas): reach stack 0x119da4 (cleared by doCombat's handler), key down 0x119db0, Ctrl 0x119aac,
reach allowed 0x114944 (initial 1, only processNextAction's handler writes it), last attack cursor 0x114914 and hex
0x11491c (initial -1, never reset by a battle), the reach mask 0x119d5c (`CCNSShd.pcx`, loaded once, never freed).

- **updateMouseGrid(hex, allow)** HiHook 0x493f10 -> 0x010b4570 replaces the original wrapper (the original is never
  called). Nothing while g_processingCombatAction (ENG 0x698a3c) unless allowed. A hex outside 0..186 or in column 0 /
  16 is -1. "Other" = the cell's getArmy is non-null and not the acting stack (pointer compare: a cell index past the
  records counts as another stack). One-hex stack: the hex shown if its cell has no obstacle bit 2, no other stack
  and is shaded (cm +0x107). Two-hex stack (army +0x84 bit 0): the hex must be shaded with no other stack; then the
  tail on the side's back first (attacker: hex - 1 with column >= 1, defender: hex + 1 with column <= 15; no other
  stack there, shaded) giving the pair (tail, hex), else the front (hex + 1 / hex - 1) giving (hex, front); else -1.
  Over no other stack: updateMouseGrid(hex, hexes, 0). Over another stack: with the shaded moves option (0x698814) on and no attack
  shadow standing (last cursor not 7..14 and last hex -1) updateMouseGrid(-1, {}, 1); then both statics -1.
- **checkSetMouseDirection** HiHook 0x474330 -> 0x010b4a40: the original first (its return kept), then by the cursor
  it left (cm +0x1342c) with p = (hex / 17) % 2: 7 [wide: hex+16-p] hex+17-p; 8 [hex-2] hex-1; 9 [hex-18-p]
  hex-17-p; 10 hex-16-p [hex-15-p]; 11 hex+1 [hex+2]; 12 hex+18-p [hex+19-p]; 13 hex+17-p, hex+18-p; 14 hex-17-p,
  hex-16-p; other cursors: hex. lastMouseGridIndex (ENG 0x6772d8) = -1; when the cursor or the hex differs from the
  statics: updateMouseGrid(hex, hexes, 1) and both stored.
- **The reach display.** main's handler (0x010b3e70): a key down of Ctrl (0x1d) or Shift (0x2a) while none is down
  sets Ctrl = (key is Ctrl), takes the pointer (mouseCoords, ENG 0x50d700), runs the helper, lastMouseGridIndex = -1,
  sends the original main {4, 0, -1, 0, x, y, 0, 0} and marks the key down; the key up of either clears it the same
  way with the helper at (-1, -1); a mouse move while down runs the helper at the pointer. The message itself then
  goes on (the Q part, the original). Helper 0x010b3cb0: only with the shaded moves option (0x698814), not hidden, with the window
  (cm +0x132fc); the stack of getGridIndex(x - window +0x18, y - window +0x1c) when the hex is 1..0xb9; none if it is
  the acting stack (its +0xf4 / +0xf8 fields) outside the tactics phase, or if isComputerAction(acting stack) (ENG
  0x474520); a change stores it, empties updateMouseGrid's oldHexes (0x696a08, the cells not restored), clears
  backgroundDrawn (cm +0x53b8), resetLimitCreature and drawFrame(1, 0, 0, 0, 1, 0). drawBackground's updateGrid call
  HiHook 0x4939d3 -> 0x010b3a00: after updateGrid (hidden: returns 1), with the option, the window, a reach stack and
  the flag 0x114944: saves the tactics byte (cleared), the stack (0x548 bytes), the cells (0x51d0) and the shade
  (0xbb); with Ctrl every cell's army side byte (+0x18) = 0xff; setupGridForArmy(stack) (ENG 0x493350: it may leave the
  shade alone when shading is off, then the current shade is drawn); for every shaded cell the masked Darken (ENG
  0x44e370) of the postGrid (cm +0x53b0) at the cell's ulx / uly (+4 / +6), 45 x 52, mask CCNSShd.pcx; everything put
  back. The path search's own state is not restored (as ours: the battle's search). processNextAction 0x4786b0 ->
  0x010b3c20: with the option and not hidden, the flag saved, cleared, restored around the original.
- **The tactics pick** (main): quick combat 0, the placement phase (g_combatManager +0x13d68), playerData::isLocalHuman
  (ENG 0x4baa40, GOG 0x4bad80) of the owner of the active side (cm +0x54a8[cm +0x132c0]; ours: Battle::localHuman, the
  battle's copy; HD reads the record at -1 for an ownerless side). Message {0x200, 0xc} (any widget, any qualifier) at
  a hex 1..0xb9 with a stack whose index (+0xf8) is not the acting index (+0x132bc, index only), not 0x91-0x94 / 0x96,
  of the active side (+0xf4 == +0x132c0): the off-screen swap 0x010ca1e0(1, 1), the original main {0x200, 0xd, 0x8fc}
  (the placement's Wait) until the stack's index acts (HD loops for ever if it never does; ours stops after 42 and
  refuses), swap back (0, 1), H3Redraw(0, 0, HD.Rez.X, HD.Rez.Y), main returns 1. A mouse move on such a stack: the
  original main, mouseManager::SetCursor(0, 0), main returns 0. HD reads the window's position here unchecked.

Tests (stand, HD's handlers called directly, callees trapped; 10 / 0 with the part 1a tests): `HdCombat_HoverMouseGrid`
(20000 random fields), `HdCombat_HoverAttackHexes` (20000), `HdCombat_HoverReach` (600: setupGridForArmy scripted
alike, every pixel of an 800x556 battlefield through a random mask, the state put back on both sides),
`HdCombat_HoverMainArms` (12000 messages: keys, moves, tactics clicks and moves; the original main's messages with
lastMouseGridIndex, the redraws, the reach stack, the pointer, the return), `HdCombat_HoverActionGuard`; unit
`HdCombat_HoverShadowAndAttackHexes`. Stand finding: the image's getGridIndex rectangles of the heroes, the keep and
the upper tower (s_*Limits, built by the exe's static initializers) are empty on the stand, whose image never ran its
CRT start-up; the main-arms test keeps the pointer off them. HD's off-screen swap 0x010ca1e0 is HD code (Traps patch
the image only): the test gives the window manager a small screen bitmap instead.

Left: the reach mask CCNSShd.pcx is HD's loose file (`_HD3_Data\Common\CCNSShd.bmp`, 48 x 52, 8 bit): ours asks our
resources for it until HD's files are read (block D1); without it the shading is skipped (or drawn through whatever
our resource manager returns for a missing name). The new injections are not listed in `hdopt::PortedHdOptions`
(only checkWin is), as in part 1a: the stand compares the handlers directly.

## Block B1 part 2: SoD_SP's combat screen (2026-12-22)

Rows on the page "Battle screen" of the SoD_SP group (a page: the group's main page may
hold 40 rows), all midGame, shipped values from the pristine SoD_SP.ini (all seven 1; colours H3Orange / H3Green /
H3Red / H3Yellow / Black = our H3Black). Addresses are ENG HD; offsets are SoD_SP.dll's. Fields: `Options::SodSp`.

| Option (index) | Hook | Ours | Effect |
|---|---|---|---|
| CombatRMBTextbox (12) | HiHook 0x476445 | `SodSpQuickView`, combat_manager.cpp | the right click window of an enemy stack stays open |
| CombatCoordinates (13), ShowHitPoints (14), ShowMoveSequence (15) | HiHooks 0x493053 (damage range), 0x492e4f (combatMessage), 0x5a8bf9, 0x5a8ad5 (spells) | ui/combat/sodsp_hints.cpp | parts of the hint line; 0x5a8bf9 is reached by every spell of spellTargetMessage, Sacrifice too, but not by the teleport's destination (0x5a8ad5) |
| TurboAnimation (16) | HiHooks 0x496590 (effect on a HEX, GOG 0x496a10), 0x479bed (addArmy's fizzle) | `mod::TurboDelay` | delay >> (speed / 2 + 1), 0 at speeds 8 and 9 |
| RealKills (20) | LoHook 0x4708f7 | combat_results.cpp | the results window leaves out clones and summons; display only: experience and necromancy are computed elsewhere |
| H3.CombatAnimation.dll | 0x495c50, 0x4631e6 | `AnimateWaitingStacks` | waiting stacks step every 95..105 ms, one safeRandom draw a step |

Loaded behaviour without an option: the kills estimate (hint line, spells), the doubled damage of two strikes, the
heal and raise estimates, durations over the panel's spell icons (0x46d12b, 0x46d4cb, 0x46d9f0), "%dk" losses past
9999 (0x470d82), ten combat speeds (18 references moved to the DLL's table; ten marks in the options window;
checkConfigFile 0x50b558), the map maker's "no combat cheats".

Details worth knowing:
- The move sequence (0x1000b380) reads the chosen entry's index after the swap, through a pointer to its old slot: the
  place goes to the entry swapped out, and the chosen stack can keep 0. Ported as is (2000 battles equal).
- The damage part appears only when the game itself prints a damage (creature information "all statistics" on).
- At the call 0x479bed SoD_SP's hook is chained with HD_SOD's HiRezCore link, which has its own clock.

Stand (`h3_hdstand HdCombat_SodSp`, 7 tests, 0 differ): MoveSequence 2000 battles; HintLine 2614 ranges and 3999
lines; SpellHint 3189 lines and 3189 teleport lines; RmbTextbox 500 clicks (the quick flag); whole 800 x 600 screens
at 16 bpp: OptionsWindow 40 windows with 158 clicks, Durations 160 panels, Results 50 windows with RealKills on and
off. TurboAnimation and CombatAnimation: Diff_CombatScreen* and Diff_CombatSequence_* with
`H3_HD_OPTIONS=<option>=0|1`, pixels, clock and random numbers per step; the results equal the baseline run
(`RealKills=0`) in both states, whose own failures are the stand's (see below).
The hint line's coloured text is compared by pixels in an option run with H3.TextColor=1 (Diff_CombatInput, 2026-12-26).

The UI stand (ui_stand.h) now also runs on the ENG HD image: `GogAddr` constants translate through
`res::EngFromGog`, HD must be undone first (`hd::OriginalWith` before the `Session`). Baseline differences there,
without any option: rows without a background name (GOG draws default.pcx, the HD image nothing; the test names a real
one), and 37 of 297 cases of Diff_CombatSequence_Action, mostly its battles with a failing network send (the image
sends nothing on the stand, ours does): the stand's own fault, fixed ("The stand's old baseline").

In h3_game (screenshots looked at): the hint line for a move, a view, an attack ("from-to" cells) and a spell, the ten
speeds, the right click window, idle animation, the results window, the page of the options, three options switched off
in a running game before a battle. Not seen in the game itself: durations over the icons, clones in the results window.

Deliberate differences: a spell hint without a casting hero or on a stack of 0 hit points (SoD_SP faults) keeps the
game's line; the added words follow the game's language; the options window's Default button moves the speed mark to
the default (SoD_SP's handler dereferences the removed speed buttons and crashes).

The hook 0x4762f0 (Alt + right click on a hero opens the hero screen): done, "SoD_SP's last functions". The colour rows
have no effect of their own until B6's `{~Name}` tags are merged: `ui::SodSpColorTags()` then has to follow
`Options::Hd::textColors` (one line); until then the parts use the game's `{text}` highlight.

## Block B6: system widgets and fonts (2026-12-22)

HD_SOD.dll addresses at its preferred base 0x01000000, H3.TextColor.dll's as offsets.

### The options, their rows and HD's defaults

| Field (= row) | HD's option | Section | Shipped | Where the default comes from |
|---|---|---|---|---|
| `textEditBox` | HD.UI.Ext.TextEditBox (bits 1 and 2) | interface | on | `Settings\#default#default.ini`: 1,1 |
| `msgBoxDblClick` | HD.UI.MsgBox.DblClickSelect | interface | on | the same file: 1 |
| `mainMenuSysMenu` | HD.UI.MainMenu.ShowSysMenu | interface | on | the same file: 1 |
| `clipCursor` | HD.UI.ClipCursor = 1 | interface | on | the same file and `#default#sod.ini`: 1 |
| `clipCursorToggle` | HD.UI.ClipCursor = 2 | interface | off | HD's value is 1; 2 goes before 1 when both rows are on |
| `textColors` | the pack H3.TextColor | interface | on | no setting: in force whenever the SoD_SP pack is loaded |
| `fixFontHighlight` | HD.Fix.Font.HighlightedText | fixes | on | `#default#default.ini`: 1 |
| `fixFontNegativeShift` | HD.Fix.Font.NegativeShift | fixes (advanced) | on | the same file: 1 |

None of them was ported before. HD-only behaviour outside the options (HD posts every mouse button as message 0x309, it
swallows Ctrl+Tab whatever UI.ClipCursor says): Ctrl+Tab is taken while HD is on; the mouse message only while a window reads it.

### What HD's handlers do

- **HighlightedText** is not a y offset (the older note was wrong): the original's DrawStringExecute starts every
  wrapped line with the highlight off. HD keeps the flag in a variable (0x01116888): LoHook 0x4b51f0 clears it at
  DrawBoundedString's entry, 0x4b50a8 / 0x4b50b5 set and clear it at `{` / `}`, the DrawCharacter HiHook (0x01036660)
  adds 1 to a colour below 0x100 when the flag is on and the line's own is not.
- **NegativeShift**: two MOVSX -> MOVZX. The Russian exe has them already and h3_game always indexes unsigned, so the
  row makes no visible difference in our game; the English original reads before the font object.
- **H3.TextColor**: `{~Name}text}` and `{~#RRGGBB}text}`; 166 names of the pack's ini (built in:
  `h3::res::kNamedTextColours`). DrawBoundedString's text is replaced by one without the tags and a colour per
  character; the list and the position are one pair of globals that outlive the string (reproduced). The hook at
  0x601bcf is one-shot: it reads the names at the game's start and removes itself, so the reference install does have
  the colours (the older note said its patch was missing). Measuring functions are not hooked: a tag still counts in
  widths computed elsewhere.
- **TextEditBox bit 1**: asciiConvert asks ToAscii with the current layout; without a character the original's table.
  **Bit 2** (0x01021bd0): Ctrl+V / Shift+Ins paste (Unicode text before ANSI, cut at the first CR, LF, `{` or `}`, 0x22f
  characters at most, whole or not at all), Ctrl+C / Ctrl+Ins copy the whole text, Ctrl+Backspace deletes the word
  before the caret, Ctrl+Left / Right move by words, a click places the caret. There is no selection in HD's box.
- **DblClickSelect**: normalDialog of type 7 or 10 sets a flag that lasts until the outermost box closes; a double click
  is then Enter's press and release instead of a click.
- **ShowSysMenu**: the middle button's release or F5 (not Shift with the right button, as the older note said) in the
  three handlers; the system options window without its five game buttons, with DiBoxBck.pcx over their place and the
  return button ending the dialog; the original handler runs after it.
- **ClipCursor 1**: only while Ctrl is held. **2**: Ctrl+Tab switches; the clip is set again after WM_MOVE, WM_SIZE,
  WM_ACTIVATE and F4. The rectangle is the client area without its left column (HD.ClipRect starts at 1).

### Deliberate differences

Kept because HD reads or writes memory it does not own there:
- A paste into a text already longer than the box's limit: HD's length goes negative and it faults; ours pastes nothing.
- A caret past the text's end reads nothing, HD reads old memory there. A colour position outside the list: no colour.
Nothing a player can see:
- H3.TextColor's 555 mode is not modelled (no such output); its 32-bit mode is, `TextColourTo32`.
- The mouse message 0x309 is posted only while a window reads it. A failed SetClipboardData frees its memory.

### Tests

Stand (`tests/difftest/hd_diff_widgets.cpp`, HD's own handlers): `HdWidgets_Fonts` (all eight combinations of the three
font options over every font of H3bitmap.lod), `HdWidgets_TextColorNames` (the pack's own table read by its own code),
`HdWidgets_KeyLayout` (every loaded layout x 128 keys x 6 qualifiers x Caps Lock), `HdWidgets_TextEditBox` (6000 random
key / click / clipboard cases), `HdWidgets_WindowMessages` (400 random message scripts with nested boxes, the three
clip values), `HdWidgets_MenuSystemOptions`. The clipboard and pointer imports of HD_SOD.dll (and of the test) are
replaced for the test: neither the player's clipboard nor the pointer is touched. The original's pixel colour hook of
H3.TextColor (0x4b4f74) is installed by the game's start, which the stand never runs: the test calls the DLL's own
one-shot handler with a stand-in patcher and puts the hook there itself. Unit: `tests/unit/test_hd_widgets.cpp`.

In the real game (h3_game --hidden --script, GDI output, the screenshots looked at, options on and off):

| Row | Compared with HD's handler | Seen in the game | Not compared |
|---|---|---|---|
| `textColors` | pixels, names | a user map's `{~red}` title in the lobby, message boxes, map description | the 555 / 32-bit modes |
| `fixFontHighlight` | pixels | a three-line highlighted message box, on and off | - |
| `fixFontNegativeShift` | pixels | nothing to see (our game always does so) | - |
| `textEditBox` | text, caret, posts, clipboard, redraw rectangles; layout characters | the save window: Russian letters, a click between letters, typing there | the box's picture (the original's drawing, unchanged); the real clipboard |
| `msgBoxDblClick` | messages taken and posted | a treasure chest: on - the gold taken, off - only selected | - |
| `mainMenuSysMenu` | widgets, their places, the order of calls | F5 and the middle button in the main menu, the return button | the window's pixels against HD's (the stand has no running window system); the game type and campaign menus not photographed |
| `clipCursor`, `clipCursorToggle` | the ClipCursor calls and rectangles | not run: a test must not hold the player's pointer | the real pointer's stop at the edge |

The scroller of a long text (the map's description) draws each line as a string of its own: a highlight or a colour ends
with the line there, in HD too (its flag is cleared at DrawBoundedString's entry).
The script got two steps: `dblclick x y`, `mclick x y`. An `h3_mod.ini` written by hand needs the values in
`[Mod.hd.Rules]` (`Enabled=1` in `[Mod.hd]`): the built-in rows are of the scope "rule" and default to off.


## Block B5 part 1: quick army management (QAM) and the town screen (2026-12-21)

Settings: `UI.QuickArmyManagementMode` is HD's run-time variable `HD.Option.ArmyMngMode`; `UI.Ext.TownMgr.AvailableInsteadGrowth`
is `HD.Town.ShowAvailableCreatures` (one option); `UI.RecruitDlg.AutoSet(.Max)` are `HD.UI.RecruitDlg.AutoSet(.Max)`;
`HD.UI.Ext.TownMgr` has no sod.ini key (#default#default.ini "1 , 1"). Shipped: AvailableInsteadGrowth 1, mode 0,
AutoSet 1, Max 0; the pack ExchangeHeroesCastle loaded.

HD.SoD's installer 0x0103c0b0, with `HD.UI.Ext.TownMgr & 1`: HiHooks 0x5d3640 townManager::main -> 0x0100f670,
0x5c7800 setArmyCommand -> 0x010109b0, 0x5d5010 doCommand -> 0x01010c60, 0x5d0d10 type_garrison_base_window::
windowHandler -> 0x010105f0; then with ShowAvailableCreatures: 0x5c3fdd (the growth texts' TextWidget: "tiny.fnt",
y + 2) -> 0x0100c680, 0x5c5f40 setBonusDisplay -> 0x0100c870. HD.TE's in-town chat (bit 2, see below): 0x5c38d0 -> 0x010bfc70 (edit
field 0x1b59, 127 chars), 0x5d3640 -> 0x010bfdf0, LoHooks 0x5d382f / 0x5d590d -> 0x010bfc20. AutoSet: 0x5502a0
recruitUnit::open -> 0x01038d30, 0x550d40 main -> 0x01038b20. ExchangeHeroesCastle: a 0x5d3640 HiHook in the pack's
own DLL (handler 0x10001000).

QAM (`src/h3/town/hd_qam.*`, ported 1:1): the dispatcher FUN_010c9e40(modifiers, army, slot, other, ownerHero,
current) with the exact qualifiers Shift 1 (split: mode 0 even over the creature's stacks + one empty slot
FUN_010c8ed0, mode 1 half to the first empty slot FUN_010c8e00), Ctrl 4 (one creature to the first empty slot; a
stack of one merges into another of the type with more than one: FUN_010c8b30 / 010c8af0), Ctrl+Shift 5 (one to
every empty slot), Alt 0x20 (gather FUN_010c90d0), Alt+Shift 0x21 (dismiss: asks genrltxt 13 (line 0 when the table
has 13 lines or fewer) style 2 when the army has more than one stack, or always for an army without a hero), Ctrl+Alt
0x24 (move the stack, mode 0 merge first FUN_010c9400 / mode 1 same slot first FUN_010c9140; a hero's last stack
leaves one creature, FUN_010c9680 / 010c9290; on the owner cell: every stack, strongest first by level, HD's upgrade
tier table FUN_010ca400 and speed, FUN_010c9870, or keeping one of the last FUN_010c9b20), Ctrl+Alt+Shift 0x25 (move
all, a hero keeps one). 0 returned: the original handler runs.

Town main 0x0100f670 (ours `TownManager::HdMain`): select on the town list (0x9b..0x9d) clears the divide mode and the
selection first; a left click on a garrison / hero slot or portrait selector runs QAM when the strip is the
network-local player's, the local player is current and the strip has an army (Ctrl on the portrait: the two armies
swapped, FUN_0100f5c0); a selection plus Shift onto another slot of the same creature (or from an empty one) keeps the
original split. Space (key up; the chat field not focused) moves the visiting hero into an empty garrison, the
garrison hero out, or swaps them through town::swapHeroes when both heroes and the town are the network-local
player's; HD's mouse wheel (0x20a) turns the town list. After the original, key down G opens the thieves' guild when
the local player has a town with a tavern or building 22 (any town type: HD's own count FUN_010caa20), B the
marketplace from any town (FUN_010ca980: the local player's towns with a marketplace, capped at 10; the visiting hero
only where this town has one), F10 swaps the armies. setArmyCommand 0x010109b0: a hero's only stack of more than one
creature onto an empty slot / the same creature offers towncmd 6 / 2 with the plural name ("{?}" past the creature
limit), commands 10 / 11, which doCommand 0x01010c60 runs as FUN_010c95d0 (all but one creature). doCommand also
refuses viewing a hero of another player, moving a visitor of another owner than the town's into the garrison, and a
swap unless both heroes and the town are the network-local player's. The garrison window's handler 0x010105f0 is the
same QAM (top owner cell widget 100, bottom 0x7c; both armies required) and F10 after the original.

The creature panel's click rectangles (FUN_010cd440 / 010cd5e0 / 010cda60, list 0x0111a1d4) are filled only by the
town screen constructor's HiHook 0x0101fd90 that UI.HiRezCore installs, at every size (after both arms of its size
check, 800 x 600 included).

Recruit AutoSet (ours `RecruitManager::Open / Main`, `hdqam::Recruit*`): open runs the original, then main with Max's
release (through HD's main hook) and sets the amount to 1 or, with .Max, to all; Max toggles all / one (its right
click does nothing); a click on another creature keeps the amount (at least 1); FUN_01038a00 clamps to 0..maxAvail and
updates the slider, the accept button, recruitUnit::update(0, -1) and the window. A dialog ending (main 2) with a town
screen open redraws the town window.

Stand tests (`tests/difftest/hd_diff_town.cpp`): HdQam_Dispatch (60000 random clicks: HD's dispatcher against ours
over a stand-in creature table and GENRLTXT, the dismiss question trapped), HdQam_MoveAllButOne, HdRecruit_AutoSet
(HD's open / main hooks with stand-in window, slider and button against the amount rules).

The handlers' click scripts (same file): HD's 0x0100f670 / 0x010109b0 / 0x01010c60 / 0x010105f0 are called directly over
a stand-in townManager (strips, town and hero records, player lists) with the original behind them and the game
functions they call trapped; ours run on a real TownManager / GarrisonWindow over the same game. HdTown_MainScripts
(clicks with every qualifier, keys, the wheel), HdTown_Commands (setArmyCommand, doCommand, the garrison window). When
HD hands a message on, ours must equal our own original handler on it; when HD consumes it, the return, the armies, the
selection, the hero moves, the questions and the windows opened are compared.

**Town.ShowAvailableCreatures** (`Options::Hd::showAvailable`, with extTownMgr; = AvailableInsteadGrowth): 0x0100c680
creates the panel's texts in tiny.fnt two pixels lower. 0x0100c870 (after setBonusDisplay) keeps the texts' numbers (the
growth, 0 when the text is not a number; "+5" is 5) in 0x01116b08[8], then FUN_0100c6d0 writes "%d" of the dwelling's
stock (uint16, currentDwelling[level]) or of the portal's count (when it has a creature), "" in an empty cell. The cells'
levels are FUN_0100f3c0's list: the levels with a dwelling included, then the Dungeon's Portal of Summoning (building
22). Mouse moves over the texts (0xac..0xb3) in 0x0100f670 put Town.Growth ("%s. {Growth: %d per week.}", the plural
name, the kept number) into the status line. Stand test HdTown_ShowAvailable (texts, numbers, the status line of every
cell). Town.Recruit / Town.Available belong to HiRezCore's panel (group C).

**ExchangeHeroesCastle** (`exchangeHeroes`, an option of our mod since 2026-12-26, docs/our-mod.md): the pack's handler 0x10001000 runs the chain; when it returned non-zero and
the message is E's key up (0x12) with a garrison and a visiting hero, advManager::heroSwap 0x4aaa60 (garrison hero left,
visiting right), resetStrips 0x5d5930, redrawTownScreen 0x5d5810, return 1. Its LoHook 0x4aac1b (0x10001110) leaves out
heroSwap's redrawAdvScreen. Ours: `TownScreenWorld::heroSwap`. The pack tests neither the town's owner nor whose turn it
is, nor Shift / Ctrl / Alt; the key is its scan code, so the layout and Caps Lock do not matter. heroSwap does not call
exchangeSpells (the map's doEventHero does): E in the town teaches no spells of Scholar, with the pack as with ours.

Compared with the real DLL since 2026-12-25 (`Diff_TownExchange`, run by HdPicture_TownExchange_Hd / _SodSp: whole
pictures after every message, heroes, garrison, dialogs, sounds). Found and fixed: the meeting's button "select the right
hero" ends in setHeroContext's forceMouseMove, so HD's town shows its hint line at once; ours waited for the mouse.

A defect of the pack that ours leaves out on purpose: for heroSwap it links the adventure map's manager behind the town
in the executive's list, and it returns with `mov al, 1` (the rest of eax is redrawTownScreen's), so the executive does not
take E's release as consumed and hands it to advManager::main, once a meeting (the test counts it). By the code
(homm3-decomp advmgr.cpp:1230; not run) the map ignores the key itself, but main's start still runs with the town open:
the map scrolls a step if the pointer is within 16 pixels of the screen's edge, and if the turn's time ran out in the
meeting, the message about it appears and nextPlayer is called with the town still on the screen. Ours closes the town
first, as the game does without the pack.

**Fix.Crit.MpNotMeTownQV** (`fixTownQuickView`): 0x5d4659 `EB 15` -> `EB 5B`: a right click on a cell of the town list
with no town (another player's turn, fewer towns) shows no window; the original reads getTown(-1) = NULL. Also checked
against the patch's reading only.

**As the player sees it** (2026-12-22, h3_game hidden with `--control`, map "A Hard Journey", `nwczion`, screenshots
looked at; the same script with the options off beside it). Drawn right, no leftovers:
- extTownMgr / quickArmy: Shift, Ctrl, Ctrl+Shift, Alt, Ctrl+Alt clicks and the dismiss question, F10, Space (into the
  garrison, the swap of two heroes), G (thieves' guild), B (marketplace), "all but one". Not looked at: the garrison
  window outside a town, the wheel, Ctrl on a portrait.
- showAvailable: the numbers (tiny.fnt) and the growth in the status line. Found there and fixed: the text was English in
  the Russian game; it is `hd.town.growth` of lang/en.json and lang/ru.json now (HD's own #en.ini / #ru.ini texts).
- recruitAutoSet (1) and recruitAutoSetMax (all) with the slider and the cost; exchangeHeroes: E, the meeting, back.
- fixTownQuickView: not looked at (it needs another human's turn; what it shows is nothing).
Pixels: no whole-screen comparison with the stand (our screens' pixel stand is GOG only; HD's handlers run there over
stand-ins that draw nothing). showAvailable's widgets are compared by HD's constructor call (place, size, font, colour);
drawing itself goes through the original widgets, compared by pixels on GOG (Diff_Font_Draw, Diff_Ui*). None of these
options needs a picture of HD's.

**HD.UI.Ext.TownMgr bit 2 is not a town rename** (R-UI's reading was wrong): it is HD.TE's multiplayer chat inside the
town. Ported on 2026-12-25, see "HD+: the town and the other windows" at the end.

**Fix.Cosmetic, town part** (spec; waits for HD's pictures, D1): the garrison window's height 0x188 -> 0x18b (0x5cec51);
doCommand 0x5d52cf 13 NOPs (no redrawAdvScreen after the garrison hero's view); Hill Fort window style 0x12 and its
background in the player's colour (0x01012d60); the university's univers2.pcx in the player's colour and box64x32.pcx
replaced (0x01037f90); the quick town / hero windows moved by 5 and backed with HD_QVBK.pcx (0x01016640 / 0x010164f0);
0x01016310, 0x01012ca0 (not read in detail).

## Block C0: 32-bit colour (2026-12-22)
Design and the table of HD against ours: `docs/true32.md`. HD.True32 is `HD_TC2.dll`; it is installed with
`<Graphics.Mode>` 4 or 5 (shipped: 5). Its hooks are direct ones with the original's calling conventions, so the stand
calls the image's functions. Where HD keeps its wide tables: TPalette16 +0x218 (a pointer over the last two 16-bit
entries), Bitmap816 +0x24c, font +0x1254. A Bitmap24Bit has its map at +0x2c.

Bit for bit equal to HD (stand, `HdTrue32_*`): surface copies with and without the key, Grab, FrameRect, both Darken,
Colorize by hue and saturation, the eight sprite decoders, 8- and 24-bit pictures, every character of the nine fonts,
palettes from 24 bits, Cycle, Gray, and since 2026-12-24 AdjustSaturation / AdjustHSV: HD has its own HSV code for the
32-bit table (0x02006130, 0x02006280; clones, bloodlust, grey stacks), which also loses the blue of a colour whose red and
blue are equal and the brightest; ours is the same (`h3/res/hsv.cpp`).

HD's errors, repeated since 2026-12-24 (a 32-bit screen is HD's work, the original has none):
- FillRect stores the 565 number as the 32-bit pixel (the game's own fills are 0); our own windows use `FillColour`.
- Colorize with a 565 colour takes the number's bytes for green and blue: grey.
- DrawAdvObjWithFlagAlpha (0x47ce10) halves the flag colour's 565 number as it is in its half-transparent branch.
- AdjustSaturation / AdjustHSV have HD's own HSV code: 0.3 % of the channels differ by 1, and 0.04 % by more: the blue of
  a colour whose red and blue are equal and the brightest is lost.
- The Smacker DLL's 565 pixels are widened without the low bits (white turns slightly green).

- The Smacker DLL's 565 pixels are widened without the low bits (white turns slightly green); ours stretches them.

Running: `H3_HD_DIR=<...>\Reference\HD_Stand\game_tc32` (a copy of game_ui with `<Graphics.Mode> = 4`),
`h3_hdstand HdTrue32_`. On the 16-bit copies these tests skip.

Fixed on the way: the GDI output of an odd width (1707) had rows that were not whole dwords; the radar stepped its rows by
800 pixels on every surface.

## Block B3 part 1: the adventure screen's options (2026-12-22)

Read from HD_SOD.dll (base 0x01000000; `Reference/HD_Stand/ui_research/handlers_d1.c`, `handlers_te.c`) and SoD_SP
(`Reference/HD_Stand/sodsp_handlers.c`, `a0a/sodsp_all.c`). ENG addresses. "Own turn" = getLocalPlayer 0x4ce670 is
g_currentPlayer 0x69ccfc. HD ships `UI.MapGrid` 1, `UI.Ext.AdvMgr` 1,1,1, `UI.Ext.TownPortalDlg` 1, `UI.Ext.SpellScroll`
1, `UI.ReplayOwnTurn` 1 (#default#default.ini; #default#sod.ini overrides none of them).

### HD.UI.Ext.AdvMgr bit 1 (HD.SoD)

- **main 0x408710 -> 0x0101da00**: 0x309 with code 0x208 (the middle button's release) opens the popup menu 0x0101b490
  at the mouse, returns 0. After the original: the wheel (0x20a) with x >= W - 0x36, 0xc2 < y <= (TownList.L + 1) * 32 +
  0xc3 calls doTownKnob 0x403280(up = delta > 0).
- **processKeyPress' call 0x4089dc -> 0x0101d850**: the original; when it returned non-zero, by scan code: R 0x13 flips
  HD.DimDoor.ShowRect; G 0x22 setPointer(0, 0), the thieves' guild (0x010cab00: only when 0x010caa20 counts a tavern); B
  0x30, own turn: setPointer(0, 0), the marketplace 0x010ca980(0), redrawAdvScreen(1, 0); F5 0x3f the popup menu.
- **Popup menu 0x0101b490(x, y)**: moved inside the screen (x + 0x70 <= W, y + 0xf6 <= H), buttons 0x40 x 0x20 at x + 0x14,
  y + 0x14 step 0x22: 10 TPMrkBu5.def (marketplace), 11 tptav02.def (thieves' guild), 13 qcb.def (quick combat, frame
  2 * on), 12 ddb.def only when W > 800 or H > 600 (DimDoor.ShowRect), 15 mapgrid.def when HD.UI.MapGrid (frame 2 * on),
  14 repmt.def when ReplayOwnTurn and own turn. Box: dialog frame (x, y, 0x68, last button's y + 0x34) in the local player's
  colour, shaded. It closes on a button's release or on the right / middle button's release (0x309, 0x205 / 0x208:
  handler 0x0101b3c0); redrawAdvScreen(1, 0); then the action: 13 flips quick combat 0x6987cc and saves the
  configuration (0x50c370), 14 replays the own turn 0x01049f80, 12 / 15 flip their variable.
- **processSearch 0x40ebf0 -> 0x0101ac00**: not the own turn: the original. Hero with movement == max movement: the
  question WantDigAsk (type 2); not OK returns 1. No current hero: returns 1.
- **processSelect 0x409740 -> 0x0101c290** (left press). Ids 2000..2007 on the own turn: the army shown is the hero's
  (bottom view type 3; hero +0x91) or the current town's garrison strip (type 4: town::getArmy 0x5c1860, only the
  player's town); slot by 0x0101bd20 from the mouse: x - (dx + 0x266), y - 400 (0x1d0 with the 8-hero list), the seven
  cells of the table 0x660bd0 {x, y}: x-1 .. x+0x22, y-7 .. y+0x27. No army or no slot: falls through.
  - Selected slot s (0x011145d8, -1 none), clicked slot c. With s, Shift held (qualifier & 1), c != s and c empty or of
    the same type: splitArmy 0x449b60(s, army, c, 0, 0), s = -1, updBottomView(1, 1, 1).
  - Else QAM Dispatch(qualifier, army, c, none, hero or -1, -1). Non-zero: s = -1; type 3 and qualifier 0x21 with a
    hero: reseed 0x40ebe0(0, 0), hero +0x49 = getMobility 0x4e5000, showRoute(0, 0, 0), redrawAdvScreen(1, 0);
    updBottomView(1, 1, 1).
  - Zero, no s: a filled slot becomes s and is framed (0x0101bde0: twcrport-style 36 x 36 frame picture at dx + 0x264 + cell x,
    0x18e + cell y, + 0x40 with the 8-hero list).
  - Zero, s == c: viewArmy 0x4c6910(army, c, hero, 0, 0, 0, stacks > 1 (1 for a town), 0); a type changed: the hero's
    recompute as above, s = -1, redrawAdvScreen. Else same type: merge (Merge(s, c)); other: Exchange(s, c); then s =
    -1, updBottomView(1, 1, 1).
  - Any other id on the own turn: s = -1, removes the selection (0x402bc0(1)).
  - Hero row (portrait / locator): Alt held swaps the hero at topHero... **as HD writes it: entry `slot` (without
    topHero) with entry 0**, redrawAdvScreen(1, 0); else the original's view / setHeroContext.
  - Town row, index i = topTown + line: LShift swaps with i - 1 (i > 0), LCtrl with i + 1 (i < count - 1), Alt with 0;
    redrawAdvScreen(1, 0); else the original's.
- **processDeSelect 0x4099d0 -> 0x0101bef0**: ids 2000..2007, own turn, army and slot as above: returns 1 (the bottom view
  does not cycle); else s = -1 and 0x402bc0(1). The five long-list buttons: ported in C1.
- **processRightSelect 0x402e70 -> 0x0101ccf0**: own turn, ids 2000..2007: a filled slot opens viewArmy(..., popup 1),
  returns 1; the list rows give the quick views at (dx + 0x1ec, the row's middle).
- **processHover 0x40e1cc / 0x40eb47 -> 0x0101d330**: the same hints as the original over the lists (ids of HD's lists).
- Patches 0x452708 (3 NOPs), 0x452723 (`add edi, 8`): the bottom view's army text widgets (to read).

### Bit 4 (HD.TE)

- hover 0x40e1cc / 0x40eb47 -> 0x010bd4c0: a hero of the list: the original's text (name, class) then MovementPoints2
  (text, max +0x4d, current +0x49 as pushed: "%d / %d" = check the order in the asm).
- right click 0x408955 -> 0x010bd8a0: a movement-bar id (ID20 row): the box MovementPoints1 (name, string 0x0110cc0c, two
  numbers), else the original.
- quickInfo 0x413720 -> 0x010b4f80: an artifact (cell type 5) in a visible cell: a 0xa4 x 0xa4 box at (x * 32 - 0x42, y * 32
  - 0x42) kept in the screen, "%s" artifact word (medfont, 0, 0x18), Artifact.def picture at 0x3c, 0x3c, the name (0x10,
  0x5e, w - 0x20, 0x40). setRolloverText 0x40b158 -> 0x010b5280: "%s (%s)" (0x6a7a68, the artifact's name).

### HD.UI.Ext.TownPortalDlg

0x41d6db (townGate at mastery 2+) and 0x5d88a0 (the Castle Gate) -> 0x01037a30: HD's window 0x01036ce0(gate 0 / 1) instead of
TTownGateWindow. 0x145 x 0x237, centred, type 0x12, player's frame; title (0, 0x20, w, 0x1e, bigfont, colour 7); picture
SpellScr.def frame 9 at (0x79, 0x3d, 0x53, 0x3d), or hallinfr.def frame 0x16 at (0x58, 0x39, 0x96, 0x46); genrltxt 687 at (0x21,
0x8e, 0x106, 0x14, smalfont, 2); rows (count 0x01114610) of 32 from y 0xa3: itpa.def (0x20; id 10 + i; frame type * 2 + fort ? 0
: ... + 2), the name (0x56, 200 x 32, smalfont, id 100 + i, colour 1, **8 when a visitor stands there**), tp_sel.def (id 300 + i,
frame 1 = chosen), a line picture above each row; scroll bar (0x115, 0xa3, 0x10, rows * 32, id 1000); OK 0x7802 at (0x20, 0x1e3)
(disabled until a town without visitor is chosen), Cancel 0x7801 at (0xe4, 0x1e3) in Box64x30.pcx. List: Town Portal = the
player's towns in list order, then the allies' in game order, **towns with a visitor included** (the hero's own town gets
its visitor field written); Castle Gate = the player's Inferno towns with a gate, then the allies' when 0x011167dc (`<HD+> = 1`, as shipped).
Choosing a row in the Town Portal window centres the map view on that town (0x412ba0), Cancel puts it back. No double click.
Texts in lang: none of HD's own.

### SoD_SP

- **AdventureCoordinates** (option 11th in the dialog, byte 0x1006669b; LoHook 0x40d0db, single player): the rollover text
  gets ` {~<colour>}(x, y, z)}` (format "%s {~%s}(%d, %d, %d)}"), the cell from advManager +0xe8, only inside the map. With
  Alt held at the last hover (0x10066670 == 0x20, set by the key handler: Alt down re-runs setRolloverText) and a path to
  the cell, the text is replaced by "Movement Cost: {%d}" (/general/movement). Colour `AdventureCoord` = H3Cyan.
- **AIMinimap** (0x100666a5; HiHook 0x4ca440, single player): game::showHeroesLogo is not called; WinMain sets HD's
  variable HD.Minimap.ShowAI.
- **ResourcesFormat** (0x10066693, single player): the resource bar 0x5591b9: >= 1000 "%d,%03d"; >= 1000000 "%d,%03d{k}";
  >= 100000000 "%d{M}"; >= 1000000000 "%d,%03d{M}". 0x4f55f8 (a message box's icon, value > 999) and 0x571709 (a quest's
  text, |value| > 999, then " " and the resource's name): commas every three digits.
- **The loaded hooks**: 0x4025f5 (a cheat's experience flag), 0x40755f (the call skipped with the map's feature 2),
  0x4089ab (main: Shift / Ctrl clicks on the bottom view's stacks with a count < 1 are eaten; an army changed by them
  resets the seed, reseeds and shows the route 0x10039e20), 0x4089dc (keys: F9 quick save, Ctrl+F9 its name, Ctrl+F
  FindMe, F12 the options, Ctrl+F12 the colours, digits 1..0 recompute the hero's mobility), 0x409336 (F9 with Shift: the
  tactical save name "|..@"), 0x40a716 (Alt + right click on the map: the hero's biography box), 0x40b0e2 (setRolloverText
  starts with an empty text).

### What the stand corrected in the notes above

- The panel's ids HD answers are 2000..2023 (everything below 0x7e8), not 2000..2007.
- The Town Portal window has 9 rows. Choosing a row in the Town Portal moves only the radar (updateRadar), not the map.
- MovementPoints2's arguments are (text, movement +0x4d, maximum +0x49). MovementPoints1 is the name, "\r\n\r\n" and the two
  numbers in a normalDialog of type 4. The artifact's word goes into "{%s}".
- Alt + a click on the first town's row redraws though nothing is swapped; only Shift there returns without a redraw.
- SoD_SP: 0x40a716 needs **Ctrl** (not Alt), the biography is a normalDialog of type 1 (OK). 0x40b0e2 only clears g_text.
  0x4089ab reseeds the route only when the army is unchanged (ported, `SodSpPanelSelect`). Shift + F9 sets the command
  "load game" and presses the button of the running game's type in the next window. The name window takes 31 characters
  (its text says 15); an empty name brings the default prefix back; a quick save's number counts per day and per prefix.
- A widget's message of a right click does not carry the keys held (its qualifier is kModRight): SoD_SP reads its own key
  state, ours `AdvInputHost::KeysHeld`.

### Where it is

`h3/adv/hd_adv_input.*` (panel, lists, keys, digging), `h3/adv/sodsp_adv_input.*` (SoD_SP's keys, quick save names),
`h3/adv/event_replay.*` (the own turn's replay), `h3/ui/hd_box.*` (HD's dialog frame), `h3/ui/screens/hd_adv_menu.*`,
`hd_town_portal.*`, `hd_artifact_view.*`, `sodsp_save_name.*`, `h3/ui/advmap/adv_hover.*` (hints), `adv_radar.cpp`
(AIMinimap), `h3/mod/number_text.h` (ResourcesFormat). Options: `mapGrid`, `extAdvMgr` (bit 1), `advMovementHints` (bit
4), `replayOwnTurn`, `townPortalDlg`; `adventureCoordinates`, `colorAdventureCoord`, `aiMinimap`, `resourcesFormat`.

### Deliberate differences and what is left

- A swap that would take a town from an empty place of the list does nothing: HD swaps with towns[-1], the memory before
  the list, loses the town and draws a picture by the number it read there.
- SoD_SP's F12 and Ctrl + F12 are its own option windows: "SoD_SP's own option windows" below. Ctrl + F is the search
  on the map ("SoD_SP's last functions").
- Left from C1, done in "Block C1 leftovers": the radar's frame of the view at its real size (0x412ba0 -> 0x01016790).
- By eye only: HD's menu, the movement box, the artifact's window, the replay of the own turn, the minimap on the
  computer's turn, the rectangle of Dimension Door.

- Left from C1: on large screens the radar's frame of the view stays 19 x 18 cells; HD (0x412ba0 -> 0x01016790) draws the
  view's real size and hides it when both sides are >= 0x120.
- By eye only (2026-12-22): HD's menu, the movement box, the artifact's window, the replay of the own turn, the minimap on
  the computer's turn, the rectangle of Dimension Door. Since the test ledger (below): the menu, the minimap on the
  computer's turn and the rectangle are compared on the stand; the movement box and the artifact's window by their texts
  only; the replay is left.

### Tests

`h3_hdstand` in the `game_logic` copy: `HdAdv_PanelAndLists`, `HdAdv_TownPortalWindow`, `HdAdv_SodSpKeys`,
`HdAdv_Texts` (SoD_SP's numbers and coordinates against ours; HD's artifact names and movement points: the texts and their
order, put together in the test as our windows do), `HdAdv_MapGrid` (pixels, six sizes); h3_unit
`test_hd_adventure.cpp`; `h3_repaint_smoke`: HD's menu, the grid (on, scrolled, off), the Town Portal window on "Resource
War" with the spell given to every hero. The script's `hold N` keeps Shift / Ctrl / Alt down (re/notes/app.md).

## The test ledger (HD-L1, 2026-12-23)

`re/patchmap/hd_test_ledger.csv` has one row per injection of `re/patchmap/injection_map.csv`. Each row records: the
module, the hook, the original function, the options, the scope (in scope: SoD_SP, HD.SoD, HD, HD.True32, HD.MCR,
H3.LodTable and the small packs the mod reproduces; later: HD+, wzx_HW, the HD.TE parts the mod does not reproduce, the
Russian pack, block D3), our port's state (done / in progress / not yet / not needed), how it is compared (`hd`: a test
runs HD's or SoD_SP's own code against ours; `own`: our code alone, by unit tests and smokes; `asm`: proved from the
code, with a note), the tests by name, the stand folder and the option states.

`tools/scripts/hd_test_ledger.py` builds it from `injection_map.csv`, `hd_render_features.csv` (blocks), the option
lists of `tests/difftest/hd_options.h` and the manual rules `re/patchmap/hd_test_rules.csv`. A rule matches by address
(`0x<eng>[@module]`), function (`fn:` regex), option (`opt:`, `optre:`, `ported:`) or block / feature / kind / module.
The more specific match wins: address over function over option over the rest, and the later row within a level.
`--check` fails on any of these:
- a stale ledger;
- a done row without a test that exists (TEST names under `tests/`, `smoke:` executables of `tests/CMakeLists.txt`);
- a done row without a compare kind;
- a "not needed" row without a reason;
- a rule that matches nothing, or that names a missing test.

`tools/scripts/hd_verify_master.sh` runs the check. Regenerate the ledger after a change to the rules or to the option
lists: `python -I tools/scripts/hd_test_ledger.py`.

The numbers on 2026-12-23:
- 2951 injections: 2174 in scope, 777 later.
- In scope: 1301 done, 73 in progress (the other workers: SpellScroll / SpellDetails, the radar's frame, HD's
  large-screen leftovers), 94 not needed, 706 not yet.
- Of the done ones: 536 compared against HD's or SoD_SP's own code, 764 by our own tests, 1 by the asm.
- 381 original functions have a done injection. For 218 of them every done injection is compared against HD.

### Closed in this block

- **Dimension Door's rectangle** (`HdAdv_DimDoorRect`): HD's completeDraw HiHook (0x40f350 -> HD_SOD 0x01015c50) is
  called against ours over 100 random screens at six sizes. The test found a real difference. HD's handler runs after
  the original even when the original returned early, and then clears HD.DimDoor.ShowRect. Ours returned early too,
  without the rectangle. Fixed in `adv_draw.cpp`: `CompleteDraw` runs the original's part, then `DrawDimDoorRect`.
- **HD's menu** (`HdAdv_Menu`): HD's popup (HD_SOD 0x0101b490) and ours run the same random clicks, with the marketplace,
  the guild, the replay and the configuration's save trapped. The test compares the screens, the screen updates, the
  pointer, the dialog's return, the calls and the switches. It made ours follow HD in four places:
  - the window covers the whole screen (`0x010cc3e0(0, 0, width, height, 2)`), so the whole screen is saved and updated;
  - the shadow is darkened straight on the screen before the window saves the background, so it stays after the menu
    until the caller redraws the adventure screen;
  - the pointer is set to the plain one (0x50cea0(0, 0));
  - the exit returns 0 (HD's vtable takes TDimensionDoorWindow::exitDialog).
  What is done with the choice is now one function, `DoHdAdvMenuChoice`, which the game and the test share. HD's window
  ignores Esc: it closes only on the right or the middle button's release, or on a button.
- **The minimap on the computer's turn** (`HdSodSp_AiMinimap`): SoD_SP's two handlers (0x10017770, showHeroesLogo's
  HiHook; 0x100177e0, the radar's "human" term) are called in every state (option 0 / 1, single player / network, human
  or not) against `RadarInComputerTurn` and `ShowHeroesLogo`. WinMain's 0x4f823f only copies the byte into
  HD.Minimap.ShowAI, which no DLL of the stand reads: nothing to port. `Diff_ComputerScreen` uses GOG addresses only, so it
  cannot run as an option run on the ENG stand.
- HD-A6b's unreached sites (canLand 0x480728 / 0x48087e / 0x56bb5c, the search's skip 0x4b25b2): HD-A6c had already
  reached all four with no difference.

### Left

- The movement box and the artifact's window (HD.TE): only their texts are compared (`HdAdv_Texts`), not the windows.
- The replay of the own turn (HD_SOD 0x01049f80): only the call from the menu is compared.
- HD's key handler 0x0101d850 (R, G, B, F5) and the main handler 0x0101da00: their routing was read from the asm.
- SpellBook type 0x1e and 32-bit colour are not compared.
- AsyncSounds: the call sites of a visible battle.
- CursorShadowAlwaysOn: only its bytes.
- HiRezCore's town, overview, mage guild and View World: checked by eye only.
- ColorMode: View World and the video are not compared (the fades are: "Whole pictures").
- MpNotMeTownQV.
- B5's town screens: no whole-screen pixels.
- ShowSysMenu's pixels, ClipCursor, the text edit box's picture.
- F12: "SoD_SP's own option windows" below. FindMe and 0x4762f0: "SoD_SP's last functions".
- C2 to C5 and the LOD table: not yet.


## Block C2: the town screens at HD's sizes (2026-12-23)

HD_SOD.dll at 0x01000000. The windows' constructor hook 0x01013b50, the redraw hooks (0x01014060, 0x010200b0, 0x010133d0,
0x0101ed00, 0x01020030) and the numbers written into the town code only add the centre: our centred canvas does the same.
What HD adds beyond it:

- **The creature panel** (the town window's hook 0x0101fd90 fills the rectangle list 0x0111a1d4; the hook of
  townManager::main 0x0100f670 uses it; `HD.UI.Ext.TownMgr` bit 1). Eight cells 0x30 x 0x22 at x 0xe / 0x45 / 0x7c / 0xb3,
  y 0x1ca / 0x1fa, and the castle's icon 0x26 x 0x26 at (0x7a, 0x19d). The right and the lower edge count in.
  - Hover: the status line names the creature and the number. It prints 0 there without Town.ShowAvailableCreatures (the
    numbers are filled by that option's hook only); ours too.
  - Press 0x010cd5e0: the picture a pixel lower and to the right, dark edges, the click's sound. Release 0x010cda60.
  - A click recruits (the original's window, or the Portal of Summoning's); Ctrl: all at once (0x0100c9c0), Alt: all of
    the level's first creature. On the castle's icon: the window for every dwelling, Ctrl / Alt without it.
- **The window for every dwelling** (0x0100e1c0, handler 0x0100dce0): a column a dwelling, 0x6c wide, at least two columns'
  width; a lone column starts at 0x4c, else the first at 0x16. Ours: `HdBuyAllWindow`, `h3/town/hd_buy_all.h`.
  HD's slips: digits typed into the amount have no effect (ours too); the totals' loop steps to the next resource inside
  the levels' loop as well, so a resource may be missing (ours too), and it can step past the first one and read text
  pointers as costs (ours refuses that case; no random game of the test reached it).
- **The mouse beside the town** (LoHook 0x5d3848 -> 0x01020240): a move outside the window changes nothing. Ours:
  `Window::mouseOutside`, the platform then does not hold the position at the canvas's edge.
- **The quick look at a creature to recruit**: (336, 96) instead of (356, 16).
- **800x600**: HD fills the panel and moves the quick look there as well, and the garrison window has hd_tstat.pcx: ours too.
- The seven boxes over the bar's resource icons share one x (`HdLayout_TownBars`).

Tests (`tests/difftest/hd_diff_town_layout.cpp`, stands `game_c1_800x600`, `_1024x768`, `_1707x1067`; `hd_diff_town_panel.cpp`,
`game_logic`): HdLayout_TownWindow / TownMageGuild / TownDialogs / TownConstants / TownDraws / TownMouse / TownBars,
HdTown_RecruitMax / Panel (texts, state and the pressed cell's pixels) / BuyAll (every widget after every step) /
DigitField. The BuyAll test found one real difference: a lone column stood 22 pixels too far left.

Not compared: the whole town picture against HD's pixel by pixel (only the pressed cell is); our places of the quick hero
and town windows, the tavern's video, the market and the university are the original's numbers plus the centre, compared
with HD's numbers but not by running HD's windows. 0x46c9c0 is a battle window: block C4.

## Block C3: menus, scenario selection, campaign and network windows at HD's sizes; the scenario selection's fixes (B4)
Addresses are the ENG exe's; handlers are HD_SOD.dll's at its base 0x01000000. Center = HD.Center.X/Y.

### Only moved
Our windows are drawn in an 800x600 canvas at the centre, so HD's plain shifts are met without code: the three menus'
constructors (0x01013f50: the centre, type 0x24) and their updates (0x01014060), the network windows (TMultiPlayerWindow,
CMPInputDlg, onSearch, CHotSeatDlg), the lobby's popups, the random map's progress, the progress bar's cells, the campaign
text's blits. HD shows the menus' column again as (480, 0, 320, 600), wider than the original (`HdMenuColumn`).
CAnimatedDlg and CGameTransferDlg are centred on the whole surface ((W - w) / 2), which at 1707x1067 is a pixel off the
canvas's middle: `ScreenLayout::CentredX / CentredY`.

### The scenario selection
- HD.ScenarioDlg = (Center.X + 15, Center.Y); 0x2fe x 0x24f, type 0x10; the background picture at (11, 21) 400x564;
  hd_gselp.pcx at (3, 6), 0x2fb wide, over the whole window; the teams' hotspot at x 0x1b9. `LobbyWindow::HdPlace`.
- Everything the window draws itself goes 15 pixels to the right with it (`x +` at each draw). HD leaves the update
  rectangle of updateAllyEnemyFlags (0x5857b2) and of drawHeroAdvancedOption (0x58e1f3: the centre only) 15 pixels off;
  ours moves the first. The update shows pixels that are drawn anyway: no picture differs.
- "Reading the map files" (0x581330) is not written.
- The random map's panel (RanMapBk.pcx) keeps the original's place, so a strip of the picture under it shows at its left:
  HD has no patch there either.
- HD.Fix.Crit.ScenarioMgr.MapTime (0x58447f, 0x5844a9): the file's date and time are shown in every list, unless the random
  map is selected or a network client has no rows yet; taken from the list in use. The original shows it for saves and
  generated maps only.
- HD.Fix.Crit.MapsOver5000 (0x582e3b, 0x582ee1, 0x582efd, 0x582ff1, 0x583053): the found files' array grows; the original's
  has 5000 places.
- HD.Fix.Cosmetic's part here (0x57b521, 0x57b5cb, 0x57b675): the RIGHT arrows of the advanced options show frame 0 released
  and 1 pressed, as the left ones do; the original has them the other way round.
- SoD_SP 0x587272 (0x1000f9e0), without an option: after the generated maps' button from the random map's options the
  selected row is selected again, so the information is that row's and not the random map's.
- HD.TE's folders ("Folders" below), its random map page, the names of random maps and wzx_HW's seats ("The random map's
  page" below) are ported; HD+'s timer stays postponed.

#### Folders (HD.UI.Ext.ScenarioMgr.Folders, HD.TE, 17 rows; HD_SOD 0x010b57a0..0x010b7240)

Ours: `h3/ui/menu/hd_folders.{h,cpp}` (option `mapFolders`), the right button's file names option `mapFileNames`.
- HD.TE installs the folders inside its `ScenarioMgr & 1` branch (0x010ba530), so without `scenarioSetup` there are none
  (`HdFoldersOn`). The day's copy of a save (0x010bc9d0) asks for `.Folders` alone.
- The rows of the open folder's sub-folders stand before the files, in the order the file system gives them, ".." first
  below the root. Names that start with a dot are left out; in a new game's list also those whose path from the game's
  directory would not fit into the setup's 100 bytes. The random maps' list has no folders.
- A folder's row is a header with the version 0 and the description `<HD3FMDir>\name`, read from HD's own FM_Dir.m (new
  game) or FM_Dir.s (load and save; written once a run from the game's state at that moment, in the load window after
  initNewGame on FM_Dir.m). Ours writes that saved game's header into memory with the game's own writer and reads it back
  for each row: a save leaves out the handicaps and part of the header, and the rows show it. The conditions are 0x81.
- After setCurrentMap HD draws Begin / Load / Save once more and sends its rectangle to the screen (0x010cb6b0): the off
  state is seen at once, before the window's next update.
- Begin (0x010c4440) first draws one number of the **game's** generator for HD's random map window ("random" of its three
  choices, 0x010ba2b0), whatever game begins; it belongs to HD.UI.Ext.ScenarioMgr, ours goes with `mapFileNames` or
  `scenarioSetup` (one number, not two).
- With SoD_SP loaded HD's write of FM_Dir.s runs SoD_SP's hook of game::save: its own timed event stays in the live game
  until the next save replaces it. Not reproduced (nothing of it can be seen).
- Sorting and the size filter leave the folder rows alone (they stay first). A folder has no description, no map
  information, and Begin / Load / Save is off while it is selected.
- A click on the row or Enter opens it. The row selected in a list is the one it had last in this run (by folder; the
  three roots have keys of their own), else the newest file, else the first row; the list is scrolled so that it is the last row
  in view.
- The rows' name is drawn over a strip of FM_DirBk.pcx with FM_Dir.pcx: colour 7 when the row's place **in view** equals the
  number of the selected row in the list, else 1 (HD's slip: the colours are wrong in a scrolled list; kept).
- Remembered for the run, not in a file: the folder of the last new game begun, and the folder of the last game loaded; the
  window opens there. The save window opens in the folder of the last load; saving remembers nothing.
- The game is saved into the open folder only from the save window; automatic saves go to `games`.
- When the open folder has gone, the list falls back to the root.
- In a network game the host alone opens folders; each player gets the new list.
- The window's constructor hook 0x010bda90 with HD.Misc.TournamentSaver: the save window (mode 2) opens in the folder of the
  map's title (0x010bc190, the same as the days' copies), made with 0x010b1420, in any game; no title: the folder of the
  last load. Found 2026-12-26; it had been taken for a tournament's part. `App::OwnSaveFolder`, HdFolders_OwnFolder.
- Tests: HdFolders_Names, HdFolders_Header, HdPicture_Folders{NewGame,LoadGame,SaveGame}_{Hd,SodSp} (run each in a process
  of its own: after a SoD_SP stage the image no longer colours the titles, as with the HdPicture_Lobby* tests), and the
  part "folders" of h3_hd_windows_smoke. `H3_RNG_TRACE=1` names the draws of both sides on HD's stand too.
- The right button on a file's row (HD.UI.Ext.ScenarioMgr itself, not the folders): the map's whole title, in a new
  game's list also its file name in braces.

#### The random map's page, its names, the hot seat (HD.TE, HD+ and wzx_HW; 2026-12-25)

Ours: `h3/ui/menu/hd_random_map.{h,cpp}` (the window), `h3/rmg/hd_setup.{h,cpp}` (the generator), options `scenarioSetup`,
`renameRandomMaps`, `randomMapRules`, `computerHeroes`, `hotSeatNames`, `dayStampSaves`. Each function names the one of HD it
follows.
- The template chosen in the window gives the generator its `rmg.txt` (HD's fopen hook 0x619691 reads HD.File.RMG). Its line shows
  the players and the sizes; a size is counted in small maps of one level, islands count twice.
- Roads: one number of the game's stream is drawn at Begin whatever is ticked. With nothing ticked the roads are laid out and
  stay invisible, so the rest of the map is the same.
- Teams: the header says 8 teams; the generator's own draw of teams does not run.
- HD+'s seed (0x010991c0) hides the year and the second in the numbers; a neutral zone's creatures may be of any town the zone
  allows (byte 0x53c47f, 0x01098750).
- A computer's seat (wzx_HW) may get a town, a hero and a bonus. The town goes into the game, the hero does **not**: the
  original's beginNewGame reads the heroes of seated humans only. Kept as in HD+.
- The tables of towns and heroes close by a choice or a click outside them, never by Escape. While such a window opens it takes one
  click: the tests' script clicks twice.
- Begin with no file selected is only grey: HD shows no message (also with the folders off).
- The hot seat: the second name is "Player2", OK is on from the start and Enter goes on to OK. The patch 0x50e1aa stands in
  CHotSeatEdit's key handler only; in the network's dialogs Enter still goes to the next field.
- GAME_BEGIN (0x010ba4e0): a hot seat or network game is saved under this name right after the map is made, into the folder of
  the map. HD writes it whatever HD.Misc.TournamentSaver says; ours goes with `dayStampSaves` (both are on as shipped).
  It asks HD.f.isns first, which HD+'s start sets (0x0109aa17): nothing is saved with `<HD+> = 0`.
- The starting options' page (TM_ADVOP.pcx 0x57a4fb, the title 0x584d38, no line of help 0x584d72) is HD+'s, the random map's page
  (0x57a55a, 0x584e2c, 0x584e66) is HD.UI.Ext.ScenarioMgr's: with `<HD+> = 0` the first looks as in the original.
- 0x698a40 == 3 is the hot seat, 0x69959c the network: a condition "network or type 3" also holds at one computer.
- **The stand**: rows with `HD+.On` are installed with `<HD+> = 1` in `_HD3_Data/Settings/sod.ini` only. The `game_pic*` stands have 0;
  copies with 1 are `game_plus{16,32}_{800x600,1024x768,1707x1067}`. HdPicture_RandomMap*, RandomMapHeroes and Setup* belong
  there, Folders*, Lobby*, MultiPlayer and Combat* on `game_pic*`.
- Tests: HdRandomMap_{Templates,Sizes,Setup,Names,Seed,WholeMaps} (the last one compares the whole map file byte by byte),
  HdPicture_{RandomMap,RandomMapHeroes,SetupNewGame,SetupHotSeat,SetupScenarioInfo,SetupMultiPlayer}_*, the part "random" of
  h3_hd_windows_smoke.

### The campaign
- The briefing (0x458da0 -> 0x01015820): at HD.CampInfo, 0x317x600, with a shadow and no frame; the map 0x200 wide; campbr_r.pcx
  for the texts' side and campbr_u / _l / _d.pcx round the map. The original constructor draws into a bitmap of HD's own
  (0x010ca1e0 swaps the window manager's): ours does the same, or the briefing shows twice.
- The map's hit test (0x45b0c6): the z-buffer keeps rows of 800 cells. A right click beside the map reads another row's cell
  or memory outside; ours answers nothing outside the buffer.
- The campaign's text (0x488af0): the frame, the update, the original, then a shadow of the briefing's size. The loading
  screen (0x4ed9e0): the original, then the frame. The defeat (0x4ee940): black, the frame, the update, the original without
  its 500 ms pause.
- 0x488eda, 0x488ee7, 0x4eea3c, 0x4eea45: a lock and a guard for a missing sound stream. Not needed in ours.
- The custom campaigns' window lets the campaign menu show round it: HD's window is 773x587 of type 0x12 over the open menu,
  without a frame, so HD shows the same.

### Ours
- "Graphics..." and "Mods..." moved from (511, 572) to the two sides of the Quit button, off the picture's copyright lines.
- The key X (SoD_SP's settings dialog in six menu windows): not needed, the options are in our Mods window.

### Tests
- `tests/difftest/hd_diff_menus.cpp` (stand, `game_c1_*`): HdMenu_Numbers, HdMenu_Handlers, HdMenu_Scenario, HdMenu_Screens,
  HdMenu_Briefing, HdMenu_Fixes, HdMenu_SodSpRow. Diff_LobbyHdPlace (GOG): the lobby moved by 15 pixels draws the same
  picture in every panel.
- The method: HD's numbers in the image against the same numbers of the exe on disk plus the centre (the original's, which
  the GOG tests hold equal to ours) or against our constants; HD's handlers run with the originals trapped.
- Not compared: whole pictures of these windows against running HD (the stand does not open the menus). Not looked at in
  the game at a large size: the defeat, the network search and session dialogs, the save transfer.
- The top of the copyright line under Quit is cut by the original's own Quit picture (569..694, down to y 561).

## Block C4, part 1: the battle at HD's sizes and its taller bar (2026-12-23)

### The battle on a larger surface (HD.UI.HiRezCore)
- The battle stands at HD.Battle.X / .Y (0x01116b3c, 0x01116afc). Every drawing call of the battle gets them added; ours
  has a canvas there (`docs/hires-layout.md` section 2).
- Clipped to the 800x600 field: creatures, heroes, archers and spell effects (0x47ba90 -> 0x010204c0), the copies of the
  saved field (0x01013300). Not clipped: obstacles, walls, missiles, blasts, the pow sprite's box and the amount box.
- `army::animateMissile` puts the saved pixels back through 0x01013300, so only inside the field: what a missile drew past the
  edge stays there until the surround is drawn again. Ours does the same (`Flight`, restoreFieldOnly).
- 0x495590 (`c2 04 00`) is `combatManager::drawMoatOverlay` made a bare return: no strip of the moat over a creature's feet.
- `updateScreen`, `saveFizzleSourceX`, `fizzleForwardX`: the limits 800 and 600 become the surface's (0x6031bc..0x603404).
- HD's own fault, not repeated: the LoHook at 0x5a5a88 (a spectrum bolt) replaces 5 bytes and leaves the store after
  them, which writes through the bitmap object's address. The game never asks for that colour; the test leaves it out.

### The taller bar (HD.UI.Ext.CombatMgr bit 1) and HD.Fix.Cosmetic's bar
- HD's bar is 66 high (hd3_cbar / hd3_copl): the hint line is a widget of its own (id 7000: 4, 600, 792 x 18,
  smalfont.fnt on hd_tstat.pcx), the log keeps its two lines; the window is 622 high. Handlers 0x01021950 (constructor),
  0x01021b40 (combatMessage: a passing line at once), 0x01021a40 (hover), 0x01021590 (main).
- main: the wheel scrolls the log, a click on it or H opens it in a window (0x010211d0). L and the sample of a shot are not
  ported. The log window (its handler 0x01021480) closes by its button,
  Enter or Esc. A connection lost while it is open is not handled (HD: the original's popup handler 0x41b120).
- On a screen lower than 664 lines HD turns the taller bar off (0x0104ad56), so 800x600 has Fix.Cosmetic's bar. Ours the
  same.

- On a screen lower than 644 lines HD draws the bar past the surface's edge; ours keeps the usual bar there.
- HD changes the bar at 800x600 as well (Fix.Cosmetic), and so does ours since 2026-12-24.

### HD.UI.Battle.ShowAlwaysHeroInfo (shipped 1)
- On a screen wider than 955 (0x3bb): unShow of a hero panel does nothing while the option and the battle's information
  level (0x698818) are on (0x01048e70); main (0x01048ec0) updates and shows a panel that is not shown, or whose hero's mana
  changed, before every message but a key; the key I turns the option over. After a key the panels go when it is off.
- With the option off, HD marks a shown panel as hidden when the mana changes and leaves its picture; ours the same.

### Tests
- `hires=1` in H3_HD_OPTIONS runs the combat tests on a surface of the stand copy's size with HD's battle hooks kept.
  Both pass on the stand (their 16 and 40 failing checks were the stand's: "The stand's old baseline").

- `hires=1` in H3_HD_OPTIONS runs the combat tests on a surface of the stand copy's size with HD's battle hooks kept. 800x600 too
  (Surface::hd): no moat strip over a creature's feet (0x495590) there either.
  Diff_CombatInput fails 16 and Diff_CombatSequence_Action 40 checks on the stand without any option (the baseline:
  faults of the stand's half-made battles, a network send, a cut text); the option runs must give the same.
- HdLayout_CombatPanels, HdLayout_CombatPlaces, HdCombat_Bar, HdCombat_LogWindow, HdCombat_HeroInfo.

## Block C4, part 2: the windows outside the town and the battle at HD's sizes (2026-12-23)

HD_SOD.dll at 0x01000000, ENG addresses. Most sites only add the centre (0x01013b50 for constructors, 0x01014060 for redraws):
our centred canvas does the same. What HD changes beyond it, and ours now too:

- **The boxes about a hero** (primary skills, artifacts, combinations, morale, luck): y 28 becomes -1, the middle, at 14 calls
  (0x4d9c57 ... 0x51f746). Ours: `ScreenWorld::InfoBoxY`. The blacksmith's box (y 28) has no patch and keeps its place.
- **The hero screen's quick look at another hero** (0x4de5a1, 0x4de5a8): x 0x1c4 on the canvas (0x1a4), y the middle.
- **The kingdom overview** (0x01012f40): a mouse move beside the window runs the popup's handler only.
- **The puzzle map** (0x01013f90): on the view's cells, 800 x 0x246, a shadow and no border; the call's hook gives the place
  and 0x52c703 (`EB 12`) jumps over the constructor's own 0, 0, 800, 600. Pieces (0x010135e0) are cut at 600 x 0x228 of the board.
- **Dimension Door and Scuttle Boat** (0x01015b30, before the original's handler): a move or a click outside HD.DimDoor's cells
  never reaches it; leaving them gives the arrow once and forgets the hovered cell. The dialog's return keeps its value.
- **The hero meeting**: type 0x1e (border and shadow), hd_tstat.pcx, the status line updated after a rollover (0x01030490).

- **800x600**: these boxes and the quick look have HD's places there too.
- **Bink** (0x5975f5, 0x597888): HD never opens the Bink versions; with HD on ours takes the Smacker ones too
  (`VideoGame::hdScreens`).
- `HD.Option.NotPlaySodCredits`: `_HD3_.dll` reads `NotPlaySodCredits` from the `Pack.ini` of the exe's compatibility folder
  (0x10072080), 0 when it is absent; not 0 leaves the credits screen (creditsWait 0x4ee430) without its
  video: videoOpen's hook skips video 0x21, and the wait for the video's next picture (0x4ee674..0x4ee67d) is skipped. None of the 14 folders' `Pack.ini` nor any other shipped ini holds the key, so out of
  the box the credits play. It belongs to a pack's author, not to the player: nothing of ours to switch.

Tests (`tests/difftest/hd_diff_windows.cpp`, stands `game_c1_*`): HdLayout_WindowPlaces, InfoBoxes, Overview, Puzzle, MapPick,
Meeting, Videos.

Not compared: whole pictures of these windows with HD's pixel by pixel; the battle's creature window by our battle constructor
(the hook and the numbers are the ones of the other two).

## Block HD-C5: the sprites' frame guard, the heroes in a boat, the fades, the system cursors (2026-12-23)
### The frame guard (HD.Misc.Misc; HD_SOD 0x01014b30)
- Thirteen functions: CSprite::Draw 0x47b610, DrawCreature 0x47b680, DrawAdvObj 0x47b6e0, DrawAdvObjWithFlag 0x47b730,
  DrawAdvObjShadow 0x47b780, DrawPointer 0x47b7d0, DrawInterface 0x47b820, DrawTile 0x47b870, DrawShroudTile 0x47b910, DrawHero
  0x47b9a0, DrawHeroShadow 0x47b9f0, DrawHeroAlpha 0x47ba40, DrawSpellEffect 0x47ba90. Handlers 0x010151f0 and 0x01015170 (with
  a group), 0x01015000, 0x01015070, 0x010150f0 (group 0).
- It skips the call only for what cannot be read: no DEF, no groups, no group, no frames, no frame. A group or frame number
  outside the DEF is written to HD's log and held to the limits in the guard's own copy; the original is called with the
  number as it came and draws what lies after the group's frames. So our plan's words "a frame outside its DEF is not
  drawn" were wrong. Ours draws nothing there and counts it (`v.undefined`): a difference kept, there is no
  picture to compare with - what HD draws depends on what the heap holds behind the DEF (HdSprites_FrameGuard shows HD
  taking the frame's data from past the group). No setting: there is nothing to switch.
- DrawSpellEffect has HiRezCore's hook 0x010204c0 too: the picture cut to 800x600 and moved to the battle's place.

### Heroes in a boat (LoHooks 0x40fdea, 0x41027a, 0x47f1f4, 0x47f4d2, 0x47f6ab)
- HD_SOD 0x01048730 (the hero in esi), 0x01048790 (ebx), 0x010487f0 (edi) stand between the test of the hero's boat flag and
  its jump: game::getHeroBoat gives NULL -> the zero flag is set, the hero is drawn as on land. With HD's dummy boat
  (0x4ce5c0, `sodHeroBoatDummy`), which HD always installs beside them, there is never a NULL: the hero stands in a boat of
  type 0 of player 0. Ours: `advmap::HeroDrawnInBoat`, `HeroBoat` with the dummy. HD does not hook View World's heroes.

### The fades (UI.DarkTransitions, shipped 1)
- fadeScreen 0x603210 (0x0103b8f0), fadeFromBlack 0x6038a0 (0x0103b830). On a screen under 808 wide or 608 high with the
  setting on: the original's, but for the battle's opening fade (caller 0x462eb1), left out. Else only advManager::open's
  two (0x4074b6, 0x407668).
- Ours: `Ui::darkTransitions`, `ScreenLayout::Fades`, the row "Dark transitions" of the graphics window, grey from 808x608 up.
  With HD on the battle's opening fade is left out at 800x600 too.

### The system cursors (HD_SCX2.dll, Graphics.SystemCursors, shipped 1)
- 0x02001550 draws the pointer's frame over a key colour (0xffff at 32 bits, 0x7ff at 16) in a 64x64 surface; the key becomes
  nothing, the rest opaque. 16-bit colours are widened with their low bits 0. 0x020019f0 makes the cursor: the DEF's
  size times HD.SRez / HD.Rez, 128 at most with the proportion kept, the hot spot (table 0x67ffa0) moved alike.
- setPointer 0x50cea0 (0x02001ee0): a cursor for each set and frame, kept in a table; the spells' set starts at frame 0 and
  loadFrame 0x50dab0 (0x02001c80) moves it on. update 0x50cf90 does nothing, robAppBlit 0x600430 draws no pointer,
  appWndProc 0x4f8290 answers WM_SETCURSOR, doQuickView 0x603000 shows an empty cursor for its time. hidePointer is not
  hooked: the cursor stays in a walk and a video. 0x50d004 and 0x50d825: the pointer's x is not made even any more.
- Ours: `src/app/system_cursor.*`, `Platform`, the row "System cursor". The enlarged picture is made by the output's filter, not
  by HD's enlarger: that code (0x02002a90) is xBRZ, a library under the GPL, which cannot go into our MIT sources. This is
  the one visible difference left, and only where the cursor is enlarged (HD.SRez over HD.Rez). The two patched instructions have nothing to change: our pointer never lost its odd x.
- The spells' pointer did not move in our game at all (checkUpdate's second half was missing in the app): it does now.

### Others
- 0x683cac is the video table's "Credits": 1 (Bink) becomes 0 (Smacker). GOG's exe, our reference, has 0 already.
- 0x4ded18, 0x4e11f2, 0x4e11f4, 0x4e11f6 (THeroScreenWindow): 0xb8 -> 0xb6 (a y), then the line at y 0xcc: height 0x12 -> 0x24,
  width 0x5a -> 0x56, y -> 0xc3. Left to the hero window's block.
- `Graphics.OpenGl.SmoothMovement`: see "Smooth movement" below.

### Tests
- HdSprites_FrameGuard, _HeroInBoat, _Fades, _Cursors, _CursorScale, _CursorShown, _VideoTable (`hd_diff_sprites.cpp`): HD's own
  hooks over DEFs of ours laid out as the image's (`ImageDef`), 16 bits on game_ui, 32 on game_tc32.
  `h3_graphics_smoke cursor`: the cursor the running game gives Windows against the pointer it draws.

## Block C4, part 3: SoD_SP's panels beside the battle (2026-12-23)

SoD_SP.dll 1.19.3 (image base 0x10000000; ENG addresses of the hooks). Options QuickSpellPanel (shipped 1), BattleQueuePanel
(1), BattleQueueText (0). The widgets exist on a screen of 1076 x 630 or more, single player, not in a quick combat.

### The order of moves (`ui/combat/sodsp_queue.*`)
- 0x15e50 simulates up to 84 moves from the battle's state (haste, slow, prayer, blinding and the like end on their rounds;
  war machines and towers by their hexes), 0x16c50 and 0x16db0 sort them, 0x15b10 keeps twelve cells {stack, round, player}.
  The sort is the C runtime's qsort with an inconsistent comparison: its steps are reproduced (`sodsp_sort.h`).
- Twelve cells of 42 x 50 at the window's x 0x329, each 0x34 below the last; BQpanel at 0x323, -4. A cell: the portrait of
  cprsmall.def, the frame of BQframes.def, the count (or, with BattleQueueText, the cell of the field; the towers by words).
- Taken anew after the placement, a click (0x474b9d) and every action (0x4786b0); drawn again after the spell book (0x59ed32).
- The pointer on a cell shades the stack's hexes on the field (the DLL draws ccellshd.pcx itself, 0x44fa80, at the hex's
  corner: dark blue, not the halved ground of the game's own shade); the pointer on a stack frames its cell (the hint line's hook
  0x492e4f, a spell's target 0x59fabd and 0x5a8bf9). A right click shows the stack's window.
- Both DEFs lie in `SoD_SP.lod`, which the game does not open: `SodSpPanels` opens that one file itself. Without it the cells
  have no coloured frames.

### The quick spells (`ui/combat/sodsp_quick.*`)
- Ten slots {spell, hex, stack} at 0x10065900, the session's (`SodSpSession::quickSpells`, saved with the game).
- A digit casts (0x9010): the checks in the DLL's order, then castSpell on the stack's present hex or the slot's hex; without a
  target the game's own choice (initiateSpell). Shift and a digit takes the target under the pointer (0x8e40), and while a
  spell waits for its target its release does (0x6ae0). In the spell book a digit gives the slot the spell under the pointer
  (0x59da3b keeps it, 0x59d340 asks whether the target stays).
- A slot: a click opens the hero's combat spells (0x81d0), Alt and a click empties it, a right click forgets the target after a
  question, Alt and a right click on the bar's spell book lists all ten (0x9890). The pointer on a slot shows its hint and
  shades the cells the spell reaches (0x94a0, 0x75a0, 0x7700).
- "No" (or Esc) to the spell book's question still gives the slot the spell: only the target is forgotten, as in the DLL.
- A slot without a cell (-1) reads its stack from the two bytes before the cells (cm +0x107 + 101, 102), as the DLL does.
- The keys and the list work whenever SoD_SP is on, with the option QuickSpellPanel off or on a small screen too.
- Not repeated: the Recanter's Cloak message gets one name for its two places in the DLL (the second reads the stack); ours
  fills both, as the spell book does.

### The room for them
- The side panels move by -0x3a and +0x34 (0x46bec5, 0x46ca05 -> 0x9f70); the window's shadow is 0x3b wider on the left and
  0x35 on the right (0x44e2c0 -> 0x167b0).
- doCombat's two links (0x4ad160): the outer hides a seed of -1 from HD+'s links and the inner puts it back, so nothing changes
  without HD+; the inner also forgets the wall spells' held cell (0x688378).

### Tests
- HdCombat_SodSpQueue (order, texts, numbers over random battles), _SodSpQuickCast, _SodSpQuickTexts, _SodSpBookKeys,
  _SodSpPicker, _SodSpPanelPlaces, _SodSpBattleStart, _SodSpPanels (the DLL's own handlers and ours step by step: widget lists,
  the whole surface, the field's saved picture, dialogs, slots). They need the stand copy game_c1_1707x1067 and the options of
  `H3_HD_OPTIONS`; H3_PANEL_DUMP saves the first difference.
- Left out: the pixels of the hint line (its text is compared); a cell number of 187 (past the field, no battle has it: the
  DLL draws at whatever lies there); a side byte above 1 of "cell -1"; what the DLL's heap leaves under the icons' transparent
  dots.

## SoD_SP's remaining small functions (2026-12-23)
Handlers by SoD_SP.dll address. "Loaded": in force whenever SoD_SP is on, no option of its own.

### Ported in this block
- Town. Shift / Ctrl + click on a stack without troops does nothing (0x10007090). A + click on a stack upgrades it, on a
  hero's portrait cell all seven; the price is SoD_SP's (the difference of the costs, never negative, times the count)
  and skeletons are left out only when all are upgraded (0x10002a10). The guild opens without a spell book, after "not
  enough gold" (0x10014c30) and after a no (0x10014cb0). All single player only but the first.
- Town, loaded: the build cheat gives every dwelling (0x1000fe70), the garrison's hero with no strip chosen is the lower
  one (0x10004430), the tavern's second portrait gets its picture (0x10010300).
- Trade: a gift past the most stops at 2147483647 (0x1000e5a0); the arrows of the artifact sale with nothing chosen do
  nothing (0x1000fa30).
- Map: the hidden events' picture (FindMe: 1 half shown, 2 shown), the monster cell without a trigger (empty line), Alt +
  right click on a garrison (exact numbers), View World's edges and its monolith and gate symbols, the sprites' left edge.
- Other: the damage estimate under Forgetfulness, the text's place in a wide box, the horizontal slider's keys, the hero
  during EventBug's reward.
- CombatObstacles is an option of its own, not a choice between HD+ and the original: a battle on the screen opens with
  the C runtime's generator back at the seed setupCombat gave it (0x1000ffb0 keeps it, 0x1000ffd0 at the opening
  sound's draw 0x4626cf). Whatever was drawn between the two does not count. Now in the Mods window, shipped on.
- The map maker's switches: 1 no chat cheats, 2 no cheat menus, 10 no exact numbers with Alt.

### An error of ours found here
Switch 2 was taken for "no computer theme when the adventure screen opens". The call at 0x40755f is isMultiplayer of the
menus' choice (0x6e / 0x70 or 0x6f / 0x71), so SoD_SP opens the screen with the plain menus; the theme plays as before.
Now `mod::PlainMenus`.

### Choosers
OriginalRNG, CreaturesSplit, CloneBug, BerserkAI and CombatObstacles choose between HD+'s function and the original's: see
"HD+ behind SoD_SP's options". The gates of the tavern and the quest log (switches 3 and 8) only run the original's window
in place of another module's.

### Open
- The search window, the load out of a battle and heroView's hook: done, see "SoD_SP's last functions".

### Tests
- `hd_diff_sodsp_rest.cpp` (HdSodSp_*): the handlers called alone against ours.
- Diff_AdvMapDraw / Hover, Diff_AdvViewWorld and the widget and dialog tests run on the stand too (their addresses go
  through `uistand::ImageAddress`), with SoD_SP's hooks kept. `findme1=1` / `findme2=1` in H3_HD_OPTIONS show the hidden
  events on both sides. H3_HD_DROP leaves hooks out.
- Every option run was also checked with its hooks left out: the DEF frames (Diff_Def_*), View World, the hover text, the
  damage hint, the message box, the tavern, the market's arrows, a horizontal slider's keys and the battle's seed then
  differ. Hooks no whole test told apart got a test of their own (HdSodSp_TurboDelays, HdSodSp_CheatDwellings).
- A horizontal slider with keyboard keys exists in the tests only; the original draws its button outside the slider.
- Diff_CombatStart draws up to four numbers between the setup and the open: with CombatObstacles on they must not matter.
- Diff_Combat_Damage needs H3_HD_DROP=0x493053: that hook doubles the hint's upper bound for a double attack, which ours
  does one level higher (HdCombat_SodSpHintLine).
- Diff_CombatStart's 6 differences in every state were the tower shots, ported since ("The stand's old baseline").

## SoD_SP's last functions (2026-12-23)
Handlers by SoD_SP.dll address, hooks by ENG address. In force whenever SoD_SP is on; the map maker's switches named below
can forbid some.

### The creature window (TViewArmyWindow)
- Single player: the morale and the luck as numbers on their icons, the rounds left under each spell's icon (hooks 0x5f3c43,
  0x5f439b, 0x5f6be2; ids 0xbbe, 0xbbf and from 3000). The numbers have the icons' help lines (0x5f4b05, 0x5f522a).
- Single player: a left click on the morale or the luck opens its description with a picture (0x5f50f8). A value of 0 shows
  the luck's "no modifiers" line for the morale too: kept as SoD_SP does it.
- The cast button's text stands beside it (0x5f3dd2), its help is the combat bar's spell button's (0x5f4c99, 0x5f5320).
- Development: the button is only there for the stack whose turn it is (0x5f3d60).

### The hero screen and the meeting
- Shift / Ctrl + click on a slot with a creature and a count below 1 does nothing (0x4dd540 -> 0x100067f0; 0x5b0100 ->
  0x100071d0).
- heroView called for the hero of an open event shows the event's hero (0x4e1a70 -> 0x10023810).
- The look at a hero from a battle (0x10022990; Alt + right click, 0x4762f0 -> 0x100236d0; switch NoAltDetails). It moves
  g_currentPlayer (0x69ccfc) by one byte, sets the arrow and rewrites bytes of the hero screen: the slots, the backpack
  and everything that changes the hero do nothing. The spell book still opens; the catapult's message does not come; the popup's
  "turn expired" check never fires. Ours: `HeroScreenState::viewOnly`.

### The battle's keys (0x10006b70, combatManager::main), one human player, no quick combat
- Ctrl + Z: every own stack defends until the round ends (the order is given at 0x473f5d -> 0x10006170, `SodSpDefend`).
- Q is swallowed when the map maker forbids the quick finish (switch 4).
- Alt + right click on a stack: the window of its spells (0x10003360, `StackEffectsWindow`): the shortest first, a line
  with its state, retaliations and spell charges; one row more for every ten spells.
- The stack is the highlighted one (combatManager +0x132d0, ours `creatureAtMousePos`), not the cell under the pointer
  (+0x132d4): over a hero +0x132d0 is -1 and the click goes on to rightClick's hook.
- Shift + F9: a quick save is loaded out of the battle (0x10008740). SoD_SP keeps oldmain's stack at 0x4f0506 and jumps to
  0x4f051b (0x100086a0). Ours: `CombatManager::LeaveBattle`, then `throw LeaveGame` as for
  HD's combat options; one way out for both mods.
- F12 and Ctrl + F12 open SoD_SP's two option windows (both its own; HD+ has no part in them): "SoD_SP's own option
  windows" below.
- 0x4682b9 / 0x46f300 (ten speeds in the combat options) and 0x471b60 (NoCombatCheats, handler 0x10018280 shared with
  0x402450) had been ported before; only their rows were missing.

### The search on the map (Ctrl + F, 0x100131c0; switch 0 forbids it)
- The window: a grid of object pictures, four check boxes, the button of the hidden events. The search is 0x10011ea0: only
  charted cells of the local player. Dwellings are found by the creature's level (traits +4), not its town.
- The first object is shown at once (0x10011d80: the map jumps there and the cell is charted); the arrows go on, Esc ends.
- The status bar's HD_TStat.pcx is HD's loose file: without `hd.commonFiles` it is a placeholder, as in the spell picker.

### Tests and stand
- `hd_diff_sodsp_windows.cpp`, `hd_diff_combat_panels.cpp`, `hd_diff_adventure.cpp`; the cases of Diff_ViewArmy*,
  Diff_ViewArmyBattle* and Diff_HeroScreen run in HD's image with SoD_SP's hooks.
- 0x5f4b90 (ENG) is quickWindowWait, folded with TViewArmyWindow::quickView: added to the GOG / ENG map.
- SoD_SP's window base (0x100392c0 / 0x100396c0) also calls videoPause / videoResume: no effect on the map, not compared.
- The stand refuses PAGE_EXECUTE_WRITECOPY on the image; `MappedImage` gives the DLL PAGE_EXECUTE_READWRITE instead.

## Block C6: HD's extensions of the game's windows (2026-12-23)
HD_SOD.dll addresses with the DLL at 0x01000000. Every option is shipped on; each is an option of the Mods window ("Game
windows"; the merchants' two under the town).

### The hero screen (HD.UI.Ext.HeroDlg; `ui/screens/hd_hero_screen.cpp`, option heroScreen)
- 0x01033c70 after the constructor: the crest 1 lower and 1 to the right, dismiss at x 0x21a, the mana and luck captions off,
  the backpack's button (id 8000, `bckpck.def`) at 0x1ab, 0x1ae.
- 0x01012140 around windowHandler, only for a hero of the local player: the wheel turns the backpack; Alt and a click takes a
  worn artifact off or puts one of the backpack on; Shift and a click, or the middle button, on a worn slot lists what fits it;
  troops through the QAM dispatcher 0x010c9e40; a right click on a backpack cell assembles or takes apart (0x01011b50); the quest
  log closes the window.
- The backpack window (`hd_backpack.cpp`): 8 x 8 cells; any click ends it, Escape does not (its
  vtable 0x011149e0 answers exitDialog with 0).
- The specialty's two lines: 0x4ded18, 0x4e11f2, 0x4e11f4, 0x4e11f6 are HD.Misc.Misc's numbers without a switch; ours go with
  heroScreen.

### The heroes' meeting (HD.UI.Ext.SwapMgr, `{0,1,2}`, shipped 2; `hd_hero_meeting.cpp`, option heroMeeting)
- Two windows of its own: 0x01029b90 (`trade3.pcx`, 800x600) and 0x01023480 (`trade626.pcx`, 626 high, on a larger surface).
- main's handler 0x01030860: whole armies and all artifacts given or swapped (Ctrl: the worn ones, Shift: the backpack's); one
  stack's arrow (Alt: all but one, Ctrl: one into an empty slot, Shift: one into the same stack); an artifact with Ctrl to the
  other hero, with Shift to the start of the other hero's backpack, with Alt put on or off; the buttons' pictures follow the keys.
- The two buttons at the bottom close the window with the left or the right hero selected. The right one (case 500) makes the
  hero the player's current one and centres the map; ours does it when the command under way ends (`App::SelectHero`,
  `Game::selectAfter`).
- 0x010302a0 the arrows' owner, 0x0101eda0 the marks (hook 0x5af150), 0x01012bd0 swapMons: the last stack leaves one creature.

### The level-up window (HD.UI.Ext.LvlUpDlg; `level_up.cpp`, option levelUpWindow)
0x010387c0: the portrait opens the hero screen (a right click its quick view); two clicks on the skills within 300 ms accept.
The time and the flag of the first click are HD's statics: they outlive the window.

### The artifact merchants (HD.UI.Ext.ArtMerchantDlg, HD.Fix.Crit.ArtMerchantDlg.Backpack; `hd_sell_artifact.cpp`)
- 0x010356b0 / 0x010356e0 put a backpack with gaps together before the window; 0x01035a20 (update) shows the fifth miscellaneous
  slot, 0x01035d50 (the virtual handler) sells it and keeps the next artifact of the backpack chosen; 0x01036430 puts it back.
- Deal with nothing chosen: HD calls removeArtifact(-1), which writes the 8 bytes before the worn artifacts (visitedTowns[1],
  visionPower). Reproduced (`SellNothing`).

### Kingdom overview (HD.Fix.KingdomOverview.MultiDwelling; option kingdomDwellings)
0x520da0 keeps the class byte, 0x520dc6 (0x01038df0) gives the Elemental Conflux and the Golem Factory their own pictures.

### The battle's options (HD.UI.Ext.CombatOptionsDlg; `ui/combat/hd_combat_options.cpp`, option extCombatOptions)
- 0x01020870: a window 0x1eb high with load, restart, main menu; 0x01020d10 asks (genrltxt line 0x243); 0x01021590 is L.
- HD leaves by restoring oldmain's stack kept at 0x4f0506 (0x01020cb0). Ours throws `LeaveGame` out of the battle, caught in
  `Game::Run`. SoD_SP's own keeping of that stack (F9 out of a battle, 0x473a00) is not ported.

### Tests (`hd_diff_hero_windows.cpp`, HdWin_*)
- One message at a time through HD's handler and ours: both heroes' whole records, the message, dialogs, windows opened, status
  line, every widget; whole visits to the merchants; all widgets of 90 windows.
- `h3_hd_windows_smoke` (in the game, hidden): a battle left by the three buttons and L, the meeting's right hero.
- `H3_REDZONE=1` found that a 1024x768 window draws past the stand's 800x600 surface: `Stage::Surface` gives a large one.
- An army without creatures is not drawn: HD itself reads past the array there. A RoE map has no 19th slot.
- Whole pictures and the shadows under popups: the section "Whole pictures".

## The single rows (2026-12-23)

Functions of HD that belong to no larger block. Handlers are HD_SOD.dll's unless named; addresses are ENG.

### Ported
- **The quest log** (doQuestLog 0x52e910 -> 0x0100c240, the window 0x0100b070, its list 0x010084e0, handler 0x0100ab00, rows
  0x01009d00): HD's window stands in the original's place, nothing of the original runs. The met huts and guards in
  rows with the pictures of what is asked for and the days left; a click on a row or on the monster's place closes the window
  and puts the map there. Called from 0x409a2d it redraws the map after. SoD_SP's map maker can keep the original's log
  (switch 8: 0x10018020). HD has no setting for it; ours is the row `questLog`. `ui/screens/hd_quest_log.*`.
- **HD.Fix.Cosmetic, the windows** (`cosmetic`): the quick views of heroes, towns, garrisons and creatures in the player's
  colours and HD's frame (0x52efb0, 0x530600, 0x530cb0, 0x52fdd3), their place by the lists (0x402f00, 0x402f49), the hill
  fort and the university (0x4e76b0, 0x5ef8d0), the garrison window 3 lines higher (0x5cec51), nothing drawn under it (0x5d52cf).
- **HD.Misc.Misc**: the wheel on scroll bars (`sliderWheel`, slider::main 0x5967d0 -> 0x01023270); no restart of a scenario
  whose map file is gone (`restartCheck`, 0x5b3450 -> 0x01038540; a campaign is not asked for).
- **The radar and View World**: 0x40a077 and 0x5fd156 take 144 / the map's height as the scale for every size (the original
  has a table with a rounded 108); 0x5fccd6 and 0x5fccee write 144 in the place of the scaled size.
- game::viewArmy 0x4c6910 (-> 0x0103be50): without a hero, the town's hero whose army it is; with one, the dismiss button only
  for the local player's hero with more than one stack.
- The chat's text (0x401f65, 0x471e6d): HD pushes the name `cham.fnt`, but its start-up (0x0101ebe0) has put a copy of `medfont.fnt` into the cache under that name; the file `cham.fnt` in Common is never read. So the font is medfont. The cheat arm 0x402947 (phisher price's) does nothing: _HD3_.dll jumps over it.
- **L in the battle** (main 0x01021590 -> 0x01020cb0): outside a network game "load a game?" (line 69 of genrltxt.txt); yes leaves
  the battle for the main loop's load screen (g_gameCommand 102).
- **SpellScroll**: the messages' pictures (0x4f5540 -> 0x0103ab80: the spell is the qualifier's high word), the altar (0x4eb0d0,
  0x562ad0) and the pointer (0x50cea0 -> 0x01039f30). setIconFrame's hook knows its callers by the return address and misses
  the one in the altar's "empty the backpack" button (0x5642f0, call 0x564500): with more artifacts than the altar takes
  the five slots keep the pictures they had, so another artifact can show as a spell. Ours does the same. In 16 bits HD's cursor cache (HD_SCX2.dll setPointer) takes the scroll of
  spell N and the artifact N for one picture: a fault of HD's, not reproduced.

### Not ported, with the reason
- 0x536638 (t_abstract_random_generator, HD.dll): keeps the generator's address for HD's own log of the random map; no effect.
- 0x59b092 (startMP3): leaves when the stream's pointer is null, where the original faults. Our sound is code of our own.
- 0x4baa40 (isLocalHuman -> 0x0103b9e0): 0 for a null player, where the original faults; ours cannot be asked with none.
- **A pack's `.snd` / `.vid`** (CreateFileA 0x63a108 -> 0x010141a0): HD opens the pack's file, drops the handle and opens the
  game's own file, whose handle the caller gets. So HD never plays a pack's archive, and neither does ours. The hook's other
  part is ported: when the disc's `heroes3.snd` / `heroes3.vid` does not open (callers 0x598547, 0x598987) it tries
  `_HD3_Data\CD Data\<name>`.

### Tests
- `hd_diff_single_rows.cpp`: HdAdv_QuestLogWindow, HdAdv_ViewArmyArguments, HdAdv_RestartWithoutMap, HdCombat_LoadGameKey,
  HdAdv_SpellScrollPointer, HdAdv_ChatFontAndCheat, HdSound_ArchiveFiles: HD's handlers over the stand against ours.
- Whole window tests with HD's hooks kept: `H3_HD_OPTIONS=modfiles=1,...` gives the screens' stand HD's folders on both sides.
  With HD.Fix.Cosmetic=1: Diff_MapQuickViews, _MapHillFortWindow, _MapUniversityWindow, _MapGarrisonWindow, Diff_AdvWindow; with
  HD.UI.Ext.SpellScroll=1: Diff_MapSacrificeWindow, Diff_DialogIconCaption, and since 2026-12-24 Diff_HeroScreen,
  Diff_HeroMeeting, Diff_TownMarketWindows, Diff_MapKingdomOverview (with the setting on `tests/difftest/scroll_dress.h`
  puts more scrolls on their heroes); HD.Misc.Misc=1: Diff_UiSliderWheel;
  HD.SoD.Radar=1 on game_c1_1024x768: Diff_MapViewWorldWindow; 0x40a077's handler alone: HdAdv_RadarScale.
- Each of the 18 hooks kept there was left out once (H3_HD_DROP): its test then fails. 0x5fccee and 0x562ad0 were not noticed
  at first; the tests now drag under the radar and dress the hero in scrolls.
- Diff_UiWidgets, Diff_Uitest10_SliderKeys, Diff_UiScrollerTexts do not pass on the stand with or without the setting
  (widgets with texts: not looked into); Diff_AdvManagerInput runs on the GOG exe only.
- HdAdv_QuestLogWindow runs at 800x600, and with `hires=1` on game_c1_1024x768 / 1707x1067: from a height of 664 on the window has
  five rows and is higher than the 800x600 canvas, so ours lays it out on the whole surface (seen in the game first: its
  upper edge was cut off; the test then knew 800x600 only).
- HD's window function 0x0100b070 takes one argument it does not read (RET 4): called without it, the test's stack crept.
- Found on the way, in the original's behaviour too: View World's radar divided in single precision; the FPU's double
  quotient gives another cell now and then (scale 1.3333, a 108-high map).

## The stand's old baseline (2026-12-24)

What the stand had failed in every state, and why. All of these pass now; none needed an injection switched off.

| Test | Was | Cause | What was done |
|---|---|---|---|
| Diff_CombatStart (6 battles), Diff_CombatAttack_Attacks (8 shots), Diff_CombatLoop | arrow tower shots | the mod: HD's regenerated exe has `fdivr` at ENG 0x465943, 0x41e3a3, 0x41e4df where the GOG exe has `fmul` (0x465d63, 0x41e223) | ported: `mod::TowerReducedDamage` divides while HD or SoD_SP is loaded; SoD_SP's FixTurretBug multiplies in single player |
| Diff_CombatSequence_Action | 40 checks, battles whose network send fails | the stand: transmitRemoteData and shutDown (GOG 0x5545f0, 0x4f3690) stubbed at the raw GOG addresses | `uistand::GogAddr` |
| Diff_CombatInput | the hint line | the stand compared g_text; SoD_SP's hook 0x492e4f gives the window a text of its own | the line is taken at TCombatWindow::combatMessage's entry |
| Diff_CombatInput, case 69 | a fault at 0x5fed86 and the 3 checks after it | the stand kept SoD_SP's ten speeds but undid its options window (0x46e1f0, 0x46f07a, 0x4682b9): the original's constructor looked for the button of a speed past 2 | the three are kept (`hd_options.h`) |
| Diff_TownScreen | crash 0xC0000005 | the stand: `srand` through `ref::GogOf`, which always gives the GOG address | `ref::Addr{eng, 0}` there and in 20 more files |

- Whole Diff_* tests need `H3_HD_OPTIONS` (any option at its default will do): without it ours runs with no mod against HD's exe,
  and the towers differ by design. HdCombat_CursorShadowBytes and HdCombat_Bar are the other way round: they read HD's own
  bytes and fail with it.
- `ref::GogOf(eng)` is for the GOG image only. In a test that may run on the stand write `ref::Addr{eng, 0}` or `uistand::GogAddr`.
- Diff_VisitGen_NetCombat's 0xE06D7363: `g_imageTownScreen` stayed set when a crash probe of Diff_E2E_HumanCrashProbes returned
  early; the next visit of a human to a town ran the dead day's session (std::bad_alloc from its freed vectors). Those two tests
  alone reproduce it.
- Diff_UiDialogLoop: a DEF's frames are cached by their own names, and 125 names belong to DEFs with different pictures.
  Diff_ScenarioInfoWindow leaves scnrvict.def in the image's cache; ScnrVL.def loaded later gets its frames there (white at the
  button's (8,6), black in its own). The failure prints the first pixel only, hence "one pixel"; it prints the number now.

## Block D3: the Russian pack and the Russian menu places (2026-12-24)

Two sources write menu places, and the 236 rows of `hd_sodsp_patches.csv` come from both. Addresses are ENG.

### When
- **SUPER_RUS.DLL** (HD.Pack.SuperRus, 179 rows; the module of the pack MegaPack_Rus) works when its pack is active and
  `HD.ExeVersion` is 1, the English exe. HD takes the active packs in their order, and for each one: its loose files into the
  index (0x10075840), its `Pack.ini` (0x10072080), the DLLs in its root (0x10075000, not when its path has "HW_rules"). `GRAPHICS\alternative\SUPER_RUS.DLL` of the pack is an empty file and does not load. Ours:
  `mod::UseHdPacks` (`mod/hd_packs.*`) gives `Options::superRus`, set at the start with the packs; it is no setting.
  Our reference is the English exe, so the second condition always holds.
- **The 57 rows of HD's own instance** (patch ids 2118..2174) are not the module's, as the notes said before:
  _HD3_.dll 0x10072080 writes them from the compatibility folder's `Pack.ini`, `_HD3_Data\Compability\<exe>\Pack.ini`, chosen by
  its `<Autodetect>` (exe version, size). Only `#sod_ru` (the Russian exe, 2727936 bytes) has them: `ReplaceMainMenuItems`,
  `MainMenuItemsRects`, `ReplaceNewLoadGame`, `NewLoadGameRect`. The reference dump was made with the Russian exe. The
  numbers are the Russian exe's own tables, our `MenuLayout::Russian`; new in it are the campaign set window's.
- With both, the module writes later and wins: `DetectMenuLayout` asks `superRus` first.

### What the module does
- **Menu places** (`MenuLayout::MegaPack`, `ui/menu/main_menu.*`): 0x63bbf0 (campaign set), 0x63e6b0 (new / load), 0x63ff38 (main
  menu), the new / load picture 0x4d57e4..0x4d57f0. The HiHook 0x456ba0 (-> 0x100012df) moves the campaign set's widgets 100 and
  101 after the constructor. It goes by the id, and without Armageddon's Blade 101 is the Restoration plate: it then
  stands at the Blade's place. HD's own handler for the 57 rows (0x10071f90) does the same with other numbers.
- **0x57a283**: `push 0; jmp 0x57a29b`: the scenario selection's background is always `gamselb0.pcx`, and the random draw is gone.
- **0x4884a5** (HiHook on _Fiopen in CampaignHeaderStruct::load, -> 0x1000136d): `<pack>\<file's name>` first, then the name
  asked for. The folder is the current one when the DLL is loaded, which is the pack's. _Fiopen ends in fopen, where HD's own
  index finds the file by its name without the path: both names lead to the index's file. Ours asks that index already.
- **The loading bar** at 334, 528 instead of 395, 548 (0x4ed8d8..0x4eda93 and the copies in oldmain, 0x4ef913..0x4efe5a).
- **The battle's side panels**: texts at x 7, 65 wide (9, 60), icons at x 51 (47), the hero's spell points y 162, 36 high (165, 30).
  Fifty addresses are written twice with the same number.
- The hero screen's specialty lines, as HD.Misc.Misc writes them (`hero_screen_ids::kSpecialtyLines[1]`).
- **"eng+rus fonts*" packs** (13 characters, either case) leave HD's pack list: renamed "?". Their archives are never opened;
  their loose files count only when the pack stands before the module's (it is in the index by then).
- Our own buttons in the main menu (graphics, mods) stand to the left of the pack's wider Quit picture.

### Tests
- `hd_diff_superrus.cpp` on stand folders of its own, made from copies: `game_rus` and `game_rus_1024x768` (MegaPack_Rus on, an "eng+rus
  fonts" pack before and after it), `game_sodru` (the `Pack.ini` of `#sod_en`, the folder HD picks for the stand's exe, with `#sod_ru`'s
  numbers). HdRus_Numbers and HdRus_PackIni compare every row; HdRus_Handlers and HdRus_PackIni call the three handlers.
- `superrus_rows.h` has each address with its number, taken from our layouts. The GOG tests write them into the GOG image and
  compare whole windows by pixels: Diff_MegaPackMenus, Diff_MegaPackCombatWindow, Diff_MegaPackHeroScreen,
  Diff_MegaPackProgressBar, Diff_MainMenuCampaignSetRussian.

## HD at 800x600 and the deliberate differences (2026-12-24)

The rule: HD on = exactly as the mod, HD off = the original. HD.UI.HiRezCore is one switch for every size: its hooks
and patched numbers are in force at 800x600 too, only the numbers come out small. So `Ui::hd` is set whenever HD is on
(before: on a large screen only), and what needs room asks for the size itself.

- `ScreenLayout::hd` (`SetHdLayout`): HD's places at 800x600: the message boxes and hint boxes in the middle, the quick looks,
  the battle's opening fade left out (0x603210), the radar's frame. `ScreenLayout::Plain()`: the original's own screen.
  `Ui::HdScreens()` / `HdPicture()`: only with room for HD's borders (0x328 x 0x260); `HdPictureAnySize`: the rest.
- At 800x600 HD opens a few windows with its border's size and closes them by the original's numbers: the picture put back is
  4 pixels off. Ours the same.
- Below 664 lines (0x0104ad56) HD turns off the long lists (UI.Ext.AdvMgr bit 2), the taller combat bar (CombatMgr bit 1) and
  the tall meeting (SwapMgr 2 becomes 1): `ScreenLayout::TallHdWindows`. Fix.Cosmetic's bar is in force at 800x600.
- The resource bar's modes (0x0103ac30): the map 2 at every size, hd_aresb.pcx; the town 4, or 0 (the original's aresbar.pcx)
  below 0x328 x 0x260; hall, castle, guilds, overview 4 / 3 / -1, or 1 (kresbar.pcx). The seven hint boxes share one place in
  every mode.
- Alt+Enter (HD_MCR 0x020024b0, _HD3_ 0x1007e170) puts the window over the monitor and keeps the HD.Rez surface: the picture
  is stretched into it with its proportions until the end of the game. Ours made a new surface at the next safe place;
  now it keeps it too, so nothing changes on the way back to the map.
- The cell right of the date at large sizes is empty in HD.SoD alone. HD+ draws the button of its online lobby there
  (0x01059830), not a clock.
- With HD on every video is the Smacker one (0x5975f5, 0x597888).

Kept, each with its reason:

| What | Reason |
|---|---|
| a sprite frame outside its DEF: nothing drawn | HD draws what the heap holds behind the DEF |
| a town swapped with an empty row | HD reads and writes towns[-1] |
| the "buy all" window's totals for a pointer read as a number | the number is an address |
| a paste past the box's limit, a caret past the end, a colour past the list | HD faults or reads old memory |
| SoD_SP's spell hint without a hero or on a dead stack, its options' Default button | SoD_SP faults |
| a spectrum bolt of the colour of LoHook 0x5a5a88 | HD writes through an address it has not checked; never asked for |
| Recanter's Cloak's second name | HD prints what the stack holds |
| the enlarged system cursor's pixels | HD's enlarger is xBRZ (GPL): not for our MIT sources |
| the scroll of spell N and artifact N under the system cursor | belongs to the spell scrolls' block |

Held keys in the running game: `input.hold` of the control API (Shift, Ctrl, Alt and one letter), `input.click` with `press`
down / up for the right button; `h3_hd_windows_smoke army | map | battle`.

## Whole pictures (2026-12-24)

A window's ordinary diff test run with HD's own code drawing on the image's side: the surface has the stand copy's size and
depth, and each time a side takes a message everything it has put on the screen is compared, all pixels.
Shared helper `tests/difftest/hd_picture.*`, list of windows `hd_picture_windows.cpp`:
HeroScreen, HeroMeeting, LevelUp, Creature, CreatureBattle, Market (artifact merchant among them), Overview, Town, TownHall,
TownRecruit, TownCastle, CombatWindow, Combat, CombatInput, CombatOptions, QuestLog, AdvWindow; each `_Hd` and `_SodSp`.
Combat and CombatInput compare the whole surface by their own code (the helper prints "0 pictures" for them).
The backpack window and the list of a slot's artifacts are opened inside HeroScreen and HeroMeeting.

### Running
- `h3_hdstand "HdPicture_HeroScreen_Hd"` with `H3_HD_DIR` = one of six stand copies: `game_pic16_<size>`, `game_pic32_<size>`, sizes
  800x600, 1024x768, 1707x1067 (copies of `game_c1_*` with the size and `<Graphics.Mode>` set). Only by name: another
  filter skips them, for they set the process's surface. One test per process.
- A difference names its rectangle, the first pixel and the last messages; both pictures go to `build/pictures/` (git-ignored).
  `H3_HD_DROP=0x..,0x..` leaves injections out: the way to find the one behind a difference.
- Nothing is masked. Not HD's on the image's side: the online parts (HD.TE), SuperRus, 0x5d88a0 in the Town test (its hero list
  is compared by HdAdv's own test). Scrolls are kept out of the random artifacts.
- `HdCombat_SodSpPanels` at 1707x1067 wants `H3_HD_OPTIONS=hires=1,HD.SoD.CommonFiles=1,HD.UI.Ext.CombatMgr.Bar=1,HD.Fix.Cosmetic.CombatBar=1`;
  PanelPlaces, Picker and StackEffects want `hires=1,modfiles=1`.

- `Diff_CombatInput` with `H3_HD_OPTIONS=hires=1,HD.SoD.CommonFiles=1,...` fails in 8 cases since the merge of 2026-12-24 (a blit of the
  window's rectangle against the whole surface): an option run keeps only some of HD's hooks, and its window drawing 0x5ff5e0,
  which shows the whole surface, needs pictures the stand has not made there. `HdPicture_CombatInput_*` runs the same test with
  the whole HD; use that one. `hires=1` alone passes.
- HD's own meeting window (0x01029b90) has type 0x1e only with room for a border, else 0x24, a menu's: at 800x600 nothing is
  put back when it closes.

### Of the stand
- An address hooked by both mods (0x5b0100, 0x4dd540) is kept with its whole chain, so without SoD_SP its part is taken
  out of the chain (`hd::WithoutOwner`). SoD_SP also writes the image directly; the writes that last only while it shows
  another player's hero or a tavern (`OnlyWhileViewing`) are not kept.
- HD hooks some calls and not the functions: a test that calls the function misses them. `uistand::CalledAt(call, function)`
  gives the call's target; the battle window's hover is taken from its table (0x63d538, HD's hint line).
- H3.TextColor starts by a one-shot hook the stand does not pass (`StartTextColours`). An empty line's cursor reads the colour
  list the last text left, so ours takes the DLL's before a case.
- SoD_SP's order of moves reads its stack when there are fewer than 84 moves: such battles are left out (`SodSpQueueDefined`).

### What HD does (each was a difference in ours, repaired)
- The town and the overview keep the adventure screen around them, dimmed or not by the window type HD writes (0x15c, 0x9e, 0x5e;
  `kHd*` flags of window.h). Fades of a 32-bit surface: a millisecond a frame, five pictures.
- Composed pictures, the creature panel's click places and the resource bar are HD's at 800x600 too. The resource bar's icons
  all have the first icon's mouse place (0x0103af86 and three more): the first answers as gold, the others not at all.
- The buy-all window's first amount is drawn before its background is saved: it stays on the panorama until the next frame.
- 32-bit palettes are adjusted by HD.True32's own HSV code; it loses the blue of a colour whose red and blue are equal and
  the brightest. A text colour 0 without alpha has an outline 0x404040 and a shadow (c - 1) * 2.
- The battle's hover parts ask the shaded moves option (0x698814), not the mouse hex.
- A message box's place is one on the whole surface (0x4f6713 .. 0x4f673d) and no caller's place is moved by the window's
  corner: on a larger screen the town's popup about a creature's growth, the boat message (208, 40) and the blacksmith's box
  (y 28) stand where they would at 800x600, away from the window. Ours: `CalculateNormalDialogSize`; test HdLayout_MessageBoxes.
- A slot's artifacts (0x01010ea0) open from a second window under them, at the first message that one gets; the message is lost.
- The adventure screen's long lists: the heroes do not scroll; the current town's frame is drawn instead of its picture, as many
  rows too low as the list is scrolled; the buttons are always redrawn; the chat line counts as an empty frame.
- SoD_SP: the panels beside the field also in a battle the computer plays, without the order of moves; a pointer off the field
  frames "cell -1", which is one of the first two stacks; the cells' frames in full 32-bit colour; the hint's cell for a caster's
  side without a hero; the Faerie Dragon's button (0x5f3d9f..0x5f3dfa); Cancel pictures of the split window and the tavern
  (0x449a41, 0x5d7aca); commas in a quest's amounts (0x571709). Out of the box the battle's coordinates are black, so hardly seen.

### Open
- The level-up test does not compare the number of clock reads in these runs: HD's side reads it another number of times, not traced.
- Not covered: View World and the video (the menus and the lobby: "Whole pictures of the menus" below).

## Whole pictures of the menus, the other windows and the start (2026-12-25)
Tests: `hd_picture_windows.cpp` (`HdPicture_<window>_Hd` / `_SodSp`: main menu, game type, campaigns, lobby, scenario information,
high scores, credits, congratulations, lost game, framed video, progress bars, normal / extended / text dialogs, network
windows, pointer, fades) and `hd_diff_startup.cpp` (`HdPicture_System`: DirectDraw and the start, calls and values;
`HdPicture_Manager`: the window manager; `HdPicture_OldMain`; `HdPicture_Rows`: single rows). Copies `game_pic{16,32}_<size>`.
Every row counted as `hd` was dropped alone (`H3_HD_DROP`) and its test failed, at 1024x768 or, where the canvas hides the
difference there, at 1707x1067; 0x4cbb79 is compared as a value.

### What HD does (each was a difference in ours, repaired)
- A window that is drawn again (0x0101fa50) shows with its border and shadow, or the whole screen when its type has the
  menus' frame or the dimming; ours showed the window alone (`WindowManager::UpdateLook`).
- showCongrats (0x01013990): the screen black with HD's frame before the pointer is hidden.
- The frame stays round the progress bar of a scored scenario; the random map's progress, the end of a Smacker video show the
  whole surface; closing a menu's window puts back and shows nothing.
- CampaignSetWindow is placed on the whole screen; the credits' legal text stands at the surface's own (460, 10).
- A text dialog is centred on the surface, not on the canvas.
- SoD_SP: its version's icon in the map list, the arrow tower's frame; ten direct writes (installer 0x1000fa70) give the
  campaigns' high scores the scenarios' background and the column of days.

### Of HD and the stand
- 0x010ca1e0(1, 0) .. (0, 0) holds updateScreen back (counter 0x0111a0c0) while HD opens a window: the briefing, the meeting, the
  level-up, the recruit window, the battle. Ours opens these without updates.
- congratsWait draws its columns over each new video frame on the surface and does not update: the change is on the screen with the next
  update. The test compares the surfaces after the wait.
- SoD_SP refuses the network game (0x4d5b50's handler) and writes `ret` over the multiplayer window: these are left out of the stand.
- The whole updates of showComputerScreen / waitForPlayer: the content ends at y 600, so the test puts unseen pixels below it.

### Proved from the disassembly (asm)
The constructors' sizes of TDialogBox and CTextDialog (always set again), processIconSelect's second updates, the size arguments of
0x600bb0 with the primary surface, RMG's town choice names (0x5866f2). The reasons are in the rules file.

- Not covered here: the menus and the lobby. View World and the video: the next section.

## All pictures as the mod ships (HD+ = 1), every size and depth (2026-12-25)
All `HdPicture_*` tests on `game_plus{16,32}_{800x600,1024x768,1707x1067}` (`<HD+> = 1`, as shipped) and `game_pic*` (HD+ off), with
HD alone and with HD + SoD_SP. Runner: `tools/scripts/run_hd_pictures.py` (one test a process, Idle priority, results kept in a
csv, `--again fail` runs the failed ones again, `--table`, `--failures`). A stand copy whose settings a test changed is put back:
HD saves an option the moment a window changes it.

"ok": every picture is the same. "ok*": the same too, but the shortened run (six cases a test, `H3_CASES_MAX=6`) is below the
test's own minimum of cases. "-": skipped (Mouse and MapFades in 32 bits, RandomMapHeroes without HD+). The column plus32_1707x1067
(as the reference games are played) also ran without the limit, all of the default sample; the others only with six cases.

| Window | Mods | plus16_800x600 | plus16_1024x768 | plus16_1707x1067 | plus32_800x600 | plus32_1024x768 | plus32_1707x1067 | pic32_800x600 | pic32_1024x768 | pic32_1707x1067 | pic16_800x600 | pic16_1024x768 | pic16_1707x1067 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| AddHighScore | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| AddHighScore | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| AdvWindow | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| AdvWindow | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| AdventureOptions | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| AdventureOptions | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Backpack | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Backpack | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Blacksmith | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| Blacksmith | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| BuyAll | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| BuyAll | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| BuyBuild | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| BuyBuild | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CampaignBrief | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CampaignBrief | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CampaignSet | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CampaignSet | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Campaigns | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Campaigns | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Combat | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| Combat | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| CombatAnimation | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatAnimation | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatBallistic | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatBallistic | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatBolt | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatBolt | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatChat | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatChat | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatIdle | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatIdle | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatInput | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatInput | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatLog | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatLog | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatOptions | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatOptions | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatReplay | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatReplay | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatResults | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatResults | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatWindow | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CombatWindow | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| ComputerScreen | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| ComputerScreen | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Congrats | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Congrats | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Creature | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| Creature | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| CreatureBattle | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| CreatureBattle | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| Credits | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Credits | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CustomCampaigns | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| CustomCampaigns | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| DialogFrames | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| DialogFrames | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| DimensionDoor | HD | ok | ok | ok* | ok | ok | ok* | ok | ok | ok* | ok | ok | ok* |
| DimensionDoor | SoD_SP | ok | ok | ok* | ok | ok | ok* | ok | ok | ok* | ok | ok | ok* |
| ExtendedDialog | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| ExtendedDialog | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Fades | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Fades | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Find | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| FoldersLoadGame | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| FoldersLoadGame | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| FoldersNewGame | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| FoldersNewGame | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| FoldersOnlyLoadGame | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| FoldersOnlyNewGame | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| FoldersOnlySaveGame | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| FoldersSaveGame | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| FoldersSaveGame | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| FramedVideo | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| FramedVideo | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| GameType | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| GameType | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Garrison | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Garrison | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| HdMenu | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| HdMenu | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| HeroMeeting | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| HeroMeeting | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| HeroScreen | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| HeroScreen | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| HighScores | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| HighScores | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| HillFort | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| HillFort | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LevelUp | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| LevelUp | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| LobbyHotSeat | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LobbyHotSeat | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LobbyLoadGame | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LobbyLoadGame | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LobbyNewGame | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LobbyNewGame | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LobbyOptions | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LobbyOptions | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LobbyPopups | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LobbyPopups | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LobbyRandomMap | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LobbyRandomMap | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LobbySaveGame | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LobbySaveGame | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LostGame | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| LostGame | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MageGuild | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MageGuild | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MainMenu | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MainMenu | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Manager | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MapArtifact | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MapControl | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MapDraw | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MapFades | HD | ok | ok | ok | - | - | - | - | - | - | ok | ok | ok |
| MapHover | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MapInput | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MapOriginalKeys | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MapPointer | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MapPuzzle | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MapQuickViewPlaces | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MapRecruit | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MapRecruit | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MapWalk | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Market | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Market | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MeetingNet | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| MeetingNet | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| MenuOptions | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| MenuOptions | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Mouse | HD | ok | ok | ok | - | - | - | - | - | - | ok | ok | ok |
| Mouse | SoD_SP | ok | ok | ok | - | - | - | - | - | - | ok | ok | ok |
| MultiPlayer | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| NetAnimated | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| NetAnimated | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| NetTransfer | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| NetTransfer | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| NetWaits | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| NetWaits | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| NormalDialog | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| NormalDialog | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| OldMain | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Overview | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| Overview | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| ProgressBar | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| ProgressBar | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| QuestLog | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| QuestLog | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| QuickRecruit | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| QuickRecruit | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| QuickSpells | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| QuickViews | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| QuickViews | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| RandomMap | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| RandomMap | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| RandomMapHeroes | HD | ok | ok | ok | ok | ok | ok | - | - | - | - | - | - |
| RandomMapProgress | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| RandomMapProgress | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Rows | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Sacrifice | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Sacrifice | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SaveName | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| ScenarioInfo | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| ScenarioInfo | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| SetupHotSeat | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SetupMultiPlayer | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SetupNewGame | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SetupNewGame | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SetupScenarioInfo | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| SetupScenarioInfo | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| Shipyard | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| Shipyard | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| Skeletons | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| Skeletons | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| SlotArtifacts | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SlotArtifacts | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SodSpColours | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| SodSpDialogBoxes | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SodSpDialogContents | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SodSpDialogMonsters | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SodSpDialogPlaces | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SodSpDialogQuests | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SodSpDialogTavern | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SodSpDialogTowns | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SodSpOptions | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SpellBook | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| SpellBook | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| Split | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| Split | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| SubWindow | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SubWindow | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| System | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SystemOptions | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| SystemOptions | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Tavern | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Tavern | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| TavernInvite | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| TavernInvite | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| ThievesGuild | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| ThievesGuild | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| Town | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| Town | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| TownCastle | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| TownCastle | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| TownGate | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| TownGate | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| TownHall | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| TownHall | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| TownPortal | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| TownPortal | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| TownRecruit | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| TownRecruit | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| TownUniversity | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| TownUniversity | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| University | HD | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| University | SoD_SP | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* | ok* |
| Video | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| ViewWorld | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| ViewWorld | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| ViewWorldMap | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| ViewWorldMap | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| ViewWorldPanel | HD | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |
| ViewWorldPanel | SoD_SP | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok | ok |

### Differences found in ours, repaired
- The quick spell choice (SoD_SP): opens at the pointer, not in the middle, on a large screen; the frame and the name under the pointer
  (the game broadcasts no mouse moves, the window has to look itself); the arrow pointer while it is open; a right click shows the
  spell's description as well.
- The window of the quick saves' name (SoD_SP): the cursor goes to the end at every message; the arrow pointer while it is open.
- The town portal's window: the middle of an odd screen (1707 x 1067) is rounded as HD does.
- The Castle Gate lists the allies' towns with HD+ (0x011167dc).
- The menu of the map (F5): its shadow lies at the menu, not where a centred window would be.
- The main menu's system options: HD's label is in the game's language; the switches are saved, the preferences are written once.
- **A battle's window and chat.** Every redraw of the window shows the whole screen (0x4725e4, 0x472604); the two updates of
  the chat's own lines keep the original's place, they are not moved to the field on a large screen (GOG 0x4732d8, 0x47333e).
- **The hero meeting in a network game**: HD's buttons send the heroes to the ally after every change (0x010304e0 calls 0x5aff80; the
  backpack's click once more, 0x010328cb). Ours changed them on one machine only. The giving buttons follow the ally's message also
  when there are no trade arrows (0x010302a0).
- **Network waits** (HD.TE 0x55521b, 0x5555b9, 0x555626, 0x578e43): the clocks are compared without a sign. The lobby's wait for the
  host runs the copy of tickAnimation inside CAnimatedDlg::handleMessage (0x55519b, called from 0x58948c), which HD does not patch.

### Errors of the stand, the game was right
- wzx_HW's links were cut also for the test that says itself where to leave wzx_HW out (RandomMapHeroes).
- The scenario window's tests left out wzx_HW's numeric pad (0x5bb500 -> HW_SOD 0x10020420): the pad's keys that scroll the
  description become digits with the mod.
- HD+'s and wzx_HW's rows of a battle that we have (0x475b19 the round's number in the log, 0x426fa2, 0x426fa3, 0x447270, 0x447297,
  0x466710, 0x4b4b84, 0x4e52f0) were out of the image, ours drew them. The same later for 0x473e97, 0x5a1f38, 0x5a2021
  and for the map's 0x408710, 0x449b60, 0x4bfb30, 0x55c2b0.
- Eight map windows' tests called the English image at GOG addresses (`uistand::GogAddr` now).
- HD's modules read the real keyboard (GetKeyState): the pictures of the hero meeting changed when someone typed. The stand answers.
- H3.CombatAnimation is a file of SoD_SP's pack, but ran with HD alone. H3.TextColor was started twice by the option windows' tests, and
  its hook 0x4b4f74 (coloured text in 16 bits) was gone after the second start.
- HD.True32's TPalette16::Cycle (HD_TC2 0x02005ee0) moves both tables of a palette whose name begins with 'g', else the wide one alone:
  the stand's system palette had no name, so the yellow outline of a chosen stack was at another step in 32 bits.
- Find and the SoD_SP options crashed the image in 32 bits: a picture loaded before the stage was a 16-bit one; the battle's window
  was the number 1, which SoD_SP's shadow hook (0x100167b0) reads as a pointer.
- Videos closed before BINKW32's thread had started (it then works in freed memory): BinkOpen of the stand waits for the thread.

- The sign of SoD_SP's saved games (ScSelC.def frame 3, "SoDSP+.def") was not in either side's DEF: the DLL adds it at the game's
  start (0x1000db40), which the stand does not run. The stand now adds it like the tower's portrait.
- An idle battle marked as a network game was one for the image only: SoD_SP's AnchorBug (0x100031d0) asks isMultiplayer and leaves the
  obstacle alone. The game's own probe (app/mods.cpp) answers for the play loop.
- SoD_SP reads past the end of the windows' background picture (0x1003abca): the stand puts room behind it.

### The mods' own faults, met at rare values
- A seer's negative morale or luck: SoD_SP takes the byte without a sign (0x1002250a, 0x10022619), a frame past the seven of
  imrl42 / ilck42. What it draws depends on the heap; the stand puts empty frames there, then both draw nothing.
- A spell's target line for a side without a hero (SoD_SP 0x1000bbe0 -> 0x4e59d0) faults; so does the game's own hint of a ballista's
  attack (0x4435e6). Such battles stop there in CombatInput and are counted.
- A spell book of a mastery past expert (hacked saves only): the right-click text faults in the game (0x59be1a); left out with HD.

### What each state is compared in
| State | Tests |
|---|---|
| pointer over a control, pressed, dimmed, chosen; right-click windows | the window tests: a picture after every message of the script |
| scrolled, long and empty lists | Lobby*, Setup*, Folders*, RandomMap, HighScores, Overview, QuestLog, Backpack, CombatLog |
| message boxes, with pictures, with a choice, long texts | NormalDialog, ExtendedDialog, DialogFrames, SodSpDialog* |
| the end of a game, high scores, credits | Congrats, LostGame, AddHighScore, HighScores, Credits |
| campaigns | Campaigns, CampaignSet, CustomCampaigns, CampaignBrief |
| loading progress up to the last frame | ProgressBar, RandomMapProgress |
| the computer's turn, the next player's turn | ComputerScreen |
| the map: at its edges, walking, hover, pointer, quick views, puzzle | MapDraw, MapWalk, MapHover, MapPointer, QuickViews, MapPuzzle |
| fades | Fades, MapFades |
| a battle: middle frames, shots, bolts, idle animations, chat, results | Combat*, CombatAnimation, CombatBallistic, CombatBolt, CombatIdle |
| videos | Video, FramedVideo |
| new: menu's options, F5 menu, town portal, find, both option windows, backpack, a slot's artifacts, buy-all, quick spells, save name | MenuOptions, HdMenu, TownPortal, Find, SodSpOptions, SodSpColours, Backpack, SlotArtifacts, BuyAll, QuickSpells, SaveName |

### Not compared
- Our own windows (Mods, Graphics, Quick panel): HD has none like them.
- PuzzleWindow (the picture is MapPuzzle's), FrameClick, IconCaption and Portraits (these tests show nothing) have no picture test of
  their own.
- Mouse in 32 bits: the test's pointer surfaces have 16.
- 0x5d88a0 in the Town test: the town's test plays the Castle Gate's list with a stand-in; the window is compared by TownGate and TownPortal.
- 0x50cea0 in Mouse: the stand records setPointer; compared by HdAdv_SpellScrollPointer.
- The seats and texts of wzx_HW in the scenario window other than those the options name (Setup*); HD.MCR in the start-up tests.
- SodSpOptions, SodSpColours, Find, QuickSpells, SaveName exist only with SoD_SP; MapDraw and the other Map* have one run each.
- `tools/scripts/screen_tour.py` (the x64 game at 1707 x 1067 in 32 bits: menu, map, town, battle) saves screenshots for looking at; it runs
  without sound, so the battle's results show a black video.

## View World and the last 32-bit rows compared with the running HD (2026-12-24)

174 rows of the ledger (block C0, `TViewWorldWindow`, `vw*`) had only our own tests. Now 144 are `hd`, 30 `asm`, none `own`.
Tests (h3_hdstand on `game_pic16_*` / `game_pic32_*`, 800x600, 1024x768, 1707x1067; one test a process):
`HdPicture_ViewWorldMap_*` (the drawn map, the radar), `HdPicture_ViewWorld_*` (the window's sessions), `HdPicture_Fades_*`,
`HdPicture_CombatBolt_*`, `HdPicture_Video_Hd`; the creature's outline is in `HdPicture_Combat_*`.

### How a row was proved
- Each site was left out of HD's image alone (`H3_HD_DROP`) and the test had to fail. An HD.SoD and an HD.True32 patch can write
  the same instruction (`lea` at 0x5f8e33 with 0x5f8e35): a dropped one is then written by its neighbour, so such pairs were
  dropped together. The same for the pairs of a clipping edge (compare and assignment, 0x5f77d5 + 0x5f77dc).
- `H3_HD_TRAP=0x..,0x..` puts int3 at instructions of the image: the test fails if one runs. A control address that does run
  must fail first.
- `asm`, 20 rows of vwDrawAdvObjShadow: View World has no shadows. The scratch bitmap is cleared, the shadow only darkens what is
  there, and the scaled copy skips zero pixels. 10 rows of vwDrawGround at 0x5fa7d1: for cells beyond the map, which the
  function's first lines already refused.

### Differences found
- **The radar's cells** (repaired, `adv_radar.cpp`, `HdRadarCells`; the adventure session ported it on its own to the same result, its version is kept). HD_SOD 0x01016790 replaces updateRadar as a whole: a picture of
  one 565 pixel a cell is scaled to the radar (nearest, 0x010d6380). So in 32 bits its colours are 565 ones, also rocks and reefs
  (147, 161, 191, 205) are dark, the shown hero has the local player's colour. A map larger than the radar is smoothed
  (0x010d5a30; in 32 bits the weights of the left and upper neighbours are swapped and black lies outside the map) with the
  owned cells as single pixels over it; the test makes the radar smaller, as no size of the game is above 144.
- **Bink** (not a difference of logic): our decoder's rounding gives up to 4 levels of 255 in under 1 / 30 of the pixels (BINKW32
  against ours, `Media_BinkVsDll`). BINKW32's list of changed blocks misses some blocks of `elixir.bik`, so HD shows them with a
  later frame; ours shows the whole frame at once. The surfaces agree.
- The video's IAT hooks 0x63a454 / 0x63a458 were "not needed" in the ledger; they widen Smacker's 565 frame: compared now.

### Limits
- 114 of the 140 videos of the table are not in the stand's archives; the 26 there are compared.
- With HD.SoD's own hook on fadeScreen (no fades on a large screen) off in the test: that hook is `HdSprites_Fades`' part.
- The bolts and the fades are one set of random cases (600 bolts).

- Not covered: View World, the video, the menus and the lobby.

## The adventure screen against the running HD (2026-12-25)

390 rows of the ledger (`advManager`, `TAdventureMapWindow`, `TBottomView*`, `TResourceDisplay`, `type_cell_adjuster`, the option
HD.UI.Ext.AdvMgr, the large screen's missing fades) had only tests of our own. Now 384 are compared with HD's running code, 4 are
unreachable and 2 are not compared (below). View World belongs to another block.

### How a row is proved
- The row's injection is left out (`H3_HD_DROP=0x..,0x..`) or gets another number (`H3_HD_ADD=0x..=n`: HD's number of 1, 2 or 4
  bytes plus n), and the named test must fail. Every proof is a line of `re/patchmap/hd_drop_proof.csv` (test, stand copy, options).
  `H3_HD_ADD` is for places where the original's number gives the same picture: a clip's limit, or a cell drawn earlier or later.
- `H3_NEWMAP_ONLY=<part of a map's name>` limits the map tests; a proof takes seconds instead of minutes.
- A green test proved little by itself: several drops passed because the case never came up or was covered. A boat's
  shadow in the row above it is hidden by the froth (except beside a beach) and by unexplored cells.

### Tests
- `HdPicture_Map*` (one per process, the six `game_pic*` copies): Draw, Control (scrolling, half of it at the map's edges, routes, contexts),
  Walk (every speed and direction, edges, boats), Hover, Pointer, Input, OriginalKeys (HD.UI.Ext.AdvMgr off), QuickViewPlaces, Puzzle,
  Artifact, Fades; `HdPicture_QuickViews_*`, `HdPicture_AdvWindow_*`. Sprites and calls of `HdAdv_*`; HD.TE's movement box is
  called through the image's own call 0x408955.
- Rules' code with HD's larger view (`H3_HD_OPTIONS=hiresmap=1` on `game_c1_*`): Diff_AiMoveHero, Diff_AiMoveSpells,
  Diff_ObjectVisits_Crafted, Diff_VisitGen_*. They compare the rectangles the image saves, dissolves and shows and the
  points of the sounds. Diff_AiMoveHero also sets the view to a hero and a town and summons a boat inside the view.
- The stand runs the initializer 0x405d40 of the view's limits (6912a0): HD writes its two numbers there. `hiresmap=1` installs both (0x405d4b, 0x405d5f;
  proved by drops too: two rows of block C1 more).

### Differences found and repaired
- The minimap: HD draws it with its own code (0x010d6380 nearest cell, 0x010d5a30 mixed for a map larger than the radar, with other
  edges in 16 and 32 bits), its own dark objects (rocks and reefs too) and marks of owned places. A click past the radar's
  edge puts the view at the original's -9, -8.
- The puzzle map: drawn as a whole large view with the window's part kept (0x01013080), its gems, its update rectangle and the
  time of its dissolve.
- A hero or a boat at the map's right edge is not cut (0x47f619, 0x47f622 hold the view's centre + 1, the original + 2).
- The quick view of a garrison stands in another place, a monster's keeps another margin.
- The artifact's name in the hint line: also for an artifact under a hero (HD.TE hooks after the cell is adjusted).
- A click on the town list moves the picture on only while the animation is paused (HD's copy of updateScreen, 0x0101cbf4).
- The town locator's update strip on wide screens lower than 664 (the `game_pic*_1024x640` copies).

### Not compared, unreachable
- 0x401448, 0x40144f: the rectangle of the force feedback mouse (Immersion). Our port has no such device.
- 0x4082f2, 0x408313, 0x409e4b, 0x409e74: only under g_lowMemory 0x6995b0. Nothing in the exe or in HD's DLLs writes it.
- 0x6036a0 and 0x6038a0 (the 22 rows of the fades) are compared in 16 bits; in 32 bits HD.True32 replaces both functions.
- Dimension Door's rectangle is compared by HdAdv_DimDoorRect and HdPicture_MapDraw, not by HdAdv_MapGrid.

## SoD_SP's own option windows and its last rows (2026-12-24)

### The windows

Both are SoD_SP's own and drawn by the game's widgets in HD's dialog box; nothing of HD+ opens on these keys.

- **F12, the options** (0x10033bc0, clicks 0x10034e90): 40 check boxes in two columns, 20 of them shown, a scroll bar with 11
  places; a right click on a box shows the option's text. The window's width follows the longest label. OK is Enter; SAVE is S.
- **Ctrl + F12, the colours** (0x10034a80): six rows; a box opens the chooser (0x100346f0): a sample line in the colour, a scroll
  bar over H3.TextColor's 166 names, OK / Cancel. Without H3.TextColor's colours: a message instead of the window.
- A click acts at once. A locked option (a map's lock) is greyed and answers with a message. The rest is in
  `hd-sodsp-handlers.md` "The options dialog".
- Where the keys work: on key down on the adventure map (0x4089dc) and in a battle (0x473a00), both in single player only; on key up on the
  hero's screen (0x4dd540), the main menu (0x4fbda0), the kind of game (0x4d5b50), the scenario selection (0x587fd0), the campaigns
  (0x4571b0, 0x45eed0) and the high scores (0x4ea2b0).
- **0x4d5b50 has a second hook** (0x10015180): with SoD_SP loaded a click on Multiplayer in the kind of game shows "disabled"
  and nothing opens. Ported: with the SoD_SP group on, network and hot seat games cannot be started from that menu, as in the mod.

Ours: `h3/mod/sodsp_dialog.*` (what the windows read and change), `h3/ui/screens/sodsp_options_window.*` (the windows),
`App::SodSpOptions` (opening). They edit the Mods window's store.

Different on purpose:
- the texts name `h3_mod.ini`, the file SAVE writes, not `SoD_SP.ini`;
- an option the port does not have yet is greyed and says so (it becomes free when its registry row is finished);
- a change made without SAVE is in force and is written when anything else writes h3_mod.ini (a change in the Mods window), since
  both windows share one store;
- in a network game the store refuses changes (the DLL changes its own copy only on that machine).

### The small rows

- **0x4089ab** (0x10006670): `SodSpPanelSelect` (`adv/sodsp_adv_input.*`): clicks with Shift / Ctrl on the bottom panel's stacks, the
  path search started anew and the route shown again when the army is unchanged.
- **0x502b9c** (0x1001c390) was called "never true": wrong. It tests the game's map kind (+0x1f698) == 0x1f and then reads 19 worn slots
  for a map hero. A new game's kind is 0..2, but a scenario started again takes the kind of the game being left, and a save's header holds it as a free
  dword. Ported: `mod::SodSpAllWornSlots`.
- **0x3726d56, 0x3727e63** are inside **HD_SOD.dll** (+0x16d56, +0x17e63; it was loaded at 0x3710000), not HD_TC2.dll: HD's whole
  updateRadar (0x01016790), after isHuman, in its 16-bit and its 32-bit part. The handler (0x100177e0) makes a computer's turn count as a human's
  with AIMinimap in single player. Ours `RadarInComputerTurn`, one place for both depths. A logo already up (the option switched on
  in a computer's turn) stays: HD asks for the human a third time (+0x16d90), where SoD_SP has no hook.
- Found by comparing HD's whole radar for these two rows, ported in `adv_radar.cpp`:
  - HD draws four more kinds of impassable objects dark (table 0x010190c4): Rock, Reef, Rock2, Reef2 (147, 161, 191, 205);
  - HD stretches the cells' picture to 144 x 144 (0x010d6380: cell = pixel * width / 144), so on a 108 map other rows are doubled;
  - in 32 bits HD works out the colours in 565 and widens them without rounding (0x010189a0).
  Not ported: the blending stretch 0x010d5a30 for maps wider than 144 (the game's largest is 144).
- **0x3244939** (H3.TextColor +0x1530) is inside HD_TC2.dll's 32-bit character drawing (+0x4939): the tag's colour in place of the
  palette's. Ours: `TextColours` on a 32-bit surface.
- **0x4f823f**, nothing to port: WinMain undoes a hook of HD, finds H3.TextColor's GetTextColor_ and copies AIMinimap into HD's
  variable HD.Minimap.ShowAI. No other DLL of this line contains the name.
- **0x76efc600**, nothing to port: a hook on CreateDialogParamA (0x100337d0) that opens no window of its own. For HD's crash dialog
  (template 1000) with SoD_SP's LogData on it writes SoD_SP_debug.txt and copies HD's crash and patcher logs, then calls the original. The game, the
  screen and the saves are not touched, and our program has no such dialog.

Tests (HD stand): `HdSodSp_OptionsWindow`, `HdSodSp_ColoursWindow` (SoD_SP's windows run against ours, pixels and state),
`HdSodSp_OptionKeys`, `HdAdv_SodSpKeys`, `HdCombat_SodSpBattleKeys` (the keys), `HdAdv_SodSpPanelSelect`, `HdSodSp_MapHeroSlots`,
`HdSodSp_ComputerTurnRadar` (16 bits on game_c1_800x600, 32 on game_tc32), `HdTrue32_ColourTags` (game_tc32). Each was
seen to fail with a mistake put into our code. In play: `h3_hd_windows_smoke options` (every window the keys work in, the
Multiplayer message; `H3_HD_WINDOWS_SIZE=WxH` picks the screen).

## HD+ behind SoD_SP's options (2026-12-24)

HD_SOD.dll at 0x01000000, SoD_SP.dll at 0x10000000. `<HD+> = 1` ships on, so with the mods as shipped HD+'s handler is what the
other state of these options runs. Ours: `h3/mod/hdplus.*`; the handlers are in force with either group on (`HdPlusBehind`): with
HD Mod alone (`Options::Hd::plus`) nothing holds them back and all five rows below are in the "Off" state (until 2026-12-25 ours
played the original there); with SoD_SP `Options::SodSp::hdPlus` follows its group's switch (the stand's
runs without HD+ leave it off: `H3_HD_OPTIONS=HdPlus=1` puts the handlers in). "On" below means the option on and a single player
game; in multiplayer (remote or hot seat) SoD_SP's gates always let HD+ through.

| Option (shipped) | On | Off, or multiplayer |
|---|---|---|
| CombatObstacles (1), gate 0x1000a1d0 on random 0x50c7c0 | every draw from the game's stream; the battle's obstacles from its seed, as before | 17 calls (18 without SoD_SP: the opening sample 0x4626cf) that only choose what is shown or heard draw from HD+'s own generator (0x010988f0): the battle's music, idle timers, icon frames, the bolts, setMusicVolume. Not the timers' copies after a retreat, a surrender and a dropped player |
| OriginalRNG (1), gates 0x1000a5c0, 0x1000a6a0, 0x1000a2b0 | safeRandom's rand (0x50b3df) from the game's stream; a bank's battle seeded by its place; a battle without a seed left without one | safeRandom from HD+'s generator (0x01098870); a bank's seed xored with the map name's dwords and the map's size (0x01089c20); a battle without a seed (-1) gets `x<<16 \| y<<8 \| z+0x4d` xored with the same and seeds the game's stream (0x01089f70) |
| CreaturesSplit (1), gate 0x1000a350 | a wandering monster's split from its place | the map's part mixed into that seed too (0x4ac2d6) |
| CloneBug (0), gate 0x100170a0 | the original's place | a double-wide creature's own cells do not count as free for its clone |
| BerserkAI (0), gate 0x1000c6d0 | the original's test in the melee search 0x4b352f when a stack is active and is under Berserk or not a local human's | a flyer never attacks from a cell it only flies over |

- HD+'s generator is the C runtime's of HD_SOD.dll (the game's formula, its own state). doCombat seeds it with the battle's seed every
  time; with OriginalRNG on and no seed, with 0xbad4d, the value SoD_SP shows it.
- The ledger named OriginalRNG as the gate of 0x50c7c0 before. The byte 0x1000a1d0 reads is CombatObstacles' (index 7).
- Without a gate of SoD_SP, so in both states of BerserkAI: berserkAttack 0x422440 (0x01097b60: the cheaper half of a wide target, by a draw
  when equal), getBerserkTargets 0x445305 (the distance is the least over both stacks' cells), goBerserk 0x4454fd (a shooter's aimed
  half), and the two patches 0x4b37a5 / 0x4b37bc (no direction stored in the found cell; SoD_SP's stub for them writes to +0xe, a field
  nobody reads). With BerserkAI on the game is therefore not the pure original.
- Not in: HD+'s replaceRecruit link (0x01084be0, tournament hero lists), the rest of its doCombat (turn timer, replay, battle saver).

### The invited hero (HD.TE, `HD.UI.Tavern.InviteHero`)
Ships off (`#default#sod.ini` over `#default#default.ini`). Single player only; free; the computer has no part in it.
`h3/ui/screens/hd_tavern_invite.cpp`, `h3/mod/hd_invite.h`.
- 0x010bf2d0 after the window's constructor: a portrait (HPSRAND4: nobody), two arrows and the label. 0x010bf1b0: the list is the free heroes the
  local player may hire, by number, without the class of the hero offered in the other slot; anew when the window opens or one of the two is
  clicked. 0x010bf540: the arrows and the wheel go round it, the hover line names the hero, a right click shows its screen with one creature
  (the slot of the lowest level).
- 0x010bfbb0 (replaceRecruit's getNewHeroId call 0x4c83b1): the chosen hero takes the hired one's place, without a draw. The choice stays
  until the next tavern, as HD's does. The weekly heroes are not touched.
- The part of the screen HD shows again is (x, y, x + width, y + height) where a width and a height are due: more than the window.
  With an empty other slot the class it leaves out is read from "hero -1", a word of the players' records.
  In multiplayer HD's handler only shows the window again after every mouse move.
- SoD_SP's gates 0x100180e0 / 0x100181b0: the map maker's switch 3 runs the original window. The recruit's hook has no gate.

### Tests
- `hd_diff_hdplus.cpp`: HdPlus_RandomSites (every call of random and rand in the game's code through HD+'s handlers), HdPlus_Gates,
  HdPlus_Seeds, HdPlus_InvitedRecruit, HdPlus_CloneCells (every place, form and cell: the battle tests do not reach CloneBug's cells).
- Option runs `HdPlus=1,<option>=0|1` over the battle's diff tests; after each test HD+'s generator and ours must be at one state.
- The stand's battles cannot run HD+'s whole doCombat (its timer, replay and saver end the process): the entry asks SoD_SP's gate and
  HD+'s handler for the seed only, up to its srand (`SeededDoCombat`). HD+'s generator is seeded per case and compared after it.
- HD+'s berserkAttack asks a neighbour in direction -1 in ordinary battles: the neighbour tables are read as the original reads them
  (0x524280, 0x5242e0: index hex * 6 + slot, unchecked).
- 18 deliberate mistakes in our code, one at a time: each fails a test above.
- Diff_TownTavern with `HD.UI.Tavern.InviteHero=1`; HdPicture_Tavern_*, HdPicture_TavernInvite_*; the smoke `h3_hd_windows_smoke tavern`.

## SoD_SP's Advanced Dialogs (2026-12-25)

Alt + right click on an object of the adventure map opens a window with what the object holds. A direct write, so in no ledger row: the
jump at 0x40a6dd (advManager::processMapSelect, after the type and the setup are read) -> 0x10023680 -> the condition 0x10022960 -> the
choice by type 0x10022fb0. Where nothing of the mod's answers, the original's own view follows.

**Conditions**: Alt alone is held (the qualifiers == 0x20), one player's game, the map maker's feature 10 (`NoAltDetails`) is off. The cell is
the object's entrance (0x4fd0f0); an event has none and is taken as it is. On another cell of an object a hero stands on, what is under
the hero counts.

**The windows** are pictures: HD's box with the title, the rows of 32-pixel creatures and resources, 44-pixel artifacts and
skills, spells; beside the pointer, up while the button is held (0x5f4b90). At the screen's right and bottom they are moved in; a window
larger than the screen goes past its upper or left edge.

| Object | What is shown |
|---|---|
| artifact, resource, scroll | the thing; its guards when the map's author set them |
| campfire, corpse, flotsam, lean-to, garden, sea chest, survivor, chest, wagon, tomb, water wheel, windmill | what is inside now, or "nothing" |
| creature banks, derelict ship, utopia, crypt, shipwreck | guards, resources, artifacts, creatures; "nothing" when emptied |
| Pandora's box, event | guards, experience, mana, luck, morale, primary and secondary skills, resources, creatures, artifacts, spells; an event also for whom it is. More than 16 artifacts or 14 spells: a window with buttons, each list in a window of its own |
| black market, university | the goods, the skills |
| dwellings | guards, then what is for hire |
| mine | the garrison; an abandoned one: the guards as they would stand. Without a garrison the original's own view |
| monster | the stacks as they would stand in the battle (by the place's seed), what the author gave them, and their mood towards the current hero: flee, fight, join, join for gold. Without a current hero the original's own view |
| sign, bottle | the text at once |
| pyramid, refugee camp, scholar, shrines, tree of knowledge, witch hut | what they give |
| seer's hut, quest guard | the task, the last day, the reward |
| hero, prison | the hero's screen, nothing can be changed (0x10022990, also from a battle) |
| tavern | the game's tavern without the rumour and the hiring |
| town (0x1001eb00) | the garrison's hero and army, the day's income, the creatures to recruit, the mage guild's spells |

**Kept as the mod has them**:
- the town's income counts the resource silo's row whether the silo is built or not, and its gold twice when it is;
- the guild's rows go on to the first level that is neither built nor allowed to the town; a level not built yet has its spells pale;
- a quest "be of this player" uses the line of the creatures' quest; a secondary skill as a reward shows the next level's picture; a
  fall of luck or morale as a reward is written "--1";
- the tavern asks the town seen last about its visitor for the hire button's line (with no town seen yet the mod faults there; ours
  does not).

**Ours**: `h3/ui/screens/sodsp_dialogs*.cpp` (one file for each group), called from `ProcessMapSelect` through
`AdvInputHost::SodSpDialog`. `adv::PredictedMonsters` is the battle's own rule of stacks with a copy of the random numbers, so a look
changes nothing. `RunTavern(..., look)`.

**Tests**: `HdPicture_SodSpDialog*` run the mod's 0x10022fb0 and ours on the same random objects and compare each window's place, size and
every pixel, the messages, the heroes shown and whether the original's view follows; also with the wrong keys, in multiplayer and with
feature 10. The stand answers the DLL's `VirtualProtect(PAGE_EXECUTE_WRITECOPY)`: its copy of the exe is plain memory, where that
call fails and the mod's changes for the tavern would not happen. The exe's tavern window leaves its last hover (+0x64, +0x68)
unset, so the first hover after opening may be lost: the test sets it.

## Smooth movement (read 2026-12-25)

`Graphics.OpenGl.SmoothMovement` (1 in the shipped ini) is copied by HD_SOD.dll into the variable `HD.SmoothMovement`; only
HD_VGL.dll, the OpenGL output, reads it (0x600092cb, 0x60009616), and that module is loaded for an OpenGL `Graphics.Mode` alone,
not for the shipped 5. So a player with HD's own settings does not have it, and with HD on ours does not either.

**What it does.** Two hooks in advManager::animateMove (ENG 0x47fca0), the walk of a hero from one cell to the next:
- 0x47fdca (0x600098d0) replaces the whole loop of steps. The original moves the map 8, 10 or 16 pixels each 50 ms (the option's
  three speeds; the fourth draws only the end). HD moves it at each refresh of the display (period = 1000 / the frequency
  EnumDisplaySettings names, rounded: 17 ms at 60 Hz, 7 at 144) by speed * period / 50, the speeds being 4, 8, 12, 16 pixels per
  50 ms by the option's index, rounds the place to whole pixels, draws (completeDraw, updateScreen) only when it changed and
  waits with delayTil. The hero's own walk still changes its frame about each 50 ms (every (50 / period)-th picture).
- 0x47fe93 (0x60009be0) is around the original loop's completeDraw, for the same frame count, should another module take the loop.
The module also sets the pointer's redraw (0x50d8d1, 0x50d93d, 0x50d941: 33 ms) to the same period, with or without the option.

**What a player sees.** The map glides under the hero instead of jumping 20 times a second by a quarter to a half of a cell. A
cell takes as long as before at two of the speeds (200 and 100 ms) and 133 ms instead of 150 at the one between. Scrolling the
map with the pointer, the computers' instant moves and the battle do not change.

**Ours.** Both hooks call only the game's own completeDraw, updateScreen, get and delayTil, and take from the module nothing but
the display's period, so it does not need OpenGL: `SmoothWalk` in `ui/advmap/adv_control.cpp`, option `smoothWalk`, off as
shipped (HD's shipped output does not have it). Test `HdSmoothWalk_Steps`: the places worked out from the loop by hand; not
compared with the running module, which needs an OpenGL window.

## HD.Af: the map repair (2026-12-25)

`HD.Af` ("auto-fix") is always on and has no key. Out of the box, in a single-player game, two of its hooks act:
- heroWindow::drawWindow 0x5ff5e0 (0x01004930): `HD.Af.Fixed` is cleared by the drawing of any window but the adventure window; the
  adventure window's drawing repairs once while the local player's number is the current one's (the player's own turn);
- playRecordedEvents 0x49d410 (0x01004890): after the replay of the computers' moves the repair, redrawAdvScreen(1, 0), Fixed set.
The three others (0x405dc0, 0x5aee50, 0x473d27) answer the network message 0x8a4 only. The constructor's hook 0x401510 only
notes the adventure window's address, by which the first of them knows it.

The repair, 0x01002c00, ported as `adv::HdRepairMap`: the players' hero lists (holes, second entries, heroes of others, counts),
heroes shared by two lists, stacks without a type, the skills' places on the screen, the towns' garrison and visiting heroes
against the heroes' own places, the cells of heroes and towns, the tavern's heroes that are on the map. HD's slips are kept, they
are read in the code's comments: the first loop leaves out the eighth player, isHuman's result is tested as a whole register
(players 6 and 7 always count as human), the better of two skills on one place clears its neighbour.
What a player sees: nothing in a healthy game (52 of 52 started maps unchanged); a hero left in two lists or a cell without its
hero after a desync is put right when a window closes.

## Block C7: HD+, HD.TE and wzx_HW in a battle and the system options (2026-12-25)

The rows of `re/tasks/mods-later-rows.csv` of the blocks `combat`, `system-options` and `late-hooks`. In force out of the box in a
single-player game: `<HD+> = 1` ships on, none of the handlers below asks another option, and wzx_HW loads only with it. In
ours they are one switch, `mod::HdPlus()` (`Options::Hd::plus`, on with the HD group), not a row each: the module has none.

| Site | Handler | What it does (the row's label where it was wrong) | Ours |
|---|---|---|---|
| 0x426fa2/3 | bytes | doAftermath of a battle not shown: the two heroes of the artifacts' call swapped, the winner takes the beaten's | auto_combat.cpp |
| 0x447270, 0x447297 | bytes | the faerie dragon's lottery steps by 8, not 4: the weight read is the next entry's spell id (total 136), so not "the table's weights" | next_army.cpp |
| 0x466710 | 0x010985c0 | removeObstacle: the obstacle's duration becomes -1, the round's end does not remove it again (not "its index in the cells") | movement.cpp |
| 0x473e97 | 0x01099aa0 | main returns 1 at once after the opponent's RS_COMBAT_END_PLACEMENT: a network battle only | battle_loop.cpp |
| 0x4b4b84 | 0x01097ae0 | army::fly of a battle *not* shown clears the cells it leaves (the label said shown, and a redraw) | movement.cpp |
| 0x4e52f0 | 0x01089d70 | hero::getSpellLevel of no hero: 2 | hero_magic.cpp |
| 0x5a1f38, 0x5a2021 | 0x01098780, 0x010987b0 | Remove Obstacle: its effect at the obstacle's own cell, not at the clicked one (not "Clone and Teleport") | cast_spell.cpp |
| 0x5a0140, 0x5a6f80, 0x5a76a0 | 0x01099e10, 0x01099db0, 0x01099d50 | stopAllSamples(0) before the four elementals, a clone and the pit lords' resurrection in a battle shown | cast_spell.cpp, battle_loop.cpp |
| 0x475b19 | wzx_HW 0x10004de0 | the round's number after "the next round begins" | battle_loop.cpp, `mod::RoundLine` |
| 0x5b1aa0, 0x5b3450 | 0x01099ff0, 0x0109a050 | the Quick Combat box shows and flips HD.QuickCombat, not the game's word | system_options.cpp |
| 0x4bca60 | wzx_HW 0x10004b50 | quick combat on when a game is loaded (the next battle takes HD.QuickCombat anyway) | new_game.cpp |

- **Every battle of the player begins as a quick combat with HD on.** HD.QuickCombat ships as 1 (the code's default, no ini has the
  key, the reference dumps show 1) and doCombat's handler 0x01089dc3 writes it into 0x6987cc before every battle. The results
  window's Cancel fights it again on the field (HD.UI.Ext.ReplayBattle). Our row: "Quick combat first" (`quickCombat`).
- wzx_HW formats the round's line into 32 bytes that lie before the 24 of the number: an English line of 32 characters shows
  "...begins 2" and from the tenth round "...begins 1010)}". `RoundLine` does the same overlap.
- The three late hooks (0x5b3450, 0x46f300, 0x4f3370; ids 2946..2948) are installed at run time by HD_SOD 0x01075250, their
  addresses XORed with 0x4bf4. The code region beside it asks a flag that only the online lobby's ranked start (0x01059711)
  sets: "not needed" in the ledger. The key of the handlers' pointers is not proven, the flag's single writer is.
- HD.TE's battle window rows (ids 1492..1498) were ported in block B1; the "show object messages" rows (1516..1518) in B0.

### Tests
- `HdPlus=1` in `H3_HD_OPTIONS` keeps the byte patches and hooks that whole tests reach; each left out fails its test
  (`re/patchmap/hd_drop_proof.csv`). The others run alone against ours, on and off: `HdPlusBattle_*`.
- SoD_SP faults, left out of the tests: its line of a spell's target for a side without a hero (0x1000bbe0 -> 0x4e59d0), Default in
  its options window, and the search of a sound whose name sorts before the first (an unsigned bound; the empty name only).

### The stand's failures named in the block's brief
None was the game's.

| Test | Cause |
|---|---|
| Diff_CombatWindow, Diff_NetCombat | GOG addresses used raw in HD's English exe (`uistand::GogAddr` now) |
| Diff_CombatOptionsWindow | SoD_SP's marks and its link of 0x46f300 were not installed in an option run (`InstallSodSpOptionsHandlerLink`) |
| Diff_CombatHuman_SpellHints | SoD_SP reads a NULL hero, and for Remove Obstacle the bytes after the text in g_text as the square |
| Diff_Sound | SoD_SP's search reads before the array for an empty name |
| Diff_CombatInput with `mp=1` | the test took the network's player for the panels' colour, not the hot seat's (getLocalPlayerGamePos) |
| Diff_CombatChat, Diff_CombatResultsWindow, Diff_TownBuyBuild | pass on master's stand already |

## HD+: the town and the other windows, the texts (2026-12-25)
In our code `Options::Hd::plus` (`mod::ShownPlayer`, `h3/mod/hdplus.h`), on with the HD group. In the shipped files `<HD+> = 1`,
`UI.Ext.TownMgr = 1,1` and `UI.Ext.ArtMerchantDlg = 1,1`; none of these handlers reads a setting of its own, so all are in force out of the
box in a single-player game. The handlers are of HD_SOD.dll unless named otherwise.
- **The watched player.** 0x01098840 (LoHooks 0x4bd8c4, 0x4c0393, 0x4c73f5, 0x588a3b, in a network game also 0x556b19 and 0x589ed2) keeps a
  pointer 0x01118a04 to the record of g_curWatchPlayer. Patches read it, or the number itself, in place of the player in turn: the status
  line's texts, shrine, tree and witch hut (0x40cba9 ... 0x40dd81), the right click's box (0x413f35 ... 0x4158b2), the kingdom panel (0x45298a,
  0x4529a2), the end-turn and next-hero buttons (0x409c84, 0x409d68), what the hall offers (0x46133e), what the recruit window counts with
  (0x55097e: the most that can be bought; the second read, 0x5509ff, stays), a right click on the town list (0x5d4644). In a single-player game the
  two differ while a computer moves.
- **A town that is not one's own, or not in one's turn.** townManager::main 0x5d3640 -> 0x01099400: a click on a building that deals with the
  visiting hero does nothing when that hero is another player's (an ally's hero in one's town), nor on the Skeleton Transformer of another's town
  without a visitor; in another's turn such a click drops the selection. TRecruitWindow 0x54ec50 -> 0x0109db20: no typing of a number. The Portal of
  Summoning 0x5d2ddc -> 0x010999d0: look only (in the town's screen; the fort's window and the overview still recruit). heroView 0x4e1a70 -> 0x01099a20: no screen for another's hero; with HD+ alone only. SoD_SP's link lies outside of it
  and calls the original itself (GetOriginalFunc, 0x10023825, the only handler of the mods that does), so with both mods every hero's screen
  opens, from the map, a battle and any other call, in anyone's turn (`HdPlus_HeroViewChain` runs the real chain).
- **The artifact and creature markets** 0x5ebaa0, 0x5ec280, 0x5ec950 -> 0x010997e0: with a hero of the town's owner the tabs of the trade and of the gifts
  go to the end of the window's lists; with another's hero they go to the front and are hidden. 0x0109dbc0 (five LoHooks): the
  seller's rates are of the artifact its cell shows; the original takes the backpack's artifact without the arrows' shift.
- **The army window** 0x5f37ea, 0x5f37f8, 0x5f3800: a shooter's attack is the shooting one, not the higher of the two.
- **The quest log** 0x52dda0 -> HW_SOD 0x10004d80 and **the kingdom overview** 0x51ff00 -> 0x10004d20: Esc closes them.
- **The numeric pad** in a text field: textEntryWidget::main 0x5bb500 -> HW_SOD 0x10004cf0 -> 0x10020420: a pad key becomes the digit's key while
  Windows says that digit is held; a release becomes one while it is not. So the release of an arrow is eaten in the town once the chat's field is
  there, and the arrows do not change the town: as with the mod.
- **Texts.** A text field's background is drawn in the widget's present size (0x5bb7f3, 0x5bb7f9). GetPalette 0x55b5f0 -> 0x0104f890: entries 0xf2..0xfd of
  game.pal. textWidget::main 0x5bc860 -> 0x01076000: a press on the first http:// or https:// address of a text minimizes the windows and opens it;
  the place is reckoned as if the text stood in one line from the widget's left edge.
- **The chat in the town** (HD.TE, `UI.Ext.TownMgr` bit 2; ours with `extTownMgr`): 0x010bfc70 adds the lines (id 7000) and a field over the status line
  (id 7001, Tab opens it); 0x010bfc20 draws the last 15 lines after each picture of the town; 0x010bfdf0 draws the field again after a move of the mouse.
- **The space bar.** HD's main of the adventure map (0x0101da00) notes in 0x011167d4 that the space bar went down there; the release in the town it
  opened moves no heroes. Ours swapped them.
- **The strip of a town's window** (0x5aa0b6 -> 0x010140e0, HD.SoD): after a change of the armies the whole town with what lies right and below is brought to
  the screen. Ours updated the strip only.
- **Checking it.** The picture copies `game_pic*` have `<HD+> = 0`; `game_plus16_*` and `game_plus32_*` (three sizes each) are the same with 1, as shipped:
  run pictures on these. There `hd_picture.cpp` takes HD+'s and wzx_HW's links out of shared chains except those of `Options::Hd::plus` (they need a
  start the stand does not make). `H3_HD_WITHOUT=<module>@0x..,0x..` takes one module's links out by hand. The ledger's rules take a patch id now:
  `0x005d3640@HD+#1789`.
- The lobby's pictures and HdPicture_NetAnimated differed on these copies before the scenario window and the network waits were
  ported; they agree now ("All pictures as the mod ships").

## The map rules of HD+ and wzx_HW (2026-12-25)

The rows `adventure-rules`, `ai-rules` and `save-format` of `re/tasks/mods-later-rows.csv`. Both modules load with
`<HD+> = 1`, which the shipped files set; no handler below reads a field, a mode or a tournament flag, so all of it is in
force in a single-player game out of the box. The mods have no switches for them: our game has two options in the HD Mod
group, `hd.mapRules` and `hd.aiRules`, both on as shipped. With HD Mod or the option off every line is the original's.

| Rule | Sites (ENG) | Original | With the option |
|---|---|---|---|
| University (`mapRules`) | 0x40cb24, 0x415478, 0x4aa22c, 0x4bfb30, the save | the hint shows the info flag's text | a university the player has been to shows its four skills after its name |
| Dimension Door | 0x41d3a4, 0x41d4c3 | a cell that refuses it costs points and movement | nothing is spent, no cast counted, no reseed |
| Town Portal below expert | 0x41d8eb, 0x41d901 | nearest by dx² + dy² | 3 more for a town on the other level |
| Fog at once | 0x4a3d9a, 0x4d7c4b, 0x4e259b, 0x4e2c70 | the hero sees at its next step | a placed, hired or freed hero, one whose Scouting grew, one that put on the Speculum or the Spyglass sees at once |
| One-way monoliths | 0x4c1f8b | only exits are in the pool of exits | an entrance of the colour is an exit too |
| Witch huts | 0x503b0f, 0x534624 | no Navigation or Necromancy (random maps); no Leadership (map objects without a list) | neither Navigation, Leadership nor Necromancy |
| Naga bank | 0x55c2b0 | sulfur as in CrBanks.txt | gems, when the first level's sulfur in the table is 8 |
| Space | 0x408710 | visits the town again | nothing happens for a hero on the entrance of a foreign or free town with troops and no visiting hero |
| Map screen | 0x406f60, 0x4074bb, 0x407550 | hint and pointer before the map's place is set; the cheat menu's "view all" stays | after it; "view all" is off whenever the map opens |
| Cheat | 0x402450 | - | `nwctheone`: three cheats at once, Fly at expert level for a hero on land |
| New game | 0x4bee60 | the kinds of objects and the keymasters known in the last game stay | cleared |
| Replay | 0x49b710 | a death record of a player outside 0..7 reads past the names | skipped |
| Cell loading | 0x505e15 | an entrance's subtype is overwritten | kept when the cell has no flag |
| Saves | 0x4bc538, 0x4bc55a, 0x4bd880, 0x4be0b0, 0x4beb40, 0x4bca60 | version 0x2d is refused | read as 0x2a; the block of wzx_HW is kept, HD+'s marks are read and written |
| Creature counts (`aiRules`) | 0x42d922, 0x42d929, 0x42da39, 0x42dad9, 0x44aa4f, 0x44aa58 | pass through 16 bits | whole |
| Value of luck | 0x528277, 0x528288, 0x528a95, 0x528d93 | cut wrongly above 3 | not cut |
| One-way monoliths in the search | 0x56b270 | only the entrance leads somewhere | the exit too |

Texts of the first inventory that were wrong: the "visited" marks are for universities only and are no "visited / not
visited" text; Space attacks nothing, it is swallowed; 0x449b60 (`splitArmy`) is no rule of the computer players but the
split window that does not open for one creature or none.

Already in the game before this block: 0x450ef0 and 0x4f6c00 (the option `skipMapMsgs`, `Diff_ObjectVisits`,
`HdUi_StatusLayout`), 0x42c778, 0x42c830, 0x42c8ad (`aiSwapper`).

Deliberate differences:

- wzx_HW opens only the versions 0x2a and 0x2d; ours keeps opening the older ones the original opens.
- HD's array of marks may keep zero bytes behind the last university; ours writes the marks it has.
- HD+'s tail has the settings of the online timer. In a loaded tail they stay as they are; a new tail says "no timer".
- the half of 0x408710 for a player who left an online game belongs to the tournament rows and is not here.

Tests on `h3_hdstand`: the whole diff tests with `H3_HD_OPTIONS=HD+.MapRules=0|1,HD+.AiRules=0|1` and `HdMapRules_*`
(`hd_diff_maprules.cpp`) for the handlers no whole test reaches. `hd::InstallHiHookLink` puts HD+'s link of a chain into the
image alone (0x408710, 0x449b60, 0x4bfb30, 0x55c2b0: the other links are other rows). Each site left out of the image
makes a test fail (`re/patchmap/hd_drop_proof.csv`), but three that are doubled by a neighbour: 0x42d929 (NOPs over a
16-bit store of what 0x42d922's handler has stored whole) and the pair 0x528277 / 0x528288 (the second lies inside the
first; the test fails with both left out).

## The ledger checked against itself (2026-12-25)

**The question.** A rule of the ledger names an address; at an address several modules can have a hook, and the test named may see only
one of them. `hd::ChainOwners(address)` (tests, `hd_stand.h`) names the modules whose hooks are in the chain of the running image.

**What it found**
- Eighteen rows said done though their test sees another module's hook. Sixteen are `later` now, two `not needed`. The nine wzx_HW addresses (0x401510, 0x41d4e0,
  0x4ac790, 0x54b5f0, 0x54c4db, 0x5502a0, 0x550d40, 0x56a6d0, 0x586634) are handlers of its network game: they read a flag that is
  off outside of one and pass the call on. So are HD+'s 0x49d410, 0x4a2470 and 0x550d40. `HdStand_OtherModulesPassThrough` calls the 17
  handlers with the state of a single-player game and checks that the call goes through unchanged; with the rules on a listed
  creature is refused, so the test can fail.
- 0x586634: +0x26710 reads the flag 0x10048fc1 and +0x29c30 reads 0x10048fc3 (the map said "reads no HW flag").
- 0x5ee360 has hooks of HD.SoD and of SoD_SP; both are compared by `HdWin_Merchant`.
- `Common/H3ac1.asi` is byte for byte `tshrc.def` of H3sprite.lod (`HdStand_ShroudTilesCopy`).

**Two gaps in ported code, fixed**
- The artifact seller: the wheel over the backpack's arrow turns the backpack (HD.UI.Ext.ArtMerchantDlg bit 1).
- HD's sale there gives its gold through SoD_SP's FixResourcesOverflow, when that is on.

**A fault of the game, fixed.** The wheel did not reach a window's own handler: the backpack on the hero's screen, the tavern's
invitation and the artifact seller did not turn, though their tests, which call the handler, passed. `Window::PostWheel` is the
path now, and the smoke turns a real notch.

**One test for many rows.** SoD_SP's rows proven by an "option run" name whole groups of tests. Left out one at a time
(`H3_HD_DROP`, results in `hd_drop_proof.csv`), some hooks were noticed by no test of their group. The ports were right each time; the
tests were extended: monoliths of WoG's subtypes 8..10 (0x4c1313, 0x4c140c), hidden events under objects with findme1/findme2
(0x411203 ... 0x4112f6; 0x411236 shows only with `H3_FULL=1`), the Development map kind (0x4c2145, `HdSodSp_DevelopmentMapKind`).

**Alt + right click on another player's hero** opens the hero's screen, with both mods too. These notes said the contrary from the
code alone, and ours had followed HD+'s refusal since HD+'s block was merged: a mistake, repaired. `HdPlus_HeroViewChain` runs heroView,
SoD_SP's look (0x10022990) and its hook of the battle's click (0x100236d0) with both links in place: 600 of 600 open, whoever owns the hero
and whoever's turn it is.
## Whole games with everything as shipped (2026-12-25)

`H3_HD_OPTIONS=set=<name>` of `h3_hdstand` (tests/difftest/hd_sets.h) turns on every ported option at its shipped value,
in the image and in ours; items after it win (`set=hdsodsp,HeroFusion=0`):

| Set | What is on |
|---|---|
| `set=hd` | HD Mod with HD+, its map rules and AI rules, HD's loose files; SoD_SP absent |
| `set=hdsodsp` | the same with SoD_SP |
| `set=sodsp` | SoD_SP alone (its handlers still reach the HD+ handlers behind them) |

The stand prints the shipped options a set cannot switch on (no injection of the image stands for them in an option run:
their Hd* tests call the handlers). The baseline to compare with is `Development=0`: SoD_SP's fixes that no option turns
off, everything else off. What fails there too is a matter of the test or of the image, not of an option.
`tools/scripts/hd_set_runs.py` runs a list of tests under the sets in parallel.

**What was wrong in ours**
- HD+'s handlers that stand behind SoD_SP's options ran only with SoD_SP on. HD Mod alone has them too (mod::HdPlusBehind).
- The question before the end of the turn went through the local player's heroes; HD+ takes the watched player's.
- The hint of Sacrifice had no coordinates with SoD_SP's CombatCoordinates.
- H3.CombatAnimation (LoHook 0x4631e6) clears the 0x2c redraw marks of the last battle when armies are loaded; ours kept them.
- The opening sample of a shown battle (call 0x4626cf) is the eighteenth address in HD+'s list (HD_SOD 0x010988f0): with HD Mod
  alone it is rolled from HD+'s stream, and the obstacles start one draw earlier in the game's. Ours had 17. With SoD_SP loaded
  the call goes through SoD_SP's own HiHook, HD+ sees another caller and the game's stream is used. The list's 0x4ac3a2 and
  0x4ac46c go to the original. Found by Diff_CombatStart under `set=hd`.
- AINecromancy: claimTown leaves a town of the same owner at once. An unowned hero that beats a neutral town in a quick battle
  raises skeletons from the army still standing there; ours had cleared it (Diff_VisitGen_NetCombat).

**What the stand did not do as the game does** (a comparison that skipped a handler, or read another state)
- The end of `town::view` was written out by hand in the stand, past SoD_SP's LoHook 0x5be69a (the visitor's maximum
  movement again). It is now the image's own code from 0x5be660 on.
- HD.Misc.Misc keeps the first default.def in a static (HD_SOD 0x01116af8) and only counts it up. After the last release
  the pointer dangles, and the next missing DEF is freed memory: a bug of HD's, reached in a game after a map with a missing
  DEF was closed. Ours loads the file again; a case of the stand forgets HD's static.
- SoD_SP writes four picture names of the campaign bonuses (0x6755b8 on). A hacked town type 66 and later reads its
  creatures from there: a pointer into the DLL, another in each process. Not compared.
- wzx_HW's LoHook 0x4bc55a refuses each save version but 0x2a and 0x2d. Ours goes on reading the older ones, on purpose; the
  test of old versions runs the original instructions there.
- HD+.MapRules opens the fog at once (a garrison left, an artifact put on, a town won): the tests of the garrison, the market,
  the equipping, the quick battle and the computer's town visit gave ours no look (`h3::game::HeroLook`).
- What the hall offers (0x46133e) counts with the watched player's purse: two tests gave ours the player in turn.
- SoD_SP's four FixCreaturesOverflow stubs jump on in multiplayer to HD.TE's hooks, which an option run takes out: 16 bits, a game
  that does not exist (`hdopt::UnlinkOverflowStubs`).
- Two tests called raw GOG addresses in the ENG image (Diff_SiegeArtifactToCreature, the masks in Diff_NewWeek_UserMaps), one
  compared them (Diff_AiArtifactEffects).

**What stays different, by address**
- Diff_CombatSequence_Spell, _Action and Diff_CombatInput (`hd`, `hdsodsp`): the stand keeps only a part of the hooks of four options,
  HD.UI.Ext.CombatMgr (the shade under the cursor), its Bar, HD.Fix.Cosmetic.CombatBar and HD.UI.Battle.ShowAlwaysHeroInfo (the
  heroes' panels). With the four off (`--more` of hd_set_runs.py) the three tests pass in both sets. The bar under the whole HD
  is the subject of `HdPicture_CombatInput_*`; the two sequences were not run there.
- Diff_HeroSpellbook (`hd`, `hdsodsp`): HD's own spell book is another picture (HD.UI.Ext.SpellBook, its Hd* tests); passes without it.
- Diff_LoadGame_StringLadder (`hd`, `hdsodsp`): HD crashes on a save with very long strings (_HD3_.dll +0x9317f, HD.Misc.Misc: a
  write past a page of its own). Ours loads it.
- Diff_AiChooseDestinationObjects (`sodsp`, and with no option): the image throws std::bitset's exception at 0x434838, ours refuses.
- The image or the stand fails with every option off too: Diff_CrashProbe_HighScoreMonsterDefs, Diff_OorBattle_CreaturePanel
  (0x4721d7), Diff_OorBattle_Results (0x619076), Diff_OorCombat_ShooterMissile and _TowerSlot (0x43d74a), Diff_OorCombat_CreatureName150
  (0x440104), Diff_H3m_QuestsSynthetic (in the stand's own code).
- SoD_SP's hero handler 0x100049f0 reads a hero -1 (getMobility) and the game falls: ours goes on after that visit.
- HD.UI.AdvMgr.SkipMapMsgs: a hacked campfire of "resource" 8 or 9 makes the status line read an artifact's or a spell's name
  past the table (0x4f58a5, 0x4f5949, the amount as the row): a wild pointer, HD can crash. Such cases are not compared.
- SoD_SP's hint of a damage spell without a hero on the casting side reads the artifacts of a null hero (0x4e5a02) and faults; ours
  leaves the hint as it was.

**The stand's hooks added by the heavy tests**
- HdPlus=1 keeps 0x473e97 (main ends after the opponent's end of placement) and 0x475b19 (the round's number in the log) too: both
  had been compared by their handlers alone, now in whole battles (Diff_CombatInput, Diff_CombatSequence_Action).
- H3.TextColor is started in an option run (its names, the pixel hook 0x4b4f74): SoD_SP's coloured hints are compared by pixels
  (Diff_CombatInput under `set=sodsp,H3.TextColor=1` and `set=hdsodsp`). Before, the original drew the bare "~Black".
- Diff_LoadGame_Errors: the old versions of the low-Bink cases with the original's version check, as in Diff_LoadGame_OldVersions.

## Whole games at high resolution (2026-12-26)
- On the stand: `H3_HD_OPTIONS=hires=1,hiresmap=1,set=<name>` with a copy of that size (`H3_HD_DIR`), `H3_E2E_DAYS=21`.
- HD's writes that change the computers' logic with the size: ENG 0x4ce744, 0x4ce762 (`getPuzzleOrigin`), 0x52d882, 0x52d89f
  (`matchPuzzle`): the view's centre, 23 and 15 at 1707x1067. Ours reads `ui::Layout()`. Test: `Diff_E2E_AiGrail`.
- `type_record_hide_boat` / `type_record_show_boat` (+0x08: `boat*`): dangling once `game::getNewBoatId` grows the vector.
  save (0x49aba0, 0x49ad40) then writes a byte of freed memory, replay and undo write there (seen: access violations at ENG 0x621a76 and
  0x62167f, inside the heap). HD does not repair it. `nmtest::CompareRecords` moves the pointer to the same boat.
- "A hero that never moves (the original loops)": the cases met were computers standing on their Grail guess, with the dig only logged by
  the stand. With the dig done none is left; if ours refuses so again, the test now runs the image's turn under a watch and fails if it ends.

## Whole games with a human's battles, the network, changed options (2026-12-26)
- Quick combat for a human on the stand: isQuickCombat's readers (game +0x1f69d, the players' +0xe4 words, 0x6987cc) forced for the
  battle only; doCombat 0x4ad160 runs setupCombat itself, its callManager is the battle's open 0x462600, main 0x473a00, close 0x462e40.
  castSpell reads both heroes' sprites (combat manager +0x5404, +0x5408) in quick combat too.
- SoD_SP's single-player options ask game::isMultiplayer on every call: the image's g_remoteOn (0x69959c) must stand while ours runs.
- `HD+.MapRules` (our name) off with HD.Fix.Crit.TextFilesBugs on is no state of the mod: the stand keeps the whole chain of 0x55c2b0,
  HD+'s link (the naga bank's gems) in it. `hd_option_games.py` turns both.
- A whole-game test skips a map whose newMap differs ("skipped: newMap differs"): count it as a difference, not as a pass.
