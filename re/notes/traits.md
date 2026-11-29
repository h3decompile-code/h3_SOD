# Game data tables (traits): loader specification

Date: 2026-10-16. Reference build — ENG SoD 3.2 as launched by HD Mod (`_HD3_Data\Heroes3.exe`, program
`/Heroes3_ENG_HD.exe` in the database). Addresses are given as **ENG (RUS)**. Function names are original, from homm3-decomp.
Sources: decompilation and disassembly of a copy of the Ghidra database (both builds), bytes of both exes, parsing of `H3bitmap.lod`.
Tags: **[asm]** — checked against the instructions; **[decomp]** — from pseudocode without line-by-line checking; **[lod]** — verified
on the installed data; **[assumed]** — assumption.

The model of an already finished table is creatures (`InitializeCreatureTypeTraitsTable` `0x47abc0` (`0x47b240`), section
"Game data" in `docs/findings.md`). The other loaders are built the same way. Below come first the common mechanisms,
then the five main tables, then the remaining loaders and the diff test plan.

## 0. Common mechanisms

### 0.1. TXT table

- Loading — `ResourceManager::GetSpreadsheet` `0x55c2b0` (`0x55c190`) (in the database — `H3TextTable::Load`), `__fastcall`,
  `ECX` = name. This is a cached loader, and we already have it: `LoadTextTable`. On failure a "not found" window is shown,
  and the function returns `NULL`. Release — vtable slot 1 (`vEraseFromResourceManager`, `CALL [EDX+4]`): `ref--`,
  at 0 the entry is removed from the cache. **[asm]**
- The table rows are a `std::vector<row*>` at offsets `+0x20` (begin) and `+0x24` (end) of the object. A row is a vector of
  `char*`; cell `c` of row `r` = `begin[r]->first[c]`. The number of rows equals the number of `'\r'` characters in the file.
- The **size check** is the same in all loaders: `begin != NULL && ((end - begin) & ~3) >= 4*N`, i.e.
  "at least N rows". In our terms this is `Rows() >= N`. If the table is empty (`begin == NULL`), the check also
  fails. The minimum N is specific to each table (see below). **[asm]**
- **Row length is not checked.** If a row has fewer cells than needed, the original reads past the end of the vector (UB). Our
  code returns `false` in this case, as in `LoadCreatureTable`. In the real files all the needed rows are complete **[lod]**.
- Numbers are parsed by the CRT `atoi` `0x6184d9` (`0x617569`); ours is `h3::Atoi`. Writing into a smaller field simply
  truncates the value (`(char)`, `(short)`).
- **Flag cell** (artifact slots, spell schools): value 0 if the first byte of the cell is `'\0'` or `' '`,
  and 1 for any other first byte (`x`, `X`, `-`, etc.). **[asm]**

### 0.2. `atof`

MSVC 6 CRT `atof` `0x619366` (`0x6183f6`): skips whitespace characters using the ctype table (`isspace`, C locale),
then calls `_fltin2` `0x620d97` (`0x61fe37`) → `__strgtold12` `0x6258ff` (`0x62499f`) → rounding of the 12-byte
long double to double. The decimal separator is taken from `__decimal_point` of the C locale, i.e. `'.'`.
`setlocale` is called only from `std::_Locinfo` (ctor/dtor), and that immediately restores the previous locale, so
the separator is always `'.'`. Where it is used: hero classes (aggression) and creature animations. **[asm]**

- **Important for RUS data [lod]:** in the Russian `hctraits.txt` aggression is written with a comma (`1,00`, `0,80`, `1,20`…).
  `atof` stops at the comma, so the result is 1.0 for values `1,xx` and 0.0 for `0,xx`. In the test harness (without HD)
  the reference gives exactly these numbers.
- For 1-to-1 we need `h3::Atof`: a port of `__strgtold12`/`_ld12tod` or a careful wrapper over `strtod` in the C locale,
  verified by a diff test against `0x619366` on random strings (like `Diff_Crt_Atoi`). Special cases of
  `__strgtold12` that the test must cover: an exponent via `e`/`E` **and** `d`/`D`, a sign, `.5`, `5.`,
  a very long mantissa, overflow.

### 0.3. String ownership

Strings from TXT are stored in three ways. For our implementation `std::string` is enough, but for the diff test and for assessing
side effects the way matters.

1. **Pool** (artifacts, campaign music, campaigns, object types): one `operator new` (`0x617492`, `H3Malloc`) for the sum of
   `strlen+1` of all strings, and the strings are copied back to back. The pool is a function-static variable: a guard flag and `atexit` with
   the release.
2. **Separate allocation for each string** (spells, heroes, classes, skills; creatures are built the same way):
   `H3Malloc(strlen+1)` and a copy. The pointer is placed into a function-static array (guard bit,
   `eh_vector_constructor_iterator` `0x6181fa` with the element constructor `0x4e6d90` (zeroes the pointer) and
   the destructor `0x59e7b0` (frees), `atexit`). Then the pointer is copied into the table field. On a repeated call
   new memory is allocated, and the old memory leaks.
