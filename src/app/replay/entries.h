#pragma once
// What the viewer's list is made of: the things that happened, in words, each with the place it begins at. The watcher
// makes them, viewer\index.txt keeps them, the panel shows those of one day.
#include <algorithm>
#include <cstdint>
#include <climits>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace app::replay {

struct Entry {
    enum Kind {
        kAction,    // one thing said by a battle's log: never in the list, only told beside it
        kDay,       // a day begins: the list's border
        kTurn,      // the player's turn ends, an ally's begins
        kBattle,    // one battle; its rounds are its own list
        kRound,     //
        kPlan,      // the player's thoughts
        kMove,      // a hero's walk, however many orders it took
        kVisit,     // an object of the map
        kExchange,  // between two heroes or a hero and a garrison
        kBuild,     //
        kBuy,       // troops bought in one town, however many windows it took
        kOther,
        kKinds
    } kind = kAction;
    // The icon of its row.
    enum What {
        kNoIcon,
        kWalk,  // in `got`: movement points
        kFight,
        kSiege,
        kTownGate,
        kMeeting,
        kObject,
        kArtifact,  // `sub`: which
        kResource,  // `sub`
        kTroops,    // `sub`: the creature
        kBuilding,
        kNewHero,
        kPrepared,  // a hero's (or a garrison's) troops, formation and artifacts put in order, nothing gained or lost
        kSpell,  // `sub`, or -1
        kThoughts,
        kTurnOver,
        kFlag,  // another player's turn
        kEvent,
        kCheat,
        kOption,  // changed settings that act on the game
        kLost,    // done by something no input repeats
        kRules,   // those the game was begun with, where they are not the usual ones
        // A stack's action in a battle.
        kStep,
        kStrike,
        kShot,
        kDefend,
        kWait,
        kWall,
        kHeal,
        kLeave,
        kSkill,  // `sub`: 0..3 the primary skills, 4 the experience
        // Done by the player outside the battles, each by its cause.
        kDismissed,  // a stack
        kUpgraded,   // in `got`: `sub` the creature before it, `count` how many
        kRecruited,  // outside the towns
        kMachine,
        kBoat,
        kBook,
        kTrade,
        kGift,  // `sub`: to whom
        kArtifactBought,
        kArtifactSold,
        kTroopsSold,
        kSacrifice,
        kLearned,
        kTransformed,
        kHeroDismissed,
        kDig,
        kSleep,  // `sub`: 1 sent to sleep, 0 woken
        kLevel,
        kGate,
        kGarrison,
        kTownGift,  // from a town's building to its visitor; `sub`: 1 the mage guild's spells
        kJoined,   // the map's monsters
        kFreed,    // a hero out of a prison
        kIncome,
        kChanged,  // something of the player's changed and nothing said why
        kPerk,     // only in `got`: a secondary skill, `sub` which, `count` its level now
        kPlaced,   // before the battle: a stack put elsewhere
        kBegun,    // the battle begins after that
        kWorn,     // only in `got`: an artifact, `sub` which, put on (1) or taken off (-1)
        kAnchor,   // out of a boat
        kIcons
    } what = kNoIcon;
    struct Cell {
        int x = 0, y = 0, z = 0;
    };
    int step = 0;  // the first step it belongs to
    int turn = 0;  // a computer's: which of the turns before that step (from 1)
    int end = 0;   // the last step it took
    int day = 0, round = -1;
    int hero = -1, town = -1;               // whose, where
    int spent = 0;                          // movement points
    int part = 0;   // a battle's action: which of those between two steps
    int sub = -1;   // of `what`
    int side = -1;  // a battle: the side of the recording's player; an action: the acting side
    // An action: the creatures (-1: a hero, a tower) and what it took from the other side and cost its own.
    int who = -1, whom = -1, damage = 0, kills = 0, lost = 0;
    // A battle: against whom, how it ended (-1: not known yet).
    int foe = -1, foeHero = -1, won = -1;
    int left = -1;    // the movement points after it; -1: it took none
    int player = -1;  // whose turn it is: another player's; a battle: who attacks us in it
    // It begins once the input of `step` is done: in another player's turn that goes on; an action of a battle: not what that input orders.
    bool after = false;
    std::string picture;  // the DEF of the map's object it is about
    // What it brought and what it cost (less than 0): kArtifact, kResource, kTroops, kSkill, which one, how many; 0: which one it was about.
    struct Got {
        int what = 0, sub = -1, count = 0;
        bool operator==(const Got&) const = default;
    };
    std::vector<Got> got;
    void Add(int thing, int which, int count) {
        if (!count) return;
        for (Got& g : got)
            if (g.what == thing && g.sub == which) return void(g.count = thing == kPerk ? count : g.count + count);
        got.push_back({thing, which, count});
    }
    // Troops lost of a kind and as many got of its upgrade: they were upgraded. `upgradeOf`: -1, no upgrade.
    void FindUpgrades(const std::function<int(int)>& upgradeOf);
    int results = -1;  // a battle: the step that waits with its results open; -1: none seen
    // How a battle ended, in `sub`: the side that lost it left it.
    enum Left { kFled = 1, kSurrendered };
    int foes = 0;  // a battle: how many of `foe`
    std::vector<Cell> way;                  // a walk's cells, the first is where it began
    std::string text, reason;               // UTF-8
    static constexpr char kLine = '\x1e';    // in `text`: what follows begins a line of its own
    std::string words;                      // one to three of them, for its row; UTF-8

