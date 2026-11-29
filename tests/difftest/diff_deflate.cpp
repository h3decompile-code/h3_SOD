// Diff tests of the compression side of zlib 1.1.3 (h3/res/deflate.h, h3/res/gzip_writer.h) against the image:
//   Diff_Deflate_Tables    - configuration_table and the trees.h tables in .rdata vs ours;
//   Diff_Deflate_Checksums - adler32 and crc32 on random buffers;
//   Diff_Deflate_Params    - deflateInit2_ parameter checks, error returns of deflate/deflateEnd, deflateReset;
//   Diff_Deflate_Streams   - deflate call by call (levels 0..9, the three strategies, windowBits 9..15 with and without
//                            the zlib wrapper, memLevel 1..9, every flush value, odd input/output chunking) on
//                            synthetic data: return code, stream fields and output bytes after every call;
//   Diff_Deflate_Compress2 - compress2, also with a too small destination;
//   Diff_Deflate_RealData  - LOD entries, maps and saved games through deflate with the game's parameters;
//   Diff_GzWrite           - gzopen/gzwrite/gzclose to a temporary file vs GzWriter (game modes and others);
//   Diff_GzWrite_Saves     - the test saved games decompressed and written again with "wb6+": the image vs ours,
//                            and ours vs the original file.
// Our outputs are also decompressed with our inflate (round trip).
// H3_DEFLATE_ALL=1 (or H3_FULL=1) runs Diff_GzWrite_Saves on every save (otherwise on a sample) and Diff_Deflate_RealData on every LOD
// entry.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <process.h>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/deflate.h"
#include "h3/res/gzip.h"
#include "h3/res/gzip_writer.h"
#include "h3/res/inflate.h"
#include "h3/res/lod.h"
#include "test.h"

namespace zlib = h3::res::zlib;
using h3::res::GzReader;
using h3::res::GzWriter;

