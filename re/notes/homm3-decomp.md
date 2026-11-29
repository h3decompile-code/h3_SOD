# sushi-shi/homm3-decomp: review of a third-party decompilation (2026-10-16)

Source: https://github.com/sushi-shi/homm3-decomp, default branch `decomp-complete-4.0`.
The repository was studied via the GitHub API and raw files; it was not cloned into the project. Individual files (README, configs,
a few sources) were downloaded into the session's temporary scratchpad. Nothing from the repository was run.

## In short

- This is a **matching decompilation** (byte for byte) of `HEROES3.EXE` from the **English GOG Complete 4.0** (engine 3.2, September 2000,
  MSVC 6.0 SP3). 98.93% of the code by weight is done: 4543 of 4785 functions match exactly. License **CC0**.
- Their exe is **not** our ENG atlas (SoD 3.2, HD), but a separate compilation of the same code. The code is almost identical, the addresses are shifted
  in chunks. By masked bytes and function order, **4575 of 4821** of their functions were found in the ENG atlas, and through our
  ENG→RUS map **4381** landed on `Original\Heroes3.exe`. That is ~4.1 thousand **new** names for RUS (we currently have 355 from H3API).
- The names are mostly **original** (from the CodeView debug symbols in the Dreamcast port). They are given in MSVC decorated
  form, i.e. with parameter types and calling convention.
- PCX/DEF/TXT/PAL/FNT resources and DEF frame drawing are **already done in their project and match byte for byte**. This is a direct answer to
  our next steps.

## 1. What this project is

| Question | Answer |
|---|---|
| Goal | Matching decompilation: C++ that the VC6 SP3 compiler (under Wine) turns into byte-for-byte the same object code. It builds and compares modules; **there is no playable exe yet** ("It does not yet produce a playable game") |
| Target exe | `HEROES3.EXE`, **English GOG Complete 4.0, engine 3.2**, size 2,732,032, sha256 `057c9d88e7206f6669a4615de2c6e02ab6c4e2d570a9e2badf07fe0bd6247274`, ImageBase 0x400000 (`config/project.toml`) |
| Extra targets | the GOG Complete editors `h3maped.exe` (95.6%) and `h3ccmped.exe` (93.1%); branch `decomp-loki-1.0` — the Loki Linux editor (GCC 2.95) |
| Evidence | Dreamcast `H3.EXE` (SH-4, **CodeView NB11 symbols**: original names and types), Classic Mac PEF (CodeWarrior), NH3API |
| Tools | Their own Python pipeline `scripts/homm3` (~500 files: carve, census, objdiff, byte accounting), Nix flake, VC6 SP3 + VC6 RTM (zlib) + VC5 SP3 (the Victor library) under Wine. Rust format oracles in `tools/`. There are **no** Ghidra/IDA projects in the repository |
| Size | 1915 files. Game: `src/*.cpp` 147 files, `include/*.h` 227 (~9.9 MB). Separately `src/editor` and `src/campaign_editor`, `vendor/zlib-1.1.3` and others, large `docs/` |
| Modules (MAX) | game 3816/3998, rmg 311/369, network 278/280, zlib 69/69, codec 43/43, victor 26/26 |
| Activity | Created 2026-07-23, **6819 commits**, last push today (2026-10-16). Effectively a single author (`sushi-shi`), who actively uses AI agents (branches `codex/*`, `AGENTS.md`, `.agents/skills`). 17 stars, 9 open PRs/issues |
| License | **CC0 1.0** for the author's code and tools: the names, sources and documentation can be used without restrictions, attribution optional. `vendor/` is under its own licenses: zlib is permissive, the RAD Bink/Miles/Smacker headers must not be copied. The game's executables and assets are not included. The code itself is a reconstruction of NWC's code, i.e. legally in the same zone as our project |

Structure:

- `src/`, `include/`: the game sources. The addresses are in macros above each function (`include/va.h`):
  `VA(0x004fa590, 0x77)` — address and size in retail; `DC_ADDRESS`/`MAC_ADDRESS` — addresses in the ports; `DATA(0x...)` — globals;
  `VA_COMPGEN` — compiler-generated functions; `SIZE(type, n)` — size static_asserts.
