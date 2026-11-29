// map::OverlaidPlayer (h3/map/overlaid_player.h): a player index outside 0..7 reads and writes the game object's bytes at
// game +0x20ad0 + p * 0x168, here the hero records (game +0x21620 + i * 0x492). The diff test over the image is
// Diff_E2E_OorPlayer (tests/difftest/diff_object_visit.cpp, re/notes/oor-player.md).
#include <cstdint>
#include <optional>

#include "h3/map/overlaid_player.h"
#include "test.h"

using namespace h3;

namespace {

constexpr uint32_t kHeroBase = game::kGameHeroes;

// The hero and its offset holding the game object's byte at the record's offset off of player p.
void Where(int32_t p, uint32_t off, size_t& hero, uint32_t& at) {
    const int64_t o = int64_t(map::kGamePlayers) + int64_t(p) * map::kPlayerRecordSize + off - kHeroBase;
    hero = size_t(o / int64_t(game::kHeroStateSize));
    at = uint32_t(o % int64_t(game::kHeroStateSize));
}

}  // namespace

TEST(OverlaidPlayer_Layout) {
    map::NewMapGame g;
    g.heroes.resize(game::kHeroCount);
    // Player 9's record starts 0x158 bytes into hero 0: +0x08 (the hero list) is hero 0's +0x160.
    size_t hero = 0;
    uint32_t at = 0;
    Where(9, 0, hero, at);
    CHECK_EQ(int(hero), 0);
    CHECK_EQ(int(at), 0x158);
    // Player 8: the first 16 bytes are the m_towns vector (unknown), +0x10 is hero 0's first byte.
    map::OverlaidPlayer p8(g, 8);
    CHECK(!p8.U8(map::player_field::kColor));
    CHECK(!p8.I32(map::player_field::kCurrentHero));
    g.heroes[0].x = 0x1234;
    CHECK(p8.U8(0x10) == std::optional<uint8_t>(uint8_t(0x34)));
    CHECK(p8.U8(0x11) == std::optional<uint8_t>(uint8_t(0x12)));
    CHECK(!p8.PutI32(0x0e, -1));  // straddles the vector's last word and hero 0: refused whole
    CHECK_EQ(int(g.heroes[0].x), 0x1234);
}

TEST(OverlaidPlayer_ReadWrite) {
    map::NewMapGame g;
    g.heroes.resize(game::kHeroCount);
    // Player 10's resources (+0x9c) and a write through them into the hero that holds them.
    size_t hero = 0;
    uint32_t at = 0;
    Where(10, map::player_field::kResources, hero, at);
    map::OverlaidPlayer p(g, 10);
    const std::optional<int32_t> before = p.I32(map::player_field::kResources);
    CHECK(before.has_value());
    CHECK(p.PutI32(map::player_field::kResources, 0x01020304));
    CHECK(p.I32(map::player_field::kResources) == std::optional<int32_t>(0x01020304));
    // The same bytes seen from the hero record's side.
    std::uint8_t b[game::kHeroStateSize] = {};
    game::HeroToBytes(g.heroes[hero], b);
    CHECK_EQ(int(b[at]), 0x04);
    // A biography's bytes (a heap string) are unknown: hero 0's +0x3da lies in player 10's record at +0x11a.
    const uint32_t bio = kHeroBase + game::kHeroBiographyOffset - map::kGamePlayers;
    map::OverlaidPlayer q(g, int32_t(bio / map::kPlayerRecordSize));
    const uint32_t at10 = bio % map::kPlayerRecordSize;
    CHECK_EQ(int(bio / map::kPlayerRecordSize), 10);
    CHECK(!q.U8(at10));
    CHECK(!q.U8(at10 + 15));
    CHECK(q.U8(at10 - 1).has_value());  // customBio
    CHECK(q.U8(at10 + 16).has_value());  // learnedSpells
    // Past the 156 heroes: unknown.
    map::OverlaidPlayer far(g, 600);
    CHECK(!far.U8(0));
    // A negative player (the world map's bytes): unknown.
    map::OverlaidPlayer below(g, -1);
    CHECK(!below.U8(map::player_field::kHuman));
    CHECK(map::PlayerBit(36) == 0x10);
    CHECK(map::PlayerBit(13) == 0);
    CHECK(map::PlayerBit(3) == 0x08);
}
