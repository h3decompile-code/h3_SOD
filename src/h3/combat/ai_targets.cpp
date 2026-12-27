#include "h3/combat/ai_targets.h"
#include "h3/core/refusal.h"

#include "h3/combat/turn.h"

namespace h3::combat {

namespace {

constexpr int32_t kBallista = Raw(CreatureId::Ballista), kCatapultType = Raw(CreatureId::Catapult),
                  kArrowTowerType = Raw(CreatureId::ArrowTower);
constexpr int32_t kBind = Raw(SpellId::Bind), kStone = Raw(SpellId::Stone), kBlind = Raw(SpellId::Blind),
                  kHypnotize = Raw(SpellId::Hypnotize), kBerserkSpell = Raw(SpellId::Berserk);
constexpr int32_t kPlacementReach = 1000;       // tactics placement: every cell of the zone is in reach
constexpr int32_t kDefenderPlacementColumn = kHexColumns - 2;  // the defender's zone starts here at depth 0

bool OnGridCell(int32_t h) { return h >= 0 && h < kHexCount; }

}  // namespace

std::optional<bool> ConsiderAttack(Battle& b, StackRef self, StackRef enemy, int32_t value, int32_t distance,
                                   const CombatContext& c) {
    // Inlined here: hero::isWieldingArtifact GOG 0x4d91f0 (canShoot's Bow: AiTargetTime -> CanShoot -> Wears)
    BattleStack& s = b.At(self);
    const int32_t speed = StackSpeed(s);
    int32_t turns = 1;
    if (speed) {
        turns = (distance + speed - 1) / speed;
        if (turns < 1) turns = 1;
    }
    if (turns == 1) s.aiPossibleTargets |= 1u << (uint32_t(b.At(enemy).sideIndex) & kBitIndexMask);
    if (s.aiTarget) {
        const std::optional<int32_t> current = AiTargetTime(b, self, c);
        if (!current) return H3_REFUSED;
        if (turns > *current) return true;
        if (turns == *current && value <= s.aiTargetValue) return true;
    }
    s.aiTarget = EncodeAiTarget(enemy);
    s.aiTargetValue = value;
    s.aiTargetTime = distance;
    return true;
}

bool OutsidePlacement(const Battle& b, int32_t side, int32_t hex) {
    if (side == 0) return hex % kHexColumns > b.placementDepth * 2 + 1;
    return hex % kHexColumns < b.placementDepth * 2 + kDefenderPlacementColumn;
}

std::optional<bool> SeedCombatPosition(Battle& b, CombatSearch& s, StackRef self, int32_t side, int32_t limit,
                                       bool placement, int32_t baseSpeed, const PathConstants& k,
                                       const CombatContext& c) {
    const BattleStack& a = b.At(self);
    if (placement) {
        baseSpeed = kPlacementReach;
        limit = kPlacementReach;
    } else {
        if (baseSpeed < 0) baseSpeed = StackSpeed(a);
        if (a.spellDuration[kBind] != 0) limit = 0;
    }
    if (!FindCombatPath(b, s, self, side, -1, placement, limit, baseSpeed, k)) return H3_REFUSED;
    for (int32_t i = 0; i < kHexCount; ++i) {
        const CombatPathCell& cell = s.cells[size_t(i)];
        if (!(cell.flags & kCombatCellReached) || int32_t(cell.cost) > baseSpeed ||
            (cell.flags >> kCellFlightStepsShift) != 0)
            continue;
        if (placement && OutsidePlacement(b, side, i)) continue;
        b.availableLeft[size_t(i)] = 1;
        if ((a.info.flags & kDoubleWide) && !(a.info.flags & kSiegeWeapon)) {
            const int32_t second = i + (a.orientation ? 1 : -1);
            if (second % kHexColumns != 0 && second % kHexColumns != kHexColumns - 1) {
                if (placement && OutsidePlacement(b, side, second)) {
                    b.availableLeft[size_t(i)] = 0;
                } else {
                    if (!OnGridCell(second)) return H3_REFUSED;
                    b.availableRight[size_t(second)] = 1;
                }
            }
        }
    }
    // A shooter (not the catapult) can also aim at every enemy.
    const std::optional<bool> shoots = CanShoot(b, self, StackRef{}, c);
    if (!shoots) return H3_REFUSED;
    if (*shoots && !placement && b.At(self).type != kCatapultType) {
        const int32_t other = 1 - side;
        if (other < 0 || other > 1 || b.stackCount[size_t(other)] > kStacksPerSide) return H3_REFUSED;
        for (int32_t j = 0; j < b.stackCount[size_t(other)]; ++j) {
            const BattleStack& e = b.stacks[size_t(other)][size_t(j)];
            if ((e.info.flags & kStackGone) || e.type == kArrowTowerType) continue;
            if (!OnGridCell(e.position)) return H3_REFUSED;
            b.availableLeft[size_t(e.position)] = 1;
            if (e.info.flags & kDoubleWide) {
                if (!OnGridCell(SecondHex(e))) return H3_REFUSED;
                b.availableLeft[size_t(SecondHex(e))] = 1;
            }
        }
    }
    return true;
}

std::optional<bool> FindAiTargets(Battle& b, CombatSearch& s, int32_t side, StackRef current, bool meleeOnly,
                                  const AiParams& p, int32_t difficulty, const PathConstants& k,
                                  const CombatContext& c) {
    if (side < 0 || side > 1) return H3_REFUSED;
    const int32_t enemySide = 1 - side;
    if (b.stackCount[size_t(side)] > kStacksPerSide || b.stackCount[size_t(enemySide)] > kStacksPerSide)
        return H3_REFUSED;
    for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
        const StackRef us{int8_t(side), int8_t(i)};
        BattleStack& ours = b.At(us);
        ours.aiTarget = 0;
        ours.aiTargetValue = 0;
        ours.aiPossibleTargets = 0;
        ours.aiTargetTime = 0;
        if (ours.info.flags & kStackGone) continue;
        if ((ours.info.flags & kSiegeWeapon) && ours.type != kBallista) continue;
        if (p.simulated && StackHitPoints(ours, true) == 0) continue;
        if (ours.spellDuration[kStone] > 1 || ours.spellDuration[kBlind] > 1) continue;
        if (ours.spellDuration[kHypnotize] || ours.spellDuration[kBerserkSpell]) continue;
        if (!current.Null() && current.side == us.side && current.index == us.index) continue;
        const std::optional<bool> shooter = CanShoot(b, us, StackRef{}, c);
        if (!shooter) return H3_REFUSED;
        if (*shooter && meleeOnly) continue;
        if (!*shooter) {
            const std::optional<bool> seeded =
                SeedCombatPosition(b, s, us, side, meleeOnly ? StackSpeed(ours) : kNoReachLimit, b.tacticsPhase != 0,
                                   -1, k, c);
            if (!seeded) return H3_REFUSED;
        }
        for (int32_t j = 0; j < b.stackCount[size_t(enemySide)]; ++j) {
            const StackRef them{int8_t(enemySide), int8_t(j)};
            const BattleStack& theirs = b.At(them);
            if (theirs.type == kArrowTowerType) continue;
            if (meleeOnly && theirs.expectedMoveOrder >= b.At(us).expectedMoveOrder) continue;
            if (!*shooter) {
                if (!OnGridCell(theirs.position)) return H3_REFUSED;  // m_cells[] outside the squares
                if (!b.availableLeft[size_t(theirs.position)]) continue;
            }
            if (p.simulated && StackHitPoints(theirs, true) == 0) continue;
            int32_t time;
            if (*shooter) {
                time = 1;
            } else {
                time = s.cells[size_t(theirs.position)].cost;
                if (StackSpeed(b.At(us)) == 0 && time > 0) continue;
            }
            const std::optional<int32_t> effect = SimpleAttackEffect(
                b, p, us, them, *shooter, time > StackSpeed(b.At(us)) ? 0 : time, difficulty, c);
            if (!effect) return H3_REFUSED;
            if (!ConsiderAttack(b, us, them, *effect, time, c)) return H3_REFUSED;
        }
    }
    return true;
}

}  // namespace h3::combat
