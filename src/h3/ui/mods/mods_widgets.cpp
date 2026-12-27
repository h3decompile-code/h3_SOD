#include "h3/ui/mods/mods_widgets.h"

#include <algorithm>
#include <iterator>
#include <memory>
#include <string>

#include "h3/ui/dialog.h"
#include "h3/ui/mods/button_art.h"
#include "h3/ui/sprite.h"

namespace h3::ui::mods {

namespace {

constexpr int kChannelBits = 8;
constexpr uint32_t kChannelMax = 0xFF;
constexpr int kRedShift = 16, kGreenShift = 8;
// The dialgbox.def frames: the corners, the left and right edges, the top and bottom edges.
enum EdgeFrame : int { kTopLeft = 0, kTopRight, kBottomLeft, kBottomRight, kLeft, kRight, kTop, kBottom };
constexpr int kButtonStyle = 2;  // TextButton's style of a push button
constexpr int kBackgroundStyle = 0x800;  // bitmapBorder's style for the dialog tiles (h3/ui/dialog.cpp)

int Shift(uint32_t mask) {
    int s = 0;
    while (mask && !(mask & 1)) {
        mask >>= 1;
        ++s;
    }
    return s;
}
int Bits(uint32_t mask) {
    int b = 0;
    for (mask >>= Shift(mask); mask & 1; mask >>= 1) ++b;
    return b;
}
uint32_t Channel(uint32_t value, uint32_t mask) {
    const int bits = Bits(mask);
    return ((value >> (kChannelBits - bits)) << Shift(mask)) & mask;
}

}  // namespace

uint16_t Pack(uint32_t rgb) {
    const ChannelMasks& m = Bitmap16::masks;
    return static_cast<uint16_t>(Channel((rgb >> kRedShift) & kChannelMax, m.r) |
                                 Channel((rgb >> kGreenShift) & kChannelMax, m.g) | Channel(rgb & kChannelMax, m.b));
}

std::unique_ptr<HotArea> HintOver(const Widget& dimmed) {
    auto area = std::make_unique<HotArea>(dimmed.ui, dimmed.x, dimmed.y, dimmed.width, dimmed.height, dimmed.id,
                                          [](Bitmap16&, int, int, const HotArea&) {});
    area->SetHelpText(dimmed.HelpText(), dimmed.RclickText(), true);
    return area;
}

int HotArea::Main(Message& msg) {
    if (sleepCount > 0) return 0;
    if (!(status & kStActive) || (status & kStDimmed)) return Widget::Main(msg);
    switch (msg.id) {
    case kMsgLeftDown:
    case kMsgRightDown: {
        const int mx = msg.codeX - parent->x, my = msg.codeY - parent->y;
        if (!Hit(static_cast<int16_t>(mx), static_cast<int16_t>(my))) return 0;
        lastX = mx - x;
        lastY = my - y;
        if (msg.id == kMsgRightDown) {
            msg.qualifier = kModRight;
            msg.codeX = kEvRightSelect;
        } else {
            status |= kStSelected;
            msg.codeX = kEvSelect;
        }
        msg.id = kMsgWidget;
        msg.codeY = id;
        return kForward;
    }
    case kMsgLeftUp:
        if (!(status & kStSelected)) return 0;
        status = static_cast<int16_t>(status & ~kStSelected);
        // let go beside it: no click, as with the game's buttons
        if (!Hit(static_cast<int16_t>(msg.codeX - parent->x), static_cast<int16_t>(msg.codeY - parent->y))) return 1;
        msg.id = kMsgWidget;
        msg.codeX = kEvDeselect;
        msg.codeY = id;
        return kForward;
    default:
        break;
    }
    return Widget::Main(msg);
}

// HD's wheel asks only whether the pointer is along the slider, so the sliders of one column would all move together.
int ReportingSlider::Main(Message& msg) {
    if (msg.id == kMsgHdWheel && !Hit(static_cast<int16_t>(msg.mouseX - parent->x), static_cast<int16_t>(msg.mouseY - parent->y)))
        return 0;
    return Slider::Main(msg);
}

void HotArea::Draw() const {
    if (draw_) draw_(ui.Screen(), ScreenX(), ScreenY(), *this);
}

void StatusBar::Draw() const {
    constexpr uint32_t kBox = 0x100804, kEdge = 0x5A4A2A;
    Bitmap16& s = ui.Screen();
    s.FillColour(ScreenX(), ScreenY(), width, height, Pack(kBox));
    s.FrameRect(ScreenX(), ScreenY(), width, height, Pack(kEdge));
    DrawText(text.c_str(), ScreenX() + kPad, ScreenY(), width - kPad - kPad, height, color, justify, -1);
}

bool StatusBar::Fits(const res::Font& font, const std::string& text, int width, int height) {
    const int lines = std::max(1, (height - kFrame - kFrame) / font.Height()), room = width - kPad - kPad;
    bool hung = false;  // a word longer than a line
    if (lines == 1) return font.StringWidth(text.c_str()) <= room;
    return int(font.FillLines(text.c_str(), room, &hung).size()) <= lines && !hung;
}

std::string StatusBar::WithReason(const std::string& full, std::string brief, const std::string& reason) const {
    constexpr const char* kEllipsis = "...";
    const auto fits = [&](const std::string& s) { return !font || Fits(*font, s, width, height); };
    if (const std::string s = full + "\n" + reason; fits(s)) return s;
    if (const std::string s = brief + "\n" + reason; fits(s)) return s;
    while (!brief.empty() && !fits(brief + kEllipsis + "\n" + reason)) brief.pop_back();
    return brief.empty() ? reason : brief + kEllipsis + "\n" + reason;
}

void StatusBar::SetText(const char* t) {
    constexpr const char* kEllipsis = "...";
    std::string s = t ? t : "";
    const size_t newline = s.find(height < kHintH ? "\n" : "\n\n");
    if (newline != std::string::npos) s.erase(newline);
    if (font && !Fits(*font, s, width, height)) {
        while (!s.empty() && !Fits(*font, s + kEllipsis, width, height)) s.pop_back();
        s += kEllipsis;
    }
    TextWidget::SetText(s.c_str());
}

int GreyTextColor(const Ui& ui) {
    constexpr uint32_t kGrey = 0x9A9A9A;
    constexpr int kPaletteFlag = 0x100;
    constexpr int kFirstColor = 10;  // past the font's own colour entries
    if (!ui.systemPalette) return kColorPrimaryDim;
    const ChannelMasks& m = Bitmap16::masks;
    const uint16_t want = Pack(kGrey);
    auto channel = [](uint32_t v, uint32_t mask) {
        return int((v & mask) >> Shift(mask)) << (kChannelBits - Bits(mask));
    };
    int best = kFirstColor, bestDistance = -1;
    for (int i = kFirstColor; i < int(ui.systemPalette->size()); ++i) {
        const uint16_t c = (*ui.systemPalette)[size_t(i)];
        const int dr = channel(c, m.r) - channel(want, m.r), dg = channel(c, m.g) - channel(want, m.g),
                  db = channel(c, m.b) - channel(want, m.b);
        // a grey: the channels close to each other and to the wanted level
        const int distance = dr * dr + dg * dg + db * db;
        if (bestDistance < 0 || distance < bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }
    return kPaletteFlag | best;
}

int Label::Main(Message& msg) {
    if (msg.id == kMsgLeftUp && (status & kStSelected) &&
        !Hit(static_cast<int16_t>(msg.codeX - parent->x), static_cast<int16_t>(msg.codeY - parent->y))) {
        status = static_cast<int16_t>(status & ~kStSelected);
        return kConsume;
    }
    return TextWidget::Main(msg);
}

int CheckBox::Main(Message& msg) {
    if (msg.id == kMsgLeftUp && (status & kStSelected) &&
        !Hit(static_cast<int16_t>(msg.codeX - parent->x), static_cast<int16_t>(msg.codeY - parent->y))) {
        status = static_cast<int16_t>(status & ~kStSelected);
        return kConsume;
    }
    return IconWidget::Main(msg);
}

void CheckBox::Dim() const { ui.Screen().Darken(ScreenX() + 1, ScreenY() + 1, width - 1, height - 1); }

void Label::Draw() const {
    if (color != kGrey) return TextWidget::Draw();
    if (status & kStDrawn) DrawText(text.c_str(), ScreenX(), ScreenY(), width, height, GreyTextColor(ui), justify, -1);
}

void FoldLabel::Draw() const {
    if (!(status & kStDrawn) || !font) return;
    const std::string mark = text.substr(0, std::string(kFolded).size());
    const int markW = std::max(font->StringWidth(kFolded), font->StringWidth(kOpen));
    DrawText(mark.c_str(), ScreenX(), ScreenY(), markW, height, color, justify, -1);
    DrawText(text.c_str() + mark.size(), ScreenX() + markW, ScreenY(), width - markW, height, color, justify, -1);
}

int AddDialogFrame(Window& w, int firstId) { return AddDialogFrame(w, firstId, 0, 0, w.width, w.height); }

int AddDialogFrame(Window& w, int firstId, int left, int top, int width, int height) {
    constexpr int kEdge = DialogBox::kEdge, kTile = DialogBox::kTile;
    int id = firstId;
    Ui& ui = w.ui;
    for (int ty = 0; ty < height; ty += kTile)
        for (int tx = 0; tx < width; tx += kTile) {
            const int tw = std::min(kTile, width - tx), th = std::min(kTile, height - ty);
            w.AddWidget(
                w.Own(std::make_unique<BitmapBorder>(ui, left + tx, top + ty, tw, th, id++, "diboxbck.pcx", kBackgroundStyle)), -1);
        }
    const int firstEdge = id;
    auto edge = [&](int ex, int ey, int frame) {
        w.AddWidget(w.Own(std::make_unique<IconWidget>(ui, left + ex, top + ey, kEdge, kEdge, id++, "dialgbox.def", frame, 0, false,
                                                       0, IconWidget::kPlain)),
                    -1);
    };
    const int cellsWide = width / kEdge, cellsHigh = height / kEdge;
    for (int e = 1; e < cellsWide - 1; ++e) {
        edge(e * kEdge, 0, kTop);
        edge(e * kEdge, height - kEdge, kBottom);
    }
    for (int e = 1; e < cellsHigh - 1; ++e) {
        edge(0, e * kEdge, kLeft);
        edge(width - kEdge, e * kEdge, kRight);
    }
    edge(0, 0, kTopLeft);
    edge(width - kEdge, 0, kTopRight);
    edge(0, height - kEdge, kBottomLeft);
    edge(width - kEdge, height - kEdge, kBottomRight);
    // The edges' picture is one for every dialog, in the colour of the one opened last: without this the frame turned
    // from blue to the player's colour under the first hint shown over the window.
    if (ui.playerPalette && ui.playerPalette24)
        for (int k = firstEdge; k < id; ++k) w.BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, k, ui.host->DialogPlayer());
    return id;
}

void FrameBox(Bitmap16& screen, int x, int y, int w, int h, uint16_t color, int thickness) {
    for (int i = 0; i < thickness; ++i) screen.FrameRect(x + i, y + i, w - i - i, h - i - i, color);
}

// The right arrow's frames are the other way round.
ArrowButton::ArrowButton(Ui& u, int x0, int y0, int id0, Side side)
    : Button(u, x0, y0, kWidth, kHeight, id0, side == kLeft ? "adoplfa.def" : "adoprta.def", side == kLeft ? 0 : 1,
             side == kLeft ? 1 : 0, false, 0, kButtonStyle) {}

void ArrowButton::Draw() const {
    under_.clear();
    if (status & kStDimmed)
        for (int j = 0; j < kHeight; ++j)
            for (int i = 0; i < kWidth; ++i) under_.push_back(ui.Screen().PixelRgb(ScreenX() + i, ScreenY() + j));
    Button::Draw();
}

void ArrowButton::Dim() const {
    if (under_.empty()) return;
    Bitmap16& screen = ui.Screen();
    for (int j = 0; j < kHeight; ++j)
        for (int i = 0; i < kWidth; ++i)
            if (screen.PixelRgb(ScreenX() + i, ScreenY() + j) != under_[size_t(j * kWidth + i)])
                screen.Darken(ScreenX() + i, ScreenY() + j, 1, 1);
}

LeatherButton::LeatherButton(Ui& u, int x0, int y0, int w, int h, int id0, const char* t, int hotkey, int color)
    : TextButton(u, x0, y0, w, h, id0, "iokay.def", t, "medfont.fnt", 0, 1, false, hotkey, kButtonStyle, color) {
    constexpr int kSide = 5;  // at the least between the text and the edge
    if (font && font->StringWidth(text.c_str()) > w - kSide - kSide) {
        ui.Dispose(font);
        font = ui.GetFont("smalfont.fnt");
    }
}

void LeatherButton::Draw() const {
    if (!(status & kStDrawn)) return;
    const bool pressed = (status & kStSelected) != 0, dimmed = (status & (kStDimmed | kStDisabled)) != 0;
    const int frame = dimmed                                    ? disabledFrame
                      : pressed                                 ? selectedFrame
                      : (status & kStHighlighted) != 0 ? highlightedFrame
                                                                : normalFrame;
    Bitmap16& screen = ui.Screen();
    const int sx = ScreenX(), sy = ScreenY();
    if (frame >= 0 && frame < int(std::size(faces_)) && icon && frame < SpriteFrames(*icon, 0)) {
        ScreenPicture& face = faces_[frame];
        if (!face.Fits(screen)) face = ScreenPicture(LeatherFace(ReadFrame(*icon, ui.blend, frame), width, height));
        if (face.Fits(screen)) face.Draw(screen, sx, sy);
        else DrawCorners(frame);
    }
    // The check mark's gold and its shades on the pressed and the dimmed button (the last one lighter: it is to be read).
    constexpr uint32_t kGold = 0xFFDE84, kPressedGold = 0xDEBD6B, kDimmed = 0x8C7763, kCentred = 5;
    const int tx = pressed ? sx + 1 : sx, ty = pressed ? sy + 1 : sy;
    if (dimmed || textColor == kGoldText)
        DrawColouredText(*font, text.c_str(), screen, tx, ty, width, height, dimmed ? kDimmed : pressed ? kPressedGold : kGold, kCentred);
    else font->DrawBoundedString(text.c_str(), screen.Text(), tx, ty, width, height, textColor, kCentred, -1);
}

// Another picture of the button (a pack's): each quarter comes from the picture's own corner, so its edge stays whole.
void LeatherButton::DrawCorners(int frame) const {
    const int leftW = width / 2, topH = height / 2, pictureW = int(icon->width), pictureH = int(icon->height);
    for (const bool right : {false, true})
        for (const bool bottom : {false, true}) {
            const int w = right ? width - leftW : leftW, h = bottom ? height - topH : topH;
            SpriteDrawInterface(*icon, ui.blend, frame, right ? std::max(pictureW - w, 0) : 0, bottom ? std::max(pictureH - h, 0) : 0, w, h,
                                ui.Screen(), right ? ScreenX() + leftW : ScreenX(), bottom ? ScreenY() + topH : ScreenY(), false);
        }
}

}  // namespace h3::ui::mods
