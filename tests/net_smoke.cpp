// A network game of two running games (re/notes/net_game.md "HD Mod in a network game"): two h3_game processes, hidden,
// each with its own user folder and h3_mod.ini, joined over TCP on this machine (127.0.0.1) and driven through their
// control pipes. A case:
//   hd     HD Mod at both with different options: the list of differences, two days, the same heroes and calendar at
//          both, the turn's save, the host's options in force at the guest (its log);
//   host   HD Mod at the host only: refused, no game;
//   guest  HD Mod at the guest only: refused, no game;
//   hotseat  one game with HD Mod, two people at it: two days, no save at a turn's start.
//
//   h3_net_smoke <h3_game.exe> <hd|host|guest|hotseat>
//
// Exit 0 passed, 1 failed, 77 skipped (no game data). Idle priority, H3_AV_MUTE=1; the games are ended by their own handles.
#include <windows.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "app/control/json.h"
#include "app/control/pipe.h"
#include "test.h"

using app::control::Json;
namespace fs = std::filesystem;

namespace {

int failures = 0;
void Check(bool ok, const std::string& what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}
std::string Quote(const std::string& s) { return "\"" + s + "\""; }
constexpr int kTimeLimit = 540000;  // ms, of each game

class Game {
public:
    Game(std::string name, const std::string& exe, const std::string& data, const std::string& engine, const fs::path& root,
         const std::string& maps, const std::string& ini)
        : name(std::move(name)), user(root / this->name) {
        std::error_code ec;
        fs::create_directories(user / "Games", ec);
        fs::create_directories(user / "H3SOD_Data", ec);
        std::ofstream(user / "H3SOD_Data" / "h3_mod.ini") << ini;
        pipe_ = test::TempName(("h3_net_smoke_" + this->name).c_str());
        std::string line = Quote(exe) + " --game " + Quote(data) + " --exe " + Quote(engine) + " --user " + Quote(user.string()) +
                           " --maps " + Quote(maps) + " --resolution 800x600 --hidden --nosound --log " + Quote(Log()) +
                           " --time-limit " + std::to_string(kTimeLimit) + " --control " + pipe_;
        STARTUPINFOA si{};
        si.cb = sizeof si;
        line.push_back(0);
        started_ = CreateProcessA(nullptr, line.data(), nullptr, nullptr, FALSE, IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW, nullptr,
                                  nullptr, &si, &process_) != FALSE;
        std::string error;
        connected = started_ && client_.Connect(pipe_, 120000, &error);
        Check(connected, this->name + ": started and connected " + error);
    }
    ~Game() {
        if (!started_) return;
        if (connected) Call("app.quit");
        if (WaitForSingleObject(process_.hProcess, 20000) != WAIT_OBJECT_0) TerminateProcess(process_.hProcess, 1);
        WaitForSingleObject(process_.hProcess, 10000);
        CloseHandle(process_.hThread);
        CloseHandle(process_.hProcess);
    }
    std::string Log() const { return (user / "game.log").string(); }
    std::string LogText() const {
        std::ifstream f(Log(), std::ios::binary);
        std::ostringstream s;
        s << f.rdbuf();
        return s.str();
    }
    Json Call(const std::string& method, const Json& params = Json::Object()) {
        Json request = Json::Object();
        request["jsonrpc"] = "2.0";
        request["id"] = ++id_;
        request["method"] = method;
        request["params"] = params;
        std::string line, error;
        if (!client_.Call(request.Dump(), line, 60000, &error)) return Json();
        const std::optional<Json> r = Json::Parse(line, &error);
        return r && r->Find("result") ? *r->Find("result") : Json();
    }
    void Click(int x, int y) {
        Json p = Json::Object();
        p["x"] = x, p["y"] = y;
        Call("input.click", p);
        Taken();
    }
    void Key(const Json& key) {
        Json p = Json::Object();
        p["key"] = key;
        Call("input.key", p);
        Taken();
    }
    // Until the queued input is with the game and it waits again.
    void Taken() {
        Sleep(400);
        for (int i = 0; i < 100; ++i) {
            const Json s = Call("ui.screen");
            if (s.IsNull() || s.Find("inputQueued")->AsInt() == 0) break;
            Sleep(200);
        }
        Sleep(400);
    }
    // The turn ended: the command is refused while a box is open or the game is busy.
    void EndTurn() {
        Call("game.end_turn");
        Taken();
    }
    std::string Phase() {
        const Json s = Call("ui.screen");
        return s.IsNull() ? "gone" : s.Find("phase")->AsString();
    }
    bool Running() {
        const Json s = Call("ui.screen");
        return !s.IsNull() && s.Find("gameRunning")->AsBool();
    }
    // The picture into the folder of H3_NET_SMOKE_SHOTS (to look at a failure).
    void Shot(const std::string& step) {
        const char* const dir = std::getenv("H3_NET_SMOKE_SHOTS");
        if (!dir) return;
        Json p = Json::Object();
        p["path"] = (fs::path(dir) / (name + "_" + step + ".png")).string();
        Call("ui.screenshot", p);
    }
    int Windows() {
        const Json s = Call("ui.screen");
        return s.IsNull() ? 0 : int(s.Find("windows")->Size());
    }
    bool Dialog() {
        const Json s = Call("ui.screen");
        if (s.IsNull()) return false;
        for (const Json& w : s.Find("windows")->Elements())
            if (w.Find("class")->AsString() == "h3::ui::DialogBox") return true;
        return false;
    }

