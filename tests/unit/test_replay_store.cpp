// The recording's file: packing, blocks, the tree of saves, cleaning (src/app/replay/packing.h, store.h, tape.h).
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>

#include "app/replay/clean_old.h"
#include "app/replay/folder.h"
#include "app/replay/remake.h"
#include "app/replay/tape.h"
#include "test.h"

using namespace app::replay;
namespace fs = std::filesystem;

namespace {

struct TempFolder {
    fs::path path = fs::temp_directory_path() / ("h3_store_" + std::to_string(std::random_device()()));
    TempFolder() { fs::create_directories(path); }
    ~TempFolder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    std::string operator/(const char* name) const { return (path / name).string(); }
};

using Lines = std::vector<std::string>;

// A state with `mark` in it, as big as asked and otherwise always the same.
Snapshot StateOf(int mark, size_t size = 40000) {
    Snapshot s;
    std::mt19937 noise(7);
    s.game.resize(size);
    for (uint8_t& b : s.game) b = uint8_t(noise());
    for (int i = 0; i < 4; ++i) s.game[1000 + size_t(i)] = uint8_t(mark >> (i * 8));
    s.lines = {"size 800x600", "mark " + std::to_string(mark)};
    return s;
}

SaveMark MarkOf(const std::string& name, uint64_t hash) {
    SaveMark s;
    s.name = name, s.hash = hash, s.size = 100, s.time = int64_t(hash);
    return s;
}

// A day at the map: a step whose number tells which one it was.
void Play(Tape& t, int step) {
    t.Line("at M1 1 0 rng 0000" + std::string(step < 10 ? "000" : step < 100 ? "00" : "0") + std::to_string(step) + " state 00000000000000aa");
    t.Line("in click " + std::to_string(step) + " 5");
}

// The steps' numbers on the way to a save.
std::vector<int> StepsTo(const std::string& path, uint64_t hash) {
    Store s;
    std::vector<int> all;
    std::vector<uint32_t> way;
    if (!s.Open(path, false) || !s.Way(s.FindSave(hash, 100).after, way)) return {-1};
    for (const uint32_t id : way) {
        Lines lines;
        if (!s.Steps(*s.Find(id), lines)) return {-1};
        for (const std::string& l : lines)
            if (l.rfind("in click ", 0) == 0) all.push_back(std::atoi(l.c_str() + 9));
    }
    return all;
}

std::vector<int> Range(std::initializer_list<std::pair<int, int>> parts) {
    std::vector<int> all;
    for (const auto& [from, to] : parts)
        for (int i = from; i <= to; ++i) all.push_back(i);
    return all;
}

}  // namespace

TEST(ReplayStore_Lines) {
    const Lines lines = {
        "at M1 1 0 rng 6b20efa9 state 1e18b1e8daea475e",
        "in click 456 275",
        "at M1 1 0 rng 6b20efa9 state 1e18b1e8daea475e ms 1500",
        "in click 460 270 33",
        "at B2 48 1 6 rng 00000001 skip 200",
        "in drag 1 2 3 4",
        "at W3 rng 00000001 state 0000000000000001",
        "in key 0x1c",
        "in key 0x2a 1",
        "in rclick 1700 1066 256",
        "turn 12 3 computer rng 7ab3f107 state 08cf08cf08cf08cf",
        "turn 13 0 human rng 7ab3f107",
        "turn 13 1 computer rng 7ab3f107 state 08cf08cf08cf08cf file turn_0013_1.GM1",  // not short: kept as text
        "set hero 12=3f800000",
        "set option sodsp.cloneBug=on",
        "# why \xef\xee\xf2\xee\xec\xf3",
        "",
        "at",
        "at M1 1",
        "at M1 01 0 rng 6B20EFA9",
        "in click 5",
        "in click 5 6 0",
        "in key 28",
        "a word of a later version",
    };
    Lines back;
    CHECK(UnpackLines(PackLines(lines), back) && back == lines);
    CHECK(UnpackLines(PackLines({}), back) && back.empty());
    Bytes cut = PackLines(lines);
    cut.pop_back();
    CHECK(!UnpackLines(cut, back));
}

TEST(ReplayStore_Difference) {
    std::mt19937 chance(1);
    Bytes base(100000);
    for (uint8_t& b : base) b = uint8_t(chance());
    for (int round = 0; round < 50; ++round) {
        Bytes data = base;
        for (int edits = int(chance() % 6); edits > 0; --edits) {
            const size_t at = chance() % (data.size() + 1), n = chance() % 700;
            if (chance() % 2)
                data.insert(data.begin() + ptrdiff_t(at), n, uint8_t(chance()));
            else
                data.erase(data.begin() + ptrdiff_t(at), data.begin() + ptrdiff_t(std::min(data.size(), at + n)));
        }
        Bytes back;
        const Bytes d = Difference(base, data);
        CHECK(ApplyDifference(base, d, back) && back == data && d.size() < 6 * 800);
    }
    Bytes back;
    CHECK(ApplyDifference({}, Difference({}, base), back) && back == base);
    CHECK(ApplyDifference(base, Difference(base, {}), back) && back.empty());
    Bytes wrong = Difference(base, base);
    wrong.resize(wrong.size() - 1);
    CHECK(!ApplyDifference(base, wrong, back));
}

