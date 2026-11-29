#include <cstring>
#include <string>

#include "h3/res/text.h"
#include "test.h"

using h3::res::TextFile;
using h3::res::TextTable;

namespace {
const uint8_t* U(const char* s) { return reinterpret_cast<const uint8_t*>(s); }
}  // namespace

TEST(TextFile_Lines) {
    const char* src = "first\r\n\"quoted\"\r\ntabs\t\t\r\n\r\nsay \"\"hi\"\"\r\n";
    TextFile f;
    f.Parse(U(src), std::strlen(src));
    CHECK_EQ(f.Count(), size_t(5));
    CHECK(std::string(f.Line(0)) == "first");
    CHECK(std::string(f.Line(1)) == "quoted");      // surrounding quotes are stripped
    CHECK(std::string(f.Line(2)) == "tabs");        // trailing tabs are trimmed
    CHECK(std::string(f.Line(3)).empty());
    CHECK(std::string(f.Line(4)) == "say \"hi\"");  // "" -> "
}

TEST(TextFile_QuoteRunsCollapse) {
    const char* src = "a\"\"\"b\r\n";  // three quotes in a row collapse into one (unlike CSV)
    TextFile f;
    f.Parse(U(src), std::strlen(src));
    CHECK_EQ(f.Count(), size_t(1));
    CHECK(std::string(f.Line(0)) == "a\"b");
}

TEST(TextTable_Cells) {
    const char* src = "Name\tCost\t\r\n\"Pike, man\"\t10\tx\r\n";
    TextTable t;
    t.Parse(U(src), std::strlen(src));
    CHECK_EQ(t.Rows(), size_t(2));
    CHECK_EQ(t.Columns(0), size_t(3));  // a trailing tab gives an empty cell
    CHECK(std::string(t.Cell(0, 0)) == "Name");
    CHECK(std::string(t.Cell(0, 2)).empty());
    CHECK_EQ(t.Columns(1), size_t(3));
    CHECK(std::string(t.Cell(1, 0)) == "Pike, man");
    CHECK(std::string(t.Cell(1, 1)) == "10");
}
