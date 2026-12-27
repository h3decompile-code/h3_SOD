// Every end of a battle in the viewer: surrender and flight, in the tactics phase and in a round, the enemy's flight, a victory with levels
// and an artifact, with necromancy, a quick battle. Each is a thing of the battle's list where it was done by hand, the battle's row says how
// it ended, and "to the end of the battle" stops at the window of its results.
//
//   h3_replay_ends_smoke <h3_game.exe> [keep]
//
// Exit 0 passed, 1 failed, 77 skipped (no game data). Idle priority, H3_AV_MUTE=1, ended by its own handle.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "app/replay/entries.h"
#include "app/replay/index_file.h"
#include "deeds_map.h"
#include "replay_rig.h"
#include "test.h"

namespace fs = std::filesystem;
using app::replay::Entry;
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

// How the battle of deeds::kEnds[i] is ended, and what must be seen of it.
struct Way {
    const char* name;
    std::vector<const char*> orders;  // "tactics": the battle has begun with the placing; "round": it is over
    int won, sub;
    int round;  // of the item that tells how it was left; -1: before the first; kNone: no such item is asked for
};
constexpr size_t kAtOnce = 6;  // the enemy flees before anything is done: the results are the first place in that battle
constexpr int kNone = -2, kSurrendered = Entry::kSurrendered, kFled = Entry::kFled;
const Way kWays[] = {
    {"a surrender while placing", {"b surrender"}, 0, kSurrendered, -1},
    {"a flight while placing", {"b retreat"}, 0, kFled, -1},
    {"a surrender in a round", {"b surrender"}, 0, kSurrendered, 0},
    {"a flight in a round", {"b retreat"}, 0, kFled, 0},
    {"a victory with levels and an artifact", {"b auto"}, 1, 0, kNone},
    {"a victory with necromancy", {"b auto"}, 1, 0, kNone},
    {"the enemy's flight", {}, 1, kFled, 0},
    {"a victory", {"b auto"}, 1, 0, kNone},
};

