// buildZoneBoundaries and its helpers (see zones.h).
#include <algorithm>
#include <cstdlib>
#include <iterator>

#include "h3/rmg/terrain_painter.h"
#include "h3/rmg/zones.h"
#include "h3/rmg/rmg_ids.h"

namespace h3::rmg {

namespace {

constexpr int32_t kTerrainWater = 8;
// The allowed towns the stack test slot of buildZoneBoundaries reads uninitialized: the bytes of free's return
// address 0x0061960a (GOG), the residue measured most often at that depth (RMG-23a); any nonzero byte means one rand().
constexpr uint8_t kTestSlotResidue[kRmgTownTypeCount] = {0, 0, 0, 0x0a, 0x96, 0x61, 0, 0, 0};

// g_rmgDirectionCosines / Sines (zones.cpp has the same tables).
const double kCosines[kRmgRadialDirectionCount] = {1.0,     0.9807,  0.9239,  0.8315,  0.7071,  0.5556,  0.3827,  0.1951,
                             0.0,     -0.1951, -0.3827, -0.5556, -0.7071, -0.8315, -0.9239, -0.9807,
                             -1.0,    -0.9807, -0.9239, -0.8315, -0.7071, -0.5556, -0.3827, -0.1951,
                             0.0,     0.1951,  0.3827,  0.5556,  0.7071,  0.8315,  0.9239,  0.9807};
const double kSines[kRmgRadialDirectionCount] = {0.0,     0.1951,  0.3827,  0.5556,  0.7071,  0.8315,  0.9239,  0.9807,
                           1.0,     0.9807,  0.9239,  0.8315,  0.7071,  0.5556,  0.3827,  0.1951,
                           0.0,     -0.1951, -0.3827, -0.5556, -0.7071, -0.8315, -0.9239, -0.9807,
                           -1.0,    -0.9807, -0.9239, -0.8315, -0.7071, -0.5556, -0.3827, -0.1951};

struct Bounds {
    int32_t minimumX, minimumY, maximumX, maximumY;
    bool Contains(Point p) const { return p.x >= minimumX && p.x < maximumX && p.y >= minimumY && p.y < maximumY; }
};

// delta * k / d, componentwise in int32.
Point Add(Point p, Point delta, int32_t k, int32_t d) { return {p.x + delta.x * k / d, p.y + delta.y * k / d}; }

Point ClipBoundaryPoint(const Bounds& b, Point point, Point toward) {
    if (b.Contains(point)) return point;
    const Point delta{toward.x - point.x, toward.y - point.y};
    Point c = point;
    if (c.x < b.minimumX && delta.x) {
        c = Add(c, delta, b.minimumX - c.x, delta.x);
        if (point.y >= b.minimumY && c.y < b.minimumY) return point;
        if (point.y < b.maximumY && c.y >= b.maximumY) return point;
    }
    if (c.y < b.minimumY && delta.y) {
        c = Add(c, delta, b.minimumY - c.y, delta.y);
        if (point.x >= b.minimumX && c.x < b.minimumX) return point;
        if (point.x < b.maximumX && c.x >= b.maximumX) return point;
    }
    if (c.x >= b.maximumX && delta.x) {
        c = Add(c, delta, b.maximumX - c.x - 1, delta.x);
        if (point.y >= b.minimumY && c.y < b.minimumY) return point;
        if (point.y < b.maximumY && c.y >= b.maximumY) return point;
    }
    if (c.y >= b.maximumY && delta.y) {
        c = Add(c, delta, b.maximumY - c.y - 1, delta.y);
        if (point.x >= b.minimumX && c.x < b.minimumX) return point;
        if (point.x < b.maximumX && c.x >= b.maximumX) return point;
    }
    return c;
}

struct Builder {
    ZoneLayout& l;
    Template& t;
    Random& rng;

    void DrawStraight(Point from, Point to, int32_t zoneIndex, int32_t level) {
        if (from.x > to.x) std::swap(from, to);
        const int32_t dx = to.x - from.x, dy = to.y - from.y;
        const int32_t vertical = std::abs(dy);
        int32_t major, minor;
        Point straight, diagonal;
        if (dx > vertical) {
            major = dx, minor = vertical;
            straight = {1, 0};
            diagonal.y = dy > 0 ? 1 : -1;
        } else {
            major = vertical, minor = dx;
            straight = {0, dy > 0 ? 1 : -1};
            diagonal = straight;
        }
        diagonal.x = 1;
        const bool mark = level == 1 || l.waterContent != kWaterIslands;
        int32_t error = major / 2;
        while (from.x != to.x || from.y != to.y) {
            MapCell& c = l.Item(from.x, from.y, level);
            c.zone = int8_t(zoneIndex);
            if (mark) c.paintZoneTerrain = true;
            error += minor;
            if (error < major) {
                from.x += straight.x, from.y += straight.y;
            } else {
                error -= major;
                from.x += diagonal.x, from.y += diagonal.y;
            }
        }
        l.Item(from.x, from.y, level).zone = int8_t(zoneIndex);
    }

