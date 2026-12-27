// The replay viewer's reading of a recording (src/app/replay/recording.cpp): the lines of re/notes/paragon-replay.md.
#include <algorithm>
#include <sstream>
#include <cstdlib>
#include <fstream>
#include <iterator>

#include "app/replay/entries.h"
#include "app/replay/holding.h"
#include "app/replay/index_file.h"
#include "app/replay/recording.h"
#include "test.h"

using namespace app::replay;

TEST(ReplayRecording_Segment) {
    const std::string text =
        "h3rec 2\nsave 0001_a b.GM1\nloaded\nsize 800x600\nconfig 0=3 9=-1\nheroes 3f800000 3f000000\n"
        "options options_1.txt\nturn 1 0 human rng 1 state 0000000000000001\nat M1 1 0 rng 9487c6be state "
        "dcf6e28bd1329d2f\n"
        "in click 640 227\n# do go east\n# why the sulfur\nset config 9=0\nset option hd.x=1\nset hero 1=3f8ccccd\n"
        "saved 0002_auto.GM1\nturn 1 5 computer rng ff state 00000000000000ff file turn_0001_5.GM1\n"
        "at B2 3 1 12 rng 1f018c21 skip 211\nin key 0x20\nbattle_end 1 rng 7682438e\nend 0003_c.GM1\n";
    Segment s;
    std::string error;
    CHECK(ParseSegment(text, "seg_0001.txt", s, &error));
    CHECK(s.save == "0001_a b.GM1" && s.loaded && s.width == 800 && s.height == 600);
    CHECK(s.config.size() == 2 && s.config[1].first == 9 && s.config[1].second == -1);
    CHECK(s.heroes.size() == 2 && s.heroes[0] == 0x3f800000u && s.heroes[1] == 0x3f000000u);
    CHECK(s.options == "options_1.txt" && s.end == "0003_c.GM1");
    CHECK(s.saves.size() == 1 && s.saves[0].step == 1);
    CHECK(s.steps.size() == 2);
    if (s.steps.size() != 2) return;
    const Step &walk = s.steps[0], &shot = s.steps[1];
    CHECK(walk.kind == 'M' && walk.windows == 1 && walk.a == 1 && walk.b == 0 && walk.line == 9);
    CHECK(walk.rng == 0x9487c6beu && walk.hasState && walk.state == 0xdcf6e28bd1329d2full);
    CHECK(walk.turns.size() == 1 && walk.turns[0].human && walk.notes.empty());
    CHECK(shot.kind == 'B' && shot.a == 3 && shot.b == 1 && shot.c == 12 && shot.skip == 211 && !shot.hasState);
    CHECK(shot.notes.size() == 2 && shot.config.size() == 1 && shot.options.size() == 1);
    CHECK(shot.heroes.size() == 1 && shot.heroes[0].first == 1 && shot.heroes[0].second == 0x3f8ccccdu);
    CHECK(shot.turns.size() == 1 && !shot.turns[0].human && shot.turns[0].player == 5 &&
          shot.turns[0].file == "turn_0001_5.GM1");
}

// An older recording says no heroes' values; its other words stay readable.
// What a key typed is told with it: the same letter under any keyboard layout.
TEST(ReplayRecording_Character) {
    Segment s;
    CHECK(ParseSegment("h3rec 2\nsave a.GM1\nat W2 rng 00000001\nin key 0x1e 1 char 0xd4\nat W2 rng 00000001\nin key 0x1f char 0x00\n"
                                   "at W2 rng 00000001\nin key 0x20 4\n", "seg_0001.txt", s, nullptr));
    CHECK(s.steps.size() == 3);
    if (s.steps.size() != 3) return;
    CHECK(s.steps[0].input.scan == 0x1e && s.steps[0].input.qualifiers == 1 && s.steps[0].input.character == 0xd4);
    CHECK(s.steps[1].input.scan == 0x1f && s.steps[1].input.qualifiers == 0 && s.steps[1].input.character == 0);
    CHECK(s.steps[2].input.qualifiers == 4 && s.steps[2].input.character == -1);
}

// The cheat nwczion is in no saved game: a jump asks the recording whether it is on.
TEST(ReplayRecording_DoubleClick) {
    const std::string text =
        "h3rec 2\nsave 0001_a.GM1\nat W2 rng 1\nin click 10 20\nat W2 rng 1\nin click 10 20 double\nat W2 rng 1\nin click 10 20 4 plain double\nat W2 rng 1\nin drag 1 2 3 4 double\n";
    Segment s;
    std::string error;
    CHECK(ParseSegment(text, "seg_0001.txt", s, &error));
    CHECK(s.steps.size() == 4);
    if (s.steps.size() != 4) return;
    CHECK(!s.steps[0].input.isDouble && s.steps[1].input.isDouble && !s.steps[1].input.qualifiers);
    CHECK(s.steps[2].input.isDouble && s.steps[2].input.plain && s.steps[2].input.qualifiers == 4);
    CHECK(s.steps[3].input.isDouble && s.steps[3].input.kind == Input::kDrag && s.steps[3].input.y2 == 4);
}

