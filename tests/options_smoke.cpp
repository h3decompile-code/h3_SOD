// The HD Mod / SoD_SP options reach a started game (task HD-R, h3/mod/builtin_options.h): h3_game started hidden on a
// test map (a new game through the menus by --script, as control_smoke does) three times with its own user folder:
//   off  no h3_mod.ini: the log says SoD_SP is off and the new game noted no SoD_SP change;
//   on   h3_mod.ini switches both groups on ([Mod.sodsp] / [Mod.hd] Enabled=1, one row each): the log says
//        SoD_SP is on, and the new game noted HD.SoD's second clearEventRecords after newMap (App::NewMapWith),
//        which only an HD group in force makes.
//   update  h3_mod.ini marked Values=all without a key for one HD option: it takes the preset's value (on).
// With --window, a further run opens the Mods window from the main menu, switches the HD Mod group on by a click and
// closes it: h3_mod.ini then has [Mod.hd] Enabled=1 (the window's part, HD-R part 2). On the way it checks the two
// faults found in play (screen buffer shots, scripted):
//   scroll  the SoD_SP list (longer than the window) moves with the mouse wheel, Home brings back the first rows,
//           Page Down moves it on;
//   close   the screen buffer after Return is the main menu as it was before the window opened (the window saved
//           its background only after drawing itself, so the close put the window back).
//
//   h3_options_smoke <h3_game.exe>
//
// Exit 0 passed, 1 failed, 77 skipped (no game data). The game runs at Idle priority with H3_AV_MUTE=1 and is killed
// by its own process handle (never by name) when it runs out of time.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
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

