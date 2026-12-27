// The end of a recording is a place to go on from. Short games on our own map (tests/deeds_map.h) are played and left on the map, in the window of a day's
// event, in a town, in a battle and by a victory; each is watched to its end and played on from there by orders, and the game must then be the one that the
// same orders make without a replay between. So from a computer's turn as well. The save made by "play on" is loaded by a new run of the game.
//
//   h3_replay_play_on_smoke <h3_game.exe> [<case>...]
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
#include <vector>

#include "deeds_map.h"
#include "replay_rig.h"
#include "test.h"

namespace fs = std::filesystem;
using test::Pipe;
using test::Process;

namespace {

int failures = 0;
void Check(bool ok, const std::string& what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    std::fflush(stdout);
    failures += !ok;
}
std::string Quote(const std::string& s) { return "\"" + s + "\""; }
std::string ReadText(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), {});
}

// "...": every message is closed; "fight": automatic combat till the map is back.
using Orders = std::vector<std::string>;
struct Case {
    const char* name;
    Orders before, after;
    char place;     // where the game waits at the end (recorder.h WaitPlace)
    Orders dropped = {};  // recorded too, but the viewer goes back and on from the place before it
    const char *jump = "", *there = "";  // that place: the viewer's command, and what it says of it
};
const Orders kNextDay{"go 19 24 5", "...", "end", "...", "go 21 9 1"};
const Case kCases[] = {
    {"map", {"go 17 22 5", "..."}, kNextDay, 'M'},
    {"event", {"end", "yes"}, {"...", "go 21 9 1", "end", "..."}, 'W'},
    {"turn", {"end", "yes"}, {"...", "go 21 9 1", "end", "..."}, 'W', {"...", "select 1", "key d", "...", "end", "..."}, "jump 3 1 0", "step 3 place -0"},
    {"middle", {}, kNextDay, 'W', {"end", "yes", "...", "end", "..."}, "jump 1", "step 1 place -"},
    {"town", {"go 5 6", "yes"}, {"w 30720", "...", "go 14 9 0", "end", "..."}, 'T'},
    {"battle", {"go 17 23 5", "c 460 345", "w 30722", "c 350 412", "w 30722", "go 19 24 5", "...", "go 21 26 5", "no", "..."}, {"fight"}, 'B'},
    {"victory", {"key tab", "key n", "key w", "key c", "key r", "key e", "key d", "key p", "key i", "key l", "key l", "key enter"}, {}, 0},
};

std::string Do(Pipe& p, const Orders& orders) {
    for (const std::string& order : orders) {
        constexpr int kMost = 40;
        if (order == "...") {
            for (int i = 0; i < kMost && p.Window().find("\"class\":\"DialogBox\"") != std::string::npos; ++i) p.Order("yes");
            continue;
        }
        if (order == "fight") {
            constexpr const char* kAutomatic = "w 2004";  // the button of the battle's window, pressed once: again it would end the automatic combat
            if (const std::string wrong = p.Order(kAutomatic); !wrong.empty()) return "automatic combat: " + wrong;
            constexpr int kTenths = 1200;
            for (int i = 0; i < kTenths; ++i, Sleep(100)) {
                const std::string window = p.Window();
                if (window.find("\"ready\":\"map\"") != std::string::npos) return Do(p, Orders(orders.begin() + (&order - orders.data()) + 1, orders.end()));
                if (window.find("\"ready\":\"window\"") != std::string::npos) p.Order("key enter");  // the results, a level
            }
            return "the battle does not end: " + p.Window();
        }
        if (const std::string wrong = p.Order(order); !wrong.empty()) return order + ": " + wrong + "\n    " + p.Window();
    }
    return "";
}

