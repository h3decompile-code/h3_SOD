#include "h3/ui/layer.h"

#include <algorithm>
#include <cmath>

#include "h3/res/pixel.h"
#include "h3/ui/sprite.h"

namespace h3::ui {

namespace {
constexpr int kGroundCount = 2;           // ReadFrame's
constexpr int kPasses = 2;                // along the rows, then along the columns
constexpr float kFullCover = 1.0f, kHalfPixel = 0.5f;
}  // namespace

Rgb FromDeep(uint32_t c) {
    constexpr uint32_t kChannel = 0xFF;
    return {float(c >> res::kDeepRedShift & kChannel), float(c >> res::kDeepGreenShift & kChannel), float(c & kChannel)};
}
uint32_t ToDeep(const Rgb& c) {
    const auto channel = [](float v) { return uint32_t(std::clamp(v, 0.0f, kFull) + 0.5f); };
    return res::DeepRgb(channel(c.r), channel(c.g), channel(c.b));
}
float Furthest(const Rgb& a, const Rgb& b) {
    return std::max({std::fabs(a.r - b.r), std::fabs(a.g - b.g), std::fabs(a.b - b.b)});
}
Rgb Mix(const Rgb& under, const Rgb& over, float k) {
    return {under.r + (over.r - under.r) * k, under.g + (over.g - under.g) * k, under.b + (over.b - under.b) * k};
}

// Drawn over two grounds: what is transparent differs there.
Layer ReadFrame(const res::Def& def, const res::BlendMasks& blend, int frame) {
    const int w = int(def.width), h = int(def.height);
    Layer out(w, h);
    constexpr uint32_t kGrounds[kGroundCount] = {res::DeepRgb(0, 0, 0), res::DeepRgb(255, 255, 255)};
    std::vector<uint32_t> drawn[kGroundCount];
    for (int i = 0; i < kGroundCount; ++i) {
        drawn[i].assign(size_t(w) * size_t(h), kGrounds[i]);
        Bitmap16 s;
        s.ReferenceBytes(w, h, w * int(sizeof(uint32_t)), reinterpret_cast<uint8_t*>(drawn[i].data()), true);
        SpriteDrawInterface(def, blend, frame, 0, 0, w, h, s, 0, 0, false);
    }
    for (size_t i = 0; i < out.rgb.size(); ++i) {
        constexpr uint32_t kColour = 0xFFFFFF;
        out.rgb[i] = FromDeep(drawn[0][i]);
        out.cover.v[i] = (drawn[0][i] & kColour) == (drawn[1][i] & kColour) ? kFullCover : 0;
    }
    return out;
}

Plane Blur(const Plane& p, float sigma) {
    constexpr float kReach = 3;  // in sigmas: what lies further weighs nothing
    const int reach = std::max(1, int(std::ceil(sigma * kReach)));
    std::vector<float> weight(size_t(reach) + 1);
    float sum = 0;
    for (int i = 0; i <= reach; ++i) {
        weight[size_t(i)] = std::exp(-float(i * i) / (sigma * sigma + sigma * sigma));
        sum += i ? weight[size_t(i)] + weight[size_t(i)] : weight[size_t(i)];
    }
    for (float& k : weight) k /= sum;
    Plane mid(p.w, p.h), out(p.w, p.h);
    for (int pass = 0; pass < kPasses; ++pass) {
        const Plane& from = pass ? mid : p;
        Plane& to = pass ? out : mid;
        for (int y = 0; y < p.h; ++y)
            for (int x = 0; x < p.w; ++x) {
                float v = 0;
                for (int i = -reach; i <= reach; ++i) {
                    const int sx = pass ? x : x + i, sy = pass ? y + i : y;
                    if (from.Has(sx, sy)) v += from.At(sx, sy) * weight[size_t(std::abs(i))];
                }
                to.At(x, y) = v;
            }
    }
    return out;
}
Plane Widen(const Plane& p, int by) {
    Plane mid(p.w, p.h), out(p.w, p.h);
    for (int pass = 0; pass < kPasses; ++pass) {
        const Plane& from = pass ? mid : p;
        Plane& to = pass ? out : mid;
        for (int y = 0; y < p.h; ++y)
            for (int x = 0; x < p.w; ++x) {
                float v = 0;
                for (int i = -by; i <= by; ++i) {
                    const int sx = pass ? x : x + i, sy = pass ? y + i : y;
                    if (from.Has(sx, sy)) v = std::max(v, from.At(sx, sy));
                }
                to.At(x, y) = v;
            }
    }
    return out;
}
Plane Placed(const Plane& p, int w, int h, int x, int y) {
    Plane out(w, h);
    for (int sy = 0; sy < p.h; ++sy)
        for (int sx = 0; sx < p.w; ++sx)
            if (out.Has(sx + x, sy + y)) out.At(sx + x, sy + y) = p.At(sx, sy);
    return out;
}

// Catmull-Rom, each colour weighed by its cover.
Layer Scaled(const Layer& p, float scale) {
    const auto cubic = [](float t) {
        t = std::fabs(t);
        if (t < 1) return 1.5f * t * t * t - 2.5f * t * t + 1;
        return t < 2 ? -0.5f * t * t * t + 2.5f * t * t - 4 * t + 2 : 0.0f;
    };
    constexpr int kAhead = 2;           // the pixels the curve reaches after the nearest
    constexpr float kNothing = 0.01f;
    Layer out(int(float(p.w) * scale + kHalfPixel), int(float(p.h) * scale + kHalfPixel));
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            const float fx = (float(x) + kHalfPixel) / scale - kHalfPixel, fy = (float(y) + kHalfPixel) / scale - kHalfPixel;
            const int bx = int(std::floor(fx)), by = int(std::floor(fy));
            Rgb c;
            float cover = 0;
            for (int j = by - 1; j <= by + kAhead; ++j)
                for (int i = bx - 1; i <= bx + kAhead; ++i) {
                    if (!p.cover.Has(i, j)) continue;
                    const float k = cubic(fx - float(i)) * cubic(fy - float(j)) * p.cover.At(i, j);
                    const Rgb& s = p.At(i, j);
                    c.r += s.r * k, c.g += s.g * k, c.b += s.b * k;
                    cover += k;
                }
            if (cover <= kNothing) continue;
            const auto level = [&](float v) { return std::clamp(v / cover, 0.0f, kFull); };
            out.At(x, y) = {level(c.r), level(c.g), level(c.b)};
            out.cover.At(x, y) = std::min(cover, kFullCover);
        }
    return out;
}

