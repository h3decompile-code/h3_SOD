# `.h3m` scenario maps: how the original reads them (specification)

Date: 2026-10-16. Reference: ENG SoD 3.2 under HD Mod (`_HD3_Data\Heroes3.exe`, program `/Heroes3_ENG_HD.exe` in the
database). Addresses are given as **ENG (RUS)**. Function names come from homm3-decomp (original names). Two functions
carry H3API names in our Ghidra database: `NewSMapHeader::readString` `0x4c5cd0` is labelled `h3::H3GzFile::Read`,
and `readLengthPrefixedString` `0x4858b0` is labelled `h3::H3GzInflateBufFile::Read`.
Sources: decompilation and disassembly of a copy of the database (both builds), the bytes of both exes, and parsing of
the test maps with our own parser written strictly from this specification.
Tags: **[asm]** — checked against instructions; **[decomp]** — from pseudocode without line-by-line checking;
**[data]** — verified on the test maps (§9); **[assumed]** — an assumption.

> **About RUS addresses.** The second column of `re\match\homm3decomp_functions_*.csv` holds the **GOG** address,
> not the RUS one (for example, `0x4fd690` is the GOG address of `NewfullMap::read`). RUS addresses below come from
> `re\match\eng_rus_map.csv`. Addresses in `re\patchmap\hd_sodsp_patches.csv` are **ENG** addresses (see
> `docs/findings.md`); §8 matches them against ENG functions.

## 0. Overview

### 0.1. Read paths

**New game** (scenario selection window → "Begin"):

```
TSingleSelectionWindow::beginNewGame 58c840 (58c3e0)
└─ game::newMap(dir, name, HeroId* = 0x69fb80, mapKind) 4c01e0 (4c02e0)      path dir + "\" + name in 0x697428
   ├─ TGzFile::TGzFile(path, "rb") 4d6eb0 (4d6bc0)                            gzopen; on failure — TOpenFailure exception
   └─ game::newMap(TAbstractFile*, HeroId*, ScenarioStruct*, int) 4bfb30 (4bfc30)
      ├─ (before reading) for 156 heroes: Range(0,50)+40, setRandomHeroArmies, getMobility, Range(1,255)   — §1.4
      ├─ game+0x1f698 (mapKind) := argument (or 2; in a campaign — by campaign number)
      ├─ game::loadMap(file) 4c2110 (4c2210)                                   result NOT checked
      │  ├─ NewSMapHeader::read(&mapInfo, file, campaignMapIndex) 4c4050 (4c4150)      §2
      │  │  ├─ readString ×2, readMapPlayerSlot ×8 4c3bb0 (4c3cb0)
      │  │  ├─ readVictoryCondition 4c2ec0 (4c2fc0) → game::validateVictoryLossConditions(false) 4bf440 (4bf540)
      │  │  └─ readLossCondition 4c3940 (4c3a40)
      │  ├─ game::applyMapHeaderAvailability 4c4af0 (4c4bf0)                            §2.8
      │  ├─ artifacts / spells / skills, rumors, readMapHeroSetups 4c29a0 (4c2aa0)      §3
      │  └─ NewfullMap::read(&mainSetup, file, size, hasUnderground, version) 4fdce0 (4fda00)   §4
      │     ├─ init 4fdb40 (4fd860), readMapLayer ×1–2 4fe870 (4fe590)
      │     ├─ readMapObjects 504ac0 (5047b0) → readObjectType ×N 503dd0 (503ac0), rebuildObjectTypeIndex 504910 (504600),
      │     │  ResourceManager::GetSprite ×N, readObject ×M 503450 (503140) → readXxxData (§6)
      │     ├─ readTimedEventList 4fc690 (4fc3b0) → TTimedEvent::Read 4fc830 (4fc550)       §7
      │     └─ resolveRandomDwellings 5031b0 (502ea0), placeObject ×M, initializeShipyardBoatPositions
      └─ (after reading) clearEventRecords, initRandomArtifacts, processRandomObjects, randomizeEvents, … — §13
```

**Scenario list** (header only):

```
TSingleSelectionWindow::getHeaders 582e10 (582b00)     chdir("maps"|"games"|"random_maps"), _findfirst("*.h3m"|…)
└─ TSingleSelectionWindow::getHeader(dir, name, out) 583440 (583130)
   ├─ game::setupOrigData (unless in "load" mode)
   └─ game::initNewGame(1, 0, NULL, NULL) 513530 (5131b0)
      ├─ NewSMapHeader::get(&mapInfo, saveDirectory, filename, 0) 4c5ac0 (4c5bc0) → TGzFile → NewSMapHeader::read(file, 0)
      ├─ applyMapHeaderAvailability
      └─ if the version is valid: setMapSize, random towns for players (Range — RNG use), flag +0x1f841 = 1
```

File masks — table `0x6834a8`: `*.h3m`, `*.gm?`, `*.cgm`, `*.tut`, `*.tgm`; directories `maps`, `games`,
`random_maps` (`0x6772d0`, `0x677d70`, `0x6836fc`). The `_finddata` buffer is `H3Malloc(1400000)`, that is 5000
entries of `0x118` **with no overflow check**; HD.SoD patches this call (§8). **[decomp]**

**Other callers of `NewSMapHeader::read`**: campaigns, `TCampaignBrief::ScenarioStruct::loadMapHeader` `0x487850`
(`0x487ea0`) and `TCampaignBrief::CampaignHeaderStruct::load` `0x4883c0` (`0x4889e0`). The network message
`CNewMapHeaderInfoMsg::read` `0x577d90` (`0x577a30`) is not covered.

**Saved games** (`.GM*`) are read by **other** functions: `game::loadGame` `0x4beff0` (`0x4bf0f0`) → `game::load`
`0x4bca60` (`0x4bcb60`) → `NewSMapHeader::load` `0x4c52f0` (`0x4c53f0`) and `NewfullMap::load` `0x4fe210` (`0x4fdf30`),
with `loadMapLayer`/`loadObjectType`/`loadMapObjects`/`loadTimedEventList`/`loadVictoryCondition`/… This document does
not cover them: the save format and the map format already diverge in the header.

### 0.2. Data order in the file (summary)

| # | Block | RoE `0x0E` | AB `0x15` | SoD `0x1C` | Where |
|---|---|---|---|---|---|
| 1 | Basic header, 8 players, victory/loss, teams | yes | yes | yes | §2 |
| 2 | Allowed heroes | 16 bytes | 20 | 20 | §2.6 |
| 3 | Hero "placeholder" list (u32 + u8×n) | — | yes | yes | §2.6 |
| 4 | Customized heroes (u8 + entries) | — | — | yes | §2.6 |
| 5 | 31 padding bytes | yes | yes | yes | §2.6 |
| 6 | Banned artifacts | — | 17 bytes | 18 | §3.2 |
| 7 | Banned spells (9) and skills (4) | — | — | yes | §3.3 |
| 8 | Rumors | yes | yes | yes | §3.4 |
| 9 | Setups of 156 heroes | — | — | yes | §3.5 |
| 10 | Surface and underground: 7 bytes per cell | yes | yes | yes | §4.3 |
| 11 | Object templates | yes | yes | yes | §5.2 |
| 12 | Objects | yes | yes | yes | §5.4, §6 |
| 13 | Global events | yes | yes | yes | §7 |