TEST(ReplayRecording_BuildsAll) {
    const auto part = [](const std::string& head, bool typed) {
        const std::string step = "at M1 1 0 rng 00000001\nin key 0x1c\n";
        Segment s;
        CHECK(ParseSegment("h3rec 2\nsave a.GM1\n" + head + step + (typed ? "cheat nwcZION\n" : "cheat nwctheconstruct\n") + step + step, "seg_0001.txt", s, nullptr));
        return s;
    };
    const std::vector<Segment> line{part("config 0=1\n", true), part("", false), part("", true), part("loaded\nconfig 0=1 1000=1\n", true), part("loaded\nconfig 1000=0\n", false)};
    CHECK(!BuildsAll(line, 0, 0) && BuildsAll(line, 0, 1) && BuildsAll(line, 0, 2));
    CHECK(BuildsAll(line, 1, 0) && BuildsAll(line, 1, 2));             // played on
    CHECK(BuildsAll(line, 2, 0) && !BuildsAll(line, 2, 1));            // typed again: off
    CHECK(BuildsAll(line, 3, 0) && !BuildsAll(line, 3, 1));            // on before the load
    CHECK(!BuildsAll(line, 4, 0) && !BuildsAll(line, 4, 2));
}

TEST(ReplayRecording_Older) {
    Segment s;
    std::string error;
    CHECK(ParseSegment("h3rec 1\nsave a.GM1\nat T2 rng 1 state 0000000000000001\nin key 0x01\n", "seg_0001.txt", s,
                       &error));
    CHECK(s.heroes.empty() && s.steps.size() == 1);
}

TEST(ReplayRecording_Notes) {
    CHECK(SplitNote("do go east").first == NoteKind::kOrder);
    CHECK(SplitNote("why the sulfur") == (std::pair<NoteKind, std::string>{NoteKind::kReason, "the sulfur"}));
    CHECK(SplitNote("plan a day").first == NoteKind::kPlan);
    CHECK(SplitNote("document").first == NoteKind::kRemark);
}

namespace {
Entry Made(Entry::Kind kind, int step, int end, int day, int round = -1) {
    Entry e;
    e.kind = kind, e.step = step, e.end = end, e.day = day, e.round = round;
    return e;
}
// Two days: a walk, a battle of two rounds with an action, a purchase; an enemy's attack in the night.
std::vector<Entry> TwoDays() {
    std::vector<Entry> all{
        Made(Entry::kDay, 1, 0, 1),      Made(Entry::kMove, 1, 2, 1),      Made(Entry::kBattle, 3, 7, 1),
        Made(Entry::kRound, 4, 4, 1, 0), Made(Entry::kAction, 5, 5, 1, 0), Made(Entry::kRound, 6, 6, 1, 1),
        Made(Entry::kBuy, 8, 9, 1),      Made(Entry::kTurn, 10, 10, 1),    Made(Entry::kBattle, 11, 11, 1),
        Made(Entry::kDay, 12, 0, 2),     Made(Entry::kVisit, 12, 12, 2)};
    all[8].turn = 2;
    return all;
}
}  // namespace

TEST(ReplayEntries_Line) {
    Entry e = Made(Entry::kMove, 5, 7, 2);
    e.hero = 3, e.spent = 241, e.way = {{1, 2, 0}, {3, 4, 1}}, e.got = {{Entry::kTroops, 42, 15}};
    e.text = "a\tb", e.reason = "why", e.words = "words";
    e.what = Entry::kShot, e.side = 1, e.who = 42, e.whom = 7, e.damage = 1316, e.kills = 88, e.won = 0;
    std::vector<std::string> fields{""};
    for (const char c : EntryLine(e))
        if (c == '\t')
            fields.push_back("");
        else
            fields.back() += c;
    Entry r;
    CHECK(ReadEntry(fields, r));
    CHECK(r.kind == Entry::kMove && r.step == 5 && r.end == 7 && r.day == 2 && r.round == -1 && r.hero == 3 &&
          r.town == -1 && r.spent == 241);
    CHECK(r.way.size() == 2 && r.way[1].x == 3 && r.way[1].z == 1 && r.got == e.got);
    CHECK(r.text == "a b" && r.reason == "why" && r.words == "words");
    CHECK(r.what == Entry::kShot && r.side == 1 && r.who == 42 && r.whom == 7 && r.damage == 1316 && r.kills == 88 &&
          r.won == 0 && r.foe == e.foe && r.lost == e.lost);
    fields.pop_back();
    CHECK(!ReadEntry(fields, r));
}

TEST(ReplayEntries_Current) {
    const std::vector<Entry> all = TwoDays();
    CHECK(CurrentEntry(all, 1, 0, true, false) == 1);
    CHECK(CurrentEntry(all, 2, 0, true, false) == 1);  // the walk goes on
    CHECK(CurrentEntry(all, 3, 0, true, false) == 2);
    CHECK(CurrentEntry(all, 5, 0, true, false) == 3);  // the round
    CHECK(CurrentEntry(all, 5, 0, true, true) == 4);   // its action
    CHECK(CurrentEntry(all, 8, 0, true, false) == 6);  // the battle is over
    // The mark never goes back: while the step before `step` is done, then waiting for `step`, and on to the next.
    for (int step = 1, last = -1; step <= 10; ++step)
        for (const bool waits : {false, true}) {
            const int now = CurrentEntry(all, step, 0, waits, false);
            CHECK(now >= last);
            last = now;
        }
    // A step between two things (a window closed): the next one is marked, waiting for the step and doing it.
    const std::vector<Entry> gap{Made(Entry::kDay, 0, 0, 1), Made(Entry::kMove, 0, 6, 1), Made(Entry::kVisit, 8, 14, 1)};
    CHECK(CurrentEntry(gap, 7, 0, false, false) == 1 && CurrentEntry(gap, 7, 0, true, false) == 2);
    CHECK(CurrentEntry(gap, 8, 0, false, false) == 2 && CurrentEntry(gap, 8, 0, true, false) == 2);
    CHECK(CurrentEntry(all, 11, 1, false, false) == 7);
    CHECK(CurrentEntry(all, 11, 2, false, false) == 8);  // attacked in the second computer's turn
}

