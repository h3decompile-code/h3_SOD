#include "h3/combat/auto_combat.h"
#include "h3/core/refusal.h"

#include <cmath>
#include <cstdlib>
#include <utility>

#include "h3/adv/hero_magic.h"
#include "h3/combat/ai_order.h"
#include "h3/combat/battle_end.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/damage.h"
#include "h3/combat/spell_effects.h"
#include "h3/combat/ai_spell_value.h"
#include "h3/game/hero_skills.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"

namespace h3::combat {

namespace {

// AI spell classes (spell flags & 0x1f8000).
constexpr uint32_t kDirectDamage = 0x8000, kOpeningDamage = 0x10000, kMassDamage = 0x20000, kEnchantment = 0x40000,
                   kResurrection = 0x80000, kClassMask = 0x1f8000;
constexpr int32_t kChainLightning = Raw(SpellId::ChainLightning), kFrostRing = Raw(SpellId::FrostRing),
                  kFireball = Raw(SpellId::Fireball), kInferno = Raw(SpellId::Inferno),
                  kMeteorShower = Raw(SpellId::MeteorShower);
constexpr int32_t kAntiMagic = Raw(SpellId::AntiMagic), kDispel = Raw(SpellId::Dispel),
                  kMagicMirror = Raw(SpellId::MagicMirror), kCure = Raw(SpellId::Cure),
                  kResurrect = Raw(SpellId::Resurrection), kAnimateDead = Raw(SpellId::AnimateDead);
constexpr int32_t kProtectAir = Raw(SpellId::ProtectionFromAir), kProtectEarth = Raw(SpellId::ProtectionFromEarth);
constexpr int32_t kFamiliar = Raw(CreatureId::Familiar);
constexpr int32_t kBasic = Raw(SecondarySkillLevel::Basic), kAdvanced = Raw(SecondarySkillLevel::Advanced),
                  kExpert = Raw(SecondarySkillLevel::Expert);
constexpr int32_t kChainJumps = 3;              // chain lightning: three more targets, each at half the damage
constexpr int32_t kAiCombatRounds = 4;          // the quick combat's rounds (1..3, the last melee round 4)
constexpr int32_t kPrimarySkillCap = 99;        // spell power, attack and defense count up to 99
constexpr int kSpellPower = Raw(PrimarySkill::SpellPower);
constexpr int32_t kCursedGroundMaxLevel = 1;    // cursed ground: only level 1 spells
constexpr int32_t kRecantersCloakMaxLevel = 2;  // Recanter's Cloak: spells above level 2 cannot be cast
constexpr int32_t kFamiliarManaDivisor = 5;     // a familiar gets back a fifth of the enemy hero's spell cost
constexpr uint32_t kFlyer = 1u << 1;            // creature flag: flies (over the walls)
constexpr int32_t kPlayerSlots = 8;             // the game's players
// AutoResolveCombat's flat copy of the two army groups: per side the 7 types, then the 7 counts.
constexpr int32_t kFlatPerSide = 2 * kHeroArmySlots;
constexpr int32_t kHitPointsBefore = 8;         // CombatConstants::hitPointsBefore: the records of types -8..-1
constexpr int32_t kHeroExperienceValue = 500;   // a defeated hero's experience
constexpr int32_t kHardestDifficulty = 4;       // difficulty 0..4
constexpr int32_t kVictoryDefeatHero = 5;       // victoryType: defeat a hero
constexpr int32_t kLossLoseHero = 1;            // lossType: lose a hero
constexpr uint32_t kVictoryHeroValue = 5000000u;  // the value of a battle with the hero of a victory / loss condition
constexpr int32_t kLoserRetreatPercent = 60;    // the losing hero retreats (keeps its artifacts) this often

// type_spell_choice (type_enchant_data: spell, mastery, power, duration; then the value and the targets).
struct Choice {
    int32_t spell = -1, mastery = 0, power = 0, duration = 0;
    int32_t value = 0, target = -1, secondTarget = -1;
};

using Opt = std::optional<int32_t>;

struct Sim {
    const CombatContext& c;
    // A mastery past expert reads effect[] / aiValue[] on (MasteryEffect / MasteryAiValue); a word the original reads
    // from a heap pointer makes the rest of the simulation unknown: set here, the whole result refused at the end.
    mutable bool unknownRead = false;

    const game::SpellInfo& Spell(int32_t s) const { return (*c.spells)[size_t(s)]; }
    int32_t Known(std::optional<int32_t> v) const {
        if (!v) unknownRead = true;
        return v.value_or(0);
    }
    // type_enchant_data::getMasteryValue + the power factor.
    int32_t SpellAmount(const Choice& ch) const {
        const game::SpellInfo& sp = Spell(ch.spell);
        // Inlined here: type_enchant_data::getMasteryValue GOG 0x436930.
        return Known(MasteryEffect(c, ch.spell, ch.mastery)) + sp.power * ch.power;
    }

    // type_monster_data::takeDamage.
    Opt TakeDamage(AiMonster& m, int32_t damage) const {
        if (m.totalValue < damage) {
            damage = m.totalValue;
            m.totalValue = 0;
            m.number = 0;
        } else {
            m.totalValue -= damage;
            if (m.value == 0) return H3_REFUSED;
            m.number = (m.totalValue + m.value - 1) / m.value;
        }
        return damage;
    }
    // type_monster_data::getSpellDamage GOG 0x423de0 (spell, castingHero, targetHero, damage).
    Opt SpellDamage(const AiMonster& m, int32_t spell, const game::HeroState* casting, const game::HeroState* target,
                    int32_t damage) const {
        if (m.totalValue == 0) return 0;
        const float chance = SpellWorkChance(spell, m.type, casting, target, c);
        damage = Ftol(double(chance) * double(float(damage)));
        if (damage == 0) return 0;
        damage = CreatureSpellDamage(damage, spell, m.type);
        if (damage == 0) return 0;
        if (!casting) return H3_REFUSED;  // hero::modifySpellDamage on null
        const Opt d = SorceryDamage(*casting, spell, damage, nullptr, c);
        if (!d) return H3_REFUSED;
        if (*d == 0) return 0;
        const int32_t v = Ftol(double(*d) * m.valuePerHit);
        return m.totalValue < v ? m.totalValue : v;
    }
    // type_monster_data::getEnchantmentValue GOG 0x423c80 (choice, castingHero, targetHero).
    int32_t EnchantmentValue(const AiMonster& m, const Choice& ch, const game::HeroState* casting,
                             const game::HeroState* target) const {
        if (m.totalValue == 0) return 0;
        const int32_t turns = ch.duration > 5 ? 5 : ch.duration;
        const int32_t value = Known(MasteryAiValue(c, ch.spell, ch.mastery));
        const float chance = SpellWorkChance(ch.spell, m.type, casting, target, c);
        const int32_t product = int32_t(uint32_t(value) * uint32_t(turns) * uint32_t(m.totalValue));
        return Ftol(double(float(product)) * double(chance) / 500.0);
    }
    // type_monster_data::getResurrectionValue GOG 0x423d00 (choice, castingHero).
    Opt ResurrectionValue(const AiMonster& m, const Choice& ch, const game::HeroState* casting) const {
        if (m.originalNumber <= m.number) return 0;
        if (SpellWorkChance(ch.spell, m.type, casting, casting, c) == 0.0f) return 0;
        int32_t value = SpellAmount(ch);
        if (casting) {
            const std::optional<CreatureStats> row = CreatureStatsAt(c, m.type);  // the exe's row past the table (UI round 22)
            if (!row) return H3_REFUSED;
            const Opt bonus = HeroSpellBonus(*casting, ch.spell, row->level, value, c);
            if (!bonus) return H3_REFUSED;
            value += *bonus;
        }
        if (m.value == 0) return H3_REFUSED;
        int32_t raised = Ftol(double(value) * m.valuePerHit) / m.value;
        if (m.originalNumber - m.number < raised) raised = m.originalNumber - m.number;
        return raised * m.value;
    }
    // type_monster_data::castEnchantment(spellValue, increase) (inlined).
    // type_monster_data::castEnchantment (inlined twice in type_AI_combat_data::castEnchantment; `massCopy`: the copy in
    // the loop over every monster, where SoD_SP's FastBattleBugs hooks).
    std::optional<bool> CastMonsterEnchantment(AiMonster& m, int32_t spellValue, bool increase,
                                               bool massCopy = false) const {
        const double previous = double(m.totalValue) * m.valuePerHit;
        if (m.totalValue == 0) return H3_REFUSED;  // __alldiv by zero
        const int64_t perCreature = int64_t(m.value) * int64_t(spellValue) / int64_t(m.totalValue);
        if (increase) {
            m.totalValue += spellValue;
            m.value += int32_t(perCreature);
        } else {
            m.totalValue -= spellValue;
            m.value -= int32_t(perCreature);
        }
        m.valuePerHit = double(m.totalValue) / previous;
        // FastBattleBugs (LoHook 0x425ad9, handler 0x10010320): the total becomes value * number (the FPU already holds
        // the total the division uses).
        if (massCopy && mod::FastBattleBugs()) {
            const int32_t total = int32_t(uint32_t(m.value) * uint32_t(m.number));
            if (total != m.totalValue) mod::NoteChange("FastBattleBugs: enchantment");
            m.totalValue = total;
        }
        return true;
    }

