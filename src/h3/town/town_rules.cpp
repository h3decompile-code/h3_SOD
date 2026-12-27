#include "h3/town/town_rules.h"
#include "h3/map/game_memory.h"
#include "h3/map/player_record.h"

#include "h3/adv/adv_ids.h"
#include "h3/adv/ai_player.h"
#include "h3/content/ids.h"

namespace h3::town {

namespace {

using content::BuildingId;
using content::ObjectType;
using content::Raw;
using content::TownType;
using game::TownState;
using map::kNotReproduced;
using B = BuildingId;

// Building ids stay plain ints in the public interface (any int: a hacked map's ids); these overloads take the enum.
uint64_t BuildingBit(int b) { return game::BuildingBit(b); }
uint64_t BuildingBit(BuildingId b) { return game::BuildingBit(Raw(b)); }
bool Built(const TownState& t, int b) { return (t.built & BuildingBit(b)) != 0; }
bool Built(const TownState& t, BuildingId b) { return Built(t, Raw(b)); }
bool Included(const TownState& t, int b) { return (t.builtIncluded & BuildingBit(b)) != 0; }
bool Included(const TownState& t, BuildingId b) { return Included(t, Raw(b)); }
bool IsType(int type, TownType tt) { return type == Raw(tt); }

// A dwelling's upgraded building is 7 ids further (Dwelling1 30 -> Dwelling1Upgraded 37).
constexpr int32_t kDwellingUpgradeStep = Raw(B::Dwelling1Upgraded) - Raw(B::Dwelling1);

// g_townSpecStructScreen 0x66cf98 and g_numOfTownSpecStrScreen 0x66d03c (the same in ENG HD): the hall's buildings
// per town type, each the first of its upgrade chain (SetupHall advances it). Slots past kHallSlotCount are unused.
#define H3_HALL_DWELLINGS B::Dwelling1, B::Dwelling2, B::Dwelling3, B::Dwelling4, B::Dwelling5, B::Dwelling6, B::Dwelling7
constexpr BuildingId kHallSlots[game::kTownTypeCount][kHallMaxSlots] = {
    {H3_HALL_DWELLINGS, B::MageGuild1, B::Tavern, B::Shipyard, B::Marketplace, B::Fort, B::VillageHall, B::Blacksmith,
     B::Horde1, B::Special21, B::MageGuild1, B::MageGuild1},  // Castle
    {H3_HALL_DWELLINGS, B::MageGuild1, B::Tavern, B::Marketplace, B::Fort, B::VillageHall, B::Blacksmith, B::Horde1,
     B::Horde2, B::Special22, B::Special17, B::MageGuild1},  // Rampart
    {H3_HALL_DWELLINGS, B::MageGuild1, B::Tavern, B::Special22, B::Marketplace, B::Fort, B::VillageHall, B::Blacksmith,
     B::Horde1, B::Special21, B::Special23, B::Special17},  // Tower
    {H3_HALL_DWELLINGS, B::MageGuild1, B::Tavern, B::Marketplace, B::Fort, B::VillageHall, B::Blacksmith, B::Horde1,
     B::Special21, B::Special22, B::Special23, B::Horde2},  // Inferno
    {H3_HALL_DWELLINGS, B::MageGuild1, B::Tavern, B::Shipyard, B::Marketplace, B::Fort, B::VillageHall, B::Blacksmith,
     B::Horde1, B::Special21, B::Special22, B::Special17},  // Necropolis
    {H3_HALL_DWELLINGS, B::MageGuild1, B::Tavern, B::Marketplace, B::Fort, B::VillageHall, B::Blacksmith, B::Horde1,
     B::Special17, B::Special21, B::Special22, B::Special23},  // Dungeon
    {H3_HALL_DWELLINGS, B::MageGuild1, B::Tavern, B::Marketplace, B::Fort, B::VillageHall, B::Blacksmith, B::Horde1,
     B::Special21, B::Special22, B::Special23, B::Special17},  // Stronghold
    {H3_HALL_DWELLINGS, B::MageGuild1, B::Tavern, B::Shipyard, B::Marketplace, B::Fort, B::VillageHall, B::Blacksmith,
     B::Horde1, B::Special21, B::Special17, B::MageGuild1},  // Fortress
    {H3_HALL_DWELLINGS, B::MageGuild1, B::Tavern, B::Shipyard, B::Marketplace, B::Fort, B::VillageHall, B::Blacksmith,
     B::Horde1, B::Special17, B::Special21, B::MageGuild1}};  // Conflux
#undef H3_HALL_DWELLINGS
constexpr uint8_t kHallSlotCount[game::kTownTypeCount] = {16, 17, 18, 18, 18, 18, 18, 17, 17};

const TownState* ListTown(const map::NewMapGame& g, int8_t id) {
    if (id < 0 || size_t(id) >= g.towns.size()) return nullptr;
    return &g.towns[size_t(id)];
}

}  // namespace

std::optional<bool> HasCapitol(const map::NewMapGame& g, int32_t player) {
    // m_players[player] unchecked (GOG 0x4b9f44 `movsx eax,byte ptr [ecx+3Eh]`): a player outside 0..7 (a town's hacked
    // owner byte) reads its overlaid record (ADV-F12); the list up to the count unchecked: a hacked count reads the
    // record's next fields (player_record.h).
    const std::optional<int8_t> count = map::AnyPlayerTownCount(g, player);
    if (!count) return std::nullopt;
    for (int i = 0; i < *count; ++i) {
        const std::optional<int8_t> slot = map::AnyPlayerTownAt(g, player, i);
        if (!slot) return std::nullopt;
        const TownState* t = ListTown(g, *slot);
        if (!t) return std::nullopt;
        if (Built(*t, B::Capitol)) return true;
    }
    return false;
}

std::optional<bool> CanEverBuild(const TownState& t, int32_t b, const map::NewMapGame& g, const game::TownConstants& c) {
    if (b < 0 || b >= game::kBuildingBitCount) return std::nullopt;
    if (!(t.buildable & BuildingBit(b))) return false;
    if (b == Raw(B::Shipyard)) return t.boatX != game::kNoDock;
    if (b == Raw(B::Capitol)) {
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
    for (int r = 0; r < game::kResourceCount; ++r)
        if (cost->r[r] > 0) {
            l.types[size_t(l.count)] = r;
            l.amounts[size_t(l.count)] = cost->r[r];
            ++l.count;
        }
    return l;
}

int32_t UpgradedDwellingId(int32_t id) {
    if (id == Raw(B::Horde1)) return Raw(B::Horde1Upgraded);
    if (id == Raw(B::Horde2)) return Raw(B::Horde2Upgraded);
    return id + kDwellingUpgradeStep;
}

int DestroyExtraCapitol(map::NewMapGame& g, int32_t town, const map::RandomObjectsContext* objects) {
    if (town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    TownState& t = g.towns[size_t(town)];
    if (!Built(t, B::Capitol) || t.owner < 0) return 0;
    // m_players[owner] unchecked: an owner past 7 reads its overlaid record (ADV-F12); the list up to the count
    // unchecked (player_record.h).
    const std::optional<int8_t> count = map::AnyPlayerTownCount(g, t.owner);
    if (!count) return kNotReproduced;
    for (int i = 0; i < *count; ++i) {
        const std::optional<int8_t> slot = map::AnyPlayerTownAt(g, t.owner, i);
        if (!slot) return kNotReproduced;
        const int8_t id = *slot;
        if (uint8_t(id) == t.number) continue;
        const TownState* other = ListTown(g, id);
        if (!other) return kNotReproduced;
        if (!Built(*other, B::Capitol)) continue;
        t.built = (t.built & ~BuildingBit(B::Capitol)) | BuildingBit(B::CityHall);
        t.builtIncluded &= ~BuildingBit(B::Capitol);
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
    if (!Included(t, B::Shipyard)) return 0;
    // type_point: 10-bit signed x and y, 4-bit signed z.
    const int32_t x = int32_t(t.boatX), y = int32_t(t.boatY);
    const int32_t z = int32_t(int8_t(uint8_t((t.z & 0xf) << 4))) >> 4;
    const map::MapBody& body = g.map.map.body;
    const int64_t i = (int64_t(z) * body.size + y) * body.size + x;
    if (i < 0 || uint64_t(i) >= body.cells.size()) return kNotReproduced;
    const map::MapCell& cell = body.cells[size_t(i)];
    if ((cell.flags & adv::cell_flag::kTrigger) &&
        (cell.objectType == Raw(ObjectType::Boat) || cell.objectType == Raw(ObjectType::Hero))) {
        if (Included(t, B::Ship)) return 0;
        return game::CreateBuilding(t, Raw(B::Ship), c, creatures) ? 0 : kNotReproduced;
    }
    if (!Built(t, B::Ship)) return 0;
    t.built &= ~BuildingBit(B::Ship);
    // updateFullBuildingMask (types 9..18 read the dwelling costs after the table, TH-Q1).
    return game::UpdateFullBuildingMask(t, c) ? 0 : kNotReproduced;
}

std::optional<HallView> SetupHall(const TownState& t, const map::NewMapGame& g, int32_t localPlayer,
                                  const game::TownConstants& c, const game::BuildingCosts& costs) {
    const int type = int8_t(t.type);
    if (type < 0 || type >= game::kTownTypeCount) return std::nullopt;
    HallView v;
    v.count = kHallSlotCount[type];
    for (int i = 0; i < v.count; ++i) {
        BuildingId b = kHallSlots[type][i];
        if (Raw(b) >= Raw(B::Dwelling1)) {
            if (Included(t, b)) b = content::FromRaw<BuildingId>(Raw(b) + kDwellingUpgradeStep);
        } else if (b == B::Fort) {
            if (Built(t, B::Fort)) b = B::Citadel;
            else if (Included(t, B::Citadel)) b = B::Castle;
        } else if (b == B::VillageHall) {
            if (Built(t, B::VillageHall)) b = B::TownHall;
            else if (Built(t, B::TownHall)) b = B::CityHall;
            else if (Included(t, B::CityHall)) b = B::Capitol;
        } else if (b == B::MageGuild1) {  // Stronghold and Fortress stop at level 3, Castle at level 4
            if (Built(t, B::MageGuild1)) b = B::MageGuild2;
            else if (Built(t, B::MageGuild2)) b = B::MageGuild3;
            else if (Built(t, B::MageGuild3))
                b = IsType(type, TownType::Stronghold) || IsType(type, TownType::Fortress) ? B::MageGuild3
                                                                                          : B::MageGuild4;
            else if (Included(t, B::MageGuild4)) b = IsType(type, TownType::Castle) ? B::MageGuild4 : B::MageGuild5;
        } else if (b == B::Marketplace) {
            if (Included(t, B::Marketplace)) b = B::ResourceSilo;
        }
        v.order[size_t(i)] = uint8_t(Raw(b));
    }
    // Town-specific slots (the numbers are hall slot indices): a built dwelling shows its horde's upgrade, and the
    // buildings that replace one another in one slot.
    const auto put = [&v](int slot, BuildingId b) { v.order[size_t(slot)] = uint8_t(Raw(b)); };
    switch (content::FromRaw<TownType>(type)) {
    case TownType::Castle:
        if (Included(t, B::Dwelling3Upgraded)) put(14, B::Horde1Upgraded);
        if (Included(t, B::Tavern)) put(8, B::Special22);
        if (Included(t, B::Shipyard)) put(9, B::Special17);
        break;
    case TownType::Rampart:
        if (Included(t, B::Dwelling2Upgraded)) put(13, B::Horde1Upgraded);
        if (Included(t, B::Dwelling5Upgraded)) put(14, B::Horde2Upgraded);
        if (Built(t, B::Special17) || Built(t, B::Special21)) put(16, B::Special21);
        break;
    case TownType::Tower:
        if (Included(t, B::Dwelling2Upgraded)) put(14, B::Horde1Upgraded);
        break;
    case TownType::Inferno:
        if (Included(t, B::Dwelling1Upgraded)) put(13, B::Horde1Upgraded);
        if (Included(t, B::Dwelling3Upgraded)) put(17, B::Horde2Upgraded);
        break;
    case TownType::Necropolis:
        if (Included(t, B::Dwelling1Upgraded)) put(14, B::Horde1Upgraded);
        break;
    case TownType::Dungeon:
    case TownType::Stronghold:
        if (Included(t, B::Dwelling1Upgraded)) put(13, B::Horde1Upgraded);
        break;
    case TownType::Fortress:
        if (Included(t, B::Dwelling1Upgraded)) put(14, B::Horde1Upgraded);
        if (Built(t, B::Special21) || Built(t, B::Special22)) put(15, B::Special22);
        break;
    case TownType::Conflux:
        if (Included(t, B::Dwelling1Upgraded)) put(14, B::Horde1Upgraded);
        break;
    default:  // checked above: 0..8 only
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
        for (int r = 0; r < game::kResourceCount && can; ++r) can = local.resources[size_t(r)] >= cost->r[r];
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
