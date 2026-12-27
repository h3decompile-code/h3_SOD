#include "h3/rmg/terrain_painter.h"

#include <algorithm>

namespace h3::rmg {

const int32_t kTileDirections[8][2] = {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}};

namespace {

enum Dir { N = 0, NE = 1, E = 2, SE = 3, S = 4, SW = 5, W = 6, NW = 7 };
constexpr int kTileNeighbours = 8;  // the neighbours of a tile, N clockwise to NW (kTileDirections)
constexpr int32_t kPackedTerrainMask = 15, kPackedFrameMask = 127;  // Packed: terrain 4 bits, frame 7 bits
enum Kind { kNoEdge = 0, kBlend = 1, kHard = 2 };
enum Shape {
    kFill = 0, kNWBlend = 2, kWBlend = 3, kNBlend = 4, kSEBlend = 5, kNWDiagBlend = 6, kSEDiagBlend = 7, kNWHard = 8,
    kWHard = 9, kNHard = 10, kSEHard = 11, kNWDiagHard = 12, kSEDiagHard = 13, kNWSEBlend = 14, kNWBlendSEHard = 15,
    kNWSEHard = 16, kEBlendSWHard = 17, kSBlendNEHard = 18, kEBlendSEHard = 19, kSBlendSEHard = 20, kEHardSWBlend = 21,
    kSHardNEBlend = 22, kNWSEBlend3 = 23, kNWSEHard3 = 24, kNWBlendSEHard3 = 25, kNWHardSEBlend3 = 26,
    kESBlendSEHard = 27, kESBlendNESWHard = 28
};
constexpr int kShapeCount = 29;
constexpr int kTerrainDirt = 0, kTerrainSand = 1;

struct Range {
    int32_t first = 0;
    uint32_t count = 0;
};

// TRmgPatternTerrainRule / TRmgTableTerrainRule (the rock rule).
struct Rule {
    bool blends = false;
    bool allowsSeparated = false;
    int32_t chance = 0;
    const PatternEntry* entries = nullptr;  // nullptr: the table rule
    uint32_t count = 0;
    Range ranges[kShapeCount * 2];

    // TRmgTerrainRule::~TRmgTerrainRule GOG 0x5b3850: the base's empty destructor (the rules live as long as the exe).
    ~Rule() {}

    void Build() {
        if (!entries) return;
        int32_t transition = entries[0].transition;
        bool special = entries[0].special;
        int32_t range = transition * 2 + special;
        ++ranges[range].count;
        for (uint32_t i = 1; i < count; ++i) {
            if (entries[i].transition != transition || entries[i].special != special) {
                transition = entries[i].transition;
                special = entries[i].special;
                range = transition * 2 + special;
                ranges[range].first = int32_t(i);
            }
            ++ranges[range].count;
        }
    }
};

struct Rules {
    Rule rule[10];
    Range table[kShapeCount * 2 * 2];  // TRmgTerrainPatternTable over the rock transitions
    Rules() {
        const struct {
            bool blends, sep;
            int32_t chance;
            const PatternEntry* entries;
            uint32_t count;
        } kDefs[9] = {{true, true, 50, kDirtPatterns, 46},  {false, true, 70, kSandPatterns, 24},
                      {true, true, 50, kLandPatterns, 79},  {true, true, 80, kLandPatterns, 79},
                      {true, true, 80, kLandPatterns, 79},  {true, true, 80, kLandPatterns, 79},
                      {true, true, 60, kLandPatterns, 79},  {true, true, 80, kLandPatterns, 79},
                      {false, false, 0, kWaterPatterns, 33}};
        for (int i = 0; i < 9; ++i) {
            Rule& r = rule[i];
            r.blends = kDefs[i].blends, r.allowsSeparated = kDefs[i].sep, r.chance = kDefs[i].chance;
            r.entries = kDefs[i].entries, r.count = kDefs[i].count;
            r.Build();
        }
        BuildPatternTable(table);
    }

