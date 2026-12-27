#pragma once
// The town screen (homm3-decomp townmgr.cpp, strip.cpp; GOG addresses):
//   townObject: constructor 0x5c2ea0, draw 0x5c2ff0 (drawOutline, drawHotspot and the destructor inlined; the
//   hotspot is Bitmap816::zBufferDraw 0x44fba0 / 0x44fdf0).
//   strip: constructor 0x5a9d20, draw 0x5a9d80, drawIcons 0x5a9db0 (drawNumber, drawSelector inlined), drawOwner
//   0x5aa060, drawMonster 0x5aa230.
//   TTownScreenWindow: constructor 0x5c34d0, destructor 0x5c58e0, updateTownLocator 0x5c5970, updateTownLocators
//   0x5c5aa0, setBonusDisplay 0x5c5b40 (doTownKnob and bonusRightClick inlined into main).
//   townManager: constructor 0x5c3310, setupExtraStuff 0x5c33f0, open 0x5c63c0, updateTownInfo 0x5c66d0, setupTown
//   0x5c6870, newStrips 0x5c6e10, unloadTown 0x5c70b0, close 0x5c71b0, setHeroCommand 0x5c7250, setArmyCommand
//   0x5c7400, setCommandAndText 0x5c77a0, selectArmy 0x5c8080 (armyCommand, showText, changeTown, drawTown and
//   swapHeroes inlined), main 0x5d3240 (exitTownManager inlined), doCommand 0x5d4c10, moveHeroToGarrison 0x5d5150,
//   moveHeroFromGarrison 0x5d5220, redrawTownScreen 0x5d5410, resetStrips 0x5d5530, cycleOutline 0x5d6910, buildObj
//   0x5d6a80, doPortalOfSummoning 0x5d2950, doSkeletonTransformer 0x5d2f90 (the window is the host's),
//   handleHallClick 0x5d30d0, doHall 0x5d27b0, getBuildingInfo 0x5d2a40, doUniversity 0x5d2da0 (the window is the
//   host's).
// The game state changes (the strips' commands, the purchases, the buildings) are h3/town's; the windows of the town's
// buildings are this directory's (hall, mage guild, fort, recruit, tavern, market, blacksmith, shipyard) or the
// host's (the university, the town gate, the skeleton transformer, the quick views).
// Not modelled: ResourceManager::del_Spr_from_Cache, the network (g_remoteOn: CTownNetMsgHandler; its gift
// handler 0x5c66b0 is not ported), the build cheat's latch g_pendingTownBuild (main reads it from
// TownScreenWorld::pendingBuild). playImmEffect (force feedback: no device) and CTurnDuration::pause/resume are
// the host's (ImmEffect, TurnTimerPause, TurnTimerResume).
// The status line (m_statusText, +0x144) is 80 bytes: a longer line overwrites the manager's next fields (refused).
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "h3/content/ids.h"
#include "h3/map/newmap_tail.h"
#include "h3/town/hd_buy_all.h"
#include "h3/town/hd_qam.h"
#include "h3/town/market.h"
#include "h3/town/recruit.h"
#include "h3/town/town_services.h"
#include "h3/ui/hd_click_rects.h"
#include "h3/ui/screens/adv_popup.h"
#include "h3/ui/screens/hall.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/town_exchange.h"

namespace h3::ui::screens {

// playerData::findTown(id) of the player's town list (see town_screen.cpp); record: the player's 0x168 bytes.
std::optional<int> FindTown(const map::PlayerState& player, const map::PlayerTowns& towns, int id,
                            const uint8_t* record);

class TownManager;

// What the town screen uses besides ScreenWorld: the h3/town contexts of the purchases and the windows it opens. A
// missing context refuses the action that needs it.
struct TownScreenWorld {
    town::RecruitWorld* recruit = nullptr;    // the recruit dialogs, the fort
    town::ServicesWorld* services = nullptr;  // buildObj (buildBuilding), the tavern, the mage guild's spellbook
    town::MarketWorld* market = nullptr;      // the marketplace, the artifact merchants, the freelancers
    town::Market* marketState = nullptr;      // the market's globals (they outlive the windows)
    map::OwnedArtifactContext* artifacts = nullptr;  // the blacksmith
    bool buildAllBuildings = false;           // g_buildAllBuildings 0x6aaa5c (setupExtraStuff)
    // advManager::heroSwap GOG 0x4aadf0 over the town screen (block B5, ExchangeHeroesCastle: the garrison's hero, the
    // visiting one; its trade request and window, without the adventure screen's redraw). Unset: refused.
    std::function<void(int garrisonHero, int visitingHero)> heroSwap;
    bool exchangeButton = false;  // our mod's button for it is made too, not the key E only
    int pendingBuild = -1;                    // g_pendingTownBuild 0x67832c: the build cheat's latch (main drains it)
};

// A building of the panorama (townObject, 0x2c bytes).
class TownObject {
public:
    TownObject(Ui& ui, int townType, int objPos, const char* basename);
    ~TownObject();
    TownObject(const TownObject&) = delete;
    TownObject& operator=(const TownObject&) = delete;
    void Draw(const TownManager& m, int incFrame, bool drawHotspots);

