#include "h3/town/town_rules.h"
#include "h3/map/player_record.h"

#include "h3/adv/ai_player.h"

namespace h3::town {

namespace {

using game::BuildingBit;
using game::TownState;
using map::kNotReproduced;

constexpr int kShipyard = 6, kFort = 7, kCitadel = 8, kCastle = 9, kVillageHall = 10, kTownHall = 11, kCityHall = 12,
              kCapitol = 13, kMarketplace = 14, kSilo = 15, kSpecial = 17, kHordeUpgraded = 19, kBoat = 20,
              kExtra0 = 21, kExtra1 = 22, kHorde2Upgraded = 25, kTavern = 5, kDwelling0 = 30;
constexpr int kStronghold = 6, kFortressType = 7;
constexpr int32_t kBoatObject = 8, kHeroObject = 34;

bool Built(const TownState& t, int b) { return (t.built & BuildingBit(b)) != 0; }
bool Included(const TownState& t, int b) { return (t.builtIncluded & BuildingBit(b)) != 0; }

// g_townSpecStructScreen 0x66cf98 and g_numOfTownSpecStrScreen 0x66d03c (the same in ENG HD).
constexpr uint8_t kHallSlots[game::kTownTypeCount][18] = {
    {30, 31, 32, 33, 34, 35, 36, 0, 5, 6, 14, 7, 10, 16, 18, 21, 0, 0},
    {30, 31, 32, 33, 34, 35, 36, 0, 5, 14, 7, 10, 16, 18, 24, 22, 17, 0},
    {30, 31, 32, 33, 34, 35, 36, 0, 5, 22, 14, 7, 10, 16, 18, 21, 23, 17},
    {30, 31, 32, 33, 34, 35, 36, 0, 5, 14, 7, 10, 16, 18, 21, 22, 23, 24},
    {30, 31, 32, 33, 34, 35, 36, 0, 5, 6, 14, 7, 10, 16, 18, 21, 22, 17},
    {30, 31, 32, 33, 34, 35, 36, 0, 5, 14, 7, 10, 16, 18, 17, 21, 22, 23},
    {30, 31, 32, 33, 34, 35, 36, 0, 5, 14, 7, 10, 16, 18, 21, 22, 23, 17},
    {30, 31, 32, 33, 34, 35, 36, 0, 5, 6, 14, 7, 10, 16, 18, 21, 17, 0},
    {30, 31, 32, 33, 34, 35, 36, 0, 5, 6, 14, 7, 10, 16, 18, 17, 21, 0}};
constexpr uint8_t kHallSlotCount[game::kTownTypeCount] = {16, 17, 18, 18, 18, 18, 18, 17, 17};

const TownState* ListTown(const map::NewMapGame& g, int8_t id) {
    if (id < 0 || size_t(id) >= g.towns.size()) return nullptr;
    return &g.towns[size_t(id)];
}

}  // namespace

std::optional<bool> HasCapitol(const map::NewMapGame& g, int32_t player) {
    if (player < 0 || player >= map::kPlayerCount) return std::nullopt;
    const map::PlayerTowns& pt = g.playerTowns[size_t(player)];
    // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
    for (int i = 0; i < pt.count; ++i) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, player, i);
        if (!slot) return std::nullopt;
        const TownState* t = ListTown(g, *slot);
        if (!t) return std::nullopt;
        if (Built(*t, kCapitol)) return true;
    }
    return false;
}

std::optional<bool> CanEverBuild(const TownState& t, int32_t b, const map::NewMapGame& g, const game::TownConstants& c) {
    if (b < 0 || b >= 64) return std::nullopt;
    if (!(t.buildable & BuildingBit(b))) return false;
    if (b == kShipyard) return t.boatX != 0xff;
    if (b == kCapitol) {
        const std::optional<bool> has = HasCapitol(g, t.owner);
        if (!has) return std::nullopt;
        if (*has) return false;
    }
    const int32_t index = b + int32_t(int8_t(t.type)) * game::kBuildingCount;
    if (index < 0 || index >= game::kTownTypeCount * game::kBuildingCount) return std::nullopt;
    const uint64_t requirements = (&c.requirements[0][0])[index];
    return ((t.builtIncluded | t.buildable) & requirements) == requirements;
}

