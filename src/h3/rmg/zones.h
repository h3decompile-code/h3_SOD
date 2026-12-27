#pragma once
// The random map generator's zones and their layout on an abstract plane before the map is cut: every template zone
// becomes a zone placed next to an already placed zone it connects to (32 radial directions, or the other level),
// filtered by connections and the layout's extent, chosen with rand(); two more passes re-place every zone; then the
// positions are scaled to the map and each zone picks its terrain and creature town type. Reference: GOG HEROES3.EXE
// (homm3-decomp src/rmg.cpp): TRmgZone 0x5329e0, chooseTerrain 0x532ab0, canConnect 0x532bd0,
// TRmgTemplateZone::selectAllowedTown and TRmgZone::chooseCreatureTownType (inlined), canPlaceZone 0x53ad60,
// appendZonePositions 0x53ae80, getInitialZoneBounds 0x53b1f0, filterZonePositions 0x53b2f0, positionZone 0x53b970,
// initializeZones 0x53bcb0; getRmgDistance; the tables g_rmgDirectionCosines/Sines 0x682500/0x682600,
// g_rmgTownNativeTerrains 0x6408c8, g_rmgTerrainTownChoices 0x682450.
// TRmgZone is 0x414 bytes: templateZone +0, alignment +4, creatureTownType +8, terrain +0xc, levelPosition +0x10,
// scaledSize +0x1c, bounds +0x20 {minX, minY, maxX, maxY}, primaryTownEntrance +0x30, hasPrimaryTown +0x3c, ...
#include <cstdint>
#include <memory>
#include <vector>

#include "h3/core/random.h"
#include "h3/rmg/rmg_ids.h"
#include "h3/rmg/rmg_template.h"
#include "h3/rmg/terrain_painter.h"
#include "h3/rmg/voronoi.h"

namespace h3::rmg {

struct MapPosition {
    int32_t x = 0, y = 0, z = 0;
    MapPosition() = default;
    // TRmgMapPosition::TRmgMapPosition GOG 0x5355c0 (x, y, z).
    MapPosition(int32_t newX, int32_t newY, int32_t newZ) : x(newX), y(newY), z(newZ) {}
};

struct ZoneBounds {
    int32_t minimumX = 0, minimumY = 0, maximumX = 0, maximumY = 0;
};

struct Zone {
    TemplateZone* templateZone = nullptr;
    int32_t alignment = -1;
    int32_t creatureTownType = 0;
    int32_t terrain = 0;
    MapPosition levelPosition;
    int32_t scaledSize = 0;
    ZoneBounds bounds;
    MapPosition primaryTownEntrance;
    bool hasPrimaryTown = false;
    int32_t questPlacementScore = 0;     // +0x40
    int32_t objectCountByType[kRmgObjectTypeCount]{};
    std::vector<int16_t> zoneDistances;  // +0x3e4: steps through the connection graph to each original zone
    std::vector<Point> boundary;         // +0x3f4: the clipped polygon's vertices
    std::vector<Point> entrances;        // +0x404: connection entrances

    // TRmgZone::TRmgZone GOG 0x5329e0 (slot): the alignment is a random allowed town (rand() over the allowed ones), or -1.
    Zone(TemplateZone* slot, Random& rng);
    Zone(const Zone&) = default;
    Zone& operator=(const Zone&) = default;
    ~Zone();
    void ChooseTerrain(Random& rng);
    void ChooseCreatureTownType(bool expanded, Random& rng);
    bool CanConnect(const Zone& other) const;
};

struct Object;

// TRmgMapItem (0x30 bytes): objects +0x00 (vector), previousTile +0x10, m_movement +0x1c {cost: 16, zonePathCost: 16},
// m_zoneState +0x20 {objectDistance: 16, zone: 8 signed, connectionZone: 8 signed}, m_tile +0x24 {landType: 6,
// terrainFrame: 8, riverType: 4, riverFrame: 8, roadType: 4, all signed}, m_tileData +0x28 {roadFrame: 8 signed,
// blockedDirections: 4, connectionDirection: 3, the six flips (bits 15..20), coastal 21, objectEntrance 22,
// placementOutline 23, connectionVisited 24, passable 25, obstacleFill 26, pathClearance 27, paintZoneTerrain 28,
// riverJoinTarget 29, riverOutletTarget 30, nearRiver 31}, m_connection +0x2c {present: 1, guardColor: 4}. The
// defaults are TRmgMapItem::clear 0x530f10 on zeroed memory (water, frame 21).
struct MapCell {
    std::vector<Object*> objects;
    int32_t previousX = -1, previousY = 0, previousZ = 0;
    uint16_t cost = 32700, zonePathCost = 32700;
    uint16_t objectDistance = 32700;
    int8_t zone = -1, connectionZone = -1;
    int8_t terrain = kRmgTerrainWater, frame = kRmgWaterBaseFrame, riverType = 0, riverFrame = 0, roadType = 0, roadFrame = 0;
    uint8_t blockedDirections = 0, connectionDirection = 0;
    bool flipX = false, flipY = false, riverFlipX = false, riverFlipY = false, roadFlipX = false, roadFlipY = false;
    bool coastal = false, objectEntrance = false, placementOutline = false, connectionVisited = false;
    bool passable = true, obstacleFill = false, pathClearance = true, paintZoneTerrain = false;
    bool riverJoinTarget = false, riverOutletTarget = false, nearRiver = false;
    bool connectionPresent = false;
    uint8_t guardColor = 0;

