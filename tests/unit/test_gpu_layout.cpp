// The pure parts of h3_game's GPU output (src/app/gpu_layout): the settings, the letterboxed viewport, the mouse
// mapping from window to surface pixels, the pixel conversion.
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "app/gpu_layout.h"
#include "app/graphics_model.h"
#include "app/system_cursor.h"
#include "h3/mod/mod_ini.h"
#include "h3/ui/layout.h"
#include "test.h"

using namespace app;

TEST(GpuLayout_Settings) {
    std::vector<std::string> w;
    OutputSettings s = ResolveOutputSettings({}, {}, w);
    CHECK(s.mode == OutputMode::kGdi);  // the default stays GDI
    CHECK(s.vsync && !s.fps && !s.Fullscreen());
    OutputArgs ini, cmd;
    ini.mode = "d3d11";
    ini.filter = "nearest";
    ini.vsync = "off";
    cmd.filter = "Linear";
    cmd.fullscreen = "1";
    s = ResolveOutputSettings(ini, cmd, w);
    CHECK(s.mode == OutputMode::kD3D11);
    CHECK(s.filter == OutputFilter::kLinear);  // the command line wins
    CHECK(!s.vsync && s.Fullscreen());
    CHECK(w.empty());
    for (int i = 0; i < kOutputFilters; ++i) {  // every filter's name reads back as itself
        OutputSettings one;
        one.filter = OutputFilter(i);
        std::string error;
        for (const auto& [key, value] : OutputIniValues(one))
            if (key == "Filter") CHECK(ApplyOutputOption(s, "filter", value, error) && s.filter == one.filter);
        CHECK(NextFilter(NextFilter(one.filter, 1), -1) == ListedFilter(one.filter));
        // from the ini file: the one of the list most like it; the command line's stays
        OutputArgs file, line;
        for (const auto& [key, value] : OutputIniValues(one))
            if (key == "Filter") file.filter = line.filter = value;
        std::vector<std::string> none;
        CHECK(ResolveOutputSettings(file, {}, none).filter == ListedFilter(one.filter));
        CHECK(ResolveOutputSettings({}, line, none).filter == one.filter && none.empty());
    }
    CHECK(NextFilter(HdOutputFilter(8), 1) == OutputFilter::kNearest && NextFilter(OutputFilter::kNearest, -1) == HdOutputFilter(8));
    CHECK(NextFilter(OutputFilter::kNearest, 1) == OutputFilter::kSharp && NextFilter(OutputFilter::kSharp, 1) == OutputFilter::kLinear);
    for (const int bilinear : {1, 2, 3}) CHECK(ListedFilter(HdOutputFilter(bilinear)) == HdOutputFilter(2));
    for (const int redrawn : {4, 5, 6, 7, 8, 9, 10, 11}) CHECK(ListedFilter(HdOutputFilter(redrawn)) == HdOutputFilter(8));
    CHECK(HdFilterNumber(HdOutputFilter(7)) == 7 && IsHdFilter(HdOutputFilter(1)) && !IsHdFilter(OutputFilter::kSharp));
    cmd = {};
    cmd.mode = "vulkan";
    s = ResolveOutputSettings(ini, cmd, w);
    CHECK(s.mode == OutputMode::kD3D11);  // a bad value keeps the ini's
    CHECK_EQ(w.size(), size_t(1));
}

TEST(GpuLayout_Viewport) {
    Viewport v = FitViewport(800, 600, 800, 600);
    CHECK(v.x == 0 && v.y == 0 && v.w == 800 && v.h == 600);
    v = FitViewport(1920, 1080, 800, 600);  // bars left and right
    CHECK(v.w == 1440 && v.h == 1080 && v.x == 240 && v.y == 0);
    v = FitViewport(1000, 1000, 800, 600);  // bars above and below
    CHECK(v.w == 1000 && v.h == 750 && v.x == 0 && v.y == 125);
    v = FitViewport(1920, 1080, 1280, 720);  // another surface size (the HD surface)
    CHECK(v.w == 1920 && v.h == 1080);
}

