#include "h3/ui/bitmap16.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <type_traits>

#include "h3/res/pixel.h"

namespace h3::ui {

ChannelMasks Bitmap16::masks;
bool Bitmap16::deep = false;

namespace {

// The inlined ftol of bitmap16.cpp: the double plus 1.5 * 2^52 keeps the integer, rounded to nearest even, in the low
// dword of the mantissa.
uint32_t BiasedFtol(float v) { return static_cast<uint32_t>(static_cast<int64_t>(std::nearbyint(static_cast<double>(v)))); }

// Every channel halved.
template <class P>
P HalfMask() {
    const ChannelMasks m = MasksOf<P>();
    return P(((m.r >> 1) & m.r) | ((m.g >> 1) & m.g) | ((m.b >> 1) & m.b));
}
template <class To, class From>
To ConvertPixel(From c) {
    if constexpr (sizeof(To) == sizeof(From)) return c;
    else if constexpr (res::kDeepPixel<To>) return c == Bitmap16::kKey ? To(c) : res::Widen565(c);
    else return c == Bitmap16::kKey ? To(c) : res::Narrow565(c);
}
// The part of one surface over another, pixel by pixel; key: without the source's key pixels.
template <class From, class To>
void CopyPixels(const Bitmap16& src, int sx, int sy, int sw, int sh, Bitmap16& dst, int dx, int dy, uint16_t key) {
    for (int row = 0; row < sh; ++row) {
        const From* in = src.Row<From>(sx, sy + row);
        To* out = dst.Row<To>(dx, dy + row);
        for (int col = 0; col < sw; ++col)
            if (!key || in[col] != key) out[col] = ConvertPixel<To>(in[col]);
    }
}

}  // namespace

// Bitmap16Bit::Bitmap16Bit GOG 0x44df70
Bitmap16::Bitmap16(int w, int h) : width_(w), height_(h), deep_(deep) {
    pitch_ = w * PixelBytes();
    if (w && h) {
        owned_.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * static_cast<size_t>(PixelBytes()), 0);
        map_ = owned_.data();
    }
}

// Bitmap16Bit::reference GOG 0x44e250
void Bitmap16::Reference(int w, int h, int pitch, uint16_t* data) {
    ReferenceBytes(w, h, pitch, reinterpret_cast<uint8_t*>(data), false);
}

void Bitmap16::ReferenceBytes(int w, int h, int pitch, uint8_t* data, bool deepPixels) {
    owned_.clear();
    owned_.shrink_to_fit();
    width_ = w;
    height_ = h;
    pitch_ = pitch;
    map_ = data;
    deep_ = deepPixels;
}

void Bitmap16::SetPixel(int x, int y, uint16_t color) {
    WithPixels([&](auto pixel) {
        using P = decltype(pixel);
        *Row<P>(x, y) = res::FromColor565<P>(color);
    });
}

uint32_t Bitmap16::PixelRgb(int x, int y) const {
    if (deep_) return *Row<uint32_t>(x, y) & ~res::kOpaque;
    const uint32_t c = *Map(x, y);
    // Each field over its own largest value, as a share of the channel's.
    const auto channel = [c](uint32_t mask) { return uint32_t(uint64_t(c & mask) * res::kDeepBlue / mask); };
    return res::DeepRgb(channel(res::kRed565), channel(res::kGreen565), channel(res::kBlue565)) & ~res::kOpaque;
}

void Bitmap16::Draw(int sx, int sy, int sw, int sh, uint16_t* dst, int dx, int dy, int dw, int dh, int dpitch,
                    bool key) const {
    Bitmap16 to;
    to.Reference(dw, dh, dpitch, dst);
    Draw(sx, sy, sw, sh, to, dx, dy, key);
}

void Bitmap16::Draw(int sx, int sy, int sw, int sh, Bitmap16& dst, int dx, int dy, bool key) const {
    DrawKey(sx, sy, sw, sh, dst, dx, dy, key ? kKey : 0);
}