    // type_AI_combat_data::getFastestSpeed GOG 0x424960.
    int32_t FastestSpeed(const AiCombatData& d) const {
        int32_t fastest = 0;
        for (size_t i = d.creatures.size(); i-- > 0;)
            if (d.creatures[i].number > 0 && d.creatures[i].speed > fastest) fastest = d.creatures[i].speed;
        return fastest;
    }
    bool HasCreature(const AiCombatData& d, int32_t type) const {
        for (size_t i = d.creatures.size(); i-- > 0;)
            if (d.creatures[i].type == type && d.creatures[i].number > 0) return true;
        return false;
    }

    // getNextChainLightningTarget GOG 0x4249d0 (excluded, defender, start, damage).
    Opt NextChainTarget(const AiCombatData& self, int32_t excluded, const AiCombatData& def, int32_t start,
                        int32_t damage) const {
        if (damage == 0) return -1;
        int32_t i;
        for (i = start; i-- > 0;) {
            if (excluded & (1 << i)) continue;
            const Opt v = SpellDamage(def.creatures[size_t(i)], kChainLightning, self.hero, def.hero, damage);
            if (!v) return H3_REFUSED;
            if (*v > 0) break;
        }
        if (i >= 0) return i;
        for (i = start; uint32_t(++i) < def.creatures.size();) {
            if (excluded & (1 << i)) continue;
            const Opt v = SpellDamage(def.creatures[size_t(i)], kChainLightning, self.hero, def.hero, damage);
            if (!v) return H3_REFUSED;
            if (*v > 0) break;
        }
        if (uint32_t(i) < def.creatures.size()) return i;
        return -1;
    }
    std::optional<bool> ChainValue(const AiCombatData& self, Choice& ch, const AiCombatData& def,
                                   int32_t damage) const {
        int32_t excluded = 1 << ch.target, target = ch.target;
        for (int k = 0; k < kChainJumps; ++k) {
            damage /= 2;
            const Opt t = NextChainTarget(self, excluded, def, target, damage);
            if (!t) return H3_REFUSED;
            target = *t;
            if (target < 0) break;
            const Opt v = SpellDamage(def.creatures[size_t(target)], ch.spell, self.hero, def.hero, damage);
            if (!v) return H3_REFUSED;
            ch.value += *v;
            excluded |= 1 << target;
        }
        return true;
    }
    std::optional<bool> AreaValue(const AiCombatData& self, Choice& ch, const AiCombatData& def, int32_t damage,
                                  int32_t extra) const {
        const int32_t targetIndex = def.creatures[size_t(ch.target)].index;
        for (size_t i = 0; i < def.creatures.size(); ++i) {
            if (std::abs(targetIndex - def.creatures[i].index) != 1) continue;
            const Opt v = SpellDamage(def.creatures[i], ch.spell, self.hero, def.hero, damage);
            if (!v) return H3_REFUSED;
            if (*v <= 0) continue;
            ch.value += *v;
            if (--extra == 0) break;
        }
        return true;
    }
    std::optional<bool> DamageSpellValue(const AiCombatData& self, Choice& ch, const AiCombatData& def) const {
        // Inlined here: type_AI_combat_data::getDamageSpellValue GOG 0x424d20 (this helper is its body).
        const int32_t damage = SpellAmount(ch);
        for (size_t i = def.creatures.size(); i-- > 0;) {
            const Opt v = SpellDamage(def.creatures[i], ch.spell, self.hero, def.hero, damage);
            if (!v) return H3_REFUSED;
            if (*v > ch.value) {
                ch.target = int32_t(i);
                ch.value = *v;
            }
        }
        if (ch.value <= 0) return true;
        switch (ch.spell) {
        case kChainLightning: return ChainValue(self, ch, def, damage);
        case kFrostRing:
        case kFireball:
        case kMeteorShower: return AreaValue(self, ch, def, damage, 1);
        case kInferno: return AreaValue(self, ch, def, damage, 2);
        default: return true;
        }
    }
    std::optional<bool> CastChain(const AiCombatData& self, Choice& ch, AiCombatData& def, int32_t damage) const {
        // Inlined here: type_AI_combat_data::castChainLightning GOG 0x424fb0 (this helper is its body).
        int32_t excluded = 1 << ch.target, target = ch.target;
        for (int k = 0; k < kChainJumps; ++k) {
            damage /= 2;
            const Opt t = NextChainTarget(self, excluded, def, target, damage);
            if (!t) return H3_REFUSED;
            target = *t;
            if (target < 0) break;
            const Opt v = SpellDamage(def.creatures[size_t(target)], ch.spell, self.hero, def.hero, damage);
            if (!v) return H3_REFUSED;
            const Opt taken = TakeDamage(def.creatures[size_t(target)], *v);
            if (!taken) return H3_REFUSED;
            def.total -= *taken;
            excluded |= 1 << target;
        }
        return true;
    }
    std::optional<bool> CastArea(const AiCombatData& self, Choice& ch, AiCombatData& def, int32_t damage,
                                 int32_t extra) const {
        // Inlined here: type_AI_combat_data::castAreaEffect GOG 0x425100 (this helper is its body).
        const int32_t targetIndex = def.creatures[size_t(ch.target)].index;
        for (size_t i = 0; i < def.creatures.size(); ++i) {
            if (std::abs(targetIndex - def.creatures[i].index) != 1) continue;
            const Opt v = SpellDamage(def.creatures[i], ch.spell, self.hero, def.hero, damage);
            if (!v) return H3_REFUSED;
            if (*v <= 0) continue;
            const Opt taken = TakeDamage(def.creatures[i], *v);
            if (!taken) return H3_REFUSED;
            def.total -= *taken;
            if (--extra == 0) break;
        }
        return true;
    }
    std::optional<bool> CastDamageSpell(const AiCombatData& self, Choice& ch, AiCombatData& def) const {
        const int32_t damage = SpellAmount(ch);
        AiMonster& m = def.creatures[size_t(ch.target)];
        const Opt v = SpellDamage(m, ch.spell, self.hero, def.hero, damage);
        if (!v) return H3_REFUSED;
        const Opt taken = TakeDamage(m, *v);
        if (!taken) return H3_REFUSED;
        def.total -= *taken;
        switch (ch.spell) {
        case kChainLightning: return CastChain(self, ch, def, damage);
        case kFrostRing:
        case kFireball:
        case kMeteorShower: return CastArea(self, ch, def, damage, 1);
        case kInferno: return CastArea(self, ch, def, damage, 2);
        default: return true;
        }
    }
    // getMassDamageValue GOG 0x4253e0 (choice, castingHero) of one side.
    Opt MassDamage(const AiCombatData& d, const Choice& ch, const game::HeroState* casting) const {
        int32_t value = 0;
        const int32_t damage = SpellAmount(ch);
        for (size_t i = d.creatures.size(); i-- > 0;) {
            const Opt v = SpellDamage(d.creatures[i], ch.spell, casting, d.hero, damage);
            if (!v) return H3_REFUSED;
            value += *v;
        }
        return value;
    }
    std::optional<bool> CastMassDamage(AiCombatData& d, const Choice& ch, const game::HeroState* casting) const {
        int32_t value = 0;
        const int32_t damage = SpellAmount(ch);
        for (size_t i = d.creatures.size(); i-- > 0;) {
            const Opt v = SpellDamage(d.creatures[i], ch.spell, casting, d.hero, damage);
            if (!v) return H3_REFUSED;
            value += *v;
            const Opt taken = TakeDamage(d.creatures[i], value);
            if (!taken) return H3_REFUSED;
            value = *taken;
            d.total -= value;
        }
        return true;
    }
    // getEnchantmentValue GOG 0x425510 (choice, castingHero) of one side.
    // covers: getSpellWorkChance GOG 0x44a4d0 via EnchantmentValue -> SpellWorkChance -> WorkChance
    void SideEnchantment(const AiCombatData& d, Choice& ch, const game::HeroState* casting) const {
        const bool mass = !SingleTarget(Spell(ch.spell), ch.mastery);
        for (size_t i = d.creatures.size(); i-- > 0;) {
            const int32_t v = EnchantmentValue(d.creatures[i], ch, casting, d.hero);
            if (mass) {
                ch.value += v;
            } else if (ch.value < v) {
                ch.target = int32_t(i);
                ch.value = v;
            }
        }
    }
    void EnchantmentChoice(const AiCombatData& self, Choice& ch, const AiCombatData& def) const {
        const int32_t s = ch.spell;
        if (!def.canCastSpells &&
            (s == kDispel || s == kAntiMagic || (s >= kProtectAir && s <= kProtectEarth) || s == kMagicMirror ||
             s == kCure))
            return;
        if (s == kDispel) {
            SideEnchantment(self, ch, self.hero);
            if (ch.mastery < kAdvanced) return;
            const Choice ours = ch;
            SideEnchantment(def, ch, self.hero);
            if (ch.mastery != kAdvanced) return;
            if (ours.value >= ch.value) return;
            ch.secondTarget = ch.target;
            ch.target = -1;
            return;
        }
        if (Spell(s).target > 0)
            SideEnchantment(self, ch, self.hero);
        else
            SideEnchantment(def, ch, self.hero);
    }
    std::optional<bool> CastSideEnchantment(AiCombatData& d, const Choice& ch, const game::HeroState* casting,
                                            bool increase) const {
        if (SingleTarget(Spell(ch.spell), ch.mastery)) {
            if (ch.target < 0 || size_t(ch.target) >= d.creatures.size()) return H3_REFUSED;
            AiMonster& m = d.creatures[size_t(ch.target)];
            return CastMonsterEnchantment(m, EnchantmentValue(m, ch, casting, d.hero), increase);
        }
        for (size_t i = d.creatures.size(); i-- > 0;) {
            const int32_t v = EnchantmentValue(d.creatures[i], ch, casting, d.hero);
            if (v > 0 && !CastMonsterEnchantment(d.creatures[i], v, increase, true)) return H3_REFUSED;
        }
        return true;
    }
    std::optional<bool> CastEnchantment(AiCombatData& self, Choice& ch, AiCombatData& def) const {
        if (ch.spell == kDispel) {
            if (ch.mastery < kExpert) {
                if (ch.target < 0) {
                    if (ch.secondTarget >= 0) {
                        ch.target = ch.secondTarget;
                        return CastSideEnchantment(def, ch, self.hero, false);
                    }
                    return true;
                }
                return CastSideEnchantment(self, ch, self.hero, true);
            }
            if (!CastSideEnchantment(self, ch, self.hero, true)) return H3_REFUSED;
            return CastSideEnchantment(def, ch, self.hero, false);
        }
        if (Spell(ch.spell).target > 0) return CastSideEnchantment(self, ch, self.hero, true);
        return CastSideEnchantment(def, ch, self.hero, false);
    }

