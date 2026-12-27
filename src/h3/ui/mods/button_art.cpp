#include "h3/ui/mods/button_art.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "h3/content/text.h"
#include "h3/ui/mods/mods_widgets.h"
#include "h3/ui/sprite.h"

namespace h3::ui::mods {

namespace {
constexpr int kButtonStyle = 2;
constexpr const char* kPlate = "soquit.def";  // its word is the shortest: most of the plate is bare
// The scenario window's "Back": the part between its carved ends.
constexpr const char* kWidePlate = "scnrback.def";
constexpr int kWideW = 166, kWideH = 40, kWideLetters = 26, kWideWord = 116;
constexpr int kBareFrom = 21, kBareTo = 145;

// The columns of iOKAY.def its check mark leaves free: the left run, the right run; what is outside them is the edge.
constexpr int kOkayW = 64, kOkayH = 30, kEdge = 4;
constexpr int kLeftFrom = 4, kLeftTo = 18, kRightFrom = 47, kRightTo = 60;

// The shades of a picture without its grain: each channel a sum of the terms of the place, fitted to the chosen pixels.
constexpr size_t kRgbParts = 3;  // red, green, blue
constexpr float kHalfOf = 0.5f;
constexpr size_t kLeatherTerms = 4, kPlateTerms = 8;

template <size_t N>
struct Shades {
    using Terms = std::array<double, N>;
    std::array<Terms, kRgbParts> weight{};
    void Fit(const Layer& l, const std::vector<uint8_t>& use, Terms (*terms)(float, float)) {
        std::array<std::array<double, N + kRgbParts>, N> m{};
        for (int y = 0; y < l.h; ++y)
            for (int x = 0; x < l.w; ++x) {
                const size_t at = size_t(y) * size_t(l.w) + size_t(x);
                if (!use[at]) continue;
                const Terms t = terms(PlaceOf(x, l.w), PlaceOf(y, l.h));
                const double c[kRgbParts] = {l.rgb[at].r, l.rgb[at].g, l.rgb[at].b};
                for (size_t i = 0; i < N; ++i) {
                    for (size_t j = 0; j < N; ++j) m[i][j] += t[i] * t[j];
                    for (size_t k = 0; k < kRgbParts; ++k) m[i][N + k] += t[i] * c[k];
                }
            }
        constexpr double kNone = 1e-9;
        for (size_t i = 0; i < N; ++i) {  // Gauss, the largest of the column first
            size_t best = i;
            for (size_t r = i + 1; r < N; ++r)
                if (std::fabs(m[r][i]) > std::fabs(m[best][i])) best = r;
            std::swap(m[i], m[best]);
            if (std::fabs(m[i][i]) < kNone) return;
            for (size_t r = 0; r < N; ++r) {
                if (r == i) continue;
                const double f = m[r][i] / m[i][i];
                for (size_t k = i; k < N + kRgbParts; ++k) m[r][k] -= f * m[i][k];
            }
        }
        for (size_t k = 0; k < kRgbParts; ++k)
            for (size_t i = 0; i < N; ++i) weight[k][i] = m[i][N + k] / m[i][i];
    }
    Rgb At(const Terms& t) const {
        double c[kRgbParts] = {};
        for (size_t k = 0; k < kRgbParts; ++k)
            for (size_t i = 0; i < N; ++i) c[k] += weight[k][i] * t[i];
        const auto& [red, green, blue] = c;
        return {float(red), float(green), float(blue)};
    }
    static float PlaceOf(int at, int of) { return (float(at) + kHalfOf) / float(of) - kHalfOf; }
};
Rgb Plus(const Rgb& a, const Rgb& b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }
Rgb Minus(const Rgb& a, const Rgb& b) { return {a.r - b.r, a.g - b.g, a.b - b.b}; }
float Sum(const Rgb& c) { return c.r + c.g + c.b; }

std::array<double, kLeatherTerms> LeatherTerms(float x, float y) { return {1, x, y, double(y) * y}; }
std::array<double, kPlateTerms> PlateTerms(float x, float y) {
    const double a = x, b = y;
    return {1, a, b, a * a, a * b, b * b, a * a * a, b * b * b};
}

// The surface a widget would be drawn on, for one of its own.
struct Scratch {
    Bitmap16 surface;
    std::vector<uint8_t> bytes;
    Scratch(int w, int h) {
        const int pitch = w * int(Bitmap16::deep ? sizeof(uint32_t) : sizeof(uint16_t));
        bytes.resize(size_t(pitch) * size_t(h));
        surface.ReferenceBytes(w, h, pitch, bytes.data(), Bitmap16::deep);
    }
};
}  // namespace

Layer LeatherFace(const Layer& s, int w, int h) {
    if (s.w != kOkayW || s.h != kOkayH || w < kEdge + kEdge || h < kEdge + kEdge) return {};
    using Fit = Shades<kLeatherTerms>;
    std::vector<uint8_t> use(s.rgb.size());
    std::vector<int> columns;
    for (int x = kLeftFrom; x < kLeftTo; ++x) columns.push_back(x);
    for (int x = kRightFrom; x < kRightTo; ++x) columns.push_back(x);
    for (int y = kEdge; y < s.h - kEdge; ++y)
        for (const int x : columns) use[size_t(y) * size_t(s.w) + size_t(x)] = 1;
    Fit shades;
    shades.Fit(s, use, LeatherTerms);
    // The light along the upper and the lower edge, at its two ends.
    const auto middle = [&](int row, int from, int to) {
        Rgb c;
        for (int x = from; x < to; ++x) c = Plus(c, s.At(x, row));
        const float n = float(to - from);
        return Rgb{c.r / n, c.g / n, c.b / n};
    };
    Layer out(w, h);
    const int n = int(columns.size()), rightEdge = s.w - kRightTo;
    for (int y = 0; y < h; ++y) {
        const int row = y < h / 2 ? y : s.h - h + y;
        const int from = std::clamp(row, 0, s.h - 1);
        const bool edge = from < kEdge || from >= s.h - kEdge;
        const Rgb left = middle(from, kLeftFrom, kLeftTo), right = middle(from, kRightFrom, kRightTo);
        for (int x = 0; x < w; ++x) {
            out.cover.At(x, y) = 1;
            if (x < kLeftFrom || w - x <= rightEdge) {
                out.At(x, y) = s.At(x < kLeftFrom ? x : s.w - w + x, from);
                continue;
            }
            // The free columns one after the other, there and back; every second pair upside down.
            const int run = (x - kLeftFrom) / n, step = (x - kLeftFrom) % n;
            const int column = columns[size_t(run % 2 ? n - 1 - step : step)];
            if (edge) {
                const float t = float(x - kLeftFrom) / float(w - kLeftFrom - rightEdge);
                out.At(x, y) = Plus(Mix(left, right, t), Minus(s.At(column, from), column < kLeftTo ? left : right));
            } else {
                const int grain = run / 2 % 2 ? s.h - 1 - from : from;
                const Rgb bare = shades.At(LeatherTerms(Fit::PlaceOf(column, s.w), Fit::PlaceOf(grain, s.h)));
                const Rgb here = shades.At(LeatherTerms(Fit::PlaceOf(x, w), Fit::PlaceOf(from, s.h)));
                out.At(x, y) = Plus(here, Minus(s.At(column, grain), bare));
            }
        }
    }
    return out;
}

Layer PlateFace(const Layer& s) {
    constexpr int kFrame = 5, kReach = 2;
    // A letter is further from the plate's shades than its brushing; the shades are fitted again without the letters.
    constexpr float kFar[] = {150, 110, 90, 75, 65, 60, 60, 60};
    constexpr float kBareRow = 0.06f;  // a row with so few pixels of letters shows the brushing
    if (s.w <= kFrame + kFrame || s.h <= kFrame + kFrame) return s;
    using Fit = Shades<kPlateTerms>;
    const auto inner = [&](int x, int y) { return x >= kFrame && y >= kFrame && x < s.w - kFrame && y < s.h - kFrame; };
    std::vector<uint8_t> use(s.rgb.size()), letter(s.rgb.size());
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x) use[size_t(y) * size_t(s.w) + size_t(x)] = inner(x, y);
    Layer bare(s.w, s.h);
    for (const float far : kFar) {
        Fit shades;
        shades.Fit(s, use, PlateTerms);
        for (int y = 0; y < s.h; ++y)
            for (int x = 0; x < s.w; ++x) {
                bare.At(x, y) = shades.At(PlateTerms(Fit::PlaceOf(x, s.w), Fit::PlaceOf(y, s.h)));
                use[size_t(y) * size_t(s.w) + size_t(x)] = inner(x, y) && std::fabs(Sum(Minus(s.At(x, y), bare.At(x, y)))) < far;
            }
    }
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x) {
            if (!inner(x, y) || use[size_t(y) * size_t(s.w) + size_t(x)]) continue;
            for (int j = std::max(0, y - kReach); j <= std::min(s.h - 1, y + kReach); ++j)
                for (int i = std::max(0, x - kReach); i <= std::min(s.w - 1, x + kReach); ++i) letter[size_t(j) * size_t(s.w) + size_t(i)] = 1;
        }
    std::vector<int> brushed;
    for (int y = kFrame; y < s.h - kFrame; ++y) {
        int n = 0;
        for (int x = kFrame; x < s.w - kFrame; ++x) n += letter[size_t(y) * size_t(s.w) + size_t(x)];
        if (float(n) < float(s.w) * kBareRow) brushed.push_back(y);
    }
    Layer out = s;
    for (int y = kFrame; y < s.h - kFrame; ++y) {
        constexpr int kStride = 7;  // neighbouring rows take their brushing from rows apart
        const int row = brushed.empty() ? -1 : brushed[size_t(y * kStride) % brushed.size()];
        for (int x = kFrame; x < s.w - kFrame; ++x) {
            if (!letter[size_t(y) * size_t(s.w) + size_t(x)]) continue;
            Rgb c = bare.At(x, y);
            if (row >= 0 && !letter[size_t(row) * size_t(s.w) + size_t(x)]) c = Plus(c, Minus(s.At(x, row), bare.At(x, row)));
            out.At(x, y) = c;
        }
    }
    return out;
}

