#pragma once
// The start of a new day on the adventure map: game::perDay 0x4c7ca0 (0x4c7da0) with game::growCoverOfDarkness
// 0x4c7860 (0x4c7960), game::resetVisibility 0x49d040 (0x49d170), game::resetAllPlayerVisibility 0x4c7910 (0x4c7a10),
// game::isHumanTeam 0x42b9e0 (0x42b8b0), H3Hero::GetSpellPointsRestored 0x4e41b0 (0x4e3e90) and
// VictoryConditionStruct::checkForTotalResources 0x5f2020 (0x5f2440), checked against the instructions (identical in
// both builds). The income is calculateProduction (economy.h); perWeek and perMonth are callbacks until they are ported.
#include <cstdint>
#include <functional>
#include <optional>

#include "h3/adv/economy.h"
#include "h3/content/ids.h"
#include "h3/adv/new_week.h"
#include "h3/game/hero_level.h"
#include "h3/map/newmap.h"
#include "h3/map/town_setup.h"

namespace h3::adv {

// Mysticism's spell points per day by skill level 0..3 (0x63e9c8 (0x63d9a8)).
extern const std::array<int32_t, 4> kMysticismPoints;
constexpr int kLookoutTower = content::Raw(content::BuildingId::TowerLookoutTower);  // a Tower sees 20 cells around
constexpr int kCoverOfDarkness = content::Raw(content::BuildingId::NecropolisVeilOfDarkness);  // a Necropolis hides 20
                                                                                         // cells around every day
constexpr int kWizardsWell = content::Raw(content::ArtifactId::WizardsWell);  // spell points refilled every day
constexpr int kMageGuild1 = 0;        // a town with a mage guild refills its visiting and garrison heroes

// game::resetVisibility(x, y, z, player, radius): the cells within radius + 0.5 keep only the bits of the player's team
// (player 0..7; any other player: none) and bit 8 in pH3TileVision; each changed cell goes into a shroud record, which
// is kept unless nothing changed (no replay check, unlike setVisibility). false (not reproduced): a cell outside the
// visibility array.
bool ResetVisibility(int32_t x, int32_t y, int32_t z, int32_t player, int32_t radius, map::TownWorld& w);

// game::growCoverOfDarkness: every Necropolis with the cover of darkness built (+0x150) hides radius 20 around itself
// for everyone but its owner's team; true if there was one. nullopt: what ResetVisibility does not reproduce.
std::optional<bool> GrowCoverOfDarkness(map::TownWorld& w);

// game::resetAllPlayerVisibility: setVisibility for every owned hero (its scouting radius), every owned town (5; a Tower
// with the lookout tower 20; on day 1 of week 1 of month 1 a Tower with the grail sees the whole map on every level),
// every owned mine, dwelling and garrison (3) and every owned shipyard entrance cell (3). 0 or kNotReproduced (a cell
// outside the visibility array, or a hero whose scouting radius is not reproduced).
int ResetAllPlayerVisibility(map::NewMapGame& g, map::TownWorld& w, const game::HeroTables& t,
                             const game::HeroLevelConstants& lc);

// game::isHumanTeam(team): a player 0..7 on that team (mapInfo +0x0d) is human (playersInfo +0xE2).
bool IsHumanTeam(int32_t team, const map::MapHeader& h, const map::NewMapPlayers& players);

// hero::getMaxMana: trunc((1 + the intelligence factor) · 10 · knowledge), knowledge clamped to 1..99. nullopt: as
// game::IntelligencePower.
std::optional<int32_t> MaxSpellPoints(const game::HeroState& h, const game::HeroTables& t);

// hero::getMysticismBonus GOG 0x4e3f40 [H3Hero::GetSpellPointsRestored]: Mysticism's points (the Mysticism specialty:
// × (1 + 0.05·level), floats, + 1), plus 1, 2, 3 for the charm of mana, talisman of mana and mystic orb of mana (worn,
// or worn as part of a combination). A Mysticism level outside 0..3 reads the exe's window (levels->mysticism).
// nullopt: such a level without the window, a hero id past the specialties.
std::optional<int32_t> SpellPointsRestored(const game::HeroState& h, const game::HeroTables& t,
                                           const game::HeroLevelConstants* levels = nullptr);

struct NewDayContext {
    const game::HeroTables* tables = nullptr;
    const game::HeroLevelConstants* levelConstants = nullptr;
    const game::TownConstants* townConstants = nullptr;
    bool holdWeekMonth = false;  // [0x697308] (0x696328) != 0: perWeek and perMonth are not run
    // game::perWeek and game::perMonth (new_week.h) run with this context; perWeek/perMonth override them when set.
    WeekContext* week = nullptr;
    std::function<int()> perWeek, perMonth;
    // checkEndGame(0) 0x4f3370 after the "accumulate resources" victory is met; unset: kNotReproduced.
    std::function<int()> checkEndGame;
    int32_t currentPlayer = 0;  // [0x69ccf4] (0x69bd18): g_netLocalGamePos (8 in nextPlayer's perDay)
    // g_currentPlayer [0x69ccb0]'s player when it is not currentPlayer (nextPlayer's perDay: the player whose turn
    // ended); -1: currentPlayer's record.
    int32_t currentRecord = -1;
    bool activePlayer = false;  // [0x69ccfc] (0x69bd20) != NULL: that player's playerData
    bool replaying = false;     // [0x696a54] (0x695a74)
};

// game::perDay: the day of the week + 1 (past 7: day 1 and perWeek; then past week 4: week 1 and perMonth, unless held);
// the towns' builtThisTurn (+0x02): 0 at difficulty 2+ and for human teams, else counted down; the heroes' daily fields
// (+0x105 &= ~0x20001, +0x10d = 0, +0x10e, +0x112, +0x116, +0x129 = −1); the cover of darkness (and if it hid anything
// resetAllPlayerVisibility); on day 1 every town's mystic pond (a Rampart with it: a random resource of 1, 3, 4, 5 and
// count 1..4; any other town: none); calculateProduction and the income added to the living players' resources; the
// "accumulate resources" victory; every hero's spell points refilled (the wizard's well: to the maximum; else by
// GetSpellPointsRestored up to the maximum), then the visiting and garrison heroes of towns with a mage guild to the
// maximum; game+0x90 = 0. 0 or kNotReproduced (a step not reproduced; the state is then partial).
int PerDay(map::NewMapGame& g, NewDayContext& c);

}  // namespace h3::adv
