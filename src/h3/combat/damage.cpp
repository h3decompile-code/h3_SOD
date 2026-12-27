#include "h3/combat/damage.h"
#include "h3/core/refusal.h"
#include "h3/mod/options.h"

#include <cmath>
#include <cstdio>

namespace h3::combat {

namespace {

// Immediates of the damage code (balance; the .rdata constants are in battle_stack.h).
constexpr int32_t kDeathBlowChance = 20;      // Dread Knight: percent
constexpr int32_t kGoldGolemPercent = 15;     // the spell damage a Gold Golem takes
constexpr int32_t kDiamondGolemDivisor = 20;  // a Diamond Golem takes 1/20
constexpr int32_t kShotRangeHexes = 10;      // a shot farther than this is not optimal (half damage)
constexpr int32_t kSlayerAttack = 8;         // Slayer's attack bonus against its kings
constexpr int32_t kMoatDefensePenalty = 3;   // defense lost by a stack standing in the moat
constexpr int32_t kPrimarySkillCap = 99;     // the ballista's damage reads the hero's attack up to 99
constexpr int32_t kDamageRolls = 10;         // more creatures than this: 10 rolls scaled to the count
constexpr int32_t kLuckChanceCap = 3;        // luck above 3 rolls as 3
constexpr int32_t kLuckDie = 24;             // good luck: luck in 24

bool Wears(const game::HeroState& h, ArtifactId artifact, const CombatContext& c) {
    return game::WearsArtifact(h, Raw(artifact), *c.tables);
}

const game::HeroSpecialty& Spec(const game::HeroState& h, const CombatContext& c) {
    return (*c.tables->specialties)[size_t(h.id)];
}

// 32-bit wrapping arithmetic as in the original.
int32_t Add(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }
int32_t Sub(int32_t a, int32_t b) { return int32_t(uint32_t(a) - uint32_t(b)); }
int32_t Mul(int32_t a, int32_t b) { return int32_t(uint32_t(a) * uint32_t(b)); }

// A secondary skill factor with the skill specialty: (level * 0.05f + 1) * f, rounded to a float (x87, FSTP float).
float SkillFactor(const game::HeroState& h, const float* table, SecondarySkill skill, const CombatContext& c) {
    const int8_t level = h.secSkill[Raw(skill)];
    float f = table[level + kSignedByteBias];
    if (level > 0) {
        const game::HeroSpecialty& spec = Spec(h, c);
        if (spec.type == Raw(SpecialtyType::Skill) && spec.bonusId == Raw(skill))
            f = float((double(float(h.level)) * double(kLevelStep) + double(kOneF)) * double(f));
    }
    return f;
}

bool Has(const BattleStack& s, int spell) { return s.spellDuration[spell] != 0; }

// The double-wide stack's hex towards the enemy (army::getSecondGridIndex inline): position + (orientation ? 1 : -1).
int32_t OtherHex(const BattleStack& s) { return s.position + (s.orientation != 0 ? 1 : -1); }

// The hex distance shotIsNotOptimal computes (columns x, rows y; odd rows shifted).
int32_t HexDistance(int32_t from, int32_t to) {
    const int32_t x1 = from % kHexColumns, y1 = from / kHexColumns;
    const int32_t x2 = to % kHexColumns, y2 = to / kHexColumns;
    const int32_t a = (y1 + 1) / 2 - (y2 + 1) / 2 - x1 + x2;
    const int32_t b = y2 / 2 - y1 / 2 - x1 + x2;
    const int32_t aa = a < 0 ? -a : a, bb = b < 0 ? -b : b;
    if ((a < 0) == (b < 0)) return aa < bb ? bb : aa;
    return aa + bb;
}

std::string FormatRounded(int32_t value, int32_t reference) {  // formatRounded 0x4931d0 (0x493420)
    // Inlined here: formatString GOG 0x50c600 (snprintf)
    char buf[32];
    if (reference < 1000) {
        std::snprintf(buf, sizeof buf, "%d", value);
    } else if (reference < 10000 && ((value + 50) / 100) % 10 != 0) {
        const int32_t v = (value + 50) / 100;
        std::snprintf(buf, sizeof buf, "%d.%dk", v / 10, v % 10);
    } else if (reference < 10000) {
        std::snprintf(buf, sizeof buf, "%dk", ((value + 50) / 100) / 10);
    } else {
        std::snprintf(buf, sizeof buf, "%dk", (value + 500) / 1000);
    }
    return buf;
}

}  // namespace

float ArcheryFactor(const game::HeroState& h, const CombatContext& c) {
    float f = c.constants->archery[h.secSkill[Raw(SecondarySkill::Archery)] + kSignedByteBias];
    if (h.secSkill[Raw(SecondarySkill::Archery)] > 0) {
        f = SkillFactor(h, c.constants->archery, SecondarySkill::Archery, c);
        if (Wears(h, ArtifactId::BowOfElvenCherrywood, c)) f = float(double(f) + double(kLevelStep));     // Bow of Elven Cherrywood
        if (Wears(h, ArtifactId::BowstringOfTheUnicornsMane, c)) f = float(double(f) + double(kBowstring));     // Bowstring of the Unicorn's Mane
        if (Wears(h, ArtifactId::AngelFeatherArrows, c)) f = float(double(f) + double(kAngelFeather));  // Angel Feather Arrows
    }
    return f;
}

float OffenseFactor(const game::HeroState& h, const CombatContext& c) {
    return SkillFactor(h, c.constants->offense, SecondarySkill::Offense, c);
}

double ArmorerFactor(const game::HeroState& h, const CombatContext& c) {
    float f = SkillFactor(h, c.constants->armorer, SecondarySkill::Armorer, c);
    if (f > kOneF) f = 1.0f;
    return double(kOneF) - double(f);
}

std::optional<int32_t> HeroSpellBonus(const game::HeroState& h, int32_t spell, int32_t creatureLevel, int32_t base,
                                      const CombatContext& c) {
    const game::HeroSpecialty& spec = Spec(h, c);
    if (spec.type != Raw(SpecialtyType::Spell) || spec.bonusId != spell) return 0;
    switch (FromRaw<SpellId>(spell)) {
    case SpellId::FireWall:
        return base;
    case SpellId::MagicArrow:
        return base >> 1;
    case SpellId::Bloodlust:
    case SpellId::Precision:
    case SpellId::Weakness:
    case SpellId::StoneSkin:
    case SpellId::Prayer:
    case SpellId::Haste:
    case SpellId::Slayer: {
        // The level indexes the table unchecked (QR-Q8-5): past it the exe's words (SpellBonusAt).
        const std::optional<int32_t> bonus =
            SpellBonusAt(*c.constants, FromRaw<SpellId>(spell) == SpellId::Slayer, creatureLevel);
        if (!bonus) return H3_REFUSED;
        return *bonus;
    }
    case SpellId::DisruptingRay:
        return 2;
    case SpellId::Fortune:
        return 3 - base;
    default: {
        if (creatureLevel + 1 == 0) return H3_REFUSED;
        const int32_t v = Mul(int32_t(h.level) / (creatureLevel + 1), base);
        return Ftol(std::ceil(double(v) * kSpellBonusStep));
    }
    }
}

bool InMoat(int32_t hex, const BattleField& f, const CombatConstants& k) {
    if (!f.hasMoat) return false;
    for (int i = 0; i < kHexRows; ++i)
        if (k.moatA[i] == hex && (f.siegeKind == kDrawbridgeUp || hex != kGateHex)) return true;
    if (f.hasTown && f.townType == Raw(TownType::Fortress))  // Fortress: the second moat row
        for (int i = 0; i < kHexRows; ++i)
            if (k.moatB[i] == hex && (f.siegeKind == kDrawbridgeUp || hex != kFortressGateHex)) return true;
    return false;
}

bool InLineOfSight(int32_t from, int32_t to, const BattleField& f, const CombatConstants& k) {
    if (f.siege == 0) return true;
    const int32_t x1 = from % kHexColumns, y1 = from / kHexColumns;
    const int32_t dx = to % kHexColumns - x1, dy = to / kHexColumns - y1;
    if (dy == 0 && dx == 0) return true;
    const int32_t ady = dy < 0 ? -dy : dy, adx = dx < 0 ? -dx : dx;
    float sx, sy;
    int32_t n;
    if (adx > ady) {
        sx = dx > 0 ? 1.0f : -1.0f;
        sy = float(double(float(dy)) / double(float(adx)));
        n = adx;
    } else {
        sy = dy > 0 ? 1.0f : -1.0f;
        sx = float(double(float(dx)) / double(float(ady)));
        n = ady;
    }
    sx = float(double(sx) / double(kSightSteps));
    sy = float(double(sy) / double(kSightSteps));
    float fx = float(x1), fy = float(y1);
    const int32_t steps = n * kHexColumns;
    for (int32_t i = 0; i < steps; ++i) {
        fx = float(double(fx) + double(sx));
        fy = float(double(fy) + double(sy));
        const int32_t hex = Ftol(fy) * kHexColumns + Ftol(fx);
        if (hex == kDrawbridgeHex) {
            if (f.siegeKind == kDrawbridgeUp) return false;
            continue;
        }
        for (int w = 0; w < kHexRows; ++w)
            if (hex == k.wallColumns[w] && (f.obstacleBits[k.wallColumns[w]] & 2)) return false;
    }
    return true;
}

bool ShotThroughWall(const BattleStack& shooter, int32_t from, int32_t to, const CombatContext& c) {
    const int32_t t = shooter.type;
    if (t == Raw(CreatureId::Mage) || t == Raw(CreatureId::ArchMage) || t == Raw(CreatureId::Enchanter) ||
        t == Raw(CreatureId::Sharpshooter) || t == Raw(CreatureId::ArrowTower))
        return false;
    const CombatConstants& k = *c.constants;
    if (from >= k.wallColumns[from / kHexColumns]) return false;  // the shooter is not outside
    if (to < k.wallColumns[to / kHexColumns]) return false;       // the target is not inside
    if (const game::HeroState* h = Controller(shooter, *c.field))
        if (Wears(*h, ArtifactId::GoldenBow, c) || Wears(*h, ArtifactId::BowOfTheSharpshooter, c)) return false;
    return !InLineOfSight(from, to, *c.field, k);
}

bool ShotNotOptimal(const BattleStack& shooter, const BattleStack& target, const CombatContext& c) {
    // Inlined here: army::getSecondGridIndex GOG 0x4466a0 (OtherHex, after the double-wide tests)
    if (const game::HeroState* h = Controller(shooter, *c.field))
        if (Wears(*h, ArtifactId::GoldenBow, c) || Wears(*h, ArtifactId::BowOfTheSharpshooter, c)) return false;
    if (IsCreature(shooter, CreatureId::ArrowTower) || IsCreature(shooter, CreatureId::Sharpshooter)) return false;
    const int32_t from = (shooter.info.flags & kDoubleWide) ? OtherHex(shooter) : shooter.position;
    if (HexDistance(from, target.position) <= kShotRangeHexes) return false;
    if (!(target.info.flags & kDoubleWide)) return true;
    return HexDistance(from, OtherHex(target)) > kShotRangeHexes;
}

std::optional<int32_t> AdjustedAttack(const BattleStack& s, const BattleStack* enemy, bool shooting,
                                      const CombatContext& c) {
    int32_t a = s.info.attack;
    if (!shooting) {
        if (Has(s, kSpellBloodlust)) a = Add(a, s.bloodlust);
    } else {
        if (Has(s, kSpellPrecision)) a = Add(a, s.precision);
    }
    if (Has(s, kSpellSlayer) && enemy) {
        const uint32_t fl = enemy->info.flags;
        const bool slay = ((fl & kKing1) && s.slayerType >= Raw(SecondarySkillLevel::None)) || ((fl & kKing2) && s.slayerType >= Raw(SecondarySkillLevel::Advanced)) ||
                          ((fl & kKing3) && s.slayerType >= Raw(SecondarySkillLevel::Expert));
        if (slay) {
            a = Add(a, kSlayerAttack);
            if (const game::HeroState* h = Controller(s, *c.field)) {
                const std::optional<int32_t> b = HeroSpellBonus(*h, kSpellSlayer, s.info.level, 8, c);
                if (!b) return H3_REFUSED;
                a = Add(a, *b);
            }
        }
    }
    if (!Has(s, kSpellFrenzy)) return a;
    const int32_t d = AdjustedDefense(s, enemy, false, c);
    return Ftol(double(float(d)) * double(s.frenzyMultiplier) + double(float(a)));
}

int32_t AdjustedDefense(const BattleStack& s, const BattleStack* attacker, bool defending, const CombatContext& c) {
    if (defending && Has(s, kSpellFrenzy)) return 0;
    int32_t d = s.info.defence;
    if (attacker) {
        if (IsCreature(*attacker, CreatureId::Behemoth) || IsCreature(*attacker, CreatureId::AncientBehemoth)) {
            const double fd = double(float(d));
            d = Ftol(fd - fd * double(IsCreature(*attacker, CreatureId::Behemoth) ? kBehemothFactor : kAncientBehemothFactor));
        }
    }
    const BattleField& f = *c.field;
    if (f.hasMoat) {
        const int32_t second = (s.info.flags & kDoubleWide) ? OtherHex(s) : -1;
        if (InMoat(s.position, f, *c.constants) || InMoat(second, f, *c.constants)) d = Sub(d, kMoatDefensePenalty);
    }
    return d;
}

std::optional<int32_t> AttackModifier(const BattleStack& s, const BattleStack* enemy, bool shooting,
                                      const CombatContext& c) {
    const std::optional<int32_t> a = AdjustedAttack(s, enemy, shooting, c);
    if (!a) return H3_REFUSED;
    // akCreatureTypeTraits[type] unchecked (UI round 22: the exe's row past the table; unknown memory refused).
    const std::optional<CreatureStats> row = CreatureStatsAt(c, s.type);
    if (!row) return H3_REFUSED;
    return Sub(*a, row->attack);
}

std::optional<int32_t> DefenseModifier(const BattleStack& s, const CombatContext& c) {
    const std::optional<CreatureStats> row = CreatureStatsAt(c, s.type);  // as AttackModifier
    if (!row) return H3_REFUSED;
    return Sub(AdjustedDefense(s, nullptr, true, c), row->defence);
}

std::optional<int32_t> BaseDamage(const BattleStack& s, bool average, const CombatContext& c, Random& rng) {
    int32_t n = s.count;
    if (s.spellDuration[kSpellForgetfulness] > 0 && (s.info.flags & kShooter)) {
        n = s.count / 2;
        if (n < 1) n = 1;
    }
    int32_t low = s.info.damageLow, high = s.info.damageHigh;
    if (IsCreature(s, CreatureId::Ballista)) {  // times the hero's attack + 1
        const game::HeroState* h = Controller(s, *c.field);
        if (!h) return H3_REFUSED;
        const int8_t a = h->primarySkill[Raw(PrimarySkill::Attack)];
        low = Mul(low, (a > kPrimarySkillCap ? kPrimarySkillCap : a > 0 ? int32_t(a) : 0) + 1);
        high = Mul(high, a > kPrimarySkillCap ? kPrimarySkillCap + 1 : a > 0 ? int32_t(a) + 1 : 1);
    }
    if (Has(s, kSpellBless)) return Mul(Add(s.blessDamage, high), n);
    if (Has(s, kSpellCurse)) {
        int32_t v = Sub(low, s.curseDamage);
        if (v < 1) v = 1;
        return Mul(v, n);
    }
    if (average) return Mul(Add(high, low), n) / 2;
    int32_t sum = 0;
    if (n > kDamageRolls) {
        for (int i = 0; i < kDamageRolls; ++i) sum = Add(sum, rng.Range(low, high));
        return Mul(sum, n) / kDamageRolls;
    }
    for (int32_t i = 0; i < n; ++i) sum = Add(sum, rng.Range(low, high));
    return sum;
}

// by design: TCombatWindow::combatMessage GOG 0x472e90 - the hate message is HitStack's (attack.cpp, DamageEvents)
std::optional<int32_t> AttackerBonus(const BattleStack& s, int32_t base, bool shooting, const BattleStack* target,
                                     bool showHint, int32_t hexes, const CombatContext& c, DamageEvents* ev) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (c.field->hidden)
    // left out: formatString GOG 0x50c600 — the hate message is the caller's (HitStack, from DamageEvents::hateHint)
    if (!target) return H3_REFUSED;  // the target is read before any check
    const BattleStack& t = *target;
    int32_t bonus = 0;
    if ((IsCreature(s, CreatureId::Cavalier) || IsCreature(s, CreatureId::Champion)) &&
        !IsCreature(t, CreatureId::Pikeman) && !IsCreature(t, CreatureId::Halberdier))  // jousting
        bonus = Ftol(double(base) * double(hexes) * kAttackStep);
    if (s.isLucky > 0) bonus = Add(bonus, base);
    const std::optional<int32_t> atk = AdjustedAttack(s, &t, shooting, c);
    if (!atk) return H3_REFUSED;
    const int32_t def = AdjustedDefense(t, &s, true, c);
    if (*atk >= def) {
        double f = double(Sub(*atk, def)) * kAttackStep;
        if (f > kAttackCap) f = 3.0;
        bonus = Ftol(double(base) * f + double(bonus));
    }
    // Elementals against their opposites.
    const int32_t tt = t.type;
    switch (FromRaw<CreatureId>(s.type)) {
    case CreatureId::AirElemental:
    case CreatureId::StormElemental:
        if (tt == Raw(CreatureId::EarthElemental) || tt == Raw(CreatureId::MagmaElemental)) bonus = Add(bonus, base);
        break;
    case CreatureId::EarthElemental:
    case CreatureId::MagmaElemental:
        if (tt == Raw(CreatureId::AirElemental) || tt == Raw(CreatureId::StormElemental)) bonus = Add(bonus, base);
        break;
    case CreatureId::FireElemental:
    case CreatureId::EnergyElemental:
        if (tt == Raw(CreatureId::WaterElemental) || tt == Raw(CreatureId::IceElemental)) bonus = Add(bonus, base);
        break;
    case CreatureId::WaterElemental:
    case CreatureId::IceElemental:
        if (tt == Raw(CreatureId::FireElemental) || tt == Raw(CreatureId::EnergyElemental)) bonus = Add(bonus, base);
        break;
    default:
        break;
    }
    // Hate.
    bool hate = false;
    switch (FromRaw<CreatureId>(s.type)) {
    case CreatureId::Angel:
    case CreatureId::Archangel:
        hate = tt == Raw(CreatureId::Devil) || tt == Raw(CreatureId::ArchDevil);
        break;
    case CreatureId::Genie:
    case CreatureId::MasterGenie:
        hate = tt == Raw(CreatureId::Efreeti) || tt == Raw(CreatureId::EfreetSultan);
        break;
    case CreatureId::Titan:
        hate = tt == Raw(CreatureId::BlackDragon);
        break;
    case CreatureId::Efreeti:
    case CreatureId::EfreetSultan:
        hate = tt == Raw(CreatureId::Genie) || tt == Raw(CreatureId::MasterGenie);
        break;
    case CreatureId::Devil:
    case CreatureId::ArchDevil:
        hate = tt == Raw(CreatureId::Angel) || tt == Raw(CreatureId::Archangel);
        break;
    case CreatureId::BlackDragon:
        hate = tt == Raw(CreatureId::Titan);
        break;
    default:
        break;
    }
    if (hate) {
        bonus = Add(bonus, base / 2);
        if (showHint && !c.field->hidden && ev) ev->hateHint = true;
    }
    if (const game::HeroState* h = Controller(s, *c.field)) {
        const float p = shooting ? ArcheryFactor(*h, c) : OffenseFactor(*h, c);
        int32_t r = Ftol(double(p) * double(float(base)) + double(float(bonus)));
        if (Has(s, kSpellBless)) {
            const std::optional<int32_t> b = HeroSpellBonus(*h, kSpellBless, s.info.level, base, c);
            if (!b) return H3_REFUSED;
            r = Add(r, *b);
        }
        return r;
    }
    return bonus;
}