void Emboss(Layer& plate, const LetterMask& m, float strength, int size) {
    constexpr Rgb kDark{34, 31, 26};
    constexpr Rgb kLight{255, 251, 236};
    constexpr float kLightEdge = 1.0f;
    const int left = (plate.w - m.w) / 2, top = (plate.h + int(float(size) * kCapHeight)) / 2 - m.baseline;
    const auto put = [&](int dx, int dy, const Rgb& colour, float k) {
        for (int y = 0; y < m.h; ++y)
            for (int x = 0; x < m.w; ++x) {
                const int px = left + x + dx, py = top + y + dy;
                if (!plate.cover.Has(px, py)) continue;
                const float cover = float(m.cover[size_t(y) * size_t(m.w) + size_t(x)]) / kFull * k * strength;
                plate.At(px, py) = Mix(plate.At(px, py), colour, cover);
            }
    };
    put(1, 1, kLight, kLightEdge);
    put(0, 0, kDark, 1);
}

void DrawColouredText(res::Font& font, const char* text, Bitmap16& screen, int x, int y, int w, int h, uint32_t rgb, uint32_t align) {
    constexpr size_t kIndex = 10, kUsed = 2;  // the text's and, inside {}, the next one
    constexpr int kPaletteFlag = 0x100;
    const res::Palette16 before = font.palette;
    for (size_t i = kIndex; i < kIndex + kUsed; ++i) font.palette[i] = Pack(rgb), font.palette.deep[i] = ToDeep(FromDeep(rgb));
    font.DrawBoundedString(text, screen.Text(), x, y, w, h, kPaletteFlag | int(kIndex), align, -1);
    font.palette = before;
}

