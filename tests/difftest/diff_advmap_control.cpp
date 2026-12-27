// The adventure map view's control code (h3/ui/advmap/adv_control.h, GOG and the HD stand), on the test maps after newMap:
// showRoute / hideRoute, screenScroll, checkScreenScroll and redrawAdvScreen of the image against the port's. The
// image's pathfinder calls are trapped - seedTo does nothing, searchArray::buildPath returns the case's result over a
// stand-in search whose path holds the case's directions, getTerrainCost is the case's cost function - and so are the
// mouse (coordinates, pointer frame), demobilizeCurrHero, the window manager's broadcasts and the adventure window's
// widgets; the port's AdvMapHost gets the same. Compared: the route array and flag, the hero's destination, the
// broadcasts, the origin, the scroll speed and time, the pointer, the screens and their update rectangles, the
// animation tick.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>
#include <string>

#include "difftest/advmap_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/ref_image.h"
#include "h3/res/gzip.h"
#include "h3/ui/advmap/adv_control.h"
#include "test.h"

using namespace h3::ui::advmap;

namespace {

namespace c {  // GOG addresses
constexpr advstand::g::GogAddr kShowRoute = 0x418dd0, kHideRoute = 0x419300, kScreenScroll = 0x4195c0, kCheckScroll = 0x419820;
constexpr advstand::g::GogAddr kRedraw = 0x417420;
constexpr advstand::g::GogAddr kSeedTo = 0x4194a0, kBuildPath = 0x56a0d0, kTerrainCost = 0x4b18c0, kBroadcast = 0x602370;
constexpr advstand::g::GogAddr kSetPointer = 0x50cca0, kMouseCoords = 0x50d500, kDemobilize = 0x417680, kIsLocalHuman = 0x4bad80;
constexpr advstand::g::GogAddr kSearchArray = 0x699284, kMouseManager = 0x699260, kScrollSpeed = 0x69878c;
constexpr advstand::g::GogAddr kLastScroll = 0x691674, kPlayerPalette = 0x6aaca8, kDebugLevel = 0x6989c8, kAiMoveActive = 0x69ccd4;
constexpr advstand::g::GogAddr kUpdateButtons = 0x403f60, kHeroLocators = 0x4032e0, kTownLocators = 0x403420;
constexpr advstand::g::GogAddr kQuestLog = 0x4039b0, kResourceDisplay = 0x403f00, kHighlight = 0x4038c0;
constexpr advstand::g::GogAddr kInitialOrigin = 0x419990, kMobilize = 0x4175e0, kElevation = 0x403c40, kAmbientMusic = 0x59a1e0;
constexpr advstand::g::GogAddr kEnvironmentOrigin = 0x4183d0, kHasMobileHero = 0x4bab90, kWidgetClear = 0x5fef60;
constexpr advstand::g::GogAddr kAnimateMove = 0x480380, kDelayTil = 0x4f82f0, kWalkSpeed = 0x698758;
constexpr advstand::g::GogAddr kWidgetSet = 0x5feed0, kTerrainMusic = 0x678330;
}  // namespace c

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(static_cast<uintptr_t>(a));
}

int ReportFault(const EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "  [image fault 0x%08lx at 0x%p]\n", e->ExceptionRecord->ExceptionCode,
                 e->ExceptionRecord->ExceptionAddress);
    return EXCEPTION_EXECUTE_HANDLER;
}

template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (ReportFault(GetExceptionInformation())) {
        return false;
    }
}

uint32_t Get32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

uint32_t PackPoint(Point p) {
    return (uint32_t(uint16_t(p.x)) & 0x3ff) | ((uint32_t(uint16_t(p.y)) & 0x3ff) << 16) |
           ((uint32_t(uint16_t(p.z)) & 0xf) << 26);
}
Point UnpackPoint(uint32_t v) {
    return Point::Make(int(v & 0x3ff), int((v >> 16) & 0x3ff), int((v >> 26) & 0xf));
}

// The case's outside world, read by both sides' traps.
struct Case {
    int buildResult = 0;
    std::vector<int> path;  // getStep(i)
    uint32_t costSeed = 0;
    int mouseX = 0, mouseY = 0;
    bool mobileHero = false;
};
Case g_case;

struct Recorded {
    std::vector<std::array<int, 4>> broadcasts;
    std::vector<int> pointers;
    int demobilized = 0, seeds = 0, window = 0, mobilized = 0;
    std::vector<int> elevations, music, buttons;
    std::vector<uint32_t> environment;
    bool operator==(const Recorded& o) const {
        return broadcasts == o.broadcasts && pointers == o.pointers && demobilized == o.demobilized &&
               seeds == o.seeds && window == o.window && mobilized == o.mobilized && elevations == o.elevations &&
               music == o.music && buttons == o.buttons && environment == o.environment;
    }
};
Recorded g_ref;

alignas(4) uint8_t g_search[0x70];
alignas(4) uint8_t g_pathCells[64][16];
uint32_t g_pathPtrs[64];
alignas(4) uint8_t g_mouse[0x80];

int Cost(uint32_t start, int dir, int moveLeft) {
    start &= 0x3fff03ffu;  // x:10, y:10, z:4 (the other bits of the image's point are whatever was there)
    uint32_t h = (start * 2654435761u) ^ (uint32_t(dir) * 40503u) ^ g_case.costSeed ^ (uint32_t(moveLeft) * 97u);
    h ^= h >> 13;
    return int(h % 260);
}

