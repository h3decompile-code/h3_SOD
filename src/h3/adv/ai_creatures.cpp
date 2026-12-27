#include "h3/adv/ai_creatures.h"
#include "h3/game/town_past.h"
#include "h3/adv/ai_ids.h"

#include "h3/adv/ai_equip.h"
#include "h3/adv/ai_value.h"
#include <climits>
#include <algorithm>
#include "h3/combat/ai_order.h"
#include "h3/core/crt.h"
#include "h3/game/hero_skills.h"
#include "h3/mod/options.h"

namespace h3::adv {

namespace {

using combat::AiArmy;
using game::HeroState;

constexpr uint32_t kShooter = 0x4, kNoMorale = 0x20000;
constexpr uint32_t kAlliedAlignments = 0xc7;  // getAngelicAllianceAlignments: Castle, Rampart, Tower, Stronghold, Fortress
constexpr int32_t kNecropolis = Raw(content::TownType::Necropolis), kMinotaur = Raw(content::CreatureId::Minotaur),
                  kMinotaurKing = Raw(content::CreatureId::MinotaurKing);
constexpr int32_t kDwellingCreatures = 4;                  // a map dwelling's creature types (Dwelling +0x00)
constexpr int32_t kSwapStateFields = 4 * kAiArmySlots;     // the swap loop's state: both armies' types and counts
int g_endlessSwaps = 0;  // EndlessSwapCount
int g_swapThrows = 0;    // SwapThrowCount
AiEndlessSwap g_lastEndless;  // LastEndlessSwap
constexpr int kSwapLimit = 100000;  // doBestSwap rounds after which a loop that has not repeated a state is not decided

uint32_t U(int32_t v) { return uint32_t(v); }
int32_t Mul(int32_t a, int32_t b) { return int32_t(U(a) * U(b)); }
int32_t Add(int32_t a, int32_t b) { return int32_t(U(a) + U(b)); }
int32_t Sub(int32_t a, int32_t b) { return int32_t(U(a) - U(b)); }

int16_t PrimaryTotal(const HeroState& x) { return game::PrimarySkillTotal(x); }

// The member functions, failing (nullopt / false) where the original reads past its tables or throws.
struct Swap {
    AiCreatureSwapper& s;
    const AiCreatureWorld& w;

