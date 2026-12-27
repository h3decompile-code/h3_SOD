#pragma once
// The damage of a creature attack (melee or ranged) and of its preview. Reference is ENG SoD 3.2 HD (RUS in
// parentheses); every function is ported from the instructions of both builds (identical code). The chain the game
// runs for one strike (army::doAttack 0x441330, army::rangeAttack 0x43f620, doMultiHeadAttack 0x440030):
//   RollLuck (inline in doAttack/rangeAttack) -> BaseDamage(false) -> AdjustDamage(target, base, shooting, false,
//   hexesTraveled, &fireShield) -> ApplyPhysicalDamage(target, damage) -> isLucky = 0.
// AdjustDamage = base + AttackerDamageBonuses (AttackerBonus: jousting, luck, attack over defense, elemental and hate
// bonuses, Offense/Archery; then the Dread Knight and ballista double damage), times AttackerDamageReduction (defense
// over attack, Psychic Elemental/Magic Elemental, wall and range penalties, the melee penalty of shooters, blind and
// paralyzed retaliation), times the defender's Shield/Air Shield, petrification and Armorer; at least 1.
//  - army::computeBaseDamage 0x442e80 (0x443700), army::computeAttackerBonus 0x443040 (0x4438c0),
//    army::computeAttackerDamageBonuses 0x443560 (0x443de0), army::computeAttackerDamageReduction 0x4438b0
//    (0x444130), army::computeDefenderDamageReduction 0x443ab0 (0x444330), army::getEstimatedDamage 0x443b50
//    (0x4443d0), army::adjustDamage 0x443c60 (0x4444e0), army::damage [H3API ApplyPhysicalDamage] 0x443db0 (0x444630),
//    army::getAverageDamage 0x442410 (0x442c90) and 0x4424a0 (0x442d20), getEstimatedDamage (the hint) 0x492f50
//    (0x4931a0);
//  - army::getAdjustedAttack 0x442130 (0x4429b0), getAttackModifier 0x442270 (0x442af0), getAdjustedDefense 0x4422b0
//    (0x442b30), getDefenseModifier 0x442380 (0x442c00), getFireShieldStrength 0x442e50 (0x4436d0),
//    cancelIndividualSpell 0x444230 (0x444ab0, the common path only);
//  - hero::getArcheryFactor 0x4e43d0 (0x4e40b0), getOffenseFactor 0x4e4520 (0x4e4200), getDefenseFactor [H3API
//    GetArmorerPower] 0x4e4580 (0x4e4260), getHeroSpellBonus 0x4e6260 (0x4e5f40), modifySpellDamage [H3API
//    GetSorceryEffect] 0x4e59d0 (0x4e56b0); modifySpellDamage(dmg, spell, creature) 0x44b180 (0x44ba10);
//  - combatManager::isInMoat 0x4699a0 (0x469f50), shotIsThroughWall 0x4670f0 (0x4676a0), shotIsNotOptimal 0x4671e0
//    (0x467790), inLineOfSight 0x467420 (0x4679d0), computeFireShieldDamage 0x4225c0 (0x4224f0), modifySpellDamage
//    [H3API CalculateSpellDamageOnTarget] 0x5a7bf0 (0x5a7d30), modifySpellDamageForSpells [H3API
//    GetProtectiveSpellEffect] 0x5a7ec0 (0x5a8000).
// The hints the original shows when the battle is not hidden (hate, death blow, luck) are reported as events; the
// sounds and animations are the caller's.
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "h3/combat/battle_stack.h"
#include "h3/core/random.h"

