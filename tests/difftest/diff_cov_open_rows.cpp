// Branch coverage, the last `open` rows of the logic and UI tiers (re/audit/branch_gaps.csv): direct cases for arms the
// larger stands do not take. Each test names the rows it is for.

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "h3/core/text.h"
#include "h3/res/loader.h"
#include "h3/ui/screens/town_screen.h"
#include "h3/ui/sprite.h"
#include "test.h"

using namespace h3::res;

namespace {
namespace rm {
constexpr ref::Addr kReportTyped = {0x559750, 0x5599e0};   // fastcall(caller, type, [name])
constexpr ref::Addr kReportSprite = {0x559c20, 0x559eb0};  // fastcall(caller, type, [name])
constexpr ref::Addr kDefLoad = {0x55c9c0, 0x55c7a0};       // GetSprite: thiscall, ECX = name
constexpr ref::Addr kPcx8Load = {0x55aa10, 0x55af40};      // GetBitmap816
constexpr ref::Addr kPcx16Load = {0x55b1e0, 0x55b4b0};     // GetBitmap16 (loadBitmap16)
constexpr ref::Addr kPalLoad = {0x55b5f0, 0x55b870};       // GetPalette (loadPalette)
constexpr ref::Addr kPal888Load = {0x55b680, 0x55b900};    // GetPalette24 (no cache)
constexpr ref::Addr kFontLoad = {0x55bd10, 0x55bdf0};      // GetFont: fastcall(name) (loadFont)
constexpr ref::Addr kGetSize = {0x55d280, 0x55d060};       // GetBitmapResourceSize: fastcall(name)
constexpr ref::Addr kSetPixelFormat = {0x55a8f0, 0x55ae50};
constexpr ref::Addr kSetDataPrefixEng = {0x55a800, 0};     // fastcall(path): string 0x69e528
constexpr ref::Addr kEasterEgg = {0x69e600, 0x69d620};     // u8 SaturatedGraphicsEasterEgg
}  // namespace rm

template <class T>
T At(const void* p, int off) {
    T v;
    std::memcpy(&v, static_cast<const uint8_t*>(p) + off, sizeof(T));
    return v;
}

using Miss = std::tuple<std::string, int, std::string>;
std::vector<Miss> g_refMiss;
void __fastcall RecordMiss(const char* func, int type, const char* name) {
    g_refMiss.emplace_back(func ? func : "", type, name ? name : "");
}

// A jump from an image function's entry to a recorder, the original bytes put back at the end.
class EntryJump {
public:
    EntryJump(uint32_t from, const void* to) : p_(reinterpret_cast<uint8_t*>(from)) {
        std::memcpy(saved_, p_, sizeof saved_);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(to) - (from + 5));
        p_[0] = 0xE9;
        std::memcpy(p_ + 1, &rel, 4);
    }
    ~EntryJump() { std::memcpy(p_, saved_, sizeof saved_); }

private:
    uint8_t* p_;
    uint8_t saved_[5];
};

void RefRelease(uint8_t* r) { ref::CallThis<void>(At<uint32_t>(At<const uint8_t*>(r, 0), 4), static_cast<void*>(r)); }
void RefDestroy(uint8_t* r) { ref::CallThis<void>(At<uint32_t>(At<const uint8_t*>(r, 0), 0), static_cast<void*>(r), 1); }

std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool EndsWith(const std::string& s, const char* tail) {
    const size_t n = std::strlen(tail);
    return s.size() > n && Lower(s).compare(s.size() - n, n, tail) == 0;
}

enum Kind { kPcx8, kPcx16, kPal, kPal888, kFont, kDef, kSize, kKinds };
const char* const kKindNames[kKinds] = {"Pcx8", "Pcx16", "Palette", "Palette24", "Font", "Def", "Size"};

