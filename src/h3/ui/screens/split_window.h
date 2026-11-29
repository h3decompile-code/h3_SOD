#pragma once
// The window that splits a stack between two army slots (homm3-decomp armygrp.cpp; GOG addresses): TSplitWindow's
// constructor 0x449790, destructor 0x449e20 and windowHandler 0x44a180 (with the inlined setRolloverText and
// updateSplitArmy), splitSliderCallback 0x4496c0, and the dialog armyGroup::splitArmy 0x449e90 that opens it (its
// limits and the accepted amount are h3/town/strips.h's SplitArmyLimits / SplitArmyAccept).
#include "h3/town/recruit.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class SplitWindow : public AdvPopup {
public:
    enum : int {
        kBackground = 0, kTitle = 1, kSourceIcon = 2, kDestinationIcon = 3, kSourceEntry = 4, kDestinationEntry = 5,
        kSlider = 6, kStatusBorder = 7, kStatusText = 8,
        kClose = 0x7800, kCancel = 0x7801, kAccept = 0x7802  // DIALOG_RETURN_SPLIT_*
    };
    SplitWindow(ScreenWorld& world, int x, int y, int creature);
    ~SplitWindow() override;
    int WindowHandler(Message& msg) override;
    // updateSplitArmy(update): both entries show their numbers; the window is drawn when asked.
    void UpdateSplitArmy(bool update);

    int creature;
    int32_t sourceTroops = 0, destinationTroops = 0, totalTroops = 0;
    int8_t minimumTransfer = 0, sourceMustKeep = 0;  // +0x78, +0x79
    TextEntry* sourceEntry = nullptr;
    TextEntry* destinationEntry = nullptr;
    Slider* splitSlider = nullptr;

private:
    void SetRolloverText(int codeY);
};

// armyGroup::splitArmy GOG 0x449e90 (srcIndex, dest, destIndex, srcRestricted, destRestricted): the window over the
// two slots (the slider at the destination's amount less the minimum transfer, the destination's entry focused),
// modal; accepted (0x7802), the destination gets the clamped amount of the source's creature and the source the rest.
// A creature past the table: refused (the original reads past its traits), nothing changes.
void SplitArmy(ScreenWorld& world, town::ArmyRef src, int srcIndex, town::ArmyRef dest, int destIndex,
               bool srcRestricted, bool destRestricted);

}  // namespace h3::ui::screens