TEST(ReplayEntries_DayList) {
    const std::vector<Entry> all = TwoDays();
    CHECK((DayList(all, 1) == std::vector<int>{1, 2, 6, 7, 8}));  // a battle is one row
    CHECK((DayList(all, 2) == std::vector<int>{10}));
    CHECK(BattleOf(all, 4) == 2 && BattleOf(all, 6) == -1);
    CHECK(BattleEnd(all, 2) == 6);
    CHECK(IsEmptyRemark("") && IsEmptyRemark("go on") && !IsEmptyRemark("the guard is weak"));
    Days days;
    days.Make(all);
    CHECK(days.Of(all, 2) == 9 && days.Of(all, 3) == -1 && days.Before(all, 1) == 0 && days.Before(all, 13) == 9);
    // The same with the days known as without them.
    for (int day = 1; day <= 3; ++day) CHECK(DayList(all, day, days.Around(all, day)) == DayList(all, day));
    for (int step = 1; step <= 13; ++step)
        for (const bool waits : {true, false})
            CHECK(CurrentEntry(all, step, 0, waits, true, days.Before(all, step)) == CurrentEntry(all, step, 0, waits, true));
}

// Things of one kind done one after another are one row; what was done in a town belongs to the town's.
TEST(ReplayEntries_Deeds) {
    for (int what = 0; what < Entry::kIcons; ++what) {
        Entry e = Made(Entry::kOther, 5, 7, 2);
        e.what = Entry::What(what), e.sub = 1;
        std::vector<std::string> fields;
        std::istringstream line(EntryLine(e) + "\t.");
        for (std::string f; std::getline(line, f, '\t');) fields.push_back(f);
        Entry r;
        CHECK(ReadEntry(fields, r) && r.what == e.what && r.sub == 1);
    }
    CHECK(Entry::Together(Entry::kPrepared) == Entry::kPrepared);
    CHECK(Entry::Together(Entry::kDismissed) == Entry::kDismissed && Entry::Together(Entry::kLevel) == Entry::kLevel);
    for (const Entry::What alone : {Entry::kEvent, Entry::kChanged, Entry::kIncome, Entry::kSacrifice, Entry::kDig, Entry::kSleep, Entry::kGate})
        CHECK(Entry::Together(alone) == -1);
    Entry e = Made(Entry::kOther, 5, 7, 2);
    const auto inTown = [&](Entry::What what, int town) {
        e.what = what, e.town = town;
        return e.DoneInTown();
    };
    CHECK(inTown(Entry::kMachine, 4) && inTown(Entry::kTrade, 4) && inTown(Entry::kTownGift, 4) && !inTown(Entry::kMachine, -1));
    CHECK(!inTown(Entry::kEvent, 4) && !inTown(Entry::kChanged, 4) && !inTown(Entry::kGate, 4) && !inTown(Entry::kNewHero, 4));
}

// A walk and what it led to are one row; the parts of another player's turn have places of their own.
TEST(ReplayEntries_Rows) {
    std::vector<Entry> all;
    const auto add = [&](Entry::Kind kind, int step, int turn, int hero, bool after = false) {
        Entry e;
        e.kind = kind, e.step = step, e.turn = turn, e.hero = hero, e.day = 1, e.after = after, e.won = 1, e.end = step;
        all.push_back(e);
    };
    add(Entry::kMove, 1, 0, 3), add(Entry::kVisit, 2, 0, 3);    // one row
    add(Entry::kMove, 3, 0, 3), add(Entry::kVisit, 4, 0, 5);    // another hero's
    add(Entry::kMove, 5, 0, 3);                                 // to an empty cell
    add(Entry::kTurn, 9, 1, -1), add(Entry::kBattle, 9, 1, 3);  // attacked, nothing asked of the player
    add(Entry::kTurn, 9, 0, -1, true), add(Entry::kBattle, 9, 0, 3, true);
    const std::vector<DayRow> rows = DayRows(all, 1);
    CHECK(rows.size() == 8 && rows[0].from == 0 && rows[0].entry == 1 && rows[0].Has(1) && rows[1].Has(2) && !rows[1].Has(3));
    // A town entered and what was done in it: one line; another town begins its own.
    std::vector<Entry> town{Made(Entry::kMove, 1, 1, 1), Made(Entry::kVisit, 1, 1, 1), Made(Entry::kBuild, 2, 2, 1), Made(Entry::kBuy, 3, 4, 1), Made(Entry::kBuy, 5, 5, 1)};
    town[0].hero = town[1].hero = 3;
    town[1].town = town[2].town = town[3].town = 4, town[4].town = 5;
    const std::vector<DayRow> lines = DayRows(town, 1);
    CHECK(lines.size() == 2 && lines[0].from == 0 && lines[0].entry == 1 && lines[0].more == std::vector<int>({2, 3}) && lines[0].Has(3) && !lines[0].Has(4));
    const auto place = [&](int i) {
        const EntryPlace p = PlaceOf(all, i);
        return std::vector<int>{p.step, p.turn, p.part};
    };
    CHECK((place(1) == std::vector<int>{2, 0, 0}) && (place(5) == std::vector<int>{9, 1, 0}) && (place(6) == std::vector<int>{9, 1, 2}));
    CHECK((place(7) == std::vector<int>{10, Entry::kGoesOn, 1}) && (place(8) == std::vector<int>{10, Entry::kGoesOn, 2}));
    std::vector<Entry> level{Made(Entry::kVisit, 4, 5, 1), Made(Entry::kOther, 4, 7, 1)};
    level[1].what = Entry::kLevel;
    CHECK(PlaceOf(level, 0).step == 4 && PlaceOf(level, 1).step == 7);  // at its own window
    // The turn that still goes on comes before the turns that begin at the same step.
    CHECK(Entry::OrderOf(9, 0) < Entry::OrderOf(10, Entry::kGoesOn) && Entry::OrderOf(10, Entry::kGoesOn) < Entry::OrderOf(10, 1) &&
          Entry::OrderOf(10, 1) < Entry::OrderOf(10, 0));
}

