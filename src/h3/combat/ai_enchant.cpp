// type_AI_spellcaster's enchantment valuations (getAgeValue .. getForgetfulnessValue and getEnchantmentFunction), in a
// hidden (quick combat) battle. Ported from homm3-decomp's source (src/ai_tactical.cpp), confirmed by
// Diff_CombatAi_EnchantValues; the ENG and RUS addresses are in re/notes/combat.md.
#include <algorithm>
#include "h3/core/refusal.h"
#include <cmath>
#include <vector>

#include "h3/adv/hero_magic.h"
#include "h3/combat/ai_melee.h"
#include "h3/combat/ai_spell_value.h"
#include "h3/combat/ai_spellcaster.h"
#include "h3/combat/ai_targets.h"
#include "h3/combat/battle_loop.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/damage.h"
#include "h3/combat/spell_effects.h"
#include "h3/combat/turn.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"

namespace h3::combat {

namespace {

using Value = std::optional<int32_t>;

constexpr uint32_t kDoneFlag = kSkipsTurn;
constexpr int32_t kGriffin = Raw(CreatureId::Griffin), kRoyalGriffin = Raw(CreatureId::RoyalGriffin),
                  kEfreetSultan = Raw(CreatureId::EfreetSultan);
enum : int32_t {
    kSpShield = Raw(SpellId::Shield), kSpAirShield = Raw(SpellId::AirShield), kSpFireShield = Raw(SpellId::FireShield),
    kSpProtectAir = Raw(SpellId::ProtectionFromAir), kSpProtectFire = Raw(SpellId::ProtectionFromFire),
    kSpProtectWater = Raw(SpellId::ProtectionFromWater), kSpProtectEarth = Raw(SpellId::ProtectionFromEarth),
    kSpMagicMirror = Raw(SpellId::MagicMirror), kSpBless = Raw(SpellId::Bless), kSpCurse = Raw(SpellId::Curse),
    kSpBloodlust = Raw(SpellId::Bloodlust), kSpPrecision = Raw(SpellId::Precision),
    kSpWeakness = Raw(SpellId::Weakness), kSpStoneSkin = Raw(SpellId::StoneSkin),
    kSpDisruptingRay = Raw(SpellId::DisruptingRay), kSpPrayer = Raw(SpellId::Prayer), kSpMirth = Raw(SpellId::Mirth),
    kSpSorrow = Raw(SpellId::Sorrow), kSpFortune = Raw(SpellId::Fortune), kSpMisfortune = Raw(SpellId::Misfortune),
    kSpHaste = Raw(SpellId::Haste), kSpSlow = Raw(SpellId::Slow), kSpSlayer = Raw(SpellId::Slayer),
    kSpFrenzy = Raw(SpellId::Frenzy), kSpCounterstrike = Raw(SpellId::Counterstrike),
    kSpForgetfulness = Raw(SpellId::Forgetfulness), kSpBlind = Raw(SpellId::Blind), kSpClone = Raw(SpellId::Clone),
    kSpPoison = Raw(SpellId::Poison), kSpDisease = Raw(SpellId::Disease), kSpParalyze = Raw(SpellId::Paralyze),
    kSpAge = Raw(SpellId::Aging), kSpAntiMagic = Raw(SpellId::AntiMagic), kSpDispel = Raw(SpellId::Dispel),
    kSpCure = Raw(SpellId::Cure), kSpBerserk = Raw(SpellId::Berserk), kSpHypnotize = Raw(SpellId::Hypnotize),
};
constexpr int32_t kArrowTower = Raw(CreatureId::ArrowTower), kFaerieDragon = Raw(CreatureId::FaerieDragon);
constexpr int32_t kLuckMoraleCap = 3;            // luck and morale count from -3 to +3
constexpr int32_t kLuckDie = 24;                 // a luck point strikes once in 24
constexpr int32_t kTopSpellLevel = 5;            // Magic Mirror and the protections cover spells up to level 5
constexpr int32_t kSultanFireShieldPercent = 20;  // an Efreet Sultan's own fire shield

const BattleStack& S(const Battle& b, StackRef r) { return b.At(r); }

bool Done(const BattleStack& s) { return (s.info.flags & kDoneFlag) != 0; }

// army::cannotAttack: incapacitated, immobilized, the first aid tent or the ammo cart.
bool CannotAttack(const BattleStack& s) {
    return Incapacitated(s) || (s.info.flags & kStackGone) || IsCreature(s, CreatureId::FirstAidTent) ||
           IsCreature(s, CreatureId::AmmoCart);
}

int32_t Limit3(int32_t v) {
    return v < -kLuckMoraleCap ? -kLuckMoraleCap : v > kLuckMoraleCap ? kLuckMoraleCap : v;
}

// akSpellTraits[spell].m_mastery_bonus[mastery], unchecked (MasteryEffect). Every case of Valuer::Enchant reads its
// own spell's bonus, which Enchant checks before (a read into a heap pointer refused there).
int32_t Bonus(const CombatContext& c, int32_t spell, int32_t mastery) {
    return MasteryEffect(c, spell, mastery).value_or(0);
}

// The m_bitIndex entry of a 20-entry table (the stack's sideIndex). The three tables lie one after the other in
// type_AI_spellcaster (+0x50 meleeEnemies, +0x190 attacks, +0x2d0 worstEnemies): sideIndex 20 (a side's 21st stack)
// reads the next table's entry 0 (OU-3). Null: before the table or past the object (worstEnemies[20], not reproduced).
const AiEnemyData* Entry(const std::array<AiEnemyData, kSideStacks>& t, const BattleStack& s,
                         const std::array<AiEnemyData, kSideStacks>* next) {
    if (s.sideIndex >= 0 && s.sideIndex < kSideStacks) return &t[size_t(s.sideIndex)];
    if (s.sideIndex == kSideStacks && next) return &(*next)[0];
    return nullptr;
}

bool EnemyCanAttack(const AiSpellcaster& a, const BattleStack& s) {
    return (a.enemyCanAttack & (1u << (uint32_t(s.sideIndex) & kBitIndexMask))) != 0;
}

// The stack's AI target and its time; target null when it has none. nullopt: not reproduced.
struct TargetTime {
    StackRef target;
    int32_t time = 0;
};
std::optional<TargetTime> Target(const Battle& b, StackRef r, const CombatContext& c) {
    TargetTime t;
    const uint32_t v = S(b, r).aiTarget;
    if (!v) return t;
    t.target = DecodeAiTarget(v);
    if (t.target.Null()) return H3_REFUSED;
    const std::optional<int32_t> time = AiTargetTime(b, r, c);
    if (!time) return H3_REFUSED;
    t.time = *time;
    return t;
}

class Valuer {
public:
    Valuer(Battle& b, CombatSearch& s, const AiSpellcaster& a, const PathConstants& k, const CombatContext& c)
        : b_(b), s_(s), a_(a), k_(k), c_(c), p_(a.estimate) {}

    // getDuration(turns, moved): the share of the remaining rounds, less a round when the stack has moved.
    double Duration(int32_t turns, bool moved) const {
        double result = turns >= p_.roundsLeft ? 1.0 : double(turns) / p_.roundsLeft;
        if (moved) {
            result -= 1.0 / p_.roundsLeft;
            if (result < 0.0) return 0.0;
        }
        return result;
    }

