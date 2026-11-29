// Text resource diff tests: H3TextFile (constructor 0x5bc000) and H3TextTable (0x5bc2d0).
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/lod.h"
#include "h3/res/text.h"
#include "test.h"

using h3::res::LodArchive;
using h3::res::TextFile;
using h3::res::TextTable;

namespace {

using Lines = std::vector<std::string>;
using Table = std::vector<std::vector<std::string>>;

// Original objects live in our buffer; strings/vectors are in the image's heap, freed by the original's destructor.
Lines RefTextFile(const std::vector<uint8_t>& data) {
    alignas(4) uint8_t obj[0x30] = {};
    ref::CallThis<void*>(ref::addr::kTextFileCtor, static_cast<void*>(obj), "test.txt", static_cast<uint32_t>(data.size()),
                         static_cast<const void*>(data.data()));
    Lines out;
    char** b; char** e;
    std::memcpy(&b, obj + 0x20, 4);
    std::memcpy(&e, obj + 0x24, 4);
    for (char** p = b; p != e; ++p) out.emplace_back(*p);
    ref::CallThis<void>(ref::addr::kTextFileDtor, static_cast<void*>(obj));
    return out;
}

Table RefTextTable(const std::vector<uint8_t>& data) {
    alignas(4) uint8_t obj[0x34] = {};
    ref::CallThis<void*>(ref::addr::kTextTableCtor, static_cast<void*>(obj), "test.txt", static_cast<uint32_t>(data.size()),
                         static_cast<const void*>(data.data()));
    Table out;
    uint8_t** b; uint8_t** e;
    std::memcpy(&b, obj + 0x20, 4);
    std::memcpy(&e, obj + 0x24, 4);
    for (uint8_t** r = b; r != e; ++r) {
        out.emplace_back();
        char** cb; char** ce;  // H3Vector<char*>: +4 begin, +8 end
        std::memcpy(&cb, *r + 4, 4);
        std::memcpy(&ce, *r + 8, 4);
        for (char** c = cb; c != ce; ++c) out.back().emplace_back(*c);
    }
    ref::CallThis<void>(ref::addr::kTextTableDtor, static_cast<void*>(obj));
    return out;
}

Lines MineTextFile(const std::vector<uint8_t>& data) {
    TextFile f;
    f.Parse(data.data(), data.size());
    Lines out;
    for (size_t i = 0; i < f.Count(); ++i) out.emplace_back(f.Line(i));
    return out;
}

Table MineTextTable(const std::vector<uint8_t>& data) {
    TextTable t;
    t.Parse(data.data(), data.size());
    Table out(t.Rows());
    for (size_t r = 0; r < t.Rows(); ++r)
        for (size_t c = 0; c < t.Columns(r); ++c) out[r].emplace_back(t.Cell(r, c));
    return out;
}

int Compare(const std::vector<uint8_t>& data, const std::string& what) {
    int bad = 0;
    if (MineTextFile(data) != RefTextFile(data)) { ++bad; test::Fail(__FILE__, __LINE__, "H3TextFile: " + what); }
    if (MineTextTable(data) != RefTextTable(data)) { ++bad; test::Fail(__FILE__, __LINE__, "H3TextTable: " + what); }
    return bad;
}

}  // namespace

TEST(Diff_Text_LodFiles) {
    LodArchive lod;
    if (!lod.Open(test::OriginalDir() + "/Data/H3bitmap.lod")) SKIP("no H3bitmap.lod");
    std::vector<uint8_t> data;
    int files = 0, bad = 0;
    for (int i = 0; i < int(lod.Entries().size()); ++i) {
        const char* name = lod.Entries()[i].name;
        const char* dot = std::strrchr(name, '.');
        if (!dot || _stricmp(dot, ".txt") != 0 || !lod.Read(i, data)) continue;
        ++files;
        if (bad < 10) bad += Compare(data, name);
    }
    std::printf("  compared %d TXT (each as H3TextFile and as H3TextTable)\n", files);
    CHECK(files > 0);
    CHECK_EQ(bad, 0);
}

TEST(Diff_Text_Random) {
    // Well-formed files: every line ends with "\r\n" (see text.h: otherwise the original reads past the buffer).
    static const char* const tokens[] = {"a", "Zz", " ", "\t", "\"", "\"\"", "\"\"\"", "x y", "\xc0\xff", "1", "\t\t"};
    std::mt19937 rng(4242);
    int bad = 0;
    for (int n = 0; n < 3000 && bad < 10; ++n) {
        std::string s;
        int lines = 1 + rng() % 12;
        for (int l = 0; l < lines; ++l) {
            int k = rng() % 7;
            for (int t = 0; t < k; ++t) s += tokens[rng() % (sizeof(tokens) / sizeof(tokens[0]))];
            s += "\r\n";
        }
        s += "end\r\n";  // the last line has no leading quote, otherwise a "runaway" line reads past the buffer
        std::vector<uint8_t> data(s.begin(), s.end());
        bad += Compare(data, "case " + std::to_string(n));
    }
    // No line end at all (an empty file, or text without CR): no lines, the constructors stop before the parse (a
    // file whose last line lacks its CR reads past the buffer in the original, see above).
    for (int n = 0; n < 200 && bad < 10; ++n) {
        std::string s;
        const int len = n == 0 ? 0 : int(rng() % 40);
        for (int i = 0; i < len; ++i) {
            char c = tokens[rng() % (sizeof(tokens) / sizeof(tokens[0]))][0];
            if (rng() % 5 == 0) c = '\n';
            s += c;
        }
        std::vector<uint8_t> data(s.begin(), s.end());
        bad += Compare(data, "no CR " + std::to_string(n));
    }
    CHECK_EQ(bad, 0);
}
