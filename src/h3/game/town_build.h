#pragma once
// Town building queries the AI's search uses. Checked against the instructions (identical code in both builds; ENG
// addresses, RUS in parentheses): town::canBuild 0x5c1120 (0x5c1500) with playerData::hasCapitol 0x4b9c00 (0x4b9d10),
// town::getBuildCostArray 0x5c1480 (0x5c1860) and town::getBuildCost 0x5c14f0 (0x5c18d0).
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/game/town_data.h"
#include "h3/map/player_record.h"
#include "h3/game/town_state.h"

namespace h3::game {

// The towns of the town's owner (playerData +0x3e count, +0x40 town indices), read by canBuild for the capitol.
struct OwnerTowns {
    int8_t count = 0;
    const int8_t* towns = nullptr;  // 48 entries
    int32_t player = -1;            // whose list: the slots past the 48 come from its record (map::PlayerTownAt)
};

// town::getBuildCostArray GOG 0x5c1080 (b) / getBuildCost GOG 0x5c10f0 (b): buildings 0..16 the general costs
// (BuildingCosts::general, 0x6a8160), 17..29 the town type's special ones (0x6a8344), 30 and above its dwellings
// (0x6a9880). nullopt: an index past the tables (the original reads past them), with b or the town type out of range.
// With the town constants, the special entries past the table (a Conflux's 26..29) are read from what follows it in the
// original's memory: TownConstants::included (0x6a8c20 = 0x6a8344 + 81 · 0x1c), as the original does.
std::optional<ResourceCost> BuildCost(const TownState& t, int32_t b, const BuildingCosts& costs,
                                      const TownConstants* constants = nullptr);

// town::canBuild(b): false when the town recorded in pH3Main->towns at the town's own number (a signed byte) has built
// this turn; else the building must be buildable here (+0x160) — the shipyard (6) then needs a boat cell (+0x08 not
// 0xff), the capitol (13) an owner without one (hasCapitol: a town of the owner with building 13 in +0x150) — not
// built yet (+0x158) and its requirements (TownConstants::requirements of the town type; in the tutorial the Castle's
// 32 does not need 16) built. nullopt: a town number past `towns`, a building outside 0..63, a town type outside 0..8
// with a building other than 6 and 13, a capitol check of an owner without a town list or with a town -1 or past
// `towns` (the original reads past the arrays or through NULL).
std::optional<bool> CanBuild(const TownState& t, int32_t b, const std::vector<TownState>& towns, const TownConstants& c,
                             uint8_t inTutorial, const OwnerTowns& owner);

}  // namespace h3::game
