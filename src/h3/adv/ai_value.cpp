#include "h3/adv/ai_value.h"

#include "h3/core/crt.h"

namespace h3::adv {

int32_t AiResourceCost(const AiPlayer& p, const int32_t* cost) {
    int32_t total = 0;
    for (int i = 0; i < 7; ++i) total = Ftol(double(cost[i]) * p.resourceValue[size_t(i)] + double(total));
    return total;
}

bool QuestHasExpired(const map::Quest& q, const GameDate& d) {
    if (q.deadline < 0) return false;
    const uint16_t weeks = uint16_t(uint16_t(d.month << 2) + d.week);
    const int16_t today = int16_t(uint16_t((weeks - 5) * 7 + d.day));
    return q.deadline < today;
}

bool HasArtifact(const game::HeroState& h, int32_t artifact) {
    for (const game::HeroArtifact& a : h.bodyArtifacts)
        if (a.id == artifact) return true;
    for (const game::HeroArtifact& a : h.backpack)
        if (a.id == artifact) return true;
    return false;
}

namespace {

int32_t CreatureTotal(const game::HeroState& h, int32_t type) {  // armyGroup::getCreatureTotal
    uint32_t total = 0;
    for (int k = 0; k < 7; ++k)
        if (h.armyTypes[k] == type) total += uint32_t(h.armyCounts[k]);
    return int32_t(total);
}

}  // namespace

std::optional<bool> QuestIsSatisfied(const map::Quest& q, const QuestState& s, const game::HeroState& h,
                                     const std::array<int32_t, 7>* ownerResources) {
    switch (q.type) {
    case 1:
        return int32_t(q.value) <= h.level;
    case 2:
        for (int k = 0; k < 4; ++k) {
            const int8_t skill = h.primarySkill[k];
            const int32_t have = skill > 99 ? 99 : skill > 0 ? skill : (k >= 2 ? 1 : 0);
            if (have < int8_t(q.primary[size_t(k)])) return false;
        }
        return true;
    case 3:
        if (h.owner < 0) return false;
        return ((1u << (h.owner & 31)) & s.defeatedBy) != 0;
    case 4:
        if (h.owner < 0) return false;
        return h.owner == s.killer;
    case 5:
        if (q.artifacts.empty()) return false;
        for (const int32_t a : q.artifacts)
            if (!HasArtifact(h, a)) return false;
        return true;
    case 6:
        if (q.creatureTypes.empty()) return false;
        if (q.creatureCounts.size() < q.creatureTypes.size()) return std::nullopt;
        for (size_t i = 0; i < q.creatureTypes.size(); ++i)
            if (CreatureTotal(h, q.creatureTypes[i]) < q.creatureCounts[i]) return false;
        return true;
    case 7:
        if (h.owner < 0) return false;
        if (!ownerResources) return std::nullopt;
        for (size_t i = 0; i < 7; ++i)
            if (q.resources[i] > (*ownerResources)[i]) return false;
        return true;
    case 8:
        return h.id == int32_t(q.value);
    case 9:
        return h.owner == int32_t(q.value);
    default:
        return std::nullopt;
    }
}

std::optional<int32_t> QuestAiPaymentValue(const map::Quest& q, int32_t player, const std::vector<game::CreatureInfo>& creatures,
                                           const AiPlayer* playerData, const ArtifactValue& artifactValue) {
    switch (q.type) {
    case 1: case 2: case 3: case 4: case 8: case 9:
        return 0;
    case 5: {
        uint32_t total = 0;
        for (const int32_t a : q.artifacts) {
            if (!artifactValue) return std::nullopt;
            const std::optional<int32_t> v = artifactValue(a, player);
            if (!v) return std::nullopt;
            total += uint32_t(*v);
        }
        return int32_t(total);
    }
    case 6: {
        if (q.creatureCounts.size() < q.creatureTypes.size()) return std::nullopt;
        uint32_t total = 0;
        for (size_t i = 0; i < q.creatureTypes.size(); ++i) {
            const int32_t type = q.creatureTypes[i];
            if (type < 0 || size_t(type) >= creatures.size()) return std::nullopt;
            total += uint32_t(creatures[size_t(type)].aiValue) * uint32_t(q.creatureCounts[i]);
        }
        return int32_t(total);
    }
    case 7:
        if (!playerData) return std::nullopt;
        return AiResourceCost(*playerData, q.resources.data());
    default:
        return std::nullopt;
    }
}

}  // namespace h3::adv
