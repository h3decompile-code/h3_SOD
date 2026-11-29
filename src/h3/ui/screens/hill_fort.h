#pragma once
// The Hill Fort's window (homm3-decomp hillfortwindow.cpp; GOG addresses): THillFortWindow constructor 0x4e75f0,
// destructor 0x4e7e10, doModal 0x4e7e90, recalculate 0x4e7eb0, upgradeSlot 0x4e8500 (upgradeAll inlined),
// handleClick 0x4e8690, hillFortWindowHandler 0x4e8850 (updateHillFort inlined); g_hillFortWindow 0x699194,
// g_hillFortHoverId 0x67f184 (it outlives the window: HillFortMemory). The upgrades are h3/town/upgrade.h's
// (HillFortRecalculate, HillFortUpgradeSlot, HillFortUpgradeAll); the window keeps the slots' texts as the original's
// fixed buffers give them (a cost of ten digits or more runs on into the resource's text, a long "free" line is cut
// at ten characters by the resource's empty text).
#include <array>
#include <string>

#include "h3/town/upgrade.h"
#include "h3/ui/screens/screen.h"
#include "h3/ui/widgets.h"

namespace h3::ui::screens {

struct HillFortMemory {
    int hoverId = -1;  // g_hillFortHoverId
};

class HillFortWindow : public Window {
public:
    enum : int {
        kBackground = 200, kRollover = 201, kTitle = 202, kHeroPortrait = 203, kUpgradeAll = 204, kPortrait0 = 205,
        kNum0 = 212, kGoldIcon0 = 219, kGoldCost0 = 226, kResIcon0 = 233, kResCost0 = 240, kTotalIcon0 = 247,
        kTotalCost0 = 254, kUpgrade0 = 261, kOk = 0x7802
    };
    // hero: getCurrHero (the window reads it again at each use).
    HillFortWindow(ScreenWorld& world, HillFortMemory& memory, int hero);
    void Recalculate(bool drawDimmedButtons);
    void UpgradeSlot(int which, bool showMessage);
    void UpgradeAll();
    void HandleClick(Message& msg);
    void Update();
    // doModal: recalculate(0), then the window manager's doDialog with hillFortWindowHandler.
    void Run();

    ScreenWorld& world;
    HillFortMemory& memory;
    int hero;
    town::HillFort fort;                  // m_slot, m_totalCost, m_upgradeAllButtonState
    std::array<std::string, game::kArmySlotCount> countText, goldText, resourceText;
    TextWidget* rollover = nullptr;       // +0x29c
};

// The Hill Fort for a human (the visit, after the adventure pointer): the window centred, run modally and deleted.
void RunHillFort(ScreenWorld& world, HillFortMemory& memory, int hero);

}  // namespace h3::ui::screens
