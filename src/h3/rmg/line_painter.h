#pragma once
// Road and river painting (lines of tiles with matching connection frames), shared by the random map generator and
// the map editor. Reference: GOG HEROES3.EXE (homm3-decomp src/rmg_support.cpp, rmg_road.cpp, rmg_river.cpp):
// TRmgLinePatternTable 0x4f9be0, selectRmgLinePattern 0x4f9cb0, refreshRmgLinePoint 0x4f9f00, clearRmgLineRectangle
// 0x4fa080, TRmgLineWalker 0x4fa280 / drawTo 0x4fa2b0 / paintPoint 0x4fa3c0; TRoadOp 0x55f320.. and
// TRoadPlacementOp 0x55f3b0 (pattern table 0x69e650 over 17 frames at 0x6411ac); TRiverOp 0x55edb0.. and
// TRiverPlacementOp 0x55ee50 (pattern table 0x69e5d0 over 13 frames at 0x641140). Roads and rivers are blocked on
// water (8) and rock (9).
#include <cstdint>
#include <vector>

#include "h3/core/random.h"
#include "h3/rmg/terrain_painter.h"

namespace h3::rmg {

enum LinePattern : int32_t {
    kLineEndS = 0, kLineEndE = 1, kLineNS = 2, kLineEW = 3, kLineSE = 4, kLineSEVariant = 5, kLineNES = 6,
    kLineESW = 7, kLineCross = 8, kLinePatternCount = 9
};

struct LinePatternTable {
    std::vector<int32_t> framePatterns;
    struct Range {
        uint32_t first = 0, count = 0;
    } ranges[kLinePatternCount];
    explicit LinePatternTable(std::vector<int32_t> patterns);
    uint32_t SelectFrame(int32_t pattern, Random& rng) const;
};
const LinePatternTable& RoadPatterns();
const LinePatternTable& RiverPatterns();

// TRoadOp::TAbstractMap / TRiverOp::TAbstractMap. The tile's `terrain` is the road or river kind.
class LineMap {
public:
    virtual ~LineMap() = default;
    virtual void SetTile(const TilePoint& point, const TerrainTile& tile) = 0;
    virtual void SetLineType(const TilePoint& point, int32_t value) = 0;
    virtual TilePoint Size() = 0;
    virtual TerrainTile GetTile(const TilePoint& point) = 0;
    virtual int32_t GetLineType(const TilePoint& point) = 0;
    virtual int32_t GetTerrain(const TilePoint& point) = 0;
};

// TMapLineFilter for one kind of line (TRoadOp / TRiverOp) with its walker (TRoadPlacementOp / TRiverPlacementOp):
// the constructor paints the start point, DrawTo walks to a destination.
class LinePainter {
public:
    LinePainter(LineMap* map, const LinePatternTable& patterns, int32_t lineType, TilePoint start, Random& rng);
    void DrawTo(TilePoint destination);
    // clearRmgLineRectangle GOG 0x4fa080 (the erase operations).
    void ClearRectangle(TilePoint origin, TilePoint size);

private:
    int32_t LineType(const TilePoint& p) { return map_->GetLineType(p); }
    bool IsBlocked(const TilePoint& p);
    int32_t NeighbourLineType(const TilePoint& p, uint32_t direction);
    void Refresh(const TilePoint& p);
    void PaintPoint(const TilePoint& p);

    LineMap* map_;
    const LinePatternTable& patterns_;
    TilePoint size_;
    int32_t lineType_;
    TilePoint position_;
    Random& rng_;
};

}  // namespace h3::rmg
