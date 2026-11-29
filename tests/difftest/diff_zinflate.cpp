// zlib 1.1.3's inflate (h3/res/zinflate) against the image's: streams of random payloads deflated at every level,
// zlib-wrapped or raw, damaged (cut, a byte changed, a run of random bytes, a wrong Adler-32, bytes after the end) and
// fed in random input and output pieces (Z_NO_FLUSH, Z_SYNC_FLUSH or Z_FINISH per call). Compared after every call:
// the return code, avail_in / avail_out, total_in / total_out, the output bytes and the Adler-32. Then uncompress over
// the same zlib streams with an exact, a short and a large buffer, and the fixed codes' tables against the image's.
#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/deflate.h"
#include "h3/res/zinflate.h"
#include "test.h"

namespace {
namespace zi {
constexpr uint32_t kInflateInit2 = 0x605cb0;  // fastcall(z, windowBits, version, stream_size) -> int
constexpr uint32_t kInflate = 0x605df0;       // fastcall(z, flush) -> int
constexpr uint32_t kInflateEnd = 0x605c70;    // fastcall(z) -> int
constexpr uint32_t kUncompress = 0x606be0;    // fastcall(dest, destLen*, source, sourceLen) -> int
constexpr uint32_t kFixedTl = 0x68d9a0, kFixedTd = 0x68e9a0;  // inffixed.h's fixed_tl[512], fixed_td[32]
}  // namespace zi

// zlib 1.1.3's z_stream as the image lays it out (56 bytes).
struct ImageZStream {
    const uint8_t* next_in;
    uint32_t avail_in, total_in;
    uint8_t* next_out;
    uint32_t avail_out, total_out;
    const char* msg;
    void* state;
    void* zalloc;
    void* zfree;
    void* opaque;
    int32_t data_type;
    uint32_t adler, reserved;
};
static_assert(sizeof(ImageZStream) == 56, "z_stream");

std::string S(long long v) { return std::to_string(v); }

}  // namespace

