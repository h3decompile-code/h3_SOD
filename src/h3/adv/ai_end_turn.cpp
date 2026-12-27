#include "h3/adv/ai_end_turn.h"
#include "h3/game/town_past.h"
#include "h3/map/game_memory.h"
#include "h3/map/player_record.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "h3/adv/ai_ids.h"
#include "h3/adv/ai_value.h"
#include "h3/adv/economy.h"
#include "h3/adv/ownership.h"
#include "h3/game/town_build.h"
#include "h3/mod/options.h"

namespace h3::adv {

namespace {

using game::BuildingBit;
using game::TownState;
using map::kNotReproduced;

using B = content::BuildingId;

constexpr int kRampart = Raw(content::TownType::Rampart), kTower = Raw(content::TownType::Tower),
              kNecropolis = Raw(content::TownType::Necropolis), kStronghold = Raw(content::TownType::Stronghold),
              kFortress = Raw(content::TownType::Fortress);
constexpr int kNecromancerClass = Raw(content::HeroClass::Necromancer);
constexpr int kGold = Raw(content::Resource::Gold);
// town::built bits (BuildingId).
constexpr int kFort = Raw(B::Fort), kCitadel = Raw(B::Citadel), kCastle = Raw(B::Castle);
// kTownHall, kCityHall, kCapitol, kResourceSilo and kGrailBuilding come from economy.h.
constexpr int kVillageHall = Raw(B::VillageHall), kMarketplace = Raw(B::Marketplace);
constexpr int kHorde1 = Raw(B::Horde1), kHorde1Upgraded = Raw(B::Horde1Upgraded), kHorde2 = Raw(B::Horde2),
              kHorde2Upgraded = Raw(B::Horde2Upgraded);
constexpr int kDwelling1 = Raw(B::Dwelling1), kDwelling7 = Raw(B::Dwelling7);
constexpr int kDwelling1Upgraded = Raw(B::Dwelling1Upgraded), kDwelling7Upgraded = Raw(B::Dwelling7Upgraded);
constexpr int kRampartMysticPond = Raw(B::RampartMysticPond), kRampartDwarvenTreasury = Raw(B::RampartDwarvenTreasury);
constexpr int kTowerLookoutTower = Raw(B::TowerLookoutTower);
constexpr int kStrongholdEscapeTunnel = Raw(B::StrongholdEscapeTunnel);
constexpr int kNecropolisVeilOfDarkness = Raw(B::NecropolisVeilOfDarkness);
constexpr int kNecropolisNecromancyAmplifier = Raw(B::NecropolisNecromancyAmplifier);
constexpr int kFortressGlyphsOfFear = Raw(B::FortressGlyphsOfFear), kFortressBloodObelisk = Raw(B::FortressBloodObelisk);
constexpr int kLastTownCreature = kAiTownCreatureLevels - 1;  // g_dwellingType's last row (7..13 upgraded)
constexpr int32_t kVictoryUpgradeTown = 3, kVictoryBonus = 5000000;

int32_t Ftol(double v) { return int32_t(int64_t(std::trunc(v))); }
int Fail(AiTurnContext& c, const char* step) {
    c.failedStep = step;
    return kNotReproduced;
}
int32_t Mul(int32_t a, int32_t b) { return int32_t(uint32_t(a) * uint32_t(b)); }
int32_t Add(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }

const TownState* ListTown(const map::NewMapGame& g, int8_t index) {
    if (index < 0 || size_t(index) >= g.towns.size()) return nullptr;
    return &g.towns[size_t(index)];
}

// The town's creature of a dwelling level 0..13 (g_dwellingType). nullptr: a town type or creature past the tables.
const game::CreatureInfo* DwellingCreature(const TownState& t, int level, const std::vector<game::CreatureInfo>& cr) {
    if (level < 0 || level > kLastTownCreature) return nullptr;
    // The signed type byte: 9..127 read g_dwellingType's .data after the 9 rows (TH-Q1); a creature past the table is
    // not modelled here (refused).
    const std::optional<int32_t> c = game::TownCreatureAt(int8_t(t.type), level);
    if (!c || *c < 0 || size_t(*c) >= cr.size()) return nullptr;
    return &cr[size_t(*c)];
}

// sumPlayerDwellings(player): growth · AI value over the player's towns' 14 dwellings (wrapping).
std::optional<int32_t> SumPlayerDwellings(const map::NewMapGame& g, int32_t player, const AiPlayerWorld& w) {
    if (player < 0 || player >= map::kPlayerCount) return std::nullopt;
    const map::PlayerTowns& pt = g.playerTowns[size_t(player)];
    int32_t value = 0;
    for (int i = 0; i < pt.count; ++i) {
        // townIds[i] unchecked: a hacked count reads the record's next fields (map::PlayerTownAt).
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, player, i);
        if (!slot) return std::nullopt;
        const TownState* t = ListTown(g, *slot);
        if (!t) return std::nullopt;
        for (int d = 0; d < kAiTownCreatureLevels; ++d) {
            const std::optional<int16_t> growth = GrowthRate(*t, d, *w.growth);
            if (!growth) return std::nullopt;
            if (*growth <= 0) continue;
            const game::CreatureInfo* cr = DwellingCreature(*t, d, *w.creatures);
            if (!cr) return std::nullopt;
            value = Add(value, Mul(cr->aiValue, *growth));
        }
    }
    return value;
}

struct Purchase {
    AiTurnContext& c;
    int32_t player;
    map::NewMapGame& g;
    const AiPlayerWorld& w;
    const std::vector<game::CreatureInfo>& creatures;

