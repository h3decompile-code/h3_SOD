#include "h3/ui/bitmap16.h"

#include <climits>
#include <cmath>
#include <cstring>

namespace h3::ui {

ChannelMasks Bitmap16::masks;

namespace {

// The inlined ftol of bitmap16.cpp: the double plus 1.5 * 2^52 keeps the integer, rounded to nearest even, in the low
// dword of the mantissa.
uint32_t BiasedFtol(float v) { return static_cast<uint32_t>(static_cast<int64_t>(std::nearbyint(static_cast<double>(v)))); }

}  // namespace

Bitmap16::Bitmap16(int w, int h) : width_(w), height_(h), pitch_(w * 2) {
    if (w && h) {
        owned_.assign(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
        map_ = owned_.data();
    }
}

void Bitmap16::Reference(int w, int h, int pitch, uint16_t* data) {
    owned_.clear();
    owned_.shrink_to_fit();
    width_ = w;
    height_ = h;
    pitch_ = pitch;
    map_ = data;
}

void Bitmap16::Draw(int sx, int sy, int sw, int sh, uint16_t* dst, int dx, int dy, int dw, int dh, int dpitch,
                    bool key) const {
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
    if (sw + dx > dw) sw = dw - dx;
    if (sh + dy > dh) sh = dh - dy;
    if (sw <= 0 || sh <= 0) return;
    const uint8_t* src = reinterpret_cast<const uint8_t*>(Map(sx, sy));
    uint8_t* out = reinterpret_cast<uint8_t*>(dst) + dy * dpitch + dx * 2;
    for (int row = 0; row < sh; ++row) {
        const uint16_t* in = reinterpret_cast<const uint16_t*>(src);
        uint16_t* o = reinterpret_cast<uint16_t*>(out);
        if (key) {
            for (int col = 0; col < sw; ++col)
                if (in[col] != 1) o[col] = in[col];
        } else {
            std::memcpy(o, in, static_cast<size_t>(sw) * 2);
        }
        src += pitch_;
        out += dpitch;
    }
}

void Bitmap16::Grab(const uint16_t* src, int sx, int sy, int sw, int sh, int spitch) {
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
    if (w > sw - sx) w = sw - sx;
    if (h > sh - sy) h = sh - sy;
    if (w <= 0 || h <= 0) return;
    uint8_t* d = reinterpret_cast<uint8_t*>(Map(dx, dy));
    const uint8_t* s = reinterpret_cast<const uint8_t*>(src) + sy * spitch + sx * 2;
    for (int row = 0; row < h; ++row) {
        std::memcpy(d, s, static_cast<size_t>(w) * 2);
        d += pitch_;
        s += spitch;
    }
}

void Bitmap16::FillRect(int x, int y, int w, int h, uint16_t color) {
    if (w > width_ - x) w = width_ - x;
    if (h > height_ - y) h = height_ - y;
    if (!w || !h) return;
    uint8_t* row = reinterpret_cast<uint8_t*>(Map(x, y));
    for (int r = 0; r < h; ++r, row += pitch_) {
        uint16_t* p = reinterpret_cast<uint16_t*>(row);
        for (int c = 0; c < w; ++c) p[c] = color;
    }
}

void Bitmap16::FrameRect(int x, int y, int w, int h, uint16_t color) {
    if (w > width_ - x) w = width_ - x;
    if (h > height_ - y) h = height_ - y;
    if (!w || !h) return;
    uint8_t* row = reinterpret_cast<uint8_t*>(Map(x, y));
    for (int r = 0; r < h; ++r, row += pitch_) {
        uint16_t* p = reinterpret_cast<uint16_t*>(row);
        if (r == 0 || r == h - 1) {
            for (int c = 0; c < w; ++c) p[c] = color;
        } else {
            p[0] = color;
            p[w - 1] = color;
        }
    }
}

void Bitmap16::Darken(int x, int y, int w, int h) {
    if (w > width_ - x) w = width_ - x;
    if (h > height_ - y) h = height_ - y;
    if (!w || !h) return;
    const uint32_t half = ((masks.r >> 1) & masks.r) | ((masks.g >> 1) & masks.g) | ((masks.b >> 1) & masks.b);
    uint8_t* row = reinterpret_cast<uint8_t*>(Map(x, y));
    for (int r = 0; r < h; ++r, row += pitch_) {
        uint16_t* p = reinterpret_cast<uint16_t*>(row);
        for (int c = 0; c < w; ++c) p[c] = static_cast<uint16_t>((p[c] >> 1) & half);
    }
}

void Bitmap16::Darken(int x, int y, int w, int h, const res::Pcx8& mask, int sx, int sy) {
    if (w > width_ - x) w = width_ - x;
    if (h > height_ - y) h = height_ - y;
    if (!w || !h) return;
    const uint32_t half = ((masks.r >> 1) & masks.r) | ((masks.g >> 1) & masks.g) | ((masks.b >> 1) & masks.b);
    const uint8_t* maskRow = mask.pixels.data() + mask.scanline * sy + sx;
    uint8_t* row = reinterpret_cast<uint8_t*>(Map(x, y));
    for (int r = 0; r < h; ++r, row += pitch_, maskRow += mask.width) {
        uint16_t* p = reinterpret_cast<uint16_t*>(row);
        for (int c = 0; c < w; ++c)
            if (maskRow[c]) p[c] = static_cast<uint16_t>((p[c] >> 1) & half);
    }
}

void Bitmap16::Colorize(int x, int y, int w, int h, uint16_t color) {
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

void Bitmap16::Colorize(int x, int y, int w, int h, float hue, float saturation) {
    if (w > width_ - x) w = width_ - x;
    if (h > height_ - y) h = height_ - y;
    if (!w || !h) return;
    const uint32_t redNorm = static_cast<uint32_t>(INT_MAX) / masks.r;
    const uint32_t greenNorm = static_cast<uint32_t>(INT_MAX) / masks.g;
    const uint32_t blueNorm = static_cast<uint32_t>(INT_MAX) / masks.b;
    uint8_t* row = reinterpret_cast<uint8_t*>(Map(x, y));
    for (int iy = 0; iy < h; ++iy, row += pitch_) {
        uint16_t* p = reinterpret_cast<uint16_t*>(row);
        // The loop invariants (the preheader of the inner loop).
        const float hue6 = hue * 6.0f;
        const float oneMinusSat = 1.0f - saturation;
        const int sector = static_cast<int>(hue6);
        for (int ix = 0; ix < w; ++ix) {
            uint32_t r = (p[ix] & masks.r) * redNorm;
            uint32_t g = (p[ix] & masks.g) * greenNorm;
            uint32_t b = (p[ix] & masks.b) * blueNorm;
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
            p[ix] = static_cast<uint16_t>(((b / blueNorm) & masks.b) | ((g / greenNorm) & masks.g) |
                                          ((r / redNorm) & masks.r));
        }
    }
}

void Bitmap16::Remap(int oldGreenBits) {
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