namespace {
namespace a {
// int __fastcall deflateInit2_(z_stream*, level, [method, windowBits, memLevel, strategy, const char* version,
// int stream_size])
constexpr ref::Addr kDeflateInit2 = {0x604e10, 0x603eb0};
constexpr ref::Addr kDeflateReset = {0x605010, 0x6040b0};  // int __fastcall (z_stream*)
constexpr ref::Addr kDeflate = {0x605080, 0x604120};       // int __fastcall (z_stream*, int flush)
constexpr ref::Addr kDeflateEnd = {0x6053d0, 0x604470};    // int __fastcall (z_stream*)
constexpr ref::Addr kDeflateStored = {0x605500, 0x6045a0};  // the compress functions of configuration_table
constexpr ref::Addr kDeflateFast = {0x6057e0, 0x604880};
constexpr ref::Addr kDeflateSlow = {0x605c80, 0x604d20};
constexpr ref::Addr kCompress2 = {0x607100, 0x6061a0};  // int __fastcall (dest, uLong* destLen, [source, sourceLen, level])
constexpr ref::Addr kAdler32 = {0x607260, 0x606300};    // uLong __fastcall (adler, buf, [len])
constexpr ref::Addr kCrc32 = {0x6060b0, 0x605150};      // uLong __fastcall (crc, buf, [len])
constexpr ref::Addr kGzOpen = {0x6067e0, 0x605880};     // gzFile __fastcall (path, mode)
constexpr ref::Addr kGzWrite = {0x606ef0, 0x605f90};    // int __fastcall (file, buf, [len])
constexpr ref::Addr kGzClose = {0x607080, 0x606120};    // int __fastcall (file)
// .rdata of deflate.c / trees.c / crc32.c
constexpr ref::Addr kConfigTable = {0x644498, 0x643470};  // config[10]: ush good, lazy, nice, chain; func
constexpr ref::Addr kExtraLbits = {0x644914, 0x6438ec};   // int[29]
constexpr ref::Addr kExtraDbits = {0x644988, 0x643960};   // int[30]
constexpr ref::Addr kExtraBlbits = {0x644a00, 0x6439d8};  // int[19]
constexpr ref::Addr kBlOrder = {0x644a4c, 0x643a24};      // uch[19]
constexpr ref::Addr kStaticLtree = {0x644a60, 0x643a38};  // ct_data[288]
constexpr ref::Addr kStaticDtree = {0x644ee0, 0x643eb8};  // ct_data[30]
constexpr ref::Addr kDistCode = {0x644f58, 0x643f30};     // uch[512]
constexpr ref::Addr kLengthCode = {0x645158, 0x644130};   // uch[256]
constexpr ref::Addr kBaseLength = {0x645258, 0x644230};   // int[29]
constexpr ref::Addr kBaseDist = {0x6452cc, 0x6442a4};     // int[30]
}  // namespace a

using Bytes = std::vector<uint8_t>;

// z_stream of 1.1.3 (0x38 bytes).
struct RefZStream {
    const uint8_t* next_in;
    unsigned avail_in;
    uint32_t total_in;
    uint8_t* next_out;
    unsigned avail_out;
    uint32_t total_out;
    const char* msg;
    void* state;
    void* zalloc;
    void* zfree;
    void* opaque;
    int data_type;
    uint32_t adler;
    uint32_t reserved;
};
static_assert(sizeof(RefZStream) == 0x38, "z_stream");

const char kVersion[] = "1.1.3";

int RefInit2(RefZStream* s, int level, int method, int wbits, int memLevel, int strategy) {
    return ref::CallFast<int>(a::kDeflateInit2, s, level, method, wbits, memLevel, strategy, kVersion,
                              int(sizeof(RefZStream)));
}
int RefDeflate(RefZStream* s, int flush) { return ref::CallFast<int>(a::kDeflate, s, flush); }
int RefEnd(RefZStream* s) { return ref::CallFast<int>(a::kDeflateEnd, s); }
int RefReset(RefZStream* s) { return ref::CallFast<int>(a::kDeflateReset, s); }

Bytes ReadFile(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

std::string Msg(const char* m) { return m ? std::string("\"") + m + "\"" : "null"; }

// A temporary file of this process (several test runs may share %TEMP%).
std::filesystem::path TempPath(const char* what) {
    return std::filesystem::temp_directory_path() /
           ("h3_difftest_gzw_" + std::string(what) + "_" + std::to_string(_getpid()) + ".bin");
}

bool EnvAll() {
    const char* e = std::getenv("H3_DEFLATE_ALL");
    return test::Full() || (e && *e && *e != '0');
}

// ---- synthetic data -----------------------------------------------------------------------------------------------

Bytes Random(std::mt19937& rng, size_t n) {
    Bytes b(n);
    for (auto& x : b) x = uint8_t(rng());
    return b;
}

Bytes Text(std::mt19937& rng, size_t n) {
    static const char* words[] = {"the", "hero", "castle", "dragon", "of", "and", "gold", "army", "to", "magic",
                                  "might", "week", "day", "creature", "town", "\r\n", "  ", "Heroes", "III", "a"};
    Bytes b;
    while (b.size() < n) {
        const char* w = words[rng() % (sizeof(words) / sizeof(words[0]))];
        b.insert(b.end(), w, w + std::strlen(w));
        b.push_back(rng() % 7 == 0 ? '.' : ' ');
    }
    b.resize(n);
    return b;
}

// Period p with rare mutations: long matches, chains of equal hashes.
Bytes Periodic(std::mt19937& rng, size_t n, size_t p) {
    Bytes unit = Random(rng, p), b(n);
    for (size_t i = 0; i < n; ++i) b[i] = rng() % 997 == 0 ? uint8_t(rng()) : unit[i % p];
    return b;
}

// A random block repeated at distance `dist` with sparse changes: matches near MAX_DIST / TOO_FAR.
Bytes Distant(std::mt19937& rng, size_t n, size_t dist) {
    Bytes b = Random(rng, dist);
    while (b.size() < n) {
        const uint8_t c = b[b.size() - dist];
        b.push_back(rng() % 61 == 0 ? uint8_t(rng()) : c);
    }
    b.resize(n);
    return b;
}

// Low entropy: 4 symbols - many short matches and deep hash chains.
Bytes LowEntropy(std::mt19937& rng, size_t n) {
    Bytes b(n);
    for (auto& x : b) x = uint8_t("ACGT"[rng() % 4]);
    return b;
}

// Runs of literals and copies from random earlier positions (LZ-like).
Bytes Mixed(std::mt19937& rng, size_t n) {
    Bytes b = Random(rng, 64);
    while (b.size() < n) {
        if (rng() % 3 == 0) {
            const size_t len = 1 + rng() % 40;
            for (size_t i = 0; i < len; ++i) b.push_back(uint8_t(rng() % 32));
        } else {
            const size_t len = 3 + rng() % 300;
            const size_t from = b.size() - 1 - rng() % std::min<size_t>(b.size(), rng() % 2 ? 300 : 40000);
            for (size_t i = 0; i < len; ++i) b.push_back(b[from + i]);
        }
    }
    b.resize(n);
    return b;
}

struct Input {
    std::string name;
    Bytes data;
};

std::vector<Input> SyntheticInputs(size_t scale) {
    std::mt19937 rng(20261017);
    std::vector<Input> v;
    v.push_back({"empty", {}});
    v.push_back({"1 byte", {0x5a}});
    v.push_back({"hello", {'h', 'e', 'l', 'l', 'o'}});
    v.push_back({"text", Text(rng, 3000 * scale)});
    v.push_back({"random", Random(rng, 9000 * scale)});
    v.push_back({"zeros", Bytes(20000 * scale, 0)});
    v.push_back({"period 7", Periodic(rng, 8000 * scale, 7)});
    v.push_back({"distant 30000", Distant(rng, 30000 + 6000 * scale, 30000)});
    v.push_back({"distant 4100", Distant(rng, 12000 * scale, 4100)});
    v.push_back({"low entropy", LowEntropy(rng, 6000 * scale)});
    v.push_back({"mixed", Mixed(rng, 15000 * scale)});
    return v;
}

// ---- lockstep driver ----------------------------------------------------------------------------------------------

struct Params {
    int level, windowBits, memLevel, strategy;
};

std::string Describe(const Params& p) {
    return "level " + std::to_string(p.level) + ", wbits " + std::to_string(p.windowBits) + ", mem " +
           std::to_string(p.memLevel) + ", strategy " + std::to_string(p.strategy);
}

// How the caller feeds deflate: sizes of the input chunks handed over when avail_in is 0 (0 - all the rest), sizes of
// the output windows handed over when avail_out is 0, flush values per call while input remains (cycled); after the
// input is exhausted every call is Z_FINISH.
struct Feed {
    std::string name;
    std::vector<unsigned> in, out;
    std::vector<int> flush;
};

Feed SingleShot() { return {"single", {0}, {0}, {zlib::kFinish}}; }

// As gzwrite: input in small pieces, 16 KiB output windows, Z_NO_FLUSH.
Feed GzLike(std::mt19937& rng) {
    Feed f{"gz-like", {}, {16384}, {zlib::kNoFlush}};
    for (int i = 0; i < 997; ++i) f.in.push_back(rng() % 50 == 0 ? 1000 + rng() % 70000 : 1 + rng() % 40);
    return f;
}

// Odd chunks: tiny output windows and every flush value except Z_FINISH in the middle of the input.
Feed Odd(std::mt19937& rng) {
    Feed f{"odd", {}, {}, {}};
    for (int i = 0; i < 997; ++i) f.in.push_back(rng() % 4 == 0 ? 1 + rng() % 3 : 1 + rng() % 5000);
    for (int i = 0; i < test::Cases(1009); ++i) f.out.push_back(rng() % 3 == 0 ? 1 + rng() % 3 : 1 + rng() % 700);
    for (int i = 0; i < test::Cases(1013); ++i) {
        const unsigned r = rng() % 16;
        f.flush.push_back(r < 10 ? zlib::kNoFlush : r < 12 ? zlib::kPartialFlush : r < 14 ? zlib::kSyncFlush : zlib::kFullFlush);
    }
    return f;
}

struct RunResult {
    std::string diff;  // the first difference, empty if none
    Bytes ours;        // our output
    bool ended = false;  // Z_STREAM_END reached
    uint64_t calls = 0;
};

// Both implementations in lockstep on the same input. Every output window is a separate buffer per implementation
// (handed over when avail_out is 0), so the output is compared after every call. resets - after Z_STREAM_END
// deflateReset is called and the input compressed again, this many times (the window and prev keep stale data).
RunResult RunLockstep(const Params& p, const Bytes& input, const Feed& f, int resets = 0) {
    RunResult res;
    RefZStream rs{};
    zlib::Stream ms;
    const int r1 = RefInit2(&rs, p.level, zlib::kDeflated, p.windowBits, p.memLevel, p.strategy);
    const int r2 = zlib::DeflateInit2(&ms, p.level, zlib::kDeflated, p.windowBits, p.memLevel, p.strategy);
    if (r1 != r2) {
        res.diff = "deflateInit2 " + std::to_string(r1) + " vs ours " + std::to_string(r2);
        if (r1 == zlib::kOk) RefEnd(&rs);
        if (r2 == zlib::kOk) zlib::DeflateEnd(&ms);
        return res;
    }
    if (r1 != zlib::kOk) return res;
    std::deque<Bytes> rw, mw;  // output windows (references stay valid on push_back)
    size_t inPos = 0, ii = 0, oi = 0, fi = 0;
    int round = 0;
    uint64_t idle = 0;
    auto fail = [&](const std::string& what) {
        res.diff = what + " (call " + std::to_string(res.calls) + ", round " + std::to_string(round) + ", in " +
                   std::to_string(rs.total_in) + ", out " + std::to_string(rs.total_out) + ")";
    };
    for (;;) {
        if (rs.avail_in == 0 && inPos < input.size()) {
            size_t n = f.in[ii++ % f.in.size()];
            if (n == 0 || n > input.size() - inPos) n = input.size() - inPos;
            rs.next_in = ms.next_in = input.data() + inPos;
            rs.avail_in = ms.avail_in = unsigned(n);
            inPos += n;
        }
        if (rs.avail_out == 0) {
            size_t n = f.out[oi++ % f.out.size()];
            if (n == 0) n = input.size() + input.size() / 8 + 1024;  // enough for the whole stream
            rw.emplace_back(n, uint8_t(0xCD));
            mw.emplace_back(n, uint8_t(0xCD));
            rs.next_out = rw.back().data();
            ms.next_out = mw.back().data();
            rs.avail_out = ms.avail_out = unsigned(n);
        }
        const bool more = inPos < input.size() || rs.avail_in != 0;
        const int flush = more ? f.flush[fi++ % f.flush.size()] : zlib::kFinish;
        const size_t before = size_t(rs.next_out - rw.back().data());
        const uint32_t tin = rs.total_in, tout = rs.total_out;
        const int rr = RefDeflate(&rs, flush);
        const int mr = zlib::Deflate(&ms, flush);
        ++res.calls;
        const size_t after = size_t(rs.next_out - rw.back().data());
        if (rr != mr) { fail("deflate(" + std::to_string(flush) + ") " + std::to_string(rr) + " vs ours " + std::to_string(mr)); break; }
        if (rs.next_in != ms.next_in || rs.avail_in != ms.avail_in || rs.total_in != ms.total_in) { fail("input position"); break; }
        if (after != size_t(ms.next_out - mw.back().data()) || rs.avail_out != ms.avail_out || rs.total_out != ms.total_out) {
            fail("output position " + std::to_string(after) + " vs ours " + std::to_string(ms.next_out - mw.back().data()));
            break;
        }
        if (rs.adler != ms.adler || rs.data_type != ms.data_type) { fail("adler/data_type"); break; }
        if ((rs.msg == nullptr) != (ms.msg == nullptr) || (rs.msg && std::strcmp(rs.msg, ms.msg) != 0)) {
            fail("msg " + Msg(rs.msg) + " vs ours " + Msg(ms.msg));
            break;
        }
        if (after > before && std::memcmp(rw.back().data() + before, mw.back().data() + before, after - before) != 0) {
            size_t k = before;
            while (rw.back()[k] == mw.back()[k]) ++k;
            fail("output byte " + std::to_string(k) + " of the window");
            break;
        }
        if (rr == zlib::kStreamEnd) {
            // A repeated Z_FINISH after the end (Z_STREAM_END again, or Z_BUF_ERROR without room).
            if (rs.avail_out != 0) {
                const int rr2 = RefDeflate(&rs, zlib::kFinish), mr2 = zlib::Deflate(&ms, zlib::kFinish);
                if (rr2 != mr2 || rs.total_out != ms.total_out) { fail("repeated finish"); break; }
            }
            if (round == resets) { res.ended = true; break; }
            ++round;
            const int e1 = RefReset(&rs), e2 = zlib::DeflateReset(&ms);
            if (e1 != e2) { fail("deflateReset"); break; }
            inPos = 0;
            rs.avail_in = ms.avail_in = 0;
            continue;
        }
        if (rr != zlib::kOk && rr != zlib::kBufError) break;  // both reported the same error
        idle = (rs.total_in == tin && rs.total_out == tout) ? idle + 1 : 0;
        if (idle > 64) { fail("no progress"); break; }
    }
    // Our output: the full windows and the written part of the last one (all rounds).
    for (size_t i = 0; i < mw.size(); ++i) {
        const size_t n = i + 1 < mw.size() ? mw[i].size() : size_t(ms.next_out - mw.back().data());
        res.ours.insert(res.ours.end(), mw[i].begin(), mw[i].begin() + long(n));
    }
    const int e1 = RefEnd(&rs), e2 = zlib::DeflateEnd(&ms);
    if (res.diff.empty() && e1 != e2) res.diff = "deflateEnd " + std::to_string(e1) + " vs ours " + std::to_string(e2);
    return res;
}

// Round trip through our inflate: raw deflate (wbits < 0) or the zlib format.
bool RoundTrip(const Bytes& comp, const Bytes& input, bool raw) {
    Bytes out(input.size() + 1);
    size_t len = out.size();
    if (raw) {
        size_t consumed = 0;
        if (h3::res::InflateRaw(out.data(), &len, comp.data(), comp.size(), &consumed) != h3::res::InflateStatus::Ok)
            return false;
    } else {
        if (h3::res::Uncompress(out.data(), &len, comp.data(), comp.size()) != h3::res::InflateStatus::Ok) return false;
    }
    return len == input.size() && std::equal(input.begin(), input.end(), out.begin());
}

// ---- gzip writer --------------------------------------------------------------------------------------------------

struct Write {
    unsigned len;
    bool null;  // gzwrite(NULL, len)
};

struct GzTrace {
    bool opened = false;
    std::vector<int> rets;
    int close = 0;
    Bytes bytes;
    bool operator==(const GzTrace& o) const {
        return opened == o.opened && rets == o.rets && close == o.close && bytes == o.bytes;
    }
};

template <class WriteFn>
void RunWrites(const Bytes& input, const std::vector<Write>& writes, GzTrace& t, WriteFn&& w) {
    size_t pos = 0;
    for (const Write& x : writes) {
        const unsigned n = unsigned(std::min<size_t>(x.len, input.size() - pos));
        t.rets.push_back(w(x.null ? nullptr : input.data() + pos, x.null ? x.len : n));
        if (!x.null) pos += n;
    }
}

GzTrace RefGz(const std::filesystem::path& tmp, const char* mode, const Bytes& input, const std::vector<Write>& writes) {
    GzTrace t;
    std::filesystem::remove(tmp);
    const std::string s = tmp.string();
    void* f = ref::CallFast<void*>(a::kGzOpen, s.c_str(), mode);
    if (!f) return t;
    t.opened = true;
    RunWrites(input, writes, t, [&](const uint8_t* p, unsigned n) { return ref::CallFast<int>(a::kGzWrite, f, p, n); });
    t.close = ref::CallFast<int>(a::kGzClose, f);
    t.bytes = ReadFile(tmp);
    return t;
}

GzTrace MyGz(const std::filesystem::path* tmp, const char* mode, const Bytes& input, const std::vector<Write>& writes) {
    GzTrace t;
    GzWriter g;
    if (tmp) {
        std::filesystem::remove(*tmp);
        t.opened = g.Open(tmp->string(), mode);
    } else {
        t.opened = g.OpenMemory(mode);
    }
    if (!t.opened) return t;
    RunWrites(input, writes, t, [&](const uint8_t* p, unsigned n) { return g.Write(p, n); });
    t.close = g.Close();
    t.bytes = tmp ? ReadFile(*tmp) : g.Data();
    return t;
}

// Writes as the game's savers do: mostly small fields, sometimes big blocks.
std::vector<Write> GameLikeWrites(std::mt19937& rng, size_t total) {
    std::vector<Write> w;
    size_t pos = 0;
    while (pos < total) {
        const unsigned r = rng() % 100;
        const unsigned n = r < 60 ? 1 + rng() % 4 : r < 90 ? 1 + rng() % 64 : r < 99 ? 100 + rng() % 4000 : 20000 + rng() % 100000;
        w.push_back({n, false});
        pos += n;
    }
    return w;
}

std::vector<std::filesystem::path> SaveFiles() {
    namespace fs = std::filesystem;
    std::vector<fs::path> v;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(test::OriginalDir() + "/Games", ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file()) continue;
        std::string ext = it->path().extension().string();
        for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (ext.size() == 4 && ext.compare(0, 3, ".gm") == 0) v.push_back(it->path());
    }
    std::sort(v.begin(), v.end());
    return v;
}

// The game's saves store the CRC-32 of only the data after the last gzwrite(NULL, 0) (an empty vector written by the
// saver resets the CRC, a zlib 1.1.3 quirk). Finds that position: running the CRC register backwards from the stored
// value until it equals the initial register. SIZE_MAX - not found.
size_t CrcResetPoint(const Bytes& data, uint32_t stored) {
    uint32_t tab[256];
    uint8_t byTop[256];
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        tab[i] = c;
        byTop[c >> 24] = uint8_t(i);  // the top bytes of the table are all different
    }
    if (h3::res::Crc32(data.data(), data.size()) == stored) return 0;
    uint32_t r = ~stored;  // the register after the last byte
    for (size_t j = data.size(); j-- > 0;) {
        // r = tab[(prev ^ b) & 0xff] ^ (prev >> 8): the top byte of r selects the table entry.
        const uint8_t idx = byTop[r >> 24];
        r = ((r ^ tab[idx]) << 8) | uint8_t(idx ^ data[j]);
        if (r == 0xFFFFFFFFu) return j;
    }
    return SIZE_MAX;
}

}  // namespace

