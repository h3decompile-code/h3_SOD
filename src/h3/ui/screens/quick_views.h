#pragma once
// The adventure map's right-click quick views (homm3-decomp quickherowindow.cpp, quicktownwindow.cpp,
// quickinfowindow.cpp, advmgr.cpp; GOG addresses).
//   TQuickHeroWindow (0x4c, a heroWindow at 200, 200, 194 x 186, type 0x12): constructor 0x52ead0, destructor
//   0x52f3d0; quickWindowWait (heroWindowManager::doQuickView 0x602a40, folded into 0x530d30).
//   TQuickTownWindow (a heroWindow): the town's constructor 0x530120, the garrison's 0x5307d0, destructor 0x530920,
//   initializeArmyDisplay 0x530990, center 0x530ca0, quickWindowWait 0x530d30.
//   TQuickCreatureWindow (a TDialogBox at 0, 0, 256 x 256, type 0x12): constructor 0x52f8c0, destructor 0x52fd20.
//   advManager: getIdentifyLevel (static, inlined into its callers), heroQuickView 0x416590, townQuickView 0x4167a0,
//   garrisonQuickView 0x416f80, monsterQuickView 0x417150.
// The windows draw what the original draws, pixel for pixel; the game's queries they make (the primary skills, morale
// and luck, the identify levels, the thieves' guilds, the strength appraisal) are the ported ones.
#include <array>
#include <cstdint>
#include <memory>

#include "h3/map/h3m_objects.h"
#include "h3/ui/dialog.h"
#include "h3/ui/screens/screen.h"

