// Block D1: HD Mod's loose files on the HD stand (re/notes/hd_mod.md "Block D1"). HD's own hooks run in the image and
// are compared with h3/res/overlay.h and the loaders over it, at 16 bpp (Reference/HD_Stand/game_ui):
//   HdResources_Index       the resolved path of every file name of HD's folders and of every archive name;
//   HdResources_Bitmaps     GetBitmap816 and GetBitmap16 for every .bmp of Common and a sample of the archives' names;
//   HdResources_Sprites     GetSprite for every .def of Common, the frame fixes, missing names and a sample;
//   HdResources_CraftedBmp  HD's two .bmp readers over made files (depths, odd sizes, refused headers);
//   HdResources_LodNotFound ResourceManager::Open with every set of missing archives;
//   HdResources_LodTable    H3.LodTable's sites, its lists, its folder loader over made packs and SoD_SP's own archive;
//   HdResources_PackLoose   made packs in HD's own index (its folder reader): every loader over them;
//   HdResources_TextFiles   HD.Fix.Crit.TextFilesBugs over made crtraits, hctraits and genrltxt files;
//   HdResources_GameDefaults HD.Misc.Misc's setGameDefaults over random registries.
// Each option in both states; every object whole: size, row size, pixels, both palettes, name, type, references.
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <fstream>
#include <random>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "difftest/hd_stand.h"
#include "difftest/ui_stand.h"
#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "h3/core/text.h"
#include "h3/mod/options.h"
#include "difftest/prefs_stand.h"
#include "h3/res/exe_image.h"
#include "h3/res/loader.h"
#include "h3/res/res_types.h"
#include "h3/ui/hd_spell_scroll.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/sprite.h"
#include "test.h"

using namespace h3::res;

namespace {

namespace a {
// ENG addresses (the stand's image)
constexpr uint32_t kGetBitmap816 = 0x55aa10, kGetBitmap16 = 0x55b1e0, kGetSprite = 0x55c9c0, kGetFont = 0x55bd10;
constexpr uint32_t kReportTyped = 0x559750, kReportSprite = 0x559c20;  // fastcall(caller, type, [name])
constexpr uint32_t kSetPath = 0x55a800, kPathString = 0x69e528;
constexpr uint32_t kSetPixelFormat = 0x55a8f0;
constexpr uint32_t kOpen = 0x55a490;     // ResourceManager::Open: fastcall(sprites, bitmaps, [int* error])
constexpr uint32_t kLodOpen = 0x4faf30;  // LODFile::open: thiscall(path, 0), 0 = open
constexpr uint32_t kLodClear = 0x4fac20, kLodRead = 0x4fb1b0;  // LODFile::clear: thiscall(); read: thiscall(to, count)
constexpr uint32_t kPointToSprite = 0x55d160, kPointToBitmap = 0x55d1f0;  // fastcall(name) -> LODFile* or null
constexpr uint32_t kGetPalette = 0x55b5f0, kGetText = 0x55bfe0, kGetSpreadsheet = 0x55c2b0;
constexpr uint32_t kShutDown = 0x4f3d20, kSetGameDefaults = 0x50b690;
constexpr uint32_t kLodSlots = 0x69d8a8, kLodLists = 0x69e570;  // the original's archive objects and list table
}  // namespace a

// HD_SOD.dll (image base 0x01000000) relative addresses
constexpr uint32_t kFileIndexRva = 0x1167c8;  // "HD.Files": vtable slot 0 = path of a name or null
constexpr uint32_t kLoadBmp8Rva = 0xd68b0, kLoadBmp24Rva = 0xd3e30;  // stdcall(name, path) -> resource

const std::vector<uint32_t> kFileHooks = {0x55aa10, 0x55b22a, 0x55ca26, 0x619691};
const std::vector<uint32_t> kFallbackHooks = {0x55c9c0, 0x55caa4, 0x55cb23};
const std::vector<uint32_t> kLodHooks = {0x55a5e6, 0x55a6a1};

uint8_t* HdSod() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }

template <class T>
T F(const uint8_t* obj, int off) {
    T v;
    std::memcpy(&v, obj + off, sizeof(T));
    return v;
}

const char* HdFind(const char* name) {
    void* index = *reinterpret_cast<void**>(HdSod() + kFileIndexRva);
    using Find = const char*(__thiscall*)(void*, const char*);
    return (*reinterpret_cast<Find**>(index))[0](index, name);
}

std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool EndsWith(const std::string& s, const char* tail) {
    const std::string l = Lower(s);
    const size_t n = std::strlen(tail);
    return l.size() >= n && l.compare(l.size() - n, n, tail) == 0;
}

std::string Data() { return hd::HdDir() + "\\_HD3_Data"; }

// The stand's HD folders in HD's order (the stand: the English exe, and its own sod.ini's packs
// ExchangeHeroesCastle and SoD_SP).
FileOverlay StandOverlay() {
    FileOverlay o;
    o.AddFolder(Data() + "\\Common");
    o.AddFolder(Data() + "\\Common\\Fix.Cosmetic");
    o.AddFolder(Data() + "\\Common\\Rus.Fonts");
    o.AddFolder(Data() + "\\Compability\\#sod_en");
    o.AddFolder(Data() + "\\Packs\\ExchangeHeroesCastle");
    o.AddFolder(Data() + "\\Packs\\SoD_SP");
    return o;
}

std::vector<std::string> CommonNames(const char* extension) {
    FileOverlay common;
    common.AddFolder(Data() + "\\Common");
    std::vector<std::string> out;
    for (const auto& [name, path] : common.Files())
        if (EndsWith(name, extension)) out.push_back(name);
    return out;
}

using Miss = std::tuple<std::string, int, std::string>;
std::vector<Miss> g_missing;
void __fastcall RecordMissing(const char* func, int type, const char* name) {
    g_missing.emplace_back(func ? func : "", type, name ? name : "");
}

// A jump at an entry of the image to ours, undone at the end.
struct EntryJump {
    uint8_t* p;
    uint8_t saved[5];
    EntryJump(uint32_t from, const void* to) : p(reinterpret_cast<uint8_t*>(uintptr_t(from))) {
        std::memcpy(saved, p, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(to) - (from + 5));
        p[0] = 0xE9;
        std::memcpy(p + 1, &rel, 4);
    }
    EntryJump(const EntryJump&) = delete;
    EntryJump& operator=(const EntryJump&) = delete;
    ~EntryJump() { std::memcpy(p, saved, 5); }
};

struct ScopedOptions {
    h3::mod::Options saved = h3::mod::Current();
    ~ScopedOptions() { h3::mod::Current() = saved; }
};

// Both sides' loaders over the same archives and folders.
struct Loaders {
    LodSet lods;
    FileOverlay overlay = StandOverlay();
    ResourceCache cache;
    ResourceContext ctx;
    std::vector<Miss> missing;
    uint8_t savedPath[16];
    bool ok = false;

    explicit Loaders(int mode, const std::string& folder = Data() + "\\no such folder") {
        const std::string dir = test::OriginalDir() + "/Data";
        lods.Open(dir);
        if (!lods.Lod(0).IsOpen() || !lods.Lod(1).IsOpen()) return;
        ref::InitRefLods(dir);
        ref::InitRefResourceManager();
        ref::SetRefMode(mode);
        const PixelFormat fmt = PixelFormat::Rgb565();
        ref::CallFast<void>(a::kSetPixelFormat, fmt.rMask, fmt.gMask, fmt.bMask);
        // SetPath to a folder that does not exist: the loaders' disk branch runs (HD's fopen hook sees its names) and
        // finds nothing of its own. The string's fields are detached and put back, as Diff_EarlySetupPrelude does.
        std::memcpy(savedPath, reinterpret_cast<void*>(uintptr_t(a::kPathString)), 16);
        std::memset(reinterpret_cast<void*>(uintptr_t(a::kPathString + 4)), 0, 12);
        const std::string prefix = folder + "\\";
        ref::CallFast<void>(a::kSetPath, prefix.c_str());
        ctx.cache = &cache;
        ctx.lods = &lods;
        ctx.mode = mode;
        ctx.format = fmt;
        ctx.diskPrefix = prefix;
        ctx.overlay = &overlay;
        ctx.onMissing = [this](const char* f, int t, const char* n) { missing.emplace_back(f, t, n); };
        ok = true;
    }
    ~Loaders() {
        if (ok) std::memcpy(reinterpret_cast<void*>(uintptr_t(a::kPathString)), savedPath, 16);
    }
};

void RefRelease(uint8_t* r) { ref::CallThis<void>(F<uint32_t>(F<const uint8_t*>(r, 0), 4), static_cast<void*>(r)); }

std::string Num(const char* what, int64_t image, int64_t ours) {
    return std::string(what) + " " + std::to_string(image) + " vs " + std::to_string(ours);
}

std::string SameHead(const uint8_t* r, const ResourceItem& m, bool type = true) {
    char name[13] = {};
    std::memcpy(name, r + 4, 12);
    if (std::string(name) != m.Name()) return std::string("name ") + name + " vs " + m.Name();
    if (type && F<int32_t>(r, 0x14) != m.Type()) return Num("type", F<int32_t>(r, 0x14), m.Type());
    if (F<int32_t>(r, 0x18) != m.Refs()) return Num("references", F<int32_t>(r, 0x18), m.Refs());
    return "";
}

std::string SamePcx8(const uint8_t* r, const Pcx8Resource& m) {
    const Pcx8& p = m.pcx;
    if (std::string s = SameHead(r, m); !s.empty()) return s;
    if (F<uint32_t>(r, 0x1c) != p.bufSize) return Num("size", F<uint32_t>(r, 0x1c), p.bufSize);
    if (F<int32_t>(r, 0x24) != p.width) return Num("width", F<int32_t>(r, 0x24), p.width);
    if (F<int32_t>(r, 0x28) != p.height) return Num("height", F<int32_t>(r, 0x28), p.height);
    if (F<int32_t>(r, 0x2c) != p.scanline) return Num("row", F<int32_t>(r, 0x2c), p.scanline);
    if (std::memcmp(F<const uint8_t*>(r, 0x30), p.pixels.data(), p.bufSize) != 0) return "pixels";
    // a disk picture leaves its 24-bit palette as the memory was, one the importer refused (0 x 0) the 16-bit one too
    if (m.pal888Undefined && p.bufSize == 0) return "";
    if (std::memcmp(r + 0x50, p.pal16.data(), 0x200) != 0) return "palette 16";
    if (!m.pal888Undefined && std::memcmp(r + 0x26c, p.pal888.data(), 0x300) != 0) return "palette 888";
    return "";
}