    bool Threatened(const TownState& t) const { return t.unk03 != 0; }
    const game::CreatureInfo* Creature(int32_t type) const {
        if (type < 0 || size_t(type) >= creatures.size()) return nullptr;
        return &creatures[size_t(type)];
    }
    // town::getCastleGrowthBonus(creature).
    static int32_t CastleGrowthBonus(const TownState& t, const game::CreatureInfo& cr) {
        // Inlined here: town::getCastleGrowthBonus GOG 0x5bf570 (a copy over the AI's town: the castle's full growth,
        // the citadel's half).
        if (t.built & BuildingBit(kCastle)) return cr.grow;
        if (t.built & BuildingBit(kCitadel)) return cr.grow / 2;
        return 0;
    }
    // town::getHordeEffect(b) (game::TownHordeEffect): {creature, bonus} of horde slot k (18, 19, 24, 25), or none.
    bool HordeEffect(const TownState& t, int b, int32_t& creature, int16_t& bonus) const {
        const int32_t k = game::TownHordeEffect(b, *w.townConstants);
        if (k < 0 || t.type >= game::kTownTypeCount) return false;
        int16_t dwelling;
        game::HordeEffect(*w.townConstants, t.type, k, creature, bonus, dwelling);
        return true;
    }
    static void AddCost(int32_t extra[kAiResourceCount], const game::CreatureInfo& cr, int32_t times) {
        for (int i = 0; i < kAiResourceCount; ++i) extra[i] = Add(extra[i], Mul(cr.cost[i], times));
    }
    bool UpgradeVictoryHere(const TownState& t) const {
        const map::MapHeader& h = g.map.header;
        return h.U8(0x30) == kVictoryUpgradeTown && h.I32(0x48) == t.x && h.I32(0x4c) == t.y && h.I32(0x50) == t.z;
    }

