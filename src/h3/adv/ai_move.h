#pragma once
// The computer player's choice of where its heroes go and their moves. Reference is the original English GOG exe (the same addresses in
// ENG HD unless noted; RUS not checked); ported from homm3-decomp's source (src/ai_player.cpp), checked against the
// instructions and the diff tests (tests/difftest/diff_ai_move.cpp):
//  - aiMarkDangerZones 0x42de50 with the inlined markDangerZones (aiValueOfCombat: h3/combat/auto_combat.h; the
//    enemies' searches of type 3);
//  - aiChooseDestination 0x42e0b0 with the inlined markStrategicMap (searches of type 1 around the seen destinations)
//    and unblockLith, searchArray::getDangerValue 0x42ed30, findAllDestinations (h3/adv/ai_hire.h);
//  - netValueOfLocation 0x42f980 with advManager::findAdjacentMonster (h3/adv/pathfinder.h) and aiValueOfEvent;
// the moves (ENG addresses in parentheses where they differ; tests/difftest/diff_ai_move.cpp):
//  - attemptStep 0x42fc50 with the inlined considerHidingMouse, aiAttemptMove 0x42fee0 with the inlined
//    checkGatePurchase, buildPath 0x430610, checkMoveSpell 0x4309a0, attemptTeleport 0x430ab0, aiBuildShip 0x430f80;
//  - philAI's moveHero 0x5267b0 (ENG 0x526c90) and moveHero 0x5261f0 (ENG 0x5266d0) with the inlined markShipyards and
//    clearShipyards, determineHeroToMove 0x526a90 (ENG 0x526f70), philAI::doAI 0x525e80 (ENG 0x526360) with the
//    inlined moveAllHeroes (twice) and incrementHourGlass, type_AI_player::resetMagusHutValue 0x429ab0.
// The adventure window's animateBottomView goes to the host (DestinationWorld::animateBottomView); checkDoMain and the
// sound do nothing here; the mouse goes through
// MoveWorld's pointer hooks (BT2-A2 / BT2-B2); g_completeDrawEnabled is set as moveHero does (MoveWorld::context). The adventure manager's side
// of the moves — the hero's step, the events, the spells' effects, the hero context — is not ported yet: AdvMoveHost.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/adv/ai_hire.h"
#include "h3/adv/ai_player.h"
#include "h3/adv/ai_town_visit.h"
#include "h3/adv/hero_context.h"

