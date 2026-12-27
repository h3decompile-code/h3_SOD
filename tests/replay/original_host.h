#pragma once
// The original game running as a whole with its real mods (re/notes/paragon-replay.md, "The original's side"): the exe
// HD Mod regenerates is mapped at 0x400000 of this process, _HD3_.dll and through it HD_SOD.dll, HD+, SoD_SP and the
// packs are loaded over it as in the game, and the exe's own entry point runs: every injection is in force, nothing is
// undone (unlike the stand h3_hdstand, which switches injections one by one).
//
// Replaced is only the outside world, through the import tables of the exe and of the mods' DLLs:
//  - the clock: timeGetTime, GetTickCount, QueryPerformanceCounter, the date and Sleep of the game's thread read a
//    test clock that moves by Config::msPerPoll at every poll of the message queue that finds nothing;
//  - the input: messages of Feed are handed out where the game takes messages (PeekMessageA / GetMessageA); real
//    mouse and keyboard messages are dropped;
//  - the window: never shown, on a desktop of its own; no sound driver opens, no video plays;
//  - message boxes, network, processes: hd::InstallSafetyHooks.
// Nothing of the game's memory is written after the start but the CRT's rand and srand entries (traced, same results)
// and what Driver asks for by name (SetSeed).
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace replay {

// One message for the game's window. x, y: the pointer after it (-1: where it is).
struct Message {
    unsigned msg = 0;
    uint32_t wParam = 0;
    int32_t lParam = 0;
    int x = -1, y = -1;
    int qualifiers = 0;  // Shift 1, Ctrl 4, Alt 0x20
    int character = -1;  // oracle::Input's
};

// One draw or seeding of the game's generator (the CRT's rand and srand).
struct Draw {
    bool seed = false;
    bool ranged = false;      // made by random(lo, hi)
    int32_t lo = 0, hi = 0;
    uint32_t value = 0;       // the result, or the seed
    uint32_t state = 0;       // the CRT's generator after it
    bool other = false;       // a mod answered from a generator of its own: the CRT's did not move
    uint32_t site = 0;        // the calling instruction: an exe address, or module index << 24 | offset (SiteName)
};
std::string SiteName(uint32_t site);

class Driver {
public:
    virtual ~Driver() = default;
    // The game polls for messages and waits for the player: inside one of its input loops, nothing left to hand out.
    virtual void OnWait() = 0;
    // Any other poll with nothing to hand out (animations, the computers' turns).
    virtual void OnPoll() {}
    // A draw of the game's thread; may change nothing. shown: see draws.h.
    virtual void OnDraw(const Draw&) {}
    // The functions watched by Watch() are entered.
    // thisPointer, second: ecx and edx; stack: the return address, then the arguments (at a function's entry).
    virtual void OnEnter(uint32_t /*address*/, uint32_t /*thisPointer*/, uint32_t /*second*/, const uint32_t* /*stack*/) {}
};

struct Config {
    std::string dir;            // the game folder made by tools/scripts/replay_stand.py
    uint32_t msPerPoll = 1;     // the test clock's step per empty poll: the "frame rate"
    uint32_t readsPerMs = 20000;  // a loop that reads the clock without polling moves it too
    bool trace = false;         // files, modules and hooks on stderr
};

// Runs the game on the calling thread; returns only on an error at the start (the game ends with ExitProcess, which
// calls onExit and ends the process with its code).
bool RunOriginal(const Config& c, Driver& driver, std::string& err);
extern std::function<int(const std::string& why)> onExit;
[[noreturn]] void EndRun(const std::string& why);

void Feed(const Message& m);
size_t Pending();
uint32_t Clock();
void ReleaseKeys();  // Shift, Ctrl, Alt and A are up from now on
void AdvanceClock(uint32_t ms);
uint64_t Polls();
// The site of the present poll: the exe address the message pump was called from (0: unknown).
uint32_t PollSite();

// Calls Driver::OnEnter at every entry of the exe function at `address` (a hook of patcher_x86, chained after the mods').
bool Watch(uint32_t address);
void SetSeed(uint32_t seed);  // srand
uint32_t RandState();
// The draws that only choose what is shown or heard and whose number depends on the frame rate (kShownSites) are answered
// from a generator of the stand's from now on; the game's own does not move for them.
void SplitShown(uint32_t seed);

// The pixels last drawn (16 bits, the window manager's bitmap) as a BMP.
bool SaveScreen(const std::string& path);

}  // namespace replay
