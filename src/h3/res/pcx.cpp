#include "h3/res/pcx.h"

#include "h3/res/hsv.h"
#include "h3/res/pixel.h"

#include <algorithm>
#include <cstring>

namespace h3::res {
namespace {

// SHR r8, cl: the CPU takes cl & 31; for an 8-bit operand a shift >= 8 gives 0.
uint32_t Shr8(uint8_t v, int bits) {
    unsigned cl = static_cast<uint8_t>(8 - bits) & 31u;
    return cl >= 8 ? 0u : static_cast<uint32_t>(v >> cl);
}

uint32_t Shl32(uint32_t v, int shift) { return v << (static_cast<unsigned>(shift) & 31u); }

uint32_t MaskChannel(uint8_t c, uint32_t m) {
    uint32_t k = (m << 1) & ~m;
    return (static_cast<uint32_t>(c) * k >> 8) & m;
}

}  // namespace

// ResourceManager::SetPixelFormat GOG 0x55a6b0: the masks and each channel's shift and bit length.
// Bitmap16Bit's and TPalette16's SetPixelFormat are inlined mask stores (our PixelFormat).
// not called here: CSpriteFrame::SetPixelFormat GOG 0x47c460 — BlendMasks::FromFormat (def.h) derives the same
// blend masks where they are used.
PixelFormat PixelFormat::FromMasks(uint32_t r, uint32_t g, uint32_t b) {
    PixelFormat f;
    f.rMask = r; f.gMask = g; f.bMask = b;
    auto split = [](uint32_t m, int& shift, int& bits) {
        shift = 0;
        while (m != 0 && (m & 1) == 0) { m >>= 1; ++shift; }
        bits = 0;
        for (; m; m >>= 1) ++bits;
    };
    split(r, f.rShift, f.rBits);
    split(g, f.gShift, f.gBits);
    split(b, f.bShift, f.bBits);
    return f;
}

// Colour i of an 888 palette as a 32-bit pixel.
static uint32_t DeepColour(const Palette888& p, int i) {
    const uint8_t* rgb = &p[size_t(i) * kRgbBytes];
    const uint8_t r = *rgb++, g = *rgb++, b = *rgb;
    return DeepRgb(r, g, b);
}

// TPalette16::TPalette16(p24, bits, shifts) GOG 0x5226d0 (Convert24to16); the named palette resource's constructor
// TPalette16::TPalette16(name, p24, bits, shifts) GOG 0x522770 is the same conversion.
Palette16 PaletteFromBits(const Palette888& p, int rBits, int rShift, int gBits, int gShift, int bBits, int bShift) {
    Palette16 out{};
    for (int i = 0; i < 256; ++i) {
        uint32_t c = Shl32(Shr8(p[i * 3 + 0], rBits), rShift) | Shl32(Shr8(p[i * 3 + 1], gBits), gShift) |
                     Shl32(Shr8(p[i * 3 + 2], bBits), bShift);
        out[i] = static_cast<uint16_t>(c);
        out.deep[i] = DeepColour(p, i);
    }
    return out;
}

Palette16 PaletteFromBits(const Palette888& p, const PixelFormat& f) {
    return PaletteFromBits(p, f.rBits, f.rShift, f.gBits, f.gShift, f.bBits, f.bShift);
}

uint16_t ColorFromMasks(uint8_t r, uint8_t g, uint8_t b, const PixelFormat& f) {
    return static_cast<uint16_t>(MaskChannel(r, f.rMask) | MaskChannel(g, f.gMask) | MaskChannel(b, f.bMask));
}

// TPalette16::TPalette16(p24) GOG 0x522810: by the masks.
Palette16 PaletteFromMasks(const Palette888& p, const PixelFormat& f) {
    Palette16 out{};
    for (int i = 0; i < 256; ++i) {
        out[i] = ColorFromMasks(p[i * 3], p[i * 3 + 1], p[i * 3 + 2], f);
        out.deep[i] = DeepColour(p, i);
    }
    return out;
}

// The body of ResourceManager::GetBitmap816 GOG 0x55a800 after the LOD lookup, with Bitmap816::Bitmap816 GOG 0x44f800
// (the pixels, DataSize = size ? size : w*h) and Bitmap816::SetPalette(TPalette24*) GOG 0x44fe60 (the 888 palette).
// TPalette16::Cycle GOG 0x522950.
void CyclePalette16(Palette16& p, int begin, int end, int step) {
    if (begin < 0 || end > 255 || begin > end) return;  // outside the palette: memory the original would move
    auto cycle = [&](auto& t) {
        const auto first = t.begin() + begin, last = t.begin() + end;
        for (int i = 0; i < step; ++i) std::rotate(first, first + 1, last + 1);
        for (int i = 0; i < -step; ++i) std::rotate(first, last, last + 1);
    };
    cycle(static_cast<std::array<uint16_t, kPaletteColours>&>(p));
    cycle(p.deep);
}

bool ParsePcx8(const uint8_t* data, size_t len, const std::string& name, const PixelFormat& fmt, Pcx8& out,
               const HsvAdjust* hsv) {
    if (len < sizeof(PcxHeader)) return false;
    PcxHeader h;
    std::memcpy(&h, data, sizeof(h));
    out = Pcx8{};
    out.name = name.substr(0, 12);
    out.width = h.width;
    out.height = h.height;
    out.scanline = h.width;
    uint32_t wh = static_cast<uint32_t>(h.width) * static_cast<uint32_t>(h.height);
    out.bufSize = h.size ? h.size : wh;
    // The constructor copies bufSize bytes from a size-byte block (GetBitmap816's operator new(size)): with size == 0
    // and a non-zero width * height the original reads past the block - here a failure. With width * height 0 too
    // (a zero side, or a product wrapping to 0) nothing is copied: the picture loads (Bitmap816::Bitmap816's
    // DataSize = ImageSize arm, GOG 0x44f874).
    if ((h.size == 0 && wh != 0) || len < sizeof(h) + size_t(h.size) + 0x300) return false;
    out.pixels.assign(data + sizeof(h), data + sizeof(h) + out.bufSize);
    std::memcpy(out.pal888.data(), data + sizeof(h) + h.size, 0x300);
    if (hsv) AdjustHsv888(out.pal888, *hsv);
    out.pal16 = PaletteFromBits(out.pal888, fmt);
    return true;
}

// The body of ResourceManager::loadBitmap16 GOG 0x55ac40 after the LOD lookup up to Bitmap24Bit::Bitmap24Bit
// GOG 0x44ed50 (the pixels, DataSize = size ? size : 3*w*h).
// Inlined here: Bitmap16Bit::Bitmap16Bit GOG 0x44e050 (the caller's Pcx16Resource built from Pcx24)
bool ParsePcx24(const uint8_t* data, size_t len, const std::string& name, Pcx24& out) {
    if (len < sizeof(PcxHeader)) return false;
    PcxHeader h;
    std::memcpy(&h, data, sizeof(h));
    out = Pcx24{};
    out.name = name.substr(0, 12);
    out.width = h.width;
    out.height = h.height;
    out.bufSize = h.size ? h.size : static_cast<uint32_t>(h.width) * static_cast<uint32_t>(h.height) * 3u;
    // As ParsePcx8: size 0 reads past the data block unless 3 * width * height is 0 too.
    if ((h.size == 0 && out.bufSize != 0) || len < sizeof(h) + size_t(h.size)) return false;
    out.pixels.assign(data + sizeof(h), data + sizeof(h) + out.bufSize);
    return true;
}

namespace {
// Common clipping of both Draw functions (by the destination only). false - nothing to draw.
bool Clip(int& sx, int& sy, int& w, int& h, int& dx, int& dy, int dW, int dH) {
    if (dx < 0) { sx -= dx; w += dx; dx = 0; }
    if (dy < 0) { sy -= dy; h += dy; dy = 0; }
    if (dW < w + dx) w = dW - dx;
    if (dH < h + dy) h = dH - dy;
    return w > 0 && h > 0;
}

template <class P>
void DrawPcx8As(const Pcx8& p, int sx, int sy, int w, int h, const PixelTarget& dst, int dx, int dy, bool skip0) {
    if (!Clip(sx, sy, w, h, dx, dy, dst.width, dst.height)) return;
    // The source is not clipped: a rectangle wider than the picture reads the next row's first bytes, and its last row
    // reads past the pixel buffer (the town screen's Fortress shipyard with a boat: its outline TOFDck1.pcx is 284
    // wide, the sprite 286). Those bytes are the heap's (undefined in the original): index 0 here.
    const int64_t size = int64_t(p.pixels.size());
    const P* const colors = p.pal16.Colors<P>();
    int64_t at = int64_t(sy) * p.scanline + sx;
    uint8_t* d = dst.pixels + intptr_t(dy) * dst.pitch + dx * int(sizeof(P));
    for (int y = 0; y < h; ++y) {
        P* o = reinterpret_cast<P*>(d);
        for (int x = 0; x < w; ++x) {
            const int64_t k = at + x;
            const uint8_t c = k >= 0 && k < size ? p.pixels[size_t(k)] : 0;
            if (!skip0 || c != 0) o[x] = colors[c];
        }
        d += dst.pitch;
        at += p.scanline;
    }
}

template <class P>
void DrawPcx24As(const Pcx24& p, int sx, int sy, int w, int h, const PixelTarget& dst, int dx, int dy,
                 const PixelFormat& f) {
    if (!Clip(sx, sy, w, h, dx, dy, dst.width, dst.height)) return;
    const uint8_t* src = p.pixels.data() + (sy * p.width + sx) * 3;
    uint8_t* d = dst.pixels + intptr_t(dy) * dst.pitch + dx * int(sizeof(P));
    for (int y = 0; y < h; ++y) {
        P* o = reinterpret_cast<P*>(d);
        for (int x = 0; x < w; ++x) {
            const uint8_t b = src[x * 3], g = src[x * 3 + 1], r = src[x * 3 + 2];
            if constexpr (kDeepPixel<P>) o[x] = DeepRgb(r, g, b);
            else o[x] = ColorFromMasks(r, g, b, f);
        }
        d += dst.pitch;
        src += p.width * 3;
    }
}
}  // namespace

void DrawPcx8(const Pcx8& p, int sx, int sy, int w, int h, const PixelTarget& dst, int dx, int dy, bool skip0) {
    if (dst.deep) DrawPcx8As<uint32_t>(p, sx, sy, w, h, dst, dx, dy, skip0);
    else DrawPcx8As<uint16_t>(p, sx, sy, w, h, dst, dx, dy, skip0);
}

void DrawPcx24(const Pcx24& p, int sx, int sy, int w, int h, const PixelTarget& dst, int dx, int dy, const PixelFormat& f) {
    if (dst.deep) DrawPcx24As<uint32_t>(p, sx, sy, w, h, dst, dx, dy, f);
    else DrawPcx24As<uint16_t>(p, sx, sy, w, h, dst, dx, dy, f);
}

// Bitmap816::Draw GOG 0x44fc70.
void DrawPcx8To16(const Pcx8& p, int sx, int sy, int w, int h, uint16_t* dst, int dx, int dy, int dW, int dH,
                  int dstPitch, bool skip0) {
    DrawPcx8(p, sx, sy, w, h, {reinterpret_cast<uint8_t*>(dst), dW, dH, dstPitch, false}, dx, dy, skip0);
}

// Bitmap24Bit::Draw GOG 0x44f010.
void DrawPcx24To16(const Pcx24& p, int sx, int sy, int w, int h, uint16_t* dst, int dx, int dy, int dW, int dH,
                   int dstPitch, const PixelFormat& f) {
    DrawPcx24(p, sx, sy, w, h, {reinterpret_cast<uint8_t*>(dst), dW, dH, dstPitch, false}, dx, dy, f);
}

}  // namespace h3::res
