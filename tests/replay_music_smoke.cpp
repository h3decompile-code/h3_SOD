// The music at every stop of the viewer is the one the game would have there: a battle's theme, the results' tune, the town's, the land's.
//
//   h3_replay_music_smoke <h3_game.exe> <recording.h3r> [<before a battle> <its first wait> <later in it> <another battle> <results> <a town> <the map>]
//
// The steps are those of "jump", by default the ones of the recording "Paragon AI days 1-8". Muted: the names and the streams' states are read from
// the log. Exit 0 passed, 1 failed, 77 skipped (no game data). Idle priority, ended by its own handle.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include "replay_rig.h"
#include "test.h"

namespace fs = std::filesystem;

namespace {

struct Heard {
    std::string name;  // empty: silence
    long long position = 0;
    bool found = false;
};

// "replay: music <at> place <place> stream <name> handle <n> status <n> position <n> ..."
Heard HeardAt(const std::string& log, const std::string& at) {
    Heard h;
    const size_t from = log.find("replay: music " + at + " place ");
    if (from == std::string::npos) return h;
    const std::string line = log.substr(from, log.find('\n', from) - from);
    const auto after = [&](const std::string& word) {
        const size_t i = line.find(word);
        return i == std::string::npos ? std::string() : line.substr(i + word.size());
    };
    h.found = true;
    h.position = std::atoll(after(" position ").c_str());
    constexpr int kPlaying = 4;
    const std::string stream = after(" stream ");
    if (std::atoi(after(" status ").c_str()) == kPlaying) h.name = stream.substr(0, stream.find(" handle "));
    std::transform(h.name.begin(), h.name.end(), h.name.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; });
    return h;
}

bool OneOf(const std::string& name, std::initializer_list<const char*> names) {
    return std::any_of(names.begin(), names.end(), [&](const char* n) { return name == n; });
}
bool Theme(const std::string& n) { return OneOf(n, {"combat01", "combat02", "combat03", "combat04"}); }
bool Results(const std::string& n) { return OneOf(n, {"win battle", "losecombat", "defend castle", "retreat battle", "surrender battle", "losecastle"}); }
bool Land(const std::string& n) { return OneOf(n, {"water", "grass", "snow", "swamp", "lava", "sand", "dirt", "rough", "underground"}); }
bool Town(const std::string& n) { return !n.empty() && !Theme(n) && !Results(n) && !Land(n) && n.rfind("aitheme", 0) != 0; }

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return std::printf("usage: h3_replay_music_smoke <h3_game.exe> <recording.h3r> [<seven steps>]\n"), 1;
    const char* const exe = std::getenv("H3_GOG_EXE");
    const std::string original = test::OriginalDir();
    if (original.empty() || !exe || !fs::exists(exe)) return std::printf("SKIP: no game data (H3_ORIGINAL_DIR, H3_GOG_EXE)\n"), 77;
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    std::vector<std::string> steps = {"17", "22", "24", "141", "365", "103", "383"};
    for (size_t i = 0; i < steps.size() && int(i) + 3 < argc; ++i) steps[i] = argv[i + 3];
    const std::string before = steps[0], first = steps[1], later = steps[2], other = steps[3], results = steps[4], town = steps[5], map = steps[6];
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_replay_music_smoke");
    fs::create_directories(root, ec);
    const auto quote = [](const std::string& s) { return "\"" + s + "\""; };
    int failures = 0;
    const auto check = [&](bool ok, const std::string& what) {
        std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
        std::fflush(stdout);
        failures += !ok;
    };

    struct Stop {
        std::string at;
        std::function<bool(const std::string&)> right;
    };
    std::vector<Stop> stops;
    std::ostringstream c;
    static constexpr int kSettles = 3500;  // ms: one tune fades out for a second, the next one comes in; a lost one is asked for again
    const auto stop = [&](const std::string& at, bool (*right)(const std::string&), int ms = kSettles) {
        c << "wait " << ms << "\nmusic " << at << "\nsay " << at << "\n";
        stops.push_back({at, right});
    };
    const auto jump = [&](const std::string& to, const std::string& at, bool (*right)(const std::string&)) { c << "jump " << to << "\n", stop(at, right); };
    c << "index\n";
    jump(map, "map", Land);
    jump(first, "battle_from_map", Theme);
    jump(later, "later_in_it", Theme);
    jump(first, "back_in_it", Theme);
    jump(other, "another_battle", Theme);
    jump(first, "the_first_again", Theme);
    jump(map, "map_from_battle", Land);
    jump(other, "battle_again", Theme);
    jump(town, "town_from_battle", Town);
    jump(results, "results", Results);
    jump(map, "map_from_results", Land);
    jump(first, "battle_before_until", Theme);
    c << "until battle\n", stop("the_battles_end", [](const std::string& n) { return Theme(n) || Results(n) || Land(n); });
    // Played from the map into the battle and stopped while its opening sounds; another program comes to the front and goes.
    constexpr int kInto = 3200, kOpening = 11000;  // ms: the hero walks in; the longest opening
    const auto into = [&] { c << "jump " << before << "\nwait 1500\nspeed 1\nalong\nwait " << kInto << "\npause\n"; };
    into();
    stop("played_into", Theme, kOpening);
    into();
    c << "front 0\nwait 1500\nfront 1\n";
    stop("after_another_program", Theme, kOpening);
    // Away while the opening sounds, into another battle's first wait.
    into();
    jump(other, "from_an_opening", Theme);
    c << "quit\n";

    const fs::path list = root / "commands.txt", logFile = root / "game.log";
    std::ofstream(list) << c.str();
    {
        constexpr DWORD kLimit = 400000;  // ms
        test::Process game;
        const bool ended = game.Start(quote(fs::absolute(argv[1]).string()) + " --game " + quote(original) + " --exe " + quote(exe) + " --user " + quote(root.string()) +
                                      " --hidden --sound --fps 0 --color-depth 32 --resolution 1200x800 --output gdi --time-limit " + std::to_string(kLimit) + " --log " +
                                      quote(logFile.string()) + " --replay " + quote(argv[2]) + " --replay-commands " + quote(list.string())) &&
                           game.Ended(kLimit);
        check(ended, "the game runs to its end");
    }
    std::ostringstream text;
    text << std::ifstream(logFile, std::ios::binary).rdbuf();
    const std::string log = text.str();
    for (const Stop& s : stops) {
        const Heard h = HeardAt(log, s.at);
        check(h.found && s.right(h.name), s.at + ": " + (!h.found ? "not reached" : h.name.empty() ? "silence" : h.name));
        const size_t said = log.find("replay: " + s.at + " step ");
        check(said != std::string::npos && log.substr(said, log.find('\n', said) - said).find(" trouble 0 ") != std::string::npos, s.at + ": as recorded");
    }
    // The theme goes on from row to row: neither another one nor from its beginning.
    const Heard one = HeardAt(log, "battle_from_map"), two = HeardAt(log, "later_in_it"), three = HeardAt(log, "back_in_it");
    check(one.name == two.name && two.name == three.name && one.position < two.position && two.position - one.position >= kSettles - 500 &&
              three.position - two.position >= kSettles - 500,
          "one theme, unbroken, from place to place of a battle (" + std::to_string(one.position) + ", " + std::to_string(two.position) + ", " + std::to_string(three.position) + " ms)");
    if (failures) std::printf("kept: %s\n", root.string().c_str());
    else fs::remove_all(root, ec);
    std::printf("%s\n", failures ? "FAILED" : "PASSED");
    return failures ? 1 : 0;
}