- `config/match_baseline.tsv`: **a ready-made symbol table**, 4821 rows: unit, MSVC decorated name,
  CUR/MAX/HIST %, RVA. This is the most convenient source of names.
- `config/retail/functions.tsv`: boundaries of all functions (rva, size; 12,287 rows including funclets), `funclets.tsv`,
  `init-thunks.tsv`.
- `config/retail/vtables.tsv`: **761 vftables** with RVA, slot count and the original class name.
- `config/retail/runtime-functions.tsv`: **913 library functions** (LIBCMT/LIBCPMT, `.obj` member, symbol, `exact`).
- `config/retail/zlib-map.tsv`: zlib names, e.g. `@uncompress@16` (__fastcall decoration).
- `docs/formats/*.md`: resource formats. `docs/reconstruction/field-layouts.md`: field layouts.
  `docs/matching/function-name-review.tsv`: justifications for names (1079 rows).
- `tools/homm3-{lod,def,resource,archive,map,save,rmg}`: independent Rust parsers (no_std) and `homm3-oracle`.

## 2. What is useful for us

1. **Function names.** 4821 decorated names: class, method, parameter types and convention (`QAE` thiscall,
   `YI` fastcall, `YG` stdcall). Original engine classes: `game`, `hero`, `army`, `armyGroup`, `town`,
   `advManager`, `combatManager`, `mouseManager`, `ResourceManager`, `LODFile`, `CSprite`, `CSpriteFrame`,
   `Bitmap816`, `Bitmap16Bit`, `TPalette16/24`, `font`, `TTextResource`, `TSpreadsheetResource`, … Names "with meaning"
   (not from Dreamcast) are marked in `function-name-review.tsv` as inferred from context.
2. **Libraries.** The CRT/STL list (913) and zlib are a ready-made solution for our step 6 "separating the VC6 CRT/STL".
3. **Types.** `include/*.h`: classes with fields and `SIZE` checks. The sizes match H3API: `hero` 0x492, `army` 0x548,
   `town` 0x168, `TTextResource` 0x30 (our H3TextFile), `TSpreadsheetResource` 0x34 (our H3TextTable),
   `CSpriteFrame` 0x48, `Bitmap816` 0x56c, `Bitmap16Bit` 0x38, `TPalette24` 0x31c, `LODFile` 0x18c.
4. **Globals.** `DATA(...)` in the sources. For example, in `src/resourcemanager.cpp`: `g_resourcePath` 0x69e4f0,
   the 565 masks/shifts (`RedMask` 0x69e598 …), and also the **per-context archive lists** `g_context0..3Sprites/Bitmaps/Sounds`
   0x641028–0x641084. This is our open question about the search order across several LODs (in RUS we have 0x69d5a8/0x69d5ac).
5. **C++ source**, byte-exact for Complete: almost the whole game (adventure map, combat, AI, towns, RMG, network, saves).
   The style is fitted to VC6 (goto, unrolled loops, `MEMSET` macros), so as "clean" code for our engine
   it has to be rewritten. As a reference for the logic it is better than any Ghidra decompilation.
6. **Build and matching.** The object files are built by VC6 SP3 under Wine and compared function by function. Final linking
   into a working exe is not a goal yet. Our approach (modern MSVC + behavioral diff tests) is not used by them, and
   we do not need their tooling.

## 3. Matching against our Russian build

**Version check.** The LC installation (`<LC>`) contains the GOG files:
- `h3maped.exe` and `h3ccmped.exe` — the sha256 **match their pins exactly**;
- `HEROES3.EXE` — the same size 2,732,032, the same timestamp 2000-09-08 00:52:05 and section layout. But the sha256 is different
  (`47544156…35c1`): the header has Characteristics 0x410f and there is a LoadConfig directory, i.e. the file was apparently modified when
  LC was packaged. The code at their addresses matches (see below). For exact work it is better to take the clean GOG file with hash `057c9d88…`.

