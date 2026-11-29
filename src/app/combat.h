#pragma once
// h3_game's combat screen: advManager::doCombat's visible part for a battle with a human side. The battle is set up as
// combatManager::setupCombat and open do (h3/combat/battle_start.h with the combat view), run by the ported combat
// manager over the executive (h3/ui/combat/combat_manager.h) until checkWin's doVictory, then the screen is closed and
// the armies go back to the adventure map. The adventure side (checkLevel, the hero-defeat victory, heroLoses, ...) is
// h3/adv's (Visit::HumanCombat).
#include <array>
#include <optional>
#include <vector>

#include "h3/adv/object_visit.h"
#include "h3/combat/battle_stack.h"
#include "h3/map/newmap.h"
#include "h3/play/ai_turn.h"

namespace app {

class App;

struct CombatHostData {
    App* app = nullptr;
    h3::map::NewMapGame* game = nullptr;
    const h3::play::AiData* ai = nullptr;
    const std::vector<h3::combat::CreatureStats>* stats = nullptr;
    int32_t localPlayer = 0;  // g_netLocalGamePos
    // hero::giveArtifact's owner branches (lootDeadHero: the combination bits, the assembly question). Null: refused.
    h3::map::OwnedArtifactContext* owned = nullptr;
};

// The battle of a human side on the combat screen (VisitWorld::humanCombat). nullopt: the battle could not be set up
// or the logic refused a step (logged).
std::optional<h3::adv::VisitWorld::HumanBattleResult> RunHumanBattle(const CombatHostData& host,
                                                                      const h3::adv::VisitWorld::HumanBattle& in);

}  // namespace app