Nothing is read after the events **[asm]**: `NewfullMap::read` passes no file to what follows `readTimedEventList`,
`game::newMap(file, …)` reuses its file argument's slot as a loop variable after `loadMap`, and `game::newMap(dir,
name)` destroys its stack `TGzFile`. Of the 432 readable test maps, 408 end with 124 zero bytes, 25 with 8 bytes (for
22 maps saved by HD these are `4f 28 01 00 7a 50 02 00`), and one with 0 bytes. **[data]** (The 403 maps of `Maps\`
whose events the stand reaches all end with 124 zero bytes, docs/findings.md.)

### 0.3. Function table

All functions are `__thiscall` unless marked otherwise. ENG/RUS comparison: "=" means the code matches after
address masking (`eng_rus_map.csv`, `identical=True`), also confirmed by the summary `re\diff\pairs.csv`.

| Function | ENG | RUS | Arguments → result | ENG/RUS |
|---|---|---|---|---|
| `TGzFile::TGzFile` | 4d6eb0 | 4d6bc0 | `(const char* path, const char* mode)` | = |
| `TGzFile::read` (vtable, slot 1) | 4d6fe0 | 4d6cf0 | `(void* buf, int n) → int`, `RET 8` | = |
| `gzread` (zlib 1.1.3, `__fastcall`) | 606cb0 | 605d50 | `ECX=file, EDX=buf, [esp+4]=n → int` | = |
| `NewSMapHeader::readString` (`__fastcall`, static) | 4c5cd0 | 4c5dd0 | `ECX=file, EDX=string* → int` | = |
| `readLengthPrefixedString` (`__fastcall`) | 4858b0 | 485f00 | `ECX=out string (returned by value), EDX=file` | = |
| `readHeroId` (`__fastcall`) | 4b9e80 | 4b9f90 | `ECX=file, EDX=version → int` | = |
| `game::newMap(file, …)` | 4bfb30 | 4bfc30 | `(file, HeroId*, ScenarioStruct*, int mapKind) → void` | = |
| `game::newMap(dir, name, …)` | 4c01e0 | 4c02e0 | `(const char*, const char*, HeroId*, int) → u8` (always 1) | = |
| `game::loadMap` | 4c2110 | 4c2210 | `(file) → bool`, `RET 4` | 1 instruction, §8 |
| `NewSMapHeader::read` | 4c4050 | 4c4150 | `(file, int campaignMapIndex) → int (0 / −1)`, `RET 8` | = |
| `CMapHeaderData::TPlayerSlotAttributes::readMapPlayerSlot` | 4c3bb0 | 4c3cb0 | `(file, int version) → void` | = |
| `NewSMapHeader::readVictoryCondition` | 4c2ec0 | 4c2fc0 | `(char type, file) → int (always 0)` | = |
| `NewSMapHeader::readLossCondition` | 4c3940 | 4c3a40 | `(char type, file) → int` | = |
| `NewSMapHeader::get` | 4c5ac0 | 4c5bc0 | `(const char* dir, const char* name, int) → int` | = |
| `game::applyMapHeaderAvailability` | 4c4af0 | 4c4bf0 | `() → void` | = |
| `game::validateVictoryLossConditions` | 4bf440 | 4bf540 | `(bool full) → void` | = |
| `game::readMapHeroSetups` | 4c29a0 | 4c2aa0 | `(file, int version) → void` | = |
| `game::initNewGame` | 513530 | 5131b0 | `(int, int, NewSMapHeader*, file) → void` | = |
| `NewfullMap::read` | 4fdce0 | 4fda00 | `(file, int size, u8 underground, int version) → int` | = |
| `NewfullMap::init` | 4fdb40 | 4fd860 | `(int size, u8 underground)` | = |
| `NewfullMap::readMapLayer` | 4fe870 | 4fe590 | `(file, int size, int level) → int` | = |
| `NewfullMap::readMapObjects` | 504ac0 | 5047b0 | `(file, int version) → int (1 / −1)` | = |
| `NewfullMap::readObjectType` | 503dd0 | 503ac0 | `(file, CObjectType&) → int (1, 100, −1)` | = |
| `NewfullMap::rebuildObjectTypeIndex` | 504910 | 504600 | `()` | = |
| `NewfullMap::loadObjectTypeTemplates` | 5063f0 | 5060e0 | `()` (`TObjectTypeTable::load` 514f90 / 514c10) | = |
| `NewfullMap::readObject` | 503450 | 503140 | `(file, CObject*, int version) → int (1 / −1)` | = |
| `NewfullMap::readTimedEventList` | 4fc690 | 4fc3b0 | `(file, int version) → int` | = |
| `TTimedEvent::Read` | 4fc830 | 4fc550 | `(file, int version) → int` | = |
| `readArtifactData` / `readSpellScrollData` / `readResourceData` | 4ff770 / 4ff940 / 4ffb20 | 4ff490 / 4ff660 / 4ff840 | `(file, CObject*)` | = |
| `readTreasureData` | 4ff4a0 | 4ff1c0 | `(file, TreasureData*) → int` | = |
| `readBlackBox` / `readBlackBoxData` / `readEventData` | 4ffd00 / 500240 / 500f00 | 4ffa20 / 4fff60 / 500c20 | `(file, …, int version)` | = |
| `readScholarData` / `readMineData` / `readAbandonedMineData` | 501180 / 501670 / 501780 | 500ea0 / 501390 / 5014a0 | `(file, CObject*)` | = |
| `readSignData` / `readMonsterData` / `readGeneratorData` | 5018c0 / 501a00 / 4ff390 | 5015e0 / 501720 / 4ff0b0 | `(file, CObject*)` | = |
| `readTownData` / `readHeroData` / `readGarrisonData` | 502040 / 502810 / 503050 | 501d60 / 502530 / 502d40 | `(file, CObject*, int version)` | **readHeroData differs**, §8 |
| `pickAlignment` (`__fastcall`) | 5134e0 | 513160 | `ECX=mask, DL=noRandom → int` | = |
| `TSeerHut::read` / `TQuestGuard::read` | 5749e0 / 5738b0 | 574660 / 573530 | `(file)` | = |
| `createQuest` (`__fastcall`) | 573610 | 573290 | `ECX=type, EDX=bool → type_quest*` | = |
| `type_quest::loadFromMap` (the common tail of every vtable `+0x30` reader) | 56d120 | 56ce50 | `(file)` | = |
| `resolveRandomDwellings` / `placeObject` / `initializeShipyardBoatPositions` | 5031b0 / 506170 / 501430 | 502ea0 / 505e60 / 501150 | `()` / `(int index, int flag) → 0`, `RET 8` / `()` | = |
| `NewfullMap::setObjectType` | 506570 | 506260 | `(CObject*, int type, int subtype, int terrain)`, `RET 0x10` | = |
| `generateHeightMap` / `H3MainSetup::DrawItem` | 5056b0 / 505880 | 5053a0 / 505570 | `(CObject*, char heights[48])` / `(cell, H3ObjectDraw*)` | 1 instruction, §8 / = |
| `calculateCellExtra` / `calcCellExtra` | 506060 / 505c60 | 505d50 / 505950 | `(cell, int flag)` | = |
| `type_obscuring_object::obscureCell` / `restoreCell` | 4d7840 / 4d7950 | 4d7550 / 4d7660 | `(int type, int setup)` / `()` | = |
| `game::hasFlag` (`__fastcall`) / `type_point::isValid` | 40fc00 / 4b1090 | 40fd00 / 4b1160 | `ECX=type → bool` / `() → bool` | = |
| `rand` (CRT, `__cdecl`) / `Random::Range` (`__fastcall`) | 61842c / 50c7c0 | 6174bc / 50b0f0 | | = |

## 1. File, read primitives, common mechanisms

### 1.1. `TAbstractFile` and `TGzFile`

- `TAbstractFile` is an abstract class: vtable `[0]` — destructor (scalar deleting), `[1]` (`+4`) — `int read(void*,
  int)`, `[2]` — `write`. All map readers call only `CALL [vtable+4]` with `PUSH n; PUSH buf; MOV ECX,file`. **[asm]**
- `TGzFile` (8 bytes): `+0` vtable, `+4` `gzFile`. The constructor `0x4d6eb0` calls `gzopen(path, mode)` and throws
  the C++ exception `TGzFile::TOpenFailure` on `NULL`. `read` is `gzread(+4, buf, n)`; the result is passed through
  unchanged. **[asm]**
- `gzread` is zlib 1.1.3. We already have a port with a diff test: `h3/res/gzip.*` and `Diff_Gzip`
  (`tests/difftest/diff_gzip.cpp`). Properties that matter for maps:
  - A file without the gzip signature is read "transparently", as is. A map may be uncompressed.
  - Concatenated gzip members are read one after another.
  - Return value: the number of bytes read (fewer than `n` — end of data); `0` — end; **`−1`** — on
    `Z_DATA_ERROR`/`Z_ERRNO`. The error is "sticky": every later call returns −1 at once and does not touch the buffer.

### 1.2. How read results are checked (important for 1-to-1)

The code uses four patterns:

| Pattern | Code | Short read | `gzread == −1` |
|---|---|---|---|
| **U** | `CMP EAX,n; JNC ok` (unsigned `ret < n` → error) | error | **success** (`0xFFFFFFFF ≥ n`) |
| **Z** | `TEST EAX,EAX; JZ err` (only `ret == 0`) | error for a 1-byte read, otherwise success | **success** |
| **S** | `CMP EAX,n; JGE ok` (signed) | error | error |
| **—** | result not checked | | |

For 1-byte reads, U and Z behave identically. The "chk" column in the tables below names the pattern. When a read
fails but the failure is not noticed, the destination **is left unchanged**: it keeps stack garbage or its previous
value. Example: the hero "placeholder" count in §2.6 is read into a variable that held a pointer just before. On
`−1` from `gzread` (corrupted stream) the loader almost everywhere "swallows" the error and keeps working on stale
data. **[asm]**

### 1.3. Strings

**`NewSMapHeader::readString`** `0x4c5cd0` (`0x4c5dd0`), `int __fastcall(TAbstractFile*, std::string*)`. **[asm]**

1. Reads `u32 len` (chk **U**; on error returns −1 without touching the string).
2. If `len ≤ 0` or `len ≥ 0xFFFF` (signed): the string **is cleared** (`erase`; a shared buffer is split first) and
   the function returns `len` **without reading the string bytes**. So with `len > 0xFFFE` the next read starts in the
   middle of the text (desync, §9). With a negative `len` the caller gets a negative code and treats it as an error.
3. Otherwise `buf = H3Malloc(len+1)`, zeroed, and `len` bytes are read (chk **S**). On a short read the function
   returns −1 and **the buffer leaks**.
4. `strlen(buf)` bytes are copied into the string, that is everything up to the first `\0`. The buffer is freed and
   the function returns `len`.

**`readLengthPrefixedString`** `0x4858b0` (`0x485f00`), `__fastcall(ECX = output string, EDX = file)`, returns by
value. **[decomp]**

1. `u32 len` (chk —; if the read fails, `len = 0` because the variable is zeroed beforehand).
2. `len ≥ npos` (`0x63a60c`) → `std::_Xlen` (`length_error` exception). A string of `len` zero bytes is created. A huge
   `len` gives `bad_alloc`.
3. The bytes are read in chunks of ≤ `0x200` into a stack buffer and copied into the string; results are not checked.
   **The string length equals `len`**, embedded zero bytes are kept (unlike `readString`).

Which one is used where: `readString` — map name and description, rumors, event texts, guard messages, signs,
monsters, town name. `readLengthPrefixedString` — hero names in the header, biographies, quest texts.

**Strings in stack buffers**: the object template name (§5.2) and the hero object name (§6.6) are read into a
100-byte stack buffer without a length check. Hero names are then copied with `strcpy` into fixed-length fields. This
is an overflow, and it does happen on real maps (§6.6, §9).

### 1.4. Random number generator

`rand` `0x61842c` (`0x6174bc`) is the MSVC 6 CRT: `holdrand = holdrand*214013 + 2531011`, result
`(holdrand >> 16) & 0x7fff`. `holdrand` lives in the per-thread data (`_getptd`) of the **image's** CRT.
`Random::Range(min, max)` `0x50c7c0` (`0x50b0f0`): returns `max` when `max == min` and `min` when `max < min`, **without
calling rand**; otherwise `rand() % (max-min+1) + min`. Ours is `h3/core/random.*`.

RNG calls while reading a map, in execution order (all within `loadMap`):

| Where | Call | Condition |
|---|---|---|
| `readMapObjects`, before the object loop | `Range(0,255)` | always, once (default for field `+0xA` of new objects) |
| `readObject` → `readMonsterData` | `Range(1,7)` / `Range(1,10)` / `Range(4,10)` | disposition 1 / 2 / 3 |
| `readObject` → `readScholarData` | `Range(0,2)`, then `Range(0,3)` or `Range(0,n−1)` | bonus type `0xFF` |
| `readObject` → `readAbandonedMineData` | `Range(1, popcount(mask))` | always (rand — with ≥ 2 resources) |
| `readObject` → `readHeroData` | `getStartingHeroId` → `Range(1,n)` | random hero with no hero chosen in the lobby |
| `readObject` → `readTownData` | `pickAlignment(0xFF/0x1FF)` → `Range(1,8/9)` | random town (`0x4d`) with no sample player and no owner |
| `readObject` → `TSeerHut::read` | RoE: `rand()` at the start; all versions: `rand() % (names − huts)` | always |
| `readObject` → `TSeerHut::read` / `TQuestGuard::read` | `rand()` in the `type_quest` constructor (`+0x38 = rand() % 3`), before the name choice | per quest made (hut or guard) |
| `readMapObjects`, after each object | `Range(0,255)` → `CObject+0xA` | always |
| `resolveRandomDwellings` | `pickAlignment(mask)` → `Range(1,k)`, then `Range(min,max)` | per random dwelling |
| `game::initNewGame` (header path) | `Range(1, n)` | per present player slot with ≥ 2 allowed towns |

`game::newMap` also uses the RNG before `loadMap`: for each of the 156 heroes it calls `Range(0,50)`,
`setRandomHeroArmies`, `Range(1,255)`. A diff test must seed the RNG (the image's `srand`) right before `loadMap`.
**[decomp]** **Ported** (2026-10-17, `h3::map::NewMapHeroes`, docs/findings.md "The in-game hero"): per hero
`Range(0,50)`, then `setRandomHeroArmies`: `Range(low,high)` of troop 1, `Range(1,100)` (troop 2 if ≤ 88: its
`Range` when it is a creature, not −1 or a war machine), `Range(1,100)` (troop 3 if ≤ 25: its `Range` unless −1) — a `Range` with
`max ≤ min` calls no `rand`; then `Range(1,255)`. `setupOrigData` makes 2 × 156 calls (in `hero::initialize`).

### 1.5. Versions

Exactly three are supported: `0x0E` (RoE), `0x15` (AB), `0x1C` (SoD). Two more places compare `version < 0x1C` /
`version > 0x1B`, which is equivalent to "not SoD". Any other version is a header error (§2.2). The test maps
include `0x33` (2 WoG maps) — the original rejects them. **[asm] [data]**

The version number comes from two sources: the function argument and the **global** `pH3Main->mapInfo.mapVersion`
(`[0x699538]+0x1f86c`). On the normal path these are the same value, but the stand must set the global (§10). The
source is stated for every branch.

### 1.6. Globals read or written while reading a map

RUS addresses come from `re\match\data_map.csv`.

| ENG | RUS | What |
|---|---|---|
| 699538 | 698560 | `pH3Main` (the `game` object, `0x4E7D0`) |
| 69779c | 6967bc | u8: the game is a campaign |
| 69928c | 6982b4 | `g_lodSearchModePtr` (int* to the resource mode 0..3) |
| 699290 | 6982b8 | `g_gameContextFeatures`: 4 × `bitset<4>` = `{1,3,5,0xF}` (C++ initializer `0x4ed1a0`) |
| 6a5dc4 | 6a4ddc | `genrltxt.txt` (`TTextResource`, lines — vector at `+0x20`) |
| 660b68 | 65fb98 | pointer to the artifact table (`0x20` per entry) |
| 687fa8 | 686fc8 | pointer to the spell table (`0x88`) |
| 660428 | 65f458 | pointer to `GlobalObjectSettings` (232 × `0x10`, field `+8` — `objectID`) |
| 6a7a54 | 6a6a6c | `objnames` (only for error messages) |
| 69e780 | 69eb30 | seer name text (`seerhut.txt`) |
| 69fb80 | 69eb9c | `HeroId[8]` — heroes chosen in the lobby |
| 6996e0 | 698708 | `vector<int>` of templates without `.msk` (begin `+4`, end `+8`) |
| 6783c8, 6783cc | 6773e8, 6773ec | map width and height (int) |
| 6992d4 | 6982fc | `pH3Pathfinder` (`searchArray::close`) |
| 6995c0 | 6985e8 | progress bar sprite (0 — `incProgressBar` does nothing) |
| 697428 | 696448 | static buffer for the path and message text |
| 6747b4 | 6737d4 | `int[9][14]` creatures by faction and level (0..6 basic, 7..13 upgraded) |
| 63d570 | 63c550 | `int[80]` creature of a type-17 dwelling by subtype |
| 677938 | 676958 | `int[][4]` creatures of a type-20 dwelling (Elemental Conflux: 112,114,113,115; Golem Factory: 32,33,116,117) |
| 6834a8 | 6824b0 | file masks of the scenario list |

## 2. Header: `NewSMapHeader::read` `0x4c4050` (`0x4c4150`)

### 2.1. The `NewSMapHeader` structure (`CMapHeaderData`, H3API `H3MapInfo`, `0x304`)

The constructor `0x45a480` (`0x45a890`) sets: `+0` = 0; `+5..+0xA` = 0; vector `+0x20` empty; `+0x30` = `0xFF`,
`+0x78` = 0, `+0x79` = `0xFF`; `+0x7c` = `0xFF`, `+0x9e` = 0, `+0x9f` = `0xFF`; 8 × `TPlayerSlotAttributes()`
`0x45a630` (`0x45aa40`); `std::map` at `+0x2c0`; strings `+0x2d0`, `+0x2e0` = `""`; `+0x2f0..+0x303` = 0. Destructor
`0x45a9e0` (`0x45adf0`). **[decomp]**

| Off. | Type | Field | H3API |
|---|---|---|---|
| 00 | i32 | version | `mapVersion` |
| 04 | u8 | has players | `hasPlayers` |
| 05 | u8 | difficulty | `mapDifficulty` |
| 06 | u8 | number of "human or computer" slots | `computerPlayableCount` (the H3API name is wrong) |
| 07 | u8 | number of "human only" slots, at least 1 | `humanOnlyCount` |
| 08 | u8 | number of "human may play" slots | `humanOnly_8` |
| 0B | u8 | hero level limit (RoE: 0) | `maxHeroLevel` |
| 0C | u8 | has teams | `hasTeams` |
| 0D | u8[8] | team of each player (no teams: `i`) | `playerTeam` |
| 18 | i32 | map size | `mapDimension` |
| 1C | u8 | has underground | `hasUnderground` |
| 20 | `vector<int>` (+24 begin, +28 end, +2C cap) | hero "placeholders" (§2.6) | `_f_20` |
| 30 | 0x4C | victory condition (§2.4) | `victory` |
| 7C | 0x24 | loss condition (§2.5) | `loss` |
| A0 | 8 × 0x44 | player slots (§2.3) | `playerAttributes` |
| 2C0 | `std::map<int, type_map_hero_info>` | customized heroes (§2.6) | `playerHeroes` |
| 2D0 | string | name | `mapName` |
| 2E0 | string | description | `mapDescription` |
| 2F0 | `bitset<156>` (5 × u32) | allowed heroes | `expansionHeroes` |

### 2.2. Read sequence **[asm] [data]**

`this` = the header, `v` = the version read, `arg` = the second argument (map index within the campaign).

| # | File field | Size | Condition | Destination | chk | Note |
|---|---|---|---|---|---|---|
| 0 | — | | | `+2d0`, `+2e0` | | both strings are cleared first |
| 1 | version | u32 | | `+00` | U | |
| — | | | `v ∉ {0x1C,0x0E,0x15}` | `+2d0` := `genrltxt[431]` | | "Old map format" (line 431 of the RUS `genrltxt.txt`); **return −1** |
| 2 | has players | u8 | | `+04` = (b≠0) | U | |
| 3 | size | u32 | | `+18` | U | |
| 4 | underground | u8 | | `+1C` = (b≠0) | U | |
| 5 | name | readString | | `+2D0` | <0 | |
| 6 | description | readString | | `+2E0` | <0 | |
| 7 | difficulty | u8 | | `+05` | U | |
| 8 | level limit | u8 | `v ≠ 0x0E` | `+0B` | — | RoE: `+0B` = 0 |
| — | | | | `+06..+08` = 0 | | |
| 9 | 8 player slots | §2.3 | | `+A0 + i·0x44` | — | counters below |
| 10 | victory type | u8 | | `+30` | U | `+78` = 0, `+79` = `0xFF`; if ≠ `0xFF` — `readVictoryCondition` (§2.4) |
| — | | | campaign | `+30`/`+31`/`+74` | | §2.4, override |
| 11 | loss type | u8 | | `+7C` | U | `+9E` = 0, `+9F` = `0xFF`; if ≠ `0xFF` — `readLossCondition` (§2.5) |
| 12 | has teams | u8 | | `+0C` | U | |
| 13 | teams | 8 × u8 | `+0C ≠ 0` | `+0D..+14` | U | otherwise `+0D+i` = `i` |
| 14 | allowed heroes | 16 / 20 bytes | RoE / otherwise | `+2F0` | — | §2.6 |
| 15 | hero "placeholders" | u32 + n × u8 | `v ≠ 0x0E` | `+20` | — | §2.6 |
| 16 | customized heroes | u8 + entries | `v = 0x1C` | `+2C0` | — | §2.6 |
| 17 | padding | 31 bytes | | — | U | −1 on error; otherwise **return 0** |

Counters after each slot (`b0` — "human may play", `b1` — "computer may play"): if `b0`: when `!b1` — `+07`++, and
`+08`++; if `b0 || b1` — `+06`++. After the loop: if `+07 == 0`, then `+07` = 1.

Campaign victory override: if `[0x69779c]` (campaign flag) is set and `pH3Main->campaignInfo.bigCampaignIndex`
(`+0x1f45c`) is 10 with `arg == 2` → `+30` = 11, `+31` = 0; 11 with `arg == 2` → `+30` = 12, `+74` = `0x70` (112 days);
12 with `arg == 0` → `+30` = 11, `+31` = 1. This is how conditions 11 ("defeat all monsters") and 12 ("survive N
days") are set; the map editor does not offer them.

Every error returns −1. The header then stays partially filled, and strings and vectors already started are not freed.
The return values of `readVictoryCondition`/`readLossCondition` are not checked.

### 2.3. Player slot: `readMapPlayerSlot(file, version)` `0x4c3bb0` (`0x4c3cb0`) **[asm] [data]**

`TPlayerSlotAttributes` (`0x44`, H3API `H3PlayerAttributes`). Constructor: `+00/+01` = 0, `+04` = −1, `+08` = 0,
`+0A/+0B` = 0, `+18` = 0, `+1C/+20` = −1, `+24` = 0, `+30` = 0, vector `+34` empty. No reads are checked.

| File field | Size | Condition | Destination / conversion |
|---|---|---|---|
| human may play | u8 | | `+00` = (b≠0) |
| computer may play | u8 | | `+01` = (b≠0) |
| AI tactic | i8 | | `+04` = (int)(signed char) |
| allowed towns | u8 | RoE | `+08` (u16) = b |
| (unknown byte) | u8 | SoD | read and discarded (maps contain 0, 1 and garbage) **[data]** |
| allowed towns | u16 | AB, SoD | `+08` |
| random town | u8 | | `+0A` = (b≠0); if set — `+09` \|= 1 (bit 8 of the mask, Conflux) |
| — | | | if bit 1 of `g_gameContextFeatures[*g_lodSearchModePtr]` is clear (no AB) — `+08 &= 0xFEFF` |
| has main town | u8 | | `+0C` = (b≠0); `+10` = −1 |
| generate hero | u8 | main town, not RoE | `+0B` = (b≠0) (RoE: `+0B` = 1; without a main town: 0) |
| main town type | i8 | main town, not RoE | `+10` = (int)(signed char) (H3API `generateHero`) |
| x, y, z | 3 × u8 | main town | `+14` (u16): low 10 bits = x; `+16` (u16): 10 bits = y, bits 10..13 = z & 0xF |
| random hero | u8 | | `+18` = raw byte |
| main hero | u8 | | `+1C`: `0xFF` → −1; RoE: `0x80` → `0x92`, `0x81` → `0x9C` (see §11); `+30` = 0 |
| portrait | u8 | hero ≠ −1 | `+20` (same conversion) |
| name | readLengthPrefixedString | hero ≠ −1 | **`strcpy` into `+24` (12 bytes)** with no length limit |
| — | | hero = −1 | `+20` = −1, `+24` = `\0` |
| — | | | vector `+34` is cleared |
| "placeholder power" | u8 | not RoE | `+30` = b |
| hero count | u32 | not RoE | vector `+34` → size `n` (`insert` or `erase`) |
| ×n: hero | u8 | `(int)n > 0` | `vec[i].id` (`0xFF` → −1) |
| ×n: name | readLengthPrefixedString | | `vec[i].name` (`type_map_hero_identity`, `0x14` = `{int id; string name}`) |

`g_gameContextFeatures` `0x699290` (`0x6982b8`) — 4 × `bitset<4>`, filled by the C++ initializer `0x4ed1a0`
(`0x4ecea0`): `{1, 3, 5, 0xF}`. The index is the value behind `g_lodSearchModePtr` `0x69928c` (resource mode 0..3).
Bit 1 ("AB present") is set in modes 1 and 3. **[decomp]**

Name overflow: 72 slots in the test maps have a name of length ≥ 12, at most 19 **[data]**. Lengths 12..15 overwrite
`+30..+33`; for non-RoE this field is overwritten afterwards anyway. Lengths 16..19 also overwrite `+34..+37` (the
allocator byte and padding). From 20 characters on, the `begin` pointer of the vector at `+38` would be corrupted.

### 2.4. Victory: `readVictoryCondition(type, file)` `0x4c2ec0` (`0x4c2fc0`) **[asm] [data]**

First it reads `u8` → `+31` = (b≠0) ("normal victory allowed") and `u8` → `+32` = (b≠0) ("also applies to AI").
Then `switch ((int)(signed char)type)`, jump table `0x4c3224`, values 0..12, the rest carry no data:

| Type | Meaning | Data (no reads checked) |
|---|---|---|
| 0 | acquire artifact | RoE: u8 → `+34`; otherwise **i16** → `+34` (sign-extended) |
| 1 | accumulate creatures | RoE: u8 / otherwise i16 → `+38`; u32 → `+3C` |
| 2 | accumulate resource | i8 → `+40`; u32 → `+44` |
| 3 | upgrade town | u8 x,y,z → `+48/+4C/+50` (i32); u8 → `+54` (hall); u8 → `+55` (castle) |
| 4 | build grail | u8 x,y,z → `+48/+4C/+50`, each `0xFF` → −1 |
| 5 | defeat hero | u8 x,y,z → `+58/+5C/+60` |
| 6 | capture town | u8 x,y,z → `+48/+4C/+50` |
| 7 | defeat monster | u8 x,y,z → `+68/+6C/+70` |
| 8, 9, 11 | all dwellings / all mines / all monsters | — |
| 10 | transport artifact | u8 → `+34`; u8 x,y,z → `+48/+4C/+50` |
| 12 | survive | u32 → `+74` |

After the `switch` it **always** calls `game::validateVictoryLossConditions(pH3Main, false)` `0x4bf440`. That function
works on **`pH3Main->mapInfo`**, not on `this` (on the normal path they are the same object). The type is taken from
`+0x1f89c`. **[decomp]**

- Type 0, 4 or 10: it counts players with `isDead[i] == 0` (`+0x1f636`). If exactly one, `allowNormal` (`+0x1f89d`)
  := 0. Otherwise, outside a campaign, `allowNormal` := **1**. In a campaign the decision depends on
  `bigCampaignIndex` and `campaignMapIndex`: for campaigns 2/3/5/7/8/14/15/16/18 by a table of map indices (branches in
  `0x4bf440`), otherwise 1.
- Type 5: `allowNormal` := 1.
- Net effect: on a regular map with the condition "artifact", "grail", "transport artifact" or "defeat hero", the flag
  from the file **is replaced with 1** unless exactly one player is "alive" before reading. The state of `isDead[]`
  before reading is left over from the previous game or initial; it must be reproduced (§10).

### 2.5. Loss: `readLossCondition(type, file)` `0x4c3940` (`0x4c3a40`) **[asm]**

| Type | Meaning | Data |
|---|---|---|
| 0 | lose town | u8 x,y,z → `+80/+84/+88` |
| 1 | lose hero | u8 x,y,z → `+8C/+90/+94` |
| 2 | time expires | u16 → `+9C` (chk U; on error the function returns −1, which is ignored) |
| others | | — |

### 2.6. Heroes in the header **[asm] [data]**

- **Allowed heroes** (`+2F0`, `bitset<156>`, bit `i` = byte `i>>3`, bit `i&7`):
  - RoE: `+2F0..+303` are zeroed; 16 bytes are read (128 bits, chk —) → bits 0..127. If **not** a campaign, bits
    128..143 (Conflux heroes) are set to 1, while 144..155 stay 0.
  - AB/SoD: 20 bytes → bits 0..155. Bits 156..159 from the file are dropped.
- **"Placeholders"** (`+20`, `vector<int>`): the vector is cleared. Not RoE: `u32 n` (chk —; if the read fails, `n`
  keeps garbage — the value returned by `FUN_0054de10`), then `n` times `u8` → `push_back((int)b)`. In all 432 maps
  `n = 0` **[data]**.
- **Customized heroes** (`+2C0`, `std::map<int, type_map_hero_info>`): the map is cleared. SoD only: `u8 n`, then `n`
  entries: `u8 hero` (key), `u8 portrait` (`0xFF` → −1), name `readLengthPrefixedString`, `u8 players`
  (`bitset<8>`). The value is `type_map_hero_info` `0x4c4980` (`0x4c4a80`) `{+0 int portrait; +4 string name;
  +0x14 bitset<8> players}`. Insertion is `std::map::insert`: **a repeated key does not replace** the entry, the first
  one stays. Present in 90 maps.
- **Padding**: 31 bytes (chk U).

### 2.7. Where else the header is used

- `NewSMapHeader::get(dir, name, arg)` `0x4c5ac0` (`0x4c5bc0`): path = `dir + "\" + name`; opens
  `TGzFile(path, "rb")` and calls `read(file, arg)`. Returns −1 on a negative result, otherwise 0. The `TOpenFailure`
  exception is not caught.
- `game::initNewGame(…, header = NULL, file = NULL)` (scenario window): `get(&mapInfo, saveDirectory +0x1f7d4,
  filename +0x1f6d9, arg)`, **return code not checked**. Then `applyMapHeaderAvailability`. If the version is valid
  (even if reading stopped after the version): `setMapSize(size, size)`, `playersInfo` (`+0x1f6a0`): player indices;
  for each present slot a random town among the allowed ones (`Range(1, n)`) → `townType[i]` (`+0x1f6b0`); then teams
  and AI; finally `+0x1f841` = 1. `getHeader` uses `+0x1f841` to decide whether to list the map. **[decomp]**
- `getHeader` (new game): copies `mapInfo` into the list entry, then the name (`strncpy` 0x3C), description (300) and
  file time. If the version is valid but `hasPlayers == 0`, the description is replaced with `genrltxt[507]`.
  `getHeaders` adds the map to the list if `getHeader` returned 0 and (single player, or `+08 > 1`, that is at least
  two "human may play" slots). **[decomp]**

### 2.8. `game::applyMapHeaderAvailability` `0x4c4af0` (`0x4c4bf0`) **[asm] [data]**

Called right after reading the header (in `loadMap` and `initNewGame`):

1. `heroOwner[i]` (`+0x4df18`, 156 bytes) := `0xFF` if bit `i` of `mapInfo +2F0` is set, otherwise `0x40`
   ("unavailable").
