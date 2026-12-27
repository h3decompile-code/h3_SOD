// The pause as a live game: wherever the recording waits for its player, the game's own loops run on with the viewer's mouse and keys, and all
// answers are those of play. "Play", a step or a row puts everything back as the recording has it. What only looked is put back in place; what
// changed the game is undone by a load or, in a battle, by the kept fight - the sums of the next step prove either.
//
// Nothing of it goes to the recording, to the test saves or settings: the viewer writes into a folder of its own (viewer_start.cpp).
#include "app/replay/player.h"

// clang-format off
#include "app/win.h"
#include <mmsystem.h>  // timeGetTime
// clang-format on

#include <algorithm>
#include <cstring>
#include <iterator>
#include <map>
#include <utility>

#include "app/app.h"
#include "app/replay/panel.h"
#include "h3/combat/battle.h"
#include "h3/content/text.h"
#include "h3/mod/options.h"
#include "h3/play/game_state.h"
#include "h3/ui/layout.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/screens/screen.h"
#include "h3/ui/screens/system_options.h"

namespace app::replay {

using h3::content::CoreGameText;

struct Player::Trial {
    WaitPlace place;
    uint64_t hash = 0, apart = 0;  // apart: HashApart
    uint32_t rng = 0;
    h3::Random shown;
    bool mobile = false;  // the current hero is off its cell, drawn in the view's middle
    View view;            // of the map
    bool hasView = false;
    std::vector<int32_t> config;
    std::map<std::string, std::string> options;
    int frame = 0, set = 0;  // the pointer's
    Size mouse;              // its place
    Size screen;             // the picture as the pause found it
    bool remade = false;     // it was made anew since: the view and the hero stand elsewhere, and only a load puts them back
    bool acted = false;      // something was pressed: more than the pointer and the right button
    bool changed = false;    // and the game is another now
    bool altered = false;    // by more than what looking round leaves
    bool ask = false;        // to be looked at when it waits again
    bool looked = false;     // the camera is the viewer's
    bool battleLeft = false;
    bool jumps = false;      // `then` goes elsewhere by itself
    uint32_t endAsked = 0;   // when `then` was first seen
    std::function<void()> then;
    bool quiet = false;  // left for a while, the viewer is not to see it (scout.cpp)
    // Another hero or town than the recorded player's is selected, the one of what comes: the game and its map from before that, and what is ours.
    std::shared_ptr<const h3::play::GameState> recorded;
    std::shared_ptr<const void> recordedMap;
    uint64_t chosenHash = 0, chosenApart = 0;
    View chosenAt;
    bool heard = false;      // the map's sounds and music are those of the one selected
    bool noChoice = false;   // it could not be done here
};

namespace {
std::vector<int32_t> ConfigOf(const App& app) {
    const auto& config = app.data.early.startup.prefs.config;
    std::vector<int32_t> words(sizeof config / sizeof(int32_t));
    std::memcpy(words.data(), &config, words.size() * sizeof(int32_t));
    return words;
}
bool HeroOffCell(const App& app) {
    const int32_t p = app.state.currentPlayer;
    if (p < 0 || size_t(p) >= app.state.game.players.size()) return false;
    const int hero = app.state.game.players[size_t(p)].currentHero;
    return hero >= 0 && size_t(hero) < app.state.game.heroes.size() && !app.state.game.heroes[size_t(hero)].isVisible;
}
}  // namespace

bool Player::TrialUntouched() const { 
    return trial_ && !trial_->looked && !trial_->changed && !trial_->then && !trial_->remade && trial_->screen.w == app_.platform.Width() && trial_->screen.h == app_.platform.Height();
}
void Player::AfterQuietTrial(std::function<void()> then) {
    AfterTrial(std::move(then));
    trial_->quiet = true;
}
bool Player::Stands() const { return (inWait_ || (trial_ && !trial_->then)) && !leaveGame_ && !Jumping(); }
// It waits: where the pause began, or elsewhere.
bool Player::AtPlace(bool own) const {
    const WaitPlace at = WhereItWaits(app_, battleWindows_);
    if (!at.kind) return false;
    return trial_ ? (at.Text() == trial_->place.Text()) == own : own;
}
bool Player::Tried() const { return trial_ && trial_->changed; }
bool Player::Altered() const { return trial_ && trial_->altered; }

uint64_t Player::HashApart() {
    uint64_t hash = 0;
    const int32_t player = app_.state.currentPlayer;
    if (player < 0 || size_t(player) >= app_.state.game.players.size() || !app_.withHeroOnCell) return GameStateHash(app_);
    app_.withHeroOnCell([&] {
        auto& p = app_.state.game.players[size_t(player)];
        const auto hero = p.currentHero;
        const auto town = p.currentTown;
        p.currentHero = -1, p.currentTown = -1;
        // A packed place has bits without a meaning; a save keeps what was in them, and a hero chosen and left again has them cleared.
        constexpr uint32_t kUnused = 0xfc00;
        std::vector<uint32_t> places;
        for (auto& h : app_.state.game.heroes) places.push_back(std::exchange(h.mixedPosition, h.mixedPosition & ~kUnused));
        hash = GameStateHash(app_);
        for (size_t i = 0; i < places.size(); ++i) app_.state.game.heroes[i].mixedPosition = places[i];
        p.currentHero = hero, p.currentTown = town;
    });
    return hash;
}

bool Player::CanTry() const {
    if (trial_ || looking_ || passing_ || child_ || playing_ || leaving_ || leaveGame_ || putBattle_ || options_.indexOnly || !shownOnce_) return false;
    if (readyAt_ < 0 && !ended_) return false;
    // A test's picture of the pause is taken first: the live game's map moves on.
    if (commandAt_ < commands_.size() && (commands_[commandAt_] == "index" || commands_[commandAt_].rfind("winshot ", 0) == 0)) return false;
    if (!app_.battle && !app_.heroViewHooks.demobilizeCurrHero) return false;  // no map is open
    const char kind = WhereItWaits(app_, battleWindows_).kind;
    return kind && kind != 'A';
}

void Player::BeginTrial() {
    if (!started_ && !ended_) BeginSegment(line_[size_t(segment_)].steps[size_t(step_)].rng);  // what is tried goes by the recorded numbers
    trial_ = std::make_shared<Trial>();
    restSince_ = timeGetTime();  // a jump to another row of the same step arrives nowhere
    Trial& t = *trial_;
    t.place = WhereItWaits(app_, battleWindows_);
    t.hash = GameStateHash(app_);
    t.apart = HashApart();
    t.rng = app_.state.game.rng.State();
    t.shown = shown_;
    t.mobile = HeroOffCell(app_);
    t.hasView = app_.viewer.view && app_.viewer.view(t.view.x, t.view.y, t.view.z);
    t.config = ConfigOf(app_);
    t.options = ModOptions();
    t.frame = app_.pointerFrame, t.set = app_.pointerSet;
    app_.viewer.keepWay = app_.viewer.noRoute = app_.viewer.redrawMap = true;
    lastReal_ = timeGetTime();
    Platform& p = app_.platform;
    p.ownKeysOnly = false;
    p.heldByScript = 0;
    t.mouse = p.Mouse();
    t.screen = {p.Width(), p.Height()};
    t.remade = app_.SurfaceOutdated();
    // The recorded click may have been at an edge, from which the map would scroll by itself.
    p.SetMouse(p.Width() / 2, p.Height() / 2);
    p.DrawPointerAtMouse();
    MouseFromHand();
    p.LendPointer(false);
}

void Player::MouseFromHand() {
    Platform& p = app_.platform;
    if (POINT at; !app_.opt.hidden && GetCursorPos(&at) && WindowFromPoint(at) == p.Hwnd()) {
        ScreenToClient(static_cast<HWND>(p.Hwnd()), &at);
        p.Receive(WM_MOUSEMOVE, 0, MAKELPARAM(at.x, at.y));
    }
}

void Player::SetCompact(bool on) {
    foldAt_ = timeGetTime();
    fold_ = on;
    FoldNow();
}

// The list goes or comes in one picture with the game at its new size. While the game is busy the old picture stays whole; a long computer's turn is not
// waited for: there the game's picture is shown at its old size beside the list until it waits.
void Player::FoldNow() {
    constexpr uint32_t kLongest = 1000;  // ms
    if (!fold_ || (!MayResize() && timeGetTime() - foldAt_ < kLongest)) return;
    if (!playing_) KeepPicture();  // until the pause has drawn what it shows by itself (ShowWhole)
    {
        const Platform::Hold whole(app_.platform);
        options_.compact = *std::exchange(fold_, std::nullopt);
        if (!FollowSize() && panel_) panel_->Fit();
        if (panel_) panel_->Draw();
    }
    app_.platform.Refresh();
}

// Where it waits, and between two pictures of a battle's animation, which may take seconds. (On the map a hero's walk holds the window.)
bool Player::MayResize() const { return (app_.ui.delaying && app_.viewer.overBattle) || WhereItWaits(app_, battleWindows_, true).kind; }

bool Player::FollowSize() {
    Platform& p = app_.platform;
    if (!app_.SurfaceOutdated() || !app_.resizeOpen || !MayResize()) return false;
    const uint64_t hash = trial_ && !trial_->ask ? GameStateHash(app_) : 0;
    const bool same = trial_ && !trial_->ask && hash == trial_->hash, chosen = trial_ && !trial_->ask && trial_->recorded && hash == trial_->chosenHash;
    const Size was{p.Width(), p.Height()};
    const h3::ui::ScreenLayout before = h3::ui::Layout();
    {
        const Platform::Hold whole(p);
        const auto resize = app_.resizeOpen;  // the old screen's goes with it
        if (!resize()) return false;
        if (panel_) panel_->Fit(), panel_->Touch();
        // What is kept of the map's view is its middle.
        const int dx = before.viewCX - h3::ui::Layout().viewCX, dy = before.viewCY - h3::ui::Layout().viewCY;
        const auto moved = [&](View& v) { v.x += dx, v.y += dy; };
        moved(restView_);
        if (viewWas_) moved(*viewWas_);
        fromX_ = -1;
        PointerBefore();
        if (trial_) {
            Trial& t = *trial_;
            moved(t.view);
            t.mouse = {t.mouse.w * p.Width() / was.w, t.mouse.h * p.Height() / was.h};
            t.screen = {p.Width(), p.Height()};
            MouseFromHand();
            if (chosen) t.chosenHash = GameStateHash(app_), t.chosenApart = HashApart();
            else if (same) t.hash = GameStateHash(app_), t.apart = HashApart();
            moved(t.chosenAt);
        } else {
            p.DrawPointerAt(fromX_, fromY_);
        }
        app_.viewer.framed = -1;  // the new screen shows the hero that is really selected
        if (!trial_ || !trial_->looked) comingAt_ = -1;  // what the row shows is found again
        app_.viewer.redrawMap = true;
    }
    p.Refresh();
    return true;
}

// The tests' random hand: moves, clicks of both buttons, the wheel and keys all over the game's picture, one every few pumps.
void Player::Monkey() {
    constexpr uint32_t kEvery = 25;  // ms
    if (!monkeyLeft_ || !trial_ || timeGetTime() - monkeyAt_ < kEvery) return;
    monkeyAt_ = timeGetTime();
    --monkeyLeft_;
    const auto any = [this](int n) { return int(monkey_() % unsigned(n)); };
    Platform& p = app_.platform;
    int x = 0, y = 0;
    const auto at = [&](unsigned msg, uintptr_t wp = 0) { p.Receive(msg, wp, MAKELPARAM(x, y)); };
    const auto place = [&] {
        for (int i = 0; i < 20; ++i) {  // not the panel's
            const int gx = p.GameX() + any(p.Width()), gy = p.GameY() + any(p.Height());
            p.ShownToClient(gx, gy, x, y);
            if (!panel_ || !panel_->OwnsPoint(gx, gy)) return;
        }
    };
    constexpr int kKinds = 12;
    const int kind = any(kKinds);
    if (std::exchange(monkeyRight_, false)) return at(WM_RBUTTONUP);
    if (kind < 6) {
        place();
        at(WM_MOUSEMOVE);
        if (kind < 1) return;
        at(WM_LBUTTONDOWN), at(WM_LBUTTONUP);
        if (kind == 5) at(WM_LBUTTONDOWN), at(WM_LBUTTONUP);
    } else if (kind < 8) {
        place();
        at(WM_MOUSEMOVE);
        at(WM_RBUTTONDOWN);
        monkeyRight_ = true;
    } else if (kind == 8) {
        at(WM_MOUSEWHEEL, uintptr_t(MAKEWPARAM(0, any(2) ? WHEEL_DELTA : -WHEEL_DELTA)));
    } else {
        // Letters and what windows are closed and walked in by; the viewer's own are not among them.
        constexpr int kKeys[] = {VK_ESCAPE, VK_ESCAPE, VK_ESCAPE, VK_RETURN, VK_RETURN, VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_TAB, VK_F1, VK_F5};
        const int which = any(int(std::size(kKeys)) + 26);
        const int key = which < int(std::size(kKeys)) ? kKeys[which] : 'A' + which - int(std::size(kKeys));
        const long lp = long(1 | (MapVirtualKeyA(unsigned(key), MAPVK_VK_TO_VSC) << 16));
        p.Receive(WM_KEYDOWN, uintptr_t(key), lp);
        p.Receive(WM_KEYUP, uintptr_t(key), long(unsigned(lp) | kKeyReleased));
    }
}

// `run` with the map as the recording left it, then it is again where the viewer has scrolled to: the recorded clicks go by the recording's view.
bool Player::WithRecordedView(const std::function<void()>& run) {
    Trial& t = *trial_;
    View users;
    const bool seen = t.hasView && app_.viewer.view(users.x, users.y, users.z), down = t.mobile && !HeroOffCell(app_);
    if (!PutViewBack()) return false;
    run();
    if (down && app_.heroViewHooks.demobilizeCurrHero) app_.heroViewHooks.demobilizeCurrHero();
    if (seen) app_.viewer.setView(users.x, users.y, users.z);
    return true;
}

// Whose the coming row is, hero or town, as the player could select him; none: nobody's, the recorded selection stays.
Player::Selected Player::ComingOne() const {
    const int current = Current();
    if (current < 0 || entries_[size_t(current)].turn) return {};
    const Entry& e = entries_[size_t(current)];
    const auto& g = app_.state.game;
    const auto& p = g.players[size_t(app_.state.currentPlayer)];
    const int count = std::clamp(int(p.heroCount), 0, int(std::size(p.heroes)));
    if (e.hero >= 0 && std::find(std::begin(p.heroes), std::begin(p.heroes) + count, e.hero) != std::begin(p.heroes) + count) return {e.hero, -1};
    if (e.town >= 0 && size_t(e.town) < g.towns.size() && g.towns[size_t(e.town)].owner == app_.state.currentPlayer) return {-1, e.town};
    return {};
}

bool Player::OtherSelected() const {
    const Selected one = ComingOne();
    const auto& p = app_.state.game.players[size_t(app_.state.currentPlayer)];
    return one.hero >= 0 ? p.currentHero != one.hero : one.town >= 0 && (p.currentHero >= 0 || p.currentTown != one.town);
}

// Before the view is moved, best of all: a hero put down on his cell and taken off it again may differ in bits without a meaning.
void Player::KeepRecorded() {
    Trial& t = *trial_;
    // The sum does not tell a hero on his cell from one taken off it, but what is kept must be the one the recording has.
    if (t.recorded || !app_.keepMap || HeroOffCell(app_) != t.mobile || GameStateHash(app_) != t.hash) return;
    const std::vector<Step>& steps = line_[size_t(segment_)].steps;
    if (!ended_ && !sinceLoad_ && steps[size_t(step_)].hasState && SameHash(steps[size_t(step_)].state)) KeepMap(true);
    t.recordedMap = app_.keepMap();
    if (t.recordedMap) t.recorded = std::make_shared<h3::play::GameState>(app_.state);
}

// What is drawn is what is: he is selected by the game's own way, so the pointer's days, the first click and "play on from here" are his. The recorded
// selection comes back before the recording goes on (PutRecorded).
void Player::ChooseComing() {
    Trial& t = *trial_;
    if (t.noChoice || !AtMap() || !app_.keepMap || !app_.viewer.select) return;
    const auto& p = app_.state.game.players[size_t(app_.state.currentPlayer)];
    const Selected one = ComingOne();
    const bool none = one.hero < 0 && one.town < 0;
    if (none ? !t.recorded : one.hero >= 0 ? p.currentHero == one.hero : p.currentHero < 0 && p.currentTown == one.town) {
        app_.viewer.framed = -1;
        return;
    }
    {
        const Platform::Hold hold(app_.platform);
        View now;
        const bool seen = app_.viewer.view(now.x, now.y, now.z);
        if (none) {
            PutRecorded();
        } else {
            if (!t.recorded) WithRecordedView([this] { KeepRecorded(); });
            const bool held = std::exchange(app_.soundHeld, !t.heard);
            const bool chosen = t.recorded && app_.viewer.select(one.hero, one.town);
            if (chosen && app_.viewer.mobilize && one.hero >= 0) app_.viewer.mobilize();
            app_.soundHeld = held;
            if (!chosen) {
                app_.Log("replay: the one of what comes cannot be selected here");
                t.noChoice = true;
                if (t.recorded) PutRecorded();
            }
        }
        if (seen && app_.viewer.scrolled) app_.viewer.scrolled(now.x, now.y, now.z);
        t.chosenAt = now;
        if (t.recorded) t.chosenHash = GameStateHash(app_), t.chosenApart = HashApart();
        if (!t.noChoice) app_.viewer.framed = -1;
        app_.state.game.rng.Seed(t.rng);
        shown_ = t.shown;
    }
    MapAgain();
}

// The game as it was before another was selected on this pause.
void Player::PutRecorded() {
    Trial& t = *trial_;
    const Platform::Hold hold(app_.platform);
    View now;
    app_.viewer.view(now.x, now.y, now.z);
    // Unheard, as the choice was: unless the viewer has been about, whose map has sounded meanwhile.
    const bool still = !t.heard && now.x == t.chosenAt.x && now.y == t.chosenAt.y && now.z == t.chosenAt.z;
    const bool held = std::exchange(app_.soundHeld, app_.soundHeld || still);
    app_.state = *t.recorded;
    app_.putMap(t.recordedMap.get());
    app_.soundHeld = held;
    app_.state.game.rng.Seed(t.rng);
    t.recorded.reset(), t.recordedMap.reset();
}

const h3::play::GameState& Player::RecordedGame() const { return trial_->recorded ? *trial_->recorded : app_.state; }
std::optional<Player::View> Player::RecordedView() const {
    if (trial_) return trial_->hasView ? std::optional(trial_->view) : std::nullopt;
    if (viewWas_) return viewWas_;
    View v;
    return app_.viewer.view && app_.viewer.view(v.x, v.y, v.z) ? std::optional(v) : std::nullopt;
}

void Player::HearChosen() {
    if (!trial_->recorded || std::exchange(trial_->heard, true)) return;
    if (app_.viewer.soundsHere) app_.viewer.soundsHere();
}

// Between two looks at the input the game waits nowhere for a moment, in a computer's turn for good; and what comes is shown a round after the pause begins.
bool Player::NotYetAtRest() {
    constexpr uint32_t kLongest = 600;  // ms
    if (trial_ && !trial_->looked && AtMap() && Current() >= 0 && comingAt_ != Current()) return true;
    if (WhereItWaits(app_, battleWindows_).kind || (restAsked_ && timeGetTime() - restAsked_ > kLongest)) return restAsked_ = 0, false;
    if (!restAsked_) restAsked_ = std::max(1u, unsigned(timeGetTime()));
    return true;
}

// The viewer's hand on the game. `acts`: it may change something.
void Player::TrialInput(bool acts) {
    if (!trial_) return;
    Trial& t = *trial_;
    if (!t.looked && !busy_) {
        busy_ = true;
        ChooseComing();
        busy_ = false;
    }
    t.looked = true;
    HearChosen();
    if (acts && !t.acted) {
        t.acted = true;
        // A place to come back to, as near as it gets.
        if (!ended_ && t.place.kind == 'B') {
            KeepBattle(true);
        } else if (!ended_ && t.place.kind == 'M' && t.place.windows == 1 && !sinceLoad_) {
            const Step& s = line_[size_t(segment_)].steps[size_t(step_)];
            if (s.hasState && GameStateHash(app_) == t.hash && SameHash(s.state)) WithRecordedView([this] { KeepMap(true); });
        }
    }
    if (acts) {
        t.ask = true;
        Frame(-1);
        if (std::exchange(app_.viewer.noRoute, false) || !app_.viewer.way.empty()) app_.viewer.way.clear(), app_.viewer.redrawMap = true;  // the map's own route from here on
    }
    if (panel_) panel_->Touch();
}

bool Player::AfterTrial(std::function<void()> then, bool jumps) {
    if (!trial_) return false;
    trial_->then = std::move(then);
    trial_->jumps = jumps;
    return true;
}

void Player::AtTrial() {
    if (!trial_->then) {
        FoldNow();
        if (app_.SurfaceOutdated()) FollowSize();
    }
    if (!trial_->then) Monkey(), RunCommands();  // the next command after the way back
    if (trial_ && app_.SurfaceOutdated()) trial_->remade = true;
    WatchChild();
    LookAfterIndex();
    if (!trial_ || app_.platform.quit) return;
    Trial& t = *trial_;
    NoteBattleWindows(app_, battleWindows_);
    if (InBattle(t.place.kind) && !app_.battle) t.battleLeft = true;
    if (leaving_ && !t.then) {  // with all that was done on the pause
        if (!WhereItWaits(app_, battleWindows_, true).kind) return;
        HearChosen();
        SayWay("played");
        trial_.reset();
        app_.viewer.keepWay = app_.viewer.noRoute = false;
        app_.viewer.way.clear();
        app_.viewer.framed = -1, app_.viewer.redrawMap = true;
        viewWas_.reset();
        comingAt_ = -1;
        return Detach();
    }
    if (t.then) {
        // Between two looks at the input the game waits nowhere for a moment: there the state would seem another and be loaded for nothing.
        constexpr uint32_t kToSettle = 300;  // ms
        if (!t.endAsked) t.endAsked = std::max(1u, unsigned(timeGetTime()));
        if (!WhereItWaits(app_, battleWindows_, true).kind && timeGetTime() - t.endAsked < kToSettle) return;
        busy_ = true;
        EndTrial();
        busy_ = false;
        return LeaveIfAsked();
    }
    const WaitPlace at = WhereItWaits(app_, battleWindows_);
    if (at.kind && t.ask) {
        t.ask = false;
        const uint64_t hash = GameStateHash(app_);
        const bool changed = at.Text() != t.place.Text() || (hash != t.hash && !(t.recorded && hash == t.chosenHash));
        const uint64_t apart = changed && !InBattle(t.place.kind) && !InBattle(at.kind) ? HashApart() : 0;
        const bool altered = changed && (InBattle(t.place.kind) || InBattle(at.kind) || (apart != t.apart && !(t.recorded && apart == t.chosenApart)));
        if ((changed != t.changed || altered != t.altered) && panel_) panel_->Touch();
        t.changed = changed, t.altered = altered;
    }
    busy_ = true;
    if (!t.looked) {
        if (!t.noChoice && !t.acted && AtMap() && comingAt_ != Current() && OtherSelected()) KeepRecorded();
        ShowComing(), ChooseComing();
    }
    if (app_.viewer.redrawMap && AtMap()) {
        app_.viewer.redrawMap = false;
        if (app_.redrawMapView) app_.redrawMapView(), app_.wm->UpdateFull(0, 0, app_.platform.Width(), app_.platform.Height());
    }
    busy_ = false;
    ShowWhole();
    if (panel_) panel_->Draw();
    Scouts();
}

// The map's view and the current hero in it as the pause found them; false: not to be had.
bool Player::PutViewBack() {
    Trial& t = *trial_;
    if (!t.hasView) return true;
    View now;
    app_.viewer.view(now.x, now.y, now.z);
    if (now.x != t.view.x || now.y != t.view.y || now.z != t.view.z) app_.viewer.setView(t.view.x, t.view.y, t.view.z);
    // A scroll put the current hero down on its cell.
    if (t.mobile && !HeroOffCell(app_) && app_.viewer.mobilize) app_.viewer.mobilize();
    return HeroOffCell(app_) == t.mobile;
}

// The state as it was at the pause, without a load: true when nothing but the look of things had changed.
bool Player::TrialUndone() {
    Trial& t = *trial_;
    if (t.remade || t.screen.w != app_.platform.Width() || t.screen.h != app_.platform.Height()) return false;
    if (WhereItWaits(app_, battleWindows_, true).Text() != t.place.Text()) return false;
    const bool map = t.place.kind == 'M' && t.place.windows == 1;
    if (t.acted && !map) return false;  // what an open window or a battle keeps of a press is in no sum
    if (map && t.recorded) {
        if (GameStateHash(app_) != t.chosenHash)
            if (const uint64_t apart = HashApart(); apart != t.apart && apart != t.chosenApart) return false;
        PutRecorded();
    } else if (map) {
        PutViewBack();
    }
    return GameStateHash(app_) == t.hash;
}

void Player::EndTrial() {
    // Where the recorded player's own selection and view come back, they are not to be seen: from what stands here to what comes in one change.
    if (!trial_->quiet && !hold_) KeepPicture();
    const bool undone = TrialUndone();
    const std::shared_ptr<Trial> t = std::exchange(trial_, nullptr);
    app_.viewer.keepWay = app_.viewer.noRoute = false;
    app_.viewer.redrawMap = true;
    std::copy(t->config.begin(), t->config.end(), reinterpret_cast<int32_t*>(&app_.data.early.startup.prefs.config));
    std::vector<std::string> lines;
    for (const auto& [option, value] : ModOptions())
        if (const auto was = t->options.find(option); was != t->options.end() && was->second != value) lines.push_back(option + "=" + was->second);
    if (!lines.empty()) app_.SetModOptions(lines);
    Platform& p = app_.platform;
    if (p.input) p.input->Flush();
    p.ownKeysOnly = true;
    p.heldByScript = 0;
    p.SetMouse(std::min(t->mouse.w, p.Width() - 1), std::min(t->mouse.h, p.Height() - 1));
    if (!t->quiet) {
        if (panel_) panel_->OwnPointer();  // first: there is one at every moment
        p.DrawPointerAt(fromX_, fromY_);
        app_.viewer.way.clear();
    }
    app_.viewer.framed = -1;  // the whole screen is drawn again, here or by the load
    comingAt_ = -1;
    viewWas_.reset();
    lastReal_ = timeGetTime();
    if (undone) {
        app_.state.game.rng.Seed(t->rng);
        shown_ = t->shown;
        app_.SetPointer(t->frame, t->set);
        if (readyAt_ >= 0) readyAt_ = now_;
        if (t->place.kind == 'M' && t->place.windows == 1 && !t->quiet) MapAgain();
        remaking_ = true;  // the pause goes on where the game waits: this can be a pump on the way there, from a question just closed, say
        t->then();
    } else {
        app_.Log("replay: back from the trial at step " + std::to_string(StepNow() + 1));
        dirty_ = true;
        battleGone_ = t->battleLeft;
        if (t->jumps) {
            t->then();
        } else {
            if (t->quiet) scouting_ = Scout::kNone, scoutEnds_ = false;  // looking ahead is given up
            JumpTo(StepNow(), 0, false);
            if (!t->quiet) afterArrive_ = std::move(t->then);
        }
        dirty_ = battleGone_ = false;
    }
    if (hold_) LetGo();
    if (!panel_) return;
    panel_->Touch();
    if (!t->quiet) panel_->OwnPointer();
}

void Player::TrialOver() {
    const std::shared_ptr<Trial> t = trial_;
    if (!t->then) t->then = [] {};
    t->battleLeft = true;
    EndTrial();
    leaveGame_ = false;  // its loop is over already
}

bool Player::Leaves(int command) {
    if (!trial_) return false;
    app_.Log("replay: the game is left in a trial by the command " + std::to_string(command));
    using h3::ui::screens::SystemOptionsWindow;
    const bool quits = command == SystemOptionsWindow::kQuit, loads = command == SystemOptionsWindow::kLoadGame;
    // The tests' random hand stays in the replay; what its last press asked for may come after it.
    constexpr uint32_t kItsLast = 2000;  // ms
    const bool random = monkeyLeft_ || (monkeyAt_ && timeGetTime() - monkeyAt_ < kItsLast);
    if (random || (!quits && !loads && command != SystemOptionsWindow::kMainMenu)) return NotInTrial("replay.trial.leave");
    AskToClose(quits, loads);
    return true;
}

bool Player::NotInTrial(const char* why) {
    if (!trial_) return false;
    app_.Log(std::string("replay: not in a trial: ") + why);
    h3::ui::screens::NormalDialogArgs a;
    a.text = CoreGameText(why), a.type = h3::ui::kMbOk;
    app_.VideoPause();
    app_.RunNormalDialog(a);
    app_.VideoResume();
    return true;
}

}  // namespace app::replay
