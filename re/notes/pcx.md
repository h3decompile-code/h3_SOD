# PCX loading in Heroes3.exe (RUS SoD 3.2)

Date: 2026-10-16. All addresses are RUS `Original\Heroes3.exe` unless stated otherwise.
Sources: a copy of the Ghidra database (decompilation and instruction dump), raw exe bytes, parsing of `Original\Data\H3bitmap.lod`.
Tags: **[asm]** — verified against the instructions; **[decomp]** — from Ghidra pseudocode without line-by-line checking;
**[lod]** — verified on the game data; **[assumed]** — an assumption.

## 0. Important first: HD patch addresses are ENG addresses

The addresses in `re\patchmap\hd_sodsp_patches.csv` (= `Original\patcher_x86 dump.txt`) refer to the **ENG build**, not to RUS:
- of the 796 unique HiHook addresses, 332 sit exactly at ENG function entries and only 26 at RUS function entries.
  All 26 are places where the RUS and ENG addresses coincide. There is not a single HiHook at an entry that exists only in RUS;
- examples: HiHook#372 `0x55aa10` is the entry of ENG `H3LoadedPcx::Load`, while in RUS this address is the middle of an instruction.
  `H3.LodTable` Patch#2447 `0x55afa6` hits the operand `0x69e57c` in ENG, and the opcode `A1` in RUS;
- `Original\_HD3_Data\Heroes3.exe` (2,826,240 bytes, sha256 `60f0df04…`) is ENG SoD 3.2. It differs from
  `Reference\SoD32_ENG_HD\Heroes3_ENG_HD.exe` by 18 bytes (file offsets `0x95590…0x955bf`, `0xeeef9`, `0xf09df`, `0x25c6dd`).

Conclusion **[assumed, but with strong evidence]**: with HD Mod, the ENG exe from `_HD3_Data` is launched, and the RUS `Heroes3.exe` is not executed.
This affects the original premise of the project ("reference = RUS exe + HD"). Below, the HD patches are matched to ENG functions
and converted to RUS via `re\match\eng_rus_map.csv` (§7). In the installed HD settings `"HD.BPP" = 32`, i.e. the HD.True32 mode is enabled.

## 1. File formats

| Resource | LOD type | Layout (little-endian) |
|---|---|---|
| PCX, 8-bit | 0x10 | `u32 size; u32 width; u32 height; u8 pix[size]; u8 pal[256][3]` (R,G,B) |
| PCX, 24-bit | 0x11 | `u32 size; u32 width; u32 height; u8 pix[size]`, pixel = **B,G,R**, no palette |
| PAL | 0x60 | RIFF PAL: 0x18 header bytes (skipped without checking), then `256 × {R,G,B,flags}` |

- Rows go top to bottom; there is no flip. Row stride: 8-bit — `width` (**no alignment to 4**), 24-bit — `3*width`, 16-bit — `2*width`. **[asm]**
- The pixel byte order in a 24-bit file is B,G,R. This follows from the masks in `0x44f410` (byte0→mask B, byte2→mask R) and from the fact
  that the masks in `0x55ae50` come from `DDPIXELFORMAT` in R,G,B order (`0x601ce0`: `GetPixelFormat`, `+0x10/+0x14/+0x18`). **[asm]**
- H3bitmap.lod **[lod]**: 4651 PCX of type 0x10, all with `size == w*h` and length = `12+size+768`; 2987 of them have a width that is not a multiple of 4.
  158 PCX of type 0x11, all with `size == 3*w*h` and length = `12+size`. There are no other PCX. `default.pcx` exists (32×32, 8-bit);
  `dfault24.pcx` and `default.pal` are **not** in the LOD. `game.pal`: 1168 bytes (0x18 + 0x400 + 120 extra bytes, which are not read).
- **The loader does not detect the format.** The bit depth is chosen by the calling code: `H3LoadedPcx::Load` always reads the file as 8-bit,
  `H3LoadedPcx16::Load` as 24-bit. The LOD entry type and `size` relative to `w*h` are not checked. **[asm]**

## 2. Functions

Conventions: `this`/the first argument in ECX; "stack: N" is the number of arguments on the stack (`RET 4N`).

