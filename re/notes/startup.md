# Startup outside the data chain: earlySetup's preferences, archives and command line

A continuation of [texts.md](texts.md) §1 (the order of `earlySetup`). Reference: GOG `HEROES3.EXE`
(homm3-decomp `src/kb.cpp`, `src/misc.cpp`, `src/resourcemanager.cpp`), checked against the instructions **[asm]**.
GOG addresses first, ENG HD in parentheses.

## 1. earlySetup 0x4ed650 (0x4edce0) in the GOG build

1. `g_earlySetupDone` 0x699580 (0x6995d0) set → `return 0`.
2. `initLogFile(".\\")` — `0x5bc690`, the shared empty body (ENG HD calls the mode selection `0x4ed280` here instead:
   **GOG has no resource-mode selection**, the mode stays what the image holds).
3. `initMainClasses` 0x4edb40 (12 managers).
4. `desktopOk = getDesktopInfo()` 0x601460: `GetDC(0)`, `GetDeviceCaps` BITSPIXEL/HORZRES/VERTRES into
   0x68c870/74/78, `ReleaseDC`; result `bpp == 16`; no DC → 0 and nothing stored.
5. `readPrefs` (§2). If `!g_config.window.fullScreen && !desktopOk`: `fullScreen = 1`, `writePrefs`.
6. `ResourceManager::SetPath(".\\DATA\\")` 0x55a5c0: `_fullpath(buf, path, 260)`, `g_resourcePath` (std::string
   0x69e4f0) = buf.
7. `ResourceManager::Open(1, 1, &err)` 0x55a250 (§3). False → `shutDown(err == 1 ? "Files from Heroes III are
   missing.   Please reinstall Heroes III." : "Unable to initialize resources - possible disk problem.")`.
8. The 57-step data chain (texts.md §1) → `shutDown("Initialization failed!")`.
9. `g_game->worldMap.loadObjectTypeTemplates()` 0x505da0, `aiInitialize` 0x4340e0.
10. `interpretCommandLine` 0x4f0690 (§4); it always returns 1.
11. `g_cdDriveNumber` 0x69957c = `setupCDDrive()` 0x50c1c0 — patched in GOG to `return 7` (no CD required).
12. `loadAnimHeaders` 0x598210, `loadSoundHeaders` 0x5984a0 → `shutDown("Unable to initialize resources…")`.
13. The CD video scans are jumped over (GOG patch at 0x4ed9df).
14. `button::s_clickSample` 0x694da4 = `GetSample("button.wav")`; initVars, inlined: null sample 0x699258/0x69925c = 0,
    `g_gameCommand` 0x6976d8 = −1, `g_palette` 0x6985bc = 0, `game+0x4e678` = 0, `strcpy(game+0x1f6d9, "test.h3m")`,
    `game+0x1f841` = 0, timers 0x698998 (40 bytes) = 0, `g_inSetup` 0x698400 = 0, `LoadMenu` 0x6e/0x70 (0x6f/0x71 with
    the cheat menus) into 0x6989e4/0x6989e8, `initializeCampaignMapTraitsTable` 0x45dee0; `g_earlySetupDone = 1`.

## 2. Preferences (`src/h3/game/prefs.*`, `Diff_Prefs`)

`g_config` 0x698758 (0x6987a8), 212 bytes, layout in `prefs.h`. Registry key
`HKLM\SOFTWARE\New World Computing\Heroes of Might and Magic® III\1.0`.

- `readPrefs` 0x50b750: `memset(g_config, 0, 212)`, `readPrefsFromRegistry`, `sprintf` of `RMT%sRC.BIN`,
  `RMT%sRD.BIN`, `RMT%sSC.BIN` with the system ID, then a jump to `writePrefsToRegistry`.