    // valueOfCastleUpgrade GOG 0x42b670 (town, extraCost).
    std::optional<int32_t> CastleUpgrade(const TownState& t, int32_t extra[kAiResourceCount]) const {
        int32_t value = 0;
        if (UpgradeVictoryHere(t) && !(t.builtIncluded & BuildingBit(kFort + int8_t(g.map.header.U8(0x55)))))
            value = kVictoryBonus;
        if (g.date.day >= 5)
            for (int d = 0; d < kAiTownCreatureLevels; ++d) {
                const std::optional<int16_t> growth = GrowthRate(t, d, *w.growth);
                if (!growth) return std::nullopt;
                if (*growth <= 0) continue;
                const game::CreatureInfo* cr = DwellingCreature(t, d, creatures);
                if (!cr) return std::nullopt;
                AddCost(extra, *cr, 1);
                value = Add(value, cr->aiValue);
            }
        return value;
    }
    // valueOfHall GOG 0x42b8b0 (town, building).
    int32_t Hall(const TownState& t, int b) const {
        if (t.unk03 > 0) return -1;
        int32_t value = 0;
        if (UpgradeVictoryHere(t) && b >= int8_t(g.map.header.U8(0x54)) + kTownHall) value = kVictoryBonus;
        const double gold = g.players[size_t(t.owner)].aiResourceValue[kGold];
        switch (b) {
        case kVillageHall:
        case kTownHall: return Ftol(gold * 3500.0 + double(value));
        case kCityHall: return Ftol(gold * 7000.0 + double(value));
        case kCapitol: return Ftol(gold * 14000.0 + double(value));
        default: return value;
        }
    }
    // valueOfBuilding(town, b, prohibited, extraCost).
    std::optional<int32_t> Value(const TownState& t, int b, const ProhibitedCreatures& prohibited,
                                 int32_t extra[kAiResourceCount]) const {
        const map::PlayerState& p = g.players[size_t(t.owner)];
        switch (b) {
        case kCitadel:
        case kCastle: return CastleUpgrade(t, extra);
        case kVillageHall:
        case kTownHall:
        case kCityHall:
        case kCapitol: return Hall(t, b);
        case kResourceSilo: {  // valueOfSilo: 7 · aiResourceCost(player, the silo's income)
            if (Threatened(t)) return -1;
            // getSiloIncome of the signed type byte: 9..127 the .data after the rows (TH-Q1).
            const std::optional<std::array<int32_t, 7>> silo = SiloIncomeRow(int8_t(t.type));
            if (!silo) return std::nullopt;
            AiPlayer ap;
            ap.resourceValue = p.aiResourceValue;
            return Mul(AiResourceCost(ap, silo->data()), 7);
        }
        case kHorde1:
        case kHorde2: {  // valueOfHorde
            // Inlined here: valueOfHorde GOG 0x42b790
            if (Threatened(t)) return -1;
            int32_t creature = -1;
            int16_t bonus = 0;
            if (!HordeEffect(t, b, creature, bonus)) return std::nullopt;  // NULL
            if (creature < 0 || size_t(creature) >= prohibited.size()) return std::nullopt;
            if (prohibited[size_t(creature)]) return -1;
            const game::CreatureInfo* cr = Creature(creature);
            if (!cr) return std::nullopt;
            AddCost(extra, *cr, bonus);
            return Mul(cr->aiValue, bonus);
        }
        case kHorde1Upgraded:
        case kHorde2Upgraded: {  // valueOfHordeUpgrade
            // Inlined here: valueOfHordeUpgrade GOG 0x42b800
            if (Threatened(t)) return -1;
            int32_t creature = -1;
            int16_t bonus = 0;
            if (!HordeEffect(t, b, creature, bonus)) return -1;
            if (t.built & BuildingBit(b - 1)) return -1;
            if (creature < 0 || size_t(creature) >= prohibited.size()) return std::nullopt;
            if (prohibited[size_t(creature)]) return -1;
            const game::CreatureInfo* cr = Creature(creature);
            if (!cr) return std::nullopt;
            AddCost(extra, *cr, bonus);
            return Mul(cr->aiValue, bonus);
        }
        default: break;
        }
        if (b >= kDwelling1 && b <= kDwelling7) {  // valueOfDwelling(town, b − 30)
            // Inlined here: valueOfDwelling GOG 0x42b520
            if (Threatened(t)) return -1;
            const int level = b - kDwelling1;
            const game::CreatureInfo* cr = DwellingCreature(t, level, creatures);
            if (!cr) return std::nullopt;
            if (prohibited[size_t(game::kTownCreatures[t.type][level])]) return -1;
            int32_t growth = cr->grow;
            if (g.date.day >= 5) growth = Add(CastleGrowthBonus(t, *cr), Mul(growth, 2));
            AddCost(extra, *cr, growth);
            return Mul(cr->aiValue, growth);
        }
        if (b >= kDwelling1Upgraded && b <= kDwelling7Upgraded) {  // valueOfDwellingUpgrade(town, b − 30)
            // Inlined here: valueOfDwellingUpgrade GOG 0x42b5b0
            if (Threatened(t)) return -1;
            const int base = b - kDwelling1Upgraded;
            const game::CreatureInfo* low = DwellingCreature(t, base, creatures);
            const game::CreatureInfo* up = DwellingCreature(t, base + kAiDwellingLevels, creatures);
            if (!low || !up) return std::nullopt;
            int32_t amount = t.recruits[base];
            if (g.date.day >= 5) {
                const std::optional<int16_t> growth = GrowthRate(t, base, *w.growth);
                if (!growth) return std::nullopt;
                amount = Add(amount, *growth);
            }
            for (int i = 0; i < kAiResourceCount; ++i)
                extra[i] = Add(extra[i], Mul(int32_t(uint32_t(up->cost[i]) - uint32_t(low->cost[i])), amount));
            return Mul(int32_t(uint32_t(up->aiValue) - uint32_t(low->aiValue)), amount);
        }
        switch (t.type) {
        case kRampart:
            if (b == kRampartDwarvenTreasury) {
                if (g.date.day == 7) return Ftol(double(p.resources[kGold]) * p.aiResourceValue[kGold] / 10.0);
            } else if (b == kRampartMysticPond) {
                return Mul(p.aiAverageResourceValue, 2);
            }
            break;
        case kTower:
            if (b == kTowerLookoutTower) return 100;
            break;
        case kStronghold:
            if (b == kStrongholdEscapeTunnel && Threatened(t) && t.garrisonHero >= 0) return 5000;
            break;
        case kNecropolis:
            if (b == kNecropolisNecromancyAmplifier) {
                int32_t value = 0;
                for (int k = 0; k < p.heroCount; ++k) {
                    // heroes[k] unchecked: a hacked count reads the record's next fields (map::PlayerHeroAt).
                    const std::optional<int32_t> slot = map::PlayerHeroAt(p.heroes, t.owner, k);
                    if (!slot) return std::nullopt;
                    // ADV-F11a: an id past the 156 records reads the game's tail (heroClass +0x30); -1 is NULL.
                    const std::optional<int32_t> cls = map::HeroRecordI32(g, *slot, 0x30);
                    if (!cls) return std::nullopt;
                    if (*cls == kNecromancerClass || mod::AiCheatsDeathKnight(*cls)) value = Add(value, 1000);
                }
                return value;
            }
            if (b == kNecropolisVeilOfDarkness) return 10;
            break;
        case kFortress:
            if ((b == kFortressGlyphsOfFear || b == kFortressBloodObelisk) && Threatened(t)) {
                // town::getArmy().getAIValue() / 20.
                int32_t value = 0;
                const int32_t* types = t.garrisonTypes;
                const int32_t* counts = t.garrisonCounts;
                // town::getArmy GOG 0x5c1460: `m_garrisonHeroId < 0` takes the garrison, so a hacked id <= -2 too
                // (AI-F06); an id past the heroes reads past the array (not reproduced).
                if (t.garrisonHero >= 0) {
                    if (size_t(t.garrisonHero) >= g.heroes.size()) return std::nullopt;
                    types = g.heroes[size_t(t.garrisonHero)].armyTypes;
                    counts = g.heroes[size_t(t.garrisonHero)].armyCounts;
                }
                for (int i = 0; i < kAiArmySlots; ++i) {
                    if (types[i] == -1) continue;
                    const game::CreatureInfo* cr = Creature(types[i]);
                    if (!cr) return std::nullopt;
                    value = Add(value, Mul(cr->aiValue, counts[i]));
                }
                return mod::QcOverflowArmyValue(value) / 20;  // a real call of getAIValue (SoD_SP's QCoverflow)
            }
            break;
        default:
            break;
        }
        return 0;
    }

