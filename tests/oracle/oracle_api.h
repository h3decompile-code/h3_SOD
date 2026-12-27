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

#include "oracle/trace.h"

namespace oracle {

// One input message as the window procedure gets it (WM_MOUSEMOVE, WM_LBUTTONDOWN, ..., WM_KEYDOWN, WM_KEYUP).
struct Input {
    unsigned msg = 0;
    long lParam = 0;
    int x = -1, y = -1;  // the pointer after it (-1: unchanged, the keys)
    int qualifiers = 0;  // Shift 1, Ctrl 4, Alt 0x20, the letter A 0x100
    int character = -1;  // what the key types, for HD's text box: 0 nothing, -1 the recording does not say (the layout decides)
    bool plain = false;  // the point is of the original's window, which stands otherwise in ours (h3::ui::Window::PlaceHere)
};

// What the driver reads of the engine at every pump (cheap; no hashing).
struct Probe {
    bool gameReady = false;  // newMap or a load made a game
    bool adventure = false;  // the adventure manager's screen is open
    bool town = false;       // the town screen is active
    bool battle = false;     // a visible battle's combat manager runs
    bool hiddenBattle = false;  // a quick combat runs (only set with the mods: its results window is over the map)
    int windows = 0;         // the window manager's windows
    int32_t dayIndex = 0;    // (month - 1) * 28 + (week - 1) * 7 + day; 0 without a game
    int32_t player = -1;     // the current player
    // The week's and the month's kinds with their creatures: no saved game holds them.
    int32_t weekType = 0, weekCreature = 0, monthType = 0, monthCreature = 0;
    bool human = false;      // the current player is a human
    int32_t battleRound = -1;  // the visible battle's round counter (turnNumber)
    bool autoCombat = false;   // the visible battle's auto combat is on
    int32_t battlesFought = 0;
    int32_t side = 0, stack = 0;  // the visible battle: whose stack acts
    bool toTarget = false;        // its spell waits for the target
    bool toMove = false;          // its move is a player's and is not given yet
};

// One draw or seeding of the game's generator.
struct Draw {
    bool seed = false, ranged = false;
    int32_t lo = 0, hi = 0;
    uint32_t value = 0, state = 0;
    bool other = false;  // answered from another generator (a mod's own)
    std::string site;    // the calling code of the engine
};

struct EngineConfig {
    std::string gameDir;   // the game folder (read only)
    std::string exePath;   // the exe whose data sections hold the tables (the GOG reference)
    std::string userDir;   // the engine's writable folder (games, random_maps)
    std::string mapsDir;   // the lobby's maps folder
    std::string mapFile;   // the map the lobby selects first (a file name in mapsDir), or ""
    std::string logFile;   // App's log, or ""
    bool gog = true;       // the tables' exe is the GOG one
    bool mods = false;     // HD Mod and SoD_SP with their shipped options, the pack MegaPack_Rus (not in the frozen engine)
    bool quickCombat = true;
    int32_t startTurnOf = -1;  // ours: the loaded state is of this computer's turn (app/recorder.h)  // HD's option of that name (with the mods): it sets the game's word at a load
    int32_t timeSeconds = 1700000000;  // time() of the game (the new game's seed, the saves' times)
};

// The driver's side, called on the engine's fiber from every pump of the game's loops.
class EngineHost {
public:
    virtual ~EngineHost() = default;
    virtual void OnPump(bool idleLoop) = 0;  // idleLoop: a modal loop waiting for input (Ui::idlePoll)
    virtual uint32_t Clock() = 0;            // timeGetTime of the engine
    virtual void OnComputerTurn(int32_t /*player*/) {}  // a computer's turn begins (philAI::doAI)
    virtual void OnDraw(const Draw&) {}
    // Inside a battle and between the checkpoints (trace.h); wanted: somebody listens now.
    virtual bool TraceWanted() const { return false; }
    virtual void OnTrace(TraceEvent&&) {}
    // The engine's game has ended inside a call that cannot return: never returns.
    virtual void OnEnd(const std::string& why) = 0;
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
    // The game's generator: srand(seed); its state.
    virtual void Seed(uint32_t /*seed*/) {}
    // The open map's view moved as screenScroll does it: the current hero put on its cell, the origin.
    virtual void ScrollTo(int32_t /*x*/, int32_t /*y*/, int32_t /*z*/) {}
    virtual uint32_t RandState() const { return 0; }
    // From now on the draws that only choose what is shown or heard come from a generator of their own, seeded with
    // `seed` (app/recorder.h: a recorded game).
    virtual void SplitShown(uint32_t /*seed*/) {}
    // configStruct (h3/game/prefs.h), or null before it is read.
    virtual int32_t* GameConfig() { return nullptr; }
    // Host time that passes with an input step or an idle wait (an engine with a clock of its own).
    // The heroes' aggressiveness (hero +0x47a), as the floats' bits, and each hero's class's part of it. No save holds it: it is
    // drawn anew at every load from the generator the program started with, and the computers weigh battles with it.
    virtual std::vector<uint32_t> HeroTempers() const { return {}; }
    virtual std::vector<float> HeroClassTempers() const { return {}; }
    virtual void SetHeroTempers(const std::vector<uint32_t>& /*bits*/) {}
    // What the computers think the heroes' experience, power, knowledge and spell points are worth (app/recorder.h HeroWorths): in no save
    // either, and in the original hero::hero leaves them as the memory was. Every hero's are set to `worths` ("72=a,b,c,d,e,f 80=..."), the
    // others' to nothing; what stood there is returned.
    virtual std::string SetHeroWorths(const std::string& /*worths*/) { return ""; }
    virtual void ReleaseKeys() {}  // the held keys go up without a message (a repeat: the input is done with)
    virtual void AdvanceClock(uint32_t /*ms*/) {}
    virtual void SaveScreen(const std::string& /*path*/) const {}
};

std::unique_ptr<Engine> MakeCurrentEngine();
std::unique_ptr<Engine> MakeFrozenEngine();  // only linked into h3_oracle (the frozen build)

}  // namespace oracle
