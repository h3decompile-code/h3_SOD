// Block B0 part 3 in play (re/notes/hd_mod.md "Block B0"): HD.UI.AdvMgr.SkipMapMsgs shows a visit's message in the
// status bar. h3_game is started hidden with --control on a test map twice, the HD Mod group switched on in
// h3_mod.ini, once with skipMapMessages off and once on. On the human's first turn the current hero walks (two clicks
// on the map, as a player does) to the nearest object of a kind whose visit shows a message box (a campfire, a
// windmill, a lean-to, ...: the entrance cell from map.cells):
//   off  the visit opens a message box (ui.screen lists a h3::ui::DialogBox) and the log has no HD status line;
//   on   no message box opens and the log has "HD status line" (the app's VisitWorld::hdStatus).
//
//   h3_hd_status_smoke <h3_game.exe>
//
// Exit 0 passed, 1 failed, 77 skipped (no game data, or no such object in reach on the test maps). The game runs at
// Idle priority with H3_AV_MUTE=1 and is killed by its own process handle (never by name) when it runs out of time.
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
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

std::string ReadText(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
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
    Json Call(const std::string& method, const Json& params = Json::Object()) {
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
            std::printf("  %s: error %s\n", method.c_str(), e->Dump().c_str());
            return Json();
        }
        return r->Find("result") ? *r->Find("result") : Json();
    }

private:
    std::string pipe_;
    app::control::PipeClient client_;
    int id_ = 0;
};

// The object kinds whose human visit shows a message box at one of HD's hooked call sites (adv/object_visit*.cpp
// Visit::MapMessage) without a question first.
const int kTargets[] = {12 /* campfire */, 22 /* corpse */, 39 /* lean-to */, 55 /* mystical garden */,
                        86 /* shipwreck survivor */, 105 /* wagon */, 109 /* water wheel */, 112 /* windmill */,
                        113 /* witch hut */, 88, 89, 90 /* shrines */, 49 /* magic well */, 61 /* star axis */,
                        100 /* learning stone */, 32 /* garden of revelation */, 51 /* mercenary camp */,
                        23 /* Marletto tower */};

struct Screen {
    bool ok = false, waiting = false, dialog = false, humanTurn = false;
    std::string dump;
};

Screen ReadScreen(Game& game) {
    Screen s;
    const Json screen = game.Call("ui.screen");
    if (screen.IsNull()) return s;
    s.ok = true;
    s.dump = screen.Dump();
    const std::string phase = screen.Find("phase") ? screen.Find("phase")->AsString() : "";
    s.waiting = screen.Find("waitingForInput")->AsBool() && screen.Find("inputQueued")->AsInt() == 0;
    for (const Json& w : screen.Find("windows")->Elements())
        s.dialog = s.dialog || w.Find("class")->AsString() == "h3::ui::DialogBox";
    s.humanTurn = screen.Find("screen")->AsString() == "adventure" && phase.compare(0, 6, "human ") == 0;
    return s;
}

struct VisitResult {
    bool started = false, reachedTurn = false, visited = false, dialog = false;
    int type = -1;
    std::string log;
};

