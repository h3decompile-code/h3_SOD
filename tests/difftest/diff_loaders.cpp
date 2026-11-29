// Diff test of the resource loaders with the shared cache (h3/res/loader.h) against the game's loaders:
// H3LoadedPcx::Load, H3LoadedPcx16::Load, H3Palette565::Load, the 888 palette, H3TextFile::Load, H3TextTable::Load.
// The "not found" message box (0x559750 / RUS 0x5599e0) is replaced by a jump to a stub that records the arguments.
// In ENG the "file from disk" branch is checked too: the prefix is set by the game function 0x55a800, the files lie in
// a temporary folder.
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/core/text.h"
#include "h3/res/loader.h"
#include "h3/res/victor.h"
#include "test.h"

using namespace h3::res;

namespace {

namespace a {
constexpr ref::Addr kResError = {0x559750, 0x5599e0};      // fastcall(func, type, [name]) — MessageBoxA
constexpr ref::Addr kPcx8Load = {0x55aa10, 0x55af40};      // ECX = name
constexpr ref::Addr kPcx16Load = {0x55b1e0, 0x55b4b0};
constexpr ref::Addr kPal565Load = {0x55b5f0, 0x55b870};
constexpr ref::Addr kPal888Load = {0x55b680, 0x55b900};    // no cache
constexpr ref::Addr kTextFileLoad = {0x55bda0, 0x55be80};  // no cache
constexpr ref::Addr kTextTableLoad = {0x55c2b0, 0x55c190};
constexpr ref::Addr kSetDataPrefixEng = {0x55a800, 0};      // fastcall(path): string 0x69e528 (English builds only)
constexpr ref::Addr kSetPixelFormat = {0x55a8f0, 0x55ae50};
}  // namespace a

template <class T> T F(const uint8_t* obj, int off) { T v; std::memcpy(&v, obj + off, sizeof(T)); return v; }

struct KeyLess {
    bool operator()(const std::string& x, const std::string& y) const { return h3::StrCmpI(x.c_str(), y.c_str()) < 0; }
};

using Miss = std::tuple<std::string, int, std::string>;
std::vector<Miss> g_refMissing;

void __fastcall RecordResError(const char* func, int type, const char* name) {
    g_refMissing.emplace_back(func ? func : "", type, name ? name : "");
}

// Jump from the entry of the original's function to ours (the image is loaded with write and execute permissions),
// undone when the test ends (it was once left in place: every later "not found" report of the run came here).
struct JumpPatch {
    uint8_t* p;
    uint8_t saved[5];
    JumpPatch(uint32_t from, const void* to) : p(reinterpret_cast<uint8_t*>(from)) {
        std::memcpy(saved, p, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(to) - (from + 5));
        p[0] = 0xE9;
        std::memcpy(p + 1, &rel, 4);
    }
    JumpPatch(const JumpPatch&) = delete;
    JumpPatch& operator=(const JumpPatch&) = delete;
    ~JumpPatch() { std::memcpy(p, saved, 5); }
};

void RefRelease(uint8_t* r) { ref::CallThis<void>(F<uint32_t>(F<const uint8_t*>(r, 0), 4), static_cast<void*>(r)); }
void RefDestroy(uint8_t* r) { ref::CallThis<void>(F<uint32_t>(F<const uint8_t*>(r, 0), 0), static_cast<void*>(r), 1); }

using Lines = std::vector<std::string>;
using Table = std::vector<std::vector<std::string>>;

Lines RefLines(const uint8_t* obj) {
    Lines out;
    for (char** p = F<char**>(obj, 0x20); p != F<char**>(obj, 0x24); ++p) out.emplace_back(*p);
    return out;
}
Table RefTable(const uint8_t* obj) {
    Table out;
    for (uint8_t** r = F<uint8_t**>(obj, 0x20); r != F<uint8_t**>(obj, 0x24); ++r) {
        out.emplace_back();
        for (char** c = F<char**>(*r, 4); c != F<char**>(*r, 8); ++c) out.back().emplace_back(*c);
    }
    return out;
}
Lines MyLines(const TextFile& f) {
    Lines out;
    for (size_t i = 0; i < f.Count(); ++i) out.emplace_back(f.Line(i));
    return out;
}
Table MyTable(const TextTable& t) {
    Table out(t.Rows());
    for (size_t r = 0; r < t.Rows(); ++r)
        for (size_t c = 0; c < t.Columns(r); ++c) out[r].emplace_back(t.Cell(r, c));
    return out;
}

enum Kind { kPcx8, kPcx16, kPal, kTable, kKinds };
const char* const kKindNames[kKinds] = {"Pcx8", "Pcx16", "Palette565", "TextTable"};

struct Held {
    Kind kind;
    uint8_t* r;
    ResourceItem* m;
};

// Full content comparison (on load).
bool SameContent(const Held& h) {
    const uint8_t* r = h.r;
    switch (h.kind) {
    case kPcx8: {
        const Pcx8& p = static_cast<Pcx8Resource*>(h.m)->pcx;
        return F<uint32_t>(r, 0x1c) == p.bufSize && F<int32_t>(r, 0x24) == p.width && F<int32_t>(r, 0x28) == p.height &&
               F<int32_t>(r, 0x2c) == p.scanline && std::memcmp(F<const uint8_t*>(r, 0x30), p.pixels.data(), p.bufSize) == 0 &&
               std::memcmp(r + 0x50, p.pal16.data(), 0x200) == 0 && std::memcmp(r + 0x26c, p.pal888.data(), 0x300) == 0;
    }
    case kPcx16: {
        const auto* p = static_cast<Pcx16Resource*>(h.m);
        return F<uint32_t>(r, 0x1c) == p->bufSize && F<int32_t>(r, 0x24) == p->width && F<int32_t>(r, 0x28) == p->height &&
               F<int32_t>(r, 0x2c) == p->scanline &&
               (p->pixels.empty() ? F<const uint8_t*>(r, 0x30) == nullptr
                                  : std::memcmp(F<const uint8_t*>(r, 0x30), p->pixels.data(), p->pixels.size() * 2) == 0);
    }
    case kPal:
        return std::memcmp(r + 0x1c, static_cast<Palette565Resource*>(h.m)->colors.data(), 0x200) == 0;
    case kTable:
        return RefTable(r) == MyTable(static_cast<TextTableResource*>(h.m)->table);
    default:
        return false;
    }
}

// State comparison at every step: name, type and ref of the held resources, one-to-one object mapping, cache.
std::string LowerKey(std::string k) {
    for (char& c : k) c = char(std::tolower(static_cast<unsigned char>(c)));
    return k;
}

// The image's cache entries an earlier test left (EarlySetup's, a screen test's cursors): left out of the comparison
// and of the names loaded here (the image would return the object loaded then, in another mode or format).
std::set<std::string> LeftoverKeys() {
    std::set<std::string> keys;
    for (const ref::RefCacheEntry& e : ref::RefCacheItems()) keys.insert(LowerKey(e.key));
    return keys;
}

bool CompareState(const std::vector<Held>& held, const ResourceCache& cache, const std::set<std::string>& leftovers,
                  std::string& why) {
    std::map<const void*, const void*> fwd, bwd;
    for (const Held& h : held) {
        const void* m = h.m;
        auto x = fwd.emplace(h.r, m).first;
        auto y = bwd.emplace(m, h.r).first;
        if (x->second != m || y->second != h.r) { why = std::string("objects not one-to-one: ") + h.m->Name(); return false; }
        if (std::string(reinterpret_cast<const char*>(h.r + 4)) != h.m->Name() || F<int32_t>(h.r, 0x14) != h.m->Type() ||
            F<int32_t>(h.r, 0x18) != h.m->Refs()) {
            why = std::string(kKindNames[h.kind]) + " " + h.m->Name() + ": type " + std::to_string(F<int32_t>(h.r, 0x14)) + "/" +
                  std::to_string(h.m->Type()) + ", ref " + std::to_string(F<int32_t>(h.r, 0x18)) + "/" + std::to_string(h.m->Refs());
            return false;
        }
    }
    std::vector<ref::RefCacheEntry> rc;
    for (ref::RefCacheEntry& e : ref::RefCacheItems())
        if (!leftovers.count(LowerKey(e.key))) rc.push_back(std::move(e));
    std::vector<std::pair<std::string, const ResourceItem*>> mc = cache.Items();
    if (rc.size() != mc.size()) {
        why = "cache size " + std::to_string(rc.size()) + " vs " + std::to_string(mc.size());
        return false;
    }
    for (size_t i = 0; i < mc.size(); ++i) {
        if (rc[i].key != mc[i].first) { why = "cache key " + rc[i].key + " vs " + mc[i].first; return false; }
        auto it = fwd.find(rc[i].item);
        if (it == fwd.end() || it->second != mc[i].second) { why = "object in cache " + rc[i].key; return false; }
    }
    return true;
}

void WriteFile(const std::filesystem::path& p, const std::vector<uint8_t>& d) {
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
}

std::vector<uint8_t> RandomPal(std::mt19937& rng) {
    std::vector<uint8_t> d(0x18 + 0x400);
    const char hdr[] = "RIFF\x10\x04\0\0PAL data\x04\x04\0\0\0\x03\0\x01";
    std::memcpy(d.data(), hdr, 0x18);
    for (size_t i = 0x18; i < d.size(); ++i) d[i] = uint8_t(rng());
    return d;
}

std::vector<uint8_t> RandomTxt(std::mt19937& rng) {
    std::string s;
    const int rows = 1 + int(rng() % 12);
    for (int r = 0; r < rows; ++r) {
        const int cols = 1 + int(rng() % 4);
        for (int c = 0; c < cols; ++c) {
            if (c) s += '\t';
            const int len = int(rng() % 9);
            for (int k = 0; k < len; ++k) s += char('a' + rng() % 26);
        }
        s += "\r\n";
    }
    return std::vector<uint8_t>(s.begin(), s.end());
}

}  // namespace

