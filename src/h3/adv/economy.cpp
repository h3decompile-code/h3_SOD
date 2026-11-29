#include "h3/adv/economy.h"
#include "h3/map/player_record.h"

#include <cmath>

namespace h3::adv {

const std::array<int32_t, 7> kMineProduction = {2, 1, 2, 1, 1, 1, 1000};
const std::array<std::array<int32_t, 7>, 9> kSiloIncome = {{
                                                            {1, 0, 1, 0, 0, 0, 0},
                                                            {0, 0, 0, 0, 1, 0, 0},
                                                            {0, 0, 0, 0, 0, 1, 0},
                                                            {0, 1, 0, 0, 0, 0, 0},
                                                            {1, 0, 1, 0, 0, 0, 0},
                                                            {0, 0, 0, 1, 0, 0, 0},
                                                            {1, 0, 1, 0, 0, 0, 0},
                                                            {1, 0, 1, 0, 0, 0, 0},
                                                            {0, 1, 0, 0, 0, 0, 0}}};
const std::array<int32_t, 4> kEstatesGold = {0, 125, 250, 500};
const std::array<double, 3> kHandicapLoss = {0.0, 0.15, 0.3};

namespace {
constexpr float kLevelFactor = 0.05f;  // 0x63eae4 (0x63dac4)

bool Has(uint64_t mask, int bit) { return (mask >> bit) & 1; }

// _ftol: truncation toward zero to 32 bits (the low dword of the 64-bit result).
int32_t Ftol(double v) { return int32_t(int64_t(std::trunc(v))); }

// The body slots of a hero holding the artifact.
int32_t CountWorn(const game::HeroState& h, int32_t artifact) {
    int32_t n = 0;
    for (const game::HeroArtifact& a : h.bodyArtifacts) n += a.id == artifact;
    return n;
}

// The creatures of a type in an army (armyGroup::getCreatureTotal 0x44aa90 (0x44b320)).
int32_t CreatureTotal(const int32_t (&types)[7], const int32_t (&counts)[7], int32_t creature) {
    int32_t n = 0;
    for (int k = 0; k < 7; ++k)
        if (types[k] == creature) n += counts[k];
    return n;
}
}  // namespace

std::optional<int32_t> NumOfGivenArtifact(int32_t player, int32_t artifact, const EconomyContext& ctx) {
    if (player < 0 || player >= map::kPlayerCount) return std::nullopt;
    const map::PlayerState& p = (*ctx.players)[size_t(player)];
    const map::PlayerTowns& pt = (*ctx.playerTowns)[size_t(player)];
    const std::vector<game::HeroState>& heroes = *ctx.heroes;
    int32_t n = 0;
    // Both lists up to their counts unchecked: a hacked count reads the record's next fields (player_record.h).
    for (int i = 0; i < p.heroCount; ++i) {
        const std::optional<int32_t> slot = map::PlayerHeroAt(p.heroes, player, i);
        if (!slot) return std::nullopt;
        const int32_t id = *slot;
        if (id < 0 || size_t(id) >= heroes.size()) return std::nullopt;
        n += CountWorn(heroes[size_t(id)], artifact);
    }
    for (int i = 0; i < pt.count; ++i) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, player, i);
        if (!slot) return std::nullopt;
        const int32_t t = *slot;
        if (t < 0 || size_t(t) >= ctx.towns->size()) return std::nullopt;
        const int32_t gh = (*ctx.towns)[size_t(t)].garrisonHero;
        if (gh < 0) continue;
        if (size_t(gh) >= heroes.size()) return std::nullopt;
        n += CountWorn(heroes[size_t(gh)], artifact);
    }
    return n;
}

int32_t GoldIncome(const game::TownState& t, bool withSilo) {
    int32_t gold = 500;
    if (Has(t.built, kTownHall)) gold = 1000;
    if (Has(t.built, kCityHall)) gold = 2000;
    if (Has(t.built, kCapitol)) gold = 4000;
    if (withSilo && Has(t.built, kResourceSilo)) gold += uint16_t(kSiloIncome[t.type][6]);
    if (Has(t.builtIncluded, kGrailBuilding)) gold += kGrailGold;
    return gold;
}

