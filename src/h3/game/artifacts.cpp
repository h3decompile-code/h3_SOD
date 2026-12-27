#include "h3/game/artifacts.h"

#include <cstring>
#include <initializer_list>
#include <utility>

#include "h3/core/crt.h"

namespace h3::game {

// makeArtifactSlotMask GOG 0x44c720 (count, slots...): the static constructor's slot masks, folded into these constants
// (Diff_Traits compares them with the image's).
const uint32_t kArtifactSlotMasks[kArtifactPositionCount] = {
    0x00000,  // 0: no slot
    0x00001,  // 1: head
    0x00002,  // 2: shoulders
    0x00004,  // 3: neck
    0x00008,  // 4: right hand
    0x00010,  // 5: left hand
    0x00020,  // 6: torso
    0x000c0,  // 7: rings
    0x00100,  // 8: feet
    0x41e00,  // 9: misc 1..5
    0x02000,  // 10: ballista
    0x04000,  // 11: ammo cart
    0x08000,  // 12: first aid tent
    0x10000,  // 13: catapult
    0x20000,  // 14: spellbook
};

namespace {
using A = content::ArtifactId;
// makeArtifactComponentMask GOG 0x44c830 (count, components...): the parts' bits of a combination artifact.
constexpr CombinationArtifact Combo(A id, std::initializer_list<A> parts) {
    CombinationArtifact c{static_cast<int32_t>(id), {}};
    for (A part : parts) {
        const int p = static_cast<int>(part);
        c.parts[p / 32] |= 1u << (p % 32);
    }
    return c;
}
}  // namespace

const CombinationArtifact kCombinationArtifacts[kCombinationArtifactCount] = {
    Combo(A::AngelicAlliance, {A::HelmOfHeavenlyEnlightenment, A::CelestialNecklaceOfBliss, A::SwordOfJudgement,
                               A::ArmorOfWonder, A::SandalsOfTheSaint, A::LionsShieldOfCourage}),
    Combo(A::CloakOfTheUndeadKing, {A::AmuletOfTheUndertaker, A::VampiresCowl, A::DeadMansBoots}),
    Combo(A::ElixirOfLife, {A::RingOfLife, A::VialOfLifeblood, A::RingOfVitality}),
    Combo(A::ArmorOfTheDamned, {A::SkullHelmet, A::BlackshardOfTheDeadKnight, A::RibCage, A::ShieldOfTheYawningDead}),
    Combo(A::StatueOfLegion, {A::LegsOfLegion, A::LoinsOfLegion, A::TorsoOfLegion, A::ArmsOfLegion, A::HeadOfLegion}),
    Combo(A::PowerOfTheDragonFather,
          {A::QuietEyeOfTheDragon, A::RedDragonFlameTongue, A::DragonScaleShield, A::DragonScaleArmor,
           A::DragonboneGreaves, A::DragonWingTabard, A::NecklaceOfDragonteeth, A::CrownOfDragontooth,
           A::StillEyeOfTheDragon}),
    Combo(A::TitansThunder, {A::ThunderHelmet, A::TitansGladius, A::TitansCuirass, A::SentinelsShield}),
    Combo(A::AdmiralsHat, {A::SeaCaptainsHat, A::NecklaceOfOceanGuidance}),
    Combo(A::BowOfTheSharpshooter, {A::BowOfElvenCherrywood, A::BowstringOfTheUnicornsMane, A::AngelFeatherArrows}),
    Combo(A::WizardsWell, {A::CharmOfMana, A::TalismanOfMana, A::MysticOrbOfMana}),
    Combo(A::RingOfTheMagi, {A::CollarOfConjuring, A::CapeOfConjuring, A::RingOfConjuring}),
    Combo(A::Cornucopia, {A::EverpouringVialOfMercury, A::EverflowingCrystalCloak, A::RingOfInfiniteGems,
                          A::EversmokingRingOfSulfur}),
};

bool LoadArtifactTraits(const res::ExeImage& exe, const ArtifactExeData& data, const res::TextTable& traits,
                        std::vector<ArtifactInfo>& arts) {
    const res::TextTable* artraits = &traits;
    auto i32 = [&](uint32_t va, int32_t& v) {
        const uint8_t* p = exe.At(va, 4);
        if (p) std::memcpy(&v, p, 4);
        return p != nullptr;
    };
    int32_t slotBit[kArtifactSlotCount];
    for (int k = 0; k < kArtifactSlotCount; ++k)
        if (!i32(data.slotBits + 4u * k, slotBit[k]) || slotBit[k] < 0 || slotBit[k] >= kArtifactSlotCount) return false;

    // The original's check: ((end - begin) & ~3) >= 0x248, i.e. at least 146 rows.
    if (artraits->Rows() < 146) return false;
    std::vector<ArtifactInfo> table(kArtifactCount);
    for (int i = 0; i < kArtifactCount; ++i) {
        const size_t row = 2 + size_t(i);
        if (artraits->Columns(row) < 23) return false;
        auto cell = [&](size_t col) { return artraits->Cell(row, col); };
        ArtifactInfo& a = table[i];
        a.name = cell(0);
        a.description = cell(22);
        a.cost = Atoi(cell(1));
        uint32_t mask = 0;  // bitset<19>::set(bit, flag)
        for (int k = 0; k < kArtifactSlotCount; ++k) {
            const char c = cell(2 + k)[0];
            if (c != '\0' && c != ' ') mask |= 1u << slotBit[k];
            else mask &= ~(1u << slotBit[k]);
        }
        int pos = 0;  // the first equal mask; in the original the search is unbounded
        while (pos < kArtifactPositionCount && kArtifactSlotMasks[pos] != mask) ++pos;
        if (pos == kArtifactPositionCount) return false;
        a.position = pos;
        switch (cell(21)[0]) {
        case 'R': a.artClass = 16; break;
        case 'J': a.artClass = 8; break;
        case 'N': a.artClass = 4; break;
        case 'T': a.artClass = 2; break;
        default: a.artClass = 1; break;
        }
        a.disabled = 0;
        a.comboIndex = -1;
        a.partOfCombo = -1;
        a.grantsSpells = 0;
    }
    int32_t disabled[kDisabledArtifactCount], spells[kSpellArtifactCount];
    for (int k = 0; k < kDisabledArtifactCount; ++k)
        if (!i32(data.disabledList + 4u * k, disabled[k]) || disabled[k] < 0 || disabled[k] >= kArtifactCount) return false;
    for (int k = 0; k < kSpellArtifactCount; ++k)
        if (!i32(data.spellList + 4u * k, spells[k]) || spells[k] < 0 || spells[k] >= kArtifactCount) return false;
    for (int id : disabled) table[id].disabled = 1;
    for (int id : spells) table[id].grantsSpells = 1;
    // Combinations in order: combination cost = sum of the parts' current costs (in ascending part number order).
    for (int k = 0; k < kCombinationArtifactCount; ++k) {
        const CombinationArtifact& c = kCombinationArtifacts[k];
        ArtifactInfo& combo = table[c.id];
        combo.comboIndex = k;
        combo.cost = 0;
        for (int b = 0; b < kArtifactCount; ++b) {
            if (!(c.parts[b / 32] & (1u << (b % 32)))) continue;
            table[b].partOfCombo = k;
            combo.cost = int32_t(uint32_t(combo.cost) + uint32_t(table[b].cost));  // ADD i32 with overflow
        }
    }
    arts = std::move(table);
    return true;
}

bool LoadArtifactSlots(const res::TextTable& table, std::vector<ArtifactSlot>& slots) {
    const res::TextTable* artslots = &table;
    // Slots: at least 19 rows; the position is the first mask containing the slot bit.
    if (artslots->Rows() < 19) return false;
    std::vector<ArtifactSlot> s(kArtifactSlotCount);
    for (int i = 0; i < kArtifactSlotCount; ++i) {
        if (artslots->Columns(size_t(i)) < 1) return false;
        s[i].name = artslots->Cell(size_t(i), 0);
        int pos = 0;
        while (pos < kArtifactPositionCount && !(kArtifactSlotMasks[pos] & (1u << i))) ++pos;
        if (pos == kArtifactPositionCount) return false;
        s[i].position = pos;
    }
    slots = std::move(s);
    return true;
}

// InitializeArtifactTraitsTable GOG 0x44cd50 with the spreadsheets loaded by the caller (game database: Traits ->
// LoadTextTable for artraits.txt, freed, then artslots.txt; a missing file is a null table here):
// not ported here: ResourceManager::GetSpreadsheet GOG 0x55c0a0 (the caller loads both tables).
bool LoadArtifactTables(const res::ExeImage& exe, const ArtifactExeData& data, const res::TextTable* artraits,
                        const res::TextTable* artslots, std::vector<ArtifactInfo>& arts, std::vector<ArtifactSlot>& slots) {
    if (!artraits || !LoadArtifactTraits(exe, data, *artraits, arts)) return false;
    return artslots && LoadArtifactSlots(*artslots, slots);
}

}  // namespace h3::game
