// RMG terrain painter diff test (h3/rmg/terrain_painter.h, GOG only): the image's TTerrainPlacementOp paints random
// rectangles with random terrains (brush changes in between) onto random maps through a map adapter with the
// game's vtable layout; the port does the same on a copy. Compared: every cell (terrain, frame, flips) after the
// painter is destroyed (which finishes it), and the RNG state. The terrain rules are C++ globals the stand does not
// construct: the test runs their constructors with the arguments of their static initializers. The rule tables of the
// port are compared with the exe's first.
#include <windows.h>

#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "difftest/rng_trace.h"
#include "h3/core/random.h"
#include "h3/rmg/terrain_painter.h"
#include "test.h"

namespace {
namespace g {  // GOG addresses
constexpr uint32_t kSrand = 0x617e4f, kRand = 0x617e5c;
constexpr uint32_t kOpCtor = 0x5b7250;          // thiscall(op, map, terrain, strength)
constexpr uint32_t kOpDtor = 0x5b72f0;          // thiscall(op)
constexpr uint32_t kOpChange = 0x5b7520;        // thiscall(op, terrain, strength)
constexpr uint32_t kOpPaint = 0x5b7690;         // thiscall(op, x, y, w, h)
constexpr uint32_t kPatternRuleCtor = 0x5b3780; // thiscall(rule, blends, separated, chance, count, entries)
constexpr uint32_t kTableRuleCtor = 0x5b3a20;   // thiscall(rule)
constexpr uint32_t kPatternTableCtor = 0x5b3940; // thiscall(table)
constexpr uint32_t kPatternTable = 0x6a4158;
constexpr uint32_t kRules = 0x642bd8;           // TRmgTerrainRule* [10]
constexpr uint32_t kRock = 0x6424a8, kLand = 0x642628, kDirt = 0x6428a0, kSand = 0x642a10, kWater = 0x642ad0;
constexpr uint32_t kTileDirections = 0x6a80a8;
}  // namespace g

uint8_t* At(uint32_t va) { return reinterpret_cast<uint8_t*>(uintptr_t(va)); }

struct Grid {
    uint32_t w = 0, h = 0;
    std::vector<h3::rmg::TerrainTile> cells;
    h3::rmg::TerrainTile& at(uint32_t x, uint32_t y) { return cells[y * w + x]; }
};

// The game's TTerrainPlacementOp::TAbstractMap layout (MSVC thiscall, a 12-byte tile returned through a hidden
// pointer, the size through an output reference).
struct ImgPoint {
    uint32_t x, y;
};
struct ImgTile {
    int32_t terrain, frame;
    bool flipX, flipY;
    ImgTile() {}
};
class ImgMap {
public:
    explicit ImgMap(Grid* g) : grid(g) {}
    virtual ~ImgMap() {}
    virtual void setTile(const ImgPoint& p, const ImgTile& t) {
        grid->at(p.x, p.y) = {t.terrain, t.frame, t.flipX, t.flipY};
    }
    virtual void setFrame(const ImgPoint& p, int f) { grid->at(p.x, p.y).frame = f; }
    virtual ImgPoint& getSize(ImgPoint& out) {
        out.x = grid->w;
        out.y = grid->h;
        return out;
    }
    virtual ImgTile getTile(const ImgPoint& p) {
        const h3::rmg::TerrainTile& c = grid->at(p.x, p.y);
        ImgTile t;
        t.terrain = c.terrain, t.frame = c.frame, t.flipX = c.flipX, t.flipY = c.flipY;
        return t;
    }
    virtual int getTerrain(const ImgPoint& p) { return grid->at(p.x, p.y).terrain; }
    virtual int getFrame(const ImgPoint& p) { return grid->at(p.x, p.y).frame; }
    Grid* grid;
};

class OurMap : public h3::rmg::TerrainMap {
public:
    explicit OurMap(Grid* g) : grid(g) {}
    void SetTile(const h3::rmg::TilePoint& p, const h3::rmg::TerrainTile& t) override { grid->at(p.x, p.y) = t; }
    void SetFrame(const h3::rmg::TilePoint& p, int32_t f) override { grid->at(p.x, p.y).frame = f; }
    h3::rmg::TilePoint Size() override { return {grid->w, grid->h}; }
    h3::rmg::TerrainTile GetTile(const h3::rmg::TilePoint& p) override { return grid->at(p.x, p.y); }
    int32_t GetTerrain(const h3::rmg::TilePoint& p) override { return grid->at(p.x, p.y).terrain; }
    int32_t GetFrame(const h3::rmg::TilePoint& p) override { return grid->at(p.x, p.y).frame; }
    Grid* grid;
};

void InitImageRules() {
    static bool done = false;
    if (done) return;
    done = true;
    uint32_t rules[10];
    std::memcpy(rules, At(g::kRules), sizeof rules);
    const struct {
        int blends, separated, chance, count;
        uint32_t entries;
    } kArgs[9] = {{1, 1, 50, 46, g::kDirt},  {0, 1, 70, 24, g::kSand}, {1, 1, 50, 79, g::kLand},
                  {1, 1, 80, 79, g::kLand},  {1, 1, 80, 79, g::kLand}, {1, 1, 80, 79, g::kLand},
                  {1, 1, 60, 79, g::kLand},  {1, 1, 80, 79, g::kLand}, {0, 0, 0, 33, g::kWater}};
    for (int i = 0; i < 9; ++i)
        ref::CallThis<void>(g::kPatternRuleCtor, rules[i], kArgs[i].blends, kArgs[i].separated, kArgs[i].chance,
                            kArgs[i].count, kArgs[i].entries);
    ref::CallThis<void>(g::kTableRuleCtor, rules[9]);
    ref::CallThis<void>(g::kPatternTableCtor, g::kPatternTable);
    std::memcpy(At(g::kTileDirections), h3::rmg::kTileDirections, sizeof h3::rmg::kTileDirections);
}

const uint32_t kFrameCounts[10] = {46, 24, 79, 79, 79, 79, 79, 79, 33, 48};


}  // namespace

