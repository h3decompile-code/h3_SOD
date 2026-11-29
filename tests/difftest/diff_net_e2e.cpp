// The two-instance network game test (E2E_NetLobby): two of h3_game's Apps (src/app, headless) in one process, each on
// its own fiber, over the in-process network (H3_NET=local) and each in its own user folder. The controller drives
// both with input: the host goes main menu -> new game -> multiplayer -> TCP/IP -> host (the session's name), the
// guest main menu -> new game -> multiplayer -> TCP/IP -> search (an address) and joins the host's session; both are
// then in the network lobby (the host's sends the header transfer, the seats, the setup). The host begins a new map
// (a two-player test map, alone in the test's maps folder): the launch message, the begun game's header, the
// seats and the game itself go to the guest, which loads it; both wait for each other to be ready and the host plays
// the first turn while the guest watches. Each ends its turn: the game goes to the other machine and comes back a day
// later; both games are compared with each other at every hand-over. The image cannot be the second instance (one image per process): the network lobby's
// protocol is diff-tested against the image by Diff_LobbyNetworkHost / Client; this test runs the whole of h3_game's
// network wiring (the multiplayer window's session, NetSession, AppNetLobby, the lobby's pump) end to end.
// H3_NETE2E_SHOTS=<folder>: each step's screens of both instances as PPM files.
#include "app/win.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app/app.h"
#include "app/net.h"
#include "app/net_lobby.h"
#include "h3/combat/battle.h"
#include "difftest/e2e_menu_stand.h"
#include "difftest/ref_image.h"
#include "test.h"

