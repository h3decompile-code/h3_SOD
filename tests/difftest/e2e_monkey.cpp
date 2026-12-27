#include "difftest/e2e_monkey.h"

// windows.h without the macros that rename the game's methods.
#include "app/win.h"

#include <cstdio>
#include <cstdlib>
#include <sstream>

#include "app/app.h"
#include "h3/ui/advmap/adv_window.h"
#include "h3/ui/combat/combat_window.h"
#include "h3/ui/screens/town_screen.h"

namespace e2emonkey {

using e2emenu::Click;
using e2emenu::Input;
using e2emenu::Key;
using e2emenu::Move;
using e2emenu::RightDown;
using e2emenu::RightUp;

namespace {

// Scan codes.
constexpr int kEnter = 0x1c, kEscape = 0x01, kKeyH = 0x23, kKeyT = 0x14, kKeyK = 0x25, kKeyS = 0x1f, kKeyL = 0x26,
              kKeyA = 0x1e, kKeyD = 0x20, kKeyW = 0x11, kKeyC = 0x2e, kKeyV = 0x2f, kKeyQ = 0x10, kKeyP = 0x19;
// The adventure map's view: 32-pixel cells from (8, 8); the selected hero is near its centre.
constexpr int kCell = 32, kMapLeft = 8, kMapTop = 8, kNearFirst = 3, kNearLastX = 14, kNearLastY = 13;
// The adventure screen's end turn button, the save window's and the lobby's Save / Load button, the game type
// window's single scenario (the e2e cases' coordinates).
constexpr int kEndTurnX = 711, kEndTurnY = 372, kSaveX = 497, kSaveY = 555, kSingleX = 649, kSingleY = 65;
// The battlefield (the hexes' area of the combat screen).
constexpr int kFieldLeft = 60, kFieldRight = 740, kFieldTop = 100, kFieldBottom = 540;
constexpr int kScreenW = 800, kScreenH = 600;
// A dialog or a screen other than the map left after this many steps on it (Escape, then Enter).
constexpr int kStuckSteps = 10;
// A battle fought by hand for at most this many steps, then auto combat.
constexpr int kManualCombatSteps = 24;

}  // namespace

std::string Serialize(const std::vector<Step>& steps) {
    std::ostringstream o;
    for (const Step& s : steps) {
        std::string what = s.what;
        for (char& c : what)
            if (c == '|' || c == '\n' || c == '\r') c = ' ';
        o << what << '|';
        for (size_t i = 0; i < s.in.size(); ++i) {
            const Input& e = s.in[i];
            o << (i ? ";" : "") << e.msg << ',' << e.lParam << ',' << e.x << ',' << e.y << ',' << e.qualifiers;
        }
        o << '\n';
    }
    return o.str();
}

bool Parse(const std::string& text, std::vector<Step>* steps) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t bar = line.find('|');
        if (bar == std::string::npos) return false;
        Step s;
        s.what = line.substr(0, bar);
        std::istringstream rest(line.substr(bar + 1));
        std::string item;
        while (std::getline(rest, item, ';')) {
            Input e;
            if (std::sscanf(item.c_str(), "%u,%ld,%d,%d,%d", &e.msg, &e.lParam, &e.x, &e.y, &e.qualifiers) != 5)
                return false;
            s.in.push_back(e);
        }
        steps->push_back(s);
    }
    return true;
}

Screen Classify(app::App& a) {
    if (!a.wm) return Screen::kNone;
    h3::ui::Window* top = nullptr;
    bool combat = false, town = false;
    for (h3::ui::Window* w = a.wm->headWindow; w; w = w->nextWindow) {
        top = w;
        if (dynamic_cast<h3::ui::CombatWindow*>(w)) combat = true;
        if (dynamic_cast<h3::ui::screens::TownScreenWindow*>(w)) town = true;
    }
    if (!top) return Screen::kNone;
    if (dynamic_cast<h3::ui::CombatWindow*>(top)) return Screen::kCombat;
    if (dynamic_cast<h3::ui::advmap::AdvWindow*>(top) && a.gameReady && a.ui.dialogNestCount == 0)
        return Screen::kAdventure;
    if (dynamic_cast<h3::ui::screens::TownScreenWindow*>(top)) return Screen::kTown;
    (void)combat;
    (void)town;
    return Screen::kDialog;
}

Monkey::Monkey(uint64_t seed, const Options& o) : state_(seed), opt_(o) {}

uint32_t Monkey::Draw() {
    // splitmix64
    state_ += 0x9e3779b97f4a7c15ull;
    uint64_t z = state_;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return uint32_t((z ^ (z >> 31)) >> 32);
}
int Monkey::Range(int lo, int hi) { return lo + int(Draw() % uint32_t(hi - lo + 1)); }
bool Monkey::Chance(int percent) { return Range(0, 99) < percent; }

