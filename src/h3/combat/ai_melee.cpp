#include "h3/combat/ai_melee.h"
#include "h3/core/refusal.h"
#include "h3/game/town_state.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include <vector>

#include "h3/adv/hero_magic.h"
#include "h3/combat/ai_order.h"
#include "h3/combat/ai_spell_value.h"
#include "h3/combat/ai_targets.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/damage.h"
#include "h3/combat/siege.h"
#include "h3/combat/spell_effects.h"
#include "h3/combat/turn.h"
#include "h3/mod/hdplus.h"

namespace h3::combat {

namespace {

constexpr int32_t kCerberus = Raw(CreatureId::Cerberus), kCavalier = Raw(CreatureId::Cavalier),
                  kChampion = Raw(CreatureId::Champion), kBind = Raw(SpellId::Bind);
constexpr uint32_t kFlyingArmy = 1u << 1;
constexpr uint32_t kExtendedAttack = kAttacksTwoHexes, kMultiHeaded = kMultiHead;
constexpr uint32_t kCatapultFlag = 1u << 5;     // creature flag: attacks the walls (cyclopes)
constexpr uint32_t kFireballAttack = 1u << 20;  // creature flag: the attack hits the cells around (magogs)
// A double-wide stack has 8 cells around it, a single one 6 (kHexDirections).
constexpr int32_t kWideDirections = 8;
constexpr uint32_t kAllWideDirections = 0xff, kAllDirections = 0x3f;  // every direction's bit
constexpr uint8_t kFireWallObstacle = 0x10;     // BattleField::obstacleBits: a fire wall burns on the cell
// The wall sections whose archers count (m_wallLevel): the upper tower, the lower tower and the keep.
constexpr int32_t kSectionUpperTower = 5, kSectionLowerTower = 13, kSectionKeep = 14;
constexpr int32_t kHardDifficulty = 2;          // difficulty 0..4: from Rook (hard) on the AI looks further
// CombatPathCell: pos bits 0..9 the hex; the flags the search keeps (bits 1..25: not reached, no flight steps).
constexpr uint32_t kCellHexMask = 0x3ffu, kCellFlagsKeep = 0x3fffffeu;
// The actions the AI chooses (BattleAction) as compile-time constants: a Raw() call in the code changes MSVC's
// inlining decisions.
constexpr int32_t kActionWalk = Raw(BattleAction::Walk), kActionDefend = Raw(BattleAction::Defend),
                  kActionWalkAttack = Raw(BattleAction::WalkAttack), kActionShoot = Raw(BattleAction::Shoot),
                  kActionWait = Raw(BattleAction::Wait), kActionCatapult = Raw(BattleAction::Catapult),
                  kActionNothing = Raw(BattleAction::Nothing);

bool Valid(int32_t h) { return h >= 0 && h < kHexCount; }
// army::offsetToFront GOG 0x445cd0.
int32_t OffsetToFront(const BattleStack& s) { return s.orientation ? 1 : -1; }
uint32_t Bit(const BattleStack& s) { return 1u << (uint32_t(s.sideIndex) & kBitIndexMask); }

// m_adjacentCells[hex][dir]. nullopt: a hex outside the table.
std::optional<int32_t> Adjacent(const Battle& b, int32_t hex, int32_t dir) {
    if (!Valid(hex)) return H3_REFUSED;
    return b.adjacency[size_t(hex) * kHexDirections + size_t(dir)];
}

// army::getClockwise / getCounterClockwise.
std::optional<int32_t> Turn(const BattleStack& s, int32_t dir, int32_t step, const CombatContext& c) {
    if (s.info.flags & kDoubleWide) {
        if (dir < 0 || dir >= kWideDirections) return H3_REFUSED;
        return c.attack->circleDir[(c.attack->circleIndex[dir] + step) % kWideDirections];
    }
    return (dir + (step == 1 ? 1 : kHexDirections - 1)) % kHexDirections;
}

// army::getMultiHeadDirections GOG 0x448ab0 (ourHex, enemy, enemyHex).
std::optional<uint32_t> MultiHeadDirections(const Battle& b, const BattleStack& s, int32_t ourHex,
                                            const BattleStack& enemy, int32_t enemyHex, const CombatContext& c) {
    uint32_t mask = (s.info.flags & kDoubleWide) ? kAllWideDirections : kAllDirections;
    if (s.type == kCerberus) {
        const std::optional<int32_t> dir = DirectionToHex(b, s, ourHex, enemy, enemyHex);
        if (!dir) return H3_REFUSED;
        const std::optional<int32_t> ccw = Turn(s, *dir, kWideDirections - 1, c), cw = Turn(s, *dir, 1, c);
        if (!ccw || !cw) return H3_REFUSED;
        mask = 1u << (uint32_t(*dir) & kBitIndexMask);
        mask |= 1u << (uint32_t(*ccw) & kBitIndexMask);
        mask |= 1u << (uint32_t(*cw) & kBitIndexMask);
    }
    return mask;
}

std::optional<int32_t> LossOf(const Battle& b, StackRef us, StackRef target, int32_t troops, bool killsOnly,
                              const AiParams& p, const CombatContext& c) {
    std::optional<int32_t> damage = AverageDamageAgainst(b.At(us), b.At(target), false, troops, true, 0, c);
    if (!damage) return H3_REFUSED;
    if (p.simulated) *damage = std::min(*damage, StackHitPoints(b.At(target), true));
    return LossCombatValue(b, target, p.lowestAttack, p.lowestDefense, false, *damage, killsOnly, c);
}

// getAttackTime(cell): no speed: 1 at the start, else 100; the rounds to cover the cost, one more into the moat.
int32_t AttackTime(const AttackHexChooser& h, const CombatPathCell& cell, int32_t hex) {
    if (h.speed == 0) return 0 < cell.cost ? 100 : 1;
    int32_t turns = (int32_t(cell.cost) + h.speed - 1) / h.speed;
    if (h.search->moat[size_t(hex)]) ++turns;  // isMoat(the cell's hex)
    return turns < 1 ? 1 : turns;
}

// getHexAttackValue GOG 0x436180 (hex, checked): at difficulty above 0 or for a human side, the shooting value lost by
// each enemy shooter next to hex (once each) that could otherwise shoot: (its value shooting - in melee) * hit points /
// per creature, at least 1.
std::optional<int32_t> HexAttackValue(const Battle& b, const AttackHexChooser& h, int32_t hex, uint32_t& checked,
                                      int32_t difficulty, const CombatContext& c) {
    const AiParams& p = *h.params;
    if (!difficulty && !b.notAi[size_t(p.ourGroup)]) return 0;
    int32_t value = 0;
    for (int32_t dir = 0; dir < kHexDirections; ++dir) {
        const std::optional<int32_t> index = Adjacent(b, hex, dir);
        if (!index) return H3_REFUSED;
        if (!Valid(*index)) continue;
        const StackRef e = CellStack(b, *index);
        if (e.Bad()) return H3_REFUSED;
        if (e.Null()) continue;
        const BattleStack& enemy = b.At(e);
        if (enemy.side == b.currentActiveSide) continue;
        if (e == h.attacker) continue;
        if (checked & Bit(enemy)) continue;
        checked |= Bit(enemy);
        const std::optional<bool> shoots = CanShoot(b, e, h.attacker, c);
        if (!shoots) return H3_REFUSED;
        if (!*shoots) continue;
        const int32_t hits = StackHitPoints(enemy, p.simulated != 0);
        if (hits == 0) continue;
        const std::optional<double> ranged = UnitCombatValue(b, e, p.lowestAttack, p.lowestDefense, true, c);
        const std::optional<double> melee = UnitCombatValue(b, e, p.lowestAttack, p.lowestDefense, false, c);
        if (!ranged || !melee) return H3_REFUSED;
        const double combatValue = *ranged - *melee;
        int32_t share = Ftol(combatValue * double(hits) / double(enemy.info.hitPoints));
        if (share < 1) share = 1;
        value += share;
    }
    return value;
}

bool CheckAdjacentHexes(const Battle& b, AttackHexChooser& h, int32_t enemyHex, int32_t start, int32_t stop,
                        int32_t difficulty, const CombatContext& c) {
    const AiParams& p = *h.params;
    const BattleStack& att = b.At(h.attacker);
    const BattleStack& def = b.At(h.defender);
    const bool clever = difficulty > 0 || b.notAi[size_t(p.ourGroup)];
    for (int32_t dir = start; dir < stop; ++dir) {
        const std::optional<int32_t> hexo = Adjacent(b, enemyHex, dir);
        if (!hexo) return false;
        const int32_t hex = *hexo;
        if (!Valid(hex)) continue;
        const CombatPathCell& cell = h.search->cells[size_t(hex)];
        if (!(cell.flags & kCombatCellReached)) continue;
        if ((cell.flags >> kCellFlightStepsShift) > 0) continue;
        const int32_t turns = AttackTime(h, cell, hex);
        if (h.bestHex >= 0 && h.bestTime < turns) continue;
        uint32_t checked = 0;
        std::optional<int32_t> v = HexAttackValue(b, h, hex, checked, difficulty, c);
        if (!v) return false;
        int32_t value = *v;
        if (clever) {
            if (att.info.flags & kMultiHeaded) {
                const std::optional<int32_t> x =
                    MultiHeadBonus(b, b.currentActiveSide, h.attacker, hex, h.ourTroops, h.defender, def.position, p, c);
                if (!x) return false;
                value += *x;
            }
            if (att.info.flags & kExtendedAttack) {
                const std::optional<int32_t> x =
                    BreathBonus(b, b.currentActiveSide, h.attacker, hex, h.ourTroops, h.defender, def.position, p, c);
                if (!x) return false;
                value += *x;
            }
            const bool retaliates = !(att.info.flags & (1u << 16)) && def.spellDuration[kSpellStoneGaze] == 0 &&
                                    def.retaliations > 0;
            if (retaliates) {
                if (def.info.flags & kMultiHeaded) {
                    const std::optional<int32_t> x =
                        MultiHeadBonus(b, def.side, h.defender, def.position, h.enemyTroopsLeft, h.attacker, hex, p, c);
                    if (!x) return false;
                    value -= *x;
                }
                if (def.info.flags & kExtendedAttack) {
                    const std::optional<int32_t> x =
                        BreathBonus(b, def.side, h.defender, def.position, h.enemyTroopsLeft, h.attacker, hex, p, c);
                    if (!x) return false;
                    value -= *x;
                }
            }
        }
        int32_t threat = (*h.enemyAttacks)[size_t(hex)];
        if (att.info.flags & kDoubleWide) {
            const int32_t other = hex + OffsetToFront(att);
            v = HexAttackValue(b, h, other, checked, difficulty, c);
            if (!v || !Valid(other)) return false;
            value += *v;
            threat = std::min((*h.enemyAttacks)[size_t(other)], threat);
        }
        value += threat;
        if (h.bestHex >= 0 && turns == h.bestTime) {
            if (value < h.bestValue) continue;
            if (value == h.bestValue) {
                const int32_t difference = int32_t(cell.cost) - int32_t(h.search->cells[size_t(h.bestHex)].cost);
                if ((att.type == kCavalier || att.type == kChampion) && clever) {
                    if (difference <= 0) continue;
                } else if (difference >= 0) {
                    continue;
                }
            }
        }
        h.bestValue = value;
        h.bestHex = hex;
        h.bestTime = turns;
    }
    return true;
}

// findAttackHexes(other, enemy, search, result): the cells around our stack (both halves: 6 or 8 directions; for a
// double-wide enemy also the half ring beyond, by its facing) the enemy reaches within its speed.
std::optional<bool> FindAttackHexes(const Battle& b, StackRef other, const BattleStack& enemy, const CombatSearch& s,
                                    std::vector<int32_t>& result) {
    result.clear();
    const BattleStack& o = b.At(other);
    const int32_t limit = StackSpeed(enemy);
    auto sweep = [&](int32_t target, int32_t start, int32_t stop) -> bool {
        for (int32_t dir = start; dir < stop; ++dir) {
            const std::optional<int32_t> hex = AdjacentHex(o, b, target, dir);
            if (!hex) return false;
            if (!Valid(*hex)) continue;
            const CombatPathCell& cell = s.cells[size_t(*hex)];
            if (!(cell.flags & kCombatCellReached)) continue;
            if (int32_t(cell.cost) > limit) continue;
            result.push_back(*hex);
        }
        return true;
    };
    if (!sweep(o.position, 0, (o.info.flags & kDoubleWide) ? kWideDirections : kHexDirections)) return H3_REFUSED;
    if (enemy.info.flags & kDoubleWide) {
        const int32_t second = o.position - OffsetToFront(enemy);
        if (!(enemy.orientation == 0 ? sweep(second, 0, 3) : sweep(second, 3, kHexDirections))) return H3_REFUSED;
    }
    return true;
}

// combatManager::markMultiheadedEnemy(us, enemy, attacks, limit, search, params): for each of our other stacks the
// enemy reaches (valid move, cost within its speed), every cell around it the enemy could strike from, and from there
// every cell its heads cover: the first time a cell is priced it gets the enemy's value, later only -1 more (once per
// stack), floored by the limit.
bool MarkMultiheadedEnemy(const Battle& b, StackRef us, StackRef enemy, std::array<int32_t, kHexCount>& attacks,
                          int32_t limit, const CombatSearch& s, const AiParams& p, int32_t difficulty,
                          const CombatContext& c) {
    const std::optional<int32_t> effect = SimpleAttackEffect(b, p, enemy, us, false, 0, difficulty, c);
    if (!effect) return false;
    const int32_t value = -*effect;
    const BattleStack& e = b.At(enemy);
    std::array<uint8_t, kHexCount> priced{}, counted{};
    std::vector<int32_t> hexes;
    const int32_t group = p.ourGroup;
    for (int32_t i = 0; i < b.stackCount[size_t(group)]; ++i) {
        const StackRef r{int8_t(group), int8_t(i)};
        const BattleStack& other = b.At(r);
        if (other.info.flags & kStackGone) continue;
        if (r == us) continue;
        if (other.type == Raw(CreatureId::ArrowTower)) continue;
        if (p.simulated && StackHitPoints(other, true) == 0) continue;
        if (!Valid(other.position)) return false;
        if (!b.availableLeft[size_t(other.position)]) continue;
        if (int32_t(s.cells[size_t(other.position)].cost) > StackSpeed(e)) continue;
        counted.fill(0);
        if (!FindAttackHexes(b, r, e, s, hexes)) return false;
        for (size_t j = hexes.size(); j-- > 0;) {
            const int32_t hex = hexes[j];
            const std::optional<uint32_t> directions = MultiHeadDirections(b, e, hex, other, other.position, c);
            if (!directions) return false;
            for (int32_t dir = (e.info.flags & kDoubleWide) ? kWideDirections : kHexDirections; dir-- > 0;) {
                if (!(*directions & (1u << dir))) continue;
                const std::optional<int32_t> target = AdjacentHex(e, b, hex, dir);
                if (!target) return false;
                if (!Valid(*target)) continue;
                const size_t t = size_t(*target);
                if (counted[t]) continue;
                if (priced[t])
                    --attacks[t];
                else
                    attacks[t] += value;
                if (attacks[t] < limit) attacks[t] = limit;
                priced[t] = 1;
                counted[t] = 1;
            }
        }
    }
    return true;
}

}  // namespace

std::optional<int32_t> EnemyAttackLimit(const Battle& b, StackRef us, const AiParams& p, const CombatContext& c) {
    const int32_t hits = StackHitPoints(b.At(us), p.simulated != 0);
    const std::optional<bool> ranged = CanShoot(b, us, StackRef{}, c);
    if (!ranged) return H3_REFUSED;
    const std::optional<int32_t> loss = LossCombatValue(b, us, p.lowestAttack, p.lowestDefense, *ranged, hits, false, c);
    if (!loss) return H3_REFUSED;
    return -*loss;
}

std::optional<bool> MarkEnemyAttacks(Battle& b, CombatSearch& s, StackRef us, std::array<int32_t, kHexCount>& attacks,
                                     uint32_t& dangerous, const AiParams& p, int32_t difficulty, const PathConstants& k,
                                     const CombatContext& c) {
    const int32_t side = p.ourGroup, enemySide = p.enemyGroup;
    const std::optional<int32_t> floor = EnemyAttackLimit(b, us, p, c);
    if (!floor) return H3_REFUSED;
    dangerous = 0;
    if (b.stackCount[size_t(side)] > kStacksPerSide || b.stackCount[size_t(enemySide)] > kStacksPerSide)
        return H3_REFUSED;
    for (int32_t i = 0; i < b.stackCount[size_t(enemySide)]; ++i) {
        const StackRef er{int8_t(enemySide), int8_t(i)};
        const BattleStack& enemy = b.At(er);
        const bool cannotAttack = Incapacitated(enemy) || (enemy.info.flags & kStackGone) ||
                                  enemy.type == Raw(CreatureId::FirstAidTent) ||
                                  enemy.type == Raw(CreatureId::AmmoCart);
        if (cannotAttack || enemy.type == Raw(CreatureId::ArrowTower)) continue;
        const std::optional<bool> shoots = CanShoot(b, er, StackRef{}, c);
        if (!shoots) return H3_REFUSED;
        if (*shoots) {
            dangerous |= Bit(enemy);
            continue;
        }
        const int32_t speed = StackSpeed(enemy);
        if (!SeedCombatPosition(b, s, er, enemySide, speed + 1, false, speed + 1, k, c)) return H3_REFUSED;
        bool reaches = false;
        for (int32_t j = 0; j < b.stackCount[size_t(side)]; ++j) {
            const BattleStack& f = b.stacks[size_t(side)][size_t(j)];
            if ((f.info.flags & kStackGone) || f.type == Raw(CreatureId::ArrowTower)) continue;
            if (!Valid(f.position)) return H3_REFUSED;
            if (b.availableLeft[size_t(f.position)] && int32_t(s.cells[size_t(f.position)].cost) <= StackSpeed(enemy)) {
                reaches = true;
                break;
            }
        }
        if (reaches) {
            dangerous |= Bit(enemy);
            if ((enemy.info.flags & kMultiHeaded) && difficulty >= kHardDifficulty && !b.notAi[size_t(side)] &&
                !MarkMultiheadedEnemy(b, us, er, attacks, *floor, s, p, difficulty, c))
                return H3_REFUSED;
            continue;
        }
        const std::optional<int32_t> effect = SimpleAttackEffect(b, p, er, us, false, 0, difficulty, c);
        if (!effect) return H3_REFUSED;
        const int32_t value = -*effect;
        if (value >= 0) continue;
        for (int32_t hex = 0; hex < kHexCount; ++hex) {
            if (!(s.cells[size_t(hex)].flags & kCombatCellReached)) continue;
            attacks[size_t(hex)] += value;
            if (attacks[size_t(hex)] < *floor) attacks[size_t(hex)] = *floor;
        }
        if (enemy.info.flags & kDoubleWide) {
            const int32_t direction = enemy.orientation ? 1 : 4;
            for (int32_t hex = 0; hex < kHexCount; ++hex) {
                if (!(s.cells[size_t(hex)].flags & kCombatCellReached)) continue;
                if (s.moat[size_t(hex)]) continue;
                const int32_t adjacent = b.adjacency[size_t(hex) * kHexDirections + size_t(direction)];
                if (!Valid(adjacent)) continue;
                if (s.cells[size_t(adjacent)].flags & kCombatCellReached) continue;
                attacks[size_t(adjacent)] += value;
                if (attacks[size_t(adjacent)] < *floor) attacks[size_t(adjacent)] = *floor;
            }
        }
    }
    return true;
}

std::optional<int32_t> AreaEffectThreat(const Battle& b, int32_t side, StackRef us, uint32_t marked, const AiParams& p,
                                        const CombatContext& c) {
    if (side < 0 || side > 1 || b.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
    const BattleStack& ours = b.At(us);
    int32_t total = 0;
    for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
        const StackRef er{int8_t(side), int8_t(i)};
        const BattleStack& enemy = b.At(er);
        if (!(marked & Bit(enemy))) continue;
        if (enemy.info.flags & kFireballAttack) {
            const std::optional<bool> shoots = CanShoot(b, er, StackRef{}, c);
            if (!shoots) return H3_REFUSED;
            if (*shoots) {
                const std::optional<int32_t> d = AverageDamageAgainst(enemy, ours, true, enemy.count, true, 0, c);
                if (!d) return H3_REFUSED;
                total += *d;
            }
        }
        if (enemy.info.flags & kExtendedAttack) {
            const std::optional<int32_t> d = AverageDamageAgainst(enemy, ours, false, enemy.count, true, 0, c);
            if (!d) return H3_REFUSED;
            total += *d;
        }
    }
    if (CanCastSpells(b, side, true, c)) {
        const game::HeroState* hero = b.field.heroes[size_t(side)];
        int32_t best = 0;
        for (int32_t spell = Raw(SpellId::QuickSand); spell < Raw(SpellId::Stone); ++spell) {
            if (!hero->availableSpells[spell]) continue;
            if (spell != Raw(SpellId::FrostRing) && spell != Raw(SpellId::Fireball) && spell != Raw(SpellId::Inferno) &&
                spell != Raw(SpellId::MeteorShower))
                continue;
            const std::optional<int32_t> mastery =
                adv::SpellExpertise(*hero, spell, b.field.specialTerrain, *c.tables);
            if (!mastery) return H3_REFUSED;
            const int32_t other = 1 - side;
            const std::optional<int32_t> cost = adv::SpellCost(
                *hero, spell, b.hasArmyGroup[size_t(other)] ? b.armyGroupTypes[size_t(other)].data() : nullptr,
                b.field.specialTerrain, *c.tables);
            if (!cost) return H3_REFUSED;
            if (*cost > hero->spellPoints) continue;
            const game::SpellInfo& sp = (*c.spells)[size_t(spell)];
            const std::optional<int32_t> effect = MasteryEffect(c, spell, *mastery);
            if (!effect) return H3_REFUSED;
            // Inlined here: combatManager::computeSpellDamage GOG 0x5a7890 (the mastery effect + power factor *
            // spell power, then modifySpellDamage: SpellDamageOnTarget).
            const std::optional<int32_t> damage =
                SpellDamageOnTarget(*effect + sp.power * b.spellPower[size_t(side)], spell, hero, &ours, c);
            const std::optional<double> chance = CastWorkChance(b, spell, side, us, false, true, c);
            if (!damage || !chance) return H3_REFUSED;
            // The damage through a float first (GOG 0x41faf8: fild, fstp dword, fmul dword; coverage round 22's fix).
            const int32_t value = Ftol(*chance * double(float(*damage)));
            if (value > best) best = value;
        }
        total += best;
    }
    if (total <= 0) return total;
    const std::optional<bool> ranged = CanShoot(b, us, StackRef{}, c);
    if (!ranged) return H3_REFUSED;
    return LossCombatValue(b, us, p.lowestAttack, p.lowestDefense, *ranged, total, false, c);
}

std::optional<bool> MarkFriendlyArmies(const Battle& b, StackRef us, std::array<int32_t, kHexCount>& attacks,
                                       uint32_t marked, const AiParams& p, const CombatContext& c) {
    const std::optional<int32_t> area = AreaEffectThreat(b, p.enemyGroup, us, marked, p, c);
    const std::optional<int32_t> floor = EnemyAttackLimit(b, us, p, c);
    if (!area || !floor) return H3_REFUSED;
    std::array<uint8_t, kHexCount> checked{};
    const int32_t group = p.ourGroup;
    if (b.stackCount[size_t(group)] > kStacksPerSide) return H3_REFUSED;
    const std::optional<bool> ranged = CanShoot(b, us, StackRef{}, c);
    if (!ranged) return H3_REFUSED;
    for (int32_t i = 0; i < b.stackCount[size_t(group)]; ++i) {
        const StackRef fr{int8_t(group), int8_t(i)};
        const BattleStack& f = b.At(fr);
        if ((f.info.flags & kStackGone) || f.type == Raw(CreatureId::ArrowTower) || fr == us) continue;
        int32_t meleeValue = 0;
        if (f.info.flags & kExtendedAttack) {
            const std::optional<int32_t> damage = AverageDamageAgainst(f, b.At(us), false, f.count, true, 0, c);
            if (!damage) return H3_REFUSED;
            const std::optional<int32_t> v =
                LossCombatValue(b, us, p.lowestAttack, p.lowestDefense, *ranged, *damage, false, c);
            if (!v) return H3_REFUSED;
            meleeValue = *v;
        }
        if (*area == 0 && meleeValue == 0) continue;
        for (int32_t dir = (f.info.flags & kDoubleWide) ? kWideDirections : kHexDirections; dir-- > 0;) {
            const std::optional<int32_t> hexo = AdjacentHex(f, b, f.position, dir);
            if (!hexo) return H3_REFUSED;
            const int32_t hex = *hexo;
            if (!Valid(hex)) continue;
            if (*area != 0) {
                if (checked[size_t(hex)]) {
                    --attacks[size_t(hex)];
                } else {
                    checked[size_t(hex)] = 1;
                    attacks[size_t(hex)] -= *area;
                }
                if (attacks[size_t(hex)] < *floor) attacks[size_t(hex)] = *floor;
            }
            if (f.info.flags & kExtendedAttack) {
                const std::optional<int32_t> far = RelativeHex(f, b, hex, dir);
                if (!far) return H3_REFUSED;
                if (!Valid(*far)) continue;
                attacks[size_t(*far)] -= meleeValue;
                if (attacks[size_t(*far)] < *floor) attacks[size_t(*far)] = *floor;
            }
        }
    }
    return true;
}

std::optional<bool> MarkFirewalls(const Battle& b, StackRef us, std::array<int32_t, kHexCount>& attacks,
                                  const AiParams& p, const CombatContext& c) {
    for (int32_t i = 0; i < kHexCount; ++i) {
        if (!(b.field.obstacleBits[size_t(i)] & kFireWallObstacle)) continue;
        const int32_t index = b.obstacleIndex[size_t(i)];
        if (index < 0 || size_t(index) >= b.obstacles.size()) return H3_REFUSED;
        const Battle::Obstacle& o = b.obstacles[size_t(index)];
        if (o.ownerSide < 0 || o.ownerSide > 1) return H3_REFUSED;  // m_heroes[owner] outside the pair
        const std::optional<int32_t> damage =
            SpellDamageOnTarget(o.damage, Raw(SpellId::FireWall), b.field.heroes[size_t(o.ownerSide)], &b.At(us), c);
        if (!damage) return H3_REFUSED;
        const std::optional<int32_t> loss =
            LossCombatValue(b, us, p.lowestAttack, p.lowestAttack, false, *damage, p.killsOnly != 0, c);
        if (!loss) return H3_REFUSED;
        attacks[size_t(i)] -= *loss;
    }
    return true;
}

std::optional<bool> MarkMoat(const Battle& b, StackRef us, std::array<int32_t, kHexCount>& attacks, const AiParams& p,
                             const PathConstants& k, const CombatContext& c) {
    if (!b.field.hasMoat) return true;
    if (!b.field.hasTown) return H3_REFUSED;  // m_defendingTown->m_type: a null read
    auto row = [&](const uint8_t* hexes, int32_t gate) -> bool {
        for (int32_t r = 0; r < 11; ++r) {
            const int32_t hex = hexes[r];
            if (b.field.siegeKind != 3 && hex == gate) continue;
            const int32_t damage = k.siegeHitPoints[size_t(int8_t(b.field.townType) + 128)];
            const std::optional<int32_t> loss =
                LossCombatValue(b, us, p.lowestAttack, p.lowestAttack, false, damage, p.killsOnly != 0, c);
            if (!loss || !Valid(hex)) return false;
            attacks[size_t(hex)] -= *loss;
        }
        return true;
    };
    if (!row(c.constants->moatA, kGateHex)) return H3_REFUSED;
    if (!b.moatSecond) return true;
    if (!row(c.constants->moatB, kFortressGateHex)) return H3_REFUSED;
    return true;
}

std::optional<int32_t> AttackChange(const Battle& b, StackRef us, StackRef enemy, const AiParams& p,
                                    const CombatContext& c) {
    const BattleStack& e = b.At(enemy);
    if (e.spellDuration[kSpellStoneGaze] || e.retaliations == 0) return 0;
    if (e.retaliations > 1) return 0;
    int32_t enemyHits = StackHitPoints(e, p.simulated != 0);
    const int32_t ourHits = StackHitPoints(b.At(us), p.simulated != 0);
    const std::optional<int32_t> damage = AiAttackDamage(b, us, ourHits, enemy, false, 0, c);
    if (!damage) return H3_REFUSED;
    enemyHits -= *damage;
    if (enemyHits <= 0) return 0;
    const std::optional<double> cv = UnitCombatValue(b, enemy, p.lowestAttack, p.lowestDefense, false, c);
    if (!cv || e.info.hitPoints == 0) return H3_REFUSED;
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1 || b.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
    int32_t committed = 0, bestOther = 0;
    for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
        const StackRef fr{int8_t(side), int8_t(i)};
        const BattleStack& f = b.At(fr);
        if (f.type == Raw(CreatureId::ArrowTower)) continue;
        if (!(f.aiPossibleTargets & Bit(e))) continue;
        // getAttackValue(friend, enemy, enemyHits, params).
        const std::optional<int32_t> hit = AiAttackDamage(b, fr, StackHitPoints(f, p.simulated != 0), enemy, false, 0, c);
        if (!hit) return H3_REFUSED;
        const int32_t dealt = std::min(*hit, enemyHits);
        int32_t value;
        if (p.killsOnly)
            value = Ftol(double((enemyHits % e.info.hitPoints + dealt) / e.info.hitPoints) * *cv);
        else
            value = Ftol(double(dealt) * *cv / double(e.info.hitPoints));
        const int32_t change = value - f.aiTargetValue;
        if (f.aiTarget == EncodeAiTarget(enemy) && change > 0)
            committed += change;
        else if (change > bestOther)
            bestOther = change;
    }
    return committed + bestOther;
}

