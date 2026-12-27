#pragma once
// The standard widgets (homm3-decomp border.cpp, textwdgt.cpp, iconwdgt.cpp, button.cpp, slider.cpp, textntry.cpp;
// GOG addresses).
//   border 0x44ff10 (main 0x44ff60), coloredBorderFrame 0x450130 (draw 0x4501e0, main 0x450240), bitmapBorder - a PCX
//   picture - 0x4502d0 (draw 0x450450, setImage 0x4504c0, setPlayerPaletteColors 0x450520, main 0x450550),
//   bitmapBorder16 - a 16-bit picture - 0x450690 (draw 0x4507b0, main);
//   textWidget 0x5bc280 (main 0x5bc440, draw 0x5bc5f0), bitmapBackedTextWidget 0x5bc760 (draw 0x5bc7f0);
//   iconWidget - a DEF frame - 0x4ea720 (main 0x4ea810, draw 0x4eab40, setIconFrame 0x4eaff0, setSprite 0x4eb030,
//   nextRandomFrame 0x4eb060, nextRandomSiegeEngineFrame 0x4eb250);
//   button 0x455ef0 (main 0x456190 with the inlined deselect, select 0x456860, draw 0x456940, setPlayerPaletteColors
//   0x4569e0), textButton 0x456a50 (draw 0x456ca0), type_func_button 0x456d30 (main 0x456e50);
//   slider - the scroll bar - 0x5960d0 (initialize 0x596050, setState 0x5961e0, keyAccel 0x596230, main 0x5964e0,
//   select 0x596980, deselect 0x596af0, draw 0x596c40, setKnob 0x597020, updateResolution 0x5970b0, setResolution
//   0x5970f0, enable 0x597140);
//   textEntryWidget - the edit box - 0x5ba920 (setFocus 0x5bab50, getCharPressed 0x5baba0, onKeyPress 0x5bac50,
//   main 0x5bb150, draw 0x5bb400, setupDisplayString 0x5bb660, setText 0x5bb950, ignoreKey 0x5bba20, saveBackground
//   0x5bba70, setAutoDraw 0x5bbac0).
// Fields the original constructors leave uninitialized (slider::clickX/clickY/lastFocus/scrolling,
// textEntryWidget::type/cursorFlashOn) start at 0 here.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "h3/core/random.h"
#include "h3/res/font.h"
#include "h3/ui/window.h"

namespace h3::ui {

// The last argument of the constructors: a bitmapBorder's, a textWidget's, a button's kind.
inline constexpr int kPictureBorder = 0x800, kTextKind = 8, kButtonStyle = 2;

// font::TColor values the widgets use.
enum TextColor : int { kColorPrimary = 1, kColorPrimaryDim = 3 };

// setPlayerPaletteColors 0x5ffe20 / 0x5ffe40: the 32 player colours (from the player palettes) into entries 224..255.
void SetPlayerPaletteColors(res::Palette16& pal, const res::Palette16& players, int player);
void SetPlayerPaletteColors(res::Palette888& pal, const res::Palette888& players, int player);

class Border : public Widget {
public:
    // border::border GOG 0x44ff10
    Border(Ui& ui, int x, int y, int w, int h, int id, int style) : Widget(ui, x, y, w, h, id, style) {}
    int Main(Message& msg) override;
    virtual bool HandleClick(bool down, bool right) { (void)down, (void)right; return false; }
};

class ColoredBorderFrame : public Border {
public:
    // coloredBorderFrame::coloredBorderFrame GOG 0x450130
    ColoredBorderFrame(Ui& ui, int x, int y, int w, int h, int id, int color, int style)
        : Border(ui, x, y, w, h, id, style), color(color) {
        // Inlined here: widget::initialize GOG 0x5fe480 (the original default-constructs the border, then sets the
        // position, size, id and style: what the Border -> Widget base initializers do).
    }
    int Main(Message& msg) override;
    void Draw() const override;
    int color = 0;
    bool colorize = false;
};

class BitmapBorder : public Border {
public:
    BitmapBorder(Ui& ui, int x, int y, int w, int h, int id, const char* image, int style);
    ~BitmapBorder() override;
    int Main(Message& msg) override;
    void Draw() const override;
    int RealWidth() const override { return image ? image->pcx.width : 0; }
    int RealHeight() const override { return image ? image->pcx.height : 0; }
    void SetImage(const char* name);
    void SetPalette(const char* name);
    void SetPlayerColors(int player);
    res::Pcx8Resource* image = nullptr;
};

class BitmapBorder16 : public Border {
public:
    BitmapBorder16(Ui& ui, int x, int y, int w, int h, int id, const char* image, int style);
    ~BitmapBorder16() override;
    int Main(Message& msg) override;
    void Draw() const override;
    void Draw2() const;  // 0x450810: at the widget's own position on the screen
    int RealWidth() const override { return image ? image->width : 0; }
    int RealHeight() const override { return image ? image->height : 0; }
    void SetImage(const char* name);
    res::Pcx16Resource* image = nullptr;
};

class TextWidget : public Widget {
public:
    TextWidget(Ui& ui, int x, int y, int w, int h, const char* text, const char* font, int color, int id,
               uint32_t justify, int backColor, int style);
    ~TextWidget() override;
    int Main(Message& msg) override;
    void Draw() const override;
    void Dim() const override {}
    virtual void SetText(const char* t) { text = t ? t : ""; }
    std::string text;
    res::Font* font = nullptr;
    int color = kColorPrimary;
    int backColor = 0;
    uint32_t justify = 1;

protected:
    void DrawText(const char* s, int x, int y, int w, int h, int color, uint32_t justify, int cursor) const;

private:
    bool HdOpensAddress(const Message& msg) const;
};

class BitmapBackedTextWidget : public TextWidget {
public:
    BitmapBackedTextWidget(Ui& ui, int x, int y, int w, int h, const char* text, const char* font, const char* back,
                           int color, int id, uint32_t justify, int style);
    void Draw() const override;
    // Never released: the class has only the compiler's destructor (0x5bc6d0), so the picture keeps a reference.
    res::Pcx8Resource* image = nullptr;
};

class IconWidget : public Widget {
public:
    enum Style { kPlain = 0x10, kCentered = 0x11, kCreature = 0x12 };
    IconWidget(Ui& ui, int x, int y, int w, int h, int id, const char* image, int frame, int sequence, bool flipped,
               uint32_t backColor, int style);
    ~IconWidget() override;
    int Main(Message& msg) override;
    void Draw() const override;
    int RealWidth() const override { return static_cast<int>(Shown()->width); }
    int RealHeight() const override { return static_cast<int>(Shown()->height); }
    virtual bool HandleClick(bool down, bool right) { (void)down, (void)right; return false; }
    void SetIconFrame(int f);
    void SetIconSequence(int s) {
        seqId = s;
        frame = 0;
    }
    void SetSprite(const char* name);
    void SetPalette(const char* name);
    void SetPlayerColors(int player);
    void NextRandomFrame(Random& rng);
    void NextRandomSiegeEngineFrame(Random& rng);