Step Monkey::Next(app::App& a) {
    const Screen s = Classify(a);
    if (s != Screen::kCombat) autoCombat_ = false, combatSteps_ = 0;
    sameScreen_ = s == last_ && s != Screen::kAdventure ? sameScreen_ + 1 : 0;
    last_ = s;
    // A macro's next step (it goes on whatever opened in between: the input is what a player would have typed).
    if (!queued_.empty()) {
        Step q = queued_.front();
        queued_.pop_front();
        return q;
    }
    switch (s) {
    case Screen::kAdventure:
        return Adventure(a);
    case Screen::kCombat:
        return Combat(a);
    default:
        return InScreen(a, s);
    }
}

Step Monkey::Adventure(app::App&) {
    const int r = Range(0, 99);
    if (r < 46) {
        // A cell near the hero: the route, then (mostly) the walk along it.
        const int cx = kMapLeft + kCell * Range(kNearFirst, kNearLastX) + kCell / 2;
        const int cy = kMapTop + kCell * Range(kNearFirst, kNearLastY) + kCell / 2;
        if (Chance(85)) queued_.push_back({"walk", Click(cx, cy)});
        return {"route", Click(cx, cy)};
    }
    if (r < 54) return {"next hero (H)", Key(kKeyH)};
    if (r < 60) return {"the hero or town screen (Enter)", Key(kEnter)};
    if (r < 65) return {"next town (T)", Key(kKeyT)};
    if (r < 68) return {"kingdom overview (K)", Key(kKeyK)};
    if (r < 71) {
        const int cx = kMapLeft + kCell * Range(1, 16) + kCell / 2, cy = kMapTop + kCell * Range(1, 15) + kCell / 2;
        queued_.push_back({"the popup closed", RightUp(cx, cy)});
        return {"a cell's popup", RightDown(cx, cy)};
    }
    if (r < 73) return {"the spell book (C)", Key(kKeyC)};
    if (r < 74) return {"the quest log (Q)", Key(kKeyQ)};
    if (r < 75) return {"view the world (V)", Key(kKeyV)};
    if (r < 76) return {"the puzzle (P)", Key(kKeyP)};
    if (r < 77) return {"dig (D)", Key(kKeyD)};
    if (r < 80 && opt_.saveLoad) {
        queued_.push_back({"saved", Click(kSaveX, kSaveY)});
        queued_.push_back({"the saved message closed", Key(kEnter)});
        return {"the save window (S)", Key(kKeyS)};
    }
    if (r < 82 && opt_.saveLoad && !opt_.hotSeat) {
        // oldmain's load arm: the question, the game type window's single scenario, the newest save.
        queued_.push_back({"yes: to oldmain's load arm", Key(kEnter)});
        queued_.push_back({"single scenario (load)", Click(kSingleX, kSingleY)});
        queued_.push_back({"load the save", Click(kSaveX, kSaveY)});
        return {"load game? (L)", Key(kKeyL)};
    }
    if (r < 86) return {"a pointer move", Move(Range(0, kScreenW - 1), Range(0, kScreenH - 1))};
    return {"end turn", Click(kEndTurnX, kEndTurnY)};
}

Step Monkey::Combat(app::App&) {
    ++combatSteps_;
    if (autoCombat_) return {"auto combat (the pointer only)", Move(Range(kFieldLeft, kFieldRight), Range(kFieldTop, kFieldBottom))};
    if (combatSteps_ > kManualCombatSteps || Chance(combatSteps_ == 1 ? 45 : 4)) {
        autoCombat_ = true;
        return {"auto combat (A)", Key(kKeyA)};
    }
    const int r = Range(0, 99);
    if (r < 80) return {"a hex", Click(Range(kFieldLeft, kFieldRight), Range(kFieldTop, kFieldBottom))};
    if (r < 88) return {"defend (D)", Key(kKeyD)};
    if (r < 94) return {"wait (W)", Key(kKeyW)};
    const int x = Range(kFieldLeft, kFieldRight), y = Range(kFieldTop, kFieldBottom);
    queued_.push_back({"the popup closed", RightUp(x, y)});
    return {"a stack's popup", RightDown(x, y)};
}

Step Monkey::InScreen(app::App&, Screen s) {
    if (sameScreen_ >= kStuckSteps) {
        if (sameScreen_ % 2 == 0) return {"stuck: Escape", Key(kEscape)};
        return {"stuck: Enter", Key(kEnter)};
    }
    const int r = Range(0, 99);
    // The town and hero screens are explored longer (buildings, recruits, the army's slots), a dialog answered sooner.
    const int clickShare = s == Screen::kTown ? 70 : 45;
    if (r < clickShare) return {"a click", Click(Range(0, kScreenW - 1), Range(0, kScreenH - 1))};
    if (r < clickShare + 6) {
        const int x = Range(0, kScreenW - 1), y = Range(0, kScreenH - 1);
        queued_.push_back({"the popup closed", RightUp(x, y)});
        return {"a popup", RightDown(x, y)};
    }
    if (r < clickShare + 18) return {"Enter", Key(kEnter)};
    return {"Escape", Key(kEscape)};
}

}  // namespace e2emonkey
