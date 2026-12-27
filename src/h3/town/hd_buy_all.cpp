#include "h3/town/hd_buy_all.h"

#include "h3/content/ids.h"
#include "h3/game/player_did.h"
#include "h3/game/town_data.h"

namespace h3::town::hdbuy {

namespace {
static_assert(Buyer::kFirstDwelling == content::Raw(content::BuildingId::Dwelling1));

int32_t Mul(int32_t a, int32_t b) { return int32_t(uint32_t(a) * uint32_t(b)); }
int32_t Add(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }
int32_t Sub(int32_t a, int32_t b) { return int32_t(uint32_t(a) - uint32_t(b)); }

int SlotFor(const ArmyRef& a, int32_t type) {
    for (int32_t wanted : {type, -1})
        for (int i = 0; i < game::kArmySlotCount; ++i)
            if (a.types[i] == wanted) return i;
    return -1;
}
}  // namespace

bool Buyer::Valid() const {
    if (!town || !creatures || !resources || !army.types || !army.counts || town->type >= game::kTownTypeCount) return false;
    for (int i = 0; i < kLevels; ++i) {
        if (dwelling[size_t(i)] >= game::kTownCreatureCount) return false;
        for (bool upgraded : {false, true}) {
            const int c = Creature(i, upgraded);
            if (c < 0 || size_t(c) >= creatures->size()) return false;
        }
    }
    return true;
}

int Buyer::Creature(int level, bool upgraded) const {
    return game::kTownCreatures[town->type][upgraded ? int(dwelling[size_t(level)]) : level];
}

bool AddToArmy(const ArmyRef& a, int32_t type, int32_t count) {
    if (count < 1) return false;
    const int slot = SlotFor(a, type);
    if (slot < 0) return false;
    if (a.types[slot] != type) a.counts[slot] = 0;
    a.types[slot] = type;
    a.counts[slot] = Add(a.counts[slot], count);
    return true;
}

int32_t RecruitMax(const Buyer& b, int level, bool upgraded) {
    if (level < 0 || level >= kLevels || !b.Has(level)) return kNoDwelling;
    const int creature = b.Creature(level, upgraded);
    const int32_t stock = b.Stock(level);
    if (stock == 0) return kNoStock;
    const int32_t* cost = b.Cost(creature);
    int32_t n = 0;
    const auto pays = [&](int32_t count) {
        for (int k = 0; k < kResources; ++k)
            if (Mul(count, cost[k]) > b.resources[k]) return false;
        return true;
    };
    while (n < stock && pays(n + 1)) ++n;
    if (n == 0) return kTooDear;
    if (SlotFor(b.army, creature) < 0) return kNoSlot;
    AddToArmy(b.army, creature, n);
    int16_t& left = b.town->recruits[b.dwelling[size_t(level)]];
    left = int16_t(left - n);
    for (int k = 0; k < kResources; ++k) b.resources[k] = Sub(b.resources[k], Mul(n, cost[k]));
    return n;
}

BuyAllOrder::BuyAllOrder(const Buyer& b) : creatures_(b.creatures) {
    for (int k = 0; k < kResources; ++k) left[size_t(k)] = b.resources[k];
    for (int i = 0; i < kLevels; ++i) {
        const size_t s = size_t(i);
        base[s] = b.Creature(i, false);
        upgraded[s] = chosen[s] = b.Creature(i, true);
        takesUpgraded[s] = true;
        stock[s] = b.Stock(i);
        has[s] = b.Has(i);
    }
    for (int i = kLevels - 1; i >= 0; --i) Spend(i, Max(i));
}

int32_t BuyAllOrder::Price(int level, int resource) const {
    return Mul(cost_(chosen[size_t(level)])[resource], amount[size_t(level)]);
}

int32_t BuyAllOrder::Max(int level) const {
    const size_t s = size_t(level);
    if (!has[s]) return 0;
    int32_t most = stock[s];
    for (int k = 0; k < kResources; ++k) {
        const int32_t cost = cost_(chosen[s])[k];
        if (cost == 0) continue;
        const int32_t pays = int32_t(int64_t(Add(left[size_t(k)], Price(level, k))) / cost);
        if (most >= pays) most = pays;
    }
    return most;
}

// The level's amount becomes n; its earlier price goes back first.
void BuyAllOrder::Spend(int level, int32_t n) {
    for (int k = 0; k < kResources; ++k) {
        const size_t r = size_t(k);
        const int32_t before = Price(level, k), now = Mul(cost_(chosen[size_t(level)])[k], n);
        left[r] = Sub(Add(left[r], before), now);
        total[r] = Add(Sub(total[r], before), now);
    }
    amount[size_t(level)] = n;
}

void BuyAllOrder::SetAmount(int level, int32_t n) {
    if (!has[size_t(level)]) return;
    const int32_t most = Max(level);
    Spend(level, n <= most ? n : most);
}

void BuyAllOrder::Choose(int level, bool takeUpgraded) {
    const size_t s = size_t(level);
    if (takesUpgraded[s] == takeUpgraded) return;
    const int32_t wanted = amount[s];
    Spend(level, 0);
    takesUpgraded[s] = takeUpgraded;
    chosen[s] = takeUpgraded ? upgraded[s] : base[s];
    const int32_t most = Max(level);
    Spend(level, most < wanted ? most : wanted);
}

void BuyAllOrder::All() {
    for (int i = kLevels - 1; i >= 0; --i) {
        if (amount[size_t(i)] >= Max(i)) continue;
        for (int k = i; k >= 0; --k) SetAmount(k, Max(k));
        return;
    }
    for (int i = kLevels - 1; i >= 0; --i) SetAmount(i, 0);
}

void BuyAllOrder::Pay(const Buyer& b) const {
    const game::Doing doing(game::Did::kRecruit);
    for (int i = kLevels - 1; i >= 0; --i) {
        const int32_t n = amount[size_t(i)];
        if (!AddToArmy(b.army, chosen[size_t(i)], n)) continue;
        for (int k = 0; k < kResources; ++k) b.resources[k] = Sub(b.resources[k], Price(i, k));
        int16_t& rest = b.town->recruits[b.dwelling[size_t(i)]];
        rest = int16_t(rest - n);
    }
}

bool BuyAllOrder::Resources(std::vector<int>& list) const {
    list.clear();
    for (int k = kResources - 1; k >= 0; --k)
        for (int i = 0; i < kLevels; ++i) {
            if (!has[size_t(i)]) continue;
            if (k < 0) return false;
            if (UpgradedCost(i)[k] != 0) list.push_back(k--);
        }
    return true;
}

}  // namespace h3::town::hdbuy
