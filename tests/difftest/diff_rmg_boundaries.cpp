// RMG zone boundary and terrain diff test (h3/rmg/zones.h BuildZoneBoundaries, PaintZoneTerrain; GOG only): after
// loadTemplates and initializeZones on a stand-in generator with a fresh map (TRmgMapItem::clear on every item), the
// image runs buildZoneBoundaries for every level and paintZoneTerrain; the port does the same. Compared: every zone
// (alignment, terrain, position, scaled size, distances, boundary polygon) including the added water zones, every
// template zone's connections, every map cell's zone, paint-terrain flag and terrain tile, and the RNG state. The
// original reads uninitialized memory (new'd template zones and zones, a stack test zone): the test zeroes what
// operator new returns and the stack below the call, the port's convention.
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "difftest/leak_trace.h"
#include "difftest/rng_trace.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"
#include "h3/rmg/terrain_painter.h"
#include "h3/rmg/zones.h"
#include "test.h"

using namespace h3::res;

namespace {
namespace g {  // GOG addresses
constexpr uint32_t kSrand = 0x617e4f, kRand = 0x617e5c;
constexpr uint32_t kLoadTemplates = 0x537ff0;         // thiscall(generator)
constexpr uint32_t kInitializeZones = 0x53bcb0;       // thiscall(generator, TRmgTemplate*)
constexpr uint32_t kBuildZoneBoundaries = 0x53e050;   // thiscall(generator, TRmgTemplate*, level)
constexpr uint32_t kOperatorNew = 0x616ed2;           // cdecl(size) -> _nh_malloc(size, 1)
constexpr uint32_t kNhMalloc = 0x61a417;
constexpr uint32_t kPaintZoneTerrain = 0x53e6a0;      // thiscall(generator)
constexpr uint32_t kItemClear = 0x530f10;             // thiscall(TRmgMapItem*)
constexpr uint32_t kRandomMapVtable = 0x6409cc;
constexpr uint32_t kRmgDirections = 0x69cdc0;         // TRmgPoint[8], a C++ global
constexpr uint32_t kTileDirections = 0x6a80a8;        // TPoint<int>[8], a C++ global
constexpr uint32_t kPatternRuleCtor = 0x5b3780, kTableRuleCtor = 0x5b3a20, kPatternTableCtor = 0x5b3940;
constexpr uint32_t kPatternTable = 0x6a4158, kRules = 0x642bd8;
constexpr uint32_t kRock = 0x6424a8, kLand = 0x642628, kDirt = 0x6428a0, kSand = 0x642a10, kWater = 0x642ad0;
}  // namespace g

// The C++ globals the generator's painting uses (the stand does not run their initializers).
void InitImageGlobals() {
    static bool done = false;
    if (done) return;
    done = true;
    uint32_t rules[10];
    std::memcpy(rules, reinterpret_cast<const void*>(uintptr_t(g::kRules)), sizeof rules);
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
    std::memcpy(reinterpret_cast<void*>(uintptr_t(g::kTileDirections)), h3::rmg::kTileDirections,
                sizeof h3::rmg::kTileDirections);
    std::memcpy(reinterpret_cast<void*>(uintptr_t(g::kRmgDirections)), h3::rmg::kRmgDirections,
                sizeof h3::rmg::kRmgDirections);
}

constexpr uint32_t kGenSize = 0x14e0;
constexpr uint32_t kMapVersion = 0x8, kMapVtable = 0xc, kMapItems = 0x14;
constexpr uint32_t kMapWidth = 0x18, kMapHeight = 0x1c, kMapLevels = 0x20;
constexpr uint32_t kPlayerIndexMap = 0xee0, kTownChoices = 0xf24, kHumans = 0xf48, kComputers = 0xf50;
constexpr uint32_t kWater = 0x10b8, kTemplates = 0x10d0, kZones = 0x10e0;
constexpr uint32_t kItemSize = 0x30;

template <class T>
T Get(uint32_t base, uint32_t off) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(uintptr_t(base + off)), sizeof v);
    return v;
}

void* __cdecl ZeroingNew(uint32_t size) {
    void* p = ref::CallCdecl<void*>(g::kNhMalloc, size, 1);
    if (p) std::memset(p, 0, size);
    return p;
}