// The image's object against ours: the parts a load decides (the palettes the Fisher-Price flag adjusts, the 16-bit
// pixels, the name it is cached under).
std::string Compare(Kind k, const uint8_t* r, ResourceItem* m, const Palette888* m888) {
    switch (k) {
    case kPcx8: {
        const Pcx8& q = static_cast<const Pcx8Resource*>(m)->pcx;
        if (std::memcmp(r + 0x50, q.pal16.data(), 0x200) != 0) return "palette 16";
        if (std::memcmp(r + 0x26c, q.pal888.data(), 0x300) != 0) return "palette 888";
        return "";
    }
    case kPcx16: {
        const auto* q = static_cast<const Pcx16Resource*>(m);
        if (At<int32_t>(r, 0x24) != q->width || At<int32_t>(r, 0x28) != q->height) return "size";
        if (q->pixels.empty()) return "";
        return std::memcmp(At<const uint8_t*>(r, 0x30), q->pixels.data(), q->pixels.size() * 2) == 0 ? "" : "pixels";
    }
    case kPal:
        return std::memcmp(r + 0x1c, static_cast<const Palette565Resource*>(m)->colors.data(), 0x200) == 0 ? "" : "colours";
    case kPal888: return std::memcmp(r + 0x1c, m888->data(), 0x300) == 0 ? "" : "colours";
    case kFont: return std::memcmp(r + 0x1058, static_cast<const Font*>(m)->palette.data(), 0x200) == 0 ? "" : "palette";
    case kDef: {
        const auto* d = static_cast<const Def*>(m);
        if (std::memcmp(At<const uint8_t*>(r, 0x20) + 0x1c, d->pal16.data(), 0x200) != 0) return "palette 16";
        if (std::memcmp(At<const uint8_t*>(r, 0x24) + 0x1c, d->pal888.data(), 0x300) != 0) return "palette 888";
        return "";
    }
    default: return "";
    }
}

}  // namespace

