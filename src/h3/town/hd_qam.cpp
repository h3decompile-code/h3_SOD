// HD Mod's quick army management (see hd_qam.h). Every function follows its HD_SOD.dll original line by line,
// including the cases the UI never meant (an empty slot clicked, a stack of one): the stand test HdQam_* compares
// each of them with HD's own code on random armies.
#include "h3/town/hd_qam.h"
#include "h3/game/player_did.h"

#include <array>

namespace h3::town::hdqam {
namespace {

constexpr int32_t kSlots = game::kArmySlotCount;  // 7

// FUN_010ca400's table: the creature ranges and their tiers.
constexpr int32_t kPairedEnd = 0x70;      // 0..0x6f: base / upgraded pairs
constexpr int32_t kElementalsEnd = 0x76;  // 0x70..0x75: elementals and golems (tier 0)
constexpr int32_t kPairs2End = 0x7a;      // 0x76..0x79: pairs (pixies, psychic elementals)
constexpr int32_t kUpgradedEnd = 0x82;    // 0x7a..0x81: tier 1
constexpr int32_t kPairs3End = 0x84;      // 0x82..0x83: a pair (firebird, phoenix)
constexpr int32_t kDragonsEnd = 0x88;     // 0x84..0x87: tier 2
constexpr int32_t kNeutralsEnd = 0x96;    // 0x88..0x95: tier 0; past it tier 1

}  // namespace

int32_t UpgradeTier(int32_t id) {
    if (id < 0) return 0;  // callers never pass these (see LevelOf)
    if (id < kPairedEnd) return id & 1;
    if (id < kElementalsEnd) return 0;
    if (id < kPairs2End) return (id - kElementalsEnd) & 1;
    if (id < kUpgradedEnd) return 1;
    if (id < kPairs3End) return (id - kUpgradedEnd) & 1;
    if (id < kDragonsEnd) return 2;
    if (id < kNeutralsEnd) return 0;
    return 1;
}

int32_t SplitHalf(ArmyRef a, int32_t slot) {
    if (a.types[slot] == -1) return 0;
    if (a.counts[slot] == 1) return -1;
    int32_t empty = -1;
    for (int32_t i = 0; i < kSlots; ++i)
        if (a.types[i] == -1) {
            empty = i;
            break;
        }
    if (empty == -1) return -2;
    a.types[empty] = a.types[slot];
    a.counts[empty] = a.counts[slot] / 2;
    a.counts[slot] = a.counts[slot] - a.counts[slot] / 2;
    return 1;
}

int32_t SplitEven(ArmyRef a, int32_t slot) {
    if (a.types[slot] == -1) return 0;
    if (a.counts[slot] == 1) return -1;
    int32_t firstEmpty = -1, total = 0, stacks = 0;
    std::array<int32_t, kSlots> mine{}, share{};
    for (int32_t i = 0; i < kSlots; ++i) {
        if (a.types[i] == -1 && firstEmpty == -1) firstEmpty = i;
        if (a.types[i] == a.types[slot] && a.counts[i] != 1) {
            mine[size_t(i)] = a.types[slot];
            total += a.counts[i];
            ++stacks;
        } else {
            mine[size_t(i)] = -1;
        }
    }
    int32_t rest = total % stacks;
    for (int32_t i = 0; i < kSlots; ++i) {
        if (mine[size_t(i)] == -1) continue;
        share[size_t(i)] = total / stacks;
        if (rest != 0) {
            ++share[size_t(i)];
            --rest;
        }
    }
    bool changes = false;
    for (int32_t i = 0; i < kSlots; ++i)
        if (mine[size_t(i)] != -1 && share[size_t(i)] != a.counts[i]) {
            changes = true;
            break;
        }
    if (!changes) {
        if (firstEmpty == -1) return 1;
        // Already even: one more stack (count 0) joins the split, and the split runs again.
        a.types[firstEmpty] = a.types[slot];
        a.counts[firstEmpty] = 0;
        return SplitEven(a, slot);
    }
    for (int32_t i = 0; i < kSlots; ++i)
        if (mine[size_t(i)] != -1) a.counts[i] = share[size_t(i)];
    return 1;
}

int32_t SplitOne(ArmyRef a, int32_t slot) {
    if (a.types[slot] == -1) return 0;
    if (a.counts[slot] == 1) return -1;
    int32_t empty = -1;
    for (int32_t i = 0; i < kSlots; ++i)
        if (a.types[i] == -1) {
            empty = i;
            break;
        }
    if (empty == -1) return -1;
    a.types[empty] = a.types[slot];
    a.counts[empty] = 1;
    --a.counts[slot];
    return 1;
}

void Merge(ArmyRef a, int32_t from, int32_t to) {
    a.counts[to] += a.counts[from];
    a.counts[from] = 0;
    a.types[from] = -1;
}

int32_t Gather(ArmyRef a, int32_t slot) {
    if (a.types[slot] == -1) return 0;
    for (int32_t i = 0; i < kSlots; ++i)
        if (a.types[i] == a.types[slot] && i != slot) Merge(a, i, slot);
    return 1;
}

namespace {

// FUN_010c9140 (mode 1): the clicked slot's place in the other army first, then its first empty slot, else the
// first stack of the creature.
int32_t MoveStackSamePlace(ArmyRef dst, ArmyRef src, int32_t slot) {
    if (slot == -1) return 0;
    int32_t empty = -1, same = -1, target = -1;
    for (int32_t i = 0; i < kSlots; ++i) {
        if (dst.types[i] == -1 && empty == -1)
            empty = i;
        else if (dst.types[i] == src.types[slot] && same == -1)
            same = i;
    }
    if (dst.types[slot] == -1)
        target = slot;
    else if (empty != -1)
        target = empty;
    if (target == -1) {
        if (same == -1) return 0;
        dst.counts[same] += src.counts[slot];
        src.counts[slot] = 0;
        src.types[slot] = -1;
        return 1;
    }
    dst.types[target] = src.types[slot];
    dst.counts[target] = src.counts[slot];
    src.counts[slot] = 0;
    src.types[slot] = -1;
    return 1;
}

// FUN_010c9290 (mode 1) without its guards: the stack leaves one creature behind.
int32_t MoveKeepOneSamePlace(ArmyRef dst, ArmyRef src, int32_t slot) {
    int32_t empty = -1, same = -1, target = -1;
    for (int32_t i = 0; i < kSlots; ++i) {
        if (dst.types[i] == -1 && empty == -1)
            empty = i;
        else if (dst.types[i] == src.types[slot] && same == -1)
            same = i;
    }
    if (dst.types[slot] == -1)
        target = slot;
    else if (empty != -1)
        target = empty;
    if (target == -1) {
        if (same == -1) return 0;
        dst.counts[same] = src.counts[slot] - 1 + dst.counts[same];
        src.counts[slot] = 1;
        return 1;
    }
    dst.types[target] = src.types[slot];
    dst.counts[target] = src.counts[slot] - 1;
    src.counts[slot] = 1;
    return 1;
}

// The mode-0 slot choice of FUN_010c9400 / FUN_010c9680: the first stack of the creature in the other army (a
// stack of one passes the place to the next one of more), else the clicked slot's place if empty, else the first
// empty slot. -1 / -1: nowhere.
struct Place {
    int32_t same = -1, target = -1;
};
Place MergeFirstPlace(ArmyRef dst, ArmyRef src, int32_t slot) {
    Place p;
    int32_t empty = -1;
    for (int32_t i = 0; i < kSlots; ++i) {
        if (dst.types[i] == -1 && empty == -1)
            empty = i;
        else if (dst.types[i] == src.types[slot] && p.same == -1)
            p.same = i;
    }
    if (p.same == -1) {
        if (dst.types[slot] == -1)
            p.target = slot;
        else if (empty != -1)
            p.target = empty;
        return p;
    }
    if (dst.counts[p.same] == 1)
        for (int32_t i = 0; i < kSlots; ++i)
            if (dst.types[i] == src.types[slot] && dst.counts[i] > 1) {
                p.same = i;
                break;
            }
    return p;
}

// FUN_010c9870 / FUN_010c9b20's order: every stack, strongest first (level, then HD's upgrade tier, then speed; the
// first of equals). false: a creature id outside the table (HD reads past its tables).
bool StrengthOrder(const Context& c, ArmyRef src, int32_t count, std::array<int32_t, 8>& order, int32_t& found) {
    std::array<int32_t, kSlots> left{};
    for (int32_t i = 0; i < kSlots; ++i) left[size_t(i)] = src.types[i];
    order.fill(-1);
    const std::vector<game::CreatureInfo>& cr = *c.creatures;
    const auto valid = [&](int32_t id) { return id >= 0 && size_t(id) < cr.size(); };
    for (int32_t i = 0; i < kSlots; ++i)
        if (src.types[i] != -1 && !valid(src.types[i])) return false;
    const auto tier = [&](int32_t id) { return id < c.creatureLimit ? UpgradeTier(id) : 0; };
    found = 0;
    for (int32_t n = 0; n < count; ++n) {
        int32_t best = -1;
        for (int32_t i = 0; i < kSlots; ++i) {
            if (left[size_t(i)] == -1) continue;
            if (best == -1) {
                best = i;
                continue;
            }
            const game::CreatureInfo& b = cr[size_t(src.types[best])];
            const game::CreatureInfo& x = cr[size_t(src.types[i])];
            if (b.level < x.level) {
                best = i;
            } else if (x.level == b.level) {
                const int32_t tx = tier(src.types[i]), tb = tier(src.types[best]);
                if (tb < tx)
                    best = i;
                else if (tx == tb && b.speed < x.speed)
                    best = i;
            }
        }
        if (best == -1) return true;  // HD jumps to the end: nothing is moved
        left[size_t(best)] = -1;
        order[size_t(n)] = best;
        found = n + 1;
    }
    return true;
}

}  // namespace

int32_t MoveStack(const Context& c, ArmyRef dst, ArmyRef src, int32_t slot) {
    if (c.mode1) return MoveStackSamePlace(dst, src, slot);
    if (slot == -1) return 0;
    const Place p = MergeFirstPlace(dst, src, slot);
    if (p.same == -1) {
        if (p.target == -1) return 0;
        dst.types[p.target] = src.types[slot];
        dst.counts[p.target] = src.counts[slot];
        src.counts[slot] = 0;
        src.types[slot] = -1;
        return 1;
    }
    dst.counts[p.same] += src.counts[slot];
    src.counts[slot] = 0;
    src.types[slot] = -1;
    return 1;
}

int32_t MoveStackKeepOne(const Context& c, ArmyRef dst, ArmyRef src, int32_t slot) {
    if (c.mode1) {
        if (slot == -1) return 0;
        if (NumArmies(src) != 1) return MoveStackSamePlace(dst, src, slot);
        if (src.counts[slot] == 1) return 0;
        return MoveKeepOneSamePlace(dst, src, slot);
    }
    if (slot == -1) return 0;
    if (NumArmies(src) != 1) return MoveStack(c, dst, src, slot);
    if (src.counts[slot] == 1) return 0;
    const Place p = MergeFirstPlace(dst, src, slot);
    if (p.same == -1) {
        if (p.target == -1) return 0;
        dst.types[p.target] = src.types[slot];
        dst.counts[p.target] = src.counts[slot] - 1;
        src.counts[slot] = 1;
        return 1;
    }
    dst.counts[p.same] = src.counts[slot] - 1 + dst.counts[p.same];
    src.counts[slot] = 1;
    return 1;
}

void MoveAll(Context& c, ArmyRef dst, ArmyRef src) {
    const int32_t count = NumArmies(src);
    std::array<int32_t, 8> order{};
    int32_t found = 0;
    if (!StrengthOrder(c, src, count, order, found)) {
        c.refused = true;
        return;
    }
    if (found < count) return;
    for (int32_t n = 0; n < count; ++n) MoveStack(c, dst, src, order[size_t(n)]);
}

void MoveAllKeepOne(Context& c, ArmyRef dst, ArmyRef src, int32_t keep) {
    const int32_t count = NumArmies(src);
    std::array<int32_t, 8> order{};
    int32_t found = 0;
    if (!StrengthOrder(c, src, count, order, found)) {
        c.refused = true;
        return;
    }
    if (found < count) return;
    if (count == 0) {  // HD passes order[-1] (a stack word below the array) to FUN_010c9680
        c.refused = true;
        return;
    }
    // keep: a slot index or the window's current slot (-2 when none: HD then reads the word before the army, but
    // only a keep of 0 or more reorders, so what it reads does not matter).
    if (keep >= kSlots) {
        c.refused = true;
        return;
    }
    if (keep >= 0 && src.types[keep] == -1) keep = -1;
    if (keep > -1)
        for (int32_t n = 0; n < count; ++n)
            if (order[size_t(n)] == keep) {
                order[7] = order[size_t(count - 1)];
                order[size_t(count - 1)] = keep;
                order[size_t(n)] = order[7];
                break;
            }
    for (int32_t n = 0; n < count - 1; ++n) MoveStack(c, dst, src, order[size_t(n)]);
    MoveStackKeepOne(c, dst, src, order[size_t(count - 1)]);
}

int32_t MoveAllButOne(ArmyRef dst, int32_t dstSlot, ArmyRef src, int32_t srcSlot) {
    if (dst.types[dstSlot] == -1) {
        dst.types[dstSlot] = src.types[srcSlot];
        dst.counts[dstSlot] = src.counts[srcSlot] - 1;
        src.counts[srcSlot] = 1;
        return 1;
    }
    if (dst.types[dstSlot] == src.types[srcSlot]) {
        dst.counts[dstSlot] = src.counts[srcSlot] - 1 + dst.counts[dstSlot];
        src.counts[srcSlot] = 1;
        return 1;
    }
    return 0;
}

void Exchange(ArmyRef a, int32_t i, ArmyRef b, int32_t j) {
    const int32_t t = a.types[i];
    a.types[i] = b.types[j];
    b.types[j] = t;
    const int32_t n = a.counts[i];
    a.counts[i] = b.counts[j];
    b.counts[j] = n;
}

int32_t Dispatch(Context& c, int32_t modifiers, ArmyRef army, int32_t slot, const ArmyRef* other, int32_t ownerHero,
                 int32_t current) {
    if (!army.types) return 0;
    const auto ctrlAlt = [&]() -> int32_t {  // LAB_010ca0cb
        if (modifiers != kCtrlAlt) return 0;
        if (!other) return 0;
        if (slot == -1) {
            if (ownerHero == -1)
                MoveAll(c, *other, army);
            else
                MoveAllKeepOne(c, *other, army, current);
        } else if (ownerHero == -1) {
            MoveStack(c, *other, army, slot);
        } else {
            MoveStackKeepOne(c, *other, army, slot);
        }
        return 1;
    };
    if (slot == -1) return ctrlAlt();
    switch (modifiers) {
    case kShift: return c.mode1 ? SplitHalf(army, slot) : SplitEven(army, slot);
    case kCtrl:
        if (army.counts[slot] == 1) {
            int32_t into = -1;
            for (int32_t i = 0; i < kSlots; ++i)
                if (i != slot && army.types[i] == army.types[slot] && army.counts[i] > 1) {
                    into = i;
                    break;
                }
            if (into != -1) Merge(army, slot, into);
            return 1;
        }
        return SplitOne(army, slot);
    case kCtrlShift:
        while (SplitOne(army, slot) == 1) {
        }
        return 1;
    case kCtrlAltShift:
        if (other) {
            if (ownerHero == -1)
                MoveAll(c, *other, army);
            else
                MoveAllKeepOne(c, *other, army, slot);
            return 1;
        }
        return 0;  // HD falls into its default arm: 0x25 is neither 0x20, 0x21 nor 0x24
    case kAlt: return Gather(army, slot);
    case kAltShift: {
        if (army.types[slot] == -1) return 0;
        const int32_t stacks = ownerHero == -1 ? 2 : NumArmies(army);
        if (stacks > 1 && c.askDismiss && c.askDismiss()) {
            const game::Doing doing(game::Did::kDismissStack, ownerHero);
            army.types[slot] = -1;
            army.counts[slot] = 0;
        }
        return 1;
    }
    default: return ctrlAlt();
    }
}

}  // namespace h3::town::hdqam