    Value Total(StackRef r) const { return StackCombatValue(b_, r, p_.lowestAttack, p_.lowestDefense, c_); }
    std::optional<bool> Shoots(StackRef r) const { return CanShoot(b_, r, StackRef{}, c_); }
    Value Loss(StackRef r, bool ranged, int32_t damage, bool killsOnly) const {
        return LossCombatValue(b_, r, p_.lowestAttack, p_.lowestDefense, ranged, damage, killsOnly, c_);
    }
    Value Average(StackRef us, StackRef enemy, bool ranged, bool cap) const {
        const BattleStack& s = S(b_, us);
        return AverageDamageAgainst(s, S(b_, enemy), ranged, s.count, cap, 0, c_);
    }
    std::optional<double> Chance(int32_t spell, StackRef target) const {
        return CastWorkChance(b_, spell, a_.side, target, false, true, c_, a_.isCreatureSpell != 0);
    }
    // value * the work chance when checkResistance: the value goes through a float (fild, fstp dword, fmul dword).
    Value Resisted(int32_t spell, StackRef target, const SpellChoice& caster, int32_t value) const {
        if (!caster.checkResistance) return value;
        const std::optional<double> chance = Chance(spell, target);
        if (!chance) return H3_REFUSED;
        return Ftol(*chance * double(float(value)));
    }

    // getAttackBoostValue(ours, enemy, oldDamage, duration, increase).
    Value AttackBoost(StackRef ours, StackRef enemy, int32_t oldDamage, int32_t duration, double increase) const {
        int32_t newDamage = Ftol(double(oldDamage) * increase);
        const int32_t enemyHits = StackHitPoints(S(b_, enemy), false);
        if (newDamage > enemyHits) {
            newDamage = enemyHits;
            increase = double(enemyHits) / oldDamage;
        }
        if (newDamage <= oldDamage) return 0;
        const double modifier = Duration(duration, Done(S(b_, ours)));
        const Value total = Total(ours);
        if (!total) return H3_REFUSED;
        return Ftol((std::sqrt(increase) - 1.0) * double(*total) * modifier);
    }
    // The 4-argument form: oldDamage the stack's average damage on the enemy.
    Value AttackBoost(StackRef ours, StackRef enemy, int32_t duration, double increase) const {
        const std::optional<bool> ranged = Shoots(ours);
        if (!ranged) return H3_REFUSED;
        const Value old = Average(ours, enemy, *ranged, true);
        if (!old) return H3_REFUSED;
        return AttackBoost(ours, enemy, *old, duration, increase);
    }

    // type_AI_spellcaster::getAttackSkillValue GOG 0x437800 (ours, enemy, duration, bonus).
    Value AttackSkill(StackRef ours, StackRef enemy, int32_t duration, int32_t bonus) const {
        if (a_.winLikely) return 0;
        BattleStack test = S(b_, ours);
        test.info.attack += bonus;
        const std::optional<bool> ranged = Shoots(ours);
        if (!ranged) return H3_REFUSED;
        const Value oldDamage = EstimatedDamage(S(b_, ours), &S(b_, enemy), 100, *ranged, 0, c_);
        const Value newDamage = EstimatedDamage(test, &S(b_, enemy), 100, *ranged, 0, c_);
        if (!oldDamage || !newDamage) return H3_REFUSED;
        return AttackBoost(ours, enemy, duration, double(*newDamage) / double(*oldDamage));
    }

    // type_AI_spellcaster::getDefenseBoostValue GOG 0x4387c0.
    // getDefenseBoostValue(ours, enemy, duration, increase).
    Value DefenseBoost(StackRef ours, StackRef enemy, int32_t duration, double increase) const {
        const BattleStack& o = S(b_, ours);
        const BattleStack& e = S(b_, enemy);
        const std::optional<bool> ranged = Shoots(enemy);
        if (!ranged) return H3_REFUSED;
        const Value d = AverageDamageAgainst(e, o, *ranged, e.count, false, 0, c_);
        if (!d) return H3_REFUSED;
        int32_t damage = *d;
        const int32_t reduced = Ftol(double(damage) / increase);
        const int32_t hits = StackHitPoints(o, false);
        if (damage > hits) {
            increase = double(hits) / double(reduced);
            damage = hits;
        }
        if (reduced >= damage) return 0;
        if (a_.winLikely && o.aiExpectedDamage + o.healthLost < o.info.hitPoints) return 0;
        const AiEnemyData* melee = Entry(a_.meleeEnemies, o, &a_.attacks);
        const AiEnemyData* shots = Entry(a_.attacks, o, &a_.worstEnemies);
        if (!melee || !shots) return H3_REFUSED;
        if ((melee->totalDamage + shots->totalDamage) * p_.roundsLeft + o.healthLost < o.info.hitPoints) return 0;
        const double scale = Duration(duration, false);
        const Value total = Total(ours);
        if (!total) return H3_REFUSED;
        return DefenseBoostGain(scale, *total, increase);
    }

    // type_AI_spellcaster::getDefenseSkillValue GOG 0x438910.
    // getDefenseSkillValue(ours, duration, bonus): against the worst enemy.
    Value DefenseSkill(StackRef ours, int32_t duration, int32_t bonus) const {
        const BattleStack& o = S(b_, ours);
        const AiEnemyData* worst = Entry(a_.worstEnemies, o, nullptr);
        if (!worst) return H3_REFUSED;
        if (!worst->enemy) return 0;
        const StackRef enemy = DecodeAiTarget(worst->enemy);
        if (enemy.Null()) return H3_REFUSED;
        BattleStack test = o;
        test.info.defence += bonus;
        const std::optional<bool> ranged = Shoots(enemy);
        if (!ranged) return H3_REFUSED;
        const Value oldDamage = EstimatedDamage(S(b_, enemy), &o, 100, *ranged, 0, c_);
        const Value newDamage = EstimatedDamage(S(b_, enemy), &test, 100, *ranged, 0, c_);
        if (!oldDamage || !newDamage) return H3_REFUSED;
        return DefenseBoost(ours, enemy, duration, double(*oldDamage) / double(*newDamage));
    }

    // getMoveOrderChangeValue(ours): striking its target first instead of second.
    Value MoveOrderChange(StackRef ours) const {
        const uint32_t v = S(b_, ours).aiTarget;
        if (!v) return 0;
        const StackRef enemy = DecodeAiTarget(v);
        if (enemy.Null()) return H3_REFUSED;
        const Value ourValue = ExchangeEffect(b_, p_, ours, enemy, 0, a_.difficulty, c_);
        const Value enemyValue = ExchangeEffect(b_, p_, enemy, ours, 0, a_.difficulty, c_);
        if (!ourValue || !enemyValue) return H3_REFUSED;
        return *ourValue + *enemyValue;
    }

    // type_AI_spellcaster::getSpeedValue GOG 0x439550.
    // getSpeedValue(ours, increase, duration).
    Value Speed(StackRef ours, int32_t increase, int32_t duration) const {
        const BattleStack& o = S(b_, ours);
        if (!o.aiTarget) return 0;
        if (a_.winLikely) return 0;
        int32_t turns = duration;
        if (Done(o)) turns = duration - 1;
        if (turns == 0) return 0;
        int32_t value = 0;
        const int32_t oldSpeed = StackSpeed(o);
        const int32_t newSpeed = o.startSpeed + increase;
        const std::optional<int32_t> oldT = AiTargetTime(b_, ours, c_);
        const std::optional<int32_t> newT = AiTargetTimeAt(b_, ours, newSpeed, c_);
        if (!oldT || !newT) return H3_REFUSED;
        int32_t oldTime = *oldT;
        const int32_t newTime = *newT;
        if (newTime > p_.roundsLeft) return 0;
        if (newTime == 1) {
            const StackRef target = DecodeAiTarget(o.aiTarget);
            if (target.Null()) return H3_REFUSED;
            const int32_t speed = StackSpeed(S(b_, target));
            if (speed >= oldSpeed && speed < newSpeed) {
                const Value v = MoveOrderChange(ours);
                if (!v) return H3_REFUSED;
                value = *v < 0 ? 0 : *v;
            }
        }
        if (newTime < oldTime) {
            if (oldTime > p_.roundsLeft + 1) oldTime = p_.roundsLeft + 1;
            const Value total = Total(ours);
            if (!total) return H3_REFUSED;
            value += (p_.roundsLeft - newTime + 1) * *total / p_.roundsLeft -
                     (p_.roundsLeft - oldTime + 1) * *total / p_.roundsLeft;
        }
        return value;
    }

