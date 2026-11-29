#include "h3/adv/ai_turn.h"
#include "h3/map/player_record.h"

#include "h3/adv/ai_ids.h"
#include "h3/combat/ai_spell_value.h"

namespace h3::adv {

namespace {

using combat::kSpellValueClassMask;

// type_spellvalue::getValueOfIncrease(base, power, duration, mana) (inlined): the best spell value with the changes,
// less base; the valuer is restored.
std::optional<int32_t> ValueOfIncrease(combat::SpellValue& v, int32_t base, int32_t power, int32_t duration,
                                       int32_t mana, const combat::CombatContext& c) {
    v.power += power;
    v.duration += duration;
    v.mana += mana;
    const std::optional<int32_t> best = combat::BestSpellValue(v, kSpellValueClassMask, c);
    v.power -= power;
    v.duration -= duration;
    v.mana -= mana;
    if (!best) return std::nullopt;
    return int32_t(uint32_t(*best) - uint32_t(base));
}

}  // namespace

bool AiSetHeroBonuses(game::HeroState& h, int32_t magicTerrain, const combat::AiCombatWorld& w,
                      const combat::CombatContext& c) {
    std::optional<combat::SpellValue> v = combat::MakeSpellValue(h, magicTerrain, c);
    if (!v) return false;
    combat::AiArmy army;
    for (size_t i = 0; i < size_t(kAiArmySlots); ++i) {
        army.types[i] = h.armyTypes[i];
        army.counts[i] = h.armyCounts[i];
    }
    const std::optional<double> experience = combat::ValueOfExperience(h, army, w, c);
    if (!experience) return false;
    h.aiExperienceEffectiveness = float(*experience);
    const std::optional<int32_t> base = combat::BestSpellValue(*v, kSpellValueClassMask, c);
    if (!base) return false;
    const std::optional<int32_t> power = ValueOfIncrease(*v, *base, 1, 1, 0, c);
    const std::optional<int32_t> duration = power ? ValueOfIncrease(*v, *base, 0, 1, 0, c) : std::nullopt;
    const std::optional<int32_t> knowledge = duration ? ValueOfIncrease(*v, *base, 0, 0, 30, c) : std::nullopt;
    if (!knowledge) return false;
    h.aiSpellPowerEffectiveness = uint32_t(*power < 10 ? 10 : *power);
    h.aiSpellLengthEffectiveness = uint32_t(*duration);
    const int32_t third = *knowledge / 3;
    h.aiKnowledgeEffectiveness = uint32_t(third < 10 ? 10 : third);
    const int32_t initial = v->mana, current = h.spellPoints;
    v->mana = current;
    const std::optional<int32_t> base2 = combat::BestSpellValue(*v, kSpellValueClassMask, c);
    if (!base2) return false;
    if (current >= initial) {
        h.aiExtraSpellPointsEffectiveness = 0;
    } else {
        const std::optional<int32_t> well = ValueOfIncrease(*v, *base2, 0, 0, initial - current, c);
        if (!well) return false;
        h.aiExtraSpellPointsEffectiveness = uint32_t(*well);
    }
    if (current >= 2 * initial) {
        h.aiDoubleSpellPointsEffectiveness = 0;
    } else {
        const std::optional<int32_t> spring = ValueOfIncrease(*v, *base2, 0, 0, 2 * initial - current, c);
        if (!spring) return false;
        h.aiDoubleSpellPointsEffectiveness = uint32_t(*spring);
    }
    return true;
}

bool GetTurnAIVars(int32_t player, TurnVarsWorld& w) {
    AiArtifactWorld& aw = *w.artifacts;
    // g_currentPlayer's heroes[i], unchecked: a hacked count reads the record's next fields (map::PlayerHeroAt). The
    // loop sets the heroes' bonuses: an unknown slot is refused before the first.
    if (!map::PlayerHeroesReadable(w.currentPlayer, w.heroCount)) return false;
    for (int i = 0; i < w.heroCount; ++i) {
        const std::optional<int32_t> slot = map::PlayerHeroAt(w.heroIds, w.currentPlayer, i);
        if (!slot) return false;
        const int32_t id = *slot;
        // An id outside 0..155 (an empty tavern slot's -1 past a hacked count): the original's &heroes[id] is the
        // record laid over the game object's bytes before hero 0 (for -1 game+0x2118e: the last players' records and
        // the town vector's heap pointers), and aiSetHeroBonuses writes into it. Not reproduced.
        if (id < 0 || size_t(id) >= w.heroes->size()) return false;
        game::HeroState& h = (*w.heroes)[size_t(id)];
        int32_t terrain = -1;
        if (aw.magicTerrain) {
            const std::optional<int32_t> t = aw.magicTerrain(h);
            if (!t) return false;
            terrain = *t;
        }
        if (!AiSetHeroBonuses(h, terrain, *w.combat, aw.c)) return false;
    }
    int32_t count = 0;
    uint32_t total = 0;
    for (int32_t a = 7; a < game::kArtifactCount; ++a) {
        if ((*aw.c.tables->artifacts)[size_t(a)].disabled) continue;
        ++count;
        const std::optional<int32_t> value = AiValueOfArtifactForPlayer(game::HeroArtifact{a, -1}, player, aw);
        if (!value) return false;
        total += uint32_t(*value);
    }
    w.turnValueOfAvgArtifact = float(double(int32_t(total)) / double(count));
    if (w.difficulty == 0) {
        w.attackComputerBonus = 1.0f;
        w.attackHumanBonus = -0.4f;
    } else {
        const float d = float(w.difficulty);
        w.attackHumanBonus = (d + 1.0f) * kQuarter;
        w.attackComputerBonus = kThreeQuarters - d * kQuarter;
    }
    return true;
}

}  // namespace h3::adv
