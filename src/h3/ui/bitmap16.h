#pragma once
// The 16-bit drawing surface (class Bitmap16Bit, 0x38 bytes: DataSize +0x1c, ImageSize +0x20, Width +0x24,
// Height +0x28, Pitch +0x2c (bytes), map +0x30, referenced +0x34). GOG addresses (homm3-decomp bitmap16.cpp):
// constructors 0x44df70 / 0x44e050, destructor 0x44e100, Remap 0x44e130, reference 0x44e250, Draw 0x44e2b0, Grab
// 0x44e3f0, FillRect 0x44e4c0, FrameRect 0x44e540, Darken 0x44e5f0, masked Darken 0x44e6a0, Colorize by colour
// 0x44e780 and by hue/saturation 0x44e940. The channel masks are the class statics red/green/blue_mask
// (0x694d68 / 0x694d60 / 0x694d64), set with the pixel format.
//
// Only the destination's right and bottom edges clip FillRect, FrameRect, Darken and Colorize: a negative x or y
// writes before the buffer in the original (undefined; callers never do it), and so does FrameRect's interior with
// a negative width. Draw clips both sides of the destination, Grab both sides of the source.
#include <cstdint>
#include <vector>

#include "h3/res/font.h"
#include "h3/res/pcx.h"
#include "h3/res/pixel.h"

namespace h3::ui {

struct ChannelMasks {
    uint32_t r = 0xF800, g = 0x07E0, b = 0x001F;
};

// Not the original's: a surface can have 32-bit pixels (h3/res/pixel.h, docs/true32.md) and then every operation works on
// 8-bit channels. Colour arguments are 565 in both formats. Map is for 16-bit surfaces and for asking whether there
// is a buffer; code that writes pixels goes through WithPixels and Row, or Target, Text.
class Bitmap16 {
public:
    // The format of the surfaces made from now on; set once at the start, before the window's surface.
    static bool deep;

    // The class statics (Bitmap16Bit::SetPixelFormat).
    static ChannelMasks masks;
    static constexpr uint16_t kKey = 1;  // Draw's transparent pixel, in both formats

    Bitmap16() = default;
    Bitmap16(int w, int h);  // 0x44df70: an owned buffer of w*h pixels (none when w or h is 0)
    Bitmap16(const Bitmap16&) = delete;
    Bitmap16& operator=(const Bitmap16&) = delete;

    // 0x44e250: drops the owned buffer and borrows data (pitch in bytes).
    void Reference(int w, int h, int pitch, uint16_t* data);
    void ReferenceBytes(int w, int h, int pitch, uint8_t* data, bool deepPixels);
    // The part of another surface, in its format.
    void ReferencePart(Bitmap16& of, int x, int y, int w, int h) {
        ReferenceBytes(w, h, of.pitch_, of.Bytes(x, y), of.deep_);
    }

    int Width() const { return width_; }
    int Height() const { return height_; }
    int Pitch() const { return pitch_; }
    // Bitmap16Bit::GetMap GOG 0x4efff0 (the buffer; here with the offset of (x, y)).
    uint16_t* Map(int x, int y) { return reinterpret_cast<uint16_t*>(Bytes(x, y)); }
    const uint16_t* Map(int x, int y) const { return reinterpret_cast<const uint16_t*>(Bytes(x, y)); }
    bool Deep() const { return deep_; }
    int PixelBytes() const { return deep_ ? 4 : 2; }
    uint8_t* Bytes(int x, int y) { return map_ + y * pitch_ + x * PixelBytes(); }
    const uint8_t* Bytes(int x, int y) const { return map_ + y * pitch_ + x * PixelBytes(); }
    // A row as pixels of the surface's own format (P must be it: see WithPixels).
    template <class P>
    P* Row(int x, int y) { return reinterpret_cast<P*>(Bytes(x, y)); }
    template <class P>
    const P* Row(int x, int y) const { return reinterpret_cast<const P*>(Bytes(x, y)); }
    // Calls fn with a value of the pixel's type: fn(uint16_t{}) or fn(uint32_t{}).
    template <class F>
    void WithPixels(F&& fn) const {
        if (deep_) fn(uint32_t{});
        else fn(uint16_t{});
    }
    // One pixel in a 565 colour.
    void SetPixel(int x, int y, uint16_t color);
    // One pixel as 0xRRGGBB (565 channels widened to their full range, as the screenshots do).
    uint32_t PixelRgb(int x, int y) const;
    // Where pictures and texts are drawn.
    res::PixelTarget Target() { return {Bytes(0, 0), width_, height_, pitch_, deep_}; }
    res::TextSurface Text() { return {Bytes(0, 0), pitch_, deep_, Bytes(0, height_)}; }

    // 0x44e2b0: copies src(sx, sy, sw, sh) to dst at (dx, dy), clipped by the destination. key != 0: the colour 1
    // (the bool's value as a pixel) is transparent - the original compares each pixel with the bool argument.
    void Draw(int sx, int sy, int sw, int sh, uint16_t* dst, int dx, int dy, int dw, int dh, int dpitch, bool key) const;
    void Draw(int sx, int sy, int sw, int sh, Bitmap16& dst, int dx, int dy, bool key) const;
    // The same with the key as a value: the original's bool argument compared as the byte it is passed (HD passes 3:
    // h3/ui/hd_spell_scroll.h). 0: no key.
    void DrawKey(int sx, int sy, int sw, int sh, Bitmap16& dst, int dx, int dy, uint16_t key) const;
    // 0x44e3f0: fills this bitmap from src at (sx, sy), clipped by the source.
    void Grab(const uint16_t* src, int sx, int sy, int sw, int sh, int spitch);
    void Grab(const Bitmap16& src, int sx, int sy);

    void FillRect(int x, int y, int w, int h, uint16_t color);   // 0x44e4c0; in 32 bits the number itself, as HD.True32
    void FillColour(int x, int y, int w, int h, uint16_t color);  // not the original's: the colour in either format
    void FrameRect(int x, int y, int w, int h, uint16_t color);  // 0x44e540
    // SoD_SP's frame inside a rectangle (SoD_SP.dll 0x1003a7e0), `thick` pixels, in a full colour 0xRRGGBB: a 32-bit
    // surface keeps all of it.
    void FrameInside(int x, int y, int w, int h, int thick, uint32_t rgb);
    void Darken(int x, int y, int w, int h);                     // 0x44e5f0: every channel halved
    // 0x44e6a0: halves the pixels whose mask byte is not 0; the mask starts at (sx, sy) and steps by its width.
    void Darken(int x, int y, int w, int h, const res::Pcx8& mask, int sx, int sy);
    void Colorize(int x, int y, int w, int h, uint16_t color);   // 0x44e780: the colour's hue and saturation
    void Colorize(int x, int y, int w, int h, float hue, float saturation);  // 0x44e940: HSV, value = brightest channel
    // 0x44e130: converts 565 to 1555 (oldGreenBits 6) or back, through 8888. Nothing on a 32-bit surface.
    void Remap(int oldGreenBits);

private:
    template <class F>
    void EachRow(int x, int y, int w, int h, F&& fn);

    int width_ = 0, height_ = 0, pitch_ = 0;
    uint8_t* map_ = nullptr;
    bool deep_ = false;
    std::vector<uint8_t> owned_;
};

// The channels of a pixel type.
template <class P>
ChannelMasks MasksOf() {
    if constexpr (res::kDeepPixel<P>) return {res::kDeepRed, res::kDeepGreen, res::kDeepBlue};
    else return Bitmap16::masks;
}

}  // namespace h3::ui
