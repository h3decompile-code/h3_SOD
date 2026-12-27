#pragma once
// Tables of heroes, hero classes and secondary skills. Reference is ENG SoD 3.2 HD (RUS in parentheses), spec is
// re/notes/traits.md (§4–§6). The game's loaders write into tables at fixed addresses; static fields come from the exe.
//  - skills: InitializeSSkillTraitsTable 0x4e6bc0 (0x4e68a0), sstraits.txt, table 0x698d88 (0x698020), 28 x 0x10;
//  - heroes: InitializeHeroTraitsTable 0x4e6850 (0x4e6530), hotraits.txt, table 0x679dd0 (0x678df0), 156 x 0x5c;
//  - classes: InitializeHeroClassTraitsTable 0x4e69d0 (0x4e66b0), hctraits.txt, table 0x67d868 (0x67c888), 18 x 0x40.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/game/game_ids.h"
#include "h3/res/exe_image.h"
#include "h3/res/text.h"

namespace h3::game {

constexpr int kSecondarySkillCount = 28;
constexpr int kHeroCount = 156;
constexpr int kHeroClassCount = 18;
constexpr int kHeroStartingSkills = 2;  // HeroInfo::skill: the secondary skills a hero starts with
constexpr int kHeroStartingStacks = 3;  // HeroInfo::armyType: the stacks a hero starts with
constexpr uint32_t kHeroTableEng = 0x679dd0;       // in _HD3_Data\Heroes3.exe
constexpr uint32_t kHeroClassTableEng = 0x67d868;

// H3SecondarySkillText: name and level descriptions (basic, advanced, expert) — all from the TXT.
struct SecondarySkillText {
    std::string name;
    std::string description[kSkillMasteryCount];
};

// sstraits.txt: rows 2..29 -> skills 0..27, cells 0..3. false: fewer than 30 rows (as in the original) or a needed
// row with fewer than 4 cells (UB in the original).
bool LoadSecondarySkillTable(const res::TextTable& sstraits, std::vector<SecondarySkillText>& out);

// H3HeroInfo (0x5c). Everything up to +0x3c comes from the exe, the name and troop counts from the TXT.
struct HeroInfo {
    int32_t female = 0;           // +0x00
    int32_t race = 0;             // +0x04
    int32_t heroClass = 0;        // +0x08
    int32_t skill[kHeroStartingSkills][2] = {};  // +0x0c {type, level} x 2
    uint8_t hasSpellbook = 0;     // +0x1c
    int32_t startingSpell = 0;    // +0x20, -1 means none
    int32_t armyType[kHeroStartingStacks] = {};  // +0x24
    std::string smallPortrait;    // +0x30
    std::string largePortrait;    // +0x34
    uint8_t roe = 0, expansion = 0, campaign = 0;  // +0x38..+0x3a
    int32_t unk3c = 0;            // +0x3c
    std::string name;             // +0x40 <- cell 0
    int32_t armyLow[kHeroStartingStacks] = {}, armyHigh[kHeroStartingStacks] = {};  // +0x44.. {min, max} pairs <- cells 1/2, 4/5, 7/8
};

// Static part from the exe (tableVa) and hotraits.txt: rows 2..157 -> heroes 0..155. Cells 3, 6, 9 (creature
// names) are not read. false: fewer than 158 rows, a row with fewer than 9 cells or no exe data.
bool LoadHeroTable(const res::ExeImage& exe, uint32_t tableVa, const res::TextTable& hotraits, std::vector<HeroInfo>& out);

// akHeroTraits' portrait names. The exe's table has 163 rows: the 156 heroes and 7 campaign portraits (156..162:
// HPL129Mk, HPL002Sh, HPL132Wl, HPL133Nc, HPL134Nc, HPL135Wi, HPL136Wi) that a hero's picture may name (campaign heroes,
// hacked maps); the screens read akHeroTraits[picture] for them.
constexpr int kHeroPortraitCount = 163;
struct HeroPortrait {
    std::string small, large;
};
bool LoadHeroPortraits(const res::ExeImage& exe, uint32_t tableVa, std::vector<HeroPortrait>& out);

// Portraits past akHeroTraits' 163 rows: a picture byte 163..255 of a hacked map or save. The original reads the name
// pointers (+0x30 small, +0x34 large) of row `picture` without a check (TCombatResultsWindow, the combat hero panel):
// rows 163..175 lie over akHeroClassTraits (18 x 0x40) as hctraits.txt fills it at the start (a class's name is a
// heap pointer to its text), then come the portrait name strings and the rest of herodefs' .data.
//  - Null: the dword is 0 (no name: the window draws no portrait);
//  - Name: a pointer into the image or to a class name; `name` is the text there (GetBitmap816 then looks it up);
//  - Fault: any other value - the original faults reading the name.
enum class PortraitKind : uint8_t { Name, Null, Fault };
struct PortraitRef {
    PortraitKind kind = PortraitKind::Fault;
    std::string name;
};
struct HeroPortraitPast {
    PortraitRef small, large;
};
constexpr int kHeroPortraitRowsWithPast = 256;

// Hero class (0x40, absent from H3API).
struct HeroClassInfo {
    int32_t town = 0;                // +0x00, from the exe
    std::string name;                // +0x04 <- cell 0
    float aggression = 0;            // +0x08 <- (float)atof(cell 1)
    uint8_t primaryStart[kPrimarySkillCount] = {};  // +0x0c <- (char)atoi(cells 2..5)
    uint8_t primaryLow[kPrimarySkillCount] = {};    // +0x10 primary skill chance at levels 2..9 <- cells 6..9
    uint8_t primaryHigh[kPrimarySkillCount] = {};   // +0x14 the same at levels 10+ <- cells 10..13
    uint8_t secondaryChance[kSecondarySkillCount] = {};  // +0x18 <- cells 14..41
    uint8_t tavernChance[kTownTypeCount] = {};      // +0x34 per town <- cells 42..50
};

// The byte at `offset` from g_heroClassTraits' start (GOG 0x67d868, 18 rows of 0x40) as the running image holds it
// (QR-F-8: akHeroClassTraits[class].m_gainSecondarySkillChance[skill] read unchecked, flat): a row's fields from the
// loaded table, its padding (+0x3d..+0x3f: 0), and past the 18 rows the exe's static data (HeroClassTailByte).
// nullopt: before the table, a byte of a row's m_name (a heap pointer), or memory not modelled.
std::optional<uint8_t> HeroClassTableByte(const std::vector<HeroClassInfo>& classes, int64_t offset);

// hctraits.txt: rows 2..19 -> classes 0..17. false: fewer than 20 rows, a row with fewer than 51 cells or no exe data.
bool LoadHeroClassTable(const res::ExeImage& exe, uint32_t tableVa, const res::TextTable& hctraits,
                        std::vector<HeroClassInfo>& out);

// A name pointer the original reads from the exe's static data at `va` (a row past a table's end; PortraitKind):
// Null for a 0 dword, Name for a pointer to read-only data or into the file's initialized data (the text there),
// Fault for .bss or memory outside the file (run-time bytes not modelled) and any other value.
PortraitRef StaticNameAt(const res::ExeImage& exe, uint32_t va);

// The portrait rows 163..255 (index picture - 163; see PortraitKind) from the exe file and the loaded class table.
// false: no class table.
bool ExtendPortraitsPastTable(const res::ExeImage& exe, uint32_t heroVa, uint32_t classVa,
                              const std::vector<HeroClassInfo>& classes, std::vector<HeroPortraitPast>& out);

// H3HeroSpecialty (0x28): initializeHeroSpecificAbilitiesTable 0x4d7410 (0x4d7120), HeroSpec.txt, table 0x678420
// (0x677440). Everything up to +0x1c comes from the exe; in the original the three texts are pointers straight into
// the table's cells, and the table stays in the resource cache (is not freed) — that is the caller's concern, here
// the strings are copied.
constexpr uint32_t kHeroSpecialtyTableEng = 0x678420;
struct HeroSpecialty {
    int32_t type = 0;          // +0x00
    int32_t bonusId = 0;       // +0x04
    int32_t attackBonus = 0, defenseBonus = 0, damageBonus = 0;  // +0x08..+0x10
    int32_t upgrade2 = 0, upgradeTo = 0;                         // +0x14, +0x18
    std::string shortName, fullName, description;               // +0x1c..+0x24 <- cells 0, 1, 2
    // Rows past the table (ExtendSpecialtiesPastTable): the dwords of +0x00..+0x18 the exe holds as a heap pointer
    // are unknown (bit k: the int32 at +4k; the value is then kUnknownSpecialtyDword); the short text (+0x1c) and the
    // description (+0x24) are what the original's char* there points to (QR1-T8, PortraitKind: a static PCX / DEF
    // name, a hero's name from HOTRAITS.TXT, or a fault); shortName / description stay empty.
    bool pastTable = false;
    uint8_t unknown = 0;
    PortraitRef shortPast, descriptionPast;
};

// Hero ids past the table (oor-recheck hero-ui, 2026-11-27). hero::load reads a hero's id as an unsigned byte, so a
// hex-edited save gives 156..255, and every g_heroSpecificAbilities[m_id] of the original reads 40 bytes past the
// table without a check: rows 156..164 are hero.cpp's .data after it (the two reference cells 0x679c80 / 0x679c84,
// the experience ladder, the school table, the DEF / PCX names), rows 165..255 lie over akHeroTraits' records 0..39
// (0x679dd0, 0x5c each) as the game holds them: the exe's bytes with the army counts from HOTRAITS.TXT and the name
// (+0x40) a heap pointer of the loaded text (never 0, never a small id).
constexpr int kSpecialtyRowsWithPast = 256;
constexpr int32_t kUnknownSpecialtyDword = 0x7fff0000;
// Appends rows 156..255 to `specialties` (156 rows) from the exe file and the loaded hero table. false: no exe data
// there (the rows stay out).
bool ExtendSpecialtiesPastTable(const res::ExeImage& exe, uint32_t specialtyVa, uint32_t heroVa,
                                const std::vector<HeroInfo>& heroes, std::vector<HeroSpecialty>& specialties);

// HeroSpec.txt: rows 2..157 -> heroes 0..155. false: fewer than 158 rows, a row with fewer than 3 cells or no exe data.
bool LoadHeroSpecialtyTable(const res::ExeImage& exe, uint32_t tableVa, const res::TextTable& herospec,
                            std::vector<HeroSpecialty>& out);

}  // namespace h3::game
