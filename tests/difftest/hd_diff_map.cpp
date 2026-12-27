// The adventure map's code that HD Mod changes and the map's ordinary tests do not reach (re/notes/hd_mod.md "The
// adventure screen against the running HD"): advManager::viewPuzzle runs whole in the image, with HD's hooks and patches
// of it, over a test map; only the window's own functions and the sound are stand-ins.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

#include "difftest/advmap_stand.h"
#include "difftest/call_trap.h"
#include "difftest/h3m_stand.h"
#include "difftest/hd_picture.h"
#include "difftest/newmap_stand.h"
#include "difftest/ref_image.h"
#include "difftest/screen_stand.h"
#include "h3/adv/hero_context.h"
#include "h3/adv/puzzle.h"
#include "h3/res/gzip.h"
#include "h3/ui/advmap/adv_view.h"
#include "h3/ui/layout.h"
#include "h3/ui/screens/hd_artifact_view.h"
#include "test.h"

using namespace h3::ui::advmap;

namespace {
using calltrap::Call;
using calltrap::Conv;
using Log = std::vector<std::string>;

// ENG addresses.
constexpr uint32_t kViewPuzzle = 0x41a750, kSetPointer = 0x50cea0, kDemobilize = 0x4175e0, kLocalPos = 0x4ce6e0,
                   kSetupPieces = 0x4babc0, kWindowCtor = 0x52c6c0, kLoadSample = 0x59a770, kUpdatePieces = 0x52cba0,
                   kSaveFizzle = 0x603280, kFizzle = 0x603380, kReleaseFizzle = 0x603680, kDoModal = 0x5ffa20,
                   kClearSample = 0x59a710, kWindowDtor = 0x52ca80, kRedraw = 0x417380, kMusic = 0x59a4e0,
                   kEnvironment = 0x418330, kSoundManager = 0x699414;
constexpr size_t kGrail = 0x1f690, kObelisks = 0x4e3e8, kLastTerrain = 0x58;

std::string Line(const char* name, std::initializer_list<int> args) {
    std::string s = name;
    for (int a : args) s += " " + std::to_string(a);
    return s;
}
std::string Text(const Log& l) {
    std::string s;
    for (const std::string& e : l) s += (s.empty() ? "" : "; ") + e;
    return s;
}
uint32_t Pack(Point p) {
    return (uint32_t(uint16_t(p.x)) & 0x3ff) | ((uint32_t(uint16_t(p.y)) & 0x3ff) << 16) |
           ((uint32_t(uint16_t(p.z)) & 0xf) << 26);
}
int Field(uint32_t v, int bits) { return int(int32_t(v << (32 - bits)) >> (32 - bits)); }

template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
}  // namespace

