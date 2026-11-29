# earlySetup texts: loader specification

Date: 2026-10-16. The reference build is ENG SoD 3.2 as launched by HD Mod (`_HD3_Data\Heroes3.exe`, the program
`/Heroes3_ENG_HD.exe` in the database). Addresses are given as **ENG (RUS)**. Function names are the original ones, from homm3-decomp.
A continuation of [traits.md](traits.md): this note describes all loaders of the `earlySetup` chain that are marked (T) and (S) there, as well as
`initializeCampaignMapTraitsTable`.

Sources: instructions and decompilation from a copy of the Ghidra database (both builds), the bytes of both exes, parsing of the installed `H3bitmap.lod`.
In addition, every simple loader was **run instruction by instruction** on an x86 model with fake `H3TextFile`/`H3TextTable` objects
built from the installed real TXT files. The written addresses and the line/cell numbers in the tables below are taken from this run,
not from pseudocode (both builds were checked this way; no two functions write to the same locations).

Tags: **[asm]** — verified against instructions (including the run); **[decomp]** — from pseudocode without line-by-line verification;
**[lod]** — checked on the installed data; **[assumed]** — an assumption.

## 0. Common mechanisms

### 0.1. `ResourceManager::GetText` `0x55bfe0` (`0x55bfc0`) — H3TextFile with a cache

`TTextResource* __fastcall GetText(const char* name)`, `ECX` = name. The ENG and RUS code is the same (up to addresses).
In our code it is `LoadTextFileCached`. **[asm]**
1. The key is `strncpy(key, name, 12)` (`0x618fe0` (`0x618070`)), `key[12] = 0`. Lookup in the cache `0x69e560` (`0x69d590`)
   (`find` `0x55e560` (`0x55e2f0`)). If the item is found, `item->ref++` (`+0x18`) is executed and the item is returned.
2. Otherwise `H3TextFile::Load` `0x55bda0` (`0x55be80`) is called. In ENG a file on disk at the prefix `0x69e528` is checked
   first; RUS has no such branch (see `docs/findings.md`). If there is no file, the "not found" window `GetText`/2 is shown,
   and the function returns `NULL`.
3. If the file is loaded: the key is taken from `item->name` (`+4`), `AddItem` `0x55ddf0` (`0x55db80`) is executed, then
   `ref++`. After the first `GetText` the resource has **`ref = 1`**; every subsequent call with the same key gives `ref + 1`.

The H3TextFile object (`0x30` bytes): `+0x18` — `ref`, `+0x20`/`+0x24` — `begin`/`end` of the vector of `char*` lines.
`Line(i) = begin[i]`, the number of lines is `(end - begin) >> 2` (by the number of `'\r'` in the file, `docs/findings.md`).
The lines are pointers **into the resource buffer**, without copying.

`ResourceManager::GetSpreadsheet` `0x55c2b0` (`0x55c190`) works the same way, except that instead of the H3TextFile loader
it calls `0x55c070` (`0x55c050`). The H3TextTable layout is described in traits.md §0.1. **Every table row always has
at least one cell** (`number of '\t' + 1`), so the "cell vector is empty/NULL" checks in the loaders below never
trigger.

The helper method `TTextResource::GetText(int i)` `0x5cccd0` (`0x5cd0b0`), `__thiscall`, `RET 4`, returns
`begin[i]` without bounds checks. The rest of the code uses this method to read the texts for which the loader saved only
the pointer to the resource (`advevent.txt`, `genrltxt.txt`, etc.).

### 0.2. Common properties of the text loaders

- All functions are `__fastcall` without arguments. The result is a `bool` in `AL`; the upper bytes of `EAX` contain garbage. There are no exceptions.
- **The global with the resource pointer is written before the `NULL` check.** If there is no file, `NULL` ends up there, and the function
  returns `false`. **[asm]**
- Except for three functions (`initializeSeerHutText`, `initializeCampaignMusicTable`, `initializeCampaignMapTraitsTable`),
  **the resource is not released**: pointers straight into its buffer are written to the globals, and the resource stays in the cache with `ref = 1`.
- **The size is not checked anywhere except in `initializeSeerHutText`** (and there the check also does not match what is read).
  If there are fewer lines than needed, the (T) functions read `begin[i]` past the end of the vector (UB: a garbage
  pointer ends up in the global). The (S) functions in this case dereference a garbage row pointer (UB, most likely a crash).
  The number of cells is checked in only four functions (§3.2–3.3), and in two of them the check is always true.
  **Our implementation** must return `false` in such cases,
  as for the trait tables. The real files have enough lines and cells (§9).
- The empty string `""` that the building loaders substitute is the global `0x691260` (`0x690280`) at the end of `.data`
  (zero bytes). The code substitutes exactly this pointer, so the diff test must check the address itself, not only
  the empty contents.
- All pointer arrays are in BSS (`0x69xxxx`–`0x6axxxx`), except `jktext` (`0x68c760`, `.data` with pre-filled fields),
  `crgen`/`xtrainfo` (`0x6912cc`–`0x69168c`, the tail of `.data`, zeros) and the campaign tables (`.data`, §6, §7).
  The end of the raw (initialized) data of `.data`: `0x692000` (`0x691000`).

### 0.3. ENG/RUS differences

The instructions of all functions of this file (`earlySetup`, all loaders, `loadSeerHutTextColumn`, `ResetScores`, `toupper`,
the `atexit` functions, `GetText`/`GetSpreadsheet`) match one to one after address substitution. There is only one difference:
in `initializeHelpText` (23 places), `initializeCampaignMusicTable` (2) and `initializeCampaignMapTraitsTable` (2)
the comparison of a pointer or an offset with the end of an array is done with `JC` in ENG and with `JL` in RUS. All values
are positive and less than `2^31`, so the behavior is the same. **[asm]**

The address shift is not uniform: the text BSS `−0xFE8`, `0x696xxx`/`0x691xxx`/`0x68cxxx`/campaign tables `−0xFE0`,
`0x69fxxx` `−0xFE4`/`−0xFE8`. That is why all RUS addresses below are written out explicitly.

## 1. The order of `earlySetup` `0x4edce0` (`0x4ed9e0`)

`int __fastcall earlySetup(void)`. The table of §1 of traits.md was checked against the instructions of both builds **[asm]**: the order and the addresses
are correct. RUS call sites = ENG − `0x300`.