// All that can be asked of the game.
std::string Stands(Pipe& p, bool ofBattle) {
    test::Json all = test::Json::Object();
    all["all"] = !ofBattle;
    std::string s;
    for (const char* what : {"game.date", "game.players", "game.towns"}) s += p.Call(what).Dump() + "\n";
    return s + p.Call("game.heroes", all).Dump() + "\n";
}
// The heroes of the taverns, and their armies, hang on the time a battle's animations took before it (two games played alike differ in them): left out then,
// with all heroes who are nobody's.
std::string WithoutTaverns(std::string s) {
    constexpr const char* kTavern = "\"tavern\":[";
    for (size_t at = 0; (at = s.find(kTavern, at)) != std::string::npos;) s.erase(at, s.find(']', at) + 1 - at);
    return s;
}
std::string FirstOther(const std::string& a, const std::string& b) {
    constexpr size_t kAround = 60;
    const size_t at = size_t(std::mismatch(a.begin(), a.begin() + ptrdiff_t(std::min(a.size(), b.size())), b.begin()).first - a.begin());
    const size_t from = at > kAround ? at - kAround : 0;
    return a == b ? "" : "\n    " + a.substr(from, 2 * kAround) + "\n    " + b.substr(from, 2 * kAround);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return std::printf("usage: h3_replay_play_on_smoke <h3_game.exe> [<case>...]\n"), 1;
    std::string reference;
    if (const char* e = std::getenv("H3_GOG_EXE")) reference = e;
#ifdef H3_GOG_EXE
    if (reference.empty()) reference = H3_GOG_EXE;
#endif
    const std::string original = test::OriginalDir(), exe = fs::absolute(argv[1]).string();
    if (original.empty() || !fs::exists(reference)) return std::printf("SKIP: no game data (H3_ORIGINAL_DIR, H3_GOG_EXE)\n"), 77;
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_replay_play_on_smoke");
    for (const Case& c : kCases) {
        const std::string name = c.name;
        if (argc > 2 && std::none_of(argv + 2, argv + argc, [&](const char* a) { return name == a; })) continue;
        std::printf("%s\n", c.name);
        // Each run has a folder of its own.
        const auto command = [&](const std::string& run, const std::string& more) {
            const fs::path user = root / name / run;
            for (const char* folder : {"Maps", "Mods", "games", "H3SOD_Data"}) fs::create_directories(user / folder, ec);
            std::ofstream(user / "Maps" / "Deeds.h3m", std::ios::binary) << deeds::MakeMap();
            std::ofstream(user / "H3SOD_Data" / "h3_mod.ini") << "[Mod.hd]\nEnabled=1\nPreset=hd\nValues=all\n"
                                                                 "[Mod.hd.Rules]\nPreset=hd\nValues=all\nCustom=1\nquickCombat=0\ntextEditBox=0\n";
            return Quote(exe) + " --game " + Quote(original) + " --exe " + Quote(reference) + " --user " + Quote(user.string()) + " --mods " + Quote((user / "Mods").string()) +
                   " --hidden --nosound --resolution 800x600 --time-limit 300000 --log " + Quote((user / "log").string()) + " " + more;
        };
        const std::string pipe = "h3playon_" + std::to_string(GetCurrentProcessId()) + "_" + name + "_";
        const auto played = [&](const std::string& run, const Orders& more, std::string& stands) {
            Process game;
            Pipe p(pipe + run);
            const fs::path user = root / name / run;
            const bool began = game.Start(command(run, "--maps " + Quote((user / "Maps").string()) + " --map Deeds.h3m --seed 1 --control " + pipe + run + " --record " + Quote((user / "rec").string()))) &&
                               p.Connect() && p.Waits("menu", 60000) && p.Click(620, 70, "menu") && p.Click(650, 70, "menu") && p.Click(495, 553, "adventure") && p.Order("yes").empty();
            std::string wrong = began ? Do(p, c.before) : "no new game";
            if (wrong.empty() && !c.place) {  // to the menu
                constexpr int kMost = 20;
                for (int i = 0; i < kMost && p.Waits(nullptr, 60000) && p.Call("ui.screen").Find("screen")->AsString() != "menu"; ++i) p.Order("key enter"), Sleep(300);
            }
            if (wrong.empty()) wrong = Do(p, more);
            std::ofstream(user / "stands.txt") << (stands = Stands(p, c.place == 'B'));
            p.Call("app.quit");
            Check(wrong.empty() && game.Ended(60000), run + ": played" + (wrong.empty() ? "" : ": " + wrong));
            return wrong.empty();
        };
        std::string whole, cut;
        if (c.place && !played("whole", c.after, whole)) continue;
        if (!played("cut", c.dropped, cut)) continue;
        fs::path recording;
        for (const auto& e : fs::directory_iterator(root / name / "cut" / "rec", ec))
            if (e.path().extension() == ".h3r") recording = e.path();
        Check(!recording.empty(), "a recording");
        if (c.place == 'B') {
            // The game saves before a battle, and the viewer goes to the last save: without its mark the recording is played to its last step.
            const fs::path text = root / name / "text", unsaved = root / name / "unsaved.h3r";
            const std::string tool = (fs::path(exe).parent_path() / "h3_replay_file.exe").string();
            (void)std::system(("\"" + Quote(tool) + " unpack " + Quote(recording.string()) + " " + Quote(text.string()) + " tip\"").c_str());
            for (const auto& e : fs::directory_iterator(text, ec)) {
                if (e.path().filename().string().rfind("seg_", 0) != 0) continue;
                std::string lines = ReadText(e.path());
                constexpr const char* kMark = "\nsaved ";
                for (size_t at; (at = lines.find(kMark)) != std::string::npos;) lines.erase(at, lines.find('\n', at + 1) - at);
                std::ofstream(e.path(), std::ios::binary) << lines;
            }
            (void)std::system(("\"" + Quote(tool) + " pack " + Quote(text.string()) + " " + Quote(unsaved.string()) + "\"").c_str());
            recording = unsaved;
        }

        const fs::path user = root / name / "on", orders = root / name / "commands.txt", log = user / "log";
        std::ofstream(orders) << "index\n" << (c.place == 'T' || c.place == 'W' ? "compact 1\n" : "") << "play\nwait 1200\nsay end\n" << (*c.jump ? std::string(c.jump) + "\nsay there\n" : "") << "playon\n" << (c.place ? "" : "wait 500\nquit\n");
        Process viewer;
        Pipe p(pipe + "on");
        Check(viewer.Start(command("on", "--control " + pipe + "on --replay " + Quote(recording.string()) + " --replay-commands " + Quote(orders.string()))), "the viewer starts");
        const auto told = [&](const char* words, DWORD limit) {
            for (const ULONGLONG until = GetTickCount64() + limit; GetTickCount64() < until; Sleep(100))
                if (ReadText(log).find(words) != std::string::npos) return true;
            return false;
        };
        const bool on = told("replay: play on: yes", 120000) && told("the viewer plays on from step", 20000);
        const std::string said = ReadText(log);
        const size_t end = said.find("replay: end step ");
        const std::string place = end == std::string::npos ? "" : said.substr(said.find(" place ", end) + 7, 1);
        if (!c.place) {
            Check(!on && said.find("replay: play on: no") != std::string::npos, "nothing to go on with");
            Check(viewer.Ended(60000), "the viewer ends");
            continue;
        }
        Check(place == std::string(1, c.place), "the recording ends at " + place);
        Check(on, "played on");
        if (*c.jump) Check(said.find(std::string("replay: there ") + c.there) != std::string::npos, std::string("from ") + c.there);
        if (!on) continue;
        const std::string wrong = p.Connect() && p.Waits(nullptr, 60000) ? Do(p, c.after) : "no answer";
        std::string stands = Stands(p, c.place == 'B');
        std::ofstream(user / "stands.txt") << stands;
        if (c.place == 'B') stands = WithoutTaverns(stands), whole = WithoutTaverns(whole);
        Check(wrong.empty(), "the orders after it" + (wrong.empty() ? "" : ": " + wrong));
        Check(stands.size() > 1000 && stands == whole, "the game is the one played without a replay" + FirstOther(whole, stands));
        // What the others do after a battle hangs on the time its animations took: that day's end is only played.
        if (c.place == 'B') Check(Do(p, {"end", "..."}).empty() && p.Call("game.date").Dump().find("\"day\":2") != std::string::npos, "the next day");
        p.Call("app.quit");
        Check(viewer.Ended(60000), "it ends");
        const std::string all = ReadText(log);
        Check(all.find("the recording has its file: ") != std::string::npos && all.find("crash:") == std::string::npos, "a recording of its own");
        // The save made there, or by the day's end after it.
        std::vector<fs::path> saves;
        for (const auto& e : fs::recursive_directory_iterator(user / "games", ec))
            if (e.is_regular_file()) saves.push_back(e.path());
        Check(!saves.empty(), "saves: " + std::to_string(saves.size()));
        if (saves.empty()) continue;
        const fs::path mine = *std::max_element(saves.begin(), saves.end(), [](const fs::path& a, const fs::path& b) { return fs::last_write_time(a) < fs::last_write_time(b); });
        const std::string start = command("load", "--control " + pipe + "load");
        fs::copy_file(mine, root / name / "load" / "games" / "Mine.GM1", ec);
        Process again;
        Pipe q(pipe + "load");
        const bool loaded = again.Start(start) && q.Connect() && q.Waits("menu", 60000) && q.Click(660, 190, "menu") && q.Click(640, 70, "menu") && q.Click(510, 553, "adventure");
        Check(loaded && Stands(q, false).size() > 1000, "the save loads");
        q.Call("app.quit");
        again.Ended(60000);
    }
    if (failures) std::printf("kept: %s\n%d failures\n", root.string().c_str(), failures);
    else fs::remove_all(root, ec), std::printf("PASSED\n");
    return failures ? 1 : 0;
}