| Address | Name (ours) | Convention | Arguments | Purpose |
|---|---|---|---|---|
| `0x55af40` | `H3LoadedPcx::Load` | ECX, stack 0 (`RET`) | ECX=name | cache → LOD → 8-bit PCX, `AddItem`, ref=1 |
| `0x55b4b0` | `H3LoadedPcx16::Load` | ECX, stack 0 | ECX=name | cache → `0x55b250` → `AddItem`, ref=1 |
| `0x55b250` | `LoadPcx16FromLod` | ECX, stack 0 | ECX=name | 24-bit PCX → temporary Pcx24 → new Pcx16 (no cache) |
| `0x55b870` | `H3Palette565::Load` | ECX, stack 0 | ECX=name | cache → `0x55b640` → `AddItem` |
| `0x55b640` | `LoadPalette565FromLod` | ECX, stack 0 | ECX=name | `.pal` → Pal888 → `H3Palette565` (type 0x60); fallback file `default.pal` |
| `0x55b540` | `Palette565FromStream` | fastcall | ECX=name, EDX=stream (vtbl[1]=read) | the same, but from an already found stream |
| `0x55b900` | `LoadPalette888FromLod` | ECX, stack 0 | ECX=name | `.pal` → unnamed `H3Palette888` |
| `0x55bc70` / `0x55c050` / `0x55c4b0` | FNT / binary resource / WAV loaders | ECX=name | | neighbors, not related to PCX |
| `0x44fc00` | `H3LoadedPcx::H3LoadedPcx` | thiscall, stack 6 (`RET 0x18`) | name, w, h, data, `const H3BasePalette565*`, dataSize | 8-bit PCX constructor |
| `0x44fcd0` | `~H3LoadedPcx` | thiscall | — | frees `buffer` |
| `0x44fbd0` | `H3LoadedPcx::vDestroy` (slot 0) | thiscall, stack 1 | flags | destructor; `flags&1` → `operator delete` |
| `0x450000` | `H3LoadedPcx::SetPalette888` | thiscall, stack 1 | `const H3Palette888*` | copies 0x300 bytes of colors to `+0x26c` (`0x523260`) |
| `0x44ffe0` | `H3LoadedPcx::SetPalette565` | thiscall, stack 1 | `const u16[256]` | copies 0x200 bytes to `+0x50` |
| `0x450020` | `H3LoadedPcx::RebuildPalette565` | thiscall, stack 0 | — | `+0x50` ← `0x522b40(+0x250)` (by masks) |
| `0x44fe10` | `Pcx8::DrawTo16` (core) | thiscall, stack 11 | srcX, srcY, w, h, `u16* dst`, dstX, dstY, dstW, dstH, dstPitch, `u8 skip0` | 8 → 16 bits via `+0x50` |
| `0x44ff50` | `H3LoadedPcx::DrawToPcx16` | thiscall, stack 8 | srcX, srcY, w, h, `H3LoadedPcx16*`, dstX, dstY, skip0 | wrapper over `0x44fe10` |
| `0x44f2f0` | `H3LoadedPcx24::Construct` | thiscall, stack 5 (`RET 0x14`) | name, w, h, data, dataSize | 24-bit PCX constructor |
| `0x44f3a0` / `0x44f2c0` | `~H3LoadedPcx24` / `vDestroy` | thiscall / stack 1 | | |
| `0x44f410` | `H3LoadedPcx24::DrawToPcx16` | thiscall, stack 10 (`RET 0x28`) | srcX, srcY, w, h, `u16* dst`, dstX, dstY, dstW, dstH, dstPitch | 24 → 16 bits by masks |
| `0x44f3d0` | wrapper | thiscall, stack 7 (`RET 0x1c`) | srcX, srcY, w, h, `H3LoadedPcx16*`, dstX, dstY | |
| `0x44e5f0` | `H3LoadedPcx16::Construct` | thiscall, stack 3 (`RET 0xc`) | name, w, h | named Pcx16, type 0x12 |
| `0x44e510` | `H3LoadedPcx16::H3LoadedPcx16` | thiscall, stack 2 (`RET 8`) | w, h | unnamed Pcx16 (type 0, ref −1) |
| `0x44e6a0` / `0x44e5c0` | `~H3LoadedPcx16` / `vDestroy` | thiscall / stack 1 | | |
| `0x558b80` | `H3ResourceItem::InitiateResource` | thiscall, stack 2 | name\|NULL, type | resource header |
| `0x522a00` | `H3BasePalette565::InitiateFromPalette888` | thiscall, stack 7 (`RET 0x1c`) | `pal888*`, rBits, rShift, gBits, gShift, bBits, bShift | 888 → 16 bits (bits and shifts) |
| `0x522aa0` | `H3Palette565(name, pal888, …)` | thiscall, stack 8 (`RET 0x20`) | name, `pal888*`, the same 6 | the same + name, type 0x60 |
| `0x522b40` | `H3Palette565(pal888)` | thiscall, stack 1 | `pal888*` | 888 → 16 bits by the masks `0x69bcd4/0x69bcd0/0x69bcd8` |
| `0x522c10` | `H3Palette565::CopyPalette` | thiscall, stack 1 | `src*` | header + copy of 0x200 bytes from `src+0x1c` |
| `0x522980` / `0x523160` | `Palette565/888::Initiate` | thiscall, stack 0 | | header only (name=NULL) |
| `0x5231e0` | `H3Palette888(const u8 quads[256][4])` | thiscall, stack 1 | | takes bytes 0,1,2 of each quad |
| `0x523230` | `H3Palette888::Init(src)` | thiscall, stack 1 | | header + copy of 0x300 bytes |
| `0x522c70` / `0x523290` | `~Palette565` / `~Palette888` | thiscall | | only write the vfptr |
| `0x5229a0` / `0x523180` | palette `vDestroy` | thiscall, stack 1 | flags | |
| `0x55ae50` | `SetPixelFormat` | fastcall, stack 1 | ECX=Rmask, EDX=Gmask, [esp+4]=Bmask | global masks, shifts and bit widths |
| `0x5232b0` | `Palette888::AdjustHSV` | thiscall, stack 4 (`RET 0x10`) | float hueTarget, hueMix, satK, valK | "Fisher-Price", colors 10..255 |
| `0x44f590` | `Pcx24::AdjustHSV` | thiscall, stack 8 (`RET 0x20`) | x, y, w, h, 4 float | the same over a rectangle of pixels |
| `0x4fae20` | `H3Lod::FindFileInLod` | thiscall, stack 1 | name | search, `fseek`, reset of the decompression buffer |
| `0x4faed0` | `H3Lod::Read` | thiscall, stack 2 (`RET 8`) | dst, n | reads the current entry (see §4.3) |
| `0x5599e0` | `ResError` | fastcall, stack 1 | ECX=function name, EDX=type, [esp+4]=resource name | `MessageBoxA` "ResourceManager…could not find…" |
| `0x616532` / `0x60a190` | `operator new` / `operator delete` | cdecl | | `_nh_malloc(n,1)` / `free` |

