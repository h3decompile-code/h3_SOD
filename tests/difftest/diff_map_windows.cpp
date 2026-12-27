// Diff tests of the adventure map's windows a human's visits open (src/h3/ui/screens): the garrison windows
// (garrison_window.h: doEventGarrison's TGarrisonWindow and doMonsterJoinDialog's type_monster_join_window, both entry
// points) and the Hill Fort (hill_fort.h), built and run by the image's code and by ours over the same game
// (screen_stand.h) with the same synthetic input; the screens, the update rectangles, the message boxes, the other
// windows' calls (the creature window, the hero screen, the split window, redrawAdvScreen), the heroes, the armies and
// the resources after the window closes are compared. Also the university, the puzzle and the Altar of Sacrifice.
#include <numeric>
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <array>
#include <bitset>
#include <cstring>
#include <functional>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/blank_text.h"
#include "difftest/h3m_stand.h"
#include "difftest/screen_stand.h"
#include "h3/game/hero_level.h"
#include "h3/game/heroes.h"
#include "h3/game/town_past.h"
#include "h3/mod/options.h"
#include "h3/ui/screens/garrison_window.h"
#include "h3/ui/screens/hill_fort.h"
#include "h3/ui/screens/puzzle_window.h"
#include "h3/ui/screens/sacrifice_window.h"
#include "h3/ui/screens/university_window.h"
#include "test.h"

// The i-th cell of a sampled walk over a grid of factors: a golden-ratio stride prime to the grid, so that a run of
// consecutive i meets every factor's values and their pairs (a stride near a multiple of a factor's product does not:
// 7919 is -1 modulo 720 and 7920 = 9 x 44 x 20).
static int GoldenCell(int64_t i, int grid) {
    int m = int(grid * 0.6180339887);
    while (std::gcd(m, grid) != 1) ++m;
    return int(i * m % grid);
}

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

Message At(int x0, int y0, const Rect& t, int px, int py, int id, int qualifier = 0) {
    Message m;
    m.codeX = m.mouseX = x0 + t.x + px;
    m.codeY = m.mouseY = y0 + t.y + py;
    m.id = id;
    m.qualifier = qualifier;
    return m;
}

// GOG addresses.
// The reads past the exe's tables are modelled on the GOG image: the HD stand's image has other data there.
bool PastTables() { return ref::CurrentBuild() == ref::Build::Gog; }
constexpr uistand::GogAddr kDoEventGarrison = 0x5d1130, kJoinByType = 0x5d11d0, kJoinByArmy = 0x5d12b0;
constexpr uistand::GogAddr kRedrawAdvScreen = 0x417420;
constexpr uint32_t kHeroArmy = 0x91;

// advManager::redrawAdvScreen(update, forceSaveBorder): recorded among the image's other windows' calls.
scrstand::Screens* g_screens = nullptr;
void __fastcall RecRedrawAdvScreen(void*, void*, int, int) { g_screens->refCalls.push_back("redrawAdvScreen"); }
class RedrawPatch {
public:
    RedrawPatch() {
        DWORD old = 0;
        VirtualProtect(at_, 5, PAGE_EXECUTE_READWRITE, &old);
        std::memcpy(saved_, at_, 5);
        at_[0] = 0xE9;
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&RecRedrawAdvScreen) - (reinterpret_cast<uintptr_t>(at_) + 5));
        std::memcpy(at_ + 1, &rel, 4);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~RedrawPatch() {
        std::memcpy(at_, saved_, 5);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }

private:
    uint8_t* at_ = reinterpret_cast<uint8_t*>(uintptr_t(kRedrawAdvScreen));
    uint8_t saved_[5]{};
};

void RandomArmy(std::mt19937& r, scrstand::Screens& s, int32_t* types, int32_t* counts, int fill) {
    for (int k = 0; k < 7; ++k) {
        types[k] = int(r() % 7) < fill ? scrstand::RealCreature(s.port, int(r() % 145)) : -1;
        counts[k] = types[k] == -1 ? 0 : int32_t(r() % 5 == 0 ? 1 : 1 + r() % 300);
    }
    if (r() % 3 == 0 && types[0] != -1 && types[1] != -1) types[1] = types[0];  // two stacks of one creature
}

}  // namespace

// The garrison window over a garrison (the local player's or another's, the troops removable or not) and the join
// window (the overflow of a joining stack, or a mine's guards: "leave guards"), a random hero's army; hovers, left
// clicks (selections, merges, swaps, moves, some with shift), the divide button, right clicks (the creature window),
// the hero's portrait (the hero screen), then OK.
TEST(Diff_MapGarrisonWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_screens = &s;
    RedrawPatch redraw;
    std::mt19937 r(9191);
    GarrisonManager manager;  // g_townManager's fields: they persist across the cases as the image's fake manager's
    int bad = 0, cases = 0, refused = 0, joins = 0, changed = 0, calls = 0;
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        const int local = int(r() % 8);
        const int hero = int(r() % h3::game::kHeroCount);
        h3::game::HeroState& h = g.heroes[size_t(hero)];
        h.owner = int8_t(local);
        RandomArmy(r, s, h.armyTypes, h.armyCounts, r() % 4 == 0 ? 7 : Between(r, 1, 6));
        if (h.armyTypes[0] == -1 && h.armyTypes[3] == -1) h.armyTypes[3] = scrstand::RealCreature(s.port, 0), h.armyCounts[3] = 5;
        // UI round 16, a stream of its own: the hacked creature type -2 (akCreatureTypeTraits[-2], the exe's .data
        // before the table: the portraits' frame 0) in the hero's army, the garrison's or as the joining stack: the
        // divide button's line for a selected -2 stack (setCommandAndText's getArmyName "" arm, GOG 0x5d0875) and the
        // join window's title (0x5d0c93).
        static std::mt19937 minus2(0x16d2);
        const bool odd = minus2() % 3 == 0;
        // Or a type past the table with no troops: drawn as an empty slot, yet selectable (selectArmy refuses only a
        // type below 0) - the divide button's line for it.
        if (odd && minus2() % 2 == 0) {
            const int k = int(minus2() % 7);
            const bool empty = minus2() % 2 == 0;
            h.armyTypes[k] = empty ? int32_t(151 + minus2() % 2000) : -2;
            h.armyCounts[k] = empty ? -int32_t(minus2() % 2) : int32_t(1 + minus2() % 40);
        }
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, r() % 6 == 0 ? int(r() % 8) : local);
        s.SetCastleOpen(0);
        s.SyncGame();
        s.Reset(uint32_t(r()));

        // 0 the garrison, 1 the join window over an army, 2 over one stack.
        const int kind = int(r() % 3);
        std::vector<uint8_t> refGarrison(0x40, 0);
        h3::map::Garrison gar;
        int32_t joinType = -1, joinCount = 0;
        bool leaveGuards = false;
        if (kind == 2) {
            joinType = scrstand::RealCreature(s.port, int(r() % 145));
            joinCount = r() % 4 == 0 ? 1 : 1 + int(r() % 500);
            if (odd && minus2() % 2 == 0) joinType = -2;
            gar.army.types[0] = joinType;  // the image's local army; ours below
            gar.army.counts[0] = joinCount;
        } else {
            RandomArmy(r, s, gar.army.types, gar.army.counts, Between(r, 1, 7));
            if (kind == 0) {
                gar.owner = uint8_t(r() % 3 == 0 ? r() % 8 : r() % 5 == 0 ? 0xff : local);
                gar.removable = uint8_t(r() % 4 != 0);
            } else {
                leaveGuards = r() % 2 == 0;
                if (!leaveGuards && r() % 3 == 0)
                    for (int k = 0; k < 4; ++k) gar.army.types[k] = -1, gar.army.counts[k] = 0;
                if (gar.army.types[4] == -1 && gar.army.types[5] == -1 && gar.army.types[6] == -1)
                    gar.army.types[6] = scrstand::RealCreature(s.port, 1), gar.army.counts[6] = 3;
            }
            if (odd && minus2() % 2 == 0) {
                int k = 0;
                while (k < 6 && gar.army.types[k] == -1) ++k;  // the first stack: the join window's title
                if (minus2() % 2) k = int(minus2() % 7);
                gar.army.types[k] = -2;
                gar.army.counts[k] = int32_t(1 + minus2() % 40);
            }
        }
        refGarrison[0] = gar.owner;
        std::memcpy(refGarrison.data() + 4, &gar.army, sizeof gar.army);
        refGarrison[0x3c] = gar.removable;

        // The gestures: the window at (125, 102).
        const int x0 = 125, y0 = 102;
        std::vector<Rect> targets;
        for (int k = 0; k < 7; ++k) targets.push_back({92 + 62 * k, 126, 58, 64});
        for (int k = 0; k < 7; ++k) targets.push_back({92 + 62 * k, 222, 58, 64});
        const Rect portrait{28, 222, 58, 64}, divide{88, 314, 64, 32}, ok{399, 314, 64, 30};
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        const bool trace = std::getenv("H3_TRACE") != nullptr;
        if (trace) std::fprintf(stderr, "case %d kind %d\n", c, kind);
        bool scripted = false;  // the cases of a selectable empty slot post only their own input (r still draws)
        if (odd) {  // first: a -2 stack selected, the pointer over the divide button
            int row = -1, k = 0;
            for (k = 0; k < 7 && row < 0; ++k)
                if (h.armyTypes[k] == -2 || (h.armyTypes[k] > 150 && h.armyCounts[k] <= 0)) row = 1;
            if (row < 0)
                for (k = 0; k < 7 && row < 0; ++k)
                    if (kind == 2 ? k == 0 && joinType == -2 : gar.army.types[k] == -2) row = 0;
            if (trace) std::fprintf(stderr, "case %d: -2 row %d slot %d\n", c, row, k - 1);
            if (row >= 0) {
                scripted = row == 1 && h.armyTypes[k - 1] != -2;
                const Rect& t = targets[size_t(row * 7 + k - 1)];
                s.Post(At(x0, y0, t, 20, 20, kMsgMouseMove));
                s.Post(At(x0, y0, t, 20, 20, kMsgLeftDown));
                s.Post(At(x0, y0, t, 20, 20, kMsgLeftUp));
                s.Post(At(x0, y0, divide, 20, 10, kMsgMouseMove));
            }
        }
        for (int i = Between(r, 0, 24); i > 0; --i) {
            const int pick = int(r() % 20);
            const Rect& t = pick < 14 ? targets[size_t(pick)] : pick < 16 ? portrait : pick < 18 ? divide
                                                              : pick < 19 ? Rect{0, 0, 549, 392} : Rect{7, 369, 535, 19};
            const int px = Between(r, 0, t.w - 1), py = Between(r, 0, t.h - 1);
            const int q = r() % 6 == 0 ? 1 : 0;
            const int what = int(r() % 8);
            if (scripted) continue;
            s.Post(At(x0, y0, t, px, py, kMsgMouseMove, q));
            if (what <= 4) {
                s.Post(At(x0, y0, t, px, py, kMsgLeftDown, q));
                s.Post(At(x0, y0, t, px, py, kMsgLeftUp, q));
            } else if (what == 5) {
                s.Post(At(x0, y0, t, px, py, kMsgRightDown, q));
                s.Post(At(x0, y0, t, px, py, kMsgRightUp, q));
            }
        }
        if (r() % 2) {
            s.Post(At(x0, y0, ok, 30, 15, kMsgMouseMove));
            s.Post(At(x0, y0, ok, 30, 15, kMsgLeftDown));
            s.Post(At(x0, y0, ok, 30, 15, kMsgLeftUp));
        }
        if (r() % 4 == 0) {  // the turn timer expires before the Escapes (CAdvPopup's handler: exitDialog)
            s.onHook = [&s](bool image, int32_t) { s.ExpireTurn(image); };
            s.PostHook(1);
        }
        s.escapeWhenDone = true;

        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        void* refHero = s.RefHero(hero);
        if (!Guarded([&] {
                if (kind == 0)
                    ref::CallFast<void>(kDoEventGarrison, refHero, static_cast<void*>(refGarrison.data()));
                else if (kind == 1)
                    ref::CallFast<void>(kJoinByArmy, refHero, static_cast<void*>(refGarrison.data() + 4), int(leaveGuards));
                else
                    ref::CallFast<void>(kJoinByType, refHero, joinType, joinCount);
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        if (trace) std::fprintf(stderr, "  image done: src %d %s\n", int(h3mtest::U32At(s.refTownManager.data() + 0x130)), reinterpret_cast<const char*>(s.refTownManager.data() + 0x144));
        uistand::g_clock = clock0;
        const h3::map::Army before = gar.army;
        const h3::town::ArmyRef army{gar.army.types, gar.army.counts};
        if (kind == 0)
            RunGarrison(s.world, manager, hero, int8_t(gar.owner), gar.removable != 0, army);
        else if (kind == 1)
            RunMonsterJoin(s.world, manager, hero, army, leaveGuards);
        else
            RunMonsterJoin(s.world, manager, hero, joinType, joinCount);
        joins += kind != 0;
        calls += int(s.refCalls.size());

        std::string d = s.Compare();
        if (d.empty()) d = s.CompareHeroes();
        if (d.empty() && kind != 2 && std::memcmp(refGarrison.data() + 4, &gar.army, sizeof gar.army) != 0)
            d = "the top army";
        changed += std::memcmp(&before, &gar.army, sizeof before) != 0;
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " (kind " + std::to_string(kind) + "): " + d);
    }
    std::printf("  %d windows (%d not reproduced, %d join windows), %d other windows' calls, %d armies changed\n",
                cases, refused, joins, calls, changed);
    CHECK(changed > 0);
    CHECK_EQ(bad, 0);
}

