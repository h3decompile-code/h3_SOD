#include "h3/map/town_setup.h"

#include <cmath>
#include <cstring>
#include <optional>

#include "h3/map/map_ids.h"
#include "h3/map/overlaid_player.h"  // player_field
#include "h3/map/player_record.h"

namespace h3::map {

namespace {

using game::BuildingBit;
using game::kBuildingCount;
using game::kTownTypeCount;
using game::TownState;

using content::Raw;
using B = content::BuildingId;

constexpr int32_t kTownObject = Raw(content::ObjectType::Town), kRandomTownObject = Raw(content::ObjectType::RandomTown),
                  kBoatObject = Raw(content::ObjectType::Boat);
constexpr uint16_t kBlockedFlag = 0x100, kEntranceFlag = 0x1000;
constexpr uint8_t kWater = uint8_t(Raw(content::Terrain::Water));
constexpr int32_t kFirstElemental = Raw(content::CreatureId::AirElemental);   // 112..115: not in RoE
constexpr int32_t kLastElemental = Raw(content::CreatureId::WaterElemental);
constexpr int kTower = Raw(content::TownType::Tower);
constexpr int kTavern = Raw(B::Tavern), kShipyard = Raw(B::Shipyard), kFort = Raw(B::Fort),
              kVillageHallBuilding = Raw(B::VillageHall), kHorde1 = Raw(B::Horde1),
              kHorde1Upgraded = Raw(B::Horde1Upgraded), kHorde2 = Raw(B::Horde2), kHorde2Upgraded = Raw(B::Horde2Upgraded),
              kGrailBuilding = Raw(B::Grail), kDwelling1 = Raw(B::Dwelling1), kDwelling2 = Raw(B::Dwelling2),
              kLookoutTower = Raw(B::TowerLookoutTower);

// town::getArmy: the town's own army, or its garrison hero's.
struct ArmyRef {
    int32_t* types;
    int32_t* counts;
};
std::optional<ArmyRef> ArmyOf(TownState& t, TownWorld& w) {
    // Inlined here: game::getHero GOG 0x4317d0 (town::getArmy's garrison hero)
    if (t.garrisonHero < 0) return ArmyRef{t.garrisonTypes, t.garrisonCounts};
    if (!w.heroes || size_t(t.garrisonHero) >= w.heroes->size()) return std::nullopt;
    game::HeroState& h = (*w.heroes)[size_t(t.garrisonHero)];
    return ArmyRef{h.armyTypes, h.armyCounts};
}

// A town type past the nine (a hacked map's template subtype) indexes every per-type table past its rows: 9..20 and
// the negative rows read run-time globals the model does not hold (g_townEligibleBuildMask's run-time neighbours,
// g_randomTownNames[-1]); 21..127 read g_hierarchyMask there, but g_dwellingType, g_eventBuildingIds,
// s_includedBuildings, the DEF names and g_randomTownNames past their rows make the original fault in newMap on
// every one of them (FULL-GAPS-15, Diff_NewMapTownSubtypePastTables): the refusal stands for that crash.
bool ValidTownType(int32_t type) { return type >= 0 && type < kTownTypeCount; }

// checkShipyardSquare: 1, 0 or kNotReproduced (a cell outside the array).
int ShipyardSquare(TownState& t, int32_t x, int32_t y, const TownWorld& w) {
    if (x < 0 || x >= w.mapWidth || y < 0 || y >= w.mapHeight) return 0;
    const int64_t size = w.body->size;
    const int64_t index = (int64_t(t.z) * size + y) * size + x;
    if (index < 0 || uint64_t(index) >= w.body->cells.size()) return kNotReproduced;
    const MapCell& c = w.body->cells[size_t(index)];
    if (c.terrain != kWater || (c.flags & kBlockedFlag)) return 0;
    if ((c.flags & kEntranceFlag) && c.objectType != kBoatObject) return 0;
    t.boatX = uint8_t(x);
    t.boatY = uint8_t(y);
    return 1;
}

}  // namespace

int OwnerDwellingBonus(int32_t oldOwner, int32_t owner, int32_t delta, TownWorld& w) {
    for (const Dwelling& d : *w.dwellings) {
        const int8_t o = int8_t(d.owner);
        if ((o != oldOwner && o != owner) || o < 0) continue;
        const int32_t creature = d.creatures[0];
        if (w.mapKind == 0 && creature >= kFirstElemental && creature <= kLastElemental) continue;  // getAlignment: -1
        // Inlined here: game::getAlignment GOG 0x4c6690 (RoE elementals -1, else the creature's town).
        if (creature < 0 || size_t(creature) >= w.creatures->size()) return kNotReproduced;
        const int32_t town = (*w.creatures)[size_t(creature)].town;
        if (town == -1) continue;
        const PlayerTowns& p = (*w.players)[size_t(o)];
        // The list up to the count unchecked (a hacked count reads the record's next fields, player_record.h); the
        // refusal before the first bonus changes.
        if (!PlayerTownsReadable(o, p.count)) return kNotReproduced;
        for (int i = 0; i < p.count; ++i) {
            const int8_t index = *PlayerTownAt(p.towns, o, i);
            if (index < 0 || size_t(index) >= w.towns->size()) return kNotReproduced;  // -1: a NULL town
            TownState& t = (*w.towns)[size_t(index)];
            if (int8_t(t.type) != town) continue;
            if (!ValidTownType(int8_t(t.type))) return kNotReproduced;
            game::ChangeGeneratorBonus(t, creature, delta);
        }
    }
    return 0;
}

bool ClearTownArmy(TownState& t, TownWorld& w) {
    const std::optional<ArmyRef> army = ArmyOf(t, w);
    if (!army) return false;
    for (int k = 0; k < game::kArmySlotCount; ++k) {  // armyGroup::initialize
        army->types[k] = -1;
        army->counts[k] = 0;
    }
    return true;
}

bool SetVisibility(int32_t x, int32_t y, int32_t z, int32_t player, int32_t radius, bool dropRecord, TownWorld& w) {
    if (player < 0 || player >= game::kPlayerCount) return true;
    const MapHeader& h = *w.header;
    const int8_t team = int8_t(h.U8(0x0d + size_t(player)));
    uint16_t mask = 0;
    for (int i = 0; i < game::kPlayerCount; ++i)
        if (int8_t(h.U8(0x0d + size_t(i))) == team) mask = uint16_t(mask | (1u << i));
    const double limit = double(radius) + w.constants->visionMargin;
    ShroudRecord record;
    record.player = w.currentPlayer;
    const int32_t x0 = int32_t(uint32_t(x) - uint32_t(radius)) < 0 ? 0 : x - radius;
    const int32_t x1 = w.mapWidth < x + radius + 1 ? w.mapWidth : x + radius + 1;
    const int32_t y0 = int32_t(uint32_t(y) - uint32_t(radius)) < 0 ? 0 : y - radius;
    const int32_t y1 = w.mapHeight < y + radius + 1 ? w.mapHeight : y + radius + 1;
    std::vector<uint8_t>& vision = w.body->tileVision;
    for (int32_t yy = y0; yy < y1; ++yy) {
        const int32_t dy = y - yy;
        for (int32_t xx = x0; xx < x1; ++xx) {
            const int32_t dx = x - xx;
            const int32_t d2 = int32_t(uint32_t(dx) * uint32_t(dx) + uint32_t(dy) * uint32_t(dy));
            if (!(std::sqrt(double(d2)) <= limit)) continue;
            // H3TileVision::GetTile: the globals, not the map size.
            // Inlined here: getMapExtraPtr GOG 0x4f79e0
            const int64_t index = (int64_t(w.mapHeight) * z + yy) * w.mapWidth + xx;
            if (index < 0 || uint64_t(index) * 2 + 2 > vision.size()) return false;
            uint8_t* tile = &vision[size_t(index) * 2];
            const uint16_t before = uint16_t(tile[0] | tile[1] << 8);
            const uint16_t after = uint16_t(before | mask);
            if (before == after) continue;
            ShroudEntry e;
            e.x = uint16_t(xx & kPointCoordMask);
            e.yz = uint16_t((yy & kPointCoordMask) | (z & kPointZMask) << kPointCoordBits);
            e.before = before;
            e.after = after;
            record.entries.push_back(e);
            tile[0] = uint8_t(after);
            tile[1] = uint8_t(after >> 8);
        }
    }
    if (dropRecord || record.entries.empty() || w.replaying) return true;
    if (w.playRecords) {
        PlayRecord r;
        r.player = record.player;
        r.shroud = std::move(record);
        w.playRecords->push_back(std::move(r));
    } else {
        w.records->push_back(std::move(record));
    }
    return true;
}

bool CheckShipyardSquare(TownState& t, int32_t x, int32_t y, const TownWorld& w) { return ShipyardSquare(t, x, y, w) == 1; }

bool IsGrailTarget(const MapHeader& h, const TownState& t) {
    const uint32_t vx = h.U16(0x48) & 0x3ffu, vy = h.U16(0x4c) & 0x3ffu, vz = h.U8(0x50) & 0xfu;
    if (vx == t.x && vy == t.y && vz == (t.z & 0xfu)) return true;
    return vx == 0x3ff && vy == 0x3ff && vz == 0xf;
}

int ClaimTown(int32_t number, int32_t owner, TownWorld& w) {
    if (number < 0 || size_t(number) >= w.towns->size()) return kNotReproduced;
    TownState& t = (*w.towns)[size_t(number)];
    const int32_t oldOwner = int8_t(t.owner);
    if (oldOwner == owner) return 0;
    if (oldOwner != -1) return kNotReproduced;  // town::deallocate and the team checks are not modelled
    if (!w.newMap) return kNotReproduced;       // game::recordClaimTown
    if (owner < 0 || owner > game::kPlayerCount - 1) return kNotReproduced;  // the town list is outside playersInfo
    // ADV-F10a: a 49th town of one colour (no hack needed) appends past the 48 slots, over the record's next bytes
    // (map::RecordAppend through the registered record sink): checked here, before the first change.
    const int8_t count = (*w.players)[size_t(owner)].count;
    const bool pastList = count < 0 || count >= kPlayerTownCapacity;
    if (pastList && !RecordAppendWritable(owner, kRecordTownList, 1, count)) return kNotReproduced;
    t.unk32 = 0;
    if (OwnerDwellingBonus(oldOwner, owner, -1, w) == kNotReproduced) return kNotReproduced;
    t.owner = int8_t(owner);
    if (!ClearTownArmy(t, w)) return kNotReproduced;
    PlayerTowns& p = (*w.players)[size_t(owner)];
    if (pastList) {  // m_townIds[m_numTowns] = town; m_numTowns++ over the record
        if (!RecordAppend(owner, kRecordTownList, 1, p.count, player_field::kTownCount, number)) return kNotReproduced;
    } else {
        p.towns[size_t(p.count)] = int8_t(uint8_t(number));
        ++p.count;
    }
    if (!SetVisibility(t.x, t.y, t.z, owner, 5, false, w)) return kNotReproduced;
    if (t.type == kTower) {
        if ((t.built & BuildingBit(kLookoutTower)) && !SetVisibility(t.x, t.y, t.z, owner, 20, false, w))
            return kNotReproduced;
        if (t.built & BuildingBit(kGrailBuilding)) {  // the Skyship
            if (!SetVisibility(w.mapWidth / 2, w.mapHeight / 2, 0, owner, w.mapWidth, false, w)) return kNotReproduced;
            if (w.body->underground != 0 && !SetVisibility(w.mapWidth / 2, w.mapHeight / 2, 1, owner, w.mapWidth, false, w))
                return kNotReproduced;
        }
    }
    return OwnerDwellingBonus(oldOwner, owner, 1, w);
}

int InitializeBuildings(TownState& t, const TownSetup& s, TownWorld& w, Random& rng) {
    const game::TownConstants& c = *w.constants;
    const std::vector<game::CreatureInfo>& cr = *w.creatures;
    const int type = int8_t(t.type);
    if (!ValidTownType(type)) return kNotReproduced;
    std::memset(t.recruits, 0, sizeof t.recruits);
    t.built = 0;
    t.builtIncluded = 0;
    if (!game::CreateBuilding(t, kVillageHallBuilding, c, cr)) return kNotReproduced;
    uint64_t forbidden = 0;
    if (w.header->VictoryType() == kVictoryGrail && !IsGrailTarget(*w.header, t)) forbidden = BuildingBit(kGrailBuilding);
    t.boatX = t.boatY = 0xff;
    bool shipyard = false;
    if (c.allowed[type] & BuildingBit(kShipyard)) {
        // Inlined here: checkShipyardSquare GOG 0x5c0c90 (ShipyardSquare: CheckShipyardSquare's body with the refusal)
        int r = ShipyardSquare(t, int32_t(t.x) - 1, int32_t(t.y) + 2, w);
        if (r == 0) r = ShipyardSquare(t, int32_t(t.x) + 1, int32_t(t.y) + 2, w);
        if (r == kNotReproduced) return kNotReproduced;
        shipyard = r == 1;
    }
    if (!shipyard) forbidden |= BuildingBit(kShipyard);
    if (s.customBuildings) {
        for (int k = 0; k < game::kMapBuildingCount; ++k)
            if ((s.disabled >> k) & 1) forbidden |= BuildingBit(c.mapBuildings[type][k]);
        if (forbidden & BuildingBit(kHorde1)) forbidden |= BuildingBit(kHorde1Upgraded);
        if (forbidden & BuildingBit(kHorde2)) forbidden |= BuildingBit(kHorde2Upgraded);
        t.buildable = c.allowed[type] & ~forbidden;
        uint64_t set = 0;
        for (int k = 0; k < game::kMapBuildingCount; ++k)
            if ((s.built >> k) & 1) {
                const int32_t b = c.mapBuildings[type][k];
                const int64_t at = int64_t(type) * kBuildingCount + b;
                if (b < 0 || at >= int64_t(std::size(c.included))) return kNotReproduced;
                set |= c.included[at] | BuildingBit(b);
            }
        for (int k = 0; k < kBuildingCount; ++k)
            if ((set & BuildingBit(k)) && !(t.buildable & BuildingBit(k))) set &= ~BuildingBit(k);
        for (int k = 0; k < kBuildingCount; ++k)
            if ((set & BuildingBit(k)) && !game::CreateBuilding(t, k, c, cr)) return kNotReproduced;
        return 0;
    }
    t.buildable = c.allowed[type] & ~forbidden;
    if (s.fort && !game::CreateBuilding(t, kFort, c, cr)) return kNotReproduced;
    if (t.owner >= 0) {
        if (!game::CreateBuilding(t, kTavern, c, cr)) return kNotReproduced;
        if (t.built & BuildingBit(kFort)) {
            if (!game::CreateBuilding(t, kDwelling1, c, cr)) return kNotReproduced;
            if (rng.Range(1, 100) <= 30 && !game::CreateBuilding(t, kDwelling2, c, cr)) return kNotReproduced;
        }
    } else {
        if (!game::CreateBuilding(t, kDwelling1, c, cr) || !game::CreateBuilding(t, kDwelling2, c, cr))
            return kNotReproduced;
    }
    return 0;
}

int InitializeTown(size_t index, const TownSetup& s, TownWorld& w, Random& rng) {
    if (index >= w.towns->size()) return kNotReproduced;
    const game::TownConstants& c = *w.constants;
    TownState& t = (*w.towns)[index];
    t.type = uint8_t(s.type);
    const int type = int8_t(t.type);
    if (!ValidTownType(type)) return kNotReproduced;
    t.owner = -1;
    std::memset(t.dwellingBonus, 0, sizeof t.dwellingBonus);
    if (ClaimTown(int8_t(t.number), int8_t(s.owner), w) == kNotReproduced) return kNotReproduced;
    // Inlined here: town::getArmy GOG 0x5c1460 (ArmyOf: the town's army, or its garrison hero's)
    const std::optional<ArmyRef> army = ArmyOf(t, w);
    if (!army) return kNotReproduced;
    if (!s.customGarrison) {
        for (int k = 0; k < game::kArmySlotCount; ++k) {
            army->types[k] = -1;
            army->counts[k] = 0;
        }
        if (t.owner < 0)
            for (int k = 0; k < 4; ++k) {
                if (rng.Range(1, 100) > c.neutralChance[k]) continue;
                const int32_t creature = game::kTownCreatures[type][k];
                const int32_t amount = rng.Range(c.neutralLow[k], c.neutralHigh[k]);
                game::AddStack(army->types, army->counts, creature, amount, -1);
            }
    } else {
        for (int k = 0; k < game::kArmySlotCount; ++k) {
            army->counts[k] = s.garrison.counts[k];
            if (army->counts[k] < 1) {
                army->types[k] = -1;
                continue;
            }
            int32_t creature = s.garrison.types[k];
            if (creature <= -2) {  // a random creature of level (-2 - type) / 2, upgraded for odd types
                int64_t level = (-2 - int64_t(creature)) / 2;
                if (creature & 1) level += game::kDwellingLevelCount;
                const int64_t at = int64_t(type) * game::kTownCreatureCount + level;
                if (at < 0 || at >= kTownTypeCount * game::kTownCreatureCount) return kNotReproduced;  // past the table
                creature = game::kTownCreatures[at / game::kTownCreatureCount][at % game::kTownCreatureCount];
            }
            army->types[k] = creature;
        }
    }
    if (InitializeBuildings(t, s, w, rng) == kNotReproduced) return kNotReproduced;
    t.builtIncluded = t.built;
    for (int k = 0; k < kBuildingCount; ++k)
        if (t.built & BuildingBit(k)) t.builtIncluded |= c.included[type * kBuildingCount + k];
    for (int k = 0; k < 3; ++k) t.excludedSpells[k] = 0;
    for (int i = 0; i < game::kHeroSpellCount; ++i)
        if (s.possibleSpells[size_t(i)]) t.excludedSpells[i >> 5] |= 1u << (i & 31);
    if (!game::InitializeSpells(t, s.forcedSpells, *w.spells, w.disabledSpells, c, rng)) return kNotReproduced;
    return 0;
}

int ProcessOnMapTowns(OnMapTowns& c) {
    TownWorld& w = c.world;
    for (game::NameIndex& v : *c.names) {
        for (uint8_t& b : v.unused) b = 1;
        v.available = int32_t(v.unused.size());
    }
    const std::vector<TownSetup>& setups = *c.setups;
    // Inlined here: town::town GOG 0x5bde80 (m_towns.resize's new records: game::ConstructTown's prototype)
    std::vector<TownState>& towns = *w.towns;
    if (towns.size() < setups.size()) towns.resize(setups.size(), game::ConstructTown(c.prototypeMemory));
    else if (setups.size() < towns.size()) towns.resize(setups.size());
    MapBody& body = *w.body;
    const int32_t levels = w.header->HasUnderground() ? 2 : 1;
    for (int32_t z = 0; z < levels; ++z)
        for (int32_t y = 0; y < w.mapHeight; ++y)
            for (int32_t x = 0; x < w.mapWidth; ++x) {
                const int64_t cellIndex = (int64_t(body.size) * z + y) * body.size + x;
                if (cellIndex < 0 || uint64_t(cellIndex) >= body.cells.size()) return kNotReproduced;
                MapCell& cell = body.cells[size_t(cellIndex)];
                if ((cell.objectType != kTownObject && cell.objectType != kRandomTownObject) || !(cell.flags & kEntranceFlag))
                    continue;
                const uint32_t index = cell.setup;
                if (index >= setups.size()) return kNotReproduced;
                const TownSetup& s = setups[index];
                TownState& t = towns[index];
                t.x = uint8_t(x);
                t.y = uint8_t(y);
                t.z = uint8_t(z);
                t.number = uint8_t(index);
                // host: refresh — game::convertObject GOG 0x4c9990 (after the random town's type, and after initialize).
                if (cell.objectType == kRandomTownObject) {
                    cell.objectType = kTownObject;
                    cell.objectSubtype = int16_t(s.type);
                    if (c.refresh) c.refresh(size_t(cellIndex));
                }
                if (s.customName) {
                    t.name = s.name;
                } else {
                    int32_t type = s.type;
                    if (!ValidTownType(type)) return kNotReproduced;
                    std::optional<int32_t> name = game::ChooseRandom((*c.names)[size_t(type)], *c.rng);
                    while (name && *name == -1) {
                        bool any = false;
                        for (const game::NameIndex& v : *c.names) any = any || v.available > 0;
                        if (!any) return kNotReproduced;  // the original draws types forever
                        type = c.rng->Range(0, kTownTypeCount - 1);
                        name = game::ChooseRandom((*c.names)[size_t(type)], *c.rng);
                    }
                    if (!name) return kNotReproduced;
                    const int64_t at = int64_t(type) * 16 + *name;
                    if (at < 0 || uint64_t(at) >= c.townNames->size()) return kNotReproduced;
                    t.name = (*c.townNames)[size_t(at)];
                }
                if (InitializeTown(index, s, w, *c.rng) == kNotReproduced) return kNotReproduced;
                if (c.refresh) c.refresh(size_t(cellIndex));
            }
    return 0;
}

}  // namespace h3::map
