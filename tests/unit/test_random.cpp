// The game's generator at startup (h3/core/random.h StartupSeed): appWndProc GOG 0x4f7c00's WM_CREATE seeds it from the
// clock, so two sessions differ; h3_game --seed N fixes the seed, so two runs with one seed draw the same.
#include "h3/core/random.h"
#include "test.h"

namespace {
uint32_t ClockOne() { return 1; }
uint32_t ClockTwo() { return 2; }

// One session's first draws after the window's seed.
h3::Random Session(bool fixed, uint32_t seed, uint32_t (*clock)()) {
    h3::Random rng;
    rng.Seed(h3::StartupSeed(fixed, seed, clock));
    for (int i = 0; i < 10; ++i) rng.Range(1, 100);
    return rng;
}
}  // namespace

TEST(Random_StartupSeed) {
    // The clock: other clock, other state.
    CHECK(Session(false, 0, &ClockOne).State() != Session(false, 0, &ClockTwo).State());
    // --seed 7 twice (whatever the clock says): equal states.
    CHECK_EQ(Session(true, 7, &ClockOne).State(), Session(true, 7, &ClockTwo).State());
    CHECK(Session(true, 7, &ClockOne).State() != Session(true, 8, &ClockOne).State());
    // A seeded generator is no longer the unseeded one (holdrand 1).
    h3::Random unseeded;
    for (int i = 0; i < 10; ++i) unseeded.Range(1, 100);
    CHECK(Session(true, 7, &ClockOne).State() != unseeded.State());
}
