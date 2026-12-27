#pragma once
// The garrison windows (homm3-decomp townmgr.cpp; GOG addresses): two troop strips of townManager's over an army
// that belongs to no town.
//   type_garrison_base_window: constructor 0x5ce830, destructor 0x5d0580, setCommandAndText 0x5d05f0 (showText
//   inlined), windowHandler 0x5d0910 (viewArmy inlined).
//   type_monster_join_window: constructor 0x5d0b40. TGarrisonWindow: constructor 0x5d0e00.
//   doEventGarrison 0x5d1130, doMonsterJoinDialog(hero, type, amount) 0x5d11d0, doMonsterJoinDialog(hero, army,
//   flags) 0x5d12b0.
//   The townManager parts the windows reach without a town (m_townToView NULL): setArmyCommand 0x5c7400 (the
//   restriction without a town; joinDialog passed on as selectArmy's owner-cell flag), selectArmy 0x5c8080,
//   armyCommand (inlined), doCommand 0x5d4c10 with isGarrison set (the creature window with no town, the hero
//   screen with redrawAdvScreen and the window redrawn, the split's restriction by strip only), resetStrips 0x5d5530.
// The strips are h3/ui/screens/town_screen.h's Strip; townManager's fields live in GarrisonManager, which outlives the
// windows as g_townManager does (the original leaks the two strips: the next window or town screen replaces them).
// Not modelled: ResourceManager::del_Spr_from_Cache; the windows' hover latch (+0x64, +0x68) is not initialized by
// the original (stack memory): the port starts it at -1.
#include <memory>
#include <optional>
#include <string>

#include "h3/town/recruit.h"
#include "h3/ui/screens/adv_popup.h"
#include "h3/ui/screens/town_screen.h"

namespace h3::ui::screens {

// ScreenHost::SplitStacks' town for the top strip's army of these windows (no hero's, no town's).
constexpr int kWindowArmy = -2;

// townManager's fields the garrison windows use (g_townManager 0x6994fc).
struct GarrisonManager {
    std::unique_ptr<Strip> garrisonStrip, heroStrip;  // +0x11c, +0x120
    Strip* currStrip = nullptr;                       // +0x124
    int currIndex = -2;
    Strip* srcStrip = nullptr;                        // +0x12c
    int srcIndex = -2;
    Strip* destStrip = nullptr;                       // +0x134
    int destIndex = -2;
    std::string statusText;                           // +0x144 (80 bytes)
    int lastHover = -1;                               // +0x194
    int command = 0;                                  // +0x19c (left by the town screen; 0 in a fresh manager)
    int divideStatus = 0;                             // +0x1c4
};

class GarrisonBaseWindow : public AdvPopup {
public:
    enum : int {
        kBackground = 148, kTopSlot0 = 0x73, kBottomOwner = 0x7c, kBottomSlot0 = 0x8c, kDivide = 154, kStatusBorder = 200,
        kStatusText = 201, kTitle = 203, kGarrisonIcon = 202, kCancel = 0x7800, kOk = 0x7802
    };
    // army: the top strip's (a garrison's or the monsters'); garrisonOwner its crest (-1: none, the troops fixed).
    GarrisonBaseWindow(ScreenWorld& world, GarrisonManager& m, int hero, int garrisonOwner, town::ArmyRef army);
    int WindowHandler(Message& msg) override;

    GarrisonManager& m;
    int hero;                 // +0x60
    int lastHover = -1;       // +0x64
    int lastQualifier = -1;   // +0x68
    uint8_t isJoinDialog = 0;  // +0x6c

protected:
    friend struct HdTownTestAccess;  // the HD stand's tests (tests/difftest/hd_diff_town.cpp)
    friend struct SodSpTownTestAccess;  // tests/difftest/hd_diff_sodsp_rest.cpp
    void SetCommandAndText(Message& msg);
    void ShowText();
    void ViewArmy();
    void ArmyCommand(Strip* which, int i, int shift);
    void SetArmyCommand(bool splitEnabled);
    void SelectArmy(Strip* from, int slot, bool isOwnerCell);
    void DoCommand(int inCommand);
    void ResetStrips();
    void SetStatus(std::string text);
    // Block B5: HD's hooks (HD.UI.Ext.TownMgr; garrison_window.cpp's end).
    int WindowHandlerOriginal(Message& msg);  // type_garrison_base_window::windowHandler GOG 0x5d0910
    void HdResetSelection();
    void HdExchangeArmies();
    bool HdSetArmyCommand(bool splitEnabled);
    bool HdDoCommand(int inCommand);
};

class MonsterJoinWindow : public GarrisonBaseWindow {
public:
    MonsterJoinWindow(ScreenWorld& world, GarrisonManager& m, int hero, town::ArmyRef monsters, bool leaveGuards);
};

class GarrisonWindow : public GarrisonBaseWindow {
public:
    GarrisonWindow(ScreenWorld& world, GarrisonManager& m, int hero, int garrisonOwner, town::ArmyRef army);
};

// doEventGarrison(hero, garrison): the owner's crest only when the troops can be removed, the window modally.
void RunGarrison(ScreenWorld& world, GarrisonManager& m, int hero, int owner, bool removable, town::ArmyRef army);
// doMonsterJoinDialog(hero, army, flags): the window over the monsters (flags: the mine's guards, "leave guards"),
// the adventure pointer shown, modally.
void RunMonsterJoin(ScreenWorld& world, GarrisonManager& m, int hero, town::ArmyRef monsters, bool leaveGuards);
// doMonsterJoinDialog(hero, type, amount): the same over a new army of one stack (armyGroup::add into the first slot).
void RunMonsterJoin(ScreenWorld& world, GarrisonManager& m, int hero, int type, int amount);

}  // namespace h3::ui::screens
