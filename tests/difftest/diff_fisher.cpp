// Diff test of the Fisher-Price cheat in the resource loaders (h3/res/loader.*, ResourceContext::fisherPrice): with the
// cheat flag u8 [0x69e600] set, the image's PCX, 24-bit PCX, palette and DEF loaders adjust the 888 palette (or the
// 24-bit picture) with HSV (-1, -1, 1.5, 1.2) before converting to 16 bits.
#include <cctype>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"
#include "test.h"

using namespace h3::res;

namespace {
namespace a {
constexpr ref::Addr kFlag = {0x69e600, 0x69d620};            // u8: the Fisher-Price cheat
constexpr ref::Addr kSetPixelFormat = {0x55a8f0, 0x55ae50};  // fastcall(R, G, [B] masks)
constexpr ref::Addr kPcx8Load = {0x55aa10, 0x55af40};        // ECX = name
constexpr ref::Addr kPcx16Load = {0x55b1e0, 0x55b4b0};
constexpr ref::Addr kPal565Load = {0x55b5f0, 0x55b870};
constexpr ref::Addr kPal888Load = {0x55b680, 0x55b900};      // no cache: a TPalette24 the caller owns
constexpr ref::Addr kDefLoad = {0x55c9c0, 0x55c7a0};
}  // namespace a

template <class T> T F(const uint8_t* obj, int off) { T v; std::memcpy(&v, obj + off, sizeof(T)); return v; }
void RefRelease(uint8_t* r) { ref::CallThis<void>(F<uint32_t>(F<const uint8_t*>(r, 0), 4), static_cast<void*>(r)); }
void RefDestroy(uint8_t* r) { ref::CallThis<void>(F<uint32_t>(F<const uint8_t*>(r, 0), 0), static_cast<void*>(r), 1); }

std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool EndsWith(const std::string& s, const char* ext) { return s.size() > 4 && s.compare(s.size() - 4, 4, ext) == 0; }
}  // namespace