    // TRmgTerrainPatternTable::TRmgTerrainPatternTable GOG 0x5b3940 (g_rmgTerrainPatternRanges): the rock
    // transitions' ranges by (transition, flipX, flipY).
    static void BuildPatternTable(Range* table) {
        const TransitionEntry* t = kRockTransitions;
        int32_t transition = t[0].transition;
        bool fx = t[0].flipX, fy = t[0].flipY;
        Range* range = &table[(transition * 2 + fx) * 2 + fy];
        ++range->count;
        for (uint32_t i = 1; i < 48; ++i) {
            if (t[i].transition != transition || t[i].flipX != fx || t[i].flipY != fy) {
                transition = t[i].transition, fx = t[i].flipX, fy = t[i].flipY;
                range = &table[(transition * 2 + fx) * 2 + fy];
                range->first = int32_t(i);
            }
            ++range->count;
        }
    }
};

const Rules& TheRules() {
    static const Rules r;
    return r;
}

// The rules' virtuals (the pattern rule: the land, dirt, sand and water terrains; the table rule: rock).
// TRmgPatternTerrainRule::hasSpecialBaseFrames GOG 0x5b3840: a nonempty special base-frame range. Only the map
// editor's repaintMap asks it.
bool PatternHasSpecialBaseFrames(const Rule& r) { return r.ranges[1].count > 0; }
// TRmgTableTerrainRule::hasSpecialBaseFrames GOG 0x5b3a40: none.
bool TableHasSpecialBaseFrames() { return false; }
// TRmgPatternTerrainRule::isSpecialFrame GOG 0x5b3860 (frame): the entry's special byte (unchecked index).
bool PatternIsSpecialFrame(const Rule& r, int32_t frame) { return r.entries[frame].special; }
// TRmgPatternTerrainRule::getTransition GOG 0x5b3880 (frame) and TRmgTableTerrainRule::getTransition GOG 0x5b3a80:
// the entry's transition (only the map editor's repaintMap asks them).
int32_t PatternTransition(const Rule& r, int32_t frame) { return r.entries[frame].transition; }
int32_t TableTransition(int32_t frame) { return kRockTransitions[frame].transition; }

// TRmgPatternTerrainRule::selectBaseFrame GOG 0x5b3890 (strength, oldFrame): an old frame of transition 0 is kept;
// else the special range with chance × strength / 8 percent (when it has frames), else the primary, a random frame
// of it.
int32_t PatternSelectBaseFrame(const Rule& r, int32_t strength, int32_t oldFrame, Random& rng) {
    if (oldFrame == -1 || r.entries[oldFrame].transition != 0) {
        const Range* range = &r.ranges[0];
        if (r.ranges[1].count > 0) {
            const uint32_t chance = uint32_t(r.chance * strength) / 8;
            if (uint32_t(rng.Next() % 100) < chance) range = &r.ranges[1];
        }
        oldFrame = int32_t(uint32_t(rng.Next()) % range->count) + range->first;
    }
    return oldFrame;
}
// TRmgTableTerrainRule::selectBaseFrame GOG 0x5b3aa0 (strength, oldFrame): an old frame of transition 0 is kept, else
// a random frame of the table's first range.
int32_t TableSelectBaseFrame(const Range* table, int32_t oldFrame, Random& rng) {
    if (oldFrame == -1 || kRockTransitions[oldFrame].transition != 0)
        oldFrame = int32_t(uint32_t(rng.Next()) % table[0].count) + table[0].first;
    return oldFrame;
}
// TRmgPatternTerrainRule::selectTransitionFrame GOG 0x5b38f0 (transition, requested flip, selected flip, oldFrame):
// an old frame of that transition is kept, else a random frame of the transition's first range; the flip as asked.
int32_t PatternSelectTransitionFrame(const Rule& r, int32_t transition, int32_t oldFrame, Random& rng) {
    if (oldFrame == -1 || r.entries[oldFrame].transition != transition) {
        const Range& range = r.ranges[transition * 2];
        oldFrame = int32_t(uint32_t(rng.Next()) % range.count) + range.first;
    }
    return oldFrame;
}
// TRmgTableTerrainRule::selectTransitionFrame GOG 0x5b3ae0: an old frame of that transition and flip is kept, else a
// random frame of the (transition, flip) range; the selected flip none.
int32_t TableSelectTransitionFrame(const Range* table, int32_t transition, bool& flipX, bool& flipY, int32_t oldFrame,
                                   Random& rng) {
    const TransitionEntry* t = kRockTransitions;
    if (oldFrame == -1 || t[oldFrame].transition != transition || t[oldFrame].flipX != flipX ||
        t[oldFrame].flipY != flipY) {
        const Range& range = table[(transition * 2 + flipX) * 2 + flipY];
        oldFrame = int32_t(uint32_t(rng.Next()) % range.count) + range.first;
    }
    flipX = flipY = false;
    return oldFrame;
}

bool IsSpecialFrame(int32_t terrain, int32_t frame) {
    const Rule& r = TheRules().rule[terrain];
    return r.entries ? PatternIsSpecialFrame(r, frame) : false;  // the table rule: the base's (none)
}

int32_t SelectBaseFrameByRule(int32_t terrain, int32_t strength, int32_t oldFrame, Random& rng) {
    const Rules& rules = TheRules();
    const Rule& r = rules.rule[terrain];
    return r.entries ? PatternSelectBaseFrame(r, strength, oldFrame, rng) : TableSelectBaseFrame(rules.table, oldFrame, rng);
}

int32_t SelectTransitionFrame(int32_t terrain, int32_t transition, bool& flipX, bool& flipY, int32_t oldFrame,
                              Random& rng) {
    const Rules& rules = TheRules();
    const Rule& r = rules.rule[terrain];
    if (!r.entries) return TableSelectTransitionFrame(rules.table, transition, flipX, flipY, oldFrame, rng);
    return PatternSelectTransitionFrame(r, transition, oldFrame, rng);
}

// getRmgTerrainNeighbourKind GOG 0x5b3e40.
int32_t NeighbourKind(int32_t terrain, int32_t neighbour) {
    if (terrain == neighbour || terrain == kTerrainSand) return kNoEdge;
    const Rules& rules = TheRules();
    if (rules.rule[terrain].blends && rules.rule[neighbour].blends) return terrain != kTerrainDirt ? kBlend : kNoEdge;
    return kHard;
}

// g_rmgReflectedNeighbours[flipX][flipY]: the direction a canonical direction maps to.
const int32_t kReflected[2][2][8] = {{{N, NE, E, SE, S, SW, W, NW}, {S, SE, E, NE, N, NW, W, SW}},
                                     {{N, NW, W, SW, S, SE, E, NE}, {S, SW, W, NW, N, NE, E, SE}}};
const bool kFlips[4][2] = {{false, false}, {false, true}, {true, false}, {true, true}};

int32_t SelectTerrainTransition(const int32_t* nb, bool& flipX, bool& flipY) {
    auto order = [&](int i) { return kReflected[kFlips[i][0]][kFlips[i][1]]; };
    auto set = [&](int i) { flipX = kFlips[i][0], flipY = kFlips[i][1]; };
    for (int i = 0; i < 4; ++i) {
        const int32_t* o = order(i);
        if (nb[o[E]] == kBlend && nb[o[S]] == kBlend) {
            if (nb[o[NE]] == kHard && nb[o[SW]] == kHard) return set(i), kESBlendNESWHard;
            if (nb[o[SE]] == kHard) return set(i), kESBlendSEHard;
        }
    }
    for (int i = 0; i < 4; ++i) {
        const int32_t* o = order(i);
        if (nb[o[N]] == kBlend && nb[o[W]] == kBlend) {
            if (nb[o[SE]] != kNoEdge) return set(i), nb[o[SE]] == kBlend ? kNWSEBlend3 : kNWBlendSEHard3;
        } else if (nb[o[N]] == kHard && nb[o[W]] == kHard) {
            if (nb[o[SE]] != kNoEdge) return set(i), nb[o[SE]] == kHard ? kNWSEHard3 : kNWHardSEBlend3;
        }
    }
    for (int i = 0; i < 4; ++i) {
        const int32_t* o = order(i);
        if (nb[o[E]] == kHard && nb[o[S]] == kBlend) {
            if (nb[o[SW]] != kHard) return set(i), kEHardSWBlend;
            flipX = !kFlips[i][0], flipY = !kFlips[i][1];
            return kNWHard;
        }
        if (nb[o[E]] == kBlend && nb[o[S]] == kHard) {
            if (nb[o[NE]] != kHard) return set(i), kSHardNEBlend;
            flipX = !kFlips[i][0], flipY = !kFlips[i][1];
            return kNWHard;
        }
    }
    for (int i = 0; i < 4; ++i) {
        const int32_t* o = order(i);
        if (nb[o[E]] == kBlend && nb[o[S]] == kBlend) {
            set(i);
            if (nb[o[SW]] == kHard) return kEBlendSWHard;
            if (nb[o[NE]] == kHard) return kSBlendNEHard;
        }
    }
    for (int i = 0; i < 4; ++i) {
        const int32_t* o = order(i);
        if (nb[o[N]] == kBlend && nb[o[W]] == kBlend) return set(i), kNWBlend;
        if (nb[o[N]] == kHard && nb[o[W]] == kHard) return set(i), kNWHard;
    }
    for (int i = 0; i < 4; ++i) {
        const int32_t* o = order(i);
        if (nb[o[E]] == kBlend && nb[o[SW]] == kHard) return set(i), kEBlendSWHard;
        if (nb[o[S]] == kBlend && nb[o[NE]] == kHard) return set(i), kSBlendNEHard;
        if (nb[o[E]] == kHard && nb[o[SW]] == kBlend) return set(i), kEHardSWBlend;
        if (nb[o[S]] == kHard && nb[o[NE]] == kBlend) return set(i), kSHardNEBlend;
        if ((nb[o[W]] == kBlend && nb[o[NE]] == kBlend) || (nb[o[N]] == kBlend && nb[o[SW]] == kBlend))
            return set(i), kNWBlend;
        if ((nb[o[W]] == kHard && nb[o[NE]] == kHard) || (nb[o[N]] == kHard && nb[o[SW]] == kHard))
            return set(i), kNWHard;
    }
    for (int i = 0; i < 4; ++i) {
        const int32_t* o = order(i);
        if (nb[o[E]] == kBlend && nb[o[SE]] == kHard) return set(i), kEBlendSEHard;
        if (nb[o[S]] == kBlend && nb[o[SE]] == kHard) return set(i), kSBlendSEHard;
    }
    for (int i = 0; i < 4; ++i) {
        const int32_t* o = order(i);
        if (nb[o[N]] == kBlend) return set(i), kNBlend;
        if (nb[o[N]] == kHard) return set(i), kNHard;
        if (nb[o[W]] == kBlend) return set(i), kWBlend;
        if (nb[o[W]] == kHard) return set(i), kWHard;
    }
    for (int i = 0; i < 4; ++i) {
        const int32_t* o = order(i);
        if (nb[o[NW]] == kBlend && nb[o[SE]] == kBlend) return set(i), kNWSEBlend;
        if (nb[o[NW]] == kBlend && nb[o[SE]] == kHard) return set(i), kNWBlendSEHard;
        if (nb[o[NW]] == kHard && nb[o[SE]] == kHard) return set(i), kNWSEHard;
    }
    for (int i = 0; i < 4; ++i) {
        const int32_t* o = order(i);
        if (nb[o[SE]] == kBlend) return set(i), kSEBlend;
        if (nb[o[SE]] == kHard) return set(i), kSEHard;
    }
    flipX = flipY = false;
    return kFill;
}

// clampToRange(minimum, value, maximum).
int32_t Clamp(int32_t minimum, int32_t value, int32_t maximum) {
    return value < minimum ? minimum : value > maximum ? maximum : value;
}

}  // namespace

