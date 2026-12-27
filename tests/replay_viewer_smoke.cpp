// The replay viewer (src/app/replay): h3_game is started hidden, a short game is played by a script and recorded, and
// the recording is then watched by the viewer's own test commands (Player::RunCommands).
//
//   record    a new game on "A Hard Journey": saved, a walk to the crystals, a chest, two days ended;
//   whole     played to its end: every recorded state met, nothing of the recording changed;
//   places    one action, a jump forward, a jump back (another process takes over): each time the state is the one the
//             recording has at that step; the camera and the whole map change nothing of it; a comment is kept;
//   pause     the panel made small and large, the camera moved, a hero and the kingdom's town opened and closed: the
//             same state and the same random numbers after each; then played to the end;
//   saves     the viewer started at every saved game of the recording (the player's, the computers' turns', its own
//             checkpoints) in a small and a large window, then played on: no difference, and no save given up for an
//             earlier one. The recording has a save made with a town selected: a load selects the first hero;
//   play on   from the middle: a saved game in the viewer's folder;
//   output    a window of Direct3D 11 at the full screen (scale 1.5), as a window, maximized, restored, after Alt+Enter and jumps, in one process and
//             through copies of it: the window's inside, the card's buffer and the game's picture agree, and what the buffer holds is the whole
//             picture. Alone: h3_replay_viewer_smoke <h3_game.exe> output;
//   differs   a recorded state is falsified: the viewer stops there and says so;
//   another build   the same, but another build recorded it: the wrong sum alone is not told; with a wrong generator the
//             viewer goes on from the next recorded state and comes to the same end.
//
//   h3_replay_viewer_smoke <h3_game.exe> [pause|output|windows|jumps|places]     only that part
//
// jumps: a run of its own, see WindowPart (H3_REPLAY_WINDOW: one case).
//
// pause: how long the pointer waits on a pause, see PausePart (needs a computer that is not busy).
// H3_REPLAY_SAMPLE: a recording to take instead of a fresh one (one with battles, say).
// Exit 0 passed, 1 failed, 77 skipped (no game data). Idle priority, H3_AV_MUTE=1, killed by its own handle.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <thread>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <windows.h>

#include "test.h"

#include "app/replay/store.h"
#include "h3/ui/layout.h"

namespace fs = std::filesystem;

namespace {

int failures = 0;
void Check(bool ok, const std::string& what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    std::fflush(stdout);
    if (!ok) ++failures;
}

std::string Quote(const std::string& s) { return "\"" + s + "\""; }
bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::string ReadText(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
void WriteText(const fs::path& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }

struct Game {
    std::string exe, dir, reference;
    // Set: the game is not hidden but on this desktop, which nobody sees; `look` is called while it runs.
    std::string desktop;
    std::function<void(DWORD process)> look;
    // One run in `work`; false: it did not end in time.
    bool Run(const fs::path& work, const std::string& more, DWORD limitMs) const {
        std::error_code ec;
        fs::create_directories(work / "Mods", ec);
        const std::string args = Quote(exe) + " --game " + Quote(dir) + " --exe " + Quote(reference) + " --user " +
                                 Quote(work.string()) + " --mods " + Quote((work / "Mods").string()) +
                                 (desktop.empty() ? " --hidden" : "") + " --nosound --log " + Quote((work / "game.log").string()) + " --time-limit " +
                                 std::to_string(limitMs) + " " + more;
        std::vector<char> cl(args.begin(), args.end());
        cl.push_back(0);
        STARTUPINFOA si{};
        si.cb = sizeof si;
        std::string on = desktop;
        if (!on.empty()) si.lpDesktop = on.data();
        PROCESS_INFORMATION p{};
        // The viewer's copies (a jump back) are in the job too: the last one is waited for, all are ended on a timeout.
        const HANDLE job = CreateJobObjectA(nullptr, nullptr);
        if (!CreateProcessA(nullptr, cl.data(), nullptr, nullptr, FALSE,
                            IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &si, &p))
            return false;
        AssignProcessToJobObject(job, p.hProcess);
        ResumeThread(p.hThread);
        const ULONGLONG until = GetTickCount64() + limitMs + 20000;
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION info{};
        do {
            Sleep(100);
            if (look) look(p.dwProcessId);
            QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &info, sizeof info, nullptr);
        } while (info.ActiveProcesses && GetTickCount64() < until);
        const bool ended = !info.ActiveProcesses;
        if (!ended) TerminateJobObject(job, 1);
        CloseHandle(p.hThread);
        CloseHandle(p.hProcess);
        CloseHandle(job);
        return ended;
    }
};

// The logs of the viewer and of the copies that took over.
std::string Logs(const fs::path& work) {
    std::string all;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(work, ec)) {
        const std::string name = e.path().filename().string();
        if (name.rfind("game.log", 0) == 0 && !Has(name, ".index")) all += ReadText(e.path());
    }
    return all;
}

// The recorded states by the step's number (from 1).
std::map<int, std::string> States(const fs::path& recording, int& steps, std::map<int, bool>& onMap) {
    std::map<int, std::string> all;
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(recording))
        if (e.path().filename().string().rfind("seg_", 0) == 0) files.push_back(e.path());
    std::sort(files.begin(), files.end());
    steps = 0;
    for (const fs::path& f : files) {
        std::istringstream in(ReadText(f));
        for (std::string line; std::getline(in, line);) {
            if (line.rfind("in ", 0) == 0) ++steps;
            if (line.rfind("at ", 0) != 0) continue;
            onMap[steps + 1] = line.rfind("at M1 ", 0) == 0;
            if (const size_t at = line.find(" state "); at != std::string::npos)
                all[steps + 1] = line.substr(at + 7, 16);
        }
    }
    return all;
}

// "replay: NAME step 5 place ... state XXXX rng ... trouble 0"
struct Said {
    int step = 0, trouble = -1, went = -1, others = -1;
    std::string state, rng, place, kept;
};
// The viewer goes on past a difference to another build's recording and says so; a test's recording is this build's, so there a way left (went) or
// another sum (others) is a failure wherever it is asked.
bool ofAnotherBuild = false;  // the cases that make such a recording
Said SaidAs(const std::string& logs, const std::string& name) {
    Said s;
    const size_t at = logs.find("replay: " + name + " step ");
    if (at == std::string::npos) return s;
    std::istringstream in(logs.substr(at, logs.find('\n', at) - at));
    for (std::string w; in >> w;) {
        if (w == "step") in >> s.step;
        if (w == "state") in >> s.state;
        if (w == "rng") in >> s.rng;
        if (w == "place") in >> s.place;
        if (w == "trouble") in >> s.trouble;
        if (w == "went") in >> s.went;
        if (w == "others") in >> s.others;
        if (w == "kept") in >> s.kept;
    }
    if (!ofAnotherBuild && (s.went != 0 || s.others != 0))
        Check(false, name + ": the way was left " + std::to_string(s.went) + " times, " + std::to_string(s.others) + " other sums");
    return s;
}

constexpr int kListColumn = 352;  // the list stands beside the game where the picture is wide enough
// "shot F.bmp" and "presented F.raw" of the same moment: the buffer is of the window's size and holds the whole of the picture (filter: nearest).
void CheckPresented(const std::string& logs, const fs::path& folder, const std::string& name, const std::string& mode, bool surface) {
    const std::string head = "presented " + (folder / (name + ".raw")).string() + ": ";
    const size_t at = logs.find(head);
    int cw = 0, ch = 0, bw = 0, bh = 0, gw = 0, gh = 0, pw = 0, ph = 0;
    char how[16] = "";
    const std::string line = at == std::string::npos ? "" : logs.substr(at + head.size(), logs.find('\n', at) - at - head.size());
    const bool told = std::sscanf(line.c_str(), "client %dx%d buffer %dx%d game %dx%d picture %dx%d %15s", &cw, &ch, &bw, &bh, &gw, &gh, &pw, &ph, how) == 9;
    Check(told && mode == how && cw == bw && ch == bh && (gw == pw || gw + kListColumn == pw) && gh == ph, "output: " + name + ": " + (line.empty() ? "not told" : line));
    if (!told || bw <= 0 || bh <= 0) return;
    // Bars only of a rounded pixel where the game draws for that window.
    const double sx = double(bw) / pw, sy = double(bh) / ph, scale = std::min(sx, sy);
    if (surface) Check(std::abs(sx - sy) < 0.01, "output: " + name + ": the picture has the window's shape");
    const std::string raw = ReadText(folder / (name + ".raw")), bmp = ReadText(folder / (name + ".bmp"));
    constexpr size_t kHead = 54;
    const size_t row = size_t(pw * 3 + 3) & ~size_t(3);
    if (raw.size() != size_t(bw) * size_t(bh) * 4 || bmp.size() < kHead + row * size_t(ph)) return Check(false, "output: " + name + ": the pictures are there");
    const double left = (bw - pw * scale) / 2, top = (bh - ph * scale) / 2;
    int same = 0, all = 0, bright = 0;
    for (int y = 0; y < ph; y += 3)
        for (int x = 0; x < pw; x += 3) {
            const int bx = std::min(bw - 1, int(left + (x + 0.5) * scale)), by = std::min(bh - 1, int(top + (y + 0.5) * scale));
            const auto* p = reinterpret_cast<const unsigned char*>(raw.data()) + (size_t(by) * size_t(bw) + size_t(bx)) * 4;
            const auto* q = reinterpret_cast<const unsigned char*>(bmp.data()) + kHead + size_t(ph - 1 - y) * row + size_t(x) * 3;
            ++all, bright += q[0] + q[1] + q[2] > 60;
            same += std::abs(p[0] - q[0]) < 9 && std::abs(p[1] - q[1]) < 9 && std::abs(p[2] - q[2]) < 9;
        }
    Check(bright > all / 10 && same > all * 97 / 100, "output: " + name + ": what is shown is the whole picture (" + std::to_string(100.0 * same / all) + " %)");
}

// --- the window over the jumps ---

// A window as it stands.
struct Stands {
    WINDOWPLACEMENT place{};
    RECT at{};
    LONG style = 0;
    bool visible = false;
    bool operator==(const Stands& o) const {
        return !std::memcmp(&at, &o.at, sizeof at) && style == o.style && visible == o.visible &&
               !std::memcmp(&place.rcNormalPosition, &o.place.rcNormalPosition, sizeof(RECT));
    }
};
Stands Of(HWND h) {
    Stands s;
    s.place.length = sizeof s.place;
    GetWindowPlacement(h, &s.place);
    GetWindowRect(h, &s.at);
    s.style = GetWindowLongA(h, GWL_STYLE);
    s.visible = IsWindowVisible(h) != 0;
    return s;
}

// How many pixels of two BMPs differ; -1: not two pictures of one size.
int Others(const fs::path& a, const fs::path& b) {
    const std::string x = ReadText(a), y = ReadText(b);
    constexpr size_t kHead = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    if (x.size() <= kHead || x.size() != y.size() || x.compare(0, kHead, y, 0, kHead)) return -1;
    int others = 0;
    for (size_t i = kHead; i + 2 < x.size(); i += 3) others += x.compare(i, 3, y, i, 3) != 0;
    return others;
}

std::string LineOf(const std::string& text, int number) {
    std::istringstream in(text);
    std::string line;
    for (int i = 0; i <= number; ++i)
        if (!std::getline(in, line)) return "";
    return line;
}

constexpr int kColumn = 352;  // the viewer's list beside the game, where the picture is wide enough
// The game of the size `surface` ("1148x1125") fills the picture `shown`, but for the viewer's column.
bool Fits(const std::string& surface, const std::string& shown) {
    int w = 0, h = 0, wide = 0, high = 0;
    if (std::sscanf(surface.c_str(), "%dx%d", &w, &h) != 2 || std::sscanf(shown.c_str(), "%dx%d", &wide, &high) != 2) return false;
    return h == high && (w == wide || w == wide - kColumn);
}

