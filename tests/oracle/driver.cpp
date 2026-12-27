// The driver of one engine: see driver.h.
#include "oracle/driver.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace oracle {

namespace {

void* g_controller = nullptr;

// A player's pause between two input steps (the E2E menu stand's kThinkMs) and the clock reads per millisecond.
constexpr uint32_t kThinkMs = 500, kReadsPerMs = 20000;
// Polls outside an idle loop with nothing queued before the game counts as waiting there (a loop that polls without
// being one of the idle loops).
constexpr uint64_t kExhaust = 400000;
// The policy gives up when the probe has not changed after this many of its inputs.
constexpr int kPolicyStuck = 40;
// The adventure map's window and the battle's; what is above them (the tactics phase's hint is there at the first wait) is a
// message.
constexpr int32_t kBattleWindows = 2;
constexpr int kMostSide = 4000;  // of a screen (h3::ui::ScreenLayout::kMaxSide)
// Idle waits at one place that is not the next recorded step's before the repeat is given up.
constexpr uint64_t kLostWaits = 60000;
constexpr uint32_t kShownSeed = 1;  // of the shown draws' generator in a repeat: any

// The level-up window's left skill (TLevelUpWindow at 205, 65; the icon at +124, +326).
constexpr const char* kLevelUpLeftChoice = "click 351 413";
constexpr int kScanEscape = 0x01, kScanEnter = 0x1c, kScanE = 0x12, kScanA = 0x1e;

std::vector<Input> Click(int x, int y, bool right) {
    const long lp = long(MAKELPARAM(x, y));
    return {{WM_MOUSEMOVE, lp, x, y, 0},
            {unsigned(right ? WM_RBUTTONDOWN : WM_LBUTTONDOWN), lp, x, y, 0},
            {unsigned(right ? WM_RBUTTONUP : WM_LBUTTONUP), lp, x, y, 0}};
}
std::vector<Input> Key(int scanCode, int qualifiers) {
    const long lp = long(1 | (unsigned(scanCode) << 16));
    return {{WM_KEYDOWN, lp, -1, -1, qualifiers}, {WM_KEYUP, long(unsigned(lp) | 0xc0000000u), -1, -1, qualifiers}};
}

int WINAPI QuietMessageBox(HWND, LPCSTR text, LPCSTR caption, UINT) {
    std::fprintf(stderr, "[MessageBoxA] %s: %s\n", caption ? caption : "", text ? text : "");
    return IDOK;
}

}  // namespace

uint64_t Fnv1a64(const uint8_t* p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 0x100000001b3ull;
    }
    return h;
}

Step KeyStep(int scanCode) {
    Step s;
    s.inputs = Key(scanCode, 0);
    char b[32];
    std::snprintf(b, sizeof b, "key 0x%02x", scanCode);
    s.text = b;
    return s;
}