// by design: TCombatWindow::combatMessage GOG 0x472e90 and combatManager::spellEffect GOG 0x496840 - the ballista
// by design: and death blow messages and the death blow's effect are HitStack's (attack.cpp, from DamageEvents).
std::optional<int32_t> AttackerDamageBonuses(const BattleStack& s, int32_t base, bool shooting, const BattleStack& target,
                                             bool simulate, int32_t hexes, const CombatContext& c, Random& rng,
                                             DamageEvents* ev) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (c.field->hidden)
    // left out: formatString GOG 0x50c600 — the ballista and death blow messages are the caller's (HitStack, from DamageEvents)
    // left out: army::getArmyName GOG 0x440100 — the death blow message is the caller's (HitStack, from DamageEvents)
    // left out: loadPlaySample GOG 0x59a470, waitEndSample GOG 0x59a4c0 — the death blow's Deathblo.wav is the
    // caller's (HitStack, from DamageEvents)
    std::optional<int32_t> bonus = AttackerBonus(s, base, shooting, &target, !simulate, hexes, c, ev);
    if (!bonus) return H3_REFUSED;
    if (IsCreature(s, CreatureId::DreadKnight)) {  // death blow
        if (!simulate && rng.Range(1, kPercentMax) <= kDeathBlowChance) {
            *bonus = Add(*bonus, base);
            if (!c.field->hidden && ev) ev->deathBlowHint = true;
        }
    } else if (IsCreature(s, CreatureId::Ballista)) {  // Artillery
        const game::HeroState* h = Controller(s, *c.field);
        if (!h) return H3_REFUSED;
        const int8_t level = h->secSkill[Raw(SecondarySkill::Artillery)];
        if (!simulate && rng.Range(1, kPercentMax) <= c.constants->artillery[level + kSignedByteBias]) {
            *bonus = Add(*bonus, base);
            if (!c.field->hidden && ev) ev->deathBlowHint = true;
        }
    }
    return bonus;
}

