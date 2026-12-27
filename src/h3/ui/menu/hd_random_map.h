#pragma once
// HD Mod's part of the scenario window (HD.UI.Ext.ScenarioMgr, module HD.TE; HD_SOD 0x010b1720..0x010c4440): the random
// map's template, teams and kinds of roads, the choices kept between games, the choice of a town and a hero by a click
// on their pictures, the larger information about a hero; and the names of random maps (HD.Misc.RenameRandMap).
// Only with Options::Hd::scenarioSetup and renameRandomMaps. The window's part is LobbyWindow's Hd* members
// (hd_random_map.cpp); this is what it reads and what lives longer than the window.
#include <array>
#include <cstdint>
#include <ctime>
#include <functional>
#include <string>
#include <vector>

#include "h3/game/game_ids.h"
#include "h3/res/text.h"
#include "h3/rmg/hd_setup.h"

namespace h3::ui::menu {

// A template's limits. A size is counted in small maps of one level (36 x 36): 1, 2 with the underground, 4, 8, 9, 16,
// 18, 32.
struct HdTemplateInfo {
    int players = 0;
    int minSize = 0, maxSize = 0;  // maxSize < minSize: the template fits no size
};
// 0x010c2660 over the rows of an rmg.txt. Islands count twice.
HdTemplateInfo ReadHdTemplate(const res::TextTable& rmg, bool islands);
// 0x010c2230: the map's side and levels - 1 of a size.
struct HdMapSide {
    int side = 0, underground = 0;
};
HdMapSide HdSideOf(int size);
int HdSizeOf(int side, bool underground);  // 0x010c2420, 0 for a side of no whole number of small maps
std::string HdSizeName(int size);          // 0x010c2490: "S", "M+U", "50x50"
// 0x010c2660's line of the list: "name {{{(8p; M - XL)}}}".
std::string HdTemplateLine(const std::string& name, const HdTemplateInfo& info);
// 0x010c0660: by name whatever the case, the "{[HotA]}" ones first.
void SortHdTemplates(std::vector<std::string>& names);

// 0x010c1890: the teams in the order of their numbers get 0, 1, 2...
using HdTeams = std::array<int8_t, game::kPlayerCount>;
inline constexpr HdTeams kHdOwnTeams{0, 1, 2, 3, 4, 5, 6, 7};  // a team of one for each
void NormalizeHdTeams(HdTeams& teams, int count);

// 0x010bccf0: a random map's file name (without the extension) and title. players: their names; utc: the time now.
struct HdRandomMapNames {
    std::string file, title;
};
HdRandomMapNames NameHdRandomMap(const std::vector<std::string>& players, const std::tm& utc, const std::string& templateName);
// 0x0104d5b0: the characters a file name may not have.
std::string HdFileName(std::string name, char replacement = '_');

// 0x010bc190: what a title says of its game in a save's path. A coded title (NameHdRandomMap's): the players but `own`,
// the date in local time (toLocal gets the year, month, day, hour and minute in UTC), and in a folder's name (separator
// '\\') "Random" before them and the template after; any other title as it is.
inline constexpr size_t kHdDateNumbers = 5;  // year, month, day, hour, minute
using HdDate = std::array<int, kHdDateNumbers>;
using HdLocalDate = std::function<void(HdDate& date)>;
std::string HdTitleInPath(const std::string& title, bool folder, const std::string& own, const HdLocalDate& toLocal);
// 0x010bc9d0: where the copy of the autosave for a day goes, under "games": in the map's folder (hot seats marked) or
// beside the other saves. title: the map's as it is, empty when it has none; suffix: ".GM1" and its like.
struct HdDay {
    int32_t month, week, day;
};
std::string HdDayCopyPath(const std::string& title, bool folders, bool hotSeat, const std::string& own, const HdDay& date,
                          const std::string& suffix, const HdLocalDate& toLocal);

// HD+'s names for a hot seat's saves (HW_SOD 0x10005610, 0x10005690; mode 2: the save window). The window offers the day
// until the game was once saved under a name of the player's (HD+'s flag 0x100477d7).
bool HdOffersDay(int mode, bool hotSeat, bool saved);
std::string HdDayName(const HdDay& date);
bool HdNamedByPlayer(const std::string& filename);

// What HD keeps for the run of the program, and in its settings between runs (UI.Ext.ScenarioMgr.Settings).
struct HdScenarioSetup {
    enum Setting : size_t {
        kDifficulty, kSize, kLevels, kHumans, kComputers, kWater, kMonsters, kTemplate,
        kRoads = 11, kSettings = 14
    };
    std::vector<int32_t> settings;  // empty: never kept
    bool loaded = false;
    int32_t Get(Setting which, int32_t otherwise) const {
        return size_t(which) < settings.size() ? settings[which] : otherwise;
    }
    std::vector<std::string> templates;  // the folders' names; the first is the game's own rmg.txt
    std::vector<std::string> lines;      // as the list shows them
    int chosen = 0;                      // 0x01119dac
    rmg::RoadTicks roads{true, true, true};
    HdTeams teams = kHdOwnTeams;
    HdTemplateInfo info;  // of the chosen one
    const std::string& Template() const { return templates[size_t(chosen)]; }
};

// HD+'s starting heroes (Options::Hd::computerHeroes, module wzx_HW): on a random map the window lets the host choose the
// town, the hero and the bonus of a computer's seat too, and keeps them when the page is left (wzx_HW 0x10020190,
// 0x10020300). As in HD, the hero chosen for a computer is only shown: beginNewGame reads the heroes of the seated
// humans alone, the computer's town does go into the game.
inline constexpr int kRandomBonus = 3;  // LobbyPlayer::startBonusIndex
struct HdSeatChoices {
    struct Seat {
        int town = -1, hero = -1, bonus = kRandomBonus;
    };
    bool kept = false;
    std::array<Seat, game::kPlayerCount> seats;
};

}  // namespace h3::ui::menu
