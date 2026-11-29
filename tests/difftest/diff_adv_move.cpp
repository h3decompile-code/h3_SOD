// Diff tests of the adventure manager's side of hero moves (h3/adv/garrison.*): on the test maps game::newMap runs on
// both sides (newmap_stand.h) and, when both hold the same game, random operations follow on both sides:
// playerData::addGarrisonHero (a hero made a town's visitor, now and then armies that cannot merge),
// town::swapHeroes (two heroes put in a town's slots, g_currentPlayer the visitor's owner), town::removeGarrisonHero and
// game::createBoat (random cells, owners, types, remote or not). After each operation the whole game state is compared
// (MapRun::Compare: heroes, towns, players, cells, the lists with the boats, the records, the RNG).
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/newmap_stand.h"
#include "h3/adv/garrison.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using h3::game::HeroState;
using h3::game::TownState;
using h3mtest::At;

namespace {

constexpr ref::Addr kAddGarrison = {0x4b9c80, 0};     // thiscall playerData::addGarrisonHero(town*) -> u8
constexpr ref::Addr kSwapHeroes = {0x5be850, 0};      // thiscall town::swapHeroes()
constexpr ref::Addr kRemoveGarrison = {0x5be790, 0};  // thiscall town::removeGarrisonHero()
constexpr ref::Addr kCreateBoat = {0x4baf10, 0};      // thiscall game::createBoat(x, y, z, owner, remote, type) -> id

template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint8_t* ImageTown(uint8_t* g, int32_t i) {
    return const_cast<uint8_t*>(h3mtest::Ptr(g + nmtest::nm::kTowns + 4)) + size_t(i) * h3::game::kTownStateSize;
}

void RandomArmy(int32_t types[7], int32_t counts[7], bool full, std::mt19937& r) {
    for (int k = 0; k < 7; ++k) {
        types[k] = full ? int32_t(k * 20 + r() % 20) : r() % 3 == 0 ? -1 : int32_t(r() % 145);
        counts[k] = types[k] == -1 ? 0 : int32_t(1 + r() % 50);
    }
}

struct Counts {
    int adds = 0, added = 0, mergeFailed = 0, swaps = 0, removes = 0, removed = 0, boats = 0, boatsMade = 0;
    int remoteBoats = 0, refused = 0, foreign = 0;
};

}  // namespace