Before the chain (only what concerns data loading):
1. `[0x6995d0]` (`[0x6985f8]`) ≠ 0 (already initialized) → `return 0`.
2. `0x4ed280(ECX = 0x67f6ec)` (`0x4ecf80`, `0x67e71c`): choice of resource mode 2/3 depending on which data files are present
   (`docs/findings.md`, "LOD set"). Then `initMainClasses` `0x4ee1d0` (`0x4eded0`): here, among other things, it creates
   `highScoreManager` (`new(0x8d4)`, constructor `0x4e9130` (`0x4e8e10`)) and writes the pointer to it to `[0x69941c]`
   (`[0x698444]`); No. 10 needs it. Then `getDesktopInfo`, `readPrefs`, `writePrefs` if necessary; `EBX = 1`.
3. `ResourceManager::SetPath(".\DATA\")` `0x55a800` (`0x55ad60`), string `0x677d88` (`0x676da8`).
4. `ResourceManager::Open(CL = 1, DL = 1, &out)` `0x55a490` (`0x55a9f0`). If it returned `false`,
   `shutDown` `0x4f3d20` (`0x4f3a40`) is called with the text "Files from Heroes III are missing…" when `out == 1`, otherwise with
   "Unable to initialize resources - possible disk problem.".

The `&&` chain (the result of each function is handled by `TEST AL,AL; JZ fail`). **Nothing else is called** between the loaders.

| No. | ENG call site | Function | ENG (RUS) | File | § |
|---|---|---|---|---|---|
| 1 | 4edd65 | initializeGeneralText | 5b9460 (5b9540) | genrltxt.txt (T) | 2 |
| 2 | 4edd72 | initializeCustomCampaignText | 5b9480 (5b9560) | campbttn.txt (T) | 2 |
| 3 | 4edd7f | initializeSeerHutText | 56c6b0 (56c3e0) | seerhut.txt (S) | 5 |
| 4 | 4edd8c | initializeMineEventText | 5b94c0 (5b95a0) | mineevnt.txt (T) | 2 |
| 5–8 | 4edd99…4eddc0 | Adventure/Artifact Event, RandomSign, RandomTavern | 49dd50, 49dd70, 49ddb0, 4b8110 (49de80, 49dea0, 49dee0, 4b8220) | (T) | 2 |
| 9 | 4eddcd | initializeCampaignRegionNames | 5b94f0 (5b95d0) | regions.txt (S) | 3.1 |
| 10 | 4eddda | initializeHighScoreDefaults | 5b9540 (5b9620) | CampHigh.txt (S) | 4 |
| 11–17 | 4edde7…4ede35 | Terrain, AdvObj, Resource, Mine Names, PlayerColors, PrimaryStat, SecondarySkillLevel | 5b9610…5b9760 (5b96f0…5b9840) | (T) | 2 |
| 18 | 4ede42 | initializeCreatureBankTraits | 47a460 (47aae0) | crbanks.txt | traits §7.2 |
| 19 | 4ede4f | initializeCreatureGeneratorNames | 405cb0 (405cd0) | crgen1, crgen4 (T) | 2 |
| 20–23 | 4ede5c…4ede83 | 5–8 **again** | the same | | 2 |
| 24–32 | 4ede90…4edef0 | trait tables (No. 25 — the result is not checked) | | | traits |
| 33–36 | 4edefd…4edf24 | VC, LC Descriptions, TurnDuration, ExtraInfo | 577dd0, 577e00, 577e30, 405d10 (577a70, 577aa0, 577ad0, 405d30) | (T) | 2 |
| 37 | 4edf31 | combatManager::loadWallTraitsTable | 462570 (462b20) | walls.txt | traits §7.5 |
| 38 | 4edf3e | initializeHelpText | 5b9c20 (5b9d00) | Help.txt (S) | 3.4 |
| 39 | 4edf4b | initializeCreatureAnimationTraitsTable | 50ca00 (50c6d0) | cranim.txt | traits §7.6 |
| 40–43 | 4edf58…4edf7f | Neutral, Special Building, Dwelling, TownName | 5b97c0, 5b9850, 5b98e0, 5b9970 (5b98a0, 5b9930, 5b99c0, 5b9a50) | (S) | 3.2–3.3 |
| 44 | 4edf88 | initializeHeroSpecificAbilitiesTable | 4d7410 (4d7120) | HeroSpec.txt | traits §7.7 |
| 45–54 | 4edf91…4edfe2 | HeroBio, Castle, Tavern, Hall, Town, Overview, Hero, **CampaignDialog (S)**, Credits, TentColor | 5b99f0…5b9bf0 (5b9ad0…5b9cd0) | (T) | 2, 3.1 |
| 55 | 4edfeb | initializeWinSetupText | 5fff20 (600150) | jktext.txt (T) | 2.2 |
| 56 | 4edff4 | initializeArrayText | 5ba030 (5ba110) | Arraytxt.txt (T) | 2.3 |
| 57 | 4edffd | initializeCampaignMusicTable | 45de30 (45e3e0) | CmpMusic.txt (T) | 6 |

If at least one function returned `false`, `shutDown("Initialization failed!")` (`0x67f658` (`0x67e678`)) is called
[assumed: it does not return]. The exact addresses of No. 11–17 and No. 45–54 are given in the tables of §2.

After the chain come `NewfullMap::loadObjectTypeTemplates`, `aiInitialize`, `interpretCommandLine`
`0x4f0d20` (`0x4f0a40`). **If `interpretCommandLine` returned 0, `earlySetup` returns 1 immediately**: in that case neither
the rest of the function nor `initializeCampaignMapTraitsTable` is executed, and the flag `[0x6995d0]` is not set. Otherwise next come
`loadAnimHeaders`/`loadSoundHeaders` (on error — `shutDown("Unable to initialize resources…")`), the video check,
`GetSample("button.wav")` → `[0x694df4]`, the cursors, then **`initializeCampaignMapTraitsTable` `0x45dac0` (`0x45e070`)**
(call site `0x4ee1b4` (`0x4edeb4`), **the result is ignored**), `[0x6995d0] = 1`, `return 1`. **[asm]**

## 2. (T) loaders: pointers to H3TextFile lines

All functions in the table work the same way **[asm]**: `res = GetText(name)`, `[global] = res`; `res == NULL` → `false`.
Otherwise `dst[k] = Line(first + k)` for consecutive lines, then `true`. The resource is not released (`ref = 1`).

