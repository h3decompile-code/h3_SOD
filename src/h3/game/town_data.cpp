#include "h3/game/town_data.h"

#include "h3/core/crt.h"

namespace h3::game {

bool LoadBuildingCosts(const res::TextTable& building, BuildingCosts& out) {
    if (building.Rows() < 267) return false;
    // Inlined here: ResourceManager::GetSpreadsheet GOG 0x55c0a0 (building.txt is loaded by the caller, LoadTextTable, and passed in)
    BuildingCosts c;
    auto read = [&](size_t row, ResourceCost& r) {
        if (building.Columns(row) < kResourceCount) return false;
        for (int k = 0; k < kResourceCount; ++k) r.r[k] = Atoi(building.Cell(row, size_t(k)));
        return true;
    };
    for (int t = 0; t < kTownTypeCount; ++t)
        for (int k = 0; k < kSpecialBuildingCount; ++k)
            if (!read(size_t(4 + 11 * t + k), c.special[t][k])) return false;
    for (int k = 0; k < kGeneralBuildingCount; ++k)
        if (!read(size_t(104 + k), c.general[k])) return false;
    for (int t = 0; t < kTownTypeCount; ++t)
        for (int k = 0; k < kTownCreatureCount; ++k)
            if (!read(size_t(125 + 16 * t + k), c.dwelling[t][k])) return false;
    out = c;
    return true;
}

const int32_t kTownCreatures[kTownTypeCount][kTownCreatureCount] = {
    {0, 2, 4, 6, 8, 10, 12, 1, 3, 5, 7, 9, 11, 13},
    {14, 16, 18, 20, 22, 24, 26, 15, 17, 19, 21, 23, 25, 27},
    {28, 30, 32, 34, 36, 38, 40, 29, 31, 33, 35, 37, 39, 41},
    {42, 44, 46, 48, 50, 52, 54, 43, 45, 47, 49, 51, 53, 55},
    {56, 58, 60, 62, 64, 66, 68, 57, 59, 61, 63, 65, 67, 69},
    {70, 72, 74, 76, 78, 80, 82, 71, 73, 75, 77, 79, 81, 83},
    {84, 86, 88, 90, 92, 94, 96, 85, 87, 89, 91, 93, 95, 97},
    {98, 100, 104, 106, 102, 108, 110, 99, 101, 105, 107, 103, 109, 111},
    {118, 112, 115, 114, 113, 120, 130, 119, 127, 123, 129, 125, 121, 131}};

}  // namespace h3::game