// The viewer's order of saves: 5, 10, back to 5, 8, back to 10, 12.
TEST(ReplayStore_Tree) {
    TempFolder folder;
    const std::string file = folder / "a.h3r";
    Tape t;
    CHECK(t.Start(file, {"map x.h3m"}, StateOf(0), 1));
    const auto play = [&](int from, int to, uint64_t save) {
        for (int i = from; i <= to; ++i) Play(t, i);
        t.State(StateOf(to));
        t.Saved(MarkOf("s" + std::to_string(save), save));
    };
    const auto load = [&](uint64_t save) {
        const Found f = FindSave(folder.path.string(), save, 100);
        return f.path == file && t.GoOn(f.path, f.save);
    };
    play(1, 5, 5);
    play(6, 10, 10);
    CHECK(load(5));
    play(20, 22, 8);
    Play(t, 90), Play(t, 91);  // not saved: in no replay
    CHECK(load(10));
    play(30, 31, 12);
    t.Close();
    CHECK(StepsTo(file, 5) == Range({{1, 5}}) && StepsTo(file, 10) == Range({{1, 10}}));
    CHECK(StepsTo(file, 8) == Range({{1, 5}, {20, 22}}) && StepsTo(file, 12) == Range({{1, 10}, {30, 31}}));
    std::string error;
    {
        Store s;
        CHECK(s.Open(file, false) && Check(s, &error));
        CHECK(s.Saves().size() == 4);
    }
    // Cleaning: the unsaved steps go, every way stays; then only one way is kept.
    const auto size = fs::file_size(file);
    CHECK(Clean(file, &error) && fs::file_size(file) < size);
    CHECK(StepsTo(file, 8) == Range({{1, 5}, {20, 22}}) && StepsTo(file, 12) == Range({{1, 10}, {30, 31}}));
    Store s;
    CHECK(s.Open(file, false));
    const uint32_t twelve = s.FindSave(12, 100).id;
    WayText before, after;
    CHECK(TextOf(s, s.FindSave(12, 100).after, before));
    CHECK(CopyWays(s, {twelve}, folder / "one.h3r", &error));
    s.Close();
    CHECK(KeepWays(file, {twelve}, &error));
    CHECK(StepsTo(file, 12) == Range({{1, 10}, {30, 31}}) && StepsTo(folder / "one.h3r", 12) == StepsTo(file, 12));
    // The saves the way goes through are steps of it (they change the game): 5 and 10 stay, the segments are the same.
    CHECK(s.Open(file, false) && s.Saves().size() == 3 && Check(s, &error) && !s.FindSave(8, 100).id);
    CHECK(TextOf(s, s.FindSave(12, 100).after, after) && after.segments.size() == before.segments.size());
    for (size_t i = 0; i < before.segments.size() && i < after.segments.size(); ++i) CHECK(after.segments[i].lines == before.segments[i].lines);
    // On from it after the cleaning: ids go on, the snapshots too.
    s.Close();
    CHECK(load(12));
    play(40, 41, 14);
    t.Close();
    CHECK(StepsTo(file, 14) == Range({{1, 10}, {30, 31}, {40, 41}}));
    Snapshot shot;
    CHECK(s.Open(file, false) && Check(s, &error));
    for (const Block& b : s.Blocks())
        if (b.type == BlockType::kSnapshot && b.after == s.FindSave(14, 100).after)
            CHECK(s.ReadSnapshot(b.id, shot) && shot.game == StateOf(41).game && shot.lines == StateOf(41).lines && b.base);
}

// A turn ended right after a save: its autosave holds the same bytes. The name says which of the two was loaded.
TEST(ReplayStore_SameBytes) {
    TempFolder folder;
    const std::string file = folder / "a.h3r";
    Tape t;
    CHECK(t.Start(file, {"map x.h3m"}, StateOf(0), 1));
    Play(t, 1), t.Saved(MarkOf("mine.GM1", 7));
    Play(t, 2), t.Saved(MarkOf("AUTOSAVE.GM1", 7));
    const auto find = [&](const char* name) { return FindSave(folder.path.string(), 7, 100, name).save; };
    CHECK(find("mine.GM1").name == "mine.GM1" && find("AUTOSAVE.GM1").name == "AUTOSAVE.GM1");
    CHECK(find("copy.GM1").name == "AUTOSAVE.GM1");  // renamed: the latest
    CHECK(t.GoOn(file, find("mine.GM1")));
    Play(t, 3);
    // Asked for its branches in the middle of a window, the way to the window can still be cut.
    t.Line("at W2 rng 00000001");
    t.Line("in click 3 3");
    std::string error;
    CHECK(Branches(t.File(), t.Tip()).size() == 1);
    CHECK(t.Keep({find("mine.GM1").id}, &error));
    t.CutToMap();
    t.Saved(MarkOf("next", 8));
    CHECK(StepsTo(file, 8) == Range({{1, 1}}));
}