namespace {

namespace fs = std::filesystem;
using e2emenu::Input;

struct Instance {
    std::string name;
    std::unique_ptr<app::App> app;
    LPVOID fiber = nullptr;
    std::deque<Input> pending;
    bool waiting = false, finished = false;
    std::string end;
    uint64_t emptyPolls = 0;
    std::vector<void*> globals;  // its values of the original's window globals (h3::ui::WindowGlobals)
};

LPVOID g_controller = nullptr;
uint32_t g_clock = 1000;
constexpr uint64_t kExhaust = 20000;  // empty polls outside an idle loop before the instance yields

void Poll(Instance& s, bool idle) {
    if (!idle) ++g_clock;
    auto deliver = [&] {
        while (!s.pending.empty()) {
            const Input e = s.pending.front();
            s.pending.pop_front();
            if (e.x >= 0) s.app->platform.SetMouse(e.x, e.y);
            s.app->platform.qualifiers = e.qualifiers;
            s.app->platform.Feed(e.msg, e.lParam);
        }
        s.emptyPolls = 0;
    };
    if (!s.pending.empty()) return deliver();
    if (s.app->input && s.app->input->head != s.app->input->tail) {
        s.emptyPolls = 0;
        return;
    }
    if (!idle && ++s.emptyPolls < kExhaust) return;
    s.waiting = true;
    SwitchToFiber(g_controller);
    s.waiting = false;
    s.emptyPolls = 0;
    if (!s.pending.empty()) deliver();
}

// H3_NETE2E_THROW=1: at every C++ throw the stack's words that point into this exe's code (the frames have no frame
// pointers: the candidates' return addresses, to be looked up in h3_difftest.map) go to stderr.
LONG CALLBACK ThrowTrace(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode == 0xE06D7363) {
        const uintptr_t base = uintptr_t(GetModuleHandleA(nullptr));
        MEMORY_BASIC_INFORMATION mi{};
        const uintptr_t* sp = reinterpret_cast<const uintptr_t*>(uintptr_t(e->ContextRecord->Esp));
        VirtualQuery(sp, &mi, sizeof mi);
        const uintptr_t* end = reinterpret_cast<const uintptr_t*>(uintptr_t(mi.BaseAddress) + mi.RegionSize);
        std::fprintf(stderr, "throw:");
        int n = 0;
        for (; sp < end && n < 60; ++sp)
            if (*sp >= base + 0x1000 && *sp < base + 0x1800000) std::fprintf(stderr, " %08x", unsigned(*sp)), ++n;
        std::fprintf(stderr, "\n");
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

int Fault(EXCEPTION_POINTERS* e, std::string* why) {
    char b[96];
    std::snprintf(b, sizeof b, "fault %08lx at %08lx (module offset %08x)", e->ExceptionRecord->ExceptionCode,
                  e->ContextRecord->Eip, unsigned(e->ContextRecord->Eip - uintptr_t(GetModuleHandleA(nullptr))));
    *why = b;
    return EXCEPTION_EXECUTE_HANDLER;
}
int RunCpp(Instance* s, std::string* why) {
    try {
        const int r = s->app->Run();
        *why = "Run returned " + std::to_string(r);
    } catch (const app::QuitRequested&) {
        *why = "quit";
    } catch (const std::exception& e) {
        *why = std::string("exception: ") + e.what();
    }
    return 0;
}
int RunGuarded(Instance* s, std::string* why) {
    __try {
        return RunCpp(s, why);
    } __except (Fault(GetExceptionInformation(), why)) {
        return -1;
    }
}
void CALLBACK InstanceFiber(void* p) {
    Instance* s = static_cast<Instance*>(p);
    std::string why;
    RunGuarded(s, &why);
    s->finished = true;
    s->end = why;
    for (;;) SwitchToFiber(g_controller);
}

void SavePpm(const std::string& path, const uint16_t* screen) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "P6 800 600 255\n");
    for (int i = 0; i < 800 * 600; ++i) {
        const uint16_t p = screen[i];
        const uint8_t rgb[3] = {uint8_t((p >> 11) << 3), uint8_t(((p >> 5) & 63) << 2), uint8_t((p & 31) << 3)};
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
}

std::unique_ptr<app::App> MakeApp(const std::string& userDir, const char* playerName, const std::string& mapsDir) {
    app::Options o;
    o.mapsDir = mapsDir;
    o.gameDir = test::OriginalDir();
    for (char& c : o.gameDir)
        if (c == '/') c = '\\';
    o.exePath = ref::ExePath();
    o.userDir = userDir;
    fs::create_directories(fs::path(userDir) / "games");
    fs::create_directories(fs::path(userDir) / "random_maps");
    fs::create_directories(fs::path(userDir) / "DATA");
    o.headless = true;
    auto a = std::make_unique<app::App>(o);
    a->data.gog = true;
    a->platform.clock = [] { return g_clock; };
    a->startupHost.clock = a->platform.clock;
    a->startupHost.fixedDesktop = true;
    a->colorCyclingEnabled = false;
    std::vector<uint8_t> name(playerName, playerName + std::strlen(playerName) + 1);
    a->startupHost.PresetValue("Network Default Name", 1 /* REG_SZ */, name);
    // readPrefs takes the registry's values only when "Music Volume" is there (else the defaults, "Player").
    const std::vector<uint8_t> five = {5, 0, 0, 0};
    a->startupHost.PresetValue("Music Volume", 4 /* REG_DWORD */, five);
    a->startupHost.PresetValue("Sound Volume", 4, five);
    // The combat's automatic options as the game's defaults have them (auto combat plays the creatures, the spells
    // and the war machines).
    const std::vector<uint8_t> one = {1, 0, 0, 0};
    for (const char* option : {"Combat Auto Creatures", "Combat Auto Spells", "Combat Catapult", "Combat Ballista",
                               "Combat First Aid Tent"})
        a->startupHost.PresetValue(option, 4, one);
    return a;
}

// Two games in one process and the controller's tools.
struct NetPair {
    Instance host, guest;
    std::string shots;
    int stepNo = 0;
    bool converted = false;
    std::vector<void**>& globals = h3::ui::WindowGlobals();

