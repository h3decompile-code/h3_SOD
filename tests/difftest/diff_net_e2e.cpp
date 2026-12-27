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
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app/app.h"
#include "app/net.h"
#include "app/net_lobby.h"
#include "h3/adv/pathfinder.h"
#include "h3/combat/battle.h"
#include "h3/game/hero_state.h"
#include "h3/map/newmap.h"
#include "h3/map/player_record.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/options.h"
#include "h3/net/net_game.h"
#include "h3/ui/menu/lobby.h"
#include "h3/ui/menu/lobby_popups.h"
#include "h3/ui/screens/hero_meeting.h"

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
    // Its mods and options (the process holds one of each): Swap puts them in place and takes them back.
    h3::mod::ModStore mods;
    h3::mod::Options options;
    void Swap() {
        std::swap(mods, h3::mod::Mods());
        std::swap(options, h3::mod::Current());
    }
    std::vector<void*> globals;  // its values of the original's window globals (h3::ui::WindowGlobals)
    // A call the game makes on its own fiber at its next input poll (one that may wait for the other game: the
    // controller's With cannot run those).
    std::function<void()> inFiber;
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
    if (s.inFiber) {
        const std::function<void()> call = std::move(s.inFiber);
        s.inFiber = nullptr;
        call();
    }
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

// A fixed drive for getAvailableDiskSpace (GOG 0x50c7a0): 0x7ffff000 bytes free, so the menus' low-disk checks do
// not follow the machine's free space (the product wraps in 32 bits on a large drive).
int __stdcall FixedDiskFreeSpace(const char*, unsigned long* sectorsPerCluster, unsigned long* bytesPerSector,
                                 unsigned long* freeClusters, unsigned long* totalClusters) {
    *sectorsPerCluster = 8;
    *bytesPerSector = 512;
    *freeClusters = 0x7ffff;
    *totalClusters = 0xfffff;
    return 1;
}