TEST(ReplayStore_NotRecorded) {
    TempFolder folder;
    Tape t;
    CHECK(t.Start(folder / "a.h3r", {"map x.h3m"}, StateOf(0), 1));
    const std::string wheel = "# not recorded: wheel, day 1, hero 3";
    CHECK(t.AddOnce(wheel) && !t.AddOnce(wheel));
    Play(t, 1);
    CHECK(t.AddOnce(wheel));
}

// Two games write a save of the same name; one map twice is two games; a file is one program's at a time.
TEST(ReplayStore_TwoGames) {
    TempFolder folder;
    Tape a, b;
    CHECK(a.Start(folder / "1.h3r", {"map x.h3m"}, StateOf(0), 1) && b.Start(folder / "2.h3r", {"map x.h3m"}, StateOf(0), 1));
    CHECK(a.File().Game() != b.File().Game());
    Play(a, 1), a.Saved(MarkOf("AUTOSAVE", 71));
    Play(b, 2), b.Saved(MarkOf("AUTOSAVE", 72));
    CHECK(FindSave(folder.path.string(), 71, 100).path == folder / "1.h3r" && FindSave(folder.path.string(), 72, 100).path == folder / "2.h3r");
    CHECK(FindSave(folder.path.string(), 73, 100).path.empty() && FindSave(folder.path.string(), 71, 99).path.empty());
    Tape second;
    CHECK(!second.GoOn(folder / "1.h3r", FindSave(folder.path.string(), 71, 100).save));
    Store reads;
    CHECK(reads.Open(folder / "1.h3r", false) && reads.Saves().size() == 1);
    Tape over;
    CHECK(!over.Start(folder / "1.h3r", {}, StateOf(0), 1));
}

TEST(ReplayStore_Tape) {
    TempFolder folder;
    const std::string file = folder / "a.h3r";
    Tape t;
    CHECK(t.Start(file, {"map x.h3m"}, StateOf(0), 1));
    Play(t, 1);
    t.Line("in click 7 7");
    t.ChangeLastInput("in drag 7 7 8 8");
    t.Line("# why the way to the window");
    Play(t, 2);  // opens the menu
    t.Line("at W2 rng 00000001");
    t.Line("in click 3 3");
    t.CutToMap();
    t.Saved(MarkOf("s", 1));
    CHECK(StepsTo(file, 1) == Range({{1, 1}}));
    // A battle begins with step 4: the state stands before it.
    Play(t, 3), Play(t, 4);
    t.Line("battle shown rng 00000001 1 -1");
    t.StateBeforeLastMapStep([] { return StateOf(4); });
    for (int i = 0; i < 3000; ++i) t.Line("at B2 1 0 3 rng 00000001 skip 7"), t.Line("in key 0x20");
    t.Line("battle_end 0 rng 00000001");
    Play(t, 5);
    t.Saved(MarkOf("s", 2));
    CHECK(StepsTo(file, 2) == Range({{1, 1}, {3, 5}}));
    t.End({"won"});
    t.Close();
    Store s;
    std::string error;
    CHECK(s.Open(file, false) && Check(s, &error));
    int battle = 0;
    for (const Block& b : s.Blocks())
        if (b.type == BlockType::kSnapshot && b.after) {
            ++battle;
            Lines next;
            for (const Block& n : s.Blocks())
                if (n.type == BlockType::kSteps && n.after == b.after) CHECK(s.Steps(n, next) && next[1] == "in click 4 5" && (n.flags & kHasBattle));
        }
    CHECK(battle == 1);
    s.Close();
    // A finished game is not cleaned by itself.
    const auto size = fs::file_size(file);
    CHECK(Clean(file, &error) && fs::file_size(file) == size);
}

