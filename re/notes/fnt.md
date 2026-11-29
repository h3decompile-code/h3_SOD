# FNT fonts in Heroes3.exe (SoD 3.2): format, loading, measuring and drawing text

Date: 2026-10-16. Addresses are ENG (the reference build, `Original\_HD3_Data\Heroes3.exe`, in the Ghidra database `/Heroes3_ENG_HD.exe`), in parentheses —
RUS (`Original\Heroes3.exe`). Address pairs are taken from `re\match\eng_rus_map.csv` and `re\match\data_map.csv`.
Sources: a copy of the Ghidra database (pseudocode and instruction dumps of both builds), raw exe bytes, parsing of all FNT files from
`Original\Data\H3bitmap.lod` and the HD packs, a temporary test harness (outside the project) that called the original's functions.
Tags: **[asm]** — checked against instructions; **[decomp]** — from pseudocode without line-by-line verification; **[lod]** — checked
on data; **[harness]** — a model based on this note's pseudocode was compared with the exe functions on random inputs (ENG, ENG with the
HD fix from §11, and RUS: ~293 thousand comparisons per build, 9 fonts, 0 mismatches); **[assumed]** — an assumption.

Names are the original ones from homm3-decomp (`re\match\homm3decomp_functions_eng.csv`: class `font`, `ResourceManager::GetFont`, etc.),
in parentheses — H3API names, if any. In our Ghidra database the class is called `H3ResourceItem_0063D5D4` (RUS vftable).

## 0. Key points

1. **Format.** File = 0x1020 bytes of description (`TFontSpec`) + glyph bitmap. The description holds: line height (byte +5), Y offset
   (byte +6, signed), for each of the 256 codes `{left, span, right}` (i32), and the glyph offset in the bitmap. A glyph is `span × height`
   bytes, row by row, without padding. Pixel values: `0` — transparent, `0xFF` — text color, anything else (in the files — `1`) —
   palette color 32 (shadow). **[asm]+[lod]**
2. **The text color is taken from the `game.pal` palette**, which the loader copies into the font (565, `u16[256]`). Index =
   `TColor + 9` (or `TColor & ~0x100` if bit 0x100 is set); inside `{ … }` the index is 1 higher. Normal text (`TColor = 1`) —
   index 10 `#F9F2DA`, highlight — 11 `#EDD57A`, shadow — 32 `#000000`. **[asm]+[lod]**
3. **There is no clipping against the picture.** `DrawCharacter` writes the whole glyph without looking at the `Bitmap16Bit` dimensions. Only
   the text rectangle limits it: a line is drawn only if it fits entirely vertically, characters only if they fit entirely horizontally.