// modIni: h3_mod.ini of this game ("" none: the original's rules).
std::unique_ptr<app::App> MakeApp(const std::string& userDir, const char* playerName, const std::string& mapsDir,
                                  const std::string& modIni) {
    app::Options o;
    o.headlessMods = !modIni.empty();
    if (o.headlessMods) {
        fs::create_directories(fs::path(userDir) / "H3SOD_Data");
        std::ofstream(fs::path(userDir) / "H3SOD_Data" / "h3_mod.ini") << modIni;
    }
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
    a->getDiskFreeSpace = &FixedDiskFreeSpace;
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
    bool ownMods = false;  // the games have mods of their own
    std::vector<void**>& globals = h3::ui::WindowGlobals();

    NetPair(const fs::path& root, const std::string& mapsDir, const std::string& hostIni = "", const std::string& guestIni = "") {
        const char* shotsEnv = std::getenv("H3_NETE2E_SHOTS");
        shots = shotsEnv ? shotsEnv : "";
        host.name = "host";
        guest.name = "guest";
        ownMods = !hostIni.empty() || !guestIni.empty();
        const auto make = [&](Instance& s, const char* player, const std::string& ini) {
            if (ownMods) s.Swap();
            s.app = MakeApp((root / s.name).string(), player, mapsDir, ini);
            if (ownMods) s.Swap();
        };
        make(host, "Hostname", hostIni);
        make(guest, "Guestname", guestIni);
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
            for (const auto& stub : s->app->stubs) {
                if (stub.first.rfind("net", 0) == 0) std::printf("  %s stub: %s x%d\n", s->name.c_str(), stub.first.c_str(), stub.second);
                // GF-NETSTUB-18: the host's teleports reach the guest's remote-turn world.
                CHECK(stub.first != "net: teleportTo");
            }
        }
        if (host.fiber) DeleteFiber(host.fiber);
        if (guest.fiber) DeleteFiber(guest.fiber);
        if (converted) ConvertFiberToThread();
        app::SetCurrentApp(nullptr);
        // The games' fibers never reach RunAdventure's teardown: its process-wide hooks still point into the dropped
        // Game (Diff_TownNullHeroIds crashed in map::RecordOf calling the guest's record source after this test).
        h3::map::SetPlayerRecordSource(nullptr);
        h3::map::SetPlayerRecordSink(nullptr);
        h3::ui::menu::SingleSelPopup::netPump = nullptr;
        // In reverse order of creation: each App's GameData holds a ScopedTownPastTables that restores the one before
        // it, so dropping the host first left the town tables' exe pointing at the freed host's image for every later
        // test (Diff_MapUniversityWindow crashed in HeroClassTailByte after this one).
        guest.app.reset();
        host.app.reset();
    }
    void Run(Instance& s) {
        if (s.finished) return;
        for (size_t i = 0; i < globals.size(); ++i) *globals[i] = s.globals[i];
        app::SetCurrentApp(s.app.get());
        if (ownMods) s.Swap();
        SwitchToFiber(s.fiber);
        if (ownMods) s.Swap();
        for (size_t i = 0; i < globals.size(); ++i) s.globals[i] = *globals[i];
    }
    // A call into a parked game from the controller (its window globals in place).
    void With(Instance& s, const std::function<void()>& call) {
        for (size_t i = 0; i < globals.size(); ++i) *globals[i] = s.globals[i];
        app::SetCurrentApp(s.app.get());
        if (ownMods) s.Swap();
        call();
        if (ownMods) s.Swap();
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
    // A message over the lobby or the menus: the uppermost window is a plain dialog.
    static bool Told(Instance& s) { return dynamic_cast<h3::ui::DialogBox*>(s.app->ui.wm->tailWindow) != nullptr; }
    static bool InLobby(Instance& s) {
        for (h3::ui::Window* w = s.app->ui.wm->headWindow; w; w = w->nextWindow)
            if (dynamic_cast<h3::ui::menu::LobbyWindow*>(w)) return true;
        return false;
    }
    bool Live() const { return !host.finished && !guest.finished; }

    // Main menu -> (new or load game) -> multiplayer -> TCP/IP; the host hosts, the guest searches and joins: both in
    // the network lobby.
    // joins false: a refusal is expected; nothing of the connection is checked here.
    bool ToLobby(bool load, bool joins = true) {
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
        if (!joins) return Live();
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
        // The week and month globals travel in RS_GAME_TRANSMIT_END (loadRemote keeps them across its loadGame).
        if (d.empty() && (a.weekType != b.weekType || a.weekCreature != b.weekCreature || a.monthType != b.monthType ||
                          a.monthCreature != b.monthCreature))
            d = "the week / month type (" + std::to_string(a.weekType) + "/" + std::to_string(a.weekCreature) + " " +
                std::to_string(a.monthType) + "/" + std::to_string(a.monthCreature) + " vs " + std::to_string(b.weekType) +
                "/" + std::to_string(b.weekCreature) + " " + std::to_string(b.monthType) + "/" +
                std::to_string(b.monthCreature) + ")";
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

    // The map as both machines hold it mid-turn: the mines' and dwellings' owners, the boats, each cell's object.
    bool SameMap(const char* when) {
        const auto& a = host.app->state.game.map.map;
        const auto& b = guest.app->state.game.map.map;
        std::string d;
        if (a.objects.mines.size() != b.objects.mines.size() || a.objects.dwellings.size() != b.objects.dwellings.size() ||
            a.objects.boats.size() != b.objects.boats.size() || a.body.cells.size() != b.body.cells.size())
            d = "the lists' sizes";
        for (size_t i = 0; d.empty() && i < a.objects.mines.size(); ++i)
            if (a.objects.mines[i].owner != b.objects.mines[i].owner) d = "mine " + std::to_string(i) + "'s owner";
        for (size_t i = 0; d.empty() && i < a.objects.dwellings.size(); ++i)
            if (a.objects.dwellings[i].owner != b.objects.dwellings[i].owner) d = "dwelling " + std::to_string(i) + "'s owner";
        for (size_t i = 0; d.empty() && i < a.objects.boats.size(); ++i) {
            const h3::map::Boat& x = a.objects.boats[i];
            const h3::map::Boat& y = b.objects.boats[i];
            if (x.active != y.active || x.x != y.x || x.y != y.y || x.z != y.z || x.owner != y.owner) d = "boat " + std::to_string(i);
        }
        // (Cells with a hero on either machine are left out: the mover's hero steps do not reach the waiting machine yet -
        // our app sends no CMCMoveHero / CMCTeleportHero, GF-NETSTUB-22 - and the test's teleport is the host's own.)
        constexpr uint8_t kHeroObject = 34;
        for (size_t i = 0; d.empty() && i < a.body.cells.size(); ++i) {
            if (a.body.cells[i].objectType == kHeroObject || b.body.cells[i].objectType == kHeroObject) continue;
            if (a.body.cells[i].objectType != b.body.cells[i].objectType || a.body.cells[i].setup != b.body.cells[i].setup)
                d = "cell " + std::to_string(i) + " (types " + std::to_string(a.body.cells[i].objectType) + " / " +
                    std::to_string(b.body.cells[i].objectType) + ")";
        }
        if (!d.empty()) test::Fail(__FILE__, __LINE__, std::string(when) + ": the two maps differ in " + d);
        return d.empty();
    }

    // GF-NETSTUB-8: the host's own steps mid-turn - its first hero walks onto a mine's entrance (flagged: CMCClaimMine)
    // and onto a resource (picked up: CMCEraseObject); the guest, still waiting (no hand-over: no save hides a gap),
    // is pumped and compared with the host: the mines' and dwellings' owners, the boats and every cell, with no
    // receiver stub in its log.
    bool HostWalksMidTurn() {
        if (!Plays(host, guest, hostSeat) || !host.app->testTeleport) return false;
        h3::map::NewMapGame& g = host.app->state.game;
        const size_t hs = size_t(hostSeat);
        const int walker = g.players[hs].heroCount > 0 ? g.players[hs].heroes[0] : -1;
        if (walker < 0) return false;
        const int32_t size = g.map.map.body.size;
        static const int kSides[8][2] = {{-1, 0}, {1, 0}, {0, 1}, {0, -1}, {-1, 1}, {1, 1}, {-1, -1}, {1, -1}};
        // The host's hero next to the target's entrance, then the two clicks (the route, the walk) and the boxes.
        auto walkOnto = [&](int tx, int ty, int tz, const char* what) {
            int dx = 0, dy = 0;
            bool placed = false;
            for (const auto& side : kSides) {
                With(host, [&] { placed = host.app->testTeleport(walker, tx + side[0], ty + side[1], tz); });
                if (placed) {
                    dx = side[0], dy = side[1];
                    break;
                }
            }
            std::printf("  the host's hero %d onto %s at %d,%d,%d: %s\n", walker, what, tx, ty, tz, placed ? "placed" : "NOT placed");
            if (!placed) return false;
            const int cx = 312 - 32 * dx, cy = 280 - 32 * dy;
            Step(host, "the route", e2emenu::Click(cx, cy));
            Step(host, "the walk", e2emenu::Click(cx, cy));
            for (int k = 0; k < 6 && Dialog(host); ++k) Step(host, "a box answered", e2emenu::Key(0x1c));
            return !host.app->battle;
        };
        // A mine the host does not own, unguarded, with its entrance on the surface's land.
        int mine = -1;
        for (size_t i = 0; i < g.map.map.objects.mines.size() && mine < 0; ++i) {
            const h3::map::Mine& m = g.map.map.objects.mines[i];
            bool guarded = false;
            for (int k = 0; k < 7; ++k) guarded = guarded || m.guards.types[k] != -1;
            if (m.owner != uint8_t(hostSeat) && m.x != 0xff && m.type < 7 && !guarded) mine = int(i);
        }
        int rx = -1, ry = -1, rz = -1;
        for (size_t i = 0; i < g.map.map.body.cells.size() && rx < 0; ++i) {
            const h3::map::MapCell& c = g.map.map.body.cells[i];
            if (c.objectType == 79 && (c.flags & 0x1000))
                rx = int(i % size_t(size)), ry = int(i / size_t(size) % size_t(size)), rz = int(i / size_t(size * size));
        }
        bool ok = true, walked = false;
        if (mine >= 0) {
            const h3::map::Mine& m = g.map.map.objects.mines[size_t(mine)];
            if (walkOnto(m.x, m.y, m.z, "a mine")) {
                walked = true;
                const bool r = Until("the guest's mine claimed by the host's walk",
                                     [&] { return guest.app->state.game.map.map.objects.mines[size_t(mine)].owner == uint8_t(hostSeat); }, 400);
                CHECK_EQ(int(g.map.map.objects.mines[size_t(mine)].owner), hostSeat);
                CHECK(r);
                ok = ok && r;
            }
        }
        if (rx >= 0 && walkOnto(rx, ry, rz, "a resource")) {
            walked = true;
            const size_t at = (size_t(rz) * size_t(size) + size_t(ry)) * size_t(size) + size_t(rx);
            const bool r = Until("the guest's resource picked up by the host's walk",
                                 [&] { return guest.app->state.game.map.map.body.cells[at].objectType != 79; }, 400);
            CHECK(g.map.map.body.cells[at].objectType != 79);
            CHECK(r);
            ok = ok && r;
        }
        std::printf("  the host's mid-turn walk: mine %d, resource at %d,%d,%d, walked %d\n", mine, rx, ry, rz, int(walked));
        CHECK(walked);
        Settle(20);
        CHECK(!guest.app->adventureControl);
        ok = SameMap("after the host's mid-turn walk") && ok;
        for (const auto& stub : guest.app->stubs) {
            static const char* const kGone[] = {"net: claimMine", "net: claimGenerator", "net: eraseObject", "net: createBoat"};
            for (const char* k : kGone) CHECK(stub.first != k);
            CHECK(stub.first.find("not reproduced") == std::string::npos);
        }
        return ok && walked;
    }

    // GF-NETSTUB-1: a map change during the host's turn - the host's session sends CMCClaimMine (sendMapChange with the
    // adventure control) for a mine the host does not own; the guest, in its remote turn, handles it through
    // CAdvMgrNetMsgHandler and processMapChangeNew (h3/net) into NetSession::ClaimMine and the remote-turn world: the
    // guest's mine changes owner, with the adventure control still off and no "net: claimMine" stub. (The host's own game
    // is the one the hand-over sends: the guest's change is replaced there, as in the original.)
    bool RemoteMineClaim() {
        if (!Plays(host, guest, hostSeat)) return false;
        h3::map::NewMapGame& gg = guest.app->state.game;
        int mine = -1;
        for (size_t i = 0; i < gg.map.map.objects.mines.size() && mine < 0; ++i)
            if (gg.map.map.objects.mines[i].owner != uint8_t(hostSeat) && gg.map.map.objects.mines[i].x != 0xff) mine = int(i);
        std::printf("  the remote claim: mine %d of %zu\n", mine, gg.map.map.objects.mines.size());
        CHECK(mine >= 0);
        if (mine < 0) return false;
        std::vector<uint8_t> m(0x1c, 0);
        const int32_t header[5] = {-1, 0, h3::net::kRsClaimMine, 0x1c, 0};
        std::memcpy(m.data(), header, sizeof header);
        const int32_t mineId = mine, owner = hostSeat;
        std::memcpy(m.data() + 0x14, &mineId, 4);
        std::memcpy(m.data() + 0x18, &owner, 4);
        With(host, [&] {
            app::NetSession& hn = app::Net(*host.app);
            hn.st.thisNetGotAdventureControl = host.app->adventureControl ? 1 : 0;
            h3::net::SendMapChange(hn.st, hn, reinterpret_cast<const h3::net::NetMsg*>(m.data()));
        });
        const bool ok = Until("the guest's mine claimed", [&] { return gg.map.map.objects.mines[size_t(mine)].owner == uint8_t(hostSeat); }, 200);
        CHECK(ok);
        CHECK(!guest.app->adventureControl);
        CHECK(guest.app->phase == Remote(hostSeat));
        for (const auto& stub : guest.app->stubs) CHECK(stub.first != "net: claimMine");
        return ok;
    }

    // The host's session sends a map change (sendMapChange with the host's adventure control).
    void HostSends(int32_t subType, int32_t a, int32_t b) {
        std::vector<uint8_t> m(0x1c, 0);
        const int32_t header[5] = {-1, 0, subType, 0x1c, 0};
        std::memcpy(m.data(), header, sizeof header);
        std::memcpy(m.data() + 0x14, &a, 4);
        std::memcpy(m.data() + 0x18, &b, 4);
        With(host, [&] {
            app::NetSession& hn = app::Net(*host.app);
            hn.st.thisNetGotAdventureControl = host.app->adventureControl ? 1 : 0;
            h3::net::SendMapChange(hn.st, hn, reinterpret_cast<const h3::net::NetMsg*>(m.data()));
        });
    }

    // A message from the host's session as sendMapChange would send it (with the host's adventure control).
    void HostSendsBytes(std::vector<uint8_t> m, int32_t subType) {
        const int32_t header[5] = {-1, 0, subType, int32_t(m.size()), 0};
        std::memcpy(m.data(), header, sizeof header);
        With(host, [&] {
            app::NetSession& hn = app::Net(*host.app);
            hn.st.thisNetGotAdventureControl = host.app->adventureControl ? 1 : 0;
            h3::net::SendMapChange(hn.st, hn, reinterpret_cast<const h3::net::NetMsg*>(m.data()));
        });
    }

    // GF-NETSTUB-2..5, -7, -19, -20: the other map changes of the host's turn reach the guest's remote-turn world:
    // a dwelling and a garrison flagged (claimGenerator / claimGarrison), a town taken (claimTown's isRemoteMove arm:
    // the owner only - the host player's town list stays), an object erased (eraseObj), a boat built (createBoat(x, y,
    // z, owner, 1, 1): type 1), a far corner revealed (RS_SET_VISIBILITY: setVisibility(..., 0)), a tavern hero placed
    // (onRecruitHero: place, owner, obscureCell) and hidden again (onHideHero: restoreCell). Each is drawn by
    // completeDraw (its popup gate: no popup here) and no stub line is logged.
    bool RemoteMapChanges() {
        if (!Plays(host, guest, hostSeat)) return false;
        h3::map::NewMapGame& gg = guest.app->state.game;
        auto& objects = gg.map.map.objects;
        const uint8_t hs = uint8_t(hostSeat);
        const int drawsBefore = guest.app->netMapDraws;
        bool ok = true;
        // claimGenerator / claimGarrison.
        int dwelling = -1, garrison = -1;
        for (size_t i = 0; i < objects.dwellings.size() && dwelling < 0; ++i)
            if (objects.dwellings[i].owner != hs && objects.dwellings[i].x != 0xff) dwelling = int(i);
        for (size_t i = 0; i < objects.garrisons.size() && garrison < 0; ++i)
            if (objects.garrisons[i].owner != hs) garrison = int(i);
        std::printf("  the remote changes: dwelling %d of %zu, garrison %d of %zu\n", dwelling, objects.dwellings.size(),
                    garrison, objects.garrisons.size());
        if (dwelling >= 0) {
            HostSends(h3::net::kRsClaimGenerator, dwelling, hostSeat);
            const bool r = Until("the guest's dwelling claimed", [&] { return objects.dwellings[size_t(dwelling)].owner == hs; }, 200);
            CHECK(r);
            ok = ok && r;
        }
        if (garrison >= 0) {
            HostSends(h3::net::kRsClaimGarrison, garrison, hostSeat);
            const bool r = Until("the guest's garrison claimed", [&] { return objects.garrisons[size_t(garrison)].owner == hs; }, 200);
            CHECK(r);
            ok = ok && r;
        }
        // claimTown(town, host, 1, 1): the owner only.
        int town = -1;
        for (size_t i = 0; i < gg.towns.size() && town < 0; ++i)  // a neutral town first
            if (gg.towns[i].owner == -1) town = int(i);
        for (size_t i = 0; i < gg.towns.size() && town < 0; ++i)
            if (gg.towns[i].owner != hostSeat) town = int(i);
        std::printf("  the remote town claim: town %d of %zu\n", town, gg.towns.size());
        if (town >= 0) {
            const int8_t townsBefore = gg.playerTowns[size_t(hostSeat)].count;
            HostSends(h3::net::kRsClaimTown, town, hostSeat);
            const bool r = Until("the guest's town claimed", [&] { return gg.towns[size_t(town)].owner == hostSeat; }, 200);
            CHECK(r);
            CHECK_EQ(int(gg.playerTowns[size_t(hostSeat)].count), int(townsBefore));
            ok = ok && r;
        }
        // eraseObj of a pickup (a resource, 79) at its entrance.
        const int32_t size = gg.map.map.body.size;
        int ex = -1, ey = -1, ez = -1;
        for (size_t i = 0; i < gg.map.map.body.cells.size() && ex < 0; ++i) {
            const h3::map::MapCell& c = gg.map.map.body.cells[i];
            if (c.objectType == 79 && (c.flags & 0x1000))
                ex = int(i % size_t(size)), ey = int(i / size_t(size) % size_t(size)), ez = int(i / size_t(size * size));
        }
        std::printf("  the remote erase: a resource at %d,%d,%d\n", ex, ey, ez);
        if (ex >= 0) {
            const h3::map::MapCell& c = gg.map.map.body.cells[(size_t(ez) * size_t(size) + size_t(ey)) * size_t(size) + size_t(ex)];
            HostSends(h3::net::kRsEraseObject, int32_t(h3::adv::MakePoint(ex, ey, ez)), 0);
            const bool r = Until("the guest's resource erased", [&] { return c.objectType != 79; }, 200);
            CHECK(r);
            ok = ok && r;
        }
        // createBoat on a free water cell.
        int bx = -1, by = -1;
        for (size_t i = 0; i < size_t(size) * size_t(size) && bx < 0; ++i) {
            const h3::map::MapCell& c = gg.map.map.body.cells[i];
            if (c.terrain == 8 && c.objectType == 0 && c.draws.empty()) bx = int(i % size_t(size)), by = int(i / size_t(size));
        }
        std::printf("  the remote boat: water at %d,%d\n", bx, by);
        if (bx >= 0) {
            HostSends(h3::net::kRsBuildBoat, int32_t(h3::adv::MakePoint(bx, by, 0)), hostSeat);
            auto built = [&] {
                for (const h3::map::Boat& b : objects.boats)
                    if (b.active && b.x == bx && b.y == by && b.z == 0 && b.owner == hs && b.subtype == 1) return true;
                return false;
            };
            const bool r = Until("the guest's boat built", built, 200);
            CHECK(r);
            ok = ok && r;
        }
        // RS_SET_VISIBILITY (transmitRemoteData to all, no control gate) on a corner the host's team does not see.
        auto vision = [&](int x, int y) {
            const size_t at = 2 * ((size_t(0) * size_t(size) + size_t(y)) * size_t(size) + size_t(x));
            return uint16_t(gg.map.map.body.tileVision[at] | gg.map.map.body.tileVision[at + 1] << 8);
        };
        const uint16_t bit = uint16_t(1u << hostSeat);
        int vx = -1, vy = -1;
        for (const auto& corner : {std::pair<int, int>{1, 1}, {size - 2, 1}, {1, size - 2}, {size - 2, size - 2}})
            if (vx < 0 && !(vision(corner.first, corner.second) & bit)) vx = corner.first, vy = corner.second;
        std::printf("  the remote visibility: %d,%d\n", vx, vy);
        if (vx >= 0) {
            std::vector<uint8_t> m(0x20, 0);
            const h3::net::NetMsg header(h3::net::kRsSetVisibility, 0x20);
            std::memcpy(m.data(), &header, sizeof header);
            const int32_t pt = int32_t(h3::adv::MakePoint(vx, vy, 0)), player = hostSeat, range = 1;
            std::memcpy(m.data() + 0x14, &pt, 4);
            std::memcpy(m.data() + 0x18, &player, 4);
            std::memcpy(m.data() + 0x1c, &range, 4);
            With(host, [&] { app::Net(*host.app).Transmit(reinterpret_cast<const h3::net::NetMsg*>(m.data()), 0x7f, false, true); });
            const bool r = Until("the guest's corner revealed", [&] { return (vision(vx, vy) & bit) != 0; }, 200);
            CHECK(r);
            ok = ok && r;
        }
        // onRecruitHero then onHideHero: a hero off the map put next to the host's first hero and hidden again.
        const auto& hp = gg.players[size_t(hostSeat)];
        int recruit = -1;
        for (size_t i = 0; i < gg.heroes.size() && recruit < 0; ++i)
            if (gg.heroes[i].owner == -1 && gg.heroes[i].z == -1) recruit = int(i);
        const int anchor = hp.heroCount > 0 ? hp.heroes[0] : -1;
        int rx = -1, ry = -1, rz = -1;
        if (anchor >= 0) {
            const h3::game::HeroState& a = gg.heroes[size_t(anchor)];
            for (int d = 1; d <= 4 && rx < 0; ++d)
                for (int dy = -d; dy <= d && rx < 0; ++dy)
                    for (int dx = -d; dx <= d && rx < 0; ++dx) {
                        const int x = a.x + dx, y = a.y + dy;
                        if (x < 0 || x >= size || y < 0 || y >= size) continue;
                        const h3::map::MapCell& c =
                            gg.map.map.body.cells[(size_t(a.z) * size_t(size) + size_t(y)) * size_t(size) + size_t(x)];
                        if (c.objectType == 0 && c.terrain != 8 && c.draws.empty()) rx = x, ry = y, rz = a.z;
                    }
        }
        std::printf("  the remote recruit: hero %d at %d,%d,%d\n", recruit, rx, ry, rz);
        if (recruit >= 0 && rx >= 0) {
            const h3::map::MapCell& c = gg.map.map.body.cells[(size_t(rz) * size_t(size) + size_t(ry)) * size_t(size) + size_t(rx)];
            std::vector<uint8_t> m(0x20, 0);
            const int32_t id = recruit, pt = int32_t(h3::adv::MakePoint(rx, ry, rz)), player = hostSeat;
            std::memcpy(m.data() + 0x14, &id, 4);
            std::memcpy(m.data() + 0x18, &pt, 4);
            std::memcpy(m.data() + 0x1c, &player, 4);
            HostSendsBytes(m, h3::net::kRsRecruitHero);
            const h3::game::HeroState& h = gg.heroes[size_t(recruit)];
            bool r = Until("the guest's recruit placed", [&] { return h.owner == hostSeat && c.objectType == 34; }, 200);
            CHECK(r);
            CHECK(h.x == rx && h.y == ry && h.z == rz && h.flags == 0 && h.unk47 == 2);
            CHECK_EQ(int64_t(c.setup), int64_t(recruit));
            std::vector<uint8_t> hide(0x18, 0);
            std::memcpy(hide.data() + 0x14, &id, 4);
            HostSendsBytes(hide, h3::net::kRsHideHero);
            r = r && Until("the guest's recruit hidden", [&] { return c.objectType == 0; }, 200);
            CHECK(r);
            ok = ok && r;
        }
        // OORR-Q7-19 / GF-NETSTUB-6: CMCClaimShipYard (onClaimShipYard -> game::claimShipyard) on a shipyard entrance:
        // first empty (the owner byte in the cell, the point appended to the new owner's list), then with a hero on it
        // (a tavern hero placed there by onRecruitHero, as the mover's step leaves it): the cell stays HERO with the
        // hero's id and the owner byte lands in the hero's saved under-data; the old owner's list loses the point.
        int sx = -1, sy = -1, sz = -1;
        for (size_t i = 0; i < gg.map.map.body.cells.size() && sx < 0; ++i) {
            const h3::map::MapCell& c = gg.map.map.body.cells[i];
            if (c.objectType == 87 && (c.flags & 0x1000) && int8_t(c.setup & 0xff) != hostSeat)
                sx = int(i % size_t(size)), sy = int(i / size_t(size) % size_t(size)), sz = int(i / size_t(size * size));
        }
        // The test map has no shipyard: a free land cell stands in for one's entrance on the guest (type 87, the
        // trigger bit, no owner), put back after the case.
        h3::map::MapCell* crafted = nullptr;
        h3::map::MapCell craftedBefore;
        for (size_t i = 0; i < gg.map.map.body.cells.size() && sx < 0; ++i) {
            h3::map::MapCell& c = gg.map.map.body.cells[i];
            if (c.objectType != 0 || c.terrain == 8 || !c.draws.empty() || i / size_t(size * size) != 0) continue;
            const int x = int(i % size_t(size)), y = int(i / size_t(size) % size_t(size));
            if (x < 2 || y < 2 || x >= size - 2 || y >= size - 2) continue;
            crafted = &c;
            craftedBefore = c;
            c.objectType = 87;
            c.flags = uint16_t(c.flags | 0x1000);
            c.setup = 0xff;
            sx = x, sy = y, sz = 0;
        }
        std::printf("  the remote shipyard: entrance %d,%d,%d%s\n", sx, sy, sz, crafted ? " (crafted)" : "");
        const std::vector<uint32_t> hostYards = gg.players[size_t(hostSeat)].shipyards;
        const std::vector<uint32_t> guestYards = gg.players[size_t(guestSeat)].shipyards;
        if (sx >= 0) {
            const h3::map::MapCell& c = gg.map.map.body.cells[(size_t(sz) * size_t(size) + size_t(sy)) * size_t(size) + size_t(sx)];
            const uint32_t point = h3::adv::MakePoint(sx, sy, sz);
            auto listed = [&](int player) {
                for (uint32_t q : gg.players[size_t(player)].shipyards)
                    if (((q ^ point) & 0x3c0f03ffu) == 0) return true;
                return false;
            };
            HostSends(h3::net::kRsClaimShipyard, int32_t(point), hostSeat);
            bool r = Until("the guest's shipyard claimed", [&] { return int8_t(c.setup & 0xff) == hostSeat; }, 200);
            CHECK(r);
            CHECK(listed(hostSeat));
            int onYard = -1;
            for (size_t i = 0; i < gg.heroes.size() && onYard < 0; ++i)
                if (gg.heroes[i].owner == -1 && gg.heroes[i].z == -1 && int(i) != recruit) onYard = int(i);
            std::printf("  the remote shipyard's hero: %d\n", onYard);
            if (r && onYard >= 0) {
                std::vector<uint8_t> m(0x20, 0);
                const int32_t id = onYard, pt = int32_t(point), player = hostSeat;
                std::memcpy(m.data() + 0x14, &id, 4);
                std::memcpy(m.data() + 0x18, &pt, 4);
                std::memcpy(m.data() + 0x1c, &player, 4);
                HostSendsBytes(m, h3::net::kRsRecruitHero);
                const h3::game::HeroState& h = gg.heroes[size_t(onYard)];
                r = Until("the guest's hero on the shipyard", [&] { return c.objectType == 34; }, 200);
                CHECK(r);
                if (r) {
                    HostSends(h3::net::kRsClaimShipyard, int32_t(point), guestSeat);
                    r = Until("the guest's shipyard under the hero claimed",
                              [&] { return int8_t(h.objectBelowSetup & 0xff) == guestSeat; }, 200);
                    CHECK(r);
                    CHECK_EQ(int(c.objectType), 34);
                    CHECK_EQ(int64_t(c.setup), int64_t(onYard));
                    CHECK(!listed(hostSeat));
                    CHECK(listed(guestSeat));
                    std::vector<uint8_t> hide(0x18, 0);
                    std::memcpy(hide.data() + 0x14, &id, 4);
                    HostSendsBytes(hide, h3::net::kRsHideHero);
                    r = r && Until("the guest's shipyard hero hidden", [&] { return c.objectType == 87; }, 200);
                    CHECK(r);
                    CHECK_EQ(int(int8_t(c.setup & 0xff)), guestSeat);
                }
            }
            ok = ok && r;
        }
        if (crafted) {
            *crafted = craftedBefore;
            gg.players[size_t(hostSeat)].shipyards = hostYards;
            gg.players[size_t(guestSeat)].shipyards = guestYards;
        }
        std::printf("  the guest's map drawn %d times by the changes (%d left under a popup)\n",
                    guest.app->netMapDraws - drawsBefore, guest.app->netMapDrawsBlocked);
        CHECK(guest.app->netMapDraws > drawsBefore);
        CHECK(!guest.app->adventureControl);
        CHECK(guest.app->phase == Remote(hostSeat));
        for (const auto& stub : guest.app->stubs) {
            static const char* const kGone[] = {"net: claimGenerator", "net: claimGarrison", "net: claimTown",
                                                "net: eraseObject", "net: createBoat", "net: setVisibility",
                                                "net: onRecruitHero", "net: obscureCell", "net: restoreCell",
                                                "net: claimShipyard"};
            for (const char* k : kGone) CHECK(stub.first != k);
            CHECK(stub.first.find("not reproduced") == std::string::npos);
        }
        return ok;
    }

    // GF-NETSTUB-15: CMCDeadHero during the host's turn (hero::deallocate(1, 0)'s map change: a hero lost, retreated or
    // dismissed). On the guest, onDeadHero's guard (hero::getLocation() == the point) first refuses a point one cell
    // off - nothing changes - then the right point deallocates the hero (deallocate(1, 1)): no owner, one hero fewer in
    // the host player's list, no "net: hero::deallocate" stub.
    bool RemoteDeadHero() {
        if (!Plays(host, guest, hostSeat)) return false;
        h3::map::NewMapGame& gg = guest.app->state.game;
        int hero = -1;
        for (size_t i = 0; i < gg.heroes.size() && hero < 0; ++i)
            if (gg.heroes[i].owner == hostSeat && gg.heroes[i].z >= 0) hero = int(i);
        std::printf("  the remote dead hero: %d\n", hero);
        CHECK(hero >= 0);
        if (hero < 0) return false;
        const h3::game::HeroState& h = gg.heroes[size_t(hero)];
        const int before = gg.players[size_t(hostSeat)].heroCount;
        HostSends(h3::net::kRsDeadHero, hero, int32_t(h3::adv::MakePoint(h.x + 1, h.y, h.z)));
        Settle(10);
        CHECK_EQ(int(h.owner), hostSeat);  // another cell: the guard leaves the hero
        HostSends(h3::net::kRsDeadHero, hero, int32_t(h3::adv::MakePoint(h.x, h.y, h.z)));
        const bool ok = Until("the guest's hero deallocated", [&] { return h.owner == -1; }, 200);
        CHECK(ok);
        CHECK_EQ(int(gg.players[size_t(hostSeat)].heroCount), before - 1);
        CHECK(guest.app->phase == Remote(hostSeat));
        for (const auto& stub : guest.app->stubs) CHECK(stub.first != "net: hero::deallocate");
        return ok;
    }

    // GF-NETSTUB-10 (a): CTradeRequestMsg (RS_TRADE_REQUEST, 0x938 bytes: the two heroes' records at +0x14 and +0x4a6)
    // from the host during its turn. The guest's handleTradeRequestMsg writes both records into its m_heroes
    // (hero::operator=): the guest's copies take the trader's changed experience and movement.
    bool RemoteTradeRequest() {
        if (!Plays(host, guest, hostSeat)) return false;
        h3::map::NewMapGame& hg = host.app->state.game;
        h3::map::NewMapGame& gg = guest.app->state.game;
        int left = -1, right = -1;
        for (size_t i = 0; i < hg.heroes.size(); ++i) {
            if (hg.heroes[i].z < 0 || hg.heroes[i].owner < 0) continue;
            if (left < 0 && hg.heroes[i].owner == hostSeat) left = int(i);
            else if (right < 0) right = int(i);
        }
        std::printf("  the trade request: heroes %d and %d\n", left, right);
        CHECK(left >= 0 && right >= 0);
        if (left < 0 || right < 0) return false;
        h3::game::HeroState a = hg.heroes[size_t(left)], b = hg.heroes[size_t(right)];
        a.experience += 1234;
        b.movement += 7;
        constexpr size_t kTradeSize = 0x938, kLeftAt = 0x14, kRightAt = kLeftAt + h3::net::kHeroRecordSize;
        std::vector<uint8_t> m(kTradeSize, 0);
        const h3::net::NetMsg header(h3::net::kRsTradeRequest, uint32_t(kTradeSize));
        std::memcpy(m.data(), &header, sizeof header);
        h3::game::HeroToBytes(a, m.data() + kLeftAt);
        h3::game::HeroToBytes(b, m.data() + kRightAt);
        With(host, [&] {
            app::NetSession& hn = app::Net(*host.app);
            hn.Transmit(reinterpret_cast<const h3::net::NetMsg*>(m.data()), 0x7f, false, true);
        });
        const h3::game::HeroState& ga = gg.heroes[size_t(left)];
        const h3::game::HeroState& gb = gg.heroes[size_t(right)];
        const bool ok = Until("the guest's heroes copied", [&] { return ga.experience == a.experience; }, 200);
        CHECK(ok);
        CHECK_EQ(int64_t(gb.movement), int64_t(b.movement));
        // GF-NETSTUB-10 (b): the guest's own swap window (advManager::heroSwap) is open; the trader's
        // RS_TRADE_REQUEST_DONE closes it (CSwapMgrNetMsgHandler's exit).
        const int closedBefore = guest.app->netSwapsClosed;
        const bool opened = Until("the guest's swap window", [&] { return guest.app->netSwapsOpened > 0; }, 200);
        CHECK(opened);
        CHECK_EQ(guest.app->netSwapsClosed, closedBefore);
        std::vector<uint8_t> done(sizeof(h3::net::NetMsg), 0);
        const h3::net::NetMsg doneHeader(h3::net::kRsTradeRequestDone, uint32_t(done.size()));
        std::memcpy(done.data(), &doneHeader, sizeof doneHeader);
        With(host, [&] {
            app::Net(*host.app).Transmit(reinterpret_cast<const h3::net::NetMsg*>(done.data()), 0x7f, false, true);
        });
        // swapManager::main checks the handler on each message: the mouse moves over the window.
        int i = 0;
        for (; i < 400 && guest.app->netSwapsClosed == closedBefore; ++i) {
            g_clock += 50;
            if (i % 10 == 9) {
                const std::vector<Input> move = e2emenu::Move(300 + i % 50, 300);
                guest.pending.assign(move.begin(), move.end());
            }
            Run(guest);
            Run(host);
        }
        const bool closed = guest.app->netSwapsClosed > closedBefore;
        if (!shots.empty()) SavePpm(shots + "/swap.ppm", guest.app->platform.Pixels());
        std::printf("  the guest's swap window %s after %d rounds (dialogs %d)\n", closed ? "closed" : "NOT closed", i,
                    guest.app->ui.dialogNestCount);
        CHECK(closed);
        CHECK(guest.app->phase == Remote(hostSeat));
        for (const auto& stub : guest.app->stubs) {
            CHECK(stub.first != "net: copyHero" && stub.first != "net: heroSwap");
            CHECK(stub.first.find("not reproduced") == std::string::npos);
        }
        return ok && opened && closed;
    }

    // GF-NETSTUB-11: the guest leaves during its own turn (its session closed: the host's DirectPlay reports the
    // player destroyed). The host's handlePlayerDrop -> onPlayerDropUpdateMsg reloads its last save (the sc file it sent
    // the game with), clears the guest's seat (a computer from now on) and, the host having moved (g_weMoved), runs
    // nextPlayer: the guest's seat plays as a computer, a new day comes, and the host plays on alone.
    bool GuestDrops() {
        if (!Plays(guest, host, guestSeat)) return false;
        const int dayBefore = host.app->state.game.date.day;
        With(guest, [&] {
            app::NetSession& gn = app::Net(*guest.app);
            if (gn.dplay) gn.dplay->CloseSession();
        });
        guest.finished = true;
        guest.end = "dropped";
        int i = 0;
        auto hostPlays = [&] { return host.app->phase == Human(hostSeat) && !Dialog(host); };
        for (; i < 4000 && !host.finished && !hostPlays(); ++i) {
            g_clock += 50;
            if (Dialog(host) && i % 20 == 19) {  // a message box (the turn's popup): Enter
                const std::vector<Input> enter = e2emenu::Key(0x1c);
                host.pending.assign(enter.begin(), enter.end());
            }
            Run(host);
        }
        std::printf("  the guest dropped: the host %s after %d rounds (phase %s, day %d -> %d)\n",
                    hostPlays() ? "plays" : "does NOT play", i, host.app->phase.c_str(), dayBefore,
                    int(host.app->state.game.date.day));
        CHECK(hostPlays());
        CHECK_EQ(int(host.app->state.game.date.day), dayBefore + 1);
        CHECK(!host.app->state.game.players[size_t(guestSeat)].human);
        CHECK(host.app->adventureControl);
        for (const auto& stub : host.app->stubs)
            CHECK(stub.first != "net: nextPlayer" && stub.first != "net: doNewTurn" && stub.first != "net: loadGame");
        return hostPlays();
    }

    // The guest leaves during the host's turn: the host learns of it in that same turn (advManager::main handles the
    // session's messages on every pass) and plays on; the seat is a computer's from now on.
    bool GuestLeavesInHostTurn() {
        if (!Plays(host, guest, hostSeat)) return false;
        const int dayBefore = host.app->state.game.date.day;
        CHECK(host.app->state.game.players[size_t(guestSeat)].human);
        With(guest, [&] {
            app::NetSession& gn = app::Net(*guest.app);
            if (gn.dplay) gn.dplay->CloseSession();
        });
        guest.finished = true;
        guest.end = "left";
        int i = 0;
        for (; i < 200 && !host.finished && host.app->state.game.players[size_t(guestSeat)].human; ++i) {
            g_clock += 50;
            Run(host);
        }
        std::printf("  the guest left in the host's turn: known after %d rounds (phase %s)\n", i, host.app->phase.c_str());
        CHECK(!host.finished && !host.app->state.game.players[size_t(guestSeat)].human);
        CHECK(host.app->phase == Human(hostSeat) && host.app->adventureControl);
        CHECK_EQ(int(host.app->state.game.date.day), dayBefore);
        return !host.finished;
    }

    // The chat line in both directions during the host's turn: the player whose turn it is reads it at once too.
    bool Chat() {
        bool ok = true;
        for (const bool fromHost : {true, false}) {
            Instance& from = fromHost ? host : guest;
            Instance& to = fromHost ? guest : host;
            const std::string line = fromHost ? "a line of the host" : "a line of the guest";
            With(from, [&] { from.app->world.sendChat(line.c_str(), 0x7f); });
            ok = Until("the chat's line", [&] {
                for (size_t i = 0; to.app->world.chat && i < to.app->world.chat->msgArray.size(); ++i)
                    if (to.app->world.chat->RawText(int(i)).find(line) != std::string::npos) return true;
                return false;
            }, 200) && ok;
        }
        return ok;
    }

    // BT-Q8-10: the host's human dies in its own turn while the guest's human is left (checkEndGame's playerDead ->
    // handleRemoteDeadPlayerExit(host, 0)). The host's machine moves g_netLocalGamePos / the current player to the
    // guest, gives the guest's heroes, recruits and garrison heroes m_maxMovePoints = m_movePoints = getMobility() (a
    // garrison hero also wakes), sends CPlayerDeadMsg and the game (the save's current player the guest), and leaves
    // the session. Ours read the garrison through a NULL town record (a crash), took 0 from a getMobility stub and
    // wrote the points into a scratch record. The guest takes the game with the full movement and plays.
    bool HostDiesInTurn() {
        if (!Plays(host, guest, hostSeat) || !host.app->testPlayerDeadExit) return false;
        h3::map::NewMapGame& hg = host.app->state.game;
        const size_t gs = size_t(guestSeat);
        std::vector<int32_t> ids;
        for (int k = 0; k < hg.players[gs].heroCount && k < 8; ++k) ids.push_back(hg.players[gs].heroes[size_t(k)]);
        for (int32_t r : hg.players[gs].tavernHeroes)
            if (r != -1) ids.push_back(r);
        for (const h3::game::TownState& t : hg.towns)
            if (t.owner == guestSeat && t.garrisonHero >= 0)
                ids.push_back(t.garrisonHero), hg.heroes[size_t(t.garrisonHero)].isSleeping = 1;
        // The heroes' points spent on the host's copy, so that the reset shows.
        for (int32_t id : ids) hg.heroes[size_t(id)].movement = hg.heroes[size_t(id)].maxMovement = 1;
        std::vector<int32_t> expected;
        for (int32_t id : ids) {
            const std::optional<int32_t> m = h3::game::CalcMaxMovement(hg.heroes[size_t(id)], host.app->data.heroTables,
                                                                      h3::map::HeroWorldOf(hg, false));
            expected.push_back(m ? *m : -1);
        }
        std::printf("  the host's human dies: the guest's heroes %zu\n", ids.size());
        CHECK(!ids.empty());
        // On the host's fiber: transmitSaveGame waits for the guest's confirmation.
        bool exited = false;
        host.inFiber = [&] {
            if (host.app->testPlayerDeadExit) host.app->testPlayerDeadExit(hostSeat);
            exited = true;
        };
        Until("the host's death handled", [&] { return exited; }, 4000);
        CHECK(exited);
        for (size_t i = 0; i < ids.size(); ++i) {
            const h3::game::HeroState& h = hg.heroes[size_t(ids[i])];
            CHECK(expected[i] > 1);
            CHECK_EQ(int64_t(h.movement), int64_t(expected[i]));
            CHECK_EQ(int64_t(h.maxMovement), int64_t(expected[i]));
            CHECK_EQ(int(h.isSleeping), 0);
        }
        CHECK(!app::Net(*host.app).st.remoteOn);
        for (const auto& stub : host.app->stubs)
            CHECK(stub.first != "net: hero::getMobility" && stub.first != "net: game::getTown");
        auto guestPlays = [&] { return guest.app->phase == Human(guestSeat) && !Dialog(guest); };
        int i = 0;
        for (; i < 4000 && !guest.finished && !guestPlays(); ++i) {
            g_clock += 50;
            if (Dialog(guest) && i % 20 == 19) {  // the defeat's box, the turn's popup: Enter
                const std::vector<Input> enter = e2emenu::Key(0x1c);
                guest.pending.assign(enter.begin(), enter.end());
            }
            Run(guest);
        }
        std::printf("  the guest %s after %d rounds (phase %s)\n", guestPlays() ? "plays" : "does NOT play", i,
                    guest.app->phase.c_str());
        CHECK(guestPlays());
        CHECK_EQ(guest.app->state.currentPlayer, guestSeat);
        const h3::map::NewMapGame& gg = guest.app->state.game;
        for (size_t k = 0; k < ids.size(); ++k) {
            CHECK_EQ(int64_t(gg.heroes[size_t(ids[k])].movement), int64_t(expected[k]));
            CHECK_EQ(int64_t(gg.heroes[size_t(ids[k])].maxMovement), int64_t(expected[k]));
        }
        host.finished = true;
        host.end = "dead";
        return guestPlays();
    }

    // GF-NETSTUB-9: the host's CPlayerWonMsg / CPlayerLostMsg during its turn (sendPlayerWon / sendPlayerLost inlined
    // in displayVCWinLoss / displayLCWinLoss on the machine in control). The guest's handlePlayerWon stores the
    // condition, sets g_gameOver and runs displayVCWinLoss(cond, won, lost, 1): the host captured a town, the guest's
    // team lost (text 251 with the town's name). handlePlayerLost runs displayLCWinLoss(cond, won, lost, 1) on the
    // message's condition without storing it: a time limit (text 255; remoteCheck sets g_gameOver). Either way the
    // guest shows the text, g_defeatedAllPlayers is 0 and its adventure ends; no stub line.
    bool RemoteEndOfGame(bool victory) {
        if (!Plays(host, guest, hostSeat)) return false;
        h3::map::NewMapGame& gg = guest.app->state.game;
        if (gg.towns.empty()) return false;
        const h3::game::TownState& town = gg.towns[0];
        const std::array<uint8_t, 0x24> lossBefore = [&] {
            std::array<uint8_t, 0x24> b{};
            std::memcpy(b.data(), gg.map.header.raw.data() + 0x7c, b.size());
            return b;
        }();
        std::vector<uint8_t> m(victory ? 0x64 : 0x3c, 0);
        const h3::net::NetMsg header(victory ? h3::net::kRsPlayerWon : h3::net::kRsPlayerLost, uint32_t(m.size()));
        std::memcpy(m.data(), &header, sizeof header);
        const int32_t who = hostSeat;
        std::memcpy(m.data() + 0x14, &who, 4);
        uint8_t* cond = m.data() + 0x18;  // the condition's header offsets from 0x30 (victory) / 0x7c (loss)
        if (victory) {
            const int32_t x = town.x, y = town.y, z = town.z;
            cond[0x30 - 0x30] = 6;  // capture a town
            std::memcpy(cond + 0x48 - 0x30, &x, 4);
            std::memcpy(cond + 0x4c - 0x30, &y, 4);
            std::memcpy(cond + 0x50 - 0x30, &z, 4);
            cond[0x78 - 0x30] = 1;              // won
            cond[0x79 - 0x30] = uint8_t(who);   // the winner
        } else {
            cond[0] = 2;                        // the time limit
            const uint16_t days = 3;
            std::memcpy(cond + 0x9c - 0x7c, &days, 2);
            cond[0x9e - 0x7c] = 1;              // lost
            cond[0x9f - 0x7c] = uint8_t(who);   // the loser
        }
        std::string expected;
        if (const char* t = guest.app->world.General(victory ? 251 : 255)) {
            if (victory) {
                char buf[1024];
                std::snprintf(buf, sizeof buf, t, town.name.c_str());
                expected = buf;
            } else {
                expected = t;
            }
        }
        const size_t textsBefore = guest.app->netEndTexts.size();
        guest.app->state.defeatedAllPlayers = 1;  // an earlier 1 the message's 0 must overrule
        With(host, [&] { app::Net(*host.app).Transmit(reinterpret_cast<const h3::net::NetMsg*>(m.data()), 0x7f, false, true); });
        const bool shown = Until("the guest's end-of-game text", [&] { return guest.app->netEndTexts.size() > textsBefore; }, 400);
        CHECK(shown);
        // The game's end (oldmain's end of a game: gamesEnded) clears the state: g_gameOver and g_defeatedAllPlayers
        // are taken when g_gameOver first shows.
        const int endedBefore = guest.app->gamesEnded;
        auto ended = [&] { return guest.app->gamesEnded > endedBefore; };
        const size_t endsBefore = guest.app->netEnds.size();
        int i = 0;
        for (; i < 2000 && !ended(); ++i) {
            g_clock += 50;
            if (i % 20 == 19) {  // the text's box: Enter
                const std::vector<Input> enter = e2emenu::Key(0x1c);
                guest.pending.assign(enter.begin(), enter.end());
            }
            Run(guest);
            Run(host);
        }
        int gameOver = 0, defeated = -1;
        bool lossKept = false;
        uint8_t victoryType = 0;
        CHECK_EQ(int(guest.app->netEnds.size() - endsBefore), 1);
        if (guest.app->netEnds.size() > endsBefore) {
            const app::App::NetEnd& e = guest.app->netEnds.back();
            gameOver = e.gameOver, defeated = e.defeatedAllPlayers;
            lossKept = e.header.size() >= 0x7c + lossBefore.size() &&
                       std::memcmp(e.header.data() + 0x7c, lossBefore.data(), lossBefore.size()) == 0;
            victoryType = e.header.size() > 0x30 ? e.header[0x30] : 0;
        }
        std::printf("  the guest's game %s after %d rounds (dialogs %d)\n", ended() ? "ended" : "did NOT end", i,
                    guest.app->ui.dialogNestCount);
        std::printf("  the guest's end of the game (%s): '%s', gameOver %d, defeatedAllPlayers %d\n",
                    victory ? "won message" : "lost message", shown ? guest.app->netEndTexts.back().c_str() : "",
                    gameOver, defeated);
        if (shown) CHECK(guest.app->netEndTexts.back() == expected);
        CHECK_EQ(int(guest.app->netEndTexts.size() - textsBefore), 1);
        CHECK(gameOver != 0);
        CHECK_EQ(defeated, 0);
        CHECK(ended());
        // displayLCWinLoss reads the message's condition without storing it.
        CHECK(lossKept);
        if (victory) CHECK_EQ(int(victoryType), 6);
        for (const auto& stub : guest.app->stubs) {
            CHECK(stub.first != "net: displayVCWinLoss" && stub.first != "net: displayLCWinLoss" &&
                  stub.first != "net: victory condition");
            CHECK(stub.first.find("not reproduced") == std::string::npos);
        }
        guest.finished = true;
        guest.end = "the game ended";
        return shown;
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
        // "Not settled by reading" (game-flow.md): the turn's victory checks (checkEndGame acts only with the control)
        // see the control of the machine that received the game, not Setup's copy from the remote turn before it.
        CHECK(other.app->testVictoryControl && other.app->testVictoryControl());
        return SameGame("at the hand-over");
    }
};

}  // namespace

