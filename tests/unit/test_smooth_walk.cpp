// The smooth walk and scrolling of HD Mod's OpenGL output (h3/ui/advmap/adv_control.h).
#include <vector>

#include "h3/ui/advmap/adv_control.h"
#include "test.h"

// HD_VGL.dll 0x600098d0 (the numbers from its loop, by hand): 60 Hz, 17 ms, the speed of 8 pixels in 50 ms.
TEST(HdSmoothWalk_Steps) {
    namespace am = h3::ui::advmap;
    am::AdvMapView v;
    am::AdvMapWorld w;
    w.completeDrawEnabled = 0;  // only the places are looked at
    uint32_t now = 0;
    std::vector<int> xs, ys;
    w.updateScreen = [&](int, int, int, int) { xs.push_back(v.scrollX), ys.push_back(v.scrollY); };
    am::WalkHost host;
    host.time = [&] { return now; };
    host.delayTil = [&](uint32_t until) { now = until; };
    host.smoothPeriod = 17;
    am::WalkFrames(v, w, host, 1, 2, 1, 0);
    CHECK((xs == std::vector<int>{30, 27, 24, 22, 19, 16, 13, 11, 8, 5, 3, 0}));
    CHECK_EQ(int(now), 12 * 17);
    CHECK(v.scrollX == 0 && v.scrollY == 0 && !v.heroMoving);
    // Up and to the left: the other side of the rounding.
    xs.clear(), ys.clear(), now = 0;
    am::WalkFrames(v, w, host, 3, 7, -1, -1);
    CHECK((xs == std::vector<int>{-26, -21, -15, -10, -4, 0}));
    CHECK(xs == ys);
    // The original's steps without it.
    xs.clear(), ys.clear(), now = 0, host.smoothPeriod = 0;
    am::WalkFrames(v, w, host, 1, 2, 1, 0);
    CHECK((xs == std::vector<int>{24, 16, 8, 0}));
    CHECK_EQ(int(now), 200);
}
