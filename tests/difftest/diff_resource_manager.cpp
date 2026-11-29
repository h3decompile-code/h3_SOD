// Diff tests of the resource manager's leftovers (homm3-decomp resourcemanager.cpp): the "could not find" message
// texts of reportMissingTypedResource GOG 0x559510 and reportMissingSpriteResource GOG 0x5599e0 (h3/res/loader.h).
// The image's USER32 MessageBoxA is replaced by a recorder (no real dialog).
#include <cctype>
#include <climits>
#include <map>
#include <random>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/exe_image.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"
#include "test.h"

using namespace h3::res;

namespace {

namespace a {
constexpr ref::Addr kReportTyped = {0x559750, 0x5599e0};   // fastcall(caller, type, [name])
constexpr ref::Addr kReportSprite = {0x559c20, 0x559eb0};  // fastcall(caller, type, [name])
}  // namespace a

struct Box {
    std::string text, caption;
};
std::vector<Box> g_boxes;

void RefRelease(uint8_t* r) {
    ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(r))[1], static_cast<void*>(r));
}

int __stdcall RecordBox(void*, const char* text, const char* caption, unsigned) {
    g_boxes.push_back({text ? text : "", caption ? caption : ""});
    return 1;
}

// Other stands jump from a reporter's entry to their own recorder (Diff_Loaders, the map stands) and leave the jump:
// the reporter's first bytes come back from the exe file while this test runs, then the patch is put back.
class PristineEntry {
public:
    PristineEntry(const h3::res::ExeImage& exe, uint32_t va) : p_(reinterpret_cast<uint8_t*>(va)) {
        std::memcpy(saved_, p_, sizeof(saved_));
        if (const uint8_t* orig = exe.At(va, sizeof(saved_))) std::memcpy(p_, orig, sizeof(saved_));
    }
    ~PristineEntry() { std::memcpy(p_, saved_, sizeof(saved_)); }

private:
    uint8_t* p_;
    uint8_t saved_[8];
};

}  // namespace

// Every type value around both reporters' tables and the int limits, with a few callers and names.
TEST(Diff_ResourceMissingText) {
    h3::res::ExeImage exe;
    if (!exe.Open(ref::ExePath())) SKIP("no exe");
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&RecordBox)));
    PristineEntry typed(exe, a::kReportTyped), spriteEntry(exe, a::kReportSprite);
    std::vector<int> types;
    for (int t = -3; t <= 0x110; ++t) types.push_back(t);
    for (int t : {0x7f, 0x80, 0xff, 0x100, 0xffff, 0x10000, INT_MAX, INT_MIN, INT_MIN + 1, -0x10}) types.push_back(t);
    const char* const callers[] = {"GetBitmap816", "GetSprite", ""};
    const char* const names[] = {"default.pcx", "", "A VERY LONG NAME THAT IS LONGER THAN TWELVE.def"};
    int compared = 0, bad = 0;
    for (int sprite = 0; sprite < 2; ++sprite)
        for (const char* caller : callers)
            for (const char* name : names)
                for (int t : types) {
                    g_boxes.clear();
                    ref::CallFast<void>(sprite ? a::kReportSprite : a::kReportTyped, caller, t, name);
                    const std::string mine = sprite ? MissingSpriteResourceText(caller, t, name)
                                                    : MissingTypedResourceText(caller, t, name);
                    ++compared;
                    if (g_boxes.size() != 1 || g_boxes[0].text != mine || g_boxes[0].caption != "ResourceManager") {
                        if (bad++ < 8)
                            test::Fail(__FILE__, __LINE__,
                                       std::string(sprite ? "sprite" : "typed") + " type " + std::to_string(t) + ": image '" +
                                           (g_boxes.empty() ? std::string("<none>") : g_boxes[0].text) + "' ours '" +
                                           mine + "'");
                    }
                }
    // The loaders' dispatch: GetSprite -> the sprite names, GetSample -> "sfx", the rest -> the common names.
    CHECK(MissingResourceText("GetSprite", 0x40, "x.def") == MissingSpriteResourceText("GetSprite", 0x40, "x.def"));
    CHECK(MissingResourceText("GetSample", 0x20, "x.wav") ==
          "ResourceManager::GetSample could not find the \"sfx\" resource \"x.wav\".");
    CHECK(MissingResourceText("GetFont", 0x50, "x.fnt") == MissingTypedResourceText("GetFont", 0x50, "x.fnt"));
    std::printf("  %d texts compared, %d differ\n", compared, bad);
    CHECK(bad == 0);
}