    NetPair(const fs::path& root, const std::string& mapsDir) {
        const char* shotsEnv = std::getenv("H3_NETE2E_SHOTS");
        shots = shotsEnv ? shotsEnv : "";
        host.name = "host";
        guest.name = "guest";
        host.app = MakeApp((root / "host").string(), "Hostname", mapsDir);
        guest.app = MakeApp((root / "guest").string(), "Guestname", mapsDir);
        for (Instance* s : {&host, &guest}) s->app->platform.feeder = [s] { Poll(*s, s->app->ui.idlePoll); };
        g_controller = ConvertThreadToFiber(nullptr);
        if (g_controller) converted = true;
        else g_controller = GetCurrentFiber();
        host.fiber = CreateFiberEx(256 * 1024, 32 * 1024 * 1024, FIBER_FLAG_FLOAT_SWITCH, &InstanceFiber, &host);
        guest.fiber = CreateFiberEx(256 * 1024, 32 * 1024 * 1024, FIBER_FLAG_FLOAT_SWITCH, &InstanceFiber, &guest);
        // The window globals are each game's own: swapped in before its fiber runs, kept when it yields.
        for (Instance* s : {&host, &guest}) s->globals.assign(globals.size(), nullptr);
    }
    // The instances' fibers are dropped mid-loop (their stacks' objects are not destroyed), then the Apps.
    ~NetPair() {
        for (Instance* s : {&host, &guest}) {
            if (s->finished) std::printf("  %s finished: %s\n", s->name.c_str(), s->end.c_str());
            for (const auto& stub : s->app->stubs)
                if (stub.first.rfind("net", 0) == 0) std::printf("  %s stub: %s x%d\n", s->name.c_str(), stub.first.c_str(), stub.second);
        }
        if (host.fiber) DeleteFiber(host.fiber);
        if (guest.fiber) DeleteFiber(guest.fiber);
        if (converted) ConvertFiberToThread();
        app::SetCurrentApp(nullptr);
        host.app.reset();
        guest.app.reset();
    }
    void Run(Instance& s) {
        if (s.finished) return;
        for (size_t i = 0; i < globals.size(); ++i) *globals[i] = s.globals[i];
        app::SetCurrentApp(s.app.get());
        SwitchToFiber(s.fiber);
        for (size_t i = 0; i < globals.size(); ++i) s.globals[i] = *globals[i];
    }
    // A call into a parked game from the controller (its window globals in place).
    void With(Instance& s, const std::function<void()>& call) {
        for (size_t i = 0; i < globals.size(); ++i) *globals[i] = s.globals[i];
        app::SetCurrentApp(s.app.get());
        call();
        for (size_t i = 0; i < globals.size(); ++i) s.globals[i] = *globals[i];
    }
    // Both instances get a few turns of their loops (the network messages are handled in the loops' pumps).
    void Settle(int rounds) {
        for (int i = 0; i < rounds; ++i) {
            g_clock += 50;
            Run(host);
            Run(guest);
        }
    }
    void Step(Instance& s, const char* what, const std::vector<Input>& in) {
        g_clock += 500;
        s.pending.assign(in.begin(), in.end());
        Run(s);
        Settle(8);
        ++stepNo;
        std::printf("  step %d %s: %s%s\n", stepNo, s.name.c_str(), what, s.finished ? (" (finished: " + s.end + ")").c_str() : "");
        if (!shots.empty()) {
            SavePpm(shots + "/step" + std::to_string(stepNo) + "_host.ppm", host.app->platform.Pixels());
            SavePpm(shots + "/step" + std::to_string(stepNo) + "_guest.ppm", guest.app->platform.Pixels());
        }
    }
    bool Until(const char* what, const std::function<bool()>& done, int rounds) {
        int i = 0;
        for (; i < rounds && !done() && !host.finished && !guest.finished; ++i) Settle(1);
        std::printf("  %s: %s after %d rounds (host %s, guest %s)\n", what, done() ? "reached" : "NOT reached", i,
                    host.app->phase.c_str(), guest.app->phase.c_str());
        return done();
    }
    static bool Dialog(Instance& s) { return s.app->ui.dialogNestCount > 0; }
    bool Live() const { return !host.finished && !guest.finished; }

