#pragma once
// The hero screen (homm3-decomp hero.cpp; GOG addresses): THeroScreenWindow's constructor 0x4de710, destructor
// 0x4e1550, updateHeroLocator 0x4e1600, setupHeroView 0x4e1a50, exitDialog 0x4dd2a0, windowHandler 0x4dd2d0 (with the
// expanded handleArtifactClick, handleBackpackClick and the skill popups), updateSlot 0x4daf90, updateAllSlots
// 0x4db1d0, updateHeroScreenStatusBar 0x4db660 (heroMessageUpdate expanded); the free updateBackpack 0x4db1f0;
// hero::updateStats 0x4e16d0, hero::updateArmies 0x4d97f0, hero::heroScreenUpdate (expanded), hero::viewStat
// 0x4d9990, hero::viewArtifact 0x4d9a00, hero::showDisassembleArtifactDialog 0x4d9b30, showAssembleArtifactDialog
// 0x4d9cc0, type_artifact::getRolloverText 0x4db350 and getDescription 0x4db3e0, hero::getClassName,
// hero::getBiography 0x4d8fb0, hero::getBackpackError 0x4e2ed0, hero::addToBackpack 0x4e2f90 (with a slot); the
// window part of heroView 0x4e1800 (setWinText 0x5ffa30 with window 6).
// What other windows do (the creature window game::viewArmy, the quest log, the quick hero window, the morale and
// luck descriptions, the split window) goes through ScreenHost; the spellbook is spellbook.h's.
#include <cstdint>

#include "h3/content/ids.h"
#include "h3/game/hero_state.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

// The hero screen's globals: g_currentHero 0x698b20 (a hero index here), g_heroScreenHeroId 0x698a50,
// g_heroScreenNoDismiss 0x698a90, g_heroScreenHeroPosition 0x698a84, g_heroScreenDraggedArtifact 0x698a88,
// g_heroScreenArmySlot 0x697738, g_heroScreenArmyStripLive 0x698a44.
struct HeroScreenState {
    int currentHero = -1;
    int heroId = -1;
    int noDismiss = 0;
    int heroPosition = -1;
    game::HeroArtifact dragged;
    int armySlot = -1;
    int armyStripLive = 0;
};

// g_winSetup 0x68c710: {window, widget} of the 37 window help lines (jktext.txt, GameTexts' WinSetup lines).
struct WinSetupEntry {
    uint8_t window;
    uint16_t widget;
};
extern const WinSetupEntry kWinSetup[37];
// setWinText(window, id): each line of the window id set as its widget's text.
void SetWinText(const ScreenWorld& world, Window& w, int windowId);

class HeroScreenWindow : public AdvPopup {
public:
    enum : int {
        kArtifactSlot0 = 0x02, kArtifactHighlight0 = 0x15, kBackpack0 = 0x28, kPortrait = 0x2d, kPrimary0 = 0x32,
        kArmyIcon0 = 0x36, kArmyCount0 = 0x3d, kArmySlot0 = 0x44, kBackpackLeft = 0x4d, kBackpackRight = 0x4e,
        kSkillIcon0 = 0x4f, kSkillName0 = 0x57, kSkillLevel0 = 0x5f, kStatusBorder = 0x72, kStatusBar = 0x73,
        kMorale = 0x74, kLuck = 0x75, kSpecialtyIcon = 0x76, kLoose = 0x7a, kTight = 0x7c, kFormation = 0x7e,
        kMixedArmy = 0x7f, kQuestLog = 0x80, kDismiss = 0x81, kLocator0 = 0x82, kLocatorFrame = 0x8a,
        kSpecialtyText = 0x8b, kLevelClass = 0x8c, kCrest = 0x8d, kExit = 0x7800
    };
    HeroScreenWindow(ScreenWorld& world, HeroScreenState& state);
    // The dragged artifact goes back to the hero (giveArtifact(art, 0, 0)), the pointer is reset, no army slot.
    ~HeroScreenWindow() override;
    int WindowHandler(Message& msg) override;
    int ExitDialog(Message& msg) override;