namespace h3::combat {

// Hints the original shows on the combat dialog when the battle is not hidden.
struct DamageEvents {
    bool hateHint = false;       // genrltxt 0x5c4/0x5c8 / 4: "%s hate %s"
    bool deathBlowHint = false;  // genrltxt 0x5b8/0x5bc / 4 (Dread Knight, with a sound and animation 0x49; ballista)
};

// The hero factors (the x87 value each returns: a float, the Armorer one as the double 1 - f).
// hero::getArcheryFactor GOG 0x4e4160.
float ArcheryFactor(const game::HeroState& h, const CombatContext& c);
// hero::getOffenseFactor GOG 0x4e42b0.
float OffenseFactor(const game::HeroState& h, const CombatContext& c);
// hero::getDefenseFactor GOG 0x4e4310 (the Armorer factor).
double ArmorerFactor(const game::HeroState& h, const CombatContext& c);
// hero::getHeroSpellBonus GOG 0x4e5ff0 (spell, creatureLevel, base): 0 unless the hero's specialty is this spell;
// nullopt (not reproduced): a creature level outside 0..6 for the table spells, or -1 for the formula (division by
// zero).
std::optional<int32_t> HeroSpellBonus(const game::HeroState& h, int32_t spell, int32_t creatureLevel, int32_t base,
                                      const CombatContext& c);

// combatManager::isInMoat GOG 0x469dc0 (hex, nullptr).
bool InMoat(int32_t hex, const BattleField& f, const CombatConstants& k);
// combatManager::inLineOfSight(from, to): outside a siege always; otherwise a walk of 17 * n steps of 1/17 hex in
// floats that must not cross a standing wall hex (or hex 96 with siegeKind 3). Hexes 0..186.
bool InLineOfSight(int32_t from, int32_t to, const BattleField& f, const CombatConstants& k);
// combatManager::shotIsThroughWall GOG 0x467510 (shooter, from, to): the shooter outside (from left of the wall), the
// target inside, no Golden Bow (91) / Bow of the Sharpshooter (137), not a mage/enchanter/sharpshooter/arrow tower, and
// no line of sight. Hexes 0..186.
bool ShotThroughWall(const BattleStack& shooter, int32_t from, int32_t to, const CombatContext& c);
// combatManager::shotIsNotOptimal GOG 0x467600 (shooter, target): the hex distance (to both hexes of a double-wide
// target) above 10, unless the artifacts above or a sharpshooter/arrow tower.
bool ShotNotOptimal(const BattleStack& shooter, const BattleStack& target, const CombatContext& c);

// army::getAdjustedAttack GOG 0x442410 (enemy, shooting): attack + bloodlust (melee) / precision (shooting), + 8 and
// the slayer specialty against a king it can slay, frenzy (defense * multiplier + attack). nullopt: HeroSpellBonus
// refused.
std::optional<int32_t> AdjustedAttack(const BattleStack& s, const BattleStack* enemy, bool shooting,
                                      const CombatContext& c);
// army::getAdjustedDefense GOG 0x442590 (attacker, defending): 0 when defending in frenzy; behemoths reduce it (40% /
// 80%); -3 in the moat.
int32_t AdjustedDefense(const BattleStack& s, const BattleStack* attacker, bool defending, const CombatContext& c);
// army::getAttackModifier GOG 0x442550 (enemy, shooting).
std::optional<int32_t> AttackModifier(const BattleStack& s, const BattleStack* enemy, bool shooting,
                                      const CombatContext& c);  // - the creature's table attack
// army::getDefenseModifier GOG 0x442660.
std::optional<int32_t> DefenseModifier(const BattleStack& s, const CombatContext& c);  // AdjustedDefense(null, true) - table defense

// army::computeBaseDamage GOG 0x443160 (average): bless (max + bonus), curse (max(min - malus, 1)) or a roll of
// min..max per creature (at most 10 rolls, scaled for bigger stacks); average: (min + max) * n / 2. Forgetfulness
// halves the shooters' count; the ballista multiplies by the hero's attack + 1. nullopt: a ballista without a hero
// (null read).
std::optional<int32_t> BaseDamage(const BattleStack& s, bool average, const CombatContext& c, Random& rng);

// army::computeAttackerBonus GOG 0x443320 (base, shooting, target, showHint, hexes): the bonus damage before
// reductions.
std::optional<int32_t> AttackerBonus(const BattleStack& s, int32_t base, bool shooting, const BattleStack* target,
                                     bool showHint, int32_t hexes, const CombatContext& c, DamageEvents* ev = nullptr);
// army::computeAttackerDamageBonuses GOG 0x443840 (base, shooting, target, simulate, hexes): AttackerBonus (hint unless
// simulating) plus, when not simulating, the Dread Knight's 20% and the ballista's Artillery chance of +base (RNG).
// nullopt: as above, or a ballista without a hero.
std::optional<int32_t> AttackerDamageBonuses(const BattleStack& s, int32_t base, bool shooting, const BattleStack& target,
                                             bool simulate, int32_t hexes, const CombatContext& c, Random& rng,
                                             DamageEvents* ev = nullptr);
// army::computeAttackerDamageReduction GOG 0x443b90 (target, shooting) (a double).
std::optional<double> AttackerDamageReduction(const BattleStack& s, const BattleStack& target, bool shooting,
                                              const CombatContext& c);
// army::computeDefenderDamageReduction GOG 0x443d90 (shooting) (a double).
double DefenderDamageReduction(const BattleStack& s, bool shooting, const CombatContext& c);
// army::getEstimatedDamage GOG 0x443e30 (target, base, shooting, hexes) (no RNG, no hints).
std::optional<int32_t> EstimatedDamage(const BattleStack& s, const BattleStack* target, int32_t base, bool shooting,
                                       int32_t hexes, const CombatContext& c);

// combatManager::computeFireShieldDamage GOG 0x422440 (damage, attacker, defender, defenderHealth): fire shield (spell
// 29) or an Efreet Sultan (53) returns min(damage, health) * strength as fire damage through SpellDamageOnTarget.
std::optional<int32_t> FireShieldDamage(int32_t damage, const BattleStack& attacker, const BattleStack& defender,
                                        int32_t defenderHealth, const CombatContext& c);
// combatManager::modifySpellDamage GOG 0x5a78e0 (damage, spell, casterHero, _, target, false): Sorcery and the orbs,
// the creature's spell vulnerabilities and resistances, protection from the spell's school.
std::optional<int32_t> SpellDamageOnTarget(int32_t damage, int32_t spell, const game::HeroState* caster,
                                           const BattleStack* target, const CombatContext& c);
std::optional<int32_t> SorceryDamage(const game::HeroState& h, int32_t spell, int32_t damage, const BattleStack* target,
                                     const CombatContext& c);  // hero::modifySpellDamage GOG 0x4e5760
int32_t CreatureSpellDamage(int32_t damage, int32_t spell, int32_t creature);  // modifySpellDamage 0x44b180
int32_t ProtectionDamage(int32_t damage, int32_t spell, const BattleStack* target, const CombatContext& c);

// army::adjustDamage(target, base, shooting, simulate, hexes, fireShield): the damage dealt (at least 1; 0 without a
// target). fireShield: set when given (0 without a target).
std::optional<int32_t> AdjustDamage(const BattleStack& s, const BattleStack* target, int32_t base, bool shooting,
                                    bool simulate, int32_t hexes, int32_t* fireShield, const CombatContext& c,
                                    Random& rng, DamageEvents* ev = nullptr);

// army::getAverageDamage GOG 0x4426f0 (): the average damage of one creature as the x87 double.
double AverageDamage(const BattleStack& s);
// army::getAverageDamage GOG 0x442780 (target, shooting, count, capToHealth, hexes): AdjustDamage of count * the
// average (simulated), at least 1, doubled for double shooters when shooting, capped at the target's health.
std::optional<int32_t> AverageDamageAgainst(const BattleStack& s, const BattleStack& target, bool shooting,
                                            int32_t count, bool capToHealth, int32_t hexes, const CombatContext& c);
// getEstimatedDamage 0x492f50 (the damage range of the attack hint): {low, high} of the simulated AdjustDamage of the
// stack's min and max damage (bless/curse: BaseDamage(true) for both; the ballista times the hero's attack + 1).
std::optional<std::pair<int32_t, int32_t>> DamagePreview(const BattleStack& s, const BattleStack* target, bool shooting,
                                                        int32_t hexes, const CombatContext& c);
// The hint text getEstimatedDamage returns: formatRounded 0x4931d0 (0x493420) of each end relative to high ("%d" below
// 1000, "%d.%dk" / "%dk" in hundreds below 10000, "%dk" above), "low-high" if they differ.
std::string DamagePreviewText(int32_t low, int32_t high);

// army::damage GOG 0x444090 (amount) [H3API ApplyPhysicalDamage]: kills (amount + healthLost) / hit points (all for a
// clone, at most the count), the rest is the new healthLost; cancels blind, stone gaze and paralyze. Returns the number
// killed. nullopt (not reproduced): hit points 0 (division by zero), INT_MIN / -1.
std::optional<int32_t> ApplyPhysicalDamage(BattleStack& s, int32_t amount);
// Not the original's: told of each amount before it is taken (tests/replay compares them with the original's); null: nobody listens.
using DamageObserver = void (*)(const BattleStack& s, int32_t amount);
extern DamageObserver g_damageObserver;
// army::cancelIndividualSpell(spell), the common path: nothing for a duration below 1 or spell 47; otherwise the count
// of active spells is decremented, the duration cleared and the first occurrence leaves the spell queue. false (not
// ported, nothing changed): the spells with their own undo code (45, 46, 48, 53, 54, 60, 72, 73, 75).
bool CancelSpell(BattleStack& s, int32_t spell);

// The luck roll inline in army::doAttack 0x441330 and army::rangeAttack 0x43f620: isLucky = 0, then with a hero on the
// controlling side and luck above 0: Range(1, 24) <= min(luck, 3) sets isLucky (the hint, sound and animation when not
// hidden: luckHint).
void RollLuck(BattleStack& s, const BattleField& f, Random& rng, bool* luckHint = nullptr);

}  // namespace h3::combat