// window: a recording opened from the menu's tab "Replays" on a desktop of the test's own, in real windows: jumped back
// by copies of the program that take each other's place, as the window is and after a user made it another one. The
// picture is the window's own, scaled and with its bars, and is the same to the pixel each time the same step is shown;
// the menu's window stands as before when the viewer is closed.
void WindowPart(Game game, const fs::path& root, const fs::path& save, const fs::path& file, int steps) {
    SetEnvironmentVariableA("H3_NO_IME", "1");
    const std::string name = test::TempName("h3_replay_windows");
    const HDESK desk = CreateDesktopA(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk) return Check(false, "window: a desktop of its own");
    const HDESK was = GetThreadDesktop(GetCurrentThreadId());
    SetThreadDesktop(desk);  // the windows on it are asked by this thread
    const auto aware = reinterpret_cast<HANDLE(WINAPI*)(HANDLE)>(
        GetProcAddress(GetModuleHandleA("user32.dll"), "SetThreadDpiAwarenessContext"));
    if (aware) aware(HANDLE(-4));  // the monitor's own pixels, as the game
    const int mw = GetSystemMetrics(SM_CXSCREEN), mh = GetSystemMetrics(SM_CYSCREEN);
    game.desktop = name;
    struct Case {
        const char *name, *mode, *display, *depth;
        double scale;
        bool maximized;
    };
    const Case cases[] = {{"window at 1", "d3d11", "window", "32", 1, false},      {"window at 1.5", "gdi", "window", "16", 1.5, false},
                          {"maximized at 1.5", "d3d11", "window", "32", 1.5, true}, {"maximized gdi", "gdi", "window", "32", 1.5, true},
                          {"full at 1", "gdi", "full", "32", 1, false},            {"full at 1.5", "d3d11", "full", "16", 1.5, false},
                          {"full deep at 1.5", "d3d11", "full", "32", 1.5, false},
                          {"played on", "d3d11", "full", "32", 1.5, false}, {"played on in a window", "gdi", "window", "16", 1.5, false}};
    const char* const only = std::getenv("H3_REPLAY_WINDOW");
    // What the viewer does to the window between two jumps.
    const std::pair<const char*, const char*> changes[] = {{"started", ""},       {"sized", "size 1300 900"}, {"maximized", "max"},
                                                           {"full", "alt-enter"},      {"back", "alt-enter"},           {"smaller", "size 900 760"}};
    const int early = 3, late = std::max(early + 1, steps - 2);
    std::error_code ec;
    for (const Case& c : cases) {
        const std::string all = std::string("window: ") + c.name;
        if (only && !Has(c.name, only)) continue;
        const fs::path work = root / c.name;
        fs::create_directories(work / "games", ec);
        fs::create_directories(work / "H3SOD_Data" / "Replays", ec);
        fs::copy(save, work / "games", ec);
        fs::copy(file, work / "H3SOD_Data" / "Replays", ec);
        const int w = std::min(1500, mw - 100), h = std::min(1125, mh - 150);
        WriteText(work / "H3SOD_Data" / "h3_game.ini",
                  std::string("[Output]\nMode=") + c.mode + "\nDisplay=" + c.display + "\nWindowSize=" + std::to_string(w) + "x" +
                      std::to_string(h) + "\nWindowScale=" + (c.scale == 1 ? "1" : "1.5") + "\nFullScale=" + (c.scale == 1 ? "1" : "1.5") +
                      "\nColorDepth=" + c.depth + "\nFilter=bilinear-sharpen\nVSync=1\nSystemCursor=1\n");
        const auto shot = [&](const std::string& what, int n) { return work / (what + std::to_string(n) + ".bmp"); };
        // The list of actions first: it is part of the picture. Then the first step, by the program that was opened and by
        // the next one. The others are both by programs that came by a jump: how far the map's animations are at a step
        // depends on where the program began.
        const std::string late0 = "jump " + std::to_string(late) + "\n", early0 = "jump " + std::to_string(early) + "\n";
        std::string commands = "index\nwinshot " + shot("opened ", 0).string() + "\nnewprocess 1\n" + late0 +
                               "jump 1\nwinshot " + shot("opened ", 1).string() + "\n" + late0;
        const bool on = Has(c.name, "played on");  // the viewer plays on from there: the game's picture stays the viewer's
        for (const auto& [what, how] : changes) {
            if (on && *how) continue;
            if (*how) commands += std::string("window ") + how + "\nwait 300\n";
            for (int n = 0; n < 2; ++n)
                for (const auto& [step, where] : {std::pair(early, "early"), std::pair(late, "late")})
                    commands += "jump " + std::to_string(step) + "\nwinshot " + shot(std::string(what) + " " + where + " ", n).string() + "\n";
            // Played on, on the screen made for the window: the whole of it is shown.
            commands += "jump " + std::to_string(early) + "\nuntil action\nwinshot " + shot(std::string(what) + " played ", 0).string() + "\n";
        }
        // GDI draws into a window and, where it is not shown yet, into memory: the same picture.
        const bool gdi = !on && !std::strcmp(c.mode, "gdi");
        if (gdi)
            commands += "window size 1300 900\nwait 300\n" + early0 + "unseen " + (work / "seen ").string() + "\nwait 300\n";
        // The window changed while the next program is on its way: it is as the window is by then. While a copy loads it answers nothing, and the
        // window's own program waits for it with the change: a moment is given.
        const std::pair<const char*, const char*> late2[] = {{"meanwhile maximized", "max"}, {"meanwhile sized", "size 1300 900"}, {"meanwhile full", "alt-enter"},
                                                             {"meanwhile back", "alt-enter"}};
        // A full screen is neither maximized nor sized: it stays, and Alt+Enter leaves it and comes back.
        const bool fromFull = !std::strcmp(c.display, "full");
        const char* const stand[] = {fromFull ? ", full at " : ", maximized at ", fromFull ? ", full at " : " 1300x900, client",
                                     fromFull ? ", window at " : ", full at ", fromFull ? ", full at " : " 1300x900, client"};
        if (!on)
            for (const auto& [what, how] : late2)
                commands += late0 + early0 + "meanwhile " + how + "\nwait 500\nwinshot " + shot(std::string(what) + " ", 0).string() + "\n" + late0 + early0 +
                            "winshot " + shot(std::string(what) + " ", 1).string() + "\n";
        // The pointer after a way back stands at the last click before the step, as after the way there: by saves loaded in
        // the program, and by a new one for each step.
        const bool pointers = &c == cases;
        if (pointers) {
            const auto at = [&](const char* way, int n) { return "jump " + std::to_string(n) + "\nwinshot " + shot(way, n).string() + "\n"; };
            commands += "newprocess 0\njump 1\n";
            for (int n = 2; n < steps; ++n) commands += at("there ", n);
            for (int n = steps - 1; n > 1; --n) commands += at("loaded ", n);
            commands += "newprocess 1\njump " + std::to_string(steps) + "\n";
            for (int n = steps - 1; n > 1; --n) commands += at("back ", n);
        }
        // Played on after the viewer made the window another one in the viewer: it stays that one.
        const std::string left = std::string("jump 1\nwindow ") + (!std::strcmp(c.display, "full") ? "alt-enter" : "size 1300 900") +
                                 "\nwait 300\nwinshot " + shot("left ", 0).string() + "\nplayon\nwait 2500\nquit\n";
        WriteText(work / "commands.txt", commands + (on ? left : "quit\n"));
        // The window the menu has by then: its clicks are at the middle's 800x600.
        const bool full = !std::strcmp(c.display, "full");
        Stands before, after;
        bool asked = false;
        HWND menu = nullptr;
        SIZE inside{full ? mw : w, full ? mh : h};
        if (c.maximized) {  // as large as this desktop makes it: a window of the same frame asked first
            const HWND probe = CreateWindowA("STATIC", "", WS_OVERLAPPEDWINDOW, 0, 0, w, h, nullptr, nullptr, nullptr, nullptr);
            ShowWindow(probe, SW_MAXIMIZE);
            RECT r{};
            GetClientRect(probe, &r);
            inside = {r.right, r.bottom};
            DestroyWindow(probe);
        }
        const int dx = (int(inside.cx / c.scale + 0.5) - 800) / 2, dy = (int(inside.cy / c.scale + 0.5) - 600) / 2;
        const auto click = [&](int x, int y, int wait) {
            return "click " + std::to_string(x + dx) + " " + std::to_string(y + dy) + "\nwait " + std::to_string(wait) + "\n";
        };
        // Into the load window, to its tab "Replays", the first recording watched.
        WriteText(work / "script.txt", "wait 6000\n" + click(660, 190, 2500) + click(640, 70, 4000) + click(200, 134, 600) + click(296, 32, 1500) +
                                           click(495, 553, 3000) + "quit\n");
        std::pair<DWORD, HWND> found{0, nullptr};
        game.look = [&](DWORD process) {
            found.first = process;
            if (!found.second)
                EnumDesktopWindows(desk, [](HWND h, LPARAM p) -> BOOL {
                    auto& f = *reinterpret_cast<std::pair<DWORD, HWND>*>(p);
                    DWORD its = 0;
                    GetWindowThreadProcessId(h, &its);
                    if (its == f.first && IsWindowVisible(h) && (GetWindowLongA(h, GWL_STYLE) & WS_SYSMENU)) f.second = h;
                    return !f.second;
                }, LPARAM(&found));
            menu = found.second;
            if (!menu || !IsWindow(menu)) return;
            if (!asked && c.maximized) ShowWindowAsync(menu, SW_MAXIMIZE);
            const Stands now = Of(menu);
            const bool first = !asked;
            asked = true;
            if (first || !now.visible) return;
            if (!fs::exists(shot("opened ", 0))) before = now;
            else after = now;
        };
        Check(game.Run(work, "--viewer-commands " + Quote((work / "commands.txt").string()) + " --script " + Quote((work / "script.txt").string()), 900000),
              all + ": the game ran");
        Check(Has(Logs(work), "replays: back in the menu"), all + ": watched, back in the menu");
        // One window all the while: when the viewer is closed the menu has it as it was left there.
        const std::string leftIn = LineOf(ReadText(shot(on ? "left " : "meanwhile back ", on ? 0 : 1).string() + ".txt"), 0);
        const auto n = [](long v) { return std::to_string(v); };
        const std::string its = " at " + n(after.at.left) + "," + n(after.at.top) + " " + n(after.at.right - after.at.left) + "x" + n(after.at.bottom - after.at.top) + ",";
        Check(before.visible && after.visible && Has(leftIn, its), all + ": the menu's window stands as it was left in the viewer:" + its + " " + leftIn);
        std::map<std::string, bool> processes;
        std::string menuText = LineOf(ReadText(shot("opened ", 0).string() + ".txt"), 0);
        const int column = int(inside.cx / c.scale + 0.5) >= 800 + kColumn ? kColumn : 0;
        const std::string mode = std::string("output ") + c.mode, state = full ? ", full at " : c.maximized ? ", maximized at " : ", window at ",
                          client = "client " + std::to_string(inside.cx) + "x" + std::to_string(inside.cy) + ",",
                          surface = "surface " + std::to_string(int(inside.cx / c.scale + 0.5) - column) + "x" + std::to_string(int(inside.cy / c.scale + 0.5)) + ",";
        Check(Has(menuText, mode) && Has(menuText, state) && Has(menuText, client) && Has(menuText, surface) && Has(menuText, std::string(c.depth) + "-bit"),
              all + ": the viewer opens as the game's window is: " + menuText);
        {
            const int others = Others(shot("opened ", 0), shot("opened ", 1));
            Check(others == 0 && LineOf(ReadText(shot("opened ", 1).string() + ".txt"), 0) == menuText,
                  all + ": the first step as the viewer opened and after jumps (" + std::to_string(others) + " pixels differ)");
        }
        if (on) {
            const std::string log = ReadText(work / "H3SOD_Data" / "h3_replay_next.log"), key = "replay: the window goes on: ";
            const size_t at = log.find(key);
            const std::string said = at == std::string::npos ? "" : log.substr(at + key.size(), log.find_first_of("\r\n", at) - at - key.size());
            // All but the surface, which loses the viewer's column.
            const auto windowOf = [](const std::string& t) {
                const size_t from = t.find(", surface "), to = t.find("-bit");
                return from == std::string::npos || to == std::string::npos ? t : t.substr(0, from) + t.substr(to);
            };
            const std::string leftAs = LineOf(ReadText(shot("left ", 0).string() + ".txt"), 0);
            Check(!said.empty() && leftAs != menuText && windowOf(said) == windowOf(leftAs),
                  all + ": the window as the viewer left it, without the viewer: " + leftAs + (windowOf(said) == windowOf(leftAs) ? "" : " / " + said));
        }
        for (const auto& [what, how] : changes) {
            if (on && *how) continue;
            const std::string part = all + ", " + what;
            for (const char* const where : {"early", "late"}) {
                const fs::path a = shot(std::string(what) + " " + where + " ", 0), b = shot(std::string(what) + " " + where + " ", 1);
                const std::string x = ReadText(a.string() + ".txt"), y = ReadText(b.string() + ".txt");
                processes[LineOf(x, 1)] = processes[LineOf(y, 1)] = true;
                Check(!x.empty() && LineOf(x, 0) == LineOf(y, 0), part + ", " + where + ": the window after the jump: " + LineOf(x, 0) +
                                                                     (LineOf(x, 0) == LineOf(y, 0) ? "" : " / " + LineOf(y, 0)));
                const int others = Others(a, b);
                Check(others == 0, part + ", " + where + ": the same picture (" + std::to_string(others) + " pixels differ)");
                // Where the window is not too small for it, the screen is made for the window as it is now.
                int cw = 0, ch = 0, sw = 0, sh = 0;
                const std::string stood = LineOf(x, 0);
                const size_t inside = stood.find("client "), seen = stood.find("shown ");
                if (inside != std::string::npos && seen != std::string::npos && std::sscanf(stood.c_str() + inside, "client %dx%d", &cw, &ch) == 2 &&
                    std::sscanf(stood.c_str() + seen, "shown %dx%d", &sw, &sh) == 2 && cw / c.scale >= 800 && ch / c.scale >= 600)
                    Check(sw == int(cw / c.scale + 0.5) && sh == int(ch / c.scale + 0.5), part + ", " + where + ": the screen is of the window's size: " + stood);
            }
            const std::string played = LineOf(ReadText(shot(std::string(what) + " played ", 0).string() + ".txt"), 0);
            const auto size = [&](const char* key) {
                const size_t at = played.find(key);
                return at == std::string::npos ? std::string() : played.substr(at + std::strlen(key), played.find(',', at) - at - std::strlen(key));
            };
            Check(Fits(size("surface "), size("shown ")), part + ": the whole game is shown while it is played: " + size("surface ") + " in " + size("shown "));
        }
        for (int n = 2; pointers && n < steps; ++n) {
            const auto told = [&](const char* way) { return LineOf(ReadText(shot(way, n).string() + ".txt"), 2); };
            const std::string there = told("there "), back = told("back "), loaded = told("loaded ");
            Check(Has(there, "pointer ") && there == back && there == loaded, all + ": the pointer at the last click before step " + std::to_string(n) + ": " +
                                                                                  there + ", by a new program " + back + ", by a load " + loaded);
        }
        if (gdi) {
            const int others = Others(shot("seen ", 0), shot("seen ", 1));
            Check(others == 0, all + ": the same picture in the window and of a window not shown (" + std::to_string(others) + " pixels differ)");
        }
        for (size_t i = 0; !on && i < std::size(late2); ++i) {
            const fs::path a = shot(std::string(late2[i].first) + " ", 0), b = shot(std::string(late2[i].first) + " ", 1);
            const std::string x = LineOf(ReadText(a.string() + ".txt"), 0), y = LineOf(ReadText(b.string() + ".txt"), 0);
            const int others = Others(a, b);
            // The screen is made for the new window when the map stands already: its mills and flags are at another frame, no more.
            const auto pixels = int64_t(fs::file_size(a, ec) / 3);
            constexpr int kMost = 50;  // a fiftieth
            Check(Has(x, stand[i]) && x == y && others >= 0 && int64_t(others) * kMost < pixels, all + ", " + late2[i].first + ": " + x + (x == y ? "" : " / " + y) + " (" + std::to_string(others) + " pixels differ)");
        }
        Check(processes.size() > (on ? 1 : std::size(changes)), all + ": copies took over (" + std::to_string(processes.size()) + " programs)");
    }
    SetThreadDesktop(was);
    CloseDesktop(desk);
}

