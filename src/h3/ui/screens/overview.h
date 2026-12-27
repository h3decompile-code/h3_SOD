#pragma once
// The kingdom overview (homm3-decomp overview.cpp; GOG addresses).
//   game::overview 0x51e8d0 (the window's life: the rosters, the mines' counts, the daily gold, doModal, the teardown),
//   game::setupDynamicStuff 0x51bd50 (the four rows of heroes or towns), game::setupNewOverviewType 0x51e330 (the
//   heroes / towns page and its titles), game::processIconSelect 0x51ee50 (the rows' clicks and help boxes),
//   overviewSliderCallback 0x51fa20, the free updateBackpack 0x522470 and getLastBackpackIndex 0x5225d0;
//   TOverviewWindow (0x80, a CAdvPopup): constructor 0x51fa40 (with the flaggable objects' passes: abandoned mines,
//   lighthouses, dwellings, garrisons, shipyards), destructor 0x520d90, updateFlaggableIcon 0x51e670,
//   updateFlaggableIcons 0x51e7c0, doFlaggableButtons 0x51e7f0, doRollover 0x520e30 (with the expanded
//   updateRollover), windowHandler 0x521960 (with the expanded setHeroArtifactPage, clearButtons and the backpack
//   arrows' incrementBackpackStart / decrementBackpackStart).
// What other parts of the game do from the rows (the hero screen, the creature window, the morale and luck boxes, the
// quick recruit window) goes through ScreenHost; the recruit dialogs and the spellbook are the screens' own ports.
//
// The original's bugs kept: the constructor's dwelling pass assigns the class byte (every owned dwelling becomes an
// object 17 and shows as a level 1 generator of its subtype); the backpack arrows are stored at [row * 3] but cleared
// at [row * 2 + i] (row 3's arrows stay in the window, and are never deleted); the keys' paging moves the top past the
// list's ends without the slider; the rows' guards accept the index one past the list.
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "h3/content/ids.h"
#include "h3/town/recruit.h"
#include "h3/ui/screens/adv_popup.h"
#include "h3/ui/widgets.h"

namespace h3::ui::screens {

// The overview's globals (GOG 0x69cbbc..0x69cc58, 0x6985c0, 0x69873c). type, top and the hero roster outlive the
// window; the rest is set by each game::overview.
struct OverviewState {
    int type = 0;                                // g_overviewType 0x69cc54: 0 heroes, 1 towns
    std::array<int32_t, 2> top{};                // g_overviewTop 0x69cc58: the first row shown, per page
    std::array<int32_t, 2> itemCounts{};         // g_overviewItemCounts 0x69cbbc
    int32_t itemCount = 0;                       // g_overviewItemCount 0x69cc34
    std::array<int32_t, 8> heroIds{};            // g_overviewHeroIds 0x69cbec
    std::array<uint8_t, 8> backpackStart{};      // g_overviewBackpackStart 0x69cbc4
    std::array<uint8_t, 8> artifactPage{};       // g_overviewHeroArtifactPage 0x69cc10: 0, 1 equipped, 2 backpack
    int32_t lastDynamicType = -1;                // g_lastDynamicType 0x69cbe8
    int32_t lastDynamicTop = -1;                 // g_lastDynamicTop 0x69cbd0
    int32_t flaggableTop = 0;                    // g_overviewFlaggableTop 0x69cbe4
    int32_t returnAction = -1;                   // g_overviewReturnAction 0x6985c0: 2 a town's portrait
    int32_t returnExtra = -1;                    // g_overviewReturnActionExtra 0x69873c: the town, or the hero viewed
};

// What the overview reads besides the screens' world.
struct OverviewWorld {
    ScreenWorld* screens = nullptr;
    const town::RecruitWorld* recruit = nullptr;  // the recruit dialogs; its rng: setSummoningGenerator
    OverviewState* state = nullptr;
    // g_dwellingType's rows 0..127 (play::TurnData::dwellingTypeRows): the dwelling right click's creature for a hacked
    // town type 9..127 (MC-Q8-6). Null or empty: such a type is refused.
    const std::vector<int32_t>* dwellingTypeRows = nullptr;
    // g_advManager->trimLoopingSounds(4) 0x41a1e0 and demobilizeCurrHero(0, 1) 0x417680 (the adventure manager's).
    std::function<void(int)> trimLoopingSounds;
    std::function<void()> demobilizeCurrHero;
};

class Overview;

class OverviewWindow : public AdvPopup {
public:
    // The fixed widgets' ids.
    enum : int {
        kHome = 12, kEnd = 13, kControl14 = 14, kPrevious = 15, kNext = 16, kMineCount0 = 20, kDailyIncome = 27,
        kResourceTotal = 28, kMine0 = 29, kFlagBack = 39, kFlaggable0 = 40, kStatusBar = 36, kStatusText = 37,
        kSlider = 10, kSelectHeroes = 195, kSelectTowns = 196, kTitleBar = 197, kExit = 0x7800
    };
    // An entry of the flaggable objects' strip: the icon frame (a level 1 generator's subtype below 80, else 'P'..'W')
    // and how many the player owns.
    struct Item {
        int32_t type = 0;
        int32_t count = 0;
    };
    OverviewWindow(Overview& overview);
    ~OverviewWindow() override;
    int WindowHandler(Message& msg) override;
    Whose OriginalPlace(int& x, int& y) const override;  // a recording's places (window.h)
    void PlaceHere(int& x, int& y) const override;
    void UpdateFlaggableIcons();