    void DrawIrregular(Point from, Point to, int32_t zoneIndex, int32_t level, int32_t roughness) {
        std::vector<Point> pending;
        const bool mark = level == 1 || l.waterContent != kWaterIslands;
        pending.push_back(to);
        while (!pending.empty()) {
            to = pending.back();
            pending.pop_back();
            Point mid{(from.x + to.x + 1) / 2, (from.y + to.y + 1) / 2};
            if (mid != from && mid != to) {
                const Point perpendicular{-(to.y - from.y), to.x - from.x};
                const int32_t length = VectorLength(perpendicular.x, perpendicular.y);
                if (length > 1) {
                    const int32_t limit = std::min(length, roughness);
                    const int32_t displacement = rng.Next() % limit - limit / 2;  // limit <= 0: the original faults
                    mid.x += perpendicular.x * displacement / length;
                    mid.y += perpendicular.y * displacement / length;
                }
                pending.push_back(to);
                pending.push_back(mid);
            } else {
                const int32_t x = std::min(std::max(from.x, 0), l.width - 1);
                const int32_t y = std::min(std::max(from.y, 0), l.height - 1);
                MapCell& c = l.Item(x, y, level);
                c.zone = int8_t(zoneIndex);
                if (mark) c.paintZoneTerrain = true;
                from = to;
            }
        }
    }

    void TraceZoneBoundary(HalfEdge* first, bool irregular) {
        HalfEdge* vertex = first;
        Zone* zone = vertex->zone;
        const int32_t zoneIndex = zone->templateZone->zoneIndex;
        const int32_t level = zone->levelPosition.z;
        const Bounds b{0, 0, l.width, l.height};
        HalfEdge* next;
        Point originalTo, from, to;
        bool found = false;
        do {
            next = vertex->next;
            originalTo = next->vertex;
            from = ClipBoundaryPoint(b, vertex->vertex, next->vertex);
            to = ClipBoundaryPoint(b, originalTo, vertex->vertex);
            if (b.Contains(from) && from != to) {
                found = true;
                break;
            }
            vertex = next;
        } while (vertex != first);
        if (!found) {
            const Point ul{b.minimumX, b.minimumY}, ur{b.maximumX - 1, b.minimumY};
            const Point ll{b.minimumX, b.maximumY - 1}, lr{b.maximumX - 1, b.maximumY - 1};
            DrawStraight(lr, ur, zoneIndex, level);
            DrawStraight(ur, ul, zoneIndex, level);
            DrawStraight(ul, ll, zoneIndex, level);
            DrawStraight(ll, lr, zoneIndex, level);
            zone->boundary.push_back(lr);
            zone->boundary.push_back(ur);
            zone->boundary.push_back(ul);
            zone->boundary.push_back(ll);
            return;
        }
        first = vertex;
        do {
            next = vertex->next;
            Zone* neighbour = next->twin->zone;
            const Point originalFrom = vertex->vertex;
            originalTo = next->vertex;
            from = ClipBoundaryPoint(b, vertex->vertex, next->vertex);
            to = ClipBoundaryPoint(b, originalTo, originalFrom);
            zone->boundary.push_back(from);
            if (!neighbour || neighbour->templateZone->zoneIndex > zoneIndex) {
                int32_t roughness = zone->scaledSize;
                if (neighbour) roughness = std::min(roughness, neighbour->scaledSize);
                if (irregular) DrawIrregular(from, to, zoneIndex, level, roughness);
                else DrawStraight(from, to, zoneIndex, level);
            }
            vertex = next;
            if (to != originalTo) {
                from = to;
                for (;;) {
                    next = next->next;
                    to = ClipBoundaryPoint(b, vertex->vertex, next->vertex);
                    if (b.Contains(to)) break;
                    vertex = next;
                }
                while (from.x != to.x && from.y != to.y) {
                    Point corner;
                    if (from.x == b.minimumX && from.y != b.minimumY) corner = {b.minimumX, b.minimumY};
                    else if (from.y == b.minimumY && from.x != b.maximumX - 1) corner = {b.maximumX - 1, b.minimumY};
                    else if (from.x == b.maximumX - 1 && from.y != b.maximumY - 1)
                        corner = {b.maximumX - 1, b.maximumY - 1};
                    else corner = {b.minimumX, b.maximumY - 1};
                    DrawStraight(from, corner, zoneIndex, level);
                    zone->boundary.push_back(from);
                    from = corner;
                }
                DrawStraight(from, to, zoneIndex, level);
                zone->boundary.push_back(from);
            }
        } while (vertex != first);
    }