// places: the window changed where the screen cannot be made anew at once - a window, a town, a battle is open: then a way back
// to the first step and here again shows the same as standing here.
void PlacesPart(Game game, const fs::path& root, const fs::path& recording) {
    // The first step of each kind: the window's number in "at W2" is how many are open.
    std::map<std::string, int> places;
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(recording))
        if (e.path().filename().string().rfind("seg_", 0) == 0) files.push_back(e.path());
    std::sort(files.begin(), files.end());
    int step = 0;
    for (const fs::path& f : files) {
        std::istringstream in(ReadText(f));
        for (std::string line; std::getline(in, line);) {
            if (line.rfind("in ", 0) == 0) ++step;
            if (line.rfind("at ", 0) == 0 && line.rfind("at M1 ", 0) != 0) places.emplace(line.substr(3, line.find(' ', 3) - 3), step + 1);
        }
    }
    // H3_REPLAY_AT: that step only.
    if (const char* at = std::getenv("H3_REPLAY_AT")) places = {{"step", std::atoi(at)}};
    SetEnvironmentVariableA("H3_NO_IME", "1");
    const std::string name = test::TempName("h3_replay_places");
    const HDESK desk = CreateDesktopA(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk) return Check(false, "places: a desktop of its own");
    const auto aware = reinterpret_cast<HANDLE(WINAPI*)(HANDLE)>(
        GetProcAddress(GetModuleHandleA("user32.dll"), "SetThreadDpiAwarenessContext"));
    if (aware) aware(HANDLE(-4));  // the monitor's own pixels, as the game
    const int monitor = GetSystemMetrics(SM_CXSCREEN);
    game.desktop = name;
    struct Case {
        const char *name, *mode, *display, *depth;
    };
    const Case cases[] = {{"d3d11", "d3d11", "window", "32"}, {"gdi", "gdi", "window", "16"}, {"full", "d3d11", "full", "32"}};
    const std::pair<const char*, const char*> changes[] = {{"as opened", ""}, {"sized", "size 1300 900"}, {"maximized", "max"}, {"full", "alt-enter"}, {"back", "alt-enter"}};
    const char* const only = std::getenv("H3_REPLAY_WINDOW");
    std::error_code ec;
    for (const Case& c : cases) {
        if (only && !Has(c.name, only)) continue;
        const fs::path work = root / (std::string("places ") + c.name);
        fs::create_directories(work / "H3SOD_Data", ec);
        WriteText(work / "H3SOD_Data" / "h3_game.ini", std::string("[Output]\nMode=") + c.mode + "\nDisplay=" + c.display +
                                                           "\nWindowSize=1500x1125\nWindowScale=1.5\nFullScale=1.5\nColorDepth=" + c.depth +
                                                           "\nFilter=bilinear-sharpen\nVSync=1\nSystemCursor=1\n");
        const auto shot = [&](const std::string& place, const std::string& what, int n) { return work / (place + " " + what + " " + std::to_string(n) + ".bmp"); };
        std::string commands = "index\n";
        const bool fromFull = !std::strcmp(c.display, "full");
        // A town opened by the viewer on a pause: the window changed there, left to the map, then a jump.
        const auto town = [&](const std::string& what) { return shot("town", what, 0); };
        const int wide = fromFull ? int(monitor / 1.5 + 0.5) - kColumn : 1000;  // the map's screen: the first town of its list, clicked twice
        const std::string onTown = "click " + std::to_string(wide - 35) + " 230\nwait 400\n";
        commands += "jump 3\nwait 300\n" + onTown + onTown + "wait 1500\n";
        for (const auto& [what, how] : changes) {
            if (*how && !(fromFull && Has(how, "size"))) commands += std::string("window ") + how + "\nwait 500\n";
            commands += "winshot " + town(what).string() + "\n";
        }
        commands += "key 27\nwait 500\nwinshot " + town("left").string() + "\njump 3\nwinshot " + town("jumped").string() + "\n";
        for (const auto& [place, at] : places)
            for (const auto& [what, how] : changes) {
                commands += "jump " + std::to_string(at) + "\n";
                if (*how && !(fromFull && Has(how, "size"))) commands += std::string("window ") + how + "\nwait 500\n";  // a full screen has no edges
                commands += "winshot " + shot(place, what, 0).string() + "\nnewprocess 1\njump 1\njump " + std::to_string(at) + "\nwinshot " +
                            shot(place, what, 1).string() + "\n";
            }
        WriteText(work / "commands.txt", commands + "quit\n");
        Check(game.Run(work, "--replay " + Quote(recording.string()) + " --replay-commands " + Quote((work / "commands.txt").string()), 900000),
              std::string("places: ") + c.name + ": the viewer ran and closed");
        const auto stands = [&](const std::string& what) { return LineOf(ReadText(town(what).string() + ".txt"), 0); };
        const auto sizes = [](const std::string& t) {
            const auto one = [&](const std::string& key) {
                const size_t from = t.find(key);
                return from == std::string::npos ? "" : t.substr(from + key.size(), t.find(',', from + 2) - from - key.size());
            };
            return std::pair(one(", surface "), one(", shown "));
        };
        for (const auto& [what, how] : changes) {
            const auto [surface, shown] = sizes(stands(what));
            Check(Fits(surface, shown), std::string("places: ") + c.name + ": a town open, " + what + ": the whole of it is shown: " + stands(what));
        }
        // The town goes onto the window's own screen at once, as the map does.
        Check(!stands("back").empty() && stands("back") == stands("left"),
              std::string("places: ") + c.name + ": a town open, back: on the map's screen: " + stands("back") + " / " + stands("left"));
        Check(!stands("left").empty() && stands("left") == stands("jumped"),
              std::string("places: ") + c.name + ": the map after the town, made for the window, and after a jump: " + stands("left") + " / " + stands("jumped"));
        for (const auto& [place, at] : places)
            for (const auto& [what, how] : changes) {
                const fs::path a = shot(place, what, 0), b = shot(place, what, 1);
                const std::string x = LineOf(ReadText(a.string() + ".txt"), 0), y = LineOf(ReadText(b.string() + ".txt"), 0);
                const auto window = [](const std::string& t) { return t.substr(0, t.find(", surface ")); };
                const int others = Others(a, b);
                const auto pixels = int64_t(fs::file_size(b, ec) / 3);
                constexpr int kMost = 20;  // what moves around a window, and the word of a find in the corner, which goes away by the clock
                // Over an open window the screen stays the one it was made on, whole and in the middle, until the map is there; the way back
                // comes on a screen of the window's own size.
                const auto size = [&](const char* key) {
                    const size_t from = x.find(key) + std::strlen(key);
                    return x.substr(from, x.find(',', from) - from);
                };
                const bool kept = !x.empty() && x != y && size("surface ") == size("shown ");
                Check(!x.empty() && window(x) == window(y) && (kept || (others >= 0 && int64_t(others) * kMost < pixels)),
                      std::string("places: ") + c.name + ": " + place + " (step " + std::to_string(at) + "), " + what + ": " + x + (x == y ? "" : " / " + y) + " (" +
                          std::to_string(others) + " pixels differ)");
            }
    }
    CloseDesktop(desk);
}