std::string ReadText(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// One h3_game run in `work` with the script; the log's text ("" when it did not run).
std::string RunGame(const std::string& gameExe, const std::string& gameDir, const std::string& exe,
                    const fs::path& work, const std::string& map, const std::string& scriptText) {
    const std::string script = (work / "script.txt").string();
    {
        std::ofstream s(script);
        s << scriptText;
    }
    const std::string log = (work / "game.log").string();
    std::error_code ec;
    fs::remove(log, ec);
    fs::create_directories(work / "Mods", ec);
    std::string args = Quote(gameExe) + " --game " + Quote(gameDir) + " --exe " + Quote(exe) + " --user " +
                       Quote(work.string()) + " --mods " + Quote((work / "Mods").string()) + " --script " +
                       Quote(script) + " --hidden --nosound --log " + Quote(log) + " --time-limit 120000";
    if (!map.empty()) args += " --map " + Quote(map);
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION gp{};
    std::vector<char> cl(args.begin(), args.end());
    cl.push_back(0);
    if (!CreateProcessA(nullptr, cl.data(), nullptr, nullptr, FALSE, IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW, nullptr,
                        nullptr, &si, &gp)) {
        std::printf("  cannot start %s\n", gameExe.c_str());
        return "";
    }
    if (WaitForSingleObject(gp.hProcess, 150000) != WAIT_OBJECT_0) {
        std::printf("  h3_game did not quit in time (killed)\n");
        TerminateProcess(gp.hProcess, 1);
        WaitForSingleObject(gp.hProcess, 10000);
    }
    CloseHandle(gp.hProcess);
    CloseHandle(gp.hThread);
    return ReadText(log);
}

bool Has(const std::string& text, const std::string& what) { return text.find(what) != std::string::npos; }

// A 24-bit BMP (Platform::SaveBmp's) as rows of BGR from the top; empty when unreadable.
struct Image {
    int w = 0, h = 0;
    std::vector<unsigned char> bgr;
    const unsigned char* At(int x, int y) const { return &bgr[(size_t(y) * size_t(w) + size_t(x)) * 3]; }
};
Image ReadBmp(const fs::path& path) {
    Image img;
    const std::string d = ReadText(path);
    if (d.size() < 54 || d[0] != 'B' || d[1] != 'M') return img;
    auto i32 = [&](size_t at) {
        return int(uint32_t(uint8_t(d[at])) | uint32_t(uint8_t(d[at + 1])) << 8 | uint32_t(uint8_t(d[at + 2])) << 16 |
                   uint32_t(uint8_t(d[at + 3])) << 24);
    };
    const int offset = i32(10), w = i32(18), h = i32(22);
    const int bits = uint8_t(d[28]) | uint8_t(d[29]) << 8;
    if (bits != 24 || w <= 0 || h == 0) return img;
    const int rows = h < 0 ? -h : h;
    const size_t stride = (size_t(w) * 3 + 3) & ~size_t(3);
    if (d.size() < size_t(offset) + stride * size_t(rows)) return img;
    img.w = w, img.h = rows;
    img.bgr.resize(size_t(w) * size_t(rows) * 3);
    for (int y = 0; y < rows; ++y) {
        const int src = h < 0 ? y : rows - 1 - y;  // bottom-up unless the height is negative
        std::memcpy(&img.bgr[size_t(y) * size_t(w) * 3], d.data() + offset + stride * size_t(src), size_t(w) * 3);
    }
    return img;
}
// The pixels of [x0, x1) x [y0, y1) that differ; -1 when either image is missing or the sizes differ.
int Differ(const Image& a, const Image& b, int x0, int y0, int x1, int y1) {
    if (a.w == 0 || a.w != b.w || a.h != b.h) return -1;
    int n = 0;
    for (int y = y0; y < y1 && y < a.h; ++y)
        for (int x = x0; x < x1 && x < a.w; ++x)
            if (std::memcmp(a.At(x, y), b.At(x, y), 3) != 0) ++n;
    return n;
}

int Run(const std::string& gameExe, bool window) {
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
    const std::string map = "A Hard Journey.h3m";
    if (!fs::exists(fs::path(gameDir) / "Maps" / map)) {
        std::printf("SKIP: no test map %s\n", map.c_str());
        return 77;
    }
    // The main menu's New Game, Single Scenario, Begin with the lobby's defaults on --map; then the map's start.
    const std::string newGame = "wait 1500\nclick 620 70\nwait 800\nclick 650 70\nwait 2500\nclick 495 553\n"
                                "wait 8000\nquit\n";
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_options_smoke");
    fs::remove_all(root, ec);
    std::vector<std::string> logs;

    // off: no h3_mod.ini
    const fs::path off = root / "off";
    fs::create_directories(off, ec);
    const std::string offLog = RunGame(gameExe, gameDir, exe, off, map, newGame);
    logs.push_back(offLog);
    Check(Has(offLog, "options: SoD_SP off"), "off: SoD_SP off at start-up");
    Check(Has(offLog, "newMap: "), "off: the new game started");
    Check(!Has(offLog, "options changed: "), "off: no option change noted");

    // on: the group switched on in h3_mod.ini (its shipped values)
    const fs::path on = root / "on";
    fs::create_directories(on / "H3SOD_Data", ec);
    {
        std::ofstream ini(on / "H3SOD_Data" / "h3_mod.ini");
        // as the game writes it: a missing key is the declared default (off), so the values are listed
        ini << "[Mod.sodsp]\nEnabled=1\n[Mod.sodsp.Rules]\nPreset=sodsp\nfixResourcesOverflow=1\n"
               "[Mod.hd]\nEnabled=1\n[Mod.hd.Rules]\nPreset=hd\nsodNewMapClearRecords=1\n";
    }
    const std::string onLog = RunGame(gameExe, gameDir, exe, on, map, newGame);
    logs.push_back(onLog);
    Check(Has(onLog, "options: SoD_SP on"), "on: SoD_SP on at start-up");
    Check(Has(onLog, "newMap: "), "on: the new game started");
    Check(Has(onLog, "options changed: HD.SoD: newMap's records cleared"), "on: the new game noted HD.SoD's fix");

    // update: a file of today's format without a key for sodNewMapClearRecords, as if an update had added it: the
    // selected preset's value (on) is in force, while the listed fixTavernRumours=0 stays off in the file
    const fs::path update = root / "update";
    fs::create_directories(update / "H3SOD_Data", ec);
    {
        std::ofstream ini(update / "H3SOD_Data" / "h3_mod.ini");
        ini << "[Mod.hd]\nSettingsVersion=1\nPreset=hd\nCustom=1\nEnabled=1\nValues=all\n"
               "[Mod.hd.Rules]\nSettingsVersion=1\nPreset=hd\nCustom=1\nValues=all\nfixTavernRumours=0\n";
    }
    const std::string updateLog = RunGame(gameExe, gameDir, exe, update, map, newGame);
    logs.push_back(updateLog);
    Check(Has(updateLog, "options changed: HD.SoD: newMap's records cleared"),
          "update: an option the file does not know takes the preset's value");

    if (window) {
        // The main menu's Options, their Mods entry, HD Mod (the second in the panel), its switch, Return.
        const fs::path ui = root / "window";
        fs::create_directories(ui, ec);
        // (the window at 16,12: HD Mod at 64,139, the mod's switch at 744,42, Return at 112,553). First SoD_SP (shown
        // first): its switch on, the list scrolled by the wheel and the keys.
        auto shot = [&](const char* name) { return "shotbuf " + (ui / name).string() + "\n"; };
        const std::string script = "wait 3000\n" + shot("menu_before.bmp") +
                                   "click 637 307\nwait 1500\nclick 626 218\nwait 1500\nclick 744 42\nwait 800\n" + shot("list_top.bmp") +
                                   "wheel -3\nwait 800\n" + shot("list_wheel.bmp") +       //
                                   "key 0x47\nwait 800\n" + shot("list_home.bmp") +        // Home
                                   "key 0x51\nwait 800\n" + shot("list_pagedown.bmp") +    // Page Down
                                   "wheel 1\nwait 800\nclick 64 139\nwait 800\nclick 744 42\nwait 800\n"
                                   "shot " + (ui / "hd_on.bmp").string() + "\nclick 112 553\nwait 1500\nclick 626 511\nwait 1500\n" +
                                   shot("menu_after.bmp") + "quit\n";
        const std::string log = RunGame(gameExe, gameDir, exe, ui, "", script);
        logs.push_back(log);
        const std::string ini = ReadText(ui / "H3SOD_Data" / "h3_mod.ini");
        Check(Has(ini, "[Mod.hd]") && Has(ini, "Enabled=1"), "window: HD Mod switched on in h3_mod.ini");
        Check(Has(ini, "Values=all") && Has(ini, "sodNewMapClearRecords=1") && Has(ini, "nagaBank=0"),
              "window: h3_mod.ini lists every value, the switched off ones too");
        // the option rows (screen 232..742 x 112..500: under the header, above the hint box)
        const Image top = ReadBmp(ui / "list_top.bmp"), wheel = ReadBmp(ui / "list_wheel.bmp"),
                    home = ReadBmp(ui / "list_home.bmp"), pageDown = ReadBmp(ui / "list_pagedown.bmp");
        auto rows = [](const Image& a, const Image& b) { return Differ(a, b, 232, 112, 742, 500); };
        Check(rows(top, wheel) > 0, "scroll: the wheel moved the option list");
        Check(rows(top, home) == 0, "scroll: Home showed the first rows again");
        Check(rows(top, pageDown) > 0 && rows(wheel, pageDown) > 0, "scroll: Page Down moved the list on");
        const Image before = ReadBmp(ui / "menu_before.bmp"), after = ReadBmp(ui / "menu_after.bmp");
        const int changed = Differ(before, after, 0, 0, before.w, before.h);
        Check(changed == 0, "close: the main menu restored under the window (" + std::to_string(changed) +
                                " pixels differ)");
    }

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
        std::printf("usage: h3_options_smoke <h3_game.exe> [--window]\n");
        return 2;
    }
    const bool window = argc > 2 && std::string(argv[2]) == "--window";
    const int r = Run(argv[1], window);
    std::printf(r == 0 ? "PASSED\n" : r == 77 ? "SKIPPED\n" : "FAILED\n");
    return r;
}
