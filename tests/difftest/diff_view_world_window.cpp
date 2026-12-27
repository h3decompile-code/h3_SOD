// The view world window as advManager::viewWorld GOG 0x5fbf90 runs it (h3/ui/screens/view_world.h) on the screens'
// stand: the image's own viewWorld (the reveal switch, the scale, VWsymbol.def and the scratch bitmap, the window over
// the map's centre: TViewWorldWindow's constructor on a stack frame filled with a pattern (its m_origin.m_z decides
// which level button shows before init), init, the map drawn, doModal, then the radar and the adventure screen) against
// ours (advmap::ViewWorldReveal, RunViewWorld with the layout of advmap::ViewWorldInit). The map's own drawing
// (vwCompleteDraw), the adventure radar (advManager::updateRadar 0x412c40 / 0x413790), redrawAdvScreen, viewPuzzle,
// demobilizeCurrHero and heroWindowManager::fadeScreen are recorded with their arguments on both sides (the drawing
// is Diff_AdvViewWorld's); the soundManager's music check answers "playing". Input: hovers, clicks, drags and right
// clicks aimed at the widgets ours shows (scrstand::WidgetClicker: the magnifiers, the radar, the level buttons, the
// puzzle, OK) and the Escape / Enter keys, over random map sizes (36..252 and odd ones), levels, centres and the
// spells' reveals. Compared: the screens, the update rectangles, the pointers, the recorded calls, the dialog's
// return and the layout globals. HdPicture_ViewWorld_* (hd_picture_windows.cpp) run it with HD Mod on the image's side:
// the window then fills the surface, the radar at its right edge.
#include <array>
#include <windows.h>
#undef DialogBox

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/screen_stand.h"
#include "h3/ui/advmap/adv_view.h"
#include "h3/ui/screens/view_world.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;