This is the very "GOG Complete" that, according to `findings.md`, gave only 25 of the 359 H3API addresses. Therefore
**Complete ≠ ENG SoD 3.2 (our atlas)**: it is a separate compilation with the same function bodies. The sections are almost the same size
(.text 0x238612 versus 0x238bf2).

**Experiment** (a temporary script in the scratchpad, not added to the project). For each function from
`match_baseline.tsv` the bytes were taken from the LC `HEROES3.EXE` by their RVA/size, rel32 after E8/E9 and absolute addresses
were masked, then a search was run over the `.text` of the atlas `Heroes3_ENG_HD.exe`, and then the result was carried over via
`re\match\eng_rus_map.csv`.

| Metric | Value |
|---|---|
| Unique match in ENG | 4153 of 4821 (+422 of the 462 ambiguous ones resolved by order and by the neighbors' offset; 7 not found; 199 too short) |
| Lands on a function start in our Ghidra ENG | 4070 of 4153; the size matched for 3780 |
| Order violations | 45 of 4153 |
| ENG−Complete offset | piecewise: +0x400 (230), 0 (181), −0x330, −0x340, +0x5c0, +0x4f0, +0x270, … |
| Total Complete→ENG→RUS | **4381 functions** (high 4329), of which 299 already have an H3API name, **4079 new** |

Check against known addresses (ENG — our atlas, RUS — `Original\Heroes3.exe`):

| Their name | Complete | ENG | H3API (ENG) | RUS | MAX % |
|---|---|---|---|---|---|
| `LODFile::open` | 0x4fa8a0 | 0x4faf30 | H3Lod::Load | 0x4fac50 | 100 |
| `LODFile::pointAt` | 0x4faa70 | 0x4fb100 | H3Lod::FindFileInLod | 0x4fae20 | 100 |
| `LODFile::getItemIndex` | 0x4fa610 | 0x4faca0 | H3Lod::LoadFileFromLod | 0x4fa9c0 | 100 |
| `LODFile::Find` | 0x4fa660 | 0x4facf0 | — | 0x4faa10 | 100 |
| `LODFile::read` | 0x4fab20 | 0x4fb1b0 | — | 0x4faed0 | 100 |
| zlib `uncompress` | 0x606be0 | 0x6071a0 | — | **0x606240** ✓ | 100 |
| `ResourceManager::GetBitmap816` | 0x55a800 | 0x55aa10 | H3LoadedPcx::Load | **0x55af40** ✓ | 100 |
| `ResourceManager::loadText` | 0x55bb90 | 0x55bda0 | H3TextFile::Load | **0x55be80** ✓ | 100 |
| `ResourceManager::loadSpreadsheet` | 0x55be60 | 0x55c070 | — | **0x55c050** ✓ | 100 |
| `ResourceManager::GetSpreadsheet` (cache) | 0x55c0a0 | 0x55c2b0 | H3TextTable::Load | 0x55c190 ✓ | 100 |
| `ResourceManager::GetSprite` | 0x55c7b0 | 0x55c9c0 | H3LoadedDef::Load | **0x55c7a0** ✓ | 88.9 |
| `TTextResource::TTextResource` | 0x5bbba0 | 0x5bbf90 | — | **0x5bc000** ✓ | 100 |
| `TSpreadsheetResource::TSpreadsheetResource` | 0x5bbe70 | 0x5bc260 | — | **0x5bc2d0** ✓ | 100 |
| `CSprite::CSprite` | 0x47b920 | 0x47b240 | H3LoadedDef::Init | 0x47b8c0 | 100 |
| `CSpriteFrame::Draw` | 0x47c570 | 0x47be90 | H3DefFrame::DrawToPcx16 | 0x47c510 | 100 |
| `Bitmap816::Draw(Bitmap16Bit*)` | 0x44fdb0 | 0x44fa80 | H3LoadedPcx::DrawToPcx16 | 0x44ff50 | 100 |
| `Bitmap16Bit::Bitmap16Bit(name,w,h)` | 0x44e050 | 0x44dd20 | H3LoadedPcx16::Construct | 0x44e5f0 | 100 |
| `TPalette16::TPalette16(TPalette24&, …)` | 0x5226d0 | 0x522bc0 | H3BasePalette565::InitiateFromPalette888 | 0x522a00 | 100 |
| `font::DrawBoundedString` | 0x4b5490 | 0x4b51f0 | H3LoadedPcx16::TextDraw | 0x4b52d0 | 100 |
| `hero::getDefenseFactor` | 0x4e4310 | 0x4e4580 | H3Hero::GetArmorerPower | 0x4e4260 | 100 |
| `combatManager::resurrect` | 0x5a7560 | 0x5a7870 | H3CombatManager::ResurrectTarget | 0x5a79b0 | 100 |
| `game::insertObject` | 0x4c9890 | 0x4c9550 | H3Main::PlaceObjectOnMap | 0x4c9650 | 100 |

✓ — matches the addresses that were already in `docs/status.md`/`findings.md`.

Finding: the original has two layers of loaders. `Get*` (0x8A bytes) is the cache lookup and the call of `load*`; `load*` (0x240+) is the
actual reading. H3API names them inconsistently: `H3TextFile::Load` is `loadText` (without cache), while `H3TextTable::Load` is
`GetSpreadsheet` (with cache). This explains our entry "0x55c190 → 0x55c050".

Caveats:
- The behavior of Complete is the same as ENG. For example, `GetBitmap816` first tries `fopen(g_resourcePath + name)`
  and `Bitmap816::importPCXFile` via Victor, while RUS has no loading from disk (`findings.md`). For the ~85 functions where RUS differs
  from ENG (`re\diff\pairs.txt`), their code is a hint, not a reference. The reference is still RUS + HD and the diff test.
- Small identical functions (getters, `??_G` destructors, `Get*` wrappers) are ambiguous by bytes: they have to be
  bound by order or by the call graph, as we do in `match_builds.py`.
- There are "Complete-only" differences: they compare against Dreamcast, not against SoD. Discrepancies between Complete and SoD are visible only
  through our check.

## 4. PCX / DEF / TXT / palettes / frame drawing

Everything is in units at MAX 100%, except `GetSprite` (88.9%) and `CSpriteFrame::DrawTile` (83.2%, behavior reconstructed).

| Subsystem | Files in their repository | Key functions (Complete VA) |
|---|---|---|
| LOD | `src/lodfile.cpp`, `include/lodfile.h` | `LODFile::open/pointAt/read/Find/getItemIndex` 0x4fa8a0/0x4faa70/0x4fab20/0x4fa660/0x4fa610 |
| Resource manager, cache, LOD contexts | `src/resourcemanager.cpp`, `include/resourcemanager*.h`, `include/resourceptr.h` | `Open` 0x55a250, `SetPath`, `SetPixelFormat`, `AddToCache` 0x5594b0, `Get*`/`load*`, `RemapGraphics`, `PointToSpriteResource/PointToBitmapResource`, the `g_context*` tables |
| "PCX" from LOD (8-bit + palette, 24-bit) | `src/resourcemanager.cpp` (`GetBitmap816` 0x55a800, `loadBitmap16` 0x55ac40), `src/bitmap816.cpp`, `src/bitmap16.cpp`, `src/bitmap24.cpp`, `include/bitmap*.h` | header `DataSize,width,height` + pixels + 768 bytes of RGB; `Bitmap816::Draw/zBufferDraw/SetPalette`, `Bitmap16Bit::Draw/Grab/FillRect/Darken/Colorize` |
| Real PCX from disk (not in RUS) | `include/pcx.h`, `src/victor*.cpp` (the Victor Image Processing library) | `loadpcx` 0x603e00, `pcxinfo` 0x6042a0, `Bitmap816::importPCXFile` 0x44fa40 |
| Palettes | `src/palette.cpp`, `include/palette.h` | `TPalette16` (565 from 888, `Cycle`, `AdjustHSV`, `Gray`), `TPalette24`, `RGBToHSV/HSVToRGB`, `setPlayerPaletteColors` 0x5ffe20/0x5ffe40; `loadPalette` 0x55b060, `GetPalette24` 0x55b470 |
| DEF: container | `src/resourcemanager.cpp` (`GetSprite` 0x55c7b0), `src/csprite.cpp`, `include/csprite.h`, `include/resourcemanager_sprite_headers.h` | `CSprite::CSprite/AllocateSeq/AddFrame/SetPalette/Draw*` |
| DEF: frames and 4 compression types | `src/cspriteframe.cpp` (170 KB), `include/cspriteframe.h` | `CSpriteFrame::Draw` 0x47c570 (type 1, RLE), `DrawTile` 0x47dd40 (types 0 and 2), `DrawAdvObjImpl` 0x47d0a0 (type 3, 32-pixel cells), `DrawCreatureImpl`, `DrawAdvObjShadowImpl`, `DrawAdvObjWithFlagAlpha`, `DrawTileShadow`, `DrawSpellEffect`, `SetPixelFormat` |
| TXT / tables | `src/textresource.cpp`, `include/textresource.h` | `TTextResource` 0x5bbba0, `TSpreadsheetResource` 0x5bbe70 (we already have a port) |
| FNT fonts | `src/font.cpp`, `include/font.h`, `loadFontData` 0x55b750 | `DrawCharacter`, `DrawBoundedString`, `LineLength`, `fillLinesVector` |
| Format documentation | `docs/formats/lod-def-formats.md`, `docs/formats/resource-format-matrix.md` | DEF header 0x310, groups, cropped header 0x20 (types 64,66–71,73) or compact 0x10; RLE grammars 0–3; the `SGTWMTA/SGTWMTB.DEF` anomaly |
| Independent parsers (Rust) | `tools/homm3-def/src/{decode,render,sprite}.rs`, `tools/homm3-resource/src/lib.rs`, `tools/homm3-lod` | suitable as a second oracle for our unit tests |

## How to use

1. **Name porting (the main benefit).** Copy the GOG `HEROES3.EXE` into `Reference\` (preferably the clean one, sha256 `057c9d88…`;
   the LC copy is fine as far as code goes), load it as a third program into `re\ghidra\H3.gpr`, export the features
   (`ExportFunctionFeatures.java`) and match Complete↔RUS via `match_builds.py` (directly or via ENG).
   Take the names from `config/match_baseline.tsv` (RVA + decorated name; Ghidra will parse the type, class and convention itself).
   Keep the H3API names as aliases. Expect ~4.4 thousand names on RUS out of ~6.3 thousand real functions.
2. **Libraries.** `config/retail/runtime-functions.tsv` + `zlib-map.tsv` → mark up CRT/STL/zlib in RUS with the same
   matching (step 6 of the plan).
3. **vftables and classes.** `config/retail/vtables.tsv` (761 classes) → rename our `<ancestor>_<address>` to the original names.
4. **Globals.** `DATA(...)` from the sources. Porting via the functions that matched Complete (votes, as in `data_map.csv`).
5. **Types.** `include/*.h` is a source of original field names. Check against H3API by `SIZE`. Import into Ghidra the same way
   as H3API (via PDB), but the headers are written for the VC6 STL and `va.h`, so adaptation will be needed.
6. **Resource port.** When porting PCX/DEF/palettes/fonts, read their `.cpp` as the reference for the logic. Write our code from scratch
   and check it with a diff test against RUS. Take the RUS differences (no loading from disk, `TextDraw`) from `re\diff`.
7. **Do not take.** Their build pipeline (Nix, Wine, VC6) and everything from `vendor/` with non-free licenses (RAD).

## What was not done

- The README suggests `nix develop .#build`, `gh auth login` (to download the toolchain), `homm3 init`/`homm3 build`.
  `AGENTS.md` and `.agents/skills/*` are instructions for AI agents. All of this was read as data and not executed.
- A bulk download of all the sources (~10 MB) into the scratchpad was blocked by the automation. Only individual files were read.
- The matching script and its output are in the session's temporary scratchpad; they were not added to the project. For permanent work,
  do it as in item 1 via our Ghidra database.