bool ParseStep(const std::string& line, Step& out) {
    std::istringstream in(line);
    std::string cmd;
    if (!(in >> cmd)) return false;
    out = Step{};
    if (cmd == "idle") {
        unsigned long long n = 0;
        if (!(in >> n) || n == 0) return false;
        out.idles = n;
        out.text = "idle " + std::to_string(n);
        return true;
    }
    if (cmd == "seed") {
        unsigned long long n = 0;
        if (!(in >> n)) return false;
        out.seeds = true;
        out.seed = uint32_t(n);
        out.text = "seed " + std::to_string(out.seed);
        return true;
    }
    if (cmd == "key") {
        std::string code;
        int qualifiers = 0;
        if (!(in >> code)) return false;
        int character = -1;
        for (std::string word; in >> word;) {
            if (word != "char") qualifiers = std::atoi(word.c_str());
            else if (in >> word) character = int(std::strtol(word.c_str(), nullptr, 0)) & 0xff;
        }
        const int sc = int(std::strtol(code.c_str(), nullptr, 0));
        if (sc <= 0 || sc > 0xff) return false;
        out.inputs = Key(sc, qualifiers);
        for (Input& i : out.inputs) i.character = character;
    } else {
        int x = 0, y = 0;
        if (!(in >> x >> y) || x < 0 || y < 0 || x >= kMostSide || y >= kMostSide) return false;
        const long lp = long(MAKELPARAM(x, y));
        int keys = 0;
        if (cmd == "click") out.inputs = Click(x, y, false);
        else if (cmd == "drag") {
            int x2 = 0, y2 = 0;
            if (!(in >> x2 >> y2)) return false;
            const long to = long(MAKELPARAM(x2, y2));
            out.inputs = {{WM_MOUSEMOVE, lp, x, y, 0}, {WM_LBUTTONDOWN, lp, x, y, 0}, {WM_MOUSEMOVE, to, x2, y2, 0}, {WM_LBUTTONUP, to, x2, y2, 0}};
        }
        else if (cmd == "rclick") out.inputs = Click(x, y, true);
        else if (cmd == "move") out.inputs = {{WM_MOUSEMOVE, lp, x, y, 0}};
        else if (cmd == "rdown") out.inputs = {{WM_MOUSEMOVE, lp, x, y, 0}, {WM_RBUTTONDOWN, lp, x, y, 0}};
        else if (cmd == "rup") out.inputs = {{WM_RBUTTONUP, lp, x, y, 0}};
        else return false;
        if (in >> keys)
            for (Input& i : out.inputs) i.qualifiers = keys;
        if (line.find(" plain") != std::string::npos)
            for (Input& i : out.inputs) i.plain = true;
    }
    // The canonical text (the replay file's line).
    std::string norm = line;
    while (!norm.empty() && (norm.back() == ' ' || norm.back() == '\t' || norm.back() == '\r')) norm.pop_back();
    size_t b = norm.find_first_not_of(" \t");
    out.text = b == std::string::npos ? norm : norm.substr(b);
    return true;
}

bool InitFibers() {
    if (g_controller) return true;
    g_controller = ConvertThreadToFiber(nullptr);
    if (!g_controller) g_controller = GetCurrentFiber();
    return g_controller != nullptr;
}

void HookMessageBox() {
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleA(nullptr));
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return;
    const FARPROC target = GetProcAddress(GetModuleHandleA("user32.dll"), "MessageBoxA");
    if (!target) return;
    for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d) {
        if (_stricmp(reinterpret_cast<const char*>(base + d->Name), "user32.dll") != 0) continue;
        for (auto* t = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk); t->u1.Function; ++t) {
            if (reinterpret_cast<FARPROC>(t->u1.Function) != target) continue;
            DWORD old = 0;
            VirtualProtect(&t->u1.Function, sizeof t->u1.Function, PAGE_READWRITE, &old);
            t->u1.Function = reinterpret_cast<decltype(t->u1.Function)>(&QuietMessageBox);
            VirtualProtect(&t->u1.Function, sizeof t->u1.Function, old, &old);
        }
    }
}

Runner::Runner(std::unique_ptr<Engine> engine, EngineConfig config, RunOptions options)
    : engine_(std::move(engine)), config_(std::move(config)), opt_(std::move(options)) {
    if (opt_.autoTurns) opt_.autoDays = INT32_MAX;  // from the first wait on the map
}

Runner::~Runner() {
    if (fiber_) DeleteFiber(fiber_);
}

bool Runner::Start(std::string* error) {
    if (!g_controller && !InitFibers()) {
        *error = "ConvertThreadToFiber";
        return false;
    }
    if (!engine_->Create(config_, *this, error)) return false;
    fiber_ = CreateFiberEx(256 * 1024, 32 * 1024 * 1024, FIBER_FLAG_FLOAT_SWITCH, &Runner::FiberMain, this);
    if (!fiber_) {
        *error = "CreateFiberEx";
        return false;
    }
    return true;
}

void __stdcall Runner::FiberMain(void* self) {
    Runner& r = *static_cast<Runner*>(self);
    std::string why;
    r.engine_->Run(&why);
    r.finished_ = true;
    r.end_ = r.end_.empty() ? why : r.end_ + " (" + why + ")";
    for (;;) SwitchToFiber(g_controller);
}