std::optional<double> AttackerDamageReduction(const BattleStack& s, const BattleStack& target, bool shooting,
                                              const CombatContext& c) {
    double r = 1.0;
    const std::optional<int32_t> atk = AdjustedAttack(s, &target, shooting, c);
    if (!atk) return H3_REFUSED;
    const int32_t def = AdjustedDefense(target, &s, true, c);
    if (def > *atk) {
        const double t = kOneD - double(Sub(def, *atk)) * kDefenseStep;
        r = t < kDefenseFloor ? 0.3 : t;
    }
    if (IsCreature(s, CreatureId::PsychicElemental) && (target.info.flags & kMindImmunity)) r *= kHalf;  // Psychic Elemental
    if (IsCreature(s, CreatureId::MagicElemental) &&
        (IsCreature(target, CreatureId::MagicElemental) || IsCreature(target, CreatureId::BlackDragon)))
        r *= kHalf;
    if (shooting) {
        const int32_t from = (s.info.flags & kDoubleWide) ? OtherHex(s) : s.position;
        if (ShotThroughWall(s, from, target.position, c)) r *= kHalf;
        if (ShotNotOptimal(s, target, c)) r *= kHalf;
    }
    if ((s.info.flags & kShooter) && !shooting && !(s.info.flags & kNoMeleePenalty)) r *= kHalf;
    const double paralyze = s.paralyzed ? double((*c.spells)[kSpellBlind].effect[2]) / kHundred : 0.0;
    if (s.blinded) {
        if (s.paralyzed) {
            const double b = double(s.blindEffect);
            return (!(paralyze >= b) ? paralyze : b) * r;  // FCOMP: "less" also when unordered
        }
        return double(s.blindEffect) * r;
    }
    if (s.paralyzed) r = paralyze * r;
    return r;
}

