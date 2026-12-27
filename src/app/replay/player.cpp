#include "app/replay/player.h"

// clang-format off
#include "app/win.h"
#include <mmsystem.h>  // timeGetTime
// clang-format on

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

#include "app/app.h"
#include "app/av.h"
#include "app/data_folder.h"
#include "app/recorder.h"
#include "app/replay/next_copy.h"
#include "app/replay/panel.h"
#include "app/replay/remake.h"
#include "app/replay/states.h"
#include "app/replay/text_code.h"
#include "app/replay/watcher.h"
#include "h3/combat/battle.h"
#include "h3/content/text.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/net_rules.h"
#include "h3/mod/recorded_options.h"
#include "h3/play/game_state.h"
#include "h3/ui/advmap/adv_window.h"
#include "h3/ui/combat/combat_results.h"
#include "h3/ui/layout.h"
#include "h3/ui/screens/garrison_window.h"
#include "h3/ui/screens/hero_meeting.h"
#include "h3/ui/screens/hill_fort.h"
#include "h3/ui/screens/level_up.h"
#include "h3/ui/screens/recruit_window.h"
#include "h3/ui/screens/system_options.h"

namespace app::replay {

namespace {
std::vector<std::string> OptionLines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) lines.push_back(line);
    }
    return lines;
}
}  // namespace

namespace fs = std::filesystem;
using h3::content::CoreGameText;

namespace {

constexpr uint32_t kShownSeed = 1;  // the shown draws' generator in a repeat: any
// Played ahead: the game's time a pump takes, and the clock reads of a loop that reads it without pumping.
constexpr double kAheadStep = 40, kIdleStep = 10;
constexpr uint64_t kReadsPerMs = 20000;
constexpr double kPause = 500;  // between two inputs, played ahead (a double click is told by the time)
constexpr double kSettleTime = 800;  // after a load, before the first input
// Shown: the pointer's way to the next input and a moment on it.
constexpr double kPointerTime = 450, kRestTime = 350, kKeyTime = 500;
// In a window whoever watches need not wait as long as the hand did; one with a text to be read stands a little longer.
constexpr double kWindowPointer = 130, kWindowRest = 70, kWindowKey = 150, kTextPointer = 350, kTextRest = 250, kTextKey = 500;
struct Pace {
    double pointer, rest, key;
};
Pace PaceIn(const App& app, char kind) {
    if (kind == 'T') return {kWindowPointer, kWindowRest, kWindowKey};
    if (kind != 'W') return {kPointerTime, kRestTime, kKeyTime};
    namespace screens = h3::ui::screens;
    const h3::ui::Window* top = app.wm ? app.wm->tailWindow : nullptr;
    const bool work = dynamic_cast<const screens::AdvPopup*>(top) || dynamic_cast<const screens::SwapWindow*>(top) || dynamic_cast<const screens::RecruitWindow*>(top) ||
                      dynamic_cast<const screens::HillFortWindow*>(top),
               told = dynamic_cast<const screens::LevelUpWindow*>(top) || dynamic_cast<const screens::MonsterJoinWindow*>(top);
    return work && !told ? Pace{kWindowPointer, kWindowRest, kWindowKey} : Pace{kTextPointer, kTextRest, kTextKey};
}
// The game waits at another place than the next step's for so long: the repeat is lost.
constexpr double kLostTime = 20000;
constexpr uint32_t kTellEvery = 100, kIndexLookEvery = 1500;
// The plate "rewinding": for what takes longer than this, drawn anew so often (ms).
constexpr uint32_t kPlateAfter = 1500, kPlateEvery = 100;
constexpr DWORD kWaitSleep = 5;
constexpr int kMapEdge = 8;  // the frame before the map's first cell
// The level the window's clicks need: LPARAM of a place.

std::string ReadText(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
}  // namespace

Player::Player(App& app, PlayOptions options) : app_(app), options_(std::move(options)) {
    options_.speed = std::min(std::max(options_.speed, 0), kSpeedCount - 1);
}

Player::~Player() {
    // The window is destroyed after us and still gets messages.
    app_.platform.onWindowMessage = nullptr;
    app_.viewer.refuses = nullptr;
    app_.viewer.leaves = nullptr;
    app_.platform.overBoard = nullptr;
    if (app_.wm) app_.wm->beforeAddWindow = nullptr;
    app_.ui.mapOff = {};
    app_.platform.clock = nullptr;
    if (h3::Random::shown == &shown_) h3::Random::shown = nullptr;
    h3::ui::SetRulesLayout(nullptr);
    Forget(indexer_);
}

int Player::Global(int segment, int step) const {
    for (int i = 0; i < segment && i < int(line_.size()); ++i) step += int(line_[size_t(i)].steps.size());
    return step;
}

int Player::FirstOrder(int first, int last) const {
    int step = 0;
    for (const Segment& s : line_)
        for (const Step& at : s.steps) {
            if (step > first && step <= last && InBattle(at.kind)) return step;
            ++step;
        }
    return ResultsOf(first, last);
}

int Player::ResultsOf(int first, int last) const {
    int step = 0, results = last + 1;
    for (const Segment& s : line_)
        for (const Step& at : s.steps) {
            if (step >= first && step <= last) {
                if (at.kind != 'W') results = last + 1;
                else if (results > last) results = step;
            }
            ++step;
        }
    return results;
}

std::string Player::ViewerFolder() const {
    const fs::path base = store_ ? fs::path(DataFolder(app_.viewer.userDir.empty() ? app_.opt.userDir : app_.viewer.userDir)) / "replay_index" /
                                       (fs::path(options_.folder).stem().string() + "_way")
                                 : fs::path(options_.folder) / "viewer";
    return (options_.attempt < 0 ? base : base / ("attempt_" + std::to_string(options_.attempt + 1))).string();
}

std::string Player::Title() const { return fs::path(options_.folder).filename().string(); }

bool Player::Open(std::string* error) {
    std::error_code ec;
    const bool file = fs::is_regular_file(fs::path(options_.folder), ec);
    if (!(file ? OpenFile(error) : LoadRecording(options_.folder, recording_, error))) return false;
    if (options_.attempt < 0) {
        line_ = recording_.segments;
    } else if (options_.attempt < int(recording_.attempts.size())) {
        line_ = {recording_.attempts[size_t(options_.attempt)].segment};
    }
    for (Segment& s : line_) {
        const bool known = s.options.empty() || h3::mod::KnowsOurMod(OptionLines(RecordedOptions(s)));
        for (Step& step : s.steps)
            if (!step.options.empty()) step.options = h3::mod::RecordedChangesNow(std::move(step.options), known);
    }
    total_ = Global(int(line_.size()), 0);
    if (!total_) {
        if (error) *error = CoreGameText("replay.error.empty");
        return false;
    }
    options_.to = std::min(std::max(options_.to, 0), total_);
    if (!options_.to) options_.toTurn = options_.toPart = 0;
    ReadComments();
    wayHashes_ = WayHashes(line_, [this](const Segment& s) { return RecordedOptions(s); });
    indexReady_ = !options_.indexOnly && ReadIndex();
    if (options_.indexOnly && !remake_) TakeIndex();
    const std::optional<Checkpoint> c = !memory_.empty() ? start_ : options_.from >= 0 ? CheckpointFor(options_.from, options_.fromTurn)
                                                           : CheckpointFor(options_.to, options_.toTurn);
    if (!c) {
        if (error) *error = CoreGameText("replay.error.noSave", {{"file", line_[0].save}});
        return false;
    }
    start_ = *c;
    load_ = start_.file;
    commandAt_ = size_t(options_.commandsFrom);
    if (!options_.commands.empty()) {
        std::istringstream in(ReadText(options_.commands));
        for (std::string line; std::getline(in, line);) {
            while (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) commands_.push_back(line);
        }
    }
    return true;
}

bool Player::OpenFile(std::string* error) {
    store_ = std::make_unique<Store>();
    if (!store_->Open(options_.folder, false)) {
        if (error) *error = store_->Error();
        return false;
    }
    // HASH or HASH:ID, for two saves with the same bytes.
    char* rest = nullptr;
    const uint64_t hash = std::strtoull(options_.save.c_str(), &rest, 16);
    const uint32_t number = rest && *rest == ':' ? uint32_t(std::strtoul(rest + 1, nullptr, 10)) : 0;
    for (SaveMark& s : store_->Saves())
        if (options_.save.empty() || (s.hash == hash && (!number || s.id == number))) save_ = std::move(s);
    // A game never saved, or loaded and not saved since: all that was played last.
    if (options_.save.empty() && !save_.after)
        for (const Block& b : store_->Blocks())
            if (b.type == BlockType::kSteps) save_.id = save_.after = b.id;
    if (!save_.id || !TextOf(*store_, save_.after, way_)) {
        if (error) *error = CoreGameText("replay.error.empty");
        return false;
    }
    for (const Block& b : store_->Blocks()) {
        std::vector<std::string> lines;
        if (b.type == BlockType::kGame && store_->Text(b, lines)) {
            for (const std::string& line : lines) {  // "player N human NAME"
                constexpr const char* kHuman = " human ";
                const size_t at = line.find(kHuman);
                if (line.rfind("player ", 0) == 0 && at != std::string::npos) humanName_ = line.substr(at + std::strlen(kHuman));
            }
            lines.clear();
        }
        if (b.type == BlockType::kRules && !b.after && store_->Text(b, lines)) rules_.insert(rules_.end(), lines.begin(), lines.end());
    }
    oldTownEnd_ = std::find(rules_.begin(), rules_.end(), kOldTownEnd) != rules_.end();
    recording_.folder = options_.folder;
    if (!options_.remake.empty()) remake_ = std::make_unique<Remake>(*store_, way_, options_.remake, MadeLine());
    return RecordingOf(way_, recording_, error);
}

// The mods it was played with: another one, or another version, would go another way.
bool Player::ModsHere(std::string* error) const {
    const std::vector<std::string> here = h3::mod::RecordedMods(h3::mod::Mods());
    for (const std::string& line : rules_) {
        std::istringstream in(line);
        std::string word, id, version;
        in >> word >> id >> version;
        if (word != "mod" || std::find(here.begin(), here.end(), id + " " + version) != here.end()) continue;
        const int m = h3::mod::Mods().Find(id);
        if (m >= 0 && h3::mod::Mods().Mod(m).pkg.decl.builtin) continue;  // ours: their options are in the steps
        if (error) *error = CoreGameText("replay.error.mod", {{"mod", m < 0 ? id : h3::mod::Mods().ModName(m)}, {"version", version}});
        return false;
    }
    return true;
}

// A state in a file has only its name until it is loaded.
std::string Player::FileNamed(const std::string& name) const {
    if (name.empty()) return "";
    if (store_) {
        const auto known = std::find_if(way_.states.begin(), way_.states.end(), [&](const auto& s) { return s.first == name; });
        return known == way_.states.end() ? "" : name;
    }
    const fs::path file = fs::path(options_.folder) / name;
    std::error_code ec;
    return fs::exists(file, ec) ? file.string() : "";
}

std::string Player::SaveToLoad() {
    if (!store_) return load_;
    const auto known = std::find_if(way_.states.begin(), way_.states.end(), [&](const auto& s) { return s.first == load_; });
    Snapshot shot;
    if (known == way_.states.end() || !store_->ReadSnapshot(known->second, shot)) return load_;  // a checkpoint of ours
    if (const Bytes* made = remake_ ? remake_->Game(load_) : nullptr) shot.game = *made;
    const Bytes file = PackedGame(shot.game, true);  // read once, at once
    const std::string path = (fs::path(app_.viewer.workDir) / load_).string();
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(file.data()), std::streamsize(file.size()));
    return path;
}

// "option=value" lines as this version of the game knows them.
std::string Player::OptionsOf(const Segment& s) const {
    std::string text;
    for (const std::string& line : h3::mod::RecordedOptionsNow(OptionLines(RecordedOptions(s)))) text += line + "\n";
    return text;
}

std::string Player::RecordedOptions(const Segment& s) const {
    if (!store_) return ReadText((fs::path(options_.folder) / s.options).string());
    for (const auto& [name, text] : way_.options)
        if (name == s.options) return text;
    return "";
}

const Segment& Player::SegmentToLoad() const {
    int left = start_.step;
    for (const Segment& s : line_) {
        if (left < int(s.steps.size())) return s;
        left -= int(s.steps.size());
    }
    return line_.back();
}