// One list for every save of a recording: cut at the last step that is the same, read while it is written.
TEST(ReplayIndex_Way) {
    std::vector<Segment> line(1);
    line[0].steps.resize(6);
    for (int i = 0; i < 6; ++i) line[0].steps[size_t(i)].place = "M1 " + std::to_string(i);
    const auto none = [](const Segment&) { return std::string(); };
    IndexFile index;
    index.build = "one", index.language = "ru", index.way = WayHashes(line, none);
    const auto told = [&](int at, Entry::Kind kind, int step) {
        Entry e;
        e.kind = kind, e.step = step, e.day = 1;
        index.lines.push_back({at, IndexLine::kEntry, e, "", ""});
    };
    told(1, Entry::kVisit, 0), told(3, Entry::kPlan, 3), told(3, Entry::kBuild, 2);
    index.lines.push_back({3, IndexLine::kPlace, {}, "step_3.sav", "1 2\tthree\tfour"});
    told(5, Entry::kVisit, 4);
    const std::string text = index.Text();
    IndexFile read;
    CHECK(read.Read(text) && read.Text() == text && read.build == "one" && read.language == "ru" && !read.done && read.lines[3].memory == "1 2\tthree\tfour");
    CHECK(read.Read(text + "entry\tvis") && read.lines.size() == 5);
    CHECK(read.Read(text + IndexFile::End("")) && read.done && read.Reached(6) && !read.Reached(7));
    CHECK(read.Read(text + IndexFile::End("lost")) && !read.done && read.stopped == "lost" && read.Reached(4) && !read.Reached(5));
    CHECK(!read.Read("h3rep 13 one\nsteps 6\n"));

    std::vector<Segment> longer = line, other = line;
    longer[0].steps.push_back({}), longer.push_back({});
    longer[1].steps.resize(2);
    other[0].steps[3].input.x = 7;
    const std::vector<uint32_t> others = WayHashes(other, none);
    CHECK(index.Common(WayHashes(longer, none)) == 6 && index.Common(others) == 3 && index.Common({}) == 0);
    CHECK(WayHashes(line, [](const Segment&) { return std::string("a=1"); })[0] != index.way[0]);
    // The plan before step 3 is that way's own; the place and what was done before it stay.
    index.CutTo(3);
    CHECK(index.lines.size() == 3 && index.lines[1].entry.kind == Entry::kBuild && index.lines[2].kind == IndexLine::kPlace);
}

// No two rows of a day have one place: what one step brought is one row, the town won before what was got.
TEST(ReplayEntries_OnePlace) {
    std::vector<Entry> all;
    const auto add = [&](Entry::Kind kind, Entry::What what, int step, int turn, int hero, int player = -1) {
        Entry e = Made(kind, step, step, 1);
        e.what = what, e.turn = turn, e.hero = hero, e.player = player, e.text = std::to_string(all.size());
        all.push_back(e);
    };
    add(Entry::kOther, Entry::kRules, 0, 0, -1), add(Entry::kOther, Entry::kPrepared, 0, 0, 27);
    add(Entry::kMove, Entry::kWalk, 92, 0, 6), add(Entry::kVisit, Entry::kJoined, 98, 0, 6), add(Entry::kVisit, Entry::kTownGate, 98, 0, 6, 0);
    add(Entry::kVisit, Entry::kObject, 101, 0, 6), add(Entry::kOther, Entry::kLevel, 101, 0, 6);
    add(Entry::kBattle, Entry::kFight, 110, 0, 6), all.back().end = 120, all.back().won = 1;
    add(Entry::kRound, Entry::kNoIcon, 118, 0, -1), add(Entry::kOther, Entry::kLevel, 118, 0, 6), all.back().end = 120;
    add(Entry::kTurn, Entry::kFlag, 130, 1, -1, 2), add(Entry::kMove, Entry::kWalk, 130, 1, 9);  // an ally's
    add(Entry::kOther, Entry::kIncome, 130, 2, -1), add(Entry::kOther, Entry::kEvent, 130, 2, -1), add(Entry::kMove, Entry::kWalk, 130, 0, 6);
    CHECK(Unreachable(all, 1).empty());
    const std::vector<DayRow> rows = DayRows(all, 1);
    CHECK(rows.size() == 9);
    if (rows.size() != 9) return;
    CHECK(rows[0].entry == 0 && rows[1].entry == 1 && rows[2].from == 2 && rows[2].entry == 4 && rows[2].more == std::vector<int>{3});
    CHECK(rows[3].entry == 5 && rows[3].Has(6) && rows[4].entry == 7 && rows[5].entry == 9 && rows[6].Has(11) && rows[7].entry == 13 && rows[7].from == 12);
    CHECK((PlaceOf(all, 0) == EntryPlace{0, 0, EntryPlace::kBegins}) && (PlaceOf(all, 13) == EntryPlace{130, 0, EntryPlace::kBegins}));
}

