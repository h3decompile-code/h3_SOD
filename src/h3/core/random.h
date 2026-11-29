#pragma once
// The game's random number generator: MSVC 6 CRT rand/srand (holdrand state in per-thread data, initial value 1)
// and the game's wrappers. Reference is ENG SoD 3.2 HD (RUS in parentheses): srand 0x61841f (0x6174af),
// rand 0x61842c (0x6174bc), random in a range 0x50c7c0 (0x50b0f0), MultiplayerRandom 0x50b3c0 (0x50b090).
#include <cstdint>

namespace h3 {

class Random {
public:
    // srand: holdrand = seed.
    void Seed(uint32_t seed) { state_ = seed; }
    uint32_t State() const { return state_; }

    // rand: holdrand = holdrand * 214013 + 2531011; the result is (holdrand >> 16) & 0x7fff.
    int Next() {
        state_ = state_ * 214013u + 2531011u;
        return int((state_ >> 16) & 0x7fff);
    }

    // 0x50c7c0: max == min -> max; max < min -> min (rand is not called); otherwise rand() % (max - min + 1) + min
    // (signed remainder, 32-bit arithmetic). A range wider than 2^32 - 1 (max - min + 1 == 0) is a division by zero in
    // the original; here min is returned.
    int Range(int min, int max);

private:
    uint32_t state_ = 1;
};

// 0x50b3c0: with network (u8 [0x69959c] != 0), timeMs() (timeGetTime) is used instead of rand and the remainder is
// unsigned; otherwise the same as Random::Range.
int MultiplayerRandom(Random& rng, int min, int max, bool network, uint32_t (*timeMs)());

}  // namespace h3
