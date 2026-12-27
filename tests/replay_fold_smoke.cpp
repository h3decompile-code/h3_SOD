// One change is one change of the picture, and none waits for the mouse. The viewer's list is folded and unfolded at places of any recording (the map, a town,
// a battle, an open window), on a pause and while it is played; then "play on from here" at each. No mouse or key message comes from outside.
//
//   h3_replay_fold_smoke <h3_game.exe> <recording.h3r> [<width>x<height> [<step>...]]
//
// Checked: every picture presented between the two is one of the two (but for what is animated); 100 ms after each command what was presented last is what the
// game shows; the game's state is not changed; after "play on" the game has the player's whole size at once. The same with both outputs, and the menus and the
// map of the ordinary game. Exit 0 passed, 1 failed, 77 skipped (no game data). Idle priority, H3_AV_MUTE=1, ended by its own handle.
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "replay_picture.h"
#include "replay_rig.h"
#include "test.h"

namespace fs = std::filesystem;

using test::Apart;
using test::Lines;
using test::Picture;
using test::ReadBmp;

int main(int argc, char** argv) {
    if (argc < 3) return std::printf("usage: h3_replay_fold_smoke <h3_game.exe> <recording.h3r> [<width>x<height> [<step>...]]\n"), 1;
    const char* const exe = std::getenv("H3_GOG_EXE");
    const std::string original = test::OriginalDir();
    if (original.empty() || !exe || !fs::exists(exe)) return std::printf("SKIP: no game data (H3_ORIGINAL_DIR, H3_GOG_EXE)\n"), 77;
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_replay_fold_smoke");
    fs::create_directories(root, ec);
    const auto quote = [](const std::string& s) { return "\"" + s + "\""; };
    int failures = 0;
    const auto check = [&](bool ok, const std::string& what) {
        std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
        std::fflush(stdout);
        failures += !ok;
    };
    const std::string size = argc > 3 ? argv[3] : "1707x1067";
    const auto run = [&](const std::string& commands, const std::string& name, const std::string& output, bool viewer) {
        constexpr DWORD kLimit = 900000;  // ms
        const fs::path list = root / (name + ".txt");
        std::ofstream(list) << commands;
        test::Process game;
        const bool ended = game.Start(quote(fs::absolute(argv[1]).string()) + " --game " + quote(original) + " --exe " + quote(exe) + " --user " + quote(root.string()) +
                                      " --hidden --nosound --fps 0 --color-depth 32 --resolution " + size + " " + output + " --time-limit " + std::to_string(kLimit) + " --log " +
                                      quote((root / (name + ".log")).string()) + (viewer ? " --replay " + quote(argv[2]) + " --replay-commands " : std::string(" --seed 1234 --script ")) +
                                      quote(list.string())) &&
                           game.Ended(kLimit);
        const std::vector<std::string> log = Lines(root / (name + ".log"));
        check(ended && std::none_of(log.begin(), log.end(), [](const std::string& l) { return l.find("crash") == 0; }), name + ": runs to its end");
        int yes = 0;
        for (const std::string& l : log) {
            if (l.find("settled ") != 0) continue;
            if (l.find(": yes") != std::string::npos) ++yes;
            else check(false, name + ": " + l);
        }
        const auto asked = [&] {
            int n = 0;
            std::istringstream in(commands);
            for (std::string l; std::getline(in, l);) n += l.rfind("settled ", 0) == 0;
            return n;
        }();
        check(yes == asked, name + ": the last picture shown is the game's own, " + std::to_string(yes) + " of " + std::to_string(asked) + " times");
        return log;
    };

    std::vector<int> steps;
    for (int i = 4; i < argc; ++i) steps.push_back(std::atoi(argv[i]));
    if (steps.empty()) {
        constexpr int kPlaces = 12;
        int all = 0;
        for (const std::string& l : run("index\njump 1\nquit\n", "index", "--output gdi", true))
            if (const size_t of = l.find(" of "); l.find("replay: stands before step") == 0 && of != std::string::npos) all = std::atoi(l.c_str() + of + 4);
        check(all > 0, "the recording's steps: " + std::to_string(all));
        for (int i = 1; i <= kPlaces && all > kPlaces; ++i) steps.push_back(all * i / (kPlaces + 1));
    }
    const char* const kOutputs[][2] = {{"d3d11", "--output d3d11 --vsync 1"}, {"gdi", "--output gdi"}};
    for (const auto& [name, output] : kOutputs) {
        const fs::path shown = root / name;
        fs::create_directories(shown, ec);
        std::ostringstream c;
        c << "index\nsettling\n";
        for (const int s : steps) {
            c << "jump " << s << "\nsettled jump\nwait 500\nsay before-" << s << "\nwinshot " << (shown / (std::to_string(s) + "_was.bmp")).string() << "\n";
            for (const char* to : {"1", "0"})
                c << "frames " << (shown / (std::to_string(s) + "_" + to + "_")).string() << "\ncompact " << to << "\nsettled fold\nwait 300\nframes\nwait 50\n";
            c << "say after-" << s << "\nalong\nwait 300\ncompact 1\nwait 900\ncompact 0\nwait 900\npause\nwait 100\nsettled pause\n";
        }
        const std::vector<std::string> log = run(c.str() + "quit\n", std::string("fold-") + name, output, true);
        for (const int s : steps) {
            std::string state[2];
            for (const std::string& l : log)
                for (int i = 0; i < 2; ++i)
                    if (l.find((i ? "replay: after-" : "replay: before-") + std::to_string(s) + " ") == 0)
                        if (const size_t at = l.find(" state "); at != std::string::npos) state[i] = l.substr(at, l.find(" trouble") - at);
            check(!state[0].empty() && state[0] == state[1], std::string(name) + " step " + std::to_string(s) + ": the state is the same" + state[0]);
            constexpr double kAnimated = 0.05;
            Picture old = ReadBmp(shown / (std::to_string(s) + "_was.bmp"));
            for (const char* to : {"1", "0"}) {
                std::vector<fs::path> files;
                const std::string begins = std::to_string(s) + "_" + to + "_";
                for (const auto& f : fs::directory_iterator(shown, ec))
                    if (f.path().filename().string().rfind(begins, 0) == 0) files.push_back(f.path());
                std::sort(files.begin(), files.end());
                if (files.empty()) {
                    check(false, "no picture of " + begins);
                    continue;
                }
                const Picture now = ReadBmp(files.back());
                int others = 0;
                bool came = false;
                for (const fs::path& f : files) {
                    const Picture p = ReadBmp(f);
                    const bool isNew = Apart(p, now) <= kAnimated;
                    if (!isNew && (came || Apart(p, old) > kAnimated)) ++others;
                    came = came || isNew;
                }
                check(!others && Apart(old, now) > kAnimated, std::string(name) + " step " + std::to_string(s) + (to[0] == '1' ? " folded" : " unfolded") + ": " +
                                                                  std::to_string(files.size()) + " pictures, others: " + std::to_string(others));
                old = now;
            }
        }
        for (const auto& f : fs::directory_iterator(shown, ec))
            if (!failures) fs::remove(f.path(), ec);
    }
    // A jump from under a held right button's text on the map: the next such text, in a town, stands where it stands without that, and the pointer is there.
    std::string places[3];  // a step on the map, one in a town, one in a battle
    for (const std::string& l : Lines(root / "fold-gdi.log"))
        for (int i = 0; i < 3; ++i)
            if (l.find("replay: before-") == 0 && l.find(std::string(" place ") + "MTB"[i]) != std::string::npos && places[i].empty()) places[i] = l.substr(std::strlen("replay: before-"), l.find(" step ") - std::strlen("replay: before-"));
    if (places[0].empty() || places[1].empty()) {
        std::printf("  (no map and town among the steps: a jump from under a text is not looked at)\n");
    } else {
        const int w = std::atoi(size.c_str()), h = std::atoi(size.c_str() + size.find('x') + 1);
        constexpr int kAboveEdge = 82;  // the map's last row whole on the screen: the text there is as low as it gets
        constexpr int kFortX = 1000, kFortY = 420;  // the fort of day 7's swamp town at 1707x1067
        constexpr const char* kKinds[] = {"plain", "held"};
        for (int held = 0; held < 2; ++held) {
            std::ostringstream c;
            c << "index\nsettling\njump " << places[0] << "\nwait 500\n";
            if (held) c << "right " << w / 3 << " " << h - kAboveEdge << "\nwait 400\nshot " << (root / "text.bmp").string() << "\n";
            else c << "shot " << (root / "no-text.bmp").string() << "\n";
            c << "jump " << places[1] << "\nwait 500\n" << (held ? "release\nwait 200\n" : "") << "watch " << (root / (std::string(kKinds[held]) + "-shown.txt")).string()
              << "\nmouse " << w / 2 << " " << h * 2 / 5 << "\nwait 500\nwatch\nshot "
              << (root / (std::string(kKinds[held]) + "-town.bmp")).string() << "\nright " << kFortX << " " << kFortY
              << "\nwait 400\nshot " << (root / (std::string(kKinds[held]) + ".bmp")).string() << "\nrelease\nwait 200\n";
            run(c.str() + "quit\n", std::string("text-") + kKinds[held], std::string(kOutputs[1][1]) + " --system-cursor 1", true);
            const std::vector<std::string> seen = Lines(root / (std::string(kKinds[held]) + "-shown.txt"));
            check(!seen.empty() && seen.back().find(" none") == std::string::npos, std::string("the pointer is there, ") + kKinds[held] + ": " + (seen.empty() ? "nothing shown" : seen.back()));
        }
        constexpr double kText = 0.005, kSame = 0.01;
        check(Apart(ReadBmp(root / "no-text.bmp"), ReadBmp(root / "text.bmp")) > kText, "a text was open on the map");
        check(Apart(ReadBmp(root / "plain-town.bmp"), ReadBmp(root / "plain.bmp")) > kText, "a text was open in the town");
        const double apart = Apart(ReadBmp(root / "plain.bmp"), ReadBmp(root / "held.bmp"));
        check(apart < kSame, "the town's text stands where it does without that: " + std::to_string(apart));
    }
    // "To the end of the battle", then "To the map after it": the play stands at the results, and goes on from the map if it went on before.
    if (places[2].empty()) std::printf("  (no battle among the steps: its end is not looked at)\n");
    else {
        const int w = std::atoi(size.c_str()), h = std::atoi(size.c_str() + size.find('x') + 1);
        constexpr int kFromRight = 175, kFromBottom = 21;  // the wide button under the list
        const std::string press = "press " + std::to_string(w - kFromRight) + " " + std::to_string(h - kFromBottom) + "\nwait 1200\n";
        const std::string look = "wait 1500\nsay ";
        for (const bool plays : {true, false}) {
            const std::vector<std::string> log = run("speed 1\nindex\njump " + places[2] + "\nwait 300\n" + (plays ? "along stay\nwait 300\n" : "") + press + "say at-end\n" + look + "still-end\n" +
                                                         press + "say at-map\n" + look + "still-map\nquit\n", plays ? "end-playing" : "end-paused", kOutputs[1][1], true);
            const auto step = [&](const std::string& name) {
                for (const std::string& l : log)
                    if (const std::string begins = "replay: " + name + " step "; l.rfind(begins, 0) == 0) return std::atoi(l.c_str() + begins.size());
                return -1;
            };
            const int end = step("at-end"), map = step("at-map"), later = step("still-map");
            check(end > std::atoi(places[2].c_str()) && step("still-end") == end, std::string(plays ? "played" : "paused") + ": it stands at the results, step " + std::to_string(end));
            check(map > end && (plays ? later > map || map > end + 3 : later == map), std::string(plays ? "played" : "paused") + ": after them step " + std::to_string(map) + ", then " + std::to_string(later));
        }
    }
    // Play on: the whole size at once.
    for (const int s : steps) {
        const std::string name = "playon-" + std::to_string(s);
        const std::vector<std::string> log =
            run("index\njump " + std::to_string(s) + "\nwait 500\nsettling\nplayon\nwait 200\nsettled playon\nquit\n", name, kOutputs[0][1], true);
        check(std::any_of(log.begin(), log.end(), [&](const std::string& l) { return l.find("replay: the game is " + size + ", as it stood") == 0; }), name + ": the player's size at once, the state as it was");
    }
    // The ordinary game: its menus, windows over the map, and nothing touched.
    {
        const int w = std::atoi(size.c_str()), h = std::atoi(size.c_str() + size.find('x') + 1);
        for (const auto& [name, output] : kOutputs) {
            std::ostringstream c;
            const auto click = [&](int x, int y, const char* what) { c << "click " << x + (w - 800) / 2 << " " << y + (h - 600) / 2 << "\nwait 700\nwait 100\nsettled " << what << "\n"; };
            constexpr int kEscape = 1, kKingdom = 0x25, kWorld = 0x2f, kInfo = 0x17;  // scan codes
            c << "wait 1500\nsettling\nwait 100\nsettled menu\n";
            click(620, 70, "new game");
            click(650, 70, "scenarios");
            c << "wait 1500\n";
            click(495, 553, "begin");
            c << "wait 4000\nsettled map\n";
            for (const int key : {kKingdom, kWorld, kInfo})
                c << "key " << key << "\nwait 700\nsettled window\nkey " << kEscape << "\nwait 700\nsettled closed\n";
            run(c.str() + "quit\n", std::string("game-") + name, output, false);
        }
    }
    if (failures) std::printf("kept: %s\n", root.string().c_str());
    else fs::remove_all(root, ec);
    std::printf("%s\n", failures ? "FAILED" : "PASSED");
    return failures ? 1 : 0;
}
