// The adventure map view (h3/ui/advmap, GOG only): the test maps after newMap on both sides, then the image's
// advManager::completeDraw and updateRadar against the port's into memory screens, at random view positions (the map's
// edges and beyond included), animation ticks, scroll offsets, routes, current heroes (the moving-hero cursor), local
// players and vision bits, the puzzle and all-cells modes and the View Air / Earth reveals; the screens, the update
// rectangles and the view fields drawing changes are compared. A case where the port finds the original drawing from
// outside its arrays (AdvMapView::undefined) is counted and not run on the image.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <functional>
#include <random>
#include <string>

#include "difftest/advmap_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/ref_image.h"
#include "h3/res/gzip.h"
#include "h3/ui/advmap/adv_view.h"
#include "h3/ui/sprite.h"
#include "test.h"

using namespace h3::ui::advmap;

namespace {

constexpr uint32_t kDrawGround = 0x412900;  // advManager::drawGround (GOG)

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

std::string FirstDiff(const std::vector<uint16_t>& a, const std::vector<uint16_t>& b) {
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i] != b[i]) {
            size_t n = 0;
            for (size_t j = i; j < a.size(); ++j) n += a[j] != b[j];
            return "pixel (" + std::to_string(i % 800) + ", " + std::to_string(i / 800) + ") ours " +
                   std::to_string(a[i]) + " image " + std::to_string(b[i]) + ", " + std::to_string(n) + " differ";
        }
    return "";
}

// A random view of the map: its origin around a random cell (the edges and beyond included).
AdvMapView RandomView(std::mt19937& r, const AdvMapWorld& w, int levels, std::vector<uint16_t>& route,
                      const h3::map::NewMapGame& game) {
    AdvMapView v;
    const int cx = Between(r, -3, w.mapWidth + 2), cy = Between(r, -3, w.mapHeight + 2);
    v.radarOrigin = Point::Make(cx - 9, cy - 8, Between(r, 0, levels - 1));
    if (r() % 4 == 0) {
        v.scrollX = Between(r, -32, 32);
        v.scrollY = Between(r, -32, 32);
    }
    v.animCtr = Between(r, 0, 100000);
    v.showRoute = r() % 2;
    v.routeArray = route.data();
    v.routeCount = route.size();
    v.drawCursor = r() % 2;
    v.cursorSequence = Between(r, 0, 9);
    v.cursorFrameCount = v.cursorSequence >= 5 ? Between(r, 0, 7) : 0;  // the stand sequences have one frame
    v.heroMoving = r() % 2;
    v.heroLogoShowing = r() % 3 == 0;
    if (r() % 4 == 0 && !game.map.map.objects.objects.empty()) {
        v.movingObjectIndex = int32_t(r() % game.map.map.objects.objects.size());
        v.movingObjectSequence = Between(r, 0, 3);
        v.movingObjectFrame = Between(r, 0, 1);
    }
    return v;
}