void Runner::OnEnd(const std::string& why) {
    finished_ = true;
    end_ = end_.empty() ? why : end_ + " (" + why + ")";
    for (;;) SwitchToFiber(g_controller);
}

void Runner::OnDraw(const Draw& d) {
    if (onDraw) onDraw(d, engine_->GetProbe());
}

void Runner::SetTempers() {
    if (tempersSet_) return;
    tempersSet_ = true;
    ownTempers_ = engine_->HeroTempers();
    ownWorths_ = engine_->SetHeroWorths(opt_.worths);
    std::vector<uint32_t> bits = opt_.tempers;
    if (bits.empty() && opt_.temperSeed >= 0) {
        // hero::initialize: float(random(75, 100)) * the class's / float(random(100, 125)), from numbers of our own.
        uint32_t state = uint32_t(opt_.temperSeed);
        const auto random = [&state](int lo, int hi) {
            state = state * 214013u + 2531011u;
            return lo + int(state >> 16 & 0x7fff) % (hi - lo + 1);
        };
        for (const float part : engine_->HeroClassTempers()) {
            const float up = float(random(75, 100)), down = float(random(100, 125));
            const float v = float(double(float(double(up) * double(part))) / double(down));
            uint32_t b;
            std::memcpy(&b, &v, sizeof b);
            bits.push_back(b);
        }
    }
    if (!bits.empty()) engine_->SetHeroTempers(bits), setTempers_ = engine_->HeroTempers();
}

void Runner::OnComputerTurn(int32_t player) {
    if (!opt_.turnMarks || quitting_) return;
    SetTempers();
    if (opt_.firstTurnRng >= 0) {
        if (!split_) split_ = true, engine_->SplitShown(kShownSeed);
        engine_->Seed(uint32_t(opt_.firstTurnRng));
        opt_.firstTurnRng = -1;
    }
    const Probe p = engine_->GetProbe();
    TellTurn(p, player);
    Emit("turn d=" + std::to_string(p.dayIndex) + " p=" + std::to_string(player) + " computer", false);
}

namespace {
TracePart Calendar(const Probe& p) {
    return IntsPart("calendar", {{"week type", p.weekType}, {"week creature", p.weekCreature}, {"month type", p.monthType}, {"month creature", p.monthCreature}});
}
}  // namespace

void Runner::TellTurn(const Probe& p, int32_t player) {
    if (!TraceWanted()) return;
    TraceEvent e{"turn day " + std::to_string(p.dayIndex) + " player " + std::to_string(player), {}};
    e.parts.push_back(Calendar(p));
    OnTrace(std::move(e));
}

void Runner::OnTrace(TraceEvent&& e) {
    if (!onTrace) return;  // (one that waited in the engine may come while the run already ends)
    std::vector<uint8_t> state;
    if (e.wholeState) {
        engine_->SaveBytes(state);
        e.parts.push_back(Calendar(engine_->GetProbe()));
    }
    onTrace(e, state);
}

void Runner::Record(Event e) {
    if (onEvent) onEvent(e);
    events_.push_back(std::move(e));
}

bool Runner::Next(Checkpoint& out) {
    if (finished_) return false;
    SwitchToFiber(fiber_);
    if (hasCheckpoint_) {
        hasCheckpoint_ = false;
        out = pending_;
        return true;
    }
    return false;
}

uint32_t Runner::Clock() {
    if (++reads_ >= kReadsPerMs) {
        reads_ = 0;
        ++time_;
    }
    return time_;
}

void Runner::Emit(const std::string& label, bool battle) {
    std::vector<uint8_t> bytes;
    if (battle) engine_->BattleBytes(bytes);
    else engine_->SaveBytes(bytes);
    pending_.label = label;
    pending_.hash = Fnv1a64(bytes.data(), bytes.size());
    if (opt_.keepBytes) lastBytes_ = std::move(bytes);
    Record({true, label, pending_.hash});
    policyIdling_ = false;
    hasCheckpoint_ = true;
    const int index = checkpoints_++;
    SwitchToFiber(g_controller);
    if (index == opt_.perturbAt) engine_->Perturb();
}