    const combat::CreatureStats* Stat(int32_t type) const {
        const auto& t = *w.c->creatures;
        if (type < 0 || size_t(type) >= t.size()) return nullptr;
        return &t[size_t(type)];
    }
    static int32_t NumArmies(const AiArmy& a) {
        int32_t n = 0;
        for (const int32_t t : a.types) n += t != -1;
        return n;
    }
    // armyGroup::add(type, count, slot): with slot -1 the slot of that type, else the first empty one (false if none).
    static bool AddTo(AiArmy& a, int32_t type, int32_t count, int32_t slot) {
        if (slot == -1) {
            slot = -1;
            for (int k = 0; k < kAiArmySlots && slot == -1; ++k)
                if (a.types[size_t(k)] == type) slot = k;
            for (int k = 0; k < kAiArmySlots && slot == -1; ++k)
                if (a.types[size_t(k)] == -1) slot = k;
            if (slot == -1) return false;
        }
        a.types[size_t(slot)] = type;
        if (a.counts[size_t(slot)] < 0) a.counts[size_t(slot)] = 0;
        a.counts[size_t(slot)] = Add(a.counts[size_t(slot)], count);
        return true;
    }
    static void Dismiss(AiArmy& a, int32_t slot) {
        a.types[size_t(slot)] = -1;
        a.counts[size_t(slot)] = 0;
    }
    std::optional<int32_t> AiValue(const AiArmy& a) const {
        int32_t v = 0;
        for (int i = 0; i < kAiArmySlots; ++i) {
            if (a.types[size_t(i)] == -1) continue;
            const combat::CreatureStats* cr = Stat(a.types[size_t(i)]);
            if (!cr) return std::nullopt;
            v = Add(v, Mul(cr->aiValue, a.counts[size_t(i)]));
        }
        return mod::QcOverflowArmyValue(v);  // valueOfAddingArmy's real call (SoD_SP's QCoverflow)
    }
    // game::getAlignment: Conflux elementals have none on RoE maps.
    std::optional<int32_t> Alignment(int32_t type) const {
        if (w.mapKind == 0 && type >= kAiFirstElemental && type <= kAiLastElemental) return -1;
        const combat::CreatureStats* cr = Stat(type);
        if (!cr) return std::nullopt;
        return cr->town;
    }
    // normalizeAlignment: with the Angelic Alliance the allied towns count as the first of them. The bitset test of a
    // town outside 0..8 throws (not reproduced).
    std::optional<int32_t> Normalize(int32_t alignment) const {
        if (!s.hasAngelicAlliance) return alignment;
        if (U(alignment) >= 9) {
            if (alignment == -1 && mod::Current().hd.aiSwapper) return alignment;
            ++g_swapThrows;
            return std::nullopt;
        }
        if (!((kAlliedAlignments >> alignment) & 1)) return alignment;
        int32_t first = 0;
        while (!((kAlliedAlignments >> first) & 1)) ++first;
        return first;
    }
    bool GetAlignments() {
        // Inlined here: getAngelicAllianceAlignments GOG 0x44a460 (kAlliedAlignments)
        int8_t towns[10] = {};
        const std::optional<int32_t> n = combat::GroupAlignments(s.army->types.data(), towns, *w.c, w.mapKind);
        if (!n) return false;
        for (int k = 0; k < 10; ++k) s.alignments[size_t(k)] = towns[k];
        s.alignmentCount = int16_t(*n);
        if (!s.hasAngelicAlliance) return true;
        for (int i = 0; i < 9; ++i) {
            if (s.alignments[size_t(i + 1)] == 0 || !((kAlliedAlignments >> i) & 1)) continue;
            int32_t j = 0;
            while (!((kAlliedAlignments >> j) & 1)) ++j;
            if (j == i) continue;
            if (uint8_t(s.alignments[size_t(j + 1)]) > 0) --s.alignmentCount;
            s.alignments[size_t(j + 1)] = int8_t(s.alignments[size_t(j + 1)] + s.alignments[size_t(i + 1)]);
            s.alignments[size_t(i + 1)] = 0;
        }
        return true;
    }
    // type_AI_creature_swapper::chooseWeakestArmy GOG 0x42c690 (isShooter, checkAlignments).
    std::optional<int32_t> ChooseWeakest(bool isShooter, bool checkAlignments) const {
        // Inlined here: getAngelicAllianceAlignments GOG 0x44a460 (kAlliedAlignments, in Normalize)
        const AiArmy& a = *s.army;
        int32_t shooters = 0;
        for (const int32_t t : a.types) {
            if (t == -1) continue;
            const combat::CreatureStats* cr = Stat(t);
            if (!cr) return std::nullopt;
            shooters += (cr->flags & kShooter) != 0;
        }
        const bool replaceShooter = isShooter && shooters > 3;
        const bool preserveShooter = !isShooter && shooters == 1;
        int32_t weakest = -1, weakestValue = 0;
        for (int slot = 0; slot < kAiArmySlots; ++slot) {
            const int32_t t = a.types[size_t(slot)];
            if (t == -1) continue;
            const combat::CreatureStats* cr = Stat(t);
            if (checkAlignments) {
                const std::optional<int32_t> al = Alignment(t);
                if (!al) return std::nullopt;
                const std::optional<int32_t> grouped = Normalize(*al);
                if (!grouped || *grouped < -1 || *grouped > 8) return std::nullopt;
                if (s.alignments[size_t(*grouped + 1)] != 1) continue;
            }
            if (replaceShooter && !(cr->flags & kShooter)) continue;
            if (preserveShooter && (cr->flags & kShooter)) continue;
            const int32_t value = Mul(a.counts[size_t(slot)], cr->aiValue);
            if (weakest < 0 || value < weakestValue) {
                weakestValue = value;
                weakest = slot;
            }
        }
        return weakest;
    }
    // valueOfAddingArmy with HD+'s hook around it.
    std::optional<int32_t> ValueOfAdding(int32_t type, int16_t count, int16_t& slot, bool mustReplace) const {
        const std::optional<int32_t> v = OriginalValueOfAdding(type, count, slot, mustReplace);
        return v && *v < 0 && mod::Current().hd.aiSwapper ? 0 : v;
    }
    // valueOfAddingArmy GOG 0x42c830 (type, count, slot, mustReplace).
    std::optional<int32_t> OriginalValueOfAdding(int32_t type, int16_t count, int16_t& slot, bool mustReplace) const {
        // Inlined here: getAngelicAllianceAlignments GOG 0x44a460 (kAlliedAlignments, in Normalize)
        // Inlined here: armyGroup::getAIValue GOG 0x44ac80 (AiValue)
        const AiArmy& a = *s.army;
        const combat::CreatureStats* traits = Stat(type);
        if (!traits) return std::nullopt;
        int32_t value = Mul(traits->aiValue, count);
        bool badMorale = false;
        const std::optional<int32_t> al = Alignment(type);
        if (!al) return std::nullopt;
        const std::optional<int32_t> alignment = Normalize(*al);
        if (!alignment || *alignment < -1 || *alignment > 8) return std::nullopt;
        if (s.alignments[size_t(*alignment + 1)] == 0 && NumArmies(a) > 0) {
            int32_t minimumMorale;
            if (w.mapKind == 0 && type >= kAiFirstElemental && type <= kAiLastElemental)
                minimumMorale = 1;
            else
                minimumMorale = traits->town == kNecropolis ? 2 : 1;
            const std::optional<int32_t> morale =
                combat::GroupMorale(a.types.data(), nullptr, nullptr, nullptr, nullptr, false, s.hasAngelicAlliance != 0,
                                    false, *w.c, *w.towns);
            if (!morale) return std::nullopt;
            if (*morale + s.morale < minimumMorale) {
                int32_t moraleArmyValue = 0;
                for (int i = 0; i < kAiArmySlots; ++i) {
                    const int32_t t = a.types[size_t(i)];
                    if (t == -1) continue;
                    const combat::CreatureStats* cr = Stat(t);
                    if (!cr) return std::nullopt;
                    if (!(cr->flags & kNoMorale) && t != kMinotaur && t != kMinotaurKing)
                        moraleArmyValue = Add(moraleArmyValue, Mul(cr->aiValue, a.counts[size_t(i)]));
                }
                if (!(traits->flags & kNoMorale) && type != kMinotaur && type != kMinotaurKing)
                    moraleArmyValue = Add(moraleArmyValue, value);
                badMorale = moraleArmyValue >= Mul(value, 10);
            }
        }
        int32_t slowest = 20;
        for (const int32_t t : a.types) {
            if (t == -1) continue;
            const combat::CreatureStats* cr = Stat(t);
            if (!cr) return std::nullopt;
            if (cr->speed < slowest) slowest = cr->speed;
        }
        if (slowest > traits->speed) {
            if (slowest < 0 || slowest > 20 || traits->speed < 0 || traits->speed > 20) return std::nullopt;
            const int32_t oldMove = w.movement->land[slowest], newMove = w.movement->land[traits->speed];
            if (oldMove == 0) return std::nullopt;
            const std::optional<int32_t> armyValue = AiValue(a);
            if (!armyValue) return std::nullopt;
            const double v = double(Add(*armyValue, 500));
            value = Add(value, Ftol(double(newMove) * v / double(oldMove) - v));
        }
        slot = -1;
        for (int i = 0; i < kAiArmySlots; ++i)
            if (a.types[size_t(i)] == type) {
                slot = int16_t(i);
                return mustReplace ? -1 : value;
            }
        if (!badMorale && !mustReplace && (NumArmies(a) < 6 || !s.adjacent))
            for (int i = 0; i < kAiArmySlots; ++i)
                if (a.types[size_t(i)] == -1) {
                    slot = int16_t(i);
                    return value;
                }
        const std::optional<int32_t> weakest = ChooseWeakest((traits->flags & kShooter) != 0, badMorale);
        if (!weakest) return std::nullopt;
        slot = int16_t(*weakest);
        if (slot < 0) return 0;
        const combat::CreatureStats* cr = Stat(a.types[size_t(slot)]);
        return Sub(value, Mul(cr->aiValue, a.counts[size_t(slot)]));
    }
    bool AddCreatures(int32_t type, int16_t amount, int16_t slot) {
        if (slot < 0 || slot > 6) return false;
        AiArmy& a = *s.army;
        const int32_t oldType = a.types[size_t(slot)];
        const combat::CreatureStats* cr = Stat(type);
        if (!cr) return false;
        s.armyValueIncrease = Add(s.armyValueIncrease, Mul(cr->aiValue, amount));
        if (oldType != type && oldType != -1) {
            const combat::CreatureStats* old = Stat(oldType);
            if (!old) return false;
            const int16_t oldAmount = int16_t(a.counts[size_t(slot)]);
            s.armyValueIncrease = Sub(s.armyValueIncrease, Mul(old->aiValue, oldAmount));
            // moveCreatures(adjacent, oldType, oldAmount).
            if (AiArmy* adj = s.adjacent; adj && !AddTo(*adj, oldType, oldAmount, -1)) {
                int32_t weakestValue = -Mul(old->aiValue, oldAmount);
                int32_t weakest = -1;
                for (int k = 0; k < kAiArmySlots; ++k) {
                    const combat::CreatureStats* t = Stat(adj->types[size_t(k)]);
                    if (!t) return false;
                    const int32_t v = -Mul(t->aiValue, adj->counts[size_t(k)]);
                    if (v > weakestValue) {
                        weakestValue = v;
                        weakest = k;
                    }
                }
                if (weakest >= 0) {
                    Dismiss(*adj, weakest);
                    AddTo(*adj, oldType, oldAmount, weakest);
                }
            }
            Dismiss(a, slot);
        }
        AddTo(a, type, amount, slot);
        return true;
    }
    std::optional<int32_t> DoBestSwap(bool canTakeAll) {
        int32_t bestValue = 0;
        int16_t bestArmySlot = -1, bestSource = -1, bestAmount = 0;
        if (!GetAlignments()) return std::nullopt;
        const AiArmy& adj = *s.adjacent;
        for (int16_t source = 0; source < 7; ++source) {
            const int32_t type = adj.types[size_t(source)];
            if (type == -1) continue;
            int16_t count = int16_t(adj.counts[size_t(source)]);
            int16_t slot = -1;
            std::optional<int32_t> value;
            if (canTakeAll) {
                value = ValueOfAdding(type, count, slot, false);
            } else {
                value = ValueOfAdding(type, count, slot, true);
                if (value && count > 1) {
                    int16_t reducedSlot = -1;
                    const std::optional<int32_t> reduced = ValueOfAdding(type, int16_t(count - 1), reducedSlot, false);
                    if (!reduced) return std::nullopt;
                    if (*reduced > *value) {
                        count = int16_t(count - 1);
                        value = reduced;
                        slot = reducedSlot;
                    }
                }
            }
            if (!value) return std::nullopt;
            const int32_t weighted = Mul(s.improvement, *value) / 40;
            if (weighted > bestValue) {
                bestValue = weighted;
                bestArmySlot = slot;
                bestSource = source;
                bestAmount = count;
            }
        }
        if (bestValue <= 0) return bestValue;
        AiArmy& adjm = *s.adjacent;
        const int32_t swapType = adjm.types[size_t(bestSource)];
        if (int16_t(adjm.counts[size_t(bestSource)]) == bestAmount)
            Dismiss(adjm, bestSource);
        else
            adjm.counts[size_t(bestSource)] = Sub(adjm.counts[size_t(bestSource)], bestAmount);
        if (!AddCreatures(swapType, bestAmount, bestArmySlot)) return std::nullopt;
        return bestValue;
    }
    // doSwap's and getSwapValue's loop: doBestSwap(the source has more than one stack) while it gains; the sum of its
    // values (the last one included, as getSwapValue adds it). The original has no limit: when the hero's army and the
    // source come back to a state they had before, every later round repeats (doBestSwap's choice depends on nothing
    // else that changes: the alignments are recomputed from the army, morale, improvement and the alliance are fixed),
    // so the original never returns (two huge stacks trading places on wrapped 32-bit values, a test save): s.endless,
    // nullopt.
    std::optional<int32_t> SwapLoop() {
        s.endless = false;
        int32_t total = 0;
        std::vector<std::array<int32_t, kSwapStateFields>> seen;
        std::vector<int32_t> values;
        for (int iter = 0; iter < kSwapLimit; ++iter) {
            const std::optional<int32_t> v = DoBestSwap(NumArmies(*s.adjacent) > 1);
            if (!v) return std::nullopt;
            total = Add(total, *v);
            if (*v <= 0) return total;
            values.push_back(*v);
            std::array<int32_t, kSwapStateFields> state;
            for (int k = 0; k < kAiArmySlots; ++k) {
                state[size_t(k)] = s.army->types[size_t(k)];
                state[size_t(kAiArmySlots + k)] = s.army->counts[size_t(k)];
                state[size_t(2 * kAiArmySlots + k)] = s.adjacent->types[size_t(k)];
                state[size_t(3 * kAiArmySlots + k)] = s.adjacent->counts[size_t(k)];
            }
            if (std::find(seen.begin(), seen.end(), state) != seen.end()) {
                s.endless = true;
                ++g_endlessSwaps;
                seen.push_back(state);
                g_lastEndless.states = std::move(seen);
                g_lastEndless.values = std::move(values);
                return std::nullopt;
            }
            seen.push_back(state);
        }
        return std::nullopt;
    }
    bool DumpExtraCreature() {
        // Inlined here: armyGroup::getNumArmies GOG 0x44acc0 (Swap::NumArmies)
        if (!s.adjacent || NumArmies(*s.adjacent) == kAiArmySlots || NumArmies(*s.army) == 1) return true;
        AiArmy& a = *s.army;
        for (int slot = 0; slot < kAiArmySlots; ++slot) {
            const int32_t type = a.types[size_t(slot)];
            if (type == -1) continue;
            if (NumArmies(*s.adjacent) == kAiArmySlots || NumArmies(a) == 1) return true;
            const int32_t count = a.counts[size_t(slot)];
            Dismiss(a, slot);
            if (!GetAlignments()) return false;
            int16_t addSlot = -1;
            const std::optional<int32_t> v = ValueOfAdding(type, int16_t(count), addSlot, false);
            if (!v) return false;
            if (*v <= 0) {
                AddTo(*s.adjacent, type, count, -1);
                if (NumArmies(*s.adjacent) == 7 || NumArmies(a) == 1) return true;
            } else {
                a.types[size_t(slot)] = type;
                a.counts[size_t(slot)] = count;
            }
        }
        return true;
    }
    // getMonsterCost GOG 0x54e7c0 and maxBuyableCreatures (inlined in doBestPurchase).
    int32_t MaxBuyable(const combat::CreatureStats& cr, int16_t available) const {
        int32_t number = available;
        for (int r = 0; r < kAiResourceCount; ++r) {
            const int32_t cost = cr.cost[r];
            if (cost <= 0) continue;
            const int32_t fund = (*s.funds)[size_t(r)];
            const int32_t affordable = fund > 0 ? fund / cost : 0;
            if (affordable < number) number = affordable;
        }
        return number;
    }
    std::optional<int32_t> DoBestPurchase(bool tradeAllowed = false) {
        int32_t bestValue = 0, bestNumber = 0;
        int16_t bestSource = -1, bestSlot = -1;
        if (!GetAlignments()) return std::nullopt;
        for (size_t i = 0; i < s.creatures.size(); ++i) {
            const AiCreatureSource& src = s.creatures[i];
            if (src.number <= 0) continue;
            const combat::CreatureStats* cr = Stat(src.type);
            if (!cr) return std::nullopt;
            if (!src.isFree && tradeAllowed &&
                (!w.tradeResources || w.tradeResources(s.playerId, cr->cost, src.number) != 0))
                return std::nullopt;
            const int32_t number = src.isFree ? src.number : MaxBuyable(*cr, src.number);
            if (number <= 0) continue;
            int16_t slot = -1;
            const std::optional<int32_t> v = ValueOfAdding(src.type, int16_t(number), slot, false);
            if (!v) return std::nullopt;
            int32_t value = *v;
            if (value <= 0) continue;
            if (s.subtractCostMode && !src.isFree) {
                AiPlayer p;
                if (s.playerId >= 0 && s.playerId <= kAiLastPlayer) {
                    p.resourceValue = (*w.resourceValues)[size_t(s.playerId)];
                } else {  // g_aiPlayers[playerId] unchecked (OORR-Q7-10: an ownerless hero's owner)
                    const std::optional<std::array<double, 7>> overlaid = AiOverlaidResourceValues(s.playerId);
                    if (!overlaid) return std::nullopt;
                    p.resourceValue = *overlaid;
                }
                int32_t costValue = Mul(AiResourceCost(p, cr->cost), number);
                const int32_t cap = Mul(value, 3) / 4;
                if (costValue > cap) costValue = cap;
                value = Sub(value, costValue);
            }
            if (value > bestValue) {
                bestSource = int16_t(i);
                bestValue = value;
                bestSlot = slot;
                bestNumber = number;
            }
        }
        if (bestValue > 0) {
            AiCreatureSource& src = s.creatures[size_t(bestSource)];
            if (!AddCreatures(src.type, int16_t(bestNumber), bestSlot)) return std::nullopt;
            int32_t taken = bestNumber;
            if (!src.isFree) {
                const combat::CreatureStats* cr = Stat(src.type);
                taken = MaxBuyable(*cr, src.number);
                for (int r = 0; r < kAiResourceCount; ++r)
                    (*s.funds)[size_t(r)] = Sub((*s.funds)[size_t(r)], Mul(cr->cost[r], int16_t(taken)));
            }
            src.number = int16_t(src.number - int16_t(taken));
        }
        return bestValue;
    }
};

}  // namespace

bool AiSwapperDumpExtraCreature(AiCreatureSwapper& swapper, const AiCreatureWorld& w) {
    Swap sw{swapper, w};
    return sw.DumpExtraCreature();
}

std::optional<int32_t> AiSwapperDoBestSwap(AiCreatureSwapper& swapper, bool canTakeAll, const AiCreatureWorld& w) {
    Swap sw{swapper, w};
    return sw.DoBestSwap(canTakeAll);
}

int EndlessSwapCount() { return g_endlessSwaps; }
int SwapThrowCount() { return g_swapThrows; }
const AiEndlessSwap& LastEndlessSwap() { return g_lastEndless; }

std::optional<int32_t> AiSwapperLoop(AiCreatureSwapper& swapper, const AiCreatureWorld& w) {
    Swap sw{swapper, w};
    return sw.SwapLoop();
}

AiCreatureSource MakeCreatureSource(int32_t type, int16_t number, bool isFree, int16_t* source) {
    AiCreatureSource s;
    s.type = type;
    s.number = number;
    s.isFree = isFree;
    s.source = source;
    return s;
}

void AiConsolidateArmy(AiArmy& a) {
    // Inlined here: armyGroup::dismiss GOG 0x44ab60 (the duplicate's slot cleared)
    for (int first = 0; first < 6; ++first) {
        const int32_t type = a.types[size_t(first)];
        if (type == -1) continue;
        for (int dup = first + 1; dup < 7; ++dup)
            if (a.types[size_t(dup)] == type) {
                a.counts[size_t(first)] = Add(a.counts[size_t(first)], a.counts[size_t(dup)]);
                a.types[size_t(dup)] = -1;
                a.counts[size_t(dup)] = 0;
            }
    }
}

bool AiArrangeArmy(AiArmy& a, const AiCreatureWorld& w) {
    struct Entry {  // type_creature_value
        int32_t type, value;
        int32_t amount;  // a short (0x42d922, read back 0x42da39, 0x42dad9): CreatureCount16
    };
    const auto& table = *w.c->creatures;
    std::vector<Entry> values;
    for (int i = 0; i < kAiArmySlots; ++i) {
        const int32_t type = a.types[size_t(i)];
        if (type == -1) continue;
        if (type < 0 || size_t(type) >= table.size()) return false;
        values.push_back({type, table[size_t(type)].speed,
                          mod::CreatureCount16(a.counts[size_t(i)], "FixCreaturesOverflow: aiArrangeArmy")});
        Swap::Dismiss(a, i);
    }
    combat::Vc6Sort(values, [](const Entry& x, const Entry& y) { return x.value < y.value; });
    int slot = 0;
    for (int k = int(values.size()) - 1; k >= 0; --k) {
        const Entry& e = values[size_t(k)];
        if (!(table[size_t(e.type)].flags & kShooter)) continue;
        Swap::AddTo(a, e.type, e.amount, slot);
        slot += 2;
        if (slot >= kAiArmySlots) slot = 1;
    }
    int free = 0;
    for (const Entry& e : values) {
        if (table[size_t(e.type)].flags & kShooter) continue;
        while (a.types[size_t(free)] != -1) ++free;
        Swap::AddTo(a, e.type, e.amount, free);
    }
    return true;
}

std::optional<int32_t> SplitArmy(AiArmy& a, int32_t index, int16_t limit, int16_t openSlots, const AiCreatureWorld& w) {
    const auto& table = *w.c->creatures;
    const int32_t type = a.types[size_t(index)];
    if (type < 0 || size_t(type) >= table.size()) return std::nullopt;
    if (limit == 0) {
        // The original's integer division by zero; SoD_SP loaded (LoHook 0x42dda6, handler 0x10003990): 1.
        if (!mod::SodSpLoaded()) return std::nullopt;
        mod::NoteChange("SoD_SP loaded: splitArmy's limit 0");
        limit = 1;
    }
    const int32_t product = Mul(table[size_t(type)].aiValue, a.counts[size_t(index)]);
    if (product == INT32_MIN && limit == -1) return std::nullopt;  // the division overflows (a fault)
    int32_t pieces = product / limit;
    if (pieces > openSlots + 1) pieces = openSlots + 1;
    if (pieces > a.counts[size_t(index)]) pieces = a.counts[size_t(index)];
    if (pieces <= 1) return 0;
    int32_t remaining = pieces;
    for (int slot = 0; slot < kAiArmySlots; ++slot) {
        if (a.types[size_t(slot)] != -1) continue;
        const int32_t per = a.counts[size_t(index)] / remaining;
        Swap::AddTo(a, type, per, slot);  // armyGroup::add
        a.counts[size_t(index)] -= per;
        --remaining;
        if (remaining <= 1) return pieces - 1;
    }
    return pieces - 1;
}

bool AiArrangeArmyForCombat(HeroState& hero, const HeroState* enemyHero, const AiArmy& enemy, const AiCreatureWorld& w) {
    // Inlined here: armyGroup::dismiss GOG 0x44ab60 (AiConsolidateArmy clears the merged duplicates: GOG inlines
    // aiConsolidateArmy)
    AiArmy army;
    for (int i = 0; i < kAiArmySlots; ++i) {
        army.types[size_t(i)] = hero.armyTypes[i];
        army.counts[size_t(i)] = hero.armyCounts[i];
    }
    const auto& table = *w.c->creatures;
    auto stat = [&table](int32_t type) -> const combat::CreatureStats* {
        return type >= 0 && size_t(type) < table.size() ? &table[size_t(type)] : nullptr;
    };
    bool ok = true;
    AiConsolidateArmy(army);
    // Inlined here: splitArmies (homm3-decomp's static helper).
    [&] {
        int32_t openSlots = kAiArmySlots - Swap::NumArmies(army);  // Inlined here: armyGroup::getNumArmies GOG 0x44acc0
        if (openSlots <= 0) return;
        int32_t enemyMaxValue = 0, enemyShooterCount = 0, enemyShooterValue = 0;
        // hero::getCombatValueModifier GOG 0x4e5400 of both heroes (a float ratio).
        float ratio = enemyHero ? CombatValueModifier(*enemyHero) : 1.0f;
        ratio /= CombatValueModifier(hero);
        for (int k = 0; k < kAiArmySlots; ++k) {
            const int32_t type = enemy.types[size_t(k)];
            if (type == -1) continue;
            const combat::CreatureStats* cr = stat(type);
            if (!cr) {
                ok = false;
                return;
            }
            // count * aiValue is stored to a float before the multiply (GOG 0x42dc07 fild, 0x42dc0a fstp dword):
            // above 2^24 it rounds (AI-05 D1).
            const int32_t value = Ftol(double(float(Mul(enemy.counts[size_t(k)], cr->aiValue))) * double(ratio));
            if (cr->flags & kShooter) {
                ++enemyShooterCount;
                enemyShooterValue = Add(enemyShooterValue, value);
            }
            if (value > enemyMaxValue) enemyMaxValue = value;
        }
        for (int slot = 0; slot < kAiArmySlots; ++slot) {
            const int32_t type = army.types[size_t(slot)];
            if (type == -1) continue;
            const combat::CreatureStats* cr = stat(type);
            if (!cr) {
                ok = false;
                return;
            }
            if (!(cr->flags & kShooter)) continue;
            const std::optional<int32_t> used =
                SplitArmy(army, slot, int16_t(Mul(enemyMaxValue, 5)), int16_t(openSlots), w);
            if (!used) {
                ok = false;
                return;
            }
            openSlots -= *used;
            if (openSlots == 0) return;
        }
        if (enemyShooterCount == 0) return;
        int32_t heroShooterValue = 0, walkerCount = 0;
        for (int m = 0; m < 7; ++m) {
            const int32_t type = army.types[size_t(m)];
            if (type == -1) continue;
            const combat::CreatureStats* cr = stat(type);
            if (!cr) {
                ok = false;
                return;
            }
            if (cr->flags & kShooter) heroShooterValue = Add(heroShooterValue, Mul(army.counts[size_t(m)], cr->aiValue));
            else ++walkerCount;
        }
        if (heroShooterValue >= enemyShooterValue) return;
        // enemyShooterValue > heroShooterValue >= ... : not 0 here unless the sums wrapped (then a fault).
        if (enemyShooterValue == 0) {
            ok = false;
            return;
        }
        const int32_t product = Mul(heroShooterValue, enemyShooterCount);
        if (product == INT32_MIN && enemyShooterValue == -1) {
            ok = false;
            return;
        }
        const int32_t splitsNeeded = (enemyShooterCount - product / enemyShooterValue + 1) / 2 - walkerCount;
        if (splitsNeeded <= 0) return;
        if (splitsNeeded < openSlots) openSlots = splitsNeeded;
        for (int slot = 0; slot < kAiArmySlots; ++slot) {
            const int32_t type = army.types[size_t(slot)];
            if (type == -1) continue;
            const combat::CreatureStats* cr = stat(type);
            if (!cr) {
                ok = false;
                return;
            }
            if (cr->flags & kShooter) continue;
            const std::optional<int32_t> used = SplitArmy(army, slot, int16_t(enemyMaxValue), int16_t(openSlots), w);
            if (!used) {
                ok = false;
                return;
            }
            openSlots -= *used;
            if (openSlots == 0) return;
        }
    }();
    if (ok) ok = AiArrangeArmy(army, w);
    for (int i = 0; i < kAiArmySlots; ++i) {
        hero.armyTypes[i] = army.types[size_t(i)];
        hero.armyCounts[i] = army.counts[size_t(i)];
    }
    return ok;
}

bool AiDoSwap(AiCreatureSwapper& swapper, HeroState& hero, AiArmy& source, const HeroState* secondHero,
              uint8_t angelicAlliance, const AiCreatureWorld& w, bool sourceIsArmy) {
    // Inlined here: armyGroup::dismiss GOG 0x44ab60 (AiConsolidateArmy clears the merged duplicates: GOG inlines
    // aiConsolidateArmy)
    // Inlined here: armyGroup::getNumArmies GOG 0x44acc0 (Swap::NumArmies)
    AiArmy army;
    for (int i = 0; i < kAiArmySlots; ++i) {
        army.types[size_t(i)] = hero.armyTypes[i];
        army.counts[size_t(i)] = hero.armyCounts[i];
    }
    swapper.endless = false;
    swapper.hasAngelicAlliance = angelicAlliance;
    swapper.army = &army;
    swapper.adjacent = sourceIsArmy ? &army : &source;
    const std::optional<int32_t> morale = combat::HeroMoraleBonus(hero, nullptr, false, true, *w.c, *w.towns);
    if (!morale) return false;
    swapper.morale = int16_t(*morale);
    int16_t improvement = PrimaryTotal(hero);
    if (secondHero) improvement = int16_t(improvement - PrimaryTotal(*secondHero));
    if (improvement < 0) improvement = 0;
    swapper.improvement = improvement;
    AiConsolidateArmy(army);
    Swap sw{swapper, w};
    bool ok = sw.DumpExtraCreature();
    // Inlined here: the loop do {} while (doBestSwap(...) > 0) (Swap::SwapLoop; swapper.endless when it never ends).
    if (ok) ok = sw.SwapLoop().has_value();
    if (ok) ok = AiArrangeArmy(army, w);
    for (int i = 0; i < kAiArmySlots; ++i) {
        hero.armyTypes[i] = army.types[size_t(i)];
        hero.armyCounts[i] = army.counts[size_t(i)];
    }
    return ok;
}

std::optional<int32_t> AiSwapValue(AiCreatureSwapper& swapper, const HeroState& hero, const AiArmy& source,
                                   const HeroState* secondHero, uint8_t angelicAlliance, const AiCreatureWorld& w) {
    // Inlined here: armyGroup::getNumArmies GOG 0x44acc0 (Swap::NumArmies)
    // Inlined here: armyGroup::dismiss GOG 0x44ab60 (AiConsolidateArmy clears the merged duplicates: GOG inlines
    // aiConsolidateArmy)
    AiArmy localArmy, localSource = source;
    for (int i = 0; i < kAiArmySlots; ++i) {
        localArmy.types[size_t(i)] = hero.armyTypes[i];
        localArmy.counts[size_t(i)] = hero.armyCounts[i];
    }
    swapper.hasAngelicAlliance = angelicAlliance;
    swapper.army = &localArmy;
    swapper.adjacent = &localSource;
    const std::optional<int32_t> morale = combat::HeroMoraleBonus(hero, nullptr, false, true, *w.c, *w.towns);
    if (!morale) return std::nullopt;
    swapper.morale = int16_t(*morale);
    int16_t improvement = PrimaryTotal(hero);
    if (secondHero) improvement = int16_t(improvement - PrimaryTotal(*secondHero));
    if (improvement < 0) improvement = 0;
    swapper.improvement = improvement;
    AiConsolidateArmy(localArmy);
    Swap sw{swapper, w};
    std::optional<int32_t> result;
    swapper.endless = false;
    if (sw.DumpExtraCreature()) result = sw.SwapLoop();
    swapper.army = nullptr;
    swapper.adjacent = nullptr;
    return result;
}

void AiPurchaserForDwelling(AiCreatureSwapper& p, int32_t player, const int32_t types[kDwellingCreatures], const int16_t counts[kDwellingCreatures],
                            const AiCreatureWorld& w) {
    p.playerId = player;
    p.funds = nullptr;
    p.subtractCostMode = 1;
    p.creatures.clear();
    const auto& t = *w.c->creatures;
    for (int i = 0; i < 4; ++i) {
        const int32_t type = types[i];
        if (type == -1) continue;
        const bool free = type >= 0 && size_t(type) < t.size() && t[size_t(type)].level == 0;
        p.creatures.push_back(MakeCreatureSource(type, counts[i], free));
    }
}

std::optional<bool> AiPurchaserForTown(AiCreatureSwapper& p, int32_t player, int32_t townType, const int16_t recruits[kAiTownCreatureLevels],
                                       const game::HeroConstants& constants) {
    p.funds = nullptr;
    p.playerId = player;
    p.subtractCostMode = 1;
    p.creatures.clear();
    // Inlined here: type_AI_creature_purchaser::set GOG 0x42d1b0 (the recruits' sources below)
    // g_dwellingType[type][d] is read for every dwelling but used only for a population above 0. The type is the
    // town's signed byte: 9..127 read the .data after the 9 rows (TH-Q1, game::TownCreatureAt); a negative one the
    // run-time globals before them (refused).
    townType = int8_t(townType);
    for (int d = 0; d < kAiTownCreatureLevels; ++d)
        if (recruits[d] > 0) {
            int32_t creature;
            if (townType >= 0 && townType <= kAiLastTownType) {
                creature = constants.creatureUpgrades[townType * kAiTownCreatureLevels + d];
            } else {
                const std::optional<int32_t> c = game::TownCreatureAt(townType, d);
                if (!c) return std::nullopt;
                creature = *c;
            }
            p.creatures.push_back(MakeCreatureSource(creature, recruits[d], false));
        }
    return true;
}

std::optional<bool> AiPurchaserForTown(AiCreatureSwapper& p, int32_t player, int32_t townType, int16_t recruits[kAiTownCreatureLevels],
                                       const game::HeroConstants& constants) {
    const std::optional<bool> r =
        AiPurchaserForTown(p, player, townType, const_cast<const int16_t*>(recruits), constants);
    if (!r) return r;
    size_t k = 0;
    for (int d = 0; d < 14; ++d)
        if (recruits[d] > 0) p.creatures[k++].source = &recruits[d];
    return r;
}

void AiPurchaserForCreature(AiCreatureSwapper& p, int32_t player, int32_t type, int16_t amount, bool isFree) {
    p.playerId = player;
    p.funds = nullptr;
    p.subtractCostMode = 1;
    p.creatures.clear();
    p.creatures.push_back(MakeCreatureSource(type, amount, isFree));
}

std::optional<int32_t> AiPurchaseValue(AiCreatureSwapper& p, const AiArmy& army, int16_t morale, const AiArmy* adjacent,
                                       const std::array<int32_t, kAiResourceCount>& funds, uint8_t angelicAlliance,
                                       const AiCreatureWorld& w) {
    // Inlined here: armyGroup::dismiss GOG 0x44ab60 (AiConsolidateArmy clears the merged duplicates: GOG inlines
    // aiConsolidateArmy)
    AiArmy localArmy = army, localAdjacent;
    std::array<int32_t, kAiResourceCount> localFunds = funds;
    p.army = &localArmy;
    p.morale = morale;
    p.funds = &localFunds;
    p.hasAngelicAlliance = angelicAlliance;
    if (adjacent) {
        localAdjacent = *adjacent;
        p.adjacent = &localAdjacent;
    } else {
        p.adjacent = nullptr;
    }
    AiConsolidateArmy(localArmy);
    Swap sw{p, w};
    std::optional<int32_t> result;
    if (sw.DumpExtraCreature()) {
        int32_t value = 0;
        for (;;) {
            const std::optional<int32_t> v = sw.DoBestPurchase();
            if (!v) break;
            value = Add(value, *v);
            if (*v <= 0) {
                result = value;
                break;
            }
        }
    }
    p.army = nullptr;
    p.adjacent = nullptr;
    p.funds = nullptr;
    return result;
}

bool AiDoPurchase(AiCreatureSwapper& p, AiArmy& army, int16_t morale, AiArmy* adjacent, std::array<int32_t, kAiResourceCount>& funds,
                  bool allowTrade, uint8_t angelicAlliance, const AiCreatureWorld& w) {
    // Inlined here: armyGroup::dismiss GOG 0x44ab60 (AiConsolidateArmy clears the merged duplicates: GOG inlines
    // aiConsolidateArmy)
    p.army = &army;
    p.adjacent = adjacent;
    p.morale = morale;
    p.funds = &funds;
    p.hasAngelicAlliance = angelicAlliance;
    AiConsolidateArmy(army);
    Swap sw{p, w};
    if (!sw.DumpExtraCreature()) return false;
    for (;;) {
        const std::optional<int32_t> v = sw.DoBestPurchase(allowTrade);
        if (!v) return false;
        if (*v <= 0) break;
    }
    for (const AiCreatureSource& src : p.creatures)
        if (src.source) *src.source = src.number;
    return true;
}

}  // namespace h3::adv
