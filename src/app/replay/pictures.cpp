#include "app/replay/pictures.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

#include "app/app.h"
#include "h3/game/database.h"
#include "h3/res/def.h"
#include "h3/ui/sprite.h"

namespace app::replay {

using h3::ui::Bitmap16;

namespace {

constexpr int kFull = 255;
constexpr uint32_t Red(uint32_t c) { return c >> 16 & 0xff; }
constexpr uint32_t Green(uint32_t c) { return c >> 8 & 0xff; }
constexpr uint32_t Blue(uint32_t c) { return c & 0xff; }
constexpr uint32_t Make(uint32_t a, uint32_t r, uint32_t g, uint32_t b) { return a << 24 | r << 16 | g << 8 | b; }

// What `draw` leaves on a black and on a white ground tells the colour and how much of the ground it hides.
Picture Taken(int w, int h, const std::function<void(Bitmap16&)>& draw) {
    Bitmap16 black(w, h), white(w, h);
    black.FillColour(0, 0, w, h, 0);
    white.FillColour(0, 0, w, h, 0xffff);
    const int ground = std::max(1, int(Green(white.PixelRgb(0, 0))));  // the surface's white: not always 255
    draw(black);
    draw(white);
    Picture p{w, h, std::vector<uint32_t>(size_t(w) * size_t(h))};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint32_t on = black.PixelRgb(x, y), off = white.PixelRgb(x, y);
            const int alpha = std::min(kFull, std::max(0, kFull - (int(Green(off)) - int(Green(on))) * kFull / ground));
            p.pixels[size_t(y) * size_t(w) + size_t(x)] = uint32_t(alpha) << 24 | on;
        }
    return p;
}

Picture Trimmed(const Picture& p) {
    int left = p.w, top = p.h, right = 0, bottom = 0;
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x)
            if (p.pixels[size_t(y * p.w + x)] >> 24)
                left = std::min(left, x), top = std::min(top, y), right = std::max(right, x + 1),
                bottom = std::max(bottom, y + 1);
    if (left >= right) return p;
    Picture out{right - left, bottom - top, {}};
    for (int y = top; y < bottom; ++y)
        out.pixels.insert(out.pixels.end(), p.pixels.begin() + y * p.w + left, p.pixels.begin() + y * p.w + right);
    return out;
}

// Scaled down with each pixel the mean of what it covers; never up.
Picture Fitted(const Picture& p, int w, int h) {
    const double scale = std::min({1.0, double(w) / p.w, double(h) / p.h});
    if (scale == 1.0) return p;
    Picture out{std::max(1, int(std::lround(p.w * scale))), std::max(1, int(std::lround(p.h * scale))), {}};
    out.pixels.resize(size_t(out.w) * size_t(out.h));
    const double sx = double(p.w) / out.w, sy = double(p.h) / out.h;
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            std::array<double, 4> sum{};
            for (int v = int(y * sy); v < std::min<double>(p.h, (y + 1) * sy); ++v)
                for (int u = int(x * sx); u < std::min<double>(p.w, (x + 1) * sx); ++u) {
                    const double part = (std::min(u + 1.0, (x + 1) * sx) - std::max<double>(u, x * sx)) *
                                        (std::min(v + 1.0, (y + 1) * sy) - std::max<double>(v, y * sy));
                    const uint32_t c = p.pixels[size_t(v * p.w + u)];
                    for (size_t k = 0; k < sum.size(); ++k) sum[k] += part * (c >> (24 - 8 * k) & 0xff);
                }
            const auto mean = [&](size_t k) { return uint32_t(std::min(255.0, sum[k] / (sx * sy) + 0.5)); };
            out.pixels[size_t(y * out.w + x)] = Make(mean(0), mean(1), mean(2), mean(3));
        }
    return out;
}

struct Spot {
    double x, y;
};
using Shape = std::vector<Spot>;  // in a square of side 1

bool Inside(const Shape& s, double x, double y) {
    bool in = false;
    for (size_t i = 0, j = s.size() - 1; i < s.size(); j = i++)
        if ((s[i].y > y) != (s[j].y > y) && x < (s[j].x - s[i].x) * (y - s[i].y) / (s[j].y - s[i].y) + s[i].x) in = !in;
    return in;
}

