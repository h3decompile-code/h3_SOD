// The view-world screen's drawing (h3/ui/advmap/adv_view.h, GOG only) on the adventure map's stand: the test maps
// after newMap on both sides, then TViewWorldWindow::init (the layout, the scale table, the radar) and
// advManager::vwCompleteDraw of the image against the port's at every scale, with the View Earth / Air reveals, random
// centres, levels, local players, vision bits, animation ticks, the all-cells mode and the moving-hero cursor. The
// screens, the layout globals and the window's fields are compared. A case where the port finds the original drawing
// from outside its arrays (AdvMapView::undefined) is counted and not run on the image.
// HdPicture_ViewWorldMap_* (hd_picture_windows.cpp) run it with HD Mod drawing the image's side, on its size and depth:
// fewer maps, each at every scale with the view in both corners and inside, on both levels.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>
#include <string>

#include "difftest/advmap_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/hd_picture.h"
#include "difftest/newmap_stand.h"
#include "difftest/ref_image.h"
#include "h3/res/gzip.h"
#include "h3/ui/advmap/adv_view.h"
#include "test.h"

using namespace h3::ui::advmap;

namespace {

namespace vw {  // GOG addresses
constexpr advstand::g::GogAddr kInit = 0x5fc240, kCompleteDraw = 0x5fc4c0, kBorder = 0x44ff10;
constexpr advstand::g::GogAddr kScale = 0x68c6bc, kScaleFloat = 0x68c6b8, kMines = 0x6aab68, kTerrains = 0x6aab78;
constexpr advstand::g::GogAddr kResources = 0x6aab79, kHalfHeight = 0x6aab7c, kHalfWidth = 0x6aab80, kScaleLine = 0x6aab84;
constexpr advstand::g::GogAddr kArtifacts = 0x6aac08, kTowns = 0x6aac14, kOffsetW = 0x6aac18, kOffsetH = 0x6aac1c;
constexpr advstand::g::GogAddr kIcons = 0x6aac20, kMemoryBuffer = 0x6aac28, kHeroes = 0x6aac30, kObjectTraits = 0x660428;
constexpr advstand::g::GogAddr kSetPointer = 0x50cca0;
}  // namespace vw

uint32_t PackPoint(Point p) {
    return (uint32_t(uint16_t(p.x)) & 0x3ff) | ((uint32_t(uint16_t(p.y)) & 0x3ff) << 16) |
           ((uint32_t(uint16_t(p.z)) & 0xf) << 26);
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

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }
template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}

std::string FirstDiff(const std::vector<uint16_t>& a, const std::vector<uint16_t>& b) {
    if (uistand::g_surface.picture) {
        const uistand::Differing d = uistand::DifferentPixels(a, b);
        if (!d.count) return "";
        std::string at;
        for (int y = d.t; y < d.b + 1 && at.empty(); ++y)
            for (int x = d.l; x < d.r + 1 && at.empty(); ++x) {
                const size_t i = (size_t(y) * size_t(uistand::g_surface.w) + size_t(x)) * (uistand::g_surface.deep ? 2 : 1);
                const auto pixel = [&](const std::vector<uint16_t>& s) {
                    return uistand::g_surface.deep ? uint32_t(s[i]) | uint32_t(s[i + 1] & 0xff) << 16 : uint32_t(s[i]);
                };
                if (pixel(a) == pixel(b)) continue;
                char t[96];
                std::snprintf(t, sizeof t, "pixel (%d, %d) ours %06x HD %06x", x, y, pixel(a), pixel(b));
                at = t;
            }
        return at + ", " + std::to_string(d.count) + " differ in (" + std::to_string(d.l) + ", " + std::to_string(d.t) + ")-(" +
               std::to_string(d.r) + ", " + std::to_string(d.b) + ")";
    }
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i] != b[i]) {
            size_t n = 0;
            int x0 = 800, y0 = 600, x1 = -1, y1 = -1;
            for (size_t j = i; j < a.size(); ++j)
                if (a[j] != b[j]) {
                    ++n;
                    const int x = int(j % 800), y = int(j / 800);
                    x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
                }
            return "pixel (" + std::to_string(i % 800) + ", " + std::to_string(i / 800) + ") ours " +
                   std::to_string(a[i]) + " image " + std::to_string(b[i]) + ", " + std::to_string(n) + " differ in (" + std::to_string(x0) + ", " + std::to_string(y0) + ")-(" + std::to_string(x1) + ", " + std::to_string(y1) + ")";
        }
    return "";
}

