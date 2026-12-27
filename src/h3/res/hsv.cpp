#include "h3/res/hsv.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "h3/core/crt.h"
#include "h3/res/pixel.h"

namespace h3::res {

namespace {
constexpr float kThird = 0.333333343f;      // 0x3eaaaaab (0x640370)
constexpr float kTwoThirds = 0.666666687f;  // 0x3f2aaaab (0x640374)
constexpr double k2p31 = 2147483648.0;      // float 0x4f000000 (0x63ba10)

// FLD float 1.5*2^52; FADD double x; FSTP double - the low word of the result.
uint32_t RoundMagic(double x) {
    const double d = 6755399441055744.0 + x;
    uint64_t bits;
    std::memcpy(&bits, &d, 8);
    return uint32_t(bits);
}

uint32_t Expand(uint8_t c) { return uint32_t(c) * 0x808080u; }
uint8_t Shrink(uint32_t c) { return uint8_t(c / 0x808080u); }

// Hue: shared by all three functions. x87 comparisons (FCOMP + TEST AH) are ported so that NaN takes the same branch.
void AdjustHue(float& h, const HsvAdjust& a) {
    if (!(a.hueMix >= 0.0f)) return;  // TEST AH,1: less or unordered - skip
    const float d = float(double(a.hueTarget) - double(h));
    h = float(double(d) * double(a.hueMix) + double(h));
    if (!(std::fabs(double(d)) > 0.5)) return;  // TEST AH,0x41
    if (double(d) > 0.0)
        h = float((1.0 - double(a.hueMix)) + double(h));
    else
        h = float(double(h) + double(a.hueMix));
    if (double(h) >= 1.0) h = float(double(h) - 1.0);
}

// 1 - (1 - x)/k for k > 1, otherwise x*k; nothing for k < 0 (or NaN).
float Scale(float x, float k, bool zeroIsDouble) {
    (void)zeroIsDouble;  // the original compares with 0.0 sometimes as float, sometimes as double - same result
    if (!(k >= 0.0f)) return x;
    if (k > 1.0f) return float(1.0 - (1.0 - double(x)) / double(k));
    return float(double(x) * double(k));
}

// V, then S with the special case (TPalette24 and Bitmap24Bit).
void AdjustValSat(float& s, float& v, const HsvAdjust& a) {
    v = Scale(v, a.valK, true);
    if (!(a.satK >= 0.0f)) return;
    if (!(a.satK > 1.0f)) {
        s = float(double(s) * double(a.satK));
        return;
    }
    if (!(double(v) > 0.75) || double(s) >= 0.25)
        s = float(1.0 - (1.0 - double(s)) / double(a.satK));
    else
        s = float((1.0 - double(v)) * double(s) * double(a.satK) * 4.0);
}

void AdjustRgb(uint32_t& r, uint32_t& g, uint32_t& b, const HsvAdjust& a) {
    float h, s, v;
    RgbToHsv(r, g, b, h, s, v);
    AdjustHue(h, a);
    AdjustValSat(s, v, a);
    HsvToRgb(h, s, v, r, g, b);  // sector outside 0..5 - channels stay unchanged
}
}  // namespace

void RgbToHsv(uint32_t r, uint32_t g, uint32_t b, float& h, float& s, float& v) {
    const uint32_t mx = (r > g ? r : g) > b ? (r > g ? r : g) : b;
    const uint32_t mn = (r < g ? r : g) < b ? (r < g ? r : g) : b;
    const float maxf = float(int64_t(mx));  // FILD qword (u32), FSTP float
    v = float(double(maxf) / k2p31);
    s = mx == 0 ? 0.0f : float(double(float(int64_t(mx - mn))) / double(maxf));
    const uint32_t delta = mx - mn;
    if (delta == 0) {
        h = 0.0f;
        return;
    }
    const double df = double(float(int64_t(delta)));
    const float rc = float(double(float(int64_t(mx - r))) / df);
    const float gc = float(double(float(int64_t(mx - g))) / df);
    const float bc = float(double(float(int64_t(mx - b))) / df);
    if (r == mx)
        h = float((double(bc) - double(gc)) / 6.0 + 0.0);
    else if (g == mx)
        h = float((double(rc) - double(bc)) / 6.0 + double(kThird));
    else
        h = float((double(gc) - double(rc)) / 6.0 + double(kTwoThirds));
    if (!(h >= 0.0f)) h = float(double(h) + 1.0);
}

bool HsvToRgb(float h, float s, float v, uint32_t& r, uint32_t& g, uint32_t& b) {
    if (s == 0.0f || s != s) {  // TEST AH,0x40: equal or unordered
        r = g = b = RoundMagic(float(double(v) * k2p31));  // the product with 2^31 is exact
        return true;
    }
    const float hh = float(double(h) * 6.0);
    const float f = float(std::fmod(double(hh), 1.0));
    const float vv = float(double(v) * k2p31);
    const float p = float((1.0 - double(s)) * double(vv));
    const float q = float((1.0 - double(f) * double(s)) * double(vv));
    const float t = float((1.0 - (1.0 - double(f)) * double(s)) * double(vv));
    switch (uint32_t(Ftol(double(hh)))) {
    case 0: r = RoundMagic(vv); g = RoundMagic(t); b = RoundMagic(p); return true;
    case 1: r = RoundMagic(q); g = RoundMagic(vv); b = RoundMagic(p); return true;
    case 2: r = RoundMagic(p); g = RoundMagic(vv); b = RoundMagic(t); return true;
    case 3: r = RoundMagic(p); g = RoundMagic(q); b = RoundMagic(vv); return true;
    case 4: r = RoundMagic(t); g = RoundMagic(p); b = RoundMagic(vv); return true;
    case 5: r = RoundMagic(vv); g = RoundMagic(p); b = RoundMagic(q); return true;
    default: return false;
    }
}

void AdjustHsv888(Palette888& pal, const HsvAdjust& a) {
    for (int i = 10; i < 256; ++i) {
        uint8_t* c = &pal[size_t(i) * 3];
        uint32_t r = Expand(c[0]), g = Expand(c[1]), b = Expand(c[2]);
        AdjustRgb(r, g, b, a);
        c[0] = Shrink(r);
        c[1] = Shrink(g);
        c[2] = Shrink(b);
    }
}

bool AdjustHsvPcx24(Pcx24& pic, int x, int y, int w, int h, const HsvAdjust& a) {
    if (w <= 0 || h <= 0) return true;  // the original's loops do not run
    if (x < 0 || y < 0 || pic.width <= 0 || x + w > pic.width || y + h > pic.height ||
        size_t(pic.width) * size_t(pic.height) * 3 > pic.pixels.size())
        return false;
    for (int row = 0; row < h; ++row) {
        uint8_t* p = pic.pixels.data() + (size_t(y + row) * size_t(pic.width) + size_t(x)) * 3;
        for (int col = 0; col < w; ++col, p += 3) {
            uint32_t r = Expand(p[2]), g = Expand(p[1]), b = Expand(p[0]);
            AdjustRgb(r, g, b, a);
            p[2] = Shrink(r);
            p[1] = Shrink(g);
            p[0] = Shrink(b);
        }
    }
    return true;
}

namespace {
// HD.True32's own HSV code for the 32-bit tables (HD_TC2.dll 0x02006130 and 0x02006280): the original's formulas with
// every intermediate value kept in double. Only what goes through memory is a float: the arguments, the results and
// the hue the sector is taken of. With the hue just under a sector's edge that one rounds up and the fraction does not:
// a colour whose red and blue are equal and the brightest loses its blue.
void DeepRgbToHsv(uint32_t r, uint32_t g, uint32_t b, float& h, float& s, float& v) {
    const uint32_t mx = std::max(std::max(r, g), b), mn = std::min(std::min(r, g), b);
    constexpr double kSixth = 0.166666672f, kPer2p31 = 4.65661287e-10f;
    v = float(double(mx) * kPer2p31);
    s = mx ? float(double(mx - mn) / double(mx)) : 0.0f;
    if (mx == mn) {
        h = 0.0f;
        return;
    }
    const double delta = double(mx - mn);
    const double rc = double(mx - r) / delta, gc = double(mx - g) / delta, bc = double(mx - b) / delta;
    if (r == mx) h = float((bc - gc) * kSixth);
    else if (g == mx) h = float((rc - bc) * kSixth + double(kThird));
    else h = float((gc - rc) * kSixth + double(kTwoThirds));
    if (h < 0.0f) h = float(double(h) + 1.0);
}

// A sector outside 0..5: the channels stay.
void DeepHsvToRgb(float h, float s, float v, uint32_t& r, uint32_t& g, uint32_t& b) {
    const double vv = double(v) * k2p31;
    if (s == 0.0f || s != s) {
        r = g = b = RoundMagic(vv);
        return;
    }
    const double hue6 = double(h) * 6.0, f = std::fmod(hue6, 1.0);
    const uint32_t p = RoundMagic((1.0 - double(s)) * vv), q = RoundMagic((1.0 - f * double(s)) * vv);
    const uint32_t t = RoundMagic((1.0 - (1.0 - f) * double(s)) * vv), top = RoundMagic(vv);
    switch (uint32_t(Ftol(double(float(hue6))))) {
    case 0: r = top; g = t; b = p; break;
    case 1: r = q; g = top; b = p; break;
    case 2: r = p; g = top; b = t; break;
    case 3: r = p; g = q; b = top; break;
    case 4: r = t; g = p; b = top; break;
    case 5: r = top; g = p; b = q; break;
    default: break;
    }
}

// AdjustHue with one rounding to float, at the end.
void DeepAdjustHue(float& h, const HsvAdjust& a) {
    if (!(a.hueMix >= 0.0f)) return;
    const double mix = a.hueMix, d = double(a.hueTarget) - double(h);
    double hue = d * mix + double(h);
    if (std::fabs(d) > 0.5) {
        hue += d > 0.0 ? 1.0 - mix : mix;
        if (hue >= 1.0) hue -= 1.0;
    }
    h = float(hue);
}

// The three TPalette16 adjustments share this walk: colours 10..255 of both tables, each channel spread to 31 bits,
// adjusted, and cut back. The 16-bit table spreads by 0x7fffffff / mask; the deep one as the 24-bit palettes do
// (HD.True32's functions), so it keeps what 565 would lose.
template <class Adjust, class DeepAdjust>
bool AdjustPalette(Palette16& pal, const PixelFormat& f, Adjust&& adjust, DeepAdjust&& deepAdjust) {
    if (!f.rMask || !f.gMask || !f.bMask) return false;
    const uint32_t kR = 0x7fffffffu / f.rMask, kG = 0x7fffffffu / f.gMask, kB = 0x7fffffffu / f.bMask;
    for (size_t i = 10; i < 256; ++i) {
        const uint32_t c = pal[i];
        uint32_t r = (c & f.rMask) * kR, g = (c & f.gMask) * kG, b = (c & f.bMask) * kB;
        adjust(r, g, b);
        pal[i] = uint16_t((b / kB) & f.bMask | (g / kG) & f.gMask | (r / kR) & f.rMask);
        const uint32_t d = pal.deep[i];
        r = Expand(uint8_t(d >> 16)), g = Expand(uint8_t(d >> 8)), b = Expand(uint8_t(d));
        deepAdjust(r, g, b);
        pal.deep[i] = DeepRgb(Shrink(r), Shrink(g), Shrink(b));
    }
    return true;
}
}  // namespace

// TPalette16::AdjustHSV GOG 0x522b50
bool AdjustHsv16(Palette16& pal, const PixelFormat& f, const HsvAdjust& a) {
    return AdjustPalette(pal, f, [&](uint32_t& r, uint32_t& g, uint32_t& b) {
        float h, s, v;
        RgbToHsv(r, g, b, h, s, v);
        AdjustHue(h, a);
        s = Scale(s, a.satK, false);
        v = Scale(v, a.valK, true);
        HsvToRgb(h, s, v, r, g, b);
    }, [&](uint32_t& r, uint32_t& g, uint32_t& b) {
        float h, s, v;
        DeepRgbToHsv(r, g, b, h, s, v);
        DeepAdjustHue(h, a);
        DeepHsvToRgb(h, Scale(s, a.satK, false), Scale(v, a.valK, true), r, g, b);
    });
}

bool AdjustSaturation16(Palette16& pal, const PixelFormat& f, float amount) {
    auto scaled = [&](float s) {
        if (!(amount > 1.0f)) return float(double(s) * double(amount));  // FCOMP + TEST AH,0x41: at most 1 (or unordered)
        return float(1.0 - (1.0 - double(s)) / double(amount));
    };
    return AdjustPalette(pal, f, [&](uint32_t& r, uint32_t& g, uint32_t& b) {
        float h, s, v;
        RgbToHsv(r, g, b, h, s, v);
        HsvToRgb(h, scaled(s), v, r, g, b);
    }, [&](uint32_t& r, uint32_t& g, uint32_t& b) {
        float h, s, v;
        DeepRgbToHsv(r, g, b, h, s, v);
        DeepHsvToRgb(h, scaled(s), v, r, g, b);
    });
}

bool Gray16(Palette16& pal, const PixelFormat& f) {
    auto grey = [](uint32_t& r, uint32_t& g, uint32_t& b) { r = g = b = std::max(std::max(r, g), b); };
    return AdjustPalette(pal, f, grey, grey);
}

}  // namespace h3::res
