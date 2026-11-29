#pragma once
// The neutral boundary between an engine and the oracle / replay driver (re/notes/oracle-replay.md).
//
// One adapter source (oracle_engine.cpp) is compiled once per engine: against the current tree (MakeCurrentEngine) and
// against the frozen original's tree with its namespaces renamed (/Dh3=h3frz /Dapp=appfrz: MakeFrozenEngine). No type
// of either engine crosses this header: only plain types. Nothing here may use the identifiers `h3` or `app` (the
// frozen adapter compiles this header under the renaming macros too).
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace oracle {

// One input message as the window procedure gets it (WM_MOUSEMOVE, WM_LBUTTONDOWN, ..., WM_KEYDOWN, WM_KEYUP).
struct Input {
    unsigned msg = 0;
    long lParam = 0;
    int x = -1, y = -1;  // the pointer after it (-1: unchanged, the keys)
    int qualifiers = 0;  // Shift 1, Ctrl 4, Alt 0x20
};

// What the driver reads of the engine at every pump (cheap; no hashing).
struct Probe {
    bool gameReady = false;  // newMap or a load made a game
    bool adventure = false;  // the adventure manager's screen is open
    bool town = false;       // the town screen is active
    bool battle = false;     // a visible battle's combat manager runs
    int windows = 0;         // the window manager's windows
    int32_t dayIndex = 0;    // (month - 1) * 28 + (week - 1) * 7 + day; 0 without a game
    int32_t player = -1;     // the current player
    int32_t battleRound = -1;  // the visible battle's round counter (turnNumber)
    bool autoCombat = false;   // the visible battle's auto combat is on
    int32_t battlesFought = 0;
};

struct EngineConfig {
    std::string gameDir;   // the game folder (read only)
    std::string exePath;   // the exe whose data sections hold the tables (the GOG reference)
    std::string userDir;   // the engine's writable folder (games, random_maps)
    std::string mapsDir;   // the lobby's maps folder
    std::string mapFile;   // the map the lobby selects first (a file name in mapsDir), or ""
    std::string logFile;   // App's log, or ""
    bool gog = true;       // the tables' exe is the GOG one
    int32_t timeSeconds = 1700000000;  // time() of the game (the new game's seed, the saves' times)
};

// The driver's side, called on the engine's fiber from every pump of the game's loops.
class EngineHost {
public:
    virtual ~EngineHost() = default;
    virtual void OnPump(bool idleLoop) = 0;  // idleLoop: a modal loop waiting for input (Ui::idlePoll)
    virtual uint32_t Clock() = 0;            // timeGetTime of the engine
};

class Engine {
public:
    virtual ~Engine() = default;
    virtual const char* Name() const = 0;
    // The headless App with the host's clock, feeder and a fixed registry (no intro, the first-run defaults).
    virtual bool Create(const EngineConfig& c, EngineHost& host, std::string* error) = 0;
    // App::Run until it returns, quits, throws or faults (why: which).
    virtual void Run(std::string* why) = 0;
    virtual void Feed(const Input& e) = 0;
    virtual bool InputQueueEmpty() const = 0;
    virtual void Quit() = 0;  // the next pump throws the engine's QuitRequested
    virtual Probe GetProbe() const = 0;
    // The classic save of the game state (save::SaveGame through play::SaveFromState) into out, the bytes the format
    // leaves undefined zeroed; the save's result code (0: written).
    virtual int SaveBytes(std::vector<uint8_t>& out) const = 0;
    // The visible battle's state: the stacks in the exe's 0x548-byte layout (opaque handles and pointers zeroed), the
    // round and the turn's control fields, the obstacles. Empty without a battle.
    virtual void BattleBytes(std::vector<uint8_t>& out) const = 0;
    // The self test's injected behaviour change: player 0 gains 1 gold.
    virtual void Perturb() = 0;
};

std::unique_ptr<Engine> MakeCurrentEngine();
std::unique_ptr<Engine> MakeFrozenEngine();  // only linked into h3_oracle (the frozen build)

}  // namespace oracle