Shape Box(double x, double y, double w, double h) { return {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}}; }
Shape Right(double x, double w) { return {{x, 0.15}, {x + w, 0.5}, {x, 0.85}}; }
Shape Mirrored(Shape s) {
    for (Spot& p : s) p.x = 1 - p.x;
    return s;
}

constexpr double kWhole = 6.283185307179586;
// A part of a ring, from the angle `from` to `to` (0 is right, on goes down).
std::vector<Shape> Ring(double cx, double cy, double inner, double outer, double from, double to) {
    constexpr int kParts = 24;
    std::vector<Shape> all;
    const auto at = [&](double r, double a) { return Spot{cx + r * std::cos(a), cy + r * std::sin(a)}; };
    for (int i = 0; i < kParts; ++i) {
        const double a = from + (to - from) * i / kParts, b = from + (to - from) * (i + 1) / kParts;
        all.push_back({at(inner, a), at(outer, a), at(outer, b), at(inner, b)});
    }
    return all;
}

constexpr double kHeadAt = 0.28, kHead = 0.24;
constexpr Spot kShoulders[] = {{0.08, 0.94}, {0.14, 0.66}, {0.32, 0.56}, {0.68, 0.56}, {0.86, 0.66}, {0.92, 0.94}};
constexpr Spot kCrown[] = {{0.04, 0.24}, {0.28, 0.5}, {0.5, 0.1}, {0.72, 0.5}, {0.96, 0.24}, {0.86, 0.74}, {0.14, 0.74}};
constexpr Spot kCrownFoot[] = {{0.14, 0.8}, {0.86, 0.8}, {0.86, 0.92}, {0.14, 0.92}};