3. **Pointers directly into the resource buffer** (walls, hero specialties, all `GetText` texts): the cell is not copied,
   and the resource is **not released** and stays in the cache with `ref = 1`.

The loaders write into the tables at **fixed addresses**, not through global pointers. The pointers exist for
the rest of the code and for HD/plugins: `0x660b64`/`68`/`6c` (`0x65fb94`/`98`/`9c`) → slots/artifacts/combination artifacts,
`0x687fa8` (`0x686fc8`) → spells, `0x67dce8`/`ec`/`f0` (`0x67cd08`/`0c`/`10`) → heroes/classes/skills,
`0x6747b0` → creatures.

## 1. Initialization order

`WinMain` `0x4f80c0` (`0x4f7de0`) → `earlySetup` `0x4edce0` (`0x4ed9e0`), `int __fastcall(void)`. After the settings and
`ResourceManager::SetPath`/`Open`, a `&&` chain is called. If any loader returned `false`,
`shutDown("Initialization failed…")` is called. Call order (ENG/RUS, file):

| # | Function | ENG | RUS | File |
|---|---|---|---|---|
| 1 | initializeGeneralText | 5b9460 | 5b9540 | genrltxt.txt (T) |
| 2 | initializeCustomCampaignText | 5b9480 | 5b9560 | campbttn.txt (T) |
| 3 | initializeSeerHutText | 56c6b0 | 56c3e0 | seerhut.txt (S) |
| 4 | initializeMineEventText | 5b94c0 | 5b95a0 | mineevnt.txt (T) |
| 5–8 | initializeAdventureEventText / ArtifactEventText / RandomSignText / RandomTavernText | 49dd50 / 49dd70 / 49ddb0 / 4b8110 | 49de80 / 49dea0 / 49dee0 / 4b8220 | advevent / artevent / randsign / randtvrn (T) |
| 9 | initializeCampaignRegionNames | 5b94f0 | 5b95d0 | regions.txt (S) |
| 10 | initializeHighScoreDefaults | 5b9540 | 5b9620 | CampHigh.txt (S) |
| 11–17 | initializeTerrainNames / AdvObjNames / ResourceNames / MineNames / PlayerColors / PrimaryStatNames / SecondarySkillLevelNames | 5b9610 … 5b9760 | 5b96f0 … 5b9840 | terrname / objnames / restypes / minename / plcolors / priskill / skilllev (T) |
| 18 | **initializeCreatureBankTraits** | 47a460 | 47aae0 | crbanks.txt (S), §7.2 |
| 19 | initializeCreatureGeneratorNames | 405cb0 | 405cd0 | crgen1.txt, crgen4.txt (T) |
| 20–23 | 5–8 again (the same four functions) | | | |
| 24 | **InitializeCreatureTypeTraitsTable** | 47abc0 | 47b240 | crtraits.txt (done) |
| 25 | **InitializeAdvObjectTypeTraitsTable** (the result is **ignored**) | 41b6b0 | 41b5c0 | objnames.txt (T), §7.1 |
| 26 | **InitializeArtifactTraitsTable** | 44ca20 | 44d2d0 | artraits.txt + artslots.txt, §2 |
| 27 | **InitializeSpellTraitsTable** | 59e390 | 59e520 | sptraits.txt, §3 |
| 28 | **InitializeHeroTraitsTable** | 4e6850 | 4e6530 | hotraits.txt, §4 |
| 29 | **InitializeHeroClassTraitsTable** | 4e69d0 | 4e66b0 | hctraits.txt, §5 |
| 30 | **initializeBallisticsTable** | 4d74b0 | 4d71c0 | ballist.txt + movement.txt, §7.3 |
| 31 | **InitializeSSkillTraitsTable** | 4e6bc0 | 4e68a0 | sstraits.txt, §6 |
| 32 | **town::initializeBuildingCostsTables** | 5c18c0 | 5c1ca0 | building.txt, §7.4 |
| 33–35 | initializeVCDescriptions / LCDescriptions / TurnDurationText | 577dd0 / 577e00 / 577e30 | 577a70 / 577aa0 / 577ad0 | vcdesc / lcdesc / turndur (T) |
| 36 | initializeExtraInfoText | 405d10 | 405d30 | xtrainfo.txt (T) |
| 37 | **combatManager::loadWallTraitsTable** | 462570 | 462b20 | walls.txt, §7.5 |
| 38 | initializeHelpText | 5b9c20 | 5b9d00 | Help.txt (S) |
| 39 | **initializeCreatureAnimationTraitsTable** | 50ca00 | 50c6d0 | cranim.txt, §7.6 |
| 40–43 | initializeNeutralBuildingText / SpecialBuildingText / DwellingText / TownNameText | 5b97c0 / 5b9850 / 5b98e0 / 5b9970 | 5b98a0 / 5b9930 / 5b99c0 / 5b9a50 | bldgneut / bldgspec / dwelling / townname (S) |
| 44 | **initializeHeroSpecificAbilitiesTable** | 4d7410 | 4d7120 | HeroSpec.txt, §7.7 |
| 45–54 | initializeHeroBioText, CastleText, TavernText, HallText, TownText, OverviewText, HeroText, CampaignDialogText (S), CreditsText, TentColorText | 5b99f0 … 5b9bf0 | 5b9ad0 … 5b9cd0 | HeroBios, CastInfo, TvrnInfo, HallInfo, TCommand, Overview, HeroScrn, CampDiag, Credits, TentColr |
| 55 | initializeWinSetupText | 5fff20 | 600150 | jktext.txt (T) |
| 56 | initializeArrayText | 5ba030 | 5ba110 | Arraytxt.txt (T) |
| 57 | initializeCampaignMusicTable | 45de30 | 45e3e0 | CmpMusic.txt (T), §7.8 |