    // getTotalValue(basicValue, cost): -1 when a resource short with no income cannot be traded for; else
    // basicValue · 1000 / the AI's value of the cost (each step truncated).
    std::optional<int32_t> TotalValue(int32_t basic, const int32_t cost[kAiResourceCount]) {
        AiPlayerState& ai = (*c.ai)[size_t(player)];
        const map::PlayerState& p = g.players[size_t(player)];
        bool tradeNeeded = false;
        for (int i = 0; i < kAiResourceCount; ++i)
            if (cost[i] > p.resources[size_t(i)] && p.income[size_t(i)] == 0) tradeNeeded = true;
        if (tradeNeeded) {
            const int v = CanTradeFor(c, player, cost);
            if (v < 0) return std::nullopt;
            if (v == 0) return -1;
        }
        int32_t total = 0;
        for (int i = 0; i < kAiResourceCount; ++i) total = Ftol(double(cost[i]) * ai.resourceValue[size_t(i)] + double(total));
        if (total == 0) return std::nullopt;  // a division by zero
        return Mul(basic, 1000) / total;
    }
};

}  // namespace

std::optional<ProhibitedCreatures> FillProhibited(const map::NewMapGame& g, int32_t player, int32_t localPlayer,
                                                  const AiPlayerWorld& w) {
    // Inlined here: game::isHuman GOG 0x4ce940 (PlayerState::human)
    // Inlined here: getMonsterCost GOG 0x54e7c0 (the creature's cost row)
    if (player < 0 || player >= map::kPlayerCount) return std::nullopt;
    const map::PlayerState& p = g.players[size_t(player)];
    const std::vector<game::CreatureInfo>& creatures = *w.creatures;
    int32_t income[kAiResourceCount];
    for (int i = 0; i < kAiResourceCount; ++i) income[i] = Mul(p.income[size_t(i)], 7);
    const map::PlayerTowns& pt = g.playerTowns[size_t(player)];
    for (int i = 0; i < pt.count; ++i) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, player, i);
        if (!slot) return std::nullopt;
        const TownState* t = ListTown(g, *slot);
        if (!t) return std::nullopt;
        for (int d = 0; d < kAiTownCreatureLevels; ++d) {
            const std::optional<int16_t> growth = GrowthRate(*t, d, *w.growth);
            if (!growth) return std::nullopt;
            if (*growth <= 0) continue;
            const game::CreatureInfo* cr = DwellingCreature(*t, d, creatures);
            if (!cr) return std::nullopt;
            for (int r = 0; r < kAiResourceCount; ++r) income[r] = int32_t(uint32_t(income[r]) - uint32_t(Mul(cr->cost[r], *growth)));
        }
    }
    const bool easy = g.difficulty == 0 && !IsHumanAlly(g, localPlayer);
    int32_t humanStrength = 0, localGrowth = 0;
    if (easy) {
        for (int q = 0; q < map::kPlayerCount; ++q) {
            if (g.isDead[size_t(q)] || !g.players[size_t(q)].human) continue;
            const std::optional<int32_t> s = SumPlayerDwellings(g, q, w);
            if (!s) return std::nullopt;
            if (*s > humanStrength) humanStrength = *s;
        }
        const std::optional<int32_t> s = SumPlayerDwellings(g, localPlayer, w);
        if (!s) return std::nullopt;
        localGrowth = *s;
    }
    ProhibitedCreatures prohibited{};
    if (creatures.size() < prohibited.size()) return std::nullopt;
    for (size_t k = 0; k < prohibited.size(); ++k) {
        const game::CreatureInfo& cr = creatures[k];
        bool no = false;
        for (int r = 0; r < 6; ++r)
            if (cr.cost[r] > 0 && income[r] <= 0) no = true;
        if (easy) {
            if (cr.level == 6) no = true;
            if (Add(Mul(cr.grow, cr.aiValue), localGrowth) > humanStrength) no = true;
        }
        prohibited[k] = no;
    }
    return prohibited;
}

