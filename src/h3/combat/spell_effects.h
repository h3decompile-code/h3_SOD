#pragma once
// Spell effects on battle stacks as the attack procedures apply and remove them, and the resistance checks of the
// creature abilities. Reference is ENG SoD 3.2 HD (RUS in parentheses); every function is ported from the
// instructions of both builds (identical code):
//  - army::cancelIndividualSpell 0x444230 (0x444ab0) with every special case, army::cancelSpellType 0x4441f0
//    (0x444a70);
//  - army::setSpellInfluence [H3API H3CombatCreature::ApplySpell] 0x444610 (0x444e90);
//  - H3Spell::SingleTarget 0x59e360 (0x59e4f0);
//  - hero::getMagicResistanceFactor [H3API GetResistancePower] 0x4e4950 (0x4e4630), getSpellWorkChance 0x44a1a0
//    (0x44aa30), combatManager::spellCastWorkChance 0x5a83a0 (0x5a84e0), combatManager::spellCastWorks [H3API
//    ShouldCastSpellAfterHit] 0x5a8950 (0x5a8a90);
//  - combatManager::castSpell [H3API CastSpell] 0x5a0140 (0x5a0280) as creatures cast (cast type 1, no second hex)
//    for the spells the attack abilities apply: CastCreatureSpell.
// UI-only parts not ported: the spell messages, sounds and animations (combatManager::showSpellMessage,
// PlayMagicAnimation, the stone gaze fade), all skipped in a hidden battle.
#include <cstdint>
#include <optional>

#include "h3/combat/battle.h"
#include "h3/core/random.h"

