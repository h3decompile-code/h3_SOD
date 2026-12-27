#include "h3/adv/ai_player.h"
#include "h3/map/player_record.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "h3/adv/ai_event.h"
#include "h3/adv/ai_ids.h"
#include "h3/adv/pathfinder.h"
#include "h3/combat/ai_order.h"
#include "h3/game/town_build.h"

namespace h3::adv {

const std::array<float, 11> kTradingPostEfficiency = {0.0f,  0.1f, 0.15f, 0.2f,  0.25f, 0.3f,
                                                      0.35f, 0.4f, 0.45f, 0.5f,  0.5f};
const std::array<int32_t, kAiResourceCount> kMarketValues = {250, 500, 250, 500, 500, 500, 1};

namespace {

using game::BuildingBit;
using game::TownState;
using map::kNotReproduced;

using B = content::BuildingId;

constexpr int32_t kEyeOfTheMagi = Raw(content::ObjectType::EyeOfMagi);
constexpr int kShipyard = Raw(B::Shipyard), kCapitol = Raw(B::Capitol), kBlacksmith = Raw(B::Blacksmith),
              kDwelling3 = Raw(B::Dwelling3), kMarketplace = Raw(B::Marketplace);
constexpr int32_t kCastleTown = Raw(content::TownType::Castle);
constexpr int32_t kWood = Raw(content::Resource::Wood);
constexpr uint8_t kNoBoatPosition = 0xff;  // town +0x08 boatX: the town has no shipyard dock
constexpr double kOne = 1.0;  // 0x63ac50

int32_t Ftol(double v) { return int32_t(int64_t(std::trunc(v))); }

// type_creature_value (12 bytes).
struct CreatureValue {
    int32_t type = 0;
    int32_t value = 0;
    int16_t amount = 0;
};

// The town of a player's list entry (game::getTown; -1 is NULL).
const TownState* ListTown(const map::NewMapGame& g, int8_t index) {
    if (index < 0 || size_t(index) >= g.towns.size()) return nullptr;
    return &g.towns[size_t(index)];
}

}  // namespace

std::optional<uint64_t> BuildableMask(const TownState& t, const map::NewMapGame& g, const game::TownConstants& c) {
    const int type = int8_t(t.type);
    if (type < 0 || type >= game::kTownTypeCount) return std::nullopt;
    const uint64_t active = t.builtIncluded;
    uint64_t mask = 0;
    for (int b = 0; b < game::kBuildingCount; ++b) {
        uint64_t requirements = c.requirements[type][b];
        if (g.tutorial && b == kDwelling3 && type == kCastleTown) requirements &= ~BuildingBit(kBlacksmith);
        if (!(active & BuildingBit(b)) && (active & requirements) == requirements) mask |= BuildingBit(b);
    }
    mask &= t.buildable;
    if (t.boatX == kNoBoatPosition) mask &= ~BuildingBit(kShipyard);
    const int owner = t.owner;
    if (owner < 0 || owner >= map::kPlayerCount) return std::nullopt;
    const map::PlayerTowns& pt = g.playerTowns[size_t(owner)];
    // Inlined here: playerData::hasCapitol GOG 0x4b9f40 (the loop below)
    for (int i = 0; i < pt.count; ++i) {  // playerData::hasCapitol
        // townIds[i] unchecked: a hacked count reads the record's next fields (map::PlayerTownAt).
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, owner, i);
        if (!slot) return std::nullopt;
        const TownState* town = ListTown(g, *slot);
        if (!town) return std::nullopt;
        if (town->built & BuildingBit(kCapitol)) {
            mask &= ~BuildingBit(kCapitol);
            break;
        }
    }
    return mask;
}

