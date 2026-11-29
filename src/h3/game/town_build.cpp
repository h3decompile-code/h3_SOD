#include "h3/game/town_build.h"

#include <cstring>

#include "h3/map/player_record.h"

namespace h3::game {

std::optional<ResourceCost> BuildCost(const TownState& t, int32_t b, const BuildingCosts& costs,
                                      const TownConstants* constants) {
    if (b < 17) {
        if (b < 0) return std::nullopt;
        return costs.general[b];
    }
    const int32_t type = int8_t(t.type);
    if (b < 30) {  // the original indexes the tables flat
        const int32_t i = type * 9 + b - 17;
        if (i >= kTownTypeCount * 9 && constants) {
            const size_t offset = size_t(i - kTownTypeCount * 9) * sizeof(ResourceCost);
            if (offset + sizeof(ResourceCost) > sizeof constants->included) return std::nullopt;
            ResourceCost c;
            std::memcpy(c.r, reinterpret_cast<const uint8_t*>(constants->included) + offset, sizeof c.r);
            return c;
        }
        if (i < 0 || i >= kTownTypeCount * 9) return std::nullopt;
        return (&costs.special[0][0])[i];
    }
    const int32_t i = type * 14 + b - 30;
    if (i < 0 || i >= kTownTypeCount * 14) return std::nullopt;
    return (&costs.dwelling[0][0])[i];
}

std::optional<bool> CanBuild(const TownState& t, int32_t b, const std::vector<TownState>& towns, const TownConstants& c,
                             uint8_t inTutorial, const OwnerTowns& owner) {
    const int32_t number = int8_t(t.number);
    if (number < 0 || size_t(number) >= towns.size()) return std::nullopt;
    if (towns[size_t(number)].builtThisTurn) return false;
    if (b < 0 || b >= 64) return std::nullopt;
    const uint64_t mask = BuildingBit(b);
    if (!(t.buildable & mask)) return false;
    if (b == 6) return t.boatX != 0xff;  // the shipyard needs a boat cell
    if (b == 13) {  // the capitol: one per player
        if (!owner.towns) return std::nullopt;
        // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
        for (int i = 0; i < owner.count; ++i) {
            const std::optional<int8_t> slot = map::PlayerTownAt(owner.towns, owner.player, i);
            if (!slot) return std::nullopt;
            const int32_t id = *slot;
            if (id < 0 || size_t(id) >= towns.size()) return std::nullopt;
            if (towns[size_t(id)].built & BuildingBit(13)) return false;
        }
        return true;
    }
    const int32_t index = b + int32_t(int8_t(t.type)) * kBuildingCount;
    if (index < 0 || index >= kTownTypeCount * kBuildingCount) return std::nullopt;
    uint64_t requirements = (&c.requirements[0][0])[index];
    if (inTutorial && b == 32 && t.type == 0) requirements &= ~BuildingBit(16);
    if (t.builtIncluded & mask) return false;
    return (t.builtIncluded & requirements) == requirements;
}

}  // namespace h3::game
