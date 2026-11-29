#include "h3/core/random.h"

namespace h3 {

int Random::Range(int min, int max) {
    if (max == min) return max;
    if (max < min) return min;
    const int span = int(uint32_t(max) - uint32_t(min) + 1u);
    if (span == 0) return min;  // division by zero in the original
    return int(uint32_t(Next() % span) + uint32_t(min));
}

int MultiplayerRandom(Random& rng, int min, int max, bool network, uint32_t (*timeMs)()) {
    if (!network) return rng.Range(min, max);
    if (max == min) return max;
    if (max < min) return min;
    const uint32_t span = uint32_t(max) - uint32_t(min) + 1u;
    if (span == 0) return min;
    return int(timeMs() % span + uint32_t(min));
}

}  // namespace h3