namespace {

namespace vw {  // GOG addresses
constexpr uistand::GogAddr kViewWorld = 0x5fbf90;   // thiscall advManager::viewWorld(whatToDraw, level)
constexpr uistand::GogAddr kCompleteDraw = 0x5fc4c0;  // thiscall advManager::vwCompleteDraw(x, y, z, w, h)
constexpr uistand::GogAddr kRadarAt = 0x412c40;     // thiscall advManager::updateRadar(origin, update, 1, mines, heroes, towns)
constexpr uistand::GogAddr kRadar = 0x413790;       // thiscall advManager::updateRadar(0, update, mines, heroes, towns)
constexpr uistand::GogAddr kRedraw = 0x417420, kViewPuzzle = 0x41a7f0, kDemobilize = 0x417680, kFade = 0x602c50;
constexpr uistand::GogAddr kMusicPlaying = 0x59a3f0;
constexpr uistand::GogAddr kAdvManager = 0x699268, kMapWidth = 0x6783c8, kMapHeight = 0x6783cc, kCombatActive = 0x698a18;
constexpr uistand::GogAddr kScaleFloat = 0x68c6b8, kScale = 0x68c6bc, kHalfHeight = 0x6aab7c, kHalfWidth = 0x6aab80;
constexpr uistand::GogAddr kOffsetW = 0x6aac18, kOffsetH = 0x6aac1c, kInViewWorld = 0x6aac3c;
constexpr uint32_t kUnderground = 0x1fc48;  // game: the map's underground byte (getNumMapLevels - 1)
constexpr uint32_t kMapOrigin = 0xe4;       // advManager: the view's origin (x, y and z bit fields)
}  // namespace vw

scrstand::Screens* g_s = nullptr;
void Rec(const std::string& s) { g_s->refCalls.push_back(s); }
uint32_t Pack(int x, int y, int z) {
    return (uint32_t(x) & 0x3ff) | ((uint32_t(y) & 0x3ff) << 16) | ((uint32_t(z) & 0xf) << 26);
}
std::string RadarAt(uint32_t origin, int update, int mines, int heroes, int towns) {
    char b[96];
    std::snprintf(b, sizeof b, "radarAt %08x %d %d %d %d", origin & 0x3fff03ffu, update, mines & 0xff, heroes & 0xff,
                  towns & 0xff);
    return b;
}
std::string Radar(int update, int mines, int heroes, int towns) {
    char b[96];
    std::snprintf(b, sizeof b, "radar %d %d %d %d", update, mines & 0xff, heroes & 0xff, towns & 0xff);
    return b;
}
std::string Draw(int x, int y, int z, int w, int h) {
    char b[96];
    std::snprintf(b, sizeof b, "vwCompleteDraw %d %d %d %d %d", x, y, z, w, h);
    return b;
}
std::string Redraw(int a, int b2) { return "redrawAdvScreen " + std::to_string(a & 0xff) + " " + std::to_string(b2); }

// With HD: the recorded map draw fills the view (8, 8 to the frame, on the whole surface) with a colour of its own, so
// that a smaller update rectangle after it leaves old pixels in the shown picture.
void PaintView(std::vector<uint16_t>& screen, size_t draw, int x, int y, int z) {
    const uistand::Surface& s = uistand::g_surface;
    if (!s.picture) return;
    const int words = s.deep ? 2 : 1, growX = s.w - 800, growY = s.h - 600;
    const uint16_t colour = uint16_t(0x1084 + draw * 0x2945 + x * 0x21 + y * 0x43 + z * 0x800);
    for (int row = 8; row < 552 + growY; ++row)
        for (int i = 8 * words; i < (600 + growX) * words; ++i)
            screen[size_t(row) * size_t(s.w * words) + size_t(i)] = words == 2 && (i & 1) ? uint16_t(colour & 0xff) : colour;
}
void __fastcall RecDraw(void*, void*, int x, int y, int z, int w, int h) {
    Rec(Draw(x, y, z, w, h));
    PaintView(uistand::Current()->refScreen, g_s->refCalls.size(), x, y, z);
}
// With HD: every rectangle either side puts on the screen, besides the pictures (updateViewWorld updates the whole
// window a second time: a wrong rectangle there cannot be seen).
std::vector<std::array<int, 4>> g_blits[2];
void (*g_blitBefore)(bool image, int l, int t, int r, int b) = nullptr;
void RecBlit(bool image, int l, int t, int r, int b) {
    g_blits[image ? 0 : 1].push_back({l, t, r, b});
    if (g_blitBefore) g_blitBefore(image, l, t, r, b);
}

void __fastcall RecRadarAt(void*, void*, uint32_t origin, int update, int one, int mines, int heroes, int towns) {
    Rec(RadarAt(origin, update, mines, heroes, towns) + (one == 1 ? "" : " ?"));
}
void __fastcall RecRadar(void*, void*, int zero, int update, int mines, int heroes, int towns) {
    Rec(Radar(update, mines, heroes, towns) + (zero == 0 ? "" : " ?"));
}
void __fastcall RecRedraw(void*, void*, int a, int b) { Rec(Redraw(a, b)); }
void __fastcall RecViewPuzzle(void*, void*) { Rec("viewPuzzle"); }
void __fastcall RecDemobilize(void*, void*, int a, int b) { Rec("demobilize " + std::to_string(a) + " " + std::to_string(b)); }
void __fastcall RecFade(void*, void*, int a, int b, int c) {
    Rec("fadeScreen " + std::to_string(a & 0xff) + " " + std::to_string(b) + " " + std::to_string(c));
}

uint8_t g_pattern = 0;
// Fills the stack below the caller with v (the window's frame in viewWorld lies there).
__declspec(noinline) void FillStack(uint8_t v) {
    volatile uint8_t buf[0x2000];
    for (size_t i = 0; i < sizeof buf; ++i) buf[i] = v;
}
int ReportFault(const EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "  [image fault 0x%08lx at 0x%p]\n", e->ExceptionRecord->ExceptionCode,
                 e->ExceptionRecord->ExceptionAddress);
    return EXCEPTION_EXECUTE_HANDLER;
}
bool ImageViewWorld(void* adv, int what, int level) {
    const uint32_t at = vw::kViewWorld;  // translated before the pattern: the lookup uses the stack
    __try {
        FillStack(g_pattern);
        ref::CallThis<void>(at, adv, what, level);
        return true;
    } __except (ReportFault(GetExceptionInformation())) {
        return false;
    }
}

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

}  // namespace

