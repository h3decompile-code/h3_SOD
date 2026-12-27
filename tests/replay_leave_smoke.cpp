// Every way out of a watched game while the recording waits: the system options and the keys on the map, in a town, the options of a battle
// and its keys, SoD_SP's quick load, the window's cross. Each asks the viewer's own question or says why not; answered with "no" the game
// stands as it stood: the same step, state, generator and picture, and "play" goes on without a difference. Answered with "yes" the menu
// opens where it is said to: its first window after a watched recording, its window for loading after "load game".
//
//   h3_replay_leave_smoke <h3_game.exe> [keep]
//
// Exit 0 passed, 1 failed, 77 skipped (no game data). Idle priority, H3_AV_MUTE=1, ended by its own handle.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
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
bool Has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// A way out: what is pressed, in the viewer's commands ("," between them), and what comes of it.
struct Way {
    const char* name;
    const char* press;
    enum { kAsked, kRefused, kDimmed } comes;
    const char* close = "";  // what closes the window it was done from
};
const char* const kOptions = "key 0x4f,wait 600,";
const std::vector<Way> kOnMap{
    {"the options' load", "options,click 453 348", Way::kAsked, "key 0x1b"},
    {"the options' main menu", "options,click 565 407", Way::kAsked, "key 0x1b"},
    {"the options' quit", "options,click 453 524", Way::kAsked, "key 0x1b"},
    {"the options' save", "options,click 565 348", Way::kDimmed, "key 0x1b"},
    {"the options' restart", "options,click 453 407", Way::kDimmed, "key 0x1b"},
    {"the key L", "key 0x4c", Way::kAsked},
    {"the key N", "key 0x4e", Way::kRefused},
    {"the key Esc", "key 0x1b", Way::kAsked},
    {"the key S", "key 0x53", Way::kRefused},
    {"the key E", "key 0x45,wait 600,key 0x0d", Way::kRefused},
    {"the quick load", "held 1,key 0x78,held 0", Way::kAsked},
    {"the quick save", "key 0x78", Way::kRefused},
    {"the window's cross", "close", Way::kAsked},
};
const std::vector<Way> kInTown{
    {"the window's cross", "close", Way::kAsked},
};
const std::vector<Way> kInBattle{
    {"the options' load", "options,click 232 495", Way::kAsked, "key 0x1b"},
    {"the options' restart", "options,click 343 495", Way::kDimmed, "key 0x1b"},
    {"the options' main menu", "options,click 455 495", Way::kAsked, "key 0x1b"},
    {"the key L", "key 0x4c", Way::kAsked},
    {"the quick load", "held 1,key 0x78,held 0", Way::kAsked},
    {"the window's cross", "close", Way::kAsked},
};
struct Stop {
    const char* name;
    char kind;  // of the place the recording waits at
    const std::vector<Way>& ways;
};
const Stop kStops[] = {{"map", 'M', kOnMap}, {"town", 'W', kInTown}, {"battle", 'B', kInBattle}};

