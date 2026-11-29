#include "h3/ui/mods/mods_widgets.h"

#include <algorithm>
#include <memory>
#include <string>

#include "h3/ui/dialog.h"

namespace h3::ui::mods {

namespace {

constexpr int kChannelBits = 8;
constexpr uint32_t kChannelMax = 0xFF;
constexpr int kRedShift = 16, kGreenShift = 8;
// The dialgbox.def frames: the corners, the left and right edges, the top and bottom edges.
enum EdgeFrame : int { kTopLeft = 0, kTopRight, kBottomLeft, kBottomRight, kLeft, kRight, kTop, kBottom };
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
        msg.id = kMsgWidget;
        msg.codeX = kEvDeselect;
        msg.codeY = id;
        return kForward;
    default:
        break;
    }
    return Widget::Main(msg);
}

void HotArea::Draw() const {
    if (draw_) draw_(ui.Screen(), ScreenX(), ScreenY(), *this);
}

void StatusBar::Draw() const {
    constexpr uint32_t kBox = 0x100804, kEdge = 0x5A4A2A;
    Bitmap16& s = ui.Screen();
    s.FillRect(ScreenX(), ScreenY(), width, height, Pack(kBox));
    s.FrameRect(ScreenX(), ScreenY(), width, height, Pack(kEdge));
    TextWidget::Draw();
}

void StatusBar::SetText(const char* t) {
    constexpr int kPad = 8;
    constexpr const char* kEllipsis = "...";
    std::string s = t ? t : "";
    const size_t newline = s.find('\n');
    if (newline != std::string::npos) s.erase(newline);
    if (font && font->StringWidth(s.c_str()) > width - kPad) {
        while (!s.empty() && font->StringWidth((s + kEllipsis).c_str()) > width - kPad) s.pop_back();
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

int AddDialogFrame(Window& w, int firstId) {
    constexpr int kEdge = DialogBox::kEdge, kTile = DialogBox::kTile;
    int id = firstId;
    Ui& ui = w.ui;
    for (int ty = 0; ty < w.height; ty += kTile)
        for (int tx = 0; tx < w.width; tx += kTile) {
            const int tw = std::min(kTile, w.width - tx), th = std::min(kTile, w.height - ty);
            w.AddWidget(
                w.Own(std::make_unique<BitmapBorder>(ui, tx, ty, tw, th, id++, "diboxbck.pcx", kBackgroundStyle)), -1);
        }
    auto edge = [&](int ex, int ey, int frame) {
        w.AddWidget(w.Own(std::make_unique<IconWidget>(ui, ex, ey, kEdge, kEdge, id++, "dialgbox.def", frame, 0, false,
                                                       0, IconWidget::kPlain)),
                    -1);
    };
    const int cellsWide = w.width / kEdge, cellsHigh = w.height / kEdge;
    for (int e = 1; e < cellsWide - 1; ++e) {
        edge(e * kEdge, 0, kTop);
        edge(e * kEdge, w.height - kEdge, kBottom);
    }
    for (int e = 1; e < cellsHigh - 1; ++e) {
        edge(0, e * kEdge, kLeft);
        edge(w.width - kEdge, e * kEdge, kRight);
    }
    edge(0, 0, kTopLeft);
    edge(w.width - kEdge, 0, kTopRight);
    edge(0, w.height - kEdge, kBottomLeft);
    edge(w.width - kEdge, w.height - kEdge, kBottomRight);
    return id;
}

void FrameBox(Bitmap16& screen, int x, int y, int w, int h, uint16_t color, int thickness) {
    for (int i = 0; i < thickness; ++i) screen.FrameRect(x + i, y + i, w - i - i, h - i - i, color);
}

}  // namespace h3::ui::mods
