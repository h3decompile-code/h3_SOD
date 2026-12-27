#pragma once
// The combat AI's spell choice (type_AI_spellcaster), in a hidden (quick combat) battle. Reference is the original
// English GOG exe (ENG HD and RUS addresses in parentheses); ported from homm3-decomp's source, confirmed by
// Diff_CombatAi_Spellcaster:
//  - the constructor GOG 0x4369c0 (ENG 0x436610, RUS 0x436ec0) and the enemy's (the parent) constructor,
//    findEnemyAttacks 0x43c040 (0x43bc90, 0x43c540) with setMeleeEnemies, addEnemy and setWorstEnemies,
//    checkSimulation, isLastAction, shouldAttackNow 0x436c60, spellsNotRequired;
//  - the damage valuations (getDamageValue .. considerMassDamage), confirmed by Diff_CombatAi_SpellDamageValues;
//  - the enchantment valuations (ai_enchant.cpp) through getEnchantmentFunction GOG 0x43b690 (ENG 0x43b2e0, RUS
//    0x43bb90), confirmed by Diff_CombatAi_EnchantValues; their addresses are in re/notes/combat.md.
#include <array>
#include <cstdint>
#include <memory>
#include <optional>

#include "h3/combat/ai_values.h"
#include "h3/combat/battle.h"
#include "h3/combat/combat_path.h"
#include "h3/core/random.h"
#include "h3/game/hero_state.h"

namespace h3::combat {

// type_AI_enemy_data (0x10 bytes): the strongest enemy that can strike one of our stacks, and the sums.
struct AiEnemyData {
    uint32_t enemy = 0;       // +0x00: army* (the model: the flat index + 1, 0 none)
    int32_t damage = 0;       // +0x04: its average damage on our stack
    int32_t count = 0;        // +0x08: how many enemies can
    int32_t totalDamage = 0;  // +0x0c
};

// type_AI_spellcaster (0x410 bytes; +0x00 the vftable).
struct AiSpellcaster {
    const game::HeroState* ourHero = nullptr;    // +0x04
    const game::HeroState* enemyHero = nullptr;  // +0x08
    int32_t side = 0, enemySide = 1;             // +0x0c, +0x10
    uint32_t enemyCanAttack = 0;                 // +0x14: the enemies' slot bits that can strike one of ours
    uint32_t canBeAttacked = 0;                  // +0x18: the enemies (by index) whose melee reaches one of ours
    uint8_t winLikely = 0, isCreatureSpell = 0;  // +0x1c, +0x1d
    AiParams estimate;                           // +0x20
    AiSpellcaster* enemyCaster = nullptr;        // +0x48: the enemy's view (owned by the main caster)
    uint8_t ownsEnemyCaster = 0;                 // +0x4c
    std::array<AiEnemyData, kSideStacks> meleeEnemies{};  // +0x50
    std::array<AiEnemyData, kSideStacks> attacks{};       // +0x190
    std::array<AiEnemyData, kSideStacks> worstEnemies{};  // +0x2d0
    std::unique_ptr<AiSpellcaster> owned;        // not in the object: the enemy caster's storage
    int32_t difficulty = 0;                      // not in the object: the game's (simulateAttack, getExchangeEffect)

    AiSpellcaster() {}
    // type_AI_spellcaster::~type_AI_spellcaster GOG 0x436c30: deletes the enemy caster when it owns it (`owned`).
    ~AiSpellcaster() {}
};

// type_AI_spellcaster::type_AI_spellcaster GOG 0x4369c0 (side, creatureSpell): the parameters, the heroes, findMoveOrder, simulateCombat(side), whether
// every enemy is expected dead (winLikely), both sides' AI targets, findEnemyAttacks, then the enemy's caster built
// with this one as its enemy (estimate, heroes, checkSimulation, findEnemyAttacks). nullopt: not reproduced.
std::optional<std::unique_ptr<AiSpellcaster>> MakeAiSpellcaster(Battle& b, CombatSearch& s, int32_t side,
                                                                bool creatureSpell, int32_t difficulty,
                                                                const PathConstants& k, const CombatContext& c,
                                                                Random& rng, const char** why = nullptr);
// type_spell_choice (0x24 bytes): type_enchant_data (spell, mastery, power, duration, checkResistance) and the
// choice.
struct SpellChoice {
    int32_t spell = -1, mastery = 0, power = 0, duration = 0;  // +0x00..+0x0c
    uint8_t checkResistance = 1;                                // +0x10
    int32_t target = -1, secondTargetHex = -1, value = 0;       // +0x14, +0x18, +0x1c
    uint8_t castNow = 0;                                        // +0x20

