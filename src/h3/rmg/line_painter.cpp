#include "h3/rmg/line_painter.h"

namespace h3::rmg {

namespace {

enum Dir { N = 0, NE = 1, E = 2, SE = 3, S = 4, SW = 5, W = 6, NW = 7 };
constexpr int kTileNeighbours = 8;  // the neighbours of a tile, N clockwise to NW
constexpr int32_t kTerrainWater = 8, kTerrainRock = 9;

const int32_t kReflected[2][2][kTileNeighbours] = {{{N, NE, E, SE, S, SW, W, NW}, {S, SE, E, NE, N, NW, W, SW}},
                                     {{N, NW, W, SW, S, SE, E, NE}, {S, SW, W, NW, N, NE, E, SE}}};
constexpr int kReflectionCount = 4;  // none, flip y, flip x, both
const bool kReflections[kReflectionCount][2] = {{false, false}, {false, true}, {true, false}, {true, true}};

// computeLineShape GOG 0x4f9cb0 (selectRmgLinePattern): the pattern of a tile's same-type neighbours and its flips.
int32_t SelectLinePattern(const bool* nb, const LinePatternTable& table, bool& flipX, bool& flipY) {
    if (nb[N] && nb[E] && nb[S] && nb[W]) {
        flipX = flipY = false;
        return kLineCross;
    }
    if (nb[N] && nb[S]) {
        int32_t pattern;
        if (nb[E]) pattern = kLineNES, flipX = false;
        else if (nb[W]) pattern = kLineNES, flipX = true;
        else pattern = kLineNS, flipX = false;
        flipY = false;
        return pattern;
    }
    if (nb[E] && nb[W]) {
        int32_t pattern;
        if (nb[S]) pattern = kLineESW, flipY = false;
        else if (nb[N]) pattern = kLineESW, flipY = true;
        else pattern = kLineEW, flipY = false;
        flipX = false;
        return pattern;
    }
    const bool cornerVariant = table.ranges[kLineSEVariant].count > 0;
    for (int r = 0; r < kReflectionCount; ++r) {
        const int32_t* o = kReflected[kReflections[r][0]][kReflections[r][1]];
        if (nb[o[E]] && nb[o[S]]) {
            flipX = kReflections[r][0];
            flipY = kReflections[r][1];
            return cornerVariant && (nb[o[NE]] || nb[o[SW]]) ? kLineSEVariant : kLineSE;
        }
    }
    if (table.ranges[kLineEndS].count > 0) {
        if (nb[W] || nb[E]) {
            flipX = nb[W];
            flipY = false;
            return kLineEndE;
        }
        flipX = false;
        flipY = !nb[S];
        return kLineEndS;
    }
    flipX = flipY = false;
    return nb[W] || nb[E] ? kLineEW : kLineNS;
}

TilePoint Step(const TilePoint& p, uint32_t direction) {
    return {uint32_t(int32_t(p.x) + kTileDirections[direction][0]), uint32_t(int32_t(p.y) + kTileDirections[direction][1])};
}

}  // namespace

LinePatternTable::LinePatternTable(std::vector<int32_t> patterns) : framePatterns(std::move(patterns)) {
    // not ported: TAllocationFailure::TAllocationFailure GOG 0x4d6b80 - thrown only when new of the frame array fails.
    int32_t run = framePatterns[0];
    ++ranges[run].count;
    for (uint32_t i = 1; i < framePatterns.size(); ++i) {
        if (framePatterns[i] != run) {
            run = framePatterns[i];
            ranges[run].first = i;
        }
        ++ranges[run].count;
    }
}

uint32_t LinePatternTable::SelectFrame(int32_t pattern, Random& rng) const {
    // rng: GOG 0x4fa00f (recalcLineShape)
    return ranges[pattern].first + uint32_t(rng.Next()) % ranges[pattern].count;
}

const LinePatternTable& RoadPatterns() {
    static const LinePatternTable t({4, 4, 5, 5, 5, 5, 6, 6, 7, 7, 2, 2, 3, 3, 0, 1, 8});
    return t;
}

const LinePatternTable& RiverPatterns() {
    static const LinePatternTable t({4, 4, 4, 4, 8, 7, 7, 6, 6, 2, 2, 3, 3});
    return t;
}

// TRoadPlacementOp::TRoadPlacementOp GOG 0x55f3b0 and TRiverPlacementOp::TRiverPlacementOp GOG 0x55ee50: the
// line's walker (TRmgLineWalker::TRmgLineWalker GOG 0x4fa280: one class here), the start point painted.
LinePainter::LinePainter(LineMap* map, const LinePatternTable& patterns, int32_t lineType, TilePoint start,
                         Random& rng)
    : map_(map), patterns_(patterns), size_(map->Size()), lineType_(lineType), position_(start), rng_(rng) {
    PaintPoint(position_);
}

bool LinePainter::IsBlocked(const TilePoint& p) {
    const int32_t terrain = map_->GetTerrain(p);
    return terrain == kTerrainWater || terrain == kTerrainRock;
}

int32_t LinePainter::NeighbourLineType(const TilePoint& p, uint32_t direction) { return LineType(Step(p, direction)); }

// recalcLineShape GOG 0x4f9f00: the tile's shape from its same-type neighbours; a new frame only when it changes.
void LinePainter::Refresh(const TilePoint& p) {
    // Inlined here: TMapLineFilter::getCell GOG 0x4fa050 and TPoint<unsigned_int>::TPoint<unsigned_int> GOG 0x4fa520
    // (the tile proxy: LineType / GetTile on the map).
    // Inlined here: TPoint<int>::operator+= GOG 0x4fa540 (the neighbour's point: Step).
    const int32_t oldType = LineType(p);
    uint8_t available[kTileNeighbours];
    BuildTileNeighbourMask(int32_t(size_.x), int32_t(size_.y), int32_t(p.x), int32_t(p.y), available);
    bool matches[kTileNeighbours];
    for (uint32_t d = 0; d < kTileNeighbours; ++d) matches[d] = available[d] ? NeighbourLineType(p, d) == oldType : false;
    // getPatternTable ignores the type: one table per operation.
    bool flipX, flipY;
    const int32_t selected = SelectLinePattern(matches, patterns_, flipX, flipY);
    TerrainTile current = map_->GetTile(p);
    if (patterns_.framePatterns[uint32_t(current.frame)] != selected || current.flipX != flipX ||
        current.flipY != flipY) {
        current.frame = int32_t(patterns_.SelectFrame(selected, rng_));
        current.flipX = flipX;
        current.flipY = flipY;
        map_->SetTile(p, current);
    }
}

void LinePainter::ClearRectangle(TilePoint origin, TilePoint size) {
    TilePoint p;
    for (p.y = origin.y; p.y < origin.y + size.y; ++p.y)
        for (p.x = origin.x; p.x < origin.x + size.x; ++p.x)
            if (LineType(p)) map_->SetTile(p, {0, 0, false, false});
    auto refreshIfLine = [&](TilePoint q) {
        if (LineType(q)) Refresh(q);
    };
    if (origin.x > 0) {
        p.x = origin.x - 1;
        const uint32_t first = origin.y > 0 ? origin.y - 1 : 0;
        const uint32_t end = origin.y + size.y < size_.y ? origin.y + size.y + 1 : origin.y + size.y;
        for (p.y = first; p.y < end; ++p.y) refreshIfLine(p);
    }
    if (origin.x + size.x < size_.x) {
        p.x = origin.x + size.x;
        const uint32_t first = origin.y > 0 ? origin.y - 1 : 0;
        // The original compares with height - 1 here (height on the west side).
        const uint32_t end = origin.y + size.y < size_.y - 1 ? origin.y + size.y + 1 : origin.y + size.y;
        for (p.y = first; p.y < end; ++p.y) refreshIfLine(p);
    }
    if (origin.y > 0) {
        p.y = origin.y - 1;
        for (p.x = origin.x; p.x < origin.x + size.x; ++p.x) refreshIfLine(p);
    }
    if (origin.y + size.y < size_.y) {
        p.y = origin.y + size.y;
        for (p.x = origin.x; p.x < origin.x + size.x; ++p.x) refreshIfLine(p);
    }
}

void LinePainter::PaintPoint(const TilePoint& p) {
    // Inlined here: TPoint<int>::operator+= GOG 0x4fa540 (the neighbour's point: Step).
    const int32_t oldType = LineType(p);
    if (oldType == lineType_ || IsBlocked(p)) return;
    if (oldType) ClearRectangle(p, {1, 1});
    map_->SetLineType(p, lineType_);
    Refresh(p);
    uint8_t available[kTileNeighbours];
    BuildTileNeighbourMask(int32_t(size_.x), int32_t(size_.y), int32_t(p.x), int32_t(p.y), available);
    bool matches[kTileNeighbours];
    for (uint32_t d = 0; d < kTileNeighbours; ++d) matches[d] = available[d] ? NeighbourLineType(p, d) == lineType_ : false;
    for (uint32_t d = 0; d < kTileNeighbours; ++d)
        if (matches[d]) Refresh(Step(p, d));
}

// The walk runs from the destination back towards the current position (TRmgLineWalkAxis starts at the destination).
void LinePainter::DrawTo(TilePoint destination) {
    struct Axis {
        uint32_t position, distance;
        int32_t step;
        Axis(uint32_t dest, uint32_t previous) : position(dest) {
            if (dest <= previous) distance = previous - dest, step = 1;
            else distance = dest - previous, step = -1;
        }
    } x(destination.x, position_.x), y(destination.y, position_.y);
    Axis* major = &x;
    Axis* minor = &y;
    if (x.distance < y.distance) major = &y, minor = &x;
    uint32_t error = 0;
    const uint32_t distance = major->distance;
    for (uint32_t i = 0; i < distance; ++i) {
        PaintPoint({x.position, y.position});
        error += minor->distance;
        if (error >= major->distance) {
            error -= major->distance;
            minor->position += uint32_t(minor->step);
            PaintPoint({x.position, y.position});
        }
        major->position += uint32_t(major->step);
    }
    if (error + minor->distance >= major->distance) PaintPoint({x.position, y.position});
    position_ = destination;
}

}  // namespace h3::rmg