int Run(const std::string& exe, bool keep) {
    std::string reference;
    if (const char* e = std::getenv("H3_GOG_EXE")) reference = e;
#ifdef H3_GOG_EXE
    if (reference.empty()) reference = H3_GOG_EXE;
#endif
    const std::string original = test::OriginalDir();
    if (original.empty() || !fs::exists(reference)) {
        std::printf("SKIP: no game data (H3_ORIGINAL_DIR, H3_GOG_EXE)\n");
        return 77;
    }
    SetConsoleOutputCP(CP_UTF8);
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    std::error_code ec;
    const fs::path top = fs::temp_directory_path(ec) / test::TempName("h3_replay_ends_smoke");
    fs::remove_all(top, ec);
    for (const bool quick : {false, true}) {
        const fs::path root = top / (quick ? "quick" : "field");
        for (const char* folder : {"Maps", "Mods", "games", "H3SOD_Data"}) fs::create_directories(root / folder, ec);
        std::ofstream(root / "Maps" / "Ends.h3m", std::ios::binary) << deeds::MakeEndsMap();
        std::ofstream(root / "H3SOD_Data" / "h3_mod.ini") << "[Mod.hd]\nEnabled=1\nPreset=hd\nValues=all\n[Mod.hd.Rules]\nPreset=hd\nValues=all\nCustom=1\nquickCombat=" << int(quick) << "\n";
        const auto command = [&](const char* log, const std::string& more) {
            return Quote(exe) + " --game " + Quote(original) + " --exe " + Quote(reference) + " --user " + Quote(root.string()) + " --mods " + Quote((root / "Mods").string()) +
                   " --hidden --nosound --resolution 800x600 --time-limit 900000 --log " + Quote((root / log).string()) + " " + more;
        };
        const std::string pipe = "h3ends_" + std::to_string(GetCurrentProcessId()), mode = quick ? "quick, " : "";
        std::vector<int> fought;  // by number in kEnds
        {
            Process game;
            Pipe p(pipe);
            Check(game.Start(command("game.log", "--maps " + Quote((root / "Maps").string()) + " --map Ends.h3m --seed 1 --control " + pipe + " --record " + Quote((root / "rec").string()))) &&
                      p.Connect() && p.Waits("menu", 60000) && p.Click(620, 70, "menu") && p.Click(650, 70, "menu") && p.Click(495, 553, "adventure") && p.Order("yes").empty(),
                  mode + "a new game on our map");
            const auto top1 = [&] {
                const std::string w = p.Window();
                const size_t at = w.find("\"class\":\"");
                return at == std::string::npos ? std::string() : w.substr(at + 9, w.find('"', at + 9) - at - 9);
            };
            for (int i = 0; i < int(std::size(kWays)); ++i) {
                const deeds::End& e = deeds::kEnds[i];
                std::string wrong = p.Order("go " + std::to_string(e.x + 2) + " " + std::to_string(e.y) + " " + std::to_string(e.hero));
                if (!quick && wrong.empty() && top1() == "DialogBox") wrong = p.Order("yes");  // the first placing is explained
                if (!quick)
                    for (const char* order : kWays[i].orders)
                        if (wrong.empty()) wrong = p.Order(order);
                constexpr int kSoon = 100;  // times 50 ms
                for (int k = 0; quick && k < kSoon && top1() == "AdvWindow"; ++k) Sleep(50);  // the results come after the walk
                // Every question and window is agreed to, up to the map.
                constexpr int kMost = 40;
                for (int k = 0; k < kMost && wrong.empty() && top1() != "AdvWindow"; ++k) {
                    const bool level = top1() == "LevelUpWindow";
                    wrong = p.Order("yes");
                    // A level with two skills to choose from: the left one first. Not at once after the level before: HD takes two clicks on a
                    // skill within 0.3 s for a double one, and a recording does not keep that.
                    if (level) Sleep(400);
                    if (level && !wrong.empty()) p.Order("c 350 412"), wrong = top1() == "LevelUpWindow" ? p.Order("yes") : "";
                }
                Check(wrong.empty() && top1() == "AdvWindow", mode + kWays[i].name + ": played" + (wrong.empty() ? "" : ": " + wrong + "\n    " + p.Window()));
                if (!wrong.empty()) return std::printf("kept: %s\n", top.string().c_str()), 1;
                fought.push_back(i);
            }
            std::string wrong;
            for (const char* order : {"key s", "key e", "key enter", "yes"})  // under a name of its own; the last is asked for where it was there
                if (wrong.empty() && (std::string(order) != "yes" || top1() != "AdvWindow")) wrong = p.Order(order);
            Check(wrong.empty() && top1() == "AdvWindow", mode + "saved" + (wrong.empty() ? "" : ": " + wrong + "\n    " + p.Window()));
            p.Call("app.quit");
            Check(game.Ended(60000), mode + "the game ends");
        }
        fs::path recording;
        for (const auto& e : fs::directory_iterator(root / "rec", ec))
            if (e.path().extension() == ".h3r") recording = e.path();
        {
            Process viewer;
            Check(viewer.Start(command("list.log", "--replay " + Quote(recording.string()) + " --replay-index")) && viewer.Ended(620000), mode + "the list is made");
        }
        std::vector<Entry> all;
        for (const auto& e : fs::recursive_directory_iterator(root, ec)) {
            if (e.path().filename() != "index.txt") continue;
            std::ifstream in(e.path(), std::ios::binary);
            app::replay::IndexFile index;
            Check(index.Read(std::string((std::istreambuf_iterator<char>(in)), {})) && index.done, mode + "the list, to its end");
            for (const auto& l : index.lines)
                if (l.kind == app::replay::IndexLine::kEntry) app::replay::Tell(all, l.entry);
        }
        std::vector<int> battles;
        for (int i = 0; i < int(all.size()); ++i)
            if (all[size_t(i)].kind == Entry::kBattle) battles.push_back(i);
        Check(battles.size() == fought.size(), mode + "a row for each battle: " + std::to_string(battles.size()));
        if (battles.size() != fought.size()) return std::printf("kept: %s\n", top.string().c_str()), 1;
        std::ofstream commands(root / "commands.txt");
        commands << "index\n";
        for (size_t k = 0; k < battles.size(); ++k) {
            const Entry& b = all[size_t(battles[k])];
            const Way& way = kWays[size_t(fought[k])];
            Check(b.won == way.won && b.results > b.step, mode + way.name + ": the row " + b.text + "; results at " + std::to_string(b.results) + " of " + std::to_string(b.step) + "-" + std::to_string(b.end));
            // Left in a quick battle too: the game's own marks say it.
            if (!quick) Check(b.sub == way.sub || (!way.sub && b.sub <= 0), mode + way.name + ": left as " + std::to_string(b.sub));
            int left = 0, begun = 0, placing = 0;
            for (int i = battles[k] + 1; i < int(all.size()) && all[size_t(i)].Inner(); ++i) {
                const Entry& e = all[size_t(i)];
                begun += e.what == Entry::kBegun, placing += e.kind == Entry::kRound && e.round < 0;
                if (e.what != Entry::kLeave) continue;
                ++left;
                if (way.round != kNone) Check(e.round == way.round && e.sub == way.sub && e.hero >= 0, mode + way.name + ": in the battle's list: " + e.text + ", round " + std::to_string(e.round));
                if (way.sub == kSurrendered) Check(!e.got.empty() && e.got[0].count < 0, mode + way.name + ": its gold");
            }
            if (!quick) Check(left == (way.round != kNone), mode + way.name + ": told once: " + std::to_string(left));
            // Who left while placing never saw the first round; elsewhere every placing ends with the battle's beginning.
            if (!quick) Check(k < 2 ? placing == 1 && begun == 0 : placing == begun, mode + way.name + ": the placing " + std::to_string(placing));
            // Into the battle, then the button; a quick one is entered at its results only.
            commands << "jump " << b.results + (quick || k == kAtOnce ? 1 : 0) << " 0 0 in\n" << (quick ? "" : "results\n") << "windows " << k << "\n";
        }
        const std::string wrong = app::replay::Unreachable(all, 1);
        Check(wrong.empty(), mode + "every row can be stopped at: " + wrong);
        commands << "quit\n";
        commands.close();
        {
            Process viewer;
            Check(viewer.Start(command("ends.log", "--replay " + Quote(recording.string()) + " --replay-commands " + Quote((root / "commands.txt").string()))) && viewer.Ended(620000),
                  mode + "watched to the ends");
        }
        std::ifstream log(root / "ends.log");
        std::map<int, std::string> stands;
        for (std::string line; std::getline(log, line);)
            if (const size_t at = line.find("replay: windows "); at != std::string::npos) stands[std::atoi(line.c_str() + at + 16)] = line.substr(at + 16);
        for (size_t k = 0; k < battles.size(); ++k) {
            const std::string& s = stands[int(k)];
            constexpr std::string_view kResults = "CombatResultsWindow";
            Check(s.size() > kResults.size() && s.compare(s.size() - kResults.size(), kResults.size(), kResults) == 0, mode + kWays[size_t(fought[k])].name + ": to its end: " + s);
        }
    }
    if (!keep && !failures) fs::remove_all(top, ec);
    else std::printf("kept: %s\n", top.string().c_str());
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return std::printf("usage: h3_replay_ends_smoke <h3_game.exe> [keep]\n"), 1;
    const int result = Run(argv[1], argc > 2 && std::string(argv[2]) == "keep");
    std::printf(result == 0 ? "PASSED\n" : result == 77 ? "" : "FAILED\n");
    return result;
}
