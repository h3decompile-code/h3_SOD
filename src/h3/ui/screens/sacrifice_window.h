#pragma once
// The Altar of Sacrifice's window (homm3-decomp sacrifice_window.cpp; GOG addresses): type_artifact_offering::set
// 0x55fc30, the slot widgets' handleClick 0x55fce0 (doll), 0x55fd10 (backpack), 0x55fd40 (offering), 0x55fda0
// (army), the constructor 0x55fdd0 with createArtifactWidgets 0x560380, createCreatureWidgets 0x5610f0 and
// createCreatureIcons 0x561f70, the destructor (implicit.csv), updateExperience 0x562500 (convertWithCommas 0x562660),
// updateSlot 0x562840, updateAllSlots 0x5629e0, setArtifactMode 0x562a20 (updateBackpack expanded), updateOffering
// 0x562c70, updateCreatureOffering 0x562da0 (sacrificeValue expanded), setCreatureMode 0x563150, artifactClick
// 0x5632a0 and backpackClick 0x5636c0 (pickUpArtifact, putDownArtifact expanded), updateArtifactWidget 0x5639e0,
// updateArtifactOffering 0x563a40, offeringClick 0x563a80, scrollBackpackLeft 0x563da0 / Right 0x563f00,
// emptyBackpack (EmptyBackpackClick), allArtifacts 0x564340 (addArtifact expanded), sacrifice (SacrificeClick), sacrificeCreatures
// 0x564910 (clear and returnArtifact expanded), exitClick 0x564a80, setCreatureSacrifice 0x564c00, allCreatures
// 0x564cf0 (getMaxAmount expanded), maxCreatures 0x564de0, sacrificeArtifacts 0x564e70, creatureClick 0x564fe0,
// creatureSliderChange 0x565380, doModal 0x5653b0, handleWidgetHover 0x5653f0, exitDialog 0x565430, windowHandler
// 0x5666f0 (shared with the skeleton transformer). advManager::dispatchEvent opens it for a human at an altar.
//
// The original's behaviour kept as it is:
//  - hero::getEquippedArtifacts(1) counts nothing (its war-machine test is inverted), so "sacrifice all" is enabled
//    only by a backpack artifact;
//  - Escape does nothing (the OK button's only hotkey is Enter); exitDialog (CAdvPopup's on an expired turn timer)
//    returns only the artifact held on the cursor: the artifacts put on the altar and not sacrificed are lost, while
//    the OK button (exitClick) returns them;
//  - sacrificing artifacts destroys the held artifact too (its value was counted when it was picked up).
// hero::giveExperience(total, 1, 1) of the sacrifice is the caller's (it may open the level-up window).
#include <array>
#include <functional>
#include <string>
#include <vector>

#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

// type_artifact_offering: an artifact with its source slot (19: the backpack) and its experience.
struct ArtifactOffering {
    int32_t id = -1, extra = -1;
    int32_t source = 0, value = 0;
};

class SacrificeWindow;

// The doll, backpack and offering slots and the army slots (iconWidget + the slot; the army's left pane flag).
class SacrificeSlot : public IconWidget {
public:
    enum Kind { kDoll, kBackpack, kOffering, kArmy };
    SacrificeSlot(Ui& ui, int x, int y, int w, int h, int id, const char* image, Kind kind, int slot, bool leftPane);
    bool HandleClick(bool down, bool right) override;
    Kind kind;
    int slot;
    bool leftPane;
};

class SacrificeWindow : public AdvPopup {
public:
    // hero::giveExperience(amount, check 1, the cap window 1) of the window's hero; false: not reproduced.
    using GiveExperience = std::function<bool(int hero, int amount)>;
    struct CreatureOffering {  // type_creature_offering
        IconWidget* icon = nullptr;
        IconWidget* sourceFrame = nullptr;
        TextWidget* countText = nullptr;
        IconWidget* selection = nullptr;
        IconWidget* offeringFrame = nullptr;
        TextWidget* experienceText = nullptr;
        int group = 0;
        int amount = 0;
    };

    SacrificeWindow(ScreenWorld& world, int hero, int curPlayer, GiveExperience giveExperience);
    void DoModal(bool fade) override;
    int WindowHandler(Message& msg) override;
    void HandleWidgetHover(Widget* w) override;
    int ExitDialog(Message& msg) override;