    void FillZoneArea(Zone& zone, HalfEdge* first) {
        const int32_t zoneIndex = zone.templateZone->zoneIndex;
        MapPosition p = zone.levelPosition;
        if (p.x < 0 || p.x >= l.width || p.y < 0 || p.y >= l.height) {
            int32_t bestClearance = 0;
            Point best{-1, 0};
            HalfEdge* edge = first;
            do {
                edge = edge->next;
                const Point q = edge->twin->site;
                if (q.x >= 1 && q.x < l.width - 1 && q.y >= 1 && q.y < l.height - 1) {
                    const int32_t clearance =
                        std::min(std::min(std::min(q.x, l.width - q.x - 1), q.y), l.height - q.y - 1);
                    if (clearance > bestClearance) bestClearance = clearance, best = q;
                }
            } while (edge != first);
            if (best.x < 0) return;
            const Point c = ClipBoundaryPoint({0, 0, l.width, l.height}, {p.x, p.y}, best);
            p.x = c.x, p.y = c.y;
        }
        std::vector<MapPosition> pending{p};
        MapPosition upper, lower;
        while (!pending.empty()) {
            p = pending.back();
            pending.pop_back();
            bool upperSpan = false, lowerSpan = false;
            while (p.x > 0 && l.Item(p.x - 1, p.y, p.z).zone == -1) --p.x;
            while (p.x < l.width && l.Item(p.x, p.y, p.z).zone == -1) {
                MapCell& c = l.Item(p.x, p.y, p.z);
                c.zone = int8_t(zoneIndex);
                if (l.waterContent != kWaterIslands || p.z == 1) c.paintZoneTerrain = true;
                if (p.y > 0) {
                    if (l.Item(p.x, p.y - 1, p.z).zone == -1) {
                        if (!upperSpan) upper = {p.x, p.y - 1, p.z}, upperSpan = true;
                    } else if (upperSpan) {
                        upperSpan = false;
                        pending.push_back(upper);
                    }
                }
                if (p.y < l.height - 1) {
                    if (l.Item(p.x, p.y + 1, p.z).zone == -1) {
                        if (!lowerSpan) lower = {p.x, p.y + 1, p.z}, lowerSpan = true;
                    } else if (lowerSpan) {
                        lowerSpan = false;
                        pending.push_back(lower);
                    }
                }
                ++p.x;
            }
            if (upperSpan) pending.push_back(upper);
            if (lowerSpan) pending.push_back(lower);
        }
    }

    // Work items kept with descending costs; pop_back takes the cheapest.
    static void Insert(std::vector<Zone*>& zones, std::vector<int32_t>& costs, Zone* zone, int32_t cost) {
        int32_t first = 0, last = int32_t(zones.size());
        while (first < last) {
            const int32_t middle = (first + last) >> 1;
            if (cost < costs[size_t(middle)]) first = middle + 1;
            else last = middle;
        }
        costs.insert(costs.begin() + first, cost);
        zones.insert(zones.begin() + first, zone);
    }

    void PropagateZoneDistances(Zone* zone) {
        std::vector<Zone*> pending;
        std::vector<int32_t> costs;
        const size_t columns = zone->zoneDistances.size();
        for (size_t column = 0; column < columns; ++column) {
            pending.push_back(zone);
            costs.push_back(0);
            while (!pending.empty()) {
                Zone* current = pending.back();
                pending.pop_back();
                costs.pop_back();
                const int32_t distance = current->zoneDistances[column] + 1;
                for (const ZoneConnection& c : current->templateZone->connections) {
                    Zone* next = l.zones[size_t(c.destination->zoneIndex)].get();
                    if (next->zoneDistances[column] > distance) {
                        next->zoneDistances[column] = int16_t(distance);
                        Insert(pending, costs, next, distance);
                    }
                }
            }
        }
    }

