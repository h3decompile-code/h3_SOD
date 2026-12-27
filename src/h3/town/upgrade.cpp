#include "h3/town/upgrade.h"

#include <cmath>

#include "h3/game/hero_level.h"
#include "h3/game/player_did.h"
#include "h3/game/town_data.h"
#include "h3/game/town_past.h"

namespace h3::town {

namespace {

using map::kNotReproduced;

constexpr int32_t kCreatureUpgradeSpecialty = content::Raw(content::SpecialtyType::Conversion);
constexpr int32_t kFirstElemental = content::Raw(content::CreatureId::AirElemental);   // 112
constexpr int32_t kLastElemental = content::Raw(content::CreatureId::WaterElemental);  // 115
constexpr int32_t kRoeMap = 0;  // mapKind: Restoration of Erathia
constexpr int kFirstDwelling = content::Raw(content::BuildingId::Dwelling1);  // 30
constexpr int kLastDwelling = content::Raw(content::BuildingId::Dwelling7);   // 36
constexpr int kDwellingUpgradeStep = content::Raw(content::BuildingId::Dwelling1Upgraded) - kFirstDwelling;  // 7
constexpr int32_t kGold = content::Raw(content::Resource::Gold);  // the last resource; 0..5 the others

bool RoeElemental(int32_t type, int32_t mapKind) { return mapKind == kRoeMap && type >= kFirstElemental && type <= kLastElemental; }

// The creature record's town and level (type -1: the static data before the table). false: past the table.
bool TownLevel(int32_t type, const std::vector<game::CreatureInfo>& creatures, int32_t& town, int32_t& level,
               const game::HeroTables* past = nullptr) {
    if (type == -1) {
        town = kNoCreatureTown;
        level = kNoCreatureLevel;
        return true;
    }
    if (type < 0 || size_t(type) >= creatures.size()) {
        // akCreatureTypeTraits[type].m_town / m_level (+0, +4) past the table (QR1-T9): the row the original reads.
        if (!past) return false;
        const std::optional<int32_t> t = game::CreatureRowI32(*past, type, 0), l = game::CreatureRowI32(*past, type, 4);
        if (!t || !l) return false;
        town = *t;
        level = *l;
        return true;
    }
    town = creatures[size_t(type)].town;
    level = creatures[size_t(type)].level;
    return true;
}

// g_dwellingType read flat (town * 14 + index, as the original indexes it): past the 9 rows the exe's .data after them
// (TH-Q1: a past-table creature's town field, game::TownCreatureAt). nullopt: before the table, or past what is known.
std::optional<int32_t> Dwelling(int32_t town, int32_t index) { return game::TownCreatureAt(town, index); }

// getCreatureDwellingIndex (inlined): the creature's index in its town's 14 creatures (its level, or level + 7), or
// -1. The town's row is read flat (creatures 122..128 have town 8 and level -1). nullopt: past the tables.
std::optional<int32_t> DwellingIndex(int32_t type, const std::vector<game::CreatureInfo>& creatures,
                                     const game::HeroTables* past = nullptr) {
    int32_t town = 0, level = 0;
    if (!TownLevel(type, creatures, town, level, past)) return std::nullopt;
    if (town == -1) return -1;
    std::optional<int32_t> d = Dwelling(town, level);
    if (!d) return std::nullopt;
    if (type == *d) return level;
    d = Dwelling(town, level + game::kDwellingLevelCount);
    if (!d) return std::nullopt;
    if (type == *d) return level + game::kDwellingLevelCount;
    return -1;
}

int32_t Ftol(double v) { return int32_t(int64_t(std::trunc(v))); }

}  // namespace

const std::array<float, game::kDwellingLevelCount> kUpgradeCostFactor = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.0f, 1.0f};

std::optional<bool> IsBaseCreature(int32_t type, int32_t mapKind, const std::vector<game::CreatureInfo>& creatures,
                                   const game::HeroTables* past) {
    if (RoeElemental(type, mapKind)) return false;
    const std::optional<int32_t> index = DwellingIndex(type, creatures, past);
    if (!index) return std::nullopt;
    return *index >= 0 && *index < game::kDwellingLevelCount;
}

std::optional<int32_t> UpgradedCreature(int32_t type, int32_t mapKind, const std::vector<game::CreatureInfo>& creatures) {
    if (RoeElemental(type, mapKind)) return -1;
    const std::optional<int32_t> index = DwellingIndex(type, creatures);
    if (!index) return std::nullopt;
    if (*index < 0 || *index >= game::kDwellingLevelCount) return -1;
    return Dwelling(creatures[size_t(type)].town, *index + game::kDwellingLevelCount);
}

