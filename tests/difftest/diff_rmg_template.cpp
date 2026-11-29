// RMG template diff test (h3/rmg/rmg_template.h): the image's type_random_map_generator::loadTemplates runs on a
// stand-in generator object (only the fields it reads: map size, water, player counts, version, the template vector)
// for every map size/levels/water/player-count/version combination; its templates are read back from the image's
// VC6 containers and compared field by field with LoadTemplates on the same rmg.txt.
#include <cstring>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"
#include "h3/rmg/rmg_template.h"
#include "test.h"
#include "difftest/leak_trace.h"

using namespace h3::res;

namespace {
namespace a {
constexpr ref::Addr kLoadTemplates = {0x5384e0, 0};  // thiscall(generator)
}  // namespace a

// Generator fields loadTemplates touches.
constexpr uint32_t kGenSize = 0x14e0;
constexpr uint32_t kMapVersion = 0x8, kMapWidth = 0xc + 0xc, kMapHeight = 0xc + 0x10, kMapLevels = 0xc + 0x14;
constexpr uint32_t kHumans = 0xf48, kComputers = 0xf50, kWater = 0x10b8, kTemplates = 0x10d0;

template <class T>
T Get(const void* base, uint32_t off) {
    T v;
    std::memcpy(&v, static_cast<const uint8_t*>(base) + off, sizeof v);
    return v;
}
const uint8_t* Ptr(uint32_t v) { return reinterpret_cast<const uint8_t*>(uintptr_t(v)); }

// One line per template, zone and connection, the same text for both sides.
void DescribeZone(std::vector<std::string>& out, const h3::rmg::TemplateZone& z, int dest(const void*)) {
    (void)dest;
    std::string s = "zone";
    auto add = [&](int64_t v) { s += " " + std::to_string(v); };
    add(z.zoneIndex), add(z.kind), add(z.size), add(z.minimumHumanPlayers), add(z.maximumHumanPlayers);
    add(z.minimumPlayers), add(z.maximumPlayers), add(z.playerIndex);
    for (int v : z.townPlacement) add(v);
    add(z.neutralTownsMatchZone);
    for (int v : z.allowedTowns) add(v);
    for (int v : z.mineCounts) add(v);
    for (int v : z.mineDensities) add(v);
    add(z.useNativeTerrain);
    for (int v : z.allowedTerrain) add(v);
    add(z.monsterStrength), add(z.guardsMatchZone);
    for (int v : z.allowedMonsters) add(v);
    for (const auto& t : z.treasure) add(t.minimum), add(t.maximum), add(t.density);
    out.push_back(s);
}

std::vector<std::string> Ours(const std::vector<std::unique_ptr<h3::rmg::Template>>& ts) {
    std::vector<std::string> out;
    for (const auto& t : ts) {
        out.push_back("template " + t->name + " " + std::to_string(t->minimumSize) + " " + std::to_string(t->maximumSize));
        for (const auto& z : t->zones) {
            DescribeZone(out, *z, nullptr);
            for (const auto& c : z->connections)
                out.push_back("conn " + std::to_string(c.destination->zoneIndex) + " " + std::to_string(c.value) + " " +
                              std::to_string(c.unguarded) + " " + std::to_string(c.placeBorderObjects) + " " +
                              std::to_string(c.connected) + " " + std::to_string(c.minimumHumanPlayers) + " " +
                              std::to_string(c.maximumHumanPlayers) + " " + std::to_string(c.minimumPlayers) + " " +
                              std::to_string(c.maximumPlayers));
        }
    }
    return out;
}

std::vector<std::string> Theirs(const uint8_t* gen) {
    std::vector<std::string> out;
    const uint32_t first = Get<uint32_t>(gen, kTemplates + 4), last = Get<uint32_t>(gen, kTemplates + 8);
    for (uint32_t p = first; p < last; p += 4) {
        const uint8_t* t = Ptr(Get<uint32_t>(Ptr(p), 0));
        const uint32_t namePtr = Get<uint32_t>(t, 4), nameLen = Get<uint32_t>(t, 8);
        const std::string name = namePtr ? std::string(reinterpret_cast<const char*>(Ptr(namePtr)), nameLen) : "";
        out.push_back("template " + name + " " + std::to_string(Get<int32_t>(t, 0x30)) + " " +
                      std::to_string(Get<int32_t>(t, 0x34)));
        const uint32_t zf = Get<uint32_t>(t, 0x14), zl = Get<uint32_t>(t, 0x18);
        for (uint32_t zp = zf; zp < zl; zp += 4) {
            const uint8_t* z = Ptr(Get<uint32_t>(Ptr(zp), 0));
            h3::rmg::TemplateZone m;
            m.zoneIndex = Get<int32_t>(z, 0), m.kind = Get<int32_t>(z, 4), m.size = Get<int32_t>(z, 8);
            m.minimumHumanPlayers = Get<int32_t>(z, 0xc), m.maximumHumanPlayers = Get<int32_t>(z, 0x10);
            m.minimumPlayers = Get<int32_t>(z, 0x14), m.maximumPlayers = Get<int32_t>(z, 0x18);
            m.playerIndex = Get<int32_t>(z, 0x1c);
            for (int i = 0; i < 8; ++i) m.townPlacement[i] = Get<int32_t>(z, 0x20 + 4 * i);
            m.neutralTownsMatchZone = z[0x40];
            for (int i = 0; i < 9; ++i) m.allowedTowns[i] = z[0x41 + i];
            for (int i = 0; i < 7; ++i) m.mineCounts[i] = Get<int32_t>(z, 0x4c + 4 * i);
            for (int i = 0; i < 7; ++i) m.mineDensities[i] = Get<int32_t>(z, 0x68 + 4 * i);
            m.useNativeTerrain = z[0x84];
            for (int i = 0; i < 8; ++i) m.allowedTerrain[i] = z[0x85 + i];
            m.monsterStrength = Get<int32_t>(z, 0x90);
            m.guardsMatchZone = z[0x94];
            for (int i = 0; i < 10; ++i) m.allowedMonsters[i] = z[0x95 + i];
            for (int i = 0; i < 3; ++i) {
                m.treasure[i].minimum = Get<int32_t>(z, 0xa0 + 12 * i);
                m.treasure[i].maximum = Get<int32_t>(z, 0xa4 + 12 * i);
                m.treasure[i].density = Get<int32_t>(z, 0xa8 + 12 * i);
            }
            DescribeZone(out, m, nullptr);
            const uint32_t cf = Get<uint32_t>(z, 0xc8), cl = Get<uint32_t>(z, 0xcc);
            for (uint32_t cp = cf; cp < cl; cp += 0x1c) {
                const uint8_t* c = Ptr(cp);
                const uint8_t* dest = Ptr(Get<uint32_t>(c, 0));
                out.push_back("conn " + std::to_string(Get<int32_t>(dest, 0)) + " " + std::to_string(Get<int32_t>(c, 4)) +
                              " " + std::to_string(c[8]) + " " + std::to_string(c[9]) + " " + std::to_string(c[10]) + " " +
                              std::to_string(Get<int32_t>(c, 0xc)) + " " + std::to_string(Get<int32_t>(c, 0x10)) + " " +
                              std::to_string(Get<int32_t>(c, 0x14)) + " " + std::to_string(Get<int32_t>(c, 0x18)));
            }
        }
    }
    return out;
}

}  // namespace