    void SetupHeroView();
    void UpdateHeroLocator(int which);
    void UpdateHeroLocators();
    void UpdateSlot(int slot);
    void UpdateAllSlots();
    void UpdateBackpack();
    void UpdateStats();
    void UpdateArmies();
    void HeroScreenUpdate();
    void UpdateStatusBar(const Message& msg);

    HeroScreenState& state;
    int topHero = 0;  // +0x60

private:
    game::HeroState& Hero() const;
    void UpdateArtifactSlot(int id, int artifact);
    void MessageUpdate(const std::string& text);
    void HandleArtifactClick(int code, bool rightMouse);
    void HandleBackpackClick(int code, bool rightMouse);
    void ViewStat(int stat, bool quick);
    void ViewArtifact(const game::HeroArtifact& a, bool quick);
};

// hero::getClassName GOG 0x4d8f70 (the campaign's override for hero 27 in campaign 15).
std::string HeroClassName(const ScreenWorld& world, const game::HeroState& h);
// hero::getSpecificAbilityTextShort GOG 0x4d7220: the short text of the hero's specialty (by its id). nullptr: an id
// past the table (the original reads the exe data after it).
const char* SpecialtyShortText(const ScreenWorld& world, const game::HeroState& h);
// hero::getBiography, type_artifact::getDescription and getRolloverText, getArmyName.
std::string HeroBiography(const ScreenWorld& world, const game::HeroState& h, const game::HeroState& current);
std::string ArtifactDescription(const ScreenWorld& world, const game::HeroArtifact& a);
std::string ArtifactRollover(const ScreenWorld& world, const game::HeroArtifact& a);
const char* ArmyName(const ScreenWorld& world, int type, int count);
// hero::getPrimarySkill: above 99 is 99; at most 0: 0 for attack and defense, 1 for power and knowledge.
int PrimarySkill(const game::HeroState& h, int skill);
// hero::viewArtifact: the description box (modal, or the quick view).
void ViewArtifact(const ScreenWorld& world, const game::HeroArtifact& a, bool quick);
// hero::addToBackpack(art, slot) (game::AddToBackpack): refused with 64 or more or for a war machine (3..6); slot
// -1: the first free entry; an occupied entry moves the rest up by one. A write past the backpack adds nothing here.
bool PutInBackpack(game::HeroState& h, const game::HeroArtifact& art, int slot);

// The window part of heroView(heroId, noDismiss, alreadyFaded, quickView): the state set, the window with setWinText,
// the hero's position among the local player's heroes, setupHeroView, then doModal (doQuickView when quick) and the
// window deleted. The adventure map's part (demobilizing, reseeding, the dismissal) stays with the caller.
void RunHeroView(ScreenWorld& world, HeroScreenState& state, int heroId, int noDismiss, bool quickView);

// The ids, flags and counts hero_screen.cpp uses (its anonymous namespace pulls them in; the .cpp's line numbers are
// recorded by its refusals, so its new constants live here).
namespace hero_screen_ids {
using Art = content::ArtifactId;
using Bld = content::BuildingId;
constexpr int kTightFormation = 1, kTacticsFormation = 2;  // HeroState::unk48: the formation buttons' bits
constexpr int kMapKindSod = 2;                             // NewMapGame::mapKind: 0 RoE, 1 AB, 2 SoD
constexpr int kArtifactFrameHighlight = 0x90, kArtifactFrameLocked = 0x91;  // artifact.def past the artifacts
// The campaign portrait whose biography is its own text row (HeroBiography), outside campaign 20.
constexpr int kGeneralKendal = content::Raw(content::HeroId::GeneralKendal), kKendalBioCampaign = 20;
constexpr int kVisibleBackpackSlots = 5;                   // the backpack row's cells
constexpr int kHeroLocatorCount = 8;                       // the locator column: a player's heroes (8 at most)
// twcrport.def / cprsmall.def: frame 2 + creature id (0 an empty cell, 1 the selector).
constexpr int kCreatureIconFrame0 = 2;
}  // namespace hero_screen_ids

}  // namespace h3::ui::screens