double DefenderDamageReduction(const BattleStack& s, bool shooting, const CombatContext& c) {
    double r = 1.0;
    if (shooting) {
        if (Has(s, kSpellAirShield)) r = double(s.airShieldEffect);
    } else {
        if (Has(s, kSpellShield)) r = double(s.shieldEffect);
    }
    if (Has(s, kSpellStoneGaze)) r *= kHalf;
    if (const game::HeroState* h = Controller(s, *c.field)) r = ArmorerFactor(*h, c) * r;
    return r;
}

std::optional<int32_t> EstimatedDamage(const BattleStack& s, const BattleStack* target, int32_t base, bool shooting,
                                       int32_t hexes, const CombatContext& c) {
    if (!target) return 0;
    const std::optional<int32_t> bonus = AttackerBonus(s, base, shooting, target, false, hexes, c);
    if (!bonus) return H3_REFUSED;
    const std::optional<double> red = AttackerDamageReduction(s, *target, shooting, c);
    if (!red) return H3_REFUSED;
    int32_t d = Ftol(double(Add(*bonus, base)) * *red);
    d = Ftol(double(d) * DefenderDamageReduction(*target, shooting, c));
    return d > 0 ? d : 1;
}

namespace {
// army::getFireShieldStrength GOG 0x443130.
float FireShieldStrength(const BattleStack& s) {
    if (Has(s, kSpellFireShield)) return s.fireShieldEffect;
    return IsCreature(s, CreatureId::EfreetSultan) ? kSultanFireShield : kZeroF;
}
}  // namespace