std::optional<bool> HasRangedAdvantage(const Battle& b, const AiParams& p, const CombatContext& c) {
    std::array<int32_t, kSides> total{}, shooter{};
    for (int side = 0; side < kSides; ++side) {
        if (b.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            const StackRef r{int8_t(side), int8_t(i)};
            const BattleStack& s = b.At(r);
            if ((s.info.flags & kStackGone) || Incapacitated(s) || s.type == Raw(CreatureId::ArrowTower)) continue;
            const std::optional<int32_t> value = StackCombatValue(b, r, p.lowestAttack, p.lowestDefense, c);
            const std::optional<bool> shoots = CanShoot(b, r, StackRef{}, c);
            if (!value || !shoots) return H3_REFUSED;
            total[size_t(side)] += *value;
            if (*shoots) shooter[size_t(side)] += *value;
        }
        const game::HeroState* hero = b.field.heroes[size_t(side)];
        if (hero && CanCastSpells(b, side, true, c)) {
            std::optional<SpellValue> valuer = MakeSpellValue(*hero, b.field.heroMapTerrain[size_t(side)], c);
            if (!valuer) return H3_REFUSED;
            valuer->stackValue = total[size_t(side)];
            const std::optional<int32_t> best = BestSpellValue(*valuer, kSpellValueDamage, c);
            if (!best) return H3_REFUSED;
            shooter[size_t(side)] += *best;
        }
    }
    if (b.field.siege >= kSiegeCitadel) {
        if (!b.field.hasTown) return H3_REFUSED;  // calcNumLevelArchers on a null town
        game::TownState town;  // town::calcNumLevelArchers over the battle's town masks
        town.buildable = b.field.townLegal;
        town.built = b.field.townBuilt;
        int32_t archers = 0, archerLevel = 0;
        game::CalcNumLevelArchers(town, archers, archerLevel);
        const int32_t archerValue = (*c.creatures)[Raw(CreatureId::Archer)].aiValue;
        if (b.wallLevel[kSectionKeep] > 0) shooter[1] += archerValue * archers;
        if (b.field.siege == kSiegeCastle) {
            if (b.wallLevel[kSectionLowerTower] > 0) shooter[1] += archerValue * (archers + 1) / 2;
            if (b.wallLevel[kSectionUpperTower] > 0) shooter[1] += archerValue * (archers + 1) / 2;
        }
    }
    return shooter[size_t(p.ourGroup)] > shooter[size_t(p.enemyGroup)];
}

