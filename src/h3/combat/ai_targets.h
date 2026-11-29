#pragma once
// The combat AI's targets, in a hidden (quick combat) battle. Reference is the original English GOG exe (ENG HD and RUS
// addresses in parentheses); ported from homm3-decomp's source, confirmed by Diff_CombatAi_Targets:
//  - combatManager::findAITargets GOG 0x422b20 (ENG 0x422ca0, RUS 0x422bd0) with army::considerAttack 0x448840
//    (0x448560, 0x448de0) and searchArray::seedCombatPosition 0x4b2da0 (0x4b2b00, 0x4b2bd0).
#include <cstdint>
#include <optional>

#include "h3/combat/ai_values.h"
#include "h3/combat/battle.h"
#include "h3/combat/combat_path.h"

namespace h3::combat {

// CombatPathCell::flags bits 26..31: the flight steps (a walker's reached cell has 0 there).
constexpr uint32_t kCellFlightStepsShift = 26;
// A stack slot's bit in a 32-bit slot mask (aiPossibleTargets, enemyCanAttack): 1 << (sideIndex & 31).
constexpr uint32_t kBitIndexMask = 31;
// A movement limit above any stack's speed (seedCombatPosition's limit for a stack that may go anywhere).
constexpr int32_t kNoReachLimit = 0x7f;

// army +0x538 in the model: the target's flat index (side * 21 + slot) + 1, 0 for none (the image keeps army*).
inline uint32_t EncodeAiTarget(StackRef r) { return uint32_t(r.side * kStacksPerSide + r.index + 1); }
// The stack an encoded target names; null for 0 or a value past both sides.
inline StackRef DecodeAiTarget(uint32_t v) {
    if (v == 0 || v > uint32_t(kSides * kStacksPerSide)) return StackRef{};
    return StackRef{int8_t((v - 1) / kStacksPerSide), int8_t((v - 1) % kStacksPerSide)};
}

// army::considerAttack(enemy, value, distance): the rounds to reach it (by the stack's speed, at least 1; one without
// speed); reachable this round sets the enemy's slot bit in +0x544; it becomes the target unless the current one is
// sooner, or as soon with a value at least as high.
std::optional<bool> ConsiderAttack(Battle& b, StackRef self, StackRef enemy, int32_t value, int32_t distance,
                                   const CombatContext& c);

// searchArray::seedCombatPosition(stack, side, limit, placement, baseSpeed): findCombatPath from the stack (baseSpeed
// -1: its speed; bound: limit 0; placement: 1000 for both), then the reached cells within baseSpeed and not over flight
// steps (in placement also inside the side's area) are valid moves (+0x4a; a double-wide stack marks its tail cell
// +0x4b too, or in placement unmarks the cell when the tail is outside the area); outside placement a shooter (not the
// catapult) can also "move" onto every enemy stack's cells. nullopt: a search refusal, a write past the squares.
std::optional<bool> SeedCombatPosition(Battle& b, CombatSearch& s, StackRef self, int32_t side, int32_t limit,
                                       bool placement, int32_t baseSpeed, const PathConstants& k,
                                       const CombatContext& c);
// combatManager::isOutsidePlacementBoundry GOG 0x4763f0 (side, hex): the attacker's area is the columns up to depth * 2
// + 1, the defender's from depth * 2 + 15.
bool OutsidePlacement(const Battle& b, int32_t side, int32_t hex);

// combatManager::findAITargets(side, current, meleeOnly, params, search): every stack of the side has its AI values
// cleared, then — unless it is gone, a siege weapon other than the ballista, empty in a simulation, stoned or blind
// for more than a round, hypnotized or berserk, or the current stack — considers each enemy (not arrow towers; with
// meleeOnly only those moving before it, and no shooters): a walker searches from its cell (its speed with meleeOnly,
// else 127) and skips enemies whose cell is not a valid move; the time is 1 for a shooter, else the search cost; the
// value is the simple attack effect (the distance when within its speed, else 0). nullopt: not reproduced.
std::optional<bool> FindAiTargets(Battle& b, CombatSearch& s, int32_t side, StackRef current, bool meleeOnly,
                                  const AiParams& p, int32_t difficulty, const PathConstants& k,
                                  const CombatContext& c);

}  // namespace h3::combat