    // type_AI_spellcaster::getProtectionValue GOG 0x4396e0 (ours, schools, level, duration, amount).
    Value Protection(StackRef ours, uint32_t school, int32_t level, int32_t duration, int32_t amount) const {
        if (!CanCastSpells(b_, a_.enemySide, true, c_)) return 0;
        if (a_.winLikely) return 0;
        const BattleStack& o = S(b_, ours);
        if (o.info.flags & kClone) return 0;
        const game::HeroState* hero = a_.enemyHero;
        if (!hero) return H3_REFUSED;
        const int32_t power = b_.spellPower[size_t(a_.enemySide)];
        int32_t value = 0;
        const std::optional<bool> ranged = Shoots(ours);
        if (!ranged) return H3_REFUSED;
        const int32_t ourHits = StackHitPoints(o, false);
        const int32_t* group =
            b_.hasArmyGroup[size_t(a_.enemySide)] ? b_.armyGroupTypes[size_t(a_.enemySide)].data() : nullptr;
        for (int32_t i = 0; i < Raw(SpellId::Stone); ++i) {  // the hero spells
            const game::SpellInfo& sp = (*c_.spells)[size_t(i)];
            if (!(school & sp.school)) continue;
            if (!(sp.flags & kSpellDamage)) continue;
            if (!(sp.flags & kSpellBattle)) continue;
            if (sp.level > level) continue;
            if (!hero->availableSpells[size_t(i)]) continue;
            const std::optional<bool> valid = ValidSpellTarget(b_, i, a_.enemySide, ours, true, c_, 0);
            if (!valid) return H3_REFUSED;
            if (!*valid) continue;
            const std::optional<int32_t> mastery = adv::SpellExpertise(*hero, i, b_.field.specialTerrain, *c_.tables);
            if (!mastery) return H3_REFUSED;
            const std::optional<int32_t> cost = adv::SpellCost(*hero, i, group, b_.field.specialTerrain, *c_.tables);
            if (!cost) return H3_REFUSED;
            if (*cost > hero->spellPoints) continue;
            const std::optional<int32_t> effect = MasteryEffect(c_, i, *mastery);
            if (!effect) return H3_REFUSED;
            const Value d = SpellDamageOnTarget(*effect + sp.power * power, i, a_.ourHero, &o, c_);
            if (!d) return H3_REFUSED;
            int32_t damage = *d;
            if (damage == 0) continue;
            const int32_t reduction = damage * amount / 100;
            if (damage > ourHits) damage = ourHits;
            if (reduction >= damage) continue;
            const std::optional<double> chance = CastWorkChance(b_, i, a_.enemySide, ours, false, true, c_, 0);
            if (!chance) return H3_REFUSED;
            const int32_t blocked = Ftol(*chance * double(float(damage - reduction)));
            const Value loss = Loss(ours, *ranged, blocked, false);
            if (!loss) return H3_REFUSED;
            if (*loss > value) value = *loss;
        }
        return Ftol(double(value) * Duration(duration, Done(o)));
    }

    // The member getEnchantmentFunction GOG 0x43b690 picks for the spell, called on the target.
    Value Enchant(StackRef t, const SpellChoice& caster) const {
        if (caster.spell < 0 || size_t(caster.spell) >= c_.spells->size()) return H3_REFUSED;
        // A mastery past expert reads effect[] on (Bonus); a word the original reads from a heap pointer: refused.
        if (!MasteryEffect(c_, caster.spell, caster.mastery)) return H3_REFUSED;
        switch (caster.spell) {
        case kSpAge: return Age(t);
        case kSpAirShield: return AirShield(t, caster);
        case kSpMagicMirror: return Backlash(t, caster);
        case kSpBless: return Bless(t, caster);
        case kSpBlind:
        case kSpParalyze: return Blind(t, caster);
        case kSpBloodlust: return Bloodlust(t, caster);
        case kSpClone: return CloneValue(t);
        case kSpCounterstrike: return Counterstrike(t, caster);
        case kSpCurse: return Curse(t, caster);
        case kSpDisruptingRay: return DisruptingRay(t, caster);
        case Raw(SpellId::MagicArrow): case Raw(SpellId::IceBolt): case Raw(SpellId::LightningBolt):
        case Raw(SpellId::Implosion): case Raw(SpellId::TitansLightningBolt):
            return AiDamageSpellValue(b_, a_, t, caster, c_);
        case kSpDisease: return Disease(t, caster);
        case kSpForgetfulness: return Forgetfulness(t, caster);
        case kSpFortune: return Fortune(t, caster);
        case kSpFireShield: return FireShieldValue(t, caster);
        case kSpFrenzy: return Frenzy(t, caster);
        case kSpMirth: return Mirth(t, caster);
        case kSpMisfortune: return Misfortune(t, caster);
        case kSpSlow: return Slow(t, caster);
        case kSpPoison: return Poison(t);
        case kSpPrayer: return Prayer(t, caster);
        case kSpPrecision: return Precision(t, caster);
        case kSpProtectAir: return AirProtection(t, caster);
        case kSpProtectEarth: return EarthProtection(t, caster);
        case kSpProtectFire: return FireProtection(t, caster);
        case kSpProtectWater: return WaterProtection(t, caster);
        case kSpShield: return ShieldValue(t, caster);
        case kSpSlayer: return Slayer(t, caster);
        case kSpSorrow: return Sorrow(t, caster);
        case kSpHaste: return Haste(t, caster);
        case kSpStoneSkin: return ToughSkin(t, caster);
        case kSpWeakness: return Weakness(t, caster);
        case kSpAntiMagic: return AntiMagic(t, caster);
        case kSpDispel: return Dispel(t);
        case kSpCure: return Cure(t, caster);
        case kSpBerserk: return Berserk(t);
        case kSpHypnotize: return Hypnotize(t, caster);
        default: return Unimplemented();  // Binding and every spell without a valuation
        }
    }

    // type_AI_spellcaster::getHasteValue GOG 0x4396b0: getSpeedValue by the caster's bonus.
    Value Haste(StackRef ours, const SpellChoice& caster) const {
        return Speed(ours, Bonus(c_, caster.spell, caster.mastery), caster.duration);
    }
    // type_AI_spellcaster::getToughSkinValue GOG 0x438d90: Stone Skin's bonus at the caster's mastery.
    Value ToughSkin(StackRef ours, const SpellChoice& caster) const {
        return DefenseSkill(ours, caster.duration, Bonus(c_, kSpStoneSkin, caster.mastery));
    }
    // type_AI_spellcaster::getBacklashValue GOG 0x439de0 (Magic Mirror): every school up to level 5, the blocked share
    // (50 - bonus) * 2. Its copy of the stack (army testArmy) is unused.
    Value Backlash(StackRef ours, const SpellChoice& caster) const {
        return Protection(ours, kSchoolAll, kTopSpellLevel, caster.duration,
                          (50 - Bonus(c_, caster.spell, caster.mastery)) * 2);
    }
    // type_AI_spellcaster::getAirProtectionValue GOG 0x4399a0 (Protection from Air's own bonus row).
    Value AirProtection(StackRef ours, const SpellChoice& caster) const {
        return Protection(ours, kSchoolAir, kTopSpellLevel, caster.duration, Bonus(c_, kSpProtectAir, caster.mastery));
    }
    // type_AI_spellcaster::getFireProtectionValue GOG 0x4399d0 (Protection from Fire's own bonus row).
    Value FireProtection(StackRef ours, const SpellChoice& caster) const {
        return Protection(ours, kSchoolFire, kTopSpellLevel, caster.duration,
                          Bonus(c_, kSpProtectFire, caster.mastery));
    }
    // type_AI_spellcaster::getEarthProtectionValue GOG 0x439a00 (the caster's spell row: getMasteryValue).
    Value EarthProtection(StackRef ours, const SpellChoice& caster) const {
        return Protection(ours, kSchoolEarth, kTopSpellLevel, caster.duration, Bonus(c_, caster.spell, caster.mastery));
    }
    // type_AI_spellcaster::getWaterProtectionValue GOG 0x439a40 (the caster's spell row: getMasteryValue).
    Value WaterProtection(StackRef ours, const SpellChoice& caster) const {
        return Protection(ours, kSchoolWater, kTopSpellLevel, caster.duration, Bonus(c_, caster.spell, caster.mastery));
    }
    // type_AI_spellcaster::getDispelValue GOG 0x439bc0: getCancelValue on a copy of the stack, every spell.
    Value Dispel(StackRef ours) const { return CancelOnCopy(ours, false); }
    // type_AI_spellcaster::unimplemented GOG 0x43b680: the valuation of the spells without one.
    Value Unimplemented() const { return 0; }

private:
    // getCancelValue on a copy of the stack (getDispelValue, getCureValue, getAntimagicValue): the copy is not in the
    // combat manager's arrays, so the model puts it in slot 20 of a scratch battle (no stack points at it, as no
    // pointer equals the original's local copy); the search marks it leaves are the real ones.
    Value CancelOnCopy(StackRef orig, bool badOnly) const {
        const int side = orig.side;
        if (side < 0 || side > 1 || b_.stackCount[size_t(side)] >= kStacksPerSide) return H3_REFUSED;
        Battle scratch = b_;
        const StackRef copy{int8_t(side), int8_t(kStacksPerSide - 1)};
        scratch.At(copy) = b_.At(orig);
        scratch.Links(copy) = b_.Links(orig);
        const Value v = Cancel(scratch, copy, badOnly);
        b_.availableLeft = scratch.availableLeft;
        b_.availableRight = scratch.availableRight;
        return v;
    }