namespace {

namespace fp {
constexpr ref::Addr kDefLoad = {0x55c9c0, 0x55c7a0};     // GetSprite: thiscall, ECX = name
constexpr ref::Addr kPcx8Load = {0x55aa10, 0x55af40};    // GetBitmap816
constexpr ref::Addr kPcx16Load = {0x55b1e0, 0x55b4b0};   // GetBitmap16
constexpr ref::Addr kPalLoad = {0x55b5f0, 0x55b870};     // GetPalette
constexpr ref::Addr kFontLoad = {0x55bd10, 0x55bdf0};    // GetFont: fastcall(name)
constexpr ref::Addr kSetPixelFormat = {0x55a8f0, 0x55ae50};
constexpr ref::Addr kSaturate = {0x55a260, 0};           // ResourceManager::SaturateGraphics()
constexpr ref::Addr kRemap = {0x55a070, 0};              // ResourceManager::RemapGraphics()
constexpr ref::Addr kEasterEgg = {0x69e600, 0x69d620};   // u8 SaturatedGraphicsEasterEgg
}  // namespace fp

template <class T>
T At(const void* p, int off) {
    T v;
    std::memcpy(&v, static_cast<const uint8_t*>(p) + off, sizeof(T));
    return v;
}

bool SpriteType(int t) { return (t >= 0x42 && t <= 0x47) || t == 0x49; }

// One resource loaded by both: the image's object and ours.
struct Pair {
    int kind;  // 0 DEF, 1 PCX8, 2 PCX16, 3 palette, 4 font
    std::string name;
    uint8_t* r;
    h3::res::ResourceItem* m;
};

// The parts the cheat changes, image against ours.
std::string Recoloured(const Pair& p) {
    const uint8_t* r = p.r;
    switch (p.kind) {
    case 0: {
        const auto* d = static_cast<const Def*>(p.m);
        if (std::memcmp(At<const uint8_t*>(r, 0x20) + 0x1c, d->pal16.data(), 0x200) != 0) return "palette 16";
        if (std::memcmp(At<const uint8_t*>(r, 0x24) + 0x1c, d->pal888.data(), 0x300) != 0) return "palette 888";
        return "";
    }
    case 1: {
        const Pcx8& q = static_cast<const Pcx8Resource*>(p.m)->pcx;
        if (std::memcmp(r + 0x50, q.pal16.data(), 0x200) != 0) return "palette 16";
        if (std::memcmp(r + 0x26c, q.pal888.data(), 0x300) != 0) return "palette 888";
        return "";
    }
    case 2: {
        const auto* q = static_cast<const Pcx16Resource*>(p.m);
        if (q->pixels.empty()) return "";
        return std::memcmp(At<const uint8_t*>(r, 0x30), q->pixels.data(), q->pixels.size() * 2) == 0 ? "" : "pixels";
    }
    case 3:
        return std::memcmp(r + 0x1c, static_cast<const Palette565Resource*>(p.m)->colors.data(), 0x200) == 0 ? "" : "colours";
    default:
        return std::memcmp(r + 0x1058, static_cast<const Font*>(p.m)->palette.data(), 0x200) == 0 ? "" : "palette";
    }
}

}  // namespace