int PurchaseBuilding(AiTurnContext& c, int32_t player, const ProhibitedCreatures& prohibited) {
    // Inlined here: armyGroup::getAIValue GOG 0x44ac80 (the town army's AI value of the value-of-building switch)
    // Inlined here: town::getSiloIncome GOG 0x5c1280 (kSiloIncome by town type)
    // Inlined here: town::getArmy GOG 0x5c1460 (the garrison hero's army, else the town's)
    if (player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    map::NewMapGame& g = *c.world.game;
    Purchase e{c, player, g, c.world, *c.world.creatures};
    const game::TownConstants& tc = *c.world.townConstants;
    int32_t bestValue = 0;
    int32_t bestTown = -1, bestBuilding = game::kBuildingCount;
    const map::PlayerTowns& pt = g.playerTowns[size_t(player)];
    for (int16_t ti = 0; ti < pt.count; ++ti) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, player, ti);
        if (!slot) return kNotReproduced;
        const TownState* tp = ListTown(g, *slot);
        if (!tp) return kNotReproduced;
        const TownState& t = *tp;
        const std::optional<uint64_t> buildMask = BuildableMask(t, g, tc);
        if (!buildMask) return kNotReproduced;
        const int32_t number = int8_t(t.number);
        if (number < 0 || size_t(number) >= g.towns.size()) return kNotReproduced;
        if (g.towns[size_t(number)].builtThisTurn) continue;  // game::townAlreadyBuiltOn
        int32_t extra[game::kBuildingCount][kAiResourceCount] = {};
        int32_t basic[game::kBuildingCount];
        for (int b = 0; b < game::kBuildingCount; ++b) {
            if (!game::IsLegalBuilding(t, b) || (t.builtIncluded & BuildingBit(b)) || b == kGrailBuilding) {
                basic[b] = -1;
                continue;
            }
            const std::optional<int32_t> v = e.Value(t, b, prohibited, extra[b]);
            if (!v) return Fail(c, "valueOfBuilding");
            basic[b] = *v;
        }
        int32_t full[game::kBuildingCount] = {};
        for (int b = 0; b < game::kBuildingCount; ++b) {
            if (basic[b] <= 0) continue;
            // getRequirements: the chain of unbuilt buildings b needs (0 when one is not legal here).
            if (t.type >= game::kTownTypeCount) return kNotReproduced;
            uint64_t requirements = BuildingBit(b), seen = 0;
            bool legal = true;
            for (int k = b; k < game::kBuildingCount;) {
                if (requirements & BuildingBit(k)) {
                    if (!game::IsLegalBuilding(t, k)) {
                        legal = false;
                        break;
                    }
                    seen |= BuildingBit(k);
                    requirements = (requirements | tc.requirements[t.type][k]) & ~t.builtIncluded & ~seen;
                    k = 0;
                } else {
                    ++k;
                }
            }
            if (!legal || seen == 0) continue;
            // getFullCost.
            for (int k = 0; k < game::kBuildingCount; ++k) {
                if (!(seen & BuildingBit(k))) continue;
                const std::optional<game::ResourceCost> cost = game::BuildCost(t, k, *c.world.costs, &tc);
                if (!cost) return kNotReproduced;
                for (int i = 0; i < kAiResourceCount; ++i) extra[b][i] = Add(extra[b][i], cost->r[i]);
            }
            const std::optional<int32_t> total = e.TotalValue(basic[b], extra[b]);
            if (!total) return Fail(c, "getTotalValue");
            if (*total < 0) continue;
            for (int k = 0; k < game::kBuildingCount; ++k)  // markValues
                if (seen & BuildingBit(k)) full[k] = Add(full[k], *total);
        }
        for (int b = 0; b < game::kBuildingCount; ++b)
            if ((*buildMask & BuildingBit(b)) && full[b] > bestValue) {
                bestValue = full[b];
                bestTown = int32_t(&t - g.towns.data());
                bestBuilding = b;
            }
    }
    if (bestTown < 0) return 0;
    TownState& best = g.towns[size_t(bestTown)];
    const std::optional<game::ResourceCost> cost = game::BuildCost(best, bestBuilding, *c.world.costs, &tc);
    if (!cost) return kNotReproduced;
    if (TradeResources(c, player, cost->r, 1) != 0) return Fail(c, "tradeResources");
    const int32_t number = int8_t(best.number);
    if (number < 0 || size_t(number) >= g.towns.size()) return kNotReproduced;
    if (g.towns[size_t(number)].builtThisTurn) return 0;
    if (bestBuilding >= kVillageHall && bestBuilding <= kResourceSilo) {
        const std::optional<bool> buy = CanBuy(best, bestBuilding, c.localPlayer, g, *c.buy);
        if (!buy) return kNotReproduced;
        if (!*buy) return 0;
    } else {
        const AiPlayerState& ai = (*c.ai)[size_t(player)];
        const map::PlayerState& p = g.players[size_t(player)];
        for (int i = 0; i < kAiResourceCount; ++i)
            if (Add(ai.reservedFunds[size_t(i)], cost->r[i]) > p.resources[size_t(i)]) return 0;
    }
    bool bought = false;
    if (BuyBuilding(g, bestTown, bestBuilding, *c.buy, bought) != 0) return Fail(c, "buyBuilding");
    if (!bought) return 0;
    if (!CalculateDemand((*c.ai)[size_t(player)], c.world)) return Fail(c, "calculateDemand");
    return 1;
}