int __fastcall RefBuildPath(void*, void*, void*, int) { return g_case.buildResult; }
// getTerrainCost(hero, start, direction, moveLeft) is fastcall with the type_point on the stack: ECX the hero, EDX the
// direction.
int __fastcall RefTerrainCost(void*, int dir, uint32_t start, int moveLeft) { return Cost(start, dir, moveLeft); }
void __fastcall RefBroadcast(void*, void*, int a, int b, int d, int e) { g_ref.broadcasts.push_back({a, b, d, e}); }
void __fastcall RefSetPointer(void* mm, void*, int frame, int) {
    g_ref.pointers.push_back(frame);
    std::memcpy(static_cast<uint8_t*>(mm) + 0x50, &frame, 4);
}
void __fastcall RefMouseCoords(void*, void*, int* x, int* y) {
    *x = g_case.mouseX;
    *y = g_case.mouseY;
}
void __fastcall RefDemobilize(void*, void*, int, int) { ++g_ref.demobilized; }
void __fastcall RefSeedTo(void*, void*, uint32_t) { ++g_ref.seeds; }
void __fastcall RefWindow1(void*, void*, int) { ++g_ref.window; }
void __fastcall RefWindow2(void*, void*, int, int) { ++g_ref.window; }
void __fastcall RefWindow3(void*, void*, int, int, int) { ++g_ref.window; }
uint32_t g_windowVtable[16];
void __fastcall RefMobilize(void*, void*, int, int, int) { ++g_ref.mobilized; }
uint8_t __fastcall RefElevation(void*, void*, int level) {
    g_ref.elevations.push_back(level);
    return 1;
}
void __fastcall RefMusic(void*, void*, int id) { g_ref.music.push_back(id); }
void __fastcall RefEnvironment(void*, void*, uint32_t point, int) { g_ref.environment.push_back(point & 0x3fff03ffu); }
uint8_t __fastcall RefHasMobile(void*, void*) { return g_case.mobileHero ? 1 : 0; }
void __fastcall RefWidgetClear(void*, void*, int id, int) { g_ref.buttons.push_back(id * 2); }
void __fastcall RefWidgetSet(void*, void*, int id, int) { g_ref.buttons.push_back(id * 2 + 1); }

std::vector<uint32_t> g_refDelays;
void __fastcall RefDelayTil(uint32_t time, void*) { g_refDelays.push_back(time); }
uint32_t Sum(const std::vector<uint16_t>& screen) {
    uint32_t sum = 2166136261u;
    if (uistand::g_surface.deep) {  // without the pixels' unused high byte
        for (size_t i = 0; i < screen.size(); ++i) sum = (sum ^ (i % 2 ? screen[i] & 0xffu : screen[i])) * 16777619u;
        return sum;
    }
    for (const uint16_t p : screen) sum = (sum ^ p) * 16777619u;
    return sum;
}

}  // namespace

