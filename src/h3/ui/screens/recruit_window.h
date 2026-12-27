#pragma once
// The recruit dialog's window (homm3-decomp recruit.cpp; GOG addresses): TRecruitWindow's constructor 0x54e850,
// destructor 0x54fb20 and addCreatureWidgets 0x54fb90; recruitUnit's open 0x54fea0, close 0x5502d0, update 0x5503a0
// (its widgets; the numbers are h3/town/recruit.h's Update), main 0x550940 with the inlined setRolloverText, and
// recruitSliderCallback 0x54e800. The dialog runs as a manager in executive::doDialog (screen.h). The creature's
// window (TViewArmyWindow) is the host's.
#include <array>

#include "h3/content/ids.h"
#include "h3/town/recruit.h"
#include "h3/ui/screens/screen.h"
#include "h3/ui/widgets.h"

namespace h3::ui::screens {

class RecruitManager;

class RecruitWindow : public Window {
public:
    enum : int {
        kTitle = 0x226, kGoldPerTroop = 0x200, kResourcePerTroop = 0x204, kAvailable = 0x209, kQuantity = 0x20e,
        kTotalGold = 0x212, kTotalResource = 0x213, kResourceIcon = 0x1fc, kTotalResourceIcon = 0x211,
        kMaximum = 0x214, kCreature0 = 0x21a, kStatusBorder = 0x230, kStatusText = 0x231, kCancel = 0x7801,
        kAccept = 0x7802
    };
    RecruitWindow(ScreenWorld& world, int x, int y, int altResource, RecruitManager& info);
    RecruitManager& info;
    Slider* quantitySlider = nullptr;
    Button* maximumButton = nullptr;
    Button* acceptButton = nullptr;
    std::array<IconWidget*, 4> creatures{};

private:
    void AddCreatureWidgets(ScreenWorld& world, int x, int y, int creature, int slot);
};

class RecruitManager : public Manager {
public:
    RecruitManager(ScreenWorld& world, town::RecruitUnit& unit, const town::RecruitWorld& rw)
        : world(world), u(unit), rw(rw) {}
    int Open() override;
    void Close() override;
    int Main(Message& msg) override;
    // recruitUnit::update(newMonster, slot): the numbers (town::Update) and the window's texts, buttons and frames.
    void Update(bool newMonster, int slot);

    ScreenWorld& world;
    town::RecruitUnit& u;
    town::RecruitWorld rw;
    std::unique_ptr<RecruitWindow> window;
    int updateNeeded = 0, errorExit = 0;
    uint32_t savedMenu = 0;  // g_recruitSavedMenu [0x69d5f4]: the menu before the window, given back by Close

private:
    int OpenOriginal();               // recruitUnit::open GOG 0x54fea0
    int MainOriginal(Message& msg);   // recruitUnit::main GOG 0x550940
    void HdSetAmount(int n);          // block B5: HD's FUN_01038a00 (UI.RecruitDlg.AutoSet)
    void SetRolloverText(int codeY);
    int Finish(Message& msg);
};

// g_executive->doDialog(new recruitUnit(...)): the dialog over a prepared recruitUnit (town::TownRecruit,
// PortalRecruit). Returns the executive's dialog return. Every recruitUnit constructor sets g_timers[0] (the
// animation's timer) to GameTime::get() + 100: the caller does it with the unit.
int RunRecruit(ScreenWorld& world, town::RecruitUnit& unit, const town::RecruitWorld& rw);
// A town's dwelling: recruitUnit(town, dwelling, inTownMainScreen) 0x551560 (town::TownRecruit, and g_timers[0], the
// animation's timer, set to GameTime::get() + 100), then RunRecruit. -1: not reproduced.
int RunTownRecruit(ScreenWorld& world, const town::RecruitWorld& rw, int town, int dwelling, int inTownMainScreen);

// quickViewRecruit GOG 0x551780 (creature, &count): TRecruitQuickWindow(356, 16) (GOG 0x551670: heroWindow 160 x 320,
// 49 widget slots reserved) with the creature's name, picture and background, "Available: n", the cost per troop in
// gold and in the creature's other resource (the first of the six non-zero ones), shown by
// heroWindowManager::doQuickView until the right button is released. The original never deletes the window.
// Inlined here: getMonsterCost GOG 0x54e7c0 (the creature's seven costs).
void QuickViewRecruit(ScreenWorld& world, int creature, int count);

// The ids recruit_window.cpp uses (its anonymous namespace pulls them in; the .cpp's line numbers are recorded by its
// refusals, so they live here).
namespace recruit_window_ids {
using Cr = content::CreatureId;
// getAlignment: on an RoE map the four base elementals (112..115) have no town.
constexpr int kFirstElemental = content::Raw(Cr::AirElemental), kLastElemental = content::Raw(Cr::WaterElemental);
constexpr int kFirstSiegeEngine = content::Raw(Cr::Catapult), kLastSiegeEngine = content::Raw(Cr::AmmoCart);
constexpr int kGold = content::Raw(content::Resource::Gold);
constexpr int kMapKindRoe = 0;  // NewMapGame::mapKind: 0 RoE, 1 AB, 2 SoD
}  // namespace recruit_window_ids

}  // namespace h3::ui::screens