    Ui& ui;
    int currFrame = 0;
    res::Def* icon = nullptr;
    std::unique_ptr<Border> border;
    bool visible = true;
    int x = 0, y = 0, objId = 0, numFrames = 0, w = 0, h = 0;
    res::Pcx8Resource* outline = nullptr;
    res::Pcx8Resource* hotspot = nullptr;
};

// A troop strip (strip, 0x78 bytes): widget messages to the town window for the owner cell and the seven slots.
class Strip {
public:
    Strip(Window& win, int x, int y, int pos, int icons, int iconFrame, int owner, int hero, std::optional<town::ArmyRef> group,
          bool update, ScreenWorld& world);
    void Draw(int divideCreature);
    void DrawIcons(bool update, int divideCreature);

    int x = 0, y = 0, pos = 0, owner = 0;
    int current = -2;
    int icons = 0;
    Window* win = nullptr;
    std::optional<town::ArmyRef> group;  // m_group (none: an empty strip)
    int iconFrame = -1;
    int hero = -1;  // m_thisHero

private:
    void DrawOwner(int frame);
    void DrawMonster(int i, int frame);
    void DrawSelector(int i);
    ScreenWorld& world;
};

class GameChatEdit;

class TownScreenWindow : public Window {
public:
    enum : int {
        kCrest = 100, kGarrisonSelector0 = 115, kGarrisonPortrait = 122, kGarrisonPortraitSelector = 123,
        kPortrait = 124, kVisitingPortraitSelector = 125, kHeroSelector0 = 140, kPanorama = 147, kBottom = 148,
        kTownName = 149, kTownPortrait = 150, kStatusText = 151, kUpArrow = 152, kDownArrow = 153, kDivide = 154,
        kTown0 = 155, kHallIcon = 158, kCastleIcon = 159, kIncome = 160, kSelector = 163, kBonus0 = 164,
        kBonusText0 = 172, kExit = 0x7800,
        // the strips' cells (strip: pos 0 the garrison row, 1 the visiting hero's): creature, count text, selector
        kGarrisonCreature0 = 101, kGarrisonCount0 = 108, kHeroCreature0 = 126, kHeroCount0 = 133
    };
    TownScreenWindow(ScreenWorld& world, int currentTown);
    Whose OriginalPlace(int& x, int& y) const override;  // a recording's places (window.h)
    void PlaceHere(int& x, int& y) const override;
    void UpdateTownLocator(int i);
    void UpdateTownLocators();
    void SetBonusDisplay(game::TownState& t);
    void DoTownKnob(bool up);
    void BonusRightClick(int id);

    ScreenWorld& world;
    int topTown = 0;                                  // +0x4c
    std::vector<uint16_t> zBuffer;                    // +0x50
    std::array<IconWidget*, 8> growthBonusIcon{};    // +0x54
    std::array<TextWidget*, 8> growthBonusText{};    // +0x74
    std::array<int, 8> bonusCreatures{};              // +0x94
    int currentTownIndex = 0;                         // g_currentTownIndex 0x6aaa50
    Random* rng = nullptr;                            // the game's rand (setSummoningGenerator)
    // HD.TE's chat in the town (HiHook on the constructor, 0x010bfc70; HD.UI.Ext.TownMgr bit 2): the lines over the
    // panorama and the field over the status line. nullptr without HD's town manager.
    enum : int { kHdChatText = 7000, kHdChatEdit = 7001 };
    TextWidget* hdChatText = nullptr;
    GameChatEdit* hdChatEdit = nullptr;
    void MakeExchangeButton();
    ExchangeButton* exchangeButton = nullptr;  // nullptr: not made (TownScreenWorld::exchangeButton)
    void HdMakeChat();
    void HdDrawChat();  // 0x010bfc20: the last lines of the chat, drawn on the town
    HdClickRects hdPanel;                             // HD's creature panel on a larger screen (empty: the original's)
};

class TownManager : public Manager {
public:
    TownManager(ScreenWorld& world, TownScreenWorld& tw);
    ~TownManager() override;
    int Open() override;
    void Close() override;
    int Main(Message& msg) override;  // MainOriginal, or HdMain with HD's town manager (block B5)

