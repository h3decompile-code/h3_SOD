// The driver of one engine: see driver.h.
#include "oracle/driver.h"

#include <windows.h>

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
    if (cmd == "key") {
        std::string code;
        int qualifiers = 0;
        if (!(in >> code)) return false;
        in >> qualifiers;
        const int sc = int(std::strtol(code.c_str(), nullptr, 0));
        if (sc <= 0 || sc > 0xff) return false;
        out.inputs = Key(sc, qualifiers);
    } else {
        int x = 0, y = 0;
        if (!(in >> x >> y) || x < 0 || y < 0 || x >= 800 || y >= 600) return false;
        const long lp = long(MAKELPARAM(x, y));
        if (cmd == "click") out.inputs = Click(x, y, false);
        else if (cmd == "rclick") out.inputs = Click(x, y, true);
        else if (cmd == "move") out.inputs = {{WM_MOUSEMOVE, lp, x, y, 0}};
        else if (cmd == "rdown") out.inputs = {{WM_MOUSEMOVE, lp, x, y, 0}, {WM_RBUTTONDOWN, lp, x, y, 0}};
        else if (cmd == "rup") out.inputs = {{WM_RBUTTONUP, lp, x, y, 0}};
        else return false;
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
    : engine_(std::move(engine)), config_(std::move(config)), opt_(std::move(options)) {}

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
    events_.push_back({true, label, pending_.hash});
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
    if (p.dayIndex > opt_.autoDays) {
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
            battleWindows_ = p.windows;  // the battle's own windows at its first wait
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
    } else {
        out = KeyStep(kScanE);
    }
    return true;
}

void Runner::OnPump(bool idleLoop) {
    ++polls_;
    if (!idleLoop) {
        reads_ = 0;
        ++time_;
    }
    if (quitting_) return;
    if (polls_ > opt_.maxPolls) {
        end_ = "poll limit";
        quitting_ = true;
        engine_->Quit();
        return;
    }
    const Probe p = engine_->GetProbe();
    if (p.gameReady) {
        everReady_ = true;
        if (p.dayIndex != lastDay_ || p.player != lastPlayer_) {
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
    // A wait of an "idle" step lets the time run (1 ms): what the game does without input (an auto combat's
    // animations and actions) is timed by the clock.
    if (idlesLeft_ > 0) {
        --idlesLeft_;
        ++time_;
        return;
    }
    Step s;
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
            events_.push_back({false, "idle 1", 0});
            policyIdling_ = true;
        }
        ++time_;
        return;
    }
    policyIdling_ = false;
    if (s.idles) {
        idlesLeft_ = s.idles - 1;
        ++time_;
        events_.push_back({false, s.text, 0});
        return;
    }
    events_.push_back({false, s.text, 0});
    time_ += kThinkMs;
    reads_ = 0;
    for (const Input& e : s.inputs) engine_->Feed(e);
}

}  // namespace oracle
