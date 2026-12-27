#pragma once
// HD Mod's box of a right click on an artifact of the adventure map (HD.TE's HiHook 0x413720 on advManager::quickInfo,
// handler 0x010b4f80; HD.UI.Ext.AdvMgr bit 4, Options::Hd::advMovementHints): the word "artifact", its picture and its
// name, over the cell.
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class HdArtifactView : public AdvPopup {
public:
    // (cellX, cellY): the cell of the view; word: the object's name.
    HdArtifactView(ScreenWorld& world, int artifact, const std::string& word, int cellX, int cellY);
};

}  // namespace h3::ui::screens