bool InCastle(int32_t hex, const CombatContext& c) { return hex >= c.constants->wallColumns[hex / kHexColumns]; }

std::optional<bool> ShouldStayInCastle(const Battle& b, const AiParams& p, const CombatContext& c) {
    if (!b.field.siege) return false;
    if (p.ourGroup != 1) return false;
    for (size_t k = 0; k < 5; ++k) {
        const int32_t target = c.constants->gateTargets[k];
        if (target < 0 || target >= int32_t(b.wallLevel.size())) return H3_REFUSED;
        if (b.wallLevel[size_t(target)]) continue;
        const int32_t hex = c.constants->gateBlockedHex[k];
        if (hex == -1) {
            // A target with no blocked row: hexIsBlocked(-1) reads the attributes of the cell before the squares, the
            // dword at +0x164 (grid shade bytes 0x5d..0x60), for the blocked bit 2.
            if (!(b.gridShade[0x5d] & 2)) return false;
            continue;
        }
        if (!Valid(hex)) return H3_REFUSED;  // the cell's attributes outside the squares
        const std::optional<bool> blocked = HexBlocked(b, hex);
        if (!blocked) return H3_REFUSED;
        if (!*blocked) return false;
    }
    const std::optional<bool> advantage = HasRangedAdvantage(b, p, c);
    if (!advantage) return H3_REFUSED;
    if (!*advantage) return false;
    for (int32_t i = 0; i < b.stackCount[size_t(p.ourGroup)]; ++i) {
        const BattleStack& s = b.stacks[size_t(p.ourGroup)][size_t(i)];
        if ((s.info.flags & kStackGone) || s.type == Raw(CreatureId::ArrowTower)) continue;
        if (!Valid(s.position)) return H3_REFUSED;
        if (!InCastle(s.position, c)) return false;
    }
    return true;
}