- `readPrefsFromRegistry` 0x50b7b0: `RegCreateKeyA`; failure → only `checkConfigFile`. "Show Intro" (own size 4, no
  type pointer; missing → written as 1). "Music Volume" is queried twice: a failed first query → `memset`,
  `setGameDefaults`, `RegCloseKey`, `writePrefsToRegistry` and return (**no** `checkConfigFile`). All other queries
  share one size variable that is never reset except before "Unique System ID" (4; then `name[3] = 0`), "Network
  Default Name" (**31 for a 21-byte field**: up to ten bytes land in the globals after `g_config`) and "Autosave" (4).
  A value of another size changes the size variable for the following queries (Win32 returns the needed size on
  `ERROR_MORE_DATA`). AppPath: `getcwd(local, 260) + "\\"`; a failed query or a different `_strcmpi` → copied and
  written. CDDrive is queried (350) and then **GOG patch: only the first four bytes of AppPath are copied over it**
  (ENG/RUS: the whole string). The window position is clamped to `desktop − 800×600` and to 0.
- `setGameDefaults` 0x50b4d0, `setDefaultCombatOptions` 0x50b700, `checkConfigFile` 0x50b260 (masks, ranges,
  `strlen(name) < 3` → a new ID), `writePrefsToRegistry` 0x50be10 (opens with `KEY_ALL_ACCESS`; "Unique System ID"
  is REG_SZ of 4 bytes, "Network Default Name" REG_SZ of 21).
- `generateUniqueSystemID` (inlined twice): `v = rand()%999999+1 + timeGetTime()`; `name[2] = chars[v % 36]`;
  `v += …`; `name[1] = chars[v % 36]`; `v += …`; `name[0] = v % 26 + 'A'`. Signed remainders: a negative sum indexes
  the 35 bytes before the alphabet string, i.e. the zero-padded 64-byte slot of the registry key string.
- Undefined in the original: a "Show Intro" value shorter than 4 bytes keeps stack bytes; a current directory longer
  than 259 characters leaves the local path uninitialized.

## 3. ResourceManager::Open 0x55a250 (0x55a490) (`LodSet::OpenArchives`, `Diff_ResourceOpen`)

For the sprite list, then the bitmap list of the current mode (table 0x559760): `H3Lod::Load(g_resourcePath + name,
0)` for each archive in list order. The first failure throws: code 1 when the archive is h3sprite.lod (index 1) in the
sprite list or h3bitmap.lod (index 0) in the bitmap list, otherwise 0; the result is false with the code. Archives
opened before stay open (the cleanup vector reserved for 8 entries is never filled). `H3Lod::Load` fails only when
`fopen` fails.

## 4. interpretCommandLine 0x4f0690 (0x4f0d20) (`src/h3/game/command_line.*`, `Diff_CommandLine`)

Resets `g_screenScroll` 0x6783d8 = 1, `g_blackoutPlayer` 0x6993dc = 1, `g_mPlayer` (byte) 0x699550, `g_useWaveout`
0x698a38, `g_debugLevel` 0x6989c8, `g_noSound` 0x699290, `g_limitPlayer` 0x6994f0 = 0; `strcpy(g_mapName 0x6993e0,
genrltxt line 101)`; `_strupr(g_commandLine)`; then one scan (homm3-decomp's description is exact). The usage text is
genrltxt line 444. `/NWCGRAIL` needs `i + 8 < length` (the whole word, nothing after it).

## 5. Tests

- `Diff_Prefs` (4000 random registries in H3_FULL): `readPrefs` (+ `writePrefs` every fifth run) with the image's
  advapi32, `GetCurrentDirectoryA` and `timeGetTime` imports redirected to one fake (`tests/difftest/prefs_stand.h`).
- `Diff_CommandLine` (20000 command lines): the general text is a stand-in object; `shutDown` is patched to record.
- `Diff_ResourceOpen` (800 runs): LOD files present/missing/directories in a temporary directory; the image's
  `CreateFileA` logs the attempts; its 8 H3Lod objects are re-created per run and restored afterwards.
- `Diff_EarlySetupPrelude` (GOG only, 1200 runs): the image's earlySetup itself, with initMainClasses patched to
  return and the instruction after Open patched to the epilogue; the desktop (`GetDC`/`GetDeviceCaps`) and
  `GetFullPathNameA` go to the fake too.
- **A throw inside the image kills the stand**: the image is not a registered module, so the OS rejects its SEH
  handlers. `tests/difftest/throw_catch.h` patches the image's `_CxxThrowException` (GOG 0x617547) to a stub that
  records the thrown object's first dword and returns to the caller set up by `CallCatching` (FS:[0] restored, the
  thrower's frames dropped without destructors). Usable where the catch is simple to emulate (Open: the code goes
  to `*error`, the result is false).
