#pragma once
// The game's random number generator: MSVC 6 CRT rand/srand (holdrand state in per-thread data, initial value 1)
// and the game's wrappers. Reference is ENG SoD 3.2 HD (RUS in parentheses): srand 0x61841f (0x6174af),
// rand 0x61842c (0x6174bc), random in a range 0x50c7c0 (0x50b0f0), MultiplayerRandom 0x50b3c0 (0x50b090).
#include <cstdint>

namespace h3 {

class Random;

// An observer of every draw and seed (the diff stand's RNG trace, tests/difftest/rng_trace.h). Null in the game: each
// draw then costs one load. `caller` is the return address into the code that drew (the function that called Range,
// or the one Next / Seed is inlined into).
struct RandomObserver {
    virtual void Drawn(const Random& rng, bool ranged, int lo, int hi, int result, const void* caller) = 0;
    virtual void Seeded(const Random& rng, uint32_t seed, const void* caller) = 0;
};

class Random {
public:
    static RandomObserver* observer;
    // The recording of a game (app/recorder.h) and its repeat: the draws that only choose what is shown or heard and
    // whose number depends on the frame rate come from here (h3/mod/hdplus.h ShownStream, SafeStream; ForShow). Null in a
    // normal game: they come from the game's generator, as in the original.
    static Random* shown;
    static Random& ForShow(Random& game) { return shown ? *shown : game; }

    // srand: holdrand = seed.
    void Seed(uint32_t seed) {
        state_ = seed;
        if (observer) NotifySeed(seed);
    }
    uint32_t State() const { return state_; }

    // rand: holdrand = holdrand * 214013 + 2531011; the result is (holdrand >> 16) & 0x7fff.
    int Next() {
        const int r = Step();
        if (observer) NotifyNext(r);
        return r;
    }

    // 0x50c7c0: max == min -> max; max < min -> min (rand is not called); otherwise rand() % (max - min + 1) + min
    // (signed remainder, 32-bit arithmetic). A range wider than 2^32 - 1 (max - min + 1 == 0) is a division by zero in
    // the original; here min is returned.
    int Range(int min, int max);
    // Range for a wrapper of ours (MultiplayerRandom): the observer sees the wrapper's caller.
    int RangeFor(int min, int max, const void* caller);

private:
    int Step() {
        state_ = state_ * 214013u + 2531011u;
        return int((state_ >> 16) & 0x7fff);
    }
#if defined(_MSC_VER)
    __declspec(noinline)
#endif
    void NotifyNext(int r);
#if defined(_MSC_VER)
    __declspec(noinline)
#endif
    void NotifySeed(uint32_t seed);

    uint32_t state_ = 1;
};

// 0x50b3c0: with network (u8 [0x69959c] != 0), timeMs() (timeGetTime) is used instead of rand and the remainder is
// unsigned; otherwise the same as Random::Range.
int MultiplayerRandom(Random& rng, int min, int max, bool network, uint32_t (*timeMs)());

// appWndProc GOG 0x4f7c00's WM_CREATE seeds the generator with srand(GameTime::get()) (timeGetTime) at the window's
// creation, after earlySetup (whose draws it discards). The seed a game window starts with: the clock, or a fixed
// seed (h3_game --seed N) for repeatable runs.
inline uint32_t StartupSeed(bool fixed, uint32_t fixedSeed, uint32_t (*clock)()) { return fixed ? fixedSeed : clock(); }

}  // namespace h3
