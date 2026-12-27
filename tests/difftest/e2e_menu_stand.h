#pragma once
// The end-to-end stand from the main menu (diff_e2e_menu.cpp, re/notes/e2e_menu.md; GOG only). Two whole games run
// in one process, each on its own fiber, driven by the same input:
//  - the image: its C++ static initializers, its own earlySetup with the real initMainClasses (every manager the
//    original makes), then oldmain itself - the main menu, the lobby, newMap, the executive's main loop with the
//    adventure manager, its dialogs, screens and battles. Only the outside world is replaced: the registry and the
//    desktop (prefstand::FakeHost), the clock, the keyboard state, the screen (heroWindowManager's bitmap is a buffer
//    here, robAppBlit records), the pointer's drawing, video, sound, the DirectPlay lobby, the files (the image's
//    current directory is the stand's folder; DATA\ reads go to the game folder, writes there are refused);
//  - ours: h3_game's App (src/app) headless: the same oldmain port, menus, lobby, game loop and windows.
// Input reaches each side through its window procedure's handlers (the image's keyboardMessageHandler and
// mouseMessageHandler, ours Platform::Feed). A side yields to the controller when it waits for input in an idle loop
// (the image: process1WindowsMessage called from doDialog, doDialogDraw, doQuickView or executive::mainLoop; ours:
// Ui::IdlePoll) with its input queue drained; the controller then compares the two and gives the next step.
// The whole game runs in a child process per case (Diff_E2EMenu starts it): oldmain leaves the image's globals as a
// game leaves them.
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "h3/ui/screens/screen.h"

namespace app {
class App;
}

namespace e2emenu {

// One input message as the window procedure gets it.
struct Input {
    unsigned msg = 0;  // WM_MOUSEMOVE, WM_LBUTTONDOWN, ..., WM_KEYDOWN, WM_KEYUP
    long lParam = 0;
    int x = -1, y = -1;  // the pointer after it (-1: where it is: the keys)
    int qualifiers = 0;  // Shift 1, Ctrl 4, Alt 0x20
};

// A click (move, down, up), a right click (down, then up as a separate step: the popup stays while it is held), a key.
std::vector<Input> Click(int x, int y, bool right = false);
std::vector<Input> RightDown(int x, int y);
std::vector<Input> RightUp(int x, int y);
std::vector<Input> Move(int x, int y);
std::vector<Input> Key(int scanCode, int qualifiers = 0);

// A normalDialog call with its arguments, or an extendedDialog call (its text and rewards; x -1, y -1 and the
// timeout in the fields) - both sides record them in the same shape.
struct Dialog {
    bool extended = false;
    std::vector<std::pair<int, int>> rewards;
    std::string text;
    int type = 0, x = 0, y = 0, res1 = 0, extra1 = 0, res2 = 0, extra2 = 0, special = 0, timeout = 0, res3 = 0,
        extra3 = 0;
    std::string Describe() const;
    bool operator==(const Dialog& o) const;
};

// What a side has done since the last step.
struct Side {
    void* fiber = nullptr;
    std::deque<Input> pending;  // the step's input, delivered at the next poll
    bool waiting = false;       // yielded at an idle poll
    bool finished = false;      // its oldmain returned, threw, faulted or shut down
    std::string end;            // why it finished
    uint32_t idleSite = 0;      // the image: the return address of the idle poll
    uint64_t polls = 0, emptyPolls = 0;
    std::vector<Dialog> dialogs;
    std::vector<std::string> calls;  // the stubs met (video, sound, ...), in order
    // Each advManager::animateMove (a hero's step, the human's or a computer's): the hero, g_completeDrawEnabled and
    // m_drawCursor at its entry - whether the step is shown and the walking hero drawn (as the cursor: it is off its
    // cell while it walks).
    std::vector<std::string> moves;
    // Host effects (parity P2, app/host_effects.h): every sound, music and video request in the original's terms
    // (the image: its soundManager / smackmgr entries trapped; ours: App::onHostEffect), and every normalDialog's
    // answer ("dialog answer N": the window manager's dialogReturn when the box closed), in order.
    std::vector<std::string> effects;
    // The pointer's shape: mouseManager::setPointer GOG 0x50cca0's m_set and m_frame as its calls leave them (each
    // side's calls: the image's trapped, ours App::onSetPointer): a new set clears the frame to -1, a frame below 0
    // or equal to the current one changes nothing, SPELL_SET loads frame 0 (its frames cycle with the clock).
    int pointerSet = -1, pointerFrame = -1;
    void SetPointer(int frame, int set);
    // Ours: the log lines that say a refusal ("not reproduced", "refused"): a refusal where the image did not fault is
    // a failure (parity P2).
    std::vector<std::string> refusals;
    std::vector<uint16_t> screen;    // the 800 x 600 surface the window manager draws into
    int blits = 0;
    // oldmain's runGame entries (the image: its stopAllSamples(1) at GOG 0x4efc7b; ours: App::onRunGame) and whether
    // the first blit after the last one is still to come (OORR-Q7-3: the scored campaign scenario's progress bar).
    int runGames = 0;
    bool blitAfterRunGamePending = false;
    uint32_t clock = 0;  // the side's clock when it waited (the clocks are set equal at each step's start)
};

class Stand {
public:
    // root: the stand's folder (maps\, games\, random_maps\ made by the caller; the image's current directory).
    explicit Stand(const std::string& root);
    ~Stand();
    Stand(const Stand&) = delete;
    Stand& operator=(const Stand&) = delete;
    bool Ok() const { return ok_; }
    const std::string& Error() const { return error_; }