std::optional<int32_t> FireShieldDamage(int32_t damage, const BattleStack& attacker, const BattleStack& defender,
                                        int32_t defenderHealth, const CombatContext& c) {
    if (!Has(defender, kSpellFireShield) && !IsCreature(defender, CreatureId::EfreetSultan)) return 0;
    if (attacker.info.flags & kFireImmunity) return 0;
    const int32_t v = defenderHealth < damage ? defenderHealth : damage;
    const int32_t fs = Ftol(double(FireShieldStrength(defender)) * double(float(v)));
    return SpellDamageOnTarget(fs, kSpellFireShield, Controller(defender, *c.field), &attacker, c);
}

std::optional<int32_t> SorceryDamage(const game::HeroState& h, int32_t spell, int32_t damage, const BattleStack* target,
                                     const CombatContext& c) {
    float d = float(damage);
    const uint32_t school = (*c.spells)[size_t(spell)].school;
    if (((school & kSchoolAir) && Wears(h, ArtifactId::OrbOfTheFirmament, c)) ||
        ((school & kSchoolEarth) && Wears(h, ArtifactId::OrbOfSilt, c)) ||
        ((school & kSchoolFire) && Wears(h, ArtifactId::OrbOfTempestuousFire, c)) ||
        ((school & kSchoolWater) && Wears(h, ArtifactId::OrbOfDrivingRain, c)))  // the orbs
        d = float(double(d) * double(kOrbFactor));
    const float f = SkillFactor(h, c.constants->sorcery, SecondarySkill::Sorcery, c);
    d = float((double(f) + double(kOneF)) * double(d));
    if (target) {
        const std::optional<int32_t> b = HeroSpellBonus(h, spell, target->info.level, Ftol(d), c);
        if (!b) return H3_REFUSED;
        d = float(double(float(*b)) + double(d));
    }
    return Ftol(d);
}

