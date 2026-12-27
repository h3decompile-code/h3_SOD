#include "app/replay/entries.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <sstream>

namespace app::replay {

namespace {

constexpr const char* kKindWords[] = {"action", "day",   "turn",     "battle", "round", "plan",
                                      "move",   "visit", "exchange", "build",  "buy",   "other"};
static_assert(std::size(kKindWords) == Entry::kKinds);

// A field of a tab-separated line.
std::string Field(std::string s) {
    for (char& c : s)
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    return s;
}

// The numbers of a field, spaces or commas between them.
struct Numbers {
    const char* at;
    explicit Numbers(const std::string& s) : at(s.c_str()) {}
    bool Next(int& n) {
        while (*at == ' ' || *at == ',') ++at;
        char* end = nullptr;
        const long v = std::strtol(at, &end, 10);
        if (end == at) return false;
        n = int(v), at = end;
        return true;
    }
};

}  // namespace

bool Entry::Told() const { return !IsEmptyRemark(reason); }
bool Entry::Asks() const {
    constexpr const char* kQuestions[] = {"\xd0\x92\xd0\xbe\xd0\xbf\xd1\x80\xd0\xbe\xd1\x81:", "Question:"};  // the agent's mark
    return std::any_of(std::begin(kQuestions), std::end(kQuestions),
                       [this](const char* q) { return reason.find(q) != std::string::npos; });
}

void Entry::FindUpgrades(const std::function<int(int)>& upgradeOf) {
    for (size_t i = 0; i < got.size(); ++i) {
        const Got gone = got[i];
        if (gone.what != kTroops || gone.count >= 0) continue;
        const int to = upgradeOf(gone.sub);
        const auto come = std::find_if(got.begin(), got.end(), [&](const Got& g) { return g.what == kTroops && g.sub == to && g.count > 0; });
        if (to < 0 || come == got.end()) continue;
        const int count = std::min(-gone.count, come->count);
        come->count -= count, got[i].count += count;
        const bool allCome = !come->count, allGone = !got[i].count;
        std::erase_if(got, [&](const Got& g) { return g.what == kTroops && ((g.sub == to && allCome) || (g.sub == gone.sub && allGone)); });
        Add(kUpgraded, gone.sub, count);
        i = size_t(-1);  // from the first again: a creature can have been upgraded twice
    }
}

int PlanOf(const std::vector<Entry>& all, int entry) {
    for (int i = entry - 1; i >= 0 && all[size_t(i)].kind != Entry::kDay; --i)
        if (all[size_t(i)].kind == Entry::kPlan) return i;
    return -1;
}

std::string EntryLine(const Entry& e) {
    std::ostringstream f;
    f << "entry\t" << kKindWords[e.kind];
    for (const int n : {e.step, e.turn, e.end, e.day, e.round, e.hero, e.town, e.spent}) f << "\t" << n;
    f << "\t";
    for (const Entry::Cell& c : e.way) f << c.x << "," << c.y << "," << c.z << " ";
    f << "\t";
    for (const Entry::Got& g : e.got) f << g.what << "," << g.sub << "," << g.count << " ";
    f << "\t" << Field(e.text) << "\t" << Field(e.reason) << "\t";
    for (const int n : {int(e.what), e.part, e.sub, e.side, e.who, e.whom, e.damage, e.kills, e.lost, e.foe, e.foeHero,
                        e.won, e.left, e.player, e.foes, e.results})
        f << n << " ";
    f << (e.after ? 1 : 0) << "\t" << Field(e.words) << "\t" << Field(e.picture);
    return f.str();
}

bool ReadEntry(const std::vector<std::string>& f, Entry& e) {
    constexpr size_t kFields = 17;
    if (f.size() < kFields || f[0] != "entry") return false;
    size_t at = 1;
    const auto kind = std::find(std::begin(kKindWords), std::end(kKindWords), f[at++]);
    if (kind == std::end(kKindWords)) return false;
    e.kind = Entry::Kind(kind - std::begin(kKindWords));
    for (int* n : {&e.step, &e.turn, &e.end, &e.day, &e.round, &e.hero, &e.town, &e.spent})
        *n = std::atoi(f[at++].c_str());
    // By hand: an index has hundreds of thousands of these lines.
    Numbers way(f[at++]), got(f[at++]);
    for (Entry::Cell c; way.Next(c.x) && way.Next(c.y) && way.Next(c.z);) e.way.push_back(c);
    for (Entry::Got g; got.Next(g.what) && got.Next(g.sub) && got.Next(g.count);) e.got.push_back(g);
    e.text = f[at++];
    e.reason = f[at++];
    Numbers more(f[at++]);
    int what = 0;
    more.Next(what);
    if (what < 0 || what >= Entry::kIcons) return false;
    e.what = Entry::What(what);
    for (int* n : {&e.part, &e.sub, &e.side, &e.who, &e.whom, &e.damage, &e.kills, &e.lost, &e.foe, &e.foeHero, &e.won,
                   &e.left, &e.player, &e.foes, &e.results})
        more.Next(*n);
    int after = 0;
    more.Next(after);
    e.after = after != 0;
    e.words = f[at++];
    e.picture = f[at++];
    return true;
}

int CurrentEntry(const std::vector<Entry>& all, int step, int turns, bool waits, bool actions, int from) {
    int best = -1, began = from;  // the day
    for (size_t i = size_t(from); i < all.size(); ++i) {
        const Entry& e = all[i];
        if (waits && e.step == step && !e.turn && !e.Begins() && PlaceOf(all, int(i)) == EntryPlace{step, 0, EntryPlace::kBegins}) continue;  // another hero's, over before it
        if (waits && e.after && e.step == step) continue;  // told once this step is done
        // Once the player's own step waits, all the turns told at that step are over (after a load they are not counted).
        if (e.step > step || (e.step == step && e.turn > turns && !waits)) break;
        if (e.step == step && !e.turn && !waits) break;
        // What is told of a turn at the end of a piece and of the new day's first one, in the piece after it, has one place: the first is meant.
        if (e.kind == Entry::kDay && !waits && best >= 0 && all[size_t(best)].what == Entry::kFlag && all[size_t(best)].step == e.step && all[size_t(best)].turn == e.turn) continue;
        if (e.kind == Entry::kDay) best = -1, began = int(i);  // the day before is over
        if (e.kind == Entry::kPlan || e.kind == Entry::kDay || e.Undone() || e.what == Entry::kRules || (e.kind == Entry::kAction && !actions)) continue;
        // Several things of one step: the first of them is what comes; a round is the first thing done in it.
        const bool opens = e.kind == Entry::kAction && best >= 0 && all[size_t(best)].kind == Entry::kRound;
        if (waits && best >= 0 && !opens && e.step == step && !e.turn && all[size_t(best)].step == step &&
            !all[size_t(best)].turn)
            break;
        best = int(i);
    }
    if (!waits && (best < 0 || all[size_t(best)].turn)) return best;
    // What stands there is over (a battle's rounds with it): the next thing comes. So too while a step between the two is done (a window
    // closed, say; the one before `step` then): the mark would go back to the thing before for that moment.
    int whole = best;
    while (whole >= 0 && (all[size_t(whole)].kind == Entry::kRound || all[size_t(whole)].kind == Entry::kAction ||
                          all[size_t(whole)].kind == Entry::kPlan))
        --whole;
    if (whole >= 0 && all[size_t(whole)].end >= step - (waits ? 0 : 1)) return best;
    for (size_t i = size_t(best >= 0 ? best + 1 : began); i < all.size(); ++i)
        if (all[i].Listed() && all[i].kind != Entry::kPlan && all[i].what != Entry::kRules) return int(i);
    // Not known yet; a battle that is still fought is told to its end only later.
    return !waits || (whole >= 0 && all[size_t(whole)].kind == Entry::kBattle) ? best : -1;
}

EndWords EndOf(const Entry& battle) {
    if (battle.won < 0) return {};
    if (battle.won)
        return battle.sub == Entry::kFled         ? EndWords{"replay.battle.foeFled", "replay.row.foeFled"}
               : battle.sub == Entry::kSurrendered ? EndWords{"replay.battle.foeSurrendered", "replay.row.foeSurrendered"}
                                                   : EndWords{"replay.battle.won", "replay.row.won"};
    return battle.sub == Entry::kFled         ? EndWords{"replay.battle.fled", "replay.row.fled"}
           : battle.sub == Entry::kSurrendered ? EndWords{"replay.battle.surrendered", "replay.row.surrendered"}
                                               : EndWords{"replay.battle.lost", "replay.row.lost"};
}

// A battle that is still fought is told to its end only later.
static bool Within(const Entry& battle, const Entry& e) {
    return e.Inner() && (battle.won < 0 || e.step <= battle.end);
}

int BattleOf(const std::vector<Entry>& all, int entry) {
    const int from = entry;
    while (entry >= 0 && all[size_t(entry)].Inner()) --entry;
    if (entry < 0 || all[size_t(entry)].kind != Entry::kBattle) return -1;
    return entry == from || Within(all[size_t(entry)], all[size_t(from)]) ? entry : -1;
}

int BattleEnd(const std::vector<Entry>& all, int battle) {
    if (battle < 0) return 0;
    int to = battle + 1;
    while (to < int(all.size()) && Within(all[size_t(battle)], all[size_t(to)])) ++to;
    return to;
}

std::vector<int> DayList(const std::vector<Entry>& all, int day, std::pair<int, int> among) {
    std::vector<int> list;
    int battle = -1;
    for (int i = among.first; i < std::min(among.second, int(all.size())); ++i) {
        const Entry& e = all[size_t(i)];
        if (!e.Listed() || e.kind == Entry::kPlan) continue;
        if (!e.Inner()) battle = e.kind == Entry::kBattle ? i : -1;
        const bool within = battle >= 0 && Within(all[size_t(battle)], e);
        if (e.day == day && e.kind != Entry::kRound && !within) list.push_back(i);
    }
    return list;
}

// Something done in the town that was entered or where the thing before it was done.
static bool InTown(const Entry& town, const Entry& e) {
    const bool taken = town.kind == Entry::kBattle && town.what == Entry::kSiege && town.won == 1;
    if (e.town != town.town || e.turn != town.turn) return false;
    if (taken && e.what == Entry::kTownGate) return true;
    return e.DoneInTown() && (town.kind == Entry::kVisit || taken || town.DoneInTown());
}
// Of what one step brought the leading thing: a siege, a town or a building won, a battle, what was got.
static int Rank(const Entry& e) {
    if (e.kind == Entry::kTurn || e.what == Entry::kRules) return 0;
    if (e.Found()) return 1;  // what stood behind the guards and was passed at once is a part of it
    if (e.kind == Entry::kVisit && e.what == Entry::kTownGate) return e.player >= 0 ? 1 : 2;
    if (e.kind == Entry::kVisit && e.what == Entry::kObject) return 2;
    if (e.kind == Entry::kBattle) return e.what == Entry::kSiege ? 1 : 3;
    if (e.kind == Entry::kVisit || e.what == Entry::kEvent) return 4;
    return 5;
}
// A jump to one of them would come to the other.
static bool OnePlace(const std::vector<Entry>& all, int a, int b) {
    const EntryPlace at = PlaceOf(all, b);
    if (all[size_t(b)].after && at.turn && !at.part) return true;  // told while the battle before it was closed
    return PlaceOf(all, a) == at;
}
// What was got at the place just visited: troops hired in a dwelling, a hero in a tavern, a boat at a shipyard.
static bool GotThere(const Entry& visit, const Entry& last, const Entry& e) {
    return visit.kind == Entry::kVisit && visit.what == Entry::kObject && e.kind == Entry::kOther && !e.turn && !visit.turn && e.step <= last.end + 1 &&
           (e.what == Entry::kNewHero || (e.hero == visit.hero && (e.what == Entry::kRecruited || e.what == Entry::kBoat)));
}
// The others' turns one after another in which nothing is told, and what is left of one after its battle with us.
static bool OnlyTurns(const Entry& row, const Entry& e) {
    const auto flag = [](const Entry& o) { return o.kind == Entry::kTurn && o.what == Entry::kFlag; };
    return flag(e) && (flag(row) || (e.after && (row.kind == Entry::kBattle || row.what == Entry::kLevel)));
}
std::vector<DayRow> DayRows(const std::vector<Entry>& all, int day, std::pair<int, int> among) {
    std::vector<DayRow> rows;
    for (const int i : DayList(all, day, among)) {
        const Entry& e = all[size_t(i)];
        const bool reached = e.kind == Entry::kVisit || e.kind == Entry::kBattle || e.kind == Entry::kExchange ||
                             (e.kind == Entry::kOther && e.what == Entry::kEvent);
        DayRow* const row = rows.empty() ? nullptr : &rows.back();
        const Entry* const way = row ? &all[size_t(row->entry)] : nullptr;
        if (reached && way && way->kind == Entry::kMove && e.hero >= 0 && way->hero == e.hero && way->turn == e.turn && !e.after) {
            row->entry = i;
        } else if (way && (InTown(*way, e) || OnlyTurns(*way, e) || GotThere(*way, all[size_t(row->more.empty() ? row->entry : row->more.back())], e))) {
            row->more.push_back(i);
        } else if (row && (OnePlace(all, row->from, i) || OnePlace(all, row->entry, i) || (!row->more.empty() && OnePlace(all, row->more.back(), i)))) {
            if (Rank(e) < Rank(*way)) {
                if (row->entry != row->from) row->more.insert(row->more.begin(), row->entry);
                row->entry = i;
            } else {
                row->more.push_back(i);
            }
        } else {
            rows.push_back({i, i, {}});
        }
    }
    return rows;
}

// The parts of another player's turn that a jump counts.
static bool Counts(const Entry& e) { return e.kind == Entry::kTurn || e.kind == Entry::kBattle; }

// Things of two heroes that one place does not make one: not a hired or freed hero, an exchange, what was done in one town, the others' turns.
static bool Apart(const Entry& a, const Entry& b) {
    const auto whose = [](const Entry& e) { return e.hero >= 0 && !e.turn && !e.after && e.what != Entry::kNewHero && e.what != Entry::kFreed; };
    const auto meets = [](const Entry& e, const Entry& o) { return e.kind == Entry::kExchange && e.foeHero == o.hero; };
    return whose(a) && whose(b) && a.hero != b.hero && !meets(a, b) && !meets(b, a) && (a.town < 0 || a.town != b.town);
}

static EntryPlace OwnPlace(const std::vector<Entry>& all, int entry) {
    const Entry& e = all[size_t(entry)];
    // A round is told while the order before it is still being done: its beginning is where the first thing done in it waits to be done.
    if (e.kind == Entry::kRound) {
        size_t next = size_t(entry) + 1;
        while (next < all.size() && all[next].kind == Entry::kPlan) ++next;
        if (next < all.size() && all[next].Inner() && (e.round >= 0 || all[next].what != Entry::kBegun)) return PlaceOf(all, int(next));
    }
    if (e.kind == Entry::kAction && (e.after || e.turn)) return e.after ? EntryPlace{e.step + 1, Entry::kGoesOn, 0, e.part} : EntryPlace{e.step, e.turn, 0, e.part};
    if (e.Begins()) return {e.step, 0, EntryPlace::kBegins};
    if (e.AtItsEnd()) return {e.end + 1, 0, EntryPlace::kBegins};
    // The walk to one is a part of its row.
    if (e.kind == Entry::kMove && !e.turn && !e.after) {
        size_t next = size_t(entry) + 1;
        while (next < all.size() && (all[next].Inner() || all[next].Undone())) ++next;
        if (next < all.size() && all[next].kind == Entry::kExchange && (all[next].hero == e.hero || all[next].foeHero == e.hero) && all[next].AtItsEnd()) return OwnPlace(all, int(next));
    }
    // A level has its own window, also in another player's turn: what gave it is over by then.
    if (e.what == Entry::kLevel && e.end > e.step) return {e.end, 0, 0};
    // Told while the results of a battle were closed: once they are.
    if (!e.after && !e.turn && e.kind != Entry::kBattle && !e.Inner()) {
        int battle = entry - 1;
        while (battle >= 0 && (all[size_t(battle)].Inner() || (all[size_t(battle)].step == e.step && all[size_t(battle)].kind == Entry::kOther))) --battle;
        if (battle >= 0 && all[size_t(battle)].kind == Entry::kBattle && all[size_t(battle)].end == e.step && all[size_t(battle)].step < e.step) return {e.step + 1, 0, 0};
    }
    if (!e.after && !e.turn) return {e.step, 0, 0};
    int part = 0;
    for (int i = entry; i >= 0 && all[size_t(i)].step == e.step; --i) {
        const Entry& o = all[size_t(i)];
        part += Counts(o) && o.turn == e.turn && o.after == e.after ? 1 : 0;
    }
    // The first thing told at a turn is the turn itself.
    if (e.after) return {e.step + 1, Entry::kGoesOn, part};
    return {e.step, e.turn, part > 1 ? part : 0};
}

EntryPlace PlaceOf(const std::vector<Entry>& all, int entry) {
    EntryPlace at = OwnPlace(all, entry);
    const Entry& e = all[size_t(entry)];
    if (at.turn || at.part || at.action || e.hero < 0 || e.Inner()) return at;
    // Another hero's thing begins there: this one was over before the step.
    for (size_t i = size_t(entry) + 1; i < all.size() && all[i].step <= at.step; ++i)
        if (all[i].Listed() && !all[i].Inner() && Apart(e, all[i]) && OwnPlace(all, int(i)) == at) at.part = EntryPlace::kBegins;
    return at;
}

RowPoints PointsOf(const std::vector<Entry>& all, const std::vector<int>& row, int lead) {
    int hero = all[size_t(lead)].hero;
    RowPoints points;
    for (const int i : row) {
        const Entry& e = all[size_t(i)];
        if (hero < 0) hero = e.hero;
        if (e.hero != hero) continue;
        points.spent += e.spent;
        if (e.left >= 0) points.left = e.left;
    }
    return points;
}

int BeginsAt(const std::vector<Entry>& all, int step) {
    int best = -1;
    // One that ends there can have begun long before: the last thing told.
    const auto from = std::lower_bound(all.begin(), all.end(), step - 1, [](const Entry& e, int s) { return e.step < s; });
    for (auto i = from; i != all.begin() && (i - 1)->kind != Entry::kDay;) {
        --i;
        if (!i->Listed() || i->Inner()) continue;
        if (i->AtItsEnd() && i->end + 1 == step) best = int(i - all.begin());
        break;
    }
    // A thing told while a battle's results were closed has the place of the step after its own.
    for (auto i = from; i != all.end() && i->step <= step; ++i)
        if (const int at = int(i - all.begin()); i->Listed() && !i->Inner() && PlaceOf(all, at) == EntryPlace{step, 0, EntryPlace::kBegins}) best = at;
    return best;
}

int EntryAt(const std::vector<Entry>& all, const EntryPlace& at) {
    if (at.part == EntryPlace::kBegins) return BeginsAt(all, at.step);
    if (!at.turn) return CurrentEntry(all, at.step, 0, true, false);
    const bool after = at.turn == Entry::kGoesOn;
    int part = 0;
    for (size_t i = 0; i < all.size(); ++i) {
        const Entry& e = all[i];
        if (Counts(e) && e.after == after && (after ? e.step + 1 == at.step : e.step == at.step && e.turn == at.turn) && ++part == std::max(1, at.part)) return int(i);
    }
    return -1;
}

std::string Unreachable(const std::vector<Entry>& all, int day) {
    const std::vector<DayRow> rows = DayRows(all, day);
    const auto named = [&](const DayRow& r) { return std::to_string(all[size_t(r.from)].step) + "." + std::to_string(all[size_t(r.from)].turn) + " " + all[size_t(r.entry)].text; };
    std::vector<EntryPlace> places;
    for (const DayRow& r : rows) {
        const EntryPlace at = PlaceOf(all, r.from);
        if (const auto same = std::find(places.begin(), places.end(), at); same != places.end()) return "one place: " + named(rows[size_t(same - places.begin())]) + " / " + named(r);
        places.push_back(at);
        const int marked = EntryAt(all, at);
        if (!r.Has(marked)) return "not reached: " + named(r) + (marked < 0 ? "" : " / marked: " + all[size_t(marked)].text);
    }
    return "";
}

void Days::Make(const std::vector<Entry>& all) {
    begins.clear();
    for (size_t i = 0; i < all.size(); ++i)
        // A save loaded within a day tells the day again: it begins at the first.
        if (all[i].kind == Entry::kDay && (begins.empty() || all[i].day > all[size_t(begins.back())].day)) begins.push_back(int(i));
}

static auto DayAt(const std::vector<int>& begins, const std::vector<Entry>& all, int day) {
    return std::lower_bound(begins.begin(), begins.end(), day, [&](int i, int d) { return all[size_t(i)].day < d; });
}

int Days::Of(const std::vector<Entry>& all, int day) const {
    const auto at = DayAt(begins, all, day);
    return at != begins.end() && all[size_t(*at)].day == day ? *at : -1;
}

std::pair<int, int> Days::Around(const std::vector<Entry>& all, int day) const {
    const auto from = DayAt(begins, all, day - 1), to = DayAt(begins, all, day + 2);
    return {from == begins.begin() || from == begins.end() ? 0 : *from, to == begins.end() ? int(all.size()) : *to};
}

int Days::Before(const std::vector<Entry>& all, int step) const {
    const auto after = std::lower_bound(begins.begin(), begins.end(), step, [&](int i, int s) { return all[size_t(i)].step < s; });
    return after == begins.begin() ? 0 : *(after - 1);
}

bool IsCommand(const std::string& order) {
    std::istringstream in(order);
    std::string word;
    if (!(in >> word)) return true;
    const auto plain = [](char c) { return (c >= 'a' && c <= 'z') || c == '_'; };
    if (!std::all_of(word.begin(), word.end(), plain)) return false;
    while (in >> word)
        if (word.find('=') == std::string::npos) return false;
    return true;
}

bool IsEmptyRemark(const std::string& reason) {
    constexpr int kFewest = 3;
    std::istringstream in(reason);
    std::string word;
    int words = 0;
    while (words < kFewest && in >> word) ++words;
    return words < kFewest;
}

bool IsUtf8(const std::string& text) {
    constexpr unsigned kHigh = 0x80, kContinues = 0xc0;
    for (size_t i = 0; i < text.size();) {
        const unsigned c = uint8_t(text[i]);
        const size_t more = c < kHigh            ? 0
                            : (c & 0xe0) == 0xc0 ? 1
                            : (c & 0xf0) == 0xe0 ? 2
                            : (c & 0xf8) == 0xf0 ? 3
                                                 : 4;
        if (more == 4 || i + more >= text.size() + (more ? 0 : 1)) return false;
        for (size_t k = 1; k <= more; ++k)
            if ((uint8_t(text[i + k]) & kContinues) != kHigh) return false;
        i += more + 1;
    }
    return true;
}

}  // namespace app::replay