TEST(Diff_Deflate_Tables) {
    auto at = [](uint32_t addr) { return reinterpret_cast<const uint8_t*>(uintptr_t(addr)); };
    const zlib::TreeTables& t = zlib::StaticTables();
    int bad = 0;
    auto cmp = [&](const char* what, uint32_t addr, const void* ours, size_t n) {
        if (std::memcmp(at(addr), ours, n) != 0) {
            ++bad;
            test::Fail(__FILE__, __LINE__, std::string(what) + " differs");
        }
    };
    cmp("static_ltree", a::kStaticLtree, t.static_ltree, sizeof(t.static_ltree));
    cmp("static_dtree", a::kStaticDtree, t.static_dtree, sizeof(t.static_dtree));
    cmp("_dist_code", a::kDistCode, t.dist_code, sizeof(t.dist_code));
    cmp("_length_code", a::kLengthCode, t.length_code, sizeof(t.length_code));
    cmp("base_length", a::kBaseLength, t.base_length, sizeof(t.base_length));
    cmp("base_dist", a::kBaseDist, t.base_dist, sizeof(t.base_dist));
    cmp("extra_lbits", a::kExtraLbits, t.extra_lbits, sizeof(t.extra_lbits));
    cmp("extra_dbits", a::kExtraDbits, t.extra_dbits, sizeof(t.extra_dbits));
    cmp("extra_blbits", a::kExtraBlbits, t.extra_blbits, sizeof(t.extra_blbits));
    cmp("bl_order", a::kBlOrder, t.bl_order, sizeof(t.bl_order));
    for (int level = 0; level < 10; ++level) {
        const uint8_t* e = at(a::kConfigTable) + 12 * level;
        const zlib::Config& c = zlib::Configuration(level);
        uint16_t u[4];
        uint32_t func;
        std::memcpy(u, e, 8);
        std::memcpy(&func, e + 8, 4);
        const uint32_t want = level == 0 ? uint32_t(a::kDeflateStored) : level <= 3 ? uint32_t(a::kDeflateFast)
                                                                                    : uint32_t(a::kDeflateSlow);
        if (u[0] != c.good_length || u[1] != c.max_lazy || u[2] != c.nice_length || u[3] != c.max_chain || func != want) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "configuration_table[" + std::to_string(level) + "] differs");
        }
    }
    CHECK_EQ(bad, 0);
}

