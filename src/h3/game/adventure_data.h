#pragma once
// Adventure map data: creature banks and object types. Reference is ENG SoD 3.2 HD (RUS in parentheses), spec is
// re/notes/traits.md §7.1, §7.2.
#include <cstdint>
#include <string>
#include <vector>

#include "h3/game/game_ids.h"
#include "h3/res/exe_image.h"
#include "h3/res/text.h"

namespace h3::game {

constexpr int kCreatureBankCount = 11;
constexpr int kBankLevelCount = 4;      // CreatureBankSetup::states: crbanks.txt rows per bank
constexpr int kBankGuardTypes = 5;      // guard types per bank in the exe's list
constexpr int kBankArtifactSlots = 4;   // CreatureBankState::artifacts: by artifact class

// Bank state (0x60; +0x5f is not written).
struct CreatureBankState {
    int32_t guardType[kArmySlotCount] = {};   // +0x00 (armyGroup)
    int32_t guardCount[kArmySlotCount] = {};  // +0x1c
    int32_t resources[kResourceCount] = {};   // +0x38 <- atoi(cells 13..19)
    int32_t rewardType = 0;       // +0x54 reward creature from the exe; -1 if (char)atoi(cell 20) == 0
    uint8_t rewardCount = 0;      // +0x58 <- (char)atoi(cell 20)
    uint8_t chance = 0;           // +0x59 <- (char)atoi(cell 2) ("30%" -> 30)
    uint8_t upgradeChance = 0;    // +0x5a <- (char)atoi(cell 5)
    uint8_t artifacts[kBankArtifactSlots] = {};  // +0x5b..+0x5e <- (char)atoi(cells 22..25)
};

// H3CreatureBankSetup (0x190): VC6 std::string name + 4 states (levels).
struct CreatureBankSetup {
    std::string name;  // cell 0 of the first level's row
    CreatureBankState states[kBankLevelCount];
};

// Static exe lists: guard types — 5 x i32 per bank up to the first -1 (0x6702a0, RUS 0x66f2c0), reward creature —
// i32 per bank (0x67037c, RUS 0x66f39c).
struct CreatureBankExeData {
    uint32_t guardTypes = 0x6702a0;
    uint32_t rewardTypes = 0x67037c;
};

// initializeCreatureBankTraits 0x47a460 (0x47aae0), crbanks.txt, table 0x695088 (0x6940a8). Bank b, level l is
// row 2 + 4b + l. Per level: guards are reset (types -1, counts 0), types 0..4 come from the exe; count[0] <- cell 3;
// count[1..3] <- cells 6, 8, 10, and when 0 the corresponding type = -1. The original only checks "at least 13 rows"
// but reads up to row 45. false: fewer than 46 rows, a row with fewer than 26 cells (UB in the original) or no exe
// data.
bool LoadCreatureBankTable(const res::ExeImage& exe, const CreatureBankExeData& data, const res::TextTable& crbanks,
                           std::vector<CreatureBankSetup>& out);
// HD+'s and SoD_SP's rules for the Naga Bank over a read table (LoadCreatureBankTable's last step). The playable game reads the table once at
// start-up, before h3_mod.ini: it redoes this step on a copy of the table as read for each new game (app/new_game.cpp).
void ApplyNagaBankRules(std::vector<CreatureBankSetup>& table);

constexpr int kObjectTypeCount = 232;

// H3GlobalObjectSettings (0x10; +0x03 and +0x0d..+0x0f are not written).
struct ObjectTypeTraits {
    uint8_t cannotEnter = 0;   // +0x00
    uint8_t exitTop = 0;       // +0x01
    uint8_t canBeRemoved = 0;  // +0x02
    std::string name;          // +0x04 <- line i of objnames.txt
    int32_t id = 0;            // +0x08: i, then {type, value} pairs from the exe
    uint8_t decor = 0;         // +0x0c
};

// .rdata lists (ENG; RUS is 0x1020 lower): {type, value} pairs -> id; then type lists that set the field to 1.
struct ObjectTypeExeData {
    uint32_t idPairs = 0x63a6e4, idPairsEnd = 0x63a854;
    uint32_t decor = 0x63a854, decorEnd = 0x63a9d0;
    uint32_t canBeRemoved = 0x63a9d0, canBeRemovedEnd = 0x63aa58;
    uint32_t cannotEnter = 0x63aa58, cannotEnterEnd = 0x63ab00;
    uint32_t exitTop = 0x63ab00, exitTopEnd = 0x63aba8;
};

// InitializeAdvObjectTypeTraitsTable 0x41b6b0 (0x41b5c0), objnames.txt via GetText (H3TextFile, lines), table
// 0x6916e8 (0x690708). The original does not check the line count (reads 0..231); if the file is missing it throws
// TRuntimeError. Here: lines == nullptr means no file. false: no file, fewer than 232 lines, an invalid type in a list
// or no exe data; the fields from the exe are already filled by then (as in the original before reading the TXT).
bool LoadObjectTypeTable(const res::ExeImage& exe, const ObjectTypeExeData& data, const res::TextFile* objnames,
                         std::vector<ObjectTypeTraits>& out);

// Creatures of adventure-map dwellings (static data of the exe; checked against the image by a diff test):
// object type 17 by subtype — ENG 0x63d570 (RUS 0x63c550), 80 entries; object type 20 (four-creature dwellings) by
// subtype — ENG 0x677938 (RUS 0x676958), 2 × 4 entries. The original indexes both without bounds checks.
constexpr int kDwellingSubtypeCount = 80, kDwelling4SubtypeCount = 2;
extern const int32_t kDwellingCreatures[kDwellingSubtypeCount];
extern const int32_t kDwelling4Creatures[kDwelling4SubtypeCount][4];

}  // namespace h3::game