(T) — `H3TextFile` via `ResourceManager::GetText` `0x55bfe0` (`0x55bfc0`) with a cache, ours is `LoadTextFileCached`;
(S) — `H3TextTable` via `GetSpreadsheet`. After the chain come `NewfullMap::loadObjectTypeTemplates`, `aiInitialize`,
command-line parsing, animation/sound headers, menus, and at the very end `initializeCampaignMapTraitsTable`
`0x45dac0` (`0x45e070`, camptext.txt, §7.8). **[decomp]**

Peculiarities:
- Functions 5–8 are called **twice**. This is `GetText` with a cache, so the second call gives `ref++` and overwrites
  the global pointers with the same value.
- `InitializeAdvObjectTypeTraitsTable` returns nothing. If `objnames.txt` is missing, it throws the C++ exception
  `TRuntimeError`.
- The main trait tables **do not depend on each other by data**: heroes take army types from the exe, not from the creature
  table; artifacts do not use spells; and so on. The only dependencies are on static C++ constructors
  (§2.1, §7.2), which in the original are run by `_cinit` (table `__xc`: `0x65e1d0`, `0x65e1d4` — artifacts).

## 2. Artifacts — `InitializeArtifactTraitsTable` `0x44ca20` (`0x44d2d0`)

`bool __fastcall(void)`, result in `AL`. The ENG and RUS code differ only in the signedness of pointer comparisons in loops
(`JC`/`JL`); the behavior is the same.

### 2.1. What must be ready before the call (static constructors)

Two tables live in BSS. They are filled by C++ dynamic initializers (`void __cdecl(void)`); **in the test harness they must be
called manually**, because `_cinit` runs only `__xi`:

- `__h3cg$artifact$static_ctor$g_artifactSlotMasks` `0x44c8d0` (`0x44d180`) → 15 `bitset<19>` masks (one `u32` each)
  at `0x6938e8` (`0x692908`). These are the allowed sets of body slots for each artifact "position". Slot bits
  (H3API `eArtifactSlots`): 0 head, 1 shoulders, 2 neck, 3 right hand, 4 left hand, 5 torso, 6 right ring,
  7 left ring, 8 feet, 9–12 misc 1–4, 13 ballista, 14 ammo cart, 15 first aid tent, 16 catapult, 17 spellbook, 18 misc 5.

  | position | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 |
  |---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
  | bits | — (0) | 0 | 1 | 2 | 3 | 4 | 5 | 6,7 | 8 | 9,10,11,12,18 | 13 | 14 | 15 | 16 | 17 |

  Position 0 is the empty mask (an artifact without a slot). **[asm]**
- `__h3cg$artifact$static_ctor$g_combinationArtifactTable` `0x44c630` (`0x44cee0`) → 12 entries of `0x18` each at
  `0x693938` (`0x692958`): `{i32 artifactId; u32 parts[5]}` (`bitset<144>`). Composition (combination id: part ids):
  129: 36,33,35,31,32,34; 130: 54,55,56; 131: 95,96,94; 132: 20,8,26,14; 133: 118–122; 134: 37–45;
  135: 24,12,30,18; 136: 123,71; 137: 60,61,62; 138: 73,74,75; 139: 76,78,77; 140: 111,109,110,113. **[asm]**
- Helper functions: `makeArtifactSlotMask` `0x44c3f0` and `makeArtifactComponentMask` `0x44c500`
  (`cdecl(out, count, ...)`, bit ≥ 19 / ≥ 144 → `out_of_range`). In the original these constants are immediate
  operands in the code, and the instructions are interleaved, so extracting them from the exe is unreliable. **Recommendation:** define the masks
  and the combination compositions in the sources as logic constants (like the block sizes for creatures) and in the diff test compare them with
  the image after the constructors have been called.

Data from `.rdata` (worth reading from the exe via `ExeImage`):
- `0x63b940` (`0x63a920`), 19 × `i32`: slot bit number for cells 2…20:
  `17,16,15,14,13,18,12,11,10,9,8,7,6,5,4,3,2,1,0` (cells: Spell Book, War Machine 4…1, Misc 5…1, Feet,
  Left Ring, Right Ring, Torso, Left Hand, Right Hand, Neck, Shoulders, Head).