namespace h3::ui::screens {

// What the windows read besides the screens' world.
struct QuickViewWorld {
    ScreenWorld* screens = nullptr;
    // akCreatureTypeTraits[-1].AI_value: TQuickHeroWindow's disguise scan reads it for an empty first slot (the record
    // before the table: the exe's static data at 0x6703b8 - 0x74 + 0x40).
    int32_t aiValueBeforeTable = 0;
    // The windows' places are the whole screen's (the adventure map), not the centred 800x600 canvas's.
    bool wholeScreen = false;
    // The adventure manager's fields and the session's globals.
    int32_t curWatchPlayer = 0;     // g_curWatchPlayer 0x69778c
    int32_t netLocalGamePos = 0;    // g_netLocalGamePos 0x69cca8
    bool debugViewAll = false;      // advManager::m_debugViewAll
    int32_t radarOriginX = 0, radarOriginY = 0, radarOriginZ = 0;  // advManager::m_radarOrigin
    std::array<int32_t, 8> alignment{};  // game->m_setup.m_alignment (the lobby's town choice per player)
    // TH-F10: the setup record (game +0x1f6a0, 0x1cc bytes) and mapInfo (+0x1f86c) after it, which the Expert disguise's
    // m_alignment[owner] reads for a hacked owner 8..127 (owner 111..127 lands in mapInfo). nullptr: not reproduced.
    const std::array<uint8_t, 0x1cc>* setupRecord = nullptr;
    const map::MapHeader* header = nullptr;
    const std::vector<game::SpellInfo>* spells = nullptr;  // hero::isInIdentifyRange (Visions' effect)
};

class QuickHeroWindow : public Window {
public:
    enum ViewLevel : int { kViewNone = 0, kViewSome = 1, kViewAll = 2 };
    enum : int { kBackground = 2000, kPortrait = 2001, kName = 2002, kPrimary1 = 2003, kMorale = 2008, kLuck = 2009,
                 kMana = 2010, kArmy1 = 2011 };
    QuickHeroWindow(const QuickViewWorld& world, const game::HeroState& hero, int viewLevel);
    ~QuickHeroWindow() override;
    // The window's place when a screen opens it by its own click (App::QuickHero): over the town or the hero screen.
    struct Place {
        int x, y;
    };
    static Place ScreenPlace(const Ui& ui, bool overTown);
};

// SoD_SP's HiHook 0x530db8: the garrison's numbers in full with Alt alone held (qualifiers: CurrentQualifiers), in a
// single-player game the map maker allows it in; else viewLevel.
int GarrisonViewLevel(int viewLevel, int qualifiers);

class QuickTownWindow : public Window {
public:
    enum ViewLevel : int { kViewNone = 0, kViewArmyTypes = 1, kViewArmySizes = 2, kViewAll = 3 };
    enum : int { kBackground = 2000, kPortrait = 2001, kName = 2002, kHallLevel = 2003, kCastleLevel = 2004,
                 kGoldPerDay = 2006, kResourceBonus = 2007, kGarrisonHero = 2008, kArmy1 = 2009 };
    QuickTownWindow(const QuickViewWorld& world, const game::TownState& town, int viewLevel);
    QuickTownWindow(const QuickViewWorld& world, const map::Garrison& garrison, int viewLevel);
    ~QuickTownWindow() override;
    void InitializeArmyDisplay(const int32_t types[7], const int32_t counts[7], int viewLevel);

private:
    const QuickViewWorld& world_;
    const int (*armyPos_)[2] = nullptr;  // HD's places of the army; null: the original's
};

class QuickCreatureWindow : public DialogBox {
public:
    enum ViewLevel : int { kViewNone = 0, kViewAll = 1 };
    enum Disposition : int { kFlee = 0, kAttack = 1, kJoin = 2, kJoinPrice = 3 };
    QuickCreatureWindow(const QuickViewWorld& world, int viewLevel, int creature, int count, int disposition, int cost);
};

// advManager::getIdentifyLevel(point): the best identify level (Visions) of the watching player's heroes whose range
// covers the point; -1 none. nullopt: not reproduced (a hero past the list, isInIdentifyRange's refusal).
std::optional<int> IdentifyLevel(const QuickViewWorld& w, uint32_t point);

// The view levels the quick views choose (nullopt: not reproduced).
// heroQuickView: all for a teammate of the local player, an identify level of advanced or more, or the debug view;
// else some.
std::optional<int> HeroQuickViewLevel(const QuickViewWorld& w, const game::HeroState& hero);
// townQuickView (a town not shown by the debug view's text): all for a teammate or expert identify level; else the
// army sizes with two thieves' guilds, the army types with one, nothing without.
std::optional<int> TownQuickViewLevel(const QuickViewWorld& w, const game::TownState& town);
// garrisonQuickView: as the town's, the teammate test against the watching player, the guilds the watching player's.
std::optional<int> GarrisonQuickViewLevel(const QuickViewWorld& w, const map::Garrison& garrison);

// monsterQuickView's choice: the current hero's (the local player's) identify range around the cell (the view's
// origin plus cellx, celly) or the debug view gives the details - the disposition from the monster's mood against
// the strength ratio (aiApproximateStrength over the AI value of the stack), Diplomacy and the hero's kin
// (getLikeModifier), and the gold cost of the stack. viewLevel 0 without.
struct MonsterView {
    int viewLevel = QuickCreatureWindow::kViewNone;
    int disposition = QuickCreatureWindow::kFlee;
    int cost = 0;
};
std::optional<MonsterView> MonsterQuickViewChoice(const QuickViewWorld& w, const map::MapCell& cell, int cellx, int celly);

// The windows' places: limit(w / 2, x, 799 - w / 2) - w / 2 (and the same for y); the drop shadow off when asked.
// `margin`: how far the limits stand inside the screen.
void PlaceQuickView(Window& window, int x, int y, bool shadow, bool wholeScreen = false, int margin = 1);
int MonsterViewMargin(const QuickViewWorld& w);

// advManager::heroQuickView / townQuickView / garrisonQuickView / monsterQuickView: the window built and shown with
// doQuickView; townQuickView's debug view of another player's town shows TownDebugText in a quick dialog (the host's
// normalDialog). false: not reproduced (nothing shown).
bool HeroQuickView(const QuickViewWorld& w, int hero, int x, int y, bool shadow);
bool TownQuickView(const QuickViewWorld& w, int town, int x, int y, bool shadow);
// townQuickView's debug text (m_debugViewAll, another player's town); runs game::calculateProduction on the game.
// nullopt: not reproduced (a town owner outside the players, TownArmy's or calculateProduction's refusals).
std::optional<std::string> TownDebugText(const QuickViewWorld& w, const game::TownState& town);
bool GarrisonQuickView(const QuickViewWorld& w, int garrison, int x, int y);
bool MonsterQuickView(const QuickViewWorld& w, const map::MapCell& cell, int cellx, int celly);

}  // namespace h3::ui::screens