// `loose`: a picture of HD's reader, whose type field is left undefined (ours 0) and whose pixels of an odd width end
// before the buffer does (HD leaves the rest undefined).
std::string SamePcx16(const uint8_t* r, const Pcx16Resource& m, bool loose = false) {
    if (std::string s = SameHead(r, m, !loose); !s.empty()) return s;
    if (F<uint32_t>(r, 0x1c) != m.bufSize) return Num("size", F<uint32_t>(r, 0x1c), m.bufSize);
    if (F<int32_t>(r, 0x24) != m.width) return Num("width", F<int32_t>(r, 0x24), m.width);
    if (F<int32_t>(r, 0x28) != m.height) return Num("height", F<int32_t>(r, 0x28), m.height);
    if (F<int32_t>(r, 0x2c) != m.scanline) return Num("row", F<int32_t>(r, 0x2c), m.scanline);
    const size_t n = loose ? size_t(m.width) * size_t(m.height) : m.pixels.size();
    if (n && std::memcmp(F<const uint8_t*>(r, 0x30), m.pixels.data(), n * 2) != 0) return "pixels";
    return "";
}

// The DEF: groups +0x1c {count, capacity, frames}, palettes +0x20 / +0x24, group count +0x28, active flags +0x2c.
std::string SameDef(const uint8_t* r, const Def& m) {
    if (std::string s = SameHead(r, m); !s.empty()) return s;
    if (std::memcmp(F<const uint8_t*>(r, 0x20) + 0x1c, m.pal16.data(), 0x200) != 0) return "palette 16";
    if (std::memcmp(F<const uint8_t*>(r, 0x24) + 0x1c, m.pal888.data(), 0x300) != 0) return "palette 888";
    if (F<int32_t>(r, 0x28) != int32_t(m.groups.size())) return Num("groups", F<int32_t>(r, 0x28), int64_t(m.groups.size()));
    if (F<uint32_t>(r, 0x30) != m.width || F<uint32_t>(r, 0x34) != m.height) return "frame size";
    for (size_t g = 0; g < m.groups.size(); ++g) {
        const bool on = F<const int32_t*>(r, 0x2c)[g] != 0;
        if (on != m.groups[g].active) return "group " + std::to_string(g) + " active";
        if (!on) continue;
        const uint8_t* group = F<const uint8_t* const*>(r, 0x1c)[g];
        const std::vector<DefFrame*>& frames = m.groups[g].frames;
        if (F<int32_t>(group, 0) != int32_t(frames.size())) return Num("frames", F<int32_t>(group, 0), int64_t(frames.size()));
        const uint8_t* const* image = F<const uint8_t* const*>(group, 8);
        for (size_t i = 0; i < frames.size(); ++i) {
            const DefFrame& f = *frames[i];
            const std::string at = "group " + std::to_string(g) + " frame " + std::to_string(i) + ": ";
            if (std::string s = SameHead(image[i], f); !s.empty()) return at + s;
            if (F<uint32_t>(image[i], 0x1c) != f.rawDataSize) return at + "size";
            if (std::memcmp(F<const uint8_t*>(image[i], 0x44), f.data.data(), f.data.size()) != 0) return at + "data";
        }
    }
    return "";
}

std::string FirstMiss(const std::vector<Miss>& m) {
    return m.empty() ? "none" : std::get<0>(m[0]) + " " + std::get<2>(m[0]) + " (" + std::to_string(m.size()) + ")";
}

std::vector<uint32_t> Keep(bool files, bool fallback) {
    std::vector<uint32_t> keep;
    if (files) keep.insert(keep.end(), kFileHooks.begin(), kFileHooks.end());
    if (fallback) keep.insert(keep.end(), kFallbackHooks.begin(), kFallbackHooks.end());
    return keep;
}

template <class T>
void PutAt(std::vector<uint8_t>& d, size_t at, T v) {
    std::memcpy(d.data() + at, &v, sizeof v);
}

// A .bmp file with random rows (padded to 4 bytes) and palette.
std::vector<uint8_t> MakeBmp(std::mt19937& rng, int bits, int32_t w, int32_t h, uint32_t gap, uint32_t compression = 0,
                             uint16_t magic = 0x4d42) {
    const size_t row = (size_t(std::abs(w)) * size_t(bits) + 31) / 32 * 4;
    const uint32_t pixelsAt = 0x36 + (bits == 8 ? 0x400 : 0) + gap;
    std::vector<uint8_t> d(pixelsAt + row * size_t(std::abs(h)));
    for (uint8_t& b : d) b = uint8_t(rng());
    PutAt<uint16_t>(d, 0, magic);
    PutAt<uint32_t>(d, 2, uint32_t(d.size()));
    PutAt<uint32_t>(d, 10, pixelsAt);
    PutAt<uint32_t>(d, 14, 0x28);
    PutAt<int32_t>(d, 18, w);
    PutAt<int32_t>(d, 22, h);
    PutAt<uint16_t>(d, 26, 1);
    PutAt<uint16_t>(d, 28, uint16_t(bits));
    PutAt<uint32_t>(d, 30, compression);
    return d;
}

}  // namespace

TEST(HdResources_Index) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    const FileOverlay mine = StandOverlay();
    std::vector<std::string> names;
    for (const auto& [name, path] : mine.Files()) {
        names.push_back(name);
        std::string upper = name;
        for (char& c : upper) c = char(std::toupper(static_cast<unsigned char>(c)));
        names.push_back(upper);
        names.push_back("some\\folder\\" + name);
    }
    LodSet lods;
    lods.Open(test::OriginalDir() + "/Data");
    for (int l = 0; l < LodSet::kLodCount; ++l)
        if (lods.Lod(l).IsOpen())
            for (const LodEntry& e : lods.Lod(l).Entries()) {
                names.emplace_back(e.name);
                names.push_back(OverlayPictureName(e.name));
            }
    for (const char* n : {"", ".", ".def", "\\", "no such file.bmp", "Common"}) names.emplace_back(n);
    int bad = 0, found = 0;
    for (const std::string& n : names) {
        const char* p = HdFind(n.c_str());
        const std::string* m = mine.Find(n.c_str());
        found += p != nullptr;
        // HD's paths are relative to the game folder or full: the part from _HD3_Data on is compared.
        auto tail = [](const std::string& s) {
            const std::string l = Lower(s);
            const size_t at = l.find("_hd3_data");
            return at == std::string::npos ? l : l.substr(at);
        };
        if ((p != nullptr) != (m != nullptr) || (p && tail(p) != tail(*m)))
            if (bad++ < 12)
                test::Fail(__FILE__, __LINE__, "'" + n + "': HD " + (p ? p : "none") + ", ours " + (m ? *m : "none"));
    }
    std::printf("  %zu names asked, %d in HD's folders, %d differ\n", names.size(), found, bad);
    CHECK_EQ(bad, 0);
    CHECK(found > 500);
}

TEST(HdResources_Bitmaps) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    Loaders s(3);
    if (!s.ok) SKIP("no H3bitmap.lod/H3sprite.lod");
    const EntryJump typed(a::kReportTyped, reinterpret_cast<const void*>(&RecordMissing));
    ScopedOptions options;
    std::vector<std::string> names;
    for (const std::string& n : CommonNames(".bmp")) names.push_back(n.substr(0, n.size() - 3) + "pcx");
    const size_t common = names.size();
    std::set<std::string> cached;
    for (const ref::RefCacheEntry& e : ref::RefCacheItems()) cached.insert(Lower(e.key));
    int step = 0;
    for (const LodEntry& e : s.lods.Lod(0).Entries())
        if (EndsWith(e.name, ".pcx") && step++ % 12 == 0) names.emplace_back(e.name);
    names.emplace_back("no such one.pcx");
    names.emplace_back("ab");
    int bad = 0, compared = 0, loose = 0, messages = 0;
    for (const bool on : {false, true}) {
        h3::mod::Current().hd.commonFiles = on;
        hd::OriginalWith only(Keep(on, false));
        for (size_t i = 0; i < names.size(); ++i) {
            const char* n = names[i].c_str();
            if (cached.count(Lower(names[i].substr(0, 12)))) continue;  // an earlier test's object in the image
            // an archive's picture only as its own depth: the other loader reads past the entry's end
            int entry = -1;
            const int lod = s.lods.Find(3, LodList::Bitmaps, n, &entry);
            const uint32_t type = lod >= 0 ? s.lods.Lod(lod).Entries()[size_t(entry)].type : 0;
            for (const bool deep : {false, true}) {
                if (lod >= 0 && deep != (type == uint32_t(res_type::kBitmap24))) continue;
                g_missing.clear();
                s.missing.clear();
                uint8_t* r[2] = {};
                ResourceItem* m[2] = {};
                std::string why;
                for (int k = 0; k < 2; ++k) {  // the second time from the cache
                    r[k] = ref::CallFast<uint8_t*>(deep ? a::kGetBitmap16 : a::kGetBitmap816, n);
                    m[k] = deep ? static_cast<ResourceItem*>(LoadPcx16(s.ctx, n)) : LoadPcx8(s.ctx, n);
                }
                if (!r[0] || !m[0]) why = (r[0] != nullptr) != (m[0] != nullptr) ? "one side has no picture" : "";
                else if ((r[0] == r[1]) != (m[0] == m[1])) why = "the second call's object";
                else why = deep ? SamePcx16(r[0], *static_cast<Pcx16Resource*>(m[0]), m[0]->Type() == res_type::kNone)
                                : SamePcx8(r[0], *static_cast<Pcx8Resource*>(m[0]));
                if (why.empty() && g_missing != s.missing)
                    why = "messages: " + FirstMiss(g_missing) + " vs " + FirstMiss(s.missing);
                if (!why.empty() && bad++ < 12)
                    test::Fail(__FILE__, __LINE__, std::string(on ? "on " : "off ") + (deep ? "16 " : "8 ") + n + ": " + why);
                ++compared;
                messages += int(g_missing.size());
                if (on && i < common && m[0] && m[0]->Type() == res_type::kNone) ++loose;
                for (int k = 0; k < 2; ++k) {
                    if (r[k]) RefRelease(r[k]);
                    if (m[k]) m[k]->Release(s.cache);
                }
            }
        }
    }
    std::printf("  %d loads compared, %d of %zu pictures of Common from HD's files, %d messages, %d differ\n", compared, loose,
                common, messages, bad);
    CHECK_EQ(bad, 0);
    // a name past 12 characters is looked up cut, in HD too: its file is never found
    int reachable = 0;
    for (size_t i = 0; i < common; ++i) reachable += names[i].size() <= 12 && !cached.count(Lower(names[i]));
    CHECK_EQ(loose, reachable);
    CHECK(loose > 100);
    CHECK_EQ(s.cache.Size(), size_t(0));
}