// Bitmap16Bit::Draw GOG 0x44e2b0
void Bitmap16::DrawKey(int sx, int sy, int sw, int sh, Bitmap16& dst, int dx, int dy, uint16_t key) const {
    if (dx < 0) {
        sx -= dx;
        sw += dx;
        dx = 0;
    }
    if (dy < 0) {
        sy -= dy;
        sh += dy;
        dy = 0;
    }
    if (sw + dx > dst.width_) sw = dst.width_ - dx;
    if (sh + dy > dst.height_) sh = dst.height_ - dy;
    if (sw <= 0 || sh <= 0) return;
    if (!key && deep_ == dst.deep_) {
        for (int row = 0; row < sh; ++row)
            std::memcpy(dst.Bytes(dx, dy + row), Bytes(sx, sy + row), static_cast<size_t>(sw) * static_cast<size_t>(PixelBytes()));
        return;
    }
    if (deep_ && dst.deep_) CopyPixels<uint32_t, uint32_t>(*this, sx, sy, sw, sh, dst, dx, dy, key);
    else if (deep_) CopyPixels<uint32_t, uint16_t>(*this, sx, sy, sw, sh, dst, dx, dy, key);
    else if (dst.deep_) CopyPixels<uint16_t, uint32_t>(*this, sx, sy, sw, sh, dst, dx, dy, key);
    else CopyPixels<uint16_t, uint16_t>(*this, sx, sy, sw, sh, dst, dx, dy, key);
}

void Bitmap16::Grab(const uint16_t* src, int sx, int sy, int sw, int sh, int spitch) {
    Bitmap16 from;
    from.Reference(sw, sh, spitch, const_cast<uint16_t*>(src));  // only read
    Grab(from, sx, sy);
}

void Bitmap16::Grab(const Bitmap16& src, int sx, int sy) {
    int dx = 0, dy = 0;
    int w = width_, h = height_;
    if (sx < 0) {
        dx -= sx;
        w += sx;
        sx = 0;
    }
    if (sy < 0) {
        dy -= sy;
        h += sy;
        sy = 0;
    }
    if (w > src.width_ - sx) w = src.width_ - sx;
    if (h > src.height_ - sy) h = src.height_ - sy;
    if (w <= 0 || h <= 0) return;
    src.Draw(sx, sy, w, h, *this, dx, dy, false);  // the rows copied
}

// The rows of a rectangle clipped by the right and bottom edges: fn(row's pixels, width, row number).
template <class F>
void Bitmap16::EachRow(int x, int y, int w, int h, F&& fn) {
    if (w > width_ - x) w = width_ - x;
    if (h > height_ - y) h = height_ - y;
    if (!w || !h) return;
    WithPixels([&](auto pixel) {
        using P = decltype(pixel);
        for (int r = 0; r < h; ++r) fn(Row<P>(x, y + r), w, h, r);
    });
}

void Bitmap16::FillRect(int x, int y, int w, int h, uint16_t color) {
    EachRow(x, y, w, h, [&](auto* p, int width, int, int) {
        for (int i = 0; i < width; ++i) p[i] = color;
    });
}

void Bitmap16::FillColour(int x, int y, int w, int h, uint16_t color) {
    EachRow(x, y, w, h, [&](auto* p, int width, int, int) {
        const auto c = res::FromColor565<std::remove_pointer_t<decltype(p)>>(color);
        for (int i = 0; i < width; ++i) p[i] = c;
    });
}

void Bitmap16::FrameRect(int x, int y, int w, int h, uint16_t color) {
    EachRow(x, y, w, h, [&](auto* p, int width, int height, int row) {
        const auto c = res::FromColor565<std::remove_pointer_t<decltype(p)>>(color);
        if (row == 0 || row == height - 1) {
            for (int i = 0; i < width; ++i) p[i] = c;
        } else {
            p[0] = c;
            p[width - 1] = c;
        }
    });
}

void Bitmap16::FrameInside(int x, int y, int w, int h, int thick, uint32_t rgb) {
    const auto fill = [&](int fx, int fy, int fw, int fh) {
        EachRow(fx, fy, fw, fh, [&](auto* p, int width, int, int) {
            using P = std::remove_pointer_t<decltype(p)>;
            P c;
            if constexpr (res::kDeepPixel<P>) c = res::kOpaque | rgb;
            else c = res::Narrow565(rgb);
            for (int i = 0; i < width; ++i) p[i] = c;
        });
    };
    const int sides = h - thick - thick;
    fill(x, y, w, thick);
    fill(x, y + thick, thick, sides);
    fill(x + w - thick, y + thick, thick, sides);
    fill(x, y + h - thick, w, thick);
}

