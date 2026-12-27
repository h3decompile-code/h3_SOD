#pragma once
// The creature window (TViewArmyWindow, homm3-decomp viewarmywindow.cpp; GOG addresses): one army's whole record over
// the 298 x 311 CrStkPU.pcx plate.
//   Constructors: the battle stack 0x5f3360 (non-exact in homm3-decomp, 97.2: one stack slot), the army group's slot
//   0x5f3b50, the bare creature type 0x5f4210; destructor 0x5f45e0; convertID2HelpID 0x5f46c0; doModal 0x5f47f0;
//   windowHandler 0x5f4850; viewArmyCastSpellHandler 0x5f5030 (the Faerie Dragon's cast button).
//   The widget builders: createPortraitWidget 0x5f5060, createAttackWidget 0x5f5340, createDefenseWidget 0x5f55d0,
//   createDamageWidget 0x5f5860, createShotsWidget 0x5f5b30, createHitpointsWidget 0x5f5dd0,
//   createHitpointsLeftWidget 0x5f6070, createSpeedWidget 0x5f62f0, createSpellInfluenceWidgets 0x5f65b0,
//   createOkWidget 0x5f6870, createUpgradeWidget 0x5f6ae0, createDismissWidget 0x5f6d50 (createBackgroundWidget,
//   createNameWidget, createMoraleWidget, createLuckWidget and createRolloverWidget are inlined in the constructors).
//   Its callers: game::viewArmy 0x4c6c50 (ViewArmy below; the upgrade choice and the result are h3/town/upgrade.h's)
//   and combatManager::viewArmy 0x468860 (ViewBattleArmy).
// The hover latch g_lastViewArmyHoverId 0x68c660 outlives the window (ScreenWorld::viewArmyHover).
#include <array>
#include <string>
#include <utility>

#include "h3/combat/battle.h"
#include "h3/combat/morale_luck.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/town/recruit.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class ViewArmyWindow : public AdvPopup {
public:
    enum : int {
        kUpgrade = 300, kOk = 301, kAccept = 0x7802, kDismiss = 0x7803,
        kBackground = 200, kSprite, kSpriteBackground, kName, kNumber, kAttackLabel, kAttack, kDefenseLabel, kDefense,
        kShotsLabel, kShots, kDamageLabel, kDamage, kHealthLabel, kHealth, kHealthLeftLabel, kHealthLeft, kSpeedLabel,
        kSpeed, kMorale, kLuck, kSpell0, kSpell1, kSpell2, kRollover, kOkBorder
    };
    // TViewArmyWindow(armyType, x, y, showOk) GOG 0x5f4210.
    ViewArmyWindow(ScreenWorld& world, int creature, int x, int y, bool showOk);
    // TViewArmyWindow(group, iarmy, hero, town, x, y, upgrade, showDismiss, showOk, groupAlignments) GOG 0x5f3b50.
    ViewArmyWindow(ScreenWorld& world, const town::ArmyRef& group, int slot, const game::HeroState* hero,
                   const game::TownState* town, int x, int y, int upgrade, bool showDismiss, bool showOk,
                   bool groupAlignments);
    // TViewArmyWindow(army, x, y, showOk) GOG 0x5f3360: a stack of the battle (c and towns: the battle's context and
    // the game's towns the heroes' morale and luck read).
    ViewArmyWindow(ScreenWorld& world, const combat::Battle& b, combat::StackRef stack, int x, int y, bool showOk,
                   const combat::CombatContext& c, const combat::LuckMoraleWorld& towns);

    // doModal GOG 0x5f47f0: the animation timer, the upgrade and dismiss buttons disabled unless the current player is
    // the local human, heroWindow::doModal(0).
    void RunModal();
    int WindowHandler(Message& msg) override;

    int armyType = 0;               // +0x60
    int armySize = 0;               // +0x64
    int morale = 0;                 // +0x68
    std::string moraleHelp;         // +0x6c
    int luck = 0;                   // +0x7c
    std::string luckHelp;           // +0x80
    int upgrade = -1;               // +0x90 (the creature and battle constructors leave it unset)
    bool showingUpgradeButton = false, showingDismissButton = false, showingOkButton = false;  // +0x94..+0x96
    std::array<int, 3> influence{-1, -1, -1};  // +0x98
    std::array<int, 3> duration{};             // +0xa4
    TextWidget* rolloverWidget = nullptr;      // +0xb0
    IconWidget* spriteWidget = nullptr;        // +0xb4