2. For each customized hero: if `players ≠ 0xFF` → `heroMayBeHiredBy[hero]` (`+0x4dfb4`, `int`) := `players`.
3. If the victory type is 0 or 10 → `artifactBanned[victory.artifactId]` (`+0x4e2b4`) := 1. (In `loadMap` this array
   is overwritten in full almost immediately — §3.2.)

## 3. `game::loadMap(file)` `0x4c2110` (`0x4c2210`): data before the map body **[asm] [data]**

Ported: `src/h3/map/h3m_scenario.*` (`ReadScenario`, `ApplyMapHeaderAvailability`, `ReadMapHeroSetups`) and
`game::ArtifactSpells`; diff tests `Diff_H3m_Scenario`, `Diff_H3m_ArtifactSpells` (docs/findings.md).

### 3.1. Start

1. `NewSMapHeader::read(&mapInfo = this+0x1f86c, file, (int)(signed char)campaignInfo.campaignMapIndex (+0x1f45a))`;
   on `< 0` → **return false**.
2. `applyMapHeaderAvailability()`.
3. Map width/height globals `0x6783c8`, `0x6783cc` := `mapInfo.size`.
4. `searchArray::close(pH3Pathfinder [0x6992d4])` `0x4b1260` (`0x4b1330`): frees the cell arrays (the pathfinder: `re/notes/pathfinder.md`).
5. If `mapKind` (`+0x1f698`) < 1: `heroOwner[128..155]` := `0x40`.

### 3.2. Banned artifacts (`artifactBanned`, `+0x4e2b4`, 144 bytes, 1 = never generated randomly)

H3API calls this array `artifactsAllowed`, but it is a ban list: the victory artifact and quest artifacts are also
marked there.

1. `ban[i]` := `artTraits[i].disabled` (`+0x1C` of the `0x20` entries of the table `pH3ArtifactSetup` `[0x660b68]`),
   `i` = 0..143.
2. If `mapKind < 2`: `ban[k..143]` := 1, where `k = 0x81` for `mapKind = 1` and `0x7F` for `mapKind = 0`.
3. If the version is not RoE:
   - AB: a temporary `bitset<144>` is filled by the rule `artTraits[i].comboID (+0x14) ≠ −1` (combination artifacts),
     then **17 bytes** are read (chk —) and bits 0..128 are overwritten with the file data.
   - SoD: **18 bytes** → bits 0..143.
   - `ban[i]` := `ban[i] || bit[i]`.

### 3.3. Spells, shrines, skills

- RoE and AB: `disabledSpells[i]` (`+0x4A`, 70 bytes) := bit `0x2000` (`spellFromArtifact`) of `pH3Spell[i].flags`
  (`[0x687fa8] + i·0x88 + 0xC`); `bannedSkills` (`+0x4e658`, 28 bytes) := 0.
- SoD: 9 bytes (chk —) → `bitset<70>`. For each spell `s` with its bit set in the file: for each artifact `j`
  (0..143) with `artTraits[j].newSpell (+0x1D) ≠ 0` and `ban[j] == 0`, `markArtifactSpells(tmp, j)` `0x4d95c0`
  (`0x4d92d0`) is called. If the result contains `s`, `ban[j]` := 1 (a banned spell bans the artifacts that grant it).
  Then `disabledSpells[s]` := file bit `|| (flags & 0x2000)`. Then 4 bytes (chk —) → 28 bits → `bannedSkills[i]`.
  - The `_Xran` check in the loop compares the **byte offset** `s·0x88` with `0x2530` (ENG `JC`, RUS `JL`) and never
    fires.
  - `markArtifactSpells(out, art)` **[asm] [data]**: a jump table on `art − 0x56` (`0x4d9800`/`0x4d97dc`): 86 — every
    spell 0..69 with school (`+0x1C`) bit 2 (fire), 87 — bit 1 (air), 88 — bit 4 (water), 89 — bit 8 (earth); 123 —
    spells 0 and 1; 124 — every spell with level (`+0x18`) 5; 128 — spell 26; 135 — spell 57; other artifacts —
    nothing. Then spell 57 is cleared for every artifact except 135.
- `disabledShrines` (`+0x04`) := a copy of `disabledSpells` (70 bytes).

### 3.4. Rumors

`u32 n` (chk U → false). The vector `+0x4e648` (`game::TRumour`, `0x14`: `{string text; u8 used @+0x10}`) is resized
to `n` (`insert`/`erase`; a huge `n` gives `bad_alloc`). For each rumor: `readString` into a **temporary** string (the
rumor name is **discarded**), then `readString` → `text`; if either call returns < 0 — false. `used` := 0.
New elements take `used` from the stack (byte 16 of the ban buffer `[EBP-0x70]`); it only shows after a failed read.

### 3.5. Hero setups (SoD only)

1. Customized heroes from `mapInfo +2C0` are copied into `heroSetup[hero]` (`+0xA4 + hero·0x334`, H3API
   `H3SetupHero`). If `portrait ≠ −1` → `+20` = 1, `+21` = portrait. If the name length ≠ 0 → `+0C` = 1,
   `strncpy(+0D, name, 13)`, `+19` = 0.
2. `game::readMapHeroSetups(file, version)` `0x4c29a0` (`0x4c2aa0`), 156 heroes in a row, no reads checked. The
   "has custom …" flags are only **set to 1**, never cleared; without custom data the fields keep their previous
   values. "Has setup" is read into the top byte of the `file` argument's stack slot (`[EBP+0xb]`), all other values
   into locals that **persist between heroes**: after a short read the previous values are used, counts included, so
   on a cut file the original can write anywhere. `version` is not used. The backpack loop re-reads the count byte
   `+300` on every iteration: entry 64 (the 65th) overwrites the count itself and sets `+306` to `0xFF`; entry 65 hits
   the biography string `+308`. Custom-hero numbers are bytes (0..255): ≥ 156 writes past the setups.

| File field | Size | Condition | Destination (`H3SetupHero`) |
|---|---|---|---|
| has setup | u8 | | if 0 — next hero |
| has experience | u8 | | `+1A` = 1 |
| experience | u32 | has experience | `+1C` |
| has skills | u8 | | `+22` = 1 |
| skill count | u32 | has skills | `+24` (i32) |
| ×n (`n > 0`, **no limit of 8**): skill, level | u8, u8 | | `+28+i`, `+30+i` — with `n > 8` writes past the arrays |
| has artifacts | u8 | | `+67` = 1 |
| 19 slots | 19 × i16 | has artifacts | `+68 + i·8` (id, i32), `+6C + i·8` = −1 |
| backpack size | u16 | has artifacts | `+300` = **low byte only** |
| backpack | i16 × (low byte) | | `+100 + i·8` = id, `+104` = −1; more than 64 overflows |
| — | | has artifacts | slot 16 (catapult): id = 3, subtype = −1 |
| has biography | u8 | | `+306` = 1; readLengthPrefixedString → `+308` |
| gender | i8 | | if ≠ −1: **`int` into `+318`** (4 bytes) |
| has spells | u8 | | `+31C` = 1; 9 bytes → bits 0..69 at `+320` |
| has primary skills | u8 | | `+32C` = 1; 4 × u8 → `+32D..+330` |

### 3.6. Cleanup and the map body

Vectors with ends at `+0x4e684`/`+0x4e704` (stride `0x10`, 8 + 8 — monoliths), `+0x4e784`, `+0x4e794`, `+0x4e7a4`
and the pair vector at `+0x4e7bc` (monster identifiers, §6.1) are set to `end = begin`. In H3API `monolithTwoWay`
starts 4 bytes earlier. Then
`NewfullMap::read(&mainSetup = this+0x1fb70, file, mapInfo.size, mapInfo.hasUnderground (u8 +0x1f888), mapInfo.version)`;
`loadMap` returns `result ≥ 0`. `game::newMap` itself does **not check** this result.

## 4. Map body: `NewfullMap::read` `0x4fdce0` (`0x4fda00`) **[asm] [data]**

### 4.1. `NewfullMap` (H3API `H3MainSetup`, `0xF5C`)

`+00` templates (`CObjectType`, `0x44`); `+10` objects (`CObject`, `0xC`); `+20` `vector<CSprite*>` — template DEFs;
`+30` `TreasureData` (`0x4C`); `+40` `MonsterData` (`0x30`); `+50` `BlackBoxData` (`0xE4`); `+60` `TSeerHut` (`0x13`,
packed); `+70` `TQuestGuard` (4); `+80` `TTimedEvent` (`0x34`); `+90` `TTownEvent`; `+A0` hero placeholders (`0x10`);
`+B0` `vector<type_quest*>`; `+C0` random dwellings (`0x10`); `+D0` cells; `+D4` size; `+D8` underground;
`+DC` 232 lists of library templates by type (from `objects.txt`, `loadObjectTypeTemplates` `0x5063f0`
(`0x5060e0`), called once at startup; §5.3). Constructor `0x4fd6b0` (`0x4fd3d0`). Vectors are VC6: `+0` allocator, `+4`
begin, `+8` end, `+C` cap.

### 4.2. Sequence

1. `init(size, underground)` `0x4fdb40`: `+D4` = size, `+D8` = underground. Old cells are destroyed
   (`eh_vector_destructor_iterator`, `H3Free`). All quests in `+B0` are deleted (`(*vtbl[0])(1)`), `end = begin`.
   `n = (underground ? 2 : 1)·size²`; cells: `H3Malloc(n·0x26 + 4)`, `n` is stored in `[0]`, followed by `n` ×
   `NewmapCell::NewmapCell` `0x4fdca0`. The visibility global `pH3TileVision` is recreated as `H3Malloc(2n)` and zeroed.
2. `readMapLayer(file, size, 0)`; with underground also `readMapLayer(file, size, 1)`; on < 0 → −1.
3. `incProgressBar(1)`.
4. Vectors `+00`, `+10`, `+C0`, `+30`, `+40`, `+50`, `+60`, `+70`, `+80`, `+90`, `+A0` are cleared (`+20` is not; it is
   rebuilt in §5.1), as are the game vectors `towns`, `townSetups` (`+0x94`), `signpostsBottles`, `minesLighthouses`,
   `dwellings`, `garrisons`, `boats`, `blackMarkets`, `universities`, `creatureBanks`.
5. `readMapObjects(file, version)` (§5.1); on < 0 → −1.
6. `readTimedEventList(file, version)` (§7); on < 0 → −1.
7. `resolveRandomDwellings()` (§6.13), then `placeObject(i, 1)` for each object (spreading it over the cells; `i`
   runs while `i < objects.size()`, unsigned, the size re-read every time), and `initializeShipyardBoatPositions()`
   (§4.4). This is no longer reading; `resolveRandomDwellings` uses the RNG, the placement does not.
8. return 0.

Ported with `game::loadMap`: `src/h3/map/h3m_load.*` (`ReadFullMap`, `LoadMap`); diff test `Diff_H3m_LoadMap` runs the
whole `loadMap` on both sides (docs/findings.md).

### 4.3. Cells: `readMapLayer(file, size, level)` `0x4fe870` (`0x4fe590`)

Initial cell (`NewmapCell` `0x26`, constructor): `+00` = 0, `+04` = 0, low word of `+08` = 0 (**`+0A..+0B` are not
initialized**), `+0C` = 0, vector `+0E` empty (its allocator byte is garbage), `+1E` = 0, `+22` = `0xFFFF`,
`+24` = `0xFFFF`.

The pointer starts at cell `size²·level`; traversal is `y` (outer loop) × `x`, i.e. row by row. Each cell reads 7
bytes, each with a separate `read(…, 1)` (chk U → −1):

| Byte | Destination | H3API |
|---|---|---|
| 0 | `+04` | terrain type (0 dirt … 8 water, 9 rock) |
| 1 | `+05` | terrain sprite |
| 2 | `+06` | river type |
| 3 | `+07` | river sprite |
| 4 | `+08` | road type |
| 5 | `+09` | road sprite |
| 6 | flags `f` | see below |

Flags (`+0C` as u16; the low byte is H3API `mirror`, the high byte `+0D` is `access`):

1. `+0C` := (`+0C` & `0xFFC0`) | (`f & 0x3F`) — 6 mirror bits (terrain, river, road by X/Y).
2. If `f & 0x40` and terrain ≠ 8 (water): `+1E` (i32) := 3 (object type "anchor point"), bit `0x1000` of `+0C` is
   cleared and `0x200` is set (coastal cell, `waterEdge`).
3. Always: clear `0x100`, set `0x40` (`canDig`). If terrain = 9 (rock): clear `0x40`, set `0x100` (`cannotAccess`).
4. Terrain = 8 and (signed char) sprite < 20: `+0D` \|= 2 (`0x200`, shore water).
5. Terrain 8 or 7 (water, lava), or river ≠ 0, or road ≠ 0: `+0C` \|= `0x80` (`animated`).
6. Bit 7 of `f` (`0x80`) is not used anywhere.

Return value — `size·size`. Each byte is read into the low byte of the `level` argument's stack slot; a read result
of `−1` passes the check (only 0 fails), so after a stream error the byte keeps its previous value (initially the
level). `size ≤ 0` reads nothing and returns `size²`. **[asm] [data]**

Ported: `src/h3/map/h3m_map.*` (`InitMapBody`, `ReadMapLayer`), diff test `Diff_H3m_MapLayers`.

### 4.4. Placement: `placeObject(index, flag)` `0x506170` (`0x505e60`), `initializeShipyardBoatPositions` **[asm] [data]**

None of the functions below uses the RNG. The cells and the object type come through `pH3Main` (`+0x1fc40` cells,
`+0x1fc44` size, `+0x1fb74` templates), the objects and templates otherwise through `this`; the bounds are the globals
`0x6783c8/cc`. A mask bit of the template cell (dx, dy) — dx columns left of and dy rows above the bottom right corner —
is `bitset<48>::test(47 − (dy·8 + dx))` (byte `5 − dy`, bit `7 − dx` of the file mask; `_Xran` `0x41b370` throws for
≥ 48). Passability: bit set = passable.

**Drawing list** (cell `+0E`, VC6 `vector<H3ObjectDraw>`): 4-byte records `{u16 object, u8 tile, u8 layer}`. `object`
is the **object index** into `+10` (H3API calls it "sprite", an index of H3ObjectAttributes — wrong); `tile` =
`(dy << 4) | (dx & 0xF)`; `layer` = the object's height in that cell from `generateHeightMap` (compared as a signed
byte). Kept in drawing order, the last record on top. Growth on insert: capacity `size + max(size, 1)`.

`placeObject` (returns 0): `heights[48]` := `generateHeightMap(obj)`; for dx < (i8)width, dy < (i8)height (signed)
with `0 ≤ x − dx < mapWidth`, `0 ≤ y − dy < mapHeight`, cell (x − dx, y − dy, z):
- types 36 (grail), 34 (hero), 70 (random hero), 214 (hero placeholder), 8 (boat): nothing;
- type 26 (event): if the entrance bit is set: `+0C` &= `0xEEFF` (clears 0x100 and 0x1000), `+1E` := 26, `+00` :=
  `obj.setup`. No drawing record, no recalculation;
- any other: `DrawItem(cell, {u16 index, tile, heights[dx·6 + dy]})`, then `calculateCellExtra(cell, flag)`.

`generateHeightMap(obj, heights)` `0x5056b0` (`0x5053a0`): 48 zero bytes; a flat template (`+40`) stays all 0.
Otherwise for every column dx: `h` := 1; for dy = 0, 1, …: if dy > 0, the cell is blocked and the one below (dy − 1)
passable → `h` := 1; if dx > 0, the cell is passable and its right neighbour (dx − 1) blocked → `h` := (i8)
`heights[(dx − 1)·6 + dy]`; `heights[dx·6 + dy]` := `h`; `h`++. A width above 8 writes past the caller's 48 bytes, a
height above 6 throws in the bitset test: templates larger than 8×6 are UB (not reproduced; all of the test maps fit).