void WriteState(const ViewWorldState& s) {
    At<int32_t>(vw::kScale) = s.scale;
    At<float>(vw::kScaleFloat) = s.scaleFloat;
    At<uint8_t>(vw::kMines) = s.viewMines;
    At<uint8_t>(vw::kTerrains) = s.terrains;
    At<uint8_t>(vw::kResources) = s.viewResources;
    At<uint8_t>(vw::kArtifacts) = s.viewArtifacts;
    At<uint8_t>(vw::kTowns) = s.viewTowns;
    At<uint8_t>(vw::kHeroes) = s.viewHeroes;
}

}  // namespace

TEST(Diff_AdvViewWorld) {
    if (ref::CurrentBuild() == ref::Build::Rus) SKIP("GOG (or the HD stand) only");
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    const bool picture = uistand::g_surface.picture;  // against HD Mod
    const int pixelBytes = uistand::g_surface.deep ? 4 : 2;
    hdpicture::HdDraws(false);
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    if (picture) {
        hdpicture::HdDraws(true);
        hdpicture::MakeStartPictures();
        hdpicture::HdDraws(false);
    }
    nmtest::Session session(s);
    advstand::Stand as(s);
    if (!as.Ok()) {
        test::Fail(__FILE__, __LINE__, "the view's DEFs or the stand");
        return;
    }
    std::vector<std::unique_ptr<advstand::SavedGlobal>> saved;
    for (uint32_t a : {vw::kScale, vw::kScaleFloat, vw::kHalfHeight, vw::kHalfWidth, vw::kOffsetW, vw::kOffsetH,
                       vw::kIcons, vw::kMemoryBuffer})
        saved.push_back(std::make_unique<advstand::SavedGlobal>(a, 4));
    for (uint32_t a : {vw::kMines, vw::kTerrains, vw::kResources, vw::kArtifacts, vw::kTowns, vw::kHeroes})
        saved.push_back(std::make_unique<advstand::SavedGlobal>(a, 1));
    saved.push_back(std::make_unique<advstand::SavedGlobal>(vw::kScaleLine, 128));
    std::unique_ptr<uistand::BytePatch> noPointer;
    const auto trapPointer = [&noPointer] {
        noPointer = std::make_unique<uistand::BytePatch>(vw::kSetPointer, std::vector<uint8_t>{0xC2, 0x08, 0x00});
    };
    trapPointer();
    const auto hdDraws = [&](bool on) {  // with the traps out of the way
        if (!picture) return;
        noPointer.reset();
        as.Disarm();
        hdpicture::HdDraws(on);
        as.Arm();
        trapPointer();
    };

    // VWsymbol.def on both sides; the scratch bitmaps.
    h3::res::Def* myIcons = h3::res::LoadDef(s.st.rc, "VWsymbol.def");
    void* refIcons = ref::CallFast<void*>(uint32_t(ref::Addr{0x55c9c0, 0}), "VWsymbol.def");
    if (!myIcons || !refIcons) {
        test::Fail(__FILE__, __LINE__, "VWsymbol.def");
        return;
    }
    h3::ui::Bitmap16 myBuffer(64, 64);
    std::vector<uint8_t> refBufferPixels(size_t(64 * 64 * pixelBytes));
    uistand::RefBitmap refBuffer;
    refBuffer.Set(64, 64, 64 * pixelBytes, refBufferPixels.data());
    At<uint32_t>(vw::kIcons) = uint32_t(uintptr_t(refIcons));
    At<uint32_t>(vw::kMemoryBuffer) = uint32_t(uintptr_t(refBuffer.raw));
    // The decoration flags of akAdvObjectTypeTraits (the image's table, 232 rows of 16 bytes, +0x0c).
    std::vector<uint8_t> decorations(232);
    {
        const uint8_t* rows = reinterpret_cast<const uint8_t*>(uintptr_t(At<uint32_t>(vw::kObjectTraits)));
        for (size_t i = 0; i < decorations.size(); ++i) decorations[i] = rows ? rows[i * 16 + 0x0c] : 0;
    }
    // Two stand-in level buttons for init (borders: hide and show are status messages).
    alignas(4) uint8_t surface[0x40] = {}, underground[0x40] = {};
    ref::CallThis<void*>(vw::kBorder, static_cast<void*>(surface), 686, 538, 32, 32, -1, 1);
    ref::CallThis<void*>(vw::kBorder, static_cast<void*>(underground), 686, 538, 32, 32, -1, 1);

    uint8_t* g = s.ls->g;
    h3::map::NewMapGame game;
    std::map<std::string, int> skipped;
    int bad = 0, mapsRun = 0, draws = 0, undefinedDraws = 0, layouts = 0, boatHeroes = 0, smallRadars = 0;
    int scales[3] = {};
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size() && bad < 10; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        constexpr size_t kPictureMaps = 12;
        if (picture ? mi % std::max<size_t>(1, maps.size() / kPictureMaps) != 0 : !test::Full() && mi % 3 != 0) continue;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        const nmtest::MapRun::Status st = run.Run();
        if (st != nmtest::MapRun::kRan) {
            ++skipped[st == nmtest::MapRun::kNotLoaded ? "not loaded" : "newMap not run or not reproduced"];
            continue;
        }
        if (!run.Compare(false).empty()) {
            ++skipped["newMap differs"];
            continue;
        }
        ++mapsRun;
        as.BindMap(game);
        AdvMapWorld& w = as.world;
        const int levels = game.map.map.body.underground ? 2 : 1;
        std::mt19937 r(uint32_t(mi * 7907 + 5));
        std::vector<int32_t> mapHeroes;
        for (const h3::game::HeroState& h : game.heroes)
            if (h.z >= 0 && h.owner >= 0 && h.owner < 8) mapHeroes.push_back(h.id);

        const int cases = picture ? (test::Full() ? 120 : 12) : test::Full() ? 6 : 3;
        struct Drawing {
            decltype(hdDraws)& set;
            explicit Drawing(decltype(hdDraws)& f) : set(f) { set(true); }
            ~Drawing() { set(false); }
        } const drawing(hdDraws);
        for (int k = 0; k < cases && bad < 10; ++k) {
            ViewWorldState vs;
            static const int kScales[3] = {7, 11, 16};
            static const float kFloats[3] = {7.68f, 11.84f, 16.0f};
            const int sc = picture ? k % 3 : int(r() % 3);
            vs.scale = kScales[sc];
            vs.scaleFloat = kFloats[sc];
            ++scales[sc];
            // advManager::viewWorld's reveal: the adventure options' (0), View Earth's (3) and View Air's (5).
            static const int kWhat[3] = {0, 3, 5};
            const int reveal = int(mi) + k;  // with HD: each spell at each level in turn
            const int what = kWhat[picture ? reveal % 3 : int(r() % 3)];
            ViewWorldReveal(vs, what, picture ? reveal / 3 % 4 : Between(r, 0, 3));
            vs.icons = myIcons;
            vs.memoryBuffer = &myBuffer;
            vs.decorations = &decorations;

            // A hero of the map in a boat (vwDrawHeroPart's and vwDrawHeroPartShadow's boat arms), for this case.
            const advstand::BoatHero boatHero(game, g, mapHeroes, r, 2);
            boatHeroes += boatHero.On();
            AdvMapView v;
            v.animCtr = Between(r, 0, 100000);
            v.drawCursor = r() % 4 == 0;
            v.cursorSequence = Between(r, 0, 9);
            v.cursorFrameCount = v.cursorSequence >= 5 ? Between(r, 0, 7) : 0;
            const int p = Between(r, 0, 7);
            int32_t hero = -1;
            if (!mapHeroes.empty() && r() % 4 != 0) hero = mapHeroes[r() % mapHeroes.size()];
            w.localPlayer = p;
            w.currentHero = w.localHero = hero;
            w.currentPlayerHuman = game.players[size_t(p)].human != 0;
            w.visibilityBit = r() % 3 == 0 ? uint8_t(r()) : uint8_t(1u << (r() % 8));
            w.completeDrawEnabled = 1;
            w.completeDrawAllCells = r() % 10 == 0;
            w.drawingPuzzle = 0;
            w.specialHideCursor = 0;
            w.inViewWorld = 1;
            w.viewWorldScale = vs.scaleFloat;
            as.WriteWorld(w);
            WriteState(vs);
            uint8_t* player = nmtest::PlayerAt(g, p);
            nmtest::Put32(player + 4, uint32_t(hero));
            game.players[size_t(p)].currentHero = hero;
            uistand::At<uint32_t>(advstand::g::kCurrentPlayer) = uint32_t(uintptr_t(player));
            as.Reset(uint32_t(r()));
            as.WriteView(v);

            // init: the layout and the radar.
            Point center = Point::Make(Between(r, -2, w.mapWidth + 1), Between(r, -2, w.mapHeight + 1),
                                       Between(r, 0, levels - 1));
            if (picture && k / 3 < 2)
                center = Point::Make(k / 3 ? w.mapWidth + 1 : -2, k / 3 ? w.mapHeight + 1 : -2, (k / 3 + int(mi)) % levels);
            alignas(4) uint8_t window[0x80] = {};
            nmtest::Put32(window + 0x64, uint32_t(uintptr_t(surface)));
            nmtest::Put32(window + 0x68, uint32_t(uintptr_t(underground)));
            ViewWorldLayout layout;
            ViewWorldInit(vs, w, center, layout);
            AdvMapView radarView = v;
            UpdateRadar(radarView, w, layout.origin, false, true, vs.viewMines, vs.viewHeroes, vs.viewTowns);
            if (radarView.undefined) {
                ++undefinedDraws;
                continue;
            }
            if (!Guarded([&] {
                    ref::CallThis<void>(vw::kInit, static_cast<void*>(window), PackPoint(center), 0);
                })) {
                fail(name + ": the image's init faulted");
                continue;
            }
            ++layouts;
            {
                std::string d;
                uint32_t origin;
                std::memcpy(&origin, window + 0x6c, 4);
                int32_t vwid, vhei;
                std::memcpy(&vwid, window + 0x70, 4);
                std::memcpy(&vhei, window + 0x74, 4);
                if (origin != PackPoint(layout.origin)) d = "origin";
                if (vwid != layout.viewableWidth || vhei != layout.viewableHeight) d = "viewable size";
                if (At<int32_t>(vw::kHalfWidth) != vs.halfWidth || At<int32_t>(vw::kHalfHeight) != vs.halfHeight)
                    d = "half extents";
                if (At<int32_t>(vw::kOffsetW) != vs.centerOffsetW || At<int32_t>(vw::kOffsetH) != vs.centerOffsetH)
                    d = "centre offsets";
                for (int i = 0; i < vs.scale; ++i)
                    if (At<int32_t>(vw::kScaleLine + 4 * uint32_t(i)) != vs.scaleLine[size_t(i)])
                        d = "scale line " + std::to_string(i);
                if (d.empty()) d = FirstDiff(as.myScreen, as.refScreen);
                if (!d.empty()) {
                    fail(name + " case " + std::to_string(k) + " init: " + d);
                    continue;
                }
            }

            // vwCompleteDraw.
            AdvMapView mine = v;
            const Point o = layout.origin;
            VwCompleteDraw(mine, w, vs, o.x, o.y, o.z, layout.viewableWidth, layout.viewableHeight);
            if (mine.undefined) {
                ++undefinedDraws;
                continue;
            }
            if (!Guarded([&] {
                    ref::CallThis<void>(vw::kCompleteDraw, static_cast<void*>(s.adv.data()), int(o.x), int(o.y),
                                        int(o.z), layout.viewableWidth, layout.viewableHeight);
                })) {
                fail(name + ": the image's vwCompleteDraw faulted");
                continue;
            }
            ++draws;
            const std::string d = FirstDiff(as.myScreen, as.refScreen);
            if (!d.empty()) fail(name + " case " + std::to_string(k) + " vwCompleteDraw (scale " +
                                 std::to_string(vs.scale) + "): " + d);
            // HD's radar smooths a map larger than the radar (none of the game's own sizes is): a smaller radar here.
            if (picture && k % 3 == 0) {
                const int whole = w.radarRect.w;
                const int side = std::min(w.mapWidth, 144) - Between(r, 1, 30);
                const auto setSide = [&](int n) {
                    w.radarRect.w = w.radarRect.h = n;
                    as.SetRadarSide(n);
                };
                setSide(side);
                as.Reset(uint32_t(r()));
                AdvMapView mineSmall = v;
                UpdateRadar(mineSmall, w, layout.origin, false, true, vs.viewMines, vs.viewHeroes, vs.viewTowns);
                as.WriteView(v);
                const bool ran = mineSmall.undefined || Guarded([&] {
                    ref::CallThis<void>(advstand::g::kUpdateRadar, static_cast<void*>(s.adv.data()), PackPoint(layout.origin),
                                        0, 1, int(vs.viewMines), int(vs.viewHeroes), int(vs.viewTowns));
                });
                setSide(whole);
                if (mineSmall.undefined) continue;
                ++smallRadars;
                const std::string e = ran ? FirstDiff(as.myScreen, as.refScreen) : "the image's faulted";
                if (!e.empty()) fail(name + " case " + std::to_string(k) + " a radar of " + std::to_string(side) + " for a map of " +
                                     std::to_string(w.mapWidth) + ": " + e);
            }
        }
    }
    s.st.cache.Release(myIcons);
    ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(refIcons))[1], refIcons);
    std::printf("  view world: %d maps, %d layouts, %d draws (%d with a hero in a boat; scales 7/11/16: %d/%d/%d); not run (the original draws "
                "outside its arrays): %d\n",
                mapsRun, layouts, draws, boatHeroes, scales[0], scales[1], scales[2], undefinedDraws);
    for (const auto& [why, n] : skipped) std::printf("    skipped %d: %s\n", n, why.c_str());
    CHECK(mapsRun > 0);
    CHECK(draws > 0);
    if (picture) {
        std::printf("    %d radars smaller than the map\n", smallRadars);
        CHECK(smallRadars > 0);
    }
}
