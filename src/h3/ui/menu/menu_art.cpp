#include "h3/ui/menu/menu_art.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

#include "h3/ui/layer.h"
#include "h3/ui/sprite.h"

namespace h3::ui::menu {

namespace {

constexpr const char* kSkills = "secsk82.def";
constexpr int kFirstSkillFrame = 3;  // the frames before it are the empty slot's
constexpr const char* kAnyButton = "mmenuqt.def";

// What the entries are made with; measured on the original's (mmenu*.def against GamSelBk.pcx).
constexpr float kEmblemScale = 1.1f;
constexpr int kMargin = 12;                      // room for the shadow and the glow
constexpr int kPressedX = -3, kPressedY = 3;     // where the original's pressed frames stand
constexpr int kLetterSize = 26, kLetterSpacing = 1;
constexpr int kTitleSize = 30, kTitleSpacing = 2;
constexpr float kLettersAt = 0.54f;              // the letters' middle in the emblem's height

constexpr float kFullCover = 1.0f, kHalf = 0.5f;

int Middle(int outer, int inner) { return (outer - inner) / 2; }

// A shadow or a glow: how much wider than the picture, how soft, how strong, how far aside.
struct Halo {
    int widen;
    float soft, strength;
    int dx = 0, dy = 0;
};
constexpr Halo kEmblemShadow{0, 3, 1.2f, 2, 3};
constexpr Halo kLitGlow{4, 2.6f, 0.75f};
constexpr Halo kLettersWideShadow{2, 4, 0.75f}, kLettersShadow{0, 1.6f, 2.4f, 1, 2};
constexpr Halo kTitleGlow{3, 4, 0.85f}, kTitleOutline{0, 1, 1.1f};

// The original's gold from the capitals' top to their foot.
Rgb Gold(float t) {
    struct Stop {
        float at;
        Rgb colour;
    };
    static constexpr Stop kStops[] = {{0.0f, {204, 154, 18}},  {0.3f, {230, 194, 62}},  {0.55f, {255, 255, 208}},
                                      {0.78f, {226, 212, 164}}, {1.0f, {154, 130, 82}}};
    t = std::clamp(t, 0.0f, kFullCover);
    for (size_t i = 1; i < std::size(kStops); ++i)
        if (t <= kStops[i].at)
            return Mix(kStops[i - 1].colour, kStops[i].colour, (t - kStops[i - 1].at) / (kStops[i].at - kStops[i - 1].at));
    return kStops[std::size(kStops) - 1].colour;
}

Layer GoldLetters(const LetterMask& m, int size) {
    constexpr float kEdge = 0.86f, kInside = 0.28f;  // the letters' edge is darker than their middle
    Layer out(m.w, m.h);
    const float cap = float(size) * kCapHeight;
    for (int y = 0; y < m.h; ++y)
        for (int x = 0; x < m.w; ++x) {
            const auto cover = [&](int i, int j) {
                return i >= 0 && j >= 0 && i < m.w && j < m.h ? float(m.cover[size_t(j) * size_t(m.w) + size_t(i)]) / kFull : 0.0f;
            };
            float inside = 1;
            for (int j = -1; j <= 1; ++j)
                for (int i = -1; i <= 1; ++i) inside = std::min(inside, cover(x + i, y + j));
            const Rgb gold = Gold((float(y) + 0.5f - (float(m.baseline) - cap)) / cap);
            const float k = kEdge + kInside * inside;
            out.At(x, y) = {std::min(gold.r * k, kFull), std::min(gold.g * k, kFull), std::min(gold.b * k, kFull)};
            out.cover.At(x, y) = cover(x, y);
        }
    return out;
}

// What is painted over the background, bottom to top.
class Painting {
public:
    explicit Painting(Layer ground) : ground_(std::move(ground)), touched_(ground_.w, ground_.h) {}
    void Paint(const Plane& cover, const Rgb& colour, float strength) {
        for (int y = 0; y < ground_.h; ++y)
            for (int x = 0; x < ground_.w; ++x) Put(x, y, colour, std::min(cover.At(x, y) * strength, kFullCover));
    }
    // `picture` with its corner at (x, y), its halo painted under it.
    void Paint(const Halo& halo, const Plane& picture, int x, int y, const Rgb& colour) {
        const Plane placed = Placed(picture, ground_.w, ground_.h, x + halo.dx, y + halo.dy);
        Paint(Blur(halo.widen ? Widen(placed, halo.widen) : placed, halo.soft), colour, halo.strength);
    }
    void Paint(const Layer& l, int dx, int dy) {
        for (int y = 0; y < l.h; ++y)
            for (int x = 0; x < l.w; ++x)
                if (ground_.cover.Has(x + dx, y + dy)) Put(x + dx, y + dy, l.At(x, y), l.cover.At(x, y));
    }
    const Layer& Result() const { return ground_; }
    bool Touched(size_t i) const { return touched_.v[i] > 0; }

private:
    void Put(int x, int y, const Rgb& c, float k) {
        constexpr float kLeast = 1.0f / 64;
        if (k < kLeast) return;
        ground_.At(x, y) = Mix(ground_.At(x, y), c, k);
        touched_.At(x, y) = 1;
    }
    Layer ground_;
    Plane touched_;
};

}  // namespace

struct MenuArt::Impl {
    Ui& ui;
    const res::Pcx16Resource& background;
    LetterMaker letters;
    res::Def* skills = nullptr;
    std::vector<uint32_t> leather;  // of the skills' frames, their pixels without an emblem

