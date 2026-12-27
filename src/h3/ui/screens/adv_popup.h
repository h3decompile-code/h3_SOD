#pragma once
// The adventure popups' base window and the resource bar (homm3-decomp advmgr.cpp, resourcedisplay.cpp; GOG
// addresses).
//   CAdvPopup (0x60): constructor 0x41b040, destructor 0x41b120, exitDialog 0x41b190 (vtable slot 14),
//   windowHandler 0x41b1c0 (slot 9). In a network game (g_remoteOn) the constructor raises the session's message
//   handler's popup latch (g_dPlay->getNetMsgHandler()->m_inPopup: world.netPump) and the destructor puts back what
//   it was (m_savedPlayerState).
//   TResourceDisplay (a TSubWindow): constructor 0x558ba0, destructor 0x558e80, update 0x558f20, clear 0x559020;
//   the slot order table g_resourceDisplayOrder 0x641008.
#include <array>
#include <memory>

#include "h3/ui/screens/screen.h"
#include "h3/ui/widgets.h"

namespace h3::ui::screens {

class AdvPopup : public WindowEx {
public:
    // CAdvPopup::CAdvPopup GOG 0x41b040.
    AdvPopup(ScreenWorld& world, int x, int y, int w, int h, uint32_t type) : WindowEx(*world.ui, x, y, w, h, type), world(world) {
        if (world.remoteOn && world.netPump) {
            if (world.netPump->InPopup()) savedPlayerState = 1;
            world.netPump->InPopup() = 1;
        }
    }
    // CAdvPopup::~CAdvPopup GOG 0x41b120.
    ~AdvPopup() override {
        // Inlined here: CDPlayHeroes::getNetMsgHandler GOG 0x5537a0 (world.netPump, host-supplied).
        if (world.remoteOn && world.netPump) world.netPump->InPopup() = savedPlayerState;
    }
    int WindowHandler(Message& msg) override;
    virtual int ExitDialog(Message& msg);

    ScreenWorld& world;
    int exitId = kMsgWidget;
    int exitCodeX = kEvEndDialog;
    int exitCommand = 0x7801;
    uint8_t savedPlayerState = 0;  // +0x5c
};

// HD lays the 800x600 screens out in another way when the screen has room for its borders: the resource bar above the status line, its numbers at
// other places, only the first of its icons answering. A place in the lower rows (left of the buttons) in the original's window and in this one:
// each resource stays itself (an icon without a place of its own becomes its number, which tells the same), the rest goes where nothing is.
struct BarPlaces {
    bool small = false;      // the bar of a town's pages and of the overview
    int spacing = 0;         // HD's, 0: no bar
    int firstRow = 555;      // from here down the rows are the status line's and the bar's
    bool hd = false;         // this window stands as HD's
    Window::Whose ToOriginal(int& x, int& y) const;
    void ToHere(int& x, int& y) const;
};

class ResourceDisplay : public SubWindow {
public:
    enum { kTextId = 0x3e9, kDayId = 0x3f0, kBorderId = 0x3f1 };
    // HD's bar on a larger screen (HD_SOD 0x0103ac30 asks which code makes it): the town's and its pages' (hd_kres4.pcx),
    // the kingdom overview's (hd_kresb.pcx), none on the mage guild's, the thieves' guild's and the puzzle's screens.
    enum class HdBar { kSame, kTown, kOverview, kNone, kPuzzle };
    ResourceDisplay(ScreenWorld& world, Window* parent, bool isSmall, HdBar hdBar = HdBar::kSame);
    // update(drawRequested, update): the watched player's resources and the date.
    void Update(bool drawRequested, bool update);
    void Clear();
    static BarPlaces PlacesOf(const Ui& ui, bool isSmall, HdBar bar);

    ScreenWorld& world;
    bool isSmall;
    std::unique_ptr<BitmapBorder> background;
    std::array<std::unique_ptr<TextWidget>, 7> resources;
    std::array<std::unique_ptr<Border>, 7> icons;
    std::unique_ptr<TextWidget> day;

private:
    void MakeHdBar(Window* parent, HdBar bar);
    std::string DateText() const;
};

}  // namespace h3::ui::screens
