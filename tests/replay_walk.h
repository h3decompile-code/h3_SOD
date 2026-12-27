#pragma once
// The viewer's list of a recording walked row by row, on by "next" to its end and back by "previous", every day by the day's arrows, into every battle by all
// three ways, and the marked row clicked again and again. Every press must lead to exactly that row, and what the player sees on the way must be one change of
// the picture: the pictures shown are told in a line each (src/app/replay/walker.cpp).
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "replay_rig.h"

namespace test {

struct ShownPicture {
    uint32_t at = 0;
    int x = 0, y = 0, z = 0, way = 0, black = 0, selected = -1;
    std::string side;  // the lists and the small map
    std::string pointer;
    bool SameView(const ShownPicture& o) const { return x == o.x && y == o.y && z == o.z; }
};
struct Walked {
    std::string how;
    int from = -1, to = -1, battle = -1;
    uint32_t at = 0;
    int came = -1, inBattle = 0, step = -1;
    int day = 0, number = 0, of = 0, top = 0;  // the counter of the list, its first row that is seen
    std::string list;    // where the list stands
    bool onMap = false, fromMap = false;  // the game waits on the map; so it did before the press
    bool moved = false;  // the play went anywhere
    std::vector<ShownPicture> seen;  // the last one before it, then those until the next
};

// A line of the command "watch".
inline ShownPicture PictureOf(const std::string& line) {
    ShownPicture p;
    std::istringstream words(line);
    words >> p.at;
    for (std::string word; words >> word;) {
        if (word == "view") words >> p.x >> p.y >> p.z;
        if (word == "way") words >> p.way;
        if (word == "black") words >> p.black;
        if (word == "selected") words >> p.selected;
        if (word == "side") words >> p.side;
        if (word == "sum") words >> word, std::getline(words >> std::ws, p.pointer);
    }
    return p;
}

// `log`: the viewer's; `pictures`: of its command "watch".
inline std::vector<Walked> ReadWalk(const std::filesystem::path& log, const std::filesystem::path& pictures) {
    std::vector<Walked> all;
    std::ifstream in(log);
    for (std::string line; std::getline(in, line);) {
        const size_t walk = line.find("replay: walk "), walked = line.find("replay: walked to ");
        if (walk != std::string::npos) {
            Walked w;
            const std::string words = line.substr(walk + 13);
            const size_t from = words.find(" from ");
            if (from == std::string::npos) continue;
            w.how = words.substr(0, from);
            int step = 0;
            std::sscanf(words.c_str() + from, " from %d to %d battle %d step %d at %u", &w.from, &w.to, &w.battle, &step, &w.at);
            w.fromMap = !all.empty() && all.back().onMap;
            all.push_back(w);
        } else if (walked != std::string::npos && !all.empty()) {
            std::sscanf(line.c_str() + walked, "replay: walked to %d battle %d step %d day %d number %d of %d top %d", &all.back().came, &all.back().inBattle, &all.back().step, &all.back().day,
                        &all.back().number, &all.back().of, &all.back().top);
            if (const size_t at = line.find(" list "); at != std::string::npos) all.back().list = line.substr(at + 6);
            all.back().onMap = line.find(" place M") != std::string::npos;
        } else if (line.find("replay: goes from step") != std::string::npos && !all.empty() && all.back().step < 0) {
            all.back().moved = true;
        }
    }
    std::vector<ShownPicture> shown;
    std::ifstream f(pictures);
    for (std::string line; std::getline(f, line);) {
        shown.push_back(PictureOf(line));
    }
    for (size_t i = 0; i < all.size(); ++i)
        for (size_t k = 0; k < shown.size(); ++k) {
            const bool before = shown[k].at < all[i].at && (k + 1 == shown.size() || shown[k + 1].at >= all[i].at);
            if (before || (shown[k].at >= all[i].at && (i + 1 == all.size() || shown[k].at < all[i + 1].at))) all[i].seen.push_back(shown[k]);
        }
    return all;
}

// What is wrong with one press; empty: nothing.
inline std::string WalkFault(const Walked& w, bool hurried) {
    if (w.step < 0) return "";  // nobody asked what came of it
    constexpr int kBlack = 60;  // percent: more than any place's own shroud here
    const auto number = [](size_t n) { return std::to_string(n); };
    if (w.how == "next" || w.how == "back") {
        if (w.came != w.to && !hurried) return "came to row " + std::to_string(w.came);
    } else if (w.how == "click") {
        if (w.came != w.from || w.moved) return "the marked row clicked: the play went somewhere";
    } else if (w.how.rfind("day ", 0) == 0 || w.how.rfind("date ", 0) == 0 || w.how == "bar" || w.how == "start" || w.how == "key") {
        // Wherever a day is chosen its first row is marked: what it began with is still to come.
        if (w.inBattle) return "";  // its list has no days
        if (w.number != 1 || w.top) return "day " + std::to_string(w.day) + " at row " + std::to_string(w.number) + " of " + std::to_string(w.of) + ", the list from " + std::to_string(w.top);
        if (w.how.rfind("date ", 0) == 0 && std::to_string(w.day) != w.how.substr(5)) return "another day: " + std::to_string(w.day);
    } else if (w.how.rfind("in", 0) == 0) {
        if (!w.inBattle) return "not in the battle";
    }
    size_t views = 0, pointers = 0;
    std::string pointer;  // drawn; on the way Windows shows the hand's own in its place
    int ways = 0;  // 1: seen, 2: gone after it, 3: and back
    for (size_t i = 0; i < w.seen.size(); ++i) {
        const ShownPicture& p = w.seen[i];
        if (i) views += !p.SameView(w.seen[i - 1]);
        if (p.pointer != "windows") pointers += !pointer.empty() && p.pointer != pointer, pointer = p.pointer;
        if (i && p.black > kBlack && w.seen.front().black <= kBlack) return "a black picture";
        if (p.way > 1 ? ways == 0 || ways == 2 : ways == 1) ++ways;
    }
    if (!hurried) {
        size_t sides = 0;
        for (size_t i = 1; i < w.seen.size(); ++i) {
            sides += w.seen[i].side != w.seen[i - 1].side;
            if (w.seen[i].selected != w.seen.front().selected && w.seen[i].selected != w.seen.back().selected) return "hero " + number(size_t(w.seen[i].selected)) + " selected on the way";
        }
        // A window at either end lies over them where the screen is small, and opens in more pictures than one.
        if (sides > 1 && w.onMap && w.fromMap && (w.how == "next" || w.how == "back")) return "the lists and the panels changed " + number(sides) + " times";
    }
    if (views > 1) return "the view changed " + number(views) + " times";
    if (ways > 2) return "the way was away and came back";
    if (pointers > 1) return "the pointer jumped " + number(pointers) + " times";
    return "";
}

// Many quick presses at the list on a pause leave the pause, and it stands at the row pressed last; while it is played it goes on. `there`: the rows of a walk.
inline void QuickPresses(const std::filesystem::path& root, const std::function<bool(const std::string& commands, const char* log)>& run, const std::function<void(bool, const std::string&)>& check,
                         const std::vector<Walked>& there) {
    struct Press {
        int row = -1;     // to be marked at the end; -1: any
        bool enters = false;  // or into that row's battle
        bool goes = false;
        std::string what;
    };
    std::vector<Press> all;
    std::string commands = "index\nspeed 16\njump 1\nwait 500\n";
    const auto quick = [&](int ms, const std::vector<std::string>& spots, Press p) {
        p.what = "quick " + std::to_string(ms);
        for (const std::string& s : spots) p.what += " " + s;
        commands += p.what + "\n";
        all.push_back(p);
    };
    std::vector<Walked> rows;
    for (const Walked& w : there)
        if (w.how == "next") rows.push_back(w);
    constexpr size_t kPlaces = 24, kFew = 10, kAhead = 3, kLong = 200;
    const size_t every = std::max<size_t>(1, rows.size() / (rows.size() > kLong ? kPlaces : kFew));
    for (size_t i = 0; i + kAhead < rows.size(); i += every) {
        // The nearest battle after every other place: its row is the one that is entered by a double click.
        size_t at = i;
        if ((i / every) % 2)
            while (at + kAhead + 1 < rows.size() && rows[at].battle < 0) ++at;
        const std::string row = "r" + std::to_string(rows[at].from), next = "r" + std::to_string(rows[at + 1].from), distant = "r" + std::to_string(rows[(at + rows.size() / 2) % rows.size()].from);
        const bool fight = rows[at].battle >= 0;
        for (const int ms : {20, 80, 200, 400}) {
            commands += "walk row " + std::to_string(rows[at + 2].from) + "\nwait 200\n";
            quick(ms, {row, row}, {rows[at].from, fight, false, ""});
            quick(ms, {next, row, next, row, next}, {rows[at + 1].from, false, false, ""});
            quick(ms, {distant, next}, {rows[at + 1].from, false, false, ""});
            quick(ms, {next, distant, row}, {rows[at].from, false, false, ""});
        }
        quick(100, {"b10", "b90", "b50", "b50", "b20"}, {});
        commands += "walk row " + std::to_string(rows[at + 1].from) + "\nwait 200\n";
        if (fight) {
            commands += "walk row " + std::to_string(rows[at].from) + "\nwait 300\nwalk in 0\nwait 200\n";
            quick(20, {"b10", "b90", "b50", "b50", "b20"}, {});
            quick(80, {"k39", "k39", "k37", "k39", "k37"}, {});
            quick(80, {distant, next}, {rows[at + 1].from, false, false, ""});
        }
        commands += "start\n";
        quick(80, {row, row}, {-1, false, true, ""});
    }
    check(run(commands + "quit\n", "quick.log"), "quick presses: ended");
    std::ifstream f(root / "quick.log");
    std::vector<std::pair<bool, Walked>> came;  // goes on
    int total = -1;
    for (std::string line; std::getline(f, line);) {
        if (const size_t at = line.find("replay: quick quick "); at != std::string::npos) came.push_back({line.find(": goes") != std::string::npos, {}});
        if (const size_t at = line.find("replay: stands before step "); at != std::string::npos) std::sscanf(line.c_str() + at, "replay: stands before step %*d of %d", &total);
        const size_t to = line.find("replay: walked to ");
        if (to == std::string::npos || came.empty() || came.back().second.came >= 0) continue;
        std::istringstream in(line.substr(to + std::strlen("replay: walked to ")));
        std::string word;
        int inBattle = 0;
        in >> came.back().second.came >> word >> inBattle, came.back().second.inBattle = inBattle != 0;
        in >> word >> came.back().second.step;
    }
    size_t wrong = 0;
    for (size_t i = 0; i < all.size() && i < came.size(); ++i) {
        const auto& [goes, at] = came[i];
        const bool there = all[i].row < 0 || (at.came == all[i].row && !at.inBattle) || (all[i].enters && at.inBattle);
        if ((goes == all[i].goes || (all[i].goes && at.step == total)) && there) continue;  // played to the recording's end
        if (++wrong <= 30) std::printf("    %s: %s at row %d%s, meant %d\n", all[i].what.c_str(), goes ? "goes on" : "stands", at.came, at.inBattle ? " in a battle" : "", all[i].row);
    }
    check(came.size() == all.size() && !wrong, "quick presses: " + std::to_string(came.size()) + " of " + std::to_string(all.size()) + ", wrong: " + std::to_string(wrong));
}

// Every round of every battle by its head, by the round's arrows and by the bar, on and back, the list folded too: the game stands at the round's first
// moment, and the head is what is marked.
inline void Rounds(const std::filesystem::path& root, const std::function<bool(const std::string& commands, const char* log)>& run, const std::function<void(bool, const std::string&)>& check) {
    const std::filesystem::path list = root / "entries.txt";
    check(run("index\njump 1\nwait 500\nentries " + list.string() + "\nquit\n", "entries.log"), "rounds: the list");
    struct Head {
        int entry = -1, battle = -1, round = -1;
        // Before the first placing of a game the game itself explains it: its window is open, the battle not begun.
        bool placed = false;  // the battle has a placing: the game counts it as the first round
        std::string how;
    };
    std::vector<Head> heads;
    std::ifstream f(list);
    for (std::string line; std::getline(f, line);) {
        constexpr int kRound = 4;  // Entry::kRound
        int kind = 0, day = 0, player = 0;
        Head h;
        std::istringstream(line) >> h.entry >> kind >> day >> h.battle >> player >> h.round;
        if (kind != kRound || h.battle < 0) continue;
        h.placed = h.round < 0 || (!heads.empty() && heads.back().battle == h.battle && heads.back().placed);
        heads.push_back(h);
    }
    std::string commands = "index\njump 1\nwait 500\n";
    std::vector<Head> all;
    const auto go = [&](Head h, const std::string& how) {
        commands += "walk " + how + "\nwait 60\nwalked\nfight round\n";
        h.how = how;
        all.push_back(h);
    };
    const auto first = [&](size_t i) { return !i || heads[i - 1].battle != heads[i].battle; };
    for (const char* folded : {"0", "1"}) {
        commands += std::string("compact ") + folded + "\n";
        for (const Head& h : heads) go(h, "row " + std::to_string(h.entry));
        for (size_t i = heads.size(); i--;) go(heads[i], "row " + std::to_string(heads[i].entry));
    }
    commands += "compact 0\n";
    for (size_t i = 0; i < heads.size(); ++i) go(heads[i], first(i) ? "row " + std::to_string(heads[i].entry) : "round 1");
    for (size_t i = heads.size(); i--;) go(heads[i], i + 1 == heads.size() || first(i + 1) ? "row " + std::to_string(heads[i].entry) : "round -1");
    for (size_t i = 0; i < heads.size(); ++i) go(heads[i], (first(i) ? "row " : "part ") + std::to_string(heads[i].entry));
    check(run(commands + "quit\n", "rounds.log"), "rounds: ended");
    std::ifstream log(root / "rounds.log");
    size_t at = 0, wrong = 0;
    int row = -1, inBattle = 0;
    std::set<int> bad;
    std::map<int, std::set<std::string>> places;  // by the battle, and by the list folded or not
    for (std::string line; std::getline(log, line);) {
        if (const size_t to = line.find("replay: walked to "); to != std::string::npos) {
            std::sscanf(line.c_str() + to, "replay: walked to %d battle %d", &row, &inBattle);
            if (const size_t place = line.find(" list "); place != std::string::npos && at < all.size() && line.find(" list 0 0 0 0") == std::string::npos) places[(at < 2 * heads.size() || at >= 4 * heads.size() ? 0 : 1) + 2 * all[at].battle].insert(line.substr(place));
        }
        if (line.find("replay: round at ") == std::string::npos || at >= all.size()) continue;
        const Head& h = all[at++];
        int round = -1, placing = -1, begun = -1;
        if (const size_t to = line.find(" round ", line.find("replay: round at ") + 16); to != std::string::npos) std::sscanf(line.c_str() + to, " round %d placing %d begun %d", &round, &placing, &begun);
        if (h.round < 0 ? (placing == 1 || placing == -1) && row == h.entry : !placing && round - h.placed == h.round && !begun && row == h.entry) continue;
        bad.insert(h.entry);
        if (++wrong <= 30) std::printf("    %s (round %d of battle %d): row %d, the game's round %d, placing %d, begun %d\n", h.how.c_str(), h.round, h.battle, row, round - h.placed, placing, begun);
    }
    check(places.empty() == heads.empty() && std::all_of(places.begin(), places.end(), [](const auto& p) { return p.second.size() == 1; }), "rounds: a battle's list stands still");
    check(at == all.size() && !wrong, "rounds: " + std::to_string(heads.size()) + ", presses " + std::to_string(at) + ", wrong: " + std::to_string(wrong) + ", of so many rounds: " + std::to_string(bad.size()));
}

// `run`: the viewer run with these commands, its log so named; false: it did not end by itself. `check`: a line of the result.
inline void WalkList(const std::filesystem::path& root, const std::function<bool(const std::string& commands, const char* log)>& run, const std::function<void(bool, const std::string&)>& check, const std::string& part = "") {
    const auto walk = [&](const char* name, const std::string& commands) {
        const std::filesystem::path pictures = root / (std::string(name) + ".pictures");
        const bool ended = run("index\njump 1\nwait 500\nwatch " + pictures.string() + "\n" + commands + "quit\n", (std::string(name) + ".log").c_str());
        const std::vector<Walked> all = ReadWalk(root / (std::string(name) + ".log"), pictures);
        check(ended && !all.empty(), std::string(name) + ": " + std::to_string(all.size()) + " presses");
        size_t wrong = 0;
        for (const Walked& w : all)
            if (const std::string fault = WalkFault(w, std::string(name) == "walk_fast"); !fault.empty() && ++wrong)
                std::printf("    %s from row %d to %d (step %d): %s\n", w.how.c_str(), w.from, w.to, w.step, fault.c_str());
        std::map<std::string, std::set<std::string>> places;  // by the list: a day's, a battle's
        for (const Walked& w : all)
            if (w.step >= 0 && w.list != "0 0 0 0") places[std::to_string(w.inBattle) + " " + std::to_string(w.day) + (w.inBattle ? " " + std::to_string(w.of) : "")].insert(w.list);
        check(std::all_of(places.begin(), places.end(), [](const auto& p) { return p.second.size() == 1; }), std::string(name) + ": the list stands still");
        check(!wrong, std::string(name) + ": each one row and one change of the picture, wrong: " + std::to_string(wrong));
        return all;
    };
    if (part.empty() || part == "rounds") Rounds(root, run, check);  // "rounds", "quick" and "rest" side by side are the whole
    if (part == "rounds") return;
    const std::vector<Walked> there = walk("walk_rows", "walk back\nwait 300\nwalked\nwalk-all next\nwalk-all back\n");
    if (part.empty() || part == "quick") QuickPresses(root, run, check, there);
    if (part == "quick") return;
    std::set<int> on, back, battles;
    for (const Walked& w : there) {
        std::set<int>& rows = w.how == "next" ? on : back;
        rows.insert(w.from), rows.insert(w.came);
        if (w.battle >= 0) battles.insert(w.from);
    }
    check(on == back, "the same rows on and back: " + std::to_string(on.size()) + ", " + std::to_string(back.size()));
    std::string commands;
    constexpr int kDays = 7, kClicks = 10;
    for (const char* way : {"1", "-1"})
        for (int i = 0; i < kDays; ++i) commands += std::string("walk day ") + way + "\nwait 300\nwalked\n";
    for (const int b : battles)
        for (const char* how : {"in 0", "in 1", "in 2"})
            commands += "walk row " + std::to_string(b) + "\nwait 300\nwalked\nwalk " + how + "\nwait 300\nwalked\n";
    commands += "walk day -1\nwait 500\nwalked\nwalk click\nwait 500\n";
    for (int i = 0; i < kClicks; ++i) commands += "walk click\nwait 100\nwalked\n";
    walk("walk_battles", commands);
    // Every day by every control, on and back, from its first row and from within it.
    int last = 1;
    for (const Walked& w : there) last = std::max(last, w.day);
    const auto press = [](const std::string& how) { return "walk " + how + "\nwait 300\nwalked\n"; };
    std::string days = press("date 1");
    for (const std::string to : {"day 1", "day -1", "key"})
        for (int i = 1; i < last; ++i) days += (to == "key" && i == 1 ? press("date 1") : "") + press(to);
    for (int i = 1; i <= last; ++i) days += press("date " + std::to_string(i)) + press("next") + press("next") + press("bar") + press("next") + press("start");
    for (int i = last; i; --i) days += press("next") + press("next") + press("date " + std::to_string(i)) + press("next") + (i > 1 ? press("day -1") : "");
    walk("walk_days", days);
    // Pressed again while the way of the press before is not over: as many rows as presses.
    const std::vector<Walked> slow = walk("walk_fast", "walk next\nwait 1\nwalk next\nwait 1\nwalk next\nwait 1\nwalk next\nwait 2000\nwalked\n");
    int meant = slow.empty() ? -1 : slow.front().to;  // a row that is still to come may be the first: to its own end
    for (size_t i = 1; i < slow.size(); ++i)
        for (const Walked& w : there)
            if (w.how == "next" && w.from == meant) {
                meant = w.to;
                break;
            }
    check(slow.size() == 4 && slow.back().came == meant, "four quick presses: the fourth row on");
    // "The game was changed" is told after a hero's step, not after another hero was looked at.
    constexpr const char* kTried = "walk_tried.log";
    constexpr int kPlaces = 5;
    std::string tries = "index\n";
    int places = 0;
    for (const Walked& w : there)
        if (w.how == "next" && w.onMap && places < kPlaces) {
            ++places;
            tries += "walk row " + std::to_string(w.came) + "\nwait 800\nkey 72\nwait 700\nwalked\n";
            for (const char* arrow : {"37", "39", "38", "40"}) tries += std::string("key ") + arrow + "\nwait 700\n";
            tries += "walked\n";
        }
    const bool ended = run(tries + "quit\n", kTried);
    std::ifstream in(root / kTried);
    std::string looked, stepped;  // a digit of each place
    for (std::string line; std::getline(in, line);)
        if (const size_t at = line.find(" altered "); at != std::string::npos) (looked.size() > stepped.size() ? stepped : looked) += line[at + std::strlen(" altered ")];
    check(ended && places && looked == std::string(size_t(places), '0'), "a look at another hero is no change of the game: " + looked);
    check(stepped.find('1') != std::string::npos, "a step of a hero is one: " + stepped);
}

}  // namespace test