    std::string name;
    fs::path user;
    bool connected = false;

private:
    std::string pipe_;
    app::control::PipeClient client_;
    PROCESS_INFORMATION process_{};
    bool started_ = false;
    int id_ = 0;
};

template <class F>
bool Until(int seconds, F done) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (std::chrono::steady_clock::now() < end) {
        if (done()) return true;
        Sleep(300);
    }
    return false;
}

std::string Ini(bool on, const std::string& rows) {
    return std::string("[Mod.hd]\nEnabled=") + (on ? "1" : "0") + "\nPreset=hd\nValues=all\n\n[Mod.hd.Rules]\nPreset=hd\nValues=all\n" + rows;
}

// The main menu -> new game -> multiplayer -> TCP/IP.
void ToTcp(Game& g) {
    g.Click(643, 65);
    g.Click(646, 181);
    g.Click(578, 271);
}

std::string HeroPlaces(Game& g) {
    const Json r = g.Call("game.heroes");
    std::string s;
    if (const Json* list = r.Find("heroes"))
        for (const Json& h : list->Elements()) s += h.Find("id")->Dump() + "@" + h.Find("position")->Dump() + " ";
    return s;
}

int Day(Game& g) {
    const Json d = g.Call("game.date");
    return d.Find("dayNumber") ? int(d.Find("dayNumber")->AsInt()) : 0;
}

bool TurnSaved(const Game& g) {
    std::error_code ec;
    for (const auto& e : fs::recursive_directory_iterator(g.user, ec))
        if (_stricmp(e.path().filename().string().c_str(), "TURN_BEGIN.GM2") == 0) return true;
    return false;
}

void Play(Game& host, Game& guest) {
    host.Click(497, 555);  // Begin
    const auto turn = [](Game& g) { return g.Phase().compare(0, 6, "human ") == 0; };
    // A box over the map (the start message, "your turn", the week) is closed as a player would.
    const auto turnOf = [&](Game& g, int seconds) {
        return Until(seconds, [&] {
            for (Game* one : {&host, &guest})
                if (one->Running() && one->Dialog()) one->Key("enter");
            return turn(g) && !g.Dialog();
        });
    };
    if (!turnOf(host, 240)) {
        for (Game* g : {&host, &guest}) g->Shot("start");
        return Check(false, "the host's first turn (" + host.Phase() + " / " + guest.Phase() + ")");
    }
    for (int day = 1; day <= 2; ++day) {
        for (Game* g : {&host, &guest}) {
            Game& other = g == &host ? guest : host;
            Check(turnOf(*g, 120), g->name + ": its turn on day " + std::to_string(day));
            Check(Day(*g) == day, g->name + ": day " + std::to_string(Day(*g)));
            g->EndTurn();
            // "Some heroes can still move": Enter
            const bool passed = Until(120, [&] {
                if (turn(other)) return true;
                if (other.Dialog()) other.Key("enter");  // "your turn"
                if (turn(*g) && g->Dialog()) g->Key("enter");
                else if (turn(*g)) g->EndTurn();
                return false;
            });
            Check(passed, g->name + ": the turn went over to " + other.name);
            if (!passed) {
                for (Game* one : {&host, &guest}) one->Shot("turn");
                return;
            }
        }
    }
    const std::string a = HeroPlaces(host), b = HeroPlaces(guest);
    Check(!a.empty() && a == b, "the same heroes at the same places: " + a + "/ " + b);
    Check(Day(host) == Day(guest), "the same day");
    for (Game* g : {&host, &guest}) {
        Check(TurnSaved(*g), g->name + ": TURN_BEGIN saved");
        Check(g->Phase() != "gone", g->name + ": still running");
    }
    Check(guest.LogText().find("hd.inviteHero") != std::string::npos, "the guest's log names the host's option");
}