// GF-F09: during the network adventure the screens have the session (ScreenWorld::net / netHost); a hero meeting
// opened on the host installs its swap handler as the session's handler (swapManager::open: setNetMsgHandler, the old
// one's latch copied) and puts the previous one back on close (copied back).
void CheckMeetingHandler(NetPair& n) {
    app::App& a = *n.host.app;
    app::NetSession& hn = app::Net(a);
    CHECK(a.world.net == &hn.st && a.world.netHost == &hn);
    if (!hn.dplay || a.state.game.heroes.size() < 2) return;
    int left = -1, right = -1;
    for (size_t i = 0; i < a.state.game.heroes.size(); ++i) {
        if (a.state.game.heroes[i].owner != n.hostSeat) continue;
        if (left < 0) left = int(i);
        else if (right < 0) right = int(i);
    }
    if (left < 0) left = 0;
    if (right < 0) right = left == 0 ? 1 : 0;
    n.With(n.host, [&] {
        void* const before = hn.dplay->netMsgHandler_;
        CHECK(before != nullptr);
        auto* adventure = static_cast<h3::net::NetMsgHandlerBase*>(before);
        const uint8_t latch = adventure->inPopup;
        adventure->inPopup = 1;  // the latch the swap handler takes over
        h3::ui::screens::HeroScreenState state;
        h3::ui::screens::SwapManager m(a.world, state, left, right);
        CHECK_EQ(m.Open(), 0);
        CHECK(m.netHandler != nullptr && hn.dplay->netMsgHandler_ == m.netHandler.get());
        CHECK(m.netHandler && m.netHandler->inPopup == 1);
        if (m.netHandler) m.netHandler->inPopup = 0;  // cleared inside the meeting: copied back on close
        m.Close();
        CHECK(hn.dplay->netMsgHandler_ == before);
        CHECK_EQ(int(adventure->inPopup), 0);
        adventure->inPopup = latch;
    });
    std::printf("  the meeting's handler: installed and put back (heroes %d, %d)\n", left, right);
}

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
                CheckMeetingHandler(n);
                CHECK(n.Chat());

                n.HostWalksMidTurn();
                n.RemoteMineClaim();
                n.RemoteDeadHero();
                n.RemoteTradeRequest();
                n.RemoteMapChanges();
                // The side finding of GF-NETSTUB (game-flow.md): the host's week and month globals (as perWeek /
                // perMonth leave them; set here as a test aid) reach the guest with the game and come back with it.
                {
                    h3::map::NewMapGame& hg = n.host.app->state.game;
                    hg.weekType = 1, hg.weekCreature = 42, hg.monthType = 1, hg.monthCreature = 17;
                }
                for (int day = 1; day <= 2 && n.Live(); ++day) {
                    if (!n.EndTurn(n.host, n.guest, n.guestSeat)) break;
                    if (!n.EndTurn(n.guest, n.host, n.hostSeat)) break;
                    CHECK_EQ(int(n.host.app->state.game.date.day), day + 1);
                }
                // The host's game saved for the next part (game::saveGame, as the save window would).
                if (n.Live() && n.host.app->phase == n.Human(n.hostSeat))
                    n.With(n.host, [&] { saved = n.host.app->WriteSavedGame("NETGAME.GM2", false, false, true, false); });
                CHECK(saved);
                if (saved) n.HostDiesInTurn();
            }
        } else if (n.Live()) {
            std::printf("  (the two-player map is not in the game folder: the lobby only)\n");
            n.Step(n.guest, "back", e2emenu::Click(622, 555));
            n.Step(n.host, "back", e2emenu::Click(622, 555));
        }
    }
    if (haveMap) {
        // GF-NETSTUB-9: the host's won / lost message ends the guest's game (one new game each).
        for (const bool victory : {true, false}) {
            std::printf("  -- the end of the game by a %s message --\n", victory ? "won" : "lost");
            NetPair n(root, mapsDir);
            if (n.ToLobby(false) && n.Begin(0)) n.RemoteEndOfGame(victory);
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
                if (n.Battle() && n.EndTurn(n.host, n.guest, n.guestSeat) && n.EndTurn(n.guest, n.host, n.hostSeat) &&
                    n.EndTurn(n.host, n.guest, n.guestSeat))
                    n.GuestDrops();
            }
        }
    }
    fs::remove_all(root, ec);
}