// Kept aside until the first save, turn or end: no file before it, everything in it after; closed before it, nothing.
TEST(ReplayStore_Held) {
    TempFolder folder;
    const std::string file = folder / "a.h3r";
    {
        Tape t;
        CHECK(t.Start(file, {"map x.h3m"}, StateOf(0), 1, true));
        Play(t, 1);
        t.Saved(MarkOf("battle", 1));
        CHECK(t.Held() && !fs::exists(file) && t.File().FindSave(1, 100).id);
        t.Close();
        CHECK(!fs::exists(file));
    }
    Tape t;
    CHECK(t.Start(file, {"map x.h3m"}, StateOf(0), 1, true));
    Play(t, 1), Play(t, 2);
    CHECK(!fs::exists(file) && t.Commit() && !t.Held() && fs::exists(file));
    t.Saved(MarkOf("s", 2));
    CHECK(StepsTo(file, 2) == Range({{1, 2}}));
    t.Close();
    const auto size = fs::file_size(file);
    {
        Store s;
        CHECK(s.Open(file, false) && t.GoOn(file, s.FindSave(2, 100), true));
    }
    Play(t, 3);
    t.Saved(MarkOf("battle", 3));
    t.Wait();
    CHECK(t.Held() && t.File().FindSave(3, 100).id && fs::file_size(file) == size);
    t.Close();
    CHECK(fs::file_size(file) == size);
    {
        Store s;
        CHECK(s.Open(file, false) && !s.FindSave(3, 100).id && t.GoOn(file, s.FindSave(2, 100), true));
    }
    Play(t, 4);
    CHECK(t.Commit());
    t.Saved(MarkOf("s", 4));
    t.Close();
    CHECK(StepsTo(file, 4) == Range({{1, 2}, {4, 4}}));
    Store s;
    std::string error;
    CHECK(s.Open(file, false) && Check(s, &error));
}

// A state that comes at a save's place after it (H3_RECORD_STATE_EVERY=1) is not the save's; what is still computed is filled in
// before the lines go into the file.
TEST(ReplayStore_SavesOwnState) {
    TempFolder folder;
    const std::string file = folder / "o.h3r";
    Tape t;
    bool asked = false;
    t.beforeFlush = [&] { asked = t.Fill(" state ?", " state 00000000000000ab") || asked; };
    CHECK(t.Start(file, {"map x.h3m"}, StateOf(0), 1));
    Play(t, 1);
    t.State(StateOf(7));
    t.Saved(MarkOf("s.GM1", 1));
    t.StateLater([] { return StateOf(8); });
    t.Line("at M1 1 0 rng 00000001 state ?");
    t.Line("in click 9 9");
    t.State(StateOf(9));
    t.Saved(MarkOf("e.GM1", 2));
    t.Close();
    Store s;
    WayText way;
    CHECK(s.Open(file, false) && asked && s.Saves().size() == 2 && TextOf(s, s.Saves()[1].after, way));
    CHECK(way.segments.size() == 3 && way.states.size() == 3);
    if (way.states.size() != 3 || way.segments.size() != 3) return;
    Snapshot shot;
    CHECK(s.ReadSnapshot(way.states[1].second, shot) && shot.game == StateOf(7).game);
    const Lines& last = way.segments[1].lines;
    CHECK(std::find(last.begin(), last.end(), "at M1 1 0 rng 00000001 state 00000000000000ab") != last.end());
}