| Function | ENG (RUS) | File | Resource pointer ENG (RUS) | Lines → `char*` array ENG (RUS) |
|---|---|---|---|---|
| initializeGeneralText | `0x5b9460` (`0x5b9540`) | genrltxt.txt | `0x6a5dc4` (`0x6a4ddc`) | — (resource only; the result is `res != NULL`) |
| initializeCustomCampaignText | `0x5b9480` (`0x5b9560`) | campbttn.txt | `0x6a6ce0` (`0x6a5cf8`) | 1–67 → `0x6a5920` (`0x6a4938`), 67 entries (line 0 is not read) |
| initializeMineEventText | `0x5b94c0` (`0x5b95a0`) | mineevnt.txt | `0x6a5fe4` (`0x6a4ffc`) | 0–7 → `0x6a5e88` (`0x6a4ea0`) |
| initializeAdventureEventText | `0x49dd50` (`0x49de80`) | advevent.txt | `0x696a68` (`0x695a88`) | — (the result is `res != NULL`) |
| initializeArtifactEventText | `0x49dd70` (`0x49dea0`) | artevent.txt | `0x696cc0` (`0x695ce0`) | 0–143 → `0x696a7c` (`0x695a9c`) |
| initializeRandomSignText | `0x49ddb0` (`0x49dee0`) | randsign.txt | `0x696a6c` (`0x695a8c`) | 0–24 → `0x696cc4` (`0x695ce4`) |
| initializeRandomTavernText | `0x4b8110` (`0x4b8220`) | randtvrn.txt | `0x6972e4` (`0x696304`) | 0–255 → `0x696dec` (`0x695e0c`) |
| initializeTerrainNames | `0x5b9610` (`0x5b96f0`) | terrname.txt | `0x6a7774` (`0x6a678c`) | 0–9 → `0x6a5eec` (`0x6a4f04`) |
| initializeAdvObjNames | `0x5b9640` (`0x5b9720`) | objnames.txt | `0x6a6cb0` (`0x6a5cc8`) | 0–231 → `0x6a7a54` (`0x6a6a6c`) |
| initializeResourceNames | `0x5b9680` (`0x5b9760`) | restypes.txt | `0x6a5390` (`0x6a43a8`) | 0–7 → `0x6a5ecc` (`0x6a4ee4`) |
| initializeMineNames | `0x5b96b0` (`0x5b9790`) | minename.txt | `0x6a5438` (`0x6a4450`) | 0–7 → `0x6a7538` (`0x6a6550`) |
| initializePlayerColors | `0x5b96e0` (`0x5b97c0`) | plcolors.txt | `0x6a7584` (`0x6a659c`) | 0–7 → `0x6a7e60` (`0x6a6e78`), see §2.1 |
| initializePrimaryStatNames | `0x5b9730` (`0x5b9810`) | priskill.txt | `0x6a6c5c` (`0x6a5c74`) | 0–3 → `0x6a53f8` (`0x6a4410`) |
| initializeSecondarySkillLevelNames | `0x5b9760` (`0x5b9840`) | skilllev.txt | `0x6a7f68` (`0x6a6f80`) | 0–2 → `0x6a75d8` (`0x6a65f0`); 3–5 → `0x6a5db4` (`0x6a4dcc`) |
| initializeCreatureGeneratorNames | `0x405cb0` (`0x405cd0`) | crgen1.txt, then crgen4.txt | `0x6913a0` (`0x6903c0`); `0x69168c` (`0x6906ac`) | crgen1 0–79 → `0x69154c` (`0x69056c`); crgen4 0–1 → `0x6913a4` (`0x6903c4`) |
| initializeVCDescriptions | `0x577dd0` (`0x577a70`) | vcdesc.txt | `0x69fc84` (`0x69eca0`) | 0–13 → `0x69fbcc` (`0x69ebe8`) |
| initializeLCDescriptions | `0x577e00` (`0x577aa0`) | lcdesc.txt | `0x69fc50` (`0x69ec6c`) | 0–3 → `0x69fc74` (`0x69ec90`) |
| initializeTurnDurationText | `0x577e30` (`0x577ad0`) | turndur.txt | `0x69fb70` (`0x69eb8c`) | 0–10 → `0x69fba0` (`0x69ebbc`) |
| initializeExtraInfoText | `0x405d10` (`0x405d30`) | xtrainfo.txt | `0x6913b8` (`0x6903d8`) | 0–27 → `0x6912cc` (`0x6902ec`) |
| initializeHeroBioText | `0x5b99f0` (`0x5b9ad0`) | HeroBios.txt | `0x6a5820` (`0x6a4838`) | 0–162 → `0x6a6740` (`0x6a5758`) |
| initializeCastleText | `0x5b9a30` (`0x5b9b10`) | CastInfo.txt | `0x6a7770` (`0x6a6788`) | 0–6 → `0x6a5c90` (`0x6a4ca8`) |
| initializeTavernText | `0x5b9a60` (`0x5b9b40`) | TvrnInfo.txt | `0x6a7df8` (`0x6a6e10`) | 0–7 → `0x6a5ea8` (`0x6a4ec0`) |
| initializeHallText | `0x5b9a90` (`0x5b9b70`) | HallInfo.txt | `0x6a5f14` (`0x6a4f2c`) | 0–9 → `0x6a7490` (`0x6a64a8`) |
| initializeTownText | `0x5b9ac0` (`0x5b9ba0`) | TCommand.txt | `0x6a62f8` (`0x6a5310`) | 0–34 → `0x6a5dec` (`0x6a4e04`) |
| initializeOverviewText | `0x5b9b00` (`0x5b9be0`) | Overview.txt | `0x6a75b8` (`0x6a65d0`) | 0–15 → `0x6a7f28` (`0x6a6f40`) |
| initializeHeroText | `0x5b9b30` (`0x5b9c10`) | HeroScrn.txt | `0x6a7830` (`0x6a6848`) | 0–32 → `0x6a807c` (`0x6a7094`) |
| initializeCreditsText | `0x5b9bb0` (`0x5b9c90`) | Credits.txt | `0x6a74b8` (`0x6a64d0`) | line 1 → `0x6a7768` (`0x6a6780`), line 2 → `0x6a776c` (`0x6a6784`) |
| initializeTentColorText | `0x5b9bf0` (`0x5b9cd0`) | TentColr.txt | `0x6a62f4` (`0x6a530c`) | 0–7 → `0x6a7588` (`0x6a65a0`) |

Specifics:
- `initializeCreatureGeneratorNames`: if `crgen4.txt` is not found, `crgen1.txt` has already been loaded and written (`ref = 1`),
  `NULL` ends up in `[0x69168c]`, and the result is `false`.
- Functions 5–8 are called twice (No. 5–8 and No. 20–23). On the second call `GetText` takes the resource from the cache (**`ref` 1 → 2**)
  and writes the same pointers into the globals. At the end of `earlySetup`, `advevent`, `artevent`, `randsign`, `randtvrn` have `ref = 2`.
- `objnames.txt`: No. 12 loads it (`ref = 1`), No. 25 `InitializeAdvObjectTypeTraitsTable` takes the same resource via `GetText`
  (`ref = 2`) and releases it (`ref = 1`). The No. 12 pointers stay valid. For 1-to-1 fidelity the order No. 12 → No. 25 matters.