namespace {
constexpr uistand::GogAddr kHillFortCtor = 0x4e75f0, kHillFortDtor = 0x4e7e10, kHillFortModal = 0x4e7e90,
                   kCenterWindow = 0x5ff240, kHillFortHover = 0x67f184;
}  // namespace

// The Hill Fort's window: the current hero's army (base creatures of every level, upgraded ones, empty slots, a stack
// of one, counts up to thousands), the current player's resources around the costs; hovers, the creatures' windows
// (left and right clicks on the portraits and counts), the hero's portrait, the upgrade buttons and "upgrade all",
// then OK; the army and the resources after.
namespace {
// A creature type past the table (or below it) whose akCreatureTypeTraits row ours reads (QR1-T9): its town and
// level pass recalculate's flat g_dwellingType reads and its plural name pointer lies in the image; -1 if none was
// found in a few tries.
int32_t PastFortType(const scrstand::PortData& d, std::mt19937& r) {
    for (int tries = 0; tries < 200; ++tries) {
        const int32_t type = r() % 3 == 0 ? -int32_t(2 + r() % 4000) : int32_t(150 + r() % 30000);
        const std::optional<int32_t> town = h3::game::CreatureRowI32(d.heroTables, type, 0),
                                     level = h3::game::CreatureRowI32(d.heroTables, type, 4),
                                     plural = h3::game::CreatureRowI32(d.heroTables, type, 0x18);
        if (!town || !level || !plural || !d.exe.At(uint32_t(*plural), 1)) continue;
        if (*town == -1) return type;
        const int64_t flat = int64_t(*town) * 14 + *level;
        if (flat >= 0 && flat + 7 < 9 * 14) return type;
    }
    return -1;
}
}  // namespace