std::optional<std::array<int32_t, game::kResourceCount>> UpgradeCost(int32_t creature, int32_t upgrade, int32_t amount,
                                                  const std::vector<game::CreatureInfo>& creatures) {
    if (creature < 0 || size_t(creature) >= creatures.size() || upgrade < 0 || size_t(upgrade) >= creatures.size())
        return std::nullopt;
    const game::CreatureInfo& from = creatures[size_t(creature)];
    const game::CreatureInfo& to = creatures[size_t(upgrade)];
    std::array<int32_t, game::kResourceCount> cost{};
    for (int r = 0; r < game::kResourceCount; ++r) cost[size_t(r)] = to.cost[r] > from.cost[r] ? (to.cost[r] - from.cost[r]) * amount : 0;
    return cost;
}

std::optional<int32_t> ViewArmyUpgrade(const ArmyRef& group, int32_t slot, const game::HeroState* hero,
                                       const game::TownState* town, int32_t mapKind,
                                       const std::vector<game::CreatureInfo>& creatures,
                                       const std::vector<game::HeroSpecialty>& specialties,
                                       const std::vector<game::HeroSpecialty>* past) {
    if (slot < 0 || slot >= game::kArmySlotCount) return std::nullopt;
    const int32_t type = group.types[slot];
    int32_t upgrade = -1;
    if (town) {
        int32_t alignment = -1;
        if (!RoeElemental(type, mapKind)) {
            int32_t level = 0;
            if (!TownLevel(type, creatures, alignment, level)) return std::nullopt;
        }
        if (alignment == int32_t(int8_t(town->type))) {
            const int ttype = int8_t(town->type);
            if (ttype < 0 || ttype >= game::kTownTypeCount) return std::nullopt;
            for (int i = kFirstDwelling; i <= kLastDwelling; ++i) {
                if (game::kTownCreatures[ttype][i - kFirstDwelling] != type) continue;
                if (!(town->builtIncluded & game::BuildingBit(i + kDwellingUpgradeStep))) continue;
                const std::optional<int32_t> u = UpgradedCreature(type, mapKind, creatures);
                if (!u) return std::nullopt;
                upgrade = *u;
                break;
            }
        }
    }
    if (hero) {
        const game::HeroSpecialty* row = nullptr;
        if (hero->id >= 0 && size_t(hero->id) < specialties.size()) row = &specialties[size_t(hero->id)];
        else if (past && hero->id >= int32_t(specialties.size()) && size_t(hero->id) - specialties.size() < past->size())
            row = &(*past)[size_t(hero->id) - specialties.size()];  // oor-recheck-game: the exe's row past the table
        if (!row) return std::nullopt;
        const game::HeroSpecialty& s = *row;
        // A row past the table (ids 156..255) may hold heap pointers of the hero records laid over it (TH-Q2). An
        // unknown m_type is a pointer, never 6: the specialty is skipped. Otherwise the chain of game.cpp:6675-6679
        // reads each field only when the comparisons before it failed: an unknown m_creature / m_upgradeAlternateSubject
        // is never a creature type, but upgradedCreatureType of it indexes the creature table by a pointer (refused);
        // an unknown m_upgradeResult is refused only when it is taken.
        constexpr uint8_t kCreatureBit = 1u << 1, kAlternateBit = 1u << 5, kResultBit = 1u << 6;
        if (!(s.unknown & 1u) && s.type == kCreatureUpgradeSpecialty) {
            auto matches = [&](int32_t subject, bool unknown) -> std::optional<bool> {
                if (!unknown && type == subject) return true;
                if (unknown) return std::nullopt;  // upgradedCreatureType(a heap pointer)
                const std::optional<int32_t> u = UpgradedCreature(subject, mapKind, creatures);
                if (!u) return std::nullopt;
                return type == *u;
            };
            std::optional<bool> match = matches(s.bonusId, (s.unknown & kCreatureBit) != 0);
            if (!match) return std::nullopt;
            if (!*match) {
                match = matches(s.upgrade2, (s.unknown & kAlternateBit) != 0);
                if (!match) return std::nullopt;
            }
            if (*match) {
                if (s.unknown & kResultBit) return std::nullopt;
                upgrade = s.upgradeTo;
            }
        }
    }
    return upgrade;
}

std::optional<bool> CanPayUpgrade(const ArmyRef& group, int32_t slot, int32_t upgrade, const map::PlayerState& payer,
                                  const std::vector<game::CreatureInfo>& creatures) {
    if (slot < 0 || slot >= game::kArmySlotCount) return std::nullopt;
    const std::optional<std::array<int32_t, game::kResourceCount>> cost =
        UpgradeCost(group.types[slot], upgrade, group.counts[slot], creatures);
    if (!cost) return std::nullopt;
    for (int r = 0; r < game::kResourceCount; ++r)
        if (payer.resources[size_t(r)] < (*cost)[size_t(r)]) return false;
    return true;
}

