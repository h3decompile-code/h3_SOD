// RMG road/river painter diff test (h3/rmg/line_painter.h, GOG only): the image's TRoadPlacementOp /
// TRiverPlacementOp walk random polylines over random maps (water and rock block, other lines already there) through
// a map adapter with the game's vtable layout; the port does the same on a copy. Compared: every cell's line kind,
// frame and flips, and the RNG state. The two pattern tables are C++ globals: the test constructs them.
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "difftest/rng_trace.h"
#include "h3/core/random.h"
#include "h3/rmg/line_painter.h"
#include "test.h"

namespace {
namespace g {  // GOG addresses
constexpr uint32_t kSrand = 0x617e4f, kRand = 0x617e5c;
constexpr uint32_t kTableCtor = 0x4f9be0;      // thiscall(table, count, const int* patterns)
constexpr uint32_t kRoadTable = 0x69e650, kRoadPatterns = 0x6411ac;
constexpr uint32_t kRiverTable = 0x69e5d0, kRiverPatterns = 0x641140;
constexpr uint32_t kRoadOpCtor = 0x55f3b0;     // thiscall(op, adapter, type, const TTilePoint& start)
constexpr uint32_t kRiverOpCtor = 0x55ee50;
constexpr uint32_t kDrawTo = 0x4fa2b0;         // thiscall(walker = op + 0x10, const TTilePoint&)
constexpr uint32_t kTileDirections = 0x6a80a8;
}  // namespace g

uint8_t* At(uint32_t va) { return reinterpret_cast<uint8_t*>(uintptr_t(va)); }

struct Cell {
    int32_t terrain = 0, line = 0, frame = 0;
    bool flipX = false, flipY = false;
    bool operator==(const Cell& o) const {
        return terrain == o.terrain && line == o.line && frame == o.frame && flipX == o.flipX && flipY == o.flipY;
    }
};
struct Grid {
    uint32_t w = 0, h = 0;
    std::vector<Cell> cells;
    Cell& at(uint32_t x, uint32_t y) { return cells[y * w + x]; }
};

// TTilePoint and TRmgTerrainTile have constructors: returned through a hidden pointer, as in the game.
struct ImgPoint {
    uint32_t x, y;
    ImgPoint() {}
    ImgPoint(uint32_t a, uint32_t b) : x(a), y(b) {}
};
struct ImgTile {
    int32_t terrain, frame;
    bool flipX, flipY;
    ImgTile() {}
};
class ImgLineMap {
public:
    explicit ImgLineMap(Grid* g) : grid(g) {}
    virtual ~ImgLineMap() {}
    virtual void setTile(const ImgPoint& p, const ImgTile& t) {
        Cell& c = grid->at(p.x, p.y);
        c.line = t.terrain, c.frame = t.frame, c.flipX = t.flipX, c.flipY = t.flipY;
    }
    virtual void setLineType(const ImgPoint& p, int v) { grid->at(p.x, p.y).line = v; }
    virtual ImgPoint getSize() { return ImgPoint(grid->w, grid->h); }
    virtual ImgTile getTile(const ImgPoint& p) {
        const Cell& c = grid->at(p.x, p.y);
        ImgTile t;
        t.terrain = c.line, t.frame = c.frame, t.flipX = c.flipX, t.flipY = c.flipY;
        return t;
    }
    virtual int getLineType(const ImgPoint& p) { return grid->at(p.x, p.y).line; }
    virtual int getTerrain(const ImgPoint& p) { return grid->at(p.x, p.y).terrain; }
    Grid* grid;
};

class OurLineMap : public h3::rmg::LineMap {
public:
    explicit OurLineMap(Grid* g) : grid(g) {}
    void SetTile(const h3::rmg::TilePoint& p, const h3::rmg::TerrainTile& t) override {
        Cell& c = grid->at(p.x, p.y);
        c.line = t.terrain, c.frame = t.frame, c.flipX = t.flipX, c.flipY = t.flipY;
    }
    void SetLineType(const h3::rmg::TilePoint& p, int32_t v) override { grid->at(p.x, p.y).line = v; }
    h3::rmg::TilePoint Size() override { return {grid->w, grid->h}; }
    h3::rmg::TerrainTile GetTile(const h3::rmg::TilePoint& p) override {
        const Cell& c = grid->at(p.x, p.y);
        return {c.line, c.frame, c.flipX, c.flipY};
    }
    int32_t GetLineType(const h3::rmg::TilePoint& p) override { return grid->at(p.x, p.y).line; }
    int32_t GetTerrain(const h3::rmg::TilePoint& p) override { return grid->at(p.x, p.y).terrain; }
    Grid* grid;
};

void InitImageTables() {
    static bool done = false;
    if (done) return;
    done = true;
    ref::CallThis<void>(g::kTableCtor, g::kRoadTable, 17, g::kRoadPatterns);
    ref::CallThis<void>(g::kTableCtor, g::kRiverTable, 13, g::kRiverPatterns);
    std::memcpy(At(g::kTileDirections), h3::rmg::kTileDirections, sizeof h3::rmg::kTileDirections);
}

}  // namespace

