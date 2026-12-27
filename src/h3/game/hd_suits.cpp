#include "h3/game/hd_suits.h"

#include <algorithm>

#include "h3/game/hero_level.h"

namespace h3::game {
namespace {

// The slots a set holds, in HD's order.
constexpr int kLastBeforeMachines = 12, kLastMisc = 18;
constexpr auto kSlots = [] {
    std::array<int, kLastBeforeMachines + 2> slots{};
    for (int i = 0; i <= kLastBeforeMachines; ++i) slots[size_t(i)] = i;
    slots.back() = kLastMisc;
    return slots;
}();

bool Same(const HeroArtifact& a, const HeroArtifact& b) { return a.id == b.id && a.extra == b.extra; }
const HeroArtifact kEmpty{-1, 0};

}  // namespace

HdSuitStore& HdSuitsState() {
    static HdSuitStore s;
    return s;
}

int HdSuitOfKey(int32_t scanCode) {
    return scanCode >= kHdSuitKeyFirst && scanCode <= kHdSuitKeyLast ? int(scanCode - kHdSuitKeyFirst) : -1;
}

HdSuitStore::HdSuitStore() {
    for (auto& suit : suits) suit.fill(kEmpty);
}

void HdSuitStore::Remember(int suit, const HeroState& h) {
    for (int slot : kSlots) suits[size_t(suit)][size_t(slot)] = h.bodyArtifacts[slot];
}

bool HdSuitStore::Wear(int suit, HeroState& h, bool freeSlotsToBackpack, const HeroTables& t, const HeroWorld& w) {
    std::array<HeroArtifact, kArtifactSlotCount> worn;
    std::copy(std::begin(h.bodyArtifacts), std::end(h.bodyArtifacts), worn.begin());
    if (suit < kHdSuitBefore)
        for (int slot : kSlots)
            if (!Same(suits[size_t(suit)][size_t(slot)], h.bodyArtifacts[slot])) {
                Remember(kHdSuitBefore, h);
                break;
            }
    bool known = true;
    for (int slot : kSlots)
        if (h.bodyArtifacts[slot].id != -1) known &= RemoveArtifact(h, slot, t);
    for (int slot : kSlots) {
        // A copy: the key 0 wears the set the lines above have just not touched.
        const HeroArtifact want = suits[size_t(suit)][size_t(slot)];
        if (want.id == -1) continue;
        const auto had = std::find_if(std::begin(kSlots), std::end(kSlots),
                                      [&](int s) { return Same(want, worn[size_t(s)]); });
        if (had != std::end(kSlots)) {
            if (EquipArtifact(h, worn[size_t(*had)], slot, t, w)) worn[size_t(*had)] = kEmpty;
            continue;
        }
        const auto packed = std::find_if(std::begin(h.backpack), std::end(h.backpack),
                                         [&](const HeroArtifact& a) { return Same(want, a); });
        if (packed != std::end(h.backpack) && EquipArtifact(h, *packed, slot, t, w)) {
            *packed = kEmpty;
            --h.backpackCount;
        }
    }
    for (int slot : kSlots) {
        const HeroArtifact& a = worn[size_t(slot)];
        if (a.id == -1) continue;
        if (freeSlotsToBackpack) {
            if (AddToBackpack(h, a) != 1 && !EquipArtifact(h, a, slot, t, w)) EquipArtifact(h, a, -1, t, w);
        } else if (!EquipArtifact(h, a, slot, t, w) && !EquipArtifact(h, a, -1, t, w)) {
            AddToBackpack(h, a);
        }
    }
    // 0x01005940: the backpack without gaps.
    const auto end = std::stable_partition(std::begin(h.backpack), std::end(h.backpack),
                                           [](const HeroArtifact& a) { return a.id != -1; });
    std::fill(end, std::end(h.backpack), kEmpty);
    return known;
}

}  // namespace h3::game