std::optional<bool> MoveToward(Battle& b, CombatSearch& s, StackRef us, int32_t target,
                               const std::array<int32_t, kHexCount>* attacks, bool considerWaiting,
                               int32_t difficulty, const PathConstants& k) {
    const BattleStack& a = b.At(us);
    if (a.spellDuration[kBind] != 0 || StackSpeed(a) == 0) return false;
    const bool placement = b.tacticsPhase != 0;
    if (!FindCombatPath(b, s, us, b.currentActiveSide, target, placement, kNoReachLimit, -1, k)) return H3_REFUSED;
    if (s.path.empty()) return false;
    b.nextAction = kActionWalk;
    int32_t moveLeft = StackSpeed(a);
    int32_t pathIndex = int32_t(s.path.size()) - 1;
    int32_t hex = a.position;
    if (!Valid(hex)) return H3_REFUSED;
    b.nextActionGridIndex = hex;
    if (placement) moveLeft = pathIndex + 1;  // the whole path: the stack is only placed
    if (placement || b.waitPhase) considerWaiting = false;
    if (difficulty < kHardDifficulty && !b.notAi[size_t(a.side)]) considerWaiting = false;
    const bool wide = (a.info.flags & kDoubleWide) != 0;
    auto danger = [&](int32_t h) -> std::optional<int32_t> {
        if (!Valid(h)) return H3_REFUSED;
        return (*attacks)[size_t(h)];
    };
    int32_t bestDanger = 0, startDanger = 0;
    if (!attacks) {
        considerWaiting = false;
    } else {
        std::optional<int32_t> d0 = danger(hex);
        if (!d0) return H3_REFUSED;
        bestDanger = *d0;
        if (wide) {
            const std::optional<int32_t> d1 = danger(hex + OffsetToFront(a));
            if (!d1) return H3_REFUSED;
            bestDanger = std::min(bestDanger, *d1);
        }
        startDanger = bestDanger;
    }
    bool committed = false;
    const int32_t limit = (pathIndex / moveLeft) * moveLeft;
    for (int32_t step = pathIndex + 1; pathIndex >= 0; --pathIndex, --step, --moveLeft) {
        if (moveLeft <= 0) break;
        const int32_t pathHex = s.path[size_t(pathIndex)];
        if (!Valid(pathHex)) return H3_REFUSED;
        const int32_t dir = int32_t((s.cells[size_t(pathHex)].flags >> 12) & 0xf);
        const std::optional<int32_t> next = RelativeHex(a, b, hex, dir);
        if (!next) return H3_REFUSED;
        hex = *next;
        if (!Valid(hex)) break;
        const CombatPathCell& cell = s.cells[size_t(hex)];
        if ((cell.flags >> kCellFlightStepsShift) != 0) continue;
        const int32_t second = wide ? hex + OffsetToFront(a) : hex;
        bool take = !(((step <= limit && committed) || considerWaiting) && attacks);
        if (!take) {
            const std::optional<int32_t> dh = danger(hex), ds = danger(second);
            if (!dh || !ds) return H3_REFUSED;
            take = *dh >= bestDanger && *ds >= bestDanger;
        }
        if (take && placement && OutsidePlacement(b, a.side, hex)) take = false;
        if (take) {
            b.nextActionGridIndex = hex;
            committed = true;
            if (attacks) {
                const std::optional<int32_t> dh = danger(hex), ds = danger(second);
                if (!dh || !ds) return H3_REFUSED;
                bestDanger = *dh;
                if (wide) bestDanger = std::min(bestDanger, *ds);
            }
        }
        if (!Valid(second)) return H3_REFUSED;
        if (!(a.info.flags & kFlyingArmy) && (s.moat[size_t(hex)] || s.moat[size_t(second)])) moveLeft = 0;
    }
    if (considerWaiting && b.nextActionGridIndex != hex && bestDanger >= startDanger) b.nextAction = kActionWait;
    if (b.nextActionGridIndex == a.position) b.nextAction = considerWaiting ? kActionWait : kActionDefend;
    return true;
}

namespace {

// combatManager::leftOfMoat GOG 0x467490 (hex): left of the row's moat hex (g_moatHexes).
bool LeftOfMoat(int32_t hex, const CombatContext& c) { return hex < c.constants->moatA[hex / kHexColumns]; }

}  // namespace

std::optional<bool> ValidTeleport(const Battle& b, StackRef self, int32_t hex, const CombatContext& c) {
    const int32_t old = b.At(self).position;
    if (hex == old) return false;
    const std::optional<bool> fits = CanFit(b, self, hex);
    if (!fits) return H3_REFUSED;
    if (!*fits) return false;
    int32_t mastery = 0;
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return H3_REFUSED;
    if (const game::HeroState* hero = b.field.heroes[size_t(side)]) {
        const std::optional<int32_t> m = adv::SpellExpertise(*hero, 0x3f, b.field.specialTerrain, *c.tables);
        if (!m) return H3_REFUSED;
        mastery = *m;
    }
    if (old < 0 || old >= kHexCount || hex < 0 || hex >= kHexCount) return H3_REFUSED;
    const bool sight = InLineOfSight(old, hex, b.field, *c.constants);
    const bool crossesMoat = b.field.hasMoat && LeftOfMoat(old, c) != LeftOfMoat(hex, c);
    if (mastery < Raw(SecondarySkillLevel::Advanced) && crossesMoat) return false;
    if (mastery < Raw(SecondarySkillLevel::Expert) && !sight) return false;
    return true;
}

std::optional<bool> MarkTeleport(Battle& b, CombatSearch& s, StackRef self, int32_t group, const CombatContext& c) {
    for (int32_t hex = 0; hex < kHexCount; ++hex) {
        CombatPathCell& cell = s.cells[size_t(hex)];
        cell.pos = (cell.pos & ~kCellHexMask) | uint32_t(hex);
        bool valid = false;
        if (hex % kHexColumns != 0 && hex % kHexColumns != kHexColumns - 1) {
            const std::optional<bool> fits = CanFit(b, self, hex);
            if (!fits) return H3_REFUSED;
            if (*fits) {
                const std::optional<bool> teleport = ValidTeleport(b, self, hex, c);
                if (!teleport) return H3_REFUSED;
                valid = *teleport;
            }
        }
        if (valid) {
            b.availableLeft[size_t(hex)] = 1;
            cell.flags = (cell.flags & kCellFlagsKeep) | kCombatCellReached;
            cell.cost = 1;
        } else {
            b.availableLeft[size_t(hex)] = 0;
            cell.flags &= ~kCombatCellReached;
        }
    }
    const int32_t otherGroup = 1 - group;
    if (otherGroup < 0 || otherGroup > 1 || b.stackCount[size_t(otherGroup)] > kStacksPerSide) return H3_REFUSED;
    auto markEnemy = [&](int32_t hex) {
        if (b.availableLeft[size_t(hex)] && s.cells[size_t(hex)].cost <= 1) return;
        b.availableLeft[size_t(hex)] = 1;
        s.cells[size_t(hex)].cost = 1;
    };
    for (int32_t enemyGroup = 0; enemyGroup < kSides; ++enemyGroup) {
        if (enemyGroup == group) continue;
        for (int32_t i = 0; i < b.stackCount[size_t(otherGroup)]; ++i) {
            const StackRef er{int8_t(enemyGroup), int8_t(i)};
            const BattleStack& enemy = b.At(er);
            if (er == self || (enemy.info.flags & kStackGone) || enemy.type == Raw(CreatureId::ArrowTower)) continue;
            int32_t direction = (enemy.info.flags & kDoubleWide) ? kWideDirections : kHexDirections;
            while (direction-- > 0) {
                const std::optional<int32_t> adjacent = AdjacentHex(enemy, b, enemy.position, direction);
                if (!adjacent) return H3_REFUSED;
                if (*adjacent >= 0 && *adjacent < kHexCount && (s.cells[size_t(*adjacent)].flags & kCombatCellReached))
                    break;
            }
            if (direction < 0) continue;
            if (enemy.position < 0 || enemy.position >= kHexCount) return H3_REFUSED;
            markEnemy(enemy.position);
            if (enemy.info.flags & kDoubleWide) markEnemy(enemy.position);  // the same hex again, as the original
        }
    }
    return true;
}