`H3MainSetup::DrawItem(cell, draw*)` `0x505880` (`0x505570`): the new object's height map again (for every cell).
Going back from the end with `prev` = `it[−1]`: (i8)`new.layer` > (i8)`prev.layer` → insert after `prev`; a lower
layer → step back; equal layers → the two footprints `[x − w + 1, x + 1) × [y − h + 1, y + 1)` (signed width and
height) go through USER32 `IntersectRect` (import `[0x63a31c]`; empty or disjoint → all zero), clamped to
`[0, mapWidth) × [0, mapHeight)`; for each overlap cell (on the new object's level) `prev`'s record is searched from the
start of that cell's list (no end check) — a layer above the new object's height there → step back, otherwise (also
for an empty overlap) insert after `prev`. At the start of the list → insert first. The insert is VC6
`vector::insert(it, 1, x)` inlined (helpers `0x4232e0`, `0x423310`, `0x4af880`).

`calculateCellExtra(cell, flag)` `0x506060` (`0x505d50`): the type under a hero or boat — hero (34):
`game+0x21620 + setup·0x492` (setup −1: a NULL read), boat (8): `game->boats[setup]` (`+0x4e3bc`, no bounds check) —
is its saved `+0C` if it obscures (`+06`), else 0. If that type (or the cell's own) is 26 → nothing at all (so an
event cell keeps the event, its data and flags, whatever is drawn over it later). Otherwise the hero is lifted
(`restoreCell`), then — the type re-read — the boat; `calcCellExtra(cell, flag)`; the hero is put back
(`obscureCell(34, hero+0x1A)`), then the boat (`obscureCell(8, boat+0x19)`). `obscureCell` / `restoreCell`
`0x4d7840` / `0x4d7950` (`0x4d7550` / `0x4d7660`): as for a boat that is read (§5.4, type 8: the cell's type, entrance
flag and data are saved in the record and replaced, and put back on restore); a town entrance underneath (type 98
with the entrance flag) makes obscure write the setup into `towns[saved setup]+0x10` and restore write −1 there (saved
setup −1: through NULL).

`calcCellExtra(cell, flag)` `0x505c60` (`0x505950`):
1. With flag, if (i16)`+24` ≥ 0 and < objects.size() (unsigned): `objects[+24].setup` := `+00` (the cell's data back
   into the object it showed so far).
2. `+0C` &= ~`0x100`; `+24` := `0xFFFF`; rock (9) → `+0C` \|= `0x100`; `+1E` := 0; `+0C` := (`+0C` & ~`0x1000`) \|
   `0x40` (**can dig, also on rock**); `0x200` and terrain ≠ 8 → `+1E` := 3. `+22` and `+00` are kept.
3. Animated: any record whose template DEF (`+20[template]`) has `groupCount` (`+28`) > 0, `activeGroups[0]` (`+2C`) ≠ 0
   and `groups[0]->count` > 1 (signed) → `+0C` \|= `0x80` (never cleared here). A NULL DEF crashes.
4. Four passes from the top record down; the first hit sets `+24` := object index, `+1E` := template type, `+22` :=
   (u16) subtype, with flag `+00` := `obj.setup`, and returns: (a) an entrance tile (tile nibbles read as signed) → also
   `+0C` \|= `0x1000`; (b) a blocked tile of an object that `game::hasFlag` `0x40fc00` (`0x40fd00`) accepts — types 17,
   20, 33, 42, 53, 77, 87, 98 (byte table `0x40fc28` over 17..98) → `+0C` := (`+0C` & ~`0x40`) \| `0x100`; (c) any
   blocked tile → the same; (d) a template of type 124 (hole) → no flag change.

`initializeShipyardBoatPositions()` `0x501430` (`0x501150`): z < (u8)`+D8` + 1, y < mapHeight, x < mapWidth; every cell
with the entrance flag and type 87 (shipyard): of the 12 offsets `{dx, dy}` at `0x67faf8` (`0x67eb00`; i32 pairs read
as words) — (−2,0) (2,0) (−2,1) (2,1) (−1,1) (1,1) (0,1) (−2,−1) (2,−1) (−1,−1) (1,−1) (0,−1) — the first position
that `type_point::isValid` `0x4b1090` (`0x4b1160`) accepts (x and y as signed 10-bit fields, `0 ≤ … < map size`; the
other bits of the stack point are garbage and shifted out) and that is water, not blocked (`0x100`) and either no
entrance or a boat (type 8) goes into bits 8..15 (x) and 16..23 (y) of `+00` of every cell of type 87 at x − 1 … x + 1
(inside the map) in the entrance's row. The shipyard object's own data is not touched here.

Ported: `src/h3/map/h3m_place.*` (`PlaceObject`, `CalculateCellExtra`, `InitializeShipyardBoatPositions`,
`PlaceObjects`), `ObscureCell`/`RestoreCell` in `h3m_objects.*`; diff tests `Diff_H3m_Place`,
`Diff_H3m_PlaceSynthetic`. Details and numbers: docs/findings.md (".h3m object placement").

## 5. Templates and objects

### 5.1. `readMapObjects(file, version)` `0x504ac0` (`0x5047b0`) **[asm] [data]**

1. The global list of "templates without a mask" `0x6996e0` (begin `0x6996e4`, end `0x6996e8`) is cleared.
2. `u32 nTemplates` (chk U → −1). The vector `+00` is resized to `n` (new elements copy a stack prototype: empty
   string, zero masks, the rest is **stack garbage** that is overwritten later).
3. For `i` in 0..n−1: `readObjectType(file, &templ[i])`; on < 0 → −1. At `i == n/2` — `incProgressBar(1)`. If it
   returned 100 (mask not found), `i` is added to the list `0x6996e0`.
4. `rebuildObjectTypeIndex()` (§5.3), `incProgressBar(1)`.
5. Template DEFs: the old pointers in `+20` are copied into a temporary vector, `+20` is resized to `n` (new entries
   0). For each `i`: `+20[i]` := `ResourceManager::GetSprite(templ[i].name)` `0x55c9c0` (`0x55c7a0`, cached DEF load);
   progress at `i == n/3` and `i == 2·(n/3)`. Then `vtbl[1]` (resource release) is called on the **old** pointers.
   `incProgressBar(1)`.
6. `u32 nObjects` (chk U → −1, without `incProgressBar`).
7. Object prototype: `setup` = −1, `x,y,z` = `0xFF`, `+07` — garbage, `+08` = `0xFFFF`, **`+0A` = `Range(0,255)`**,
   `+0B` — garbage. The vector `+10` is resized to `nObjects`.
8. For each object: `readObject(file, &obj[i], version)`; on < 0 → −1. If `obj.+08` (template index) is in the list
   `0x6996e0` — `MessageBoxA("Invalid Object Referenced!\n\nx: %d y: %d z: %d - Type: %s")`, the type name from
   `objnames` `0x6a7a54`. Then **`obj.+0A` := `Range(0,255)`**.
9. `incProgressBar(1)`, return 1.

`CObject` (`0xC`, H3API `H3ObjectDetails`): `+00` u32 `setup` (object data, §6), `+04/05/06` x/y/z (u8), `+08` u16
template index, `+0A` u8 random value.

Ported: `ReadMapObjects` in `src/h3/map/h3m_objects.*` (the library-template index is a hook until
`rebuildObjectTypeIndex` is ported); checked against the instructions and the image (`Diff_H3m_Objects`). Note: a
missing template DEF is reported by GetSprite's own message box `0x559c20`, and the NULL left in `+20` crashes the next
call when it is released.

### 5.2. Template: `readObjectType(file, CObjectType&)` `0x503dd0` (`0x503ac0`) **[asm] [data]**

`CObjectType` (H3API `H3ObjectAttributes`, `0x44`): `+00` string DEF name, `+10` u8 width, `+11` u8 height, `+14`
`bitset<48>` "colors", `+1C` passability, `+24` shadow, `+2C` entrances, `+34` `bitset<10>` terrains, `+38` type,
`+3C` subtype, `+40` "flat", `+42` u16 index.

| # | Field | Size | Destination | chk |
|---|---|---|---|---|
| 1 | name length | u32 | | U → −1 |
| 2 | name | `len` bytes | a **100**-byte stack buffer (zeroed), **no length check** | — |
| — | | | `+00` := up to the first `\0` | |
| — | mask | | `*.msk` name: `strrev`, `buf[0..2]` = `k,s,m`, `strrev` — **the last 3 characters are replaced** with `msk` | |
| — | | | `PointToSpriteResource(msk)` `0x55d160`; if missing — "no mask" flag and `default.msk`; if that is missing too — **−1** | |
| 3 | from .msk: width, height | 1 + 1 | `+10`, `+11` | — |
| 4 | from .msk: 6 bytes | 48 bits | `+14` | — |
| 5 | passability | 6 bytes | `+1C` | U |
| 6 | from .msk: 6 bytes | 48 bits | `+24` | — |
| 7 | entrances | 6 bytes | `+2C` | U |
| 8 | terrains | u16 | **discarded** (`+34` untouched) | U |
| 9 | editor terrain group | u16 | discarded | U |
| 10 | type | u32 | `+38` | U |
| — | | | if "no mask": `MessageBoxA("Could not load mask file for %s! - Type: %s", name, objnames[type])` | |
| — | | | `+38` := `GlobalObjectSettings[type].objectID` (`[0x660428] + type·0x10 + 8`), **no bounds check** | |
| 11 | subtype | u32 | `+3C` | U |
| 12 | object group | u8 | discarded | U |
| 13 | "flat" | u8 | `+40` = (b≠0) | U |
| 14 | padding | 16 bytes | | U |
| — | | | return 100 if "no mask", otherwise 1 | |

Mask bits: bit `i` = byte `i>>3`, bit `i&7` (`i` = 0..47); bits 48..63 of the storage are untouched. Masks and size
come from the `.msk` in the LOD (search through the sprite lists of the current mode; `ReadFromBitmapResource`
`0x55d2e0` = `LODFile::read`), so they depend on the game resources.

Checked against the instructions **[asm]**: all file reads after the name compare unsigned (U), so `−1` passes and the
value stays in its local (`[EBP-0x10]` holds the `.msk` masks, `[EBP-8]` the name length, `[EBP-1]` the `.msk`
height). The 16 padding bytes are read checked. Ported: `ReadObjectTemplate` (`src/h3/map/h3m_map.*`), diff test
`Diff_H3m_Templates`.

The `objectID` table is filled by `InitializeAdvObjectTypeTraitsTable` (traits.md §7.1): identity except for 46 pairs
from `0x63a6e4` (identical in RUS): 165..189 → 114..138, 190 → 143, 191..205 → 147..161, 219 → 33, 220 → 53,
221 → 99, 223 → 21, 230 → 46. The **remapped** type is used from here on. **[data]**

### 5.3. `rebuildObjectTypeIndex` `0x504910` (`0x504600`) **[asm] [data]**

1. In all 232 library lists (`+DC + t·0x10`), `+42` := `0xFFFF`.
2. For each map template `i` (type `t = +38`): `lists[t]` is searched **from the end** for an entry with the same
   subtype (`+3C`) and the same name (bytes and length compared). If found, `lists[t][j].+42` := `i`. The index goes
   to the **library** template; the map template's `+42` stays as prototype garbage. With `t ≥ 232` the code reads past
   the array.

The library itself (`loadObjectTypeTemplates`): `TObjectTypeTable::load` `0x514f90` (`0x514c10`) reads `objects.txt`
through `GetText`: line 0 is the count (`atoi`), each further line goes through an `istrstream` into a `TObjectType`
(`0x4C`): `name passability(48 × 0/1) entrances(48 × 0/1) terrains(9) editorTerrains(9) type subtype group flat`;
each record becomes a `CObjectType` appended to `lists[type]`. Details (iostream semantics, the `.msk` registry, the
masks, which terrain field is kept) are in docs/findings.md (".h3m global events and library templates").
Ported: `src/h3/map/h3m_library.*`; diff tests `Diff_H3m_Library`, `Diff_H3m_LibraryIndexSynthetic`,
`Diff_H3m_ObjectTypeTable`.

### 5.4. `readObject(file, CObject*, version)` `0x503450` (`0x503140`) **[asm] [data]**

Ported (everything except heroes, seer huts and quest guards; towns: §6.5, `src/h3/map/h3m_towns.*`):
`ReadMapObject` in `src/h3/map/h3m_objects.*`, diff tests `Diff_H3m_Objects`, `Diff_H3m_ObjectsSynthetic`;
corrections and details are in docs/findings.md ("objects, first batch"). The x, y, z reads compare unsigned (−1
passes, 0 fails). The type switch is the jump table `0x503bac`/`0x503b44` over types 5..218.

Common part: `u8 x` → `+04`, `u8 y` → `+05`, `u8 z` → `+06` (each chk Z → −1); `u32` (chk U) → **only the low word**
goes to `+08`; 5 padding bytes (chk U). The template `templ[+08]` is **not bounds-checked**. Then a `switch` on
`templ.+38` (table `0x503b44`). Handler return codes **are ignored**: `readObject` always returns 1.

| Type (dec, hex) | Object | Handler / data | Object count in maps **[data]** |
|---|---|---|---|
| 5, 65..69 (0x41..0x45) | artifact, random artifacts | `readArtifactData` §6.7 | 7 941 + 7 708 |
| 6 | Pandora's box | `readBlackBoxData` §6.8 | 2 374 |
| 8 | boat | no data: `findTrigger` → `+00` := `game::createBoat(x, y, z, −1, 1, (i8)subtype)` | 1 498 |
| 17, 20 (0x11, 0x14) | dwelling, dwelling 4 | `readGeneratorData` §6.4 | 13 129 + 342 |
| 26 (0x1a) | event | `readEventData` §6.8 | 12 220 |
| 33 (0x21) | garrison | `readGarrisonData` §6.12 | 2 134 |
| 34, 62, 70 | hero, prison, random hero | `readHeroData` §6.6 | 3 704 + 2 078 + 404 |
| 36 (0x24) | grail | u8 radius (chk Z; on error no further data); `grail` (`+0x1f690`): x, y, z from the object, `+5` = radius; 3 bytes (—) | 121 |
| 42 (0x2a) | lighthouse | `readMineData` §6.3 | 1 457 |
| 53 (0x35) | mine | subtype 7 → `readAbandonedMineData`, otherwise `readMineData` §6.3 | 19 347 |
| 54, 71..75, 162..164 | monster and random monsters | `readMonsterData` §6.1 | 26 629 + 24 328 + 5 964 |
| 59, 91 (0x3b, 0x5b) | bottle, sign | `readSignData` §6.10 | 448 + 2 756 |
| 76, 79 (0x4c, 0x4f) | random resource, resource | `readResourceData` §6.2 | 46 872 + 43 724 |
| 77, 98 (0x4d, 0x62) | random town, town | `readTownData` §6.5 | 1 906 + 4 237 |
| 81 (0x51) | scholar | `readScholarData` §6.11 | 2 529 |
| 83 (0x53) | seer's hut | `TSeerHut::read` §6.9 | 3 288 |
| 87 (0x57) | shipyard | u8 owner → low byte of `+00` (chk Z); 3 bytes (chk U) → `+00` \|= `0xFFFF00` | 1 128 |
| 88..90 (0x58..0x5a) | shrines | u8 spell (chk Z) → `+00` bits 13..22 = `((int)(signed char)b) & 0x3FF`; 3 bytes (—) | 1 986 + 1 110 + 1 374 |
| 93 (0x5d) | spell scroll | `readSpellScrollData` §6.7 | 1 022 |
| 113 (0x71) | witch hut | RoE (**global** version): `+00` := `0xEFBF` (all skills except Leadership and Necromancy; HD+ patches this, §8); otherwise u32 → `+00` (—) | 2 195 |
| 214 (0xd6) | hero placeholder | u8 owner; u8 hero (`0xFF` → −1, then u8 "power"); `{CObject*, u8 owner, i32 hero, u8 power}` is appended to `+A0` | 268 |
| 215 (0xd7) | quest guard | `TQuestGuard::read` → `+70`, `+00` = index; quest → `+B0` | 11 110 |
| 216..218 (0xd8..0xda) | random dwellings | §6.13 → vector `+C0` | 668 + 2 936 + 2 |
| others | | no data | |

## 6. Object data (by decreasing frequency)

Unless stated otherwise: version `v` is the argument; "global" is `pH3Main->mapInfo.mapVersion`; `pos(obj)` is the
entry point from `CObject::findTrigger` `0x4ff280` (`0x4fefa0`): the first entrance bit of the template when scanning
from the bottom right (needs the height and width from `.msk`). Readers that append a record to a `pH3Main->…` vector
write the record index into `obj.+00`.

### 6.1. Monster: `readMonsterData` `0x501a00` (`0x501720`) **[asm] [data]**

`obj.+00` := 0. `k` is the number of existing `MonsterData` (`+40`, `0x30` = `{string msg; i32 res[7] @+10; i32 art
@+2C}`).

| Field | Size | Destination | chk |
|---|---|---|---|
| identifier | u32 | `id` (global RoE: 0) | — |
| count | u16 | `setup` bits 0..11 | U → −1 |
| disposition | u8 | 0 → 28 (`0xFC & 0x1F`, "will join"), 1 → `Range(1,7)`, 2 → `Range(1,10)`, 3 → `Range(4,10)`, 4 → 10, otherwise the value itself; `setup` bits 12..16 = value & `0x1F` | Z → −1 |
| has message | u8 | | Z → −1 |
| text | readString | `MonsterData.msg` | — |
| resources | 7 × u32 | `+10..+2B` | U → −1 |
| artifact | global RoE: i8, otherwise i16 | `+2C` | — |
| — | | if `k < 4000`: `push_back`; `setup` bits 19..26 = **`k & 0xFF`**, bit 31 = 1 | |
| never flees | u8 | bit 17 = b & 1 | Z → −1 |
| does not grow | u8 | bit 18 = b & 1; bits 27..30 cleared | Z → −1 |
| padding | 2 | | U → −1 |
| — | | `game::recordMonsterIdentifier(id, point(x,y,z))` `0x4cea00` → pair vector `+0x4e7bc` | |

The message index is stored modulo 256 (**[asm]** `AND EBX,0xFF`). On a map with more than 256 monsters with messages,
later monsters refer to someone else's data.

### 6.2. Resource: `readResourceData` `0x4ffb20` (`0x4ff840`) **[decomp] [data]**

`obj.+00` := 0. `u8 has message` (chk Z → −1); if set — `readTreasureData` (§6.7.1); on failure −1. If there are fewer
than 4000 `TreasureData` (`+30`) — `push_back`, `setup` bits 19..30 = index, bit 31 = 1. Then `u32 amount` (chk U) →
bits 0..18; 4 bytes (chk U).

### 6.3. Mine, lighthouse, abandoned mine **[decomp] [data]**

- `readMineData` `0x501670` (`0x501390`): `u8 owner` (Z), 3 bytes (U). A `mine` record (`0x40`): `+0` owner, `+1` type
  = 100 for a lighthouse (type 42), otherwise the template subtype, `+2` = 0, empty army, `+3C/3D/3E` = `pos` and `z` →
  `pH3Main->minesLighthouses`.
- `readAbandonedMineData` `0x501780` (`0x5014a0`): `u8 resource mask` (Z); `r = Range(1, popcount)`; type = the index
  of the `r`-th set bit (8 if no bits are set); 3 bytes (U); `+2` = 1; the rest as above.

### 6.4. Dwelling: `readGeneratorData` `0x4ff390` (`0x4ff0b0`) **[decomp] [data]**

`u8 owner` (check `ret == 1`), 3 bytes (U). `generator` (`0x5C`): `+0` template type (17/20), `+1` subtype, entry
point, then `generator::initialize((int)(signed char)owner)` `0x4b8560`. That fills the creatures from table
`0x63d570` (type 17: 1 creature per subtype) or `0x677938` (type 20: 4 creatures), calls `grow` and, if the owner has
towns, `town::changeGeneratorBonus` — this **depends on player state**. The record is appended to
`pH3Main->dwellings`.

### 6.5. Town: `readTownData(file, obj, v)` `0x502040` (`0x501d60`) **[asm] [data]**

`obj.+00` := the current number of `townSetups` (`pH3Main+0x94`, begin `+0x98`); the `H3SetupTown` record (`0x88`)
is assembled on the stack (`EBP−0xC0`): `H3Army()`, an empty name, both `bitset<70>` zeroed, type := the template
subtype. Fields not listed are uninitialized stack (`+06..07`, `+0E..0F`, `+16..17`, `+1A..1B`, `+55..57`, `+6D..6F`).

| Field | Size | Destination (`H3SetupTown`) | chk |
|---|---|---|---|
| identifier | u32 | `+00` (global RoE: 0); read into the file argument's stack slot | — |
| owner | u8 | `+04` | U → −1 |
| has name | u8 | `+54` (raw byte) | U → −1 |
| name | readString | `+58`, only if "has name" ≠ 0 | — |
| has garrison | u8 | `+19` (raw byte) | U → −1 |
| 7 × (type, count) | `v` RoE: i8, otherwise i16; i16 | army `+1C` (types `+1C`, counts `+38`), only if "has garrison" ≠ 0 | type —, count U → −1 |
| formation | u8 | `+6C` (raw byte) | U → −1 |
| custom buildings | u8 | `+05` (raw byte) | U → −1 |
| built, disabled | 6 + 6 | `+08`, `+10` (dword + word each, via a stack buffer); only with custom buildings | U → −1 |
| or: has fort | u8 | `+18`; only without custom buildings (the other branch's fields stay uninitialized) | U → −1 |
| obligatory spells | 9 bytes | global not RoE → bits 0..69 of `+7C` (H3API `forcedSpells`; RoE: empty) | — |
| possible spells | 9 bytes | bits 0..69 of `+70` (H3API `possibleSpell`) | U → −1 |
| event count | i32 | `n ≤ 0` (signed) — no events | U → −1 |
| ×n: event | §7.2 + 24 bytes | `TTownEvent` into `NewfullMap +90` | errors ignored |
| alignment | i8 | only `v ≥ 0x1C` (signed), otherwise −1; read into the **high byte of the version argument** (a failed read gives 0) | — |
| — | | type `+68` (below) | |
| — | | `push_back` into `townSetups` (`0x509080`, memberwise copy) | |
| padding | 3 | the record is already appended when this fails | U → −1 |

Type `+68` = template subtype. For a random town (`0x4d`): if the alignment is −1 or the sample slot has neither a
human nor a computer, then with owner = −1 the type := `pickAlignment(mask, 0)` `0x5134e0`, where mask = `0x1FF`
(with Conflux) if `*g_lodSearchModePtr ∈ {1,3}` and `mapKind ≥ 1`, otherwise `0xFF`. With an owner set,
`playersInfo.townType[owner]` is used. With an alignment set, `playersInfo.townType[alignment]` is used. So
**`playersInfo.townType` must be filled before reading** (`initNewGame`). The sample slot is `mapInfo` slot
`+0x1f90c + 0x44·a` (bytes "human may play", "computer may play"); alignment and owner are sign-extended bytes used as
indices **without bounds checks** (other values read other game fields).

`pickAlignment(ECX = mask, DL = noRandom)` (`__fastcall`, `0x5134e0`/`0x513160`): `n` = set bits among 0..8;
`k` = `Range(1, n)`, or 1 with `noRandom` or `n = 0`; returns the index of the `k`-th set bit, 0 if there is none.

Town event (`TTownEvent`, `0x50`: `+00` `TTimedEvent`, `+34` u8 town, `+38` `bitset<48>` in 8 bytes, `+40` u16[7]):
**one stack temporary** serves the whole loop. Per event: the text string and both building dwords are reset, then
`TTimedEvent::Read` (result ignored), 6 bytes of buildings into a stack buffer (copied to `+38/+3C` only if ≥ 6 were
read, U), then 14 bytes of creatures **directly into `+40`** (U; a short read fills the leading bytes) and on success
4 padding bytes (—). `+34` = the number of `townSetups` (the town's own index) as a byte; then `insert(end)`. The loop
always runs `n` times: after the end of the data every event repeats the previous event's fields (empty text, zero
buildings); the first event's unread fields are uninitialized stack.

Ported: `ReadTown` in `src/h3/map/h3m_towns.*` (with `ReadTownTimedEvent`, `src/h3/map/h3m_town_events.*`),
diff tests `Diff_H3m_Objects`, `Diff_H3m_TownsSynthetic`; details in docs/findings.md (".h3m towns").

### 6.6. Hero (34, 62, 70): `readHeroData(file, obj, v)` `0x502810` (`0x502530`) **[asm] [data]**

Ported: `src/h3/map/h3m_heroes.*` (checked against the instructions of both builds, diff-tested; docs/findings.md
".h3m hero objects"). Only the final padding read is checked; the reads go into stack slots that keep their old bytes
on a short read (the file argument slot holds the file pointer, `readHeroId`'s slot too).

| Field | Size | Destination | chk |
|---|---|---|---|
| identifier | u32 | `v` RoE: 0 | — |
| owner | i8 | | — |
| hero | `readHeroId` (u8; `0xFF` → −1; RoE: `0x80`/`0x81` → `0x92`/`0x9C`) | | — |
| has name | u8 | | — |
| length, name | u32 + len | 100-byte stack buffer, `buf[len]` = 0, **no length check** | — |
| experience | `v` RoE/AB: u32 (present if ≠ 0); SoD: u8 present + u32 | "custom experience" if present and (not a campaign or > 39) | — |

Then the hero index is determined. If hero = −1: `0x69fb80[owner]` is taken (the hero chosen by the player in the
lobby; the slot is reset to −1 after use), otherwise `game::getStartingHeroId(townType[owner], owner, experience)`
`0x4bb0c0`. It picks a random free hero of one of the town's two classes (`Range(1,n)`); if there are none, any free
hero; if there are no free heroes at all, an **uninitialized stack element**. "Free" means `heroOwner` = `0xFF` **and**
bit `owner` set in `heroMayBeHiredBy` (an owner ≥ 8 there throws `out_of_range`); the class pairs per town type are
{0,1}, {3,2}, {5,4}, {6,7}, {8,9}, {10,11}, {12,13}, {14,15}, {16,17}, other types (unsigned compare) as Castle; the
class is `heroes[i].hero_class` (`game+0x21650 + i·0x492`, set by `hero::initialize` from the hero table); the
experience argument is unused. **[asm]** If `playersInfo.heroMaybe[owner]` (`+0x1f844`) = −1, the index is written
there; the owner is sign-extended, so a prison (owner `0xFF`) tests `game+0x1f840` (`playersInfo+0x1a0`) instead.
Next, `S = heroSetup[index]`: `+08` = identifier, `+00` = owner, `+04` = index, `obj.+00` = index.

| Field | Size | Destination (`S`) |
|---|---|---|
| — | | if has name: `+0C` = 1, **`strcpy(+0D, buf)`** (13-byte field) |
| — | | if "custom experience": `+1A` = 1, `+1C` = experience |
| has portrait | u8 | |
| portrait | u8 | `+20` = 1, `+21`, if the hero is not random or in a campaign |
| has skills | u8 | `+22` = 1 |
| count | u32 | `+24`; ×n (`> 0`, **no limit**): u8 → `+28+i`, u8 → `+30+i` |
| has army | u8 | `+38` = 1; 7 × (`v` RoE: i8, otherwise i16 → `+3C+4i`; u16 → `+58+2i`) |
| formation | u8 | `+66` = (b≠0) |
| has artifacts | u8 | `+67` = 1; **19 slots with global SoD, otherwise 18** (slots 0..17), global RoE: i8, otherwise i16 → `bodyArt[i].id` (subtype not written); u16 → `+300` = low byte; backpack; slot 16 := {3, −1} |
| patrol radius | u8 | `+305` |
| — | | global not RoE: |
| has biography | u8 | `+306` = 1, readLengthPrefixedString → `+308` |
| gender | i8 | ≠ −1 → `int` into `+318` |
| global AB: spell | u8 | `0xFE` → nothing; otherwise `+31C` = 1, `+320..+32B` = 0; `0xFF` → empty set (**ENG only**, §8); 0..69 → bit; anything else → `out_of_range` exception |
| global SoD: has spells | u8 | `+31C` = 1; 9 bytes → bits 0..69 |
| global SoD: has primary skills | u8 | `+32C` = 1; 4 × u8 → `+32D..` |
| padding | 16 | chk U → −1 |

After reading: `heroOwner[index]` := `0x41` for a prison (type 62), otherwise the owner. `S.+301`/`+303` := `pos` (x:
10 bits; y: 10 bits, z: bits 10..13). The high bits of both words come from **stack garbage** (zero in the AB branch).
Correction **[asm]**: both are written only after a successful padding read. The stack bits are bytes 4..7 of the spell
buffer `[EBP-0x24]`: the SoD spell mask bytes when the hero has spells, zero after an AB spell other than `0xFE`,
uninitialized otherwise. Backpack entries write only the id dword (the 65th overwrites the count at `+300`).

Name overflow: `name[13]` holds 12 characters. The test maps have 481 hero object names of length ≥ 13, up to 40
**[data]**. With length `L`, `strcpy` writes `L+1` bytes from `+0D` and overwrites `+1A` (experience flag), `+1C`
(experience), `+20/+21` (portrait), `+22`, `+24` (skill count), `+28..` with bytes of the text. Later reads overwrite
these fields only when the corresponding data is present. So in the original such a hero may end up with "custom
experience" and skills taken from the bytes of its name. A 1-to-1 port must reproduce exactly this layout (§11).
The port keeps the setups as a byte image and reproduces it (479 such names in the test maps). Names up to 159 bytes
only overrun dead locals of the frame; byte 160 is the saved `NewfullMap*` (ENG; 172 in RUS) **[asm]**.

### 6.7. Artifact, scroll: "message and guards" **[decomp] [data]**

- `readArtifactData` `0x4ff770` (`0x4ff490`): `obj.+00` = 0; `u8 present` (Z → −1). If present — `readTreasureData`
  into a temporary `TreasureData`; −1 on failure; if `k < 4000` — `push_back` into `+30`, `setup` bits 19..30 = `k`,
  bit 31 = 1. No more data.
- `readSpellScrollData` `0x4ff940` (`0x4ff660`): the same, then `u8 spell` (Z) → `setup` bits 0..7; 3 bytes (U).

#### 6.7.1. `readTreasureData(file, TreasureData*)` `0x4ff4a0` (`0x4ff1c0`)

`TreasureData` (`0x4C`): `+00` string message, `+10` u8 "has guards", `+14` army (types `+14`, counts `+30`).
`readString` → `+00` (result not checked); `u8` (Z → −1) → `+10` = (b≠0); if there are guards — 7 × (type: global RoE
i8, otherwise i16; count i16, chk U → −1); then 4 bytes (U → −1).

### 6.8. Pandora's box, event: `readBlackBox(file, BlackBoxData&, v)` `0x4ffd00` (`0x4ffa20`) **[decomp] [data]**

`BlackBoxData` (`0xE4`): `+00` `TreasureData`, `+4C` u8 has message, `+50` experience, `+54` mana, `+58` morale,
`+59` luck, `+5C` resources[7], `+78` primary[4], `+7C` `vector<{i32 skill, i32 level}>`, `+8C` `vector<i32>`
artifacts, `+9C` `vector<i32>` spells, `+AC` army (`0x38`).

| Field | Size | Destination | chk |
|---|---|---|---|
| has message | u8 | `+4C` | Z → −1 |
| message and guards | §6.7.1 | `+00` | ≠0 → −1 |
| experience, mana | 2 × u32 | `+50`, `+54` | U → −1 |
| morale, luck | 2 × u8 | `+58`, `+59` | Z → −1 |
| resources | 7 × u32 | `+5C` | U → −1 |
| primary skills | 4 × u8 | `+78` | Z → −1 |
| skills | u8 n + n × (u8, u8) → (int)(signed char) | `+7C` | Z → −1 |
| artifacts | u8 n + n × (**global** RoE: i8; otherwise i16) | `+8C` | n: Z; elements — |
| spells | u8 n + n × u8 → (int)(signed char) | `+9C` | Z → −1 |
| creatures | u8 n, `armyGroup::initialize(+AC)`, n × (type: `v` RoE i8 / i16; count i16) | `+AC + 4i`, `+C8 + 4i` | count: U → −1; **n is not limited to 7** — writes past the army |
| padding | 8 | | U → −1 |

- `readBlackBoxData` (Pandora) `0x500240` (`0x4fff60`): `setup` = 0; `readBlackBox`; −1 on failure. If there are fewer
  than 400 `BlackBoxData` (`+50`) — `push_back`, `setup` bits 0..9 = index. **Otherwise `setup` = 0**, i.e. a reference
  to the first box.
- `readEventData` `0x500f00` (`0x500c20`): `readBlackBox`, then `u8 players` → bits 10..17, `u8 for AI` → bit 18
  (b & 1), `u8 once only` → bit 19 (b & 1) (all Z → −1); if `< 400` — `push_back`, bits 0..9; 4 bytes (U).

### 6.9. Seer's hut: `TSeerHut::read(file)` `0x5749e0` (`0x574660`) **[asm] [data]**

Ported: `src/h3/map/h3m_quests.*` (`ReadSeerHutObject`, `ReadQuestGuardObject`), checked against the instructions of
both builds (identical after address masking); diff tests `Diff_H3m_Objects` (all huts and guards of the test maps)
and `Diff_H3m_QuestsSynthetic`. Details and numbers: docs/findings.md (".h3m seer huts and quest guards").

`TSeerHut` (`0x13`, packed): `+00` `type_quest*`, `+04` u8 visited players (0), `+05` reward type (i32), `+09` value
1, `+0D` value 2, `+11` u8 seer name, `+12` u8 = 0. `readObject` builds it on its stack; the constructor `0x573950`
(`0x5735d0`) clears `+00..+08`, `+11`, `+12` — **`+09..+10` stay stack garbage** unless the reward writes them (types
3/4 write only the low byte of `+09`, 6 the low byte of `+0D`, 10 the low word of `+0D`, 0 and 11..255 nothing).

None of the reads is checked. All of them (except the 2 padding bytes) go into the bytes of the function's own
file-pointer argument `[EBP+8]`: `[EBP+0xb]` (top byte) for the RoE artifact and the signed reward bytes, `[EBP+0xa]`
for the i16 values, `[EBP+8]` for the rest — a short read leaves pointer bytes or an earlier value there.

1. Quest. **Global** RoE: `r = rand()`; `u8 artifact` (sign-extended: `0x80..0xFE` index `artifactBanned` *before*
   the array, i.e. `randomArtifacts` `+0x4e224`); if ≠ −1 — an in-place `type_artifact_quest` (`H3Malloc(0x50)`, the
   `type_quest(true)` constructor — **a second `rand()`**, vector `+40` = {art}, vtable `0x641888`), `+38` := `r % 3`
   (overwriting the constructor's), `artifactBanned[art]` := 1, `setDefaultText` (§6.9.1); otherwise no quest. AB/SoD:
   `u8 type` → `createQuest(type, true)` → `quest->loadFromMap(file)` (vtable `+0x30`), §6.9.1.
2. `u8 reward type` → `+05`:

| Reward | Data |
|---|---|
| 1 experience, 2 mana | u32 → `+09` |
| 3 morale, 4 luck | u8 → low byte of `+09` |
| 5 resource | i8 → `+09`; u32 → `+0D` |
| 6 primary skill | i8 → `+09`; u8 → low byte of `+0D` |
| 7 secondary skill | i8 → `+09`; i8 → `+0D` |
| 8 artifact | global RoE: u8, otherwise i16 → `+09` |
| 9 spell | u8 → `+09` |
| 10 creatures | global RoE: u8, otherwise i16 → `+09`; u16 → low word of `+0D` |
| others (0 — none) | — |

3. 2 padding bytes (not checked).
4. Seer name: `N` = number of names in the vector `[0x69e780]` → `0x69fb08` (`0x69eb20`) (`seerhut.txt` rows 50..,
   16-byte VC6 strings; 48 names); a byte array of `N` ones (`operator new`), the name of every hut already read
   (`+60`, as a **signed** byte index) is cleared; `r = rand() % (N − huts)` — **unsigned** `DIV`; the loop
   `if (free[i] && --r < 0) break` picks the `r`-th free name (`N` if none) → `+11`. With `huts == N` — **division by
   zero** (exception). `huts > N` cannot be reached without passing `huts == N`. SoD_SP has two LoHooks here (§8).

In `readObject`: the hut is appended to `+60` (`vector<TSeerHut>::insert` `0x507c70`), `obj.+00` = index, the quest
(if any) is appended to `+B0`.

#### 6.9.1. Quests: `createQuest(type, bool)` `0x573610` (`0x573290`) and `loadFromMap` **[asm] [data]**

`createQuest` is `__fastcall` (`ECX` = type byte, zero-extended; `DL` = "seer hut"); types outside 1..9 give NULL. The
constructor `type_quest(bool)` `0x56ce50` (`0x56cb80`): vtable `0x64175c`, `+04` = the flag (H3API `hasReward`), three
empty strings, **`+38` = `rand() % 3`** (signed `IDIV`; the text variant), `+3C` = −1 (deadline). Class vtables are
`0x641798 + 0x3C·(type − 1)` (RUS `0x640770 + …`), `getType` is slot `+0x20`.

| Type | Class (size) | Constructor | `loadFromMap` (ENG / RUS) | Own data |
|---|---|---|---|---|
| 0, ≥10 | — (NULL) | — | — | nothing is read |
| 1 experience/level | `type_experience_quest` (0x44) | `+40` = 0 | `0x56e7f0` / `0x56ecb0` | u32 (via the `[EBP+8]` slot) → `+40` |
| 2 primary skills | `type_skill_quest` (0x44) | `+40` = 0 | `0x56e070` / `0x56ddf0` | 4 bytes straight into `+40` |
| 3 defeat hero | `type_defeat_hero_quest` (0x4C) | `+40` = 0, `+44` = −1, `+48` = 0 | `0x56e7f0` / `0x56ecb0` | u32 identifier → `+40` |
| 4 defeat monster | `type_monster_quest` (0x50) | `+44` word `\|= 0x3FF` (rest heap garbage), `+48` = `+4C` = −1 | `0x56e7f0` / `0x56ecb0` | u32 identifier → `+40` |
| 5 artifacts | `type_artifact_quest` (0x50) | empty vector `+40` | `0x56fff0` / `0x56fd70` | u8 n + n × i16 (sign-extended) → `vector +40`; each: `artifactBanned[a]` := 1, **no bounds check** |
| 6 creatures | `type_creature_quest` (0x60) | empty vectors `+40`, `+50` | `0x5711c0` / `0x570f50` | u8 n + n × (u16 type → `vector +50`, u16 count → `vector +40`), zero-extended |
| 7 resources | `type_resource_quest` (0x5C) | `+40..+5B` = 0 | `0x571cd0` / `0x571a70` | 28 bytes straight into `+40` |
| 8 be hero | `type_be_hero_quest` (0x44) | `+40` = −1 | `0x572ab0` / `0x572190` | u8 (via the slot) → `+40` |
| 9 be player | `type_belong_to_player_quest` (0x44) | `+40` = 0 | `0x572ab0` / `0x572190` | u8 → `+40` |

The counts and elements of types 5 and 6 are read into **uninitialized locals** (a short read keeps stack garbage, or
the previous element's bytes). Every class reader ends in the common `type_quest::loadFromMap` `0x56d120`
(`0x56ce50`): `u32` deadline (via its `[EBP+8]` slot) → `+3C`, three `readLengthPrefixedString` → `+08` (proposal),
`+18` (progress), `+28` (completion). No reads are checked.

`type_artifact_quest::setDefaultText` `0x570320` (`0x5700a0`), RoE seer huts only: column `+38` of the seer texts
(`[0x68325c]` = `0x69f148`) — the guard texts (`[0x683260]` = `0x69e788`) if `+04` is 0 — strings `5·getType` and
`5·getType + 2` (25, 27: `seerhut.txt` rows 22, 24) are `formatString` `0x50c7f0` (`vsprintf` into the static buffer
`0x69971c`) formats for `getRequirementText` `0x56f740`: the artifact names (`+0x00` of the artifact table) joined by
`joinTextList` `0x56cc30` (`", "`, genrltxt line 142 before the last) — here one name. Only empty proposal/completion
texts are set; the progress text stays empty.

`TQuestGuard::read` `0x5738b0`: `u8 type` (into the low byte of its `[EBP+8]`) → `createQuest(type, false)` →
`loadFromMap`. No other data. `TQuestGuard` is 5 bytes: `{type_quest*, u8 visited = 0}` (constructor `0x572de0`
(`0x572ba0`)); `readObject` appends it to `+70` (`0x507f50`), `obj.+00` = index, and the quest (if any) to `+B0`.

### 6.10. Sign, bottle: `readSignData` `0x5018c0` (`0x5015e0`) **[decomp] [data]**

`readString` → a temporary string; `Sign` (`0x14` = `{u8 has text; string}`), "has text" = (length > 0) →
`pH3Main->signpostsBottles`; `obj.+00` = index; 4 bytes (U → −1).

### 6.11. Scholar: `readScholarData` `0x501180` (`0x500ea0`) **[decomp] [data]**

`u8 type` (Z): if ≠ `0xFF` — bits 0..2 = type & 7, otherwise `Range(0,2)`. `u8 value` (Z). `setup` := (`setup` &
~`0x20`) | `0x7FFFD8`. Type = bits 0..2, sign-extended:

- 0 (primary skill): bits 3..5 = value & 7 (random type: `Range(0,3)`);
- 1 (secondary skill): bits 6..12 = value & `0x7F` (random type: `Range` over skills not in `bannedSkills`);
- 2 (spell): bits 13..22 = (signed char) value & `0x3FF` (random type: `Range` over spells with
  `pH3Spell[i].school ≠ 0` and not in `disabledSpells`);
- other values — nothing.

Then 6 bytes (U).

### 6.12. Garrison: `readGarrisonData(file, obj, v)` `0x503050` (`0x502d40`) **[decomp] [data]**

`u8 owner` (Z), 3 bytes (U); 7 × (type: `v` RoE i8 / i16; count i16, U → −1); "army removable": global RoE — 1,
otherwise u8 (—); entry point; a record (`0x40`) → `pH3Main->garrisons`; 8 bytes (U).

### 6.13. Random dwellings (216..218) **[decomp] [data]**

`RandomDwellingData` (`0x10`): `+00` u32 sample town identifier, `+04` u16 faction mask, `+06` u8 owner, `+07` u8 min
level, `+08` u8 max level, `+0C` `CObject*`. Read in `readObject` and appended to `+C0`; no reads checked:

- 216: `u8 owner`, 3 bytes, `u32 town`; if 0 — `u16 mask`; `u8 min`, `u8 max`.
- 217 (level fixed): `u8 owner`, 3 bytes, `u32 town`; if 0 — `u16 mask`; min = max = template subtype.
- 218 (faction fixed): `u8 owner`, 3 bytes; town = 0, mask = `1 << subtype`; `u8 min`, `u8 max`.

`resolveRandomDwellings` (after reading) **[asm]**: one `generator` temporary is constructed before the loop
(`0x4b8250`) and reused for every record. For each record: the faction is `pickAlignment((short)mask, false)` for
town 0, otherwise the type (`+68`) of the town with that identifier (`+00`) in `townSetups` (searched from the end; if
not found, `townSetups[−1]` is read). The level is `Range((i8)min, (i8)max)`. The creature is
`0x6747b4[faction·14 + level]`, a flat index without bounds checks (levels 7..13 give upgraded creatures, larger ones
the next faction's row). Creature 32 (Stone Golem) → `setObjectType(obj, 20, 1, −1)` (Golem Factory); otherwise the
last subtype `k` of dwelling 17 in table `0x63d570` (80 entries, searched from 79 down) → `setObjectType(obj, 17, k,
−1)`; none → the record is skipped (the object keeps its random template and gets no generator). Then x is moved right
by `k` = the number of cells of the new template's bottom row, counted from the right (mask bit `47 − k`), that are
passable (`+1C`) and not entrances (`+2C`), at most the width (signed byte; `k` = 48 would throw in `bitset::test`);
`findTrigger` gives the generator's x, y (low bytes), z is the object's; `generator::initialize((i8)owner)`; the record
is appended to `dwellings` (`game+0x4e398`) and the object's `+00` := the new count − 1.

`setObjectType(obj, type, subtype, terrain)` **[asm]**: the library list of the type (`NewfullMap+0xDC + 0x10·type`)
is searched from the end for an entry with that subtype (`+3C`) and, unless terrain is −1, that terrain bit (`+34`,
`bitset<10>`: a terrain ≥ 10 throws); none found → entry −1 is read. If the entry's `+42` is negative (signed word: not
used by the map, §5.3), `+42` := the map template count, the entry is appended to the map templates (`+00`) and
`GetSprite(name)` (`""` for a NULL name) to `+20`. The object's template index := `+42`. Ported:
`src/h3/map/h3m_resolve.*` (diff tests `Diff_H3m_Objects` — after `readMapObjects` as a whole —,
`Diff_H3m_ResolveSynthetic`).

## 7. Events

### 7.1. Global: `readTimedEventList(file, v)` `0x4fc690` (`0x4fc3b0`) **[asm] [data]**

`u32 n` (U → −1; the count is an uninitialized local, so `−1` from `gzread` leaves garbage); the vector `+80`
(`TTimedEvent` `0x34`) is resized to `n` (VC6 `insert`/`erase`: existing events stay and are read again, new ones copy a
prototype with an empty text and stack garbage); for each — `TTimedEvent::Read`, on < 0 (signed) → −1; return 0.

### 7.2. `TTimedEvent::Read(file, v)` `0x4fc830` (`0x4fc550`) **[asm] [data]**

| Field | Size | Destination | chk |
|---|---|---|---|
| name | readString | **discarded** (a local string) | — |
| text | readString | `+00` | — |
| resources | 7 × i32 (28 bytes) | `+10`, read in place (a short read fills the leading bytes) | U → −1 |
| players | u8 | `+2C` | U → −1 |
| for humans | u8 | `+2D` = (b≠0) only when `v ≥ 0x1C` (signed), otherwise `+2D` = 1 | — |
| for AI | u8 | `+2E` (raw byte) | U → −1 |
| first day | u16 | `+30` = value **+ 1** (read in place; `INC word` once the check has passed) | U → −1 |
| period | u16 | `+32` | U → −1 |
| padding | 16 | | U → −1 |

All fields are read in place; on −1 the fields from the failed read on keep their previous values. The "for humans"
byte goes into the top byte of the file argument's stack slot: a failed read leaves the top byte of the
`TAbstractFile` pointer there. In a town event (§6.5) 6 + 14 + 4 bytes follow. Ported: `src/h3/map/h3m_events.*`
(global events; diff tests `Diff_H3m_Events`, `Diff_H3m_EventsSynthetic`) and, for the town events,
`ReadTownTimedEvent` (`src/h3/map/h3m_town_events.*`, tested through the towns).

## 8. ENG/RUS differences and HD Mod / SoD_SP patches

### 8.1. ENG and RUS

All functions in §0.3 match after address masking. The summary `re\diff\pairs.csv` has three pairs in the reader
range:

1. **`readHeroData`** `0x502810` / `0x502530`: in the AB branch ENG has the check `CMP ECX,-1; JZ` (spell `0xFF` →
   empty set), **RUS does not**. With `0xFF`, RUS reaches `CMP ECX,0x46; JC` and throws `std::out_of_range` ("invalid
   bitset<N> position"). The other differences are the stack layout (frame `0xC4` vs `0xD4`) and different code
   building the exception string. **[asm]** In the test maps AB heroes have `0xFE` (339) and spell numbers (7); `0xFF`
   does not occur **[data]**.
2. `loadMap`: `JC` (ENG) vs `JL` (RUS) in the unreachable `_Xran` check (§3.3). Same behavior.
3. `generateHeightMap` `0x5056b0` (`placeObject`): `JLE`/`JBE` in the "dy·8 > 0" test. Same behaviour (the value is
   never negative); `Diff_H3m_Place` passes on both builds.

### 8.2. Patches (ENG addresses, `hd_sodsp_patches.csv`)

| Function | Address | Patch | What is there |
|---|---|---|---|
| `NewSMapHeader::read` | 4c4050 | HiHook #1864 HD+ | function entry |
| | 4c4134 | LoHook #1865 HD+ | before the version read (after the strings are cleared) |
| | 4c4159 | LoHook #2689 SoD_SP | version check (`MOV EAX,[EBX]; CMP EAX,0x1C`) |
| `game::loadMap` | 4c2145 | HiHook #2718 SoD_SP | the call to `NewSMapHeader::read` |
| `game::initNewGame` | 51378c | LoHook #2691 SoD_SP | version check after `applyMapHeaderAvailability` |
| `TSingleSelectionWindow::getHeader` | 5834e8 | HiHook #1480 HD.TE | the call to `initNewGame` |
| | 5836da | LoHook #2692 SoD_SP | version check |
| `TSingleSelectionWindow::getHeaders` | 582e3b | HiHook #107 HD.SoD | `H3Malloc(1400000)` for the `_finddata` buffer |
| | 582ee1, 582efd | LoHook #108, #109 HD.SoD | the `_findnext` loop |
| | 582fea, 582ff1, 582ffa | LoHook #1467 HD.TE, #110 HD.SoD, #1464 HD.TE | the `getHeader` loop |
| | 583053 | HiHook #111 HD.SoD | `H3Free` of the buffer |
| `setMapHeaders` | 5833fd | LoHook #1476 HD.TE | |
| `TGzFile::TGzFile` | 4d6eb0 | HiHook #1866 HD+, #1867 HD.TE | opening any gz file |
| `readObject` | 503b0f | Patch #1757 HD+ (4 bytes) | **the constant `0xEFBF`** (RoE witch hut skills) |
| `readResourceData` | 4ffbdd | LoHook #2668 SoD_SP | the `k < 4000` check (`CMP ESI,0xFA0`) |
| `readHeroData` | 502b9c | LoHook #2690 SoD_SP | artifact slot count (`CMP [ECX+0x1f86c],0x1C`) |
| `TSeerHut::read` | 574d5c, 574df2 | LoHook #2542, #2543 SoD_SP | seer name choice (`DIV`, §6.9) |
| `game::getStartingHeroId` | 4bb177 | LoHook #2821 wzx_HW | random hero choice |
| `game::newMap` | 4bfb30… | HiHook HD+ #1696, SoD_SP, wzx_HW | entry and preparation |
| `type_obscuring_object::obscureCell` / `restoreCell` | 4d7840 / 4d7950 | HiHook #73 / #69 HD.SoD | function entries (§4.4; also boats while reading) |
| `calcCellExtra` | 505e15 | LoHook #1812 HD+ | the subtype write of the entrance pass (§4.4) |
| `incProgressBar` | 4ed930… | HD+ / HD.SoD / SuperRus | progress bar (UI only) |

There are no patches in `readMapLayer`, `readMapObjects`, `readObjectType`, `TTimedEvent::Read`, `readTownData`,
`readMonsterData`, `readBlackBox`, the string functions or `gzread`. The dump contains only addresses, so it does not
show what the hooks do or what value #1757 writes (§11).

## 9. Check against the test maps **[data]**

The script `h3mparse.py` (in the agent's temporary folder, not part of the project) parses a file strictly per
§2–§7: length checks, version branches, template type remapping through `objectID`, and skipping of unread fields.
Run over all 438 `.h3m` in `Original\` (including `Maps\RUS\`):

- Versions: SoD `0x1C` — 231, AB `0x15` — 111, RoE `0x0E` — 94, `0x33` — 2 (rejected by the original). All files are
  gzip.
- **432 maps** (94 RoE, 111 AB, 227 SoD) are read through to the end of the events. No check fired, and there are no
  unchecked short reads. What remains is only the tail described in §0.2.
- Two Chinese maps in `Maps\RUS\` (`Demon Realm … (CHI)`, `The Legend of Fairy Sword IV (CHI)`) contain a `readString`
  of length `0x195EB` and `0x10DD3` (> `0xFFFE`, Russian text). Per §1.3 such a string is not read and the rest of the
  file desyncs: a template index runs past the table. The original without HD would read these maps the same way (§11).
- Object counts by type (after remapping) are in the table in §5.4. The data confirms these branches: header and
  players of all versions, victory conditions 0–10 and loss conditions 0–2, teams (163 maps), customized heroes (90),
  156 hero setups (93 maps), rumors (97 maps), towns with events (21 RoE / 64 AB / 1653 SoD), hero objects with
  artifacts in all versions (RoE 48, AB 39, SoD 4104 — this confirms the 18/19 slot count), seer huts and quest guards
  with quests of all types 0–9, random dwellings, hero placeholders.
- Overflows: hero object names of length ≥ 13 — 481 (up to 40 characters); slot main hero names ≥ 12 — 72 (up to 19);
  secondary skill count > 8 and backpack > 64 — not found; RoE hero numbers `0x80`/`0x81` — not found.

## 10. Diff tests: what to prepare

The stand runs exe functions in its own process without HD. The image's CRT is initialized (`_heap_init`, `_mtinit`,
`_ioinit`, C initializers), so `rand`, `fopen` and `gzopen` work. **C++ initializers are not run.**

### 10.1. Common setup

1. **File.** The most flexible option is our own object with a vtable `{dtor, read, write}`, where `read` is
   `__thiscall(void*, int) → int` over an in-memory buffer. It allows faking the results: short read, `−1`, a cut at a
   given byte. The second option is a real `TGzFile` (`0x4d6eb0`, path to a temporary file, as in `Diff_Gzip`).
2. **Globals:** `g_gameContextFeatures` — call `0x4ed1a0` or write `{1,3,5,0xF}` into `0x699290`;
   `g_lodSearchModePtr` (`0x69928c`) must point to an `int` mode (3); campaign flag `[0x69779c]` = 0; `[0x6995c0]`
   (progress bar sprite) = 0 so that `incProgressBar` does nothing.
3. **`pH3Main` (`0x699538`)** — a `0x4E7D0`-byte block (the image's `H3Malloc`). Better to call the game constructor
   `game::game` `0x4cdbe0`: it creates `NewfullMap` (`0x4fd6b0`), strings and vectors. Without it
   `validateVictoryLossConditions`, `readHeroData`, `readTownData`, `createBoat` and `recordMonsterIdentifier` crash.
   Before reading, set `mapKind` (`+0x1f698`), `isDead[8]`, `playersInfo.townType[8]`, `heroMaybe[8]`,
   `heroOwner`/`heroMayBeHiredBy`, `0x69fb80[8]` (lobby heroes, usually −1).
4. **Trait tables and texts** (existing loaders, traits.md/texts.md): artifacts (`0x660b68`: `disabled`, `comboID`,
   `newSpell`), spells (`0x687fa8`: flags, school), creatures (for `generator::initialize`),
   `InitializeAdvObjectTypeTraitsTable` (`objectID`, `objnames` for messages), `genrltxt` (`[0x6a5dc4]`, line 431 — for
   an invalid version), `seerhut.txt` (`[0x69e780]`, seer names).
5. **Resources:** `InitRefLods` + `InitRefResourceManager` (`.msk` lookup and DEF loading through `GetSprite`), then
   `NewfullMap::loadObjectTypeTemplates` `0x5063f0` (`objects.txt` → `+DC`, needed by `rebuildObjectTypeIndex` and
   `resolveRandomDwellings`/`setObjectType`).
6. **RNG:** the image's `srand(seed)` and our `Random::Seed(seed)` right before the call; afterwards compare
   `holdrand`.

### 10.2. Test levels (by increasing dependencies)

| Test | Call | What to compare |
|---|---|---|
| `Diff_H3m_Strings` | `readString` `0x4c5cd0`, `readLengthPrefixedString` `0x4858b0` on synthetic buffers | return value, string content and length, file position; lengths −1, 0, 1, `0xFFFE`, `0xFFFF`, `>0xFFFF`, cut-off |
| `Diff_H3m_Header` | `NewSMapHeader()` `0x45a480` + `read(file, arg)` for every map and for mutations (cut at every offset in the first ~2 KB, broken version, long names) | return value, all fields of §2.1 (strings by content, vector `+20`, map `+2C0`, 8 slots with their vectors), `pH3Main->mapInfo.allowNormal`. Place the header in `pH3Main->mapInfo` to test `validateVictoryLossConditions` |
| `Diff_H3m_MapLayer` | `NewfullMap::init` + `readMapLayer` | all 0x26 bytes of the cells (except `+0A..0B` and the allocator byte `+0E`), `pH3TileVision` |
| `Diff_H3m_ObjectType` | `readObjectType` | fields of §5.2, return 1/100/−1 (name without `.msk`) |
| `Diff_H3m_Objects` | `readObject` per type on synthetic records with a prepared `NewfullMap` with templates | `CObject`, vectors `+30…+C0`, `pH3Main` vectors, `heroSetup`, RNG |
| `Diff_H3m_LoadMap` | `game::loadMap(file)` on all 432 maps | everything listed in §3–§7, plus `artifactBanned`, `disabledSpells`/`Shrines`, `bannedSkills`, rumors, `heroSetup[156]`, `grail`, the list `0x6996e0`, globals `0x6783c8/cc`; pointers by content |

Special cases to compare: the `strcpy` overflow in hero names (§6.6) — compare `heroSetup` byte by byte; `0xFF` as an
AB hero spell (ENG — empty set, RUS — exception: the RUS stand must catch the image's exception); strings `> 0xFFFE`;
`gzread == −1` mid-file (patterns U/Z/S).

## 11. Open questions

1. **HD+/SoD_SP hooks** on the read paths (§8.2) — what they change: support for other versions (HotA `0x20`,
   WoG `0x33`?), the 4000/400 limits, the artifact slot count, seer names, the value of #1757. A capture of ENG
   behavior with HD is needed: the reference is what actually runs.
2. Maps with strings longer than `0xFFFE` (two CHI maps from `Maps\RUS\`): does the game with HD crash on them, or does
   HD fix this?
3. The RoE hero number `0x81` → `0x9C` = 156 — there is no such hero (0..155), and the write to `heroSetup[156]` runs
   past the array. Looks like a typo in the original (Lord Haart is 150 = `0x96`). `0x80` → `0x92` = Catherine (146).
4. How to reproduce in our engine the `strcpy` overflows (hero names ≥ 13, slot main hero names ≥ 12) and stack garbage
   (high bits of `heroSetup.x/y`, fields of the `CObjectType`/`CObject` prototypes): byte-exact structure layout as in
   the original, or explicit emulation. So far: the hero setups are a byte image (readMapHeroSetups and hero objects);
   undefined stack bits are written as 0.
5. The behavior of `validateVictoryLossConditions(false)` during reading (§2.4) is checked only against pseudocode. It
   needs checking against the instructions and in the game: does the "normal victory allowed" flag really always
   become 1 for types 0/4/5/10 on a regular map?
6. Does `generator::grow` (called from `initialize` while reading dwellings) use the RNG?

## 12. Not done

- Line-by-line checking against instructions: done for every §6 reader — all object types are ported and
  diff-tested (docs/findings.md). Also checked: the header (§2), `loadMap` (§3), cells (§4.3),
  `readMapObjects`/`readObjectType`/`readObject` (§5), `readString`, `TGzFile::read`, the monster index packing,
  `TTimedEvent::Read` and `pickAlignment` (§6.5, §7.2), `getStartingHeroId` (§6.6), the placement (§4.4).
- Post-read processing: `resolveRandomDwellings` (§6.13) and the placement (§4.4) are ported; what the HD hooks on
  `obscureCell`/`restoreCell` and in `calcCellExtra` (§8.2) do is unknown. What `game::newMap` does after `loadMap`
  (its hero loop before `loadMap` and `setupOrigData` are ported).
- `ResourceManager::GetSprite`, `LODFile::read` for `.msk`, `markArtifactSpells`,
  constructors of `NewfullMap`, `game::game` (those of `TSeerHut`, `TQuestGuard`, `type_quest`
  and the quest classes are in §6.9).
- `game::initNewGame` after the header (teams, AI, `setMapSize`) — described briefly.
  `validateVictoryLossConditions(true)` is ported (§13).
- Saved games (`load*`), campaigns (`.h3c`), the network `CNewMapHeaderInfoMsg`.

## 13. `game::newMap` after `loadMap` **[asm]**

`game::newMap(file, heroes, campaign, mapKind)` `0x4bfb30` (`0x4bfc30`) in order **[decomp]**: `[0x698450]` = 1;
the hero loop (§1.4, `game_setup.*`); `+0x1f634` = 8, `+0x1f635` = 0; `mapKind` `+0x1f698`; with a heroes argument,
the chosen heroes into `heroOwner` and `heroMaybe`; `loadMap` (result not checked); per player (`playersInfo`
`+0x20ad0 + p·0x168`): `+0` = p, `+0x3e` = 0, `+0x3f` = `0xFF`, `+1` = 0, `+4` = −1; `clearEventRecords`,
`initRandomArtifacts`, `processRandomObjects`, `randomizeEvents` (SoD_SP hook at `0x4bfcbe`),
**`matchUndergroundGates`**, **`randomizeHolyGrail`**, `processOnMapTowns`, `aiExamineMap`, (campaign)
`doPreLoadCustomization`, `processOnMapHeroes`, (campaign) `placeCrossoverHeroes`, `createTownHeroes`, the virtual
method `+0x38` of every element of `game+0x1fc24`; `isDead[p]` = no heroes and no towns (`playersInfo` `+1`, `+0x3e`);
the word `+0x1f640` = 1; the two tavern heroes of each player (`+0x28`, `+0x2c`) released unless bit 17 of the hero's
flags is set; `setWeeklyRecruits` for the living players; **`validateVictoryLossConditions(true)`**; campaign 14:
hero 45's artifacts; per living player the starting resources by difficulty (AI players: `Range(0, 2)` into `+0x34`),
outside campaigns the starting bonus (artifact, gold or resources, `Range`), the handicap (`+0x1f6a8`: factors 0.85
and 0.7 on the resources); (campaign) `giveCrossoverArtifacts`; `setupAdjacentMons`; the rumour (`Range(1, 100)`); 7 random
artifacts of levels 2, 2, 2, 4, 4, 4, 8 into `+0x1f664..+0x1f67c`; `[0x698450]` = 0.

### 13.1. Underground gates: `matchUndergroundGates` `0x4c0820` (`0x4c0920`)

`randomizeEvents` `0x4c0980` (`0x4c0a80`) pushes, for every entrance cell (`0x1000`) of type 103 (levels, rows,
columns), the packed position (x bits 0..9, y 16..25, z 26..29, others its stack bits) to `game+0x4e78c` and −1 to
`game+0x4e79c`, and the gate index into the cell data. Matching: for i = 0..n−2 with `exits[i] < 0`, the nearest
j > i with `exits[j] < 0` and a different z (4 bits): distance `_ftol(sqrt(dx² + dy²))` of the signed 10-bit
coordinates, the first of equal ones; then `exits[i] = j`, `exits[j] = i`.

### 13.2. Grail: `randomizeHolyGrail` `0x4c0530` (`0x4c0630`), `NewmapCell::isDiggable` `0x4fd340` (`0x4fd060`)

Grail fields `+0x1f690` x (i16), `+0x1f692` y, `+0x1f694` z, `+0x1f695` radius, `+0x1f696` present. x ≠ −1 and
radius 0: present = 1. x = −1: nothing unless `(i8)obeliskCount` `+0x4e3e8` > 0; then x, y = width/2, height/2
(globals `0x6783c8/cc`), z = `Range(1, underground+1) − 1`, radius `0x7F`. Square [x−r, x+r] × [y−r, y+r] clamped to
x 10..W−10, y 9..W−9 (W both times); count diggable cells; none → `z = 1 − z`, again (up to underground+1 times).
`Range(0, count−1)`; the k-th diggable cell (x outer, y inner) becomes x, y, present = 1. On a one-level map a fruitless
first pass makes the second read level 1, past the cells (undefined; not reproduced). isDiggable: terrain not 8/9,
flag `0x40`, object type (hero 34 / boat 8 → their type underneath when visible, else 0) is 0, 36, or 3 without a
hole (124) among the cell's drawn objects.

### 13.3. `validateVictoryLossConditions(full)` `0x4bf440` (`0x4bf540`)

First part (also with `false`, §2.4). With `full`: "team t human" = a player p with `mapInfo+0x0D+p == t` and
`playersInfo[p]+0xE2`. Victory 5: first hero (of 156) at x, y (10 bits), z (4 bits) → `+0x64`, dropped (`+0x30 =
0xFF`) without one or when its owner (as a team number) is human. Victory 7: monster (54) entrance cell → `+0x38` =
subtype, else dropped, `+0x38 = −1`, `+0x31 = 1`. Victory 6: town at x, y, z (`H3Town` `+5..+7`; none: NULL
dereference) → dropped if its owner's team is human. Loss 1: `+0x98` = first hero there if ≤ 1 human team and its
team is negative or human, else dropped. Loss 0: town there; dropped if > 1 human team, its owner's team ≥ 0 and not
human, or owner `0xFF` (no town and ≤ 1 human team: NULL dereference). Ported in `newmap_victory.*`; findings and
tests — docs/findings.md.

### 13.4. Random objects: the players loop, initRandomArtifacts, processRandomObjects **[asm] [data]**

`game::newMap(file, …)` `4bfb30` (`4bfc30`) after `loadMap` (all functions identical in both builds; the port is
`src/h3/map/h3m_random.*`, tests `tests/difftest/diff_h3m_random.cpp`):

```
game::newMap(file, …) 4bfb30 (4bfc30)
├─ loadMap
├─ (inline, 4bfc7e) for p in 0..7: player p: +0 := p, +1 := 0, +4 := −1, +3E := 0, +3F := 0xFF
├─ game::clearEventRecords() 49d2a0 (49d3d0)        game+0x4e7ac (begin +0x4e7b0): delete records from the end
├─ game::initRandomArtifacts 4c0760 (4c0860)        +0x4e224 := +0x4e2b4 (banned); artifact entrances mark subtypes
├─ game::processRandomObjects 4c9a90 (4c9b90)       z, y, x; entrance cells of types 65..69, 71..76, 162..164
│  ├─ H3Main::GetRandomArtifactOfLevel 4c9190 (4c9290)(class mask)
│  ├─ game::getRandomMonster 4c8f80 (4c9080)(minLevel, maxLevel)
│  └─ H3Main::RefreshMapItemAppearance 4c9650 (4c9750)(cell) → findObjectType 5064f0, H3LoadedDef::Load 55c9c0,
│     calculateCellExtra(cell, 0) 506060; getMapObject 4fd220, getMapExtraInfo 4fd280; IsBuildingBuilt 4305a0
├─ game::randomizeEvents 4c0980 (4c0a80)            the per-object setup of the cells and the object lists (§13.5)
├─ matchUndergroundGates, randomizeHolyGrail, processOnMapTowns, aiExamineMap, …
```

- **Cells, not objects.** The steps work on the cells' copy of the object (entrance flag `0x1000`, type `+1E` as a
  dword, subtype `+22` as a signed word, data `+00`), not on the CObjects.
- **initRandomArtifacts** loops z, x, y (columns outer); a subtype outside 0..143 writes elsewhere in the game object.
- **GetRandomArtifactOfLevel(mask)**: candidates — enabled (`+1C` = 0) artifacts with `class (+0C) & mask` and
  `randomArtifacts[i] = 0`; none → every enabled artifact of the mask gets `randomArtifacts[i] := banned[i]`; if none
  of them was free the mask becomes `0x1E` (no class 1); with `0x1E` and nothing free the loop never ends. Then the
  `Range(0, n − 1)`-th candidate is marked used.
- **getRandomMonster(min, max)**: `bitset<145>` all set; RoE (`mapKind` 0) clears 118..144, otherwise 132..137 and,
  in a campaign (`[0x69779c]`) with `bigCampaignIndex ≥ 13`, 118..121, 123, 125, 127, 129..131; then clears the
  creatures with `level (+4)` outside [min, max]; `Range(0, count − 1)`; an empty set throws (`test(145)`).
- **processRandomObjects** (z, y, x): 65 → artifact mask 14, 66 → 2, 67 → 4, 68 → 8, 69 → 16; 71 → monster 0..6,
  72..75 → levels 0..3, 162..164 → levels 4..6 (type 54); 76 → resource 79 with `Range(0, 6)`. The type is written
  (dword) before the pick, the subtype (word) after it, then `RefreshMapItemAppearance(cell)`.
- **RefreshMapItemAppearance(cell)**: the drawn object (`+24`, MOVSX) gets a copy of its template appended
  (`AddObjectAttribute`); the cell must be an entrance, else the DEF name is an uninitialized 100-byte stack buffer.
  By `getMapObject` (boat → the saved type; hero → the hero's): 5 → `sprintf("ava%04d.def", subtype)`; 54/71 → the
  name of the last library template of type 54 with the subtype (none → entry −1), type := 54; 77/98 →
  `towns[getMapExtraInfo]` (`pH3Main+0x21614`, `0x168`): `built (+0x150)` with the capitol (bit 13) → `AVCxxxz0`
  table `0x677a54`, else fort/citadel (bits 7, 8, masks `0x66cdd0`/`0x66cdd8`) or `IsBuildingBuilt(9, 0)` → `x` table
  `0x677a30`, else `0x677a0c`; 79 → `0x677958` table. The template gets the name, the new type and the subtype; its
  DEF is loaded and appended to `+0x20`. Then rows (bottom up) and columns (right to left) of the template inside the
  map: where the object is drawn its template index := last; a non-entrance cell that still shows the **old template
  type** takes the new type; every in-map cell is recalculated with `calculateCellExtra(cell, 0)` (`pH3Main`'s map).
- HD/SoD_SP: SoD_SP HiHook on the artifact pick in processRandomObjects (`4c9c07`) and LoHook on the artifact DEF name
  (`4c9700`); not ported.

### 13.5. `game::randomizeEvents` `4c0980` (`4c0a80`) **[asm] [data]**

The name is imprecise: it sets up every object of a new map. Loop z, y, x over the entrance cells (`0x1000`); a jump
table by the cell type (`+1E`, a dword); `d` is the cell data `+00`. Fifteen counters (one per type, all 0 at the start)
number the visited objects. Port: `src/h3/map/h3m_randomize.*`.

| type | what happens to `d` (and the lists) |
|---|---|
| 4, 23, 32, 41, 47, 51, 61, 100, 107 | `d` := counter++ (arena, Marletto, garden, library, school, mercenary camp, redwood, stables, factory) |
| 5 artifact | if `d ≥ 0`: `Range(0,99)` dropped, bits 0..3 cleared |
| 6 Pandora | low word negative: −1, −2..−5 → `d` := artifact of mask 14, 2, 4, 8, 16 |
| 7 black market | 7 artifacts (2,2,2,4,4,4,8) appended to `game+0x1f680` (`0x1c`); `d` := index |
| 12 campfire | `Range(4,6) << 4 | Range(0,5)` |
| 16, 24, 25, 84, 85 banks | `d` bits 13..24 := bank index; `initializeCreatureBank(type)` (16: the subtype; 24: 8, 25: 10, 84: 9, 85: 7) appended to `+0x4e3d8` (`0x6c`) |
| 17, 20 dwellings | the dwelling at this entrance (none: entry −1) → `claimGenerator(i, owner)` |
| 18, 19 | MessageBox "Invalid Generator": `CREATURE_GENERATOR_2/3 found at X:%03d - Y: %03d - Z: %03d…` |
| 22 corpse | `Range(0,99) < 20`: artifact mask 6 in bits 6..15 + bit 16, else `0xFFC0`; bits 0..4 counter |
| 29 faerie ring | `Range(0,3)` |
| 30 fountain of fortune | bits 13..16 := `Range(0,3)` (0 → `0xF`), bits 5..12 cleared |
| 33 garrison | `garrisons[d]`: the owner again (`CMCClaimGarrison` + `sendMapChange`), `setVisibility(…, owner, 3, 0)` |
| 39 lean-to | `Range(0,5)`, `Range(1,5)` in bits 10..13 / 6..9; counter in 0..4 |
| 42 lighthouse | `d` := index of the mine record at this entrance (−1 if none) |
| 44, 45 monoliths | one-way **exits** (44) / two-way (45): `d` := size of list `+0x4e6fc`/`+0x4e67c` + 0x10·subtype; the point appended (a subtype past 7 writes the next lists: not reproduced) |
| 48 magic spring | the left cell an entrance of type 48 → its `d`; else counter in bits 0..4, bit 6 |
| 53 mine | abandoned: 70 troglodytes × `Range(100,200)`; `claimMine(i, owner, 0)` (entry −1 if none) |
| 54 monster | `d & 0xFFF` = 0: `Range(advMapLow, advMapHigh)` of the subtype |
| 55 mystical garden | `Range(0,1)` → 5/6 in bits 6..9, bit 10, counter |
| 57 obelisk | `obeliskCount (+0x4e3e8) < 48` (signed): `d` := count++ |
| 63 pyramid | level-5 spells with a school, not disabled: `Range(0, n−1)` (none: reads an empty vector) → `setPyramid` |
| 78 refugee camp | `getRandomMonster(0, 6)` → subtype; `d` := its growth |
| 79 resource | `d & 0x7FFFF` = 0: wood, ore, gold `Range(5,10)`, else `Range(3,6)` |
| 81 scholar | `d & 7`: bits 3..5 := `Range(0,3)` |
| 82 sea chest | `Range(0,99)`: < 20 → 0, < 90 → 1, else 2 + treasure artifact in bits 3..12 |
| 86 shipwreck survivor | artifact mask 2/4/8/16 by `Range(0,99)` < 55/75/95 |
| 87 shipyard | owned (`d & 0xFF ≠ 0xFF`): low byte := `0xFF`, `claimShipyard(point, owner)` |
| 88..90 shrines | spell field (bits 13..22) `0x3FF`: `getRandomSpell(level 1..3)`; bits 5..12 cleared |
| 101 treasure chest | `Range(0,99)` (tutorial: 60): bits 11..14 = 2/3/4, or a treasure artifact (bit 10) |
| 102 tree of knowledge | counter, `Range(0,2)` in bits 13..15 |
| 103 gate | `d` := gates count; point → `+0x4e78c`, −1 → `+0x4e79c` |
| 104 university | `randomizeUniversity`: 4 skills not banned → `+0x4e3c8` (`0x10`), index in bits 13..24 |
| 105 wagon | `Range(0,99)`, `Range(2,5)`, `Range(0,5)` → `setWagon`; < 10 nothing, < 50 artifact mask 6 |
| 108 warrior's tomb | artifact of mask 2/4/8/16 by `Range(0,99)` < 30/80/95 → bits 13..22, bit 0 |
| 109 water wheel | bits 1..12 cleared, bit 0 set |
| 111 whirlpool | the first drawing record's tile `0x12` → counter, else the data of the template's (2,1) cell; point → `+0x4e77c` |
| 112 windmill | `Range(3,6)` in bits 13..16, `Range(1,5)` in 0..3 |
| 113 witch hut | the skills of `d` (bits 0..27; none → all) not banned: `Range(1, n)`-th (none: −1) → bits 13..19 |

Callees: `setVisibility(x, y, z, player, r, flag)` `49cdd0` (ported with the towns, `town_setup.*`) — team mask (same `mapInfo+0x0D` byte), the cells of the
square within `sqrt ≤ r + 0.5` (rows outer), the visibility word |= mask; changes go into a `type_record_shroud`
(`{point, before, after}`) kept in `+0x4e7ac` for flag 0 unless `[0x696a54]`. `claimMine` `4c63a0`, `claimGenerator`
`4c6470` (owner change: `town::changeGeneratorBonus`, `generator::updateBonus` `4b84a0`; then
`checkForFlaggedGeneratorWin` `5f29a0` → `checkEndGame`), `claimShipyard` `4c66f0` (players' shipyard list
`+0x8c`), `getRandomSpell` `4c9260` (shrine-used flags `+0x04`, reset from `+0x4a`), `randomizeUniversity` `4c03b0`,
`initializeCreatureBank` `47a6c0` (level by chances, guards, resources, reward, artifacts 16/8/4/2, stack splitting
1 → 5, 2 → 2 + 3, 3 → 2 + 2, upgrade by chance). The points stored in the lists are built in reused stack slots:
bits 10..15 and 30..31 are garbage. SoD_SP hooks the monolith cases (`4c1313`, `4c140c`) and newMap's call
(`4bfcbe`).
### 13.6. Heroes: `processOnMapHeroes` `0x4caad0` (`0x4cabd0`), `createTownHeroes(HeroId*)` `0x4c9d00` (`0x4c9e00`)

**processOnMapHeroes**, for each setup i (`game+0xa4 + i·0x334`): "on the map" = bit 9 of the x word `+0x301` clear
(`ResetHeroSetup` leaves 0x3ff: off the map). On the map, the cell at (x − 1, y, z) (signed 10/10/4-bit fields; the
row before for x = 0, before the array at (0, 0, 0)) being a town entrance (98, `0x1000`) moves a non-prison hero
(`heroOwner` ≠ `0x41`) onto it: x − 1 written back into the setup. Then `hero::initialize(setup)` `0x4d8da0` on
`heroes[setup+4]` for **every** setup; a non-prison hero on the map is appended to `playersInfo[owner]` (`+1` count,
`+8` list of 8 heroes; a ninth would overwrite the tavern slot `+0x28`), `obscureCell(34, id)` `0x4d7840` and
`setVisibility(x, y, z, owner, GetScoutingRadius, drop = 1)`.

`hero::initialize(HeroExtra)`: `+0x1e` = setup `+8`, position from `+0x301/+0x303`, owner `+0`, id `+4`, class from
`H3HeroInfo`, patrol radius `+0x305` (≥ 0: patrol x/y = position's low bytes, else `0xFF`); then each customization:
name (`+0xc`, strncpy 13 from `+0xd`), portrait (`+0x20`/`+0x21`), primary skills (`+0x32c`/`+0x32d`), secondary
skills (`+0x22`: all cleared, `giveSS(+0x28+i, +0x30+i)` for i < `+0x24`), army (`+0x38`: types `+0x3c`, i16 counts
`+0x58`, type −1 for a count < 1), spells (`+0x31c`: bitset `+0x320`), artifacts (`+0x67`: `RemoveArtifact` of every
body slot, `equipArtifact(+0x68 + 8·slot, slot)`, the backpack emptied, `addToBackpack(+0x100 + 8·k, −1)`; the count is
not reset), gender (`+0x318` ≠ −1), biography (`+0x306`, string `+0x308`), experience (`+0x1a`: 0, then
`giveExperience(+0x1c, check)` and `checkLevel`; campaign 8 map 3: the experience of hero 151's level + 5). Always:
spell points (Knowledge 1..99 · 10 · (1 + Intelligence factor; the Intelligence specialty × (1 + 0.05 · level))) and
movement (`getMobility(in a boat)`).

Level-ups in newMap (`[0x698450]` = 1): `checkLevel` `0x4da990` reaches the experience's level one level at a time:
`sRand(level·214013 + 154079 + levelSeed·156823)` (also into `[0x67fbe4]`), the primary skill by the class chances
(`+0x10` levels ≤ 9, `+0x14` above; campaign 14 hero 45: class 12's and `Range(1, a + d)`), `getSkillAward`
`0x4daf70` twice (Wisdom every 3/6 levels from `+0x90`, schools every 3/4 levels from `+0x3f`, else weighted by the
class chances; banned `game+0x4e658` or, campaign 14 hero 45, `0x679ca0`), and `aiChooseSecondarySkill` `0x52c0b0`
with `getSkillValue(.., 0)` `0x524b70` / `wantsSkill` `0x5252b0` — no window. Pathfinding's and Navigation's values use
aiExamineMap's statistics `0x6818b0..0x6818c8`, which is why newMap runs aiExamineMap first. Experience thresholds:
words `0x679c88..0x679c9e` (levels 1..12), then the step × 1.2 (`_ftol`) per level; `giveExperience` caps at
`getExperience(mapInfo+0x0b)` when the map has a level limit.

**createTownHeroes(heroes)**, per player p with slot byte `+0x0b` ("generate hero"): the town at the slot's main town
position (`+0x14`/`+0x16`; none → NULL), the hero = `heroes[p]` for a human player (`+0xe2`) when given and not −1,
else `getStartingHeroId(townType[p], p)`; `heroMaybe[p]` if −1; `heroOwner[hero] = p`; `town::placeInMap` `0x5c17b0` →
`hero::placeInMap(p, town position, 1)` `0x4d7b70` (a `type_record_show_hero` record, the player's list, `heroOwner`,
`heroMayBeHiredBy |= 1 << p`, owner, position, `+0x47` := 2, flags bits 17/18 cleared, `obscureCell` — the town gets
the hero as visiting hero; `sendMapChange` only in network play); `town::giveSpells(NULL)` `0x5be430` (guild spells up
to Wisdom + 2 levels for a hero with a spellbook; ENG/RUS differ in the Conflux-grail branch); campaign 8 map 3:
`giveExperience`. Ported in `newmap_heroes.*` and `h3/game/hero_level.*`; findings and tests — docs/findings.md.


### 13.7. The rest of newMap: quests' texts, dead players, bonuses, adjacent monsters, rumour, merchant **[asm]**

Port: `src/h3/map/newmap_tail.*`, `src/h3/map/quest_texts.*` (both builds identical; offsets in newMap the same).
- **Quests** (`NewfullMap+0xB0`, vtable `+0x38` = `setDefaultText`): the empty texts get format `5·type + k` (k 0
  proposal, 1 progress, 2 completion) of the column (`getTextColumn` `52eb90`: seer `[0x68325c]` / guard
  `[0x683260]`, `+0x340·textVariant`) through `formatString` `50c7f0` (vsprintf). Per type: 1 level (k 0, 1, 2);
  2 `"%s %i"` per primary skill > 0, joined (`joinTextList` `56cc30`: `", "`, genrltxt 142 before the last) (k 0, 2);
  3 `+0x44` := the last hero (155→0) whose `+0x1e` is the value, −1: no text (k 0, 1, 2 with its name); 4
  `getMonsterLocationByIdentifier` `4cebd0` (last match of `game+0x4e7bc`; none: `id | 0x3fff03ff`) → `+0x44`, x < 0
  stops; `+0x48` := cell subtype; plural name (empty outside 0..150) and cDirections by the map third (x vs W/3, 2W/3;
  y vs H/3, 2H/3: 7/5/6, 1/3/2, 0/4/8) plus the exe's English `" underground"` on level 1 (also in the RUS build) (k 0, 1,
  2); 5 artifact names joined (k 0, 2); 6 `"%d %s"` (singular for 1) joined — **completion only**; 7 `"%d %s"` per
  resource > 0 (k 0, 2); 8 the name of hero `+0x40` (k 0, 1, 2); 9 the color `[0x6a7e60 + 4·value]` lowered with
  `tolower` (C locale: A..Z only) (k 0, 1, 2).
- **After the quests** (`0x4bfd3a`): `isDead[p]` = no heroes (`+1`) and no towns (`+0x3e`); week `+0x1f640` := 1; the
  tavern heroes `+0x28`, `+0x2c` ≥ 0 without flag bit 17 (`+0x107 & 2`): `heroOwner` := `0xFF`, slot −1.
- **Campaign 14** (`0x4bfdfe`): hero 45's slot 17 (spellbook) removed (`removeArtifact` `4e2e40`); map 2: artifact 129
  by `giveArtifact(art, 0, 0)`.
- **Starting bonuses** (`0x4bfe4e`, living players): computer `+0x34` := `Range(0,2)`, resources := `0x6781fc[diff]`;
  human `+0x34` := 3, `0x678170[diff]` (tutorial `+0x1f69d`: `0x6779c8`). Not a campaign: bonus `[0x69fc54+4p]`, 3 →
  `Range(heroes[0] ≠ −1 ? 0 : 1, 2)`; low byte → `pH3Main+0x1f864+p`; 0: hero `pH3Main+0x1f844+4p` (−1: `+0x08`)
  gets `GetRandomArtifactOfLevel(2)` by `giveArtifact(art, 1, 1)`; 1: gold += `Range(5,10)·100`; 2: `r = Range(3,6)`, by
  town type `+0x1f6b0`: 0/4/6/7 wood and ore += `Range(5,10)`, 1 crystal, 2 gems, 3/8 mercury, 5 sulfur += r. Handicap
  `+0x1f6a8` ≠ 0: each resource := `_ftol(v · (1 ? 0.85 : 0.7))`.
- `giveArtifact`'s owner branches (owner 0..7): a body part of a combination (SoD in ENG, always in RUS) whose other
  parts are worn → assembly prompt (notify) or the bit in `+0xE8`; a combination artifact sets its bit; `checkWin` →
  `checkForArtifactWin` `5f19b0` (campaign 7/1, 18/8–9, or victory 0 with an alive active player `[0x69ccfc]`).
- **End** (`0x4c00f4`): (campaign) `giveCrossoverArtifacts`; `setupAdjacentMons` `4ca0d0`: every level/column/row,
  bit 8 of the visibility word := `findAdjacentMonster` `41a3c0` (3×3 clipped, no row above when the centre is a
  trigger whose type has `exitTop` 0, monster entrance, same water/land, ignored point (255, 255, 15)); rumour
  `Range(1,100)`: < 33 `setCannedRumour` `4ccbe0` (the r-th unused flag `+0x4e546` set, but text `[0x696dec + 4r]`;
  HD.SoD hooks `0x4ccc40`), < 66 `setMapRumour` `4ccc70` (`+0x4e648`, used `+0x10`; none → canned), else
  `setSpecialRumour` `4cce30` (`Range(1,100) < 80` and `(month·4 + week − 5)·7 + day > 1`: up to 200 categories
  `Range(6,9)` with `getCategoryStats`/`sortStats`, the leader's name (`+0xCC`, set to its color when genrltxt 469 /
  `"Player"` — RUS `"Игрок"`, first letter uppercased) in genrltxt 209 + cat − 6; category 9 has no case (uninitialized
  values); else grail: `Range(1,100) ≤ 50` direction of x vs size·0.33/0.66 (7/8/3) in 264/265, else the terrain text
  in 213; else canned); merchant `+0x1f664`: `GetRandomArtifactOfLevel` 2, 2, 2, 4, 4, 4, 8; `[0x698450]` := 0.

### 13.8. `game::newMap` end to end **[asm] [decomp]**

Port: `src/h3/map/newmap.*` (`NewMap`, one game state `NewMapGame`); test `Diff_NewMap_UserMaps`. newMap's own code
besides the steps of §13.1–13.7:
- **Map kind** (after the hero loop, which still sees the previous `+0x1f698`): `mapKind` argument −1 or the campaign
  flag `[0x69779c]` → SoD (2), in a campaign by `bigCampaignIndex` `+0x1f45c`: < 7 RoE, < 13 AB; otherwise the
  argument as it is.
- **Chosen heroes** (before `loadMap`, `heroes` ≠ NULL): for p in 0..7 with `playersInfo[p]+0xE2` (human) and the
  slot byte `mapInfo+0xAB+0x44·p` (slot `+0x0b`, "generate hero" — the header the lobby read) and `heroes[p]` ≠ −1:
  `heroOwner[heroes[p]]` := p (unchecked index), `heroMaybe[p]` (`pH3Main+0x1f844`) := the hero if it is −1.
- **What clears what**: `NewfullMap::read` empties the towns `+0x21610` (new towns then come from processOnMapTowns'
  stack prototype), black markets, universities and banks; `loadMap` the monoliths, whirlpools, gates and monster
  identifiers; the grail fields `+0x1f690` are not cleared (setupOrigData sets them; a grail object overwrites x, y,
  z, radius); the obelisk count `+0x4e3e8` and the canned-rumour flags `+0x4e546` survive.
- **Event records** `+0x4e7ac`: `clearEventRecords` first; then shroud records (randomizeEvents, processOnMapTowns),
  then show-hero records (createTownHeroes); processOnMapHeroes reveals without records.
- `loadMap`'s result is not checked: on a failed read newMap goes on with the partly read map (not reproduced).

### 13.9. The new week and month: `game::perWeek` `0x4c8440` (`0x4c8540`), `game::perMonth` `0x4c8c00` (`0x4c8d00`) **[asm]**

Port: `src/h3/adv/new_week.*`; tests `Diff_NewWeek_UserMaps` (stand `tests/difftest/newmap_stand.*`). `game::perDay`
`0x4c7ca0`: day > 7 → day := 1, `perWeek` (it increments the week `+0x1f640`); week > 4 → week := 1, `perMonth` (it
increments the month `+0x1f642`). Globals: week type `[0x6977a0]` (`0x6967c0`; 0, 1 a creature's, 2 the imp's), week
creature `[0x69844c]` (`0x69746c`), month type `[0x698884]` (`0x6978a4`; 0, 1 a creature's, 2 the plague), month
creature `[0x697798]` (`0x6967b8`).
- **perWeek**: weekCreature := `Range(0, 14)` (the name of a plain week); unless the old week is 4, `Range(1, 4)` == 1
  gives type 1 and a creature: `rand() % n` over the creatures with town ≠ −1 and level ≥ 0, counted down from 117
  (RoE: without 112..115) or 144 — the second pass also skips town 8 on RoE maps, the count does not; −1 when it runs
  out. An Inferno with the grail (built bit 26) overrides it: type 2, creatures 42 and 43, bonus = the imp's growth
  (else bonus 5). Then `town::increasePopulation(c1, c2, bonus)` for every town, `manaVortex` (+0x33) := 1, week++,
  the tavern heroes (as in newMap), `setWeeklyRecruits`, `generator::grow`, the weekly cells (entrance cells; a hero
  lifted with restoreCell first and put back with obscureCell(HERO, id) after: fountain of fortune 30, magic spring 48,
  monster 54 +10% up to 64000 unless bit 18, mystical garden 55, refugee camp 78 `getRandomMonster(0, 6)`, water wheel
  109, windmill 112), hero flags bit 1 cleared, the rumour (as newMap's), neutral towns `giveTroopsToNeutralTown` with
  `Range(0, 100)` < 80 (fort, citadel or castle) or < 40, then every living player's Dungeons with the summoning portal
  (built bit 22) `town::setSummoningGenerator`.
- **town::getGrowthRate(short level)** `0x5bff60`: 0 without the dwelling (builtIncluded bit 30 + level) or, below 7,
  with its upgrade; growth + castle (built bit 9: growth) / citadel (bit 8: growth/2); owned towns: + Statue of Legion
  (`hasGivenArtifact(133)`: (castle ? growth : citadel ? growth/2 : 0) + growth)/2 + `getLegionBonus` (pieces 118..122
  for level % 7 = 1..5: 5, 4, 3, 2, 1 per wearer — the garrison hero and the visitor, or the hero standing in the town's
  entrance); + the first horde (buildings 18, 19, 24, 25; table `0x6887f0` read as 4 × 8-byte {creature, bonus, level}
  per town) of this level; + the low word of `+0x118[level]`; grail: + half. All in 16 bits.
- **giveTroopsToNeutralTown(i)**: weeks = min((short)((month·4 + week − 5)·7 + day)/7, 8); s = 3 × `Range(0, weeks + 1)`;
  the level from the weights `0x6779b0` {2, 3, 4, 5, 4, 3} (6 past them); the base creature, or the upgrade if the army
  (the garrison hero's, else the town's) has it; n = growth; no slot → the weakest stack (aiValue·count below the new
  stack's) is dropped, none → nothing; `AddStack`; the recruits of both dwelling levels − n (not below 0); a base
  creature is upgraded in every stack with `Range(1, 100)` ≤ 5.
- **perMonth**: `Range(1, 10)`; after the imp's week type 1 with 42; ≤ 5 or the tutorial: type 0, `Range(0, 9)`; ≤ 9:
  type 1, `0x63e678[Range(0, 11)]` = {104, 4, 14, 28, 85, 44, 70, 72, 100, 20, 86, 60}; 10: the plague. Every town,
  levels **0..14** (14 is +0x32, past the recruits; its dwelling bit 44 is never set): type 1 (not after the imp's
  week) doubles the creature's recruits; the plague: (recruits − growth, not below 0) / 2. Type 1 also puts monsters
  on every non-entrance, diggable (flag 0x40) land cell that is no event with `Range(1, 200)` == 1:
  `PlaceObjectOnMap(x, y, z, 71 → 54, creature, 0)` (`setObjectType` + `placeObject(last, 1)`; a hero in a covered cell
  is lifted by `calculateCellExtra` around the recalculation), count `Range(advMapLow, advMapHigh)` into bits 1..11,
  `Range(1, 10)` into bits 12..16; the loops' bounds are swapped (rows < width, columns < height). Then
  `setupAdjacentMons`, the merchant (levels 2, 2, 2, 4, 4, 4, 8), `advManager::completeDraw(false)`.

## 14. The saved game: `game::save` `0x4be0b0` (`0x4be1b0`) **[asm] [data]**

`H3Main::SaveGame(name, asIs, keepHero, level6, data)` `0x4beb60` (`0x4bec60`): unless `keepHero`,
`advManager::DemobilizeHero(0, 1)`; the name (`asIs`: as given; else up to the first `.` after leading dots (`strtok`)
+ `.GM%d` (`[0x6992c4]`), `.CGM` in a campaign, `.TGM` in the tutorial) under `.\GAMES\` (or `.\DATA\`); the name is
copied into `game+0x1f4d5` unless it starts like two strings of a text table; `TGzFile(path, level6 ? "wb6+" :
"wb0+")`, `game::save(file)`. Everything goes through `TAbstractFile::write` (vtable `+8`); most fields are copied into
a stack slot and written as 1, 2 or 4 bytes (a dword's low byte or word). Checked writes compare the result unsigned
(`JC`), only `WriteString16`'s data write signed; a failed checked write ends the save (−1). Order:

1. `SavedGameHeader` built on the stack by `reset` `0x4bc010`: magic `H3SVG\0\0\0` (`H3SVC` with `[0x69779c]`), dword
   `0x2a`, dword mapKind, **32 bytes of stack garbage**, `NewSMapHeader::save` (version, `+4`, size, underground,
   name and description (`WriteString16`: word length + bytes of the C string), `+5`, `+0x0b`; per slot `+0,+1,+4`,
   word `+8`, `+0xa`, `+0xb` and then the main town's x, y (low bytes) and z (bits 10..13, signed), `+0x1c` and with
   a hero (dword ≠ −1) `+0x20` and the name C string `+0x24`; the victory byte and `saveVictoryCondition` (`+0x31`,
   `+0x32`, then by type: 0 `+34`; 1 `+38`, dword `+3c`; 2 `+40`, dword `+44`; 3 `+48 +4c +50 +54 +55`; 4, 6
   `+48 +4c +50`; 5 `+64`; 7 `+68 +6c +70`; 10 `+34 +48 +4c +50`; 12 dword `+74`); the loss byte (0: `+80 +84 +88`;
   1: word `+98`; 2: word `+9c`); teams (`+0c`, 8 bytes `+0d`); the custom heroes' map: the size's low byte, then in
   key order key byte, portrait byte, dword length + name, players byte), `SGameSetupOptions::save` (0x1cc bytes of
   `game+0x1f6a0`: **the first 8 bytes twice** — `this` is passed for `+8` too — then `+10` 0x20, `+30` 8, `+38`,
   `+39` 0xfb, `+134` 0x64, `+198` 8, `+1a0..+1a3`, the low bytes of 8 dwords `+1a4`, `+1c4` 8), the campaign byte as a
   word and `SCampaign::save` `0x48a9d0` when set, the save name in a **0x15f-byte stack buffer** (the bytes after its
   NUL are garbage), word `+1f454`, `+1f635`, isDead (8), 8 dwords "player is human" (`+0xe2` ≠ 0), dword
   `[0x69ccf4]`.
2. `[0x69955c]`; artifactBanned `+4e2b4` (0x90), randomArtifacts `+4e224` (0x90), bannedSkills `+4e658` (0x1c);
   `saveRumours` (current rumour C string `+4e419`, the canned rumours' flags `+4e546` (0x100, checked `< 4`), dword
   count, text + used); black markets `+1f680` (count byte, then MOVSX(count)·0x1c bytes from begin).
3. `NewfullMap::save(size, underground)` of mapInfo: cells (bytes `+4..+9`, words flags, object type, subtype, drawn
   object, dword data, dword count + 4-byte drawing entries), templates (dword count; name, width, height, the four
   masks as 6 bytes, word type, dword subtype, flat), objects (dword count; x, y, z, word template — **not** the data),
   black boxes (word count; guards message/army only with `+4c`; exp, mana, morale, luck, resources, primary, then byte
   counts of skills (2 bytes each), artifacts, spells (1 byte each); the creatures: `GetStackCount` and then the
   **first** n slots as words), treasures, monster messages (word counts), seer huts (word count; the quest: a 0 byte
   or getType + the class's save; `+5` 12 bytes, `+12`, `+4`, `+11`), quest guards (word count unchecked; quest,
   `+4`), global events (dword count, `TTimedEvent::Save`), town events (dword count; event, `+34`, 8, 0xe).
   Quests (vtable `+0x34`): 1, 8 word `+40`; 2 four bytes; 3 word `+44`, byte `+48`; 4 dword `+44`, word `+48`, byte
   `+4c`; 5 count byte + words; 6 count byte + (word type `+50[i]`, dword count `+40[i]`); 7 0x1c bytes; 9 byte `+40`;
   then `+4`, `+38`, dword `+3c`, and the three texts as dword length + bytes.
4. Signs (byte count; text, `+0`), mines (byte count; `+0,+1,+2`, army, x, y, z), dwellings (word count;
   `generator::save`: owner `+57`, type, subtype, the creatures' low bytes, counts 8, x, y, z, guards, `+58`),
   garrisons (byte count; owner, army, x, y, z, `+3c`), boats (byte count; `+18..+1c`, word hero, `+24`, then
   `type_obscuring_object::save`: x, y, z words, `+6`, dword `+7`, `+0c`, `+10`, `+14`), obelisks (`+4e3e8`, 0x30).
5. 8 × `playerData::save` (145 bytes), towns (byte count, `town::save`), 156 × `hero::save`, heroOwner (0x9c),
   heroMayBeHiredBy (156 bytes), `+1f4d4`, `+1f634`, the grail (words x, y; z, `+5`, `+6`), mapKind byte, `+1f69c`,
   the date (3 words), `+1f644` (0x20, checked against 8), `+1f664` 0x1c, `+4e344` 0x20, keymasters 8, `+4e36c` 6,
   `+4e372` 3, a zero dword, pH3TileVision ((underground + 1)·w·h·2).
6. `saveVector` (word count + count·4 bytes from begin) of the 16 monolith vectors (`+4e67c`, `+4e6fc`), whirlpools,
   both gate vectors, universities (16-byte elements), the creature banks `saveObjectVector` (word count; 0x38, 0x1c,
   4, 1 bytes, the list as `saveVector`), `saveRecordedEvents` (dword count; type byte (vtable `+4`) and the record's
   save (vtable `+0xc`): 1, 2 player, hero id (through `+8`), `+11`, `+0c`, `+12`; 3, 4 player, `+08`, `+0d`,
   `+0c`; 5, 6 player, the boat's index (`+19` through `+8`; a failed write ends type 5), `+0d`, `+0c`, words `+14`,
   `+10`, and for 6 `+18`, `+1c`; 7 player, 4 dwords; 8, 9 player, hero id, `+0c`, `+0d` | 0x40 when `+0e`, and for 9
   `+10`, `+14`, `+18`, `+19`; 10 player, `+08`; 11 player, word count, 8-byte entries).

**Empty vectors**: `saveVector` and the black markets write `begin` even for 0 bytes; a vector that never had a buffer
has a NULL begin, and `gzwrite(NULL, 0)` resets the CRC (§ "Writing gzip" in docs/findings.md). In all 209 user saves
the last such write is the first one-way monolith vector.

**HD Mod / SoD_SP** (the test saves, inferred from their data): SoD_SP writes the sign, mine and garrison counts as
dwords (LoHooks `0x4b8f67`, `0x4b926d`, `0x4b95ad`), HD+ appends a block after the records (it ends in `HD3`, `TLL`).
Other hooks on the save path (`hd_sodsp_patches.csv`: game::save `0x4be1dd`, `0x4be200`, `0x4be2a1`, `0x4be55d`,
`0x4be8cc`, `0x4be9bb`, `0x4beb40`; the header `0x4bc3c9`, `0x4c4bf5`; boats `0x4b9900`; banks `0x4d2ba0`;
`0x4fe798`; HiHooks at the entries of game::save, SavedGameHeader::save, H3Main::SaveGame and TGzFile) leave no trace
in these saves. Ported in `src/h3/save/` (writer `save_game.*`, `save_map.cpp`; reader `save_read.*`).

### 14.1 Loading: `game::load` `0x4bca60` (`0x4bcb60`) **[asm]**

Reads the same fields in the same order (version 0x2a; older versions have branches: `< 0x29` no `[0x69955c]` byte,
`< 0x22` 0x81-byte artifact tables, `< 0x1d` zeroed banned skills, `< 0x20` 3 monolith lists, `< 0x19` remapped hero
ids 0x80/0x81 → 0x92/0x9c). What differs from the bytes: bools `!= 0` (signs, mines `+0x02`, garrisons `+0x3c`,
rumours, `playerData+0x88`, heroes `+0x11c`/`+0x3d9`, boats `+0x18`/`+0x24`, boat records `+0x0c`/`+0x0d`); byte ids
0xFF → −1 else unsigned (towns' heroes, the players' hero dwords, the dwellings' creatures; the hero's own id
unsigned); the boat's hero an unsigned word; the boat records' words sign-extended; the hero records' byte split into
`+0x0d` bits 0..5 and `+0x0e` bit 6 (bit 7 set: kept whole). The header's human flags go to `[0x69fe00]`; afterwards
the player globals, `setupShipyards` `0x4bc7f0` (the shipyard lists of `playerData+0x8c`), `setupAdjacentMons`,
`aiExamineMap`. Ported in `src/h3/save/load_game.*`.