void BuildTileNeighbourMask(int32_t width, int32_t height, int32_t x, int32_t y, uint8_t* exists) {
    std::fill(exists, exists + kTileNeighbours, uint8_t(1));
    if (y == 0) exists[NE] = exists[NW] = exists[N] = 0;
    else if (y == height - 1) exists[SE] = exists[SW] = exists[S] = 0;
    if (x == 0) exists[SW] = exists[NW] = exists[W] = 0;
    else if (x == width - 1) exists[SE] = exists[NE] = exists[E] = 0;
}

// TTerrainPlacementOp::TTerrainPlacementOp GOG 0x5b7250 (with its TRmgTerrainPainter): the brush over the map.
TerrainPainter::TerrainPainter(TerrainMap* map, int32_t terrain, int32_t strength, Random& rng)
    : map_(map), paintTerrain_(terrain), strength_(strength), size_(map->Size()), rng_(rng) {
    // Inlined here: TRmgTerrainPainter::TRmgTerrainPainter GOG 0x5b45f0 (one class here: the members above)
    // not ported: TRuntimeError::TRuntimeError GOG 0x49a0c0 - TAllocationFailure's throw on a failed new
    cells_.resize(size_t(size_.x) * size_.y);
}

// TTerrainPlacementOp::~TTerrainPlacementOp GOG 0x5b72f0 (deletes its painter: ~TRmgTerrainPainter's finish)
TerrainPainter::~TerrainPainter() { Finish(); }

