#pragma once
// The game's "PCX" images (not ZSoft): header {u32 size, u32 width, u32 height}, then pixels.
//   8-bit (LOD type 0x10): size bytes of indices + palette 256 x {R,G,B};  24-bit (0x11): size bytes, pixel = B,G,R.
// Rows top to bottom, row stride = width (8-bit), 3*width (24), 2*width (16) - no alignment.
// Reference in Heroes3.exe (RUS; functions match ENG byte for byte): SetPixelFormat 0x55ae50, palette 888->16 by bit
// depths 0x522a00 and by masks 0x522b40, H3LoadedPcx (constructor 0x44fc00, type 0x10), H3LoadedPcx24 (0x44f2f0),
// drawing 8->16 0x44fe10 and 24->16 0x44f410. Spec: re\notes\pcx.md. The Fisher-Price cheat (HSV) and HD.True32 are not
// implemented.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace h3::res {

// Pixel format of a 16-bit surface (SetPixelFormat 0x55ae50): shift - number of trailing zeros of the mask (0 for an
// empty one), bits - length of (mask >> shift) in bits (not popcount).
struct PixelFormat {
    uint32_t rMask = 0, gMask = 0, bMask = 0;
    int rShift = 0, gShift = 0, bShift = 0;
    int rBits = 0, gBits = 0, bBits = 0;
    static PixelFormat FromMasks(uint32_t r, uint32_t g, uint32_t b);
    static PixelFormat Rgb565() { return FromMasks(0xF800, 0x07E0, 0x001F); }
};

constexpr size_t kPaletteColours = 256;
constexpr int kRgbBytes = 3;  // a colour of an 888 palette, a pixel of a 24-bit picture
using Palette888 = std::array<uint8_t, kPaletteColours * kRgbBytes>;  // R,G,B
// TPalette16: the 256 colours in the surface's 16-bit format, and beside them the same colours as 32-bit pixels
// (h3/res/pixel.h) for a 32-bit surface - HD.True32 keeps such a table with every palette too. Both are made from the
// same 888 colours and changed together; code that writes an entry by hand uses Set.
struct PaletteColor {
    uint16_t color = 0;
    uint32_t deep = 0;
    // The colour of a pixel type.
    template <class P>
    P As() const {
        if constexpr (sizeof(P) == sizeof(uint32_t)) return deep;
        else return color;
    }
};
struct Palette16 : std::array<uint16_t, kPaletteColours> {
    std::array<uint32_t, kPaletteColours> deep{};

    // count entries copied from another palette.
    void Set(size_t at, const Palette16& from, size_t fromAt, size_t count = 1) {
        for (size_t i = 0; i < count; ++i) {
            (*this)[at + i] = from[fromAt + i];
            deep[at + i] = from.deep[fromAt + i];
        }
    }
    PaletteColor At(size_t i) const { return {(*this)[i], deep[i]}; }
    void Set(size_t at, PaletteColor c) {
        (*this)[at] = c.color;
        deep[at] = c.deep;
    }
    // The table of a pixel type.
    template <class P>
    const P* Colors() const {
        if constexpr (sizeof(P) == sizeof(uint32_t)) return deep.data();
        else return data();
    }
};

// 0x522a00: c16 = (SHR8(R, 8-rBits) << rShift) | ... ; byte shift with cl & 31 (bits 0 or >= 9 give 0), low 16 bits.
Palette16 PaletteFromBits(const Palette888& p, int rBits, int rShift, int gBits, int gShift, int bBits, int bShift);
Palette16 PaletteFromBits(const Palette888& p, const PixelFormat& f);
// 0x522b40: k = (m << 1) & ~m; channel = ((u32)c * k >> 8) & m.
Palette16 PaletteFromMasks(const Palette888& p, const PixelFormat& f);
uint16_t ColorFromMasks(uint8_t r, uint8_t g, uint8_t b, const PixelFormat& f);
// TPalette16::Cycle GOG 0x522950: step > 0 rotates the colours begin..end down by one, step times (the first goes to
// end); step < 0 up (the last goes to begin). The original does not check the range (0 <= begin <= end < 256 here).
void CyclePalette16(Palette16& p, int begin, int end, int step);

struct PcxHeader {
    uint32_t size;
    int32_t width;
    int32_t height;
};

// H3LoadedPcx: 8-bit image with palettes.
struct Pcx8 {
    std::string name;      // the first 12 characters of the requested name
    int32_t width = 0, height = 0, scanline = 0;
    uint32_t bufSize = 0;  // dataSize ? dataSize : width*height
    std::vector<uint8_t> pixels;
    Palette888 pal888{};
    Palette16 pal16{};
};

// H3LoadedPcx24.
struct Pcx24 {
    std::string name;
    int32_t width = 0, height = 0;
    uint32_t bufSize = 0;  // dataSize ? dataSize : 3*width*height
    std::vector<uint8_t> pixels;
};

// Body of H3LoadedPcx::Load (0x55af40) after reading the LOD entry: header, size bytes of indices, 0x300 bytes of
// palette; palette 565 - PaletteFromBits by format. false - less data than the header requires (the original reads
// further; not compared).
struct HsvAdjust;
// hsv: the Fisher-Price cheat — the 888 palette is adjusted before the 16-bit one is made from it (both are kept).
bool ParsePcx8(const uint8_t* data, size_t len, const std::string& name, const PixelFormat& fmt, Pcx8& out,
               const HsvAdjust* hsv = nullptr);
// Body of reading a 24-bit PCX in 0x55b250 (before conversion to 16 bits).
bool ParsePcx24(const uint8_t* data, size_t len, const std::string& name, Pcx24& out);

// Where a picture is drawn: the pixels (16-bit, or 32-bit with deep), their size and row step in bytes.
struct PixelTarget {
    uint8_t* pixels = nullptr;
    int width = 0, height = 0, pitch = 0;
    bool deep = false;
};

// 0x44fe10: copy of the rectangle src(sx, sy, w, h) into the 16-bit buffer dst (dW x dH, stride dstPitch bytes) at the
// point (dx, dy) via pal16; clipping by the destination only; skip0 - index 0 is not drawn.
void DrawPcx8To16(const Pcx8& p, int sx, int sy, int w, int h, uint16_t* dst, int dx, int dy, int dW, int dH,
                  int dstPitch, bool skip0);
// 0x44f410: the same for a 24-bit image, color by the format masks.
void DrawPcx24To16(const Pcx24& p, int sx, int sy, int w, int h, uint16_t* dst, int dx, int dy, int dW, int dH,
                   int dstPitch, const PixelFormat& f);
// The same two onto a target of either format.
void DrawPcx8(const Pcx8& p, int sx, int sy, int w, int h, const PixelTarget& dst, int dx, int dy, bool skip0);
void DrawPcx24(const Pcx24& p, int sx, int sy, int w, int h, const PixelTarget& dst, int dx, int dy, const PixelFormat& f);

}  // namespace h3::res
