// What stands on a stop of the viewer is what is: the hero or town of the coming row is really selected and the recording knows nothing of it, a computer's
// flag shows his own banner and a full hourglass, and the green way ends at the thing the hero goes for.
//
//   h3_replay_stops_smoke <h3_game.exe> <recording.h3r> [<row>...]
//
// The whole list is walked once; every row whose way does not end at its target is printed. The rows where another hero or town comes than the one the
// recorded player has selected are then tried with the keys, the focus, the mouse and a click; those of the command line and some of the others.
// Exit 0 passed, 1 failed, 77 skipped (no game data). Idle priority, H3_AV_MUTE=1, ended by its own handle.
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "replay_picture.h"
#include "replay_rig.h"
#include "replay_walk.h"
#include "test.h"

namespace fs = std::filesystem;
using test::Lines;
using test::Picture;

namespace {

constexpr int kTile = 32, kMapEdge = 8;

// The words after "replay: way NAME" by their names.
struct Way {
    std::string name;
    std::map<std::string, std::string> words;
    std::string operator[](const char* w) const { return words.count(w) ? words.at(w) : ""; }
    int Number(const char* w) const { return std::atoi((*this)[w].c_str()); }
    bool HeroSelected() const { return (*this)["selected"] == (*this)["hero"] + "/-1"; }
};

std::vector<Way> WaysOf(const std::vector<std::string>& log) {
    std::vector<Way> all;
    for (const std::string& l : log) {
        constexpr const char* kWay = "replay: way ";
        const size_t at = l.find(kWay);
        if (at == std::string::npos) continue;
        std::istringstream in(l.substr(at + std::string(kWay).size()));
        Way w;
        in >> w.name;
        for (std::string key, value; in >> key >> value;) w.words[key] = value;
        all.push_back(w);
    }
    return all;
}

// What follows `words` in the log, each time.
std::vector<std::string> After(const std::vector<std::string>& log, const std::string& words) {
    std::vector<std::string> all;
    for (const std::string& l : log)
        if (const size_t at = l.find(words); at != std::string::npos) all.push_back(l.substr(at + words.size()));
    return all;
}

struct Part {
    int x = 0, y = 0, w = 0, h = 0;
};
// The share of the pixels of a part that differ plainly.
double Other(const Picture& a, const Picture& b, const Part& p) {
    constexpr int kPlain = 24;
    if (a.w != b.w || a.h != b.h || p.x < 0 || p.y < 0 || p.x + p.w > a.w || p.y + p.h > a.h) return 1;
    int other = 0;
    for (int y = p.y; y < p.y + p.h; ++y)
        for (int x = p.x; x < p.x + p.w; ++x) {
            const uint8_t *const i = &a.rows[size_t(y * a.pitch + x * 3)], *const k = &b.rows[size_t(y * b.pitch + x * 3)];
            other += std::abs(i[0] - k[0]) > kPlain || std::abs(i[1] - k[1]) > kPlain || std::abs(i[2] - k[2]) > kPlain;
        }
    return double(other) / (p.w * p.h);
}

// Whose banner it is, by the colour of its frame.
int BannerOf(const Picture& p, const Part& crest) {
    constexpr int kInFrame = 4, kFrom = 20, kTo = 50;
    constexpr int kFrames[8][3] = {{82, 0, 0}, {8, 32, 98}, {139, 105, 74}, {8, 56, 24}, {115, 60, 8}, {57, 28, 65}, {57, 105, 106}, {82, 48, 57}};
    int sum[3] = {};
    for (int y = kFrom; y < kTo; ++y)
        for (int c = 0; c < 3; ++c) sum[c] += p.rows[size_t((crest.y + y) * p.pitch + (crest.x + crest.w - kInFrame) * 3 + 2 - c)];
    int best = -1, least = 1 << 30;
    for (int i = 0; i < 8; ++i) {
        int apart = 0;
        for (int c = 0; c < 3; ++c) apart += std::abs(sum[c] / (kTo - kFrom) - kFrames[i][c]);
        if (apart < least) least = apart, best = i;
    }
    return best;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return std::printf("usage: h3_replay_stops_smoke <h3_game.exe> <recording.h3r> [<row>...]\n"), 1;
    const char* const exe = std::getenv("H3_GOG_EXE");
    const std::string original = test::OriginalDir();
    if (original.empty() || !exe || !fs::exists(exe)) return std::printf("SKIP: no game data (H3_ORIGINAL_DIR, H3_GOG_EXE)\n"), 77;
    SetEnvironmentVariableA("H3_AV_MUTE", "1");
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / test::TempName("h3_replay_stops_smoke");
    fs::create_directories(root, ec);
    const auto quote = [](const std::string& s) { return "\"" + s + "\""; };
    int failures = 0;
    const auto check = [&](bool ok, const std::string& what) {
        std::printf("  %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
        std::fflush(stdout);
        failures += !ok;
    };
    const auto run = [&](const std::string& commands, const std::string& name) {
        constexpr DWORD kLimit = 1500000;  // ms
        std::ofstream(root / (name + ".txt")) << "index\n" << commands << "quit\n";
        test::Process viewer;
        const bool ended = viewer.Start(quote(fs::absolute(argv[1]).string()) + " --game " + quote(original) + " --exe " + quote(exe) + " --user " + quote(root.string()) +
                                        " --hidden --nosound --color-depth 32 --resolution 1366x768 --time-limit " + std::to_string(kLimit) + " --log " + quote((root / (name + ".log")).string()) + " --replay " +
                                        quote(argv[2]) + " --replay-commands " + quote((root / (name + ".txt")).string())) &&
                           viewer.Ended(kLimit);
        const std::vector<std::string> log = Lines(root / (name + ".log"));
        check(ended && std::none_of(log.begin(), log.end(), [](const std::string& l) { return l.find("crash") == 0; }), name + ": runs to its end");
        return log;
    };
    const auto file = [&](const std::string& name) { return (root / name).string(); };

    // The whole list: every way to its target, every hero selected.
    const std::vector<std::string> list = run("jump 1\nwait 500\nentries " + file("entries") + "\npresented " + file("size") + "\nwalk-all next\n", "list");
    const std::vector<Way> rows = WaysOf(list);
    int ways = 0, short_ = 0, unselected = 0;
    std::vector<Way> others;
    int middles = 0;
    for (const Way& w : rows) {
        constexpr int kBattle = 3, kExchange = 8;  // Entry::Kind
        const int thing = w.Number("thing");
        const bool unknown = w["target"] == "none";
        ways += !unknown;
        if (unknown ? (thing == kBattle || (thing == kExchange && w["town"] == "-1")) : w["shown"] != w["target"] && w["at"] != w["target"])
            ++short_, std::printf("    row %s: the way ends at %s, its target is %s\n", w["row"].c_str(), w["shown"].c_str(), w["target"].c_str());
        if (w["recorded"] == "none") continue;
        const bool own = thing >= 0 && !w.HeroSelected() && w["town"] == "-1";
        if (own) ++unselected, std::printf("    row %s: hero %s comes, selected is %s\n", w["row"].c_str(), w["hero"].c_str(), w["selected"].c_str());
        if (w["selected"] == w["recorded"]) continue;
        others.push_back(w);
        if (w["middle"] != "none" && w["middle"] != w["hero"]) ++middles, std::printf("    row %s: hero %s comes, in the middle stands %s\n", w["row"].c_str(), w["hero"].c_str(), w["middle"].c_str());
    }
    check(rows.size() > 1 && ways && !short_, "ways that do not end at their target: " + std::to_string(short_) + " of " + std::to_string(ways));
    check(!unselected, "rows whose hero is not the selected one: " + std::to_string(unselected) + " of " + std::to_string(rows.size()));

    check(!middles, "stops with another hero than the one selected there in the middle: " + std::to_string(middles) + " of " + std::to_string(others.size()));

    // Inside a window, where an exchange and a hero put in order stop: the recording's own hero is the row's, and the map under it shows him.
    int apart = 0;
    const std::vector<std::string> windows = After(list, "replay: window shown row ");
    for (const std::string& l : windows) {
        int row = 0, kind = 0, what = 0, step = 0, hero = -1, foe = -1, selected = -1, inView = 0;
        const bool read = std::sscanf(l.c_str(), "%d kind %d what %d step %d hero %d foe %d selected %d inview %d", &row, &kind, &what, &step, &hero, &foe, &selected, &inView) == 8;
        if (!read || selected != hero || !inView) ++apart, std::printf("    row %s\n", l.c_str());
    }
    check(!windows.empty() && !apart, "stops in a window with another hero selected or out of the view: " + std::to_string(apart) + " of " + std::to_string(windows.size()));

    // The list is walked to its last row.
    const std::vector<std::string> walks = After(list, "replay: walk next from ");
    const std::vector<std::string> came = After(list, "replay: walked to ");
    int number = 0, of = -1;
    if (const size_t at = came.empty() ? std::string::npos : came.back().find(" number "); at != std::string::npos) std::sscanf(came.back().c_str() + at, " number %d of %d", &number, &of);
    check(walks.size() > 1 && number == of, "rows walked: " + std::to_string(walks.size()) + ", the last one " + std::to_string(number) + " of " + std::to_string(of));

    int width = 0, height = 0;
    for (const std::string& l : After(list, " game ")) std::sscanf(l.c_str(), "%dx%d", &width, &height);
    check(width > 0, "the game's picture is " + std::to_string(width) + "x" + std::to_string(height));

    // Those where another comes than the recorded player has selected: the asked ones, a few with a way, a town.
    constexpr size_t kPlaces = 5;
    std::vector<Way> places;
    const auto take = [&](const Way& w) {
        if (std::none_of(places.begin(), places.end(), [&](const Way& p) { return p["row"] == w["row"]; })) places.push_back(w);
    };
    for (int i = 3; i < argc; ++i)
        for (const Way& w : rows)
            if (w["row"] == argv[i]) take(w);
    for (const Way& w : others)
        if (places.size() < kPlaces && w["two"] != "none") take(w);
    for (const Way& w : others)
        if (w["selected"].rfind("-1/", 0) == 0) {
            take(w);
            break;
        }
    std::map<std::string, std::string> next;
    for (const std::string& l : After(list, "replay: walk next from ")) {
        int from = 0, to = 0;
        if (std::sscanf(l.c_str(), "%d to %d", &from, &to) == 2) next[std::to_string(from)] = std::to_string(to);
    }
    std::erase_if(places, [&](const Way& w) { return !next.count(w["row"]); });
    check(!places.empty(), "rows where another comes than the one selected: " + std::to_string(others.size()) + ", tried: " + std::to_string(places.size()));
    std::string commands;
    for (const Way& w : places) commands += "walk row " + w["row"] + "\nwait 800\nview " + w["row"] + "\n";
    std::map<std::string, std::array<int, 2>> pixel;  // of the cell two steps from him, by the row
    for (const std::string& l : After(run(commands, "views"), "replay: view ")) {
        int row = 0, x = 0, y = 0, z = 0, cx = 0, cy = 0;
        if (std::sscanf(l.c_str(), "%d %d %d %d", &row, &x, &y, &z) != 4) continue;
        for (const Way& w : places)
            if (w.Number("row") == row && std::sscanf(w["two"].c_str(), "%d,%d", &cx, &cy) == 2) {
                constexpr int kPlayerW = 330, kPlayerH = 100;  // the viewer's own controls over the map
                const int px = (cx - x) * kTile + kTile / 2 + kMapEdge, py = (cy - y) * kTile + kTile / 2 + kMapEdge;
                if (px > kPlayerW || py > kPlayerH) pixel[w["row"]] = {px, py};
            }
    }
    commands.clear();
    for (const Way& w : places) {
        const std::string row = w["row"], stand = "walk row " + row + "\nwait 800\n", on = "walk next\nsay ";
        const std::string at = pixel.count(row) ? std::to_string(pixel[row][0]) + " " + std::to_string(pixel[row][1]) : "";
        commands += "walk row " + next[row] + "\nsay clean\n";
        commands += stand + "way stood\nshot " + file(row + "_stood.bmp") + "\nkey 16\nkey 17\nkey 0x5b\nfocus 0\nwait 200\nfocus 1\nwait 300\nway keys\nshot " + file(row + "_keys.bmp") + "\n" + on + "keys\n";
        commands += stand + (at.empty() ? "" : "mouse " + at + "\n") + "wait 300\nview over\n" + on + "over\n";
        commands += stand + (at.empty() ? "" : "click " + at + "\n") + "wait 500\nway clicked\n" + on + "clicked\n";
        commands += stand + "key 72\nwait 500\nway own\nwait 500\nway still\n" + on + "own\n";
    }
    // Last: the window's edges do not bring the picture's size back to a pixel.
    for (const Way& w : places)
        commands += "walk row " + w["row"] + "\nwait 800\nwindow size 1500 820\nwait 1200\nway sized\nwindow size 1366 768\nwait 1200\nwalk next\nsay sized\n";
    const std::vector<std::string> tried = run(commands, "tried");
    std::map<std::string, std::vector<Way>> told;
    for (const Way& w : WaysOf(tried)) told[w.name].push_back(w);
    const std::vector<std::string> over = After(tried, "replay: view over ");
    for (size_t i = 0; i < places.size(); ++i) {
        const std::string row = places[i]["row"], name = "row " + row + ": ";
        const auto has = [&](const char* what) { return told[what].size() == places.size(); };
        if (!has("stood") || !has("keys") || !has("clicked") || !has("sized") || !has("own") || !has("still") || over.size() != places.size()) {
            check(false, "everything asked was told");
            break;
        }
        const std::string is = places[i]["selected"];
        check(told["stood"][i]["selected"] == is && is != told["stood"][i]["recorded"], name + "selected " + is + ", recorded " + told["stood"][i]["recorded"]);
        check(told["keys"][i]["selected"] == is && told["keys"][i]["shown"] == told["stood"][i]["shown"], name + "Shift, Ctrl, Win and the focus change nothing");
        const Picture a = test::ReadBmp(root / (row + "_stood.bmp")), b = test::ReadBmp(root / (row + "_keys.bmp"));
        constexpr int kPanel = 199, kBelow = 40;
        const double panel = Other(a, b, {width - kPanel, 0, kPanel, height}), map = Other(a, b, {0, 0, width - kPanel, height - kBelow});
        constexpr double kAnimated = 0.05;
        check(panel == 0 && map < kAnimated, name + "nor the picture: beside the map " + std::to_string(panel) + ", the map with its animations " + std::to_string(map));
        if (pixel.count(row)) {
            int x = 0, y = 0, z = 0, set = -1, frame = -1;
            std::sscanf(over[i].c_str(), "%d %d %d pointer %d:%d", &x, &y, &z, &set, &frame);
            constexpr int kWalk = 4, kNextDay = 10;  // advmappr.def: a walk's, a swim's, a visit's of today
            check(set == 1 && frame >= kWalk && frame < kNextDay, name + "the pointer over his second step is of today: " + std::to_string(set) + ":" + std::to_string(frame));
            check(told["clicked"][i]["dest"] == places[i]["two"] && told["clicked"][i]["selected"] == is, name + "a click lays his way: " + told["clicked"][i]["dest"] + ", " + places[i]["two"]);
        }
        check(told["sized"][i]["selected"] == is, name + "another size of the window: selected " + told["sized"][i]["selected"]);
        check(told["own"][i]["selected"] == told["still"][i]["selected"], name + "the viewer's own choice holds: " + told["own"][i]["selected"]);
        std::string clean, wrong;
        for (const char* how : {"clean", "keys", "over", "clicked", "sized", "own"}) {
            const std::vector<std::string> said = After(tried, std::string("replay: ") + how + " step ");
            // The step, the state, the generator; not whether it stands between two looks at the input.
            const auto part = [&](const char* from) {
                const size_t at = i < said.size() ? said[i].find(from) : std::string::npos;
                return at == std::string::npos ? std::string("nothing") : said[i].substr(at, said[i].find(" went") - at);
            };
            const std::string now = i < said.size() ? said[i].substr(0, said[i].find(' ')) + part(" state ") : "nothing";
            if (clean.empty()) clean = now;
            if (now != clean) wrong += std::string(" ") + how + " (" + now + ")";
        }
        check(wrong.empty() && clean.find("trouble 0") != std::string::npos, name + "the recording goes on as ever: " + clean + (wrong.empty() ? "" : " but" + wrong));
    }

    // Played from such a stop: nobody else is seen selected, and the view goes to him at once.
    for (const Way& w : places) {
        const std::string row = w["row"], pictures = file(row + "_play");
        const std::vector<std::string> log = run("walk row " + row + "\nwait 800\nwatch " + pictures + "\nalong\nwait 1500\nwatch\npause\n", "play_" + row);
        std::vector<std::string> selected;
        int views = 0;
        std::vector<test::ShownPicture> seen;
        for (const std::string& l : Lines(pictures)) seen.push_back(test::PictureOf(l));
        constexpr uint32_t kFirst = 700;  // ms: then his walk may be on
        for (size_t i = 0; i < seen.size() && seen[i].at - seen[0].at < kFirst; ++i) {
            if (selected.empty() || selected.back() != std::to_string(seen[i].selected)) selected.push_back(std::to_string(seen[i].selected));
            views += i && !seen[i].SameView(seen[i - 1]);
        }
        const bool his = selected.size() == 1 && selected[0] + "/-1" == w["selected"];
        check(!seen.empty() && his && views <= 1, "row " + row + ": played from there, " + std::to_string(selected.size()) + " selected in turn, " + std::to_string(views) + " changes of the view");
    }

    // "Play on from here" begins with him.
    if (!places.empty()) {
        const std::vector<Way> on = WaysOf(run("walk row " + places[0]["row"] + "\nwait 800\nplayon\nwait 1500\n", "playon"));
        check(!on.empty() && on.back().name == "played" && on.back()["selected"] == places[0]["selected"], "played on with " + (on.empty() ? "nobody" : on.back()["selected"]));
    }

    // The computers' flags: by a click, by the arrow from the row before.
    std::map<std::string, std::string> before;
    for (const auto& [from, to] : next) before[to] = from;
    std::vector<std::pair<std::string, int>> flags;
    std::set<std::string> own;  // rows of the player's own turn
    for (const std::string& l : Lines(root / "entries")) {
        int row = 0, kind = 0, day = 0, battle = 0, player = -1, round = 0, part = 0, step = 0, turn = 0;
        constexpr int kTurn = 2;
        if (std::sscanf(l.c_str(), "%d %d %d %d %d %d %d %d %d", &row, &kind, &day, &battle, &player, &round, &part, &step, &turn) != 9) continue;
        if (kind == kTurn && player >= 0 && turn > 0) flags.push_back({std::to_string(row), player});
        if (player < 0 && !turn) own.insert(std::to_string(row));
    }
    int arrows = 0;
    commands.clear();
    std::vector<std::string> back;
    for (const auto& [row, player] : flags) {
        commands += "entry " + row + "\nwait 400\nshot " + file(row + "_click.bmp") + "\n";
        if (!before.count(row)) continue;  // several flags are one row: the arrow comes to its first
        ++arrows, commands += "walk row " + before[row] + "\nwait 300\nwalk next\nwait 400\nshot " + file(row + "_arrow.bmp") + "\n";
        if (next.count(row) && own.count(next[row]))
            back.push_back(next[row]), commands += "walk next\nwait 400\nshot " + file(next[row] + "_back.bmp") + "\n";
    }
    run(commands, "flags");
    constexpr int kFromRight = 166, kFromBelow = 254, kGlassAfter = 78, kW = 58, kH = 64;
    const Part crest{width - kFromRight, height - kFromBelow, kW, kH}, glass{crest.x + kGlassAfter, crest.y, kW, kH};
    Picture full;
    int wrong = 0;
    for (const auto& [row, player] : flags)
        for (const char* how : {"_click.bmp", "_arrow.bmp"}) {
            if (how[1] == 'a' && !before.count(row)) continue;
            const Picture p = test::ReadBmp(root / (row + how));
            if (!p.w) {
                ++wrong, std::printf("    %s%s: no picture\n", row.c_str(), how);
                continue;
            }
            if (!full.w) full = p;
            const int banner = BannerOf(p, crest);
            const double sand = Other(p, full, glass);
            if (banner != player || sand > 0) ++wrong, std::printf("    %s%s: the banner of %d, the player is %d; the hourglass differs by %.3f\n", row.c_str(), how, banner, player, sand);
        }
    // Full: the sand is in its upper half.
    double up = 0, down = 0;
    for (int y = 0; full.w && y < kH; ++y)
        for (int x = 0; x < kW; ++x) {
            constexpr int kWhite = 200;
            const uint8_t* const c = &full.rows[size_t((glass.y + y) * full.pitch + (glass.x + x) * 3)];
            (y < kH / 2 ? up : down) += c[0] > kWhite && c[1] > kWhite && c[2] > kWhite;
        }
    check(!flags.empty() && !wrong, "flags with another's banner or a hourglass that is not full: " + std::to_string(wrong) + " of " + std::to_string(flags.size()) + " by a click, " + std::to_string(arrows) + " by the arrow");
    check(up > down, "the hourglass is full: white above " + std::to_string(int(up)) + ", below " + std::to_string(int(down)));
    int left = 0;
    constexpr double kSame = 0.3;
    for (const std::string& row : back)
        if (const Picture p = test::ReadBmp(root / (row + "_back.bmp")); !p.w || Other(p, full, glass) < kSame) ++left, std::printf("    row %s: a computer's banner\n", row.c_str());
    check(!left, "the player's own rows after them still with a banner: " + std::to_string(left) + " of " + std::to_string(back.size()));

    if (failures) std::printf("kept: %s\n", root.string().c_str());
    else fs::remove_all(root, ec);
    std::printf("%s\n", failures ? "FAILED" : "PASSED");
    return failures ? 1 : 0;
}
