// RMG zone layout diff test (h3/rmg/zones.h, GOG only): on a stand-in generator object the image loads the templates
// (loadTemplates) and lays out each accepted template's zones (initializeZones) with random player seats and town
// choices; the port does the same from the same rmg.txt and seed. Compared: every zone's alignment, creature town
// type, terrain, position, scaled size and bounds, and the RNG state; a division fault (no candidate position) must
// happen on both sides.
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
#include "h3/rmg/zones.h"
#include "test.h"

using namespace h3::res;

namespace {
namespace g {  // GOG addresses
constexpr uint32_t kSrand = 0x617e4f, kRand = 0x617e5c;
constexpr uint32_t kLoadTemplates = 0x537ff0;   // thiscall(generator)
constexpr uint32_t kInitializeZones = 0x53bcb0; // thiscall(generator, TRmgTemplate*)
}  // namespace g

constexpr uint32_t kGenSize = 0x14e0;
constexpr uint32_t kMapVersion = 0x8, kMapWidth = 0x18, kMapHeight = 0x1c, kMapLevels = 0x20;
constexpr uint32_t kPlayerIndexMap = 0xee0, kTownChoices = 0xf24, kHumans = 0xf48, kComputers = 0xf50;
constexpr uint32_t kWater = 0x10b8, kTemplates = 0x10d0, kZones = 0x10e0;

template <class T>
T Get(uint32_t base, uint32_t off) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(uintptr_t(base + off)), sizeof v);
    return v;
}

std::string Describe(int alignment, int creature, int terrain, int x, int y, int z, int scaled, const int* b) {
    return std::to_string(alignment) + " " + std::to_string(creature) + " " + std::to_string(terrain) + " (" +
           std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z) + ") " + std::to_string(scaled) + " [" +
           std::to_string(b[0]) + "," + std::to_string(b[1]) + "," + std::to_string(b[2]) + "," + std::to_string(b[3]) +
           "]";
}

}  // namespace

TEST(Diff_RmgZones) {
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
    CHECK(sheet != nullptr);
    if (!sheet) return;

    std::mt19937 rng(9119);
    int bad = 0, layouts = 0, faults = 0;
    size_t zonesCompared = 0;
    const int requests = test::Cases(240);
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
        h3::rmg::ZoneLayout ours;
        ours.width = ours.height = size, ours.levels = levels, ours.waterContent = water, ours.mapVersion = version;
        for (int i = 0; i < 9; ++i) {
            const int32_t v = rng() % 3 ? int32_t(rng() % 8) : -1;
            ours.playerIndexMap[i] = v;
            put(kPlayerIndexMap + 4 * i, v);
        }
        for (int i = 0; i < 8; ++i) {
            const int32_t v = rng() % 3 ? int32_t(rng() % 9) : -1;
            ours.townChoices[i] = v;
            put(kTownChoices + 4 * i, v);
        }
        ref::CallThis<void>(g::kLoadTemplates, g0);
        h3::rmg::TemplateRequest r;
        r.width = r.height = size, r.levels = levels, r.waterContent = water;
        r.humanPlayers = humans, r.computerPlayers = computers, r.mapVersion = version;
        const auto templates = h3::rmg::LoadTemplates(sheet->table, r);
        const uint32_t tFirst = Get<uint32_t>(g0, kTemplates + 4);
        if ((Get<uint32_t>(g0, kTemplates + 8) - tFirst) / 4 != templates.size()) {
            if (bad++ < 5) test::Fail(__FILE__, __LINE__, "template count");
            continue;
        }
        for (size_t ti = 0; ti < templates.size() && bad < 5; ++ti) {
            const uint32_t imageTemplate = Get<uint32_t>(tFirst, uint32_t(4 * ti));
            const uint32_t seed = rng();
            ref::CallCdecl<void>(g::kSrand, seed);
            h3::Random mine;
            mine.Seed(seed);
            const uint32_t theirFault =
                throwcatch::CallGuarded([&] { ref::CallThis<void>(g::kInitializeZones, g0, imageTemplate); });
            const uint32_t ourFault = throwcatch::CallGuarded([&] { h3::rmg::InitializeZones(ours, *templates[ti], mine); });
            ++layouts;
            if (theirFault || ourFault) {
                ++faults;
                if (theirFault != ourFault && bad++ < 5)
                    test::Fail(__FILE__, __LINE__, templates[ti]->name + ": fault " + std::to_string(theirFault) +
                                                       " vs " + std::to_string(ourFault));
                // The image's zone vector may be half filled: start the next layout from an empty one.
                put(kZones + 4, 0), put(kZones + 8, 0), put(kZones + 12, 0);
                ours.zones.clear();
                continue;
            }
            std::string d;
            const uint32_t zFirst = Get<uint32_t>(g0, kZones + 4), zLast = Get<uint32_t>(g0, kZones + 8);
            if ((zLast - zFirst) / 4 != ours.zones.size()) d = "zone count";
            for (size_t i = 0; d.empty() && i < ours.zones.size(); ++i) {
                const uint32_t z = Get<uint32_t>(zFirst, uint32_t(4 * i));
                int b[4];
                for (int k = 0; k < 4; ++k) b[k] = Get<int32_t>(z, 0x20 + 4 * k);
                const std::string a = Describe(Get<int32_t>(z, 4), Get<int32_t>(z, 8), Get<int32_t>(z, 0xc),
                                               Get<int32_t>(z, 0x10), Get<int32_t>(z, 0x14), Get<int32_t>(z, 0x18),
                                               Get<int32_t>(z, 0x1c), b);
                const h3::rmg::Zone& o = *ours.zones[i];
                const int ob[4] = {o.bounds.minimumX, o.bounds.minimumY, o.bounds.maximumX, o.bounds.maximumY};
                const std::string e = Describe(o.alignment, o.creatureTownType, o.terrain, o.levelPosition.x,
                                               o.levelPosition.y, o.levelPosition.z, o.scaledSize, ob);
                if (a != e) d = "zone " + std::to_string(i) + ": " + a + " vs " + e;
            }
            if (d.empty() && !rngtrace::SameRng(g::kRand, mine)) d = "RNG state";
            zonesCompared += ours.zones.size();
            if (!d.empty() && bad++ < 5)
                test::Fail(__FILE__, __LINE__, templates[ti]->name + " " + std::to_string(size) + "x" +
                                                   std::to_string(levels) + " water " + std::to_string(water) + ": " + d);
        }
    }
    std::printf("  %d layouts (%d faulted alike), %zu zones\n", layouts, faults, zonesCompared);
    CHECK_EQ(bad, 0);
}