TEST(HdResources_Sprites) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    Loaders s(3);
    if (!s.ok) SKIP("no H3bitmap.lod/H3sprite.lod");
    const EntryJump sprite(a::kReportSprite, reinterpret_cast<const void*>(&RecordMissing));
    const EntryJump typed(a::kReportTyped, reinterpret_cast<const void*>(&RecordMissing));
    ScopedOptions options;
    std::vector<std::string> names = CommonNames(".def");
    const size_t common = names.size();
    for (const char* n : {"spells.def", "SPELLS.DEF", "CPRSMALL.def", "FlagPort.def", "no such.def", ".def", "", "nothing"})
        names.emplace_back(n);
    std::set<std::string> cached;
    for (const ref::RefCacheEntry& e : ref::RefCacheItems()) cached.insert(Lower(e.key));
    int step = 0;  // not SGTWMTA/B: their frames read past the file
    for (const LodEntry& e : s.lods.Lod(1).Entries())
        if (EndsWith(e.name, ".def") && Lower(e.name).compare(0, 6, "sgtwmt") != 0 && step++ % 40 == 0) names.emplace_back(e.name);
    int bad = 0, compared = 0, messages = 0, skipped = 0;
    for (const bool files : {false, true})
        for (const bool fallback : {false, true}) {
            h3::mod::Current().hd.commonFiles = files;
            h3::mod::Current().hd.defFallback = fallback;
            hd::OriginalWith only(Keep(files, fallback));
            // HD keeps its default.def in a static: one reference held for the state's length on both sides.
            uint8_t* heldImage = files ? ref::CallFast<uint8_t*>(a::kGetSprite, "default.def") : nullptr;
            Def* heldOurs = files ? LoadDef(s.ctx, "default.def") : nullptr;
            for (const std::string& name : names) {
                const char* n = name.c_str();
                if (cached.count(Lower(name.substr(0, 12)))) { ++skipped; continue; }
                if (fallback && !files) {
                    // the archives' default.def: HD's static would keep a released object between states
                    if (!s.lods.Lod(1).IsOpen() || s.lods.Find(3, LodList::Sprites, n) < 0) continue;
                }
                g_missing.clear();
                s.missing.clear();
                uint8_t* r = ref::CallFast<uint8_t*>(a::kGetSprite, n);
                Def* m = LoadDef(s.ctx, n);
                std::string why;
                if (!r || !m) why = (r != nullptr) != (m != nullptr) ? "one side has no sprite" : "";
                else why = SameDef(r, *m);
                if (why.empty() && g_missing != s.missing)
                    why = "messages: " + FirstMiss(g_missing) + " vs " + FirstMiss(s.missing);
                if (!why.empty() && bad++ < 12)
                    test::Fail(__FILE__, __LINE__, std::string(files ? "files " : "") + (fallback ? "fallback " : "") + "'" + name + "': " + why);
                ++compared;
                messages += int(g_missing.size());
                if (r) RefRelease(r);
                if (m) m->Release(s.cache);
            }
            if (heldImage && !fallback) RefRelease(heldImage);  // the fallback state's stays: HD's static points at it
            if (heldOurs) heldOurs->Release(s.cache);
        }
    std::printf("  %d loads compared (%zu sprites of Common), %d messages, %d names skipped, %d differ\n", compared, common,
                messages, skipped, bad);
    CHECK_EQ(bad, 0);
    CHECK_EQ(s.cache.Size(), size_t(0));
}

TEST(HdResources_Font) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    Loaders s(3);
    if (!s.ok) SKIP("no H3bitmap.lod/H3sprite.lod");
    const EntryJump typed(a::kReportTyped, reinterpret_cast<const void*>(&RecordMissing));
    ScopedOptions options;
    int bad = 0;
    for (const bool on : {false, true}) {
        h3::mod::Current().hd.commonFiles = on;
        hd::OriginalWith only(Keep(on, false));
        for (const char* n : {"cham.fnt", "MedFont.fnt", "smalfont.fnt"}) {
            g_missing.clear();
            s.missing.clear();
            uint8_t* r = ref::CallFast<uint8_t*>(a::kGetFont, n);
            Font* m = LoadFont(s.ctx, n);
            std::string why;
            if (!r || !m) why = (r != nullptr) != (m != nullptr) ? "one side has no font" : "";
            else if (std::memcmp(r + 0x1c, &m->Spec(), 0x1020) != 0) why = "descriptor";
            else if (std::memcmp(r + 0x1058, m->palette.data(), 0x200) != 0) why = "palette";
            if (why.empty() && g_missing != s.missing)
                why = "messages: " + FirstMiss(g_missing) + " vs " + FirstMiss(s.missing);
            if (!why.empty()) ++bad, test::Fail(__FILE__, __LINE__, std::string(on ? "on " : "off ") + n + ": " + why);
            if (r) RefRelease(r);
            if (m) m->Release(s.cache);
        }
    }
    CHECK_EQ(bad, 0);
}

TEST(HdResources_CraftedBmp) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / test::TempName("h3_hd_bmp");
    std::filesystem::create_directories(dir);
    const std::string path = (dir / "crafted.bmp").string();
    std::mt19937 rng(1812);
    using Reader = uint8_t*(__stdcall*)(const char*, const char*);
    const Reader read8 = reinterpret_cast<Reader>(HdSod() + kLoadBmp8Rva);
    const Reader read24 = reinterpret_cast<Reader>(HdSod() + kLoadBmp24Rva);
    int bad = 0, pictures = 0, refused = 0;
    const int cases = test::Cases(1200);
    for (int c = 0; c < cases; ++c) {
        const int bits = (c % 12 == 0) ? 32 : (c % 12 == 1) ? 16 : (c % 12 == 2) ? 4 : (c % 2) ? 8 : 24;
        int32_t w = 1 + int32_t(rng() % 70), h = 1 + int32_t(rng() % 40);
        if (c % 17 == 0) h = -h;
        if (c % 23 == 0) w = 0;
        if (c % 29 == 0) h = 0;
        std::vector<uint8_t> d = MakeBmp(rng, bits, w, h, rng() % 3 ? 0 : uint32_t(rng() % 90), c % 19 == 0 ? 1 : 0,
                                         c % 31 == 0 ? uint16_t(0x4d43) : uint16_t(0x4d42));
        if (c % 5 == 0) d.resize(d.size() + rng() % 50);  // trailing bytes
        {
            std::ofstream f(path, std::ios::binary);
            f.write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
        }
        uint8_t* r8 = read8("Crafted picture.pcx", path.c_str());
        uint8_t* r24 = read24("Crafted picture.pcx", path.c_str());
        const std::unique_ptr<Pcx8Resource> m8 = LoadBmp8(path, "Crafted picture.pcx");
        const std::unique_ptr<Pcx16Resource> m24 = LoadBmp16(path, "Crafted picture.pcx");
        std::string why;
        if ((r8 != nullptr) != (m8 != nullptr)) why = "8: one side refuses";
        else if (r8) why = SamePcx8(r8, *m8);
        if (why.empty() && (r24 != nullptr) != (m24 != nullptr)) why = "24: one side refuses";
        else if (why.empty() && r24) why = SamePcx16(r24, *m24, true);
        if (!why.empty() && bad++ < 12)
            test::Fail(__FILE__, __LINE__, std::to_string(bits) + " bits " + std::to_string(w) + "x" + std::to_string(h) + ": " + why);
        (r8 || r24) ? ++pictures : ++refused;
        for (uint8_t* r : {r8, r24})
            if (r) ref::CallThis<void>(F<uint32_t>(F<const uint8_t*>(r, 0), 0), static_cast<void*>(r), 1);  // vDestroy
    }
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::printf("  %d files: %d pictures, %d refused, %d differ\n", cases, pictures, refused, bad);
    CHECK_EQ(bad, 0);
    CHECK(pictures > 0 && refused > 0);
}

namespace {

uint32_t g_missingLods = 0;  // bit i: archive i (LodSet::kFileNames) does not open
std::vector<std::string> g_opened;
int LodIndexOf(const std::string& path) {
    for (int i = 0; i < LodSet::kLodCount; ++i)
        if (EndsWith(path, Lower(LodSet::kFileNames[i]).c_str())) return i;
    return -1;
}
int __fastcall RecordLodOpen(void*, int, const char* path, int) {
    g_opened.emplace_back(path);
    const int i = LodIndexOf(path);
    return i >= 0 && (g_missingLods >> i & 1) ? 1 : 0;
}

}  // namespace

TEST(HdResources_LodNotFound) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    Loaders s(0);
    if (!s.ok) SKIP("no H3bitmap.lod/H3sprite.lod");
    ScopedOptions options;
    int bad = 0, compared = 0, passed = 0;
    for (const bool on : {false, true}) {
        h3::mod::Current().hd.lodNotFoundOff = on;
        hd::OriginalWith only(on ? kLodHooks : std::vector<uint32_t>{});
        const EntryJump open(a::kLodOpen, reinterpret_cast<const void*>(&RecordLodOpen));
        const throwcatch::ThrowCatcher catcher;
        for (int mode = 0; mode < LodSet::kModeCount; ++mode)
            for (uint32_t gone = 0; gone < (1u << LodSet::kLodCount); ++gone)
                for (int which = 1; which < 4; ++which) {
                    const bool sprites = (which & 1) != 0, bitmaps = (which & 2) != 0;
                    ref::SetRefMode(mode);
                    g_missingLods = gone;
                    g_opened.clear();
                    int imageError = -7;
                    const uint32_t ret = throwcatch::CallCatching(a::kOpen, sprites, bitmaps, uint32_t(uintptr_t(&imageError)));
                    const bool imageOk = ret != 0xFFFFFFFF && uint8_t(ret) != 0;
                    if (ret == 0xFFFFFFFF) imageError = int(throwcatch::g_thrown);  // what its catch stores
                    std::vector<std::string> mine;
                    int error = -7;
                    const bool ok = s.lods.OpenArchives(s.ctx.diskPrefix, mode, sprites, bitmaps, &error,
                                                        [&](int i, const std::string& path) {
                                                            mine.push_back(path);
                                                            return !(gone >> i & 1);
                                                        });
                    ++compared;
                    passed += ok && gone;
                    if (ok != imageOk || error != imageError || mine != g_opened)
                        if (bad++ < 8)
                            test::Fail(__FILE__, __LINE__,
                                       std::string(on ? "on" : "off") + " mode " + std::to_string(mode) + " gone " + std::to_string(gone) +
                                           ": image " + std::to_string(imageOk) + "/" + std::to_string(imageError) + "/" +
                                           std::to_string(g_opened.size()) + ", ours " + std::to_string(ok) + "/" + std::to_string(error) +
                                           "/" + std::to_string(mine.size()) + "; first paths " +
                                           (g_opened.empty() ? "-" : g_opened[0]) + " | " + (mine.empty() ? "-" : mine[0]));
                }
    }
    ref::SetRefMode(0);
    std::printf("  %d starts compared, %d go on without an archive, %d differ\n", compared, passed, bad);
    CHECK_EQ(bad, 0);
}