    Layer Ground(int x, int y, int w, int h) const {
        Layer out(w, h);
        const bool deep = background.deep.size() == size_t(background.width) * size_t(background.height);
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i) {
                const int sx = std::clamp(x + i, 0, background.width - 1), sy = std::clamp(y + j, 0, background.height - 1);
                const size_t at = size_t(sy) * size_t(background.width) + size_t(sx);
                out.At(i, j) = FromDeep(deep ? background.deep[at] : res::Widen565(background.pixels[at]));
                out.cover.At(i, j) = 1;
            }
        return out;
    }

    // The leather under the emblems: at each pixel the colour most frames have; where few show it, the one of them
    // nearest to the leather around.
    void FindLeather() {
        const int w = int(skills->width), h = int(skills->height), frames = SpriteFrames(*skills, 0);
        std::vector<Layer> all;
        for (int f = kFirstSkillFrame; f < frames; ++f) all.push_back(ReadFrame(*skills, ui.blend, f));
        constexpr int kSureCount = 20, kReach = 6, kEnoughAround = 8, kRounds = 4;
        constexpr float kFar = 30, kFarWeight = 0.4f;
        leather.assign(size_t(w) * size_t(h), 0);
        std::vector<uint8_t> sure(leather.size());
        std::vector<std::vector<std::pair<uint32_t, int>>> colours(leather.size());
        for (size_t i = 0; i < leather.size(); ++i) {
            std::vector<uint32_t> seen;
            for (const Layer& l : all) seen.push_back(ToDeep(l.rgb[i]));
            std::sort(seen.begin(), seen.end());
            int best = 0;
            for (uint32_t c : seen) {
                if (colours[i].empty() || colours[i].back().first != c) colours[i].push_back({c, 0});
                if (++colours[i].back().second > best) best = colours[i].back().second, leather[i] = c;
            }
            sure[i] = best >= kSureCount;
        }
        for (int round = 0; round < kRounds; ++round)
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    const size_t at = size_t(y) * size_t(w) + size_t(x);
                    if (sure[at]) continue;
                    Rgb around;
                    int n = 0;
                    for (int j = std::max(0, y - kReach); j <= std::min(h - 1, y + kReach); ++j)
                        for (int i = std::max(0, x - kReach); i <= std::min(w - 1, x + kReach); ++i) {
                            const size_t o = size_t(j) * size_t(w) + size_t(i);
                            if (!sure[o]) continue;
                            const Rgb c = FromDeep(leather[o]);
                            around.r += c.r, around.g += c.g, around.b += c.b;
                            ++n;
                        }
                    if (n < kEnoughAround) continue;
                    around = {around.r / float(n), around.g / float(n), around.b / float(n)};
                    float best = std::numeric_limits<float>::lowest(), distance = 0;
                    uint32_t chosen = 0;
                    for (const auto& [c, count] : colours[at]) {
                        const float d = Furthest(FromDeep(c), around), score = float(count) - d * kFarWeight;
                        if (score > best) best = score, distance = d, chosen = c;
                    }
                    if (distance < kFar) leather[at] = chosen, sure[at] = 1;
                }
    }

    // An emblem without its leather: all that the leather's pixels do not reach from the frame's edge.
    Layer CutOut(int frame) const {
        constexpr float kSame = 14, kSameShade = 5;
        Layer l = ReadFrame(*skills, ui.blend, frame);
        const int w = l.w, h = l.h;
        std::vector<uint8_t> outside(leather.size());
        std::vector<int> open;
        const auto reach = [&](int x, int y) {
            if (x < 0 || y < 0 || x >= w || y >= h) return;
            const size_t at = size_t(y) * size_t(w) + size_t(x);
            if (outside[at]) return;
            // the leather, or the emblem's shadow on it: the leather's colour, darker
            const Rgb bare = FromDeep(leather[at]), &here = l.rgb[at];
            const float light = std::min((here.r + here.g + here.b) / std::max(bare.r + bare.g + bare.b, 1.0f), 1.0f);
            if (Furthest(here, bare) > kSame && Furthest(here, {bare.r * light, bare.g * light, bare.b * light}) > kSameShade) return;
            outside[at] = 1;
            open.push_back(int(at));
        };
        for (int x = 0; x < w; ++x) reach(x, 0), reach(x, h - 1);
        for (int y = 0; y < h; ++y) reach(0, y), reach(w - 1, y);
        while (!open.empty()) {
            const int at = open.back();
            open.pop_back();
            const int x = at % w, y = at / w;
            reach(x - 1, y), reach(x + 1, y), reach(x, y - 1), reach(x, y + 1);
        }
        // Single pixels of either kind go with the most around them.
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                int n = 0, of = 0;
                for (int j = std::max(0, y - 1); j <= std::min(h - 1, y + 1); ++j)
                    for (int i = std::max(0, x - 1); i <= std::min(w - 1, x + 1); ++i) ++of, n += !outside[size_t(j) * size_t(w) + size_t(i)];
                l.cover.At(x, y) = n + n > of ? kFullCover : 0;
            }
        return l;
    }

    // The frames in the screen's format. What none of them changes is left out, so that the entries' rectangles may
    // overlap.
    ArtFrames Finish(const std::vector<Painting>& frames) const {
        ArtFrames out;
        out.w = frames[0].Result().w, out.h = frames[0].Result().h;
        const size_t n = size_t(out.w) * size_t(out.h);
        for (size_t f = 0; f < frames.size(); ++f) {
            const auto fill = [&](auto pixel) {
                using P = decltype(pixel);
                out.pixels[f].resize(n * sizeof(P));
                for (size_t i = 0; i < n; ++i) {
                    P v = P(Bitmap16::kKey);
                    if (std::any_of(frames.begin(), frames.end(), [&](const Painting& p) { return p.Touched(i); })) {
                        const uint32_t c = ToDeep(frames[f].Result().rgb[i]);
                        if constexpr (res::kDeepPixel<P>) v = c;
                        else v = res::Narrow565(c);
                        if (v == P(Bitmap16::kKey)) v = P(0);
                    }
                    res::StorePixel(out.pixels[f].data() + i * sizeof(P), v);
                }
            };
            if (Bitmap16::deep) fill(uint32_t{});
            else fill(uint16_t{});
        }
        return out;
    }
};

