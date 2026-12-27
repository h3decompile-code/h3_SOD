#pragma once
// h3_game's combat screen: advManager::doCombat's visible part for a battle with a human side. The battle is set up as
// combatManager::setupCombat and open do (h3/combat/battle_start.h with the combat view), run by the ported combat
// manager over the executive (h3/ui/combat/combat_manager.h) until checkWin's doVictory, then the screen is closed and
// the armies go back to the adventure map. The adventure side (checkLevel, the hero-defeat victory, heroLoses, ...) is
// h3/adv's (Visit::HumanCombat).
#include <array>
#include <functional>
#include <optional>
#include <vector>

#include "h3/adv/object_visit.h"
#include "h3/combat/battle_stack.h"
#include "h3/map/newmap.h"
#include "h3/play/ai_turn.h"
#include "h3/ui/advmap/adv_chat.h"

namespace app {

class App;

struct CombatHostData {
    App* app = nullptr;
    h3::map::NewMapGame* game = nullptr;
    const h3::play::AiData* ai = nullptr;
    const std::vector<h3::combat::CreatureStats>* stats = nullptr;
    int32_t localPlayer = 0;  // game::getLocalPlayerGamePos at the battle's start (the panels, the results, the loot)
    // hero::giveArtifact's owner branches (lootDeadHero: the combination bits, the assembly question). Null: refused.
    h3::map::OwnedArtifactContext* owned = nullptr;
    // The combat window's chat line (CCombatChatEdit::sendChat GOG 0x4726b0): the game's chat (drawChatText), whether
    // the game is a multiplayer one (no cheat codes then), ::sendChat GOG 0x5547c0 (the adventure host's), and the
    // game's and the campaign's cheater flags (markGameAsCheated). Unset: the line does nothing.
    h3::ui::advmap::ChatManager* chat = nullptr;
    const h3::ui::advmap::ChatHost* chatHost = nullptr;
    bool multiplayer = false;
    std::function<void(const char* text, int toWho)> sendChat;
    uint8_t* cheater = nullptr;
    uint8_t* campaignCheater = nullptr;
    // checkForArtifactWin (1 met, 0 not, else refused) and checkEndGame(0) (0 or refused) of the turn after
    // nwcthereisnospoon's spellbook; a game it ended leaves the turn after the command (g_gameOver). Unset: a map won
    // by acquiring the spellbook refuses the cheat.
    std::function<int()> checkArtifactWin, checkEndGame;
};

// The battle of a human side on the combat screen (VisitWorld::humanCombat). nullopt: the battle could not be set up
// or the logic refused a step (logged).
std::optional<h3::adv::VisitWorld::HumanBattleResult> RunHumanBattle(const CombatHostData& host,
                                                                      const h3::adv::VisitWorld::HumanBattle& in);

}  // namespace app
