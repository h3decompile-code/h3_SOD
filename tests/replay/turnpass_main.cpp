// h3_turnpass: a game run on the original with its real mods and on ours, and the two compared
// (re/notes/paragon-replay.md). tools/scripts/turn_pass.py runs both sides over saved games.
//   h3_turnpass run original|ours <script> <out folder> [options]   one side, in a hidden process of its own
//   h3_turnpass repeat original|ours <recording> <segment> <out folder>   a recorded segment (app/recorder.h) repeated
//   h3_turnpass compare <original's folder> <our folder> [--most N]
//   h3_turnpass tracetest <a side's folder>    each value of its trace changed: the comparison must name it
//   h3_turnpass save <saved game> <checkpoint NNNN.bin>    a saved game against the state of a run
// Options: --game <folder of tools/scripts/replay_stand.py> (default build/replay_game), --turns N (the end-turn policy
// for so many days, default 1), --seed N (srand(N) before every end of turn), --ms N (the clock's step per frame),
// --shots, --trace, --quick 0|1 (quick combat, default 1).
// A side's folder: events.txt (inputs, checkpoints), draws.txt (every draw), NNNN.bin (the checkpoints' states).
// Exit codes: 0 the same, 1 different, 2 a side failed.
#include <algorithm>
#include <windows.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "app/recorder.h"
#include "h3/map/h3m_io.h"
#include "oracle/common.h"
#include "oracle/driver.h"
#include "replay/original_engine.h"
#include "replay/reserved_child.h"
#include "replay/state_diff.h"
#include "replay/trace_file.h"

namespace fs = std::filesystem;

