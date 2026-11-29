#pragma once
// Small widgets of the Mods window and its popups (our own, drawn with the ported window system): a clickable area
// drawn by a function (colour swatches, key caps, summary boxes), a slider that reports its moves to its owner, and
// the game's dialog frame (diboxbck.pcx tiles and the dialgbox.def edges, as h3/ui/dialog.h's DialogBox) for a window
// of any size.
#include <cstdint>
#include <functional>

#include "h3/ui/widgets.h"
#include "h3/ui/window.h"

namespace h3::ui::mods {

// An RGB colour (0xRRGGBB) in the screen's 16-bit format (Bitmap16::masks).
uint16_t Pack(uint32_t rgb);

// A rectangle drawn by `draw` (screen x, y, the widget) that reports clicks as a button does (kEvSelect /
// kEvDeselect with its id; right clicks for the help popup). lastX / lastY: the press in widget coordinates.
class HotArea : public Widget {
public:
    using DrawFn = std::function<void(Bitmap16& screen, int x, int y, const HotArea& self)>;
    HotArea(Ui& ui, int x, int y, int w, int h, int id, DrawFn draw)
        : Widget(ui, x, y, w, h, id, 0), draw_(std::move(draw)) {}
    int Main(Message& msg) override;
    void Draw() const override;
    int lastX = 0, lastY = 0;

private:
    DrawFn draw_;
};

// A slider that calls `moved(state)` whenever its state changes (the drag included).
class ReportingSlider : public Slider {
public:
    ReportingSlider(Ui& ui, int x, int y, int w, int h, int id, int states, std::function<void(int)> moved)
        : Slider(ui, x, y, w, h, id, states, nullptr, kBrown, 1, false), moved_(std::move(moved)) {}
    void OnValueChanged() override {
        if (moved_) moved_(currentState);
    }

private:
    std::function<void(int)> moved_;
};

// The dialog frame for `w` (its width and height already multiples of 64): the background tiles, then the edges,
// owned by the window and added to it; ids from `firstId`. Returns the next free id.
int AddDialogFrame(Window& w, int firstId);

// A text line on a dark sunken box (the hint bar): every draw clears the box first, so a shorter text leaves no
// trace of the longer one before it.
class StatusBar : public TextWidget {
public:
    StatusBar(Ui& ui, int x, int y, int w, int h, int id, const char* font)
        : TextWidget(ui, x, y, w, h, "", font, kColorPrimary, id, kStatusJustify, 0, kStatusStyle) {}
    void Draw() const override;
    // A text wider than the bar ends with "..." (the right click shows it whole).
    void SetText(const char* t) override;

private:
    static constexpr uint32_t kStatusJustify = 5;  // centred, vertically centred
    static constexpr int kStatusStyle = 8;
};

// The font colour (a palette index with the 0x100 flag: res::Font::ColorIndex) closest to a mid grey in the game's
// palette: the greyed labels of disabled rows (the game's own text colours have no grey).
int GreyTextColor(const Ui& ui);

// Draws a frame of `thickness` pixels.
void FrameBox(Bitmap16& screen, int x, int y, int w, int h, uint16_t color, int thickness);

}  // namespace h3::ui::mods