int MakeGift(AiTurnContext& c, int32_t player, int32_t recipient) {
    // host: c.isLocalHuman - playerData::isLocalHuman GOG 0x4bad80
    // Inlined here: playerData::isHuman GOG 0x4bada0 (to.human)
    // host: c.giftDialog - formatString GOG 0x50c600 (the gift windows' texts)
    // host: c.transmit - transmitRemoteData GOG 0x5545f0
    // host: c.turnTimerOn - CTurnDuration::isOn GOG 0x557a80
    if (player < 0 || player >= map::kPlayerCount || recipient < 0 || recipient >= map::kPlayerCount)
        return kNotReproduced;
    map::NewMapGame& g = *c.world.game;
    AiPlayerState& ai = (*c.ai)[size_t(player)];
    map::PlayerState& p = g.players[size_t(player)];
    map::PlayerState& to = g.players[size_t(recipient)];
    int32_t surplus[kAiResourceCount];
    for (size_t r = 0; r < size_t(kAiResourceCount); ++r) {
        surplus[r] = int32_t(uint32_t(ai.resourceSupply[r]) - uint32_t(ai.resourceDemand[r]));
        if (surplus[r] <= 0) continue;
        surplus[r] = std::min(surplus[r], int32_t(uint32_t(p.resources[r]) - uint32_t(to.resources[r])) / 2);
        surplus[r] = std::min(surplus[r], r == kGold ? p.resources[r] - 10000 : p.resources[r] - 20);
        surplus[r] = int32_t(uint32_t(surplus[r]) - uint32_t(ai.reservedFunds[r]));
        if (surplus[r] < (r == kGold ? 1000 : 5)) surplus[r] = 0;
        if (surplus[r] < Mul(to.resources[r], 5)) surplus[r] = 0;
        surplus[r] = std::max(surplus[r], 0);
    }
    bool any = false;
    for (const int32_t s : surplus) any |= s > 0;
    if (!any) return 0;
    if (!to.human) {
        AiPlayerState& other = (*c.ai)[size_t(recipient)];
        if (!CalculateDemand(other, c.world)) return Fail(c, "the recipient's calculateDemand");
        for (size_t r = 0; r < size_t(kAiResourceCount); ++r) {
            surplus[r] = std::min(surplus[r], int32_t(uint32_t(other.resourceDemand[r]) - uint32_t(other.resourceSupply[r])));
            if (surplus[r] > 0) {
                to.resources[r] += surplus[r];
                p.resources[r] -= surplus[r];
            }
        }
        return 0;
    }
    std::vector<std::pair<int32_t, int32_t>> given;
    for (size_t r = 0; r < size_t(kAiResourceCount); ++r)
        if (surplus[r] > 0) {
            to.resources[r] += surplus[r];
            p.resources[r] -= surplus[r];
            given.push_back({int32_t(r), surplus[r]});
        }
    const bool local = !c.isLocalHuman || c.isLocalHuman(recipient);
    if (!local) {
        // A remote human (g_remoteOn): a message per resource given, then per resource the giver is short of.
        if (!c.remoteOn || !c.transmit) return 0;
        constexpr int32_t kRsGift = 1074, kRsGiftRequest = 1075;
        constexpr uint32_t kGiftSize = 0x20, kRequestSize = 0x1c;
        auto message = [&](int32_t type, uint32_t size, int32_t resource, int32_t amount) {
            std::vector<uint8_t> m(size, 0);
            const int32_t fields[] = {-1, 0, type, int32_t(size), 0, c.localPlayer, resource, amount};
            std::memcpy(m.data(), fields, size);
            c.transmit(m, recipient);
        };
        for (const auto& [resource, amount] : given) message(kRsGift, kGiftSize, resource, amount);
        for (size_t r = 0; r < size_t(kAiResourceCount); ++r)
            if (surplus[r] < 0) message(kRsGiftRequest, kRequestSize, int32_t(r), 0);
        return 0;
    }
    // The windows of a local human recipient: the gift, then what the giver is short of (a negative surplus; the
    // window times out after 15 s while the turn timer is on).
    if (c.giftDialog) {
        c.giftDialog(recipient, ai.team, given, false, 0);
        std::vector<std::pair<int32_t, int32_t>> requested;
        for (size_t r = 0; r < size_t(kAiResourceCount); ++r)
            if (surplus[r] < 0) requested.push_back({int32_t(r), 0});
        // The request closes by itself after 15 s under the turn timer (GOG 0x429751: isOn, then 0x3a98).
        constexpr int32_t kRequestTimeout = 15000;
        const int32_t timeout = c.turnTimerOn && c.turnTimerOn() ? kRequestTimeout : 0;
        if (!requested.empty()) c.giftDialog(recipient, ai.team, requested, true, timeout);
    }
    return 0;
}

