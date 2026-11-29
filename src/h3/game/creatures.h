#pragma once
// Creature table (H3CreatureInformation, 150 entries of 0x74 bytes). Reference is ENG SoD 3.2 HD (RUS in
// parentheses): table 0x6703b8 (0x66f3d8; the pointer to it is 0x6747b0), loaded from crtraits.txt by
// InitializeCreatureTypeTraitsTable 0x47abc0 (0x47b240) -> initializeCreatureTypeTraits 0x47adb0 (0x47b430).
// Town, level, sound and DEF names, flags and the upper 16 bits of horde growth are static exe data; the rest comes
// from the TXT.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "h3/game/game_ids.h"
#include "h3/res/exe_image.h"
#include "h3/res/text.h"

namespace h3::game {

constexpr int kCreatureCount = 150;
constexpr uint32_t kCreatureTableEng = 0x6703b8;  // in _HD3_Data\Heroes3.exe
constexpr uint32_t kCreatureShooterFlag = 1u << 2;  // CreatureInfo::flags (H3CreatureInformation +0x10): a shooter

struct CreatureInfo {
    int32_t town = 0, level = 0;
    std::string soundName, defName;  // from the exe
    uint32_t flags = 0;
    std::string nameSingular, namePlural, description;  // from the TXT (cells 0, 1, 23)
    int32_t cost[kResourceCount] = {};  // wood, mercury, ore, sulfur, crystal, gems, gold (cells 2..8)
    int32_t fightValue = 0, aiValue = 0, grow = 0;
    int32_t hordeGrow = 0;          // the TXT gives only the low 16 bits (short write), the upper ones are from the exe
    int32_t hitPoints = 0, speed = 0, attack = 0, defence = 0, damageLow = 0, damageHigh = 0, shots = 0, spellCharges = 0;
    int32_t advMapLow = 0, advMapHigh = 0;
};

// The static part of the table from the exe (table address tableVa) and the TXT part from crtraits.txt, rows as in
// 0x47abc0: from row 2 in blocks of 14, 14, 14, 14, 14, 14, 14, 14, 6, 14, 13, 5 creatures, with 3 header rows
// between blocks. false: the table has fewer than 179 rows (the original refuses likewise), a needed row has fewer
// than 24 cells (UB in the original) or no exe data.
bool LoadCreatureTable(const res::ExeImage& exe, uint32_t tableVa, const res::TextTable& crtraits,
                       std::vector<CreatureInfo>& out);

// H3CreatureAnimation (0x54): initializeCreatureAnimationTraitsTable 0x50ca00 (0x50c6d0) ->
// initializeCreatureAnimationTraits 0x50cbf0 (0x50c8c0), cranim.txt, table 0x699930 (0x698958). Everything comes from
// the TXT; creature 149 has no entry (BSS zeros).
constexpr int kCreatureAnimationCount = 149;
struct CreatureAnimation {
    int16_t missileOffset[3][2] = {};  // +0x00 {x, y}: up-right, right, down-right <- (short)atoi(cells 4..9)
    float missileFrameAngles[12] = {};  // +0x0c <- (float)atof(cells 10..21)
    int32_t troopCountOffset = 0;       // +0x3c <- atoi(cell 22)
    int32_t attackClimaxFrame = 0;      // +0x40 <- atoi(cell 23)
    int32_t timeBetweenFidgets = 0;     // +0x44 <- _ftol(atof(cell 0) * 9000.0)
    int32_t walkAnimationTime = 0;      // +0x48 <- _ftol(atof(cell 1) * 500.0)
    int32_t attackAnimationTime = 0;    // +0x4c <- _ftol(atof(cell 2) * 500.0)
    int32_t flightAnimationDistance = 0;  // +0x50 <- _ftol(atof(cell 3) * 115.0)
};

// cranim.txt: blocks as for creatures, but the last one has 4 entries (14 x 8, 6, 14, 13, 4 = 149), the first row is
// 2, 3 rows between blocks, the last row is 183. The original requires at least 179 rows. false: fewer than 184 rows or
// a row with fewer than 24 cells (UB in the original).
bool LoadCreatureAnimationTable(const res::TextTable& cranim, std::vector<CreatureAnimation>& out);

}  // namespace h3::game
