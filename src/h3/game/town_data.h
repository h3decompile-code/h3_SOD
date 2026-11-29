#pragma once
// Town data: building costs. Reference is ENG SoD 3.2 HD (RUS in parentheses), spec is re/notes/traits.md §7.4.
#include <cstdint>

#include "h3/game/game_ids.h"
#include "h3/res/text.h"

namespace h3::game {

constexpr int kGeneralBuildingCount = 17;  // buildings 0..16 have one cost for every town type (building.txt)
constexpr int kSpecialBuildingCount = 9;   // cost rows per town type for its buildings 17..29 (building.txt)

// Resources: wood, mercury, ore, sulfur, crystal, gems, gold (0x1c bytes).
struct ResourceCost {
    int32_t r[kResourceCount] = {};
};

// town::initializeBuildingCostsTables 0x5c18c0 (0x5c1ca0), building.txt; entry <- atoi(cells 0..6), cell 7 (name)
// is not read. The table is freed.
struct BuildingCosts {
    // town t, rows 4+11t .. 12+11t -> 0x6a8344 + (9t+k)*0x1c (0x6a7384)
    ResourceCost special[kTownTypeCount][kSpecialBuildingCount];
    ResourceCost general[kGeneralBuildingCount];  // rows 104..120 -> 0x6a8160 (0x6a71a0)
    // town t, rows 125+16t .. 138+16t -> 0x6a9880 + (14t+k)*0x1c (0x6a88c0)
    ResourceCost dwelling[kTownTypeCount][kTownCreatureCount];
};

// The original does not check the table size (267 rows are needed). false: fewer than 267 rows or a row being read
// has fewer than 7 cells (UB in the original).
bool LoadBuildingCosts(const res::TextTable& building, BuildingCosts& out);

// Creatures of each town type: 7 levels, then the 7 upgrades (static data of the exe right after the creature table
// pointer: ENG 0x6747b4, RUS 0x6737d4; checked against the image by a diff test). The original indexes it without bounds
// checks (town·14 + level).
extern const int32_t kTownCreatures[kTownTypeCount][kTownCreatureCount];

}  // namespace h3::game