- `0x63b98c` (`0x63a96c`), 3 × `i32` = 141, 142, 143 → `disabled = 1`.
- `0x63b998` (`0x63a978`), 9 × `i32` = 1, 128, 123, 124, 86, 87, 88, 89, 135 → byte `+0x1D = 1`.

### 2.2. Artifact table

`0x693a58` (`0x692a78`), 144 × `0x20`, BSS: the exe holds only zeros there, everything is filled by the loader.

| Offs. | Type | Field | Source |
|---|---|---|---|
| +0x00 | char* | name | cell 0 → pool |
| +0x04 | i32 | cost | atoi(cell 1); for combination artifacts it is then = the sum of the part costs |
| +0x08 | i32 | position (mask index 0…14) | mask from cells 2…20, §2.3 |
| +0x0C | i32 | class | first byte of cell 21: `R`→16, `J`→8, `N`→4, `T`→2, otherwise 1 (case-sensitive) |
| +0x10 | char* | description | cell 22 → pool |
| +0x14 | i32 | combination index (0…11) if the artifact **itself** is a combination, otherwise −1 | §2.4 |
| +0x18 | i32 | index of the combination (0…11) of which the artifact is a **part**, otherwise −1 | §2.4 |
| +0x1C | u8 | disabled | 0, then 1 from the `.rdata` list |
| +0x1D | u8 | grants spells | 0, then 1 from the `.rdata` list |
| +0x1E | 2 bytes | padding | not written |

Corrections to H3API (`H3ArtifactSetup`): `+0x18` is the **combination index**, not an artifact id 0…143 (the code writes
the number of the combination entry) **[asm]**; `+0x1D` is a boolean flag, not `eSpell`.

### 2.3. Algorithm

1. `artraits.txt`: `NULL` → `false`. Fewer than **146** rows → release, `false`.
2. Size of pool A = Σ over rows 2…145 (`strlen(cell 0) + strlen(cell 22) + 2`). The pool is allocated **once per process**:
   guard — bit 1 of byte `0x693924` (`0x692944`); pointer — `0x69392c` (`0x69294c`); "owns" flag — `0x693928`
   (`0x692948`); at exit `atexit` → `0x44d030`. On a repeated call the old pool is taken without recomputing the size
   (UB if the strings became longer). If the pool could not be allocated, the table is released and `false` is returned;
   because of the guard there will be no second attempt.
3. For artifact `i` = 0…143 (row `i+2`) the name and then the description are placed back to back into the pool. Then `cost = atoi(cell 1)`.
   The mask is built like this: `bitset<19> m = 0`; for `k` = 0…18 `m.set(bit[k], flag(cell 2+k))`.
   Then the **first** position `j` with `masks[j] == m` (exact equality) is searched for. The search is not bounded by anything: if there is no such
   mask, the original reads past the mask array (UB; our code must return an error). For example, if only
   one of the Misc columns or only one ring is marked, there will be no match. Next comes the class, then `+0x14 = +0x18 = −1`,
   `+0x1C = +0x1D = 0`. **[asm]**
4. Release `artraits.txt`. Set `disabled` and `+0x1D` from the `.rdata` lists.
5. Combination artifacts: for `k` = 0…11 (`combo = *(0x660b6c) + k`, the pointer is read on every iteration):
   `art[combo.id].+0x14 = k`, `art[combo.id].cost = 0`; for each set bit `b` = 0…143 in ascending order:
   `art[b].+0x18 = k`, `art[combo.id].cost += art[b].cost`. **[asm]**
6. `artslots.txt`: `NULL` → `false` (the artifact table is already filled at this point). Fewer than **19** rows → release,
   `false`. Pool B = Σ over rows 0…18 (`strlen(cell 0)+1`): guard — bit 2 of the same byte, pointer `0x693934`
   (`0x692954`), flag `0x693930` (`0x692950`), `atexit` → `0x44d010`.
7. Slot table `0x694c58` (`0x693c78`), 19 × 8: `{char* name; i32 position}`. For slot `i`: `name` = the copy of
   row `i` in pool B, `position` = the first `j` whose `masks[j]` has bit `i` set. With the real masks
   this gives: 0→1, 1→2, 2→3, 3→4, 4→5, 5→6, 6→7, 7→7, 8→8, 9…12→9, 13→10, 14→11, 15→12, 16→13, 17→14, 18→9.
8. Release `artslots.txt`, return `true`.

**[lod]** On the installed data: 361 rows (the ones after the 146th are empty); all 144 masks are found. Positions:
0×1, 1×11, 2×11, 3×17, 4×12, 5×8, 6×11, 7×11, 8×6, 9×51, 10…14 — one each. Classes: R 40, J 39, T 37, N 21,
S 7. `artslots.txt` — exactly 19 rows.

## 3. Spells — `InitializeSpellTraitsTable` `0x59e390` (`0x59e520`) + `initializeSpellTraits` `0x59e450` (`0x59e5e0`)

- `sptraits.txt`: `NULL` → `false`; fewer than **92** rows → release, `false`.
- Rows → spells: 5…14 → 0…9 (adventure), 18…77 → 10…69 (combat), 81…91 → 70…80 (creature
  abilities). Between the blocks there are three service rows. 81 spells in total. Then release the table and return `true`.
