#pragma once
// The adventure AI's battle estimate (type_AI_combat_data) and the auto-resolved end of a long hidden battle.
// Reference is the original English GOG exe (ENG HD and RUS addresses in parentheses; the AI estimate has the same
// addresses in GOG and ENG); ported from homm3-decomp's source, confirmed by the asm and Diff_CombatAutoResolve:
//  - type_AI_combat_data::type_AI_combat_data 0x423ee0 with checkWallArcheryPenalty 0x424790,
//    initializeCreatures 0x424120 (the VC6 sort of the monsters by value), adjustArmy 0x424880, getFastestSpeed
//    0x424960;
//    (NewmapCell::getSpecialTerrain GOG 0x4fce20 left out: its callers pass the cell's special terrain, cellSpecial)
//  - the spells: type_monster_data::getEnchantmentValue 0x423c80, getResurrectionValue 0x423d00, getSpellDamage
//    0x423de0, takeDamage 0x423ea0; type_AI_combat_data::getNextChainLightningTarget 0x4249d0, getAreaValue 0x424bf0,
//    getDamageSpellValue 0x424d20, castChainLightning 0x424fb0, castAreaEffect 0x425100, castDamageSpell 0x425260,
//    getMassDamageValue 0x4253e0, getEnchantmentValue 0x425510, castEnchantment 0x4258a0 / 0x425b10, castSpell 0x425bd0
//    (with the inlined chain/area values, mass damage, summoning and resurrection);
//  - the fight: inflictMeleeDamage 0x426170, kill 0x4262b0, inflictDamage 0x426300, getAttack 0x426390,
//    getFinalMeleeValue 0x426450, doGeneralMelee 0x4264d0, chooseMelee 0x4267c0, simulateCombat 0x426bc0;
//  - aiAutoCombat 0x427210 (RUS 0x4270e0); combatManager::autoResolveCombat GOG 0x476200 (ENG 0x475b30, RUS 0x476190),
//    which checkWin runs in a quick combat after round 30.
//  - the adventure AI's own battles and its appraisal of a battle: aiQuickCombat 0x4270c0 with
//    type_AI_combat_data::doAftermath 0x426ee0, createSkeletons 0x426df0, aiValueOfCombat 0x427330 with
//    valueOfExperience 0x527710 (ENG 0x527bf0), type_AI_player::getAttackBonus 0x428710, game::experienceValueOfStack
//    0x4ca3b0 (ENG 0x4ca070), hero::getExperienceIncrement 0x4da420 (ENG 0x4da690), VictoryConditionStruct::
//    appliesToPlayer 0x5f15a0 (ENG 0x5f1940).
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/combat/battle.h"
#include "h3/core/random.h"
#include "h3/combat/morale_luck.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"