int AiEndTurn(map::NewMapGame& g, int32_t player, EndTurnWorld& w) {
    // Inlined here: playerData::isHuman GOG 0x4bada0 (PlayerState::human)
    // host: c.resourceWarning - formatString GOG 0x50c600 (the negative resources' warning)
    if (player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    AiTurnContext& c = *w.turn;
    EconomyContext ec = EconomyOf(g, w.tables->specialties, c.buy && c.buy->level ? c.buy->level->constants : nullptr);
    if (CalculateProduction(ec) != 0) return Fail(c, "calculateProduction");
    AiPlayerState& ai = (*c.ai)[size_t(player)];
    for (size_t r = 0; r < size_t(kAiResourceCount); ++r) {
        ai.reservedFunds[r] = int32_t(uint32_t(ai.reservedFunds[r]) - uint32_t(g.players[size_t(player)].income[r]));
        if (ai.reservedFunds[r] < 0) ai.reservedFunds[r] = 0;
    }
    w.checks->clearMarks = false;
    w.checks->markTown = [&](int32_t town) { return GarrisonPurchase(g, player, town, *w.tables, *w.creatures); };
    if (CheckTowns(g, player, *w.checks) != 0) return Fail(c, "the garrison purchaser");
    w.checks->clearMarks = true;
    w.checks->markTown = [&](int32_t town) {
        ++g.towns[size_t(town)].unk03;
        return 0;
    };
    if (CheckTowns(g, player, *w.checks) != 0) return Fail(c, "the threat checker");
    if (PurchaseBuildings(c, player) != 0) return kNotReproduced;
    if (!w.hire || HireHeroes(g, player, *w.hire) < 0) return Fail(c, "hireHeroes");
    if (!CalculateDemand(ai, c.world)) return Fail(c, "calculateDemand");
    const map::PlayerTowns& pt = g.playerTowns[size_t(player)];
    const map::MapHeader& h = g.map.header;
    auto ally = [&](int32_t q) {
        return !g.isDead[size_t(q)] && q != player && int8_t(h.U8(0x0d + size_t(q))) == int8_t(h.U8(0x0d + size_t(player)));
    };
    for (int16_t i = 0; i < pt.count; ++i) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, player, i);
        if (!slot) return kNotReproduced;
        const TownState* t = ListTown(g, *slot);
        if (!t) return Fail(c, "a town -1");
        if (!(t->builtIncluded & BuildingBit(kMarketplace))) continue;
        for (int32_t q = 0; q < map::kPlayerCount; ++q)
            if (ally(q) && !g.players[size_t(q)].human && MakeGift(c, player, q) != 0) return kNotReproduced;
        for (int32_t q = 0; q < map::kPlayerCount; ++q)
            if (ally(q) && g.players[size_t(q)].human && MakeGift(c, player, q) != 0) return kNotReproduced;
        break;
    }
    // The warning of the resources below 0 (the original's normalDialog; AiTurnContext::resourceWarning).
    std::vector<std::pair<int32_t, int32_t>> negative;
    for (int32_t r = 0; r < kAiResourceCount; ++r)
        if (g.players[size_t(player)].resources[size_t(r)] < 0)
            negative.emplace_back(r, g.players[size_t(player)].resources[size_t(r)]);
    if (!negative.empty() && c.resourceWarning) c.resourceWarning(negative);
    return 0;
}

int PurchaseBuildings(AiTurnContext& c, int32_t player) {
    const std::optional<ProhibitedCreatures> prohibited = FillProhibited(*c.world.game, player, c.localPlayer, c.world);
    if (!prohibited) return kNotReproduced;
    for (int round = 0;; ++round) {
        if (round > 1000) return kNotReproduced;
        const int r = PurchaseBuilding(c, player, *prohibited);
        if (r < 0) return kNotReproduced;
        if (r == 0) return 0;
    }
}

}  // namespace h3::adv
