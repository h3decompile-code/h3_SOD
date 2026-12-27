// While the viewer stands and nobody touches it, the game goes on unseen to the rows of the day that would take long to reach, keeps the map there
// (battle_back.cpp) and comes back: a click on one of them then shows it at once. What the viewer sees and hears stays as it is; a move of the hand ends
// it, and what the hand did is done once the game is back.
// clang-format off
#include "app/win.h"
#include <mmsystem.h>  // timeGetTime
// clang-format on

#include <algorithm>
#include <utility>

#include "app/app.h"
#include "app/replay/player.h"

namespace app::replay {

namespace {
constexpr uint32_t kStill = 3000;     // ms without the viewer's hand: the game answers nothing while it is away
constexpr uint32_t kStillAgain = 15000;  // where the hand has met that already
constexpr int kNearEdge = 24;       // pixels
constexpr double kAtOnce = 120;   // ms: a way that needs no help
}

double Player::CostOfPlace(int step, int turn) const {
    constexpr double kPut = 60, kLoad = 300, kNoWay = 1e9;
    double cost = kNoWay;
    if (const auto kept = KeptMap(step, turn)) cost = kPut + CostOfWay(StepOf(kept), step);
    if (const std::optional<Checkpoint> c = CheckpointFor(step, turn)) cost = std::min(cost, kLoad + CostOfWay(c->step, step));
    return cost;
}

// The next of the day's rows from here on, then those before. Of the rows in one step - the turns after the player's own - the last: the way there keeps
// the others too. No step is looked at twice, whatever came of it.
const Entry* Player::RowToScout() const {
    const int day = Now().day, now = Entry::OrderOf(StepNow(), 0);
    const Entry *before = nullptr, *after = nullptr;
    for (const Entry& e : entries_) {
        if (e.day != day || e.round >= 0 || e.kind == Entry::kPlan || e.kind == Entry::kDay || e.step >= total_ || e.turn == Entry::kGoesOn || (e.step == StepNow() && !e.turn)) continue;
        if (scouted_.count(e.step)) continue;
        if (after && e.step != after->step) break;
        if (e.Order() <= now && before && e.step != before->step) continue;
        if (CostOfPlace(e.step, e.turn) <= kAtOnce) continue;
        (e.Order() > now ? after : before) = &e;
    }
    return after ? after : before;
}

bool Player::Scouts() {
    if (scouting_ != Scout::kNone || trouble_ != Trouble::kNone || ended_ || playing_ || child_ || leaving_ || leaveGame_ || looking_ || passing_ || options_.indexOnly || options_.newProcess || remake_ ||
        !shownOnce_ || monkeyLeft_ || !TrialUntouched() || !started_ || !notice_.empty())
        return false;
    if (timeGetTime() - handAt_ < (metAt_ == StepNow() ? kStillAgain : kStill) || CommandDue() || app_.SurfaceOutdated()) return false;
    const Size mouse = app_.platform.Mouse();  // at an edge the map scrolls, or may at any moment
    if (mouse.w < kNearEdge || mouse.h < kNearEdge || mouse.w >= app_.platform.Width() - kNearEdge || mouse.h >= app_.platform.Height() - kNearEdge) return false;
    const WaitPlace at = WhereItWaits(app_, battleWindows_);
    if (at.kind != 'M' || at.windows != 1 || !AtNextStep()) return false;
    const Entry* row = RowToScout();
    if (!row) return false;
    scouted_.insert(row->step);
    const int step = row->step, turn = row->turn;
    scouting_ = Scout::kLeaves;
    scoutAt_ = timeGetTime();
    handBack_ = 0;
    app_.platform.LendPointer(true);
    const auto go = [this, step, turn] {
        KeepMap(true);
        const std::shared_ptr<const Fight> here = KeptMap(StepNow(), 0);
        if (scoutEnds_ || !here || StepOf(here) != StepNow()) return ScoutIsBack();
        scoutFrom_ = here;
        scouting_ = Scout::kGoes;
        app_.soundHeld = true;
        app_.Log("replay: looks ahead at step " + std::to_string(step + 1));
        JumpTo(step, turn);
        if (!playing_) ScoutIsBack();  // it is there already
    };
    AfterQuietTrial(go);
    return true;
}

// It got there, or it is not to go on.
void Player::ScoutBack() {
    scoutEnds_ = true;
    if (scouting_ != Scout::kGoes || !app_.heroViewHooks.demobilizeCurrHero) return;  // a map is being opened: later
    scouting_ = Scout::kComesBack;
    trouble_ = Trouble::kNone, ended_ = over_ = false, endsAt_.clear();
    loadAgain_ = false;
    toPut_ = scoutFrom_;
    SetGoal({StepOf(scoutFrom_)});
    goOn_ = pauseNext_ = false;
    playing_ = leaveGame_ = true;
    SetMode(Mode::kAhead);
}

void Player::ScoutIsBack() {
    app_.viewer.way.clear();
    ShowComing();
    if (std::exchange(app_.viewer.redrawMap, false) && app_.redrawMapView) app_.redrawMapView();
    playing_ = false;
    SetMode(Mode::kShow);
    if (Platform& p = app_.platform; p.input) p.input->head = p.input->tail;
    app_.wm->UpdateFull(0, 0, app_.platform.Width(), app_.platform.Height());
    scouting_ = Scout::kNone;
    scoutEnds_ = false;
    scoutFrom_.reset();
    app_.soundHeld = false;
    notice_.clear();
    const uint32_t now = timeGetTime();
    app_.Log("replay: looked ahead for " + std::to_string(now - scoutAt_) + " ms" + (handBack_ ? ", the hand waited " + std::to_string(now - handBack_) : ""));
    // What the hand did meanwhile. The characters are made of the keys again.
    for (const auto& [msg, wp, lp] : std::exchange(scoutInput_, {}))
        if (msg != WM_CHAR && msg != WM_SYSCHAR) PostMessageA(static_cast<HWND>(app_.platform.Hwnd()), msg, WPARAM(wp), LPARAM(lp));
}

// True: nothing more is to be done at this place.
bool Player::ScoutArrived() {
    if (scouting_ == Scout::kNone) return false;
    if (scouting_ == Scout::kComesBack) return ScoutIsBack(), true;
    KeepMap(true);
    ScoutBack();
    return true;
}

// The game ended on the way: its loop is over, and only a saved game leads back.
bool Player::ScoutLost() {
    if (!scoutFrom_) return false;
    const int here = StepOf(scoutFrom_);
    toPut_.reset();
    if (const std::optional<Checkpoint> c = CheckpointFor(here, 0)) LoadAt(*c);
    leaveGame_ = false;
    scouting_ = Scout::kComesBack;
    SetGoal({here});
    return true;
}

bool Player::CommandDue() const { return !app_.platform.MeasuresPointer() && commandAt_ < commands_.size() && (!commandUntil_ || int32_t(timeGetTime() - commandUntil_) >= 0); }

// A message of the viewer's hand. True: it is kept for later.
bool Player::HandMoved(unsigned msg, uintptr_t wp, intptr_t lp) {
    if (msg == WM_SIZE) {  // the picture is to be made anew: nothing is looked for meanwhile
        handAt_ = timeGetTime();
        if (scouting_ != Scout::kNone) ScoutBack();
        return false;
    }
    const bool mouse = msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST, key = msg >= WM_KEYFIRST && msg <= WM_KEYLAST;
    if (!mouse && !key) return false;
    if (msg == WM_MOUSEMOVE && lp == handLay_) return false;  // Windows sends one also when nothing moved
    if (msg == WM_MOUSEMOVE) handLay_ = lp;
    handAt_ = timeGetTime();
    if (scouting_ == Scout::kNone) return false;
    if (!handBack_) handBack_ = handAt_, metAt_ = scoutFrom_ ? StepOf(scoutFrom_) : StepNow();
    if (msg == WM_MOUSEMOVE) {
        app_.platform.MoveKept();
        if (!scoutInput_.empty() && scoutInput_.back().msg == msg) scoutInput_.pop_back();  // as Windows keeps the last one only
    }
    scoutInput_.push_back({msg, wp, lp});
    ScoutBack();
    return true;
}

}  // namespace app::replay
