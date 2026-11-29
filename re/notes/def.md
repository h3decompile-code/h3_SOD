# DEF sprites in Heroes3.exe (RUS SoD 3.2): loading and decoding

Date: 2026-10-16. Addresses are RUS `Original\Heroes3.exe` unless stated otherwise. ENG addresses are taken from `re\match\eng_rus_map.csv`.
All functions in this note are **byte-for-byte identical** in ENG and RUS (`identical=True`); only the addresses differ.
Sources: a copy of the Ghidra database (pseudocode and instruction dump), raw exe bytes, parsing of all DEFs from `Original\Data\H3sprite.lod`.
Tags: **[asm]** — verified against the instructions; **[decomp]** — from pseudocode without line-by-line checking; **[lod]** — verified on the data
(2565 DEFs, 34,323 frames); **[assumed]** — an assumption.

Names in our Ghidra database: class `H3ResourceItem_0063C690` is `H3LoadedDef`, `H3ResourceItem_0063C69C` is `H3DefFrame`,
`H3ResourceItem_0063F364` is `H3(Base)Palette888`. The `FUN_0047…` functions below are named by meaning (our names).

## 0. Key points

1. **The game has no separate "unpack a frame into indices" function.** Every decoder writes 16-bit pixels directly via `palette565`.
   Indices are conveniently obtained by substituting the palette (§9).
2. In the image for the test harness you must set **byte `[0x695916] = 0xFF`** (it is written by the global initializer `0x47c200` from `_cinit`).
   This byte is the code of a "raw" segment in format 1. Three decoders remember it in static variables **on the first call**,
   so it must be set before the first drawing. Otherwise format 1 is decoded incorrectly, and this can no longer be fixed.
3. The blend masks `u16 [0x695914]` (half) and `u16 [0x69591a]` (quarter) are written by `0x47c400`, which is called from `0x55ae50`.
   Without them all shadows yield 0.
4. **Frames are cached globally by name** (12 characters, `_strcmpi`) in the shared resource manager `0x69d590`. In H3sprite.lod,
   128 frame names in 19 DEF pairs have different contents: whichever DEF is loaded first, its frame is the one that gets drawn (§8.1).
5. Two "foreign format" branches contain a bug: `srcW` is passed as `srcX` (§7.6). SoD_SP places a LoHook exactly at these
   two places (§10).
6. The addresses in `re\patchmap\hd_sodsp_patches.csv` are addresses of the **ENG** exe, which HD launches from `_HD3_Data`. Details are in
   `re\notes\pcx.md` §0. This is confirmed here too: the HiHooks sit at the ENG entry points `0x55c9c0` (Load) and `0x47be90` (DrawToPcx16).
   In RUS, `0x55c9c0` is the middle of Load, and `0x47be90` is the middle of the instruction `MOV ECX,EAX` (`0x47be8f`). In §10 the patches are converted to RUS.

## 1. Functions

`STD10` — the common 10 drawing arguments: `srcX, srcY, srcW, srcH, u8* dstBuf, dstX, dstY, dstW, dstH, dstPitch` (pitch in bytes).
All drawing functions are `__thiscall`, `this` = `H3DefFrame*`, arguments on the stack, the callee cleans up (`RET 4N`).
Flags are tested as a **byte** (`TEST r8`), `color` as a **u16**.

