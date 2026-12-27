// The adventure spells' windows (h3/ui/screens/map_pick.h) on the screens' stand.
// Diff_MapDimensionDoorWindow: TDimensionDoorWindow and TSkuttleBoatWindow of the image and ours over the same map
// (cells blocked or not, trigger cells, boats), the adventure manager's fields (the map widget's rectangle, the radar
// origin, the last hovered cell) and the animation timer; then the same input (moves over the map and off it, clicks,
// right clicks, Escape). The screens, the pointers, the map's redraws, the dialog's return and the last hovered cell
// are compared.
// Diff_MapTownGateWindow: TTownGateWindow (Town Portal's and the Castle Gate's) over random lists of towns (Inferno
// towns with and without the gate, visitors, names), the current player local or not; then clicks on the lines, the
// slider, OK and cancel. The screens, the update rectangles, the pointers, the dialog's return and the window's
// top / selected town are compared.
#include <windows.h>
#undef DialogBox

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/screen_stand.h"
#include "h3/ui/screens/map_pick.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;

namespace {

namespace mp {  // GOG addresses
constexpr uistand::GogAddr kDoorCtor = 0x4916f0, kDoorDtor = 0x491890, kBoatCtor = 0x491af0, kBoatDtor = 0x491c90;
constexpr uistand::GogAddr kGateCtor = 0x5c1ab0, kGateDtor = 0x5c2370, kGateAddTown = 0x5c2400, kGateModal = 0x5c2770;
constexpr uistand::GogAddr kAdvManager = 0x699268, kCompleteDraw = 0x40f870, kAdvUpdateScreen = 0x40f270;
constexpr uistand::GogAddr kTimers = 0x698998;
}  // namespace mp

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
void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
void Put16(uint8_t* p, int v) {
    const int16_t s = int16_t(v);
    std::memcpy(p, &s, 2);
}
int32_t Get32(const uint8_t* p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

void RecordRef(const std::string& c) {
    if (scrstand::Screens* s = scrstand::Current()) s->refCalls.push_back(c);
}
void __fastcall RecCompleteDraw(void*, void*, int a) { RecordRef("completeDraw " + std::to_string(a)); }
void __fastcall RecAdvUpdateScreen(void*, void*, int a, int b) {
    RecordRef("advUpdateScreen " + std::to_string(a) + " " + std::to_string(b));
}

// Our map cells into a buffer of the image's (NewmapCell, 0x26 bytes).
std::vector<uint8_t> ImageCells(const h3::map::MapBody& body) {
    std::vector<uint8_t> b(body.cells.size() * h3::map::kCellSize, 0);
    for (size_t i = 0; i < body.cells.size(); ++i) {
        uint8_t* e = b.data() + i * h3::map::kCellSize;
        const h3::map::MapCell& c = body.cells[i];
        Put32(e, c.setup);
        e[4] = c.terrain;
        std::memcpy(e + 0xc, &c.flags, 2);
        Put32(e + 0x1e, uint32_t(c.objectType));
        std::memcpy(e + 0x22, &c.objectSubtype, 2);
        std::memcpy(e + 0x24, &c.drawnObject, 2);
    }
    return b;
}

// A VC6 std::string of a town record (+0xc4): allocator, pointer, length, capacity; the byte before the text is the
// reference count.
void PutTownNames(scrstand::Screens& s, std::vector<std::vector<char>>& keep) {
    keep.clear();
    for (size_t i = 0; i < s.game.towns.size(); ++i) {
        const std::string& v = s.game.towns[i].name;
        if (v.empty()) {  // VC6's empty string: no buffer (c_str is the shared "")
            std::memset(s.RefTown(int(i)) + 0xc4, 0, 16);
            continue;
        }
        keep.emplace_back(v.size() + 2, '\0');
        std::memcpy(keep.back().data() + 1, v.data(), v.size());
        uint8_t* at = s.RefTown(int(i)) + 0xc4;
        std::memset(at, 0, 16);
        Put32(at + 4, uint32_t(uintptr_t(keep.back().data() + 1)));
        Put32(at + 8, uint32_t(v.size()));
        Put32(at + 12, uint32_t(v.size()));
    }
}

}  // namespace

TEST(Diff_MapDimensionDoorWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    std::vector<uint8_t> adv(0x400, 0), advWindow(0x100, 0), mapWidget(0x40, 0), fullMap(0x100, 0);
    const uint32_t savedAdv = uistand::At<uint32_t>(mp::kAdvManager);
    uistand::At<uint32_t>(mp::kAdvManager) = uint32_t(uintptr_t(adv.data()));
    Put32(adv.data() + 0x44, uint32_t(uintptr_t(advWindow.data())));
    Put32(advWindow.data() + 0x50, uint32_t(uintptr_t(mapWidget.data())));
    Put32(adv.data() + 0x5c, uint32_t(uintptr_t(fullMap.data())));
    uistand::BytePatch drawPatch(mp::kCompleteDraw, uistand::Jump(mp::kCompleteDraw, reinterpret_cast<const void*>(&RecCompleteDraw)));
    uistand::BytePatch updatePatch(mp::kAdvUpdateScreen,
                                   uistand::Jump(mp::kAdvUpdateScreen, reinterpret_cast<const void*>(&RecAdvUpdateScreen)));
    std::mt19937 r(8181);
    int bad = 0, cases = 0, refused = 0, picked = 0, draws = 0;
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.towns.clear();
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        const int size = Between(r, 18, 40);
        const bool under = r() % 3 == 0;
        g.map.scenario.mapWidth = g.map.scenario.mapHeight = size;
        h3::map::MapBody& body = g.map.map.body;
        body.size = size;
        body.underground = uint8_t(under);
        body.cells.assign(size_t(size * size * (under ? 2 : 1)), h3::map::MapCell());
        for (h3::map::MapCell& cell : body.cells) {
            cell.flags = uint16_t((r() % 3 == 0 ? 0x100 : 0) | (r() % 5 == 0 ? 0x1000 : 0) | (r() % 4 == 0 ? r() & 0xff : 0));
            cell.objectType = r() % 6 == 0 ? 8 : int32_t(r() % 3 == 0 ? r() % 232 : 0);
            cell.terrain = uint8_t(r() % 10);
        }
        body.tileVision.assign(body.cells.size() * 2, 0);
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        std::vector<uint8_t> cells = ImageCells(body);
        Put32(fullMap.data() + 0xd0, uint32_t(uintptr_t(cells.data())));
        Put32(fullMap.data() + 0xd4, uint32_t(size));

        MapPickWorld pick;
        pick.mapX = r() % 4 ? 8 : Between(r, 0, 40);
        pick.mapY = r() % 4 ? 8 : Between(r, 0, 40);
        pick.mapWidth = r() % 4 ? 608 : Between(r, 100, 700);
        pick.mapHeight = r() % 4 ? 544 : Between(r, 100, 560);
        Put16(mapWidget.data() + 0x18, pick.mapX);
        Put16(mapWidget.data() + 0x1a, pick.mapY);
        Put16(mapWidget.data() + 0x1c, pick.mapWidth);
        Put16(mapWidget.data() + 0x1e, pick.mapHeight);
        int32_t lastHoverX = Between(r, -1, 19), lastHoverY = Between(r, -1, 18);
        const int ox = Between(r, -10, size), oy = Between(r, -10, size), oz = under ? int(r() % 2) : 0;
        pick.radarOrigin = (uint32_t(ox) & 0x3ff) | (uint32_t(oy) & 0x3ff) << 16 | (uint32_t(oz) & 0xf) << 26;
        Put32(adv.data() + 0xe4, pick.radarOrigin);
        Put32(adv.data() + 0xec, uint32_t(lastHoverX));
        Put32(adv.data() + 0xf0, uint32_t(lastHoverY));
        pick.lastHoverX = &lastHoverX;
        pick.lastHoverY = &lastHoverY;
        pick.cellsWide = pick.cellsHigh = size;
        pick.body = &body;
        pick.completeDraw = [&s] {
            s.host.calls.push_back("completeDraw 0");
            s.host.calls.push_back("advUpdateScreen 0 0");
        };
        const MapPickWindow::Kind kind = r() % 3 == 0 ? MapPickWindow::kSkuttleBoat : MapPickWindow::kDimensionDoor;

        // The input: moves (mostly over the map), clicks, right clicks; the feeders' Escape ends a window still open.
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        for (int i = Between(r, 0, 20); i > 0; --i) {
            Message m;
            m.codeX = m.mouseX = r() % 5 == 0 ? Between(r, 0, 799) : Between(r, 0, 640);
            m.codeY = m.mouseY = r() % 5 == 0 ? Between(r, 0, 599) : Between(r, 0, 560);
            m.id = kMsgMouseMove;
            s.Post(m);
            const int what = int(r() % 8);
            if (what == 0) {
                m.id = kMsgLeftDown;
                s.Post(m);
                m.id = kMsgLeftUp;
                s.Post(m);
            } else if (what == 1 && r() % 3 == 0) {
                m.id = kMsgRightDown;
                m.qualifier = kModRight;
                s.Post(m);
                m.id = kMsgRightUp;
                s.Post(m);
            }
        }
        if (r() % 4 == 0) {  // the turn timer expires before the Escapes (CAdvPopup's handler: exitDialog)
            s.onHook = [&s](bool image, int32_t) { s.ExpireTurn(image); };
            s.PostHook(1);
        }
        s.escapeWhenDone = true;
        const uint32_t clock0 = uint32_t(r());
        // The animation's timer: past (every message redraws the map) or ahead.
        const uint32_t timer = r() % 3 == 0 ? clock0 - 10 : clock0 + 100000;
        uistand::g_clock = clock0;
        uistand::At<uint32_t>(mp::kTimers) = timer;
        std::vector<uint8_t> window(0x100, 0);
        int refCalls = 0;
        if (!Guarded([&] {
                void* w = window.data();
                ref::CallThis<void*>(kind == MapPickWindow::kDimensionDoor ? mp::kDoorCtor : mp::kBoatCtor, w);
                refCalls = s.RunRef(w, 400);
                ref::CallThis<void>(kind == MapPickWindow::kDimensionDoor ? mp::kDoorDtor : mp::kBoatDtor, w);
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        const int32_t refHoverX = Get32(adv.data() + 0xec), refHoverY = Get32(adv.data() + 0xf0);
        uistand::g_clock = clock0;
        s.st.ui.timers[0] = timer;
        s.world.refused = false;
        int myCalls = 0;
        {
            MapPickWindow w(s.world, pick, kind);
            myCalls = s.RunMine(w, 400);
        }
        ++cases;
        std::string d = s.Compare();
        if (d.empty() && refCalls != myCalls) d = "handler calls " + std::to_string(refCalls) + " vs " + std::to_string(myCalls);
        if (d.empty() && (refHoverX != lastHoverX || refHoverY != lastHoverY))
            d = "last hover " + std::to_string(refHoverX) + "," + std::to_string(refHoverY) + " vs " + std::to_string(lastHoverX) +
                "," + std::to_string(lastHoverY);
        if (s.Refused()) {
            ++refused;
            continue;
        }
        picked += s.st.wm->dialogReturn == 1;
        draws += int(s.host.calls.size());
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    Put32(adv.data() + 0x44, 0);
    uistand::At<uint32_t>(mp::kAdvManager) = savedAdv;
    std::printf("  %d windows (%d not reproduced), %d cells picked, %d redraw calls\n", cases, refused, picked, draws);
    CHECK(cases > 0);
    CHECK(picked > 0);
    CHECK_EQ(bad, 0);
}

TEST(Diff_MapTownGateWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    std::mt19937 r(9191);
    int bad = 0, cases = 0, refused = 0, chosen = 0;
    std::vector<std::vector<char>> names;
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        const int local = int(r() % 8);
        const int current = r() % 4 == 0 ? int(r() % 8) : local;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        if (current != local && r() % 2) g.players[size_t(current)].human = 1;
        const int count = r() % 8 == 0 ? 0 : Between(r, 1, r() % 3 == 0 ? 30 : 10);
        for (int k = 0; k < count; ++k) {
            h3::game::TownState t;
            t.type = uint8_t(r() % 3 == 0 ? 3 : r() % 9);
            t.number = uint8_t(k);
            if (r() % 2) t.builtIncluded |= h3::game::BuildingBit(22);
            t.visitingHero = r() % 4 == 0 ? int32_t(r() % 156) : -1;
            t.name = "Town " + std::to_string(r() % 1000);
            // uitest13 (a stream of its own): a sixth of the towns are unnamed (a map's town with an empty name):
            // updateTownLocator's c_str "" arm (GOG 0x5c2645).
            static std::mt19937 unnamed(0x7a3e);
            if (unnamed() % 6 == 0) t.name.clear();
            g.towns.push_back(t);
        }
        std::vector<int> list;
        for (int k = 0; k < count; ++k)
            if (r() % 4 != 0) list.push_back(k);
        const bool spell = r() % 2 != 0;
        s.SetPlayers(local, local, current);
        s.SyncGame();
        PutTownNames(s, names);
        s.Reset(uint32_t(r()));
        // The input: clicks on the lines, the slider and the buttons, moves; then Escape (the cancel button's key).
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        const int x0 = 247, y0 = 65;
        for (int i = Between(r, 0, 14); i > 0; --i) {
            Message m;
            const int what = int(r() % 10);
            int px, py;
            if (what < 6) {
                px = x0 + Between(r, 14, 275), py = y0 + 155 + 25 * Between(r, 0, 8) + Between(r, 0, 19);
            } else if (what < 8) {
                px = x0 + Between(r, 277, 292), py = y0 + Between(r, 120, 377);
            } else if (what == 8) {
                px = x0 + Between(r, 15, 78), py = y0 + Between(r, 402, 431);
            } else {
                px = Between(r, 0, 799), py = Between(r, 0, 599);
            }
            m.codeX = m.mouseX = px;
            m.codeY = m.mouseY = py;
            m.id = kMsgMouseMove;
            s.Post(m);
            m.id = kMsgLeftDown;
            s.Post(m);
            m.id = kMsgLeftUp;
            s.Post(m);
        }
        if (r() % 4 == 0) {  // the turn timer expires before the Escapes (CAdvPopup's handler: exitDialog)
            s.onHook = [&s](bool image, int32_t) { s.ExpireTurn(image); };
            s.PostHook(1);
        }
        s.escapeWhenDone = true;
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        std::vector<uint8_t> window(0x100, 0);
        int refReturn = 0, refTop = 0, refSelected = 0;
        if (!Guarded([&] {
                void* w = window.data();
                ref::CallThis<void*>(mp::kGateCtor, w, int(spell));
                for (int t : list) ref::CallThis<void>(mp::kGateAddTown, w, t);
                ref::CallThis<void>(mp::kGateModal, w);
                refReturn = uistand::At<int32_t>(uistand::GogAddr(0x699280)) ? Get32(reinterpret_cast<const uint8_t*>(uintptr_t(uistand::At<uint32_t>(uistand::GogAddr(0x699280)))) + 0x38) : 0;
                refTop = Get32(window.data() + 0x70);
                refSelected = Get32(window.data() + 0x74);
                ref::CallThis<void>(mp::kGateDtor, w);
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        uistand::g_clock = clock0;
        s.world.refused = false;
        int myReturn = 0, myTop = 0, mySelected = 0;
        {
            TownGateWindow w(s.world, spell);
            for (int t : list) w.AddTown(t);
            myReturn = w.Run();
            myTop = w.topTown;
            mySelected = w.selectedTown;
        }
        ++cases;
        std::string d = s.Compare();
        if (d.empty() && refReturn != myReturn) d = "return " + std::to_string(refReturn) + " vs " + std::to_string(myReturn);
        if (d.empty() && (refTop != myTop || refSelected != mySelected))
            d = "top/selected " + std::to_string(refTop) + "/" + std::to_string(refSelected) + " vs " + std::to_string(myTop) +
                "/" + std::to_string(mySelected);
        if (s.Refused()) {
            ++refused;
            continue;
        }
        chosen += myReturn >= 0;
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d town gates (%d not reproduced), %d towns chosen\n", cases, refused, chosen);
    CHECK(cases > 0);
    CHECK(chosen > 0);
    CHECK_EQ(bad, 0);
}