std::optional<CostList> BuildCostList(const TownState& t, int32_t b, const game::BuildingCosts& costs,
                                      const game::TownConstants* constants) {
    const std::optional<game::ResourceCost> cost = game::BuildCost(t, b, costs, constants);
    if (!cost) return std::nullopt;
    CostList l;
    for (int r = 0; r < 7; ++r)
        if (cost->r[r] > 0) {
            l.types[size_t(l.count)] = r;
            l.amounts[size_t(l.count)] = cost->r[r];
            ++l.count;
        }
    return l;
}

int32_t UpgradedDwellingId(int32_t id) {
    if (id == 18) return 19;
    if (id == 24) return 25;
    return id + 7;
}

int DestroyExtraCapitol(map::NewMapGame& g, int32_t town, const map::RandomObjectsContext* objects) {
    if (town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    TownState& t = g.towns[size_t(town)];
    if (!Built(t, kCapitol) || t.owner < 0) return 0;
    if (t.owner >= map::kPlayerCount) return kNotReproduced;
    const map::PlayerTowns& pt = g.playerTowns[size_t(t.owner)];
    // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
    for (int i = 0; i < pt.count; ++i) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, t.owner, i);
        if (!slot) return kNotReproduced;
        const int8_t id = *slot;
        if (uint8_t(id) == t.number) continue;
        const TownState* other = ListTown(g, id);
        if (!other) return kNotReproduced;
        if (!Built(*other, kCapitol)) continue;
        t.built = (t.built & ~BuildingBit(kCapitol)) | BuildingBit(kCityHall);
        t.builtIncluded &= ~BuildingBit(kCapitol);
        if (!objects) return kNotReproduced;
        map::MapBody& body = g.map.map.body;
        const int64_t c = (int64_t(t.z) * body.size + t.y) * body.size + t.x;
        if (c < 0 || uint64_t(c) >= body.cells.size()) return kNotReproduced;
        return map::RefreshMapItemAppearance(body.cells[size_t(c)], g.map.map.objects, *objects) != 0 ? kNotReproduced
                                                                                                     : 0;
    }
    return 0;
}