- `initializeSpellTraits(int id, const vector<char*>& row)`, `__fastcall` (`ECX` = id, `EDX` = row).
- Table `0x6854a0` (`0x6844c0`), 81 × `0x88`, lives in `.data`. The layout matches H3API `H3Spell`.

| Offs. | Field | Source |
|---|---|---|
| +0x00 | target type | **exe** |
| +0x04 | char* sound | **exe** |
| +0x08 | animation index | **exe** |
| +0x0C | flags | **exe** |
| +0x10 | char* name | cell 0 → `H3Malloc`, array `0x6a3a80` (`0x6a2584`), 81 × 4 |
| +0x14 | char* short name | cell 1 → array `0x6a3bc4` (`0x6a2bdc`) |
| +0x18 | level | atoi(cell 2) |
| +0x1C | school | 0, then flag(cell 3)→`=8` (Earth), flag(cell 4)→`|=4` (Water), flag(cell 5)→`|=2` (Fire), flag(cell 6)→`|=1` (Air) |
| +0x20 | cost[4] | atoi(cells 7…10) |
| +0x30 | power | atoi(cell 11) |
| +0x34 | effect[4] | atoi(cells 12…15) |
| +0x44 | chance per town[9] | atoi(cells 16…24) |
| +0x68 | AI value[4] | atoi(cells 25…28) |
| +0x78 | char* description[4] | cells 29…32 → array `0x6a3570` (`0x6a26c8`), 324 × 4, index `id*4+k` |

- The guards of the string arrays are bits 1/2/4 of byte `0x6a356c` (`0x6a2bd8`); each array has its own `atexit` function:
  `0x59e800`/`0x59e7e0`/`0x59e7c0`.
- **[lod]** 92 rows, 34 cells in each. A description cell may contain `'\n'` inside quotes. For creature abilities
  the description cells are empty (1 byte is allocated).

## 4. Heroes — `InitializeHeroTraitsTable` `0x4e6850` (`0x4e6530`)

- `hotraits.txt`: `NULL` → `false`; fewer than **158** rows → release, `false`. Rows 2…157 → heroes 0…155.
- Table `0x679dd0` (`0x678df0`), 156 × `0x5C`, `.data`. Layout — H3API `H3HeroInfo`.
- From the **exe**: `+0x00` sex, `+0x04` race, `+0x08` class, `+0x0C` two secondary skills `{type, level}`,
  `+0x1C` spellbook (byte), `+0x20` starting spell (−1 — none), `+0x24` types of the three troops,
  `+0x30`/`+0x34` portrait names, `+0x38..+0x3A` RoE/AB/campaign flags, `+0x3C` = 0.
- From the **TXT**: `+0x40` name ← cell 0 (`H3Malloc`, array `0x698f48` (`0x697d34`), 156 × 4, guard — bit 1 of byte
  `0x698d84` (`0x697fa4`)); `+0x44`/`+0x48` = atoi(cell 1/2) (troop 1, min./max.); `+0x4C`/`+0x50` = cells 4/5;
  `+0x54`/`+0x58` = cells 7/8. Cells 3, 6, 9 (creature names) **are not read**: the troop type is taken from the exe.
- Release the table and return `true`.

## 5. Hero classes — `InitializeHeroClassTraitsTable` `0x4e69d0` (`0x4e66b0`)

- `hctraits.txt`: `NULL` → `false`; fewer than **20** rows → release, `false`. Rows 2…19 → classes 0…17.
- Table `0x67d868` (`0x67c888`), 18 × `0x40`, `.data`. H3API does not have this structure; the layout is reconstructed from the code:

| Offs. | Type | Field | Source |
|---|---|---|---|
| +0x00 | i32 | town | **exe** (0,0,1,1,…,8,8) |
| +0x04 | char* | name | cell 0 → `H3Malloc`, array `0x698b78` (`0x697ce8`), 18 × 4, guard — bit 1 of byte `0x698d85` (`0x698018`) |
| +0x08 | float | aggression | `(float)atof(cell 1)` (`FSTP m32`) **[asm]** |
| +0x0C | u8[4] | starting primary skills | (char)atoi(cells 2…5) |
| +0x10 | u8[4] | primary skill chance, levels 2–9 | cells 6…9 |
| +0x14 | u8[4] | the same, levels 10+ | cells 10…13 |
| +0x18 | u8[28] | secondary skill chances | cells 14…41 |
| +0x34 | u8[9] | chance of appearing in the tavern, per town | cells 42…50 |
| +0x3D | 3 bytes | padding | not written |

- RUS aggression — see §0.2: in the test harness it comes out as 1.0 or 0.0. The bit patterns of the `float` must be compared.
- **[lod]** 39 rows: after class 17 come empty rows and rows with a different number of cells, but they are not read.

## 6. Secondary skills — `InitializeSSkillTraitsTable` `0x4e6bc0` (`0x4e68a0`)

