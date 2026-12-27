#include "h3/game/hero_artifacts.h"

#include <cstring>

#include "h3/game/hero_level.h"
#include "h3/game/player_did.h"

namespace h3::game {
namespace {
bool InArtifacts(int32_t id) { return uint32_t(id) < uint32_t(kArtifactCount); }
void Clear(uint32_t (&set)[kArtifactSetWords], int32_t id) { set[id >> 5] &= ~(1u << (id & 31)); }
bool Test(const uint32_t (&set)[kArtifactSetWords], int32_t id) { return (set[id >> 5] >> (id & 31)) & 1; }
bool Any(const uint32_t (&set)[kArtifactSetWords]) {
    for (uint32_t w : set)
        if (w) return true;
    return false;
}
}  // namespace

std::optional<bool> HasCombinationParts(const HeroState& h, int combo, const HeroTables& t) {
    uint32_t missing[kArtifactSetWords];
    std::memcpy(missing, t.combinations[combo].parts, sizeof missing);
    for (const HeroArtifact& a : h.bodyArtifacts) {
        if (a.id == -1) continue;
        if (!InArtifacts(a.id)) return std::nullopt;
        Clear(missing, a.id);
    }
    return !Any(missing);
}

std::optional<bool> AssembleCombination(HeroState& h, int combo, int slot, const HeroTables& t, const HeroWorld& w) {
    const Doing doing(Did::kAssemble, h.id);
    uint32_t parts[kArtifactSetWords];
    std::memcpy(parts, t.combinations[combo].parts, sizeof parts);
    if (slot != -1) {
        const int32_t id = h.bodyArtifacts[slot].id;
        if (!InArtifacts(id)) return std::nullopt;
        Clear(parts, id);
        if (!RemoveArtifact(h, slot, t)) return std::nullopt;
    }
    int i = kArtifactSlotCount;
    while (Any(parts)) {
        --i;
        if (i < 0) return std::nullopt;
        const int32_t id = h.bodyArtifacts[i].id;
        if (id == -1) continue;
        if (!InArtifacts(id)) return std::nullopt;
        if (!Test(parts, id)) continue;
        Clear(parts, id);
        if (!RemoveArtifact(h, i, t)) return std::nullopt;
    }
    return EquipArtifact(h, HeroArtifact{t.combinations[combo].id, -1}, -1, t, w);
}

bool DisassembleCombination(HeroState& h, int slot, const HeroTables& t, const HeroWorld& w) {
    const Doing doing(Did::kDisassemble, h.id);
    const int32_t id = h.bodyArtifacts[slot].id;
    if (!InArtifacts(id)) return false;
    const int32_t combo = (*t.artifacts)[size_t(id)].comboIndex;
    if (combo < 0 || combo >= kCombinationArtifactCount) return false;
    if (!RemoveArtifact(h, slot, t)) return false;
    const CombinationArtifact& c = t.combinations[combo];
    for (int part = 0; part < kArtifactCount; ++part)
        if ((c.parts[part >> 5] >> (part & 31)) & 1) EquipArtifact(h, HeroArtifact{part, -1}, -1, t, w);
    return true;
}

// hero::offerCombinationArtifactAssembly GOG 0x4dc100 (slot): the owner's bits are the caller's (OfferOwnerCombinationAssembly).
int OfferCombinationAssembly(HeroState& h, int slot, uint32_t& combinationBits, const std::function<bool(int32_t)>& ask,
                             const HeroTables& t, const HeroWorld& w) {
    const int32_t id = h.bodyArtifacts[slot].id;
    if (!InArtifacts(id)) return kOfferNotReproduced;
    const ArtifactInfo& info = (*t.artifacts)[size_t(id)];
    if (info.comboIndex != -1) {
        if (uint32_t(info.comboIndex) >= uint32_t(kCombinationArtifactCount)) return kOfferNotReproduced;
        combinationBits |= 1u << info.comboIndex;
        return 0;
    }
    const int32_t target = info.partOfCombo;
    if (target == -1) return 0;
    if (uint32_t(target) >= uint32_t(kCombinationArtifactCount)) return kOfferNotReproduced;
    if ((combinationBits >> target) & 1) return 0;
    const std::optional<bool> all = HasCombinationParts(h, target, t);
    if (!all) return kOfferNotReproduced;
    if (!*all) return 0;
    combinationBits |= 1u << target;
    if (ask(t.combinations[target].id) && !AssembleCombination(h, target, slot, t, w)) return kOfferNotReproduced;
    // Inlined here: formatString GOG 0x50c600 (the prompt, genrltxt line 733 with the combination's name, is built by the caller's ask callback)
    // ui only: normalDialog GOG 0x4f6570 - the question is shown by the caller's ask callback (the hero screen's, the meeting's)
    return 0;
}

}  // namespace h3::game