std::string Player::HumanName(const std::string& computer) const {
    int left = start_.step;
    bool loaded = false;
    for (const Segment& s : line_) {
        loaded = loaded || s.loaded;
        if (left < int(s.steps.size())) break;
        left -= int(s.steps.size());
    }
    // Older recordings of a loaded game say the computer's; a game played on from a viewer had no names at all.
    const bool known = humanName_ && *humanName_ != computer && !(loaded && humanName_->empty());
    return known ? *humanName_ : app_.lobby.networkDefaultName;
}

int Player::TurnToLoad() const {
    if (!start_.turn) return -1;
    int left = start_.step;
    for (const Segment& s : line_) {
        if (left < int(s.steps.size())) {
            const std::vector<Turn>& turns = s.steps[size_t(left)].turns;
            return start_.turn <= int(turns.size()) ? turns[size_t(start_.turn) - 1].player : -1;
        }
        left -= int(s.steps.size());
    }
    return -1;
}

int Player::Seat() const {
    for (const Segment& s : line_)
        for (const Step& step : s.steps)
            if (step.kind == 'M') return step.b;
    return app_.state.currentPlayer;
}

// The line's own saves, and the checkpoints an earlier look has made.
std::vector<Checkpoint> Player::Checkpoints() const {
    std::vector<Checkpoint> all;
    for (int i = 0; i < int(line_.size()); ++i) {
        const std::string file = FileNamed(line_[size_t(i)].save);
        // A new game's first state is its first turn's: that turn has not begun there.
        const std::vector<Step>& first = line_[size_t(i)].steps;
        const bool turns = !first.empty() && !first[0].turns.empty() && first[0].turns[0].file == line_[size_t(i)].save;
        if (!file.empty() && !turns) all.push_back({Global(i, 0), 0, file});
        for (const Segment::Save& s : line_[size_t(i)].saves) {
            // One made between two turns loads as the player's own turn: the game would wait elsewhere.
            const std::vector<Step>& after = line_[size_t(i)].steps;
            if (s.step <= 0 || s.step >= int(after.size()) || after[size_t(s.step)].kind != 'M' ||
                after[size_t(s.step)].turns.size() != size_t(s.turns))
                continue;
            const std::string way = FileNamed(s.file);
            if (!way.empty()) all.push_back({Global(i, s.step), 0, way});
        }
        const std::vector<Step>& steps = line_[size_t(i)].steps;
        bool typing = false;  // a line into the chat: no saved game has the half of it, the rest of its letters would be the map's keys
        for (int k = 0; k < int(steps.size()); ++k) {
            typing = typing && steps[size_t(k)].kind == 'M';
            if (const std::string here = FileNamed(steps[size_t(k)].stateFile); !here.empty() && !typing) all.push_back({Global(i, k), 0, here});
            for (int t = 0; t < int(steps[size_t(k)].turns.size()); ++t) {
                const Turn& turn = steps[size_t(k)].turns[size_t(t)];
                const std::string begun = FileNamed(turn.file);
                if (!begun.empty()) all.push_back({Global(i, k), t + 1, begun});
            }
            constexpr int kEscape = 0x01, kTab = 0x0f, kEnter = 0x1c;
            if (const Input& in = steps[size_t(k)].input; in.kind == Input::kKey && steps[size_t(k)].kind == 'M')
                typing = in.scan == kTab || (typing && in.scan != kEnter && in.scan != kEscape);
        }
    }
    all.insert(all.end(), kept_.begin(), kept_.end());
    all.erase(std::remove_if(
                  all.begin(), all.end(),
                  [this](const Checkpoint& c) { return std::find(bad_.begin(), bad_.end(), c.file) != bad_.end(); }),
              all.end());
    return all;
}

// A piece that ends with the others' turns, and the save loaded there: its first step has the same number as those turns. -1: not such a turn.
int Player::PieceEndingWith(int step, int turn) const {
    int found = -1;
    for (int i = 0; turn > 0 && i < int(line_.size()); ++i) {
        const Segment& s = line_[size_t(i)];
        if (!s.steps.empty() && Global(i, int(s.steps.size())) == step && turn <= int(s.turns.size()) && !s.turns[size_t(turn) - 1].human) found = i;
    }
    return found;
}

std::optional<Checkpoint> Player::CheckpointFor(int step, int turn) const {
    if (PieceEndingWith(step, turn) >= 0) --step, turn = 0;  // the saves of that step are of the piece after it
    std::optional<Checkpoint> best;
    const auto order = [](const Checkpoint& c) { return Entry::OrderOf(c.step, c.turn); };
    for (const Checkpoint& c : Checkpoints())
        if (order(c) <= Entry::OrderOf(step, turn) && (!best || order(c) >= order(*best))) best = c;
    return best;
}

// What the way took by itself: on a busy machine the clock tells little.
static uint64_t CpuMs() {
    FILETIME made{}, ended{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user);
    const auto units = [](const FILETIME& t) { return uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime; };
    constexpr uint64_t kUnitsPerMs = 10000;
    return (units(kernel) + units(user)) / kUnitsPerMs;
}

void Player::Start() {
    // Not at an edge of the screen: the map scrolls from there, and a scroll puts the hero back on its cell.
    app_.platform.SetMouse(app_.platform.Width() / 2, app_.platform.Height() / 2);
    // Where the start's checkpoint stands on the line.
    segment_ = 0, step_ = start_.step;
    while (segment_ + 1 < int(line_.size()) && step_ >= int(line_[size_t(segment_)].steps.size()))
        step_ -= int(line_[size_t(segment_)].steps.size()), ++segment_;
    started_ = differed_ = false;
    sinceLoad_ = true;
    readyAt_ = -1;
    turnsBegun_ = start_.turn ? start_.turn - 1 : 0;
    Platform& p = app_.platform;
    if (watcher_) {  // the hooks are there: another save of the same line
        if (std::exchange(goesOn_, false)) watcher_->GoesOn(start_.step);
        watcher_.reset();
        watcher_ = std::make_unique<Watcher>(app_, [this](const Entry& e) { Told(e); });
        BeginIndex();
        doing_.reset(), toldPlace_ = toldAction_ = {};
        fightsOf_ = -1;
        putBattle_ = false;
        battles_ = 0, battleWindows_ = -1;
        inBattle_ = arrives_ = false;
        waited_ = 0;
        viewWas_.reset();
        return;
    }
    shown_.Seed(kShownSeed);
    h3::Random::shown = &shown_;
    lastReal_ = timeGetTime();
    now_ = lastReal_;
    p.clock = [this] { return Clock(); };
    p.afterInput = [this] { AtPump(); };
    p.ownKeysOnly = true;
    p.closeQuestion = nullptr;
    app_.viewer.refuses = [this](const char* why) { return NotInTrial(why); };
    app_.viewer.leaves = [this](int command) { return Leaves(command); };
    watcher_ = std::make_unique<Watcher>(app_, [this](const Entry& e) { Told(e); });
    if (options_.indexOnly) {
        BeginIndex();
        SetMode(Mode::kAhead);
        playing_ = true;
        return;
    }
    panel_ = std::make_unique<Panel>(app_, *this);
    p.onWindowMessage = [this](unsigned msg, uintptr_t wp, intptr_t lp) {
        if (detached_) return false;
        if (HandMoved(msg, wp, lp)) return true;
        if (IsStopHere(msg)) return StopHere(), true;
        if (child_ && child_->Take(msg, wp, lp)) return panel_->Touch(), true;
        return panel_->Message(msg, wp, lp);
    };
    p.column = [this](Size whole) { return options_.compact ? 0 : Panel::ColumnOf(whole); };
    panel_->Fit();
    if (app_.wm) app_.wm->beforeAddWindow = [this] { DrawOwedMap(); };
    if (options_.reveal) SetReveal(true);
    SetGoal({options_.to, options_.toTurn, options_.toPart, options_.toAction});
    beginsAt_ = options_.toPart == EntryPlace::kBegins ? options_.to : -1;
    playing_ = true;
    SetMode(Mode::kAhead);
    if (!indexReady_) StartIndexing();
}

void Player::Told(const Entry& e) {
    if (trial_) return;
    // A battle is met by its rounds and its result; the days' borders and the plans are no actions.
    if (e.kind != Entry::kPlan && e.kind != Entry::kDay && e.kind != Entry::kRound && e.player < 0) told_ = true;
    if (panel_) panel_->Touch();
    if (e.kind != Entry::kPlan && e.kind != Entry::kDay && e.kind != Entry::kMove) doing_ = e;
    if ((e.kind == Entry::kTurn || (e.kind == Entry::kBattle && e.won < 0)) && (e.turn || e.after)) {
        const int step = e.step + (e.after ? 1 : 0), turn = e.after ? Entry::kGoesOn : e.turn;
        if (toldPlace_.step != step || toldPlace_.turn != turn) toldPlace_ = {step, turn, 0};
        ++toldPlace_.part;
        arrives_ = until_ == Until::kStep && untilPart_ && untilStep_ == step && untilTurn_ == turn && toldPlace_.part == untilPart_;
        if (arrives_ && e.kind == Entry::kBattle && !into_ && playing_ && !options_.indexOnly) BeforeBattle();
    }
    Keep(e);
    if (e.kind != Entry::kAction || !e.part) return;
    const EntryPlace at = e.after ? EntryPlace{e.step + 1, Entry::kGoesOn, 0, e.part} : EntryPlace{e.step, e.turn, 0, e.part};
    if (toldAction_.step == at.step && toldAction_.turn == at.turn && toldAction_.action == at.action) return;  // its end is told
    toldAction_ = at;
    if (sums_) SayAction("action");
    if (mode_ == Mode::kAhead && until_ == Until::kStep && untilAction_ == at.action && untilStep_ == at.step && untilTurn_ == at.turn) StandAtAction();
}

// The battle's code is about to do it, and waits here.
void Player::StandAtAction() {
    untilAction_ = 0;
    atAction_ = true;
    Arrived();
    if (!playing_) Wait();
    atAction_ = false;
    LeaveIfAsked();
}

void Player::Keep(const Entry& e) {
    if (!options_.indexOnly && (indexReady_ || indexTo_ >= 0) && e.Order() <= indexTo_) return;
    // Told already: with more in it, or by an earlier look at the same place.
    ++changes_;
    Tell(entries_, e);
    if (indexOut_) AddToIndex({StepNow(), IndexLine::kEntry, e, "", ""});
}

// A battle in another player's turn, chosen in the list: the map is shown as it begins, and it opens on the player's word.
void Player::BeforeBattle() {
    arrives_ = false;
    atBattle_ = true;
    comingAt_ = -1;
    Arrived();
    app_.viewer.redrawMap = true;
    if (!playing_) Wait();
    atBattle_ = false;
}

const Days& Player::DayStarts() const {
    if (std::exchange(daysOf_, changes_) != changes_) days_.Make(entries_);
    return days_;
}

int Player::Doing(int current) const {
    if (AtNextStep() || !doing_ || current < 0) return current;
    const auto at = [](const Entry& e) { return std::make_tuple(e.step, e.turn, e.after); };
    const Entry& e = *doing_;
    const bool here = e.after ? e.step + 1 == StepNow() && !turnsBegun_ : e.turn && e.step == StepNow() && e.turn == turnsBegun_;
    if (!here) return current;
    for (int i = current; i >= 0 && entries_[size_t(i)].step == e.step; --i)
        if (at(entries_[size_t(i)]) == at(e) && entries_[size_t(i)].Same(e)) return i;
    return current;
}

// --- the time ---

uint32_t Player::Clock() {
    const uint32_t real = timeGetTime();
    if (mode_ == Mode::kAhead) {
        if (++reads_ >= kReadsPerMs) reads_ = 0, now_ += 1;
    } else if (looking_ || passing_ || trial_) {
        now_ += real - lastReal_;
    } else if (playing_ && !inWait_) {
        now_ += double(real - lastReal_) * kSpeeds[options_.speed];
    }
    lastReal_ = real;
    return uint32_t(uint64_t(now_));
}

