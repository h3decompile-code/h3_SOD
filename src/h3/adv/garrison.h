#pragma once
// A town's two hero slots and the boats the AI builds, during play. Reference is the original English GOG exe (ENG HD
// addresses in parentheses); ported from homm3-decomp's source (game.cpp, town.cpp, armygrp.cpp, hero.cpp), checked
// against the instructions and the diff test Diff_AdvGarrisonAndBoats (tests/difftest/diff_adv_move.cpp):
//  - armyGroup::merge 0x44b620 (0x44b5a0);
//  - playerData::addGarrisonHero 0x4b9fc0 (0x4b9c80) with town::getArmy 0x5c1460, game::recordHideHero 0x49c720,
//    playerData::findHero 0x4ba9e0 and type_obscuring_object::restoreCell 0x4d76e0;
//  - town::swapHeroes 0x5be450 (0x5be850), town::removeGarrisonHero 0x5be390 (0x5be790) with town::placeInMap
//    0x5c13b0 and hero::placeInMap 0x4d7900;
//  - game::createBoat 0x4bb250 (0x4baf10) with game::getNewBoatId 0x4bb170, game::recordShowBoat 0x49c900,
//    type_obscuring_object::initialize 0x4d74d0 and obscureCell 0x4d75d0.
// Not ported: sendMapChange (network play). The advManager latches +0x1ec / +0x20c of the local player's current hero:
// OwnershipContext::adv.
#include <cstdint>

#include "h3/adv/ownership.h"
#include "h3/game/game_ids.h"
#include "h3/map/newmap.h"

namespace h3::adv {

// armyGroup::merge GOG 0x44b620 (source) into the 7 slots of (types, counts): each source stack with a type and a count
// above 0 joins a stack of its type, else the first slot with count 0 (its type replaced); with neither the first pair
// of equal types in the target is joined (the later one emptied) and the stack is tried again; no such pair: false,
// nothing changed. Else both written back (the source emptied).
bool ArmyMerge(int32_t types[game::kArmySlotCount], int32_t counts[game::kArmySlotCount],
               int32_t sourceTypes[game::kArmySlotCount], int32_t sourceCounts[game::kArmySlotCount]);

// playerData::addGarrisonHero(town) of the player: a visiting hero (+0x10) and no garrison hero (+0x0c), and the
// town's army merged into the hero's (else 0); a hide-hero record (the hero's owner, not a garrison); the hero off its
// cell and out of the player's list (the player's current hero -1 when it was this one); the hero becomes the
// garrison hero, no visitor. A hero not in the player's list shifts the list from index -1 as the original does
// (the current hero slot +0x04 gets the first hero). result: 0 or 1. 0 or kNotReproduced (a player or town outside
// the arrays, a visiting hero past the heroes, a hero count outside 0..8).
int AddGarrisonHero(map::NewMapGame& g, int32_t player, int32_t town, const OwnershipContext& c, uint8_t& result);

// town::swapHeroes: the garrison and visiting slots exchanged; the former visitor gets a hide-hero record (its owner,
// not a garrison), leaves its cell and the list of g_currentPlayer (`currentPlayer`; its current hero -1 when it was
// this one); the former garrison hero is placed on the town's entrance for the town's owner (hero::placeInMap, flags
// kept). 0 or kNotReproduced (a slot -1 or past the heroes, the visitor not in the list, the placement's refusals).
int SwapHeroes(map::NewMapGame& g, int32_t town, int32_t currentPlayer, const OwnershipContext& c);

// town::removeGarrisonHero GOG 0x5be390: nothing without a garrison hero; else it becomes the visitor, the garrison slot -1, and it
// is placed on the town's entrance for the town's owner. 0 or kNotReproduced.
int RemoveGarrisonHero(map::NewMapGame& g, int32_t town, const OwnershipContext& c);

// game::createBoat(x, y, z, owner, isRemoteMove, type): the first free boat record or a new one while there are fewer
// than 64 (else id -1); unless isRemoteMove a show-boat record (taken before the boat is reset); the boat reset
// (position -1, nothing obscured) and set (type, position, index, allocated, facing 2, owner, no hero, unoccupied), then
// its cell obscured (type 8, the boat's index). 0 or kNotReproduced (a cell outside the array, a town entrance under
// the boat: the original makes the boat's index the town's visiting hero).
int CreateBoat(map::NewMapGame& g, int32_t x, int32_t y, int32_t z, int32_t owner, bool isRemoteMove, int8_t type,
               const OwnershipContext& c, int32_t& id);

}  // namespace h3::adv