void Bitmap16::Darken(int x, int y, int w, int h) {
    EachRow(x, y, w, h, [&](auto* p, int width, int, int) {
        const auto half = HalfMask<std::remove_pointer_t<decltype(p)>>();
        for (int i = 0; i < width; ++i) p[i] = res::HalfPixel(p[i], half);
    });
}

void Bitmap16::Darken(int x, int y, int w, int h, const res::Pcx8& mask, int sx, int sy) {
    const uint8_t* const from = mask.pixels.data() + mask.scanline * sy + sx;
    EachRow(x, y, w, h, [&](auto* p, int width, int, int row) {
        const auto half = HalfMask<std::remove_pointer_t<decltype(p)>>();
        const uint8_t* const maskRow = from + intptr_t(row) * mask.width;
        for (int i = 0; i < width; ++i)
            if (maskRow[i]) p[i] = res::HalfPixel(p[i], half);
    });
}

void Bitmap16::Colorize(int x, int y, int w, int h, uint16_t color) {
    // HD.True32 (HD_TC2.dll 0x020042a0) cuts the hue and the saturation to whole numbers and hands those over as the
    // bits of its float arguments: 0 and, for a full colour, the smallest float. The place turns grey.
    constexpr float kNone = 0;
    if (deep_) return Colorize(x, y, w, h, kNone, kNone);
    // Every named value is a float in memory; a chain of x87 operations keeps double precision until it is stored.
    const float red = static_cast<float>(color & masks.r) / static_cast<float>(masks.r);
    const float green = static_cast<float>(color & masks.g) / static_cast<float>(masks.g);
    const float blue = static_cast<float>(color & masks.b) / static_cast<float>(masks.b);
    float top = red > green ? red : green;
    if (top < blue) top = blue;
    float bottom = red > green ? green : red;
    if (bottom > blue) bottom = blue;
    const float saturation =
        top != 0.0 ? static_cast<float>((static_cast<double>(top) - bottom) / top) : 0.0f;
    float hue;
    if (saturation == 0.0) {
        hue = 0.0f;
    } else {
        const float span = top - bottom;
        if (red == top)
            hue = static_cast<float>((static_cast<double>(green) - blue) / span);
        else if (green == top)
            hue = static_cast<float>((static_cast<double>(blue) - red) / span + 2.0);
        else
            hue = static_cast<float>((static_cast<double>(red) - green) / span + 4.0);
        hue = hue * 60.0f;
        if (hue < 0.0) hue = hue + 360.0f;
    }
    hue = hue / 360.0f;
    Colorize(x, y, w, h, hue, saturation);
}

namespace {
// HD.True32's version (HD_TC2.dll 0x02004430): the original's formulas in double, but for one number that goes through a
// float after a row's first pixel.
void ColorizeDeepRow(uint32_t* p, int width, float hue, float saturation) {
    // A channel in its place to 31 bits: red comes out a little lower than green, green than blue.
    constexpr uint32_t kFull = uint32_t(INT_MAX);
    constexpr uint32_t kRed = kFull / res::kDeepRed, kGreen = kFull / res::kDeepGreen, kBlue = kFull / res::kDeepBlue;
    constexpr double kOne = 1, kSectors = 6;
    enum Sector { kRedYellow, kYellowGreen, kGreenCyan, kCyanBlue, kBlueMagenta, kMagentaRed };
    const double hue6 = double(hue) * kSectors, f = std::fmod(hue6, kOne), sat = saturation;
    const double low = kOne - sat, falling = kOne - f * sat;
    double rising = kOne - (kOne - f) * sat;
    const int sector = static_cast<int>(static_cast<float>(hue6));
    const auto whole = [](double v) { return static_cast<uint32_t>(static_cast<int64_t>(std::nearbyint(v))); };
    for (int i = 0; i < width; ++i) {
        uint32_t r = (p[i] & res::kDeepRed) * kRed, g = (p[i] & res::kDeepGreen) * kGreen, b = (p[i] & res::kDeepBlue) * kBlue;
        const double v = std::max({r, g, b});
        const uint32_t top = whole(v), bottom = whole(low * v), down = whole(falling * v), up = whole(rising * v);
        switch (sector) {
        case kRedYellow: r = top; g = up; b = bottom; break;
        case kYellowGreen: r = down; g = top; b = bottom; break;
        case kGreenCyan: r = bottom; g = top; b = up; break;
        case kCyanBlue: r = bottom; g = down; b = top; break;
        case kBlueMagenta: r = up; g = bottom; b = top; break;
        case kMagentaRed: r = top; g = bottom; b = down; break;
        default: break;
        }
        p[i] = (r / kRed & res::kDeepRed) | (g / kGreen & res::kDeepGreen) | (b / kBlue & res::kDeepBlue);
        rising = static_cast<float>(rising);
    }
}
}  // namespace