std::vector<Shape> Shapes(Sign s) {
    const auto mirrored = [](std::vector<Shape> all) {
        for (Shape& one : all) one = Mirrored(one);
        return all;
    };
    constexpr double kBar = 0.13, kNear = 0.02, kHalf = 0.5, kStem = 0.32;
    switch (s) {
    case Sign::kPlay: return {Right(0.2, 0.68)};
    case Sign::kPause: return {Box(0.2, 0.15, 0.22, 0.7), Box(0.58, 0.15, 0.22, 0.7)};
    case Sign::kNext: return {Right(0.18, 0.5), Box(0.7, 0.15, kBar, 0.7)};
    case Sign::kBack: return mirrored(Shapes(Sign::kNext));
    case Sign::kEnd: return {Right(0.02, 0.4), Right(0.4, 0.4), Box(0.83, 0.15, kBar, 0.7)};
    case Sign::kStart: return mirrored(Shapes(Sign::kEnd));
    case Sign::kRoundNext: return {Right(0.08, 0.42), Right(0.5, 0.42)};
    case Sign::kRoundBack: return mirrored(Shapes(Sign::kRoundNext));
    case Sign::kClose:
        return {{{0.12, 0.24}, {0.24, 0.12}, {0.88, 0.76}, {0.76, 0.88}},
                {{0.76, 0.12}, {0.88, 0.24}, {0.24, 0.88}, {0.12, 0.76}}};
    case Sign::kFold: return {Box(0.15, 0.42, 0.7, 0.16)};
    case Sign::kUnfold: return {Box(0.15, 0.15, 0.7, 0.14), Box(0.15, 0.71, 0.7, 0.14), Box(0.15, 0.15, 0.14, 0.7),
                                Box(0.71, 0.15, 0.14, 0.7)};
    case Sign::kSettings: {
        // A cog: its teeth are boxes turned around the middle, the hole is left by the ring's parts.
        std::vector<Shape> all;
        constexpr int kTeeth = 8;
        constexpr double kTurn = 6.283185307179586 / kTeeth, kInner = 0.17, kOuter = 0.33, kTip = 0.48;
        const auto at = [](double r, double a) { return Spot{0.5 + r * std::cos(a), 0.5 + r * std::sin(a)}; };
        for (int i = 0; i < kTeeth; ++i) {
            const double a = i * kTurn;
            all.push_back({at(kInner, a), at(kOuter, a), at(kOuter, a + kTurn), at(kInner, a + kTurn)});
            all.push_back({at(kInner + 0.1, a - kTurn / 4), at(kTip, a - kTurn / 5), at(kTip, a + kTurn / 5),
                           at(kInner + 0.1, a + kTurn / 4)});
        }
        return all;
    }
    case Sign::kExit: {  // an arrow out of a door
        constexpr double kEdge = 0.06, kWall = 0.12, kTall = 0.88, kWide = 0.5, kSill = 0.82;                       // the door's frame
        constexpr double kOpenSide = 0.44, kStub = 0.2, kStubLow = 0.74;                                           // what is left of its open side
        constexpr double kShaft = 0.28, kShaftTop = 0.42, kShaftLong = 0.4, kShaftThick = 0.16;                    // the arrow
        constexpr double kHead = 0.62, kHeadTop = 0.2, kHeadLow = 0.8, kTip = 0.98;
        return {Box(kEdge, kEdge, kWall, kTall), Box(kEdge, kEdge, kWide, kWall), Box(kEdge, kSill, kWide, kWall), Box(kOpenSide, kEdge, kWall, kStub),
                Box(kOpenSide, kStubLow, kWall, kStub), Box(kShaft, kShaftTop, kShaftLong, kShaftThick), {{kHead, kHeadTop}, {kTip, kHalf}, {kHead, kHeadLow}}};
    }
    case Sign::kEnter:  // an arrow into a door
        return {Box(0.78, 0.08, 0.12, 0.84), Box(0.5, 0.08, 0.4, 0.12), Box(0.5, 0.8, 0.4, 0.12),
                Box(0.05, 0.43, 0.34, 0.14), {{0.36, 0.22}, {0.68, 0.5}, {0.36, 0.78}}};
    case Sign::kComment:  // a bubble with lines
        return {Box(0.05, 0.12, 0.9, 0.12), Box(0.05, 0.6, 0.9, 0.12), Box(0.05, 0.12, 0.1, 0.6),
                Box(0.85, 0.12, 0.1, 0.6),  Box(0.25, 0.33, 0.5, 0.08), Box(0.25, 0.46, 0.38, 0.08),
                {{0.2, 0.7}, {0.48, 0.7}, {0.2, 0.96}}};
    case Sign::kMore: return {Box(0.2, 0.43, 0.6, 0.14), Box(0.43, 0.2, 0.14, 0.6)};
    case Sign::kLess: return {Box(0.2, 0.43, 0.6, 0.14)};
    case Sign::kMap:  // a sheet folded in three
        return {{{0.04, 0.24}, {0.32, 0.12}, {0.32, 0.78}, {0.04, 0.9}},
                {{0.37, 0.12}, {0.63, 0.24}, {0.63, 0.9}, {0.37, 0.78}},
                {{0.68, 0.24}, {0.96, 0.12}, {0.96, 0.78}, {0.68, 0.9}}};
    case Sign::kPlayOn: {
        std::vector<Shape> all = Ring(0.5, 0.5, 0.38, 0.48, 0, kWhole);
        all.push_back({{0.38, 0.28}, {0.74, 0.5}, {0.38, 0.72}});
        return all;
    }
    case Sign::kSwap:  // two arrows, there and back
        return {Box(0.06, 0.25, 0.56, 0.12), {{0.6, 0.1}, {0.94, 0.31}, {0.6, 0.52}},
                Box(0.38, 0.63, 0.56, 0.12), {{0.4, 0.48}, {0.06, 0.69}, {0.4, 0.9}}};
    case Sign::kFlag: return {Box(0.14, 0.06, 0.1, 0.9), {{0.24, 0.1}, {0.92, 0.32}, {0.24, 0.58}}};
    case Sign::kPencil:
        return {{{0.7, 0.06}, {0.94, 0.3}, {0.38, 0.86}, {0.14, 0.62}}, {{0.1, 0.68}, {0.32, 0.9}, {0.04, 0.96}}};
    case Sign::kQuestion: {
        std::vector<Shape> all = Ring(0.5, 0.32, 0.15, 0.29, 0.5 * kWhole, 1.1 * kWhole);
        all.push_back({{0.6, 0.5}, {0.72, 0.52}, {0.57, 0.68}, {0.43, 0.68}, {0.43, 0.55}});
        all.push_back(Box(0.43, 0.8, 0.15, 0.15));
        return all;
    }
    case Sign::kFollow: {
        std::vector<Shape> all = Ring(0.5, 0.5, 0.3, 0.4, 0, kWhole);
        for (const Shape& s1 : {Box(0.42, 0.42, 0.16, 0.16), Box(0.45, 0.0, 0.1, 0.2), Box(0.45, 0.8, 0.1, 0.2),
                                Box(0.0, 0.45, 0.2, 0.1), Box(0.8, 0.45, 0.2, 0.1)})
            all.push_back(s1);
        return all;
    }
    case Sign::kSummary:
        return {Box(0.12, 0.18, 0.76, 0.12), Box(0.12, 0.44, 0.76, 0.12), Box(0.12, 0.7, 0.46, 0.12)};
    case Sign::kSwords: {
        const std::vector<Shape> one = {{{0.86, 0.02}, {0.98, 0.14}, {0.34, 0.78}, {0.22, 0.66}},
                                        {{0.12, 0.56}, {0.44, 0.88}, {0.36, 0.96}, {0.04, 0.64}},
                                        {{0.14, 0.76}, {0.24, 0.86}, {0.1, 1.0}, {0.0, 0.9}}};
        std::vector<Shape> all = one;
        for (const Shape& s1 : one) all.push_back(Mirrored(s1));
        return all;
    }
    case Sign::kRight: return {{{0.25, 0.08}, {0.8, 0.5}, {0.25, 0.92}}};
    case Sign::kLeft: return mirrored(Shapes(Sign::kRight));
    case Sign::kDown: return {{{0.08, 0.25}, {0.92, 0.25}, {0.5, 0.8}}};
    case Sign::kUp: return {{{0.08, 0.75}, {0.92, 0.75}, {0.5, 0.2}}};
    case Sign::kApart:
        return {Box(0.42, 0.38, 0.16, 0.24), Box(0.28, 0.45, 0.44, 0.1), {{0.3, 0.24}, {0.3, 0.76}, {0.02, 0.5}}, {{0.7, 0.24}, {0.7, 0.76}, {0.98, 0.5}}};
    case Sign::kTogether:
        return {Box(0.42, 0.18, 0.16, 0.64), Box(0.0, 0.44, 0.16, 0.12), Box(0.84, 0.44, 0.16, 0.12), {{0.12, 0.24}, {0.12, 0.76}, {0.38, 0.5}}, {{0.88, 0.24}, {0.88, 0.76}, {0.62, 0.5}}};
    case Sign::kChange: {
        std::vector<Shape> all = Shapes(Sign::kQuestion);
        for (Shape& one : all)
            for (Spot& p : one) p = {0.5 + (p.x - 0.5) * 0.7, 0.5 + (p.y - 0.5) * 0.7};
        for (const Shape& one : Ring(0.5, 0.5, 0.42, 0.5, 0, kWhole)) all.push_back(one);
        return all;
    }
    case Sign::kScales:
        return {Box(0.46, 0.08, 0.08, 0.8), Box(0.12, 0.16, 0.76, 0.08), Box(0.3, 0.84, 0.4, 0.1),
                {{0.0, 0.56}, {0.4, 0.56}, {0.3, 0.72}, {0.1, 0.72}}, {{0.6, 0.56}, {1.0, 0.56}, {0.9, 0.72}, {0.7, 0.72}},
                {{0.16, 0.22}, {0.24, 0.22}, {0.07, 0.56}, {0.0, 0.56}}, {{0.16, 0.22}, {0.24, 0.22}, {0.4, 0.56}, {0.33, 0.56}},
                {{0.76, 0.22}, {0.84, 0.22}, {0.67, 0.56}, {0.6, 0.56}}, {{0.76, 0.22}, {0.84, 0.22}, {1.0, 0.56}, {0.93, 0.56}}};
    case Sign::kArrowUp: return {{{kNear, kHalf}, {kHalf, kNear}, {1 - kNear, kHalf}}, Box(kStem, kHalf - kNear, 1 - 2 * kStem, kHalf)};
    case Sign::kArrowDown: {
        std::vector<Shape> all = Shapes(Sign::kArrowUp);
        for (Shape& one : all)
            for (Spot& p : one) p.y = 1 - p.y;
        return all;
    }
    case Sign::kUpgrade: {
        constexpr double kFall = 0.36, kThick = 0.24, kSecond = 0.4;
        const auto angle = [](double y) { return Shape{{kHalf, y}, {1 - kNear, y + kFall}, {1 - kNear, y + kFall + kThick}, {kHalf, y + kThick}, {kNear, y + kFall + kThick}, {kNear, y + kFall}}; };
        return {angle(0), angle(kSecond)};
    }
    case Sign::kTroops: {
        std::vector<Shape> all = Ring(kHalf, kHeadAt, 0, kHead, 0, kWhole);
        all.emplace_back(std::begin(kShoulders), std::end(kShoulders));
        return all;
    }
    case Sign::kArtifacts: return {{std::begin(kCrown), std::end(kCrown)}, {std::begin(kCrownFoot), std::end(kCrownFoot)}};
    case Sign::kEvent: return {{{0.36, 0.06}, {0.64, 0.06}, {0.57, 0.64}, {0.43, 0.64}}, Box(0.41, 0.76, 0.18, 0.18)};
    }
    return {};
}