// Block D1 part 2: the packs. HD's plugin H3.LodTable.dll (in SoD_SP's pack) and HD's own index run over made folders.
namespace {

namespace fs = std::filesystem;

// H3.LodTable.dll, relative to its base
constexpr uint32_t kTableSlotsRva = 0x20db8, kTableListsRva = 0x14778, kTableCounterRva = 0x14770;
constexpr uint32_t kTableAddFolderRva = 0x1310;  // stdcall(folder with its last '\')
constexpr int kSlotSize = 400, kSlotArchive = 4, kTableSlots = 1000, kFirstCounter = 8;
constexpr int kListCount = LodSet::kModeCount * 3;
struct ImageList {
    int32_t count;
    int32_t* items;
};

uint8_t* LodTable() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("H3.LodTable.dll")); }
ImageList* TableLists() { return reinterpret_cast<ImageList*>(LodTable() + kTableListsRva); }
int32_t& TableCounter() { return *reinterpret_cast<int32_t*>(LodTable() + kTableCounterRva); }
uint8_t* TableArchive(int slot) { return LodTable() + kTableSlotsRva + slot * kSlotSize + kSlotArchive; }

// The plugin's lists and counter, put back at the end; the archives opened meanwhile are closed.
struct SavedTable {
    int32_t counter = TableCounter();
    std::vector<int32_t> counts;
    std::vector<std::vector<int32_t>> items;
    SavedTable() {
        for (int l = 0; l < kListCount; ++l) {
            const ImageList& list = TableLists()[l];
            counts.push_back(list.count);
            items.emplace_back(list.items, list.items + (l % 3 == int(LodList::Mixed) ? list.count : kTableSlots));
        }
    }
    ~SavedTable() {
        for (int slot = counter + 1; slot <= TableCounter(); ++slot) ref::CallThis<void>(a::kLodClear, TableArchive(slot));
        TableCounter() = counter;
        for (int l = 0; l < kListCount; ++l) {
            TableLists()[l].count = counts[size_t(l)];
            std::copy(items[size_t(l)].begin(), items[size_t(l)].end(), TableLists()[l].items);
        }
    }
};

constexpr uint32_t kIndexAddFolderRva = 0x6a950;  // _HD3_.dll: int thiscall(index, folder)

// HD's file index emptied for a test (its tree's root and count at +4, +8), put back at the end.
struct EmptyIndex {
    uint8_t* index = *reinterpret_cast<uint8_t**>(HdSod() + kFileIndexRva);
    uint8_t saved[8];
    EmptyIndex() {
        std::memcpy(saved, index + 4, 8);
        std::memset(index + 4, 0, 8);
    }
    ~EmptyIndex() { std::memcpy(index + 4, saved, 8); }
    void Add(const std::string& folder) {
        const uint8_t* hd3 = reinterpret_cast<const uint8_t*>(GetModuleHandleA("_HD3_.dll"));
        reinterpret_cast<int(__thiscall*)(void*, const char*)>(uintptr_t(hd3 + kIndexAddFolderRva))(index, folder.c_str());
    }
};

struct TempFolder {
    fs::path path;
    explicit TempFolder(const char* name) : path(fs::temp_directory_path() / test::TempName(name)) {
        std::error_code ec;
        fs::remove_all(path, ec);
        fs::create_directories(path);
    }
    ~TempFolder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void WriteBytesTo(const fs::path& path, const std::vector<uint8_t>& d) {
    fs::create_directories(path.parent_path());
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
}
void WriteText(const fs::path& path, const std::string& s) { WriteBytesTo(path, std::vector<uint8_t>(s.begin(), s.end())); }

struct Packed {
    std::string name;
    LodEntry entry{};  // size, type, packedSize
    std::vector<uint8_t> raw;
};
Packed TextEntry(const std::string& name, const std::string& text) {
    Packed p{name, {}, std::vector<uint8_t>(text.begin(), text.end())};
    p.entry.size = uint32_t(text.size());
    p.entry.type = uint32_t(res_type::kText);
    return p;
}

void WriteArchive(const fs::path& path, std::vector<Packed> entries) {
    std::sort(entries.begin(), entries.end(),
              [](const Packed& x, const Packed& y) { return h3::StrCmpI(x.name.c_str(), y.name.c_str()) < 0; });
    LodHeader header{{'L', 'O', 'D', 0}, 200, uint32_t(entries.size()), {}};
    std::vector<uint8_t> d(sizeof header + entries.size() * sizeof(LodEntry));
    std::memcpy(d.data(), &header, sizeof header);
    for (size_t i = 0; i < entries.size(); ++i) {
        LodEntry e = entries[i].entry;
        std::memset(e.name, 0, sizeof e.name);
        std::memcpy(e.name, entries[i].name.data(), std::min(entries[i].name.size(), sizeof e.name - 1));
        e.offset = uint32_t(d.size());
        std::memcpy(d.data() + sizeof header + i * sizeof e, &e, sizeof e);
        d.insert(d.end(), entries[i].raw.begin(), entries[i].raw.end());
    }
    WriteBytesTo(path, d);
}

std::vector<std::string> ImageLines(const uint8_t* r) {
    std::vector<std::string> out;
    for (char** p = F<char**>(r, 0x20); p != F<char**>(r, 0x24); ++p) out.emplace_back(*p);
    return out;
}
std::vector<std::vector<std::string>> ImageCells(const uint8_t* r) {
    std::vector<std::vector<std::string>> out;
    for (uint8_t** row = F<uint8_t**>(r, 0x20); row != F<uint8_t**>(r, 0x24); ++row) {
        out.emplace_back();
        for (char** c = F<char**>(*row, 4); c != F<char**>(*row, 8); ++c) out.back().emplace_back(*c);
    }
    return out;
}
std::string SameLines(const uint8_t* r, const TextFileResource& m) {
    if (std::string s = SameHead(r, m); !s.empty()) return s;
    const std::vector<std::string> lines = ImageLines(r);
    if (lines.size() != m.text.Count()) return Num("lines", int64_t(lines.size()), int64_t(m.text.Count()));
    for (size_t i = 0; i < lines.size(); ++i)
        if (lines[i] != m.text.Line(i)) return "line " + std::to_string(i) + ": '" + lines[i] + "' vs '" + m.text.Line(i) + "'";
    return "";
}
std::string SameCells(const uint8_t* r, const TextTableResource& m) {
    if (std::string s = SameHead(r, m); !s.empty()) return s;
    const auto cells = ImageCells(r);
    if (cells.size() != m.table.Rows()) return Num("rows", int64_t(cells.size()), int64_t(m.table.Rows()));
    for (size_t y = 0; y < cells.size(); ++y) {
        if (cells[y].size() != m.table.Columns(y)) return "row " + std::to_string(y) + " " + Num("cells", int64_t(cells[y].size()), int64_t(m.table.Columns(y)));
        for (size_t x = 0; x < cells[y].size(); ++x)
            if (cells[y][x] != m.table.Cell(y, x))
                return "cell " + std::to_string(y) + "," + std::to_string(x) + ": '" + cells[y][x] + "' vs '" + m.table.Cell(y, x) + "'";
    }
    return "";
}

enum class Kind { Picture8, Picture16, Sprite, Lines, Cells, Font, Palette };

// One name through one loader of both sides: the whole object and the messages.
std::string CompareLoad(Loaders& s, Kind kind, const char* n) {
    g_missing.clear();
    s.missing.clear();
    uint8_t* r = nullptr;
    ResourceItem* m = nullptr;
    std::string why;
    auto both = [&](uint32_t image, auto* ours, auto same) {
        r = ref::CallFast<uint8_t*>(image, n);
        m = ours;
        if (!r || !m) why = (r != nullptr) != (m != nullptr) ? "one side has no object" : "";
        else why = same(r, *ours);
    };
    switch (kind) {
    case Kind::Picture8: both(a::kGetBitmap816, LoadPcx8(s.ctx, n), [](uint8_t* i, Pcx8Resource& o) { return SamePcx8(i, o); }); break;
    case Kind::Picture16:
        both(a::kGetBitmap16, LoadPcx16(s.ctx, n), [](uint8_t* i, Pcx16Resource& o) { return SamePcx16(i, o, o.Type() == res_type::kNone); });
        break;
    case Kind::Sprite: both(a::kGetSprite, LoadDef(s.ctx, n), [](uint8_t* i, Def& o) { return SameDef(i, o); }); break;
    case Kind::Lines: both(a::kGetText, LoadTextFileCached(s.ctx, n), [](uint8_t* i, TextFileResource& o) { return SameLines(i, o); }); break;
    case Kind::Cells: both(a::kGetSpreadsheet, LoadTextTable(s.ctx, n), [](uint8_t* i, TextTableResource& o) { return SameCells(i, o); }); break;
    case Kind::Font:
        both(a::kGetFont, LoadFont(s.ctx, n), [](uint8_t* i, Font& o) {
            if (std::memcmp(i + 0x1c, &o.Spec(), 0x1020) != 0) return std::string("descriptor");
            return std::string(std::memcmp(i + 0x1058, o.palette.data(), 0x200) != 0 ? "palette" : "");
        });
        break;
    case Kind::Palette:
        both(a::kGetPalette, LoadPalette565(s.ctx, n), [](uint8_t* i, Palette565Resource& o) {
            return std::string(std::memcmp(i + 0x1c, o.colors.data(), 0x200) != 0 ? "colours" : "");
        });
        break;
    }
    if (why.empty() && g_missing != s.missing) why = "messages: " + FirstMiss(g_missing) + " vs " + FirstMiss(s.missing);
    if (r) RefRelease(r);
    if (m) m->Release(s.cache);
    return why;
}

std::set<std::string> CachedNames() {
    std::set<std::string> out;
    for (const ref::RefCacheEntry& e : ref::RefCacheItems()) out.insert(Lower(e.key));
    return out;
}

// The first archive of a list with the name, as the image's lookup answers (-1: none), and the entry's bytes.
int ImageFind(bool sprites, const char* n, size_t size, std::vector<uint8_t>& bytes) {
    uint8_t* lod = ref::CallFast<uint8_t*>(sprites ? a::kPointToSprite : a::kPointToBitmap, n);
    if (!lod) return -1;
    bytes.assign(size, 0);
    if (size) ref::CallThis<int>(a::kLodRead, lod, bytes.data(), int(size));
    return int(lod - TableArchive(0)) / kSlotSize;
}

}  // namespace

