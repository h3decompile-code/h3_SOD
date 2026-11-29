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
};

// A step parsed from a script line ("click X Y", "rclick X Y", "rdown X Y", "rup X Y", "move X Y", "key SCAN"
// [qualifiers], "idle N"); false if the line is not one.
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
    bool Next(Checkpoint& out);
    const std::string& End() const { return end_; }
    const std::vector<Event>& Events() const { return events_; }
    const std::vector<uint8_t>& LastBytes() const { return lastBytes_; }  // with keepBytes
    const char* Name() const { return engine_->Name(); }
    uint64_t Polls() const { return polls_; }
    size_t StepsUsed() const { return stepAt_; }

    // EngineHost
    void OnPump(bool idleLoop) override;
    uint32_t Clock() override;

private:
    void Emit(const std::string& label, bool battle);
    bool NextPolicyStep(const Probe& p, Step& out);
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
    bool inBattle_ = false, everReady_ = false;
    int32_t battleSerial_ = 0, lastRound_ = -2;
    // The policy.
    bool autoPressed_ = false;
    int battleWindows_ = 0;     // the windows at the battle's first wait
    uint64_t idlesLeft_ = 0;    // of the current "idle N" step
    bool policyIdling_ = false;  // the last event is the policy's idle step (merged while nothing else happens)
    int stuck_ = 0;
    Probe lastPolicyProbe_;
    bool quitting_ = false;
};

// The calling thread becomes a fiber (once).
bool InitFibers();
// MessageBoxA of this process answers IDOK at once and logs the text to stderr (no real dialog in a test run).
void HookMessageBox();

}  // namespace oracle