// An attempt that was loaded over is taken out of the file that is being written; what others need is refused.
// The states made anew (remake.h): only the sums and the snapshots of the way that was gone are others.
TEST(ReplayStore_Remake) {
    CHECK(WithSum("at M1 1 0 rng 5 state 00000000000000aa view 1 2 0", 0x1b) == "at M1 1 0 rng 5 state 000000000000001b view 1 2 0");
    CHECK(WithSum("at B1 rng 5", 1) == "at B1 rng 5");
    TempFolder dir;
    const std::string old = dir / "old.h3r", fresh = dir / "new.h3r";
    Tape t;
    CHECK(t.Start(old, {"kind single"}, StateOf(0), 1));
    Play(t, 1);
    Play(t, 2);
    t.State(StateOf(2));
    t.Saved(MarkOf("TWO.GM1", 2));
    t.State(StateOf(3));
    t.Line("turn 1 3 computer rng 7 state 00000000000000bb");
    Play(t, 3);
    t.State(StateOf(4));
    t.Saved(MarkOf("FOUR.GM1", 4));
    t.Close();
    Store from;
    CHECK(from.Open(old, false));
    WayText way;
    CHECK(TextOf(from, from.FindSave(4, 100).after, way));
    CHECK_EQ(way.segments.size(), size_t(3));  // the last one, from the last save on, is empty
    if (way.segments.size() != 3) return;
    const std::string build = "made sums 2 build 00000001", marked = build + " old-town-end";
    Remake made(from, way, fresh, build);
    made.Step(0, 0, 0xaa);  // the same as before
    made.Step(0, 1, 0x12);
    made.Turn(1, 0, 0, 0x13);
    made.Step(1, 0, 0x14);
    made.Step(1, 7, 0x15);  // no such step
    made.State(way.states[1].first, StateOf(22).game);
    CHECK(made.Game(way.states[1].first) != nullptr);
    CHECK(made.Game(way.states[0].first) == nullptr);
    made.OldTownEnd();
    CHECK_EQ(made.Told(), 4);
    CHECK_EQ(made.Changed(), 3);
    std::string error;
    CHECK(made.Write(&error));
    CHECK(!made.Write(&error));  // never over a file
    Store to;
    CHECK(to.Open(fresh, false) && Check(to, &error));
    WayText now;
    CHECK(TextOf(to, to.FindSave(4, 100).after, now));
    CHECK_EQ(now.segments.size(), way.segments.size());
    CHECK(now.states == way.states);
    int others = 0;
    int marks = 0;
    for (size_t s = 0; s < std::min(now.segments.size(), way.segments.size()); ++s) {
        // Only what was made anew says who made it.
        Lines& lines = now.segments[s].lines;
        const auto mark = std::remove(lines.begin(), lines.end(), marked);
        marks += int(lines.end() - mark);
        lines.erase(mark, lines.end());
        CHECK_EQ(now.segments[s].lines.size(), way.segments[s].lines.size());
        for (size_t i = 0; i < std::min(now.segments[s].lines.size(), way.segments[s].lines.size()); ++i) {
            const std::string &was = way.segments[s].lines[i], &is = now.segments[s].lines[i];
            others += is != was;
            CHECK(is.substr(0, is.find(" state ")) == was.substr(0, was.find(" state ")));
        }
    }
    CHECK_EQ(others, 3);
    CHECK_EQ(marks, 1);
    Lines head = StateOf(2).lines;
    head.push_back(marked);
    Snapshot shot;
    CHECK(to.ReadSnapshot(way.states[1].second, shot) && shot.game == StateOf(22).game && shot.lines == head);
    CHECK(to.ReadSnapshot(way.states[0].second, shot) && shot.game == StateOf(0).game);
    CHECK(to.ReadSnapshot(way.states[0].second, shot) && shot.lines == StateOf(0).lines);
}

// The recorder writes "state ?" and fills the sum in before a block goes to the file. The first line of the next block is what makes
// a block full: its own sum is the one to come, and has to find it.
TEST(ReplayStore_SumOfTheLineThatFillsABlock) {
    TempFolder folder;
    constexpr int kSteps = 600;  // more than two blocks
    const std::string file = folder / "s.h3r";
    Tape t;
    std::string sum;
    const auto sixteen = [](int i) {
        const std::string s = std::to_string(i);
        return std::string(16 - s.size(), '0') + s;
    };
    t.beforeFlush = [&] {
        if (!sum.empty()) t.Fill(" state ?", sum), sum.clear();
    };
    CHECK(t.Start(file, {"map x.h3m"}, StateOf(0), 1));
    for (int i = 0; i < kSteps; ++i) {
        t.beforeFlush();
        sum = " state " + sixteen(i);
        t.Line("at M1 0 0 rng 00000001 state ?");
        t.Line("in key 0x1c");
    }
    t.Close();
    Store s;
    CHECK(s.Open(file, false));
    int blocks = 0, places = 0;
    for (const Block& b : s.Blocks()) {
        Lines lines;
        if (b.type != BlockType::kSteps || !s.Steps(b, lines)) continue;
        ++blocks;
        for (const std::string& l : lines)
            if (l.rfind("at ", 0) == 0) CHECK(l == "at M1 0 0 rng 00000001 state " + sixteen(places++));
    }
    CHECK(blocks > 2 && places == kSteps);
}

TEST(ReplayStore_Branches) {
    TempFolder folder;
    const std::string file = folder / "b.h3r";
    Tape t;
    CHECK(t.Start(file, {"map x.h3m"}, StateOf(0), 1));
    Play(t, 1);
    t.Saved(MarkOf("first", 1));
    Play(t, 2);
    t.Saved(MarkOf("failed", 2));
    const auto id = [&](uint64_t hash) {
        for (const SaveMark& m : t.File().Saves())
            if (m.hash == MarkOf("", hash).hash) return m;
        return SaveMark{};
    };
    CHECK(t.GoOn(file, id(1)));
    Play(t, 3);
    t.Saved(MarkOf("second", 3));
    Play(t, 4);  // goes on, not saved
    const std::vector<Branch> list = Branches(t.File(), t.Tip());
    CHECK(list.size() == 2 && !list[0].current && list[1].current && list[0].own > 0);
    std::vector<uint32_t> left;
    std::string error;
    CHECK(!Without(t.File(), {id(1).id}, t.Tip(), left, &error));
    CHECK(!Without(t.File(), {id(3).id}, t.Tip(), left, &error));
    CHECK(!Without(t.File(), {12345}, t.Tip(), left, &error));
    CHECK(Without(t.File(), {id(2).id}, t.Tip(), left, &error) && left.size() == 2);
    const uint64_t was = t.File().Size();
    CHECK(FreedBy(t.File(), left, t.Tip()) >= list[0].own);
    CHECK(t.Keep(left, &error) && t.File().Size() < was);
    Play(t, 5);
    t.Saved(MarkOf("third", 5));
    t.Close();
    CHECK(StepsTo(file, 1) == Range({{1, 1}}) && StepsTo(file, 3) == Range({{1, 1}, {3, 3}}) && StepsTo(file, 5) == Range({{1, 1}, {3, 5}}));
    Store s;
    CHECK(s.Open(file, false) && Check(s, &error) && s.Saves().size() == 3);
}