// HD lays the town, the overview, the puzzle and the world's view out in another way on a larger screen: a click there is recorded at the original's
// place and finds the same thing at any size. Sulfur's number in the town and the overview opens its help.
void WindowsAtSizes(const Game& game, const fs::path& root, const std::string& map) {
    std::error_code ec;
    using h3::ui::ScreenLayout;
    struct Size { const char *name, *size; bool hd; };
    const Size sizes[] = {{"small", "800x600", false}, {"large", "1707x1067", true}};
    const ScreenLayout large = ScreenLayout::Of(1707, 1067);
    for (const Size& made : sizes) {
        const std::string name = std::string("windows ") + made.name;
        const fs::path work = root / name, text = root / (name + " text");
        fs::create_directories(work / "H3SOD_Data", ec);
        fs::create_directories(work / "Maps", ec);
        fs::copy_file(fs::path(game.dir) / "Maps" / map, work / "Maps" / map, ec);  // HD's list begins with another one of many
        const char* const kHdOn = "[Mod.hd]\nSettingsVersion=1\nPreset=hd\nEnabled=1\nValues=all\n";
        WriteText(work / "H3SOD_Data" / "h3_mod.ini", kHdOn);
        const auto click = [&](int x, int y, int hdX, int hdY, int wait) {
            return "click " + std::to_string(made.hd ? hdX : x) + " " + std::to_string(made.hd ? hdY : y) + "\nwait " + std::to_string(wait) + "\n";
        };
        const auto same = [&](int x, int y, int wait) { return click(x, y, x + large.centerX, y + large.centerY, wait); };
        const auto onMap = [&](const char* what, int x, int y) {
            const int cells = made.hd ? ScreenLayout::kTile : 0;
            return what + std::to_string(x + (large.viewCX - 9) * cells) + " " + std::to_string(y + (large.viewCY - 8) * cells) + "\nwait 1500\n";
        };
        std::string chat = "key 0x0f\nwait 300\n";  // longer than the index's checkpoints lie apart; 'o' on the map opens the options
        for (int i = 0; i < 60; ++i) chat += "key 0x18\nwait 60\n";
        chat += "key 0x1c\nwait 1500\n";
        const std::string ok = "key 0x1c\nwait 1500\n";
        WriteText(work / "script.txt", "wait 5000\n" + same(620, 70, 2500) + same(650, 70, 5000) + same(495, 553, 7000) + ok + chat +
                                           "key 0x19\nwait 2500\n" + click(703, 554, large.PuzzleX() + 703, large.PuzzleY() + 554, 2000) +
                                           "key 0x2f\nwait 2500\n" + click(759, 554, large.dx + 759, 554, 2000) +
                                           "key 0x25\nwait 2500\n" + click(274, 586, large.centerX + 300, large.centerY + 565, 1500) + ok + ok +
                                           // HD's menu of the map at the pointer, its button of the quick battle.
                                           onMap("move ", 200, 200) + "key 0x3f\nwait 2500\n" + onMap("click ", 250, 304) +
                                           "key 0x14\nwait 1500\n" + ok + click(302, 586, large.centerX + 363, large.centerY + 565, 1500) + ok + ok + "quit\n");
        Check(game.Run(work, std::string("--resolution ") + made.size + " --maps " + Quote((work / "Maps").string()) + " --map " + Quote(map) + " --seed 1 --script " + Quote((work / "script.txt").string()) +
                                 " --record " + Quote((work / "rec").string()), 240000), name + ": the game ran");
        fs::path rec;
        for (const auto& e : fs::directory_iterator(work / "rec", ec)) rec = e.path();
        const std::string tool = (fs::path(game.exe).parent_path() / "h3_replay_file.exe").string();
        (void)std::system(("\"" + Quote(tool) + " unpack " + Quote(rec.string()) + " " + Quote(text.string()) + " tip\"").c_str());
        std::string lines;
        for (const auto& e : fs::directory_iterator(text, ec))
            if (e.path().filename().string().rfind("seg_", 0) == 0) lines += ReadText(e.path());
        for (const char* place : {"in click 703 554 plain", "in click 759 554 plain", "in click 274 586 plain", "in click 302 586 plain"})
            Check(Has(lines, place), name + ": " + place);
        Check(Has(lines, "at W3 "), name + ": the overview's help was open");
        Check(Has(lines, "in key 0x3f\nat W2 "), name + ": HD's menu of the map was open");
        for (const Size& shown : sizes) {
            const fs::path at = root / (name + " at " + shown.name);
            fs::create_directories(at / "H3SOD_Data", ec);
            WriteText(at / "H3SOD_Data" / "h3_mod.ini", kHdOn);
            WriteText(at / "commands.txt", "speed 5\nplay\nsay end\nindex\njump 55\nplay\nsay jumped\nquit\n");
            game.Run(at, std::string("--resolution ") + shown.size + " --replay " + Quote(rec.string()) + " --replay-commands " + Quote((at / "commands.txt").string()), 240000);
            const Said its = SaidAs(Logs(at), "end");
            const Said jumped = SaidAs(Logs(at), "jumped");
            Check(jumped.step == its.step && jumped.trouble == 0, name + " shown " + shown.name + ": a jump into the middle of a typed line, and on");
            Check(its.step > 12 && its.trouble == 0, name + " shown " + shown.name + ": played to its end");
        }
    }
}

// The mouse moves on a pause, without rest and with rests the looking ahead begins in (app/pointer_lag.h): the pointer is Windows' own where the player's
// setting says so, a drawn one is shown at once, and the game is not away while the hand is there.
void PausePart(const Game& game, const fs::path& root, const fs::path& recording, int steps) {
    constexpr double kUsual = 10, kDrawn = 25;  // ms, the medians
    constexpr int kSeldom = 25;                 // a move in so many may wait longer than 50 ms: another program had the processor
    for (const bool windows : {true, false}) {
        const std::string name = windows ? "pause, the system's pointer" : "pause, the drawn pointer";
        bool good = false;
        std::string why;
        for (int attempt = 0; attempt < 3 && !good; ++attempt) {  // it is about time: a busy computer is not a slow game
            const fs::path work = root / ("pause" + std::to_string(windows) + std::to_string(attempt));
            std::error_code ec;
            fs::create_directories(work / "H3SOD_Data", ec);
            WriteText(work / "H3SOD_Data" / "h3_game.ini", std::string("[Output]\r\nMode=d3d11\r\nDisplay=full\r\nFullScale=1.5\r\nColorDepth=32\r\nVSync=1\r\nSystemCursor=") + (windows ? "1" : "0") + "\r\n");
            WriteText(work / "commands.txt", "index\njump " + std::to_string(steps / 2) + "\nwait 500\nview pause\nlag 6000 0 0 5 60\nwait 100\nlag 500 500 0 82 97\nlag 12000 500 3500 10 60\nview then\nstart\nwait 300\nview playing\npause\nwait 500\nview again\nquit\n");
            const bool ran = game.Run(work, "--replay " + Quote(recording.string()) + " --replay-commands " + Quote((work / "commands.txt").string()), 120000);
            const std::string logs = Logs(work);
            const std::string kind = windows ? " of Windows" : " drawn";
            const auto view = [&](const char* at) {
                const size_t p = logs.find(std::string("replay: view ") + at + " ");
                return p == std::string::npos ? std::string() : logs.substr(p, logs.find_first_of("\r\n", p) - p);
            };
            Check(ran && !Has(logs, "crash:") && Has(view("pause"), kind) && Has(view("then"), kind) && Has(view("again"), kind), name + ": is that on every pause");
            Check(Has(view("playing"), " drawn"), name + ": the recorded one is drawn while it plays");
            std::set<std::string> looked;
            bool once = true;
            std::vector<std::string> told;
            std::istringstream in(logs);
            for (std::string line; std::getline(in, line);) {
                if (Has(line, "looks ahead at step ")) once &= told.size() == 2 && looked.insert(line.substr(line.find("looks ahead"))).second;
                if (line.rfind("pointer: ", 0) == 0) told.push_back(line);
            }
            Check(once, name + ": no step is looked at twice, and none while the hand moves");
            int moves = 0, late = 0;
            double taken = 0, shown = 0;
            why = told.empty() ? "nothing measured" : told[0];
            if (told.size() != 3 || std::sscanf(told[0].c_str(), "pointer: %d moves", &moves) != 1) continue;
            const char* const first = std::strstr(told[0].c_str(), "taken: median ");
            const char* const second = std::strstr(told[0].c_str(), "shown: median ");
            if (!first || std::sscanf(first, "taken: median %lf worst %*f ms, over 50 ms %d", &taken, &late) != 2 || (!windows && (!second || std::sscanf(second, "shown: median %lf", &shown) != 1))) continue;
            good = moves > 200 && taken < kUsual && shown < kDrawn && late * kSeldom < moves;
        }
        Check(good, name + ": answers at once: " + why);
    }
}

