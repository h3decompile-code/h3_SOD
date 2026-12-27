// map::GameMemory (h3/map/game_memory.h): the game object's bytes from the fields that own them in the exe's layout,
// for the original's unchecked indexes (players outside 0..7, hero ids past 155, hacked list counts). The diff tests
// over the image are Diff_VisitGen_Prisons (a hacked hero count, ADV-F10) and the cases named in
// re/notes/players-oor.md.
#include <cstdint>
#include <optional>

#include "h3/map/game_memory.h"
#include "h3/map/overlaid_player.h"
#include "h3/map/player_record.h"
#include "test.h"

using namespace h3;

namespace {
namespace o = map::game_offset;
}  // namespace

TEST(GameMemory_Fields) {
    map::NewMapGame g;
    g.heroes.resize(game::kHeroCount);
    map::GameMemory m(g);
    g.playerCount = 6;
    g.isDead[3] = 1;
    g.date.week = 0x0203;
    g.grail.y = -2;
    g.mapKind = 2;
    CHECK(m.U8(o::kNumPlayers) == std::optional<uint8_t>(6));
    CHECK(m.U8(o::kPlayerDisabled + 3) == std::optional<uint8_t>(1));
    CHECK(m.I16(o::kDate + 2) == std::optional<int16_t>(0x0203));
    CHECK(m.I16(o::kGrail + 2) == std::optional<int16_t>(-2));
    CHECK(m.I32(o::kGameVersion) == std::optional<int32_t>(2));
    // The containers' heap pointers and what the port does not keep: unknown.
    CHECK(!m.U8(o::kBlackMarkets));
    CHECK(!m.U8(o::kWorldMap + 4));
    CHECK(!m.U8(o::kTowns + 4));
    CHECK(!m.PutU8(o::kTowns, 0));
    // The setup's live fields over the record; without a record its other bytes are unknown.
    g.start.townType[2] = 0x05;
    CHECK(m.U8(o::kSetup + 0x10 + 8) == std::optional<uint8_t>(5));
    CHECK(!m.U8(o::kSetup + 0x40));
    g.setupRecord.emplace();
    (*g.setupRecord)[0x40] = 0x77;
    CHECK(m.U8(o::kSetup + 0x40) == std::optional<uint8_t>(0x77));
    // mapInfo outside its containers.
    g.map.header.raw[0x30] = 9;
    CHECK(m.U8(o::kHeader + 0x30) == std::optional<uint8_t>(9));
    CHECK(!m.U8(o::kHeader + 0x24));  // the placeholders' vector
}

TEST(GameMemory_HeroesAndTail) {
    map::NewMapGame g;
    g.heroes.resize(game::kHeroCount);
    map::GameMemory m(g);
    // Hero 3's x (+0x00, i16) and its biography (+0x3da: a std::string, unknown).
    g.heroes[3].x = 0x0102;
    CHECK(m.I16(map::GameMemory::HeroOffset(3)) == std::optional<int16_t>(0x0102));
    CHECK(!m.U8(map::GameMemory::HeroOffset(3) + game::kHeroBiographyOffset));
    CHECK(m.PutU8(map::GameMemory::HeroOffset(3), 0x55));
    CHECK_EQ(int(g.heroes[3].x), 0x0155);
    // Hero 156 starts at m_heroAvailability (game+0x4df18): GameTailByte's fields.
    CHECK_EQ(int(map::GameMemory::HeroOffset(156)), int(o::kHeroAvailability));
    g.map.scenario.heroOwner[1] = 0x41;
    CHECK(m.U8(map::GameMemory::HeroOffset(156) + 1) == std::optional<uint8_t>(0x41));
    // The hero setups' bytes (the biography strings unknown).
    g.map.scenario.heroSetups[0x10] = 0x99;
    CHECK(m.U8(o::kHeroSetups + 0x10) == std::optional<uint8_t>(0x99));
    CHECK(!m.U8(o::kHeroSetups + 0x308));
}

TEST(GameMemory_PlayerRecords) {
    map::NewMapGame g;
    g.heroes.resize(game::kHeroCount);
    std::array<map::PlayerRecordBytes, 8> records{};
    map::ScopedPlayerRecordSource source([&records](int p, map::PlayerRecordBytes& out) {
        if (p < 0 || p >= 8) return false;
        out = records[size_t(p)];
        return true;
    });
    map::GameMemory m(g);
    records[2][0x30] = 0x12;
    CHECK(m.U8(map::GameMemory::PlayerOffset(2) + 0x30) == std::optional<uint8_t>(0x12));
    // No sink: not writable.
    CHECK(!m.Writable(map::GameMemory::PlayerOffset(2) + 0x30, 1));
    {
        map::ScopedPlayerRecordSink sink([&records](int p, const map::PlayerRecordBytes& in) {
            records[size_t(p)] = in;
            return true;
        });
        // m_heroes[-3] of player 2 is player 1's +0x164..+0x167.
        const int64_t slot = map::GameMemory::PlayerOffset(2) + map::kRecordHeroList - 3 * 4;
        CHECK(m.PutI32(slot, 0x0a0b0c0d));
        CHECK_EQ(int(records[1][0x164]), 0x0d);
        CHECK_EQ(int(records[1][0x167]), 0x0a);
        // The shipyards' vector of a record: heap pointers.
        CHECK(!m.Writable(map::GameMemory::PlayerOffset(0) + map::kRecordShipyards + 4, 1));
        // Below player 0: the world map's vectors.
        CHECK(!m.Writable(map::GameMemory::PlayerOffset(0) - 4, 4));
    }
    // The overlaid player 8: the m_towns vector, then hero 0.
    map::OverlaidPlayer p8(g, 8);
    CHECK(!p8.U8(0));
    g.heroes[0].y = 0x0304;
    CHECK(p8.I8(0x12) == std::optional<int8_t>(4));
}

TEST(GameMemory_Library) {
    map::NewMapGame g;
    g.heroes.resize(game::kHeroCount);
    map::GameMemory m(g);
    // playerData[-1] lies on the library's vectors 209..: its count byte is byte 1 of vector 209's _End.
    const int64_t count = map::GameMemory::PlayerOffset(-1) + map::player_field::kHeroCount;
    CHECK(!m.U8(count));
    map::ObjectLibrary library;
    {
        map::ScopedGameObjectLibrary scope(&library);
        CHECK(m.U8(count) == std::optional<uint8_t>(0));  // an empty class: NULL pointers
        CHECK(!m.Writable(count, 1));                     // read only
        // +0x04 of playerData[-1]: vector 210's allocator byte and padding (heap / leftover bytes).
        CHECK(!m.U8(map::GameMemory::PlayerOffset(-1) + map::player_field::kCurrentHero));
        library[209].resize(1);
        CHECK(!m.U8(count));  // a template: heap pointers
    }
    CHECK(!map::CurrentGameObjectLibrary());
}