// The resource manager's archive walks and load-time arms (UI tier rows of GetBitmap816 GOG 0x55a800, loadBitmap16
// 0x55ac40, loadPalette 0x55b060, GetPalette24 0x55b470, loadFont 0x55b8d0, GetSprite 0x55c7b0,
// GetBitmapResourceSize 0x55d070):
// - resource modes 0 and 1 (the h3pbitma / h3abp_bm installations: archive lists {4, 0}, {6, 2, 0}, sprites {5, 1},
//   {7, 3, 1}): the archives the reference installation lacks are not open, so every lookup walks past them to the
//   next one - also the default.pcx / dfault24.pcx / default.pal fallbacks of a missing name;
// - SaturatedGraphicsEasterEgg set while a resource is loaded (the Fisher-Price cheat's AdjustHSV at load time: the 16-bit
//   pictures, the palettes, the 24-bit palettes, the sprites);
// - a font read from a file in the data directory (loadFont's fopen / fseek / ftell / fread arm).
// Names already in the image's cache (other stands') are not asked: the image would return its cached object.
TEST(Diff_CovOpen_ResourceModes) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(0).IsOpen() || !set.Lod(1).IsOpen()) SKIP("no H3bitmap.lod / H3sprite.lod");
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    const PixelFormat fmt = PixelFormat::Rgb565();
    ref::CallFast<void>(rm::kSetPixelFormat, fmt.rMask, fmt.gMask, fmt.bMask);
    EntryJump j1(rm::kReportTyped, reinterpret_cast<const void*>(&RecordMiss));
    EntryJump j2(rm::kReportSprite, reinterpret_cast<const void*>(&RecordMiss));
    uint8_t& egg = *reinterpret_cast<uint8_t*>(uint32_t(rm::kEasterEgg));
    const uint8_t eggBefore = egg;

    std::set<std::string> cached;
    for (const ref::RefCacheEntry& e : ref::RefCacheItems()) cached.insert(Lower(e.key));
    std::mt19937 rng(91301);
    std::vector<std::string> pools[kKinds];
    for (const LodEntry& e : set.Lod(0).Entries()) {
        const std::string n(e.name, strnlen(e.name, 16));
        if (cached.count(Lower(n))) continue;
        if (e.type == 0x10) pools[kPcx8].push_back(n);
        else if (e.type == 0x11) pools[kPcx16].push_back(n);
        else if (e.type == 0x50) pools[kFont].push_back(n);
        else if (EndsWith(n, ".pal")) pools[kPal].push_back(n);
    }
    for (const LodEntry& e : set.Lod(1).Entries()) {
        const std::string n(e.name, strnlen(e.name, 16));
        if (!cached.count(Lower(n)) && EndsWith(n, ".def") && rng() % 16 == 0) pools[kDef].push_back(n);
    }
    pools[kPal888] = pools[kPal];
    pools[kSize] = pools[kPcx8];
    pools[kSize].insert(pools[kSize].end(), pools[kPcx16].begin(), pools[kPcx16].end());
    for (auto& p : pools) std::shuffle(p.begin(), p.end(), rng);
    for (const auto& p : pools)
        if (p.size() < 2) SKIP("too few uncached resources");
    // A name in no archive (the fallback); fonts never (a found default.fnt makes the original read the entry by the
    // requested name: a crash), sizes never (the size walk has no end there).
    const char* const kMissing[kKinds] = {"nosuchcv.pcx", "nosuch24.pcx", "nosuchcv.pal", "nosuchcv.pal", nullptr,
                                          "nosuchcv.def", nullptr};

    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &set;
    ctx.format = fmt;
    std::vector<Miss> myMiss;
    ctx.onMissing = [&](const char* f, int t, const char* n) { myMiss.emplace_back(f ? f : "", t, n ? n : ""); };

    int compared = 0, bad = 0, missing = 0;
    size_t cursor[kKinds] = {};
    for (int mode = 0; mode < 4 && bad < 8; ++mode) {
        ref::SetRefMode(mode);
        ctx.mode = mode;
        for (int flag = 0; flag < 2 && bad < 8; ++flag) {
            egg = uint8_t(flag);
            ctx.fisherPrice = flag != 0;
            for (int i = 0; i < 40 && bad < 8; ++i) {
                const Kind k = Kind(i % kKinds);
                std::string n = pools[k][cursor[k]++ % pools[k].size()];
                if (kMissing[k] && rng() % 5 == 0) n = kMissing[k];
                if (rng() % 3 == 0)
                    for (char& c : n) c = char(std::toupper(static_cast<unsigned char>(c)));
                const std::string what = "mode " + std::to_string(mode) + " flag " + std::to_string(flag) + " " +
                                         kKindNames[k] + " " + n;
                g_refMiss.clear();
                myMiss.clear();
                if (k == kSize) {
                    const int theirs = ref::CallFast<int>(rm::kGetSize, n.c_str());
                    const int64_t ours = GetBitmapResourceSize(ctx, n.c_str());
                    ++compared;
                    if (ours != theirs && bad++ < 8) test::Fail(__FILE__, __LINE__, what + ": size");
                    continue;
                }
                uint8_t* r = nullptr;
                ResourceItem* m = nullptr;
                Palette888 m888{};
                bool mOk = false;
                switch (k) {
                case kPcx8: r = ref::CallThis<uint8_t*>(rm::kPcx8Load, n.c_str()); m = LoadPcx8(ctx, n.c_str()); break;
                case kPcx16: r = ref::CallThis<uint8_t*>(rm::kPcx16Load, n.c_str()); m = LoadPcx16(ctx, n.c_str()); break;
                case kPal: r = ref::CallThis<uint8_t*>(rm::kPalLoad, n.c_str()); m = LoadPalette565(ctx, n.c_str()); break;
                case kPal888:
                    r = ref::CallFast<uint8_t*>(rm::kPal888Load, n.c_str());
                    mOk = LoadPalette888(ctx, n.c_str(), m888);
                    break;
                case kFont: r = ref::CallFast<uint8_t*>(rm::kFontLoad, n.c_str()); m = LoadFont(ctx, n.c_str()); break;
                default: r = ref::CallThis<uint8_t*>(rm::kDefLoad, n.c_str()); m = LoadDef(ctx, n.c_str()); break;
                }
                if (k != kPal888) mOk = m != nullptr;
                ++compared;
                missing += !myMiss.empty();
                std::string why;
                if ((r != nullptr) != mOk) why = std::string("loaded by ") + (r ? "the image only" : "ours only");
                else if (r) why = Compare(k, r, m, &m888);
                if (why.empty() && g_refMiss != myMiss) why = "\"not found\" reports differ";
                if (!why.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, what + ": " + why);
                if (r) (k == kPal888 ? RefDestroy : RefRelease)(r);
                if (m) cache.Release(m);
            }
        }
    }
    egg = eggBefore;
    ctx.fisherPrice = eggBefore != 0;
    ref::SetRefMode(2);
    ctx.mode = 2;

    // A font from the data directory: one only there, one shadowing an archive's font.
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / test::TempName("h3_difftest_covopen");
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::vector<uint8_t> fnt;
    CHECK(ReadBitmapResource(ctx, pools[kFont][0].c_str(), fnt) && !fnt.empty());
    for (const std::string& n : {std::string("diskonly.fnt"), pools[kFont][1 % pools[kFont].size()]}) {
        std::ofstream(dir / n, std::ios::binary).write(reinterpret_cast<const char*>(fnt.data()), std::streamsize(fnt.size()));
    }
    const std::string prefix = dir.string() + "\\";
    ref::CallFast<void>(rm::kSetDataPrefixEng, prefix.c_str());
    ctx.diskPrefix = prefix;
    // The disk arms with the Fisher-Price flag set: loadBitmap16's AdjustHSV of a disk picture, loadPalette's and
    // GetPalette24's of a disk palette (a 24-bit ZSoft PCX, 16 x 8, three planes; a copy of an archive palette).
    {
        std::vector<uint8_t> pcx(128, 0);
        pcx[0] = 10, pcx[1] = 5, pcx[2] = 1, pcx[3] = 8, pcx[8] = 15, pcx[10] = 7, pcx[65] = 3, pcx[66] = 16, pcx[68] = 1;
        for (int i = 0; i < 16 * 3 * 8; ++i) {
            const uint8_t v = uint8_t(rng());
            if (v >= 0xc0) pcx.push_back(0xc1);
            pcx.push_back(v);
        }
        std::ofstream(dir / "disk24.pcx", std::ios::binary).write(reinterpret_cast<const char*>(pcx.data()), std::streamsize(pcx.size()));
        std::vector<uint8_t> pal;
        CHECK(ReadBitmapResource(ctx, pools[kPal][0].c_str(), pal) && !pal.empty());
        std::ofstream(dir / "diskpal.pal", std::ios::binary).write(reinterpret_cast<const char*>(pal.data()), std::streamsize(pal.size()));
    }
    for (int flag = 0; flag < 2; ++flag) {
        egg = uint8_t(flag);
        ctx.fisherPrice = flag != 0;
        for (Kind k : {kPcx16, kPal, kPal888}) {
            const char* n = k == kPcx16 ? "disk24.pcx" : "diskpal.pal";
            g_refMiss.clear();
            myMiss.clear();
            uint8_t* r = nullptr;
            ResourceItem* m = nullptr;
            Palette888 m888{};
            bool mOk = false;
            if (k == kPcx16) {
                r = ref::CallThis<uint8_t*>(rm::kPcx16Load, n);
                m = LoadPcx16(ctx, n);
            } else if (k == kPal) {
                r = ref::CallThis<uint8_t*>(rm::kPalLoad, n);
                m = LoadPalette565(ctx, n);
            } else {
                r = ref::CallFast<uint8_t*>(rm::kPal888Load, n);
                mOk = LoadPalette888(ctx, n, m888);
            }
            if (k != kPal888) mOk = m != nullptr;
            ++compared;
            std::string why = (r != nullptr) != mOk ? "loaded by one only" : r ? Compare(k, r, m, &m888) : "";
            if (why.empty() && !(g_refMiss.empty() && myMiss.empty())) why = "a \"not found\" report";
            if (!why.empty() && bad++ < 8)
                test::Fail(__FILE__, __LINE__, std::string("disk ") + n + " flag " + std::to_string(flag) + ": " + why);
            if (r) (k == kPal888 ? RefDestroy : RefRelease)(r);
            if (m) cache.Release(m);
        }
    }
    egg = eggBefore;
    ctx.fisherPrice = eggBefore != 0;
    for (const std::string& n : {std::string("diskonly.fnt"), pools[kFont][1 % pools[kFont].size()]}) {
        g_refMiss.clear();
        myMiss.clear();
        uint8_t* r = ref::CallFast<uint8_t*>(rm::kFontLoad, n.c_str());
        Font* m = LoadFont(ctx, n.c_str());
        ++compared;
        std::string why = (r != nullptr) != (m != nullptr) ? "loaded by one only" : r ? Compare(kFont, r, m, nullptr) : "";
        if (why.empty() && !(g_refMiss.empty() && myMiss.empty())) why = "a \"not found\" report";
        if (!why.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "disk font " + n + ": " + why);
        if (r) RefRelease(r);
        if (m) cache.Release(m);
    }
    ref::CallFast<void>(rm::kSetDataPrefixEng, "");
    std::filesystem::remove_all(dir);
    std::printf("  %d loads compared (%d with a \"not found\" report)\n", compared, missing);
    CHECK(compared > 300);
    CHECK_EQ(bad, 0);
    CHECK_EQ(cache.Size(), size_t(0));
}