Picture Drawn(const std::vector<Shape>& shapes, int size, uint32_t rgb) {
    constexpr int kSamples = 5;
    Picture p{size, size, std::vector<uint32_t>(size_t(size) * size_t(size))};
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            int hits = 0;
            for (int v = 0; v < kSamples; ++v)
                for (int u = 0; u < kSamples; ++u) {
                    const double px = (x + (u + 0.5) / kSamples) / size, py = (y + (v + 0.5) / kSamples) / size;
                    hits += std::any_of(shapes.begin(), shapes.end(), [&](const Shape& s) { return Inside(s, px, py); });
                }
            const uint32_t a = uint32_t(kFull * hits / (kSamples * kSamples));
            p.pixels[size_t(y * size + x)] = Make(a, Red(rgb) * a / kFull, Green(rgb) * a / kFull, Blue(rgb) * a / kFull);
        }
    return p;
}

}  // namespace

void Picture::Draw(Bitmap16& to, int x0, int y0) const {
    for (int y = std::max(0, -y0); y < h && y0 + y < to.Height(); ++y)
        for (int x = std::max(0, -x0); x < w && x0 + x < to.Width(); ++x) {
            const uint32_t c = pixels[size_t(y * w + x)], a = c >> 24;
            if (!a) continue;
            const uint32_t under = a == kFull ? 0 : to.PixelRgb(x0 + x, y0 + y), rest = kFull - a;
            const uint32_t r = Red(c) + Red(under) * rest / kFull, g = Green(c) + Green(under) * rest / kFull,
                           b = Blue(c) + Blue(under) * rest / kFull;
            if (to.Deep())
                *to.Row<uint32_t>(x0 + x, y0 + y) = Make(0, std::min(r, 255u), std::min(g, 255u), std::min(b, 255u));
            else
                to.SetPixel(x0 + x, y0 + y,
                            uint16_t(std::min(r, 255u) >> 3 << 11 | std::min(g, 255u) >> 2 << 5 | std::min(b, 255u) >> 3));
        }
}