TEST(Diff_ZlibInflate_Stream) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    namespace zl = h3::res::zlib;
    CHECK(std::memcmp(zl::FixedLiteralTable(), reinterpret_cast<const void*>(uintptr_t(zi::kFixedTl)), 512 * 8) == 0);
    CHECK(std::memcmp(zl::FixedDistanceTable(), reinterpret_cast<const void*>(uintptr_t(zi::kFixedTd)), 32 * 8) == 0);
    std::mt19937 rng(1113);
    std::vector<uint8_t> outImage(1u << 18), outOurs(1u << 18);
    int streams = 0, calls = 0, dataErrors = 0, ends = 0, bad = 0, uncompressed = 0, memErrors = 0;
    for (int it = 0; it < test::Cases(3000) && bad < 6; ++it) {
        const size_t n = rng() % 4 == 0 ? rng() % 64 : rng() % 6 == 0 ? 40000 + rng() % 30000 : rng() % 6000;
        std::vector<uint8_t> payload(n);
        const int kind = int(rng() % 3);
        for (size_t i = 0; i < n; ++i)
            payload[i] = uint8_t(kind == 0 ? rng() : kind == 1 ? 'a' + rng() % 3 : (i / 7 + rng() % 2) & 0xff);
        std::vector<uint8_t> z(n + n / 100 + 64);
        uint32_t zlen = uint32_t(z.size());
        if (zl::Compress2(z.data(), &zlen, payload.data(), uint32_t(n), int(rng() % 10)) != 0) continue;
        z.resize(zlen);
        const bool raw = rng() % 2 == 0;
        if (raw) z = std::vector<uint8_t>(z.begin() + 2, z.end() - 4);
        const int damage = int(rng() % 6);
        if (damage == 1 && !z.empty()) {
            z.resize(rng() % z.size());
        } else if (damage == 2 && !z.empty()) {
            for (int k = 0, m = 1 + int(rng() % 3); k < m; ++k) z[rng() % z.size()] ^= uint8_t(1 + rng() % 255);
        } else if (damage == 3 && z.size() > 4) {
            const size_t at = rng() % z.size(), len = std::min(z.size() - at, size_t(1 + rng() % 40));
            for (size_t k = 0; k < len; ++k) z[at + k] = uint8_t(rng());
        } else if (damage == 4 && !raw && z.size() > 4) {
            z[z.size() - 1 - rng() % 4] ^= 0x10;  // the Adler-32
        } else if (damage == 5) {
            for (int k = 0, m = 1 + int(rng() % 600); k < m; ++k) z.push_back(uint8_t(rng()));  // after the end
        }
        if (z.empty()) z.push_back(0);
        ++streams;
        const int wbits = raw ? -15 : (rng() % 8 == 0 ? 8 + int(rng() % 8) : 15);
        ImageZStream is{};
        is.next_in = z.data();
        is.next_out = outImage.data();
        const int ri = ref::CallFast<int>(zi::kInflateInit2, &is, wbits, "1.1.3", int(sizeof(ImageZStream)));
        zl::InflateStream os;
        os.next_in = z.data();
        os.next_out = outOurs.data();
        const int ro = zl::InflateInit2(&os, wbits);
        std::string d;
        if (ri != ro) d += "init " + S(ri) + "/" + S(ro) + " ";
        size_t inPos = 0, outPos = 0;
        for (int c = 0; c < 400 && d.empty() && ri == 0; ++c) {
            const uint32_t ain = uint32_t(std::min(z.size() - inPos, size_t(rng() % 3 == 0 ? rng() % 16 : rng() % 3000)));
            const uint32_t aout =
                uint32_t(std::min(outImage.size() - outPos, size_t(rng() % 3 == 0 ? 1 + rng() % 8 : rng() % 5000)));
            const int flush = rng() % 3 == 0 ? zl::kFinish : rng() % 2 ? zl::kSyncFlush : zl::kNoFlush;
            is.next_in = z.data() + inPos;
            is.avail_in = ain;
            is.next_out = outImage.data() + outPos;
            is.avail_out = aout;
            os.next_in = z.data() + inPos;
            os.avail_in = ain;
            os.next_out = outOurs.data() + outPos;
            os.avail_out = aout;
            const int a = ref::CallFast<int>(zi::kInflate, &is, flush);
            const int b = zl::Inflate(&os, flush);
            ++calls;
            if (a != b || is.avail_in != os.avail_in || is.avail_out != os.avail_out || is.total_in != os.total_in ||
                is.total_out != os.total_out || is.adler != os.adler)
                d += "call " + S(c) + ": ret " + S(a) + "/" + S(b) + " in " + S(is.avail_in) + "/" + S(os.avail_in) +
                     " out " + S(is.avail_out) + "/" + S(os.avail_out) + " ";
            const size_t got = aout - is.avail_out;
            if (d.empty() && std::memcmp(outImage.data() + outPos, outOurs.data() + outPos, got) != 0) d += "data ";
            inPos += ain - is.avail_in;
            outPos += got;
            if (a == zl::kDataError) ++dataErrors;
            if (a == zl::kStreamEnd) ++ends;
            if (a == zl::kMemError || b == zl::kMemError) ++memErrors;
            if (a == zl::kDataError || a == zl::kStreamEnd || a == zl::kStreamError) break;
            if (inPos == z.size() && a == zl::kBufError && rng() % 2) break;
        }
        if (ri == 0) ref::CallFast<int>(zi::kInflateEnd, &is);
        if (ro == 0) zl::InflateEnd(&os);
        if (!raw && d.empty()) {
            const uint32_t caps[3] = {uint32_t(n), uint32_t(n / 2), uint32_t(n + 100)};
            for (const uint32_t cap : caps) {
                std::fill(outImage.begin(), outImage.begin() + cap + 1, uint8_t(0xAB));
                std::fill(outOurs.begin(), outOurs.begin() + cap + 1, uint8_t(0xAB));
                uint32_t li = cap, lo = cap;
                const int a = ref::CallFast<int>(zi::kUncompress, outImage.data(), &li, z.data(), uint32_t(z.size()));
                const int b = zl::Uncompress(outOurs.data(), &lo, z.data(), uint32_t(z.size()));
                ++uncompressed;
                if (a != b || li != lo || std::memcmp(outImage.data(), outOurs.data(), cap) != 0)
                    d += "uncompress cap " + S(cap) + ": " + S(a) + "/" + S(b) + " len " + S(li) + "/" + S(lo) + " ";
            }
        }
        if (!d.empty() && bad++ < 6)
            test::Fail(__FILE__, __LINE__, "stream " + S(it) + " (" + (raw ? "raw" : "zlib") + ", damage " + S(damage) +
                                               ", " + S((long long)z.size()) + " bytes): " + d);
    }
    std::printf("  streams %d, calls %d, data errors %d, stream ends %d, uncompress %d, Z_MEM_ERROR %d\n", streams, calls,
                dataErrors, ends, uncompressed, memErrors);
    CHECK(streams > 100);
    CHECK_EQ(bad, 0);
}