TEST(Diff_MapViewWorldWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_s = &s;
    std::vector<uint8_t> adv(0x400, 0);
    const uint32_t savedAdv = uistand::At<uint32_t>(vw::kAdvManager);
    uistand::At<uint32_t>(vw::kAdvManager) = uint32_t(uintptr_t(adv.data()));
    // The adventure window (advManager +0x44) and its radar widget (+0x4c): TViewWorldWindow::updateRadar reads the
    // widget's rectangle (+0x18 x, +0x1a y, +0x1c w, +0x1e h: 630, 26, 144 x 144 as TAdventureMapWindow lays it out).
    std::vector<uint8_t> advWindow(0x400, 0), radar(0x40, 0);
    // On HD's surface; a script's places are the centred 800x600's (uistand::ToRef), the window's the whole surface's.
    const h3::ui::ScreenLayout screen = uistand::g_surface.picture ? Layout() : h3::ui::ScreenLayout();
    const auto onSurface = [&screen](Message& m) {
        if (m.id != kMsgMouseMove && (m.id < kMsgLeftDown || m.id > kMsgRightUp)) return;
        m.codeX -= screen.centerX, m.mouseX -= screen.centerX;
        m.codeY -= screen.centerY, m.mouseY -= screen.centerY;
    };
    const int16_t radarRect[4] = {int16_t(630 + screen.dx), 26, 144, 144};
    std::memcpy(radar.data() + 0x18, radarRect, sizeof radarRect);
    const uint32_t radarPtr = uint32_t(uintptr_t(radar.data())), windowPtr = uint32_t(uintptr_t(advWindow.data()));
    std::memcpy(advWindow.data() + 0x4c, &radarPtr, 4);
    std::memcpy(adv.data() + 0x44, &windowPtr, 4);
    const uint32_t savedW = uistand::At<uint32_t>(vw::kMapWidth), savedH = uistand::At<uint32_t>(vw::kMapHeight);
    using uistand::BytePatch;
    using uistand::Jump;
    std::vector<std::unique_ptr<BytePatch>> patches;
    const auto entry = [&patches](uint32_t at, const void* to) { patches.push_back(std::make_unique<BytePatch>(at, Jump(at, to))); };
    entry(vw::kCompleteDraw, reinterpret_cast<const void*>(&RecDraw));
    entry(vw::kRadarAt, reinterpret_cast<const void*>(&RecRadarAt));
    entry(vw::kRadar, reinterpret_cast<const void*>(&RecRadar));
    entry(vw::kRedraw, reinterpret_cast<const void*>(&RecRedraw));
    entry(vw::kViewPuzzle, reinterpret_cast<const void*>(&RecViewPuzzle));
    entry(vw::kDemobilize, reinterpret_cast<const void*>(&RecDemobilize));
    entry(vw::kFade, reinterpret_cast<const void*>(&RecFade));
    patches.push_back(std::make_unique<BytePatch>(vw::kMusicPlaying, std::vector<uint8_t>{0xB8, 1, 0, 0, 0, 0xC3}));
    if (uistand::g_surface.picture) g_blitBefore = uistand::g_onBlit, uistand::g_onBlit = &RecBlit;
    std::mt19937 r(5953);
    int bad = 0, cases = 0, refused = 0, clicks = 0, drags = 0, puzzles = 0, magnified = 0, levels2 = 0, shownSurface = 0;
    const int n = test::Cases(240);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        static const int kSizes[] = {36, 72, 108, 144, 180, 216, 252, 18, 40, 99};
        const int mapW = kSizes[r() % 10];
        int mapH = r() % 4 == 0 ? kSizes[r() % 10] : mapW;
        // uitest12 (a stream of its own): a height of 108 on a quarter of the cases (the radar click's 1.333 scale,
        // GOG 0x5fcdbe, needs an L map's height and a magnified view).
        static std::mt19937 xlRng(108);
        if (xlRng() % 4 == 0) mapH = 108;
        const int levels = r() % 2 ? 2 : 1;
        levels2 += levels == 2;
        uistand::At<int32_t>(vw::kMapWidth) = mapW;
        uistand::At<int32_t>(vw::kMapHeight) = mapH;
        s.refGame[vw::kUnderground] = uint8_t(levels - 1);
        // The view's origin (getMapCenter: + (9, 8)), sometimes off the map or on a level the map does not have.
        const int ox = r() % 5 == 0 ? Between(r, -20, 270) : Between(r, -9, mapW - 1);
        const int oy = r() % 5 == 0 ? Between(r, -20, 270) : Between(r, -8, mapH - 1);
        const int oz = r() % 6 == 0 ? int(r() % 4) : int(r() % uint32_t(levels));
        uint32_t origin;
        std::memcpy(&origin, adv.data() + vw::kMapOrigin, 4);
        origin = (origin & ~0x3fff03ffu) | Pack(ox, oy, oz);
        std::memcpy(adv.data() + vw::kMapOrigin, &origin, 4);
        auto sx = [](uint32_t v, int bits) { return int(int32_t(v << (32 - bits)) >> (32 - bits)); };
        const int cx = sx(origin, 10) + 9, cy = sx(origin >> 16, 10) + 8, cz = int((origin >> 26) & 0xf);
        static const int kWhat[] = {0, 3, 5, 3, 5, 1};
        const int what = kWhat[r() % 6];
        const int mastery = int(r() % 5);
        g_pattern = uint8_t(r());
        const int originZ = (g_pattern >> 2) & 0xf;  // the window's m_origin.m_z before init (the pattern's)
        shownSurface += originZ != 0;
        scrstand::WidgetClicker clicker;
        clicker.r.seed(uint32_t(r()));
        clicker.budget = Between(r, 0, 60);
        // (uitest12: 30 and 57, keys no button holds, reach the window handler's key arm; Escape and Enter are the OK
        // button's hotkeys, which the button takes first)
        clicker.keys = {kKeyEscape, 28, kKeyEscape, 30, 57};
        clicker.dragOutside = 2;  // uitest12: drags over the radar that leave it (updateRadar's clamps)
        clicker.tail = {kKeyEscape};
        clicker.wm = s.st.wm.get();
        // uitest14, a stream of its own: on a third of the cases the input starts with a press on the radar dragged
        // past its right edge and above its top (updateRadar's clamps 0x5fc926 / 0x5fc936), then released.
        {
            std::mt19937 rr(uint32_t(c) * 2654435761u + 14u);
            if (rr() % 3 == 0) {
                const auto post = [&](Message at) {
                    at.codeX += screen.dx, at.mouseX += screen.dx;
                    onSurface(at);
                    s.Post(at);
                };
                Message m;
                m.codeX = m.mouseX = Between(rr, 640, 760);
                m.codeY = m.mouseY = Between(rr, 36, 160);
                m.id = kMsgMouseMove;
                post(m);
                m.id = kMsgLeftDown;
                post(m);
                for (int k = Between(rr, 1, 4); k > 0; --k) {
                    m.id = kMsgMouseMove;
                    const int where = int(rr() % 3);
                    m.codeX = m.mouseX = where != 1 ? Between(rr, 774, 799) : Between(rr, 630, 773);
                    m.codeY = m.mouseY = where != 0 ? Between(rr, 0, 25) : Between(rr, 26, 169);
                    if (rr() % 4 == 0) m.codeY = m.mouseY = Between(rr, 170, 599);  // under it (the bottom's clamp)
                    post(m);
                }
                m.id = kMsgLeftUp;
                post(m);
            }
        }
        s.generator = [&](Message& m) {
            if (!clicker(m)) return false;
            onSurface(m);
            return true;
        };
        s.escapeWhenDone = true;
        for (int k = 0; k < 4; ++k) s.Answer(0x7801);
        const uint32_t clock0 = uint32_t(r());

        // Ours first (the generated input is queued for the image while ours consumes it).
        uistand::g_clock = clock0;
        s.world.refused = false;
        h3::ui::advmap::ViewWorldState vs;
        h3::ui::advmap::ViewWorldReveal(vs, what, mastery);
        h3::ui::advmap::AdvMapWorld aw;
        aw.mapWidth = mapW;
        aw.mapHeight = mapH;
        aw.layout = screen;
        s.host.calls.push_back("demobilize 0 1");
        ViewWorldHost h;
        h.mapWidth = mapW;
        h.mapHeight = mapH;
        h.levels = levels;
        h.layout = [&](int x, int y, int z, int& w, int& hh, int& lx, int& ly) {
            h3::ui::advmap::ViewWorldLayout out;
            h3::ui::advmap::ViewWorldInit(vs, aw, h3::ui::advmap::Point::Make(x, y, z), out);
            w = out.viewableWidth, hh = out.viewableHeight, lx = out.origin.x, ly = out.origin.y;
            h.halfWidth = vs.halfWidth, h.halfHeight = vs.halfHeight;
        };
        h.setScale = [&](int scale, float f) { vs.scale = scale, vs.scaleFloat = f; };
        h.updateRadar = [&](int x, int y, int z, bool update) {
            s.host.calls.push_back(RadarAt(Pack(x, y, z), update, vs.viewMines, vs.viewHeroes, vs.viewTowns));
        };
        h.completeDraw = [&](int x, int y, int z, int w, int hh) {
            s.host.calls.push_back(Draw(x, y, z, w, hh));
            PaintView(uistand::Current()->myScreen, s.host.calls.size(), x, y, z);
        };
        h.viewPuzzle = [&] { s.host.calls.push_back("viewPuzzle"); };
        h.redrawAdvScreen = [&] { s.host.calls.push_back(Redraw(0, 0)); };
        h.fadeScreen = [&] { s.host.calls.push_back("fadeScreen 1 4 0"); };
        RunViewWorld(s.world, h, cx, cy, cz, originZ);
        s.host.calls.push_back(Radar(1, vs.viewMines, vs.viewHeroes, vs.viewTowns));
        s.host.calls.push_back(Redraw(1, 0));
        s.generator = nullptr;
        if (s.Refused()) {
            ++cases;
            ++refused;
            continue;
        }

        uistand::g_clock = clock0;
        cov::Visit(vw::kViewWorld);  // before the stack pattern (coverage.h)
        if (!ImageViewWorld(adv.data(), what, mastery)) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        ++cases;
        clicks += clicker.clicks;
        drags += clicker.drags;
        for (const std::string& call : s.host.calls) {
            puzzles += call == "viewPuzzle";
            magnified += call.rfind("radarAt", 0) == 0;
        }
        std::string d = s.Compare();
        if (d.empty() && g_blits[0] != g_blits[1]) {
            size_t i = 0;
            while (i < g_blits[0].size() && i < g_blits[1].size() && g_blits[0][i] == g_blits[1][i]) ++i;
            const auto at = [i](const auto& list) {
                if (i >= list.size()) return std::string("none");
                return std::to_string(list[i][0]) + " " + std::to_string(list[i][1]) + " " + std::to_string(list[i][2]) + " " +
                       std::to_string(list[i][3]);
            };
            d = "update " + std::to_string(i) + " of " + std::to_string(g_blits[0].size()) + " / " + std::to_string(g_blits[1].size()) +
                ": HD " + at(g_blits[0]) + ", ours " + at(g_blits[1]);
        }
        for (auto& list : g_blits) list.clear();
        if (d.empty() && (uistand::At<int32_t>(vw::kScale) != vs.scale || uistand::At<float>(vw::kScaleFloat) != vs.scaleFloat))
            d = "the scale";
        if (d.empty() && (uistand::At<int32_t>(vw::kHalfWidth) != vs.halfWidth || uistand::At<int32_t>(vw::kHalfHeight) != vs.halfHeight))
            d = "the half extents";
        if (d.empty() && (uistand::At<int32_t>(vw::kOffsetW) != vs.centerOffsetW || uistand::At<int32_t>(vw::kOffsetH) != vs.centerOffsetH))
            d = "the centring offsets";
        if (!d.empty() && std::getenv("H3_TRACE")) {
            for (const auto& a : s.refCalls) std::fprintf(stderr, "  ref call %s\n", a.c_str());
            for (const auto& a : s.host.calls) std::fprintf(stderr, "  my  call %s\n", a.c_str());
        }
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " (map " + std::to_string(mapW) + "x" +
                                               std::to_string(mapH) + "x" + std::to_string(levels) + "): " + d);
    }
    patches.clear();
    if (uistand::g_surface.picture) uistand::g_onBlit = g_blitBefore;
    uistand::At<uint32_t>(vw::kAdvManager) = savedAdv;
    uistand::At<uint32_t>(vw::kMapWidth) = savedW;
    uistand::At<uint32_t>(vw::kMapHeight) = savedH;
    uistand::At<int32_t>(vw::kCombatActive) = 0;
    uistand::At<int32_t>(vw::kInViewWorld) = 0;
    std::printf("  %d windows (%d not reproduced, %d with two levels, %d with the surface button's frame), %d clicks (%d drags), "
                "%d radar updates, %d puzzles\n",
                cases, refused, levels2, shownSurface, clicks, drags, magnified, puzzles);
    CHECK_EQ(bad, 0);
}