int32_t CreatureSpellDamage(int32_t damage, int32_t spell, int32_t creature) {
    switch (FromRaw<CreatureId>(creature)) {
    case CreatureId::StoneGolem:
        return damage / 2;
    case CreatureId::IronGolem:
        return damage / 4;
    case CreatureId::AirElemental:
    case CreatureId::StormElemental:
        return IsSpell(spell, SpellId::Armageddon) || IsSpell(spell, SpellId::LightningBolt) ||
                       IsSpell(spell, SpellId::ChainLightning) || IsSpell(spell, SpellId::TitansLightningBolt)
                   ? Mul(damage, 2)
                   : damage;
    case CreatureId::EarthElemental:
    case CreatureId::MagmaElemental:
        return IsSpell(spell, SpellId::MeteorShower) ? Mul(damage, 2) : damage;
    case CreatureId::FireElemental:
    case CreatureId::EnergyElemental:
        return IsSpell(spell, SpellId::IceBolt) || IsSpell(spell, SpellId::FrostRing) ? Mul(damage, 2) : damage;
    case CreatureId::WaterElemental:
    case CreatureId::IceElemental:
        return IsSpell(spell, SpellId::Fireball) || IsSpell(spell, SpellId::Inferno) || IsSpell(spell, SpellId::Armageddon)
                   ? Mul(damage, 2)
                   : damage;
    case CreatureId::GoldGolem:
        return Mul(damage, kGoldGolemPercent) / kPercentMax;
    case CreatureId::DiamondGolem:
        return damage / kDiamondGolemDivisor;
    default:
        return damage;
    }
}