TEST(GpuLayout_Mouse) {
    const Viewport v = FitViewport(1920, 1080, 800, 600);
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
    const Viewport one = FitViewport(800, 600, 800, 600), two = FitViewport(1600, 1200, 800, 600);
    MapToSurface(one, 800, 600, 123, 456, x, y);
    CHECK(x == 123 && y == 456);
    MapToSurface(two, 800, 600, 247, 913, x, y);
    CHECK(x == 123 && y == 456);
}

// Drawn in whole pixels, every point of the window shows the pixel a click there means.
TEST(GpuLayout_ScaleNearest) {
    const int sizes[][4] = {{800, 600, 1200, 900}, {867, 600, 1300, 900}, {1000, 750, 1500, 1125}, {800, 600, 1600, 1200}, {800, 600, 640, 480}, {7, 5, 7, 5}};
    for (const auto& s : sizes) {
        const int w = s[0], h = s[1], toW = s[2], toH = s[3];
        std::vector<uint32_t> from(size_t(w) * size_t(h)), to(size_t(toW) * size_t(toH));
        std::vector<uint16_t> from16(from.size()), to16(size_t(toW + 1) * size_t(toH));
        for (size_t i = 0; i < from.size(); ++i) from[i] = uint32_t(i), from16[i] = uint16_t(i * 40503u);
        app::ScaleNearest(from.data(), w, h, w * 4, 4, to.data(), toW, toH, toW * 4);
        app::ScaleNearest(from16.data(), w, h, w * 2, 2, to16.data(), toW, toH, (toW + 1) * 2);
        int wrong = 0;
        for (int y = 0; y < toH; ++y)
            for (int x = 0; x < toW; ++x) {
                int sx = 0, sy = 0;
                MapToSurface({0, 0, toW, toH}, w, h, x, y, sx, sy);
                const size_t want = size_t(sy) * size_t(w) + size_t(sx);
                wrong += to[size_t(y) * size_t(toW) + size_t(x)] != want || to16[size_t(y) * size_t(toW + 1) + size_t(x)] != from16[want];
            }
        CHECK_EQ(wrong, 0);
    }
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

TEST(GpuLayout_SizeText) {
    Size s;
    CHECK(ParseSize("1024x768", s) && s == (Size{1024, 768}));
    CHECK(ParseSize("1707X1067", s) && SizeText(s) == "1707x1067");
    for (const char* bad : {"", "1024", "640x480", "4001x3000", "1024x768x2", "x", "-800x600", "800x600 pixels"})
        CHECK(!ParseSize(bad, s));
    CHECK(s == (Size{1707, 1067}));  // a bad text changes nothing
}

namespace {
Desktop DesktopOf(Size monitor, int dpi) { return {monitor, {monitor.w - 20, monitor.h - 80}, dpi}; }
}  // namespace

TEST(GpuLayout_Scale) {
    CHECK(ScaleText(1000) == "1" && ScaleText(1500) == "1.5" && ScaleText(1050) == "1.05" && ScaleText(2083) == "2.083");
    int scale = 7;
    CHECK(ParseScale("1.5", scale) && scale == 1500 && ParseScale("1,25", scale) && scale == 1250 && ParseScale("2", scale) && scale == 2000);
    for (const char* bad : {"", "0.5", "11", "big", "1.5x", "nan"}) CHECK(!ParseScale(bad, scale));
    CHECK_EQ(scale, 2000);
    CHECK(GameSize({2560, 1600}, 1500) == (Size{1707, 1067}));  // HD Mod's full screen on such a desktop at 150%
    CHECK(GameSize({1920, 1080}, 1250) == (Size{1536, 864}));
    CHECK(GameSize({800, 600}, 1000) == (Size{800, 600}));
    CHECK(GameSize({1200, 900}, 3000) == (Size{800, 600}));     // the scale gives way
    CHECK(GameSize({500, 400}, 1000) == (Size{800, 640}));      // a window sized smaller by its edges
    CHECK(GameSize({5120, 2880}, 1000) == (Size{4000, 2250}));  // over the game's largest
    // Every size at every scale offered: a size the game takes, the picture over the whole area.
    for (const Size shown : {Size{800, 600}, {1024, 768}, {1200, 900}, {1366, 768}, {1500, 1000}, {1920, 1080}, {2560, 1600}, {3840, 2160}, {5120, 2880}}) {
        const ScaleRange r = ScalesFor(shown);
        CHECK(r.least >= kScaleOne && r.most >= r.least && (r.most - r.least) % kScaleStep == 0);
        for (int s = r.least; s <= r.most; s += kScaleStep) {
            const Size game = GameSize(shown, s);
            CHECK(h3::ui::ScreenLayout::Valid(game.w, game.h));
            CHECK_EQ(game.w, (shown.w * 1000 + s / 2) / s);
            CHECK_EQ(game.h, (shown.h * 1000 + s / 2) / s);
            const Viewport v = FitViewport(shown.w, shown.h, game.w, game.h);
            CHECK(v.x == 0 && v.y == 0 && v.w == shown.w && v.h == shown.h);
        }
    }
    CHECK(ScalesFor({2560, 1600}).most == 2650 && ScalesFor({1200, 900}).most == 1500 && ScalesFor({800, 600}).most == 1000);
    CHECK(ScalesFor({5120, 2880}).least == 1300);
    // the scale of a game's size of before
    CHECK_EQ(ScaleHolding({2560, 1600}, {1707, 1067}), 1500);
    CHECK_EQ(ScaleHolding({2560, 1440}, {1280, 720}), 2000);
    CHECK(GameSize({1920, 1080}, ScaleHolding({1920, 1080}, {1366, 768})) == (Size{1366, 768}));
    CHECK(GameSize({2560, 1600}, ScaleHolding({2560, 1600}, {1024, 768})) == (Size{1229, 768}));  // no bars: more of the map
    CHECK_EQ(ScaleHolding({1920, 1080}, {2560, 1440}), 1000);
}

// What a file of the versions before the scale shows now.
TEST(GpuLayout_OldSettings) {
    const Desktop d = DesktopOf({2560, 1600}, 144);
    std::vector<std::string> w;
    OutputArgs ini;
    ini.fullscreen = "1";  // the oldest switch
    ini.resolution = "1707x1067";
    OutputSettings s = ResolveOutputSettings(ini, {}, w, {}, d);
    CHECK(s.Fullscreen() && s.fullScale == 1500 && s.Game(d.monitor) == (Size{1707, 1067}));
    ini.display = "scaled", ini.lastFullscreen = "scaled", ini.resolution = "1280x800", ini.colorDepth = "32";
    s = ResolveOutputSettings(ini, {}, w, {}, d);
    CHECK(s.Fullscreen() && s.fullScale == 2000 && s.Game(d.monitor) == (Size{1280, 800}) && s.deep);
    s.display = DisplayMode::kWindow;  // Alt+Enter: the window of before, enlarged by the desktop's 150%
    CHECK(s.window == (Size{1920, 1200}) && s.Game(d.monitor) == (Size{1280, 800}));
    ini.display = "native", ini.lastFullscreen = "native";
    s = ResolveOutputSettings(ini, {}, w, {}, d);
    CHECK(s.Fullscreen() && s.fullScale == 1000 && s.Game(d.monitor) == d.monitor);
    ini.display = "window";
    s = ResolveOutputSettings(ini, {}, w, {}, d);
    CHECK(!s.Fullscreen() && s.fullScale == 1000 && s.window == (Size{1920, 1200}) && s.windowScale == 1500);
    ini.resolution = "1920x1080";  // enlarged it did not fit
    s = ResolveOutputSettings(ini, {}, w, {}, d);
    CHECK(s.window == (Size{1920, 1080}) && s.windowScale == 1000);
    s = ResolveOutputSettings(ini, {}, w, {}, DesktopOf({1920, 1200}, 96));  // a desktop at 100%: as it was
    CHECK(s.window == (Size{1920, 1080}) && s.windowScale == 1000);
    // every usual size of before draws the same
    for (const char* size : {"800x600", "1024x768", "1280x720", "1366x768", "1440x900", "1680x1050", "1111x777"})
        for (const int dpi : {96, 120, 144, 168, 192}) {
            ini.resolution = size;
            CHECK(SizeText(ResolveOutputSettings(ini, {}, w, {}, DesktopOf({2560, 1600}, dpi)).Game({})) == size);
        }
    // a file with the new keys has been carried over: what is left of the old ones is not read
    ini.windowSize = "1200x900", ini.windowScale = "1.5", ini.fullScale = "1.25", ini.display = "full";
    s = ResolveOutputSettings(ini, {}, w, {}, d);
    CHECK(s.Fullscreen() && s.fullScale == 1250 && s.window == (Size{1200, 900}) && s.windowScale == 1500);
    CHECK(w.empty());
}

TEST(GpuLayout_DisplaySettings) {
    std::vector<std::string> w;
    OutputArgs ini, cmd;
    ini.windowSize = "1280x720", ini.colorDepth = "32", ini.fullScale = "2", ini.fps = "1";
    cmd.resolution = "1024x768", cmd.colorDepth = "16", cmd.display = "window";
    OutputSettings s = ResolveOutputSettings(ini, cmd, w);
    CHECK(!s.Fullscreen() && s.window == (Size{1024, 768}) && s.windowScale == 1000 && !s.deep && s.fps);
    cmd.scale = "1.5";  // the same game, larger
    s = ResolveOutputSettings(ini, cmd, w);
    CHECK(s.window == (Size{1536, 1152}) && s.Game({}) == (Size{1024, 768}));
    cmd = {};
    cmd.display = "full", cmd.scale = "1.25", cmd.fps = "0";
    s = ResolveOutputSettings(ini, cmd, w);
    CHECK(s.Fullscreen() && s.fullScale == 1250 && s.windowScale == 1000 && !s.fps);
    cmd = {};
    cmd.windowSize = "500x400";  // smaller than the game: sized by the edges
    CHECK(ResolveOutputSettings(ini, cmd, w).window == (Size{500, 400}));
    CHECK(w.empty());
    cmd.windowSize = "399x300", cmd.colorDepth = "24", cmd.display = "tiny", cmd.scale = "0";  // the ini's values stay
    s = ResolveOutputSettings(ini, cmd, w);
    CHECK(!s.Fullscreen() && s.window == (Size{1280, 720}) && s.windowScale == 1000 && s.deep);
    CHECK_EQ(w.size(), size_t(4));
}

TEST(GpuLayout_Store) {
    // Every setting comes back from the file it was written to.
    OutputSettings s;
    s.mode = OutputMode::kD3D11, s.filter = OutputFilter::kLinear, s.window = {1500, 1000}, s.deep = true;
    s.windowScale = 1350, s.fullScale = 1406, s.fps = true, s.vsync = false;
    s.systemCursor = true, s.darkTransitions = false;  // the other way round than the defaults
    s.display = DisplayMode::kFull;
    const std::string old = "; mine\r\n[Other]\r\nMode=x\r\n\r\n[Output]\r\n; how\r\nmode = gdi\r\nResolution=1024x768\r\nFullscreen=1\r\nAspect=0\r\n\r\n[Last]\r\nA=1\r\n";
    const std::string text = SetIniValues(old, "Output", OutputIniValues(s));
    CHECK(text.find("; mine\r\n[Other]\r\nMode=x\r\n\r\n[Output]\r\n; how\r\nMode=d3d11\r\nDisplay=full\r\n") == 0);  // the old keys are gone
    CHECK(text.find("\r\n\r\n[Last]\r\nA=1\r\n") != std::string::npos);
    CHECK(SetIniValues(text, "Output", OutputIniValues(s)) == text);  // once written, nothing moves
    std::vector<std::string> w;
    OutputSettings back;
    for (const auto& [key, value] : OutputIniValues(s)) {
        std::string error;
        std::string lower = key;
        for (char& c : lower) c = char(c | 0x20);
        if (value.empty()) {
            CHECK(text.find("\r\n" + key + "=") == std::string::npos);
            continue;
        }
        CHECK(text.find("\r\n" + key + "=" + value + "\r\n") != std::string::npos);
        CHECK(ApplyOutputOption(back, lower, value, error));
    }
    CHECK(back == s);
    CHECK(SetIniValues("", "Output", {{"Mode", "gdi"}}) == "[Output]\r\nMode=gdi\r\n");
    CHECK(SetIniValues("[Output]", "Output", {{"Mode", "gdi"}}) == "[Output]\r\nMode=gdi\r\n");
    // A value of the command line that the player left alone stays out of the store.
    OutputSettings stored, before, after;
    before.window = {1024, 768};  // --window-size
    after = before;
    after.deep = true;
    StoreChanges(before, after, stored);
    CHECK(stored.deep && stored.window == (Size{800, 600}));
}

TEST(GpuLayout_OldRows) {
    const auto carry = [](const char* text, OutputArgs ini) {
        h3::mod::IniFile mods;
        mods.Parse(text);
        const auto taken = CarryOldRows(mods, ini);
        return std::make_pair(ini, taken.size());
    };
    auto r = carry("[Mod.hd]\nEnabled=1\nresolution=r1024x768\ntrueColour=1\n", {});
    CHECK(r.first.resolution == "1024x768" && r.first.colorDepth == "32" && r.second == 2);
    r = carry("[Mod.hd]\nEnabled=0\nresolution=r1024x768\ntrueColour=1\n", {});  // the group was off
    CHECK(r.first.resolution.empty() && r.second == 0);
    OutputArgs own;
    own.resolution = "1280x720", own.colorDepth = "16";
    r = carry("[Mod.hd]\nEnabled=1\nresolution=r1024x768\ntrueColour=1\n", own);  // once: the new store has its own
    CHECK(r.first.resolution == "1280x720" && r.first.colorDepth == "16" && r.second == 0);
    r = carry("[Mod.hd]\nEnabled=1\nresolution=big\ntrueColour=maybe\n", {});
    CHECK(r.second == 0);
}

TEST(GpuLayout_Monitors) {
    CHECK(FitWindowSize({1920, 1080}, {1920, 1080}) == (Size{1920, 1080}));
    CHECK(FitWindowSize({2560, 1440}, {1366, 768}) == (Size{1366, 768}));
    CHECK(FitWindowSize({2560, 1440}, {700, 500}) == (Size{800, 600}));
    const std::vector<Size> c = WindowSizes({2540, 1520}, {1111, 777});
    CHECK(c.front() == (Size{800, 600}) && c.back() == (Size{1920, 1200}));
    const auto has = [&](Size s) { return std::count(c.begin(), c.end(), s) == 1; };
    CHECK(has({1200, 900}) && has({1111, 777}) && has({1920, 1080}) && !has({2560, 1440}));
    CHECK(WindowSizes({1000, 700}, {800, 600}).size() == 1);
    // The recommended scale: the desktop's, 2 on a tall one at 100%, no larger than the game can take.
    CHECK_EQ(RecommendedScale({2560, 1600}, 144), 1500);
    CHECK_EQ(RecommendedScale({1920, 1080}, 96), 1000);
    CHECK_EQ(RecommendedScale({1920, 1080}, 120), 1250);
    CHECK_EQ(RecommendedScale({2560, 1440}, 96), 1000);
    CHECK_EQ(RecommendedScale({3840, 2160}, 96), 2000);
    CHECK_EQ(RecommendedScale({3840, 2160}, 192), 2000);
    CHECK_EQ(RecommendedScale({1280, 720}, 144), 1200);
    const OutputSettings r = RecommendedOutput(DesktopOf({2560, 1600}, 144), true);
    CHECK(r.Fullscreen() && r.Game({2560, 1600}) == (Size{1707, 1067}) && r.deep && r.mode == OutputMode::kD3D11 &&
          r.filter == HdOutputFilter(2));  // what HD's own file has
    CHECK(r.window == (Size{1920, 1200}) && r.windowScale == 1500);  // Alt+Enter's
    CHECK(RecommendedOutput(DesktopOf({1920, 1080}, 96), false).mode == OutputMode::kGdi);
    CHECK(WindowClient({800, 600}, {1900, 1000}) == (Size{800, 600}));
    const Size within = WindowClient({1920, 1080}, {1366, 700});
    CHECK(within.w <= 1366 && within.h <= 700 && (within.w == 1366 || within.h == 700));
}

// At every scale: the picture's four corners are the surface's, and no step skips backwards.
TEST(GpuLayout_MouseEveryMode) {
    const Size surfaces[] = {{800, 600}, {1024, 768}, {1707, 1067}, {1920, 1080}, {2560, 1600}};
    const Size clients[] = {{800, 600}, {1200, 900}, {1366, 768}, {1920, 1080}, {2560, 1600}, {640, 400}};
    for (const Size& s : surfaces)
        for (const Size& c : clients) {
            const Viewport v = FitViewport(c.w, c.h, s.w, s.h);
            CHECK(v.x >= 0 && v.y >= 0 && v.x + v.w <= c.w && v.y + v.h <= c.h);
            int x = -1, y = -1, before = -1;
            MapToSurface(v, s.w, s.h, 0, 0, x, y);
            CHECK(x == 0 && y == 0);
            MapToSurface(v, s.w, s.h, c.w - 1, c.h - 1, x, y);
            CHECK(x == s.w - 1 && y == s.h - 1);
            for (int cx = 0; cx < c.w; ++cx) {
                MapToSurface(v, s.w, s.h, cx, 0, x, y);
                CHECK(x >= before && x < s.w);
                before = x;
                if (s == c) CHECK_EQ(x, cx);  // one to one
            }
        }
}

namespace {
struct Model : GraphicsModel {
    using GraphicsModel::GraphicsModel;
    bool Apply(std::string&) override { return false; }  // App's part
};
}  // namespace

TEST(GraphicsModel_Rows) {
    const Desktop desktop = DesktopOf({2560, 1600}, 144);
    OutputSettings s;
    s.mode = OutputMode::kD3D11, s.window = {1200, 900}, s.windowScale = 1500;
    Model m(s, desktop, true);
    using M = GraphicsModel;
    auto rows = m.Rows();
    CHECK_EQ(rows.size(), size_t(M::kRows));
    for (const auto& r : rows) {
        CHECK(r.enabled && !r.label.empty() && !r.hint.empty());
        CHECK(r.choices.empty() || (r.chosen >= 0 && size_t(r.chosen) < r.choices.size()));
        CHECK(r.choiceHints.empty() || r.choiceHints.size() == r.choices.size());
    }
    CHECK(rows[M::kSmoothing].choiceHints.size() == size_t(kListedFilterCount) && kListedFilterCount == 5);
    CHECK(!m.Changed());
    // the window at 1.5: 1 to 1.5 in steps of 0.05, the game's size in the hint
    CHECK(rows[M::kScale].states == 11 && rows[M::kScale].chosen == 10 && rows[M::kScale].shown == "1.5");
    m.Choose(M::kScale, 0);
    rows = m.Rows();
    CHECK(m.Changed() && rows[M::kScale].shown == "1" && m.Wanted().Game(desktop.monitor) == (Size{1200, 900}));
    CHECK(!rows[M::kSmoothing].enabled);  // one to one
    m.Choose(M::kScale, 11);
    CHECK_EQ(m.Wanted().windowScale, 1000);
    m.Choose(M::kScale, 10);
    CHECK(!m.Changed());
    // a smaller window takes the scale down with it; the smallest has none
    m.Choose(M::kSize, 1);
    CHECK(m.Wanted().window == (Size{1024, 768}) && m.Wanted().windowScale == 1250);
    m.Choose(M::kSize, 0);
    rows = m.Rows();
    CHECK(m.Wanted().windowScale == 1000 && !rows[M::kScale].enabled && rows[M::kScale].states == 1 && rows[M::kScale].shown == "1");
    // the full screen has the monitor's size and a scale of its own
    m.Choose(M::kDisplay, int(DisplayMode::kFull));
    rows = m.Rows();
    CHECK(!rows[M::kSize].enabled && rows[M::kSize].shown == "2560x1600" && rows[M::kScale].states == 34);
    m.Choose(M::kScale, 10);
    CHECK(m.Wanted().fullScale == 1500 && m.Wanted().windowScale == 1000);
    CHECK(m.Wanted().Game(desktop.monitor) == (Size{1707, 1067}) && m.Rows()[M::kSmoothing].enabled);
    m.Choose(M::kColour, 1);
    m.Choose(M::kSmoothing, 0);
    m.Choose(M::kFps, 1);
    m.Choose(M::kRenderer, 0);
    CHECK(m.Wanted().deep && m.Wanted().filter == OutputFilter::kNearest && m.Wanted().fps);
    CHECK(!m.Rows()[M::kVsync].enabled);  // GDI has none
    // a typed size: any separator, between 800x600 and the desktop's room; it joins the list in its place
    m.Choose(M::kDisplay, int(DisplayMode::kWindow));
    m.Choose(M::kSize, 99);
    m.Choose(99, 1);
    CHECK(m.Wanted().window == (Size{800, 600}));
    std::string error;
    CHECK(m.Rows()[M::kSize].enter.size() && m.Enter(M::kSize, "1500 x 1000", error) && error.empty());
    CHECK(m.Wanted().window == (Size{1500, 1000}));
    rows = m.Rows();
    CHECK(rows[M::kSize].choices[size_t(rows[M::kSize].chosen)] == "1500x1000");
    const size_t listed = rows[M::kSize].choices.size();
    CHECK(m.Enter(M::kSize, "1500*1000", error) && m.Rows()[M::kSize].choices.size() == listed);
    for (const char* bad : {"", "1500", "799x600", "800x599", "2541x1500", "2540x1521", "1 2 3", "999999x700", "wide"}) {
        error.clear();
        CHECK(!m.Enter(M::kSize, bad, error) && !error.empty() && m.Wanted().window == (Size{1500, 1000}));
    }
    CHECK(m.Enter(M::kSize, "2540x1520", error) && m.Enter(M::kSize, "800,600", error));
    m.Defaults();
    CHECK(m.Wanted() == RecommendedOutput(desktop, true));  // full screen at 1.5
    // HD Mod's shipped values: Graphics.SystemCursors 1, UI.DarkTransitions 1; a run without settings has the game's
    // own pointer. The fades are the original's screen's only (HD_SOD 0x0103b8f0).
    CHECK(m.Wanted().systemCursor && m.Wanted().darkTransitions && !m.Wanted().fps && !OutputSettings{}.systemCursor);
    CHECK(!m.Rows()[M::kFades].enabled && m.Rows()[M::kPointer].enabled);
    m.Choose(M::kPointer, 0);
    CHECK(!m.Wanted().systemCursor);
    m.Choose(M::kDisplay, int(DisplayMode::kWindow));
    CHECK(m.Enter(M::kSize, "800x600", error) && m.Rows()[M::kFades].enabled);
    m.Choose(M::kFades, 0);
    CHECK(!m.Wanted().darkTransitions);
    // a scale between two steps (carried over) is shown and stays until the knob is moved
    s.fullScale = 1406, s.display = DisplayMode::kFull;
    Model between(s, desktop, true);
    CHECK(between.Rows()[M::kScale].shown == "1.41" && between.Rows()[M::kScale].chosen == 8);
    between.Choose(M::kScale, 8);
    CHECK(!between.Changed());
    // a monitor over the game's largest size is scaled at the least
    CHECK(Model(s, DesktopOf({5120, 2880}, 96), true).Rows()[M::kSmoothing].enabled);
    // without Direct3D 11
    Model gdi({}, DesktopOf({1920, 1080}, 96), false);
    CHECK(!gdi.Rows()[M::kRenderer].enabled && !gdi.Rows()[M::kVsync].enabled);
    gdi.Choose(M::kRenderer, 1);
    CHECK(gdi.Wanted().mode == OutputMode::kGdi);
}

// Alt+Enter, Ctrl with + and - and the window's edge change what is in force while the window is open: its rows follow,
// a choice that waits for Apply stays.
TEST(GraphicsModel_TakeOutside) {
    const Desktop desktop = DesktopOf({2560, 1600}, 144);
    using M = GraphicsModel;
    OutputSettings now;
    Model m(now, desktop, true);
    m.Choose(M::kFps, 1);
    CHECK(!m.TakeOutside(now) && m.Changed());
    now.display = DisplayMode::kFull;
    CHECK(m.TakeOutside(now) && !m.TakeOutside(now));
    CHECK(m.Rows()[M::kDisplay].chosen == int(DisplayMode::kFull) && m.Wanted().fps && m.Changed());
    now.display = DisplayMode::kWindow, now.window = {1111, 777}, now.filter = OutputFilter::kLinear;
    CHECK(m.TakeOutside(now));
    const auto size = m.Rows()[M::kSize];
    CHECK(size.enabled && size.choices[size_t(size.chosen)] == "1111x777" && m.Wanted().filter == OutputFilter::kLinear);
    m.Choose(M::kFps, 0);
    CHECK(!m.Changed());
}

TEST(GraphicsModel_AskToKeep) {
    OutputSettings a, b;
    CHECK(!AskToKeep(a, b));
    b.deep = b.fps = true, b.filter = OutputFilter::kLinear, b.mode = OutputMode::kD3D11, b.fullScale = 1500;
    CHECK(!AskToKeep(a, b));  // the full screen's scale is not in use
    b.window = {1024, 768};
    CHECK(AskToKeep(a, b));
    a.display = b.display = DisplayMode::kFull;
    CHECK(AskToKeep(a, b));
    a.fullScale = 1500;
    CHECK(!AskToKeep(a, b));  // nor is the window's size now
    b.display = DisplayMode::kWindow;
    CHECK(AskToKeep(a, b));
}

TEST(ScreenLayout_Fades) {
    using h3::ui::ScreenLayout;
    CHECK(ScreenLayout::Fades(800, 600) && ScreenLayout::Fades(807, 1000) && ScreenLayout::Fades(1000, 607));
    CHECK(!ScreenLayout::Fades(808, 608) && !ScreenLayout::Fades(1024, 768));
}

// HD_SCX2 0x020019f0's sizes, and our enlarged picture.
TEST(SystemCursor_Scale) {
    CursorPicture p;
    p.w = 32, p.h = 24, p.hotX = 10, p.hotY = 23;
    p.pixels.assign(32 * 24, 0);
    for (int y = 0; y < 24; ++y)
        for (int x = 0; x < 16; ++x) p.pixels[size_t(y * 32 + x)] = 0xff123456;
    CursorPicture s = ScaleCursor(p, {800, 600}, {800, 600}, OutputFilter::kLinear);
    CHECK(s.pixels == p.pixels && s.hotX == 10 && s.hotY == 23);
    s = ScaleCursor(p, {800, 600}, {1600, 1200}, OutputFilter::kNearest);
    CHECK(s.w == 64 && s.h == 48 && s.hotX == 20 && s.hotY == 46);
    CHECK(s.pixels[31] == 0xff123456 && s.pixels[32] == 0);
    s = ScaleCursor(p, {800, 600}, {4000, 3000}, OutputFilter::kSharp);  // 160 x 120: 128 at most, in proportion
    CHECK(s.w == 128 && s.h == 96 && s.hotX == 40 && s.hotY == 92);
    for (const OutputFilter f : {OutputFilter::kNearest, OutputFilter::kSharp, OutputFilter::kLinear}) {
        s = ScaleCursor(p, {800, 600}, {1200, 900}, f);
        CHECK(s.w == 48 && s.h == 36 && s.pixels.size() == size_t(48 * 36));
        // the colour stays the picture's own where only the alpha fades out
        for (const uint32_t c : s.pixels) CHECK(c >> 24 == 0 ? c == 0 : (c & 0xffffff) == 0x123456);
    }
    s = ScaleCursor(CursorPicture{}, {800, 600}, {1600, 1200}, OutputFilter::kSharp);
    CHECK(s.pixels.empty() && MakeCursor(s) == nullptr);
    CHECK(ScaleCursor(p, {800, 600}, {10, 10}, OutputFilter::kSharp).pixels.empty());  // nothing left of it
}