TEST(HdResources_LodTable) {
    if (!LodTable()) SKIP("H3.LodTable.dll not loaded");
    // 1. Every site of the plugin only moves an address: the archive objects to its table of 1000, the lists to its own.
    ExeImage exe;
    CHECK(exe.Open(Data() + "\\Heroes3.exe"));
    int sites = 0, slots = 0, lists = 0, bad = 0;
    uint32_t loader = 0;
    {
        std::ifstream csv(std::string(H3_REPO_DIR) + "/re/patchmap/hd_injections.csv");
        for (std::string line; std::getline(csv, line);) {
            if (line.find(",H3.LodTable,") == std::string::npos) continue;
            const uint32_t at = uint32_t(std::strtoul(line.c_str(), nullptr, 16));
            if (line.find(",LoHook,") != std::string::npos) {
                loader = at;
                continue;
            }
            const uint32_t was = exe.U32(at), now = *reinterpret_cast<const uint32_t*>(uintptr_t(at));
            const bool slot = was >= a::kLodSlots && was < a::kLodSlots + LodSet::kLodCount * kSlotSize;
            const bool list = was >= a::kLodLists && was < a::kLodLists + kListCount * sizeof(ImageList);
            const uint32_t base = uint32_t(uintptr_t(LodTable()));
            const uint32_t want = slot ? base + kTableSlotsRva + (was - a::kLodSlots) : base + kTableListsRva + (was - a::kLodLists);
            ++sites;
            slots += slot;
            lists += list;
            if ((slot == list || now != want) && bad++ < 8)
                test::Fail(__FILE__, __LINE__, "site " + std::to_string(at) + ": " + std::to_string(was) + " -> " + std::to_string(now));
        }
    }
    CHECK_EQ(sites, 101);
    CHECK_EQ(loader, 0x4eea79u);
    CHECK_EQ(*reinterpret_cast<const uint8_t*>(uintptr_t(loader)), uint8_t(0xE9));
    CHECK_EQ(bad, 0);
    // 2. Its lists before any pack: the original's.
    CHECK_EQ(TableCounter(), kFirstCounter);
    auto sameLists = [](const LodSet& lods, std::string& why) {
        for (int mode = 0; mode < LodSet::kModeCount; ++mode)
            for (int l = 0; l < 3; ++l) {
                std::vector<int32_t> want;
                if (l != int(LodList::Mixed))
                    for (int i = lods.PackArchives() - 1; i >= 0; --i) want.push_back(LodSet::kFirstPackArchive + i);
                for (int i = 0; i < LodSet::ListSize(mode, LodList(l)); ++i) want.push_back(LodSet::ListItem(mode, LodList(l), i));
                const ImageList& list = TableLists()[mode * 3 + l];
                if (list.count != int(want.size()) || !std::equal(want.begin(), want.end(), list.items)) {
                    why = "mode " + std::to_string(mode) + " list " + std::to_string(l) + ": " + std::to_string(list.count) + " vs " + std::to_string(want.size());
                    return false;
                }
            }
        return true;
    };
    std::string why;
    Loaders s(3);
    if (!s.ok) SKIP("no H3bitmap.lod/H3sprite.lod");
    if (!sameLists(s.lods, why)) test::Fail(__FILE__, __LINE__, "before the packs: " + why);

    // 3. Made packs: the same names as the game's with other contents, names of their own, compressed entries.
    const TempFolder temp("h3_hd_packs");
    auto entryOf = [&](LodList list, const char* from, const std::string& as) {
        int entry = -1;
        const int lod = s.lods.Find(3, list, from, &entry);
        Packed p{as, {}, {}};
        if (lod < 0 || !s.lods.Lod(lod).ReadRaw(entry, p.raw)) test::Fail(__FILE__, __LINE__, std::string("no ") + from);
        else p.entry = s.lods.Lod(lod).Entries()[size_t(entry)];
        return p;
    };
    auto bitmap = [&](const char* from, const char* as) { return entryOf(LodList::Bitmaps, from, as); };
    auto sprite = [&](const char* from, const char* as) { return entryOf(LodList::Sprites, from, as); };
    const fs::path one = temp.path / "One", two = temp.path / "Two", many = temp.path / "Many", limit = temp.path / "Limit";
    WriteArchive(one / "a.lod", {TextEntry("help.txt", "from a\r\nsecond\r\n"), TextEntry("zzboth.txt", "a"), bitmap("bigfont.fnt", "smalfont.fnt"),
                                 sprite("spells.def", "zzcopy.def"), sprite("artifact.def", "resource.def")});
    WriteArchive(one / "b.PAC", {TextEntry("HELP.TXT", "from b\r\n"), TextEntry("zzboth.txt", "b"), bitmap("game.pal", "zzpal.pal")});
    WriteArchive(one / "c.lodx", {TextEntry("zzlodx.txt", "an extension that only begins with lod"), TextEntry("zzboth.txt", "c")});
    WriteArchive(one / "d.lo", {TextEntry("zzlo.txt", "never read"), TextEntry("zzboth.txt", "d")});
    WriteArchive(one / "e.x.Pac", {TextEntry("zzdots.txt", "two dots")});
    WriteArchive(one / ".lod", {TextEntry("zzdot.txt", "never read")});
    WriteArchive(one / "nodot", {TextEntry("zznodot.txt", "never read")});
    WriteArchive(one / ".hidden.lod", {TextEntry("zzhidden.txt", "HD's index leaves the name out")});
    WriteArchive(one / "z.lod", {TextEntry("zzshadow.txt", "the later pack's file of this name is opened instead")});
    WriteArchive(two / "z.lod", {TextEntry("zztwice.txt", "opened for both packs")});
    WriteText(one / "f_empty.lod", "");
    WriteText(one / "g_short.lod", "LOD");
    WriteText(one / "h_noise.lod", std::string(0x5c, '\0'));
    fs::create_directories(one / "i_folder.lod");
    WriteText(one / "help.txt", "a loose file: not the plugin's");
    WriteArchive(two / "t.lod", {TextEntry("help.txt", "from the second pack\r\n"), bitmap("smalfont.fnt", "zzfont.fnt")});
    constexpr int kMany = 300, kLimit = 5;
    std::vector<std::string> names;
    for (int i = 0; i < kMany; ++i) {
        const std::string n = std::to_string(1000 + i).substr(1);
        WriteArchive(many / ("p" + n + ".lod"), {TextEntry("zzmany.txt", "archive " + n), TextEntry("zz" + n + ".txt", n)});
        names.push_back("zz" + n + ".txt");
    }
    for (int i = 0; i < kLimit; ++i) WriteArchive(limit / ("q" + std::to_string(i) + ".lod"), {TextEntry("zzlimit.txt", std::to_string(i))});
    for (const char* n : {"help.txt", "HELP.TXT", "zzboth.txt", "zzlodx.txt", "zzlo.txt", "zzdots.txt", "zzdot.txt", "zznodot.txt", "zzmany.txt",
                          "zzpal.pal", "zzfont.fnt", "smalfont.fnt", "zzcopy.def", "resource.def", "zzlimit.txt", "zzhidden.txt", "zzshadow.txt", "zztwice.txt", "no such name", ""})
        names.emplace_back(n);
    const std::string own = Data() + "\\Packs\\SoD_SP";
    for (const auto& file : fs::directory_iterator(own)) {
        LodArchive lod;
        if (LodSet::IsPackArchiveName(file.path().filename().string()) && lod.Open(file.path().string()))
            for (const LodEntry& e : lod.Entries()) names.emplace_back(e.name);
    }
    const size_t packNames = names.size();
    int step = 0;
    for (int l = 0; l < LodSet::kLodCount; ++l)
        for (const LodEntry& e : s.lods.Lod(l).Entries())
            if (step++ % 9 == 0) names.emplace_back(e.name);

    const EntryJump typed(a::kReportTyped, reinterpret_cast<const void*>(&RecordMissing));
    const EntryJump spriteReport(a::kReportSprite, reinterpret_cast<const void*>(&RecordMissing));
    ScopedOptions options;
    // The plugin opens a bare name in the current folder: HD's fopen hook finds the pack's file by it in HD's index.
    h3::mod::Current().hd.commonFiles = true;
    hd::OriginalWith only(Keep(true, false));
    EmptyIndex index;
    FileOverlay packFiles;
    for (const std::string& folder : {one.string(), many.string(), two.string(), own, limit.string()}) {
        index.Add(folder);
        packFiles.AddFolder(folder);
    }
    s.ctx.overlay = nullptr;
    s.ctx.packs = &packFiles;
    s.lods.looseArchive = [&packFiles](const char* n) { return packFiles.Find(n); };
    const std::set<std::string> cached = CachedNames();
    const SavedTable saved;
    using AddFolder = void(__stdcall*)(const char*);
    const AddFolder addFolder = reinterpret_cast<AddFolder>(LodTable() + kTableAddFolderRva);
    int asked = 0, fromPacks = 0, objects = 0;
    // every name in every mode: the archive that answers and the entry's bytes; in mode 3 the decoded object too
    auto compareNames = [&](const std::string& state) {
        for (int mode = 0; mode < LodSet::kModeCount; ++mode) {
            ref::SetRefMode(mode);
            s.ctx.mode = mode;
            for (const std::string& name : names)
                for (const bool sprites : {false, true}) {
                    int entry = -1;
                    const int mine = s.lods.Find(mode, sprites ? LodList::Sprites : LodList::Bitmaps, name.c_str(), &entry);
                    std::vector<uint8_t> ours, theirs;
                    if (mine >= 0) s.lods.Lod(mine).Read(entry, ours);
                    const int image = ImageFind(sprites, name.c_str(), ours.size(), theirs);
                    ++asked;
                    fromPacks += mine >= LodSet::kFirstPackArchive;
                    if ((image != mine || ours != theirs) && bad++ < 12)
                        test::Fail(__FILE__, __LINE__, state + ", mode " + std::to_string(mode) + " '" + name + "': archive " + std::to_string(image) + " vs " + std::to_string(mine));
                }
        }
        for (size_t i = 0; i < packNames; ++i) {
            const char* n = names[i].c_str();
            if (cached.count(Lower(names[i].substr(0, 12)))) continue;
            int entry = -1;
            const int lod = s.lods.Find(3, LodList::Bitmaps, n, &entry);
            const uint32_t type = lod >= 0 ? s.lods.Lod(lod).Entries()[size_t(entry)].type : 0;
            Kind kind = Kind::Lines;
            if (EndsWith(names[i], ".pcx")) kind = type == uint32_t(res_type::kBitmap24) ? Kind::Picture16 : Kind::Picture8;
            else if (EndsWith(names[i], ".def")) kind = Kind::Sprite;
            else if (EndsWith(names[i], ".fnt") && lod >= 0) kind = Kind::Font;
            else if (EndsWith(names[i], ".pal")) kind = Kind::Palette;
            else if (!EndsWith(names[i], ".txt")) continue;
            for (const Kind k : {kind, kind == Kind::Lines ? Kind::Cells : kind}) {
                const std::string d = CompareLoad(s, k, n);
                ++objects;
                if (!d.empty() && bad++ < 12) test::Fail(__FILE__, __LINE__, state + " '" + names[i] + "': " + d);
                if (k != Kind::Lines) break;
            }
        }
    };
    compareNames("no packs");
    CHECK_EQ(fromPacks, 0);
    const std::pair<const char*, std::string> packs[] = {
        {"One", one.string()}, {"missing", (temp.path / "none").string()}, {"Many", many.string()}, {"Two", two.string()}, {"SoD_SP", own}};
    for (const auto& [state, folder] : packs) {
        addFolder((folder + "\\").c_str());
        s.lods.AddPackFolder(folder);
        CHECK_EQ(TableCounter(), kFirstCounter + s.lods.PackArchives());
        if (!sameLists(s.lods, why)) test::Fail(__FILE__, __LINE__, std::string(state) + ": " + why);
        compareNames(state);
    }
    CHECK(fromPacks > 1000);
    // 4. The table's end: HD's last archive in the lists is number 999, ours the same. (On the way there HD's own exe
    // runs out of open files: its C library has 512.)
    const int opened = TableCounter();
    TableCounter() = LodSet::kArchiveLimit - 3;
    const int first0 = TableLists()[0].items[0];
    addFolder((limit.string() + "\\").c_str());
    CHECK_EQ(TableLists()[0].items[0], LodSet::kArchiveLimit - 1);
    CHECK_EQ(TableLists()[0].items[2], first0);
    for (int slot = LodSet::kArchiveLimit - 2; slot < LodSet::kArchiveLimit; ++slot) ref::CallThis<void>(a::kLodClear, TableArchive(slot));
    if (TableCounter() == LodSet::kArchiveLimit) ref::CallThis<void>(a::kLodClear, TableArchive(LodSet::kArchiveLimit));
    TableCounter() = opened;
    ref::SetRefMode(3);
    std::printf("  %d sites (%d slots, %d lists); %zu names, %d lookups (%d from packs), %d objects, %d differ\n", sites, slots, lists, names.size(),
                asked, fromPacks, objects, bad);
    CHECK_EQ(bad, 0);
    CHECK_EQ(s.cache.Size(), size_t(0));
}