int UpdateShipyard(map::NewMapGame& g, int32_t town, const game::TownConstants& c,
                   const std::vector<game::CreatureInfo>& creatures) {
    if (town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    TownState& t = g.towns[size_t(town)];
    if (!Included(t, kShipyard)) return 0;
    // type_point: 10-bit signed x and y, 4-bit signed z.
    const int32_t x = int32_t(t.boatX), y = int32_t(t.boatY);
    const int32_t z = int32_t(int8_t(uint8_t((t.z & 0xf) << 4))) >> 4;
    const map::MapBody& body = g.map.map.body;
    const int64_t i = (int64_t(z) * body.size + y) * body.size + x;
    if (i < 0 || uint64_t(i) >= body.cells.size()) return kNotReproduced;
    const map::MapCell& cell = body.cells[size_t(i)];
    if ((cell.flags & 0x1000) && (cell.objectType == kBoatObject || cell.objectType == kHeroObject)) {
        if (Included(t, kBoat)) return 0;
        return game::CreateBuilding(t, kBoat, c, creatures) ? 0 : kNotReproduced;
    }
    if (!Built(t, kBoat)) return 0;
    t.built &= ~BuildingBit(kBoat);
    if (int8_t(t.type) < 0 || t.type >= game::kTownTypeCount) return kNotReproduced;
    t.builtIncluded = t.built;
    for (int k = 0; k < game::kBuildingCount; ++k)
        if (Built(t, k)) t.builtIncluded |= c.included[t.type * game::kBuildingCount + k];
    return 0;
}

std::optional<HallView> SetupHall(const TownState& t, const map::NewMapGame& g, int32_t localPlayer,
                                  const game::TownConstants& c, const game::BuildingCosts& costs) {
    const int type = int8_t(t.type);
    if (type < 0 || type >= game::kTownTypeCount) return std::nullopt;
    HallView v;
    v.count = kHallSlotCount[type];
    for (int i = 0; i < v.count; ++i) {
        uint8_t b = kHallSlots[type][i];
        if (b >= kDwelling0) {
            if (Included(t, b)) b = uint8_t(b + 7);
        } else if (b == kFort) {
            if (Built(t, kFort)) b = kCitadel;
            else if (Included(t, kCitadel)) b = kCastle;
        } else if (b == kVillageHall) {
            if (Built(t, kVillageHall)) b = kTownHall;
            else if (Built(t, kTownHall)) b = kCityHall;
            else if (Included(t, kCityHall)) b = kCapitol;
        } else if (b == 0) {  // the mage guild
            if (Built(t, 0)) b = 1;
            else if (Built(t, 1)) b = 2;
            else if (Built(t, 2)) b = type == kStronghold || type == kFortressType ? 2 : 3;
            else if (Included(t, 3)) b = type == 0 ? 3 : 4;
        } else if (b == kMarketplace) {
            if (Included(t, kMarketplace)) b = kSilo;
        }
        v.order[size_t(i)] = b;
    }
    switch (type) {
    case 0:
        if (Included(t, 39)) v.order[14] = kHordeUpgraded;
        if (Included(t, kTavern)) v.order[8] = kExtra1;
        if (Included(t, kShipyard)) v.order[9] = kSpecial;
        break;
    case 1:
        if (Included(t, 38)) v.order[13] = kHordeUpgraded;
        if (Included(t, 41)) v.order[14] = kHorde2Upgraded;
        if (Built(t, kSpecial) || Built(t, kExtra0)) v.order[16] = kExtra0;
        break;
    case 2:
        if (Included(t, 38)) v.order[14] = kHordeUpgraded;
        break;
    case 3:
        if (Included(t, 37)) v.order[13] = kHordeUpgraded;
        if (Included(t, 39)) v.order[17] = kHorde2Upgraded;
        break;
    case 4:
        if (Included(t, 37)) v.order[14] = kHordeUpgraded;
        break;
    case 5:
    case 6:
        if (Included(t, 37)) v.order[13] = kHordeUpgraded;
        break;
    case 7:
        if (Included(t, 37)) v.order[14] = kHordeUpgraded;
        if (Built(t, kExtra0) || Built(t, kExtra1)) v.order[15] = kExtra1;
        break;
    case 8:
        if (Included(t, 37)) v.order[14] = kHordeUpgraded;
        break;
    }
    if (!t.builtThisTurn) {
        const std::optional<uint64_t> mask = adv::BuildableMask(t, g, c);
        if (!mask) return std::nullopt;
        v.canBuild = *mask;
    }
    if (localPlayer < 0 || localPlayer >= map::kPlayerCount) return std::nullopt;
    const map::PlayerState& local = g.players[size_t(localPlayer)];
    for (int i = 0; i < v.count; ++i) {  // canBuy
        const std::optional<game::ResourceCost> cost = game::BuildCost(t, v.order[size_t(i)], costs, &c);
        if (!cost) return std::nullopt;
        bool can = true;
        for (int r = 0; r < 7 && can; ++r) can = local.resources[size_t(r)] >= cost->r[r];
        if (can) v.canBuy |= BuildingBit(v.order[size_t(i)]);
    }
    for (int i = 0; i < v.count; ++i) {
        const uint8_t b = v.order[size_t(i)];
        int8_t state = -1;
        if (Included(t, b)) state = 0;
        else if (!(v.canBuild & BuildingBit(b))) state = 1;
        else if (!(v.canBuy & BuildingBit(b))) state = 2;
        v.state[size_t(i)] = state;
        if (state == 0) v.frame[size_t(i)] = 0;
        else if (state == -1) v.frame[size_t(i)] = 1;
        else {
            const std::optional<bool> ever = CanEverBuild(t, b, g, c);
            if (!ever) return std::nullopt;
            v.frame[size_t(i)] = *ever ? 2 : 3;
        }
    }
    return v;
}

}  // namespace h3::town