    MapCell();
    // clear 0x530f10: keeps the previous tile's y/z and the guard colour.
    void Clear();
    // TRmgMapItem::setTerrain GOG 0x546940: the terrain, its frame and flips.
    void SetTerrain(int32_t newTerrain, int32_t newFrame, bool newFlipX, bool newFlipY) {
        terrain = int8_t(newTerrain), frame = int8_t(newFrame), flipX = newFlipX, flipY = newFlipY;
    }
    bool IsPassable() const { return passable && terrain != kRmgTerrainRock; }
    // setObstacleFill / setPathClearance: a border connection's cells keep their marks; setting one clears the other.
    void SetObstacleFill(bool v) {
        if (connectionPresent) return;
        obstacleFill = v;
        if (v) pathClearance = false;
    }
    void SetPathClearance(bool v) {
        if (connectionPresent) return;
        pathClearance = v;
        if (v) obstacleFill = false;
    }
    void SetMovement(int32_t newCost, int32_t x, int32_t y, int32_t z) {
        cost = uint16_t(newCost);
        previousX = x, previousY = y, previousZ = z;
    }
};

// A cell of zeroed memory (all fields and flags 0): what the port takes for the memory right after a map array.
MapCell ZeroedCell();

// type_random_map's cell array: getMapItem(x, y, z) without a bounds check. Coordinates off the array alias whatever
// memory is there in the original. The few cells right after the array are taken as zeroed memory that keeps what is
// written there (markRiverCoastTarget reads one past the last cell; the tests zero what operator new returns, with
// slack); other accesses off the array are counted (not reproducible) and get a scratch cell.
struct CellGrid {
    static constexpr int32_t kPhantomCells = 5;
    int32_t width = 72, height = 72, levels = 1;
    std::vector<MapCell> cells;  // width * height * levels, row by row, level by level
    std::vector<MapCell> phantom;
    int32_t strayWrites = 0;
    MapPosition firstStray;
    MapCell sink;
    CellGrid() = default;
    CellGrid(const CellGrid&) = default;
    CellGrid& operator=(const CellGrid&) = default;
    ~CellGrid();
    // type_random_map::type_random_map GOG 0x530fb0 (width, height, levels): the cell array, each cell constructed
    // (TRmgMapItem::TRmgMapItem).
    void Allocate(int32_t newWidth, int32_t newHeight, int32_t newLevels);
    // type_random_map::getMapItem (the three-coordinate form; the original indexes without a check).
    MapCell& Item(int32_t x, int32_t y, int32_t z) {
        const int64_t i = (int64_t(z) * height + y) * width + x;
        if (i < 0 || i >= int64_t(cells.size())) {
            const int64_t past = i - int64_t(cells.size());
            if (past >= 0 && past < kPhantomCells) {
                if (phantom.empty()) phantom.assign(kPhantomCells, ZeroedCell());
                return phantom[size_t(past)];
            }
            if (!strayWrites++) firstStray = {x, y, z};
            sink = MapCell{};
            return sink;
        }
        return cells[size_t(i)];
    }
    // type_random_map::getMapItem GOG 0x5378e0 (TRmgMapPosition).
    MapCell& Item(const MapPosition& p) { return Item(p.x, p.y, p.z); }
    // type_random_map::getMapItem GOG 0x546990 (x, y): the first level's cell.
    MapCell& Item(int32_t x, int32_t y) { return Item(x, y, 0); }
    // type_random_map::clear GOG 0x531140: every cell's clear.
    void ClearMap();
};

// type_progress_bar (vtable 0x6409c0; +4 the steps, +8 those done): the generator's progress report. The random map
// dialog's TRandomMapProgress derives the drawn bar from it (Advance is pure in the base).
class ProgressBar {
public:
    explicit ProgressBar(int32_t totalSteps);
    virtual ~ProgressBar();
    virtual void SetTotal(int32_t totalSteps);
    virtual void Advance(int32_t steps) = 0;
    int32_t steps = 0, done = 0;
};

// The generator state the layout reads and writes.
struct ZoneLayout : CellGrid {
    ProgressBar* progress = nullptr;  // m_progress (t_abstract_random_generator +4)
    // `if (m_progress) m_progress->advance(steps)`, at each of the original's points.
    void Advance(int32_t steps) {
        if (progress) progress->Advance(steps);
    }
    int32_t waterContent = kWaterNormal;
    int32_t mapVersion = kMapSod;
    int32_t playerIndexMap[kRmgPlayerCount + 1]{-1, -1, -1, -1, -1, -1, -1, -1, -1};  // +1-based template player -> seat
    int32_t townChoices[kRmgPlayerCount]{-1, -1, -1, -1, -1, -1, -1, -1};
    std::vector<std::unique_ptr<Zone>> zones;
    // m_opaque0f04 (+0xf04..+0xf23), the eight dwords after m_playerIndexMap (+0xee0): the constructor (0x537b10)
    // leaves them as the heap held them; generate's player map writes them when a slot search runs past the eight
    // seats (indices 9..16: each player after that takes the next index).
    int32_t playerIndexTail[kRmgPlayerCount]{-1, -1, -1, -1, -1, -1, -1, -1};
    bool playerIndexTailSet[kRmgPlayerCount] = {};
    int32_t nextObjectId = 1;  // m_nextObjectId (+0xf44): the constructor's 1, taken by each new town / object
    // m_playerIndexMap[index] read unchecked as the original does (index = a template player + 1; a modified
    // rmg.txt's ownership column reaches past the nine entries, DI2-Q7-2): 9..16 the m_opaque0f04 dwords
    // generate wrote it, 17..24 m_townChoices (+0xf24), 25 m_nextObjectId (+0xf44). NotReproduced for
    // the uninitialized dwords (9..16 generate did not write), a negative index and past +0xf44 (the constructor's
    // request fields, not modelled).
    int32_t PlayerIndexAt(int32_t index) const;
    // m_townChoices[player] read unchecked: 8 is m_nextObjectId (+0xf44); NotReproduced past it or below 0.
    int32_t TownChoiceAt(int32_t player) const;
};

int32_t RmgDistance(int32_t x1, int32_t y1, int32_t x2, int32_t y2);  // (int)sqrt(dx*dx + dy*dy)

// initializeZones. Without candidates for a zone the original computes rand() % 0 (a division fault).
void InitializeZones(ZoneLayout& layout, const Template& t, Random& rng);

// canPlaceZone 0x53ad60 (also used for the water zones of buildZoneBoundaries).
bool CanPlaceZone(const ZoneLayout& layout, const Zone& zone);

// buildZoneBoundaries 0x53e050 for one level: the Voronoi diagram of the level's zones (with water zones added around
// them on the surface when the map has water, and blank sites underground), the boundaries drawn into the map
// (traceZoneBoundary 0x53c390 with clipRmgBoundaryPoint 0x53cac0, drawIrregularZoneBoundary 0x53bff0,
// drawStraightZoneBoundary 0x53c220), the zones filled (fillZoneArea 0x53d380), then joinExtraZones 0x53dad0 with
// propagateZoneDistances 0x53d8e0. Added water zones extend the template (new template zones) and the layout. The
// original reads uninitialized memory in the added zones (their allowed towns) and in its stack test zone: this port
// takes it as zero.
void BuildZoneBoundaries(ZoneLayout& layout, Template& t, int32_t level, Random& rng);

// paintZoneTerrain 0x53e6a0: calculateZoneBounds 0x53bbb0, recenterZone 0x53d0d0 for every zone (and, with islands,
// insetIslandZone 0x53d1c0 on the surface: drawIslandBoundary 0x53cd30, fillIslandInterior 0x53cf50), rock over the
// underground, water over the surface, then each land zone's marked cells in its terrain (TTerrainPlacementOp,
// strength 4, one brush per zone).
void PaintZoneTerrain(ZoneLayout& layout, Random& rng);

// type_random_map as a TTerrainPlacementOp map over one level (type_random_map(getMapItem(0, 0, level), width,
// height): setTile 0x532190, setFrame 0x532200, getSize 0x532240, getTile 0x532260, getTerrain 0x5322c0, getFrame
// 0x5322f0).
class LevelView : public TerrainMap {
public:
    LevelView(CellGrid& g, int32_t level) : g_(g), level_(level) {}
    void SetTile(const TilePoint& p, const TerrainTile& t) override {
        Cell(p).SetTerrain(t.terrain, t.frame, t.flipX, t.flipY);
    }
    void SetFrame(const TilePoint& p, int32_t frame) override { Cell(p).frame = int8_t(frame); }
    TilePoint Size() override { return {uint32_t(g_.width), uint32_t(g_.height)}; }
    TerrainTile GetTile(const TilePoint& p) override {
        const MapCell& c = Cell(p);
        return {c.terrain, c.frame, c.flipX, c.flipY};
    }
    int32_t GetTerrain(const TilePoint& p) override { return Cell(p).terrain; }
    int32_t GetFrame(const TilePoint& p) override { return Cell(p).frame; }

private:
    MapCell& Cell(const TilePoint& p) { return g_.Item(int32_t(p.x), int32_t(p.y), level_); }
    CellGrid& g_;
    int32_t level_;
};

// g_rmgDirections 0x69cdc0: east first, clockwise (a C++ global the stand does not construct).
extern const int32_t kRmgDirections[kRmgDirectionCount][2];

}  // namespace h3::rmg
