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

class ResourceDisplay : public SubWindow {
public:
    enum { kTextId = 0x3e9, kDayId = 0x3f0, kBorderId = 0x3f1 };
    ResourceDisplay(ScreenWorld& world, Window* parent, bool isSmall);
    // update(drawRequested, update): the watched player's resources and the date.
    void Update(bool drawRequested, bool update);
    void Clear();

    ScreenWorld& world;
    bool isSmall;
    std::unique_ptr<BitmapBorder> background;
    std::array<std::unique_ptr<TextWidget>, 7> resources;
    std::array<std::unique_ptr<Border>, 7> icons;
    std::unique_ptr<TextWidget> day;

private:
    std::string DateText() const;
};

}  // namespace h3::ui::screens