const Picture& Pictures::Def(const char* name, int frame, int w, int h, bool trim) {
    const auto [at, fresh] = all_.try_emplace({name, frame, w, h});
    if (!fresh) return at->second;
    const h3::res::Def* d = app_.ui.GetSprite(name);
    if (!d || frame < 0 || frame >= h3::ui::SpriteFrames(*d, 0)) return at->second;
    Picture p = Taken(int(d->width), int(d->height), [&](Bitmap16& to) {
        h3::ui::SpriteDraw(*d, app_.ui.blend, 0, frame, 0, 0, to.Width(), to.Height(), to, 0, 0, false, true);
    });
    return at->second = Fitted(trim ? Trimmed(p) : p, w, h);
}

const Picture& Pictures::Object(const std::string& def, int w, int h) {
    const auto [at, fresh] = all_.try_emplace({"map " + def, 0, w, h});
    if (!fresh) return at->second;
    const h3::res::Def* d = app_.ui.GetSprite(def.c_str());
    if (!d || h3::ui::SpriteFrames(*d, 0) < 1) return at->second;
    Picture p = Taken(int(d->width), int(d->height), [&](Bitmap16& to) {
        h3::ui::SpriteDraw(*d, app_.ui.blend, 0, 0, 0, 0, to.Width(), to.Height(), to, 0, 0, false, true);
    });
    for (uint32_t& c : p.pixels)  // the shadow: black that lets the ground through
        if ((c >> 24) < 0xf0 && !(c & 0xf8fcf8)) c = 0;
    return at->second = Fitted(Trimmed(p), w, h);
}

