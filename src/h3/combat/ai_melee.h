#pragma once
// The combat AI's melee choices, in a hidden (quick combat) battle. Reference is the original English GOG exe (ENG HD
// and RUS addresses in parentheses); ported from homm3-decomp's source, confirmed by Diff_CombatAi_AttackHex:
//  - type_AI_attack_hex_chooser: the constructor GOG 0x4360c0 (ENG 0x435d10, RUS 0x4365c0), getHexAttackValue
//    0x436180 (0x435dd0, 0x436680), checkAdjacentHexes 0x436300 (0x435f50, 0x436800), findAttackHex 0x436840
//    (0x436490, 0x436d40); getMultiHeadBonus 0x436620 (0x436270, 0x436b20), getBreathBonus 0x436760 (0x4363b0,
//    0x436c60); army::getMultiHeadDirections 0x448ab0;
//  - combatManager::markEnemyAttacks 0x420260 (0x4203e0, 0x420310) with getEnemyAttackLimit, markMultiheadedEnemy
//    0x41fd60 (0x41fee0) and findAttackHexes 0x420060 (0x4201e0); combatManager::getAreaEffect 0x41f920 (0x41faa0) and
//    markFriendlyArmies 0x41fb60 (0x41fce0).
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/combat/ai_values.h"
#include "h3/combat/battle.h"
#include "h3/combat/combat_path.h"
#include "h3/core/random.h"

