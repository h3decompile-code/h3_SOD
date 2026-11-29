#pragma once
// The stack whose turn begins, in a hidden (quick combat) battle. Reference is the original English GOG exe (ENG HD
// and RUS addresses in parentheses); ported from homm3-decomp's source, confirmed by Diff_CombatAttack_SetNextArmy:
//  - combatManager::setNextArmy GOG 0x465330 (ENG 0x464f10, RUS 0x4654c0) with getControl and doSpellAI (ai_retreat);
//    the whole call is confirmed by Diff_CombatAi_Retreat;
//  - army::chooseFaerieDragonSpell 0x447510, army::castEnchanterSpell 0x447fe0 and its target test
//    (isCreatureSpellUsefulOnTarget, enchanterSpellHasTarget);
//  - combatManager::nextArmy GOG 0x465080 (ENG 0x464c60, RUS 0x465210), confirmed by Diff_CombatAi_Retreat.
#include <array>
#include <cstdint>
#include <optional>

#include "h3/combat/ai_retreat.h"
#include "h3/combat/battle.h"
#include "h3/combat/combat_path.h"
#include "h3/core/random.h"
#include "h3/game/hero_state.h"

namespace h3::combat {

// isCreatureSpellUsefulOnTarget GOG 0x447a80 (spell, target): not already on it, validSpellTargetArmy with the current side
// (creatureSpell 1), and the spell's own test: the protections, Anti-Magic and Magic Mirror only against an enemy hero
// with a spellbook, Cure on lost health, Prayer on a stack not done, Slayer against dragons (king 1), Shield and Fire
// Shield against melee stacks, Air Shield against shooters, Precision for a shooter, Bloodlust for a non-shooter.
std::optional<bool> CreatureSpellUseful(const Battle& b, int32_t spell, StackRef target, const CombatContext& c);

// isValidCaliphSpell GOG 0x447eb0 (spell, target): a spell with the Caliph's flag (0x800) useful on the target.
std::optional<bool> ValidCaliphSpell(const Battle& b, int32_t spell, StackRef target, const CombatContext& c);

// army::chooseFaerieDragonSpell: with spell charges, rand() % 100 over Ice Bolt 22, Lightning Bolt 22, Fireball 21,
// Magic Arrow 10, Frost Ring 10, Chain Lightning 5, Meteor Shower 5, Inferno 5 (army +0x4e0).
void ChooseFaerieDragonSpell(BattleStack& s, Random& rng);

// army::castEnchanterSpell: the current side can cast creature spells; Haste 15, Air Shield 10, Slow 10, Stone Skin 15,
// Bloodlust 5, Bless 15, Cure 10, Weakness 4 weigh in when the side they aim at (the enemy for a harmful one) has a
// stack — only its first stack is tested (the original never advances its pointer) — on which the spell is useful;
// rand() % total picks one, cast as a creature mass spell (expert, power 3). false: none.
std::optional<bool> CastEnchanterSpell(Battle& b, std::array<game::HeroState*, kSides> heroes, const CombatContext& c,
                                       Random& rng);

// combatManager::setNextArmy(side, index) up to getControl's doSpellAI: the acting stack (+0x132b8), the current side
// its controlling side; outside tactics: the side's pending artifact casts (Angelic Alliance: Prayer, expert, power 10;
// Armor of the Damned: Slow, Curse, Weakness, Misfortune, expert, power 50 — each when some hex is a valid target), a
// Wraith draining 2 mana from the enemy hero (not in the waiting phase), a Faerie Dragon choosing its spell, Enchanters
// casting every third round; the selector cleared; getControl: last cell -1, last command -99, the net control, next
// action 0. nullopt: not reproduced (a refused cast, an index outside the arrays).
std::optional<bool> BeginStackTurn(Battle& b, int32_t side, int32_t index, std::array<game::HeroState*, kSides> heroes,
                                   const CombatContext& c, Random& rng);

// combatManager::setNextArmy(side, index): BeginStackTurn, then getControl's doSpellAI (the AI's spell turn, with the
// search, the retreat inputs and the path constants it needs). Returns whether the AI cast a spell; nullopt: not
// reproduced.
std::optional<bool> SetNextArmy(Battle& b, int32_t side, int32_t index, std::array<game::HeroState*, kSides> heroes,
                                CombatSearch& s, const RetreatWorld& w, const PathConstants& k, const CombatContext& c,
                                Random& rng);

// What NextArmy went through (for the tests' coverage counters).
struct NextArmyTrace {
    int incapacitated = 0, badMorale = 0, fear = 0, secondPhase = 0;
    bool aiCast = false;
};

// combatManager::nextArmy(checkBadMorale) GOG 0x465080 (ENG 0x464c60, RUS 0x465210): after a catapult of the attacker
// the current stack becomes the defender's slot 0 (for actsBefore's side test); then, in the normal phase and then the
// wait phase, the stack that acts first (actsBefore) among those not done (bit 26), gone (21) or waiting (25), not an
// incapacitated stack already started this round (+0x4f0), not an ammo cart; in tactics only stacks with speed of the
// placing side (+0x13d70 > 0 the attacker, < 0 the defender), no siege weapons. Outside the wait phase it gets newTurn;
// an incapacitated stack is skipped; with checkBadMorale (not in tactics or the wait phase) bad morale or azure dragon
// fear makes it lose the turn; otherwise setNextArmy(+0xf4, +0xf8) and true. When no stack is left in the normal phase
// the wait phase begins (+0x13de4 = 1, the waiting bits cleared, no more morale checks); false when none is left at
// all. nullopt: not reproduced (a visible battle, bad counts, an incapacitated stack picked again in the wait phase,
// where the original loops forever).
std::optional<bool> NextArmy(Battle& b, bool checkBadMorale, std::array<game::HeroState*, kSides> heroes,
                             CombatSearch& s, const RetreatWorld& w, const PathConstants& k, const CombatContext& c,
                             Random& rng, NextArmyTrace* trace = nullptr);

}  // namespace h3::combat