    // Starts both games (each on its fiber) and runs them to their first idle poll.
    bool Start();
    // The step's input to both sides, then each runs until it waits again or finishes.
    void Step(const std::vector<Input>& in);
    // Runs both sides without input until they wait (after Start or Step) - used internally.
    void Run(Side& s);

    Side image, ours;
    std::unique_ptr<app::App> app;
    // OORR-Q7-3: called on the side's fiber at each runGame entry (blit false; side.runGames counts it) and at the
    // first blit after it (blit true: the scored arm's progress bar drawn, the screen as updateScreen left it). The
    // callback may end the side (FinishSide): the original's scored-campaign loop never waits for input.
    std::function<void(Side& side, bool blit)> onRunGame;
    // Registry values (DWORDs) both sides read over the first run's defaults (set before Start): the monkey's
    // "Quick Combat".
    std::vector<std::pair<std::string, uint32_t>> registryDwords;
    // The image's globals.
    uint8_t* ImageGame() const;
    int ImageDialogReturn() const;
    // The image's CRT rand state (holdrand of its _getptd record, GOG 0x61d303 +0x14).
    uint32_t ImageRandState() const;
    int OursDialogReturn() const;

private:
    bool ok_ = false;
    std::string error_;
    std::string root_;
    void* controller_ = nullptr;
    bool convertedThread_ = false;
};

Stand* Current();
// Ends a side from a callback on its own fiber (Stand::onRunGame): finished with `why`, back to the controller.
void FinishSide(Side& s, const std::string& why);

// Parity P2: the step's host effects compared (Side::effects, the pointer's shape, ours' refusals). Records of an open
// finding (re/notes/parity-p2.md, the stand's kKnownEffects: a request the port does not make yet) are left out and
// named in `known`; H3_E2E_STRICT=1 compares them too. Empty: alike.
std::string CompareHostEffects(const Side& image, const Side& ours, std::string* known);
// A refusal of ours where the image did not fault (Side::refusals; an image that faulted - its end a fault or an
// exception - may meet a refusal of ours: hacked data). Empty: none.
std::string RefusalFailure(const Side& image, const Side& ours);

// Before the Stand starts: both sides open `path` as DATA\h3ab_bmp.lod (the image through its DATA\ hook, ours through
// LodSet::pathOverride) - HD Mod's compatibility pack holds the AB campaigns' files the installed empty h3ab_bmp.lod lacks.
void SetAbBitmapPack(const std::string& path);

}  // namespace e2emenu
