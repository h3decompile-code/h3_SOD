#pragma once
// The monkey player of the end-to-end stand (parity P2, re/notes/parity-p2.md): a seeded generator of input that plays
// a game from the adventure map on - it walks heroes to the cells around them (visits, pickups, battles), opens the
// hero, town and kingdom screens and clicks in them (buys, recruits, swaps), fights by hand and in auto combat,
// right-clicks for the popups, saves and loads, ends turns, and takes random paths through the dialogs it meets.
// Each step is chosen from ours' state (App: which window is on top, whose turn it is), which the stand compares with
// the image's after every step, so the same seed gives the same input to both games. The steps are recorded as text
// (Serialize / Parse) so a divergence can be replayed (H3_E2E_REPLAY) and minimized (tools/scripts/e2e_minimize.py).
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "difftest/e2e_menu_stand.h"

namespace app {
class App;
}

namespace e2emonkey {

// One step: what it does (for the log) and its input.
struct Step {
    std::string what;
    std::vector<e2emenu::Input> in;
};

// The step list as text: one step per line, "<what>|<msg>,<lParam>,<x>,<y>,<qualifiers>;..." (`what` without '|').
std::string Serialize(const std::vector<Step>& steps);
bool Parse(const std::string& text, std::vector<Step>* steps);

// The screen ours shows (the window on top of the window manager's list).
enum class Screen { kNone, kAdventure, kCombat, kTown, kDialog };
Screen Classify(app::App& a);

struct Options {
    bool saveLoad = true;   // S / L: the save window and oldmain's load arm (single player only)
    bool hotSeat = false;   // the game's humans share the seat: a load needs the multiplayer window (not taken)
};

class Monkey {
public:
    Monkey(uint64_t seed, const Options& o);
    // The next step for ours' state (equal to the image's: the stand compares them after every step).
    Step Next(app::App& a);

private:
    uint32_t Draw();               // splitmix64's high word
    int Range(int lo, int hi);     // lo..hi inclusive
    bool Chance(int percent);
    Step Adventure(app::App& a);
    Step Combat(app::App& a);
    Step InScreen(app::App& a, Screen s);

    uint64_t state_;
    Options opt_;
    std::deque<Step> queued_;      // a macro's remaining steps (a walk's second click, the save window's buttons)
    Screen last_ = Screen::kNone;
    int sameScreen_ = 0;           // steps on the same screen other than the map (a stuck dialog is left)
    bool autoCombat_ = false;      // auto combat asked in this battle: the steps only move the pointer
    int combatSteps_ = 0;
};

}  // namespace e2emonkey