// RMG-23a: the stack test slot's allowed towns hold the residue of the last heap call at that depth in the game (never
// all zero); the stack is zeroed here, so the slot gets the residue the port models (free's return address 0x0061960a
// in bytes 3..6) at the constructor call 0x53e149.
constexpr uint32_t kZoneCtor = 0x5329e0, kTestSlotCtorCall = 0x53e149;
void* __fastcall ResidueZoneCtorStack(void* self, void*, uint8_t* slot) {
    static const uint8_t kResidue[9] = {0, 0, 0, 0x0a, 0x96, 0x61, 0, 0, 0};
    std::memcpy(slot + 0x41, kResidue, sizeof kResidue);
    return ref::CallThis<void*>(kZoneCtor, self, slot);
}

__declspec(noinline) void ZeroStack() {
    volatile uint8_t buffer[0x10000];
    for (auto& b : buffer) b = 0;
}

std::string ImageZoneText(uint32_t z) {
    std::string s = std::to_string(Get<int32_t>(z, 4)) + " t" + std::to_string(Get<int32_t>(z, 0xc)) + " (" +
                    std::to_string(Get<int32_t>(z, 0x10)) + "," + std::to_string(Get<int32_t>(z, 0x14)) + "," +
                    std::to_string(Get<int32_t>(z, 0x18)) + ") s" + std::to_string(Get<int32_t>(z, 0x1c)) + " d[";
    for (uint32_t p = Get<uint32_t>(z, 0x3e8); p < Get<uint32_t>(z, 0x3ec); p += 2)
        s += std::to_string(Get<int16_t>(p, 0)) + ",";
    s += "] b[";
    for (uint32_t p = Get<uint32_t>(z, 0x3f8); p < Get<uint32_t>(z, 0x3fc); p += 8)
        s += std::to_string(Get<int32_t>(p, 0)) + ":" + std::to_string(Get<int32_t>(p, 4)) + ",";
    return s + "]";
}

std::string OurZoneText(const h3::rmg::Zone& z) {
    std::string s = std::to_string(z.alignment) + " t" + std::to_string(z.terrain) + " (" +
                    std::to_string(z.levelPosition.x) + "," + std::to_string(z.levelPosition.y) + "," +
                    std::to_string(z.levelPosition.z) + ") s" + std::to_string(z.scaledSize) + " d[";
    for (int16_t d : z.zoneDistances) s += std::to_string(d) + ",";
    s += "] b[";
    for (const auto& p : z.boundary) s += std::to_string(p.x) + ":" + std::to_string(p.y) + ",";
    return s + "]";
}

std::string ConnectionText(int32_t dest, int32_t value, int u, int p, int c) {
    return std::to_string(dest) + "/" + std::to_string(value) + "/" + std::to_string(u) + std::to_string(p) +
           std::to_string(c) + " ";
}

}  // namespace

