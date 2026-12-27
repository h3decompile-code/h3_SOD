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

#include "difftest/call_trap.h"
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
    int remoteBoats = 0, refused = 0, foreign = 0, foreignSwaps = 0, foreignSwapsRan = 0;  // QR-Q8-3
    int netOps = 0, netChanges = 0;  // TH-T1: the map changes sent (CMCHideHero, CMCRecruitHero)
};

// TH-T1: the map changes as transmitRemoteData GOG 0x5545f0 gets them from sendMapChange (the image's) or our
// OwnershipContext::sendMapChange: the type and the bytes, a type_point's bits past x, y, z cleared (the image's
// stack objects).
constexpr uistand::GogAddr kGogTransmit = 0x5545f0;
std::vector<std::string> g_imageChanges;
std::string ChangeLine(const uint8_t* m) {
    uint32_t size;
    std::memcpy(&size, m + 12, 4);
    std::vector<uint8_t> v(m, m + (size < 0x80 ? size : 0x80));
    int32_t type;
    std::memcpy(&type, m + 8, 4);
    if (type == 0x424 && v.size() >= 0x1c) {  // CMCRecruitHero's point
        v[0x19] &= 0x03;
        v[0x1b] &= 0x3f;
    }
    if (type == 0x421 && v.size() >= 0x18) {  // CMCBuildBoat's point (GF-NETSTUB-4)
        v[0x15] &= 0x03;
        v[0x17] &= 0x3f;
    }
    std::string out;
    char b[4];
    for (uint8_t x : v) std::snprintf(b, sizeof b, "%02x", x), out += b;
    return out;
}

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
    nmtest::Saved<int32_t> network1(nmtest::nm::kNetwork1), network2(nmtest::nm::kNetwork2);
    calltrap::Traps netTraps;
    netTraps.Add(kGogTransmit, 2, calltrap::Conv::Callee, [](const calltrap::Call& k) {
        g_imageChanges.push_back(ChangeLine(reinterpret_cast<const uint8_t*>(uintptr_t(k.ecx))));
        return 1u;
    });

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
            const h3::game::HeroLook look{h3::adv::LookInPlay(game, c, &s.levelConsts)};  // (HD+.MapRules: it sees at once)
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
            // TH-T1 (a stream of its own): a network game (adventure control and g_remoteOn) on a third of the
            // garrison operations: the map changes sent are compared.
            static std::mt19937 netStream(0x5be450);
            // GF-NETSTUB-4 (a stream of its own): createBoat in a network game on a third of its calls - CMCBuildBoat
            // with g_netLocalGamePos.
            static std::mt19937 boatStream(0x4bb250);
            const bool network = kind < 3 ? netStream() % 3 == 0 : boatStream() % 3 == 0;
            *At<int32_t>(nmtest::nm::kNetwork1) = network ? 1 : 0;
            *At<int32_t>(nmtest::nm::kNetwork2) = network ? 1 : 0;
            g_imageChanges.clear();
            std::vector<std::string> myChanges;
            if (network)
                c.sendMapChange = [&myChanges](const std::vector<uint8_t>& m) { myChanges.push_back(ChangeLine(m.data())); };
            n.netOps += network;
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
                    // QR-Q8-3 (a stream of its own): one swap in three for another player as the current one: the
                    // visitor is not in its list, findHero's -1 shifts from m_heroes[-1] (the current hero, +0x04).
                    static std::mt19937 foreignSwap(0x5be512);
                    int32_t current = ha.owner;
                    if (foreignSwap() % 3 == 0 && ha.owner >= 0 && ha.owner < kPlayerCount) {
                        current = (ha.owner + 1 + int32_t(foreignSwap() % 7)) % kPlayerCount;
                        ++n.foreignSwaps;
                    }
                    *At<uint32_t>(nmtest::nm::kActivePlayer) = uint32_t(uintptr_t(nmtest::PlayerAt(g, current)));
                    ours = h3::adv::SwapHeroes(game, ti, current, c);
                    n.foreignSwapsRan += ours == 0 && current != ha.owner;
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
            if (g_imageChanges != myChanges) {
                where = name + ": op " + std::to_string(op) + " (" + what + ") map changes sent " +
                        std::to_string(g_imageChanges.size()) + "/" + std::to_string(myChanges.size()) +
                        (g_imageChanges.empty() ? std::string() : " image " + g_imageChanges[0]) +
                        (myChanges.empty() ? std::string() : " ours " + myChanges[0]);
                break;
            }
            n.netChanges += int(myChanges.size());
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
    std::printf("  QR-Q8-3: %d swaps for another player than the visitor's owner (%d run on both sides)\n", n.foreignSwaps,
                n.foreignSwapsRan);
    CHECK(n.foreignSwapsRan > 0);
    CHECK(n.removed > 5);
    CHECK(n.boatsMade > 5);
    std::printf("  TH-T1: %d operations in a network game, %d map changes sent\n", n.netOps, n.netChanges);
    CHECK(n.netChanges > 5);
    CHECK_EQ(bad, 0);
}
