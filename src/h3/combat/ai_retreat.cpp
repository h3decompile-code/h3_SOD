#include "h3/combat/ai_retreat.h"

#include <cstring>

#include "h3/combat/ai_melee.h"
#include "h3/combat/ai_spellcaster.h"
#include "h3/combat/ai_values.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/siege.h"

namespace h3::combat {

namespace {

constexpr uint32_t kFlying = 1u << 1, kCatapultFlag = 1u << 5, kSummonedStack = 1u << 22, kDoneFlag = 1u << 26;
constexpr int kShacklesOfWar = 0x7d, kStatesmansMedal = 0x42, kDiplomatsRing = 0x43, kAmbassadorsSash = 0x44;
constexpr int kDiplomacySkill = 4;
constexpr uint64_t kTavern = 1ull << 5, kSpecialBuilding = 1ull << 17;
constexpr int kStronghold = 6;

bool Wears(const game::HeroState* h, int artifact, const CombatContext& c) {
    return h && game::WearsArtifact(*h, artifact, *c.tables);
}

bool Active(const BattleStack& s) { return s.type >= 0 && s.count > 0; }
bool ValidSlot(int32_t side, int32_t index) { return side >= 0 && side <= 1 && index >= 0 && index < kStacksPerSide; }

float FloatBits(uint32_t bits) {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

}  // namespace

std::optional<bool> FailedSiege(const Battle& b, const CombatContext& c) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return std::nullopt;
    if (b.field.siege == 0) return false;
    if (b.field.siegeKind != 3) return false;  // the drawbridge is not up
    if (side == 1) return false;
    if (b.stackCount[size_t(side)] > kStacksPerSide || b.stackCount[size_t(1 - side)] > kStacksPerSide)
        return std::nullopt;
    for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
        const StackRef r{int8_t(side), int8_t(i)};
        const BattleStack& s = b.At(r);
        if (s.info.flags & kStackGone) continue;
        if (s.info.flags & (kFlying | kCatapultFlag)) return false;
        const std::optional<bool> shoots = CanShoot(b, r, StackRef{}, c);
        if (!shoots) return std::nullopt;
        if (*shoots) return false;
    }
    for (const int32_t wall : {1, 2, 4, 5})
        if (!b.wallLevel[size_t(kWallTargets[size_t(wall)].wall)]) return false;
    for (int32_t i = 0; i < b.stackCount[size_t(1 - side)]; ++i) {
        const BattleStack& e = b.stacks[size_t(1 - side)][size_t(i)];
        if (e.info.flags & kStackGone) continue;
        if (e.type == kArrowTower) continue;
        if (!InCastle(e.position, c)) return false;
    }
    return true;
}

std::optional<double> SurrenderCostFactor(const game::HeroState& h, const CombatContext& c) {
    const int8_t skill = h.secSkill[kDiplomacySkill];
    float factor = c.constants->diplomacy[skill + 128];
    if (skill > 0) {
        if (h.id < 0 || size_t(h.id) >= c.tables->specialties->size()) return std::nullopt;
        const game::HeroSpecialty& sp = (*c.tables->specialties)[size_t(h.id)];
        if (sp.type == 0 && sp.bonusId == kDiplomacySkill)
            factor = float((double(float(h.level)) * double(0.05f) + 1.0) * double(factor));
    }
    if (Wears(&h, kStatesmansMedal, c)) factor = factor + 0.1f;
    if (Wears(&h, kDiplomatsRing, c)) factor = factor + 0.1f;
    if (Wears(&h, kAmbassadorsSash, c)) factor = factor + 0.1f;
    if (factor > 0.9f) factor = 0.9f;
    return 1.0 - double(factor);  // left on the x87 stack, not rounded to a float
}

std::optional<int32_t> SurrenderCost(const Battle& b, const CombatContext& c) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return std::nullopt;
    int32_t cost = 0;
    for (int32_t slot = 0; slot < 20; ++slot) {
        const BattleStack& s = b.stacks[size_t(side)][size_t(slot)];
        if (!Active(s) || (s.info.flags & kSummonedStack) || s.count <= s.foreverDead) continue;
        const std::optional<CreatureStats> row = CreatureStatsAt(c, s.type);  // the exe's row past the table (UI round 22)
        if (!row) return std::nullopt;
        cost += (s.count - s.foreverDead) * row->cost[6];
    }
    const game::HeroState* hero = b.field.heroes[size_t(side)];
    if (!hero) return std::nullopt;  // a null read in the original
    const std::optional<double> factor = SurrenderCostFactor(*hero, c);
    if (!factor) return std::nullopt;
    return Ftol(double(float(cost / 2)) * *factor);
}