TEST(Diff_RmgZoneTerrain) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(0).IsOpen()) SKIP("no game data");
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    ref::SetRefMode(3);
    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &set;
    ctx.mode = 3;
    TextTableResource* sheet = LoadTextTable(ctx, "rmg.txt");
    if (!sheet) SKIP("no rmg.txt");
    InitImageGlobals();

    uint8_t* newEntry = reinterpret_cast<uint8_t*>(uintptr_t(g::kOperatorNew));
    uint8_t savedNew[5];
    std::memcpy(savedNew, newEntry, 5);
    {
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&ZeroingNew) - (g::kOperatorNew + 5));
        newEntry[0] = 0xE9;
        std::memcpy(newEntry + 1, &rel, 4);
    }
    uint8_t* slotCall = reinterpret_cast<uint8_t*>(uintptr_t(kTestSlotCtorCall));
    uint8_t savedSlotCall[5];
    std::memcpy(savedSlotCall, slotCall, 5);
    {
        const int32_t rel =
            int32_t(reinterpret_cast<uintptr_t>(&ResidueZoneCtorStack) - (kTestSlotCtorCall + 5));
        std::memcpy(slotCall + 1, &rel, 4);
    }
    std::mt19937 rng(5150);
    int bad = 0, layouts = 0, faults = 0, stray = 0;
    size_t cellsCompared = 0;
    const int requests = test::Cases(200);
    for (int n = 0; n < requests && bad < 5; ++n) {
        const int sizes[] = {36, 72, 108, 144};
        const int size = sizes[rng() % 4];
        const int levels = 1 + int(rng() % 2);
        const int water = int(rng() % 3);
        const int version = int(rng() % 3);
        const int humans = 1 + int(rng() % 4);
        const int computers = int(rng() % (9 - humans));
        std::vector<uint8_t> gen(kGenSize);
        const uint32_t g0 = uint32_t(uintptr_t(gen.data()));
        // The generator's templates and zones deleted when the case ends (~type_random_map_generator GOG 0x537df0).
        const leaktrace::OnExit genDtor{0x537df0, gen.data()};
        auto put = [&](uint32_t off, int32_t v) { std::memcpy(gen.data() + off, &v, 4); };
        put(kMapVersion, version), put(kMapWidth, size), put(kMapHeight, size), put(kMapLevels, levels);
        put(kHumans, humans), put(kComputers, computers), put(kWater, water);
        for (int i = 0; i < 9; ++i) put(kPlayerIndexMap + 4 * i, -1);
        for (int i = 0; i < 8; ++i) put(kTownChoices + 4 * i, -1);
        ref::CallThis<void>(g::kLoadTemplates, g0);
        h3::rmg::TemplateRequest r;
        r.width = r.height = size, r.levels = levels, r.waterContent = water;
        r.humanPlayers = humans, r.computerPlayers = computers, r.mapVersion = version;
        auto templates = h3::rmg::LoadTemplates(sheet->table, r);
        const uint32_t tFirst = Get<uint32_t>(g0, kTemplates + 4);
        const size_t count = (Get<uint32_t>(g0, kTemplates + 8) - tFirst) / 4;
        if (count != templates.size() || count == 0) continue;
        const size_t ti = rng() % count;
        const uint32_t imageTemplate = Get<uint32_t>(tFirst, uint32_t(4 * ti));
        // A fresh map: every item zeroed with no zone (m_zone = -1 at +0x22), with slack around it.
        const size_t items = size_t(size) * size * levels;
        std::vector<uint8_t> map(items * kItemSize + 2 * 0x10000);
        uint8_t* itemBase = map.data() + 0x10000;
        for (size_t i = 0; i < items; ++i) ref::CallThis<void>(g::kItemClear, itemBase + i * kItemSize);
        put(kMapItems, int32_t(uintptr_t(itemBase)));
        put(kMapVtable, int32_t(g::kRandomMapVtable));  // the generator's m_map is a type_random_map
        h3::rmg::ZoneLayout ours;
        ours.Allocate(size, size, levels);
        ours.waterContent = water, ours.mapVersion = version;
        const uint32_t seed = rng();
        ref::CallCdecl<void>(g::kSrand, seed);
        h3::Random mine;
        mine.Seed(seed);
        uint32_t theirFault =
            throwcatch::CallGuarded([&] { ref::CallThis<void>(g::kInitializeZones, g0, imageTemplate); });
        uint32_t ourFault = throwcatch::CallGuarded([&] { h3::rmg::InitializeZones(ours, *templates[ti], mine); });
        for (int level = 0; level < levels && !theirFault && !ourFault; ++level) {
            ZeroStack();
            theirFault = throwcatch::CallGuarded(
                [&] { ref::CallThis<void>(g::kBuildZoneBoundaries, g0, imageTemplate, level); });
            ourFault =
                throwcatch::CallGuarded([&] { h3::rmg::BuildZoneBoundaries(ours, *templates[ti], level, mine); });
        }
        if (!theirFault && !ourFault) {
            ZeroStack();
            theirFault = throwcatch::CallGuarded([&] { ref::CallThis<void>(g::kPaintZoneTerrain, g0); });
            ourFault = throwcatch::CallGuarded([&] { h3::rmg::PaintZoneTerrain(ours, mine); });
        }
        ++layouts;
        if (theirFault || ourFault) {
            ++faults;
            if (theirFault != ourFault && bad++ < 5)
                test::Fail(__FILE__, __LINE__, templates[ti]->name + ": fault " + std::to_string(theirFault) +
                                                   " vs " + std::to_string(ourFault));
            continue;
        }
        if (ours.strayWrites) {
            ++stray;
            continue;
        }
        std::string d;
        const uint32_t zFirst = Get<uint32_t>(g0, kZones + 4), zLast = Get<uint32_t>(g0, kZones + 8);
        if ((zLast - zFirst) / 4 != ours.zones.size())
            d = "zone count " + std::to_string((zLast - zFirst) / 4) + " vs " + std::to_string(ours.zones.size());
        for (size_t i = 0; d.empty() && i < ours.zones.size(); ++i) {
            const std::string a = ImageZoneText(Get<uint32_t>(zFirst, uint32_t(4 * i))), b = OurZoneText(*ours.zones[i]);
            if (a != b) d = "zone " + std::to_string(i) + ": " + a + "\n    vs " + b;
        }
        const uint32_t tz = Get<uint32_t>(imageTemplate, 0x14), tzEnd = Get<uint32_t>(imageTemplate, 0x18);
        if (d.empty() && (tzEnd - tz) / 4 != templates[ti]->zones.size()) d = "template zone count";
        for (size_t i = 0; d.empty() && i < templates[ti]->zones.size(); ++i) {
            const uint32_t z = Get<uint32_t>(tz, uint32_t(4 * i));
            std::string a, b;
            for (uint32_t c = Get<uint32_t>(z, 0xc8); c < Get<uint32_t>(z, 0xcc); c += 0x1c)
                a += ConnectionText(Get<int32_t>(Get<uint32_t>(c, 0), 0), Get<int32_t>(c, 4), Get<uint8_t>(c, 8),
                                    Get<uint8_t>(c, 9), Get<uint8_t>(c, 10));
            for (const auto& c : templates[ti]->zones[i]->connections)
                b += ConnectionText(c.destination->zoneIndex, c.value, c.unguarded, c.placeBorderObjects, c.connected);
            if (a != b) d = "connections of zone " + std::to_string(i) + ": " + a + "vs " + b;
        }
        for (size_t i = 0; d.empty() && i < items; ++i) {
            const int8_t zone = int8_t(itemBase[i * kItemSize + 0x22]);
            uint32_t tile;
            std::memcpy(&tile, itemBase + i * kItemSize + 0x28, 4);
            uint32_t ground;
            std::memcpy(&ground, itemBase + i * kItemSize + 0x24, 4);
            const bool paint = (tile >> 28) & 1;
            const int land = int32_t(ground << 26) >> 26, frame = int32_t(ground << 18) >> 24;
            const bool fx = (tile >> 15) & 1, fy = (tile >> 16) & 1;
            const h3::rmg::MapCell& o = ours.cells[i];
            if (zone != o.zone || paint != o.paintZoneTerrain || land != o.terrain || frame != o.frame ||
                fx != o.flipX || fy != o.flipY)
                d = "cell " + std::to_string(i % size) + "," + std::to_string(i / size % size) + "," +
                    std::to_string(i / size / size) + ": " + std::to_string(zone) + "/" + std::to_string(paint) +
                    "/" + std::to_string(land) + "/" + std::to_string(frame) + std::to_string(fx) +
                    std::to_string(fy) + " vs " + std::to_string(o.zone) + "/" + std::to_string(o.paintZoneTerrain) +
                    "/" + std::to_string(o.terrain) + "/" + std::to_string(o.frame) + std::to_string(o.flipX) +
                    std::to_string(o.flipY);
        }
        if (d.empty() && !rngtrace::SameRng(g::kRand, mine)) d = "RNG state";
        cellsCompared += items;
        if (!d.empty() && bad++ < 5)
            test::Fail(__FILE__, __LINE__, templates[ti]->name + " " + std::to_string(size) + "x" +
                                               std::to_string(levels) + " water " + std::to_string(water) + ": " + d);
    }
    std::memcpy(newEntry, savedNew, 5);
    std::memcpy(slotCall, savedSlotCall, 5);
    std::printf("  %d layouts (%d faulted alike, %d with writes off the map), %zu cells\n", layouts, faults, stray,
                cellsCompared);
    CHECK_EQ(bad, 0);
}