    // m_command: what a click on a strip cell / portrait does (doCommand's cases; -1 none, -2 nothing selectable).
    enum : int {
        kDoSelect = 0, kDoViewArmy = 1, kDoMerge = 2, kDoMoveOrSwap = 3, kDoViewHero = 4, kDoSplit = 5,
        kDoHeroToGarrison = 7, kDoHeroFromGarrison = 8, kDoSwapHeroes = 9,
        // HD's (HD.UI.Ext.TownMgr, block B5): a hero's only stack of more than one creature onto an empty slot / the
        // same creature's slot moves all but one creature (HD_SOD FUN_010c95d0).
        kDoHdMoveAllButOne = 10, kDoHdMergeAllButOne = 11
    };

    // The parts the other town windows and the tests use.
    void SetupTown(bool fade);
    void RedrawTownScreen();
    void ResetStrips();
    void UpdateTownInfo();
    void BuildObj(int buildingId);
    void DrawTown(bool update, int incFrame, bool drawHotspots);
    game::TownState& Town() const { return world.Town(); }
    TownScreenWindow& Window() const { return *townWindow; }
    void HdRefreshAvailable();  // FUN_0100c6d0: the panel's numbers of creatures to recruit

    // Block B5: HD's town manager (HD.UI.Ext.TownMgr bit 1, Options::Hd::extTownMgr; HD_SOD.dll addresses at
    // 0x01000000, re/notes/hd_mod.md "Block B5"). HdResetSelection: FUN_0100f4b0 (no selection, the strips redrawn,
    // the divide button dimmed, the screen updated); HdExchangeArmies: FUN_0100f5c0 (F10 / Ctrl on a portrait: the
    // garrison's and the visiting hero's seven slots swapped); HdQamContext: the quick army helpers' context
    // (town/hd_qam.h) with the dismiss question.
    void HdResetSelection();
    void HdExchangeArmies();
    town::hdqam::Context HdQamContext();