- `sstraits.txt`: `NULL` → `false`; fewer than **30** rows → release, `false`. Rows 2…29 → skills 0…27.
- Table `0x698d88` (`0x698020`), 28 × `0x10`, BSS: `{char* name; char* desc[3]}` (basic, advanced,
  expert) — H3API `H3SecondarySkillText`. Everything is taken from the TXT: cell 0 → array `0x698bc4` (`0x697fa8`, 28 × 4);
  cells 1…3 → array `0x698c34` (`0x697b98`, 84 × 4, index `3*i+k`). Guard — bits 1/2 of byte `0x698bc0` (`0x697d30`).
- **[lod]** exactly 30 rows of 4 cells.

## 7. Other loaders of the same kind (briefly)

### 7.1. Map object types — `InitializeAdvObjectTypeTraitsTable` `0x41b6b0` (`0x41b5c0`)

Table `0x6916e8` (`0x690708`), 232 × `0x10`, BSS (H3API `H3GlobalObjectSettings`, pointer `0x660428` (`0x65f458`)).
1. Each entry: bytes `+0/+1/+2` = 0, `+4` = `""` (`0x691260`), `+8` = the number `i`, byte `+0xC` = 0. Bytes `+0xD..+0xF`
   are not written (BSS has 0 there).
2. Lists from `.rdata`: pairs `{id, value}` `0x63a6e4..0x63a854` (46 of them) → `+8`; id lists set 1 in a field:
   `0x63a854..0x63a9d0` → `+0xC` (decoration), `0x63a9d0..0x63aa58` → `+2`, `0x63aa58..0x63ab00` → `+0`,
   `0x63ab00..0x63aba8` → `+1`. In RUS the list addresses are `0x6396c4`, `0x639834`, `0x6399b0`, `0x639a38`, `0x639ae0..0x639b88`.
3. `objnames.txt` via `GetText`: if it is missing — the `TRuntimeError` exception. **The row count is not checked**: rows
   0…231 are read. The pool for Σ(`strlen+1`) is stored in the "owning" variable `0x6916d8`/`0x6916dc` (`0x6906f8`/`0x6906fc`),
   and the old pool is freed. If the memory could not be allocated — the `TAllocationFailure` exception. `+4` ← a copy of the string.
   The text is released.

### 7.2. Creature banks — `initializeCreatureBankTraits` `0x47a460` (`0x47aae0`)

- Table `0x695088` (`0x6940a8`), 11 × `0x190` (H3API `H3CreatureBankSetup`: `H3String name` + `states[4]` of
  `0x60` each). The objects are created by the static constructor `0x47a3b0` (`0x47a9f0`) (`type_creature_bank_traits` `0x47a400`).
  In the test harness without it the BSS is zero, and an empty VC6 string made of zeros is also valid.
- `crbanks.txt`: fewer than **13** rows → `false`. But rows 2…45 are read (11 banks × 4 levels), so the check
  is too weak: a file shorter than 46 rows causes UB. **[lod]** 46 rows of 29 cells.
- Bank `b`, level `l`, row `2+4b+l`. `name` ← cell 0 of the bank's first row (level 0), assigned once
  per bank (VC6 `std::string::assign`). State: `armyGroup::initialize` `0x44a7d0` (types −1, counts 0); troop types `0..4` ← the static
  exe list `0x6702a0` (`0x66f2c0`, 5 × `i32` per bank, up to the first −1); `+0x54` ← the creature reward from the exe `0x67037c`
  (`0x66f39c`). From the TXT: `+0x59` chance = atoi(cell 2) (`"30%"` → 30); `count[0]` (`+0x1C`) = cell 3; `+0x5A` upgrade = cell 5;
  `count[1..3]` = cells 6, 8, 10, and at 0 the corresponding `type[1..3] = −1`; resources `+0x38..+0x50` = cells 13…19;
  `+0x58` = (char)cell 20, and at 0 `+0x54 = −1`; `+0x5B..+0x5E` = cells 22…25. The table is released.
- SoD_SP hooks this function entirely (HiHook at the entry).

### 7.3. Ballistics and movement — `initializeBallisticsTable` `0x4d74b0` (`0x4d71c0`)

- `ballist.txt`: fewer than **6** rows → `false`. Rows 2…5 (skill levels 0…3): 8 bytes at `0x698aa8 + 8*l` (`0x697ac8`)
  ← (char)atoi(cells 2…9). Cell 10 is not read. The table is released.
- Then `movement.txt`: `NULL` → `false`; `rows <= 22` → release, `false`. Rows 2…22, cell 1 → 21 × `i32` at
  `0x698ae8` (`0x697b08`); rows 2…5, cell 3 → 4 × `i32` at `0x698b3c` (`0x697b5c`); cell 5 of rows 2…7 → `0x698b4c`,
  `0x698b50`, `0x698b54`, `0x698b58`, `0x698ae4`, `0x698b5c` (RUS: `0x697b6c`, `0x697b70`, `0x697b74`, `0x697b78`,
  `0x697b04`, `0x697b7c`). The table is released.