TEST(Diff_AdvMapControl) {
    if (ref::CurrentBuild() == ref::Build::Rus) SKIP("GOG (or the HD stand) only");
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    advstand::Stand as(s);
    if (!as.Ok()) {
        test::Fail(__FILE__, __LINE__, "the view's DEFs or the stand");
        return;
    }
    // The traps of the control code.
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    auto jump = [&](uint32_t at, const void* to) {
        patches.push_back(std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, to)));
    };
    jump(c::kSeedTo, reinterpret_cast<const void*>(&RefSeedTo));
    jump(c::kBuildPath, reinterpret_cast<const void*>(&RefBuildPath));
    jump(c::kTerrainCost, reinterpret_cast<const void*>(&RefTerrainCost));
    jump(c::kBroadcast, reinterpret_cast<const void*>(&RefBroadcast));
    jump(c::kSetPointer, reinterpret_cast<const void*>(&RefSetPointer));
    jump(c::kMouseCoords, reinterpret_cast<const void*>(&RefMouseCoords));
    jump(c::kDemobilize, reinterpret_cast<const void*>(&RefDemobilize));
    jump(c::kUpdateButtons, reinterpret_cast<const void*>(&RefWindow2));
    jump(c::kHeroLocators, reinterpret_cast<const void*>(&RefWindow3));
    jump(c::kTownLocators, reinterpret_cast<const void*>(&RefWindow3));
    jump(c::kQuestLog, reinterpret_cast<const void*>(&RefWindow1));
    jump(c::kResourceDisplay, reinterpret_cast<const void*>(&RefWindow2));
    jump(c::kHighlight, reinterpret_cast<const void*>(&RefWindow1));
    jump(c::kMobilize, reinterpret_cast<const void*>(&RefMobilize));
    jump(c::kElevation, reinterpret_cast<const void*>(&RefElevation));
    jump(c::kAmbientMusic, reinterpret_cast<const void*>(&RefMusic));
    jump(c::kEnvironmentOrigin, reinterpret_cast<const void*>(&RefEnvironment));
    jump(c::kHasMobileHero, reinterpret_cast<const void*>(&RefHasMobile));
    jump(c::kWidgetClear, reinterpret_cast<const void*>(&RefWidgetClear));
    jump(c::kWidgetSet, reinterpret_cast<const void*>(&RefWidgetSet));
    std::vector<std::unique_ptr<advstand::SavedGlobal>> saved;
    for (uint32_t a : {c::kSearchArray, c::kMouseManager, c::kScrollSpeed, c::kLastScroll, c::kPlayerPalette,
                       c::kDebugLevel, c::kAiMoveActive})
        saved.push_back(std::make_unique<advstand::SavedGlobal>(a, 4));
    // The stand-in search and mouse only while the cases run: newMap uses the image's searchArray.
    const uint32_t imageSearch = At<uint32_t>(c::kSearchArray), imageMouse = At<uint32_t>(c::kMouseManager);
    // The adventure window's drawWindow is its vtable's slot 5 (the bottom view's updBottomView is the stand's).
    for (uint32_t& e : g_windowVtable) e = uint32_t(uintptr_t(&RefWindow3));
    {
        const uint32_t vt = uint32_t(uintptr_t(g_windowVtable));
        std::memcpy(as.refAdvWindow, &vt, 4);
    }
    alignas(4) static uint8_t refPlayerPalette[0x220];
    At<uint32_t>(c::kPlayerPalette) = uint32_t(uintptr_t(refPlayerPalette));
    h3::res::Palette16 playerPalette{};

    uint8_t* g = s.ls->g;
    h3::map::NewMapGame game;
    std::map<std::string, int> counts;
    int bad = 0, mapsRun = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size() && bad < 10; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        At<uint32_t>(c::kSearchArray) = imageSearch;
        At<uint32_t>(c::kMouseManager) = imageMouse;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(false).empty()) {
            ++counts["maps skipped (newMap)"];
            continue;
        }
        ++mapsRun;
        At<uint32_t>(c::kSearchArray) = uint32_t(uintptr_t(g_search));
        At<uint32_t>(c::kMouseManager) = uint32_t(uintptr_t(g_mouse));
        as.BindMap(game);
        AdvMapWorld& w = as.world;
        AdvControlWorld cw;
        cw.levels = game.map.map.body.underground ? 2 : 1;
        std::mt19937 r(uint32_t(mi * 104729 + 11));
        std::mt19937 originR(uint32_t(mi * 6053 + 29));  // uitest9
        const size_t routeCells = size_t(cw.levels) * size_t(w.mapWidth) * size_t(w.mapHeight);
        std::vector<uint16_t> myRoute(routeCells), refRoute(routeCells);
        std::vector<int32_t> mapHeroes;
        for (const h3::game::HeroState& h : game.heroes)
            if (h.z >= 0 && h.owner >= 0 && h.owner < 8) mapHeroes.push_back(h.id);

        const int cases = test::Full() ? 40 : 12;
        for (int k = 0; k < cases && bad < 10; ++k) {
            const std::string where = name + " case " + std::to_string(k);
            // The state both sides start from.
            const int p = Between(r, 0, 7);
            uint8_t* player = nmtest::PlayerAt(g, p);
            const uint8_t savedLocal = player[0xe1], savedHuman = player[0xe2];
            player[0xe1] = uint8_t(r() % 3 != 0);
            player[0xe2] = uint8_t(r() % 3 != 0);
            const uint8_t ourHuman = game.players[size_t(p)].human;
            game.players[size_t(p)].human = player[0xe2];
            At<uint32_t>(advstand::g::kCurrentPlayer) = uint32_t(uintptr_t(player));
            w.localPlayer = p;
            w.currentPlayerHuman = player[0xe2] != 0;
            w.currentPlayerLocalHuman = ref::CallThis<bool>(c::kIsLocalHuman, static_cast<void*>(player));
            int32_t hero = -1;
            if (!mapHeroes.empty() && r() % 5 != 0) hero = mapHeroes[r() % mapHeroes.size()];
            w.currentHero = w.localHero = hero;
            nmtest::Put32(player + 4, uint32_t(hero));
            game.players[size_t(p)].currentHero = hero;
            h3::game::HeroState* h = hero >= 0 ? &game.heroes[size_t(hero)] : nullptr;
            h3::game::HeroState savedHero;
            if (h) {
                savedHero = *h;
                h->destX = r() % 4 == 0 ? -1 : Between(r, 0, w.mapWidth - 1);
                h->destY = Between(r, 0, w.mapHeight - 1);
                h->destZ = int16_t(Between(r, 0, cw.levels - 1));
                h->movement = Between(r, 0, 2500);
                uint8_t* he = nmtest::HeroAt(g, hero);
                nmtest::Put32(he + 0x35, uint32_t(h->destX));
                nmtest::Put32(he + 0x39, uint32_t(h->destY));
                std::memcpy(he + 0x3d, &h->destZ, 2);
                nmtest::Put32(he + 0x4d, uint32_t(h->movement));
            }
            cw.debugLevel = r() % 4 == 0;
            cw.aiHeroMoveActive = r() % 2;
            At<int32_t>(c::kDebugLevel) = cw.debugLevel;
            At<int32_t>(c::kAiMoveActive) = cw.aiHeroMoveActive;
            w.visibilityBit = uint8_t(1u << (r() % 8));
            w.completeDrawEnabled = 1;
            w.completeDrawAllCells = 0;
            w.drawingPuzzle = 0;
            w.specialHideCursor = 0;
            w.inViewWorld = 0;
            as.WriteWorld(w);
            AdvMapView v;
            v.radarOrigin = Point::Make(Between(r, -w.layout.viewCX, w.mapWidth - 1 - w.layout.viewCX),
                                        Between(r, -w.layout.viewCY, w.mapHeight - 1 - w.layout.viewCY),
                                        Between(r, 0, cw.levels - 1));
            v.animCtr = Between(r, 0, 1000);
            v.showRoute = r() % 2;
            v.heroLogoShowing = r() % 4 == 0;
            for (size_t i = 0; i < routeCells; ++i) myRoute[i] = refRoute[i] = r() % 9 == 0 ? uint16_t(Between(r, 1, 40)) : 0;
            const uint32_t clock0 = uint32_t(r());
            uint32_t myTimer = clock0 + uint32_t(Between(r, -300, 300)), myLast = clock0 - uint32_t(Between(r, 0, 200));
            int32_t mySpeed = Between(r, -1, 3);
            int myFrame = Between(r, 0, 40);
            const uint32_t timer0 = myTimer, last0 = myLast;
            const int32_t speed0 = mySpeed;
            const int frame0 = myFrame;
            g_case = Case();
            g_case.costSeed = uint32_t(r());
            const int len = Between(r, 0, 14);
            for (int i = 0; i < len; ++i) g_case.path.push_back(Between(r, 0, 7));
            g_case.buildResult = r() % 5 == 0 ? 0 : len;
            g_case.mouseX = r() % 2 ? Between(r, -5, 30) : Between(r, w.layout.w - 30, w.layout.w + 5);
            g_case.mouseY = r() % 2 ? Between(r, -5, 30) : Between(r, w.layout.h - 30, w.layout.h + 5);
            if (r() % 4 == 0) g_case.mouseY = Between(r, 0, w.layout.h - 1);
            for (uint16_t& e : playerPalette) e = uint16_t(r());
            advstand::WritePalette(refPlayerPalette, playerPalette);
            // 0 showRoute, 1 hideRoute, 2 screenScroll, 3 checkScreenScroll, 4 redraw, 5 setInitialMapOrigin
            const int op = Between(r, 0, 5);
            g_case.mobileHero = r() % 2;
            const int8_t townChoice = int8_t(Between(r, -1, int(game.towns.size()) - 1));
            const int8_t savedTown = int8_t(player[0x3f]);
            player[0x3f] = uint8_t(townChoice);
            const int8_t ourTown = game.players[size_t(p)].currentTown;
            game.players[size_t(p)].currentTown = townChoice;
            // uitest9: setInitialMapOrigin on half its cases (their own stream) for a local human with no current town
            // and the view's origin far off the map (left from a larger map of an earlier game: advManager keeps it):
            // mobilizeCurrHero (the stand's) leaves it, and the map centre's cell is the inlined getCell's
            // invalid-point arm (cell 0, 0, 0).
            if (op == 5 && originR() % 2) {
                player[0xe1] = player[0xe2] = 1;
                game.players[size_t(p)].human = 1;
                w.currentPlayerHuman = w.currentPlayerLocalHuman = true;
                player[0x3f] = 0xff;
                game.players[size_t(p)].currentTown = -1;
                // A larger map's origin: up to (242, 243) (a 252-cell map's last view; the scroll keeps it at -9, -8 or more).
                const int side = int(originR() % 3);
                v.radarOrigin = Point::Make(side != 1 ? Between(originR, w.mapWidth - 8, std::max(w.mapWidth - 8, 242))
                                                       : Between(originR, -9, w.mapWidth - 10),
                                            side != 0 ? Between(originR, w.mapHeight - 7, std::max(w.mapHeight - 7, 243))
                                                       : Between(originR, -8, w.mapHeight - 9),
                                            v.radarOrigin.z);
                as.WriteWorld(w);
                ++counts["uitest9: setInitialMapOrigin with the origin off the map"];
            }
            // A scroll next to the map's edges on half its cases (their own stream): the view's first and last places, where
            // a limit of one cell more or less shows.
            if ((op == 2 || op == 3) && originR() % 2) {
                constexpr int kNear = 6;
                const int cx = w.layout.viewCX, cy = w.layout.viewCY;
                v.radarOrigin.x = originR() % 2 ? Between(originR, -cx, kNear - cx)
                                                : Between(originR, w.mapWidth - 1 - cx - kNear, w.mapWidth - 1 - cx);
                v.radarOrigin.y = originR() % 2 ? Between(originR, -cy, kNear - cy)
                                                : Between(originR, w.mapHeight - 1 - cy - kNear, w.mapHeight - 1 - cy);
                ++counts["a scroll next to the map's edges"];
            }
            w.currentPlayer = p;
            InitialOriginState myInit, theirInit;
            const bool b1 = r() % 2, b2 = r() % 2, b3 = r() % 2;
            const int dir = Between(r, 0, 7);

            // Ours.
            as.Reset(uint32_t(r()));
            AdvMapView mine = v;
            mine.routeArray = myRoute.data();
            mine.routeCount = myRoute.size();
            Recorded ours;
            AdvMapHost host;
            uistand::g_clock = clock0;
            host.time = [] { return uistand::ClockTime(); };
            host.animationTimer = &myTimer;
            host.scrollSpeed = &mySpeed;
            host.lastScrollTime = &myLast;
            host.mouseCoords = [](int& x, int& y) {
                x = g_case.mouseX;
                y = g_case.mouseY;
            };
            host.pointerFrame = [&] { return myFrame; };
            host.setPointer = [&](int f) {
                ours.pointers.push_back(f);
                myFrame = f;
            };
            host.demobilizeCurrHero = [&] { ++ours.demobilized; };
            host.broadcast = [&](int a, int b, int d, int e) { ours.broadcasts.push_back({a, b, d, e}); };
            host.seedTo = [&](Point) { ++ours.seeds; };
            host.buildPath = [] { return g_case.buildResult; };
            host.pathSteps = [] { return g_case.path; };
            host.terrainCost = [](const h3::game::HeroState&, Point start, int d, int left) {
                return Cost(PackPoint(start), d, left);
            };
            host.redrawWindow = [&] { ours.window += 7; };  // the image's updBottomView is the stand's (not counted)
            switch (op) {
            case 0: ShowRoute(mine, w, cw, host, b1, b2, b3); break;
            case 1: HideRoute(mine, w, cw, host, b1, b2, b3); break;
            case 2: ScreenScroll(mine, w, host, dir, b1); break;
            case 3: CheckScreenScroll(mine, w, host); break;
            case 4: RedrawAdvScreen(mine, w, host, playerPalette, b1, b2); break;
            case 5: {
                InitialOriginHost ih;
                ih.mobilizeCurrHero = [&] { ++ours.mobilized; };
                ih.setElevationToggleImage = [&](int level) { ours.elevations.push_back(level); };
                ih.switchAmbientMusic = [&](int id) { ours.music.push_back(id); };
                ih.setEnvironmentOrigin = [&](Point p0) { ours.environment.push_back(PackPoint(p0)); };
                ih.hasMobileHero = [] { return g_case.mobileHero; };
                ih.nextHeroButton = [&](bool dimmed) { ours.buttons.push_back(11 * 2 + (dimmed ? 1 : 0)); };
                ih.terrainMusic = reinterpret_cast<const uint8_t*>(uintptr_t(c::kTerrainMusic));
                myInit.seedingValid = 1;
                if (!SetInitialMapOrigin(mine, w, ih, myInit)) ++mine.undefined;
                break;
            }
            }
            const uint32_t myClock = uistand::g_clock;
            static const char* const kOps[6] = {"showRoute", "hideRoute", "screenScroll", "checkScreenScroll",
                                                "redraw", "setInitialMapOrigin"};
            const int32_t ourDestX = h ? h->destX : 0, ourDestY = h ? h->destY : 0;
            auto restore = [&] {
                player[0xe1] = savedLocal;
                player[0xe2] = savedHuman;
                player[0x3f] = uint8_t(savedTown);
                game.players[size_t(p)].currentTown = ourTown;
                game.players[size_t(p)].human = ourHuman;
                if (h) {
                    *h = savedHero;
                    uint8_t* he = nmtest::HeroAt(g, hero);
                    nmtest::Put32(he + 0x35, uint32_t(h->destX));
                    nmtest::Put32(he + 0x39, uint32_t(h->destY));
                    std::memcpy(he + 0x3d, &h->destZ, 2);
                    nmtest::Put32(he + 0x4d, uint32_t(h->movement));
                }
            };
            if (mine.undefined) {
                ++counts[std::string(kOps[op]) + " not run (the original writes outside the route)"];
                restore();
                continue;
            }

            // The image's, from the same state (its hero and player bytes are the case's; ours only changed ours).
            AdvMapView start = v;
            start.routeArray = refRoute.data();
            start.routeCount = refRoute.size();
            as.WriteView(start);
            g_ref = Recorded();
            std::memset(g_search, 0, sizeof g_search);
            for (size_t i = 0; i < g_case.path.size(); ++i) {
                std::memset(g_pathCells[i], 0, 16);
                nmtest::Put32(g_pathCells[i] + 4, uint32_t(g_case.path[i]) << 12);
                g_pathPtrs[i] = uint32_t(uintptr_t(g_pathCells[i]));
            }
            nmtest::Put32(g_search + 0x4c, uint32_t(uintptr_t(g_pathPtrs)));
            nmtest::Put32(g_search + 0x50, uint32_t(uintptr_t(g_pathPtrs + g_case.path.size())));
            nmtest::Put32(g_search + 0x54, uint32_t(uintptr_t(g_pathPtrs + 64)));
            At<uint32_t>(advstand::g::kTimers) = timer0;
            At<uint32_t>(c::kLastScroll) = last0;
            At<int32_t>(c::kScrollSpeed) = speed0;
            std::memcpy(g_mouse + 0x50, &frame0, 4);
            uistand::g_clock = clock0;
            void* adv = s.adv.data();
            const bool ran = Guarded([&] {
                switch (op) {
                case 0: ref::CallThis<void>(c::kShowRoute, adv, int(b1), int(b2), int(b3)); break;
                case 1: ref::CallThis<void>(c::kHideRoute, adv, int(b1), int(b2), int(b3)); break;
                case 2: ref::CallThis<void>(c::kScreenScroll, adv, dir, int(b1)); break;
                case 3: ref::CallThis<void>(c::kCheckScroll, adv); break;
                case 4: ref::CallThis<void>(c::kRedraw, adv, int(b1), int(b2)); break;
                case 5:
                    nmtest::Put32(static_cast<uint8_t*>(adv) + 0x50, 1);
                    ref::CallThis<void>(c::kInitialOrigin, adv);
                    break;
                }
            });
            const uint8_t* he = h ? nmtest::HeroAt(g, hero) : nullptr;
            const int32_t theirDestX = he ? int32_t(Get32(he + 0x35)) : 0;
            const int32_t theirDestY = he ? int32_t(Get32(he + 0x39)) : 0;
            restore();
            if (!ran) {
                fail(where + ": the image's " + kOps[op] + " faulted");
                continue;
            }
            ++counts[std::string(kOps[op]) + " compared"];
            AdvMapView theirs = v;
            as.ReadView(theirs);
            const uint8_t* advb = s.adv.data();
            theirInit.lastTerrain = int32_t(Get32(advb + 0x58));
            theirInit.seedingValid = int32_t(Get32(advb + 0x50));
            const Point theirOrigin = UnpackPoint(Get32(advb + 0xe4));
            const int32_t theirShow = int32_t(Get32(advb + 0x4c));
            int32_t theirFrame = 0;
            std::memcpy(&theirFrame, g_mouse + 0x50, 4);
            std::string d;
            if (myRoute != refRoute) {
                size_t i = 0;
                while (myRoute[i] == refRoute[i]) ++i;
                d = "the route array at cell " + std::to_string(i % size_t(w.mapWidth)) + ", " +
                    std::to_string(i / size_t(w.mapWidth)) + ": " + std::to_string(refRoute[i]) + "/" +
                    std::to_string(myRoute[i]) + " (path of " + std::to_string(g_case.path.size()) + " from " +
                    std::to_string(savedHero.x) + ", " + std::to_string(savedHero.y) + ", " +
                    std::to_string(savedHero.z) + ")";
            }
            else if (theirShow != mine.showRoute)
                d = "showRoute " + std::to_string(theirShow) + "/" + std::to_string(mine.showRoute);
            else if (theirDestX != ourDestX || theirDestY != ourDestY)
                d = "the destination";
            else if (!(g_ref == ours))
                d = "the calls (broadcasts " + std::to_string(g_ref.broadcasts.size()) + "/" +
                    std::to_string(ours.broadcasts.size()) + ", pointers " + std::to_string(g_ref.pointers.size()) +
                    "/" + std::to_string(ours.pointers.size()) + ", demobilized " + std::to_string(g_ref.demobilized) +
                    "/" + std::to_string(ours.demobilized) + ", window " + std::to_string(g_ref.window) + "/" +
                    std::to_string(ours.window) + ")";
            else if (theirOrigin.x != mine.radarOrigin.x || theirOrigin.y != mine.radarOrigin.y ||
                     theirOrigin.z != mine.radarOrigin.z)
                d = "the origin";
            else if (At<int32_t>(c::kScrollSpeed) != mySpeed || At<uint32_t>(c::kLastScroll) != myLast ||
                     At<uint32_t>(advstand::g::kTimers) != myTimer || theirFrame != myFrame)
                d = "the speed, scroll time, animation timer or pointer frame";
            else if (op == 5 && (theirInit.lastTerrain != myInit.lastTerrain ||
                                 theirInit.seedingValid != myInit.seedingValid ||
                                 int32_t(Get32(advb + 0xec)) != mine.lastHoverX ||
                                 int32_t(Get32(advb + 0xf0)) != mine.lastHoverY))
                d = "the terrain, the seeding flag or the hover cell";
            else if (uistand::g_clock != myClock)
                d = "the clock reads";
            else if (theirs.animCtr != mine.animCtr || theirs.heroLogoShowing != mine.heroLogoShowing)
                d = "the animation tick or the logo";
            else if (std::string px = advstand::ScreenDifference(as.myScreen, as.refScreen); !px.empty())
                d = "the screen at " + px;
            else if (as.myUpdates != advstand::Stand::refUpdates)
                d = "the update rectangles";
            if (!d.empty()) fail(where + " " + kOps[op] + ": " + d);
        }
    }
    std::printf("  advmap control: %d maps\n", mapsRun);
    for (const auto& [why, n] : counts) std::printf("    %s: %d\n", why.c_str(), n);
    CHECK(mapsRun > 0);
}

