#pragma once
// The computer player's destination list and its hiring of heroes. Reference is the original English GOG exe (the same
// addresses in ENG HD unless noted; RUS not checked); ported from homm3-decomp's source (src/ai_player.cpp, town.cpp,
// game.cpp), checked against the instructions and the diff tests (tests/difftest/diff_ai_hire.cpp):
//  - findAllDestinations 0x42edd0 with the inlined checkHolyGrail, markDestinations 0x42f570, hero::isInPatrolRadius
//    0x4e56e0 (ENG 0x4e5950), game::getTownId 0x4bb870 (ENG 0x4bb530); the searches of types 2, 4 and 5
//    (h3/adv/pathfinder.h), aiValueOfEvent 0x528040 (ENG 0x528520; h3/adv/ai_event.h), aiGetValueOfArtifact 0x433aa0
//    (h3/adv/ai_artifact.h);
//  - type_AI_player::hireHeroes 0x431360 with the inlined totalArtifactValue, considerHiring 0x431800, valueOfHiring
//    0x431bd0 with the inlined type_AI_creature_swapper::doSwap (h3/adv/ai_creatures.h), town::hire 0x5c12e0 (ENG
//    0x5c16e0) with town::placeInMap and hero::placeInMap 0x4d7900 (ENG 0x4d7b70; h3/map/newmap_heroes.h), town::
//    giveSpells, game::replaceRecruit 0x4c86a0 (ENG 0x4c8360) with game::getNewHeroId (h3/map/newmap_recruits.h).
// The adventure window's animateBottomView goes to the host (DestinationWorld::animateBottomView); checkDoMain does
// nothing here; sendMapChange (network play) is not modelled.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/adv/ai_artifact.h"
#include "h3/adv/ai_creatures.h"
#include "h3/adv/ai_event.h"
#include "h3/adv/pathfinder.h"
#include "h3/adv/town_buy.h"
#include "h3/map/newmap.h"