// OORU3-T2: a modded LOD set - the default resources in a later archive of the walk. Two crafted archives are mounted in
// the slots resource mode 0 walks first (h3pbitma.lod: default.fnt, dfault24.pcx, default.pal and a font of its own;
// h3psprit.lod: empty), on both sides (the image's H3Lod load at those slots, ours through OpenArchives' path
// override). Then in mode 0, a name in no archive: loadBitmap16's dfault24.pcx (0x55ae78), loadPalette's and
// GetPalette24's default.pal fallbacks take the crafted entries; loadFont's walk finds default.fnt and then reads the
// entry by the requested name (0x55ba96): the image faults there, ours refuses (the accepted stand-in for a crash).
// Names found in the crafted archive and names found only in h3bitmap.lod past it are loaded too.
TEST(Diff_CovOpen_ModdedLods) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    LodSet base;
    const std::string dataDir = test::OriginalDir() + "/Data";
    base.Open(dataDir);
    if (!base.Lod(0).IsOpen() || !base.Lod(1).IsOpen()) SKIP("no H3bitmap.lod / H3sprite.lod");
    if (base.Lod(4).IsOpen() || base.Lod(5).IsOpen()) SKIP("an installation with h3pbitma.lod / h3psprit.lod");
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    const PixelFormat fmt = PixelFormat::Rgb565();
    ref::CallFast<void>(rm::kSetPixelFormat, fmt.rMask, fmt.gMask, fmt.bMask);
    EntryJump j1(rm::kReportTyped, reinterpret_cast<const void*>(&RecordMiss));
    EntryJump j2(rm::kReportSprite, reinterpret_cast<const void*>(&RecordMiss));

    // The crafted archive's entries: copies of h3bitmap.lod's (a font, a 24-bit picture, a palette), uncompressed.
    std::string fontName, pcxName, palName;
    for (const LodEntry& e : base.Lod(0).Entries()) {
        const std::string n(e.name, strnlen(e.name, 16));
        if (fontName.empty() && e.type == 0x50) fontName = n;
        else if (pcxName.empty() && e.type == 0x11) pcxName = n;
        else if (palName.empty() && EndsWith(n, ".pal")) palName = n;
    }
    if (fontName.empty() || pcxName.empty() || palName.empty()) SKIP("no font, 24-bit picture or palette");
    struct Item {
        std::string name, from;
        uint32_t type;
    };
    std::vector<Item> items = {{"default.fnt", fontName, 0x50}, {"dfault24.pcx", pcxName, 0x11},
                               {"default.pal", palName, 0}, {"moddonly.fnt", fontName, 0x50}};
    for (Item& it : items) {
        const int i = base.Lod(0).FindIndex(it.from.c_str());
        if (i >= 0 && it.type == 0) it.type = base.Lod(0).Entries()[size_t(i)].type;
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return Lower(a.name) < Lower(b.name); });
    std::vector<uint8_t> lod(0x5c + 0x20 * items.size(), 0), body;
    std::memcpy(lod.data(), "LOD\0", 4);
    const uint32_t type = 200, count = uint32_t(items.size());
    std::memcpy(lod.data() + 4, &type, 4);
    std::memcpy(lod.data() + 8, &count, 4);
    for (size_t k = 0; k < items.size(); ++k) {
        std::vector<uint8_t> d;
        CHECK(base.Lod(0).Read(base.Lod(0).FindIndex(items[k].from.c_str()), d) && !d.empty());
        LodEntry e{};
        std::memcpy(e.name, items[k].name.c_str(), items[k].name.size());
        e.offset = uint32_t(lod.size() + body.size());
        e.size = uint32_t(d.size());
        e.type = items[k].type;
        std::memcpy(lod.data() + 0x5c + 0x20 * k, &e, sizeof e);
        body.insert(body.end(), d.begin(), d.end());
    }
    lod.insert(lod.end(), body.begin(), body.end());
    std::vector<uint8_t> empty(0x5c, 0);
    std::memcpy(empty.data(), "LOD\0", 4);
    std::memcpy(empty.data() + 4, &type, 4);
    // (The image's archives are closed at the end; the folder is removed then.)
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / test::TempName("h3_difftest_moddedlod");
    std::filesystem::create_directories(dir);
    const std::string bitmaps = (dir / "h3pbitma.lod").string(), sprites = (dir / "h3psprit.lod").string();
    std::ofstream(bitmaps, std::ios::binary).write(reinterpret_cast<const char*>(lod.data()), std::streamsize(lod.size()));
    std::ofstream(sprites, std::ios::binary).write(reinterpret_cast<const char*>(empty.data()), std::streamsize(empty.size()));

    // Ours: mode 0's archives (sprites 5, 1; bitmaps 4, 0) with 4 and 5 from the crafted files.
    LodSet set;
    LodSet::pathOverride[4] = bitmaps;
    LodSet::pathOverride[5] = sprites;
    int err = 0;
    const bool opened = set.OpenArchives(dataDir + "\\", 0, true, true, &err);
    LodSet::pathOverride[4].clear();
    LodSet::pathOverride[5].clear();
    CHECK(opened);
    if (!opened) return;
    // The image: the same files loaded into its H3Lod slots 4 and 5 (put back as they were at the end).
    const uint32_t slots = uint32_t(ref::addr::kLodArray);
    std::vector<uint8_t> savedSlots(reinterpret_cast<uint8_t*>(uintptr_t(slots + 4 * ref::addr::kLodStride)),
                                    reinterpret_cast<uint8_t*>(uintptr_t(slots + 6 * ref::addr::kLodStride)));
    const int b4 = ref::CallThis<int>(ref::addr::kLodLoad, reinterpret_cast<void*>(uintptr_t(slots + 4 + 4 * ref::addr::kLodStride)),
                                      bitmaps.c_str(), 0);
    const int b5 = ref::CallThis<int>(ref::addr::kLodLoad, reinterpret_cast<void*>(uintptr_t(slots + 4 + 5 * ref::addr::kLodStride)),
                                      sprites.c_str(), 0);
    CHECK(b4 == 0 && b5 == 0);

    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &set;
    ctx.format = fmt;
    ctx.mode = 0;
    ref::SetRefMode(0);
    std::vector<Miss> myMiss;
    ctx.onMissing = [&](const char* f, int t, const char* n) { myMiss.emplace_back(f ? f : "", t, n ? n : ""); };
    struct Case {
        Kind kind;
        std::string name;
    };
    // Names in no archive (the fallbacks), in the crafted archive, and in h3bitmap.lod only (the walk past slot 4).
    const std::vector<Case> cases = {{kPcx16, "modmiss24.pcx"}, {kPal, "modmisscv.pal"}, {kPal888, "modmiss8.pal"},
                                     {kFont, "modmisscv.fnt"},  {kFont, "MODDONLY.FNT"},  {kPcx16, "dfault24.pcx"},
                                     {kPal, "default.pal"},     {kFont, "default.fnt"},   {kPcx16, pcxName},
                                     {kPal888, palName}};
    int compared = 0, bad = 0, fallbacks = 0, faultsRefused = 0;
    for (const Case& c : cases) {
        const char* n = c.name.c_str();
        g_refMiss.clear();
        myMiss.clear();
        uint8_t* r = nullptr;
        ResourceItem* m = nullptr;
        Palette888 m888{};
        bool mOk = false;
        uint32_t fault = 0;
        switch (c.kind) {
        case kPcx16:
            fault = throwcatch::CallGuarded([&] { r = ref::CallThis<uint8_t*>(rm::kPcx16Load, n); });
            m = LoadPcx16(ctx, n);
            break;
        case kPal:
            fault = throwcatch::CallGuarded([&] { r = ref::CallThis<uint8_t*>(rm::kPalLoad, n); });
            m = LoadPalette565(ctx, n);
            break;
        case kPal888:
            fault = throwcatch::CallGuarded([&] { r = ref::CallFast<uint8_t*>(rm::kPal888Load, n); });
            mOk = LoadPalette888(ctx, n, m888);
            break;
        default:
            fault = throwcatch::CallGuarded([&] { r = ref::CallFast<uint8_t*>(rm::kFontLoad, n); });
            m = LoadFont(ctx, n);
            break;
        }
        if (c.kind != kPal888) mOk = m != nullptr;
        ++compared;
        std::string why;
        if (fault) {
            if (mOk) why = "the image faults, ours loads";
            else ++faultsRefused;
        } else if ((r != nullptr) != mOk) {
            why = std::string("loaded by ") + (r ? "the image only" : "ours only");
        } else {
            if (r) why = Compare(c.kind, r, m, &m888);
            if (why.empty() && g_refMiss != myMiss) why = "\"not found\" reports differ";
            fallbacks += r && !myMiss.empty();
        }
        if (!why.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, c.name + ": " + why);
        if (r && !fault) (c.kind == kPal888 ? RefDestroy : RefRelease)(r);
        if (m) cache.Release(m);
    }
    // The image's two archives closed (LODFile::~LODFile GOG 0x4fa800: clear's fclose, the entry vector freed) before
    // the slots get their bytes back: left open, their FILE streams (7 and 8 after the shipped archives' 3..6) stayed
    // taken for the process, a later test's fopen took stream 9 and made the CRT's lock 37, whose pointer
    // isalpha(0xe0) reads (Diff_CombatCheatCode took "nwcbluepill\xe0" for the code after this test; ORD-4).
    constexpr uint32_t kLodFileDtor = 0x4fa800;  // thiscall LODFile::~LODFile (the archive at H3Lod + 4)
    for (int slot = 4; slot < 6; ++slot)
        ref::CallThis<void>(kLodFileDtor, reinterpret_cast<void*>(uintptr_t(slots + 4 + slot * ref::addr::kLodStride)));
    std::memcpy(reinterpret_cast<uint8_t*>(uintptr_t(slots + 4 * ref::addr::kLodStride)), savedSlots.data(),
                savedSlots.size());
    std::error_code removeError;
    std::filesystem::remove_all(dir, removeError);
    ref::SetRefMode(2);
    std::printf("  %d loads compared over a modded LOD set: %d by a default resource of the later archive, %d faulted "
                "(the image) / refused (ours)\n",
                compared, fallbacks, faultsRefused);
    CHECK_EQ(bad, 0);
    CHECK(fallbacks >= 3);
    CHECK_EQ(faultsRefused, 1);
    CHECK_EQ(cache.Size(), size_t(0));
}