namespace {

// A ZSoft PCX, 8 bits: every byte below 0xc0, so each is its own run.
std::vector<uint8_t> MakePcx(std::mt19937& rng, int w, int h) {
    std::vector<uint8_t> d(128);
    d[0] = 10, d[1] = 5, d[2] = 1, d[3] = 8;
    PutAt<uint16_t>(d, 8, uint16_t(w - 1));
    PutAt<uint16_t>(d, 10, uint16_t(h - 1));
    d[65] = 1;
    PutAt<uint16_t>(d, 66, uint16_t(w));
    PutAt<uint16_t>(d, 68, 1);
    for (int i = 0; i < w * h; ++i) d.push_back(uint8_t(rng() % 0xc0));
    d.push_back(12);
    for (int i = 0; i < 768; ++i) d.push_back(uint8_t(rng()));
    return d;
}

}  // namespace

TEST(HdResources_PackLoose) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    const TempFolder temp("h3_hd_loose");
    const fs::path data = temp.path / "Data", common = temp.path / "Common", one = temp.path / "One", two = temp.path / "Two";
    fs::create_directories(data);
    Loaders s(3, data.string());
    if (!s.ok) SKIP("no H3bitmap.lod/H3sprite.lod");
    std::mt19937 rng(515);
    auto raw = [&](LodList list, const char* n) {
        std::vector<uint8_t> d;
        int entry = -1;
        const int lod = s.lods.Find(3, list, n, &entry);
        if (lod < 0 || !s.lods.Lod(lod).Read(entry, d)) test::Fail(__FILE__, __LINE__, std::string("no ") + n);
        return d;
    };
    // the same name in Common and both packs, in one of them, in the game's folder too
    int at = 0;
    for (const fs::path& f : {common, one, two}) {
        ++at;
        WriteBytesTo(f / "zzall.bmp", MakeBmp(rng, 8, 10 + at, 7, 0));
        WriteBytesTo(f / "zzdeep.bmp", MakeBmp(rng, 24, 10 + at, 5, 0));
        WriteText(f / "zzall.txt", "file " + std::to_string(at) + "\tx\r\n1\t2\r\n");
        WriteText(f / "RMG.TXT", "template " + std::to_string(at) + "\t1\r\n");
    }
    WriteBytesTo(common / "zz1.bmp", MakeBmp(rng, 8, 9, 9, 0));
    WriteBytesTo(one / "ZZ2.BMP", MakeBmp(rng, 8, 8, 9, 0));
    WriteText(one / "zz1.txt", "only in One\r\n");
    WriteText(data / "zz1.txt", "the game's folder\r\n");
    WriteText(data / "zzdata.txt", "only in the game's folder\r\n");
    WriteText(one / ".zzdot.txt", "names that begin with a dot are left out\r\n");
    WriteText(one / "Inner" / "zzinner.txt", "folders inside are left out\r\n");
    WriteBytesTo(one / "zz.def", raw(LodList::Sprites, "spells.def"));
    WriteBytesTo(two / "zz.def", raw(LodList::Sprites, "artifact.def"));
    WriteBytesTo(two / "zz.fnt", raw(LodList::Bitmaps, "bigfont.fnt"));
    WriteBytesTo(two / "zz.pal", raw(LodList::Bitmaps, "game.pal"));
    WriteBytesTo(two / "zzpack.pcx", MakePcx(rng, 6, 4));  // only the pack has it: the importer does not find it
    WriteBytesTo(two / "zzdisk.pcx", MakePcx(rng, 6, 4));  // the game's folder has it too: that one is read
    WriteBytesTo(data / "zzdisk.pcx", MakePcx(rng, 8, 6));
    WriteBytesTo(data / "zzown.pcx", MakePcx(rng, 4, 4));

    struct Case {
        Kind kind;
        const char* name;
    };
    const Case cases[] = {
        {Kind::Picture8, "zzall.pcx"}, {Kind::Picture8, "zz1.pcx"}, {Kind::Picture8, "zz2.pcx"}, {Kind::Picture8, "zzpack.pcx"},
        {Kind::Picture8, "zzdisk.pcx"}, {Kind::Picture8, "zzown.pcx"}, {Kind::Picture8, "zznone.pcx"}, {Kind::Picture16, "zzdeep.pcx"},
        {Kind::Picture16, "zzpack.pcx"}, {Kind::Lines, "zzall.txt"}, {Kind::Cells, "zzall.txt"}, {Kind::Lines, "zz1.txt"},
        {Kind::Lines, "ZZ1.TXT"}, {Kind::Lines, "zzdata.txt"}, {Kind::Lines, ".zzdot.txt"}, {Kind::Lines, "zzinner.txt"},
        {Kind::Lines, "zznone.txt"}, {Kind::Cells, "rmg.txt"}, {Kind::Lines, "help.txt"}, {Kind::Sprite, "zz.def"},
        {Kind::Sprite, "zznone.def"}, {Kind::Font, "zz.fnt"}, {Kind::Palette, "zz.pal"}, {Kind::Palette, "zznone.pal"}};
    const EntryJump typed(a::kReportTyped, reinterpret_cast<const void*>(&RecordMissing));
    const EntryJump spriteReport(a::kReportSprite, reinterpret_cast<const void*>(&RecordMissing));
    ScopedOptions options;
    const std::set<std::string> cached = CachedNames();
    const std::vector<std::vector<fs::path>> orders = {{}, {one}, {two}, {one, two}, {two, one}, {one, temp.path / "none", two}, {two, one, two}};
    int bad = 0, compared = 0;
    for (const bool files : {false, true})
        for (const auto& packs : orders) {
            if (!files && !packs.empty()) continue;  // HD has no packs without its file index
            h3::mod::Current().hd.commonFiles = files;
            FileOverlay commonFiles, packFiles;
            EmptyIndex index;
            commonFiles.AddFolder(common.string());
            index.Add(common.string());
            for (const fs::path& p : packs) {
                packFiles.AddFolder(p.string());
                index.Add(p.string());
            }
            s.ctx.overlay = &commonFiles;
            s.ctx.packs = packs.empty() ? nullptr : &packFiles;
            hd::OriginalWith only(Keep(files, false));
            for (const Case& c : cases) {
                if (cached.count(Lower(c.name))) continue;
                const std::string why = CompareLoad(s, c.kind, c.name);
                ++compared;
                if (!why.empty() && bad++ < 12)
                    test::Fail(__FILE__, __LINE__, std::string(files ? "on, " : "off, ") + std::to_string(packs.size()) + " packs, kind " +
                                                       std::to_string(int(c.kind)) + " '" + c.name + "': " + why);
            }
        }
    // The real packs of the stand's folder that hold loose files, every name of theirs, over HD's own Common.
    int real = 0, names = 0;
    for (const auto& folder : fs::directory_iterator(Data() + "\\Packs")) {
        FileOverlay commonFiles, packFiles;
        if (!folder.is_directory() || packFiles.AddFolder(folder.path().string()) == 0) continue;
        EmptyIndex index;
        commonFiles.AddFolder(Data() + "\\Common");
        index.Add(Data() + "\\Common");
        index.Add(folder.path().string());
        s.ctx.overlay = &commonFiles;
        s.ctx.packs = &packFiles;
        h3::mod::Current().hd.commonFiles = true;
        hd::OriginalWith only(Keep(true, false));
        ++real;
        for (const auto& [name, path] : packFiles.Files()) {
            std::vector<Case> todo;
            std::string asked = name;
            if (EndsWith(name, ".txt")) todo = {{Kind::Lines, ""}, {Kind::Cells, ""}};
            else if (EndsWith(name, ".def")) todo = {{Kind::Sprite, ""}};
            else if (EndsWith(name, ".fnt")) todo = {{Kind::Font, ""}};
            else if (EndsWith(name, ".bmp")) {
                asked = name.substr(0, name.size() - 3) + "pcx";
                // a picture the reader refuses goes on to the archives: only as the archive's own depth
                int entry = -1;
                const int lod = s.lods.Find(3, LodList::Bitmaps, asked.c_str(), &entry);
                const bool deep = lod >= 0 && s.lods.Lod(lod).Entries()[size_t(entry)].type == uint32_t(res_type::kBitmap24);
                todo = {{deep ? Kind::Picture16 : Kind::Picture8, ""}};
            }
            if (todo.empty() || cached.count(Lower(asked.substr(0, 12)))) continue;
            ++names;
            for (const Case& c : todo) {
                const std::string why = CompareLoad(s, c.kind, asked.c_str());
                ++compared;
                if (!why.empty() && bad++ < 12) test::Fail(__FILE__, __LINE__, folder.path().filename().string() + " '" + asked + "': " + why);
            }
        }
    }
    s.ctx.overlay = nullptr;
    s.ctx.packs = nullptr;
    std::printf("  %d loads compared over %zu orders of made packs and %d real ones (%d names), %d differ\n", compared, orders.size(), real, names, bad);
    CHECK_EQ(bad, 0);
    CHECK_EQ(s.cache.Size(), size_t(0));
}