namespace h3::combat {

// An army group (armyGroup, 0x38): the creature types and counts of its seven slots.
struct AiArmy {
    std::array<int32_t, kHeroArmySlots> types{-1, -1, -1, -1, -1, -1, -1};
    std::array<int32_t, kHeroArmySlots> counts{};
};

// The fortifications the estimate reads of the enemy's town (town +0x150: the fort 7, citadel 8 and castle 9 bits).
struct AiTown {
    uint64_t built = 0;
    int8_t owner = -1;   // +0x01: aiValueOfCombat's defending player
    uint8_t number = 0;  // +0x00: the town claimed by aiQuickCombat's winner
};

// type_monster_data (0x48): one slot of an army in the estimate.
struct AiMonster {
    int32_t index = 0, type = 0, number = 0, originalNumber = 0, speed = 0;  // +0x00..+0x10
    double meleeModifier = 0, finalMeleeModifier = 0, rangedModifier = 0;    // +0x18, +0x20, +0x28
    double valuePerHit = 0;                                                  // +0x30
    int32_t category = 0;                                                    // +0x38: 0 ranged, 1 very fast .. 4 slow
    int32_t value = 0, totalValue = 0;                                       // +0x3c, +0x40
};

// type_AI_combat_data (0x34): one side of the estimate.
struct AiCombatData {
    std::vector<AiMonster> creatures;   // +0x00
    int32_t terrain = -1;               // +0x10: the magic terrain of the map cell
    int32_t mana = 0;                   // +0x14
    uint8_t canCastSpells = 0;          // +0x18
    int32_t total = 0;                  // +0x1c: the sum of the monsters' values
    int32_t tacticsAdvantage = 0;       // +0x20
    const game::HeroState* hero = nullptr;       // +0x24
    AiArmy* army = nullptr;                      // +0x28
    const game::HeroState* enemyHero = nullptr;  // +0x2c
    uint8_t wallArcheryPenalty = 0;     // +0x30
    int16_t wallSpeedLimit = 0;         // +0x32
};

// type_AI_combat_data::type_AI_combat_data GOG 0x423ee0: the wall penalty (the enemy town's fort / citadel / castle, lifted by Earthquake, the speed limit
// lowered by Ballistics to at least 2, at most 4), the hero's mana, casting (a spellbook, no Orb of Inhibition on
// either hero; anti-magic garrisons and — before SoD — cursed ground forbid it), the magic terrain of the cell's
// special terrain (cellSpecial; -1: no cell), and the monsters (initializeCreatures). nullopt: not reproduced (a
// creature type outside the table, a speed of 0).
std::optional<AiCombatData> MakeAiCombatData(const game::HeroState* hero, AiArmy* army, double baseModifier,
                                             const game::HeroState* enemyHero, const AiTown* enemyTown,
                                             std::optional<int32_t> cellSpecial, const CombatContext& c);
// type_AI_combat_data::simulateCombat GOG 0x426bc0: rounds 1..3 (each side's melee choice, both sides' spells, the
// melee or ranged exchange), then the general melee. nullopt: not reproduced.
std::optional<bool> SimulateAiCombat(AiCombatData& attacker, AiCombatData& defender, const CombatContext& c);
// type_AI_combat_data::adjustArmy GOG 0x424880 (false): an army with nothing left is dismissed; else each slot keeps
// its number (dismissed at 0).
void AdjustAiArmy(AiCombatData& d);

// aiAutoCombat(attackingHero, defendingHero, attackingArmy, defendingArmy, defendingTown, cell): the two modifiers
// Range(75, 125) / 100 (as floats), the estimate of both sides (the defender without the town), simulateCombat, both
// armies adjusted, the heroes' mana written back. nullopt: not reproduced (no attacking hero — the mana is written
// through null —, or the estimate's refusals).
std::optional<bool> AiAutoCombat(game::HeroState* attackingHero, game::HeroState* defendingHero, AiArmy& attackingArmy,
                                 AiArmy& defendingArmy, const AiTown* defendingTown, std::optional<int32_t> cellSpecial,
                                 const CombatContext& c, Random& rng);

// The adventure-map inputs autoResolveCombat reads besides the battle.
struct AutoResolveInputs {
    std::array<game::HeroState*, kSides> heroes{};  // the two heroes as mutable records (their mana)
    std::optional<int32_t> cellSpecial;         // the combat cell's NewmapCell::getSpecialTerrain (nullopt: no cell)
    const AiTown* town = nullptr;               // the defending town (+0x53c8)
};
// combatManager::autoResolveCombat: aiAutoCombat on copies of the two army groups, then every stack of each side with
// creatures that is not a siege weapon and has a slot (+0x5c >= 0) takes its slot's number (gone at 0). nullopt: not
// reproduced (a missing army group, a slot past the copies, AiAutoCombat's refusals).
std::optional<bool> AutoResolveCombat(Battle& b, const AutoResolveInputs& in, const CombatContext& c, Random& rng);

// type_AI_player's attack bonuses as the exe starts: 0x6604f8 (computer), 0x6604fc (human); getTurnAIVars sets them.
constexpr float kAttackComputerBonus = 0.5f, kAttackHumanBonus = 0.5f;

// The adventure-map state aiValueOfCombat and aiQuickCombat read besides the estimate's.
struct AiCombatWorld {
    int8_t victoryType = -1;            // game +0x1f89c (5: defeat a hero)
    int8_t victoryForComputer = 0;      // +0x1f89e: the condition applies to computer players too
    int32_t victoryHeroId = -1;         // +0x1f8d0
    int8_t lossType = -1;               // +0x1f8e8 (1: lose a hero)
    int32_t lossHeroId = -1;            // +0x1f904
    std::array<int8_t, 8> teams{};      // +0x1f879: the players' teams
    std::array<uint8_t, 8> isHuman{};   // game::isHuman (player +0xe2; a player outside 0..7 reads player 0)
    int32_t localPlayer = 0;            // g_netLocalGamePos 0x69cca8 (ENG 0x69ccf4)
    int8_t difficulty = 0;              // +0x1f6d8
    int32_t heroGoldCost = 2500;        // g_heroGoldCost 0x67814c
    const game::HeroLevelConstants* levels = nullptr;  // the experience table
    const LuckMoraleWorld* towns = nullptr;           // getNecromancyFactor: the owner's towns
    float attackComputerBonus = kAttackComputerBonus;  // type_AI_player::getAttackBonus
    float attackHumanBonus = kAttackHumanBonus;
};
constexpr double kDefenseEstimates[5] = {0.5, 0.5, 1.0, 1.25, 1.25};  // g_defenseEstimates 0x6604d0, by difficulty

// game::experienceValueOfStack(group, hero): the hit points of every slot with a positive count, +500 with a hero.
// nullopt: a counted slot's type past the creatures.
std::optional<int32_t> ExperienceValueOfStack(const AiArmy& a, bool hero, const CombatContext& c);
// valueOfExperience(hero, army): (the hero cost + the army's AI value) / (40 * the experience of the hero's next
// level), the x87 value. nullopt: a level the experience table does not give, a type past the creatures.
std::optional<double> ValueOfExperience(const game::HeroState& h, const AiArmy& army, const AiCombatWorld& w,
                                        const CombatContext& c);
// type_AI_player::getAttackBonus GOG 0x428710 (player): 0 for no player, else the human or computer bonus
// (game::isHuman).
float AttackBonus(int16_t player, const AiCombatWorld& w);
// createSkeletons(hero, dead, destination): with a necromancy factor (limited) above 0, the factor + 0.02 of the dead's
// hit points (each creature at most the raised creature's) as raised creatures, at most each slot's count, at least 1
// in all (also with nothing dead), added to the destination (armyGroup::add: nothing when no slot fits). false: not
// reproduced (a type past the creatures with a count, the factor's refusals).
bool CreateSkeletons(const game::HeroState& h, const AiArmy& dead, AiArmy& destination, const AiCombatWorld& w,
                     const CombatContext& c);

// aiValueOfCombat(attackingHero, defendingHero, defendingArmy, defendingTown, cell): the estimate of the battle on
// copies of the armies (the attacker's aggression, halved when the map's victory is to defeat this hero; the defender
// 1.25, or the difficulty's estimate against a human), -1000000000 when the attacker loses; else the experience
// (valued by valueOfExperience), less the army's loss (0 when negative and the loss under a quarter), plus the
// defender's army value times the attack bonus of its player (with a hero or town), plus 5000000 each when the hero
// is the victory's (for the local player's team) or the loss condition's. nullopt: not reproduced (no attacking hero,
// a difficulty outside 0..4, the estimate's refusals).
std::optional<int32_t> AiValueOfCombat(const game::HeroState* attackingHero, const game::HeroState* defendingHero,
                                       const AiArmy& defendingArmy, const AiTown* defendingTown,
                                       std::optional<int32_t> cellSpecial, const AiCombatWorld& w,
                                       const CombatContext& c);

// What aiQuickCombat's aftermath does to the adventure map: advManager::heroLoses(hero, 0) for a hero left without
// creatures (adjustArmy(true)) and game::claimTown(town, winner's owner, false, true) for a won town. false: not
// reproduced. Unset: aiQuickCombat refuses where it would call them.
struct QuickCombatHooks {
    std::function<bool(game::HeroState&)> heroLoses;                 // advManager::heroLoses GOG 0x4ac930
    std::function<bool(int32_t town, int32_t owner)> claimTown;      // game::claimTown GOG 0x4c61e0
    // defendingArmy is the town's army (town::getArmy: its garrison, or its garrison hero's): claimTown clears it
    // before the armies are adjusted.
    bool townArmy = false;
};

// aiQuickCombat(attackingHero, defendingHero, defendingArmy, defendingTown, cell): as aiAutoCombat the two modifiers
// and the estimate on the real armies (the attacker's the hero's own; with a defending hero defendingArmy stands for
// its army and is written back to it); then the winner's type_AI_combat_data::doAftermath against the loser (the
// defender's when the attacker has nothing left, without the town): both heroes' mana; when the winner has creatures
// and a hero, the experience of the defeated army (+500 with a defeated hero, unless it retreats: Range(0, 100) < 60),
// giveExperience with the level-up check, the defeated hero's Grail removed and (unless it retreated) the winner's
// artifacts moved into the defeated hero's backpack (hero::transferArtifacts is called that way round), the town
// claimed; otherwise the winner's Grail removed; both armies adjusted (a side with nothing left dismissed and its hero
// lost: hooks.heroLoses); the winner's skeletons from the defeated army (the lost hero's new troops) and its Eagle Eye
// (the first spell of the loser's it lacks, of a level up to Eagle Eye + 1 and Wisdom + 2, with flag 1); the battle-long
// bonuses of both heroes cleared. true: the attacker won. nullopt: not reproduced — a hook unset or refusing, the level
// cap's message for a local human, or the estimate's and the level-up's refusals (the RNG and the armies may already
// have changed).
std::optional<bool> AiQuickCombat(game::HeroState& attackingHero, game::HeroState* defendingHero, AiArmy& defendingArmy,
                                  const AiTown* defendingTown, std::optional<int32_t> cellSpecial,
                                  const AiCombatWorld& w, game::HeroLevelWorld& level, const CombatContext& c,
                                  Random& rng, const QuickCombatHooks* hooks = nullptr);

}  // namespace h3::combat