## 3. Object layout **[asm]**

`H3ResourceItem` (0x1C): `+0 vfptr`, `+4 char name[12]`, `+0x10 u8 nameEnd` (only the byte `+0x10` is written), `+0x14 type`, `+0x18 ref`.
`InitiateResource(name,type)`: `vfptr=0x63ffec`. If `name` is not NULL: `strncpy(+4,name,12)` (pads with zeros), `[+0x10]=0`, `type`, `ref=0`.
If `name == NULL`: `name[0]=0`, `type=0`, `ref=-1`; the bytes `+5..+0x13` are **not written**.

| `H3LoadedPcx` (0x56C, vfptr `0x63a9f4`, type 0x10) | |
|---|---|
| `+0x1c` bufSize | `dataSize ? dataSize : w*h` — the size of `buffer` |
| `+0x20` bufSizeUnk | `w*h` (IMUL, 32 bits) |
| `+0x24` width, `+0x28` height | from the header |
| `+0x2c` scanline | **= width** |
| `+0x30` buffer | `operator new(bufSize)` + a copy of `bufSize` bytes from data |
| `+0x34` palette565 | `H3Palette565` sub-object (vfptr `0x63f358`, name="", type 0, ref −1), colors `u16[256]` at `+0x50..+0x24f` |
| `+0x250` palette888 | `H3Palette888` sub-object (vfptr `0x63f364`, name="", type 0, ref −1), colors `{R,G,B}[256]` at `+0x26c..+0x56b` |

| `H3LoadedPcx16` (0x38, vfptr `0x63a9a8`, type 0x12) | `H3LoadedPcx24` (0x30, vfptr `0x63a9d4`, type 0x11) |
|---|---|
| `+0x1c` buffSize = `w*h*2` | `+0x1c` buffSize = `dataSize ? dataSize : w*h*3` |
| `+0x20` = `w*h*2` | `+0x20` = `w*h*3` |
| `+0x24` width, `+0x28` height | `+0x24` width, `+0x28` height |
| `+0x2c` scanline = `2*w` | `+0x2c` buffer (copy of data) |
| `+0x30` buffer (`u16`, contents not initialized) | |
| `+0x34 u8 keepBuffer` = 0 (`+0x35..0x37` are not written) | |

Vtable slot 2 (`vGetSize`): Pcx `0x44ffd0` = `bufSize+0x56c`, Pcx16 `0x44e7e0` = `buffSize+0x38`, Pcx24 `0x44f580` = `buffSize+0x30`,
Pal565 `0x522e70` = `0x21c`, Pal888 `0x5232a0` = `0x31c`. In the Ghidra database the first three functions have not been created. Slot 1 is `0x55d0e0`
(Dereference: `ref>0 → ref--`; when `ref==0` it removes the entry from the manager and calls `vDestroy(1)`).