std::optional<int32_t> GeneratedGold(const game::HeroState& h, const EconomyContext& ctx) {
    const int8_t level = h.secSkill[13];  // Estates
    // g_estatesGold[level] unchecked: a hacked level reads the exe's data around the table (the window).
    int32_t gold = 0;
    if (level >= 0 && level <= 3)
        gold = kEstatesGold[size_t(level)];
    else if (ctx.levels)
        gold = ctx.levels->estates[level + 128];
    else
        return std::nullopt;
    if (h.id < 0 || size_t(h.id) >= ctx.specialties->size()) return std::nullopt;
    const game::HeroSpecialty& sp = (*ctx.specialties)[size_t(h.id)];
    if (level > 0 && sp.type == 0 && sp.bonusId == 13)
        gold = Ftol((double(float(h.level)) * double(kLevelFactor) + 1.0) * double(float(gold)));
    if (sp.type == 2 && sp.bonusId == 6) gold += 350;
    return gold;
}

std::optional<int32_t> ComputeDailyGold(int32_t player, bool withSilo, const EconomyContext& ctx) {
    if (player < 0 || player >= map::kPlayerCount) return std::nullopt;
    const map::PlayerState& p = (*ctx.players)[size_t(player)];
    int32_t gold = 0;
    for (const map::Mine& m : *ctx.mines)
        if (int8_t(m.owner) == player && m.type == 6) gold += 1000;
    for (const game::TownState& t : *ctx.towns) {
        if (t.owner != player) continue;
        gold += int16_t(GoldIncome(t, withSilo));
        if (t.garrisonHero >= 0) {
            if (size_t(t.garrisonHero) >= ctx.heroes->size()) return std::nullopt;
            const std::optional<int32_t> g = GeneratedGold((*ctx.heroes)[size_t(t.garrisonHero)], ctx);
            if (!g) return std::nullopt;
            gold += *g;
        }
    }
    const std::optional<int32_t> sack = NumOfGivenArtifact(player, 0x73, ctx), bag = NumOfGivenArtifact(player, 0x74, ctx),
                                 purse = NumOfGivenArtifact(player, 0x75, ctx);
    if (!sack || !bag || !purse) return std::nullopt;
    gold += *sack * 1000 + *bag * 750 + *purse * 500;
    for (int i = 0; i < p.heroCount; ++i) {
        const std::optional<int32_t> slot = map::PlayerHeroAt(p.heroes, player, i);  // unchecked: the record's next fields
        if (!slot) return std::nullopt;
        const int32_t id = *slot;
        if (id < 0 || size_t(id) >= ctx.heroes->size()) return std::nullopt;  // −1: NULL
        const std::optional<int32_t> g = GeneratedGold((*ctx.heroes)[size_t(id)], ctx);
        if (!g) return std::nullopt;
        gold += *g;
    }
    if (p.human == 0) {
        if (ctx.difficulty == 0) gold = Ftol(double(gold) * kGoldEasy);
        if (ctx.difficulty == 3) gold = Ftol(double(gold) * kGoldHard);
        if (ctx.difficulty == 4) gold = Ftol(double(gold) * kGoldImpossible);
    }
    if (ctx.handicap[size_t(player)] == 1) return Ftol(double(gold) * kGoldHandicap1);
    if (ctx.handicap[size_t(player)] == 2) return Ftol(double(gold) * kGoldHandicap2);
    return gold;
}

