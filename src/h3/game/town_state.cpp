#include "h3/game/town_state.h"

#include <cstring>
#include <iterator>

#include "h3/game/town_past.h"

namespace h3::game {

namespace {

using B = content::BuildingId;
using content::Raw;
constexpr int kMageGuild1 = Raw(B::MageGuild1), kFort = Raw(B::Fort), kCitadel = Raw(B::Citadel),
              kCastle = Raw(B::Castle), kTownHall = Raw(B::TownHall), kCityHall = Raw(B::CityHall),
              kCapitol = Raw(B::Capitol), kSpecial23 = Raw(B::Special23), kDecor27 = Raw(B::Decor27),
              kDecor28 = Raw(B::Decor28), kDecor29 = Raw(B::Decor29), kTowerLibrary = Raw(B::TowerLibrary),
              kDwelling1 = Raw(B::Dwelling1), kDwelling7 = Raw(B::Dwelling7),
              kDwelling1Upgraded = Raw(B::Dwelling1Upgraded), kDwelling7Upgraded = Raw(B::Dwelling7Upgraded);
constexpr int kRampart = Raw(content::TownType::Rampart), kTower = Raw(content::TownType::Tower),
              kNecropolis = Raw(content::TownType::Necropolis), kConflux = Raw(content::TownType::Conflux);

// Every field of the 0x168-byte record but the name, in offset order.
template <class T, class V>
void VisitFields(T& t, V&& v) {
    v("number", 0x00, t.number);
    v("owner", 0x01, t.owner);
    v("builtThisTurn", 0x02, t.builtThisTurn);
    v("unk03", 0x03, t.unk03);
    v("type", 0x04, t.type);
    v("x", 0x05, t.x);
    v("y", 0x06, t.y);
    v("z", 0x07, t.z);
    v("boatX", 0x08, t.boatX);
    v("boatY", 0x09, t.boatY);
    v("garrisonHero", 0x0c, t.garrisonHero);
    v("visitingHero", 0x10, t.visitingHero);
    v("mageLevel", 0x14, t.mageLevel);
    v("recruits", 0x16, t.recruits);
    v("unk32", 0x32, t.unk32);
    v("manaVortex", 0x33, t.manaVortex);
    v("mysticPondCount", 0x34, t.mysticPondCount);
    v("mysticPondType", 0x38, t.mysticPondType);
    v("portalCreature", 0x3c, t.portalCreature);
    v("portalCount", 0x40, t.portalCount);
    v("spells", 0x44, t.spells);
    v("guildSpells", 0xbc, t.guildSpells);
    v("excludedSpells", 0xd4, t.excludedSpells);
    v("garrisonTypes", 0xe0, t.garrisonTypes);
    v("garrisonCounts", 0xfc, t.garrisonCounts);
    v("dwellingBonus", 0x118, t.dwellingBonus);
    v("built", 0x150, t.built);
    v("builtIncluded", 0x158, t.builtIncluded);
    v("buildable", 0x160, t.buildable);
}

// A building list of initializeGameData: {head, items..., -1}, ... until a head is negative. Each head gets
// mask[head] |= bit(item) | mask[item] in list order; heads also go into *heads. clearHeads: createRequirementMasks
// clears mask[head] first. false: the list leaves the exe's data or names a building outside 0..43.
bool ApplyList(const res::ExeImage& exe, uint32_t va, uint64_t* mask, uint64_t* heads, bool clearHeads) {
    auto read = [&](uint32_t at, int32_t& v) {
        const uint8_t* p = exe.At(at, 4);
        if (!p) return false;
        std::memcpy(&v, p, 4);
        return true;
    };
    uint32_t p = va;
    for (int guard = 0; guard < 1000; ++guard) {
        int32_t head = 0;
        if (!read(p, head) || head < 0 || head >= kBuildingCount) return false;
        p += 4;
        if (heads) *heads |= BuildingBit(head);
        if (clearHeads) mask[head] = 0;
        int32_t item = 0;
        if (!read(p, item)) return false;
        while (item >= 0) {
            if (item >= kBuildingCount) return false;
            mask[head] |= BuildingBit(item);
            mask[head] |= mask[item];
            p += 4;
            if (!read(p, item)) return false;
        }
        int32_t next = 0;
        if (!read(p + 4, next)) return false;
        if (next < 0) return true;
        p += 4;
    }
    return false;
}

bool ValidType(const TownState& t) { return int8_t(t.type) >= 0 && int8_t(t.type) < kTownTypeCount; }

}  // namespace

const std::vector<TownField>& TownFields() {
    static const std::vector<TownField> fields = [] {
        std::vector<TownField> v;
        TownState t;
        VisitFields(t, [&](const char* name, uint32_t offset, const auto& f) { v.push_back({name, offset, uint32_t(sizeof f)}); });
        return v;
    }();
    return fields;
}

void TownToBytes(const TownState& t, uint8_t* out) {
    VisitFields(t, [&](const char*, uint32_t offset, const auto& f) { std::memcpy(out + offset, &f, sizeof f); });
}

void TownFromBytes(const uint8_t* in, TownState& t) {
    VisitFields(t, [&](const char*, uint32_t offset, auto& f) { std::memcpy(&f, in + offset, sizeof f); });
}

TownState ConstructTown(const TownState& memory) {
    TownState t = memory;
    const TownState d;  // the constructor's values are the member defaults
    t.name.clear();
    std::memset(t.excludedSpells, 0, sizeof t.excludedSpells);
    std::memcpy(t.garrisonTypes, d.garrisonTypes, sizeof t.garrisonTypes);  // H3Army(), then -1 again (REP STOSD)
    std::memset(t.garrisonCounts, 0, sizeof t.garrisonCounts);
    t.type = 0;
    t.mysticPondCount = 0;
    t.mysticPondType = -1;
    t.number = 0;
    t.x = t.y = t.z = 0;
    t.visitingHero = -1;
    t.built = d.built;  // [0x66cde8] (0x66be08): the village hall
    t.builtIncluded = t.built;
    t.mageLevel = 0;
    t.owner = -1;
    t.garrisonHero = -1;
    t.portalCreature = -1;
    t.builtThisTurn = 0;
    t.manaVortex = 1;
    return t;
}

TownExeData TownExeData::Rus() {
    TownExeData d;
    const uint32_t req[kTownTypeCount] = {0x63dc60, 0x63de04, 0x63dfc4, 0x63e180, 0x63e344, 0x63e4fc, 0x63e6b0, 0x63e850, 0x63e9f4};
    const uint32_t inc[kTownTypeCount] = {0x63ec80, 0x63ecac, 0x63ecf4, 0x63ed14, 0x63ed50, 0x63ed70, 0x63ed90, 0x63edb0, 0x63edd0};
    std::memcpy(d.requirementLists, req, sizeof req);
    std::memcpy(d.includedLists, inc, sizeof inc);
    d.includedCommon = 0x63eba4;
    d.hordes = 0x687810;
    d.hordeBuildings = 0x641e08;
    d.mapBuildings = 0x687930;
    d.neutralChance = 0x687ef4;
    d.guildSpells = 0x6772c3;
    d.visionMargin = 0x639c50;
    d.buildingBits = 0x66bdb8;
    return d;
}

bool LoadTownConstants(const res::ExeImage& exe, const TownExeData& data, const BuildingCosts& costs, TownConstants& out) {
    out = TownConstants{};
    const uint8_t* bits = exe.At(data.buildingBits, kBuildingBitCount * 8);
    if (!bits) return false;
    for (int k = 0; k < kBuildingBitCount; ++k) {
        uint64_t v = 0;
        std::memcpy(&v, bits + 8 * k, 8);
        if (v != BuildingBit(k)) return false;
    }
    // initializeGameData: the requirement masks (their heads are the buildings a town type may have), then the included
    // masks (the common list, then the town's own).
    for (int t = 0; t < kTownTypeCount; ++t)
        if (!ApplyList(exe, data.requirementLists[t], out.requirements[t], &out.allowed[t], true)) return false;
    for (int t = 0; t < kTownTypeCount; ++t) {
        uint64_t* inc = &out.included[t * kBuildingCount];
        if (!ApplyList(exe, data.includedCommon, inc, nullptr, false)) return false;
        if (!ApplyList(exe, data.includedLists[t], inc, nullptr, false)) return false;
    }
    // The dwelling costs right after the table (initializeBuildingCostsTables' g_dwellingCosts), read as qwords.
    static_assert(sizeof costs.dwelling == TownConstants::kIncludedPastCosts * 8, "the costs fill whole qwords");
    std::memcpy(&out.included[kTownTypeCount * kBuildingCount], &costs.dwelling[0][0], sizeof costs.dwelling);
    // town::initializeHordes GOG 0x5bdf60: each horde creature found among the town's first 8 creatures gets its level,
    // the upgraded creature and level, and the bonus copied; the others keep the exe's values.
    const uint8_t* hordes = exe.At(data.hordes, sizeof out.hordes);
    if (!hordes) return false;
    for (int t = 0; t < kTownTypeCount; ++t)
        for (int j = 0; j < kHordesPerTown; ++j) {
            const uint8_t* e = hordes + 0x20 * t + 0x10 * j;
            Horde& h = out.hordes[t][j];
            std::memcpy(&h.creature, e, 4);
            std::memcpy(&h.bonus, e + 4, 2);
            std::memcpy(&h.level, e + 6, 2);
            std::memcpy(&h.upgraded, e + 8, 4);
            std::memcpy(&h.upgradedBonus, e + 0xc, 2);
            std::memcpy(&h.upgradedLevel, e + 0xe, 2);
            for (int16_t s = 0; s <= kDwellingLevelCount; ++s)  // 8 creatures: the first upgraded one too
                if (h.creature == kTownCreatures[t][s]) {
                    h.level = s;
                    h.upgradedLevel = int16_t(s + kDwellingLevelCount);
                    h.upgraded = kTownCreatures[t][s + kDwellingLevelCount];
                    h.upgradedBonus = h.bonus;
                    break;
                }
        }
    const uint8_t* hb = exe.At(data.hordeBuildings, sizeof out.hordeBuildings);
    const uint8_t* mb = exe.At(data.mapBuildings, sizeof out.mapBuildings);
    const uint8_t* ng = exe.At(data.neutralChance, 3 * sizeof out.neutralChance);
    const uint8_t* gs = exe.At(data.guildSpells, sizeof out.guildSpells);
    const uint8_t* vm = exe.At(data.visionMargin, sizeof out.visionMargin);
    if (!hb || !mb || !ng || !gs || !vm) return false;
    std::memcpy(out.hordeBuildings, hb, sizeof out.hordeBuildings);
    std::memcpy(out.mapBuildings, mb, sizeof out.mapBuildings);
    std::memcpy(out.neutralChance, ng, sizeof out.neutralChance);
    std::memcpy(out.neutralLow, ng + 16, sizeof out.neutralLow);
    std::memcpy(out.neutralHigh, ng + 32, sizeof out.neutralHigh);
    std::memcpy(out.guildSpells, gs, sizeof out.guildSpells);
    std::memcpy(&out.visionMargin, vm, sizeof out.visionMargin);
    return true;
}

bool IsBuildingBuilt(const TownState& t, int id, bool withIncluded) {
    return ((withIncluded ? t.builtIncluded : t.built) & BuildingBit(id)) != 0;
}

bool IsLegalBuilding(const TownState& t, int id) { return (t.buildable & BuildingBit(id)) != 0; }

int32_t TownPortraitFrame(const TownState& t, bool isSmall) {
    int32_t frame = int8_t(t.type) * 2;  // Inlined here: town::hasBuilding GOG 0x4305a0 (7, true)
    if (!IsBuildingBuilt(t, kFort, true)) frame += 18;
    if (t.builtThisTurn) ++frame;
    if (isSmall) frame += 2;
    return frame;
}

bool TownCanBuildDock(const TownState& t) { return t.boatX != kNoDock; }

void CalcNumLevelArchers(const TownState& t, int32_t& numArchers, int32_t& archerLevel) {
    archerLevel = 10;
    int32_t level = 4;
    for (int building = 0; building < kBuildingCount; ++building)
        if (IsLegalBuilding(t, building) && IsBuildingBuilt(t, building, false)) ++level;
    numArchers = level;
}

void HordeEffect(const TownConstants& c, int32_t type, int32_t slot, int32_t& creature, int16_t& bonus, int16_t& dwelling) {
    const Horde& h = c.hordes[type][slot >> 1];
    creature = (slot & 1) ? h.upgraded : h.creature;
    bonus = (slot & 1) ? h.upgradedBonus : h.bonus;
    dwelling = (slot & 1) ? h.upgradedLevel : h.level;
}

std::optional<int32_t> TownHorde(const TownState& t, int32_t dwelling, const TownConstants& c) {
    if (dwelling < 0 || dwelling > 33) return std::nullopt;
    if (!IsBuildingBuilt(t, kDwelling1 + dwelling, true)) return kBuildingCount;
    for (int slot = 0; slot < kHordeBuildingCount; ++slot) {
        if (!IsBuildingBuilt(t, c.hordeBuildings[slot], true)) continue;
        if (int8_t(t.type) < 0 || int8_t(t.type) >= kTownTypeCount) return std::nullopt;  // past the horde table
        int32_t creature;
        int16_t bonus, level;
        HordeEffect(c, t.type, slot, creature, bonus, level);
        if (level == dwelling) return c.hordeBuildings[slot];
    }
    return kBuildingCount;
}

std::optional<int32_t> TownHordeBonus(const TownState& t, int32_t dwelling, const TownConstants& c) {
    if (dwelling < 0 || dwelling > 33) return std::nullopt;
    if (!IsBuildingBuilt(t, kDwelling1 + dwelling, true)) return 0;
    int32_t result = 0;
    for (int slot = 0; slot < kHordeBuildingCount; ++slot) {
        if (!IsBuildingBuilt(t, c.hordeBuildings[slot], true)) continue;
        if (int8_t(t.type) < 0 || int8_t(t.type) >= kTownTypeCount) return std::nullopt;  // past the horde table
        int32_t creature;
        int16_t bonus, level;
        HordeEffect(c, t.type, slot, creature, bonus, level);
        if (level == dwelling) result = bonus;
    }
    return result;
}

int32_t TownHordeEffect(int32_t building, const TownConstants& c) {
    for (int16_t slot = 0; slot < kHordeBuildingCount; ++slot)
        if (c.hordeBuildings[slot] == building) return slot;
    return -1;
}

int32_t TownTypeNameIndex(const TownState& t) { return int8_t(t.type) + 1; }

int TownMapArt(const TownState& t) {
    if (t.built & BuildingBit(kCapitol)) return 2;
    if ((t.built & BuildingBit(kFort)) || (t.built & BuildingBit(kCitadel)) || IsBuildingBuilt(t, kCastle, false))
        return 1;
    return 0;
}

std::optional<uint64_t> IncludedAt(const TownConstants& c, int64_t index) {
    if (index < 0 || index >= int64_t(std::size(c.included))) return std::nullopt;
    return c.included[size_t(index)];
}

bool UpdateFullBuildingMask(TownState& t, const TownConstants& c) {
    t.builtIncluded = t.built;
    const int64_t type = int8_t(t.type);
    for (int k = 0; k < kBuildingCount; ++k) {
        if (!(t.built & BuildingBit(k))) continue;
        const std::optional<uint64_t> included = IncludedAt(c, type * kBuildingCount + k);
        if (!included) return false;
        t.builtIncluded |= *included;
    }
    return true;
}

namespace {
// The level word of horde building j (s_constHordeEffects[type][j].m_dwelling, entries of 8 bytes read flat): the
// computed rows for 0..8, the exe's .data past them for 9..127 (PastHordeEffect). nullopt: a negative type.
std::optional<int> HordeLevel(const TownConstants& c, int32_t type, int j) {
    if (type >= 0 && type < kTownTypeCount) {
        const Horde& h = c.hordes[type][j / 2];
        return j % 2 ? h.upgradedLevel : h.level;
    }
    const std::optional<HordeEffectWords> e = PastHordeEffect(type, j);
    if (!e) return std::nullopt;
    return e->dwelling;
}
}  // namespace

std::optional<int> CreatedBuildingId(const TownState& t, int b, const TownConstants& c, bool& crash) {
    crash = false;
    if (b < 0 || b >= kBuildingCount) return std::nullopt;
    const int type = int8_t(t.type);
    const std::optional<uint64_t> included = IncludedAt(c, int64_t(type) * kBuildingCount + b);
    if (!included) return std::nullopt;
    uint64_t mask = (t.built | BuildingBit(b)) & ~*included;
    const auto inBits = [](int k) { return k >= 0 && k < kBuildingBitCount; };
    int built = b;
    for (int j = 0; j < kHordeBuildingCount; ++j) {
        const std::optional<int> hordeLevel = HordeLevel(c, type, j);
        if (!hordeLevel) return std::nullopt;
        const int level = *hordeLevel;
        if (b == c.hordeBuildings[j]) {
            if (!inBits(kDwelling1 + level)) return std::nullopt;
            mask &= ~BuildingBit(kDwelling1 + level);
            if (level < kDwellingLevelCount) {
                if (!inBits(kDwelling1Upgraded + level)) return std::nullopt;
                if (mask & BuildingBit(kDwelling1Upgraded + level)) {
                    if (j == kHordeBuildingCount - 1) {  // g_hordeBuildings[4]: the word after the table
                        crash = true;
                        return std::nullopt;
                    }
                    mask &= ~(BuildingBit(b) | BuildingBit(kDwelling1Upgraded + level));
                    built = c.hordeBuildings[j + 1];
                    mask |= BuildingBit(built);
                }
            }
        }
        if ((mask & BuildingBit(c.hordeBuildings[j])) && b == kDwelling1Upgraded + level) {
            if (j == kHordeBuildingCount - 1) {
                crash = true;
                return std::nullopt;
            }
            mask &= ~(BuildingBit(b) | BuildingBit(c.hordeBuildings[j]));
            built = c.hordeBuildings[j + 1];
            mask |= BuildingBit(built);
        }
    }
    return built;
}

bool CreateBuilding(TownState& t, int b, const TownConstants& c, const std::vector<CreatureInfo>& creatures) {
    if (b < 0 || b >= kBuildingCount) return false;
    // The signed type byte: past 8 the included rows run on into the dwelling costs (IncludedAt), the horde rows and
    // g_dwellingType into the exe's .data (HordeLevel, TownCreatureAt; TH-Q1).
    const int type = int8_t(t.type);
    const std::optional<uint64_t> included = IncludedAt(c, int64_t(type) * kBuildingCount + b);
    if (!included) return false;
    t.built |= BuildingBit(b);
    t.built &= ~*included;
    // The four horde buildings with the town's levels: entry 0's level, its upgrade, entry 1's level, its upgrade.
    // g_bitNumber is read with a level only where createBuilding reads it (TH-T5: not for every slot).
    const auto inBits = [](int k) { return k >= 0 && k < kBuildingBitCount; };
    for (int j = 0; j < kHordeBuildingCount; ++j) {
        const std::optional<int> hordeLevel = HordeLevel(c, type, j);
        if (!hordeLevel) return false;
        const int level = *hordeLevel;
        if (b == c.hordeBuildings[j]) {
            if (!inBits(kDwelling1 + level)) return false;  // past the bit table
            if (level < kDwellingLevelCount && !inBits(kDwelling1Upgraded + level)) return false;
            t.built &= ~BuildingBit(kDwelling1 + level);
            if (level < kDwellingLevelCount && (t.built & BuildingBit(kDwelling1Upgraded + level))) {
                if (j == 3) return false;  // the word after the horde buildings
                t.built &= ~BuildingBit(b);
                t.built &= ~BuildingBit(kDwelling1Upgraded + level);
                const int next = c.hordeBuildings[j + 1];
                t.built |= BuildingBit(next);
            }
        }
        if ((t.built & BuildingBit(c.hordeBuildings[j])) && b == kDwelling1Upgraded + level) {
            if (j == 3) return false;
            t.built &= ~BuildingBit(b);
            t.built &= ~BuildingBit(c.hordeBuildings[j]);
            t.built |= BuildingBit(c.hordeBuildings[j + 1]);
        }
    }
    if (b >= kDwelling1 && b <= kDwelling7) {
        const std::optional<int32_t> creature = TownCreatureAt(type, b - kDwelling1);
        if (!creature || *creature < 0 || size_t(*creature) >= creatures.size()) return false;
        t.recruits[b - kDwelling1] = int16_t(creatures[size_t(*creature)].grow);
    }
    if (b >= kDwelling1Upgraded && b <= kDwelling7Upgraded) {
        t.recruits[b - kDwelling1] = t.recruits[b - kDwelling1Upgraded];
        t.recruits[b - kDwelling1Upgraded] = 0;
    }
    if (type == kRampart || type == kNecropolis || type == kConflux) {
        switch (b) {
        case kVillageHall: return CreateBuilding(t, kSpecial23, c, creatures);
        case kTownHall: return CreateBuilding(t, kDecor27, c, creatures);
        case kCityHall: return CreateBuilding(t, kDecor28, c, creatures);
        case kCapitol: return CreateBuilding(t, kDecor29, c, creatures);
        default: break;
        }
    }
    return true;
}

void ChangeGeneratorBonus(TownState& t, int32_t creature, int32_t delta) {
    const int type = int8_t(t.type);
    int k = 0;
    while (k < kTownCreatureCount && kTownCreatures[type][k] != creature) ++k;
    if (k == kTownCreatureCount) return;
    t.dwellingBonus[k] = int32_t(uint32_t(t.dwellingBonus[k]) + uint32_t(delta));
    if (k < kDwellingLevelCount)
        t.dwellingBonus[k + kDwellingLevelCount] =
            int32_t(uint32_t(t.dwellingBonus[k + kDwellingLevelCount]) + uint32_t(delta));
}

// armyGroup::add GOG 0x44ace0 (H3Army::AddStack) on a type and a count array (town_state.h).
int AddStack(int32_t types[kArmySlotCount], int32_t counts[kArmySlotCount], int32_t type, int32_t amount, int slot) {
    if (slot == -1) {
        slot = 0;
        while (slot < kArmySlotCount && types[slot] != type) ++slot;
        if (slot == kArmySlotCount) {
            slot = 0;
            while (types[slot] != -1)
                if (++slot >= kArmySlotCount) return 0;
        }
    }
    types[slot] = type;
    if (counts[slot] < 0) counts[slot] = 0;
    counts[slot] = int32_t(uint32_t(counts[slot]) + uint32_t(amount));
    return 1;
}

bool InitializeSpells(TownState& t, const std::bitset<kHeroSpellCount>& forced, const std::vector<SpellInfo>& spells,
                      const uint8_t* disabled, const TownConstants& c, Random& rng) {
    if (!ValidType(t) || spells.size() < kHeroSpellCount) return false;
    const int type = int8_t(t.type);
    std::bitset<kHeroSpellCount> excluded;
    for (int i = 0; i < kHeroSpellCount; ++i)
        excluded[size_t(i)] = ((t.excludedSpells[i >> 5] >> (i & 31)) & 1) || disabled[i] != 0;
    int32_t* slots = &t.spells[0][0];
    for (int level = 1; level <= kGuildLevelCount; ++level) {
        const int count = c.guildSpells[level] + 1;
        for (int s = 0; s < count; ++s) {
            const int slot = (level - 1) * kGuildSlotCount + s;
            if (slot >= kGuildLevelCount * kGuildSlotCount) return false;  // past the spell table (guildSpells)
            int32_t total = 0;
            bool taken = false;
            for (int i = 0; i < kHeroSpellCount && !taken; ++i) {
                if (excluded[size_t(i)] || spells[size_t(i)].level != level) continue;
                total = int32_t(uint32_t(total) + uint32_t(spells[size_t(i)].chance[type]));
                if (forced[size_t(i)]) {
                    slots[slot] = i;
                    excluded[size_t(i)] = true;
                    taken = true;
                }
            }
            if (taken) continue;
            if (total == 0) {
                slots[slot] = -1;
                continue;
            }
            int32_t r = rng.Range(1, total);
            int i = 0;
            for (; i < kHeroSpellCount; ++i) {
                if (excluded[size_t(i)] || spells[size_t(i)].level != level) continue;
                r = int32_t(uint32_t(r) - uint32_t(spells[size_t(i)].chance[type]));
                if (r <= 0) break;
            }
            if (i >= kHeroSpellCount) return false;  // the original writes 70 and throws out_of_range
            slots[slot] = i;
            excluded[size_t(i)] = true;
        }
    }
    int8_t mage = kGuildLevelCount;
    while (mage > 0 && !(t.built & BuildingBit(kMageGuild1 + mage - 1))) --mage;
    t.mageLevel = mage;
    std::memset(t.guildSpells, 0, sizeof t.guildSpells);
    for (int level = 1; level <= t.mageLevel; ++level) {
        int n = c.guildSpells[level];
        if (type == kTower && (t.builtIncluded & BuildingBit(kTowerLibrary))) ++n;  // the Tower's library
        while (n > 0 && (level - 1) * kGuildSlotCount + n - 1 < kGuildLevelCount * kGuildSlotCount &&
               slots[(level - 1) * kGuildSlotCount + n - 1] == -1)
            --n;
        t.guildSpells[level - 1] = uint8_t(n);
    }
    return true;
}

NameIndex MakeNameIndex(int32_t min, int32_t max) {
    NameIndex v;
    v.minimum = min;
    v.available = max - min + 1;
    v.unused.assign(v.available > 0 ? size_t(v.available) : 0, 1);
    return v;
}

// TPickANumber::pick GOG 0x50c740.
std::optional<int32_t> ChooseRandom(NameIndex& v, Random& rng) {
    if (v.available <= 0) return v.minimum - 1;
    // rng: GOG 0x50c761 (TPickANumber::pick)
    int32_t r = v.available == 1 ? 0 : rng.Next() % v.available;
    for (size_t i = 0;; ++i) {
        if (i >= v.unused.size()) return std::nullopt;
        if (!v.unused[i]) continue;
        if (r == 0) {
            --v.available;
            v.unused[i] = 0;
            return v.minimum + int32_t(i);
        }
        --r;
    }
}

}  // namespace h3::game