void Bitmap16::Colorize(int x, int y, int w, int h, float hue, float saturation) {
    if (deep_)
        return EachRow(x, y, w, h, [&](auto* p, int width, int, int) {
            if constexpr (sizeof(*p) == 4) ColorizeDeepRow(p, width, hue, saturation);
        });
    EachRow(x, y, w, h, [&](auto* p, int width, int, int) {
        using P = std::remove_pointer_t<decltype(p)>;
        const ChannelMasks m = MasksOf<P>();
        const uint32_t redNorm = static_cast<uint32_t>(INT_MAX) / m.r;
        const uint32_t greenNorm = static_cast<uint32_t>(INT_MAX) / m.g;
        const uint32_t blueNorm = static_cast<uint32_t>(INT_MAX) / m.b;
        // The loop invariants (the preheader of the inner loop).
        const float hue6 = hue * 6.0f;
        const float oneMinusSat = 1.0f - saturation;
        const int sector = static_cast<int>(hue6);
        for (int ix = 0; ix < width; ++ix) {
            uint32_t r = (p[ix] & m.r) * redNorm;
            uint32_t g = (p[ix] & m.g) * greenNorm;
            uint32_t b = (p[ix] & m.b) * blueNorm;
            const uint32_t max = (r > g ? r : g) > b ? (r > g ? r : g) : b;
            const float v = static_cast<float>(max);
            const float f = static_cast<float>(std::fmod(static_cast<double>(hue6), 1.0));
            const float pv = oneMinusSat * v;
            const float q = static_cast<float>((1.0 - static_cast<double>(f) * saturation) * v);
            const float t = static_cast<float>((1.0 - (1.0 - static_cast<double>(f)) * saturation) * v);
            switch (sector) {
            case 0: r = BiasedFtol(v); g = BiasedFtol(t); b = BiasedFtol(pv); break;
            case 1: r = BiasedFtol(q); g = BiasedFtol(v); b = BiasedFtol(pv); break;
            case 2: r = BiasedFtol(pv); g = BiasedFtol(v); b = BiasedFtol(t); break;
            case 3: r = BiasedFtol(pv); g = BiasedFtol(q); b = BiasedFtol(v); break;
            case 4: r = BiasedFtol(t); g = BiasedFtol(pv); b = BiasedFtol(v); break;
            case 5: r = BiasedFtol(v); g = BiasedFtol(pv); b = BiasedFtol(q); break;
            default: break;
            }
            p[ix] = P(((b / blueNorm) & m.b) | ((g / greenNorm) & m.g) | ((r / redNorm) & m.r));
        }
    });
}

void Bitmap16::Remap(int oldGreenBits) {
    if (deep_) return;
    for (int col = 0; col < width_; ++col) {
        for (int row = 0; row < height_; ++row) {
            uint16_t* pixel = Map(col, row);
            const uint32_t c = *pixel;
            if (oldGreenBits == 6) {
                const uint32_t argb = (((c & 0xf800) << 3 | (c & 0x7e0)) << 2 | (c & 0x1f)) << 3;
                *pixel = static_cast<uint16_t>(((argb >> 9) & 0x7c00) | ((argb >> 6) & 0x3e0) | ((argb >> 3) & 0x1f) |
                                               ((argb >> 16) & 0x8000));
            } else {
                const uint32_t argb = (((((c & 0xffff8000u) << 7 | (c & 0x7c00)) << 3) | (c & 0x3e0)) << 3 | (c & 0x1f)) << 3;
                *pixel = static_cast<uint16_t>(((argb >> 8) & 0xf800) | ((argb >> 5) & 0x7e0) | ((argb >> 3) & 0x1f));
            }
        }
    }
}

}  // namespace h3::ui
