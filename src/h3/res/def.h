#pragma once
// DEF sprites (animations, map objects, interface). Spec: re\notes\def.md. Reference in Heroes3.exe (RUS; all
// functions match ENG byte for byte): H3LoadedDef::Load 0x55c7a0 (file parsing), Init 0x47b8c0, AddDefGroup 0x47ba90,
// AddFrameToGroup 0x47bb00, frame constructor 0x47c300, GroupsByType 0x47c170, blend masks 0x47c400 and eight
// 16-bit frame decoders (0x47c510, 0x47c980, 0x47ef00, 0x47dce0, 0x47e7c0, 0x47d040, 0x47d490, 0x47d8d0).
//
// File format: header {u32 type, width, height; i32 groupCount; u8 pal[256][3]} (0x310 bytes), then groups
// {u32 id, count, unk1, unk2; char names[count][13]; u32 offsets[count]}; the frame at offsets[j] is a header
// {u32 size, comp, fullW, fullH, w, h; i32 left, top} plus size bytes of data. Frame data compression:
//   0 - w*h indices; 1 - u32 rowOff[h], segments (code, len-1), code 0xFF - "raw" indices;
//   2 - u16 rowOff[h], segment byte (code = b>>5, len = (b&31)+1), code 7 - raw;
//   3 - u16 blockOff[h][w/32] (one per 32 pixels), segments as in format 2.
// The game has no separate unpacking into indices: each decoder writes 16-bit pixels via the palette directly.
//
// A DEF and its frames are resources of the shared cache (ResourceCache, key: 12 characters, case-insensitive): a frame
// with an already known key is taken from the cache even if it belongs to another DEF; the frame's reference count
// equals the number of slots referring to it.
//
// Differences from the original (only where the original has UB): parsing rejects files on which the original reads
// past the end of the buffer or writes outside arrays (except frame data: a missing tail is padded with zeros - that is
// how SGTWMTA/SGTWMTB.def are built); decoders stop a row if the RLE stream runs past the frame data; a resource of
// another class under a frame or DEF key (the original uses it as a frame/DEF) is not taken: the frame is created anew
// and owned by the DEF, and LoadDef (h3/res/loader.h) returns nullptr.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "h3/res/lodset.h"
#include "h3/res/pcx.h"
#include "h3/res/resources.h"

namespace h3::res {

// Code of a format 1 "raw" segment: byte [0x695916], written by the global initializer 0x47c200.
constexpr uint8_t kDefRawCode1 = 0xFF;

// 0x47c170: number of groups by DEF type. 0x42 -> 22, 0x44 -> 18, 0x49 -> 5, 0x40/0x43/0x45/0x46/0x47 -> 1, else 0.
int DefGroupsByType(uint32_t type);

// Blend masks 0x47c400 (u16 [0x695914] and [0x69591a]): from the number of ones in the low 16 bits of channel masks.
// HALF(d) = (d>>1) & half; LIGHT(d) = ((d>>2) & quarter) + ((d>>1) & half); BLEND(a,d) = ((a>>1) & half) + ((d>>1) & half).
struct BlendMasks {
    uint16_t half = 0, quarter = 0;
    static BlendMasks FromMasks(uint32_t r, uint32_t g, uint32_t b);
    static BlendMasks FromFormat(const PixelFormat& f) { return FromMasks(f.rMask, f.gMask, f.bMask); }
};

#pragma pack(push, 1)
struct DefFileHeader {
    uint32_t type;
    uint32_t width;
    uint32_t height;
    int32_t groupCount;
    uint8_t pal[256 * 3];
};
struct DefFrameHeader {
    uint32_t size;
    uint32_t comp;
    uint32_t fullW, fullH;
    uint32_t w, h;
    int32_t left, top;
};
#pragma pack(pop)
static_assert(sizeof(DefFileHeader) == 0x310, "DefFileHeader");
static_assert(sizeof(DefFrameHeader) == 0x20, "DefFrameHeader");

// H3DefFrame (0x48, resource type 0x40): fields as in constructor 0x47c300.
class DefFrame : public ResourceItem {
public:
    // 0x47c300. avail - how many bytes are actually present at data (the missing part is padded with zeros).
    DefFrame(const char* name, int32_t fullW, int32_t fullH, const uint8_t* data, size_t avail, uint32_t size, int32_t comp,
             int32_t w, int32_t h, int32_t left, int32_t top);