// advManager::animateMove GOG 0x480380: a hero of the map walks one cell in every direction and at every walk speed.
// The image moves its hero, sets the origin and draws the frames; ours is adv::AnimateMove's origin (the hero's cell in
// the view's centre) and WalkFrames. Compared: every frame as it is shown (the screen's sum, the update's rectangle, the
// pause) and the last screen pixel by pixel.
namespace {
// A hero's cell on both sides, put back at the end.
class HeroPlace {
public:
    HeroPlace(h3::game::HeroState& h, uint8_t* image) : h_(h), image_(image), x_(h.x), y_(h.y) {}
    ~HeroPlace() { Move(x_, y_); }
    HeroPlace(const HeroPlace&) = delete;
    HeroPlace& operator=(const HeroPlace&) = delete;
    void Move(int x, int y) const {
        h_.x = int16_t(x), h_.y = int16_t(y);
        const int16_t at[2] = {int16_t(x), int16_t(y)};
        std::memcpy(image_, at, sizeof at);
    }

private:
    h3::game::HeroState& h_;
    uint8_t* image_;
    int x_, y_;
};
// The cells around a point explored by everybody on both sides, put back at the end.
class ExploredCells {
public:
    ExploredCells(h3::map::NewMapGame& game, int x, int y, int z, bool on) : ours_(game.map.map.body.tileVision) {
        if (!on) return;
        image_ = *h3mtest::At<uint8_t*>(h3mtest::a::kTileVision);
        was_ = ours_;
        constexpr int kAround = 4, kCellBytes = 2;
        const int size = game.map.map.body.size;
        for (int cy = std::max(0, y - kAround); cy <= std::min(size - 1, y + kAround); ++cy)
            for (int cx = std::max(0, x - kAround); cx <= std::min(size - 1, x + kAround); ++cx)
                ours_[size_t((int64_t(z) * size + cy) * size + cx) * kCellBytes] = 0xff;
        std::memcpy(image_, ours_.data(), ours_.size());
    }
    ~ExploredCells() {
        if (!On()) return;
        ours_ = was_;
        std::memcpy(image_, ours_.data(), ours_.size());
    }
    ExploredCells(const ExploredCells&) = delete;
    ExploredCells& operator=(const ExploredCells&) = delete;
    bool On() const { return image_ != nullptr; }

private:
    std::vector<uint8_t>& ours_;
    std::vector<uint8_t> was_;
    uint8_t* image_ = nullptr;
};
// The beach flag of a cell on both sides, put back at the end (a boat there has no froth).
class BeachCell {
public:
    BeachCell(h3::map::NewMapGame& game, uint8_t* g, int x, int y, int z, bool on) {
        h3::map::MapBody& body = game.map.map.body;
        const size_t i = size_t((int64_t(z) * body.size + y) * body.size + x);
        if (!on || i >= body.cells.size()) return;
        cell_ = &body.cells[i];
        image_ = const_cast<uint8_t*>(h3mtest::Ptr(g + h3mtest::o::kFullMap + 0xD0)) + i * h3::map::kCellSize + kFlagsAt;
        was_ = cell_->flags;
        Put(decltype(was_)(was_ | kBeach));
    }
    ~BeachCell() {
        if (cell_) Put(was_);
    }
    BeachCell(const BeachCell&) = delete;
    BeachCell& operator=(const BeachCell&) = delete;

private:
    static constexpr size_t kFlagsAt = 0x0c;
    static constexpr uint32_t kBeach = 0x200;
    using Flags = decltype(h3::map::MapCell::flags);
    void Put(Flags f) const {
        cell_->flags = f;
        std::memcpy(image_, &f, sizeof f);
    }
    h3::map::MapCell* cell_ = nullptr;
    uint8_t* image_ = nullptr;
    Flags was_ = 0;
};
}  // namespace

