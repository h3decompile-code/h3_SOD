#include "h3/combat/ai_values.h"
#include "h3/core/refusal.h"

#include <cmath>

#include "h3/combat/damage.h"
#include "h3/combat/next_army.h"
#include "h3/combat/spell_effects.h"
#include "h3/combat/turn.h"
#include "h3/game/hero_level.h"

namespace h3::combat {

namespace {

constexpr double kAiGoodMorale = 0.0173, kAiBadMorale = -0.0833;  // 0x63b780, 0x63b788
constexpr float kAiGoodLuck = 0.0173f, kAiBadLuck = -0.0122f;     // 0x63b790, 0x63b794
constexpr int32_t kOddsSteps = 6;                                    // the rounds-left ladder's steps
constexpr double kOddsLadder[kOddsSteps] = {2.6, 1.9, 1.5, 1.31, 1.2, 1.13};  // 0x63b798
constexpr int32_t kBallista = Raw(CreatureId::Ballista), kArrowTowerType = Raw(CreatureId::ArrowTower),
                  kFirstAidTent = Raw(CreatureId::FirstAidTent), kAmmoCart = Raw(CreatureId::AmmoCart);
constexpr int kArtillery = Raw(SecondarySkill::Artillery);
constexpr uint32_t kTwoAttacks = kDoubleAttack, kFreeAttack = kNoRetaliation, kSummonedFlag = kSummoned;
constexpr int32_t kLuckMoraleCap = 3;          // luck and morale count from -3 to +3
constexpr double kAiStatStep = 0.05;           // the value per attack / defense point above the battle's lowest
constexpr double kShooterMeleeFactor = 0.5;    // a shooter fighting in melee
constexpr double kNoHitPointsValue = 0.1;      // a siege weapon / summoned stack with no hit points left
constexpr double kCloneValueDivisor = 5.0;     // a clone: count * value / 5
constexpr double kKillsOnlyValue = 1000.0;     // the unit value when only kills count
constexpr int32_t kKillsOnlyRatio = 2;         // the enemy more than twice as strong: only kills count
constexpr int32_t kMaxOddsRatio = 5;           // a stronger side more than 5 times the weaker: one round left
constexpr int32_t kIncapacitatedDivisor = 10;  // a shot at a blind / petrified stack is worth a tenth
constexpr int32_t kTargetTimeCap = 5;          // the rounds a shot's value is spread over at most

bool CannotAttack(const BattleStack& s) {
    return Incapacitated(s) || (s.info.flags & kStackGone) || s.type == kFirstAidTent || s.type == kAmmoCart;
}

// aiGetAttackDamage + simulateSingleAttack.
bool SingleAttack(const Battle& b, StackRef us, int32_t& ourHits, StackRef enemy, int32_t& enemyHits, bool ranged,
                  int32_t distance, const CombatContext& c) {
    const BattleStack& s = b.At(us);
    const BattleStack& t = b.At(enemy);
    if (s.info.hitPoints == 0) return false;
    const int32_t troops = (s.info.hitPoints + ourHits - 1) / s.info.hitPoints;
    const std::optional<int32_t> damage = AverageDamageAgainst(s, t, ranged, troops, true, distance, c);
    if (!damage) return false;
    if (!ranged) {
        const std::optional<int32_t> fire = FireShieldDamage(*damage, s, t, enemyHits, c);
        if (!fire) return false;
        if (*fire > 0) {
            ourHits -= *fire;
            if (ourHits < 0) ourHits = 0;
        }
    }
    enemyHits -= *damage;
    if (enemyHits < 0) enemyHits = 0;
    return true;
}

}  // namespace

std::optional<int32_t> AiTargetTime(const Battle& b, StackRef self, const CombatContext& c) {
    return AiTargetTimeAt(b, self, StackSpeed(b.At(self)), c);
}

std::optional<int32_t> AiTargetTimeAt(const Battle& b, StackRef self, int32_t speed, const CombatContext& c) {
    const std::optional<bool> shoots = CanShoot(b, self, StackRef{}, c);
    if (!shoots) return H3_REFUSED;
    if (*shoots) return 1;
    if (!speed) return 1;
    const int32_t turns = (b.At(self).aiTargetTime + speed - 1) / speed;
    return turns < 1 ? 1 : turns;
}

double ValueOfLuckAndMorale(int32_t value, int32_t change, double good, double bad) {
    if (change > 0) {
        if (value >= kLuckMoraleCap) return 0.0;
        if (value + change > kLuckMoraleCap) change = kLuckMoraleCap - value;
        if (value >= 0) return double(change) * good;
        if (change <= value) return -(double(change) * bad);
        return double(value + change) * good + double(value) * bad;
    }
    if (value <= -kLuckMoraleCap) return 0.0;
    if (value + change < -kLuckMoraleCap) change = -kLuckMoraleCap - value;
    if (value <= 0) return -(double(change) * bad);
    if (-change <= value) return double(change) * good;
    return -(double(value) * good) - double(value + change) * bad;
}

double AiValueOfMorale(int32_t morale, int32_t change) {
    return ValueOfLuckAndMorale(morale, change, kAiGoodMorale, kAiBadMorale);
}

double AiValueOfLuck(int32_t luck, int32_t change) {
    return ValueOfLuckAndMorale(luck, change, double(kAiGoodLuck), double(kAiBadLuck));
}

int32_t StackHitPoints(const BattleStack& s, bool simulated) {
    int32_t total = (s.info.flags & kClone) ? 1 : s.info.hitPoints * s.count - s.healthLost;
    if (simulated) {
        total -= s.aiExpectedDamage;
        if (total < 0) total = 0;
    }
    return total;
}

std::optional<double> UnitCombatValue(const Battle& b, StackRef self, int32_t lowestAttack, int32_t lowestDefense,
                                      bool ranged, const CombatContext& c) {
    // Inlined here: army::enemyIsAdjacent GOG 0x4429f0 (CanShoot's EnemyAdjacentToHex on each hex of the stack)
    // covers: army::getControllingSide GOG 0x440140 via CanShoot -> EnemyAdjacentToHex -> IsEnemy -> ControllingSide
    const BattleStack& s = b.At(self);
    const std::optional<int32_t> attackModifier = AttackModifier(s, nullptr, ranged, c);
    if (!attackModifier) return H3_REFUSED;
    const int32_t attackDiff = *attackModifier - lowestAttack;
    const std::optional<int32_t> defenseModifier = DefenseModifier(s, c);
    if (!defenseModifier) return H3_REFUSED;
    const int32_t defenseDiff = *defenseModifier - lowestDefense;
    double defense = DefenderDamageReduction(s, ranged, c);
    defense = (double(defenseDiff) * kAiStatStep + 1.0) * defense;
    if (ranged) {
        const std::optional<bool> shoots = CanShoot(b, self, StackRef{}, c);
        if (!shoots) return H3_REFUSED;
        if (!*shoots) ranged = false;
    }
    double attack = double(attackDiff) * kAiStatStep + 1.0;
    if (!ranged && (s.info.flags & kShooter)) attack = attack * kShooterMeleeFactor;
    if (s.type == kBallista) {
        const game::HeroState* h = Controller(s, b.field);
        if (h) {
            const int8_t skill = h->secSkill[kArtillery];
            if (skill > Raw(SecondarySkillLevel::Basic)) attack = attack + attack;
            attack = attack * c.constants->artilleryValue[size_t(int(skill) + kSignedByteBias)];
        }
    }
    if (s.spellDuration[kSpellBless] != 0 || s.spellDuration[kSpellCurse] != 0) {
        const int32_t range = s.info.damageLow + s.info.damageHigh;
        const double base = double(range) / 2.0;
        attack = AverageDamage(s) / base * attack;
    }
    if (ranged && (s.info.flags & kTwoAttacks)) attack = attack + attack;
    const std::optional<CreatureStats> row = CreatureStatsAt(c, s.type);  // the exe's row past the table (UI round 22)
    if (!row) return H3_REFUSED;
    double result = std::sqrt(attack * defense) * double(row->fightValue);
    if (s.info.flags & (kSiegeWeapon | kSummonedFlag)) {
        const int32_t total = StackHitPoints(s, false);
        const int32_t side = s.side;
        if (side < 0 || side > 1 || b.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
        int32_t sum = 0;
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            const BattleStack& g = b.stacks[size_t(side)][size_t(i)];
            if (!(g.info.flags & (uint32_t(kSiegeWeapon) | kStackGone | kSummonedFlag)))
                sum += StackHitPoints(g, false);
        }
        if (total == 0)
            result = kNoHitPointsValue;
        else
            result = double(sum) * result / double(total + sum);
    }
    return result;
}

std::optional<int32_t> StackCombatValue(const Battle& b, StackRef self, int32_t lowestAttack, int32_t lowestDefense,
                                        const CombatContext& c) {
    const BattleStack& s = b.At(self);
    if (s.count <= 0) return 0;
    const std::optional<bool> ranged = CanShoot(b, self, StackRef{}, c);
    if (!ranged) return H3_REFUSED;
    const std::optional<double> value = UnitCombatValue(b, self, lowestAttack, lowestDefense, *ranged, c);
    if (!value) return H3_REFUSED;
    if (s.info.flags & kClone) return Ftol(double(s.count) * *value / kCloneValueDivisor);
    // A creature of 0 hit points divides by zero: masked on the x87, an infinity or NaN that _ftol makes 0.
    return Ftol(double(StackHitPoints(s, false)) * *value / double(s.info.hitPoints));
}

std::optional<int32_t> LossCombatValue(const Battle& b, StackRef self, int32_t lowestAttack, int32_t lowestDefense,
                                       bool ranged, int32_t damage, bool killsOnly, const CombatContext& c) {
    const BattleStack& s = b.At(self);
    std::optional<double> value = UnitCombatValue(b, self, lowestAttack, lowestDefense, ranged, c);
    if (!value) return H3_REFUSED;
    if (s.info.flags & kClone) return Ftol(double(s.count) * *value / kCloneValueDivisor);
    if (killsOnly) value = double(kKillsOnlyValue);  // a prvalue, as the literal was
    if (s.info.hitPoints == 0) return H3_REFUSED;
    int32_t lost = 0;
    if (damage % s.info.hitPoints + s.healthLost >= s.info.hitPoints) lost = s.healthLost;
    return Ftol(double(lost + damage) * *value / double(s.info.hitPoints));
}

std::optional<int32_t> SideCombatValue(const Battle& b, int32_t side, int32_t lowestAttack, int32_t lowestDefense,
                                       bool includeCripples, const CombatContext& c) {
    if (side < 0 || side > 1 || b.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
    int32_t total = 0;
    for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
        const StackRef r{int8_t(side), int8_t(i)};
        const BattleStack& s = b.At(r);
        if ((s.info.flags & kStackGone) || s.type == kArrowTowerType) continue;
        if (!includeCripples && CannotAttack(s)) continue;
        const std::optional<int32_t> v = StackCombatValue(b, r, lowestAttack, lowestDefense, c);
        if (!v) return H3_REFUSED;
        total += *v;
    }
    return total;
}

std::optional<AiParams> MakeAiParams(const Battle& b, int32_t side, int32_t difficulty, const CombatContext& c) {
    if (side < 0 || side > 1) return H3_REFUSED;
    AiParams p;
    p.ourGroup = side;
    p.enemyGroup = 1 - side;
    bool first = true;
    for (int g = 0; g < kSides; ++g) {
        if (b.stackCount[size_t(g)] > kStacksPerSide) return H3_REFUSED;
        for (int32_t i = 0; i < b.stackCount[size_t(g)]; ++i) {
            const StackRef r{int8_t(g), int8_t(i)};
            const BattleStack& s = b.At(r);
            if (s.count <= 0 || s.type == kArrowTowerType) continue;
            const std::optional<bool> ranged = CanShoot(b, r, StackRef{}, c);
            if (!ranged) return H3_REFUSED;
            const std::optional<int32_t> attack = AttackModifier(s, nullptr, *ranged, c);
            if (!attack) return H3_REFUSED;
            const std::optional<int32_t> defenseModifier = DefenseModifier(s, c);
            if (!defenseModifier) return H3_REFUSED;
            const int32_t defense = *defenseModifier;
            if (first || p.lowestAttack > *attack) p.lowestAttack = *attack;
            if (first || p.lowestDefense > defense) p.lowestDefense = defense;
            first = false;
        }
    }
    const std::optional<int32_t> fv = SideCombatValue(b, side, p.lowestAttack, p.lowestDefense, true, c);
    const std::optional<int32_t> afv = SideCombatValue(b, side, p.lowestAttack, p.lowestDefense, false, c);
    const std::optional<int32_t> ev = SideCombatValue(b, 1 - side, p.lowestAttack, p.lowestDefense, true, c);
    const std::optional<int32_t> aev = SideCombatValue(b, 1 - side, p.lowestAttack, p.lowestDefense, false, c);
    if (!fv || !afv || !ev || !aev) return H3_REFUSED;
    p.friendlyValue = *fv;
    p.awakeFriendlyValue = *afv;
    p.enemyValue = *ev;
    p.awakeEnemyValue = *aev;
    if (p.friendlyValue * kKillsOnlyRatio < p.enemyValue && (difficulty > 0 || b.notAi[size_t(side)])) p.killsOnly = 1;
    int32_t high = p.awakeFriendlyValue, low = p.awakeEnemyValue;
    if (high < low) {
        high = p.awakeEnemyValue;
        low = p.awakeFriendlyValue;
    }
    if (low * kMaxOddsRatio > high && high != 0) {
        const double ratio = double(high) / double(low);
        for (p.roundsLeft = 0; p.roundsLeft < kOddsSteps; ++p.roundsLeft)
            if (ratio >= kOddsLadder[p.roundsLeft]) break;
        ++p.roundsLeft;
    } else {
        p.roundsLeft = 1;
    }
    return p;
}

bool SimulateAttack(const Battle& b, const AiParams& p, StackRef us, int32_t& ourHits, StackRef enemy,
                    int32_t& enemyHits, bool ranged, int32_t distance, int32_t difficulty, const CombatContext& c) {
    if (ranged) {
        const std::optional<bool> shoots = CanShoot(b, us, StackRef{}, c);
        if (!shoots) return false;
        ranged = *shoots;
    }
    if (!SingleAttack(b, us, ourHits, enemy, enemyHits, ranged, distance, c)) return false;
    if (ourHits == 0 || enemyHits <= 0 || ranged) return true;
    const BattleStack& s = b.At(us);
    const BattleStack& t = b.At(enemy);
    const bool canRetaliate = !(s.info.flags & kFreeAttack) && t.spellDuration[kSpellStoneGaze] == 0 &&
                              t.retaliations > 0;
    if (canRetaliate && (difficulty > 0 || b.notAi[size_t(p.ourGroup)])) {
        if (!SingleAttack(b, enemy, enemyHits, us, ourHits, false, 0, c)) return false;
        if (ourHits == 0 || enemyHits == 0) return true;
    }
    if (s.info.flags & kTwoAttacks) return SingleAttack(b, us, ourHits, enemy, enemyHits, false, 0, c);
    return true;
}

std::optional<int32_t> SimpleAttackEffect(const Battle& b, const AiParams& p, StackRef us, int32_t ourTotal,
                                          StackRef enemy, int32_t enemyTotal, bool ranged, int32_t distance,
                                          int32_t difficulty, const CombatContext& c) {
    if (ranged) {
        const std::optional<bool> shoots = CanShoot(b, us, StackRef{}, c);
        if (!shoots) return H3_REFUSED;
        ranged = *shoots;
    }
    if (p.simulated) {
        ourTotal -= b.At(us).aiExpectedDamage;
        if (ourTotal <= 0) return 0;
        enemyTotal -= b.At(enemy).aiExpectedDamage;
        if (enemyTotal <= 0) return 0;
    }
    int32_t ourHits = ourTotal, enemyHits = enemyTotal;
    if (!SimulateAttack(b, p, us, ourHits, enemy, enemyHits, ranged, distance, difficulty, c)) return H3_REFUSED;
    std::optional<int32_t> value = LossCombatValue(b, enemy, p.lowestAttack, p.lowestDefense, ranged,
                                                   enemyTotal - enemyHits, p.killsOnly != 0, c);
    if (!value) return H3_REFUSED;
    if (ourTotal > ourHits) {
        const std::optional<int32_t> loss =
            LossCombatValue(b, us, p.lowestAttack, p.lowestDefense, ranged, ourTotal - ourHits, false, c);
        if (!loss) return H3_REFUSED;
        *value -= *loss;
    }
    return value;
}

std::optional<int32_t> SimpleAttackEffect(const Battle& b, const AiParams& p, StackRef us, StackRef enemy, bool ranged,
                                          int32_t distance, int32_t difficulty, const CombatContext& c) {
    return SimpleAttackEffect(b, p, us, StackHitPoints(b.At(us), false), enemy, StackHitPoints(b.At(enemy), false),
                              ranged, distance, difficulty, c);
}

std::optional<int32_t> RangedAttackValue(const Battle& b, const AiParams& p, StackRef us, StackRef enemy,
                                         int32_t difficulty, const CombatContext& c) {
    // covers: army::getTotalHitPoints GOG 0x443080 via SimpleAttackEffect -> StackHitPoints
    const std::optional<int32_t> value = SimpleAttackEffect(b, p, us, enemy, true, 0, difficulty, c);
    if (!value) return H3_REFUSED;
    if (!difficulty && !b.notAi[size_t(p.ourGroup)]) return value;
    const BattleStack& t = b.At(enemy);
    if (Incapacitated(t)) return *value / kIncapacitatedDivisor;
    if (!CannotAttack(t) && t.aiTarget != 0) {
        const std::optional<int32_t> time = AiTargetTime(b, enemy, c);
        if (!time) return H3_REFUSED;
        if (*time <= kTargetTimeCap) return *value / *time;
    }
    return *value / kTargetTimeCap;
}

std::optional<int32_t> ExchangeEffect(const Battle& b, const AiParams& p, StackRef us, StackRef enemy, int32_t distance,
                                      int32_t difficulty, const CombatContext& c) {
    const std::optional<bool> ranged = CanShoot(b, us, StackRef{}, c);
    if (!ranged) return H3_REFUSED;
    const int32_t ourHits = StackHitPoints(b.At(us), p.simulated != 0);
    const int32_t enemyHits = StackHitPoints(b.At(enemy), p.simulated != 0);
    int32_t ourLeft = ourHits, enemyLeft = enemyHits;
    if (!SimulateAttack(b, p, us, ourLeft, enemy, enemyLeft, *ranged, distance, difficulty, c)) return H3_REFUSED;
    if (enemyLeft > 0 && !SimulateAttack(b, p, enemy, enemyLeft, us, ourLeft, *ranged, 0, difficulty, c))
        return H3_REFUSED;
    const bool kills = p.killsOnly && !p.simulated;
    std::optional<int32_t> value =
        LossCombatValue(b, enemy, p.lowestAttack, p.lowestDefense, *ranged, enemyHits - enemyLeft, kills, c);
    if (!value) return H3_REFUSED;
    if (ourHits > ourLeft) {
        const std::optional<int32_t> loss =
            LossCombatValue(b, us, p.lowestAttack, p.lowestDefense, *ranged, ourHits - ourLeft, kills, c);
        if (!loss) return H3_REFUSED;
        *value -= *loss;
    }
    return value;
}

}  // namespace h3::combat
