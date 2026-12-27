// The switch of the recording of the game being played (src/app/recording_switch.cpp), rule by rule, in games played through the control pipe:
// a new game is not recorded; switched on by hand, with a question; a file only after a save, an ended turn or the game's end; switched off:
// kept or deleted; a load is recorded when a recording knows its save, and goes on in it.
//
//   h3_replay_switch_smoke <h3_game.exe> [keep]      keep: the folder with the logs and the pictures of the windows stays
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

#include "app/replay/store.h"
#include "deeds_map.h"
#include "replay_rig.h"
#include "smoke_widgets.h"
#include "test.h"

namespace fs = std::filesystem;
using app::replay::Store;
using test::Json;
using test::Pipe;
using test::Process;

namespace {

constexpr int kRestart = 107, kRecording = 252, kFirstButton = 300;  // SystemOptionsWindow::kRecording; the question's buttons (mods_popups.cpp kItemIds)
enum Answer { kFirst, kSecond, kThird };

int failures = 0;
void Check(bool ok, const std::string& what) {
    std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    std::fflush(stdout);
    if (!ok) ++failures;
}
std::string Quote(const std::string& s) { return "\"" + s + "\""; }

int Run(const std::string& exe, bool keep) {
    const char* const named = std::getenv("H3_GOG_EXE");
    std::string reference = named ? named : "";
#ifdef H3_GOG_EXE
    if (reference.empty()) reference = H3_GOG_EXE;
#endif
    const std::string original = test::OriginalDir();
    if (original.empty() || !fs::exists(reference)) return std::printf("SKIP: no game data (H3_ORIGINAL_DIR, H3_GOG_EXE)\n"), 77;
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_replay_switch_smoke"), games = root / "games", replays = root / "H3SOD_Data" / "Replays";
    const fs::path deleted = root / "deleted", index = root / "H3SOD_Data" / "replay_index", ini = root / "H3SOD_Data" / "h3_game.ini";
    fs::remove_all(root, ec);
    for (const char* folder : {"Maps", "Mods", "games", "kept", "H3SOD_Data"}) fs::create_directories(root / folder, ec);
    std::ofstream(root / "Maps" / "Deeds.h3m", std::ios::binary) << deeds::MakeMap();
    std::ofstream(root / "H3SOD_Data" / "h3_mod.ini") << "[Mod.hd]\nEnabled=1\nPreset=hd\nValues=all\n"
                                                         "[Mod.hd.Rules]\nPreset=hd\nValues=all\nCustom=1\nquickCombat=0\ntextEditBox=0\n";
    std::ofstream(ini) << "[Game]\nRecordGame=1\n";  // of an older build: it means nothing
    const std::string pipe = "h3switch_" + std::to_string(GetCurrentProcessId());
    const auto start = [&](Process& game, const std::string& log, const std::string& more = "") {
        return game.Start(Quote(exe) + " --game " + Quote(original) + " --exe " + Quote(reference) + " --user " + Quote(root.string()) + " --mods " + Quote((root / "Mods").string()) +
                          " --hidden --nosound --resolution 800x600 --time-limit 600000 --log " + Quote((root / log).string()) + " --recycle-to " + Quote(deleted.string()) + " --control " + pipe +
                          " " + more);
    };
    const std::string newGame = "--maps " + Quote((root / "Maps").string()) + " --map Deeds.h3m --seed 1";
    const auto files = [&](const fs::path& folder) {
        std::vector<fs::path> all;
        for (const auto& e : fs::directory_iterator(folder, ec))
            if (e.path().extension() == ".h3r") all.push_back(e.path());
        return all;
    };
    const auto size = [&]() -> uintmax_t { return files(replays).empty() ? 0 : fs::file_size(files(replays)[0], ec); };
    const auto whole = [&](const fs::path& file, size_t saves, const std::string& what) {
        Store s;
        std::string error;
        const bool good = s.Open(file.string(), false) && app::replay::Check(s, &error);
        Check(good && s.Saves().size() >= saves, what + ": the file is whole, its saves: " + std::to_string(s.Saves().size()) + " " + error);
    };
    const auto orders = [&](Pipe& p, const std::string& what, const std::vector<std::string>& all) {
        for (const std::string& order : all) {
            if (order == "...") {
                constexpr int kMost = 9;
                for (int i = 0; i < kMost && p.Window().find("\"class\":\"DialogBox\"") != std::string::npos; ++i) p.Order("yes");
            } else if (const std::string wrong = p.Order(order); !wrong.empty()) {
                Check(false, what + ": " + order + ": " + wrong + "\n    " + p.Window());
                return false;
            }
        }
        return true;
    };
    const auto save = [](const char* letter) { return std::vector<std::string>{"key s", std::string("key ") + letter, "key enter", "..."}; };
    const auto click = [](int id) { return "w " + std::to_string(id); };
    // What the switch shows: 1, 0; -1: it is not there.
    const auto isOn = [&](Pipe& p) {
        if (!orders(p, "the settings open", {"key o"})) return -1;
        Json everything = Json::Object();
        everything["all"] = true;
        const Json window = p.Call("look.window", everything);
        int on = -1;
        if (const Json* widgets = window.Find("widgets"))
            for (const Json& w : widgets->Elements())
                if (w.Find("id") && w.Find("id")->AsInt() == kRecording && w.Find("on")) on = w.Find("on")->AsBool();
        if (on < 0) std::printf("    %s\n", p.Window().c_str());
        orders(p, "the settings close", {"key escape"});
        return on;
    };
    // The settings in the main menu: the switch is there, dimmed, and says why.
    const auto dimmedInMenu = [&](Pipe& p) {
        const auto key = [&](const char* name) {
            Json k = Json::Object();
            k["key"] = name;
            p.Call("input.key", k);
        };
        key("f5");
        Json everything = Json::Object();
        everything["all"] = true;
        bool there = false, on = true;
        for (const ULONGLONG until = GetTickCount64() + 10000; !there && GetTickCount64() < until; Sleep(100)) {
            const Json window = p.Call("look.window", everything);
            if (const Json* widgets = window.Find("widgets"))
                for (const Json& w : widgets->Elements())
                    if (w.Find("id") && w.Find("id")->AsInt() == kRecording) there = true, on = !w.Find("on") || w.Find("on")->AsBool();
        }
        p.Order(click(kRecording));
        const bool says = p.Window().find("Начните или загрузите игру") != std::string::npos;
        key("enter");
        key("esc");
        return there && !on && says;
    };
    const auto press = [&](Pipe& p, int answer) { return orders(p, "the switch", {"key o", click(kRecording), click(kFirstButton + answer), "key escape"}); };
    const auto end = [&](Pipe& p, Process& game, const char* what) {
        p.Call("app.quit");
        Check(game.Ended(60000), std::string(what) + ": the game ends");
    };
    const auto begin = [&](Pipe& p) {
        return p.Connect() && p.Waits("menu", 60000) && p.Click(620, 70, "menu") && p.Click(650, 70, "menu") && p.Click(495, 553, "adventure") && p.Order("yes").empty();
    };
    const auto load = [&](Pipe& p) { return p.Connect() && p.Waits("menu", 60000) && p.Click(660, 190, "menu") && p.Click(640, 70, "menu") && p.Click(510, 553, "adventure"); };
    const auto inMenu = [&](Pipe& p) {
        for (const ULONGLONG until = GetTickCount64() + 60000; GetTickCount64() < until; Sleep(100))
            if (p.Window().find("\"class\":\"MainMenu\"") != std::string::npos) return true;
        return false;
    };
    const auto keepSave = [&](const char* name) {
        fs::path last;
        for (const auto& e : fs::recursive_directory_iterator(games, ec))
            if (e.is_regular_file() && (last.empty() || e.last_write_time() > fs::last_write_time(last))) last = e.path();
        Check(!last.empty() && fs::copy_file(last, root / "kept" / name, ec), std::string("the save ") + name);
    };
    const auto leaveOnly = [&](const char* name) {
        fs::remove_all(games, ec);
        fs::create_directories(games, ec);
        return fs::copy_file(root / "kept" / name, games / "One.GM1", ec) && !ec;
    };

    std::printf("a new game\n");
    {
        Process game;
        Pipe p(pipe);
        Check(start(game, "new.log", newGame) && begin(p), "it begins");
        Check(isOn(p) == 0, "it is not recorded, whatever an older build's setting says");
        orders(p, "a turn", {"end", "..."});
        orders(p, "a save", save("a"));
        keepSave("unknown");
        Check(files(replays).empty(), "no file");
        press(p, kSecond);
        Check(isOn(p) == 0, "switched on, then Cancel: off");
        press(p, kFirst);
        Check(isOn(p) == 1, "switched on: on");
        orders(p, "a walk", {"go 21 9 1", "..."});
        Check(files(replays).empty(), "no file before a save, an ended turn or the end");
        orders(p, "a turn", {"end", "..."});
        Check(files(replays).size() == 1, "a file after the ended turn");
        press(p, kThird);
        Check(isOn(p) == 1, "switched off, then Cancel: on");
        orders(p, "a save", save("b"));
        press(p, kFirst);
        const uintmax_t kept = size();
        Check(isOn(p) == 0 && files(replays).size() == 1, "switched off, kept: off, the file stays");
        press(p, kFirst);
        Check(isOn(p) == 1, "switched on again at the save");
        orders(p, "a turn and a save", {"end", "..."});
        orders(p, "a save", save("c"));
        keepSave("known");
        Check(files(replays).size() == 1 && size() > kept, "it goes on in the same file");
        press(p, kFirst);
        orders(p, "a turn not recorded", {"end", "..."});
        press(p, kFirst);
        orders(p, "a turn", {"end", "..."});
        Check(files(replays).size() == 2, "switched on where no save of a recording is: a new file");
        end(p, game, "a new game");
        std::vector<fs::path> all = files(replays);
        if (all.size() == 2) fs::rename(all[1], root / "second.h3r", ec);
    }
    std::printf("a load the recording knows\n");
    const uintmax_t before = size();
    {
        Process game;
        Pipe p(pipe);
        Check(leaveOnly("known") && start(game, "known.log") && load(p), "it is loaded");
        Check(isOn(p) == 1, "it is recorded by itself");
        orders(p, "a walk", {"select 1", "key d", "..."});
        end(p, game, "left before a save or an ended turn");
        Check(files(replays).size() == 1 && size() == before, "nothing of it stays: the file is as it was");
    }
    {
        Process game;
        Pipe p(pipe);
        Check(start(game, "known2.log") && load(p), "it is loaded again");
        orders(p, "a turn", {"select 1", "key d", "...", "end", "..."});
        Check(files(replays).size() == 1 && size() > before, "after an ended turn it is in the same file");
        orders(p, "to the main menu", {"key o", click(test::SystemOptionsId::kMainMenu), "yes"});
        Check(inMenu(p), "the main menu");
        Check(dimmedInMenu(p), "there the switch is dimmed and says why");
        end(p, game, "the menu");
        whole(files(replays)[0], 4, "the recording");
    }
    std::printf("a load no recording knows\n");
    {
        Process game;
        Pipe p(pipe);
        Check(leaveOnly("unknown") && start(game, "unknown.log") && load(p), "it is loaded");
        Check(isOn(p) == 0, "it is not recorded");
        press(p, kFirst);
        orders(p, "a walk", {"select 1", "key d", "..."});
        orders(p, "to the main menu", {"key o", click(test::SystemOptionsId::kMainMenu), "yes"});
        Check(inMenu(p) && files(replays).size() == 1, "switched on, left for the menu before a save: no file");
        end(p, game, "the menu");
    }
    std::printf("left with the game's own save before a battle in it\n");
    {
        Process game;
        Pipe p(pipe);
        Check(start(game, "battle.log", newGame) && begin(p), "a new game");
        press(p, kFirst);
        orders(p, "a battle", {"go 17 23 5", "c 460 345", "w 30722", "c 350 412", "w 30722", "go 19 24 5", "...", "go 21 26 5", "no", "yes"});
        p.Order("w 2004");  // fought by itself
        for (const ULONGLONG until = GetTickCount64() + 120000; GetTickCount64() < until; Sleep(300)) {
            const std::string w = p.Window();
            if (w.find("\"AdvWindow\"") != std::string::npos && w.find("\"ready\":\"map\"") != std::string::npos) break;
            if (w.find("\"ready\":\"window\"") != std::string::npos) p.Order(w.find("DialogBox") != std::string::npos ? "yes" : "key enter");
        }
        orders(p, "to the main menu", {"key o", click(test::SystemOptionsId::kMainMenu), "yes"});
        Check(inMenu(p) && files(replays).size() == 1, "left for the menu: no file yet");
        for (const auto& e : fs::directory_iterator(games, ec))
            if (e.path().stem() != "BATTLE") fs::remove(e.path(), ec);
        Check(p.Click(660, 190, "menu") && p.Click(640, 70, "menu") && p.Click(510, 553, "adventure") && isOn(p) == 1, "that save is loaded: the recording goes on");
        orders(p, "a turn", {"end", "..."});
        Check(files(replays).size() == 2, "a file after the ended turn");
        orders(p, "the scenario begun anew", {"key o", click(kRestart), "yes"});
        for (const ULONGLONG until = GetTickCount64() + 60000; p.Order("yes").empty() && GetTickCount64() < until;) Sleep(300);
        Check(isOn(p) == 0 && files(replays).size() == 2, "it is not recorded, the file of the one before stays");
        end(p, game, "the battle's save");
        std::vector<fs::path> all = files(replays);
        if (all.size() == 2) fs::rename(all[1], root / "battle.h3r", ec);
        Check(leaveOnly("unknown"), "the other save again");
    }
    std::printf("the game's end\n");
    {
        Process game;
        Pipe p(pipe);
        Check(start(game, "end.log") && load(p), "it is loaded");
        press(p, kFirst);
        std::vector<std::string> cheat{"key tab"};
        for (const char c : std::string("nwcredpill")) cheat.push_back(std::string("key ") + c);
        cheat.push_back("key enter");
        for (const std::string& key : cheat) p.Order(key);
        for (const ULONGLONG until = GetTickCount64() + 20000; files(replays).size() < 2 && GetTickCount64() < until; Sleep(200)) p.Order("yes");
        Check(files(replays).size() == 2, "a file after the game is won");
        p.Call("app.quit");
        game.Ended(60000);
        std::vector<fs::path> all = files(replays);
        if (all.size() == 2) fs::rename(all[1], root / "won.h3r", ec);
    }
    std::printf("deleted\n");
    {
        Process game;
        Pipe p(pipe);
        Check(leaveOnly("known") && start(game, "delete.log") && load(p) && isOn(p) == 1, "it is loaded and recorded");
        const std::string name = files(replays).empty() ? "" : files(replays)[0].stem().string();
        fs::create_directories(index / (name + "_way"), ec);
        press(p, kSecond);
        Check(isOn(p) == 0 && files(replays).empty(), "switched off and deleted: off, no file");
        Check(files(deleted).size() == 1 && fs::exists(deleted / (name + "_way"), ec) && !fs::exists(index / (name + "_way"), ec), "it went with what the viewer had made of it");
        Check(fs::exists(games / "One.GM1", ec), "the save stays");
        end(p, game, "deleted");
    }
    // What was recorded plays back: the hidden pass meets every sum.
    for (const fs::path& file : {files(deleted).empty() ? fs::path("none") : files(deleted)[0], root / "second.h3r", root / "won.h3r", root / "battle.h3r"}) {
        const std::string log = "list_" + file.stem().string() + ".log";
        Process viewer;
        Check(viewer.Start(Quote(exe) + " --game " + Quote(original) + " --exe " + Quote(reference) + " --user " + Quote(root.string()) + " --mods " + Quote((root / "Mods").string()) +
                           " --hidden --nosound --resolution 800x600 --time-limit 300000 --log " + Quote((root / log).string()) + " --replay " + Quote(file.string()) + " --replay-index") &&
                  viewer.Ended(320000),
              file.filename().string() + ": looked through");
        std::ifstream f(root / log);
        const std::string said((std::istreambuf_iterator<char>(f)), {});
        for (const char* wrong : {"goes another way", "is not this one's", "differs from the recording", "is not the recorded state", "crash", "cannot be shown"})
            Check(!said.empty() && said.find(wrong) == std::string::npos, file.filename().string() + ": nothing \"" + wrong + "\"");
    }
    if (failures || keep) std::printf("kept: %s\n", root.string().c_str());
    else fs::remove_all(root, ec);
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return std::printf("usage: h3_replay_switch_smoke <h3_game.exe> [keep]\n"), 1;
    SetConsoleOutputCP(CP_UTF8);
    return Run(fs::absolute(argv[1]).make_preferred().string(), argc > 2);
}