// One game: the human's first turn, the walk to the nearest target, what the visit showed.
VisitResult RunVisit(const std::string& gameExe, const std::string& gameDir, const std::string& exe, const fs::path& work,
                     const std::string& map, const std::string& iniText) {
    VisitResult result;
    std::error_code ec;
    fs::create_directories(work / "H3SOD_Data", ec);
    fs::create_directories(work / "Mods", ec);
    {
        std::ofstream ini(work / "H3SOD_Data" / "h3_mod.ini");
        ini << iniText;
    }
    const std::string script = (work / "script.txt").string();
    {
        std::ofstream s(script);
        s << "wait 1500\nclick 620 70\nwait 800\nclick 650 70\nwait 2500\nclick 495 553\n";
    }
    const std::string log = (work / "game.log").string();
    const std::string pipe = test::TempName("h3_hd_status_smoke");
    const std::string args = Quote(gameExe) + " --game " + Quote(gameDir) + " --exe " + Quote(exe) + " --user " +
                             Quote(work.string()) + " --mods " + Quote((work / "Mods").string()) + " --map " +
                             Quote(map) + " --script " + Quote(script) + " --hidden --nosound --log " + Quote(log) +
                             " --time-limit 240000 --control " + pipe;
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION gp{};
    std::vector<char> cl(args.begin(), args.end());
    cl.push_back(0);
    if (!CreateProcessA(nullptr, cl.data(), nullptr, nullptr, FALSE, IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW, nullptr,
                        nullptr, &si, &gp)) {
        std::printf("  cannot start %s\n", gameExe.c_str());
        return result;
    }
    result.started = true;
    const auto t0 = std::chrono::steady_clock::now();
    auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    Game game(pipe);
    if (game.Connect()) {
        // the menus, then the map's start message(s) answered with Enter
        int keys = 0;
        while (seconds() < 180) {
            const Screen s = ReadScreen(game);
            if (!s.ok) break;
            if (s.humanTurn && s.waiting && !s.dialog) {
                result.reachedTurn = true;
                break;
            }
            if (s.waiting && s.dialog && keys < 10) {
                Json k = Json::Object();
                k["key"] = "enter";
                game.Call("input.key", k);
                ++keys;
            }
            Sleep(500);
        }
        if (result.reachedTurn) {
            const Json players = game.Call("game.players");
            const int current = players.Find("currentPlayer") ? int(players.Find("currentPlayer")->AsInt()) : -1;
            int heroId = -1;
            if (const Json* list = players.Find("players"))
                for (const Json& p : list->Elements())
                    if (p.Find("player")->AsInt() == current) heroId = int(p.Find("currentHero")->AsInt());
            Json hp = Json::Object();
            hp["id"] = heroId;
            const Json hero = heroId >= 0 ? game.Call("game.hero", hp) : Json();
            const Json* pos = hero.IsNull() ? nullptr : hero.Find("position");
            if (pos) {
                const int hx = int(pos->At(0).AsInt()), hy = int(pos->At(1).AsInt()), hz = int(pos->At(2).AsInt());
                // the cells the 800x600 view shows around the centred hero: dx -9..8, dy -8..8
                Json rect = Json::Object();
                const int x0 = std::max(0, hx - 9), y0 = std::max(0, hy - 8);
                rect["x"] = x0, rect["y"] = y0, rect["z"] = hz, rect["w"] = hx + 9 - x0, rect["h"] = hy + 9 - y0;
                const Json cells = game.Call("map.cells", rect);
                struct Target {
                    int d, x, y, type;
                };
                std::vector<Target> targets;
                if (const Json* rows = cells.Find("rows"))
                    for (int r = 0; r < int(rows->Size()); ++r)
                        for (int c = 0; c < int(rows->At(r).Size()); ++c) {
                            const Json& cell = rows->At(r).At(c);
                            const Json* t = cell.Find("objectType");
                            if (!t || !(cell.Find("flags")->AsInt() & 0x1000)) continue;
                            const int type = int(t->AsInt());
                            if (std::find(std::begin(kTargets), std::end(kTargets), type) == std::end(kTargets)) continue;
                            const int x = x0 + c, y = y0 + r;
                            targets.push_back({std::max(std::abs(x - hx), std::abs(y - hy)), x, y, type});
                        }
                std::sort(targets.begin(), targets.end(), [](const Target& a, const Target& b) { return a.d < b.d; });
                for (size_t k = 0; k < targets.size() && k < 4 && !result.visited; ++k) {
                    const Target& t = targets[k];
                    const int sx = (t.x - hx + 9) * 32 + 16, sy = (t.y - hy + 8) * 32 + 16;
                    if (sx < 8 || sx >= 600 || sy < 8 || sy >= 552) continue;
                    std::printf("  target: object type %d at (%d, %d), hero at (%d, %d), screen (%d, %d)\n", t.type,
                                t.x, t.y, hx, hy, sx, sy);
                    Json click = Json::Object();
                    click["x"] = sx, click["y"] = sy;
                    game.Call("input.click", click);
                    Json wait = Json::Object();
                    wait["ms"] = 600;
                    game.Call("input.wait", wait);
                    game.Call("input.click", click);
                    // the walk and the visit: until the game waits again
                    Sleep(1500);
                    Screen s;
                    while (seconds() < 230) {
                        s = ReadScreen(game);
                        if (!s.ok || s.waiting) break;
                        Sleep(300);
                    }
                    const Json after = game.Call("game.hero", hp);
                    const Json* np = after.IsNull() ? nullptr : after.Find("position");
                    const bool moved = np && (np->At(0).AsInt() != hx || np->At(1).AsInt() != hy);
                    if (!moved && !s.dialog) continue;  // not reached: the next one
                    result.visited = true;
                    result.dialog = s.dialog;
                    result.type = t.type;
                    if (s.dialog) {
                        Json key = Json::Object();
                        key["key"] = "enter";
                        game.Call("input.key", key);
                        Sleep(800);
                    }
                }
            }
        }
        game.Call("app.quit");
    }
    if (WaitForSingleObject(gp.hProcess, 30000) != WAIT_OBJECT_0) {
        TerminateProcess(gp.hProcess, 1);
        WaitForSingleObject(gp.hProcess, 10000);
    }
    CloseHandle(gp.hProcess);
    CloseHandle(gp.hThread);
    result.log = ReadText(log);
    return result;
}

