// Block C1 in play (docs/hires-layout.md section 4): the screen's size changes only the picture. h3_game is started
// hidden with --control on a test map at 800x600 (twice), 1024x768 and 1707x1067 with one seed; the human ends the turn
// a few times. The generator's draws (--rng-trace: kind, range, result, the drawing code) and the autosaves must be the
// same at every size, and with 32-bit pixels (docs/true32.md). The second run at 800x600 shows that the game itself repeats.
//
//   h3_layout_smoke <h3_game.exe>
//
// H3_LAYOUT_MAP, H3_LAYOUT_DAYS: another map, the number of turns (2). H3_LAYOUT_KEEP: a folder that keeps the runs'
// files and a screenshot of each. Exit 0 passed, 1 failed, 77 skipped (no game data). The games run at Idle priority
// with H3_AV_MUTE=1, two at a time, each killed by its own process handle when it runs out of time.
#include <windows.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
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

std::string ReadFile(const fs::path& path) {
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

struct Size {
    const char* name;
    int w, h;
    int colorDepth = 16;
    bool hd = false;  // with HD Mod's options: its pictures
};

struct Result {
    int turns = 0;       // turns ended
    std::string draws;   // the generator's trace
    std::vector<std::string> saves;  // the autosave after each turn
    std::string log;
    int darkCorner = -1;  // per cent of black in the resource bar's right end (-1: no picture)
};

// The share of (nearly) black pixels in the last cell of the bar at the screen's lower right corner, of a 24-bit BMP.
int DarkCorner(const fs::path& picture, int w, int h) {
    constexpr int kHeader = 54, kPixel = 3, kLeft = 44, kRight = 8, kTop = 20, kBottom = 8, kDark = 24;
    const std::string bmp = ReadFile(picture);
    const size_t row = size_t(w * kPixel + 3) / 4 * 4;
    if (bmp.size() < kHeader + row * size_t(h)) return -1;
    int dark = 0, all = 0;
    for (int y = h - kTop; y < h - kBottom; ++y)
        for (int x = w - kLeft; x < w - kRight; ++x) {
            const char* p = &bmp[kHeader + row * size_t(h - 1 - y) + size_t(x) * kPixel];  // (rows from the bottom)
            ++all;
            if (uint8_t(p[0]) < kDark && uint8_t(p[1]) < kDark && uint8_t(p[2]) < kDark) ++dark;
        }
    return dark * 100 / all;
}

// The autosave of a run's Games folder (its name is a text of the game's language).
std::string ReadAutosave(const fs::path& work) {
    std::error_code ec;
    for (const char* folder : {"games", "Games"})
        for (const fs::directory_entry& e : fs::directory_iterator(work / folder, ec))
            if (e.is_regular_file(ec)) return ReadFile(e.path());
    return "";
}

void Play(const std::string& gameExe, const std::string& gameDir, const std::string& exe, const fs::path& work,
          const std::string& map, const Size& size, int days, Result& result) {
    std::error_code ec;
    fs::create_directories(work / "H3SOD_Data", ec);
    fs::create_directories(work / "Mods", ec);
    if (size.hd) std::ofstream(work / "H3SOD_Data" / "h3_mod.ini") << "[Mod.hd]\nEnabled=1\nPreset=hd\nValues=all\n";
    const int cx = (size.w - 800) / 2, cy = (size.h - 600) / 2;
    const std::string script = (work / "script.txt").string();
    {
        // The menus stand in the middle of the screen.
        std::ofstream s(script);
        auto click = [&](int x, int y) { s << "click " << x + cx << " " << y + cy << "\n"; };
        s << "wait 1500\n";
        click(620, 70);
        s << "wait 800\n";
        click(650, 70);
        s << "wait 2500\n";
        click(495, 553);
    }
    const std::string log = (work / "game.log").string();
    const std::string pipe = test::TempName("h3_layout_smoke") + "_" + work.filename().string();
    const std::string args = Quote(gameExe) + " --game " + Quote(gameDir) + " --exe " + Quote(exe) + " --user " +
                             Quote(work.string()) + " --mods " + Quote((work / "Mods").string()) + " --map " +
                             Quote(map) + " --script " + Quote(script) + " --hidden --nosound --seed 1234 --log " +
                             Quote(log) + " --rng-trace " + Quote((work / "rng.txt").string()) + " --resolution " +
                             std::to_string(size.w) + "x" + std::to_string(size.h) + " --color-depth " + std::to_string(size.colorDepth) +
                             " --time-limit 280000 --control " + pipe;
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION gp{};
    std::vector<char> cl(args.begin(), args.end());
    cl.push_back(0);
    if (!CreateProcessA(nullptr, cl.data(), nullptr, nullptr, FALSE, IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW, nullptr,
                        nullptr, &si, &gp))
        return;
    const auto t0 = std::chrono::steady_clock::now();
    auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    Game game(pipe);
    if (game.Connect()) {
        auto key = [&](const char* name) {
            Json k = Json::Object();
            k["key"] = name;
            game.Call("input.key", k);
        };
        std::string ended;  // the date the last turn was ended on
        while (seconds() < 270) {
            const Screen s = ReadScreen(game);
            if (!s.ok) break;
            if (s.waiting && s.dialog) {
                key("enter");
            } else if (s.waiting && s.humanTurn) {
                const std::string date = game.Call("game.date").Dump();
                if (date != ended) {
                    if (!ended.empty()) {
                        ++result.turns;
                        result.saves.push_back(ReadAutosave(work));
                        if (result.turns == days) break;
                    }
                    ended = date;
                    key("e");
                }
            }
            Sleep(300);
        }
        Json shot = Json::Object();
        shot["path"] = (work / "screen.bmp").string();
        game.Call("ui.screenshot", shot);
        result.darkCorner = DarkCorner(work / "screen.bmp", size.w, size.h);
        game.Call("app.quit");
    }
    if (WaitForSingleObject(gp.hProcess, 30000) != WAIT_OBJECT_0) {
        TerminateProcess(gp.hProcess, 1);
        WaitForSingleObject(gp.hProcess, 10000);
    }
    CloseHandle(gp.hProcess);
    CloseHandle(gp.hThread);
    result.draws = ReadFile(work / "rng.txt");
    result.log = ReadFile(log);
}

// "" or the first line that differs.
std::string FirstDifference(const std::string& a, const std::string& b, int& lines) {
    size_t i = 0, j = 0;
    lines = 0;
    while (i < a.size() && j < b.size()) {
        const size_t ie = a.find('\n', i), je = b.find('\n', j);
        const std::string la = a.substr(i, ie - i), lb = b.substr(j, je - j);
        if (la != lb) return "line " + std::to_string(lines + 1) + ": '" + la + "' / '" + lb + "'";
        ++lines;
        if (ie == std::string::npos || je == std::string::npos) break;
        i = ie + 1, j = je + 1;
    }
    return a.size() == b.size() ? "" : "the lengths differ after line " + std::to_string(lines);
}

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
    const char* env = std::getenv("H3_LAYOUT_MAP");
    const std::string map = env && *env ? env : "A Hard Journey.h3m";
    if (!fs::exists(fs::path(gameDir) / "Maps" / map)) {
        std::printf("SKIP: no test map %s\n", map.c_str());
        return 77;
    }
    const char* daysText = std::getenv("H3_LAYOUT_DAYS");
    const int days = daysText && *daysText ? std::atoi(daysText) : 2;
    const char* keep = std::getenv("H3_LAYOUT_KEEP");
    std::error_code ec;
    const fs::path root = keep && *keep ? fs::path(keep) : fs::temp_directory_path(ec) / test::TempName("h3_layout_smoke");
    const Size sizes[] = {{"800x600", 800, 600}, {"800x600-again", 800, 600}, {"1024x768", 1024, 768}, {"1707x1067", 1707, 1067},
                          {"800x600x32", 800, 600, 32}, {"1707x1067x32", 1707, 1067, 32},
                          {"1024x768-hd", 1024, 768, 32, true}, {"1707x1067-hd", 1707, 1067, 32, true}};
    constexpr int kRuns = 8, kAtOnce = 2;
    Result results[kRuns];
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    for (int first = 0; first < kRuns; first += kAtOnce) {
        std::vector<std::thread> threads;
        for (int i = first; i < first + kAtOnce; ++i)
            threads.emplace_back([&, i] { Play(gameExe, gameDir, exe, root / sizes[i].name, map, sizes[i], days, results[i]); });
        for (std::thread& t : threads) t.join();
    }
    for (int i = 0; i < kRuns; ++i) {
        const Result& r = results[i];
        Check(r.turns == days, std::string(sizes[i].name) + ": " + std::to_string(r.turns) + " turns ended");
        Check(r.log.find("crash:") == std::string::npos, std::string(sizes[i].name) + ": no crash");
        // HD's empty place of its lobby's button right of the date was a black hole on the larger screens.
        Check(r.darkCorner >= 0 && r.darkCorner < 50,
              std::string(sizes[i].name) + ": the bar's right end is " + std::to_string(r.darkCorner) + "% black");
        if (!i || sizes[i].hd) continue;
        int lines = 0;
        const std::string d = FirstDifference(results[0].draws, r.draws, lines);
        Check(d.empty() && lines > 0, std::string(sizes[i].name) + ": the draws, " + std::to_string(lines) + " equal " + d);
        for (size_t k = 0; k < r.saves.size() && k < results[0].saves.size(); ++k)
            Check(!r.saves[k].empty() && r.saves[k] == results[0].saves[k],
                  std::string(sizes[i].name) + ": the autosave of turn " + std::to_string(k + 1) + ", " +
                      std::to_string(r.saves[k].size()) + " bytes");
    }
    if (failures)
        for (const Result& r : results) std::printf("--- game log ---\n%s\n", r.log.c_str());
    if (!failures && !keep) fs::remove_all(root, ec);
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: h3_layout_smoke <h3_game.exe>\n");
        return 2;
    }
    const int r = Run(fs::absolute(argv[1]).make_preferred().string());
    std::printf(r == 0 ? "PASSED\n" : r == 77 ? "SKIPPED\n" : "FAILED\n");
    return r;
}