    // type_AI_combat_data::castSpell(defender, round).
    std::optional<bool> CastSpell(AiCombatData& self, AiCombatData& def, int32_t round) const {
        // Inlined here: type_spell_choice::type_spell_choice GOG 0x436950 (Choice's member defaults)
        // Inlined here: type_spell_choice::type_spell_choice GOG 0x436980 (Choice's spell, mastery, power, duration)
        if (self.total == 0 || self.mana == 0 || !self.canCastSpells) return true;
        const game::HeroState& h = *self.hero;
        const game::HeroTables& t = *c.tables;
        const bool recanter =
            game::WearsArtifact(h, Raw(ArtifactId::RecantersCloak), t) ||
            (self.enemyHero && game::WearsArtifact(*self.enemyHero, Raw(ArtifactId::RecantersCloak), t));
        const int32_t power = h.primarySkill[kSpellPower] > kPrimarySkillCap ? kPrimarySkillCap
                             : h.primarySkill[kSpellPower] < 1         ? 1
                                                                     : h.primarySkill[kSpellPower];
        const int32_t duration = power + SpellDurationBonus(h, c);
        Choice best;
        int32_t bestCost = 0;
        for (int32_t spell = Raw(SpellId::QuickSand); spell < Raw(SpellId::Stone); ++spell) {  // the combat spells
            if (!h.availableSpells[spell]) continue;
            const game::SpellInfo& sp = Spell(spell);
            if (sp.level > kCursedGroundMaxLevel && self.terrain == kSpecialCursedGround) continue;
            if (sp.level > kRecantersCloakMaxLevel && recanter) continue;
            const std::optional<int32_t> mastery = adv::SpellExpertise(h, spell, self.terrain, t);
            const std::optional<int32_t> cost = adv::SpellCost(h, spell, def.army->types.data(), self.terrain, t);
            if (!mastery || !cost) return H3_REFUSED;
            if (*cost > self.mana) continue;
            Choice ch;
            ch.spell = spell;
            ch.mastery = *mastery;
            ch.power = power;
            ch.duration = duration;
            switch (sp.flags & kClassMask) {
            case kDirectDamage:
                if (!DamageSpellValue(self, ch, def)) return H3_REFUSED;
                break;
            case kOpeningDamage:
                if (round == 1 && !DamageSpellValue(self, ch, def)) return H3_REFUSED;
                break;
            case kMassDamage: {
                const Opt own = MassDamage(self, ch, self.hero), theirs = MassDamage(def, ch, self.hero);
                if (!own || !theirs) return H3_REFUSED;
                if (*own < self.total && *own < *theirs) ch.value = *theirs - *own;
                break;
            }
            case kEnchantment: EnchantmentChoice(self, ch, def); break;
            case kResurrection:
                if (spell == kResurrect || spell == kAnimateDead)
                    for (size_t i = self.creatures.size(); i-- > 0;) {
                        const Opt v = ResurrectionValue(self.creatures[i], ch, self.hero);
                        if (!v) return H3_REFUSED;
                        if (*v > ch.value) {
                            ch.value = *v;
                            ch.target = int32_t(i);
                        }
                    }
                break;
            default: break;
            }
            if (ch.value > best.value) {
                best = ch;
                bestCost = *cost;
            }
        }
        if (best.spell == -1) return true;
        self.mana -= bestCost;
        if (def.hero && HasCreature(def, kFamiliar)) def.mana += bestCost / kFamiliarManaDivisor;
        switch (Spell(best.spell).flags & kClassMask) {
        case kDirectDamage:
        case kOpeningDamage: return CastDamageSpell(self, best, def);
        case kMassDamage:
            if (!CastMassDamage(self, best, self.hero)) return H3_REFUSED;
            return CastMassDamage(def, best, self.hero);
        case kEnchantment: return CastEnchantment(self, best, def);
        case kResurrection:
            if (best.spell == kResurrect || best.spell == kAnimateDead) {
                AiMonster& m = self.creatures[size_t(best.target)];
                const Opt v = ResurrectionValue(m, best, self.hero);
                if (!v) return H3_REFUSED;
                const int32_t raised = *v / m.value;
                m.number += raised;
                m.totalValue += raised * m.value;
            }
            return true;
        default: return true;
        }
    }
    std::optional<bool> CastSpells(AiCombatData& self, AiCombatData& def, int32_t round) const {
        if (FastestSpeed(self) < FastestSpeed(def)) {
            if (!CastSpell(def, self, round)) return H3_REFUSED;
            return CastSpell(self, def, round);
        }
        if (!CastSpell(self, def, round)) return H3_REFUSED;
        return CastSpell(def, self, round);
    }

