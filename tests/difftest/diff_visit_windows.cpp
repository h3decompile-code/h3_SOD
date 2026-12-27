// Diff tests of the windows a human player's visits on the adventure map open (src/h3/ui/screens/visit_windows.h):
// each window is built and run by the image's code and by ours over the same game (screen_stand.h) with the same
// synthetic mouse and key events; the screens, the update rectangles, the message boxes and the game after the window
// closes (the heroes, the stocks, the players' resources, the rand state) are compared. The visits' logic up to the
// window is Diff_ObjectVisits' (the window recorded there).
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/blank_text.h"
#include "difftest/h3m_stand.h"
#include "difftest/hero_stand.h"
#include "difftest/screen_stand.h"
#include "difftest/rng_trace.h"
#include "h3/ui/screens/visit_windows.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;

namespace {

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

struct Rect {
    int x, y, w, h;
};

// The image's CRT rand state equals ours: one rand() on both sides.
bool SameRng(h3::Random& rng) {
    return rngtrace::SameRng(ref::Addr{0x61842c, 0}, rng);
}

// A message at a point of a rectangle (relative to the window at x0, y0).
Message At(int x0, int y0, const Rect& t, int px, int py, int id) {
    Message m;
    m.codeX = m.mouseX = x0 + t.x + px;
    m.codeY = m.mouseY = y0 + t.y + py;
    m.id = id;
    return m;
}

void Click(scrstand::Screens& s, int x0, int y0, const Rect& t) {
    s.Post(At(x0, y0, t, t.w / 2, t.h / 2, kMsgMouseMove));
    s.Post(At(x0, y0, t, t.w / 2, t.h / 2, kMsgLeftDown));
    s.Post(At(x0, y0, t, t.w / 2, t.h / 2, kMsgLeftUp));
}

// Random hovers, clicks (some dragged), the slider's and the quantity line's keys over the targets.
void Gestures(std::mt19937& r, scrstand::Screens& s, int x0, int y0, const std::vector<Rect>& targets, int n) {
    for (int i = 0; i < n; ++i) {
        const Rect& t = targets[r() % targets.size()];
        const int px = Between(r, 0, t.w - 1), py = Between(r, 0, t.h - 1);
        s.Post(At(x0, y0, t, px, py, kMsgMouseMove));
        const int kind = int(r() % 4);
        if (kind <= 1) {
            s.Post(At(x0, y0, t, px, py, kMsgLeftDown));
            if (r() % 3 == 0) s.Post(At(x0, y0, t, px + Between(r, -40, 40), py, kMsgMouseMove));
            s.Post(At(x0, y0, t, px, py, kMsgLeftUp));
        } else if (kind == 2) {
            Message k;
            k.id = kMsgKeyDown;
            static const int kKeys[] = {0x02, 0x03, 0x05, 0x0b, 0x0e, 0x4b, 0x4d};
            k.codeX = kKeys[r() % 7];
            s.Post(k);
            k.id = kMsgKeyUp;
            s.Post(k);
        }
    }
}

namespace rv {  // GOG addresses
constexpr uistand::GogAddr kArmyCtor = 0x551350, kHeroCtor = 0x551460, kDoDialog = 0x4b0a10;
constexpr uint32_t kHeroArmy = 0x91;  // hero +0x91: the armyGroup
}  // namespace rv

// advManager::updBottomView(force, draw, update) 0x415de0, called by the recruit dialog's accept on the adventure
// map: recorded among the image's other windows' calls (ours: ScreenHost::AdvBottomView) while the test runs.
scrstand::Screens* g_screens = nullptr;
void __fastcall RecUpdBottomView(void*, void*, int, int, int) { g_screens->refCalls.push_back("updBottomView"); }
class BottomViewPatch {
public:
    BottomViewPatch() {
        std::memcpy(saved_, at_, 5);
        at_[0] = 0xE9;
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&RecUpdBottomView) - (reinterpret_cast<uintptr_t>(at_) + 5));
        std::memcpy(at_ + 1, &rel, 4);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~BottomViewPatch() {
        std::memcpy(at_, saved_, 5);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }

private:
    uint8_t* at_ = reinterpret_cast<uint8_t*>(uintptr_t(uistand::ImageAddress(0x415de0)));
    uint8_t saved_[5]{};
};

}  // namespace

