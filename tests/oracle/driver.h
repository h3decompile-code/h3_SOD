#pragma once
// The driver of one engine (re/notes/oracle-replay.md): the engine's App runs headless on its own fiber; at every pump
// the driver ticks its clock, takes the checkpoints (a state hash at each player's turn and each visible battle
// round) and, when the game waits for input with its queue drained, gives it the next input step - the script's, then
// the end-turn policy's. Next() runs the engine to its next checkpoint, so two drivers advance in lockstep (h3_oracle)
// or one is checked against a recorded list (h3_replay).
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "oracle/oracle_api.h"

namespace oracle {

// One input step (a script line): its messages and the line's text.
struct Step {
    std::vector<Input> inputs;
    std::string text;  // "click 620 70", "key 0x1c", "idle 120", ...
    // "idle N": no input at N waits in a row (the policy lets an auto combat run: any key would stop it).
    uint64_t idles = 0;
    // "seed N": srand(N) at that wait.
    bool seeds = false;
    uint32_t seed = 0;
    // A recorded game's step (app/recorder.h): given only when the game waits at `at`; there the generator's state was
    // `rng`, then `skip` numbers were skipped.
    std::string at;
    uint32_t rng = 0, skip = 0;
    uint64_t state = 0;  // the recorded hash of the state there (0: none)
    bool hasView = false;  // the map had scrolled at the screen's edge: its origin and level then
    int32_t view[3] = {};
};

// A step parsed from a script line ("click X Y", "rclick X Y", "rdown X Y", "rup X Y", "move X Y", "key SCAN"
// [qualifiers] [char CODE], "idle N"; at the end " plain": Input::plain); false if the line is not one.
bool ParseStep(const std::string& line, Step& out);
Step KeyStep(int scanCode);

struct Checkpoint {
    std::string label;  // "turn d=3 p=0" (the first pump of player p's turn on day 3), "battle n=1 r=2"
    uint64_t hash = 0;  // FNV-1a 64 of the state's bytes
};

uint64_t Fnv1a64(const uint8_t* p, size_t n);

struct RunOptions {
    std::vector<Step> steps;
    // After the steps: the end-turn policy while the game's day index is <= autoDays (0: none). At each wait it
    // presses End Turn on the adventure screen, Enter on a window over it, Escape in a town, A (auto combat) at the
    // waits of a visible battle while its auto combat is off, then nothing (an "idle" step: any input would stop
    // the auto combat) until a window opens over the battle (the results: Enter); past the day limit, or when the
    // game is over, it quits.
    int32_t autoDays = 0;
    uint64_t maxPolls = 50000000;  // a run longer than this stops ("poll limit")
    int perturbAt = -1;             // the self test: after checkpoint #perturbAt the engine's state is perturbed
    // Checkpoints where both the original's engine and ours stand at the same place (tests/replay): a computer's turn as
    // doAI begins it, a human's at the first wait on the map; off: at the first pump of the turn.
    bool turnMarks = false;
    // The heroes' aggressiveness, set once at the first turn or the first recorded step: `tempers` (a recording's), or drawn from
    // temperSeed as hero::initialize draws it. Without either each side keeps what its own start gave.
    std::vector<uint32_t> tempers;
    std::string worths;  // the heroes' worths to the computers (Engine::SetHeroWorths), set with them
    int64_t temperSeed = -1;
    int64_t firstTurnRng = -1;  // the generator as the first computer's turn begins: a start from a recorded turn
    int32_t autoTurns = 0;          // autoDays counted from the first day of the game (a loaded save's): this many turns
    uint32_t msPerPoll = 1;         // the clock's step at a pump outside the idle loops: the "frame rate"
    bool seedTurns = false;         // srand(seed) again before every end of turn of the policy
    uint32_t seed = 0;
    std::vector<std::pair<int, int32_t>> config;  // configStruct's words (index, value) set at the first pump
    // The steps with a place are a recorded segment: the shown draws split off, `repeatConfig` and the generator set at the
    // first of them, a checkpoint at each, the end at the first wait after the last.
    bool repeat = false;
    std::vector<std::pair<int, int32_t>> repeatConfig;
    std::string shots;              // a folder: the screen at every input step
    bool keepBytes = false;         // keep the bytes of the last checkpoint (dumped on a mismatch)
};

// A driver event, in order: an input step given or a checkpoint taken (the replay file's lines).
struct Event {
    bool checkpoint = false;
    std::string text;  // the step's line, or the checkpoint's label
    uint64_t hash = 0;
};

class Runner : public EngineHost {
public:
    Runner(std::unique_ptr<Engine> engine, EngineConfig config, RunOptions options);
    ~Runner() override;
    Runner(const Runner&) = delete;
    Runner& operator=(const Runner&) = delete;