namespace {

int g_shutDowns = 0;
void __cdecl CountShutDown() { ++g_shutDowns; }

// The reference file HD keeps in the cache, dropped on both sides so that the next case reads its own.
void DropReference(Loaders& s) {
    const char kReference[] = "genrltxt.rus";
    for (const ref::RefCacheEntry& e : ref::RefCacheItems())
        if (Lower(e.key) == kReference) {
            uint8_t* r = static_cast<uint8_t*>(const_cast<void*>(static_cast<const void*>(e.item)));
            for (int refs = F<int32_t>(r, 0x18); refs > 0; --refs) RefRelease(r);
            break;
        }
    if (ResourceItem* m = s.cache.Find(kReference))
        for (int refs = m->Refs(); refs > 0; --refs) m->Release(s.cache);
}

std::string RandomLine(std::mt19937& rng) {
    static const char* const kParts[] = {"%s", "%d", "%s", "%d", "%%", "%", "%i", " of ", "gold", "", "%s's ", "\xcf\xf0\xe8\xe2\xe5\xf2"};
    std::string s;
    for (uint32_t n = rng() % 5; n > 0; --n) s += kParts[rng() % (sizeof kParts / sizeof *kParts)];
    return s;
}

}  // namespace

TEST(HdResources_TextFiles) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    const TempFolder data("h3_hd_texts");
    Loaders s(3, data.path.string());
    if (!s.ok) SKIP("no H3bitmap.lod/H3sprite.lod");
    const EntryJump typed(a::kReportTyped, reinterpret_cast<const void*>(&RecordMissing));
    ScopedOptions options;
    h3::mod::Current().hd.commonFiles = false;
    int tooShort = 0;
    s.ctx.onGeneralTextTooShort = [&tooShort] { ++tooShort; };
    const std::set<std::string> cached = CachedNames();
    for (const char* n : {"crtraits.txt", "hctraits.txt", "genrltxt.txt"})
        if (cached.count(n)) SKIP("an earlier test left a text file in the image's cache");
    DropReference(s);
    std::mt19937 rng(25);
    int bad = 0, changed = 0, stops = 0;
    const int cases = test::Cases(1200);
    for (int c = 0; c < cases; ++c) {
        // crtraits: up to 32 columns, "Plural2" somewhere in row 1 (or not), rows of different lengths
        const int columns = 20 + int(rng() % 13), third = int(rng() % uint32_t(columns + 3));
        std::string creatures;
        for (int row = 0, rows = 1 + int(rng() % 6); row < rows; ++row) {
            const int cells = c % 3 || row == 1 ? columns : 1 + int(rng() % 34);
            for (int col = 0; col < cells; ++col) {
                if (col) creatures += '\t';
                creatures += row == 1 && col == third ? (rng() % 2 ? "Plural2" : "plural2 name") : std::to_string(row * 100 + col);
            }
            creatures += "\r\n";
        }
        WriteText(data.path / "crtraits.txt", creatures);
        std::string heroes;
        for (int row = 0, rows = int(rng() % 8); row < rows; ++row) {
            for (int col = 0, cells = 1 + int(rng() % 4); col < cells; ++col) {
                if (col) heroes += '\t';
                heroes += std::to_string(rng() % 9) + (rng() % 2 ? "," : ".") + std::to_string(rng() % 99) + (rng() % 4 ? "" : ",5");
            }
            heroes += "\r\n";
        }
        WriteText(data.path / "hctraits.txt", heroes);
        std::string general, reference;
        const int lines = 1 + int(rng() % 12), right = c % 5 ? 1 + int(rng() % uint32_t(lines)) : 1 + int(rng() % 14);
        for (int i = 0; i < std::max(lines, right); ++i) {
            const std::string line = RandomLine(rng);
            if (i < lines) general += line + "\r\n";
            if (i < right) reference += (rng() % 2 ? line : RandomLine(rng)) + "\r\n";
        }
        WriteText(data.path / "genrltxt.txt", general);
        std::error_code ec;
        if (c % 11 == 0) fs::remove(data.path / "GENRLTXT.RUS", ec);
        else WriteText(data.path / "GENRLTXT.RUS", reference);
        for (const bool on : {false, true}) {
            h3::mod::Current().hd.textFilesBugs = on;
            hd::OriginalWith only(on ? std::vector<uint32_t>{a::kGetText, a::kGetSpreadsheet} : std::vector<uint32_t>{});
            const EntryJump shutDown(a::kShutDown, reinterpret_cast<const void*>(&CountShutDown));  // over HD's own hook there
            g_shutDowns = tooShort = 0;
            auto compare = [&](Kind kind, const char* name) {
                const std::string why = CompareLoad(s, kind, name);
                if (!why.empty() && bad++ < 12) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + (on ? " on " : " off ") + name + ": " + why);
            };
            compare(Kind::Cells, "crtraits.txt");
            compare(Kind::Cells, "HCTRAITS.TXT");
            compare(Kind::Lines, "genrltxt.txt");
            if (!on) compare(Kind::Cells, "zz.txt");  // on: HD reads the missing table's fields and faults; ours: none
            if (g_shutDowns != tooShort && bad++ < 12)
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + Num("stops", g_shutDowns, tooShort));
            stops += g_shutDowns;
            if (on) {
                if (TextTableResource* t = LoadTextTable(s.ctx, "crtraits.txt")) {
                    changed += t->table.Rows() > 1 && columns > 25 && third < columns;
                    t->Release(s.cache);
                }
            }
            DropReference(s);
        }
    }
    std::printf("  %d sets of files, both states: %d with a third plural column, %d stops, %d differ\n", cases, changed, stops, bad);
    CHECK_EQ(bad, 0);
    CHECK(changed > 0 && stops > 0);

    // The shipped files as HD serves them: the game's genrltxt.txt against HD's own reference, and the two tables.
    h3::mod::Current().hd.commonFiles = true;
    h3::mod::Current().hd.textFilesBugs = true;
    for (const char* n : {"crtraits.txt", "hctraits.txt", "genrltxt.txt", "GENRLTXT.RUS"}) {
        std::error_code ec;
        fs::remove(data.path / n, ec);
    }
    std::vector<uint32_t> keep = Keep(true, false);
    keep.insert(keep.end(), {a::kGetText, a::kGetSpreadsheet});
    hd::OriginalWith only(keep);
    for (const auto& [kind, name] : {std::pair{Kind::Cells, "crtraits.txt"}, std::pair{Kind::Cells, "hctraits.txt"}, std::pair{Kind::Lines, "genrltxt.txt"}}) {
        const std::string why = CompareLoad(s, kind, name);
        if (!why.empty()) test::Fail(__FILE__, __LINE__, std::string("shipped ") + name + ": " + why);
    }
    CHECK(s.cache.Find("genrltxt.rus") != nullptr);
    DropReference(s);
    CHECK_EQ(s.cache.Size(), size_t(0));
}

TEST(HdResources_GameDefaults) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    // HD's own hooks of the import table go back after the fake registry
    constexpr uint32_t kImports = 0x63a000;
    constexpr size_t kImportsSize = 0x600;
    std::vector<uint8_t> imports(kImportsSize);
    std::memcpy(imports.data(), reinterpret_cast<const void*>(uintptr_t(kImports)), kImportsSize);
    int bad = 0, set = 0;
    {
        prefstand::Hooks hooks;
        CHECK(hooks.ok);
        const prefstand::SavedPrefsGlobals savedGlobals;
        ScopedOptions options;
        std::mt19937 rng(50);
        const int cases = test::Cases(1200);
        for (const bool on : {false, true}) {
            h3::mod::Current().hd.firstRunDefaults = on;
            hd::OriginalWith only(on ? std::vector<uint32_t>{a::kSetGameDefaults} : std::vector<uint32_t>{});
            for (int n = 0; n < cases; ++n) {
                prefstand::FakeHost theirs, ours;
                theirs.cwd = "C:\\Games\\Heroes" + std::to_string(rng() % 100);
                prefstand::RandomRegistry(theirs, rng, theirs.cwd);
                theirs.time = rng() % 100000;
                ours.keyExists = theirs.keyExists;
                ours.createDenied = theirs.createDenied;
                ours.values = theirs.values;
                ours.cwd = theirs.cwd;
                ours.time = theirs.time;
                const bool fresh = !theirs.values.count("Music Volume");
                h3::game::Prefs p;
                prefstand::Seed(p, rng);
                const uint32_t seed = rng();
                ref::CallCdecl<void>(prefstand::a::kSrand, seed);
                h3::Random mine;
                mine.Seed(seed);
                prefstand::g_host = &theirs;
                if (n % 2) ref::CallFast<void>(prefstand::a::kReadPrefs);
                else ref::CallFast<void>(a::kSetGameDefaults);
                prefstand::g_host = nullptr;
                if (n % 2) h3::game::ReadPrefs(p, ours, mine);
                else h3::game::SetGameDefaults(p, ours, mine);
                prefstand::Snapshot st = prefstand::TheirSnapshot();
                const prefstand::Snapshot so = prefstand::OurSnapshot(p);
                st.cdPath = so.cdPath;  // the ENG reader copies another length (Diff_Prefs)
                set += on && (n % 2 == 0 || fresh);
                if ((theirs.log != ours.log || !(st == so) || theirs.values != ours.values) && bad++ < 6)
                    test::Fail(__FILE__, __LINE__, std::string(on ? "on" : "off") + " case " + std::to_string(n) + ": " +
                                                       prefstand::Describe(theirs.log, ours.log) + "; " + prefstand::DescribeBytes(st.config, so.config));
            }
        }
        std::printf("  %d registries in both states, HD's values set %d times, %d differ\n", cases, set, bad);
    }
    DWORD old = 0;
    VirtualProtect(reinterpret_cast<void*>(uintptr_t(kImports)), kImportsSize, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(reinterpret_cast<void*>(uintptr_t(kImports)), imports.data(), kImportsSize);
    CHECK_EQ(bad, 0);
    CHECK(set > 0);
}

