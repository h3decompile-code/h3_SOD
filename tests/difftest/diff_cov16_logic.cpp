// Coverage round 16, logic tier (re/notes/cov16-logic.md).
// Diff_CrashProbe_Cov16: the `crash` rows the cov15-logic round added (re/audit/branch_gaps.csv) proven like
// diff_crash_probes.cpp's: the broken state is built in the image's game after newMap (newmap_stand.h), the image
// function is called under throwcatch::CallGuarded and the fault (or the image's C++ throw, caught by
// throwcatch::ThrowCatcher) is required; the coverage run records the crash block itself. Every probe puts back what it
// changed.
// GOG only: the addresses are the GOG exe's (the crash rows are GOG blocks).
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "difftest/ai_turn_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/throw_catch.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using h3mtest::At;

namespace {

namespace c16 {
constexpr uint32_t kEnterTown = 0x56a850;      // thiscall searchArray::enterTown(hero*, startTown, pathCell&, limit, type)
constexpr uint32_t kObscureCell = 0x4d75d0;    // thiscall type_obscuring_object::obscureCell(newType, id)
constexpr uint32_t kRestoreCell = 0x4d76e0;    // thiscall type_obscuring_object::restoreCell()
constexpr uint32_t kGeneratorId = 0x4bb900;    // thiscall game::getGeneratorId(x, y, z) -> int
constexpr uint32_t kConnectedOutline = 0x531170;  // thiscall type_random_map::hasConnectedOutline(outline&, pos, allow,
                                                  // zone*, clearance)
constexpr uint32_t kAngelicValue = 0x433130;   // thiscall type_angelic_alliance_artifact::getValue(owner, eq, exact)
constexpr uint32_t kTownVisitBonuses = 0x52b1e0;  // fastcall valueOfTownVisitBonuses(hero*, town*)
constexpr uint32_t kReadHeroId = 0x4ba1c0;     // fastcall readHeroId(TAbstractFile*, version)
constexpr uint32_t kCurrentPlayer = 0x69ccb0;  // playerData* g_currentPlayer
constexpr uint32_t kCells = 0x1fc40;           // game: NewmapCell* (0x26 each)
constexpr uint32_t kHeroes = 0x21620, kHeroSize = 0x492;
}  // namespace c16

constexpr uint32_t kAccessViolation = 0xC0000005u, kDivideByZero = 0xC0000094u;

uint8_t* ImageHero(uint8_t* g, int id) { return g + c16::kHeroes + size_t(id) * c16::kHeroSize; }

// A TAbstractFile whose read (vtable +4, thiscall(buf, n)) gives one chosen byte: readHeroId's file.
uint8_t g_fileByte = 0;
int __fastcall FakeRead(void* /*self*/, void* /*edx*/, uint8_t* buf, int n) {
    if (n > 0) buf[0] = g_fileByte;
    return n;
}
uint32_t g_fakeVtable[4] = {};
uint32_t g_fakeFile[2] = {};

}  // namespace

