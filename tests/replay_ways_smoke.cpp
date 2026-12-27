// A recording of a game that goes on. Two days are played, with a cheat and a changed option on the way, and saved; the save is moved
// into a subfolder under another name, loaded there by a new run of the game, played on and saved again; a third run loads the first
// day's save, renamed too, and plays another way, with a cheat and an option of its own. All of it must be one recording's file, and
// each way must be replayed to the sums that were recorded (one before every step), by the hidden pass and by the shown one with jumps.
//
//   h3_replay_ways_smoke <h3_game.exe> [keep]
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

#include "app/replay/store.h"
#include "deeds_map.h"
#include "replay_rig.h"
#include "smoke_widgets.h"
#include "test.h"

namespace fs = std::filesystem;
using app::replay::SaveMark;
using app::replay::Store;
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
int Count(const std::string& text, const std::string& what) {
    int n = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) ++n;
    return n;
}

// The orders of replay_rig.h, on the map of the rows' check; "...": every message is closed; "text W": a click on these words.
using Orders = std::vector<std::string>;
const Orders kCheat{"key tab", "key n", "key w", "key c", "key t", "key r", "key i", "key n", "key i", "key t", "key y", "key enter"};
// The game's options, their button of the mods, HD Mod's page, an option there, back to the map.
const Orders kOption{"key o", "w " + std::to_string(test::SystemOptionsId::kMods), "text HD Mod", "text Сообщения объектов в строке состояния", "key escape", "key escape"};
const Orders kDay{"end", "..."};
Orders Save(const char* letter) { return {"key s", std::string("key ") + letter, "key enter", "..."}; }