TEST(Diff_Deflate_Checksums) {
    std::mt19937 rng(5);
    int bad = 0;
    for (int i = 0; i < 300; ++i) {
        const size_t n = i < 40 ? size_t(i) : rng() % 3 == 0 ? rng() % 20000 : rng() % 200;
        const Bytes b = Random(rng, n);
        const uint32_t seedA = i % 3 == 0 ? 1u : uint32_t(rng()), seedC = i % 3 == 0 ? 0u : uint32_t(rng());
        const uint32_t ra = ref::CallFast<uint32_t>(a::kAdler32, seedA, b.data(), unsigned(n));
        const uint32_t rc = ref::CallFast<uint32_t>(a::kCrc32, seedC, b.data(), unsigned(n));
        const uint32_t ma = zlib::Adler32(seedA, b.data(), unsigned(n));
        const uint32_t mc = b.data() ? h3::res::Crc32(b.data(), n, seedC) : 0;  // crc32(crc, NULL, 0) is 0
        if ((ra != ma || rc != mc) && bad++ < 5)
            test::Fail(__FILE__, __LINE__, "n " + std::to_string(n) + ": adler " + std::to_string(ra) + "/" +
                                               std::to_string(ma) + ", crc " + std::to_string(rc) + "/" + std::to_string(mc));
    }
    // NULL buffers: adler32 returns 1, crc32 returns 0.
    CHECK_EQ(ref::CallFast<uint32_t>(a::kAdler32, 0x12345678u, nullptr, 10u), zlib::Adler32(0x12345678u, nullptr, 10));
    CHECK_EQ(ref::CallFast<uint32_t>(a::kCrc32, 0x12345678u, nullptr, 10u), 0u);
    CHECK_EQ(bad, 0);
}