// TRmgTerrainPainter::initializePackedCell GOG 0x5b3dd0 (point, index): the map's tile packed into the cell (terrain
// 4 bits, frame 7 bits, the flips), initialized.
void TerrainPainter::InitializePackedCell(const TilePoint& p, size_t index) {
    Packed& c = cells_[index];
    const TerrainTile t = map_->GetTile(p);
    c.terrain = uint8_t(t.terrain & kPackedTerrainMask);
    c.frame = uint8_t(t.frame & kPackedFrameMask);
    c.flipX = t.flipX;
    c.flipY = t.flipY;
    c.initialized = true;
}

// TRmgTerrainPainter::getPackedCell GOG 0x5b48d0 (point): the cell at y · width + x, initialized from the map first.
TerrainPainter::Packed& TerrainPainter::Cell(const TilePoint& p) {
    const size_t index = size_t(p.y) * size_.x + p.x;
    if (!cells_[index].initialized) InitializePackedCell(p, index);
    return cells_[index];
}

TerrainTile TerrainPainter::Tile(const TilePoint& p) {
    const Packed& c = Cell(p);
    return {c.terrain, c.frame, c.flipX, c.flipY};
}

void TerrainPainter::SetTile(const TilePoint& p, const TerrainTile& tile) {
    map_->SetTile(p, tile);
    Packed& c = cells_[p.y * size_.x + p.x];
    c.initialized = true;
    c.terrain = uint8_t(tile.terrain & kPackedTerrainMask);
    c.frame = uint8_t(tile.frame & kPackedFrameMask);
    c.flipX = tile.flipX;
    c.flipY = tile.flipY;
}

// TRmgTerrainPainter::getTransitionStrength GOG 0x5b6fd0
int32_t TerrainPainter::TransitionStrength(const TilePoint& p, int32_t terrain) {
    // covers: TRmgTerrainPainter::initializePackedCell GOG 0x5b3dd0 via Terrain -> Cell -> InitializePackedCell
    uint32_t strength = uint32_t(strength_);
    auto probe = [&](TilePoint q) {
        if (Terrain(q) == terrain && IsSpecialFrame(terrain, Frame(q))) strength >>= 1;
    };
    if (p.x > 0) probe({p.x - 1, p.y});
    if (p.y > 0) probe({p.x, p.y - 1});
    if (p.x < size_.x - 1) probe({p.x + 1, p.y});
    if (p.y < size_.y - 1) probe({p.x, p.y + 1});
    return int32_t(strength);
}

int32_t TerrainPainter::SelectBaseFrame(const TilePoint& p, int32_t terrain, int32_t oldFrame) {
    const int32_t strength = TransitionStrength(p, terrain);
    return SelectBaseFrameByRule(terrain, strength, oldFrame, rng_);
}

void TerrainPainter::PaintRectangle(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    const uint32_t endX = x + width, endY = y + height;
    TilePoint p;
    for (p.y = y; p.y < endY; ++p.y)
        for (p.x = x; p.x < endX; ++p.x) {
            if (paintTerrain_ != Terrain(p)) {
                PaintPoint(p);
            } else {
                const int32_t frame = SelectBaseFrame(p, paintTerrain_, -1);
                SetTile(p, {paintTerrain_, frame, false, false});
            }
        }
}