void Player::SetMode(Mode m) {
    Clock();
    if (m == Mode::kAhead && mode_ != m) aheadSince_ = timeGetTime(), jumpFrom_ = StepNow(), heardFight_ = app_.battle ? fightsOf_ : -1;
    mode_ = m;
    Platform& p = app_.platform;
    if (m == Mode::kAhead && !p.showNothing) p.ShowOwed();
    p.showNothing = p.noSleep = m == Mode::kAhead;
    p.sound = m != Mode::kAhead;
    if (m == Mode::kShow) SkipFrames(false), DrawOwedMap(), KeepTheme(), app_.SoundAgain();
    app_.ui.mapOff.put = m == Mode::kAhead;
}

// Another place of the battle that is being heard: its theme goes on, whichever was drawn on the way there.
void Player::KeepTheme() {
    static constexpr const char* kTheme = "combat";
    const auto theme = [&](const std::string& tune) { return tune.rfind(kTheme, 0) == 0; };
    const std::string plays = app_.av ? app_.av->Plays() : std::string();
    const bool same = app_.battle && fightsOf_ >= 0 && fightsOf_ == heardFight_;
    if (same && theme(plays) && theme(app_.asked.name)) app_.asked.name = plays;
}

// The map as it is now, for the window that opens over it or for the viewer.
void Player::DrawOwedMap() {
    auto& off = app_.ui.mapOff;
    if (off.owed && !app_.ui.skipBattleFrames && app_.viewer.overBattle && started_ && app_.resizeOpen && WhereItWaits(app_, battleWindows_, true).kind) {
        // Under a battle that was gone to without a picture: the screen is made as for another size, with the battle and its windows over it.
        const bool put = std::exchange(off.put, false);
        const auto resize = app_.resizeOpen;  // the old screen's goes with it
        if (resize()) off.owed = false;
        off.put = put;
        return;
    }
    if (app_.ui.skipBattleFrames || app_.viewer.overBattle || !app_.redrawMapView || !started_ || !std::exchange(off.owed, false)) return;
    const bool put = std::exchange(off.put, false);
    app_.redrawMapView();
    off.put = put;
    app_.wm->UpdateFull(0, 0, app_.platform.Width(), app_.platform.Height());
}

// The battle and the map are not drawn on the way to a place.
void Player::SkipFrames(bool on) {
    if (!std::exchange(app_.ui.skipBattleFrames, on) || on) return;
    app_.ui.mapOff.owed = true;  // paid when it is to be seen
    if (app_.redrawBattle)
        app_.redrawBattle();
}

// A window that is open at the goal has kept the battle's picture as it was behind it when it was opened.
int Player::DrawnFrom() const {
    if (until_ != Until::kStep) return StepNow();
    int step = std::min(untilStep_, total_ - 1);
    for (int i = 0; i < int(line_.size()); ++i) {
        const int first = Global(i, 0);
        if (step < first || step >= first + int(line_[size_t(i)].steps.size())) continue;
        const auto open = [&](int k) { return line_[size_t(i)].steps[size_t(k)].kind == 'W' || line_[size_t(i)].steps[size_t(k)].kind == 'S'; };
        int k = step - first;
        while (k > 0 && open(k)) --k;
        return first + k;
    }
    return step;
}

void Player::SetSpeed(int index) {
    Clock();
    options_.speed = std::min(std::max(index, 0), kSpeedCount - 1);
    if (panel_) panel_->Touch();
}

void Player::SetReveal(bool on) {
    options_.reveal = on;
    app_.viewer.wholeMap = on;
    if (app_.redrawMapView && started_ && mode_ == Mode::kShow) app_.viewer.redrawMap = true;
    if (panel_) panel_->Touch();
}


void Player::Play() {
    if (shownOnce_ && OnTheWay() && mode_ == Mode::kAhead) return goOn_ = true, panel_->Touch();
    if (AfterLook([this] { Play(); })) return;
    if (AfterTrial([this] { Play(); })) return;
    if (Jumping() || ended_ || What() == Trouble::kLost) return;
    // The stop shows whose turn to act it is; the recorded player has yet to select him. That is done unseen, or another hero would flash up.
    const WaitPlace at = WhereItWaits(app_, battleWindows_, true);
    const bool done = std::exchange(until_, Until::kEnd) == Until::kSelected;
    if (const int current = Current(); !done && at.kind == 'M' && at.windows == 1 && current >= 0 && OtherSelected()) {
        untilStep_ = std::max(StepNow(), entries_[size_t(current)].end);
        goOn_ = true;
        return GoUnseen(Until::kSelected);
    }
    Clock();
    trouble_ = Trouble::kNone;
    reached_ = {-1};
    playing_ = true;
    if (panel_) panel_->Touch();
}

bool Player::GoesOn() const {
    if (!shownOnce_) return options_.playing;
    return mode_ == Mode::kAhead || leaveGame_ ? goOn_ : playing_;
}

void Player::PauseSoon() {
    if (OnTheWay() && mode_ == Mode::kAhead) return goOn_ = false, panel_->Touch();
    const int32_t p = app_.state.currentPlayer;
    const bool walks = playing_ && mode_ == Mode::kShow && !app_.battle && p >= 0 &&
                       app_.state.game.players[size_t(p)].human && !WhereItWaits(app_, battleWindows_).kind;
    if (!walks || pauseNext_) return Pause();
    pauseNext_ = true;
    if (panel_) panel_->Touch();
}

void Player::Pause() {
    pauseNext_ = goOn_ = false;
    Clock();
    if (mode_ == Mode::kAhead && !options_.indexOnly) SetMode(Mode::kShow);
    playing_ = false;
    if (panel_) panel_->Touch();
}

void Player::RunTo(Until what) {
    if (AfterLook([this, what] { RunTo(what); })) return;
    if (AfterTrial([this, what] { RunTo(what); })) return;
    if (Jumping() || ended_ || What() == Trouble::kLost) return;
    goOn_ = false;
    GoUnseen(what);
}

void Player::GoUnseen(Until what) {
    if (what != Until::kAction) KeepPicture();
    Clock();
    trouble_ = Trouble::kNone;
    reached_ = {-1};
    until_ = what;
    pauseNext_ = false;
    told_ = false;
    from_ = Now();
    playing_ = true;
    if (what != Until::kAction) SetMode(Mode::kAhead);
    if (panel_) panel_->Touch();
}

void Player::KeepPicture() {
    if (!shownOnce_ || options_.indexOnly || hold_) return;
    app_.platform.LendPointer(true);  // the hand's own pointer goes on meanwhile
    hold_.emplace(app_.platform);
}

void Player::ShowWhole() {
    if (!hold_ || playing_ || leaveGame_ || (AtMap() && app_.viewer.redrawMap)) return;
    if (!WhereItWaits(app_, battleWindows_).kind) {
        // Between two looks at the input a live map waits nowhere for a moment: what is to be drawn on it is not yet known.
        constexpr uint32_t kToSettle = 500;  // ms
        if (trial_ && timeGetTime() - restSince_ < kToSettle) return;
        // In a computer's turn nobody has drawn the map since it was put there.
        if (!app_.battle && !app_.viewer.overBattle && app_.redrawMapView && app_.wm->headWindow == app_.wm->tailWindow) app_.redrawMapView(), app_.wm->UpdateFull(0, 0, app_.platform.Width(), app_.platform.Height());
    }
    View now;
    if (app_.viewer.view && app_.viewer.view(now.x, now.y, now.z)) restView_ = now;
    if (panel_) panel_->Touch(), panel_->Draw();
    hold_.reset();
    app_.platform.LendPointer(false);
    app_.platform.Refresh();
}

bool Player::IsAt(const EntryPlace& at) const {
    if (at.action) return toldAction_.step == at.step && toldAction_.turn == at.turn && toldAction_.action == at.action && !AtNextStep();
    return at.step == StepNow() && AtNextStep();
}

bool Player::StandsAt(const EntryPlace& at) const {
    if (!Stands() || playing_ || dirty_ || ended_ || hold_ || viewWas_ || (trial_ && !TrialUntouched())) return false;
    View now;
    if (AtMap() && app_.viewer.view && app_.viewer.view(now.x, now.y, now.z) && (now.x != restView_.x || now.y != restView_.y || now.z != restView_.z)) return false;
    const bool jumped = reached_ == at && reachedAt_ == std::pair{StepNow(), turnsBegun_};
    const bool step = !at.turn && !at.action && at.step == StepNow() && AtNextStep() && (at.part == EntryPlace::kBegins) == (beginsAt_ == StepNow());
    return jumped || step;
}

// Asked to go where it stands already: no way, and the picture that was held for one is let go.
void Player::IsThere(bool goOn) {
    if (!goOn) return Pause();
    Play();
    LetGo();
}

void Player::LetGo() {
    if (playing_ && mode_ == Mode::kShow) hold_.reset(), app_.platform.LendPointer(false), app_.platform.Refresh();
}

void Player::JumpTo(int step, int turn, bool goOn, int part, int action) {
    if (Jumping()) return;
    KeepPicture();
    if (AfterLook([=] { JumpTo(step, turn, goOn, part, action); })) return;
    if (AfterTrial([=] { JumpTo(step, turn, goOn, part, action); }, true)) return;
    // A state is on its way there: from it, once it is.
    if (leaveGame_ || loadAgain_ || toPut_ || putBattle_) {
        goOn_ = goOn;
        nextJump_ = [=] { JumpTo(step, turn, goOn_, part, action); };
        return;
    }
    nextJump_ = nullptr;
    for (Standing& s : standing_) s.shownAt.first = INT_MAX;
    beginsAt_ = part == EntryPlace::kBegins ? step : -1;
    part = std::max(part, 0);
    if (atBattle_ && into_ && part && toldPlace_.step == step && toldPlace_.turn == turn && toldPlace_.part == part) {  // in from its door
        SetGoal({step, turn, part});
        arrives_ = playing_ = true;
        goOn_ = goOn;
        return SetMode(Mode::kAhead);
    }
    step = std::min(std::max(step, 0), total_);
    if (!step) turn = part = 0;  // the first day is told before the first step, but nothing is played before the save
    notice_.clear();
    wentOnAt_ = -1;
    app_.Log("replay: goes from step " + std::to_string(StepNow()) + " to " + std::to_string(step) + " at " + std::to_string(GetTickCount64()) + " ms, " + std::to_string(CpuMs()) + " ms of the processor");
    const EntryPlace goal{step, turn, part, action};
    const int input = step - (action && turn == Entry::kGoesOn ? 1 : 0);  // GoalInput
    // The others' turns at the end of a piece that is behind already: the new day has the same step.
    const int piece = PieceEndingWith(step, turn);
    const bool past = piece >= 0 && segment_ > piece;
    // An action: the battle goes on at its place, before it.
    const bool atPlace = action && !past && step == StepNow() && !AtNextStep() && turnsBegun_ == std::max(turn, 0);
    const int done = atPlace && toldAction_.step == step && toldAction_.turn == turn ? toldAction_.action : 0;
    if (!dirty_ && atPlace && atAction_ && done == action) return IsThere(goOn);
    const bool ahead = !dirty_ && !past && ((atPlace && done < action) || step > StepNow() || (step == StepNow() && turn > turnsBegun_) ||
                       (part && toldPlace_.step == step && toldPlace_.turn == turn && toldPlace_.part < part));
    if (!dirty_ && step == StepNow() && !ended_ && !turn && AtNextStep()) {
        reached_ = {step, 0, beginsAt_ == step ? EntryPlace::kBegins : part}, reachedAt_ = {StepNow(), turnsBegun_};
        return IsThere(goOn);
    }
    const std::optional<Checkpoint> c = CheckpointFor(step, turn);
    if (((!turn && !part) || (action && turn == Entry::kGoesOn && !(ahead && atPlace))) && HasKeptBattle(input)) {
        Pause();
        SetGoal(goal);
        trouble_ = Trouble::kNone;
        ended_ = over_ = false, endsAt_.clear();
        putBattle_ = playing_ = true;
        putAnyway_ = dirty_;
        SetMode(Mode::kAhead);
        goOn_ = goOn;
        return;
    }
    // By what takes the least time: forward from here, from a map kept in memory or from a saved game.
    constexpr double kNever = 1e9, kPut = 60, kLoad = 450;
    const std::shared_ptr<const Fight> kept = options_.newProcess ? nullptr : KeptMap(step, part ? std::max(1, turn) : turn);
    const double byHere = ahead && !ended_ && trouble_ != Trouble::kLost ? CostOfWay(StepNow(), input) : kNever;
    const double byKept = kept ? kPut + CostOfWay(StepOf(kept), step) : kNever;
    const double byLoad = c ? kLoad + CostOfWay(c->step, step) : kNever;
    if (byKept < byHere && byKept <= byLoad) {
        Pause();
        SetGoal(goal);
        trouble_ = Trouble::kNone;
        told_ = false;
        toPut_ = kept;
        playing_ = leaveGame_ = true;
        SetMode(Mode::kAhead);
        goOn_ = goOn;
        return;
    }
    if (byHere < kNever && byHere <= byLoad) {
        SetGoal(goal);
        RunTo(Until::kStep);
        goOn_ = goOn;
        return;
    }
    Pause();
    if (c && !options_.newProcess) {
        SetGoal(goal);
        LoadAt(*c);
        goOn_ = goOn;
        return;
    }
    std::vector<std::string> args = BaseArguments();
    args.insert(args.end(), {"--replay-to", std::to_string(step), "--replay-to-turn", std::to_string(turn), "--replay-to-part", std::to_string(beginsAt_ >= 0 ? EntryPlace::kBegins : part),
                             "--replay-to-action", std::to_string(action),
                             "--replay-speed", std::to_string(options_.speed), "--replay-reveal",
                             options_.reveal ? "1" : "0", "--replay-compact", options_.compact ? "1" : "0"});
    if (goOn) args.push_back("--replay-playing");
    if (options_.newProcess) args.push_back("--replay-new-process");
    if (!options_.commands.empty()) {
        args.insert(args.end(),
                    {"--replay-commands", options_.commands, "--replay-commands-from", std::to_string(commandAt_)});
    }
    args.insert(args.end(), {"--take-window", std::to_string(uintptr_t(app_.platform.Hwnd()))});
    const std::vector<std::string> window = WindowArguments(app_.platform);
    args.insert(args.end(), window.begin(), window.end());
    auto copy = std::make_unique<NextCopy>();
    if (!copy->Start(args)) return Stop(Trouble::kNoSave, CoreGameText("replay.error.copy"));
    child_ = std::move(copy);
    childTarget_ = step;
    childStep_ = jumpFrom_ = c ? c->step : 0;
    if (panel_) panel_->Touch();
}

