#include "h3/combat/ai_spellcaster.h"

#include <algorithm>
#include <vector>

#include "h3/combat/ai_melee.h"
#include "h3/combat/ai_order.h"
#include "h3/combat/ai_targets.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/spell_effects.h"
#include "h3/combat/damage.h"
#include "h3/combat/turn.h"

namespace h3::combat {

namespace {

constexpr int32_t kArrowTowerType = Raw(CreatureId::ArrowTower), kHypnotizeSpell = Raw(SpellId::Hypnotize);
constexpr uint32_t kDoneFlag = kSkipsTurn, kFreeAttack = kNoRetaliation;

bool CannotAttack(const BattleStack& s) {
    return Incapacitated(s) || (s.info.flags & kStackGone) || IsCreature(s, CreatureId::FirstAidTent) ||
           IsCreature(s, CreatureId::AmmoCart);
}

void Initialize(const Battle& b, AiSpellcaster& a, int32_t side) {
    a.side = side;
    a.enemySide = 1 - side;
    a.ourHero = b.field.heroes[size_t(side)];
    a.enemyHero = b.field.heroes[size_t(1 - side)];
    a.winLikely = 0;
}

// checkSimulation: winLikely when every enemy that is not gone or a siege weapon is expected dead.
void CheckSimulation(const Battle& b, AiSpellcaster& a) {
    for (int32_t i = 0; i < b.stackCount[size_t(a.enemySide)]; ++i) {
        const BattleStack& e = b.stacks[size_t(a.enemySide)][size_t(i)];
        if (e.info.flags & kStackGone) continue;
        if (StackHitPoints(e, true) <= 0) continue;
        if (e.info.flags & kSiegeWeapon) continue;
        a.winLikely = 0;
        return;
    }
    a.winLikely = 1;
}

// addEnemy(sum, ours, enemy, ranged).
std::optional<bool> AddEnemy(const Battle& b, AiSpellcaster& a, AiEnemyData& sum, StackRef ours, StackRef enemy,
                             bool ranged, const CombatContext& c) {
    const BattleStack& e = b.At(enemy);
    const std::optional<int32_t> damage = AverageDamageAgainst(e, b.At(ours), ranged, e.count, false, 0, c);
    if (!damage) return std::nullopt;
    ++sum.count;
    sum.totalDamage += *damage;
    if (*damage > sum.damage) {
        sum.damage = *damage;
        sum.enemy = EncodeAiTarget(enemy);
    }
    a.enemyCanAttack |= 1u << (uint32_t(e.sideIndex) & kBitIndexMask);
    return true;
}

// type_AI_spellcaster::setMeleeEnemies GOG 0x43bf20: the original never advances its stack pointer — every slot of our
// side gets the first stack's melee target (when it can attack in melee this round).
std::optional<bool> SetMeleeEnemies(const Battle& b, AiSpellcaster& a, const CombatContext& c) {
    a.meleeEnemies.fill(AiEnemyData{});
    const StackRef first{int8_t(a.side), 0};
    const BattleStack& ours = b.At(first);
    for (int32_t i = 0; i < b.stackCount[size_t(a.side)]; ++i) {
        if (CannotAttack(ours) || ours.spellDuration[kHypnotizeSpell]) continue;
        const StackRef target = DecodeAiTarget(ours.aiTarget);
        if (ours.aiTarget == 0) continue;
        const std::optional<bool> shoots = CanShoot(b, first, StackRef{}, c);
        if (!shoots) return std::nullopt;
        if (*shoots) continue;
        const std::optional<int32_t> time = AiTargetTime(b, first, c);
        if (!time) return std::nullopt;
        if (*time > 1) continue;
        if (target.Null()) return std::nullopt;  // a target pointer the model cannot follow
        if (size_t(i) >= a.meleeEnemies.size()) return std::nullopt;
        AiEnemyData& d = a.meleeEnemies[size_t(i)];
        d.enemy = ours.aiTarget;
        const BattleStack& t = b.At(target);
        const std::optional<int32_t> damage = AverageDamageAgainst(t, ours, false, t.count, false, 0, c);
        if (!damage) return std::nullopt;
        d.damage = *damage;
        d.totalDamage = *damage;
        d.count = 1;
    }
    return true;
}

std::optional<bool> FindEnemyAttacks(const Battle& b, AiSpellcaster& a, const CombatContext& c) {
    a.canBeAttacked = 0;
    a.enemyCanAttack = 0;
    a.worstEnemies.fill(AiEnemyData{});
    a.attacks.fill(AiEnemyData{});
    if (b.stackCount[size_t(a.side)] > kSideStacks || b.stackCount[size_t(a.enemySide)] > kStacksPerSide)
        return std::nullopt;
    if (!SetMeleeEnemies(b, a, c)) return std::nullopt;
    for (int32_t i = 0; i < b.stackCount[size_t(a.side)]; ++i) {
        const StackRef ours{int8_t(a.side), int8_t(i)};
        const BattleStack& o = b.At(ours);
        if ((o.info.flags & kStackGone) || o.type == kArrowTowerType) continue;
        const uint32_t meleeEnemy = a.meleeEnemies[size_t(i)].enemy;
        for (int32_t j = 0; j < b.stackCount[size_t(a.enemySide)]; ++j) {
            const StackRef er{int8_t(a.enemySide), int8_t(j)};
            const BattleStack& e = b.At(er);
            if (CannotAttack(e) || e.spellDuration[kHypnotizeSpell] || e.type == kArrowTowerType) continue;
            if (StackHitPoints(e, true) == 0) continue;
            const std::optional<bool> shoots = CanShoot(b, er, StackRef{}, c);
            if (!shoots) return std::nullopt;
            if (*shoots) {
                if (!AddEnemy(b, a, a.attacks[size_t(i)], ours, er, true, c)) return std::nullopt;
            } else {
                if (EncodeAiTarget(er) == meleeEnemy) continue;
                if (!(e.aiPossibleTargets & (1u << i))) continue;
                a.canBeAttacked |= 1u << j;
                if (!AddEnemy(b, a, a.meleeEnemies[size_t(i)], ours, er, false, c)) return std::nullopt;
            }
        }
    }
    // setWorstEnemies.
    for (int32_t i = 0; i < b.stackCount[size_t(a.side)]; ++i) {
        a.worstEnemies[size_t(i)] = a.meleeEnemies[size_t(i)];
        if (a.attacks[size_t(i)].damage > a.worstEnemies[size_t(i)].damage)
            a.worstEnemies[size_t(i)] = a.attacks[size_t(i)];
    }
    return true;
}

}  // namespace

std::optional<std::unique_ptr<AiSpellcaster>> MakeAiSpellcaster(Battle& b, CombatSearch& s, int32_t side,
                                                                bool creatureSpell, int32_t difficulty,
                                                                const PathConstants& k, const CombatContext& c,
                                                                Random& rng, const char** why) {
    auto fail = [why](const char* step) {
        if (why) *why = step;
        return std::nullopt;
    };
    auto a = std::make_unique<AiSpellcaster>();
    const std::optional<AiParams> estimate = MakeAiParams(b, side, difficulty, c);
    if (!estimate) return fail("getAIParameters");
    a->estimate = *estimate;
    a->isCreatureSpell = uint8_t(creatureSpell);
    a->difficulty = difficulty;
    Initialize(b, *a, side);
    if (!FindMoveOrder(b)) return fail("findMoveOrder");
    if (!SimulateCombat(b, s, side, false, difficulty, k, c, rng)) return fail("simulateCombat");
    CheckSimulation(b, *a);
    for (int group = 0; group < kSides; ++group)
        if (!FindAiTargets(b, s, group, StackRef{}, false, a->estimate, difficulty, k, c)) return fail("findAITargets");
    if (!FindEnemyAttacks(b, *a, c)) return fail("findEnemyAttacks");
    // The enemy's view: its own parameters, this caster as its enemy caster (not owned).
    auto enemy = std::make_unique<AiSpellcaster>();
    const std::optional<AiParams> enemyEstimate = MakeAiParams(b, 1 - side, difficulty, c);
    if (!enemyEstimate) return fail("the enemy's getAIParameters");
    enemy->estimate = *enemyEstimate;
    enemy->isCreatureSpell = uint8_t(creatureSpell);
    enemy->difficulty = difficulty;
    Initialize(b, *enemy, 1 - side);
    enemy->enemyCaster = a.get();
    enemy->ownsEnemyCaster = 0;
    CheckSimulation(b, *enemy);
    if (!FindEnemyAttacks(b, *enemy, c)) return fail("the enemy's findEnemyAttacks");
    a->enemyCaster = enemy.get();
    a->ownsEnemyCaster = 1;
    a->owned = std::move(enemy);
    return a;
}

bool IsLastAction(const Battle& b, const AiSpellcaster& a) {
    const StackRef current{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
    for (int32_t j = 0; j < b.stackCount[size_t(a.side)]; ++j) {
        const BattleStack& other = b.stacks[size_t(a.side)][size_t(j)];
        if ((other.info.flags & (uint32_t(kSiegeWeapon) | kStackGone)) || Incapacitated(other)) continue;
        if (other.info.flags & kDoneFlag) continue;
        if (!(current.side == a.side && current.index == j)) return false;
    }
    return true;
}

std::optional<bool> ShouldAttackNow(const Battle& b, const AiSpellcaster& a, StackRef enemy, const CombatContext& c) {
    if (a.estimate.killsOnly) return true;
    if (IsLastAction(b, a)) return true;
    const StackRef current{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
    const BattleStack& cur = b.At(current);
    if (cur.side == a.side && cur.aiTarget == EncodeAiTarget(enemy)) {
        const std::optional<int32_t> time = AiTargetTime(b, current, c);
        const std::optional<bool> shoots = CanShoot(b, current, StackRef{}, c);
        if (!time || !shoots) return std::nullopt;
        if (*time == 1 && !*shoots && !(cur.info.flags & kFreeAttack)) return true;
    }
    const BattleStack& e = b.At(enemy);
    if (!(a.enemyCanAttack & (1u << (uint32_t(e.sideIndex) & kBitIndexMask)))) return false;
    for (int32_t j = 0; j < b.stackCount[size_t(a.side)]; ++j) {
        const BattleStack& ours = b.stacks[size_t(a.side)][size_t(j)];
        if ((ours.info.flags & kStackGone) || Incapacitated(ours)) continue;
        if (ours.type == kArrowTowerType) continue;
        if (current.side == a.side && current.index == j) continue;
        if (ours.expectedMoveOrder > e.expectedMoveOrder) return false;
    }
    return true;
}

std::optional<int32_t> AiDamageValue(const Battle& b, const AiSpellcaster& a, int32_t spell, int32_t base,
                                     StackRef target, const CombatContext& c) {
    const BattleStack& t = b.At(target);
    if ((t.info.flags & kStackGone) || t.type == kArrowTowerType) return 0;
    const std::optional<int32_t> damage = SpellDamageOnTarget(base, spell, a.ourHero, &t, c);
    const std::optional<double> chance = CastWorkChance(b, spell, a.side, target, false, true, c, a.isCreatureSpell != 0);
    if (!damage || !chance) return std::nullopt;
    // The damage goes through a float before the product (GOG 0x436e9a: fild, fstp dword, fmul dword): above 2^24 it
    // rounds, and a damage just under 2^31 becomes 2^31, whose _ftol is negative (coverage round 22's fix).
    int32_t value = Ftol(*chance * double(float(*damage)));
    if (value <= 0) return 0;
    const int32_t capped = std::min(StackHitPoints(t, false), value);
    const std::optional<bool> shoots = CanShoot(b, target, StackRef{}, c);
    if (!shoots) return std::nullopt;
    const std::optional<int32_t> loss = LossCombatValue(b, target, a.estimate.lowestAttack, a.estimate.lowestDefense,
                                                        *shoots, capped, a.estimate.killsOnly != 0, c);
    if (!loss) return std::nullopt;
    value = *loss;
    if (CannotAttack(t)) {
        const std::optional<int32_t> total = StackCombatValue(b, target, a.estimate.lowestAttack,
                                                              a.estimate.lowestDefense, c);
        if (!total) return std::nullopt;
        if (*total > value) value = value * 2 - *total;
    }
    return value;
}

std::optional<int32_t> AiDamageSpellValue(const Battle& b, const AiSpellcaster& a, StackRef enemy,
                                          const SpellChoice& caster, const CombatContext& c) {
    const game::SpellInfo& sp = (*c.spells)[size_t(caster.spell)];
    const std::optional<int32_t> effect = MasteryEffect(c, caster.spell, caster.mastery);
    if (!effect) return std::nullopt;
    return AiDamageValue(b, a, caster.spell, sp.power * caster.power + *effect, enemy, c);
}

int32_t AiMassDamageEffect(const AiSpellcaster& a, int32_t enemyDamage, int32_t friendlyDamage) {
    if (enemyDamage <= 0) return 0;
    if (friendlyDamage < 0) friendlyDamage = 0;
    if (enemyDamage <= friendlyDamage) return 0;
    const int32_t ourTotal = a.estimate.friendlyValue;
    if (double(float(enemyDamage)) / double(float(a.estimate.enemyValue)) <=
        double(float(friendlyDamage)) / double(float(ourTotal)))
        return 0;
    if (friendlyDamage >= ourTotal) return 0;
    return enemyDamage - friendlyDamage;
}

std::optional<int32_t> AiGroupDamageValue(const Battle& b, const AiSpellcaster& a, int32_t spell, int32_t base,
                                          int32_t group, const CombatContext& c) {
    if (b.stackCount[size_t(group)] > kStacksPerSide) return std::nullopt;
    int32_t value = 0;
    for (int32_t i = b.stackCount[size_t(group)]; i-- > 0;) {
        const std::optional<int32_t> v = AiDamageValue(b, a, spell, base, StackRef{int8_t(group), int8_t(i)}, c);
        if (!v) return std::nullopt;
        value += *v;
    }
    return value;
}

std::optional<int32_t> AiAreaEffectValue(Battle& b, const AiSpellcaster& a, int32_t spell, int32_t base,
                                         int32_t mastery, int32_t hex, const CombatContext& c) {
    int32_t friendly = 0, enemy = 0;
    const std::optional<std::vector<StackRef>> targets = MarkSpellArea(b, spell, hex, mastery, c);
    if (!targets) return std::nullopt;
    for (size_t i = targets->size(); i-- > 0;) {
        const StackRef t = (*targets)[i];
        const std::optional<int32_t> v = AiDamageValue(b, a, spell, base, t, c);
        if (!v) return std::nullopt;
        if (b.At(t).side == a.side)
            friendly += *v;
        else
            enemy += *v;
    }
    return AiMassDamageEffect(a, enemy, friendly);
}

std::optional<bool> ConsiderAreaEffect(Battle& b, const AiSpellcaster& a, SpellChoice& choice, const CombatContext& c) {
    const game::SpellInfo& sp = (*c.spells)[size_t(choice.spell)];
    const std::optional<int32_t> effect = MasteryEffect(c, choice.spell, choice.mastery);
    if (!effect) return std::nullopt;
    const int32_t base = sp.power * choice.power + *effect;
    for (int32_t hex = 0; hex < kHexCount; ++hex) {
        if (hex % kHexColumns == 0 || hex % kHexColumns == kHexColumns - 1) continue;
        const std::optional<int32_t> value = AiAreaEffectValue(b, a, choice.spell, base, choice.mastery, hex, c);
        if (!value) return std::nullopt;
        if (*value > choice.value) {
            choice.target = hex;
            choice.value = *value;
            choice.castNow = 1;
        }
    }
    return true;
}

std::optional<int32_t> AiChainLightningValue(Battle& b, const AiSpellcaster& a, int32_t power, int32_t mastery,
                                             StackRef target, const CombatContext& c) {
    // g_chainLightningTargets[mastery] and effect[mastery], read on past expert.
    const std::optional<int32_t> targets = MasteryAt(c.constants->aiChainTargets, mastery);
    if (!targets) return std::nullopt;
    int32_t count = *targets;
    int32_t enemyDamage = 0, friendlyDamage = 0;
    ClearEffects(b);
    const game::SpellInfo& sp = (*c.spells)[0x13];
    const std::optional<int32_t> effect = MasteryEffect(c, 0x13, mastery);
    if (!effect) return std::nullopt;
    int32_t damage = *effect + sp.power * power;
    while (count--) {
        const BattleStack& t = b.At(target);
        const std::optional<int32_t> v = AiDamageValue(b, a, 0x13, damage, target, c);
        if (!v) return std::nullopt;
        if (t.side == a.side)
            friendlyDamage += *v;
        else
            enemyDamage += *v;
        const size_t mark = size_t(t.side) * 20 + size_t(t.sideIndex);
        if (t.side < 0 || t.side > 1 || mark >= b.massSpellTarget.size()) return std::nullopt;
        b.massSpellTarget[mark] = 1;
        const std::optional<int32_t> hex = NextChainLightningTarget(b, t, c, nullptr);
        if (!hex) return std::nullopt;
        if (*hex < 0 || *hex >= kHexCount) break;
        target = CellStack(b, *hex);
        if (target.Null() || target.Bad()) return std::nullopt;
        damage = damage / 2;
    }
    return AiMassDamageEffect(a, enemyDamage, friendlyDamage);
}

std::optional<bool> ConsiderChainLightning(Battle& b, const AiSpellcaster& a, SpellChoice& choice,
                                           const CombatContext& c) {
    const int32_t targetSide = 1 - a.side;
    if (b.stackCount[size_t(targetSide)] > kStacksPerSide) return std::nullopt;
    for (int32_t i = 0; i < b.stackCount[size_t(targetSide)]; ++i) {
        const StackRef t{int8_t(targetSide), int8_t(i)};
        if (b.At(t).info.flags & kStackGone) continue;
        const std::optional<bool> valid = ValidSpellTarget(b, 0x13, a.side, t, true, c, a.isCreatureSpell != 0);
        if (!valid) return std::nullopt;
        if (!*valid) continue;
        const std::optional<int32_t> value = AiChainLightningValue(b, a, choice.power, choice.mastery, t, c);
        if (!value) return std::nullopt;
        if (*value > choice.value) {
            choice.value = *value;
            choice.target = b.At(t).position;
            choice.castNow = 1;
        }
    }
    return true;
}

std::optional<bool> ConsiderMassDamage(const Battle& b, const AiSpellcaster& a, SpellChoice& choice,
                                       const CombatContext& c) {
    const game::SpellInfo& sp = (*c.spells)[size_t(choice.spell)];
    const std::optional<int32_t> effect = MasteryEffect(c, choice.spell, choice.mastery);
    if (!effect) return std::nullopt;
    const int32_t base = sp.power * choice.power + *effect;
    const std::optional<int32_t> enemy = AiGroupDamageValue(b, a, choice.spell, base, a.enemySide, c);
    const std::optional<int32_t> friendly = AiGroupDamageValue(b, a, choice.spell, base, a.side, c);
    if (!enemy || !friendly) return std::nullopt;
    choice.value = AiMassDamageEffect(a, *enemy, *friendly);
    choice.castNow = 1;
    return true;
}

bool SpellsNotRequired(const Battle& b, const AiSpellcaster& a) {
    if (!a.winLikely) return false;
    for (int32_t j = 0; j < b.stackCount[size_t(a.side)]; ++j) {
        const BattleStack& ours = b.stacks[size_t(a.side)][size_t(j)];
        if (ours.info.flags & kStackGone) continue;
        if (ours.type == kArrowTowerType) continue;
        if (ours.aiExpectedDamage + ours.healthLost >= ours.info.hitPoints) return false;
    }
    return true;
}

}  // namespace h3::combat