int ViewArmyResult(ArmyRef group, int32_t slot, int32_t upgrade, int32_t dialogReturn, map::PlayerState& payer,
                   const std::vector<game::CreatureInfo>& creatures) {
    if (slot < 0 || slot >= game::kArmySlotCount) return kNotReproduced;
    if (dialogReturn == kViewArmyDismiss) {
        const game::Doing doing(game::Did::kDismissStack);
        group.types[slot] = -1;
        group.counts[slot] = 0;
    } else if (dialogReturn == kViewArmyUpgrade) {
        const game::Doing doing(game::Did::kUpgrade);
        const std::optional<std::array<int32_t, game::kResourceCount>> cost =
            UpgradeCost(group.types[slot], upgrade, group.counts[slot], creatures);
        if (!cost) return kNotReproduced;
        for (int r = 0; r < game::kResourceCount; ++r) payer.resources[size_t(r)] -= (*cost)[size_t(r)];
        group.types[slot] = upgrade;
    }
    return 0;
}

int HillFortRecalculate(HillFort& f, const game::HeroState& hero, const map::PlayerState& payer, int32_t mapKind,
                        const std::vector<game::CreatureInfo>& creatures, const game::HeroTables* past) {
    bool upgradeAllValid = false, allUpgraded = true;
    f.totalCost.fill(0);
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        HillFortSlot& s = f.slot[size_t(i)];
        s.resourceIndex = -1;
        s.type = hero.armyTypes[i];
        s.count = hero.armyCounts[i];
        int32_t town = 0;
        if (!TownLevel(s.type, creatures, town, s.level, past)) return kNotReproduced;
        s.cost.fill(0);
        const std::optional<bool> base = IsBaseCreature(s.type, mapKind, creatures, past);
        if (!base) return kNotReproduced;
        if (*base) {
            upgradeAllValid = true;
            allUpgraded = false;
            if (s.level != 0) {
                const std::optional<int32_t> upgraded = UpgradedCreature(s.type, mapKind, creatures);
                if (!upgraded) return kNotReproduced;
                const std::optional<std::array<int32_t, game::kResourceCount>> cost = UpgradeCost(s.type, *upgraded, s.count, creatures);
                if (!cost) return kNotReproduced;
                s.cost = *cost;
                if (s.level < 0 || s.level >= game::kDwellingLevelCount) return kNotReproduced;
                const float gold = float(s.cost[kGold]);
                s.cost[kGold] = Ftol(double(gold) * double(kUpgradeCostFactor[size_t(s.level)]));
                f.totalCost[kGold] += s.cost[kGold];
                for (int r = 0; r < kGold; ++r)
                    if (s.cost[size_t(r)]) {
                        f.totalCost[size_t(r)] += s.cost[size_t(r)];
                        s.resourceIndex = r;
                    }
            }
        }
        if (s.type != -1 && s.count > 0) {
            if (!*base) {
                s.state = 0;
            } else {
                bool afford = true;
                for (int r = 0; r < game::kResourceCount && afford; ++r) afford = s.cost[size_t(r)] <= payer.resources[size_t(r)];
                s.state = afford ? 1 : 2;
            }
        }
    }
    bool afford = true;
    for (int r = 0; r < game::kResourceCount && afford; ++r) afford = f.totalCost[size_t(r)] <= payer.resources[size_t(r)];
    if (afford && upgradeAllValid) f.allState = 1;
    else if (allUpgraded) f.allState = 0;
    else f.allState = 2;
    return 0;
}

int HillFortUpgradeSlot(HillFort& f, int32_t which, game::HeroState& hero, map::PlayerState& payer, int32_t mapKind,
                        const std::vector<game::CreatureInfo>& creatures) {
    if (which < 0 || which >= game::kArmySlotCount) return kNotReproduced;
    HillFortSlot& s = f.slot[size_t(which)];
    if (s.state != 1 || s.type == -1 || s.count <= 0) return 0;
    const std::optional<bool> base = IsBaseCreature(s.type, mapKind, creatures);
    if (!base) return kNotReproduced;
    if (!*base) return 0;
    const std::optional<int32_t> upgraded = UpgradedCreature(s.type, mapKind, creatures);
    if (!upgraded) return kNotReproduced;
    const game::Doing doing(game::Did::kUpgrade, hero.id);
    hero.armyTypes[which] = *upgraded;
    for (int r = 0; r < game::kResourceCount; ++r) payer.resources[size_t(r)] -= s.cost[size_t(r)];
    return 0;
}

int HillFortUpgradeAll(HillFort& f, game::HeroState& hero, map::PlayerState& payer, int32_t mapKind,
                       const std::vector<game::CreatureInfo>& creatures) {
    if (f.allState != 1) return 0;
    for (int i = 0; i < game::kArmySlotCount; ++i)
        if (HillFortUpgradeSlot(f, i, hero, payer, mapKind, creatures) != 0) return kNotReproduced;
    return 0;
}

}  // namespace h3::town