// One hero's visit is over as another hero's walk begins at the same step: each has its own row, place and points.
TEST(ReplayEntries_TwoHeroes) {
    std::vector<Entry> all;
    const auto add = [&](Entry::Kind kind, Entry::What what, int step, int end, int hero, int spent = 0, int left = -1) {
        Entry e = Made(kind, step, end, 1);
        e.what = what, e.hero = hero, e.spent = spent, e.left = left, e.text = std::to_string(all.size());
        all.push_back(e);
    };
    add(Entry::kBattle, Entry::kFight, 17, 86, 27), all.back().won = 1;
    add(Entry::kVisit, Entry::kObject, 87, 87, 27, 2859, 0), add(Entry::kMove, Entry::kWalk, 87, 89, 6, 141, 1559);
    add(Entry::kVisit, Entry::kJoined, 90, 91, 6);
    // The visit told at the last step of the battle.
    add(Entry::kBattle, Entry::kFight, 100, 110, 27), all.back().won = 1;
    add(Entry::kVisit, Entry::kObject, 110, 110, 27, 20, 10), add(Entry::kMove, Entry::kWalk, 111, 111, 6, 100, 900);
    // What is one: a tavern's hero, one freed, an exchange with the one that came.
    add(Entry::kVisit, Entry::kObject, 120, 121, 6, 100, 800), add(Entry::kOther, Entry::kNewHero, 121, 121, 9);
    add(Entry::kMove, Entry::kWalk, 130, 131, 6, 50, 750), add(Entry::kOther, Entry::kFreed, 130, 131, 8), add(Entry::kVisit, Entry::kObject, 130, 131, 6, 50, 700);
    add(Entry::kMove, Entry::kWalk, 140, 141, 6, 60, 640), add(Entry::kExchange, Entry::kMeeting, 140, 142, 9, 7, 5), all.back().foeHero = 6;
    CHECK(Unreachable(all, 1).empty());
    const std::vector<DayRow> rows = DayRows(all, 1);
    CHECK(rows.size() == 8);
    if (rows.size() != 8) return;
    CHECK(rows[1].entry == 1 && rows[1].more.empty() && rows[2].from == 2 && rows[2].entry == 3 && rows[2].more.empty());
    CHECK((PlaceOf(all, 1) == EntryPlace{87, 0, EntryPlace::kBegins}) && (PlaceOf(all, 2) == EntryPlace{87}));
    CHECK(CurrentEntry(all, 87, 0, true, true) == 2 && BeginsAt(all, 87) == 1 && BeginsAt(all, 90) == -1);
    CHECK((PlaceOf(all, 5) == EntryPlace{111, 0, EntryPlace::kBegins}) && EntryAt(all, PlaceOf(all, 5)) == 5 && EntryAt(all, PlaceOf(all, 6)) == 6);
    CHECK(rows[4].entry == 5 && rows[4].more.empty() && rows[5].from == 6 && rows[5].entry == 7 && rows[5].Has(8));
    CHECK(rows[6].from == 9 && rows[6].entry == 11 && rows[6].Has(10) && rows[7].Has(12) && rows[7].Has(13));
    const auto points = [&](const DayRow& r) {
        std::vector<int> of;
        for (int i = 0; i < int(all.size()); ++i)
            if (r.Has(i)) of.push_back(i);
        const RowPoints p = PointsOf(all, of, r.entry);
        return std::pair{p.spent, p.left};
    };
    CHECK((points(rows[1]) == std::pair{2859, 0}) && (points(rows[2]) == std::pair{141, 1559}) && (points(rows[6]) == std::pair{100, 700}));
    CHECK((points(rows[7]) == std::pair{60, 640}));  // of one of the two that met
}

// Lost of a kind and as many got of its upgrade: upgraded; what is over was got or lost besides.
TEST(ReplayEntries_Upgrades) {
    const auto up = [](int type) { return type % 2 == 0 && type < 20 ? type + 1 : -1; };
    using Got = std::vector<Entry::Got>;
    const auto after = [&](Got got) {
        Entry e;
        e.got = std::move(got), e.FindUpgrades(up);
        return e.got;
    };
    constexpr int kT = Entry::kTroops, kU = Entry::kUpgraded;
    CHECK((after({{kT, 10, -1}, {kT, 11, 1}}) == Got{{kU, 10, 1}}));
    CHECK((after({{kT, 10, -5}, {kT, 11, 8}}) == Got{{kT, 11, 3}, {kU, 10, 5}}));  // some joined at the same visit
    CHECK((after({{kT, 2, -20}, {kT, 3, 20}, {kT, 4, -7}, {kT, 5, 7}, {kT, 6, -3}, {kT, 7, 3}, {Entry::kResource, 6, -900}}) == Got{{Entry::kResource, 6, -900}, {kU, 2, 20}, {kU, 4, 7}, {kU, 6, 3}}));
    CHECK((after({{kT, 10, -5}, {kT, 13, 5}, {kT, 30, 2}}) == Got{{kT, 10, -5}, {kT, 13, 5}, {kT, 30, 2}}));  // traded
    CHECK((after({{kT, 11, 4}, {kT, 10, 2}}) == Got{{kT, 11, 4}, {kT, 10, 2}}));                            // bought
}

