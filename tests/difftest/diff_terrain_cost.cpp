// Diff test of the adventure-map movement cost and the AI's terrain statistics (h3/adv/terrain_cost.*): the cost tables
// against the exe's; calcTerrainCost and getSpecialTerrain on synthetic cells (every parameter, the special grounds, a
// hero in the cell, drawing lists over random objects and templates); aiExamineMap on the test maps after loadMap
// (LoadMapStand) with the doubles compared bit for bit.
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/h3m_load_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/throw_catch.h"
#include "h3/mod/hdplus.h"
#include "h3/map/h3m_random.h"
#include "h3/map/newmap_gates_grail.h"
#include "h3/adv/terrain_cost.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using namespace h3mtest;

namespace {
namespace tc {
constexpr ref::Addr kCalcTerrainCost = {0x4b14a0, 0x4b1570};  // fastcall(cell, flags, limit, level, roads, fly, water, native, sand)
constexpr ref::Addr kSpecialTerrain = {0x4fd470, 0x4fd190};   // thiscall NewmapCell::getSpecialTerrain() -> int
constexpr ref::Addr kGetMapObject = {0x4fd220, 0x4fcf40};     // thiscall NewmapCell::getMapObject() -> int
constexpr ref::Addr kCellIsTrigger = {0x4fd2d0, 0x4fcff0};    // thiscall NewmapCell::cellIsTrigger() -> bool
constexpr ref::Addr kIsDiggable = {0x4fd340, 0x4fd060};       // thiscall NewmapCell::isDiggable() -> bool
constexpr ref::Addr kAiExamineMap = {0x52bea0, 0x52bcf0};     // cdecl aiExamineMap()
constexpr ref::Addr kCostTable = {0x63e510, 0x63d4f0};        // i32[13][4]
constexpr ref::Addr kRoadRows = {0x63e5e0, 0x63d5c0};         // i32[4]
constexpr ref::Addr kDiagonal = {0x63e5f0, 0x63d5d0};         // float √2
constexpr ref::Addr kSpellCost = {0x6778ac, 0x6768cc};        // i32[4]
constexpr ref::Addr kStats = {0x6818b0, 0x6808b8};            // double rough[3], water
constexpr uint32_t kHeroes = 0x21620;                         // game -> H3Hero[156] (0x492)
}  // namespace tc

// The image's cell (0x26 bytes) from ours; the drawing records go into `draws` (kept alive by the caller).
void ToImageCell(const MapCell& c, uint8_t* e, std::vector<uint8_t>& draws) {
    std::memset(e, 0, kCellSize);
    std::memcpy(e, &c.setup, 4);
    e[4] = c.terrain;
    e[5] = c.terrainSprite;
    e[6] = c.river;
    e[7] = c.riverSprite;
    e[8] = c.road;
    e[9] = c.roadSprite;
    std::memcpy(e + 0xC, &c.flags, 2);
    draws.assign(4 * c.draws.size() + 4, 0);
    for (size_t k = 0; k < c.draws.size(); ++k) {
        std::memcpy(draws.data() + 4 * k, &c.draws[k].object, 2);
        draws[4 * k + 2] = c.draws[k].tile;
        draws[4 * k + 3] = c.draws[k].layer;
    }
    const uint32_t b = c.draws.empty() ? 0 : uint32_t(uintptr_t(draws.data()));
    const uint32_t en = c.draws.empty() ? 0 : uint32_t(uintptr_t(draws.data() + 4 * c.draws.size()));
    std::memcpy(e + 0x12, &b, 4);
    std::memcpy(e + 0x16, &en, 4);
    std::memcpy(e + 0x1A, &en, 4);
    std::memcpy(e + 0x1E, &c.objectType, 4);
    std::memcpy(e + 0x22, &c.objectSubtype, 2);
    std::memcpy(e + 0x24, &c.drawnObject, 2);
}

std::vector<h3::adv::HeroUnder> ImageHeroes(const uint8_t* g) {
    std::vector<h3::adv::HeroUnder> h(h3::game::kHeroCount);
    for (size_t i = 0; i < h.size(); ++i) {
        const uint8_t* e = g + tc::kHeroes + i * 0x492;
        h[i] = {e[6], I32At(e + 0xC), e[0x10]};
    }
    return h;
}
}  // namespace

