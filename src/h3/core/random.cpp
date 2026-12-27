#include "h3/core/random.h"

#if defined(_MSC_VER)
#include <intrin.h>
#define H3_RETURN_ADDRESS() _ReturnAddress()
#else
#define H3_RETURN_ADDRESS() __builtin_return_address(0)
#endif

namespace h3 {

RandomObserver* Random::observer = nullptr;
Random* Random::shown = nullptr;

void Random::NotifyNext(int r) { observer->Drawn(*this, false, 0, 0, r, H3_RETURN_ADDRESS()); }
void Random::NotifySeed(uint32_t seed) { observer->Seeded(*this, seed, H3_RETURN_ADDRESS()); }

int Random::RangeFor(int min, int max, const void* caller) {
    if (max == min) return max;
    if (max < min) return min;
    const int span = int(uint32_t(max) - uint32_t(min) + 1u);
    if (span == 0) return min;  // division by zero in the original
    const int r = Step();
    if (observer) observer->Drawn(*this, true, min, max, r, caller);
    return int(uint32_t(r % span) + uint32_t(min));
}

int Random::Range(int min, int max) { return RangeFor(min, max, H3_RETURN_ADDRESS()); }

int MultiplayerRandom(Random& rng, int min, int max, bool network, uint32_t (*timeMs)()) {
    // Inlined here: GameTime::get GOG 0x4f82e0 is the caller's timeMs (timeGetTime), read once in the network arm below
    if (!network) return rng.RangeFor(min, max, H3_RETURN_ADDRESS());
    if (max == min) return max;
    if (max < min) return min;
    const uint32_t span = uint32_t(max) - uint32_t(min) + 1u;
    if (span == 0) return min;
    return int(timeMs() % span + uint32_t(min));
}

}  // namespace h3
