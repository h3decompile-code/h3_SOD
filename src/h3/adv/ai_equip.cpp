#include "h3/adv/ai_equip.h"

#include <cmath>

#include "h3/adv/ai_ids.h"
#include "h3/adv/ai_start_turn.h"
#include "h3/combat/ai_spell_value.h"
#include "h3/combat/ai_values.h"
#include "h3/game/hero_level.h"

namespace h3::adv {

namespace {

using game::HeroArtifact;
using game::HeroState;
using map::kNotReproduced;

constexpr int32_t kAngelicAlliance = Raw(content::ArtifactId::AngelicAlliance),
                  kSpiritOfOppression = Raw(content::ArtifactId::SpiritOfOppression);
constexpr int32_t kMinotaur = Raw(content::CreatureId::Minotaur), kMinotaurKing = Raw(content::CreatureId::MinotaurKing),
                  kHalfling = Raw(content::CreatureId::Halfling);
constexpr uint32_t kNoMorale = 0x20000;
constexpr int kBodySlots = game::kArtifactSlotCount, kSwapSlots = 17;
constexpr int kSpellPower = Raw(content::PrimarySkill::SpellPower);  // power and knowledge count as at least 1

int32_t Clamp3(int32_t v) { return v < -3 ? -3 : v > 3 ? 3 : v; }

// hero::getPrimarySkill(skill): at most 99; at least 0 for attack and defense, 1 for power and knowledge.
int32_t PrimarySkill(const HeroState& h, int skill) {
    const int8_t v = h.primarySkill[skill];
    if (v > kAiPrimarySkillCap) return kAiPrimarySkillCap;
    if (v > 0) return v;
    return skill >= kSpellPower ? 1 : 0;
}


// hero::getLastBackpackIndex.
int LastBackpackIndex(const HeroState& h) {
    for (int slot = game::kBackpackSize; slot--;)
        if (h.backpack[slot].id != -1) return slot;
    return -1;
}

bool BackpackFull(const HeroState& h) { return int8_t(h.backpackCount) >= game::kBackpackSize; }

}  // namespace

float CombatValueModifier(const HeroState& h) {
    return float(std::sqrt((PrimarySkill(h, 0) * 0.05 + 1.0) * (PrimarySkill(h, 1) * 0.05 + 1.0)));
}

std::optional<int32_t> GetFullValue(const HeroState& h, const EquipWorld& w) {
    const AiArtifactWorld& aw = *w.artifacts;
    const combat::CombatContext& c = aw.c;
    const std::optional<int32_t> terrain = aw.magicTerrain ? aw.magicTerrain(h) : std::optional<int32_t>(-1);
    if (!terrain) return std::nullopt;
    const std::optional<combat::SpellValue> caster = combat::MakeSpellValue(h, *terrain, c);
    if (!caster) return std::nullopt;
    int32_t value = 0;
    for (int i = 0; i < kAiArmySlots; ++i) {
        const int32_t creature = h.armyTypes[i];
        if (creature == -1) continue;
        if (creature < 0 || size_t(creature) >= c.creatures->size()) return std::nullopt;
        const combat::CreatureStats& cs = (*c.creatures)[size_t(creature)];
        std::optional<bool> alliance;
        if (h.owner >= 0) alliance = HasGivenArtifact(*w.game, h.owner, kAngelicAlliance, *c.tables);
        else alliance = game::WearsArtifact(h, kAngelicAlliance, *c.tables);
        if (!alliance) return std::nullopt;
        // Inlined here: armyGroup::getArmyMorale GOG 0x44b100 (i, hero, no town, mode -1, alliance, clamp).
        int32_t morale = 0;
        if (!(cs.flags & kNoMorale)) {
            const std::optional<int32_t> m = combat::GroupMorale(h.armyTypes, &h, nullptr, nullptr, nullptr, false,
                                                                 *alliance, false, c, *aw.towns);
            if (!m) return std::nullopt;
            morale = *m;
            if ((creature == kMinotaur || creature == kMinotaurKing) && morale < 1) morale = 1;
            if (morale > 0 && game::WearsArtifact(h, kSpiritOfOppression, *c.tables)) morale = 0;
            morale = Clamp3(morale);
        }
        // Inlined here: armyGroup::getArmyLuck GOG 0x44b3c0 (i, hero, no town, mode -1, clamp).
        const std::optional<int32_t> l = combat::GroupLuck(&h, nullptr, nullptr, nullptr, false, false, c, *aw.towns);
        if (!l) return std::nullopt;
        int32_t luck = *l;
        if (creature == kHalfling && luck < 1) luck = 1;
        luck = Clamp3(luck);
        const double luckFactor = combat::AiValueOfLuck(0, luck) + 1.0;
        const double moraleFactor = combat::AiValueOfMorale(0, morale) + 1.0;
        const int32_t army = int32_t(uint32_t(cs.aiValue) * uint32_t(h.armyCounts[i]));
        value = int32_t(int64_t(std::trunc(moraleFactor * luckFactor * double(army) + double(value))));
    }
    value = int32_t(int64_t(std::trunc(double(float(value)) * double(CombatValueModifier(h)))));
    const std::optional<int32_t> best = combat::BestSpellValue(*caster, 0xf8000, c);
    const std::optional<int32_t> special = combat::BestSpellValue(*caster, 0x100000, c);
    if (!best || !special) return std::nullopt;
    value = int32_t(uint32_t(value) + uint32_t(*best) + uint32_t(*special));
    for (int slot = 0; slot < kBodySlots; ++slot) {
        const HeroArtifact& a = h.bodyArtifacts[slot];
        if (a.id == -1) continue;
        const std::optional<int32_t> v = AiValueOfArtifact(a, h, true, true, aw);
        if (!v) return std::nullopt;
        value = int32_t(uint32_t(value) + uint32_t(*v));
    }
    return value;
}

std::optional<int32_t> RemoveNegativeArtifacts(HeroState& h, const EquipWorld& w) {
    // Inlined here: hero::getNumberInBackpack GOG 0x4d90c0 (BackpackFull)
    const game::HeroTables& t = *w.artifacts->c.tables;
    std::optional<int32_t> best = GetFullValue(h, w);
    if (!best) return std::nullopt;
    if (BackpackFull(h)) return best;
    for (int slot = 0; slot < kSwapSlots; ++slot) {
        const HeroArtifact a = h.bodyArtifacts[slot];
        if (a.id == -1) continue;
        if (!game::RemoveArtifact(h, slot, t)) return std::nullopt;
        const std::optional<int32_t> v = GetFullValue(h, w);
        if (!v) return std::nullopt;
        if (*v <= *best) {
            game::EquipArtifact(h, a, slot, t, *w.heroWorld);
        } else {
            if (game::AddToBackpack(h, a) < 0) return std::nullopt;
            best = v;
            if (BackpackFull(h)) return best;
        }
    }
    return best;
}

int AddArtifact(HeroState& h, const HeroArtifact& artifact, int32_t& baseValue, HeroState* source, int32_t sourceSlot,
                int32_t* sourceValue, int32_t bestChange, const EquipWorld& w, uint8_t& result) {
    // Inlined here: hero::getNumberInBackpack GOG 0x4d90c0 (BackpackFull)
    result = 0;
    const game::HeroTables& t = *w.artifacts->c.tables;
    const game::HeroWorld& hw = *w.heroWorld;
    if (BackpackFull(h)) return 0;
    int bestSlot = kBodySlots;
    int32_t bestValue = 0, bestSourceValue = 0;
    bool bestIsSwap = false;
    int32_t newSourceValue = 0;
    for (int slot = 0; slot < kSwapSlots; ++slot) {
        const std::optional<bool> can = CanReplaceArtifactInSlot(h, artifact.id, slot, t, hw);
        if (!can) return kNotReproduced;
        if (!*can) continue;
        const HeroArtifact old = h.bodyArtifacts[slot];
        int32_t value = 0;
        bool isSwap = false;
        if (sourceValue) newSourceValue = *sourceValue;
        if (old.id != -1) {
            if (!game::RemoveArtifact(h, slot, t)) return kNotReproduced;
            if (source) {
                const std::optional<bool> back = CanReplaceArtifactInSlot(*source, old.id, sourceSlot, t, hw);
                if (!back) return kNotReproduced;
                if (*back) {
                    game::EquipArtifact(*source, old, sourceSlot, t, hw);
                    const std::optional<int32_t> sv = GetFullValue(*source, w);
                    if (!sv) return kNotReproduced;
                    newSourceValue = *sv;
                    if (newSourceValue > *sourceValue) {
                        value = newSourceValue - *sourceValue;
                        isSwap = true;
                    }
                    if (!game::RemoveArtifact(*source, sourceSlot, t)) return kNotReproduced;
                }
            }
        }
        game::EquipArtifact(h, artifact, slot, t, hw);
        const std::optional<int32_t> nv = GetFullValue(h, w);
        if (!nv) return kNotReproduced;
        value = int32_t(uint32_t(value) + uint32_t(*nv) - uint32_t(baseValue));
        if (!game::RemoveArtifact(h, slot, t)) return kNotReproduced;
        if (old.id != -1) game::EquipArtifact(h, old, slot, t, hw);
        if (value > bestChange) {
            bestValue = *nv;
            bestChange = value;
            bestSlot = slot;
            bestSourceValue = newSourceValue;
            bestIsSwap = isSwap;
        }
        if (old.id == -1) break;
    }
    if (bestSlot == kBodySlots) return 0;
    const HeroArtifact old = h.bodyArtifacts[bestSlot];
    if (old.id != -1) {
        if (!game::RemoveArtifact(h, bestSlot, t)) return kNotReproduced;
        if (bestIsSwap) {
            game::EquipArtifact(*source, old, sourceSlot, t, hw);
            *sourceValue = bestSourceValue;
        } else if (game::AddToBackpack(h, old) < 0) {
            return kNotReproduced;
        }
    }
    game::EquipArtifact(h, artifact, bestSlot, t, hw);
    baseValue = bestValue;
    result = 1;
    return 0;
}

int AiEquipArtifacts(HeroState& h, const EquipWorld& w) {
    // Inlined here: hero::getLastBackpackIndex GOG 0x4dbd90 (LastBackpackIndex)
    std::optional<int32_t> base = RemoveNegativeArtifacts(h, w);
    if (!base) return kNotReproduced;
    int32_t baseValue = *base;
    int slot = LastBackpackIndex(h) + 1;
    while (slot-- > 0) {
        const HeroArtifact a = h.backpack[slot];
        if (a.id == -1) continue;
        uint8_t added = 0;
        if (AddArtifact(h, a, baseValue, nullptr, kBodySlots, nullptr, 0, w, added) != 0) return kNotReproduced;
        if (added) game::RemoveBackpackArtifact(h, int16_t(slot));
    }
    return 0;
}

int AiSwapArtifacts(HeroState& source, HeroState& dest, const EquipWorld& w) {
    // Inlined here: hero::getLastBackpackIndex GOG 0x4dbd90 (LastBackpackIndex)
    const game::HeroTables& t = *w.artifacts->c.tables;
    const std::optional<int32_t> sv = RemoveNegativeArtifacts(source, w);
    if (!sv) return kNotReproduced;
    const std::optional<int32_t> dv = RemoveNegativeArtifacts(dest, w);
    if (!dv) return kNotReproduced;
    int32_t sourceValue = *sv, destValue = *dv;
    for (int slot = 0; slot < kSwapSlots; ++slot) {
        const HeroArtifact a = source.bodyArtifacts[slot];
        if (a.id == -1) continue;
        if (!game::RemoveArtifact(source, slot, t)) return kNotReproduced;
        const std::optional<int32_t> nv = GetFullValue(source, w);
        if (!nv) return kNotReproduced;
        int32_t newSourceValue = *nv;
        uint8_t added = 0;
        if (AddArtifact(dest, a, destValue, &source, slot, &newSourceValue,
                        int32_t(uint32_t(sourceValue) - uint32_t(newSourceValue)), w, added) != 0)
            return kNotReproduced;
        if (added) sourceValue = newSourceValue;
        else game::EquipArtifact(source, a, -1, t, *w.heroWorld);
    }
    int slot = LastBackpackIndex(source) + 1;
    while (slot-- > 0) {
        const HeroArtifact a = source.backpack[slot];
        if (a.id == -1) continue;
        uint8_t added = 0;
        if (AddArtifact(dest, a, destValue, nullptr, kBodySlots, nullptr, 0, w, added) != 0) return kNotReproduced;
        if (added) game::RemoveBackpackArtifact(source, int16_t(slot));
    }
    return 0;
}

}  // namespace h3::adv
