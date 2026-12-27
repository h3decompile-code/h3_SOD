// The save's record codecs (h3/save/save_records.h, h3/io/le.h): each record type round-trips a sample through its
// encoder and decoder, and the bytes are the little-endian layout the original's saves hold. The file-level proof is
// the save diff tests (Diff_SaveGame_*, Diff_LoadGame_*, the round trips); inventory: re/notes/io-struct-copies.md.
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "h3/io/le.h"
#include "h3/play/game_state.h"
#include "h3/play/next_player.h"
#include "h3/save/save_records.h"
#include "test.h"

using namespace h3;

namespace {

// A SaveFile that keeps the bytes and the size of each write.
class MemSaveFile : public save::SaveFile {
public:
    int32_t Write(const void* data, int32_t len) override {
        writes.push_back(len);
        if (data && len > 0) bytes.insert(bytes.end(), static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + len);
        return len;
    }
    std::vector<uint8_t> bytes;
    std::vector<int32_t> writes;
};

}  // namespace

TEST(SaveRecords_Le) {
    uint8_t b[8] = {};
    io::PutLe(b, uint32_t(0x11223344));
    CHECK(b[0] == 0x44 && b[1] == 0x33 && b[2] == 0x22 && b[3] == 0x11);
    CHECK(io::GetLe<uint32_t>(b) == 0x11223344u);
    io::PutLe(b, int16_t(-2));
    CHECK(b[0] == 0xfe && b[1] == 0xff);
    CHECK(io::GetLe<int16_t>(b) == -2);
    io::PutLe(b, uint64_t(0x0102030405060708ull));
    CHECK(b[0] == 0x08 && b[7] == 0x01);
    CHECK(io::GetLe<uint64_t>(b) == 0x0102030405060708ull);
    io::PutLe(b, int32_t(-1));
    CHECK(io::GetLe<int32_t>(b) == -1);
}

TEST(SaveRecords_Artifacts) {
    game::HeroArtifact in[19];
    for (int i = 0; i < 19; ++i) in[i] = {i == 3 ? 1 : 100 + i, i == 3 ? 42 : -1};
    std::vector<uint8_t> bytes(19 * save::rec::kArtifactSize);
    save::rec::EncodeArtifacts(in, 19, bytes.data());
    CHECK(bytes.size() == 0x98);
    // Slot 0: id 100, extra -1.
    CHECK(bytes[0] == 100 && bytes[1] == 0 && bytes[4] == 0xff && bytes[7] == 0xff);
    // Slot 3: a spell scroll (1) with spell 42.
    CHECK(bytes[24] == 1 && bytes[28] == 42);
    game::HeroArtifact out[19];
    save::rec::DecodeArtifacts(bytes.data(), 19, out);
    for (int i = 0; i < 19; ++i) CHECK(out[i].id == in[i].id && out[i].extra == in[i].extra);
    // The writer makes one write of the block.
    MemSaveFile f;
    CHECK(save::rec::WriteArtifacts(f, in, 19) == 0x98);
    CHECK(f.writes.size() == 1 && f.bytes == bytes);
}

