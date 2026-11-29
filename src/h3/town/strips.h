#pragma once
// The town screen's two troop strips (the garrison: town::getArmy; the visitor's army) and the hero slots, as
// townManager::doCommand carries out the player's clicks. Reference is the original English GOG exe (GOG addresses,
// ENG HD in parentheses); ported from homm3-decomp's source (src/townmgr.cpp, armygrp.cpp, game.cpp, town.cpp),
// checked against the instructions and the diff test Diff_TownStrips (tests/difftest/diff_town_actions.cpp), which
// runs the image's doCommand on fake strips:
//  - townManager::doCommand 0x5d4c10 (0x5d5010): merge (2), swap (3), split (5), the hero into the garrison (7, with
//    townManager::moveHeroToGarrison 0x5d5150), out of it (8, townManager::moveHeroFromGarrison 0x5d5220) and the
//    two heroes swapped (9, town::swapHeroes); every command but selection needs the local human;
//  - armyGroup::swap 0x44ad60 (0x44aa30) (the moved count passes through a short) and armyGroup::splitArmy 0x449e90
//    (0x449b60) with the split window's limits (the amount itself is the player's: TSplitWindow).
#include <cstdint>
#include <optional>

#include "h3/adv/garrison.h"
#include "h3/map/newmap.h"
#include "h3/town/recruit.h"

namespace h3::town {

// townManager::setArmyCommand(splitEnabled, joinDialog) 0x5c7400 (0x5c7800): the command a click on the destination
// slot gives with a stack selected: the same slot — 1 (the creature's window); a source strip of another owner than
// the local player, or a destination strip of another owner than the source's (when the creatures differ) —
// selectArmy (kSelectArmy: the selection moves, no command); the same creature and owner — split (5) when splitting,
// else merge (2) unless restricted (-1); another creature or an empty slot — split (5, an empty slot when splitting)
// or move/swap (3) unless an empty slot is restricted (-1). Restricted: the source's only stack leaving its strip, in
// a town when the source is the hero strip or the town has a garrison hero, elsewhere when it is the hero strip.
constexpr int32_t kSelectArmy = -2;
struct StripClick {
    ArmyRef src, dest;
    int32_t srcIndex = 0, destIndex = 0;
    int32_t srcOwner = 0, destOwner = 0;  // strip +0x28
    bool sameStrip = false, srcIsHeroStrip = false;
    bool inTown = true;                   // townManager +0x38 not NULL
    bool townGarrisonHero = false;        // the town's +0x0c is not -1
};
int32_t StripCommand(const StripClick& c, bool splitEnabled, int32_t localPlayer);

// Merge (2): with different strips and a destination slot of another creature, the destination becomes the
// destination group's first slot of the source creature (if any); the source's count is added there and the source
// slot emptied (its type -1, count 0).
void MergeStacks(ArmyRef src, int32_t srcIndex, ArmyRef dest, int32_t& destIndex, bool sameStrip);
// armyGroup::swap(srcIndex, dest, destIndex): types exchanged; the source's old count reaches the destination as a
// short (sign-extended).
void SwapStacks(ArmyRef src, int32_t srcIndex, ArmyRef dest, int32_t destIndex);

// armyGroup::splitArmy's window: the total of both stacks; the source must keep one when a restricted side would be
// left without troops (source restricted and its only stack, or destination restricted and its only stack); the
// destination needs one when it is restricted and its only stack. Restricted (doCommand): a strip other than the
// garrison, or the garrison of a town with a garrison hero.
struct SplitLimits {
    int32_t total = 0, source = 0, destination = 0;
    int8_t minimumTransfer = 0;  // TSplitWindow +0x78
    int8_t sourceMustKeep = 0;   // +0x79
};
SplitLimits SplitArmyLimits(ArmyRef src, int32_t srcIndex, ArmyRef dest, int32_t destIndex, bool srcRestricted,
                            bool destRestricted);
// Accepting (dialogReturn 0x7802) with the window's destination amount: clamped to [minimumTransfer, total -
// sourceMustKeep]; the destination gets the source's creature and that amount (none: -1), the source the rest (none:
// -1).
void SplitArmyAccept(ArmyRef src, int32_t srcIndex, ArmyRef dest, int32_t destIndex, const SplitLimits& l,
                     int32_t destinationTroops);

// townManager::moveHeroToGarrison: playerData::addGarrisonHero of the town's owner (a refusal: the message only).
// moveHeroFromGarrison: refused with eight heroes of the owner or a garrison (the hero's army) without troops;
// else town::removeGarrisonHero. The third: town::swapHeroes for the current player. Each needs the current player
// to be the local human (else nothing). refused: the message was shown. 0 or kNotReproduced.
int MoveHeroToGarrison(map::NewMapGame& g, int32_t town, bool localHuman, const adv::OwnershipContext& c,
                       bool& refused);
int MoveHeroFromGarrison(map::NewMapGame& g, int32_t town, bool localHuman, const adv::OwnershipContext& c,
                         bool& refused);
int SwapTownHeroes(map::NewMapGame& g, int32_t town, bool localHuman, int32_t currentPlayer,
                   const adv::OwnershipContext& c);

}  // namespace h3::town