int32_t ProtectionDamage(int32_t damage, int32_t spell, const BattleStack* target, const CombatContext& c) {
    // Inlined here: combatManager::modifySpellDamageForSpells GOG 0x5a7bb0 (this helper is its body).
    if (!target) return damage;
    const uint32_t school = (*c.spells)[size_t(spell)].school;
    const double d = double(float(damage));
    if ((school & kSchoolEarth) && Has(*target, kSpellProtectEarth)) return Ftol(d * double(target->protectEarth));
    if ((school & kSchoolAir) && Has(*target, kSpellProtectAir)) return Ftol(d * double(target->protectAir));
    if ((school & kSchoolFire) && Has(*target, kSpellProtectFire)) return Ftol(d * double(target->protectFire));
    if ((school & kSchoolWater) && Has(*target, kSpellProtectWater)) return Ftol(d * double(target->protectWater));
    return damage;
}

// by design: TCombatWindow::combatMessage GOG 0x472e90 - printResult is the callers' (BattleView::SpellDamageMessage)
std::optional<int32_t> SpellDamageOnTarget(int32_t damage, int32_t spell, const game::HeroState* caster,
                                           const BattleStack* target, const CombatContext& c) {
    // left out: combatManager::isQuickCombat GOG 0x46a4a0 — printResult is the callers' (TargetSpellDamage, the obstacles: SpellDamageMessage)
    // left out: formatString GOG 0x50c600 — the printResult message is the callers' (BattleView::SpellDamageMessage)
    // left out: army::getArmyName GOG 0x440100 — the printResult message is the callers' (BattleView::SpellDamageMessage)
    int32_t v = damage;
    if (caster) {
        const std::optional<int32_t> d = SorceryDamage(*caster, spell, damage, target, c);
        if (!d) return H3_REFUSED;
        v = *d;
    }
    if (target) {
        v = CreatureSpellDamage(v, spell, target->type);
        v = ProtectionDamage(v, spell, target, c);
    }
    return v;
}

std::optional<int32_t> AdjustDamage(const BattleStack& s, const BattleStack* target, int32_t base, bool shooting,
                                    bool simulate, int32_t hexes, int32_t* fireShield, const CombatContext& c,
                                    Random& rng, DamageEvents* ev) {
    if (fireShield) *fireShield = 0;
    if (!target) return 0;
    const BattleStack& t = *target;
    const std::optional<int32_t> bonus = AttackerDamageBonuses(s, base, shooting, t, simulate, hexes, c, rng, ev);
    if (!bonus) return H3_REFUSED;
    int32_t d = Add(*bonus, base);
    if (fireShield) {
        const int32_t health = (t.info.flags & kClone) ? 1 : Sub(Mul(t.info.hitPoints, t.count), t.healthLost);
        const std::optional<int32_t> fs = FireShieldDamage(d, s, t, health, c);
        if (!fs) return H3_REFUSED;
        *fireShield = *fs;
    }
    const std::optional<double> red = AttackerDamageReduction(s, t, shooting, c);
    if (!red) return H3_REFUSED;
    d = Ftol(double(d) * *red);
    d = Ftol(double(d) * DefenderDamageReduction(t, shooting, c));
    return d > 0 ? d : 1;
}

double AverageDamage(const BattleStack& s) {
    if (Has(s, kSpellBless)) return double(Add(s.blessDamage, s.info.damageHigh));
    if (Has(s, kSpellCurse)) {
        const int32_t v = Sub(s.info.damageLow, s.curseDamage);
        return double(v < 1 ? 1 : v);
    }
    return double(Add(s.info.damageHigh, s.info.damageLow)) / kTwo;
}

std::optional<int32_t> AverageDamageAgainst(const BattleStack& s, const BattleStack& target, bool shooting,
                                            int32_t count, bool capToHealth, int32_t hexes, const CombatContext& c) {
    const int32_t base = Ftol(double(count) * AverageDamage(s));
    Random unused;  // simulated: no rolls
    std::optional<int32_t> r = AdjustDamage(s, &target, base, shooting, true, hexes, nullptr, c, unused);
    if (!r) return H3_REFUSED;
    const int32_t health =
        (target.info.flags & kClone) ? 1 : Sub(Mul(target.info.hitPoints, target.count), target.healthLost);
    if (*r < 1) *r = 1;
    if (shooting && (s.info.flags & kDoubleAttack)) *r = Mul(*r, 2);
    if (capToHealth && *r > health) *r = health;
    return r;
}