4. **ENG without HD reads memory before the font object.** In `DrawBoundedString` the width table index is taken as signed in two places
   (`MOVSX`): for characters ≥ 0x80 with a negative `left`/`right` (Russian fonts have such characters) the line width becomes garbage.
   HD.SoD fixes exactly these two bytes (patches #67/#68, `0F BE → 0F B6`); RUS does not have this bug. The sign is tested with
   the unsigned index, the value read with the signed one. The original English GOG exe (the reference since 2026-10-18) has the
   bug: `Font::SetSignedIndex(true)` reports such a draw as not reproduced; the default is the unsigned variant (§6.3, §11).
   **[asm]+[harness]**
5. **`docs\findings.md` is wrong about rounding in `TextDraw`.** In both ENG and RUS all three divisions by 2 in `DrawBoundedString`
   round toward zero (`CDQ; SUB EAX,EDX; SAR`). RUS simply merged the tails of two branches, which is why the diff showed "`SAR` without `CDQ`".
   The real RUS difference is only item 4. **[asm]+[harness]**
6. **Infinite loops in the original** (they need not be reproduced, but the harness inputs must be chosen with them in mind): `LineLength`,
   `LongestWrappedLineWidth` and `DrawBoundedString` with vertical alignment — with width ≤ 0 and in similar cases (§8.1);
   `LineWidth` — on any string containing `\n`; `fillLinesVector` — if some character is wider than `w`. **[harness]**
7. **Wrapping a long word loses a character.** If the line has no space, the line is cut before the character `s[k]`, and the next one
   starts at `s[k+1]` (§6.3). The same happens in line counting. **[asm]+[harness]**
8. The loader (`GetFont`): the shared resource cache, type 0x50, the same lookup order as for TXT/PCX: ENG — file from disk, then LOD
   (the "pictures" list). The fallback `default.fnt` is **broken**: it is looked up, but the entry is read by the original name, which
   results in an access at `NULL+0x14`. There is no `default.fnt` in the LOD, so in practice — two "not found" windows and `NULL` (§5.2). **[asm]+[lod]**
9. In the final game (HD with the `MegaPack_Rus 1.2` pack) the fonts are most likely taken not from the LOD but from the pack: 6 of the 9 files have
   different content, and BIGFONT has a different height (24 instead of 19) (§3). **[lod]+[assumed]**

## 1. Functions

`this` is the `font` object (0x1260 bytes), except for the loaders. All methods are `__thiscall`, the callee cleans the stack (`RET 4N`). **[asm]**

| ENG (RUS) | Name (H3API) | Call | Arguments | Purpose |
|---|---|---|---|---|
| `0x55bd10` (`0x55bdf0`) | `ResourceManager::GetFont` (`H3Font::Load`) | fastcall ECX=name, `RET` | — | cache → `loadFont` → `AddItem`, ref++ (§5.1) |
| `0x55bae0` (`0x55bc70`) | `ResourceManager::loadFont` | fastcall ECX=name, `RET` | — | ENG: disk → LOD; RUS: LOD only; window and `default.fnt` (§5.2). **ENG and RUS code differ** |
| `0x55b960` (`0x55bad0`) | `ResourceManager::loadFontData` | fastcall ECX=name, EDX=`TAbstractFile*`, `RET 4` | size | reading, constructor, `game.pal` palette (§5.3) |
| `0x4b4dd0` (`0x4b4ea0`) | `font::font` | `RET 0x10` | name, `const TFontSpec*`, int dataSize, `const u8* data` | constructor (§4.2) |
| `0x4b4e70` (`0x4b4f40`) | `font::~font` | `RET` | — | `free(bitmap)` (§4.3) |
| `0x4b4da0` (`0x4b4e70`) | `font::'scalar deleting dtor'` (slot 0) | `RET 4` | flags | `~font`; `flags & 1` → `free(this)` |
| `0x55d300` (`0x55d0e0`) | `H3ResourceItem::vEraseFromResourceManager` (slot 1) | | | shared by all resources (see `src\h3\res\resources.h`) |
| `0x4b4fb0` (`0x4b5080`) | `font::getSize` (slot 2) | `RET` | — | `bufferSize + 0x1260`; there is no such function in the Ghidra database |
| `0x4b4ee0` (`0x4b4fb0`) | `font::SetPalette(const TPalette16&)` | `RET 4` | pal | `0x522e00` (`0x522c40`): if `pal != &this->palette`, copies 0x200 bytes from `pal+0x1C` to `+0x1058` |
| `0x4b4f00` (`0x4b4fd0`) | `font::DrawCharacter` | `RET 0x14` | int ch, `Bitmap16Bit*`, x, y, int color | one glyph (§6.1) |
| `0x4b4fc0` (`0x4b5090`) | `font::DrawStringExecute` (private) | `RET 0x2C` | s, len, `Bitmap16Bit*`, x, y, color, clipX, clipY, clipW, clipH, cursor | one line (§6.2) |
| `0x4b51f0` (`0x4b52d0`) | `font::DrawBoundedString` (`H3LoadedPcx16::TextDraw`, `H3Font::TextDraw`) | `RET 0x24` | s, `Bitmap16Bit*`, x, y, w, h, color, u32 align, cursor | text in a rectangle (§6.3). **ENG ≠ RUS** (§0 item 4) |
| `0x4b5500` (`0x4b55f0`) | `font::GetCharacterWidth(u8)` | `RET 4` | c | `left+span+right` (§7) |
| `0x4b5530` (`0x4b5620`) | `font::get_string_width` | `RET 4` | s | sum over all characters (§7) |
| `0x4b5580` (`0x4b5670`) | `font::LineLength` (`H3Font::GetLinesCountInText`) | `RET 8` | s, w | **number of lines** after wrapping (§7.2) |
| `0x4b5680` (`0x4b5770`) | `font::LineWidth` | `RET 4` | s | width without `{}`; loops forever on `\n` (§7) |
| `0x4b56f0` (`0x4b57e0`) | `font::LongestLineWidth` (`H3Font::GetMaxLineWidth`) | `RET 4` | s | maximum over the `\n`-separated lines (§7) |
| `0x4b5770` (`0x4b5860`) | `font::longest_word_length` (`H3Font::GetMaxWordWidth`) | `RET 4` | s | the widest word (§7) |
| `0x4b57e0` (`0x4b58d0`) | `font::LongestWrappedLineWidth` | `RET 8` | s, w | the widest line after wrapping (§7.3) |
| `0x4b58f0` (`0x4b59e0`) | `font::fillLinesVector` (`H3Font::SplitTextIntoLines`) | `RET 0xC` | s, w, `std::vector<std::string>&` | splitting into lines (§7.4) |

Except for `DrawStringExecute`, `DrawBoundedString` and `loadFont`, all functions are byte-for-byte identical in ENG and RUS (`identical=True`).
In `DrawStringExecute` only the stack slots differ (the behavior is the same, **[asm]+[harness]**).

Helpers: `InitiateResource` `0x558970` (`0x558b80`); `H3Palette565::Initiate` `0x522b40` (`0x522980`);
`~H3BasePalette565` `0x522e30` (`0x522c70`); `~H3ResourceItem` `0x5589f0` (`0x558c00`); `operator new` `0x617492` (`0x616532`);
`free` `0x60b0f0` (`0x60a190`); the "not found" window `0x559750` (`0x5599e0`); cache lookup `0x55e560` (`0x55e2f0`) and its copy
`0x55d5c0` (`0x55d370`); `AddItem` `0x55ddf0` (`0x55db80`); "add to cache and ref++" `0x5596f0` (`0x5598f0`); the loader
of a named palette `0x55b270` (`0x55b640`, the code differs); `FindFileInLod` `0x4fb100` (`0x4fae20`); `LoadFileFromLod`
`0x4faca0` (`0x4fa9c0`); `H3Lod::Read` `0x4fb1b0` (`0x4faed0`).

Globals: the fonts loaded by the game initialization `0x4eea70` (`0x4ee770`) right after `game.pal` and `Players.pal`:
`tiny.fnt` → `[0x698a54]` (`0x697a74`), `smalfont.fnt` → `[0x698a58]` (`0x697a78`), `medfont.fnt` → `[0x698a5c]` (`0x697a7c`),
`bigfont.fnt` → `[0x698a60]` (`0x697a80`), `Calli10R.fnt` → `[0x698a64]` (`0x697a84`). The rest (`Verd10B.fnt`, `BigFont.fnt`,
`Credits.fnt` in `creditsWait`, `HiScore.fnt` in `congratsWait`) are loaded where they are used. Dialog elements receive the font name
as a string and call `GetFont` themselves. `TIMES08R.FNT` is in the LOD, but its name does not occur in the exe. **[asm]**

## 2. File format **[asm]** (loadFontData, constructor) + **[lod]**

Little-endian. Offsets are from the start of the file; in the object the field lies at `+0x1C` from it (§4).
```
0x000 u8   firstChar      0x1E or 0x1F: first code with a nonzero width      — not read by the code
0x001 u8   lastChar       0xFF                                               — not read
0x002 u8   8              (bits per pixel?)                                  — not read
0x003 u8   0, 0x004 u8 0                                                     — not read
0x005 u8   height         glyph height and line step                         -> font+0x21
0x006 i8   yOffset        added to the line's y (MOVSX); 0 in all files      -> font+0x22
0x007..0x01F              zeros                                              — not read
0x020 struct { i32 left, span, right; } width[256]                           -> font+0x3C
0xC20 u32  offset[256]    glyph offset from the start of the bitmap          -> font+0xC3C
0x1020 u8  bitmap[fileSize - 0x1020]                                          -> separate block font+0x1258
```
- The glyph of character `c`: `bitmap + offset[c]`, `height` rows of `span[c]` consecutive bytes. The X step when drawing is
  `advance(c) = left + span + right`; the glyph is drawn at `x + left`. `left`/`right` can be negative (kerning).
- Pixel: `0` — skipped, `0xFF` — text color, anything else — palette color 32. There are no other distinctions. **[asm]**
- Checked on all 28 files (LOD and HD) **[lod]**: `offset[c] = Σ span[i]·height` over `i < c` (glyphs back to back, no gaps), the sum
  equals the bitmap size (for `Common\Rus.Fonts\TIMES08R.FNT` from HD the bitmap is 84 bytes longer than the sum); `\n` (0x0A) has widths 0;
  `{`/`}` have **non-zero** widths (for example, smalfont: `{` = `(1,3,2)`). In the LOD files all three widths are 0 for codes `< firstChar`, and for the
  rest at least one is non-zero; in some of the HD files the `firstChar` byte does not agree with the table (codes 0x1E/0x1F have widths 0) — it is informational only.
- The encoding is single-byte, Cyrillic is cp1251 (`0xC0..0xFF` = `А..я`, `0xA8` = `Ё`, `0xB8` = `ё`). All 64 letters
  and the remaining codes `0x80..0xFF` have glyphs. The file length is never checked against the tables (§8.4).

## 3. Data

`Original\Data\H3bitmap.lod` — 9 FNT files (LOD entry type 0x50, all compressed); `H3sprite.lod` contains no fonts. **[lod]**

| File | Size | height | firstChar | Pixels | `left<0` (of them ≥0x80) | `right<0` (≥0x80) |
|---|---|---|---|---|---|---|
| `bigfont.fnt` | 39,354 | 19 | 0x1F | 0, FF | 4 (2) | 7 (3) |
| `CALLI10R.FNT` | 31,216 | 16 | 0x1F | 0, FF | 29 (17) | 64 (41) |
| `CREDITS.FNT` | 55,809 | 21 | 0x1E | 0, 1, FF | 3 (2) | 4 (2) |
| `HISCORE.FNT` | 55,809 | 21 | 0x1E | 0, 1, FF | byte-for-byte = `CREDITS.FNT` | |
| `MedFont.fnt` | 26,928 | 15 | 0x1F | 0, FF | 8 (3) | 5 (3) |
| `smalfont.fnt` | 24,033 | 15 | 0x1F | 0, FF | 12 (7) | 1 (0) |
| `TIMES08R.FNT` | 21,362 | 14 | 0x1E | 0, FF | 8 (4) | 1 (0) |
| `tiny.fnt` | 15,370 | 11 | 0x1F | 0, FF | 6 (3) | 0 |
| `verd10b.fnt` | 31,200 | 16 | 0x1E | 0, FF | 0 | 0 |

HD packs (in `_HD3_Data`; the reference install has the packs `ExchangeHeroesCastle`, `MegaPack_Rus 1.2`, `SoD_SP` enabled):
- `Packs\MegaPack_Rus 1.2\` — all 9 fonts. Only `CALLI10R`, `CREDITS`, `TIMES08R` match the LOD. Different: `BIGFONT`
  (60,600 bytes, height 24, shadows `1`, `left<0` for 146 codes, of them 76 ≥ 0x80), `HISCORE` (60,600, height 24), `MEDFONT` (25,233,
  height 15, with shadows), `SMALFONT` (21,936, height 16), `TINY` (15,260), `VERD10B` (36,717, height 17). **[lod]**
- `Common\Rus.Fonts\` — another set of 9 fonts (for example, `bigfont.fnt` height 20, `CREDITS.FNT` height 34);
  `Common\cham.fnt` (height 20) is an HD font. Which set wins when the names are the same was not investigated **[assumed: the
  installed pack]**. The substitution mechanism is probably HiHook HD.SoD #375 on the CRT `fopen` `0x619691`: the ENG loader first opens
  `<data directory>\name` (§5.2) **[assumed]**.

All 28 files (9 from the LOD, 9 + 9 from HD, `cham.fnt`) are suitable for diff tests and parsing unit tests: the format is the same.

## 4. The `font` object (0x1260) **[asm]+[harness]**

### 4.1 Layout
| + | Field | Source |
|---|---|---|
| 0x00 | vptr `0x63e5f4` (`0x63d5d4`) = {`0x4b4da0`, `0x55d300`, `0x4b4fb0`} | constructor |
| 0x04..0x1B | `H3ResourceItem`: name[12], byte `+0x10` = 0, type = **0x50**, ref = 0 | `InitiateResource(name, 0x50)` |
| 0x1C..0x103B | copy of `TFontSpec` (0x1020 bytes of the file): `+0x21` height (u8), `+0x22` yOffset (i8), `+0x3C` `width[256]`, `+0xC3C` `offset[256]` | `rep movsd` 0x408 dwords |
| 0x103C | `H3BasePalette565` (0x21C): vptr `0x640378` (`0x63f358`), name[0]=0, type 0, ref −1 | `0x522b40` (`Initiate`) |
| 0x1058 | palette `u16 color[256]` | **not written by the constructor**; filled by `SetPalette` |
| 0x1258 | `u8* bitmap` | `operator new(dataSize)` + copy of `dataSize` bytes (if not NULL) |
| 0x125C | `i32 bufferSize` | `dataSize` (written even with a NULL buffer) |

H3API names the fields the same way (`height` +0x21, `width[]` +0x3C, `bufferOffsets` +0xC3C, `palette` +0x103C, `bitmapBuffer`,
`bufferSize`). Bytes `+0x1C..+0x20` and `+0x23..+0x3B` are not read by the font code. **[asm]**

### 4.2 Constructor `0x4b4dd0` (`0x4b4ea0`)
```
InitiateResource(this, name, 0x50);  memcpy(this+0x1C, spec, 0x1020);  Palette565::Initiate(this+0x103C);
vptr = 0x63e5f4;  bitmap = operator new(dataSize);  bufferSize = dataSize;  if (bitmap) memcpy(bitmap, data, dataSize);
```
The palette name bytes `+0x1041..+0x104F` and all palette colors are left as they were. **[asm]+[harness]**

### 4.3 Destructor `0x4b4e70` (`0x4b4f40`)
`vptr = 0x63e5f4; if (bitmap) free(bitmap); ~H3BasePalette565(this+0x103C); ~H3ResourceItem(this)`. Slot 0 `0x4b4da0`:
the destructor plus `free(this)` when `flags & 1`. **[asm]**

## 5. Loading

### 5.1 `GetFont` `0x55bd10` (`0x55bdf0`), ECX = name **[asm]**
The same scheme as the other cached loaders (`src\h3\res\loader.h`): `strncpy(key, name, 12)`, lookup in the manager `0x69e560`
(`0x69d590`); found → `ref++` (before the NULL check), return **without a type check**. Otherwise `f = loadFont(name)`; if `f`:
`AddItem({f->name[0..11], f})` and `f->ref++` (ref = 1).

### 5.2 `loadFont` `0x55bae0` (`0x55bc70`), ECX = name **[asm]**
```
ENG: path = string 0x69e528 (data directory) + name;  fp = fopen(path ? path : "", "rb")      // RUS: this branch does not exist
     if (fp) { fseek(fp,0,2); size = ftell(fp); fseek(fp,0,0);
               FileStream st{vptr 0x641144, fp};  f = loadFontData(name, &st, size);  fclose(fp);  return f; }
lod = the first archive of the current mode's "pictures" list (table [0x69e570] (RUS [0x69d5a0]), pair +8/+0xC) for which
      FindFileInLod(lod, name)                                                // as in pcx.md §4.2, the same UB with an empty list
if (!lod) {
    ResError("GetFont", 0x50, name)                                            // MessageBoxA "…could not find the "font" resource…"
    lod = the same lookup for "default.fnt"
    if (!lod) { ResError("GetFont", 0x50, "default.fnt"); return NULL; }
}
e = LoadFileFromLod(lod, name)       // !!! the original name, not "default.fnt"
LodStream st{vptr 0x641138 (0x640118), lod};  return loadFontData(name, &st, e->size /* +0x14, unpacked size */);
```
- **The fallback font bug.** If the original name is absent but `default.fnt` is found, `LoadFileFromLod(lod, name)` does not find the name
  in that archive and returns 0, then `[0 + 0x14]` is read — an exception. There is no `default.fnt` in the LOD **[lod]**, so in practice —
  two windows and `NULL`. To reproduce: two "not found" calls and `NULL`; treat the branch with a found `default.fnt` as a crash.
- Stream reading (slot 1): LOD — `0x559360` (`0x559550`): `H3Lod::Read(lod, buf, n) == 0 ? n : 0` (the whole entry is unpacked on the
  first read, after that `memcpy` without bounds checks, see `pcx.md` §4.3); file — `0x559340`: `fread(buf, 1, n, fp)`. Nobody checks
  the read result.

### 5.3 `loadFontData` `0x55b960` (`0x55bad0`): ECX = name, EDX = stream, stack: size **[asm]**
```
TFontSpec spec;  st->read(&spec, 0x1020)                       // on the stack, 0x1020 bytes
n = size - 0x1020;  data = operator new(n);  st->read(data, n)  // with n < 0 — a huge new → NULL → read(NULL, …): UB
f = operator new(0x1260);  f = f ? font::font(f, name, &spec, n, data) : NULL
if (data) free(data)                                            // the constructor made its own copy
key = "game.pal";  pal = ResMgr.find(key);  if (pal) pal->ref++                 // via 0x55ae30 + 0x55d5c0
if (!pal) { pal = loadPalette565("game.pal") /*0x55b270*/; if (pal) AddToCache(pal) /*0x5596f0: AddItem + ref++*/ }
if (pal) { f->SetPalette(pal) /* f is not checked */;  pal->vEraseFromResourceManager() }   // ref-- (and removal at 0)
return f
```
- The font stores a **copy** of the `game.pal` palette converted to 16 bits according to the current pixel format (`SetPixelFormat`). Usually
  `game.pal` is already in the cache (the game initialization loads it), and ref returns to its previous value. **[asm]**
- If the palette failed to load, the font colors stay uninitialized (heap garbage).
- `0x55a070`/`0x55a260` (RUS `0x55a300`/`0x55a680`; turning the Fisher-Price cheat off/on; `0x55a070` is also called from
  `0x6021d8` — apparently after a pixel format change **[assumed]**) bypass the cache and, for each resource of type 0x50, reload
  `game.pal` via `0x55b270` (without the cache), call `SetPalette` and delete the palette. **[decomp]**

## 6. Drawing text

Common: `adv(c) = L[c] + S[c] + R[c]`, where `L/S/R` are `width[c]` (i32, 32-bit addition); `H = (u8)height`. The table index is
an **unsigned byte** (`AND 0xFF`/`MOVZX`), except for two places in ENG `DrawBoundedString` (§6.3). `Bitmap16Bit`: the functions read
only `+0x2C` (row pitch in bytes) and `+0x30` (the `u16*` buffer). The color `color` (TColor) is turned into a palette index:
```
Col(color) = (color & 0x100) ? (color & ~0x100) : color + 9          // AND BH,0xFE — only bit 8 is cleared
```
TColor values from H3API: 0 SILVER → 9 `#A6CAF0`, 1 REGULAR → 10 `#F9F2DA`, 2 HIGHLIGHT → 11 `#EDD57A`, 3 GOLD → 12 `#EBB923`,
4 WHITE → 13 `#FFFFFF`, 0x0D GREEN → 22 `#00FF00`, 0x17 BLACK → 32, 0x1B RED → 36 `#FF0000`, 0x1D YELLOW → 38 `#FFFF00`
(colors are from `game.pal` in the LOD) **[lod]**. The index is not bounded: when `Col + hl ≥ 256` it reads past the palette (`+0x1258…`).

### 6.1 `DrawCharacter` `0x4b4f00` (`0x4b4fd0`): (int ch, pcx, x, y, int color) **[asm]+[harness]**
```
if (ch < 0 || ch >= 256) return;                                  // signed comparison
src = bitmap + offset[ch];  row = (u8*)pcx->buf + pcx->pitch*y + (L[ch] + x)*2;   // 32-bit arithmetic, no clipping
for (r = H; r > 0; --r) {
    d = row;
    for (k = S[ch]; k > 0; --k) { b = *src++; if (b) *(u16*)d = (b == 0xFF) ? pal[color] : pal[32]; d += 2; }
    row += pcx->pitch;
}
```
`pal[i]` = the `u16` at `+0x1058 + 2i`; `color` is a signed i32 without checks. When `S ≤ 0` the rows are skipped and `src` does not advance.

### 6.2 `DrawStringExecute` `0x4b4fc0` (`0x4b5090`): (s, len, pcx, x, y, color, cx, cy, cw, ch, cursor) **[asm]+[harness]**
```
y += (i8)font[+0x22];
if (s[0] && L[s[0]] < 0) x -= L[s[0]];                         // the first glyph is not left of x
if (y < cy || H + y > cy + ch) return;                          // the line is entirely inside vertically, otherwise nothing
while (len > 0 && L[*s] + x < cx) { x += adv(*s); ++s; --len; } // dropping what is left of cx; {} are NOT special here: their width counts,
                                                                // and the highlight flag does not change
c2 = Col(color)
if (len == 0 && cursor != -1) { DrawCharacter('_', pcx, x, y, c2); return; }
hl = 0; i = 0;
while (len > 0) {
    c = *s;
    if (c == '{') hl = 1;  else if (c == '}') hl = 0;
    else {
        if (adv(c) + x > cx + cw) break;                        // the character does not fit on the right — end of the line
        DrawCharacter(c, pcx, x, y, c2 + hl);
        if (cursor == i) DrawCharacter('_', pcx, x, y, c2);     // cursor under the character, color without highlight
        x += adv(c);
    }
    ++s; --len; ++i;                                            // i counts the brackets too
}
if (cursor == i) DrawCharacter('_', pcx, x, y, c2 + hl);        // cursor at the end (with highlight)
```
- The original does have a `switch (color-1)` over the table `0x4b51dc`, but both branches are identical — dead code.
- The cursor is drawn without a rectangle check. The cursor position is counted from the first character **after** the dropping on the left.
- A negative `len` draws nothing except the cursor when `cursor == 0`.

### 6.3 `DrawBoundedString` `0x4b51f0` (`0x4b52d0`): (s, pcx, x, y, w, h, color, align, cursor) **[asm]+[harness]**
`align`: bits 0..1 — horizontal (0 left, 1 center, 2 right), bit 2 (4) — vertical center, bit 3 (8) — bottom.
```
if (!s) return;  len = strlen(s);  yOff = 0
if (len == 0) { if (cursor != -1) DrawCharacter('_', pcx, x, y, Col(color)); return; }   // without yOffset and clipping
if (align & 4) { align &= ~4; n = LineLength(s, w);                                   // §7.2 — ITS OWN wrapping algorithm
    if (n*H < h) yOff = (h - n*H) / 2;  else if (h < 2*H) yOff = (h - H) / 2; }      // division toward zero (both builds)
if (align & 8) { align &= ~8; t = LineLength(s, w) * H;  if (t < h) yOff = h - t; }  // with 4|8, "bottom" overrides center
i = 0
loop:
  if (s[i] == 0) return
  if (H + yOff > h && yOff != 0) return                         // the first line (yOff == 0) is always attempted
  start = i;  width = 0
  while (s[i] == '{' || s[i] == '}') ++i                        // leading brackets
  c = s[i]
  if (c) {
      if (L[c] < 0) width = -L[IDX(c)]                          // (*) ENG: IDX = (i8)c, RUS and ENG+HD: (u8)c
      while (c && c != '\n' && width <= w) { if (c != '{' && c != '}') width += adv(c); c = s[++i]; }
  }                                                             // i is the character where it stopped (not counted)
  j = i - 1;  while ((s[j] == '{' || s[j] == '}') && j > start) --j      // with i == 0, s[-1] is read
  if (i > 0 && R[s[j]] < 0) width -= R[s[j]]                    // the last glyph is not right of the edge
  k = i                                                         // no wrapping: the line is [start, i), then i+1 (skipping \n)
  if (width > w) {                                              // wrapping
      saved = width;  fb = 0
      if (R[s[j]] < 0) width += R[IDX(s[j])]                    // (*) undoing the correction, the same signed index in ENG
      k = j
      if (s[j] != ' ')
          for (;;) {                                            // backwards to a space
              if (k < start) break
              c = s[k]
              if (c != '{' && c != '}') {
                  width -= adv(c)
                  if (yOff + 2*H > h && width < w) break        // last line: cut in the middle of a word (at s[k])
                  if (fb == 0 && width < w) fb = k              // the rightmost point where it fits
              }
              if (s[--k] == ' ') break
          }
      if (k <= start) { k = fb; width = saved }                 // no space: cut at fb, the width is the full one (with the excess)
      if (s[k] == ' ') width -= adv(' ')
  }
  dx = align == 1 ? (w - width) / 2 : align == 2 ? w - width : 0 // any other align value — as 0
  DrawStringExecute(s + start, k - start, pcx, x + dx, y + yOff, color, x, y, w, h, cursor)
  yOff += H;  i = k + 1;  if (i < len) goto loop
```
Consequences (reproduce all of them):
- **Character loss.** When wrapping without a space the line is `[start, k)` and the next one starts at `k+1`: `s[k]` is not drawn anywhere.
  On the "last" line (`yOff + 2H > h`) the cut is made in the middle of a word even if there is a space earlier — at the first position from the end
  where the width is `< w`.
- The width used for alignment when `k = fb` is `saved`, i.e., it includes the characters that did not make it into the line.
- `fb == 0` means "not found". If the line does not start at 0 (`start > 0`) and no `fb` was found (for example, `w ≤ 0`, or the line
  starts with a space and `adv(' ') ≥ w`), then `k = 0`: a negative length is passed to `DrawStringExecute` (only the cursor is drawn,
  when `cursor == 0`), and the next line again starts at `s[1]`. The exit happens by height.
- `cursor` is the same for all lines: the cursor appears in every line that has the position `cursor`.
- Lines that do not fit into `h` entirely are not drawn (§6.2), but they take up space (`yOff += H`).
- **(\*) Signed index in ENG.** `MOVSX ECX,AL` (`0x4b5349`) and `MOVSX EAX,DL` (`0x4b53e5`): for `c ≥ 0x80` the code reads
  `font + 0x3C + 12·(c−256)` (or `+0x44`), i.e., somewhere from `font − 0x5C4` to `font + 0x30` — the heap header and unrelated data before the
  object. It triggers only if the character really has `L < 0` (the first character of the line) or `R < 0` (the last one when wrapping).
  The harness with garbage before the object got coordinates like `x ≈ −16 million`, and the original crashed on a write. HD.SoD patches the bytes
  `0x4b534a` and `0x4b53e6` (`BE → B6`, i.e., `MOVZX`) — after this fix ENG matches RUS and the unsigned model **[harness]**.

## 7. Measuring text **[asm]+[harness]**

All measurements compute `adv(c)` with an unsigned index; negative fields are taken into account only as part of the sum.

| Function | What it computes |
|---|---|
| `GetCharacterWidth(u8 c)` | `adv(c)` (the argument is a byte; the upper bits of the stack slot are ignored) |
| `get_string_width(s)` | `Σ adv` over **all** bytes up to the NUL, including `{`, `}`, `\n` |
| `LineWidth(s)` | `Σ adv` without `{` `}`; **loops forever on the first `\n`** (the index does not advance) |
| `LongestLineWidth(s)` | the maximum of `Σ adv` (without `{` `}`) over the segments between `\n` |
| `longest_word_length(s)` | the maximum of `Σ adv` (without `{` `}`) over words; the separators are space and `\n` |

### 7.1 The common wrapping scheme in `LineLength` and `LongestWrappedLineWidth`
It differs from `DrawBoundedString`: there is no skipping of leading brackets, no correction for negative `L`/`R`, no "cut the last
line" rule, and with `k = fb` the width is not restored.
```
len = strlen(s);  i = 0;  if (len <= 0) return 0
do {
    c = s[i];  if (c == 0) return result
    width = 0;  start = i;  wrap = false
    for (;;) { if (c == '\n') break;  if (width > w) { wrap = true; break; }
               if (c != '{' && c != '}') width += adv(c);  c = s[++i];  if (c == 0) break; }
    if (wrap || width > w) {
        fb = 0;  c = s[--i]
        if (c != ' ')
            for (;;) { if (i < start) break;
                       if (c != '{' && c != '}') { width -= adv(c); if (fb == 0 && width < w) fb = i; }
                       c = s[--i];  if (c == ' ') break; }
        if (i <= start) i = fb
        [LongestWrapped: if (s[i] == ' ') width -= adv(' ')]
    }
    [LineLength: ++lines]   [LongestWrapped: max = max(max, width)]
    ++i
} while (i < len)
```
### 7.2 `LineLength` — returns the number of lines. When `w ≤ 0` (and in general, when for a line with `start ≥ 1` neither a
space nor `fb` is found) the index goes back to 1 and the loop **never ends** (harness: `("ab", 0)` and `("ab cd", 0)` hang,
`("a", 0)` and `("ab", 1)` do not). Through it, `DrawBoundedString` with bits 4/8 hangs as well.
### 7.3 `LongestWrappedLineWidth` — the maximum `width` over the lines; the same hangs.

