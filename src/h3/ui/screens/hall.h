#pragma once
// The town hall's build window (homm3-decomp townmgr.cpp, castle.cpp; GOG addresses): THallWindow's constructor
// 0x5c9be0 and destructor 0x5cc910, its windowHandler 0x461ab0, townManager::setupCastle 0x461190 (the page's
// buildings and states from h3/town/town_rules.h's SetupHall) and the window part of townManager::doHall 0x5d27b0.
// The purchase window (townManager::buyBuild 0x5d5f30 with TBuyBuildWindow) is the host's.
#include <array>
#include <cstdint>

#include "h3/content/ids.h"
#include "h3/game/game_ids.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

// townManager's fields the town's windows use (+0x194 lastHover, +0x198 lastQualifier, +0x1a0 canBuyMask, +0x1a8
// canBuildMask, +0x1cc currentDwellingIdOff) and g_castleBuildOrder 0x694e70.
struct TownManagerState {
    int lastHover = -1, lastQualifier = -1;
    uint64_t canBuy = 0, canBuild = 0;
    std::array<uint8_t, 18> buildOrder{};
    std::array<uint8_t, game::kDwellingLevelCount> currentDwelling{};  // the fort's rows: the dwelling level shown (7.. the upgraded)
};

class HallWindow : public AdvPopup {
public:
    enum : int {
        kFrame0 = 0x190, kName0 = 0x258, kIcon0 = 0x2bc, kButton0 = 0x320, kSlots = 18, kResourceText0 = 0x3e9,
        kResourceBorder0 = 0x3f1, kRolloverFirst = 0x1f5, kRolloverText = 0x1f6, kExit = 0x7800
    };
    HallWindow(ScreenWorld& world, TownManagerState& town, int which);
    int WindowHandler(Message& msg) override;
    Whose OriginalPlace(int& x, int& y) const override;  // a recording's places (window.h)
    void PlaceHere(int& x, int& y) const override;
    TownManagerState& town;
};

// setupCastle(window, isReset): the hall page's slots, masks and states into the window (nullopt of SetupHall:
// refused, nothing set).
void SetupCastle(ScreenWorld& world, TownManagerState& town, Window& window);

// doHall's window part: THallWindow of the town's type, setupCastle, the popup's small resource bar, drawWindow,
// updateScreen, doModal.
void RunHall(ScreenWorld& world, TownManagerState& town);

// The building ids hall.cpp uses (its anonymous namespace pulls them in; the .cpp's line numbers are recorded by its
// refusals, so they live here).
namespace hall_ids {
using Bld = content::BuildingId;
constexpr int kShipyard = content::Raw(Bld::Shipyard), kCapitol = content::Raw(Bld::Capitol),
              kShip = content::Raw(Bld::Ship), kGrail = content::Raw(Bld::Grail), kDecor27 = content::Raw(Bld::Decor27),
              kDecor28 = content::Raw(Bld::Decor28), kDecor29 = content::Raw(Bld::Decor29),
              kLastBuilding = content::Raw(Bld::Dwelling7Upgraded);
}  // namespace hall_ids

}  // namespace h3::ui::screens