namespace {
constexpr const char* kMapName = "A Warm and Familiar Place.h3m";

struct NetFolders {
    fs::path root;
    bool haveMap = false;
    explicit NetFolders(const char* name) {
        std::error_code ec;
        root = fs::temp_directory_path(ec) / (std::string(name) + std::to_string(GetCurrentProcessId()));
        fs::remove_all(root, ec);
        fs::create_directories(root / "maps", ec);
        haveMap = fs::copy_file(fs::path(test::OriginalDir()) / "Maps" / "RUS" / kMapName, root / "maps" / kMapName, ec);
    }
    ~NetFolders() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    std::string Maps() const { return (root / "maps").string(); }
};

// h3_mod.ini with HD Mod on or off, and rows of its section that differ from HD's own.
std::string HdIni(bool on, const std::string& rows = "") {
    return std::string("[Mod.hd]\nEnabled=") + (on ? "1" : "0") + "\nPreset=hd\nValues=all\n\n[Mod.hd.Rules]\nPreset=hd\nValues=all\n" + rows;
}
bool HdGame(NetPair& n, Instance& s) {
    bool on = false;
    n.With(s, [&] { on = h3::mod::Current().hd.loaded; });
    return on;
}
}  // namespace

// HD Mod on in both games, with different options: the host's rules are the guest's, through the hand-overs, a battle
// between the two and a saved game.
TEST(E2E_NetLobbyHd) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    if (!fs::exists(fs::path(test::OriginalDir()) / "Data" / "H3bitmap.lod")) SKIP("no game data");
    SetEnvironmentVariableA("H3_NET", "local");
    NetFolders f("h3_net_hd_");
    if (!f.haveMap) SKIP("no two-player map");
    const auto inviteHero = [](NetPair& n, Instance& s) {
        bool on = false;
        n.With(s, [&] { on = h3::mod::Current().hd.inviteHero; });
        return on;
    };
    const auto spellBook = [](NetPair& n, Instance& s) {
        bool on = false;
        n.With(s, [&] { on = h3::mod::Current().hd.spellBook; });
        return on;
    };
    bool saved = false;
    {
        NetPair n(f.root, f.Maps(), HdIni(true, "inviteHero=1\n"), HdIni(true, "inviteHero=0\nspellBook=0\n"));
        n.Settle(4);
        CHECK(HdGame(n, n.host) && HdGame(n, n.guest));
        CHECK(inviteHero(n, n.host) && !inviteHero(n, n.guest));
        if (!n.ToLobby(false)) return;
        CHECK(NetPair::Told(n.guest) && !NetPair::Told(n.host));  // the guest is told of the difference
        if (NetPair::Told(n.guest)) n.Step(n.guest, "the host's options read", e2emenu::Key(0x1c));
        CHECK(!NetPair::Told(n.guest) && NetPair::InLobby(n.guest));
        n.With(n.guest, [&] {
            // The host's answer about the hero of a seat nobody of the two holds, then two seats of one town and hero:
            // the list's end (CNewPlayerUpdateProc::finish) moves one of them on.
            auto* lobby = dynamic_cast<h3::ui::menu::LobbyWindow*>(n.guest.app->ui.wm->tailWindow);
            CHECK(lobby != nullptr);
            if (!lobby) return;
            constexpr int kFree = 6, kOther = 7;
            const auto before = lobby->computerPlayers;
            lobby->OnRequestHeroFaceReplyMsg(kFree, 3, true);
            CHECK_EQ(int(lobby->computerPlayers[kFree].heroIndex), 3);
            for (int seat : {kFree, kOther}) {
                lobby->computerPlayers[size_t(seat)].townIndex = 1;
                lobby->computerPlayers[size_t(seat)].heroIndex = 2;
            }
            lobby->CheckFaces();
            CHECK(lobby->computerPlayers[kFree].heroIndex != lobby->computerPlayers[kOther].heroIndex);
            lobby->computerPlayers = before;
        });
        if (!n.Begin(0)) return;
        CHECK(inviteHero(n, n.host) && inviteHero(n, n.guest));   // a rule: the host's
        CHECK(spellBook(n, n.host) && !spellBook(n, n.guest));    // the player's own window
        const auto marks = [](Instance& s) -> std::vector<uint8_t>& { return s.app->state.game.visits.universities; };
        marks(n.host) = {1, 0, 2, 0};  // HD's marks travel with the game (the size is the saved tail's own)
        CHECK(n.Chat());
        for (int day = 1; day <= 3 && n.Live(); ++day) {
            if (!n.EndTurn(n.host, n.guest, n.guestSeat)) return;
            CHECK(marks(n.host) == marks(n.guest));
            CHECK(inviteHero(n, n.host) && inviteHero(n, n.guest));
            if (!n.EndTurn(n.guest, n.host, n.hostSeat)) return;
            CHECK_EQ(int(n.host.app->state.game.date.day), day + 1);
        }
        CHECK(n.Battle());
        n.With(n.host, [&] { saved = n.host.app->WriteSavedGame("NETGAME.GM2", false, false, true, false); });
        CHECK(saved);
        CHECK(inviteHero(n, n.guest));
        n.GuestLeavesInHostTurn();
    }
    if (saved) {
        NetPair n(f.root, f.Maps(), HdIni(true, "inviteHero=0\n"), HdIni(true, "inviteHero=1\n"));
        if (!n.ToLobby(true)) return;
        if (NetPair::Told(n.guest)) n.Step(n.guest, "the host's options read", e2emenu::Key(0x1c));
        if (!n.Begin(0)) return;
        CHECK_EQ(int(inviteHero(n, n.host)), int(inviteHero(n, n.guest)));
        CHECK(n.EndTurn(n.host, n.guest, n.guestSeat) && n.EndTurn(n.guest, n.host, n.hostSeat));
        CHECK(n.EndTurn(n.host, n.guest, n.guestSeat));
        n.GuestDrops();
    }
}