| RUS | ENG | Name | Call | Arguments | Purpose |
|---|---|---|---|---|---|
| `0x55c7a0` | `0x55c9c0` | `H3LoadedDef::Load` | ECX=name, `RET` | — | cache → LOD → parse → cache, ref=1 (§4) **[asm]** |
| `0x47b8c0` | `0x47b240` | `H3LoadedDef::Init` | thiscall, `RET 0x10` | name, type, w, h | header, group arrays (§4.2) **[asm]** |
| `0x47ba90` | `0x47b410` | `H3LoadedDef::AddDefGroup` | thiscall, `RET 8` | id, count | `groups[id] = new DefGroup(count)`, `active[id] = 1` **[asm]** |
| `0x47bb00` | `0x47b480` | `H3LoadedDef::AddFrameToGroup` | thiscall, `RET 8` | id, frame | `0x47b840(groups[id], frame)` **[asm]** |
| `0x47b7e0` | `0x47b160` | `DefGroup::DefGroup` | thiscall, `RET 4` | count | `{0, count, new H3DefFrame*[count]{}}` **[asm]** |
| `0x47b840` | `0x47b1c0` | `DefGroup::Add` | thiscall, `RET 4` | frame | if `n < cap`: `frames[n++] = frame`, return n; otherwise 0 **[asm]** |
| `0x47b830` | `0x47b1b0` | `DefGroup::~` | fastcall ECX | — | `free(frames)` (if not NULL) **[asm]** |
| `0x47c300` | `0x47bc80` | `H3DefFrame::H3DefFrame` | thiscall, `RET 0x28` | name, fullW, fullH, data, size, comp, w, h, left, top | frame, copy of the data (§3.3) **[asm]** |
| `0x47c250` | `0x47bbd0` | `H3DefFrame::H3DefFrame` (no margins) | thiscall, `RET 0x18` | name, w, h, data, size, comp | margins = 0, `full = w×h` **[asm]** |
| `0x47c3d0` / `0x47c220` | `0x47bd50` / `0x47bba0` | `~H3DefFrame` / `vDestroy` | thiscall / `RET 4` (flags) | — | `free(rawData)`; `flags&1` → `free(this)` **[asm]** |
| `0x47b9e0` / `0x47b890` | `0x47b360` / `0x47b210` | `~H3LoadedDef` / `vDestroy` | thiscall / `RET 4` | — | frees the groups, palettes, `active`; **does not touch the frames** **[asm]** |
| `0x55d190` | `0x55d3b0` | `H3LoadedDef::vDeref` (slot 1) | thiscall | — | ref−−, at 0: deref of all frames, removal from the cache (§5) **[decomp]** |
| `0x55d0e0` | `0x55d300` | `H3ResourceItem::vDeref` (the frame's slot 1) | thiscall | — | ref−−, at 0: remove from the cache and `vDestroy(1)` **[decomp]** |
| `0x47c170` | `0x47baf0` | `GroupsByType` | fastcall ECX=type | — | 0x42→22, 0x44→18, 0x49→5, 0x40/43/45/46/47→1, otherwise 0 **[asm]** |
| `0x47c510` | `0x47be90` | `H3DefFrame::DrawToPcx16` | `RET 0x34` | STD10, pal565, mirror, skipRuns | format 1 (inside); 0/2 → `0x47dce0`; 3 → `0x47d040` (§7.2) **[asm]** |
| `0x47c980` | `0x47c300` | `Frame::DrawSpecial` | `RET 0x38` | STD10, pal565, mirror, u16 color, half | format 1 with special colors (shadows, outline) (§7.3) **[asm]** |
| `0x47ef00` | `0x47e880` | `Frame::DrawTransparent` | `RET 0x34` | STD10, pal565, mirror, transparent | semi-transparent format 1 (§7.4) **[asm]** |
| `0x47dce0` | `0x47d660` | `Frame::Draw02` | `RET 0x34` | STD10, pal565, mirror, vflip | formats 0 and 2 (§7.5) **[asm]**+**[decomp]** |
| `0x47e7c0` | `0x47e140` | `Frame::Shadow2` | `RET 0x34` | STD10, pal(unused), mirror, vflip | format 2 shadows (§7.5) **[asm]**+**[decomp]** |
| `0x47d040` | `0x47c9c0` | `Frame::Draw3` | `RET 0x34` | STD10, pal565, mirror, u16 color | format 3 (§7.6) **[asm]**+**[decomp]** |
| `0x47d490` | `0x47ce10` | `Frame::Draw3Half` | `RET 0x34` | STD10, pal565, **u16 color, mirror** | format 3, 50% (§7.6) **[decomp]** |
| `0x47d8d0` | `0x47d250` | `Frame::Shadow3` | `RET 0x30` | STD10, pal(unused), mirror | format 3 shadows (§7.6) **[decomp]** |
| `0x47c400` | `0x47bd80` | `InitBlendMasks` | fastcall ECX=R, EDX=G, [esp+4]=B, `RET 4` | masks | `u16 [0x695914]`, `[0x69591a]` (§6) **[asm]** |
| `0x47c200` | — | global initializer | `ret` | — | `mov byte [0x695916], 0xFF` **[asm]** |
| `0x5231b0` | `0x523370` | `H3BasePalette888(rgb768)` | thiscall, `RET 4` | `const u8 rgb[768]*` | vptr `0x63f364`, copy of 0x300 bytes **[asm]** |
| `0x522a00` | `0x522bc0` | `H3BasePalette565::InitiateFromPalette888` | thiscall, `RET 0x1c` | pal888*, rB, rS, gB, gS, bB, bS | 888 → 16 bits (§6) **[asm]** |
| `0x522c10` / `0x523230` | `0x522dd0` / `0x5233f0` | Palette565 / Palette888 copies | thiscall, `RET 4` | src | vptr `0x63f358` / `0x63f364`, copy of 0x200 / 0x300 bytes **[asm]** |
| `0x5232b0` | `0x523470` | `Palette888_FisherPrice` | thiscall, `RET 0x10` | float ×4 | the `nwcphisherprice` cheat (§6) **[asm]** |
| `0x47bba0` / `0x47bb20` | `0x47b520` / `0x47b4a0` | `Def::Rebuild565From888` / `Def::SetPalette565` | fastcall / thiscall `RET 4` | — / `const u16[256]*` | recreate `palette565` **[asm]** |
| `0x47bc60` / `0x47bc70` | `0x47b5e0` / `0x47b5f0` | `&palette565->color` / `RotateColors` | — | — | helpers **[asm]** |

**`H3LoadedDef` wrappers** (thiscall, `this` = DEF; `def->palette565` is passed everywhere, `f` = `groups[g]->frames[i]`) **[asm]**:

| RUS | Arguments | What it calls |
|---|---|---|
| `0x47bc90` | g, i, STD10, mirror, skipRuns (`RET 0x38`) | `f->0x47c510(STD10, pal, mirror, skipRuns)` |
| `0x47bd00` | g, i, STD10, mirror, color (`RET 0x38`) | `f->0x47c980(STD10, pal, mirror, color, half=0)` |
| `0x47bd60` / `0x47bdb0` | i, STD10, mirror [, color] (group 0) | `0x47d040(…, mirror, color or 0)` |
| `0x47be00` | i, STD10, mirror (group 0) | `0x47d8d0` |
| `0x47be50` | i, buf, dstX, dstY, dstW, dstH, pitch, mirror (`RET 0x20`) | `0x47c510(0, 0, f->width, f->height, …, skipRuns=1)` |
| `0x47bea0` | i, STD10, mirror (group 0) | `0x47c510(…, skipRuns=1)` |
| `0x47bef0` / `0x47bf40` / `0x47bf90` | i, STD10, mirror, vflip (group 0) | `0x47dce0` / `0x47e7c0` / first `0x47dce0`, then `0x47e7c0` |
| `0x47c020` / `0x47c070` / `0x47c0c0` | g, i, STD10, mirror (`RET 0x34`) | `0x47d040(color=0)` / `0x47d8d0` / `0x47d490(color=0, mirror)` |
| `0x47c110` `DrawTransparent` | g, i, STD10, mirror, transparent (`RET 0x38`) | `0x47ef00` |

## 2. DEF file format **[asm]** (Load) + **[lod]**

All fields are little-endian `u32`/`i32`.
```
0x000 u32 type        0x40 sprite, 0x41 spritedef, 0x42 creature, 0x43 advobj, 0x44 hero, 0x45 tileset,
                      0x46 pointer, 0x47 interface, 0x48 sprite frame, 0x49 combat hero (strings at 0x559eb0)
0x004 u32 width       -> def->widthDEF
0x008 u32 height      -> def->heightDEF
0x00C i32 groupCount
0x010 u8  pal[256][3] R,G,B (byte0 = R)
0x310 groups back to back, groupCount times:
      u32 id; u32 count; u32 unk1; u32 unk2      // unk1/unk2 are ignored; the files contain garbage like 0x7A00A0 there
      char names[count][13]                      // frame name; the first 12 characters go into the cache key and into the object
      u32 offsets[count]                         // absolute offset of the frame header from the start of the file
frame (for types 0x40,0x42..0x47,0x49):
      u32 size; u32 comp; u32 fullW; u32 fullH; u32 w; u32 h; i32 left; i32 top;   // 32 bytes
      u8  data[size]                             // data = the frame's rawData; offsets inside data are from its start
```
Inside `data` **[asm]**+**[lod]**:
- **comp 0**: `w*h` index bytes row by row, the row stride is `width2` (= w).
- **comp 1**: `u32 rowOff[h]`; a row is pairs `(u8 code, u8 len-1)`. `code == 0xFF` (byte `[0x695916]`) is a "raw" segment, followed by `len`
  indices. Otherwise it is a run of `len` pixels of "code" `code`.
- **comp 2**: `u16 rowOff[h]`; a segment is a byte `b`: `code = b>>5`, `len = (b&31)+1`. `code == 7` is raw, `len` indices follow.
- **comp 3**: `u16 blockOff[h][w/32]` (one per 32 pixels of a row); segments as in format 2. A row's blocks are contiguous in memory;
  the decoder takes only the offset of the first needed block and then reads the stream sequentially (§7.6).

H3sprite.lod data **[lod]**: 4013 entries, 2565 DEFs. Types in the headers: 0x40 — 144, 0x42 — 145, 0x43 — 1380, 0x44 — 56,
0x45 — 21, 0x46 — 4, 0x47 — 797, 0x49 — 18; there are no types 0x41 and 0x48. The "type" field in the LOD entry sometimes does not match the header
(for example, 12 entries with type 0x41), but the loader does not read it.
Formats by DEF type: 0x40/0x42/0x46/0x47/0x49 → 1; 0x43/0x44 → 3; 0x45 → 0 (665) and 2 (187).
Everything below has been verified on all frames:
- group ids are always less than `GroupsByType(type)`, `size == 0` never occurs, format 0 has `size == w*h`;
- in format 3 the width is a multiple of 32, the blocks are contiguous, segments do not cross a 32-pixel boundary;
- every row of formats 1/2/3 yields exactly `w` pixels.

Exceptions: `SGTWMTA.def` and `SGTWMTB.def` (§8.4); 11 frames have `full` ≠ the DEF size; 12 frames have `left+w > fullW` or similar.
Run codes: format 1 — 0, 1, 4, 5, 6, 7 (widely), 2 and 3 (~100 each), code 9 in `HISCCAM/HiScExt/HISCSTA.def`; format 2 — 0, 1, 2, 3, 4;
format 3 — 0, 1, 2 (26 times), 4, 5.

## 3. Object layout **[asm]**

### 3.1 Common header `H3ResourceItem` (0x1C), `InitiateResource` `0x558b80` (thiscall name, type; `RET 8`)
`+0 vptr` (`0x63ffec`) · `+4 char name[12]` (`strncpy(...,12)`) · `+0x10` byte 0 (the other 3 bytes are not written) · `+0x14 type` · `+0x18 ref`.
If `name == NULL`: `name[0]=0`, `type=0`, `ref=-1`, otherwise `ref=0`.

### 3.2 `H3LoadedDef` (0x38), vptr `0x63c690` = {`0x47b890` vDestroy, `0x55d190` vDeref, `0x47bcf0` (returns 0x38)}
| + | Field | Note |
|---|---|---|
| 0x14 | type | DEF type from the header (0x40…0x49) |
| 0x1C | `DefGroup** groups` | `groupsCount` pointers, missing groups = NULL |
| 0x20 | `H3Palette565* palette565` | |
| 0x24 | `H3Palette888* palette888` | |
| 0x28 | `groupsCount` | `GroupsByType(type)`, **not** `groupCount` from the file |
| 0x2C | `i32* activeGroups` | 1 if the group has been added; **not initialized** when `groupsCount == 0` |
| 0x30 / 0x34 | widthDEF / heightDEF | |

`DefGroup` (0xC): `+0 count` (frames added), `+4 capacity` (count from the file), `+8 H3DefFrame** frames`.

### 3.3 `H3DefFrame` (0x48), vptr `0x63c69c` = {`0x47c220`, `0x55d0e0`, `0x47c500` (returns `rawDataSize+0x48`)}
| + | Field (H3API) | Ctor `0x47c300` | Ctor `0x47c250` |
|---|---|---|---|
| 0x14 | type | 0x40 (constant) | 0x40 |
| 0x1C | rawDataSize | `size ? size : w*h` | `size ? size : w*h` |
| 0x20 | dataSize | `w*h` | `w*h` |
| 0x24 | compressionType | comp | comp |
| 0x28 / 0x2C | width / height (full) | fullW / fullH | w / h |
| 0x30 / 0x34 | frameWidth / frameHeight | w / h | w / h |
| 0x38 / 0x3C | marginLeft / marginTop | left / top | 0 / 0 |
| 0x40 | width2 (format 0 row stride) | w | w |
| 0x44 | `u8* rawData` | `H3Malloc(rawDataSize)` + a copy of `rawDataSize` bytes from `data` (if malloc returned NULL, there is no copy) | same |

**The frame data is the frame's own copy.** Load copies it from the file buffer into a temporary block, the ctor copies it once more into `rawData`, then the temporary
block and the file buffer are freed.

### 3.4 Palettes
`H3BasePalette888` / `H3Palette888` (0x31C, vptr `0x63f364`): `+0x1C u8 rgb[256][3]`.
`H3Palette565` (0x21C, vptr `0x63f358`): `+0x1C u16 color[256]`. The decoders read only `pal + 0x1C + 2*idx`.

## 4. Loading

### 4.1 `H3LoadedDef::Load` `0x55c7a0` (ECX = name) **[asm]**+**[decomp]**
```
char key[13]; strncpy(key, name, 12); key[12] = 0;
node = ResMgr(0x69d590).find(key);                 // 0x55e2f0: lower_bound + _strcmpi
if (node != end) { it = node->item; it->ref++; if (it) return it; }   // ref++ before the NULL check; the object type is not checked
lod = the first LOD from the list of set *[0x6982b4] (as in pcx.md §4.2) for which FindFileInLod(lod, name)
if (!lod) { 0x559eb0(ECX=0x6820e4 "GetSprite", EDX=0x40, name);       // MessageBox "could not find the "sprite" resource"
            repeat the search; if (!lod) { 0x559eb0(...); return NULL; } }
e = LoadFileFromLod(lod, name); buf = H3Malloc(e->size); Lod_Read(lod, buf, e->size);   // 0x4faed0, uncompress without checking
hdr = copy of buf[0..0x310)
def = H3Malloc(0x38); if (!def) return NULL;  Init(def, name, hdr.type, hdr.width, hdr.height)   // name as passed
p = buf + 0x310;  tmp = H3Malloc(groupCount*16)
for g in 0..groupCount-1:                          // signed comparison; groupCount <= 0 means no groups
    tmp[g] = {id=p[0], count=p[1]};  p += 16
    tmp[g].names = H3Malloc(13*count) ← memcpy(p);   p += 13*count
    tmp[g].offs  = H3Malloc(4*count)  ← memcpy(p);   p += 4*count
for g:
    AddDefGroup(def, id, count)
    for j in 0..count-1:
        if hdr.type ∈ {0x40,0x42,0x43,0x44,0x45,0x46,0x47,0x49}:
            fh = *(FrameHdr32*)(buf + offs[j]);  obj = H3Malloc(fh.size);  memcpy(obj, buf + offs[j] + 32, fh.size)
        else:                                      // "short" format: 16-byte records back to back from p; dead code, see §8.6
            r = *(u32[4]*)p; p += 16;  obj = H3Malloc(r[0]);  memcpy(obj, buf + offs[j], r[0])
        strncpy(k2, names + 13*j, 12); k2[12] = 0
        node = ResMgr.find(k2)
        if (node != end) { fr = node->item; fr->ref++; if (fr) goto add; }    // already in the cache: SOMEONE ELSE'S object is taken
        fr = H3Malloc(0x48);
        fr = fr ? 0x47c300(fr, names+13*j, fh.fullW, fh.fullH, obj, fh.size, fh.comp, fh.w, fh.h, fh.left, fh.top)
             //   (short format: 0x47c250(fr, name, r[2], r[3], obj, r[0], <comp from the uninitialized stack>))
                : NULL
        ResMgr.AddItem({strncpy(fr->name, 12), fr});  fr->ref++               // with fr == NULL — NULL dereference
    add:
        AddFrameToGroup(def, id, fr);  H3Free(obj)
for g: H3Free(names), H3Free(offs);   H3Free(tmp)
p888 = H3BasePalette888(hdr.pal)                                        // 0x5231b0
if (u8[0x69d620]) Palette888_FisherPrice(&p888, -1.0f, -1.0f, 1.5f, 1.2f)
p565.InitiateFromPalette888(&p888, [0x69c8d0],[0x69d604],[0x69c8c4],[0x69d600],[0x69d610],[0x69c8cc])   // rB,rS,gB,gS,bB,bS
def->palette565 (if it existed → vDestroy(1)) = new(0x21C) copy of p565        // 0x522c10
def->palette888 (if it existed → vDestroy(1)) = new(0x31C) copy of p888        // 0x523230
H3Free(buf)
ResMgr.AddItem({strncpy(def->name, 12), def});  def->ref++              // ref = 1
return def
```
The cache is shared by all resources: PCX, palettes, DEFs and frames. The reference count of a frame equals the number of slots in all DEFs that
reference it. The same frame in several groups is a single object.

### 4.2 `Init` `0x47b8c0`, `AddDefGroup` `0x47ba90` **[asm]**
```
Init: InitiateResource(this, name, type); groups = pal565 = pal888 = 0; groupsCount = 0; widthDEF = w; heightDEF = h; vptr = 0x63c690
      n = GroupsByType(type) (switch inlined); groupsCount = n
      if (n) { groups = H3Malloc(4n); activeGroups = H3Malloc(4n); for i<n: groups[i] = 0, activeGroups[i] = 0 }
AddDefGroup(id, cnt): g = H3Malloc(12); g = g ? DefGroup(g, cnt) : NULL
      groups[id] = g; activeGroups[id] = 1        // no check that id < groupsCount; an old group with the same id is lost
```

## 5. Release **[decomp]**
`vDeref` `0x55d190`: if `ref > 0` → `ref--`. If `ref == 0`: for `i < GroupsByType(type)`, if `i < groupsCount && active[i]`,
`frames[j]->vtbl[1]()` (frame deref) is called for `j < groups[i]->count`. Then once more "if `ref > 0` → `ref--`; if `ref == 0`":
the DEF is looked up in the cache by name; if found — `RemoveItem` and `vDestroy(1)`. A DEF not found in the cache is not destroyed.
Destructor `0x47b9e0` **[asm]**: `free(groups[i]->frames)` and `free(groups[i])` for `i < groupsCount`, then `free(groups)`,
`palette565/888->vDestroy(1)`, `free(activeGroups)` if it is not 0 (with `groupsCount == 0` it is garbage — UB).

## 6. Palette and masks
The formulas are **[asm]**; details in `re\notes\pcx.md` §5.
- `palette888` = the file's palette bytes as is. The exception is when the `nwcphisherprice` cheat is enabled (`u8 [0x69d620]`, toggled in `0x402450`).
  Then colors 10..255 go through `0x5232b0`; indices 0..9 are not changed.
- `palette565[i] = (u16)( SHR8(R, 8-rB) << rS | SHR8(G, 8-gB) << gS | SHR8(B, 8-bB) << bS )`. `SHR8` is the byte `SHR r8, cl`
  (`cl & 31`; with `bits == 0` or `bits >= 9` the result is 0). The left shift is 32-bit; the low 16 bits are stored. There is no rounding.
  565: `(R>>3)<<11 | (G>>2)<<5 | B>>3`; 555: `(R>>3)<<10 | (G>>3)<<5 | B>>3`.
- Bit widths and shifts are set by `SetPixelFormat` `0x55ae50` (fastcall R, G, [B]): `[0x69c8d0]/[0x69d604]` — R bits/shift,
  `[0x69c8c4]/[0x69d600]` — G, `[0x69d610]/[0x69c8cc]` — B. Without the call they are all 0, and the palette comes out all zeros.
- Special colors (indices 0..7) are **not substituted** in the palette. What makes them special is defined only by the run codes in the RLE (§7).
  "Raw" indices 0..7 are drawn as ordinary palette colors.
- Blend masks (`0x47c400`): `rb, gb, bb` = popcount of the low 16 bits of the masks.
  `H = ((2^rb−1)/2 << (bb+gb)) | ((2^gb−1)/2 << bb) | (2^bb−1)/2`, `Q` is the same with `/4`. For 565 `H = 0x7BEF`, `Q = 0x39E7`;
  for 555 `H = 0x3DEF`, `Q = 0x1CE7`.
  - `HALF(d) = (d>>1) & H`;
  - `LIGHT(d) = ((d>>2) & Q) + ((d>>1) & H)` (≈ 3/4);
  - `BLEND(a,d) = ((a>>1) & H) + ((d>>1) & H)`.

  Everything is 16-bit. `AND r32, dword [0x695914]` is used, but only 16 bits are written to memory, so the high bytes (`0x695916/17`)
  do not affect the result.
- Fisher-Price `0x5232b0(this=pal888, a=-1, b=-1, sat=1.5, val=1.2)` **[asm]**. For i = 10..255 with `X = x*0x808080`:
  `0x5234c0(ECX=R, EDX=G, B, &h, &s, &v)`, then
  1. if `b >= 0`: `d = a-h; h += d*b`; when `|d| > 0.5`: `h = d > 0 ? (1-b)+h : h+b`, and if `h >= 1` → `h -= 1`;
  2. if `val >= 0`: `v = val <= 1 ? v*val : 1-(1-v)/val`;
  3. if `sat >= 0`: `s = sat <= 1 ? s*sat : (v > 0.75 && s < 0.25 ? (1-v)*s*sat*4 : 1-(1-s)/sat)`;
  4. `0x523620(ECX=&R, EDX=&G, h, s, v, &B)`, then `x = X / 0x808080` (unsigned division).

  x87 arithmetic with a store to float at every step, so the result depends on the FPU control word.

## 7. Decoders

### 7.1 Common clipping **[asm]** (`0x47c510`; the other functions use the same sequence, **[asm]**/**[decomp]**)
`f.W/f.H` = `+0x28/+0x2c` (full size), `L,T` = margins, `FW,FH` = `+0x30/+0x34`. All quantities are `i32`, comparisons are signed.
`vflip` exists only in `0x47dce0`/`0x47e7c0`; in the other functions assume `vflip = 0`.
```
if (mirror) sx = f.W - sx - sw;          if (vflip) sy = f.H - sy - sh;
if (dx < 0) { if (!mirror) sx -= dx; sw += dx; dx = 0; }
if (dy < 0) { if (!vflip)  sy -= dy; sh += dy; dy = 0; }
if (dx + sw > dW) { if (mirror) sx += sw - dW + dx; sw = dW - dx; }
if (dy + sh > dH) { if (vflip)  sy += sh - dH + dy; sh = dH - dy; }
if (sx < L)      { d = L - sx; if (!mirror) dx += d; sw -= d; sx = L; }
if (sy < T)      { d = T - sy; if (!vflip)  dy += d; sh -= d; sy = T; }
if (sx + sw > L + FW) { if (mirror) dx += sx + sw - (L+FW); sw = L + FW - sx; }
if (sy + sh > T + FH) { if (vflip)  dy += sy + sh - (T+FH); sh = T + FH - sy; }
x0 = sx - L; y0 = sy - T;  if (sw <= 0 || sh <= 0) return;
```
Geometrically: the frame, mirrored relative to the **full** width `f.W` (and the height `f.H` with vflip), is drawn so that the point `(sx,sy)`
lands at `(dx,dy)`. What gets drawn is the intersection of the source, the destination and the non-empty rectangle of the frame.
Destination: row `r` (0..sh−1) goes to `dy+r` (with vflip — to `dy+sh−1−r`). Without mirror, pixels are written left to right starting at `dx`.
With mirror, the pointer is placed at `dx+sw`, and writing proceeds right to left with pre-decrement. Source: row `y0+r`, starting at column `x0`.

### Segment walk (common to formats 1/2/3) **[asm]**
```
acc = (format 3) ? (x0 & ~31) : 0;   (code, len) = seg();
while (acc + len <= x0) { acc += len; if (code == RAW) p += len; (code, len) = seg(); }   // unsigned
len -= x0 - acc;  if (code == RAW) p += x0 - acc;
rem = sw;
for (;;) { n = min(len, rem);  EMIT(code, n);   // RAW: n indices from p, p += n
           rem -= n; if (rem == 0) break;  (code, len) = seg(); }
```
- Format 1: `seg() = {p[0], p[1]+1}, p += 2`, RAW = `byte [0x695916]` (via a static variable), the row start is
  `rawData + u32 rowOff[y]`.
- Formats 2/3: `seg() = {p[0]>>5, (p[0]&31)+1}, p += 1`, RAW = 7. The row start in format 2 is `rawData + u16 rowOff[y]`.
  In format 3 it is `rawData + u16 blockOff[y*(FW>>5) + (x0>>5)]` (`FW>>5` unsigned).
- The end of the row data is not checked: a row ends only when `sw` pixels have been accumulated.

### 7.2–7.6 What `EMIT` does: `pal[i]` = `u16` from `pal565+0x1C`, `d` is the destination pixel
| Function | Formats it draws itself | RAW (index i) | Run with code c |
|---|---|---|---|
| `0x47c510` DrawToPcx16 | 1 | `d = pal[i]` | `skipRuns == 0`: `d = pal[c]` (any c ≠ RAW); otherwise skipped |
| `0x47c980` DrawSpecial | 1 (and everything when `half ≠ 0`) | `half ? BLEND(pal[i], d) : pal[i]` | `color == 0`: c∈{1,7} → `LIGHT`, c∈{4,6} → `HALF`; `color ≠ 0`: c=1 → `LIGHT`, c=4 → `HALF`, c∈{5,6,7} → `d = color`; other codes are skipped |
| `0x47ef00` DrawTransparent (`transparent ≠ 0`) | 1 | `BLEND(pal[i], d)` | skipped |
| `0x47dce0` Draw02 | 0, 2 | `d = pal[i]` (format 0: **all** pixels, no transparency) | skipped |
| `0x47e7c0` Shadow2 | everything except 0 (as format 2) | skipped (p += n) | c∈{1,2} → `LIGHT`, c∈{3,4} → `HALF` |
| `0x47d040` Draw3 | 3 | `d = pal[i]` | c=5 and `color ≠ 0` → `d = color` |
| `0x47d490` Draw3Half | 3 (does not check the type) | `BLEND(pal[i], d)` | c=5 and `color ≠ 0` → `BLEND(color, d)` |
| `0x47d8d0` Shadow3 | 3 (does not check the type) | skipped (p += n) | c=1 → `LIGHT`, c=4 → `HALF` |

The jump tables `0x47cfcc`/`0x47cfe8` (without mirror) and `0x47d004`/`0x47d020` (mirror) of `0x47c980`, as well as `0x47eec0..0x47eef0`
of `0x47e7c0`, were read from the exe **[asm]**. Format 0 is copied with a Duff's device, 8 pixels at a time; the source is
`rawData + x0 + width2*(y0+r)` **[decomp]**.

### Redirection by `compressionType` (before clipping) **[asm]**
| Entry | comp 0 / 2 | comp 1 | comp 3 |
|---|---|---|---|
| `0x47c510` | `0x47dce0(…, mirror, vflip=0)` | itself | `0x47d040(…, mirror, color=0)` |
| `0x47c980` (`half == 0`) | `0x47dce0(…, mirror, 0)` | itself | `0x47d040(…, mirror, color)` |
| `0x47c980` (`half ≠ 0`) | **itself, as format 1** | itself | **itself, as format 1** |
| `0x47ef00` (`transparent == 0`) | `0x47c510(…, mirror, skipRuns=1)` | | |
| `0x47ef00` (`transparent ≠ 0`) | `0x47dce0(…, mirror, 0)` — **without transparency** | itself | `0x47d490(…, color=0, mirror)` |
| `0x47dce0` | itself | **`0x47c510(srcW, sy, srcW, sh, …, mirror, skipRuns=1)`** — vflip is lost | `0x47d040(…, mirror, 0)` |
| `0x47d040` | `0x47dce0(…, mirror, 0)` | **`0x47c980(srcW, sy, srcW, sh, …, mirror, color, 0)`** | itself |
| `0x47e7c0` | draws nothing | as format 2 (garbage) | as format 2 (garbage) |

### 7.6 The `srcX := srcW` bug **[asm]**
In `0x47dce0` (addresses `0x47dd1c..0x47dd21`) and `0x47d040` (`0x47d07d..0x47d086`), with `comp == 1`, `PUSH [ebp+0x10]` (srcW)
is pushed onto the stack twice — in place of `srcW` and in place of `srcX`. The original `srcX` (`[ebp+8]`) is lost.
With a normal call (`srcX = 0`, `srcW = f.W`, `left ≥ 0`), after clipping `sw ≤ 0`, and nothing is drawn — both with and without mirror.
With a partial `src`, the wrong area is drawn. Reproduce verbatim.

## 8. Quirks and UB
1. **Frame cache by name** (12 characters, `_strcmpi`, the type is not checked) **[asm]**+**[lod]**: pairs with different contents —
   `ADcfra/ADCFRA0`, `C01SPF/C01SPF0`, `C01SPW/C01SPW0`, `C03…C07SPW/…0`, `C13SPF/C13SPF0`, `C16SPE/C16SPE0`,
   `C01SPE0/C12SPE0`, `C03SPA1/c11spa1`, `C15SPE3/C15SPE9/C15SPE11`, `ILCK42/ilckb`, `IMRL42/imrlb`,
   `SCNRLOSS/SCNRVICT/ScnrVL`, `TPMrkB/TPMrkBu6` (128 names). While the first DEF holds a reference, the second one gets its frames
   (with its fields and data).
   In addition, 9 frame names coincide with LOD file names: `tbrhou1.pcx`, `tpmrk{abs,ass,crs,pts,res}.pcx`, `univ{gold,gren,red}.pcx`.
   If such a PCX is loaded via `H3LoadedPcx::Load` (the same cache), the DEF will get the PCX object instead of the frame — and vice versa.
   Not verified at runtime **[assumed]**.
2. On a cache hit, `ref++` is executed before the NULL check, and for a frame — before `goto create`. If `malloc(0x48)` fails — a NULL dereference.
3. A frame with `size == 0`: the ctor copies `w*h` bytes from a `malloc(0)` block — a read past the block (does not occur in the data).
4. Frame data is copied without bounds checking. In `SGTWMTA.def` (frame `SgTwMt00.pcx`) and `SGTWMTB.def` (`SgTwMt11.pcx`)
   the header is of the old 16-byte kind. Therefore `w=1280, h=1284, left=1288, top=1292` is read (actually this is the start of the row
   table), and the copy runs 16 bytes past the end of the file buffer. The margins lie outside the full 320×320 frame, so drawing
   with a normal src outputs nothing **[lod]**+**[asm]**.
5. The group `id` is not checked (`groups[id]` is written past the end of the array when `id >= groupsCount`). A repeated `id` leaks the old group.
   If the group is full, `AddFrameToGroup` silently returns 0, while the frame's reference count has already been incremented.
6. Types outside the list (0x41, 0x48 and others): `groupsCount = 0`, `groups = NULL`, `activeGroups` is not initialized. On the first group,
   `AddDefGroup` writes through NULL. The "short" format branch takes `comp` from the uninitialized stack. On destruction — `free(garbage)`.
7. Groups missing from the file remain `NULL`. The wrappers (`groups[g]->frames[i]`) do not check this.
8. The decoders do not validate the RLE: a corrupted row means a read past `rawData`. Format 3 requires a width that is a multiple of 32
   and contiguous blocks.
9. `0x47c980` with `half ≠ 0` and `0x47e7c0` treat frames of other formats as format 1/2. `0x47d490`/`0x47d8d0` do not check the type.
   In normal play `half` is always 0 (both callers pass 0) **[asm]**.
10. `0x47ef00` with `transparent ≠ 0` draws formats 0/2 opaquely.
11. If `Load` does not find the resource: `MessageBoxA` (`0x559eb0`), a repeated search, a second message box, then `NULL`.
    If `malloc` for the DEF returned NULL — `NULL` with `buf` leaked.

## 9. Pure functions and the diff test

Image preparation (before any drawing):
1. `0x47c200()` (or `byte [0x695916] = 0xFF`) — **strictly before the first call** to `0x47c510/0x47c980/0x47ef00`. Their static
   variables are the bytes `0x69590c`, `0x695925`, `0x695926`; the initialization flags are bit 0 in `0x695927`, `0x695924`, `0x695917`.
   These flags can be reset for re-initialization.
2. `0x55ae50(ECX=0xF800, EDX=0x07E0, push 0x001F)` — bit widths, shifts and the `H/Q` masks. To test 555 — `0x7C00/0x03E0/0x001F`.

| Function | Call | Object | Result | Release |
|---|---|---|---|---|
| `0x47c300` / `0x47c250` | thiscall | 0x48 (`0x616532(0x48)` or own buffer) | `this`; `rawData` — `0x616532` | `0x47c220(this,1)` or `0x47c3d0` + own free; `rawData` — via `0x60a190` |
| `0x47b8c0`, `0x47ba90`, `0x47bb00`, `0x47b7e0`, `0x47b840` | thiscall | DEF 0x38 (`0x616532`) | DEF fields | `0x47b890(this,1)`; frames separately |
| `0x5231b0`, `0x522a00`, `0x522c10`, `0x523230` | thiscall | 0x31C / 0x21C | `this` | `vptr[0](this,1)` or own buffer |
| all decoders of §7, wrappers of §1 | thiscall | frame/DEF + own u16 buffer | destination buffer | — |
| `0x47c400`, `0x55ae50`, `0x47c170` | fastcall | — | global variables / EAX | — |
| `0x5232b0` | thiscall + 4 float | Pal888 | in place | — (depends on the FPU CW) |

**Not pure:** `0x55c7a0` Load, `0x55d190`/`0x55d0e0` (they need the resource manager `0x69d590` from `_cinit` and the LOD tables).
They can be run only after manual initialization (as in `pcx.md` §8), or the same object can be assembled from pure parts
per §4.1 and compared with our parsing. The decoders need neither the vptr nor the cache: a frame can be assembled manually by filling the fields `+0x24..+0x44`.

Recommendations:
1. **Indices via a marker palette:** `color[i] = 0x4000 | i` (all values distinct), the destination is pre-filled with `0xFFFF`. Then
   - format 1: `0x47c510` with `skipRuns = 0` gives the indices and the run codes, with `skipRuns = 1` — the transparency mask;
   - formats 0/2: `0x47dce0`;
   - format 3: `0x47d040` with `color = 0` (RAW only) and `color = 0xFFFE` (positions of code 5).
   Shadow codes are obtained with the functions `0x47e7c0`/`0x47d8d0`/`0x47c980` on a `0xFFFF` destination: `HALF → 0x7BEF`, `LIGHT → 0xB5D6` (565).
2. Our implementation is best built the same way: "row decoder → (code, n, ptr)" plus separate EMIT policies from the table in §7.2–7.6.
   Compare with the original on a 16-bit buffer with a **guard border** around it (checking that nothing is written outside the rectangle).
3. A matrix for all 34,323 frames of H3sprite.lod: random `src` (including negative and past the edge), `dst` at the edges of a small
   buffer, `mirror`/`vflip`, all flags, `color ∈ {0, x}`, odd pitch. Separately — the redirection branches (§7.5–7.6, with the
   `srcX := srcW` bug).
4. Load: check our parsing of all 2565 DEFs against the object fields of §3 (type, sizes, groups, frame order, `rawData`, palettes).
   The cache semantics (§8.1) — with a separate test on the pairs from §8.1.
5. Palettes: `0x522a00` with explicit bits/shift, exhaustively (the channels are independent); Fisher-Price — with the same FPU CW as in the game **[assumed: the game does not change the CW]**.
6. Allocate and free the image's memory only with `0x616532`/`0x60a190` (the image has its own CRT heap).

## 10. HD / SoD_SP patches (ENG addresses from patchmap → RUS)
The function code is identical in ENG and RUS, so RUS = RUS_start + (ENG − ENG_start).

| Function | RUS | Patches (offset from the start, module, #) |
|---|---|---|
| `H3LoadedDef::Load` | `0x55c7a0` | +0 HiHook HD.SoD #353 (the whole function); +0x66 (`0x55c806`, before the LOD search) LoHook HD.SoD #374 and HD+ #1870; +0xe4 / +0x163 (`0x55c884`/`0x55c903` = `CALL 0x559eb0`, the "not found" message) HiHook HD.SoD #354/#355; H3.LodTable #2398–2401, #2422–2425, #2429, #2430 (LOD table addresses) |
| DEF wrappers `0x47bc90`, `0x47bd00`, `0x47bd60`, `0x47bdb0`, `0x47be00`, `0x47be50`, `0x47bea0`, `0x47bef0`, `0x47bf90`, `0x47c020`, `0x47c070`, `0x47c0c0` | | +0 HiHook HD.SoD #356–#367 (in order; `0x47bf40` has no patch) |
| `DrawTransparent` | `0x47c110` | +0 HiHook HD.SoD #1333, #368 |
| `H3DefFrame::DrawToPcx16` | `0x47c510` | +0 HiHook HD.True32 #2080, HD.SoD #2081, #2082 |
| `DrawSpecial` | `0x47c980` | +0 HiHook HD.True32 #2083 |
| `Draw3` | `0x47d040` | +0 HiHook HD.True32 #2084, HD.SoD #2085; **+0x44 (`0x47d084`) LoHook SoD_SP #2489** — the bug site of §7.6 |
| `Draw3Half` | `0x47d490` | +0 HiHook HD.True32 #2086, HD.SoD #2087 |
| `Shadow3` / `Draw02` / `Shadow2` / `DrawTransparent` (frame) | `0x47d8d0` / `0x47dce0` / `0x47e7c0` / `0x47ef00` | +0 HiHook HD.True32 #2088 / #2089 / #2090 / #2091; **`0x47dce0`+0x3f (`0x47dd1f`) LoHook SoD_SP #2490** — the bug site of §7.6 |
| Palettes `0x522980`, `0x5229d0`, `0x522a00`, `0x522b40`, `0x522c10` | | HiHook HD.True32 #1914, #1919, #1915, #1917, #1918 |
| `SetPixelFormat` | `0x55ae50` | HiHook HD.True32 #2047 |

Without patches: `Init`, `AddDefGroup`, `AddFrameToGroup`, `DefGroup`, both frame ctors (ENG `0x47bbd0`/`0x47bc80`), the destructors,
`vDeref`, `0x5231b0`, `0x523230`, Fisher-Price, `0x47c400`.

Conclusions **[assumed; HD/SoD_SP code not studied]**:
- HD.True32 (the reference install has `HD.BPP = 32`, see pcx.md) replaces all the decoders and the palette construction. The 16-bit arithmetic
  (565, `HALF/LIGHT/BLEND`) most likely does not reach the screen in the final game. The pixel selection semantics (which codes mean what)
  must match, while the 32-bit blend formulas need to be captured from HD separately.
- HD.SoD intercepts Load entirely (probably for the sake of resources from `_HD3_Data\Packs`) and all the DEF drawing wrappers.
- SoD_SP apparently fixes the `srcX := srcW` bug. For "1-to-1 with HD+SoD_SP" these two branches will have to be taken from SoD_SP.
