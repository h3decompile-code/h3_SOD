#pragma once
// HD Mod's windows over a hero's backpack, shared by its hero screen (HD.UI.Ext.HeroDlg) and its hero meeting
// (HD.UI.Ext.SwapMgr); HD_SOD.dll with the DLL at 0x01000000 (re/notes/hd_mod.md, "Block C6"):
//  - 0x01034120 with its handler 0x01033e10: the whole backpack, 8 x 8 cells, a click gives the cell;
//  - 0x01010ea0 with its handlers 0x010116e0 / 0x01011ad0 and the order 0x01011540: the backpack's artifacts that
//    fit one body slot, a click puts one on (the worn one goes to its place in the backpack);
//  - 0x01011b50: a right click on an artifact of the backpack: a combination made of its parts there, or taken apart;
//  - 0x01005940: the backpack without its gaps.
#include <cstdint>
#include <string>
#include <vector>

#include "h3/game/hero_state.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

// HD's text of its language file from ours (lang/<code>.json) in the game's code page; without the files the English
// one. `creature`: what the text names (already in the game's code page).
std::string HdWindowText(const char* key, const char* english, const std::string& creature = std::string());

// HD's messages from its own window procedure (kMsgHdMouse's codeX: the Windows message; the wheel's own id).
constexpr int kHdLeftUp = 0x202, kHdRightUp = 0x205, kHdMiddleUp = 0x208, kHdWheel = 0x20a;
// Virtual keys HD asks GetKeyState for (0x01004eb0).
constexpr int kVkShift = 0x10, kVkControl = 0x11, kVkAlt = 0x12;

// 0x01005940.
void HdCompactBackpack(game::HeroState& h);

// 0x01011b50 (hero, index): shows the artifact, or asks; true when the backpack changed.
bool HdBackpackRightClick(ScreenWorld& world, game::HeroState& h, int index);

// The window 0x01034120: x, y of the box on the whole surface. choice: the cell, kNothing or kChanged (a right click
// changed the backpack: the caller opens it again).
class HdBackpackWindow : public AdvPopup {
public:
    enum : int { kNothing = -1, kChanged = -2 };
    enum : int { kCell0 = 1000, kIcon0 = 2000, kStatus = 0x309 };
    static constexpr int kColumns = 8, kBoxW = 0x195, kBoxH = 0x1cb;
    HdBackpackWindow(ScreenWorld& world, game::HeroState& hero, int x, int y);
    int WindowHandler(Message& msg) override;
    int choice = kNothing;

private:
    game::HeroState& hero_;
    TextWidget* status_ = nullptr;
};
// The window with its shadow (only the first one of a click has it), modal.
int RunHdBackpack(ScreenWorld& world, game::HeroState& hero, int x, int y, bool shadow);

// The window 0x01010ea0 over a body slot; x, y on the whole surface.
class HdSlotArtifacts : public AdvPopup {
public:
    enum : int { kIcon0 = 2000 };
    static constexpr int kColumns = 8;
    // The backpack's cells whose artifact fits the slot, dearest first, the scrolls after them by level.
    static std::vector<int8_t> Fitting(ScreenWorld& world, game::HeroState& hero, int slot);
    HdSlotArtifacts(ScreenWorld& world, game::HeroState& hero, int slot, std::vector<int8_t> cells, int x, int y);
    int WindowHandler(Message& msg) override;
    int boxX = 0, boxY = 0, boxW = 0, boxH = 0;

private:
    void PutOn(int cell);
    game::HeroState& hero_;
    int slot_;
    std::vector<int8_t> cells_;
};
// HD's second window, under that one: it saves the screen, and its handler (0x01011ad0) darkens the shadow and runs the
// other one at the first message it gets. That message is lost; the shadow goes with the background put back.
class HdUnderSlotArtifacts : public AdvPopup {
public:
    explicit HdUnderSlotArtifacts(HdSlotArtifacts& window);
    int WindowHandler(Message& msg) override;

private:
    HdSlotArtifacts& top_;
};
void RunHdSlotArtifacts(ScreenWorld& world, game::HeroState& hero, int slot, int x, int y);

}  // namespace h3::ui::screens
