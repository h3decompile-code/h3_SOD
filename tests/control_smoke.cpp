// The control API's smoke test (re/notes/mcp-control.md): h3_game started hidden with --control on a test map (a new
// game through the menus by --script, as tools/scripts/h3game_sweep.py does), its state queried over the pipe, then
// h3_mcp attached to the same game over stdio (initialize, tools/list, a query) and the game closed by h3_app_quit.
//
//   h3_control_smoke <h3_game.exe> <h3_mcp.exe>
//
// Exit 0 passed, 1 failed, 77 skipped (no game data). The game runs at Idle priority with H3_AV_MUTE=1 and is killed
// by its own process handle (never by name) when the test fails or runs out of time.
#include <windows.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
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

bool Start(const std::string& commandLine, PROCESS_INFORMATION& pi, HANDLE in = nullptr, HANDLE out = nullptr) {
    STARTUPINFOA si{};
    si.cb = sizeof si;
    if (in || out) {
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = in;
        si.hStdOutput = out;
        si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    }
    std::vector<char> cl(commandLine.begin(), commandLine.end());
    cl.push_back(0);
    return CreateProcessA(nullptr, cl.data(), nullptr, nullptr, in || out ? TRUE : FALSE,
                          IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != FALSE;
}

class Game {
public:
    explicit Game(const std::string& pipe) : pipe_(pipe) {}
    bool Connect() {
        std::string error;
        const bool ok = client_.Connect(pipe_, 60000, &error);
        if (!ok) std::printf("  %s\n", error.c_str());
        return ok;
    }
    void Disconnect() { client_.Close(); }
    // One call; null on an error (printed).
    Json Call(const std::string& method, const Json& params = Json::Object(), Json* errorOut = nullptr) {
        Json request = Json::Object();
        request["jsonrpc"] = "2.0";
        request["id"] = ++id_;
        request["method"] = method;
        request["params"] = params;
        std::string line, error;
        if (!client_.Call(request.Dump(), line, 30000, &error)) {
            std::printf("  %s: %s\n", method.c_str(), error.c_str());
            return Json();
        }
        const std::optional<Json> r = Json::Parse(line, &error);
        if (!r) return Json();
        if (const Json* e = r->Find("error")) {
            if (errorOut) *errorOut = *e;
            else std::printf("  %s: error %s\n", method.c_str(), e->Dump().c_str());
            return Json();
        }
        return r->Find("result") ? *r->Find("result") : Json();
    }

private:
    std::string pipe_;
    app::control::PipeClient client_;
    int id_ = 0;
};

// town::view's end (GOG 0x5be210): the hero at the gate of the town left is selected. T selects the town, Enter opens it,
// Escape leaves it.
void CheckTownLeft(Game& game) {
    const auto human = [&]() -> Json {
        const Json players = game.Call("game.players");
        if (const Json* list = players.Find("players"))
            for (const Json& p : list->Elements())
                if (p.Find("human")->AsBool()) return p;
        return Json();
    };
    // The key, then the game waiting for the next input on the screen wanted.
    const auto key = [&](const char* name, bool adventure) {
        Json k = Json::Object();
        k["key"] = name;
        game.Call("input.key", k);
        constexpr int kTries = 100, kPauseMs = 200;
        for (int i = 0; i < kTries; ++i) {
            Sleep(kPauseMs);
            const Json s = game.Call("ui.screen");
            if (s.IsNull()) return false;
            if (s.Find("waitingForInput")->AsBool() && s.Find("inputQueued")->AsInt() == 0 &&
                (s.Find("screen")->AsString() == "adventure") == adventure)
                return true;
        }
        return false;
    };
    Check(key("t", true) && human().Find("currentHero")->AsInt() == -1, "T selects the town");
    // The gate's hero is the town's visitor only now: a selected hero is lifted off his cell.
    const Json owner = human();
    const Json* towns = owner.Find("towns");
    int visitor = -1;
    if (towns && towns->Size()) {
        Json p = Json::Object();
        p["id"] = towns->At(0).AsInt();
        const Json town = game.Call("game.town", p);
        if (town.Find("visitingHero")) visitor = int(town.Find("visitingHero")->AsInt());
    }
    Check(visitor >= 0, "a town with a hero at its gate");
    Check(key("enter", false), "Enter opens it");
    Check(key("escape", true), "Escape leaves it");
    Check(human().Find("currentHero")->AsInt() == visitor, "the hero at the gate is selected after the town");

    // processKeyPress (GOG 0x408c40) steps by moveHero itself: a hero put to sleep (Z) walks by an arrow and sleeps on. The
    // walk by a click (doAdvCommand) wakes it.
    const auto hero = [&] {
        Json p = Json::Object();
        p["id"] = visitor;
        return game.Call("game.hero", p);
    };
    const auto place = [&] {
        const Json h = hero();
        const Json* at = h.Find("position");
        return at ? std::pair<int, int>(int(at->At(0).AsInt()), int(at->At(1).AsInt())) : std::pair<int, int>(-1, -1);
    };
    const std::pair<int, int> from = place();
    Check(key("z", true) && human().Find("currentHero")->AsInt() == visitor && hero().Find("sleeping")->AsBool(), "Z: the only hero sleeps");
    for (const char* arrow : {"down", "left", "right", "up"})
        if (place() == from) key(arrow, true);
    const std::pair<int, int> to = place();
    Check(to != from && std::abs(to.first - from.first) + std::abs(to.second - from.second) == 1, "an arrow key: one step");
    Check(hero().Find("sleeping")->AsBool(), "the hero that stepped by a key sleeps on");
}

// A game loaded by a player who has a town and no hero: open's g_completeDrawEnabled (GOG 0x406fd0) switches the map's
// drawing on, nobody's selection does it. The map stayed black until the next turn.
void CheckMapWithoutHeroes(Game& game, const fs::path& work, bool hd) {
    // Waits for the game to take input with (or without) the window named on top.
    const auto wait = [&](const std::string& top, bool there, int tries = 200) {
        constexpr int kPauseMs = 100;
        for (int i = 0; i < tries; ++i) {
            Sleep(kPauseMs);
            const Json s = game.Call("ui.screen");
            if (s.IsNull()) return false;
            const Json* w = s.Find("windows");
            if (!s.Find("waitingForInput")->AsBool() || s.Find("inputQueued")->AsInt() != 0 || !w || !w->Size()) continue;
            const std::string name = w->At(w->Size() - 1).Find("class")->AsString();
            if ((name.find(top) != std::string::npos) == there) return true;
        }
        if (tries > 15) std::printf("  no %s: %s\n", top.c_str(), game.Call("ui.screen").Dump().c_str());
        return false;
    };
    const auto key = [&](const char* name) {
        Json k = Json::Object();
        k["key"] = name;
        game.Call("input.key", k);
    };
    // Enter to everything asked and told, until the window is there.
    const auto enterUntil = [&](const std::string& top) {
        constexpr int kMost = 6, kTries = 15;
        for (int i = 0; i < kMost; ++i) {
            key("enter");
            if (wait(top, true, kTries)) return true;
        }
        return wait(top, true);
    };
    const auto click = [&](int x, int y) {
        Json c = Json::Object();
        c["x"] = x;
        c["y"] = y;
        game.Call("input.click", c);
    };
    // The player's first hero, -1 without heroes.
    const auto firstHero = [&]() -> int {
        const Json players = game.Call("game.players");
        if (const Json* list = players.Find("players"))
            for (const Json& p : list->Elements())
                if (p.Find("human")->AsBool() && p.Find("heroes")->Size()) return int(p.Find("heroes")->At(0).AsInt());
        return -1;
    };
    constexpr int kMostHeroes = 8;
    for (int i = 0; i < kMostHeroes && firstHero() >= 0; ++i) {
        Json hero = Json::Object();
        hero["hero"] = firstHero();
        // Refused while the map pauses between two frames of its animation: asked again.
        Json refused;
        for (int k = 0; k < 100; ++k) {
            refused = Json();
            game.Call("play.select", hero, &refused);
            if (!refused.Find("code")) break;
            Sleep(100);
        }
        // Enter opens the hero's window; as in the original the first one may only lift the hero off his cell.
        bool open = false;
        for (int k = 0; k < 3 && !open; ++k) {
            if (k) key("enter");
            open = wait("HeroScreen", true, 15);
        }
        if (!open) break;
        constexpr int kDismiss = 0x81;  // the hero screen's button
        Json button = Json::Object();
        button["widget"] = kDismiss;
        game.Call("play.click", button);
        if (!wait("DialogBox", true)) break;
        key("enter");
        if (!wait("AdvWindow", true)) break;
    }
    Check(firstHero() < 0, "every hero dismissed");
    key("s");
    Check(wait("AdvWindow", false), "S: the save window");
    Check(enterUntil("AdvWindow"), "saved");
    key("l");
    Check(wait("DialogBox", true), "L: leave this game?");
    Check(enterUntil("GameTypeWindow"), "L: the menu of the kinds of games");
    click(640, 70);  // Single Scenario
    Check(wait("LobbyWindow", true), "the load window");
    // The list by name: the autosave (with HD Mod the map's folder above it), then this save.
    constexpr int kFirstRow = 134, kRowStep = 25;
    click(200, kFirstRow + kRowStep * (hd ? 2 : 1));
    click(510, 553);  // Load
    const Json date = wait("AdvWindow", true) ? game.Call("game.date") : Json();
    Check(date.Find("dayNumber") && date.Find("running")->AsBool() && date.Find("dayNumber")->AsInt() == 2 && firstHero() < 0, "the save loaded");
    const std::string png = (work / "loaded.png").string();
    Json shot = Json::Object();
    shot["path"] = png;
    game.Call("ui.screenshot", shot);
    // The PNG is stored, not packed: the lines' bytes lie in the file as they are. The middle of the map's lines.
    constexpr size_t kHeader = 48, kLine = 800 * 3 + 1, kFrom = 150, kTo = 450, kLeft = 100 * 3, kRight = 500 * 3;
    std::ifstream f(png, std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    size_t lit = 0;
    for (size_t y = kFrom; y < kTo; ++y)
        for (size_t x = kLeft; x < kRight; ++x) {
            const size_t at = kHeader + y * kLine + x;
            lit += at < bytes.size() && bytes[at] != 0;
        }
    constexpr size_t kSome = 20000;  // of 360000: the town and the land around it
    Check(lit > kSome, "the map is drawn for a player without heroes (" + std::to_string(lit) + " lit bytes)");
}

int Run(const std::string& gameExe, const std::string& mcpExe, bool hd) {
    const std::string gameDir = test::OriginalDir();
    if (gameDir.empty() || !fs::exists(fs::path(gameDir) / "Data" / "H3bitmap.lod")) {
        std::printf("SKIP: no game data (H3_ORIGINAL_DIR)\n");
        return 77;
    }
    std::string exe;
    if (const char* e = std::getenv("H3_GOG_EXE")) exe = e;
#ifdef H3_GOG_EXE
    if (exe.empty()) exe = H3_GOG_EXE;
#endif
    if (exe.empty() || !fs::exists(exe)) {
        std::printf("SKIP: no reference exe (H3_GOG_EXE)\n");
        return 77;
    }
    // The player starts there with a hero at the town's gate. The installation may keep its maps in folders.
    const std::string map = "Elbow Room.h3m";
    fs::path mapFile;
    std::error_code walk;
    for (fs::recursive_directory_iterator it(fs::path(gameDir) / "Maps", fs::directory_options::skip_permission_denied, walk), end;
         !walk && it != end && mapFile.empty(); it.increment(walk))
        if (it->path().filename() == fs::path(map)) mapFile = it->path();
    if (mapFile.empty()) {
        std::printf("SKIP: no test map %s\n", map.c_str());
        return 77;
    }
    std::error_code ec;
    const fs::path work = fs::temp_directory_path(ec) / test::TempName("h3_control_smoke");
    fs::remove_all(work, ec);
    fs::create_directories(work / "Games", ec);
    fs::create_directories(work / "Maps", ec);
    fs::copy_file(mapFile, work / "Maps" / map, ec);
    if (hd) {  // the HD group on, its shipped values
        fs::create_directories(work / "H3SOD_Data", ec);
        std::ofstream(work / "H3SOD_Data" / "h3_mod.ini") << "[Mod.hd]\nSettingsVersion=1\nPreset=hd\nEnabled=1\nValues=all\n"
               "[Mod.hd.Rules]\nSettingsVersion=1\nPreset=hd\nValues=all\n";
    }
    const std::string script = (work / "script.txt").string();
    {
        // The main menu's New Game, Single Scenario, then Begin with the lobby's defaults on --map.
        std::ofstream s(script);
        s << "wait 1500\nclick 620 70\nwait 800\nclick 650 70\nwait 2500\nclick 495 553\n";
    }
    const std::string log = (work / "game.log").string();
    const std::string pipe = test::TempName("h3_control_smoke");
    const std::string args = Quote(gameExe) + " --game " + Quote(gameDir) + " --exe " + Quote(exe) + " --user " +
                             Quote(work.string()) + " --maps " + Quote((work / "Maps").string()) + " --map " + Quote(map) + " --script " + Quote(script) +
                             " --hidden --nosound --log " + Quote(log) + " --time-limit 480000 --control " + pipe;
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    PROCESS_INFORMATION gp{};
    if (!Start(args, gp)) {
        std::printf("FAIL: cannot start %s\n", gameExe.c_str());
        return 1;
    }
    std::printf("h3_game pid %lu, pipe %s\n", gp.dwProcessId, pipe.c_str());
    const auto t0 = std::chrono::steady_clock::now();
    auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };

    Game game(pipe);
    bool connected = game.Connect();
    Check(connected, "connected to the pipe");
    if (connected) {
        // The version, then the main menu until the scripted clicks start the game.
        const Json v = game.Call("api.version");
        Check(v.Find("version") && v.Find("version")->AsInt() == 1, "api.version 1");
        Json screen;
        bool inGame = false;
        int keys = 0;
        while (seconds() < 180) {
            screen = game.Call("ui.screen");
            if (screen.IsNull()) break;
            const std::string phase = screen.Find("phase") ? screen.Find("phase")->AsString() : "";
            const bool waiting = screen.Find("waitingForInput")->AsBool() && screen.Find("inputQueued")->AsInt() == 0;
            bool dialog = false;
            for (const Json& w : screen.Find("windows")->Elements())
                dialog = dialog || w.Find("class")->AsString() == "h3::ui::DialogBox";
            if (screen.Find("screen")->AsString() == "adventure" && phase.compare(0, 6, "human ") == 0 && waiting &&
                !dialog) {
                inGame = true;
                break;
            }
            // The map's start message (and any box before the turn): answered with Enter, as a player would.
            if (screen.Find("gameRunning")->AsBool() && waiting && dialog && keys < 10) {
                Json k = Json::Object();
                k["key"] = "enter";
                const Json queued = game.Call("input.key", k);
                Check(queued.Find("queued") != nullptr, "input.key enter on " + phase + "'s dialog");
                ++keys;
            }
            Sleep(500);
        }
        Check(inGame, "the game reached a human turn on the adventure screen (" + screen.Dump() + ")");
        if (inGame) {
            Check(screen.Find("windows")->Size() >= 1, "ui.screen lists windows");
            const Json date = game.Call("game.date");
            Check(date.Find("running") && date.Find("running")->AsBool() && date.Find("dayNumber")->AsInt() == 1,
                  "game.date: day 1 (" + date.Dump() + ")");
            const Json players = game.Call("game.players");
            int humans = 0;
            if (const Json* list = players.Find("players"))
                for (const Json& p : list->Elements()) humans += p.Find("human")->AsBool() ? 1 : 0;
            Check(players.Find("players") && players.Find("players")->Size() == 8 && humans >= 1,
                  "game.players: 8 players, a human");
            const Json mapInfo = game.Call("map.info");
            const int size = mapInfo.Find("size") ? int(mapInfo.Find("size")->AsInt()) : 0;
            Check(size >= 36, "map.info: size " + std::to_string(size));
            const Json heroes = game.Call("game.heroes");
            const Json* hl = heroes.Find("heroes");
            Check(hl && hl->Size() >= 1, "game.heroes: the players' heroes");
            if (hl && hl->Size()) {
                const int id = int(hl->At(0).Find("id")->AsInt());
                Json p = Json::Object();
                p["id"] = id;
                const Json hero = game.Call("game.hero", p);
                const Json* pos = hero.Find("position");
                Check(pos && pos->At(0).AsInt() >= 0 && pos->At(0).AsInt() < size && hero.Find("primary") &&
                          hero.Find("army")->Size() >= 1,
                      "game.hero " + std::to_string(id) + ": position, skills, army");
                // The hero's cell names it.
                if (pos) {
                    Json c = Json::Object();
                    c["x"] = pos->At(0).AsInt();
                    c["y"] = pos->At(1).AsInt();
                    c["z"] = pos->At(2).AsInt();
                    c["w"] = 1;
                    c["h"] = 1;
                    // The selected hero is lifted off its cell (mobilizeCurrHero); the rectangle's hero list names it.
                    const Json cell = game.Call("map.cells", c);
                    const Json* here = cell.Find("heroes");
                    Check(here && here->Size() == 1 && here->At(0).Find("id")->AsInt() == id,
                          "map.cells: the hero in its cell's rectangle (" + cell.Dump() + ")");
                }
            }
            Json rect = Json::Object();
            rect["x"] = 0;
            rect["y"] = 0;
            rect["w"] = 8;
            rect["h"] = 4;
            const Json cells = game.Call("map.cells", rect);
            Check(cells.Find("rows") && cells.Find("rows")->Size() == 4 && cells.Find("rows")->At(0).Size() == 8,
                  "map.cells: an 8x4 rectangle");
            Json err;
            Json tooBig = Json::Object();
            tooBig["x"] = 0;
            tooBig["y"] = 0;
            tooBig["z"] = 1;
            const bool underground = mapInfo.Find("underground") && mapInfo.Find("underground")->AsBool();
            game.Call("map.cells", tooBig, &err);
            Check(underground || (err.Find("code") && err.Find("code")->AsInt() == -32602),
                  "map.cells: no underground level refused");
            const Json objects = game.Call("map.objects");
            Check(objects.Find("objects") && objects.Find("objects")->Size() >= 1, "map.objects: the surface's objects");
            const Json towns = game.Call("game.towns");
            if (towns.Find("towns") && towns.Find("towns")->Size()) {
                Json p = Json::Object();
                p["id"] = towns.Find("towns")->At(0).Find("id")->AsInt();
                const Json town = game.Call("game.town", p);
                Check(town.Find("built") && town.Find("built")->Size() >= 1 && town.Find("recruits")->Size() == 14,
                      "game.town: buildings and recruits");
            }
            const std::string png = (work / "shot.png").string();
            Json shot = Json::Object();
            shot["path"] = png;
            const Json s = game.Call("ui.screenshot", shot);
            std::ifstream f(png, std::ios::binary);
            char sig[4] = {};
            f.read(sig, 4);
            Check(s.Find("bytes") && fs::file_size(png, ec) > 800 * 600 * 3 && sig[1] == 'P' && sig[2] == 'N',
                  "ui.screenshot: a PNG of the frame");
            const Json events = game.Call("events.poll");
            bool started = false, turn = false;
            if (const Json* list = events.Find("events"))
                for (const Json& e : list->Elements()) {
                    started = started || e.Find("type")->AsString() == "game_started";
                    turn = turn || e.Find("type")->AsString() == "turn_started";
                }
            Check(started && turn, "events.poll: game_started and turn_started");
            Json bad = Json::Object();
            bad["id"] = 9999;
            game.Call("game.hero", bad, &err);
            Check(err.Find("code") && err.Find("code")->AsInt() == -32602, "game.hero 9999 refused");

            CheckTownLeft(game);

            // End Turn as a player presses it; the confirmation (heroes can still move) answered with Enter; the
            // computers play; the human's next turn comes on day 2.
            const uint64_t since = uint64_t(events.Find("next")->AsInt());
            // Refused (-32001) while the map pauses between two frames of its animation: asked again, as a client would.
            constexpr int kTries = 300, kPauseMs = 100;
            Json end, busy;
            for (int i = 0; i < kTries; ++i) {
                busy = Json();
                end = game.Call("game.end_turn", Json::Object(), &busy);
                if (!busy.Find("code") || busy.Find("code")->AsInt() != -32001) break;
                Sleep(kPauseMs);
            }
            Check(end.Find("queued") != nullptr, "game.end_turn queued");
            Json err2;
            game.Call("game.end_turn", Json::Object(), &err2);
            Check(err2.Find("code") && err2.Find("code")->AsInt() == -32001, "a second game.end_turn refused");
            bool day2 = false;
            const double endStart = seconds();
            while (!day2 && seconds() - endStart < 150) {
                const Json sc = game.Call("ui.screen");
                if (sc.IsNull()) break;
                const std::string phase = sc.Find("phase")->AsString();
                const bool waiting = sc.Find("waitingForInput")->AsBool() && sc.Find("inputQueued")->AsInt() == 0;
                bool dialog = false;
                for (const Json& w : sc.Find("windows")->Elements())
                    dialog = dialog || w.Find("class")->AsString() == "h3::ui::DialogBox";
                if (waiting && dialog) {
                    Json k = Json::Object();
                    k["key"] = "enter";
                    game.Call("input.key", k);
                }
                const Json d2 = game.Call("game.date");
                day2 = d2.Find("dayNumber") && d2.Find("dayNumber")->AsInt() == 2 && phase.compare(0, 6, "human ") == 0;
                Sleep(500);
            }
            Check(day2, "the human's turn again on day 2 after game.end_turn");
            Json poll = Json::Object();
            poll["since"] = static_cast<long long>(since);
            poll["max"] = 1000;
            const Json later = game.Call("events.poll", poll);
            bool computer = false, dayStarted = false;
            if (const Json* list = later.Find("events"))
                for (const Json& e : list->Elements()) {
                    const std::string type = e.Find("type")->AsString();
                    computer = computer || (type == "turn_started" &&
                                            e.Find("data")->Find("kind")->AsString() == "computer");
                    dayStarted = dayStarted || type == "day_started";
                }
            Check(computer && dayStarted, "events.poll: the computers' turns and day 2");
            CheckMapWithoutHeroes(game, work, hd);
        }
        game.Disconnect();
    }

    // h3_mcp on the same game: initialize, the tool list, a query, then the quit.
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE inRead = nullptr, inWrite = nullptr, outRead = nullptr, outWrite = nullptr;
    CreatePipe(&inRead, &inWrite, &sa, 0);
    CreatePipe(&outRead, &outWrite, &sa, 0);
    SetHandleInformation(inWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
    PROCESS_INFORMATION mp{};
    const bool mcpStarted = Start(Quote(mcpExe) + " --pipe " + pipe, mp, inRead, outWrite);
    CloseHandle(inRead);
    CloseHandle(outWrite);
    Check(mcpStarted, "h3_mcp started");
    if (mcpStarted) {
        const std::string input =
            R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"smoke","version":"1"}}})"
            "\n"
            R"({"jsonrpc":"2.0","method":"notifications/initialized"})"
            "\n"
            R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})"
            "\n"
            R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"h3_game_date","arguments":{}}})"
            "\n"
            R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"h3_app_quit","arguments":{}}})"
            "\n";
        DWORD written = 0;
        WriteFile(inWrite, input.data(), DWORD(input.size()), &written, nullptr);
        CloseHandle(inWrite);
        inWrite = nullptr;
        std::string out;
        char buf[4096];
        DWORD got = 0;
        while (ReadFile(outRead, buf, sizeof buf, &got, nullptr) && got) out.append(buf, got);
        WaitForSingleObject(mp.hProcess, 10000);
        std::vector<Json> replies;
        for (size_t a = 0, b; (b = out.find('\n', a)) != std::string::npos; a = b + 1)
            if (std::optional<Json> j = Json::Parse(out.substr(a, b - a))) replies.push_back(*j);
        Check(replies.size() == 4, "h3_mcp: four answers (the notification has none): " + std::to_string(replies.size()));
        if (replies.size() == 4) {
            Check(replies[0].Find("result") && replies[0].Find("result")->Find("serverInfo"), "h3_mcp initialize");
            Check(replies[1].Find("result") && replies[1].Find("result")->Find("tools")->Size() >= 20,
                  "h3_mcp tools/list");
            const Json* r3 = replies[2].Find("result");
            Check(r3 && !r3->Find("isError")->AsBool() && r3->Find("structuredContent") &&
                      r3->Find("structuredContent")->Find("running")->AsBool(),
                  "h3_mcp h3_game_date: " + (r3 ? r3->Dump() : std::string("-")));
            const Json* r4 = replies[3].Find("result");
            Check(r4 && !r4->Find("isError")->AsBool(), "h3_mcp h3_app_quit");
        }
        CloseHandle(mp.hProcess);
        CloseHandle(mp.hThread);
    }
    if (inWrite) CloseHandle(inWrite);
    CloseHandle(outRead);

    // The game closes by itself after the quit; otherwise it is killed (this process's own child only).
    const bool exited = WaitForSingleObject(gp.hProcess, 30000) == WAIT_OBJECT_0;
    Check(exited, "h3_game exited after h3_app_quit");
    if (!exited) {
        TerminateProcess(gp.hProcess, 1);
        WaitForSingleObject(gp.hProcess, 10000);
    }
    CloseHandle(gp.hProcess);
    CloseHandle(gp.hThread);
    std::string logText;
    {
        std::ifstream l(log);
        logText.assign(std::istreambuf_iterator<char>(l), std::istreambuf_iterator<char>());
    }
    Check(logText.find("the control API serves") != std::string::npos, "the log names the pipe");
    Check(logText.find("crash:") == std::string::npos, "no crash in the log");
    // The loading bar's last picture is full: 11 segments of the new map, 9 of advManager::open.
    Check(logText.find("advManager::open: the loading bar at 20\n") != std::string::npos ||
              logText.find("advManager::open: the loading bar at 20\r") != std::string::npos,
          "the loading bar is full when the adventure opens");
    if (failures) std::printf("--- game log ---\n%s\n", logText.c_str());
    std::printf("%.1f s\n", seconds());
    if (!failures) fs::remove_all(work, ec);
    return failures ? 1 : 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: h3_control_smoke <h3_game.exe> <h3_mcp.exe> [--hd]\n");
        return 2;
    }
    const int r = Run(argv[1], argv[2], argc > 3 && std::string(argv[3]) == "--hd");
    std::printf(r == 0 ? "PASSED\n" : r == 77 ? "SKIPPED\n" : "FAILED\n");
    return r;
}
