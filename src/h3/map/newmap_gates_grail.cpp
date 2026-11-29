#include "h3/map/newmap_gates_grail.h"

#include <cmath>

#include "h3/map/map_ids.h"

namespace h3::map {

namespace {

using O = content::ObjectType;
using content::Raw;

constexpr int32_t kBoat = Raw(O::Boat), kHero = Raw(O::Hero), kGrail = Raw(O::Grail), kHole = Raw(O::Hole);
constexpr int32_t kWater = kTerrainWater, kRock = kTerrainRock;

// (short)(word << 6) >> 6: the 10-bit signed coordinate in the low bits of a word.
int32_t Signed10(uint32_t word) { return int16_t(uint16_t(word << 6)) >> 6; }

}  // namespace

int MatchUndergroundGates(UndergroundGates& g) {
    const size_t n = g.positions.size();
    if (g.exits.size() < n) return kNotReproduced;
    // [EBP-0x8]: the best distance, not reset between gates (the first candidate is taken because best < 0).
    int32_t bestDistance = 0;
    for (size_t k = 1; k < n; ++k) {  // [EBP-0xc]: k; gate i = k − 1 (the unsigned compare k < size)
        const size_t i = k - 1;
        if (g.exits[i] >= 0) continue;
        const uint32_t pi = g.positions[i];
        int32_t best = -1;
        for (size_t j = k; j < n; ++j) {
            if (g.exits[j] >= 0) continue;
            const uint32_t pj = g.positions[j];
            if (((pi >> 16 ^ pj >> 16) & 0x3c00) == 0) continue;  // the same level
            const int32_t dx = Signed10(pi) - Signed10(pj);
            const int32_t dy = Signed10(pi >> 16) - Signed10(pj >> 16);
            // sqrt 0x618154 (0x6171f4) of the FILD'd sum, then _ftol 0x617f94 (0x617034): truncation.
            const int32_t d = int32_t(std::sqrt(double(dx * dx + dy * dy)));
            if (best < 0 || d < bestDistance) {
                best = int32_t(j);
                bestDistance = d;
            }
        }
        if (best < 0) continue;
        g.exits[i] = best;
        g.exits[size_t(best)] = int32_t(i);
    }
    return 0;
}

int IsDiggable(const MapCell& c, const DigContext& ctx) {
    if (c.terrain == kWater || c.terrain == kRock || !(c.flags & kCellCanDig)) return 0;
    int32_t type = c.objectType;
    if (type == kHero) {
        const int32_t hero = int32_t(c.setup);
        if (hero < 0 || !ctx.heroes || size_t(hero) >= ctx.heroes->size()) return kNotReproduced;  // −1: NULL
        const game::HeroState& h = (*ctx.heroes)[size_t(hero)];
        type = h.isVisible ? h.objectTypeUnder : 0;
    } else if (type == kBoat) {
        const int32_t boat = int32_t(c.setup);
        if (boat < 0 || !ctx.objects || size_t(boat) >= ctx.objects->boats.size()) return kNotReproduced;
        const Boat& b = ctx.objects->boats[size_t(boat)];
        type = b.obscuring ? b.cellObjectType : 0;
    }
    if (type == kCoastObject) {
        for (const ObjectDraw& d : c.draws) {
            if (!ctx.objects || d.object >= ctx.objects->objects.size()) return kNotReproduced;
            const uint16_t t = ctx.objects->objects[d.object].templateIndex;
            if (t >= ctx.objects->templates.size()) return kNotReproduced;
            if (ctx.objects->templates[t].type == kHole) return 0;
        }
        return 1;
    }
    return type == kGrail || type == 0 ? 1 : 0;
}

GrailState GrailAfterLoad(const Grail& g) {
    GrailState s;
    if (g.set) {
        s.x = int16_t(g.x);
        s.y = int16_t(g.y);
        s.z = g.z;
        s.radius = g.radius;
    }
    return s;
}

int RandomizeHolyGrail(GrailState& g, const GrailContext& ctx, Random& rng) {
    const MapBody& m = *ctx.body;
    const int32_t levels = int32_t(m.underground) + 1;
    if (g.x != -1) {  // the word compared with 0xFFFF
        if (g.radius == 0) {
            g.present = 1;
            return 0;
        }
    } else {
        if (ctx.obeliskCount <= 0) return 0;
        g.x = int16_t(ctx.mapWidth / 2);  // CDQ, SUB, SAR: rounds towards zero
        g.y = int16_t(ctx.mapHeight / 2);
        g.z = uint8_t(rng.Range(1, levels) - 1);
        g.radius = 0x7F;
    }
    const int32_t r = g.radius;
    int32_t xMin = g.x - r, xMax = g.x + r, yMin = g.y - r, yMax = g.y + r;
    if (xMin < 10) xMin = 10;
    if (xMax > ctx.mapWidth - 10) xMax = ctx.mapWidth - 10;
    if (yMin < 9) yMin = 9;
    if (yMax > ctx.mapWidth - 9) yMax = ctx.mapWidth - 9;  // the width again

    // ((z·size + y)·size + x), as the original's 32-bit arithmetic; outside the cell array: not reproduced.
    int bad = 0;
    auto diggable = [&](int32_t x, int32_t y) -> bool {
        const int64_t index = (int64_t(uint32_t(g.z)) * m.size + y) * m.size + x;
        if (index < 0 || index >= int64_t(m.cells.size())) {
            bad = 1;
            return false;
        }
        const int d = IsDiggable(m.cells[size_t(index)], ctx.dig);
        if (d == kNotReproduced) bad = 1;
        return d == 1;
    };

    int32_t count = 0;  // [EBP-0x4]: not reset when the level flips (it is 0 then)
    for (int32_t tries = 0; tries < levels;) {
        for (int32_t x = xMin; x <= xMax; ++x)
            for (int32_t y = yMin; y <= yMax; ++y) {
                if (diggable(x, y)) ++count;
                if (bad) return kNotReproduced;
            }
        if (count > 0) break;
        g.z = uint8_t(1 - g.z);
        ++tries;
    }
    const int32_t pick = rng.Range(0, count - 1);
    int32_t k = 0;
    for (int32_t x = xMin; x <= xMax; ++x)
        for (int32_t y = yMin; y <= yMax; ++y) {
            const bool d = diggable(x, y);
            if (bad) return kNotReproduced;
            if (!d) continue;
            if (k == pick) {
                g.x = int16_t(x);
                g.y = int16_t(y);
                g.present = 1;
                return 0;
            }
            ++k;
        }
    return 0;
}

}  // namespace h3::map
