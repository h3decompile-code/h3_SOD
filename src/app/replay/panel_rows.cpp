// The viewer's panel: where its parts are and what its list and its time strip are made of.
#include <algorithm>
#include <climits>

#include "app/replay/panel_parts.h"
#include "app/replay/text_code.h"
#include "h3/combat/battle.h"
#include "h3/ui/combat/combat_results.h"
#include "h3/ui/combat/combat_window.h"
#include "h3/ui/layout.h"

namespace app::replay {

namespace {
constexpr int kHeadWidth = 316, kHeadHeight = 90, kPad = 10, kDaySign = 26, kSmallSign = 20;
constexpr int kNarrow = 304, kWide = 352, kWideFrom = 1200, kListPad = 6, kTitle = 28, kGap = 4, kEdge = 8;
constexpr int kBoxHeight = 158, kLossesHeight = 54, kEditHeight = 76;
constexpr int kFrame = 4;
constexpr int kRightPanel = 196;  // the adventure screen's own, which the list leaves free
constexpr int kDaysPerWeek = 7, kDaysPerMonth = 28;
constexpr int kTimeHeight = 16, kFightWidth = 18, kTurnWidth = 7;  // on the time's strip
// Two days are of different months, weeks (`length` days each).
bool Another(int day, int from, int length) { return (day - 1) / length != (from - 1) / length; }
}  // namespace

int Panel::ColumnOf(Size whole) {
    const int width = whole.w >= kWideFrom ? kWide : kNarrow;
    return whole.w - width >= h3::ui::ScreenLayout::kBaseW ? width : 0;
}

void Scroll::Keep() { top = std::max(0, std::min(top, all - seen)); }
Rect Scroll::Thumb() const {
    constexpr int kShortest = 18;
    if (all <= seen) return bar;
    const int h = std::max(kShortest, bar.h * seen / all);
    return {bar.x, bar.y + int(int64_t(bar.h - h) * top / (all - seen)), bar.w, h};
}

int Panel::Parts::DayShown() const {
    const auto& d = app.state.game.date;
    return (int(d.month) - 1) * kDaysPerMonth + (int(d.week) - 1) * kDaysPerWeek + int(d.day);
}
int Panel::Parts::DayFrom() const {
    const int begins = player.DayStarts().Of(player.Entries(), DayShown());
    return begins >= 0 ? At(begins).step : 0;
}
int Panel::Parts::CurrentRound() const {
    int round = -1;
    for (int i = battle + 1, last = BattleEnd(player.Entries(), battle); battle >= 0 && i <= CurrentRow() && i < last; ++i)
        if (At(i).kind == Entry::kRound) round = At(i).round;
    return round;
}
int Panel::Parts::LastDay() const {
    int last = DayShown();
    const std::vector<int>& starts = player.DayStarts().begins;
    return starts.empty() ? last : std::max(last, At(starts.back()).day);
}
int Panel::Parts::DaysTo(int by) const {
    int day = DayShown() + by;
    if (by > 0 && DayShown() == LastDay()) return -1;
    day = std::min(day, LastDay());
    int best = -1;
    for (const int i : player.DayStarts().begins)
        if (const int d = At(i).day; d < DayShown() == by < 0 && d != DayShown() && Another(d, DayShown(), std::abs(by)) &&
                                     (best < 0 || std::abs(d - day) < std::abs(At(best).day - day)))
            best = i;
    return best < 0 ? -1 : At(best).day;
}

bool Panel::Parts::CanRun(Command c) const {
    if (player.Jumping()) return false;
    if (c == Command::kPlay && player.Playing()) return true;
    return !player.Ended() && player.What() != Player::Trouble::kLost;
}

int Panel::Parts::Here() const {
    return player.AtNextStep() ? Entry::OrderOf(player.StepNow(), 0)
                               : Entry::OrderOf(player.StepNow(), player.TurnNow() ? player.TurnNow() : Entry::kGoesOn);
}

// The row of the list before (-1) or after (1) the current one; -1: none known.
int Panel::Parts::Listed(int way) const {
    const int current = CurrentRow();
    int best = -1;
    std::vector<Row> whole;
    if (battle >= 0) BattleRows(current, true, whole);
    for (const Row& r : battle >= 0 ? whole : rows) {
        const Entry& e = At(r.from);
        if ((battle >= 0 && e.kind == Entry::kRound)) continue;
        // In another player's turn the places are those of its parts.
        // So too before the day's first step, where what the day began with is marked.
        const auto begins = [&](int i) { return PlaceOf(player.Entries(), i).part == EntryPlace::kBegins; };
        const bool here = current >= 0 && (current == headed || !player.AtNextStep() || (begins(current) && PlaceOf(player.Entries(), current).step == player.StepNow()));
        const EntryPlace at = PlaceOf(player.Entries(), r.from);
        // It is under way, and a jump comes to its end.
        if (way > 0 && r.Has(current) && at.part == EntryPlace::kBegins && at.step > player.StepNow()) return r.from;
        const int order = at.turn && (e.turn || e.after) ? e.Order() : Entry::OrderOf(at.step, 0);
        if (way < 0 && r.from < current && (here ? !r.Has(current) : begins(r.from) || order < Here())) best = r.from;
        if (way > 0 && r.from > current && !r.Has(current) && (here || order > Here() || (e.after && order == Here()))) return r.from;
    }
    return best;
}

int Panel::Parts::DayFirst(int day) const {
    const auto& entries = player.Entries();
    const std::vector<DayRow> ofDay = DayRows(entries, day, player.DayStarts().Around(entries, day));
    return ofDay.empty() ? -1 : ofDay.front().from;
}

int Panel::Parts::OfDayBeside(int way) const {
    const auto& entries = player.Entries();
    for (int day = DayShown() + way; day > 0 && day <= LastDay(); day += way) {
        const std::vector<DayRow> ofDay = DayRows(entries, day, player.DayStarts().Around(entries, day));
        if (!ofDay.empty()) return way > 0 ? ofDay.front().from : ofDay.back().from;
    }
    return -1;
}

bool Row::Has(int i) const { return i == from || i == entry || std::find(more.begin(), more.end(), i) != more.end(); }

int Panel::Parts::BattleIn(const Row& row) const {
    for (const int i : row.All())
        if (At(i).kind == Entry::kBattle) return i;
    return -1;
}

std::vector<int> Row::All() const {
    std::vector<int> all{from};
    if (entry != from) all.push_back(entry);
    all.insert(all.end(), more.begin(), more.end());
    return all;
}

int Panel::Parts::CurrentRow() const {
    if (headed >= 0 && battle >= 0 && size_t(headed) < player.Entries().size() && !player.Playing() && player.IsAt(PlaceOf(player.Entries(), headed))) return headed;
    return player.Current(battle >= 0);
}

bool Panel::Parts::HasComment(int entry) const {
    const Entry& e = At(entry);
    if (!IsEmptyRemark(e.reason)) return true;
    if (entry > 0 && At(entry - 1).kind == Entry::kPlan && e.kind != Entry::kPlan) return true;  // the plan's first step
    const int next = entry + 1 < int(player.Entries().size()) ? At(entry + 1).step : INT_MAX;
    return std::any_of(player.Comments().begin(), player.Comments().end(), [&](const Player::Comment& c) {
        return c.step >= e.step && (c.step < next || c.step == e.step);
    });
}

bool Panel::Parts::Question(int entry) const { return At(entry).Asks(); }

int Panel::Parts::Comments(bool questions) const {
    return int(Marked(questions).size());
}

const std::vector<int>& Panel::Parts::Marked(bool questions) const {
    if (std::exchange(countedAt, player.Changes()) != player.Changes()) {
        commented.clear(), asking.clear();
        for (int i = 0; i < int(player.Entries().size()); ++i) {
            if (At(i).kind == Entry::kPlan || At(i).kind == Entry::kDay) continue;
            if (HasComment(i)) commented.push_back(i);
            if (Question(i)) asking.push_back(i);
        }
    }
    return questions ? asking : commented;
}

int Panel::Parts::CommentAfter(bool question) const {
    const std::vector<int>& all = Marked(question);
    if (all.empty()) return -1;
    const auto next = std::upper_bound(all.begin(), all.end(), std::max(0, CurrentRow()));
    return next == all.end() ? all.front() : *next;
}

bool Panel::OwnsPoint(int x, int y) const { return parts_->OnPanel(x, y); }
bool Panel::Parts::OnPanel(int x, int y) const {
    return std::any_of(shown.begin(), shown.end(), [&](const Rect& r) { return r.Has(x, y); });
}

// --- the places ---

// The combat's window is there: also before the battle itself runs, while its first messages are shown.
bool Panel::Parts::InCombat() const {
    if (app.battle) return !app.battle->field.hidden;
    for (const h3::ui::Window* w = app.wm ? app.wm->headWindow : nullptr; w; w = w->nextWindow)
        if (dynamic_cast<const h3::ui::CombatWindow*>(w)) return true;
    return false;
}

// What is open over the map or the battle, on the board; the list keeps off it.
Rect Panel::Parts::Opened(const h3::ui::Window** top) const {
    using h3::ui::Window;
    const Window* base = app.wm ? app.wm->headWindow : nullptr;
    for (const Window* w = base; w; w = w->nextWindow)
        if (dynamic_cast<const h3::ui::CombatWindow*>(w)) base = w;
    const Size whole{app.platform.Width(), app.platform.Height()};
    const h3::ui::ScreenLayout game;  // 800x600, in the middle
    Rect all;
    for (const Window* w = base ? base->nextWindow : nullptr; w; w = w->nextWindow) {
        const bool own = w->OwnCanvas() != h3::ui::Canvas::kWhole;
        const Rect r{app.platform.GameX() + w->x + (own ? (whole.w - game.w) / 2 : 0), w->y + (own ? (whole.h - game.h) / 2 : 0), w->width, w->height};
        const int right = std::max(all.Right(), r.Right()), bottom = std::max(all.Bottom(), r.Bottom());
        if (all.w) all.x = std::min(all.x, r.x), all.y = std::min(all.y, r.y);
        else all = r;
        all.w = right - all.x, all.h = bottom - all.y;
        if (top) *top = w;
    }
    return all;
}

void Panel::Parts::Arrange() {
    const Size whole = app.platform.Shown();
    const auto& entries = player.Entries();
    battle = InCombat() ? BattleOf(entries, player.Current()) : -1;
    // Its results are open: what comes is after it already.
    for (int i = player.Current(); InCombat() && !player.Tried() && battle < 0 && i >= 0; --i)
        if (At(i).kind == Entry::kBattle) {
            if (At(i).end >= player.StepNow() - 1) battle = i;
            break;
        }
    buttons.clear(), tips.clear(), flags.clear(), doors.clear(), shown.clear();
    left = std::max(0, std::min(left, whole.w - kHeadWidth)), up = std::max(0, std::min(up, whole.h - kHeadHeight));
    ArrangeHead();
    shown.push_back(head);
    constexpr int kTrialLine = 22;
    trial = player.Altered() || deafAt ? Rect{head.x, head.Bottom(), head.w, kTrialLine} : Rect{};
    if (trial.w) shown.push_back(trial);
    if (battle >= 0)
        MakeBattleTime();
    else
        MakeDayTime();
    PlaceTime();
    list = box = losses = edit = body = days = plate = {};
    ArrangeBody();
    if (choosing && battle < 0) ArrangeDays();
    ArrangePlate();
    ArrangeQuestion();
}

void Panel::Parts::ArrangeHead() {
    const bool idle = !player.Jumping(), fight = battle >= 0;
    head = {left, up, kHeadWidth, kHeadHeight};
    constexpr int kFirstLine = 7, kLineHeight = 20, kTimeLine = 31, kButtonLine = 52, kButtonHeight = 32, kCount = 62;
    constexpr int kCross = 22, kCrossSize = 12, kCrossRight = 3, kCrossTop = 4;  // the upper right corner, on the map and in a battle alike
    const Rect cross{head.Right() - kCross - kCrossRight, up + kCrossTop, kCross, kCross};
    buttons.push_back({Command::kLeave, cross, Sign::kClose, "", CoreGameText("replay.tip.leave"), true, 0, kCrossSize});
    date = {left + kPad, up + kFirstLine, cross.x - kGap - left - kPad, kLineHeight};
    dateParts = {};
    if (!fight) ArrangeDate();
    time = {left + kPad, up + kTimeLine, kHeadWidth - 2 * kPad - kCount, kTimeHeight};
    progress = {time.Right(), time.y - 2, kCount, kLineHeight};
    int x = left + kPad - 4;
    const auto sign = [&](Command c, Sign s, int w, int size, const char* tip, bool on) {
        buttons.push_back({c, {x, up + kButtonLine, w, kButtonHeight}, s, "", CoreGameText(tip), on, 0, size});
        x += w;
    };
    constexpr int kSize = 13, kPlaySize = 21, kFightSign = 22, kPlayRoom = 8, kSideSize = 15, kSideOut = 4;
    const int kSign = fight ? kFightSign : kDaySign;  // a battle has more of them
    if (fight) {
        sign(Command::kStart, Sign::kStart, kSign, kSize, "replay.tip.battleStart", idle);
        sign(Command::kRoundBack, Sign::kRoundBack, kSign, kSize, "replay.tip.roundBack", idle);
    } else {
        sign(Command::kStart, Sign::kStart, kSign, kSize, "replay.tip.dayStart", idle);
    }
    sign(Command::kBack, Sign::kBack, kSign, kSize, fight ? "replay.tip.actionBack" : "replay.tip.stepBack", idle);
    sign(Command::kPlay, player.GoesOn() ? Sign::kPause : Sign::kPlay, kSign + kPlayRoom, kPlaySize,
         player.GoesOn() ? "replay.pause" : "replay.play", CanRun(Command::kPlay));
    sign(Command::kNext, Sign::kNext, kSign, kSize, fight ? "replay.tip.actionNext" : "replay.tip.stepNext",
         CanRun(Command::kNext));
    if (fight) {
        sign(Command::kRoundNext, Sign::kRoundNext, kSign, kSize, "replay.tip.roundNext", CanRun(Command::kRoundNext));
        sign(Command::kEnd, Sign::kEnd, kSign, kSize, "replay.tip.battleEnd", CanRun(Command::kEnd));
    } else {
        sign(Command::kEnd, Sign::kEnd, kSign, kSize, "replay.tip.dayEnd", CanRun(Command::kEnd));
    }
    constexpr int kSpeedText = 28, kSpeedSign = 15;
    x += fight ? 0 : 8;
    sign(Command::kSlower, Sign::kLess, kSpeedSign, 10, "replay.tip.slower", player.Speed() > 0);
    speed = {x, up + kButtonLine, kSpeedText, kButtonHeight};
    x += kSpeedText;
    sign(Command::kFaster, Sign::kMore, kSpeedSign, 10, "replay.tip.faster", player.Speed() < Player::kSpeedCount - 1);
    // What is not the play's: at the right.
    x = head.Right() - kPad + kSideOut - 2 * kSmallSign - kGap;
    if (fight)
        ResultsOpen(false) ? sign(Command::kToMap, Sign::kExit, kSmallSign, kSideSize, "replay.tip.toMap", idle && BattleTold())
                           : sign(Command::kToResults, Sign::kExit, kSmallSign, kSideSize, "replay.tip.toResults", idle && BattleTold());
    else
        sign(Command::kReveal, Sign::kMap, kSmallSign, kSideSize, player.Reveal() ? "replay.tip.asPlayer" : "replay.tip.wholeMap", true);
    x += kGap;
    sign(Command::kPlayOn, Sign::kPlayOn, kSmallSign, 16, player.Over() ? "replay.tip.playOn.over" : "replay.tip.playOn",
         idle && !player.Over() && !player.Looking());
}

// "< Month 1 >  < Week 1 >  < Day 1 >": an arrow with nowhere to go is dim.
void Panel::Parts::ArrangeDate() {
    const auto& d = app.state.game.date;
    const std::string words[] = {CoreGameText("replay.month", {{"month", int(d.month)}}), CoreGameText("replay.week", {{"week", int(d.week)}}),
                                 CoreGameText("replay.weekday", {{"weekday", int(d.day)}})};
    constexpr struct {
        int days;
        const char *back, *next;
    } kSteps[] = {{kDaysPerMonth, "replay.tip.monthBack", "replay.tip.monthNext"},
                  {kDaysPerWeek, "replay.tip.weekBack", "replay.tip.weekNext"},
                  {1, "replay.tip.dayBack", "replay.tip.dayNext"}};
    constexpr int kArrow = 17, kArrowSign = 11, kRoom = 6;
    int all = 0;
    for (const std::string& w : words) all += 2 * kArrow + kRoom + small->StringWidth(w.c_str());
    constexpr int kMostBetween = 16;
    const int between = std::max(2, std::min(kMostBetween, (date.w - all) / 2));
    int x = date.x - 4;
    for (size_t i = 0; i < dateParts.size(); ++i) {
        const auto arrow = [&](int days, Sign s, const char* tip) {
            buttons.push_back({Command::kDays, {x, date.y, kArrow, date.h}, s, "", CoreGameText(tip),
                               !player.Jumping() && DaysTo(days) >= 0, days, kArrowSign});
            x += kArrow;
        };
        arrow(-kSteps[i].days, Sign::kLeft, kSteps[i].back);
        dateParts[i] = {{x, date.y, small->StringWidth(words[i].c_str()) + kRoom, date.h}, words[i]};
        tips.push_back({dateParts[i].first, CoreGameText("replay.tip.days")});
        x = dateParts[i].first.Right();
        arrow(kSteps[i].days, Sign::kRight, kSteps[i].next);
        x += between;
    }
}

// Until the list has come past it nobody knows where it ends.
bool Panel::Parts::BattleTold() const {
    return player.IndexReady() || (battle >= 0 && At(battle).end > At(battle).step) || (battle >= 0 && BattleEnd(player.Entries(), battle) < int(player.Entries().size()));
}

bool Panel::Parts::ResultsOpen(bool onTop) const {
    for (const h3::ui::Window* w = app.wm ? app.wm->headWindow : nullptr; w; w = w->nextWindow)
        if (dynamic_cast<const h3::ui::CombatResultsWindow*>(w)) return !onTop || !w->nextWindow;
    return false;
}

int Panel::Parts::ComingBattle() const {
    if (battle >= 0 || InCombat()) return -1;
    for (const Row& r : rows)
        if (r.current) return BattleIn(r);
    return -1;
}

// The list stands in its own column: beside the adventure screen's panel; in a battle over it, where nothing is.
void Panel::Parts::ArrangeBody() {
    const Size whole = app.platform.Shown();
    const bool fight = battle >= 0;
    int right = whole.w - (InCombat() ? kEdge : kRightPanel + kEdge);
    int top = kEdge;
    const auto sign = [&](Command c, Sign s, int x, int w, int size, const char* tip, bool on = true) {
        buttons.push_back({c, {x, top + 2, w, kTitle - 4}, s, "", CoreGameText(tip), on, 0, size});
    };
    const h3::ui::Window* window = nullptr;
    const Rect open = Opened(&window);
    if (window != openedWas) openedWas = window, overOpened = false;
    const bool narrow = whole.w < kWideFrom;
    crowded = false;
    if (open.w && !overOpened && !player.Compact() && !Beside()) {  // beside it, over the adventure screen's own panel if need be; else folded until it is closed
        const auto meets = [&](int end) { return end - (narrow ? kNarrow : kWide) < open.Right() && end > open.x; };
        // No farther than it has to.
        if (meets(right)) right = std::min(whole.w - kEdge, std::max(right, open.Right() + kGap + (narrow ? kNarrow : kWide)));
        crowded = meets(right);
    }
    if (Folded()) {
        if (player.Compact()) right = whole.w, top = 0;  // in the corner, over the game
        body = {right - kTitle, top, kTitle, kTitle};
        shown.push_back(body);
        return sign(Command::kFoldList, Sign::kSummary, body.x + 2, kTitle - 4, 14, "replay.tip.unfoldList");
    }
    MakeRows();
    constexpr int kBottomRoom = 58, kFewest = 3, kWideButton = 28;
    // In words under the list: into the battle that comes, or out of the one that is shown.
    const bool passage = fight || ComingBattle() >= 0, results = fight && ResultsOpen(false);
    const int fixed = kTitle + kUnderHead + kGap + kBoxHeight + (fight ? kLossesHeight + kGap : 0) + kGap;
    // As high as with every round unfolded: the way through the rows moves nothing.
    int all = int(rows.size());
    if (fight) {
        std::vector<Row> whole1;
        BattleRows(-1, true, whole1);
        all = int(whole1.size());
    }
    const bool beside = Beside();
    if (beside) top = 0, right = whole.w;
    const int room = std::max(kFewest * kRowHeight, whole.h - (beside ? kFrame : InCombat() ? kEdge : kBottomRoom) - top - fixed);
    const int height = (beside ? room / kRowHeight : std::min(room / kRowHeight, std::max(kFewest, all))) * kRowHeight;
    const int spare = beside ? room - height : 0;  // of a row: the words' under the list
    // The battle's window with HD's cards of the heroes beside it, in the middle of the picture: the list keeps off them where it can.
    constexpr int kBattleHalf = 536;
    const bool wide = whole.w >= kWideFrom && (!InCombat() || right - kWide >= whole.w / 2 + kBattleHalf);
    const int width = beside ? whole.w - app.platform.Width() : wide ? kWide : kNarrow;
    body = {right - width, top, width, fixed + height + spare + kFrame};
    shown.push_back(body);
    // The heading's signs, from the right.
    int x = body.Right() - kSmallSign - kListPad;
    sign(Command::kFoldList, Sign::kFold, x, kSmallSign, 12, "replay.tip.foldList");
    constexpr int kNumbered = 40;
    if (!fight && !(about.result + about.ask).empty())
        x -= kSmallSign + kGap, sign(Command::kSummary, Sign::kSummary, x, kSmallSign, 13, "replay.tip.summary");
    if (Comments(false)) {
        x -= kNumbered, sign(Command::kNextComment, Sign::kComment, x, kNumbered, 14, "replay.tip.nextComment");
        buttons.back().text = std::to_string(Comments(false));
    }
    if (Comments(true)) {
        x -= kNumbered, sign(Command::kNextQuestion, Sign::kQuestion, x, kNumbered, 15, "replay.tip.nextQuestion");
        buttons.back().text = std::to_string(Comments(true));
    }
    list = {body.x + kListPad, top + kTitle + kUnderHead, width - 2 * kListPad, height};
    box = {list.x, list.Bottom() + kGap, list.w, kBoxHeight + spare - (passage ? kWideButton + kGap : 0)};  // the wide button takes its place from the words
    if (fight) losses = {box.x, box.Bottom() + kGap, box.w, kLossesHeight};
    if (passage)
        buttons.push_back({!fight ? Command::kIntoBattle : results ? Command::kToMap : Command::kToResults, {box.x, body.Bottom() - kFrame - kWideButton - 2, box.w, kWideButton}, fight ? Sign::kExit : Sign::kSwords,
                           CoreGameText(!fight ? "replay.intoBattle" : results ? "replay.toMap" : "replay.toResults"), !fight ? "" : CoreGameText(results ? "replay.tip.toMap" : "replay.tip.toResults"), !player.Jumping() && (!fight || BattleTold())});
    if (editing) edit = {box.x, box.Bottom() - kEditHeight, box.w, kEditHeight};
    if (!editing)
        buttons.push_back({Command::kComment, {box.Right() - kScrollWidth - kSmallSign, box.y + 1, kSmallSign, kSmallSign},
                           Sign::kPencil, "", CoreGameText("replay.tip.comment"), !player.Jumping(), 0, 12});
    rowsAt.bar = {list.Right() - kScrollWidth, list.y, kScrollWidth, list.h};
    rowsAt.all = int(rows.size()), rowsAt.seen = std::max(1, list.h / kRowHeight);
    constexpr int kFromBottom = 2;  // the current row's place at the lowest: one more is seen under it
    const int middle = rowsAt.seen / 2;
    if (follow)
        for (int i = 0; i < int(rows.size()); ++i)
            if (const int off = i < rowsAt.top ? i - rowsAt.top : std::max(0, i - (rowsAt.top + rowsAt.seen - kFromBottom)); rows[size_t(i)].current && off)
                // Another list, or far away in it: into the middle; else no further than it takes.
                rowsAt.top = std::abs(off) > middle ? i - middle : rowsAt.top + off;
    rowsAt.Keep();
    const auto now = std::find_if(rows.begin(), rows.end(), [](const Row& r) { return r.current; });
    if (const int i = int(now - rows.begin()); now != rows.end() && !follow && (i < rowsAt.top || i >= rowsAt.top + rowsAt.seen)) {
        constexpr int kSignWidth = 44, kSignHeight = 20;  // back to the current row: up there or down there
        const bool above = i < rowsAt.top;
        buttons.push_back({Command::kFollow,
                           {list.x + (list.w - kSignWidth) / 2, above ? list.y + 2 : list.Bottom() - kSignHeight - 2, kSignWidth, kSignHeight},
                           above ? Sign::kUp : Sign::kDown, "", CoreGameText("replay.tip.follow"), true, 0, 12});
    }
    textAt.bar = {box.Right() - kScrollWidth, box.y, kScrollWidth, box.h};
}

// One month: four weeks of seven days, those of the recording bright.
void Panel::Parts::ArrangeDays() {
    constexpr int kCell = 36, kCellHeight = 26, kHeading = 24, kInner = 8, kArrow = 24;
    monthShown = std::max(0, std::min(monthShown, (LastDay() - 1) / kDaysPerMonth));
    days = {head.x, (trial.w ? trial : head).Bottom() + 2, kDaysPerWeek * kCell + 2 * kInner, kHeading + kDaysPerMonth / kDaysPerWeek * kCellHeight + 2 * kInner};
    shown.push_back(days);
    const auto arrow = [&](int by, Sign s, int x, const char* tip) {
        const int month = monthShown + by;
        buttons.push_back({Command::kMonth, {x, days.y + kInner - 2, kArrow, kHeading}, s, "", CoreGameText(tip),
                           month >= 0 && month * kDaysPerMonth < LastDay(), by, 12});
    };
    arrow(-1, Sign::kLeft, days.x + kInner, "replay.tip.calendarBack");
    arrow(1, Sign::kRight, days.Right() - kInner - kArrow, "replay.tip.calendarNext");
    const int x = days.x + kInner, y = days.y + kInner + kHeading;
    if (std::exchange(monthAt, player.Changes()) == player.Changes() && std::exchange(monthOf, monthShown) == monthShown && !dayCells.empty()) {
        for (int i = 0; i < kDaysPerMonth; ++i)
            dayCells[size_t(i)].at = {x + i % kDaysPerWeek * kCell, y + i / kDaysPerWeek * kCellHeight, kCell, kCellHeight};
        return;
    }
    monthOf = monthShown;
    dayCells.clear();
    for (int i = 0; i < kDaysPerMonth; ++i) {
        DayCell c;
        c.day = monthShown * kDaysPerMonth + i + 1;
        c.at = {x + i % kDaysPerWeek * kCell, y + i / kDaysPerWeek * kCellHeight, kCell, kCellHeight};
        dayCells.push_back(c);
    }
    const auto& entries = player.Entries();
    const int first = monthShown * kDaysPerMonth + 1;
    const int from = player.DayStarts().Around(entries, first).first, to = player.DayStarts().Around(entries, first + kDaysPerMonth - 1).second;
    for (int i = from; i < to; ++i) {
        const int cell = At(i).day - monthShown * kDaysPerMonth - 1;
        if (cell < 0 || cell >= kDaysPerMonth) continue;
        if (DayCell& c = dayCells[size_t(cell)]; At(i).kind == Entry::kDay && c.entry < 0) c.entry = i;  // the first: a save loaded within the day tells it again
        if (At(i).kind == Entry::kBattle) dayCells[size_t(cell)].fight = true;
    }
}

// In the middle, in the look of the game's own windows: the rewinding.
void Panel::Parts::ArrangePlate() {
    if (!player.Rewinding()) return;
    const Size whole = app.platform.Shown();
    constexpr int kPlateWidth = 380, kPlateHeight = 170, kPlateButton = 30, kStopWidth = 170;
    plate = {(whole.w - kPlateWidth) / 2, (whole.h - kPlateHeight) / 2, kPlateWidth, kPlateHeight};
    shown.push_back(plate);
    buttons.push_back({Command::kStopHere, {plate.x + (plate.w - kStopWidth) / 2, plate.Bottom() - kPlateButton - 26, kStopWidth, kPlateButton},
                       Sign::kPlay, CoreGameText("replay.rewinding.stop"), "", true});
}

void Panel::Parts::ArrangeQuestion() {
    ask = {};
    if (question.empty()) return;
    const Size whole = app.platform.Shown();
    constexpr int kAskWidth = 380, kAskHeight = 170, kAnswerWidth = 120, kAnswerHeight = 32, kApart = 24, kUnder = 28;  // over the plate of a jump
    ask = {(whole.w - kAskWidth) / 2, (whole.h - kAskHeight) / 2, kAskWidth, kAskHeight};
    shown.push_back(ask);
    for (int i = 0; i < 2; ++i) answers[i] = {ask.x + kAskWidth / 2 + (i ? kApart / 2 : -kApart / 2 - kAnswerWidth), ask.Bottom() - kAnswerHeight - kUnder, kAnswerWidth, kAnswerHeight};
}

// --- what is in them ---

bool Panel::Parts::Quiet(int round) const {
    const auto& entries = player.Entries();
    if (At(round).round < 0) return false;  // before the first
    for (int i = round + 1; i < int(entries.size()) && entries[size_t(i)].Inner(); ++i) {
        const Entry& e = At(i);
        if (e.kind == Entry::kRound) break;
        if (e.kind == Entry::kPlan) continue;
        constexpr int kTower = 149;  // it shoots by itself
        if (e.what != Entry::kNoIcon && e.what != Entry::kDefend && e.what != Entry::kWait && e.who != kTower) return false;
    }
    return true;
}

void Panel::Parts::MakeRows() {
    rows.clear();
    const auto& entries = player.Entries();
    const int current = CurrentRow();
    if (battle < 0) {
        for (const DayRow& r : DayRows(entries, DayShown(), player.DayStarts().Around(entries, DayShown()))) rows.push_back({r.entry, r.from, 1, false, r.Has(current), r.more});
        return;
    }
    BattleRows(current, false, rows);
}

const Panel::Parts::RowNumber& Panel::Parts::NumberOfRow() {
    const int current = CurrentRow();
    if (const std::tuple now{player.Changes(), current, battle, DayShown()}; std::exchange(numberOf, now) == now) return number;
    number = {};
    const auto& entries = player.Entries();
    const auto told = [&] { return player.IndexReady() || player.DayStarts().Of(entries, DayShown() + 1) >= 0; };
    if (battle >= 0 ? !BattleTold() : !told()) return number;
    std::vector<Row> all;
    if (battle >= 0) {
        BattleRows(current, true, all);
        std::erase_if(all, [&](const Row& r) { return At(r.from).kind == Entry::kRound; });
    } else {
        for (const DayRow& r : DayRows(entries, DayShown(), player.DayStarts().Around(entries, DayShown()))) all.push_back({r.entry, r.from, 1, false, r.Has(current), r.more});
    }
    number.of = int(all.size());
    for (int i = 0; i < number.of; ++i)
        if (all[size_t(i)].current || (current >= 0 && all[size_t(i)].from <= current)) number.row = i + 1;
    player.Told("row " + std::to_string(number.row) + " of " + std::to_string(number.of) + (battle >= 0 ? " in the battle" : " of day " + std::to_string(DayShown())));
    return number;
}

// A battle's list: of its rounds only the one it stands in is unfolded, or all of them (`whole`).
void Panel::Parts::BattleRows(int current, bool whole, std::vector<Row>& rows) const {
    const auto& entries = player.Entries();
    const int end = BattleEnd(entries, battle);
    int open = -1;  // the round the play stands in: the one unfolded
    for (int i = battle + 1; i < end && i <= std::max(current, battle + 1); ++i)
        if (At(i).kind == Entry::kRound) open = i;
    bool within = false;
    for (int i = battle + 1; i < end; ++i) {
        const Entry& e = At(i);
        if (e.kind == Entry::kPlan) continue;
        if (e.kind == Entry::kRound) {
            within = whole || i == open;
            const bool quiet = !within && Quiet(i);
            if (quiet && !rows.empty() && rows.back().quiet)
                ++rows.back().rounds;
            else
                rows.push_back({i, i, 1, quiet, i == current});
        } else if (within || open < 0) {
            // The same thing done by the same troops several times in a row: one line.
            const bool stands = e.what == Entry::kDefend || e.what == Entry::kWait;
            if (stands && !rows.empty() && !e.Told() && At(rows.back().entry).kind == Entry::kAction) {
                const Entry& before = At(rows.back().entry);
                if (before.what == e.what && before.side == e.side && before.who == e.who && !before.Told()) {
                    ++rows.back().rounds;
                    rows.back().current |= i == current;
                    continue;
                }
            }
            rows.push_back({i, i, 1, false, i == current});
        }
    }
}

void Panel::Parts::MakeDayTime() {
    parts.clear();
    const auto& entries = player.Entries();
    const int day = DayShown(), begins = player.DayStarts().Of(entries, day), next = player.DayStarts().Of(entries, day + 1);
    const int from = begins >= 0 ? At(begins).step : 0, to = next >= 0 ? At(next).step : player.StepCount();
    int s = from;
    const auto plain = [&](int end) {
        for (; s < end; ++s) parts.push_back({s, s + 1, -1, TimePart::kPlain});
    };
    // The battles and the other players' turns stand where they came; a battle is one step of the day.
    for (const int i : DayList(entries, day, player.DayStarts().Around(entries, day))) {
        const Entry& e = At(i);
        const bool turn = e.kind == Entry::kTurn && e.player >= 0;
        if (!turn && e.kind != Entry::kBattle) continue;
        plain(std::min(e.step, to));
        if (turn) {
            parts.push_back({s, s, i, TimePart::kTurn, 0});
            continue;
        }
        const int end = std::max(s, std::min(e.turn && e.end == e.step ? s : std::max(e.end, e.step + 1), to));
        parts.push_back({s, end, i, TimePart::kFight, 0});  // nothing long: fought without the player's part
        s = end;
    }
    plain(std::max(to, from + 1));
}

void Panel::Parts::MakeBattleTime() {
    parts.clear();
    const auto& entries = player.Entries();
    constexpr double kThin = 0.12;
    const int end = BattleEnd(entries, battle);
    for (int i = battle + 1; i < end; ++i) {
        if (At(i).kind != Entry::kRound) continue;
        const int step = PlaceOf(entries, i).step;
        if (!parts.empty()) parts.back().to = step;
        const bool quiet = Quiet(i);
        parts.push_back({step, step + 1, i, quiet ? TimePart::kQuiet : TimePart::kRound, quiet ? kThin : 1});
    }
    if (parts.empty())
        parts.push_back({At(battle).step, At(battle).end + 1, battle, TimePart::kRound});
    else
        parts.back().to = std::max(parts.back().to, At(battle).end);
}

void Panel::Parts::PlaceTime() {
    if (!time.w) return;
    const auto Fixed = [](const TimePart& p) { return p.weight ? 0 : p.kind == TimePart::kTurn ? kTurnWidth : kFightWidth; };
    double all = 0;
    int fixed = 0;
    for (const TimePart& p : parts) all += p.weight, fixed += Fixed(p);
    double at = time.x;
    const double unit = std::max(0, time.w - fixed) / std::max(1.0, all);
    for (TimePart& p : parts) {
        const double w = p.weight == 0 ? Fixed(p) : p.weight * unit;
        p.x = int(at + 0.5);
        at += w;
        p.w = int(at + 0.5) - p.x;
        if (p.kind == TimePart::kFight) {
            const Entry& e = At(p.entry);
            std::string words = std::string(e.hero >= 0 ? app.state.game.heroes[size_t(e.hero)].name : "") + ": " + FromUtf8(e.words);
            if (e.won >= 0) words += ", " + CoreGameText(EndOf(e).within);
            tips.push_back({{p.x, time.y, p.w, time.h}, words});
        }
        if ((p.kind == TimePart::kRound && p.entry != battle) || p.kind == TimePart::kTurn)
            tips.push_back({{p.x, time.y, p.w, time.h}, FromUtf8(At(p.entry).text)});
    }
}

int Panel::Parts::StepOfTime(int x) const {
    for (const TimePart& p : parts)
        if (x < p.x + p.w) return p.kind == TimePart::kFight ? p.from : p.from + (p.to - p.from) * (x - p.x) / std::max(1, p.w);
    return parts.empty() ? player.StepNow() : parts.back().to;
}
int Panel::Parts::XOfStep(int step) const {
    const int current = CurrentRow();
    for (const TimePart& p : parts)
        if (p.kind == TimePart::kTurn && p.entry == current) return p.x;
    for (const TimePart& p : parts)
        if (p.kind != TimePart::kTurn)
            if (step < p.to) return p.x + (p.kind == TimePart::kFight ? 0 : p.w * std::max(0, step - p.from) / std::max(1, p.to - p.from));
    return time.Right();
}

}  // namespace app::replay
