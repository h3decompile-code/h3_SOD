// TGzInflateBuf (h3/campaign/gz_inflate_buf): the raw mode, the gzip header's refusals and the source position after
// the destructor (Diff_GzInflateBuf_Malformed compares them with the image over thousands of malformed members).
#include <cstring>
#include <vector>

#include "h3/campaign/gz_inflate_buf.h"
#include "test.h"

using h3::campaign::GzInflateBuf;

namespace {

// A gzip member of "hello" in one stored deflate block, the trailer's CRC and size left zero (never checked).
std::vector<uint8_t> HelloMember() {
    const uint8_t m[] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 0x0b,               // header, no flags
                         0x01, 0x05, 0x00, 0xfa, 0xff, 'h', 'e', 'l', 'l', 'o',  // stored final block
                         0, 0, 0, 0, 0, 0, 0, 0};                             // trailer
    return std::vector<uint8_t>(m, m + sizeof m);
}

}  // namespace

TEST(GzInflateBuf_Raw) {
    std::vector<uint8_t> src(1500);
    for (size_t i = 0; i < src.size(); ++i) src[i] = uint8_t(i * 7 + 3);
    src[0] = 4;  // a campaign version: no gzip magic
    {
        GzInflateBuf b(src.data(), src.size());
        CHECK(!b.Gzip());
        std::vector<uint8_t> got(700);
        CHECK_EQ(b.Read(got.data(), 700), 700);
        CHECK(std::memcmp(got.data(), src.data(), 700) == 0);
        CHECK(b.SourcePosition() == size_t(700));  // the unread rest of the window is sought back
        got.assign(900, 0);
        CHECK_EQ(b.Read(got.data(), 900), 800);  // the source ends
        CHECK(std::memcmp(got.data(), src.data() + 700, 800) == 0);
        CHECK(b.SourcePosition() == size_t(1500));
        CHECK_EQ(b.Read(got.data(), 10), 0);
    }
    {
        GzInflateBuf b(src.data(), 0);  // an empty source: magic -1, nothing put back
        uint8_t c = 0;
        CHECK(!b.Gzip() && b.Read(&c, 1) == 0 && b.SourcePosition() == size_t(0));
    }
    {
        const uint8_t one[] = {0x1f};  // the source ends after the first magic byte: it is put back
        GzInflateBuf b(one, 1);
        uint8_t c = 0;
        CHECK(!b.Gzip() && b.Read(&c, 1) == 1 && c == 0x1f);
    }
    {
        const uint8_t two[] = {0x1f, 0x00, 0x42};  // a wrong second byte: both put back
        GzInflateBuf b(two, 3);
        uint8_t c[3] = {};
        CHECK(!b.Gzip() && b.Read(c, 3) == 3 && c[0] == 0x1f && c[1] == 0 && c[2] == 0x42);
    }
}

TEST(GzInflateBuf_Gzip) {
    {
        const std::vector<uint8_t> m = HelloMember();
        GzInflateBuf b(m.data(), m.size());
        char got[8] = {};
        CHECK(b.Gzip());
        CHECK_EQ(b.Read(got, 5), 5);
        CHECK(std::memcmp(got, "hello", 5) == 0);
        CHECK(b.SourcePosition() == m.size());  // the trailer was read at the stream end
        CHECK_EQ(b.Read(got, 1), 0);           // the source ended right after it: EOF
        CHECK(!b.Refused());
    }
    {
        std::vector<uint8_t> m = HelloMember();
        m.push_back(0x55);  // input left after the trailer: the next underflow never ends
        GzInflateBuf b(m.data(), m.size());
        char got[8] = {};
        CHECK_EQ(b.Read(got, 5), 5);
        CHECK(b.SourcePosition() == m.size() - 1);
        CHECK_EQ(b.Read(got, 1), 0);
        CHECK(b.Refused());
    }
    {
        std::vector<uint8_t> m = HelloMember();
        m[2] = 7;  // not Z_DEFLATED: TDataError
        GzInflateBuf b(m.data(), m.size());
        CHECK(b.Refused());
    }
    {
        std::vector<uint8_t> m = HelloMember();
        m[3] = 0x20;  // a reserved flag bit: TDataError
        GzInflateBuf b(m.data(), m.size());
        CHECK(b.Refused());
    }
    {
        std::vector<uint8_t> m = HelloMember();
        m.resize(m.size() - 3);  // the source ends inside the trailer: TDataError at the stream end
        GzInflateBuf b(m.data(), m.size());
        char got[8] = {};
        CHECK_EQ(b.Read(got, 5), 0);
        CHECK(b.Refused());
    }
    {
        // FEXTRA (2 bytes), FNAME, FCOMMENT, FHCRC skipped.
        std::vector<uint8_t> m = HelloMember();
        const uint8_t extra[] = {2, 0, 'x', 'y', 'n', 0, 'c', 0, 0x12, 0x34};
        m[3] = 0x1e;
        m.insert(m.begin() + 10, extra, extra + sizeof extra);
        GzInflateBuf b(m.data(), m.size());
        char got[8] = {};
        CHECK_EQ(b.Read(got, 5), 5);
        CHECK(std::memcmp(got, "hello", 5) == 0);
        CHECK(b.SourcePosition() == m.size());
    }
}