    // type_spell_choice::type_spell_choice() GOG 0x436950: no spell (-1), no mastery, power and duration 0, the
    // resistance checked; no target, value 0, not now (the member initializers).
    SpellChoice() {}
    // type_spell_choice::type_spell_choice(spell, mastery, power, duration) GOG 0x436980 (type_enchant_data's
    // constructor inlined: checkResistance 1).
    SpellChoice(int32_t newSpell, int32_t newMastery, int32_t newPower, int32_t newDuration)
        : spell(newSpell), mastery(newMastery), power(newPower), duration(newDuration) {}
};

// type_AI_spellcaster::getDamageValue GOG 0x436e30 (spell, base, targetHero, target): the loss value of the damage
// (through our hero's and the target's rules) times the chance, capped at its hit points; a stack that cannot attack
// counts double less its value.
std::optional<int32_t> AiDamageValue(const Battle& b, const AiSpellcaster& a, int32_t spell, int32_t base,
                                     StackRef target, const CombatContext& c);
// type_AI_spellcaster::getDamageSpellValue GOG 0x436f60 (enemy, caster): the spell's damage (factor * power + effect[mastery]) on the enemy.
std::optional<int32_t> AiDamageSpellValue(const Battle& b, const AiSpellcaster& a, StackRef enemy,
                                          const SpellChoice& caster, const CombatContext& c);
// type_AI_spellcaster::getMassDamageEffect GOG 0x436fb0 (enemyDamage, friendlyDamage): the enemy's loss less ours when
// it hurts the enemy more (by the sides' values, in floats) and less than our whole value.
int32_t AiMassDamageEffect(const AiSpellcaster& a, int32_t enemyDamage, int32_t friendlyDamage);
// getGroupDamageValue(spell, base, group, hero): the side's stacks from the last back.
std::optional<int32_t> AiGroupDamageValue(const Battle& b, const AiSpellcaster& a, int32_t spell, int32_t base,
                                          int32_t group, const CombatContext& c);
// type_AI_spellcaster::getAreaEffectValue GOG 0x437040 (spell, base, mastery, hex): the spell's area at the hex (markAreaEffect), our stacks against the
// enemy's.
std::optional<int32_t> AiAreaEffectValue(Battle& b, const AiSpellcaster& a, int32_t spell, int32_t base,
                                         int32_t mastery, int32_t hex, const CombatContext& c);
// considerAreaEffect(choice): the best hex off the edge columns (castNow).
std::optional<bool> ConsiderAreaEffect(Battle& b, const AiSpellcaster& a, SpellChoice& choice, const CombatContext& c);
// type_AI_spellcaster::getChainLightningValue GOG 0x437190 (power, mastery, target): the strikes (4, 4, 5, 5) from the target on, halving, each next
// target found without a roll; the marks (+0x547c) cleared first and set on each.
std::optional<int32_t> AiChainLightningValue(Battle& b, const AiSpellcaster& a, int32_t power, int32_t mastery,
                                             StackRef target, const CombatContext& c);
// type_AI_spellcaster::considerChainLightning GOG 0x437310 (choice): the best first target among the enemy's stacks it works on.
std::optional<bool> ConsiderChainLightning(Battle& b, const AiSpellcaster& a, SpellChoice& choice,
                                           const CombatContext& c);
// considerMassDamage(choice): the enemy's damage against ours (castNow).
std::optional<bool> ConsiderMassDamage(const Battle& b, const AiSpellcaster& a, SpellChoice& choice,
                                       const CombatContext& c);

// getEnchantmentFunction GOG 0x43b690 (caster.spell) called on (target, caster): the enchantment's value on the stack
// (caster: spell, mastery, power, duration, checkResistance). Age, Air Shield, Anti-Magic, Magic Mirror, Berserk,
// Bless, Blind and Paralyze, Bloodlust, Clone, Counterstrike, Cure, Curse, Dispel, Disrupting Ray, the damage spells
// (getDamageSpellValue), Disease, Forgetfulness, Fortune, Fire Shield, Frenzy, Hypnotize, Mirth, Misfortune, Slow,
// Poison, Prayer, Precision, the four protections, Shield, Slayer, Sorrow, Haste, Stone Skin, Weakness; any other spell
// 0. Berserk and Hypnotize seed the combat search (the squares' valid moves); Dispel, Cure and Anti-Magic value the
// cancellation on a copy of the stack. nullopt: not reproduced (Hypnotize cancelled on a copy that a unicorn's aura
// reaches: the original leaves the copy's address in the real stacks' lists).
std::optional<int32_t> AiEnchantValue(Battle& b, CombatSearch& s, const AiSpellcaster& a, StackRef target,
                                      const SpellChoice& caster, const PathConstants& k, const CombatContext& c);
// getProtectionValue(ourArmy, school, level, duration, amount) GOG 0x4396e0: the worst damage spell of the schools
// (flags 0x200 and 1, up to the level) the enemy hero can cast on the stack now, less the amount's percent, as a
// loss value times the duration.
std::optional<int32_t> AiProtectionValue(Battle& b, CombatSearch& s, const AiSpellcaster& a, StackRef ours,
                                         uint32_t school, int32_t level, int32_t duration, int32_t amount,
                                         const PathConstants& k, const CombatContext& c);
// considerSingleEnchantment(choice, group) GOG 0x43a670: the best stack of the group that can attack, takes the
// spell and does not have it (Magic Mirror cuts the value against the enemy, but Dispel's); castNow for the acting
// stack, our last action or a flag 0x4000 spell on our side, else shouldAttackNow; Haste always.
std::optional<bool> ConsiderSingleEnchantment(Battle& b, CombatSearch& s, const AiSpellcaster& a, SpellChoice& choice,
                                              int32_t group, const PathConstants& k, const CombatContext& c);
// considerEnchantment(choice, group) GOG 0x43a910: the single-target form, or the sum over the group (castNow).
std::optional<bool> ConsiderEnchantment(Battle& b, CombatSearch& s, const AiSpellcaster& a, SpellChoice& choice,
                                        int32_t group, const PathConstants& k, const CombatContext& c);
// army::getMagicMirrorChance GOG 0x4487f0: the spell's chance (+0x4e4) while it lasts; a faerie dragon at least the
// spell's basic effect.
int32_t MagicMirrorChance(const BattleStack& s, const CombatContext& c);

// considerTeleport(choice) GOG 0x43aa60: each of our walkers that has not acted and Teleport works on — the gain of
// chooseMeleeAction with teleport over without, when it moves and attacks elsewhere; then both sides' AI targets again
// when any was tried (the chooseMeleeAction calls leave their search and next action behind).
std::optional<bool> ConsiderTeleport(Battle& b, CombatSearch& s, const AiSpellcaster& a, SpellChoice& choice,
                                     const PathConstants& k, const CombatContext& c, Random& rng);
// considerResurrect(choice) GOG 0x43aca0: our stack the spell raises most of (by its unit value, doubled when we are
// ahead in the last round), on its own hex or second hex.
std::optional<bool> ConsiderResurrect(const Battle& b, const AiSpellcaster& a, SpellChoice& choice,
                                      const CombatContext& c);
// considerSacrifice(choice, healed, hex) GOG 0x43af50 and considerSacrifice(choice) 0x43b1e0: the victim whose
// sacrifice raises the most value of the healed stack, less its own.
std::optional<bool> ConsiderSacrificeFor(const Battle& b, const AiSpellcaster& a, SpellChoice& choice,
                                         StackRef healed, int32_t targetHex, const CombatContext& c);
std::optional<bool> ConsiderSacrifice(const Battle& b, const AiSpellcaster& a, SpellChoice& choice,
                                      const CombatContext& c);
// considerEarthquake(choice) GOG 0x43b8f0: the attacker in a siege with walls standing and an enemy in the castle —
// our stacks without a target (when no wall is down) and our shooters blocked by the walls.
std::optional<bool> ConsiderEarthquake(const Battle& b, const AiSpellcaster& a, SpellChoice& choice,
                                       const CombatContext& c);
// considerSpell(choice) GOG 0x43bb20: by the spell (summoning inlined); Dispel goes on to the generic part; the rest
// with target flags 0x70 as enchantments of our side (karma >= 0) and the enemy's (karma <= 0).
std::optional<bool> ConsiderSpell(Battle& b, CombatSearch& s, const AiSpellcaster& a, SpellChoice& choice,
                                  const PathConstants& k, const CombatContext& c, Random& rng);

// getOgreMageValue(target) GOG 0x43c330: Bloodlust at advanced (expert on its magic ground), power 6 — on the stack,
// or as a mass spell over our side; 0 when it already has it.
std::optional<int32_t> OgreMageValue(Battle& b, CombatSearch& s, const AiSpellcaster& a, StackRef target,
                                     const PathConstants& k, const CombatContext& c);
// getCaliphValue(target) GOG 0x43c4a0: the average value of the caliph's spells (flag 0x800) useful on the stack.
std::optional<int32_t> CaliphValue(Battle& b, CombatSearch& s, const AiSpellcaster& a, StackRef target,
                                   const PathConstants& k, const CombatContext& c);
// getFaerieDragonSpellValue(hex, power, spell) GOG 0x43c620: the bolts on the stack there, Chain Lightning from it, the
// area spells on the hex; 0 for any other spell.
std::optional<int32_t> FaerieDragonSpellValue(Battle& b, const AiSpellcaster& a, int32_t hex, int32_t power,
                                              int32_t spell, const CombatContext& c);
// type_AI_spellcaster::castSpell(retreating) GOG 0x43c800: every spell our hero can cast now (retreating: only flag
// 0x200, and killsOnly; cursed ground: level 1; a Recanter's Cloak on either hero: up to level 2; when the spells
// are not required only Resurrection and Animate Dead), valued by considerSpell, scaled by the mana left and a roll
// of 75..100; the best one is cast (next action 1) when it should be cast now or the side is retreating.
std::optional<bool> CastSpellChoice(Battle& b, CombatSearch& s, AiSpellcaster& a, bool retreating,
                                    const PathConstants& k, const CombatContext& c, Random& rng);

// isLastAction: no other stack of our side (not a siege weapon, gone, incapacitated or done) is left to act.
bool IsLastAction(const Battle& b, const AiSpellcaster& a);
// shouldAttackNow(enemy): killsOnly, our last action, the acting stack about to strike it in melee this round
// (not free-attacking), or it can strike one of ours and none of our other stacks moves before it.
std::optional<bool> ShouldAttackNow(const Battle& b, const AiSpellcaster& a, StackRef enemy, const CombatContext& c);
// spellsNotRequired: the win is likely and none of our stacks is expected to lose a creature.
bool SpellsNotRequired(const Battle& b, const AiSpellcaster& a);
// getDefenseBoostValue's last step: (sqrt(increase) - 1) * total * scale, in that order, truncated.
int32_t DefenseBoostGain(double scale, int32_t total, double increase);

}  // namespace h3::combat
