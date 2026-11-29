#pragma once
// The combat AI's turn order, in a hidden (quick combat) battle. Reference is the original English GOG exe (ENG HD and
// RUS addresses in parentheses); ported from homm3-decomp's source, confirmed by Diff_CombatAi_MoveOrder:
//  - combatManager::findMoveOrder GOG 0x41f140 (ENG 0x41f2c0, RUS 0x41f1f0) with getMoveOrder and the VC6 std::sort
//    it instantiates (0x423630, 0x423340, 0x423820, 0x4237c0) over func_moves_before 0x4235c0.
#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

#include "h3/combat/battle.h"
#include "h3/core/vc6_sort.h"

namespace h3::combat {

using h3::Vc6Sort;  // h3/core/vc6_sort.h (callers name it combat::Vc6Sort)

// getMoveOrder(stack): first aid tents and ammo carts -100000; blind or stoned for more than a round -10000; done or
// incapacitated speed - 1000; waiting (or the waiting phase) -speed; else the speed.
int32_t MoveOrderKey(const Battle& b, const BattleStack& s);
// combatManager::findMoveOrder(result): every stack but arrow towers and gone ones gets its key (+0x190), they are
// sorted (higher key first, then the lower slot), then where the next stack is not of the side due (starting with the
// acting side, +0x132b8), the first later stack of the same key and of that side is swapped in; the sides then
// alternate. +0x190 becomes count - rank. The order is returned. nullopt: a count past the arrays.
std::optional<std::vector<StackRef>> FindMoveOrder(Battle& b);

}  // namespace h3::combat
