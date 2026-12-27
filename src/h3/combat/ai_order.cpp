#include "h3/combat/ai_order.h"
#include "h3/core/refusal.h"

#include "h3/combat/turn.h"

namespace h3::combat {

namespace {

// Move order key bands: machines never move, blind / petrified stacks and those done this round go last.
constexpr int32_t kMachineKey = 100000, kSpellboundKey = 10000, kDoneKeyOffset = 1000;
constexpr int32_t kFirstAidTent = Raw(CreatureId::FirstAidTent), kAmmoCart = Raw(CreatureId::AmmoCart),
                  kArrowTowerType = Raw(CreatureId::ArrowTower);
constexpr int32_t kBlind = Raw(SpellId::Blind), kStone = Raw(SpellId::Stone);
constexpr uint32_t kWaitingFlag = kWaiting, kDoneFlag = kSkipsTurn;

}  // namespace

int32_t MoveOrderKey(const Battle& b, const BattleStack& s) {
    if (s.type == kFirstAidTent || s.type == kAmmoCart) return -kMachineKey;
    if (s.spellDuration[kBlind] > 1 || s.spellDuration[kStone] > 1) return -kSpellboundKey;
    if ((s.info.flags & kDoneFlag) || Incapacitated(s)) return StackSpeed(s) - kDoneKeyOffset;
    if ((s.info.flags & kWaitingFlag) || b.waitPhase) return -StackSpeed(s);
    return StackSpeed(s);
}

std::optional<std::vector<StackRef>> FindMoveOrder(Battle& b) {
    std::vector<StackRef> order;
    for (int side = 0; side < kSides; ++side) {
        if (b.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            if (s.type == kArrowTowerType || (s.info.flags & kStackGone)) continue;
            s.expectedMoveOrder = MoveOrderKey(b, s);
            order.push_back(StackRef{int8_t(side), int8_t(i)});
        }
    }
    // func_moves_before: the higher key first, then the lower bit index (+0xf8).
    Vc6Sort(order, [&](StackRef x, StackRef y) {
        const BattleStack& a = b.At(x);
        const BattleStack& c = b.At(y);
        if (a.expectedMoveOrder > c.expectedMoveOrder) return true;
        if (a.expectedMoveOrder < c.expectedMoveOrder) return false;
        return a.sideIndex < c.sideIndex;
    });
    int32_t wantSide = b.currentMonSide;
    for (size_t i = 0; i < order.size(); ++i) {
        if (b.At(order[i]).side != wantSide) {
            const int32_t key = b.At(order[i]).expectedMoveOrder;
            for (size_t j = i + 1; j < order.size(); ++j) {
                if (b.At(order[j]).expectedMoveOrder != key) break;
                if (b.At(order[j]).side == wantSide) {
                    std::swap(order[i], order[j]);
                    break;
                }
            }
        }
        wantSide = 1 - b.At(order[i]).side;
    }
    for (size_t k = 0; k < order.size(); ++k) b.At(order[k]).expectedMoveOrder = int32_t(order.size() - k);
    return order;
}

}  // namespace h3::combat