std::optional<bool> ChooseMeleeTarget(Battle& b, CombatSearch& s, StackRef us, bool teleport, int32_t& actionValue,
                                      const AiParams& p, int32_t difficulty, const PathConstants& k,
                                      const CombatContext& c, Random& rng) {
    const int32_t ourGroup = p.ourGroup, enemyGroup = p.enemyGroup;
    const bool human = b.notAi[size_t(ourGroup)] != 0;
    std::array<int32_t, kHexCount> attacks{};
    if (!MarkFirewalls(b, us, attacks, p, c)) return H3_REFUSED;
    if (c.mapKind >= 2 && !MarkMoat(b, us, attacks, p, k, c)) return H3_REFUSED;
    uint32_t marked = 0;
    if ((difficulty > 0 || human) && !MarkEnemyAttacks(b, s, us, attacks, marked, p, difficulty, k, c))
        return H3_REFUSED;
    if ((difficulty >= kHardDifficulty || human) && !MarkFriendlyArmies(b, us, attacks, marked, p, c))
        return H3_REFUSED;
    const BattleStack& cur = b.At(us);
    const int32_t budget = Incapacitated(cur) ? 0 : kNoReachLimit;
    if (teleport) {
        if (!MarkTeleport(b, s, us, ourGroup, c)) return H3_REFUSED;
    } else if (!SeedCombatPosition(b, s, us, ourGroup, budget, b.tacticsPhase != 0, -1, k, c)) {
        return H3_REFUSED;
    }
    const std::optional<bool> staying = ShouldStayInCastle(b, p, c);
    if (!staying) return H3_REFUSED;
    const bool cannotAttack = Incapacitated(cur) || (cur.info.flags & kStackGone) ||
                              cur.type == Raw(CreatureId::FirstAidTent) ||
                              cur.type == Raw(CreatureId::AmmoCart);
    StackRef bestTarget;
    int32_t bestValue = 0, bestTime = 0, bestHexValue = 0, bestHex = -1;
    bool bestBlocking = false;
    if (b.stackCount[size_t(enemyGroup)] > kStacksPerSide) return H3_REFUSED;
    for (int32_t i = 0; i < b.stackCount[size_t(enemyGroup)]; ++i) {
        const StackRef er{int8_t(enemyGroup), int8_t(i)};
        const BattleStack& enemy = b.At(er);
        if ((enemy.info.flags & kStackGone) || enemy.type == Raw(CreatureId::ArrowTower)) continue;
        if (p.simulated && StackHitPoints(enemy, true) == 0) continue;
        if (!Valid(enemy.position)) return H3_REFUSED;
        if (StackSpeed(cur) == 0 || cur.spellDuration[kBind]) {
            if (s.cells[size_t(enemy.position)].cost > 0) continue;
        }
        if (*staying && !InCastle(enemy.position, c) &&
            (!(enemy.info.flags & kDoubleWide) || !InCastle(SecondHex(enemy), c)))
            continue;
        int32_t change = 0;
        bool blocking = false;
        if (b.availableLeft[size_t(enemy.position)] && (difficulty >= kHardDifficulty || human) && !cannotAttack &&
            !(enemy.info.flags & kMultiHeaded)) {
            if (int32_t(s.cells[size_t(enemy.position)].cost) <= StackSpeed(cur)) {
                const std::optional<int32_t> ch = AttackChange(b, us, er, p, c);
                if (!ch) return H3_REFUSED;
                change = *ch;
            }
        }
        std::optional<AttackHexChooser> chooser = MakeAttackHexChooser(b, us, er, attacks, s, p, c);
        if (!chooser) return H3_REFUSED;
        const std::optional<bool> found = FindAttackHex(b, *chooser, difficulty, c);
        if (!found) return H3_REFUSED;
        if (!*found) continue;
        if (!cannotAttack) {
            int32_t distance = 0;
            if (chooser->bestTime == 1) distance = s.cells[size_t(chooser->bestHex)].cost;
            const std::optional<int32_t> effect = SimpleAttackEffect(b, p, us, er, false, distance, difficulty, c);
            if (!effect) return H3_REFUSED;
            change += *effect;
        }
        const int32_t hexValue = chooser->bestValue;
        if (hexValue <= 0 || (cur.info.flags & kSummoned) || (difficulty == 0 && !human)) {
            change += hexValue;
        } else if (cur.type == Raw(CreatureId::Harpy) || cur.type == Raw(CreatureId::HarpyHag)) {  // harpies
            if (change < hexValue) {
                blocking = true;
                change = hexValue;
            }
        } else {
            bool takeHex = false;
            if (change < 0) {
                const std::optional<bool> ra = HasRangedAdvantage(b, p, c);
                if (!ra) return H3_REFUSED;
                takeHex = *ra;
            }
            if (takeHex) {
                change = hexValue;
                blocking = true;
            } else {
                change += hexValue;
            }
        }
        if (change < 0 && (difficulty > 0 || human) && hexValue < attacks[size_t(chooser->bestHex)]) continue;
        const int32_t randomFactor = rng.Range(75, 100);
        const int32_t score = randomFactor * change / 100;
        if (!bestTarget.Null()) {
            const BattleStack& held = b.At(bestTarget);
            if (Incapacitated(enemy) && !Incapacitated(held)) continue;
            if (!(Incapacitated(held) && !Incapacitated(enemy))) {
                if (bestTime < chooser->bestTime) continue;
                if (bestTime == chooser->bestTime) {
                    if (bestValue > score) continue;
                    if (bestValue == score) {
                        if (held.healthLost > enemy.healthLost) continue;
                        if (held.healthLost == enemy.healthLost &&
                            s.cells[size_t(bestHex)].cost < s.cells[size_t(chooser->bestHex)].cost)
                            continue;
                    }
                }
            }
        }
        bestTarget = er;
        bestBlocking = blocking;
        bestHex = chooser->bestHex;
        bestTime = chooser->bestTime;
        bestHexValue = hexValue * randomFactor / (bestTime * kPercentMax);
        bestValue = score / bestTime;
    }
    actionValue = std::max(bestValue, bestHexValue);
    if (teleport) {
        if (!bestTarget.Null() && actionValue >= 0) {
            b.nextAction = kActionWalkAttack;
            b.nextActionExtra = bestHex;
            b.nextActionGridIndex = b.At(bestTarget).position;
            return true;
        }
        b.nextAction = kActionDefend;
        return true;
    }
    if (!p.simulated) {
        const std::optional<bool> cast = ChooseSpellAction(b, s, us, actionValue, p, difficulty, k, c, rng);
        if (!cast) return H3_REFUSED;
        if (*cast) return true;
    }
    if (bestBlocking) {
        actionValue = bestHexValue;
        if (bestHex == cur.position) return false;
        const std::optional<bool> moved =
            MoveToward(b, s, us, bestHex, &attacks, !p.simulated && bestTime > 1, difficulty, k);
        if (!moved) return H3_REFUSED;
        return true;
    }
    if (bestTarget.Null() && b.field.siege > 0 && b.currentActiveSide == 0) {
        // The attacker walks along its row toward the wall: the last reachable cell before it out of the moat.
        if (!Valid(cur.position)) return H3_REFUSED;
        int32_t hex = c.constants->wallColumns[cur.position / kHexColumns];
        for (; hex > cur.position; --hex) {
            if (!(s.cells[size_t(hex)].flags & kCombatCellReached)) continue;
            if (!InMoat(hex, b.field, *c.constants)) {
                if (!(cur.info.flags & kDoubleWide)) break;
                if (!InMoat(hex + OffsetToFront(cur), b.field, *c.constants)) break;
            }
        }
        if (hex > cur.position) {
            if (!MoveToward(b, s, us, hex, &attacks, false, difficulty, k)) return H3_REFUSED;
            return true;
        }
        b.nextAction = kActionDefend;
        return true;
    }
    if (bestTarget.Null() || (bestValue < 0 && bestValue < bestHexValue && !(cur.info.flags & kSummoned) &&
                              (difficulty > 0 || human))) {
        bool rangedAdvantage = true;
        if (!bestTarget.Null()) {
            const std::optional<bool> ra = HasRangedAdvantage(b, p, c);
            if (!ra) return H3_REFUSED;
            rangedAdvantage = *ra;
        }
        if (rangedAdvantage) {
            actionValue = 0;
            if (!p.simulated) {
                const std::optional<int32_t> area = AreaEffectThreat(b, enemyGroup, us, marked, p, c);
                if (!area) return H3_REFUSED;
                if (*area == 0) {
                    const std::optional<bool> shielded = AttemptShooterDefense(b, s, us, p, difficulty, k, c);
                    if (!shielded) return H3_REFUSED;
                    if (*shielded) return true;
                }
            }
            if (bestTarget.Null()) {
                if (!p.simulated) {
                    const std::optional<bool> ran = ChooseToRun(b, s, us, attacks, difficulty, k);
                    if (!ran) return H3_REFUSED;
                    if (*ran) return true;
                }
                return false;
            }
        }
    }
    actionValue = bestValue;
    if (bestTime <= 1 && !b.tacticsPhase) {
        b.nextActionExtra = bestHex;
        b.nextAction = kActionWalkAttack;
        b.nextActionGridIndex = b.At(bestTarget).position;
        return true;
    }
    if (bestHex == cur.position) return false;
    const std::optional<bool> moved =
        MoveToward(b, s, us, bestHex, &attacks, !p.simulated && bestTime > 1, difficulty, k);
    if (!moved) return H3_REFUSED;
    return true;
}

std::optional<bool> ChooseDefenseHex(const Battle& b, StackRef us, StackRef client, int32_t& bestHex,
                                     int32_t& openHexes, const CombatSearch& s) {
    const BattleStack& cur = b.At(us);
    const BattleStack& cl = b.At(client);
    openHexes = 0;
    bestHex = -1;
    int32_t bestTravelTime = 0, bestCovered = 0;
    for (int32_t dir = 0; dir < kWideDirections; ++dir) {
        if (dir >= kHexDirections && !(cl.info.flags & kDoubleWide)) continue;
        const std::optional<int32_t> hexo = AdjacentHex(cl, b, cl.position, dir);
        if (!hexo) return H3_REFUSED;
        const int32_t hex = *hexo;
        if (!Valid(hex)) continue;
        const StackRef occupant = CellStack(b, hex);
        if (occupant.Bad()) return H3_REFUSED;
        if (!occupant.Null() && occupant != us) continue;
        ++openHexes;
        if (!(s.cells[size_t(hex)].flags & kCombatCellReached)) continue;
        const std::optional<int32_t> travel = b.tacticsPhase ? std::optional<int32_t>(1) : TravelTime(s, cur, hex);
        if (!travel) return H3_REFUSED;
        int32_t covered = 1;
        if (cur.info.flags & kDoubleWide) {
            const int32_t other = hex + OffsetToFront(cur);
            if (StackIsAdjacent(b, cl, other)) covered = 2;  // the client's hexes against ours
        }
        if (bestHex >= 0) {
            if (*travel > bestTravelTime) continue;
            if (*travel == bestTravelTime) {
                if (covered < bestCovered) continue;
                if (covered == bestCovered) {
                    if (cl.orientation == 1) {
                        if (b.squareX[size_t(hex)] < b.squareX[size_t(bestHex)]) continue;
                    } else if (b.squareX[size_t(hex)] > b.squareX[size_t(bestHex)]) {
                        continue;
                    }
                }
            }
        }
        bestHex = hex;
        bestTravelTime = *travel;
        bestCovered = covered;
    }
    return bestHex >= 0;
}

