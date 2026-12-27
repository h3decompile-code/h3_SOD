#pragma once
// Small widgets of the Mods window and its popups (our own, drawn with the ported window system): a clickable area
// drawn by a function (colour swatches, key caps, summary boxes), a slider that reports its moves to its owner, and
// the game's dialog frame (diboxbck.pcx tiles and the dialgbox.def edges, as h3/ui/dialog.h's DialogBox) for a window
// of any size.
#include <cstdint>
#include <functional>
#include <vector>

#include "h3/ui/layer.h"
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

// A dimmed widget is deaf and the pointer does not find it, so nobody could read what it does: an area over it, with its
// place, id and texts, that draws nothing. A click reports the id, and the window answers why nothing changes.
std::unique_ptr<HotArea> HintOver(const Widget& dimmed);

// A slider that calls `moved(state)` whenever its state changes (the drag included).
class ReportingSlider : public Slider {
public:
    ReportingSlider(Ui& ui, int x, int y, int w, int h, int id, int states, std::function<void(int)> moved,
                    int page = 0)  // a press beside the knob moves by so many; 0: brings the knob there
        : Slider(ui, x, y, w, h, id, states, nullptr, kBrown, page, false), moved_(std::move(moved)) {}
    int Main(Message& msg) override;
    // Where the knob stands at first. SetState alone keeps the state before it as the last one reported (the original's
    // way), so that the first move back to 0 would not be told.
    void Place(int state) {
        SetState(state);
        oldState = currentState;
    }
    void OnValueChanged() override {
        if (moved_) moved_(currentState);
    }

private:
    std::function<void(int)> moved_;
};

// The dialog frame for `w` (its width and height already multiples of 64): the background tiles, then the edges,
// owned by the window and added to it; ids from `firstId`. Returns the next free id.
int AddDialogFrame(Window& w, int firstId);
// The same for a part of the window (two frames side by side).
int AddDialogFrame(Window& w, int firstId, int left, int top, int width, int height);

// The hint box: a text on a dark sunken ground, over as many lines as the box has room for. Every draw clears the box
// first, so a shorter text leaves no trace of the longer one before it.
class StatusBar : public TextWidget {
public:
    static constexpr int kHintLines = 3, kHintH = 52;  // the windows of settings: three lines of smalfont.fnt
    StatusBar(Ui& ui, int x, int y, int w, int h, int id, const char* font)
        : TextWidget(ui, x, y, w, h, "", font, kColorPrimary, id, kStatusJustify, 0, kStatusStyle) {}
    void Draw() const override;
    // The first paragraph (a bar of one line: the first line); one too long for the box ends with "..." (the right click shows it whole).
    void SetText(const char* t) override;
    // Whether a text is shown whole.
    static bool Fits(const res::Font& font, const std::string& text, int width, int height);
    // The hint of a disabled row: what it does (`full`, or `brief` shortened as needed), then on a new line the whole
    // reason why it cannot be changed.
    std::string WithReason(const std::string& full, std::string brief, const std::string& reason) const;

private:
    static constexpr uint32_t kStatusJustify = 5;  // centred, vertically centred
    static constexpr int kStatusStyle = 8, kPad = 4, kFrame = 1;
};

// The font colour (a palette index with the 0x100 flag: res::Font::ColorIndex) closest to a mid grey in the game's
// palette: the greyed labels of disabled rows (the game's own text colours have no grey).
int GreyTextColor(const Ui& ui);

// A text that may be grey: kGrey is looked up in the palette at each draw, since HD Mod's switch loads another palette
// while our window is open.
class Label : public TextWidget {
public:
    static constexpr int kGrey = -2;
    using TextWidget::TextWidget;
    int Main(Message& msg) override;  // let go beside it: no click, as with the game's buttons
    void Draw() const override;
};

// The heading of a group that folds: its text is the mark ("+  " or "-  ") and the name. The marks are not equally wide,
// so the name is drawn from a place of its own: it stands still when the group is folded.
class FoldLabel : public Label {
public:
    static constexpr const char *kFolded = "+  ", *kOpen = "-  ";
    using Label::Label;
    void Draw() const override;
};

// The game's check box (sysopchk.def). The game's own icons take a press let go anywhere for a click; ours do not.
class CheckBox : public IconWidget {
public:
    static constexpr int kWidth = 32, kHeight = 24;
    CheckBox(Ui& ui, int x, int y, int id, bool on)
        : IconWidget(ui, x, y, kWidth, kHeight, id, "sysopchk.def", on ? 1 : 0, 0, false, 0, IconWidget::kPlain) {}
    int Main(Message& msg) override;
    void Dim() const override;  // the box alone: the picture's first row and column lie outside its frame
};

// A text button of our windows: the message box's OK button without its check mark (h3/ui/mods/button_art.h), at any
// size, the text in the mark's gold.
class LeatherButton : public TextButton {
public:
    static constexpr int kGoldText = 7;
    LeatherButton(Ui& ui, int x, int y, int w, int h, int id, const char* text, int hotkey = 0, int color = kGoldText);
    int RealWidth() const override { return width; }
    int RealHeight() const override { return height; }
    void Draw() const override;
    void SetChosen(bool on) { normalFrame = on ? highlightedFrame : 0; }  // a tab in front: the light edge

private:
    void DrawCorners(int frame) const;
    static constexpr int kFrames = 4;  // normal, pressed, switched off, chosen
    mutable ScreenPicture faces_[kFrames];
};

// The starting options' arrow (adoplfa.def / adoprta.def). The picture has no switched-off frame and the game's buttons
// darken nothing themselves, so a dimmed arrow is darkened here: otherwise it looks ready to be pressed. Only the
// arrow: the ground around it stays as the window's.
class ArrowButton : public Button {
public:
    enum Side { kLeft, kRight };
    static constexpr int kWidth = 11, kHeight = 24;
    ArrowButton(Ui& ui, int x, int y, int id, Side side);
    void Draw() const override;
    void Dim() const override;

private:
    mutable std::vector<uint32_t> under_;  // the screen under a dimmed arrow, before it was drawn
};

// Draws a frame of `thickness` pixels.
void FrameBox(Bitmap16& screen, int x, int y, int w, int h, uint16_t color, int thickness);

}  // namespace h3::ui::mods