    // Main menu -> (new or load game) -> multiplayer -> TCP/IP; the host hosts, the guest searches and joins: both in
    // the network lobby.
    bool ToLobby(bool load) {
        Settle(4);  // both at the main menu
        for (Instance* s : {&host, &guest}) {
            if (load) Step(*s, "load game", e2emenu::Click(643, 165));
            else Step(*s, "new game", e2emenu::Click(643, 65));
            Step(*s, "multiplayer", e2emenu::Click(646, 181));
            Step(*s, "TCP/IP", e2emenu::Click(578, 271));
        }
        Step(host, "host", e2emenu::Click(578, 157));
        Step(host, "the session's name accepted", e2emenu::Click(342, 353));
        Step(guest, "search", e2emenu::Click(578, 271));
        Step(guest, "an address typed", e2emenu::Key(0x02));  // '1': the in-process network has one host
        Step(guest, "the address accepted", e2emenu::Click(342, 353));
        Settle(40);
        app::NetSession& hn = app::Net(*host.app);
        app::NetSession& gn = app::Net(*guest.app);
        std::printf("  host: remoteOn %d, lobby net %d, players %zu; guest: remoteOn %d, lobby net %d, players %zu\n",
                    int(hn.st.remoteOn), int(host.app->lobbyWorld.net != nullptr), hn.EnumPlayers().size(),
                    int(gn.st.remoteOn), int(guest.app->lobbyWorld.net != nullptr), gn.EnumPlayers().size());
        CHECK(Live());
        CHECK(hn.st.remoteOn != 0 && gn.st.remoteOn != 0);
        CHECK(host.app->lobbyWorld.net != nullptr && guest.app->lobbyWorld.net != nullptr);
        CHECK_EQ(int(hn.EnumPlayers().size()), 2);
        CHECK_EQ(int(gn.EnumPlayers().size()), 2);
        std::printf("  names: host '%s', guest '%s'\n", host.app->lobby.networkDefaultName.c_str(),
                    guest.app->lobby.networkDefaultName.c_str());
        CHECK(host.app->lobby.networkDefaultName == "Hostname");
        CHECK(guest.app->lobby.networkDefaultName == "Guestname");
        return Live() && hn.st.remoteOn && gn.st.remoteOn && hn.EnumPlayers().size() == 2;
    }

    // Both games' states: the calendar, the turn, every hero's place and army, every player's resources.
    bool SameGame(const char* when) {
        const h3::map::NewMapGame& a = host.app->state.game;
        const h3::map::NewMapGame& b = guest.app->state.game;
        std::string d;
        if (a.date.day != b.date.day || a.date.week != b.date.week || a.date.month != b.date.month) d = "the date";
        if (d.empty() && host.app->state.currentPlayer != guest.app->state.currentPlayer) d = "the current player";
        if (d.empty() && a.heroes.size() != b.heroes.size()) d = "the heroes' count";
        for (size_t i = 0; d.empty() && i < a.heroes.size(); ++i) {
            const h3::game::HeroState& x = a.heroes[i];
            const h3::game::HeroState& y = b.heroes[i];
            if (x.owner != y.owner || x.x != y.x || x.y != y.y || x.z != y.z || x.movement != y.movement ||
                x.experience != y.experience || std::memcmp(x.armyTypes, y.armyTypes, sizeof x.armyTypes) != 0 ||
                std::memcmp(x.armyCounts, y.armyCounts, sizeof x.armyCounts) != 0)
                d = "hero " + std::to_string(i);
        }
        for (size_t p = 0; d.empty() && p < 8; ++p)
            if (a.players[p].resources != b.players[p].resources || a.players[p].heroCount != b.players[p].heroCount ||
                a.isDead[p] != b.isDead[p])
                d = "player " + std::to_string(p);
        if (!d.empty()) test::Fail(__FILE__, __LINE__, std::string(when) + ": the two games differ in " + d);
        return d.empty();
    }

    int hostSeat = 0, guestSeat = -1;
    std::string Human(int seat) const { return "human " + std::to_string(seat); }
    std::string Remote(int seat) const { return "remote " + std::to_string(seat); }
    bool Plays(Instance& s, Instance& other, int seat) { return s.app->phase == Human(seat) && other.app->phase == Remote(seat); }