    ScreenWorld& world;
    TownScreenWorld& tw;
    TownManagerState state;  // +0x194 lastHover, +0x198 lastQualifier, +0x1a0, +0x1a8, +0x1cc
    std::unique_ptr<BitmapBorder16> panorama;                 // +0x3c
    std::array<res::Def*, game::kDwellingLevelCount> monPix{};  // +0x40
    std::array<std::unique_ptr<TownObject>, game::kBuildingCount> townObjects;  // +0x5c
    int townObjectCount = 0;                                  // +0x10c
    int loadedTownType = -1;                                  // +0x110
    std::unique_ptr<TownScreenWindow> townWindow;             // +0x118
    std::unique_ptr<Strip> garrisonStrip, heroStrip;          // +0x11c, +0x120
    Strip* currStrip = nullptr;                               // +0x124
    int currIndex = -1;
    Strip* srcStrip = nullptr;                                // +0x12c
    int srcIndex = -1;
    Strip* destStrip = nullptr;                               // +0x134
    int destIndex = -1;
    std::unique_ptr<ResourceDisplay> resourceDisplay;         // +0x13c
    std::string statusText;                                   // +0x144
    int command = -1;                                         // +0x19c
    int objToBuild = -1;                                      // +0x1b8
    int divideStatus = 0;                                     // +0x1c4
    int outlinedObjectId = -1;                                // g_outlinedTownObjectId 0x6aa9e8
    std::array<int32_t, 8> hdGrowth{};  // HD_SOD 0x01116b08: the panel's growth texts as numbers (block B5)
    bool badTownType = false;  // ours: ChangeTown met a town type outside 0..8 (refused; Main ends the dialog)

private:
    friend struct HdTownTestAccess;  // the HD stand's tests (tests/difftest/hd_diff_town.cpp)
    friend struct SodSpTownTestAccess;  // tests/difftest/hd_diff_sodsp_rest.cpp
    void SetupExtraStuff();
    void NewStrips();
    void UnloadTown();
    void ChangeTown(bool fade);
    void SetHeroCommand();
    void SetArmyCommand(bool splitEnabled);
    void SelectArmy(Strip* from, int slot, bool isOwnerCell);
    void ArmyCommand(Strip* which, int i, int shift);
    void SetCommandAndText(Message& msg);
    // Our mod's exchange between the garrison's and the visiting hero.
    bool ExchangeAllowed() const;
    void ExchangeHeroes();
    bool ShowExchangeButton();        // with the option on, usable while the exchange is allowed; true: it changed
    void SetStatus(std::string text);
    void ShowText();
    void DrawStatusLine();
    void DoCommand(int inCommand);
    bool MoveHeroToGarrison();
    bool MoveHeroFromGarrison();
    bool SwapHeroes();
    int MainModes(Message& msg);      // the mods' own handling of the strips and keys, or MainOriginal
    int MainWithChat(Message& msg);   // HD.TE's HiHook (0x010bfdf0) around it
    std::optional<int> HdPlusMain(const Message& msg);  // HD+'s (0x01099400): the answer, or nothing: go on
    void HdDropSelection();           // 0x01099300
    int MainOriginal(Message& msg);   // the original's body
    int HdMain(Message& msg);         // HD's HiHook 0x5d3640 -> FUN_0100f670
    bool HdDoCommand(int inCommand);  // HD's HiHook 0x5d5010 -> FUN_01010c60 (true: handled, the original skipped)
    bool HdSetArmyCommand(bool splitEnabled);  // HD's HiHook 0x5c7800 -> FUN_010109b0 (true: handled)
    // The creature panel (townWindow->hdPanel, re/notes/hd_mod.md "Block C2"): the status line under the mouse (false:
    // the original's hover), and a click's release (false: not on the panel).
    bool HdHoverPanel(const Message& msg);
    bool HdPanelReleased(const Message& msg);
    std::optional<int> HdPanelCreature(int level) const;
    town::hdbuy::Buyer HdBuyer();
    int HdPanelLevel(int cell) const;  // FUN_0100f3c0
    void HdShowAvailable();            // FUN_0100c870 after setBonusDisplay
    bool SodSpEatsClick(const Message& msg) const;
    bool SodSpUpgradeClick(int cell);
    void HdMarket();                  // B: FUN_010ca980 (the marketplace from any town)
    void CycleOutline(int objectIndex, int x, int y, int w, int h);
    void BuildingPopup(int building, bool rightClick);
    void DoHall();
    void HandleHallClick();
    void DoPortalOfSummoning();
    void DoSkeletonTransformer();
    void DoUniversity();
    void DoTownTavern();
    void DoMageGuild();
    void DoCastle();
    void DoRecruit(int dwelling);
    void DoMarket(int which);
    void DoDock();
    int Hover(const Message& msg) const;
};

// getBuildingInfo GOG 0x5d2a40 (town, building, includeTitle, extended): the building's description (bldgneut.txt,
// bldgspec.txt, dwelling.txt), with "{name}\n\n" in front; Rampart's Mystic Pond adds its contents (the Fountain of
// Fortune the pond's lines too).
std::string BuildingInfo(const ScreenWorld& world, const game::TownState& t, int building, bool includeTitle,
                         bool extended);

// Bitmap816::zBufferDraw(0, 0, w, h, zBuffer, x, y, id): the picture's non-zero pixels write id into the 800 x 600
// word buffer.
void ZBufferDraw(const res::Pcx8& p, int sx, int sy, int sw, int sh, uint16_t* dst, int dx, int dy, int id);

// The content ids and codes town_screen.cpp uses (its anonymous namespace pulls them in with a using-directive; the
// .cpp's line numbers are recorded by its refusals, so its own constants live here).
namespace town_screen_ids {
using B = content::BuildingId;
constexpr int kMageGuild1 = content::Raw(B::MageGuild1), kMageGuild2 = content::Raw(B::MageGuild2),
              kMageGuild3 = content::Raw(B::MageGuild3), kMageGuild4 = content::Raw(B::MageGuild4),
              kMageGuild5 = content::Raw(B::MageGuild5), kTavern = content::Raw(B::Tavern),
              kDock = content::Raw(B::Shipyard), kFort = content::Raw(B::Fort), kCitadel = content::Raw(B::Citadel),
              kCastle = content::Raw(B::Castle), kVillageHall = content::Raw(B::VillageHall),
              kTownHall = content::Raw(B::TownHall), kCityHall = content::Raw(B::CityHall),
              kCapitol = content::Raw(B::Capitol), kMarketplace = content::Raw(B::Marketplace),
              kSilo = content::Raw(B::ResourceSilo), kBlacksmith = content::Raw(B::Blacksmith),
              kSpecial = content::Raw(B::Special17), kHorde = content::Raw(B::Horde1),
              kHordeUpg = content::Raw(B::Horde1Upgraded), kDockWithBoat = content::Raw(B::Ship),
              kExtra0 = content::Raw(B::Special21), kExtra1 = content::Raw(B::Special22),
              kExtra2 = content::Raw(B::Special23), kHorde2 = content::Raw(B::Horde2),
              kHorde2Upg = content::Raw(B::Horde2Upgraded), kGrail = content::Raw(B::Grail),
              kExtra3 = content::Raw(B::Decor27), kExtra4 = content::Raw(B::Decor28),
              kExtra5 = content::Raw(B::Decor29), kDwelling0 = content::Raw(B::Dwelling1),
              kDwellingUpg0 = content::Raw(B::Dwelling1Upgraded), kDwelling6Upg = content::Raw(B::Dwelling7Upgraded);
constexpr int kDwellingUpgradeStep = kDwellingUpg0 - kDwelling0;  // 7: a level's upgraded creature / dwelling
using T = content::TownType;
constexpr int kCastleTown = content::Raw(T::Castle), kRampart = content::Raw(T::Rampart),
              kTower = content::Raw(T::Tower), kInferno = content::Raw(T::Inferno),
              kNecropolis = content::Raw(T::Necropolis), kDungeon = content::Raw(T::Dungeon),
              kStronghold = content::Raw(T::Stronghold), kFortress = content::Raw(T::Fortress),
              kConflux = content::Raw(T::Conflux);
using A = content::ArtifactId;
constexpr int kArtSpellbook = content::Raw(A::Spellbook), kArtGrail = content::Raw(A::Grail),
              kStatueOfLegion = content::Raw(A::StatueOfLegion), kLegsOfLegion = content::Raw(A::LegsOfLegion),
              kLoinsOfLegion = content::Raw(A::LoinsOfLegion), kTorsoOfLegion = content::Raw(A::TorsoOfLegion),
              kArmsOfLegion = content::Raw(A::ArmsOfLegion), kHeadOfLegion = content::Raw(A::HeadOfLegion);
constexpr int kWood = content::Raw(content::Resource::Wood), kGold = content::Raw(content::Resource::Gold);
// The mage guild's campaign check (genrltxt 737, the Yog text): hero 45 (HeroId::Solmyr's number; homm3-decomp's
// hero::LEVEL_UP_OVERRIDE_HERO_ID) in campaign 14.
constexpr int kNoMagicCampaignHero = 45, kNoMagicCampaign = 14;
constexpr int kBoatLimit = 0x40;  // game::getBoatsBuilt below this opens the shipyard
constexpr int kHeroLimit = 8;      // a player's heroes on the map (genrltxt 19 past it)
using hero_screen_ids::kCreatureIconFrame0;
// bldgspec.txt: 11 rows per town type (row 10: the resource silo); dwelling.txt: one row per dwelling 30..43.
constexpr int kSpecialTextRows = 11, kSpecialTextSiloRow = 10, kDwellingTextRows = kDwelling6Upg - kDwelling0 + 1;
// The widget ids of the growth bonuses and the resource display, as case labels.
constexpr int kBonusIcon0 = TownScreenWindow::kBonus0, kBonusText0 = TownScreenWindow::kBonusText0,
              kResText0 = ResourceDisplay::kTextId, kResBorder0 = ResourceDisplay::kBorderId;
}  // namespace town_screen_ids

// HD_SOD 0x010ca980: the marketplace over all the local player's towns that have one, from anywhere (town: the one on the
// screen, whose visitor trades; null: none). HD_SOD 0x010cab00: the thieves' guild when a town has a tavern.
void HdMarketplace(ScreenWorld& world, town::Market& m, const town::MarketWorld& mw, const game::TownState* town);
void HdThievesGuild(ScreenWorld& world);

}  // namespace h3::ui::screens
