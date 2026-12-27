// The creatures' spells in the melee AI: chooseSpellAction with chooseResurrectAction, chooseCreatureSpell and
// chooseFaerieDragonSpellTarget, and army::canCastSpell (see ai_melee.h).
#include <memory>
#include "h3/core/refusal.h"

#include "h3/combat/ai_melee.h"
#include "h3/combat/ai_spell_value.h"
#include "h3/combat/ai_spellcaster.h"
#include "h3/combat/ai_values.h"
#include "h3/combat/battle_loop.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/next_army.h"
#include "h3/combat/spell_effects.h"
#include "h3/core/crt.h"

namespace h3::combat {

namespace {

constexpr int32_t kArchangel = Raw(CreatureId::Archangel), kPitLord = Raw(CreatureId::PitLord),
                  kMasterGenie = Raw(CreatureId::MasterGenie), kOgreMage = Raw(CreatureId::OgreMage),
                  kFaerieDragon = Raw(CreatureId::FaerieDragon);
constexpr int32_t kIceElemental = Raw(CreatureId::IceElemental), kMagmaElemental = Raw(CreatureId::MagmaElemental),
                  kStormElemental = Raw(CreatureId::StormElemental),
                  kEnergyElemental = Raw(CreatureId::EnergyElemental);
constexpr int32_t kDemon = Raw(CreatureId::Demon), kArrowTower = Raw(CreatureId::ArrowTower),
                  kResurrection = Raw(SpellId::Resurrection);
constexpr int32_t kProtectionFromAir = Raw(SpellId::ProtectionFromAir),
                  kProtectionFromFire = Raw(SpellId::ProtectionFromFire),
                  kProtectionFromWater = Raw(SpellId::ProtectionFromWater),
                  kProtectionFromEarth = Raw(SpellId::ProtectionFromEarth), kBloodlust = Raw(SpellId::Bloodlust);
constexpr int32_t kCreatureSpellSkipPercent = 30;  // with a good action already found, skip the spell this often
constexpr int32_t kFaerieDragonPower = 5;  // the faerie dragon's spell power: count * 5

bool OnGrid(int32_t hex) { return hex >= 0 && hex < kHexCount; }

// army::getResurrectionSize GOG 0x447330 (target): the archangel min(count * 100 / the target's hit points, the lost
// creatures); the pit lord min(the target's starting life, count * 50) / the demon's hit points, at most the starting
// count.
std::optional<int32_t> ResurrectionSize(const BattleStack& caster, const BattleStack& t, const CombatContext& c) {
    if (caster.type == kArchangel) {
        const int32_t missing = t.startCount - t.count;
        if (t.info.hitPoints == 0) return H3_REFUSED;
        const int32_t raised = caster.count * 100 / t.info.hitPoints;
        return raised < missing ? raised : missing;
    }
    const int32_t life = t.info.hitPoints * t.startCount;
    const int32_t demonHp = (*c.creatures)[size_t(kDemon)].hitPoints;
    if (demonHp == 0) return H3_REFUSED;
    const int32_t raised = (life < caster.count * 50 ? life : caster.count * 50) / demonHp;
    return raised < t.startCount ? raised : t.startCount;
}

// The resurrection target at a hex: the pit lord's corpse, else Resurrection's target (creature spell).
std::optional<StackRef> RaiseTarget(const Battle& b, const BattleStack& caster, int32_t side, int32_t hex,
                                    const CombatContext& c) {
    if (caster.type == kPitLord) return DemonicResurrectionTarget(b, side, hex);
    return ResurrectionTarget(b, kResurrection, side, hex, 1, c);
}

// combatManager::validSpellTargetArmy(spell, side, target, first, creature spell).
std::optional<bool> ValidOn(const Battle& b, int32_t spell, int32_t side, StackRef t, const CombatContext& c) {
    const std::optional<double> chance = CastWorkChance(b, spell, side, t, false, true, c, 1);
    if (!chance) return H3_REFUSED;
    return *chance > 0.0;
}

std::optional<bool> ChooseResurrectAction(Battle& b, StackRef us, int32_t& bestValue, const AiParams& p,
                                          const CombatContext& c) {
    const BattleStack& cur = b.At(us);
    if (!((cur.type == kArchangel || cur.type == kPitLord) && cur.info.spellCharges > 0)) return false;
    const int32_t group = p.ourGroup;
    if (group < 0 || group > 1 || b.stackCount[size_t(group)] > kStacksPerSide) return H3_REFUSED;
    // The model's scratch demon needs the side's last slot free: only the Pit Lord's arm (R-3).
    if (cur.type == kPitLord && b.stackCount[size_t(group)] > kStacksPerSide - 1) return H3_REFUSED;
    // The pit lord's scratch army of one demon (army::initialize(DEMON, 1, hero, side, 0, 0)) values the raise; it lives
    // outside the battle: the model puts it in the side's unused last slot for the valuation.
    std::optional<double> demonValue;
    if (cur.type == kPitLord) {
        BattleStack& slot = b.stacks[size_t(group)][size_t(kStacksPerSide - 1)];
        const BattleStack saved = slot;
        ConstructStack(slot);  // army::army GOG 0x43d250 (the local demonArmy)
        InitCleanStack(slot, c.now);
        const std::optional<bool> ok = InitializeStack(slot, kDemon, 1, b.field.heroes[size_t(group)], group, 0, 0,
                                                       c.now, c);
        if (ok) demonValue = UnitCombatValue(b, StackRef{int8_t(group), int8_t(kStacksPerSide - 1)}, p.lowestAttack,
                                             p.lowestDefense, false, c);
        slot = saved;
        if (!ok || !demonValue) return H3_REFUSED;
    }
    int32_t bestHex = -1;
    for (int32_t i = b.stackCount[size_t(group)]; i-- > 0;) {
        const StackRef tr{int8_t(group), int8_t(i)};
        if (tr == us) continue;
        const BattleStack& t = b.At(tr);
        if (t.type == kArrowTower) continue;
        int32_t hex = t.position;
        std::optional<StackRef> found = RaiseTarget(b, cur, group, hex, c);
        if (!found) return H3_REFUSED;
        if (*found != tr) {
            if (!(t.info.flags & kDoubleWide)) continue;
            hex = SecondHex(t);
            found = RaiseTarget(b, cur, group, hex, c);
            if (!found) return H3_REFUSED;
            if (*found != tr) continue;
        }
        if (cur.type == kPitLord && !(t.info.flags & kStackGone)) continue;
        const std::optional<int32_t> size = ResurrectionSize(cur, t, c);
        if (!size) return H3_REFUSED;
        if (*size == 0) continue;
        int32_t value;
        if (cur.type == kPitLord) {
            value = Ftol(*demonValue * double(*size));
        } else {
            const std::optional<bool> shoots = CanShoot(b, tr, StackRef{}, c);
            if (!shoots) return H3_REFUSED;
            const std::optional<double> v = UnitCombatValue(b, tr, p.lowestAttack, p.lowestDefense, *shoots, c);
            if (!v) return H3_REFUSED;
            value = Ftol(*v * double(*size));
        }
        if (p.awakeFriendlyValue > p.awakeEnemyValue && p.roundsLeft <= 1) value = int32_t(uint32_t(value) * 2u);
        if (value > bestValue) {
            bestValue = value;
            bestHex = hex;
        }
    }
    if (bestHex < 0) return false;
    b.nextActionGridIndex = bestHex;
    b.nextAction = Raw(BattleAction::MonsterSpell);
    return true;
}

std::optional<bool> ChooseCreatureSpell(Battle& b, CombatSearch& s, StackRef us, int32_t& bestValue, const AiParams& p,
                                        int32_t difficulty, const PathConstants& k, const CombatContext& c,
                                        Random& rng) {
    const int32_t side = p.ourGroup;
    if (side < 0 || side > 1 || b.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
    const std::optional<int32_t> ourValue = StackCombatValue(b, us, p.lowestAttack, p.lowestDefense, c);
    if (!ourValue) return H3_REFUSED;
    std::optional<std::unique_ptr<AiSpellcaster>> caster = MakeAiSpellcaster(b, s, side, true, difficulty, k, c, rng);
    if (!caster) return H3_REFUSED;
    if (bestValue != 0 && rng.Range(1, kPercentMax) <= kCreatureSpellSkipPercent) return false;
    const int32_t type = b.At(us).type;
    int32_t bestHex = -1;
    for (int32_t i = b.stackCount[size_t(side)]; i-- > 0;) {
        const StackRef tr{int8_t(side), int8_t(i)};
        if (tr == us) continue;
        const BattleStack& t = b.At(tr);
        if (t.type == kArrowTower) continue;
        const std::optional<bool> can = CreatureCanCastAt(b, us, t.position, c);
        if (!can) return H3_REFUSED;
        if (!*can) continue;
        if (bestValue > 0) {
            const std::optional<int32_t> theirs = StackCombatValue(b, tr, p.lowestAttack, p.lowestDefense, c);
            if (!theirs) return H3_REFUSED;
            if (*ourValue > *theirs) continue;
        }
        const std::optional<int32_t> value = type == kMasterGenie ? CaliphValue(b, s, **caster, tr, k, c)
                                                                  : OgreMageValue(b, s, **caster, tr, k, c);
        if (!value) return H3_REFUSED;
        if (*value <= 0 || *value <= bestValue) continue;
        bestValue = *value;
        bestHex = t.position;
    }
    if (bestHex < 0) return false;
    b.nextAction = Raw(BattleAction::MonsterSpell);
    b.nextActionGridIndex = bestHex;
    return true;
}

std::optional<bool> ChooseFaerieDragonTarget(Battle& b, CombatSearch& s, StackRef us, int32_t& bestValue,
                                             const AiParams& p, int32_t difficulty, const PathConstants& k,
                                             const CombatContext& c, Random& rng) {
    std::optional<std::unique_ptr<AiSpellcaster>> caster =
        MakeAiSpellcaster(b, s, p.ourGroup, true, difficulty, k, c, rng);
    if (!caster) return H3_REFUSED;
    const BattleStack& cur = b.At(us);
    int32_t bestHex = -1;
    for (int32_t hex = 0; hex < kHexCount; ++hex) {
        if (hex % kHexColumns == 0 || hex % kHexColumns == kHexColumns - 1) continue;
        const std::optional<int32_t> value =
            FaerieDragonSpellValue(b, **caster, hex, cur.count * kFaerieDragonPower, cur.faerieDragonSpell, c);
        if (!value) return H3_REFUSED;
        if (*value <= 0) continue;
        if (bestHex >= 0 && *value <= bestValue) continue;
        bestValue = *value;
        bestHex = hex;
    }
    if (bestHex < 0) return false;
    b.nextAction = Raw(BattleAction::MonsterSpell);
    b.nextActionGridIndex = bestHex;
    return true;
}

}  // namespace

std::optional<int32_t> GetResurrectionSize(const BattleStack& caster, const BattleStack& target, const CombatContext& c) {
    return ResurrectionSize(caster, target, c);
}

std::optional<bool> CreatureCanCastAt(const Battle& b, StackRef self, int32_t hex, const CombatContext& c) {
    const BattleStack& a = b.At(self);
    if (a.info.spellCharges == 0) return false;
    const int32_t side = ControllingSide(a);
    if (side < 0 || side > 1) return H3_REFUSED;
    if (!CanCastSpells(b, side, false, c)) return false;
    if (!OnGrid(hex)) return false;
    const StackRef target = CellStack(b, hex);
    if (target.Bad()) return H3_REFUSED;
    // Inlined here: combatManager::validSpellTargetArmy GOG 0x5a3c80 (ValidOn: CastWorkChance above zero)
    auto valid = [&](int32_t spell) -> std::optional<bool> {
        if (target.Null()) return false;
        return ValidOn(b, spell, side, target, c);
    };
    switch (a.type) {
    case kArchangel:
    case kPitLord: {  // canCastResurrect(hex)
        if (a.info.spellCharges <= 0) return false;
        const std::optional<StackRef> t = RaiseTarget(b, a, side, hex, c);
        if (!t) return H3_REFUSED;
        if (t->Null()) return false;
        const std::optional<int32_t> size = ResurrectionSize(a, b.At(*t), c);
        if (!size) return H3_REFUSED;
        return *size > 0;
    }
    case kMasterGenie: {  // getValidCaliphSpells(target) > 0
        if (target.Null()) return false;
        for (int32_t sp = Raw(SpellId::QuickSand); sp < Raw(SpellId::Stone); ++sp) {  // the combat spells
            if (!((*c.spells)[size_t(sp)].flags & kSpellCaliph)) continue;
            const std::optional<bool> useful = CreatureSpellUseful(b, sp, target, c);
            if (!useful) return H3_REFUSED;
            if (*useful) return true;
        }
        return false;
    }
    case kFaerieDragon: return valid(a.faerieDragonSpell);
    case kStormElemental: return valid(kProtectionFromAir);
    case kIceElemental: return valid(kProtectionFromWater);
    case kEnergyElemental: return valid(kProtectionFromFire);
    case kMagmaElemental: return valid(kProtectionFromEarth);
    case kOgreMage: return valid(kBloodlust);
    default: return false;
    }
}

std::optional<bool> ChooseSpellAction(Battle& b, CombatSearch& s, StackRef us, int32_t& bestValue, const AiParams& p,
                                      int32_t difficulty, const PathConstants& k, const CombatContext& c, Random& rng) {
    if (b.tacticsPhase) return false;
    if (!CanCastSpells(b, p.ourGroup, false, c)) return false;
    const BattleStack& cur = b.At(us);
    if (cur.info.spellCharges == 0) return false;
    switch (cur.type) {
    case kArchangel:
    case kPitLord: return ChooseResurrectAction(b, us, bestValue, p, c);
    case kMasterGenie:
    case kOgreMage: return ChooseCreatureSpell(b, s, us, bestValue, p, difficulty, k, c, rng);
    case kFaerieDragon: return ChooseFaerieDragonTarget(b, s, us, bestValue, p, difficulty, k, c, rng);
    default: return false;
    }
}

}  // namespace h3::combat
