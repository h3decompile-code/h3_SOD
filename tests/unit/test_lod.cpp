#include <cctype>
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "h3/res/deflate.h"
#include "h3/res/lod.h"
#include "test.h"

using h3::res::LodArchive;

namespace {
std::string DataPath(const char* name) { return test::OriginalDir() + "/Data/" + name; }

void CheckLod(const char* file, uint32_t expectCount) {
    LodArchive lod;
    if (!lod.Open(DataPath(file))) SKIP(std::string("no ") + DataPath(file));
    CHECK(std::memcmp(lod.Header().magic, "LOD\0", 4) == 0);
    CHECK_EQ(lod.Header().count, expectCount);
    const auto& es = lod.Entries();
    CHECK_EQ(es.size(), size_t(expectCount));
    std::vector<uint8_t> data;
    size_t packed = 0;
    for (size_t i = 0; i < es.size(); ++i) {
        // Names are unique and sorted: lookup by the exact name and in another case finds the same entry.
        CHECK_EQ(lod.FindIndex(es[i].name), int(i));
        std::string lower = es[i].name;
        for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        CHECK_EQ(lod.FindIndex(lower.c_str()), int(i));
        // All entries are read and unpacked into exactly size bytes (with an Adler-32 check).
        bool ok = lod.Read(int(i), data);
        if (!ok) test::Fail(__FILE__, __LINE__, std::string("Read ") + es[i].name);
        else CHECK_EQ(data.size(), size_t(es[i].size));
        packed += es[i].packedSize != 0;
    }
    CHECK(packed > 0);
    CHECK_EQ(lod.FindIndex("NO_SUCH_FILE.PCX"), -1);
    CHECK_EQ(lod.FindIndex(""), -1);
    CHECK_EQ(lod.FindIndex("zzzzzzzz.zzz"), -1);
}
}  // namespace

TEST(Lod_H3bitmap) { CheckLod("H3bitmap.lod", 4912); }
TEST(Lod_H3sprite) { CheckLod("H3sprite.lod", 4013); }

// GF-IO13-B5: ReadStream as ReadFromBitmapResource's reads take an object's .msk (14 bytes). A synthetic archive: a
// 5-byte uncompressed "short.msk", then "next.def" (20 bytes), then a compressed 3-byte "packed.msk". The short
// uncompressed entry runs on into next.def's bytes; the compressed one and a read past the file's end are refused.
TEST(Lod_ReadStreamShortEntry) {
    std::vector<uint8_t> shortMask = {7, 3, 0x11, 0x22, 0x33};
    std::vector<uint8_t> next(20);
    for (size_t i = 0; i < next.size(); ++i) next[i] = uint8_t(0xA0 + i);
    const std::vector<uint8_t> packedPlain = {1, 2, 3};
    std::vector<uint8_t> packed(64);
    uint32_t packedLen = uint32_t(packed.size());
    CHECK_EQ(h3::res::zlib::Compress2(packed.data(), &packedLen, packedPlain.data(), 3, 9), 0);
    packed.resize(packedLen);
    h3::res::LodHeader h{{'L', 'O', 'D', 0}, 200, 3, {}};
    h3::res::LodEntry e[3] = {};
    const uint32_t data = uint32_t(sizeof h + sizeof e);
    std::strcpy(e[0].name, "next.def");  // the entries sorted by name (the lookup's binary search)
    e[0].offset = data + uint32_t(shortMask.size());
    e[0].size = uint32_t(next.size());
    std::strcpy(e[1].name, "packed.msk");
    e[1].offset = e[0].offset + e[0].size;
    e[1].size = 3;
    e[1].packedSize = packedLen;
    std::strcpy(e[2].name, "short.msk");
    e[2].offset = data;
    e[2].size = uint32_t(shortMask.size());
    const std::string path =
        (std::filesystem::temp_directory_path() / test::TempName("h3_lod_short_msk.lod")).string();
    {
        std::FILE* f = std::fopen(path.c_str(), "wb");
        CHECK(f != nullptr);
        if (!f) return;
        std::fwrite(&h, sizeof h, 1, f);
        std::fwrite(e, sizeof e, 1, f);
        std::fwrite(shortMask.data(), 1, shortMask.size(), f);
        std::fwrite(next.data(), 1, next.size(), f);
        std::fwrite(packed.data(), 1, packed.size(), f);
        std::fclose(f);
    }
    {
        LodArchive lod;
        CHECK(lod.Open(path));
        std::vector<uint8_t> m;
        CHECK(lod.ReadStream(lod.FindIndex("short.msk"), 14, m));
        CHECK_EQ(m.size(), size_t(14));
        if (m.size() == 14) {
            CHECK(std::memcmp(m.data(), shortMask.data(), 5) == 0);
            CHECK(std::memcmp(m.data() + 5, next.data(), 9) == 0);  // the next entry's first bytes
        }
        CHECK(lod.ReadStream(lod.FindIndex("next.def"), 14, m));  // a full entry: its own bytes
        CHECK(m.size() == 14 && std::memcmp(m.data(), next.data(), 14) == 0);
        CHECK(!lod.ReadStream(lod.FindIndex("packed.msk"), 14, m));  // memcpy past the inflated buffer
        CHECK(lod.ReadStream(lod.FindIndex("packed.msk"), 3, m) && m == packedPlain);
        CHECK(!lod.ReadStream(lod.FindIndex("next.def"), 64, m));  // past the file's end
    }
    std::remove(path.c_str());
}