int CalculateProduction(EconomyContext& ctx) {
    std::array<map::PlayerState, map::kPlayerCount>& players = *ctx.players;
    for (int p = 0; p < map::kPlayerCount; ++p)
        if (!ctx.isDead[size_t(p)]) players[size_t(p)].income.fill(0);
    for (const map::Mine& m : *ctx.mines) {
        const int8_t owner = int8_t(m.owner), type = int8_t(m.type);
        if (owner < 0 || type >= 6) continue;
        if (owner >= map::kPlayerCount || type < 0) return map::kNotReproduced;
        players[size_t(owner)].income[size_t(type)] += kMineProduction[size_t(type)];
    }
    std::array<uint8_t, map::kPlayerCount> dragons{};
    for (const game::TownState& t : *ctx.towns) {
        if (t.owner < 0) continue;
        if (t.owner >= map::kPlayerCount || t.type > 8) return map::kNotReproduced;
        map::PlayerState& p = players[size_t(t.owner)];
        if (Has(t.built, kResourceSilo))
            for (int k = 0; k < 7; ++k) p.income[size_t(k)] += kSiloIncome[t.type][size_t(k)];
        int32_t crystal;
        if (t.garrisonHero >= 0) {  // town::getArmy: the garrison hero's army
            if (size_t(t.garrisonHero) >= ctx.heroes->size()) return map::kNotReproduced;
            const game::HeroState& h = (*ctx.heroes)[size_t(t.garrisonHero)];
            crystal = CreatureTotal(h.armyTypes, h.armyCounts, kCrystalDragon);
        } else {
            crystal = CreatureTotal(t.garrisonTypes, t.garrisonCounts, kCrystalDragon);
        }
        if (crystal > 0) dragons[size_t(t.owner)] = 1;
        if (t.type == 1 && ctx.day == 1) {  // Rampart
            if (Has(t.builtIncluded, kTreasury)) p.income[6] += p.resources[6] / 10;
            if (Has(t.builtIncluded, kMysticPond) && uint8_t(t.mysticPondCount) > 0) {
                if (t.mysticPondType < 0 || t.mysticPondType > 6) return map::kNotReproduced;
                p.income[size_t(t.mysticPondType)] += uint8_t(t.mysticPondCount);
            }
        }
    }
    for (int i = 0; i < map::kPlayerCount; ++i) {
        if (ctx.isDead[size_t(i)]) continue;
        map::PlayerState& p = players[size_t(i)];
        std::optional<int32_t> n[8];
        const int32_t arts[7] = {0x8c, 0x71, 0x6f, 0x6e, 0x72, 0x70, 0x6d};
        for (int k = 0; k < 7; ++k) {
            n[k] = NumOfGivenArtifact(i, arts[k], ctx);
            if (!n[k]) return map::kNotReproduced;
        }
        const int32_t all = *n[0] * 5;  // the cornucopia-like artifact counts five times for the rare resources
        p.income[3] += *n[1] + all;
        p.income[1] += *n[2] + all;
        p.income[5] += *n[3] + all;
        p.income[0] += *n[4];
        p.income[2] += *n[5];
        p.income[4] += *n[6] + all;
        const std::optional<int32_t> gold = ComputeDailyGold(i, false, ctx);
        if (!gold) return map::kNotReproduced;
        p.income[6] += *gold;
    }
    for (size_t i = 0; i < ctx.heroes->size(); ++i) {
        const game::HeroState& h = (*ctx.heroes)[i];
        if (uint8_t(h.owner) == 0xFF) continue;
        if (h.owner < 0 || h.owner >= map::kPlayerCount) return map::kNotReproduced;
        if (CreatureTotal(h.armyTypes, h.armyCounts, kCrystalDragon) > 0) dragons[size_t(h.owner)] = 1;
        if (i >= ctx.specialties->size()) return map::kNotReproduced;
        const game::HeroSpecialty& sp = (*ctx.specialties)[i];  // by hero slot, not by the hero's id
        if (sp.type == 2 && sp.bonusId >= 0 && sp.bonusId <= 5) players[size_t(h.owner)].income[size_t(sp.bonusId)] += 1;
    }
    for (int i = 0; i < map::kPlayerCount; ++i)
        if (ctx.day == 1 && dragons[size_t(i)]) players[size_t(i)].income[4] += 3;
    if (ctx.difficulty > 2) {
        // income·7/4 spread over the week: v/7 per day plus one more on the days below the remainder.
        auto share = [&](int32_t t, int offset) {
            int32_t q = t / 7;
            if ((int32_t(ctx.day) + offset) % 7 < t % 7) ++q;
            return q;
        };
        auto sevenQuarters = [](int32_t v) {
            const int32_t s = int32_t(uint32_t(v) * 7u);
            return (s + (s < 0 ? 3 : 0)) >> 2;
        };
        for (int i = 0; i < map::kPlayerCount; ++i) {
            map::PlayerState& p = players[size_t(i)];
            if (p.human != 0 || ctx.isDead[size_t(i)]) continue;
            p.income[0] += share(sevenQuarters(p.income[0]), 6);
            p.income[2] += share(sevenQuarters(p.income[2]), 4);
            for (int k = 0; k < 6; ++k) {
                const int32_t t = int32_t(uint32_t(ctx.difficulty - 2) * uint32_t(p.income[size_t(k)]));
                p.income[size_t(k)] += share(t, 6 - k);
            }
        }
    }
    for (int i = 0; i < map::kPlayerCount; ++i) {
        const int8_t h = ctx.handicap[size_t(i)];
        if (h == 0 || ctx.isDead[size_t(i)]) continue;
        if (h < 0 || h > 2) return map::kNotReproduced;
        for (int k = 0; k < 6; ++k) {
            const double v = double(players[size_t(i)].income[size_t(k)]);
            players[size_t(i)].income[size_t(k)] = Ftol(v - v * kHandicapLoss[size_t(h)]);
        }
    }
    return 0;
}

const std::array<int32_t, 7>* TownSiloIncome(const game::TownState& t) {
    return t.type < kSiloIncome.size() ? &kSiloIncome[t.type] : nullptr;
}

}  // namespace h3::adv