// Every turn's beginning of an unpacked way: a jump there ("jump STEP TURN 0") and the sums that may stand there, the turn's own and that of
// the player's next step.
struct Turn {
    int step, turn;
    std::string state, next;
    bool human = false;
};
std::string After(const std::string& line, const char* word) {
    const size_t at = line.find(word);
    if (at == std::string::npos) return "";
    const size_t from = at + std::char_traits<char>::length(word);
    return line.substr(from, line.find_first_of(" \r", from) - from);
}
std::vector<Turn> TurnsOf(const std::vector<fs::path>& segments) {
    std::vector<Turn> all;
    int step = 1;
    for (const fs::path& segment : segments) {
        std::ifstream f(segment);
        const size_t from = all.size();
        int turn = 0;
        for (std::string line; std::getline(f, line);) {
            if (line.rfind("turn ", 0) == 0) {
                ++turn;
                // The others' turns after the last step of the piece before have this place already; the player's own is its first step.
                const auto same = [&](const Turn& t) { return t.step == step && t.turn == turn; };
                if (std::none_of(all.begin(), all.begin() + ptrdiff_t(from), same)) all.push_back({step, turn, After(line, " state "), "", line.find(" human ") != std::string::npos});
            }
            if (line.rfind("at ", 0) == 0)
                for (size_t i = from; i < all.size(); ++i)
                    if (all[i].step == step && all[i].next.empty()) all[i].next = After(line, " state ");
            if (line.rfind("in ", 0) == 0) ++step, turn = 0;
        }
        const bool last = &segment == &segments.back();  // after its last step the turns are only recorded, not played
        while (all.size() > from && all.back().step == step && (last || all.back().human)) all.pop_back();
    }
    return all;
}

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
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    SetEnvironmentVariableA("H3_RECORD_STATE_EVERY", "1");
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_replay_ways_smoke"), games = root / "games", kept = root / "kept";
    fs::remove_all(root, ec);
    for (const char* folder : {"Maps", "Mods", "games", "kept", "H3SOD_Data"}) fs::create_directories(root / folder, ec);
    std::ofstream(root / "Maps" / "Deeds.h3m", std::ios::binary) << deeds::MakeMap();
    // The folders of the lists are HD Mod's; its boxes for text would type a cheat in the keyboard layout of this computer.
    std::ofstream(root / "H3SOD_Data" / "h3_mod.ini") << "[Mod.hd]\nEnabled=1\nPreset=hd\nValues=all\n"
                                                                   "[Mod.hd.Rules]\nPreset=hd\nValues=all\nCustom=1\nquickCombat=0\ntextEditBox=0\n";
    const auto command = [&](const std::string& log, const std::string& more) {
        return Quote(exe) + " --game " + Quote(original) + " --exe " + Quote(reference) + " --user " + Quote(root.string()) + " --mods " + Quote((root / "Mods").string()) +
               " --hidden --nosound --resolution 800x600 --time-limit 600000 --log " + Quote((root / log).string()) + " " + more;
    };
    const std::string pipe = "h3ways_" + std::to_string(GetCurrentProcessId()), record = " --control " + pipe + " --record " + Quote((root / "rec").string());
    const auto play = [&](Pipe& p, const std::string& what, const std::vector<Orders>& all) {
        for (const Orders& orders : all)
            for (const std::string& order : orders) {
                if (order == "...") {
                    constexpr int kMost = 9;
                    for (int i = 0; i < kMost && p.Window().find("\"class\":\"DialogBox\"") != std::string::npos; ++i) p.Order("yes");
                    continue;
                }
                constexpr const char* kText = "text ";
                if (order.rfind(kText, 0) == 0) {
                    const std::string words = order.substr(std::char_traits<char>::length(kText));
                    std::string click;
                    const test::Json window = p.Call("look.window");
                    if (const test::Json* widgets = window.Find("widgets"))
                        for (const test::Json& w : widgets->Elements())
                            for (const char* said : {"text", "help"})
                                if (const test::Json* t = w.Find(said); click.empty() && t && t->AsString().rfind(words, 0) == 0) {
                                    const auto& at = w.Find("rect")->Elements();
                                    click = "c " + std::to_string(at[0].AsInt() + at[2].AsInt() / 2) + " " + std::to_string(at[1].AsInt() + at[3].AsInt() / 2);
                                }
                    if (click.empty() || !p.Order(click).empty()) {
                        Check(false, what + ": no \"" + words + "\" to click\n    " + p.Window());
                        return false;
                    }
                    continue;
                }
                if (const std::string wrong = p.Order(order); !wrong.empty()) {
                    Check(false, what + ": " + order + ": " + wrong + "\n    " + p.Window());
                    return false;
                }
            }
        Check(true, what);
        return true;
    };
    // The last save written, taken away; the next run finds what is put there.
    const auto take = [&](const char* name) {
        fs::path last;
        for (const auto& e : fs::recursive_directory_iterator(games, ec))
            if (e.is_regular_file() && (last.empty() || e.last_write_time() > fs::last_write_time(last))) last = e.path();
        const bool there = !last.empty() && fs::copy_file(last, kept / name, ec);
        Check(there, std::string(name) + ": saved as " + (last.empty() ? "nothing" : fs::relative(last, games, ec).string()));
        return there;
    };
    const auto leaveOnly = [&](const char* name, const fs::path& as) {
        fs::remove_all(games, ec);
        fs::create_directories((games / as).parent_path(), ec);
        return fs::copy_file(kept / name, games / as, ec) && !ec;
    };
    const auto end = [&](Pipe& p, Process& game, const char* what) {
        p.Call("app.quit");
        Check(game.Ended(60000), std::string(what) + ": the game ends");
    };
    const auto load = [&](Pipe& p, bool folder) {
        if (!p.Waits("menu", 60000) || !p.Click(660, 190, "menu") || !p.Click(640, 70, "menu")) return false;
        if (folder) {  // the first row: its only save is chosen then
            if (!p.Click(157, 134, "menu")) return false;
            Sleep(600);  // no double click
        }
        return p.Click(510, 553, "adventure");
    };

    std::printf("a game of two days\n");
    {
        Process game;
        Pipe p(pipe);
        Check(game.Start(command("first.log", "--maps " + Quote((root / "Maps").string()) + " --map Deeds.h3m --seed 1" + record)) && p.Connect() && p.Waits("menu", 60000) &&
                  p.Click(620, 70, "menu") && p.Click(650, 70, "menu") && p.Click(495, 553, "adventure") && p.Order("yes").empty(),
              "a new game");
        if (play(p, "the first day", {{"go 17 23 5", "c 460 345", "w 30722", "c 350 412", "w 30722"}, Save("a")}) && take("a") &&
            play(p, "a cheat, an option and the second day", {kCheat, kOption, kDay, {"go 21 9 1", "go 9 25 5", "..."}, Save("b")}))
            take("b");
        end(p, game, "two days");
    }
    std::printf("the save moved into a folder under another name\n");
    {
        Process game;
        Pipe p(pipe);
        // A save beside the folder: without any the menu says that there is nothing to load.
        Check(leaveOnly("a", "Early.GM1") && fs::create_directories(games / "Night", ec) && fs::copy_file(kept / "b", games / "Night" / "Renamed.GM1", ec) &&
                  game.Start(command("second.log", record)) && p.Connect() && load(p, true), "it is loaded from there");
        if (play(p, "the third day, an option and a cheat", {{"select 1", "key d", "..."}, kOption, kDay, kCheat, {"go 7 29 9"}, Save("c")})) {
            take("c");
        }
        end(p, game, "the third day");
    }
    std::printf("the first day's save again\n");
    {
        Process game;
        Pipe p(pipe);
        Check(leaveOnly("a", "Early.GM1") && game.Start(command("third.log", record)) && p.Connect() && load(p, false), "it is loaded");
        if (play(p, "another way: an option, two days, a cheat", {{"go 19 24 5", "..."}, kOption, kDay, kCheat, {"select 1", "key d", "..."}, kDay, {"go 28 16 4"}, Save("d")}) && take("d") && play(p, "its day's end", {kDay}))
            take("e");  // the automatic save of the new day
        end(p, game, "another way");
    }
    std::printf("the automatic save of the day that began\n");
    {
        Process game;
        Pipe p(pipe);
        Check(leaveOnly("e", "Early.GM1") && game.Start(command("fourth.log", record)) && p.Connect() && load(p, false), "it is loaded");
        if (play(p, "one more day", {kDay, {"select 1", "key d", "..."}, Save("f")})) take("f");
        end(p, game, "one more day");
    }

    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(root / "rec", ec))
        if (e.path().extension() == ".h3r") files.push_back(e.path());
    Check(files.size() == 1, "one recording (" + std::to_string(files.size()) + ")");
    if (failures || files.size() != 1) return std::printf("kept: %s\n%d failures\n", root.string().c_str(), failures), 1;
    std::vector<SaveMark> marks;
    {
        Store store;
        std::string error;
        Check(store.Open(files[0].string(), false) && app::replay::Check(store, &error), "the file is whole " + error);
        for (const char* name : {"a", "b", "c", "d", "f"}) {
            const std::string bytes = ReadText(kept / name);
            const SaveMark m = store.FindSave(app::replay::Fnv(app::replay::Bytes(bytes.begin(), bytes.end())), bytes.size());
            Check(m.id != 0, std::string("the save ") + name + " is in it: " + m.name);
            marks.push_back(m);
        }
        const auto passes = [&](const SaveMark& way, const SaveMark& through) {
            std::vector<uint32_t> ids;
            return store.Way(way.after, ids) && std::find(ids.begin(), ids.end(), through.after) != ids.end();
        };
        Check(passes(marks[2], marks[0]) && passes(marks[2], marks[1]), "the third day goes on from the second");
        Check(passes(marks[4], marks[3]) && passes(marks[4], marks[0]) && !passes(marks[4], marks[1]), "the other way goes on from the first day alone");
    }
    if (failures) return std::printf("kept: %s\n%d failures\n", root.string().c_str(), failures), 1;

    struct Way {
        const char* name;
        const SaveMark& save;
        int cheats, options;
    };
    const Way ways[] = {{"the first way", marks[2], 2, 2}, {"the other way", marks[4], 1, 1}};
    const std::string tool = (fs::path(exe).parent_path() / "h3_replay_file.exe").string();
    for (const Way& w : ways) {
        const std::string name = w.name;
        std::printf("%s\n", name.c_str());
        char id[64];
        std::snprintf(id, sizeof id, "%016llx:%u", static_cast<unsigned long long>(w.save.hash), w.save.id);  // as the viewer names it, the tool by its number
        const fs::path text = root / (name + " text");
        (void)std::system(("\"" + Quote(tool) + " unpack " + Quote(files[0].string()) + " " + Quote(text.string()) + " " + std::to_string(w.save.id) + "\"").c_str());
        std::string lines;
        for (const auto& e : fs::directory_iterator(text, ec))
            if (e.path().filename().string().rfind("seg_", 0) == 0) lines += ReadText(e.path());
        const int steps = Count(lines, "\nin "), sums = Count(lines, "state ");
        Check(steps > 20 && sums * 2 > steps, name + ": " + std::to_string(steps) + " steps, " + std::to_string(sums) + " sums");
        Check(Count(lines, "cheat nwctrinity") == w.cheats, name + ": its cheats (" + std::to_string(Count(lines, "cheat nwctrinity")) + ")");
        Check(Count(lines, "set option ") >= w.options, name + ": its options (" + std::to_string(Count(lines, "set option ")) + ")");
        const std::string replay = "--replay " + Quote(files[0].string()) + " --replay-save " + id;
        std::vector<fs::path> segments;
        for (const auto& e : fs::directory_iterator(text, ec))
            if (e.path().filename().string().rfind("seg_", 0) == 0) segments.push_back(e.path());
        std::sort(segments.begin(), segments.end());
        const std::vector<Turn> turns = TurnsOf(segments);
        std::string toTurns;  // the sums at once: on the pause that follows the map may scroll, which puts the hero down until the replay goes on
        for (size_t i = turns.size(); i-- > 0;)
            toTurns += "jump " + std::to_string(turns[i].step) + " " + std::to_string(turns[i].turn) + " 0\nsay turn" + std::to_string(i) + "\n";
        const auto stands = [&](const std::string& said, const std::string& what) {
            std::string wrong;
            for (size_t i = 0; i < turns.size(); ++i) {
                const std::string head = "replay: turn" + std::to_string(i) + " ";
                const size_t at = said.find(head);
                const std::string line = at == std::string::npos ? "" : said.substr(at, said.find_first_of("\r\n", at) - at), state = After(line, " state ");
                if (state.empty() || (state != turns[i].state && state != turns[i].next))
                    wrong += "\n    step " + std::to_string(turns[i].step) + " turn " + std::to_string(turns[i].turn) + " " + turns[i].state + "/" + turns[i].next + ": " + line;
            }
            Check(turns.size() > 2 && wrong.empty(), name + ", " + what + ": the recorded sums at the beginnings of " + std::to_string(turns.size()) + " turns" + wrong);
        };
        {
            // The same file as if of another build, a turn's kept state exchanged for another's (as an old remake left it): not to be believed.
            std::vector<fs::path> states;
            for (const auto& e : fs::directory_iterator(text, ec))
                if (e.path().filename().string().rfind("turn_", 0) == 0) states.push_back(e.path());
            std::sort(states.begin(), states.end());
            // Not the last one: the first jump of all plays on to it.
            if (states.size() > 2) fs::copy_file(states.front(), states[states.size() - 2], fs::copy_options::overwrite_existing, ec);
            for (const fs::path& segment : segments) {
                std::string lines = ReadText(segment);
                const std::string word = " build ";
                if (const size_t made = lines.find("\nmade "), at = lines.find(word, made); made != std::string::npos && at != std::string::npos)
                    lines.replace(at + word.size(), 8, "00000001");
                std::ofstream(segment, std::ios::binary) << lines;
            }
            const fs::path other = root / (name + " other.h3r"), orders = root / "turns.txt";
            (void)std::system(("\"" + Quote(tool) + " pack " + Quote(text.string()) + " " + Quote(other.string()) + "\"").c_str());
            std::ofstream(orders) << "speed 16\n" << toTurns << "quit\n";
            Process viewer;
            Check(states.size() > 2 && viewer.Start(command(name + " other.log", "--replay " + Quote(other.string()) + " --replay-commands " + Quote(orders.string()))) &&
                      viewer.Ended(620000), name + ", another build's file with a wrong state: ended");
            const std::string said = ReadText(root / (name + " other.log"));
            Check(said.find("is not the recorded state") != std::string::npos, name + ", another build's file: the wrong state is seen");
            stands(said, "another build's file");
        }
        // Every step by the hidden pass; then shown, from the start and from jumps there and back.
        std::string commands = "speed 16\nplay\nsay end\n";
        const auto jump = [&](int step, int number) { commands += "jump " + std::to_string(step) + "\nplay\nsay end" + std::to_string(number) + "\n"; };
        for (const int part : {3, 1, 2}) jump(steps * part / 4, part);
        jump(steps / 4 + 1, 4);  // one of them is in the middle of the typed cheat
        commands += toTurns;
        std::ofstream(root / "commands.txt") << commands << "quit\n";
        const struct {
            const char *log, *what;
            std::string more;
        } passes[] = {{"list.log", "the hidden pass", " --replay-index"}, {"shown.log", "the shown one", " --replay-commands " + Quote((root / "commands.txt").string())}};
        for (const auto& pass : passes) {
            const std::string log = name + " " + pass.log;
            Process viewer;
            Check(viewer.Start(command(log, replay + pass.more)) && viewer.Ended(620000), name + ", " + pass.what + ": ended");
            const std::string said = ReadText(root / log);
            for (const char* parted : {"goes another way", "is not this one's", "differs from the recording", "is not the recorded state", "the sum of another build", "the game is another"})
                Check(!said.empty() && said.find(parted) == std::string::npos, name + ", " + pass.what + ": nothing \"" + parted + "\"");
            if (std::string(pass.log) != "shown.log") continue;
            // "replay: end step N place P state S rng R trouble T went W others O kept K"
            std::vector<std::string> ends;
            for (const char* end : {"end", "end3", "end1", "end2", "end4"}) {
                const std::string head = std::string("replay: ") + end + " ";
                const size_t at = said.find(head);
                ends.push_back(at == std::string::npos ? "" : said.substr(at + head.size(), said.find_first_of("\r\n", at) - at - head.size()));
            }
            Check(ends[0].find("step " + std::to_string(steps + 1) + " ") == 0 && ends[0].find(" trouble 0 went 0 others 0") != std::string::npos,
                  name + ": played to its end (" + ends[0] + ")");
            stands(said, pass.what);
            // Where the game waits is not the state: the last step may still be on its way.
            for (std::string& e : ends)
                if (const size_t from = e.find("place "), to = e.find("state "); from < to && to != std::string::npos) e.erase(from, to - from);
            for (size_t i = 1; i < ends.size(); ++i) Check(ends[i] == ends[0], name + ": the same end from jump " + std::to_string(i) + (ends[i] == ends[0] ? "" : " (" + ends[i] + ")"));
        }
    }
    if (failures || keep) std::printf("kept: %s\n", root.string().c_str());
    else fs::remove_all(root, ec);
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: h3_replay_ways_smoke <h3_game.exe> [keep]\n");
        return 1;
    }
    SetConsoleOutputCP(CP_UTF8);
    return Run(fs::absolute(argv[1]).make_preferred().string(), argc > 2);
}