bool CalculateReserve(AiPlayerState& ai, const AiPlayerWorld& w) {
    // Inlined here: getMonsterCost GOG 0x54e7c0 (the creature's cost row)
    const map::NewMapGame& g = *w.game;
    if (ai.team < 0 || ai.team >= map::kPlayerCount) return false;
    const map::PlayerTowns& pt = g.playerTowns[size_t(ai.team)];
    const std::vector<game::CreatureInfo>& creatures = *w.creatures;
    // townIds[ti] unchecked (map::PlayerTownAt); the loop changes the reserve: an unknown slot is refused first.
    if (!map::PlayerTownsReadable(ai.team, pt.count)) return false;
    ai.reservedFunds.fill(0);
    std::vector<CreatureValue> list;
    for (int16_t ti = 0; ti < pt.count; ++ti) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, ai.team, ti);
        if (!slot) return false;
        const TownState* t = ListTown(g, *slot);
        if (!t || t->type >= game::kTownTypeCount) return false;
        list.clear();
        for (int d = 0; d < 14; ++d) {
            if (t->recruits[d] <= 0) continue;
            CreatureValue cv;
            cv.type = game::kTownCreatures[t->type][d];
            if (cv.type < 0 || size_t(cv.type) >= creatures.size()) return false;
            cv.amount = t->recruits[d];
            cv.value = int16_t(uint16_t(cv.amount) * uint16_t(creatures[size_t(cv.type)].aiValue));
            list.push_back(cv);
        }
        combat::Vc6Sort(list, [](const CreatureValue& a, const CreatureValue& b) { return a.value < b.value; });
        std::array<int32_t, kAiResourceCount> total{};
        const uint32_t size = uint32_t(list.size());
        for (int16_t k = int16_t(size - 1); k >= 0 && uint32_t(k) >= size - 2; --k) {
            const CreatureValue& cv = list[size_t(k)];
            for (size_t r = 0; r < kAiResourceCount; ++r)
                total[r] = int32_t(uint32_t(total[r]) + uint32_t(creatures[size_t(cv.type)].cost[r]) * uint32_t(cv.amount));
        }
        for (size_t r = 0; r < kAiResourceCount; ++r)
            if (total[r] > ai.reservedFunds[r]) ai.reservedFunds[r] = total[r];
    }
    return true;
}

bool CalculateDemand(AiPlayerState& ai, const AiPlayerWorld& w) {
    map::NewMapGame& g = *w.game;
    if (ai.team < 0 || ai.team >= map::kPlayerCount) return false;
    map::PlayerState& player = g.players[size_t(ai.team)];
    const map::PlayerTowns& pt = g.playerTowns[size_t(ai.team)];
    const std::vector<game::CreatureInfo>& creatures = *w.creatures;
    // townIds[i] unchecked (map::PlayerTownAt); the loops change the demand: an unknown slot is refused first.
    if (!map::PlayerTownsReadable(ai.team, pt.count)) return false;
    auto town = [&](int i) -> const TownState* {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, ai.team, i);
        return slot ? ListTown(g, *slot) : nullptr;
    };
    ai.resourceSupply.fill(0);
    ai.resourceDemand.fill(0);
    for (size_t r = 0; r < kAiResourceCount; ++r)
        ai.resourceSupply[r] = int32_t(uint32_t(player.resources[r]) + 2u * uint32_t(player.income[r]));
    for (int i = 0; i < pt.count; ++i) {
        const TownState* t = town(i);
        if (!t) return false;
        const std::optional<uint64_t> mask = BuildableMask(*t, g, *w.townConstants);
        if (!mask) return false;
        for (int b = 0; b < game::kBuildingCount; ++b) {
            if (!(*mask & BuildingBit(b))) continue;
            const std::optional<game::ResourceCost> cost = game::BuildCost(*t, b, *w.costs, w.townConstants);
            if (!cost) return false;
            for (size_t r = 0; r < kAiResourceCount; ++r)
                if (ai.resourceDemand[r] < cost->r[r]) ai.resourceDemand[r] = cost->r[r];
        }
    }
    // 145 entries (kNumCreatureTypes, without the war machines): the sort's order of equal values depends on it.
    std::vector<CreatureValue> list(145);
    for (size_t k = 0; k < list.size(); ++k) list[k].type = int32_t(k);
    for (int i = 0; i < pt.count; ++i) {
        const TownState* t = town(i);
        if (!t || t->type >= game::kTownTypeCount) return false;
        for (int d = 0; d < 14; ++d) {
            int16_t amount = t->recruits[d];
            if (g.date.day >= 5) {
                const std::optional<int16_t> growth = GrowthRate(*t, d, *w.growth);
                if (!growth) return false;
                amount = int16_t(amount + *growth);
            }
            if (amount <= 0) continue;
            const int32_t type = game::kTownCreatures[t->type][d];
            if (type < 0 || size_t(type) >= list.size()) return false;
            list[size_t(type)].amount = int16_t(list[size_t(type)].amount + amount);
        }
    }
    for (size_t k = 0; k < list.size(); ++k)
        list[k].value = int32_t(uint32_t(int32_t(list[k].amount)) * uint32_t(creatures[k].aiValue));
    combat::Vc6Sort(list, [](const CreatureValue& a, const CreatureValue& b) { return a.value > b.value; });
    for (size_t k = 0; k < 3 && k < list.size(); ++k) {
        const CreatureValue& cv = list[k];
        for (size_t r = 0; r < kAiResourceCount; ++r)
            ai.resourceDemand[r] = int32_t(uint32_t(ai.resourceDemand[r]) +
                                           uint32_t(creatures[size_t(cv.type)].cost[r]) * uint32_t(int32_t(cv.amount)));
    }
    int markets = 0;
    for (int i = 0; i < pt.count; ++i) {
        const TownState* t = town(i);
        if (!t) return false;
        if (game::IsLegalBuilding(*t, kMarketplace)) ++markets;
    }
    markets = markets < 1 ? 1 : markets > 10 ? 10 : markets;
    const double efficiency = double(kTradingPostEfficiency[size_t(markets)]);
    for (size_t r = 0; r < kAiResourceCount; ++r) {
        const int32_t demand = ai.resourceDemand[r], supply = ai.resourceSupply[r];
        double total;
        if (demand == 0) {
            total = efficiency;
        } else if (demand <= supply) {
            total = double(demand) + double(int32_t(uint32_t(supply) - uint32_t(demand))) * efficiency;
            total /= double(supply);
        } else {
            total = double(demand);
            if (supply > 1) total /= double(supply);
            const double limit = kOne / efficiency;
            if (total > limit) total = limit;
        }
        // Inlined here: getMarketValue GOG 0x5ecd10 (g_marketValues[r + 1] = kMarketValues[r])
        total = double(kMarketValues[r]) * total;
        ai.resourceValue[r] = total;
        player.aiResourceValue[r] = total;
    }
    int32_t average = 0;
    for (size_t r = 0; r < 6; ++r) average = Ftol(double(average) + ai.resourceValue[r]);
    player.aiAverageResourceValue = average / 5;
    return true;
}