TEST(SaveRecords_Ints) {
    // An army's counts (dwords), a town's recruits (words), a bitset<64> and a town event's creatures.
    const int32_t counts[7] = {1, -1, 0x7fffffff, 0, 5, 6, int32_t(0x80000000)};
    const std::vector<uint8_t> c = save::rec::EncodeInts(counts, 7);
    CHECK(c.size() == 0x1c && c[0] == 1 && c[4] == 0xff && c[11] == 0x7f && c[27] == 0x80);
    int32_t counts2[7] = {};
    save::rec::DecodeInts(c.data(), counts2, 7);
    CHECK(std::memcmp(counts, counts2, sizeof counts) == 0);

    const int16_t recruits[14] = {1, 2, 3, -4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0x7fff};
    const std::vector<uint8_t> r = save::rec::EncodeInts(recruits, 14);
    CHECK(r.size() == 0x1c && r[6] == 0xfc && r[7] == 0xff);
    int16_t recruits2[14] = {};
    save::rec::DecodeInts(r.data(), recruits2, 14);
    CHECK(std::memcmp(recruits, recruits2, sizeof recruits) == 0);

    const uint64_t built = 0x8000000000000401ull;
    const std::vector<uint8_t> b = save::rec::EncodeInts(&built, 1);
    CHECK(b.size() == 8 && b[0] == 0x01 && b[1] == 0x04 && b[7] == 0x80);
    uint64_t built2 = 0;
    save::rec::DecodeInts(b.data(), &built2, 1);
    CHECK(built2 == built);

    const uint16_t creatures[7] = {0, 1, 0xffff, 3, 4, 5, 6};
    MemSaveFile f;
    CHECK(save::rec::WriteInts(f, creatures, 7) == 0xe);
    CHECK(f.writes.size() == 1 && f.bytes.size() == 0xe && f.bytes[4] == 0xff && f.bytes[5] == 0xff);
    uint16_t creatures2[7] = {};
    save::rec::DecodeInts(f.bytes.data(), creatures2, 7);
    CHECK(std::memcmp(creatures, creatures2, sizeof creatures) == 0);

    // An empty block is written from a non-NULL pointer (a NULL one resets gzwrite's CRC).
    struct NullCheck : save::SaveFile {
        bool sawNull = false;
        int32_t Write(const void* data, int32_t len) override {
            sawNull = sawNull || data == nullptr;
            return len;
        }
    } n;
    CHECK(save::rec::WriteInts(n, counts, 0) == 0 && !n.sawNull);
}

TEST(SaveRecords_ShroudEntry) {
    map::ShroudEntry e;
    e.x = 0x0123;
    e.yz = 0x2c45;
    e.before = 0x8001;
    e.after = 0x00ff;
    uint8_t b[save::rec::kShroudEntrySize] = {};
    save::rec::EncodeShroudEntry(e, b);
    const uint8_t expect[8] = {0x23, 0x01, 0x45, 0x2c, 0x01, 0x80, 0xff, 0x00};
    CHECK(std::memcmp(b, expect, 8) == 0);
    const map::ShroudEntry d = save::rec::DecodeShroudEntry(b);
    CHECK(d.x == e.x && d.yz == e.yz && d.before == e.before && d.after == e.after);
}

TEST(SaveRecords_SeerHutReward) {
    map::SeerHut h;
    h.rewardType = 7;
    h.reward = -1;
    h.reward2 = 0x12345678;
    uint8_t b[save::rec::kSeerHutRewardSize] = {};
    save::rec::EncodeSeerHutReward(h, b);
    CHECK(b[0] == 7 && b[4] == 0xff && b[7] == 0xff && b[8] == 0x78 && b[11] == 0x12);
    map::SeerHut d;
    save::rec::DecodeSeerHutReward(b, d);
    CHECK(d.rewardType == 7 && d.reward == -1 && d.reward2 == 0x12345678);
}

// The replay's records of a loaded game: a shroud record belongs to its player like the others, so the player's next turn
// drops the whole of the last one (game::clearEventRecords(player)), not only its first record.
TEST(SaveRecords_LoadedShroudKeepsItsPlayer) {
    auto s = std::make_unique<save::SaveGameState>();
    const auto shroud = [&](uint8_t player) {
        save::EventRecord e = save::CreateEventRecord(save::kRecordShroud);
        e.shroud.player = player;
        s->records.push_back(e);
    };
    const auto claim = [&](uint8_t player) {
        save::EventRecord e = save::CreateEventRecord(save::kRecordClaimTown);
        e.raw[4] = player;
        s->records.push_back(e);
    };
    shroud(8), claim(1), shroud(1), claim(1), claim(5), shroud(8);
    auto st = std::make_unique<play::GameState>();
    CHECK(play::FromSaveState(*s, nullptr, *st));
    CHECK_EQ(st->game.playRecords.size(), size_t(6));
    CHECK_EQ(int(st->game.playRecords[0].player), 8);
    CHECK_EQ(int(st->game.playRecords[2].player), 1);
    play::ClearEventRecords(st->game, 1);
    CHECK_EQ(st->game.playRecords.size(), size_t(2));
}
