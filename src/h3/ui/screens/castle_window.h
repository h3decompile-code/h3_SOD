#pragma once
// The fort window (homm3-decomp townmgr.cpp; GOG addresses): TCastleWindow's constructor 0x5d86f0 (the Dungeon's
// portal row: town::setSummoningGenerator, h3/adv/new_week.h), destructor 0x5dcb80, setRolloverText 0x5dcbf0 (showText
// inlined), recruit 0x5dce50, windowHandler 0x5dcf80 (the creatures' animation on the game's rand),
// townManager::setupWell 0x5dd390 and the fort's arm of townManager::main (the window, setupWell, the resource bar,
// doModal). The recruit dialogs are recruit_window.h's. Not modelled: ResourceManager::del_Spr_from_Cache (it frees
// cached sprites nobody references) and the network handler's resource bar.
#include <array>

#include "h3/town/recruit.h"
#include "h3/ui/screens/adv_popup.h"
#include "h3/ui/screens/hall.h"

namespace h3::ui::screens {

class CastleWindow : public AdvPopup {
public:
    enum : int {
        kIcon0 = 1, kName0 = 9, kCreatureName0 = 0x19, kAvailable0 = 0x21, kAttack0 = 0x29, kDefense0 = 0x31,
        kRow0 = 0x11, kLabel0 = 0x39, kDamage0 = 0x69, kHealth0 = 0x71, kSpeed0 = 0x79, kGrowth0 = 0x81,
        kStatusBorder = 0x89, kStatusText = 0x8a, kResourceText0 = 0x3e9, kResourceBorder0 = 0x3f1, kExit = 0x7800
    };
    CastleWindow(ScreenWorld& world, TownManagerState& town, const town::RecruitWorld& rw);
    int WindowHandler(Message& msg) override;

    TownManagerState& town;
    town::RecruitWorld rw;
    bool use8 = false;                      // +0x60: the Dungeon's portal row
    ResourceDisplay* bank = nullptr;        // +0x64
    std::array<IconWidget*, 8> sprites{};   // +0x68
    int castleType = 7;                     // +0x88: the fort, citadel or castle

private:
    void SetRolloverText(const Message& msg);
    void Recruit(int row);
};

// townManager::setupWell(window): g_castleOpen := 1, the player colours, each row's dwelling (the upgraded one when
// built) into town.currentDwelling, its picture, name, stock, creature and statistics, growth (getGrowthRate); the
// portal row's.
void SetupWell(ScreenWorld& world, TownManagerState& town, CastleWindow& window);

// The fort's arm of townManager::main: the window, setupWell, a small resource bar (update(1, 0)), drawWindow,
// g_timers[0] := GameTime::get() + 100, doModal; then the bar and the window are deleted.
void RunCastle(ScreenWorld& world, TownManagerState& town, const town::RecruitWorld& rw);

}  // namespace h3::ui::screens