std::optional<bool> AttemptShooterDefense(Battle& b, CombatSearch& s, StackRef us, const AiParams& p,
                                          int32_t difficulty, const PathConstants& k, const CombatContext& c) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1 || b.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
    int32_t hex = -1, bestHex = -1, openHexes = 0, bestTime = 0, bestValue = 0;
    StackRef bestClient;
    const BattleStack& cur = b.At(us);
    for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
        const StackRef cr{int8_t(side), int8_t(i)};
        const BattleStack& client = b.At(cr);
        if (client.info.flags & kStackGone) continue;
        if (client.type == Raw(CreatureId::ArrowTower) || client.type == Raw(CreatureId::Catapult)) continue;
        const std::optional<bool> shoots = CanShoot(b, cr, StackRef{}, c);
        if (!shoots) return H3_REFUSED;
        if (!*shoots) continue;
        if (client.info.flags & kNoMeleePenalty) continue;
        const std::optional<bool> found = ChooseDefenseHex(b, us, cr, hex, openHexes, s);
        if (!found) return H3_REFUSED;
        if (!*found) continue;
        const std::optional<int32_t> time = b.tacticsPhase ? std::optional<int32_t>(1) : TravelTime(s, cur, hex);
        std::optional<int32_t> value = StackCombatValue(b, cr, p.lowestAttack, p.lowestDefense, c);
        if (!time || !value) return H3_REFUSED;
        if (openHexes > 1) *value /= openHexes;
        if (!bestClient.Null()) {
            if (*time > bestTime) continue;
            if (*time == bestTime && bestValue > *value) continue;
        }
        bestValue = *value;
        bestClient = cr;
        bestTime = *time;
        bestHex = hex;
    }
    if (bestClient.Null()) return false;
    if (hex == cur.position) {
        b.nextAction = kActionDefend;
        return true;
    }
    if (!MoveToward(b, s, us, bestHex, nullptr, false, difficulty, k)) return H3_REFUSED;
    return true;
}

std::optional<bool> ChooseToRun(Battle& b, CombatSearch& s, StackRef us, const std::array<int32_t, kHexCount>& attacks,
                                int32_t difficulty, const PathConstants& k) {
    const BattleStack& cur = b.At(us);
    if (difficulty < kHardDifficulty && !b.notAi[size_t(cur.side)]) return false;
    if (!Valid(cur.position)) return H3_REFUSED;
    int32_t worst = attacks[size_t(cur.position)];
    if (cur.info.flags & kDoubleWide) {
        if (!Valid(SecondHex(cur))) return H3_REFUSED;
        worst = std::min(worst, attacks[size_t(SecondHex(cur))]);
    }
    if (worst >= 0 || Incapacitated(cur) || cur.spellDuration[kBind]) return false;
    int32_t bestDistance = 0, bestHex = -1;
    for (int32_t hex = 0; hex < kHexCount; ++hex) {
        const CombatPathCell& cell = s.cells[size_t(hex)];
        if (!(cell.flags & kCombatCellReached) || (cell.flags >> kCellFlightStepsShift) > 0) continue;
        const int32_t distance = cell.cost;
        if (distance > StackSpeed(cur)) continue;
        int32_t danger = attacks[size_t(hex)];
        if (cur.info.flags & kDoubleWide) {
            const int32_t second = hex + OffsetToFront(cur);
            if (!Valid(second)) return H3_REFUSED;
            danger = std::min(danger, attacks[size_t(second)]);
        }
        if (danger < worst) continue;
        if (danger == worst && bestDistance < distance) continue;
        worst = danger;
        bestDistance = distance;
        bestHex = hex;
    }
    if (bestHex < 0 || bestHex == cur.position) return false;
    return MoveToward(b, s, us, bestHex, &attacks, false, difficulty, k);
}

std::optional<int32_t> ChooseMeleeAction(Battle& b, CombatSearch& s, StackRef us, bool teleport, bool simulated,
                                         int32_t side, int32_t difficulty, const PathConstants& k,
                                         const CombatContext& c, Random& rng) {
    std::optional<AiParams> p = MakeAiParams(b, side, difficulty, c);
    if (!p) return H3_REFUSED;
    p->simulated = uint8_t(simulated);
    if (!FindMoveOrder(b)) return H3_REFUSED;
    if (!FindAiTargets(b, s, side, us, true, *p, difficulty, k, c)) return H3_REFUSED;
    int32_t actionValue = 0;
    const std::optional<bool> chosen = ChooseMeleeTarget(b, s, us, teleport, actionValue, *p, difficulty, k, c, rng);
    if (!chosen) return H3_REFUSED;
    if (*chosen) return actionValue;
    if (!simulated) {
        const std::optional<bool> cast = ChooseSpellAction(b, s, us, actionValue, *p, difficulty, k, c, rng);
        if (!cast) return H3_REFUSED;
        if (*cast) return actionValue;
    }
    if (!b.waitPhase && (difficulty >= kHardDifficulty || b.notAi[size_t(side)])) {
        b.nextAction = kActionWait;
        return 0;
    }
    b.nextAction = kActionDefend;
    return 0;
}

std::optional<int32_t> AreaAttackValue(Battle& b, StackRef us, int32_t hex, int32_t side, const AiParams& p,
                                       int32_t difficulty, const CombatContext& c) {
    const std::optional<std::vector<StackRef>> targets = MarkAreaTargets(b, hex, 1, true);
    if (!targets) return H3_REFUSED;
    const BattleStack& cur = b.At(us);
    int32_t total = 0;
    for (size_t i = targets->size(); i-- != 0;) {
        const StackRef t = (*targets)[i];
        const BattleStack& target = b.At(t);
        if ((cur.info.flags & kUndead) && (target.info.flags & kUndead) && target.position != hex &&
            SecondHex(target) != hex)
            continue;
        if (target.side == side) {
            const std::optional<int32_t> e = SimpleAttackEffect(b, p, us, t, true, 0, difficulty, c);
            if (!e) return H3_REFUSED;
            total -= *e;
        } else {
            const std::optional<int32_t> v = RangedAttackValue(b, p, us, t, difficulty, c);
            if (!v) return H3_REFUSED;
            total += *v;
        }
    }
    return total;
}

std::optional<int32_t> ChooseShooterTarget(Battle& b, StackRef us, const AiParams& p, int32_t& bestValue,
                                           int32_t difficulty, const CombatContext& c) {
    int32_t bestTarget = -1;
    const int32_t ourGroup = p.ourGroup, enemyGroup = p.enemyGroup;
    const BattleStack& cur = b.At(us);
    const bool area = cur.type == 45 || cur.type == 0x40 || cur.type == 65;  // magogs, liches, power liches
    StackRef bestArmy;
    if (b.stackCount[size_t(enemyGroup)] > kStacksPerSide) return H3_REFUSED;
    for (int32_t i = 0; i < b.stackCount[size_t(enemyGroup)]; ++i) {
        const StackRef tr{int8_t(enemyGroup), int8_t(i)};
        const BattleStack& target = b.At(tr);
        if ((target.info.flags & kStackGone) || target.type == Raw(CreatureId::ArrowTower)) continue;
        if (p.simulated && StackHitPoints(target, true) == 0) continue;
        int32_t hex = target.position;
        int32_t value;
        if (area) {
            const std::optional<int32_t> v = AreaAttackValue(b, us, hex, ourGroup, p, difficulty, c);
            if (!v) return H3_REFUSED;
            value = *v;
            if (target.info.flags & kDoubleWide) {
                const std::optional<int32_t> v2 = AreaAttackValue(b, us, SecondHex(target), ourGroup, p, difficulty, c);
                if (!v2) return H3_REFUSED;
                if (*v2 > value) {
                    hex = SecondHex(target);
                    value = *v2;
                }
            }
            if (value < 0) continue;
        } else {
            const std::optional<int32_t> v = RangedAttackValue(b, p, us, tr, difficulty, c);
            if (!v) return H3_REFUSED;
            value = *v;
        }
        if (!bestArmy.Null()) {
            const bool held = Incapacitated(b.At(bestArmy)), now = Incapacitated(target);
            if (now && !held) continue;
            if ((now || !held) && value < bestValue) continue;
        }
        bestArmy = tr;
        bestValue = value;
        bestTarget = hex;
    }
    return bestTarget;
}

std::optional<bool> ChooseCyclopsAction(Battle& b, CombatSearch& s, int32_t bestValue, int32_t side, AiParams& p,
                                        int32_t difficulty, const PathConstants& k, const CombatContext& c,
                                        Random& rng) {
    static const int32_t kWalls[4] = {1, 2, 4, 5};
    if (side == 1) return false;
    if (b.field.siege == 0) return false;
    auto strength = [&](int32_t t) { return b.wallLevel[size_t(kWallTargets[size_t(t)].wall)]; };
    int32_t count = 0;
    for (int32_t w : kWalls)
        if (strength(w) > 0) ++count;
    if (!count) return false;
    if (!FindAiTargets(b, s, side, StackRef{}, false, p, difficulty, k, c)) return H3_REFUSED;
    count = 0;
    for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
        const StackRef r{int8_t(side), int8_t(i)};
        if (!b.At(r).aiTarget) {
            const std::optional<int32_t> v = StackCombatValue(b, r, p.lowestAttack, p.lowestDefense, c);
            if (!v) return H3_REFUSED;
            count += *v;
        }
    }
    if (double(count) / double(p.friendlyValue) <= double(bestValue) * 3.0 / double(p.enemyValue)) return false;
    int32_t weakest = 100;
    count = 0;
    for (int32_t w : kWalls) {
        const int32_t st = strength(w);
        if (st <= 0 || st > weakest) continue;
        if (st < weakest) count = 0;
        ++count;
        weakest = st;
    }
    int32_t choice = rng.Range(1, count);
    int32_t target = 0;
    for (; target < 4; ++target)
        if (strength(kWalls[target]) == weakest && --choice == 0) break;
    // Every wall above 100 hit points (an edited WALLS.TXT): weakest stays 100, sRandom(1, 0) is drawn and the loop
    // ends at 4; walls[4] reads the .rdata word after the table, the first of g_castleWallGateTargets (GOG 0x63abe0:
    // 6), as the wall target (OU-3).
    constexpr int32_t kWordAfterWalls = 6;
    b.nextAction = kActionCatapult;
    const int32_t wall = size_t(target) == std::size(kWalls) ? kWordAfterWalls : kWalls[target];
    b.nextActionGridIndex = kWallTargets[size_t(wall)].targetHex;
    b.nextActionExtra = -1;
    return true;
}

std::optional<bool> ChooseShooterAction(Battle& b, CombatSearch& s, StackRef us, bool simulated, int32_t side,
                                        int32_t difficulty, const PathConstants& k, const CombatContext& c,
                                        Random& rng) {
    int32_t bestValue = 0;
    std::optional<AiParams> p = MakeAiParams(b, side, difficulty, c);
    if (!p) return H3_REFUSED;
    p->simulated = uint8_t(simulated);
    if (!FindAiTargets(b, s, 1 - side, StackRef{}, false, *p, difficulty, k, c)) return H3_REFUSED;
    std::optional<int32_t> action = ChooseShooterTarget(b, us, *p, bestValue, difficulty, c);
    if (!action) return H3_REFUSED;
    if (!simulated && (b.At(us).info.flags & kCatapultFlag)) {  // cyclopes
        const std::optional<bool> wall = ChooseCyclopsAction(b, s, bestValue, side, *p, difficulty, k, c, rng);
        if (!wall) return H3_REFUSED;
        if (*wall) return true;
    }
    if (*action < 0) {
        b.nextAction = kActionDefend;
        return true;
    }
    if (p->killsOnly && !bestValue) {
        p->killsOnly = 0;
        action = ChooseShooterTarget(b, us, *p, bestValue, difficulty, c);
        if (!action) return H3_REFUSED;
    }
    b.nextAction = kActionShoot;
    b.nextActionGridIndex = *action;
    return true;
}

