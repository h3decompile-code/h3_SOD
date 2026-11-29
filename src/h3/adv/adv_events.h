#pragma once
// The adventure manager's map events for a computer hero. Reference is the original English GOG exe (ENG HD addresses
// in parentheses); ported from homm3-decomp's source (src/events.cpp, victorylossconditions.cpp), checked against the
// instructions and the diff tests of the AI's moves (tests/difftest/diff_ai_move.cpp):
//  - advManager::doAIEvent 0x4acca0 (0x4ac990) with hero::checkLevel (h3/game/hero_level.h),
//    VictoryConditionStruct::checkForTotalCreatures 0x5f1b10 and checkForTotalResources 0x5f1c80.
// game::dispatchEvent 0x4a84f0 (every object type's visit) is a callback, not ported yet.
#include <cstdint>
#include <functional>

#include "h3/adv/ownership.h"
#include "h3/game/hero_level.h"
#include "h3/map/newmap.h"

namespace h3::adv {

// What doAIEvent reads besides the game.
struct AiEventVisitWorld {
    map::NewMapGame* game = nullptr;
    OwnershipContext* own = nullptr;      // the local player, the active player, checkEndGame (counted)
    game::HeroLevelWorld* level = nullptr;  // hero::checkLevel
    int32_t currentPlayer = 0;            // g_currentPlayer (whose heroes, towns and resources count)
    // advManager::dispatchEvent(hero, cell, point, 0): the visit. 0 or kNotReproduced; unset: kNotReproduced.
    std::function<int(int32_t hero, map::MapCell* cell, uint32_t point)> dispatchEvent;
};

// advManager::doAIEvent(cell, hero, point): a point equal to the hero's target clears the target (x, y -1); movement
// one less (at least 0); dispatchEvent; an owned hero's level-ups (checkLevel); the total-creatures and
// total-resources victories (checkEndGame). 0 or kNotReproduced.
int DoAiEvent(AiEventVisitWorld& w, map::MapCell* cell, int32_t hero, uint32_t point);

}  // namespace h3::adv