    // type_AI_spellcaster::getCancelValue GOG 0x439a80.
    // getCancelValue(current, badSpellsOnly): each spell on the stack (10..80; bad ones only, or all but Poison)
    // cancelled in turn, valued at its level, power and duration without resistance: by the enemy's caster when a
    // bad spell is on our side or a good one on theirs, else less by ours.
    Value Cancel(Battle& sb, StackRef current, bool badOnly) const {
        int32_t value = 0;
        for (int32_t spell = Raw(SpellId::QuickSand); spell < kSpellSlots; ++spell) {
            const int32_t duration = sb.At(current).spellDuration[spell];
            if (duration == 0) continue;
            const int32_t karma = (*c_.spells)[size_t(spell)].target;
            if (badOnly) {
                if (karma >= 0) continue;
            } else if (spell == kSpPoison) {
                continue;
            }
            SpellChoice caster;
            caster.spell = spell;
            caster.mastery = sb.At(current).spellLevel[spell];
            caster.power = duration;
            caster.duration = duration;
            caster.checkResistance = 0;
            if (!CancelIndividualSpell(sb, current, spell)) return H3_REFUSED;
            // Hypnotize's addAura on the copy would leave the copy's address in a real unicorn's lists.
            const StackLinks& l = sb.Links(current);
            if (spell == kSpHypnotize && (!l.auraSources.empty() || !l.auraTargets.empty())) return H3_REFUSED;
            const bool ours = sb.At(current).side == a_.side;
            const bool bad = karma < 0;
            Value v;
            if (bad == ours) {
                if (!a_.enemyCaster) return H3_REFUSED;
                v = Valuer(sb, s_, *a_.enemyCaster, k_, c_).Enchant(current, caster);
            } else {
                v = Valuer(sb, s_, a_, k_, c_).Enchant(current, caster);
            }
            if (!v) return H3_REFUSED;
            value = bad == ours ? value + *v : value - *v;
        }
        return value;
    }

    // type_AI_spellcaster::getCureValue GOG 0x439c30.
    Value Cure(StackRef ours, const SpellChoice& caster) const {
        const Value cancelled = CancelOnCopy(ours, true);
        if (!cancelled) return H3_REFUSED;
        int32_t value = *cancelled;
        const BattleStack& o = S(b_, ours);
        const int32_t mastery = Bonus(c_, caster.spell, caster.mastery);
        const int32_t damage = o.healthLost;
        int32_t healed = std::min(mastery + (*c_.spells)[size_t(kSpCure)].power * caster.power, damage);
        if (a_.winLikely && o.healthLost + o.aiExpectedDamage < o.info.hitPoints) healed = 0;
        if (healed > 0) {
            const std::optional<bool> ranged = Shoots(ours);
            if (!ranged) return H3_REFUSED;
            const std::optional<double> unit =
                UnitCombatValue(b_, ours, p_.lowestAttack, p_.lowestDefense, *ranged, c_);
            if (!unit) return H3_REFUSED;
            value = Ftol(*unit * healed / o.info.hitPoints + value);
        }
        return value;
    }

    // type_AI_spellcaster::getAntimagicValue GOG 0x439d40.
    Value AntiMagic(StackRef ours, const SpellChoice& caster) const {
        const Value cancelled = CancelOnCopy(ours, false);
        if (!cancelled) return H3_REFUSED;
        const Value protection =
            Protection(ours, kSchoolAll, Bonus(c_, kSpAntiMagic, caster.mastery), caster.duration, 0);
        if (!protection) return H3_REFUSED;
        return *cancelled + *protection;
    }

    // type_AI_spellcaster::getTraitorValue GOG 0x43a340.
    // getTraitorValue(enemy, target): the enemy striking the target (not one of ours), both losses.
    Value Traitor(StackRef enemy, StackRef target) const {
        const std::optional<bool> ranged = Shoots(enemy);
        if (!ranged) return H3_REFUSED;
        if (S(b_, target).side == a_.side) return 0;
        int32_t enemyHits = StackHitPoints(S(b_, enemy), false);
        int32_t enemyDamage = enemyHits;
        int32_t targetHits = StackHitPoints(S(b_, target), false);
        int32_t targetDamage = targetHits;
        if (!SimulateAttack(b_, p_, enemy, enemyHits, target, targetHits, *ranged, 0, a_.difficulty, c_))
            return H3_REFUSED;
        enemyDamage -= enemyHits;
        targetDamage -= targetHits;
        const Value v = Loss(enemy, *ranged, enemyDamage, p_.killsOnly != 0);
        const Value w = Loss(target, *ranged, targetDamage, p_.killsOnly != 0);
        if (!v || !w) return H3_REFUSED;
        return *v + *w;
    }

