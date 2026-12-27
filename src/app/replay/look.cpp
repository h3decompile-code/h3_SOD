// The pause: everything of the player's own can be looked at, nothing changes. At the map the viewer opens the windows
// itself, past the adventure's loop (App::Viewer); in a town, a battle or a window only the right click goes to the
// game. The state is kept before each look and compared after it.
#include "app/replay/player.h"

// clang-format off
#include "app/win.h"
#include <mmsystem.h>  // timeGetTime
// clang-format on

#include <algorithm>
#include <cstdlib>
#include <memory>

#include "app/app.h"
#include "app/replay/panel.h"
#include "h3/combat/battle.h"
#include "h3/play/game_state.h"
#include "h3/ui/layout.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/screens/screen.h"

namespace app::replay {

namespace {
constexpr uint32_t kEscapeEvery = 120;  // ms between the Escs that close what the viewer has opened
constexpr uint32_t kEdgeEvery = 45;     // the map's scroll at the picture's edge, ms a cell
constexpr int kEdge = 6;
constexpr long kEscapeKey = long(1 | (1 << 16));  // the Esc key's LPARAM
}  // namespace

bool Player::AtMap() const {
    if (atBattle_) return inWait_ && !looking_ && !passing_;
    const WaitPlace at = WhereItWaits(app_, battleWindows_);
    return (inWait_ || trial_) && !looking_ && !passing_ && at.kind == 'M' && at.windows == 1;
}

void Player::BeginLook() {
    keptState_ = std::make_unique<h3::play::GameState>(app_.state);
    keptHash_ = GameStateHash(app_);
    app_.platform.DrawPointerAtMouse();
}

void Player::EndLook() {
    if (!keptState_) return;
    if (GameStateHash(app_) != keptHash_) {
        app_.Log("replay: the look at step " + std::to_string(StepNow() + 1) + " changed the game: put back");
        app_.state = *keptState_;
    }
    // The hero screen draws from the generator, which is no part of the hash.
    app_.state.game.rng.Seed(keptState_->game.rng.State());
    keptState_.reset();
    if (app_.platform.input) app_.platform.input->Flush();  // an Esc too many is not the map's
    app_.platform.heldByScript = 0;
    if (!trial_) app_.platform.DrawPointerAt(fromX_, fromY_);  // in a trial the pointer is the viewer's
    if (panel_) panel_->Touch();
    if (panel_ && !trial_) panel_->OwnPointer();
}

void Player::Look(const std::function<void()>& show) {
    if (!AtMap() || !app_.viewer.redrawAll) return;
    const int frame = app_.pointerFrame, set = app_.pointerSet;
    BeginLook();
    looking_ = true;
    closeLook_ = false;
    lastReal_ = timeGetTime();
    const bool idle = app_.ui.idlePoll;  // the loop we stand in
    show();
    app_.ui.idlePoll = idle;
    looking_ = false;
    EndLook();
    app_.SetPointer(frame, set);
    MapAgain();
    if (const auto then = std::exchange(afterLook_, nullptr)) then();
}

// The screen after a look, as one picture: the game's own redraw knows neither the way that is shown nor that the current
// hero stands on its cell under a moved camera, and shown by itself it blinked.
void Player::MapAgain() {
    if (!app_.viewer.redrawAll) return;
    {
        const Platform::Hold hold(app_.platform);
        app_.viewer.redrawAll();
        if (app_.redrawMapView) app_.redrawMapView();
        if (app_.viewer.framed >= 0 && app_.viewer.showHero) app_.viewer.showHero(app_.viewer.framed);
    }
    app_.viewer.redrawMap = false;
    app_.wm->UpdateFull(0, 0, app_.platform.Width(), app_.platform.Height());
}

// The hero of what comes is drawn as the selected one: the recorded player selects it only with the first click of the step.
void Player::Frame(int hero) {
    if (std::exchange(app_.viewer.framed, hero) == hero || !app_.viewer.showHero || app_.battle) return;
    {
        const Platform::Hold hold(app_.platform);
        app_.viewer.showHero(hero);
    }
    app_.viewer.redrawMap = true;
}

int Player::Box(const std::string& text, int type) {
    if (looking_ || passing_ || (!inWait_ && !trial_) || Jumping()) return 0;
    const int frame = app_.pointerFrame, set = app_.pointerSet;
    const bool map = AtMap(), idle = app_.ui.idlePoll;
    BeginLook();
    looking_ = true, closeLook_ = false;
    lastReal_ = timeGetTime();
    h3::ui::screens::NormalDialogArgs a;
    a.text = text, a.type = type;
    app_.VideoPause();  // the results' film is drawn over everything while it runs
    const int answer = app_.RunNormalDialog(a);
    app_.VideoResume();
    app_.ui.idlePoll = idle;
    looking_ = false;
    EndLook();
    app_.SetPointer(frame, set);
    if (map) MapAgain();
    if (const auto then = std::exchange(afterLook_, nullptr)) then();
    return answer;
}
bool Player::Ask(const std::string& text) { return Box(text, h3::ui::kMbYesNo) == h3::ui::kReturnAccept; }
void Player::Say(const std::string& text) { Box(text, h3::ui::kMbOk); }

// What the viewer asked for while something is open: it is closed first.
bool Player::AfterLook(std::function<void()> then) {
    if (!looking_ && !passing_) return false;
    afterLook_ = std::move(then);
    closeLook_ = true;
    return true;
}

// A pump of a window the viewer looks at.
void Player::AtLook() {
    RunCommands();
    WatchChild();
    if (closeLook_ && looking_ && timeGetTime() - escapedAt_ > kEscapeEvery) {
        escapedAt_ = timeGetTime();
        app_.platform.Feed(WM_KEYDOWN, kEscapeKey);
        app_.platform.Feed(WM_KEYUP, long(unsigned(kEscapeKey) | kKeyReleased));
    }
    if (panel_) panel_->Draw();
    if (!passing_) return;
    // The right click's window is gone and the game waits where it did.
    const bool held = app_.platform.input && app_.platform.input->head != app_.platform.input->tail;
    if (held || rightDown_ || WhereItWaits(app_, battleWindows_).Text() != passedAt_) return;
    passing_ = false;
    EndLook();
    lastReal_ = timeGetTime();
    if (const auto then = std::exchange(afterLook_, nullptr)) then();
}

bool Player::RightPress(int x, int y) {
    if (looking_ || passing_) return rightDown_ = true, false;
    if (trial_) return TrialInput(false), false;
    if (!inWait_ || Jumping()) return true;
    if (AtMap()) {
        Look([&] { app_.viewer.glance(x, y); });
        return true;
    }
    const WaitPlace at = WhereItWaits(app_, battleWindows_);
    if (at.kind != 'T' && at.kind != 'B' && at.kind != 'W') return true;
    BeginLook();
    passedAt_ = at.Text();
    passing_ = rightDown_ = true;
    lastReal_ = timeGetTime();
    return false;  // the game's own
}

// A click on the paused map or its lists. A place in the lists: first shown, then opened.
void Player::Click(int x, int y) {
    if (!AtMap()) return;
    const App::Viewer::Own own = app_.viewer.own(x, y);
    if (own.hero < 0 && own.town < 0) return;
    const bool again = own.hero == clickedHero_ && own.town == clickedTown_;
    clickedHero_ = own.hero, clickedTown_ = own.town;
    if (own.listed && !again) return own.hero >= 0 ? ShowHero(own.hero) : ShowTown(own.town);
    if (own.hero >= 0)
        Look([&] { app_.LookAtHero(own.hero); });
    else
        Look([&] { app_.viewer.openTown(own.town); });
}

void Player::ShowCell(int x, int y, int z) {
    const h3::ui::ScreenLayout& l = h3::ui::Layout();
    MoveCamera(x - l.viewCX, y - l.viewCY, z);
}
void Player::ShowHero(int hero) {
    const auto& h = app_.state.game.heroes[size_t(hero)];
    ShowCell(h.x, h.y, h.z);
}
void Player::ShowTown(int town) {
    const auto& t = app_.state.game.towns[size_t(town)];
    ShowCell(t.x, t.y, t.z);
}

bool Player::Camera(int& x, int& y, int& z) const { return AtMap() && app_.viewer.look && app_.viewer.view(x, y, z); }

void Player::MoveCamera(int x, int y, int z) {
    View now;
    if (!Camera(now.x, now.y, now.z)) return;
    if (trial_) {  // the game's own scroll: its loop runs on from there
        const h3::ui::ScreenLayout& l = h3::ui::Layout();
        const auto& map = app_.state.game.map;
        const auto within = [](int v, int centre, int size) { return std::clamp(v, -centre, size - 1 - centre); };
        {
            const Platform::Hold hold(app_.platform);
            app_.viewer.scrolled(within(x, l.viewCX, map.scenario.mapWidth), within(y, l.viewCY, map.scenario.mapHeight), std::clamp(z, 0, int(map.map.body.underground)));
            if (app_.redrawMapView) app_.redrawMapView();
        }
        app_.viewer.redrawMap = false;
        return app_.wm->UpdateFull(0, 0, app_.platform.Width(), app_.platform.Height());
    }
    if (!viewWas_) viewWas_ = now;
    app_.viewer.look(x, y, z);
}

void Player::Scroll(int dx, int dy) {
    int x = 0, y = 0, z = 0;
    if (Camera(x, y, z)) MoveCamera(x + dx, y + dy, z);
}

// The mouse at an edge of the game's picture.
void Player::EdgeScroll() {
    if (timeGetTime() - scrolledAt_ < kEdgeEvery) return;
    const Platform& p = app_.platform;
    int x = mouseX_, y = mouseY_;
    if (!app_.opt.hidden) {
        POINT at;
        const HWND window = static_cast<HWND>(p.Hwnd());
        if (GetForegroundWindow() != p.TopWindow() || !GetCursorPos(&at) || WindowFromPoint(at) != window) return;
        ScreenToClient(window, &at);
        p.ClientToShown(at.x, at.y, x, y);
    }
    x -= p.GameX(), y -= p.GameY();
    if (x < 0 || y < 0 || x >= p.Width() || y >= p.Height()) return;
    const int dx = x < kEdge ? -1 : x >= p.Width() - kEdge ? 1 : 0, dy = y < kEdge ? -1 : y >= p.Height() - kEdge;
    if (!dx && !dy) return;
    scrolledAt_ = timeGetTime();
    Scroll(dx, dy);
}

void Player::CameraBack() {
    Frame(-1);
    const bool drawn = !app_.viewer.way.empty();
    app_.viewer.way.clear();
    if (viewWas_ && app_.viewer.setView) app_.viewer.setView(viewWas_->x, viewWas_->y, viewWas_->z);
    if ((viewWas_ || drawn) && app_.redrawMapView && !app_.battle) {
        app_.redrawMapView();
        app_.wm->UpdateFull(0, 0, app_.platform.Width(), app_.platform.Height());
    }
    viewWas_.reset();
    comingAt_ = -1;
}

int Player::Current(bool actions) const {
    if (beginsAt_ == StepNow() && AtNextStep())
        if (const int i = BeginsAt(entries_, beginsAt_); i >= 0) return i;
    // Asked for by every row that is drawn: looked for once for a place.
    Standing& s = standing_[actions];
    const bool acts = actions && !AtNextStep() && !ended_;
    const std::tuple at{changes_, StepNow(), turnsBegun_, AtNextStep(), acts ? toldAction_.action : 0};
    if (std::exchange(s.at, at) != at) {
        // At the end no step is to come: what is told there is what the last one did.
        s.entry = CurrentEntry(entries_, StepNow() + (StepNow() >= total_ ? 1 : 0), turnsBegun_, AtNextStep(), actions, DayStarts().Before(entries_, StepNow()));
        if (const int i = acts ? ActionNow(s.entry) : -1; i >= 0) s.entry = i;
        // While it plays the mark only goes on: between two steps nothing is said for a moment, and it would go back and return.
        const std::pair place{StepNow(), changes_};
        if (playing_ && mode_ == Mode::kShow && place.first >= s.shownAt.first && place.second == s.shownAt.second) s.entry = std::max(s.entry, s.shown);
        s.shown = s.entry, s.shownAt = place;
    }
    return Doing(s.entry);
}

// Of what one order in a battle brings with it - the order's own, then the others' - the one that is being done; `last`: the last of them.
int Player::ActionNow(int last) const {
    const int turn = turnsBegun_ ? turnsBegun_ : Entry::kGoesOn, here = StepNow();
    const bool told = toldAction_.action && toldAction_.step == here && toldAction_.turn == turn;
    int own = -1, i = last;
    for (; i >= 0 && entries_[size_t(i)].step >= here - 1; --i) {
        const Entry& e = entries_[size_t(i)];
        if (e.kind != Entry::kAction) continue;
        if (told && e.part == toldAction_.action && (e.after ? e.step + 1 == here && turn == Entry::kGoesOn : e.step == here && e.turn == turn)) return i;
        if (!e.after && !e.turn && e.step == here - 1) own = i;
    }
    if (told || own >= 0) return told ? -1 : own;
    return i >= 0 && entries_[size_t(i)].kind == Entry::kAction ? i : -1;  // the order brought nothing of its own: still what was before
}

// The cell of the map the orders of a hero from step `first` to `last`, or till something opens, end at: the one an order names, else the last click's. A
// click tells its place on the screen, so the view is followed: a hero that is selected or has walked stands in its middle. `way`: the cells that are
// walked meanwhile.
std::optional<Entry::Cell> Player::OrderedCell(int hero, int first, int last, const std::vector<Entry::Cell>& way) const {
    using h3::ui::ScreenLayout;
    constexpr int kFrame = 8;  // before the map's first cell
    const h3::play::GameState& game = trial_ ? RecordedGame() : app_.state;
    const auto& h = game.game.heroes[size_t(hero)];
    const bool selected = game.game.players[size_t(game.currentPlayer)].currentHero == hero;
    std::optional<Entry::Cell> middle, cell;
    if (const std::optional<View> v = RecordedView()) middle = Entry::Cell{v->x + h3::ui::Layout().viewCX, v->y + h3::ui::Layout().viewCY, v->z};
    bool his = selected, named = false;
    if (selected && h.destX >= 0) cell = Entry::Cell{h.destX, h.destY, h.destZ};  // a key goes on along the route that is there
    int before = 0;
    for (const Segment& s : line_) {
        const ScreenLayout was = s.width > 0 ? ScreenLayout::Of(s.width, s.height) : h3::ui::Layout();
        for (int i = std::max(0, first - before); i < std::min(int(s.steps.size()), last - before + 1); ++i) {
            const Step& at = s.steps[size_t(i)];
            for (const std::string& note : at.notes) {
                const auto [kind, order] = SplitNote(note);
                Entry::Cell to;
                if (kind != NoteKind::kOrder) continue;
                named = std::sscanf(order.c_str(), "go x=%d y=%d z=%d", &to.x, &to.y, &to.z) == 3;
                if (named) cell = to;
            }
            if (at.hasView) middle = Entry::Cell{at.viewX + was.viewCX, at.viewY + was.viewCY, at.viewZ};
            if (at.kind != 'M' || at.windows != 1) return cell;
            if (at.input.kind != Input::kClick) continue;
            const int x = at.input.x - kFrame, y = at.input.y - kFrame;
            if (x < 0 || y < 0 || x >= was.w - ScreenLayout::kPanelsW || y >= was.h - ScreenLayout::kPanelsH) {
                // In the lists: he is selected there. Elsewhere the small map may have moved the view.
                middle = std::exchange(his, true) ? std::nullopt : std::optional(Entry::Cell{h.x, h.y, h.z});
                continue;
            }
            if (!middle || named) continue;
            const Entry::Cell to{middle->x - was.viewCX + x / ScreenLayout::kTile, middle->y - was.viewCY + y / ScreenLayout::kTile, middle->z};
            const bool walks = cell && cell->x == to.x && cell->y == to.y && cell->z == to.z;
            if (!his && to.x == h.x && to.y == h.y && to.z == h.z) {
                his = true, middle = to;
                continue;
            }
            cell = to;
            if (!walks) continue;
            for (const Entry::Cell& c : way)
                if (c.z == to.z && std::max(std::abs(c.x - to.x), std::abs(c.y - to.y)) <= 1) middle = c;
        }
        before += int(s.steps.size());
    }
    return cell;
}

// Where the thing of an entry stands that its hero does at a cell he does not enter: whom he fights or meets stands somewhere, the rest is known by the
// order. `led`: the entry the orders are of, its walk or itself.
std::optional<Entry::Cell> Player::TargetOf(const Entry& e, const Entry& led) const {
    const auto& g = app_.state.game;
    if (e.turn || e.hero < 0 || size_t(e.hero) >= g.heroes.size()) return std::nullopt;
    if (e.kind == Entry::kVisit && !e.way.empty()) return e.way.back();
    const bool joins = e.kind == Entry::kOther && (e.what == Entry::kJoined || e.what == Entry::kFreed);
    const bool meets = e.kind == Entry::kExchange && e.what == Entry::kMeeting && e.town < 0;
    if (!joins && !meets && !(e.kind == Entry::kBattle && e.side == 0) && e.kind != Entry::kVisit) return std::nullopt;
    const auto cell = [](const auto& at) { return Entry::Cell{at.x, at.y, at.z}; };
    if (e.town >= 0 && size_t(e.town) < g.towns.size()) return cell(g.towns[size_t(e.town)]);  // its gate
    if (e.foeHero >= 0 && size_t(e.foeHero) < g.heroes.size()) return cell(g.heroes[size_t(e.foeHero)]);
    return OrderedCell(e.hero, led.step, led.end, led.way);
}

// The entry itself, or the thing its walk leads to.
const Entry* Player::ThingOf(size_t entry) const {
    const Entry& e = entries_[entry];
    if (e.kind != Entry::kMove) return &e;
    size_t next = entry + 1;
    while (next < entries_.size() && entries_[next].kind == Entry::kPlan) ++next;
    if (next >= entries_.size()) return nullptr;
    const Entry& to = entries_[next];
    return to.hero == e.hero && !to.turn && to.kind != Entry::kMove && to.step <= e.end + 1 ? &to : nullptr;
}

// What the step the game stands before will do: the walk as the route's arrows, the town of a purchase in the view.
void Player::ShowComing() {
    if (!AtMap()) return;
    const int current = Current();
    if (current < 0 || current == comingAt_) return;
    comingAt_ = current;
    const Entry& e = entries_[size_t(current)];
    std::vector<App::Viewer::Cell>& way = app_.viewer.way;
    const bool drawn = !way.empty();
    way.clear();
    const auto& g = app_.state.game;
    const bool hero = e.hero >= 0 && size_t(e.hero) < g.heroes.size(),
               town = e.town >= 0 && size_t(e.town) < g.towns.size();
    Frame(hero && !e.turn ? e.hero : -1);
    if (!e.way.empty() && hero) {
        // From where the hero stands now: some of the walk may be behind.
        const auto& h = g.heroes[size_t(e.hero)];
        size_t from = 0;
        for (size_t i = 0; i < e.way.size(); ++i)
            if (e.way[i].x == h.x && e.way[i].y == h.y && e.way[i].z == h.z) from = i;
        for (size_t i = from; i < e.way.size(); ++i) way.push_back({e.way[i].x, e.way[i].y, e.way[i].z});
    }
    // A walk to a thing is one row with it: the way goes on to the thing itself.
    if (const Entry* const thing = hero && !e.turn ? ThingOf(size_t(current)) : nullptr)
        if (const auto to = TargetOf(*thing, e)) {
            const auto& h = g.heroes[size_t(e.hero)];
            if (way.empty()) way.push_back({h.x, h.y, h.z});
            const App::Viewer::Cell from = way.back();
            const bool beside = from.z == to->z && std::max(std::abs(from.x - to->x), std::abs(from.y - to->y)) == 1;
            if (beside) way.push_back({to->x, to->y, to->z});
            if (way.size() < 2) way.clear();
        }
    if (drawn || !way.empty()) app_.viewer.redrawMap = true;
    // In the view: the place, or the whole of the way.
    std::vector<App::Viewer::Cell> seen = way;
    if (hero) seen.push_back({g.heroes[size_t(e.hero)].x, g.heroes[size_t(e.hero)].y, g.heroes[size_t(e.hero)].z});
    if (!hero && town)
        seen.push_back({g.towns[size_t(e.town)].x, g.towns[size_t(e.town)].y, g.towns[size_t(e.town)].z});
    View v;
    if (seen.empty() || !Camera(v.x, v.y, v.z)) return;
    const h3::ui::ScreenLayout& l = h3::ui::Layout();
    // One who is to be selected here stands in the middle, as the game shows whom it selects: the view must not stay with the one before.
    const bool other = OtherSelected();
    if (other) v = {seen.back().x - l.viewCX, seen.back().y - l.viewCY, seen.back().z};
    const bool all = std::all_of(seen.begin(), seen.end(), [&](const App::Viewer::Cell& c) {
        return c.z == v.z && c.x > v.x && c.y > v.y && c.x < v.x + l.viewW - 1 && c.y < v.y + l.viewH - 1;
    });
    if (all) return other ? ShowCell(seen.back().x, seen.back().y, seen.back().z) : void();
    const App::Viewer::Cell& a = seen.front();
    const App::Viewer::Cell& b = seen.back();
    if (std::abs(a.x - b.x) < l.viewW - 2 && std::abs(a.y - b.y) < l.viewH - 2)
        ShowCell((a.x + b.x) / 2, (a.y + b.y) / 2, a.z);
    else
        ShowCell(a.x, a.y, a.z);
}

}  // namespace app::replay
