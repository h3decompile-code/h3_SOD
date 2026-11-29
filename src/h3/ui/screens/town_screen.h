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
// Not modelled: ResourceManager::del_Spr_from_Cache, the network (g_remoteOn: CTownNetMsgHandler, its gift
// handler 0x5c66b0), playImmEffect (force feedback: no device), the build cheat's latch g_pendingTownBuild (main
// reads it from TownScreenWorld::pendingBuild), CTurnDuration::pause/resume (the turn timer's).
// The status line (m_statusText, +0x144) is 80 bytes: a longer line overwrites the manager's next fields (refused).
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "h3/map/newmap_tail.h"
#include "h3/town/market.h"
#include "h3/town/recruit.h"
#include "h3/town/town_services.h"
#include "h3/ui/screens/adv_popup.h"
#include "h3/ui/screens/hall.h"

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

class TownScreenWindow : public Window {
public:
    enum : int {
        kCrest = 100, kGarrisonSelector0 = 115, kGarrisonPortrait = 122, kGarrisonPortraitSelector = 123,
        kPortrait = 124, kVisitingPortraitSelector = 125, kHeroSelector0 = 140, kPanorama = 147, kBottom = 148,
        kTownName = 149, kTownPortrait = 150, kStatusText = 151, kUpArrow = 152, kDownArrow = 153, kDivide = 154,
        kTown0 = 155, kHallIcon = 158, kCastleIcon = 159, kIncome = 160, kSelector = 163, kBonus0 = 164,
        kBonusText0 = 172, kExit = 0x7800
    };
    TownScreenWindow(ScreenWorld& world, int currentTown);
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
};

class TownManager : public Manager {
public:
    TownManager(ScreenWorld& world, TownScreenWorld& tw);
    ~TownManager() override;
    int Open() override;
    void Close() override;
    int Main(Message& msg) override;

    // The parts the other town windows and the tests use.
    void SetupTown(bool fade);
    void RedrawTownScreen();
    void ResetStrips();
    void UpdateTownInfo();
    void BuildObj(int buildingId);
    void DrawTown(bool update, int incFrame, bool drawHotspots);
    game::TownState& Town() const { return world.Town(); }
    TownScreenWindow& Window() const { return *townWindow; }

    ScreenWorld& world;
    TownScreenWorld& tw;
    TownManagerState state;  // +0x194 lastHover, +0x198 lastQualifier, +0x1a0, +0x1a8, +0x1cc
    std::unique_ptr<BitmapBorder16> panorama;                 // +0x3c
    std::array<res::Def*, 7> monPix{};                        // +0x40
    std::array<std::unique_ptr<TownObject>, 44> townObjects;  // +0x5c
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
    bool badTownType = false;  // ours: ChangeTown met a town type outside 0..8 (refused; Main ends the dialog)

private:
    void SetupExtraStuff();
    void NewStrips();
    void UnloadTown();
    void ChangeTown(bool fade);
    void SetHeroCommand();
    void SetArmyCommand(bool splitEnabled);
    void SelectArmy(Strip* from, int slot, bool isOwnerCell);
    void ArmyCommand(Strip* which, int i, int shift);
    void SetCommandAndText(Message& msg);
    void SetStatus(std::string text);
    void ShowText();
    void DoCommand(int inCommand);
    void MoveHeroToGarrison();
    void MoveHeroFromGarrison();
    void SwapHeroes();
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

}  // namespace h3::ui::screens