// TPalette16::Cycle GOG 0x522950 (h3/res/pcx.h CyclePalette16): the step > 0 arm (CSprite::ColorCycle's direction; the
// adventure map's water and lava cycles go the other way) with steps 0 and below too, over ranges of the palette.
TEST(Diff_CovOpen_PaletteCycle) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    constexpr ref::Addr kCycle = {0x522e40, 0};  // thiscall TPalette16::Cycle(begin, end, step); colours at +0x1c
    std::mt19937 rng(52295);
    std::vector<uint8_t> obj(0x21c);
    int compared = 0, bad = 0;
    for (int it = 0; it < test::Cases(4000) && bad < 5; ++it) {
        Palette16 mine{};
        for (auto& c : mine) c = uint16_t(rng());
        std::memcpy(obj.data() + 0x1c, mine.data(), 0x200);
        const int begin = int(rng() % 256);
        const int end = rng() % 8 == 0 ? begin : begin + int(rng() % (256 - begin));
        const int step = int(rng() % 13) - 6;
        // uitest13 (its own stream): one cycle in four through CSprite::ColorCycle GOG 0x47bcd0 (the sprite's palette
        // pointer at +0x20) against h3::ui::SpriteColorCycle - the adventure map's colour cycling (pollSound) traps it.
        static std::mt19937 viaSprite(0x47bcd0u);
        if (viaSprite() % 4 == 0) {
            std::vector<uint8_t> sprite(0x40, 0);
            const uint32_t pal = uint32_t(uintptr_t(obj.data()));
            std::memcpy(sprite.data() + 0x20, &pal, 4);
            ref::CallThis<void>(0x47bcd0u, static_cast<void*>(sprite.data()), begin, end, step);
            h3::res::Def d("cycle.def", 0x47, 0, 0);
            d.pal16 = mine;
            h3::ui::SpriteColorCycle(d, begin, end, step);
            mine = d.pal16;
        } else {
            ref::CallThis<void>(kCycle, static_cast<void*>(obj.data()), begin, end, step);
            CyclePalette16(mine, begin, end, step);
        }
        ++compared;
        if (std::memcmp(obj.data() + 0x1c, mine.data(), 0x200) != 0 && bad++ < 5)
            test::Fail(__FILE__, __LINE__, "Cycle(" + std::to_string(begin) + ", " + std::to_string(end) + ", " +
                                               std::to_string(step) + ")");
    }
    std::printf("  %d cycles compared\n", compared);
    CHECK_EQ(bad, 0);
}