### 7.4 `fillLinesVector` `0x4b58f0` (`0x4b59e0`): (s, w, `vector<string>& out`)
The containers are VC6 (Dinkumware): `std::string` 0x10 = {allocator, `char* ptr`, `len`, `res`}, the buffer has a reference counter at
`ptr[-1]`; `vector` 0x10 = {allocator, first, last, end}. Calls: `erase(first,last)` `0x4b5d70` (`0x4b5e60`), `insert(last, 1, line)`
`0x4af250` (`0x4af380`), `append(1, ch)` `0x4b5ca0` (`0x4b5d90`). **Brackets are ordinary characters here**: their width is counted, and they
get into the lines as is.
```
out.clear();  line = "";  p = s;  if (*p == 0) return;  lineW = 0
do {
    nsp = 0;  pendW = 0;  sp = adv(' ')
    while (*p == ' ' || *p == '\n') {
        if (*p == '\n') { out.push_back(line); line = ""; lineW = nsp = pendW = 0; }
        else            { ++nsp; pendW += sp; }
        ++p
    }
    q = p;  wordW = 0;  while (*q && *q != ' ' && *q != '\n') wordW += adv(*q++)
    if (wordW + pendW + lineW > w) {
        if (lineW > 0) { out.push_back(line); line = ""; lineW = 0; }
        nsp = pendW = 0                                          // the spaces at the wrap point are lost
        while (wordW > w) {                                      // the word is longer than the line — cut it character by character
            while (*p && *p != ' ' && *p != '\n' && adv(*p) + lineW <= w) { line += *p; wordW -= adv(*p); lineW += adv(*p); ++p; }
            out.push_back(line); line = ""; lineW = 0            // if the very first character is wider than w — an infinite loop
        }
    }
    line.append(nsp, ' ');  lineW += pendW;  line.append(p, q);  p = q;  lineW += wordW
} while (*p)
if (lineW > 0) out.push_back(line)                               // a zero-width tail and an empty last line are lost
```
Leading spaces of a paragraph (at the start of the text and after `\n`) are kept; `"\n\n"` gives empty lines. **[harness]** (with `w` not less than the
maximum `adv`; `("mmm", 2)` hangs).

