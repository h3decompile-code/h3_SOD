// The shaders of HD Mod's filters against the same steps on the processor (which are compared with HD's own code in
// hd_diff_scale.cpp), on Windows' software device.
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <random>
#include <string>
#include <vector>

#include "app/gpu_scale.h"
#include "test.h"

namespace {
// Slanted figures, gradients and noise of a few colours, one beside another.
std::vector<uint32_t> Picture(int w, int h) {
    std::mt19937 rnd(5);
    const uint32_t colours[] = {0x204010, 0x2a4818, 0xd0c090, 0x801020, 0x1030a0, 0xffffff};
    std::vector<uint32_t> p;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int part = x * 3 / w;
            p.push_back(part == 0   ? colours[((x + y) / 5 + (x * 3 + y) / 13) % 6]
                        : part == 1 ? colours[rnd() % 6]
                                    : uint32_t(x * 255 / w) << 16 | uint32_t(y * 255 / h) << 8 | uint32_t((x ^ y) & 31) * 8);
        }
    return p;
}
}  // namespace

TEST(HdScale_Shaders) {
    const app::Size in{150, 80}, out{235, 125};
    const std::vector<uint32_t> picture = Picture(in.w, in.h);
    for (int filter = 0; filter < app::kHdFilters; ++filter) {
        std::string error;
        const std::vector<uint32_t> shader = app::GpuScalePicture(true, filter, picture, in, out, error);
        if (shader.empty() && error == "no device") SKIP("no software Direct3D device");
        if (shader.empty()) return test::Fail(__FILE__, __LINE__, "filter " + std::to_string(filter) + ": " + error);
        const std::vector<uint32_t> own = app::HdScale(filter, picture, in.w, in.h, out.w, out.h);
        int differ = 0;
        for (size_t i = 0; i < own.size(); ++i) differ += own[i] != shader[i];
        // The shader's brightness has 24 bits of a number to HD's 53: a tie may fall the other way.
        if (differ > int(own.size()) / 1000)
            test::Fail(__FILE__, __LINE__, "filter " + std::to_string(filter) + ": " + std::to_string(differ) + " of " +
                                               std::to_string(own.size()) + " pixels differ");
    }
}