// uitest14: a hacked save's locations past the map (x at the map's width or beyond: type_point::isValid false) for the
// boat hero (another hero than the current one) and every boat, on both sides for one case and put back after:
// drawHeroPart's / drawHeroPartShadow's boat arm and drawBoatPart / drawBoatPartShadow read getCell(0, 0, 0) for the
// beach test (GOG 0x40fef6, 0x410399, 0x4107f1, 0x410a41). The boats and the hero stay found through their cells.
class OffMapLocations {
public:
    OffMapLocations(h3::map::NewMapGame& game, uint8_t* g, int32_t boatHero, int32_t currentHero, int mapWidth,
                    std::mt19937& r)
        : game_(game), g_(g) {
        if (r() % 3 != 0) return;
        on_ = true;
        if (boatHero >= 0 && boatHero != currentHero) {
            hero_ = boatHero;
            heroX_ = game.heroes[size_t(hero_)].x;
            const int16_t x = int16_t(mapWidth + int(r() % 40));
            game.heroes[size_t(hero_)].x = x;
            std::memcpy(nmtest::HeroAt(g, hero_), &x, 2);
        }
        std::vector<h3::map::Boat>& boats = game.map.map.objects.boats;
        uint8_t* image = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(g + kBoats + 4)));
        for (size_t i = 0; image && i < boats.size(); ++i) {
            boatX_.push_back(boats[i].x);
            const uint16_t x = uint16_t(mapWidth + int(r() % 40));
            boats[i].x = x;
            std::memcpy(image + 0x28 * i, &x, 2);
        }
    }
    ~OffMapLocations() {
        if (hero_ >= 0) {
            game_.heroes[size_t(hero_)].x = heroX_;
            std::memcpy(nmtest::HeroAt(g_, hero_), &heroX_, 2);
        }
        std::vector<h3::map::Boat>& boats = game_.map.map.objects.boats;
        uint8_t* image = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(g_ + kBoats + 4)));
        for (size_t i = 0; image && i < boatX_.size() && i < boats.size(); ++i) {
            boats[i].x = boatX_[i];
            std::memcpy(image + 0x28 * i, &boatX_[i], 2);
        }
    }
    OffMapLocations(const OffMapLocations&) = delete;
    OffMapLocations& operator=(const OffMapLocations&) = delete;
    bool On() const { return on_; }

private:
    static constexpr uint32_t kBoats = 0x4e3b8;  // game +0x4e3b8: the boats' vector (0x28 each, x at +0)
    h3::map::NewMapGame& game_;
    uint8_t* g_;
    bool on_ = false;
    int32_t hero_ = -1;
    int16_t heroX_ = 0;
    std::vector<uint16_t> boatX_;
};

}  // namespace