### 2.1. `initializePlayerColors`: `toupper` directly in the resource buffer

For `i` = 0…7: `p = Line(i)`, `*p = (char)toupper((int)(signed char)*p)` (`MOVSX`, `toupper` CRT `0x61912f`
(`0x6181bf`)), `dst[i] = p`. **The buffer of the cached resource is modified** (all subsequent `GetText("plcolors.txt")` calls see this too).
MSVC 6 `toupper`: if `__lc_handle[LC_CTYPE]` (`0x6ab838` (`0x6aa878`)) == 0 (the C locale), only `'a'..'z'` are changed,
all other bytes (including negative `char` values) are returned unchanged. Otherwise `_toupper_lk` is called. The locale
in the game is C (traits.md §0.2). **[asm]**
- **[lod]** In the Russian `plcolors.txt` all 8 lines start with a lowercase Cyrillic letter (`красный` ("red"), `синий` ("blue"), …), and `toupper`
  **does not change** them. In English data the first Latin letter would become uppercase.

### 2.2. `initializeWinSetupText` `0x5fff20` (`0x600150`) — `jktext.txt`

The pointer to the resource is **not saved anywhere** (the resource simply stays in the cache with `ref = 1`). In `.data` there is an array
of 37 entries of 8 bytes each at `0x68c760` (`0x68b780`): `{u16, u16 — fields from the exe (window/element, not touched); char* text}`.
The loader writes only `text` (`+4`), i.e., the addresses `0x68c764 + 8k` (`0x68b784 + 8k`), `k` = 0…36. **[asm]**

| entries k | jktext lines | section (header line) |
|---|---|---|
| 0–8 | 1–9 | Hero Window (0) |
| 9 | 11 | Overview Window (10) |
| 10–11 | 13–14 | Shipyard Window (12) |
| 12–31 | 16–35 | Thieves Guild Window (15) |
| 32–33 | 37–38 | Tavern Window (36) |
| 34–35 | 40–41 | Town Gate Window (39) |
| 36 | 43 | Blacksmith Window (42) |

44 lines are needed; **[lod]** there are exactly 44.

### 2.3. `initializeArrayText` `0x5ba030` (`0x5ba110`) — `Arraytxt.txt`

The resource pointer is `0x6a60ac` (`0x6a50c4`). Then come 24 blocks of consecutive lines. Exactly one line is skipped between blocks
(the header with the array name); lines 0 and 1 are the file header and the first block header. Each block is written to its own `char*` array. **[asm]**

| # | lines | count | ENG | RUS | header in the file |
|---|---|---|---|---|---|
| 0 | 2–5 | 4 | `0x6a75a8` | `0x6a65c0` | gStatDesc |
| 1 | 7–13 | 7 | `0x6a55f4` | `0x6a460c` | gLuckText |
| 2 | 15–21 | 7 | `0x6a5f18` | `0x6a4f30` | gMoraleText |
| 3 | 23–30 | 8 | `0x6a5900` | `0x6a4918` | gOwnedByColor |
| 4 | 32–41 | 10 | `0x6a7a2c` | `0x6a6a44` | gMonthNames |
| 5 | 43–57 | 15 | `0x6a7778` | `0x6a6790` | gWeekNames |
| 6 | 59–83 | 25 | `0x6a5394` | `0x6a43ac` | cLuckInfo |
| 7 | 85–126 | 42 | `0x6a5824` | `0x6a483c` | cMoraleInfo |
| 8 | 128–135 | 8 | `0x6a7810` | `0x6a6828` | cNewTurn |
| 9 | 137–140 | 4 | `0x6a7dfc` | `0x6a6e14` | cMapSize |
| 10 | 142–146 | 5 | `0x6a7854` | `0x6a686c` | cDifficulty |
| 11 | 148–156 | 9 | `0x6a5cb0` | `0x6a4cc8` | cDirections |
| 12 | 158–167 | 10 | `0x6a5d8c` | `0x6a4da4` | cRumourTerrainDescriptions |
| 13 | 169–172 | 4 | `0x6a77fc` | `0x6a6814` | cPersonality |
| 14 | 174–200 | 27 | `0x6a5c20` | `0x6a4c38` | gArmySizeNames (in the code — a loop in steps of 3) |
| 15 | 202–204 | 3 | `0x6a6540` | `0x6a5558` | const_wise_tree_price_text |
| 16 | 206–208 | 3 | `0x6a7e80` | `0x6a6e98` | HumanCPU |
| 17 | 210–212 | 3 | `0x6a7868` | `0x6a6880` | HandiText |
| 18 | 214–216 | 3 | `0x6a5e7c` | `0x6a4e94` | AGRText |
| 19 | 218–227 | 10 | `0x6a7558` | `0x6a6570` | gTownTypeNames |
| 20 | 229–231 | 3 | `0x6a8100` | `0x6a7118` | NewLoadSave |
| 21 | 233–253 | 21 | `0x6a5cd4` | `0x6a4cec` | Army Speed Names |
| 22 | 255–258 | 4 | `0x6a62fc` | `0x6a5314` | Town Size Names |
| 23 | 260–268 | 9 | `0x6a5dc8` | `0x6a4de0` | Moat Names |

244 pointers in total, 269 lines are needed. **[lod]** The file has 270 lines, the last one is "Insert all data before this line".

## 3. (S) loaders: pointers to H3TextTable cells

The general scheme is the same: `res = GetSpreadsheet(name)`, `[global] = res`, `NULL` → `false`. The resource is not released
(`ref = 1`); pointers to the cells `Cell(r, c)` in the table buffer are written into the arrays. The number of rows is not checked. **[asm]**

### 3.1. Without cell checks

| Function | ENG (RUS) | File | Resource ENG (RUS) | Cells → array ENG (RUS) |
|---|---|---|---|---|
| initializeCampaignRegionNames | `0x5b94f0` (`0x5b95d0`) | regions.txt | `0x6a5c8c` (`0x6a4ca4`) | `Cell(r, 0)`, `r` = 1–23 → `0x6a8020` (`0x6a7038`), 23 entries |
| initializeCampaignDialogText | `0x5b9b70` (`0x5b9c50`) | CampDiag.txt | `0x6a5ec8` (`0x6a4ee0`) | `Cell(r, 1)`, `r` = 0–23 → `0x6a5d28` (`0x6a4d40`), 24 entries (cell 0 is the key `Good1a`…, not read) |

### 3.2. `initializeTownNameText` `0x5b9970` (`0x5b9a50`) — `townname.txt`