namespace h3::combat {

// Spells the attack abilities cast (beyond battle_stack.h's list).
enum AbilitySpell : int32_t {
    kSpellLightningBolt = Raw(SpellId::LightningBolt),
    kSpellAntiMagic = Raw(SpellId::AntiMagic),
    kSpellDispel = Raw(SpellId::Dispel),
    kSpellResurrection = Raw(SpellId::Resurrection),
    kSpellAnimateDead = Raw(SpellId::AnimateDead),
    kSpellSacrifice = Raw(SpellId::Sacrifice),
    kSpellClone = Raw(SpellId::Clone),
    kSpellCurseAbility = Raw(SpellId::Curse),
    kSpellWeakness = Raw(SpellId::Weakness),
    kSpellHaste = Raw(SpellId::Haste),
    kSpellSlow = Raw(SpellId::Slow),
    kSpellBinding = Raw(SpellId::Bind),
    kSpellDisease = Raw(SpellId::Disease),
    kSpellPoison = Raw(SpellId::Poison),
    kSpellAging = Raw(SpellId::Aging),
    kSpellDispelBeneficial = Raw(SpellId::DragonflyDispel),
    kSpellAcid = Raw(SpellId::AcidBreath),
};

// SpellInfo::flags (H3Spell +0x0c, H3API's bit names) the battle code tests.
enum SpellTrait : uint32_t {
    kSpellTraitTimeScale = 0x4,                // lasts rounds: the hero's duration bonus is added to the power
    kSpellTraitCreatureAbility = 0x8,          // a creature's ability: anti-magic does not cancel or block it
    kSpellTraitSingleTarget = 0x10,            // aimed at one stack at any mastery
    kSpellTraitSingleBelowAdvanced = 0x20,     // one stack below advanced, mass from advanced
    kSpellTraitSingleBelowExpert = 0x40,       // one stack below expert, mass at expert
    kSpellTraitRemoveObstacle = 0x100,         // aimed at an obstacle
    kSpellTraitMind = 0x400,                   // a mind spell
    kSpellTraitNotSiegeWeapons = 0x1000,       // does not work on siege weapons
    kSpellTraitMassDamage = 0x20000,           // Death Ripple, Destroy Undead, Armageddon (H3API: AI mass damage)
};

// army::cancelSpellType's kinds.
enum CancelSpellKind : int32_t {
    kCancelBerserk = 1,    // Berserk
    kCancelDisabling = 2,  // Blind, Stone gaze, Paralyze
};

// Creature flags the spell rules test (beyond battle_stack.h's list).
enum SpellCreatureFlag : uint32_t {
    kUndead = 1u << 18,
    kSummoned = 1u << 22,
    kSacrificed = 1u << 28,
};

// The constants these functions use (build-independent .rdata; a diff test checks them against the image).
constexpr double kPercent = 100.0;            // 0x63a698 (0x639678)
constexpr float kHealthRound = 0.95f;         // 0x63b8c8 (0x63a8a8): added before the hit point ftol
constexpr float kAgingFactor = 0.5f;          // 0x63b8cc (0x63a8ac)
constexpr float kPoisonStep = 0.1f;           // 0x63b8d0 (0x63a8b0)
constexpr double kPoisonFloor = 0.5;          // 0x63ac70 (0x639c50)
constexpr double kHasteAnimation = 0.65;      // 0x63b8e0 (0x63a8c0)
constexpr double kSlowAnimation = 1.5;        // 0x63b8d8 (0x63a8b8)
constexpr float kChanceScale = 100.0f;        // 0x63ac68 (0x639c48)
constexpr float kAuraFactor = 0.8f;           // 0x63b8ac (0x63a88c): unicorn aura (also kAncientBehemothFactor)
constexpr float kDwarfResistance = 0.8f;      // immediate 0x3f4ccccd (dwarves 0x10, crystal dragons 0x85)
constexpr float kBattleDwarfResistance = 0.6f;  // immediate 0x3f19999a (battle dwarves 0x11)

// One step of poison (setSpellInfluence 0x47, army::resetRound): the hit point factor drops by 0.1 down to 0.5 (an
// unordered compare takes 0.5), the hit points are recomputed and the top creature's lost health capped.
void PoisonStep(BattleStack& s);
// army::adjustHitpoints: the hit points from the base and the factor (and aging), the lost health capped.
void AdjustHitPoints(BattleStack& s);

// army +0x158 (inside the creature animation record): the walk animation time haste/slow change.
int32_t WalkTime(const BattleStack& s);
void SetWalkTime(BattleStack& s, int32_t v);

// army::cancelIndividualSpell(spell): nothing for a duration below 1 or spell 47; otherwise one active spell less,
// the duration cleared, the spell's own undo (weakness, stone skin, prayer, haste, slow, hypnotize: the aura links
// rebuilt, binding: the binders' lists, disease, aging: the hit points recomputed) and the first occurrence leaves
// the spell queue. false (not reproduced): spell outside 0..80, a link the model cannot follow.
bool CancelIndividualSpell(Battle& b, StackRef self, int32_t spell);
// army::cancelSpellType(kind): 1 berserk, 2 blind, stone gaze and paralyze.
bool CancelSpellType(Battle& b, StackRef self, int32_t kind);

// army::setSpellInfluence [ApplySpell](spell, power, level, hero): an active spell keeps the longer duration and the
// higher level; a new one gets the duration (255 for spells 47, 59, 72; frenzy 1 on the acting stack, else 2), the
// level and the effect pH3Spell[spell].effect[level] (+ the hero's specialty for bloodlust, precision, weakness,
// stone skin, prayer, fortune and haste) and joins the spell queue. false (not reproduced): spell outside 0..80, level
// outside 0..3, a HeroSpellBonus refusal, a link the model cannot follow.
bool ApplySpell(Battle& b, StackRef self, int32_t spell, int32_t power, int32_t level, const game::HeroState* hero,
                const CombatContext& c);

// H3Spell::SingleTarget(spell, level): flag 0x10, or 0x40 below expert, or 0x20 below advanced.
bool SingleTarget(const game::SpellInfo& spell, int32_t level);

// hero::getMagicResistanceFactor: 1 - min(Resistance factor (with the skill specialty) + the Garniture 0.05, the
// Surcoat 0.1, the Boots of Polarity 0.15, 1) as the x87 value.
double ResistanceFactor(const game::HeroState& h, const CombatContext& c);

// getSpellWorkChance(spell, creature, casterHero, ownerHero): the chance (0..1, a float) that the spell works on the
// creature: immunities by spell, artifact protections, the dwarves' and the owner's resistance; beneficial spells 1.
float SpellWorkChance(int32_t spell, int32_t creature, const game::HeroState* caster, const game::HeroState* owner,
                      const CombatContext& c);
// getSpellWorkChance for any creature type: the original reads akCreatureTypeTraits[type] (its flags +0x10 and its
// damage +0x60) unchecked, so a type past the table (a hacked map's stack) reads the exe's data there
// (game::CreatureRowAt: the window after the table, the constant sections). nullopt: unknown memory (refused).
std::optional<float> SpellWorkChanceOf(int32_t spell, int32_t creature, const game::HeroState* caster,
                                       const game::HeroState* owner, const CombatContext& c);

// combatManager::spellCastWorkChance(spell, side, target, p5, p6, p7): the cursed ground and the Orb of Inhibition, the
// target's anti-magic, a target that left the field (not for the resurrection spells) or died, the unicorn aura
// (x 0.8) and SpellWorkChance; Dispel (by the side's hero's expertise: an enemy below advanced fails, below expert
// it needs a spell on the target), Dispel beneficial (78: 1 when the target has a beneficial spell), Hypnotize (the
// hit points against power * factor + effect + the hero's bonus), Clone (not a clone or cloned, level + 1 within the
// effect), Resurrection and Animate Dead (not at the starting count, one creature's hit points within power * factor
// + effect + bonus, or the acting stack's count * 50, archangels * 100 for creatureSpell 1), Sacrifice (alive, not
// summoned; first target: not at the starting count, else not undead and not empty; the second target on the
// caster's controlling side). The x87 value. p5 (redirected) false: a harmful spell fails on the caster's own side
// (but Berserk), a beneficial one on the other; p6: the first target. nullopt: a rule needs the side's hero and there
// is none (a null read), a HeroSpellBonus refusal.
std::optional<double> CastWorkChance(const Battle& b, int32_t spell, int32_t side, StackRef target, bool p5, bool p6,
                                     const CombatContext& c, int32_t creatureSpell = 0);
// combatManager::validSpellTargetArmy GOG 0x5a3c80 (spell, side, target, first, creatureSpell): spellCastWorkChance
// (not redirected) above zero. nullopt: CastWorkChance's refusals.
std::optional<bool> ValidSpellTarget(const Battle& b, int32_t spell, int32_t side, StackRef target, bool first,
                                     const CombatContext& c, int32_t creatureSpell);
// combatManager::spellCastWorks [ShouldCastSpellAfterHit](spell, side, target, true, 1): Range(1, 100) <=
// ftol(chance * 100), the chance with redirected and creatureSpell 1 (the after-hit callers pass 1, 1).
std::optional<bool> SpellCastWorks(const Battle& b, int32_t spell, int32_t side, StackRef target,
                                   const CombatContext& c, Random& rng);

// combatManager::castSpell(spell, hex, 1, -1, level, power) for the spells creatures cast after a hit: CastSpell with a
// creature caster (magic plains raise the level to 3; no single target at that level: the mass path,
// setMassSpellInfluence and showMassSpell). false: not reproduced (see CastSpell).
bool CastCreatureSpell(Battle& b, int32_t spell, int32_t hex, int32_t level, int32_t power, const CombatContext& c,
                       Random& rng);

}  // namespace h3::combat