// Its word is wiped: the shade between the rows over it and under it, with the brushing of those rows.
static Layer WidePlateFace(const Layer& s) {
    if (s.w != kWideW || s.h != kWideH) return s;
    constexpr int kOver[] = {5, 6, 7, 8}, kUnder[] = {35}, kWordTop = 9, kWordBottom = 35, kAcross = 6;
    const auto shade = [&s](const auto& rows, int x) {
        Rgb sum;
        float n = 0;
        for (const int y : rows)
            for (int i = std::max(kBareFrom, x - kAcross); i < std::min(kBareTo, x + kAcross + 1); ++i) sum = Plus(sum, s.At(i, y)), ++n;
        return Rgb{sum.r / n, sum.g / n, sum.b / n};
    };
    Layer out = s;
    for (int x = kBareFrom; x < kBareTo; ++x) {
        const Rgb over = shade(kOver, x), under = shade(kUnder, x);
        for (int y = kWordTop; y < kWordBottom; ++y) {
            constexpr int kStride = 3;  // neighbouring rows take their brushing from rows apart
            const int row = y * kStride % int(std::size(kOver));
            const Rgb grain = Minus(s.At(x, kOver[row]), over);
            out.At(x, y) = Plus(Mix(over, under, float(y - kWordTop + 1) / float(kWordBottom - kWordTop + 1)), grain);
        }
    }
    return out;
}