MenuArt::MenuArt(Ui& ui, const res::Pcx16Resource& background, LetterMaker letters)
    : impl_(new Impl{ui, background, std::move(letters), nullptr, {}}) {
    impl_->skills = ui.GetSprite(kSkills);
    if (impl_->skills) impl_->FindLeather();
}

MenuArt::~MenuArt() {
    if (impl_->skills) impl_->ui.Dispose(impl_->skills);
}

ArtFrames MenuArt::Entry(Emblem which, const std::string& text, int cx, int cy, MenuRect& at) const {
    constexpr Rgb kBlack{}, kWhite{kFull, kFull, kFull};
    LetterMask mask;
    const int frame = int(which);
    if (!impl_->skills || frame >= SpriteFrames(*impl_->skills, 0) || !impl_->letters || !impl_->letters(text, kLetterSize, kLetterSpacing, mask)) return {};
    const Layer emblem = Cropped(Scaled(impl_->CutOut(frame), kEmblemScale)), letters = GoldLetters(mask, kLetterSize);
    const int w = std::max(emblem.w, letters.w) + kMargin + kMargin, h = emblem.h + kMargin + kMargin;
    at = {cx + Middle(0, w), cy + Middle(0, h), w, h};
    const int ex = Middle(w, emblem.w), ey = kMargin, lx = Middle(w, letters.w);
    const int ly = kMargin + int(float(emblem.h) * kLettersAt + float(kLetterSize) * kCapHeight * kHalf) - mask.baseline;
    std::vector<Painting> frames;
    for (int f = 0; f < ArtFrames::kCount; ++f) {
        const int dx = f == ArtFrames::kPressed ? kPressedX : 0, dy = f == ArtFrames::kPressed ? kPressedY : 0;
        frames.emplace_back(impl_->Ground(at.x, at.y, w, h));
        Painting& p = frames.back();
        const Plane body = Placed(emblem.cover, w, h, ex + dx, ey + dy), writing = Placed(letters.cover, w, h, lx + dx, ly + dy);
        p.Paint(kEmblemShadow, emblem.cover, ex + dx, ey + dy, kBlack);
        if (f == ArtFrames::kLit) {
            Plane both = body;
            for (size_t i = 0; i < both.v.size(); ++i) both.v[i] = std::max(both.v[i], writing.v[i]);
            p.Paint(kLitGlow, both, 0, 0, kWhite);
        }
        p.Paint(emblem, ex + dx, ey + dy);
        // Two shadows: a wide one takes the light emblems down around the letters, a close one draws their outline.
        p.Paint(kLettersWideShadow, writing, 0, 0, kBlack);
        p.Paint(kLettersShadow, letters.cover, lx + dx, ly + dy, kBlack);
        p.Paint(letters, lx + dx, ly + dy);
    }
    return impl_->Finish(frames);
}