void TerrainPainter::PaintPoint(const TilePoint& p) {
    // covers: TRmgTerrainPainter::initializePackedCell GOG 0x5b3dd0 via Terrain -> Cell -> InitializePackedCell
    // Inlined here: operator< GOG 0x5b8ca0 (the point sets' order, y then x unsigned: Less)
    {
        const int32_t frame = SelectBaseFrame(p, paintTerrain_, -1);
        SetTile(p, {paintTerrain_, frame, false, false});
    }
    otherTerrainPoints_.erase(p);
    if (TheRules().rule[paintTerrain_].allowsSeparated) {
        auto check = [&](TilePoint q, bool horizontal) {
            if (repairPoints_.count(q) && !(horizontal ? IsHorizontalGap(q) : IsVerticalGap(q))) {
                repairPoints_.erase(q);
                QueueOtherTerrainNeighbours(q);
            }
        };
        if (p.y > 0) check({p.x, p.y - 1}, true);
        if (p.y < size_.y - 1) check({p.x, p.y + 1}, true);
        if (p.x > 0) check({p.x - 1, p.y}, false);
        if (p.x < size_.x - 1) check({p.x + 1, p.y}, false);
    } else {
        uint8_t exists[kTileNeighbours];
        BuildTileNeighbourMask(int32_t(size_.x), int32_t(size_.y), int32_t(p.x), int32_t(p.y), exists);
        for (int d = 0; d < kTileNeighbours; ++d) {
            if (!exists[d]) continue;
            const TilePoint q{uint32_t(int32_t(p.x) + kTileDirections[d][0]),
                              uint32_t(int32_t(p.y) + kTileDirections[d][1])};
            if (Terrain(q) != paintTerrain_) continue;
            if (repairPoints_.count(q)) {
                if (!NeedsTerrainRepair(q)) {
                    repairPoints_.erase(q);
                    QueueOtherTerrainNeighbours(q);
                }
            } else if (NeedsTerrainRepair(q)) {
                repairPoints_.insert(q);
            }
        }
    }
    if (NeedsTerrainRepair(p)) repairPoints_.insert(p);
    else QueueOtherTerrainNeighbours(p);
}

void TerrainPainter::QueueOtherTerrainNeighbours(const TilePoint& p) {
    // covers: TRmgTerrainPainter::initializePackedCell GOG 0x5b3dd0 via Terrain -> Cell -> InitializePackedCell
    const Rules& rules = TheRules();
    if (p.y > 0 && Terrain({p.x, p.y - 1}) != paintTerrain_) otherTerrainPoints_.insert({p.x, p.y - 1});
    else if (p.y < size_.y - 1 && Terrain({p.x, p.y + 1}) != paintTerrain_) otherTerrainPoints_.insert({p.x, p.y + 1});
    if (p.x > 0 && Terrain({p.x - 1, p.y}) != paintTerrain_) otherTerrainPoints_.insert({p.x - 1, p.y});
    else if (p.x < size_.x - 1 && Terrain({p.x + 1, p.y}) != paintTerrain_) otherTerrainPoints_.insert({p.x + 1, p.y});
    auto diagonal = [&](TilePoint q) {
        const int32_t t = Terrain(q);
        if (t != paintTerrain_ && !rules.rule[t].allowsSeparated) otherTerrainPoints_.insert(q);
    };
    if (p.x > 0 && p.y > 0) diagonal({p.x - 1, p.y - 1});
    if (p.x < size_.x - 1 && p.y > 0) diagonal({p.x + 1, p.y - 1});
    if (p.x > 0 && p.y < size_.y - 1) diagonal({p.x - 1, p.y + 1});
    if (p.x < size_.x - 1 && p.y < size_.y - 1) diagonal({p.x + 1, p.y + 1});
}

bool TerrainPainter::NeedsTerrainRepair(const TilePoint& p) {
    if (IsHorizontalGap(p)) return true;
    if (IsVerticalGap(p)) return true;
    if (TheRules().rule[Terrain(p)].allowsSeparated) return false;
    return HasSeparatedNeighbours(p);
}

void TerrainPainter::RepairTerrainPoint(const TilePoint& p) {
    // Inlined here: TPoint<unsigned_int>::TPoint<unsigned_int> GOG 0x5b76b0 (the neighbour points: TilePoint{x, y})
    if (IsVerticalGap(p)) {
        const TilePoint up{p.x, p.y - 1}, down{p.x, p.y + 1};
        if (!NeedsTerrainRepair(up) &&
            (NeedsTerrainRepair(down) ||
             (IsHorizontalGap(up, paintTerrain_) && !IsHorizontalGap(down, paintTerrain_))))
            PaintPoint(down);
        else
            PaintPoint(up);
    }
    if (IsHorizontalGap(p)) {
        const TilePoint left{p.x - 1, p.y}, right{p.x + 1, p.y};
        if (!NeedsTerrainRepair(left) &&
            (NeedsTerrainRepair(right) ||
             (IsVerticalGap(left, paintTerrain_) && !IsVerticalGap(right, paintTerrain_))))
            PaintPoint(right);
        else
            PaintPoint(left);
    }
    if (TheRules().rule[paintTerrain_].allowsSeparated || !HasSeparatedNeighbours(p)) return;
    bool matches[kTileNeighbours];
    BuildMatchingNeighbourMask(p, matches);
    struct Gap {
        uint32_t weight, start, length;
    } gaps[4];
    uint32_t gapCount = 0, first = 0;
    while (!matches[first]) ++first;
    uint32_t direction = first;
    bool done = false;
    while (!done) {
        direction = (direction + 1) % kTileNeighbours;
        if (direction == first) break;
        if (!matches[direction]) {
            const uint32_t g = gapCount++;
            gaps[g] = {0, direction, 0};
            do {
                gaps[g].weight += (direction & 1) ? 1 : 2;
                ++gaps[g].length;
                direction = (direction + 1) % kTileNeighbours;
                if (direction == first) {
                    done = true;
                    break;
                }
            } while (!matches[direction]);
        }
    }
    uint8_t exists[kTileNeighbours];
    BuildTileNeighbourMask(int32_t(size_.x), int32_t(size_.y), int32_t(p.x), int32_t(p.y), exists);
    do {
        uint32_t smallest = 0, smallestWeight = gaps[0].weight;
        for (uint32_t g = 1; g < gapCount; ++g)
            if (gaps[g].weight < smallestWeight) smallest = g, smallestWeight = gaps[g].weight;
        const uint32_t end = (gaps[smallest].start + gaps[smallest].length) % kTileNeighbours;
        for (direction = gaps[smallest].start; direction != end; direction = (direction + 1) % kTileNeighbours)
            if (exists[direction])
                PaintPoint({uint32_t(int32_t(p.x) + kTileDirections[direction][0]),
                            uint32_t(int32_t(p.y) + kTileDirections[direction][1])});
        --gapCount;
        for (uint32_t g = smallest; g < gapCount; ++g) gaps[g] = gaps[g + 1];
    } while (gapCount > 1);
}