std::optional<std::pair<int32_t, int32_t>> DamagePreview(const BattleStack& s, const BattleStack* target, bool shooting,
                                                        int32_t hexes, const CombatContext& c) {
    // left out: formatString GOG 0x50c600 — the "%s-%s" text is DamagePreviewText's (EstimatedDamageText calls both)
    int32_t count = s.count;
    if (mod::SodSpLoaded() && s.spellDuration[kSpellForgetfulness] > 0 && count > 1) count >>= 1;  // SoD_SP's LoHook 0x492f78
    int32_t low = Mul(s.info.damageLow, count), high = Mul(s.info.damageHigh, count);
    Random unused;
    if (!Has(s, kSpellBless) && !Has(s, kSpellCurse)) {
        if (IsCreature(s, CreatureId::Ballista)) {
            const game::HeroState* h = Controller(s, *c.field);
            if (!h) return H3_REFUSED;
            const int8_t a = h->primarySkill[Raw(PrimarySkill::Attack)];
            low = Mul(low, (a > kPrimarySkillCap ? kPrimarySkillCap : a > 0 ? int32_t(a) : 0) + 1);
            high = Mul(high, a > kPrimarySkillCap ? kPrimarySkillCap + 1 : a > 0 ? int32_t(a) + 1 : 1);
        }
    } else {
        const std::optional<int32_t> b = BaseDamage(s, true, c, unused);
        if (!b) return H3_REFUSED;
        low = high = *b;
    }
    const std::optional<int32_t> l = AdjustDamage(s, target, low, shooting, true, hexes, nullptr, c, unused);
    if (!l) return H3_REFUSED;
    const std::optional<int32_t> h = AdjustDamage(s, target, high, shooting, true, hexes, nullptr, c, unused);
    if (!h) return H3_REFUSED;
    return std::make_pair(*l, *h);
}

std::string DamagePreviewText(int32_t low, int32_t high) {
    if (low == high) return FormatRounded(high, high);
    return FormatRounded(low, high) + "-" + FormatRounded(high, high);
}

bool CancelSpell(BattleStack& s, int32_t spell) {
    switch (FromRaw<SpellId>(spell)) {
    case SpellId::Weakness: case SpellId::StoneSkin: case SpellId::Prayer: case SpellId::Haste: case SpellId::Slow:
    case SpellId::Hypnotize: case SpellId::Bind: case SpellId::Disease: case SpellId::Aging:
        return false;
    default:
        break;
    }
    if (s.spellDuration[spell] < 1 || spell == Raw(SpellId::DisruptingRay)) return true;
    --s.activeSpellCount;
    s.spellDuration[spell] = 0;
    for (auto it = s.spellQueue.begin(); it != s.spellQueue.end(); ++it)
        if (*it == spell) {
            s.spellQueue.erase(it);
            break;
        }
    return true;
}

DamageObserver g_damageObserver = nullptr;

std::optional<int32_t> ApplyPhysicalDamage(BattleStack& s, int32_t amount) {
    if (g_damageObserver) g_damageObserver(s, amount);
    // Inlined here: army::cancelIndividualSpell GOG 0x444510 (CancelSpell: blind, stone gaze, paralyze)
    const int32_t hp = s.info.hitPoints;
    const int32_t total = Add(amount, s.healthLost);
    if (hp == 0 || (hp == -1 && total == INT32_MIN)) return H3_REFUSED;
    int32_t killed = total / hp;
    s.healthLost = total % hp;
    if (s.info.flags & kClone) {
        killed = s.count;
        s.healthLost = 0;
    }
    s.hasLosses = 1;
    if (killed > 0) s.previousCount = s.count;
    if (killed > s.count) killed = s.count;
    s.count = Sub(s.count, killed);
    if (s.count <= 0) s.isDead = 1;
    CancelSpell(s, kSpellBlind);
    CancelSpell(s, kSpellStoneGaze);
    CancelSpell(s, kSpellParalyze);
    return killed;
}

void RollLuck(BattleStack& s, const BattleField& f, Random& rng, bool* luckHint) {
    s.isLucky = 0;
    if (!f.heroes[size_t(ControllingSide(s))] || s.luck <= 0) return;
    const int32_t chance = s.luck < kLuckChanceCap + 1 ? s.luck : kLuckChanceCap;
    // rng: GOG 0x43f955 0x441837 (rangeAttack and doAttack)
    if (rng.Range(1, kLuckDie) <= chance) {
        s.isLucky = 1;
        if (luckHint && !f.hidden) *luckHint = true;
    }
}

}  // namespace h3::combat
