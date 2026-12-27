// The viewer's way back without a load: at some steps the fight, or the map that waits for its player, is kept in memory, and a jump begins at the
// nearest of them, not at a saved game. What is played from there is checked as everywhere: a kept place that were not whole would be told as a
// difference.
// clang-format off
#include "app/win.h"
#include <mmsystem.h>  // timeGetTime
// clang-format on

#include <algorithm>
#include <map>
#include <set>
#include <utility>

#include "app/app.h"
#include "app/recorder.h"
#include "app/replay/player.h"
#include "app/replay/watcher.h"
#include "h3/combat/battle.h"

namespace app::replay {

namespace {
constexpr int kKeepEvery = 32;  // steps
constexpr size_t kBattles = 4;  // kept at once
constexpr size_t kFights = 64;  // of them all, about 1 MB each
constexpr size_t kMaps = 64;  // on a small map; on a big one as many as fit into
constexpr size_t kMapsBytes = 256u << 20;
constexpr uint32_t kFightEvery = 250;  // ms of play between two kept fights, on the way ahead
constexpr uint32_t kMapEvery = 100;  // ms of play between two kept maps, on the way ahead
}

struct Player::Fight {
    int segment = 0, step = 0, global = 0;
    std::shared_ptr<const void> battle;
    std::shared_ptr<const h3::play::GameState> game;  // one for all the fights it was the same in
    uint64_t gameHash = 0;
    uint32_t rng = 0;
    h3::Random shown;
    std::unique_ptr<Watcher> watcher;
    std::optional<Entry> doing;
    EntryPlace toldPlace;
    bool differed = false;
    // Of the map. turn: it is the beginning of that one of the turns before the step (Checkpoint), 0: all have begun.
    int turn = 0, turnsBegun = 0, battles = 0, width = 0, height = 0;
    std::vector<int32_t> config;
    std::map<std::string, std::string> options;
};

size_t Player::FightGames() const {
    std::set<const void*> games;
    for (const auto& [at, fights] : fights_)
        for (const auto& f : fights) games.insert(f->game.get());
    return games.size();
}

void Player::KeepBattle(bool here) {
    if (options_.indexOnly || !app_.keepBattle || !app_.battle || segment_ >= int(line_.size())) return;
    const Step& s = line_[size_t(segment_)].steps[size_t(step_)];
    if (s.kind != 'B') return;
    const int now = StepNow();
    if (!fights_.count(fightsOf_) && fights_.size() >= kBattles) fights_.erase(fights_.begin()->first == fightsOf_ ? std::prev(fights_.end()) : fights_.begin());
    std::vector<std::shared_ptr<const Fight>>& fights = fights_[fightsOf_];
    const auto after = std::upper_bound(fights.begin(), fights.end(), now, [](int n, const auto& f) { return n < f->global; });
    if (after != fights.begin() && now - (*(after - 1))->global < (here ? 1 : kKeepEvery)) return;
    if (!here && mode_ == Mode::kAhead && after != fights.begin() && timeGetTime() - fightKeptAt_ < kFightEvery) return;
    auto f = std::make_shared<Fight>();
    f->segment = segment_, f->step = step_, f->global = now;
    f->battle = app_.keepBattle();
    f->gameHash = GameStateHash(app_);
    if (after != fights.begin() && (*(after - 1))->gameHash == f->gameHash)
        f->game = (*(after - 1))->game;
    else
        f->game = std::make_shared<h3::play::GameState>(app_.state);
    f->rng = app_.state.game.rng.State();
    f->shown = shown_;
    f->watcher = std::make_unique<Watcher>(*watcher_, false);
    f->doing = doing_, f->toldPlace = toldPlace_;
    f->differed = differed_;
    fights.insert(after, std::move(f));
    fightKeptAt_ = timeGetTime();
    size_t all = 0;
    for (const auto& [at, of] : fights_) all += of.size();
    if (all <= kFights) return;
    // Another battle's go first, then the farthest of this one.
    if (fights_.size() > 1) return void(fights_.erase(fights_.begin()->first == fightsOf_ ? std::prev(fights_.end()) : fights_.begin()));
    fights.erase(now - fights.front()->global > fights.back()->global - now ? fights.begin() : fights.end() - 1);
}

// The map at a place where the recording waits for its player: always while it is shown; on the way ahead before a battle, where a row of the list begins
// and now and then.
void Player::KeepMap(bool here) {
    if (options_.indexOnly || remake_ || !app_.keepMap || app_.battle || segment_ >= int(line_.size()) || !started_ || ended_) return;
    const Segment& piece = line_[size_t(segment_)];
    if (step_ >= int(piece.steps.size())) return;
    const Step& s = piece.steps[size_t(step_)];
    if (s.kind != 'M' || s.windows != 1) return;
    const int now = StepNow();
    // The last one before the goal: the row is in a window, and only the map can be kept.
    const auto last = [&] {
        if (until_ != Until::kStep || untilStep_ <= now || untilStep_ - now >= int(piece.steps.size()) - step_) return false;
        const auto map = [](const Step& n) { return n.kind == 'M' && n.windows == 1; };
        return std::none_of(piece.steps.begin() + step_ + 1, piece.steps.begin() + step_ + 1 + (untilStep_ - now), map);
    };
    if (!here && mode_ == Mode::kAhead && timeGetTime() - mapKeptAt_ < kMapEvery && !BattleBefore(piece, step_) && !last()) {
        const auto row = [&](const Entry& e) { return e.step == now; };
        if (std::none_of(entries_.begin(), entries_.end(), row)) return;
    }
    Keep(0);
}

void Player::KeepTurn() {
    if (options_.indexOnly || remake_ || !app_.keepMap || !started_ || ended_) return;
    Keep(turnsBegun_ + 1);
}

// The kept states are nearly all cells: 14 MB of a large map with two levels.
static size_t MapsThatFit(const h3::play::GameState& g) {
    constexpr size_t kOfCell = 320, kRest = 1 << 20;  // bytes, measured
    return std::min(kMaps, kMapsBytes / (g.game.map.map.body.cells.size() * kOfCell + kRest));
}

static bool Before(const auto& f, int order) { return Entry::OrderOf(f->global, f->turn) < order; }

void Player::Keep(int turn) {
    const int now = StepNow(), order = Entry::OrderOf(now, turn);
    const int w = app_.platform.Width(), h = app_.platform.Height();
    if (!maps_.empty() && (maps_.front()->width != w || maps_.front()->height != h)) maps_.clear();
    const auto after = std::lower_bound(maps_.begin(), maps_.end(), order, [](const auto& f, int o) { return Before(f, o); });
    if (after != maps_.end() && (*after)->global == now && (*after)->turn == turn) return;
    auto f = std::make_shared<Fight>();
    f->battle = app_.keepMap();
    if (!f->battle) return;
    f->segment = segment_, f->step = step_, f->global = now, f->turn = turn;
    f->game = std::make_shared<h3::play::GameState>(app_.state);
    f->rng = app_.state.game.rng.State();
    f->shown = shown_;
    f->watcher = std::make_unique<Watcher>(*watcher_, false);
    f->doing = doing_, f->toldPlace = toldPlace_;
    f->differed = differed_;
    f->turnsBegun = turnsBegun_, f->battles = battles_;
    f->width = w, f->height = h;
    f->config = ConfigWords();
    f->options = ModOptions();
    maps_.insert(after, std::move(f));
    if (maps_.size() > MapsThatFit(app_.state)) maps_.erase(now - maps_.front()->global > maps_.back()->global - now ? maps_.begin() : maps_.end() - 1);
    mapKeptAt_ = timeGetTime();
}

static const auto kStepOf = [](int n, const auto& f) { return n < f->global; };

bool Player::HasKeptBattle(int step) const {
    const auto of = fights_.find(fightsOf_);
    if (!app_.putBattle || !app_.battle || battleGone_ || of == fights_.end()) return false;
    const auto after = std::upper_bound(of->second.begin(), of->second.end(), step, kStepOf);
    return after != of->second.begin() && (dirty_ || step < StepNow() || (*(after - 1))->global > StepNow());
}

bool Player::PutBattle() {
    const auto of = fights_.find(fightsOf_);
    if (of == fights_.end() || !app_.putBattle) return false;
    const auto after = std::upper_bound(of->second.begin(), of->second.end(), GoalInput(), kStepOf);
    if (after == of->second.begin()) return false;
    const Fight& f = **(after - 1);
    if (OptionsChange(f.global, StepNow())) return false;
    if (f.segment != segment_ || !app_.putBattle(f.battle.get())) return false;
    if (GameStateHash(app_) != f.gameHash) app_.state = *f.game;
    app_.state.game.rng.Seed(f.rng);
    shown_ = f.shown;
    watcher_.reset();
    watcher_ = std::make_unique<Watcher>(*f.watcher, true);
    doing_ = f.doing, toldPlace_ = f.toldPlace, toldAction_ = {};
    differed_ = f.differed;
    segment_ = f.segment, step_ = f.step;
    jumpFrom_ = f.global;
    turnsBegun_ = 0;
    readyAt_ = -1;
    waited_ = 0;
    arrives_ = false;
    if (app_.platform.input) app_.platform.input->head = app_.platform.input->tail;
    return true;
}

// The nearest kept map up to that step.
std::shared_ptr<const Player::Fight> Player::KeptMap(int step, int turn) const {
    if (!app_.keepMap || ended_) return nullptr;
    if (!maps_.empty() && (maps_.front()->width != app_.platform.Width() || maps_.front()->height != app_.platform.Height())) return nullptr;
    if (PieceEndingWith(step, turn) >= 0) --step, turn = 0;  // the maps of that step are of the piece after it
    const auto after = std::lower_bound(maps_.begin(), maps_.end(), Entry::OrderOf(step, turn) + 1, [](const auto& f, int o) { return Before(f, o); });
    return after == maps_.begin() ? nullptr : *(after - 1);
}

int Player::StepOf(const std::shared_ptr<const Fight>& kept) { return kept->global; }

// The game's loop was left from wherever it was; it begins again with this turn (Game::Run), and MapBack puts the map there.
bool Player::PutKeptMap() {
    if (!toPut_) return false;
    const Fight& f = *toPut_;
    app_.state = *f.game;
    std::copy(f.config.begin(), f.config.end(), reinterpret_cast<int32_t*>(&app_.data.early.startup.prefs.config));
    std::vector<std::string> lines;
    for (const auto& [option, value] : ModOptions())
        if (const auto was = f.options.find(option); was != f.options.end() && was->second != value) lines.push_back(option + "=" + was->second);
    if (!lines.empty()) app_.SetModOptions(lines);
    segment_ = f.segment, step_ = f.step;
    PlayAtItsSize();
    return true;
}

void Player::MapBack() {
    if (!toPut_) return;
    const std::shared_ptr<const Fight> kept = std::exchange(toPut_, nullptr);
    const Fight& f = *kept;
    app_.ui.skipBattleFrames = f.global < DrawnFrom();
    app_.putMap(f.battle.get());
    app_.ui.mapOff.owed = true;
    app_.state.game.rng.Seed(f.rng);
    shown_ = f.shown;
    watcher_.reset();
    watcher_ = std::make_unique<Watcher>(*f.watcher, true);
    doing_ = f.doing, toldPlace_ = f.toldPlace, toldAction_ = {};
    differed_ = f.differed;
    jumpFrom_ = f.global;
    turnsBegun_ = f.turnsBegun, battles_ = f.battles;
    started_ = true, sinceLoad_ = false;
    fightsOf_ = -1, battleWindows_ = -1;
    putBattle_ = inBattle_ = arrives_ = false;
    readyAt_ = -1;
    waited_ = 0;
    viewWas_.reset();
    fromX_ = -1;
    mapKeptAt_ = timeGetTime();
    if (app_.platform.input) app_.platform.input->head = app_.platform.input->tail;
}

// The options changed on the way hold from their step on: they are not turned back in a battle.
bool Player::OptionsChange(int a, int b) const {
    const int from = std::min(a, b), to = std::max(a, b);
    for (int i = 0; i < int(line_.size()); ++i)
        for (int k = std::max(0, from - Global(i, 0)); k < std::min(int(line_[size_t(i)].steps.size()), to - Global(i, 0)); ++k) {
            const Step& s = line_[size_t(i)].steps[size_t(k)];
            if (!s.config.empty() || !s.heroes.empty() || !s.options.empty()) return true;
        }
    return false;
}

// Milliseconds of play from one step to another: as measured here, else a guess by what happens there. Opening a battle and a computer's turn are what
// takes long.
double Player::CostOfWay(int from, int to) const {
    constexpr double kBattleOpens = 450, kOnMap = 60, kTurn = 250, kElse = 3;
    double sum = 0;
    for (int i = 0; i < int(line_.size()); ++i) {
        const std::vector<Step>& steps = line_[size_t(i)].steps;
        const int first = Global(i, 0);
        for (int k = std::max(0, from - first); k < std::min(int(steps.size()), to - first); ++k) {
            const auto known = costs_.find(first + k);
            if (known != costs_.end()) {
                sum += known->second;
                continue;
            }
            const Step* next = k + 1 < int(steps.size()) ? &steps[size_t(k) + 1] : nullptr;
            sum += next && InBattle(next->kind) && !InBattle(steps[size_t(k)].kind) && steps[size_t(k)].kind != 'S' ? kBattleOpens : steps[size_t(k)].kind == 'M' ? kOnMap : kElse;
            if (next) sum += kTurn * double(next->turns.size());
        }
    }
    return sum;
}

void Player::BackInBattle(const WaitPlace& at) {
    putBattle_ = false;
    const bool anyway = std::exchange(putAnyway_, false);
    if (at.kind == 'B' && PutBattle()) return;
    if (GoalInput() > StepNow() && !anyway) return;  // it goes on from here
    if (const std::optional<Checkpoint> c = CheckpointFor(GoalInput(), 0)) LoadAt(*c);
}

}  // namespace app::replay