TEST(Diff_TerrainCost_Tables) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    for (size_t i = 0; i < h3::adv::kTerrainCost.size(); ++i)
        CHECK_EQ(I32At(At<const uint8_t>(tc::kCostTable) + 4 * i), h3::adv::kTerrainCost[i]);
    for (size_t i = 0; i < 4; ++i) {
        CHECK_EQ(I32At(At<const uint8_t>(tc::kRoadRows) + 4 * i), h3::adv::kRoadCostRow[i]);
        CHECK_EQ(I32At(At<const uint8_t>(tc::kSpellCost) + 4 * i), h3::adv::kSpellMoveCost[i]);
    }
    float f;
    std::memcpy(&f, At<const uint8_t>(tc::kDiagonal), 4);
    CHECK(f == h3::adv::kDiagonal);
}

// calcTerrainCost and getSpecialTerrain on random cells: terrain and road bytes in and out of range, flags, special
// grounds drawn in the cell (by their map template type), a hero in the cell with its "object under" fields, garrison
// cells (0x21) with subtypes 0..2, and every parameter (flags, the limit around base·√2, levels, roads, flying and
// water walking levels, the native terrain, sand as dirt).
TEST(Diff_TerrainCost_Synthetic) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    MapStand st(game);
    CHECK(st.Ready());
    // The exe windows a level past a table reads (HeroConstants::terrainCost, masteryMoveCost).
    h3::res::ExeImage exe;
    if (!exe.Open(ref::ExePath())) SKIP("no exe");
    static h3::game::HeroConstants k;
    CHECK(h3::game::LoadHeroConstants(exe, ref::ExeFor<h3::game::HeroExeData>(), k));
    {
        const h3::game::HeroExeData d = ref::ExeFor<h3::game::HeroExeData>();
        const auto* m = At<const int32_t>(d.masteryMoveCost - 512);
        for (int i = 0; i < 256; ++i)
            if (m[i] != k.masteryMoveCost[i])
                std::printf("  masteryMoveCost[%d]: image %d, exe file %d\n", i - 128, m[i], k.masteryMoveCost[i]);
    }
    uint8_t* g = NewGame();
    MapStand::Use(g);
    uint8_t* fm = g + o::kFullMap;
    std::mt19937 rng(1450);
    auto pick = [&](uint32_t n) { return uint32_t(rng() % n); };
    const int32_t kSpecial[] = {0x15, 0x2E, 0xDE, 0xDF, 0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0x21, 0x22, 5, 54};

    int bad = 0, runs = 0, compared = 0, skipped = 0, scaled = 0, specials = 0, heroCells = 0, nullHeroCells = 0;
    for (int round = 0; round < 40 && bad < 8; ++round) {
        // Templates and objects of this round (the image's lists in its heap).
        MapObjects s;
        const size_t nt = 1 + pick(30), no = 1 + pick(60);
        for (size_t i = 0; i < nt; ++i) {
            ObjectTemplate t;
            t.type = pick(2) ? kSpecial[pick(sizeof kSpecial / sizeof kSpecial[0])] : int32_t(pick(232));
            s.templates.push_back(t);
        }
        SetTemplates(fm, s.templates);
        uint8_t* objs = static_cast<uint8_t*>(ref::CallCdecl<void*>(o::kNew, unsigned(12 * no + 4)));
        std::memset(objs, 0, 12 * no + 4);
        for (size_t i = 0; i < no; ++i) {
            MapObject ob;
            ob.templateIndex = uint16_t(pick(uint32_t(nt)));
            s.objects.push_back(ob);
            std::memcpy(objs + 12 * i + 8, &ob.templateIndex, 2);
        }
        const uint32_t ob0 = uint32_t(uintptr_t(objs)), ob1 = uint32_t(uintptr_t(objs + 12 * no));
        std::memcpy(fm + 0x14, &ob0, 4);
        std::memcpy(fm + 0x18, &ob1, 4);
        std::memcpy(fm + 0x1C, &ob1, 4);
        // The heroes' "object under" fields.
        for (int i = 0; i < h3::game::kHeroCount; ++i) {
            uint8_t* e = g + tc::kHeroes + size_t(i) * 0x492;
            e[6] = uint8_t(pick(3) ? 1 : 0);
            const int32_t under = pick(2) ? 0x21 : int32_t(pick(232));
            std::memcpy(e + 0xC, &under, 4);
            e[0x10] = uint8_t(pick(3) ? 1 : 0);
        }
        const std::vector<h3::adv::HeroUnder> heroes = ImageHeroes(g);

        for (int iter = 0; iter < test::Cases(2500); ++iter) {
            MapCell c;
            c.terrain = uint8_t(pick(20) ? pick(10) : rng());
            c.road = uint8_t(pick(20) ? pick(4) : rng());
            c.flags = uint16_t(rng() & 0x1FFF);
            const uint32_t kind = pick(6);
            c.objectType = kind == 0 ? 0x21 : kind == 1 ? 0x22 : kind == 2 ? kSpecial[pick(16)] : int32_t(pick(232));
            c.objectSubtype = int16_t(pick(3));
            c.setup = kind == 1 ? (pick(20) ? pick(156) : (pick(2) ? 0xFFFFFFFFu : 156 + pick(10))) : rng();
            for (uint32_t k = pick(5); k > 0; --k)
                c.draws.push_back({uint16_t(pick(30) ? pick(uint32_t(no)) : no + pick(4)), uint8_t(pick(48)), uint8_t(pick(8))});
            const uint32_t flags = pick(3) ? pick(2) : rng();
            const int32_t level = pick(10) ? int32_t(pick(4)) : int32_t(pick(20)) - 4;
            const int32_t useRoads = int32_t(pick(2));
            // Flying / water walking: mostly -1..3, sometimes a hacked school level's mastery (up to 127).
            static constexpr int32_t kHacked[] = {4, 5, 7, 22, 100, 127};
            const int32_t fly = pick(3) ? -1 : pick(4) ? int32_t(pick(4)) : kHacked[pick(6)];
            const int32_t water = pick(3) ? -1 : pick(4) ? int32_t(pick(4)) : kHacked[pick(6)];
            const int32_t native = int32_t(pick(11)) - 1;
            const uint8_t sand = uint8_t(pick(2));
            // The limit around the base cost and base·√2 (equality cases included).
            int32_t limit;
            const uint32_t lm = pick(5);
            if (lm == 0) limit = 9999;
            else if (lm == 1) limit = int32_t(pick(300));
            else {
                const int32_t base = h3::adv::kTerrainCost[size_t(4 * (c.terrain % 13) + 0)];
                limit = (lm == 2 ? base : int32_t(double(base) * 1.41421354)) + int32_t(pick(3)) - 1;
            }
            ++runs;
            const std::optional<int32_t> ourSpecial = h3::adv::SpecialTerrain(c, s, heroes);
            const std::optional<int32_t> ours =
                h3::adv::CalcTerrainCost(c, flags, limit, level, useRoads, fly, water, native, sand, s, heroes, &k);
            if (!ours || !ourSpecial) {
                ++skipped;
                // A hero cell whose data is -1 (a hacked save): getHero(-1) is NULL and the image's next read
                // faults in each of the cell's queries; ours refuse them all.
                if (c.objectType == 0x22 && c.setup == 0xFFFFFFFFu && !ourSpecial) {
                    uint8_t cell[kCellSize + 4];
                    std::vector<uint8_t> draws;
                    ToImageCell(c, cell, draws);
                    void* e = cell;
                    static const std::vector<h3::game::HeroState> kNoHeroes(h3::game::kHeroCount);
                    DigContext dig;
                    dig.objects = &s;
                    dig.heroes = &kNoHeroes;
                    const bool digs = (c.flags & 0x40) && c.terrain != 8 && c.terrain != 9;
                    // (with SoD_SP the special terrain reads hero 0 for a -1 and does not fault)
                    const bool special = (c.flags & 0x1000) != 0 && !h3::mod::SodSpLoaded();
                    const uint32_t f1 = special ? throwcatch::CallGuarded([&] { ref::CallThis<int32_t>(tc::kSpecialTerrain, e); })
                                                : uint32_t(EXCEPTION_ACCESS_VIOLATION);
                    const uint32_t f2 = throwcatch::CallGuarded([&] { ref::CallThis<int32_t>(tc::kGetMapObject, e); });
                    const uint32_t f3 = throwcatch::CallGuarded([&] { ref::CallThis<uint8_t>(tc::kCellIsTrigger, e); });
                    const uint32_t f4 = digs ? throwcatch::CallGuarded([&] { ref::CallThis<uint8_t>(tc::kIsDiggable, e); })
                                             : uint32_t(EXCEPTION_ACCESS_VIOLATION);
                    const bool oursRefuse = !CellObjectType(c, s, &kNoHeroes) &&
                                            (!digs || IsDiggable(c, dig) == kNotReproduced);
                    ++nullHeroCells;
                    if (f1 != EXCEPTION_ACCESS_VIOLATION || f2 != EXCEPTION_ACCESS_VIOLATION ||
                        f3 != EXCEPTION_ACCESS_VIOLATION || f4 != EXCEPTION_ACCESS_VIOLATION || !oursRefuse) {
                        if (bad++ < 8)
                            test::Fail(__FILE__, __LINE__,
                                       "round " + std::to_string(round) + " iteration " + std::to_string(iter) +
                                           ": a hero cell with data -1: the image's faults " + std::to_string(f1) + " " +
                                           std::to_string(f2) + " " + std::to_string(f3) + " " + std::to_string(f4) +
                                           ", ours " + (oursRefuse ? "refused" : "ran"));
                    }
                }
                continue;
            }
            uint8_t cell[kCellSize + 4];
            std::vector<uint8_t> draws;
            ToImageCell(c, cell, draws);
            const int32_t theirSpecial = ref::CallThis<int32_t>(tc::kSpecialTerrain, static_cast<void*>(cell));
            const int32_t theirs = ref::CallFast<int32_t>(tc::kCalcTerrainCost, static_cast<void*>(cell), flags, limit, level,
                                                         useRoads, fly, water, native, uint32_t(sand));
            ++compared;
            specials += *ourSpecial != 0;
            heroCells += c.objectType == 0x22 && (c.flags & 0x1000);
            if (flags & 1) {  // the √2 factor applied (the same call without bit 0 differs)
                const std::optional<int32_t> plain =
                    h3::adv::CalcTerrainCost(c, flags & ~1u, limit, level, useRoads, fly, water, native, sand, s, heroes, &k);
                scaled += plain && *plain != *ours;
            }
            if (theirSpecial != *ourSpecial || theirs != *ours) {
                if (bad++ < 8)
                    test::Fail(__FILE__, __LINE__,
                               "round " + std::to_string(round) + " iteration " + std::to_string(iter) + ": special " +
                                   std::to_string(theirSpecial) + "/" + std::to_string(*ourSpecial) + ", cost " +
                                   std::to_string(theirs) + "/" + std::to_string(*ours));
            }
        }
    }
    MapStand::Use(st.gameObj.data());
    std::printf("  %d cells: %d compared (%d with a special ground, %d hero cells, %d multiplied by the diagonal factor), %d not reproduced "
                "(%d hero cells with data -1: the image faults)\n",
                runs, compared, specials, heroCells, scaled, skipped, nullHeroCells);
    CHECK(nullHeroCells > 0);
    CHECK_EQ(bad, 0);
}