The resource is `0x6a7df4` (`0x6a6e0c`) (in the loop the pointer is re-read from the global every time). For `t` = 0…8, `k` = 0…15
(`r = 16t + k`, rows 0–143): if `cells.begin != NULL && ((end − begin) & ~3) > 0` (`TEST EAX,0xFFFFFFFC; JLE`), then
`dst[r] = Cell(r, 0)`, otherwise `dst[r] = ""` (`0x691260`). The array is `0x6a60b0` (`0x6a50c8`), 144 entries. Since a cell
always exists, the `""` branch is unreachable. **[asm]**

### 3.3. Buildings: `Neutral`/`Special`/`Dwelling` — cell count check

| Function | File, resource ENG (RUS) | Rows | "Present" condition | If present | If not |
|---|---|---|---|---|---|
| initializeNeutralBuildingText `0x5b97c0` (`0x5b98a0`) | bldgneut.txt, `0x6a65d0` (`0x6a55e8`) | loop 1: `r` = 0–18; loop 2: `r` = 0–27 | `((end−begin)&~3) > 4`, i.e., **≥ 2 cells** (signed `JLE`) | loop 1: `A[r] = Cell(r,0)` → `0x6a654c` (`0x6a5564`), 19 entries; loop 2: `B[r] = Cell(r,1)` → `0x6a7e8c` (`0x6a6ea4`), 28 entries | `""` into the corresponding element |
| initializeSpecialBuildingText `0x5b9850` (`0x5b9930`) | bldgspec.txt, `0x6a60a8` (`0x6a50c0`) | `r` = 0–109 (10 groups of 11: `r = 11g + k`) | **≥ 2 cells** (`AND AL,0xFC; CMP EAX,4; JLE` — only the low byte is masked, but the difference is a multiple of 4 anyway) | `A[r] = Cell(r,0)` → `0x6a543c` (`0x6a4454`); `B[r] = Cell(r,1)` → `0x6a7874` (`0x6a688c`) | `A[r] = B[r] = ""` |
| initializeDwellingText `0x5b98e0` (`0x5b99c0`) | dwelling.txt, `0x6a62f0` (`0x6a5308`) | `r` = 0–139 (10 groups of 14) | **≥ 1 cell** (`TEST …,0xFFFFFFFC; JLE`) — always true | `A[r] = Cell(r,0)` → `0x6a6310` (`0x6a5328`); `B[r] = Cell(r,1)` → `0x6a6a2c` (`0x6a5a44`) | `A[r] = B[r] = ""` (unreachable) |

- In `Dwelling` the check is **weaker than needed**: for a row with a single cell, `Cell(r,1)` is read past the end of the vector (UB).
- In `Neutral` the names are taken from only 19 rows, while the descriptions are taken from 28.
- After the "present" check, `Special`/`Dwelling` re-read the table pointer from the global. This does not affect the result.
- **[lod]** `bldgneut.txt` 29×2, `bldgspec.txt` 110×3, `dwelling.txt` 140×2: the `""` branch never triggers on the installed data
  (row 15 of bldgneut has an empty `Cell(15,0)`, but it has two cells).

### 3.4. `initializeHelpText` `0x5b9c20` (`0x5b9d00`) — `Help.txt`

The resource is `0x6a7580` (`0x6a6598`). Then come 23 blocks of consecutive rows; exactly 2 rows are skipped between blocks
(an empty one and the window header). Each row `r` of a block gives a pair `{Cell(r,0), Cell(r,1)}` (the hint and the right-click text),
and the pairs are written consecutively with a step of 8. The cells are not checked (≥ 2 are needed). **[asm]**

| # | rows | pairs | ENG | RUS | header (the row before the block) |
|---|---|---|---|---|---|
| 0 | 3–7 | 5 | `0x6a6c88` | `0x6a5ca0` | Main Menu |
| 1 | 10–14 | 5 | `0x6a6c60` | `0x6a5c78` | New Game |
| 2 | 17–261 | 245 | `0x6a6ce8` | `0x6a5d00` | Single Scenario Selection |
| 3 | 264–288 | 25 | `0x6a65d8` | `0x6a55f0` | Multiplayer Selection |
| 4 | 291–317 | 27 | `0x6a5748` | `0x6a4760` | Adventure Map Window |
| 5 | 320–367 | 48 | `0x6a75e8` | `0x6a6600` | System Options |
| 6 | 370–376 | 7 | `0x6a6598` | `0x6a55b0` | Adventure Options |
| 7 | 379–389 | 11 | `0x6a69d0` | `0x6a59e8` | Combat Window |
| 8 | 392–430 | 39 | `0x6a5610` | `0x6a4628` | Combat Options |
| 9 | 433–447 | 15 | `0x6a74c0` | `0x6a64d8` | View Army |
| 10 | 450–460 | 11 | `0x6a5338` | `0x6a4350` | Spell Book |
| 11 | 463–524 | 62 | `0x6a5a30` | `0x6a4a48` | CampaignBrief |
| 12 | 527–550 | 24 | `0x6a5fe8` | `0x6a5000` | CampaignWindow |
| 13 | 553–555 | 3 | `0x6a75c0` | `0x6a65d8` | Recruit |
| 14 | 558–565 | 8 | `0x6a77b8` | `0x6a67d0` | Multiplayer |
| 15 | 568–587 | 20 | `0x6a66a0` | `0x6a56b8` | Sacrifice Window |
| 16 | 590–592 | 3 | `0x6a7838` | `0x6a6850` | Skeleton Transformer |
| 17 | 595–600 | 6 | `0x6a58d0` | `0x6a48e8` | Trade Window |
| 18 | 603–607 | 5 | `0x6a5410` | `0x6a4428` | Give Resource Window |
| 19 | 610–614 | 5 | `0x6a7e10` | `0x6a6e28` | Buy Artifact Window |
| 20 | 617–621 | 5 | `0x6a6cb8` | `0x6a5cd0` | Sell Artifact Window |
| 21 | 624–628 | 5 | `0x6a7f00` | `0x6a6f18` | Sell Creature Window |
| 22 | 631–634 | 4 | `0x6a7e40` | `0x6a6e58` | University Window |

588 pairs in total (1176 pointers). 635 rows are needed; **[lod]** there are 640 of them, with 24 cells each (the rows that are read have ≥ 2).

## 4. `initializeHighScoreDefaults` `0x5b9540` (`0x5b9620`) — `CampHigh.txt` (S)

1. The resource is `0x6a7850` (`0x6a6868`), `NULL` → `false`. The size is not checked (24 rows of 5 cells are needed;
   **[lod]** exactly 24×5).
2. Table A — 11 entries of 16 bytes at `0x6a7f70` (`0x6a6f88`): for `i` = 0…10, `r = 1 + i`,
   `{Cell(r,1), Cell(r,2), Cell(r,3), Cell(r,4)}` (player, "Land", days, score; the header in row 0: `Rank Player Land Days Score`).