    int Order() const { return OrderOf(step, turn); }
    // The turns before a step come before what is done at it, and before them the turn that still goes on.
    static constexpr int kGoesOn = -1;
    static int OrderOf(int step, int turn) {
        constexpr int kTurns = 64;
        return step * kTurns + (turn == kGoesOn ? 0 : turn ? turn : kTurns - 1);
    }
    // Things done one after another that are one row: what they are together; -1: each is a row of its own.
    static int Together(int what) {
        switch (what) {
        case kPrepared:
        case kDismissed:
        case kUpgraded:
        case kRecruited:
        case kMachine:
        case kTrade:
        case kGift:
        case kArtifactBought:
        case kArtifactSold:
        case kTroopsSold:
        case kLearned:
        case kLevel: return what;
        default: return -1;
        }
    }
    // Done in a town: a part of the town's row.
    bool DoneInTown() const {
        return town >= 0 && (kind == kBuild || kind == kBuy ||
                             (kind == kOther && what != kEvent && what != kChanged && what != kNewHero && what != kGate));
    }
    // The same thing told again with more in it: a walk that went on, a battle that is over.
    bool Same(const Entry& o) const {
        return kind == o.kind && step == o.step && turn == o.turn && round == o.round && hero == o.hero &&
               town == o.town && part == o.part &&
               (kind == kMove || kind == kAction || kind == kBuy || kind == kBattle || kind == kExchange || kind == kVisit ||
                what == kCheat || (Together(what) >= 0 && Together(what) == Together(o.what)) ||
                text == o.text);
    }
    // Told at the day's beginning, before the player does anything: its income, its events, the game's settings.
    bool Begins() const { return what == kRules || (kind == kOther && turn > 0 && hero < 0 && (what == kIncome || what == kEvent)); }
    // What a guarded place gave after its battle: a row of its own.
    bool Found() const { return kind == kVisit && part == kFound; }
    static constexpr int kFound = 1;
    // An exchange, a hero put in order: a jump comes to its end, with its window open and all in its new place.
    bool AtItsEnd() const { return (kind == kExchange || what == kPrepared) && !turn && !after; }
    // One that in the end changed nothing is told again without words: it is no row.
    bool Undone() const { return (kind == kExchange || what == kPrepared) && text.empty(); }
    bool Listed() const { return kind != kAction && kind != kDay && !Undone(); }
    bool Told() const;   // it has a remark worth reading
    bool Asks() const;   // the remark is a question to the reader
    // A piece of a battle's own list, or the player's thoughts in it.
    bool Inner() const { return kind == kRound || kind == kAction || kind == kPlan; }
};

// The index's line and back ("entry", tabs between the fields).
std::string EntryLine(const Entry& e);
bool ReadEntry(const std::vector<std::string>& fields, Entry& e);

