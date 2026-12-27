// The Mods window over the main menu keeps its pixels while the menu's background video (Credits.smk, a strip at
// y 370 under the window) runs: h3_game started hidden with --script opens the Mods window from the main menu, takes
// a shot, moves the pointer over the menu buttons' places for a few seconds of video frames, comes back to the same
// spot and takes a second shot. The window's rectangle must be the same in both. The shots are of the game's screen
// buffer (the script's shotbuf), not of the presented frame: the video's blocks land in the buffer and reach the
// window only when some later update presents that area (a hovered row's text, a button). The game runs with --sound (muted:
// a hidden game is never heard): without the playback host (--nosound, or --hidden alone) no video plays and the test
// would pass without the fix.
//
// The bug this guards (2026-11-30): the Smacker player decodes each frame straight into the screen buffer from the
// sound poll (videoNextFrame), so a modal window over the menu needs the video paused, as the original's own quit
// dialog over the menu does (mainMenuHandler: videoPause / normalDialog / videoResume). Without the pause the
// video's changed blocks were drawn over the window's lower half.
//
//   h3_mods_menu_smoke <h3_game.exe>
//
// Exit 0 passed, 1 failed, 77 skipped (no game data). The game runs at Idle priority with H3_AV_MUTE=1 and is killed
// by its own process handle (never by name) when it runs out of time.
#include <windows.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "test.h"

namespace fs = std::filesystem;

namespace {

// The Mods window (h3/ui/mods/mods_window.cpp: 768x576 centred on 800x600) the main menu's Options and their Mods.
constexpr int kWinX = 16, kWinY = 12, kWinW = 768, kWinH = 576;
constexpr int kOptionsX = 637, kOptionsY = 307, kModsX = 626, kModsY = 218;
// A spot inside the window with no widget under it (the empty list's area): the pointer rests there for both shots.
constexpr int kRestX = 300, kRestY = 300;

std::string Quote(const std::string& s) { return "\"" + s + "\""; }

// A 24-bit bottom-up BMP (Platform::SaveBmp) as rows of BGR bytes, top row first.
struct Shot {
    int w = 0, h = 0;
    std::vector<unsigned char> bgr;
    bool Load(const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        std::vector<unsigned char> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (b.size() < 54 || b[0] != 'B' || b[1] != 'M') return false;
        auto u32 = [&](size_t at) { return uint32_t(b[at] | b[at + 1] << 8 | b[at + 2] << 16 | uint32_t(b[at + 3]) << 24); };
        const uint32_t offset = u32(10);
        w = int(int32_t(u32(18)));
        const int32_t rawH = int32_t(u32(22));
        h = rawH < 0 ? -rawH : rawH;
        if (b[28] != 24 || w <= 0 || h <= 0) return false;
        const size_t stride = (size_t(w) * 3 + 3) & ~size_t(3);
        if (b.size() < offset + stride * size_t(h)) return false;
        bgr.resize(size_t(w) * h * 3);
        for (int y = 0; y < h; ++y) {
            const int src = rawH < 0 ? y : h - 1 - y;
            std::copy_n(b.begin() + ptrdiff_t(offset + stride * size_t(src)), size_t(w) * 3,
                        bgr.begin() + ptrdiff_t(size_t(y) * w * 3));
        }
        return true;
    }
};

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
    std::error_code ec;
    const fs::path work = fs::temp_directory_path(ec) / test::TempName("h3_mods_menu_smoke");
    fs::remove_all(work, ec);
    fs::create_directories(work / "Mods", ec);  // no mods: the window's "no mods installed" page
    const std::string shotMenu = (work / "menu.bmp").string();
    const std::string shotA = (work / "a.bmp").string(), shotB = (work / "b.bmp").string();
    const std::string script = (work / "script.txt").string();
    {
        std::ofstream s(script);
        // A click past the intro video (it plays with the playback host on), the bare Options menu's shot, then Mods.
        s << "wait 3000\nclick 5 5\nwait 4000\nclick " << kOptionsX << ' ' << kOptionsY << "\nwait 1500\nmove " << kRestX << ' ' << kRestY << "\nwait 500\nshotbuf " << shotMenu
          << "\n";
        s << "click " << kModsX << ' ' << kModsY << "\nwait 2000\n";
        s << "move " << kRestX << ' ' << kRestY << "\nwait 500\nshotbuf " << shotA << "\n";
        // The menu buttons' places (x 520..770) and the video strip (y 370..470), a few seconds of frames.
        for (int i = 0; i < 12; ++i) {
            s << "move " << 560 + (i % 4) * 50 << ' ' << 60 + i * 40 << "\nwait 150\n";
            s << "move " << 100 + i * 50 << ' ' << 380 + (i % 3) * 40 << "\nwait 150\n";
        }
        s << "move " << kRestX << ' ' << kRestY << "\nwait 1000\nshotbuf " << shotB << "\nquit\n";
    }
    const std::string log = (work / "game.log").string();
    const std::string args = Quote(gameExe) + " --game " + Quote(gameDir) + " --exe " + Quote(exe) + " --user " +
                             Quote(work.string()) + " --mods " + Quote((work / "Mods").string()) + " --script " +
                             Quote(script) + " --hidden --sound --log " + Quote(log) + " --time-limit 120000";
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION gp{};
    std::vector<char> cl(args.begin(), args.end());
    cl.push_back(0);
    if (!CreateProcessA(nullptr, cl.data(), nullptr, nullptr, FALSE, IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW, nullptr,
                        nullptr, &si, &gp)) {
        std::printf("FAIL: cannot start %s\n", gameExe.c_str());
        return 1;
    }
    std::printf("h3_game pid %lu\n", gp.dwProcessId);
    if (WaitForSingleObject(gp.hProcess, 150000) != WAIT_OBJECT_0) {
        std::printf("FAIL: h3_game did not quit in time (killed)\n");
        TerminateProcess(gp.hProcess, 1);
        WaitForSingleObject(gp.hProcess, 10000);
    }
    CloseHandle(gp.hProcess);
    CloseHandle(gp.hThread);