3. Table B — 11 × 16 at `0x6a5f34` (`0x6a4f4c`): `r = 13 + i`, the same cells 1–4 (the header in row 12:
   `Rank Player Campaign Days`). Cell 0 (the rank) is not read anywhere.
4. `highScoreManager::resetHighScores(this = [0x69941c])` `0x4e9070` (`0x4e8d50`; RUS global `[0x698444]`), `__thiscall`.
   **`this` is not checked for NULL**; the object is created by `initMainClasses` (§1). Then `return true`.
   The table is not released. **[asm]**

`resetHighScores` (`this` is an object of `0x8d4` bytes):
- `memset(this + 0x38, 0, 0x226 * 4)` — zeroes `this+0x38 … this+0x8CF`.
- For `i` = 0…10 (an entry of `0x64` bytes):
  - `R = this + 0x484 + 0x64*i` ← table A[i]: `strncpy(R+0x00, cell1, 0x29)`, `strncpy(R+0x29, cell2, 0x29)`,
    `*(i32*)(R+0x58) = atoi(cell3)`, `*(i32*)(R+0x54) = atoi(cell4)`;
  - `S = this + 0x38 + 0x64*i` ← table B[i]: the same way (`S+0x00`, `S+0x29`, `S+0x58` = atoi(days), `S+0x54` = atoi(score)).
  - `strncpy` of 0x29 (41) bytes: a string of length ≥ 41 is left without a terminating null, and a shorter one is padded with zeros.
    `atoi` is CRT `0x6184d9` (`0x617569`); ours is `h3::Atoi`.
- The whole range `this+0x38 … this+0x8CF` is fully defined after the call, so it can be compared byte by byte.

## 5. `initializeSeerHutText` `0x56c6b0` (`0x56c3e0`) — `seerhut.txt` (S)

`bool __fastcall`, with an SEH frame (`std::string` in a temporary variable). **[asm]**
1. `t = GetSpreadsheet("seerhut.txt")`. `NULL` → `false`. **The resource pointer is not written to a global.**
2. If `t->rows.begin == NULL || ((end − begin) & ~3) < 0xF0` (**fewer than 60 rows**) → `return false` **without
   releasing** (the resource stays in the cache with `ref = 1`, a leak).
3. `loadSeerHutTextColumn(table, dst, column)` `0x56c3f0` (`0x56c120`) (`__fastcall`: `ECX` = table, `EDX` = `dst`,
   the column on the stack, `RET 4`) is called 6 times in this order: for `k` = 0…2 first
   `(Seer[k] = 0x69f148 + 0x340*k (0x69e160 + …), column 1+k)`, then `(Guard[k] = 0x69e788 + 0x340*k (0x69d7a0 + …), column 4+k)`.
   The arrays `Seer[3]` and `Guard[3]` (BSS) are adjacent: `0x69e788 … 0x69fb07` (`0x69d7a0 … 0x69eb1f`).
4. Hut names: for `r` = 50, 51, … while `r < Rows()` (the number of rows is recomputed on every iteration; with `begin == NULL`
   it is 0): `s = Cell(r, 0)`; if `s[0] != '\0' && s[0] != ' '`, then `names.insert(names.end(), 1, std::string(s))`.
   `names` is a VC6 `std::vector<std::string>` at `0x69fb08` (`0x69eb20`): `+4` begin `0x69fb0c` (`0x69eb24`),
   `+8` end `0x69fb10` (`0x69eb28`), `+0xC` capacity. Functions: `basic_string::assign(const char*, n)` `0x404180` (`0x404140`),
   `vector<string>::insert(pos, n, const string&)` `0x4af250` (`0x4af380`). The temporary string is destroyed according to the VC6
   rules: the reference counter is in the byte `ptr[-1]`, freeing is done via `operator delete` `0x60b0f0` (`0x60a190`).
   **The vector is not cleared**: on a repeated call the names are added once more.
5. The table is released (`vEraseFromResourceManager`, ref 1 → 0, removal from the cache). `return true`.

**`TSeerHutTextColumn`** (`0x340` bytes = 52 VC6 `std::string` strings of `0x10` each: `{u8 allocator; char* ptr; u32 len;
u32 res}`). `loadSeerHutTextColumn` does an `assign` (for some strings it is unrolled in the code as `_Grow` + copy + `_Eos`,
with the same result) into the following fields:

| seerhut row `r` | structure field (`std::string` No.) | meaning (cell 0 of the row) |
|---|---|---|
| 1 | `+0x320` (No. 50) | "Seer Empty Text" |
| 2–46 | `+0x10*(r+3)`, i.e., `+0x50 … +0x310` (No. 5–49) | 9 quest types × 5 texts: type `q` = 1…9 — rows `5q−3 … 5q+1` (condition, progress, completed, hint, log) |
| 47 | `+0x330` (No. 51) | "Time limit" |
| — | `+0x00 … +0x4F` (No. 0–4) | **not written** (quest type 0) |

The column in every row is `Cell(r, column)`.

Row 0 (the header) and rows 48–49 are not read. The number of cells is not checked: rows 1–47 need ≥ 7 cells (columns 1–6),
otherwise UB. **The "≥ 60 rows" check is unrelated to what is read**: a file with 48–59 rows is rejected although it has enough data.
**[lod]** 98 rows: 0–47 with 7 cells each, 48–97 with 4 or 1 cells. There are 48 names (rows 50–97); none is skipped.

## 6. `initializeCampaignMusicTable` `0x45de30` (`0x45e3e0`) — `CmpMusic.txt` (T)

The campaign music table in `.data`: 49 entries of 8 bytes each at `0x66c090` (`0x66b0b0`): `{char* file — a ready-made exe pointer
to the track name (`CampainMusic01`…); char* name — written by the loader}`. The `name` field is at `0x66c094 + 8i` (`0x66b0b4 + 8i`);
the loop runs while the address is less than `0x66c21c` (`0x66b23c`). **[asm]**
1. `res = GetText("CmpMusic.txt")`, a local "holder" `{res, owns = res != NULL}`. `NULL` → `false`.
2. The size `n = Σ_{i=0..48} (strlen(Line(i)) + 1)`.
3. The pool is a function-static variable: the guard is bit 0 of the byte `0x694e68` (`0x693e88`). **Only on the first call**:
   `p = operator new(n)` `0x617492` (`0x616532`), the ownership flag `0x694e70` (`0x693e90`) = `p != NULL`,
   the pointer `0x694e74` (`0x693e94`) = `p`, `atexit(0x45df90 (0x45e540))` (`atexit` `0x617f03` (`0x616fa3`); the function
   does `delete p` if the flag is set). On repeated calls **the size is not recomputed**: the old pool is used
   (UB if the lines have become longer).