    // The host's Begin: the game goes to the guest; both wait for each other; the seat `first` has the turn.
    bool Begin(int first) {
        Step(host, "begin", e2emenu::Click(497, 555));
        auto firstPlays = [&] { return Plays(host, guest, first) || Plays(guest, host, first); };
        // (A map's start message: a time event's window, closed with Enter.)
        for (Instance* s : {&host, &guest}) {
            Until("the players ready", [&] { return firstPlays() || (s->app->phase == "start" && Dialog(*s)); }, 4000);
            for (int k = 0; k < 4 && !firstPlays() && s->app->phase == "start" && Dialog(*s); ++k) {
                Step(*s, "a start message closed", e2emenu::Key(0x1c));
                Until("after the message", [&] { return firstPlays() || Dialog(*s); }, 200);
            }
            if (firstPlays()) break;
        }
        const bool begun = Until("the game begun", firstPlays, 4000);
        CHECK(begun);
        hostSeat = host.app->lobby.localGamePos;
        guestSeat = guest.app->lobby.localGamePos;
        std::printf("  seats: host %d, guest %d\n", hostSeat, guestSeat);
        CHECK(hostSeat >= 0 && hostSeat < 8 && guestSeat >= 0 && guestSeat < 8 && hostSeat != guestSeat);
        if (!begun || hostSeat < 0 || hostSeat > 7 || guestSeat < 0 || guestSeat > 7 || hostSeat == guestSeat) return false;
        const size_t hs = size_t(hostSeat), gs = size_t(guestSeat);
        CHECK(host.app->world.playerIsLocal[hs] && !host.app->world.playerIsLocal[gs]);
        CHECK(!guest.app->world.playerIsLocal[hs] && guest.app->world.playerIsLocal[gs]);
        SameGame("after the start");
        std::printf("  players: '%s' and '%s' (host), '%s' and '%s' (guest)\n", host.app->state.game.players[hs].name.data(),
                    host.app->state.game.players[gs].name.data(), guest.app->state.game.players[hs].name.data(),
                    guest.app->state.game.players[gs].name.data());
        CHECK(std::string(host.app->state.game.players[hs].name.data()) == "Hostname");
        CHECK(std::string(host.app->state.game.players[gs].name.data()) == "Guestname");
        CHECK(std::string(guest.app->state.game.players[hs].name.data()) == "Hostname");
        CHECK(std::string(guest.app->state.game.players[gs].name.data()) == "Guestname");
        return true;
    }

