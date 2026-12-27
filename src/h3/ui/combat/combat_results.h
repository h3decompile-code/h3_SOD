#pragma once
// The combat results window (homm3-decomp combatresultswindow.cpp; GOG addresses): TCombatResultsWindow's constructor
// 0x4702d0, destructor 0x471a70, open 0x471af0, close 0x471b50, doModal 0x471b70 and combatResultsWindowHandler
// 0x471b90. combatManager::doVictory 0x477470 opens it after the battle (h3/combat/battle_end.h decides for whom) and
// starts g_combatResultMusic[g_combatResult] (0x6701a8, g_combatResult 0x695014).
// The window: the two sides' names and portraits (a side without a hero shows its strongest stack by the AI value,
// in the plural when more than one stack is left, with TwCrPort.def), "victorious"/"defeated" under each, the result
// line (the enemy surrendered / fled / was beaten, the hero's experience; or how the local side lost), the casualties
// of each side by creature (at most seven shown), the OK button and the video of the result.
#include <cstdint>
#include <functional>
#include <string>

#include "h3/combat/battle.h"
#include "h3/game/database.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/ui/widgets.h"
#include "h3/ui/window.h"

namespace h3::ui {

// g_combatResult: the battle's outcome for the local side (the row of kCombatResultMusic).
enum CombatResult : int32_t {
    kResultWin = 0, kResultLose = 1, kResultDefendCastle = 2, kResultRetreat = 3, kResultSurrender = 4,
    kResultLoseCastle = 5, kCombatResults = 6
};
// g_combatResultMusic: the MP3 of each g_combatResult.
extern const char* const kCombatResultMusic[kCombatResults];

struct CombatResultsInputs {
    const game::HeroState* attacker = nullptr;
    const game::HeroState* defender = nullptr;
    int32_t mySide = 0;        // the side the window speaks for (2: doVictory's loser index when nobody won)
    int32_t winningSide = 0;   // -1: nobody won
    bool isSiege = false;      // m_defendingTown != 0
    int32_t experience = 0;
    bool surrendered = false;  // g_combatSurrendered
    bool retreated = false;    // g_combatRetreated
    int32_t localPlayer = 0;   // the background's player colours (game::getLocalPlayerGamePos)
    const combat::Battle* battle = nullptr;   // the stacks (g_combatManager->m_armies)
    const game::GameDatabase* db = nullptr;   // texts, creature names, portraits
    // The exe's rows past the creature table (oor-battle: a hero-less side's stack of a type outside 0..150 is named
    // by its m_monInfo, the row army::initialize copied); null: such a stack is refused.
    const game::HeroTables* tables = nullptr;
    // videoOpen(id, 272, 89, 0, 0, 1, 1, 1) GOG 0x597570 (the host's).
    std::function<void(int32_t id)> videoOpen;
    std::function<void()> videoClose;  // videoClose (the host's)
    // HD's replay of a battle (h3/combat/hd_replay.h): the question beside a Cancel button; empty: no button.
    std::string replayQuestion;
    bool watched = false;  // a recording is played: the question and Cancel are not drawn, a recorded click still finds them
};

class CombatResultsWindow : public Window {
public:
    enum : int {
        kBackground = 200, kAttackerName, kAttackerPortrait, kAttackerStatus, kDefenderName, kDefenderPortrait,
        kDefenderStatus, kResults, kAccept = 0x7802,
        kReplay = 0x1e61  // HD's Cancel
    };
    CombatResultsWindow(Ui& ui, const CombatResultsInputs& in);
    ~CombatResultsWindow() override;
    int Open(int newPriority, bool update) override;
    void Close(bool update) override;
    void ShowReplay();  // a watched battle becomes the player's own: the question and Cancel are drawn
    // doModal: doDialog with combatResultsWindowHandler.
    void RunModal();
    // combatResultsWindowHandler: OK (or g_dialogDeadline passed) ends the dialog with the accept code.
    static int ResultsHandler(Message& msg);

    int32_t combatResult = 0;  // g_combatResult as the constructor set it (the music's index)
    int32_t videoId = 0;
    uint32_t dialogDeadline = 0;  // g_dialogDeadline (0: none)
    // The constructor read what the port does not reproduce (a side without stacks named by an empty slot).
    bool refused = false;

private:
    CombatResultsInputs in_;
    std::vector<Widget*> unseen_;
};

}  // namespace h3::ui