    res::Def* sprite = nullptr;
    // HD.UI.Ext.SpellScroll writes its own DEF into the widget's sprite field (+0x30) for a scroll's picture and puts
    // artifact.def back before the next update; the widget keeps its own (released at the end) and draws this one
    // while it is set. Not owned.
    const res::Def* hdSprite = nullptr;
    const res::Def* Shown() const { return hdSprite ? hdSprite : sprite; }
    int frame = 0;
    int seqId = 0;
    bool flipped = false;
    int postPostWalkSequence = 2;
    uint16_t backColor = 0;

private:
    void DrawAt(int dx, int dy) const;
};

class Button : public Widget {
public:
    Button(Ui& ui, int x, int y, int w, int h, int id, const char* image, int normal, int selected, bool end, int hotkey,
           int style);
    ~Button() override;
    int Main(Message& msg) override;
    void Draw() const override;
    void Dim() const override {}
    int RealWidth() const override { return static_cast<int>(icon->width); }
    int RealHeight() const override { return static_cast<int>(icon->height); }
    int Select(Message& msg);
    int Deselect(Message& msg);
    void SetPalette(const char* name);
    void SetPlayerColors(int player);
    // button::setHotkey GOG 0x4e1370 (the hotkey vector's push_back).
    void SetHotkey(int code) { hotKeys.push_back(code); }

    res::Def* icon = nullptr;
    int normalFrame = 0;
    int selectedFrame = 0;
    int disabledFrame = 2;
    int highlightedFrame = 3;
    uint8_t endDialog = 0;
    std::vector<int> hotKeys;
    std::string text;
};

class TextButton : public Button {
public:
    TextButton(Ui& ui, int x, int y, int w, int h, int id, const char* image, const char* text, const char* font,
               int normal, int selected, bool end, int hotkey, int style, int color);
    ~TextButton() override;
    void Draw() const override;
    res::Font* font = nullptr;
    int textColor = kColorPrimary;
};

class FuncButton : public Button {
public:
    // type_func_button::type_func_button GOG 0x456d30
    FuncButton(Ui& ui, int x, int y, int w, int h, int id, const char* image, DialogHandler handler, int normal,
               int selected)
        : Button(ui, x, y, w, h, id, image, normal, selected, false, 0, 2), handler(handler) {}
    int Main(Message& msg) override;
    DialogHandler handler;
};

class Slider : public Widget {
public:
    enum Graphics { kBrown = 0, kBlue = 1 };
    using Function = void (*)(int state, Window* parent);
    Slider(Ui& ui, int x, int y, int w, int h, int id, int num, Function func, Graphics graphics, int page, bool hotKey);
    ~Slider() override;
    int Main(Message& msg) override;
    void Draw() const override;
    int RealWidth() const override { return static_cast<int>(sprite->width); }
    int RealHeight() const override { return static_cast<int>(sprite->height); }
    void Enable(bool on) override;
    void OnSetFocus() override { scrolling = 1; }
    void OnKillFocus() override { scrolling = 0; }
    virtual void SetResolution(int num);
    virtual void SetState(int state);
    virtual void UpdateResolution(int num);
    virtual void OnValueChanged() {}
    int Select(Message& msg, bool dragging);
    int Deselect(Message& msg);
    // HD's wheel (HD_SOD 0x01023270 on the vftable's main): the pointer level with the bar - in its height, or in its
    // width when it lies - moves it by the notches.
    void Wheel(const Message& msg);
    void KeyAccel(int f1, int f2, int f3, int f4, int key);

