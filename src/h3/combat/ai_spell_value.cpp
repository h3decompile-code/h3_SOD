#include "h3/combat/ai_spell_value.h"
#include "h3/core/refusal.h"

#include <cmath>

#include "h3/adv/hero_magic.h"
#include "h3/combat/ai_order.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/damage.h"
#include "h3/combat/spell_effects.h"
#include "h3/game/hero_level.h"
#include "h3/mod/options.h"

namespace h3::combat {

namespace {

// g_spellValueCurve (GOG 0x640398): per row the cast-count curve, the ratio threshold, the slope and the intercept.
struct CurveRow {
    double castCurve, threshold, slope, intercept;
};
constexpr int32_t kCurveRows = 14;
constexpr CurveRow kCurve[kCurveRows] = {
    {0.0, 4.8, 0.0, 4.0},       {0.83, 1.557, 0.5, 1.6},    {1.53, 0.752, 0.987, 0.842}, {2.11, 0.433, 1.452, 0.492},
    {2.59, 0.275, 1.888, 0.303}, {2.99, 0.186, 2.291, 0.192}, {3.33, 0.131, 2.657, 0.124}, {3.6, 0.095, 2.986, 0.081},
    {3.84, 0.071, 3.277, 0.053}, {4.03, 0.054, 3.353, 0.035}, {4.19, 0.041, 3.755, 0.023}, {4.33, 0.032, 3.947, 0.016},
    {4.44, 0.025, 4.112, 0.01},  {4.53, 0.0, 4.53, 0.0},
};
constexpr int kSpellbook = Raw(ArtifactId::Spellbook), kOrbOfInhibition = Raw(ArtifactId::OrbOfInhibition),
              kRecantersCloak = Raw(ArtifactId::RecantersCloak), kTitansBolt = Raw(SpellId::TitansLightningBolt);
constexpr int32_t kPrimarySkillCap = 99;        // spell power and knowledge count up to 99
constexpr int32_t kManaPerKnowledge = 10;       // spell points per knowledge point
constexpr int32_t kEnchantmentRounds = 7;       // an enchantment's value counts at most 7 rounds
constexpr int32_t kRecantersCloakMaxLevel = 2;  // Recanter's Cloak: spells above level 2 cannot be cast

bool Wears(const game::HeroState& h, int artifact, const CombatContext& c) {
    return game::WearsArtifact(h, artifact, *c.tables);
}

// The maximum spell points: trunc((1 + intelligence) * 10 * knowledge), knowledge clamped to 1..99.
std::optional<int32_t> MaxMana(const game::HeroState& h, const CombatContext& c) {
    const int8_t kn = h.primarySkill[Raw(PrimarySkill::Knowledge)];
    const int32_t knowledge = kn > kPrimarySkillCap ? kPrimarySkillCap : (kn <= 0 ? 1 : kn);
    const std::optional<double> factor = game::IntelligencePower(h, *c.tables);
    if (!factor) return H3_REFUSED;
    return int32_t(int64_t(std::trunc(*factor * double(float(knowledge * kManaPerKnowledge)))));
}

// akCreatureTypeTraits[type].aiValue unchecked (UI round 22: the exe's row past the table); the callers checked the
// hero's army types' rows first (MakeSpellValue's stack value loop).
int32_t AiValueOf(int32_t type, const CombatContext& c) { return CreatureStatsAt(c, type).value_or(CreatureStats{}).aiValue; }

// type_spellvalue::getDamageSpellValue GOG 0x5270e0.
std::optional<int32_t> DamageSpellValue(const SpellValue& v, int32_t spell, int32_t mastery, int32_t times,
                                        int32_t combatValue, const CombatContext& c) {
    const game::SpellInfo& sp = (*c.spells)[size_t(spell)];
    const std::optional<int32_t> aiValue = MasteryAiValue(c, spell, mastery);
    if (!aiValue) return H3_REFUSED;
    int32_t damage = *aiValue * (v.power + mastery);
    if (spell == kTitansBolt) damage = sp.effect[0];
    const std::optional<int32_t> modified = SorceryDamage(*v.hero, spell, damage, nullptr, c);
    if (!modified) return H3_REFUSED;
    double ratio = double(*modified * 10);
    ratio /= double(combatValue);
    if (times >= kCurveRows) times = kCurveRows - 1;
    int32_t row = 0;
    while (row < kCurveRows - 1 && ratio < kCurve[row].threshold) ++row;
    const double byRatio = ratio * kCurve[row].slope + kCurve[row].intercept;
    const double byCount = ratio * kCurve[times].castCurve;
    if (byRatio > byCount) return Ftol(double(combatValue) * byCount);
    return Ftol(double(combatValue) * byRatio);
}

// type_spellvalue::getMassDamageSpellValue GOG 0x5271c0.
std::optional<int32_t> MassDamageSpellValue(const SpellValue& v, int32_t spell, int32_t mastery, int32_t times,
                                            const CombatContext& c) {
    int32_t total = 0;
    for (int i = 0; i < kHeroArmySlots; ++i) {
        const int32_t type = v.hero->armyTypes[i];
        if (type == -1) continue;
        const std::optional<CreatureStats> row = CreatureStatsAt(c, type);  // the exe's row past the table (UI round 22)
        const std::optional<float> work = SpellWorkChanceOf(spell, type, v.hero, nullptr, c);
        if (!row || !work) return H3_REFUSED;
        const double chance = double(*work);
        total = Ftol(double(row->aiValue) * double(v.hero->armyCounts[i]) * (1.0 - chance) + double(total));
    }
    if (total == 0) return 0;
    const std::optional<int32_t> d = DamageSpellValue(v, spell, mastery, times, total, c);
    if (!d) return H3_REFUSED;
    const int32_t value = total - v.stackValue + *d;
    return value < 0 ? 0 : value;
}

// type_spellvalue::getEnchantmentValue GOG 0x527290.
std::optional<int32_t> EnchantmentValue(const SpellValue& v, int32_t spell, int32_t mastery, int32_t times,
                                        const CombatContext& c) {
    const game::SpellInfo& sp = (*c.spells)[size_t(spell)];
    const std::optional<int32_t> aiValue = MasteryAiValue(c, spell, mastery);  // read in the loop
    const bool coversWholeArmy = !SingleTarget(sp, mastery);
    int32_t totalDuration = v.duration * times;
    if (coversWholeArmy) {
        times = int32_t(v.list.size());
        if (totalDuration > kEnchantmentRounds) totalDuration = kEnchantmentRounds;
    } else if (totalDuration < kEnchantmentRounds) {
        times = 1;
    } else {
        times = totalDuration / kEnchantmentRounds;
        if (times > v.duration) times = v.duration;
        totalDuration = kEnchantmentRounds;
    }
    int32_t total = 0;
    for (int32_t i = 0; i < int32_t(v.list.size()) && i < times; ++i) {
        if (sp.target > 0 && SpellWorkChance(spell, v.list[size_t(i)].type, v.hero, nullptr, c) == 0.0f) continue;
        if (!aiValue) return H3_REFUSED;
        total += *aiValue * v.list[size_t(i)].value * totalDuration;
    }
    return total / 700;
}

int32_t SummoningValue(const SpellValue& v, int32_t damage, int32_t times) {
    double damageRatio = double(damage * 10);
    damageRatio /= double(v.stackValue);
    if (damageRatio > 0.9) damageRatio = 0.9;
    if (times >= kCurveRows) times = kCurveRows - 1;
    double limit = damageRatio * kCurve[times].castCurve;
    if (limit > 3.9) limit = 3.9;
    return Ftol(double(v.stackValue) * limit);
}

}  // namespace

std::optional<SpellValue> MakeSpellValue(const game::HeroState& hero, int32_t magicTerrain, const CombatContext& c) {
    // Inlined here: armyGroup::getAIValue GOG 0x44ac80 (the army loop below)
    SpellValue v;
    v.hero = &hero;
    v.magicTerrain = magicTerrain;
    if (!Wears(hero, kSpellbook, c) || Wears(hero, kOrbOfInhibition, c)) return v;
    for (int i = 0; i < kHeroArmySlots; ++i) {
        const int32_t type = hero.armyTypes[i];
        if (type == -1) continue;
        const std::optional<CreatureStats> row = CreatureStatsAt(c, type);  // the exe's row past the table (UI round 22)
        if (!row) return H3_REFUSED;
        v.stackValue = int32_t(uint32_t(v.stackValue) + uint32_t(row->aiValue) * uint32_t(hero.armyCounts[i]));
    }
    v.stackValue = mod::QcOverflowArmyValue(v.stackValue);  // a real call of the exe (SoD_SP's QCoverflow)
    const int8_t p = hero.primarySkill[Raw(PrimarySkill::SpellPower)];
    v.power = p > kPrimarySkillCap ? kPrimarySkillCap : p > 0 ? p : 1;
    v.duration = v.power + SpellDurationBonus(hero, c);
    const std::optional<int32_t> mana = MaxMana(hero, c);
    if (!mana) return H3_REFUSED;
    v.mana = *mana;
    for (int i = 0; i < kHeroArmySlots; ++i) {
        CreatureValue cv;
        cv.type = hero.armyTypes[i];
        if (cv.type == -1) continue;
        cv.amount = int16_t(hero.armyCounts[i]);
        cv.value = AiValueOf(cv.type, c) * cv.amount;
        v.list.push_back(cv);
    }
    Vc6Sort(v.list, [](const CreatureValue& a, const CreatureValue& b) { return a.value > b.value; });
    return v;
}

std::optional<int32_t> RawSpellValue(const SpellValue& v, int32_t spell, const CombatContext& c) {
    // Inlined here: hero::getSpecialTerrain GOG 0x4e4fa0 (v.magicTerrain, read when the type_spellvalue was made)
    const game::SpellInfo& sp = (*c.spells)[size_t(spell)];
    const std::optional<int32_t> mastery = adv::SpellExpertise(*v.hero, spell, v.magicTerrain, *c.tables);
    const std::optional<int32_t> cost = adv::SpellCost(*v.hero, spell, nullptr, -1, *c.tables);
    if (!mastery || !cost) return H3_REFUSED;
    if (*cost > v.mana) return 0;
    const int32_t times = *cost > 0 ? v.mana / *cost : 1000;
    switch (sp.flags & kSpellValueClassMask) {
    case kSpellValueDamage:
        return DamageSpellValue(v, spell, *mastery, times, v.stackValue, c);
    case kSpellValueDamageOnce:
        return DamageSpellValue(v, spell, *mastery, 1, v.stackValue, c);
    case kSpellValueMassDamage:
        return MassDamageSpellValue(v, spell, *mastery, times, c);
    case kSpellValueEnchantment:
        return EnchantmentValue(v, spell, *mastery, times, c);
    case kSpellValueSummoning: {
        const std::optional<int32_t> aiValue = MasteryAiValue(c, spell, *mastery);
        if (!aiValue) return H3_REFUSED;
        return SummoningValue(v, *aiValue * (v.power + *mastery), times);
    }
    case kSpellValueSpecial: {
        const std::optional<int32_t> aiValue = MasteryAiValue(c, spell, *mastery);
        if (!aiValue) return H3_REFUSED;
        return Ftol((std::sqrt(double(times)) * 0.001 + 0.009) * double(*aiValue * v.stackValue));
    }
    default:
        return 1;
    }
}

std::optional<int32_t> BestSpellValue(const SpellValue& v, uint32_t bits, const CombatContext& c) {
    const bool capped = Wears(*v.hero, kRecantersCloak, c);
    if (v.power == 0) return 0;
    int32_t best = 0;
    for (int32_t spell = 0; spell < Raw(SpellId::Stone); ++spell) {  // the hero spells
        if (!v.hero->availableSpells[spell]) continue;
        const game::SpellInfo& sp = (*c.spells)[size_t(spell)];
        if (!(sp.flags & bits)) continue;
        if (capped && sp.level > kRecantersCloakMaxLevel) continue;
        const std::optional<int32_t> value = RawSpellValue(v, spell, c);
        if (!value) return H3_REFUSED;
        if (*value > best) best = *value;
    }
    return best;
}

std::optional<int32_t> SchoolValue(const game::HeroState& hero, int skill, int32_t magicTerrain, const CombatContext& c) {
    std::optional<SpellValue> v = MakeSpellValue(hero, magicTerrain, c);
    if (!v) return H3_REFUSED;
    const std::optional<int32_t> base = BestSpellValue(*v, kSpellValueClassMask, c);
    if (!base) return H3_REFUSED;
    game::HeroState raised = hero;
    const int8_t level = hero.secSkill[skill];
    raised.secSkill[skill] = level == 0 ? int8_t(Raw(SecondarySkillLevel::Expert)) : int8_t(level + 1);
    v->hero = &raised;
    const std::optional<int32_t> up = BestSpellValue(*v, kSpellValueClassMask, c);
    if (!up) return H3_REFUSED;
    return *up - *base;
}

}  // namespace h3::combat