private:
    void CreateBackground(const game::HeroState* hero);
    void CreateName(const char* name);
    void CreatePortrait(const char* sprite, int townType, int count);
    void CreateAttack(int normal, int current);
    void CreateDefense(int normal, int current);
    void CreateDamage(int low, int high, const game::HeroState* hero);
    void CreateShots(uint32_t flags, int normal, int current);
    void CreateHitpoints(int normal, int current);
    void CreateHitpointsLeft(int left);
    void CreateSpeed(int normal, int current);
    void CreateMorale(int value);
    void CreateLuck(int value);
    void CreateSpellInfluence(const combat::BattleStack& s);
    void CreateOk();
    void CreateUpgrade();
    void CreateDismiss();
    void CreateAbility(const char* text, bool rus = false);
    void CreateRollover();
    void AddAll();
    void SodSpExplain(int id);  // SoD_SP: a left click on the morale or the luck
    // convertID2HelpID GOG 0x5f46c0.
    static int HelpId(int id);
    // g_viewArmyHelp[helpId] (Help.txt's "View Army" block; 15 reads past the table: minename.txt's lines 0 and 1).
    const char* Help(int helpId, bool rclick) const;
};

// HD.SoD's HiHook on viewArmy 0x4c6910 (HD_SOD 0x0103be50, no setting), before it: an army of the town's visiting or
// garrison hero shown without him gets him; a hero's stack can be dismissed only when he is the local player's and has
// another. No hero: nothing changes.
void HdViewArmyArguments(const std::vector<game::HeroState>& heroes, const town::ArmyRef& group, const game::TownState* town,
                         int localPlayer, const game::HeroState*& hero, bool& showDismiss);

// game::viewArmy GOG 0x4c6c50 (group, iarmy, hero, town, x, y, showDismiss, isQuickView): the upgrade the window
// offers (h3/town/upgrade.h ViewArmyUpgrade), the Angelic Alliance of the town's owner, else of the hero's owner (or
// the hero's own), the window as a quick view or modally, then the dismiss or the upgrade (ViewArmyResult, the
// current player pays).
void ViewArmy(ScreenWorld& world, const town::ArmyRef& group, int slot, const game::HeroState* hero,
              const game::TownState* town, int x, int y, bool showDismiss, bool quickView);
// TViewArmyWindow(creature, x, y, buttons) run modally (doModal) or as a quick view (heroWindowManager::doQuickView).
// center: heroWindow::centerWindow(-1, -1) before (the Hill Fort, the altar, the skeleton transformer).
void ViewCreature(ScreenWorld& world, int creature, int x, int y, bool showOk, bool quickView, bool center = false);

// combatManager::viewArmy GOG 0x468860 (army, isQuickView): the window placed by the stack's cell (refX - 149, refY -
// 140 clamped to 0..502, 0..275); modally, the OK of the Faerie Dragon's cast button returns true (the caller then
// casts the stack's spell: initiateSpell(faerieDragonSpell, 1), and a pending move (nextAction 1) becomes a cast 10).
bool ViewBattleArmy(ScreenWorld& world, const combat::Battle& b, combat::StackRef stack, int refX, int refY,
                    bool quickView, const combat::CombatContext& c, const combat::LuckMoraleWorld& towns);
// The window's place, from the corner of the centred 800x600; on a larger screen it goes as far as the screen
// reaches (HD_SOD 0x010393e0).
std::pair<int, int> BattleArmyPlace(int refX, int refY);

}  // namespace h3::ui::screens
