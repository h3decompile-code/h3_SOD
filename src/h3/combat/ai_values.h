#pragma once
// The combat AI's measures of stacks and exchanges, in a hidden (quick combat) battle. Reference is the original
// English GOG exe (ENG HD and RUS addresses in parentheses); ported from homm3-decomp's source, confirmed by
// Diff_CombatAi_Values:
//  - valueOfLuckAndMorale GOG 0x435850 (ENG 0x4354a0, RUS 0x435d50), aiValueOfMorale 0x435830, aiValueOfLuck 0x435960;
//  - army::getUnitCombatValue 0x442a50 (0x442770, 0x442ff0), army::getTotalCombatValue 0x442e60 (0x442b80, 0x443400),
//    army::getLossCombatValue 0x442fd0 (0x442cf0, 0x443570), army::getTotalHitPoints 0x443080 (0x442da0, 0x443620),
//    combatManager::getTotalCombatValue 0x41eac0 (0x41ec40, 0x41eb70);
//  - type_AI_combat_parameters: the constructor 0x435ec0 (0x435b10, 0x4363c0), simulateAttack 0x4359b0 (0x435600,
//    0x435eb0), getSimpleAttackEffect 0x435b90 / 0x435c70 (0x4357e0 / 0x4358c0), getRangedAttackValue 0x435cb0
//    (0x435900), getExchangeEffect 0x435dc0 (0x435a10).
#include <cstdint>
#include <optional>

#include "h3/combat/battle.h"