    static void InitializeDistances(Zone& z, int32_t originalZones) {
        z.zoneDistances.resize(size_t(originalZones));
        for (int32_t c = originalZones; c--;) z.zoneDistances[size_t(c)] = 32000;
        if (z.templateZone->zoneIndex < originalZones) z.zoneDistances[size_t(z.templateZone->zoneIndex)] = 0;
    }

    HalfEdge* FindEdgeTo(HalfEdge* first, const Zone* destination) {
        HalfEdge* edge = first;
        do {
            edge = edge->next;
            if (edge->twin->zone == destination) break;
        } while (edge != first);
        return edge;
    }

    static void Connect(TemplateZone* a, TemplateZone* b, uint8_t connected) {
        ZoneConnection c;
        c.destination = b;
        c.value = 0;
        c.unguarded = 1;
        c.placeBorderObjects = 0;
        c.connected = connected;
        a->connections.push_back(c);
        c.destination = a;
        b->connections.push_back(c);
    }

    void JoinExtraZones(int32_t originalZones, Voronoi& diagram) {
        const Bounds b{0, 0, l.width, l.height};
        for (size_t i = size_t(originalZones); i < l.zones.size(); ++i) {
            Zone* zone = l.zones[i].get();
            HalfEdge* first = diagram.Locate({zone->levelPosition.x, zone->levelPosition.y});
            for (size_t o = i + 1; o < l.zones.size(); ++o) {
                Zone* destination = l.zones[o].get();
                if (destination->levelPosition.z != zone->levelPosition.z) continue;
                HalfEdge* edge = FindEdgeTo(first, destination);
                if (edge->twin->zone != destination) continue;
                if (b.Contains(ClipBoundaryPoint(b, edge->vertex, edge->previous->vertex)))
                    Connect(zone->templateZone, destination->templateZone, 1);
            }
        }
        for (auto& z : l.zones) InitializeDistances(*z, originalZones);
        for (int32_t i = 0; i < originalZones; ++i) PropagateZoneDistances(l.zones[size_t(i)].get());
        for (size_t i = size_t(originalZones); i < l.zones.size(); ++i) {
            Zone* zone = l.zones[i].get();
            HalfEdge* first = diagram.Locate({zone->levelPosition.x, zone->levelPosition.y});
            for (int32_t o = 0; o < originalZones; ++o) {
                Zone* destination = l.zones[size_t(o)].get();
                if (destination->levelPosition.z != zone->levelPosition.z) continue;
                HalfEdge* edge = FindEdgeTo(first, destination);
                if (edge->twin->zone != destination) continue;
                int32_t column = 0;
                for (; column < originalZones; ++column)
                    if (column != o && destination->zoneDistances[size_t(column)] >
                                           zone->zoneDistances[size_t(column)] + 1)
                        break;
                if (column < originalZones) continue;
                Connect(zone->templateZone, destination->templateZone, 0);
                PropagateZoneDistances(destination);
            }
        }
    }

