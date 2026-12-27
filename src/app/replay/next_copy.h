#pragma once
// Another copy of the program that takes this one's place: it starts hidden, says how far it is, and when it is ready it
// is seen where this one was; then this one closes. The replay viewer jumps back so, and the game's menu goes to the
// viewer and back. The window stays the game's own all the while: the copies draw inside it (Platform::host).
#include <cstdint>
#include <string>
#include <vector>

namespace app {
class Platform;
}

namespace app::replay {

class NextCopy {
public:
    enum class State { kNone, kStarting, kReady, kDead };
    NextCopy() = default;
    ~NextCopy();
    NextCopy(const NextCopy&) = delete;
    NextCopy& operator=(const NextCopy&) = delete;

    // `window`: ours (HWND; null: a hidden game's process without one is told nothing).
    bool Start(const std::vector<std::string>& arguments);
    State Look();                           // dead: it ended before it was ready
    bool Take(unsigned msg, uintptr_t wp, intptr_t lp);  // the window's message is one of the other copy's
    int Progress() const { return progress_; }
    void StopHere();  // it is to stand where it has got to
    void GiveUp();  // no longer waited for

private:
    void* process_ = nullptr;
    State state_ = State::kNone;
    int progress_ = 0;
    bool stop_ = false;
    uintptr_t window_ = 0;  // the other copy's (HWND), known from its first word
};

// The other side: the window (HWND) whose place we take.
void TellProgress(uintptr_t window, int step, uintptr_t own);  // own: our window (HWND)
bool IsStopHere(unsigned msg);  // the window that waits for us wants no more
void TellReady(uintptr_t window, uintptr_t own);  // own: our child window in the program's
// We close: the program shows its own picture first.
// What the viewer closed with: the menu goes to its first window, stays in the one for loading, or stays because nothing was shown.
enum class Closed { kToMenu, kToLoad, kFailed };
void GiveBack(uintptr_t window, Closed how);
bool IsGivenBack(unsigned msg);
void TellToQuit(uintptr_t window);  // the program is closed, not the viewer alone
bool IsToldToQuit(unsigned msg);
unsigned long ReadyProcess(unsigned msg, uintptr_t wp);  // that message's sender; 0: another message

// Runs our own program; idle: at Idle priority. Its process (HANDLE), or null.
// The window and the picture of this copy, for the next one: both look the same.
std::vector<std::string> WindowArguments(const Platform& p);
void* RunSelf(const std::vector<std::string>& arguments, bool idle);
// A running process of this very program by its number; null: there is none.
void* OpenSelf(uint32_t number);
uint32_t ProcessNumber(void* process);
bool IsRunning(void* process);
void Forget(void* process);

}  // namespace app::replay
