#include "h3/ui/screens/town_exchange.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "h3/ui/mods/button_art.h"
#include "h3/ui/window.h"

namespace h3::ui::screens {

namespace {
// The portraits are 58x64 at 241,387 and 241,483; the frame stands on the columns of the portraits' own frames.
constexpr int kX = 240, kY = 456, kW = 60, kH = 22, kFrame = 1;
constexpr int kButtonStyle = 2;
constexpr const char* kLeather = "iokay.def";  // the message box's button: brown leather, a check mark
constexpr int kLeatherNormal = 0, kLeatherPressed = 1;  // (2: unusable, Button::disabledFrame)

// The town's picture has a double gold line between the rows. Beside the button it is wiped with the panel over it: the
// pieces from the panel's edge to the button and from the button to the next ornament.
constexpr int kLineTop = 464, kLineRows = 7, kPanelTop = 456;  // with the line's shadow
constexpr int kPanelLeft = 235;
constexpr int kNextOrnament = 309;
constexpr struct { int x, w; } kLinePieces[] = {{kPanelLeft, kX - kPanelLeft}, {kX + kW, kNextOrnament - kX - kW}};

// An arrow: the head widens by a pixel to each side a row, the stem is about half as wide.
constexpr int kArrowW = 13, kArrowH = 14, kHeadRows = 7, kStemW = 7, kBetween = 2;

bool InArrow(int x, int y) {  // the one that points up
    if (x < 0 || y < 0 || x >= kArrowW || y >= kArrowH) return false;
    const int off = std::abs(x - kArrowW / 2);
    return y < kHeadRows ? off <= y : off <= kStemW / 2;
}

// Both arrows, lit from the upper left as the game's own signs on leather: pale gold, darker downwards, with a dark
// right side.
Layer Arrows() {
    constexpr Rgb kTop{255, 243, 200};
    constexpr Rgb kBottom{255, 214, 118};
    constexpr Rgb kLeftSide{222, 194, 116};
    constexpr Rgb kRightSide{160, 130, 54};
    constexpr float kSlope = 0.75f;
    Layer out(kArrowW + kBetween + kArrowW, kArrowH);
    for (const bool down : {false, true}) {
        const auto in = [down](int x, int y) { return InArrow(x, down ? kArrowH - 1 - y : y); };
        const int left = down ? kArrowW + kBetween : 0;
        for (int y = 0; y < kArrowH; ++y)
            for (int x = 0; x < kArrowW; ++x) {
                if (!in(x, y)) continue;
                Rgb c = Mix(kTop, kBottom, float(y) / float(kArrowH - 1));
                const bool head = (down ? kArrowH - 1 - y : y) < kHeadRows;
                if (!in(x + 1, y)) c = head ? Mix(c, kRightSide, kSlope) : kRightSide;
                else if (!in(x - 1, y)) c = head ? Mix(c, kLeftSide, kSlope) : kLeftSide;
                out.At(left + x, y) = c, out.cover.At(left + x, y) = 1;
            }
    }
    return out;
}

// Each quarter comes from the picture's own corner, so the edge stays whole.
Layer FromCorners(const Layer& from, int w, int h) {
    Layer out(w, h);
    if (from.w < w || from.h < h) return out;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            out.At(x, y) = from.At(x < w / 2 ? x : from.w - w + x, y < h / 2 ? y : from.h - h + y);
            out.cover.At(x, y) = 1;
        }
    return out;
}

void Lay(Layer& under, const Layer& over, int left, int top, float strength) {
    for (int y = 0; y < over.h; ++y)
        for (int x = 0; x < over.w; ++x)
            if (under.cover.Has(left + x, top + y))
                under.At(left + x, top + y) = Mix(under.At(left + x, top + y), over.At(x, y), over.cover.At(x, y) * strength);
}
// The shape of a picture in one colour.
Layer Shape(Layer of, const Rgb& colour) {
    std::fill(of.rgb.begin(), of.rgb.end(), colour);
    return of;
}
}  // namespace