TEST(Diff_RmgLines) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    InitImageTables();
    // The port's tables equal the exe's frame patterns.
    CHECK(std::memcmp(At(g::kRoadPatterns), h3::rmg::RoadPatterns().framePatterns.data(), 17 * 4) == 0);
    CHECK(std::memcmp(At(g::kRiverPatterns), h3::rmg::RiverPatterns().framePatterns.data(), 13 * 4) == 0);
    std::mt19937 rng(424242);
    const int cases = test::Cases(4000);
    int bad = 0, faults = 0;
    size_t cells = 0;
    for (int n = 0; n < cases && bad < 5; ++n) {
        const bool river = rng() % 2 != 0;
        const uint32_t frames = river ? 13 : 17;
        Grid theirs;
        theirs.w = 2 + rng() % 30;
        theirs.h = 2 + rng() % 30;
        theirs.cells.resize(theirs.w * theirs.h);
        const int blockers = int(rng() % 4);
        for (Cell& c : theirs.cells) {
            c.terrain = int32_t(rng() % 8);
            if (blockers && rng() % 10 < uint32_t(blockers)) c.terrain = 8 + int32_t(rng() % 2);
            if (rng() % 12 == 0) {  // a line already there
                c.line = 1 + int32_t(rng() % 3);
                c.frame = int32_t(rng() % frames);
                c.flipX = rng() % 2 != 0, c.flipY = rng() % 2 != 0;
            }
        }
        Grid ours = theirs;
        const uint32_t seed = rng();
        ref::CallCdecl<void>(g::kSrand, seed);
        h3::Random mine;
        mine.Seed(seed);
        ImgLineMap imgMap(&theirs);
        OurLineMap ourMap(&ours);
        const int32_t type = 1 + int32_t(rng() % 3);
        const ImgPoint start(rng() % theirs.w, rng() % theirs.h);
        uint8_t op[0x40] = {};
        uint32_t theirFault = throwcatch::CallGuarded(
            [&] { ref::CallThis<void>(river ? g::kRiverOpCtor : g::kRoadOpCtor, op, &imgMap, type, &start); });
        h3::rmg::LinePainter* painter = nullptr;
        uint32_t ourFault = throwcatch::CallGuarded([&] {
            painter = new h3::rmg::LinePainter(&ourMap, river ? h3::rmg::RiverPatterns() : h3::rmg::RoadPatterns(), type,
                                               {start.x, start.y}, mine);
        });
        const int segments = int(rng() % 6);
        for (int s = 0; s < segments && !theirFault && !ourFault; ++s) {
            const ImgPoint dest(rng() % theirs.w, rng() % theirs.h);
            theirFault = throwcatch::CallGuarded([&] { ref::CallThis<void>(g::kDrawTo, op + 0x10, &dest); });
            ourFault = throwcatch::CallGuarded([&] { painter->DrawTo({dest.x, dest.y}); });
        }
        delete painter;
        if (theirFault || ourFault) {
            ++faults;
            if (theirFault != ourFault && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(n) + ": fault " + std::to_string(theirFault) +
                                                   " vs " + std::to_string(ourFault));
            continue;
        }
        bool same = rngtrace::SameRng(g::kRand, mine);
        size_t diff = 0;
        for (size_t i = 0; i < theirs.cells.size() && same; ++i)
            if (!(theirs.cells[i] == ours.cells[i])) same = false, diff = i;
        cells += theirs.cells.size();
        if (!same && bad++ < 5) {
            const Cell& a = theirs.cells[diff];
            const Cell& b = ours.cells[diff];
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(n) + (river ? " river" : " road") + " cell " +
                                               std::to_string(diff % theirs.w) + "," + std::to_string(diff / theirs.w) +
                                               ": " + std::to_string(a.line) + "/" + std::to_string(a.frame) + "/" +
                                               std::to_string(a.flipX) + std::to_string(a.flipY) + " vs " +
                                               std::to_string(b.line) + "/" + std::to_string(b.frame) + "/" +
                                               std::to_string(b.flipX) + std::to_string(b.flipY));
        }
    }
    std::printf("  %d polylines, %zu cells, %d faulted alike\n", cases, cells, faults);
    CHECK_EQ(bad, 0);
}
