#pragma once
// The building purchase window (homm3-decomp townmgr.cpp; GOG addresses):
//   TBuyBuildWindow: constructor 0x5d55c0, destructor 0x5d5b70, setPrerequisiteText 0x5d5be0, windowHandler 0x5d6810
//   (setRolloverText and the empty setRightClickText inlined); townManager::buyBuild 0x5d5f30 (the window, the cost's
//   icons, the quick view or the modal run, the payment).
// Not modelled: ResourceManager::del_Spr_from_Cache in the constructor and destructor (it frees cached sprites nobody
// references).
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class BuyBuildWindow : public AdvPopup {
public:
    enum : int { kRollover = 5, kStatusBorder = 6, kStatusText = 7, kCancel = 0x7801, kBuy = 0x7802 };
    BuyBuildWindow(ScreenWorld& world, int x, int y, int building);
    int WindowHandler(Message& msg) override;
    // setPrerequisiteText(town, building): the missing prerequisites (by name, wrapped to the rollover's width) or the
    // hall's refusal lines into the rollover text.
    void SetPrerequisiteText(const game::TownState& t, int building);

    TextWidget* rolloverText = nullptr;  // +0x60
    int buildingId = 0;                  // +0x64

private:
    void SetRolloverText(int codeY);
};

// townManager::buyBuild GOG 0x5d5f30 (building, infoOnly, quickView) on the viewed town: the window at (0xca, 0x28) with
// the cost's amounts and icons; a quick view, or modally (BUY dimmed for an info-only window); BUY pays the cost from the
// current player and sets the town manager's objToBuild (world.townObjToBuild; -1 otherwise). 1 when bought (0 for a
// quick view).
int RunBuyBuild(ScreenWorld& world, int building, bool infoOnly, bool quickView);

}  // namespace h3::ui::screens