## 8. Quirks and UB
1. **Infinite loops** (§7.2–7.4, `LineWidth`): the original hangs; it is enough for our implementation not to hang (for example, by limiting
   the number of iterations) — but on valid inputs the result must match.
2. **No clipping against `Bitmap16Bit`**: glyphs, the cursor `_` and lines beyond the edge of the picture are written outside the buffer if the text rectangle
   (`x, y, w, h`) extends beyond the picture. Callers must pass a rectangle inside the picture.
3. The `GetFont` cache does not check the resource type: a different resource may be returned under a font's key (as with PCX/DEF).
4. File sizes are not checked: `offset[c] + span·height` may point past the bitmap, `fileSize < 0x1020` gives a `new` with
   a negative size. The data contain no such cases **[lod]**.
5. Color: `pal[Col(color) + hl]` with no bound on the index (§6); glyph pixels other than 0 and 0xFF are always `pal[32]`.
6. The fallback `default.fnt` is a crash (§5.2).
7. Different wrapping algorithms: `LineLength` (for vertical alignment and dialog sizes), drawing, and `fillLinesVector`
   can give a **different** number of lines for the same text (brackets, negative fields, the last line). This is the original's behavior.

## 9. ENG and RUS
| Function | Difference |
|---|---|
| `loadFont` | RUS has no "file from disk" branch (as with all loaders, see `loader.h`) |
| `DrawBoundedString` | RUS: `(u8)` indices in both places (*) — the same as ENG + HD patches #67/#68. The divisions by 2 are identical (toward zero) |
| `DrawStringExecute` | only the stack slot allocation |
| the rest | byte-for-byte identical |