// HD Mod on at one side only: HD+'s refusal, in both directions.
TEST(E2E_NetLobbyHdOneSide) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    if (!fs::exists(fs::path(test::OriginalDir()) / "Data" / "H3bitmap.lod")) SKIP("no game data");
    SetEnvironmentVariableA("H3_NET", "local");
    NetFolders f("h3_net_one_");
    if (!f.haveMap) SKIP("no two-player map");
    for (const bool hostHas : {true, false}) {
        std::printf("  -- HD Mod at the %s only --\n", hostHas ? "host" : "guest");
        NetPair n(f.root, f.Maps(), HdIni(hostHas), HdIni(!hostHas));
        n.ToLobby(false, false);
        CHECK(NetPair::Told(n.host) && NetPair::Told(n.guest));  // both are told
        for (int i = 0; i < 4 && n.Live(); ++i)
            for (Instance* s : {&n.host, &n.guest})
                if (NetPair::Told(*s)) n.Step(*s, "the refusal read", e2emenu::Key(0x1c));
        CHECK(n.Live());
        CHECK(!NetPair::Told(n.host) && !NetPair::Told(n.guest) && !NetPair::InLobby(n.guest));
        CHECK_EQ(int(NetPair::InLobby(n.host)), int(hostHas));
        CHECK(!app::Net(*n.guest.app).RemoteOn());  // the guest is out; no game begins with the two
        CHECK_EQ(int(app::Net(*n.host.app).RemoteOn()), int(hostHas));  // a host without HD+ leaves too, as with the mod
        CHECK(!n.host.app->gameReady && !n.guest.app->gameReady);
    }
}
