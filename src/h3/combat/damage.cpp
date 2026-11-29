#include "h3/combat/damage.h"

#include <cmath>
#include <cstdio>

namespace h3::combat {

namespace {

bool Wears(const game::HeroState& h, int artifact, const CombatContext& c) {
    return game::WearsArtifact(h, artifact, *c.tables);
}

const game::HeroSpecialty& Spec(const game::HeroState& h, const CombatContext& c) {
    return (*c.tables->specialties)[size_t(h.id)];
}

// 32-bit wrapping arithmetic as in the original.
int32_t Add(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }
int32_t Sub(int32_t a, int32_t b) { return int32_t(uint32_t(a) - uint32_t(b)); }
int32_t Mul(int32_t a, int32_t b) { return int32_t(uint32_t(a) * uint32_t(b)); }

// A secondary skill factor with the skill specialty: (level * 0.05f + 1) * f, rounded to a float (x87, FSTP float).
float SkillFactor(const game::HeroState& h, const float* table, int skill, const CombatContext& c) {
    const int8_t level = h.secSkill[skill];
    float f = table[level + 128];
    if (level > 0) {
        const game::HeroSpecialty& spec = Spec(h, c);
        if (spec.type == 0 && spec.bonusId == skill)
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
    float f = c.constants->archery[h.secSkill[1] + 128];
    if (h.secSkill[1] > 0) {
        f = SkillFactor(h, c.constants->archery, 1, c);
        if (Wears(h, 60, c)) f = float(double(f) + double(kLevelStep));     // Bow of Elven Cherrywood
        if (Wears(h, 61, c)) f = float(double(f) + double(kBowstring));     // Bowstring of the Unicorn's Mane
        if (Wears(h, 62, c)) f = float(double(f) + double(kAngelFeather));  // Angel Feather Arrows
    }
    return f;
}

float OffenseFactor(const game::HeroState& h, const CombatContext& c) {
    return SkillFactor(h, c.constants->offense, 22, c);
}

double ArmorerFactor(const game::HeroState& h, const CombatContext& c) {
    float f = SkillFactor(h, c.constants->armorer, 23, c);
    if (f > kOneF) f = 1.0f;
    return double(kOneF) - double(f);
}

std::optional<int32_t> HeroSpellBonus(const game::HeroState& h, int32_t spell, int32_t creatureLevel, int32_t base,
                                      const CombatContext& c) {
    const game::HeroSpecialty& spec = Spec(h, c);
    if (spec.type != 3 || spec.bonusId != spell) return 0;
    switch (spell) {
    case 13:  // Fire Wall
        return base;
    case 15:  // Magic Arrow
        return base >> 1;
    case 43:
    case 44:
    case 45:
    case 46:
    case 48:
    case 53:
        if (creatureLevel < 0 || creatureLevel > 6) return std::nullopt;
        return c.constants->spellBonusA[creatureLevel];
    case 47:
        return 2;
    case 51:
        return 3 - base;
    case 55:
        if (creatureLevel < 0 || creatureLevel > 6) return std::nullopt;
        return c.constants->spellBonusB[creatureLevel];
    default: {
        if (creatureLevel + 1 == 0) return std::nullopt;
        const int32_t v = Mul(int32_t(h.level) / (creatureLevel + 1), base);
        return Ftol(std::ceil(double(v) * kSpellBonusStep));
    }
    }
}

bool InMoat(int32_t hex, const BattleField& f, const CombatConstants& k) {
    if (!f.hasMoat) return false;
    for (int i = 0; i < 11; ++i)
        if (k.moatA[i] == hex && (f.siegeKind == 3 || hex != 0x5f)) return true;
    if (f.hasTown && f.townType == 7)  // Fortress: the second moat row
        for (int i = 0; i < 11; ++i)
            if (k.moatB[i] == hex && (f.siegeKind == 3 || hex != 0x5e)) return true;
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
    const int32_t steps = n * 17;
    for (int32_t i = 0; i < steps; ++i) {
        fx = float(double(fx) + double(sx));
        fy = float(double(fy) + double(sy));
        const int32_t hex = Ftol(fy) * 17 + Ftol(fx);
        if (hex == 0x60) {
            if (f.siegeKind == 3) return false;
            continue;
        }
        for (int w = 0; w < 11; ++w)
            if (hex == k.wallColumns[w] && (f.obstacleBits[k.wallColumns[w]] & 2)) return false;
    }
    return true;
}

bool ShotThroughWall(const BattleStack& shooter, int32_t from, int32_t to, const CombatContext& c) {
    const int32_t t = shooter.type;
    if (t == 0x22 || t == 0x23 || t == 0x88 || t == 0x89 || t == 0x95) return false;  // mages, enchanters, sharpshooters, towers
    const CombatConstants& k = *c.constants;
    if (from >= k.wallColumns[from / kHexColumns]) return false;  // the shooter is not outside
    if (to < k.wallColumns[to / kHexColumns]) return false;       // the target is not inside
    if (const game::HeroState* h = Controller(shooter, *c.field))
        if (Wears(*h, 91, c) || Wears(*h, 137, c)) return false;   // Golden Bow, Bow of the Sharpshooter
    return !InLineOfSight(from, to, *c.field, k);
}

bool ShotNotOptimal(const BattleStack& shooter, const BattleStack& target, const CombatContext& c) {
    if (const game::HeroState* h = Controller(shooter, *c.field))
        if (Wears(*h, 91, c) || Wears(*h, 137, c)) return false;
    if (shooter.type == 0x95 || shooter.type == 0x89) return false;
    const int32_t from = (shooter.info.flags & kDoubleWide) ? OtherHex(shooter) : shooter.position;
    if (HexDistance(from, target.position) <= 10) return false;
    if (!(target.info.flags & kDoubleWide)) return true;
    return HexDistance(from, OtherHex(target)) > 10;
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
        const bool slay = ((fl & kKing1) && s.slayerType >= 0) || ((fl & kKing2) && s.slayerType >= 2) ||
                          ((fl & kKing3) && s.slayerType >= 3);
        if (slay) {
            a = Add(a, 8);
            if (const game::HeroState* h = Controller(s, *c.field)) {
                const std::optional<int32_t> b = HeroSpellBonus(*h, kSpellSlayer, s.info.level, 8, c);
                if (!b) return std::nullopt;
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
        if (attacker->type == 0x60 || attacker->type == 0x61) {  // Behemoth, Ancient Behemoth
            const double fd = double(float(d));
            d = Ftol(fd - fd * double(attacker->type == 0x60 ? kBehemothFactor : kAncientBehemothFactor));
        }
    }
    const BattleField& f = *c.field;
    if (f.hasMoat) {
        const int32_t second = (s.info.flags & kDoubleWide) ? OtherHex(s) : -1;
        if (InMoat(s.position, f, *c.constants) || InMoat(second, f, *c.constants)) d = Sub(d, 3);
    }
    return d;
}

std::optional<int32_t> AttackModifier(const BattleStack& s, const BattleStack* enemy, bool shooting,
                                      const CombatContext& c) {
    const std::optional<int32_t> a = AdjustedAttack(s, enemy, shooting, c);
    if (!a) return std::nullopt;
    // akCreatureTypeTraits[type] unchecked (UI round 22: the exe's row past the table; unknown memory refused).
    const std::optional<CreatureStats> row = CreatureStatsAt(c, s.type);
    if (!row) return std::nullopt;
    return Sub(*a, row->attack);
}

std::optional<int32_t> DefenseModifier(const BattleStack& s, const CombatContext& c) {
    const std::optional<CreatureStats> row = CreatureStatsAt(c, s.type);  // as AttackModifier
    if (!row) return std::nullopt;
    return Sub(AdjustedDefense(s, nullptr, true, c), row->defence);
}

std::optional<int32_t> BaseDamage(const BattleStack& s, bool average, const CombatContext& c, Random& rng) {
    int32_t n = s.count;
    if (s.spellDuration[kSpellForgetfulness] > 0 && (s.info.flags & kShooter)) {
        n = s.count / 2;
        if (n < 1) n = 1;
    }
    int32_t low = s.info.damageLow, high = s.info.damageHigh;
    if (s.type == 0x92) {  // the ballista: times the hero's attack + 1
        const game::HeroState* h = Controller(s, *c.field);
        if (!h) return std::nullopt;
        const int8_t a = h->primarySkill[0];
        low = Mul(low, (a > 99 ? 99 : a > 0 ? int32_t(a) : 0) + 1);
        high = Mul(high, a > 99 ? 100 : a > 0 ? int32_t(a) + 1 : 1);
    }
    if (Has(s, kSpellBless)) return Mul(Add(s.blessDamage, high), n);
    if (Has(s, kSpellCurse)) {
        int32_t v = Sub(low, s.curseDamage);
        if (v < 1) v = 1;
        return Mul(v, n);
    }
    if (average) return Mul(Add(high, low), n) / 2;
    int32_t sum = 0;
    if (n > 10) {
        for (int i = 0; i < 10; ++i) sum = Add(sum, rng.Range(low, high));
        return Mul(sum, n) / 10;
    }
    for (int32_t i = 0; i < n; ++i) sum = Add(sum, rng.Range(low, high));
    return sum;
}

std::optional<int32_t> AttackerBonus(const BattleStack& s, int32_t base, bool shooting, const BattleStack* target,
                                     bool showHint, int32_t hexes, const CombatContext& c, DamageEvents* ev) {
    if (!target) return std::nullopt;  // the target is read before any check
    const BattleStack& t = *target;
    int32_t bonus = 0;
    if ((s.type == 10 || s.type == 11) && t.type != 0 && t.type != 1)  // jousting, not against pikemen
        bonus = Ftol(double(base) * double(hexes) * kAttackStep);
    if (s.isLucky > 0) bonus = Add(bonus, base);
    const std::optional<int32_t> atk = AdjustedAttack(s, &t, shooting, c);
    if (!atk) return std::nullopt;
    const int32_t def = AdjustedDefense(t, &s, true, c);
    if (*atk >= def) {
        double f = double(Sub(*atk, def)) * kAttackStep;
        if (f > kAttackCap) f = 3.0;
        bonus = Ftol(double(base) * f + double(bonus));
    }
    // Elementals against their opposites.
    const int32_t tt = t.type;
    switch (s.type) {
    case 0x70:
    case 0x7f:  // air, storm
        if (tt == 0x71 || tt == 0x7d) bonus = Add(bonus, base);
        break;
    case 0x71:
    case 0x7d:  // earth, magma
        if (tt == 0x70 || tt == 0x7f) bonus = Add(bonus, base);
        break;
    case 0x72:
    case 0x81:  // fire, energy
        if (tt == 0x73 || tt == 0x7b) bonus = Add(bonus, base);
        break;
    case 0x73:
    case 0x7b:  // water, ice
        if (tt == 0x72 || tt == 0x81) bonus = Add(bonus, base);
        break;
    default:
        break;
    }
    // Hate.
    bool hate = false;
    switch (s.type) {
    case 0x0c:
    case 0x0d:
        hate = tt == 0x36 || tt == 0x37;  // angels - devils
        break;
    case 0x24:
    case 0x25:
        hate = tt == 0x34 || tt == 0x35;  // genies - efreet
        break;
    case 0x29:
        hate = tt == 0x53;  // titan - black dragon
        break;
    case 0x34:
    case 0x35:
        hate = tt == 0x24 || tt == 0x25;
        break;
    case 0x36:
    case 0x37:
        hate = tt == 0x0c || tt == 0x0d;
        break;
    case 0x53:
        hate = tt == 0x29;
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
            if (!b) return std::nullopt;
            r = Add(r, *b);
        }
        return r;
    }
    return bonus;
}

std::optional<int32_t> AttackerDamageBonuses(const BattleStack& s, int32_t base, bool shooting, const BattleStack& target,
                                             bool simulate, int32_t hexes, const CombatContext& c, Random& rng,
                                             DamageEvents* ev) {
    std::optional<int32_t> bonus = AttackerBonus(s, base, shooting, &target, !simulate, hexes, c, ev);
    if (!bonus) return std::nullopt;
    if (s.type == 0x43) {  // Dread Knight: death blow
        if (!simulate && rng.Range(1, 100) <= 20) {
            *bonus = Add(*bonus, base);
            if (!c.field->hidden && ev) ev->deathBlowHint = true;
        }
    } else if (s.type == 0x92) {  // the ballista: Artillery
        const game::HeroState* h = Controller(s, *c.field);
        if (!h) return std::nullopt;
        const int8_t level = h->secSkill[20];
        if (!simulate && rng.Range(1, 100) <= c.constants->artillery[level + 128]) {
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
    if (!atk) return std::nullopt;
    const int32_t def = AdjustedDefense(target, &s, true, c);
    if (def > *atk) {
        const double t = kOneD - double(Sub(def, *atk)) * kDefenseStep;
        r = t < kDefenseFloor ? 0.3 : t;
    }
    if (s.type == 0x78 && (target.info.flags & kMindImmunity)) r *= kHalf;  // Psychic Elemental
    if (s.type == 0x79 && (target.type == 0x79 || target.type == 0x53)) r *= kHalf;  // Magic Elemental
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
    if (!bonus) return std::nullopt;
    const std::optional<double> red = AttackerDamageReduction(s, *target, shooting, c);
    if (!red) return std::nullopt;
    int32_t d = Ftol(double(Add(*bonus, base)) * *red);
    d = Ftol(double(d) * DefenderDamageReduction(*target, shooting, c));
    return d > 0 ? d : 1;
}

namespace {
// army::getFireShieldStrength GOG 0x443130.
float FireShieldStrength(const BattleStack& s) {
    if (Has(s, kSpellFireShield)) return s.fireShieldEffect;
    return s.type == 0x35 ? kSultanFireShield : kZeroF;
}
}  // namespace

std::optional<int32_t> FireShieldDamage(int32_t damage, const BattleStack& attacker, const BattleStack& defender,
                                        int32_t defenderHealth, const CombatContext& c) {
    if (!Has(defender, kSpellFireShield) && defender.type != 0x35) return 0;
    if (attacker.info.flags & kFireImmunity) return 0;
    const int32_t v = defenderHealth < damage ? defenderHealth : damage;
    const int32_t fs = Ftol(double(FireShieldStrength(defender)) * double(float(v)));
    return SpellDamageOnTarget(fs, kSpellFireShield, Controller(defender, *c.field), &attacker, c);
}

std::optional<int32_t> SorceryDamage(const game::HeroState& h, int32_t spell, int32_t damage, const BattleStack* target,
                                     const CombatContext& c) {
    float d = float(damage);
    const uint32_t school = (*c.spells)[size_t(spell)].school;
    if (((school & 1) && Wears(h, 79, c)) || ((school & 8) && Wears(h, 80, c)) || ((school & 2) && Wears(h, 81, c)) ||
        ((school & 4) && Wears(h, 82, c)))  // the orbs
        d = float(double(d) * double(kOrbFactor));
    const float f = SkillFactor(h, c.constants->sorcery, 25, c);
    d = float((double(f) + double(kOneF)) * double(d));
    if (target) {
        const std::optional<int32_t> b = HeroSpellBonus(h, spell, target->info.level, Ftol(d), c);
        if (!b) return std::nullopt;
        d = float(double(float(*b)) + double(d));
    }
    return Ftol(d);
}

int32_t CreatureSpellDamage(int32_t damage, int32_t spell, int32_t creature) {
    switch (creature) {
    case 0x20:  // Stone Golem
        return damage / 2;
    case 0x21:  // Iron Golem
        return damage / 4;
    case 0x70:
    case 0x7f:  // air, storm elementals: lightning bolt, chain lightning, armageddon, titan's bolt
        return spell == 0x1a || spell == 0x11 || spell == 0x13 || spell == 0x39 ? Mul(damage, 2) : damage;
    case 0x71:
    case 0x7d:  // earth, magma: meteor shower
        return spell == 0x17 ? Mul(damage, 2) : damage;
    case 0x72:
    case 0x81:  // fire, energy: ice bolt, frost ring
        return spell == 0x10 || spell == 0x14 ? Mul(damage, 2) : damage;
    case 0x73:
    case 0x7b:  // water, ice: fireball, inferno, armageddon
        return spell == 0x15 || spell == 0x16 || spell == 0x1a ? Mul(damage, 2) : damage;
    case 0x74:  // Gold Golem
        return Mul(damage, 15) / 100;
    case 0x75:  // Diamond Golem
        return damage / 20;
    default:
        return damage;
    }
}

int32_t ProtectionDamage(int32_t damage, int32_t spell, const BattleStack* target, const CombatContext& c) {
    if (!target) return damage;
    const uint32_t school = (*c.spells)[size_t(spell)].school;
    const double d = double(float(damage));
    if ((school & 8) && Has(*target, kSpellProtectEarth)) return Ftol(d * double(target->protectEarth));
    if ((school & 1) && Has(*target, kSpellProtectAir)) return Ftol(d * double(target->protectAir));
    if ((school & 2) && Has(*target, kSpellProtectFire)) return Ftol(d * double(target->protectFire));
    if ((school & 4) && Has(*target, kSpellProtectWater)) return Ftol(d * double(target->protectWater));
    return damage;
}

std::optional<int32_t> SpellDamageOnTarget(int32_t damage, int32_t spell, const game::HeroState* caster,
                                           const BattleStack* target, const CombatContext& c) {
    int32_t v = damage;
    if (caster) {
        const std::optional<int32_t> d = SorceryDamage(*caster, spell, damage, target, c);
        if (!d) return std::nullopt;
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
    if (!bonus) return std::nullopt;
    int32_t d = Add(*bonus, base);
    if (fireShield) {
        const int32_t health = (t.info.flags & kClone) ? 1 : Sub(Mul(t.info.hitPoints, t.count), t.healthLost);
        const std::optional<int32_t> fs = FireShieldDamage(d, s, t, health, c);
        if (!fs) return std::nullopt;
        *fireShield = *fs;
    }
    const std::optional<double> red = AttackerDamageReduction(s, t, shooting, c);
    if (!red) return std::nullopt;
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
    if (!r) return std::nullopt;
    const int32_t health =
        (target.info.flags & kClone) ? 1 : Sub(Mul(target.info.hitPoints, target.count), target.healthLost);
    if (*r < 1) *r = 1;
    if (shooting && (s.info.flags & kDoubleAttack)) *r = Mul(*r, 2);
    if (capToHealth && *r > health) *r = health;
    return r;
}

std::optional<std::pair<int32_t, int32_t>> DamagePreview(const BattleStack& s, const BattleStack* target, bool shooting,
                                                        int32_t hexes, const CombatContext& c) {
    int32_t low = Mul(s.info.damageLow, s.count), high = Mul(s.info.damageHigh, s.count);
    Random unused;
    if (!Has(s, kSpellBless) && !Has(s, kSpellCurse)) {
        if (s.type == 0x92) {
            const game::HeroState* h = Controller(s, *c.field);
            if (!h) return std::nullopt;
            const int8_t a = h->primarySkill[0];
            low = Mul(low, (a > 99 ? 99 : a > 0 ? int32_t(a) : 0) + 1);
            high = Mul(high, a > 99 ? 100 : a > 0 ? int32_t(a) + 1 : 1);
        }
    } else {
        const std::optional<int32_t> b = BaseDamage(s, true, c, unused);
        if (!b) return std::nullopt;
        low = high = *b;
    }
    const std::optional<int32_t> l = AdjustDamage(s, target, low, shooting, true, hexes, nullptr, c, unused);
    if (!l) return std::nullopt;
    const std::optional<int32_t> h = AdjustDamage(s, target, high, shooting, true, hexes, nullptr, c, unused);
    if (!h) return std::nullopt;
    return std::make_pair(*l, *h);
}

std::string DamagePreviewText(int32_t low, int32_t high) {
    if (low == high) return FormatRounded(high, high);
    return FormatRounded(low, high) + "-" + FormatRounded(high, high);
}

bool CancelSpell(BattleStack& s, int32_t spell) {
    switch (spell) {
    case 45: case 46: case 48: case 53: case 54: case 60: case 72: case 73: case 75:
        return false;
    default:
        break;
    }
    if (s.spellDuration[spell] < 1 || spell == 47) return true;
    --s.activeSpellCount;
    s.spellDuration[spell] = 0;
    for (auto it = s.spellQueue.begin(); it != s.spellQueue.end(); ++it)
        if (*it == spell) {
            s.spellQueue.erase(it);
            break;
        }
    return true;
}

std::optional<int32_t> ApplyPhysicalDamage(BattleStack& s, int32_t amount) {
    const int32_t hp = s.info.hitPoints;
    const int32_t total = Add(amount, s.healthLost);
    if (hp == 0 || (hp == -1 && total == INT32_MIN)) return std::nullopt;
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
    const int32_t chance = s.luck < 4 ? s.luck : 3;
    if (rng.Range(1, 24) <= chance) {
        s.isLucky = 1;
        if (luckHint && !f.hidden) *luckHint = true;
    }
}

}  // namespace h3::combat