// The part of a layer that shows something.
Layer Cropped(const Layer& p) {
    constexpr float kSeen = 0.4f;
    int x0 = p.w, y0 = p.h, x1 = 0, y1 = 0;
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x)
            if (p.cover.At(x, y) > kSeen) x0 = std::min(x0, x), x1 = std::max(x1, x + 1), y0 = std::min(y0, y), y1 = std::max(y1, y + 1);
    if (x0 >= x1) return {};
    Layer out(x1 - x0, y1 - y0);
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) out.At(x, y) = p.At(x + x0, y + y0), out.cover.At(x, y) = p.cover.At(x + x0, y + y0);
    return out;
}

Layer ReadSurface(const Bitmap16& surface) {
    Layer out(surface.Width(), surface.Height());
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) out.At(x, y) = FromDeep(surface.PixelRgb(x, y)), out.cover.At(x, y) = 1;
    return out;
}

ScreenPicture::ScreenPicture(const Layer& l) : w(l.w), h(l.h), deep(Bitmap16::deep) {
    const auto fill = [&](auto pixel) {
        using P = decltype(pixel);
        pixels.resize(l.rgb.size() * sizeof(P));
        for (size_t i = 0; i < l.rgb.size(); ++i) {
            const uint32_t c = ToDeep(l.rgb[i]);
            if constexpr (res::kDeepPixel<P>) res::StorePixel(pixels.data() + i * sizeof(P), c);
            else res::StorePixel(pixels.data() + i * sizeof(P), res::Narrow565(c));
        }
    };
    if (deep) fill(uint32_t{});
    else fill(uint16_t{});
}

void ScreenPicture::Draw(Bitmap16& screen, int x, int y) const {
    if (!Fits(screen)) return;
    Bitmap16 picture;
    picture.ReferenceBytes(w, h, w * screen.PixelBytes(), const_cast<uint8_t*>(pixels.data()), deep);
    picture.Draw(0, 0, w, h, screen, x, y, false);
}

}  // namespace h3::ui
