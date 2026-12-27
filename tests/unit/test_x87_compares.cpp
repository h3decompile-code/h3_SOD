// Compares the original makes on the x87 stack with the product unrounded (53-bit precision control), where a float
// computation would round onto the other side.
#include "h3/adv/ai_town_visit.h"
#include "h3/campaign/score.h"
#include "h3/ui/combat/combat_screen.h"
#include "test.h"

#include <cstdio>
#include <random>

// DI-Q7-1: buySpecialBuilding's Dungeon test, cost 1021 against a value of experience of 1.021f: the exact product
// 1021.0000276 is above the cost (the original buys), the float product rounds to 1021.0f (a float compare would not).
TEST(X87_BuySpecialBuildingExperience) {
    const float ratio = 1.021f;
    CHECK(ratio * 1000.0f == 1021.0f);  // the float rounding the original does not do
    CHECK(h3::adv::ExperienceWorthCost(1021, 1000.0f, ratio));
    CHECK(!h3::adv::ExperienceWorthCost(1022, 1000.0f, ratio));
    // Stronghold / Fortress: a level's increment of 1000 at 0.509f (509.0000033 exact, 509.0f in float).
    CHECK(h3::adv::ExperienceWorthCost(509, 1000.0f, 0.509f));
    CHECK(!h3::adv::ExperienceWorthCost(510, 1000.0f, 0.509f));
}

// DI-Q7-10: showCongrats' rating on Hard. The factor 1.3f is 1.2999999523: the x87 product 129.99999523 truncates to
// 129, the float product rounds to 130.0f.
TEST(X87_CongratsRating) {
    h3::campaign::ScoreConstants k;
    k.difficultyFactors = {0.8f, 1.0f, 1.3f, 1.6f, 2.0f};
    CHECK(int(k.difficultyFactors[2] * 100.0f) == 130);  // the float rounding the original does not do
    CHECK(h3::campaign::DifficultyRating(2, k) == std::optional<int32_t>(129));
    CHECK(h3::campaign::DifficultyRating(0, k) == std::optional<int32_t>(80));
    CHECK(h3::campaign::DifficultyRating(1, k) == std::optional<int32_t>(100));
    CHECK(h3::campaign::DifficultyRating(4, k) == std::optional<int32_t>(200));
    CHECK(!h3::campaign::DifficultyRating(5, k));
    CHECK(!h3::campaign::DifficultyRating(-1, k));
}

// DI-Q8-4: resetBoltAngle's distorted angle (GOG 0x5a537c..0x5a53bc) against the x87 sequence of the asm: the average
// distortion as an int then a float, the wobble (2.5 - progress) / 2.0 * avg stored as a float before the angle is
// added. Kept as a double the wobble gives a one-ulp different angle for some inputs (counted: the case matters).
TEST(X87_BoltDistortedAngle) {
    std::mt19937 r(0x5a5260);
    int differsFromDouble = 0, cases = 0;
    for (int i = 0; i < 200000; ++i) {
        const float angle = float(std::uniform_real_distribution<double>(-3.2, 3.2)(r));
        const float progress = i % 7 == 0 ? 0.0f : float(std::uniform_real_distribution<double>(0.0, 1.0)(r));
        const int32_t mn = int32_t(r() % 2001) - 1000, mx = int32_t(r() % 2001) - 1000;
        if ((mn + mx) / 200 == 0) continue;
        ++cases;
        const float ours = h3::ui::DistortedBoltAngle(angle, progress, mn, mx);
        const float avg = float((mn + mx) / 200);
        const float viaDouble = float(double(angle) + (2.5 - double(progress)) / 2.0 * double(avg));
        differsFromDouble += ours != viaDouble;
#if defined(_M_IX86)
        int32_t avgInt = (mn + mx) / 200;
        float avgF = 0, tmp = 0, out = 0;
        static const double k25 = 2.5, k2 = 2.0;  // .rdata 0x642338 / 0x63ac40
        float a = angle, p = progress;
        __asm {
            fild avgInt
            fstp avgF
            fld p
            fsubr k25
            fdiv k2
            fmul avgF
            fstp tmp
            fld a
            fadd tmp
            fstp out
        }
        if (ours != out) {
            CHECK(ours == out);
            break;
        }
#endif
    }
    std::printf("  bolt angles with a distortion: %d, differing from the double wobble %d\n", cases, differsFromDouble);
    CHECK(cases > 100000);
    CHECK(differsFromDouble > 0);
}