// A town taken: the siege leads its row, the town's coming over to us and what is built in it stand in the same.
TEST(ReplayEntries_TownTaken) {
    std::vector<Entry> all{Made(Entry::kMove, 1, 1, 1), Made(Entry::kBattle, 2, 9, 1), Made(Entry::kVisit, 9, 9, 1), Made(Entry::kBuild, 11, 11, 1)};
    for (Entry& e : all) e.hero = 3, e.town = 4;
    all[0].town = all[3].hero = -1;
    all[0].what = Entry::kWalk, all[1].what = Entry::kSiege, all[1].won = 1, all[2].what = Entry::kTownGate, all[2].player = 0, all[3].what = Entry::kBuilding;
    const std::vector<DayRow> rows = DayRows(all, 1);
    CHECK(rows.size() == 1 && rows[0].from == 0 && rows[0].entry == 1 && rows[0].more == std::vector<int>({2, 3}));
    CHECK(Unreachable(all, 1).empty());
}

// A level is a row and a stop of its own after what gave it, in another player's turn too; how a battle was left is told by its words.
TEST(ReplayEntries_LevelsAndEnds) {
    std::vector<Entry> all;
    const auto add = [&](Entry::Kind kind, Entry::What what, int step, int end, int hero, int turn = 0) {
        Entry e = Made(kind, step, end, 1);
        e.what = what, e.hero = hero, e.turn = turn, e.text = std::to_string(all.size());
        all.push_back(e);
    };
    add(Entry::kBattle, Entry::kFight, 10, 20, 6), all.back().won = 1, all.back().results = 18;
    add(Entry::kOther, Entry::kLevel, 18, 20, 6);
    add(Entry::kMove, Entry::kWalk, 21, 22, 6);
    add(Entry::kTurn, Entry::kTurnOver, 23, 23, -1);
    add(Entry::kTurn, Entry::kFlag, 24, 24, -1, 1), all.back().player = 5;
    add(Entry::kBattle, Entry::kSiege, 24, 40, 6, 1), all.back().player = 5, all.back().won = 1, all.back().side = 1;
    add(Entry::kOther, Entry::kLevel, 36, 40, 6, 1), all.back().after = true, all.back().sub = 1, all.back().who = 26;
    CHECK(Unreachable(all, 1).empty());
    int levels = 0;
    for (const DayRow& r : DayRows(all, 1))
        if (all[size_t(r.entry)].what == Entry::kLevel) {
            ++levels;
            CHECK(r.more.empty() || all[size_t(r.more[0])].what == Entry::kFlag);
        } else {
            CHECK(!r.Has(1) && !r.Has(6));
        }
    CHECK(levels == 2);
    CHECK((PlaceOf(all, 1) == EntryPlace{20}) && (PlaceOf(all, 6) == EntryPlace{40}));

    Entry e = all[0];
    Entry back;
    std::vector<std::string> fields;
    std::istringstream line(EntryLine(e) + "\t.");
    for (std::string f; std::getline(line, f, '\t');) fields.push_back(f);
    fields.pop_back();
    CHECK(ReadEntry(fields, back) && back.results == 18);
    // A skill's level is what it is now, not so many more.
    e.Add(Entry::kPerk, 2, 1), e.Add(Entry::kPerk, 2, 2);
    CHECK(e.got.size() == 1 && e.got[0].count == 2);

    const auto text = [&](int won, int left) { return e.won = won, e.sub = left, std::string(EndOf(e).text ? EndOf(e).text : ""); };
    CHECK(text(-1, -1).empty() && text(1, -1) == "replay.battle.won" && text(0, -1) == "replay.battle.lost");
    CHECK(text(0, Entry::kFled) == "replay.battle.fled" && text(0, Entry::kSurrendered) == "replay.battle.surrendered");
    CHECK(text(1, Entry::kFled) == "replay.battle.foeFled" && text(1, Entry::kSurrendered) == "replay.battle.foeSurrendered");
}

// The list of a real recording, where one is given: H3_REPLAY_INDEX, its index.txt.
// A day's rows as text (H3_REPLAY_PRINT): the place, whose, what, the points, what it brought, the words, the text.
// The rows with things of two heroes: an exchange, a tavern's hired hero and the like only.
static bool OfTwo(const std::vector<Entry>& all, const DayRow& r) {
    int hero = -1;
    for (int i = 0; i < int(all.size()); ++i) {
        if (!r.Has(i) || all[size_t(i)].hero < 0) continue;
        if (hero >= 0 && all[size_t(i)].hero != hero) return true;
        hero = all[size_t(i)].hero;
    }
    return false;
}
static void PrintRows(const std::vector<Entry>& all, int day) {
    for (const DayRow& r : DayRows(all, day)) {
        const Entry& e = all[size_t(r.entry)];
        const EntryPlace at = PlaceOf(all, r.entry);
        std::printf("==%s day %d place %d.%d.%d kind %d what %d hero %d town %d words [%s]\n", OfTwo(all, r) ? "TWO" : "", day, at.step, at.turn, at.part, e.kind, e.what, e.hero, e.town, e.words.c_str());
        for (size_t i = 0; i < all.size(); ++i) {
            if (!r.Has(int(i))) continue;
            const Entry& o = all[i];
            std::string got;
            for (const Entry::Got& g : o.got) got += " " + std::to_string(g.what) + ":" + std::to_string(g.sub) + "x" + std::to_string(g.count);
            std::string text = o.text;
            std::replace(text.begin(), text.end(), Entry::kLine, '|');
            std::printf("   %d-%d h%d k%d w%d -%d (%d) {%s } %s <%s>\n", o.step, o.end, o.hero, o.kind, o.what, o.spent, o.left, got.c_str(), text.c_str(), o.reason.c_str());
        }
    }
}