TEST(Diff_CrashProbe_Cov16) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(test::OriginalDir());
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the session");
        return;
    }
    uint8_t* g = s.ls->g;
    uint32_t* currentPlayer = At<uint32_t>(c16::kCurrentPlayer);
    const uint32_t savedCurrent = *currentPlayer;
    NewMapGame game;
    int ran = 0;
    for (size_t mi = 0; mi < maps.size() && ran == 0; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(false).empty()) continue;
        int p = -1;
        for (int q = 0; q < 8 && p < 0; ++q)
            if (game.playerTowns[size_t(q)].count > 0 && game.players[size_t(q)].heroCount > 0 &&
                game.players[size_t(q)].heroes[0] >= 0)
                p = q;
        if (p < 0) continue;
        ++ran;
        std::printf("  map %s, player %d\n", name.c_str(), p);
        const int hero = game.players[size_t(p)].heroes[0];
        const int town = game.playerTowns[size_t(p)].towns[0];
        uint8_t* pe = nmtest::PlayerAt(g, p);
        uint8_t* cell0 = reinterpret_cast<uint8_t*>(uintptr_t(h3mtest::U32At(g + c16::kCells)));
        const std::vector<uint8_t> players0(nmtest::PlayerAt(g, 0), nmtest::PlayerAt(g, 0) + 8 * 0x168);
        const std::vector<uint8_t> hero0(ImageHero(g, hero), ImageHero(g, hero) + c16::kHeroSize);
        uint8_t* townRec = aiturn::ImageTown(g, size_t(town));
        const std::vector<uint8_t> town0(townRec, townRec + 0x168);
        const std::vector<uint8_t> cellSaved(cell0, cell0 + 0x26);
        const auto restore = [&] {
            std::memcpy(nmtest::PlayerAt(g, 0), players0.data(), players0.size());
            std::memcpy(ImageHero(g, hero), hero0.data(), hero0.size());
            std::memcpy(townRec, town0.data(), town0.size());
            std::memcpy(cell0, cellSaved.data(), cellSaved.size());
            *currentPlayer = savedCurrent;
        };
        // One image call: the fault code it must end with (0: a C++ throw of the image is required instead).
        auto image = [&](const char* what, uint32_t want, const std::function<void()>& f) {
            uint32_t code;
            bool threw = false;
            {
                throwcatch::ThrowCatcher catcher;
                throwcatch::g_throwFrom = 0;
                code = throwcatch::CallGuarded([&] { f(); });
                threw = code == 0 && throwcatch::g_throwFrom != 0;
            }
            restore();
            std::printf("  %-40s exception %08x at %08x%s\n", what, code, throwcatch::g_faultAt,
                        threw ? " (C++ throw)" : "");
            if (want == 0 ? !threw : code != want) test::Fail(__FILE__, __LINE__, std::string(what) + ": not the fault");
        };

        // searchArray::enterTown(hero, -1, ...) (0x56a86a): getTown(-1) NULL, the owner read at NULL+1.
        {
            std::vector<uint8_t> search(0x400, 0);
            uint8_t pathCell[0x40] = {};
            image("searchArray::enterTown(-1)", kAccessViolation, [&] {
                ref::CallThis<void>(c16::kEnterTown, static_cast<void*>(search.data()),
                                    static_cast<void*>(ImageHero(g, hero)), -1, static_cast<void*>(pathCell), 100, 0);
            });
        }
        // obscureCell over a town trigger cell whose extra info is -1 (0x4d76b1): the object at (0,0,0), not yet
        // valid; the cell made a town (0x62) trigger with -1. getTown(-1) NULL, the visiting hero written at NULL+0x10.
        {
            uint8_t obj[0x20] = {};
            nmtest::Put32(cell0, 0xffffffffu);
            nmtest::Put32(cell0 + 0x1e, 0x62);
            cell0[0x0d] |= 0x10;
            image("obscureCell over a town cell -1", kAccessViolation,
                  [&] { ref::CallThis<void>(c16::kObscureCell, static_cast<void*>(obj), 0x22, hero); });
        }
        // restoreCell of an object that obscured a town trigger -1 (0x4d7787): written at NULL+0x10.
        {
            uint8_t obj[0x20] = {};
            obj[6] = 1;                    // m_valid
            nmtest::Put32(obj + 0x0c, 0x62);  // the obscured type: a town
            obj[0x10] = 1;                 // it was a trigger
            nmtest::Put32(obj + 0x14, 0xffffffffu);
            image("restoreCell of a town cell -1", kAccessViolation,
                  [&] { ref::CallThis<void>(c16::kRestoreCell, static_cast<void*>(obj)); });
        }
        // BT-Q8-12: a boat (type 8, index 5) obscuring and restoring a valid town's entrance cell: the original writes
        // the town's visiting hero (+0x10) through getTown(cell data): the boat's index, then -1. Ours as map::ObscureCell
        // / RestoreCell with the towns. The cell (0,0,0) is made the entrance of the player's first town on both sides.
        {
            uint8_t obj[0x20] = {};
            nmtest::Put32(cell0, uint32_t(town));
            nmtest::Put32(cell0 + 0x1e, 0x62);
            cell0[0x0d] |= 0x10;
            MapCell& oc = game.map.map.body.cells[0];
            const MapCell ocSaved = oc;
            h3::game::TownState& tw = game.towns[size_t(town)];
            const int32_t twSaved = tw.visitingHero;
            oc.objectType = 0x62;
            oc.setup = uint32_t(town);
            oc.flags |= 0x1000;
            Boat b{};
            b.x = b.y = b.z = 0;
            std::string d;
            const uint32_t f1 = throwcatch::CallGuarded(
                [&] { ref::CallThis<void>(c16::kObscureCell, static_cast<void*>(obj), 8, 5); });
            const int32_t img1 = int32_t(h3mtest::U32At(townRec + 0x10));
            const uint32_t imgType = h3mtest::U32At(cell0 + 0x1e), imgSetup = h3mtest::U32At(cell0);
            const bool o1 = ObscureCell(b, 8, 5, game.map.map.body, &game.towns);
            const int32_t our1 = tw.visitingHero;
            if (f1 || !o1 || img1 != our1 || imgType != uint32_t(oc.objectType) || imgSetup != oc.setup)
                d = "obscure: fault " + std::to_string(f1) + ", ours " + std::to_string(o1) + ", visiting " +
                    std::to_string(img1) + "/" + std::to_string(our1);
            const uint32_t f2 =
                throwcatch::CallGuarded([&] { ref::CallThis<void>(c16::kRestoreCell, static_cast<void*>(obj)); });
            const int32_t img2 = int32_t(h3mtest::U32At(townRec + 0x10));
            const bool o2 = RestoreCell(b, game.map.map.body, &game.towns);
            const int32_t our2 = tw.visitingHero;
            if (d.empty() && (f2 || !o2 || img2 != our2 || h3mtest::U32At(cell0 + 0x1e) != uint32_t(oc.objectType) ||
                              h3mtest::U32At(cell0) != oc.setup))
                d = "restore: fault " + std::to_string(f2) + ", ours " + std::to_string(o2) + ", visiting " +
                    std::to_string(img2) + "/" + std::to_string(our2);
            // A town id past the vector: the original writes the heap after it, ours refuses (the image not run).
            Boat past{};
            past.x = past.y = past.z = 0;
            oc.setup = uint32_t(game.towns.size());
            if (d.empty() && ObscureCell(past, 8, 5, game.map.map.body, &game.towns)) d = "a town past the vector ran";
            std::printf("  BT-Q8-12 boat over town %d's entrance: visiting %d then %d%s\n", town, img1, img2,
                        d.empty() ? "" : (": " + d).c_str());
            if (!d.empty()) test::Fail(__FILE__, __LINE__, "BT-Q8-12 " + d);
            oc = ocSaved;
            tw.visitingHero = twSaved;
            restore();
        }
        // getGeneratorId at a place without a generator record (0x4bb97b) returns -1; every caller indexes
        // m_generators[-1] with it (the heap before the vector).
        {
            const int32_t id = ref::CallThis<int32_t>(c16::kGeneratorId, static_cast<void*>(g), 255, 255, 7);
            std::printf("  getGeneratorId(255, 255, 7) = %d\n", id);
            CHECK_EQ(id, -1);
        }
        // hasConnectedOutline with an empty outline (0x5311ac): the loop runs once, index % size() divides by zero.
        {
            uint32_t outline[4] = {};  // a VC6 vector: allocator byte, begin, end, capacity
            uint32_t templateZone[4] = {3, 0, 0, 0};
            uint32_t zone[8] = {uint32_t(uintptr_t(templateZone)), 0, 0, 0, 0, 0, 0, 0};
            std::vector<uint8_t> rmg(0x400, 0);
            image("hasConnectedOutline(empty)", kDivideByZero, [&] {
                ref::CallThis<uint8_t>(c16::kConnectedOutline, static_cast<void*>(rmg.data()), static_cast<void*>(outline),
                                       5, 5, 0, 1, static_cast<void*>(zone), 0);
            });
        }
        // The Angelic Alliance's value over the owner's armies with creature 150 (akCreatureTypeTraits[150] is the
        // pointer to the table: town 0x6703b8): bitset<9>::test throws out_of_range (0x4331ff heroes, 0x4332ed towns).
        {
            uint32_t angelic[1] = {0};
            if (int8_t(pe[1]) < 1) pe[1] = 1;
            nmtest::Put32(pe + 8, uint32_t(hero));
            nmtest::Put32(ImageHero(g, hero) + 0x91, 150);
            image("angelic alliance getValue, a hero's 150", 0, [&] {
                ref::CallThis<int32_t>(c16::kAngelicValue, static_cast<void*>(angelic), static_cast<void*>(ImageHero(g, hero)),
                                       0, 0);
            });
            pe[1] = 0;
            nmtest::Put32(townRec + 0x0c, 0xffffffffu);  // no garrison hero: the town's own army at +0xe0
            nmtest::Put32(townRec + 0xe0, 150);
            image("angelic alliance getValue, a town's 150", 0, [&] {
                ref::CallThis<int32_t>(c16::kAngelicValue, static_cast<void*>(angelic), static_cast<void*>(ImageHero(g, hero)),
                                       0, 0);
            });
        }
        // valueOfTownVisitBonuses(hero, town with id 48) (0x52b322): bitset<48>::test throws.
        {
            *currentPlayer = uint32_t(uintptr_t(pe));
            townRec[0] = 48;
            image("valueOfTownVisitBonuses(town 48)", 0, [&] {
                ref::CallFast<int32_t>(c16::kTownVisitBonuses, static_cast<void*>(ImageHero(g, hero)),
                                       static_cast<void*>(townRec));
            });
        }
    }
    *currentPlayer = savedCurrent;
    CHECK(ran > 0);

    // readHeroId (0x4ba1c0) on every byte and the RoE / AB / SoD versions: 0xff -> -1; in an RoE map 0x80 -> 0x92 and
    // 0x81 -> 0x9c (0x4ba206: hero 156, past the table: NewfullMap::readHeroData then writes setup 156 over the game's
    // next fields; ours refuses that map, h3m_heroes.cpp); every other byte is the hero. Ours: ReadHeroObject's inlined
    // copy (h3m_heroes.cpp) has the same rule.
    g_fakeVtable[1] = uint32_t(uintptr_t(&FakeRead));
    g_fakeFile[0] = uint32_t(uintptr_t(g_fakeVtable));
    int bad = 0;
    for (int version : {0x0e, 0x15, 0x1c}) {
        for (int b = 0; b < 256; ++b) {
            g_fileByte = uint8_t(b);
            const int32_t img = ref::CallFast<int32_t>(c16::kReadHeroId, static_cast<void*>(g_fakeFile), version);
            int32_t ours = b;
            if (b == 0xff) ours = -1;
            else if (version == 0x0e && b == 0x80) ours = 0x92;
            else if (version == 0x0e && b == 0x81) ours = 0x9c;
            if (img != ours && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "readHeroId(" + std::to_string(version) + ", " + std::to_string(b) +
                                                   "): image " + std::to_string(img) + ", ours " + std::to_string(ours));
        }
    }
    CHECK_EQ(bad, 0);
}
