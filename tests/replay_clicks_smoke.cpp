// Two quick clicks that HD Mod takes for a double one: on a reward of a chest (the second is Enter's press) and on a skill of the level-up window (the second
// takes it). What the game made of them is in the recording, and a repeat, whose clicks come at another pace, goes the same way.
//
//   h3_replay_clicks_smoke <h3_game.exe>
//
// Exit 0 passed, 1 failed, 77 skipped (no game data). Idle priority, H3_AV_MUTE=1, ended by its own handle.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "deeds_map.h"
#include "replay_rig.h"
#include "test.h"

namespace fs = std::filesystem;
using test::Json;
using test::Pipe;
using test::Process;

namespace {

int failures = 0;
void Check(bool ok, const std::string& what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    std::fflush(stdout);
    if (!ok) ++failures;
}
std::string Quote(const std::string& s) { return "\"" + s + "\""; }
std::string ReadText(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), {});
}

int Run(const std::string& exe) {
    std::string reference;
    if (const char* e = std::getenv("H3_GOG_EXE")) reference = e;
#ifdef H3_GOG_EXE
    if (reference.empty()) reference = H3_GOG_EXE;
#endif
    const std::string original = test::OriginalDir();
    if (original.empty() || !fs::exists(reference)) return std::printf("SKIP: no game data (H3_ORIGINAL_DIR, H3_GOG_EXE)\n"), 77;
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_replay_clicks_smoke");
    fs::remove_all(root, ec);
    for (const char* folder : {"Maps", "Mods", "games", "H3SOD_Data"}) fs::create_directories(root / folder, ec);
    std::ofstream(root / "Maps" / "Deeds.h3m", std::ios::binary) << deeds::MakeMap();
    std::ofstream(root / "H3SOD_Data" / "h3_mod.ini") << "[Mod.hd]\nEnabled=1\nPreset=hd\nValues=all\n";
    const auto command = [&](const std::string& log, const std::string& more) {
        return Quote(exe) + " --game " + Quote(original) + " --exe " + Quote(reference) + " --user " + Quote(root.string()) + " --mods " + Quote((root / "Mods").string()) +
               " --hidden --nosound --resolution 800x600 --time-limit 300000 --log " + Quote((root / log).string()) + " " + more;
    };
    const std::string pipe = "h3clicks_" + std::to_string(GetCurrentProcessId());
    {
        Process game;
        Pipe p(pipe);
        Check(game.Start(command("game.log", "--maps " + Quote((root / "Maps").string()) + " --map Deeds.h3m --seed 1 --control " + pipe + " --record " +
                                                 Quote((root / "rec").string()))) &&
                  p.Connect() && p.Waits("menu", 60000) && p.Click(620, 70, "menu") && p.Click(650, 70, "menu") && p.Click(495, 553, "adventure") && p.Order("yes").empty(),
              "a new game");
        const auto click = [&](int x, int y, const char* press) {
            Json at = Json::Object();
            at["x"] = x, at["y"] = y;
            if (press) at["press"] = press;
            p.Call("input.click", at);
        };
        const auto becomes = [&](const char* text, bool there) {
            for (const ULONGLONG until = GetTickCount64() + 20000; GetTickCount64() < until; Sleep(50))
                if ((p.Window().find(text) != std::string::npos) == there) return true;
            return false;
        };
        constexpr const char* kLevelUp = "LevelUpWindow";
        const std::string went = p.Order("go 17 23 5");
        Check(went.empty(), "the hero comes to the chest " + went);
        click(460, 345, "double");  // the experience
        const bool chosen = becomes(kLevelUp, true);
        Check(chosen, "a double click takes it: the hero's new level" + (chosen ? "" : "\n    " + p.Window()));
        click(350, 412, nullptr), click(350, 412, nullptr);
        const bool taken = becomes(kLevelUp, false);
        Check(taken, "two quick clicks take the skill" + (taken ? "" : "\n    " + p.Window()));
        const std::string on = p.Order("go 19 24 5");
        p.Order("yes");
        for (const char* key : {"key s", "key a", "key enter"}) p.Order(key);
        p.Order("yes");
        p.Call("app.quit");
        Check(game.Ended(60000), "the game ends " + on);
    }
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(root / "rec", ec))
        if (e.path().extension() == ".h3r") files.push_back(e.path());
    Check(files.size() == 1, "one recording");
    if (!failures) {
        const fs::path text = root / "text";
        (void)std::system(("\"" + Quote((fs::path(exe).parent_path() / "h3_replay_file.exe").string()) + " unpack " + Quote(files[0].string()) + " " + Quote(text.string()) + "\"").c_str());
        std::string lines;
        for (const auto& e : fs::directory_iterator(text, ec))
            if (e.path().filename().string().rfind("seg_", 0) == 0) lines += ReadText(e.path());
        const size_t skill = lines.find(" double");
        Check(skill != std::string::npos && lines.find(" double", skill + 1) == std::string::npos, "the click that took the skill says so, no other one");
        const size_t enter = lines.find("in key 0x1c");
        Check(enter < skill, "the double click on the reward is Enter's key");
        std::ofstream(root / "commands.txt") << "speed 16\nplay\nsay end\njump 2\nplay\nsay again\nquit\n";
        const std::string replay = "--replay " + Quote(files[0].string());
        const std::pair<const char*, std::string> passes[] = {{"hidden.log", " --replay-index"}, {"shown.log", " --replay-commands " + Quote((root / "commands.txt").string())}};
        for (const auto& [log, more] : passes) {
            Process viewer;
            Check(viewer.Start(command(log, replay + more)) && viewer.Ended(300000), std::string(log) + ": ended");
            const std::string said = ReadText(root / log);
            for (const char* parted : {"goes another way", "is not this one's", "differs from the recording", "is not the recorded state"})
                Check(!said.empty() && said.find(parted) == std::string::npos, std::string(log) + ": nothing \"" + parted + "\"");
            if (std::string(log) == "shown.log")
                for (const char* end : {"replay: end ", "replay: again "}) {
                    const size_t at = said.find(end);
                    const std::string line = at == std::string::npos ? "" : said.substr(at, said.find_first_of("\r\n", at) - at);
                    Check(line.find(" trouble 0 went 0 others 0") != std::string::npos, "the same to the end: " + line);
                }
        }
        // Without the word it is what the builds before 2026-12-28 made: its repeat is lost at that window. So the checks above see the fault.
        for (const auto& e : fs::directory_iterator(text, ec)) {
            if (e.path().filename().string().rfind("seg_", 0) != 0) continue;
            std::string segment = ReadText(e.path());
            const std::string word = " double";
            if (const size_t at = segment.find(word); at != std::string::npos) segment.erase(at, word.size());
            std::ofstream(e.path(), std::ios::binary) << segment;
        }
        const fs::path old = root / "old.h3r";
        (void)std::system(("\"" + Quote((fs::path(exe).parent_path() / "h3_replay_file.exe").string()) + " pack " + Quote(text.string()) + " " + Quote(old.string()) + "\"").c_str());
        Process viewer;
        Check(fs::exists(old) && viewer.Start(command("old.log", "--replay " + Quote(old.string()) + " --replay-commands " + Quote((root / "commands.txt").string()))) &&
                  viewer.Ended(300000), "without the word: ended");
        const std::string said = ReadText(root / "old.log");
        Check(said.find("replay: end ") != std::string::npos && said.find("trouble 0", said.find("replay: end ")) == std::string::npos, "without the word the repeat goes another way");
    }
    if (failures) std::printf("kept: %s\n", root.string().c_str());
    else fs::remove_all(root, ec);
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return std::printf("usage: h3_replay_clicks_smoke <h3_game.exe>\n"), 1;
    return Run(fs::absolute(argv[1]).make_preferred().string());
}
