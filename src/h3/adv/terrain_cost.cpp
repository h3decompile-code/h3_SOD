#include "h3/adv/terrain_cost.h"

#include <cmath>

namespace h3::adv {

const std::array<int32_t, kTerrainCostRows * 4> kTerrainCost = {
    100, 100, 100, 100,  // dirt
    150, 125, 100, 100,  // sand
    100, 100, 100, 100,  // grass
    150, 125, 100, 100,  // snow
    175, 150, 125, 100,  // swamp
    125, 100, 100, 100,  // rough
    100, 100, 100, 100,  // subterranean
    100, 100, 100, 100,  // lava
    100, 100, 100, 100,  // water
    0,   0,   0,   0,    // rock
    75,  75,  75,  75,   // dirt road
    65,  65,  65,  65,   // gravel road
    50,  50,  50,  50};  // cobblestone road
const std::array<int32_t, 4> kRoadCostRow = {0, 10, 11, 12};
const std::array<int32_t, 4> kSpellMoveCost = {140, 140, 120, 100};

namespace {
// g_terrainCost[row][level], flat and unchecked: past the table k's window (from the exe).
std::optional<int32_t> CostAt(int32_t level, int32_t row, const game::HeroConstants* k) {
    const int64_t i = int64_t(level) + 4 * int64_t(row);
    if (i >= 0 && i < int64_t(kTerrainCost.size())) return kTerrainCost[size_t(i)];
    const int64_t w = i + game::HeroConstants::kTerrainCostWindow;
    if (!k || w < 0 || w >= int64_t(sizeof k->terrainCost / 4)) return std::nullopt;
    return k->terrainCost[size_t(w)];
}
// g_roadCostRow[road]: entry 52 of the terrain cost window.
std::optional<int32_t> RoadRow(int32_t road, const game::HeroConstants* k) {
    if (road >= 0 && road <= 3) return kRoadCostRow[size_t(road)];
    return CostAt(road, 13, k);
}
// g_masteryTerrainCost[mastery].
std::optional<int32_t> SpellMoveCost(int32_t mastery, const game::HeroConstants* k) {
    if (mastery >= 0 && mastery <= 3) return kSpellMoveCost[size_t(mastery)];
    if (!k || mastery < -128 || mastery > 127) return std::nullopt;
    return k->masteryMoveCost[mastery + 128];
}
}  // namespace

std::optional<int32_t> SpecialTerrain(const map::MapCell& c, const map::MapObjects& s, const std::vector<HeroUnder>& heroes) {
    if (c.objectType == 0x22 && (c.flags & 0x1000)) {
        if (c.setup == 0xFFFFFFFF || c.setup >= heroes.size()) return std::nullopt;  // NULL or past the heroes
        const HeroUnder& h = heroes[c.setup];
        if (h.visible != 0 && h.objectTypeUnder == 0x21 && h.belowFlag != 0 && c.objectSubtype == 1) return 0x21;
    }
    if (c.objectType == 0x21 && (c.flags & 0x1000) && c.objectSubtype == 1) return 0x21;
    for (size_t k = c.draws.size(); k-- > 0;) {
        const uint16_t object = c.draws[k].object;
        if (object >= s.objects.size()) return std::nullopt;
        const uint16_t t = s.objects[object].templateIndex;
        if (t >= s.templates.size()) return std::nullopt;
        const int32_t type = s.templates[t].type;
        switch (type) {
        case 0x15: case 0x2E: case 0xE3: case 0xE0: case 0xDE: case 0xE1: case 0xE4: case 0xE2: case 0xE7: case 0xE5:
            return type;
        default:
            break;
        }
    }
    return 0;
}

std::optional<int32_t> CalcTerrainCost(const map::MapCell& c, uint32_t flags, int32_t limit, int32_t level, int32_t useRoads,
                                       int32_t flyLevel, int32_t waterWalkLevel, int32_t nativeTerrain, uint8_t sandAsDirt,
                                       const map::MapObjects& s, const std::vector<HeroUnder>& heroes,
                                       const game::HeroConstants* k) {
    int32_t terrain = int8_t(c.terrain);
    const int32_t road = int8_t(c.road);
    if (sandAsDirt && terrain == 1) terrain = 0;
    const std::optional<int32_t> special = SpecialTerrain(c, s, heroes);
    if (!special) return std::nullopt;
    std::optional<int32_t> cost;
    if (road != 0 && useRoads != 0) {
        const std::optional<int32_t> row = RoadRow(road, k);
        if (!row) return std::nullopt;
        cost = CostAt(level, *row, k);
    } else if (terrain == nativeTerrain && *special != 0x15) {
        cost = 100;
    } else {
        cost = CostAt(level, terrain, k);
    }
    if (!cost) return std::nullopt;
    int32_t v = *cost;
    if (terrain == 8 && *special == 0xE1) v = v * 2 / 3;  // favorable winds
    if (waterWalkLevel >= 0 && terrain == 8) {
        const std::optional<int32_t> water = SpellMoveCost(waterWalkLevel, k);
        if (!water) return std::nullopt;
        v = *water;
    }
    if (flyLevel >= 0) {
        const std::optional<int32_t> flying = SpellMoveCost(flyLevel, k);
        if (!flying) return std::nullopt;
        const int32_t fly = *flying;
        v = ((c.flags & 0x40) && terrain != 8) ? (fly < v ? fly : v) : fly;
    }
    if (flags & 1) {
        const std::optional<int32_t> base = CostAt(level, terrain, k);
        if (!base) return std::nullopt;
        // limit < base, or base·√2 ≤ limit (floats; the product of two floats is exact in a double).
        if (limit < *base || double(float(*base)) * double(kDiagonal) <= double(float(limit)))
            // _ftol: a 64-bit fistp, the low word kept (a cost from past the tables can be huge).
            return int32_t(uint32_t(uint64_t(int64_t(std::trunc(double(float(v)) * double(kDiagonal))))));
    }
    return v;
}

std::optional<AiTerrainStats> AiExamineMap(const map::MapBody& m, int32_t mapWidth, int32_t mapHeight, const map::MapObjects& s,
                                           const std::vector<HeroUnder>& heroes) {
    int32_t count = 0, water = 0;
    std::array<int32_t, 3> rough{};
    const int levels = m.underground + 1;
    for (int z = 0; z < levels; ++z)
        for (int32_t x = 0; x < mapWidth; ++x)
            for (int32_t y = 0; y < mapHeight; ++y) {
                const size_t i = (size_t(z) * size_t(m.size) + size_t(y)) * size_t(m.size) + size_t(x);
                if (i >= m.cells.size()) return std::nullopt;
                const map::MapCell& c = m.cells[i];
                if (!(c.flags & 0x40) || c.terrain == 9) continue;
                ++count;
                if (c.terrain == 8) {
                    ++water;
                    continue;
                }
                for (int32_t level = 0; level < 3; ++level) {
                    const std::optional<int32_t> cost = CalcTerrainCost(c, 0, 9999, level, 0, -1, -1, -1, 0, s, heroes);
                    if (!cost) return std::nullopt;
                    if (*cost <= 100) break;
                    ++rough[size_t(level)];
                }
            }
    AiTerrainStats r;
    r.water = double(water) / double(count);
    for (size_t k = 0; k < 3; ++k) r.rough[k] = double(rough[k]) / double(count);
    return r;
}

}  // namespace h3::adv