// TRmgTerrainPainter::wouldBeInvalidHoriz GOG 0x5b6320 (isHorizontalGap in older homm3-decomp); the one-argument
// form (upstream isInvalidHoriz) passes the cell's own terrain.
bool TerrainPainter::IsHorizontalGap(const TilePoint& p, int32_t terrain) {
    // covers: TRmgTerrainPainter::initializePackedCell GOG 0x5b3dd0 via Terrain -> Cell -> InitializePackedCell
    return p.x > 0 && p.x < size_.x - 1 && Terrain({p.x - 1, p.y}) != terrain && Terrain({p.x + 1, p.y}) != terrain;
}

// TRmgTerrainPainter::wouldBeInvalidVert GOG 0x5b6430 (isVerticalGap in older homm3-decomp).
bool TerrainPainter::IsVerticalGap(const TilePoint& p, int32_t terrain) {
    // covers: TRmgTerrainPainter::initializePackedCell GOG 0x5b3dd0 via Terrain -> Cell -> InitializePackedCell
    return p.y > 0 && p.y < size_.y - 1 && Terrain({p.x, p.y - 1}) != terrain && Terrain({p.x, p.y + 1}) != terrain;
}

void TerrainPainter::BuildMatchingNeighbourMask(const TilePoint& p, bool* m) {
    // covers: TRmgTerrainPainter::initializePackedCell GOG 0x5b3dd0 via Terrain -> Cell -> InitializePackedCell
    const int32_t terrain = Terrain(p);
    const uint32_t north = p.y > 0 ? p.y - 1 : p.y, south = p.y < size_.y - 1 ? p.y + 1 : p.y;
    const uint32_t west = p.x > 0 ? p.x - 1 : p.x, east = p.x < size_.x - 1 ? p.x + 1 : p.x;
    m[N] = Terrain({p.x, north}) == terrain;
    m[S] = Terrain({p.x, south}) == terrain;
    m[W] = Terrain({west, p.y}) == terrain;
    m[E] = Terrain({east, p.y}) == terrain;
    m[NW] = (m[N] || m[W]) && Terrain({west, north}) == terrain;
    m[NE] = (m[N] || m[E]) && Terrain({east, north}) == terrain;
    m[SW] = (m[S] || m[W]) && Terrain({west, south}) == terrain;
    m[SE] = (m[S] || m[E]) && Terrain({east, south}) == terrain;
}

bool TerrainPainter::HasSeparatedNeighbours(const TilePoint& p) {
    bool m[kTileNeighbours];
    BuildMatchingNeighbourMask(p, m);
    uint32_t first = 0;
    while (m[first]) {
        first = (first + 1) % kTileNeighbours;
        if (first == 0) return false;
    }
    uint32_t d = first;
    do {
        d = (d + 1) % kTileNeighbours;
        if (d == first) return false;
    } while (!m[d]);
    do {
        d = (d + 1) % kTileNeighbours;
        if (d == first) return false;
    } while (m[d]);
    while (!m[d]) {
        d = (d + 1) % kTileNeighbours;
        if (d == first) return false;
    }
    return true;
}

void TerrainPainter::BuildNeighbourKinds(const TilePoint& p, int32_t* k) {
    const int32_t terrain = Terrain(p);
    const uint32_t north = p.y > 0 ? p.y - 1 : p.y, south = p.y < size_.y - 1 ? p.y + 1 : p.y;
    const uint32_t west = p.x > 0 ? p.x - 1 : p.x, east = p.x < size_.x - 1 ? p.x + 1 : p.x;
    k[N] = NeighbourKind(terrain, Terrain({p.x, north}));
    k[S] = NeighbourKind(terrain, Terrain({p.x, south}));
    k[W] = NeighbourKind(terrain, Terrain({west, p.y}));
    k[E] = NeighbourKind(terrain, Terrain({east, p.y}));
    k[NW] = NeighbourKind(terrain, Terrain({west, north}));
    k[NE] = NeighbourKind(terrain, Terrain({east, north}));
    k[SW] = NeighbourKind(terrain, Terrain({west, south}));
    k[SE] = NeighbourKind(terrain, Terrain({east, south}));
}