    // army::getBerserkTargets: the nearest stacks of both sides (by hex distance for a shooter, else by the search
    // cost to a valid move) but immobilized ones, itself and arrow towers.
    std::optional<std::vector<StackRef>> BerserkTargets(StackRef self) const {
        // Inlined here: army::getBerserkTargets GOG 0x445490 (a copy over the AI's search).
        std::vector<StackRef> armies;
        const std::optional<bool> shoots = Shoots(self);
        if (!shoots) return H3_REFUSED;
        if (!*shoots && !SeedCombatPosition(b_, s_, self, -1, kNoReachLimit, false, -1, k_, c_)) return H3_REFUSED;
        int32_t closest = 0;
        for (int side = 0; side < kSides; ++side) {
            if (b_.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
            for (int32_t i = 0; i < b_.stackCount[size_t(side)]; ++i) {
                const StackRef t{int8_t(side), int8_t(i)};
                const BattleStack& target = S(b_, t);
                if (target.info.flags & kStackGone) continue;
                if (t == self) continue;
                if (target.type == kArrowTower) continue;
                int32_t value;
                if (*shoots) {
                    value = mod::HdPlusBehind() ? HdPlusStackDistance(S(b_, self), target)  // HD+'s LoHook 0x445305
                                                : HexDistance(S(b_, self).position, target.position);
                } else {
                    if (target.position < 0 || target.position >= kHexCount) return H3_REFUSED;
                    if (!b_.availableLeft[size_t(target.position)]) continue;
                    value = s_.cells[size_t(target.position)].cost;
                }
                if (!armies.empty() && value > closest) continue;
                if (value < closest) armies.clear();
                armies.push_back(t);
                closest = value;
            }
        }
        return armies;
    }

    // type_AI_spellcaster::getBerserkValue GOG 0x43a400.
    Value Berserk(StackRef enemy) const {
        if (a_.winLikely) return 0;
        const std::optional<std::vector<StackRef>> targets = BerserkTargets(enemy);
        if (!targets) return H3_REFUSED;
        if (targets->empty()) return 0;
        int32_t total = 0;
        for (const StackRef t : *targets) {
            const Value v = Traitor(enemy, t);
            if (!v) return H3_REFUSED;
            total += *v;
        }
        return int32_t(uint32_t(total) / uint32_t(targets->size()));  // long / size_t: an unsigned division
    }

    // type_AI_spellcaster::getHypnotizeValue GOG 0x43a500.
    Value Hypnotize(StackRef enemy, const SpellChoice& caster) const {
        const BattleStack& e = S(b_, enemy);
        if (a_.winLikely || CannotAttack(e)) return 0;
        const std::optional<int32_t> byMastery = MasteryAt(c_.constants->hypnotizeTurns, caster.mastery);
        if (!byMastery) return H3_REFUSED;
        int32_t total = 0;
        int32_t turns = std::min(*byMastery, p_.roundsLeft);
        if (Done(e)) --turns;
        if (turns == 0) return 0;
        if (!SeedCombatPosition(b_, s_, enemy, a_.side, e.info.speed * turns, false, -1, k_, c_)) return H3_REFUSED;
        const int32_t count = b_.stackCount[size_t(a_.enemySide)];
        if (count > kStacksPerSide) return H3_REFUSED;
        for (int32_t i = 0; i < count; ++i) {
            const StackRef row{int8_t(a_.enemySide), int8_t(i)};
            if (row == enemy) continue;
            const BattleStack& r = S(b_, row);
            if (r.info.flags & kStackGone) continue;
            // m_cells[m_gridIndex].m_validMove (+0x4a): an arrow tower's pseudo-hex (251, 254, 255) reads past the
            // cells, a byte of the stacks' array (AI-10, Diff_CombatTargeted's sieges).
            if (r.position < 0 || r.position >= kHexCount) {
                constexpr uint32_t kCellValidMove = 0x4a;
                const std::optional<uint8_t> valid = OffGridCellByte(b_, r.position, kCellValidMove);
                if (!valid) return H3_REFUSED;
                if (!*valid) continue;
            } else if (!b_.availableLeft[size_t(r.position)]) {
                continue;
            }
            const Value v = Traitor(enemy, row);
            if (!v) return H3_REFUSED;
            total = std::max(*v, total);
        }
        return total;
    }

    // type_AI_spellcaster::getAgeValue GOG 0x4373f0.
    Value Age(StackRef enemy) const {
        if (a_.winLikely) return 0;
        const Value total = Total(enemy);
        if (!total) return H3_REFUSED;
        return *total / 3;
    }

    // type_AI_spellcaster::getBlessValue GOG 0x437430.
    Value Bless(StackRef ours, const SpellChoice& caster) const {
        const std::optional<TargetTime> t = Target(b_, ours, c_);
        if (!t) return H3_REFUSED;
        if (t->target.Null() || t->time > 1) return 0;
        const BattleStack& o = S(b_, ours);
        const double average = AverageDamage(o);
        const int32_t blessed = Bonus(c_, kSpBless, caster.mastery) + o.info.damageHigh;
        return AttackBoost(ours, t->target, caster.duration, double(blessed) / average);
    }

    // type_AI_spellcaster::getFrenzyValue GOG 0x4375d0 (match 98.98: a scratch slot of the division only, re/notes/decomp_ai_game.md).
    Value Frenzy(StackRef ours, const SpellChoice& caster) const {
        const std::optional<TargetTime> t = Target(b_, ours, c_);
        if (!t) return H3_REFUSED;
        if (t->target.Null() || t->time > 1) return 0;
        const std::optional<bool> ranged = Shoots(ours);
        if (!ranged) return H3_REFUSED;
        int32_t ourHits = StackHitPoints(S(b_, ours), false);
        int32_t enemyHits = StackHitPoints(S(b_, t->target), false);
        const Value oldDamage = AiAttackDamage(b_, ours, ourHits, t->target, *ranged, 0, c_);
        if (!oldDamage) return H3_REFUSED;
        if (!SimulateAttack(b_, p_, ours, ourHits, t->target, enemyHits, *ranged, 0, a_.difficulty, c_))
            return H3_REFUSED;
        if (ourHits == 0) return 0;
        const Value nd = AiAttackDamage(b_, ours, ourHits, t->target, *ranged, 0, c_);
        if (!nd) return H3_REFUSED;
        int32_t newDamage = *nd;
        if (*ranged && (S(b_, ours).info.flags & kDoubleAttack)) newDamage /= 2;
        const double increase = double(newDamage + *oldDamage) / double(*oldDamage);
        return AttackBoost(ours, t->target, caster.duration, increase);
    }

    // type_AI_spellcaster::getBloodLustValue GOG 0x438100.
    Value Bloodlust(StackRef ours, const SpellChoice& caster) const {
        const std::optional<bool> ranged = Shoots(ours);
        if (!ranged) return H3_REFUSED;
        if (*ranged) return 0;
        const std::optional<TargetTime> t = Target(b_, ours, c_);
        if (!t) return H3_REFUSED;
        if (t->target.Null() || t->time > 1) return 0;
        return AttackSkill(ours, t->target, caster.duration, Bonus(c_, kSpBloodlust, caster.mastery));
    }

    // type_AI_spellcaster::getMirthValue GOG 0x438170.
    Value Mirth(StackRef ours, const SpellChoice& caster) const {
        const BattleStack& o = S(b_, ours);
        if (o.info.flags & kNoMorale) return 0;
        const double effect = AiValueOfMorale(Limit3(o.morale), Bonus(c_, kSpMirth, caster.mastery));
        if (effect == 0.0) return 0;
        const double scale = Duration(caster.duration, Done(o));
        const Value total = Total(ours);
        if (!total) return H3_REFUSED;
        return Ftol(double(*total) * scale * effect);
    }

    // type_AI_spellcaster::getSorrowValue GOG 0x4382c0.
    Value Sorrow(StackRef enemy, const SpellChoice& caster) const {
        const BattleStack& e = S(b_, enemy);
        if (e.info.flags & kNoMorale) return 0;
        if (!EnemyCanAttack(a_, e)) return 0;
        if (p_.killsOnly) return 0;
        if (a_.winLikely) return 0;
        double effect = -AiValueOfMorale(Limit3(e.morale), -Bonus(c_, kSpSorrow, caster.mastery));
        if (effect == 0.0) return 0;
        if (caster.checkResistance) {
            const std::optional<double> chance = Chance(kSpSorrow, enemy);
            if (!chance) return H3_REFUSED;
            effect = effect * *chance;
        }
        const double scale = Duration(caster.duration, Done(e));
        const Value total = Total(enemy);
        if (!total) return H3_REFUSED;
        return Ftol(double(*total) * scale * effect);
    }

    // type_AI_spellcaster::getFortuneValue GOG 0x438490.
    Value Fortune(StackRef ours, const SpellChoice& caster) const {
        const std::optional<TargetTime> t = Target(b_, ours, c_);
        if (!t) return H3_REFUSED;
        if (t->target.Null() || t->time > 1) return 0;
        int32_t bonus = Bonus(c_, kSpFortune, caster.mastery);
        const int32_t luck = S(b_, ours).luck;
        const std::optional<bool> ranged = Shoots(ours);
        if (!ranged) return H3_REFUSED;
        const Value d = Average(ours, t->target, *ranged, false);
        if (!d) return H3_REFUSED;
        const int32_t damage = *d;
        int32_t strikes = 0, value = 0;
        if (luck >= kLuckMoraleCap) return 0;
        if (bonus + luck <= -kLuckMoraleCap) return 0;
        if (bonus + luck > kLuckMoraleCap) bonus = kLuckMoraleCap - luck;
        if (luck < 0) {
            strikes = bonus + luck > 0 ? -luck : bonus;
            const Value v = AttackBoost(ours, t->target, damage / 2, caster.duration, 2.0);
            if (!v) return H3_REFUSED;
            value = *v * strikes / kLuckDie;
        }
        if (bonus + luck > 0) {
            strikes = luck < 0 ? bonus + luck : bonus;
            const Value v = AttackBoost(ours, t->target, damage, caster.duration, 2.0);
            if (!v) return H3_REFUSED;
            value += *v * strikes / kLuckDie;
        }
        return value;
    }

    // type_AI_spellcaster::getDiseaseValue GOG 0x438a10.
    Value Disease(StackRef enemy, const SpellChoice& caster) const {
        if (!EnemyCanAttack(a_, S(b_, enemy))) return 0;
        if (p_.killsOnly) return 0;
        const Value t = Total(enemy);
        if (!t) return H3_REFUSED;
        const double total = double(*t);
        const int32_t value = Ftol((total - total * 0.9) * double(caster.duration));
        return Resisted(kSpWeakness, enemy, caster, value);
    }

    // type_AI_spellcaster::getPrayerValue GOG 0x438ac0.
    Value Prayer(StackRef ours, const SpellChoice& caster) const {
        const int32_t bonus = Bonus(c_, kSpPrayer, caster.mastery);
        const Value defense = DefenseSkill(ours, caster.duration, bonus);
        if (!defense) return H3_REFUSED;
        const Value speed = Speed(ours, bonus, caster.duration);
        if (!speed) return H3_REFUSED;
        int32_t value = *defense + *speed;
        const std::optional<TargetTime> t = Target(b_, ours, c_);
        if (!t) return H3_REFUSED;
        if (!t->target.Null() && t->time == 1) {
            const Value attack = AttackSkill(ours, t->target, caster.duration, bonus);
            if (!attack) return H3_REFUSED;
            value += *attack;
        }
        return value;
    }

    // type_AI_spellcaster::getPrecisionValue GOG 0x438b50.
    Value Precision(StackRef ours, const SpellChoice& caster) const {
        const std::optional<bool> ranged = Shoots(ours);
        if (!ranged) return H3_REFUSED;
        if (!*ranged) return 0;
        const std::optional<TargetTime> t = Target(b_, ours, c_);
        if (!t) return H3_REFUSED;
        if (t->target.Null() || t->time > 1) return 0;
        return AttackSkill(ours, t->target, caster.duration, Bonus(c_, kSpPrecision, caster.mastery));
    }

    // type_AI_spellcaster::getAirShieldValue GOG 0x438bc0.
    // Air Shield (the shots) and Shield (the melee): the share of the damage the spell takes off.
    Value AirShield(StackRef ours, const SpellChoice& caster) const {
        const BattleStack& o = S(b_, ours);
        const AiEnemyData* shots = Entry(a_.attacks, o, &a_.worstEnemies);
        const AiEnemyData* melee = Entry(a_.meleeEnemies, o, &a_.attacks);
        if (!shots || !melee) return H3_REFUSED;
        if (!shots->enemy) return 0;
        const StackRef enemy = DecodeAiTarget(shots->enemy);
        if (enemy.Null()) return H3_REFUSED;
        const int32_t m = melee->totalDamage, r = shots->totalDamage;
        const double increase =
            double(r + m) / double(r * Bonus(c_, kSpAirShield, caster.mastery) / kPercentMax + m);
        return DefenseBoost(ours, enemy, caster.duration, increase);
    }

    // type_AI_spellcaster::getShieldValue GOG 0x438c60.
    Value ShieldValue(StackRef ours, const SpellChoice& caster) const {
        const BattleStack& o = S(b_, ours);
        const AiEnemyData* melee = Entry(a_.meleeEnemies, o, &a_.attacks);
        const AiEnemyData* shots = Entry(a_.attacks, o, &a_.worstEnemies);
        if (!shots || !melee) return H3_REFUSED;
        if (!melee->enemy) return 0;
        const StackRef enemy = DecodeAiTarget(melee->enemy);
        if (enemy.Null()) return H3_REFUSED;
        const int32_t r = shots->totalDamage, m = melee->totalDamage;
        const double increase = double(m + r) / double(m * Bonus(c_, kSpShield, caster.mastery) / kPercentMax + r);
        return DefenseBoost(ours, enemy, caster.duration, increase);
    }

    // type_AI_spellcaster::getSlayerValue GOG 0x438d00.
    Value Slayer(StackRef ours, const SpellChoice& caster) const {
        const std::optional<TargetTime> t = Target(b_, ours, c_);
        if (!t) return H3_REFUSED;
        if (t->target.Null() || t->time > 1) return 0;
        const uint32_t flags = S(b_, t->target).info.flags;
        if ((flags & kKing1) || ((flags & kKing2) && caster.mastery >= Raw(SecondarySkillLevel::Advanced)) ||
            ((flags & kKing3) && caster.mastery >= Raw(SecondarySkillLevel::Expert)))
            return AttackSkill(ours, t->target, caster.duration, Bonus(c_, kSpSlayer, caster.mastery));
        return 0;
    }

    // type_AI_spellcaster::getDisruptiveRayValue GOG 0x438dc0.
    Value DisruptingRay(StackRef enemy, const SpellChoice& caster) const {
        if (p_.killsOnly) return 0;
        const int32_t count = b_.stackCount[size_t(a_.side)];
        if (count > kStacksPerSide) return H3_REFUSED;
        int32_t i = 0;
        for (; i < count; ++i)
            if (b_.stacks[size_t(a_.side)][size_t(i)].aiTarget == EncodeAiTarget(enemy)) break;
        if (i == count) return 0;
        const int32_t bonus = Bonus(c_, kSpDisruptingRay, caster.mastery);
        const Value t = Total(enemy);
        if (!t) return H3_REFUSED;
        const double total = double(*t);
        const int32_t value = Ftol(total - total * std::sqrt(1.0 - double(bonus) * 0.05));
        return Resisted(kSpDisruptingRay, enemy, caster, value);
    }

    // type_AI_spellcaster::getWeaknessValue GOG 0x438ed0.
    Value Weakness(StackRef enemy, const SpellChoice& caster) const {
        const BattleStack& e = S(b_, enemy);
        if (!EnemyCanAttack(a_, e) || p_.killsOnly) return 0;
        const std::optional<TargetTime> t = Target(b_, enemy, c_);
        if (!t) return H3_REFUSED;
        if (t->target.Null() || t->time > 1) return 0;
        const int32_t capped = std::min(Bonus(c_, kSpWeakness, caster.mastery), e.info.attack);
        return AttackSkill(enemy, t->target, caster.duration, capped);
    }

    // type_AI_spellcaster::getMisfortuneValue GOG 0x438f60.
    Value Misfortune(StackRef enemy, const SpellChoice& caster) const {
        const BattleStack& e = S(b_, enemy);
        if (!EnemyCanAttack(a_, e)) return 0;
        if (p_.killsOnly) return 0;
        double effect = -AiValueOfLuck(Limit3(e.luck), -Bonus(c_, kSpMisfortune, caster.mastery));
        if (effect == 0.0) return 0;
        if (caster.checkResistance) {
            const std::optional<double> chance = Chance(kSpMisfortune, enemy);
            if (!chance) return H3_REFUSED;
            effect = effect * *chance;
        }
        const double scale = Duration(caster.duration, Done(e));
        const Value total = Total(enemy);
        if (!total) return H3_REFUSED;
        return Ftol(double(*total) * scale * effect);
    }

    // type_AI_spellcaster::getBlindValue GOG 0x439100.
    // Blind and Paralyze (both read Blind's row and chance).
    Value Blind(StackRef enemy, const SpellChoice& caster) const {
        const BattleStack& e = S(b_, enemy);
        if (!EnemyCanAttack(a_, e)) return 0;
        if (a_.winLikely) return 0;
        const Value total = Total(enemy);
        if (!total) return H3_REFUSED;
        int32_t value = *total;
        if (value >= p_.awakeEnemyValue) {
            const int32_t bonus = Bonus(c_, kSpBlind, caster.mastery);
            value = Ftol((0.5 - std::sqrt(double(bonus) / 400.0)) * double(value));
        } else {
            value = Ftol(double(value) * Duration(caster.duration, Done(e)));
        }
        return Resisted(kSpBlind, enemy, caster, value);
    }

    // type_AI_spellcaster::getMuckAndMireValue GOG 0x439270.
    // getMuckAndMireValue (Slow).
    Value Slow(StackRef enemy, const SpellChoice& caster) const {
        const BattleStack& e = S(b_, enemy);
        if (!e.aiTarget) return 0;
        if (a_.winLikely) return 0;
        const std::optional<int32_t> tm = AiTargetTime(b_, enemy, c_);
        if (!tm) return H3_REFUSED;
        const int32_t time = *tm;
        if (time > p_.roundsLeft) return 0;
        int32_t turns = caster.duration;
        if (Done(e)) --turns;
        if (turns == 0) return 0;
        int32_t value = 0;
        const int32_t speed = StackSpeed(e);
        int32_t newSpeed = Bonus(c_, kSpSlow, caster.mastery) * speed / kPercentMax;
        if (newSpeed < 1) newSpeed = 1;
        if (time == 1) {
            const int32_t count = b_.stackCount[size_t(a_.side)];
            if (count > kStacksPerSide) return H3_REFUSED;
            for (int32_t j = 0; j < count; ++j) {
                const StackRef our{int8_t(a_.side), int8_t(j)};
                const BattleStack& o = S(b_, our);
                if (o.aiTarget != EncodeAiTarget(enemy) || CannotAttack(o)) continue;
                if (StackSpeed(o) > speed) continue;
                if (StackSpeed(o) <= newSpeed) continue;
                const Value effect = MoveOrderChange(our);
                if (!effect) return H3_REFUSED;
                if (*effect > value) value = *effect;
            }
        }
        const std::optional<bool> ranged = Shoots(enemy);
        if (!ranged) return H3_REFUSED;
        if (!*ranged) {
            const std::optional<int32_t> nt = AiTargetTimeAt(b_, enemy, newSpeed, c_);
            if (!nt) return H3_REFUSED;
            int32_t newTime = *nt - time;
            if (newTime > turns) newTime = turns;
            if (newTime > 0) {
                const Value t = Total(enemy);
                if (!t) return H3_REFUSED;
                const int32_t total = *t;
                newTime += time;
                if (newTime > p_.roundsLeft + 1) newTime = p_.roundsLeft + 1;
                value += (p_.roundsLeft - time + 1) * total / p_.roundsLeft -
                         (p_.roundsLeft - newTime + 1) * total / p_.roundsLeft;
            }
        }
        if (caster.checkResistance) {
            const std::optional<double> chance = Chance(kSpSlow, enemy);
            if (!chance) return H3_REFUSED;
            value = Ftol(*chance * double(float(value)));
        }
        return value;
    }

    // type_AI_spellcaster::getPoisonValue GOG 0x439500.
    Value Poison(StackRef enemy) const {
        if (a_.winLikely) return 0;
        const BattleStack& e = S(b_, enemy);
        const int32_t damage = (e.info.hitPoints - e.healthLost) / 2;
        const std::optional<bool> ranged = Shoots(enemy);
        if (!ranged) return H3_REFUSED;
        return Loss(enemy, *ranged, damage, p_.killsOnly != 0);
    }

    // type_AI_spellcaster::getCounterstrokeValue GOG 0x439e80.
    Value Counterstrike(StackRef ours, const SpellChoice& caster) const {
        const BattleStack& o = S(b_, ours);
        int32_t mult = 1;
        if (o.type == kGriffin) mult = 2;
        if (o.type == kRoyalGriffin) return 0;
        if (a_.winLikely) return 0;
        const int32_t bonus = Bonus(c_, kSpCounterstrike, caster.mastery);
        const AiEnemyData* melee = Entry(a_.meleeEnemies, o, &a_.attacks);
        if (!melee) return H3_REFUSED;
        const int32_t extra = std::min(melee->count - mult, bonus);
        if (extra <= 0) return 0;
        if (!melee->enemy) return 0;
        const StackRef target = DecodeAiTarget(melee->enemy);
        if (target.Null()) return H3_REFUSED;
        const BattleStack& t = S(b_, target);
        int32_t ourHits = StackHitPoints(o, false);
        const Value back = AverageDamageAgainst(t, o, false, t.count, true, 0, c_);
        if (!back) return H3_REFUSED;
        ourHits -= *back;
        if (ourHits <= 0) return 0;
        const int32_t enemyHits = StackHitPoints(t, false);
        const Value td = AverageDamageAgainst(o, t, false, o.count, true, 0, c_);
        const Value nd = AiAttackDamage(b_, ours, ourHits, target, false, 0, c_);
        if (!td || !nd) return H3_REFUSED;
        int32_t totalDamage = *td, newDamage = *nd;
        if (newDamage > enemyHits) newDamage = enemyHits;
        totalDamage += newDamage * mult;
        if ((o.info.flags & kDoubleAttack) && !(o.info.flags & kShooter)) totalDamage += newDamage;
        const int32_t combined = newDamage * extra + totalDamage;
        return AttackBoost(ours, target, caster.duration, double(combined) / double(totalDamage));
    }

    // type_AI_spellcaster::getFireShieldValue GOG 0x43a110.
    Value FireShieldValue(StackRef ours, const SpellChoice& caster) const {
        if (a_.winLikely) return 0;
        const BattleStack& o = S(b_, ours);
        const AiEnemyData* melee = Entry(a_.meleeEnemies, o, &a_.attacks);
        if (!melee) return H3_REFUSED;
        const int32_t count = melee->count;
        int32_t amount = Bonus(c_, caster.spell, caster.mastery);
        if (o.type == kEfreetSultan) amount -= kSultanFireShieldPercent;
        if (amount <= 0) return 0;
        if (!melee->enemy) return 0;
        const StackRef target = DecodeAiTarget(melee->enemy);
        if (target.Null()) return H3_REFUSED;
        const BattleStack& t = S(b_, target);
        if (t.info.flags & kFireImmunity) return 0;
        const Value r = AverageDamageAgainst(t, o, false, t.count, true, 0, c_);
        if (!r) return H3_REFUSED;
        int32_t reflected = *r * amount / kPercentMax;
        reflected = std::min(reflected, StackHitPoints(o, false));
        const Value oldDamage = AverageDamageAgainst(o, t, false, o.count, true, 0, c_);
        if (!oldDamage) return H3_REFUSED;
        const int32_t combined = count * reflected + *oldDamage;
        return AttackBoost(ours, target, caster.duration, double(combined) / double(*oldDamage));
    }

    // type_AI_spellcaster::getCloneValue GOG 0x43b2e0.
    Value CloneValue(StackRef ours) const {
        if (a_.winLikely || Done(S(b_, ours))) return 0;
        const std::optional<TargetTime> t = Target(b_, ours, c_);
        if (!t) return H3_REFUSED;
        if (t->target.Null() || t->time > 1) return 0;
        const std::optional<bool> ranged = Shoots(ours);
        if (!ranged) return H3_REFUSED;
        const Value damage = Average(ours, t->target, *ranged, true);
        const std::optional<bool> targetRanged = Shoots(t->target);
        if (!damage || !targetRanged) return H3_REFUSED;
        return Loss(t->target, *targetRanged, *damage, p_.killsOnly != 0);
    }

    // type_AI_spellcaster::getCurseValue GOG 0x43b370.
    Value Curse(StackRef enemy, const SpellChoice& caster) const {
        const BattleStack& e = S(b_, enemy);
        if (!EnemyCanAttack(a_, e) || p_.killsOnly || a_.winLikely) return 0;
        const Value total = Total(enemy);
        if (!total) return H3_REFUSED;
        int32_t value = *total;
        const double oldAverage = AverageDamage(e);
        double newAverage = double(e.info.damageLow - Bonus(c_, kSpCurse, caster.mastery));
        if (newAverage < 1.0) newAverage = 1.0;
        const double decrease = newAverage / oldAverage;
        value = Ftol(double(value) - std::sqrt(decrease) * double(value));
        value = Ftol(double(value) * Duration(caster.duration, Done(e)));
        return Resisted(kSpCurse, enemy, caster, value);
    }

    // type_AI_spellcaster::getForgetfulnessValue GOG 0x43b500.
    Value Forgetfulness(StackRef enemy, const SpellChoice& caster) const {
        const std::optional<bool> ranged = Shoots(enemy);
        if (!ranged) return H3_REFUSED;
        const BattleStack& e = S(b_, enemy);
        if (!*ranged) return 0;
        if ((e.info.flags & kClone) || p_.killsOnly || a_.winLikely) return 0;
        const std::optional<double> shooting = UnitCombatValue(b_, enemy, p_.lowestAttack, p_.lowestDefense, true, c_);
        const std::optional<double> melee = UnitCombatValue(b_, enemy, p_.lowestAttack, p_.lowestDefense, false, c_);
        if (!shooting || !melee) return H3_REFUSED;
        const double damage = *shooting - *melee;
        const double hits = double(StackHitPoints(e, false));
        int32_t value = Ftol(hits * damage / double(e.info.hitPoints));
        value = Ftol(double(value) * Duration(caster.duration, Done(e)));
        return Resisted(kSpForgetfulness, enemy, caster, value);
    }

    Battle& b_;
    CombatSearch& s_;
    const AiSpellcaster& a_;
    const PathConstants& k_;
    const CombatContext& c_;
    const AiParams& p_;
};

}  // namespace

int32_t DefenseBoostGain(double scale, int32_t total, double increase) {
    // GOG 0x4388e7..0x4388f9: fsqrt, fsub 1.0, fmul total, fmul scale (AI-1: the order rounds differently).
    return Ftol((std::sqrt(increase) - 1.0) * double(total) * scale);
}

std::optional<int32_t> AiEnchantValue(Battle& b, CombatSearch& s, const AiSpellcaster& a, StackRef target,
                                      const SpellChoice& caster, const PathConstants& k, const CombatContext& c) {
    return Valuer(b, s, a, k, c).Enchant(target, caster);
}

std::optional<bool> ConsiderSingleEnchantment(Battle& b, CombatSearch& s, const AiSpellcaster& a, SpellChoice& choice,
                                              int32_t group, const PathConstants& k, const CombatContext& c) {
    // SoD_SP loaded (HiHook 0x43a2c0, handler 0x10004f90): Clone is not considered when the side to move has no slot
    // for the clone - its first 20 slots all hold a stack and none is a gone clone (count 0, flags 0x600000). The
    // original is skipped (nothing considered); a free slot or a gone clone first: the original runs.
    if (choice.spell == kSpClone && mod::SodSpLoaded()) {
        const int32_t side = b.currentActiveSide;
        if (side < 0 || side > 1) return H3_REFUSED;
        const auto& stacks = b.stacks[size_t(side)];
        constexpr uint32_t kGoneClone = 0x600000;
        constexpr int32_t kScanned = 20;
        if (stacks[0].type != -1) {
            for (int32_t i = 0;;) {
                if (stacks[size_t(i)].count == 0 && (stacks[size_t(i)].info.flags & kGoneClone) == kGoneClone) break;
                if (++i >= kScanned) {
                    mod::NoteChange("SoD_SP loaded: Clone without a slot");
                    return true;
                }
                if (stacks[size_t(i)].type == -1) break;
            }
        }
    }
    if (group < 0 || group > 1 || b.stackCount[size_t(group)] > kStacksPerSide) return H3_REFUSED;
    StackRef best;
    for (int32_t i = 0; i < b.stackCount[size_t(group)]; ++i) {
        const StackRef t{int8_t(group), int8_t(i)};
        if (CannotAttack(b.At(t))) continue;
        const std::optional<bool> valid = ValidSpellTarget(b, choice.spell, a.side, t, true, c, a.isCreatureSpell != 0);
        if (!valid) return H3_REFUSED;
        if (!*valid) continue;
        if (b.At(t).spellDuration[choice.spell]) continue;
        const std::optional<int32_t> v = Valuer(b, s, a, k, c).Enchant(t, choice);
        if (!v) return H3_REFUSED;
        int32_t value = *v;
        const BattleStack& target = b.At(t);
        if (target.spellDuration[kSpMagicMirror] && group != a.side && value > 0 && choice.spell != kSpDispel)
            value = (50 - MagicMirrorChance(target, c)) * value * 2 / kPercentMax;
        if (value > choice.value) {
            best = t;
            choice.value = value;
            choice.target = target.position;
        }
    }
    if (best.Null()) return true;
    if (group == a.side) {
        const bool current = best.side == b.currentMonSide && best.index == b.currentMonIndex;
        choice.castNow =
            uint8_t(current || IsLastAction(b, a) || ((*c.spells)[size_t(choice.spell)].flags & kSpellDefensive));
    } else {
        const std::optional<bool> now = ShouldAttackNow(b, a, best, c);
        if (!now) return H3_REFUSED;
        choice.castNow = uint8_t(*now);
    }
    if (choice.spell == kSpHaste) choice.castNow = 1;
    return true;
}

std::optional<bool> ConsiderEnchantment(Battle& b, CombatSearch& s, const AiSpellcaster& a, SpellChoice& choice,
                                        int32_t group, const PathConstants& k, const CombatContext& c) {
    if (choice.spell < 0 || size_t(choice.spell) >= c.spells->size()) return H3_REFUSED;
    if (SingleTarget((*c.spells)[size_t(choice.spell)], choice.mastery))
        return ConsiderSingleEnchantment(b, s, a, choice, group, k, c);
    if (group < 0 || group > 1 || b.stackCount[size_t(group)] > kStacksPerSide) return H3_REFUSED;
    int32_t value = 0;
    for (int32_t i = 0; i < b.stackCount[size_t(group)]; ++i) {
        const StackRef t{int8_t(group), int8_t(i)};
        if (CannotAttack(b.At(t))) continue;
        if (b.At(t).spellDuration[choice.spell]) continue;
        const std::optional<bool> valid = ValidSpellTarget(b, choice.spell, a.side, t, true, c, a.isCreatureSpell != 0);
        if (!valid) return H3_REFUSED;
        if (*valid) {
            const std::optional<int32_t> v = Valuer(b, s, a, k, c).Enchant(t, choice);
            if (!v) return H3_REFUSED;
            value += *v;
        }
    }
    choice.castNow = 1;
    choice.value = value;
    return true;
}

int32_t MagicMirrorChance(const BattleStack& s, const CombatContext& c) {
    int32_t effect = 0;
    if (s.spellDuration[kSpMagicMirror] > 0) effect = s.magicMirror;
    if (s.type == kFaerieDragon) {
        const int32_t innate = (*c.spells)[size_t(kSpMagicMirror)].effect[0];
        return effect < innate ? innate : effect;
    }
    return effect;
}

std::optional<int32_t> AiProtectionValue(Battle& b, CombatSearch& s, const AiSpellcaster& a, StackRef ours,
                                         uint32_t school, int32_t level, int32_t duration, int32_t amount,
                                         const PathConstants& k, const CombatContext& c) {
    return Valuer(b, s, a, k, c).Protection(ours, school, level, duration, amount);
}

}  // namespace h3::combat