bool Runner::NextPolicyStep(const Probe& p, Step& out) {
    if (opt_.autoDays <= 0) {
        end_ = "steps done";
        return false;
    }
    if (!p.gameReady) {
        end_ = everReady_ ? "game over" : "no game";
        return false;
    }
    if (opt_.autoTurns && !(p.battle || p.town || p.windows > 1 || !p.adventure) && opt_.autoDays == INT32_MAX)
        opt_.autoDays = p.dayIndex + opt_.autoTurns - 1;
    // With turn marks the last morning is compared too: the week's message is closed first, then the map waits.
    if (p.dayIndex > opt_.autoDays && !(opt_.turnMarks && p.human && humanDay_ != p.dayIndex)) {
        end_ = "day limit";
        return false;
    }
    const Probe& q = lastPolicyProbe_;
    const bool same = q.dayIndex == p.dayIndex && q.player == p.player && q.windows == p.windows &&
                      q.battle == p.battle && q.town == p.town && q.adventure == p.adventure &&
                      q.battleRound == p.battleRound && q.battlesFought == p.battlesFought &&
                      q.autoCombat == p.autoCombat;
    stuck_ = same ? stuck_ + 1 : 0;
    lastPolicyProbe_ = p;
    // The game's end (a lost or won game's last screens: no adventure screen, no battle, no town, one window) that
    // Enter does not leave: the game is over.
    if (p.hiddenBattle && p.windows <= 1) {  // a quick combat that computes: its time runs, a key would go to the map
        end_.clear();
        stuck_ = 0;
        out = Step{};
        out.idles = 1;
        return true;
    }
    if (stuck_ >= 3 && !p.adventure && !p.battle && !p.town && p.windows <= 1) {
        end_ = "game over (day " + std::to_string(p.dayIndex) + ")";
        return false;
    }
    if (stuck_ > kPolicyStuck) {
        end_ = "policy stuck (day " + std::to_string(p.dayIndex) + ", player " + std::to_string(p.player) + ", " +
               std::to_string(p.windows) + " windows" + (p.battle ? ", battle" : "") + (p.town ? ", town" : "") +
               (p.adventure ? ", adventure" : "") + ")";
        return false;
    }
    if (p.battle) {
        if (!autoPressed_) {
            autoPressed_ = true;
            battleWindows_ = std::min(p.windows, kBattleWindows);
        }
        if (p.windows > battleWindows_) {
            out = KeyStep(kScanEnter);
        } else if (!p.autoCombat) {
            out = KeyStep(kScanA);
        } else {
            stuck_ = 0;  // the auto combat runs on
            out = Step{};
            out.idles = 1;
        }
    } else if (p.town) {
        out = KeyStep(kScanEscape);
    } else if (p.windows > 1 || !p.adventure) {
        // Enter closes the message boxes; a window it does not close (the level-up window with two skills to choose
        // from: Enter waits for a choice) gets a click on its left choice every third try.
        if (stuck_ % 3 == 2) ParseStep(kLevelUpLeftChoice, out);
        else out = KeyStep(kScanEnter);
    } else if (opt_.turnMarks && !p.human) {
        out = Step{};  // a computer's turn that waits: its time runs
        out.idles = 1;
    } else {
        if (opt_.seedTurns && !reseed_) {
            reseed_ = true;
            if (!split_ && opt_.turnMarks) split_ = true, engine_->SplitShown(kShownSeed);  // a visible battle's animations
            ParseStep("seed " + std::to_string(opt_.seed), out);
            return true;
        }
        reseed_ = false;
        out = KeyStep(kScanE);
    }
    return true;
}