namespace h3::combat {

// valueOfLuckAndMorale(value, change, good, bad): what a change of morale or luck within -3..3 is worth, the part
// above 0 at good per point and the part below at bad.
double ValueOfLuckAndMorale(int32_t value, int32_t change, double good, double bad);
double AiValueOfMorale(int32_t morale, int32_t change);  // good 0.0173, bad -0.0833
double AiValueOfLuck(int32_t luck, int32_t change);      // good 0.0173f, bad -0.0122f (floats)

// army::getTotalHitPoints GOG 0x443080 (simulated): a clone 1, else hit points * count - lost health; simulated: less
// the AI's expected damage (+0x534), at least 0.
int32_t StackHitPoints(const BattleStack& s, bool simulated);

// army::getUnitCombatValue GOG 0x442a50 (lowestAttack, lowestDefense, ranged, _): sqrt(attack * defense) * the
// creature's fight value, attack 1 + 0.05 per point of attack modifier above the lowest (halved for a shooter in melee;
// the ballista by its controller's Artillery: doubled from advanced, times the exe's 1, 1.5, 1.5, 2 (any level read as
// the original reads it); bless/curse by the average damage against the table's; doubled for a double shooter
// shooting), defense the damage reduction times 1 + 0.05 per point above the lowest; a siege weapon or summoned stack
// shares by its hit points with the side's regular stacks. nullopt: not reproduced (a modifier refused, a creature
// outside the table).
std::optional<double> UnitCombatValue(const Battle& b, StackRef self, int32_t lowestAttack, int32_t lowestDefense,
                                      bool ranged, const CombatContext& c);
// army::getTotalCombatValue GOG 0x442e60: 0 for no creatures; a clone count * value / 5; else hit points * value / hit
// points per creature (the value shooting when it can).
std::optional<int32_t> StackCombatValue(const Battle& b, StackRef self, int32_t lowestAttack, int32_t lowestDefense,
                                        const CombatContext& c);
// army::getLossCombatValue GOG 0x442fd0 (.., ranged, damage, killsOnly): the value of the damage (plus the top
// creature's lost health when the damage finishes it); a clone count * value / 5; killsOnly values every hit point at
// 1000.
std::optional<int32_t> LossCombatValue(const Battle& b, StackRef self, int32_t lowestAttack, int32_t lowestDefense,
                                       bool ranged, int32_t damage, bool killsOnly, const CombatContext& c);
// combatManager::getTotalCombatValue GOG 0x41eac0 (side, .., includeCripples): the side's stacks but gone ones and
// arrow towers (and without includeCripples those that cannot attack).
std::optional<int32_t> SideCombatValue(const Battle& b, int32_t side, int32_t lowestAttack, int32_t lowestDefense,
                                       bool includeCripples, const CombatContext& c);

// army::getAITargetTime(): 1 for a stack that can shoot or has no speed, else the rounds to cover its target's
// distance (+0x540), at least 1.
std::optional<int32_t> AiTargetTime(const Battle& b, StackRef self, const CombatContext& c);
// army::getAITargetTime(speed) GOG 0x448bd0 (ENG 0x4488f0, RUS 0x449170): the same at the given speed.
std::optional<int32_t> AiTargetTimeAt(const Battle& b, StackRef self, int32_t speed, const CombatContext& c);

// type_AI_combat_parameters (0x28 bytes).
struct AiParams {
    int32_t lowestAttack = 0, lowestDefense = 0;  // +0x00, +0x04: over every stack with creatures but arrow towers
    uint8_t killsOnly = 0, simulated = 0;         // +0x08, +0x09
    int32_t friendlyValue = 0, enemyValue = 0;    // +0x0c, +0x10: the sides' values with cripples
    int32_t awakeFriendlyValue = 0, awakeEnemyValue = 0;  // +0x14, +0x18: without
    int32_t roundsLeft = 0;                       // +0x1c: 1..7 by the odds ladder
    int32_t ourGroup = 0, enemyGroup = 0;         // +0x20, +0x24
};
// type_AI_combat_parameters::type_AI_combat_parameters GOG 0x435ec0 (side): killsOnly when the enemy is worth more than twice as much (difficulty above 0 or a human
// side); roundsLeft from the ratio of the awake values (2.6, 1.9, 1.5, 1.31, 1.2, 1.13), 1 when one is five times the
// other. difficulty: the game's (game +0x1f6d8).
std::optional<AiParams> MakeAiParams(const Battle& b, int32_t side, int32_t difficulty, const CombatContext& c);

// simulateAttack(us, ourHits, enemy, enemyHits, ranged, distance): one strike (shooting only when it can) with the
// fire shield's return in melee, the retaliation (when the enemy can, at difficulty above 0 or for a human side), a
// double attack.
bool SimulateAttack(const Battle& b, const AiParams& p, StackRef us, int32_t& ourHits, StackRef enemy,
                    int32_t& enemyHits, bool ranged, int32_t distance, int32_t difficulty, const CombatContext& c);
// getSimpleAttackEffect GOG 0x435b90 (us, ourTotal, enemy, enemyTotal, ranged, distance): the enemy's loss value less
// ours (the AI's expected damage taken first when simulated). Without totals: the stacks' hit points.
std::optional<int32_t> SimpleAttackEffect(const Battle& b, const AiParams& p, StackRef us, int32_t ourTotal,
                                          StackRef enemy, int32_t enemyTotal, bool ranged, int32_t distance,
                                          int32_t difficulty, const CombatContext& c);
// getSimpleAttackEffect GOG 0x435c70 (us, enemy, ranged, distance): the same with the stacks' hit points.
std::optional<int32_t> SimpleAttackEffect(const Battle& b, const AiParams& p, StackRef us, StackRef enemy, bool ranged,
                                          int32_t distance, int32_t difficulty, const CombatContext& c);
// getRangedAttackValue GOG 0x435cb0: the simple shooting effect, divided (difficulty above 0 or a human side) by 10 for
// an incapacitated enemy, else by its target's time (army::getAITargetTime, when it can attack, has a target and the
// time is at most 5) or 5.
std::optional<int32_t> RangedAttackValue(const Battle& b, const AiParams& p, StackRef us, StackRef enemy,
                                         int32_t difficulty, const CombatContext& c);
// getExchangeEffect GOG 0x435dc0 (us, enemy, distance): our attack and the enemy's answer, the enemy's loss value less
// ours.
std::optional<int32_t> ExchangeEffect(const Battle& b, const AiParams& p, StackRef us, StackRef enemy, int32_t distance,
                                      int32_t difficulty, const CombatContext& c);

}  // namespace h3::combat
