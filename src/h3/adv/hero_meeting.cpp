#include "h3/adv/hero_meeting.h"

#include "h3/adv/ai_start_turn.h"
#include "h3/game/hero_skills.h"

namespace h3::adv {
namespace {
constexpr int32_t kAngelicAlliance = 129;

combat::AiArmy ArmyOf(const game::HeroState& h) {
    combat::AiArmy a;
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        a.types[size_t(i)] = h.armyTypes[i];
        a.counts[size_t(i)] = h.armyCounts[i];
    }
    return a;
}
void SetArmy(game::HeroState& h, const combat::AiArmy& a) {
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        h.armyTypes[i] = a.types[size_t(i)];
        h.armyCounts[i] = a.counts[size_t(i)];
    }
}

// doSwap(taker, &giver's army, giver, the Angelic Alliance of the taker's owner).
int Swap(map::NewMapGame& g, game::HeroState& taker, game::HeroState& giver, const AiCreatureWorld& w,
         const game::HeroTables& t) {
    const std::optional<bool> alliance = HasGivenArtifact(g, taker.owner, kAngelicAlliance, t);
    if (!alliance) return map::kNotReproduced;
    AiCreatureSwapper swapper;
    combat::AiArmy source = ArmyOf(giver);
    const bool ok = AiDoSwap(swapper, taker, source, &giver, uint8_t(*alliance), w);
    SetArmy(giver, source);
    return ok ? 0 : map::kNotReproduced;
}
}  // namespace

int AiFriendlyHeroMeeting(map::NewMapGame& g, game::HeroState& current, game::HeroState& second,
                          const AiCreatureWorld& creatures, const EquipWorld& equip, const game::HeroTables& t) {
    const int16_t currentSkill = game::PrimarySkillTotal(current);
    const int16_t secondSkill = game::PrimarySkillTotal(second);
    if (secondSkill < currentSkill) {
        if (Swap(g, current, second, creatures, t) != 0) return map::kNotReproduced;
    } else if (secondSkill > currentSkill) {
        if (Swap(g, second, current, creatures, t) != 0) return map::kNotReproduced;
    }
    if (AiSwapArtifacts(current, second, equip) != 0) return map::kNotReproduced;
    return AiSwapArtifacts(second, current, equip);
}

}  // namespace h3::adv