    Overview& overview;
    std::vector<Item> items;                    // m_flaggableItems (+0x60)
    std::vector<TextWidget*> countWidgets;      // m_flaggableCountWidgets (+0x70)
    Slider* slider = nullptr;                   // g_overviewSlider 0x69cbd4

private:
    void AddFlaggableItem(int type);
    void UpdateFlaggableIcon(int i);
    void DoFlaggableButtons(int which);
    void DoRollover(int codeY);
};

// game::overview and the game:: functions over its window.
class Overview {
public:
    explicit Overview(const OverviewWorld& w);
    ~Overview();
    // game::overview: the window from the local player's heroes and towns, run modally. state.returnAction 2 asks the
    // caller to view the town state.returnExtra.
    void Run();
    void SetupDynamicStuff(bool update, bool forceUpdate);
    void SetupNewOverviewType(int type, bool update);
    int ProcessIconSelect(int codeY, bool rightMouse);
    void UpdateBackpack(int slot);
    int32_t LastBackpackIndex(int heroNumber) const;

    OverviewWorld w;
    ScreenWorld& world;
    OverviewState& s;
    std::unique_ptr<OverviewWindow> window;  // g_overWin 0x69cc3c
    std::unique_ptr<ResourceDisplay> bank;   // g_overviewBank 0x69cbcc

private:
    friend class OverviewWindow;
    template <class T>
    void Store(std::vector<std::unique_ptr<T>>& v, size_t slot, std::unique_ptr<T> widget);
    template <class T>
    void Clear(std::vector<std::unique_ptr<T>>& v, size_t slot);
    // The local player's hero / town of a row (the roster's index may be one past the list or below 0; nullptr:
    // what the original reads there is not reproduced, refused).
    game::HeroState* RowHero(int index);
    game::TownState* RowTown(int index);
    int32_t TownId(int index) const;
    int HeroIndex(const game::HeroState* h) const;
    bool HeroRow(int row, int rowId);
    bool TownRow(int row, int rowId);
    void ShowArtifact(game::HeroState& h, const game::HeroArtifact& a, bool rightMouse);
    void IncrementBackpackStart(int slot);
    void DecrementBackpackStart(int slot);

    // g_textWidgetDynamic 0x69cc40, g_iconWidgetDynamic 0x69cc44, g_bitmapBorderDynamic 0x69cc48 (40 x 70 each, four
    // rows used), g_buttonDynamic 0x69cc4c (40 x 2), g_textButtonDynamic 0x69cc50 (40 x 3), g_textWidgetTitle
    // 0x69cc1c.
    std::vector<std::unique_ptr<TextWidget>> texts_;
    std::vector<std::unique_ptr<IconWidget>> icons_;
    std::vector<std::unique_ptr<BitmapBorder>> bitmaps_;
    std::vector<std::unique_ptr<Button>> buttons_;
    std::vector<std::unique_ptr<TextButton>> textButtons_;
    std::array<std::unique_ptr<TextWidget>, 3> titles_;
    // Widgets whose slot the original overwrites without deleting them (row 3's backpack arrows): still in the
    // window, never deleted there; here they live until the window is gone.
    std::vector<std::unique_ptr<Widget>> leaked_;
};

// game::overview over the given world.
void RunOverview(const OverviewWorld& w);

// The ids overview.cpp uses (its anonymous namespace pulls them in; the .cpp's line numbers are recorded by its
// refusals, so they live here).
namespace overview_ids {
using Bld = content::BuildingId;
constexpr int kTownObject = content::Raw(content::ObjectType::Town);
constexpr int kGenerator1 = content::Raw(content::ObjectType::CreatureGenerator1);
constexpr int kGenerator4 = content::Raw(content::ObjectType::CreatureGenerator4);
constexpr int kGarrisonObject = content::Raw(content::ObjectType::Garrison);  // advobjnames.txt row
constexpr int kCastleTown = content::Raw(content::TownType::Castle), kDungeon = content::Raw(content::TownType::Dungeon);
constexpr int kFortId = content::Raw(Bld::Fort), kCitadelId = content::Raw(Bld::Citadel),
              kCastleId = content::Raw(Bld::Castle), kTownHallId = content::Raw(Bld::TownHall),
              kCityHallId = content::Raw(Bld::CityHall), kCapitolId = content::Raw(Bld::Capitol),
              kPortalId = content::Raw(Bld::DungeonPortalOfSummoning), kDwelling0Id = content::Raw(Bld::Dwelling1),
              kDwelling0UpgId = content::Raw(Bld::Dwelling1Upgraded), kLighthouseId = content::Raw(Bld::CastleLighthouse);
}  // namespace overview_ids

}  // namespace h3::ui::screens