## 4. Algorithms (close to the source)

### 4.1 `H3LoadedPcx::Load` `0x55af40` **[asm]**
```c
H3LoadedPcx* Load(const char* name /*ECX*/) {
    char key[13]; strncpy(key, name, 12); key[12] = 0;
    Node* it; ResMgr_Find(&g_resMgr /*0x69d590*/, &it, key);   // 0x55e2f0: lower_bound by _strcmpi, the key is the name only
    if (it != g_resMgr.head /*[0x69d594]*/) {
        H3ResourceItem* r = it->item;              // node+0x1c
        r->ref++;                                  // before checking r != NULL
        if (r) return (H3LoadedPcx*)r;             // the resource type is NOT checked
    }
    H3Lod* lod = FindInLods(name);                 // §4.2
    if (!lod) {
        ResError("GetBitmap816", 0x10, name);      // MessageBoxA
        lod = FindInLods("default.pcx");
        if (!lod) { ResError("GetBitmap816", 0x10, "default.pcx"); return NULL; }
    }
    struct { u32 size; i32 w, h; } hdr;            // not initialized
    Lod_Read(lod, &hdr, 12);                       // Lod_Read return codes are ignored everywhere
    u8* data = operator new(hdr.size);  bool own = data != NULL;
    Lod_Read(lod, data, hdr.size);                 // with data==NULL — a write through NULL
    H3Palette888 p888; Palette888_Initiate(&p888); // 0x523160
    Lod_Read(lod, p888.color, 0x300);
    if (g_fisherPrice /*u8 [0x69d620]*/) Palette888_AdjustHSV(&p888, -1.0f, -1.0f, 1.5f, 1.2f);
    H3BasePalette565 p565;
    InitiateFromPalette888(&p565, &p888, [0x69c8d0] rBits, [0x69d604] rShift, [0x69c8c4] gBits,
                           [0x69d600] gShift, [0x69d610] bBits, [0x69c8cc] bShift);
    H3LoadedPcx* p = operator new(0x56c);
    p = p ? H3LoadedPcx_ctor(p, name, hdr.w, hdr.h, data, &p565, hdr.size) : NULL;  // the name is the requested one, even if default.pcx was read
    if (p) SetPalette888(p, &p888);                // 0x450000
    ~p565; ~p888;                                  // vfptr only
    if (own) operator delete(data);
    if (p) { ResMgr_AddItem(&g_resMgr, {p->name[0..11]+'\0', p}); p->ref++; }   // 0x55db80; ref = 1
    return p;
}
```

### 4.2 LOD search (inlined into every loader) **[asm]**
```c
int  set  = **(int**)0x6982b4;                  // the pointer is written in 0x4ece90 (→ 0x67e574, which holds 2; 0x4ecf80 sets 3)
int  cnt  = *(int*) (0x69d5a8 + set*0x18);      // table 0x69d5a0 is filled in 0x559760 (4 entries of 3 pairs {count, list*} each)
int* list = *(int**)(0x69d5ac + set*0x18);
H3Lod* lod = (H3Lod*)(0x69c8dc + list[0]*0x190);
while (!FindFileInLod(lod, name)) {             // 0x4fae20
    list++; if (--cnt == 0) return NULL;        // with cnt==0: −1 → the loop runs past the list (UB)
    lod = (H3Lod*)(0x69c8dc + *list*0x190);
}
return lod;                                     // the "lod == NULL" check after the loop is unreachable
```

### 4.3 `H3Lod::Read` `0x4faed0` (thiscall lod, dst, n) **[asm]**
```c
if (!lod[+0x104]) return -1;  if (lod[+0x110] /*cur*/ == -1) return -1;
Entry e = ((Entry*)lod[+0x180])[cur];                         // 0x20 bytes: name[16], off, size, type, csize
if (e.csize) {
    if (!lod[+0x108]) {                                       // first Read after FindFileInLod
        lod[+0x108] = operator new(e.size); lod[+0x10c] = e.size; lod[+0x114] = 0;
        tmp = operator new(e.csize); fread(tmp, 1, e.csize, lod[+0]);
        destLen = e.size; uncompress(lod[+0x108], &destLen, tmp, e.csize);   // the result is ignored
        operator delete(tmp);
    }
    memcpy(dst, lod[+0x108] + lod[+0x114], n); lod[+0x114] += n; return 0;  // bounds are not checked
}
fread(dst, 1, n, lod[+0]); return 0;                           // if data runs short, the tail of dst is left untouched
```
On success, `FindFileInLod` does `fseek(off)`, `cur = idx`, `pos = 0`, and frees the decompression buffer; on failure it sets `cur = pos = -1`.

