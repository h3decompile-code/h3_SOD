#pragma once
// The mage guild window (homm3-decomp townmgr.cpp; GOG addresses): TMageGuildWindow's constructor 0x5cc980,
// destructor 0x5ce150, setRolloverText 0x5ce1c0, windowHandler 0x5ce370; townManager::setupMage 0x5d6ef0 and the
// window part of townManager::handleMageGuildClick 0x5ce560 (the spellbook purchase in front of it is
// h3/town/town_services.h's). Not modelled: ResourceManager::del_Spr_from_Cache in the constructor and destructor
// (it frees cached sprites nobody references; it changes no picture).
#include "h3/content/ids.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

// g_mageGuildDefNames 0x68a31c: the guild picture of each town type.
extern const char* const kMageGuildPictures[9];

class MageGuildWindow : public AdvPopup {
public:
    enum { kStatusBarId = 2, kStatusTextId = 3, kExitId = 0x7800 };
    explicit MageGuildWindow(ScreenWorld& world);
    int WindowHandler(Message& msg) override;
    Whose OriginalPlace(int& x, int& y) const override;  // a recording's places (window.h)
    void PlaceHere(int& x, int& y) const override;
    void SetRolloverText(int codeY);

private:
    void HdLayout();
    static constexpr int kExitX = 744, kExitY = 540;
    int hdShift = 0;  // how much lower the scrolls stand
};

// townManager::setupMage: the player colours, then each of the 5 x 6 slots: a frame (TPMageS.def, ids 10 + level * 6 +
// slot) drawn unless the slot is absent (past the level's base count, +1 for the Tower's library, or the level not
// legal), frame 1 when empty; the scroll (spellscr.def, ids 40..) shows the spell (70 for the Conflux with the Grail)
// on known slots, hidden on the others.
void SetupMage(const ScreenWorld& world, Window& window);

// The window part of handleMageGuildClick: the window, setupMage, the popup's resource bar (createPopupBank: a small
// TResourceDisplay updated and drawn), drawWindow, updateScreen and doModal; then the bar and the window are deleted.
void RunMageGuild(ScreenWorld& world);

// The ids mage_guild.cpp uses (its anonymous namespace pulls them in; the .cpp's line numbers are recorded by its
// refusals, so they live here).
namespace mage_guild_ids {
constexpr int kConflux = content::Raw(content::TownType::Conflux), kTower = content::Raw(content::TownType::Tower);
constexpr int kLibrary = content::Raw(content::BuildingId::TowerLibrary), kGrail = content::Raw(content::BuildingId::Grail);
}  // namespace mage_guild_ids

}  // namespace h3::ui::screens