// The recruit dialog of the map's visits (recruitUnit over a hero's army through executive::doDialog, as
// generatorEvent and the refugee camp open it, and over the hero with the three war machines, as the war machine
// factory does): one to four random creatures with random stocks (shorts of the dwelling, one shared stock of 4000
// for the factory), view only or not, the hero's army (full or with room), the current player's resources; then
// hovers, the creatures selected, the slider, the quantity line, the maximum button, accepting (joining, no room, the
// dialog staying open with several creatures) and cancelling, with the creatures' animation on the game's rand.
TEST(Diff_MapRecruitWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_screens = &s;
    BottomViewPatch bottomView;
    std::mt19937 r(8181);
    h3::Random rng;
    s.st.ui.rng = &rng;
    std::vector<uint8_t> exec(0x100, 0);
    int bad = 0, cases = 0, dialogs = 0, bought = 0, refused = 0, factories = 0, blankCases = 0;
    std::vector<int> fullPacks;
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        const int local = int(r() % 8);
        for (auto& p : g.players)
            for (auto& v : p.resources) v = int32_t(r() % 3 == 0 ? r() % 200 : r() % 30000);
        const int hero = int(r() % h3::game::kHeroCount);
        h3::game::HeroState& h = g.heroes[size_t(hero)];
        h.owner = int8_t(local);
        for (int k = 0; k < 7; ++k) {
            h.armyTypes[k] = r() % 3 ? -1 : scrstand::RealCreature(s.port, int(r() % 145));
            h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : int32_t(1 + r() % 50);
        }
        const bool fullArmy = r() % 6 == 0;
        if (fullArmy)  // a full army
            for (int k = 0; k < 7; ++k) {
                if (h.armyTypes[k] == -1) h.armyTypes[k] = scrstand::RealCreature(s.port, int(r() % 145));
                if (h.armyCounts[k] == 0) h.armyCounts[k] = 1;
            }
        const bool factory = r() % 5 == 0;
        std::array<int32_t, 4> types{-1, -1, -1, -1};
        std::array<int16_t, 4> stocks{};
        if (factory) {
            types = {146, 147, 148, -1};
            // cov20: one factory in three is a hacked dwelling's: the Catapult among the war machines
            // (recruitUnit::update's siegeMonsterToSiegeArtifact arm 145: GOG 0x5504e3). The Arrow Tower (149, the
            // default arm) is left out: its DEF name in the traits is "", the window's picture has no sprite and the
            // original faults drawing it (0x4eab89).
            if (r() % 3 == 0) types = {145, 146, 147, -1};
            stocks[0] = 4000;
            for (int k = 0; k < 4; ++k) h.bodyArtifacts[13 + k] = {r() % 2 ? -1 : int32_t(3 + k), -1};
            ++factories;
            // uitest13 (a stream of its own): half the factories' heroes carry a full backpack (64 artifacts) and no
            // war machine, and the maximum is bought (accept: the machine would overflow the backpack,
            // recruitUnit::main's message GOG 0x550b45).
            static std::mt19937 packStream(0x6b0c);
            if (packStream() % 2 == 0) {
                const int count = 64;
                for (int k = 0; k < 4; ++k) h.bodyArtifacts[13 + k] = {-1, -1};
                for (int k = 0; k < 64; ++k) h.backpack[k] = {k < count ? int32_t(7 + packStream() % 120) : -1, -1};
                h.backpackCount = uint8_t(count);
                fullPacks.push_back(c);
            }
        } else {
            const int count = r() % 3 ? 1 : 4;
            for (int k = 0; k < count; ++k) {
                types[size_t(k)] = scrstand::RealCreature(s.port, int(r() % 145));
                stocks[size_t(k)] = int16_t(r() % 4 == 0 ? 0 : r() % 40);
            }
        }
        const bool viewOnly = !factory && r() % 4 == 0;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        const uint32_t seed = uint32_t(r());
        ref::CallCdecl<void>(ref::Addr{0x61841f, 0}, seed);
        rng.Seed(seed);
        // oor-close-hero (a stream of its own): genrltxt.txt with every line empty on both sides (an edited LOD), on most
        // cases with a full army and one in eight of the rest: accepting a creature that cannot join shows the
        // formatString of an empty line, a string without a buffer (recruitUnit::main's c_str arm, GOG 0x550da9).
        static std::mt19937 blankStream(0x550da9);
        blanktext::BlankGeneralText blank(const_cast<h3::game::GameDatabase*>(s.world.db)->texts,
                                          blankStream() % (fullArmy ? 4 : 8) < (fullArmy ? 3 : 1));
        blankCases += blank.On();

        h3::map::OwnedArtifactContext art;
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        art.tables = &s.port.heroTables;
        art.world = &hw;
        art.players = &g.players;
        art.header = &g.map.header;
        art.isDead = &g.isDead;
        art.currentPlayer = local;
        art.localPlayer = local;
        h3::town::RecruitWorld rw;
        rw.creatures = &s.port.db.creatures;
        rw.tables = &s.port.heroTables;
        rw.artifacts = &art;
        rw.rng = &rng;
        h3::town::MarketWorld mw;
        mw.tables = &s.port.heroTables;
        mw.artifacts = &art;
        ScreenVisitWindows windows(s.world, rw, mw);

        // The gestures: the window is at (143, 16); the creatures' row, the slider, the quantity line, the buttons,
        // the status line, the window.
        const int x0 = 143, y0 = 16;
        static const Rect kSlider{0xb0, 0x117, 0x87, 0x10}, kMaximum{0x86, 0x139, 0x40, 0x20},
            kAccept{0xd4, 0x139, 0x40, 0x20};
        const std::vector<Rect> targets = {kSlider, {0xf8, 0xf5, 0x3f, 0x11}, kMaximum, kAccept,
                                           {0x122, 0x139, 0x40, 0x20}, {8, 0x172, 0x1d4, 0x12},
                                           {0, 0xd0, 0x1e5, 0xbb}};
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        Gestures(r, s, x0, y0, targets, Between(r, 0, 20));
        // The creatures' places (the selected one clicked again opens the creature's window: not done).
        const int offered = types[3] != -1 ? 4 : types[2] != -1 ? 3 : types[1] != -1 ? 2 : 1;
        static const int kPlaces[5][4] = {{}, {0xc1}, {0x85, 0xfd}, {0x1e, 0xc1, 0x164}, {0x1c, 0x8a, 0xf8, 0x166}};
        int selected = 0;
        for (int k = 0; k < 1 + int(r() % 3); ++k)
            if (r() % 2) {  // another creature, the maximum, then accept
                if (offered > 1 && r() % 2) {
                    selected = (selected + 1 + int(r() % uint32_t(offered - 1))) % offered;
                    Click(s, x0, y0, {kPlaces[offered][selected], 0x41, 100, 130});
                }
                Click(s, x0, y0, kMaximum);
                Click(s, x0, y0, kAccept);
            }
        {  // The creature's window (uitest6, a stream of its own): a creature clicked twice (the second click on the
           // selected one opens TViewArmyWindow modally) or right-clicked (its quick view).
            std::mt19937 rv(uint32_t(c) * 362437u + 41u);
            if (rv() % 3 == 0) {
                const int slot = int(rv() % uint32_t(offered));
                const Rect place{kPlaces[offered][slot], 0x41, 100, 130};
                if (rv() % 2) {
                    Click(s, x0, y0, place);
                    Click(s, x0, y0, place);
                } else {
                    s.Post(At(x0, y0, place, place.w / 2, place.h / 2, kMsgMouseMove));
                    Message m = At(x0, y0, place, place.w / 2, place.h / 2, kMsgRightDown);
                    m.qualifier = kModRight;
                    s.Post(m);
                    m.id = kMsgRightUp;
                    s.Post(m);
                }
            }
        }
        if (!fullPacks.empty() && fullPacks.back() == c) {  // uitest13: the full backpack's maximum and accept
            Click(s, x0, y0, kMaximum);
            Click(s, x0, y0, kAccept);
        }
        for (int k = 0; k < 6; ++k) s.Answer(0x7801);
        s.escapeWhenDone = true;
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        std::array<int16_t, 4> refStocks = stocks, myStocks = stocks;
        std::vector<uint8_t> unit(0x200, 0);
        if (factory) {
            ref::CallThis<void*>(rv::kHeroCtor, static_cast<void*>(unit.data()), static_cast<void*>(s.RefHero(hero)),
                                 types[0], &refStocks[0], types[1], &refStocks[0], types[2], &refStocks[0], -1, nullptr);
        } else {
            void* army = s.RefHero(hero) + rv::kHeroArmy;
            int16_t* p[4];
            for (int k = 0; k < 4; ++k) p[k] = types[size_t(k)] == -1 ? nullptr : &refStocks[size_t(k)];
            ref::CallThis<void*>(rv::kArmyCtor, static_cast<void*>(unit.data()), army, 0, types[0], p[0], types[1], p[1],
                                 types[2], p[2], types[3], p[3]);
        }
        const bool trace = std::getenv("H3_TRACE") != nullptr;
        if (trace) std::fprintf(stderr, "case %d factory %d types %d %d %d %d\n", c, int(factory), types[0], types[1], types[2], types[3]);
        unit[0x4c] = uint8_t(viewOnly);
        std::memset(exec.data(), 0, exec.size());
        if (!Guarded([&] {
                ref::CallThis<int>(rv::kDoDialog, static_cast<void*>(exec.data()), static_cast<void*>(unit.data()));
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        if (trace) std::fprintf(stderr, "  image done\n");
        uistand::g_clock = clock0;
        h3::adv::RecruitRequest req;
        req.hero = hero;
        req.overHero = factory;
        req.types = types;
        for (int k = 0; k < 4; ++k)
            req.stocks[size_t(k)] = types[size_t(k)] == -1 ? nullptr : &myStocks[factory ? 0 : size_t(k)];
        req.viewOnly = viewOnly;
        const int result = windows.Recruit(req);
        dialogs += int(s.refDialogs.size());
        std::string d = s.Compare();
        if (d.empty()) d = s.CompareHeroes();
        if (d.empty() && refStocks != myStocks) d = "the stocks";
        if (d.empty()) {
            const uint8_t* pl = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * local;
            for (int k = 0; k < 7; ++k)
                if (h3mtest::U32At(pl + 0x9c + 4 * k) != uint32_t(g.players[size_t(local)].resources[size_t(k)])) d = "resources";
        }
        if (d.empty() && !SameRng(rng)) d = "the rand state";
        bought += refStocks != stocks;
        ++cases;
        if (result != 0 || s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + (factory ? " (factory)" : "") + ": " + d);
    }
    s.st.ui.rng = nullptr;
    std::printf("  %d dialogs (%d not reproduced, %d factories, %d with a full backpack), %d message boxes, %d with "
                "creatures bought\n", cases, refused, factories, int(fullPacks.size()), dialogs, bought);
    std::printf("  oor-close-hero: %d dialogs with genrltxt.txt's lines empty\n", blankCases);
    CHECK(blankCases > 0);
    CHECK_EQ(bad, 0);
}
