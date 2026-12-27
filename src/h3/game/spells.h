#pragma once
// Spell table (H3Spell, 81 entries of 0x88). Reference is ENG SoD 3.2 HD (RUS in parentheses): table 0x6854a0
// (0x6844c0; pointer at 0x687fa8), loaded from sptraits.txt by InitializeSpellTraitsTable 0x59e390 (0x59e520) ->
// initializeSpellTraits 0x59e450 (0x59e5e0). Spec is re/notes/traits.md §3.
// (ResourceManager::GetSpreadsheet GOG 0x55c0a0 left out here: database.cpp's Traits loads sptraits.txt via res::LoadTextTable.)
#include <bitset>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "h3/game/game_ids.h"
#include "h3/res/exe_image.h"
#include "h3/res/text.h"

namespace h3::game {

constexpr int kSpellCount = 81;
constexpr int kHeroSpellCount = 70;  // spells 0..69: the ones a hero can know (bitset<70> in the original)
using SpellSet = std::bitset<kHeroSpellCount>;
constexpr int kSpellMasteryCount = content::IdTraits<content::SecondarySkillLevel>::kOriginalCount;  // 4: none..expert
// SpellInfo::school bits.
constexpr uint32_t kSpellSchoolAir = 1, kSpellSchoolFire = 2, kSpellSchoolWater = 4, kSpellSchoolEarth = 8;
constexpr uint32_t kSpellTableEng = 0x6854a0;  // in _HD3_Data\Heroes3.exe

// The exe data around the spell table (ENG 0x6854a0 - kSpellEdge .. table end + kSpellEdge): what the original reads
// when it indexes a record past its fields (SpellWord): rows -128..-1 before it and up to row 127 after it (a signed
// byte's rows: the pyramid's spell, BT-Q8-3).
constexpr uint32_t kSpellEdge = 0x4400;
// SpellInfo::textVa's stand-ins: spell i's text k at kSpellTextStandIn + i * 0x100 + k * 0x20 (a heap address of the
// process we do not run: positive, far above any cost, effect or level the reads compare it with).
constexpr uint32_t kSpellTextStandIn = 0x02f00000, kSpellTextStandInRecord = 0x100, kSpellTextStandInText = 0x20;
// The texts in a record: SpellInfo::textVa's order and their offsets.
constexpr int kSpellTextCount = 6, kSpellNameText = 0, kSpellShortNameText = 1, kSpellDescriptionText = 2;
constexpr int32_t kSpellNameTextField = 0x10, kSpellShortNameTextField = 0x14, kSpellDescriptionTextField = 0x78;
// The dwords there the game writes at run time (the probe of BT-Q8-3 in the difftest image after the game data is
// loaded, re/notes/fix-adv-rest.md): a word that overlaps them is unknown (SpellWord: nullopt). Offsets from the
// table's start, [first, end).
constexpr int64_t kSpellRunTimeWritten[][2] = {
    {-113 * 0x88 + 0x18, -113 * 0x88 + 0x38},  // eight doubles (a table the game fills)
    {96 * 0x88 + 0x54, 98 * 0x88 + 0x50},      // words of a table after the sound names
};
struct SpellTableEdges {
    std::vector<uint8_t> before;  // [table - kSpellEdge, table)
    std::vector<uint8_t> after;   // [table + 81 * 0x88, + kSpellEdge): the table's pointer, then the sound names
};

struct SpellInfo {
    int32_t target = 0;          // +0x00, from the exe
    std::string soundName;       // +0x04, from the exe
    uint32_t soundNameVa = 0;    // +0x04 as the exe holds it (the string's address)
    int32_t animation = 0;       // +0x08, from the exe
    uint32_t flags = 0;          // +0x0c, from the exe
    std::string name;            // +0x10 <- cell 0
    std::string shortName;       // +0x14 <- cell 1
    int32_t level = 0;           // +0x18 <- cell 2
    uint32_t school = 0;         // +0x1c: 8 earth (cell 3), 4 water (4), 2 fire (5), 1 air (6)
    int32_t cost[kSpellMasteryCount] = {};  // +0x20 per skill level <- cells 7..10
    int32_t power = 0;           // +0x30 <- cell 11
    int32_t effect[kSpellMasteryCount] = {};      // +0x34 <- cells 12..15
    int32_t chance[kTownTypeCount] = {};          // +0x44 per town <- cells 16..24
    int32_t aiValue[kSpellMasteryCount] = {};     // +0x68 <- cells 25..28
    std::string description[kSpellMasteryCount];  // +0x78 <- cells 29..32
    // The texts' addresses as the record holds them (+0x10, +0x14, +0x78..+0x84: the original's heap strings), for
    // the unchecked indexes that read them as numbers (SpellWord): stand-ins from LoadSpellTable (positive heap
    // addresses, kSpellTextStandIn), or the image's own (a diff test copies them).
    uint32_t textVa[kSpellTextCount] = {};
    std::shared_ptr<const SpellTableEdges> edges;  // LoadSpellTable's (shared by the records); null: not loaded
};

// pH3Spell[spell] read at a byte offset from the record's start, as the original's unchecked indexes read it: a
// mastery past 0..3 in m_manaCost[level] (+0x20 + 4 level), m_effect[level] (+0x34) or m_aiValue[level] (+0x68)
// lands in the record's next fields, in the next records, or in the exe data around the table. The texts at
// +0x10, +0x14, +0x78..+0x87 (heap pointers in the original) read as SpellInfo::textVa. nullopt past the edges, in a
// word the game writes at run time, or with no edges loaded.
std::optional<int32_t> SpellWord(const std::vector<SpellInfo>& spells, int32_t spell, int64_t offset);
// A host's source of the texts' addresses for SpellWord in place of SpellInfo::textVa: spell's text k (textVa's
// order), nullopt where unknown. A diff test reads its image's live table, whose heap pointers the original reads;
// null (the default): textVa.
using SpellTextSource = std::optional<uint32_t> (*)(int32_t spell, int text);
void SetSpellTextSource(SpellTextSource source);
inline std::optional<int32_t> SpellCostAt(const std::vector<SpellInfo>& spells, int32_t spell, int32_t level) {
    if (level >= 0 && level <= 3 && spell >= 0 && size_t(spell) < spells.size()) return spells[size_t(spell)].cost[level];
    return SpellWord(spells, spell, 0x20 + 4 * int64_t(level));
}
inline std::optional<int32_t> SpellEffectAt(const std::vector<SpellInfo>& spells, int32_t spell, int32_t level) {
    if (level >= 0 && level <= 3 && spell >= 0 && size_t(spell) < spells.size()) return spells[size_t(spell)].effect[level];
    return SpellWord(spells, spell, 0x34 + 4 * int64_t(level));
}
inline std::optional<int32_t> SpellAiValueAt(const std::vector<SpellInfo>& spells, int32_t spell, int32_t level) {
    if (level >= 0 && level <= 3 && spell >= 0 && size_t(spell) < spells.size()) return spells[size_t(spell)].aiValue[level];
    return SpellWord(spells, spell, 0x68 + 4 * int64_t(level));
}

// Static part from the exe (tableVa) and sptraits.txt: rows 5..14 -> 0..9 (adventure), 18..77 -> 10..69
// (combat), 81..91 -> 70..80 (creature abilities). A school flag is set if the cell's first byte is neither '\0'
// nor ' '. false: fewer than 92 rows (as in the original), a needed row with fewer than 33 cells (UB in the original)
// or no exe data.
bool LoadSpellTable(const res::ExeImage& exe, uint32_t tableVa, const res::TextTable& sptraits, std::vector<SpellInfo>& out);

// markArtifactSpells 0x4d95c0 (0x4d92d0): the spells an artifact grants. Tomes of Fire 86, Air 87, Water 88 and
// Earth 89 grant every spell of their school (school bit 2, 1, 4, 8), Sea Captain's Hat 123 the spells 0 and 1,
// Spellbinder's Hat 124 every level-5 spell, Armageddon's Blade 128 the spell 26, Titan's Thunder 135 the spell 57.
// Other artifacts grant nothing, and spell 57 is cleared for every artifact except 135. spells: at least 70 entries.
SpellSet ArtifactSpells(int artifact, const std::vector<SpellInfo>& spells);

}  // namespace h3::game