void PlayHotSeat(Game& g) {
    g.Click(643, 65);
    g.Click(646, 181);
    g.Click(578, 157);   // hot seat
    g.Click(345, 450);   // the names accepted: HD Mod has filled in the second one
    g.Click(497, 555);   // Begin
    const auto human = [&] { return g.Phase().compare(0, 6, "human ") == 0; };
    std::string last;
    for (int turn = 0; turn < 4; ++turn) {
        const bool came = Until(240, [&] {
            if (g.Dialog()) g.Key("enter");
            else if (human() && g.Phase() == last) g.EndTurn();
            return human() && g.Phase() != last && !g.Dialog();
        });
        if (!came) g.Shot("turn");
        Check(came, "turn " + std::to_string(turn) + ": " + g.Phase());
        if (!came) return;
        last = g.Phase();
        Check(Day(g) == 1 + turn / 2, "day " + std::to_string(Day(g)));
        g.EndTurn();
    }
    Check(!TurnSaved(g), "no save at a turn's start");
}

int Run(const std::string& exe, const std::string& mode) {
    const std::string data = test::OriginalDir();
    std::string engine;
    if (const char* e = std::getenv("H3_GOG_EXE")) engine = e;
#ifdef H3_GOG_EXE
    if (engine.empty()) engine = H3_GOG_EXE;
#endif
    const char* const kMap = "A Warm and Familiar Place.h3m";
    const fs::path map = fs::path(data) / "Maps" / "RUS" / kMap;
    if (data.empty() || engine.empty() || !fs::exists(engine) || !fs::exists(map)) {
        std::printf("SKIP: no game data (H3_ORIGINAL_DIR, H3_GOG_EXE)\n");
        return 77;
    }
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_net_smoke");
    fs::create_directories(root / "maps", ec);
    fs::copy_file(map, root / "maps" / kMap, ec);
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    SetEnvironmentVariableA("H3_NET", "tcp");
    SetEnvironmentVariableA("H3_NET_BIND", "127.0.0.1");
    SetEnvironmentVariableA("H3_NET_PORT", std::to_string(48000 + GetCurrentProcessId() % 1000).c_str());
    if (mode == "hotseat") {
        Game g("hotseat", exe, data, engine, root, (root / "maps").string(), Ini(true, ""));
        if (g.connected) {
            Check(Until(90, [&] { return g.Windows() > 0; }), "the main menu");
            Sleep(1500);
            PlayHotSeat(g);
        }
        if (failures) std::printf("--- the log ---\n%s\n", g.LogText().c_str());
    } else {
        const bool both = mode == "hd";
        Game host("host", exe, data, engine, root, (root / "maps").string(), Ini(both || mode == "host", "inviteHero=1\n"));
        Game guest("guest", exe, data, engine, root, (root / "maps").string(), Ini(both || mode == "guest", "inviteHero=0\n"));
        if (host.connected && guest.connected) {
            for (Game* g : {&host, &guest}) {
                Check(Until(90, [&] { return g->Windows() > 0; }), g->name + ": the main menu");
                Sleep(1500);
                ToTcp(*g);
            }
            host.Click(578, 157);
            host.Click(342, 353);
            // The host's game comes into the guest's list by itself (the search's broadcast on this machine's address):
            // its row, then "join". (An address is typed in E2E_NetLobby*; the dot's key depends on the layout.)
            Sleep(3000);
            guest.Shot("list");
            guest.Click(280, 178);
            guest.Click(578, 214);
            const bool told = Until(40, [&] { return guest.Dialog(); });
            Check(told, "the guest is told (" + mode + ")");
            if (mode == "host") Check(Until(20, [&] { return host.Dialog(); }), "the host is told");
            for (Game* g : {&host, &guest}) {
                g->Shot("told");
                if (g->Dialog()) g->Key("enter");
                g->Shot("lobby");
            }
            if (both) Play(host, guest);
            else Check(!host.Running() && !guest.Running(), "no game begins");
        }
        if (failures) std::printf("--- the host's log ---\n%s\n--- the guest's log ---\n%s\n", host.LogText().c_str(), guest.LogText().c_str());
    }
    fs::remove_all(root, ec);
    std::printf("%s\n", failures ? "FAILED" : "passed");
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc != 3) {
        std::printf("usage: h3_net_smoke <h3_game.exe> <hd|host|guest|hotseat>\n");
        return 1;
    }
    return Run(argv[1], argv[2]);
}