TEST(Diff_AdvGarrisonAndBoats) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the session");
        return;
    }
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;

    NewMapGame game;
    int bad = 0, maps0 = 0;
    Counts n;
    std::map<std::string, int> skipped;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        const nmtest::MapRun::Status st = run.Run();
        if (st != nmtest::MapRun::kRan) {
            ++skipped[st == nmtest::MapRun::kNotLoaded ? "not loaded" : "newMap not run or not reproduced"];
            continue;
        }
        if (!run.Compare(true).empty()) {
            ++skipped["newMap differs"];
            continue;
        }
        ++maps0;
        std::mt19937 r(uint32_t(mi * 6151 + 11));
        std::string where;
        const int ops = test::Full() ? 32 : 16;
        for (int op = 0; op < ops && where.empty(); ++op) {
            h3::adv::OwnershipContext c;
            c.tables = &s.tables;
            c.townConstants = &s.townConsts;
            c.localPlayer = int32_t(r() % 8);
            *At<int32_t>(nmtest::nm::kCurrentPlayer) = c.localPlayer;
            *At<uint8_t>(nmtest::nm::kReplaying) = 0;
            std::vector<int32_t> owned;
            for (const PlayerState& p : game.players)
                for (int i = 0; i < p.heroCount && i < 8; ++i)
                    if (p.heroes[size_t(i)] >= 0 && p.heroes[size_t(i)] < h3::game::kHeroCount &&
                        game.heroes[size_t(p.heroes[size_t(i)])].owner >= 0 &&
                        game.heroes[size_t(p.heroes[size_t(i)])].owner < kPlayerCount)
                        owned.push_back(p.heroes[size_t(i)]);
            const int kind = int(r() % 4);
            int ours = 0;
            bool ran = false;
            const char* what = "";
            if (kind < 3) {
                if (game.towns.empty() || owned.empty()) continue;
                // swapHeroes and removeGarrisonHero place a hero for the town's owner: an owned town.
                std::vector<int32_t> towns;
                for (const TownState& t : game.towns)
                    if (kind == 0 || (t.owner >= 0 && t.owner < kPlayerCount)) towns.push_back(t.number);
                if (towns.empty()) continue;
                const int32_t ti = towns[r() % towns.size()];
                TownState& t = game.towns[size_t(ti)];
                const int32_t a = owned[r() % owned.size()];
                HeroState& ha = game.heroes[size_t(a)];
                if (kind == 0) {
                    what = "addGarrisonHero";
                    t.visitingHero = a;
                    t.garrisonHero = r() % 8 == 0 ? int32_t(r() % h3::game::kHeroCount) : -1;
                    if (r() % 3 == 0) {
                        const bool full = r() % 2 == 0;
                        RandomArmy(ha.armyTypes, ha.armyCounts, full, r);
                        RandomArmy(t.garrisonTypes, t.garrisonCounts, full, r);
                        nmtest::WriteHero(nmtest::HeroAt(g, a), ha);
                    }
                    nmtest::WriteTown(g, size_t(ti), t);
                    // One in four through another player's record (coverage round 20): the hero is not in its list (an
                    // ally's visitor, a hacked save), the list is shifted from index -1 (GOG 0x4ba099).
                    const int32_t player = r() % 4 == 0 ? (ha.owner + 1 + int32_t(r() % 7)) % kPlayerCount : ha.owner;
                    n.foreign += player != ha.owner;
                    uint8_t result = 0;
                    ours = h3::adv::AddGarrisonHero(game, player, ti, c, result);
                    uint8_t theirs = 0;
                    if (ours == 0)
                        ran = Guarded([&] {
                            theirs = ref::CallThis<uint8_t>(kAddGarrison, static_cast<void*>(nmtest::PlayerAt(g, player)),
                                                            static_cast<void*>(ImageTown(g, ti)));
                        });
                    if (ran && theirs != result) where = name + ": op " + std::to_string(op) + " addGarrisonHero result";
                    ++n.adds;
                    n.added += result;
                    n.mergeFailed += result == 0 && t.garrisonHero < 0;
                } else if (kind == 1) {
                    what = "swapHeroes";
                    int32_t b = int32_t(r() % h3::game::kHeroCount);
                    if (b == a) continue;
                    t.visitingHero = a;
                    t.garrisonHero = b;
                    nmtest::WriteTown(g, size_t(ti), t);
                    const int32_t current = ha.owner;
                    *At<uint32_t>(nmtest::nm::kActivePlayer) = uint32_t(uintptr_t(nmtest::PlayerAt(g, current)));
                    ours = h3::adv::SwapHeroes(game, ti, current, c);
                    if (ours == 0)
                        ran = Guarded([&] { ref::CallThis<void>(kSwapHeroes, static_cast<void*>(ImageTown(g, ti))); });
                    ++n.swaps;
                } else {
                    what = "removeGarrisonHero";
                    t.garrisonHero = r() % 6 == 0 ? -1 : int32_t(r() % h3::game::kHeroCount);
                    t.visitingHero = -1;
                    nmtest::WriteTown(g, size_t(ti), t);
                    const bool had = t.garrisonHero >= 0;
                    ours = h3::adv::RemoveGarrisonHero(game, ti, c);
                    if (ours == 0)
                        ran = Guarded([&] { ref::CallThis<void>(kRemoveGarrison, static_cast<void*>(ImageTown(g, ti))); });
                    ++n.removes;
                    n.removed += had;
                }
            } else {
                what = "createBoat";
                const int32_t size = game.map.map.body.size;
                const int32_t levels = game.map.map.body.cells.size() > size_t(size * size) ? 2 : 1;
                const int32_t x = int32_t(r() % uint32_t(size)), y = int32_t(r() % uint32_t(size));
                const int32_t z = int32_t(r() % uint32_t(levels));
                const int32_t owner = int32_t(r() % 9) - 1;
                const bool remote = r() % 4 == 0;
                const int8_t type = int8_t(r() % 3);
                int32_t id = 0;
                ours = h3::adv::CreateBoat(game, x, y, z, owner, remote, type, c, id);
                int32_t theirs = 0;
                if (ours == 0)
                    ran = Guarded([&] {
                        theirs = ref::CallThis<int32_t>(kCreateBoat, static_cast<void*>(g), x, y, z, owner, int(remote),
                                                        int(type));
                    });
                if (ran && theirs != id) where = name + ": op " + std::to_string(op) + " createBoat id";
                ++n.boats;
                n.boatsMade += id != -1;
                n.remoteBoats += remote;
            }
            if (ours != 0) {
                ++n.refused;
                ++skipped[std::string(what) + " not reproduced"];
                break;  // our state is partly changed
            }
            if (!ran) {
                where = name + ": op " + std::to_string(op) + " (" + what + ") faulted in the image";
                break;
            }
            if (!where.empty()) break;
            const std::string d = run.Compare(false);
            if (!d.empty()) where = name + ": op " + std::to_string(op) + " (" + what + "): " + d;
        }
        if (!where.empty()) fail(where);
    }
    std::printf("  %d maps after newMap; addGarrisonHero %d (%d added, %d merges failed, %d through another player), "
                "swapHeroes %d, removeGarrisonHero %d (%d with a hero), createBoat %d (%d made, %d remote), %d not "
                "reproduced\n",
                maps0, n.adds, n.added, n.mergeFailed, n.foreign, n.swaps, n.removes, n.removed, n.boats, n.boatsMade,
                n.remoteBoats, n.refused);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(n.added > 5);
    CHECK(n.mergeFailed > 0);
    CHECK(n.swaps > 5);
    CHECK(n.removed > 5);
    CHECK(n.boatsMade > 5);
    CHECK_EQ(bad, 0);
}