PlateButton::PlateButton(Ui& u, int x0, int y0, int id0, const std::string& label, const LetterMaker& letters, Kind kind, int hotkey)
    : Button(u, x0, y0, kind == Kind::kWide ? kWideW : kWidth, kind == Kind::kWide ? kWideH : kHeight, id0, kind == Kind::kWide ? kWidePlate : kPlate,
             kind == Kind::kWide ? 0 : 1, kind == Kind::kWide ? 1 : 0, false, hotkey, kButtonStyle),
      plain_(content::ToGameCodepage(label, content::Texts().GameLanguage())), kind_(kind) {
    if (kind == Kind::kWide) size_ = kWideLetters;
    if (!letters || !letters(label, size_, 0, word_)) word_ = {};
    while (kind == Kind::kWide && word_.w > kWideWord && size_ > 1)
        if (!letters(label, --size_, 0, word_)) word_ = {};
    if (word_.cover.empty()) font_ = ui.GetFont("medfont.fnt");
}

PlateButton::~PlateButton() {
    if (font_) ui.Dispose(font_);
}

void PlateButton::Draw() const {
    if (!(status & kStDrawn) || !icon) return;
    const Face face = status & (kStDimmed | kStDisabled) ? kDimmed : status & kStSelected ? kPressed : kNormal;
    Bitmap16& screen = ui.Screen();
    ScreenPicture& p = faces_[face];
    if (!p.Fits(screen)) {
        constexpr float kFaint = 0.4f, kWhole = 1;
        const Layer picture = ReadFrame(*icon, ui.blend, face == kPressed ? selectedFrame : normalFrame);
        Layer plate = kind_ == Kind::kWide ? WidePlateFace(picture) : PlateFace(picture);
        if (!word_.cover.empty()) Emboss(plate, word_, face == kDimmed ? kFaint : kWhole, size_);
        p = ScreenPicture(plate);
    }
    p.Draw(screen, ScreenX(), ScreenY());
    constexpr uint32_t kCentred = 5, kDark = 0x14120C, kFaintDark = 0x6E5A28;
    if (font_) DrawColouredText(*font_, plain_.c_str(), screen, ScreenX(), ScreenY(), width, height, face == kDimmed ? kFaintDark : kDark, kCentred);
}