// The played recording cleans itself: a save counts as there wherever it lies and whatever it is called.
TEST(ReplayStore_OldAttempts) {
    TempFolder folder;
    const std::string file = folder / "p.h3r";
    const fs::path games = folder.path / "Games";
    fs::create_directories(games / "deep" / "er");
    const auto write = [](const fs::path& at, const std::string& what) {
        std::ofstream(at, std::ios::binary) << what;
        SaveMark m;
        m.name = at.filename().string(), m.size = what.size(), m.hash = Fnv(Bytes(what.begin(), what.end()));
        return m;
    };
    const auto noted = [&](Tape& t, const SaveMark& m) { t.Saved(m); };
    const auto saved = [&](Tape& t, const SaveMark& m) { return t.File().FindSave(m.hash, m.size); };
    const auto names = [&] {
        Store s;
        std::string all, error;
        CHECK(s.Open(file, false) && Check(s, &error));
        for (const SaveMark& m : s.Saves()) all += m.name + " ";
        return all;
    };
    const SaveMark a = write(games / "a.GM1", "the first"), b = write(games / "b.GM1", "a failure"), c = write(games / "c.GM1", "the second"),
                   d = write(games / "d.GM1", "an attempt"), e = write(games / "e.GM1", "the newest");
    {
        Tape t;
        CHECK(t.Start(file, {"map x.h3m"}, StateOf(0), 1));
        Play(t, 1), noted(t, a);
        Play(t, 2), noted(t, b);  // both go on from a
        CHECK(t.GoOn(file, saved(t, a)));
        Play(t, 3), noted(t, c);
        Play(t, 4), noted(t, d);
        CHECK(t.GoOn(file, saved(t, c)));
        Play(t, 5), noted(t, e);
        CHECK(t.GoOn(file, saved(t, a)));
        Play(t, 6);  // not saved, played last
        t.Close();
    }
    OldAttempts o;
    o.recordings = folder.path.string(), o.games = games.string(), o.notes = folder / "notes.txt";
    const int64_t day = kCleanEvery;
    const auto at = [&](int64_t days) {
        o.now = 1000000 + days * day;
        return CleanOldAttempts(o);
    };
    const uint64_t whole = fs::file_size(fs::path(file));
    CHECK(at(0).empty() && !fs::exists(folder / "notes.txt"));  // nothing was played yet
    NotePlayed(o, file);
    // Moved, renamed; overwritten; gone (one a way goes through).
    fs::rename(games / "d.GM1", games / "deep" / "er" / "other name.txt");
    write(games / "b.GM1", "something");
    fs::remove(games / "e.GM1");
    fs::remove(games / "a.GM1");
    CHECK(at(0).empty() && at(6).empty() && fs::file_size(fs::path(file)) == whole);
    // Found again: its week begins anew when it goes a second time.
    write(games / "back.GM1", "a failure");
    CHECK(at(7).empty() && names() == "a.GM1 b.GM1 c.GM1 d.GM1 e.GM1 ");
    fs::remove(games / "back.GM1");
    CHECK(at(8).empty() && at(14).empty() && fs::file_size(fs::path(file)) == whole);
    // Stopped; no folder of saves at all: nothing is known, nothing goes.
    std::atomic<bool> stop = true;
    o.stop = &stop;
    CHECK(at(16).empty() && fs::file_size(fs::path(file)) == whole);
    o.stop = nullptr;
    o.games = folder / "none";
    CHECK(!at(16).empty() && fs::file_size(fs::path(file)) == whole);
    o.games = games.string();
    // A watcher has the file open: it stays, and the next time does it.
    {
        Store watched;
        CHECK(watched.Open(file, false) && !at(16).empty() && !fs::exists(file + ".new"));
    }
    CHECK(fs::file_size(fs::path(file)) == whole);
    CHECK(!at(16).empty() && names() == "a.GM1 c.GM1 d.GM1 e.GM1 " && fs::file_size(fs::path(file)) < whole);
    Store s;
    Lines lines;
    CHECK(s.Open(file, false));
    for (const Block& k : s.Blocks())
        if (k.type == BlockType::kSteps && s.Steps(k, lines)) CHECK(std::count(lines.begin(), lines.end(), "in click 2 5") == 0);
    CHECK(s.Steps(*std::find_if(s.Blocks().rbegin(), s.Blocks().rend(), [](const Block& k) { return k.type == BlockType::kSteps; }), lines) &&
          std::count(lines.begin(), lines.end(), "in click 6 5") == 1);
    s.Close();
    // The moved save goes on in the same recording.
    const Found f = FindSave(folder.path.string(), d.hash, d.size, "other name.txt");
    Tape t;
    CHECK(f.path == file && t.GoOn(f.path, f.save));
    Play(t, 7);
    noted(t, write(games / "f.GM1", "on from the moved one"));
    t.Close();
    CHECK(names() == "a.GM1 c.GM1 d.GM1 e.GM1 f.GM1 ");
}