namespace h3::combat {

// aiGetAttackDamage GOG 0x435980 (us, ourHits, enemy, ranged, distance): the simulated average damage of the creatures ourHits
// stand for, capped at the enemy's health. nullopt: hit points 0 or a refused damage.
std::optional<int32_t> AiAttackDamage(const Battle& b, StackRef us, int32_t ourHits, StackRef enemy, bool ranged,
                                      int32_t distance, const CombatContext& c);

// getMultiHeadBonus GOG 0x436620 (side, us, ourHex, troops, enemy, enemyHex, params): the loss value of the other
// enemies the extra heads hit from ourHex (every direction; a Cerberus only the three around the enemy), each once.
std::optional<int32_t> MultiHeadBonus(const Battle& b, int32_t side, StackRef us, int32_t ourHex, int32_t troops,
                                      StackRef enemy, int32_t enemyHex, const AiParams& p, const CombatContext& c);
// getBreathBonus GOG 0x436760 (..): the loss value of the stack behind the enemy the breath reaches (negative for a
// friend).
std::optional<int32_t> BreathBonus(const Battle& b, int32_t side, StackRef us, int32_t ourHex, int32_t troops,
                                   StackRef enemy, int32_t enemyHex, const AiParams& p, const CombatContext& c);

// getEnemyAttackLimit(us, params): minus our whole loss value (the floor of a hex's threat).
std::optional<int32_t> EnemyAttackLimit(const Battle& b, StackRef us, const AiParams& p, const CombatContext& c);

// combatManager::markEnemyAttacks(us, attacks, dangerous, params): for each enemy that can attack (not arrow towers):
// a shooter is only marked dangerous (its slot bit); a walker's search (speed + 1) that reaches one of our stacks
// within its speed marks it dangerous (and a multi-headed one, at difficulty 2 and up on a computer side, prices the
// cells its heads would hit: markMultiheadedEnemy); otherwise every cell it reaches (a double-wide one also the cell
// beside, unless a moat) adds minus its simple attack effect on us, floored by EnemyAttackLimit. The search is left
// as the last enemy's. nullopt: not reproduced.
std::optional<bool> MarkEnemyAttacks(Battle& b, CombatSearch& s, StackRef us, std::array<int32_t, kHexCount>& attacks,
                                     uint32_t& dangerous, const AiParams& p, int32_t difficulty, const PathConstants& k,
                                     const CombatContext& c);

// combatManager::getAreaEffect GOG 0x41f920 (side, us, marked, params): what standing next to a friend may cost us —
// the marked enemies' fireball shots (when they can shoot) and breath, plus the side's hero's best area spell it can
// pay for (Frost Ring, Fireball, Inferno, Meteor Shower: damage on us times the chance) — as our loss value (0 or less:
// the raw total).
std::optional<int32_t> AreaEffectThreat(const Battle& b, int32_t side, StackRef us, uint32_t marked, const AiParams& p,
                                        const CombatContext& c);
// combatManager::markFriendlyArmies(us, attacks, marked, params): the cells around each of our other stacks lose the
// area threat (the first time, then 1 more each time), and a breathing friend's far cells lose the breath's value on
// us; floored by EnemyAttackLimit.
std::optional<bool> MarkFriendlyArmies(const Battle& b, StackRef us, std::array<int32_t, kHexCount>& attacks,
                                       uint32_t marked, const AiParams& p, const CombatContext& c);

// combatManager::markFirewalls GOG 0x4214f0 (us, attacks, params): every fire wall cell loses the loss value of its damage on us
// (modifySpellDamage with the owner's hero; the original passes the lowest attack as the lowest defense too).
std::optional<bool> MarkFirewalls(const Battle& b, StackRef us, std::array<int32_t, kHexCount>& attacks,
                                  const AiParams& p, const CombatContext& c);
// combatManager::markMoat GOG 0x421590 (us, attacks, params): with a moat, its cells (both rows of a wide one; the gate's cell only
// with the drawbridge up) lose the loss value of the town's moat damage.
std::optional<bool> MarkMoat(const Battle& b, StackRef us, std::array<int32_t, kHexCount>& attacks, const AiParams& p,
                             const PathConstants& k, const CombatContext& c);
// combatManager::getAttackChange GOG 0x41f3b0 (us, enemy, params): when the enemy retaliates exactly once more and survives our
// strike, what our side's stacks that can reach it this round gain against it then (over their current targets).
std::optional<int32_t> AttackChange(const Battle& b, StackRef us, StackRef enemy, const AiParams& p,
                                    const CombatContext& c);
// combatManager::hasRangedAdvantage GOG 0x420a80 (params): the sides' shooting values (the shooters' values, the hero's best damage
// spell over the army's value, the town's archers by its towers) compared.
std::optional<bool> HasRangedAdvantage(const Battle& b, const AiParams& p, const CombatContext& c);
// combatManager::inCastle GOG 0x467460 (hex): at or beyond the wall column of its row.
bool InCastle(int32_t hex, const CombatContext& c);
// combatManager::shouldStayInCastle GOG 0x4213f0 (params): the defender of a fortified town whose broken gate walls are blocked,
// with the ranged advantage, every stack inside.
std::optional<bool> ShouldStayInCastle(const Battle& b, const AiParams& p, const CombatContext& c);

// combatManager::moveToward GOG 0x41f580 (us, hex, attacks, considerWaiting): a path to the hex (not while bound or without
// speed: false); the furthest cell of this round's walk not more dangerous than the best so far (later rounds only
// once one was taken; considering waiting, every cell), stopping at a moat for walkers; next action 2 to that cell,
// 8 (wait) when waiting is considered and the walk does not get safer, 3 (or 8) when it does not move.
std::optional<bool> MoveToward(Battle& b, CombatSearch& s, StackRef us, int32_t hex,
                               const std::array<int32_t, kHexCount>* attacks, bool considerWaiting,
                               int32_t difficulty, const PathConstants& k);
// combatManager::chooseDefenseHex GOG 0x4205d0 (us, client, bestHex, openHexes, search): the free cells around a shooter we could
// stand on to shield it (counted in openHexes), the soonest, covering two of its sides if we are double-wide, then
// the one on its far side (by the cells' screen x and its facing).
std::optional<bool> ChooseDefenseHex(const Battle& b, StackRef us, StackRef client, int32_t& bestHex,
                                     int32_t& openHexes, const CombatSearch& s);
// combatManager::attemptShooterDefense GOG 0x420760 (us, search, params): the most valuable of our shooters that needs a shield (not
// arrow towers, the catapult, nor shooters without the melee penalty), divided by its open cells, the soonest first;
// next action 3 when the last cell examined is ours (the original tests the last one, not the best), else a move
// toward the best cell (no threat map).
std::optional<bool> AttemptShooterDefense(Battle& b, CombatSearch& s, StackRef us, const AiParams& p,
                                          int32_t difficulty, const PathConstants& k, const CombatContext& c);
// combatManager::chooseToRun GOG 0x4208f0 (us, attacks, search): at difficulty 2 and up or on a human side, a threatened stack that
// can move runs to the reachable cell (this round, no flight steps) with the least threat, the nearest on a tie.
std::optional<bool> ChooseToRun(Battle& b, CombatSearch& s, StackRef us, const std::array<int32_t, kHexCount>& attacks,
                                int32_t difficulty, const PathConstants& k);

// combatManager::chooseMeleeTarget GOG 0x421680 (us, teleport, actionValue, params): the threat map (fire walls, the moat from
// Shadow of Death on, the enemies at difficulty above 0 or for a human side, the friends at 2 and up), our search,
// then each enemy: the attack hex chooser, the exchange and the hex value (harpies prefer the hex; a losing exchange
// with the ranged advantage takes the hex instead), skipped when losing and the hex is worse than its threat, scored
// times Range(75, 100) / 100 by the round it is reached; then the move and attack (6), a move toward it, or none.
// nullopt: not reproduced (an index outside the arrays, a refused search or value).
std::optional<bool> ChooseMeleeTarget(Battle& b, CombatSearch& s, StackRef us, bool teleport, int32_t& actionValue,
                                      const AiParams& p, int32_t difficulty, const PathConstants& k,
                                      const CombatContext& c, Random& rng);
// combatManager::isValidTeleport(stack, hex) GOG 0x5a3700: another hex the stack fits on; below advanced (the current
// side's hero's Teleport expertise) not across the moat, below expert only in line of sight.
std::optional<bool> ValidTeleport(const Battle& b, StackRef self, int32_t hex, const CombatContext& c);
// searchArray::markTeleport(stack, group) GOG 0x4b2ff0: the valid teleport hexes off the edge columns as reached at
// cost 1 (valid moves), then each enemy with a reached neighbour (from the last direction back) marked at cost 1.
std::optional<bool> MarkTeleport(Battle& b, CombatSearch& s, StackRef self, int32_t group, const CombatContext& c);
// combatManager::chooseMeleeAction GOG 0x421f80 (us, teleport, simulated, side): the parameters, findMoveOrder, findAITargets
// (melee only) and chooseMeleeTarget; otherwise wait (8: not in the waiting phase, difficulty 2 and up or a human
// side) or defend (3). Returns the action's value.
std::optional<int32_t> ChooseMeleeAction(Battle& b, CombatSearch& s, StackRef us, bool teleport, bool simulated,
                                         int32_t side, int32_t difficulty, const PathConstants& k,
                                         const CombatContext& c, Random& rng);

// getAreaAttackValue GOG 0x41eda0 (us, hex, side, params): a lich's or magog's shot at the hex — markAreaEffect radius 1 — counts
// the ranged value against each enemy hit and minus the simple effect on each friend (undead spare undead off the
// centre).
std::optional<int32_t> AreaAttackValue(Battle& b, StackRef us, int32_t hex, int32_t side, const AiParams& p,
                                       int32_t difficulty, const CombatContext& c);
// combatManager::chooseShooterTarget GOG 0x41eb80 (us, params, bestValue): the enemy (not arrow towers; with creatures in a
// simulation) with the best ranged value — for liches and magogs the better area value of its two cells, none below
// 0 — preferring able enemies; its hex, -1 for none.
std::optional<int32_t> ChooseShooterTarget(Battle& b, StackRef us, const AiParams& p, int32_t& bestValue,
                                           int32_t difficulty, const CombatContext& c);
// combatManager::chooseCyclopsAction GOG 0x41eea0 (bestValue, side, params): an attacker's cyclops in a siege bombards one of the
// weakest standing walls 1, 2, 4, 5 (Range(1, count) among them; next action 9) when the stacks without a target are
// worth more of our side than three times the shot of the enemy's.
std::optional<bool> ChooseCyclopsAction(Battle& b, CombatSearch& s, int32_t bestValue, int32_t side, AiParams& p,
                                        int32_t difficulty, const PathConstants& k, const CombatContext& c,
                                        Random& rng);
// combatManager::chooseShooterAction GOG 0x41f060 (us, simulated, side): the enemies' targets, the best shot (7 at its hex; again
// without killsOnly when nothing was worth a kill), a cyclops' wall shot, or defend (3).
std::optional<bool> ChooseShooterAction(Battle& b, CombatSearch& s, StackRef us, bool simulated, int32_t side,
                                        int32_t difficulty, const PathConstants& k, const CombatContext& c,
                                        Random& rng);

// army::setAIExpectedDamage GOG 0x4430d0 (v): the expected damage (+0x534), capped at the stack's hit points.
void SetAiExpectedDamage(BattleStack& s, int32_t v);

// simulateSimpleAttack(us, target, distance, ranged, breath): our simulated hit points' average damage is added to
// the target's expected damage (+0x534, capped at its hit points); in melee (not by breath) the fire shield's return
// to ours.
std::optional<bool> SimulateSimpleAttack(Battle& b, StackRef us, StackRef target, int32_t distance, bool ranged,
                                         bool breath, const CombatContext& c);
// combatManager::simulateMeleeAttack GOG 0x4227a0 (us, target, side): from the chosen hex (+0x40): the attack (a multi-headed stack
// hits every enemy its heads reach, a breather also the stack behind), the retaliation (at difficulty above 0 or for a
// human side), a second strike while the target is not expected dead.
std::optional<bool> SimulateMeleeAttack(Battle& b, const CombatSearch& s, StackRef us, StackRef target, int32_t side,
                                        int32_t difficulty, const CombatContext& c);
// combatManager::simulateActions GOG 0x422880 (order, i, side): from i on, each stack that can act chooses (simulated) and its
// shot or melee attack is simulated, until a stack of the other side. Returns where it stopped.
std::optional<size_t> SimulateActions(Battle& b, CombatSearch& s, const std::vector<StackRef>& order, size_t i,
                                      int32_t side, int32_t difficulty, const PathConstants& k, const CombatContext& c,
                                      Random& rng);
// combatManager::simulateCombat GOG 0x422a40 (side, checkingSurrender): the move order, every expected damage reset, our side's
// actions until the enemy's turn (then the enemy's too when checking surrender); the next action is kept.
std::optional<bool> SimulateCombat(Battle& b, CombatSearch& s, int32_t side, bool checkingSurrender, int32_t difficulty,
                                   const PathConstants& k, const CombatContext& c, Random& rng);

// combatManager::doCompAI GOG 0x4221f0 (_): the computer's choice for the acting stack (+0x132b8): the selector and highlighter
// off, the stack's target (+0x10/+0x14) cleared, next action 3, then a shooter's (or the ballista's) choice, else
// the melee choice (not simulated). nullopt: not reproduced (the tactics phase's shooter placement, a refused
// choice).
std::optional<bool> DoCompAi(Battle& b, CombatSearch& s, int32_t difficulty, const PathConstants& k,
                             const CombatContext& c, Random& rng);
// combatManager::berserkAttack GOG 0x4222c0 (us, target): the stack's target (+0x10/+0x14) is set; a path for no side to the
// target (its other half if the head is in an edge column): none — 12; one step — attack from where it stands (6);
// out of reach this round — the target is cleared and it moves toward the path's second cell; else attack from that
// cell. Hitting a friend sets the side's "doh" (+0x53dc).
// combatManager::placeShooter(us) GOG 0x422060 (in tactics): wait (8) without speed or for a human side at difficulty
// 0; else the valid hex in the side's area with the fewest open neighbours (a neighbouring shooter counts 1000; on a
// tie the stack's own hex), moved to (2) unless it is the stack's own.
std::optional<bool> PlaceShooter(Battle& b, CombatSearch& s, StackRef us, int32_t difficulty, const PathConstants& k,
                                 const CombatContext& c);
std::optional<bool> BerserkAttack(Battle& b, CombatSearch& s, StackRef us, StackRef target, int32_t difficulty,
                                  const PathConstants& k, Random& rng);

// type_AI_attack_hex_chooser (0x2c bytes).
struct AttackHexChooser {
    StackRef attacker, defender;
    int32_t speed = 0;
    const std::array<int32_t, kHexCount>* enemyAttacks = nullptr;  // the threat at each hex (markEnemyAttacks)
    const CombatSearch* search = nullptr;
    int32_t enemyTroopsLeft = 0, ourTroops = 0;
    int32_t bestValue = 0, bestHex = -1, bestTime = 0;
    const AiParams* params = nullptr;
};
// type_AI_attack_hex_chooser::type_AI_attack_hex_chooser GOG 0x4360c0: the attacker's speed, our troops and the enemy's left after our strike.
std::optional<AttackHexChooser> MakeAttackHexChooser(const Battle& b, StackRef attacker, StackRef defender,
                                                     const std::array<int32_t, kHexCount>& enemyAttacks,
                                                     const CombatSearch& search, const AiParams& p,
                                                     const CombatContext& c);
// findAttackHex: the cells around the enemy (both halves; a double-wide attacker also the row beyond) reached
// without flying steps, the soonest first, by value — the shooters next to the cell that would lose their shot, the
// heads' and breath's extra victims (and the enemy's against us when it retaliates), the threat there; on a tie the
// cheaper path (cavaliers and champions: the dearer). true when one was found (bestHex). nullopt: not reproduced.
std::optional<bool> FindAttackHex(const Battle& b, AttackHexChooser& h, int32_t difficulty, const CombatContext& c);

// The creatures' spells in the melee AI (ai_creature_spell.cpp), ported from homm3-decomp's src/ai.cpp and
// src/army.cpp:
//  - army::canCastSpell(hex) GOG 0x4476c0: spell charges, canCastSpells(controlling side, creature), a hex on the
//    field; archangels and pit lords a resurrection target there with a size above 0 (canCastResurrect GOG 0x4473d0,
//    getResurrectionSize), the master genie a useful caliph spell on the stack, the faerie dragon its chosen spell,
//    the elementals their protection and the ogre mage Bloodlust valid on the stack (validSpellTargetArmy).
std::optional<bool> CreatureCanCastAt(const Battle& b, StackRef self, int32_t hex, const CombatContext& c);
// army::getResurrectionSize (the archangel's or pit lord's raise on the target; ai_creature_spell.cpp). nullopt: a
// division by zero hit points.
std::optional<int32_t> GetResurrectionSize(const BattleStack& caster, const BattleStack& target, const CombatContext& c);
//  - combatManager::chooseSpellAction(us, bestValue, estimate) GOG 0x421280: not in the tactics phase, the side may cast
//    creature spells, the stack has charges; archangels and pit lords chooseResurrectAction GOG 0x421000 (the best
//    resurrection target of the side by the raised creatures' combat value, doubled when ahead in the last round; the
//    pit lord values demons), master genies and ogre magi chooseCreatureSpell GOG 0x420d20 (type_AI_spellcaster for
//    creature spells; with a value already, 30% give up; the best target by getCaliphValue / getOgreMageValue), faerie
//    dragons chooseFaerieDragonSpellTarget GOG 0x420f00 (the best hex by getFaerieDragonSpellValue). true: next action
//    10 at the chosen hex, bestValue updated. nullopt: not reproduced.
std::optional<bool> ChooseSpellAction(Battle& b, CombatSearch& s, StackRef us, int32_t& bestValue, const AiParams& p,
                                      int32_t difficulty, const PathConstants& k, const CombatContext& c, Random& rng);

}  // namespace h3::combat
