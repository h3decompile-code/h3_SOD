// gzip reading diff test (h3/res/gzip.h) against gzopen/gzread/gzclose of zlib 1.1.3 in the image: all of the test
// maps and saves, and artificial variants (truncations, CRC corruption, concatenation, garbage at the end, header
// fields, non-gzip).
// gzopen takes a path, so each variant is written to a temporary file.
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/gzip.h"
#include "test.h"

using h3::res::GzReader;

namespace {
namespace a {
constexpr ref::Addr kGzOpen = {0x6067e0, 0x605880};   // fastcall(path, mode) -> gzFile
constexpr ref::Addr kGzRead = {0x606cb0, 0x605d50};   // fastcall(file, buf, [len]) -> int
constexpr ref::Addr kGzClose = {0x607080, 0x606120};  // fastcall(file)
}  // namespace a

using Bytes = std::vector<uint8_t>;

Bytes ReadFile(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// Sequence of gzread return values with the same chunk sizes; data — the concatenated bytes read.
struct Trace {
    std::vector<int> rets;
    Bytes data;
    bool operator==(const Trace& o) const { return rets == o.rets && data == o.data; }
};

std::vector<unsigned> Chunks(std::mt19937& rng) {
    std::vector<unsigned> c;
    for (int i = 0; i < test::Cases(4000); ++i) c.push_back(rng() % 4 == 0 ? 1 + rng() % 16 : 1 + rng() % 70000);
    return c;
}

template <class ReadFn>
Trace Run(ReadFn&& read, const std::vector<unsigned>& chunks) {
    Trace t;
    Bytes buf;
    int tail = 0;
    for (unsigned len : chunks) {
        buf.assign(len, 0xCD);
        const int r = read(buf.data(), len);
        t.rets.push_back(r);
        if (r > 0) t.data.insert(t.data.end(), buf.begin(), buf.begin() + r);
        if (r <= 0 && ++tail == 2) break;  // a repeat after the end/error — a check that the state "sticks"
    }
    return t;
}

Trace RefTrace(const std::filesystem::path& p, const std::vector<unsigned>& chunks) {
    const std::string s = p.string();
    void* f = ref::CallFast<void*>(a::kGzOpen, s.c_str(), "rb");
    if (!f) return Trace{{-100}, {}};
    Trace t = Run([&](void* b, unsigned n) { return ref::CallFast<int>(a::kGzRead, f, b, n); }, chunks);
    ref::CallFast<int>(a::kGzClose, f);
    return t;
}

Trace MyTrace(const Bytes& d, const std::vector<unsigned>& chunks) {
    GzReader g;
    g.OpenMemory(d.data(), d.size());
    return Run([&](void* b, unsigned n) { return g.Read(b, n); }, chunks);
}

// Inserts a gzip header field (FEXTRA/FNAME/FCOMMENT/FHCRC) after the 10 bytes of the base header, in the right order.
Bytes WithHeaderFields(const Bytes& gz, int flags) {
    Bytes h(gz.begin(), gz.begin() + 10), body(gz.begin() + 10, gz.end());
    h[3] = uint8_t(h[3] | flags);
    if (flags & 0x04) { const uint8_t x[] = {5, 0, 'a', 'b', 'c', 'd', 'e'}; h.insert(h.end(), x, x + sizeof(x)); }
    if (flags & 0x08) { const char n[] = "map.h3m"; h.insert(h.end(), n, n + sizeof(n)); }
    if (flags & 0x10) { const char c[] = "comment"; h.insert(h.end(), c, c + sizeof(c)); }
    if (flags & 0x02) { h.push_back(0x12); h.push_back(0x34); }
    h.insert(h.end(), body.begin(), body.end());
    return h;
}
}  // namespace

TEST(Diff_Gzip) {
    namespace fs = std::filesystem;
    std::vector<fs::path> files;
    for (const char* dir : {"/Maps", "/Games"}) {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(test::OriginalDir() + dir, ec))
            if (e.is_regular_file() && e.file_size() < (32u << 20)) files.push_back(e.path());
    }
    if (files.empty()) SKIP("no maps or saves");
    const fs::path tmp = fs::temp_directory_path() / (test::TempName("h3_difftest_gz") + ".bin");
    std::mt19937 rng(71);
    int compared = 0, bad = 0, gzipped = 0;
    auto check = [&](const Bytes& d, const std::string& what, std::vector<unsigned> chunks = {}) {
        { std::ofstream(tmp, std::ios::binary).write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size())); }
        if (chunks.empty()) chunks = Chunks(rng);
        const Trace theirs = RefTrace(tmp, chunks), ours = MyTrace(d, chunks);
        ++compared;
        auto tail = [](const std::vector<int>& r) {
            std::string s;
            for (size_t i = r.size() > 3 ? r.size() - 3 : 0; i < r.size(); ++i) s += " " + std::to_string(r[i]);
            return s;
        };
        if (!(theirs == ours) && bad++ < 5)
            test::Fail(__FILE__, __LINE__, what + ": calls " + std::to_string(theirs.rets.size()) + "/" + std::to_string(ours.rets.size()) +
                                               ", bytes " + std::to_string(theirs.data.size()) + "/" + std::to_string(ours.data.size()) +
                                               ", end:" + tail(theirs.rets) + " /" + tail(ours.rets));
    };
    Bytes firstGz;
    for (const fs::path& f : files) {
        const Bytes d = ReadFile(f);
        const bool gz = d.size() > 18 && d[0] == 0x1f && d[1] == 0x8b;
        if (gz) { ++gzipped; if (firstGz.empty()) firstGz = d; }
        check(d, f.filename().string());
    }
    if (!firstGz.empty()) {
        const Bytes& g = firstGz;
        auto cut = [&](size_t n) { return Bytes(g.begin(), g.begin() + long(n)); };
        check(cut(5), "truncated in header");
        check(cut(10), "header only");
        check(cut(g.size() / 2), "truncated in stream");
        check(cut(g.size() - 6), "truncated in CRC");
        check(cut(g.size() - 2), "truncated in ISIZE");
        Bytes bad1 = g; bad1[g.size() - 8] ^= 0x5a; check(bad1, "corrupted CRC");
        Bytes bad2 = g; bad2[g.size() - 2] ^= 0x5a; check(bad2, "corrupted ISIZE (not checked)");
        Bytes cat = g; cat.insert(cat.end(), g.begin(), g.end()); check(cat, "two members");
        Bytes junk = g; for (int i = 0; i < 37; ++i) junk.push_back(uint8_t(rng())); check(junk, "garbage at the end");
        Bytes one = g; one.push_back(0x1f); check(one, "single byte 1f at the end");
        for (int fl : {0x02, 0x04, 0x08, 0x10, 0x1e}) check(WithHeaderFields(g, fl), "flags " + std::to_string(fl));
        Bytes res = g; res[3] |= 0x20; check(res, "reserved flag");
        Bytes meth = g; meth[2] = 7; check(meth, "method 7");
        // Cuts anywhere and damaged deflate data (a changed byte, a run of random bytes): how far zlib's inflate gets
        // and where it reports the error (its window runs ahead of the output) - h3/res/zinflate.
        for (int k = 0; k < test::Cases(40); ++k) {
            check(cut(10 + rng() % (g.size() - 10)), "cut " + std::to_string(k));
            Bytes flip = g;
            for (int m = 0, e = 1 + int(rng() % 3); m < e; ++m) flip[10 + rng() % (g.size() - 18)] ^= uint8_t(1 + rng() % 255);
            check(flip, "changed bytes " + std::to_string(k));
            Bytes run = g;
            const size_t at = 10 + rng() % (g.size() - 18);
            for (size_t m = at; m < std::min(g.size() - 8, at + 1 + rng() % 64); ++m) run[m] = uint8_t(rng());
            check(run, "random run " + std::to_string(k));
        }
        // Exact boundary: the first chunk exactly equals the member's decompressed data — the end is handled in the
        // next call.
        GzReader probe;
        probe.OpenMemory(g.data(), g.size());
        const unsigned exact = unsigned(probe.Data().size());
        const std::vector<unsigned> exactChunks = {exact, 100, 100, 100};
        check(g, "exact boundary", exactChunks);
        check(bad1, "exact boundary, corrupted CRC", exactChunks);
        check(one, "exact boundary, 1f at the end", exactChunks);
        check(junk, "exact boundary, garbage at the end", exactChunks);
        check(cat, "exact boundary, two members", exactChunks);
    }
    check(Bytes{'p', 'l', 'a', 'i', 'n', ' ', 't', 'e', 'x', 't'}, "not gzip");
    check(Bytes{}, "empty file");
    check(Bytes{0x1f}, "single byte 1f");
    std::filesystem::remove(tmp);
    std::printf("  compared %d files (%zu real, of them gzip %d)\n", compared, files.size(), gzipped);
    CHECK_EQ(bad, 0);
}