TEST(Diff_RmgTerrainTables) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    int bad = 0;
    auto patterns = [&](uint32_t va, const h3::rmg::PatternEntry* ours, int count, const char* name) {
        for (int i = 0; i < count; ++i) {
            int32_t t;
            std::memcpy(&t, At(va + 8 * i), 4);
            if (t != ours[i].transition || bool(At(va + 8 * i)[4]) != ours[i].special) {
                if (bad++ < 5) test::Fail(__FILE__, __LINE__, std::string(name) + " " + std::to_string(i));
                return;
            }
        }
    };
    patterns(g::kLand, h3::rmg::kLandPatterns, 79, "land");
    patterns(g::kDirt, h3::rmg::kDirtPatterns, 46, "dirt");
    patterns(g::kSand, h3::rmg::kSandPatterns, 24, "sand");
    patterns(g::kWater, h3::rmg::kWaterPatterns, 33, "water");
    for (int i = 0; i < 48; ++i) {
        int32_t t;
        std::memcpy(&t, At(g::kRock + 8 * i), 4);
        const auto& o = h3::rmg::kRockTransitions[i];
        if ((t != o.transition || bool(At(g::kRock + 8 * i)[4]) != o.flipX || bool(At(g::kRock + 8 * i)[5]) != o.flipY) &&
            bad++ < 5)
            test::Fail(__FILE__, __LINE__, "rock " + std::to_string(i));
    }
    CHECK_EQ(bad, 0);
}