## 10. Pure functions and the diff test

Pure (only the image's memory and CRT; no game globals needed) **[harness]**:

| Function | Preparation |
|---|---|
| `font::font`, `~font`, slot 0, `getSize`, `SetPalette` | the object is our own 0x1260 buffer (preferably inside a larger block, see below); the bitmap is allocated by the image's `operator new`, free it only via `~font`/the image's `free` |
| `DrawCharacter`, `DrawStringExecute`, `DrawBoundedString` | after the constructor fill `+0x1058` with a marker palette (`0x4000 | i`); the "`Bitmap16Bit`" is 0x38 bytes, only `+0x2C` (pitch) and `+0x30` (buffer) are needed; a buffer with guard margins of ≥ 200 px on all sides and the pattern `0xFFFF` |
| measurements of §7, `GetCharacterWidth` | the object only |
| `fillLinesVector` | the `vector` is 16 zero bytes; read the lines over `first..last` with a step of 0x10 (`ptr`, `len`); memory — the image's heap |

Recommendations:
1. **ENG reference with the HD fix.** Before the tests write `0xB6` to `0x4b534a` and `0x4b53e6` (ENG only; `VirtualProtect`) — this is
   what runs under HD. Without the fix the test must either avoid lines with characters ≥ 0x80 that have negative fields, or
   keep the font object inside a block with known bytes before it and compare with a model that reads the same memory.
2. Inputs: all 9 LOD fonts + the `MegaPack_Rus 1.2` fonts; strings of letters, spaces (including double ones), `\n`, `{`, `}`,
   Cyrillic, characters with negative `L`/`R` (`j`, `f`, `w`, `J`, `V`, …), random bytes 1..255; `w` 1..300 (and small values),
   `h` including values less than `H` and negative ones, `align` 0..15 and with extra bits, `color` with bit 0x100, `cursor` −1 and 0..len+2.
3. Before calling the original, run the model: if it predicts an infinite loop (`LineLength` with vertical alignment,
   `LongestWrappedLineWidth`, `fillLinesVector` with `w < max adv`) — skip; if it predicts a write beyond the guard margin —
   skip as well. Check the infinite loops separately in a thread with a timeout.
4. Compare: the whole buffer (including the guard margins), the measurement results, the contents of the line vector.
5. Loader: `GetFont` — like `Diff_Loaders` (the resource manager `InitRefResourceManager`, LOD `InitRefLods`, `SetPixelFormat`
   `0x55a8f0` (`0x55ae50`), replacing the window `0x559750`). Compare the object of §4.1 (except the vptr/pointer), the bitmap contents,
   the palette at `+0x1058` (`game.pal` colors in 565/555) and the ref of the `game.pal` palette in the cache. A missing name → two windows and `NULL`
   (the harness has no `default.fnt`). The ENG disk branch — on a temporary file, as for TXT/PAL.
   `loadFontData` can also be called directly with the stream `{vptr 0x641138 (0x640118), archive}` after `FindFileInLod`.

## 11. HD / SoD_SP patches (ENG addresses from `re\patchmap\hd_sodsp_patches.csv`)

| ENG (RUS) | Function | Patches |
|---|---|---|
| `0x4b4f00` (`0x4b4fd0`) | `DrawCharacter` | +0 HiHook HD.True32 #2066 and HD.SoD #2067; +0x74 (`0x4b4f74`, selecting `pal[color]` for a 0xFF pixel) LoHook HD.SoD #45 |
| `0x4b4fc0` (`0x4b5090`) | `DrawStringExecute` | `0x4b50a8` (after `{` → hl=1) LoHook HD.SoD #113; `0x4b50b5` (after `}` → hl=0) #114; `0x4b5196` (loop step) LoHook H3.TextColor #2462 |
| `0x4b51f0` (`0x4b52d0`) | `DrawBoundedString` | +0 LoHook HD.SoD #112; `0x4b51fa` LoHook H3.TextColor #2460; `0x4b534a`, `0x4b53e6` **1-byte Patch HD.SoD #67, #68** (`MOVSX → MOVZX`, §6.3); `0x4b54d4` (`CALL DrawStringExecute`) LoHook H3.TextColor #2461 |
| `0x522e00` (`0x522c40`) | palette copy in `SetPalette` | HiHook HD.True32 #1921 |
| `0x55bae0` (`0x55bc70`) | `loadFont` | 10 × Patch H3.LodTable (LOD table addresses `0x55bbc3…0x55bc97`) |
| `0x619691` | CRT `fopen` (the disk branch) | HiHook HD.SoD #375 |

Without patches: `GetFont`, `loadFontData`, the constructor, the destructor, `SetPalette` (the wrapper itself), all measurement functions of §7 and
`fillLinesVector`. Their behavior in the final game is the original one. HD.TE, HD+ and SoD_SP itself do not patch the font functions;
according to the project plan, H3.TextColor and H3.LodTable are integrated together with SoD_SP, at the end.

Conclusions **[assumed; the HD code was not studied]**:
- HD.True32 (the reference install has `HD.BPP = 32`, see `pcx.md`) replaces the glyph output and the font palette with 32-bit ones; the rules
  "0 — transparent, 0xFF — color, otherwise — shadow", the color selection and the line layout remain with the game code.
- HD.SoD #67/#68 is the fix of the signed index (§6.3). The LoHooks on `{`/`}` and H3.TextColor probably add color
  tags beyond `{…}` (H3.TextColor has its own color syntax). Without them only `{` and `}` are supported, as "highlight +1".
- Fonts from the pack (`MegaPack_Rus 1.2`) come in through the disk branch of the ENG loader (the `fopen` hook).
