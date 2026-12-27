#pragma once
// Adventure-map movement cost of a cell and the AI's terrain statistics: calcTerrainCost 0x4b14a0 (0x4b1570),
// NewmapCell::getSpecialTerrain 0x4fd470 (0x4fd190) and aiExamineMap 0x52bea0 (0x52bcf0), checked against the
// instructions (identical in both builds); the tables are the exe's (equal in both builds, checked by a diff test).
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/content/ids.h"
#include "h3/game/hero_state.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"

namespace h3::adv {

// Movement cost per terrain (0..8, 9 rock: 0) and Pathfinding level (0..3), then the road rows 10..12 (dirt 75, gravel
// 65, cobblestone 50): ENG 0x63e510, RUS 0x63d4f0. The original indexes it flat: level + 4·terrain.
constexpr int kTerrainCostRows = 13;
constexpr int kCostLevels = content::IdTraits<content::SecondarySkillLevel>::kOriginalCount;  // 4: none .. expert
extern const std::array<int32_t, kTerrainCostRows * kCostLevels> kTerrainCost;
// The cost row of each road type 0..3 (0x63e5e0 (0x63d5c0)): 0, 10, 11, 12.
constexpr int kRoadTypes = 4;  // none, dirt, gravel, cobblestone
extern const std::array<int32_t, kRoadTypes> kRoadCostRow;
// The flying / water-walking cost per spell level 0..3 (0x6778ac (0x6768cc)): 140, 140, 120, 100.
extern const std::array<int32_t, kCostLevels> kSpellMoveCost;
// The diagonal factor √2 as a float (0x63e5f0 (0x63d5d0)).
constexpr float kDiagonal = 1.41421354f;

// What getSpecialTerrain reads of a hero standing in a cell (game+0x21620 + i·0x492): isVisible (+0x06), the object
// type under it (+0x0C) and its "below" flag (+0x10).
struct HeroUnder {
    uint8_t visible = 0;
    int32_t objectTypeUnder = 0;
    uint8_t belowFlag = 0;
};

// NewmapCell::getSpecialTerrain GOG 0x4fce20: 0x21 for a garrison-like special case (a hero cell — type 0x22 with the
// entrance flag 0x1000 — whose hero is visible and stands on type 0x21 with its flag set, or a type 0x21 entrance cell,
// both only with cell subtype 1); otherwise the type of the last object drawn in the cell (drawing list from the end)
// whose map template type is a special ground (0x15 cursed ground, 0x2E magic plains, 0xDE..0xE5 except 0xE6, 0xE7);
// else 0. heroes: the 156 heroes' fields (only read for a hero cell). nullopt: a drawn object or template index past
// the lists, or a hero index past the heroes (the original reads past them).
std::optional<int32_t> SpecialTerrain(const map::MapCell& c, const map::MapObjects& s, const std::vector<HeroUnder>& heroes);

// calcTerrainCost(cell, flags, limit, level, useRoads, flyLevel, waterWalkLevel, nativeTerrain, sandAsDirt): the cost
// of entering the cell. Terrain = the cell's signed terrain byte (sand counts as dirt with sandAsDirt); with useRoads and
// a road, the road's row; the native terrain (unless the special ground is cursed ground) costs 100; favorable winds
// on water cost 2/3; on water waterWalkLevel ≥ 0 gives the spell cost; flyLevel ≥ 0 gives the flying cost (on a
// "can dig" land cell the smaller of that and the terrain cost). With flags bit 0, when limit is below the terrain's
// base cost or at least base·√2, the cost is multiplied by √2 (float, truncated). The tables are indexed unchecked: a
// terrain or Pathfinding level past the cost table, a road type past 0..3 or a spell level past 3 read the exe data
// around them (k's windows). nullopt: such a read without k or past the windows, or what SpecialTerrain does not
// reproduce.
std::optional<int32_t> CalcTerrainCost(const map::MapCell& c, uint32_t flags, int32_t limit, int32_t level, int32_t useRoads,
                                       int32_t flyLevel, int32_t waterWalkLevel, int32_t nativeTerrain, uint8_t sandAsDirt,
                                       const map::MapObjects& s, const std::vector<HeroUnder>& heroes,
                                       const game::HeroConstants* k = nullptr);

// aiExamineMap's statistics (globals 0x6818b0..0x6818d0 (0x6808b8..)): over the "can dig" (flag 0x40) non-rock cells,
// the share of cells whose cost at Pathfinding level k is above 100 (counted while level k is still slow, so
// rough[1] ≤ rough[0]), and the share of water cells. Doubles from x87 FILD/FDIV (0/0 gives NaN, as the original).
constexpr int kRoughLevels = 3;  // Pathfinding none, basic, advanced
struct AiTerrainStats {
    std::array<double, kRoughLevels> rough{};  // 0x6818b0
    double water = 0;               // 0x6818c8
};

// aiExamineMap: levels, then columns (x < mapWidth), then rows (y < mapHeight) — the global map size; the cells of the
// body. nullopt: what CalcTerrainCost does not reproduce, or a map size of 512 or more: the loop counters are
// type_point's signed 10-bit x and y (GOG 0x52ba31..0x52ba47: shl 6 / movsx / sar 6), so 511 + 1 wraps to -512, the
// loop never ends and reads cells before the array (GF-IO-22).
std::optional<AiTerrainStats> AiExamineMap(const map::MapBody& m, int32_t mapWidth, int32_t mapHeight, const map::MapObjects& s,
                                           const std::vector<HeroUnder>& heroes);

}  // namespace h3::adv