4. `[0x694e74] == NULL` → release the resource, `false`.
5. For `i` = 0…48 the line `Line(i)` is copied into the pool together with its `'\0'`, `name[i]` = the address of the copy, and the cursor advances by
   `strlen + 1` (i.e., the pool is the strings back to back).
6. Release the resource (`ref 1 → 0`, removal from the cache), `true`.

**[lod]** Exactly 49 lines (`CampainMusic01` … `CampainMusic11`, the names are not translated), the pool is 547 bytes.

## 7. `initializeCampaignMapTraitsTable` `0x45dac0` (`0x45e070`) — `camptext.txt` (T)

Called after the chain; the result is ignored (§1). Data **[asm]**:
- The table of 21 campaigns: the pointer `[0x663688]` (`[0x6626a8]`) = `0x663538` (`0x662558`), entry size `0x10`:
  `{+0 char* name — written by the loader; +4 char* background (`G1_bg.pcx`…); +8 i32 number of scenarios; +0xC pointer to the scenarios}`.
  The number of scenarios per campaign: 0, 3, 4, 3, 7, 4, 3, 3, 4, 4, 4, 4, 3, 8, 4, 5, 4, 4, 4, 12, 4 (sum 91).
- The scenario arrays are taken from the `.rdata` table `0x63bc50 … 0x63bca4` (`0x63ac30 … 0x63ac84`), 21 pointers (the same
  values as `+0xC`; campaign 0 has `NULL`). A scenario entry is `0x6c` bytes; the loader writes only `+0 char* name`.
  The arrays are adjacent, starting at `0x660eb8` (`0x65fed8`).
- The "owning pointer" to the pool is a static variable: the guard is bit 0 of the byte `0x694e48` (`0x693e68`); the flag is `0x694e50`
  (`0x693e70`), the pointer is `0x694e54` (`0x693e74`), `atexit(0x45ddd0 (0x45e380))` (`delete` if the flag is set).

Algorithm:
1. On the first call (even before `GetText`): `flag = 0`, `ptr = 0`, `atexit`.
2. `res = GetText("camptext.txt")`, the holder `{res, owns}`. `NULL` → `false`.
3. Size computation (`i` is the line number, starting at 1):
   - for each campaign `c` = 0…20 with `count[c] > 0` (signed comparison): `n += strlen(Line(i)) + 1; i++` — the names;
   - then again for each campaign `c` = 0…20 with `count[c] > 0`: **skip empty lines** (`while strlen(Line(i)) == 0: i++`),
     **skip one non-empty line** (the header `//… Region Names`), then `count[c]` lines: `n += strlen + 1; i++`.
4. `q = operator new(n)` — **on every call**. If `q != ptr`: if the flag is set, `delete ptr`, then
   `flag = (q != NULL)`; if `q == ptr` and `q != NULL`, then `flag = 1`. Then `ptr = q`. When `q == NULL` the old pool has already been
   freed and the pointers in the tables are "dangling": release the resource and return `false`.
5. Copying with the same traversal: the names → `*(char**)(0x663538 + 0x10*c)` (`0x662558`). **The address is fixed**, whereas
   `count` is read via the pointer `[0x663688]`. In the exe they coincide. The scenario names →
   `*(char**)(scen[c] + 0x6c*k)`, `k` = 0…`count[c]`−1 (here the comparison is unsigned). Each line is copied into the pool
   together with its `'\0'`; the pointers go consecutively.
6. Release the resource, `true`.

- Campaign 0 (`count = 0`) keeps its previous name (`NULL` from the exe).
- Skipping empty lines is not bounded by anything: if the file ends with empty lines, reading goes past the end of the vector (UB).
- **[lod]** 172 lines: 0 — `//Campaign Map Names`, 1–20 — the names, then for each campaign 2 empty lines,
  a header and the scenario names. The last line read is 171, the pool is 1650 bytes, 20 + 91 pointers are written.

## 8. HD Mod (ENG patch addresses)

