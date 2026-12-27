#pragma once
// The town's building rules as the town screen uses them for the human player. Reference is the original English GOG
// exe (GOG addresses, ENG HD in parentheses); ported from homm3-decomp's source (src/town.cpp, castle.cpp), checked
// against the instructions and the diff test Diff_TownRules (tests/difftest/diff_town_actions.cpp):
//  - playerData::hasCapitol 0x4b9f40 (0x4b9c00);
//  - town::canEverBuild 0x5c0e60 (0x5c1260), town::getBuildCost(building, types, amounts) 0x5c1180 (0x5c1580),
//    town::upgradedDwellingID 0x5c14a0 (0x5c18a0);
//  - town::destroyExtraCapitol 0x5bec60 (0x5bf060) with game::convertObject, town::updateShipyard 0x5bf210 (0x5bf610);
//  - townManager::setupCastle 0x461190 (0x460d70): the hall page's buildings and their states, with canBuy 0x461130
//    (0x460d10) and town::getBuildableMask.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/game/game_ids.h"
#include "h3/game/town_build.h"
#include "h3/map/h3m_random.h"
#include "h3/map/newmap.h"

namespace h3::town {

// playerData::hasCapitol: one of the player's towns has the capitol (13) in its built mask (+0x150). nullopt: a player
// outside 0..7 (the original reads another record), a town entry -1 or past the towns (NULL or past the vector).
std::optional<bool> HasCapitol(const map::NewMapGame& g, int32_t player);

// town::canEverBuild(b): a legal building (+0x160); the shipyard (6) needs a boat cell; the capitol (13) an owner
// without one; else its requirements must be built, included or legal. nullopt: b outside 0..63, a town type past the
// requirement table, HasCapitol's refusals.
std::optional<bool> CanEverBuild(const game::TownState& t, int32_t b, const map::NewMapGame& g,
                                 const game::TownConstants& c);

// town::getBuildCost(b, types, amounts): the resources with a positive cost, in order (types and amounts written up
// to count; amounts zeroed first). nullopt: BuildCost's refusals.
struct CostList {
    int16_t count = 0;
    std::array<int32_t, game::kResourceCount> types{};
    std::array<int32_t, game::kResourceCount> amounts{};
};
// town::getBuildCost GOG 0x5c1180.
std::optional<CostList> BuildCostList(const game::TownState& t, int32_t b, const game::BuildingCosts& costs,
                                      const game::TownConstants* constants);

// town::upgradedDwellingID(id): 18 -> 19, 24 -> 25, else id + 7.
int32_t UpgradedDwellingId(int32_t id);

// town::destroyExtraCapitol on g.towns[town]: a town with the capitol (13 in +0x150) and an owner, when another town of
// the owner (by the list's byte, compared with the town's number) has one too, loses it: 13 out of +0x150 and +0x158,
// the city hall (12) into +0x150, and the map object converted (game::convertObject: RefreshMapItemAppearance of the
// town's cell). 0 or kNotReproduced (a town entry -1 in the owner's list, a cell outside the map, objects unset when
// needed, RefreshMapItemAppearance's refusals).
int DestroyExtraCapitol(map::NewMapGame& g, int32_t town, const map::RandomObjectsContext* objects);

// town::updateShipyard on g.towns[town]: with the shipyard (6, built or included) the boat cell (+0x08, +0x09 on the
// town's level, through a packed point: 10-bit x and y, 4-bit z) decides: a trigger (flags 0x1000) holding a boat (8)
// or a hero (34) creates building 20 unless it is built or included; otherwise a built 20 is removed (+0x150) and the
// included mask rebuilt. 0 or kNotReproduced (a cell outside the map, CreateBuilding's refusals).
int UpdateShipyard(map::NewMapGame& g, int32_t town, const game::TownConstants& c,
                   const std::vector<game::CreatureInfo>& creatures);

// The hall page (townManager::setupCastle): the town type's hall slots (g_numOfTownSpecStrScreen 0x66d03c, buildings
// from g_townSpecStructScreen 0x66cf98) advanced to the next level of what is built (a built dwelling to its upgrade,
// the fort to the citadel and castle, the halls, the mage guild (Stronghold and Fortress stop at 3, Castle at 4), the
// marketplace to the silo, and each town type's horde and special slots); the buildable mask (none once the town has
// built this turn), the slots the local player can pay for (canBuy: g_netLocalGamePos's resources, not the owner's),
// and each slot's state (0 built or included, 1 not buildable now, 2 too expensive, -1 can be built) and frame (0
// built, 1 can be built, 2 can be built later (canEverBuild), 3 never).
constexpr int kHallMaxSlots = 18;  // the most hall slots a town type has
struct HallView {
    int count = 0;
    std::array<uint8_t, kHallMaxSlots> order{};  // g_castleBuildOrder 0x694e70 (ENG 0x694ec0)
    uint64_t canBuild = 0;            // townManager +0x1a8
    uint64_t canBuy = 0;              // townManager +0x1a0
    std::array<int8_t, kHallMaxSlots> state{};
    std::array<int8_t, kHallMaxSlots> frame{};
};
// nullopt: a town type outside 0..8, BuildableMask's, BuildCost's and CanEverBuild's refusals, a local player outside
// 0..7.
std::optional<HallView> SetupHall(const game::TownState& t, const map::NewMapGame& g, int32_t localPlayer,
                                  const game::TownConstants& c, const game::BuildingCosts& costs);

}  // namespace h3::town
