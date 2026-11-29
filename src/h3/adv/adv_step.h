#pragma once
// A hero's step on the adventure map (advManager::moveHero). Reference is the original English GOG exe (ENG HD addresses
// in parentheses); ported from homm3-decomp's source (src/cursor.cpp, findpath.cpp, mapcell.cpp, hero.cpp,
// event_record.cpp), checked against the instructions and the diff tests of the AI's moves
// (tests/difftest/diff_ai_move.cpp, which run the image's moveHero with its screen calls patched):
//  - advManager::moveHero 0x4805e0 (0x47ff00) with getMoveShowIt, turnTo, the inlined stopCursor and startCursor,
//    animateMove 0x480380 (0x47fca0; its scrolling and delays are the screen), endMoveHero 0x480090 (0x47f9b0),
//    handleStopOnTrigger 0x480240 (0x47fb60), checkAdjacentMon 0x481900 (0x481220), validMoveWithEvent 0x481ad0
//    (0x4813f0), validMove 0x481be0 (0x481500);
//  - getTerrainCost 0x4b18c0 (0x4b1620), minimumTerrainCost, NewmapCell::hasTriggerableEvent 0x4fcdc0 (0x4fd410),
//    hero::canLand 0x4e5ce0 (0x4e5f50), game::getHeroBoat, the records of game::recordHideHero, recordShowBoat,
//    recordShowHero, recordHideBoat 0x49c560 and recordMove 0x49cd50 (0x49c9c0), game::setVisibility.
// doEventWanderingMonster (checkAdjacentMon's battle) and handleMapEvent (an event object's message and rewards) are
// callbacks, not ported yet. A remote move (isRemoteMove: no movement or validMove checks, the hero's cell restored,
// no adjacent monster, no event) is ported without g_remoteOn (with it: refused); the walk samples, the route arrows
// and the screen are not modelled.
#include <cstdint>
#include <functional>

#include "h3/adv/hero_context.h"
#include "h3/adv/ownership.h"

namespace h3::adv {

// What the step reads besides the hero context.
struct AdvStepWorld {
    HeroContextWorld* context = nullptr;   // the game, the search world (the cells, the terrain costs), advManager
    OwnershipContext* own = nullptr;       // the records' player, setVisibility's town world
    const game::HeroLevelConstants* levels = nullptr;  // hero::getVisibility
    uint8_t goSolo = 0;                    // g_goSolo [0x691209] (ENG 0x691259)
    bool remoteOn = false;                 // g_remoteOn [0x69954c] (network play: a remote move is then refused)
    bool followPlayerMode = false;         // g_followPlayerMode [0x682a38]: a remote move keeps the hero's cell
    // advManager::doEventWanderingMonster(monster cell, hero, monster point, interactive): the fight with an adjacent
    // monster. 0 or kNotReproduced; unset: kNotReproduced when called.
    std::function<int(map::MapCell* cell, int32_t hero, uint32_t point, bool interactive)> wanderingMonster;
    // advManager::handleMapEvent(hero, cell, point, humanMove): an event object's visit. 0 or kNotReproduced.
    std::function<int(int32_t hero, map::MapCell* cell, uint32_t point, bool humanMove)> mapEvent;
    // An observer after a computer's step (the screen of h3_game shows the AI's moves; the original draws them inside
    // moveHero). Unset: nothing.
    std::function<void(int32_t hero)> computerStepped;
    // The screen of moveHero, set by h3_game for a local human's walk (unset: nothing drawn): the route's arrow of the
    // cell stepped onto cleared, animateMove's frames (direction, the cell's offset) and endMoveHero's updateRadar.
    std::function<void(uint32_t point)> routeStepped;
    std::function<void(int32_t direction, int32_t dx, int32_t dy)> animateMove;
    std::function<void()> radarUpdated;
    // advManager::setEnvironmentOrigin GOG 0x4183d0 (getMapCenter(), 0) after the step (the environment sounds,
    // h3/adv/env_sounds.h). Unset: none.
    std::function<void(uint32_t center, int32_t reset)> environmentOrigin;
};

// advManager::moveHero(direction, standEnd, &triggerPoint, &noMove, computerMove, &foughtBattle, isRemoteMove) of
// the current hero: the trigger point one step on; the draw flag (getMoveShowIt); the step's cost (getTerrainCost)
// and the least cost of the next one; too few points: noMove, no points left, endMoveHero; else mobilize, the cursor
// turned and the hero's facing; leaving a boat at an anchor point (the boat left behind with its records); an entrance
// ahead that one may enter: a boat (boarding records), a hero (in a boat only one in a boat), an enemy guarded town, an
// unvisited border gate, an object that blocks landing — handleStopOnTrigger; validMove (a computer move that may not
// go loses its points); the move record unless boarding or leaving a boat; the visibility; the hero one cell on; the
// points less the cost (below the next least cost: none, standEnd); an event object's trigger forces standEnd for a
// human; the ambient terrain at the view's centre; the event cell to return (not for decorations, a friendly
// garrison or a border gate passed by a human); endMoveHero (an adjacent monster's fight); handleMapEvent.
// eventCell: the result (NULL: none). 0 or kNotReproduced (the game is then partly changed).
int AdvMoveHero(AdvStepWorld& w, int32_t direction, bool standEnd, uint32_t& triggerPoint, int32_t& noMove,
                bool computerMove, int32_t& foughtBattle, bool isRemoteMove, map::MapCell*& eventCell);

// advManager::getMoveShowIt GOG 0x480000 (hero, direction): a local human current player, or no blackout of the
// computers, and the hero's cell or the one a step on (or a neighbour of either) seen by the local team.
// nullopt: a cell past the vision array, a direction past g_normalDirTable's 8 rows (an exe read; refused).
std::optional<bool> GetMoveShowIt(HeroContextWorld& w, const game::HeroState& h, int32_t direction);

// advManager::turnTo GOG 0x47ffe0 (direction): the cursor's direction, stopCursor(0).
void TurnTo(HeroContextWorld& w, int32_t direction);

// advManager::animateMove GOG 0x480380 (hero, direction, xInc, yInc): startCursor (the cursor's direction; its walk
// sequence is the screen's), heroMoving for the call, the hero one cell on; with completeDrawEnabled the view follows
// it (radarOrigin, forceCompleteDraw) and the frames are drawn (frames: the host's screen, may be null).
void AnimateMove(HeroContextWorld& w, game::HeroState& h, int32_t direction, int32_t xInc, int32_t yInc,
                 const std::function<void(int32_t direction, int32_t dx, int32_t dy)>& frames);

// advManager::validMove(hero, direction, withEvent, normalMoveOnly). nullopt: not reproduced.
std::optional<bool> ValidMove(const AdvStepWorld& w, const game::HeroState& h, int32_t direction, bool normalMoveOnly);

}  // namespace h3::adv