### 4.4 Constructor `0x44fc00` **[asm]**
```c
H3LoadedPcx* __thiscall ctor(this, const char* name, int w, int h, const u8* data, const H3BasePalette565* pal, u32 dataSize) {
    InitiateResource(this, name, 0x10);
    this->width = w; this->scanline = w; this->height = h;
    this->bufSizeUnk = w*h;
    Palette565_CopyPalette(&this->palette565, pal);   // header + copy of 0x200 bytes from pal+0x1c
    Palette888_Initiate(&this->palette888);           // the 888 colors are NOT filled (Load does that via 0x450000)
    this->vfptr = 0x63a9f4;
    u32 sz = dataSize ? dataSize : this->bufSizeUnk;
    this->bufSize = sz;
    this->buffer = operator new(sz);
    if (this->buffer) memcpy(this->buffer, data, sz);  // rep movsd + rep movsb
    return this;
}
```

### 4.5 `LoadPcx16FromLod` `0x55b250` and `H3LoadedPcx16::Load` `0x55b4b0` **[asm]**
```c
H3LoadedPcx16* LoadPcx16FromLod(const char* name /*ECX*/) {
    lod = FindInLods(name);
    if (!lod) { ResError("GetBitmap16", 0x12, name); lod = FindInLods("dfault24.pcx");
                if (!lod) { ResError("GetBitmap16", 0x12, "dfault24.pcx"); return NULL; } }
    Lod_Read(lod, &hdr, 12);
    u8* data = operator new(hdr.size); bool own = data != NULL; Lod_Read(lod, data, hdr.size);
    H3LoadedPcx24* p24 = operator new(0x30);
    p24 = p24 ? Pcx24_Construct(p24, name, hdr.w, hdr.h, data, hdr.size) : NULL;  bool own24 = p24 != NULL;
    if (g_fisherPrice) Pcx24_AdjustHSV(p24, 0, 0, p24->width, p24->height, -1.0f, -1.0f, 1.5f, 1.2f);  // p24 is not checked
    H3LoadedPcx16* p16 = operator new(0x38);
    p16 = p16 ? Pcx16_Construct(p16, name, p24->width, p24->height) : NULL;  // p24 is not checked
    Pcx24_DrawToPcx16(p24, 0, 0, p24->width, p24->height, p16->buffer, 0, 0, p16->width, p16->height, p16->scanline); // via 0x44f3d0; p16 is not checked
    if (own24 && p24) p24->vfptr->vDestroy(p24, 1);
    if (own) operator delete(data);
    return p16;                                     // ref = 0; Load (0x55b4b0) does AddItem and ref++ → 1
}
```
`0x55b4b0` is built the same way as the beginning and end of §4.1: the cache with `ref++`, a call to `0x55b250`, then `AddItem` and `ref++`.

### 4.6 The other constructors and the 24 → 16-bit conversion **[asm]**
```c
Pcx24_Construct(this, name, w, h, data, dataSize):        // 0x44f2f0
    InitiateResource(this, name, 0x11); width=w; height=h; [+0x20] = w*h*3; vfptr = 0x63a9d4;
    sz = dataSize ? dataSize : w*h*3; buffSize = sz; buffer = operator new(sz); if (buffer) memcpy(buffer, data, sz);
Pcx16_Construct(this, name, w, h):                        // 0x44e5f0
    InitiateResource(this, name, 0x12); t = w*h*2; [+0x20]=t; width=w; height=h; scanline=2*w; keepBuffer=0;
    vfptr = 0x63a9a8; buffSize = t; buffer = (w > 0 && h > 0) ? operator new(t) : NULL;
Pcx16_ctor(this, w, h):                                   // 0x44e510
    InitiateResource(this, NULL, 0); the same fields; if (w != 0 && h != 0) { buffer = new(t); keepBuffer = 0; }
    otherwise buffer = NULL, and keepBuffer is NOT written
Pcx24_DrawToPcx16(this, sx, sy, w, h, dst, dx, dy, dW, dH, pitch):   // 0x44f410
    if (dx < 0) { sx -= dx; w += dx; dx = 0; }   if (dy < 0) { sy -= dy; h += dy; dy = 0; }
    if (w + dx > dW) w = dW - dx;                if (h + dy > dH) h = dH - dy;
    if (w <= 0 || h <= 0) return;
    u8* d = (u8*)dst + dx*2 + dy*pitch;  const u8* s = buffer + (sy*width + sx)*3;
    for (h rows) { for (w pixels) { *(u16*)d = Mask(s[2],R) | Mask(s[0],B) | Mask(s[1],G); s += 3; d += 2; }
                    d = row start + pitch; s = row start + width*3; }
```
The source is not clipped by `sx`/`sy`: clipping is done only against the destination.