struct Said {
    std::string step, place, state, rng, trouble;
    bool Between() const { return place == "-0"; }  // two looks at the input: it waits nowhere for that moment
    bool Same(const Said& o) const { return !state.empty() && step == o.step && (place == o.place || Between() || o.Between()) && state == o.state && rng == o.rng && trouble == "0"; }
};
Said SaidAs(const std::string& log, const std::string& name) {
    Said s;
    const std::string head = "replay: " + name + " step ";
    const size_t at = log.find(head);
    if (at == std::string::npos) return s;
    const std::string line = log.substr(at + head.size() - 5, log.find_first_of("\r\n", at) - at - head.size() + 5);
    const auto of = [&](const char* from, const char* to) {
        const size_t a = line.find(from), b = line.find(to, a);
        return a == std::string::npos || b == std::string::npos ? std::string() : line.substr(a + std::strlen(from), b - a - std::strlen(from));
    };
    return {of("step ", " place"), of("place ", " state"), of("state ", " rng"), of("rng ", " trouble"), of("trouble ", " went")};
}
// The part of the game's picture that differs, in thousandths: what moves on a paused game by itself is little.
int Differs(const fs::path& a, const fs::path& b) {
    const std::string x = ReadText(a), y = ReadText(b);
    constexpr size_t kHead = 54;
    if (x.size() != y.size() || x.size() <= kHead) return 1000;
    size_t n = 0;
    for (size_t i = kHead; i < x.size(); ++i) n += x[i] != y[i];
    return int(n * 1000 / (x.size() - kHead));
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
    SetConsoleOutputCP(CP_UTF8);
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_replay_leave_smoke");
    fs::remove_all(root, ec);
    for (const char* folder : {"Maps", "Mods", "games", "H3SOD_Data"}) fs::create_directories(root / folder, ec);
    std::ofstream(root / "Maps" / "Ends.h3m", std::ios::binary) << deeds::MakeEndsMap();
    std::ofstream(root / "H3SOD_Data" / "h3_mod.ini")
        << "[Mod.sodsp]\nEnabled=1\nPreset=sodsp\nValues=all\n[Mod.sodsp.Rules]\nPreset=sodsp\nValues=all\n[Mod.hd]\nEnabled=1\nPreset=hd\nValues=all\n[Mod.hd.Rules]\nPreset=hd\nValues=all\nCustom=1\nquickCombat=0\n";
    const auto command = [&](const std::string& log, const std::string& more) {
        return Quote(exe) + " --game " + Quote(original) + " --exe " + Quote(reference) + " --user " + Quote(root.string()) + " --mods " + Quote((root / "Mods").string()) +
               " --hidden --nosound --resolution 800x600 --time-limit 400000 --log " + Quote((root / log).string()) + " " + more;
    };
    const auto top = [](Pipe& p) {
        const std::string w = p.Window();
        const size_t at = w.find("\"class\":\"");
        return at == std::string::npos ? std::string() : w.substr(at + 9, w.find('"', at + 9) - at - 9);
    };
    const std::string pipe = "h3leave_" + std::to_string(GetCurrentProcessId());
    const fs::path replays = root / "H3SOD_Data" / "Replays";
    {
        Process game;
        Pipe p(pipe);
        Check(game.Start(command("game.log", "--maps " + Quote((root / "Maps").string()) + " --map Ends.h3m --seed 1 --control " + pipe + " --record " + Quote(replays.string()))) &&
                  p.Connect() && p.Waits("menu", 60000) && p.Click(620, 70, "menu") && p.Click(650, 70, "menu") && p.Click(495, 553, "adventure") && p.Order("yes").empty(),
              "a new game on our map");
        std::string wrong;
        const deeds::End& e = deeds::kEnds[2];
        const std::string go = "go " + std::to_string(e.x + 2) + " " + std::to_string(e.y) + " " + std::to_string(e.hero);
        for (const std::string& order : std::vector<std::string>{"key t", "key enter", "key escape", go, "b surrender"})
            if (wrong.empty()) wrong = p.Order(order);
        constexpr int kMost = 20;
        for (int k = 0; k < kMost && wrong.empty() && top(p) != "AdvWindow"; ++k) wrong = p.Order("yes");
        for (const char* order : {"key s", "key e", "key enter", "yes"})
            if (wrong.empty() && (std::string(order) != "yes" || top(p) != "AdvWindow")) wrong = p.Order(order);
        Check(wrong.empty() && top(p) == "AdvWindow", "a town, a battle, saved" + (wrong.empty() ? "" : ": " + wrong + "\n    " + p.Window()));
        p.Call("app.quit");
        Check(game.Ended(60000), "the game ends");
    }
    fs::path recording;
    for (const auto& e : fs::directory_iterator(replays, ec))
        if (e.path().extension() == ".h3r") recording = e.path();
    const auto watch = [&](const std::string& name, const std::string& commands) {
        std::ofstream(root / (name + ".txt")) << commands;
        Process viewer;
        Check(viewer.Start(command(name + ".log", "--replay " + Quote(recording.string()) + " --replay-commands " + Quote((root / (name + ".txt")).string()))) && viewer.Ended(420000), name + ": watched");
        return ReadText(root / (name + ".log"));
    };

    // Where the recording waits at each step.
    constexpr int kSteps = 14;
    std::string look;
    for (int i = 1; i <= kSteps; ++i) look += "jump " + std::to_string(i) + " 0 0 in\nwait 100\nsay at" + std::to_string(i) + "\n";
    const std::string places = watch("places", look + "quit\n");
    for (const Stop& stop : kStops) {
        int step = 0;
        for (int i = 1; i <= kSteps && !step; ++i) {
            const std::string place = SaidAs(places, "at" + std::to_string(i)).place;
            const bool found = stop.kind == 'W' ? place.rfind("T", 0) == 0 || place.rfind("W2", 0) == 0 : !place.empty() && place[0] == stop.kind;
            if (found && (stop.kind != 'M' || i > 1)) step = i;
        }
        const std::string where = stop.name;
        Check(step > 0, where + ": a step there, " + std::to_string(step));
        if (!step) continue;
        for (const bool trial : {false, true}) {  // untouched, and after something was looked at in the paused game
            const std::string name = where + (trial ? "_trial" : "_pause");
            const auto shot = [&](const std::string& n) { return "shot " + (root / (name + n + ".bmp")).string() + "\n"; };
            std::string c = "jump " + std::to_string(step) + " 0 0 in\nplace own\nwait 500\n";
            if (trial) c += stop.kind == 'W' ? "right 400 300\nwait 300\nrelease\n" : "key 0x4f\nwait 600\nkey 0x1b\nwait 600\n";
            c += "mouse 400 300\nwait 300\nplace own\nsay before\n" + shot("before");
            for (size_t i = 0; i < stop.ways.size(); ++i) {
                const Way& way = stop.ways[i];
                std::string press = way.press;
                if (press.rfind("options,", 0) == 0) press = kOptions + press.substr(8);
                for (char& ch : press)
                    if (ch == ',') ch = '\n';
                const std::string n = std::to_string(i);
                c += "say way" + n + "\n" + press + "\nwait 700\nwindows " + n + "\n" + shot("w" + n);
                if (way.comes == Way::kAsked) c += "key 0x1b\nwait 500\n";
                if (way.comes == Way::kRefused) c += "key 0x0d\nwait 500\n";
                if (*way.close) c += std::string(way.close) + "\nwait 500\n";
                c += "mouse 400 300\nwait 300\nplace own\nsay after" + n + "\n" + shot("a" + n);
            }
            c += "play\nsay on\nquit\n";
            const std::string log = watch(name, c);
            const Said before = SaidAs(log, "before");
            for (size_t i = 0; i < stop.ways.size(); ++i) {
                const Way& way = stop.ways[i];
                const std::string n = std::to_string(i), what = name + ", " + way.name + ": ";
                const size_t from = log.find("replay: way" + n + " "), to = log.find("replay: after" + n + " ");
                const std::string between = from == std::string::npos || to == std::string::npos ? std::string() : log.substr(from, to - from);
                const size_t at = between.find("replay: windows " + n + " ");
                const std::string windows = at == std::string::npos ? std::string() : between.substr(at, between.find_first_of("\r\n", at) - at);
                const bool box = (Has(windows, "::DialogBox") || Has(windows, " the question"));
                Check(box == (way.comes != Way::kDimmed) && Has(between, "not in a trial") == (way.comes == Way::kRefused), what + (way.comes == Way::kAsked ? "asked" : way.comes == Way::kRefused ? "told why not" : "nothing") + " " + windows);
                const Said after = SaidAs(log, "after" + n);
                const int differs = Differs(root / (name + "before.bmp"), root / (name + "a" + n + ".bmp"));
                constexpr int kMoves = 60;
                Check(after.Same(before) && differs < kMoves, what + "as before: step " + after.step + " place " + after.place + " state " + after.state + ", picture " + std::to_string(differs));
            }
            const Said on = SaidAs(log, "on");
            Check(on.trouble == "0" && std::atoi(on.step.c_str()) > step && !Has(log, "is not the recorded state"), name + ": plays on to step " + on.step);
        }
    }

    // Asked wherever it is, at once: "no" leaves all as it was, after "yes" nothing goes anywhere any more.
    const auto count = [](const std::string& text, const char* what) {
        size_t n = 0;
        for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) ++n;
        return n;
    };
    struct Moment {
        const char *name, *before, *press;  // "quick": the last press but one leads there, the last closes
    };
    const Moment kMoments[] = {{"on a pause", "jump 5 0 0 in\n", "quick 60 "}, {"at the end", "jump 9999 0 0 in\n", "quick 60 "}, {"playing", "jump 1\n", "quick 300 k32 "},
                               {"on a jump back", "jump 9999 0 0 in\n", "quick 5 b1 "}, {"on a jump on", "jump 1\n", "quick 5 b99 "}, {"in a battle", "jump 12 0 0 in\n", "quick 60 "}};
    for (const Moment& m : kMoments) {
        std::string plain = "?";
        for (const char* close : {"", "cno", "xno", "c27", "cyes", "xyes"}) {
            const std::string name = std::string(m.name) + " " + (*close ? close : "nothing"), press = std::string(m.press) + close;
            if (!*close && !std::strchr(m.press + 6, 'b')) continue;
            std::string file = "ask_" + name;
            std::replace(file.begin(), file.end(), ' ', '_');
            const std::string log = watch(file, std::string("index\n") + m.before + "wait 500\nsay was\n" + press + "\nwait 300\nsay is\nquit\n");
            const Said was = SaidAs(log, "was"), is = SaidAs(log, "is");
            if (!*close) {
                plain = is.step + " " + is.state;
                continue;
            }
            const size_t asked = log.find("replay: asks to close");
            Check(asked != std::string::npos && count(log, "replay: asks to close") == 1, name + ": asked once");
            if (std::string(close).find("yes") != std::string::npos) {
                const std::string after = asked == std::string::npos ? "" : log.substr(asked);
                Check(Has(after, "replay: closes") && !Has(after, "goes from") && !Has(after, "loads step") && !Has(after, "is: "), name + ": closed at once");
            } else if (std::string(m.press).find('b') != std::string::npos) {
                Check(Has(log, "replay: stays") && is.step + " " + is.state == plain, name + ": the jump comes where it does without it: " + is.step + ", " + plain);
            } else if (std::string(m.press).find("k32") != std::string::npos) {
                Check(Has(log, "replay: stays") && Has(log, ": goes"), name + ": plays on");
            } else {
                Check(Has(log, "replay: stays") && is.step == was.step && is.state == was.state, name + ": stands as it stood: " + is.step);
            }
        }
    }

    // From the menu, and back to it.
    struct Back {
        const char *name, *press, *window;
    };
    const Back kBacks[] = {{"the window's own cross", "", "MainMenu"}, {"main menu", "key 0x1b\n", "MainMenu"}, {"load game", "key 0x4c\n", "LobbyWindow"}, {"quit", "key 0x4f\nwait 600\nclick 453 524\n", ""}};
    for (const Back& back : kBacks) {
        const std::string name = back.name;
        std::ofstream(root / "viewer.txt") << "jump 2\nwait 500\n" << back.press << (*back.press ? "wait 700\nkey 0x0d\nwait 9000\n" : "") << "quit\n";
        Process game;
        Pipe p(pipe + "m");
        const std::string file = "menu" + std::to_string(&back - kBacks) + ".log";
        const fs::path log = root / file;
        Check(game.Start(command(file, "--control " + pipe + "m --viewer-commands " + Quote((root / "viewer.txt").string()))) && p.Connect() && p.Waits("menu", 60000) &&
                  p.Click(660, 190, "menu") && p.Click(640, 70, "menu"),
              "menu, " + name + ": the load window");
        Check(p.Click(200, 134, "menu") && p.Click(296, 32, "menu"), "menu, " + name + ": the recordings");
        Json at = Json::Object();
        at["x"] = 495, at["y"] = 553;
        p.Call("input.click", at);
        constexpr int kWait = 1200;  // times 50 ms
        for (int i = 0; i < kWait && !Has(ReadText(log), "replays: back in the menu") && !game.Ended(0); ++i) Sleep(50);
        Check(Has(ReadText(log), "replays: back in the menu") || !*back.window, "menu, " + name + ": watched and closed");
        if (*back.window) {
            const bool waits = p.Waits("menu", 60000);
            Sleep(500);
            Check(waits && top(p) == back.window, "menu, " + name + ": back in " + top(p));
            p.Call("app.quit");
        }
        Check(game.Ended(60000), "menu, " + name + ": the program ends");
    }
    if (!keep && !failures) fs::remove_all(root, ec);
    else std::printf("kept: %s\n", root.string().c_str());
    return failures ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return std::printf("usage: h3_replay_leave_smoke <h3_game.exe> [keep]\n"), 1;
    const int result = Run(argv[1], argc > 2 && std::string(argv[2]) == "keep");
    std::printf(result == 0 ? "PASSED\n" : result == 77 ? "" : "FAILED\n");
    return result;
}