std::optional<int32_t> FindMagusHutValue(int32_t player, bool exploreMode, const map::NewMapGame& g) {
    const map::MapBody& body = g.map.map.body;
    const int32_t width = g.map.scenario.mapWidth, height = g.map.scenario.mapHeight;
    const int32_t levels = int32_t(body.underground) + 1;
    uint32_t value = 0;
    for (int32_t z = 0; z < levels; ++z)
        for (int32_t x = 0; x < width; ++x)
            for (int32_t y = 0; y < height; ++y) {
                const int64_t index = (int64_t(z) * body.size + y) * body.size + x;
                if (index < 0 || uint64_t(index) >= body.cells.size()) return std::nullopt;
                const map::MapCell& c = body.cells[size_t(index)];
                if (c.objectType != kEyeOfTheMagi || !(c.flags & kCellFlagTrigger)) continue;
                const std::optional<int32_t> v = AiValueOfObservatory(MakePoint(x, y, z), player, 10, body, width, height);
                if (!v) return std::nullopt;
                value += uint32_t(*v);
            }
    if (exploreMode && int32_t(value) > 0) return 1000000;
    return int32_t(value);
}

namespace {

// The member functions of the trade (type_AI_player of `player`).
struct Trade {
    AiTurnContext& c;
    int32_t player;
    map::NewMapGame& g;
    AiPlayerState& ai;
    map::PlayerState& p;

    Trade(AiTurnContext& context, int32_t pl)
        : c(context), player(pl), g(*context.world.game), ai((*context.ai)[size_t(pl)]), p(g.players[size_t(pl)]) {}

    // townIds[i] unchecked: a hacked count reads the record's next fields (map::PlayerTownAt); nullptr: refused.
    const TownState* PlayerTown(int i) const {
        const std::optional<int8_t> slot = map::PlayerTownAt(g.playerTowns[size_t(player)].towns, player, i);
        return slot ? ListTown(g, *slot) : nullptr;
    }
    int TownCount() const { return g.playerTowns[size_t(player)].count; }
    static bool HasMarket(const TownState& t) { return (t.builtIncluded & BuildingBit(kMarketplace)) != 0; }
    std::optional<bool> CanBuildMarket(const TownState& t) const {
        game::OwnerTowns o;
        if (t.owner >= 0 && t.owner < map::kPlayerCount) {
            o.count = g.playerTowns[size_t(t.owner)].count;
            o.towns = g.playerTowns[size_t(t.owner)].towns.data();
            o.player = t.owner;
        }
        return game::CanBuild(t, kMarketplace, g.towns, *c.world.townConstants, uint8_t(g.tutorial), o);
    }