TEST(ReplayEntries_IndexGiven) {
    const char* const path = std::getenv("H3_REPLAY_INDEX");
    if (!path) return;
    std::ifstream in(path, std::ios::binary);
    IndexFile index;
    CHECK(index.Read(std::string((std::istreambuf_iterator<char>(in)), {})));
    std::vector<Entry> all;
    int last = 0, rows = 0, two = 0;
    for (const IndexLine& l : index.lines)
        if (l.kind == IndexLine::kEntry) Tell(all, l.entry), last = std::max(last, l.entry.day);
    for (int day = 1; day <= last; ++day) {
        const std::string wrong = Unreachable(all, day);
        for (const DayRow& r : DayRows(all, day)) ++rows, two += OfTwo(all, r) ? 1 : 0;
        if (std::getenv("H3_REPLAY_PRINT")) PrintRows(all, day);
        if (!wrong.empty()) std::printf("day %d: %s\n", day, wrong.c_str());
        CHECK(wrong.empty());
    }
    std::printf("%d rows of %d days, %d with things of two heroes\n", rows, last, two);
}

// Seven stacks touched and eighteen artifacts changed, one of them taken off and put on again: only what is so in the end.
TEST(ReplayHolding_PutInOrder) {
    constexpr int kKinds = 7, kThings = 18, kSword = 200;
    Holding was;
    for (int i = 0; i < kKinds; ++i) was.slots.push_back({i, 10 + i});
    for (int i = 0; i < kThings; ++i) was.worn.push_back(i < kThings / 2 ? i : -1), was.artifacts[i] = 1;
    was.worn.push_back(kSword), was.artifacts[kSword] = 1;
    Holding is = was;
    std::rotate(is.slots.begin(), is.slots.begin() + 1, is.slots.end());
    for (int i = 0; i < kThings; ++i) is.worn[size_t(i)] = i < kThings / 2 ? -1 : i;
    is.worn.back() = -1;
    CHECK((OrderOf(was, is, {}).takenOff.size() == size_t(kThings / 2) + 1));
    is.worn.back() = kSword;
    const Order order = OrderOf(was, is, {});
    CHECK(order.stacks.size() == size_t(kKinds) && order.putOn.size() == size_t(kThings / 2) && order.takenOff.size() == size_t(kThings / 2));
    CHECK(std::find(order.putOn.begin(), order.putOn.end(), kSword) == order.putOn.end());
    CHECK((OrderOf(was, was, {}) == Order{}));
    // Another finger, the same ring.
    Holding ring{{}, {7, -1}, {{7, 1}}}, moved{{}, {-1, 7}, {{7, 1}}};
    CHECK((OrderOf(ring, moved, {}) == Order{}));
    // One stack in two, the other untouched.
    const Holding whole{{{3, 5}, {4, 2}, {-1, 0}}}, split{{{3, 4}, {4, 2}, {3, 1}}};
    const Order two = OrderOf(whole, split, {});
    CHECK((two.stacks.size() == 1 && two.stacks[0].first == 3 && two.stacks[0].second == std::vector<int32_t>{4, 1}));
    // Put together of two: neither taken off nor put on.
    const Holding parts{{}, {1, 2}, {{1, 1}, {2, 1}}}, made{{}, {9, -1}, {{9, 1}}};
    const ArtifactSets sets{{9, {1, 2}}};
    const Order assembled = OrderOf(parts, made, sets);
    CHECK((assembled.assembled == std::vector<int32_t>{9} && assembled.putOn.empty() && assembled.takenOff.empty()));
    CHECK((OrderOf(made, parts, sets).takenApart == std::vector<int32_t>{9}));
    Holding read;
    CHECK(ReadHolding(HoldingLine(was), read) && read.slots == was.slots && read.worn == was.worn && read.artifacts == was.artifacts);
}

// An exchange is the sum of it: five times one genie are five, there and back is nothing.
TEST(ReplayHolding_PassedOver) {
    using Got = Entry::Got;
    const Holding one{{{37, 1}, {5, 3}}, {}, {{1, 1}, {2, 1}}, {4}}, other{{{104, 1}, {5, 1}}, {}, {{8, 1}}, {}};
    CHECK((PassedOver(one, one, other, other, {}).empty()));
    const Holding one1{{{104, 1}, {5, 3}}, {}, {{1, 1}, {8, 1}}, {4}}, other1{{{37, 1}, {5, 1}}, {}, {{2, 1}}, {4}};
    CHECK((PassedOver(one, one1, other, other1, {}) == (std::vector<Got>{{Entry::kTroops, 104, 1}, {Entry::kArtifact, 8, 1}, {Entry::kTroops, 37, -1}, {Entry::kArtifact, 2, -1}, {Entry::kSpell, 4, -1}})));
    // The second part is given and the two are put together there.
    const ArtifactSets sets{{9, {1, 2}}};
    const Holding a{{}, {}, {{1, 1}}}, b{{}, {}, {{2, 1}}}, a1, b1{{}, {}, {{9, 1}}};
    CHECK((PassedOver(a, a1, b, b1, sets) == (std::vector<Got>{{Entry::kArtifact, 1, -1}})));
}