TEST(Diff_Deflate_Params) {
    int bad = 0, accepted = 0;
    auto report = [&](const std::string& what) { if (bad++ < 10) test::Fail(__FILE__, __LINE__, what); };
    // deflateInit2_ checks and deflateEnd right after it (Z_DATA_ERROR for raw deflate: its state starts BUSY).
    for (int level : {-2, -1, 0, 1, 9, 10})
        for (int method : {7, 8})
            for (int wbits : {-16, -15, -9, -8, -7, 0, 7, 8, 9, 15, 16})
                for (int mem : {0, 1, 9, 10})
                    for (int strategy : {-1, 0, 2, 3}) {
                        RefZStream rs{};
                        zlib::Stream ms;
                        const int r1 = RefInit2(&rs, level, method, wbits, mem, strategy);
                        const int r2 = zlib::DeflateInit2(&ms, level, method, wbits, mem, strategy);
                        const std::string p = Describe({level, wbits, mem, strategy}) + ", method " + std::to_string(method);
                        if (r1 != r2 || Msg(rs.msg) != Msg(ms.msg)) report(p + ": init " + std::to_string(r1) + " vs ours " + std::to_string(r2));
                        if (r1 == zlib::kOk) {
                            ++accepted;
                            if (rs.adler != ms.adler || rs.data_type != ms.data_type) report(p + ": fields after init");
                            const int e1 = RefEnd(&rs);
                            const int e2 = r2 == zlib::kOk ? zlib::DeflateEnd(&ms) : -100;
                            if (e1 != e2) report(p + ": deflateEnd " + std::to_string(e1) + " vs ours " + std::to_string(e2));
                        } else if (r2 == zlib::kOk) {
                            zlib::DeflateEnd(&ms);
                        }
                    }
    // Error returns of deflate on a zlib and a raw stream.
    for (int wbits : {15, -15}) {
        RefZStream rs{};
        zlib::Stream ms;
        CHECK_EQ(RefInit2(&rs, 6, 8, wbits, 8, 0), zlib::DeflateInit2(&ms, 6, 8, wbits, 8, 0));
        uint8_t in[100], o1[300], o2[300];
        for (int i = 0; i < 100; ++i) in[i] = uint8_t(i * 7);
        int step = 0;
        auto call = [&](int flush, const uint8_t* nin, unsigned ain, bool out, unsigned aout) {
            rs.next_in = ms.next_in = nin;
            rs.avail_in = ms.avail_in = ain;
            rs.next_out = out ? o1 : nullptr;
            ms.next_out = out ? o2 : nullptr;
            rs.avail_out = ms.avail_out = aout;
            const int r1 = RefDeflate(&rs, flush), r2 = zlib::Deflate(&ms, flush);
            ++step;
            if (r1 != r2 || Msg(rs.msg) != Msg(ms.msg) || rs.total_out != ms.total_out || rs.avail_out != ms.avail_out ||
                rs.total_in != ms.total_in || std::memcmp(o1, o2, aout - rs.avail_out) != 0)
                report("wbits " + std::to_string(wbits) + " step " + std::to_string(step) + ": " + std::to_string(r1) +
                       " " + Msg(rs.msg) + " vs ours " + std::to_string(r2) + " " + Msg(ms.msg));
        };
        call(-1, in, 10, true, 300);          // bad flush
        call(5, in, 10, true, 300);           // bad flush
        call(0, in, 10, false, 300);          // next_out == NULL
        call(0, nullptr, 10, true, 300);      // next_in == NULL with avail_in
        call(0, in, 10, true, 0);             // avail_out == 0
        call(0, in, 50, true, 300);           // data
        call(0, in + 50, 0, true, 300);       // nothing to do: Z_BUF_ERROR
        call(2, in + 50, 0, true, 300);       // sync flush
        call(2, in + 50, 0, true, 300);       // the same flush again: Z_BUF_ERROR
        call(1, in + 50, 0, true, 300);       // a weaker flush: Z_BUF_ERROR
        call(3, in + 50, 0, true, 300);       // full flush
        call(4, in + 50, 50, true, 2);        // finish with a tiny window
        call(0, in, 0, true, 300);            // after FINISH started: Z_STREAM_ERROR
        call(4, in, 5, true, 300);            // more input after FINISH: Z_BUF_ERROR
        call(4, in, 0, true, 300);            // finish the rest
        call(4, in, 0, true, 300);            // repeated finish
        const int e1 = RefEnd(&rs), e2 = zlib::DeflateEnd(&ms);
        if (e1 != e2) report("deflateEnd after finish");
        // deflateEnd in the middle of a stream: Z_DATA_ERROR.
        CHECK_EQ(RefInit2(&rs, 1, 8, wbits, 8, 0), zlib::DeflateInit2(&ms, 1, 8, wbits, 8, 0));
        call(0, in, 100, true, 300);
        CHECK_EQ(RefEnd(&rs), zlib::DeflateEnd(&ms));
    }
    std::printf("  %d accepted parameter sets\n", accepted);
    CHECK_EQ(bad, 0);
}

