// type_AI_spellcaster's choice of a spell's target (considerTeleport .. considerSpell), in a hidden (quick combat)
// battle. Ported from homm3-decomp's source (src/ai_tactical.cpp), confirmed by Diff_CombatAi_ConsiderSpell; the
// ENG and RUS addresses are in re/notes/combat.md.
#include <algorithm>
#include "h3/core/refusal.h"
#include <cmath>

#include "h3/combat/ai_melee.h"
#include "h3/combat/ai_spell_value.h"
#include "h3/combat/ai_spellcaster.h"
#include "h3/combat/ai_targets.h"
#include "h3/combat/cast_spell.h"
#include "h3/adv/hero_magic.h"
#include "h3/combat/damage.h"
#include "h3/combat/next_army.h"
#include "h3/combat/siege.h"
#include "h3/combat/spell_effects.h"
#include "h3/combat/turn.h"

namespace h3::combat {

namespace {

constexpr uint32_t kDoneFlag = kSkipsTurn;
constexpr int32_t kMoveAndAttack = Raw(BattleAction::WalkAttack);
enum : int32_t {
    kChainLightning = Raw(SpellId::ChainLightning), kFrostRing = Raw(SpellId::FrostRing),
    kFireball = Raw(SpellId::Fireball), kInferno = Raw(SpellId::Inferno), kMeteorShower = Raw(SpellId::MeteorShower),
    kDeathRipple = Raw(SpellId::DeathRipple), kDestroyUndead = Raw(SpellId::DestroyUndead),
    kArmageddon = Raw(SpellId::Armageddon), kDispel = Raw(SpellId::Dispel), kResurrection = Raw(SpellId::Resurrection),
    kAnimateDead = Raw(SpellId::AnimateDead), kSacrifice = Raw(SpellId::Sacrifice),
    kEarthquake = Raw(SpellId::Earthquake), kTeleport = Raw(SpellId::Teleport),
    kSummonFire = Raw(SpellId::FireElemental), kSummonEarth = Raw(SpellId::EarthElemental),
    kSummonWater = Raw(SpellId::WaterElemental), kSummonAir = Raw(SpellId::AirElemental),
};
constexpr int32_t kCreatureSpellPower = 6;      // a creature casts with power 6 (the ogre mage, the master genie)
constexpr int32_t kWallStrengthMax = 0x7fff;    // the lowest wall strength's starting value
constexpr int32_t kKillsOnlyCreatureValue = 1000;  // a summoned creature's value when only kills count
constexpr int32_t kCursedGroundMaxLevel = 1;    // cursed ground: only level 1 spells
constexpr int32_t kRecantersCloakMaxLevel = 2;  // Recanter's Cloak: spells above level 2 cannot be cast
constexpr int32_t kMinSpellValuePercent = 75;   // a spell's value is scaled by a random 75..100 percent

bool CannotAttack(const BattleStack& s) {
    return Incapacitated(s) || (s.info.flags & kStackGone) || IsCreature(s, CreatureId::FirstAidTent) ||
           IsCreature(s, CreatureId::AmmoCart);
}

bool IsCurrent(const Battle& b, StackRef r) { return r.side == b.currentMonSide && r.index == b.currentMonIndex; }

// type_enchant_data::getMasteryValue GOG 0x436930: effect[mastery], unchecked (MasteryEffect).
std::optional<int32_t> MasteryValue(const SpellChoice& choice, const CombatContext& c) {
    return MasteryEffect(c, choice.spell, choice.mastery);
}

std::optional<bool> Valid(const Battle& b, const AiSpellcaster& a, int32_t spell, StackRef t, bool first,
                          const CombatContext& c) {
    return ValidSpellTarget(b, spell, a.side, t, first, c, a.isCreatureSpell != 0);
}

// The stack's own resurrection target hex (its hex, or a double-wide stack's second one); -1: neither.
std::optional<int32_t> OwnTargetHex(const Battle& b, const AiSpellcaster& a, int32_t spell, StackRef r,
                                    const CombatContext& c) {
    int32_t hex = b.At(r).position;
    std::optional<StackRef> t = ResurrectionTarget(b, spell, a.side, hex, 0, c);
    if (!t) return H3_REFUSED;
    if (*t == r) return hex;
    if (!(b.At(r).info.flags & kDoubleWide)) return -1;
    hex = SecondHex(b.At(r));
    t = ResurrectionTarget(b, spell, a.side, hex, 0, c);
    if (!t) return H3_REFUSED;
    return *t == r ? hex : -1;
}

// spellIsExpertOnMagicTerrain(spell, terrain): magic plains (1) every spell, the elemental grounds (6 water, 7 fire,
// 8 earth, 9 air) their school.
bool ExpertOnMagicTerrain(const game::SpellInfo& sp, int32_t terrain) {
    switch (terrain) {
    case kSpecialMagicPlains: return true;
    case kSpecialLucidPools: return (sp.school & kSchoolWater) != 0;
    case kSpecialFieryFields: return (sp.school & kSchoolFire) != 0;
    case kSpecialRocklands: return (sp.school & kSchoolEarth) != 0;
    case kSpecialMagicClouds: return (sp.school & kSchoolAir) != 0;
    default: return false;
    }
}

SpellChoice CreatureChoice(int32_t spell, int32_t power, const Battle& b, const CombatContext& c) {
    SpellChoice choice;
    choice.spell = spell;
    choice.mastery = ExpertOnMagicTerrain((*c.spells)[size_t(spell)], b.field.specialTerrain)
                        ? Raw(SecondarySkillLevel::Expert)
                        : Raw(SecondarySkillLevel::Advanced);
    choice.power = power;
    choice.duration = power;
    return choice;
}

}  // namespace

std::optional<bool> ConsiderTeleport(Battle& b, CombatSearch& s, const AiSpellcaster& a, SpellChoice& choice,
                                     const PathConstants& k, const CombatContext& c, Random& rng) {
    bool moved = false;
    if (b.stackCount[size_t(a.side)] > kStacksPerSide) return H3_REFUSED;
    for (int32_t i = 0; i < b.stackCount[size_t(a.side)]; ++i) {
        const StackRef us{int8_t(a.side), int8_t(i)};
        const BattleStack& o = b.At(us);
        if (o.info.flags & (kStackGone | kDoneFlag)) continue;
        const std::optional<bool> valid = Valid(b, a, kTeleport, us, true, c);
        if (!valid) return H3_REFUSED;
        if (!*valid) continue;
        const std::optional<bool> shoots = CanShoot(b, us, StackRef{}, c);
        if (!shoots) return H3_REFUSED;
        if (*shoots) continue;
        moved = true;
        const std::optional<int32_t> before = ChooseMeleeAction(b, s, us, false, false, a.side, a.difficulty, k, c, rng);
        if (!before) return H3_REFUSED;
        const std::optional<int32_t> after = ChooseMeleeAction(b, s, us, true, false, a.side, a.difficulty, k, c, rng);
        if (!after) return H3_REFUSED;
        const int32_t gain = *after - *before;
        if (b.nextAction != kMoveAndAttack) continue;
        if (b.nextActionGridIndex == b.At(us).position) continue;
        if (gain <= choice.value) continue;
        choice.value = gain;
        choice.target = b.At(us).position;
        choice.secondTargetHex = b.nextActionExtra;
        choice.castNow = uint8_t(IsCurrent(b, us) || Incapacitated(b.At(us)) || IsLastAction(b, a));
    }
    if (moved)
        for (int32_t group = 0; group < kSides; ++group)
            if (!FindAiTargets(b, s, group, StackRef{}, false, a.estimate, a.difficulty, k, c)) return H3_REFUSED;
    return true;
}

std::optional<bool> ConsiderResurrect(const Battle& b, const AiSpellcaster& a, SpellChoice& choice,
                                      const CombatContext& c) {
    if (b.stackCount[size_t(a.side)] > kStacksPerSide) return H3_REFUSED;
    const game::SpellInfo& sp = (*c.spells)[size_t(choice.spell)];
    const AiParams& p = a.estimate;
    for (int32_t i = 0; i < b.stackCount[size_t(a.side)]; ++i) {
        const StackRef us{int8_t(a.side), int8_t(i)};
        const std::optional<bool> valid = Valid(b, a, choice.spell, us, true, c);
        if (!valid) return H3_REFUSED;
        if (!*valid) continue;
        const std::optional<int32_t> hex = OwnTargetHex(b, a, choice.spell, us, c);
        if (!hex) return H3_REFUSED;
        if (*hex < 0) continue;
        const BattleStack& o = b.At(us);
        if (o.info.hitPoints == 0) return H3_REFUSED;  // a division by zero
        const std::optional<int32_t> effect = MasteryValue(choice, c);
        if (!effect) return H3_REFUSED;
        int32_t healable = (sp.power * choice.power + *effect) / o.info.hitPoints;
        const int32_t dead = o.startCount - o.count;
        if (healable > dead && dead < o.startCount * 3 / 4 && !a.winLikely) continue;
        healable = std::min(healable, dead);
        if (healable < 1) continue;
        if (choice.spell == kResurrection && choice.mastery < Raw(SecondarySkillLevel::Advanced) && a.winLikely)
            continue;
        const std::optional<bool> shoots = CanShoot(b, us, StackRef{}, c);
        if (!shoots) return H3_REFUSED;
        const std::optional<double> unit = UnitCombatValue(b, us, p.lowestAttack, p.lowestDefense, *shoots, c);
        if (!unit) return H3_REFUSED;
        int32_t value = Ftol(*unit * healable);
        if (p.awakeFriendlyValue > p.awakeEnemyValue && p.roundsLeft <= 1) value += value;
        if (value <= choice.value) continue;
        choice.value = value;
        choice.target = *hex;
        choice.castNow = uint8_t(IsCurrent(b, us) || a.winLikely || IsLastAction(b, a));
    }
    return true;
}

std::optional<bool> ConsiderSacrificeFor(const Battle& b, const AiSpellcaster& a, SpellChoice& choice,
                                         StackRef healed, int32_t targetHex, const CombatContext& c) {
    // not called here: combatManager::findResurrectionTarget GOG 0x5a3cc0 - by design: the healed stack's hex
    // comes from ConsiderSacrifice (the 0x43b1e0 loop), which calls it through OwnTargetHex / ResurrectionTarget.
    // not called here: combatManager::findAnimateDeadTarget GOG 0x5a3f50 - the same: findResurrectionTarget's Animate
    // Dead arm (ResurrectionTarget's), through OwnTargetHex.
    // Inlined here: army::getSecondGridIndex GOG 0x4466a0 (by the split: targetHex, ConsiderSacrifice's OwnTargetHex ->
    // SecondHex)
    if (b.stackCount[size_t(a.side)] > kStacksPerSide) return H3_REFUSED;
    const AiParams& p = a.estimate;
    const BattleStack& h = b.At(healed);
    for (int32_t i = 0; i < b.stackCount[size_t(a.side)]; ++i) {
        const StackRef v{int8_t(a.side), int8_t(i)};
        const BattleStack& victim = b.At(v);
        if (victim.info.flags & kStackGone) continue;
        if (v == healed) continue;
        const std::optional<bool> valid = Valid(b, a, choice.spell, v, false, c);
        if (!valid) return H3_REFUSED;
        if (!*valid) continue;
        const std::optional<CreatureStats> row = CreatureStatsAt(c, victim.type);  // the exe's row past the table (UI round 22)
        if (!row || h.info.hitPoints == 0) return H3_REFUSED;
        const std::optional<int32_t> effect = MasteryValue(choice, c);
        if (!effect) return H3_REFUSED;
        const int32_t resurrected =
            (*effect + row->hitPoints + choice.power) * victim.count / h.info.hitPoints;
        const int32_t missing = h.startCount - h.count;
        if (resurrected > missing && missing < h.startCount * 3 / 4 && !a.winLikely) continue;
        const int32_t healedCount = std::min(resurrected, missing);
        if (healedCount < 1) continue;
        const std::optional<bool> shoots = CanShoot(b, v, StackRef{}, c);
        if (!shoots) return H3_REFUSED;
        const std::optional<double> unit = UnitCombatValue(b, healed, p.lowestAttack, p.lowestDefense, *shoots, c);
        const std::optional<int32_t> lost = StackCombatValue(b, v, p.lowestAttack, p.lowestDefense, c);
        if (!unit || !lost) return H3_REFUSED;
        int32_t value = Ftol(*unit * healedCount);
        value -= *lost;
        if (value <= 0) continue;
        if (p.awakeFriendlyValue > p.awakeEnemyValue && p.roundsLeft <= 1) value += value;
        if (value <= choice.value) continue;
        choice.value = value;
        choice.target = targetHex;
        choice.secondTargetHex = victim.position;
        choice.castNow = uint8_t(IsCurrent(b, healed) || a.winLikely || IsLastAction(b, a));
    }
    return true;
}

std::optional<bool> ConsiderSacrifice(const Battle& b, const AiSpellcaster& a, SpellChoice& choice,
                                      const CombatContext& c) {
    if (b.stackCount[size_t(a.side)] > kStacksPerSide) return H3_REFUSED;
    for (int32_t i = 0; i < b.stackCount[size_t(a.side)]; ++i) {
        const StackRef h{int8_t(a.side), int8_t(i)};
        const std::optional<bool> valid = Valid(b, a, choice.spell, h, true, c);
        if (!valid) return H3_REFUSED;
        if (!*valid) continue;
        const std::optional<int32_t> hex = OwnTargetHex(b, a, choice.spell, h, c);
        if (!hex) return H3_REFUSED;
        if (*hex < 0) continue;
        if (!ConsiderSacrificeFor(b, a, choice, h, *hex, c)) return H3_REFUSED;
    }
    return true;
}

std::optional<bool> ConsiderEarthquake(const Battle& b, const AiSpellcaster& a, SpellChoice& choice,
                                       const CombatContext& c) {
    if (a.side == 1) return true;
    if (a.winLikely) return true;
    if (b.field.siege == kSiegeNone) return true;
    int32_t lowest = kWallStrengthMax, total = 0;
    for (int32_t i = 0; i < kWallTargetCount; ++i) {
        const int32_t strength = b.wallLevel[size_t(kWallTargets[size_t(i)].wall)];
        total += strength;
        lowest = std::min(lowest, strength);
    }
    if (total == 0) return true;
    const int32_t enemyCount = b.stackCount[size_t(a.enemySide)];
    if (enemyCount > kStacksPerSide || b.stackCount[size_t(a.side)] > kStacksPerSide) return H3_REFUSED;
    int32_t count = enemyCount;
    for (int32_t j = 0; count-- > 0; ++j) {
        const BattleStack& e = b.stacks[size_t(a.enemySide)][size_t(j)];
        if (e.info.flags & kStackGone) continue;
        if (e.type == kArrowTower) continue;
        if (InCastle(e.position, c)) break;
    }
    if (count < 0) return true;
    const AiParams& p = a.estimate;
    int32_t value = 0;
    const std::optional<int32_t> effect = MasteryValue(choice, c);
    if (!effect) return H3_REFUSED;
    const int32_t damage = std::min(*effect, total);
    for (int32_t i = 0; i < b.stackCount[size_t(a.side)]; ++i) {
        const StackRef us{int8_t(a.side), int8_t(i)};
        const BattleStack& o = b.At(us);
        if (CannotAttack(o)) continue;
        const std::optional<int32_t> totalValue = StackCombatValue(b, us, p.lowestAttack, p.lowestDefense, c);
        if (o.aiTarget == 0) {
            if (lowest > 0) {
                if (!totalValue) return H3_REFUSED;
                value += *totalValue;
            }
            continue;
        }
        const std::optional<bool> shoots = CanShoot(b, us, StackRef{}, c);
        if (!shoots) return H3_REFUSED;
        if (!*shoots) continue;
        const StackRef target = DecodeAiTarget(o.aiTarget);
        if (target.Null()) return H3_REFUSED;
        if (!ShotThroughWall(o, o.position, b.At(target).position, c)) continue;
        if (!totalValue) return H3_REFUSED;
        value += *totalValue * damage / (total * 3);
    }
    choice.value = value;
    choice.castNow = 1;
    return true;
}

//  considerSummon (inlined in considerSpell) with combatManager::ableToSummonElemental GOG 0x5a93a0: an elemental the
// side can still summon, valued by its AI value (1000 a creature when only kills count) times effect * power.
std::optional<bool> ConsiderSummon(const Battle& b, const AiSpellcaster& a, SpellChoice& choice,
                                   const CombatContext& c) {
    if (a.winLikely) return true;
    static const int32_t kElementals[4] = {Raw(CreatureId::FireElemental), Raw(CreatureId::EarthElemental),
                                          Raw(CreatureId::WaterElemental), Raw(CreatureId::AirElemental)};
    const int32_t type = kElementals[choice.spell - kSummonFire];
    if (b.stackCount[size_t(a.side)] >= kSideStacks) return true;
    const int32_t summoned = b.summonedElemental[size_t(a.side)];
    if (summoned != -1 && summoned != type) return true;
    const std::optional<int32_t> effect = MasteryValue(choice, c);
    if (!effect) return H3_REFUSED;
    const int32_t power = *effect * choice.power;
    if (a.estimate.killsOnly)
        choice.value = power * kKillsOnlyCreatureValue;
    else
        choice.value = CreatureStatsAt(c, type).value_or(CreatureStats{}).aiValue * power;  // an elemental type
    choice.castNow = 1;
    return true;
}

std::optional<bool> ConsiderSpell(Battle& b, CombatSearch& s, const AiSpellcaster& a, SpellChoice& choice,
                                  const PathConstants& k, const CombatContext& c, Random& rng) {
    // A mastery past expert indexes effect[] and the tables on (MasteryValue, MasteryAt).
    if (choice.spell < 0 || size_t(choice.spell) >= c.spells->size()) return H3_REFUSED;
    switch (choice.spell) {
    case kResurrection:
    case kAnimateDead: return ConsiderResurrect(b, a, choice, c);
    case kChainLightning: return ConsiderChainLightning(b, a, choice, c);
    case kDeathRipple:
    case kDestroyUndead:
    case kArmageddon: return ConsiderMassDamage(b, a, choice, c);
    case kDispel:
        if (!ConsiderEnchantment(b, s, a, choice, a.side, k, c)) return H3_REFUSED;
        if (choice.mastery == Raw(SecondarySkillLevel::Advanced) &&
            !ConsiderEnchantment(b, s, a, choice, a.enemySide, k, c)) return H3_REFUSED;
        if (choice.mastery == Raw(SecondarySkillLevel::Expert)) {
            SpellChoice mirror = choice;
            if (!ConsiderEnchantment(b, s, a, mirror, a.enemySide, k, c)) return H3_REFUSED;
            choice.value += mirror.value;
        }
        break;  // and on to the generic part, as the original
    case kEarthquake: return ConsiderEarthquake(b, a, choice, c);
    case kFrostRing:
    case kFireball:
    case kInferno:
    case kMeteorShower: return ConsiderAreaEffect(b, a, choice, c);
    case kSacrifice: return ConsiderSacrifice(b, a, choice, c);
    case kSummonFire:
    case kSummonEarth:
    case kSummonWater:
    // Inlined here: getElementalType GOG 0x5a9360 (ConsiderSummon's kElementals)
    case kSummonAir: return ConsiderSummon(b, a, choice, c);
    case kTeleport: return ConsiderTeleport(b, s, a, choice, k, c, rng);
    default: break;
    }
    const game::SpellInfo& sp = (*c.spells)[size_t(choice.spell)];
    if (!(sp.flags & kSpellTargetsStacks)) return true;
    if (sp.target >= 0 && !ConsiderEnchantment(b, s, a, choice, a.side, k, c)) return H3_REFUSED;
    if (sp.target <= 0 && !ConsiderEnchantment(b, s, a, choice, a.enemySide, k, c)) return H3_REFUSED;
    return true;
}

std::optional<int32_t> OgreMageValue(Battle& b, CombatSearch& s, const AiSpellcaster& a, StackRef target,
                                     const PathConstants& k, const CombatContext& c) {
    // getBloodLustValue GOG 0x438100 is inlined in the original; ours calls AiEnchantValue -> Valuer::Bloodlust.
    // Inlined here: army::getAITargetTime GOG 0x448bd0 (AiTargetTime in Bloodlust)
    // Inlined here: army::getSpeed GOG 0x448cd0 (StackSpeed in AiTargetTime)
    // Inlined here: army::canShoot GOG 0x4428f0 (Shoots in Bloodlust)
    // Inlined here: army::getAttackSkillValue GOG 0x437800 (Bloodlust's attack value)
    constexpr int32_t kBloodlust = Raw(SpellId::Bloodlust);
    if (b.At(target).spellDuration[kBloodlust]) return 0;
    SpellChoice choice = CreatureChoice(kBloodlust, kCreatureSpellPower, b, c);
    // Inlined here: type_AI_spellcaster::getAttackSkillValue GOG 0x437800 (GOG inlines getBloodLustValue here;
    // ours: AiEnchantValue -> Valuer::Bloodlust -> Valuer::AttackSkill).
    if (SingleTarget((*c.spells)[size_t(kBloodlust)], choice.mastery))
        return AiEnchantValue(b, s, a, target, choice, k, c);
    if (!ConsiderEnchantment(b, s, a, choice, a.side, k, c)) return H3_REFUSED;
    return choice.value;
}

std::optional<int32_t> CaliphValue(Battle& b, CombatSearch& s, const AiSpellcaster& a, StackRef target,
                                   const PathConstants& k, const CombatContext& c) {
    int32_t total = 0, count = 0;
    for (int32_t spell = Raw(SpellId::QuickSand); spell < Raw(SpellId::Stone); ++spell) {  // combat spells
        const std::optional<bool> useful = ValidCaliphSpell(b, spell, target, c);
        if (!useful) return H3_REFUSED;
        if (!*useful) continue;
        SpellChoice choice = CreatureChoice(spell, kCreatureSpellPower, b, c);
        ++count;
        if (SingleTarget((*c.spells)[size_t(spell)], choice.mastery)) {
            const std::optional<int32_t> v = AiEnchantValue(b, s, a, target, choice, k, c);
            if (!v) return H3_REFUSED;
            total += *v;
        } else {
            if (!ConsiderEnchantment(b, s, a, choice, a.side, k, c)) return H3_REFUSED;
            total += choice.value;
        }
    }
    if (count == 0) return 0;
    return total / count;
}

std::optional<int32_t> FaerieDragonSpellValue(Battle& b, const AiSpellcaster& a, int32_t hex, int32_t power,
                                              int32_t spell, const CombatContext& c) {
    if (spell < 0 || size_t(spell) >= c.spells->size()) {
        // A dragon whose spell was never rolled (chooseFaerieDragonSpell returns at once with m_hasSpell 0, so
        // m_faerieDragonSpell keeps the memory's value; AI-9). spellIsExpertOnMagicTerrain reads
        // akSpellTraits[spell].m_schoolBits on the four elemental grounds only, type_spell_choice reads nothing, and
        // the switch's default returns 0 for every spell outside its cases.
        switch (b.field.specialTerrain) {
        case kSpecialLucidPools: case kSpecialFieryFields: case kSpecialRocklands: case kSpecialMagicClouds:
            if (!game::SpellWord(*c.spells, spell, 0x1c)) return H3_REFUSED;  // past the exe's data around the table
            break;
        default: break;
        }
        if (hex < 0 || hex >= kHexCount) return H3_REFUSED;
        return 0;
    }
    const SpellChoice choice = CreatureChoice(spell, power, b, c);
    if (hex < 0 || hex >= kHexCount) return H3_REFUSED;
    const StackRef target = CellStack(b, hex);
    if (target.Bad()) return H3_REFUSED;
    switch (spell) {
    case Raw(SpellId::MagicArrow): case Raw(SpellId::IceBolt): case Raw(SpellId::LightningBolt):
    case Raw(SpellId::Implosion):
        if (target.Null()) return 0;
        return AiDamageSpellValue(b, a, target, choice, c);
    case kChainLightning: {
        if (target.Null()) return 0;
        if (b.At(target).info.flags & kStackGone) return 0;
        const std::optional<bool> valid = Valid(b, a, kChainLightning, target, true, c);
        if (!valid) return H3_REFUSED;
        if (!*valid) return 0;
        return AiChainLightningValue(b, a, power, choice.mastery, target, c);
    }
    case kFrostRing:
    case kFireball:
    case kInferno:
    case kMeteorShower: {
        const std::optional<int32_t> effect = MasteryValue(choice, c);
        if (!effect) return H3_REFUSED;
        const int32_t base = *effect + (*c.spells)[size_t(spell)].power * power;
        return AiAreaEffectValue(b, a, spell, base, choice.mastery, hex, c);
    }
    default: return 0;
    }
}

std::optional<bool> CastSpellChoice(Battle& b, CombatSearch& s, AiSpellcaster& a, bool retreating,
                                    const PathConstants& k, const CombatContext& c, Random& rng) {
    constexpr int kRecantersCloak = Raw(ArtifactId::RecantersCloak);
    const game::HeroState* hero = a.ourHero;
    if (!hero) return H3_REFUSED;  // the original reads through the null hero
    SpellChoice best;
    const int32_t power = b.spellPower[size_t(a.side)];
    const int32_t* enemyGroup =
        b.hasArmyGroup[size_t(a.enemySide)] ? b.armyGroupTypes[size_t(a.enemySide)].data() : nullptr;
    bool inhibited = game::WearsArtifact(*hero, kRecantersCloak, *c.tables);
    if (a.enemyHero && game::WearsArtifact(*a.enemyHero, kRecantersCloak, *c.tables)) inhibited = true;
    const bool healingOnly = SpellsNotRequired(b, a);
    const int32_t duration = SpellDurationBonus(*hero, c) + power;
    if (retreating) a.estimate.killsOnly = 1;
    const int32_t terrain = b.field.specialTerrain;
    for (int32_t spell = 0; spell < Raw(SpellId::Stone); ++spell) {  // the hero spells
        if (!hero->availableSpells[size_t(spell)]) continue;
        const game::SpellInfo& sp = (*c.spells)[size_t(spell)];
        if (!(sp.flags & kSpellBattle)) continue;
        if (retreating && !(sp.flags & kSpellDamage)) continue;
        if (terrain == kSpecialCursedGround && sp.level > kCursedGroundMaxLevel) continue;
        if (inhibited && sp.level > kRecantersCloakMaxLevel) continue;
        const std::optional<int32_t> mastery = adv::SpellExpertise(*hero, spell, terrain, *c.tables);
        const std::optional<int32_t> cost = adv::SpellCost(*hero, spell, enemyGroup, terrain, *c.tables);
        if (!mastery || !cost) return H3_REFUSED;
        if (*cost > hero->spellPoints) continue;
        if (healingOnly && spell != kResurrection && spell != kAnimateDead) continue;
        SpellChoice choice(spell, *mastery, power, duration);
        if (!ConsiderSpell(b, s, a, choice, k, c, rng)) return H3_REFUSED;
        if (choice.value <= 0) continue;
        if (hero->spellPoints >= *cost * 7)
            choice.value = choice.value * 5 / 2;
        else
            choice.value = Ftol(std::sqrt(double(hero->spellPoints / *cost)) * choice.value);
        choice.value = rng.Range(kMinSpellValuePercent, kPercentMax) * choice.value / kPercentMax;
        if (choice.value > best.value) best = choice;
    }
    if (best.spell != -1 && (best.castNow || retreating)) {
        b.nextAction = Raw(BattleAction::CastSpell);
        b.nextActionExtra = best.spell;
        b.nextActionGridIndex = best.target;
        b.nextActionGridIndex2 = best.secondTargetHex;
        return true;
    }
    return false;
}

}  // namespace h3::combat