// An exchange, a hero put in order: a jump comes to the end, the arrows go over it once; one undone is no row.
TEST(ReplayEntries_AtTheEnd) {
    std::vector<Entry> all;
    const auto add = [&](Entry::Kind kind, Entry::What what, int step, int end, int hero, const char* text) {
        Entry e;
        e.kind = kind, e.what = what, e.step = step, e.end = end, e.day = 1, e.hero = hero, e.text = text;
        Tell(all, e);
    };
    add(Entry::kDay, Entry::kNoIcon, 0, 0, -1, "day");
    add(Entry::kVisit, Entry::kObject, 5, 6, 1, "visit");
    add(Entry::kMove, Entry::kWalk, 8, 9, 1, "walk");
    add(Entry::kExchange, Entry::kMeeting, 9, 15, 1, "exchange");
    add(Entry::kOther, Entry::kPrepared, 17, 20, 2, "prepared");
    add(Entry::kOther, Entry::kPrepared, 22, 25, 3, "");
    add(Entry::kVisit, Entry::kObject, 27, 28, 2, "visit 2");
    const std::vector<DayRow> rows = DayRows(all, 1);
    CHECK(rows.size() == 4);
    CHECK(((PlaceOf(all, rows[1].from) == EntryPlace{16, 0, EntryPlace::kBegins}) && (PlaceOf(all, rows[2].from) == EntryPlace{21, 0, EntryPlace::kBegins})));
    CHECK(rows[1].Has(EntryAt(all, PlaceOf(all, rows[1].from))) && Unreachable(all, 1).empty());
    CHECK(rows[1].Has(CurrentEntry(all, 8, 0, true, false)) && rows[1].Has(CurrentEntry(all, 12, 0, true, false)));
    CHECK(rows[2].Has(CurrentEntry(all, 16, 0, true, false)) && rows[3].Has(CurrentEntry(all, 22, 0, true, false)));
}

// Turns in which nothing is told are one row, the rest of a turn is its battle's, what was got in a dwelling is the dwelling's.
TEST(ReplayEntries_NoEmptyRows) {
    std::vector<Entry> all;
    const auto add = [&](Entry::Kind kind, Entry::What what, int step, int turn, int hero, int player, bool after = false) {
        Entry e;
        e.kind = kind, e.what = what, e.step = e.end = step, e.turn = turn, e.day = 1, e.hero = hero, e.player = player, e.after = after;
        e.text = std::to_string(all.size());
        all.push_back(e);
    };
    add(Entry::kVisit, Entry::kObject, 1, 0, 3, -1), add(Entry::kOther, Entry::kRecruited, 2, 0, 3, -1);
    add(Entry::kVisit, Entry::kObject, 3, 0, 3, -1), add(Entry::kOther, Entry::kNewHero, 4, 0, 5, -1);
    add(Entry::kVisit, Entry::kObject, 5, 0, 3, -1), add(Entry::kOther, Entry::kRecruited, 9, 0, 3, -1);  // elsewhere
    add(Entry::kTurn, Entry::kTurnOver, 10, 0, -1, -1);
    add(Entry::kTurn, Entry::kFlag, 11, 1, -1, 1), add(Entry::kTurn, Entry::kFlag, 11, 2, -1, 2);
    add(Entry::kBattle, Entry::kFight, 11, 2, 3, 2), add(Entry::kTurn, Entry::kFlag, 15, 0, -1, 2, true), add(Entry::kTurn, Entry::kFlag, 16, 1, -1, 3);
    std::vector<size_t> sizes;
    for (const DayRow& r : DayRows(all, 1)) sizes.push_back(r.more.size());
    CHECK((sizes == std::vector<size_t>{1, 1, 0, 0, 0, 1, 1, 0}));
    CHECK(Unreachable(all, 1).empty());
}

TEST(ReplayEntries_Commands) {
    CHECK(IsCommand("go x=135 y=58") && IsCommand("defend") && !IsCommand("go to the mill"));
    CHECK(IsUtf8("\xd0\x97") && IsUtf8("plain") && !IsUtf8("\xcf\xf0"));
}

// Each save loaded within a day tells the day again: a day is entered at its first mark.
TEST(ReplayEntries_DayTwice) {
    std::vector<Entry> all;
    const auto add = [&](Entry::Kind kind, int step, int day) {
        Entry e;
        e.kind = kind, e.step = step, e.day = day;
        all.push_back(e);
    };
    add(Entry::kDay, 0, 1), add(Entry::kMove, 2, 1), add(Entry::kDay, 5, 1), add(Entry::kMove, 6, 1);
    add(Entry::kDay, 9, 2), add(Entry::kMove, 10, 2), add(Entry::kDay, 12, 2), add(Entry::kMove, 13, 2), add(Entry::kDay, 20, 3);
    Days days;
    days.Make(all);
    CHECK((days.begins == std::vector<int>{0, 4, 8}));
    CHECK(days.Of(all, 1) == 0 && days.Of(all, 2) == 4 && days.Of(all, 3) == 8 && days.Of(all, 4) == -1);
    CHECK(days.Before(all, 13) == 4);
}

// The computers' turns are told at the step the player's next day begins with; after a load they are not counted.
TEST(ReplayEntries_CurrentAfterTurns) {
    std::vector<Entry> all;
    const auto add = [&](Entry::Kind kind, int step, int turn, int day, int end) {
        Entry e;
        e.kind = kind, e.step = step, e.turn = turn, e.day = day, e.end = end;
        all.push_back(e);
    };
    add(Entry::kDay, 0, 1, 1, 0), add(Entry::kMove, 1, 0, 1, 3), add(Entry::kTurn, 5, 1, 1, 5), add(Entry::kTurn, 5, 2, 1, 5);
    add(Entry::kDay, 5, 3, 2, 5), add(Entry::kOther, 5, 3, 2, 5), add(Entry::kMove, 5, 0, 2, 7), add(Entry::kMove, 8, 0, 2, 9);
    CHECK(CurrentEntry(all, 5, 0, true, false) == 6);
    CHECK(CurrentEntry(all, 5, 1, false, false) == 2);
}