// ResourceManager::SaturateGraphics GOG 0x55a020 and RemapGraphics GOG 0x559e30 (the Fisher-Price cheat, h3/res/
// loader.h): DEFs of every sprite type (0x40 too, which neither touches), 8-bit and 24-bit pictures, palettes and fonts
// loaded into both caches, then the flag on and SaturateGraphics, the flag off and RemapGraphics, the recoloured parts
// compared after each. The image's other cached sprites and 8-bit pictures (other stands') get their palettes back.
TEST(Diff_ResourceFisherPrice) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only (the cheat's addresses)");
    LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(0).IsOpen()) SKIP("no H3bitmap.lod");
    h3::res::ExeImage exe;
    if (!exe.Open(ref::ExePath())) SKIP("no exe");
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&RecordBox)));
    PristineEntry typed(exe, a::kReportTyped), spriteEntry(exe, a::kReportSprite);
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    ref::SetRefMode(2);
    const PixelFormat fmt = PixelFormat::Rgb565();
    ref::CallFast<void>(fp::kSetPixelFormat, fmt.rMask, fmt.gMask, fmt.bMask);
    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &set;
    ctx.mode = 2;
    ctx.format = fmt;
    std::vector<std::string> missing;
    ctx.onMissing = [&](const char* f, int t, const char* n) { missing.push_back(MissingResourceText(f, t, n)); };

    // The image's cache before: the palettes of what is not ours, given back at the end.
    struct Saved {
        uint8_t* item;
        std::vector<uint8_t> p16, p888;
    };
    std::vector<Saved> saved;
    for (const ref::RefCacheEntry& e : ref::RefCacheItems()) {
        uint8_t* it = static_cast<uint8_t*>(e.item);
        const int t = At<int32_t>(it, 0x14);
        if (SpriteType(t))
            saved.push_back({it, std::vector<uint8_t>(At<uint8_t*>(it, 0x20) + 0x1c, At<uint8_t*>(it, 0x20) + 0x21c),
                             std::vector<uint8_t>(At<uint8_t*>(it, 0x24) + 0x1c, At<uint8_t*>(it, 0x24) + 0x31c)});
        else if (t == 0x10)
            saved.push_back({it, std::vector<uint8_t>(it + 0x50, it + 0x250), std::vector<uint8_t>(it + 0x26c, it + 0x56c)});
    }

    // Names: a few DEFs of each type from the sprite archives, PCX of both depths, palettes and fonts.
    std::mt19937 rng(2024);
    std::vector<std::pair<int, std::string>> names;
    std::map<uint32_t, int> perType;
    for (int i = 0; i < LodSet::ListSize(2, LodList::Sprites); ++i)
        for (const LodEntry& e : set.Lod(LodSet::ListItem(2, LodList::Sprites, i)).Entries())
            if (e.type >= 0x40 && e.type <= 0x49 && perType[e.type] < 4 && rng() % 7 == 0) {
                ++perType[e.type];
                names.emplace_back(0, e.name);
            }
    int pcx8 = 0, pcx24 = 0, pals = 0, fonts = 0;
    for (const LodEntry& e : set.Lod(0).Entries()) {
        std::string n = e.name, lo = n;
        for (char& ch : lo) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        const bool pal = lo.size() > 4 && lo.compare(lo.size() - 4, 4, ".pal") == 0;
        const bool fnt = lo.size() > 4 && lo.compare(lo.size() - 4, 4, ".fnt") == 0;
        if (e.type == 0x10 && pcx8 < 6 && rng() % 20 == 0) ++pcx8, names.emplace_back(1, n);
        else if (e.type == 0x11 && pcx24 < 4 && rng() % 4 == 0) ++pcx24, names.emplace_back(2, n);
        else if (pal && pals < 3) ++pals, names.emplace_back(3, n);
        else if (fnt && fonts < 2) ++fonts, names.emplace_back(4, n);
    }
    std::vector<Pair> pairs;
    for (const auto& [kind, n] : names) {
        uint8_t* r = nullptr;
        ResourceItem* m = nullptr;
        switch (kind) {
        case 0: r = ref::CallThis<uint8_t*>(fp::kDefLoad, n.c_str()); m = LoadDef(ctx, n.c_str()); break;
        case 1: r = ref::CallThis<uint8_t*>(fp::kPcx8Load, n.c_str()); m = LoadPcx8(ctx, n.c_str()); break;
        case 2: r = ref::CallThis<uint8_t*>(fp::kPcx16Load, n.c_str()); m = LoadPcx16(ctx, n.c_str()); break;
        case 3: r = ref::CallThis<uint8_t*>(fp::kPalLoad, n.c_str()); m = LoadPalette565(ctx, n.c_str()); break;
        default: r = ref::CallFast<uint8_t*>(fp::kFontLoad, n.c_str()); m = LoadFont(ctx, n.c_str()); break;
        }
        if (!r || !m) {
            test::Fail(__FILE__, __LINE__, n + ": not loaded by " + (r ? "ours" : "the image"));
            if (r) RefRelease(r);
            if (m) cache.Release(m);
            continue;
        }
        pairs.push_back({kind, n, r, m});
    }
    int bad = 0;
    auto compare = [&](const char* step) {
        for (const Pair& p : pairs) {
            const std::string why = Recoloured(p);
            if (!why.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, std::string(step) + " " + p.name + ": " + why);
        }
    };
    compare("loaded");
    // A sanity check that the cheat changes something: the first creature DEF's 16-bit palette.
    const Def* probe = nullptr;
    for (const Pair& p : pairs)
        if (p.kind == 0 && !probe && static_cast<const Def*>(p.m)->Type() == 0x42) probe = static_cast<const Def*>(p.m);
    const Palette16 before = probe ? probe->pal16 : Palette16{};
    g_boxes.clear();
    *reinterpret_cast<uint8_t*>(uint32_t(fp::kEasterEgg)) = 1;
    ref::CallFast<void>(fp::kSaturate);
    ctx.fisherPrice = true;
    CHECK(SaturateGraphics(ctx));
    compare("saturated");
    CHECK(probe && probe->pal16 != before);
    *reinterpret_cast<uint8_t*>(uint32_t(fp::kEasterEgg)) = 0;
    ref::CallFast<void>(fp::kRemap);
    ctx.fisherPrice = false;
    CHECK(RemapGraphics(ctx));
    compare("remapped");
    CHECK(g_boxes.empty() && missing.empty());
    for (const Saved& s : saved) {
        const int t = At<int32_t>(s.item, 0x14);
        if (SpriteType(t)) {
            std::memcpy(At<uint8_t*>(s.item, 0x20) + 0x1c, s.p16.data(), 0x200);
            std::memcpy(At<uint8_t*>(s.item, 0x24) + 0x1c, s.p888.data(), 0x300);
        } else {
            std::memcpy(s.item + 0x50, s.p16.data(), 0x200);
            std::memcpy(s.item + 0x26c, s.p888.data(), 0x300);
        }
    }
    for (const Pair& p : pairs) {
        RefRelease(p.r);
        cache.Release(p.m);
    }
    std::printf("  %zu resources recoloured (%d DEF types), %zu foreign palettes restored\n", pairs.size(),
                int(perType.size()), saved.size());
    CHECK_EQ(bad, 0);
    CHECK_EQ(cache.Size(), size_t(0));
}