bool Has(const std::string& text, const std::string& what) { return text.find(what) != std::string::npos; }

int Run(const std::string& gameExe) {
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
    const char* env = std::getenv("H3_HD_STATUS_MAP");
    const std::string map = env && *env ? env : "A Hard Journey.h3m";
    if (!fs::exists(fs::path(gameDir) / "Maps" / map)) {
        std::printf("SKIP: no test map %s\n", map.c_str());
        return 77;
    }
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_hd_status_smoke");
    fs::remove_all(root, ec);
    const std::string hd = "[Mod.hd]\nEnabled=1\n[Mod.hd.Rules]\nPreset=hd\nskipMapMessages=";
    std::vector<std::string> logs;
    const VisitResult off = RunVisit(gameExe, gameDir, exe, root / "off", map, hd + "0\n");
    logs.push_back(off.log);
    Check(off.reachedTurn, "off: the human's turn");
    if (off.reachedTurn && !off.visited) {
        std::printf("SKIP: no target object reached on %s\n", map.c_str());
        fs::remove_all(root, ec);
        return 77;
    }
    Check(off.visited && off.dialog, "off: the visit (object type " + std::to_string(off.type) + ") opened a message box");
    Check(!Has(off.log, "HD status line"), "off: no HD status line");
    const VisitResult on = RunVisit(gameExe, gameDir, exe, root / "on", map, hd + "1\n");
    logs.push_back(on.log);
    Check(on.reachedTurn, "on: the human's turn");
    Check(on.visited && !on.dialog, "on: the visit (object type " + std::to_string(on.type) + ") opened no message box");
    Check(Has(on.log, "HD status line"), "on: the log has the HD status line");
    for (const std::string& l : logs)
        if (Has(l, "crash:")) Check(false, "a crash in a log");
    if (failures)
        for (const std::string& l : logs) std::printf("--- game log ---\n%s\n", l.c_str());
    if (!failures) fs::remove_all(root, ec);
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: h3_hd_status_smoke <h3_game.exe>\n");
        return 2;
    }
    const int r = Run(argv[1]);
    std::printf(r == 0 ? "PASSED\n" : r == 77 ? "SKIPPED\n" : "FAILED\n");
    return r;
}