// army::setAIExpectedDamage GOG 0x4430d0 (v): the expected damage, capped at the stack's whole hit points.
void SetAiExpectedDamage(BattleStack& s, int32_t v) { s.aiExpectedDamage = std::min(v, StackHitPoints(s, false)); }

std::optional<bool> SimulateSimpleAttack(Battle& b, StackRef us, StackRef target, int32_t distance, bool ranged,
                                         bool breath, const CombatContext& c) {
    const int32_t hits = StackHitPoints(b.At(us), true);
    if (hits <= 0) return true;
    const std::optional<int32_t> damage = AiAttackDamage(b, us, hits, target, ranged, distance, c);
    if (!damage) return H3_REFUSED;
    if (!ranged && !breath) {
        const int32_t targetHits = StackHitPoints(b.At(target), true);
        const std::optional<int32_t> burn = FireShieldDamage(*damage, b.At(us), b.At(target), targetHits, c);
        if (!burn) return H3_REFUSED;
        if (*burn > 0) SetAiExpectedDamage(b.At(us), b.At(us).aiExpectedDamage + *burn);
    }
    SetAiExpectedDamage(b.At(target), b.At(target).aiExpectedDamage + *damage);
    return true;
}

namespace {

// combatManager::simulateMeleeAttack GOG 0x4224e0 (us, hex, target, enemyHex, side).
// GOG inlines computeFireShieldDamage here: its army::getFireShieldStrength, army::getController and
// modifySpellDamage are FireShieldDamage's (through SimulateSimpleAttack).
// covers: army::getFireShieldStrength GOG 0x443130 via SimulateSimpleAttack -> FireShieldDamage -> FireShieldStrength
// covers: army::getController GOG 0x442690 via SimulateSimpleAttack -> FireShieldDamage -> Controller
// covers: combatManager::modifySpellDamage GOG 0x5a78e0 via SimulateSimpleAttack -> FireShieldDamage -> SpellDamageOnTarget
bool SimulateMeleeFrom(Battle& b, const CombatSearch& s, StackRef us, int32_t hex, StackRef target, int32_t enemyHex,
                       int32_t side, const CombatContext& c) {
    const BattleStack& cur = b.At(us);
    if (cur.info.flags & kMultiHeaded) {
        const std::optional<uint32_t> directions = MultiHeadDirections(b, cur, hex, b.At(target), enemyHex, c);
        if (!directions) return false;
        uint32_t hit = 0;
        int32_t direction = kWideDirections - 1;
        do {
            if (!(*directions & (1u << direction))) continue;
            const std::optional<int32_t> adjacent = AdjacentHex(cur, b, hex, direction);
            if (!adjacent) return false;
            if (!Valid(*adjacent)) continue;
            const StackRef victim = CellStack(b, *adjacent);
            if (victim.Bad()) return false;
            if (victim.Null()) continue;
            const uint32_t bit = Bit(b.At(victim));
            if (hit & bit) continue;
            if (b.At(victim).side == side) continue;
            hit |= bit;
            if (!SimulateSimpleAttack(b, us, victim, 0, false, false, c)) return false;
        } while (direction-- > 0);
        return true;
    }
    if (!Valid(hex)) return false;
    if (!SimulateSimpleAttack(b, us, target, s.cells[size_t(hex)].cost, false, false, c)) return false;
    if (cur.info.flags & kExtendedAttack) {
        const std::optional<int32_t> dir = DirectionToHex(b, cur, hex, b.At(target), enemyHex);
        if (!dir) return false;
        const std::optional<int32_t> next = AdjacentHex(cur, b, hex, *dir);
        if (!next) return false;
        const std::optional<int32_t> behindHex = RelativeHex(cur, b, *next, *dir);
        if (!behindHex) return false;
        if (!Valid(*behindHex)) return true;
        const StackRef behind = CellStack(b, *behindHex);
        if (behind.Bad()) return false;
        if (behind.Null() || behind == target) return true;
        if (!SimulateSimpleAttack(b, us, behind, 0, false, true, c)) return false;
    }
    return true;
}

}  // namespace

std::optional<bool> SimulateMeleeAttack(Battle& b, const CombatSearch& s, StackRef us, StackRef target, int32_t side,
                                        int32_t difficulty, const CombatContext& c) {
    const int32_t hex = b.nextActionExtra;
    if (!Valid(hex)) return true;
    const int32_t hitPoints = StackHitPoints(b.At(target), false);
    if (!SimulateMeleeFrom(b, s, us, hex, target, b.At(target).position, side, c)) return H3_REFUSED;
    const BattleStack& t = b.At(target);
    const bool retaliates = !(b.At(us).info.flags & (1u << 16)) && t.spellDuration[kSpellStoneGaze] == 0 &&
                            t.retaliations > 0;
    if (retaliates && (difficulty > 0 || b.notAi[size_t(side)]) &&
        !SimulateMeleeFrom(b, s, target, t.position, us, hex, 1 - side, c))
        return H3_REFUSED;
    if ((b.At(us).info.flags & kDoubleAttack) && b.At(target).aiExpectedDamage < hitPoints &&
        !SimulateMeleeFrom(b, s, us, hex, target, b.At(target).position, side, c))
        return H3_REFUSED;
    return true;
}

std::optional<size_t> SimulateActions(Battle& b, CombatSearch& s, const std::vector<StackRef>& order, size_t i,
                                      int32_t side, int32_t difficulty, const PathConstants& k, const CombatContext& c,
                                      Random& rng) {
    if (!MakeAiParams(b, side, difficulty, c)) return H3_REFUSED;  // type_AI_combat_parameters data(this, side)
    for (; i < order.size(); ++i) {
        const StackRef us = order[i];
        const BattleStack& cur = b.At(us);
        const bool cannotAttack = Incapacitated(cur) || (cur.info.flags & kStackGone) ||
                                  cur.type == Raw(CreatureId::FirstAidTent) ||
                                  cur.type == Raw(CreatureId::AmmoCart);
        if (cannotAttack || cur.spellDuration[kSpellBerserk] || cur.type == Raw(CreatureId::Catapult) ||
            StackHitPoints(cur, true) == 0)
            continue;
        if (ControllingSide(cur) != side) return i;
        const std::optional<bool> shooting = CanShoot(b, us, StackRef{}, c);
        if (!shooting) return H3_REFUSED;
        if (*shooting) {
            if (!ChooseShooterAction(b, s, us, true, side, difficulty, k, c, rng)) return H3_REFUSED;
            if (b.nextAction != kActionShoot) continue;
        } else {
            if (!ChooseMeleeAction(b, s, us, false, true, side, difficulty, k, c, rng)) return H3_REFUSED;
            if (b.nextAction != kActionWalkAttack) continue;
        }
        const int32_t hex = b.nextActionGridIndex;
        if (!Valid(hex)) continue;
        const StackRef target = CellStack(b, hex);
        if (target.Bad()) return H3_REFUSED;
        if (target.Null()) continue;
        if (*shooting) {
            if (!SimulateSimpleAttack(b, us, target, 0, true, false, c)) return H3_REFUSED;
        } else if (!SimulateMeleeAttack(b, s, us, target, side, difficulty, c)) {
            return H3_REFUSED;
        }
    }
    return i;
}

std::optional<bool> SimulateCombat(Battle& b, CombatSearch& s, int32_t side, bool checkingSurrender, int32_t difficulty,
                                   const PathConstants& k, const CombatContext& c, Random& rng) {
    const int32_t saved[4] = {b.nextAction, b.nextActionExtra, b.nextActionGridIndex, b.nextActionGridIndex2};
    const std::optional<std::vector<StackRef>> order = FindMoveOrder(b);
    if (!order) return H3_REFUSED;
    for (const StackRef r : *order) SetAiExpectedDamage(b.At(r), 0);
    const std::optional<size_t> stopped = SimulateActions(b, s, *order, 0, side, difficulty, k, c, rng);
    if (!stopped) return H3_REFUSED;
    if (checkingSurrender && !SimulateActions(b, s, *order, *stopped, 1 - side, difficulty, k, c, rng))
        return H3_REFUSED;
    b.nextAction = saved[0];
    b.nextActionExtra = saved[1];
    b.nextActionGridIndex = saved[2];
    b.nextActionGridIndex2 = saved[3];
    return true;
}

std::optional<bool> DoCompAi(Battle& b, CombatSearch& s, int32_t difficulty, const PathConstants& k,
                             const CombatContext& c, Random& rng) {
    b.activeStack = StackRef{};
    if (!TurnOffHighlighter(b)) return H3_REFUSED;
    const StackRef us{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
    if (us.side < 0 || us.side > 1 || us.index < 0 || us.index >= kStacksPerSide) return H3_REFUSED;
    BattleStack& cur = b.At(us);
    cur.targetSide = -1;
    cur.targetIndex = -1;
    const std::optional<bool> shoots = CanShoot(b, us, StackRef{}, c);
    if (!shoots) return H3_REFUSED;
    b.nextAction = kActionDefend;
    if (*shoots || cur.type == Raw(CreatureId::Ballista)) {
        if (b.tacticsPhase) return PlaceShooter(b, s, us, difficulty, k, c);
        return ChooseShooterAction(b, s, us, false, b.currentActiveSide, difficulty, k, c, rng);
    }
    if (!ChooseMeleeAction(b, s, us, false, false, b.currentActiveSide, difficulty, k, c, rng)) return H3_REFUSED;
    return true;
}

std::optional<bool> PlaceShooter(Battle& b, CombatSearch& s, StackRef us, int32_t difficulty, const PathConstants& k,
                                 const CombatContext& c) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return H3_REFUSED;
    const BattleStack& cur = b.At(us);
    if (!StackSpeed(cur) || (!difficulty && !b.notAi[size_t(side)])) {
        b.nextAction = kActionWait;
        return true;
    }
    int32_t bestHex = cur.position, bestOpenHexes = 100;
    if (!SeedCombatPosition(b, s, us, side, kNoReachLimit, b.tacticsPhase != 0, -1, k, c)) return H3_REFUSED;
    for (int32_t hex = 0; hex < kHexCount; ++hex) {
        if (OutsidePlacement(b, side, hex)) continue;
        if (!(s.cells[size_t(hex)].flags & kCombatCellReached)) continue;
        int32_t value = 0;
        for (int32_t dir = 0; dir < kWideDirections; ++dir) {
            if (dir >= kHexDirections && !(cur.info.flags & kDoubleWide)) continue;
            const std::optional<int32_t> adjacent = AdjacentHex(cur, b, hex, dir);
            if (!adjacent) return H3_REFUSED;
            if (*adjacent < 0 || *adjacent >= kHexCount) continue;
            const StackRef other = CellStack(b, *adjacent);
            if (other.Bad()) return H3_REFUSED;
            if (!other.Null() && !(other == us)) {
                if (b.At(other).info.flags & kShooter) value = 1000;
            } else {
                ++value;
            }
        }
        if (value > bestOpenHexes) continue;
        if (value == bestOpenHexes && hex != cur.position) continue;
        bestHex = hex;
        bestOpenHexes = value;
    }
    if (bestHex == cur.position) {
        b.nextAction = kActionWait;
        return true;
    }
    b.nextAction = kActionWalk;
    b.nextActionGridIndex = bestHex;
    return true;
}