namespace {

// configStruct's words (h3/game/prefs.h) set alike on both sides.
constexpr int kWalkSpeedComputer = 0, kWalkSpeed = 1, kAutosave = 6, kMoveReminder = 8, kQuickCombat = 9, kCombatSpeed = 37;
constexpr int32_t kFastestWalk = 4;

constexpr const char* kSettingsFile = "settings.txt";  // the recorded words of configStruct at each checkpoint

struct Args {
    std::vector<std::string> plain;
    std::string game = "build\\replay_game";
    int turns = 0, ms = 1, quick = 1;
    bool quickGiven = false;  // else a recording's HD option goes with its configStruct word
    size_t most = 12;
    int64_t turnRng = -1;  // the first computer's turn starts with this generator
    int32_t turnPlayer = -1;
    int64_t temperSeed = -1;  // the heroes' aggressiveness drawn from this seed
    std::string tempers;      // or given
    bool seeded = false, shots = false, trace = false;
    uint32_t seed = 0;
    std::string rest;  // the options again, for the child of `pass`
};
Args Parse(int argc, char** argv) {
    Args a;
    for (int i = 1; i < argc; ++i) {
        const std::string s = argv[i];
        const auto value = [&] {
            const std::string v = i + 1 < argc ? argv[++i] : "";
            a.rest += " " + s + " " + oracle::Quote(v);
            return v;
        };
        if (s == "--game") a.game = value();
        else if (s == "--turns") a.turns = std::atoi(value().c_str());
        else if (s == "--tempers") a.temperSeed = std::atoi(value().c_str());
        else if (s == "--heroes") a.tempers = value();
        else if (s == "--turn-player") a.turnPlayer = std::atoi(value().c_str());
        else if (s == "--turn-rng") a.turnRng = int64_t(std::strtoul(value().c_str(), nullptr, 16));
        else if (s == "--seed") a.seeded = true, a.seed = uint32_t(std::strtoul(value().c_str(), nullptr, 0));
        else if (s == "--ms") a.ms = std::atoi(value().c_str());
        else if (s == "--quick") a.quick = std::atoi(value().c_str()), a.quickGiven = true;
        else if (s == "--most") a.most = size_t(std::atoi(value().c_str()));
        else if (s == "--shots") a.shots = true, a.rest += " --shots";
        else if (s == "--trace") a.trace = true, a.rest += " --trace";
        else a.plain.push_back(s);
    }
    return a;
}

std::vector<uint8_t> ReadAll(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
std::string MarkFile(int index) {
    char b[24];
    std::snprintf(b, sizeof b, "%04d.bin", index);
    return b;
}

// The heroes' aggressiveness as the recorder writes it: the floats' bits in hex.
std::vector<uint32_t> Tempers(const std::string& text) {
    std::istringstream in(text);
    std::vector<uint32_t> all;
    for (std::string word; in >> word;) all.push_back(uint32_t(std::strtoul(word.c_str(), nullptr, 16)));
    return all;
}

// The stand's window (tools/scripts/replay_stand.py); the inputs' points are its pixels.
constexpr const char* kStandSize = "800x600";
// Lines that say what happens by itself or are for the reader: nothing to do for the repeat. `options` is the script's (repeat_game.py).
constexpr const char* kTold[] = {"h3rec", "loaded", "options", "turn", "battle", "battle_end", "saved", "end", "state", "#", "old", "made"};

// A recorded segment (app/recorder.h): the load of its save, then its inputs.
// `follows`: the segment goes on from the one before without a load, as the player's game did.
bool ReadSegment(const fs::path& file, oracle::RunOptions& o, std::string& save, bool follows) {
    std::ifstream f(file);
    if (!f) return false;
    if (!follows)
    for (const char* load : {"click 660 190", "click 640 70", "click 200 130", "click 510 553"}) {  // Load, Single, the first, Load
        oracle::Step s;
        oracle::ParseStep(load, s);
        o.steps.push_back(s);
    }
    oracle::Step next;
    bool plain = false;  // the last input was given by the original's place
    int number = 0;
    const auto refuse = [&](const std::string& line, const char* why) {
        std::printf("not repeated: %s, line %d: %s: %s\n", file.filename().string().c_str(), number, why, line.c_str());
        return false;
    };
    for (std::string line; std::getline(f, line);) {
        ++number;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream words(line);
        std::string kind;
        if (!(words >> kind)) continue;
        // Every kind of line is named here: one that says what the original would have to do and is passed over would let the repeat go
        // another way without a word.
        if (kind == "save") {
            if (!follows) save = line.substr(5);
        } else if (kind == "size") {
            if (line != std::string("size ") + kStandSize) return refuse(line, "the stand has another size");
        } else if (kind == "config") {
            if (follows) continue;
            for (std::string word; words >> word;) o.repeatConfig.push_back({std::atoi(word.c_str()), std::atoi(word.substr(word.find('=') + 1).c_str())});
        } else if (kind == "heroes") {
            if (!follows) o.tempers = Tempers(line.substr(7));
        } else if (kind == "worths") {
            if (!follows) o.worths = line.substr(std::strlen("worths"));
        } else if (kind == "set") {
            // What the player's own input changed changes on the original by that input. The mods' windows of ours are not there.
            std::string what, value;
            words >> what >> value;
            // Our system options stand otherwise than the original's. A click there says so (`plain`: the original's place); in an older
            // recording it does not, and is another row there. (Word 9, quick combat, is also written as a battle begins; in a battle's
            // own options the windows are the same.)
            if (what == "worth") continue;  // the computers' own work, done on both sides
            if (plain) continue;
            constexpr int kSystemOptionsWords = 15, kQuickCombatWord = 9;
            const bool ofOptions = (what == "config" && std::atoi(value.c_str()) < kSystemOptionsWords && std::atoi(value.c_str()) != kQuickCombatWord) || what == "option";
            if (ofOptions && next.at.rfind("W", 0) == 0) return refuse(line, "changed in the system options, whose rows stand elsewhere in the original");
            if (what == "config" || (what == "option" && value.rfind("hd.quickCombat=", 0) == 0)) continue;
            return refuse(line, "a setting that changed on the way");
        } else if (kind == "at") {
            const std::string text = line.substr(3);
            const size_t rng = text.find(" rng ");
            if (rng == std::string::npos) return refuse(line, "no generator");
            next = oracle::Step();
            next.at = text.substr(0, rng);
            std::istringstream told(text.substr(rng));
            for (std::string word, value; told >> word;) {
                if (!(told >> value)) return refuse(line, "a word without its value");
                if (word == "rng") next.rng = uint32_t(std::strtoul(value.c_str(), nullptr, 16));
                else if (word == "skip") next.skip = uint32_t(std::atoi(value.c_str()));
                else if (word == "state") next.state = std::strtoull(value.c_str(), nullptr, 16);
                else if (word == "view") {
                    next.hasView = true, next.view[0] = std::atoi(value.c_str());
                    told >> next.view[1] >> next.view[2];
                } else if (word != "ms") return refuse(line, ("an unknown word, " + word).c_str());  // ms: the player's time
            }
        } else if (kind == "in") {
            std::string what;
            words >> what;
            oracle::Step s;
            if ((what != "key" && what != "click" && what != "rclick" && what != "drag") || !oracle::ParseStep(line.substr(3), s))
                return refuse(line, "an unknown input");
            const auto ends = [&](const std::string& word) { return line.size() > word.size() && line.compare(line.size() - word.size(), word.size(), word) == 0; };
            plain = ends(" plain");
            if (ends(" own")) continue;  // in what only our version has: nothing on either side
            next.inputs = s.inputs, next.text = s.text;
            o.steps.push_back(next);
        } else if (line.rfind("# not recorded: ", 0) == 0) {
            // Only the wheel is let through (repeat_game.py says so): it moves a view or a list, and where that mattered the states part.
            if (line.rfind("# not recorded: wheel", 0) != 0) return refuse(line, "the player did what is no input");
        } else if (kind == "cheat") {
            // A typed code goes by its keys, which are inputs. The cheat menu is the exe's with /cheats, and the stand runs without.
            std::string code;
            if (!(words >> code) || code == "menu") return refuse(line, "a command of the cheat menu");
        } else if (std::none_of(std::begin(kTold), std::end(kTold), [&](const char* k) { return kind == k; })) {
            return refuse(line, ("an unknown kind, " + kind).c_str());
        }
    }
    o.repeat = true;
    return !save.empty();
}

int Run(const Args& a) {
    const bool original = a.plain[1] == "original";
    const bool repeat = a.plain[0] == "repeat";
    const fs::path out = fs::absolute(a.plain[repeat ? 4 : 3]);
    const fs::path game = fs::absolute(a.game);
    std::error_code ec;
    fs::create_directories(out, ec);
    oracle::RunOptions o;
    std::string save;
    if (repeat) {  // one segment, or several in a row by commas
        std::istringstream names(a.plain[3]);
        for (std::string name; std::getline(names, name, ',');)
            if (!ReadSegment(fs::path(a.plain[2]) / name, o, save, !save.empty())) {
                std::printf("FAIL: no segment %s\n", name.c_str());
                return 2;
            }
    }
    std::ifstream script(a.plain[2]);
    if (!script && !repeat) {
        std::printf("FAIL: no script %s\n", a.plain[2].c_str());
        return 2;
    }
    for (std::string line; std::getline(script, line);) {
        oracle::Step s;
        if (oracle::ParseStep(line, s)) o.steps.push_back(s);
        else if (!line.empty() && line[0] != '#') std::printf("not a step: %s\n", line.c_str());
    }
    o.autoTurns = a.turns;
    o.msPerPoll = uint32_t(a.ms);
    o.turnMarks = true;
    o.temperSeed = a.temperSeed;
    if (!a.tempers.empty()) o.tempers = Tempers(a.tempers);
    o.firstTurnRng = a.turnRng;
    o.seedTurns = a.seeded;
    o.seed = a.seed;
    o.keepBytes = true;
    if (a.shots) {
        o.shots = (out / "shots").string();
        fs::remove_all(o.shots, ec);
        fs::create_directories(o.shots, ec);
    }
    if (!repeat) o.config = {{kWalkSpeedComputer, kFastestWalk}, {kWalkSpeed, kFastestWalk}, {kAutosave, 0}, {kMoveReminder, 0}, {kQuickCombat, a.quick}, {kCombatSpeed, 2}};
    oracle::EngineConfig c;
    c.mods = true;
    c.quickCombat = a.quick != 0;
    for (const auto& [index, value] : o.repeatConfig)
        if (index == kQuickCombat && !a.quickGiven) c.quickCombat = value != 0;
    c.startTurnOf = a.turnPlayer;
    c.gameDir = game.string();
    if (const char* exe = std::getenv("H3_GOG_EXE")) c.exePath = exe;
    c.userDir = (out / "user").string();
    c.logFile = (out / "game.log").string();
    fs::create_directories(out / "user" / "games", ec);
    if (!original)  // the saved games the original sees
        for (const auto& e : fs::directory_iterator(game / "games", ec)) fs::copy(e.path(), out / "user" / "games" / e.path().filename(), fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    if (repeat && !original) {  // (the original's folder is the caller's: tools/scripts/repeat_game.py)
        fs::remove_all(out / "user" / "games", ec);
        fs::create_directories(out / "user" / "games", ec);
        fs::copy(fs::path(a.plain[2]) / save, out / "user" / "games" / save.substr(5), ec);  // "NNNN_name": the save knows its name
    }
    std::ofstream events(out / "events.txt"), draws(out / "draws.txt");
    oracle::HookMessageBox();
    if (!oracle::InitFibers()) return 2;
    oracle::Runner run(original ? replay::MakeOriginalEngine(game.string(), uint32_t(a.ms), a.trace) : oracle::MakeCurrentEngine(), c, o);
    size_t drawn = 0, ofTheGame = 0;  // of the game's own generator: the others only choose what is shown or heard
    run.onDraw = [&](const oracle::Draw& d, const oracle::Probe& p) {
        ++drawn;
        ofTheGame += !d.other;
        char b[200];
        std::snprintf(b, sizeof b, "%c %d %d %u %08x %c %d %d %s\n", d.seed ? 's' : d.ranged ? 'r' : 'n', d.lo, d.hi, d.value, d.state,
                      d.other ? 'o' : '-', p.dayIndex, p.player, d.site.c_str());
        draws << b;
    };
    replay::TraceWriter trace((out / "trace.bin").string());
    run.onTrace = [&](const oracle::TraceEvent& e, const std::vector<uint8_t>& state) {
        draws << "# " << e.label << "\n";
        if (!e.wholeState) return trace.Write(e, uint32_t(ofTheGame));
        oracle::TraceEvent whole = e;
        for (oracle::TracePart& part : replay::GameParts(state)) whole.parts.push_back(std::move(part));
        trace.Write(whole, uint32_t(ofTheGame));
    };
    int mark = 0;
    run.onEvent = [&](const oracle::Event& e) {
        if (e.checkpoint) {
            events << "mark " << e.text << " " << oracle::Hex64(e.hash) << " draws " << drawn << std::endl;
            draws << "mark " << e.text << std::endl;
        } else if (e.text.rfind("idle", 0) != 0) {
            events << "in " << e.text << std::endl;
        }
    };
    std::string error;
    if (!run.Start(&error)) {
        std::printf("FAIL: %s\n", error.c_str());
        return 2;
    }
    oracle::Checkpoint point;
    const auto t0 = std::chrono::steady_clock::now();
    std::ofstream settings(out / kSettingsFile);
    while (run.Next(point)) {
        settings << run.Settings() << std::endl;
        std::ofstream f(out / MarkFile(mark++), std::ios::binary);
        f.write(reinterpret_cast<const char*>(run.LastBytes().data()), std::streamsize(run.LastBytes().size()));
    }
    if (!original) {  // what the repeat of a recording ran with: tools/scripts/repeat_game.py compares it with the recording's
        std::ofstream f(out / "options.txt", std::ios::binary);
        for (const auto& [key, value] : app::ModOptions()) f << key << "=" << value << "\n";
    }
    {
        std::ofstream f(out / "tempers.txt", std::ios::binary);  // what this side's own start had given the heroes, and the values set
        const std::vector<uint32_t> own = run.OwnTempers(), set = run.SetTo();
        for (size_t i = 0; i < own.size(); ++i) f << oracle::Hex64(own[i]).substr(8) << " " << (i < set.size() ? oracle::Hex64(set[i]).substr(8) : "-") << "\n";
    }
    std::ofstream(out / "worths.txt", std::ios::binary) << run.OwnWorths() << "\n";  // what this side's own start had left there
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    events << "end " << run.End() << std::endl;
    std::printf("%s: %d checkpoints, %zu draws, %.1f s, end: %s\n", a.plain[1].c_str(), mark, drawn, s, run.End().c_str());
    draws.close();
    std::fflush(nullptr);
    // The original's modules are not made to be unloaded.
    TerminateProcess(GetCurrentProcess(), mark ? 0 : 2);
    return 2;
}

struct Side {
    std::vector<std::string> marks;                // the labels
    std::vector<std::vector<std::string>> draws;   // [i]: before mark i (the last: after them all)
    std::vector<std::string> settings;             // kSettingsFile's lines
};
bool Load(const fs::path& folder, Side& s) {
    std::ifstream e(folder / "events.txt");
    if (!e) return false;
    std::ifstream d(folder / "draws.txt");
    s.draws.emplace_back();
    std::ifstream c(folder / kSettingsFile);
    for (std::string line; std::getline(c, line);) s.settings.push_back(line);
    for (std::string line; std::getline(d, line);) {
        if (line.rfind("# ", 0) == 0) continue;  // the trace's events
        if (line.rfind("mark ", 0) == 0) s.marks.push_back(line.substr(5)), s.draws.emplace_back();
        else if (line.find(" o ") == std::string::npos) s.draws.back().push_back(line);  // a mod's own generator: traced in ours only
    }
    return true;
}
// A draw without its place: seeding or draw, the result, the generator after it.
std::string DrawKey(const std::string& line) {
    char kind = 0, other = 0;
    int lo = 0, hi = 0;
    unsigned value = 0, state = 0;
    if (std::sscanf(line.c_str(), "%c %d %d %u %x %c", &kind, &lo, &hi, &value, &state, &other) != 6) return line;
    char b[96];
    // The bounds only when they were given to random(lo, hi): some of the exe's callers divide rand() themselves.
    std::snprintf(b, sizeof b, "%c %u %08x", kind == 's' ? 's' : 'n', value, state);
    return b;
}

// The first draw of the game's generator taken with other bounds on the two sides, counted without the seeds and the other
// generators; -1: none. A draw whose bounds the caller applies itself ("n") fits any.
size_t FirstOtherUse(const std::vector<std::string>& p, const std::vector<std::string>& q) {
    struct Bounds { char kind; int lo, hi; };
    const auto game = [](const std::vector<std::string>& lines) {
        std::vector<Bounds> out;
        for (const std::string& line : lines) {
            char other = 0;
            unsigned value, state;
            Bounds b{};
            if (std::sscanf(line.c_str(), "%c %d %d %u %x %c", &b.kind, &b.lo, &b.hi, &value, &state, &other) == 6 && b.kind != 's' && other != 'o')
                out.push_back(b);
        }
        return out;
    };
    const std::vector<Bounds> u = game(p), v = game(q);
    for (size_t i = 0; i < std::min(u.size(), v.size()); ++i)
        if (u[i].kind == 'r' && v[i].kind == 'r' && (u[i].lo != v[i].lo || u[i].hi != v[i].hi)) return i;
    return size_t(-1);
}

// Every draw after the first checkpoint in one row: where a checkpoint falls between them does not matter. SoD_SP's seed of a battle
// is set twice in ours, with the same number: once.
std::vector<std::string> AllDraws(const Side& s) {
    std::vector<std::string> out;
    for (size_t i = 1; i < s.draws.size(); ++i)
        for (const std::string& line : s.draws[i])
            if (line[0] != 's' || out.empty() || DrawKey(out.back()) != DrawKey(line)) out.push_back(line);
    return out;
}
// The differences without effect that re/notes/paragon-replay.md explains: the countdown without a town that ours changes at the
// command's end.
bool KnownDifference(const std::string& line) {
    int player = 0, u = 0, v = 0, end = 0;
    return std::sscanf(line.c_str(), "player %d +17:%2x/%2x (1 bytes)%n", &player, &u, &v, &end) == 3 && size_t(end) == line.size();
}

int Compare(const Args& a) {
    Side x, y;
    const fs::path u = a.plain[1], v = a.plain[2];
    if (!Load(u, x) || !Load(v, y)) {
        std::printf("FAIL: a side's folder holds no run\n");
        return 2;
    }
    int bad = 0;
    std::vector<std::string> unexplained;
    size_t known = 0;
    {
        const std::vector<std::string> p = AllDraws(x), q = AllDraws(y);
        size_t k = 0;
        while (k < p.size() && k < q.size() && DrawKey(p[k]) == DrawKey(q[k])) ++k;
        const size_t other = FirstOtherUse(p, q);
        std::printf("draws after the start: %zu / %zu\n", p.size(), q.size());
        if (k < p.size() || k < q.size())
            unexplained.push_back("draw " + std::to_string(k) + ": " + (k < p.size() ? p[k] : "-") + " | " + (k < q.size() ? q[k] : "-"));
        else if (other != size_t(-1))
            unexplained.push_back("draw " + std::to_string(other) + " is for something else");
    }
    const size_t n = std::min(x.marks.size(), y.marks.size());
    // Two checkpoints in the other order (a window that one side opens before its battle and the other over it): told and matched.
    std::vector<size_t> file(y.marks.size());
    for (size_t i = 0; i < file.size(); ++i) file[i] = i;
    for (size_t i = 0; i + 1 < n; ++i)
        if (x.marks[i] != y.marks[i] && x.marks[i] == y.marks[i + 1] && x.marks[i + 1] == y.marks[i]) {
            std::printf("in another order: \"%s\", \"%s\"\n", x.marks[i].c_str(), y.marks[i].c_str());
            std::swap(y.marks[i], y.marks[i + 1]);
            std::swap(file[i], file[i + 1]);
            for (Side* side : {&x, &y}) {
                auto& draws = side->draws;
                draws[i].insert(draws[i].end(), draws[i + 1].begin(), draws[i + 1].end());
                draws[i + 1].clear();
            }
        }
    for (size_t i = 0; i < n; ++i) {
        const auto &p = x.draws[i], &q = y.draws[i];
        size_t k = 0;
        while (k < p.size() && k < q.size() && DrawKey(p[k]) == DrawKey(q[k])) ++k;
        // Both sides draw from one sequence, so the values stay equal for a while after a number is drawn for something else.
        const size_t other = FirstOtherUse(p, q);
        // Before the first checkpoint each side starts and loads with the seed its clock gave.
        const bool drawsSame = i == 0 || (k == p.size() && k == q.size() && other == size_t(-1));
        if (!drawsSame) {
            ++bad;
            std::printf("before \"%s\": draws %zu / %zu, the first that differs is #%zu\n", x.marks[i].c_str(), p.size(), q.size(), k);
            if (other != size_t(-1)) std::printf("    drawn for something else from game draw %zu on\n", other);
            for (size_t j = k > 2 ? k - 2 : 0; j < k + 4; ++j)
                std::printf("    %s | %s\n", j < p.size() ? p[j].c_str() : "-", j < q.size() ? q[j].c_str() : "-");
        }
        if (x.marks[i] != y.marks[i]) {
            ++bad;
            std::printf("checkpoint %zu: \"%s\" / \"%s\"\n", i, x.marks[i].c_str(), y.marks[i].c_str());
            unexplained.push_back("checkpoint \"" + x.marks[i] + "\" / \"" + y.marks[i] + "\"");
            break;
        }
        const std::vector<uint8_t> s = ReadAll(u / MarkFile(int(i))), t = ReadAll(v / MarkFile(int(file[i])));
        const bool battle = s.size() < 5 || std::memcmp(s.data(), "H3SVG", 5) != 0;  // not the saved game's bytes
        const std::vector<std::string> lines = s == t   ? std::vector<std::string>()
                                               : battle ? replay::BattleDifferences(s, t, a.most)
                                                        : replay::GameDifferences(s, t, a.most);
        if (!lines.empty()) ++bad;
        std::printf("%s \"%s\"%s\n", lines.empty() ? "same" : "DIFFERENT", x.marks[i].c_str(), drawsSame ? "" : " (draws differ)");
        for (const std::string& l : lines) std::printf("    %s\n", l.c_str());
        // The first checkpoint may stand before the recorded words are set.
        if (const size_t j = file[i]; i && i < x.settings.size() && j < y.settings.size() && x.settings[i] != y.settings[j]) {
            ++bad;
            std::printf("    settings: %s\n           / %s\n", x.settings[i].c_str(), y.settings[j].c_str());
            unexplained.push_back("at \"" + x.marks[i] + "\": the settings: " + x.settings[i] + " / " + y.settings[j]);
        }
        if (!battle)  // a battle's stacks: by the trace below, which knows what an earlier battle left in them
            for (const std::string& l : lines) {
                if (KnownDifference(l)) ++known;
                else unexplained.push_back("at \"" + x.marks[i] + "\": " + l);
            }
    }
    if (x.marks.size() != y.marks.size()) {
        ++bad;
        std::printf("checkpoints: %zu / %zu\n", x.marks.size(), y.marks.size());
        unexplained.push_back("checkpoints " + std::to_string(x.marks.size()) + " / " + std::to_string(y.marks.size()));
    }
    if (!n) return 2;
    replay::TraceCounts t;
    if (replay::CompareTraces((u / "trace.bin").string(), (v / "trace.bin").string(), a.most, t)) {
        bad += t.different != 0;
        known += t.known;
        if (t.different) unexplained.push_back("inside, the first of " + std::to_string(t.different) + ": " + t.first);
        std::printf("%s: inside: %zu battles, %zu actions, %zu blows, %zu draws in them; %zu steps of heroes, %zu visits, %zu levels; %zu places differ\n",
                    t.different ? "DIFFERENT" : "SAME", t.battles, t.actions, t.blows, t.battleDraws, t.steps, t.visits, t.levels, t.different);
        if (t.known) std::printf("    known: the countdown without a town changes at the command's end in ours: %zu times\n", t.known);
        if (!t.left.empty()) {
            std::string s;
            for (const std::string& f : t.left) s += (s.empty() ? "" : "; ") + f;
            std::printf("    left in the original by the battle before, not counted: %s\n", s.c_str());
        }
    }
    std::printf("VERDICT %s: %zu explained; %zu not%s\n", unexplained.empty() ? "AGREES" : "DIFFERS", known, unexplained.size(),
                unexplained.empty() ? "" : (": " + unexplained[0]).c_str());
    std::printf("%s: %zu checkpoints compared\n", bad ? "DIFFERENT" : "SAME", n);
    return bad ? 1 : 0;
}

// A saved game unpacked. The game writes a wrong check sum by design: what was read before that error counts.
std::vector<uint8_t> ReadSave(const std::string& path) {
    std::vector<uint8_t> out;
    h3::map::GzMapFile f;
    if (!f.Open(path)) return out;
    uint8_t buf[4096];
    for (int n; (n = f.Read(buf, int(sizeof buf))) > 0;) out.insert(out.end(), buf, buf + n);
    return out;
}

// The first night of two runs against the player's own next save; for information.
int Night(const Args& a) {
    Side x, y;
    const fs::path u = a.plain[1], v = a.plain[2];
    if (!Load(u, x) || !Load(v, y)) {
        std::printf("no comparison with the next save: a side's folder holds no run\n");
        return 2;
    }
    const auto humans = [](const Side& s) {
        std::vector<int> at;
        for (size_t i = 0; i < s.marks.size(); ++i)
            if (s.marks[i].rfind("turn ", 0) == 0 && s.marks[i].find(" human") != std::string::npos) at.push_back(int(i));
        return at;
    };
    const std::vector<int> p = humans(x), q = humans(y);
    if (p.size() < 2 || q.size() < 2) {
        std::printf("no comparison with the next save: no morning on one side\n");
        return 2;
    }
    std::string why;
    const auto lines = replay::NightAgainstSave(ReadAll(u / MarkFile(p[0])), ReadAll(u / MarkFile(p[1])), ReadAll(v / MarkFile(q[1])),
                                                ReadSave(a.plain[3]), a.most, &why);
    if (!why.empty()) std::printf("no comparison with the next save: %s\n", why.c_str());
    for (const std::string& l : lines) std::printf("%s\n", l.c_str());
    return why.empty() ? 0 : 2;
}

}  // namespace

// HD's text box turns a key into a letter by the thread's keyboard layout, and a recording holds keys only: the same layout
// whatever the machine's is, the one the cheat codes are typed in. This thread's only; one that is not installed is left out.
void UseLatinLayout() {
    constexpr WORD kUnitedStates = 0x409;
    HKL all[32];
    const int n = GetKeyboardLayoutList(int(std::size(all)), all);
    for (int k = 0; k < n; ++k)
        if (LOWORD(all[k]) == kUnitedStates) {
            ActivateKeyboardLayout(all[k], 0);
            return;
        }
    std::fprintf(stderr, "no Latin keyboard layout: typed letters follow the machine's\n");
}

int main(int argc, char** argv) {
    UseLatinLayout();
    const Args a = Parse(argc, argv);
    const std::string cmd = a.plain.empty() ? "" : a.plain[0];
    if (cmd == "run" && a.plain.size() == 4) {
        int code = 0;
        if (replay::RunInHiddenChild(code)) return code;
        return Run(a);
    }
    if (cmd == "repeat" && a.plain.size() == 5) {
        int code = 0;
        if (replay::RunInHiddenChild(code)) return code;
        return Run(a);
    }
    if (cmd == "state" && a.plain.size() == 3) {  // a saved game and a checkpoint's bytes
        const auto lines = replay::GameDifferences(ReadSave(a.plain[1]), ReadAll(a.plain[2]), a.most, true);  // the file names the human (recorder.cpp, Turn)
        for (const std::string& l : lines) std::printf("%s\n", l.c_str());
        return lines.empty() ? 0 : 1;
    }
    if (cmd == "night" && a.plain.size() == 4) return Night(a);
    if (cmd == "compare" && a.plain.size() == 3) return Compare(a);
    if (cmd == "tracetest" && a.plain.size() == 2) {
        size_t changed = 0;
        std::vector<std::string> unseen;
        if (!replay::TestTrace((fs::path(a.plain[1]) / "trace.bin").string(), changed, unseen)) return 2;
        for (const std::string& s : unseen) std::printf("not seen: %s\n", s.c_str());
        std::printf("%s: %zu values changed one by one, %zu not named\n", unseen.empty() && changed ? "OK" : "FAIL", changed, unseen.size());
        return unseen.empty() && changed ? 0 : 1;
    }
    if (cmd == "save" && a.plain.size() == 3) {
        const auto lines = replay::GameDifferences(ReadSave(a.plain[1]), ReadAll(fs::path(a.plain[2])), a.most, true);
        for (const std::string& l : lines) std::printf("    %s\n", l.c_str());
        std::printf("%s\n", lines.empty() ? "SAME" : "DIFFERENT");
        return lines.empty() ? 0 : 1;
    }
    if (cmd == "records" && a.plain.size() == 2) {
        for (const std::string& l : replay::EventRecordRuns(ReadAll(fs::path(a.plain[1])))) std::printf("%s\n", l.c_str());
        return 0;
    }
    std::printf("usage: h3_turnpass run original|ours <script> <out folder> | compare <original's> <ours> | save <saved game> <checkpoint> | records <checkpoint>\n");
    return 2;
}
