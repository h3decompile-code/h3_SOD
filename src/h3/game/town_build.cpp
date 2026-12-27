#include "h3/game/town_build.h"

#include <cstring>

#include "h3/map/player_record.h"

namespace h3::game {

namespace {

using B = content::BuildingId;
constexpr int kShipyard = content::Raw(B::Shipyard), kCapitol = content::Raw(B::Capitol),
              kBlacksmith = content::Raw(B::Blacksmith), kDwelling1 = content::Raw(B::Dwelling1),
              kDwelling3 = content::Raw(B::Dwelling3);
constexpr int kCastleTown = content::Raw(content::TownType::Castle);

}  // namespace

std::optional<ResourceCost> BuildCost(const TownState& t, int32_t b, const BuildingCosts& costs,
                                      const TownConstants* constants) {
    if (b < kGeneralBuildingCount) {
        if (b < 0) return std::nullopt;
        return costs.general[b];
    }
    const int32_t type = int8_t(t.type);
    if (b < kDwelling1) {  // the original indexes the tables flat
        const int32_t i = type * kSpecialBuildingCount + b - kGeneralBuildingCount;
        if (i >= kTownTypeCount * kSpecialBuildingCount && constants) {
            const size_t offset = size_t(i - kTownTypeCount * kSpecialBuildingCount) * sizeof(ResourceCost);
            if (offset + sizeof(ResourceCost) > sizeof constants->included) return std::nullopt;
            ResourceCost c;
            std::memcpy(c.r, reinterpret_cast<const uint8_t*>(constants->included) + offset, sizeof c.r);
            return c;
        }
        if (i < 0 || i >= kTownTypeCount * kSpecialBuildingCount) return std::nullopt;
        return (&costs.special[0][0])[i];
    }
    const int32_t i = type * kTownCreatureCount + b - kDwelling1;
    if (i < 0 || i >= kTownTypeCount * kTownCreatureCount) return std::nullopt;
    return (&costs.dwelling[0][0])[i];
}

std::optional<bool> CanBuild(const TownState& t, int32_t b, const std::vector<TownState>& towns, const TownConstants& c,
                             uint8_t inTutorial, const OwnerTowns& owner) {
    const int32_t number = int8_t(t.number);
    if (number < 0 || size_t(number) >= towns.size()) return std::nullopt;
    if (towns[size_t(number)].builtThisTurn) return false;
    if (b < 0 || b >= kBuildingBitCount) return std::nullopt;
    const uint64_t mask = BuildingBit(b);
    if (!(t.buildable & mask)) return false;
    if (b == kShipyard) return t.boatX != kNoDock;  // the shipyard needs a boat cell
    if (b == kCapitol) {  // the capitol: one per player
    // Inlined here: playerData::hasCapitol GOG 0x4b9f40
        if (!owner.towns) return std::nullopt;
        // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
        for (int i = 0; i < owner.count; ++i) {
            const std::optional<int8_t> slot = map::PlayerTownAt(owner.towns, owner.player, i);
            if (!slot) return std::nullopt;
            const int32_t id = *slot;
            if (id < 0 || size_t(id) >= towns.size()) return std::nullopt;
            if (towns[size_t(id)].built & BuildingBit(kCapitol)) return false;
        }
        return true;
    }
    const int32_t index = b + int32_t(int8_t(t.type)) * kBuildingCount;
    if (index < 0 || index >= kTownTypeCount * kBuildingCount) return std::nullopt;
    uint64_t requirements = (&c.requirements[0][0])[index];
    if (inTutorial && b == kDwelling3 && t.type == kCastleTown) requirements &= ~BuildingBit(kBlacksmith);
    if (t.builtIncluded & mask) return false;
    return (t.builtIncluded & requirements) == requirements;
}

}  // namespace h3::game