    int failures = 0;
    Shot menu, a, b;
    auto differ = [](const Shot& p, const Shot& q, int x, int y) {
        const size_t at = (size_t(y) * p.w + x) * 3;
        return p.bgr[at] != q.bgr[at] || p.bgr[at + 1] != q.bgr[at + 1] || p.bgr[at + 2] != q.bgr[at + 2];
    };
    if (!menu.Load(shotMenu) || !a.Load(shotA) || !b.Load(shotB) || a.w != b.w || a.h != b.h || menu.w != a.w ||
        menu.h != a.h || a.w < kWinX + kWinW || a.h < kWinY + kWinH) {
        std::printf("FAIL: the shots are missing or unreadable (%s)\n", work.string().c_str());
        ++failures;
    } else {
        // The window must be up in the first shot: most of its rectangle unlike the bare menu's (else the test would
        // pass with no window at all).
        int opened = 0;
        for (int y = kWinY; y < kWinY + kWinH; ++y)
            for (int x = kWinX; x < kWinX + kWinW; ++x) opened += differ(menu, a, x, y);
        const bool up = opened * 2 > kWinW * kWinH;
        std::printf("  %s the Mods window opened: %d of %d pixels unlike the bare menu\n", up ? "ok  " : "FAIL", opened,
                    kWinW * kWinH);
        if (!up) ++failures;
        int changed = 0, firstX = -1, firstY = -1;
        for (int y = kWinY; y < kWinY + kWinH; ++y)
            for (int x = kWinX; x < kWinX + kWinW; ++x) {
                if (differ(a, b, x, y) && !changed++) firstX = x, firstY = y;
            }
        std::printf("  %s the Mods window's pixels after the video frames: %d changed", changed ? "FAIL" : "ok  ",
                    changed);
        if (changed) std::printf(" (first at %d,%d)", firstX, firstY);
        std::printf("\n");
        if (changed) ++failures;
    }
    std::string logText;
    {
        std::ifstream l(log);
        logText.assign(std::istreambuf_iterator<char>(l), std::istreambuf_iterator<char>());
    }
    if (logText.find("crash:") != std::string::npos) {
        std::printf("FAIL: a crash in the log\n");
        ++failures;
    }
    if (failures) std::printf("--- game log ---\n%s\n", logText.c_str());
    if (!failures) fs::remove_all(work, ec);
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: h3_mods_menu_smoke <h3_game.exe>\n");
        return 2;
    }
    const int r = Run(argv[1]);
    std::printf(r == 0 ? "PASSED\n" : r == 77 ? "SKIPPED\n" : "FAILED\n");
    return r;
}
