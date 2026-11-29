// The pure parts of h3_game's GPU output (src/app/gpu_layout): the settings, the letterboxed viewport, the mouse
// mapping from window to surface pixels, the pixel conversion.
#include <cstdint>
#include <string>
#include <vector>

#include "app/gpu_layout.h"
#include "test.h"

using namespace app;

TEST(GpuLayout_Settings) {
    std::vector<std::string> w;
    OutputSettings s = ResolveOutputSettings({}, {}, w);
    CHECK(s.mode == OutputMode::kGdi);  // the default stays GDI
    CHECK(s.vsync && s.keepAspect && !s.fullscreen);
    OutputArgs ini, cmd;
    ini.mode = "d3d11";
    ini.filter = "nearest";
    ini.vsync = "off";
    cmd.filter = "Linear";
    cmd.fullscreen = "1";
    s = ResolveOutputSettings(ini, cmd, w);
    CHECK(s.mode == OutputMode::kD3D11);
    CHECK(s.filter == OutputFilter::kLinear);  // the command line wins
    CHECK(!s.vsync && s.fullscreen);
    CHECK(w.empty());
    cmd = {};
    cmd.mode = "vulkan";
    s = ResolveOutputSettings(ini, cmd, w);
    CHECK(s.mode == OutputMode::kD3D11);  // a bad value keeps the ini's
    CHECK_EQ(w.size(), size_t(1));
}

TEST(GpuLayout_Viewport) {
    Viewport v = FitViewport(800, 600, 800, 600, true);
    CHECK(v.x == 0 && v.y == 0 && v.w == 800 && v.h == 600);
    v = FitViewport(1920, 1080, 800, 600, true);  // bars left and right
    CHECK(v.w == 1440 && v.h == 1080 && v.x == 240 && v.y == 0);
    v = FitViewport(1000, 1000, 800, 600, true);  // bars above and below
    CHECK(v.w == 1000 && v.h == 750 && v.x == 0 && v.y == 125);
    v = FitViewport(1920, 1080, 800, 600, false);
    CHECK(v.w == 1920 && v.h == 1080 && v.x == 0 && v.y == 0);
    v = FitViewport(1920, 1080, 1280, 720, true);  // another surface size (the HD surface)
    CHECK(v.w == 1920 && v.h == 1080);
}

TEST(GpuLayout_Mouse) {
    const Viewport v = FitViewport(1920, 1080, 800, 600, true);
    int x = -1, y = -1;
    MapToSurface(v, 800, 600, 240, 0, x, y);
    CHECK(x == 0 && y == 0);
    MapToSurface(v, 800, 600, 240 + 1439, 1079, x, y);
    CHECK(x == 799 && y == 599);
    MapToSurface(v, 800, 600, 240 + 720, 540, x, y);  // the centre
    CHECK(x == 400 && y == 300);
    MapToSurface(v, 800, 600, 10, 500, x, y);  // on the left bar: the left edge
    CHECK(x == 0 && y == 277);
    MapToSurface(v, 800, 600, 1900, -5, x, y);  // right bar, above the window (a captured drag)
    CHECK(x == 799 && y == 0);
    // Each surface pixel is hit by the client points of its own footprint: 1.8 client pixels per texel here.
    for (int sx = 0; sx < 800; ++sx) {
        const int cx = 240 + (sx * 1440 + 1440 / 2) / 800;  // the footprint's centre
        MapToSurface(v, 800, 600, cx, 540, x, y);
        CHECK_EQ(x, sx);
    }
    // 1:1 and 2:1 are exact.
    const Viewport one = FitViewport(800, 600, 800, 600, true), two = FitViewport(1600, 1200, 800, 600, true);
    MapToSurface(one, 800, 600, 123, 456, x, y);
    CHECK(x == 123 && y == 456);
    MapToSurface(two, 800, 600, 247, 913, x, y);
    CHECK(x == 123 && y == 456);
}

TEST(GpuLayout_Convert) {
    const uint16_t p565[4] = {0xf800, 0x07e0, 0x001f, 0xffff};
    uint32_t out[4];
    ConvertRow(p565, SurfaceFormat::kRgb565, 4, out);
    CHECK_EQ(out[0], 0xffff0000u);
    CHECK_EQ(out[1], 0xff00ff00u);
    CHECK_EQ(out[2], 0xff0000ffu);
    CHECK_EQ(out[3], 0xffffffffu);
    const uint16_t p555[2] = {0x7c00, 0x03e0};
    ConvertRow(p555, SurfaceFormat::kRgb555, 2, out);
    CHECK_EQ(out[0], 0xffff0000u);
    CHECK_EQ(out[1], 0xff00ff00u);
    const uint32_t p8888[1] = {0x00123456};
    ConvertRow(p8888, SurfaceFormat::kXrgb8888, 1, out);
    CHECK_EQ(out[0], 0xff123456u);
    CHECK_EQ(BytesPerPixel(SurfaceFormat::kRgb565), 2);
    CHECK_EQ(BytesPerPixel(SurfaceFormat::kXrgb8888), 4);
}
