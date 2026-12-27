#pragma once
// HD Mod's costumes (HD.UI.Suits, plugin HD.Suits of HD_SOD.dll): nine remembered sets of worn artifacts, the same for
// all heroes and kept until the game is closed.
//  - Ctrl + 1..9 in the hero screen (key down): what the hero wears is remembered (0x010afc50);
//  - 1..9 in the hero screen (key up) and on the adventure map (key down): the set is put on (0x010afcd0): its
//    artifacts are taken from the hero's body and backpack, everything else worn goes to the backpack. With the left
//    Shift what the set leaves free keeps the hero's own artifacts;
//  - 0: what was worn before the last change comes back.
// A set that was never remembered is empty: everything is taken off. The war machines, the catapult and the spell book
// (slots 13..17) are left alone.
#include <array>
#include <cstdint>

#include "h3/game/hero_state.h"

namespace h3::game {

inline constexpr int kHdSuits = 10, kHdSuitBefore = 9;           // the tenth: before the last change (the key 0)
inline constexpr int32_t kHdSuitKeyFirst = 2, kHdSuitKeyLast = 11;  // scan codes of 1..9 and 0

struct HdSuitStore {  // 0x01119298, 0x98 bytes each
    std::array<std::array<HeroArtifact, kArtifactSlotCount>, kHdSuits> suits;
    HdSuitStore();
    void Remember(int suit, const HeroState& h);
    // false: an artifact id the port does not reproduce was worn.
    bool Wear(int suit, HeroState& h, bool freeSlotsToBackpack, const HeroTables& t, const HeroWorld& w);
};
HdSuitStore& HdSuitsState();
// The set of a key, -1 for another key.
int HdSuitOfKey(int32_t scanCode);

}  // namespace h3::game