// The entry the play stands in: what is about to happen while the game waits for the step `step` (`waits`), what
// happens now while it plays; `turns`: of those before that step, begun. -1: none. `actions`: a battle's single
// actions count too.
// `from`: where to begin to look, at a day's beginning.
int CurrentEntry(const std::vector<Entry>& all, int step, int turns, bool waits, bool actions, int from = 0);

// The entries where the days begin, in their order: with them nobody goes through the whole recording for one day.
struct Days {
    std::vector<int> begins;
    void Make(const std::vector<Entry>& all);
    int Of(const std::vector<Entry>& all, int day) const;  // where it begins; -1: not known
    // The entries that can be of that day: its own and those of the days beside it.
    std::pair<int, int> Around(const std::vector<Entry>& all, int day) const;
    int Before(const std::vector<Entry>& all, int step) const;  // the last one that begins before that step; 0: none
};

// The entries of the list for a day: what was done on the map, a battle as one of them.
std::vector<int> DayList(const std::vector<Entry>& all, int day, std::pair<int, int> among = {0, INT_MAX});

// A line of the day's list: an entry, with the walk that led to it when nothing lies between; a town with all that was
// done in it; all that one step brought: no two lines have one place.
struct DayRow {
    int entry = -1, from = -1;  // the first of its entries: the walk's, its own, or another that came at the same step
    std::vector<int> more;      // the rest: what was done in the town of `entry`, what came with it
    bool Has(int i) const { return i == entry || i == from || std::find(more.begin(), more.end(), i) != more.end(); }
};
std::vector<DayRow> DayRows(const std::vector<Entry>& all, int day, std::pair<int, int> among = {0, INT_MAX});

// Where an entry of another player's turn begins, for a jump: the step, the turn (or kGoesOn) and which of the things
// told at that place it is, from 1; 0: the place itself.
struct EntryPlace {
    // A `part`: the game waits for the step, and what was told before it is meant, not the step: what the day began with, another hero's
    // visit while the results of its battle were closed, an exchange whose window is still open.
    static constexpr int kBegins = -1;
    int step = 0, turn = 0, part = 0;
    int action = 0;  // of a battle that goes on at that place: this one of its actions (Entry::part)
    bool operator==(const EntryPlace&) const = default;
};
EntryPlace PlaceOf(const std::vector<Entry>& all, int entry);
// The movement points a row's own hero spent and had left (-1: it took none); another hero's of the same row are not counted.
struct RowPoints {
    int spent = 0, left = -1;
};
RowPoints PointsOf(const std::vector<Entry>& all, const std::vector<int>& row, int lead);
// What was told before the step `step` at its place (EntryPlace::kBegins); -1: nothing.
int BeginsAt(const std::vector<Entry>& all, int step);
// Two lines of one day with one place, or a line whose place marks another: "", or which; for the checks.
std::string Unreachable(const std::vector<Entry>& all, int day);
// The entry that is marked once a jump has come to a place.
int EntryAt(const std::vector<Entry>& all, const EntryPlace& at);

// How a battle ended, as texts: of its row's words and within them. {}: not known.
struct EndWords {
    const char *text = nullptr, *within = nullptr;
};
EndWords EndOf(const Entry& battle);

// The battle an entry is in: its own entry; -1: none.
int BattleOf(const std::vector<Entry>& all, int entry);

// A battle's rounds, actions and thoughts: the entries after its own one, up to `to` (not in it).
int BattleEnd(const std::vector<Entry>& all, int battle);

// The thoughts an entry was done with: the last ones told before it on its day; -1: none.
int PlanOf(const std::vector<Entry>& all, int entry);

// An agent's order that is a raw command ("go x=135 y=58", "defend"): nothing to show to a reader.
bool IsCommand(const std::string& order);

// A remark that tells nothing ("Read", "Yes, attack"): of less than three words.
bool IsEmptyRemark(const std::string& reason);

// Notes come from the game (its own letters) and from the agent's tools (UTF-8).
bool IsUtf8(const std::string& text);

}  // namespace app::replay
