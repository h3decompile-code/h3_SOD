// What a place gives once its guards are beaten: a row of its own after the battle's (and the level's), its place the game's first message about it. A box with
// every kind of gift, with guards and without; an event, an artifact, a creature bank, a crypt, a dragon utopia.
//
//   h3_replay_boxes_smoke <h3_game.exe> [keep]
//
// Exit 0 passed, 1 failed, 77 skipped (no game data). Idle priority, H3_AV_MUTE=1, ended by its own handle.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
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

bool Has(const Entry& e, int what, int sub, int least = 1) {
    return std::any_of(e.got.begin(), e.got.end(), [&](const Entry::Got& g) { return g.what == what && (sub < 0 || g.sub == sub) && g.count >= least; });
}

constexpr int kSkeletons = 56;  // raised by necromancy: the battle's own

int Run(const std::string& exe, bool keep) {
    std::string reference;
    if (const char* e = std::getenv("H3_GOG_EXE")) reference = e;
#ifdef H3_GOG_EXE
    if (reference.empty()) reference = H3_GOG_EXE;
#endif
    const std::string original = test::OriginalDir();
    if (original.empty() || !fs::exists(reference)) return std::printf("SKIP: no game data (H3_ORIGINAL_DIR, H3_GOG_EXE)\n"), 77;
    SetConsoleOutputCP(CP_UTF8);
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_replay_boxes_smoke");
    fs::remove_all(root, ec);
    for (const char* folder : {"Maps", "Mods", "games", "H3SOD_Data"}) fs::create_directories(root / folder, ec);
    std::ofstream(root / "Maps" / "Boxes.h3m", std::ios::binary) << deeds::MakeBoxesMap();
    std::ofstream(root / "H3SOD_Data" / "h3_mod.ini") << "[Mod.hd]\nEnabled=1\nPreset=hd\nValues=all\n[Mod.hd.Rules]\nPreset=hd\nValues=all\nCustom=1\nquickCombat=0\n";
    const auto command = [&](const char* log, const std::string& more) {
        return Quote(exe) + " --game " + Quote(original) + " --exe " + Quote(reference) + " --user " + Quote(root.string()) + " --mods " + Quote((root / "Mods").string()) +
               " --hidden --nosound --resolution 800x600 --time-limit 900000 --log " + Quote((root / log).string()) + " " + more;
    };
    const std::string pipe = "h3boxes_" + std::to_string(GetCurrentProcessId());
    {
        Process game;
        Pipe p(pipe);
        Check(game.Start(command("game.log", "--maps " + Quote((root / "Maps").string()) + " --map Boxes.h3m --seed 1 --control " + pipe + " --record " + Quote((root / "rec").string()))) &&
                  p.Connect() && p.Waits("menu", 60000) && p.Click(620, 70, "menu") && p.Click(650, 70, "menu") && p.Click(495, 553, "adventure") && p.Order("yes").empty(),
              "a new game on our map");
        const auto top = [&] {
            const std::string w = p.Window();
            const size_t at = w.find("\"class\":\"");
            return at == std::string::npos ? std::string() : w.substr(at + 9, w.find('"', at + 9) - at - 9);
        };
        for (const deeds::Giver& g : deeds::kGivers) {
            std::string wrong = p.Order("go " + std::to_string(g.x + 2) + " " + std::to_string(g.y) + " " + std::to_string(g.hero));
            constexpr int kMost = 60;
            for (int k = 0; k < kMost && wrong.empty() && top() != "AdvWindow"; ++k) {
                const std::string now = top();
                const bool level = now == "LevelUpWindow";
                wrong = p.Order(now == "CombatWindow" ? "b auto" : "yes");
                if (level) Sleep(400);  // two clicks on a skill within 0.3 s are a double one for HD
                if (level && !wrong.empty()) p.Order("c 350 412"), wrong = top() == "LevelUpWindow" ? p.Order("yes") : "";
            }
            Check(wrong.empty() && top() == "AdvWindow", std::string(g.name) + ": played" + (wrong.empty() ? "" : ": " + wrong + "\n    " + p.Window()));
        }
        std::string wrong;
        for (const char* order : {"key s", "key e", "key enter", "yes"})
            if (wrong.empty() && (std::string(order) != "yes" || top() != "AdvWindow")) wrong = p.Order(order);
        p.Call("app.quit");
        Check(game.Ended(60000), "the game ends " + wrong);
    }
    fs::path recording;
    for (const auto& e : fs::directory_iterator(root / "rec", ec))
        if (e.path().extension() == ".h3r") recording = e.path();
    {
        Process viewer;
        Check(viewer.Start(command("list.log", "--replay " + Quote(recording.string()) + " --replay-index")) && viewer.Ended(620000), "the list is made");
    }
    std::vector<Entry> all;
    for (const auto& e : fs::recursive_directory_iterator(root, ec)) {
        if (e.path().filename() != "index.txt") continue;
        std::ifstream in(e.path(), std::ios::binary);
        app::replay::IndexFile index;
        Check(index.Read(std::string((std::istreambuf_iterator<char>(in)), {})) && index.done, "the list, to its end");
        for (const auto& l : index.lines)
            if (l.kind == app::replay::IndexLine::kEntry) app::replay::Tell(all, l.entry);
    }
    std::ofstream commands(root / "commands.txt");
    commands << "index\n";
    int asked = 0;
    for (const deeds::Giver& g : deeds::kGivers) {
        int battle = -1, found = -1, rows = 0, visit = -1;
        for (int i = 0; i < int(all.size()); ++i) {
            const Entry& e = all[size_t(i)];
            if (e.hero != g.hero || e.Inner()) continue;
            if (e.kind == Entry::kBattle) battle = i;
            else if (e.Found()) found = i, ++rows;
            else if (e.kind == Entry::kVisit) visit = i;
        }
        const std::string name = std::string(g.name) + ": ";
        const int gift = g.guarded ? found : visit;
        Check((battle >= 0) == g.guarded && rows == int(g.guarded), name + "a row of what was found: " + std::to_string(rows));
        if (gift < 0) continue;
        const Entry& e = all[size_t(gift)];
        std::printf("    %s\n", e.text.c_str());
        if (g.guarded) {
            const Entry& b = all[size_t(battle)];
            Check(gift > battle && std::none_of(b.got.begin(), b.got.end(), [](const Entry::Got& t) { return t.count > 0 && t.what != Entry::kSkill && !(t.what == Entry::kTroops && t.sub == kSkeletons); }), name + "the battle's row has the battle only: " + b.text);
        }
        const std::string_view place = g.name;  // an artifact is taken without a word
        if (place.find("a box") == 0)
            Check(Has(e, Entry::kSkill, 4, 5000) && Has(e, Entry::kSkill, 0, 2) && Has(e, Entry::kPerk, 10, 2) && Has(e, Entry::kSpell, 15) && Has(e, Entry::kArtifact, 7) && Has(e, Entry::kTroops, 4, 12) &&
                      Has(e, Entry::kResource, 0, 7) && Has(e, Entry::kResource, 6, 1200),
                  name + "all that it gives: " + std::to_string(e.got.size()));
        else Check(!e.got.empty() && (place.find("an event") != 0 || Has(e, Entry::kResource, 6, 900)) && (place.find("an artifact") != 0 || Has(e, Entry::kArtifact, 7)) && (place.find("monsters") != 0 || (Has(e, Entry::kResource, 6, 700) && Has(e, Entry::kArtifact, 8))), name + "what it gives");
        if (g.guarded && place.find("an artifact") != 0) commands << "entry " << gift << "\nwait 300\nwindows " << asked++ << "\n";
    }
    const std::string wrong = app::replay::Unreachable(all, 1);
    Check(wrong.empty(), "every row can be stopped at: " + wrong);
    commands << "quit\n";
    commands.close();
    {
        Process viewer;
        Check(viewer.Start(command("shown.log", "--replay " + Quote(recording.string()) + " --replay-commands " + Quote((root / "commands.txt").string()))) && viewer.Ended(620000), "watched");
    }
    std::ifstream log(root / "shown.log");
    int seen = 0;
    for (std::string line; std::getline(log, line);)
        if (const size_t at = line.find("replay: windows "); at != std::string::npos) {
            ++seen;
            Check(line.find("Dialog", at) != std::string::npos || line.find("Rewards", at) != std::string::npos, "the game's message is open: " + line.substr(at + 16));
        }
    Check(seen == asked, "stops " + std::to_string(seen) + " of " + std::to_string(asked));
    if (!keep && !failures) fs::remove_all(root, ec);
    else std::printf("kept: %s\n", root.string().c_str());
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return std::printf("usage: h3_replay_boxes_smoke <h3_game.exe> [keep]\n"), 1;
    const int result = Run(argv[1], argc > 2 && std::string(argv[2]) == "keep");
    std::printf(result == 0 ? "PASSED\n" : result == 77 ? "" : "FAILED\n");
    return result;
}