TEST(Diff_RmgTemplates) {
    if (ref::CurrentBuild() == ref::Build::Rus) SKIP("no RUS addresses");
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

    int bad = 0, runs = 0;
    size_t templates = 0;
    std::vector<uint8_t> gen(kGenSize);
    for (int size : {36, 72, 108, 144})
        for (int levels = 1; levels <= 2; ++levels)
            for (int water = 0; water <= 3; ++water)
                for (int version = 0; version <= 2; ++version)
                    for (int humans = 1; humans <= 8; ++humans)
                        for (int computers = 0; humans + computers <= 8; ++computers) {
                            if (!test::Full() && (humans + computers + water + version) % 4) continue;
                            std::fill(gen.begin(), gen.end(), uint8_t(0));
                            uint8_t* g = gen.data();
                            auto put = [&](uint32_t off, int32_t v) { std::memcpy(g + off, &v, 4); };
                            put(kMapVersion, version), put(kMapWidth, size), put(kMapHeight, size);
                            put(kMapLevels, levels), put(kHumans, humans), put(kComputers, computers), put(kWater, water);
                            ref::CallThis<void>(a::kLoadTemplates, g);
                            h3::rmg::TemplateRequest r;
                            r.width = r.height = size, r.levels = levels, r.waterContent = water;
                            r.humanPlayers = humans, r.computerPlayers = computers, r.mapVersion = version;
                            const auto ours = h3::rmg::LoadTemplates(sheet->table, r);
                            const std::vector<std::string> a = Theirs(g), b = Ours(ours);
                            ++runs;
                            templates += ours.size();
                            if (a != b && bad++ < 5) {
                                std::string what = "size " + std::to_string(size) + "x" + std::to_string(levels) +
                                                   " water " + std::to_string(water) + " v" + std::to_string(version) +
                                                   " players " + std::to_string(humans) + "+" + std::to_string(computers);
                                for (size_t i = 0; i < a.size() || i < b.size(); ++i)
                                    if (i >= a.size() || i >= b.size() || a[i] != b[i]) {
                                        what += "\n    " + (i < a.size() ? a[i] : "-") + "\n    " + (i < b.size() ? b[i] : "-");
                                        break;
                                    }
                                test::Fail(__FILE__, __LINE__, what);
                            }
                            // The image's templates deleted (~type_random_map_generator GOG 0x537df0).
                            leaktrace::DestroyImageObject(0x537df0, g);
                        }
    std::printf("  %d requests, %zu templates accepted in all\n", runs, templates);
    CHECK_EQ(bad, 0);
}