TEST(Diff_MapHillFortWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_screens = &s;
    std::mt19937 r(9292);
    HillFortMemory memory;  // g_hillFortHoverId: it persists across the cases on both sides
    s.st.SetGlobal(kHillFortHover, uint32_t(-1));
    // g_calligraphicFont (game::init loads it; the window measures the counts' row with it).
    s.st.SetGlobal(uistand::GogAddr(0x698a14), uint32_t(uintptr_t(uistand::Stand::RefGetFont("Calli10R.fnt"))));
    int bad = 0, cases = 0, refused = 0, upgraded = 0, dialogs = 0, pastTypes = 0;
    const int n = test::Cases(300);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        g.mapKind = r() % 4 == 0 ? 0 : 2;
        const int local = int(r() % 8);
        for (auto& p : g.players) {
            for (auto& v : p.resources) v = int32_t(r() % 3 == 0 ? r() % 20 : r() % 60);
            p.resources[6] = int32_t(r() % 3 == 0 ? r() % 2000 : r() % 60000);
        }
        const int hero = int(r() % h3::game::kHeroCount);
        h3::game::HeroState& h = g.heroes[size_t(hero)];
        h.owner = int8_t(local);
        for (int k = 0; k < 7; ++k) {
            h.armyTypes[k] = r() % 4 == 0 ? -1 : scrstand::RealCreature(s.port, int(r() % 150));
            h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : int32_t(r() % 6 == 0 ? 1 : r() % 8 == 0 ? r() % 5000 : 1 + r() % 60);
            // QR1-T9: now and then a type past the creature table whose row ours knows (its town / level pass the
            // dwelling read and its plural name pointer lies in the image).
            if (r() % 10 == 0) {
                const int32_t past = PastFortType(s.port, r);
                if (past != -1 && PastTables()) {
                    h.armyTypes[k] = past;
                    h.armyCounts[k] = 1 + int32_t(r() % 60);
                    ++pastTypes;
                }
            }
        }
        const int current = r() % 5 == 0 ? int(r() % 8) : local;
        g.players[size_t(current)].currentHero = hero;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, current);
        s.SyncGame();
        s.Reset(uint32_t(r()));

        // The gestures: the window is centred at (73, 122).
        const int x0 = (800 - 0x28c) / 2, y0 = (600 - 0x15c) / 2;
        std::vector<Rect> targets;
        for (int k = 0; k < 7; ++k) {
            targets.push_back({0x68 + 0x4c * k + 3, 0x3c, 0x3a, 0x40});  // the portrait and the count
            targets.push_back({0x6b + 0x4c * k, 0xab, 0x3a, 0x1d});      // the upgrade button
        }
        targets.push_back({0x1e, 0x3c, 0x3a, 0x40});   // the hero
        targets.push_back({0x1e, 0xe8, 0x3a, 0x1d});   // upgrade all
        targets.push_back({0, 0, 0x28c, 0x15c});       // the window
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        for (int i = Between(r, 0, 16); i > 0; --i) {
            const Rect& t = targets[r() % targets.size()];
            const int px = Between(r, 0, t.w - 1), py = Between(r, 0, t.h - 1);
            s.Post(At(x0, y0, t, px, py, kMsgMouseMove));
            const int what = int(r() % 6);
            if (what <= 2) {
                s.Post(At(x0, y0, t, px, py, kMsgLeftDown));
                s.Post(At(x0, y0, t, px, py, kMsgLeftUp));
            } else if (what == 3) {
                s.Post(At(x0, y0, t, px, py, kMsgRightDown));
                s.Post(At(x0, y0, t, px, py, kMsgRightUp));
            }
        }
        for (int k = 0; k < 8; ++k) s.Answer(0x7801);
        if (r() % 4 == 0) {  // the turn timer expires before the Escapes (CAdvPopup's handler: exitDialog)
            s.onHook = [&s](bool image, int32_t) { s.ExpireTurn(image); };
            s.PostHook(1);
        }
        s.escapeWhenDone = true;
        const bool trace = std::getenv("H3_TRACE") != nullptr;
        if (trace) std::fprintf(stderr, "case %d\n", c);

        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        std::vector<uint8_t> window(0x400, 0);
        if (!Guarded([&] {
                void* w = window.data();
                ref::CallThis<void*>(kHillFortCtor, w);
                if (trace) std::fprintf(stderr, "  constructed\n");
                ref::CallThis<void>(kCenterWindow, w, -1, -1);
                ref::CallThis<void>(kHillFortModal, w);
                if (trace) std::fprintf(stderr, "  modal done\n");
                ref::CallThis<void>(kHillFortDtor, w);
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        if (trace) std::fprintf(stderr, "  image done\n");
        uistand::g_clock = clock0;
        const h3::game::HeroState before = h;
        RunHillFort(s.world, memory, hero);
        dialogs += int(s.refDialogs.size());

        std::string d = s.Compare();
        if (d.empty()) d = s.CompareHeroes();
        for (int p = 0; p < 8 && d.empty(); ++p) {
            const uint8_t* pl = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p;
            for (int k = 0; k < 7; ++k)
                if (h3mtest::U32At(pl + 0x9c + 4 * k) != uint32_t(g.players[size_t(p)].resources[size_t(k)]))
                    d = "resources of player " + std::to_string(p);
        }
        if (d.empty() && uistand::At<int32_t>(kHillFortHover) != memory.hoverId) d = "g_hillFortHoverId";
        upgraded += std::memcmp(before.armyTypes, h.armyTypes, sizeof h.armyTypes) != 0;
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d windows (%d not reproduced), %d with upgrades, %d message boxes; %d slots past the creature "
                "table\n",
                cases, refused, upgraded, dialogs, pastTypes);
    CHECK(upgraded > 0);
    CHECK_EQ(bad, 0);
}

namespace {
constexpr uistand::GogAddr kUniversityCtor = 0x5ef500, kUniversityModal = 0x5f0a20, kUniversityDelete = 0x5f0760;
}  // namespace

// The university's window (the map's and the Conflux's picture): a random hero (its class, skills known, eight skills
// or fewer), four offered skills, the owner's gold around the tuition; hovers, the skills chosen (left and right
// clicks), buying, cancelling, the help of the buttons, then OK; the hero and the resources after.
TEST(Diff_MapUniversityWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_screens = &s;
    std::mt19937 r(9393);
    int bad = 0, cases = 0, refused = 0, bought = 0, dialogs = 0, blankCases = 0;
    const int n = test::Cases(300);
    // QR-F-8: the memory the university reads past its tables, as the running image holds it. The class rows and the
    // static data after them (game::HeroClassTableByte), byte for byte where ours models it; akSSkillTraits' records
    // -1..71 (SkillTraitsCell): each modelled dword's string (or zero) against the image's.
    {
        constexpr uistand::GogAddr kClassTable = 0x67d868, kSkillTraits = 0x698cf0;
        int classBytes = 0, classDiffer = 0, cells = 0, cellsDiffer = 0;
        for (int64_t off = 0; off < h3::game::kHeroClassTailEnd; ++off) {
            const std::optional<uint8_t> ours = h3::game::HeroClassTableByte(s.world.db->heroClasses, off);
            if (!ours) continue;
            ++classBytes;
            const uint8_t theirs = *reinterpret_cast<const uint8_t*>(uintptr_t(kClassTable + uint32_t(off)));
            if (theirs != *ours && classDiffer++ < 4)
                test::Fail(__FILE__, __LINE__, "class table byte +" + std::to_string(off));
        }
        for (int skill = PastTables() ? -1 : 0; skill < (PastTables() ? 72 : int(h3::game::kSecondarySkillCount)); ++skill)
            for (int field = 0; field < 4; ++field) {
                const std::optional<const char*> ours = SkillTraitsCell(*s.world.db, skill, field);
                if (!ours) continue;
                ++cells;
                const char* theirs = *reinterpret_cast<const char* const*>(
                    uintptr_t(kSkillTraits + uint32_t(16 * skill + 4 * field)));
                const bool same = (!theirs || !*ours) ? theirs == *ours : std::strcmp(theirs, *ours) == 0;
                if (!same && cellsDiffer++ < 4)
                    test::Fail(__FILE__, __LINE__,
                               "skill record " + std::to_string(skill) + " field " + std::to_string(field));
            }
        std::printf("  QR-F-8: %d class table bytes (%d differ), %d skill record cells (%d differ)\n", classBytes,
                    classDiffer, cells, cellsDiffer);
        CHECK(classBytes > 0 && cells > 0);
    }
    int q8Cases = 0, q8Compared = 0;
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        const int local = int(r() % 8);
        for (auto& p : g.players) p.resources[6] = int32_t(r() % 3 == 0 ? 1990 + r() % 20 : r() % 9000);
        const int hero = int(r() % h3::game::kHeroCount);
        h3::game::HeroState& h = g.heroes[size_t(hero)];
        h.owner = int8_t(r() % 10 == 0 ? r() % 8 : local);
        h.heroClass = int32_t(r() % h3::game::kHeroClassCount);
        for (auto& v : h.secSkill) v = 0;
        h.secSkillCount = 0;
        const int known = r() % 4 == 0 ? 8 : int(r() % 8);
        for (int k = 0; k < known; ++k) {
            const int sk = int(r() % h3::game::kSecondarySkillCount);
            if (h.secSkill[sk]) continue;
            h.secSkill[sk] = int8_t(1 + r() % 3);
            h.secSkillPosition[sk] = int8_t(++h.secSkillCount);
        }
        std::array<int32_t, 4> skills{};
        for (auto& sk : skills) sk = int32_t(r() % h3::game::kSecondarySkillCount);
        // QR-F-8 (a stream of its own): a third of the cases offer skills past the table (-1, the hero / class names'
        // records 28..71, the class rows' name bytes 44..47 that stay refusals where the chance is read) to classes
        // 0..17. Not -2 or 72: the image faults there (a negative frame; skillClick's setText of the unknown dword
        // after heroClassStrings, GOG 0x5f0c72), so ours refuses them without a case.
        static std::mt19937 q8(0x5f0790);
        const bool q8Case = q8() % 3 == 0 && PastTables();
        if (q8Case) {
            static const int32_t kPast[] = {-1, 28, 33, 40, 44, 47, 50, 56, 60, 66, 67, 70, 71};
            for (auto& sk : skills)
                if (q8() % 4 != 0) sk = kPast[q8() % std::size(kPast)];
            if (q8() % 3 == 0) h.heroClass = int32_t(q8() % 2 ? 17 : 0);
            ++q8Cases;
        }
        const bool town = r() % 4 == 0;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        // oor-close-hero (a stream of its own): one case in four with genrltxt.txt's lines all empty on both sides (an
        // edited LOD): a skill chosen sets the tuition and purchase lines from the formatString of an empty line, a
        // string without a buffer (type_university_window::skillClick's c_str arms, GOG 0x5f0c7e / 0x5f0cec).
        static std::mt19937 blankStream(0x5f0c7e);
        blanktext::BlankGeneralText blank(const_cast<h3::game::GameDatabase*>(s.world.db)->texts, blankStream() % 4 == 0);
        blankCases += blank.On();

        const int x0 = (800 - 465) / 2, y0 = (600 - 388) / 2;
        std::vector<Rect> targets = {{54, 234, 44, 44}, {158, 234, 44, 44}, {261, 234, 44, 44}, {365, 234, 44, 44},
                                     {148, 300, 64, 32}, {252, 300, 64, 32}, {200, 313, 64, 30}, {216, 208, 32, 32},
                                     {210, 50, 44, 44}, {0, 0, 465, 388}};
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        for (int i = Between(r, 0, 16); i > 0; --i) {
            const size_t pick = r() % 10 < 4 ? r() % 4 : r() % targets.size();
            const Rect& t = targets[pick];
            const int px = Between(r, 0, t.w - 1), py = Between(r, 0, t.h - 1);
            s.Post(At(x0, y0, t, px, py, kMsgMouseMove));
            const int what = int(r() % 6);
            if (what <= 2) {
                s.Post(At(x0, y0, t, px, py, kMsgLeftDown));
                s.Post(At(x0, y0, t, px, py, kMsgLeftUp));
            } else if (what == 3) {
                s.Post(At(x0, y0, t, px, py, kMsgRightDown));
                s.Post(At(x0, y0, t, px, py, kMsgRightUp));
            }
        }
        // uitest13 (a stream of its own): on a third of the cases a skill is chosen and the purchase button clicked
        // with the right button held (the release keeps the press's right bit: purchaseClick's "neither help nor
        // buy" return 0, GOG 0x5f116b).
        static std::mt19937 heldStream(0x41e7);
        if (heldStream() % 3 == 0) {
            const Rect skill = targets[heldStream() % 4], buy{148, 300, 64, 32};
            for (int e : {kMsgMouseMove, kMsgLeftDown, kMsgLeftUp}) s.Post(At(x0, y0, skill, 20, 20, e));
            s.Post(At(x0, y0, buy, 30, 15, kMsgMouseMove));
            s.Post(At(x0, y0, buy, 30, 15, kMsgLeftDown, 0x200));
            s.Post(At(x0, y0, buy, 30, 15, kMsgLeftUp, 0x200));
        }
        for (int k = 0; k < 8; ++k) s.Answer(0x7801);
        if (r() % 4 == 0) {  // the turn timer expires before the Escapes (CAdvPopup's handler: exitDialog)
            s.onHook = [&s](bool image, int32_t) { s.ExpireTurn(image); };
            s.PostHook(1);
        }
        s.escapeWhenDone = true;
        const bool trace = std::getenv("H3_TRACE") != nullptr;
        if (trace) std::fprintf(stderr, "case %d\n", c);

        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        std::vector<uint8_t> window(0x200, 0);
        std::vector<int32_t> university(skills.begin(), skills.end());
        if (!Guarded([&] {
                void* w = window.data();
                ref::CallThis<void*>(kUniversityCtor, w, static_cast<void*>(s.RefHero(hero)),
                                     static_cast<void*>(university.data()), int(town));
                ref::CallThis<void>(kCenterWindow, w, -1, -1);
                ref::CallThis<void>(kUniversityModal, w, 0);
                ref::CallThis<void*>(kUniversityDelete, w, 0);
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        uistand::g_clock = clock0;
        const int32_t gold0 = h.owner >= 0 ? g.players[size_t(h.owner)].resources[6] : 0;
        RunUniversity(s.world, hero, skills, town);
        dialogs += int(s.refDialogs.size());

        std::string d = s.Compare();
        if (d.empty()) d = s.CompareHeroes();
        for (int p = 0; p < 8 && d.empty(); ++p) {
            const uint8_t* pl = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p;
            if (h3mtest::U32At(pl + 0x9c + 4 * 6) != uint32_t(g.players[size_t(p)].resources[6]))
                d = "gold of player " + std::to_string(p);
        }
        bought += h.owner >= 0 && g.players[size_t(h.owner)].resources[6] != gold0;
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        q8Compared += q8Case;
        if (!d.empty() && std::getenv("H3_TRACE")) {
            for (const auto& a : s.refDialogs) std::fprintf(stderr, "  ref dialog %d %d %d: %.60s\n", a.type, a.res1, a.extra1, a.text.c_str());
            for (const auto& a : s.host.dialogs) std::fprintf(stderr, "  my  dialog %d %d %d: %.60s\n", a.type, a.res1, a.extra1, a.text.c_str());
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d windows (%d not reproduced), %d with skills bought, %d message boxes\n", cases, refused, bought,
                dialogs);
    std::printf("  oor-close-hero: %d windows with genrltxt.txt's lines empty\n", blankCases);
    std::printf("  QR-F-8: %d windows with skills or classes past the tables (%d compared)\n", q8Cases, q8Compared);
    CHECK(q8Compared > 0 || !PastTables());
    CHECK(blankCases > 0);
    CHECK(bought > 0);
    CHECK_EQ(bad, 0);
}

namespace {
constexpr uistand::GogAddr kInitMagicSkills = 0x5d2d80;  // thiscall type_university::initializeMagicSkills()
}  // namespace

// TH-F1: the Conflux's Magic University in the town screen (townManager::doUniversity GOG 0x5d2da0: the window at the
// constructor's place, no centreWindow, the four schools of initializeMagicSkills, the Conflux picture). Our App opens
// it through RunTownUniversity. Cases: a hero with fewer than eight skills buys one (gold 2000+), the same without the
// gold, and a hero with eight skills; plus random clicks on more seeds.
TEST(Diff_TownUniversity) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_screens = &s;
    // The image's school list.
    std::array<int32_t, 4> imageSkills{};
    ref::CallThis<void*>(kInitMagicSkills, static_cast<void*>(imageSkills.data()));
    CHECK(imageSkills == TownUniversitySkills());
    std::mt19937 r(0x5d2da0);
    int bad = 0, cases = 0, refused = 0, bought = 0;
    const int n = 3 + test::Cases(24);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        const int local = int(r() % 8);
        // Case 0: buys (gold 2000+, < 8 skills); case 1: 1999 gold; case 2: eight skills; then random.
        const int kind = c < 3 ? c : int(r() % 3);
        for (auto& p : g.players) p.resources[6] = int32_t(kind == 1 ? 1999 : 2000 + r() % 7000);
        const int hero = int(r() % h3::game::kHeroCount);
        h3::game::HeroState& h = g.heroes[size_t(hero)];
        h.owner = int8_t(local);
        h.heroClass = int32_t(r() % h3::game::kHeroClassCount);
        for (auto& v : h.secSkill) v = 0;
        h.secSkillCount = 0;
        const int known = kind == 2 ? 8 : int(r() % 8);
        while (h.secSkillCount < known) {
            const int sk = int(r() % h3::game::kSecondarySkillCount);
            if (sk >= 14 && sk <= 17 && kind != 2 && r() % 2) continue;  // keep some schools to buy
            if (h.secSkill[sk]) continue;
            h.secSkill[sk] = int8_t(1 + r() % 3);
            h.secSkillPosition[sk] = int8_t(++h.secSkillCount);
        }
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));

        const int x0 = 135, y0 = 206;  // the constructor's place (no centreWindow in doUniversity)
        const std::vector<Rect> skillRects = {{54, 234, 44, 44}, {158, 234, 44, 44}, {261, 234, 44, 44}, {365, 234, 44, 44}};
        const Rect buy{148, 300, 64, 32};
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        // A school not owned, if any (else the first): click it, then the purchase button.
        int pick = 0;
        for (int k = 0; k < 4; ++k)
            if (!h.secSkill[size_t(imageSkills[size_t(k)])]) {
                pick = k;
                break;
            }
        if (c >= 3 && r() % 3 == 0) pick = int(r() % 4);
        for (int e : {kMsgMouseMove, kMsgLeftDown, kMsgLeftUp}) s.Post(At(x0, y0, skillRects[size_t(pick)], 20, 20, e));
        for (int e : {kMsgMouseMove, kMsgLeftDown, kMsgLeftUp}) s.Post(At(x0, y0, buy, 30, 15, e));
        for (int k = 0; k < 8; ++k) s.Answer(0x7801);
        s.escapeWhenDone = true;

        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        std::vector<uint8_t> window(0x200, 0);
        std::array<int32_t, 4> university = imageSkills;
        if (!Guarded([&] {
                void* w = window.data();
                ref::CallThis<void*>(kUniversityCtor, w, static_cast<void*>(s.RefHero(hero)),
                                     static_cast<void*>(university.data()), 1);
                ref::CallThis<void>(kUniversityModal, w, 0);
                ref::CallThis<void*>(kUniversityDelete, w, 0);
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        uistand::g_clock = clock0;
        const int32_t gold0 = g.players[size_t(local)].resources[6];
        const int count0 = h.secSkillCount;
        RunTownUniversity(s.world, hero);

        std::string d = s.Compare();
        // Debugging (H3_BLIT_SHOTS + H3_PROBE_OUT): the first differing blit's pixels - count, box, a few values - and
        // both screens as uni<case>_ref/_my.ppm.
        if (!d.empty() && std::getenv("H3_PROBE_OUT") && d.find(" #") != std::string::npos) {
            const size_t k = size_t(std::atoi(d.c_str() + d.find(" #") + 2));
            if (k < s.st.refShots.size() && k < s.st.myShots.size()) {
                const std::vector<uint16_t>& a = s.st.refShots[k];
                const std::vector<uint16_t>& b = s.st.myShots[k];
                int n = 0, l = 800, t = 600, rr = -1, bb = -1;
                for (size_t px = 0; px < a.size() && px < b.size(); ++px)
                    if (a[px] != b[px]) {
                        if (n < 6) std::printf("  px %d,%d: %04x vs %04x\n", int(px % 800), int(px / 800), a[px], b[px]);
                        ++n;
                        const int x = int(px % 800), y = int(px / 800);
                        l = std::min(l, x), t = std::min(t, y), rr = std::max(rr, x), bb = std::max(bb, y);
                    }
                std::printf("  case %d blit %zu: %d pixels differ in %d,%d..%d,%d\n", c, k, n, l, t, rr, bb);
                for (int side = 0; side < 2; ++side)
                    if (FILE* f = std::fopen((std::string(std::getenv("H3_PROBE_OUT")) + "/uni" + std::to_string(c) +
                                              (side ? "_my.ppm" : "_ref.ppm")).c_str(), "wb")) {
                        std::fprintf(f, "P6 800 600 255\n");
                        for (uint16_t px : side ? b : a) {
                            const uint8_t rgb[3] = {uint8_t((px >> 11) << 3), uint8_t(((px >> 5) & 63) << 2),
                                                    uint8_t((px & 31) << 3)};
                            std::fwrite(rgb, 1, 3, f);
                        }
                        std::fclose(f);
                    }
            }
        }
        if (d.empty()) d = s.CompareHeroes();
        for (int p = 0; p < 8 && d.empty(); ++p) {
            const uint8_t* pl = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p;
            if (h3mtest::U32At(pl + 0x9c + 4 * 6) != uint32_t(g.players[size_t(p)].resources[6]))
                d = "gold of player " + std::to_string(p);
        }
        const bool paid = g.players[size_t(local)].resources[6] != gold0;
        bought += paid;
        if (d.empty() && c == 0 && (!paid || h.secSkillCount != count0 + 1)) d = "the purchase case bought nothing";
        if (d.empty() && (c == 1 || c == 2) && paid) d = "bought without the gold or with eight skills";
        ++cases;
        if (s.Refused()) {
            ++refused;
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": not reproduced");
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d town university windows (%d not reproduced), %d with a school bought\n", cases, refused, bought);
    CHECK(bought > 0);
    CHECK_EQ(bad, 0);
}

namespace {
constexpr uistand::GogAddr kPuzzleCtor = 0x52c1e0, kPuzzleDelete = 0x52c570, kPuzzleUpdate = 0x52c6c0;
constexpr uistand::GogAddr kPiecesRemoved = 0x6976e8, kStopAllSamples = 0x599d90;

// soundManager::stopAllSamples(fade) (thiscall, one argument): a no-op while the test runs.
class StopSamplesPatch {
public:
    StopSamplesPatch() {
        DWORD old = 0;
        VirtualProtect(at_, 3, PAGE_EXECUTE_READWRITE, &old);
        std::memcpy(saved_, at_, 3);
        const uint8_t ret4[3] = {0xC2, 0x04, 0x00};
        std::memcpy(at_, ret4, 3);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~StopSamplesPatch() {
        std::memcpy(at_, saved_, 3);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }

private:
    uint8_t* at_ = reinterpret_cast<uint8_t*>(uintptr_t(kStopAllSamples));
    uint8_t saved_[3]{};
};
}  // namespace

// The obelisks' puzzle window: a random puzzle (alignment), a random board (the pieces removed), the resource bar's
// player and resources; the window built, every piece drawn (updatePuzzle(1)), the pieces left drawn again
// (updatePuzzle(0)), then run: moves, clicks, the accept button or its keys.
TEST(Diff_MapPuzzleWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_screens = &s;
    StopSamplesPatch noSamples;
    static h3::adv::PuzzleTables tables;
    if (!h3::adv::LoadPuzzleTables(s.port.exe, ref::ExeFor<h3::adv::PuzzleExeData>(), tables)) {
        test::Fail(__FILE__, __LINE__, "the puzzle tables");
        return;
    }
    std::mt19937 r(9494);
    int bad = 0, cases = 0, refused = 0, drawn = 0;
    const int n = test::Cases(80);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        const int local = int(r() % 8);
        for (auto& p : g.players)
            for (auto& v : p.resources) v = int32_t(r() % 100000);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        const int puzzle = int(r() % h3::adv::kPuzzleCount);
        std::bitset<h3::adv::kPuzzlePieces> removed;
        const int mode = int(r() % 4);
        for (int i = 0; i < h3::adv::kPuzzlePieces; ++i) removed[size_t(i)] = mode == 0 ? false : mode == 1 ? true : r() % 2;
        const uint64_t bits = removed.to_ullong();
        s.st.SetGlobal(kPiecesRemoved, uint32_t(bits));
        s.st.SetGlobal(kPiecesRemoved + 4, uint32_t(bits >> 32));

        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        const Rect accept{670, 538, 66, 32}, all{0, 0, 800, 600};
        for (int i = Between(r, 0, 8); i > 0; --i) {
            const Rect& t = r() % 2 ? accept : all;
            const int px = Between(r, 0, t.w - 1), py = Between(r, 0, t.h - 1);
            s.Post(At(0, 0, t, px, py, kMsgMouseMove));
            if (r() % 3 == 0) {
                s.Post(At(0, 0, t, px, py, kMsgLeftDown));
                s.Post(At(0, 0, t, px, py, kMsgLeftUp));
            }
        }
        {  // uitest12 (a stream of its own): a key no button holds (the window handler's key arm, GOG 0x52c65d / 0x52c663;
           // Escape and Enter are the accept button's hotkeys, taken by the button first)
            static std::mt19937 keyRng(0x52c6u);
            if (keyRng() % 3 == 0) {
                Message k;
                k.id = kMsgKeyDown;
                k.codeX = int(2 + keyRng() % 26);  // 2..27: neither Escape (1) nor Enter (28)
                s.Post(k);
                k.id = kMsgKeyUp;
                s.Post(k);
            }
        }
        s.escapeWhenDone = true;
        s.escapeKey = r() % 2 ? kKeyEscape : 28;

        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        std::vector<uint8_t> window(0x200, 0);
        int refAll = 0, refLeft = 0;
        if (!Guarded([&] {
                void* w = window.data();
                ref::CallThis<void*>(kPuzzleCtor, w, puzzle);
                refAll = ref::CallThis<int>(kPuzzleUpdate, w, 1);
                refLeft = ref::CallThis<int>(kPuzzleUpdate, w, 0);
                const uint32_t doModal = h3mtest::U32At(reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(window.data()) + 6 * 4)));
                ref::CallThis<void>(doModal, w, 0);
                ref::CallThis<void*>(kPuzzleDelete, w, 0);
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        uistand::g_clock = clock0;
        int myAll = 0, myLeft = 0;
        {
            PuzzleWindow w(s.world, tables, removed, puzzle);
            myAll = w.UpdatePuzzle(true);
            myLeft = w.UpdatePuzzle(false);
            w.DoModal(false);
        }
        s.escapeKey = kKeyEscape;
        drawn += myLeft;
        std::string d = s.Compare();
        if (d.empty() && (refAll != myAll || refLeft != myLeft))
            d = "updatePuzzle " + std::to_string(refAll) + "/" + std::to_string(refLeft) + " vs " + std::to_string(myAll) +
                "/" + std::to_string(myLeft);
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d windows (%d not reproduced), %d pieces left drawn\n", cases, refused, drawn);
    CHECK_EQ(bad, 0);
}

namespace {
// The altar's doll slots (g_slotDefinitions 0x641228) and offering rows ({x, y, count}: g_rowStart, g_rowSize).
constexpr int kAltarSlots[19][2] = {{143, 18},  {202, 230}, {143, 68}, {17, 57},   {196, 172}, {143, 119}, {65, 57},
                                    {244, 172}, {149, 283}, {17, 131}, {33, 181},  {49, 232},  {65, 283},  {198, 18},
                                    {244, 18},  {244, 64},  {244, 110}, {244, 299}, {15, 283}};
constexpr int kAltarRows[5][3] = {{314, 50, 5}, {314, 120, 5}, {314, 190, 5}, {314, 260, 5}, {395, 330, 2}};
constexpr uistand::GogAddr kSacrificeCtor = 0x55fdd0, kSacrificeModal = 0x5653b0, kSacrificeDelete = 0x560350;
constexpr uistand::GogAddr kGiveExperience = 0x4e33b0;

// hero::giveExperience(amount, check, capWindow) (thiscall, three arguments): recorded among the other windows' calls.
int __fastcall RecGiveExperience(const uint8_t* he, void*, int amount, int check, int cap) {
    const int id = int((he - g_screens->RefHero(0)) / h3::game::kHeroStateSize);
    char buf[96];
    std::snprintf(buf, sizeof buf, "giveExperience %d %d %d %d", id, amount, check, cap);
    g_screens->refCalls.push_back(buf);
    return 0;
}
// creatureClick's TViewArmyWindow::centerWindow (the call at 0x565334): the stand's creature window is a record, not
// a window (the view itself is recorded by its constructor and doModal / quickView).
void __fastcall NoCenterWindow(void*, void*, int, int) {}
class CallSitePatch {
public:
    CallSitePatch(uint32_t at, const void* to) : at_(reinterpret_cast<uint8_t*>(uintptr_t(at))) {
        DWORD old = 0;
        VirtualProtect(at_, 5, PAGE_EXECUTE_READWRITE, &old);
        std::memcpy(saved_, at_, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(to) - (reinterpret_cast<uintptr_t>(at_) + 5));
        std::memcpy(at_ + 1, &rel, 4);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~CallSitePatch() {
        std::memcpy(at_, saved_, 5);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }

private:
    uint8_t* at_;
    uint8_t saved_[5]{};
};
constexpr uistand::GogAddr kCreatureClickCenter = 0x565334;

class GiveExperiencePatch {
public:
    GiveExperiencePatch() {
        DWORD old = 0;
        VirtualProtect(at_, 5, PAGE_EXECUTE_READWRITE, &old);
        std::memcpy(saved_, at_, 5);
        at_[0] = 0xE9;
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&RecGiveExperience) - (reinterpret_cast<uintptr_t>(at_) + 5));
        std::memcpy(at_ + 1, &rel, 4);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~GiveExperiencePatch() {
        std::memcpy(at_, saved_, 5);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }

private:
    uint8_t* at_ = reinterpret_cast<uint8_t*>(uintptr_t(kGiveExperience));
    uint8_t saved_[5]{};
};
}  // namespace

// The Altar of Sacrifice's window: a random hero (any class: the creature mode of Inferno and Necropolis heroes, the
// artifact mode of the others; Learning and its specialty for the experience factor; worn artifacts, the backpack,
// the army), every map kind (the SoD fifth misc slot); hovers, left and right clicks on the doll, the backpack and its
// arrows, the altar's places, the held artifact, the army slots of both panes, the slider and the buttons (empty the
// backpack, all, sacrifice, the two modes), then OK or Enter. Compared: the screens, the message boxes, the other
// windows' calls (the creature window, the spellbook, the pointer, hero::giveExperience recorded on both sides) and
// the heroes after the window.
TEST(Diff_MapSacrificeWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_screens = &s;
    GiveExperiencePatch giveExperience;
    CallSitePatch noCenter(kCreatureClickCenter, reinterpret_cast<const void*>(&NoCenterWindow));
    std::mt19937 r(9595);
    int bad = 0, cases = 0, refused = 0, given = 0, creatureMode = 0, changed = 0, rightReleaseCases = 0;
    int pastTraitCases = 0, pastTraitCompared = 0, pastTraitRefused = 0, pastClassCases = 0, pastClassCompared = 0;
    int blankCases = 0;
    int boundaryCases = 0, topCases = 0;  // TH-G9
    const int n = test::Cases(300);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.mapKind = int32_t(r() % 3);
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        const int local = int(r() % 8);
        const int hero = int(r() % h3::game::kHeroCount);
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        h3::game::HeroState h;
        h.id = hero;
        h.owner = int8_t(local);
        h.heroClass = int32_t(r() % h3::game::kHeroClassCount);
        std::strncpy(h.name, s.port.db.heroes[size_t(hero)].name.c_str(), sizeof h.name - 1);
        // Now and then a high level: experience in the millions (updateExperience's convertWithCommas groups).
        h.level = int16_t(r() % 6 == 0 ? Between(r, 30, 70) : Between(r, 1, 30));
        const std::optional<int32_t> base = h3::game::ExperienceForLevel(h.level, s.port.levelConstants);
        const std::optional<int32_t> next = h3::game::ExperienceForLevel(h.level + 1, s.port.levelConstants);
        h.experience = base && next ? Between(r, *base, *next - 1) : 0;
        // TH-G9, a stream of its own: one case in three with the experience on a level's boundary (the level's own
        // threshold, one or two points short of the next) or near the top (a level 70..88 with the experience a few
        // points under 2^31: a hacked save past the experience table).
        static std::mt19937 boundary(0x56a9e5u);
        const int boundaryPick = int(boundary() % 9);
        if (boundaryPick < 2 && base && next) {
            h.experience = boundaryPick == 0 ? *base : *next - Between(boundary, 1, 2);
            ++boundaryCases;
        } else if (boundaryPick == 2) {
            h.level = int16_t(Between(boundary, 70, 88));
            h.experience = 0x7fffffff - Between(boundary, 0, 5000);
            ++topCases;
        }
        if (r() % 2) {
            // Learning is skill 21 (index 1, Archery, before TH-G9: the factor was never above 1)
            h.secSkill[21] = int8_t(Between(r, 1, 3));
            h.secSkillPosition[21] = 1;
            h.secSkillCount = 1;
        }
        for (int k = 0; k < 7; ++k) {
            h.armyTypes[k] = r() % 3 == 0 ? -1 : scrstand::RealCreature(s.port, int(r() % h3::game::kCreatureCount));
            h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : Between(r, 1, r() % 4 ? 30 : 5000);
        }
        if (r() % 6 == 0)  // one stack only
            for (int k = 1; k < 7; ++k) h.armyTypes[k] = -1, h.armyCounts[k] = 0;
        const int arts = Between(r, 0, 16);
        for (int k = 0; k < arts; ++k) {
            h3::game::HeroArtifact a;
            static const int32_t kCombos[] = {129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140};
            a.id = r() % 8 == 0 ? kCombos[r() % 12] : int32_t(r() % 141);
            a.extra = a.id == 1 ? int32_t(r() % 70) : -1;
            if (a.id == 2) continue;  // the Grail
            h3::game::EquipArtifact(h, a, -1, s.port.heroTables, hw);
        }
        // HD.UI.Ext.SpellScroll (the stand's run with the setting on), a stream of its own: scrolls worn by the hero.
        static std::mt19937 scrolls(0x562ad0);
        if (h3::mod::Current().hd.spellScroll)
            for (int k = int(scrolls() % 3); k > 0; --k)
                h3::game::EquipArtifact(h, h3::game::HeroArtifact{1, int32_t(scrolls() % 70)}, -1, s.port.heroTables, hw);
        const int pack = r() % 10 == 0 ? 64 : Between(r, 0, 9);
        for (int k = 0; k < pack; ++k) {
            h3::game::HeroArtifact a;
            a.id = int32_t(7 + r() % 134);
            a.extra = -1;
            if (r() % 10 == 0) a.id = 1, a.extra = int32_t(r() % 70);
            h3::game::AddToBackpack(h, a);
        }
        // QR-F-1 / QR-F-11, a stream of its own: on a quarter of the cases artifacts 144 and 145 (a hacked save,
        // past akArtifactTraits into the slot table; artifact.def has their frames) in the backpack.
        static std::mt19937 pastTraits(0x144145);
        if (pastTraits() % 4 == 0 && PastTables()) {
            const int count = Between(pastTraits, 1, 3);
            for (int k = 0; k < count && int8_t(h.backpackCount) < 64; ++k) {
                h3::game::HeroArtifact a;
                a.id = int32_t(144 + pastTraits() % 2);
                a.extra = -1;
                h3::game::AddToBackpack(h, a);
            }
            ++pastTraitCases;
        }
        // QR-F-2, a stream of its own: on a sixth of the cases a hero class past the table (a hacked save): 18, the
        // portrait-name literals 19..99 (both modes open), or a refused row (-8..-1, 100..120: run-time memory).
        static std::mt19937 pastClass(0x18c1a55);
        const int pastClassPick = int(pastClass() % 6);
        if (pastClassPick == 0 && PastTables()) {
            const int kind = int(pastClass() % 6);
            h.heroClass = kind == 0 ? 18 : kind < 5 ? Between(pastClass, 19, 99)
                                     : int32_t(pastClass() % 2 ? -Between(pastClass, 1, 8) : Between(pastClass, 100, 120));
            ++pastClassCases;
        }
        // uitest12, a stream of its own: on a fifth of the cases with six or more backpack artifacts, holes (-1) in the
        // backpack below its last artifact (a hacked save: hero::rotateBackpack keeps them, the scrolled slots show
        // them empty: scrollBackpackLeft / Right's empty-slot arms); and on a third of the cases a few presses on the
        // buttons released with the right button (button::main's press loop ends on either release: a click).
        static std::mt19937 holes(0x401e5);
        const bool holed = holes() % 5 == 0 && int8_t(h.backpackCount) >= 6;
        if (holed)
            for (int k = 0; k + 1 < int8_t(h.backpackCount); ++k)
                if (holes() % 2) h.backpack[k] = {-1, -1};
        const int rightReleases = holes() % 3 == 0 ? Between(holes, 1, 4) : 0;
        // OORU-F-3 / OORU-F-4, a stream of its own: one case in four with genrltxt.txt's lines all empty on both sides
        // (an edited LOD, set after the stand's reset): the creature offering's experience text and both frames' help
        // (updateCreatureOffering's c_str arms, GOG 0x562fb8, 0x5630d0, 0x5630e9) and the full backpack's error
        // (backpackClick, 0x56387f) come from the formatString of an empty line, a string without a buffer. Half of
        // them fill the backpack to 64 (an artifact taken from the doll then has nowhere to go there).
        static std::mt19937 blankStream(0x562fb8);
        const bool blankCase = blankStream() % 4 == 0;
        const bool blankFull = blankCase && blankStream() % 2 == 0;
        if (blankFull)
            while (int8_t(h.backpackCount) < 64) {
                h3::game::HeroArtifact a;
                a.id = int32_t(7 + blankStream() % 134);
                a.extra = -1;
                h3::game::AddToBackpack(h, a);
            }
        g.heroes[size_t(hero)] = h;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, local);
        s.host.magicTerrain = r() % 3 == 0 ? int(r() % 11) : -1;
        s.SyncGame();
        s.Reset(uint32_t(r()));
        blanktext::BlankGeneralText blank(const_cast<h3::game::GameDatabase*>(s.world.db)->texts, blankCase);
        blankCases += blank.On();
        s.world.refused = false;
        const int player = r() % 4 == 0 ? int(r() % 8) : local;

        const int x0 = (800 - 600) / 2, y0 = (600 - 593) / 2;
        // The targets: the doll and the backpack, the altar's places and the held artifact, the army slots of both
        // panes and the current pair, the buttons and the slider, the whole window.
        std::vector<Rect> doll, altar, army, buttons;
        for (int i = 0; i < 19; ++i) doll.push_back({kAltarSlots[i][0], kAltarSlots[i][1], 44, 44});
        for (int i = 0; i < 5; ++i) doll.push_back({43 + 44 * i, 352, 44, 44});
        for (int j = 0; j < 5; ++j)
            for (int i = 0; i < kAltarRows[j][2]; ++i) altar.push_back({kAltarRows[j][0] + 54 * i, kAltarRows[j][1], 44, 44});
        altar.push_back({279, 440, 44, 44});
        for (int i = 0; i < 6; ++i) army.push_back({45 + 83 * (i % 3), 109 + 98 * (i / 3), 58, 64});
        army.push_back({128, 305, 58, 64});
        for (int i = 0; i < 6; ++i) army.push_back({334 + 83 * (i % 3), 109 + 98 * (i / 3), 58, 64});
        army.push_back({417, 305, 58, 64});
        army.push_back({149, 421, 58, 64});
        army.push_back({395, 421, 58, 64});
        buttons = {{20, 352, 22, 46}, {264, 352, 22, 46}, {146, 520, 64, 32}, {392, 520, 64, 32}, {515, 421, 64, 32},
                   {269, 520, 64, 32}, {269, 520, 64, 32}, {230, 479, 138, 16}, {230, 479, 138, 16}};
        const Rect whole{0, 0, 600, 593}, ok{515, 520, 64, 30};
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        if (blankFull)  // OORU-F-4: the first worn artifact picked up, then put on the full backpack's first slot
            for (int k = 0; k < 13; ++k)
                if (h.bodyArtifacts[k].id != -1) {
                    for (const Rect& t : {doll[size_t(k)], doll[19]}) {
                        s.Post(At(x0, y0, t, 20, 20, kMsgMouseMove));
                        s.Post(At(x0, y0, t, 20, 20, kMsgLeftDown));
                        s.Post(At(x0, y0, t, 20, 20, kMsgLeftUp));
                    }
                    break;
                }
        if (holed)  // both backpack arrows clicked (the holes scrolled into the slots)
            for (int i = 0; i < 4; ++i) {
                const Rect& t = buttons[size_t(i % 2)];
                s.Post(At(x0, y0, t, 5, 20, kMsgMouseMove));
                s.Post(At(x0, y0, t, 5, 20, kMsgLeftDown));
                s.Post(At(x0, y0, t, 5, 20, kMsgLeftUp));
            }
        for (int i = 0; i < rightReleases; ++i) {
            const Rect& t = buttons[holes() % buttons.size()];
            const int px = Between(holes, 0, t.w - 1), py = Between(holes, 0, t.h - 1);
            s.Post(At(x0, y0, t, px, py, kMsgMouseMove));
            s.Post(At(x0, y0, t, px, py, kMsgLeftDown));
            s.Post(At(x0, y0, t, px, py, kMsgRightUp));
            s.Post(At(x0, y0, t, px, py, kMsgLeftUp));
        }
        // uitest13 (a stream of its own): on a third of the cases the left backpack arrow, the all-artifacts /
        // all-creatures button and the mode tabs are clicked with the right button held (button::select keeps
        // the press's right bit for the release: the callbacks get WIDGET_DESELECT with the right qualifier, the
        // "neither help nor click" return 0, GOG 0x563eec, 0x564676, 0x564dd3, 0x564fce).
        static std::mt19937 rightStream(0x5e13);
        if (rightStream() % 3 == 0) {
            // The left arrow and all-artifacts in the artifact mode, then the creatures tab clicked (heroes of the
            // Stronghold, Fortress and Conflux classes may do both), all-creatures and the artifacts tab.
            const Rect tab{515, 421, 54, 32};
            for (const Rect& t : {Rect{20, 352, 22, 46}, Rect{392, 520, 64, 32}, tab, Rect{392, 520, 64, 32}, tab}) {
                const int px = Between(rightStream, 2, t.w - 3), py = Between(rightStream, 2, t.h - 3);
                const bool toggle = t.x == tab.x && rightStream() % 2 == 0;  // a plain click: the mode changes
                s.Post(At(x0, y0, t, px, py, kMsgMouseMove));
                s.Post(At(x0, y0, t, px, py, kMsgLeftDown, toggle ? 0 : 0x200));
                s.Post(At(x0, y0, t, px, py, kMsgLeftUp, toggle ? 0 : 0x200));
            }
            ++rightReleaseCases;
        }
        const int clicks = Between(r, 0, 40);
        // One case in four: the turn timer expires after a click (exitDialog: the held artifact goes back to the hero).
        const int expireAt = r() % 4 == 0 ? Between(r, 0, std::max(clicks - 1, 0)) : -1;
        s.onHook = [&s](bool image, int32_t) { s.ExpireTurn(image); };
        for (int i = 0; i < clicks; ++i) {
            if (i == expireAt) s.PostHook(1);
            const int pick = int(r() % 20);
            const bool exit = pick == 0 && i + 3 < clicks && r() % 3 != 0;  // the OK button rarely before the end
            const Rect& t = exit        ? ok
                            : pick < 7  ? doll[r() % doll.size()]
                            : pick < 10 ? altar[r() % altar.size()]
                            : pick < 14 ? army[r() % army.size()]
                            : pick < 19 ? buttons[r() % buttons.size()]
                                        : whole;
            const int px = Between(r, 0, t.w - 1), py = Between(r, 0, t.h - 1);
            s.Post(At(x0, y0, t, px, py, kMsgMouseMove));
            const int what = int(r() % 6);
            if (what <= 3) {
                s.Post(At(x0, y0, t, px, py, kMsgLeftDown));
                s.Post(At(x0, y0, t, px, py, kMsgLeftUp));
            } else if (what == 4) {
                s.Post(At(x0, y0, t, px, py, kMsgRightDown));
                s.Post(At(x0, y0, t, px, py, kMsgRightUp));
            }
        }
        // Half the cases go on with input aimed at the widgets ours shows (scrstand::WidgetClicker), ours run first;
        // the stand's Enters end the window.
        scrstand::WidgetClicker clicker;
        const bool aimed = r() % 2 == 0;
        if (aimed) {
            clicker.r.seed(uint32_t(r()));
            clicker.budget = Between(r, 10, 90);
            clicker.tail = {kKeyEscape, kKeyEscape, 28};
            clicker.wm = s.st.wm.get();
            s.generator = std::ref(clicker);
        }
        if (!aimed && r() % 2) {  // OK at the end, else its hotkey Enter (Escape does nothing in this window)
            const Rect& t = ok;
            s.Post(At(x0, y0, t, 10, 10, kMsgMouseMove));
            s.Post(At(x0, y0, t, 10, 10, kMsgLeftDown));
            s.Post(At(x0, y0, t, 10, 10, kMsgLeftUp));
        }
        for (int k = 0; k < 12; ++k) s.Answer(0x7801);
        s.escapeWhenDone = true;
        s.escapeKey = 28;
        if (std::getenv("H3_TRACE")) std::fprintf(stderr, "case %d: hero %d class %d kind %d bp %d\n", c, hero, h.heroClass, g.mapKind, int(h.backpackCount));

        const uint32_t clock0 = uint32_t(r());
        // Ours first (the generated input is queued for the image while ours consumes it).
        uistand::g_clock = clock0;
        const h3::game::HeroState before = g.heroes[size_t(hero)];
        s.escapeKey = 28;
        RunSacrifice(s.world, hero, player, [&](int id, int amount) {
            char buf[96];
            std::snprintf(buf, sizeof buf, "giveExperience %d %d 1 1", g.heroes[size_t(id)].id, amount);
            s.host.calls.push_back(buf);
            return true;
        });
        s.generator = nullptr;
        bool past = false;
        for (int k = 0; k < 64; ++k) past |= before.backpack[k].id == 144 || before.backpack[k].id == 145;
        if (past && s.Refused()) {
            // The image faults once 144 or 145 is picked up: hero::canReplaceArtifactInSlot (0x4e2840) reads the slot
            // class (+8) out of the slot table's name pointer and indexes g_artifactSlotMasks with it. Ours refuses
            // there; the image is not run.
            ++cases;
            ++refused;
            ++pastTraitRefused;
            continue;
        }
        uistand::g_clock = clock0;
        std::vector<uint8_t> window(0x300, 0);
        if (!Guarded([&] {
                void* w = window.data();
                ref::CallThis<void*>(kSacrificeCtor, w, static_cast<void*>(s.RefHero(hero)), player);
                ref::CallThis<void>(kCenterWindow, w, -1, -1);
                ref::CallThis<void>(kSacrificeModal, w, 0);
                ref::CallThis<void*>(kSacrificeDelete, w, 0);
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        s.escapeKey = kKeyEscape;
        for (const std::string& call : s.host.calls) given += call.rfind("giveExperience", 0) == 0;
        const std::optional<int32_t> classTown = h3::game::HeroClassTownAt(s.port.heroTables, h.heroClass);
        creatureMode += classTown && *classTown >= 3 && *classTown <= 5;
        changed += std::memcmp(before.bodyArtifacts, g.heroes[size_t(hero)].bodyArtifacts, sizeof before.bodyArtifacts) != 0 ||
                   before.backpackCount != g.heroes[size_t(hero)].backpackCount;

        std::string d = s.Compare();
        if (d.empty()) d = s.CompareHeroes();
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && std::getenv("H3_TRACE")) {
            for (const auto& a : s.refDialogs) std::fprintf(stderr, "  ref dialog %d %d %d: %.60s\n", a.type, a.res1, a.extra1, a.text.c_str());
            for (const auto& a : s.host.dialogs) std::fprintf(stderr, "  my  dialog %d %d %d: %.60s\n", a.type, a.res1, a.extra1, a.text.c_str());
            for (const auto& a : s.refCalls) std::fprintf(stderr, "  ref call %s\n", a.c_str());
            for (const auto& a : s.host.calls) std::fprintf(stderr, "  my  call %s\n", a.c_str());
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
        pastTraitCompared += past;
        pastClassCompared += h.heroClass < 0 || h.heroClass >= 18;
    }
    std::printf("  %d windows (%d not reproduced, %d of the creature mode), %d with the artifacts moved, %d sacrifices, %d "
                "with the buttons clicked with the right button held; %d with artifacts 144/145 (%d compared, %d refused: the image faults)\n",
                cases, refused, creatureMode, changed, given, rightReleaseCases, pastTraitCases, pastTraitCompared,
                pastTraitRefused);
    std::printf("  QR-F-2: %d with a hero class past the table (%d compared)\n", pastClassCases, pastClassCompared);
    std::printf("  OORU-F-3/4: %d windows with genrltxt.txt's lines empty\n", blankCases);
    std::printf("  TH-G9: %d heroes on a level's experience boundary, %d near 2^31\n", boundaryCases, topCases);
    CHECK(boundaryCases > 0 && topCases > 0);
    CHECK(blankCases > 0);
    CHECK(pastTraitCompared > 0 || !PastTables());
    CHECK(pastClassCompared > 0 || !PastTables());
    CHECK(given > 0);
    CHECK_EQ(bad, 0);
}

// TH-G9: the Altar of Sacrifice over a grid with fixed click scripts: the script {all artifacts (the backpack) and
// sacrifice; one backpack artifact put on the altar and sacrificed; one worn artifact likewise; all creatures and
// sacrifice; one stack (of several) at its maximum and sacrificed; the hero's last stack at its maximum (getMaxAmount
// keeps one creature: with a count of 1 nothing is offered) and sacrificed} x Learning 0..3 x the Learning specialty
// or not x the experience {inside the level, the level's threshold, one and two short of the next, a level 70..88 a
// few points under 2^31} x the level {1, 5, 12, 25} x the artifact class (treasure, minor, major, relic: the
// artifacts offered) or the creature level and count (1, 2, 30, 5000) = 3840 cases, every 12th unless H3_FULL (every
// 2nd). The artifact scripts take a hero of an artifact-mode class (towns 0, 1, 2), the creature scripts one of the
// Inferno or Necropolis. Compared as Diff_MapSacrificeWindow: the screens, the dialogs, hero::giveExperience's
// amount recorded on both sides, the hero after the window; a last stack of one creature counted apart.
TEST(Diff_MapSacrificeGrid) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_screens = &s;
    GiveExperiencePatch giveExperience;
    CallSitePatch noCenter(kCreatureClickCenter, reinterpret_cast<const void*>(&NoCenterWindow));
    // Heroes with the Learning specialty and without; artifacts by class (+0x0c: 2 treasure, 4 minor, 8 major, 16
    // relic), not combinations, not the Grail, the spellbook or the war machines.
    std::vector<int> learners, others;
    for (int id = 0; id < h3::game::kHeroCount; ++id) {
        const h3::game::HeroSpecialty& sp = (*s.port.heroTables.specialties)[size_t(id)];
        (sp.type == 0 && sp.bonusId == 1 ? learners : others).push_back(id);
    }
    std::array<std::vector<int32_t>, 4> byClass;
    for (int32_t a = 7; a < 129; ++a) {
        const int32_t cls = (*s.port.heroTables.artifacts)[size_t(a)].artClass;
        const int k = cls == 2 ? 0 : cls == 4 ? 1 : cls == 8 ? 2 : cls == 16 ? 3 : -1;
        if (k >= 0) byClass[size_t(k)].push_back(a);
    }
    if (learners.empty()) test::Fail(__FILE__, __LINE__, "no hero with the Learning specialty");
    for (const auto& v : byClass)
        if (v.empty()) test::Fail(__FILE__, __LINE__, "an artifact class without artifacts");
    if (learners.empty() || byClass[0].empty() || byClass[1].empty() || byClass[2].empty() || byClass[3].empty()) return;
    constexpr int kGrid = 6 * 4 * 2 * 5 * 4 * 4;
    const int step = test::Full() ? 2 : 12;
    static const int kLevels[4] = {1, 5, 12, 25};
    static const int32_t kStackCounts[4] = {1, 2, 30, 5000};
    std::mt19937 r(0x56a9e6);
    int bad = 0, cases = 0, refused = 0, given = 0, lastOne = 0, lastOneGiven = 0;
    std::array<int, 6> byScript{};
    for (int i = 0; i * step < kGrid && bad < 8; ++i) {
        const int c = GoldenCell(i, kGrid);
        const int script = c % 6, learning = c / 6 % 4, levelKind = c / 48 % 5, levelIndex = c / 240 % 4,
                  variant = c / 960 % 4;
        const bool specialty = c / 24 % 2 != 0;
        h3::map::NewMapGame& g = s.game;
        g.mapKind = 2;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        const int local = int(r() % 8);
        const std::vector<int>& pool = specialty ? learners : others;
        const int hero = pool[r() % pool.size()];
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        h3::game::HeroState h;
        h.id = hero;
        h.owner = int8_t(local);
        const bool creatures = script >= 3;
        // Classes 2t and 2t + 1 belong to town t.
        h.heroClass = creatures ? int32_t(6 + r() % 4) : int32_t(r() % 6);
        std::strncpy(h.name, s.port.db.heroes[size_t(hero)].name.c_str(), sizeof h.name - 1);
        h.level = int16_t(kLevels[levelIndex]);
        const std::optional<int32_t> base = h3::game::ExperienceForLevel(h.level, s.port.levelConstants);
        const std::optional<int32_t> next = h3::game::ExperienceForLevel(h.level + 1, s.port.levelConstants);
        if (!base || !next) {
            test::Fail(__FILE__, __LINE__, "the experience table");
            return;
        }
        h.experience = levelKind == 0   ? Between(r, *base, *next - 1)
                       : levelKind == 1 ? *base
                       : levelKind == 2 ? *next - 1
                       : levelKind == 3 ? *next - 2
                                        : 0x7fffffff - Between(r, 0, 5000);
        if (levelKind == 4) h.level = int16_t(Between(r, 70, 88));
        if (learning > 0) {
            h.secSkill[21] = int8_t(learning);  // Learning
            h.secSkillPosition[21] = 1;
            h.secSkillCount = 1;
        }
        // The army: several stacks, or (the last-stack script) one stack of the variant's count.
        const int32_t stackCount = kStackCounts[variant];
        for (int k = 0; k < 7; ++k) {
            h.armyTypes[k] = script == 5 && k > 0 ? -1 : scrstand::RealCreature(s.port, int(r() % h3::game::kCreatureCount));
            h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : (k == 0 ? stackCount : Between(r, 1, 50));
        }
        // The artifacts: worn ones and backpack ones of the variant's class.
        const std::vector<int32_t>& arts = byClass[size_t(variant)];
        for (int k = 0; k < 4; ++k)
            h3::game::EquipArtifact(h, {arts[r() % arts.size()], -1}, -1, s.port.heroTables, hw);
        for (int k = 0, n = Between(r, 1, 6); k < n; ++k) h3::game::AddToBackpack(h, {arts[r() % arts.size()], -1});
        g.heroes[size_t(hero)] = h;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, local);
        s.host.magicTerrain = -1;
        s.SyncGame();
        s.Reset(uint32_t(r()));
        s.world.refused = false;
        const int x0 = (800 - 600) / 2, y0 = (600 - 593) / 2;
        auto click = [&](const Rect& t) {
            s.Post(At(x0, y0, t, t.w / 2, t.h / 2, kMsgMouseMove));
            s.Post(At(x0, y0, t, t.w / 2, t.h / 2, kMsgLeftDown));
            s.Post(At(x0, y0, t, t.w / 2, t.h / 2, kMsgLeftUp));
        };
        const Rect altarFirst{kAltarRows[0][0], kAltarRows[0][1], 44, 44}, backpackFirst{43, 352, 44, 44},
            emptyOrMax{146, 520, 64, 32}, all{392, 520, 64, 32}, sacrifice{269, 520, 64, 32}, ok{515, 520, 64, 30};
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        int wornSlot = -1;
        for (int k = 0; k < 19 && wornSlot < 0; ++k)
            if (k != 13 && k != 14 && k != 15 && k != 16 && h.bodyArtifacts[k].id >= 7) wornSlot = k;
        const int stackSlot = script == 5 ? 0 : int(r() % 7);
        const Rect stack{45 + 83 * (stackSlot % 3), 109 + 98 * (stackSlot / 3), 58, 64};
        const Rect stackSix{128, 305, 58, 64};
        switch (script) {
        case 0: click(all); break;
        case 1: click(backpackFirst); click(altarFirst); break;
        case 2:
            if (wornSlot >= 0) {
                click({kAltarSlots[wornSlot][0], kAltarSlots[wornSlot][1], 44, 44});
                click(altarFirst);
            }
            break;
        case 3: click(all); break;
        default: click(stackSlot == 6 ? stackSix : stack); click(emptyOrMax); break;
        }
        click(sacrifice);
        click(ok);
        for (int k = 0; k < 12; ++k) s.Answer(0x7801);
        s.escapeWhenDone = true;
        s.escapeKey = 28;
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        s.host.calls.clear();
        RunSacrifice(s.world, hero, local, [&](int id, int amount) {
            char buf[96];
            std::snprintf(buf, sizeof buf, "giveExperience %d %d 1 1", g.heroes[size_t(id)].id, amount);
            s.host.calls.push_back(buf);
            return true;
        });
        uistand::g_clock = clock0;
        std::vector<uint8_t> window(0x300, 0);
        if (!Guarded([&] {
                void* w = window.data();
                ref::CallThis<void*>(kSacrificeCtor, w, static_cast<void*>(s.RefHero(hero)), local);
                ref::CallThis<void>(kCenterWindow, w, -1, -1);
                ref::CallThis<void>(kSacrificeModal, w, 0);
                ref::CallThis<void*>(kSacrificeDelete, w, 0);
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        s.escapeKey = kKeyEscape;
        int gave = 0;
        for (const std::string& call : s.host.calls) gave += call.rfind("giveExperience", 0) == 0;
        std::string d = s.Compare();
        if (d.empty()) d = s.CompareHeroes();
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        ++byScript[size_t(script)];
        given += gave;
        if (script == 5 && stackCount == 1) {
            ++lastOne;
            lastOneGiven += gave;
        }
        // Debugging (H3_BLIT_SHOTS + H3_PROBE_OUT): the screens at the first blit that differs, the differing pixels'
        // box.
        if (!d.empty() && bad == 0 && std::getenv("H3_PROBE_OUT") && d.find(" #") != std::string::npos) {
            const size_t k = size_t(std::atoi(d.c_str() + d.find(" #") + 2));
            if (k < s.st.refShots.size() && k < s.st.myShots.size()) {
                const std::vector<uint16_t>& a = s.st.refShots[k];
                const std::vector<uint16_t>& b = s.st.myShots[k];
                int n = 0, l = 800, t = 600, rr = -1, bb = -1;
                for (size_t px = 0; px < a.size() && px < b.size(); ++px)
                    if (a[px] != b[px]) {
                        ++n;
                        const int x = int(px % 800), y = int(px / 800);
                        l = std::min(l, x), t = std::min(t, y), rr = std::max(rr, x), bb = std::max(bb, y);
                    }
                std::printf("  case %d blit %zu: %d pixels differ in %d,%d..%d,%d\n", c, k, n, l, t, rr, bb);
                for (const auto& [name, v] : {std::pair<const char*, const std::vector<uint16_t>*>{"sac_ref.ppm", &a},
                                              {"sac_my.ppm", &b}})
                    if (FILE* f = std::fopen((std::string(std::getenv("H3_PROBE_OUT")) + "/" + name).c_str(), "wb")) {
                        std::fprintf(f, "P6 800 600 255\n");
                        for (uint16_t px : *v) {
                            const uint8_t rgb[3] = {uint8_t((px >> 11) << 3), uint8_t(((px >> 5) & 63) << 2),
                                                    uint8_t((px & 31) << 3)};
                            std::fwrite(rgb, 1, 3, f);
                        }
                        std::fclose(f);
                    }
            }
        }
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " (script " + std::to_string(script) +
                                               ", Learning " + std::to_string(learning) +
                                               (specialty ? " specialty" : "") + ", experience " +
                                               std::to_string(levelKind) + ", level " + std::to_string(h.level) +
                                               ", variant " + std::to_string(variant) + "): " + d);
    }
    std::printf("  %d windows of %d (%d not reproduced), by script %d/%d/%d/%d/%d/%d, %d sacrifices; %d last stacks of "
                "one creature (%d sacrificed)\n",
                cases, (kGrid + step - 1) / step, refused, byScript[0], byScript[1], byScript[2], byScript[3],
                byScript[4], byScript[5], given, lastOne, lastOneGiven);
    CHECK(given > 0);
    CHECK_EQ(lastOneGiven, 0);
    CHECK_EQ(bad, 0);
}

// UI round 16: a hacked army's creature type -2 on the altar of a creature-mode hero (a class of the towns 3..5).
// akCreatureTypeTraits[-2] is the exe's static .data before the table (its AI value 0: the offering is worth nothing;
// the portraits' frame 0): the window's offerings (updateCreatureOffering's getArmyName "" arm, GOG 0x563069), the
// slot selected by a left click (creatureClick's, 0x5650f4), more clicks, right clicks and the slider on it (the stand
// records the creature window). The image's memory under the rows -8..-1 is checked equal to the exe file's bytes
// ours reads there (game::LoadCreatureWindowBelow).
TEST(Diff_Uitest16_AltarTypeMinus2) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_screens = &s;
    if (!s.world.heroTables->creatureWindowBelow) SKIP("no creature rows below the table");
    {
        const uint8_t* img = &uistand::At<uint8_t>(ref::Addr{0x6703b8, 0x66f3d8}) -
                             size_t(h3::game::kCreatureWindowBelowRows) * size_t(h3::game::kCreatureRecordSize);
        const std::vector<uint8_t>& below = *s.world.heroTables->creatureWindowBelow;
        CHECK(std::memcmp(img, below.data(), below.size()) == 0);
    }
    GiveExperiencePatch giveExperience;
    CallSitePatch noCenter(kCreatureClickCenter, reinterpret_cast<const void*>(&NoCenterWindow));
    std::mt19937 r(0x16a17a);
    int bad = 0, cases = 0, refused = 0;
    std::vector<int> classes;
    for (size_t k = 0; k < s.port.db.heroClasses.size(); ++k)
        if (s.port.db.heroClasses[k].town >= 3 && s.port.db.heroClasses[k].town <= 5) classes.push_back(int(k));
    const int n = 24;
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.mapKind = 2;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        const int local = int(r() % 8);
        const int hero = int(r() % h3::game::kHeroCount);
        h3::game::HeroState h;
        h.id = hero;
        h.owner = int8_t(local);
        h.heroClass = int32_t(classes[r() % classes.size()]);
        std::strncpy(h.name, s.port.db.heroes[size_t(hero)].name.c_str(), sizeof h.name - 1);
        h.level = int16_t(Between(r, 1, 20));
        const std::optional<int32_t> base = h3::game::ExperienceForLevel(h.level, s.port.levelConstants);
        h.experience = base ? *base : 0;
        for (int k = 0; k < 7; ++k) {
            h.armyTypes[k] = r() % 3 == 0 ? -1 : scrstand::RealCreature(s.port, int(r() % h3::game::kCreatureCount));
            h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : Between(r, 1, 30);
        }
        const int odd = int(r() % 7);  // the -2 stack's slot
        h.armyTypes[odd] = -2;
        h.armyCounts[odd] = Between(r, 1, 50);
        if (c % 4 == 0)  // the -2 stack alone
            for (int k = 0; k < 7; ++k)
                if (k != odd) h.armyTypes[k] = -1, h.armyCounts[k] = 0;
        g.heroes[size_t(hero)] = h;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, local);
        s.host.magicTerrain = -1;
        s.SyncGame();
        s.Reset(uint32_t(r()));
        s.world.refused = false;
        const int x0 = (800 - 600) / 2, y0 = (600 - 593) / 2;
        const Rect slot = odd < 6 ? Rect{45 + 83 * (odd % 3), 109 + 98 * (odd / 3), 58, 64} : Rect{128, 305, 58, 64};
        const Rect offer = odd < 6 ? Rect{334 + 83 * (odd % 3), 109 + 98 * (odd / 3), 58, 64} : Rect{417, 305, 58, 64};
        const std::vector<Rect> targets = {slot, slot, offer, {149, 421, 58, 64}, {395, 421, 58, 64}, {230, 479, 138, 16},
                                           {269, 520, 64, 32}, {392, 520, 64, 32}};
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        // The first input: a left click on the -2 stack (the selection); then random clicks over its places.
        s.Post(At(x0, y0, slot, 20, 20, kMsgMouseMove));
        s.Post(At(x0, y0, slot, 20, 20, kMsgLeftDown));
        s.Post(At(x0, y0, slot, 20, 20, kMsgLeftUp));
        for (int i = Between(r, 0, 8); i > 0; --i) {
            const Rect& t = targets[r() % targets.size()];
            const int px = Between(r, 0, t.w - 1), py = Between(r, 0, t.h - 1);
            s.Post(At(x0, y0, t, px, py, kMsgMouseMove));
            const bool right = r() % 3 == 0;
            s.Post(At(x0, y0, t, px, py, right ? kMsgRightDown : kMsgLeftDown));
            s.Post(At(x0, y0, t, px, py, right ? kMsgRightUp : kMsgLeftUp));
        }
        for (int k = 0; k < 12; ++k) s.Answer(0x7801);
        s.escapeWhenDone = true;
        s.escapeKey = 28;
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        RunSacrifice(s.world, hero, local, [&](int id, int amount) {
            char buf[96];
            std::snprintf(buf, sizeof buf, "giveExperience %d %d 1 1", g.heroes[size_t(id)].id, amount);
            s.host.calls.push_back(buf);
            return true;
        });
        uistand::g_clock = clock0;
        std::vector<uint8_t> window(0x300, 0);
        if (!Guarded([&] {
                void* w = window.data();
                ref::CallThis<void*>(kSacrificeCtor, w, static_cast<void*>(s.RefHero(hero)), local);
                ref::CallThis<void>(kCenterWindow, w, -1, -1);
                ref::CallThis<void>(kSacrificeModal, w, 0);
                ref::CallThis<void*>(kSacrificeDelete, w, 0);
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        s.escapeKey = kKeyEscape;
        std::string d = s.Compare();
        if (d.empty()) d = s.CompareHeroes();
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d windows (%d not reproduced)\n", cases, refused);
    CHECK_EQ(refused, 0);
    CHECK_EQ(bad, 0);
}

// type_sacrifice_window::exitDialog 0x565430's return of the held artifact when its source slot is taken again (the
// altar's artifact taken back after another artifact was put on its old slot, then the turn timer): equipArtifact into
// the source fails, then equip(-1) into another slot of its kind, else the backpack, else (a full backpack) the
// artifact is lost. Direct cases (net-leftovers): the image's window built, its held artifact (+0x64 id, +0x68 extra,
// +0x6c source) set, exitDialog called; ours: SacrificeWindow with `holding` set, ExitDialog. The heroes compared.
TEST(Diff_MapSacrificeExitReturn) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    g_screens = &s;
    GiveExperiencePatch giveExperience;
    std::mt19937 r(31337);
    int bad = 0, cases = 0, other = 0, packed = 0, lost = 0;
    const auto& arts = s.port.db.artifacts;
    for (int c = 0; c < 120 && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.mapKind = 2;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        const int local = int(r() % 8);
        const int hero = int(r() % h3::game::kHeroCount);
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        h3::game::HeroState h;
        h.id = hero;
        h.owner = int8_t(local);
        h.heroClass = 0;  // a knight: the artifact mode
        std::strncpy(h.name, s.port.db.heroes[size_t(hero)].name.c_str(), sizeof h.name - 1);
        h.armyTypes[0] = 0, h.armyCounts[0] = 1;
        // A: the held artifact; B: artifacts of the same position on its slots.
        int32_t a = -1;
        while (a < 0) {
            const int32_t id = int32_t(7 + r() % 122);
            if (id < int32_t(arts.size()) && arts[size_t(id)].comboIndex < 0 && !arts[size_t(id)].disabled) a = id;
        }
        std::vector<int32_t> same;
        for (int32_t id = 7; id < 129 && id < int32_t(arts.size()); ++id)
            if (id != a && arts[size_t(id)].position == arts[size_t(a)].position && arts[size_t(id)].comboIndex < 0)
                same.push_back(id);
        if (same.empty()) continue;
        // The first B goes to A's source; then, by the case, the other slots of the kind filled or not, the backpack
        // full or not.
        int source = -1;
        const int variant = int(r() % 3);  // 0: another slot left free, 1: all taken, 2: all taken, a full backpack
        for (int k = 0; k < 8; ++k) {
            h3::game::HeroArtifact b{same[r() % same.size()], -1};
            int before[19];
            for (int i = 0; i < 19; ++i) before[i] = h.bodyArtifacts[i].id;
            if (!h3::game::EquipArtifact(h, b, -1, s.port.heroTables, hw)) break;
            for (int i = 0; i < 19; ++i)
                if (before[i] != h.bodyArtifacts[i].id && source < 0) source = i;
            if (variant == 0) break;
        }
        if (source < 0) continue;
        if (variant == 2)
            for (int k = 0; k < 64; ++k) h3::game::AddToBackpack(h, h3::game::HeroArtifact{int32_t(7 + r() % 60), -1});
        g.heroes[size_t(hero)] = h;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        s.world.refused = false;

        // uitest12, a stream of its own: the return also through the OK button's exitClick (GOG 0x564a80) and the
        // "sacrifice creatures" button's sacrificeCreatures (0x564910) - both empty the altar first (the offerings'
        // and the held artifact's equipArtifact / addToBackpack / equipArtifact(-1) chain) -, the artifact held or put
        // on the altar's first place.
        static std::mt19937 via(0xe817c);
        const int how = int(via() % 3);  // 0 exitDialog, 1 exitClick, 2 sacrificeCreatures
        const bool offered = how != 0 && via() % 2 == 0;
        {  // Ours.
            SacrificeWindow mine(s.world, hero, local, [](int, int) { return true; });
            ArtifactOffering& o = offered ? mine.offerings[0] : mine.holding;
            o.id = a;
            o.extra = -1;
            o.source = source;
            Message m;
            m.window = &mine;
            m.codeX = kEvDeselect;
            if (how == 0) mine.ExitDialog(m);
            else if (how == 1) SacrificeExitClick(m);
            else SacrificeCreaturesClick(m);
        }
        std::vector<uint8_t> window(0x300, 0);
        if (!Guarded([&] {
                void* w = window.data();
                ref::CallThis<void*>(kSacrificeCtor, w, static_cast<void*>(s.RefHero(hero)), local);
                const int32_t held[3] = {a, -1, source};
                uint8_t* at = offered ? reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(window.data() + 0xc0)))
                                      : window.data() + 0x64;
                std::memcpy(at, held, sizeof held);
                uint8_t msg[0x20] = {};
                if (how == 0) {
                    ref::CallThis<int>(uistand::GogAddr(0x565430), w, static_cast<void*>(msg));
                } else {
                    const int32_t deselect = 13;
                    std::memcpy(msg + 4, &deselect, 4);
                    const uint32_t self = uint32_t(uintptr_t(w));
                    std::memcpy(msg + 0x1c, &self, 4);
                    ref::CallFast<int>(uistand::GogAddr(how == 1 ? 0x564a80u : 0x564910u), static_cast<void*>(msg), 0);
                }
                ref::CallThis<void*>(kSacrificeDelete, w, 0);
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        const h3::game::HeroState& after = g.heroes[size_t(hero)];
        bool worn = false;
        for (int i = 0; i < 19; ++i) worn = worn || (i != source && after.bodyArtifacts[i].id == a && h.bodyArtifacts[i].id != a);
        other += worn;
        packed += !worn && after.backpackCount > h.backpackCount;
        lost += !worn && after.backpackCount == h.backpackCount;
        std::string d = s.CompareHeroes();
        ++cases;
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d returns: %d to another slot, %d to the backpack, %d lost\n", cases, other, packed, lost);
    CHECK(other > 0 && packed > 0 && lost > 0);
    CHECK_EQ(bad, 0);
}