### 7.4. Building costs — `town::initializeBuildingCostsTables` `0x5c18c0` (`0x5c1ca0`)

`building.txt`, **no size check at all** (267 rows are needed, **[lod]** there are exactly 267). An entry is 7 × `i32`
(resources: wood, mercury, ore, sulfur, crystal, gems, gold) ← atoi(cells 0…6); cell 7 (name) is not read.
- special buildings: town `t` = 0…8, rows `4+11t … 12+11t` → `0x6a8344 + (9t+k)*0x1c` (`0x6a7384`);
- common buildings: rows 104…120 → 17 entries at `0x6a8160` (`0x6a71a0`);
- dwellings: town `t`, rows `125+16t … 138+16t` → 14 entries at `0x6a9880 + (14t+k)*0x1c` (`0x6a88c0`).
The table is released, the result is `true`.

### 7.5. Walls — `combatManager::loadWallTraitsTable` `0x462570` (`0x462b20`)

- `walls.txt`: fewer than **179** rows → release, `false`. Town `t` = 0…8, section `k` = 0…17, row `3+20t+k`.
  The maximum row is 180, i.e. 181 rows are needed, and the check is two rows weaker than required. **[lod]** 181 rows.
- Table `0x66d848` (`0x66c868`), 162 × `0x24` (H3API `H3WallSection`), `.data`: coordinates, hex and 5 PCX picture
  names — from the exe. `+0x1C` ← **pointer to cell 0** (not a copy), `+0x20` (i16) ← atoi(cell 1).
- On success the table is **not released**: `walls.txt` stays in the cache with `ref = 1`.

### 7.6. Creature animations — `initializeCreatureAnimationTraitsTable` `0x50ca00` (`0x50c6d0`) + `initializeCreatureAnimationTraits` `0x50cbf0` (`0x50c8c0`)

- `cranim.txt`: fewer than **179** rows → release, `false`. The blocks are as for creatures, but the last one has 4 entries:
  14 × 8, 6, 14, 13, **4** = **149** entries (creatures 0…148), three service rows between the blocks, the first data
  row is 2, the last one is 183. Creature 149 has no entry: it keeps the BSS zeros. **[lod]** 185 rows.
- Table `0x699930` (`0x698958`), `0x54` per creature (H3API `H3CreatureAnimation`). **[asm]**:
  - `+0x00..+0x0A` 6 × i16 ← atoi(cells 4…9) (missile offsets X/Y × 3);
  - `+0x0C..+0x38` 12 × **float** ← `(float)atof(cells 10…21)` (missile frame angles; in H3API wrongly `INT32`);
  - `+0x3C`, `+0x40` ← atoi(cells 22, 23);
  - `+0x44` ← `_ftol(atof(cell 0) * 9000.0)`, `+0x48` ← `_ftol(atof(cell 1) * 500.0)`, `+0x4C` ← `_ftol(atof(cell 2) * 500.0)`,
    `+0x50` ← `_ftol(atof(cell 3) * 115.0)` — truncation toward zero. The `double` constants live in `.rdata`: `0x640030`, `0x63ac30`,
    `0x640028` (`0x63f010`, `0x639c10`, `0x63f008`). The multiplication is **not visible in Ghidra's pseudocode**: check it only against
    the instructions.
- The table is released.

### 7.7. Hero specialties — `initializeHeroSpecificAbilitiesTable` `0x4d7410` (`0x4d7120`)

`HeroSpec.txt`: fewer than **158** rows → release, `false`. Rows 2…157 → heroes 0…155. Table `0x678420`
(`0x677440`), 156 × `0x28` (H3API `H3HeroSpecialty`), `.data`. `+0x00..+0x18` — from the exe; `+0x1C`/`+0x20`/`+0x24` ←
**pointers to cells** 0/1/2. The table is **not released** (it stays in the cache).

### 7.8. Texts and campaigns

- `initializeExtraInfoText` `0x405d10` (`0x405d30`): `xtrainfo.txt` (T), pointer to the resource — `0x6913b8` (`0x6903d8`),
  pointers to rows 0…27 — at `0x6912cc` (`0x6902ec`). The row count is not checked.
- `initializeCreatureGeneratorNames` `0x405cb0` (`0x405cd0`): `crgen1.txt` → rows 0…79 at `0x69154c` (`0x69056c`);
  `crgen4.txt` → rows 0…1 at `0x6913a4` (`0x6903c4`). Resources at `0x6913a0`/`0x69168c` (`0x6903c0`/`0x6906ac`).
- `initializeWinSetupText` `0x5fff20` (`0x600150`): `jktext.txt` (T) → several groups of pointers with a stride of 8, starting
  at `0x68c764` (`0x68b784`).
- `initializeCampaignMusicTable` `0x45de30` (`0x45e3e0`): `CmpMusic.txt` (T), rows 0…48 are copied into a pool (guard
  `0x694e68` (`0x693e88`)), the pointers are written to `0x66c094 + 8i` (`0x66b0b4`). The resource is released.
