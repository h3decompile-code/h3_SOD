#pragma once
// The start of a computer player's turn (type_AI_player::startTurn and its town checkers). Reference is the original
// English GOG exe (the same addresses in ENG HD unless noted; RUS not checked); ported from homm3-decomp's source
// (src/ai_player.cpp), checked against the instructions and the diff tests (tests/difftest/diff_ai_start_turn.cpp):
//  - type_garrison_purchaser::markTown 0x428580 with type_AI_creature_purchaser::doPurchase (h3/adv/ai_creatures.h)
//    and its trades (type_AI_player::tradeResources, h3/adv/ai_player.h), playerData::hasGivenArtifact 0x4bacb0 (ENG
//    0x4ba970), town::getArmy 0x5c1460 (ENG 0x5c1860);
//  - type_town_threat_checker::checkTowns 0x4280e0, clearMarks 0x428260, markTowns 0x4282b0, markTown 0x428570,
//    canTakeTown 0x428410 (the searches of type 3: h3/adv/pathfinder.h; the estimate: h3/combat/auto_combat.h);
//  - type_AI_player::startTurn 0x4297c0 with game::calculateProduction (h3/adv/economy.h), findMagusHutValue,
//    calculateReserve, calculateDemand (h3/adv/ai_player.h) and guessGrailLocation (h3/adv/puzzle.h).
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/adv/ai_creatures.h"
#include "h3/adv/ai_player.h"
#include "h3/adv/pathfinder.h"
#include "h3/adv/puzzle.h"
#include "h3/combat/auto_combat.h"
#include "h3/game/hero_state.h"
#include "h3/map/newmap.h"

namespace h3::adv {

// playerData::hasGivenArtifact(artifact): a hero of the player's list or a garrison hero of one of its towns wears it.
// nullopt: a player outside 0..7, a hero -1 in the list (NULL), a town -1 or past the towns.
std::optional<bool> HasGivenArtifact(const map::NewMapGame& g, int32_t player, int32_t artifact,
                                     const game::HeroTables& t);

// type_garrison_purchaser::markTown GOG 0x428580 (player, town): the town's recruits bought into its army (town::getArmy: the garrison
// hero's, else the town's own) with the player's resources, trading allowed, morale 3, no adjacent army, without
// subtracting the cost; the recruits left are written back. 0 or kNotReproduced (a town or player outside the
// arrays, a town type past 8, the purchase's refusals: the state is then partly changed). w.tradeResources is used for
// the trades.
int GarrisonPurchase(map::NewMapGame& g, int32_t player, int32_t town, const game::HeroTables& t,
                     const AiCreatureWorld& w);

// The search world of the game during play (the searches of types 0..3; w.ai is left NULL). What the game object does
// not model is given: the object types, the tables, the hero world, the keymasters' visits (game+0x4e364), the current
// player's bit (u8 0x69ccc4, ENG 0x69cd10) and number.
SearchWorld PlaySearchWorld(map::NewMapGame& g, const std::vector<game::ObjectTypeTraits>& types,
                            const game::HeroTables& tables, const game::HeroWorld& heroWorld,
                            const std::array<uint8_t, 8>& keymasters, uint8_t playerBit, int32_t currentPlayer);

// canTakeTown(hero, town) 0x428410: the estimate of the hero's army at 1.25 (with the town's fortifications) against
// town::getArmy at 0.75 (with the hero as the enemy), both on the special terrain of the town's cell; true if the
// attacker keeps a value. nullopt: not reproduced (a garrison hero past the heroes, a cell past the map, the
// estimate's refusals).
std::optional<bool> CanTakeTown(const game::HeroState& hero, const game::TownState& town, const map::NewMapGame& g,
                                const combat::CombatContext& c);

// What the town checkers read besides the game.
struct TownCheckWorld {
    SearchArray* search = nullptr;  // g_searchArray (allocated for the map: InitSearch)
    SearchWorld* sw = nullptr;      // PlaySearchWorld
    const game::HeroTables* tables = nullptr;     // hero::getMobility
    const game::HeroWorld* heroWorld = nullptr;
    const combat::CombatContext* combat = nullptr;  // canTakeTown
    // The checker's virtual functions: clearMarks (the threat checker zeroes every town's +0x03; the garrison
    // purchaser does nothing) and markTown(town) (+0x03 incremented; GarrisonPurchase). 0 or kNotReproduced.
    bool clearMarks = false;
    std::function<int(int32_t town)> markTown;
    int reached = 0;  // towns the searches reached (statistics)
};

// type_town_threat_checker::checkTowns 0x4280e0 of `player` (also type_garrison_purchaser's): clearMarks; then each
// hero of every player not on the player's team and alive: its bounty (+0x11d) 0, a search of type 3 from its position
// with getMobility() + 800 points (limit and movement; in a boat by its flag 18), and markTowns 0x4282b0: each town of
// the player whose cell the search reached (layer 0) and that the hero canTakeTown sets the hero's bounty to 5000000 /
// the player's town count and is marked (isMarked is always false). 0 or kNotReproduced (a player outside 0..7, a hero
// or town -1 or past the arrays, the search's, getMobility's, canTakeTown's and markTown's refusals).
int CheckTowns(map::NewMapGame& g, int32_t player, TownCheckWorld& w);

// What startTurn reads and writes besides the game.
struct StartTurnWorld {
    AiTurnContext* turn = nullptr;         // g_aiPlayers, calculateDemand's world, the town purchases of the trades
    AiCreatureWorld* creatures = nullptr;  // the garrison purchases (tradeResources: TradeResources of `turn`)
    TownCheckWorld* checks = nullptr;      // the enemies' searches (StartTurn sets clearMarks and markTown)
    const game::HeroTables* tables = nullptr;  // calculateProduction (the specialties)
    PuzzleWorld* puzzle = nullptr;         // guessGrailLocation
    uint32_t puzzleGuess = 0;              // written: playerData +0x39 (type_point)
};

// type_AI_player::startTurn 0x4297c0 of g_aiPlayers[player]: the player's heroes and its towns' garrison heroes get
// +0x43 and +0x11c (asleep) cleared; game::calculateProduction; the magus hut value (findMagusHutValue with
// exploreMode at difficulty > 0 with towns); type_garrison_purchaser(player).checkTowns() (towns the enemies could take
// buy their recruits into the garrison), type_town_threat_checker(player).checkTowns(); calculateReserve;
// calculateDemand; playerData::guessGrailLocation. 0 or kNotReproduced (a hero or town -1 or past the lists, the
// refusals of the functions called; the state is then partly changed).
int AiStartTurn(map::NewMapGame& g, int32_t player, StartTurnWorld& w);

}  // namespace h3::adv
