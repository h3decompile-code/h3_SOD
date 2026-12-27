// The generator's zone connections and the obstacle layout around them: carved paths, zone borders, water zone
// islands, connection cost floods, ground crossings with guards and border guards, shipyards, subterranean gates,
// monoliths, junction zones, the underground's rock. Reference: GOG HEROES3.EXE (homm3-decomp src/rmg.cpp).
#include <algorithm>
#include <list>
#include <queue>

#include "h3/rmg/generator.h"
#include "h3/rmg/rmg_ids.h"

namespace h3::rmg {

namespace {

using O = content::ObjectType;
constexpr int32_t kTerrainSnow = kRmgTerrainSnow, kTerrainWater = kRmgTerrainWater, kTerrainRock = kRmgTerrainRock;
constexpr int32_t kObjBorderGuard = content::Raw(O::BorderGuard), kObjBorderTent = content::Raw(O::Keymaster),
                  kObjLithOneWayEntrance = content::Raw(O::MonolithOneWayEntrance),
                  kObjLithOneWayExit = content::Raw(O::MonolithOneWayExit),
                  kObjLithTwoWay = content::Raw(O::MonolithTwoWay), kObjMonster = content::Raw(O::Monster),
                  kObjShipyard = content::Raw(O::Shipyard), kObjUndergroundGate = content::Raw(O::SubterraneanGate);
constexpr int32_t kMinimumGuardValue = 2000;  // weaker guards are not placed (RMG_MINIMUM_GUARD_VALUE)
constexpr int32_t kDispositionHostile = 3;    // a monster's disposition (.h3m: 0 compliant .. 4 savage)
// The noise region's corners, by their bounds corner (ERmgNoiseCorner).
constexpr int kCornerMinXMinY = 0, kCornerMinXMaxY = 1, kCornerMaxXMinY = 2, kCornerMaxXMaxY = 3, kCornerCount = 4;
constexpr int kShipyardWaterOffsetCount = 4;

// g_rmgShipyardWaterOffsets 0x69ce00.
const int32_t kShipyardWaterOffsets[kShipyardWaterOffsetCount][2] = {{-3, 0}, {1, 0}, {-3, 1}, {1, 1}};

MapPosition Step(const MapPosition& p, int32_t d) {
    return {p.x + kRmgDirections[d][0], p.y + kRmgDirections[d][1], p.z};
}

const ZoneConnection* FindConnectionConst(const TemplateZone& zone, int32_t destination) {
    for (const ZoneConnection& c : zone.connections)
        if (c.destination->zoneIndex == destination) return &c;
    return nullptr;
}

ZoneConnection* FindConnection(TemplateZone& zone, int32_t destination) {
    for (ZoneConnection& c : zone.connections)
        if (c.destination->zoneIndex == destination) return &c;
    return nullptr;
}

// TRmgNoiseRegion (0x24) and its midpoints (0x10).
struct NoiseRegion {
    ZoneBounds bounds;
    int32_t corners[kCornerCount];
    int32_t variation;
};
struct NoiseMidpoints {
    int32_t minYValue, minXValue, maxYValue, maxXValue;
};

// subdivideRmgNoiseRegion 0x53e9e0.
void SubdivideNoiseRegion(std::vector<NoiseRegion>& pending, const NoiseRegion& region, const NoiseMidpoints& m,
                          int32_t center) {
    const int32_t middleY = (region.bounds.minimumY + region.bounds.maximumY) / 2;
    const int32_t middleX = (region.bounds.minimumX + region.bounds.maximumX) / 2;
    auto push = [&](const NoiseRegion& part) {
        if (part.bounds.minimumX != part.bounds.maximumX && part.bounds.minimumY != part.bounds.maximumY)
            pending.push_back(part);
    };
    NoiseRegion part = region;
    part.bounds.minimumX = middleX, part.bounds.minimumY = middleY;
    part.corners[kCornerMinXMinY] = center, part.corners[kCornerMinXMaxY] = m.maxYValue,
    part.corners[kCornerMaxXMinY] = m.maxXValue;
    push(part);
    part = region;
    part.bounds.minimumX = middleX, part.bounds.maximumY = middleY;
    part.corners[kCornerMinXMinY] = m.minYValue, part.corners[kCornerMinXMaxY] = center,
    part.corners[kCornerMaxXMaxY] = m.maxXValue;
    push(part);
    part = region;
    part.bounds.maximumX = middleX, part.bounds.minimumY = middleY;
    part.corners[kCornerMinXMinY] = m.minXValue, part.corners[kCornerMaxXMinY] = center,
    part.corners[kCornerMaxXMaxY] = m.maxYValue;
    push(part);
    part = region;
    part.bounds.maximumX = middleX, part.bounds.maximumY = middleY;
    part.corners[kCornerMinXMaxY] = m.minXValue, part.corners[kCornerMaxXMinY] = m.minYValue,
    part.corners[kCornerMaxXMaxY] = center;
    push(part);
}

// generateRmgIslandMask 0x53ed00 (raster rows are the noise's X).
void GenerateIslandMask(uint8_t* mask, int32_t width, int32_t height, Random& rng) {
    std::vector<NoiseRegion> patches;
    NoiseRegion patch{{0, 0, height, width}, {0, 0, 0, 0}, (height + width) / 4 + 1};
    NoiseMidpoints edges{0, 0, 0, 0};
    SubdivideNoiseRegion(patches, patch, edges, patch.variation / 2);
    while (!patches.empty()) {
        patch = patches.back();
        patches.pop_back();
        const ZoneBounds& b = patch.bounds;
        if (b.maximumY == b.minimumY + 1 && b.maximumX == b.minimumX + 1) {
            if (b.minimumX < 0 || b.minimumX >= height || b.minimumY < 0 || b.minimumY >= width) continue;
            patch.corners[kCornerMinXMinY] = std::min(std::max(patch.corners[kCornerMinXMinY], 0), 255);
            mask[b.minimumX * width + b.minimumY] = uint8_t(patch.corners[kCornerMinXMinY]);
            continue;
        }
        if (b.maximumX < 0 || b.maximumY < 0 || b.minimumX >= height || b.minimumY >= width) continue;
        edges.minXValue = (patch.corners[kCornerMinXMaxY] + patch.corners[kCornerMinXMinY]) / 2;
        edges.minYValue = (patch.corners[kCornerMaxXMinY] + patch.corners[kCornerMinXMinY]) / 2;
        edges.maxXValue = (patch.corners[kCornerMaxXMaxY] + patch.corners[kCornerMaxXMinY]) / 2;
        edges.maxYValue = (patch.corners[kCornerMaxXMaxY] + patch.corners[kCornerMinXMaxY]) / 2;
        int32_t center = (patch.corners[kCornerMaxXMaxY] + patch.corners[kCornerMaxXMinY] +
                          patch.corners[kCornerMinXMaxY] + patch.corners[kCornerMinXMinY]) /
                         kCornerCount;
        const int32_t range = patch.variation;
        if (range > 1) {
            edges.minXValue += rng.Next() % range - range / 2;
            edges.minYValue += rng.Next() % range - range / 2;
            edges.maxXValue += rng.Next() % range - range / 2;
            edges.maxYValue += rng.Next() % range - range / 2;
            center += rng.Next() % range - range / 2;
        }
        patch.variation = (range - 1) / 2 + 1;
        SubdivideNoiseRegion(patches, patch, edges, center);
    }
}

}  // namespace

void IslandMask(uint8_t* mask, int32_t width, int32_t height, Random& rng) { GenerateIslandMask(mask, width, height, rng); }

// getRmgGuardValue 0x545e00 with g_rmgGuardThresholdLow/High 0x6823f0/0x682408, g_rmgGuardScaleLow/High
// 0x682420/0x682438.
int32_t RmgGuardValue(int32_t value, int32_t strength) {
    static const int32_t kThresholdLow[kRmgGuardStrengthCount] = {50000, 2500, 1500, 1000, 500, 0};
    static const int32_t kThresholdHigh[kRmgGuardStrengthCount] = {50000, 7500, 7500, 7500, 5000, 5000};
    static const int32_t kScaleLow[kRmgGuardStrengthCount] = {0, 2, 3, 4, 6, 6};
    static const int32_t kScaleHigh[kRmgGuardStrengthCount] = {0, 2, 3, 4, 4, 6};
    if (uint32_t(strength) >= uint32_t(kRmgGuardStrengthCount)) throw NotReproduced{"guard strength"};
    int32_t guardValue = 0;
    if (value > kThresholdLow[strength]) guardValue = (value - kThresholdLow[strength]) * kScaleLow[strength] / 4;
    if (value > kThresholdHigh[strength]) guardValue += (value - kThresholdHigh[strength]) * kScaleHigh[strength] / 4;
    if (guardValue < kMinimumGuardValue) return 0;
    return guardValue;
}

void Generator::CarveBranchingPaths() {
    for (MapCell& c : cells) {
        if (c.objects.empty()) {
            if (!c.connectionPresent) c.pathClearance = false, c.obstacleFill = true;
        } else if (!c.connectionPresent) {
            c.obstacleFill = false, c.pathClearance = true;
        }
    }
    for (int32_t level = 0; level < levels; ++level) {
        Point first, last;
        switch (rng.Next() % 4) {
        case 0:
            first = {0, 0}, last = {width - 1, height - 1};
            break;
        case 1:
            first = {width / 2, 0}, last = {first.x, height - 1};
            break;
        case 2:
            first = {width - 1, 0}, last = {0, height - 1};
            break;
        case 3:
            first = {0, height / 2}, last = {width - 1, first.y};
            break;
        }
        std::vector<Point> pending;
        std::queue<Point, std::list<Point>> branches;
        pending.push_back(first);
        pending.push_back(last);
        while (!pending.empty()) {
            while (!pending.empty()) {
                last = pending.back();
                pending.pop_back();
                first = pending.back();
                pending.pop_back();
                Point middle{(first.x + last.x + 1) / 2, (first.y + last.y + 1) / 2};
                if (middle != first && middle != last) {
                    const Point delta{last.x - first.x, last.y - first.y};
                    const Point perpendicular{-delta.y, delta.x};
                    const int32_t length = VectorLength(perpendicular.x, perpendicular.y);
                    if (length > 1) {
                        const int32_t displacement = rng.Next() % length - length / 2;
                        middle.x += perpendicular.x * displacement / length;
                        middle.y += perpendicular.y * displacement / length;
                    }
                    pending.push_back(last);
                    pending.push_back(middle);
                    pending.push_back(middle);
                    pending.push_back(first);
                    if (length >= 8 && Contains(middle)) {
                        first = {middle.x + perpendicular.x, middle.y + perpendicular.y};
                        branches.push(middle);
                        branches.push(first);
                        first = {middle.x - perpendicular.x, middle.y - perpendicular.y};
                        branches.push(middle);
                        branches.push(first);
                    }
                } else if (Contains(first)) {
                    OpenPathPatch(first.x, first.y, level);
                }
            }
            while (!branches.empty() && pending.empty()) {
                first = branches.front();
                branches.pop();
                last = branches.front();
                branches.pop();
                last = TraceBranchEnd(first, last, level);
                const int32_t dx = last.x - first.x, dy = last.y - first.y;
                if (dx * dx + dy * dy >= 25) {
                    pending.push_back(last);
                    pending.push_back(first);
                }
            }
        }
    }
    MapPosition p;
    for (p.z = 0; p.z < levels; ++p.z)
        for (p.y = 0; p.y < height; ++p.y)
            for (p.x = 0; p.x < width; ++p.x) {
                MapCell& c = Item(p);
                if (c.terrain == kTerrainWater || c.terrain == kTerrainRock)
                    if (!c.connectionPresent) c.obstacleFill = false, c.pathClearance = true;
                if (c.obstacleFill) MarkObstacleFillPatch(p);
            }
}

void Generator::MarkZoneBoundaryObstacles() {
    MapPosition p, n;
    for (p.z = 0; p.z < levels; ++p.z)
        for (p.y = 0; p.y < height; ++p.y)
            for (p.x = 0; p.x < width; ++p.x) {
                MapCell& current = Item(p);
                const int32_t zoneIndex = current.zone;
                if (zoneIndex < 0 || current.terrain == kTerrainWater) continue;
                ZoneBounds b{std::max(p.x - 1, 0), std::max(p.y - 1, 0), std::min(p.x + 2, width),
                             std::min(p.y + 2, height)};
                Zone& zone = ZoneAt(zoneIndex);
                bool found = false;
                n.z = p.z;
                for (n.y = b.minimumY; n.y < b.maximumY; ++n.y)
                    for (n.x = b.minimumX; n.x < b.maximumX; ++n.x) {
                        const MapCell& c = Item(n);
                        const int32_t other = c.zone;
                        if (other < 0) {
                            if (c.terrain == kTerrainWater) found = true;
                        } else if (other != zoneIndex) {
                            const ZoneConnection* connection = FindConnectionConst(*zone.templateZone, other);
                            if (!connection || p.z == 1) found = true;
                            if (connection && !connection->unguarded) found = true;
                        }
                    }
                if (!found) continue;
                current.SetObstacleFill(true);
                b = {std::max(p.x, 0), std::max(p.y, 0), std::min(p.x + 1, width), std::min(p.y + 1, height)};
                for (n.y = b.minimumY; n.y < b.maximumY; ++n.y)
                    for (n.x = b.minimumX; n.x < b.maximumX; ++n.x) {
                        MapCell& c = Item(n);
                        if (c.terrain != kTerrainWater && c.objects.empty()) c.SetObstacleFill(true);
                    }
                b = {std::max(p.x - 1, 0), std::max(p.y - 1, 0), std::min(p.x + 2, width), std::min(p.y + 2, height)};
                for (n.y = b.minimumY; n.y < b.maximumY; ++n.y)
                    for (n.x = b.minimumX; n.x < b.maximumX; ++n.x) {
                        MapCell& c = Item(n);
                        if (c.objects.empty()) c.SetPathClearance(false);
                    }
            }
    Advance(1600);
}

void Generator::CreateWaterZoneIsland(const ZoneBounds& bounds, int32_t level) {
    const int32_t w = bounds.maximumX - bounds.minimumX, h = bounds.maximumY - bounds.minimumY;
    std::vector<uint8_t> mask(size_t(std::max(w * h, 0)), 0);
    const int32_t terrain = rng.Next() % 6;
    {
        LevelView view(*this, level);
        TerrainPainter brush(&view, terrain, 4, rng);
        GenerateIslandMask(mask.data(), w, h, rng);
        for (int32_t y = bounds.minimumY; y < bounds.maximumY; ++y)
            for (int32_t x = bounds.minimumX; x < bounds.maximumX; ++x)
                if (mask[size_t((y - bounds.minimumY) * w + x - bounds.minimumX)] > 0)
                    brush.PaintRectangle(uint32_t(x), uint32_t(y), 1, 1);
    }
    for (int32_t y = bounds.minimumY; y < bounds.maximumY; ++y)
        for (int32_t x = bounds.minimumX; x < bounds.maximumX; ++x) {
            MapCell& c = Item(x, y, level);
            if (c.terrain != kTerrainWater) c.SetObstacleFill(true);
        }
    Advance(1000);
}

void Generator::FloodWaterZoneDistances(MapPosition position, int32_t zoneIndex) {
    std::vector<MapPosition> positions{position};
    std::vector<int32_t> costs{0};
    MapCell& seed = Item(position);
    seed.zonePathCost = 0;
    seed.connectionDirection = 0;
    seed.connectionZone = 0;
    while (!positions.empty()) {
        position = positions.back();
        costs.pop_back();
        positions.pop_back();
        const uint32_t currentCost = Item(position).zonePathCost;
        for (int32_t d = 0; d < kRmgDirectionCount; ++d) {
            const MapPosition next = Step(position, d);
            if (next.x < 0 || next.x >= width || next.y < 0 || next.y >= height) continue;
            MapCell& c = Item(next);
            if (c.zone != zoneIndex) continue;
            const uint32_t nextCost = currentCost + ((d & 1) ? 3 : 2);
            if (nextCost >= c.zonePathCost) continue;
            c.zonePathCost = uint16_t(nextCost);
            c.connectionDirection = uint8_t(d);
            c.connectionZone = 0;
            InsertWorkItem(positions, costs, next, int32_t(nextCost));
        }
    }
}

void Generator::PopulateWaterZoneIslands(Zone& zone) {
    if (zone.terrain != kTerrainWater) return;
    ZoneBounds b = zone.bounds;
    const int32_t zoneIndex = zone.templateZone->zoneIndex;
    MapPosition p = zone.levelPosition;
    for (p.y = b.minimumY; p.y < b.maximumY; ++p.y)
        for (p.x = b.minimumX; p.x < b.maximumX; ++p.x) {
            MapCell& c = Item(p);
            c.zonePathCost = 32000;
            c.connectionDirection = 0;
            c.connectionZone = 0;
        }
    const ZoneBounds around{std::max(b.minimumX - 1, 0), std::max(b.minimumY - 1, 0), std::min(b.maximumX + 1, width),
                            std::min(b.maximumY + 1, height)};
    for (p.y = around.minimumY; p.y < around.maximumY; ++p.y)
        for (p.x = around.minimumX; p.x < around.maximumX; ++p.x)
            if (Item(p).zone != zoneIndex) FloodWaterZoneDistances(p, zoneIndex);
    b.minimumX = std::max(b.minimumX, 3);
    b.minimumY = std::max(b.minimumY, 3);
    b.maximumX = std::min(b.maximumX, width - 4);
    b.maximumY = std::min(b.maximumY, height - 4);
    while (true) {
        std::vector<MapPosition> candidates;
        for (p.y = b.minimumY; p.y < b.maximumY; ++p.y)
            for (p.x = b.minimumX; p.x < b.maximumX; ++p.x)
                if (Item(p).zonePathCost >= 20) candidates.push_back(p);
        if (candidates.empty()) break;
        p = candidates[size_t(rng.Next()) % candidates.size()];
        const int32_t range = Item(p).zonePathCost / 3 - 5;
        int32_t radius = rng.Next() % range + 3;
        if (radius > 6) radius = 6;
        const ZoneBounds island{std::max(p.x - radius, 0), std::max(p.y - radius, 0), std::min(p.x + radius, width),
                                std::min(p.y + radius, height)};
        CreateWaterZoneIsland(island, p.z);
        FloodWaterZoneDistances(p, zoneIndex);
    }
}

void Generator::RepairWaterZoneBorders() {
    std::vector<MapPosition> positions;
    std::vector<int32_t> terrains;
    MapPosition p, n;
    int32_t terrain = 0;
    for (p.z = 0; p.z < levels; ++p.z) {
        for (p.y = 0; p.y < height; ++p.y) {
            for (p.x = 0; p.x < width; ++p.x) {
                const MapCell& current = Item(p);
                const int32_t zoneIndex = current.zone;
                if (zoneIndex < 0 || current.terrain != kTerrainWater) continue;
                const int32_t destination = current.connectionZone;
                if (destination < 0) continue;
                bool found = false;
                ZoneBounds b{std::max(p.x - 1, 0), std::max(p.y - 1, 0), std::min(p.x + 2, width),
                             std::min(p.y + 2, height)};
                n.z = p.z;
                Zone& zone = ZoneAt(zoneIndex);
                for (n.y = b.minimumY; n.y < b.maximumY && !found; ++n.y)
                    for (n.x = b.minimumX; n.x < b.maximumX; ++n.x) {
                        const MapCell& c = Item(n);
                        if (c.terrain != kTerrainWater && c.terrain != kTerrainRock && !c.obstacleFill && c.passable) {
                            terrain = c.terrain;
                            found = true;
                            break;
                        }
                    }
                if (!found || FindConnectionConst(*zone.templateZone, destination)) continue;
                for (n.y = b.minimumY; n.y < b.maximumY; ++n.y)
                    for (n.x = b.minimumX; n.x < b.maximumX; ++n.x) {
                        MapCell& c = Item(n);
                        c.SetObstacleFill(true);
                        if (c.terrain == kTerrainWater) {
                            positions.push_back(n);
                            terrains.push_back(terrain);
                        }
                    }
                b = {std::max(p.x - 2, 0), std::max(p.y - 2, 0), std::min(p.x + 3, width), std::min(p.y + 3, height)};
                for (n.y = b.minimumY; n.y < b.maximumY; ++n.y)
                    for (n.x = b.minimumX; n.x < b.maximumX; ++n.x) {
                        MapCell& c = Item(n);
                        if (c.objects.empty()) c.SetPathClearance(false);
                    }
            }
            Advance(20);  // every row
        }
        if (!positions.empty()) {
            int32_t lastTerrain = terrains[0];
            LevelView view(*this, p.z);
            TerrainPainter brush(&view, lastTerrain, 4, rng);
            for (size_t i = 0; i < positions.size(); ++i) {
                terrain = terrains[i];
                if (terrain != lastTerrain) {
                    brush.ChangeTerrain(terrain, 4);
                    lastTerrain = terrain;
                }
                brush.PaintRectangle(uint32_t(positions[i].x), uint32_t(positions[i].y), 1, 1);
            }
            positions.clear();
            terrains.clear();
        }
    }
}

void Generator::BuildZoneConnectionPaths() {
    for (MapCell& c : cells) {
        c.zonePathCost = 32000;
        c.connectionDirection = 0;
        c.connectionZone = -1;
        c.SetMovement(32000, -1, -1, -1);
    }
    MapPosition seed{0, 0, 0};  // a stack local the original reuses (zero here) when a zone has no candidate
    for (size_t zoneIndex = 0; zoneIndex < zones.size(); ++zoneIndex) {
        Zone& zone = *zones[zoneIndex];
        const ZoneBounds b = zone.bounds;
        const MapPosition position = zone.levelPosition;
        bool found = false;
        for (int32_t y = b.minimumY; y < b.maximumY && !found; ++y)
            for (int32_t x = b.minimumX; x < b.maximumX; ++x) {
                const MapCell& c = Item(x, y, position.z);
                if (c.zone != int32_t(zoneIndex)) continue;
                const int32_t terrain = c.terrain;
                if ((terrain != kTerrainWater || zone.terrain == terrain) && c.objects.empty()) {
                    seed = {x, y, position.z};
                    if (c.pathClearance && c.passable && terrain != kTerrainRock) {
                        found = true;
                        break;
                    }
                }
            }
        if (!found) Item(seed).SetPathClearance(true);
        FloodConnectionCosts(seed, zone.terrain == kTerrainWater);
        MapPosition p = zone.levelPosition;
        for (p.y = b.minimumY; p.y < b.maximumY; ++p.y)
            for (p.x = b.minimumX; p.x < b.maximumX; ++p.x) {
                const MapCell& c = Item(p);
                if (c.zone == int32_t(zoneIndex) && c.pathClearance && c.IsPassable() && c.cost &&
                    c.terrain != kTerrainWater) {
                    OpenConnectionPath(p, false);
                    FloodConnectionCosts(p, zone.terrain == kTerrainWater);
                }
            }
    }
}

void Generator::OpenConnectionPath(MapPosition position, bool narrow) {
    MapCell* c = &Item(position);
    const int32_t zone = c->zone;
    if (c->cost >= 30000) return;
    while (c->cost > 0) {
        if (c->connectionPresent) {
            Prototype* p = SelectObjectPrototype(0, kObjBorderGuard, c->guardColor);
            Object* object = NewObject(p);
            c->connectionPresent = false;
            c->guardColor = 0;
            c->SetPathClearance(true);
            AddObject(object, position);
        }
        c->SetPathClearance(true);
        const MapPosition previous{c->previousX, c->previousY, c->previousZ};
        if (!narrow) {
            const ZoneBounds b{std::max(position.x - 1, 0), std::max(position.y - 1, 0),
                               std::min(position.x + 2, width), std::min(position.y + 2, height)};
            for (int32_t y = b.minimumY; y < b.maximumY; ++y)
                for (int32_t x = b.minimumX; x < b.maximumX; ++x) {
                    MapCell& n = Item(x, y, position.z);
                    if (n.zone == zone) n.SetObstacleFill(false);
                }
        }
        position = previous;
        c = &Walk(position, "connection path");
    }
}

Object* Generator::CreateGuard(int32_t value, Zone& zone) {
    uint8_t allowed[kRmgMonsterAlignments];
    const TemplateZone& tz = *zone.templateZone;
    if (tz.guardsMatchZone && zone.alignment != -1) {
        std::fill(std::begin(allowed), std::end(allowed), uint8_t(0));
        if (uint32_t(zone.alignment + 1) >= uint32_t(kRmgMonsterAlignments)) throw NotReproduced{"alignment"};
        allowed[zone.alignment + 1] = 1;
    } else {
        std::copy(std::begin(tz.allowedMonsters), std::end(tz.allowedMonsters), allowed);
    }
    int32_t indices[kRmgCreatureCount];
    std::fill(std::begin(indices), std::end(indices), -1);
    const std::vector<Prototype*>& monsters = prototypes[kObjMonster];
    for (size_t i = 0; i < monsters.size(); ++i) {
        const int32_t subtype = monsters[i]->type->subtype;
        if (uint32_t(subtype) >= uint32_t(kRmgCreatureCount)) throw NotReproduced{"monster subtype"};
        indices[subtype] = int32_t(i);
    }
    int32_t eligible = 0, creature = kRmgCreatureCount;
    if (mapVersion < kMapAb)
        while (--creature >= kRmgRoeCreatureCount) indices[creature] = -1;
    for (--creature; creature >= 0; --creature) {
        const game::CreatureInfo& c = Creature(creature);
        if (uint32_t(c.town + 1) >= uint32_t(kRmgMonsterAlignments)) throw NotReproduced{"creature town"};
        if ((c.advMapHigh + c.advMapLow) / 2 * c.aiValue <= value && value <= c.aiValue * 100 && c.level >= 0 &&
            allowed[c.town + 1])
            ++eligible;
        else
            indices[creature] = -1;
    }
    if (!eligible) return nullptr;
    int32_t chosen = rng.Next() % eligible;
    for (creature = kRmgCreatureCount - 1; creature >= 0; --creature)
        if (indices[creature] >= 0 && --chosen < 0) break;
    if (creature < 0) throw NotReproduced{"guard rank past the prototypes"};
    Prototype* p = monsters[size_t(indices[creature])];
    const int32_t ai = Creature(creature).aiValue;
    int32_t count = (value + ai / 2) / ai;
    const int32_t variation = count / 4 + 1;
    if (variation > 1) {
        const int32_t up = rng.Next() % variation;
        const int32_t down = rng.Next() % variation;
        count = count + (up - down);
    }
    Object* o = NewObject(p, ObjectKind::Monster);
    o->objectId = nextObjectId++;
    o->count = count;
    o->disposition = kDispositionHostile;
    return o;
}

int32_t Generator::PlaceBorderGuard(MapPosition position, int32_t count, Zone& zone) {
    const int32_t color = nextKeyTentColor;
    const std::vector<Prototype*>& tents = prototypes[kObjBorderTent];
    size_t index = 0;
    for (; index < tents.size(); ++index)
        if (tents[index]->type->subtype == color) break;
    if (index == tents.size()) return -1;
    Prototype* tentProperties = tents[index];
    const std::vector<Prototype*>& guards = prototypes[kObjBorderGuard];
    for (index = 0; index < guards.size(); ++index)
        if (guards[index]->type->subtype == color) break;
    if (index == guards.size()) return 0;
    Prototype* guardProperties = guards[index];
    Object* tent = NewObject(tentProperties);
    if (!PlaceObjectInZone(tent, zone)) {
        DeleteObject(tent);
        return -1;
    }
    for (int32_t i = 0; i < count; ++i) {
        Object* guard = NewObject(guardProperties);
        MapCell& c = Item(position);
        c.connectionPresent = false;
        c.guardColor = 0;
        c.SetPathClearance(true);
        AddObject(guard, position);
        ++position.x;
    }
    At(disabledKeyTents, size_t(color)) = 1;
    nextKeyTentColor = 0;
    while (size_t(nextKeyTentColor) < disabledKeyTents.size() && disabledKeyTents[size_t(nextKeyTentColor)])
        ++nextKeyTentColor;
    return color;
}

void Generator::MarkBorderObjectArea(MapPosition position, int32_t color) {
    const ZoneBounds b{std::max(position.x - 1, 0), std::max(position.y - 1, 0), std::min(position.x + 2, width),
                       std::min(position.y + 2, height)};
    for (int32_t y = b.minimumY; y < b.maximumY; ++y)
        for (int32_t x = b.minimumX; x < b.maximumX; ++x) {
            MapCell& c = Item(x, y, position.z);
            if (c.objects.empty()) {
                c.SetObstacleFill(true);
                c.guardColor = uint8_t(color & kRmgGuardColorMask);
                c.connectionPresent = true;
            }
        }
    const MapCell& at = Item(position);
    const MapPosition previous{at.previousX, at.previousY, at.previousZ};
    if (previous.x >= 0 && previous.x < width && previous.y >= 0 && previous.y < height) {
        MapCell& c = Item(previous);
        c.connectionPresent = false;
        c.guardColor = 0;
        c.SetPathClearance(true);
    }
}

void Generator::PlaceGuard(int32_t value, MapPosition position) {
    MapCell& c = Item(position);
    const int32_t zoneIndex = c.zone;
    if (!c.objects.empty()) return;
    Object* guard = CreateGuard(value, ZoneAt(zoneIndex));
    if (guard) AddObject(guard, position);
}

bool Generator::CreateGroundConnection(Zone& source, ZoneConnection& connection, std::vector<MapCell*>& borderItems,
                                       std::vector<MapPosition>& borderPositions) {
    const int32_t sourceZone = source.templateZone->zoneIndex;
    Zone& destination = ZoneAt(connection.destination->zoneIndex);
    const int32_t destinationZone = destination.templateZone->zoneIndex;
    if (source.levelPosition.z != destination.levelPosition.z) return false;
    if (source.terrain == kTerrainWater || destination.terrain == kTerrainWater) return false;
    std::vector<MapPosition> candidates;
    int32_t eligibleCount = 0, bestCost = 100;
    for (size_t i = 0; i < borderItems.size(); ++i) {
        const MapCell& c = *borderItems[i];
        if (c.zone != sourceZone || c.connectionZone != destinationZone || !c.objects.empty()) continue;
        const MapPosition other = Step(borderPositions[i], c.connectionDirection);
        if (!Item(other).objects.empty()) continue;
        ++eligibleCount;
        const int32_t cost = c.zonePathCost;
        if (cost <= bestCost) {
            if (cost < bestCost) {
                candidates.clear();
                bestCost = cost;
            }
            candidates.push_back(borderPositions[i]);
        }
    }
    if (candidates.empty()) return false;
    int32_t guardValue = connection.unguarded ? 0 : RmgGuardValue(connection.value, monsterStrength);
    if (bestCost == 1 && guardValue == 0 && !connection.placeBorderObjects) return true;
    const size_t count = std::min(size_t((eligibleCount + 39) / 40), candidates.size());
    for (size_t crossing = 0; crossing < count; ++crossing) {
        const size_t selected = size_t(rng.Next()) % candidates.size();
        const MapPosition position = candidates[selected];
        const MapPosition otherPosition = Step(candidates[selected], Item(position).connectionDirection);
        OpenConnectionPath(candidates[selected], connection.placeBorderObjects);
        source.entrances.push_back({position.x, position.y});
        OpenConnectionPath(otherPosition, connection.placeBorderObjects);
        destination.entrances.push_back({otherPosition.x, otherPosition.y});
        candidates.erase(candidates.begin() + ptrdiff_t(selected));
        if (connection.placeBorderObjects) {
            int32_t color = PlaceBorderGuard(position, 1, destination);
            if (color >= 0) {
                MarkBorderObjectArea(position, color);
                guardValue = 0;
            }
            color = PlaceBorderGuard(otherPosition, 1, source);
            if (color >= 0) {
                MarkBorderObjectArea(otherPosition, color);
                guardValue = 0;
            }
        }
        if (guardValue > 0) {
            if (!(rng.Next() & 1)) PlaceGuard(guardValue, position);
            else PlaceGuard(guardValue, otherPosition);
        }
    }
    return true;
}

void Generator::FloodConnectionRegion(MapPosition position) {
    std::vector<MapPosition> open{position};
    Item(position).connectionVisited = true;
    while (!open.empty()) {
        position = open.back();
        open.pop_back();
        for (int32_t d = 0; d < kRmgDirectionCount; d += kRmgCardinalStep) {
            const MapPosition n = Step(position, d);
            if (n.x < 0 || n.x >= width || n.y < 0 || n.y >= height) continue;
            MapCell& c = Item(n);
            if (c.connectionVisited) continue;
            if (!c.pathClearance && c.terrain == kTerrainWater) continue;
            c.connectionVisited = true;
            if (c.terrain == kTerrainWater) open.push_back(n);
        }
    }
}

bool Generator::CanPlaceShipyard(MapPosition position) {
    if (position.y + 1 >= height) return false;
    MapPosition n = position;
    for (n.y = position.y; n.y <= position.y + 1; ++n.y)
        for (n.x = position.x - 2; n.x <= position.x; ++n.x) {
            const MapCell& c = Item(n);
            if (c.terrain == kTerrainWater) return false;
            if (c.objectEntrance || !c.IsPassable()) return false;
        }
    int32_t offset;
    for (offset = 0; offset < kShipyardWaterOffsetCount; ++offset) {
        n = {position.x + kShipyardWaterOffsets[offset][0], position.y + kShipyardWaterOffsets[offset][1], position.z};
        if (n.x < 0 || n.x >= width) continue;
        const MapCell& c = Item(n);
        if (c.terrain == kTerrainWater && c.pathClearance) break;
    }
    if (offset == kShipyardWaterOffsetCount) return false;
    n = position;
    if (kShipyardWaterOffsets[offset][0] < 0) ++n.x;
    else n.x -= 3;
    if (n.x < 0 || n.x >= width) return false;
    return Item(n).terrain != kTerrainWater;
}

void Generator::FloodShipyardWater(Object* shipyard) {
    const MapPosition s = shipyard->position;
    MapPosition water;
    int32_t offset = 0;
    for (; offset < kShipyardWaterOffsetCount; ++offset) {
        water = {s.x + kShipyardWaterOffsets[offset][0], s.y + kShipyardWaterOffsets[offset][1], s.z};
        if (water.x >= 0 && water.x < width && Item(water).terrain == kTerrainWater) break;
    }
    if (offset != kShipyardWaterOffsetCount) FloodConnectionRegion(water);
}

bool Generator::CreateShipyardConnection(Zone& source, ZoneConnection& connection) {
    const int32_t sourceZone = source.templateZone->zoneIndex;
    Zone& destination = ZoneAt(connection.destination->zoneIndex);
    const int32_t destinationZone = destination.templateZone->zoneIndex;
    if (source.levelPosition.z != destination.levelPosition.z) return false;
    std::vector<MapPosition> candidates;
    std::vector<Prototype*>& shipyards = prototypes[kObjShipyard];
    const size_t prototypeIndex = size_t(rng.Next()) % shipyards.size();
    Prototype* properties = shipyards[prototypeIndex];
    const map::ObjectTypeRecord& t = *properties->type;
    MapPosition nearby;
    {
        const ZoneBounds b = source.bounds;
        MapPosition p;
        p.z = source.levelPosition.z;
        for (p.y = b.minimumY; p.y < b.maximumY; ++p.y)
            for (p.x = b.minimumX; p.x < b.maximumX; ++p.x) {
                const MapCell& c = Item(p);
                if (c.zone != sourceZone || c.connectionZone != destinationZone) continue;
                if (c.connectionVisited) return true;
                if (c.terrain == kTerrainWater) continue;
                nearby = p;
                if (nearby.y + 1 >= height) continue;
                for (nearby.x = p.x; nearby.x <= p.x + 2; ++nearby.x)
                    if (CanPlaceObject(properties, nearby, source) && CanPlaceShipyard(nearby)) candidates.push_back(nearby);
            }
    }
    if (candidates.empty()) return false;
    Object* shipyard = NewObject(properties, ObjectKind::Flaggable);
    const MapPosition position = candidates[size_t(rng.Next()) % candidates.size()];
    AddObject(shipyard, position);
    nearby = {position.x - t.entranceX, position.y - t.entranceY, position.z};
    const int32_t entranceX = nearby.x;
    roadTargets.push_back(nearby);
    nearby = position;
    ++nearby.y;
    for (nearby.x = position.x - t.width + 1; nearby.x <= position.x; ++nearby.x) {
        Item(nearby).SetPathClearance(true);
        source.entrances.push_back({nearby.x, nearby.y});
    }
    FloodShipyardWater(shipyard);
    int32_t guardValue = connection.unguarded ? 0 : RmgGuardValue(connection.value, monsterStrength);
    if (connection.placeBorderObjects) {
        nearby.x = entranceX - 1;
        if (PlaceBorderGuard(nearby, 3, destination) >= 0) guardValue = 0;
    }
    if (guardValue > 0) {
        nearby = {entranceX, position.y + 1, position.z};
        PlaceGuard(guardValue, nearby);
    }
    return true;
}

bool Generator::CreateSubterraneanGate(Zone& source, ZoneConnection& connection) {
    Zone& destination = ZoneAt(connection.destination->zoneIndex);
    const int32_t sourceZone = source.templateZone->zoneIndex;
    const int32_t destinationZone = destination.templateZone->zoneIndex;
    if (source.levelPosition.z == destination.levelPosition.z) return false;
    if (source.terrain == kTerrainWater) return false;
    ZoneBounds b = source.bounds;
    const ZoneBounds d = destination.bounds;
    b.minimumX = std::max(b.minimumX, d.minimumX);
    b.minimumY = std::max(b.minimumY, d.minimumY);
    b.maximumX = std::min(b.maximumX, d.maximumX);
    b.maximumY = std::min(b.maximumY, d.maximumY);
    if (b.minimumX >= b.maximumX || b.minimumY >= b.maximumY) return false;
    std::vector<Prototype*>& gates = prototypes[kObjUndergroundGate];
    const size_t gateIndex = size_t(rng.Next()) % gates.size();
    Prototype* gate = gates[gateIndex];
    const map::ObjectTypeRecord& t = *gate->type;
    std::vector<MapPosition> candidates;
    int32_t bestScore = 0;
    MapPosition position = source.levelPosition;
    for (position.y = b.minimumY; position.y < b.maximumY; ++position.y)
        for (position.x = b.minimumX; position.x < b.maximumX; ++position.x) {
            const MapCell& s = Item(position);
            if (s.zone != sourceZone) continue;
            int32_t score = s.objectDistance;
            const MapPosition other{position.x, position.y, destination.levelPosition.z};
            const MapCell& o = Item(other);
            if (o.zone != destinationZone) continue;
            score += o.objectDistance;
            if (score < bestScore) continue;
            if (!CanPlaceObject(gate, position, source)) continue;
            if (!CanPlaceObject(gate, other, destination)) continue;
            if (score > bestScore) {
                candidates.clear();
                bestScore = score;
            }
            candidates.push_back(position);
        }
    if (candidates.empty()) return false;
    position = candidates[size_t(rng.Next()) % candidates.size()];
    AddObject(NewObject(gate), position);
    MapPosition other = position;
    other.z = destination.levelPosition.z;
    AddObject(NewObject(gate), other);
    position.x -= t.entranceX, position.y -= t.entranceY;
    other = destination.levelPosition;
    other.x = position.x, other.y = position.y;
    source.entrances.push_back({position.x, position.y});
    destination.entrances.push_back({other.x, other.y});
    int32_t guardValue = connection.unguarded ? 0 : RmgGuardValue(connection.value, monsterStrength);
    ++position.y;
    ++other.y;
    auto openEntrance = [&](MapCell& c) {
        if (!c.connectionPresent) c.obstacleFill = false, c.pathClearance = true;
    };
    openEntrance(Item(position));
    openEntrance(Item(other));
    auto markBorder = [&](MapPosition at, int32_t color) {
        MapCell& c = Item(at);
        if (!c.objects.empty()) return;
        if (!c.connectionPresent) c.pathClearance = false, c.obstacleFill = true;
        c.guardColor = uint8_t(color & kRmgGuardColorMask);
        c.connectionPresent = true;
    };
    if (connection.placeBorderObjects) {
        int32_t color = PlaceBorderGuard(position, 1, destination);
        if (color >= 0) {
            --position.x;
            guardValue = 0;
            markBorder(position, color);
            position.x += 2;
            markBorder(position, color);
        }
        color = PlaceBorderGuard(other, 1, source);
        if (color >= 0) {
            --other.x;
            guardValue = 0;
            markBorder(other, color);
            other.x += 2;
            markBorder(other, color);
        }
    }
    if (guardValue > 0) {
        PlaceGuard(guardValue, position);
        PlaceGuard(guardValue, other);
    }
    return true;
}

bool Generator::PlaceObjectInZone(Object* object, Zone& zone) {
    Prototype* p = object->properties;
    const map::ObjectTypeRecord& t = *p->type;
    std::vector<MapPosition> candidates;
    ZoneBounds b = zone.bounds;
    const int32_t zoneIndex = zone.templateZone->zoneIndex;
    b.minimumY += t.height - 1;
    b.minimumX += t.width - 1;
    MapPosition position = zone.levelPosition;
    for (position.y = b.minimumY; position.y < b.maximumY; ++position.y)
        for (position.x = b.minimumX; position.x < b.maximumX; ++position.x)
            if (Item(position).zone == zoneIndex && CanPlaceObject(p, position, zone)) candidates.push_back(position);
    if (candidates.empty()) return false;
    position = candidates[size_t(rng.Next()) % candidates.size()];
    AddObject(object, position);
    return true;
}

bool Generator::PlaceMonolithBorderGuard(MapPosition position, Zone& zone) {
    const Point offsets[5] = {{0, 1}, {1, 0}, {-1, 0}, {1, 1}, {-1, 1}};
    MapPosition border;
    BuildZoneConnectionPaths();
    const MapCell& c = Item(position);
    const int32_t zoneIndex = c.zone;
    const uint32_t cost = c.cost;
    if (cost >= 30000) return false;
    if (cost > 0) {
        border = {c.previousX, c.previousY, c.previousZ};
    } else {
        int32_t d;
        for (d = 0; d < 5; ++d) {
            border = {position.x + offsets[d].x, position.y + offsets[d].y, position.z};
            const MapCell& n = Item(border);
            if (n.zone == zoneIndex && n.pathClearance) break;
        }
        if (d == 5) border = {position.x, position.y + 1, position.z};
    }
    const int32_t color = PlaceBorderGuard(border, 1, zone);
    if (color >= 0)
        for (const Point& o : offsets) {
            MapCell& n = Item(position.x + o.x, position.y + o.y, position.z);
            n.SetObstacleFill(true);
            n.guardColor = uint8_t(color & kRmgGuardColorMask);
            n.connectionPresent = true;
        }
    return color >= 0;
}

void Generator::CreateMonolithConnection(Zone& source, ZoneConnection& connection, int32_t prototypeIndex) {
    Prototype* exitProperties = nullptr;
    Zone& destination = ZoneAt(connection.destination->zoneIndex);
    if (source.terrain == kTerrainWater || destination.terrain == kTerrainWater) return;
    Prototype* properties;
    std::vector<Prototype*>& twoWay = prototypes[kObjLithTwoWay];
    if (size_t(prototypeIndex) < twoWay.size()) {
        properties = twoWay[size_t(prototypeIndex)];
    } else {
        prototypeIndex -= int32_t(twoWay.size());
        properties = At(prototypes[kObjLithOneWayEntrance], size_t(prototypeIndex));
        exitProperties = At(prototypes[kObjLithOneWayExit], size_t(prototypeIndex));
    }
    int32_t guardValue = connection.unguarded ? 0 : RmgGuardValue(connection.value, monsterStrength);
    auto place = [&](Prototype* p, Zone& zone, Zone& other, bool guarded) {
        Object* object = NewObject(p);
        if (!PlaceObjectInZone(object, zone)) {
            DeleteObject(object);
            return;
        }
        (exitProperties ? monolithsOneWay : monolithsTwoWay).push_back(object);
        zone.entrances.push_back({object->position.x, object->position.y});
        if (!guarded) return;
        if (connection.placeBorderObjects && PlaceMonolithBorderGuard(object->position, other)) guardValue = 0;
        if (guardValue > 0) PlaceGuard(guardValue, {object->position.x, object->position.y + 1, object->position.z});
    };
    place(properties, source, destination, true);
    place(properties, destination, source, true);
    if (exitProperties) {
        place(exitProperties, source, destination, false);
        place(exitProperties, destination, source, false);
    }
}

void Generator::ConnectZones() {
    std::vector<MapCell*> borderItems;
    std::vector<MapPosition> borderPositions;
    MapPosition p;
    for (p.z = 0; p.z < levels; ++p.z)
        for (p.y = 0; p.y < height; ++p.y)
            for (p.x = 0; p.x < width; ++p.x) {
                MapCell& c = Item(p);
                if (c.connectionZone < 0) continue;
                if (c.terrain == kTerrainWater || !c.IsPassable()) continue;
                const MapCell& other = Item(Step(p, c.connectionDirection));
                if (other.terrain != kTerrainWater && other.zone != c.zone) {
                    borderItems.push_back(&c);
                    borderPositions.push_back(p);
                }
            }
    int32_t prototypeIndex = 0;
    auto clearVisited = [&](int32_t level) {
        for (int32_t y = 0; y < height; ++y)
            for (int32_t x = 0; x < width; ++x) Item(x, y, level).connectionVisited = false;
    };
    for (size_t zoneIndex = 0; zoneIndex < zones.size(); ++zoneIndex) {
        Zone& zone = *zones[zoneIndex];
        TemplateZone& tz = *zone.templateZone;
        if (zone.terrain == kTerrainWater) continue;
        clearVisited(zone.levelPosition.z);
        for (size_t ci = 0; ci < tz.connections.size(); ++ci) {
            ZoneConnection& connection = tz.connections[ci];
            if (connection.connected) continue;
            Zone& destination = ZoneAt(connection.destination->zoneIndex);
            ZoneConnection* oppositeConnection = FindConnection(*destination.templateZone, int32_t(zoneIndex));
            if (CreateGroundConnection(zone, connection, borderItems, borderPositions)) {
                connection.connected = 1;
                if (!oppositeConnection) throw NotReproduced{"one-way connection"};
                oppositeConnection->connected = 1;
                continue;
            }
            if (CreateShipyardConnection(zone, connection)) {
                connection.connected = 1;
                continue;
            }
            if (destination.terrain == kTerrainWater) continue;
            if (CreateSubterraneanGate(zone, connection)) {
                connection.connected = 1;
                if (!oppositeConnection) throw NotReproduced{"one-way connection"};
                oppositeConnection->connected = 1;
            }
        }
    }
    for (size_t zoneIndex = 0; zoneIndex < zones.size(); ++zoneIndex) {
        Zone& zone = *zones[zoneIndex];
        TemplateZone& tz = *zone.templateZone;
        if (zone.terrain == kTerrainWater) continue;
        size_t ci = 0;
        while (ci < tz.connections.size() && tz.connections[ci].connected) ++ci;
        if (ci == tz.connections.size()) continue;
        clearVisited(zone.levelPosition.z);
        for (size_t oi = 0; oi < objects.size(); ++oi) {
            Object* o = objects[oi];
            if (Type(o).type == kObjShipyard && Item(o->position).zone == int32_t(zoneIndex)) FloodShipyardWater(o);
        }
        for (; ci < tz.connections.size(); ++ci) {
            ZoneConnection& connection = tz.connections[ci];
            if (connection.connected) continue;
            Zone& destination = ZoneAt(connection.destination->zoneIndex);
            ZoneConnection* oppositeConnection = FindConnection(*destination.templateZone, int32_t(zoneIndex));
            if (CreateShipyardConnection(zone, connection)) {
                connection.connected = 1;
                continue;
            }
            if (destination.terrain == kTerrainWater) continue;
            CreateMonolithConnection(zone, connection, prototypeIndex);
            connection.connected = 1;
            if (!oppositeConnection) throw NotReproduced{"one-way connection"};
            oppositeConnection->connected = 1;
            const size_t lithCount = prototypes[kObjLithTwoWay].size() + prototypes[kObjLithOneWayEntrance].size();
            prototypeIndex = int32_t(size_t(prototypeIndex + 1) % lithCount);
        }
    }
    Advance(0x1900);
}

void Generator::DecorateUnderground() {
    LevelView view(*this, 1);
    TerrainPainter brush(&view, kTerrainRock, 4, rng);
    for (int32_t y = 0; y < height; ++y)
        for (int32_t x = 0; x < width; ++x) {
            const MapCell& c = Item(x, y, 1);
            if (!c.pathClearance && c.IsPassable() && !c.objectEntrance) brush.PaintRectangle(uint32_t(x), uint32_t(y), 1, 1);
        }
    Advance(1200);
    int32_t currentTerrain = kTerrainRock;
    for (size_t zi = 0; zi < zones.size(); ++zi) {
        const Zone& zone = *zones[zi];
        if (zone.levelPosition.z != 1) continue;
        const ZoneBounds b = zone.bounds;
        const int32_t terrain = zone.terrain;
        if (currentTerrain == kTerrainRock) {
            brush.ChangeTerrain(terrain, 4);
            currentTerrain = terrain;
        }
        for (int32_t y = b.minimumY; y < b.maximumY; ++y)
            for (int32_t x = b.minimumX; x < b.maximumX; ++x) {
                const MapCell& c = Item(x, y, 1);
                if (c.terrain == kTerrainRock && c.zone == int32_t(zi) && (c.pathClearance || !c.objects.empty())) {
                    if (terrain != currentTerrain) {
                        brush.ChangeTerrain(terrain, 4);
                        currentTerrain = terrain;
                    }
                    brush.PaintRectangle(uint32_t(x), uint32_t(y), 1, 1);
                }
            }
    }
    Advance(1200);
}

void Generator::ConnectJunctionEntrance(Point from, Point to, Zone& zone) {
    std::vector<Point> pending{to};
    const int32_t level = zone.levelPosition.z;
    const int32_t zoneIndex = zone.templateZone->zoneIndex;
    const int32_t roughness = zone.scaledSize;
    while (!pending.empty()) {
        to = pending.back();
        pending.pop_back();
        Point mid{(from.x + to.x + 1) / 2, (from.y + to.y + 1) / 2};
        if (mid != from && mid != to) {
            Point perpendicular{-(to.y - from.y), to.x - from.x};
            const int32_t length = VectorLength(perpendicular.x, perpendicular.y);
            if (length > 1) {
                const int32_t limit = std::min(length, roughness);
                const int32_t displacement = rng.Next() % limit - limit / 2;
                perpendicular = {perpendicular.x * displacement / length, perpendicular.y * displacement / length};
                mid.x += perpendicular.x, mid.y += perpendicular.y;
            }
            pending.push_back(to);
            pending.push_back(mid);
        } else {
            const int32_t x = std::min(std::max(from.x, 0), width - 1);
            const int32_t y = std::min(std::max(from.y, 0), height - 1);
            MapCell& c = Item(x, y, level);
            if (c.zone == zoneIndex) {
                c.SetPathClearance(true);
                const ZoneBounds b{std::max(x - 1, 0), std::max(y - 1, 0), std::min(x + 2, width), std::min(y + 2, height)};
                for (int32_t row = b.minimumY; row < b.maximumY; ++row)
                    for (int32_t column = b.minimumX; column < b.maximumX; ++column) {
                        MapCell& n = Item(column, row, level);
                        if (n.zone == zoneIndex) n.SetObstacleFill(false);
                    }
            }
            from = to;
        }
    }
}

void Generator::PrepareJunctionZone(Zone& zone) {
    const ZoneBounds b = zone.bounds;
    const int32_t zoneIndex = zone.templateZone->zoneIndex;
    const int32_t level = zone.levelPosition.z;
    for (int32_t y = b.minimumY; y < b.maximumY; ++y)
        for (int32_t x = b.minimumX; x < b.maximumX; ++x) {
            MapCell& c = Item(x, y, level);
            if (c.zone == zoneIndex && c.terrain != kTerrainWater) {
                c.SetMovement(32000, -1, -1, -1);
                if (c.objects.empty()) c.SetObstacleFill(true);
            }
        }
    if (zone.entrances.empty()) return;
    const MapPosition first{zone.entrances[0].x, zone.entrances[0].y, level};
    Item(first).SetMovement(0, -1, -1, -1);
    FloodConnectionCosts(first, false);
    for (size_t e = 1; e < zone.entrances.size(); ++e) {
        const Point from = zone.entrances[e];
        MapCell* c = &Item(from.x, from.y, level);
        const uint32_t cost = c->cost;
        if (!cost || cost > 30000) continue;
        MapPosition previous{from.x, from.y, level};
        while (c->cost > 0) {
            previous = {c->previousX, c->previousY, c->previousZ};
            c = &Walk(previous, "junction entrance");
        }
        ConnectJunctionEntrance(from, {previous.x, previous.y}, zone);
        FloodConnectionCosts({from.x, from.y, level}, false);
    }
}

void Generator::PrepareZoneConnections() {
    CarveBranchingPaths();
    MarkZoneBoundaryObstacles();
    MapPosition p;
    for (p.z = 0; p.z < levels; ++p.z)
        for (p.y = 0; p.y < height; ++p.y)
            for (p.x = 0; p.x < width; ++p.x) {
                const MapCell& c = Item(p);
                if (!c.obstacleFill && c.IsPassable() && !c.objectEntrance && c.objects.empty() && c.zone < 0 &&
                    c.terrain != kTerrainWater)
                    MarkObstacleFillPatch(p);
            }
    for (auto& z : zones) PopulateWaterZoneIslands(*z);
    BuildZoneConnectionPaths();
    RepairWaterZoneBorders();
    ConnectZones();
}

}  // namespace h3::rmg
