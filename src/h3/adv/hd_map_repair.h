#pragma once
// HD.Af ("auto-fix"), HD Mod's repair of the map's objects: HD_SOD 0x01002c00 and its helpers (HD_SOD addresses at
// HD's preferred base 0x01000000; the original has no such code). HD runs it in every game, the single player's too:
//  - heroWindow::drawWindow's HiHook 0x5ff5e0 (0x01004930): before the adventure window is drawn, once after any other
//    window was drawn, while the player on this machine is the one whose turn it is;
//  - playRecordedEvents' HiHook 0x49d410 (0x01004890): after the replay, then redrawAdvScreen(1, 0).
// (Its three other hooks repair on a network message.) In a healthy game it changes nothing a player sees: it puts right
// hero lists, garrisons and map cells that contradict each other after a desync or a bug.
// Compared with HD's own function by HdAdv_MapRepair (tests/difftest/hd_diff_map_repair.cpp).
#include <functional>

#include "h3/map/newmap.h"

namespace h3::adv {

// The repair on the whole game. current: g_currentPlayer's number (HD's last step works on that player's tavern).
// replaceRecruit: game::replaceRecruit(player, slot) GOG 0x4c86a0 (adv::ReplaceRecruit); its result ends the repair
// when it is not 0. 0, or kNotReproduced when an id leads outside the heroes, towns or cells (HD reads what lies there).
int HdRepairMap(map::NewMapGame& g, int32_t current, const std::function<int(int32_t player, int32_t slot)>& replaceRecruit);

// HD.Af.Fixed: when the drawing hook repairs. One per open adventure screen.
class HdMapRepairLatch {
public:
    // Before a window is drawn. adventure: it is the adventure window; ownTurn: getLocalPlayerGamePos() is
    // g_netLocalGamePos. True: repair now.
    bool BeforeDraw(bool adventure, bool ownTurn) {
        if (!adventure) {
            fixed_ = false;
            return false;
        }
        if (!ownTurn || fixed_) return false;
        fixed_ = true;
        return true;
    }
    void Repaired() { fixed_ = true; }  // the replay's own repair

private:
    bool fixed_ = false;
};

}  // namespace h3::adv