bool TerrainPainter::HasMatchingDiagonalNeighbour(const TilePoint& p, bool flipX, bool flipY) {
    static const int32_t kOffsets[4][2][2] = {
        {{-1, 1}, {1, -1}}, {{1, 1}, {-1, -1}}, {{-1, -1}, {1, 1}}, {{1, -1}, {-1, 1}}};
    const int32_t terrain = Terrain(p);
    const auto& pair = kOffsets[(int(flipY) << 1) | int(flipX)];
    const int32_t maxX = int32_t(size_.x) - 1, maxY = int32_t(size_.y) - 1;
    TilePoint q{uint32_t(Clamp(0, int32_t(p.x) + pair[0][0], maxX)), uint32_t(Clamp(0, int32_t(p.y) + pair[0][1], maxY))};
    if (Terrain(q) == terrain) return true;
    q = {uint32_t(Clamp(0, int32_t(p.x) + pair[1][0], maxX)), uint32_t(Clamp(0, int32_t(p.y) + pair[1][1], maxY))};
    return Terrain(q) == terrain;
}

bool TerrainPainter::HasDifferentOuterAxisNeighbour(const TilePoint& p, bool flipX, bool flipY) {
    static const int32_t kOffsets[4][2] = {{2, 2}, {-2, 2}, {2, -2}, {-2, -2}};
    const int32_t terrain = Terrain(p);
    const auto& o = kOffsets[(int(flipY) << 1) | int(flipX)];
    TilePoint q{uint32_t(Clamp(0, int32_t(p.x) + o[0], int32_t(size_.x) - 1)), p.y};
    if (Terrain(q) != terrain) return true;
    q = {p.x, uint32_t(Clamp(0, int32_t(p.y) + o[1], int32_t(size_.y) - 1))};
    return Terrain(q) != terrain;
}

void TerrainPainter::PaintTransitions() {
    // covers: TRmgTerrainPainter::initializePackedCell GOG 0x5b3dd0 via Terrain -> Cell -> InitializePackedCell
    const uint32_t w = size_.x, h = size_.y;
    std::vector<uint8_t> edges(size_t(w) * h);
    auto bump = [&](uint32_t x1, uint32_t y1, uint32_t x2, uint32_t y2) {
        ++edges[y1 * w + x1];
        ++edges[y2 * w + x2];
    };
    TilePoint p;
    for (p.y = 0; p.y < h - 1; ++p.y) {
        int32_t terrain = Terrain({0, p.y});
        if (Terrain({1, p.y}) != terrain) bump(0, p.y, 1, p.y);
        if (Terrain({1, p.y + 1}) != terrain) bump(0, p.y, 1, p.y + 1);
        if (Terrain({0, p.y + 1}) != terrain) bump(0, p.y, 0, p.y + 1);
        for (p.x = 1; p.x < w - 1; ++p.x) {
            terrain = Terrain(p);
            if (Terrain({p.x + 1, p.y}) != terrain) bump(p.x, p.y, p.x + 1, p.y);
            if (Terrain({p.x + 1, p.y + 1}) != terrain) bump(p.x, p.y, p.x + 1, p.y + 1);
            if (Terrain({p.x, p.y + 1}) != terrain) bump(p.x, p.y, p.x, p.y + 1);
            if (Terrain({p.x - 1, p.y + 1}) != terrain) bump(p.x, p.y, p.x - 1, p.y + 1);
        }
        terrain = Terrain(p);
        if (Terrain({p.x, p.y + 1}) != terrain) bump(p.x, p.y, p.x, p.y + 1);
        if (Terrain({p.x - 1, p.y + 1}) != terrain) bump(p.x, p.y, p.x - 1, p.y + 1);
    }
    for (p.x = 0; p.x < w - 1; ++p.x) {
        const int32_t terrain = Terrain(p);
        if (Terrain({p.x + 1, p.y}) != terrain) bump(p.x, p.y, p.x + 1, p.y);
    }
    for (p.y = 0; p.y < h; ++p.y)
        for (p.x = 0; p.x < w; ++p.x) {
            if (edges[p.y * w + p.x] > 0) {
                int32_t kinds[kTileNeighbours];
                BuildNeighbourKinds(p, kinds);
                bool fx = false, fy = false;
                int32_t transition = SelectTerrainTransition(kinds, fx, fy);
                if (transition == kNWBlend) {
                    if (HasMatchingDiagonalNeighbour(p, fx, fy)) transition = kNWDiagBlend;
                } else if (transition == kNWHard) {
                    if (HasMatchingDiagonalNeighbour(p, fx, fy)) transition = kNWDiagHard;
                } else if (transition == kSEBlend) {
                    if (HasDifferentOuterAxisNeighbour(p, fx, fy)) transition = kSEDiagBlend;
                } else if (transition == kSEHard) {
                    if (HasDifferentOuterAxisNeighbour(p, fx, fy)) transition = kSEDiagHard;
                }
                TerrainTile tile = Tile(p);
                int32_t frame;
                if (transition) frame = SelectTransitionFrame(tile.terrain, transition, fx, fy, tile.frame, rng_);
                else frame = SelectBaseFrame(p, tile.terrain, tile.frame);
                if (tile.frame != frame || tile.flipX != fx || tile.flipY != fy) {
                    tile.flipX = fx;
                    tile.flipY = fy;
                    tile.frame = frame;
                    SetTile(p, tile);
                }
            } else {
                TerrainTile tile = Tile(p);
                const int32_t frame = SelectBaseFrame(p, tile.terrain, tile.frame);
                if (tile.frame != frame || tile.flipX || tile.flipY) {
                    tile.frame = frame;
                    tile.flipX = tile.flipY = false;
                    SetTile(p, tile);
                }
            }
        }
}