## 5. Color formulas **[asm]**

`SetPixelFormat` `0x55ae50` (called from `0x601ce0` with the R, G, B masks from the `DDPIXELFORMAT` of the primary surface):
- R/G/B masks → `[0x693dd8]/[0x693dd0]/[0x693dd4]`, `[0x69bcd4]/[0x69bcd0]/[0x69bcd8]`, `[0x69d608]/[0x69d60c]/[0x69c8c8]`;
- `shift` = the number of trailing zeros of the mask (0 if the mask is 0), `bits` = the bit length of `mask >> shift` (not popcount):
  R → `[0x69d604]`/`[0x69c8d0]`, G → `[0x69d600]`/`[0x69c8c4]`, B → `[0x69c8cc]`/`[0x69d610]`;
- first it calls `0x47c400` (a pure function, fastcall R, G, [B]). It computes the popcount of the low 16 bits of each mask and writes
  `u16 [0x695914]` and `[0x69591a]`: the "half" and "quarter" masks of the channel maxima for an R:G:B layout with B in the low bits **[decomp]**.
- Without a call to this function all the global variables are 0 (`.bss`), and all palettes and conversions yield 0.

**Variant A — bit widths and shifts** (`0x522a00`, `0x522aa0`; for 8-bit PCX):
```
c16 = (u16)( (SHR8(R, 8-rBits) << rShift) | (SHR8(G, 8-gBits) << gShift) | (SHR8(B, 8-bBits) << bShift) )
```
`SHR8(x,k)` is the byte `SHR r8,cl`, where `cl = (u8)(8-bits)`, and the CPU takes `cl & 31`. If `bits == 0` or `bits >= 9`, the result is 0.
The left shift is 32-bit (`& 31`); the low 16 bits are kept. Garbage in the high words of the registers does not affect the result.
Byte order of the 888 palette: byte0 = R, byte1 = G, byte2 = B.

**Variant B — masks** (`0x522b40` — palette; `0x44f410` — 24-bit pixels):
```
k = (m << 1) & ~m;   ch16 = ((u32)c * k >> 8) & m;   c16 = (u16)(chR | chG | chB)
```
For contiguous masks no wider than 8 bits, both variants agree. For 565 (`F800/07E0/001F`):
`c16 = (R>>3)<<11 | (G>>2)<<5 | (B>>3)`. For 555 (`7C00/03E0/001F`): `(R>>3)<<10 | (G>>3)<<5 | (B>>3)`.
**There is no rounding, only truncation of the low bits.** The `u16` is stored little-endian.

**Fisher-Price** (`0x5232b0`, `0x44f590`; the flag `u8 [0x69d620]` is toggled by the `nwcphisherprice` cheat, stored as ROT13 `"ajpcuvfurecevpr"` in `0x402450`) **[decomp]**:
- palette: colors **10..255** (246 of them, `this+0x3b`), indices 0..9 are left untouched. Pcx24 — the whole rectangle;
- channel `c' = c * 0x808080` (u32). RGB→HSV (`0x5234c0`): `V = max/2^31`, `S = max ? (max-min)/max : 0`, H by sectors `/6 + {0, 1/3, 2/3}`, when H<0, 1 is added;
- `hueMix = -1` → the hue does not change. `valK = 1.2`: `V = 1-(1-V)/1.2`. `satK = 1.5`: if `V <= 0.75 || S >= 0.25`, then `S = 1-(1-S)/1.5`, otherwise `S = (1-V)*S*1.5*4`;
- HSV→RGB (`0x523620`): `fmod` from the CRT **[assumed]**, the sector via `_ftol`, rounding with the `x + 6755399441055744.0` trick
  (depends on the FPU rounding mode), then `byte = val / 0x808080` (integer division).
- Quirk **[asm]**: turning the cheat off (`0x55a300`) for cached 8-bit PCX only rebuilds the 565 from the already
  modified 888 (`0x450020`) and does not restore the colors. Turning it on again (`0x55a680`) applies the correction to the 888 once more.

## 6. Quirks and UB

1. The cache (`0x69d590`, the key is the first 12 characters of the name, `_strcmpi`) **does not take the type into account**: `H3LoadedPcx::Load("x.pcx")` after
   `H3LoadedPcx16::Load("x.pcx")` will return the Pcx16 object as `H3LoadedPcx*`. Names longer than 12 characters match on their first 12. **[asm]**