// Compared: the board's terrain and mark as they are when the pieces go over them (the whole surface), the surface at the
// end, the updates, the dissolve's place and time, the ambient sounds' point.
TEST(HdPicture_MapPuzzle) {
    hdpicture::Stage stage("MapPuzzle", hdpicture::Mods::kHd);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(test::OriginalDir());
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    advstand::Stand as(s);
    CHECK(as.Ok());
    if (!as.Ok()) return;
    uint8_t* g = s.ls->g;
    h3::map::NewMapGame game;
    int bad = 0, mapsRun = 0, boards = 0, undefined = 0, skipped = 0, dissolved = 0;
    const h3::ui::ScreenLayout& l = h3::ui::Layout();
    for (size_t mi = 0; mi < maps.size() && bad < 6; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(false).empty()) {
            ++skipped;
            continue;
        }
        ++mapsRun;
        as.BindMap(game);
        AdvMapWorld& w = as.world;
        std::mt19937 r(uint32_t(mi * 911 + 5));
        const int levels = game.map.map.body.underground ? 2 : 1;
        for (int k = 0; k < (test::Full() ? 16 : 6) && bad < 6; ++k) {
            w.localPlayer = w.currentPlayer = int(r() % 8);
            w.currentHero = w.localHero = -1;
            w.currentPlayerHuman = true;
            w.visibilityBit = 1;
            w.completeDrawEnabled = 1;
            w.completeDrawAllCells = w.drawingPuzzle = w.specialHideCursor = w.inViewWorld = 0;
            as.WriteWorld(w);
            uint8_t* player = nmtest::PlayerAt(g, w.localPlayer);
            nmtest::Put32(player + 4, uint32_t(-1));
            game.players[size_t(w.localPlayer)].currentHero = -1;
            uistand::At<uint32_t>(advstand::g::kCurrentPlayer) = uint32_t(uintptr_t(player));
            AdvMapView v;
            v.radarOrigin = Point::Make(int(r() % uint32_t(w.mapWidth)) - w.layout.viewCX,
                                        int(r() % uint32_t(w.mapHeight)) - w.layout.viewCY, int(r() % uint32_t(levels)));
            v.animCtr = int(r() % 1000);
            // The corners of the map as often as the rest.
            const int edge = int(r() % 5);
            game.grail.x = int16_t(edge == 0 ? 0 : edge == 1 ? w.mapWidth - 1 : int(r() % uint32_t(w.mapWidth)));
            game.grail.y = int16_t(edge == 0 ? 0 : edge == 2 ? w.mapHeight - 1 : int(r() % uint32_t(w.mapHeight)));
            game.grail.z = decltype(game.grail.z)(r() % uint32_t(levels));
            const int16_t at[2] = {int16_t(game.grail.x), int16_t(game.grail.y)};
            std::memcpy(g + kGrail, at, 4);
            g[kGrail + 4] = uint8_t(game.grail.z);
            const bool obelisks = k != 0;
            const advstand::SavedGlobal savedCount(uint32_t(uintptr_t(g + kObelisks)), 1);
            g[kObelisks] = obelisks ? 1 : 0;
            const int pieces = k % 3 == 1 ? 48 : 20, terrain = int(r() % 9);
            const std::string where = name + " case " + std::to_string(k) + " grail (" + std::to_string(at[0]) + ", " +
                                      std::to_string(at[1]) + ", " + std::to_string(int(game.grail.z)) + ")";
            as.Reset(uint32_t(r()));

            // Ours: ScreenVisitWindows::Puzzle's and HumanTurn::ViewPuzzle's steps.
            Log mine;
            std::vector<uint16_t> myBoard;
            AdvMapView view = v;
            h3::adv::AdvContext a;
            a.radarOrigin = Pack(v.radarOrigin);
            mine.push_back(Line("update", {0, 0, l.w, l.h}));
            if (obelisks) {
                constexpr int kW = 592, kH = 544;
                const int x = l.PuzzleX() + 8, y = l.PuzzleY() + 8;
                uint32_t seed = 0;
                const uint32_t o = h3::adv::PuzzleOrigin(game, game.rng, &seed);
                mine.push_back(Line("save", {x, y, kW, kH}));
                PuzzleDraw(view, w, Field(o, 10), Field(o >> 16, 10), Field(o >> 26, 4), game.grail.x, game.grail.y);
                w.screen->Colorize(x, y, kW, kH, 0.625f, 0.0f);
                myBoard = as.myScreen;
                DrawAdventureMapGems(w);
                mine.push_back(pieces != 48 ? Line("dissolve", {x, y, kW, kH, h3::ui::ScreenLayout::kHdPuzzleFizzle}) : "release");
            }
            mine.push_back("window");
            const uint32_t centre = h3::adv::MapCenterOf(a);
            mine.push_back(Line("sounds at", {Field(centre, 10), Field(centre >> 16, 10), Field(centre >> 26, 4), 1}));
            if (view.undefined) {
                ++undefined;
                continue;
            }

            as.WriteView(v);
            std::memcpy(s.adv.data() + kLastTerrain, &terrain, 4);
            Log theirs;
            std::vector<uint16_t> refBoard;
            const auto shown = advstand::Stand::refShown;
            advstand::Stand::refShown = [&] {
                const advstand::Rect u = advstand::Stand::refUpdates.back();
                theirs.push_back(Line("update", {u.x, u.y, u.w, u.h}));
            };
            bool ran = false;
            {
                calltrap::Traps traps;
                const auto quiet = [&](uint32_t f, int args, uint32_t ret = 0) {
                    traps.Add(f, args, Conv::Callee, [ret](const Call&) { return ret; });
                };
                quiet(kSetPointer, 2), quiet(kDemobilize, 2), quiet(kSetupPieces, 2), quiet(kLoadSample, 0);
                quiet(kClearSample, 2), quiet(kWindowDtor, 0), quiet(kRedraw, 2), quiet(kMusic, 1);
                quiet(kLocalPos, 0, uint32_t(w.localPlayer));
                traps.Add(kWindowCtor, 1, Conv::Callee, [](const Call& c) { return c.ecx; });
                traps.Add(kUpdatePieces, 1, Conv::Callee, [&](const Call& c) {
                    if ((c.A(0) & 0xff) == 0) refBoard = as.refScreen;
                    return uint32_t(pieces);
                });
                traps.Add(kSaveFizzle, 4, Conv::Callee, [&](const Call& c) {
                    return theirs.push_back(Line("save", {c.I(0), c.I(1), c.I(2), c.I(3)})), 0u;
                });
                traps.Add(kFizzle, 5, Conv::Callee, [&](const Call& c) {
                    return theirs.push_back(Line("dissolve", {c.I(0), c.I(1), c.I(2), c.I(3), c.I(4)})), 0u;
                });
                traps.Add(kReleaseFizzle, 0, Conv::Callee, [&](const Call&) { return theirs.push_back("release"), 0u; });
                traps.Add(kDoModal, 1, Conv::Callee, [&](const Call&) { return theirs.push_back("window"), 0u; });
                traps.Add(kEnvironment, 2, Conv::Callee, [&](const Call& c) {
                    const uint32_t p = c.A(0);
                    return theirs.push_back(Line("sounds at", {Field(p, 10), Field(p >> 16, 10), Field(p >> 26, 4), c.I(1)})), 0u;
                });
                ran = Guarded([&] { ref::CallThis<void>(kViewPuzzle, static_cast<void*>(s.adv.data())); });
            }
            advstand::Stand::refShown = shown;
            if (!ran) {
                ++bad;
                test::Fail(__FILE__, __LINE__, where + ": the image's viewPuzzle faulted");
                continue;
            }
            ++boards;
            dissolved += obelisks && pieces != 48;
            std::string d;
            if (theirs != mine) d = "HD [" + Text(theirs) + "] ours [" + Text(mine) + "]";
            if (d.empty() && obelisks)
                if (const std::string px = advstand::ScreenDifference(myBoard, refBoard); !px.empty()) d = "the board: " + px;
            if (d.empty())
                if (const std::string px = advstand::ScreenDifference(as.myScreen, as.refScreen); !px.empty()) d = "the end: " + px;
            if (!d.empty()) ++bad, test::Fail(__FILE__, __LINE__, where + ": " + d);
        }
    }
    std::printf("  HdPicture_MapPuzzle %s: %d maps (%d skipped), %d puzzle maps (%d dissolved in), %d differ; %d outside the DEFs\n",
                hdpicture::StandName().c_str(), mapsRun, skipped, boards, dissolved, bad, undefined);
    CHECK_EQ(bad, 0);
    CHECK(boards > 0 && dissolved > 0);
}