// ResourceManager::GetBitmapResourceSize GOG 0x55d070 and the read of the whole entry (h3/res/loader.h) for every name
// of the bitmap archives in modes 2 and 3 (a name that is in no archive is not asked: the original's walk has no end
// there), some in other letter cases.
TEST(Diff_ResourceBitmapSize) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(0).IsOpen()) SKIP("no H3bitmap.lod");
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    constexpr ref::Addr kGetSize = {0x55d280, 0x55d060};  // fastcall(name) -> int
    int compared = 0, bad = 0;
    for (int mode : {2, 3}) {
        ref::SetRefMode(mode);
        ResourceContext ctx;
        ctx.lods = &set;
        ctx.mode = mode;
        for (int i = 0; i < LodSet::ListSize(mode, LodList::Bitmaps); ++i)
            for (const LodEntry& e : set.Lod(LodSet::ListItem(mode, LodList::Bitmaps, i)).Entries()) {
                std::string n(e.name, strnlen(e.name, 16));
                if (compared % 3 == 1)
                    for (char& c : n) c = char(std::toupper(static_cast<unsigned char>(c)));
                const int theirs = ref::CallFast<int>(kGetSize, n.c_str());
                const int64_t ours = GetBitmapResourceSize(ctx, n.c_str());
                ++compared;
                if (ours != theirs && bad++ < 5)
                    test::Fail(__FILE__, __LINE__, n + ": " + std::to_string(theirs) + " / " + std::to_string(ours));
            }
        std::vector<uint8_t> d;
        CHECK(ReadBitmapResource(ctx, "h3c.pcx", d) || ReadBitmapResource(ctx, "Crag.h3c", d));
        CHECK(!ReadBitmapResource(ctx, "no such file.xyz", d) && GetBitmapResourceSize(ctx, "no such file.xyz") == -1);
    }
    ref::SetRefMode(2);
    std::printf("  %d sizes compared\n", compared);
    CHECK(compared > 1000);
    CHECK_EQ(bad, 0);
}
