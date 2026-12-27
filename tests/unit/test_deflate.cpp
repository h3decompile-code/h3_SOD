#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <vector>

#include "h3/res/deflate.h"
#include "h3/res/gzip.h"
#include "h3/res/gzip_writer.h"
#include "h3/save/save_read.h"
#include "h3/res/inflate.h"
#include "test.h"

namespace zlib = h3::res::zlib;

namespace {
const char kText[] = "Heroes of Might and Magic III";
}  // namespace

TEST(Deflate_Compress2_Known) {
    // Level 6: one fixed Huffman block (the same bytes as any zlib).
    const uint8_t hello[] = {0x78, 0x9c, 0xcb, 0x48, 0xcd, 0xc9, 0xc9, 0x07, 0x00, 0x06, 0x2c, 0x02, 0x15};
    uint8_t out[64];
    uint32_t len = sizeof(out);
    CHECK_EQ(zlib::Compress2(out, &len, reinterpret_cast<const uint8_t*>("hello"), 5, 6), zlib::kOk);
    CHECK_EQ(len, uint32_t(sizeof(hello)));
    CHECK(std::memcmp(out, hello, sizeof(hello)) == 0);
    // Level 0: a stored block; 1.1.3 writes FLEVEL 3 for level 0 (header 78 da, later versions write 78 01).
    const uint8_t storedHead[] = {0x78, 0xda, 0x01, 0x1d, 0x00, 0xe2, 0xff};
    const uint8_t adler[] = {0x98, 0x50, 0x09, 0xc4};
    len = sizeof(out);
    CHECK_EQ(zlib::Compress2(out, &len, reinterpret_cast<const uint8_t*>(kText), 29, 0), zlib::kOk);
    CHECK_EQ(len, uint32_t(7 + 29 + 4));
    CHECK(std::memcmp(out, storedHead, sizeof(storedHead)) == 0);
    CHECK(std::memcmp(out + 7, kText, 29) == 0);
    CHECK(std::memcmp(out + 36, adler, 4) == 0);
    // Too small a destination.
    len = 4;
    CHECK_EQ(zlib::Compress2(out, &len, reinterpret_cast<const uint8_t*>(kText), 29, 6), zlib::kBufError);
}

TEST(Deflate_RoundTrip) {
    std::mt19937 rng(1);
    std::vector<uint8_t> in(200000);
    for (size_t i = 0; i < in.size(); ++i) in[i] = i % 3000 < 1500 ? uint8_t(rng() % 4) : uint8_t(rng());
    for (int level = 0; level <= 9; ++level) {
        std::vector<uint8_t> comp(in.size() + in.size() / 100 + 64), back(in.size());
        uint32_t clen = uint32_t(comp.size());
        CHECK_EQ(zlib::Compress2(comp.data(), &clen, in.data(), uint32_t(in.size()), level), zlib::kOk);
        size_t blen = back.size();
        CHECK(h3::res::Uncompress(back.data(), &blen, comp.data(), clen) == h3::res::InflateStatus::Ok);
        CHECK(blen == in.size() && back == in);
    }
}

TEST(Deflate_GzWriter) {
    h3::res::GzWriter w;
    CHECK(w.OpenMemory("wb6"));
    CHECK_EQ(w.Write("hel", 3), 3);
    CHECK_EQ(w.Write("lo", 2), 2);
    CHECK_EQ(w.Close(), 0);
    const uint8_t want[] = {0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0b,  // header, OS_CODE 0x0b
                            0xcb, 0x48, 0xcd, 0xc9, 0xc9, 0x07, 0x00,                    // raw deflate
                            0x86, 0xa6, 0x10, 0x36, 0x05, 0x00, 0x00, 0x00};             // CRC-32, ISIZE
    CHECK_EQ(w.Data().size(), sizeof(want));
    CHECK(std::memcmp(w.Data().data(), want, sizeof(want)) == 0);
    h3::res::GzReader r;
    r.OpenMemory(w.Data().data(), w.Data().size());
    CHECK(!r.HasError() && r.Data().size() == 5 && std::memcmp(r.Data().data(), "hello", 5) == 0);
    CHECK(!w.OpenMemory("rb"));  // read modes belong to GzReader
    CHECK_EQ(w.Write("x", 1), zlib::kStreamError);
}

// The load window's list reads the beginning of each file: a header cut anywhere says that it asked for more
// (LoadReadContext::pastEnd), a whole one does not, whatever follows it.
TEST(SavedHeader_PastEnd) {
    struct Memory final : h3::save::SaveFile {
        std::vector<uint8_t> bytes;
        int32_t Write(const void* data, int32_t len) override {
            const uint8_t* p = static_cast<const uint8_t*>(data);
            bytes.insert(bytes.end(), p, p + len);
            return len;
        }
    } file;
    h3::save::SaveGameState s = h3::save::NewSavedGameHeader();
    s.mapInfo.name = "a map", s.mapInfo.description = "its description";
    CHECK_EQ(h3::save::SaveSavedGameHeader(file, s), 0);
    const std::array<uint8_t, h3::game::kPlayerCount> dead{};
    const std::array<uint32_t, h3::game::kPlayerCount> human{};
    const size_t whole = file.bytes.size();
    std::vector<uint8_t> data = file.bytes;
    data.resize(whole + 100, 0x55);
    for (size_t size = 0; size <= data.size(); ++size) {
        h3::save::SaveGameState got = h3::save::NewSavedGameHeader();
        h3::save::LoadReadContext c;
        c.previousDead = &dead, c.previousHuman = &human;
        const int result = h3::save::LoadSavedGameHeader(data.data(), size, got, c, nullptr);
        CHECK_EQ(c.pastEnd, size < whole);
        if (size >= whole) CHECK(result == 0 && got.mapInfo.name == "a map");
    }
}

// A file on the disk read in pieces is the same as its bytes in memory; a second reader (Data) starts at the beginning.
TEST(GzReader_DiskAsMemory) {
    std::mt19937 rng(7);
    std::vector<uint8_t> in(150000);
    for (uint8_t& b : in) b = uint8_t(rng() % 7);
    h3::res::GzWriter w;
    CHECK(w.OpenMemory("wb6"));
    CHECK_EQ(w.Write(in.data(), int(in.size())), int(in.size()));
    CHECK_EQ(w.Close(), 0);
    const std::string path = (std::filesystem::temp_directory_path() / "h3_unit_gz.bin").string();
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(w.Data().data()), std::streamsize(w.Data().size()));
    {
        h3::res::GzReader r;
        CHECK(r.Open(path));
        std::vector<uint8_t> got(in.size());
        CHECK_EQ(r.Read(got.data(), 1000), 1000);
        CHECK(!r.HasError() && r.Data() == in);
        CHECK_EQ(r.Read(got.data() + 1000, unsigned(got.size() - 1000)), int(got.size() - 1000));
        CHECK(got == in);
        CHECK_EQ(r.Read(got.data(), 1), 0);
    }
    CHECK(std::filesystem::remove(path));
    h3::res::GzReader gone;
    CHECK(!gone.Open(path));
}
