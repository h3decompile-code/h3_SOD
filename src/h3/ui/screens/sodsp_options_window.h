#pragma once
// SoD_SP's own option windows, drawn by the game (SoD_SP.dll 1.19.3.15):
//   F12         0x10033bc0 (the clicks 0x10034e90, the scroll bar 0x10033aa0): the 40 options in two columns, ten rows
//               at a time; a click changes an option at once, SAVE writes the settings file;
//   Ctrl + F12  0x10034a80 (0x100350f0): the six text colours, each chosen in a window of its own (0x100346f0,
//               its scroll bar 0x10034630).
// They open over the adventure map, a battle (both in a single player's game only), the hero's window, the main menu, the
// game type window, the high scores, the campaigns, the campaign sets and the scenario selection. Both edit the store the
// Mods window edits (h3/mod/sodsp_dialog.h).
#include <array>
#include <functional>
#include <string>

#include "h3/mod/sodsp_dialog.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

struct SodSpOptionsWorld {
    mod::SodSpDialog* dialog = nullptr;
    std::function<bool()> save;              // the settings file; false: not written
    std::function<void(int option)> changed;  // after a click changed an option (the battle's queue is drawn anew)
    bool inBattle = false;
    // What the pointer was before: it is an arrow while a window is open.
    int pointerFrame = 0, pointerSet = 0;
};

// What the two windows share: the box, the OK and SAVE buttons, the clicks.
class SodSpDialogWindow : public AdvPopup {
public:
    enum : int { kOption0 = 300, kLabel0 = 600, kLock0 = 900, kScroll = 0x4d2, kSave = 30000, kOk = 0x7805, kCancel = 0x7806 };
    SodSpDialogWindow(ScreenWorld& world, const SodSpOptionsWorld& options, int w, int h);
    int WindowHandler(Message& msg) override;
    void Run();

protected:
    // A click's id; true: the game's own handler goes on with the message.
    virtual bool Click(int id) { return (void)id, true; }
    void AddText(int tx, int ty, int w, int h, const std::string& text, const char* font, int color, int id, uint32_t justify,
                 TextWidget** out = nullptr);
    Button* AddCheck(int cx, int cy, int id, int frame, const std::string& hint);
    Button* AddFramedButton(int bx, int by, int id, const char* image, const char* edge, int key);
    void AddOkAndSave(int okX, int saveX, int by);
    void AddAll();
    void AskAndSave();
    void Box(const std::string& text, int type);
    void Update(const Widget& w);

    const SodSpOptionsWorld& options_;
};

class SodSpOptionsWindow : public SodSpDialogWindow {
public:
    static constexpr int kOptions = mod::SodSpDialog::kOptions, kRows = 10;
    SodSpOptionsWindow(ScreenWorld& world, const SodSpOptionsWorld& options);
    // The rows from this one on (0..10) are shown.
    void ScrollTo(int row);

protected:
    bool Click(int id) override;

private:
    std::array<Button*, kOptions> checks_{};
    std::array<TextWidget*, kOptions> labels_{};
    std::array<ColoredBorderFrame*, kOptions> locks_{};
};

class SodSpColoursWindow : public SodSpDialogWindow {
public:
    SodSpColoursWindow(ScreenWorld& world, const SodSpOptionsWorld& options);

protected:
    bool Click(int id) override;
};

class SodSpColourPicker : public SodSpDialogWindow {
public:
    SodSpColourPicker(ScreenWorld& world, const SodSpOptionsWorld& options, const std::string& current);
    int Chosen() const;  // the name's place in mod::SodSpColourNames(), -1: cancelled
    void Show(int place);

private:
    int place_ = 0;
    TextWidget* sample_ = nullptr;
    Slider* scroll_ = nullptr;
};

// The windows. The colours without H3.TextColor's part of the fonts (Options::Hd::textColors): only a message.
void RunSodSpOptions(ScreenWorld& world, const SodSpOptionsWorld& options, bool colours);

// The key at the start of a handler: `keyMessage` is the message the handler looks at (kMsgKeyDown over the adventure
// map and a battle, kMsgKeyUp in the other windows). Nothing without SoD_SP; the handler goes on with the message.
void SodSpOptionsKey(ScreenHost& host, const Message& msg, int keyMessage);

}  // namespace h3::ui::screens
