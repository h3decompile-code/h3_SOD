// The campaign screens' videos in a running h3_game (the playback host on, muted): h3_game started hidden with
// --sound and a --script through the menus (New Game, Campaign, Restoration of Erathia, the first campaign hovered,
// chosen, a bonus picked, Begin), screenshots taken on the way and checked:
//  - the campaign window's hovered preview animates (two shots of its 200 x 116 rectangle differ): openPreview keeps
//    each row's Bink state (TCampaignWindow GOG 0x45e7c0, campaignWindowHandler 0x45f2f0); before the fix every row's
//    videoOpen closed the previous row's video and the hovered preview stayed a still picture;
//  - the first scenario's prologue (MapTextStruct::play GOG 0x488fb0, video 38 Good1A.smk at y 100) shows a video
//    frame: the band above the subtitles is not black. An install whose archives lack the campaign videos (a CD
//    install's Video.vid: they were on the disc) logs so and that check is skipped.
//
//   h3_video_smoke <h3_game.exe>
//
// Exit 0 passed, 1 failed, 77 skipped (no game data, no video DLLs). The game runs at Idle priority with H3_AV_MUTE=1
// and is killed by its own process handle when it runs out of time.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "test.h"

namespace fs = std::filesystem;

namespace {
int failures = 0;
void Check(bool ok, const std::string& what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++failures;
}
std::string Quote(const std::string& s) { return "\"" + s + "\""; }

// A shot of h3_game's script (Platform::SaveBmp: 800 x 600, 24 bits, bottom-up).
struct Shot {
    static constexpr int kWidth = 800, kHeight = 600, kHeader = 54;
    std::vector<uint8_t> bytes;
    bool Load(const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(f), {});
        return bytes.size() == size_t(kHeader + kWidth * kHeight * 3);
    }
    const uint8_t* At(int x, int y) const { return &bytes[size_t(kHeader + ((kHeight - 1 - y) * kWidth + x) * 3)]; }
};
// The pixels of the rectangle that differ between two shots.
int Differing(const Shot& a, const Shot& b, int x0, int y0, int w, int h) {
    int n = 0;
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x)
            if (std::memcmp(a.At(x, y), b.At(x, y), 3) != 0) ++n;
    return n;
}
// The pixels of the rectangle brighter than near-black.
int Lit(const Shot& s, int x0, int y0, int w, int h) {
    int n = 0;
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x) {
            const uint8_t* p = s.At(x, y);
            if (p[0] + p[1] + p[2] > 48) ++n;
        }
    return n;
}

int Run(const std::string& gameExe) {
    const std::string gameDir = test::OriginalDir();
    if (gameDir.empty() || !fs::exists(fs::path(gameDir) / "Data" / "H3bitmap.lod")) {
        std::printf("SKIP: no game data (H3_ORIGINAL_DIR)\n");
        return 77;
    }
    for (const char* dll : {"SMACKW32.DLL", "BINKW32.DLL", "MSS32.DLL"})
        if (!fs::exists(fs::path(gameDir) / dll)) {
            std::printf("SKIP: no %s in the game folder (the playback host)\n", dll);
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
    const fs::path work = fs::temp_directory_path(ec) / test::TempName("h3_video_smoke");
    fs::remove_all(work, ec);
    fs::create_directories(work / "Games", ec);
    const std::string shot1 = (work / "preview1.bmp").string(), shot2 = (work / "preview2.bmp").string(),
                      shot3 = (work / "prologue.bmp").string();
    const std::string script = (work / "script.txt").string();
    {
        // A click past the intro; the main menu's New Game, the game type's Campaign, the set window's Restoration
        // of Erathia plate; the first campaign's preview (90, 72, 200 x 116) hovered and shot twice; chosen; the
        // briefing's first bonus and Begin; the prologue shot.
        std::ofstream s(script);
        s << "wait 3000\nclick 5 5\nwait 4000\nclick 620 70\nwait 2500\nclick 646 298\nwait 3500\nclick 637 181\n"
             "wait 4000\nmove 190 130\nwait 2500\nshot " << shot1 << "\nwait 700\nshot " << shot2 << "\n"
             "click 190 130\nwait 4000\nclick 506 487\nwait 2000\nclick 549 556\nwait 3000\nshot " << shot3 << "\n"
             "quit\n";
    }
    const std::string log = (work / "game.log").string();
    const std::string args = Quote(gameExe) + " --game " + Quote(gameDir) + " --exe " + Quote(exe) + " --user " +
                             Quote(work.string()) + " --script " + Quote(script) + " --hidden --sound --log " +
                             Quote(log) + " --time-limit 150000";
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    std::vector<char> cl(args.begin(), args.end());
    cl.push_back(0);
    if (!CreateProcessA(nullptr, cl.data(), nullptr, nullptr, FALSE, IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW, nullptr,
                        nullptr, &si, &pi)) {
        std::printf("FAIL: cannot start %s\n", gameExe.c_str());
        return 1;
    }
    std::printf("h3_game pid %lu\n", pi.dwProcessId);
    if (WaitForSingleObject(pi.hProcess, 200000) != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 10000);
        Check(false, "h3_game ended by its script in time");
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    std::string logText;
    {
        std::ifstream f(log);
        logText.assign(std::istreambuf_iterator<char>(f), {});
    }
    if (logText.find("sound and video: off") != std::string::npos) {
        std::printf("SKIP: the playback host did not start\n");
        fs::remove_all(work, ec);
        return 77;
    }
    Shot a, b, p;
    const bool shots = a.Load(shot1) && b.Load(shot2);
    Check(shots, "the campaign window's two shots");
    if (logText.find("CGOOD1.BIK is in none") != std::string::npos || logText.find("cgood1.bik is in none") != std::string::npos) {
        std::printf("  skip the preview check: cgood1.bik is not in this install's archives\n");
    } else if (shots) {
        const int changed = Differing(a, b, 90, 72, 200, 116);
        Check(changed > 200, "the hovered campaign's preview animates (" + std::to_string(changed) + " pixels changed)");
        const int outside = Differing(a, b, 300, 72, 200, 116);
        Check(outside == 0, "nothing else in the window changes (" + std::to_string(outside) + " pixels)");
    }
    const bool prologueShot = p.Load(shot3);
    Check(prologueShot, "the prologue's shot");
    if (logText.find("Good1A.smk is in none") != std::string::npos) {
        std::printf("  skip the prologue check: Good1A.smk is not in this install's archives (a CD install)\n");
    } else if (prologueShot) {
        const int lit = Lit(p, 0, 100, 800, 380);
        Check(lit > 50000, "the prologue's video frame at y 100 (" + std::to_string(lit) + " lit pixels)");
    }
    if (failures) {
        std::printf("the run's folder kept: %s\n", work.string().c_str());
        return 1;
    }
    fs::remove_all(work, ec);
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: h3_video_smoke <h3_game.exe>\n");
        return 2;
    }
    return Run(argv[1]);
}
