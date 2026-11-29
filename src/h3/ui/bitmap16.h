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

#include "h3/res/pcx.h"

namespace h3::ui {

struct ChannelMasks {
    uint32_t r = 0xF800, g = 0x07E0, b = 0x001F;
};

class Bitmap16 {
public:
    // The class statics (Bitmap16Bit::SetPixelFormat).
    static ChannelMasks masks;

    Bitmap16() = default;
    Bitmap16(int w, int h);  // 0x44df70: an owned buffer of w*h pixels (none when w or h is 0)
    Bitmap16(const Bitmap16&) = delete;
    Bitmap16& operator=(const Bitmap16&) = delete;

    // 0x44e250: drops the owned buffer and borrows data (pitch in bytes).
    void Reference(int w, int h, int pitch, uint16_t* data);

    int Width() const { return width_; }
    int Height() const { return height_; }
    int Pitch() const { return pitch_; }
    uint16_t* Map(int x, int y) { return reinterpret_cast<uint16_t*>(reinterpret_cast<uint8_t*>(map_) + y * pitch_ + x * 2); }
    const uint16_t* Map(int x, int y) const {
        return reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(map_) + y * pitch_ + x * 2);
    }

    // 0x44e2b0: copies src(sx, sy, sw, sh) to dst at (dx, dy), clipped by the destination. key != 0: the colour 1
    // (the bool's value as a pixel) is transparent - the original compares each pixel with the bool argument.
    void Draw(int sx, int sy, int sw, int sh, uint16_t* dst, int dx, int dy, int dw, int dh, int dpitch, bool key) const;
    void Draw(int sx, int sy, int sw, int sh, Bitmap16& dst, int dx, int dy, bool key) const {
        Draw(sx, sy, sw, sh, dst.Map(0, 0), dx, dy, dst.Width(), dst.Height(), dst.Pitch(), key);
    }
    // 0x44e3f0: fills this bitmap from src at (sx, sy), clipped by the source.
    void Grab(const uint16_t* src, int sx, int sy, int sw, int sh, int spitch);
    void Grab(const Bitmap16& src, int sx, int sy) { Grab(src.Map(0, 0), sx, sy, src.Width(), src.Height(), src.Pitch()); }

    void FillRect(int x, int y, int w, int h, uint16_t color);   // 0x44e4c0
    void FrameRect(int x, int y, int w, int h, uint16_t color);  // 0x44e540
    void Darken(int x, int y, int w, int h);                     // 0x44e5f0: every channel halved
    // 0x44e6a0: halves the pixels whose mask byte is not 0; the mask starts at (sx, sy) and steps by its width.
    void Darken(int x, int y, int w, int h, const res::Pcx8& mask, int sx, int sy);
    void Colorize(int x, int y, int w, int h, uint16_t color);   // 0x44e780: the colour's hue and saturation
    void Colorize(int x, int y, int w, int h, float hue, float saturation);  // 0x44e940: HSV, value = brightest channel
    // 0x44e130: converts 565 to 1555 (oldGreenBits 6) or back, through 8888.
    void Remap(int oldGreenBits);

private:
    int width_ = 0, height_ = 0, pitch_ = 0;
    uint16_t* map_ = nullptr;
    std::vector<uint16_t> owned_;
};

}  // namespace h3::ui