    uint32_t rawDataSize = 0;  // size ? size : w*h
    uint32_t dataSize = 0;     // w*h
    int32_t comp = 0;
    int32_t fullW = 0, fullH = 0;    // full frame size
    int32_t frameW = 0, frameH = 0;  // non-empty rectangle
    int32_t left = 0, top = 0;
    int32_t width2 = 0;              // format 0 row stride (= frameW)
    std::vector<uint8_t> data;       // rawData, rawDataSize bytes
    // Not a DEF frame: HD's picture put into a group (HD.UI.Ext.SpellScroll's "def.SpScrArt", h3/ui/hd_spell_scroll.h):
    // an H3LoadedPcx16 of type 0x12 (16-bit pixels, or HD.True32's 32-bit ones) of fullW x fullH, rows of bitmapPitch
    // bytes. CSpriteFrame::Draw's HiHook draws it as Bitmap16Bit::Draw with the key 3 (h3/ui/sprite.cpp). Empty: a
    // DEF frame.
    std::vector<uint8_t> bitmap;
    int32_t bitmapPitch = 0;
    bool bitmapDeep = false;
};

// DefGroup (0xC): capacity is count from the file; at most capacity frames (AddFrameToGroup silently drops the extras).
struct DefGroup {
    bool active = false;  // activeGroups[id]
    uint32_t capacity = 0;
    std::vector<DefFrame*> frames;  // non-owning: frames are owned by the cache (or by the DEF - ownFrames)
};

// H3LoadedDef (0x38, resource type is the type from the file header).
class Def : public ResourceItem {
public:
    // Init 0x47b8c0: DefGroupsByType(type) empty groups.
    Def(const char* name, uint32_t type, uint32_t width, uint32_t height);
    // vEraseFromResourceManager 0x55d190: ref--; at ref == 0 - Release of every slot of every active group,
    // then cache.Erase(this) (a DEF not found in the cache is not destroyed).
    void Release(ResourceCache& cache) override;

    uint32_t width = 0, height = 0;
    std::vector<DefGroup> groups;
    Palette888 pal888{};
    Palette16 pal16{};
    std::vector<std::unique_ptr<DefFrame>> ownFrames;  // frames outside the cache (no-cache parse, foreign resource)
};

// Checks that the decoders of the frame's format cannot run past the frame data for any source rectangle (the game has
// no such function): format 0 - w*h bytes; 1/2 - row offsets inside the data, each row yields exactly w pixels;
// 3 - w is a multiple of 32, segments do not cross block boundaries, block offsets match the sequential stream.
// False for SGTWMTA/SGTWMTB.def (old-style headers): their frames cannot be drawn either by the original or by us.
bool ValidateDefFrame(const DefFrame& f);

// Body of H3LoadedDef::Load (0x55c7a0) after reading the LOD entry: a DEF with ref = 0, not added to the cache. Frames:
//   cache != nullptr - as in Load: a cached frame gets AddRef, a new one is added to the cache and gets AddRef;
//   cache == nullptr - frames with the same key within the DEF are one object (the first), owned by the DEF; AddRef
//   per slot likewise.
// 16-bit palette: PaletteFromBits by format, after the Fisher-Price adjustment of the 888 palette when hsv is given. nullptr - corrupt file (cache untouched).
struct HsvAdjust;
std::unique_ptr<Def> ParseDef(const uint8_t* data, size_t len, const char* name, const PixelFormat& fmt,
                              ResourceCache* cache = nullptr, const HsvAdjust* hsv = nullptr);

// The loader with the cache (H3LoadedDef::Load) is LoadDef in h3/res/loader.h.

// Common drawing arguments: the source rectangle in full-frame coordinates and the destination - pixels
// dW x dH, row stride pitch bytes (may be odd), the point (dx, dy) corresponds to (sx, sy).
struct DefBlit {
    int32_t sx = 0, sy = 0, sw = 0, sh = 0;
    uint8_t* dst = nullptr;
    int32_t dx = 0, dy = 0, dW = 0, dH = 0, pitch = 0;
    bool deep = false;  // the destination has 32-bit pixels (h3/res/pixel.h); colour arguments stay 565
};

// Frame decoders. Dispatch by compressionType is as in the original (re\notes\def.md §7), including the srcX := srcW
// bug in DefDraw02 (comp 1) and DefDraw3 (comp 1).
// 0x47c510 H3DefFrame::DrawToPcx16: format 1; runs are drawn with color pal[code] if !skipRuns.
void DefDrawToPcx16(const DefFrame& f, const DefBlit& b, const Palette16& pal, const BlendMasks& m, bool mirror,
                    bool skipRuns);
// 0x47c980: format 1 with special colors (shadows, outline color); half - raw pixels 50 % (always false in the game).
void DefDrawSpecial(const DefFrame& f, const DefBlit& b, const Palette16& pal, const BlendMasks& m, bool mirror,
                    uint16_t color, bool half);
// 0x47ef00: !transparent - like DrawToPcx16 with skipRuns; otherwise raw pixels at 50 %.
void DefDrawTransparent(const DefFrame& f, const DefBlit& b, const Palette16& pal, const BlendMasks& m, bool mirror,
                        bool transparent);
// 0x47dce0: formats 0 and 2 (format 0 - no transparency).
void DefDraw02(const DefFrame& f, const DefBlit& b, const Palette16& pal, const BlendMasks& m, bool mirror, bool vflip);
// 0x47e7c0: format 2 shadows (format 0 frames are not drawn, the rest are read as format 2).
void DefShadow2(const DefFrame& f, const DefBlit& b, const BlendMasks& m, bool mirror, bool vflip);
// 0x47d040: format 3; runs of code 5 are drawn with color if color != 0.
void DefDraw3(const DefFrame& f, const DefBlit& b, const Palette16& pal, const BlendMasks& m, bool mirror, uint16_t color);
// 0x47d490: format 3, 50 % (does not check the type).
void DefDraw3Half(const DefFrame& f, const DefBlit& b, const Palette16& pal, const BlendMasks& m, uint16_t color,
                  bool mirror);
// 0x47d8d0: format 3 shadows (does not check the type).
void DefShadow3(const DefFrame& f, const DefBlit& b, const BlendMasks& m, bool mirror);

}  // namespace h3::res
