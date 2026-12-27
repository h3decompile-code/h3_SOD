// OORR-Q7-4: game::claimTown GOG 0x4c61e0 with a hacked town id. A .gm* whose town record has the id byte 0xff
// (town::load, town.cpp:224) passes thisTown->m_id = -1 (a signed char) when that town is captured (the visits,
// events.cpp:5012 / 5060, ai_combat.cpp:1297). The original then reads and writes m_towns[-1] - the heap word before
// the vector as the old owner, +0x32, town::deallocate(getTown(-1) = NULL) when that byte is not -1, -1 appended to the
// new owner's list, NULL + 4 in the final generator loop: a heap-dependent fault (blocks 0x4c63c2, 0x4c6631). Ours
// refuses (kNotReproduced, the crash class) before any change: the town's byte number 0xff is past the towns, and
// the signed -1 is below them.
#include <cstdint>
#include <cstring>

#include "h3/adv/ownership.h"
#include "h3/map/h3m_map.h"
#include "h3/map/newmap.h"
#include "test.h"

using namespace h3;

TEST(ClaimTown_HackedTownId) {
    map::NewMapGame g;
    g.towns.resize(3);
    for (size_t i = 0; i < g.towns.size(); ++i) {
        g.towns[i].number = uint8_t(i);
        g.towns[i].owner = int8_t(i == 1 ? 2 : -1);
    }
    g.towns[1].number = 0xff;  // the hacked record's id byte
    const map::NewMapGame before = g;
    adv::OwnershipContext c;
    int ends = 0;
    c.checkEndGame = [&] { return ++ends, 0; };
    // The visits pass the town's own id: the byte 0xff (ours) and the signed -1 (the original's m_id).
    CHECK_EQ(adv::ClaimTown(g, g.towns[1].number, 0, false, true, c), map::kNotReproduced);
    CHECK_EQ(adv::ClaimTown(g, -1, 0, false, true, c), map::kNotReproduced);
    CHECK_EQ(adv::ClaimTown(g, int32_t(int8_t(g.towns[1].number)), 3, true, false, c), map::kNotReproduced);
    CHECK_EQ(ends, 0);
    CHECK_EQ(c.checkEndGameCalls, 0);
    for (size_t i = 0; i < g.towns.size(); ++i) {
        CHECK_EQ(int(g.towns[i].owner), int(before.towns[i].owner));
        CHECK_EQ(int(g.towns[i].number), int(before.towns[i].number));
    }
    for (size_t p = 0; p < g.playerTowns.size(); ++p)
        CHECK(std::memcmp(&g.playerTowns[p], &before.playerTowns[p], sizeof g.playerTowns[p]) == 0);
}
