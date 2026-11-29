// The game window's blit (app::Platform::Present, robAppBlit GOG 0x5ffe70): only the rectangle the game updates
// reaches the display; what the game drew into the buffer outside it stays unseen until a later blit covers it, as with
// the original's back buffer and primary surface. A hand playtest of 2026-11-20 saw every stack, the obstacles and
// the grid vanish while a unit attacked: powEffect's drawFrame had redrawn the bare background into the whole buffer
// and the stacks only inside the effect's extent, then updated only the extent, and Present showed the whole buffer.
// No image function is run here: the host has no counterpart in the image to call (the stands record the rectangles).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "app/platform.h"
#include "test.h"

TEST(Diff_HostPresentRect) {
    app::Platform p;
    p.headless = true;
    int presents = 0;
    p.presented = [&presents](int, int, int, int) { ++presents; };
    constexpr int W = app::Platform::kWidth, H = app::Platform::kHeight;
    uint16_t* buf = p.Pixels();
    // What the display holds after each blit, kept by the test the way the primary surface does.
    std::vector<uint16_t> shown(size_t(W) * H, 0);
    std::mt19937 r(0x5ffe70);
    int bad = 0, cases = 0;
    for (int it = 0; it < 400 && bad < 10; ++it) {
        // The game draws something anywhere (a whole-screen background now and then, as drawBackground does)...
        const uint16_t color = uint16_t(r());
        if (r() % 3 == 0) {
            for (size_t k = 0; k < shown.size(); ++k) buf[k] = color;
        } else {
            const int x = int(r() % W), y = int(r() % H), w = int(r() % 200), h = int(r() % 200);
            for (int yy = y; yy < y + h && yy < H; ++yy)
                for (int xx = x; xx < x + w && xx < W; ++xx) buf[size_t(yy) * W + size_t(xx)] = color;
        }
        // ... and blits a rectangle: the whole screen, a part, one hanging over the edges, an empty one; or the pointer
        // moves (a refresh takes nothing from the buffer).
        const int kind = int(r() % 6);
        if (kind == 0) {
            p.Refresh();
        } else {
            int l = int(r() % (W + 40)) - 20, t = int(r() % (H + 40)) - 20;
            int rr = l + int(r() % 400), bb = t + int(r() % 300);
            if (kind == 1) l = 0, t = 0, rr = W, bb = H;
            if (kind == 2) rr = l;  // empty
            p.Present(l, t, rr, bb);
            for (int y = t < 0 ? 0 : t; y < (bb > H ? H : bb); ++y)
                for (int x = l < 0 ? 0 : l; x < (rr > W ? W : rr); ++x)
                    shown[size_t(y) * W + size_t(x)] = buf[size_t(y) * W + size_t(x)];
        }
        ++cases;
        if (std::memcmp(p.Frame().data(), shown.data(), shown.size() * 2) != 0) {
            size_t k = 0;
            while (p.Frame()[k] == shown[k]) ++k;
            test::Fail(__FILE__, __LINE__,
                       "step " + std::to_string(it) + " kind " + std::to_string(kind) + ": the display at (" +
                           std::to_string(k % W) + "," + std::to_string(k / W) + ") is " +
                           std::to_string(p.Frame()[k]) + ", the blitted surface " + std::to_string(shown[k]));
            ++bad;
        }
    }
    std::printf("  %d steps, %d presents\n", cases, presents);
    CHECK_EQ(bad, 0);
}