int Run(const std::string& gameExe, const std::string& only) {
    Game game{fs::absolute(gameExe).make_preferred().string(), test::OriginalDir(), ""};
    if (const char* e = std::getenv("H3_GOG_EXE")) game.reference = e;
#ifdef H3_GOG_EXE
    if (game.reference.empty()) game.reference = H3_GOG_EXE;
#endif
    const std::string map = "A Hard Journey.h3m";
    if (game.dir.empty() || !fs::exists(fs::path(game.dir) / "Maps" / map) || !fs::exists(game.reference)) {
        std::printf("SKIP: no game data (H3_ORIGINAL_DIR, H3_GOG_EXE)\n");
        return 77;
    }
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_replay_viewer_smoke");
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);

    if (only == "windows") {
        WindowsAtSizes(game, root, map);
        if (failures) std::printf("kept: %s\n", root.string().c_str());
        else fs::remove_all(root, ec);
        return failures ? 1 : 0;
    }

    fs::path recording, file;
    if (const char* sample = std::getenv("H3_REPLAY_SAMPLE")) {
        recording = root / "sample";
        fs::copy(sample, recording, fs::copy_options::recursive, ec);
        fs::remove_all(recording / "viewer", ec);
    } else {
        const fs::path work = root / "record";
        fs::create_directories(work, ec);
        WriteText(
            work / "script.txt",
            "wait 4000\nclick 620 70\nwait 2000\nclick 650 70\nwait 4000\nclick 495 553\nwait 6000\nkey 0x1c\n"
            "wait 1500\nkey 0x1f\nwait 1500\nkey 0x1c\nwait 1500\nkey 0x1c\nwait 1000\n"  // saved: it is recorded
            "click 175 215\nwait 700\nclick 175 215\nwait 3000\n"
            "click 335 312\nwait 700\nclick 335 312\nwait 3000\nkey 0x1c\nwait 1000\n"
            // Saved with the town selected and as NEWGAME2: a way that loses the name ends in another state ("another build").
            "key 0x1c\nwait 1500\nclick 765 230\nwait 700\nkey 0x1f\nwait 1500\nkey 0x03\nwait 300\nkey 0x1c\nwait 1500\nkey 0x1c\nwait 1500\n"
            "key 0x12\nwait 1000\nkey 0x1c\nwait 5000\n"
            // Saved after the computers' turns: the way to a save is what is played.
            "click 765 230\nwait 700\nclick 630 230\nwait 700\nkey 0x1f\nwait 1500\nkey 0x1c\nwait 1500\nkey 0x1c\nwait 1500\nkey 0x1c\nwait 1000\nquit\n");
        SetEnvironmentVariableA("H3_RECORD_STATE_EVERY", "2");  // states in the middle of a turn too
        Check(game.Run(work,
                       "--map " + Quote(map) + " --seed 1 --script " + Quote((work / "script.txt").string()) +
                           " --record " + Quote((work / "rec").string()),
                       240000),
              "record: the game ran");
        SetEnvironmentVariableA("H3_RECORD_STATE_EVERY", nullptr);
        Check(Has(Logs(work), "the recording: "), "record: its cost is told");
        for (const auto& e : fs::directory_iterator(work / "rec", ec))
            if (e.path().extension() == ".h3r") file = e.path();
        // What follows plays the folder of text the tool makes of it; "file" the file itself.
        recording = root / "sample";
        const std::string tool = (fs::path(game.exe).parent_path() / "h3_replay_file.exe").string();
        Check(std::system(("\"" + Quote(tool) + " unpack " + Quote(file.string()) + " " + Quote(recording.string()) + "\"").c_str()) == 0 &&
                  std::system(("\"" + Quote(tool) + " check " + Quote(file.string()) + "\"").c_str()) == 0,
              "record: the file is whole and unpacks");
    }
    int steps = 0;
    std::map<int, bool> onMap;
    const std::map<int, std::string> states = recording.empty() ? std::map<int, std::string>{}
                                                                : States(recording, steps, onMap);
    std::printf("  %d steps, %d with a state\n", steps, int(states.size()));
    Check(steps >= 8 && states.size() >= 5, "record: a recording with steps and states");
    if (failures) return 1;
    if (only == "places") {
        PlacesPart(game, root, recording);
        if (failures) std::printf("kept: %s\n", root.string().c_str());
        else fs::remove_all(root, ec);
        return failures ? 1 : 0;
    }
    if (only == "jumps") {
        // A thread of its own: the desktop is a thread's.
        std::thread([&] { WindowPart(game, root, root / "record" / "games" / "NEWGAME2.GM1", file, steps); }).join();
        if (failures) std::printf("kept: %s\n", root.string().c_str());
        else fs::remove_all(root, ec);
        return failures ? 1 : 0;
    }
    std::map<std::string, std::string> before;
    for (const auto& e : fs::directory_iterator(recording))
        if (e.is_regular_file()) before[e.path().filename().string()] = ReadText(e.path());

    const auto watch = [&](const std::string& name, const fs::path& rec, const std::string& commands) {
        const fs::path work = root / name;
        fs::create_directories(work, ec);
        WriteText(work / "commands.txt", commands);
        Check(game.Run(
                  work,
                  // The places of the commands' clicks are those of this size.
                  "--resolution 800x600 --replay " + Quote(rec.string()) + " --replay-commands " +
                      Quote((work / "commands.txt").string()),
                  240000),  // under a full processor the computers' turns alone took more than 90 s
              name + ": the viewer ran and closed");
        const std::string logs = Logs(work);
        Check(!Has(logs, "crash:"), name + ": no crash");
        return logs;
    };

    PausePart(game, root, recording, steps);
    if (only == "pause") {
        if (failures) std::printf("kept: %s\n", root.string().c_str());
        else fs::remove_all(root, ec);
        return failures ? 1 : 0;
    }

    // output
    const auto output = [&](const std::string& name, const std::string& more) {
        const fs::path work = root / name;
        fs::create_directories(work / "H3SOD_Data", ec);
        WriteText(work / "H3SOD_Data" / "h3_game.ini",
                  "[Output]\r\nMode=d3d11\r\nDisplay=full\r\nWindowSize=1024x768\r\nWindowScale=1\r\nFullScale=1.5\r\nColorDepth=32\r\nFilter=nearest\r\n");
        struct Look {
            const char *name, *mode, *commands;
        };
        const Look looks[] = {{"full", "full", ""},
                              {"window", "window", "window alt-enter\nwait 600\n"},
                              {"maximized", "maximized", "window max\nwait 600\n"},
                              {"maximized, played on", "maximized", "jump 5\n"},
                              {"maximized, back", "maximized", "jump 2\n"},
                              {"restored", "window", "window restore\nwait 600\n"},
                              {"window, back", "window", "jump 1\n"},
                              {"full again", "full", "window alt-enter\nwait 600\n"},
                              {"full, on", "full", "jump 5\n"},
                              {"full, back", "full", "jump 2\n"}};
        std::string commands = "speed 5\njump 3\n";
        for (const Look& l : looks) {
            const std::string file = (work / l.name).string();
            commands += std::string(l.commands) + "wait 200\nshot " + file + ".bmp\npresented " + file + ".raw\n";
        }
        WriteText(work / "commands.txt", commands + "play\nsay end\nquit\n");
        Check(game.Run(work, "--replay " + Quote(recording.string()) + " --replay-commands " + Quote((work / "commands.txt").string()) + more, 400000),
              name + ": the viewer ran and closed");
        const std::string logs = Logs(work);
        for (const Look& l : looks) CheckPresented(logs, work, l.name, l.mode, true);
        Check(SaidAs(logs, "end").trouble == 0 && SaidAs(logs, "end").step == steps + 1 && !Has(logs, "differs from the recording"),
              name + ": played to the end, never apart from the recording");
    };
    output("output", "");
    output("output copies", " --replay-new-process");
    if (only == "output") {
        if (failures) std::printf("kept: %s\n", root.string().c_str());
        else fs::remove_all(root, ec);
        return failures ? 1 : 0;
    }

    // whole
    const std::string whole = watch("whole", recording, "speed 5\nplay\nsay end\nindex\nquit\n");
    const Said end = SaidAs(whole, "end");
    Check(end.step == steps + 1 && end.trouble == 0, "whole: every recorded state met to the end");
    for (const auto& [name, text] : before)
        if (ReadText(recording / name) != text) Check(false, "whole: " + name + " unchanged");
    Check(Has(ReadText(recording / "viewer" / "index.txt"), "\ndone"), "whole: the list of actions is made");

    if (!file.empty()) {
        const std::string all = watch("file", file, "speed 5\nplay\nsay end\nindex\njump 3\nsay third\njump 1 1 0\nsay first\ncomment kept\nquit\n");
        const Said its = SaidAs(all, "end");
        Check(its.step == steps + 1 && its.trouble == 0 && its.state == end.state && its.rng == end.rng, "file: played to the same end");
        Check(SaidAs(all, "third").step == 3 && SaidAs(all, "third").trouble == 0, "file: a jump back");
        // The first day is told before the first step, where no save is yet.
        Check(SaidAs(all, "first").step == 1 && SaidAs(all, "first").trouble == 0, "file: a jump to the first day");
    }

    if (!file.empty()) {
        namespace rp = app::replay;
        // The mods a recording was played with are looked for once they are loaded: ours are there in any version, another one is not.
        const auto withRule = [&](const char* name, const std::vector<std::string>& rules) {
            const fs::path work = root / name, copy = work / "game.h3r";
            fs::create_directories(work, ec);
            fs::copy_file(file, copy, ec);
            rp::Store s;
            Check(s.Open(copy.string(), true) && s.AppendText(rp::BlockType::kRules, 0, rules) != 0, std::string(name) + ": the rules are in the file");
            s.Close();
            game.Run(work, "--replay " + Quote(copy.string()) + " --replay-index", 240000);
            return Logs(work);
        };
        Check(!Has(withRule("mods ours", {"mod hd 0.0.1", "mod sodsp 0.0.1"}), "0.0.1"), "mods: HD Mod and SoD_SP of any version are ours");
        Check(Has(withRule("mods missing", {"mod nobody.nothing 1.2.3"}), "1.2.3"), "mods: a recording with a mod that is not here is refused");

        // Its states made anew by the same build are those it has.
        const fs::path work = root / "remake", fresh = work / "new.h3r";
        fs::create_directories(work, ec);
        game.Run(work, "--replay " + Quote(file.string()) + " --replay-remake " + Quote(fresh.string()), 240000);
        Check(Has(Logs(work), " sums, 0 of them others than before"), "remake: the same sums");
        rp::Store was, is;
        const bool open = was.Open(file.string(), false) && is.Open(fresh.string(), false) && rp::Check(is, nullptr);
        Check(open && was.Blocks().size() == is.Blocks().size(), "remake: a whole file with the same blocks");
        int states = 0, others = 0;
        for (const rp::Block& b : was.Blocks()) {
            rp::Snapshot x, y;
            if (!open || b.type != rp::BlockType::kSnapshot) continue;
            ++states;
            others += !was.ReadSnapshot(b.id, x) || !is.ReadSnapshot(b.id, y) || x.game != y.game || x.lines != y.lines;
        }
        std::printf("  %d snapshots made anew, %d others\n", states, others);
        Check(states > 3 && others == 0, "remake: the same snapshots");
    }

    // Cut at every state: each segment has all its settings at its head, and the inputs are the same.
    if (!file.empty()) {
        const fs::path cut = root / "cut";
        const std::string tool = (fs::path(game.exe).parent_path() / "h3_replay_file.exe").string();
        Check(std::system(("\"" + Quote(tool) + " unpack " + Quote(file.string()) + " " + Quote(cut.string()) + " --cut states\"").c_str()) == 0, "cut: the file unpacks");
        const auto count = [&](const fs::path& folder, int& heads) {
            int inputs = 0;
            for (const auto& e : fs::directory_iterator(folder, ec)) {
                if (e.path().filename().string().rfind("seg_", 0) != 0) continue;
                const std::string text = ReadText(e.path());
                heads += Has(text, "\nconfig ") && Has(text, "\noptions ") && Has(text, "\nheroes ") && Has(text, "\nsize ");
                for (size_t at = text.find("\nin "); at != std::string::npos; at = text.find("\nin ", at + 1)) ++inputs;
            }
            return inputs;
        };
        int plainHeads = 0, heads = 0;
        const int plain = count(recording, plainHeads), all = count(cut, heads);
        Check(plain == all && heads > plainHeads + 1, "cut: " + std::to_string(heads) + " segments instead of " + std::to_string(plainHeads));
        const Said its = SaidAs(watch("cutplayed", cut, "speed 5\nplay\nsay end\nquit\n"), "end");
        Check(its.trouble == 0 && its.state == end.state && its.rng == end.rng, "cut: played to the same end");
    }

    // The system options stand otherwise in ours: the original's boxes and buttons are recorded at the original's places, ours as ours; a recording made
    // at one size is played at the other.
    if (!file.empty()) {
        struct Size {
            const char *name, *size;
            int dx, dy;  // the middle's 800x600
        };
        const Size sizes[] = {{"small", "800x600", 0, 0}, {"large", "1707x1067", 453, 233}};
        for (const Size& made : sizes) {
            const std::string name = std::string("options ") + made.name;
            const fs::path work = root / name, text = root / (name + " text");
            fs::create_directories(work, ec);
            const auto click = [&](int x, int y, int wait) {
                return "click " + std::to_string(x + made.dx) + " " + std::to_string(y + made.dy) + "\nwait " + std::to_string(wait) + "\n";
            };
            WriteText(work / "script.txt", "wait 5000\n" + click(620, 70, 2500) + click(650, 70, 5000) + click(495, 553, 7000) +
                                               "key 0x1c\nwait 1500\nkey 0x18\nwait 2500\n" + click(413, 158, 1500) +          // quick combat
                                               click(566, 467, 1500) + "key 0x01\nwait 1500\n" + click(566, 525, 1500) +        // Mods, return to the game
                                               "key 0x12\nwait 1500\nkey 0x1c\nwait 5000\nquit\n");
            Check(game.Run(work, std::string("--resolution ") + made.size + " --map " + Quote(map) + " --seed 1 --script " + Quote((work / "script.txt").string()) +
                                     " --record " + Quote((work / "rec").string()), 240000), name + ": the game ran");
            fs::path rec;
            for (const auto& e : fs::directory_iterator(work / "rec", ec)) rec = e.path();
            const std::string tool = (fs::path(game.exe).parent_path() / "h3_replay_file.exe").string();
            (void)std::system(("\"" + Quote(tool) + " unpack " + Quote(rec.string()) + " " + Quote(text.string()) + " tip\"").c_str());
            std::string lines;
            for (const auto& e : fs::directory_iterator(text, ec))
                if (e.path().filename().string().rfind("seg_", 0) == 0) lines += ReadText(e.path());
            Check(Has(lines, "in click 413 187 plain") && Has(lines, "in click 566 495 plain"), name + ": the original's places");
            Check(Has(lines, "in click 566 467 own") && Has(lines, "in key 0x01 own"), name + ": the Mods window is ours");
            for (const Size& shown : sizes) {
                const fs::path at = root / (name + " at " + shown.name);
                fs::create_directories(at, ec);
                WriteText(at / "commands.txt", "speed 5\nplay\nsay end\nquit\n");
                game.Run(at, std::string("--resolution ") + shown.size + " --replay " + Quote(rec.string()) + " --replay-commands " + Quote((at / "commands.txt").string()), 240000);
                const Said its = SaidAs(Logs(at), "end");
                Check(its.step > 6 && its.trouble == 0, name + " shown " + shown.name + ": played to its end");
                // The list beside the game leaves it a narrower picture than the recording's.
                // HD moves the computers' guess of the grail with the screen's size (Diff_AiPuzzleGuess).
                Check(Has(Logs(at), std::string("the computers play by the recording's ") + made.size) == (made.size != shown.size || std::atoi(shown.size) > 1024 + kListColumn),
                      name + " shown " + shown.name + ": the computers' moves by the recording's size");
            }
        }
    }

    if (!file.empty()) WindowsAtSizes(game, root, map);

    // cheats and changed settings: rows of their own, played back like any other step
    if (!file.empty()) {
        const fs::path work = root / "cheat";
        fs::create_directories(work, ec);
        // With HD Mod: the settings changed below are of it.
        fs::create_directories(work / "H3SOD_Data", ec);
        WriteText(work / "H3SOD_Data" / "h3_mod.ini", "[Mod.hd]\nEnabled=1\nPreset=\nreplayBattle=0\n");
        const char* const kType = "key 0x0f\nwait 500\nkey 0x31\nkey 0x11\nkey 0x2e\nkey 0x14\nkey 0x13\nkey 0x17\nkey 0x31\nkey 0x17\nkey 0x14\nkey 0x15\nkey 0x1c\nwait 1500\n";
        WriteText(work / "script.txt", std::string("wait 5000\nclick 620 70\nwait 2500\nclick 650 70\nwait 5000\nclick 495 553\nwait 6000\nkey 0x1c\nwait 1500\n") + kType +
                                           "click 175 215\nwait 700\nclick 175 215\nwait 3000\nclick 765 230\nwait 700\n"
                                           "key 0x1f\nwait 1500\nkey 0x1c\nwait 1500\nkey 0x1c\nwait 1500\nkey 0x1c\nwait 1000\nquit\n");
        Check(game.Run(work, "--map " + Quote(map) + " --seed 1 --script " + Quote((work / "script.txt").string()) + " --record " + Quote((work / "rec").string()), 240000),
              "cheat: the game ran");
        const fs::path text = root / "cheat_text";
        const std::string tool = (fs::path(game.exe).parent_path() / "h3_replay_file.exe").string();
        for (const auto& e : fs::directory_iterator(work / "rec", ec))
            Check(std::system(("\"" + Quote(tool) + " unpack " + Quote(e.path().string()) + " " + Quote(text.string()) + "\"").c_str()) == 0, "cheat: the file unpacks");
        // The file itself, as the tab "Replays" gives it: the mods it names are asked for when the viewer has loaded its own.
        for (const auto& e : fs::directory_iterator(work / "rec", ec)) {
            const Said its = SaidAs(watch("modfile", e.path(), "speed 5\nplay\nsay end\nquit\n"), "end");
            Check(its.step > 1 && its.trouble == 0, "with HD Mod: the file is played to its end");
        }
        bool told = false, changed = false;
        for (const auto& e : fs::directory_iterator(text, ec)) {
            std::string lines = ReadText(e.path());
            if (e.path().filename().string().rfind("seg_", 0) != 0) continue;
            told |= Has(lines, "cheat nwctrinity");
            const size_t last = lines.rfind("\nat M1 ");
            if (last == std::string::npos) continue;
            changed = true;
            lines.insert(last + 1, "set option hd.replayBattle=1\nset option hd.spellBook=0\n# not recorded: wheel, day 1, hero 1\n");
            WriteText(e.path(), lines);
        }
        Check(told && changed, "cheat: the recording names it");
        const std::string logs = watch("cheated", text, "speed 5\nplay\nsay end\nindex\nquit\n");
        Check(SaidAs(logs, "end").trouble == 0, "cheat: played to the end as it was");
        const std::string rows = ReadText(text / "viewer" / "index.txt");
        Check(Has(rows, "nwctrinity"), "cheat: a row of the list");
        const auto count = [&](const std::string& what) {
            int n = 0;
            for (size_t at = rows.find(what); at != std::string::npos; at = rows.find(what, at + 1)) ++n;
            return n;
        };
        Check(count("\xd0\xbd\xd0\xb5 \xd0\xb7\xd0\xb0\xd0\xbf\xd0\xb8\xd1\x81\xd0\xb0\xd0\xbd\xd0\xbe") > 0, "not recorded: a row says so");
        // One of the two is the player's own: it is applied and not told.
        Check(count(" (HD") == 1, "settings: one row, for what changes the game (there: " + std::to_string(count(" (HD")) + ")");
    }

    // scroll: the map scrolled under the pointer at the screen's edge is no input; the click after it is a cell of the view it left
    if (!file.empty()) {
        // In a folder with a Russian name, where the system's code page has it: the game, its settings and the recording lie there.
        fs::path name = u8"Прокрутка";
        try {
            (void)name.string();
        } catch (const std::system_error&) {
            name = "scroll";
        }
        const fs::path work = root / name, text = work / "text";
        fs::create_directories(work, ec);
        // A cell to the left or five, however long it takes: where the hero stood in the middle is open sand then.
        WriteText(work / "script.txt",
                  "wait 5000\nclick 620 70\nwait 2500\nclick 650 70\nwait 5000\nclick 495 553\nwait 6000\nkey 0x1c\nwait 1500\n"
                  "move 3 280\nwait 100\nmove 300 280\nwait 500\nclick 300 280\nwait 700\nclick 300 280\nwait 3000\nclick 765 230\nwait 700\n"
                  "key 0x1f\nwait 1500\nkey 0x1c\nwait 1500\nkey 0x1c\nwait 1500\n"
                  // Then to the main menu, and two keys there: they are not of the game.
                  "key 0x01\nwait 700\nclick 469 339\nwait 700\nkey 0x1c\nwait 5000\nkey 0x39\nwait 700\nkey 0x39\nwait 700\nquit\n");
        Check(game.Run(work, "--map " + Quote(map) + " --seed 1 --script " + Quote((work / "script.txt").string()) + " --record " + Quote((work / "rec").string()), 240000),
              "scroll: the game ran");
        Check(Has(Logs(work), "left the game"), "scroll: the game was left for the main menu");
        const std::string tool = (fs::path(game.exe).parent_path() / "h3_replay_file.exe").string();
        for (const auto& e : fs::directory_iterator(work / "rec", ec))
            Check(std::system(("\"" + Quote(tool) + " unpack " + Quote(e.path().string()) + " " + Quote(text.string()) + "\"").c_str()) == 0, "scroll: the file unpacks");
        for (const auto& e : fs::directory_iterator(work / "rec", ec)) {
            const fs::path tip = work / "tip.txt";
            std::system(("\"" + Quote(tool) + " print " + Quote(e.path().string()) + " tip > " + Quote(tip.string()) + "\"").c_str());
            const std::string lines = ReadText(tip);
            Check(Has(lines, "in click 765 230") && !Has(lines, "in key 0x39"), "left: the main menu's keys are not in the recording");
        }
        bool viewed = false, walked = false;
        for (const auto& e : fs::directory_iterator(text, ec)) {
            if (e.path().filename().string().rfind("seg_", 0) != 0) continue;
            std::istringstream in(ReadText(e.path()));
            std::string state, was;
            for (std::string line; std::getline(in, line);) {
                if (line.rfind("at ", 0) == 0) {
                    was = state;
                    if (const size_t at = line.find(" state "); at != std::string::npos) state = line.substr(at + 7, 16);
                    viewed |= Has(line, " view ");
                }
                walked |= line == "in click 765 230" && state != was;
            }
        }
        Check(viewed && walked, "scroll: the view is recorded, the hero walked");
        Check(SaidAs(watch("scrolled", text, "speed 5\nplay\nsay end\nquit\n"), "end").trouble == 0, "scroll: played to the end as it was");
    }

    // tree: one save, two ways from it, one of them going on; all under one name, each run a program of its own
    if (!file.empty()) {
        const std::string load = "wait 3000\nclick 660 190\nwait 1500\nclick 640 70\nwait 3000\nclick 200 134\nwait 600\nclick 510 553\nwait 6000\n";
        const std::string save = "key 0x1f\nwait 1500\nkey 0x1c\nwait 1500\nkey 0x1c\nwait 1500\nkey 0x1c\nwait 1000\nquit\n";
        const fs::path all = root / "tree", kept = root / "tree_saves", rec = all / "rec";
        fs::create_directories(kept, ec);
        const auto play = [&](const char* name, const fs::path& from, const std::string& steps, const std::string& more) {
            fs::remove_all(all / "games", ec);
            fs::create_directories(all / "games", ec);
            if (!from.empty()) fs::copy(from, all / "games" / "NEWGAME.GM1", ec);
            WriteText(all / "script.txt", (from.empty() ? "" : load) + steps + save);
            Check(game.Run(all, more + " --script " + Quote((all / "script.txt").string()) + " --record " + Quote(rec.string()), 240000),
                  std::string("tree: ") + name + ": the game ran");
            fs::copy(all / "game.log", root / (std::string("tree_") + name + ".log"), ec);
            fs::copy(all / "games" / "NEWGAME.GM1", kept / name, fs::copy_options::overwrite_existing, ec);
            return kept / name;
        };
        const std::string newGame = "wait 5000\nclick 620 70\nwait 2500\nclick 650 70\nwait 5000\nclick 495 553\nwait 6000\nkey 0x1c\nwait 1500\n";
        const std::string walk = "click 175 215\nwait 700\nclick 175 215\nwait 3000\n", town = "click 765 230\nwait 700\n";
        const fs::path first = play("first", {}, newGame, "--map " + Quote(map) + " --seed 1");
        const fs::path walked = play("walked", first, walk, "");
        play("stayed", first, town, "");
        play("later", walked, town, "");
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(rec, ec)) files.push_back(e.path());
        Check(files.size() == 1, "tree: one file (there: " + std::to_string(files.size()) + ")");
        if (files.empty()) return 1;
        fs::remove_all(all / "games", ec);
        fs::remove_all(kept, ec);
        // "ID HASH day D after A, N steps: NAME"
        const std::string tool = (fs::path(game.exe).parent_path() / "h3_replay_file.exe").string();
        const fs::path list = root / "tree.txt";
        std::system(("\"" + Quote(tool) + " list " + Quote(files[0].string()) + " > " + Quote(list.string()) + "\"").c_str());
        std::istringstream in(ReadText(list));
        std::vector<std::pair<std::string, int>> saves;
        for (std::string l; std::getline(in, l);) {
            unsigned id = 0, day = 0, after = 0;
            int count = 0;
            char hash[32] = {};
            if (std::sscanf(l.c_str(), "%u %31s day %u after %u, %d steps", &id, hash, &day, &after, &count) == 5) saves.push_back({hash, count});
        }
        Check(saves.size() == 4 && saves[0].second == 0 && saves[1].second > 0 && saves[2].second > 0 && saves[3].second > saves[1].second,
              "tree: four saves, the last one's way goes on from the second's");
        for (size_t i = 1; i < saves.size(); ++i) {
            const std::string name = "way" + std::to_string(i);
            const fs::path work = root / name;
            fs::create_directories(work, ec);
            WriteText(work / "commands.txt", "speed 5\nplay\nsay end\nquit\n");
            Check(game.Run(work, "--resolution 800x600 --replay " + Quote(files[0].string()) + " --replay-save " + saves[i].first +
                                     " --replay-commands " + Quote((work / "commands.txt").string()), 240000),
                  "tree: " + name + ": ran");
            const Said its = SaidAs(Logs(work), "end");
            Check(its.step == saves[i].second + 1 && its.trouble == 0, "tree: " + name + ": step " + std::to_string(its.step) + " of " +
                  std::to_string(saves[i].second) + ", no difference, with no saved game left");
        }
    }

    // again: a game loaded in a program that has played on already. What no saved game holds the load leaves as it was (the heroes' worths to the
    // computers), and the next computers' turns go by it: the recording has to say it.
    if (!file.empty()) {
        const fs::path work = root / "again";
        fs::create_directories(work, ec);
        const std::string turn = "key 0x12\nwait 1000\nkey 0x1c\nwait 5000\nkey 0x1c\nwait 1000\n";
        const std::string save = "key 0x1f\nwait 1500\nkey 0x1c\nwait 1500\nkey 0x1c\nwait 1500\nkey 0x1c\nwait 1000\n";
        WriteText(work / "script.txt", "wait 5000\nclick 620 70\nwait 2500\nclick 650 70\nwait 5000\nclick 495 553\nwait 6000\nkey 0x1c\nwait 1500\n" + save + turn + turn +
                                           turn + "key 0x01\nwait 1500\nkey 0x26\nwait 1500\nkey 0x1c\nwait 2500\nclick 200 134\nwait 600\nclick 510 553\nwait 6000\n" + turn + turn + save + "quit\n");
        Check(game.Run(work, "--map " + Quote(map) + " --seed 1 --script " + Quote((work / "script.txt").string()) + " --record " + Quote((work / "rec").string()), 240000),
              "again: the game ran");
        const size_t loaded = Logs(work).find("loadGame: ");
        Check(loaded != std::string::npos, "again: the first day was loaded");
        for (const auto& e : fs::directory_iterator(work / "rec", ec)) {
            const std::string tool = (fs::path(game.exe).parent_path() / "h3_replay_file.exe").string();
            std::system(("\"" + Quote(tool) + " unpack " + Quote(e.path().string()) + " " + Quote((work / "text").string()) + " tip\"").c_str());
            const Said its = SaidAs(watch("againplayed", e.path(), "speed 5\nplay\nsay end\nquit\n"), "end");
            Check(its.step > 2 && its.trouble == 0, "again: played to the end as it was");
        }
        bool said = false;
        for (const auto& e : fs::directory_iterator(work / "text", ec))
            if (e.path().filename().string().rfind("seg_", 0) == 0) said = said || Has(ReadText(e.path()), "\nworths ");
        Check(said, "again: the heroes' worths left by the game before are recorded");
    }

    // places: early and late steps that have a state
    std::vector<int> known;
    for (const auto& [step, state] : states) known.push_back(step);
    // The later one's state is no other step's, so the falsified one below is known by its place.
    int early = known[0], late = known.back();
    for (const int step : known)
        if (step > 1 && onMap[step]) {
            early = step;
            break;
        }
    for (const int step : known)
        if (step < steps && std::count_if(states.begin(), states.end(),
                                          [&](const auto& o) { return o.second == states.at(step); }) == 1)
            late = step;
    const std::string comment = "\xd0\x97\xd0\xb0\xd1\x87\xd0\xb5\xd0\xbc?";  // UTF-8, Russian
    const std::string places = watch("places", recording,
                                     "index\nuntil action\nsay action\njump " + std::to_string(late) +
                                         "\nsay late\nlook 3 3 0\nreveal 1\n" + "say looked\nreveal 0\ncomment " +
                                         comment + "\njump " + std::to_string(early) +
                                         "\nsay early\nplay\nsay end\nquit\n");
    const auto at = [&](const char* name, int step) {
        const Said s = SaidAs(places, name);
        Check(s.step == step && s.trouble == 0 && s.state == states.at(step),
              std::string("places: ") + name + ": step " + std::to_string(step) + " (there: " + std::to_string(s.step) +
                  ") has the recorded state");
    };
    Check(SaidAs(places, "action").step > 1 && SaidAs(places, "action").step < late, "places: one action played");
    at("late", late);
    Check(SaidAs(places, "looked").step == late && SaidAs(places, "looked").trouble == 0, "places: looked elsewhere on the map");
    at("early", early);
    // As in a program that has loaded nothing before: the heroes' worths and the players' names.
    const std::string alone = watch("alone", recording, "jump " + std::to_string(early) + "\nsay early\nquit\n");
    Check(!SaidAs(alone, "early").kept.empty() && SaidAs(places, "early").kept == SaidAs(alone, "early").kept, "places: nothing left of the place seen before");
    const Said again = SaidAs(places, "end");
    Check(again.step == steps + 1 && again.trouble == 0, "places: played to the end after the jumps");
    const std::string comments = ReadText(recording / "comments.txt");
    Check(Has(comments, "comment: " + comment) && Has(comments, "== step " + std::to_string(late) + " | seg_"),
          "places: the comment is kept with its place");

    // pause: a live game. The first hero of the lists by double clicks, a right click, the camera, a step of the hero; "play" and a jump put all back.
    const std::string back = "jump " + std::to_string(early) + "\nwait 300\n";
    const auto wait = [](const std::string& c, int ms = 900) { return c + "\nwait " + std::to_string(ms) + "\n"; };
    std::string opened;
    const std::pair<const char*, const char*> windows[] = {{"overview", "key 75"}, {"options", "key 79"}, {"spells", "key 67"}, {"scenario", "key 73"},
                                                           {"world", "key 86"},    {"puzzle", "key 80"},  {"town", "click 765 230\nwait 300\nclick 765 230"}};
    for (const auto& [name, how] : windows) opened += wait(how, 100) + "place other\nsay " + name + "\n" + wait("key 27") + wait("key 27") + wait("answer no", 300) + back;  // the second may be the map's own: to the menu
    const std::string pause = watch(
        "pause", recording,
        back + "say before\n" + wait("alt", 100) + wait("compact 1", 200) + wait("compact 0", 200) + wait("mouse 300 300") + "say hover\n" +
            wait("click 630 230", 100) + wait("click 630 230", 100) + "place other\nsay shown\n" + wait("key 27") + "say hero\n" + back + "right 170 330\nwait 500\nrelease\nwait 300\nsay glanced\n" +
            wait("mouse 2 300", 1200) + wait("mouse 300 300") + "say scrolled\n" + back + "say steady\n" + opened + wait("key 69", 100) + "place other\nsay ending\nplace own 13\nsay turn\n" + back + wait("monkey 250 7", 300) + "say apes\n" + back + "say returned\nmonkey 250 11\nplay\nsay end\nquit\n");
    Check(SaidAs(pause, "before").state == states.at(early), "pause: before it the recorded state");
    for (const char* name : {"hover", "glanced", "steady", "returned"}) {
        const Said s = SaidAs(pause, name);
        Check(s.step == early && s.trouble == 0 && s.state == states.at(early) && s.rng == SaidAs(pause, "before").rng, std::string("pause: ") + name + ": as recorded");
    }
    // A window stands open there: an empty place is none.
    const auto open = [&](const std::string& name) { const std::string p = SaidAs(pause, name).place; return p.rfind("W", 0) == 0 || p.rfind("T", 0) == 0; };
    Check(!Has(pause, "no such place"), "pause: every awaited place was reached");
    Check(open("shown"), "pause: a hero was shown");
    for (const auto& w : windows) Check(open(w.first) && SaidAs(pause, w.first).step == early, std::string("pause: opens: ") + w.first);
    Check(Has(pause, "not in a trial: replay.trial.endTurn") && open("ending") && SaidAs(pause, "turn").place == SaidAs(pause, "before").place, "pause: a turn is not ended, and that is said");
    Check(SaidAs(pause, "apes").step == early, "pause: a random hand");
    Check(SaidAs(pause, "end").step == steps + 1 && SaidAs(pause, "end").trouble == 0 && !Has(pause, "differs"), "pause: played to the end after it");

    // camera: in a pause the map is scrolled by the pointer at each edge and corner - under the viewer's own panels too -, by the arrows and by the
    // small map; it stays where it was left, and "play" goes on as recorded.
    const auto camera = [&](const std::string& name, int w, int h, const std::string& settings, const std::string& more) {
        const fs::path work = root / name;
        fs::create_directories(work / "H3SOD_Data", ec);
        if (!settings.empty()) WriteText(work / "H3SOD_Data" / "h3_game.ini", settings);
        struct Move {
            const char* name;
            std::string how;
            int dx, dy;  // where to, by the sign; kAny: not looked at
        };
        constexpr int kAny = 9;
        const auto to = [](int x, int y) { return "mouse " + std::to_string(x) + " " + std::to_string(y) + "\nwait 900\n"; };
        const auto key = [](int k) { return "key " + std::to_string(k) + "\nwait 300\n"; };
        const Move moves[] = {{"left", to(1, h / 2), -1, 0},
                              {"right", to(w - 2, h / 2), 1, 0},
                              {"top", to(w / 2 - 60, 1), 0, -1},
                              {"bottom", to(w / 2 - 60, h - 2), 0, 1},
                              {"leftTop", to(1, 1), -1, -1},
                              {"rightBottom", to(w - 2, h - 2), 1, 1},
                              {"rightTop", to(w - 2, 1), 1, -1},
                              {"leftBottom", to(1, h - 2), -1, 1},
                              {"overHead", to(80, 1), 0, -1},
                              {"overList", to(w - 250, 1), 0, -1},
                              {"keyLeft", key(VK_LEFT), kAny, kAny},  // the hero steps, and the view goes to it
                              {"keyUp", key(VK_UP), 0, -1},
                              {"keyRight", key(VK_RIGHT), 1, 0},
                              {"keyDown", key(VK_DOWN), 0, 1},
                              {"ctrlRight", "held 4\n" + key(VK_RIGHT) + "held 0\n", 1, 0},
                              {"smallMap", "click " + std::to_string(w - 90) + " 90\nwait 300\n", kAny, kAny},
                              {"smallMapDrag", "drag " + std::to_string(w - 130) + " 60 " + std::to_string(w - 60) + " 130\nwait 300\n", kAny, kAny}};
        std::string commands = "speed 5\njump " + std::to_string(early) + "\nwait 300\nview start\n";
        const std::string middle = "mouse " + std::to_string(w / 2 - 100) + " " + std::to_string(h / 2 + 60) + "\nwait 500\n";
        for (const Move& m : moves) commands += middle + "view before " + m.name + "\n" + m.how + "view after " + m.name + "\n";
        commands += middle + "view left\nwait 1500\nview stays\nplay\nsay end\nquit\n";
        WriteText(work / "commands.txt", commands);
        Check(game.Run(work, "--replay " + Quote(recording.string()) + " --replay-commands " + Quote((work / "commands.txt").string()) + more, 400000), name + ": the viewer ran and closed");
        const std::string logs = Logs(work);
        const auto view = [&](const std::string& at) {
            const std::string head = "replay: view " + at + " ";
            int x = -999, y = -999;
            if (const size_t i = logs.find(head); i != std::string::npos) std::sscanf(logs.c_str() + i + head.size(), "%d %d", &x, &y);
            return std::make_pair(x, y);
        };
        const auto sign = [](int n) { return (n > 0) - (n < 0); };
        for (const Move& m : moves) {
            const auto a = view(std::string("before ") + m.name), b = view(std::string("after ") + m.name);
            const bool good = m.dx == kAny ? a != b : sign(b.first - a.first) == m.dx && sign(b.second - a.second) == m.dy;
            Check(good && a.first != -999 && b.first != -999, name + ": " + m.name + ": from " + std::to_string(a.first) + "," + std::to_string(a.second) + " to " + std::to_string(b.first) + "," + std::to_string(b.second));
        }
        Check(view("left") == view("stays") && view("left") != view("start"), name + ": the view stays where it was left");
        Check(SaidAs(logs, "end").trouble == 0 && SaidAs(logs, "end").went == 0 && SaidAs(logs, "end").step == steps + 1 && !Has(logs, "differs from the recording"), name + ": played to the end after it");
    };
    camera("camera", 800, 600, "", " --resolution 800x600");
    camera("camera large", 1707 - kListColumn, 1067, "[Output]\r\nMode=d3d11\r\nDisplay=full\r\nFullScale=1.5\r\nColorDepth=32\r\n", "");

    // saves
    struct Start {
        int step = 0, turn = 0;
        std::string file;
    };
    std::vector<Start> starts;
    int behind = 0, nights = 0, middles = 0;
    {
        std::istringstream line(ReadText(recording / "line.txt"));
        std::string name;
        std::getline(line, name);  // its header
        while (std::getline(line, name)) {
            while (!name.empty() && name.back() == '\r') name.pop_back();
            const std::string text = ReadText(recording / name);
            if (!Has(text, "\nin ")) continue;  // saved before anything was done: the next one starts at the same place
            std::istringstream in(text);
            int turns = 0;
            for (std::string l; std::getline(in, l);) {
                if (l.rfind("save ", 0) == 0) starts.push_back({behind, 0, l.substr(5)});
                if (l.rfind("state ", 0) == 0) starts.push_back({behind, 0, l.substr(6)}), ++middles;
                if (l.rfind("turn ", 0) == 0) {
                    ++turns;
                    if (const size_t f = l.find(" file "); f != std::string::npos) {
                        starts.push_back({behind, turns, l.substr(f + 6)});
                        ++nights;
                    }
                }
                if (l.rfind("in ", 0) == 0) ++behind, turns = 0;
            }
        }
        std::istringstream index(ReadText(recording / "viewer" / "index.txt"));
        for (std::string l; std::getline(index, l);)
            if (l.rfind("checkpoint\t", 0) == 0)
                if (const size_t name = l.find('\t', 11) + 1, end = l.find('\t', name); end > name)  // none: a state of the recording
                    starts.push_back({std::atoi(l.c_str() + 11), 0, l.substr(name, end - name)});
    }
    if (!std::getenv("H3_REPLAY_SAMPLE"))
        Check(std::count_if(starts.begin(), starts.end(),
                            [](const Start& s) { return s.step > 0 && s.file.rfind("000", 0) == 0; }) > 0,
              "saves: one the player made on the way");
    if (!file.empty()) Check(middles > 0, "saves: states in the middle of a turn");
    Check(starts.size() >= 3 && nights > 0, "saves: " + std::to_string(starts.size()) + " saved games to start from");
    constexpr int kOn = 30;  // steps played after each
    int number = 0;
    for (const Start& s : starts) {
        if (s.step >= steps) continue;  // nothing follows it
        for (const char* window : {"0,0,816,639", "0,0,2030,1122"}) {
            const fs::path work = root / ("save" + std::to_string(++number));
            fs::create_directories(work, ec);
            WriteText(work / "commands.txt",
                      "jump " + std::to_string(std::min(s.step + kOn, steps) + 1) + "\nsay on\nquit\n");
            const std::string from = std::to_string(s.step), turn = std::to_string(s.turn);
            const bool ran = game.Run(work,
                                      "--replay " + Quote(recording.string()) + " --replay-from " + from +
                                          " --replay-from-turn " + turn + " --replay-to " + from +
                                          " --replay-to-turn " + turn + " --window " + window + " --replay-commands " +
                                          Quote((work / "commands.txt").string()),
                                      120000);
            const std::string logs = Logs(work);
            const Said on = SaidAs(logs, "on");
            Check(ran && on.trouble == 0 && on.step > s.step && !Has(logs, "is not the recorded state"),
                  "saves: step " + from + (s.turn ? ", turn " + turn : "") + ", " + s.file + ", window " + window);
        }
    }

    // play on
    const std::string on = watch("playon", recording, "jump " + std::to_string(early) + "\nplayon\nwait 1500\nquit\n");
    Check(Has(on, "replay: play on: yes"), "play on: agreed to");
    bool saved = false;
    for (const char* folder : {"games", "Games"})
        for (const auto& e : fs::directory_iterator(root / "playon" / folder, ec))
            saved |= e.path().extension() == ".GM1" && e.file_size() > 1000;
    Check(saved, "play on: a saved game of its own in the viewer's folder");
    bool begun = false;
    for (const auto& e : fs::directory_iterator(root / "playon" / "H3SOD_Data" / "Replays", ec)) {
        app::replay::Store recorded;
        if (e.path().extension() != ".h3r" || !recorded.Open(e.path().string(), false)) continue;
        begun |= !recorded.Saves().empty();
    }
    Check(begun, "play on: its recording begins at that save");
    for (const auto& [name, text] : before)
        if (ReadText(recording / name) != text) Check(false, "play on: " + name + " unchanged");

    // From the load window's tab "Replays" and played on: back there, the list has the save the viewer left (the second row).
    if (!file.empty()) {
        const fs::path work = root / "tab";
        fs::create_directories(work / "games", ec);
        fs::create_directories(work / "H3SOD_Data" / "Replays", ec);
        fs::copy(root / "record" / "games" / "NEWGAME2.GM1", work / "games", ec);
        fs::copy(file, work / "H3SOD_Data" / "Replays", ec);
        WriteText(work / "commands.txt", "jump " + std::to_string(early) + "\nplayon\nwait 1500\nquit\n");
        WriteText(work / "script.txt",
                  "wait 3000\nclick 660 190\nwait 1500\nclick 640 70\nwait 3000\nclick 200 134\nwait 600\nclick 296 32\nwait 1000\n"
                  "click 495 553\nwait 3000\nclick 660 190\nwait 1500\nclick 640 70\nwait 3000\nclick 114 32\nwait 1000\nclick 200 159\nwait 1000\nclick 510 553\nwait 6000\nquit\n");
        Check(game.Run(work, "--resolution 800x600 --viewer-commands " + Quote((work / "commands.txt").string()) + " --script " +
                                 Quote((work / "script.txt").string()), 240000), "tab: the game ran");
        const std::string logs = Logs(work);
        std::vector<std::string> saves;
        for (const auto& e : fs::directory_iterator(work / "games", ec))
            if (const std::string name = e.path().filename().string(); e.path().extension() == ".GM1" && name != "NEWGAME2.GM1") saves.push_back(name);
        Check(Has(logs, "replays: back in the menu") && saves.size() == 1, "tab: watched, played on, back in the menu");
        const size_t loaded = logs.rfind("loadGame: ");
        Check(saves.size() == 1 && loaded != std::string::npos && Has(logs.substr(loaded, logs.find('\n', loaded) - loaded), saves[0].c_str()),
              "tab: the save the viewer left is in the list");
    }

    // differs
    const fs::path falsified = root / "falsified";
    fs::copy(recording, falsified, fs::copy_options::recursive, ec);
    fs::remove_all(falsified / "viewer", ec);
    for (const auto& e : fs::directory_iterator(falsified)) {
        std::string text = ReadText(e.path());
        const size_t place = text.find(" state " + states.at(late));
        if (e.path().filename().string().rfind("seg_", 0) != 0 || place == std::string::npos) continue;
        for (size_t p = place; p != std::string::npos; p = text.find(" state " + states.at(late), p + 1))
            text.replace(p + 7, 16, "0123456789abcdef");
        WriteText(e.path(), text);
    }
    const std::string differs = watch("differs", falsified, "play\nsay stopped\nquit\n");
    const Said stopped = SaidAs(differs, "stopped");
    Check(stopped.trouble > 0 && stopped.step == late,
          "differs: a wrong state is told at step " + std::to_string(stopped.step));

    // another build
    const auto change = [&](const auto& how) {
        for (const auto& e : fs::directory_iterator(falsified)) {
            if (e.path().filename().string().rfind("seg_", 0) != 0) continue;
            std::string text = ReadText(e.path());
            how(text);
            WriteText(e.path(), text);
        }
        fs::remove_all(falsified / "viewer", ec);
    };
    int heads = 0, wrong = 0;
    ofAnotherBuild = true;
    change([&](std::string& text) {
        for (size_t p = text.find(" state 0123456789abcdef"); p != std::string::npos; p = text.find(" state 0123456789abcdef", p + 1)) ++wrong;
        const std::string word = " build ";
        for (size_t p = text.find("\nmade sums "); p != std::string::npos; p = text.find("\nmade sums ", p + 1))
            text.replace(text.find(word, p) + word.size(), 8, "00000000"), ++heads;
    });
    Check(heads > 0, "another build: the recording says who made it");
    const Said other = SaidAs(watch("another build", falsified, "speed 5\nplay\nsay end\nquit\n"), "end");
    Check(other.step == steps + 1 && other.trouble == 0 && other.went == 0 && other.others == wrong && other.state == end.state && other.rng == end.rng,
          "another build: a wrong sum alone is not told, and no other sum is wrong (" + std::to_string(other.others) + " of " + std::to_string(wrong) + ")");
    int generators = 0;  // the step's alone: a turn's is what the game goes on from after a load
    change([&](std::string& text) {
        for (size_t p = text.find(" state 0123456789abcdef"); p != std::string::npos; p = text.find(" state 0123456789abcdef", p + 1))
            if (const size_t rng = text.rfind(" rng ", p); rng != std::string::npos && text.compare(text.rfind('\n', p) + 1, 3, "at ") == 0) text.replace(rng + 5, 8, "01234567"), ++generators;
    });
    const std::string way = watch("another way", falsified, "speed 5\nplay\nsay end\nquit\n");
    const Said further = SaidAs(way, "end");
    Check(generators > 0 && further.step == steps + 1 && further.trouble == 0 && further.went == 1 && further.state == end.state && further.rng == end.rng,
          "another way: on from the next recorded state, " + std::to_string(further.went) + " times, to the same end");

    if (failures)
        std::printf("kept: %s\n", root.string().c_str());
    else
        fs::remove_all(root, ec);
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: h3_replay_viewer_smoke <h3_game.exe> [pause|output|windows|jumps|places]\n");
        return 2;
    }
    const int r = Run(argv[1], argc > 2 ? argv[2] : "");
    std::printf(r == 0 ? "PASSED\n" : r == 77 ? "SKIPPED\n" : "FAILED\n");
    return r;
}