namespace h3::adv {

// What the AI's moves call that is not ported yet (the garrison and the boats: h3/adv/garrison.h, with
// MoveWorld::buy->own; the town visit: MoveWorld::visit). Each returns 0 or kNotReproduced; unset: kNotReproduced when called.
// Heroes and towns are indices into the game's vectors, cells pointers into the map's cells.
struct AdvMoveHost {
    // advManager::demobilizeCurrHero(waitingPlayer, drawChanges) 0x417680 (ENG 0x4175e0).
    std::function<int(bool waitingPlayer, bool drawChanges)> demobilize;
    // advManager::setHeroContext(hero, inMove, waitingPlayer, drawChanges) 0x417b20 (ENG 0x417a80).
    std::function<int(int hero, int inMove, bool waitingPlayer, bool drawChanges)> setHeroContext;
    // advManager::mobilizeCurrHero(inMove, waitingPlayer, drawChanges) 0x4175e0 (ENG 0x417540).
    std::function<int(int inMove, bool waitingPlayer, bool drawChanges)> mobilize;
    // advManager::processSearch(x, y, z) 0x40ec90 (ENG 0x40ebf0): the grail dig.
    std::function<int(int32_t x, int32_t y, int32_t z)> processSearch;
    // advManager::doAIEvent(cell, hero, point) 0x4acca0 (ENG 0x4ac990).
    std::function<int(map::MapCell* cell, int hero, uint32_t point)> doAiEvent;
    // advManager::teleportTo(hero, point, a, b, c, d) 0x41d930 (ENG 0x41dab0).
    std::function<int(int hero, uint32_t point, int a, int b, int c, int d)> teleportTo;
    // advManager::castSpell(spell) 0x41c490 (ENG 0x41c610).
    std::function<int(int32_t spell)> castSpell;
    // advManager::stopCursor(standEnd) 0x47f7d0 (ENG 0x47f0f0).
    std::function<int(bool standEnd)> stopCursor;
    // advManager::moveHero(direction, standEnd, &triggerPoint, &noMove, computerMove, &foughtBattle, remote) 0x4805e0
    // (ENG 0x47ff00) of the current hero: eventCell gets the result (NULL: none).
    std::function<int(int32_t direction, bool standEnd, uint32_t& triggerPoint, int32_t& noMove, bool computerMove,
                      int32_t& foughtBattle, map::MapCell*& eventCell)>
        moveHero;
};

// What the hero's destination choice and the moves read besides the destination world.
struct MoveWorld {
    DestinationWorld* dest = nullptr;  // the game, the search world, the valuations (dest->events->combat: the
                                       // combat estimates, dest->events->localPlayer: g_netLocalGamePos)
    SearchArray* search = nullptr;     // g_searchArray [0x699284] (ENG 0x6992d4): its results are the AI's paths
    // The moves:
    AdvMoveHost* host = nullptr;
    std::array<AiPlayerState, 8>* ai = nullptr;  // g_aiPlayers (the magus hut values)
    TownBuyContext* buy = nullptr;               // town::buyBuilding (the castle gate 22, the shipyard 6)
    TownVisitWorld* visit = nullptr;             // aiEnterTown (philAI's checkForTown; h3/adv/ai_town_visit.h)
    // The adventure screen's hero context (h3/adv/hero_context.h): philAI's moveHero sets its draw flag
    // (g_completeDrawEnabled); null: not modelled.
    HeroContextWorld* context = nullptr;
    int32_t gameOver = 0;          // g_gameOver [0x6972b8] (ENG 0x697308); the host's functions may set it
    // The same flag where the turn's checkEndGame writes it (the victory context's): a battle or a visit of this turn
    // that ends the game stops the computer's heroes at once. Null: gameOver alone.
    const int32_t* endedByCheck = nullptr;
    bool GameOver() const { return gameOver != 0 || (endedByCheck && *endedByCheck != 0); }
    // The mouse manager (BT2-A2 / BT2-B2): pointerVisible is mouseManager::isVis (its +0x68 is 0); hidePointer (GOG
    // 0x50d540) and showPointer(0) (GOG 0x50d5b0) are called with g_completeDrawEnabled set to 1 for the call
    // (attemptStep's inlined considerHidingMouse, moveHero's inlined restoreMouse). Unset pointerVisible: a hidden
    // pointer (both arms skip their calls).
    std::function<bool()> pointerVisible;
    std::function<void()> hidePointer, showPointer;
    // doAI's showPointer(1) GOG 0x50d5b0 at its end (also after a game over). Unset: nothing (ADV-F44).
    std::function<void()> turnEndPointer;
    int32_t limitPlayer = 0;       // [0x6994f0] (ENG 0x699540): 0, or the only player doAI moves
    uint8_t goSolo = 0;            // [0x691209] (ENG 0x691259)
    int32_t aiHeroMoveActive = 0;  // [0x69ccd4] (ENG 0x69cd20): written by moveHero
    // AI-01: the inner moveHero's HeroDestination (its stack slot [EBP-0x28], GOG 0x5267b0) as the previous inner
    // moveHero of this doAI left it: the original sets only its x to -1 (an OR of the x field), so with no destination chosen
    // aiChooseDestination writes the leftover's z to the hero's target. Kept across the doAI calls (the same stack depth).
    uint32_t lastDestinationPoint = kPointXMask;
    int32_t hourGlass = 0;         // [0x691684] (ENG 0x6916d4): incrementHourGlass' counter
    // doAI's danger map comes from new long[] and is cleared only when a hero other than the current one moves: a
    // move of the current hero before that reads uninitialized memory (refused).
    bool dangerUninitialized = false;
    // h3_game (not the diff tests): play on with that memory as zeros instead of refusing (a computer whose current
    // hero survived a save and moves first after the load).
    bool zeroUninitializedDanger = false;
    // ADV-F43: new long[]'s contents (what the heap left in the block: any value is the original's), asked once per
    // doAI before its first move; filled into the danger map and taken as initialized. Unset: the two flags above. The
    // E2E stand gives the image's own block (a hot-seat save loaded on a computer's turn: open's setHeroContext makes
    // m_heroes[0] the current hero, so it moves with that memory and no aiMarkDangerZones).
    std::function<bool(std::vector<int32_t>& dangerZones)> uninitializedDanger;
    // The valuation worlds keep copies of the players' resources and the magus hut values: called after a move bought
    // a building or a boat or changed a magus hut value.
    std::function<void()> playersChanged;
    const char* failedStep = nullptr;  // the first refusal of the valuations or searches (diagnostics)
};

// NewmapCell::getMapObject 0x4fd220 and cellIsTrigger 0x4fd2d0: a hero's or boat's cell answers with what it covers
// (nothing when it is not on its cell). nullopt: a hero or boat past the lists.
std::optional<int32_t> CellMapObject(const map::NewMapGame& g, const map::MapCell& c);
std::optional<bool> CellIsTrigger(const map::NewMapGame& g, const map::MapCell& c);

// aiMarkDangerZones(hero, dangerZones): each hero of the players not on the hero's team and alive whose fight with the
// hero (aiValueOfCombat(hero, enemy, its army, no town, no cell)) is negative marks the cells its search reaches (type
// 3 from its position, getMobility() + 300 as limit and points, the fresh list): the value is added (wrapping), or the
// cell is set to -1000000000 when the value is -500000000 or less. dangerZones: levels · width · height, (z · height +
// y) · width + x. 0 or kNotReproduced (a hero -1 or past the heroes, an owner past the players, the valuations' and the
// searches' refusals).
int AiMarkDangerZones(MoveWorld& w, int hero, std::vector<int32_t>& dangerZones);

// netValueOfLocation(hero, destination, strategicMap, pathCell, search): an entrance one cannot enter that the current
// player sees is valued from the cell before it (the record of its last point; the move cost re-based to it); the
// strategic map's value there plus the record's way value; a danger of -500000000 or less becomes -2500000 when the
// value reaches 5000000, and is added when the value is above -500000000; a monster next to a cell one can enter (not
// the record's guard) adds its aiValueOfEvent (with the move cost); the hero's current target: · 1.5 (or / 1.5 when
// negative, as floats) + 20, critical when the hero's target is; else · (Range(1, 25) + 75) / 100 (positive: at least
// 1; else 100.0 / factor · value). nullopt: not reproduced (cells past the arrays, the valuations' refusals).
std::optional<int32_t> NetValueOfLocation(MoveWorld& w, const game::HeroState& h, HeroDestination& destination,
                                          const std::vector<int32_t>& strategicMap, PathCell* pathCell);

// aiChooseDestination(hero, maxDistance, bestPoint, bestRawValue, allowSpells, exploreMode): findAllDestinations into
// g_searchArray; the strategic map (each destination the current player has not seen adds its value to its cell; a
// seen one spreads its value over a type-1 search of 500 points in the 11 × 11 square around it, through a blocking
// entrance from its neighbours' highest cost); then the destinations against bestPoint (none: the danger decides 0 or
// 1 and, when the search did not reach its limit, unblockLith may pick a free neighbour): nearby (the local player has
// towns; an entrance reached straight from the hero's cell, or both the cost and the move cost within 21% of the
// maximum movement), netValueOfLocation per 100 move points, the critical ones first. The hero's destination
// (+0x35..), critical flag (+0x43) and distance beyond today's movement (+0x41). Returns the raw value. nullopt: not
// reproduced.
std::optional<int32_t> AiChooseDestination(MoveWorld& w, int hero, int32_t maxDistance, HeroDestination& bestPoint,
                                           int32_t& bestRawValue, bool allowSpells, bool exploreMode);

// aiBuildShip(hero, x, y, z): not for a human hero (unless g_goSolo); a town of the hero's owner whose boat cell is
// (x, y, z) — its shipyard (6) bought when not built (else nothing) —, or a shipyard of the owner on level z whose cell
// data names (x, y); then with 10 wood and 1000 gold game::createBoat(x, y, z, owner, 0, 1) and, when it made one, the
// price paid. 0 or kNotReproduced.
int AiBuildShip(MoveWorld& w, int hero, int32_t x, int32_t y, int32_t z);

// buildPath GOG 0x430610 (hero, search, path, destination): searchArray::buildPath(hero, 99999); no steps: movement 0;
// else the steps from the hero on (path), up to a flown step that is not to a neighbour on the same level: its origin
// becomes the destination's point and the hero's target. 0 or kNotReproduced.
int BuildAiPath(MoveWorld& w, int hero, std::vector<PathCell>& path, HeroDestination& destination);

// checkMoveSpell(hero, path, step, spell, alreadyActive): the first step from `step` on where the way goes on; its cost
// (less the step before's) within the movement points casts the spell (unless active; stopCursor first). ok: whether
// the move goes on; at step 0 a failure ends the hero's movement. 0 or kNotReproduced.
int CheckMoveSpell(MoveWorld& w, int hero, const std::vector<PathCell>& path, int32_t step, int32_t spell,
                   bool alreadyActive, bool& ok);

// attemptTeleport(hero, path, step): Dimension Door from the record's parent layer on: available, not on cursed ground,
// mana for the cost + 20, casts left today (else at a door step: done, movement 0 at step 0); the casts the mana allows
// (≤ 6) set the threshold (1000, 150, 100, 75, 50, 25 % of the maximum movement; 200 at a well or spring with two casts
// or more); the farthest stopping step within 9 × 8 on the level, not an entrance, in the same boat state, saving the
// threshold (or after a door, or the one before the last at a mana source) from the start point; later start points
// along the way are tried and give up when they save more; then teleportTo, the mana paid and a cast counted. done:
// whether it teleported (or the door ended the move). 0 or kNotReproduced.
int AttemptTeleport(MoveWorld& w, int hero, const std::vector<PathCell>& path, int32_t step, bool& done);

// attemptStep(hero, cell, standEnd, firstStep): a boat step off a boat cell: stopCursor(1), then Summon Boat (cast on
// the first step; the step fails) or aiBuildShip at a buildable boat cell; the target moved to a flown stopping
// entrance for the step; advManager::moveHero; a hero not of g_netLocalGamePos fails; no event: noMove ends the
// movement; an event: doAIEvent, the magus hut value cleared at a hut of magi, aiSetHeroBonuses. goOn: no event, moved,
// no battle. 0 or kNotReproduced.
int AttemptStep(MoveWorld& w, int hero, const PathCell& cell, bool standEnd, bool firstStep, bool& goOn);

// aiAttemptMove(hero, bestPoint, bestRawValue, exploreMode): on the owner's grail guess at its target: processSearch
// with full movement, else none left; the path (none: no movement); a start on its own entrance: mobilizeCurrHero and
// doAIEvent there; then step by step: a castle gate (both towns' gates bought, 100 points, teleportTo), a town portal
// first step (teleportTo, the mana, 200 or 300 points), attemptTeleport, Fly and Water Walk, attemptStep (standEnd at
// the last step or when the next is beyond the movement); after a stopping step with 100 points left and no critical
// target, aiChooseDestination(hero, the cost of the 8th step within 350..movement) and a new path when the point
// changed. 0 or kNotReproduced.
int AiAttemptMove(MoveWorld& w, int hero, HeroDestination& bestPoint, int32_t& bestRawValue, bool exploreMode);

// philAI's moveHero(hero, isLastHero, exploreMode) 0x5267b0: aiChooseDestination with spells, the distance doubled
// up to four times while nothing worth it was found within the limit (the patrol's reach); none: asleep, no target;
// in a town on day 7 with a value below 75: asleep; else aiAttemptMove, and an unseen destination seen afterwards in
// exploring mode resets the local player's magus hut value, ends the exploring and wakes the current player's heroes.
// 0 or kNotReproduced.
int AiMoveHeroToDestination(MoveWorld& w, int hero, bool isLastHero, bool& exploreMode);

// philAI's moveHero(hero, dangerZones, isLastHero, exploreMode) 0x5261f0: aiEnterTown in a town; a patrol of radius 0
// stays; with movement: the hero context (a new current hero: demobilize, setHeroContext, the danger zones cleared and
// marked above difficulty 0 or for a human ally of the local player), the owner's boat cells flagged buildable (10 wood
// and 1000 gold; a town's shipyard built, or buildable with its cost), the inner moveHero on the danger map, the flags
// cleared; then a hero without movement (or asleep) in its own town goes to the garrison or swaps with a garrison hero
// that can still move or guards less. 0 or kNotReproduced.
int AiMoveHero(MoveWorld& w, int hero, std::vector<int32_t>& dangerZones, bool isLastHero, bool& exploreMode);

// determineHeroToMove(player, isLastHero): the hero with movement, awake, with the lowest primary skill total (the
// patrolling ones last); none: demobilize, no current hero, and with fewer than 8 heroes the first garrison hero of a
// town without a visitor with an army, movement and awake leaves the garrison. hero: -1 for none. 0 or kNotReproduced.
int DetermineHeroToMove(MoveWorld& w, int32_t player, uint8_t& isLastHero, int& hero);

// The steps of the turn doAI calls (ported elsewhere): type_AI_player::startTurn, philAI::getTurnAIVars,
// type_AI_player::endTurn. Each returns 0 or kNotReproduced.
struct AiTurnSteps {
    std::function<int()> startTurn, turnVars, endTurn;
    // pollSound GOG 0x4ed490: doAI's first call (the host's sound poll: timers, colour cycling, the network's poll).
    // Unset: none.
    std::function<void()> pollSound;
    // advManager::updBottomView(0, 1, 1) GOG 0x415de0 at doAI's start, before the game-over check (the host's: the
    // computer's turn view replaces a human's new-turn view). Unset: none.
    std::function<void()> bottomView;
};

// philAI::doAI(player): unless the game is over or another player is the limit: startTurn, getTurnAIVars,
// incrementHourGlass, moveAllHeroes (exploring above difficulty 0 with towns), demobilize, endTurn, moveAllHeroes again,
// demobilize. moves: moveHero calls (statistics). 0 or kNotReproduced.
int DoAi(MoveWorld& w, int32_t player, AiTurnSteps& steps, int* moves = nullptr);

}  // namespace h3::adv