TEST(Diff_RmgTerrainPainter) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    InitImageRules();
    std::mt19937 rng(31337);
    const int cases = test::Cases(2400);
    int bad = 0, faults = 0;
    size_t cells = 0;
    for (int n = 0; n < cases && bad < 5; ++n) {
        Grid theirs;
        theirs.w = 2 + rng() % 30;
        theirs.h = 2 + rng() % 30;
        theirs.cells.resize(theirs.w * theirs.h);
        // A base of one or a few terrains in blocks, with valid base frames.
        const int palette = 1 + int(rng() % 4);
        int32_t terrains[4];
        for (int& t : terrains) t = int32_t(rng() % 10);
        const uint32_t block = 1 + rng() % 6;
        for (uint32_t y = 0; y < theirs.h; ++y)
            for (uint32_t x = 0; x < theirs.w; ++x) {
                const int32_t t = terrains[((x / block) * 7 + (y / block) * 3 + rng() % 2 * (rng() % 4 == 0)) % palette];
                theirs.at(x, y) = {t, int32_t(rng() % kFrameCounts[t]), false, false};
            }
        Grid ours = theirs;
        const uint32_t seed = rng();
        ref::CallCdecl<void>(g::kSrand, seed);
        h3::Random mine;
        mine.Seed(seed);

        ImgMap imgMap(&theirs);
        OurMap ourMap(&ours);
        int32_t terrain = int32_t(rng() % 10);
        const int32_t strength = rng() % 3 ? 4 : 8;
        uint8_t op[8] = {};
        ref::CallThis<void>(g::kOpCtor, op, &imgMap, terrain, strength);
        // A fault (the original divides by a zero frame count for some neighbourhoods) must happen on both sides at
        // the same step; the painters are then abandoned.
        auto* painter = new h3::rmg::TerrainPainter(&ourMap, terrain, strength, mine);
        uint32_t theirFault = 0, ourFault = 0;
        const int strokes = 1 + int(rng() % 8);
        for (int s = 0; s <= strokes && !theirFault && !ourFault; ++s) {
            if (s == strokes) {
                theirFault = throwcatch::CallGuarded([&] { ref::CallThis<void>(g::kOpDtor, op); });
                ourFault = throwcatch::CallGuarded([&] { delete painter; });
                break;
            }
            if (s && rng() % 3 == 0) {
                terrain = int32_t(rng() % 10);
                theirFault = throwcatch::CallGuarded([&] { ref::CallThis<void>(g::kOpChange, op, terrain, strength); });
                ourFault = throwcatch::CallGuarded([&] { painter->ChangeTerrain(terrain, strength); });
                if (theirFault || ourFault) break;
            }
            const uint32_t x = rng() % theirs.w, y = rng() % theirs.h;
            const uint32_t w = 1 + rng() % (theirs.w - x), h = 1 + rng() % (theirs.h - y);
            theirFault = throwcatch::CallGuarded([&] { ref::CallThis<void>(g::kOpPaint, op, x, y, w, h); });
            ourFault = throwcatch::CallGuarded([&] { painter->PaintRectangle(x, y, w, h); });
        }
        if (theirFault || ourFault) {
            faults += theirFault != 0;
            if (theirFault != ourFault && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(n) + ": fault " + std::to_string(theirFault) +
                                                   " vs " + std::to_string(ourFault));
            continue;  // both painters leak
        }
        bool same = rngtrace::SameRng(g::kRand, mine);
        uint32_t diff = 0;
        for (uint32_t i = 0; i < theirs.cells.size() && same; ++i) {
            const auto& a = theirs.cells[i];
            const auto& b = ours.cells[i];
            if (a.terrain != b.terrain || a.frame != b.frame || a.flipX != b.flipX || a.flipY != b.flipY) {
                same = false;
                diff = i;
            }
        }
        cells += theirs.cells.size();
        if (!same && bad++ < 5) {
            const auto& a = theirs.cells[diff];
            const auto& b = ours.cells[diff];
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(n) + " " + std::to_string(theirs.w) + "x" +
                                               std::to_string(theirs.h) + " cell " + std::to_string(diff % theirs.w) +
                                               "," + std::to_string(diff / theirs.w) + ": " + std::to_string(a.terrain) +
                                               "/" + std::to_string(a.frame) + "/" + std::to_string(a.flipX) +
                                               std::to_string(a.flipY) + " vs " + std::to_string(b.terrain) + "/" +
                                               std::to_string(b.frame) + "/" + std::to_string(b.flipX) +
                                               std::to_string(b.flipY));
        }
    }
    std::printf("  %d maps, %zu cells, %d faulted alike\n", cases, cells, faults);
    CHECK_EQ(bad, 0);
}

