// The list of any recording walked (replay_walk.h), on a screen of the player's size. h3_replay_rows_smoke does the same with the recording it makes.
//
//   h3_replay_walk_smoke <h3_game.exe> <recording.h3r> [<width>x<height> [quick|rounds]]
//
// Exit 0 passed, 1 failed, 77 skipped (no game data). Idle priority, H3_AV_MUTE=1, ended by its own handle.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "replay_walk.h"
#include "test.h"

namespace fs = std::filesystem;

int main(int argc, char** argv) {
    if (argc < 3) return std::printf("usage: h3_replay_walk_smoke <h3_game.exe> <recording.h3r> [<width>x<height>]\n"), 1;
    const char* const exe = std::getenv("H3_GOG_EXE");
    const std::string original = test::OriginalDir();
    if (original.empty() || !exe || !fs::exists(exe)) return std::printf("SKIP: no game data (H3_ORIGINAL_DIR, H3_GOG_EXE)\n"), 77;
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_replay_walk_smoke");
    fs::create_directories(root, ec);
    const auto quote = [](const std::string& s) { return "\"" + s + "\""; };
    int failures = 0;
    const auto check = [&](bool ok, const std::string& what) {
        std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
        std::fflush(stdout);
        failures += !ok;
    };
    const auto run = [&](const std::string& commands, const char* log) {
        constexpr DWORD kLimit = 1500000;  // ms
        std::ofstream(root / "commands.txt") << commands;
        test::Process viewer;
        return viewer.Start(quote(fs::absolute(argv[1]).string()) + " --game " + quote(original) + " --exe " + quote(exe) + " --user " + quote(root.string()) + " --hidden --nosound --resolution " +
                            (argc > 3 ? argv[3] : "1707x1067") + " --time-limit " + std::to_string(kLimit) + " --log " + quote((root / log).string()) + " --replay " + quote(argv[2]) +
                            " --replay-commands " + quote((root / "commands.txt").string())) &&
               viewer.Ended(kLimit);
    };
    test::WalkList(root, run, check, argc > 4 ? argv[4] : "");
    if (failures) std::printf("kept: %s\n", root.string().c_str());
    else fs::remove_all(root, ec);
    std::printf("%s\n", failures ? "FAILED" : "PASSED");
    return failures ? 1 : 0;
}
