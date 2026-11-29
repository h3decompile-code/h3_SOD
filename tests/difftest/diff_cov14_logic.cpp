// Branch coverage round 14 (logic tier): direct cases for gaps of re/audit/branch_gaps.csv that the larger stands do
// not reach. Each test names the rows it is for.

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "difftest/h3m_stand.h"
#include "difftest/newmap_stand.h"
#include "h3/res/gzip.h"
#include "test.h"

using h3mtest::U32At;

namespace {
namespace c14 {
constexpr ref::Addr kNewfullMapCtor = {0x4fd6b0, 0};  // thiscall NewfullMap::NewfullMap() (GOG 0x4fd060)
constexpr ref::Addr kNewfullMapDtor = {0x4fd830, 0};  // thiscall NewfullMap::~NewfullMap() (GOG 0x4fd1e0)
constexpr size_t kNewfullMapSize = 0xf60;             // game +0x1fb70 .. the players at +0x20ad0
constexpr size_t kTypeIndex = 0xdc;                   // m_objectTypeIndex[232]: std::vector<CObjectType> each
}  // namespace c14

// The vector (VC6: allocator byte, first, last, end) at p: its element count for a size.
size_t VecCount(const uint8_t* p, size_t elem) {
    const uint32_t first = U32At(p + 4), last = U32At(p + 8);
    return first ? (last - first) / elem : 0;
}

}  // namespace

// NewfullMap::~NewfullMap GOG 0x4fd1e0 (10 rows, round 13's open item): the image's map destroyed while it holds a
// loaded game's cells, quests (+0xb0, deleted through their virtual destructors) and sprites (+0x20, disposed). The
// game itself destroys it only when the game object goes (game::~game at the program's end); no other stand destroys a
// loaded map. Here, after newMap of a sampled user map ran on both sides and compared equal, the image's m_worldMap is
// destroyed and constructed again in place (as at start-up), and then the next map's newMap must run on both sides and
// compare equal over the rebuilt object - the destructor left nothing the next load trips on (a freed quest or sprite
// used again, a list not emptied). Our model's map is plain C++ members (h3m_load.h: close and the sprites' release);
// what is compared is the image's object after the destructor and constructor against one freshly constructed, the
// vectors and the cell pointer (all NULL), and the next map's whole game.
TEST(Diff_Cov14_NewfullMapDestroy) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* fm = s.ls->fm;
    // A freshly constructed NewfullMap in an image buffer: what the rebuilt one must hold.
    std::vector<uint8_t> fresh(c14::kNewfullMapSize + 16, 0xcd);
    ref::CallThis<void>(c14::kNewfullMapCtor, static_cast<void*>(fresh.data()));
    h3::map::NewMapGame game;
    const size_t step = test::Full() ? 3 : 9;
    int bad = 0, destroyed = 0, reloaded = 0, quests = 0, sprites = 0;
    bool pending = false;  // the map was destroyed: the next one that runs is the reload check
    for (size_t mi = 0; mi < maps.size() && bad == 0; mi += pending ? 1 : step) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        const bool reload = pending;
        if (run.Run() != nmtest::MapRun::kRan) continue;
        const std::string d = run.Compare(true);
        if (reload) {
            pending = false;
            if (!d.empty()) {
                std::printf("  %s (newMap over the rebuilt map): %s\n", name.c_str(), d.c_str());
                ++bad;
                break;
            }
            ++reloaded;
            continue;
        }
        if (!d.empty()) continue;
        if (!U32At(fm + 0xd0)) continue;  // no cells: nothing for the destructor's arms
        quests += int(VecCount(fm + 0xb0, 4));
        sprites += int(VecCount(fm + 0x20, 4));
        // The object-type index by class (+0xdc, 232 vectors of 0x10) is built once at start-up from objects.txt
        // and kept for every map (the stand holds it too): it is taken out before the destructor (which would free
        // it) and put back after the constructor, as a game that only rebuilt its map would still have it.
        std::vector<uint8_t> typeIndex(fm + c14::kTypeIndex, fm + c14::kTypeIndex + 0xe8 * 0x10);
        std::memset(fm + c14::kTypeIndex, 0, typeIndex.size());
        ref::CallThis<void>(c14::kNewfullMapDtor, static_cast<void*>(fm));
        ref::CallThis<void>(c14::kNewfullMapCtor, static_cast<void*>(fm));
        std::memcpy(fm + c14::kTypeIndex, typeIndex.data(), typeIndex.size());
        ++destroyed;
        pending = true;
        // The rebuilt object: the cells and every vector NULL, as in a fresh one. Fields the constructor does not
        // write (the sizes, the header copies) keep the old map's values in both: only the constructor's words count.
        std::string w;
        if (U32At(fm + 0xd0) != 0) w += " cells";
        for (const uint32_t v : {0x00u, 0x10u, 0x20u, 0x30u, 0x40u, 0xb0u})
            if (U32At(fm + v + 4) != U32At(fresh.data() + v + 4) || U32At(fm + v + 8) != U32At(fresh.data() + v + 8))
                w += " vector+" + std::to_string(v);
        if (!w.empty()) {
            std::printf("  %s: after ~NewfullMap and NewfullMap():%s\n", name.c_str(), w.c_str());
            ++bad;
        }
    }
    std::printf("  maps destroyed %d (quests %d, sprites %d), newMap over the rebuilt map %d\n", destroyed, quests,
                sprites, reloaded);
    CHECK(destroyed > 0);
    CHECK(reloaded > 0);
    CHECK_EQ(bad, 0);
}