// Bitmap816::zBufferDraw GOG 0x44fba0 (h3/ui/screens/town_screen.h ZBufferDraw): the clips at the left / top
// (negative destination) and at the right / bottom of the 800 x 600 z-buffer; the town screen's building masks never
// hang over the edges. Source rectangles inside the picture (the original does not check them).
TEST(Diff_CovOpen_ZBufferDraw) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    constexpr ref::Addr kZBufferDraw = {0x44f870, 0};  // thiscall(sx, sy, sw, sh, dst, dx, dy, dw, dh, dpitch, id)
    LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(0).IsOpen()) SKIP("no H3bitmap.lod");
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    ref::SetRefMode(2);
    const PixelFormat fmt = PixelFormat::Rgb565();
    ref::CallFast<void>(rm::kSetPixelFormat, fmt.rMask, fmt.gMask, fmt.bMask);
    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &set;
    ctx.format = fmt;
    std::mt19937 rng(44);
    int compared = 0, bad = 0, otherType = 0;
    std::vector<uint16_t> theirs(800 * 600), ours(800 * 600);
    for (const char* name : {"TBCsBlak.pcx", "TOCSCAS2.pcx", "TBRmBl1A.pcx", "ZPCAS1.pcx", "AdRollvr.pcx"}) {
        uint8_t* r = ref::CallThis<uint8_t*>(rm::kPcx8Load, name);
        // The image's resource manager finds a name in its cache whatever the item's type: an earlier test of the
        // worker that left the picture there as a 16-bit one (type 18, e.g. AdRollvr.pcx) made zBufferDraw read it as
        // a Bitmap816 and fault. Only a Bitmap816 (type 16) is drawn.
        int32_t type = 0;
        if (r) std::memcpy(&type, r + 0x14, 4);
        if (r && type != 16) {
            RefRelease(r);
            ++otherType;
            continue;
        }
        Pcx8Resource* m = LoadPcx8(ctx, name);
        if (!r || !m) {
            if (r) RefRelease(r);
            if (m) cache.Release(m);
            continue;
        }
        const Pcx8& p = m->pcx;
        for (int it = 0; it < test::Cases(400) && bad < 5; ++it) {
            const int sx = int(rng() % uint32_t(p.width)), sy = int(rng() % uint32_t(p.height));
            const int sw = 1 + int(rng() % uint32_t(p.width - sx)), sh = 1 + int(rng() % uint32_t(p.height - sy));
            const int dx = int(rng() % 4) == 0 ? -int(rng() % uint32_t(sw + 20)) : int(rng() % 900) - 50;
            const int dy = int(rng() % 4) == 0 ? -int(rng() % uint32_t(sh + 20)) : int(rng() % 700) - 50;
            const int id = int(rng() & 0xffff);
            std::fill(theirs.begin(), theirs.end(), uint16_t(0));
            std::fill(ours.begin(), ours.end(), uint16_t(0));
            ref::CallThis<void>(kZBufferDraw, static_cast<void*>(r), sx, sy, sw, sh, static_cast<void*>(theirs.data()), dx,
                                dy, 800, 600, 1600, id);
            h3::ui::screens::ZBufferDraw(p, sx, sy, sw, sh, ours.data(), dx, dy, id);
            ++compared;
            if (theirs != ours && bad++ < 5)
                test::Fail(__FILE__, __LINE__, std::string(name) + " zBufferDraw(" + std::to_string(sx) + ", " +
                                                   std::to_string(sy) + ", " + std::to_string(sw) + ", " +
                                                   std::to_string(sh) + ") at " + std::to_string(dx) + ", " +
                                                   std::to_string(dy));
        }
        RefRelease(r);
        cache.Release(m);
    }
    std::printf("  %d draws compared (%d pictures the image's cache held as another type: not drawn)\n", compared,
                otherType);
    CHECK(compared > 0);
    CHECK_EQ(bad, 0);
}
