// See recorder.h.
#include "app/recorder.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <intrin.h>
#include <optional>

#include "app/app.h"
#include "app/replay/folder.h"
#include "app/replay/recording.h"
#include "app/win.h"
#include "h3/game/game_unsaved.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/net_rules.h"
#include "h3/mod/sodsp_state.h"
#include "h3/play/game_state.h"
#include "h3/res/gzip_writer.h"
#include "h3/save/save_game.h"
#include "h3/save/sodsp_save.h"
#include "h3/ui/advmap/adv_window.h"
#include "h3/ui/combat/combat_manager.h"
#include "h3/ui/layout.h"

namespace app {

namespace fs = std::filesystem;

namespace {

// Steps on the map without a turn, a save or a battle between two states; H3_RECORD_STATE_EVERY for the tests.
int StateEvery() {
    constexpr int kSteps = 200;
    const char* other = std::getenv("H3_RECORD_STATE_EVERY");
    return other ? std::max(1, std::atoi(other)) : kSteps;
}
constexpr uint32_t kShiftMask = 0xff;  // the most numbers skipped at a decision

struct MemorySave : h3::save::SaveFile {
    explicit MemorySave(std::vector<uint8_t>& d) : data(d), size(d.size()) {}
    int32_t Write(const void* p, int32_t n) override {
        last = size;
        if (!p || n <= 0) return n;
        constexpr size_t kGrowth = 2;
        if (size + size_t(n) > data.size()) data.resize(std::max(data.capacity(), (size + size_t(n)) * kGrowth));
        std::memcpy(data.data() + size, p, size_t(n));
        size += size_t(n);
        return n;
    }
    void Done() { data.resize(size); }  // what it wrote is in the vector from here on
    void Undefined(int32_t from, int32_t count) override {  // the original's stack garbage: no state
        if (from < 0 || count <= 0 || last + size_t(from) + size_t(count) > size) return;
        std::fill_n(data.begin() + ptrdiff_t(last + size_t(from)), count, uint8_t(0));
    }
    std::vector<uint8_t>& data;  // longer than what is written until Done
    size_t size, last = 0;
};

uint64_t Fnv(const std::vector<uint8_t>& d) {
    constexpr uint64_t kOffset = 0xcbf29ce484222325ull, kPrime = 0x100000001b3ull;  // FNV-1a, 64 bits
    uint64_t h = kOffset;
    for (uint8_t b : d) h = (h ^ b) * kPrime;
    return h;
}
constexpr int kWordDigits = 8;  // of 32 bits
std::string Hex(uint64_t v, int digits) {
    char b[24];
    std::snprintf(b, sizeof b, "%0*llx", digits, static_cast<unsigned long long>(v));
    return b;
}
std::vector<uint8_t> ReadAll(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

// configStruct's words up to the fonts of the battle's options, and the combat speed (h3/game/prefs.h).
constexpr int kFirstWords = 0x74 / 4, kCombatSpeed = 0x94 / 4, kWindowFirst = 0x54 / 4, kWindowEnd = 0x64 / 4;
std::vector<int> ConfigWords() {
    std::vector<int> list;
    for (int i = 0; i < kFirstWords; ++i)
        if (i < kWindowFirst || i >= kWindowEnd) list.push_back(i);
    list.push_back(kCombatSpeed);
    return list;
}
int32_t DayOf(const App& app) {
    const auto& d = app.state.game.date;
    constexpr int32_t kDaysPerWeek = 7, kDaysPerMonth = 28;
    return (int32_t(d.month) - 1) * kDaysPerMonth + (int32_t(d.week) - 1) * kDaysPerWeek + int32_t(d.day);
}
template <class Cost>
class Timed {
public:
    explicit Timed(Cost& c) : cost_(c) {}
    ~Timed() {
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from_).count();
        ++cost_.times, cost_.all += ms, cost_.most = std::max(cost_.most, ms), cost_.cycles += double(Cycles() - cyclesFrom_);
    }
    // Of this thread alone: what the work takes when nobody else wants the processor.
    static uint64_t Cycles() {
        ULONG64 n = 0;
        QueryThreadCycleTime(GetCurrentThread(), &n);
        return n;
    }
    Timed(const Timed&) = delete;
    Timed& operator=(const Timed&) = delete;

private:
    Cost& cost_;
    std::chrono::steady_clock::time_point from_ = std::chrono::steady_clock::now();
    uint64_t cyclesFrom_ = Cycles();
};
// The cycles QueryThreadCycleTime counts in a millisecond.
double CyclesPerMs() {
    const auto from = std::chrono::steady_clock::now();
    const uint64_t cycles = __rdtsc();
    double ms = 0;
    while (ms < 2) ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
    return double(__rdtsc() - cycles) / ms;
}
bool Starts(const std::string& s, const char* with) { return s.rfind(with, 0) == 0; }
// A map's name as a part of a file's.
std::string FileWord(const std::string& name) {
    constexpr size_t kLongest = 40;
    std::string s = name.substr(0, kLongest);
    for (char& ch : s)
        if (uint8_t(ch) < ' ' || std::strchr("<>:\"/\\|?*", ch)) ch = '_';
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    return s;
}

}  // namespace

std::map<std::string, std::string> ModOptions() {
    std::map<std::string, std::string> list;
    const h3::mod::ModStore& store = h3::mod::Mods();
    for (int m = 0; m < store.Count(); ++m) {
        const auto& state = store.Mod(m);
        list[state.pkg.decl.id] = state.active ? "on" : "off";
        if (!state.active) continue;
        const auto& options = state.pkg.decl.options;
        for (size_t o = 0; o < options.size(); ++o)
            list[state.pkg.decl.id + "." + options[o].key] = h3::mod::ValueToIni(options[o], store.Value(m, int(o)));
    }
    return list;
}

std::string WaitPlace::Text() const {
    std::string s(1, kind ? kind : '-');
    s += std::to_string(windows);
    const bool battle = kind == 'B' || kind == 'S' || kind == 'A';
    if (kind == 'M' || battle) s += " " + std::to_string(a) + " " + std::to_string(b);
    if (battle) s += " " + std::to_string(c);
    return s;
}

namespace {

// What the save does not hold of the session: the current player, the end of the game (the stand's order).
std::vector<uint8_t> SessionBytes(const App& app) {
    std::vector<uint8_t> out;
    MemorySave f(out);
    const auto put = [&](const auto& v) { f.Write(&v, int32_t(sizeof v)); };
    put(app.state.currentPlayer);
    put(app.state.gameOver);
    put(app.state.defeatedAllPlayers);
    put(app.state.normalVictory);
    f.Done();
    return out;
}
bool BytesOf(h3::save::SaveGameState& s, const std::vector<uint8_t>& session, std::vector<uint8_t>& out, bool older) {
    if (older)
        h3::save::StripSodSpNoise(s.map.events);  // new at every load, no state
    else
        h3::save::DropNoState(s);  // SoD_SP's settings are the recording's options
    MemorySave f(out);
    const int32_t r = h3::save::SaveGameData(s, f);
    f.Write(session.data(), int32_t(session.size()));
    f.Write(&r, int32_t(sizeof r));
    f.Done();
    return r == 0;
}

}  // namespace

bool GameStateBytes(const App& app, std::vector<uint8_t>& out, bool older) {
    out.clear();
    thread_local h3::save::SaveGameState s;  // its vectors keep their room from one copy to the next
    return h3::play::ToSaveState(app.state, s) && BytesOf(s, SessionBytes(app), out, older);
}

struct Recorder::Frozen {
    bool good = false;
    h3::save::SaveGameState game;   // its vectors keep their room from one copy to the next
    std::vector<uint8_t> session;
    // The lifted hero back on its cell, as the game's own save has it (App::withHeroOnCell): what that changes.
    int32_t hero = -1;
    h3::game::HeroState heroOn;
    size_t cell = 0;
    h3::map::MapCell cellOn;
    std::vector<int32_t> visitors;
    h3::mod::SodSpSession sodsp;
    bool sodspLoaded = false;
    std::vector<uint8_t> tail;
    std::vector<std::string> lines;
};

Recorder::Recorder(App& app, std::string folder, bool ownNumbers, bool late)
    : app_(app), root_(std::move(folder)), ownNumbers_(ownNumbers), late_(late), atMap_(std::make_unique<Frozen>()), elsewhere_(std::make_unique<Frozen>()) {
    tape_.beforeFlush = [this] { SumDone(); };
    if (!ownNumbers_) return;
    shown_.Seed(app_.platform.Time());
    h3::Random::shown = &shown_;
}
void Recorder::TellCost() {
    for (Cost* c : {&turns_, &saves_, &inputs_, &loads_}) {
        if (!c->times) continue;
        char b[160];
        std::snprintf(b, sizeof b, "the recording: %d %s, %.1f ms each, at most %.1f; %.1f ms each of the processor", c->times, c->what,
                      c->all / c->times, c->most, c->cycles / CyclesPerMs() / c->times);
        app_.Log(b);
        c->times = 0, c->all = c->most = c->cycles = 0;
    }
}
Recorder::~Recorder() {
    TellCost();
    if (tape_.File().HasFile()) app_.RecordingPlayed(tape_.File().Path());
    tape_.Close();  // what was played since the last block is written too
    if (h3::Random::shown == &shown_) h3::Random::shown = nullptr;
}

// The adventure map's window and the battle's; more at the first wait is a message (the tactics phase's hint).
constexpr int kBattleWindows = 2;

WaitPlace WhereItWaits(const App& app_, int battleWindows_, bool pastMoves) {
    WaitPlace w;
    const auto inputLeft = [&] {
        const h3::ui::InputManager& in = *app_.input;
        int i = in.head;
        while (pastMoves && i != in.tail && in.buffer[i].id == h3::ui::kMsgMouseMove) i = (i + 1) % h3::ui::InputManager::kQueue;
        return i != in.tail;
    };
    if (!app_.ui.idlePoll || (app_.input && inputLeft())) return w;
    if (app_.wm)
        for (const h3::ui::Window* i = app_.wm->headWindow; i; i = i->nextWindow) ++w.windows;
    const h3::combat::Battle* b = app_.battle;
    if (b && !b->field.hidden) {
        w.a = b->turnNumber, w.b = b->currentMonSide, w.c = b->currentMonIndex;
        const size_t side = size_t(b->currentActiveSide);
        if (battleWindows_ >= 0 && w.windows > battleWindows_) w.kind = 'W';
        else if (h3::ui::CombatManager::TargetDialogRuns()) w.kind = 'S';
        else if (b->autoCombat) w.kind = 'A';
        else if (!b->nextAction && side < b->notAi.size() && b->notAi[side]) w.kind = 'B';
        return w;
    }
    if (b && w.windows <= 1) return w;  // a quick combat runs
    const auto active = [](const int32_t* status) { return status && *status == h3::game::kManagerStatusActive; };
    if (w.windows > 1) {
        w.kind = active(app_.townManagerStatus) && w.windows == 2 ? 'T' : 'W';
    } else if (active(app_.townManagerStatus)) {
        w.kind = 'T';
    } else if (active(app_.advManagerStatus)) {
        const int32_t p = app_.state.currentPlayer;
        if (p < 0 || p >= h3::game::kPlayerCount || !app_.state.game.players[size_t(p)].human) return w;
        w.kind = 'M';
        w.a = DayOf(app_);
        w.b = p;
    } else {
        w.kind = 'W';
    }
    return w;
}

void NoteBattleWindows(const App& app, int& battleWindows) {
    if (!app.battle || app.battle->field.hidden)
        battleWindows = -1;
    else if (battleWindows < 0 && app.ui.idlePoll)
        battleWindows = std::min(WhereItWaits(app, battleWindows).windows, kBattleWindows);
}

std::vector<uint32_t> HeroTempers(const App& app) {
    std::vector<uint32_t> all;
    for (const auto& h : app.state.game.heroes) {
        const float v = h.aiAggressiveness;
        uint32_t bits;
        std::memcpy(&bits, &v, sizeof bits);
        all.push_back(bits);
    }
    return all;
}

void SetHeroTemper(App& app, size_t hero, uint32_t bits) {
    if (hero >= app.state.game.heroes.size()) return;
    float v;
    std::memcpy(&v, &bits, sizeof v);
    app.state.game.heroes[hero].aiAggressiveness = v;
}

std::string ThisBuild() {
    const auto* base = reinterpret_cast<const uint8_t*>(GetModuleHandleA(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    return Hex(reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew)->FileHeader.TimeDateStamp, kWordDigits);
}
std::string MadeLine() { return "made sums " + std::to_string(kStateSums) + " build " + ThisBuild(); }

namespace {

constexpr size_t kWorths = 6;
std::array<uint32_t, kWorths> WorthsOf(const h3::game::HeroState& h) {
    uint32_t experience;
    std::memcpy(&experience, &h.aiExperienceEffectiveness, sizeof experience);
    return {experience, h.aiSpellPowerEffectiveness, h.aiSpellLengthEffectiveness, h.aiKnowledgeEffectiveness,
            h.aiDoubleSpellPointsEffectiveness, h.aiExtraSpellPointsEffectiveness};
}

void SetWorths(h3::game::HeroState& h, const std::array<uint32_t, kWorths>& w) {
    std::memcpy(&h.aiExperienceEffectiveness, &w[0], sizeof w[0]);
    h.aiSpellPowerEffectiveness = w[1], h.aiSpellLengthEffectiveness = w[2], h.aiKnowledgeEffectiveness = w[3];
    h.aiDoubleSpellPointsEffectiveness = w[4], h.aiExtraSpellPointsEffectiveness = w[5];
}

}  // namespace

std::map<int, std::string> HeroWorths(const App& app) {
    std::map<int, std::string> all;
    const auto& g = app.state.game;
    for (size_t i = 0; i < g.heroes.size(); ++i) {
        const h3::game::HeroState& h = g.heroes[i];
        if (h.owner >= 0 && size_t(h.owner) < g.players.size() && !g.players[size_t(h.owner)].human) continue;
        const std::array<uint32_t, kWorths> w = WorthsOf(h);
        if (w == std::array<uint32_t, kWorths>{}) continue;
        std::string& text = all[int(i)];
        for (size_t k = 0; k < w.size(); ++k) text += (k ? "," : "") + Hex(w[k], 1);
    }
    return all;
}

void SetHeroWorth(App& app, size_t hero, const std::string& worth) {
    if (hero >= app.state.game.heroes.size()) return;
    std::array<uint32_t, kWorths> w{};
    const char* p = worth.c_str();
    for (uint32_t& v : w) {
        char* end = nullptr;
        v = uint32_t(std::strtoul(p, &end, 16));
        if (*end != ',') break;
        p = end + 1;
    }
    SetWorths(app.state.game.heroes[hero], w);
}

void ClearHeroWorths(App& app) {
    for (h3::game::HeroState& h : app.state.game.heroes) SetWorths(h, {});
}

uint64_t GameStateHash(const App& app, bool older) {
    thread_local std::vector<uint8_t> state;
    return GameStateBytes(app, state, older) ? Fnv(state) : 0;
}

namespace {

constexpr long kRepeated = 1L << 30;  // of a key message's lParam: the key was down already

int ScanOf(long lParam) { return int(unsigned(lParam) >> 16) & 0xff; }
// Where the pointer scrolls the map (checkScreenScroll GOG 0x419820).
bool AtScrollEdge(const Platform& p, long at) {
    constexpr int kEdge = 16;
    const int x = LOWORD(at), y = HIWORD(at);
    return x < kEdge || y < kEdge || x > p.Width() - kEdge || y > p.Height() - kEdge;
}
bool IsModifier(int scan) {
    constexpr int kLeftShift = 0x2a, kRightShift = 0x36, kCtrl = 0x1d, kAlt = 0x38;
    return scan == kLeftShift || scan == kRightShift || scan == kCtrl || scan == kAlt;
}
std::string PlaceOf(long lParam) { return std::to_string(LOWORD(lParam)) + " " + std::to_string(HIWORD(lParam)); }
// The end of an "in" line: the keys held (Shift 1, Ctrl 4, Alt 32, A 256), nothing without them.
std::string KeysText(int keys) { return keys ? " " + std::to_string(keys) : ""; }

}  // namespace

std::string Recorder::PlaceInOriginal(long lParam, std::string* end) const {
    using Whose = h3::ui::Window::Whose;
    const h3::ui::Window* w = app_.wm ? app_.wm->tailWindow : nullptr;
    if (!w) return PlaceOf(lParam);
    int x = int(int16_t(LOWORD(lParam))), y = int(int16_t(HIWORD(lParam)));
    const Whose whose = w->OriginalPlace(x, y);
    if (end) *end = whose == Whose::kOwn ? replay::kOwnInput : whose == Whose::kMoved ? replay::kPlainPlace : "";
    if (whose != Whose::kMoved) return PlaceOf(lParam);
    return std::to_string(x) + " " + std::to_string(y);
}

bool Recorder::Hold(unsigned msg, long lParam) {
    if (passing_ || !Recording() || msg == WM_MOUSEMOVE) return false;
    // Shift, Ctrl or Alt held down repeats itself: one press is enough, and the game gets no more than the recording has.
    if (msg == WM_KEYDOWN && (lParam & kRepeated) && IsModifier(ScanOf(lParam))) return true;
    switch (msg) {
    case WM_LBUTTONUP:
        if (down_) {
            down_ = false;
            // Released elsewhere: the press was a drag.
            const int dx = int(LOWORD(lParam)) - int(LOWORD(downAt_)), dy = int(HIWORD(lParam)) - int(HIWORD(downAt_));
            if (dx || dy) {
                clickLine_ = "in drag " + downPlace_ + " " + (downEnd_ == replay::kPlainPlace ? PlaceInOriginal(lParam, nullptr) : PlaceOf(lParam)) + KeysText(downKeys_) + downEnd_;
                tape_.ChangeLastInput(clickLine_ + (doubled_ ? replay::kDoubleClick : ""));
            }
            app_.platform.recordedKeys = downKeys_;
            return false;
        }
        break;
    case WM_RBUTTONUP:
    case WM_KEYUP:
        if (held_.empty()) {
            if (const auto press = pressed_.find(ScanOf(lParam)); msg == WM_KEYUP && press != pressed_.end())
                app_.platform.recordedKeys = press->second;
            return false;
        }
        break;
    default: break;
    }
    int keys = app_.platform.HeldNow();
    if (msg == WM_KEYDOWN || msg == WM_KEYUP) keys &= ~Platform::kHeldA;  // A held is for clicks; its own press is a key
    held_.push_back({msg, lParam, keys});
    return true;
}

void Recorder::Service() {
    NoteBattleWindows(app_, battleWindows_);
    // The pointer comes to the button just before the press: to wait for that would hand the press over a picture later than without a recording.
    const WaitPlace at = WhereItWaits(app_, battleWindows_, true);
    if (!Recording()) {
        app_.platform.recordedKeys = -1;
        // The option was switched on in a running game: from here, as from a saved game.
        if (here_ && at.kind == 'M' && at.windows == 1) {
            here_ = false;
            turnRuns_ = true;
            if (goesOn_.path.empty() || !GoOn(goesOn_)) StartFile(State(), "");
            goesOn_ = {};
        }
        return;
    }
    if (tape_.Failed() && at.kind) return Failed();
    if (!at.kind) return;
    app_.platform.recordedKeys = -1;  // the last input is done with
    if (!held_.empty()) Release(at);
}

void Recorder::Release(const WaitPlace& at) {
    const Input first = held_.front();
    held_.erase(held_.begin());
    const bool key = first.msg == WM_KEYDOWN;
    if (key) pressed_[ScanOf(first.lParam)] = first.keys;
    app_.platform.recordedKeys = first.keys;
    ++given_;
    const auto pass = [&](unsigned msg, long lParam) {
        passing_ = true;
        app_.platform.Feed(msg, lParam);
        passing_ = false;
    };
    const bool left = first.msg == WM_LBUTTONDOWN || first.msg == WM_LBUTTONDBLCLK;
    const bool right = first.msg == WM_RBUTTONDOWN || first.msg == WM_RBUTTONDBLCLK;
    if (!key && !left && !right) return pass(first.msg, first.lParam);  // a release that was kept behind its press
    std::optional<Timed<Cost>> timed(std::in_place, inputs_);  // the game's own part of the input comes after
    h3::Random& rng = app_.state.game.rng;
    std::string where = "at " + at.Text() + " rng " + Hex(rng.State(), kWordDigits);
    if (at.kind == 'B') {
        // The animations' numbers in the game without a recorder: how many is chance there too.
        const uint32_t shift = ownNumbers_ ? uint32_t(shown_.Next()) & kShiftMask : 0;
        for (uint32_t i = 0; i < shift; ++i) rng.Next();
        where += " skip " + std::to_string(shift);
    } else if (at.kind != 'A' && at.kind != 'S') {
        SumDone();
        const bool map = at.kind == 'M' && at.windows == 1;
        Settings();  // before the copy: what it lists counts as told
        Frozen& now = map ? *atMap_ : *elsewhere_;
        tape_.Wait();  // the last copy may be on its way into the file
        Freeze(now);
        atMapThere_ = atMapThere_ || map;
        // Not in the middle of a line typed into the chat: the half of it is in no state.
        const auto* window = map && app_.wm ? dynamic_cast<const h3::ui::advmap::AdvWindow*>(app_.wm->tailWindow) : nullptr;
        const bool typing = window && window->chatEdit && window->chatEdit->hasFocus;
        if (map && ++sinceState_ >= StateEvery() && !typing) tape_.StateLater(Later(now)), sinceState_ = 0;
        where += SumLater(now);
    }
    Settings();
    if (at.kind == 'M' && at.windows == 1) {
        int x = 0, y = 0, z = 0;
        if ((viewMoved_ || atEdge_) && app_.viewer.view && app_.viewer.view(x, y, z))
            where += " view " + std::to_string(x) + " " + std::to_string(y) + " " + std::to_string(z);
        viewMoved_ = false;
    }
    Add(where);
    timed.reset();
    if (!key) atEdge_ = AtScrollEdge(app_.platform, first.lParam);
    // What an input of our own opened (the Mods window, a question) is ours too, until it is closed.
    if (ownBelow_ && at.windows <= ownBelow_) ownBelow_ = 0;
    std::string end = ownBelow_ ? replay::kOwnInput : "", place;
    if (!key) {
        place = ownBelow_ ? PlaceOf(first.lParam) : PlaceInOriginal(first.lParam, &end);
        if (end == replay::kOwnInput && !ownBelow_) ownBelow_ = at.windows;
    }
    clickLine_.clear();
    doubled_ = false;
    if (key) {
        char b[24];
        std::snprintf(b, sizeof b, "in key 0x%02x", unsigned(ScanOf(first.lParam)));
        keyLine_ = b + KeysText(first.keys) + end;
        Add(keyLine_);
    } else {
        keyLine_.clear();
        const std::string line = std::string(left ? "in click " : "in rclick ") + place + KeysText(first.keys) + end;
        Add(line);
        if (left) clickLine_ = line;
        // The pointer comes to the place first, once: that move may be waiting in the queue already.
        const h3::ui::InputManager& in = *app_.input;
        const h3::ui::Message& last = in.buffer[(in.tail + h3::ui::InputManager::kQueue - 1) % h3::ui::InputManager::kQueue];
        if (in.head == in.tail || last.id != h3::ui::kMsgMouseMove || last.mouseX != int16_t(LOWORD(first.lParam)) ||
            last.mouseY != int16_t(HIWORD(first.lParam)))
            pass(WM_MOUSEMOVE, first.lParam);
        if (left) down_ = true, downAt_ = first.lParam, downKeys_ = first.keys, downPlace_ = place, downEnd_ = end;
    }
    pass(first.msg, first.lParam);
    // Its release, when it came too while the press was kept.
    const unsigned up = key ? WM_KEYUP : left ? WM_LBUTTONUP : WM_RBUTTONUP;
    for (size_t i = 0; i < held_.size(); ++i)
        if (held_[i].msg == up) {
            const Input e = held_[i];
            held_.erase(held_.begin() + ptrdiff_t(i));
            if (left) Hold(e.msg, e.lParam);  // the drag's end
            pass(e.msg, e.lParam);
            break;
        }
}

// --- the settings ---

void Recorder::Note(const std::string& text) {
    if (!Recording()) return;
    std::string t = text;
    std::replace(t.begin(), t.end(), '\n', ' ');
    std::replace(t.begin(), t.end(), '\r', ' ');
    Add("# " + t);
}

void Recorder::NotRecorded(const std::string& what) {
    if (!Recording()) return;
    const int32_t p = app_.state.currentPlayer;
    const int hero = p >= 0 && p < 8 ? int(app_.state.game.players[size_t(p)].currentHero) : -1;
    const std::string line = replay::kNotRecorded + what + ", day " + std::to_string(DayOf(app_)) + ", hero " + std::to_string(hero);
    // A wheel turns many times: once between two inputs.
    if (!tape_.AddOnce("# " + line)) return;
    app_.Log(line);
}

void Recorder::Doubled() {
    if (!Recording() || clickLine_.empty()) return;
    doubled_ = true;
    tape_.ChangeLastInput(clickLine_ + replay::kDoubleClick);
}

void Recorder::Typed(int character) {
    if (!Recording() || keyLine_.empty()) return;
    char b[16];
    std::snprintf(b, sizeof b, " char 0x%02x", unsigned(character) & 0xff);
    tape_.ChangeLastInput(keyLine_ + b);
}

void Recorder::Cheat(const std::string& text) {
    if (Recording()) Add("cheat " + text);
}

std::vector<std::string> Recorder::Head() {
    const h3::ui::ScreenLayout& layout = h3::ui::Layout();
    std::vector<std::string> lines{MadeLine(), "size " + std::to_string(layout.w) + "x" + std::to_string(layout.h)};
    const int32_t* words = reinterpret_cast<const int32_t*>(&app_.data.early.startup.prefs.config);
    std::string config = "config";
    for (int i : ConfigWords()) config += " " + std::to_string(i) + "=" + std::to_string(configTold_[i] = words[i]);
    config += " " + std::to_string(app::replay::kBuildAllWord) + (app_.buildAllBuildings ? "=1" : "=0");
    lines.push_back(config);
    tempersTold_ = HeroTempers(app_);
    std::string tempers = "heroes";
    for (const uint32_t bits : tempersTold_) tempers += " " + Hex(bits, kWordDigits);
    lines.push_back(tempers);
    worthsTold_ = HeroWorths(app_);
    std::string worths = "worths";
    for (const auto& [hero, worth] : worthsTold_) worths += " " + std::to_string(hero) + "=" + worth;
    lines.push_back(worths);
    optionsTold_ = ModOptions();
    for (const auto& [key, value] : optionsTold_) lines.push_back("set option " + key + "=" + value);
    return lines;
}

void Recorder::Settings() {
    const int32_t* words = reinterpret_cast<const int32_t*>(&app_.data.early.startup.prefs.config);
    for (int i : ConfigWords())
        if (words[i] != configTold_[i]) {
            configTold_[i] = words[i];
            Add("set config " + std::to_string(i) + "=" + std::to_string(words[i]));
        }
    std::map<std::string, std::string> now = ModOptions();
    for (const auto& [key, value] : now) {
        const auto old = optionsTold_.find(key);
        if (old == optionsTold_.end() || old->second != value) Add("set option " + key + "=" + value);
    }
    optionsTold_ = std::move(now);
    std::vector<uint32_t> tempers = HeroTempers(app_);
    for (size_t i = 0; i < tempers.size(); ++i)
        if (i >= tempersTold_.size() || tempers[i] != tempersTold_[i])
            Add("set hero " + std::to_string(i) + "=" + Hex(tempers[i], kWordDigits));
    tempersTold_ = std::move(tempers);
    std::map<int, std::string> worths = HeroWorths(app_);
    for (const auto& [hero, worth] : worths)
        if (const auto old = worthsTold_.find(hero); old == worthsTold_.end() || old->second != worth)
            Add("set worth " + std::to_string(hero) + "=" + worth);
    worthsTold_ = std::move(worths);
}

// What is other than at that place of the recording: a load draws the heroes' aggressiveness anew, and the settings are the program's.
void Recorder::SettingsAfterLoad(const replay::Snapshot& there) {
    const std::vector<std::string> now = Head();
    for (const std::string& line : now)
        if (std::find(there.lines.begin(), there.lines.end(), line) == there.lines.end()) Add(line);
}

// --- the states ---

// A load makes the saved current player the human, so at a computer's turn the state names the human as the current one; whose turn it is
// stands in its line.
replay::Snapshot Recorder::State(int32_t turnOf) {
    Frozen f;
    Freeze(f);
    return Later(f, turnOf)();
}

void Recorder::Freeze(Frozen& f) {
    f.good = h3::play::ToSaveState(app_.state, f.game);
    f.session = SessionBytes(app_);
    const auto& g = app_.state.game;
    const int32_t p = app_.state.currentPlayer;
    f.hero = p >= 0 && size_t(p) < g.players.size() ? g.players[size_t(p)].currentHero : -1;
    if (f.hero < 0 || size_t(f.hero) >= g.heroes.size() || g.heroes[size_t(f.hero)].isVisible || !app_.withHeroOnCell) {
        f.hero = -1;  // no hero of the player's is lifted
    } else {
        app_.withHeroOnCell([&] {
            f.heroOn = g.heroes[size_t(f.hero)];
            const auto& body = g.map.map.body;
            f.cell = (size_t(f.heroOn.z) * size_t(body.size) + size_t(f.heroOn.y)) * size_t(body.size) + size_t(f.heroOn.x);
            if (f.cell >= body.cells.size()) return void(f.hero = -1);
            f.cellOn = body.cells[f.cell];
            f.visitors.clear();
            for (const auto& t : g.towns) f.visitors.push_back(t.visitingHero);
        });
    }
    f.sodspLoaded = h3::mod::SodSpLoaded();
    if (f.sodspLoaded) f.sodsp = h3::mod::SodSpSessionState();
    f.tail = app_.SaveTailToWrite(false);
    f.lines = Head();
}

namespace {
constexpr char kSumToCome[] = " state ?";
}

std::string Recorder::SumLater(Frozen& f) {
    if (!f.good) return "";
    // The states themselves, to look into a repeat that differs.
    const std::string folder = std::getenv("H3_RECORD_STATES") ? root_ : "";
    sum_ = std::async(std::launch::async, [&f, folder]() -> std::string {
        static thread_local std::vector<uint8_t> state;
        state.clear();
        // Of the shared copy only these two change (DropNoState): put back for the saved game made of it later.
        const auto events = f.game.map.events;
        const auto heroes = f.game.heroes;
        const bool good = BytesOf(f.game, f.session, state, false);
        f.game.map.events = events, f.game.heroes = heroes;
        if (!good) return "";
        const std::string sum = Hex(Fnv(state), 16);
        if (!folder.empty()) {
            std::ofstream out(folder + "\\state_" + sum + ".bin", std::ios::binary);
            out.write(reinterpret_cast<const char*>(state.data()), std::streamsize(state.size()));
        }
        return " state " + sum;
    }).share();
    return kSumToCome;
}

void Recorder::SumDone() {
    if (sum_.valid()) tape_.Fill(kSumToCome, sum_.get()), sum_ = {};
}

std::function<replay::Snapshot()> Recorder::Later(const Frozen& f, int32_t turnOf) {
    SumDone();  // it works on the same copy
    auto to = std::make_shared<h3::save::SaveGameState>(f.game);
    h3::save::SaveGameState& s = *to;
    if (f.hero >= 0) {
        s.heroes[size_t(f.hero)] = f.heroOn;
        s.map.body.cells[f.cell] = f.cellOn;
        for (size_t i = 0; i < f.visitors.size(); ++i) s.towns[i].visitingHero = f.visitors[i];
    }
    if (turnOf >= 0)
        for (int32_t p = 0; p < h3::game::kPlayerCount && !app_.state.game.players[size_t(s.currentPlayer)].human; ++p)
            if (app_.state.game.players[size_t(p)].human) s.currentPlayer = p;
    if (f.sodspLoaded) {
        // SoD_SP's part of a save (h3::save::SaveGame), without a trace in the running game: neither its session nor its numbers.
        h3::mod::SodSpSession session = f.sodsp;
        const uint32_t rand = h3::mod::SodSpRandState();
        h3::mod::SodSpBeginSave();
        h3::save::SodSpPrepareSave(s, session);
        h3::mod::SodSpRandState() = rand;
    }
    return [to, good = f.good, tail = f.tail, lines = f.lines] {
        replay::Snapshot shot;
        shot.lines = lines;
        MemorySave out(shot.game);
        const bool all = good && h3::save::SaveGameData(*to, out) == 0;
        out.Done();
        if (all) shot.game.insert(shot.game.end(), tail.begin(), tail.end());
        else shot.game.clear();
        return shot;
    };
}

void Recorder::Turn(int32_t player) {
    if (player < 0 || player >= h3::game::kPlayerCount || (!Recording() && !newGame_)) return;
    const Timed timed(turns_);
    if (Recording()) Settings();
    const bool human = app_.state.game.players[size_t(player)].human;
    if (std::exchange(turnRuns_, human)) Commit();
    if (!Recording() && !newGame_) return;
    SumDone();
    tape_.Wait();
    Frozen& now = *elsewhere_;
    Freeze(now);
    std::string line = "turn " + std::to_string(DayOf(app_)) + " " + std::to_string(player) + (human ? " human" : " computer") + " rng " +
                       Hex(app_.state.game.rng.State(), kWordDigits);
    const auto make = Later(now, player);
    const std::string sum = SumLater(now);
    const auto begun = [make, line, sum = sum_] {
        replay::Snapshot s = make();
        s.lines.push_back(line + (sum.valid() ? sum.get() : ""));
        return s;
    };
    const auto keep = std::exchange(sum_, {});  // for the line to come, not for those written now
    if (std::exchange(newGame_, false)) {
        here_ = false;
        if (!StartFile(begun(), "")) return;
    } else {
        tape_.StateLater(begun);
    }
    sum_ = keep;
    line += sum;
    sinceState_ = 0;
    tape_.SetDay(uint32_t(DayOf(app_)));
    Add(line);
}

void Recorder::BattleBegins(const h3::combat::Battle& b) {
    if (!Recording()) return;
    std::string line = std::string("battle ") + (b.field.hidden ? "quick" : "shown") + " rng " + Hex(app_.state.game.rng.State(), kWordDigits);
    for (const auto* h : b.field.heroes) line += " " + std::to_string(h ? h->id : -1);
    const int32_t p = app_.state.currentPlayer;
    if (p >= 0 && p < h3::game::kPlayerCount && app_.state.game.players[size_t(p)].human && !b.field.hidden && atMapThere_)
        tape_.StateBeforeLastMapStep(Later(*atMap_)), sinceState_ = 0;
    Add(line);
}
void Recorder::BattleEnds(const h3::combat::Battle& b) {
    if (Recording()) Add("battle_end " + std::to_string(b.winner) + " rng " + Hex(app_.state.game.rng.State(), kWordDigits));
}

// --- the file ---

bool Recorder::StartFile(const replay::Snapshot& state, const std::string& from) {
    if (state.game.empty() || !app_.RecordingForbidden().empty()) return false;
    std::error_code ec;
    fs::create_directories(root_, ec);
    char stamp[32];
    const std::time_t now = std::time(nullptr);
    std::strftime(stamp, sizeof stamp, "%Y%m%d_%H%M%S", std::localtime(&now));
    const auto& game = app_.state.game;
    const std::string map = game.map.header.name.c_str();
    std::vector<std::string> about{"name " + map, "file " + app_.opt.mapFile,
                                   std::string("kind ") + (game.campaign ? "campaign" : app_.lobby.numHumanPlayers > 1 ? "hotseat" : "single"),
                                   "started " + std::to_string(int64_t(now)), "difficulty " + std::to_string(int(game.difficulty))};
    if (!from.empty()) about.push_back("from " + from);
    for (size_t p = 0; p < size_t(h3::game::kPlayerCount); ++p) {
        if (game.isDead[p]) continue;
        // A loaded game's players are not seated yet (LobbyWindow::UpdatePlayerPositions): the human will have his own name.
        const bool willBeHuman = !game.players[p].human && !from.empty() && app_.lobby.wasHuman[p];
        const auto& name = game.players[p].name;
        about.push_back("player " + std::to_string(p) + (game.players[p].human || willBeHuman ? " human " : " computer ") +
                        (willBeHuman ? app_.lobby.networkDefaultName : std::string(name.data(), strnlen(name.data(), name.size()))));
    }
    const std::string base = root_ + "\\" + stamp + "_" + FileWord(map.empty() ? "map" : map);
    held_.clear();
    down_ = false;
    sinceState_ = 0;
    bool made = false;
    // Two copies of the game can start in one second.
    constexpr int kTries = 10;
    for (int i = 1; i <= kTries && !made; ++i) made = tape_.Start(base + (i > 1 ? "_" + std::to_string(i) : "") + ".h3r", about, state, uint32_t(DayOf(app_)), late_);
    if (made) {
        std::vector<std::string> rules;
        for (const std::string& mod : h3::mod::RecordedMods(h3::mod::Mods())) rules.push_back("mod " + mod);
        tape_.Rules(rules);
    }
    if (!made) {
        app_.Log("the recording cannot be written: " + base + ": " + tape_.File().Error());
        tape_.Close();
        over_ = true;
        app_.RecordingFailed();
    }
    return made;
}

void Recorder::Failed() {
    app_.Log("the recording cannot be written: " + tape_.File().Path());
    tape_.Close();
    held_.clear();
    over_ = true;
    app_.RecordingFailed();
}

void Recorder::Commit() {
    if (!tape_.Held()) return;
    SumDone();
    if (!tape_.Commit()) return Failed();
    app_.Log("the recording has its file: " + tape_.File().Path());
}

replay::Found Recorder::Knows(uint64_t hash, uint64_t size, const std::string& name) const {
    if (tape_.Held())
        if (const replay::SaveMark s = tape_.File().FindSave(hash, size); s.id && tape_.File().HeldBlock(s.id)) return {tape_.File().Path(), s};
    return replay::FindSave(root_, hash, size, name);
}

Recorder::Facts Recorder::Tell() {
    Facts f;
    if (!Recording()) return f;
    const replay::Store& s = tape_.File();
    f.file = s.HasFile(), f.path = s.Path(), f.size = s.Size();
    f.lastDay = DayOf(app_), f.steps = tape_.StepsInHand();
    std::vector<uint32_t> way;
    s.Way(tape_.Tip(), way);
    for (const uint32_t id : way) f.steps += int(s.Find(id)->steps);
    f.firstDay = f.lastDay;
    for (const replay::Block& b : s.Blocks())
        if (b.day) f.firstDay = std::min(f.firstDay, int(b.day));
    return f;
}

void Recorder::Stop(Ending how) {
    SumDone();
    tape_.CutToMap();
    if (how == Ending::kKept && Recording()) {
        // Nothing done since a save: switched on again there, it goes on from it.
        const replay::SaveMark last = tape_.StepsInHand() ? replay::SaveMark{} : tape_.SaveHere();
        if (tape_.Held() && last.id && !tape_.File().HeldBlock(last.id)) how = Ending::kDropped;
        else Commit();
        if (last.id) app_.standing = std::make_shared<RecordedPlace>(RecordedPlace{{tape_.File().Path(), last}, GameStateHash(app_)});
    }
    if (tape_.File().HasFile()) app_.RecordingPlayed(tape_.File().Path());
    tape_.Close();
    held_.clear();
}

bool Recorder::Leave() {
    if (!Recording()) return false;
    if (!tape_.Held()) return Stop(), false;
    SumDone();
    tape_.CutToMap();
    held_.clear();
    return away_ = true;
}

void Recorder::GameOver() {
    if (!Recording()) return;
    const App& a = app_;
    Commit();
    tape_.End({std::string("result ") + (a.state.defeatedAllPlayers || a.state.normalVictory ? "won" : "lost"), "day " + std::to_string(DayOf(app_))});
    tape_.Close();
}

void Recorder::Saved(const std::string& path, bool byPlayer, const std::vector<uint8_t>* held) {
    if (!Recording()) return;
    const Timed timed(saves_);
    const std::vector<uint8_t> bytes = held ? *held : ReadAll(path);
    if (bytes.empty()) return;
    // The way to the save window and in it is no play: back to the map's wait before it. The game's own save can lie between a step and the
    // battle it begins.
    SumDone();  // into its own line, which may be among those that go now
    if (byPlayer)
        tape_.CutToMap();
    else if (atMapThere_ && fs::path(path).stem() == "BATTLE")
        tape_.StateBeforeLastMapStep(Later(*atMap_));
    replay::Snapshot state;
    state.game = replay::UnpackedGame(bytes);
    if (byPlayer) Settings();
    state.lines = Head();
    replay::SaveMark s;
    s.name = fs::path(path).filename().string();
    s.hash = replay::Fnv(bytes), s.size = bytes.size();
    s.time = int64_t(std::time(nullptr));
    s.automatic = !byPlayer;
    tape_.State(state);
    tape_.Saved(s);
    sinceState_ = 0;
    if (byPlayer) Commit();
}

void Recorder::BeginAt(const std::string& save) {
    here_ = false;
    if (StartFile(State(), "")) Saved(save, true);
}

void Recorder::Loaded(const std::string& path) {
    const Timed timed(loads_);
    app_.StopCleaning();
    newGame_ = here_ = turnRuns_ = away_ = false;
    held_.clear();
    down_ = false;
    atMapThere_ = false;
    const std::vector<uint8_t> bytes = ReadAll(path);
    if (bytes.empty()) return tape_.Close();
    const uint64_t hash = replay::Fnv(bytes);
    // A file another copy of the game is writing stays its own: from here on it is another game.
    if (const replay::Found f = Knows(hash, bytes.size(), fs::path(path).filename().string()); !f.path.empty() && GoOn(f)) return;
    replay::Snapshot state;
    state.game = replay::UnpackedGame(bytes);
    state.lines = Head();
    replay::SaveMark s;
    s.name = fs::path(path).filename().string();
    s.hash = hash, s.size = bytes.size();
    s.time = int64_t(std::time(nullptr));
    if (StartFile(state, s.name)) tape_.Saved(s);
}

bool Recorder::GoOn(const replay::Found& f) {
    if (!tape_.GoOn(f.path, f.save, late_)) return false;
    replay::Snapshot there;
    for (const replay::Block& b : tape_.File().Blocks())
        if (b.type == replay::BlockType::kSnapshot && b.after == f.save.after && b.id < f.save.id) tape_.File().ReadSnapshot(b.id, there);
    Add("load");
    SettingsAfterLoad(there);
    return true;
}

char Recorder::ScriptPlace() const {
    if (!Recording()) return '-';
    return held_.empty() ? WhereItWaits(app_, battleWindows_).kind : 0;
}

void Recorder::NewGame() {
    app_.StopCleaning();
    tape_.Close();
    held_.clear();
    atMapThere_ = false;
    here_ = false;
    newGame_ = true;
}

}  // namespace app