TEST(Diff_Deflate_Streams) {
    std::mt19937 rng(77);
    int bad = 0, runs = 0, roundTripBad = 0, corrupt = 0;
    uint64_t calls = 0, bytesIn = 0;
    auto check = [&](const Params& p, const Input& in, const Feed& f, int resets = 0) {
        const RunResult r = RunLockstep(p, in.data, f, resets);
        ++runs;
        calls += r.calls;
        bytesIn += in.data.size() * size_t(resets + 1);
        if (!r.diff.empty()) {
            if (bad++ < 10) test::Fail(__FILE__, __LINE__, Describe(p) + ", " + in.name + ", " + f.name + ": " + r.diff);
            return;
        }
        // Round trip of the first stream. With memLevel 1 a stream may be corrupt in 1.1.3 itself (CVE-2018-25032, see
        // deflate.cpp kPendingSlack): counted, not an error.
        if (r.ended && resets == 0 && !RoundTrip(r.ours, in.data, p.windowBits < 0)) {
            if (p.memLevel == 1) {
                ++corrupt;
            } else if (roundTripBad++ < 5) {
                test::Fail(__FILE__, __LINE__, "round trip: " + Describe(p) + ", " + in.name + ", " + f.name);
            }
        }
    };
    const std::vector<Input> inputs = SyntheticInputs(2), small = SyntheticInputs(1);
    const Feed single = SingleShot();
    const Feed gz = GzLike(rng);
    const Feed odd = Odd(rng);
    const Feed bytewise{"bytewise", {1}, {16384}, {zlib::kNoFlush}};
    // Length-3 matches at the TOO_FAR limit (4096) and around MAX_DIST, fed byte by byte: level 0 cuts a stored block
    // exactly when strstart - block_start reaches MAX_DIST.
    {
        Input shortMatches{"3-byte matches", Random(rng, 60000)};
        static const size_t dists[] = {4095, 4096, 4097, 32505, 32506, 32507, 3};
        for (size_t pos = 33000; pos + 3 < shortMatches.data.size(); pos += 7 + rng() % 20) {
            const size_t d = dists[rng() % 7];
            for (size_t i = 0; i < 3; ++i) shortMatches.data[pos + i] = shortMatches.data[pos + i - d];
        }
        for (int level : {0, 1, 4, 5, 6, 9}) check({level, -15, 8, 0}, shortMatches, bytewise);
        for (int level : {0, 6}) check({level, -15, 8, 0}, inputs[7], bytewise);  // distant 30000
    }
    // Every level and strategy, with and without the zlib wrapper, the default window and memory.
    for (int level = 0; level <= 9; ++level)
        for (int strategy = 0; strategy <= 2; ++strategy)
            for (int wbits : {15, -15})
                for (const Input& in : inputs) {
                    const Params p{level, wbits, 8, strategy};
                    check(p, in, single);
                    check(p, in, odd);
                    if (strategy == 0) check(p, in, gz);
                }
    // Window sizes and memory levels (windowBits 8 is not reproducible, see deflate.h).
    for (int wbits : {9, 10, 12, 14, -9, -11, -13})
        for (int mem : {1, 2, 3, 5, 7, 9})
            for (int level : {0, 1, 3, 4, 6, 9}) {
                const Params p{level, wbits, mem, int(rng() % 3)};
                for (const Input& in : small) {
                    if (in.data.size() < 3000 && rng() % 2) continue;
                    check(p, in, rng() % 2 ? odd : single);
                }
            }
    // deflateReset: the next stream runs over the window and prev left by the previous one.
    for (int level : {0, 1, 6, 9})
        for (const Input& in : small) check({level, rng() % 2 ? 15 : -15, 8, 0}, in, odd, 2);
    std::printf("  %d runs, %llu deflate calls, %llu input bytes; memLevel 1 streams corrupt in 1.1.3: %d\n", runs,
                (unsigned long long)calls, (unsigned long long)bytesIn, corrupt);
    CHECK_EQ(bad, 0);
    CHECK_EQ(roundTripBad, 0);
}