void TerrainPainter::Finish() {
    do {
        while (!repairPoints_.empty()) {
            const TilePoint p = *repairPoints_.begin();  // a copy: repairing erases it
            RepairTerrainPoint(p);
        }
        while (!otherTerrainPoints_.empty()) {
            const TilePoint p = *otherTerrainPoints_.begin();
            otherTerrainPoints_.erase(p);
            if (NeedsTerrainRepair(p)) PaintPoint(p);
        }
    } while (!repairPoints_.empty());
    PaintTransitions();
}

int32_t TerrainPainter::ChangeTerrain(int32_t terrain, int32_t strength) {
    // covers: TRmgTerrainPainter::initializePackedCell GOG 0x5b3dd0 via Finish -> PaintTransitions -> Terrain -> Cell -> InitializePackedCell
    const int32_t previous = paintTerrain_;
    Finish();
    paintTerrain_ = terrain;
    strength_ = strength;
    return previous;
}

// The tables (decoded from the exe; Diff_RmgTerrainTables compares them with it).
const PatternEntry kLandPatterns[79] = {
    {2, 0}, {2, 0}, {2, 0}, {2, 0}, {3, 0}, {3, 0}, {3, 0}, {3, 0}, {4, 0}, {4, 0}, {4, 0}, {4, 0}, {5, 0}, {5, 0},
    {5, 0}, {5, 0}, {6, 0}, {6, 0}, {7, 0}, {7, 0}, {8, 0}, {8, 0}, {8, 0}, {8, 0}, {9, 0}, {9, 0}, {9, 0}, {9, 0},
    {10, 0}, {10, 0}, {10, 0}, {10, 0}, {11, 0}, {11, 0}, {11, 0}, {11, 0}, {12, 0}, {12, 0}, {13, 0}, {13, 0},
    {14, 0}, {15, 0}, {16, 0}, {17, 0}, {18, 0}, {19, 0}, {20, 0}, {21, 0}, {22, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0},
    {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1},
    {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {23, 0}, {24, 0}, {25, 0}, {26, 0}, {28, 0}, {27, 0}};
const PatternEntry kDirtPatterns[46] = {
    {8, 0},  {8, 0},  {8, 0},  {8, 0},  {9, 0},  {9, 0},  {9, 0},  {9, 0},  {10, 0}, {10, 0}, {10, 0}, {10, 0},
    {11, 0}, {11, 0}, {11, 0}, {11, 0}, {12, 0}, {12, 0}, {13, 0}, {13, 0}, {16, 0}, {0, 0},  {0, 0},  {0, 0},
    {0, 0},  {0, 0},  {0, 0},  {0, 0},  {0, 0},  {0, 1},  {0, 1},  {0, 1},  {0, 1},  {0, 1},  {0, 1},  {0, 1},
    {0, 1},  {0, 1},  {0, 1},  {0, 1},  {0, 1},  {0, 1},  {0, 1},  {0, 1},  {0, 1},  {24, 0}};
const PatternEntry kSandPatterns[24] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0},
                                        {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1},
                                        {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}, {0, 1}};
const PatternEntry kWaterPatterns[33] = {{8, 0},  {8, 0},  {8, 0},  {8, 0},  {9, 0},  {9, 0},  {9, 0},
                                         {9, 0},  {10, 0}, {10, 0}, {10, 0}, {10, 0}, {11, 0}, {11, 0},
                                         {11, 0}, {11, 0}, {12, 0}, {12, 0}, {13, 0}, {13, 0}, {16, 0},
                                         {0, 0},  {0, 0},  {0, 0},  {0, 0},  {0, 0},  {0, 0},  {0, 0},
                                         {0, 0},  {0, 0},  {0, 0},  {0, 0},  {0, 0}};
const TransitionEntry kRockTransitions[48] = {
    {0, 0, 0},  {0, 0, 0},  {0, 0, 0},  {0, 0, 0},  {0, 0, 0},  {0, 0, 0},  {0, 0, 0},  {0, 0, 0},
    {8, 0, 0},  {8, 0, 0},  {8, 1, 0},  {8, 1, 0},  {8, 0, 1},  {8, 0, 1},  {8, 1, 1},  {8, 1, 1},
    {9, 0, 0},  {9, 0, 0},  {9, 1, 0},  {9, 1, 0},  {10, 0, 0}, {10, 0, 0}, {10, 0, 1}, {10, 0, 1},
    {11, 0, 0}, {11, 0, 0}, {11, 1, 0}, {11, 1, 0}, {11, 0, 1}, {11, 0, 1}, {11, 1, 1}, {11, 1, 1},
    {12, 0, 0}, {12, 0, 0}, {12, 1, 0}, {12, 1, 0}, {12, 0, 1}, {12, 0, 1}, {12, 1, 1}, {12, 1, 1},
    {13, 0, 0}, {13, 0, 0}, {13, 1, 0}, {13, 1, 0}, {13, 0, 1}, {13, 0, 1}, {13, 1, 1}, {13, 1, 1}};

}  // namespace h3::rmg