    // A battle between the two players' heroes: the host's first hero is put next to the guest's (a test aid: the
    // spells' teleport) and attacks it. The battle's data goes to the guest's machine (CCombatInitMsg), both combat
    // screens run it - each machine plays its own side on auto combat and sends its actions (CCombatMainMsg) - and
    // both end with the same winner.
    bool Battle() {
        h3::map::NewMapGame& g = host.app->state.game;
        const size_t hs = size_t(hostSeat), gs = size_t(guestSeat);
        const int attacker = g.players[hs].heroCount > 0 ? g.players[hs].heroes[0] : -1;
        const int defender = g.players[gs].heroCount > 0 ? g.players[gs].heroes[0] : -1;
        if (attacker < 0 || defender < 0) {
            std::printf("  (no battle: a player without a hero)\n");
            return true;
        }
        const h3::game::HeroState& d = g.heroes[size_t(defender)];
        const int gx = d.x, gy = d.y, gz = d.z;
        int dx = 0, dy = 0;
        bool placed = false;
        static const int kSides[8][2] = {{-1, 0}, {1, 0}, {0, 1}, {0, -1}, {-1, 1}, {1, 1}, {-1, -1}, {1, -1}};
        for (const auto& side : kSides) {
            if (!host.app->testTeleport) break;
            With(host, [&] { placed = host.app->testTeleport(attacker, gx + side[0], gy + side[1], gz); });
            if (placed) {
                dx = side[0], dy = side[1];
                break;
            }
        }
        std::printf("  the host's hero %d next to the guest's hero %d at %d,%d,%d: %s (side %d,%d)\n", attacker, defender, gx, gy,
                    gz, placed ? "placed" : "NOT placed", dx, dy);
        CHECK(placed);
        if (!placed) return false;
        const int before = host.app->battlesFought, guestBefore = guest.app->battlesFought;
        // The hero stands at the view's tile (9, 8): the defender's tile is clicked (the route, then the walk).
        const int cx = 312 - 32 * dx, cy = 280 - 32 * dy;
        Step(host, "the route to the guest's hero", e2emenu::Click(cx, cy));
        if (!host.app->battle) Step(host, "the attack", e2emenu::Click(cx, cy));
        bool ok = Until("both combat screens", [&] { return host.app->battle && guest.app->battle; }, 2000);
        CHECK(ok);
        if (!ok) return false;
        // The placement phase (a side with Tactics): the machine in control ends it ("start the battle"), the other
        // gets CEndPlacementPhaseMsg.
        for (int k = 0; k < 4 && Live() && host.app->battle && host.app->battle->tacticsPhase; ++k) {
            Instance& placing = host.app->battle->thisNetHasControl ? host : guest;
            Step(placing, "the placement ended", e2emenu::Click(505, 578));
            Until("the placement's end on both machines",
                  [&] { return !host.app->battle || !guest.app->battle ||
                               (!host.app->battle->tacticsPhase && !guest.app->battle->tacticsPhase); }, 200);
        }
        CHECK(!host.app->battle || !host.app->battle->tacticsPhase);
        CHECK(!guest.app->battle || !guest.app->battle->tacticsPhase);
        // The battle by hand (two humans: no auto combat): the machine in control gives its stack's command - a few
        // rounds of "defend" from each side (CCombatMainMsg both ways), then the host retreats (its question
        // answered) and the battle ends on both machines; the results' windows are answered as they come.
        auto fought = [&] { return host.app->battlesFought > before && guest.app->battlesFought > guestBefore; };
        int commands = 0, hostCommands = 0, guestCommands = 0;
        bool retreated = false;
        for (int k = 0; k < 600 && !fought() && Live(); ++k) {
            Settle(4);
            for (Instance* s : {&host, &guest}) {
                const h3::combat::Battle* b = s->app->battle;
                if (b && !Dialog(*s) && b->thisNetHasControl && !b->tacticsPhase && b->nextAction == 0 && commands < 60 &&
                    !retreated) {
                    ++commands;
                    if (s == &host && hostCommands >= 3 && guestCommands >= 2) {
                        Step(*s, "retreat", e2emenu::Click(125, 578));
                        for (int q = 0; q < 2 && Dialog(*s) && s->app->battle; ++q)
                            Step(*s, "the retreat's question answered", e2emenu::Key(0x1c));
                        retreated = !s->app->battle || s->app->battle->nextAction != 0 || s->app->battlesFought > before;
                    } else {
                        ++(s == &host ? hostCommands : guestCommands);
                        Step(*s, "defend", e2emenu::Click(772, 578));
                    }
                }
                if (!s->app->battle && Dialog(*s)) Step(*s, "a battle's window answered", e2emenu::Key(0x1c));
            }
        }
        std::printf("  commands: %d by the host, %d by the guest, retreat %d\n", hostCommands, guestCommands, int(retreated));
        ok = fought();
        for (Instance* s : {&host, &guest})
            std::printf("  %s: battle %s, phase %s, dialogs %d, finished %d %s, fought %d\n", s->name.c_str(),
                        s->app->battle ? "on" : "off", s->app->phase.c_str(), s->app->ui.dialogNestCount, int(s->finished),
                        s->end.c_str(), s->app->battlesFought);
        for (Instance* s : {&host, &guest})
            if (const h3::combat::Battle* b = s->app->battle)
                std::printf("  %s's battle: stack %d/%d, side %d, control %d, auto %d, next action %d, placement %d, players %d %d, "
                            "human %d %d, local %d %d, network %d\n", s->name.c_str(), b->currentMonSide, b->currentMonIndex,
                            b->currentActiveSide, b->thisNetHasControl, int(b->autoCombat), b->nextAction, int(b->tacticsPhase),
                            b->playerIds[0], b->playerIds[1], b->notAi[0], b->notAi[1], b->localHuman[0], b->localHuman[1],
                            b->options.network);
        std::printf("  the battle: %s; winners %d (host) and %d (guest)\n", ok ? "fought on both machines" : "NOT finished",
                    host.app->lastBattleWinner, guest.app->lastBattleWinner);
        CHECK(ok);
        if (!ok) return false;
        CHECK_EQ(host.app->lastBattleWinner, guest.app->lastBattleWinner);
        // The windows after the battle (the results, a level-up, the wait for the winner's levels).
        for (int k = 0; k < 40 && Live(); ++k) {
            Settle(10);
            bool any = false;
            for (Instance* s : {&host, &guest})
                if (Dialog(*s)) any = true, Step(*s, "a window after the battle answered", e2emenu::Key(0x1c));
            if (!any && host.app->phase == Human(hostSeat) && guest.app->phase == Remote(hostSeat)) break;
        }
        ok = Until("back on the adventure map", [&] { return Plays(host, guest, hostSeat) && !Dialog(host) && !Dialog(guest); }, 400);
        CHECK(ok);
        return ok;
    }