- `initializeCampaignMapTraitsTable` `0x45dac0` (`0x45e070`): `camptext.txt` (T). The table of 21 campaigns is taken via
  the pointer `0x663688` (`0x6626a8`), the entry stride is `0x10`, `+8` is the number of scenarios. The campaign and scenario names
  are copied into a pool, empty rows are skipped. It is called **after** the whole chain (§1).
- The other `initialize*Text` (§1, marked (T)) store a pointer to the resource and/or to its rows. The resource stays
  in the cache. The loaders marked (S) parse the tables in their own way and are not described here.

## 8. HD Mod and SoD_SP (patch addresses — ENG)

- **`ResourceManager::GetSpreadsheet` `0x55c2b0` is hooked by HD+ and HD.SoD (HiHook).** All the trait tables go
  through this function. What the hook does is unknown; perhaps HD replaces or edits the TXT. The test harness runs without HD,
  so the diff tests compare against the "clean" code. Before claiming "1-to-1 with HD", the hook must be analyzed.
- There are no patches in the §2–§6 loaders themselves. There are some in neighboring ones: SoD_SP LoHook `0x41b79d` (the `+1` list in §7.1), SoD_SP
  HiHook `0x47a460` (the banks entirely). In `earlySetup` there are patches at `0x4edd1b` (HD.MCR), `0x4ee010` (wzx_HW),
  `0x4ee036`/`0x4ee06f`/`0x4ee0d1` (HD.SoD); all of them are **after** the loader chain, except `0x4edd1b` (the settings
  block). There are no `atof`/`atoi` patches.

## 9. Diff tests: what to prepare

The common preparation already exists: `ref::InitRefLods`, `ref::InitRefResourceManager`, `ref::SetRefMode(3)`. Our side is
`LoadTextTable` from the same `LodSet` plus `ExeImage` for the static fields. The loaders — `CallFast<uint8_t>(addr)`,
expected result 1.

| Table | Before the call | Compare |
|---|---|---|
| Artifacts | `CallCdecl<void>(0x44c8d0 / 0x44d180)` and `(0x44c630 / 0x44cee0)` | 15 masks, 12 combinations, 144 × 0x20 (do not compare `+0x1E`), 19 × 8 slots |
| Spells | — | 81 × 0x88 (strings — by content) |
| Heroes | — | 156 × 0x5C |
| Classes | — | 18 × 0x40 (`+0x08` — float bit pattern, do not compare `+0x3D..`) |
| Skills | — | 28 × 0x10 |
| Banks | (optional) static constructor `0x47a3b0 / 0x47a9f0` | 11 × 0x190; the string — by content |
| Animations | — | 149 × 0x54; float — bitwise |

- **The functions are not pure.** They write global tables, allocate memory in the image's heap, register `atexit`
  (this works with the test harness CRT: creatures are done the same way) and change the resource cache. After the call it is worth checking
  `ref::RefCacheItems()`: the §2–§6 trait tables have been removed from the cache, while `walls.txt` and `HeroSpec.txt` remain.
- A repeated call in the same process is allowed. The exception is the artifact pools: the pool is allocated once, but with the same
  file the sizes match, so it is safe.
- Order: there are no dependencies between the tables. For artifacts the §2.1 constructors are mandatory **before** the loader, otherwise
  the mask search goes past the array (UB/crash).
- The string pointers in the image point into its heap, so the content must be compared with `strcmp`, as in
  `Diff_Creatures`.
- **Synthetic inputs (ENG only):** the ENG loader first looks for the file on disk under the prefix `0x69e528`. This is already
  used in `Diff_Loaders`. One can drop in custom `artraits.txt`/`sptraits.txt`/… and check edge cases
  without UB: a short table (→ `false`, the table is untouched; for artifacts with a short `artslots.txt` the table is already
  filled), flag cells with `' '`/`x`/other characters, lowercase class letters, negative and
  overflowing numbers, aggression `1,5`/`1.5`/`1e0`/`1d0`.
- `h3::Atof`: a separate test against `0x619366` (`0x6183f6`) on random strings.

## 10. Recommended implementation order

1. `h3::Atof` (CRT port) + `Diff_Crt_Atof` — needed for classes and animations.
2. Secondary skills (§6) — the simplest: 28 × 4 strings, no static fields.
3. Heroes (§4) — static fields from the exe and 6 numbers.
4. Spells (§3) — many fields, but everything is linear, plus the school flags.
5. Hero classes (§5) — byte arrays and a float.
6. Artifacts (§2) — two tables, masks, combinations, `.rdata` lists, static constructors in the test harness.
7. Then by usefulness: hero specialties and walls (pointers into a held resource), banks, ballistics with
   movement, building costs, animations (with multiplication by constants), map object types.

## Open questions

- What do the HD+ and HD.SoD HiHooks on `GetSpreadsheet` `0x55c2b0` do (§8): the "with HD" reference for all tables depends on this.
- Class aggression in the Russian data (`0,80` → 0.0) — is it the same in the game with HD (process locale, HD hooks)? In the test harness
  it is.
- Where in the game the slot positions from `artslots.txt` (`+4` of a slot entry) are used — not important for the loader.