std::string Runner::Place(const Probe& p) {
    if (p.battle) {
        if (repeatBattleWindows_ < 0) repeatBattleWindows_ = std::min(p.windows, kBattleWindows);
        const std::string tail = std::to_string(p.windows) + " " + std::to_string(p.battleRound) + " " + std::to_string(p.side) + " " +
                                 std::to_string(p.stack);
        if (p.windows > repeatBattleWindows_) return "W" + std::to_string(p.windows);
        if (p.toTarget) return "S" + tail;
        if (p.autoCombat) return "A" + tail;
        return p.toMove ? "B" + tail : "";
    }
    repeatBattleWindows_ = -1;
    if (p.hiddenBattle && p.windows <= 1) return "";
    if (p.windows > 1) return (p.town && p.windows == 2 ? "T" : "W") + std::to_string(p.windows);
    if (p.town) return "T" + std::to_string(p.windows);
    if (!p.adventure) return "W" + std::to_string(p.windows);
    if (!p.human) return "";
    return "M" + std::to_string(p.windows) + " " + std::to_string(p.dayIndex) + " " + std::to_string(p.player);
}

std::string Runner::Settings() {
    std::string s;
    if (const int32_t* c = engine_->GameConfig())
        for (const auto& [index, value] : opt_.repeatConfig) s += (s.empty() ? "" : " ") + std::to_string(index) + "=" + std::to_string(c[index]);
    return s;
}

bool Runner::ReadyForRepeat(const Probe& p, const Step* s) {
    const std::string at = Place(p);
    const bool there = s ? at == s->at : !at.empty() && at[0] != 'A';
    if (!there) {
        if (at != waitedAt_) waitedAt_ = at, waited_ = 0;
        if (++waited_ > kLostWaits) {
            end_ = "lost at step " + std::to_string(stepAt_) + ": it waits at \"" + at + "\", the recording at \"" + (s ? s->at : "any place") + "\"";
            if (p.battle || p.hiddenBattle)
                end_ += " (battle: windows " + std::to_string(p.windows) + " of " + std::to_string(repeatBattleWindows_) + ", hidden " +
                        std::to_string(p.hiddenBattle) + ", to move " + std::to_string(p.toMove) + ", auto " + std::to_string(p.autoCombat) + ")";
            if (!opt_.shots.empty()) engine_->SaveScreen(opt_.shots + "\\lost.bmp");
            quitting_ = true;
            engine_->Quit();
            return false;
        }
        ++time_;
        engine_->AdvanceClock(1);
        return false;
    }
    waited_ = 0;
    if (!repeating_ && s) {
        repeating_ = true;
        if (int32_t* c = engine_->GameConfig())
            for (const auto& [index, value] : opt_.repeatConfig) c[index] = value;
        SetTempers();
        engine_->SplitShown(kShownSeed);
        engine_->Seed(s->rng);
    }
    Emit(s ? "step " + std::to_string(stepAt_) + " at " + at : "end at " + at, at[0] == 'B' || at[0] == 'S' || at[0] == 'A');
    if (s && s->state && std::strcmp(engine_->Name(), "current") == 0 && pending_.hash != s->state && !stateDiffers_) {
        stateDiffers_ = true;
        Record({false, "# the state is not the recorded one", 0});
    }
    if (s && engine_->RandState() != s->rng && !rngDiffers_) {
        rngDiffers_ = true;
        Record({false, "# the generator is not where it was in the recording", 0});
    }
    if (!s) {
        end_ = "steps done";
        quitting_ = true;
        engine_->Quit();
        return false;
    }
    if (s->skip) {
        uint32_t v = engine_->RandState();
        for (uint32_t i = 0; i < s->skip; ++i) v = v * 214013u + 2531011u;  // rand
        engine_->Seed(v);
    }
    if (s->hasView) engine_->ScrollTo(s->view[0], s->view[1], s->view[2]);
    return true;
}