namespace h3::adv {

// HeroDestination (0x10).
struct HeroDestination {
    uint32_t point = 0;      // +0x00: type_point
    int32_t value = 0;       // +0x04
    int32_t moveCost = 0;    // +0x08
    uint8_t isNearby = 0;    // +0x0c
    uint8_t isCritical = 0;  // +0x0d
};

// What the destination search reads besides the game.
struct DestinationWorld {
    map::NewMapGame* game = nullptr;
    // The searches: sw->ai values the hostile objects (types 4 and 5); sw->currentPlayer and sw->playerBit are
    // g_currentPlayer (whose heroes, towns and vision count) and g_curPlayerBit.
    SearchWorld* sw = nullptr;
    const AiEventWorld* events = nullptr;  // aiValueOfEvent; the players' puzzle guesses (+0x39: checkHolyGrail)
    AiArtifactWorld* artifacts = nullptr;  // aiGetValueOfArtifact(grail, owner)
    const game::HeroTables* tables = nullptr;     // hero::getMobility
    const game::HeroWorld* heroWorld = nullptr;
    // g_oneUseEvents 0x693718 (ENG 0x693768): the startup marks the indices 0..36 (the count of its list of one-use
    // object types), not the types themselves.
    const std::array<uint8_t, 232>* oneUseEvents = nullptr;
    // TAdventureMapWindow::animateBottomView(0) GOG 0x402b90 inside the searches (markDestinations, findAllDestinations,
    // aiChooseDestination, philAI's moveHero): the enemy turn's hourglass a frame on when its delay passed (the
    // host's). Unset: nothing (ADV-F44).
    std::function<void()> animateBottomView;
};

// hero::isInPatrolRadius(point): no patrol (radius < 0 or x 0xff): true; else the same level and the Manhattan distance
// to the patrol centre at most the radius.
bool IsInPatrolRadius(const game::HeroState& h, uint32_t point);

// markDestinations(hero, maxDistance, search, friendlyDistances, type): the danger under the hero (the search's danger
// map, 0 without one); the hero's search of `type` from its position (limit maxDistance, its movement points); then
// for every other hero of the current player whose cell that search reached (layer 0): a type-2 search from its
// destination (+0x35.., the extra cost (+0x41 − its movement) as a 16-bit value, 0 when +0x41 is above the movement) —
// or from its position when the destination is not on the map — with its maximum movement as limit and points, in a
// boat on water; each cell it reaches inside that hero's patrol radius keeps the lowest 16-bit cost + extra in
// friendlyDistances (levels · width · height). nullopt: not reproduced (a hero -1 or past the heroes, cells past the
// arrays, the searches' refusals).
std::optional<int32_t> MarkDestinations(DestinationWorld& w, SearchArray& s, int hero, int32_t maxDistance,
                                        std::vector<uint16_t>& friendlyDistances, int32_t type);

// findAllDestinations(hero, search, destinations, maxDistance, hiringHero, allowSpells, exploreMode): markDestinations
// (type 4 with the spells, else 5); in a town of the hero's square with threats (+0x03) the hero protects it (more than
// one threat: no destinations); then each cell the search first reached (the fresh list, from the last): without
// spells one whose cost is below its order is skipped; a cell without an entrance needs the current player not to see
// it and to have towns; the hero's patrol radius; protecting: only enemy heroes within today's movement (critical); the
// hero's own cell is skipped, a one-use object (oneUseEvents) a friend reaches cheaper too; the move cost is the order
// (10000 when hiring); an unseen cell (with towns) is worth 100 (100000 exploring), else aiValueOfEvent (≤ 0 dropped
// unless 0 with a negative danger); then (not protecting) the puzzle guess of the hero's owner when the search reached
// it, it is not another hero's cell, inside the patrol radius and no friend is closer: 5000000 for the build-grail
// victory, else the grail's artifact value, its move cost at least getMobility + movement. Returns the danger under the
// hero. nullopt: not reproduced (an owner outside 0..7, cells past the arrays, a hero -1 under an entrance, the
// valuations' refusals).
std::optional<int32_t> FindAllDestinations(DestinationWorld& w, SearchArray& s, int hero,
                                           std::vector<HeroDestination>& destinations, int32_t maxDistance,
                                           bool hiringHero, bool allowSpells, bool exploreMode);

// What hiring reads besides the game and the destination world.
// The exe data hireHeroes may read past its two limit tables (HireWorld::limitsData): GOG 0x660318..0x66072c.
constexpr uint32_t kHireLimitsWindowVa = 0x660318, kHireLimitsWindowSize = 0x414;

struct HireWorld {
    DestinationWorld* dest = nullptr;      // valueOfHiring's search (dest->game is the game)
    const AiCreatureWorld* creatures = nullptr;  // the swap with the town's army and the purchase of its recruits
    TownBuyContext* buy = nullptr;         // the tavern (town::buyBuilding; buy->own: canBuy's local player, the
                                           // records' player, the tables), town::hire
    int32_t heroGoldCost = 2500;           // [0x67814c] (ENG 0x67819c)
    // hireHeroes reads g_heroLimits[difficulty] and g_globalLimits[difficulty] with no bound (the difficulty a signed
    // byte): limitsData is the image's bytes from kHireLimitsWindowVa (g_heroLimits[-128]) to g_globalLimits[128];
    // empty: a difficulty outside 0..4 refuses. type_AI_player's attack bonuses (0x6604f8 / 0x6604fc, inside the
    // window) change during the game: when set, these are read there instead of limitsData.
    std::vector<uint8_t> limitsData;
    const float* attackComputerBonus = nullptr;
    const float* attackHumanBonus = nullptr;
    int32_t resourceMode = 3;              // *[0x69928c] (getNewHeroId)
    // hireHeroes compares an uninitialized value when the second tavern slot is empty: the stack slot holds the
    // address of the player's record (game + 0x20ad0 + team · 0x168), compared as a signed integer.
    uint32_t playerAddress = 0;
    // The valuation worlds keep copies of the game state (the players' resources, hero lists and AI resource values,
    // the towns' buildings): called when hireHeroes starts (the turn's earlier steps change them), after valueOfHiring
    // has changed the player's resources and the candidate's army (before its search), and after they are restored.
    std::function<void()> playersChanged;
    int searches = 0;                      // findAllDestinations calls (statistics)
    int destinations = 0;                  // destinations found (statistics)
};

// game::replaceRecruit(player, slot): getNewHeroId(player, the other slot's hero class or 18, 0, 18) into the slot;
// a hero found becomes heroOwner 0x40 with full spell points and one-unit starting troops (setRandomHeroArmies). 0 or
// kNotReproduced (a player outside 0..7, a slot outside 0..1, the refusals of the functions called).
int ReplaceRecruit(map::NewMapGame& g, int32_t player, int32_t slot, HireWorld& w);

// town::hire GOG 0x5c12e0 (hero, player): the tavern slot of the hero (2 when in neither), the hero's price paid,
// hero::placeInMap at the town (a show-hero record among the play records, flag 1), town::giveSpells, replaceRecruit. 0
// or kNotReproduced.
int TownHire(map::NewMapGame& g, int32_t town, int32_t hero, int32_t player, HireWorld& w);

// hero::hire(player, point) 0x4d7890 (ENG 0x4d7b00), the map tavern's hire: the hero's tavern slot (the original
// searches past the two slots without a bound: a hero in neither refuses), the hero's price paid, hero::placeInMap at
// the point (a show-hero record among the play records, flags reset), replaceRecruit. 0 or kNotReproduced.
int MapHire(map::NewMapGame& g, int32_t hero, int32_t player, uint32_t point, HireWorld& w);

// valueOfHiring(town, candidate, search): on the candidate as if hired at the town (owner, its AI experience value 0,
// the hero's price paid): the swap with the town's army and the purchase of its recruits (subtracting their cost);
// placed on the town (the position is kept afterwards), findAllDestinations(0x7fff, hiring); the destinations' values
// summed, those behind a monster (a negative way value, the guard's x below 255) pooled on the guard's cell and counted
// when positive, an own hero's cell taking its destination's value; the best of the player's heroes on the level whose
// cell the search reached (its value plus a negative guard's) — then everything but the position restored. Returns
// (best + total) / (1 + heroes reached). nullopt: not reproduced.
std::optional<int32_t> ValueOfHiring(map::NewMapGame& g, int32_t town, int32_t candidate, SearchArray& s, HireWorld& w);

// considerHiring(player, candidate): its artifacts' values and its army's cost (the AI's resource values) against the
// player's heroes' price; each town of the player without a visitor (a tavern to buy — buildable and payable by the
// LOCAL player — costs its AI value) gets valueOfHiring; the best town above that buys its tavern if needed and hires
// the hero. 1 hired, 0 not, kNotReproduced.
int ConsiderHiring(map::NewMapGame& g, int32_t player, int32_t candidate, HireWorld& w);

// type_AI_player::hireHeroes 0x431360 of player `team`: fewer than 8 heroes, the hero's price in gold, below the hero
// limit of the difficulty (2..6) and — with heroes — the computer players' heroes below the global limit (8..20); the
// tavern hero with the higher artifact value (ties: the higher primary skill total) is considered. 1 hired, 0 not,
// kNotReproduced (a difficulty outside 0..4, the refusals of the functions called).
int HireHeroes(map::NewMapGame& g, int32_t team, HireWorld& w);

}  // namespace h3::adv