static void RunLoaders(int mode) {
    LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(0).IsOpen()) SKIP("no H3bitmap.lod");
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    ref::SetRefMode(mode);
    const PixelFormat fmt = PixelFormat::Rgb565();
    ref::CallFast<void>(a::kSetPixelFormat, fmt.rMask, fmt.gMask, fmt.bMask);
    const JumpPatch resError(a::kResError, reinterpret_cast<const void*>(&RecordResError));
    g_refMissing.clear();  // the log is shared by the runs of different modes
    const bool eng = ref::CurrentBuild() != ref::Build::Rus;  // an English build (GOG or ENG HD)

    // Name pools from the archives of the mode's bitmap list (2 — H3bitmap.lod, 3 — also h3ab_bmp.lod) and
    // missing names.
    std::mt19937 rng(31 + mode);
    std::vector<std::string> pools[kKinds];
    std::vector<std::string> textFiles;
    std::vector<LodEntry> entries;
    for (int i = 0; i < LodSet::ListSize(mode, LodList::Bitmaps); ++i)
        for (const LodEntry& e : set.Lod(LodSet::ListItem(mode, LodList::Bitmaps, i)).Entries()) entries.push_back(e);
    for (const LodEntry& e : entries) {
        std::string n = e.name;
        std::string lo = n;
        for (char& c : lo) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (e.type == 0x10) pools[kPcx8].push_back(n);
        else if (e.type == 0x11) pools[kPcx16].push_back(n);
        else if (lo.size() > 4 && lo.compare(lo.size() - 4, 4, ".pal") == 0) pools[kPal].push_back(n);
        else if (e.type == 2) { pools[kTable].push_back(n); textFiles.push_back(n); }
    }
    pools[kPcx8].push_back("nosuch01.pcx");
    pools[kPcx16].push_back("nosuch24.pcx");
    pools[kPal].push_back("nosuch.pal");
    pools[kTable].push_back("nosuch.txt");
    textFiles.push_back("nosuch.txt");

    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &set;
    ctx.mode = mode;
    ctx.format = fmt;
    std::vector<Miss> myMissing;
    ctx.onMissing = [&](const char* func, int type, const char* name) { myMissing.emplace_back(func, type, name); };

    // ENG: files from disk take precedence over LOD. The prefix is a temporary folder; some names match LOD entries.
    std::filesystem::path diskDir;
    if (eng) {
        diskDir = std::filesystem::temp_directory_path() / ("h3_difftest_disk_" + std::to_string(GetCurrentProcessId()));  // per process: parallel runs share %TEMP%
        std::filesystem::remove_all(diskDir);
        std::filesystem::create_directories(diskDir);
        WriteFile(diskDir / "disk_only.txt", RandomTxt(rng));
        WriteFile(diskDir / textFiles[0], RandomTxt(rng));
        WriteFile(diskDir / "disk_only.pal", RandomPal(rng));
        WriteFile(diskDir / pools[kPal][0], RandomPal(rng));
        pools[kTable].push_back("disk_only.txt");
        textFiles.push_back("disk_only.txt");
        pools[kPal].push_back("disk_only.pal");
        const std::string prefix = diskDir.string() + "\\";
        ref::CallFast<void>(a::kSetDataPrefixEng, prefix.c_str());
        ctx.diskPrefix = prefix;
        // The branch really works for both: a disk-only file is found, and a file with a LOD entry's name is read
        // from disk.
        for (const std::string& n : {std::string("disk_only.txt"), textFiles[0]}) {
            std::ifstream f(diskDir / n, std::ios::binary);
            const std::vector<uint8_t> disk((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            TextFile want;
            want.Parse(disk.data(), disk.size());
            uint8_t* r = ref::CallThis<uint8_t*>(a::kTextFileLoad, n.c_str());
            std::unique_ptr<TextFileResource> m = LoadTextFile(ctx, n.c_str());
            CHECK(r != nullptr && m != nullptr);
            if (r && m) {
                CHECK(RefLines(r) == MyLines(want));
                CHECK(MyLines(m->text) == MyLines(want));
            }
            if (r) RefDestroy(r);
        }
        for (const std::string& n : {std::string("disk_only.pal"), pools[kPal][0]}) {
            std::ifstream f(diskDir / n, std::ios::binary);
            const std::vector<uint8_t> disk((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            uint8_t* r = ref::CallFast<uint8_t*>(a::kPal888Load, n.c_str());
            Palette888 m{};
            CHECK(LoadPalette888(ctx, n.c_str(), m));
            CHECK(r != nullptr);
            bool same = r != nullptr;
            for (int i = 0; i < 256 && same; ++i)
                for (int c = 0; c < 3; ++c) same = same && r[0x1c + i * 3 + c] == disk[0x18 + i * 4 + c] && m[i * 3 + c] == disk[0x18 + i * 4 + c];
            CHECK(same);
            if (r) RefDestroy(r);
        }
        CHECK(g_refMissing.empty() && myMissing.empty());
    }

    const std::set<std::string> leftovers = LeftoverKeys();
    for (std::vector<std::string>& pool : pools)
        pool.erase(std::remove_if(pool.begin(), pool.end(), [&](const std::string& n) { return leftovers.count(LowerKey(n)) != 0; }),
                   pool.end());
    std::vector<Held> held;
    int loads[kKinds] = {}, textLoads = 0, pal888Loads = 0, releases = 0, bad = 0;
    for (int step = 0; step < 3000 && bad == 0; ++step) {
        const int roll = int(rng() % 100);
        std::string what;
        if (roll < 62 && held.size() < 150) {
            const Kind k = roll < 25 ? kPcx8 : roll < 33 ? kPcx16 : roll < 45 ? kPal : kTable;
            std::string n = pools[k][rng() % pools[k].size()];
            if (rng() % 4 == 0)
                for (char& c : n) c = char(rng() % 2 ? std::tolower(static_cast<unsigned char>(c)) : std::toupper(static_cast<unsigned char>(c)));
            what = std::string("load ") + kKindNames[k] + " " + n;
            const uint32_t fn = k == kPcx8 ? uint32_t(a::kPcx8Load) : k == kPcx16 ? uint32_t(a::kPcx16Load)
                                : k == kPal ? uint32_t(a::kPal565Load) : uint32_t(a::kTextTableLoad);
            uint8_t* r = ref::CallThis<uint8_t*>(fn, n.c_str());
            ResourceItem* m = k == kPcx8 ? static_cast<ResourceItem*>(LoadPcx8(ctx, n.c_str()))
                              : k == kPcx16 ? static_cast<ResourceItem*>(LoadPcx16(ctx, n.c_str()))
                              : k == kPal ? static_cast<ResourceItem*>(LoadPalette565(ctx, n.c_str()))
                                          : static_cast<ResourceItem*>(LoadTextTable(ctx, n.c_str()));
            ++loads[k];
            if ((r == nullptr) != (m == nullptr)) { test::Fail(__FILE__, __LINE__, what + ": nullptr in only one"); ++bad; break; }
            if (r) {
                held.push_back({k, r, m});
                if (!SameContent(held.back()) && bad++ < 5) test::Fail(__FILE__, __LINE__, what + ": content");
            }
        } else if (roll < 70) {  // no cache: H3TextFile::Load and the 888 palette
            const bool text = roll < 66;
            std::string n = text ? textFiles[rng() % textFiles.size()] : pools[kPal][rng() % pools[kPal].size()];
            what = std::string(text ? "TextFile " : "Palette888 ") + n;
            if (text) {
                uint8_t* r = ref::CallThis<uint8_t*>(a::kTextFileLoad, n.c_str());
                std::unique_ptr<TextFileResource> m = LoadTextFile(ctx, n.c_str());
                ++textLoads;
                if ((r == nullptr) != (m == nullptr) || (r && (RefLines(r) != MyLines(m->text) || F<int32_t>(r, 0x18) != m->Refs()))) {
                    if (bad++ < 5) test::Fail(__FILE__, __LINE__, what);
                }
                if (r) RefDestroy(r);
            } else {
                uint8_t* r = ref::CallFast<uint8_t*>(a::kPal888Load, n.c_str());
                Palette888 m;
                const bool ok = LoadPalette888(ctx, n.c_str(), m);
                ++pal888Loads;
                if ((r == nullptr) == ok || (r && std::memcmp(r + 0x1c, m.data(), 0x300) != 0)) {
                    if (bad++ < 5) test::Fail(__FILE__, __LINE__, what);
                }
                if (r) RefDestroy(r);
            }
        } else if (!held.empty()) {
            const size_t k = rng() % held.size();
            what = std::string("release ") + held[k].m->Name();
            RefRelease(held[k].r);
            cache.Release(held[k].m);
            ++releases;
            held.erase(held.begin() + long(k));
        }
        if (g_refMissing != myMissing) {
            test::Fail(__FILE__, __LINE__, what + ": \"not found\" message boxes differ (" +
                                               std::to_string(g_refMissing.size()) + " vs " +
                                               std::to_string(myMissing.size()) + ")");
            ++bad;
        }
        std::string why;
        if (bad == 0 && !CompareState(held, cache, leftovers, why)) { test::Fail(__FILE__, __LINE__, what + ": " + why); ++bad; }
    }
    while (!held.empty()) {
        RefRelease(held.back().r);
        cache.Release(held.back().m);
        held.pop_back();
    }
    std::string why;
    if (bad == 0 && !CompareState(held, cache, leftovers, why)) { test::Fail(__FILE__, __LINE__, "at the end: " + why); ++bad; }
    std::printf("  loads: Pcx8 %d, Pcx16 %d, Palette565 %d, TextTable %d, TextFile %d, Palette888 %d; releases %d; "
                "\"not found\" message boxes %zu%s\n",
                loads[kPcx8], loads[kPcx16], loads[kPal], loads[kTable], textLoads, pal888Loads, releases, myMissing.size(),
                eng ? "; from disk — TXT and PAL" : "");
    if (eng) {
        ref::CallFast<void>(a::kSetDataPrefixEng, "");
        std::filesystem::remove_all(diskDir);
    }
    CHECK_EQ(bad, 0);
    CHECK_EQ(cache.Size(), size_t(0));
}

TEST(Diff_Loaders_Mode2) { RunLoaders(2); }  // default mode
TEST(Diff_Loaders_Mode3) { RunLoaders(3); }  // the installed game's mode (has Armageddon's Blade files)

namespace {

// A ZSoft PCX file: the 128-byte header, the rows' planes run-length coded as one stream (so runs cross rows and
// planes, as some encoders write them: the decoder then keeps a cut run for the next row), an optional 769-byte
// palette tail.
struct PcxSpec {
    int version = 5, bpp = 8, planes = 1, width = 1, height = 1, bpl = 1, minX = 0, minY = 0;
    uint8_t manufacturer = 10, encoding = 1;
    bool tail = false, tailMarker = true;
};

std::vector<uint8_t> MakePcx(const PcxSpec& s, std::mt19937& rng) {
    std::vector<uint8_t> f(128, 0);
    f[0] = s.manufacturer;
    f[1] = uint8_t(s.version);
    f[2] = s.encoding;
    f[3] = uint8_t(s.bpp);
    auto put16 = [&](size_t o, int v) {
        f[o] = uint8_t(v);
        f[o + 1] = uint8_t(v >> 8);
    };
    put16(4, s.minX);
    put16(6, s.minY);
    put16(8, s.minX + s.width - 1);
    put16(10, s.minY + s.height - 1);
    for (int i = 16; i < 64; ++i) f[size_t(i)] = uint8_t(rng());
    f[65] = uint8_t(s.planes);
    put16(66, s.bpl);
    put16(68, 1);
    // The raw bytes: runs of a repeated value (some long, some 0xc0 and above) between random ones.
    std::vector<uint8_t> raw(size_t(s.bpl) * size_t(s.planes) * size_t(s.height));
    for (size_t i = 0; i < raw.size();) {
        const uint8_t v = uint8_t(rng() % 4 == 0 ? 0xc0 + rng() % 64 : rng());
        size_t n = rng() % 3 == 0 ? 1 + rng() % 80 : 1;
        for (; n && i < raw.size(); --n) raw[i++] = v;
    }
    for (size_t i = 0; i < raw.size();) {
        size_t n = 1;
        while (i + n < raw.size() && raw[i + n] == raw[i] && n < 63) ++n;
        if (n == 1 && raw[i] < 0xc0) {
            f.push_back(raw[i]);
        } else {
            f.push_back(uint8_t(0xc0 | n));
            f.push_back(raw[i]);
        }
        i += n;
    }
    if (s.tail) {
        f.push_back(s.tailMarker ? 12 : 13);
        for (int i = 0; i < 768; ++i) f.push_back(uint8_t(rng()));
    }
    return f;
}

}  // namespace

// The disk branch of GetBitmap816 / GetBitmap16 (h3/res/victor.h): ZSoft PCX files in the data directory (here a
// temporary one, set as g_resourcePath by ResourceManager::SetPath) loaded by the image and by ours, the bitmap
// compared (the 8-bit one's 888 palette is undefined there). Every layout the importers take, odd sizes, padding in
// the rows, big files (the 65540-byte input refills), version 0, 2, 3 and 5 palettes, a wrong signature or encoding
// (an empty bitmap); files ours does not reproduce (victor.h) are not given to the image.
TEST(Diff_Loaders_DiskPcx) {
    if (ref::CurrentBuild() == ref::Build::Rus) SKIP("the disk branch is English only");
    LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(0).IsOpen()) SKIP("no H3bitmap.lod");
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    ref::SetRefMode(2);
    const PixelFormat fmt = PixelFormat::Rgb565();
    ref::CallFast<void>(a::kSetPixelFormat, fmt.rMask, fmt.gMask, fmt.bMask);
    const JumpPatch resError(a::kResError, reinterpret_cast<const void*>(&RecordResError));
    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &set;
    ctx.mode = 2;
    ctx.format = fmt;
    const std::filesystem::path diskDir = std::filesystem::temp_directory_path() / ("h3_difftest_diskpcx_" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    std::filesystem::remove_all(diskDir, ec);
    std::filesystem::create_directories(diskDir, ec);
    const std::string prefix = diskDir.string() + "\\";
    ref::CallFast<void>(a::kSetDataPrefixEng, prefix.c_str());
    ctx.diskPrefix = prefix;
    std::mt19937 rng(77);
    int compared[2] = {}, refused = 0, bad = 0;
    const int cases = test::Cases(160);
    for (int c = 0; c < cases; ++c) {
        PcxSpec s;
        const int kind = c % 8;
        const bool big = c % 16 == 5 || c % 16 == 10;
        s.width = 1 + int(rng() % (big ? 700 : 40));
        s.height = 1 + int(rng() % (big ? 300 : 30));
        s.minX = rng() % 3 == 0 ? int(rng() % 50) : 0;
        s.minY = rng() % 3 == 0 ? int(rng() % 50) : 0;
        const int pad = rng() % 3 == 0 ? int(1 + rng() % 4) : 0;
        bool sixteen = false;  // the 24-bit loader
        switch (kind) {
        case 0:
        case 1:  // 8-bit indexed, the 256-colour tail (or a wrong marker: the header's 16 colours)
            s.bpl = s.width + pad;
            s.tail = true;
            s.tailMarker = kind == 0;
            break;
        case 2:  // 8-bit, versions 0 / 2 / 3: grey, or the header's palette
            s.version = int(rng() % 4);
            s.bpl = s.width + pad;
            break;
        case 3:  // 4-bit, one plane
            s.bpp = 4;
            s.version = rng() % 2 ? 5 : 0;
            s.bpl = (s.width + 1) / 2 + pad;
            break;
        case 4:  // EGA: four 1-bit planes
            s.bpp = 1;
            s.planes = 4;
            s.version = rng() % 2 ? 2 : 3;
            s.bpl = (s.width + 7) / 8 + pad;
            break;
        case 5:
        case 6:  // 24-bit RGB planes, through GetBitmap16
            s.planes = 3;
            s.bpl = s.width + pad;
            sixteen = true;
            break;
        default:  // a wrong signature or encoding: an empty bitmap
            s.bpl = s.width;
            if (rng() % 2) s.manufacturer = uint8_t(rng() % 10);
            else s.encoding = 0;
            sixteen = rng() % 2 != 0;
            break;
        }
        const std::vector<uint8_t> file = MakePcx(s, rng);
        const std::string name = "dp" + std::to_string(c) + ".pcx";
        WriteFile(diskDir / name, file);
        const bool reproduced = sixteen ? victor::ImportPcx24(file, prefix, name).has_value()
                                        : victor::ImportPcx8(file, prefix, name, fmt).has_value();
        if (!reproduced) {
            ++refused;
            continue;
        }
        g_refMissing.clear();
        uint8_t* r = ref::CallThis<uint8_t*>(sixteen ? uint32_t(a::kPcx16Load) : uint32_t(a::kPcx8Load), name.c_str());
        ResourceItem* m = sixteen ? static_cast<ResourceItem*>(LoadPcx16(ctx, name.c_str()))
                                  : static_cast<ResourceItem*>(LoadPcx8(ctx, name.c_str()));
        ++compared[sixteen ? 1 : 0];
        std::string why;
        if (!r || !m) {
            why = "nullptr";
        } else if (sixteen) {
            Held h{kPcx16, r, m};
            if (!SameContent(h)) why = "content";
        } else {
            const auto* p = static_cast<Pcx8Resource*>(m);
            const Pcx8& q = p->pcx;
            if (F<uint32_t>(r, 0x1c) != q.bufSize || F<int32_t>(r, 0x24) != q.width || F<int32_t>(r, 0x28) != q.height ||
                F<int32_t>(r, 0x2c) != q.scanline || !p->pal888Undefined)
                why = "header";
            else if (q.bufSize && std::memcmp(F<const uint8_t*>(r, 0x30), q.pixels.data(), q.bufSize) != 0)
                why = "pixels";
            else if (q.width && std::memcmp(r + 0x50, q.pal16.data(), 0x200) != 0)
                why = "palette";
        }
        if (!g_refMissing.empty()) why += " message box";
        if (!why.empty() && bad++ < 6)
            test::Fail(__FILE__, __LINE__, name + " (kind " + std::to_string(kind) + ", " + std::to_string(s.width) +
                                               "x" + std::to_string(s.height) + "): " + why);
        if (r) RefRelease(r);
        if (m) cache.Release(m);
    }
    ref::CallFast<void>(a::kSetDataPrefixEng, "");
    std::filesystem::remove_all(diskDir, ec);
    std::printf("  disk PCX: 8-bit %d, 24-bit %d compared, %d not reproduced\n", compared[0], compared[1], refused);
    CHECK(compared[0] > 0 && compared[1] > 0);
    CHECK_EQ(bad, 0);
    CHECK_EQ(cache.Size(), size_t(0));
}

// victorInsertBits GOG 0x604720 and victorExtractBits GOG 0x6047b0 (stdcall, the Victor library's bit ranges) against
// ours on random buffers, every offset, counts from the smallest whose last byte index is 0 up to 120 bits; the whole
// destination buffer (with guard bytes on both sides) must match.
TEST(Diff_VictorBits) {
    constexpr ref::Addr kInsertBits = {0x604ce0, 0}, kExtractBits = {0x604d70, 0};
    using Fn = void(__stdcall*)(uint8_t*, const uint8_t*, int, int);
    const Fn insertImage = reinterpret_cast<Fn>(uintptr_t(uint32_t(kInsertBits)));
    const Fn extractImage = reinterpret_cast<Fn>(uintptr_t(uint32_t(kExtractBits)));
    std::mt19937 rng(4720);
    int compared = 0;
    for (int it = 0; it < test::Cases(20000); ++it) {
        constexpr int kGuard = 4, kSize = 24;
        uint8_t src[kSize], ours[kSize + 2 * kGuard], image[kSize + 2 * kGuard];
        for (uint8_t& b : src) b = uint8_t(rng());
        for (int k = 0; k < kSize + 2 * kGuard; ++k) ours[k] = image[k] = uint8_t(rng());
        const int offset = int(rng() % 64) - 16;  // negative offsets too: only offset & 7 is used
        const int shift = offset & 7;
        // The insertion reads destination[(shift + count - 1) / 8]: keep it inside the buffer.
        const int count = -shift + int(rng() % 121);
        const bool insert = it % 2 == 0;
        if (insert) {
            h3::res::victor::InsertBits(ours + kGuard, src, offset, count);
            insertImage(image + kGuard, src, offset, count);
        } else {
            h3::res::victor::ExtractBits(ours + kGuard, src, offset, count);
            extractImage(image + kGuard, src, offset, count);
        }
        if (std::memcmp(ours, image, sizeof ours) != 0) {
            char what[96];
            std::snprintf(what, sizeof what, "%s offset %d count %d", insert ? "insert" : "extract", offset, count);
            test::Fail(__FILE__, __LINE__, what);
            return;
        }
        ++compared;
    }
    std::printf("  victor bits: %d compared\n", compared);
}