TEST(Diff_Deflate_Compress2) {
    std::mt19937 rng(3);
    int bad = 0, runs = 0;
    const std::vector<Input> inputs = SyntheticInputs(3);
    for (const Input& in : inputs)
        for (int level : {-1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10}) {
            const size_t full = in.data.size() + in.data.size() / 100 + 64;
            for (size_t cap : {full, in.data.size() / 2 + 1, size_t(0), size_t(5)}) {
                Bytes d1(cap + 1, 0xCD), d2(cap + 1, 0xCD);
                unsigned long l1 = (unsigned long)cap;
                uint32_t l2 = uint32_t(cap);
                const int r1 = ref::CallFast<int>(a::kCompress2, d1.data(), &l1, in.data.data(), unsigned(in.data.size()), level);
                const int r2 = zlib::Compress2(d2.data(), &l2, in.data.data(), uint32_t(in.data.size()), level);
                ++runs;
                if (r1 != r2 || l1 != l2 || d1 != d2) {
                    if (bad++ < 10)
                        test::Fail(__FILE__, __LINE__, in.name + " level " + std::to_string(level) + " cap " + std::to_string(cap) +
                                                           ": " + std::to_string(r1) + "/" + std::to_string(l1) + " vs ours " +
                                                           std::to_string(r2) + "/" + std::to_string(l2));
                } else if (r2 == zlib::kOk && !RoundTrip(Bytes(d2.begin(), d2.begin() + l2), in.data, false)) {
                    if (bad++ < 10) test::Fail(__FILE__, __LINE__, in.name + " level " + std::to_string(level) + ": round trip");
                }
            }
        }
    std::printf("  %d compress2 calls\n", runs);
    CHECK_EQ(bad, 0);
}

TEST(Diff_Deflate_RealData) {
    namespace fs = std::filesystem;
    std::vector<Input> inputs;
    // LOD entries (decompressed): a sample of each archive, or all of them with H3_DEFLATE_ALL.
    const bool all = EnvAll();
    for (const char* name : {"H3bitmap.lod", "H3sprite.lod"}) {
        h3::res::LodArchive lod;
        if (!lod.Open(test::OriginalDir() + "/Data/" + name)) continue;
        for (size_t i = 0; i < lod.Entries().size(); i += all ? 1 : 37) {
            Input in{std::string(name) + ":" + lod.Entries()[i].name, {}};
            if (lod.Read(int(i), in.data)) inputs.push_back(std::move(in));
        }
    }
    // Maps (decompressed if gzip; every fourth one, or all) and a few saves.
    std::vector<fs::path> maps;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(test::OriginalDir() + "/Maps", ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file() && it->path().extension() == ".h3m") maps.push_back(it->path());
    std::sort(maps.begin(), maps.end());
    for (size_t i = 0; i < maps.size(); i += all ? 1 : 4) {
        GzReader g;
        if (g.Open(maps[i].string())) inputs.push_back({maps[i].filename().string(), g.Data()});
    }
    const auto saves = SaveFiles();
    for (size_t i = 0; i < saves.size(); i += 50) {
        GzReader g;
        if (g.Open(saves[i].string())) inputs.push_back({saves[i].filename().string(), g.Data()});
    }
    if (inputs.empty()) SKIP("no LOD files, maps or saves");
    std::mt19937 rng(11);
    int bad = 0;
    uint64_t total = 0;
    const Feed single = SingleShot();
    for (const Input& in : inputs) {
        total += in.data.size();
        // The gzip writer's stream (raw, level 6 and 0, memLevel 8) fed like gzwrite, and compress2's (zlib, level 6).
        for (const Params& p : {Params{6, -15, 8, 0}, Params{0, -15, 8, 0}, Params{6, 15, 8, 0}}) {
            const Feed f = p.windowBits < 0 ? GzLike(rng) : single;
            const RunResult r = RunLockstep(p, in.data, f);
            if (!r.diff.empty()) {
                if (bad++ < 10) test::Fail(__FILE__, __LINE__, in.name + ", " + Describe(p) + ": " + r.diff);
            } else if (!RoundTrip(r.ours, in.data, p.windowBits < 0)) {
                if (bad++ < 10) test::Fail(__FILE__, __LINE__, in.name + ", " + Describe(p) + ": round trip");
            }
        }
    }
    std::printf("  %zu inputs, %llu bytes\n", inputs.size(), (unsigned long long)total);
    CHECK_EQ(bad, 0);
}