TEST(Diff_AdvMapWalk) {
    if (ref::CurrentBuild() == ref::Build::Rus) SKIP("GOG (or the HD stand) only");
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(test::OriginalDir());
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    advstand::Stand as(s);
    if (!as.Ok()) {
        test::Fail(__FILE__, __LINE__, "the view's DEFs or the stand");
        return;
    }
    const uistand::BytePatch delay(c::kDelayTil, uistand::Jump(c::kDelayTil, reinterpret_cast<const void*>(&RefDelayTil)));
    const advstand::SavedGlobal savedSpeed(c::kWalkSpeed, 8);
    std::vector<uint32_t> mySums, refSums, myDelays;
    struct ShownReset {
        ~ShownReset() { advstand::Stand::refShown = nullptr; }
    } reset;
    advstand::Stand::refShown = [&] { refSums.push_back(Sum(as.refScreen)); };
    const auto recorded = as.world.updateScreen;
    as.world.updateScreen = [&](int x, int y, int w, int h) {
        recorded(x, y, w, h);
        mySums.push_back(Sum(as.myScreen));
    };
    uint8_t* g = s.ls->g;
    h3::map::NewMapGame game;
    int bad = 0, mapsRun = 0, walks = 0, skipped = 0, undefined = 0, edges = 0, boats = 0;
    size_t frames = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size() && bad < 10; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(false).empty()) {
            ++skipped;
            continue;
        }
        as.BindMap(game);
        AdvMapWorld& w = as.world;
        std::vector<int32_t> mapHeroes;
        for (const h3::game::HeroState& h : game.heroes)
            if (h.z >= 0 && h.owner >= 0 && h.owner < 8) mapHeroes.push_back(h.id);
        if (mapHeroes.empty()) continue;
        ++mapsRun;
        std::mt19937 r(uint32_t(mi * 6151 + 7));
        const size_t cells = size_t(game.map.map.body.underground ? 2 : 1) * size_t(w.mapWidth) * size_t(w.mapHeight);
        std::vector<uint16_t> route(cells);
        for (uint16_t& a : route) a = r() % 9 == 0 ? uint16_t(Between(r, 1, 40)) : 0;
        const int cases = test::Full() ? 20 : 5;
        for (int k = 0; k < cases && bad < 10; ++k) {
            static const int kDx[8] = {0, 1, 1, 1, 0, -1, -1, -1}, kDy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
            int dir = Between(r, 0, 7);
            const int speed = Between(r, 0, 4), p = Between(r, 0, 7);
            const int32_t hero = mapHeroes[r() % mapHeroes.size()];
            h3::game::HeroState& h = game.heroes[size_t(hero)];
            const HeroPlace place(h, nmtest::HeroAt(g, hero));
            // Half of the walks at the map's edges (drawCursorAlpha cuts its picture there), a third in a boat.
            if (r() % 2) {
                const auto edge = [&](int size) { return r() % 2 ? Between(r, 0, 3) : size - 1 - Between(r, 0, 3); };
                const int x = r() % 3 ? edge(w.mapWidth) : Between(r, 0, w.mapWidth - 1);
                const int y = r() % 3 ? edge(w.mapHeight) : Between(r, 0, w.mapHeight - 1);
                while (x - kDx[dir] < 0 || x - kDx[dir] >= w.mapWidth || y - kDy[dir] < 0 || y - kDy[dir] >= w.mapHeight)
                    dir = Between(r, 0, 7);
                place.Move(x, y);
                ++edges;
            }
            const advstand::BoatHero boat(game, g, {hero}, r);
            boats += boat.On();
            // Two boats in three sail east or west: only there the boats' shadow reaches the third column of the row above.
            if (const int side = r() % 2 ? 2 : 6;
                boat.On() && r() % 3 && h.x - kDx[side] >= 0 && h.x - kDx[side] < w.mapWidth)
                dir = side;
            // Half of the boats beside a beach: without the froth, which covers that shadow everywhere else.
            const BeachCell beach(game, g, h.x, h.y, h.z, boat.On() && r() % 2);
            const std::string where = name + " case " + std::to_string(k) + " (direction " + std::to_string(dir) +
                                      ", speed " + std::to_string(speed) +
                                      (boat.On() ? ", in a boat" : "") + ", cell " + std::to_string(h.x) + ", " +
                                      std::to_string(h.y) + ")";
            w.localPlayer = w.currentPlayer = p;
            w.currentHero = w.localHero = hero;
            w.currentPlayerHuman = game.players[size_t(p)].human != 0;
            w.visibilityBit = uint8_t(1u << (r() % 8));
            w.completeDrawEnabled = 1;
            w.completeDrawAllCells = r() % 4 == 0;
            // A boat on an explored part of the map: the heroes' own pictures have no shadow in their upper cell, the
            // boats' have, and unexplored cells cover it.
            const ExploredCells explored(game, h.x, h.y, h.z, boat.On() && r() % 4);
            if (explored.On()) w.completeDrawAllCells = 0;
            w.drawingPuzzle = w.specialHideCursor = w.inViewWorld = 0;
            as.WriteWorld(w);
            uint8_t* player = nmtest::PlayerAt(g, p);
            nmtest::Put32(player + 4, uint32_t(hero));
            game.players[size_t(p)].currentHero = hero;
            At<uint32_t>(advstand::g::kCurrentPlayer) = uint32_t(uintptr_t(player));
            for (int q = 0; q < 2; ++q) At<int32_t>(c::kWalkSpeed + 4 * q) = speed;
            AdvMapView v;
            v.radarOrigin = Point::Make(Between(r, 0, w.mapWidth - 1), Between(r, 0, w.mapHeight - 1), 0);
            v.animCtr = Between(r, 0, 1000);
            v.showRoute = r() % 2;
            v.routeArray = route.data();
            v.routeCount = route.size();
            v.drawCursor = 1;
            v.cursorFrameCount = Between(r, 0, 7);
            const uint32_t clock0 = uint32_t(r());

            as.Reset(uint32_t(r()));
            mySums.clear(), refSums.clear(), myDelays.clear(), g_refDelays.clear();
            AdvMapView mine = v;
            mine.radarOrigin = Point::Make(h.x - w.layout.viewCX, h.y - w.layout.viewCY, h.z);
            uistand::g_clock = clock0;
            WalkHost host;
            host.time = [] { return uistand::ClockTime(); };
            host.delayTil = [&](uint32_t t) { myDelays.push_back(t); };
            WalkFrames(mine, w, host, speed, dir, kDx[dir], kDy[dir]);
            if (mine.undefined) {
                ++undefined;
                continue;
            }
            as.WriteView(v);
            uistand::g_clock = clock0;
            uint8_t* he = nmtest::HeroAt(g, hero);
            const int16_t from[2] = {int16_t(h.x - kDx[dir]), int16_t(h.y - kDy[dir])};
            std::memcpy(he, from, 4);
            const bool ran = Guarded([&] {
                ref::CallThis<void>(c::kAnimateMove, static_cast<void*>(s.adv.data()), static_cast<void*>(he), dir,
                                    kDx[dir], kDy[dir]);
            });
            const int16_t to[2] = {int16_t(h.x), int16_t(h.y)};
            const bool moved = std::memcmp(he, to, 4) == 0;
            std::memcpy(he, to, 4);
            if (!ran) {
                fail(where + ": the image's animateMove faulted");
                continue;
            }
            ++walks;
            frames += refSums.size();
            AdvMapView theirs = v;
            as.ReadView(theirs);
            const Point origin = UnpackPoint(Get32(s.adv.data() + 0xe4));
            std::string d;
            if (!moved)
                d = "the hero's cell";
            else if (origin.x != mine.radarOrigin.x || origin.y != mine.radarOrigin.y || origin.z != mine.radarOrigin.z)
                d = "the origin " + std::to_string(origin.x) + ", " + std::to_string(origin.y) + "/" +
                    std::to_string(mine.radarOrigin.x) + ", " + std::to_string(mine.radarOrigin.y);
            else if (as.myUpdates != advstand::Stand::refUpdates)
                d = "the update rectangles";
            else if (g_refDelays != myDelays)
                d = "the pauses";
            else if (std::string px = advstand::ScreenDifference(as.myScreen, as.refScreen); !px.empty())
                d = "the last frame at " + px;
            else if (refSums != mySums)
                d = "a frame before the last";
            else if (theirs.cursorFrameCount != mine.cursorFrameCount || s.adv.data()[0x390] != mine.heroMoving)
                d = "the cursor's frame or the moving flag";
            if (!d.empty()) fail(where + ": " + d);
        }
    }
    std::printf("  advmap walk: %d maps (%d skipped), %d steps of %d frames, %d at the map's edges, %d in a boat; not run "
                "(outside the DEFs): %d\n", mapsRun, skipped, walks, int(frames), edges, boats, undefined);
    CHECK(walks > 0);
}