void Player::LoadAt(const Checkpoint& c) {
    app_.Log("replay: loads step " + std::to_string(c.step) + " at " + std::to_string(GetTickCount64()) + " ms");
    trouble_ = Trouble::kNone;
    ended_ = over_ = false, endsAt_.clear();
    told_ = pauseNext_ = false;
    start_ = c;
    load_ = c.file;
    fromX_ = -1;
    playing_ = true;
    SetMode(Mode::kAhead);
    jumpFrom_ = c.step;
    loadAgain_ = leaveGame_ = true;
}

// The map's loop catches a leaving; while its screen is still being opened, or once it is over, nobody does.
bool Player::InLoop() const { return bool(app_.heroViewHooks.demobilizeCurrHero); }

void Player::LeaveIfAsked() {
    if (!leaveGame_ || looking_ || passing_ || !InLoop()) return;
    leaveGame_ = false;
    inWait_ = false;
    app_.VideoClose();  // the results' film: its window goes without its own closing
    throw LeaveGame{-1};
}

void Player::SettingsOfSegment() {
    const Segment& s = SegmentToLoad();
    if (s.options.empty()) return;
    std::map<std::string, std::string> now = ModOptions();
    std::vector<std::string> lines;
    std::istringstream in(OptionsOf(s));
    for (std::string line; std::getline(in, line);) {
        while (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.find('=');
        const auto known = eq == std::string::npos ? now.end() : now.find(line.substr(0, eq));
        if (known != now.end() && known->second != line.substr(eq + 1)) lines.push_back(line);
        // the options of a mod that these lines switch on
        const std::string mod = line.substr(0, std::min(line.find('.'), line.size())) + "=on";
        if (known == now.end() && std::find(lines.begin(), lines.end(), mod) != lines.end()) lines.push_back(line);
    }
    if (!lines.empty()) app_.SetModOptions(lines);
}

// The options every copy of ours is started with.
std::vector<std::string> Player::BaseArguments() const {
    const app::Options& o = app_.opt;
    std::vector<std::string> a{"--game", o.gameDir, "--exe", o.exePath, "--user", app_.viewer.userDir};
    if (!o.modsDir.empty()) a.insert(a.end(), {"--mods", o.modsDir});
    if (o.hidden) a.push_back("--hidden");
    if (o.noSound) a.push_back("--nosound");
    if (o.mute) a.push_back("--mute");
    if (!options_.log.empty()) a.insert(a.end(), {"--log", options_.log + ".next"});
    if (options_.backTo) a.insert(a.end(), {"--back-to", std::to_string(options_.backTo)});
    if (o.timeLimitMs) a.insert(a.end(), {"--time-limit", std::to_string(o.timeLimitMs)});
    a.insert(a.end(), {"--replay", options_.folder});
    if (!options_.save.empty()) a.insert(a.end(), {"--replay-save", options_.save});
    if (options_.attempt >= 0) a.insert(a.end(), {"--replay-attempt", std::to_string(options_.attempt + 1)});
    return a;
}

void Player::WatchChild() {
    if (!child_) return;
    const NextCopy::State state = child_->Look();
    if (childStep_ < child_->Progress()) childStep_ = child_->Progress();
    if (state == NextCopy::State::kReady) {
        handedOver_ = true;
        app_.platform.quit = true;
    } else if (state == NextCopy::State::kDead) {
        child_.reset();
        Stop(Trouble::kNoSave, CoreGameText("replay.error.copy"));
    }
}

bool Player::Rewinding() const {
    if (child_) return true;
    if (scouting_ != Scout::kNone) return false;
    return mode_ == Mode::kAhead && shownOnce_ && !options_.indexOnly && timeGetTime() - aheadSince_ > kPlateAfter;
}

// By what the steps still to be played cost, at the pace of those played since the jump began.
Player::Rest Player::JumpRest() const {
    const int goal = child_ ? childTarget_ : GoalInput();
    if (!child_ && until_ != Until::kStep) return {};
    const double all = CostOfWay(jumpFrom_, goal), left = CostOfWay(std::max(jumpFrom_, child_ ? childStep_ : StepNow()), goal);
    if (all <= 0) return {};
    const double done = all - left, took = timeGetTime() - aheadSince_;
    constexpr double kKnown = 0.1;  // of the way: before it the guess is the better one
    const double pace = !child_ && done > all * kKnown ? took / done : 1;
    return {all * pace, left * pace};
}

void Player::StopHere() {
    if (child_) return child_->StopHere();
    if (mode_ != Mode::kAhead || options_.indexOnly) return;
    goOn_ = options_.playing = false;
    SetGoal({StepNow() + (AtNextStep() ? 0 : 1)});
}

void Player::Close() { app_.platform.quit = true; }

void Player::AskToClose(bool all, bool toLoad) {
    if (asking_) return;
    closing_ = true, closingAll_ = all, closingLoads_ = toLoad;
}

// At whatever the game does: it is held where it is, on a jump and in its own windows as well, and goes on from there after a "no".
void Player::AskClosing() {
    closing_ = false;
    Platform& p = app_.platform;
    const auto close = [&] { app_.viewer.quitsAll = closingAll_, app_.viewer.toLoad = closingLoads_, Close(); };
    if (!panel_ || !shownOnce_) return close();  // nothing is shown yet
    app_.Log("replay: asks to close at step " + std::to_string(StepNow()));
    app_.VideoPause();
    asking_ = busy_ = true;
    panel_->BeginQuestion(CoreGameText(closingAll_ ? "replay.quit.ask" : "replay.close.ask"));
    int answer = -1;
    while (!p.quit && (answer = panel_->Answered()) < 0) {
        p.DispatchMessages();
        mode_ == Mode::kAhead && !child_ ? panel_->DrawQuestionNow() : panel_->Draw();
        if (const std::string how = std::exchange(answer_, ""); !how.empty()) {
            if (!answerPicture_.empty()) p.Refresh(), app_.Log("shot " + answerPicture_ + (p.SaveBmp(answerPicture_) ? "" : " (failed)"));
            how == "yes" || how == "no" ? panel_->PressAnswer(how == "yes") : PressKey(std::atoi(how.c_str()));
            continue;
        }
        if (mode_ != Mode::kAhead && !child_) RunCommands();
        MsgWaitForMultipleObjects(0, nullptr, FALSE, kWaitSleep, QS_ALLINPUT);
    }
    panel_->EndQuestion();
    asking_ = busy_ = false;
    app_.VideoResume();
    lastReal_ = timeGetTime();
    app_.Log("replay: " + std::string(answer > 0 ? "closes" : "stays") + " at step " + std::to_string(StepNow()));
    if (answer > 0) close();
}

void Player::Answer(const std::string& how, const std::string& picture) { answer_ = how, answerPicture_ = picture; }

bool Player::CanPlayOn() const {
    if (Looking() || Jumping() || over_) return false;
    if (trial_) return true;  // the viewer plays already: from what was done on the pause, at the next stop
    // Wherever the player is asked: an open window is answered by the viewer then. In a computer's turn the game goes on to the viewer's own next move.
    const WaitPlace at = WhereItWaits(app_, battleWindows_, true);
    const int32_t p = app_.state.currentPlayer;
    return at.kind ? at.kind != 'A' : !app_.battle && p >= 0 && !app_.state.game.players[size_t(p)].human;
}

bool Player::PlayOn(std::string& why) {
    if (!CanPlayOn()) {
        why = CoreGameText("replay.playOn.notHere");
        return false;
    }
    Pause();
    leaving_ = true;  // our caller is the panel's: at the next stop of the wait
    return true;
}

void Player::Detach() {
    struct Shown {
        Platform& p;
        ~Shown() { p.Refresh(); }
    } shown{app_.platform};
    const Platform::Hold whole(app_.platform);  // the game at its own size, in one picture
    hold_.reset();
    leaving_ = false;
    const WaitPlace at = WhereItWaits(app_, battleWindows_, true);
    const bool map = at.kind == 'M' && at.windows == 1;
    detached_ = true;
    app_.ui.mapOff = {};
    PaceBattle();
    Platform& p = app_.platform;
    // The game's time goes on from here at its own pace.
    const uint32_t ahead = uint32_t(uint64_t(now_)) - timeGetTime();
    p.clock = [ahead] { return uint32_t(timeGetTime()) + ahead; };
    p.afterInput = nullptr;
    p.onWindowMessage = nullptr;
    app_.viewer.refuses = nullptr;
    app_.viewer.leaves = nullptr;
    p.overBoard = nullptr;
    p.ownKeysOnly = false;
    p.heldByScript = 0;
    p.DrawPointerAtMouse();
    p.LendPointer(false);
    h3::Random::shown = nullptr;
    h3::ui::SetRulesLayout(nullptr);  // from here on it is a game at this size
    watcher_.reset();
    panel_.reset();
    if (indexer_) Forget(indexer_), indexer_ = nullptr;
    LeaveCommands();
    const int step = StepNow();
    app_.LeaveViewer();
    if (app_.SurfaceOutdated() && app_.resizeOpen) {
        const auto resize = app_.resizeOpen;  // the old screen's goes with it
        const uint64_t state = GameStateHash(app_), draws = app_.state.game.rng.State();
        resize();
        const bool same = state == GameStateHash(app_) && draws == app_.state.game.rng.State();
        app_.Log("replay: the game is " + std::to_string(p.Width()) + "x" + std::to_string(p.Height()) + (same ? ", as it stood" : ", its state CHANGED"));
        MouseFromHand();
        p.DrawPointerAtMouse();
    }
    app_.Log("replay: the viewer plays on from step " + std::to_string(step + 1));
    for (h3::ui::Window* w = app_.wm->headWindow; w; w = w->nextWindow)
        if (auto* const results = dynamic_cast<h3::ui::CombatResultsWindow*>(w)) results->ShowReplay();  // the viewer's own battle now
    // From a battle or a window there is no save yet: the recorder waits for the map and begins there.
    if (!map) {
        app_.RecordFromHere();
        return;
    }
    const std::string name = CoreGameText("replay.playOn.save", {{"step", step + 1}, {"day", Now().day}});
    app_.savingByWindow = true;  // the player's own save: a recording begins at it
    const bool saved = app_.WriteSavedGame(name, true, false, true, false);
    app_.savingByWindow = false;
    if (!saved) return;
    app_.Log("replay: saved " + app_.lastSaved);
    app_.RecordFromHere();
    if (app_.recorder) app_.recorder->BeginAt(app_.lastSaved);
}

// --- at every pump ---

void Player::PaceBattle() {
    constexpr int kNormalSpeed = 1, kOneFrame = 15;  // of the combat speeds; ms
    h3::ui::Ui& ui = app_.ui;
    const bool shown = mode_ == Mode::kShow && !trial_ && !detached_;
    ui.watchedBattleSpeed = shown ? kNormalSpeed : -1;
    const bool fast = shown && playing_ && kSpeeds[options_.speed] > 1;
    if (fast == bool(ui.passBattleFrame)) return;
    ui.passBattleFrame = nullptr;
    if (fast)
        ui.passBattleFrame = [this] {
            const uint32_t now = timeGetTime();
            if (now - battleDrawnAt_ < uint32_t(kOneFrame)) return true;
            battleDrawnAt_ = now;
            return false;
        };
}

bool Player::EndSettles() const {
    constexpr uint32_t kToSettle = 300;  // ms
    return ended_ && !over_ && !endsAt_.empty() && !leaving_ && timeGetTime() - endsSince_ < kToSettle;
}

void Player::AtPump() {
    if (busy_) return;
    if (closing_) AskClosing();
    if (app_.platform.quit) return;
    PaceBattle();
    if (!detached_) app_.KeepMusic();
    if (looking_ || passing_) return AtLook();
    if (trial_) return AtTrial();
    if (detached_ || inWait_) return;
    FoldNow();
    if (app_.SurfaceOutdated()) FollowSize();
    // The map's loop makes the screen of the window's new size by itself (App::PictureIdle); the pause goes on where it waits again, not
    // at a pump on the way there.
    if (remaking_ && (app_.SurfaceOutdated() || !WhereItWaits(app_, battleWindows_).kind)) return;
    if (std::exchange(remaking_, false)) app_.viewer.framed = -1;  // the new screen shows the hero that is really selected
    LeaveIfAsked();
    if (scouting_ == Scout::kNone)
        RunCommands();
    else if (scouting_ == Scout::kGoes && (scoutEnds_ || CommandDue() || app_.SurfaceOutdated()))
        ScoutBack();
    WatchChild();
    LeaveIfAsked();
    if (nextJump_ && !loadAgain_ && !toPut_ && !putBattle_ && InLoop()) std::exchange(nextJump_, nullptr)(), LeaveIfAsked();
    if (leaveGame_) return;  // at the first pump of the map's loop
    if (mode_ == Mode::kAhead) {
        now_ += kAheadStep;
        const uint32_t real = timeGetTime();
        if (options_.replaces && real - toldAt_ >= kTellEvery)
            toldAt_ = real, TellProgress(options_.replaces, StepNow(), uintptr_t(app_.platform.Hwnd()));
        if (Rewinding() && panel_ && real - plateAt_ >= kPlateEvery) plateAt_ = real, panel_->DrawPlateNow();
    }
    ServiceNotice();
    // The faster it is played, the more pictures for one of the screen's: a computer's turn took most of its time in them.
    constexpr int kOnePicture = 15;  // ms
    const bool fast = playing_ && mode_ == Mode::kShow && kSpeeds[options_.speed] > 1;
    app_.platform.showEvery = fast ? kOnePicture : 0;
    app_.platform.pointerStays = fast;
    if (std::exchange(arrives_, false) && playing_ && until_ == Until::kStep) Arrived();
    if (panel_ && scouting_ == Scout::kNone) panel_->Draw();
    if (!playing_ && !EndSettles()) Wait();
    LeaveIfAsked();
    if (detached_ || passing_ || trial_ || remaking_ || app_.platform.quit) return;
    NoteBattleWindows(app_, battleWindows_);
    const bool battle = app_.battle && !app_.battle->field.hidden;
    if (battle && !inBattle_) ++battles_;
    if (battle != inBattle_) fightsOf_ = battle ? StepNow() : -1;
    inBattle_ = battle;
    WaitPlace at = WhereItWaits(app_, battleWindows_);
    // On the way into a battle that was seen already: from the kept fight nearest to the place.
    if (at.kind == 'B' && mode_ == Mode::kAhead && until_ == Until::kStep && GoalInput() > StepNow() && HasKeptBattle(GoalInput())) putBattle_ = true;
    if (putBattle_) {
        if (!at.kind && battle) return;  // the action ends first
        BackInBattle(at);
        fromX_ = -1;
        LeaveIfAsked();
        at = WhereItWaits(app_, battleWindows_);
    }
    if (!at.kind) return;
    const std::vector<Step>& steps = line_[size_t(segment_)].steps;
    if (step_ >= int(steps.size())) {
        if (segment_ + 1 >= int(line_.size())) {
            if (at.kind == 'A') return;  // the auto combat of the last step runs out
            // The day may still open the window of its event: a pause in between would be one where the game asks for nothing.
            // It has ended all the same: whoever pauses or jumps meanwhile must not look for a next step.
            ended_ = true;
            if (const std::string here = at.Text(); !options_.indexOnly && std::exchange(endsAt_, here) != here) endsSince_ = timeGetTime();
            if (EndSettles()) return;
            watcher_->Before(StepNow(), nullptr, at);
            if (options_.indexOnly) {
                indexReady_ = true;
                options_.remake.empty() ? EndIndex() : RemakeDone();
                app_.platform.quit = true;
                return;
            }
            return Arrived();
        }
        return NextSegment();
    }
    if (at.Text() != steps[size_t(step_)].place) {
        readyAt_ = -1;
        now_ += kIdleStep;
        if (waitedAt_ != at.Text()) waited_ = 0, waitedAt_ = at.Text();
        // The map's loop is busy now and then between its waits: only the waits are counted.
        if (at.kind != 'A' && ++waited_ * kIdleStep > kLostTime) {
            if (OfAnotherBuild(line_[size_t(segment_)])) GoOnAsRecorded(0);
            Stop(Trouble::kLost, CoreGameText("replay.lost", {{"step", StepNow() + 1},
                                                              {"place", at.Text()},
                                                              {"recorded", steps[size_t(step_)].place}}));
        }
        return;
    }
    waited_ = 0, waitedAt_.clear();
    AtStep(at);
    LeaveIfAsked();
    // Here, not at the next pump: the game waits for the player now, so the camera and "play on" can be used.
    if (!playing_) Wait();
}

void Player::Wait() {
    inWait_ = true;
    if (app_.ui.battleFrameMissed && app_.redrawBattle) app_.redrawBattle();
    if (panel_) panel_->Touch();
    Platform& p = app_.platform;
    if (fromX_ < 0) PointerBefore(), p.DrawPointerAt(fromX_, fromY_), p.Refresh();  // on the screen made anew
    while (!playing_ && !detached_ && !p.quit && !passing_) {
        FoldNow();
        if (app_.SurfaceOutdated() && !FollowSize() && AtMap()) return remaking_ = true, fromX_ = -1, void(inWait_ = false);
        if (closing_) {
            AskClosing();
            continue;
        }
        if (CanTry()) return inWait_ = false, BeginTrial();
        p.DispatchMessages();
        if (app_.av) app_.av->Service();  // the opening sound that has ended is let go
        if (app_.battleMusic) app_.battleMusic();
        app_.KeepMusic();
        RunCommands();
        if (leaving_) return CameraBack(), inWait_ = false, Detach();
        WatchChild();
        if (app_.viewer.redrawMap && AtMap()) {
            app_.viewer.redrawMap = false;
            if (app_.redrawMapView) app_.redrawMapView(), app_.wm->UpdateFull(0, 0, p.Width(), p.Height());
        }
        LookAfterIndex();
        EdgeScroll();
        ShowComing();
        ShowWhole();
        panel_->Draw();
        if (!leaveGame_) MsgWaitForMultipleObjects(0, nullptr, FALSE, kWaitSleep, QS_ALLINPUT);
    }
    if (!InLoop()) leaveGame_ = false;  // the game's loop is over already: GameEnded
    if (passing_) return void(inWait_ = false);  // a right click's window: it comes back here
    CameraBack();
    lastReal_ = timeGetTime();
    inWait_ = false;
}

void Player::LookAfterIndex() {
    if (indexReady_ || timeGetTime() - indexLooked_ <= kIndexLookEvery) return;
    indexLooked_ = timeGetTime();
    if (!indexer_) return;
    if (IsRunning(indexer_)) {
        std::error_code ec;
        const auto size = int64_t(fs::file_size(IndexPath(), ec));
        if (ec || std::exchange(indexSize_, size) == size) return;
        ReadIndex();
        if (panel_) panel_->Touch();
        return;
    }
    Forget(indexer_), indexer_ = nullptr;
    indexReady_ = ReadIndex();
    if (!indexReady_ && !ownIndexer_) StartIndexing();  // that copy made it for another way of the recording
    if (panel_) panel_->Touch();
}

bool Player::BattleBefore(const Segment& s, int step) const {
    for (size_t i = size_t(step) + 1; i < s.steps.size(); ++i) {
        const std::string& place = s.steps[i].place;
        if (place.rfind("M1 ", 0) == 0) return false;
        if (InBattle(place[0])) return true;
    }
    return false;
}

void Player::Loaded() {
    under_.clear();
    for (const auto& h : app_.state.game.heroes)
        under_.push_back({h.mixedPosition, h.objectTypeUnder, h.objectBelowFlag, h.objectBelowSetup});
    const auto& p = app_.state.game.players[size_t(app_.state.currentPlayer)];
    selectedHero_ = p.currentHero, selectedTown_ = p.currentTown;
}

// Opening the map selects the player's first hero, whatever the saved game says (the original's advManager::open). A
// recording that went on from its save without a load has the hero or the town that was selected then: what the next
// click does depends on it, so it is selected again here.
bool Player::SelectAsSaved() {
    const auto& p = app_.state.game.players[size_t(app_.state.currentPlayer)];
    if (p.currentHero == selectedHero_ && p.currentTown == selectedTown_) return false;
    return ChooseAs(selectedHero_, selectedTown_);
}

// Both as they are said: with a hero selected the player's record may name a town too.
bool Player::ChooseAs(int hero, int town) {
    if (!app_.viewer.select || !app_.viewer.select(hero, town)) return false;
    if (hero >= 0) app_.state.game.players[size_t(app_.state.currentPlayer)].currentTown = decltype(h3::map::PlayerState::currentTown)(town);
    return true;
}

bool Player::AsRecordedAfterLoad(const Step& s) {
    // A save has the current hero look where its pointer on the map does; in the game that went on it may look elsewhere: into the boat it has
    // just taken. The sum tells where.
    const auto turned = [&] {
        const int hero = app_.state.game.players[size_t(app_.state.currentPlayer)].currentHero;
        if (hero < 0 || size_t(hero) >= app_.state.game.heroes.size() || app_.state.game.heroes[size_t(hero)].isVisible) return false;
        uint8_t& facing = app_.state.game.heroes[size_t(hero)].unk47;
        constexpr uint8_t kFacings = 8;
        const uint8_t was = facing;
        for (facing = 0; facing < kFacings; ++facing)
            if (facing != was && SameAsRecorded(s.state)) return true;
        facing = was;
        return false;
    };
    if (SameAsRecorded(s.state) || turned()) return true;
    const Segment& piece = line_[size_t(segment_)];
    const auto& p = app_.state.game.players[size_t(app_.state.currentPlayer)];
    const int hero = p.currentHero, town = p.currentTown;
    // The player saved and went on: the save put the current hero down on its cell, a load takes it off.
    const auto putDown = [&] {
        app_.heroViewHooks.demobilizeCurrHero();
        return SameAsRecorded(s.state);
    };
    if (putDown()) return true;
    // The player's own load chose the first hero as this one does; the others went on with the one chosen before.
    const bool loaded = step_ == 0 && piece.loaded;
    if (!loaded && SelectAsSaved() && (SameAsRecorded(s.state) || turned() || putDown())) return true;
    // No sum tells: as it stood, by what is known of it.
    loaded ? ChooseAs(hero, town) : ChooseAs(selectedHero_, selectedTown_);
    if (!loaded && step_ == 0 && SavedByWindow(piece)) app_.heroViewHooks.demobilizeCurrHero();
    return false;
}

static std::string SaveNameOf(const Segment& s);

// The save window puts the hero down and gives the save's name its extension, the quick save (SodSpQuickSave) does neither.
bool Player::SavedByWindow(const Segment& s) const {
    const auto known = std::find_if(way_.states.begin(), way_.states.end(), [&](const auto& state) { return state.first == s.save; });
    Snapshot was;
    constexpr size_t kHead = 0x10000;
    return store_ && known != way_.states.end() && store_->ReadSnapshot(known->second, was) &&
           std::string(was.game.begin(), was.game.begin() + ptrdiff_t(std::min(kHead, was.game.size()))).find(SaveNameOf(s) + '\0') != std::string::npos;
}

// --- a recording of another build ---

// A repair of the game or of the sums makes them others: such a recording is held to the random numbers, the places and the recorded states.
bool Player::OfAnotherBuild(const Segment& s) const { return !remake_ && s.build != ThisBuild(); }

bool Player::LikeTheFile(const std::string& name, int32_t turnOf) {
    const auto known = std::find_if(way_.states.begin(), way_.states.end(), [&](const auto& s) { return s.first == name; });
    Snapshot shot;
    if (!store_ || known == way_.states.end() || !store_->ReadSnapshot(known->second, shot)) return true;
    const std::string differs = StatesDiffer(Recorder(app_, "", false).State(turnOf).game, shot.game);
    if (differs.empty()) return true;
    app_.Log("replay: before step " + std::to_string(StepNow() + 1) + " the game is another than recorded: " + differs);
    return false;
}

// Another build's sums that were this one's so far: a kept state with another sum is a wrong state, not another way to count.
bool Player::TrustsSums() const { return sumsHold_ && !otherSums_; }

bool Player::OtherSum() {
    if (!otherSums_++) app_.Log("replay: another build's state sum is not this one's, first at step " + std::to_string(StepNow() + 1));
    return true;
}

void Player::GoOnAsRecorded(int turn) {
    const Checkpoint* next = nullptr;
    const auto order = [](const Checkpoint& c) { return Entry::OrderOf(c.step, c.turn); };
    const int from = std::max(Entry::OrderOf(StepNow(), turn), wentOnAt_ + 1);
    const std::vector<Checkpoint> all = Checkpoints();
    const auto own = [this](const Checkpoint& c) {  // kept by this build on its way: not what was recorded
        return std::any_of(kept_.begin(), kept_.end(), [&](const Checkpoint& k) { return k.file == c.file; });
    };
    for (const Checkpoint& c : all)
        if (order(c) >= from && !own(c) && (!next || order(c) < order(*next))) next = &c;
    if (!next) return;
    const int step = StepNow() + 1;
    app_.Log("replay: this build goes another way at step " + std::to_string(step) + ", on from the recorded state at step " + std::to_string(next->step + 1));
    ++wentOn_;
    wentOnAt_ = order(*next);
    notice_ = CoreGameText("replay.wentOn", {{"step", step}});
    noticeEnds_ = 0;
    start_ = *next;
    load_ = start_.file;
    loadAgain_ = true, leaveGame_ = false;
    app_.VideoClose();  // the results' film: its window goes without its own closing
    throw LeaveGame{-1};
}

void Player::ServiceNotice() {
    constexpr uint32_t kNoticeTime = 10000;
    if (notice_.empty() || !playing_ || mode_ != Mode::kShow) return;
    if (!noticeEnds_) {
        noticeEnds_ = timeGetTime() + kNoticeTime;
    } else if (int32_t(timeGetTime() - noticeEnds_) >= 0) {
        notice_.clear();
        if (panel_) panel_->Touch();
    }
}

// A piece without a version has either rule (recorder.h kStateSums): builds of both may have gone on in one file.
bool Player::SameHash(uint64_t state) {
    const bool same = SameHash(state, line_[size_t(segment_)]);
    sumsHold_ = sumsHold_ || same;
    return same;
}
bool Player::SameHash(uint64_t state, const Segment& piece) {
    if (piece.sums) return piece.sums <= kStateSums && GameStateHash(app_, piece.sums < kStateSums) == state;
    for (const bool older : {olderStates_, !olderStates_})
        if (GameStateHash(app_, older) == state) return olderStates_ = older, true;
    return false;
}

bool Player::OldTownEnd() {
    const Segment& piece = line_[size_t(std::min(segment_, int(line_.size()) - 1))];
    if (!(piece.sums ? piece.oldTownEnd : olderStates_ || oldTownEnd_)) return false;
    return townEndAsked_ = true;
}

// What a hero stood on last stays in its record while it is off its cell, and nothing reads it there. Opening the map
// puts the current hero down and takes it up again, so it is newer than in the game that was saved.
bool Player::SameAsRecorded(uint64_t state) {
    if (SameHash(state)) return true;
    const auto swapUnder = [&] {
        auto& heroes = app_.state.game.heroes;
        for (size_t i = 0; i < heroes.size() && i < under_.size(); ++i) {
            h3::game::HeroState& h = heroes[i];
            if (h.isVisible) continue;
            std::swap(h.mixedPosition, under_[i].position);
            std::swap(h.objectTypeUnder, under_[i].type);
            std::swap(h.objectBelowFlag, under_[i].flag);
            std::swap(h.objectBelowSetup, under_[i].setup);
        }
    };
    swapUnder();
    if (SameHash(state)) return true;
    swapUnder();
    return false;
}

// H3_REPLAY_STATES: a folder for the state's bytes at every stop, to look into a difference.
void Player::KeepState(const std::string& name) const {
    const char* folder = std::getenv("H3_REPLAY_STATES");
    if (!folder) return;
    std::vector<uint8_t> state;
    GameStateBytes(app_, state, olderStates_);
    std::ofstream f(std::string(folder) + "\\" + name + (sinceLoad_ ? "_load" : "") + ".bin", std::ios::binary);
    f.write(reinterpret_cast<const char*>(state.data()), std::streamsize(state.size()));
}

void Player::AtStep(const WaitPlace& at) {
    if (!app_.heroViewHooks.demobilizeCurrHero) return;  // the map is still being opened
    Step& s = line_[size_t(segment_)].steps[size_t(step_)];
    if (readyAt_ < 0) {
        readyAt_ = now_;
        if (tellSteps_) app_.Log("replay: at step " + std::to_string(StepNow()) + " " + std::to_string(timeGetTime()) + " game " + std::to_string(int64_t(now_)));
        // A way that begins with a save goes on from it without a load: the save put the hero down, the load has taken it up again
        // and has selected the first one.
        if (remake_ && sinceLoad_ && step_ == 0 && !line_[size_t(segment_)].loaded) {
            SelectAsSaved();
            app_.heroViewHooks.demobilizeCurrHero();
        }
        const bool same = !sinceLoad_ || !s.hasState || remake_ || AsRecordedAfterLoad(s);
        if (remake_ && !s.stateFile.empty()) RemakeState(s.stateFile);
        if (s.hasState) KeepState("step_" + std::to_string(StepNow()));
        if (!same) {
            // An earlier save may do; one the player loaded there is the only way (what differs is told at the step),
            // and so is one that was tried before.
            const bool only = step_ == 0 && line_[size_t(segment_)].loaded;
            const bool tried = std::find(bad_.begin(), bad_.end(), start_.file) != bad_.end();
            const bool earlier = start_.step > 0 && !only && !tried;
            if (OfAnotherBuild(line_[size_t(segment_)]) && !(earlier && TrustsSums()))
                app_.Log("replay: step " + std::to_string(StepNow() + 1) + ": the sum of another build, the loaded state is taken");
            else if (earlier)
                return Restart(true);
        }
        ScrollAsRecorded(s);
        if (std::exchange(covered_, false) && mode_ == Mode::kShow) {
            app_.platform.showNothing = false;
            app_.wm->UpdateFull(0, 0, app_.platform.Width(), app_.platform.Height());
        }
        if (memory_.empty() || !watcher_->Remember(std::exchange(memory_, ""), StepNow())) watcher_->Before(StepNow(), &s, at);
        // Not while a line is typed into the chat: a saved game has no half of it, and the rest of the letters would be the map's keys.
        const auto* map = app_.wm ? dynamic_cast<const h3::ui::advmap::AdvWindow*>(app_.wm->tailWindow) : nullptr;
        const bool typing = map && map->chatEdit && map->chatEdit->hasFocus;
        if (options_.indexOnly && !remake_ && at.kind == 'M' && at.windows == 1 && !sinceLoad_ && s.hasState && !typing)
            KeepCheckpoint(StepNow(), BattleBefore(line_[size_t(segment_)], step_));
        if (std::exchange(pauseNext_, false)) return Arrived();
        if (ReachedGoal(s)) return Arrived();
        if (mode_ == Mode::kAhead) SkipFrames(options_.indexOnly || StepNow() < DrawnFrom());
        if (panel_) panel_->Touch();
        if (mode_ == Mode::kShow && app_.ui.battleFrameMissed && app_.redrawBattle) app_.redrawBattle();  // what the action ends with
    }
    // The map that was just opened throws away what came before its first turn of the loop.
    if (mode_ == Mode::kAhead && sinceLoad_ && now_ - readyAt_ < kSettleTime) return;
    if (mode_ == Mode::kShow) {
        const Pace pace = PaceIn(app_, at.kind);
        const bool key = s.input.kind == Input::kKey;
        MovePointer(s, (now_ - readyAt_) / (key ? pace.key : pace.pointer));
        if (now_ - readyAt_ < (key ? pace.key : pace.pointer + pace.rest)) return;
        // Two clicks at one place are not to become a double one.
        constexpr int kOnePlace = 8;
        if (const Input in = Placed(s); !key && std::abs(in.x - fromX_) < kOnePlace && std::abs(in.y - fromY_) < kOnePlace && now_ - inputAt_ < kPause) return;
    }
    Perform(s);
}

Player::Stand Player::Now() const {
    const auto& d = app_.state.game.date;
    constexpr int kDaysPerWeek = 7, kDaysPerMonth = 28;
    Stand n;
    n.day = (int(d.month) - 1) * kDaysPerMonth + (int(d.week) - 1) * kDaysPerWeek + int(d.day);
    n.player = app_.state.currentPlayer;
    n.battle = battles_;
    if (inBattle_ && app_.battle) n.round = app_.battle->turnNumber;
    return n;
}

bool Player::ReachedGoal(const Step& next) const {
    const Stand now = Now();
    switch (until_) {
    case Until::kAction:
        return told_;
    case Until::kStep:
        return StepNow() >= untilStep_;  // its turns are begun by now
    case Until::kBattle:
        return now.battle != from_.battle && InBattle(next.kind);
    case Until::kRound:
        return from_.round != now.round && next.kind != 'W';
    case Until::kTurn:
        return next.kind == 'M' && (now.day != from_.day || now.player != from_.player);
    case Until::kDay:
        return next.kind == 'M' && now.day != from_.day;
    case Until::kSelected:
        return next.kind != 'M' || next.windows != 1 || StepNow() >= untilStep_ || !OtherSelected();
    case Until::kEnd:
        break;
    }
    return false;
}

// The adventure screen's right panel: a row of the lists is where this screen has it (AdvWindow::AddLists), the rest
// keeps its place from the right and the bottom.
void Player::PlaceInPanel(int& x, int& y, const h3::ui::ScreenLayout& was, const h3::ui::ScreenLayout& now) {
    constexpr int kListTop = 212, kLongListTop = 196, kRow = 32, kRows = 5, kButtonsX = 677, kButtonsEnd = 745,
                  kBarTop = 575;
    const bool rows = y >= kListTop && y < kListTop + kRow * kRows && (x < kButtonsX || x >= kButtonsEnd);
    x += now.w - was.w;
    if (rows && x - (now.w - was.w) < kButtonsX && h3::ui::Lists().Long())
        y += kLongListTop - kListTop;
    else if (y >= kBarTop)
        y += now.h - was.h;
}

// The recorded clicks are what the game was given: places of the top window's canvas (Window::OwnCanvas). In most windows and in a battle that is 800x600
// in the middle, the same on every screen. The map and a few windows (HD's taller than 600) have the whole screen: on another one the map's cells and
// these windows lie around another middle, and the map's lists and buttons stand at the right edge. A `plain` place is turned by the window itself.
// A place of the map's screen, on the map itself or in its panels, at another size of the screen.
void Player::PlaceOnMapScreen(int& x, int& y, const h3::ui::ScreenLayout& was, const h3::ui::ScreenLayout& now) {
    using h3::ui::ScreenLayout;
    if (x < was.w - ScreenLayout::kPanelsW + kMapEdge && y < was.h - ScreenLayout::kPanelsH + kMapEdge)
        x += (now.viewCX - was.viewCX) * ScreenLayout::kTile, y += (now.viewCY - was.viewCY) * ScreenLayout::kTile;
    else
        PlaceInPanel(x, y, was, now);
}

Input Player::Placed(const Step& s) const {
    Input in = s.input;
    if (in.kind == Input::kKey) return in;
    const h3::ui::ScreenLayout& now = h3::ui::Layout();
    const Segment& seg = line_[size_t(segment_)];
    const bool other = seg.width > 0 && (seg.width != now.w || seg.height != now.h);
    const h3::ui::ScreenLayout was = other ? h3::ui::ScreenLayout::Of(seg.width, seg.height) : now;
    const h3::ui::Window* top = app_.wm ? app_.wm->tailWindow : nullptr;
    // A file made at 800x600 before the windows below wrote their places as the original's: there they are the same, but in the system options.
    const bool older = other && was.w == h3::ui::ScreenLayout::kBaseW && was.h == h3::ui::ScreenLayout::kBaseH &&
                       !dynamic_cast<const h3::ui::screens::SystemOptionsWindow*>(top);
    const auto move = [&](int& x, int& y) {
        if (other && !in.plain && top && top->played) {
            top->PlacePlayed(x, y);
            if (app_.wm->InputCanvas() != h3::ui::Canvas::kWhole) app_.wm->FromInputCanvas(x, y);
            return;
        }
        const bool onMap = s.kind == 'M' && s.windows == 1;
        const int wasX = x, wasY = y;
        bool placed = in.plain;  // by the window itself: nothing is left to move
        if ((in.plain || older) && top) {
            top->PlaceHere(x, y);
            int px = x, py = y;
            placed = placed || top->OriginalPlace(px, py) == h3::ui::Window::Whose::kMoved;
        }
        if (other && !in.plain && !onMap && top && x == wasX && y == wasY) top->PlaceFrom(was, x, y);
        // On a window's own canvas (800x600 or the battle's) a position is the same at every size of the screen.
        if (app_.wm && app_.wm->InputCanvas() != h3::ui::Canvas::kWhole) {
            app_.wm->FromInputCanvas(x, y);
        } else if (!other || placed) {
            return;
        } else if (onMap) {
            PlaceOnMapScreen(x, y, was, now);
        } else {
            x += now.centerX - was.centerX, y += now.centerY - was.centerY;
        }
    };
    move(in.x, in.y);
    if (in.kind == Input::kDrag) move(in.x2, in.y2);
    return in;
}

// The pointer after a load: where the last click before this step was, as if the way here had been played.
void Player::PointerBefore() {
    if (fromX_ >= 0) return;
    fromX_ = fromY_ = 0;
    const WaitPlace at = WhereItWaits(app_, battleWindows_);
    int step = step_;
    for (int g = segment_; g >= 0; step = --g >= 0 ? int(line_[size_t(g)].steps.size()) : 0)
        while (--step >= 0) {
            const Step& s = line_[size_t(g)].steps[size_t(step)];
            if (s.input.kind == Input::kKey) continue;
            const bool onMap = s.kind == 'M' && s.windows == 1;
            Input in = s.input;
            if (onMap && at.kind == 'M' && at.windows == 1) {
                in = Placed(s);
            } else if (onMap) {  // a window is open by now: it is not asked where the map's place is
                const Segment& seg = line_[size_t(g)];
                const h3::ui::ScreenLayout& now = h3::ui::Layout();
                if (seg.width > 0 && (seg.width != now.w || seg.height != now.h)) {
                    const h3::ui::ScreenLayout was = h3::ui::ScreenLayout::Of(seg.width, seg.height);
                    PlaceOnMapScreen(in.x, in.y, was, now);
                    if (in.kind == Input::kDrag) PlaceOnMapScreen(in.x2, in.y2, was, now);
                }
            } else {  // a window's canvas is the middle's 800x600
                const h3::ui::ScreenLayout& now = h3::ui::Layout();
                in.x += now.centerX, in.x2 += now.centerX, in.y += now.centerY, in.y2 += now.centerY;
            }
            const bool drag = in.kind == Input::kDrag;
            fromX_ = std::max(0, drag ? in.x2 : in.x), fromY_ = std::max(0, drag ? in.y2 : in.y);
            return;
        }
}

void Player::MovePointer(const Step& s, double part) {
    if (s.input.kind == Input::kKey) return;
    PointerBefore();
    const Input in = Placed(s);
    part = std::min(1.0, std::max(0.0, part));
    part = part * part * (3 - 2 * part);  // slow, fast, slow
    const int x = int(std::lround(fromX_ + (in.x - fromX_) * part)),
              y = int(std::lround(fromY_ + (in.y - fromY_) * part));
    app_.platform.DrawPointerAt(x, y);
    app_.platform.Refresh();
}

// The computers' moves follow the size the recording was made at (h3::ui::RulesLayout), not this screen's.
std::vector<int32_t> Player::ConfigWords() const {
    const auto& config = app_.data.early.startup.prefs.config;
    const int32_t* words = reinterpret_cast<const int32_t*>(&config);
    return {words, words + sizeof config / sizeof(int32_t)};
}

void Player::PlayAtItsSize() {
    const Segment& s = line_[size_t(segment_)];
    if (s.width <= 0) return h3::ui::SetRulesLayout(nullptr);
    const h3::ui::ScreenLayout& now = h3::ui::Layout();
    if (&h3::ui::RulesLayout() == &now && (now.w != s.width || now.h != s.height))
        app_.Log("replay: the computers play by the recording's " + std::to_string(s.width) + "x" + std::to_string(s.height));
    playedAt_ = h3::ui::ScreenLayout::Of(s.width, s.height);
    playedAt_.hd = now.hd;
    h3::ui::SetRulesLayout(&playedAt_);
}

void Player::BeginSegment(uint32_t rng) {
    started_ = true;
    PlayAtItsSize();
    SetConfig(line_[size_t(segment_)].config);
    const std::vector<uint32_t>& tempers = line_[size_t(segment_)].heroes;
    for (size_t i = 0; i < tempers.size(); ++i) SetHeroTemper(app_, i, tempers[i]);
    for (const auto& [hero, worth] : line_[size_t(segment_)].worths) SetHeroWorth(app_, size_t(hero), worth);
    // What the steps before the checkpoint changed.
    const std::vector<Step>& steps = line_[size_t(segment_)].steps;
    for (int i = 0; i < step_; ++i) ChangeSettings(steps[size_t(i)]);
    app_.buildAllBuildings = app::replay::BuildsAll(line_, segment_, step_) ? 1 : 0;
    // At a turn between two steps: what the turns before it changed is told with the step to come.
    if (start_.turn && step_ < int(steps.size()))
        for (const auto& [hero, worth] : steps[size_t(step_)].worths) SetHeroWorth(app_, size_t(hero), worth);
    shown_.Seed(kShownSeed);
    app_.state.game.rng.Seed(rng);
}

void Player::SetConfig(const std::vector<std::pair<int, int32_t>>& config) {
    int32_t* words = reinterpret_cast<int32_t*>(&app_.data.early.startup.prefs.config);
    constexpr int kWords = int(sizeof app_.data.early.startup.prefs.config / sizeof(int32_t));
    for (const auto& [index, value] : config)
        if (index >= 0 && index < kWords) words[index] = value;
}

void Player::ChangeSettings(const Step& s) {
    SetConfig(s.config);
    for (const auto& [hero, bits] : s.heroes) SetHeroTemper(app_, size_t(hero), bits);
    for (const auto& [hero, worth] : s.worths) SetHeroWorth(app_, size_t(hero), worth);
    if (!s.options.empty()) app_.SetModOptions(s.options);
}

void Player::AtTurn(int32_t player) {
    if (detached_) return;  // the viewer's own game
    LeaveIfAsked();  // asked for since the last pump: nothing is judged here any more
    if (toPut_) {
        const bool begins = !app_.state.game.players[size_t(player)].human;
        if (!begins) return;  // a player's has begun long before, and MapBack comes when it takes messages
        MapBack();
    } else if (!app_.state.game.players[size_t(player)].human) {
        KeepTurn();
    }
    if (segment_ >= int(line_.size())) return;
    PlayAtItsSize();
    const std::vector<Step>& steps = line_[size_t(segment_)].steps;
    const std::vector<Turn>& turns = step_ < int(steps.size()) ? steps[size_t(step_)].turns
                                                               : line_[size_t(segment_)].turns;
    if (turnsBegun_ < int(turns.size())) {
        const Turn& t = turns[size_t(turnsBegun_)];
        if (!started_ && start_.turn)
            BeginSegment(t.rng);
        else if (!started_)
            SetConfig(line_[size_t(segment_)].config);  // the first step seeds
        const bool another = OfAnotherBuild(line_[size_t(segment_)]), loadedHere = start_.turn && sinceLoad_;
        const bool same = !t.hasState || SameHash(t.state) || remake_ || (another && !(loadedHere && TrustsSums()) && OtherSum() && (loadedHere || LikeTheFile(t.file, player)));
        if (remake_) {
            remake_->Turn(segment_, step_, turnsBegun_, GameStateHash(app_));
            if (!t.file.empty()) RemakeState(t.file, player);
        }
        if (t.hasState) KeepState("turn_" + std::to_string(StepNow()) + "_" + std::to_string(player));
        if (loadedHere && !same) Restart(true);
        if (started_ && !differed_ && (!same || app_.state.game.rng.State() != t.rng || t.player != player)) {
            if (another) GoOnAsRecorded(turnsBegun_ + 1);
            differed_ = true;
            Stop(Trouble::kDiffers,
                 CoreGameText("replay.differs.turn", {{"day", t.day}, {"player", ToUtf8(app_.ColorName(player))}}));
        }
        if (start_.turn) sinceLoad_ = false;
    }
    ++turnsBegun_;
    if (memory_.empty()) watcher_->Turn(StepNow(), turnsBegun_, player);  // else the load's own: the watcher will know that turn
    const bool computer = !app_.state.game.players[size_t(player)].human;
    // Past a piece's last step another turn may run than the recorded one after it, where a save was loaded: not the place that was asked for.
    const bool own = step_ < int(steps.size()) || PieceEndingWith(untilStep_, untilTurn_) == segment_;
    const bool there = own && until_ == Until::kStep && untilTurn_ && StepNow() == untilStep_ && turnsBegun_ >= untilTurn_ + (untilPart_ || untilAction_ ? 1 : 0);
    if (std::exchange(pauseNext_, false)) {
        if (computer) ShowTurn();
        return Pause();
    }
    if (playing_ && computer && (there || (until_ == Until::kTurn && player != from_.player))) {
        Arrived();
        if (!playing_) ShowTurn();
        Wait();
    }
}

// The game shows a computer's banner with its first thought only: stopped before it, the one of the turn before would stay.
void Player::ShowTurn() {
    const Platform::Hold whole(app_.platform);
    if (app_.viewer.showTurn) app_.viewer.showTurn();
}

// The generator and the state against the recording's: the first difference of a segment is told, the rest follows from
// it.
bool Player::Check(const Step& s, const WaitPlace& at) {
    if (differed_) return false;
    const bool rng = app_.state.game.rng.State() == s.rng;
    if (remake_) {
        if (s.hasState) SameHash(s.state), remake_->Step(segment_, step_, GameStateHash(app_));  // SameHash: which way of counting the file has
        if (!rng) RemakeFails("step " + std::to_string(StepNow() + 1) + " at " + at.Text() + ": other random numbers");
        return rng;
    }
    // On the way to a place the state is looked at on the map and now and then in a battle: it is dear, and a difference stays.
    constexpr int kBattleStates = 16;
    const bool look = mode_ == Mode::kShow || options_.indexOnly || at.kind == 'M' || step_ % kBattleStates == 0;
    // Before 2026-12-26 the army of a beaten object changed on the map only after the results window: that one step is not compared.
    const bool olderResults = olderStates_ && s.kind == 'W' && step_ > 0 && InBattle(line_[size_t(segment_)].steps[size_t(step_ - 1)].kind);
    const bool state = !s.hasState || !look || olderResults || SameHash(s.state);
    if (rng && state) return true;
    if (OfAnotherBuild(line_[size_t(segment_)])) {
        if (!state) OtherSum();
        if (rng && (s.stateFile.empty() || LikeTheFile(s.stateFile))) return true;
        GoOnAsRecorded(0);
    }
    differed_ = true;
    app_.Log("replay: step " + std::to_string(StepNow()) + " at " + at.Text() + " differs from the recording (" +
             (state ? "" : "the state") + (!state && !rng ? ", " : "") + (rng ? "" : "the generator") + ")");
    if (!options_.indexOnly)
        Stop(Trouble::kDiffers, CoreGameText("replay.differs", {{"step", StepNow() + 1}, {"place", at.Text()}}));
    return false;
}

// The map scrolled at the screen's edge before this step: the click is a cell of that view. The view's middle stays on a screen of another size.
void Player::ScrollAsRecorded(const Step& s) {
    if (!s.hasView || !app_.viewer.scrolled) return;
    const h3::ui::ScreenLayout& now = h3::ui::Layout();
    const Segment& seg = line_[size_t(segment_)];
    const h3::ui::ScreenLayout was = seg.width > 0 ? h3::ui::ScreenLayout::Of(seg.width, seg.height) : now;
    app_.viewer.scrolled(s.viewX + was.viewCX - now.viewCX, s.viewY + was.viewCY - now.viewCY, s.viewZ);
}

void Player::Perform(Step& s) {
    Platform& p = app_.platform;
    h3::Random& rng = app_.state.game.rng;
    if (std::getenv("H3_REPLAY_TIMES")) app_.Log("replay: at " + std::to_string(StepNow()) + " " + s.place + " " + std::to_string(GetTickCount64()) + " ms");
    if (!started_) BeginSegment(s.rng);
    KeepBattle();
    KeepMap();
    const uint64_t cpu = CpuMs();
    if (mode_ == Mode::kAhead && costOf_ >= 0 && costOf_ == StepNow() - 1) costs_[costOf_] = float(cpu - costWas_);
    costOf_ = mode_ == Mode::kAhead ? StepNow() : -1, costWas_ = cpu;
    ChangeSettings(s);
    WaitPlace at;
    at.kind = s.kind, at.windows = s.windows, at.a = s.a, at.b = s.b, at.c = s.c;
    const bool making = remake_ != nullptr;
    if (!Check(s, at) && (making || (trouble_ == Trouble::kDiffers && !playing_))) return;  // shown first; "play" goes on from it
    for (uint32_t i = 0; i < s.skip; ++i) rng.Next();
    ScrollAsRecorded(s);  // the pointer shown on its way may have scrolled the map itself
    watcher_->Did(StepNow(), s);
    ++step_;
    turnsBegun_ = 0;
    readyAt_ = -1;
    sinceLoad_ = false;
    if (mode_ == Mode::kAhead) now_ += kPause;
    inputAt_ = now_;
    p.heldByScript = s.input.qualifiers;
    typed_ = s.input.character;
    double_ = s.input.isDouble;
    const Input in = Placed(s);
    if (in.kind == Input::kKey) {
        const long lp = long(1 | (unsigned(in.scan) << 16));
        p.Feed(WM_KEYDOWN, lp);
        p.Feed(WM_KEYUP, long(unsigned(lp) | kKeyReleased));
        return;
    }
    const bool right = in.kind == Input::kRightClick, drag = in.kind == Input::kDrag;
    p.SetMouse(in.x, in.y);
    p.FeedMouse(WM_MOUSEMOVE, in.x, in.y);
    p.FeedMouse(right ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, in.x, in.y);
    fromX_ = in.x, fromY_ = in.y;
    if (drag) {
        p.SetMouse(in.x2, in.y2);
        p.FeedMouse(WM_MOUSEMOVE, in.x2, in.y2);
        fromX_ = in.x2, fromY_ = in.y2;
    }
    p.FeedMouse(right ? WM_RBUTTONUP : WM_LBUTTONUP, fromX_, fromY_);
}

static std::string SaveNameOf(const Segment& s) {  // of "0005_NAME.GM1"
    return s.save.substr(s.save.find('_') + 1);
}

// --- the states made anew ---

void Player::RemakeState(const std::string& name, int32_t turnOf) {
    remake_->State(name, Recorder(app_, "", false).State(turnOf).game);
}

void Player::GameSaved(const std::string& name) {
    if (!remake_) return;
    // The next one of the way, if it is that: the game writes others too, before a battle.
    size_t n = 0;
    for (const Segment& s : line_)
        for (const Segment::Save& save : s.saves)
            if (n++ == automaticSaves_) {
                if (save.file == name) remake_->AutomaticSave(automaticSaves_++, Recorder(app_, "", false).State().game);
                return;
            }
}

void Player::RemakeFails(const std::string& why) {
    app_.Log("remake: NOT made: the steps do not lead the same way in this build: " + why);
    remake_.reset();
    app_.platform.quit = true;
}

void Player::RemakeDone() {
    if (!remake_) return;
    if (townEndAsked_) remake_->OldTownEnd();
    std::string error;
    if (remake_->Write(&error))
        app_.Log("remake: " + options_.remake + ": " + std::to_string(remake_->Told()) + " sums, " + std::to_string(remake_->Changed()) + " of them others than before");
    else
        app_.Log("remake: NOT made: " + error);
    remake_.reset();
}

// The player's save that begins a segment, as far as the state tells of it: the game's name is the save's now, and the
// save window puts the current hero down on its cell.
bool Player::Saved(const Segment& next, const Step& first) {
    if (!first.hasState || SameHash(first.state, next)) return true;
    const bool another = OfAnotherBuild(next), byWindow = another && SavedByWindow(next);
    // The save window's name has the extension, the quick save's has not.
    const std::string whole = SaveNameOf(next);
    const auto named = [&] {
        for (const std::string& name : {fs::path(whole).stem().string(), whole}) {
            app_.state.rest.saveName = name;
            if (SameHash(first.state, next)) return true;
        }
        return false;
    };
    if (named()) return true;
    if ((!another || byWindow) && app_.heroViewHooks.demobilizeCurrHero) app_.heroViewHooks.demobilizeCurrHero();
    if (named()) return true;
    // Another build's sum: what is known of the save. Without its name every later sum would be another one too.
    if (another) app_.state.rest.saveName = byWindow ? whole : fs::path(whole).stem().string();
    return another;
}

// The next segment goes on from here when this is the state it starts with; else its saved game is loaded.
void Player::NextSegment() {
    const Step* first = nullptr;
    for (int i = segment_ + 1; i < int(line_.size()) && !first; ++i)
        if (!line_[size_t(i)].steps.empty()) first = &line_[size_t(i)].steps.front();
    const WaitPlace at = WhereItWaits(app_, battleWindows_);
    if (remake_ && at.kind == 'A') return;  // the auto combat of the last step runs out
    for (int i = segment_ + 1; remake_ && i < int(line_.size()); ++i) {
        // What the player's save did to the game: its name, the hero on its cell.
        const std::string whole = SaveNameOf(line_[size_t(i)]);
        const bool extension = SavedByWindow(line_[size_t(i)]);
        app_.state.rest.saveName = extension ? whole : fs::path(whole).stem().string();
        if (extension && app_.heroViewHooks.demobilizeCurrHero) app_.heroViewHooks.demobilizeCurrHero();
        RemakeState(line_[size_t(i)].save);
        if (!line_[size_t(i)].steps.empty()) break;
    }
    if (!first) {
        segment_ = int(line_.size()) - 1, step_ = int(line_.back().steps.size());
        return;
    }
    const Segment& next = line_[size_t(segment_ + 1)];
    const bool here = !next.loaded && at.Text() == first->place && (remake_ || Saved(next, *first));
    if (!here && at.kind == 'A') return;
    // In a recording's file each piece goes on from the save before it; in a folder the player may have loaded any other one.
    goesOn_ = store_ || !next.loaded;
    ++segment_, step_ = 0;
    while (line_[size_t(segment_)].steps.empty()) ++segment_, goesOn_ = goesOn_ && (store_ || !line_[size_t(segment_)].loaded);
    if (here) {
        started_ = differed_ = goesOn_ = false;
        readyAt_ = -1;
        return;
    }
    Restart(false);
}

// Another saved game: the game's loop is left as by its menu, and oldmain asks SaveToLoad.
void Player::Restart(bool earlier) {
    if (earlier) {
        app_.Log("replay: " + start_.file + " is not the recorded state");
        bad_.push_back(start_.file);
        // One turn's save that is not it: the others of the same day's turns cost a load each and are no better.
        if (start_.turn)
            for (const Checkpoint& c : Checkpoints())
                if (c.turn && c.step == start_.step) bad_.push_back(c.file);
        if (const std::optional<Checkpoint> c = CheckpointFor(start_.step, start_.turn)) start_ = *c;
    } else {
        const std::string file = FileNamed(line_[size_t(segment_)].save);
        start_ = {Global(segment_, 0), 0, file};
    }
    load_ = start_.file;
    loadAgain_ = true, leaveGame_ = false;
    covered_ = app_.platform.showNothing = true;  // the picture stays until the saved game stands: no loading screen
    app_.Log("replay: loads " + load_ + " for step " + std::to_string(start_.step));
    app_.VideoClose();  // the results' film: its window goes without its own closing
    throw LeaveGame{-1};
}

void Player::GameEnded() {
    if (trial_) {  // won, lost or left in a trial
        TrialOver();
        return;
    }
    if (loadAgain_ || detached_ || ScoutLost()) return;
    ended_ = over_ = true;
    if (options_.indexOnly) {
        indexReady_ = true;
        options_.remake.empty() ? EndIndex() : RemakeDone();
        return;
    }
    Arrived();
    if (!app_.platform.quit) Wait();
}

// Where it was to go: stands there, or goes on when the goal was only the start's.
void Player::Arrived() {
    if (ScoutArrived()) return;
    const bool start = mode_ == Mode::kAhead;
    if (start) SetMode(Mode::kShow);
    playing_ = false;
    Platform& p = app_.platform;
    if (start && p.input) p.input->head = p.input->tail;  // a move of the pointer is nothing that waits to be taken
    PointerBefore();
    fromX_ = std::min(fromX_, p.Width() - 1);
    p.DrawPointerAt(fromX_, fromY_);
    p.Refresh();
    if (panel_) panel_->Touch(), panel_->Draw();
    const bool goOn = std::exchange(goOn_, false) && trouble_ == Trouble::kNone;
    reached_ = {-1};
    if (until_ == Until::kStep && trouble_ == Trouble::kNone) reached_ = {untilStep_, untilTurn_, beginsAt_ == untilStep_ ? EntryPlace::kBegins : untilPart_, untilAction_};
    reachedAt_ = {StepNow(), turnsBegun_};
    restSince_ = timeGetTime();
    if (!shownOnce_) {
        shownOnce_ = true;
        if (!app_.opt.hidden) p.ShowWindowNow();
        TellReady(options_.replaces, uintptr_t(p.Hwnd()));
        if (options_.backTo != options_.replaces) TellReady(options_.backTo, uintptr_t(p.Hwnd()));
        if (options_.playing) Play();
    }
    app_.Log("replay: stands before step " + std::to_string(StepNow()) + " of " + std::to_string(total_) + " at " + std::to_string(GetTickCount64()) + " ms, " + std::to_string(CpuMs()) + " ms of the processor");
    if (const auto next = std::exchange(nextJump_, nullptr)) return goOn_ = goOn, next();
    if (const auto then = std::exchange(afterArrive_, nullptr)) then();
    if (goOn) Play();
    LetGo();
}

void Player::Stop(Trouble what, const std::string& text) {
    if (scouting_ == Scout::kGoes) {
        app_.Log("replay: ahead: " + text);
        return ScoutBack();
    }
    if (mode_ == Mode::kAhead && !options_.indexOnly) SetMode(Mode::kShow);
    trouble_ = what;
    troubleText_ = text;
    nextJump_ = nullptr;
    app_.Log("replay: " + text);
    if (options_.indexOnly) {
        indexReady_ = true;
        if (options_.remake.empty()) EndIndex(ToUtf8(text));
        else if (remake_) RemakeFails(text);
        app_.platform.quit = true;
        return;
    }
    if (!shownOnce_) return Arrived();
    playing_ = false;
    if (panel_) panel_->Touch();
}

}  // namespace app::replay
