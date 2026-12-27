#pragma once
// The HD stand's H3_HD_ARMY_BIAS (block A5, SoD_SP's QCoverflow): now and then an army whose AI value passes 2^31 - 1
// (armyGroup::getAIValue wraps negative; the quick battle's totals and attacks too) or a stack with a negative count.
// Only on the HD stand (H3_HD_STAND) and only with the variable set: the GOG run's random streams are unchanged (the
// generator is drawn from only when the bias is on).
#include <cstdint>
#include <cstdlib>

namespace hdbias {

inline bool ArmyBias() {
#ifdef H3_HD_STAND
    static const bool on = std::getenv("H3_HD_ARMY_BIAS") != nullptr;
    return on;
#else
    return false;
#endif
}

// H3_HD_REPLAY_BIAS (block A7): records with a player byte outside 0..7 in the end-to-end games' replays.
inline bool ReplayBias() {
#ifdef H3_HD_STAND
    static const bool on = std::getenv("H3_HD_REPLAY_BIAS") != nullptr;
    return on;
#else
    return false;
#endif
}

// The Azure Dragon (AI value 78845): 27237 or more of them pass 2^31 - 1 in one stack.
constexpr int32_t kAzureDragon = 132;
constexpr int32_t kWrapsOneStack = 27237;

// One army of `slots` slots, in place: in one case of `every` a slot gets Azure Dragons whose value wraps (one stack
// past 2^31 - 1; two stacks that pass it together; two that each wrap, so the sum comes back positive) or, with
// `negatives`, a stack of the slot's type gets a negative count. Returns whether the army was changed.
template <class Rng>
bool BiasArmy(int32_t* types, int32_t* counts, int slots, Rng& r, bool negatives, uint32_t every = 4) {
    if (!ArmyBias() || r() % every != 0 || slots < 2) return false;
    const int a = int(r() % uint32_t(slots));
    const int b = (a + 1 + int(r() % uint32_t(slots - 1))) % slots;
    switch (r() % (negatives ? 4u : 3u)) {
    case 0:  // one stack past 2^31 - 1
        types[a] = kAzureDragon;
        counts[a] = kWrapsOneStack + int32_t(r() % 27000);
        break;
    case 1:  // two stacks that pass it together
        types[a] = types[b] = kAzureDragon;
        counts[a] = kWrapsOneStack / 2 + 1 + int32_t(r() % 6000);
        counts[b] = kWrapsOneStack / 2 + 1 + int32_t(r() % 6000);
        break;
    case 2:  // two stacks that each wrap: the sum wraps twice
        types[a] = types[b] = kAzureDragon;
        counts[a] = kWrapsOneStack + int32_t(r() % 20000);
        counts[b] = kWrapsOneStack + int32_t(r() % 20000);
        break;
    default:  // a negative count
        if (types[a] == -1) types[a] = kAzureDragon;
        counts[a] = -int32_t(1 + r() % (r() % 2 ? 50u : 40000u));
        break;
    }
    return true;
}

}  // namespace hdbias
