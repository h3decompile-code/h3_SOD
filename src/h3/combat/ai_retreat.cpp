#include "h3/combat/ai_retreat.h"
#include "h3/combat/hd_quick_finish.h"
#include "h3/core/refusal.h"

#include <cstring>

#include "h3/combat/ai_melee.h"
#include "h3/combat/ai_spellcaster.h"
#include "h3/combat/ai_values.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/siege.h"
#include "h3/combat/spell_effects.h"
#include "h3/combat/turn.h"

namespace h3::combat {

namespace {

constexpr uint32_t kFlying = 1u << 1, kCatapultFlag = 1u << 5, kSummonedStack = kSummoned, kDoneFlag = kSkipsTurn;
constexpr int kShacklesOfWar = Raw(ArtifactId::ShacklesOfWar), kStatesmansMedal = Raw(ArtifactId::StatesmansMedal),
              kDiplomatsRing = Raw(ArtifactId::DiplomatsRing), kAmbassadorsSash = Raw(ArtifactId::AmbassadorsSash);
constexpr int kDiplomacySkill = Raw(SecondarySkill::Diplomacy);
constexpr uint64_t kTavern = 1ull << Raw(BuildingId::Tavern),
                   kSpecialBuilding = 1ull << Raw(BuildingId::Special17);  // the Stronghold's Escape Tunnel
constexpr int kStronghold = Raw(TownType::Stronghold);
constexpr float kDiplomacyArtifactBonus = 0.1f;  // Statesman's Medal, Diplomat's Ring, Ambassador's Sash each
constexpr float kMaxSurrenderDiscount = 0.9f;
constexpr int32_t kRetreatSkipPercent = 50;       // difficulty 1: the computer considers retreat half the time
constexpr int32_t kVictoryDefeatHero = 5;         // victoryType: defeat a hero
constexpr int32_t kMinRetreatArtifactValue = 1000, kMinRetreatExperience = 2000;  // a hero worth saving
constexpr int32_t kHeroHireCost = 2500;           // the gold kept back to hire the hero again
constexpr double kUnmovedFactor = 1.2;            // a stack that has not acted this round
constexpr double kTownDefenderFactor = 1.1;       // the defender in a town
constexpr double kEnemyFactor = 1.1;              // the enemy side, rated higher
constexpr int32_t kHardestDifficulty = 4;         // difficulty 0..4

bool Wears(const game::HeroState* h, int artifact, const CombatContext& c) {
    return h && game::WearsArtifact(*h, artifact, *c.tables);
}

bool Active(const BattleStack& s) { return s.type >= 0 && s.count > 0; }
bool ValidSlot(int32_t side, int32_t index) { return side >= 0 && side <= 1 && index >= 0 && index < kStacksPerSide; }

float FloatBits(uint32_t bits) {
    float f;
    std::memcpy(&f, &bits, sizeof f);
    return f;
}

}  // namespace

std::optional<bool> FailedSiege(const Battle& b, const CombatContext& c) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return H3_REFUSED;
    if (b.field.siege == kSiegeNone) return false;
    if (b.field.siegeKind != kDrawbridgeUp) return false;  // the drawbridge is not up
    if (side == 1) return false;
    if (b.stackCount[size_t(side)] > kStacksPerSide || b.stackCount[size_t(1 - side)] > kStacksPerSide)
        return H3_REFUSED;
    for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
        const StackRef r{int8_t(side), int8_t(i)};
        const BattleStack& s = b.At(r);
        if (s.info.flags & kStackGone) continue;
        if (s.info.flags & (kFlying | kCatapultFlag)) return false;
        const std::optional<bool> shoots = CanShoot(b, r, StackRef{}, c);
        if (!shoots) return H3_REFUSED;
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
    float factor = c.constants->diplomacy[skill + kSignedByteBias];
    if (skill > 0) {
        if (h.id < 0 || size_t(h.id) >= c.tables->specialties->size()) return H3_REFUSED;
        const game::HeroSpecialty& sp = (*c.tables->specialties)[size_t(h.id)];
        if (sp.type == Raw(SpecialtyType::Skill) && sp.bonusId == kDiplomacySkill)
            factor = float((double(float(h.level)) * double(kLevelStep) + 1.0) * double(factor));
    }
    if (Wears(&h, kStatesmansMedal, c)) factor = factor + kDiplomacyArtifactBonus;
    if (Wears(&h, kDiplomatsRing, c)) factor = factor + kDiplomacyArtifactBonus;
    if (Wears(&h, kAmbassadorsSash, c)) factor = factor + kDiplomacyArtifactBonus;
    if (factor > kMaxSurrenderDiscount) factor = kMaxSurrenderDiscount;
    return 1.0 - double(factor);  // left on the x87 stack, not rounded to a float
}

