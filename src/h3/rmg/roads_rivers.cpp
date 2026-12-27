// The generator's roads between towns and shipyards, and rivers from water wheels to joins and outlets.
// Reference: GOG HEROES3.EXE (homm3-decomp src/rmg.cpp; the adapters type_road_map 0x532360.. and type_river_map
// 0x532520..).
#include <cstdio>

#include "h3/rmg/generator.h"
#include "h3/rmg/line_painter.h"
#include "h3/rmg/rmg_ids.h"

namespace h3::rmg {

namespace {

using O = content::ObjectType;
constexpr int32_t kTerrainSnow = kRmgTerrainSnow, kTerrainWater = kRmgTerrainWater, kTerrainRock = kRmgTerrainRock;
constexpr int32_t kObjLithOneWayEntrance = content::Raw(O::MonolithOneWayEntrance),
                  kObjLithOneWayExit = content::Raw(O::MonolithOneWayExit),
                  kObjLithTwoWay = content::Raw(O::MonolithTwoWay), kObjMine = content::Raw(O::Mine),
                  kObjUndergroundGate = content::Raw(O::SubterraneanGate), kObjWaterWheel = content::Raw(O::WaterWheel),
                  kObjLake = content::Raw(O::Lake), kObjMountain = content::Raw(O::Mountain),
                  kObjRiverDelta = content::Raw(O::RiverDelta);
constexpr int32_t kGemsMine = content::Raw(content::Resource::Gems);  // a mine's subtype is its resource
// The river-layer line types the generator paints (ERmgRiverType).
constexpr int32_t kRiverClear = 1, kRiverIcy = 2;
constexpr int32_t kCardinalCount = kRmgDirectionCount / kRmgCardinalStep;  // 4: E, S, W, N
constexpr uint8_t kCardinalMask = (1 << kCardinalCount) - 1;  // MapCell::blockedDirections: a bit per cardinal

// type_road_map over one level (setTile 0x532360, setLineType 0x5323d0, getTile 0x532410, getLineType 0x532480,
// getTerrain 0x5324b0, getSize 0x532790).
class RoadView : public LineMap {
public:
    RoadView(CellGrid& g, int32_t level) : g_(g), level_(level) {}
    void SetTile(const TilePoint& p, const TerrainTile& t) override {
        MapCell& c = Cell(p);
        c.roadType = int8_t(t.terrain), c.roadFrame = int8_t(t.frame), c.roadFlipX = t.flipX, c.roadFlipY = t.flipY;
    }
    void SetLineType(const TilePoint& p, int32_t value) override { Cell(p).roadType = int8_t(value); }
    TilePoint Size() override { return {uint32_t(g_.width), uint32_t(g_.height)}; }
    TerrainTile GetTile(const TilePoint& p) override {
        const MapCell& c = Cell(p);
        return {c.roadType, c.roadFrame, c.roadFlipX, c.roadFlipY};
    }
    int32_t GetLineType(const TilePoint& p) override { return Cell(p).roadType; }
    int32_t GetTerrain(const TilePoint& p) override { return Cell(p).terrain; }

private:
    MapCell& Cell(const TilePoint& p) { return g_.Item(int32_t(p.x), int32_t(p.y), level_); }
    CellGrid& g_;
    int32_t level_;
};

// type_river_map over one level (setTile 0x532520, setLineType 0x532730, getTile 0x5327c0, getLineType 0x532830,
// getTerrain 0x532860): a river marks its 3x3 cells near a river and clears the outlet targets without a river in
// its 5x5.
class RiverView : public LineMap {
public:
    RiverView(CellGrid& g, int32_t level) : g_(g), level_(level) {}
    void SetTile(const TilePoint& p, const TerrainTile& t) override {
        MapCell& c = Cell(p);
        c.riverType = int8_t(t.terrain), c.riverFrame = int8_t(t.frame), c.riverFlipX = t.flipX, c.riverFlipY = t.flipY;
        c.riverJoinTarget = t.terrain != 0;
        if (!t.terrain) return;
        const int32_t x = int32_t(p.x), y = int32_t(p.y);
        for (int32_t ny = std::max(y - 1, 0); ny < std::min(y + 2, g_.height); ++ny)
            for (int32_t nx = std::max(x - 1, 0); nx < std::min(x + 2, g_.width); ++nx)
                g_.Item(nx, ny, level_).nearRiver = true;
        for (int32_t ny = std::max(y - 2, 0); ny < std::min(y + 3, g_.height); ++ny)
            for (int32_t nx = std::max(x - 2, 0); nx < std::min(x + 3, g_.width); ++nx) {
                MapCell& n = g_.Item(nx, ny, level_);
                if (n.riverType == 0) n.riverOutletTarget = false;
            }
    }
    void SetLineType(const TilePoint& p, int32_t value) override {
        MapCell& c = Cell(p);
        c.riverType = int8_t(value);
        c.riverJoinTarget = value != 0;
    }
    TilePoint Size() override { return {uint32_t(g_.width), uint32_t(g_.height)}; }
    TerrainTile GetTile(const TilePoint& p) override {
        const MapCell& c = Cell(p);
        return {c.riverType, c.riverFrame, c.riverFlipX, c.riverFlipY};
    }
    int32_t GetLineType(const TilePoint& p) override { return Cell(p).riverType; }
    int32_t GetTerrain(const TilePoint& p) override { return Cell(p).terrain; }

private:
    MapCell& Cell(const TilePoint& p) { return g_.Item(int32_t(p.x), int32_t(p.y), level_); }
    CellGrid& g_;
    int32_t level_;
};

MapPosition Step(const MapPosition& p, int32_t d) {
    return {p.x + kRmgDirections[d][0], p.y + kRmgDirections[d][1], p.z};
}

TilePoint Tile(const MapPosition& p) { return {uint32_t(p.x), uint32_t(p.y)}; }

}  // namespace

MapCell& Generator::Walk(const MapPosition& p, const char* site) {
    if (p.x < 0 || p.x >= width || p.y < 0 || p.y >= height || p.z < 0 || p.z >= levels) {
        constexpr size_t kTextSize = 96;  // the diagnostic text: the call site and the off-map predecessor
        static char text[kTextSize];
        std::snprintf(text, sizeof text, "predecessor off the map (%s): %d,%d,%d", site, p.x, p.y, p.z);
        throw NotReproduced{text};
    }
    return Item(p);
}

void Generator::ResetMovementCosts() {
    for (MapCell& c : cells) c.SetMovement(32000, -1, -1, -1);
}

void Generator::BuildRoadCostMap(MapPosition position) {
    std::vector<MapPosition> open{position};
    std::vector<int32_t> costs{0};
    Item(position).SetMovement(0, -1, -1, -1);
    while (!open.empty()) {
        position = open.back();
        costs.pop_back();
        open.pop_back();
        const MapCell& c = Item(position);
        const int32_t positionCost = c.cost;
        const bool currentHasRoad = c.roadType != 0;
        int32_t direction = kRmgDirectionCount;
        if (c.objectEntrance) {
            if (c.objects.empty()) throw NotReproduced{"entrance without object"};
            const map::ObjectTypeRecord& t = Type(c.objects[0]);
            const game::ObjectTypeTraits& traits = Traits(t.type);
            if (!traits.exitTop && !traits.canBeRemoved) direction = kRmgDirectionNorthWest;
            auto viaMonoliths = [&](const std::vector<Object*>& monoliths) {
                for (Object* destination : monoliths) {
                    if (Type(destination).subtype != t.subtype) continue;
                    const MapPosition next = destination->position;
                    MapCell& n = Item(next);
                    const int32_t nextCost = positionCost + 50;
                    if (n.cost <= nextCost) continue;
                    n.SetMovement(nextCost, position.x, position.y, position.z);
                    InsertWorkItem(open, costs, next, nextCost);
                }
            };
            switch (t.type) {
            case kObjLithOneWayEntrance:
            case kObjLithOneWayExit:
                viaMonoliths(monolithsOneWay);
                break;
            case kObjLithTwoWay:
                viaMonoliths(monolithsTwoWay);
                break;
            case kObjUndergroundGate: {
                const MapPosition next{position.x, position.y, 1 - position.z};
                MapCell& n = Item(next);
                const int32_t nextCost = positionCost + 1;
                if (nextCost < n.cost) {
                    n.SetMovement(nextCost, position.x, position.y, position.z);
                    InsertWorkItem(open, costs, next, nextCost);
                }
                break;
            }
            default:
                break;
            }
        }
        while (direction--) {
            const MapPosition next = Step(position, direction);
            if (next.x < 0 || next.x >= width || next.y < 0 || next.y >= height) continue;
            MapCell& n = Item(next);
            if (n.terrain == kTerrainWater || !n.IsPassable()) continue;
            if (n.objectEntrance) {
                if (n.objects.empty()) throw NotReproduced{"entrance without object"};
                const game::ObjectTypeTraits& traits = Traits(Type(n.objects[0]).type);
                if (traits.cannotEnter && !traits.canBeRemoved) continue;
                if (!traits.exitTop && !traits.canBeRemoved && direction > 0 && direction < 4) continue;
            }
            int32_t nextCost = currentHasRoad && n.roadType ? 2 : 20;
            if (direction & 1) nextCost *= 3;
            nextCost += positionCost;
            if (nextCost >= n.cost) continue;
            n.SetMovement(nextCost, position.x, position.y, position.z);
            InsertWorkItem(open, costs, next, nextCost);
        }
    }
}

bool Generator::PaintRoad(MapPosition position, int32_t roadType) {
    bool painted = false;
    for (;;) {
        const int32_t level = position.z;
        MapPosition previous = position;
        while (true) {
            const MapCell& existing = Walk(position, "paintRoad existing");
            if (existing.roadType != roadType) break;
            if (existing.cost == 0) return painted;
            previous = position;
            position = {existing.previousX, existing.previousY, existing.previousZ};
        }
        if (position.z != level) continue;
        position = previous;
        RoadView view(*this, level);
        LinePainter painter(&view, RoadPatterns(), roadType, Tile(position), rng);
        painted = true;
        for (;;) {
            const MapCell& c = Walk(position, "paintRoad run");
            if (c.cost == 0) return painted;
            position = {c.previousX, c.previousY, c.previousZ};
            if (position.z != level || (previous.x != position.x && previous.y != position.y)) break;
            painted = true;
            painter.DrawTo(Tile(position));
            previous = position;
        }
    }
}

void Generator::CreateRoads() {
    // HD's HiHook on the rand() call answers with the kind drawn at Begin: no draw here.
    const int32_t roadType = hd.roadType == HdMapSetup::kOriginalRoads ? rng.Next() % 3 + 1 : hd.roadType;
    if (roadTargets.empty()) throw NotReproduced{"no road targets"};
    for (size_t first = 0; first < roadTargets.size() - 1; ++first) {
        const MapPosition source = roadTargets[first];
        ResetMovementCosts();
        BuildRoadCostMap(source);
        for (size_t second = first + 1; second < roadTargets.size(); ++second) {
            const MapPosition destination = roadTargets[second];
            if (Item(destination).cost <= 30000 && PaintRoad(destination, roadType) &&
                second < roadTargets.size() - 1) {
                ResetMovementCosts();
                BuildRoadCostMap(source);
                Advance(1000);
            }
        }
        Advance(1000);
    }
}

void Generator::CreateRiverToJoin(MapPosition source) {
    ResetMovementCosts();
    std::vector<MapPosition> open{source};
    std::vector<int32_t> costs{0};
    MapCell* c = &Item(source);
    c->SetMovement(0, -1, -1, -1);
    const bool sourceIsSnow = c->terrain == kTerrainSnow;
    const int32_t riverType = sourceIsSnow ? kRiverIcy : kRiverClear;
    MapPosition position, next;
    while (!open.empty()) {
        position = open.back();
        costs.pop_back();
        open.pop_back();
        c = &Item(position);
        const int32_t positionCost = c->cost;
        for (int32_t d = 0; d < kRmgDirectionCount; d += kRmgCardinalStep) {
            next = Step(position, d);
            if (next.x < 0 || next.x >= width || next.y < 0 || next.y >= height) continue;
            c = &Item(next);
            if (c->terrain == kTerrainWater || c->terrain == kTerrainRock ||
                (c->terrain == kTerrainSnow) != sourceIsSnow)
                continue;
            int32_t nextCost = positionCost + (rng.Next() & 31) + 1;
            if (c->roadType) nextCost += 30;
            if (nextCost >= c->cost) continue;
            c->SetMovement(nextCost, position.x, position.y, position.z);
            InsertWorkItem(open, costs, next, nextCost);
            if (c->riverJoinTarget) {
                open.clear();
                break;
            }
        }
    }
    if (!c->riverJoinTarget) return;
    RiverView view(*this, next.z);
    LinePainter painter(&view, RiverPatterns(), riverType, Tile(next), rng);
    while (c->cost > 0) {
        position = {c->previousX, c->previousY, c->previousZ};
        c = &Walk(position, "createRiverToJoin");
        painter.DrawTo(Tile(position));
    }
}

void Generator::MarkRiverCoastTarget(MapPosition position, int32_t direction) {
    auto inside = [&](const MapPosition& p) { return !(p.x < 0 || p.x > width || p.y < 0 || p.y >= height); };
    MapPosition point = Step(position, (direction + kRmgCardinalStep) & kRmgDirectionMask);
    const int32_t sx = kRmgDirections[(direction - kRmgCardinalStep) & kRmgDirectionMask][0],
                  sy = kRmgDirections[(direction - kRmgCardinalStep) & kRmgDirectionMask][1];
    for (int32_t i = 0; i < 3; ++i) {
        if (!inside(point)) return;
        if (Item(point).terrain != kTerrainWater) return;
        point.x += sx, point.y += sy;
    }
    point = Step(position, (direction + 1) & kRmgDirectionMask);
    for (int32_t i = 0; i < 3; ++i) {
        if (!inside(point)) return;
        const MapCell& c = Item(point);
        if (c.terrain == kTerrainWater || c.objectEntrance) return;
        point.x += sx, point.y += sy;
    }
    point = Step(position, direction);
    MapCell* c = nullptr;
    for (int32_t i = 0; i < 4; ++i) {
        if (!inside(point)) return;
        c = &Item(point);
        if (c->terrain == kTerrainWater || c->objectEntrance) return;
        point = Step(point, direction);
    }
    const int32_t opposite = ((direction - kRmgHalfTurn) >> 1) & (kCardinalCount - 1);
    c->blockedDirections = uint8_t((c->blockedDirections | (1 << opposite)) & kCardinalMask);
    c->riverOutletTarget = true;
}

void Generator::MarkRiverOutletTargets() {
    MapPosition p;
    for (p.z = 0; p.z < levels; ++p.z)
        for (p.y = 0; p.y < height; ++p.y)
            for (p.x = 0; p.x < width; ++p.x)
                if (Item(p).terrain == kTerrainWater)
                    for (int32_t d = 0; d < kRmgDirectionCount; d += kRmgCardinalStep) MarkRiverCoastTarget(p, d);
    for (p.z = 0; p.z < levels; ++p.z) {
        for (p.y = 0; p.y < height; ++p.y) {
            Item(0, p.y, p.z).riverOutletTarget = true;
            Item(width - 1, p.y, p.z).riverOutletTarget = true;
        }
        for (p.x = 0; p.x < width; ++p.x) {
            Item(p.x, 0, p.z).riverOutletTarget = true;
            Item(p.x, height - 1, p.z).riverOutletTarget = true;
        }
    }
    Advance(1000);
}

void Generator::CreateRiverToOutlet(MapPosition source) {
    ResetMovementCosts();
    std::vector<MapPosition> open;
    std::vector<int32_t> costs;
    open.push_back(source);
    costs.push_back(0);
    MapCell* c = &Item(source);
    c->SetMovement(0, -1, -1, -1);
    const bool sourceIsSnow = c->terrain == kTerrainSnow;
    const int32_t riverType = sourceIsSnow ? kRiverIcy : kRiverClear;
    --source.y;
    open.push_back(source);
    costs.push_back(0);
    Item(source).SetMovement(0, -1, -1, -1);
    ++source.x;
    open.push_back(source);
    costs.push_back(0);
    c = &Item(source);
    c->SetMovement(0, -1, -1, -1);
    MapPosition position, next;
    int32_t direction;
    while (!open.empty()) {
        position = open.back();
        costs.pop_back();
        open.pop_back();
        c = &Item(position);
        const int32_t positionCost = c->cost;
        for (direction = 0; direction < kRmgDirectionCount; direction += kRmgCardinalStep) {
            next = Step(position, direction);
            if (next.x < 0 || next.x >= width || next.y < 0 || next.y >= height) continue;
            c = &Item(next);
            if (c->terrain == kTerrainWater || c->terrain == kTerrainRock || c->nearRiver ||
                (c->terrain == kTerrainSnow) != sourceIsSnow)
                continue;
            int32_t nextCost = positionCost + (rng.Next() & 31) + 1;
            if (c->roadType) nextCost += 30;
            if (nextCost >= c->cost) continue;
            const int32_t opposite = ((direction - kRmgHalfTurn) >> 1) & (kCardinalCount - 1);
            if (c->blockedDirections & (1 << opposite)) continue;
            c->SetMovement(nextCost, position.x, position.y, position.z);
            InsertWorkItem(open, costs, next, nextCost);
            if (c->riverOutletTarget) {
                open.clear();
                break;
            }
        }
    }
    if (!c->riverOutletTarget) return;
    c->riverOutletTarget = true;
    position = next;
    RiverView view(*this, next.z);
    LinePainter painter(&view, RiverPatterns(), riverType, Tile(next), rng);
    if (c->blockedDirections) {
        for (direction = 0; direction < kCardinalCount; ++direction)
            if (c->blockedDirections & (1 << direction)) break;
        static const int32_t kDeltaOffsets[4][2] = {{4, 1}, {1, 4}, {-2, 1}, {1, -2}};  // 0x69ce28
        static const int32_t kLandDeltaIndex[4] = {2, 0, 3, 1};                         // 0x6409a0
        static const int32_t kSnowDeltaIndex[4] = {7, 5, 4, 6};                         // 0x6409b0
        int32_t deltaIndex = sourceIsSnow ? kSnowDeltaIndex[direction] : kLandDeltaIndex[direction];
        const int32_t landType = c->terrain;
        std::vector<Prototype*>& deltas = prototypes[kObjRiverDelta];
        size_t index = 0;
        for (; index < deltas.size(); ++index)
            if (((deltas[index]->type->editorTerrains >> landType) & 1) && deltaIndex-- == 0) break;
        if (index == deltas.size()) return;
        Object* delta = NewObject(deltas[index]);
        AddObject(delta, {next.x + kDeltaOffsets[direction][0], next.y + kDeltaOffsets[direction][1], next.z});
        next = Step(next, direction * kRmgCardinalStep);
        painter.DrawTo(Tile(next));
        c = &Item(next);
        c->riverOutletTarget = true;
        painter.DrawTo(Tile(position));
        c = &Item(position);
    }
    while (c->cost > 0) {
        position = {c->previousX, c->previousY, c->previousZ};
        c = &Walk(position, "createRiverToOutlet");
        c->riverOutletTarget = true;
        painter.DrawTo(Tile(position));
    }
}

void Generator::MarkRiverJoinTargets() {
    for (Object* o : objects) {
        const map::ObjectTypeRecord& t = Type(o);
        if (t.type == kObjMountain || t.type == kObjLake || (t.type == kObjMine && t.subtype == kGemsMine)) {
            MapPosition p = o->position;
            int32_t ox, oy;
            if (t.hasEntrance) ox = t.entranceX, oy = t.entranceY;
            else ox = int32_t(uint32_t(t.width) / 2), oy = int32_t(uint32_t(t.height) / 2);
            p.x -= ox, p.y -= oy;
            if (p.x >= 0 && p.x < width && p.y >= 0 && p.y < height) Item(p).riverJoinTarget = true;
        }
    }
    Advance(1000);
}

void Generator::CreateRivers() {
    MarkRiverJoinTargets();
    MarkRiverOutletTargets();
    for (size_t i = 0; i < objects.size(); ++i) {
        const Object* o = objects[i];
        const map::ObjectTypeRecord& t = Type(o);
        if (t.type != kObjWaterWheel) continue;
        MapPosition p{o->position.x - t.entranceX, o->position.y - t.entranceY, o->position.z};
        CreateRiverToJoin(p);
        p.x -= 2;
        CreateRiverToOutlet(p);
        Advance(1000);
    }
}

}  // namespace h3::rmg