    // Creates the engine's App and its fiber (the calling thread must be a fiber: InitFibers).
    bool Start(std::string* error);
    // Runs the engine until its next checkpoint (true, `out`) or until it ends (false; End() says why).
    // The recorded configStruct words (RunOptions::repeatConfig) as the engine has them now: "index=value ...".
    std::string Settings();
    const std::vector<uint32_t>& OwnTempers() const { return ownTempers_; }
    const std::string& OwnWorths() const { return ownWorths_; }
    const std::vector<uint32_t>& SetTo() const { return setTempers_; }
    bool Next(Checkpoint& out);
    const std::string& End() const { return end_; }
    const std::vector<Event>& Events() const { return events_; }
    const std::vector<uint8_t>& LastBytes() const { return lastBytes_; }  // with keepBytes
    const char* Name() const { return engine_->Name(); }
    uint64_t Polls() const { return polls_; }
    size_t StepsUsed() const { return stepAt_; }
    std::function<void(const Draw&, const Probe&)> onDraw;
    std::function<void(const Event&)> onEvent;
    // Every event of the trace, from the first checkpoint on; state: the saved game's bytes, when they belong to it.
    std::function<void(const TraceEvent&, const std::vector<uint8_t>& state)> onTrace;

    // EngineHost
    void OnPump(bool idleLoop) override;
    uint32_t Clock() override;
    void OnComputerTurn(int32_t player) override;
    void OnDraw(const Draw& d) override;
    bool TraceWanted() const override { return onTrace && (repeating_ || tempersSet_) && !quitting_; }
    void TellTurn(const Probe& p, int32_t player);
    void OnTrace(TraceEvent&& e) override;
    [[noreturn]] void OnEnd(const std::string& why) override;

private:
    void Emit(const std::string& label, bool battle);
    void Record(Event e);
    bool NextPolicyStep(const Probe& p, Step& out);
    // What the game waits for, as Recorder::Where says it ("" when it is not for the player).
    std::string Place(const Probe& p);
    // A step of a recorded segment: false: its place is not reached yet, or the run ends.
    bool ReadyForRepeat(const Probe& p, const Step* s);
    static void __stdcall FiberMain(void* self);

    std::unique_ptr<Engine> engine_;
    EngineConfig config_;
    RunOptions opt_;
    void* fiber_ = nullptr;
    bool finished_ = false;
    std::string end_;
    std::vector<Event> events_;
    std::vector<uint8_t> lastBytes_;
    bool hasCheckpoint_ = false;
    Checkpoint pending_;
    int checkpoints_ = 0;
    // The clock (as the E2E menu stand's): a pump outside an idle loop advances it by 1 ms, every 20000 reads by
    // 1 ms (a loop that reads the clock without pumping), each input step by kThinkMs.
    uint32_t time_ = 0x100000, reads_ = 0;
    uint64_t polls_ = 0, emptyPolls_ = 0;
    size_t stepAt_ = 0;
    // The checkpoints' keys.
    int32_t lastDay_ = -1, lastPlayer_ = -2;
    void SetTempers();
    bool tempersSet_ = false;
    std::vector<uint32_t> ownTempers_, setTempers_;
    std::string ownWorths_;
    int32_t humanDay_ = -1, humanPlayer_ = -1;  // turnMarks: the last human turn marked
    bool configured_ = false, reseed_ = false;
    int shot_ = 0;
    bool inBattle_ = false, everReady_ = false;
    int32_t battleSerial_ = 0, lastRound_ = -2;
    // The policy.
    bool autoPressed_ = false;
    int battleWindows_ = 0;     // the windows at the battle's first wait
    uint64_t idlesLeft_ = 0;    // of the current "idle N" step
    bool policyIdling_ = false;  // the last event is the policy's idle step (merged while nothing else happens)
    int stuck_ = 0;
    bool split_ = false;
    bool repeating_ = false, rngDiffers_ = false, stateDiffers_ = false;
    int repeatBattleWindows_ = -1;
    uint64_t waited_ = 0;  // idle waits in a row at a place that is not the next step's
    std::string waitedAt_;
    Probe lastPolicyProbe_;
    bool quitting_ = false;
};

// The calling thread becomes a fiber (once).
bool InitFibers();
// MessageBoxA of this process answers IDOK at once and logs the text to stderr (no real dialog in a test run).
void HookMessageBox();

}  // namespace oracle