// HD.TE's box of an artifact on the map (advManager::quickInfo 0x413720 -> 0x010b4f80): every artifact, over any cell of the
// view and just past it; the whole surface while the box stands and after it.
TEST(HdPicture_MapArtifact) {
    hdpicture::Stage stage("MapArtifact", hdpicture::Mods::kHd);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    constexpr uint32_t kQuickInfo = 0x413720, kGetCell = 0x4086d0, kMapExtra = 0x4f8040, kArtifactName = 0x6a7a68,
                       kSeenBit = 0x69cd08, kTraits = 0x660b68;
    constexpr size_t kMap = 0x5c, kOrigin = 0xe4, kCellType = 0x1e, kCellSubtype = 0x22;
    constexpr int kArtifact = 5, kTraitSize = 0x20;
    static const char kWord[] = "Artifact";
    const advstand::SavedGlobal savedWord(kArtifactName, 4), savedBit(kSeenBit, 1);
    const uint32_t word = uint32_t(uintptr_t(kWord));
    std::memcpy(reinterpret_cast<void*>(uintptr_t(kArtifactName)), &word, 4);
    *reinterpret_cast<uint8_t*>(uintptr_t(kSeenBit)) = 1;
    std::vector<uint8_t> adv(0x400, 0), map(0x100, 0);
    alignas(4) uint8_t cell[0x26] = {};
    std::memcpy(cell + kCellType, &kArtifact, 4);
    const uint32_t mapAt = uint32_t(uintptr_t(map.data()));
    std::memcpy(&adv[kMap], &mapAt, 4);
    calltrap::Traps traps;
    traps.Add(kGetCell, 3, Conv::Callee, [&](const Call&) { return uint32_t(uintptr_t(cell)); });
    traps.Add(kMapExtra, 1, Conv::Callee, [](const Call&) { return 1u; });
    // The stand records the call that waits for the button (the folded 0x5f4b90): here the image shows its box itself.
    constexpr uint32_t kQuickWait = 0x5f4b90;
    const uistand::BytePatch waits(kQuickWait, {0x51, 0x8b, 0x0d, 0xd0, 0x92});
    std::mt19937 r(0x413720);
    const h3::ui::ScreenLayout& l = h3::ui::Layout();
    const uint32_t traits = *reinterpret_cast<const uint32_t*>(uintptr_t(kTraits));
    int bad = 0, cases = 0;
    const int artifacts = int(s.port.db.artifacts.size());
    for (int c = 0; c < artifacts && bad < 6; ++c) {
        const char* name = *reinterpret_cast<const char* const*>(uintptr_t(traits + uint32_t(kTraitSize * c)));
        if (!name) continue;
        for (auto& p : s.world.playerIsLocal) p = 0;
        s.world.playerIsLocal[size_t(c % 8)] = 1;
        s.Reset(uint32_t(c + 1));
        h3::ui::Message release;
        release.id = h3::ui::kMsgRightUp;
        s.Post(release);
        *reinterpret_cast<uint8_t*>(uintptr_t(kSeenBit)) = 1;
        std::memcpy(reinterpret_cast<void*>(uintptr_t(kArtifactName)), &word, 4);
        const uint16_t subtype = uint16_t(c);
        std::memcpy(cell + kCellSubtype, &subtype, 2);
        const int x = int(r() % uint32_t(l.viewW + 1)), y = int(r() % uint32_t(l.viewH + 1));
        const uint32_t clock0 = uistand::g_clock;
        if (!Guarded([&] { ref::CallThis<void>(kQuickInfo, static_cast<void*>(adv.data()), x, y, 0); })) {
            test::Fail(__FILE__, __LINE__, "artifact " + std::to_string(c) + ": the image faulted");
            break;
        }
        uistand::g_clock = clock0;
        {
            h3::ui::screens::HdArtifactView w(s.world, c, kWord, x, y);
            w.ui.wm->DoQuickView(&w);
        }
        ++cases;
        if (const std::string d = s.Compare(); !d.empty() && ++bad)
            test::Fail(__FILE__, __LINE__, "artifact " + std::to_string(c) + " at cell " + std::to_string(x) + ", " + std::to_string(y) + ": " + d);
    }
    stage.Print();
    std::printf("  HdPicture_MapArtifact: %d boxes, %d differ\n", cases, bad);
    CHECK_EQ(bad, 0);
    CHECK(cases > 100);
    CHECK(stage.Compared() > 0);
    CHECK_EQ(stage.Different(), 0);
}
