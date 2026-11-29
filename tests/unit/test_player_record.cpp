// The player record's hero and town slots past their lists (h3/map/player_record.h): the offsets the original's
// unchecked loops read, the stop at the shipyards' vector (+0x8c) and the record source. The diff tests against the
// image are Diff_OorPlayerLists_* (re/notes/oor-player-lists.md).
#include <cstdint>
#include <cstring>

#include "h3/map/player_record.h"
#include "test.h"

using namespace h3::map;

TEST(PlayerRecord_Slots) {
    PlayerRecordBytes r{};
    for (size_t i = 0; i < r.size(); ++i) r[i] = uint8_t(i);
    // Hero slot k: the dword at +0x08 + 4k; 8 and 9 the tavern heroes (+0x28, +0x2c), 32 the placement help (+0x88).
    CHECK(HeroSlotInRecord(r, 0) == int32_t(0x0b0a0908));
    CHECK(HeroSlotInRecord(r, 8) == int32_t(0x2b2a2928));
    CHECK(HeroSlotInRecord(r, 32) == int32_t(0x8b8a8988));
    CHECK(!HeroSlotInRecord(r, 33));  // +0x8c: the shipyards' vector
    CHECK(!HeroSlotInRecord(r, 127));
    CHECK(HeroSlotInRecord(r, -1) == int32_t(0x07060504));  // +0x04: the current hero
    CHECK(HeroSlotInRecord(r, -2) == int32_t(0x03020100));
    CHECK(!HeroSlotInRecord(r, -3));  // the previous record
    // Town slot k: the byte at +0x40 + k.
    CHECK(TownSlotInRecord(r, 0) == int8_t(0x40));
    CHECK(TownSlotInRecord(r, 48) == int8_t(0x70));
    CHECK(TownSlotInRecord(r, 75) == int8_t(0x8b));
    CHECK(!TownSlotInRecord(r, 76));
    CHECK(TownSlotInRecord(r, -1) == int8_t(0x3f));  // the current town
    CHECK(kHeroSlotsReadable == 33 && kTownSlotsReadable == 76);
}

TEST(PlayerRecord_Source) {
    std::array<int32_t, 8> heroes{};
    for (int k = 0; k < 8; ++k) heroes[size_t(k)] = 100 + k;
    std::array<int8_t, 48> towns{};
    towns[47] = 7;
    // Without a source only the model's list is known.
    CHECK(PlayerHeroAt(heroes, 3, 7) == 107);
    CHECK(!PlayerHeroAt(heroes, 3, 8));
    CHECK(PlayerTownAt(towns, 3, 47) == 7);
    CHECK(!PlayerTownAt(towns, 3, 48));
    CHECK(PlayerHeroesReadable(3, 8) && !PlayerHeroesReadable(3, 9) && PlayerHeroesReadable(3, -100));
    {
        const ScopedPlayerRecordSource source([](int player, PlayerRecordBytes& out) {
            if (player != 3) return false;
            out.fill(0);
            const int32_t tavern = 55;
            std::memcpy(out.data() + 0x28, &tavern, 4);
            out[0x70] = 9;
            return true;
        });
        CHECK(PlayerHeroAt(heroes, 3, 8) == 55);
        CHECK(!PlayerHeroAt(heroes, 2, 8));  // no record for player 2
        CHECK(!PlayerHeroAt(heroes, 3, 33));
        CHECK(PlayerTownAt(towns, 3, 48) == 9);
        CHECK(PlayerHeroesReadable(3, 33) && !PlayerHeroesReadable(3, 34) && !PlayerHeroesReadable(2, 9));
        CHECK(PlayerTownsReadable(3, 76) && !PlayerTownsReadable(3, 77));
    }
    CHECK(!PlayerHeroAt(heroes, 3, 8));  // the source is gone with its scope
}
