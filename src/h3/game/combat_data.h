#pragma once
// Combat tables: town walls (H3WallSection) and ballistics with movement. Reference is ENG SoD 3.2 HD (RUS in
// parentheses), spec is re/notes/traits.md §7.3, §7.5.
// not called here: ResourceManager::GetSpreadsheet GOG 0x55c0a0 — the caller (game/database.cpp Traits / HeldTraits:
// res::LoadTextTable) loads walls.txt, ballist.txt and movement.txt and passes the tables in.
#include <cstdint>
#include <string>
#include <vector>

#include "h3/res/exe_image.h"
#include "h3/res/text.h"

namespace h3::game {

constexpr int kWallTownCount = 9;
constexpr int kWallSectionsPerTown = 18;
constexpr int kWallImageCount = 5;  // WallSection::images
constexpr uint32_t kWallTableEng = 0x66d848;  // 162 x 0x24

// H3WallSection (0x24): combatManager::loadWallTraitsTable 0x462570 (0x462b20), walls.txt, table 0x66d848
// (0x66c868). Coordinates, hex and five image names come from the exe; in the original the name is a pointer straight
// into cell 0, and on success the table stays in the resource cache (is not freed) — that is the caller's concern,
// here the string is copied.
struct WallSection {
    int16_t x = 0, y = 0;        // +0x00, +0x02
    int16_t hex = 0;             // +0x04, -1 means none
    std::string images[kWallImageCount];  // +0x08
    std::string name;            // +0x1c <- cell 0
    int16_t hitPoints = 0;       // +0x20 <- (short)atoi(cell 1)
};

// walls.txt: town t = 0..8, section k = 0..17 -> row 3 + 20t + k. The original requires at least 179 rows but
// reads up to row 180 (181 are needed). false: fewer than 181 rows, a row with fewer than 2 cells or no exe data.
bool LoadWallTable(const res::ExeImage& exe, uint32_t tableVa, const res::TextTable& walls, std::vector<WallSection>& out);

// initializeBallisticsTable 0x4d74b0 (0x4d71c0): ballist.txt first, then movement.txt. If ballist.txt has fewer than
// 6 rows — false; if movement.txt is missing or has fewer than 23 rows — false, but ballistics are already written.
// Ballistics: 4 skill levels of 8 bytes at 0x698aa8 (0x697ac8) <- (char)atoi(cells 2..9) of rows 2..5 ("5%" -> 5).
struct BallisticsLevel {
    uint8_t keep = 0, tower = 0, gate = 0, wall = 0;  // hit chance, %
    uint8_t shots = 0;
    uint8_t noDamage = 0, oneDamage = 0, twoDamage = 0;  // %
};
constexpr int kBallisticsLevelCount = 4;  // none, basic, advanced, expert
// false: fewer than 6 rows or a row with fewer than 10 cells (UB in the original).
bool LoadBallisticsTable(const res::TextTable& ballist, std::vector<BallisticsLevel>& out);

// Movement (movement.txt, at least 23 rows):
//  land[21]  <- cell 1 of rows 2..22 (movement points by the speed of the slowest creature) -> 0x698ae8 (0x697b08);
//  sea[4]    <- cell 3 of rows 2..5 (by navigation level) -> 0x698b3c (0x697b5c);
//  bonus[6]  <- cell 5 of rows 2..7 (items and buildings, file order) -> 0x698b4c, 0x698b50, 0x698b54, 0x698b58,
//               0x698ae4, 0x698b5c (RUS 0x697b6c, 0x697b70, 0x697b74, 0x697b78, 0x697b04, 0x697b7c).
constexpr int kLandMoveRows = 21, kSeaMoveRows = 4, kMoveBonusRows = 6;
struct MovementTable {
    int32_t land[kLandMoveRows] = {};
    int32_t sea[kSeaMoveRows] = {};
    int32_t bonus[kMoveBonusRows] = {};
};
// false: fewer than 23 rows or a row being read lacks cells (UB in the original).
bool LoadMovementTable(const res::TextTable& movement, MovementTable& out);

}  // namespace h3::game
