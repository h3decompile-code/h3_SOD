#include "h3/adv/ai_value.h"

#include "h3/combat/combat_ids.h"
#include "h3/core/crt.h"
#include "h3/model/ids.h"
#include "h3/mod/options.h"

namespace h3::adv {

namespace {

// The quest's class (map::Quest::type; the getType of type_quest's nine subclasses).
enum QuestKind : int32_t {
    kQuestExperienceLevel = 1,
    kQuestPrimarySkills = 2,
    kQuestDefeatHero = 3,
    kQuestDefeatMonster = 4,
    kQuestArtifacts = 5,
    kQuestCreatures = 6,
    kQuestResources = 7,
    kQuestBeHero = 8,
    kQuestBelongToPlayer = 9,
};

constexpr int32_t kPrimarySkillCount = content::IdTraits<content::PrimarySkill>::kOriginalCount;  // 4
constexpr int32_t kSpellPower = content::Raw(content::PrimarySkill::SpellPower);  // power and knowledge: at least 1
constexpr int32_t kPrimarySkillCap = 99;

}  // namespace

int32_t AiResourceCost(const AiPlayer& p, const int32_t* cost) {
    int32_t total = 0;
    for (int i = 0; i < model::kClassicResourceCount; ++i) total = Ftol(double(cost[i]) * p.resourceValue[size_t(i)] + double(total));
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

std::vector<bool> QuestArtifactsMissing(const map::Quest& q, const game::HeroState& h) {
    std::vector<bool> missing(q.artifacts.size(), false);
    if (!mod::SodSp(&mod::Options::SodSp::development)) {
        for (size_t i = 0; i < q.artifacts.size(); ++i) missing[i] = !HasArtifact(h, q.artifacts[i]);
        return missing;
    }
    // Only the ids matter to hasArtifact: the copy's removal clears the id (removeArtifact's other effects and the
    // backpack's shift do not change what the copy holds).
    constexpr int32_t kSpellScroll = 1;
    game::HeroState copy = h;
    bool changed = false;
    for (size_t i = 0; i < q.artifacts.size(); ++i) {
        const int32_t a = q.artifacts[i];
        const bool before = HasArtifact(h, a);
        if (!HasArtifact(copy, a)) {
            missing[i] = true;
            changed |= before;
            continue;
        }
        if (a == kSpellScroll) continue;
        bool removed = false;
        for (game::HeroArtifact& b : copy.backpack)
            if (!removed && b.id == a) {
                b.id = -1;
                removed = true;
            }
        for (game::HeroArtifact& b : copy.bodyArtifacts)
            if (!removed && b.id == a) {
                b.id = -1;
                removed = true;
            }
    }
    if (changed) mod::NoteChange("Development: artifact quests count each copy");
    return missing;
}

namespace {

int32_t CreatureTotal(const game::HeroState& h, int32_t type) {  // armyGroup::getCreatureTotal
    uint32_t total = 0;
    for (int k = 0; k < combat::kHeroArmySlots; ++k)
        if (h.armyTypes[k] == type) total += uint32_t(h.armyCounts[k]);
    return int32_t(total);
}

}  // namespace

std::optional<bool> QuestIsSatisfied(const map::Quest& q, const QuestState& s, const game::HeroState& h,
                                     const std::array<int32_t, model::kClassicResourceCount>* ownerResources) {
    switch (q.type) {
    case kQuestExperienceLevel:
        return int32_t(q.value) <= h.level;
    case kQuestPrimarySkills:
        for (int k = 0; k < kPrimarySkillCount; ++k) {
            const int8_t skill = h.primarySkill[k];
            const int32_t have = skill > kPrimarySkillCap ? kPrimarySkillCap : skill > 0 ? skill : (k >= kSpellPower ? 1 : 0);
            if (have < int8_t(q.primary[size_t(k)])) return false;
        }
        return true;
    case kQuestDefeatHero:
        if (h.owner < 0) return false;
        return ((1u << (h.owner & 31)) & s.defeatedBy) != 0;
    case kQuestDefeatMonster:
        if (h.owner < 0) return false;
        return h.owner == s.killer;
    case kQuestArtifacts:
        if (q.artifacts.empty()) return false;
        for (const bool m : QuestArtifactsMissing(q, h))
            if (m) return false;
        return true;
    case kQuestCreatures:
        if (q.creatureTypes.empty()) return false;
        if (q.creatureCounts.size() < q.creatureTypes.size()) return std::nullopt;
        for (size_t i = 0; i < q.creatureTypes.size(); ++i)
            if (CreatureTotal(h, q.creatureTypes[i]) < q.creatureCounts[i]) return false;
        return true;
    case kQuestResources:
        if (h.owner < 0) return false;
        if (!ownerResources) return std::nullopt;
        for (size_t i = 0; i < size_t(model::kClassicResourceCount); ++i)
            if (q.resources[i] > (*ownerResources)[i]) return false;
        return true;
    case kQuestBeHero:
        return h.id == int32_t(q.value);
    case kQuestBelongToPlayer:
        return h.owner == int32_t(q.value);
    default:
        return std::nullopt;
    }
}

std::optional<int32_t> QuestAiPaymentValue(const map::Quest& q, int32_t player, const std::vector<game::CreatureInfo>& creatures,
                                           const AiPlayer* playerData, const ArtifactValue& artifactValue) {
    switch (q.type) {
    case kQuestExperienceLevel: case kQuestPrimarySkills: case kQuestDefeatHero: case kQuestDefeatMonster:
    case kQuestBeHero: case kQuestBelongToPlayer:
        return 0;
    case kQuestArtifacts: {
        uint32_t total = 0;
        for (const int32_t a : q.artifacts) {
            if (!artifactValue) return std::nullopt;
            const std::optional<int32_t> v = artifactValue(a, player);
            if (!v) return std::nullopt;
            total += uint32_t(*v);
        }
        return int32_t(total);
    }
    case kQuestCreatures: {
        if (q.creatureCounts.size() < q.creatureTypes.size()) return std::nullopt;
        uint32_t total = 0;
        for (size_t i = 0; i < q.creatureTypes.size(); ++i) {
            const int32_t type = q.creatureTypes[i];
            if (type < 0 || size_t(type) >= creatures.size()) return std::nullopt;
            total += uint32_t(creatures[size_t(type)].aiValue) * uint32_t(q.creatureCounts[i]);
        }
        return int32_t(total);
    }
    case kQuestResources:
        if (!playerData) return std::nullopt;
        return AiResourceCost(*playerData, q.resources.data());
    default:
        return std::nullopt;
    }
}

}  // namespace h3::adv