std::optional<bool> AiCheckRetreat(Battle& b, CombatSearch& s, const RetreatWorld& w, const PathConstants& k,
                                   const CombatContext& c, Random& rng) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return std::nullopt;
    const game::HeroState* hero = b.field.heroes[size_t(side)];
    if (!hero) return false;
    if (!b.notAi[size_t(side)]) {
        if (w.difficulty == 0) return false;
        if (w.difficulty == 1 && rng.Range(1, 100) <= 50) return false;
    }
    if (Wears(b.field.heroes[0], kShacklesOfWar, c) || Wears(b.field.heroes[1], kShacklesOfWar, c)) return false;
    if (w.victoryType == 5 && w.victoryHeroId == hero->id) return false;
    int32_t count = 0;
    bool besiegedTownOnly = false;
    if (w.towns.empty()) return false;
    for (const RetreatWorld::Town& t : w.towns) {
        if (!t.exists) return std::nullopt;  // the original reads through a null town
        if (t.built & kTavern) {
            ++count;
            if (t.defending) besiegedTownOnly = true;
        }
    }
    if (count == 0) return false;
    if (count == 1 && side == 1 && besiegedTownOnly) return false;
    if (b.field.hasTown && side == 1 &&
        !(b.field.townType == kStronghold && (w.defendingBuilt & kSpecialBuilding)))
        return false;
    const std::optional<bool> failed = FailedSiege(b, c);
    if (!failed) return std::nullopt;
    if (*failed) return true;
    if (!w.artifactValue) return std::nullopt;
    int32_t combatValue = 0;
    auto add = [&](const game::HeroArtifact& a) -> bool {
        if (a.id == -1) return true;
        if (a.id < 0 || size_t(a.id) >= c.tables->artifacts->size()) return false;
        const std::optional<int32_t> value = w.artifactValue(a, w.playerId);
        if (!value) return false;
        const int32_t half = (*c.tables->artifacts)[size_t(a.id)].cost / 2;
        combatValue += *value < half ? half : *value;
        return true;
    };
    for (const game::HeroArtifact& a : hero->bodyArtifacts)
        if (!add(a)) return std::nullopt;
    for (const game::HeroArtifact& a : hero->backpack)
        if (!add(a)) return std::nullopt;
    if (combatValue < 1000 && hero->experience < 2000) return false;
    const std::optional<int32_t> surrenderCost = SurrenderCost(b, c);
    if (!surrenderCost) return std::nullopt;
    if (!SimulateCombat(b, s, side, true, w.difficulty, k, c, rng)) return std::nullopt;
    if (b.stackCount[size_t(side)] > kStacksPerSide) return std::nullopt;
    bool alive = false;
    for (int32_t i = 0; i < b.stackCount[size_t(side)] && !alive; ++i) {
        const BattleStack& st = b.stacks[size_t(side)][size_t(i)];
        if (st.info.flags & (kStackGone | kSiegeWeapon)) continue;
        if (StackHitPoints(st, true) > 0) alive = true;
    }
    if (!alive) return true;
    if (w.gold < *surrenderCost + 2500) return false;
    int32_t fightValues[2] = {};
    for (int sd = 0; sd < 2; ++sd) {
        int32_t fightValue = 0;
        for (int32_t i = 0; i < 20; ++i) {
            const BattleStack& st = b.stacks[size_t(sd)][size_t(i)];
            if (!Active(st)) continue;
            int32_t value = st.count * st.info.fightValue;
            if (!(st.info.flags & kDoneFlag)) value = Ftol(double(value) * 1.2);
            fightValue += value;
        }
        fightValues[sd] = fightValue;
        if (b.field.hasTown && sd == 1) fightValues[1] = Ftol(double(fightValue) * 1.1);
    }
    fightValues[1 - side] = Ftol(double(fightValues[1 - side]) * 1.1);
    float threshold = 0.16f;
    if (combatValue > 10000)
        threshold = 0.22f;
    else if (combatValue > 5000)
        threshold = 0.21f;
    else if (combatValue > 0)
        threshold = FloatBits(0x3e4ccccc);  // 0.16f + 0.04f in single precision, not 0.2f (0x3e4ccccd)
    threshold = float(double(threshold) - double(4 - w.difficulty) * 0.015);
    float experienceBonus = float(hero->experience / 200000);
    if (double(experienceBonus) > 0.03) experienceBonus = 0.03f;
    threshold = experienceBonus + threshold;
    if (side == 0) threshold = threshold - 0.06f;
    if (double(threshold) > 0.16) threshold = 0.16f;
    const float ratio = float(fightValues[side]) / float(fightValues[0] + fightValues[1]);
    return ratio < threshold;
}

std::optional<bool> SpellAiSkips(const Battle& b, const CombatContext& c) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return std::nullopt;
    if (b.spellsCast[size_t(side)] || b.tacticsPhase) return true;
    if (b.At(StackRef{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)}).info.flags & kSiegeWeapon) return true;
    return !CanCastSpells(b, side, true, c);
}

std::optional<bool> DoSpellAi(Battle& b, CombatSearch& s, const RetreatWorld& w, const PathConstants& k,
                              const CombatContext& c, Random& rng) {
    b.nextAction = 0;
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return std::nullopt;
    if (b.spellsCast[size_t(side)] || b.tacticsPhase) return false;
    if (!ValidSlot(b.currentMonSide, b.currentMonIndex)) return std::nullopt;
    if (b.At(StackRef{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)}).info.flags & kSiegeWeapon) return false;
    // A visible battle leaves a human's hero to the player, unless auto combat (or the solo seat) casts for it.
    if (b.playerIds[size_t(side)] >= 0 && b.notAi[size_t(side)] &&
        !((b.autoCombat || b.options.goSolo) && b.options.autoSpells) && !b.field.hidden)
        return false;
    const std::optional<bool> skips = SpellAiSkips(b, c);
    if (!skips) return std::nullopt;
    if (*skips) return false;
    const std::optional<std::unique_ptr<AiSpellcaster>> caster =
        MakeAiSpellcaster(b, s, side, false, w.difficulty, k, c, rng);
    if (!caster) return std::nullopt;
    const std::optional<bool> retreating = AiCheckRetreat(b, s, w, k, c, rng);
    if (!retreating) return std::nullopt;
    const std::optional<bool> cast = CastSpellChoice(b, s, **caster, *retreating, k, c, rng);
    if (!cast) return std::nullopt;
    if (*cast) return true;
    b.nextAction = 0;
    return false;
}

}  // namespace h3::combat
