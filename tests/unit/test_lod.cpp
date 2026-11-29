#include <cctype>
#include <cstring>
#include <string>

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