// A comment is the player's own text: the attempt it stands at does not go.
TEST(ReplayStore_OldAttemptWithComment) {
    TempFolder folder;
    const std::string file = folder / "p.h3r";
    fs::create_directories(folder / "Games");
    {
        Tape t;
        CHECK(t.Start(file, {"map x.h3m"}, StateOf(0), 1));
        Play(t, 1);
        t.Saved(MarkOf("commented", 1));
        Play(t, 2);
        t.Saved(MarkOf("on", 2));
    }
    uint32_t block = 0;
    {
        Store s;
        CHECK(s.Open(file, true));
        block = s.FindSave(1, 100).after;
        CHECK(s.AppendComment({block, 0, "me", "a good try"}) != 0);
    }
    {
        Tape t;
        CHECK(t.GoOn(file, SaveMark{}));  // from the start
        Play(t, 3);
        t.Saved(MarkOf("newest", 3));
    }
    OldAttempts o;
    o.recordings = folder.path.string(), o.games = folder / "Games", o.notes = folder / "notes.txt", o.now = 1;
    NotePlayed(o, file);
    CleanOldAttempts(o);
    o.now += kGoneFor;
    CHECK(!CleanOldAttempts(o).empty());
    Store s;
    CHECK(s.Open(file, false) && s.FindSave(1, 100).id && !s.FindSave(2, 100).id && s.FindSave(3, 100).id && s.Comments().size() == 1);
}

TEST(ReplayStore_Comments) {
    TempFolder folder;
    Store s;
    CHECK(s.Create(folder / "a.h3r", NewGameId()));
    const uint32_t steps = s.AppendSteps(0, {"at T1", "in click 1 1"}, 1);
    CHECK(s.AppendComment({steps, 0, "me", "one"}) && s.AppendComment({steps, 3, "", "two"}) && s.AppendComment({steps, 0, "me", "three"}));
    std::vector<Comment> all = s.Comments();
    CHECK(all.size() == 2 && all[0].text == "three" && all[0].author == "me" && all[1].step == 3 && all[1].author.empty());
    CHECK(s.AppendComment({steps, 3, "", ""}) && s.Comments().size() == 1);
}

// Cut at every place, and broken in the middle: what is before stays readable, and writing goes on.
TEST(ReplayStore_Broken) {
    TempFolder folder;
    const std::string file = folder / "a.h3r", cut = folder / "b.h3r";
    std::vector<uint64_t> ends;
    {
        Tape t;
        CHECK(t.Start(file, {"map x.h3m"}, StateOf(0, 3000), 1));
        for (int i = 1; i <= 6; ++i) Play(t, i), t.Saved(MarkOf("s", uint64_t(i))), ends.push_back(t.File().Size());
    }
    std::ifstream f(file, std::ios::binary);
    const std::string all{std::istreambuf_iterator<char>(f), {}};
    const auto write = [&](const std::string& bytes) { std::ofstream(cut, std::ios::binary) << bytes; };
    for (size_t n = size_t(ends[0]); n < all.size(); n += 7) {
        write(all.substr(0, n));
        Tape t;
        const size_t whole = size_t(std::count_if(ends.begin(), ends.end(), [&](uint64_t e) { return e <= n; }));
        Store s;
        CHECK(s.Open(cut, false) && s.Saves().size() == whole);
        s.Close();
        CHECK(StepsTo(cut, whole) == Range({{1, int(whole)}}));
        SaveMark last;
        CHECK(s.Open(cut, false));
        last = s.FindSave(whole, 100);
        s.Close();
        CHECK(t.GoOn(cut, last));
        Play(t, 50), t.Saved(MarkOf("s", 50));
        t.Close();
        std::vector<int> way = Range({{1, int(whole)}});
        way.push_back(50);
        CHECK(StepsTo(cut, 50) == way);
        CHECK(s.Open(cut, false) && !s.Damaged());
    }
    // A byte in the third step's block: the first two saves play, the others' ways go through it.
    std::string bad = all;
    bad[size_t(ends[1]) + 45] ^= 0x55;
    write(bad);
    Store s;
    std::string error;
    CHECK(s.Open(cut, false) && !Check(s, &error) && s.Saves().size() == 6);
    CHECK(StepsTo(cut, 2) == Range({{1, 2}}) && StepsTo(cut, 3) == Range({{-1, -1}}));
    s.Close();
    // Its header: the block is lost, those behind it are found again.
    bad = all;
    bad[size_t(ends[1])] ^= 0x55;
    write(bad);
    CHECK(s.Open(cut, false) && s.Saves().size() == 6 && s.Damaged() && StepsTo(cut, 2) == Range({{1, 2}}));
    s.Close();
    write("H3REPLAY");
    CHECK(!s.Open(cut, false));
    write("");
    CHECK(!s.Open(cut, false));
}

