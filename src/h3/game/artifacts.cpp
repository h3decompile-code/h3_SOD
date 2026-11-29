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
// makeArtifactComponentMask GOG 0x44c830 (count, components...): the parts' bits of a combination artifact.
constexpr CombinationArtifact Combo(int32_t id, std::initializer_list<int> parts) {
    CombinationArtifact c{id, {}};
    for (int p : parts) c.parts[p / 32] |= 1u << (p % 32);
    return c;
}
}  // namespace

const CombinationArtifact kCombinationArtifacts[kCombinationArtifactCount] = {
    Combo(129, {36, 33, 35, 31, 32, 34}),
    Combo(130, {54, 55, 56}),
    Combo(131, {95, 96, 94}),
    Combo(132, {20, 8, 26, 14}),
    Combo(133, {118, 119, 120, 121, 122}),
    Combo(134, {37, 38, 39, 40, 41, 42, 43, 44, 45}),
    Combo(135, {24, 12, 30, 18}),
    Combo(136, {123, 71}),
    Combo(137, {60, 61, 62}),
    Combo(138, {73, 74, 75}),
    Combo(139, {76, 78, 77}),
    Combo(140, {111, 109, 110, 113}),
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
    int32_t disabled[3], spells[9];
    for (int k = 0; k < 3; ++k)
        if (!i32(data.disabledList + 4u * k, disabled[k]) || disabled[k] < 0 || disabled[k] >= kArtifactCount) return false;
    for (int k = 0; k < 9; ++k)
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

bool LoadArtifactTables(const res::ExeImage& exe, const ArtifactExeData& data, const res::TextTable* artraits,
                        const res::TextTable* artslots, std::vector<ArtifactInfo>& arts, std::vector<ArtifactSlot>& slots) {
    if (!artraits || !LoadArtifactTraits(exe, data, *artraits, arts)) return false;
    return artslots && LoadArtifactSlots(*artslots, slots);
}

}  // namespace h3::game