2. On a miss, a `MessageBoxA` is shown, then `default.pcx`/`dfault24.pcx` is loaded, but the object gets the **requested** name
   and goes into the cache under it. `dfault24.pcx` is not in the LOD, so a 24-bit miss returns NULL after two message boxes. **[asm]**
3. The `size` from the header is not checked against `w*h`:
   - the 8-bit loader on a 24-bit file will read the "palette" past the end of the entry (for a compressed entry — a read past the decompression buffer);
   - the 24-bit loader on an 8-bit file: `buffSize = w*h`, while `0x44f410` reads `3*w*h` — a heap overrun. **[asm]**
4. `size == 0`: `operator new(0)`, then the constructors copy `w*h` (`3*w*h`) bytes from this block — a read past the block. **[asm]**
5. `w*h`, `w*h*2`, `w*h*3` are computed in 32 bits without an overflow check. With negative `w`/`h`: Pcx16 `Construct` does not allocate the buffer
   (`>0`), while the ctor `0x44e510` allocates it if both are non-zero (for example, `w=h=-1` → 2 bytes). **[asm]**
6. `operator new` failures: in `0x55b250`, `p24` and `p16` are subsequently used without a check; in Load, `data == NULL` → `Lod_Read` writes through NULL. **[asm]**
7. `fread`/`uncompress` errors are not checked; the header on the stack is not initialized. **[asm]**
8. In the 8-bit object, the bytes `name[1..15]` of the palette sub-objects (`+0x39..+0x47`, `+0x255..+0x263`) are not written.
   The 888 colors are filled only by Load, not by the constructor. **[asm]**
9. Cache hit: `ref++` is executed before the pointer is checked for NULL. **[asm]**
10. The ENG variant of `H3LoadedPcx::Load` (`0x55aa10`, the one that actually runs with HD): first `fopen(<[0x69e528]> + name, "rb")`.
    If the file exists, the object is built by the function `0x44f5a0` (ENG) with the global path `[0x69e52c]` and the pixel format parameters
    **[decomp]**. Most likely this is a BMP/DIB branch that does not exist in RUS (see findings) **[assumed]**. The LOD branch matches RUS **[decomp]**.

## 7. HD/SoD_SP patches (ENG addresses → RUS)

| ENG | RUS | Function | Patches |
|---|---|---|---|
| `0x55aa10` | `0x55af40` | `H3LoadedPcx::Load` | HiHook#372 HD.SoD at the entry; 10× Patch H3.LodTable (`+0x188…+0x25c`) |
| `0x55b1e0` | `0x55b4b0` | `H3LoadedPcx16::Load` | HiHook#373 HD.SoD at `CALL 0x55ae50` (`+0x4a`) |
| `0x55ae50` | `0x55b250` | Pcx16 loader from LOD | 10× Patch H3.LodTable |
| `0x55b5f0` | `0x55b870` | `H3Palette565::Load` | HiHook#1881 HD+ at the entry |
| `0x55b270` | (`0x55b640`) | `.pal` loader | 10× Patch H3.LodTable |
| `0x55b680` | `0x55b900` | Pal888 loader | 10× Patch H3.LodTable |
| `0x55a8f0` | `0x55ae50` | `SetPixelFormat` | HiHook#2047 HD.True32 |
| `0x44dc40` / `0x44dd20` | `0x44e510` / `0x44e5f0` | Pcx16 ctor / Construct | HiHook#2068 / #2069 HD.True32 |
| `0x44ece0` | `0x44f410` | Pcx24 → 16 | HiHook#2064 HD.True32 |
| `0x44f940` | `0x44fe10` | Pcx8 → 16 | HiHook#2065 HD.True32 |
| `0x44fb10` / `0x44fb50` | `0x44ffe0` / `0x450020` | SetPalette565 / Rebuild565 | HiHook#1911 / #1912 HD.True32 |
| `0x522b40`, `0x522bc0`, `0x522c60`, `0x522d00`, `0x522dd0`, `0x522e30` | `0x522980`, `0x522a00`, `0x522aa0`, `0x522b40`, `0x522c10`, `0x522c70` | Initiate, FromPalette888, named ctor, ctor by masks, Copy, ~ | HiHook#1914, #1915, #1916, #1917, #1918, #1920 HD.True32 |

Without patches: the constructors `0x44fc00` and Pcx24, `InitiateResource`, `FindFileInLod`/`Read`, the Pal888 functions, Fisher-Price.
H3.LodTable replaces the LOD table addresses (`0x69e578/0x69e57c/0x69d8ac` in ENG): an extended list of archives, the same logic **[assumed]**.
With `HD.BPP=32`, HD.True32 intercepts the entire 16-bit path. Judging by H3API (`palette32` in place of `color[254..255]` when `type == 0x61`),
in 32-bit mode the 565 arithmetic does not reach the screen **[assumed; HD code not studied]**. With a HiHook at the `Load` entry, HD's behavior
(for example, loading its own `*.p32` resources from `Data`) needs to be investigated separately.