// 700 saves over 100 days, 200,000 steps, half of the saves on side ways. H3_TAPE_SAVES: a folder whose .GM1 files are the states instead of
// made-up ones; the sizes and times are printed.
TEST(ReplayStore_Long) {
    constexpr int kSaves = 700, kStepsEach = 285, kDays = 100;
    using Clock = std::chrono::steady_clock;
    const auto ms = [](Clock::time_point from) { return double(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - from).count()) / 1000; };
    std::vector<fs::path> real;
    std::error_code ec;
    if (const char* folder = std::getenv("H3_TAPE_SAVES"))
        for (const auto& e : fs::directory_iterator(fs::path(folder), ec))
            if (e.path().extension() == ".GM1") real.push_back(e.path());
    std::sort(real.begin(), real.end(), [](const fs::path& a, const fs::path& b) { return fs::last_write_time(a) < fs::last_write_time(b); });
    TempFolder folder;
    const std::string file = folder / "long.h3r";
    std::mt19937 chance(3);
    Snapshot state = StateOf(0, 200000);
    const auto next = [&](int i) {
        if (real.empty()) {
            for (int k = 0; k < 40; ++k) state.game[chance() % state.game.size()] = uint8_t(chance());
        } else {
            std::ifstream f(real[size_t(i) * real.size() / kSaves], std::ios::binary);
            state.game = UnpackedGame({std::istreambuf_iterator<char>(f), {}});
        }
    };
    next(0);
    Tape t;
    CHECK(t.Start(file, {"map x.h3m"}, state, 1));
    double slowest = 0;
    int played = 0;
    for (int i = 1; i <= kSaves; ++i) {
        if (i % 2 == 0 && i > 2) CHECK(t.GoOn(file, t.File().FindSave(uint64_t(i - 2), 100)));  // the save before was a side way
        t.SetDay(uint32_t(1 + i * kDays / kSaves));
        for (int k = 0; k < kStepsEach; ++k, ++played) {
            char at[80];
            std::snprintf(at, sizeof at, "at M1 %d 0 rng %08x state %08x%08x", 1 + i * kDays / kSaves, unsigned(chance()), unsigned(chance()), unsigned(chance()));
            t.Line(at);
            t.Line("in click " + std::to_string(chance() % 1700) + " " + std::to_string(chance() % 1000));
        }
        next(i);
        const auto from = Clock::now();
        t.State(state);
        t.Saved(MarkOf("s", uint64_t(i)));
        slowest = std::max(slowest, ms(from));
    }
    t.Close();
    const auto size = fs::file_size(file);
    auto from = Clock::now();
    Store s;
    CHECK(s.Open(file, false) && s.Saves().size() == kSaves);
    const double open = ms(from);
    from = Clock::now();
    std::vector<uint32_t> way;
    CHECK(s.Way(s.FindSave(kSaves, 100).after, way));
    size_t lines = 0;
    for (const uint32_t id : way) {
        Lines block;
        CHECK(s.Steps(*s.Find(id), block));
        lines += block.size();
    }
    const double read = ms(from);
    from = Clock::now();
    Snapshot last;
    for (const Block& b : s.Blocks())
        if (b.type == BlockType::kSnapshot && b.after == way.back()) CHECK(s.ReadSnapshot(b.id, last));
    const double jump = ms(from);
    CHECK(last.game == state.game);
    size_t shots = 0, full = 0;
    for (const Block& b : s.Blocks())
        if (b.type == BlockType::kSnapshot) shots += b.packed, full += !b.base;
    std::printf("    %d steps, %d saves: %.1f MB, snapshots %.1f MB (%zu full); opened %.0f ms, the way of %zu lines read %.0f ms, its last state %.0f ms, a save %.0f ms at most\n",
                played, kSaves, double(size) / 1e6, double(shots) / 1e6, full, open, lines, read, jump, slowest);
}
