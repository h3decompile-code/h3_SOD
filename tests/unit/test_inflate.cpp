#include <cstring>
#include <vector>

#include "h3/res/inflate.h"
#include "test.h"

using h3::res::InflateStatus;
using h3::res::Uncompress;

namespace {
// zlib.compress(b"hello", 6): fixed Huffman code
const uint8_t kHello[] = {0x78, 0x9c, 0xcb, 0x48, 0xcd, 0xc9, 0xc9, 0x07, 0x00, 0x06, 0x2c, 0x02, 0x15};
// zlib.compress(b"Heroes of Might and Magic III", 0): uncompressed (stored) block
const uint8_t kStored[] = {0x78, 0x01, 0x01, 0x1d, 0x00, 0xe2, 0xff, 0x48, 0x65, 0x72, 0x6f, 0x65, 0x73, 0x20, 0x6f,
                           0x66, 0x20, 0x4d, 0x69, 0x67, 0x68, 0x74, 0x20, 0x61, 0x6e, 0x64, 0x20, 0x4d, 0x61, 0x67,
                           0x69, 0x63, 0x20, 0x49, 0x49, 0x49, 0x98, 0x50, 0x09, 0xc4};
}  // namespace

TEST(Inflate_Fixed) {
    uint8_t out[16];
    size_t len = sizeof(out);
    CHECK(Uncompress(out, &len, kHello, sizeof(kHello)) == InflateStatus::Ok);
    CHECK_EQ(len, size_t(5));
    CHECK(std::memcmp(out, "hello", 5) == 0);
}

TEST(Inflate_Stored) {
    uint8_t out[64];
    size_t len = sizeof(out);
    CHECK(Uncompress(out, &len, kStored, sizeof(kStored)) == InflateStatus::Ok);
    CHECK_EQ(len, size_t(29));
    CHECK(std::memcmp(out, "Heroes of Might and Magic III", 29) == 0);
}

TEST(Inflate_Errors) {
    uint8_t out[16];
    size_t len = 4;  // not enough space
    CHECK(Uncompress(out, &len, kHello, sizeof(kHello)) == InflateStatus::BufError);
    len = sizeof(out);  // truncated input
    CHECK(Uncompress(out, &len, kHello, sizeof(kHello) - 3) == InflateStatus::BufError);
    std::vector<uint8_t> bad(kHello, kHello + sizeof(kHello));
    bad.back() ^= 1;  // corrupted Adler-32
    len = sizeof(out);
    CHECK(Uncompress(out, &len, bad.data(), bad.size()) == InflateStatus::DataError);
    bad.assign(kHello, kHello + sizeof(kHello));
    bad[1] ^= 1;  // wrong header checksum
    len = sizeof(out);
    CHECK(Uncompress(out, &len, bad.data(), bad.size()) == InflateStatus::DataError);
}