// aiExamineMap after loadMap on the test maps: the four doubles bit for bit.
TEST(Diff_TerrainCost_AiExamineMap) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    LoadMapStand ls(st);
    CHECK(ls.Ready());
    int bad = 0, compared = 0, skipped = 0;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        std::string diff;
        if (ls.Load(gz.Data(), mi, uint32_t(mi * 31 + 5), &diff) != LoadMapStand::Result::Same) {
            if (!diff.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, maps[mi].filename().string() + ": " + diff);
            ++skipped;
            continue;
        }
        const int32_t* size = At<int32_t>(a::kMapSize);
        const std::optional<h3::adv::AiTerrainStats> ours =
            h3::adv::AiExamineMap(ls.ours.map.body, size[0], size[1], ls.ours.map.objects, ImageHeroes(ls.g));
        if (!ours) {
            ++skipped;
            continue;
        }
        double* stats = At<double>(tc::kStats);
        for (int k = 0; k < 4; ++k) stats[k] = -12345.0;
        ref::CallCdecl<void>(tc::kAiExamineMap);
        ++compared;
        const double mine[4] = {ours->rough[0], ours->rough[1], ours->rough[2], ours->water};
        if (std::memcmp(stats, mine, sizeof mine) != 0 && bad++ < 8) {
            char buf[256];
            std::snprintf(buf, sizeof buf, "%s: %.17g %.17g %.17g %.17g vs %.17g %.17g %.17g %.17g",
                          maps[mi].filename().string().c_str(), stats[0], stats[1], stats[2], stats[3], mine[0], mine[1],
                          mine[2], mine[3]);
            test::Fail(__FILE__, __LINE__, buf);
        }
    }
    std::printf("  %d maps compared, %d skipped (not loaded alike)\n", compared, skipped);
    CHECK_EQ(bad, 0);
}

// GF-IO-22: aiExamineMap's counters are type_point's signed 10-bit x and y (GOG 0x52ba31..0x52ba47), so a map size of
// 512 or more loops forever in the original (511 + 1 wraps to -512) and reads cells before the array: ours refuses
// there (not run on the image, which hangs). 511 is the last size it examines.
TEST(Diff_GfIo22_AiExamineMapSizeLimit) {
    for (const int32_t size : {1, 36, 511, 512, 600, 1024}) {
        h3::map::MapBody body;
        CHECK(h3::map::InitMapBody(body, size, 0));
        h3::map::MapObjects objects;
        const std::optional<h3::adv::AiTerrainStats> wide = h3::adv::AiExamineMap(body, size, 1, objects, {});
        const std::optional<h3::adv::AiTerrainStats> tall = h3::adv::AiExamineMap(body, 1, size, objects, {});
        CHECK_EQ(wide.has_value(), size < 512);
        CHECK_EQ(tall.has_value(), size < 512);
    }
}