    // The fight.
    void Kill(AiCombatData& d) const {
        d.total = 0;
        for (size_t i = d.creatures.size(); i-- > 0;) {
            d.creatures[i].number = 0;
            d.creatures[i].totalValue = 0;
        }
    }
    Opt InflictMeleeDamage(AiCombatData& d, int32_t damage, int32_t start, int32_t limit) const {
        int32_t sum = 0;
        for (const AiMonster& m : d.creatures)
            if (m.category >= start && m.category <= limit) sum += m.totalValue;
        for (AiMonster& m : d.creatures) {
            if (m.category < start || m.category > limit) continue;
            const int32_t hits = m.totalValue;
            if (hits <= 0) continue;
            const int32_t share = Ftol(double(hits) * double(damage) / double(sum));
            sum -= hits;
            const Opt taken = TakeDamage(m, share);
            if (!taken) return H3_REFUSED;
            damage -= *taken;
            if (damage <= 0) break;
            if (sum <= 0) break;
        }
        return damage;
    }
    std::optional<bool> InflictDamage(AiCombatData& d, int32_t damage, int32_t blockerSpeed) const {
        d.total -= damage;
        if (d.total <= 0) {
            Kill(d);
            return true;
        }
        const Opt rest = InflictMeleeDamage(d, damage, 1, blockerSpeed);
        if (!rest) return H3_REFUSED;
        if (*rest != 0 && !InflictMeleeDamage(d, *rest, 0, 4)) return H3_REFUSED;
        return true;
    }
    // type_AI_combat_data::getAttack GOG 0x426390 (speedLimit, shootersBlocked).
    int32_t Attack(const AiCombatData& d, int32_t limit, bool shootersBlocked) const {
        int32_t value = 0;
        for (size_t i = d.creatures.size(); i-- > 0;) {
            const AiMonster& m = d.creatures[i];
            if (m.category > limit) continue;
            const double mod = !shootersBlocked && m.category == 0 ? m.rangedModifier : m.meleeModifier;
            value = Ftol(double(int32_t(uint32_t(m.number) * uint32_t(m.value))) * mod + double(value));
        }
        return mod::QcOverflowAttack(d.total, value);  // every use is a real call of the exe (SoD_SP's QCoverflow)
    }
    // type_AI_combat_data::getFinalMeleeValue GOG 0x426450.
    int32_t FinalMeleeValue(const AiCombatData& d) const {
        int32_t value = 0;
        for (size_t i = d.creatures.size(); i-- > 0;)
            value = Ftol(double(d.creatures[i].totalValue) * d.creatures[i].finalMeleeModifier + double(value));
        return value;
    }
    std::optional<bool> RangedCombat(AiCombatData& a, AiCombatData& d) const {
        const int32_t ours = Attack(a, 0, false), theirs = Attack(d, 0, false);
        if (!InflictDamage(a, theirs, 0)) return H3_REFUSED;
        return InflictDamage(d, ours, 0);
    }
    std::optional<bool> MeleeCombat(AiCombatData& a, int32_t speed, AiCombatData& d) const {
        const int32_t ours = Attack(a, speed, false), theirs = Attack(d, 4, true);
        if (!InflictDamage(a, theirs, speed)) return H3_REFUSED;
        return InflictDamage(d, ours, 0);
    }
    std::optional<bool> MeleeCombat(AiCombatData& a, AiCombatData& d) const {
        const int32_t ours = Attack(a, 4, true), theirs = Attack(d, 4, true);
        if (!InflictDamage(a, theirs, 0)) return H3_REFUSED;
        return InflictDamage(d, ours, 0);
    }
    // doGeneralMelee 0x4264d0; `called`: the out-of-line function (simulateCombat's call 0x426dd6), where SoD_SP's
    // FastBattleBugs hooks — chooseMelee's simulation inlines it.
    std::optional<bool> GeneralMelee(AiCombatData& a, AiCombatData& d, bool called = false) const {
        const float attacker = float(FinalMeleeValue(a)), target = float(FinalMeleeValue(d));
        if (called && mod::FastBattleBugs()) {  // LoHook 0x4265af, handler 0x1000f990: a side valued 0 or below has lost
            for (const auto& [side, value] : {std::pair<AiCombatData*, float>{&a, attacker}, {&d, target}})
                if (value <= 0.0f && side->total != 0) {
                    mod::NoteChange("FastBattleBugs: melee");
                    side->total = 0;
                }
        }
        if (attacker == 0.0f || target == 0.0f) return true;
        if (attacker > target) {
            Kill(d);
            const float ratio = float(double(target) / double(attacker) + 0.05);
            return InflictDamage(a, Ftol(double(ratio) * double(target)), 0);
        }
        Kill(a);
        const float ratio = float(double(attacker) / double(target) + 0.05);
        return InflictDamage(d, Ftol(double(ratio) * double(attacker)), 0);
    }
    std::optional<bool> ChooseMelee(const AiCombatData& self, const AiCombatData& enemy, int32_t current) const {
        int32_t index;
        for (index = int32_t(self.creatures.size()); index-- > 0;) {
            const AiMonster& m = self.creatures[size_t(index)];
            if (m.category > current || m.category == 0) continue;
            if (m.number > 0) break;
        }
        if (index < 0) return false;
        int32_t bestValue = 0, bestIndex = 0;
        for (int32_t meleeRound = kAiCombatRounds; meleeRound >= current; --meleeRound) {
            AiCombatData data = self, foe = enemy;
            int32_t round;
            for (round = current; round < meleeRound; ++round) {
                if (data.total <= 0 || foe.total <= 0) break;
                if (!CastSpells(data, foe, round) || !RangedCombat(data, foe)) return H3_REFUSED;
            }
            for (round = meleeRound; round < kAiCombatRounds; ++round) {
                if (data.total <= 0 || foe.total <= 0) break;
                if (!CastSpells(data, foe, round) || !MeleeCombat(data, round, foe)) return H3_REFUSED;
            }
            if (!GeneralMelee(data, foe)) return H3_REFUSED;
            int32_t value = data.total;
            if (value == 0) value = -foe.total;
            if (meleeRound == kAiCombatRounds || bestValue < value) {
                bestValue = value;
                bestIndex = meleeRound;
            }
        }
        return int16_t(bestIndex) == current;
    }
};

// type_AI_combat_data::initializeCreatures(baseModifier, enemyHero).
std::optional<bool> InitializeCreatures(AiCombatData& d, double baseModifier, const game::HeroState* enemy,
                                        const CombatContext& c) {
    const game::HeroState* h = d.hero;
    auto skill = [](const game::HeroState& x, int k) -> int32_t {
        const int8_t v = x.primarySkill[k];
        return v > kPrimarySkillCap ? kPrimarySkillCap : v < 1 ? 0 : v;
    };
    d.tacticsAdvantage = h ? h->secSkill[Raw(SecondarySkill::Tactics)] : 0;
    if (enemy) {
        d.tacticsAdvantage -= enemy->secSkill[Raw(SecondarySkill::Tactics)];
        if (d.tacticsAdvantage < 0) d.tacticsAdvantage = 0;
    }
    double force = baseModifier;
    if (h) {
        int32_t attack = skill(*h, Raw(PrimarySkill::Attack)), defense = skill(*h, Raw(PrimarySkill::Defense));
        if (enemy) {
            const int32_t enemyDefense = skill(*enemy, Raw(PrimarySkill::Defense));
            attack -= enemyDefense < attack ? enemyDefense : attack;
            const int32_t enemyAttack = skill(*enemy, Raw(PrimarySkill::Attack));
            defense -= enemyAttack < defense ? enemyAttack : defense;
        }
        const double d1 = std::sqrt(double(defense) * 0.05 + 1.0);
        force = std::sqrt(double(attack) * 0.05 + 1.0) * d1 * baseModifier;
    }
    const double archery = h ? double(ArcheryFactor(*h, c)) / 5.0 : 0.2;
    int32_t speedBonus = 0;
    if (h) {
        const std::optional<int32_t> bonus = CombatSpeedBonus(*h, c);
        if (!bonus) return H3_REFUSED;
        speedBonus = *bonus;
    }
    d.total = 0;
    d.creatures.clear();
    for (int32_t i = 0; i < kHeroArmySlots; ++i) {
        const int32_t type = d.army->types[size_t(i)];
        if (type == -1) continue;
        const std::optional<CreatureStats> row = CreatureStatsAt(c, type);  // the exe's row past the table (UI round 22)
        if (!row) return H3_REFUSED;
        const CreatureStats& traits = *row;
        double hitPoints = double(traits.hitPoints);
        if (h) {
            const std::optional<int32_t> bonus = HitPointBonus(*h, type, c);
            if (!bonus) return H3_REFUSED;
            hitPoints = double(*bonus) + hitPoints;
        }
        const int32_t speed = traits.speed + speedBonus;
        AiMonster m;
        m.index = i;
        m.type = type;
        m.number = d.army->counts[size_t(i)];
        m.originalNumber = m.number;
        m.speed = speed;
        m.value = Ftol(std::sqrt(hitPoints / double(traits.hitPoints)) * double(traits.fightValue) * force);
        m.totalValue = int32_t(uint32_t(m.value) * uint32_t(m.number));
        int32_t category = 0;
        if (!(traits.flags & kShooter)) {
            int32_t divisor = speed;
            if (speed == 0) {  // division by zero, unless SoD_SP's guard makes the divisor 1
                if (!mod::ZeroSpeedDivisorGuard()) return H3_REFUSED;
                divisor = 1;
            }
            category = (speed + 2 * (7 - d.tacticsAdvantage)) / divisor;
            if (category > 4) category = 4;
            if (d.wallSpeedLimit > category && !(traits.flags & kFlyer)) category = d.wallSpeedLimit;
        }
        m.category = category;
        m.valuePerHit = double(m.value) / hitPoints;
        m.meleeModifier = 0.2;
        m.finalMeleeModifier = 1.0;
        m.rangedModifier = 0.0;
        if (category == 0) {
            if (!(traits.flags & kNoMeleePenalty)) {
                m.meleeModifier = 0.1;
                m.finalMeleeModifier = 0.7;
            }
            m.rangedModifier = archery;
            if (traits.flags & kDoubleAttack) m.rangedModifier = archery + archery;
            if (d.wallArcheryPenalty && type != Raw(CreatureId::ArchMage)) m.rangedModifier = m.rangedModifier / 2.0;
        }
        d.total = mod::QcOverflowTotal(int32_t(uint32_t(d.total) + uint32_t(m.totalValue)));
        d.creatures.push_back(m);
    }
    Vc6Sort(d.creatures, [](const AiMonster& a, const AiMonster& b) { return a.value < b.value; });
    return true;
}

}  // namespace

std::optional<AiCombatData> MakeAiCombatData(const game::HeroState* hero, AiArmy* army, double baseModifier,
                                             const game::HeroState* enemyHero, const AiTown* enemyTown,
                                             std::optional<int32_t> cellSpecial, const CombatContext& c) {
    AiCombatData d;
    d.hero = hero;
    d.army = army;
    // Inlined here: NewmapCell::getSpecialTerrain GOG 0x4fce20 (cellSpecial, the callers' value of the cell)
    // Inlined here: type_AI_combat_data::checkWallArcheryPenalty GOG 0x424790
    d.wallArcheryPenalty = 0;
    d.wallSpeedLimit = 0;
    if (enemyTown) {
        const uint64_t built = enemyTown->built;
        if ((built >> Raw(BuildingId::Fort)) & 1) d.wallArcheryPenalty = 1, d.wallSpeedLimit = 4;
        if ((built >> Raw(BuildingId::Citadel)) & 1) d.wallArcheryPenalty = 1, d.wallSpeedLimit = 5;
        if ((built >> Raw(BuildingId::Castle)) & 1) d.wallArcheryPenalty = 1, d.wallSpeedLimit = 6;
        if (hero) {
            if (hero->availableSpells[Raw(SpellId::Earthquake)]) {
                d.wallArcheryPenalty = 0;
                d.wallSpeedLimit = 0;
            }
            if (d.wallSpeedLimit > 0) {
                d.wallSpeedLimit = int16_t(d.wallSpeedLimit - hero->secSkill[Raw(SecondarySkill::Ballistics)]);
                if (d.wallSpeedLimit < 2) d.wallSpeedLimit = 2;
            }
        }
        if (d.wallSpeedLimit > 4) d.wallSpeedLimit = 4;
    }
    d.enemyHero = enemyHero;
    d.mana = hero ? hero->spellPoints : 0;
    const game::HeroTables& t = *c.tables;
    d.canCastSpells = 1;
    if (!hero || !game::WearsArtifact(*hero, Raw(ArtifactId::Spellbook), t)) d.canCastSpells = 0;
    if (hero && game::WearsArtifact(*hero, Raw(ArtifactId::OrbOfInhibition), t)) d.canCastSpells = 0;
    d.terrain = -1;
    if (cellSpecial) {
        switch (FromRaw<ObjectType>(*cellSpecial)) {
        case ObjectType::MagicPlains1: d.terrain = kSpecialMagicPlains; break;
        case ObjectType::LucidPools: d.terrain = kSpecialLucidPools; break;
        case ObjectType::FieryFields: d.terrain = kSpecialFieryFields; break;
        case ObjectType::Rocklands: d.terrain = kSpecialRocklands; break;
        case ObjectType::MagicClouds: d.terrain = kSpecialMagicClouds; break;
        case ObjectType::CursedGround:
            d.terrain = kSpecialCursedGround;
            if (c.mapKind < 2) d.canCastSpells = 0;
            break;
        case ObjectType::Garrison: d.canCastSpells = 0; break;
        default: break;
        }
    }
    if (enemyHero && game::WearsArtifact(*enemyHero, Raw(ArtifactId::OrbOfInhibition), t)) d.canCastSpells = 0;
    if (!InitializeCreatures(d, baseModifier, enemyHero, c)) return H3_REFUSED;
    return d;
}

std::optional<bool> SimulateAiCombat(AiCombatData& attacker, AiCombatData& defender, const CombatContext& c) {
    // GOG inlines doMeleeCombat / doRangedCombat with their inflictDamage copies here; ours: MeleeCombat /
    // RangedCombat -> Sim::InflictDamage, which calls Sim::Kill and Sim::InflictMeleeDamage.
    // Inlined here: type_AI_combat_data::kill GOG 0x4262b0
    // Inlined here: type_AI_combat_data::inflictMeleeDamage GOG 0x426170
    const Sim s{c};
    for (int32_t round = 1; round < kAiCombatRounds; ++round) {
        if (attacker.total <= 0 || defender.total <= 0) break;
        const std::optional<bool> we = s.ChooseMelee(attacker, defender, round);
        if (!we) return H3_REFUSED;
        const std::optional<bool> they = s.ChooseMelee(defender, attacker, round);
        if (!they) return H3_REFUSED;
        if (!s.CastSpells(attacker, defender, round)) return H3_REFUSED;
        std::optional<bool> ok;
        if (*we)
            ok = *they ? s.MeleeCombat(attacker, defender) : s.MeleeCombat(attacker, round, defender);
        else
            ok = *they ? s.MeleeCombat(defender, attacker) : s.RangedCombat(attacker, defender);
        if (!ok || s.unknownRead) return H3_REFUSED;
    }
    const std::optional<bool> done = s.GeneralMelee(attacker, defender, true);
    if (s.unknownRead) return H3_REFUSED;
    return done;
}

void AdjustAiArmy(AiCombatData& d) {
    // not called here: advManager::heroLoses GOG 0x4ac930 - by design: adjustArmy(true)'s hero loss (a side left
    // with nothing) is AiQuickCombat's adjust step (hooks->heroLoses right after this); AiValueOfCombat's
    // adjustArmy(true) runs only with a total above 0, aiAutoCombat's is adjustArmy(false).

    // Inlined here: armyGroup::dismiss GOG 0x44ab60 (the emptied slots: type -1, count 0)
    // adjustArmy(true)'s advManager::heroLoses GOG 0x4ac930 (a hero left with nothing) is the aftermath's: the
    // QuickCombatHooks' heroLoses.
    AiArmy& a = *d.army;
    if (d.total == 0) {
        for (size_t i = 0; i < kHeroArmySlots; ++i) {
            a.types[i] = -1;
            a.counts[i] = 0;
        }
        return;
    }
    for (size_t i = d.creatures.size(); i-- > 0;) {
        const AiMonster& m = d.creatures[i];
        if (m.index < 0) continue;
        if (m.number == 0) {
            a.types[size_t(m.index)] = -1;
            a.counts[size_t(m.index)] = 0;
        } else {
            a.counts[size_t(m.index)] = m.number;
        }
    }
}

std::optional<bool> AiAutoCombat(game::HeroState* attackingHero, game::HeroState* defendingHero, AiArmy& attackingArmy,
                                 AiArmy& defendingArmy, const AiTown* defendingTown, std::optional<int32_t> cellSpecial,
                                 const CombatContext& c, Random& rng) {
    const float attackerLuck = float(double(rng.Range(75, 125)) / double(100.0f));
    const float defenderModifier = float(double(rng.Range(75, 125)) / double(100.0f));
    std::optional<AiCombatData> attacker =
        MakeAiCombatData(attackingHero, &attackingArmy, attackerLuck, defendingHero, defendingTown, cellSpecial, c);
    if (!attacker) return H3_REFUSED;
    std::optional<AiCombatData> defender =
        MakeAiCombatData(defendingHero, &defendingArmy, defenderModifier, attackingHero, nullptr, cellSpecial, c);
    if (!defender) return H3_REFUSED;
    if (!SimulateAiCombat(*attacker, *defender, c)) return H3_REFUSED;
    AdjustAiArmy(*attacker);
    AdjustAiArmy(*defender);
    if (!attackingHero) return H3_REFUSED;  // the mana is written through null
    attackingHero->spellPoints = int16_t(attacker->mana);
    if (defendingHero) defendingHero->spellPoints = int16_t(defender->mana);
    return true;
}

std::optional<bool> AutoResolveCombat(Battle& b, const AutoResolveInputs& in, const CombatContext& c, Random& rng) {
    if (!b.hasArmyGroup[0] || !b.hasArmyGroup[1]) return H3_REFUSED;
    AiArmy local[kSides];
    for (size_t side = 0; side < kSides; ++side) {
        local[side].types = b.armyGroupTypes[side];
        local[side].counts = b.armyGroupCounts[side];
    }
    if (!AiAutoCombat(in.heroes[0], in.heroes[1], local[0], local[1], in.town, in.cellSpecial, c, rng))
        return H3_REFUSED;
    // The two copies lie one after the other: a slot past 6 reads the next copy's fields.
    int32_t flat[kSides * kFlatPerSide];
    for (size_t side = 0; side < kSides; ++side)
        for (size_t i = 0; i < kHeroArmySlots; ++i) {
            flat[side * kFlatPerSide + i] = local[side].types[i];
            flat[side * kFlatPerSide + kHeroArmySlots + i] = local[side].counts[i];
        }
    for (int32_t side = 0; side < kSides; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            if (s.count <= 0 || (s.info.flags & kSiegeWeapon) || s.slotIndex < 0) continue;
            const int32_t k = side * kFlatPerSide + kHeroArmySlots + s.slotIndex;
            if (k >= kSides * kFlatPerSide) return H3_REFUSED;
            s.count = flat[k];
            if (s.count == 0) s.info.flags |= kStackGone;
        }
    return true;
}

namespace {

uint8_t IsHuman(int32_t player, const AiCombatWorld& w) {
    if (player < 0 || player >= kPlayerSlots) player = 0;
    return w.isHuman[size_t(player)];
}

// hero::belongsToHuman GOG 0x4d9050 over the battle world's human flags.
bool BelongsToHuman(const game::HeroState& h, const AiCombatWorld& w) { return h.owner >= 0 && IsHuman(h.owner, w); }

// VictoryConditionStruct::appliesToPlayer(player): for computers too, or some human player of the player's team.
bool AppliesToPlayer(int32_t player, const AiCombatWorld& w) {
    if (w.victoryForComputer) return true;
    int32_t team = player;
    if (player >= 0) team = player < kPlayerSlots ? w.teams[size_t(player)] : 0;
    if (team < 0) return false;
    for (int32_t p = 0; p < kPlayerSlots; ++p)
        if (w.teams[size_t(p)] == team && IsHuman(p, w)) return true;
    return false;
}

std::optional<int32_t> ArmyAiValue(const AiArmy& a, const CombatContext& c) {
    uint32_t total = 0;
    for (size_t i = 0; i < kHeroArmySlots; ++i) {
        const int32_t t = a.types[i];
        if (t == -1) continue;
        const std::optional<CreatureStats> row = CreatureStatsAt(c, t);  // the exe's row past the table (UI round 22)
        if (!row) return H3_REFUSED;
        total += uint32_t(row->aiValue) * uint32_t(a.counts[i]);
    }
    return mod::QcOverflowArmyValue(int32_t(total));  // a real call of the exe at every use (SoD_SP's QCoverflow)
}

AiArmy HeroArmy(const game::HeroState& h) {
    AiArmy a;
    for (size_t i = 0; i < kHeroArmySlots; ++i) {
        a.types[i] = h.armyTypes[i];
        a.counts[i] = h.armyCounts[i];
    }
    return a;
}

void PutHeroArmy(game::HeroState& h, const AiArmy& a) {
    for (size_t i = 0; i < kHeroArmySlots; ++i) {
        h.armyTypes[i] = a.types[i];
        h.armyCounts[i] = a.counts[i];
    }
}

// armyGroup::add(type, count, -1): the slot of that type, else the first empty one.
void GroupAdd(AiArmy& a, int32_t type, int32_t count) {
    game::ArmyGroupAdd(a.types.data(), a.counts.data(), type, count);
}

}  // namespace

std::optional<int32_t> ExperienceValueOfStack(const AiArmy& a, bool hero, const CombatContext& c) {
    uint32_t total = 0;
    for (size_t i = 0; i < kHeroArmySlots; ++i) {
        if (a.counts[i] <= 0) continue;
        const int32_t t = a.types[i];
        // akCreatureTypeTraits[type].hitPoints unchecked: an empty slot (-1) with a count (hacked maps) reads the
        // records before the table (CombatConstants::hitPointsBefore); further out stays refused.
        int32_t hp = 0;
        if (t >= -kHitPointsBefore && t < 0) {
            hp = c.constants->hitPointsBefore[t + kHitPointsBefore];
        } else {
            const std::optional<CreatureStats> row = CreatureStatsAt(c, t);  // the exe's row past the table (UI round 22)
            if (!row) return H3_REFUSED;
            hp = row->hitPoints;
        }
        total += uint32_t(hp) * uint32_t(a.counts[i]);
    }
    if (hero) total += kHeroExperienceValue;
    return int32_t(total);
}

std::optional<double> ValueOfExperience(const game::HeroState& h, const AiArmy& army, const AiCombatWorld& w,
                                        const CombatContext& c) {
    // Inlined here: armyGroup::getAIValue GOG 0x44ac80 (ArmyAiValue)
    // Inlined here: hero::getExperienceIncrement GOG 0x4da420 (ExperienceForLevel(level + 1) - ExperienceForLevel(level))
    const std::optional<int32_t> next = game::ExperienceForLevel(h.level + 1, *w.levels);
    const std::optional<int32_t> now = game::ExperienceForLevel(h.level, *w.levels);
    const std::optional<int32_t> value = ArmyAiValue(army, c);
    if (!next || !now || !value) return H3_REFUSED;
    const int32_t increment = int32_t(uint32_t(*next) - uint32_t(*now));
    const float divisor = float(int32_t(uint32_t(increment) * 40u));
    // A zero divisor (an increment of 0 or a multiple of 2^30: hacked levels) is a masked x87 zero divide: an
    // infinity (the IEEE division below gives the same; R-3); the callers' _ftol (a 64-bit FISTP) turns it into the
    // integer indefinite, low 32 bits 0.
    return (double(float(w.heroGoldCost)) + double(float(*value))) / double(divisor);
}

float AttackBonus(int16_t player, const AiCombatWorld& w) {
    // Inlined here: game::isHuman GOG 0x4ce940 (IsHuman)
    if (player < 0) return 0.0f;
    return IsHuman(player, w) ? w.attackHumanBonus : w.attackComputerBonus;
}

bool CreateSkeletons(const game::HeroState& h, const AiArmy& dead, AiArmy& destination, const AiCombatWorld& w,
                     const CombatContext& c) {
    const std::optional<float> f = NecromancyFactor(h, true, c, *w.towns);
    if (!f) return false;
    if (*f <= 0.0f) return true;
    const float factor = float(double(*f) + double(0.02f));
    const int32_t raisedType = NecromancyCreature(h, c);
    const int32_t raisedHp = (*c.creatures)[size_t(raisedType)].hitPoints;
    if (raisedHp == 0) return false;
    const float raisedHpF = float(raisedHp);
    uint32_t total = 0;
    for (size_t i = 0; i < kHeroArmySlots; ++i) {
        const int32_t count = dead.counts[i];
        const int32_t t = dead.types[i];
        int32_t hp;
        if (count == 0) {
            hp = 0;  // an empty slot reads a record before the table: times a count of 0 it raises nothing
        } else if (const std::optional<CreatureStats> row = CreatureStatsAt(c, t)) {
            hp = row->hitPoints;  // the table's, or the exe's row past it (UI round 22)
        } else {
            return false;
        }
        if (hp > raisedHp) hp = raisedHp;
        const float dead = float(int32_t(uint32_t(hp) * uint32_t(count)));
        int32_t raised = Ftol(double(dead) * double(factor) / double(raisedHpF));
        if (raised > count) raised = count;
        total += uint32_t(raised);
    }
    if (int32_t(total) < 1) total = 1;
    GroupAdd(destination, raisedType, int32_t(total));
    return true;
}

std::optional<int32_t> AiValueOfCombat(const game::HeroState* attackingHero, const game::HeroState* defendingHero,
                                       const AiArmy& defendingArmy, const AiTown* defendingTown,
                                       std::optional<int32_t> cellSpecial, const AiCombatWorld& w,
                                       const CombatContext& c) {
    // Inlined here: armyGroup::getAIValue GOG 0x44ac80 (ArmyAiValue)
    // Inlined here: game::isHuman GOG 0x4ce940 (IsHuman, BelongsToHuman)
    if (!attackingHero) return H3_REFUSED;
    const game::HeroState& a = *attackingHero;
    AiArmy localArmy = HeroArmy(a);
    double aggression = double(a.aiAggressiveness);
    AiArmy localDefender = defendingArmy;
    double defenderLuck = 1.25;
    if (w.victoryType == kVictoryDefeatHero && w.victoryHeroId == a.id) aggression *= 0.5;
    bool human = BelongsToHuman(a, w);
    if (defendingHero && BelongsToHuman(*defendingHero, w)) human = true;
    if ((defendingTown && defendingTown->owner >= 0 && IsHuman(defendingTown->owner, w)) || human) {
        if (w.difficulty < 0 || w.difficulty > kHardestDifficulty) return H3_REFUSED;
        defenderLuck = kDefenseEstimates[size_t(w.difficulty)];
    }
    std::optional<AiCombatData> attacker =
        MakeAiCombatData(attackingHero, &localArmy, aggression, defendingHero, defendingTown, cellSpecial, c);
    if (!attacker) return H3_REFUSED;
    std::optional<AiCombatData> defender =
        MakeAiCombatData(defendingHero, &localDefender, defenderLuck, attackingHero, nullptr, cellSpecial, c);
    if (!defender) return H3_REFUSED;
    if (!SimulateAiCombat(*attacker, *defender, c)) return H3_REFUSED;
    if (attacker->total == 0) return -1000000000;
    {
        // SoD_SP's QCoverflow in single player (call hook 0x4274d4): adjustArmy may not raise a surviving count.
        const bool keep = mod::QcOverflowKeepCounts();
        const AiArmy before = localArmy;
        AdjustAiArmy(*attacker);
        if (keep)
            for (size_t i = 0; i < kHeroArmySlots; ++i)
                if (localArmy.types[i] != -1 && before.counts[i] < localArmy.counts[i]) {
                    mod::NoteChange("QCoverflow: aiValueOfCombat's adjustArmy");
                    localArmy.counts[i] = before.counts[i];
                }
    }
    const std::optional<int32_t> exp = ExperienceValueOfStack(defendingArmy, false, c);
    const std::optional<double> bonus = ExperienceBonusFactor(a, c);
    if (!exp || !bonus) return H3_REFUSED;
    const int32_t experience = Ftol(*bonus * double(float(*exp)));
    const std::optional<double> worth = ValueOfExperience(a, localArmy, w, c);
    if (!worth) return H3_REFUSED;
    int32_t value = Ftol(*worth * double(float(experience)));
    if (!CreateSkeletons(a, defendingArmy, localArmy, w, c)) return H3_REFUSED;
    const std::optional<int32_t> original = ArmyAiValue(HeroArmy(a), c);
    const std::optional<int32_t> left = ArmyAiValue(localArmy, c);
    if (!original || !left) return H3_REFUSED;
    const int32_t loss = int32_t(uint32_t(*original) - uint32_t(*left));
    value = int32_t(uint32_t(value) - uint32_t(loss));
    if (value < 0 && int32_t(uint32_t(loss) * 4u) < *original) value = 0;
    if (defendingHero || defendingTown) {
        int16_t player = -1;
        if (defendingHero) player = defendingHero->owner;
        if (defendingTown) player = defendingTown->owner;
        const std::optional<int32_t> armyValue = ArmyAiValue(defendingArmy, c);
        if (!armyValue) return H3_REFUSED;
        value = Ftol(double(AttackBonus(player, w)) * double(float(*armyValue)) + double(float(value)));
        if (defendingHero) {
            if (w.victoryType == kVictoryDefeatHero && w.victoryHeroId == defendingHero->id &&
                AppliesToPlayer(w.localPlayer, w))
                value = int32_t(uint32_t(value) + kVictoryHeroValue);
            if (w.lossType == kLossLoseHero && w.lossHeroId == defendingHero->id)
                value = int32_t(uint32_t(value) + kVictoryHeroValue);
        }
    }
    return value;
}

namespace {

// hero::transferArtifacts GOG 0x4e23d0 (src) on `to`: src's artifacts but the Grail, the spellbook and the war machines
// into to's backpack (body slots first, then the backpack from its end), each removed from src; it stops at the first
// one the backpack does not take. false: not reproduced (AddToBackpack's or RemoveArtifact's refusals).
bool TransferArtifacts(game::HeroState& to, game::HeroState& src, const game::HeroTables& t) {
    auto kept = [](int32_t id) {
        return id == -1 || id == Raw(ArtifactId::Grail) || id == Raw(ArtifactId::Spellbook) ||
               (id >= Raw(ArtifactId::Catapult) && id <= Raw(ArtifactId::FirstAidTent));  // the war machines
    };
    for (int slot = 0; slot < game::kArtifactSlotCount; ++slot) {
        const game::HeroArtifact a = src.bodyArtifacts[slot];
        if (kept(a.id)) continue;
        const int added = game::AddToBackpack(to, a);
        if (added < 0) return false;
        if (added == 0) return true;
        if (!game::RemoveArtifact(src, slot, t)) return false;
    }
    for (int i = game::kBackpackSize - 1; i >= 0; --i) {
        const game::HeroArtifact a = src.backpack[i];
        if (kept(a.id)) continue;
        const int added = game::AddToBackpack(to, a);
        if (added < 0) return false;
        if (added == 0) return true;
        game::RemoveBackpackArtifact(src, int16_t(i));
    }
    return true;
}

// doAftermath's Eagle Eye: with the skill and a spellbook, the first spell the loser has and the winner lacks of a level
// up to Eagle Eye + 1, with flag 1, and of a level up to Wisdom + 2 is learned.
void AiEagleEye(game::HeroState& winner, const game::HeroState& loser, const CombatContext& c) {
    const int32_t eagle = winner.secSkill[11];
    if (eagle <= 0 || !game::WearsArtifact(winner, 0, *c.tables)) return;
    for (int spell = 0; spell < game::kHeroSpellCount; ++spell) {
        if (!loser.availableSpells[spell] || winner.availableSpells[spell]) continue;
        const game::SpellInfo& info = (*c.spells)[size_t(spell)];
        if (eagle + 1 < info.level || !(info.flags & kSpellBattle)) continue;
        if (info.level <= winner.secSkill[Raw(SecondarySkill::Wisdom)] + 2) {
            game::AddSpell(winner, spell);
            return;
        }
    }
}

}  // namespace

std::optional<bool> AiQuickCombat(game::HeroState& attackingHero, game::HeroState* defendingHero, AiArmy& defendingArmy,
                                  const AiTown* defendingTown, std::optional<int32_t> cellSpecial,
                                  const AiCombatWorld& w, game::HeroLevelWorld& level, const CombatContext& c,
                                  Random& rng, const QuickCombatHooks* hooks) {
    const float attackerModifier = float(double(rng.Range(75, 125)) / double(100.0f));
    const float defenderModifier = float(double(rng.Range(75, 125)) / double(100.0f));
    AiArmy army = HeroArmy(attackingHero);  // the hero's own army group, written back below
    std::optional<AiCombatData> attacker =
        MakeAiCombatData(&attackingHero, &army, attackerModifier, defendingHero, defendingTown, cellSpecial, c);
    if (!attacker) return H3_REFUSED;
    std::optional<AiCombatData> defender =
        MakeAiCombatData(defendingHero, &defendingArmy, defenderModifier, &attackingHero, nullptr, cellSpecial, c);
    if (!defender) return H3_REFUSED;
    if (!SimulateAiCombat(*attacker, *defender, c)) return H3_REFUSED;
    const bool won = attacker->total > 0;
    // type_AI_combat_data::doAftermath(loser, town) of the winner; the level-ups see the army before the battle.
    AiCombatData& wd = won ? *attacker : *defender;
    AiCombatData& ld = won ? *defender : *attacker;
    game::HeroState* wh = won ? &attackingHero : defendingHero;
    game::HeroState* lh = won ? defendingHero : &attackingHero;
    AiArmy& wa = won ? army : defendingArmy;
    AiArmy& la = won ? defendingArmy : army;
    const AiTown* town = won ? defendingTown : nullptr;
    const game::HeroTables& t = *c.tables;
    if (wh) wh->spellPoints = int16_t(wd.mana);
    if (lh) lh->spellPoints = int16_t(ld.mana);
    if (wd.total > 0) {
        if (wh) {
            bool retreated = false;
            // rng: GOG 0x426f3a (type_AI_combat_data::doAftermath)
            if (lh && rng.Range(0, kPercentMax) < kLoserRetreatPercent) retreated = true;
            const std::optional<int32_t> exp = ExperienceValueOfStack(la, lh && !retreated, c);
            const std::optional<double> bonus = ExperienceBonusFactor(*wh, c);
            if (!exp || !bonus) return H3_REFUSED;
            const int32_t experience = Ftol(*bonus * double(float(*exp)));
            // giveExperience(exp, 1, 1): a local human winner at the level cap gets the limit's window (level.limitWindow).
            if (!game::GiveExperience(*wh, experience, true, level, true)) return H3_REFUSED;
            if (lh) RemoveArtifactById(*lh, Raw(ArtifactId::Grail), t);
            // The loser takes the winner's artifacts: the original's mistake. HD+'s bytes at 0x426fa2 (ENG) swap the two.
            const bool swapped = mod::HdPlus();
            if (swapped && !retreated && lh) mod::NoteChange("HD+: the winner takes the artifacts");
            if (!retreated && lh && !TransferArtifacts(swapped ? *wh : *lh, swapped ? *lh : *wh, t)) return H3_REFUSED;
            if (town) {
                if (!hooks || !hooks->claimTown || !hooks->claimTown(town->number, wh->owner)) return H3_REFUSED;
                // claimTown clears the town's army, but leaves a town of the same owner at once (an unowned hero at a
                // neutral town): then the army is still there for createSkeletons with AINecromancy.
                if (hooks->townArmy && town->owner != wh->owner) la = AiArmy{};
            }
        }
    } else if (wh) {
        RemoveArtifactById(*wh, Raw(ArtifactId::Grail), t);
    }
    // adjustArmy GOG 0x424880 (true) of the winner, then of the loser: a side with nothing left loses its hero.
    // SoD_SP's AINecromancy moves the loser's to the end (LoHook 0x426fe4 skips it, the HiHook on doAftermath 0x426ee0
    // calls it after): createSkeletons then sees the loser's army as it was.
    const bool loserLast = mod::AiNecromancyLoserLast();
    auto adjust = [&](bool winner) {
        AiCombatData& d = winner ? wd : ld;
        game::HeroState* h = winner ? wh : lh;
        AiArmy& a = winner ? wa : la;
        AdjustAiArmy(d);
        if (!h) return true;
        PutHeroArmy(*h, a);
        if (d.total == 0) {
            if (!hooks || !hooks->heroLoses || !hooks->heroLoses(*h)) return false;
            a = HeroArmy(*h);
        }
        return true;
    };
    if (!adjust(true)) return H3_REFUSED;
    if (!loserLast && !adjust(false)) return H3_REFUSED;
    if (wd.total > 0 && wh) {
        if (!CreateSkeletons(*wh, la, wa, w, c)) return H3_REFUSED;
        PutHeroArmy(*wh, wa);
        if (lh) AiEagleEye(*wh, *lh, c);
    }
    if (wh) ApplyBattleTemps(*wh);
    if (lh) ApplyBattleTemps(*lh);
    if (loserLast && !adjust(false)) return H3_REFUSED;
    return won;
}

}  // namespace h3::combat