    // `s` ends its turn; the game crosses to `other` (its "your turn" popup - popupPlayerTurnInfo comes back every
    // 15 s until answered), which then has the turn.
    bool EndTurn(Instance& s, Instance& other, int otherSeat) {
        for (int k = 0; k < 4 && Dialog(s); ++k) Step(s, "a message closed", e2emenu::Key(0x1c));
        Step(s, "end turn", e2emenu::Click(711, 372));
        for (int k = 0; k < 2 && Dialog(s); ++k) Step(s, "the end turn's question answered", e2emenu::Key(0x1c));
        Until("the turn's popup", [&] { return other.app->phase == "start" && Dialog(other); }, 4000);
        for (int k = 0; k < 3 && other.app->phase == "start" && Dialog(other); ++k) {
            Step(other, "the turn's popup answered", e2emenu::Key(0x1c));
            Until("after the popup", [&] { return other.app->phase != "start" || Dialog(other); }, 100);
        }
        const bool ok = Until("the next turn", [&] { return Plays(other, s, otherSeat) && !Dialog(other); }, 4000);
        CHECK(ok);
        if (!ok) return false;
        CHECK(other.app->adventureControl && !s.app->adventureControl);
        return SameGame("at the hand-over");
    }
};

}  // namespace

TEST(E2E_NetLobby) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    if (!fs::exists(fs::path(test::OriginalDir()) / "Data" / "H3bitmap.lod")) SKIP("no game data");
    SetEnvironmentVariableA("H3_NET", "local");
    if (std::getenv("H3_NETE2E_THROW")) AddVectoredExceptionHandler(1, &ThrowTrace);
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / ("h3_net_e2e_" + std::to_string(GetCurrentProcessId()));
    fs::remove_all(root, ec);
    // The maps folder of both games: one two-player test map.
    const fs::path mapSource = fs::path(test::OriginalDir()) / "Maps" / "RUS" / "A Warm and Familiar Place.h3m";
    const bool haveMap = fs::exists(mapSource, ec);
    fs::create_directories(root / "maps", ec);
    if (haveMap) fs::copy_file(mapSource, root / "maps" / mapSource.filename(), fs::copy_options::overwrite_existing, ec);
    const std::string mapsDir = haveMap ? (root / "maps").string() : std::string();
    bool saved = false;
    {
        // A new map: the lobby, the start, two days of turns.
        std::printf("  -- a new map --\n");
        NetPair n(root, mapsDir);
        CHECK(n.host.fiber && n.guest.fiber);
        if (n.ToLobby(false) && haveMap) {
            if (n.Begin(0)) {
                CHECK(n.host.app->adventureControl && !n.guest.app->adventureControl);
                for (int day = 1; day <= 2 && n.Live(); ++day) {
                    if (!n.EndTurn(n.host, n.guest, n.guestSeat)) break;
                    if (!n.EndTurn(n.guest, n.host, n.hostSeat)) break;
                    CHECK_EQ(int(n.host.app->state.game.date.day), day + 1);
                }
                // The host's game saved for the next part (game::saveGame, as the save window would).
                if (n.Live() && n.host.app->phase == n.Human(n.hostSeat))
                    n.With(n.host, [&] { saved = n.host.app->WriteSavedGame("NETGAME.GM2", false, false, true, false); });
                CHECK(saved);
            }
        } else if (n.Live()) {
            std::printf("  (the two-player map is not in the game folder: the lobby only)\n");
            n.Step(n.guest, "back", e2emenu::Click(622, 555));
            n.Step(n.host, "back", e2emenu::Click(622, 555));
        }
    }
    if (saved) {
        // The saved game over the network: the load window hosts (its rows go out whole, with the saved game's
        // header), the guest takes its seat, the host begins - the game is loaded and sent, the turns go on.
        std::printf("  -- the saved game --\n");
        NetPair n(root, mapsDir);
        if (n.ToLobby(true) && n.Begin(0)) {
            CHECK_EQ(int(n.host.app->state.game.date.day), 3);
            CHECK(n.host.app->adventureControl && !n.guest.app->adventureControl);
            if (n.EndTurn(n.host, n.guest, n.guestSeat) && n.EndTurn(n.guest, n.host, n.hostSeat)) {
                CHECK_EQ(int(n.host.app->state.game.date.day), 4);
                // The network battle, then the game handed on with its outcome.
                if (n.Battle() && n.EndTurn(n.host, n.guest, n.guestSeat)) n.EndTurn(n.guest, n.host, n.hostSeat);
            }
        }
    }
    fs::remove_all(root, ec);
}