const Picture& Pictures::Pcx(const std::string& name, int w, int h) {
    const auto [at, fresh] = all_.try_emplace({name, -1, w, h});
    if (!fresh) return at->second;
    const h3::res::Pcx8Resource* p = app_.ui.GetBitmap816(name.c_str());
    if (!p) return at->second;
    return at->second = Fitted(Taken(p->pcx.width, p->pcx.height,
                                     [&](Bitmap16& to) {
                                         h3::ui::DrawPcx8(p->pcx, 0, 0, p->pcx.width, p->pcx.height, to, 0, 0, false);
                                     }),
                               w, h);
}

const Picture& Pictures::Of(Sign s, int size, uint32_t rgb) {
    const auto [at, fresh] = all_.try_emplace({"sign", int(s), size, int(rgb)});
    if (fresh) at->second = Drawn(Shapes(s), size, rgb);
    return at->second;
}

const Picture& Pictures::Hero(int hero, int w, int h) {
    static const Picture kNone;
    const auto& heroes = app_.state.game.heroes;
    if (hero < 0 || size_t(hero) >= heroes.size()) return kNone;
    return Pcx(h3::game::HeroPortraitName(app_.data.early.db, heroes[size_t(hero)].picture, false), w, h);
}

const Picture& Pictures::Creature(int type, int w, int h) {
    constexpr int kFirst = 2;  // two empty frames before the creatures'
    return Def("cprsmall.def", type + kFirst, w, h);
}

const Picture& Pictures::Deed(const Entry& e, int size) {
    static constexpr uint32_t kGoldRgb = 0xF0D070, kRedRgb = 0xF05030;
    constexpr int kGoldFrame = 6, kGrail = 2, kBallista = 4, kSpellBook = 0, kExperienceFrame = 4;
    const auto sign = [&](Sign s, uint32_t rgb = kGoldRgb) -> const Picture& { return Of(s, size - 4, rgb); };
    // What it was about, where one thing says it: the first of that sort.
    const auto about = [&](int what, int otherwise) {
        for (const Entry::Got& g : e.got)
            if (g.what == what) return g.sub;
        return otherwise;
    };
    constexpr int kFreedFrame = 2, kBoatFrame = 6, kAnchorFrame = 7;  // of the game's pointers over the map
    switch (e.what) {
    case Entry::kDismissed:
    case Entry::kHeroDismissed: return sign(Sign::kClose, kRedRgb);
    case Entry::kUpgraded: return sign(Sign::kUp);
    case Entry::kRecruited:
    case Entry::kJoined: return sign(Sign::kMore);
    case Entry::kFreed: return Def("cradvntr.def", kFreedFrame, size, size, true);
    case Entry::kMachine: return Def("artifact.def", about(Entry::kArtifact, kBallista), size, size);
    case Entry::kBook: return Def("artifact.def", kSpellBook, size, size);
    case Entry::kPrepared: return sign(Sign::kSwap);
    case Entry::kBoat: return Def("cradvntr.def", kBoatFrame, size, size, true);
    case Entry::kAnchor: return Def("cradvntr.def", kAnchorFrame, size, size, true);
    case Entry::kTrade: return sign(Sign::kScales);
    case Entry::kGift: return sign(Sign::kEnter);
    case Entry::kArtifactBought:
    case Entry::kArtifactSold:
    case Entry::kTroopsSold: return sign(Sign::kScales);
    case Entry::kSacrifice: return Object("AvXAltar.def", size + 6, size);
    case Entry::kTownGift: return e.sub == 1 ? Def("artifact.def", kSpellBook, size, size) : Def("pskil32.def", about(Entry::kSkill, kExperienceFrame), size, size);
    case Entry::kLearned:
    case Entry::kLevel: return Def("pskil32.def", kExperienceFrame, size, size);
    case Entry::kTransformed: return Creature(about(Entry::kTroops, e.sub), size, size);
    case Entry::kDig: return Def("artifact.def", kGrail, size, size);
    case Entry::kSleep: return sign(e.sub ? Sign::kPause : Sign::kPlay);
    case Entry::kGate: return Def("cradvntr.def", 3, size, size, true);
    case Entry::kGarrison: return sign(Sign::kEnter);
    case Entry::kIncome: return Def("resource.def", kGoldFrame, size, size, true);
    case Entry::kChanged: return sign(Sign::kChange, kRedRgb);
    default: return Def("cradvntr.def", 9, size, size, true);
    }
}

}  // namespace app::replay