- `ResourceManager::GetText` `0x55bfe0` — **HiHook HD.SoD (#63)**. `GetSpreadsheet` `0x55c2b0` — HiHook HD+ (#1698)
  and HD.SoD (#62) (traits.md §8). **All** loaders of this file go through these two functions. What the hooks do
  is unknown (they may substitute texts from the HD packs). The harness works without HD.
- There are no patches inside the loaders themselves. In `earlySetup` there are patches at the addresses `0x4edd1b` (HD.MCR, the settings block),
  `0x4ee010` (LoHook wzx_HW, right after a successful chain), `0x4ee036`/`0x4ee06f`/`0x4ee0d1` (HD.SoD, after the chain).
- `toupper` and `atoi` are not patched.

## 9. How many lines are needed and how many there are in the installed data (H3bitmap.lod, RUS)

| File | Needed (lines × cells) | Present | Check in the code |
|---|---|---|---|
| genrltxt / advevent | — | 765 / 191 | none (only `NULL`) |
| campbttn | 68 | 68 | none |
| seerhut | 48 × 7 (names — as many as there are) | 98 | ≥ 60 rows |
| mineevnt, restypes, minename, plcolors, TvrnInfo, TentColr | 8 | 8 | none |
| artevent / randsign / randtvrn | 144 / 25 / 256 | 144 / 25 / 354 | none |
| regions | 24 × 1 | 24 × 4 | none |
| CampHigh | 24 × 5 | 24 × 5 | none |
| terrname / objnames / priskill / skilllev | 10 / 232 / 4 / 6 | 10 / 232 / 4 / 6 | none |
| crgen1 / crgen4 | 80 / 2 | 80 / 2 | none |
| vcdesc / lcdesc / turndur / xtrainfo | 14 / 4 / 11 / 28 | 14 / 4 / 11 / 28 | none |
| Help | 635 × 2 | 640 × 24 | none |
| bldgneut / bldgspec / dwelling / townname | 28 × 2 / 110 × 2 / 140 × 2 / 144 × 1 | 29×2 / 110×3 / 140×2 / 144×1 | cells: §3.3 |
| HeroBios / CastInfo / HallInfo / TCommand / Overview / HeroScrn | 163 / 7 / 10 / 35 / 16 / 33 | 163 / 7 / 10 / 36 / 16 / 33 | none |
| CampDiag | 24 × 2 | 24 × 2 | none |
| Credits | 3 | 3 | none |
| jktext / Arraytxt | 44 / 269 | 44 / 270 | none |
| CmpMusic | 49 | 49 | none |
| camptext | according to `count` + empty lines (up to 171) | 172 | none |

Almost all files have exactly the length that the code reads. All TXT files end with `\r\n`.

## 10. Resource cache after `earlySetup`

- Remain with `ref = 1` (T): genrltxt, campbttn, mineevnt, terrname, objnames (back to 1 after No. 25), restypes, minename,
  plcolors (with modified first bytes), priskill, skilllev, crgen1, crgen4, vcdesc, lcdesc, turndur, xtrainfo,
  HeroBios, CastInfo, TvrnInfo, HallInfo, TCommand, Overview, HeroScrn, Credits, TentColr, jktext, Arraytxt.
- With `ref = 2` (T): advevent, artevent, randsign, randtvrn.
- Remain with `ref = 1` (S): regions, CampHigh, Help, bldgneut, bldgspec, dwelling, townname, CampDiag
  (and also walls.txt and HeroSpec.txt from traits.md).
- Removed: seerhut (if ≥ 60 rows), CmpMusic, camptext (and the trait tables of traits.md §2–§7).

## 11. Diff tests: what to prepare

The preparation is the same as for the trait tables: `ref::InitRefLods`, `ref::InitRefResourceManager`, `ref::SetRefMode(3)`,
intercepting the "not found" window as in `Diff_Loaders`. Our side is `LoadTextFileCached` / `LoadTextTable` on the same
`LodSet`; the result is a structure with arrays of `const char*` into our buffers. The call: `ref::CallFast<uint8_t>(ref::Addr{ENG, RUS})`,
1 is expected.

What to compare:
1. **The resource global** is the same object that lies in the cache under this key (`ref::RefCacheItems()`), and `*(int*)(item+0x18)`
   matches our `ref`.
2. **Pointer arrays** — by content (`strcmp` with our `Line(i)`/`Cell(r,c)`), and also that the pointer lies
   inside the buffer of exactly this resource. For the buildings' `""` — equality to the address `0x691260` (`0x690280`).
3. **Order and repeats.** Call 5–8 twice and check `ref = 2`. Call No. 12, then
   `InitializeAdvObjectTypeTraitsTable` (`CallFast<void>`) and check that `objnames.txt` has `ref = 1` and that the No. 12 pointers
   have not changed.
4. **PlayerColors** — the first byte of each of the 8 lines in the image's resource buffer equals ours (our implementation must modify
   its cached text the same way: only `a..z`).
5. **HighScore** — before the call, allocate a zeroed buffer of `0x8d4` bytes and write its address to `[0x69941c]`
   (`[0x698444]`). Without this, `resetHighScores(NULL)` writes at address `0x38` and the harness crashes. Compare the bytes
   `+0x38 … +0x8CF` and both pointer tables (`0x6a7f70`, `0x6a5f34`, 11 × 16 each). After the test, reset the global to 0.
6. **SeerHut** — 6 × 52 VC6 strings (`ptr`/`len` at `+4`/`+8` of each `0x10` entry, the contents via `ptr`; strings
   0–4 of each column are empty) and the names vector (`(end − begin) / 0x10` strings, the contents of each). Each call adds
   another 48 names: compare the increment. `seerhut.txt` is removed from the cache after the call.
7. **Music** — the 49 `name` pointers and the pool layout (`name[i] − name[0]` = the sum of `strlen+1`); `CmpMusic.txt` is removed
   from the cache. The pool is allocated once per process (guard `0x694e68`); on a repeated call the addresses are the same.
8. **MapTraits** — 20 names (campaign 0 keeps its original value), 91 scenario names (`+0` of the `0x6c` entries),
   the pool layout. The pool is allocated on every call, the old one is freed. `camptext.txt` is removed from the cache.
9. **WinSetup** — the 37 pointers at `+4` of the `0x68c760` entries; the `+0` fields of the entries have not changed. There is no resource global; `jktext.txt`
   is in the cache with `ref = 1`.

Isolation: the resources stay in the image's cache, and a repeated run in the same process gives `ref + 1`. One must either compare
increments, or, after the test, release the held resources (`CallThis<void>(vtable[1], item)`) until they are removed from the cache.
The pointers in the image's globals are "dangling" after that — this is fine as long as they are not read after the release.

**Synthetic inputs (ENG only, files on disk at the prefix `0x69e528`)** — without UB:
- `bldgneut.txt`/`bldgspec.txt` with rows without `'\t'` → `""` in both arrays;
- `plcolors.txt` with lowercase Latin, Cyrillic and other first bytes;
- `seerhut.txt`: 59 rows → `false`, the resource stays in the cache (`ref = 1`), the globals are untouched; names with a leading space
  and empty names → skipped; fewer or more than 48 names;
- `camptext.txt` with a varying number of empty lines between blocks and with empty lines in place of campaign names (they
  are copied as `""`; empty lines are skipped only before a block header);
- `CampHigh.txt` with names of ≥ 41 characters (`strncpy` without a null), negative and malformed numbers.

The "file not found" branch (`false`, resource global = `NULL`) cannot be checked on the reference build: the name is hard-coded, and the file is in the LOD.
It is enough to cover it with a unit test on our side; `GetText`/`GetSpreadsheet` itself with a missing name is already verified by
`Diff_Loaders`.

Do not test (UB): short files for all loaders except seerhut (§0.2); `dwelling.txt` with one cell per row;
`camptext.txt` ending with empty lines; a repeated `CmpMusic` with longer lines.

## 12. Recommendations for the implementation

- Store the texts as pointers into held cache resources (`ref = 1`), not as copies — the same way as walls and
  hero specialties. For the seer huts and the two campaign tables copies are needed (`std::string`/pool), and the resource is released.
- `PlayerColors`: modify the first byte **in the buffer of the cached resource** (ASCII `a..z` → `A..Z`).
- Keep the call order of §1 completely, including the repeated call of 5–8 (because of `ref`).
- Size checks: for 1-to-1 fidelity reproduce the `≥ 60` check of seerhut and the cell checks of §3.3; in all other cases, when there are not enough
  lines/cells, return `false` (the original has UB there).

## Open questions

- What do the hooks HD.SoD #63 on `GetText` and #62/HD+ #1698 on `GetSpreadsheet` do (§8)? The "with HD" reference for all texts
  depends on this (for example, substituting `Help.txt`/`genrltxt.txt` from the HD packs).
- The process locale under HD (it affects `toupper` in `PlayerColors`): if HD or plugins call `setlocale` of the game's CRT,
  the Cyrillic in `plcolors.txt` may become uppercase. In the harness the locale is C.
- `shutDown` `0x4f3d20` (`0x4f3a40`) — does it never return? For the implementation this does not matter (an initialization error).
- Where are the fields `+0x00 … +0x4F` of `TSeerHutTextColumn` (quest type 0) used? For the loader this does not matter.
