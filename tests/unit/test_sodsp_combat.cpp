// SoD_SP's combat options of block A1 (h3/mod/options.h): AnchorBug's table of moves and AIMagicMirror's roll with
// SoD_SP's own rand(). The diff tests against the image are the option runs of the ordinary diff tests on the HD stand
// (H3_HD_OPTIONS=AnchorBug=..., AIMagicMirror=...).
#include <cstdint>

#include "h3/mod/options.h"
#include "test.h"

using namespace h3;

namespace {

struct OptionState {
    explicit OptionState(bool anchor, bool loaded = true) {
        mod::Options o;
        o.sodsp.loaded = loaded;
        o.sodsp.anchorBug = anchor;
        mod::Current() = o;
    }
    ~OptionState() {
        mod::Current() = mod::Options{};
        mod::Multiplayer() = false;
    }
};

}  // namespace

// The 40 shapes of handler 0x10002f20's switch: a cell offset and the drawing shift agree (a cell in the anchor's row
// is dx / 44 to the right; one in the row above is 17 back and (dx - 22) / 44 + 1 to the right, the row parity term
// added); the other shapes (and the spell / wall obstacles past 90) are not moved.
TEST(SodSp_AnchorBug_Table) {
    int moved = 0;
    for (int32_t shape = -1; shape < 98; ++shape) {
        mod::AnchorMove m;
        if (!mod::AnchorMoveOf(shape, m)) continue;
        ++moved;
        CHECK(shape >= 5 && shape <= 89);
        if (m.dy == 0) {
            CHECK(!m.parity);
            CHECK_EQ(m.dx, 44 * m.offset);
        } else {
            CHECK_EQ(m.dy, 42);
            CHECK(m.parity);
            CHECK_EQ(m.dx, 44 * (m.offset + 17) - 22);
        }
    }
    CHECK_EQ(moved, 40);
    // Row parity: anchor 40 (row 2) and 57 (row 3) of shape 6 (one row up, 1.5 cells right).
    mod::AnchorMove m;
    CHECK(mod::AnchorMoveOf(6, m));
    CHECK_EQ(mod::AnchorCell(40, m), 25);
    CHECK_EQ(mod::AnchorCell(57, m), 41);
    CHECK(mod::AnchorMoveOf(5, m));
    CHECK_EQ(mod::AnchorCell(57, m), 58);
}

// The option acts in single player with the pack loaded only.
TEST(SodSp_AnchorBug_States) {
    {
        OptionState s(false);
        CHECK(!mod::AnchorBugOn());
    }
    {
        OptionState s(true);
        CHECK(mod::AnchorBugOn());
        mod::Multiplayer() = true;
        CHECK(!mod::AnchorBugOn());
    }
    {
        OptionState s(true, false);
        CHECK(!mod::AnchorBugOn());
    }
}

// SoD_SP's rand() is MSVC's LCG (seed 1: 41, 18467, 6334, ...); the roll redraws 0x7fbc and above and mirrors when
// rand / 327 + 1 is below the chance.
TEST(SodSp_AiMagicMirror_Roll) {
    mod::SodSpRandState() = 1;
    CHECK_EQ(mod::SodSpRand(), 41);
    CHECK_EQ(mod::SodSpRand(), 18467);
    CHECK_EQ(mod::SodSpRand(), 6334);
    mod::SodSpRandState() = 1;
    CHECK(mod::AiMagicMirrorRoll(2));    // 41 / 327 + 1 = 1 < 2
    mod::SodSpRandState() = 1;
    CHECK(!mod::AiMagicMirrorRoll(1));   // 1 < 1 fails: chance 1 never mirrors
    mod::SodSpRandState() = 1;
    mod::SodSpRand();
    CHECK(!mod::AiMagicMirrorRoll(57));  // 18467 / 327 + 1 = 57
    // A seed whose first draw is 0x7fbc or more draws again.
    for (uint32_t seed = 0;; ++seed) {
        mod::SodSpRandState() = seed;
        if (mod::SodSpRand() < 0x7fbc) continue;
        const int second = mod::SodSpRand();
        mod::SodSpRandState() = seed;
        if (second >= 0x7fbc) continue;
        CHECK_EQ(mod::AiMagicMirrorRoll(second / 327 + 2), true);
        break;
    }
    mod::SodSpRandState() = 1;
}

// Block A5, QCoverflow (h3/mod/options.h): negative army values and quick-battle totals and attacks become the
// handlers' constants with the option; the count guard of aiValueOfCombat acts in single player only; the zero-speed
// guard needs only the pack.
TEST(SodSp_QcOverflow_Helpers) {
    {
        OptionState s(false);
        CHECK_EQ(mod::QcOverflowArmyValue(-5), -5);
        CHECK_EQ(mod::QcOverflowTotal(int32_t(0x80000000u)), int32_t(0x80000000u));
        CHECK_EQ(mod::QcOverflowAttack(10, -1), -1);
        CHECK(!mod::QcOverflowKeepCounts());
        CHECK(mod::ZeroSpeedDivisorGuard());  // loaded, no option
    }
    {
        OptionState s(false, false);
        CHECK(!mod::ZeroSpeedDivisorGuard());
    }
    {
        OptionState s(false);
        mod::Current().sodsp.qcOverflow = true;
        CHECK_EQ(mod::QcOverflowArmyValue(0), 0);
        CHECK_EQ(mod::QcOverflowArmyValue(0x7fffffff), 0x7fffffff);
        CHECK_EQ(mod::QcOverflowArmyValue(-1), 0x7ffffe0b);
        CHECK_EQ(mod::QcOverflowArmyValue(int32_t(0x80000000u)), 0x7ffffe0b);
        CHECK_EQ(mod::QcOverflowTotal(-1), 0x7fffffff);
        CHECK_EQ(mod::QcOverflowTotal(7), 7);
        CHECK_EQ(mod::QcOverflowAttack(1, int32_t(0x80000000u)), 0x7fffffff);
        CHECK_EQ(mod::QcOverflowAttack(0, -3), -3);   // the side's total must be above 0
        CHECK_EQ(mod::QcOverflowAttack(-9, -3), -3);
        CHECK(mod::QcOverflowKeepCounts());
        mod::Multiplayer() = true;
        CHECK(!mod::QcOverflowKeepCounts());
        CHECK_EQ(mod::QcOverflowArmyValue(-1), 0x7ffffe0b);  // the others act in multiplayer too
    }
}