std::optional<int32_t> SurrenderCost(const Battle& b, const CombatContext& c) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return H3_REFUSED;
    int32_t cost = 0;
    for (int32_t slot = 0; slot < kSideStacks; ++slot) {
        const BattleStack& s = b.stacks[size_t(side)][size_t(slot)];
        if (!Active(s) || (s.info.flags & kSummonedStack) || s.count <= s.foreverDead) continue;
        const std::optional<CreatureStats> row = CreatureStatsAt(c, s.type);  // the exe's row past the table (UI round 22)
        if (!row) return H3_REFUSED;
        cost += (s.count - s.foreverDead) * row->cost[Raw(content::Resource::Gold)];
    }
    const game::HeroState* hero = b.field.heroes[size_t(side)];
    if (!hero) return H3_REFUSED;  // a null read in the original
    const std::optional<double> factor = SurrenderCostFactor(*hero, c);
    if (!factor) return H3_REFUSED;
    return Ftol(double(float(cost / 2)) * *factor);
}

std::optional<bool> AiCheckRetreat(Battle& b, CombatSearch& s, const RetreatWorld& w, const PathConstants& k,
                                   const CombatContext& c, Random& rng) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return H3_REFUSED;
    const game::HeroState* hero = b.field.heroes[size_t(side)];
    if (!hero) return false;
    if (w.prepare) w.prepare(side);
    if (!b.notAi[size_t(side)]) {
        if (w.difficulty == 0) return false;
        if (w.difficulty == 1 && rng.Range(1, kPercentMax) <= kRetreatSkipPercent) return false;
    }
    if (Wears(b.field.heroes[0], kShacklesOfWar, c) || Wears(b.field.heroes[1], kShacklesOfWar, c)) return false;
    if (w.victoryType == kVictoryDefeatHero && w.victoryHeroId == hero->id) return false;
    int32_t count = 0;
    bool besiegedTownOnly = false;
    if (w.towns.empty()) return false;
    for (const RetreatWorld::Town& t : w.towns) {
        if (!t.exists) return H3_REFUSED;  // the original reads through a null town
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
    if (!failed) return H3_REFUSED;
    if (*failed) return true;
    if (!w.artifactValue) return H3_REFUSED;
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
        if (!add(a)) return H3_REFUSED;
    for (const game::HeroArtifact& a : hero->backpack)
        if (!add(a)) return H3_REFUSED;
    if (combatValue < kMinRetreatArtifactValue && hero->experience < kMinRetreatExperience) return false;
    const std::optional<int32_t> surrenderCost = SurrenderCost(b, c);
    if (!surrenderCost) return H3_REFUSED;
    if (!SimulateCombat(b, s, side, true, w.difficulty, k, c, rng)) return H3_REFUSED;
    bool alive = false;
    for (int32_t i = 0; i < b.stackCount[size_t(side)] && !alive; ++i) {
        // army[side][i] unchecked (DI-Q8-9): past side 0's 21 records lie side 1's; past side 1's the combatManager's
        // fields after the armies (not modelled: refused).
        const int32_t flat = side * kStacksPerSide + i;
        if (flat >= kSides * kStacksPerSide) return H3_REFUSED;
        const BattleStack& st = b.stacks[size_t(flat / kStacksPerSide)][size_t(flat % kStacksPerSide)];
        if (st.info.flags & (uint32_t(kStackGone) | kSiegeWeapon)) continue;
        if (StackHitPoints(st, true) > 0) alive = true;
    }
    if (!alive) return true;
    if (w.gold < *surrenderCost + kHeroHireCost) return false;
    int32_t fightValues[kSides] = {};
    for (int sd = 0; sd < kSides; ++sd) {
        int32_t fightValue = 0;
        for (int32_t i = 0; i < kSideStacks; ++i) {
            const BattleStack& st = b.stacks[size_t(sd)][size_t(i)];
            if (!Active(st)) continue;
            int32_t value = st.count * st.info.fightValue;
            if (!(st.info.flags & kDoneFlag)) value = Ftol(double(value) * kUnmovedFactor);
            fightValue += value;
        }
        fightValues[sd] = fightValue;
        if (b.field.hasTown && sd == 1) fightValues[1] = Ftol(double(fightValue) * kTownDefenderFactor);
    }
    fightValues[1 - side] = Ftol(double(fightValues[1 - side]) * kEnemyFactor);
    float threshold = 0.16f;
    if (combatValue > 10000)
        threshold = 0.22f;
    else if (combatValue > 5000)
        threshold = 0.21f;
    else if (combatValue > 0)
        threshold = FloatBits(0x3e4ccccc);  // 0.16f + 0.04f in single precision, not 0.2f (0x3e4ccccd)
    threshold = float(double(threshold) - double(kHardestDifficulty - w.difficulty) * 0.015);
    float experienceBonus = float(hero->experience / 200000);
    if (double(experienceBonus) > 0.03) experienceBonus = 0.03f;
    threshold = experienceBonus + threshold;
    if (side == 0) threshold = threshold - 0.06f;
    if (double(threshold) > 0.16) threshold = 0.16f;
    const float ratio = float(fightValues[side]) / float(fightValues[0] + fightValues[1]);
    // FCOMP threshold; TEST AH,1 (GOG 0x41ea7c..0x41eaa2): C0 is set when the ratio is less or the compare is
    // unordered, so 0 / 0 (every stack's fight value 0: a modded CRTRAITS.TXT) retreats too (DI-Q8-9).
    return !(ratio >= threshold);
}

