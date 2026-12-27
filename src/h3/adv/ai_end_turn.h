#pragma once
// The end of a computer player's turn (type_AI_player::endTurn and the building purchases). Reference is the original
// English GOG exe (the same addresses in ENG HD; RUS not checked); ported from homm3-decomp's source
// (src/ai_player.cpp), checked against the instructions and the diff tests (tests/difftest/diff_ai_start_turn.cpp):
//  - fillProhibitedArray 0x429d50 with the inlined sumPlayerDwellings;
//  - type_AI_player::purchaseBuildings (inlined) and purchaseBuilding 0x42ae00 with the inlined valueOfBuilding,
//    valueOfSilo, getRequirements, getFullCost, markValues; valueOfDwelling 0x42b520, valueOfDwellingUpgrade
//    0x42b5b0, valueOfCastleUpgrade 0x42b670, valueOfHorde 0x42b790, valueOfHordeUpgrade 0x42b800, valueOfHall
//    0x42b8b0, getTotalValue 0x42a150, town::getCastleGrowthBonus, town::getHordeEffect, aiResourceCost(player)
//    0x526c70;
//  - type_AI_player::makeGift 0x429110 and endTurn 0x428dd0 (hireHeroes: h3/adv/ai_hire.h).
#include <array>
#include <cstdint>
#include <functional>
#include <optional>

#include "h3/adv/ai_creatures.h"
#include "h3/adv/ai_hire.h"
#include "h3/adv/ai_player.h"
#include "h3/adv/ai_start_turn.h"
#include "h3/map/newmap.h"

namespace h3::adv {

using ProhibitedCreatures = std::array<bool, 145>;  // kNumCreatureTypes: the war machines are not in it

// fillProhibitedArray GOG 0x429d50 (player): a creature is prohibited when one of its first six resources costs
// something the player's week (7 · income minus what its towns' dwellings' growth costs) does not produce; at
// difficulty 0 when the local player is not on a human team also creatures of level 6 and those whose growth · AI value
// + the local player's dwellings' (growth · AI value of all its towns) exceeds the strongest human player's. nullopt:
// not reproduced (a town -1 or past the towns, a town type past 8, GrowthRate's refusals).
std::optional<ProhibitedCreatures> FillProhibited(const map::NewMapGame& g, int32_t player, int32_t localPlayer,
                                                  const AiPlayerWorld& w);

// type_AI_player::purchaseBuilding(prohibited): over the player's towns that have not built this turn, each legal
// building not built (not the grail) gets a basic value (the castle upgrades, halls, silo, hordes, dwellings and their
// upgrades, the faction's special buildings; -1 for growth buildings of a threatened town), its requirement chain's
// full cost and the affordability-scaled value (getTotalValue: -1 when a missing resource with no income cannot be
// traded) spread over the chain; the best buildable one is traded for, then bought if the town still has not built
// (halls and the marketplace band 10..15 by canBuy — the local player's resources —, the others when the reserve plus
// the cost is covered); calculateDemand. 1 bought, 0 not, kNotReproduced (the refusals of the functions called).
int PurchaseBuilding(AiTurnContext& c, int32_t player, const ProhibitedCreatures& prohibited);

// type_AI_player::purchaseBuildings: fillProhibitedArray, then purchaseBuilding until nothing is bought. 0 or
// kNotReproduced.
int PurchaseBuildings(AiTurnContext& c, int32_t player);

// type_AI_player::makeGift(recipient) 0x429110 of g_aiPlayers[player]: each resource's surplus (supply − demand) when
// positive, at most half the difference to the recipient's stock, at most the stock − 10000 gold / − 20, minus the
// reserve, then 0 below 1000 gold / 5, 0 below 5 · the recipient's stock, not negative. A computer recipient
// recalculates its demand and gets at most its shortage (demand − supply); a human one gets the surplus and, when it plays
// here, its windows (AiTurnContext::giftDialog), or, playing elsewhere, the network messages (AiTurnContext::transmit).
// 0 or kNotReproduced (a player outside 0..7, calculateDemand's refusals).
int MakeGift(AiTurnContext& c, int32_t player, int32_t recipient);

// What endTurn reads besides the AI context.
struct EndTurnWorld {
    AiTurnContext* turn = nullptr;         // g_aiPlayers, calculateDemand's world, the town purchases of the trades
    AiCreatureWorld* creatures = nullptr;  // the garrison purchases
    TownCheckWorld* checks = nullptr;          // the enemies' searches
    const game::HeroTables* tables = nullptr;  // calculateProduction (the specialties)
    HireWorld* hire = nullptr;  // type_AI_player::hireHeroes (h3/adv/ai_hire.h); unset: kNotReproduced
};

// type_AI_player::endTurn 0x428dd0 of g_aiPlayers[player]: calculateProduction; the reserve less the income (not
// below 0); the garrison purchaser's and the threat checker's checkTowns; purchaseBuildings; hireHeroes;
// calculateDemand; with a marketplace in one of its towns, gifts to the living allies — computers first, then humans
// (the warning dialog about negative resources changes nothing). 0 or kNotReproduced (a town -1 or past the towns, the
// refusals of the functions called; the state is then partly changed).
int AiEndTurn(map::NewMapGame& g, int32_t player, EndTurnWorld& w);

}  // namespace h3::adv