ExchangeButton::ExchangeButton(Ui& u) : Button(u, kX, kY, kW, kH, kId, kLeather, kLeatherNormal, kLeatherPressed, false, 0, kButtonStyle) {}

Layer ExchangeButton::Picture(Face face) const {
    constexpr Rgb kGold{172, 141, 65};  // the darker line of the town's own gold edge
    constexpr Rgb kBlack{0, 0, 0};
    constexpr Rgb kFaint{120, 98, 80};  // the check mark of the game's unusable button
    constexpr float kShadow = 0.65f, kSoftShadow = 0.3f, kPressedArrows = 0.8f, kFaintArrows = 0.75f;
    const Layer whole = ReadFrame(*icon, ui.blend, face == kPressed ? selectedFrame : face == kUnusable ? disabledFrame : normalFrame);
    constexpr int kInnerW = kW - kFrame - kFrame, kInnerH = kH - kFrame - kFrame;
    Layer leather = mods::LeatherFace(whole, kInnerW, kInnerH);
    if (leather.rgb.empty()) leather = FromCorners(whole, kInnerW, kInnerH);  // a pack's picture
    Layer out(kW, kH);
    std::fill(out.rgb.begin(), out.rgb.end(), kGold);
    std::fill(out.cover.v.begin(), out.cover.v.end(), 1.0f);
    constexpr float kLit = 1.4f;  // the box's button is darker than the leather of the cells beside this one
    constexpr int kBevel = 2;
    for (int y = kBevel; y < leather.h - kBevel; ++y)
        for (int x = kBevel; x < leather.w - kBevel; ++x) {
            Rgb& c = leather.At(x, y);
            c = {std::min(c.r * kLit, kFull), std::min(c.g * kLit, kFull), std::min(c.b * kLit, kFull)};
        }
    Lay(out, leather, kFrame, kFrame, 1);
    const Layer arrows = Arrows();
    const int in = face == kPressed ? 1 : 0;
    const int left = (kW - arrows.w) / 2 + in, top = (kH - arrows.h) / 2 + in;
    if (face == kUnusable) {
        Lay(out, Shape(arrows, kFaint), left, top, kFaintArrows);
        return out;
    }
    const Layer shadow = Shape(arrows, kBlack);
    constexpr int kSoftAway = 2;
    Lay(out, shadow, left + kSoftAway, top + kSoftAway, kSoftShadow);
    Lay(out, shadow, left + 1, top + 1, kShadow);
    Lay(out, arrows, left, top, face == kPressed ? kPressedArrows : 1);
    return out;
}

void ExchangeButton::WipeLines(Bitmap16& screen) const {
    const int left = ScreenX() - kX, top = ScreenY() - kY;
    if (left < 0 || top < 0 || left + kLinePieces[1].x + kLinePieces[1].w > screen.Width() || top + kLineTop + kLineRows > screen.Height()) return;
    for (const auto& piece : kLinePieces)
        for (int row = 0; row < kLineRows; ++row)
            std::memcpy(screen.Bytes(left + piece.x, top + kLineTop + row), screen.Bytes(left + piece.x, top + kPanelTop + row),
                        size_t(piece.w) * size_t(screen.PixelBytes()));
}

void ExchangeButton::Draw() const {
    if (!(status & kStDrawn) || !icon) return;
    const Face face = status & kStDisabled ? kUnusable : status & kStSelected ? kPressed : kNormal;
    Bitmap16& screen = ui.Screen();
    ScreenPicture& p = faces_[face];
    if (!p.Fits(screen)) p = ScreenPicture(Picture(face));
    WipeLines(screen);
    p.Draw(screen, ScreenX(), ScreenY());
}

void ExchangeButton::Redraw() const {
    Draw();
    ui.wm->UpdateScreen(ScreenX(), ScreenY(), width, height);
}

bool ExchangeButton::Show(bool on, bool usable) {
    constexpr int kShown = kStActive | kStDrawn;
    const int before = status;
    int now = before & ~(kShown | kStDisabled);
    if (on) now |= kShown;
    if (!usable) now |= kStDisabled;
    status = decltype(status)(now);
    return now != before;
}

}  // namespace h3::ui::screens