void Runner::OnPump(bool idleLoop) {
    ++polls_;
    if (!idleLoop) {
        reads_ = 0;
        time_ += opt_.msPerPoll;
    }
    if (quitting_) return;
    if (!configured_ && !opt_.config.empty())
        if (int32_t* c = engine_->GameConfig()) {
            for (const auto& [index, value] : opt_.config) c[index] = value;
            configured_ = idleLoop;
        }
    if (polls_ > opt_.maxPolls) {
        end_ = "poll limit";
        quitting_ = true;
        engine_->Quit();
        return;
    }
    const Probe p = engine_->GetProbe();
    if (p.gameReady) {
        everReady_ = true;
        if (opt_.turnMarks) {
            if (idleLoop && p.human && p.adventure && p.windows == 1 && !p.battle && !p.town &&
                (p.dayIndex != humanDay_ || p.player != humanPlayer_)) {
                SetTempers();
                humanDay_ = p.dayIndex;
                humanPlayer_ = p.player;
                TellTurn(p, p.player);
                Emit("turn d=" + std::to_string(p.dayIndex) + " p=" + std::to_string(p.player) + " human", false);
            }
        } else if (p.dayIndex != lastDay_ || p.player != lastPlayer_) {
            lastDay_ = p.dayIndex;
            lastPlayer_ = p.player;
            Emit("turn d=" + std::to_string(p.dayIndex) + " p=" + std::to_string(p.player), false);
        }
        if (p.battle) {
            if (!inBattle_) {
                ++battleSerial_;
                lastRound_ = -2;
                autoPressed_ = false;
            }
            if (p.battleRound != lastRound_) {
                lastRound_ = p.battleRound;
                Emit("battle n=" + std::to_string(battleSerial_) + " r=" + std::to_string(p.battleRound), true);
            }
        }
    }
    inBattle_ = p.battle && p.gameReady;
    // The input: the current step's messages first; then wait until the game took them.
    if (!engine_->InputQueueEmpty()) {
        emptyPolls_ = 0;
        return;
    }
    if (!idleLoop && ++emptyPolls_ < kExhaust) return;
    emptyPolls_ = 0;
    if (opt_.repeat && idleLoop) engine_->ReleaseKeys();
    // A wait of an "idle" step lets the time run (1 ms): what the game does without input (an auto combat's
    // animations and actions) is timed by the clock.
    if (idlesLeft_ > 0) {
        --idlesLeft_;
        ++time_;
        engine_->AdvanceClock(1);
        return;
    }
    Step s;
    if (opt_.repeat && (stepAt_ < opt_.steps.size() ? !opt_.steps[stepAt_].at.empty() : repeating_)) {
        if (!idleLoop || !ReadyForRepeat(p, stepAt_ < opt_.steps.size() ? &opt_.steps[stepAt_] : nullptr)) return;
    }
    if (stepAt_ < opt_.steps.size()) {
        s = opt_.steps[stepAt_++];
    } else if (!NextPolicyStep(p, s)) {
        quitting_ = true;
        engine_->Quit();
        return;
    } else if (s.idles) {
        // The policy's waits are one "idle N" event while nothing else is recorded in between.
        if (policyIdling_ && !events_.empty() && !events_.back().checkpoint) {
            const uint64_t n = std::strtoull(events_.back().text.c_str() + 5, nullptr, 10) + 1;
            events_.back().text = "idle " + std::to_string(n);
        } else {
            Record({false, "idle 1", 0});
            policyIdling_ = true;
        }
        ++time_;
        engine_->AdvanceClock(1);
        return;
    }
    policyIdling_ = false;
    if (s.idles) {
        idlesLeft_ = s.idles - 1;
        ++time_;
        engine_->AdvanceClock(1);
        Record({false, s.text, 0});
        return;
    }
    if (!opt_.shots.empty()) {
        char b[32];
        std::snprintf(b, sizeof b, "\\%04d.bmp", shot_++);
        engine_->SaveScreen(opt_.shots + b);
    }
    Record({false, s.text, 0});
    if (s.seeds) {
        engine_->Seed(s.seed);
        return;
    }
    engine_->AdvanceClock(kThinkMs);
    time_ += kThinkMs;
    reads_ = 0;
    for (const Input& e : s.inputs) engine_->Feed(e);
}

}  // namespace oracle