    void Build(int32_t level) {
        Voronoi diagram;
        for (const auto& z : l.zones)
            if (z->levelPosition.z == level) diagram.AddSite({z->levelPosition.x, z->levelPosition.y}, z.get());
        const int32_t originalZones = int32_t(l.zones.size());
        if (level == 1 || l.waterContent != kWaterNone) {
            // The stack test zone: kind junction, index -1; the original (GOG 0x53e050) never writes its other
            // fields. Its allowed towns (+0x41, [ebp-0x123]..[ebp-0x11b]) hold what the last heap call of
            // initializeZones' zone positioning left at that depth (free's / _unlock's return addresses, RMG-23a):
            // never all zero in any measured run, so its constructor (0x5329e0) always takes the rand() of
            // selectAllowedTown (0x532a5b). The chosen town is never read (canPlaceZone looks at the alignment of
            // human and computer zones only), so the residue is modelled by the bytes of free's return address
            // 0x0061960a in towns 3..6; only the one draw matters.
            TemplateZone testSlot;
            testSlot.zoneIndex = -1;
            testSlot.kind = kZoneJunction;
            testSlot.size = 0;
            std::copy(std::begin(kTestSlotResidue), std::end(kTestSlotResidue), testSlot.allowedTowns);
            Zone testZone(&testSlot, rng);
            Zone* added = nullptr;
            for (int32_t i = 0; i < originalZones; ++i) {
                Zone* current = l.zones[size_t(i)].get();
                if (current->levelPosition.z != level) continue;
                const int32_t radius = current->scaledSize;
                testSlot.size = radius;
                MapPosition position = current->levelPosition;
                for (int d = 0; d < kRmgRadialDirectionCount; d += kRmgRadialDirectionCount / kRmgDirectionCount) {
                    const double dx = radius * kCosines[d];
                    position.x = int32_t(current->levelPosition.x + dx * 2);
                    const double dy = radius * kSines[d];
                    position.y = int32_t(current->levelPosition.y + dy * 2);
                    if (position.x < 0 && position.x < dx) continue;
                    if (position.x >= l.width && position.x >= l.width + dx) continue;
                    if (position.y < 0 && position.y < dy) continue;
                    if (position.y >= l.height && position.y >= l.height + dy) continue;
                    testZone.levelPosition = position;
                    if (!CanPlaceZone(l, testZone)) continue;
                    if (position.z == 0) {
                        auto slot = std::make_unique<TemplateZone>();
                        slot->zoneIndex = int32_t(t.zones.size());
                        slot->size = radius;
                        slot->playerIndex = -1;
                        slot->treasure[0] = {100, 1000, 5};
                        slot->treasure[1] = {2000, 6000, 1};
                        slot->kind = kZoneJunction;
                        // The new'd slot's allowed towns are uninitialized in the original too (heap reuse decides
                        // whether a rand() is taken: not reproducible, RMG-23a); fresh zero memory here, no rand().
                        auto zone = std::make_unique<Zone>(slot.get(), rng);
                        zone->terrain = kTerrainWater;
                        zone->levelPosition = position;
                        added = zone.get();
                        t.zones.push_back(std::move(slot));
                        l.zones.push_back(std::move(zone));
                    }
                    diagram.AddSite({position.x, position.y}, added);
                }
            }
        }
        diagram.BuildVertices();
        for (size_t i = 0; i < l.zones.size(); ++i) {
            const Zone& z = *l.zones[i];
            if (z.levelPosition.z != level) continue;
            TraceZoneBoundary(diagram.Locate({z.levelPosition.x, z.levelPosition.y}),
                              int32_t(i) < originalZones && (l.waterContent != kWaterIslands || level == 1));
        }
        for (auto& z : l.zones) {
            if (z->levelPosition.z != level) continue;
            FillZoneArea(*z, diagram.Locate({z->levelPosition.x, z->levelPosition.y}));
        }
        JoinExtraZones(originalZones, diagram);
    }
};

constexpr int32_t kTerrainRock = 9;

struct Painter {
    ZoneLayout& l;
    Random& rng;

    void CalculateZoneBounds() {
        for (int32_t z = 0; z < l.levels; ++z)
            for (int32_t y = 0; y < l.height; ++y)
                for (int32_t x = 0; x < l.width; ++x) {
                    const int8_t zone = l.Item(x, y, z).zone;
                    if (zone < 0) continue;
                    ZoneBounds& b = l.zones[size_t(zone)]->bounds;
                    b.minimumX = std::min(b.minimumX, x);
                    b.minimumY = std::min(b.minimumY, y);
                    b.maximumX = std::max(b.maximumX, x + 1);
                    b.maximumY = std::max(b.maximumY, y + 1);
                }
    }

    void RecenterZone(Zone& zone) {
        const ZoneBounds b = zone.bounds;
        const int32_t z = zone.levelPosition.z;
        const int32_t zoneIndex = zone.templateZone->zoneIndex;
        int32_t count = 0, tx = 0, ty = 0;
        for (int32_t y = b.minimumY; y < b.maximumY; ++y)
            for (int32_t x = b.minimumX; x < b.maximumX; ++x)
                if (l.Item(x, y, z).zone == zoneIndex) ++count, tx += x, ty += y;
        if (count) zone.levelPosition = {tx / count, ty / count, z};
    }

    void DrawIslandBoundary(Point from, Point to, int32_t zoneIndex, int32_t level, int32_t roughness) {
        std::vector<Point> pending{to};
        while (!pending.empty()) {
            to = pending.back();
            pending.pop_back();
            Point mid{(from.x + to.x + 1) / 2, (from.y + to.y + 1) / 2};
            if (mid != from && mid != to) {
                const Point perpendicular{-(to.y - from.y), to.x - from.x};
                const int32_t length = VectorLength(perpendicular.x, perpendicular.y);
                if (length > 1) {
                    const int32_t limit = std::min(length / 2, roughness);
                    const int32_t displacement = rng.Next() % limit - limit / 2;  // limit <= 0: the original faults
                    mid.x += perpendicular.x * displacement / length;
                    mid.y += perpendicular.y * displacement / length;
                }
                pending.push_back(to);
                pending.push_back(mid);
            } else {
                const int32_t x = std::min(std::max(from.x, 0), l.width - 1);
                const int32_t y = std::min(std::max(from.y, 0), l.height - 1);
                MapCell& c = l.Item(x, y, level);
                if (c.zone == zoneIndex) c.paintZoneTerrain = true;
                from = to;
            }
        }
    }

