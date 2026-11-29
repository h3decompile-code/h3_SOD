#pragma once
// The blacksmith and the shipyard windows (homm3-decomp townmgr.cpp; GOG addresses):
//   TBlacksmithWindow: constructor 0x5d1360, destructor 0x5d1a30, setRightClickText 0x5d1aa0, setRolloverText
//   0x5d1b60, windowHandler 0x5d1c60; doBlacksmith 0x5d1d30 (g_blacksmithMachines 0x642e90, g_blacksmithArtifacts
//   0x6aa9f8).
//   TShipWindow: constructor 0x5d1ef0, destructor 0x5d2530, windowHandler 0x5d25a0 (setRolloverText inlined, its
//   setRightClickText empty); doShipyard 0x5d2720 (g_boatDefNames 0x68a340).
// The blacksmith's constructor leaves its hover latch (+0x60) uninitialized; the port starts it at -1. Not modelled:
// ResourceManager::del_Spr_from_Cache (it frees cached sprites nobody references).
#include <array>

#include "h3/map/newmap_tail.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

// g_blacksmithMachines (creatures) and the artifacts of g_blacksmithArtifacts, by town type.
constexpr std::array<int, 9> kBlacksmithMachines{146, 147, 148, 148, 147, 146, 148, 147, 146};
constexpr std::array<int, 9> kBlacksmithArtifacts{4, 6, 5, 5, 6, 4, 5, 6, 4};

class BlacksmithWindow : public AdvPopup {
public:
    enum : int { kTitle = 1, kCost = 3, kMachine = 6, kStatusBorder = 7, kStatusText = 8, kCancel = 0x7801, kBuy = 0x7802 };
    BlacksmithWindow(ScreenWorld& world, int heroId, int townType);
    int WindowHandler(Message& msg) override;

    int lastHover = -1;  // +0x60 (uninitialized in the original)
    int townType = 0;    // +0x64
    IconWidget* machineIcon = nullptr;  // +0x6c

private:
    void SetRightClickText();
    void SetRolloverText(int id);
};

class ShipWindow : public AdvPopup {
public:
    enum : int { kBoat = 6, kStatusBorder = 7, kStatusText = 8, kCancel = 0x7801, kBuy = 0x7802 };
    ShipWindow(ScreenWorld& world, int type);
    int WindowHandler(Message& msg) override;

    int boatFrame = 0;               // +0x60
    IconWidget* boatIcon = nullptr;  // +0x64

private:
    void SetRolloverText(int codeY);
};

// doBlacksmith GOG 0x5d1d30 (heroId, townType): without a hero a message; else the window modally, then for the current
// player as the local human with the buy button: the hero gets the machine's artifact (giveArtifact(art, 1, 1);
// `artifacts` the hero::giveArtifact context, a failure refuses), the current player's GOLD loses each entry of the
// machine's cost (the original subtracts all seven from gold) and the "bought" message.
void RunBlacksmith(ScreenWorld& world, int heroId, int townType, map::OwnedArtifactContext* artifacts);

// doShipyard GOG 0x5d2720 (type): the window modally. The purchase is the caller's (g_windowManager->m_dialogReturn ==
// kBuy).
void RunShipyard(ScreenWorld& world, int type);

}  // namespace h3::ui::screens
