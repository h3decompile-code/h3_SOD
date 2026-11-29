#pragma once
// Artifacts: the 144 x 0x20 table and the 19 x 8 body slots. Reference is ENG SoD 3.2 HD (RUS in parentheses), spec
// is re/notes/traits.md §2. Loading: InitializeArtifactTraitsTable 0x44ca20 (0x44d2d0) from artraits.txt and
// artslots.txt; table 0x693a58 (0x692a78), slots 0x694c58 (0x693c78). In the original, position masks and the parts of
// combination artifacts are set by static constructors 0x44c8d0 (0x44d180) and 0x44c630 (0x44cee0) via immediate code
// operands — here they are constants (kArtifactSlotMasks, kCombinationArtifacts), a diff test checks them against the
// image.
#include <cstdint>
#include <string>
#include <vector>

#include "h3/content/ids.h"
#include "h3/res/exe_image.h"
#include "h3/res/text.h"

namespace h3::game {

constexpr int kArtifactCount = 144;
constexpr int kArtifactSlotCount = 19;      // bits: 0 head ... 8 feet, 9..12 misc 1..4, 13..16 war machines,
                                            // 17 spellbook, 18 misc 5
constexpr int kArtifactPositionCount = 15;  // mask indices
constexpr int kCombinationArtifactCount = 12;
constexpr int kArtifactSetWords = (kArtifactCount + 31) / 32;  // 5: a bitset<144> of artifacts in u32 words

// Allowed slot sets for each artifact position (bitset<19> in one u32; position 0 has no slot).
extern const uint32_t kArtifactSlotMasks[kArtifactPositionCount];

// Combination artifact: id and parts (bitset<144> in five u32).
struct CombinationArtifact {
    int32_t id;
    uint32_t parts[kArtifactSetWords];
};
extern const CombinationArtifact kCombinationArtifacts[kCombinationArtifactCount];

// Tables from the exe's .rdata (ENG addresses; RUS: 0x63a920, 0x63a96c, 0x63a978).
struct ArtifactExeData {
    uint32_t slotBits = 0x63b940;      // 19 x i32: slot bit for cells 2..20 of artraits.txt
    uint32_t disabledList = 0x63b98c;  // 3 x i32: disabled artifacts
    uint32_t spellList = 0x63b998;     // 9 x i32: artifacts with the "grants spells" flag
};
constexpr int kDisabledArtifactCount = 3, kSpellArtifactCount = 9;  // the lists' lengths

// H3ArtifactSetup (0x20; +0x1e is padding).
struct ArtifactInfo {
    std::string name;           // +0x00 <- cell 0
    int32_t cost = 0;           // +0x04 <- atoi(cell 1); for a combination artifact, the sum of its parts' costs
    int32_t position = 0;       // +0x08: index in kArtifactSlotMasks, the first mask equal to the flags of cells 2..20
    int32_t artClass = 0;       // +0x0c: cell 21 'R' 16, 'J' 8, 'N' 4, 'T' 2, otherwise 1
    std::string description;    // +0x10 <- cell 22
    int32_t comboIndex = -1;    // +0x14: combination number (0..11) if the artifact itself is a combination
    int32_t partOfCombo = -1;   // +0x18: number of the combination it is a part of
    uint8_t disabled = 0;       // +0x1c
    uint8_t grantsSpells = 0;   // +0x1d
};

struct ArtifactSlot {
    std::string name;      // artslots.txt row
    int32_t position = 0;  // the first position whose mask contains this slot
};

// As 0x44ca20: artraits rows 2..145 -> artifacts 0..143 (at least 146 rows), then artslots rows 0..18
// (at least 19 rows). nullptr means no file. false: missing/short artraits (arts untouched), no matching mask or
// a row with fewer than 23 cells (UB in the original), no exe data; missing/short artslots — arts is already filled.
bool LoadArtifactTables(const res::ExeImage& exe, const ArtifactExeData& data, const res::TextTable* artraits,
                        const res::TextTable* artslots, std::vector<ArtifactInfo>& arts, std::vector<ArtifactSlot>& slots);
// The parts of LoadArtifactTables separately (the original frees artraits.txt before loading artslots.txt).
bool LoadArtifactTraits(const res::ExeImage& exe, const ArtifactExeData& data, const res::TextTable& artraits,
                        std::vector<ArtifactInfo>& arts);
bool LoadArtifactSlots(const res::TextTable& artslots, std::vector<ArtifactSlot>& slots);

}  // namespace h3::game