    void FillIslandInterior(const Zone& zone) {
        const int32_t zoneIndex = zone.templateZone->zoneIndex;
        std::vector<MapPosition> pending{zone.levelPosition};
        while (!pending.empty()) {
            const MapPosition p = pending.back();
            pending.pop_back();
            for (int d = 0; d < kRmgDirectionCount; d += kRmgCardinalStep) {
                const MapPosition n{p.x + kRmgDirections[d][0], p.y + kRmgDirections[d][1], p.z};
                if (n.x < 0 || n.x >= l.width || n.y < 0 || n.y >= l.height) continue;
                MapCell& c = l.Item(n.x, n.y, n.z);
                if (c.paintZoneTerrain || c.zone != zoneIndex) continue;
                c.paintZoneTerrain = true;
                pending.push_back(n);
            }
        }
    }

    // A boundary vertex moved towards the centre by max(4, length / 4), at most length / 2.
    static Point Inset(Point p, const MapPosition& center) {
        int32_t dx = center.x - p.x, dy = center.y - p.y;
        const int32_t length = VectorLength(dx, dy);
        if (length > 0) {
            int32_t displacement = std::max(4, length / 4);
            displacement = std::min(displacement, length / 2);
            dx = dx * displacement / length;
            dy = dy * displacement / length;
            p.x += dx, p.y += dy;
        }
        return p;
    }

    void InsetIslandZone(Zone& zone) {
        const int32_t zoneIndex = zone.templateZone->zoneIndex;
        const MapPosition center = zone.levelPosition;
        int32_t count = int32_t(zone.boundary.size());
        Point point = Inset(zone.boundary[0], center);
        while (count--) {
            const Point previous = point;
            point = Inset(zone.boundary[size_t(count)], center);
            DrawIslandBoundary(point, previous, zoneIndex, center.z, zone.scaledSize / 2);
        }
        FillIslandInterior(zone);
    }

    void Paint() {
        CalculateZoneBounds();
        for (auto& z : l.zones) {
            RecenterZone(*z);
            if (l.waterContent == kWaterIslands && z->levelPosition.z == 0) InsetIslandZone(*z);
        }
        if (l.levels > 1) {
            LevelView view(l, 1);
            TerrainPainter brush(&view, kTerrainRock, 4, rng);
            brush.PaintRectangle(0, 0, uint32_t(l.width), uint32_t(l.height));
            l.Advance(12500);
        }
        {
            LevelView view(l, 0);
            TerrainPainter brush(&view, kTerrainWater, 4, rng);
            brush.PaintRectangle(0, 0, uint32_t(l.width), uint32_t(l.height));
        }
        // 15800 / the zones (the original divides by zero without zones; initializeZones never leaves none).
        const int32_t progressSteps = l.zones.empty() ? 0 : 15800 / int32_t(l.zones.size());
        for (size_t i = 0; i < l.zones.size(); ++i) {
            const Zone& z = *l.zones[i];
            if (z.terrain == kTerrainWater) continue;
            const ZoneBounds b = z.bounds;
            const int32_t level = z.levelPosition.z;
            LevelView view(l, level);
            TerrainPainter brush(&view, z.terrain, 4, rng);
            for (int32_t y = b.minimumY; y < b.maximumY; ++y)
                for (int32_t x = b.minimumX; x < b.maximumX; ++x) {
                    const MapCell& c = l.Item(x, y, level);
                    if (c.zone == int32_t(i) && c.paintZoneTerrain) brush.PaintRectangle(uint32_t(x), uint32_t(y), 1, 1);
                }
            l.Advance(progressSteps);
        }
    }
};

}  // namespace

const int32_t kRmgDirections[kRmgDirectionCount][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};

void BuildZoneBoundaries(ZoneLayout& layout, Template& t, int32_t level, Random& rng) {
    Builder{layout, t, rng}.Build(level);
}

void PaintZoneTerrain(ZoneLayout& layout, Random& rng) { Painter{layout, rng}.Paint(); }

}  // namespace h3::rmg