ArtFrames MenuArt::Moved(const char* image, int fromX, int fromY, int toX, int toY) const {
    // How far a pixel is from the old background: nothing of the entry, all of it.
    constexpr float kNothing = 18, kAll = 38;
    res::Def* def = impl_->ui.GetSprite(image);
    if (!def) return {};
    const int w = int(def->width), h = int(def->height);
    const Layer old = impl_->Ground(fromX, fromY, w, h);
    std::vector<Painting> frames;
    for (int f = 0; f < ArtFrames::kCount && f < SpriteFrames(*def, 0); ++f) {
        Layer l = ReadFrame(*def, impl_->ui.blend, f);
        for (size_t i = 0; i < l.rgb.size(); ++i)
            l.cover.v[i] *= std::clamp((Furthest(l.rgb[i], old.rgb[i]) - kNothing) / (kAll - kNothing), 0.0f, kFullCover);
        frames.emplace_back(impl_->Ground(toX, toY, w, h));
        frames.back().Paint(l, 0, 0);
    }
    impl_->ui.Dispose(def);
    if (frames.size() < size_t(ArtFrames::kCount)) return {};
    return impl_->Finish(frames);
}

ArtFrames MenuArt::Title(const std::string& text, const MenuRect& at, bool halo) const {
    constexpr Rgb kBlack{}, kWhite{kFull, kFull, kFull};
    LetterMask mask;
    if (!impl_->letters || !impl_->letters(text, kTitleSize, kTitleSpacing, mask)) return {};
    const Layer letters = GoldLetters(mask, kTitleSize);
    const int x = Middle(at.w, letters.w), y = Middle(at.h + int(float(kTitleSize) * kCapHeight), 0) - mask.baseline;
    std::vector<Painting> frames;
    frames.emplace_back(impl_->Ground(at.x, at.y, at.w, at.h));
    if (halo) {
        frames[0].Paint(kTitleGlow, letters.cover, x, y, kWhite);
        frames[0].Paint(kTitleOutline, letters.cover, x, y, kBlack);
    } else {
        frames[0].Paint(kLettersShadow, letters.cover, x, y, kBlack);
    }
    frames[0].Paint(letters, x, y);
    return impl_->Finish(frames);
}

namespace {
void DrawFrame(const ArtFrames& frames, int frame, Bitmap16& screen, int x, int y) {
    std::vector<uint8_t> const& pixels = frames.pixels[frame];
    const size_t n = size_t(frames.w) * size_t(frames.h);
    if (!n || pixels.empty()) return;
    const bool deep = pixels.size() == n * sizeof(uint32_t);
    if (deep != screen.Deep()) return;  // made for another screen: the menu is about to be made anew
    Bitmap16 picture;
    picture.ReferenceBytes(frames.w, frames.h, frames.w * screen.PixelBytes(), const_cast<uint8_t*>(pixels.data()), deep);
    picture.Draw(0, 0, frames.w, frames.h, screen, x, y, true);
}
}  // namespace

ArtButton::ArtButton(Ui& u, const MenuRect& at, int id0, ArtFrames frames, int hotkey)
    : Button(u, at.x, at.y, at.w, at.h, id0, kAnyButton, 0, 1, false, hotkey, kButtonStyle), frames_(std::move(frames)) {}

void ArtButton::Draw() const {
    if (!(status & kStDrawn)) return;
    // button::draw's order: lit unless held down.
    const int f = status & kStSelected ? ArtFrames::kPressed : status & kStHighlighted ? ArtFrames::kLit : ArtFrames::kNormal;
    DrawFrame(frames_, f, ui.Screen(), ScreenX(), ScreenY());
}

ArtPicture::ArtPicture(Ui& u, const MenuRect& at, int id0, ArtFrames frames)
    : Widget(u, at.x, at.y, at.w, at.h, id0, kPictureBorder), frames_(std::move(frames)) {}

void ArtPicture::Draw() const {
    if (status & kStDrawn) DrawFrame(frames_, 0, ui.Screen(), ScreenX(), ScreenY());
}

}  // namespace h3::ui::menu