namespace {
// The background's columns 22..229 hold the settings, the rest the check boxes and the grid of buttons.
constexpr int kSettingsFrom = 22, kSettingsTo = 230;
// A cut between two groups of the settings (the picture's row) and how many rows of leather go into it.
struct Cut {
    int at, rows;
};
constexpr Cut kCuts[] = {{116, 12}, {182, 12}, {248, 12}, {323, 11}, {400, 12}};
constexpr int kGrid = 298, kLastRow = 415, kSecondRow = kGrid + TallOptionsBack::kMore;
// Bare leather of the picture, right of the check boxes.
constexpr int kBareX = 284, kBareY = 60, kBareW = 176;
// The line under the original's six check boxes goes lower, under the seventh: the picture's rows from kLineFrom come kLineLess
// lower, up to the bare leather before the buttons.
constexpr int kLineFrom = 262, kLineTo = 290, kLineLess = 8;
constexpr int kBlend = 4;  // the rows in which the leather passes into the picture's

Layer LowerLine(const Layer& from) {
    Layer to = from;
    for (int y = kLineFrom; y < kLineTo; ++y)
        for (int x = kSettingsTo; x < from.w; ++x) {
            const int edge = std::min(y - kLineFrom + 1, kLineTo - y);
            const Rgb lower = from.At(x, y - kLineLess);
            to.At(x, y) = edge <= kBlend ? Mix(from.At(x, y), lower, float(edge) / float(kBlend + 1)) : lower;
        }
    return to;
}

Layer Taller(const Layer& from) {
    constexpr int kWidth = TallOptionsBack::kWidth, kHeight = TallOptionsBack::kHeight, kMore = TallOptionsBack::kMore;
    Layer to(kWidth, kHeight + kMore);
    const auto mixed = [](int step) { return float(step) / float(kBlend + 1); };
    for (int x = 0; x < kWidth; ++x) {
        if (x < kSettingsFrom || x >= kSettingsTo) {
            // The first row of buttons comes twice.
            for (int y = 0; y < to.h; ++y) {
                if (y < kSecondRow) to.At(x, y) = from.At(x, y);
                else if (y < kSecondRow + kBlend) to.At(x, y) = Mix(from.At(x, y), from.At(x, y - kMore), mixed(y - kSecondRow + 1));
                else to.At(x, y) = from.At(x, y - kMore);
            }
            continue;
        }
        const int across = (x - kSettingsFrom) % (kBareW * 2);
        const int bareX = kBareX + (across < kBareW ? across : kBareW * 2 - 1 - across);
        int row = 0, bareY = kBareY;
        for (int y = 0; y < kHeight; ++y) {
            for (const Cut& c : kCuts) {
                if (c.at != y) continue;
                for (int j = 0; j < c.rows; ++j) {
                    Rgb v = from.At(bareX, bareY++);
                    if (j < kBlend) v = Mix(from.At(x, y + j), v, mixed(j + 1));
                    if (c.rows - j <= kBlend) v = Mix(from.At(x, y - (c.rows - j)), v, mixed(c.rows - j));
                    to.At(x, row++) = v;
                }
            }
            to.At(x, row++) = from.At(x, y);
        }
    }
    return to;
}
}  // namespace

TallOptionsBack::TallOptionsBack(Ui& u, int id0, const char* img, int style0, bool tall)
    : BitmapBorder(u, 0, 0, kWidth, kHeight + (tall ? kMore : 0), id0, img, style0), tall_(tall) {}

int TallOptionsBack::Lower(int x, int y) {
    if (x >= kSettingsTo) return y >= kLastRow ? kMore : 0;
    int lower = 0;
    for (const Cut& c : kCuts)
        if (y >= c.at) lower += c.rows;
    return lower;
}

void TallOptionsBack::Draw() const {
    if (!image) return;
    Bitmap16& screen = ui.Screen();
    if (!picture_.Fits(screen)) {
        Scratch s(kWidth, kHeight);
        DrawPcx8(image->pcx, 0, 0, kWidth, kHeight, s.surface, 0, 0, true);
        const Layer back = LowerLine(ReadSurface(s.surface));
        picture_ = ScreenPicture(tall_ ? Taller(back) : back);
    }
    picture_.Draw(screen, ScreenX(), ScreenY());
}

}  // namespace h3::ui::mods