std::optional<bool> SpellAiSkips(const Battle& b, const CombatContext& c) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return H3_REFUSED;
    if (b.spellsCast[size_t(side)] || b.tacticsPhase) return true;
    if (b.At(StackRef{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)}).info.flags & kSiegeWeapon) return true;
    return !CanCastSpells(b, side, true, c);
}

std::optional<bool> DoSpellAi(Battle& b, CombatSearch& s, const RetreatWorld& w, const PathConstants& k,
                              const CombatContext& c, Random& rng) {
    // Inlined here: game::isHuman GOG 0x4ce940 (b.notAi: setupCombat's copy of the side's player flag)
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden)
    b.nextAction = 0;
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return H3_REFUSED;
    if (b.spellsCast[size_t(side)] || b.tacticsPhase) return false;
    if (!ValidSlot(b.currentMonSide, b.currentMonIndex)) return H3_REFUSED;
    if (b.At(StackRef{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)}).info.flags & kSiegeWeapon) return false;
    // HD.UI.Ext.CombatMgr bit 2 (doSpellAI's HiHook 0x422f20, handler 0x010b3430): the human side's hero casts
    // nothing while Q's quick finish runs (+0x3c = 0, 0 returned without the original).
    if (HdQuickFinishSkipsSpellAi(HdQuickFinishState(), b)) return false;
    // A visible battle leaves a human's hero to the player, unless auto combat (or the solo seat) casts for it.
    if (b.playerIds[size_t(side)] >= 0 && b.notAi[size_t(side)] &&
        !((b.autoCombat || b.options.goSolo) && b.options.autoSpells) && !b.field.hidden)
        return false;
    const std::optional<bool> skips = SpellAiSkips(b, c);
    if (!skips) return H3_REFUSED;
    if (*skips) return false;
    const std::optional<std::unique_ptr<AiSpellcaster>> caster =
        MakeAiSpellcaster(b, s, side, false, w.difficulty, k, c, rng);
    if (!caster) return H3_REFUSED;
    const std::optional<bool> retreating = AiCheckRetreat(b, s, w, k, c, rng);
    if (!retreating) return H3_REFUSED;
    const std::optional<bool> cast = CastSpellChoice(b, s, **caster, *retreating, k, c, rng);
    if (!cast) return H3_REFUSED;
    if (*cast) return true;
    b.nextAction = 0;
    return false;
}

}  // namespace h3::combat