// HD+'s combatManager::berserkAttack (HiHook 0x422440, 0x01097b60): the search goes to both halves of a double-wide
// target (the original's to its head only) and the attack to the half that costs less, equally cheap ones by
// Range(0, 1). A target next to the attacker costs 0.
static std::optional<bool> HdPlusBerserkAttack(Battle& b, CombatSearch& s, StackRef us, StackRef target,
                                               int32_t difficulty, const PathConstants& k, Random& rng) {
    mod::NoteChange("HD+: berserkAttack");
    BattleStack& cur = b.At(us);
    const BattleStack& t = b.At(target);
    auto shown = [](int32_t hex) {
        return hex >= 0 && hex < kHexCount && hex % kHexColumns != 0 && hex % kHexColumns != kHexColumns - 1;
    };
    int32_t cost = -1, stand = -1, aim = -1;
    // false: refused; the found way's cost and the cell to attack from, -1: no way
    auto reach = [&](int32_t hex, int32_t& hexCost, int32_t& hexStand) {
        hexCost = hexStand = -1;
        if (!FindCombatPath(b, s, us, -1, hex, b.tacticsPhase != 0, kNoReachLimit, -1, k)) return false;
        if (s.path.empty()) return true;
        if (s.path.size() == 1) {
            hexStand = cur.position;
            hexCost = 0;
        } else {
            hexStand = s.path[1];
            hexCost = int16_t(s.cells[size_t(hexStand)].cost);
        }
        return true;
    };
    if (t.info.flags & kDoubleWide) {
        const int32_t second = SecondHex(t);
        if (shown(second)) {
            if (!reach(second, cost, stand)) return H3_REFUSED;
            if (stand != -1) aim = second;
        }
    }
    if (shown(t.position)) {
        int32_t headCost, headStand;
        if (!reach(t.position, headCost, headStand)) return H3_REFUSED;
        if (headStand != -1 &&
            (aim == -1 || headCost < cost || (headCost == cost && rng.Range(0, 1) == 1))) {
            cost = headCost;
            stand = headStand;
            aim = t.position;
        }
    }
    if (aim == -1) {
        b.nextAction = kActionNothing;
        return true;
    }
    if (stand != cur.position && cost > StackSpeed(cur)) {
        cur.targetSide = -1;
        cur.targetIndex = -1;
        if (!MoveToward(b, s, us, stand, nullptr, false, difficulty, k)) return H3_REFUSED;
        return true;
    }
    b.nextAction = kActionWalkAttack;
    b.nextActionExtra = stand;
    b.nextActionGridIndex = aim;
    if (t.side == cur.side) {
        if (t.side < 0 || t.side > 1) return H3_REFUSED;
        b.heroReaction[size_t(t.side)] = 1;
    }
    return true;
}

std::optional<bool> BerserkAttack(Battle& b, CombatSearch& s, StackRef us, StackRef target, int32_t difficulty,
                                  const PathConstants& k, Random& rng) {
    BattleStack& cur = b.At(us);
    const BattleStack& t = b.At(target);
    cur.targetSide = t.side;
    cur.targetIndex = t.sideIndex;
    if (mod::HdPlusInPlaceOf(&mod::Options::SodSp::berserkAi)) return HdPlusBerserkAttack(b, s, us, target, difficulty, k, rng);
    int32_t hex = t.position;
    if ((hex % kHexColumns == 0 || hex % kHexColumns == kHexColumns - 1) && (t.info.flags & kDoubleWide))
        hex = SecondHex(t);
    if (!FindCombatPath(b, s, us, -1, hex, b.tacticsPhase != 0, kNoReachLimit, -1, k)) return H3_REFUSED;
    auto doh = [&]() {
        if (t.side == cur.side) {
            if (t.side < 0 || t.side > 1) return false;
            b.heroReaction[size_t(t.side)] = 1;
        }
        return true;
    };
    if (s.path.empty()) {
        b.nextAction = kActionNothing;
        return true;
    }
    if (s.path.size() == 1) {
        b.nextAction = kActionWalkAttack;
        b.nextActionExtra = cur.position;
        b.nextActionGridIndex = t.position;
        if (!doh()) return H3_REFUSED;
        return true;
    }
    const int32_t step = s.path[1];
    if (!Valid(t.position)) return H3_REFUSED;
    if (int32_t(s.cells[size_t(t.position)].cost) > StackSpeed(cur)) {
        cur.targetSide = -1;
        cur.targetIndex = -1;
        if (!MoveToward(b, s, us, step, nullptr, false, difficulty, k)) return H3_REFUSED;
        return true;
    }
    b.nextAction = kActionWalkAttack;
    b.nextActionExtra = step;
    b.nextActionGridIndex = t.position;
    if (!doh()) return H3_REFUSED;
    return true;
}

std::optional<int32_t> AiAttackDamage(const Battle& b, StackRef us, int32_t ourHits, StackRef enemy, bool ranged,
                                      int32_t distance, const CombatContext& c) {
    const BattleStack& s = b.At(us);
    // A zero health divides by zero in the original (and INT_MIN / -1 overflows): not reproduced. The sum wraps.
    const int32_t sum = int32_t(uint32_t(s.info.hitPoints) + uint32_t(ourHits) - 1u);
    if (s.info.hitPoints == 0 || (s.info.hitPoints == -1 && sum == std::numeric_limits<int32_t>::min()))
        return H3_REFUSED;
    const int32_t troops = sum / s.info.hitPoints;
    return AverageDamageAgainst(s, b.At(enemy), ranged, troops, true, distance, c);
}

std::optional<int32_t> MultiHeadBonus(const Battle& b, int32_t side, StackRef us, int32_t ourHex, int32_t troops,
                                      StackRef enemy, int32_t enemyHex, const AiParams& p, const CombatContext& c) {
    const BattleStack& s = b.At(us);
    uint32_t already = Bit(b.At(enemy));
    const std::optional<uint32_t> valid = MultiHeadDirections(b, s, ourHex, b.At(enemy), enemyHex, c);
    if (!valid) return H3_REFUSED;
    int32_t value = 0;
    for (int32_t i = 0; i < kWideDirections; ++i) {
        if (!(*valid & (1u << i))) continue;
        const std::optional<int32_t> hex = AdjacentHex(s, b, ourHex, i);
        if (!hex) return H3_REFUSED;
        if (!Valid(*hex)) continue;
        const StackRef t = CellStack(b, *hex);
        if (t.Bad()) return H3_REFUSED;
        if (t.Null()) continue;
        if (b.At(t).side == side) continue;
        if (already & Bit(b.At(t))) continue;
        const std::optional<int32_t> loss = LossOf(b, us, t, troops, false, p, c);
        if (!loss) return H3_REFUSED;
        value += *loss;
        already |= Bit(b.At(t));
    }
    return value;
}

std::optional<int32_t> BreathBonus(const Battle& b, int32_t side, StackRef us, int32_t ourHex, int32_t troops,
                                   StackRef enemy, int32_t enemyHex, const AiParams& p, const CombatContext& c) {
    const BattleStack& s = b.At(us);
    const std::optional<int32_t> dir = DirectionToHex(b, s, ourHex, b.At(enemy), enemyHex);
    if (!dir) return H3_REFUSED;
    const std::optional<int32_t> breathHex = AdjacentHex(s, b, ourHex, *dir);
    if (!breathHex) return H3_REFUSED;
    const std::optional<int32_t> hex = RelativeHex(s, b, *breathHex, *dir);
    if (!hex) return H3_REFUSED;
    if (!Valid(*hex)) return 0;
    const StackRef t = CellStack(b, *hex);
    if (t.Bad()) return H3_REFUSED;
    if (t.Null() || t == enemy) return 0;
    const std::optional<int32_t> loss = LossOf(b, us, t, troops, p.killsOnly != 0, p, c);
    if (!loss) return H3_REFUSED;
    return b.At(t).side == side ? -*loss : *loss;
}

std::optional<AttackHexChooser> MakeAttackHexChooser(const Battle& b, StackRef attacker, StackRef defender,
                                                     const std::array<int32_t, kHexCount>& enemyAttacks,
                                                     const CombatSearch& search, const AiParams& p,
                                                     const CombatContext& c) {
    AttackHexChooser h;
    h.params = &p;
    h.attacker = attacker;
    h.speed = StackSpeed(b.At(attacker));
    h.defender = defender;
    h.enemyAttacks = &enemyAttacks;
    h.search = &search;
    const BattleStack& a = b.At(attacker);
    const BattleStack& d = b.At(defender);
    int32_t enemyHits = StackHitPoints(d, p.simulated != 0);
    const int32_t ourHits = StackHitPoints(a, p.simulated != 0);
    const std::optional<int32_t> damage = AiAttackDamage(b, attacker, ourHits, defender, false, 0, c);
    if (!damage || d.info.hitPoints == 0) return H3_REFUSED;
    enemyHits -= *damage;
    if (enemyHits < 0) enemyHits = 0;
    h.enemyTroopsLeft = (d.info.hitPoints + enemyHits - 1) / d.info.hitPoints;
    h.ourTroops = (a.info.hitPoints + ourHits - 1) / a.info.hitPoints;
    return h;
}

std::optional<bool> FindAttackHex(const Battle& b, AttackHexChooser& h, int32_t difficulty, const CombatContext& c) {
    h.bestValue = 0;
    h.bestHex = -1;
    const BattleStack& att = b.At(h.attacker);
    const BattleStack& def = b.At(h.defender);
    if (!CheckAdjacentHexes(b, h, def.position, 0, kHexDirections, difficulty, c)) return H3_REFUSED;
    if ((def.info.flags & kDoubleWide) && !CheckAdjacentHexes(b, h, SecondHex(def), 0, kHexDirections, difficulty, c))
        return H3_REFUSED;
    if (att.info.flags & kDoubleWide) {
        int32_t hex = def.position;
        const int32_t offset = -OffsetToFront(att);
        if ((def.info.flags & kDoubleWide) && offset == OffsetToFront(def)) hex = SecondHex(def);
        const std::optional<int32_t> second = Adjacent(b, hex, offset < 0 ? 4 : 1);
        if (!second) return H3_REFUSED;
        if (Valid(*second) &&
            !CheckAdjacentHexes(b, h, *second, offset < 0 ? 3 : 0, offset < 0 ? kHexDirections : 3, difficulty, c))
            return H3_REFUSED;
    }
    return Valid(h.bestHex);
}

}  // namespace h3::combat