// Block B2 part 2: HD.UI.Ext.SpellScroll's pictures. HD_SOD 0x01039830 makes "def.SpScrArt" from SpellScr.def
// (h3/ui/hd_spell_scroll.h); its static (HD_SOD +0x116ac0) is compared with HdSpellScrollPictures over our SpellScr.def,
// every frame whole: size, row size, type and every byte of the rows. 16 bits on game_ui; 32 bits on game_tc32
// (HD.True32: the image's mode byte 0x5fa22b == 4). The stand's start-up does not reach the builder: it runs here, after
// the image's decoders get the values its CRT would give them (uistand::PrepareImageDecoders: the general RLE's opaque
// run code; without it the image draws SpellScr's frames as all shadow). The builder also points artifact.def's vtable
// at HD's (0x01114604); the image's is put back after it.
namespace {

constexpr uint32_t kSpScrArtRva = 0x116ac0, kSpScrArtBuildRva = 0x39830;
constexpr uint32_t kTrue32Mode = 0x5fa22b;
constexpr uint8_t kTrue32On = 4;
constexpr int32_t kSpScrArtSize = 0x2c, kPictureType = 0x12;

// The frames as the game draws them, through HD's CSpriteFrame::Draw (HiHook 0x47be90): CSprite::Draw (a widget) and
// CSprite::DrawPointer (a scroll held under the pointer) over noise, partly outside the surface too.
void CompareSpellScrollDrawing(const uint8_t* image, const std::vector<h3::ui::HdPicture>& pictures, bool deep) {
    using h3::ui::Bitmap16;
    constexpr ref::Addr kDraw = {0x47b610, 0}, kDrawPointer = {0x47b7d0, 0};
    constexpr int kSide = 64;
    struct Depth {
        bool saved = Bitmap16::deep;
        ~Depth() { Bitmap16::deep = saved; }
    } depth;
    Bitmap16::deep = deep;
    const std::unique_ptr<h3::res::Def> def = h3::ui::HdSpellScrollDef(pictures);
    const BlendMasks masks = BlendMasks::FromFormat(PixelFormat::Rgb565());
    std::mt19937 r(0x47be90);
    int bad = 0, drawn = 0;
    for (int i = 0; i < int(pictures.size()); ++i)
        for (const bool pointer : {false, true})
            for (int k = 0; k < 4; ++k) {
                Bitmap16 theirs(kSide, kSide), mine(kSide, kSide);
                const size_t size = size_t(theirs.Pitch()) * kSide;
                uint8_t* const a = theirs.Bytes(0, 0);
                uint8_t* const b = mine.Bytes(0, 0);
                for (size_t n = 0; n < size; ++n) a[n] = b[n] = uint8_t(r());
                const std::vector<uint8_t> before(a, a + size);
                const int dx = k ? int(r() % 100) - 45 : 0, dy = k ? int(r() % 100) - 43 : 0;
                void* const self = const_cast<uint8_t*>(image);
                if (pointer) {
                    // HD takes the picture's row size for its height and reads on past its end: the surface ends there.
                    const int rows = std::min(kSide, dy + int(kSpScrArtSize));
                    ref::CallThis<void>(kDrawPointer, self, i, static_cast<void*>(a), dx, dy, kSide, rows, theirs.Pitch(), 0);
                    h3::ui::SpriteDrawPointer(*def, masks, i, mine, dx, dy, false);
                } else {
                    ref::CallThis<void>(kDraw, self, 0, i, 0, 0, int(kSpScrArtSize), int(kSpScrArtSize), static_cast<void*>(a), dx,
                                        dy, kSide, kSide, theirs.Pitch(), 0, 1);
                    h3::ui::SpriteDraw(*def, masks, 0, i, 0, 0, kSpScrArtSize, kSpScrArtSize, mine, dx, dy, false, true);
                }
                drawn += std::memcmp(a, before.data(), size) != 0;
                if (std::memcmp(a, b, size) != 0 && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, "frame " + std::to_string(i) + (pointer ? " as the pointer" : " in a widget") + " at " +
                                                       std::to_string(dx) + "," + std::to_string(dy));
            }
    std::printf("  %d drawings that show, %d differ\n", drawn, bad);
    CHECK_EQ(bad, 0);
    CHECK(drawn > int(pictures.size()) * 4);
}

void CompareSpellScroll() {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    Loaders s(3);
    if (!s.ok) SKIP("no H3bitmap.lod/H3sprite.lod");
    uistand::PrepareImageDecoders();
    const bool deep = *reinterpret_cast<const uint8_t*>(uintptr_t(kTrue32Mode)) == kTrue32On;
    const uint8_t* image = *reinterpret_cast<const uint8_t* const*>(HdSod() + kSpScrArtRva);
    const bool built = !image;
    if (!image) {
        uint8_t* artifacts = ref::CallFast<uint8_t*>(a::kGetSprite, "artifact.def");
        const uint32_t vtable = artifacts ? F<uint32_t>(artifacts, 0) : 0;
        reinterpret_cast<void(__cdecl*)()>(HdSod() + kSpScrArtBuildRva)();
        if (artifacts) {
            std::memcpy(artifacts, &vtable, 4);
            RefRelease(artifacts);
        }
        image = *reinterpret_cast<const uint8_t* const*>(HdSod() + kSpScrArtRva);
    }
    if (!image) return test::Fail(__FILE__, __LINE__, "HD made no def.SpScrArt");
    Def* m = LoadDef(s.ctx, "SpellScr.def");
    if (!m) return test::Fail(__FILE__, __LINE__, "no SpellScr.def");
    const PixelFormat fmt = PixelFormat::Rgb565();
    const std::vector<h3::ui::HdPicture> ours = h3::ui::HdSpellScrollPictures(*m, BlendMasks::FromFormat(fmt), deep);
    m->Release(s.cache);
    char name[13] = {};
    std::memcpy(name, image + 4, 12);
    if (std::string(name) != "def.SpScrArt") test::Fail(__FILE__, __LINE__, std::string("name ") + name);
    CHECK_EQ(F<int32_t>(image, 0x30), kSpScrArtSize);
    CHECK_EQ(F<int32_t>(image, 0x34), kSpScrArtSize);
    const uint8_t* group = F<const uint8_t* const*>(image, 0x1c)[0];
    const int count = F<int32_t>(group, 0);
    CHECK_EQ(count, int(ours.size()));
    const uint8_t* const* frames = F<const uint8_t* const*>(group, 8);
    const int bytes = deep ? 4 : 2;
    int bad = 0, pixels = 0, coloured = 0;
    for (int i = 0; i < count && i < int(ours.size()); ++i) {
        const uint8_t* f = frames[i];
        const h3::ui::HdPicture& p = ours[size_t(i)];
        std::string why;
        if (F<int32_t>(f, 0x24) != p.w || F<int32_t>(f, 0x28) != p.h) why = Num("width", F<int32_t>(f, 0x24), p.w);
        else if (F<int32_t>(f, 0x2c) != p.pitch) why = Num("row", F<int32_t>(f, 0x2c), p.pitch);
        else if (F<int32_t>(f, 0x14) != kPictureType) why = Num("type", F<int32_t>(f, 0x14), kPictureType);
        else {
            const uint8_t* px = F<const uint8_t*>(f, 0x30);
            for (int y = 0; y < p.h && why.empty(); ++y)
                for (int x = 0; x < p.w; ++x) {
                    const size_t at = size_t(y) * size_t(p.pitch) + size_t(x) * size_t(bytes);
                    uint32_t theirs = 0, mine = 0;
                    std::memcpy(&theirs, px + at, size_t(bytes));
                    std::memcpy(&mine, p.pixels.data() + at, size_t(bytes));
                    ++pixels;
                    coloured += theirs > 3;
                    if (theirs != mine) {
                        char buf[96];
                        std::snprintf(buf, sizeof buf, "pixel (%d, %d): HD %08x ours %08x", x, y, theirs, mine);
                        why = buf;
                        break;
                    }
                }
        }
        if (!why.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "frame " + std::to_string(i) + ": " + why);
        if (const char* dump = std::getenv("H3_SPSCR_DUMP"); dump && i < 4) {  // both frames' rows, for a look
            std::ofstream o(std::string(dump) + "_" + std::to_string(i) + ".bin", std::ios::binary);
            o.write(reinterpret_cast<const char*>(F<const uint8_t*>(f, 0x30)), std::streamsize(p.pixels.size()));
            o.write(reinterpret_cast<const char*>(p.pixels.data()), std::streamsize(p.pixels.size()));
        }
    }
    std::printf("  def.SpScrArt (%s, %s): %d frames, %d pixels compared (%d coloured), %d frames differ\n",
                deep ? "32 bits" : "16 bits", built ? "built here" : "from HD's start-up", count, pixels, coloured, bad);
    CHECK_EQ(bad, 0);
    CHECK(coloured > pixels / 2);  // the spells' pictures, not a grey or shadow fill
    if (!bad) CompareSpellScrollDrawing(image, ours, deep);
}

}  // namespace

TEST(HdResources_SpellScroll) { CompareSpellScroll(); }
TEST(HdTrue32_SpellScroll) { CompareSpellScroll(); }