TEST(Diff_FisherPrice) {
    LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(0).IsOpen()) SKIP("no H3bitmap.lod");
    const int mode = 3;
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    ref::SetRefMode(mode);
    const PixelFormat fmt = PixelFormat::Rgb565();
    ref::CallFast<void>(a::kSetPixelFormat, fmt.rMask, fmt.gMask, fmt.bMask);

    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &set;
    ctx.mode = mode;
    ctx.format = fmt;
    ctx.fisherPrice = true;
    uint8_t* flag = reinterpret_cast<uint8_t*>(uintptr_t(uint32_t(a::kFlag)));
    *flag = 1;

    // The resources an earlier test left in the image's cache (EarlySetup's, a screen test's cursors): the image
    // would return them as loaded then, without the cheat; they are not loaded here.
    std::set<std::string> leftovers;
    for (const ref::RefCacheEntry& e : ref::RefCacheItems()) leftovers.insert(Lower(e.key));
    int bad = 0, pcx8 = 0, pcx16 = 0, pals = 0, defs = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 6) test::Fail(__FILE__, __LINE__, what);
    };
    std::vector<std::string> names[2];  // bitmap list, sprite list
    for (int l = 0; l < 2; ++l) {
        const LodList list = l == 0 ? LodList::Bitmaps : LodList::Sprites;
        for (int i = 0; i < LodSet::ListSize(mode, list); ++i)
            for (const LodEntry& e : set.Lod(LodSet::ListItem(mode, list, i)).Entries()) names[l].push_back(e.name);
    }
    for (size_t i = 0; i < names[0].size(); ++i) {
        const std::string& n = names[0][i];
        const std::string lo = Lower(n);
        if (leftovers.count(lo)) continue;
        int entry = -1;
        const int lod = set.Find(mode, LodList::Bitmaps, n.c_str(), &entry);
        if (lod < 0) continue;
        const uint32_t type = set.Lod(lod).Entries()[size_t(entry)].type;
        if (type == 0x10 && i % 2 == 0) {
            uint8_t* r = ref::CallThis<uint8_t*>(a::kPcx8Load, n.c_str());
            Pcx8Resource* m = LoadPcx8(ctx, n.c_str());
            ++pcx8;
            if (!r || !m) {
                if ((r == nullptr) != (m == nullptr)) fail("Pcx8 " + n + ": nullptr in only one");
            } else {
                const Pcx8& p = m->pcx;
                if (std::memcmp(r + 0x50, p.pal16.data(), 0x200) != 0 || std::memcmp(r + 0x26c, p.pal888.data(), 0x300) != 0 ||
                    std::memcmp(F<const uint8_t*>(r, 0x30), p.pixels.data(), p.bufSize) != 0)
                    fail("Pcx8 " + n);
            }
            if (r) RefRelease(r);
            if (m) cache.Release(m);
        } else if (type == 0x11 && i % 4 == 0) {
            uint8_t* r = ref::CallThis<uint8_t*>(a::kPcx16Load, n.c_str());
            Pcx16Resource* m = LoadPcx16(ctx, n.c_str());
            ++pcx16;
            if (!r || !m) {
                if ((r == nullptr) != (m == nullptr)) fail("Pcx16 " + n + ": nullptr in only one");
            } else if (F<int32_t>(r, 0x24) != m->width || F<int32_t>(r, 0x28) != m->height ||
                       (!m->pixels.empty() && std::memcmp(F<const uint8_t*>(r, 0x30), m->pixels.data(), m->pixels.size() * 2) != 0)) {
                fail("Pcx16 " + n);
            }
            if (r) RefRelease(r);
            if (m) cache.Release(m);
        } else if (EndsWith(lo, ".pal")) {
            uint8_t* r = ref::CallThis<uint8_t*>(a::kPal565Load, n.c_str());
            Palette565Resource* m = LoadPalette565(ctx, n.c_str());
            if ((r == nullptr) != (m == nullptr) || (r && std::memcmp(r + 0x1c, m->colors.data(), 0x200) != 0)) fail("Palette565 " + n);
            if (r) RefRelease(r);
            if (m) cache.Release(m);
            uint8_t* r8 = ref::CallFast<uint8_t*>(a::kPal888Load, n.c_str());
            Palette888 m8;
            const bool ok = LoadPalette888(ctx, n.c_str(), m8);
            if ((r8 == nullptr) == ok || (r8 && std::memcmp(r8 + 0x1c, m8.data(), 0x300) != 0)) fail("Palette888 " + n);
            if (r8) RefDestroy(r8);
            ++pals;
        }
    }
    for (size_t i = 0; i < names[1].size(); i += 5) {
        const std::string& n = names[1][i];
        if (!EndsWith(Lower(n), ".def") || leftovers.count(Lower(n))) continue;
        uint8_t* r = ref::CallThis<uint8_t*>(a::kDefLoad, n.c_str());
        Def* m = LoadDef(ctx, n.c_str());
        ++defs;
        if ((r == nullptr) != (m == nullptr)) {
            fail("DEF " + n + ": nullptr in only one");
        } else if (r) {
            const uint8_t* p16 = F<const uint8_t*>(r, 0x20);
            const uint8_t* p888 = F<const uint8_t*>(r, 0x24);
            if (!p16 || std::memcmp(p16 + 0x1c, m->pal16.data(), 0x200) != 0) fail("DEF " + n + ": 16-bit palette");
            else if (!p888 || std::memcmp(p888 + 0x1c, m->pal888.data(), 0x300) != 0) fail("DEF " + n + ": 888 palette");
        }
        if (r) RefRelease(r);
        if (m) cache.Release(m);
    }
    *flag = 0;
    std::printf("  with the cheat on: %d PCX, %d 24-bit PCX, %d palettes (565 and 888), %d DEFs\n", pcx8, pcx16, pals, defs);
    CHECK_EQ(bad, 0);
    CHECK_EQ(cache.Size(), size_t(0));
}