TEST(Diff_GzWrite) {
    namespace fs = std::filesystem;
    const fs::path tmpRef = TempPath("ref");
    const fs::path tmpOurs = TempPath("ours");
    std::mt19937 rng(91);
    int bad = 0, runs = 0;
    auto check = [&](const char* mode, const Input& in, const std::vector<Write>& writes, const std::string& what) {
        const GzTrace theirs = RefGz(tmpRef, mode, in.data, writes);
        const GzTrace mineFile = MyGz(&tmpOurs, mode, in.data, writes);
        ++runs;
        const bool binary = std::strchr(mode, 'b') != nullptr;
        bool ok = theirs == mineFile;
        if (ok && binary) ok = theirs == MyGz(nullptr, mode, in.data, writes);  // memory output: binary only
        if (!ok && bad++ < 10)
            test::Fail(__FILE__, __LINE__, std::string("mode \"") + mode + "\", " + in.name + ", " + what + ": opened " +
                                               std::to_string(theirs.opened) + "/" + std::to_string(mineFile.opened) +
                                               ", close " + std::to_string(theirs.close) + "/" + std::to_string(mineFile.close) +
                                               ", bytes " + std::to_string(theirs.bytes.size()) + "/" +
                                               std::to_string(mineFile.bytes.size()));
        // Round trip through our gzip reader (no NULL writes: they reset the CRC).
        if (ok && binary && theirs.opened && !theirs.bytes.empty()) {
            bool nulls = false;
            for (const Write& w : writes) nulls |= w.null;
            GzReader r;
            r.OpenMemory(theirs.bytes.data(), theirs.bytes.size());
            size_t written = 0;
            for (const Write& w : writes) written += w.null ? 0 : w.len;
            written = std::min(written, in.data.size());
            if (!nulls && (r.HasError() || r.Data() != Bytes(in.data.begin(), in.data.begin() + long(written))) && bad++ < 10)
                test::Fail(__FILE__, __LINE__, std::string("mode \"") + mode + "\", " + in.name + ": gzip round trip");
        }
    };
    const std::vector<Input> inputs = SyntheticInputs(4);
    const char* modes[] = {"wb6+", "wb0+", "wb6", "wb", "wb1", "wb2", "wb3", "wb4", "wb5", "wb7", "wb8", "wb9",
                           "wbf", "wb9h", "wb4f", "w6", "w0", "x", "wb12"};
    for (const char* mode : modes)
        for (const Input& in : inputs) {
            check(mode, in, {{unsigned(in.data.size()), false}}, "one write");
            check(mode, in, GameLikeWrites(rng, in.data.size()), "game-like writes");
        }
    // Zero-length and NULL writes (gzwrite(NULL, 0) resets the CRC; gzwrite(NULL, n) is a deflate stream error).
    const Input& text = inputs[3];
    check("wb6", text, {{100, false}, {0, false}, {200, false}}, "zero-length write");
    check("wb6", text, {{100, false}, {0, true}, {200, false}}, "NULL write of 0");
    check("wb6", text, {{100, false}, {5, true}, {200, false}}, "NULL write of 5");
    check("wb6", text, {}, "no writes");
    check("wb0", text, {}, "no writes");
    fs::remove(tmpRef);
    fs::remove(tmpOurs);
    std::printf("  %d gzip files compared\n", runs);
    CHECK_EQ(bad, 0);
}

TEST(Diff_GzWrite_Saves) {
    namespace fs = std::filesystem;
    const auto saves = SaveFiles();
    if (saves.empty()) SKIP("no saved games");
    const fs::path tmpRef = TempPath("save");
    const bool all = EnvAll();
    std::mt19937 rng(17);
    int bad = 0, files = 0, reproduced = 0, crcReset = 0, compared = 0, chunkIndependent = 0;
    uint64_t total = 0;
    for (size_t i = 0; i < saves.size(); i += all ? 1 : 25) {
        const Bytes orig = ReadFile(saves[i]);
        if (orig.size() < 18 || orig[0] != 0x1f || orig[1] != 0x8b) continue;
        GzReader g;
        g.OpenMemory(orig.data(), orig.size());  // HasError(): the stored CRC covers only a suffix, see CrcResetPoint
        const Input in{saves[i].filename().string(), g.Data()};
        if (in.data.empty()) continue;
        ++files;
        total += in.data.size();
        uint32_t stored;
        std::memcpy(&stored, orig.data() + orig.size() - 8, 4);
        const size_t k = CrcResetPoint(in.data, stored);
        // Ours as the game wrote the file: the data with gzwrite(NULL, 0) at the CRC reset point - vs the original.
        std::vector<Write> asGame = {{unsigned(in.data.size()), false}};
        if (k != 0 && k != SIZE_MAX) {
            ++crcReset;
            asGame = {{unsigned(k), false}, {0, true}, {unsigned(in.data.size() - k), false}};
        }
        const GzTrace mine = MyGz(nullptr, "wb6+", in.data, asGame);
        if (mine.bytes == orig) {
            ++reproduced;
        } else if (bad++ < 10) {
            size_t d = 0;
            while (d < orig.size() && d < mine.bytes.size() && orig[d] == mine.bytes[d]) ++d;
            test::Fail(__FILE__, __LINE__, in.name + ": differs from the original file at byte " + std::to_string(d) +
                                               " (sizes " + std::to_string(orig.size()) + "/" +
                                               std::to_string(mine.bytes.size()) + ", CRC reset at " + std::to_string(k) + ")");
        }
        // The image and ours with game-like writes, at the game's two levels.
        for (const char* mode : {"wb6+", "wb0+"}) {
            const std::vector<Write> writes = GameLikeWrites(rng, in.data.size());
            const GzTrace theirs = RefGz(tmpRef, mode, in.data, writes);
            const GzTrace ours = MyGz(nullptr, mode, in.data, writes);
            ++compared;
            if (!(theirs == ours) && bad++ < 10)
                test::Fail(__FILE__, __LINE__, in.name + " mode " + mode + ": bytes " + std::to_string(theirs.bytes.size()) +
                                                   "/" + std::to_string(ours.bytes.size()));
            // Level 6: the same deflate stream as the original file's (the trailers differ by the CRC reset).
            if (std::strcmp(mode, "wb6+") == 0 && theirs.bytes.size() == orig.size() &&
                std::equal(orig.begin(), orig.end() - 8, theirs.bytes.begin()))
                ++chunkIndependent;
        }
    }
    fs::remove(tmpRef);
    std::printf("  %d saves (%llu bytes decompressed): reproduced byte for byte %d (CRC reset by gzwrite(NULL, 0): %d); "
                "image vs ours %d runs; level 6 stream independent of the write lengths: %d\n",
                files, (unsigned long long)total, reproduced, crcReset, compared, chunkIndependent);
    CHECK_EQ(bad, 0);
}