## 8. Pure functions and the diff test

Pure (only the image's memory and CRT) **[asm]**:

| Function | Call | `this` | Result | Release |
|---|---|---|---|---|
| `0x558b80` InitiateResource | thiscall(this, name\|NULL, type) | any ≥0x1C | `this` | — |
| `0x44fc00` H3LoadedPcx ctor | thiscall(this, name, w, h, data, pal, dataSize) | 0x56C, `0x616532(0x56c)` | `this` | `0x44fbd0(this, 1)` |
| `0x450000`, `0x44ffe0`, `0x450020` | thiscall | H3LoadedPcx | palette fields | — |
| `0x44e5f0` / `0x44e510` Pcx16 | thiscall | 0x38 | `this` | `0x44e5c0(this, 1)` |
| `0x44f2f0` Pcx24 | thiscall | 0x30 | `this` | `0x44f2c0(this, 1)` |
| `0x44f410`, `0x44f3d0`, `0x44fe10`, `0x44ff50` | thiscall | object + own `u16` buffer | destination buffer | — |
| `0x522a00`, `0x522aa0`, `0x522b40`, `0x522c10`, `0x522980` | thiscall | 0x21C | `this` (`0x522a00` → EAX = this) | `0x5229a0(this, flags)` or simply own buffer |
| `0x523160`, `0x5231e0`, `0x523230`, `0x523260` | thiscall | 0x31C | `this` | `0x523180` |
| `0x55ae50` | fastcall(R, G, [B]) | — | global variables | — |
| `0x5232b0`, `0x44f590` | thiscall + float | Pal888 / Pcx24 | in place | — |
| `0x4fae20`, `0x4faed0` | thiscall(lod, …) | LOD object 0x190 after `H3Lod::Load 0x4fac50` | `dst` | — |

Conditionally pure: `0x55b250`, `0x55b640`, `0x55b900`. In the image you need to set `*(int**)0x6982b4 = &set`,
`[0x69d5a8+set*0x18] = 1`, `[0x69d5ac+set*0x18] = &k` and open a LOD at `0x69c8dc + k*0x190`. Do not test misses:
`0x5599e0` calls `MessageBoxA` (or intercept that import).
**Not pure:** `0x55af40`, `0x55b4b0`, `0x55b870` — they need the resource manager `0x69d590` (a `std::map` tree, head `[0x69d594]`,
nil `[0x69d624]`), which is created by `_cinit`. Their body (§4.1) is reproduced in the test harness by calls to the pure parts.

Recommendations:
1. First call `0x55ae50(0xF800, 0x07E0, 0x001F)` and compare the 12 global variables and `0x695914/0x69591a`.
   Then repeat for 555, zero, "ragged" and wide (>8 bits) masks.
2. The 888→16 conversion: `0x522a00` with explicit arguments (random palettes × `bits` 0..32 × `shift` 0..31) and `0x522b40` with masks
   in `0x69bcd0/4/8`. Compare the 0x200 bytes of colors and the header.
3. Constructors: allocate `this` as our own buffer filled with a pattern (for example, `0xA5`), and compare all bytes.
   Bytes that are not written must remain the pattern. Compare the vfptr as a class identifier, `buffer` by its contents and `bufSize`.
   Names: NULL, "", 11/12/13/16 characters. Sizes: 0, negative, overflowing; `dataSize = 0`.
   Provide the `data` block with slack, otherwise the original reads past its end.
4. Memory allocated with `0x616532` must be freed only via `0x60a190` or the image's `vDestroy`: the image has its own CRT heap.
5. 24→16 and 8→16: fill the destination buffer with a pattern; check clipping (`dx`/`dy` < 0, going past `dW`/`dH`), `skip0`, odd width.
   Allocate the source with slack, because there is no clipping by `sx`/`sy`.
6. Check the full Load path on all 4809 PCX from H3bitmap.lod: compare `w`, `h`, `bufSize`, the buffer, 888, 565 and the result of `0x55b250` (Pcx16).
7. Fisher-Price: set the same FPU control word (precision and rounding) in the test harness and in our implementation.
   The game does not change it explicitly **[assumed]**: check `_controlfp` after `_cinit`.
8. Do not forget ENG/HD (§0): if the game with HD is considered the reference, the reference code is ENG `0x55aa10` etc. together with the HD.True32 hooks.