TEST(Diff_AdvMapDraw) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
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
    uint8_t* g = s.ls->g;
    h3::map::NewMapGame game;
    std::map<std::string, int> skipped;
    size_t changedPixels = 0;
    int bad = 0, mapsRun = 0, draws = 0, radars = 0, logos = 0, undefinedDraws = 0, undefinedRadars = 0, boatHeroes = 0, offMapCases = 0, hackedOrigins = 0;
    int edgeDraws = 0, undefinedEdges = 0;  // oor-close-advmap: drawGround on one cell past -16
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    const int arrowFrames = h3::ui::SpriteFrames(*as.sprites.arrow, 0);
    for (size_t mi = 0; mi < maps.size() && bad < 10; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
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
        std::mt19937 r(uint32_t(mi * 7919 + 3));
        std::vector<uint16_t> route(size_t(w.mapWidth) * size_t(w.mapHeight) * size_t(levels));
        std::vector<int32_t> mapHeroes;
        for (const h3::game::HeroState& h : game.heroes)
            if (h.z >= 0 && h.owner >= 0 && h.owner < 8) mapHeroes.push_back(h.id);

        const int cases = test::Full() ? 24 : 8;
        for (int k = 0; k < cases && bad < 10; ++k) {
            for (uint16_t& a : route) a = r() % 6 == 0 ? uint16_t(Between(r, 1, arrowFrames)) : 0;
            AdvMapView v = RandomView(r, w, levels, route, game);
            const int p = Between(r, 0, 7);
            int32_t hero = -1;
            if (!mapHeroes.empty() && r() % 4 != 0) hero = mapHeroes[r() % mapHeroes.size()];
            w.localPlayer = p;
            w.currentHero = w.localHero = hero;
            w.currentPlayerHuman = game.players[size_t(p)].human != 0;
            w.visibilityBit = r() % 3 == 0 ? uint8_t(r()) : uint8_t(1u << (r() % 8));
            w.completeDrawEnabled = r() % 8 != 0;
            w.completeDrawAllCells = r() % 10 == 0;
            w.drawingPuzzle = r() % 10 == 0;
            w.specialHideCursor = r() % 10 == 0;
            w.inViewWorld = r() % 5 == 0;
            static const float kScales[4] = {16.0f, 11.84f, 7.68f, 10.0f};
            w.viewWorldScale = kScales[r() % 4];
            as.WriteWorld(w);
            uint8_t* player = nmtest::PlayerAt(g, p);
            nmtest::Put32(player + 4, uint32_t(hero));
            game.players[size_t(p)].currentHero = hero;
            uistand::At<uint32_t>(advstand::g::kCurrentPlayer) = uint32_t(uintptr_t(player));

            // A hero of the map in a boat (drawHeroPart's and drawHeroPartShadow's boat arms), for this case.
            const advstand::BoatHero boatHero(game, g, mapHeroes, r);
            boatHeroes += boatHero.On();
            std::mt19937 rOff(uint32_t(mi * 2654435761u + uint32_t(k) * 40503u + 14u));
            const OffMapLocations offMap(game, g, boatHero.Hero(), hero, w.mapWidth, rOff);
            offMapCases += offMap.On();
            // The out-of-range recheck (its own stream, re/notes/oor-recheck-advmap.md): a hacked save's hero at x or y of
            // -8 or less centres the view there (the origin is its position - (9, 8)): completeDraw from the origin - 1
            // gives drawGround a negative (coordinate + 16) % 4 (the signed remainder's fix, GOG 0x412b69 / 0x412b79).
            {
                std::mt19937 rO(uint32_t(mi * 1103515245u + uint32_t(k) * 12345u + 57u));
                if (rO() % 6 == 0) {
                    const bool both = rO() % 3 == 0, alongX = rO() % 2 == 0;
                    const int ox = both || alongX ? Between(rO, -40, -16) : v.radarOrigin.x;
                    const int oy = both || !alongX ? Between(rO, -40, -16) : v.radarOrigin.y;
                    v.radarOrigin = Point::Make(ox, oy, v.radarOrigin.z);
                    ++hackedOrigins;
                }
            }
            // oor-close-advmap (its own stream): drawGround alone on one cell past -16 (GOG 0x412900): a whole view
            // there always holds a tile whose edge frame is negative (the port refuses it), so the signed remainder's
            // fix of (x + 16) % 4 and of (y + 16) % 4 (GOG 0x412b69 / 0x412b79) is reached here with a cell whose frame
            // is still a frame of EDG.def (x + 16 = -4 gives 0; a negative x term under a row term of 4 or more).
            {
                std::mt19937 rD(uint32_t(mi * 69069u + uint32_t(k) * 362437u + 0x412b69u));
                for (int c = 0; c < 2; ++c) {
                    const int srcX = rD() % 3 == 0 ? Between(rD, 0, w.mapWidth - 1) : Between(rD, -40, -17);
                    const int srcY = srcX >= 0 || rD() % 2 ? Between(rD, -40, -17) : Between(rD, -16, -2);
                    const int dx = Between(rD, -1, 19), dy = Between(rD, -1, 17);
                    as.Reset(uint32_t(rD()));
                    AdvMapView mine = v;
                    DrawGround(mine, w, srcX, srcY, v.radarOrigin.z, dx, dy);
                    if (mine.undefined) {
                        ++undefinedEdges;
                        continue;
                    }
                    as.WriteView(v);
                    if (!Guarded([&] {
                            ref::CallThis<void>(kDrawGround, static_cast<void*>(s.adv.data()), srcX, srcY,
                                                int(v.radarOrigin.z), dx, dy);
                        })) {
                        fail(name + ": the image's drawGround faulted");
                        continue;
                    }
                    ++edgeDraws;
                    const std::string d = FirstDiff(as.myScreen, as.refScreen);
                    if (!d.empty())
                        fail(name + " case " + std::to_string(k) + " drawGround (" + std::to_string(srcX) + ", " +
                             std::to_string(srcY) + "): " + d);
                }
            }
            // completeDraw.
            {
                as.Reset(uint32_t(r()));
                const bool force = r() % 2, bottom = r() % 2;
                int startX = v.radarOrigin.x, startY = v.radarOrigin.y, z = v.radarOrigin.z;
                AdvMapView mine = v;
                CompleteDraw(mine, w, startX, startY, z, force, bottom);
                if (mine.undefined) {
                    ++undefinedDraws;
                } else {
                    as.WriteView(v);
                    if (!Guarded([&] {
                            ref::CallThis<void>(advstand::g::kCompleteDraw, static_cast<void*>(s.adv.data()), startX,
                                                startY, z, int(force), int(bottom));
                        })) {
                        fail(name + ": the image's completeDraw faulted");
                        continue;
                    }
                    ++draws;
                    {
                        size_t changed = 0;
                        for (size_t i = 0; i < as.myScreen.size(); ++i) changed += as.myScreen[i] != as.initial[i];
                        changedPixels += changed;
                    }
                    AdvMapView theirs = v;
                    as.ReadView(theirs);
                    const std::string d = FirstDiff(as.myScreen, as.refScreen);
                    if (!d.empty())
                        fail(name + " case " + std::to_string(k) + " completeDraw: " + d);
                    else if (theirs.cursorFrameCount != mine.cursorFrameCount || theirs.drawCursor != mine.drawCursor ||
                             theirs.cursorDrawn != mine.cursorDrawn)
                        fail(name + " case " + std::to_string(k) + " completeDraw: the cursor fields");
                }
            }
            // updateRadar.
            {
                as.Reset(uint32_t(r()));
                const bool update = r() % 2, mines = r() % 4 == 0, heroes = r() % 4 == 0, towns = r() % 4 == 0;
                AdvMapView mine = v;
                UpdateRadar(mine, w, v.radarOrigin, update, false, mines, heroes, towns);
                if (mine.undefined) {
                    ++undefinedRadars;
                } else {
                    as.WriteView(v);
                    if (!Guarded([&] {
                            ref::CallThis<void>(advstand::g::kUpdateRadar, static_cast<void*>(s.adv.data()),
                                                PackPoint(v.radarOrigin), int(update), 0, int(mines), int(heroes),
                                                int(towns));
                        })) {
                        fail(name + ": the image's updateRadar faulted");
                        continue;
                    }
                    ++radars;
                    if (!v.heroLogoShowing && !w.currentPlayerHuman) ++logos;
                    AdvMapView theirs = v;
                    as.ReadView(theirs);
                    const std::string d = FirstDiff(as.myScreen, as.refScreen);
                    if (!d.empty())
                        fail(name + " case " + std::to_string(k) + " updateRadar: " + d);
                    else if (theirs.heroLogoShowing != mine.heroLogoShowing)
                        fail(name + " case " + std::to_string(k) + " updateRadar: heroLogoShowing");
                    else if (as.myUpdates != advstand::Stand::refUpdates)
                        fail(name + " case " + std::to_string(k) + " updateRadar: the update rectangles");
                }
            }
        }
    }
    std::printf("  advmap: %d maps, %d completeDraws (%d with a hero in a boat), %d radars (%d with the logo); not run (the original draws "
                "outside its arrays): %d draws, %d radars\n",
                mapsRun, draws, boatHeroes, radars, logos, undefinedDraws, undefinedRadars);
    std::printf("  pixels a completeDraw changed (average): %zu; cases with locations past the map: %d; view origins "
                "past -16 (a hacked hero's): %d\n",
                draws ? changedPixels / size_t(draws) : 0, offMapCases, hackedOrigins);
    std::printf("  drawGround on one cell past -16: %d drawn, %d refused (a negative edge frame)\n", edgeDraws,
                undefinedEdges);
    for (const auto& [why, n] : skipped) std::printf("    skipped %d: %s\n", n, why.c_str());
    CHECK(mapsRun > 0);
    CHECK(draws > 0);
}
