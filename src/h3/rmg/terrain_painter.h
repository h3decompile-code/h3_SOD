#pragma once
// Terrain painting with transitions, shared by the random map generator (and the map editor): TTerrainPlacementOp
// and its TRmgTerrainPainter. Painting a rectangle sets base frames, then repairs one-cell gaps and separated
// neighbours; finishing selects transition frames from the eight neighbours. Reference: GOG HEROES3.EXE
// (homm3-decomp src/rmg_terrain.cpp): TTerrainPlacementOp 0x5b7250, ~ 0x5b72f0, changeTerrain 0x5b7520,
// paintRectangle 0x5b7690; TRmgTerrainPainter 0x5b45f0, paintRectangle 0x5b4960, paintPoint 0x5b4b20,
// queueOtherTerrainNeighbours 0x5b50f0, repairTerrainPoint 0x5b5440, paintTransitions 0x5b5a70, wouldBeInvalidHoriz
// 0x5b6320, wouldBeInvalidVert 0x5b6430 (isHorizontalGap / isVerticalGap in older homm3-decomp),
// buildMatchingNeighbourMask 0x5b6540, hasSeparatedNeighbours 0x5b6810,
// buildNeighbourKinds 0x5b68a0, hasMatchingDiagonalNeighbour 0x5b6ba0, hasDifferentOuterAxisNeighbour 0x5b6e00,
// getTransitionStrength 0x5b6fd0, ~TRmgTerrainPainter 0x5b76f0 (finish); selectTerrainTransition 0x5b3e80,
// getRmgTerrainNeighbourKind 0x5b3e40; the rules (TRmgPatternTerrainRule 0x5b3780.., TRmgTableTerrainRule
// 0x5b3a20..) and their tables at 0x6424a8 (rock transitions), 0x642628/0x6428a0/0x642a10/0x642ad0 (land, dirt, sand,
// water patterns), the rule pointers at 0x642bd8; buildTileNeighbourMask 0x5bc910, g_tileDirections 0x6a80a8.
// not ported: TRuntimeError::TRuntimeError GOG 0x49a0c0 - TTerrainPlacementOp's throw when new of its painter fails.
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

#include "h3/core/random.h"

namespace h3::rmg {

struct TilePoint {
    uint32_t x = 0, y = 0;
};

struct TerrainTile {
    int32_t terrain = 0;
    int32_t frame = 0;
    bool flipX = false, flipY = false;
};

// TTerrainPlacementOp::TAbstractMap.
class TerrainMap {
public:
    virtual ~TerrainMap() = default;
    virtual void SetTile(const TilePoint& point, const TerrainTile& tile) = 0;
    virtual void SetFrame(const TilePoint& point, int32_t frame) = 0;
    virtual TilePoint Size() = 0;
    virtual TerrainTile GetTile(const TilePoint& point) = 0;
    virtual int32_t GetTerrain(const TilePoint& point) = 0;
    virtual int32_t GetFrame(const TilePoint& point) = 0;
};

// Eight directions from north, clockwise (g_tileDirections), and buildTileNeighbourMask.
extern const int32_t kTileDirections[8][2];
void BuildTileNeighbourMask(int32_t width, int32_t height, int32_t x, int32_t y, uint8_t* exists);

// The terrain rules' tables, as in the exe (checked by Diff_RmgTerrainTables).
struct PatternEntry {
    int32_t transition;
    bool special;
};
struct TransitionEntry {
    int32_t transition;
    bool flipX, flipY;
};
extern const PatternEntry kLandPatterns[79];
extern const PatternEntry kDirtPatterns[46];
extern const PatternEntry kSandPatterns[24];
extern const PatternEntry kWaterPatterns[33];
extern const TransitionEntry kRockTransitions[48];

class TerrainPainter {
public:
    TerrainPainter(TerrainMap* map, int32_t terrain, int32_t strength, Random& rng);
    ~TerrainPainter();  // finish()
    TerrainPainter(const TerrainPainter&) = delete;
    TerrainPainter& operator=(const TerrainPainter&) = delete;

    void PaintRectangle(uint32_t x, uint32_t y, uint32_t width, uint32_t height);
    int32_t ChangeTerrain(int32_t terrain, int32_t strength);  // finish(), then the new brush
    void Finish();

private:
    struct Packed {
        bool initialized = false;
        uint8_t terrain = 0, frame = 0;  // 4 and 7 bits
        bool flipX = false, flipY = false;
    };
    struct Less {
        bool operator()(const TilePoint& a, const TilePoint& b) const {
            return a.y < b.y || (a.y == b.y && a.x < b.x);
        }
    };

    Packed& Cell(const TilePoint& p);
    void InitializePackedCell(const TilePoint& p, size_t index);
    int32_t Terrain(const TilePoint& p) { return Cell(p).terrain; }
    int32_t Frame(const TilePoint& p) { return Cell(p).frame; }
    TerrainTile Tile(const TilePoint& p);
    void SetTile(const TilePoint& p, const TerrainTile& tile);
    int32_t SelectBaseFrame(const TilePoint& p, int32_t terrain, int32_t oldFrame);
    int32_t TransitionStrength(const TilePoint& p, int32_t terrain);
    void PaintPoint(const TilePoint& p);
    void QueueOtherTerrainNeighbours(const TilePoint& p);
    void RepairTerrainPoint(const TilePoint& p);
    void PaintTransitions();
    bool IsHorizontalGap(const TilePoint& p, int32_t terrain);
    bool IsVerticalGap(const TilePoint& p, int32_t terrain);
    bool IsHorizontalGap(const TilePoint& p) { return IsHorizontalGap(p, Terrain(p)); }
    bool IsVerticalGap(const TilePoint& p) { return IsVerticalGap(p, Terrain(p)); }
    bool NeedsTerrainRepair(const TilePoint& p);
    bool HasSeparatedNeighbours(const TilePoint& p);
    void BuildMatchingNeighbourMask(const TilePoint& p, bool* matches);
    void BuildNeighbourKinds(const TilePoint& p, int32_t* kinds);
    bool HasMatchingDiagonalNeighbour(const TilePoint& p, bool flipX, bool flipY);
    bool HasDifferentOuterAxisNeighbour(const TilePoint& p, bool flipX, bool flipY);

    TerrainMap* map_;
    int32_t paintTerrain_;
    int32_t strength_;
    TilePoint size_;
    std::set<TilePoint, Less> repairPoints_;
    std::set<TilePoint, Less> otherTerrainPoints_;
    std::vector<Packed> cells_;
    Random& rng_;
};

}  // namespace h3::rmg