    res::Def* sprite = nullptr;
    res::Pcx8Resource* bitmap = nullptr;
    int oldState = 0;
    int currentState = 0;
    int knobPos = 0;
    int knobRange = 0;
    int numStates = 0;
    int length = 0;
    int pageSize = 0;
    int knobStart = 0;
    int16_t clickX = 0, clickY = 0;
    uint8_t hotKeys = 0;
    uint8_t scrolling = 0;
    int lastFocus = 0;
    Function function = nullptr;

private:
    void InitGraphics(const char* name);
    void SetKnob(int in);
    void Changed();
};

class TextScroller;

// type_text_slider (0x6c): the scroller's own slider; a new state redraws the owner's lines (0x5b9fa0).
class TextSlider : public Slider {
public:
    TextSlider(Ui& ui, TextScroller* owner, int x, int y, int w, int h, int id, int num, Graphics graphics, int page,
               bool hotKey)
        : Slider(ui, x, y, w, h, id, num, nullptr, graphics, page, hotKey), owner(owner) {}
    void OnValueChanged() override;
    TextScroller* owner;
};

// type_text_scroller (0x5c; GOG constructor 0x5b9fb0, open 0x5ba2e0, destructor 0x5ba3b0, main 0x5ba4c0, refresh
// 0x5ba600, setText): a column of text widgets, one per visible line, and a slider at the right edge when
// the text needs more lines. It draws nothing itself; its first draw keeps the screen under it for the redraws.
class TextScroller : public Widget {
public:
    TextScroller(Ui& ui, const char* text, int x, int y, int w, int h, const char* font, int color,
                 Slider::Graphics graphics);
    ~TextScroller() override;
    int Open(int newPriority, Window* parent) override;
    int Main(Message& msg) override;
    void SetText(const char* text);
    void Refresh(int firstLine);
    std::string fontName;
    std::vector<std::string> lines;
    std::vector<std::unique_ptr<TextWidget>> lineWidgets;
    std::unique_ptr<TextSlider> slider;
    std::unique_ptr<Bitmap16> background;
};

class TextEntry : public TextWidget {
public:
    enum { kScrolled = 3, kReadInset = 4 };
    TextEntry(Ui& ui, int x, int y, int w, int h, int textSize, const char* text, const char* font, int color,
              uint32_t justification, const char* backgroundIcon, int backgroundFrame, int id, int style, int readType,
              int insetX, int insetY);
    ~TextEntry() override;
    int Main(Message& msg) override;
    void Draw() const override;
    void OnSetFocus() override { SetFocus(true); }
    // textEntryWidget::onKillFocus GOG 0x5bba60
    void OnKillFocus() override { SetFocus(false); }
    void SetText(const char* t) override;
    virtual void SetFocus(bool state);
    virtual int OnKeyPress(Message& msg);
    virtual bool IgnoreKey(const Message& msg) const;
    virtual void SetAutoDraw(bool on);
    char CharPressed(const Message& msg) const;
    void SetupDisplayString(std::string core, uint16_t cursor);

    res::Pcx8Resource* textBack = nullptr;
    std::unique_ptr<Bitmap16> saveBack;  // CTextEntrySave
    mutable bool saved = false;          // CTextEntrySave::bSaved
    uint16_t cursorIndex = 0;
    uint16_t maxLength = 0;
    int16_t boxWidth = 0, boxHeight = 0, boxX = 0, boxY = 0;
    int16_t textLines = 1;
    int16_t attributes = 0;
    int16_t type = 0;
    int16_t displayStart = 0;
    uint8_t cursorFlashOn = 0;
    bool hasFocus = false;
    bool autoDraw = false;

private:
    void SaveBackground() const;
    // HD.UI.Ext.TextEditBox bit 2 (the HiHook on textEntryWidget::main). True: the message is taken (result).
    bool HdMain(Message& msg, int& result);
    void HdPaste();
    void HdCopy();
    void HdDeleteWord();
    void HdWordLeft();
    void HdWordRight();
    void HdCaretAt(int mouseX);
    void HdRedraw();
};

// wzx_HW's HiHook on textEntryWidget::main (0x5bb500, handler 0x10004cf0; Options::Hd::plus): a key of the numeric pad
// becomes the digit's own key, so that a field takes it. It asks Windows for the pad's digit key: a press while that key is
// held, and every release while it is not - so the release of an arrow (the same scan code) turns into a digit's too, and
// a window with a text field (the town with HD's chat line) never sees an arrow released. As the mod does it.
void HdNumpadDigit(Message& msg, UiHost& host);

}  // namespace h3::ui