    void ArtifactClick(int slot, bool right);
    void BackpackClick(int slot, bool right);
    void OfferingClick(int slot, bool right);
    void CreatureClick(int slot, bool right, bool leftPane);
    void SetArtifactMode();
    void SetCreatureMode();
    void UpdateExperience();
    void UpdateSlot(int slot);
    void UpdateAllSlots();
    // hdKnown: HD's setIconFrame hook knows this copy of the loop (all but the empty backpack button's, GOG 0x564060).
    void UpdateBackpack(bool hdKnown = true);
    void UpdateArtifactOffering(int slot);
    void UpdateCreatureOffering(CreatureOffering& c);
    void SetCreatureSacrifice(int slot, int amount);
    int MaxAmount(int slot) const;
    void PickUpArtifact(const game::HeroArtifact& a, int slot, bool newArtifact);
    void PutDownArtifact(bool changeExperience);
    bool AddArtifact(const game::HeroArtifact& a, int source);
    void EmptyBackpack(bool hdKnown = true);
    void ReturnArtifact(const ArtifactOffering& a);
    void Clear();
    void Sacrifice();
    // type_artifact_offering::set: the class's experience (treasure 1000, minor 1500, major 3000, relic 6000) times
    // the hero's experience factor.
    ArtifactOffering Offering(const game::HeroArtifact& a, int source) const;
    game::HeroState& Hero() const { return world.game->heroes[size_t(hero)]; }

    int hero;                                   // +0x60
    // hero::giveExperience GOG 0x4e33b0 (total, 1, 1): Visit::AltarOfSacrifice's callback.
    std::function<bool(int hero, int amount)> giveExperience;  // GiveExperience
    ArtifactOffering holding;                   // +0x64
    bool sacrificingArtifacts = false;          // +0x74
    bool canSacrificeArtifacts = false;         // +0x75
    bool canSacrificeCreatures = false;         // +0x76
    int32_t totalExperience = 0;                // +0x78
    TextWidget* experienceText = nullptr;       // +0x7c
    TextWidget* experienceTotalText = nullptr;  // +0x80
    TextWidget* currentArtifactValue = nullptr; // +0x84
    TextWidget* creatureName = nullptr;         // +0x88
    TextWidget* rollover = nullptr;             // +0x8c
    IconWidget* currentArtifact = nullptr;      // +0x90
    Slider* slider = nullptr;                   // +0x94
    FuncButton* leftBackpack = nullptr;         // +0x98
    FuncButton* rightBackpack = nullptr;        // +0x9c
    FuncButton* emptyBackpack = nullptr;        // +0xa0
    FuncButton* sacrificeButton = nullptr;      // +0xa4
    FuncButton* allArtifactsButton = nullptr;   // +0xa8
    FuncButton* creaturesButton = nullptr;      // +0xac
    FuncButton* maxCreaturesButton = nullptr;   // +0xb0
    FuncButton* allCreaturesButton = nullptr;   // +0xb4
    FuncButton* artifactsButton = nullptr;      // +0xb8
    std::vector<ArtifactOffering> offerings;    // +0xbc
    std::vector<TextWidget*> offeringValues;    // +0xcc
    std::vector<IconWidget*> offeringIcons;     // +0xdc
    std::vector<IconWidget*> slotBacks;         // +0xec
    std::vector<IconWidget*> slots;             // +0xfc
    std::vector<IconWidget*> backpack;          // +0x10c
    std::array<CreatureOffering, game::kArmySlotCount> creatures;  // +0x11c
    CreatureOffering current;                   // +0x1fc
    std::vector<Widget*> artifactWidgets, creatureWidgets;  // +0x21c, +0x22c
};

// The window over the hero (type_sacrifice_window(hero, curPlayer)), centred and run modally.
void RunSacrifice(ScreenWorld& world, int hero, int curPlayer, SacrificeWindow::GiveExperience giveExperience);
// The exit and "sacrifice creatures" buttons' callbacks (msg.window the window, codeX the button's event).
int SacrificeExitClick(Message& msg);
int SacrificeCreaturesClick(Message& msg);

// The artifact classes sacrifice_window.cpp prices (ArtifactInfo::artClass bits; artraits.txt's class letter).
namespace sacrifice_window_ids {
constexpr int kClassTreasure = 2, kClassMinor = 4, kClassMajor = 8, kClassRelic = 16;
}  // namespace sacrifice_window_ids

}  // namespace h3::ui::screens
