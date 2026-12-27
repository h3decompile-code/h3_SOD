#include "h3/combat/spell_effects.h"
#include "h3/core/refusal.h"

#include <cstring>

#include "h3/adv/hero_magic.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/damage.h"
#include "h3/game/hero_level.h"

namespace h3::combat {

namespace {

bool Wears(const game::HeroState& h, ArtifactId artifact, const CombatContext& c) {
    return game::WearsArtifact(h, Raw(artifact), *c.tables);
}

bool Has(const BattleStack& s, int spell) { return s.spellDuration[spell] != 0; }

// The first battle spell (Quicksand): spells 0..9 are the adventure map's.
constexpr int32_t kFirstCombatSpell = Raw(SpellId::QuickSand);
// The duration of the spells that last until removed (Disrupting Ray, Berserk, Bind).
constexpr int32_t kLastingDuration = 0xff;

bool ValidRef(StackRef r) { return r.side >= 0 && r.side <= 1 && r.index >= 0 && r.index < kStacksPerSide; }

// Hit points recomputed from the base (army::cancelIndividualSpell 0x4b and setSpellInfluence 0x47/0x4b):
// ftol(float(base) * factor (* 0.5 while aging) + 0.95f) with x87 double rounding; the top creature's lost health
// is capped at hit points - 1.
void RecomputeHitPoints(BattleStack& s) {
    double v = double(float(s.baseHitPoints)) * double(s.hitPointsFactor);
    if (s.spellDuration[kSpellAging] != 0) v = v * double(kAgingFactor);
    s.info.hitPoints = Ftol(v + double(kHealthRound));
    const int32_t top = s.info.hitPoints - 1;
    if (top < s.healthLost) s.healthLost = top;
}

void EraseFirstQueued(BattleStack& s, int32_t spell) {
    for (auto it = s.spellQueue.begin(); it != s.spellQueue.end(); ++it)
        if (*it == spell) {
            s.spellQueue.erase(it);
            return;
        }
}

}  // namespace

void AdjustHitPoints(BattleStack& s) { RecomputeHitPoints(s); }

void PoisonStep(BattleStack& s) {
    const double f = double(s.hitPointsFactor) - double(kPoisonStep);
    s.hitPointsFactor = float(!(f >= kPoisonFloor) ? kPoisonFloor : f);
    RecomputeHitPoints(s);
}

int32_t WalkTime(const BattleStack& s) {
    int32_t v;
    std::memcpy(&v, s.creatureAnimation + (0x158 - 0x110), sizeof v);
    return v;
}

void SetWalkTime(BattleStack& s, int32_t v) { std::memcpy(s.creatureAnimation + (0x158 - 0x110), &v, sizeof v); }

// army::cancelIndividualSpell 0x444230 (0x444ab0).
bool CancelIndividualSpell(Battle& b, StackRef self, int32_t spell) {
    if (!ValidRef(self) || spell < 0 || spell >= kSpellSlots) return false;
    BattleStack& s = b.At(self);
    if (s.spellDuration[spell] < 1 || spell == Raw(SpellId::DisruptingRay)) return true;
    --s.activeSpellCount;
    s.spellDuration[spell] = 0;
    StackLinks& l = b.Links(self);
    switch (spell) {
    case kSpellWeakness:
        s.info.attack += s.weakness;
        break;
    case Raw(SpellId::StoneSkin):
        s.info.defence -= s.stoneSkin;
        break;
    case Raw(SpellId::Prayer):
        s.info.attack -= s.prayer;
        s.info.defence -= s.prayer;
        if (!(s.info.flags & kSiegeWeapon)) s.info.speed -= s.prayer;
        break;
    case kSpellHaste:
        if (!(s.info.flags & kSiegeWeapon)) {
            s.info.speed -= s.hasteEffect;
            SetWalkTime(s, s.unk68);
        }
        break;
    case kSpellSlow:
        SetWalkTime(s, s.unk68);
        break;
    case kSpellHypnotize:
        // The aura links are rebuilt from the stack's (now real) side.
        for (size_t k = l.auraSources.size(); k-- > 0;) {
            if (!ValidRef(l.auraSources[k])) return false;
            EraseLink(b.Links(l.auraSources[k]).auraTargets, self);
        }
        l.auraSources.clear();
        for (size_t k = l.auraTargets.size(); k-- > 0;) {
            if (!ValidRef(l.auraTargets[k])) return false;
            EraseLink(b.Links(l.auraTargets[k]).auraSources, self);
        }
        l.auraTargets.clear();
        if (!AddAura(b, self)) return false;
        break;
    case kSpellBinding:
        for (size_t k = l.boundBy.size(); k-- > 0;) {
            if (!ValidRef(l.boundBy[k])) return false;
            EraseLink(b.Links(l.boundBy[k]).binds, self);
        }
        l.boundBy.clear();
        break;
    case kSpellDisease:
        s.info.attack += s.diseaseDefense;   // +0x4d4: the attack the disease took
        s.info.defence += s.diseaseAttack;   // +0x4d0: the defense it took
        break;
    case kSpellAging:
        RecomputeHitPoints(s);
        break;
    default:
        break;
    }
    EraseFirstQueued(s, spell);
    return true;
}

// army::cancelSpellType 0x4441f0 (0x444a70).
bool CancelSpellType(Battle& b, StackRef self, int32_t kind) {
    if (kind == kCancelBerserk) return CancelIndividualSpell(b, self, kSpellBerserk);
    if (kind == kCancelDisabling)
        return CancelIndividualSpell(b, self, kSpellBlind) && CancelIndividualSpell(b, self, kSpellStoneGaze) &&
               CancelIndividualSpell(b, self, kSpellParalyze);
    return true;
}

// army::setSpellInfluence [H3CombatCreature::ApplySpell] 0x444610 (0x444e90).
bool ApplySpell(Battle& b, StackRef self, int32_t spell, int32_t power, int32_t level, const game::HeroState* hero,
                const CombatContext& c) {
    if (!ValidRef(self) || spell < 0 || spell >= kSpellSlots) return false;
    BattleStack& s = b.At(self);
    switch (spell) {
    case Raw(SpellId::DisruptingRay):
    case kSpellBerserk:
    case kSpellBinding:
        power = kLastingDuration;
        break;
    case kSpellFrenzy:  // 1 on the acting stack (a pointer compare: no range check), else 2
        power = (self.side * kStacksPerSide + self.index !=
                 b.currentMonSide * kStacksPerSide + b.currentMonIndex) + 1;
        break;
    default:
        break;
    }
    if (s.spellDuration[spell] > 0) {
        if (power > s.spellDuration[spell]) s.spellDuration[spell] = power;
        if (level > s.spellLevel[spell]) s.spellLevel[spell] = level;
        return true;
    }
    // pH3Spell[spell].effect[level] unchecked: a level past expert reads on (MasteryEffect); a heap pointer: refused.
    const std::optional<int32_t> effect = MasteryEffect(c, spell, level);
    if (!effect) return false;
    ++s.activeSpellCount;
    s.spellDuration[spell] = power;
    s.spellLevel[spell] = level;
    const int32_t v = *effect;
    auto percent = [&](float& out) { out = float(double(v) / kPercent); };
    auto specialty = [&](int32_t& out) {
        out = v;
        if (hero) {
            const std::optional<int32_t> bonus = HeroSpellBonus(*hero, spell, s.info.level, v, c);
            if (!bonus) return false;
            out += *bonus;
        }
        return true;
    };
    switch (spell) {
    case kSpellShield: percent(s.shieldEffect); break;
    case kSpellAirShield: percent(s.airShieldEffect); break;
    case kSpellFireShield: percent(s.fireShieldEffect); break;
    case kSpellProtectAir: percent(s.protectAir); break;
    case kSpellProtectFire: percent(s.protectFire); break;
    case kSpellProtectWater: percent(s.protectWater); break;
    case kSpellProtectEarth: percent(s.protectEarth); break;
    case kSpellAntiMagic:
        s.antiMagic = v;
        for (int32_t i = 0; i < kSpellSlots; ++i) {
            const game::SpellInfo& sp = (*c.spells)[size_t(i)];
            if (sp.level < s.antiMagic && sp.target < 0 && !(sp.flags & kSpellTraitCreatureAbility))
                if (!CancelIndividualSpell(b, self, i)) return false;
        }
        break;
    case Raw(SpellId::MagicMirror):
        s.magicMirror = v;
        break;
    case kSpellBless:
        if (!CancelIndividualSpell(b, self, kSpellCurse)) return false;
        s.blessDamage = v;
        break;
    case kSpellCurse:
        if (!CancelIndividualSpell(b, self, kSpellBless)) return false;
        s.curseDamage = v;
        break;
    case kSpellBloodlust:
        if (!specialty(s.bloodlust)) return false;
        break;
    case kSpellPrecision:
        if (!specialty(s.precision)) return false;
        break;
    case kSpellWeakness:
        if (!specialty(s.weakness)) return false;
        if (s.info.attack < s.weakness) s.weakness = s.info.attack;
        s.info.attack -= s.weakness;
        break;
    case Raw(SpellId::StoneSkin):
        if (!specialty(s.stoneSkin)) return false;
        s.info.defence += s.stoneSkin;
        break;
    case Raw(SpellId::Prayer):
        if (!specialty(s.prayer)) return false;
        s.info.attack += s.prayer;
        s.info.defence += s.prayer;
        if (!(s.info.flags & kSiegeWeapon)) s.info.speed += s.prayer;
        break;
    case kSpellMirth: s.mirth = v; break;
    case kSpellSorrow: s.sorrow = v; break;
    case kSpellFortune:
        if (!specialty(s.fortune)) return false;
        break;
    case kSpellMisfortune: s.misfortune = v; break;
    case kSpellHaste:
        if (!(s.info.flags & kSiegeWeapon)) {
            if (!CancelIndividualSpell(b, self, kSpellSlow)) return false;
            if (!specialty(s.hasteEffect)) return false;
            s.info.speed += s.hasteEffect;
            SetWalkTime(s, Ftol(double(s.unk68) * kHasteAnimation));
        }
        break;
    case kSpellSlow:
        if (!(s.info.flags & kSiegeWeapon)) {
            if (!CancelIndividualSpell(b, self, kSpellHaste)) return false;
            percent(s.slowEffect);
            SetWalkTime(s, Ftol(double(s.unk68) * kSlowAnimation));
        }
        break;
    case kSpellSlayer: s.slayerType = level; break;
    case kSpellFrenzy: percent(s.frenzyMultiplier); break;
    case kSpellCounterstrike:
        s.counterstrike = v;
        s.retaliations += v;
        break;
    case kSpellBerserk:
        if (!CancelIndividualSpell(b, self, kSpellHypnotize)) return false;
        break;
    case kSpellHypnotize: {
        if (!CancelIndividualSpell(b, self, kSpellBerserk)) return false;
        StackLinks& l = b.Links(self);
        for (size_t k = l.auraSources.size(); k-- > 0;) {
            if (!ValidRef(l.auraSources[k])) return false;
            EraseLink(b.Links(l.auraSources[k]).auraTargets, self);
        }
        l.auraSources.clear();
        for (size_t k = l.auraTargets.size(); k-- > 0;) {
            if (!ValidRef(l.auraTargets[k])) return false;
            EraseLink(b.Links(l.auraTargets[k]).auraSources, self);
        }
        l.auraTargets.clear();
        if (!AddAura(b, self)) return false;
        break;
    }
    case kSpellForgetfulness: s.forgetfulnessLevel = level; break;
    case kSpellBlind: percent(s.blindEffect); break;
    case kSpellPoison: PoisonStep(s); break;
    case kSpellDisease: {
        const int32_t d = s.info.defence < 2 ? s.info.defence : 2;
        const int32_t a = s.info.attack < 2 ? s.info.attack : 2;
        s.diseaseAttack = d;   // +0x4d0
        s.diseaseDefense = a;  // +0x4d4
        s.info.attack -= a;
        s.info.defence -= d;
        break;
    }
    case kSpellAging:
        RecomputeHitPoints(s);  // the duration is set: the half is taken (and the cap applied twice)
        break;
    default:
        break;
    }
    s.spellQueue.push_back(spell);
    return true;
}

// H3Spell::SingleTarget 0x59e360 (0x59e4f0).
bool SingleTarget(const game::SpellInfo& sp, int32_t level) {
    const uint32_t f = sp.flags;
    return (f & kSpellTraitSingleTarget) ||
           ((f & kSpellTraitSingleBelowExpert) && level <= Raw(SecondarySkillLevel::Advanced)) ||
           ((f & kSpellTraitSingleBelowAdvanced) && level <= Raw(SecondarySkillLevel::Basic));
}

// hero::getMagicResistanceFactor [GetResistancePower] 0x4e4950 (0x4e4630).
double ResistanceFactor(const game::HeroState& h, const CombatContext& c) {
    const int8_t level = h.secSkill[Raw(SecondarySkill::Resistance)];
    float f = c.attack->resistance[level + kSignedByteBias];
    if (level > 0) {
        const game::HeroSpecialty& spec = (*c.tables->specialties)[size_t(h.id)];
        if (spec.type == Raw(SpecialtyType::Skill) && spec.bonusId == Raw(SecondarySkill::Resistance))
            f = float((double(float(h.level)) * double(kLevelStep) + double(kOneF)) * double(f));
    }
    if (Wears(h, ArtifactId::GarnitureOfInterference, c)) f = float(double(f) + double(kLevelStep));
    if (Wears(h, ArtifactId::SurcoatOfCounterpoise, c)) f = float(double(f) + double(kBowstring));
    if (Wears(h, ArtifactId::BootsOfPolarity, c)) f = float(double(f) + double(kAngelFeather));
    if (f > kOneF) f = 1.0f;
    return double(kOneF) - double(f);
}

namespace {

// getSpellWorkChance 0x44a1a0 (0x44aa30) with the creature's record read: its flags (+0x10) and damageHigh (+0x60).
float WorkChance(int32_t spell, int32_t creature, uint32_t fl, int32_t damageHigh, const game::HeroState* caster,
                 const game::HeroState* owner, const CombatContext& c) {
    const game::SpellInfo& sp = (*c.spells)[size_t(spell)];
    if (owner && sp.level <= 4 && Wears(*owner, ArtifactId::PowerOfTheDragonFather, c)) return 0.0f;  // levels 1..4
    if (spell == Raw(SpellId::Dispel)) {
        if (!owner || !Wears(*owner, ArtifactId::SphereOfPermanence, c)) return 1.0f;
        return 0.0f;
    }
    if (((fl & kSiegeWeapon) && (sp.flags & kSpellTraitNotSiegeWeapons)) || creature == kArrowTower) return 0.0f;
    auto protects = [&](ArtifactId artifact) { return owner && Wears(*owner, artifact, c); };
    switch (spell) {
    case kSpellBlind:
        if (protects(ArtifactId::PendantOfSecondSight) || creature == Raw(CreatureId::Troglodyte) ||
            creature == Raw(CreatureId::InfernalTroglodyte) || (fl & kUndead))
            return 0.0f;
        break;
    case Raw(SpellId::Resurrection):
        if (fl & kUndead) return 0.0f;
        break;
    case kSpellBerserk:
        if (protects(ArtifactId::PendantOfDispassion)) return 0.0f;
        break;
    case Raw(SpellId::LightningBolt):
    case Raw(SpellId::ChainLightning):
        if (protects(ArtifactId::PendantOfNegativity)) return 0.0f;
        break;
    case kSpellHypnotize:
        if (protects(ArtifactId::PendantOfFreeWill)) return 0.0f;
        break;
    case kSpellForgetfulness:
        if (protects(ArtifactId::PendantOfTotalRecall)) return 0.0f;
        if (!(fl & kShooter)) return 0.0f;
        break;
    case kSpellPrecision:
        if (!(fl & kShooter)) return 0.0f;
        break;
    case kSpellCurse:
        if ((fl & kUndead) || damageHigh == 0 || protects(ArtifactId::PendantOfHoliness)) return 0.0f;
        break;
    case kSpellBless:
        if ((fl & kUndead) || damageHigh == 0) return 0.0f;
        break;
    case kSpellFortune:
    case kSpellMisfortune:
    case kSpellSlayer:
        if (damageHigh == 0) return 0.0f;
        break;
    case Raw(SpellId::AnimateDead):
        if (!(fl & kUndead)) return 0.0f;
        break;
    case Raw(SpellId::DeathRipple):
        if ((fl & kUndead) || protects(ArtifactId::PendantOfLife)) return 0.0f;
        break;
    case Raw(SpellId::DestroyUndead):
        if (!(fl & kUndead) || protects(ArtifactId::PendantOfDeath)) return 0.0f;
        break;
    case kSpellMirth:
    case kSpellSorrow:
        if (fl & kNoMorale) return 0.0f;
        break;
    case kSpellStoneGaze:
        if (creature == Raw(CreatureId::Troglodyte) || creature == Raw(CreatureId::InfernalTroglodyte)) return 0.0f;
        break;
    case kSpellPoison:
        if (!(fl & kAlive) || creature == Raw(CreatureId::StoneGargoyle) ||
            creature == Raw(CreatureId::ObsidianGargoyle))
            return 0.0f;
        break;
    default:
        break;
    }
    float v = 1.0f;
    if (!(caster && Wears(*caster, ArtifactId::OrbOfVulnerability, c)) &&
        !(owner && Wears(*owner, ArtifactId::OrbOfVulnerability, c))) {
        if ((sp.flags & kSpellTraitMind) &&
            ((fl & kMindImmunity) || (owner && Wears(*owner, ArtifactId::BadgeOfCourage, c))))
            return 0.0f;
        if ((fl & kFireImmunity) && (sp.school & kSchoolFire)) return 0.0f;
        switch (FromRaw<CreatureId>(creature)) {
        case CreatureId::Dwarf:
        case CreatureId::CrystalDragon:
            v = kDwarfResistance;
            break;
        case CreatureId::BattleDwarf:
            v = kBattleDwarfResistance;
            break;
        case CreatureId::AirElemental:
        case CreatureId::StormElemental:
            if (spell == Raw(SpellId::MeteorShower) || spell == Raw(SpellId::Blind)) return 0.0f;
            break;
        case CreatureId::EarthElemental:
        case CreatureId::MagmaElemental:
            if (spell == Raw(SpellId::Armageddon) || spell == Raw(SpellId::LightningBolt) ||
                spell == Raw(SpellId::ChainLightning) || spell == Raw(SpellId::TitansLightningBolt))
                return 0.0f;
            break;
        case CreatureId::WaterElemental:
        case CreatureId::IceElemental:
            if (spell == Raw(SpellId::IceBolt) || spell == Raw(SpellId::FrostRing)) return 0.0f;
            break;
        case CreatureId::GreenDragon:
        case CreatureId::RedDragon:
        case CreatureId::AzureDragon:  // levels 1..3
            if (sp.level <= 3) return 0.0f;
            break;
        case CreatureId::GoldDragon:  // levels 1..4
            if (sp.level <= 4) return 0.0f;
            break;
        case CreatureId::BlackDragon:
        case CreatureId::MagicElemental:
            return 0.0f;
        default:
            break;
        }
        if (owner) {
            const double res = ResistanceFactor(*owner, c);
            v = float(double(v) - (double(kOneF) - res));
        }
    }
    if (sp.target > 0) return 1.0f;
    return v < 0.0f ? 0.0f : v;
}

}  // namespace

float SpellWorkChance(int32_t spell, int32_t creature, const game::HeroState* caster, const game::HeroState* owner,
                      const CombatContext& c) {
    // UI round 22: a type outside the table reads the exe's row (the callers checked it exists: their army's rows).
    const CreatureStats cr = CreatureStatsAt(c, creature).value_or(CreatureStats{});
    return WorkChance(spell, creature, cr.flags, cr.damageHigh, caster, owner, c);
}

std::optional<float> SpellWorkChanceOf(int32_t spell, int32_t creature, const game::HeroState* caster,
                                       const game::HeroState* owner, const CombatContext& c) {
    if (creature >= 0 && size_t(creature) < c.creatures->size())
        return SpellWorkChance(spell, creature, caster, owner, c);
    const uint8_t* row = c.tables ? game::CreatureRowAt(*c.tables, creature) : nullptr;
    if (!row) return H3_REFUSED;
    uint32_t flags;
    int32_t damageHigh;
    std::memcpy(&flags, row + 0x10, 4);
    std::memcpy(&damageHigh, row + 0x60, 4);
    return WorkChance(spell, creature, flags, damageHigh, caster, owner, c);
}

// combatManager::spellCastWorkChance 0x5a83a0 (0x5a84e0).
std::optional<double> CastWorkChance(const Battle& b, int32_t spell, int32_t side, StackRef target, bool p5, bool p6,
                                     const CombatContext& c, int32_t creatureSpell) {
    if (side < 0 || side > 1 || !ValidRef(target) || spell < 0 || spell >= kSpellSlots) return H3_REFUSED;
    const BattleStack& t = b.At(target);
    const game::HeroState* caster = b.field.heroes[size_t(side)];
    const game::HeroState* owner = Controller(t, b.field);
    const game::SpellInfo& sp = (*c.spells)[size_t(spell)];
    // getSpellLevel of the side's hero, or of none.
    auto mastery = [&](int32_t s) -> std::optional<int32_t> {
        if (!caster) return adv::SpellExpertiseWithoutHero(s, b.field.specialTerrain, *c.tables);
        return adv::SpellExpertise(*caster, s, b.field.specialTerrain, *c.tables);
    };
    if (b.field.specialTerrain == kSpecialCursedGround && sp.level > 1) return 0.0;
    if (sp.level > 2 && ((b.field.heroes[0] && Wears(*b.field.heroes[0], ArtifactId::RecantersCloak, c)) ||
                         (b.field.heroes[1] && Wears(*b.field.heroes[1], ArtifactId::RecantersCloak, c))))
        return 0.0;  // levels 3..5
    if (spell == kSpellDispel) {
        if (owner && Wears(*owner, ArtifactId::SphereOfPermanence, c)) return 0.0;
        const std::optional<int32_t> m = mastery(kSpellDispel);
        if (!m) return H3_REFUSED;
        if (*m < Raw(SecondarySkillLevel::Advanced) && t.side != side) return 0.0;
        if (*m < Raw(SecondarySkillLevel::Expert)) {
            for (int32_t i = kFirstCombatSpell; i < kSpellSlots; ++i)
                if (t.spellDuration[i] != 0) return 1.0;
            return 0.0;
        }
        return 1.0;
    }
    if (spell == kSpellDispelBeneficial) {
        if (owner && Wears(*owner, ArtifactId::SphereOfPermanence, c)) return 0.0;
        for (int32_t i = kFirstCombatSpell; i < kSpellSlots; ++i)
            if (t.spellDuration[i] != 0 && (*c.spells)[size_t(i)].target > 0) return 1.0;
        return 0.0;
    }
    if (Has(t, kSpellAntiMagic) && sp.level < t.antiMagic && !(sp.flags & kSpellTraitCreatureAbility)) return 0.0;
    if ((t.info.flags & kStackGone) && spell != kSpellResurrection && spell != kSpellAnimateDead &&
        spell != kSpellSacrifice)
        return 0.0;
    if (t.isDead) return 0.0;
    if (spell == kSpellSacrifice && !p6 && ControllingSide(t) != side) return 0.0;
    // Not redirected (p5): a harmful spell (type < 0) does not work on the caster's own side (but Berserk), a beneficial
    // one (type > 0) not on the other side.
    if (!p5) {
        if (sp.target < 0 && t.side == side && spell != kSpellBerserk) return 0.0;
        if (sp.target > 0 && t.side != side) return 0.0;
    }
    switch (spell) {
    case kSpellHypnotize: {
        const std::optional<int32_t> m = mastery(kSpellHypnotize);
        const std::optional<int32_t> effect = m ? MasteryEffect(c, kSpellHypnotize, *m) : std::nullopt;
        if (!effect) return H3_REFUSED;
        int32_t value = b.spellPower[size_t(side)] * sp.power + *effect;
        if (!caster) return H3_REFUSED;  // getHeroSpellBonus reads the null hero, with HD+ too
        const std::optional<int32_t> bonus = HeroSpellBonus(*caster, kSpellHypnotize, t.info.level, value, c);
        if (!bonus) return H3_REFUSED;
        value += *bonus;
        if (t.spellDuration[Raw(SpellId::MagicMirror)] != 0 || t.info.hitPoints * t.count > value) return 0.0;
        break;
    }
    case Raw(SpellId::Armageddon):
        if (owner && Wears(*owner, ArtifactId::ArmageddonsBlade, c)) return 0.0;
        break;
    case kSpellAntiMagic:
        if (t.info.flags & kClone) return 0.0;
        break;
    case kSpellClone: {
        if ((t.info.flags & kClone) || t.cloneId != -1) return 0.0;
        const std::optional<int32_t> m = mastery(kSpellClone);
        const std::optional<int32_t> effect = m ? MasteryEffect(c, kSpellClone, *m) : std::nullopt;
        if (!effect) return H3_REFUSED;
        if (t.info.level + 1 > *effect) return 0.0;
        break;
    }
    case kSpellResurrection:
    case kSpellAnimateDead: {
        int32_t value;
        if (creatureSpell == 1) {
            const StackRef cur{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
            if (!ValidRef(cur)) return H3_REFUSED;
            const BattleStack& a = b.At(cur);
            value = a.count * (a.type == Raw(CreatureId::Archangel) ? 100 : 50);
        } else {
            const std::optional<int32_t> m = mastery(spell);
            const std::optional<int32_t> effect = m ? MasteryEffect(c, spell, *m) : std::nullopt;
            if (!effect) return H3_REFUSED;
            value = b.spellPower[size_t(side)] * sp.power + *effect;
            if (!caster) return H3_REFUSED;  // getHeroSpellBonus reads the null hero, with HD+ too
            const std::optional<int32_t> bonus = HeroSpellBonus(*caster, spell, t.info.level, value, c);
            if (!bonus) return H3_REFUSED;
            value += *bonus;
        }
        if (t.count >= t.startCount || t.info.hitPoints > value) return 0.0;
        break;
    }
    case kSpellSacrifice:
        if (!(t.info.flags & kAlive) || (t.info.flags & kSummoned)) return 0.0;
        if (p6) {
            if (t.count >= t.startCount) return 0.0;
        } else if ((t.info.flags & kUndead) || t.count <= 0) {
            return 0.0;
        }
        break;
    default:
        break;
    }
    // A type past the table reads the exe's data there (SpellWorkChanceOf); unknown memory: refused.
    const std::optional<float> chance = SpellWorkChanceOf(spell, t.type, caster, owner, c);
    if (!chance) return H3_REFUSED;
    if (sp.target < 1 && !b.Links(target).auraSources.empty()) return double(*chance) * double(kAuraFactor);
    return double(*chance);
}

std::optional<bool> ValidSpellTarget(const Battle& b, int32_t spell, int32_t side, StackRef target, bool first,
                                     const CombatContext& c, int32_t creatureSpell) {
    const std::optional<double> chance = CastWorkChance(b, spell, side, target, false, first, c, creatureSpell);
    if (!chance) return H3_REFUSED;
    return *chance > 0.0;
}

// combatManager::spellCastWorks [ShouldCastSpellAfterHit] 0x5a8950 (0x5a8a90).
std::optional<bool> SpellCastWorks(const Battle& b, int32_t spell, int32_t side, StackRef target,
                                   const CombatContext& c, Random& rng) {
    const std::optional<double> chance = CastWorkChance(b, spell, side, target, true, true, c, 1);
    if (!chance) return H3_REFUSED;
    const int32_t v = Ftol(*chance * double(kChanceScale));
    return rng.Range(1, kPercentMax) <= v;
}

// combatManager::castSpell 0x5a0140 (0x5a0280) with cast type 1 (a creature) and no second hex.
bool CastCreatureSpell(Battle& b, int32_t spell, int32_t hex, int32_t level, int32_t power, const CombatContext& c,
                       Random& rng) {
    // The siege weapons that die in a mass spell take their artifact from the side's hero (showMassSpell).
    const std::array<game::HeroState*, kSides> heroes = {const_cast<game::HeroState*>(b.field.heroes[0]),
                                                    const_cast<game::HeroState*>(b.field.heroes[1])};
    return CastSpell(b, spell, hex, Caster::Creature, -1, level, power, heroes, c, rng).has_value();
}

}  // namespace h3::combat