- The startup tests must put back what they change in the image: the preference globals (`g_regAppPath` and others)
  and `g_resourcePath` (ResourceManager's loaders try `g_resourcePath + name` on disk first). Leaving a temporary
  directory there made a later `Diff_NewMapTail_UserMaps` crash in the sampled suite.

## 6. earlySetup end to end (`EarlySetup`, `Diff_EarlySetup`)

`EarlySetup` (`src/h3/game/startup.*`) runs earlySetup as the GOG build does (instruction order from the asm of
0x4ed650): the latch; initMainClasses (the host: the twelve managers are the caller's objects); the prelude (§1-3); the
57-step chain (`LoadEarlySetupData` without the map traits) — a failure is shutDown("Initialization failed!");
`g_game->worldMap.loadObjectTypeTemplates()` into the new game's empty lists; aiInitialize 0x4340e0:
`type_AI_player::init(i)` is only `m_team = i` (an inline store in the loop) for the eight AI players, then
initializeArtifactEffects; interpretCommandLine (its usage text goes to shutDown; it always returns 1, so earlySetup's
`return 1` after a 0 never happens); setupCDDrive (GOG: `return 7`); loadAnimHeaders and loadSoundHeaders, each failure
shutDown("Unable to initialize resources…"); the CD video scan (GOG: `JMP` at 0x4ed9df over it; it would only run for
a drive other than 0 and 7); `button::s_clickSample = GetSample("button.wav")` (0x55c720); initVars inlined: 0x699258
and 0x69925c := 0, g_gameCommand := -1, g_palette := 0, game +0x4e678 := 0, `strcpy(game + 0x1f6d9, "test.h3m")`,
game +0x1f841 := 0, the timers 0x698998 (10 dwords) := 0, g_inSetup := 0, `LoadMenuA(g_instance 0x6995b4, 0x6e / 0x70)`
(0x6f / 0x71 when g_cheatMenus 0x698a34 is set: interpretCommandLine sets it for /NWCGRAIL) into 0x6989e4 / 0x6989e8,
initializeCampaignMapTraitsTable 0x45dee0; the latch := 1 (EBX, 1 on both paths after readPrefs). A shutDown does not
return in the original: the model stops there.

`Diff_EarlySetup` (GOG): the image's earlySetup whole on the stand. initMainClasses jumps to a stub that points g_game
at a fresh game object (game::game) and g_highScoreManager at a zeroed 0x8d4-byte object (the data chain fills its
default scores); the art masks/combinations static constructors and the sound slot table initializer run first;
shutDown records; ResourceManager::Open goes through the catching trampoline; the registry, desktop, current directory
and _fullpath through `prefstand::FakeHost` (cwd = the game directory, which is also the process's directory during
the call); LoadMenuA returns 0x4d000 + id; MessageBoxA is stubbed. Compared: the result, the registry calls and
values, the preference, desktop and path globals, the open archives, the fresh game's 232 template lists, the AI teams,
the artifact effect counts, the command line globals, the CD drive, the video directories, the click sample, initVars'
globals and the latch. Every image global it changes is put back (the tables the image's chain allocates leak).