    // type_AI_player::checkTradeSupply GOG 0x42a2b0 (cost, number, supply, tradeQty).
    bool CheckSupply(const int32_t cost[kAiResourceCount], int32_t number, int32_t supply[kAiResourceCount], std::vector<int32_t>& qty) const {
        bool tradeNeeded = false, supplyAvailable = false;
        qty.push_back(number);
        for (size_t r = 0; r < kAiResourceCount; ++r) {
            supply[r] = int32_t(uint32_t(p.resources[r]) - uint32_t(cost[r]) * uint32_t(number));
            if (supply[r] < 0 && cost[r] > 0) {
                tradeNeeded = true;
                qty.push_back(p.resources[r] / cost[r] + 1);
            } else {
                const int32_t reserve = ai.reservedFunds[r] < 20 ? 20 : ai.reservedFunds[r];
                supply[r] = int32_t(uint32_t(supply[r]) - uint32_t(reserve));
                const int32_t available = int32_t(uint32_t(ai.resourceSupply[r]) - uint32_t(ai.resourceDemand[r]));
                if (supply[r] > available) supply[r] = available;
                if (supply[r] <= 0)
                    supply[r] = 0;
                else
                    supplyAvailable = true;
            }
        }
        if (!tradeNeeded || !supplyAvailable) return false;
        std::sort(qty.begin(), qty.end());
        for (int i = int(qty.size()) - 1; i >= 1; --i)
            if (qty[size_t(i)] == qty[size_t(i - 1)]) qty.erase(qty.begin() + i);
        return true;
    }

    // type_AI_player::canTradeResources GOG 0x42a580 (cost, supply, tradeQty).
    std::optional<bool> CanTrade(const int32_t cost[kAiResourceCount], int32_t supply[kAiResourceCount], const std::vector<int32_t>& qty) const {
        int32_t markets = 0;
        const bool canBuildMarket = supply[kWood] >= 0 && p.income[kWood] > 0;
        for (int i = 0; i < TownCount(); ++i) {
            const TownState* t = PlayerTown(i);
            if (!t) return std::nullopt;
            if (HasMarket(*t)) {
                ++markets;
            } else if (canBuildMarket) {
                const std::optional<bool> can = CanBuildMarket(*t);
                if (!can) return std::nullopt;
                markets += *can;
            }
        }
        if (markets > 10) markets = 10;
        if (markets == 0) return false;
        const double efficiency = double(kTradingPostEfficiency[size_t(markets)]);
        int32_t marketValue = 0;
        std::vector<int32_t> baseCost(qty.size(), 0), unitCost(qty.size(), 0);
        for (size_t r = 0; r < kAiResourceCount; ++r) {
            if (supply[r] > 0) {
                // Inlined here: getMarketValue GOG 0x5ecd10 (g_marketValues[r + 1] = kMarketValues[r], both reads)
                const int32_t v = int32_t(uint32_t(kMarketValues[r]) * uint32_t(supply[r]));
                marketValue = Ftol(double(v) * efficiency + double(marketValue));
            } else if (supply[r] != 0) {
                const int32_t onHand = p.resources[r], value = kMarketValues[r];
                for (size_t j = 0; j < qty.size(); ++j) {
                    const int32_t need = int32_t(uint32_t(qty[j]) * uint32_t(cost[r]));
                    if (need > onHand) {
                        baseCost[j] = int32_t(uint32_t(baseCost[j]) + uint32_t(need - onHand) * uint32_t(value));
                        unitCost[j] = int32_t(uint32_t(unitCost[j]) + uint32_t(cost[r]) * uint32_t(value));
                    }
                }
            }
        }
        int j = int(baseCost.size()) - 1;
        for (; j >= 0; --j)
            if (baseCost[size_t(j)] <= marketValue) break;
        if (j < 0) return false;
        if (j == int(qty.size()) - 1) return true;
        int32_t n = qty[size_t(j)];
        if (size_t(j + 1) < qty.size() && qty[size_t(j)] + 1 < qty[size_t(j + 1)]) {
            if (unitCost[size_t(j)] == 0) return std::nullopt;  // a division by zero
            n += (marketValue - baseCost[size_t(j)]) / unitCost[size_t(j)];
            if (n >= qty[size_t(j + 1)]) n = qty[size_t(j + 1)] - 1;
        }
        const int32_t remaining = qty.back() - n;
        for (size_t k = 0; k < kAiResourceCount; ++k)
            if (supply[k] < 0) {
                supply[k] = int32_t(uint32_t(supply[k]) + uint32_t(cost[k]) * uint32_t(remaining));
                if (supply[k] > 0) supply[k] = 0;
            }
        return true;
    }

    // buildMarkets(supply): 0 / 1 (a marketplace bought), or kNotReproduced.
    int BuildMarkets(const int32_t supply[kAiResourceCount]) {
        int built = 0;
        if (supply[kWood] < 0 || p.income[kWood] <= 0) return 0;
        // The loop buys marketplaces: an unknown town slot is refused before the first.
        if (!map::PlayerTownsReadable(player, TownCount())) return kNotReproduced;
        for (int i = 0; i < TownCount(); ++i) {
            const TownState* t = PlayerTown(i);
            if (!t) return kNotReproduced;
            if (HasMarket(*t)) continue;
            const std::optional<bool> can = CanBuildMarket(*t);
            if (!can) return kNotReproduced;
            if (!*can) continue;
            const std::optional<bool> buy = CanBuy(*t, kMarketplace, c.localPlayer, g, *c.buy);
            if (!buy) return kNotReproduced;
            if (!*buy) return built;
            bool bought = false;
            if (BuyBuilding(g, int32_t(t - g.towns.data()), kMarketplace, *c.buy, bought) != 0) return kNotReproduced;
            built = 1;
        }
        return built;
    }

    // doResourceTrade(supply).
    bool DoTrade(int32_t supply[kAiResourceCount]) {
        int32_t markets = 0;
        for (int i = 0; i < TownCount(); ++i) {
            const TownState* t = PlayerTown(i);
            if (!t) return false;
            markets += HasMarket(*t);
        }
        if (markets > 10) markets = 10;
        if (markets == 0) return true;
        ++c.trades;
        const double efficiency = double(kTradingPostEfficiency[size_t(markets)]);
        for (size_t source = 0; source < 7; ++source) {
            if (supply[source] <= 0) continue;
            for (size_t dest = 0; dest < 7; ++dest) {
                if (supply[dest] >= 0) continue;
                // getTradeRatio(source, dest, efficiency).
                double ratio = double(kMarketValues[dest]) / (double(kMarketValues[source]) * efficiency);
                if (ratio >= 1.0)
                    ratio = double(Ftol(ratio + 0.999));
                else
                    ratio = 1.0 / double(Ftol(1.0 / ratio));
                int32_t traded = Ftol(0.99999 - double(supply[dest]) * ratio);
                const int32_t limit = Ftol(double(Ftol(double(supply[source]) / ratio)) * ratio);
                if (traded > limit) traded = limit;
                supply[source] -= traded;
                p.resources[source] -= traded;
                const int32_t got = Ftol(double(traded) / ratio);
                supply[dest] += got;
                p.resources[dest] += got;
                if (supply[dest] > 0) supply[dest] = 0;
                if (supply[source] <= 0) break;
            }
        }
        return CalculateDemand(ai, c.world);
    }
};

}  // namespace

int TradeResources(AiTurnContext& c, int32_t player, const int32_t cost[kAiResourceCount], int32_t number) {
    if (player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    if (c.depth >= 16) return kNotReproduced;
    Trade t(c, player);
    std::vector<int32_t> qty;
    int32_t supply[kAiResourceCount];
    if (!t.CheckSupply(cost, number, supply, qty)) return 0;
    std::optional<bool> can = t.CanTrade(cost, supply, qty);
    if (!can) return kNotReproduced;
    if (!*can) return 0;
    ++c.depth;
    const int built = t.BuildMarkets(supply);
    --c.depth;
    if (built == kNotReproduced) return kNotReproduced;
    if (built) {
        qty.clear();
        if (!t.CheckSupply(cost, number, supply, qty)) return 0;
        can = t.CanTrade(cost, supply, qty);
        if (!can) return kNotReproduced;
        if (!*can) return 0;
    }
    return t.DoTrade(supply) ? 0 : kNotReproduced;
}

int CanTradeFor(AiTurnContext& c, int32_t player, const int32_t cost[kAiResourceCount]) {
    if (player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    Trade t(c, player);
    std::vector<int32_t> qty;
    int32_t supply[kAiResourceCount];
    if (!t.CheckSupply(cost, 1, supply, qty)) return 0;
    const std::optional<bool> can = t.CanTrade(cost, supply, qty);
    if (!can) return kNotReproduced;
    return *can ? 1 : 0;
}

}  // namespace h3::adv
