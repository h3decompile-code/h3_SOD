// PCX diff tests (spec: re\notes\pcx.md): SetPixelFormat 0x55ae50, palettes 0x522a00 / 0x522b40,
// constructors H3LoadedPcx 0x44fc00 and H3LoadedPcx24 0x44f2f0, drawing 8->16 0x44fe10 and 24->16 0x44f410.
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/lod.h"
#include "h3/res/pcx.h"
#include "test.h"

using namespace h3::res;

namespace {

namespace a {
constexpr ref::Addr kSetPixelFormat = {0x55a8f0, 0x55ae50};   // fastcall(R, G, [B])
constexpr ref::Addr kPalFromBits = {0x522bc0, 0x522a00};      // thiscall(pal565, pal888obj, rB, rS, gB, gS, bB, bS)
constexpr ref::Addr kPalFromMasks = {0x522d00, 0x522b40};     // thiscall(pal565, pal888obj), masks from globals
constexpr ref::Addr kPal888Initiate = {0x523320, 0x523160};   // thiscall(pal888obj)
constexpr ref::Addr kPcx8Ctor = {0x44f4d0, 0x44fc00};         // thiscall(this, name, w, h, data, pal565obj, dataSize)
constexpr ref::Addr kPcx8SetPal888 = {0x44fb30, 0x450000};    // thiscall(this, pal888obj)
constexpr ref::Addr kPcx8Destroy = {0x44f4a0, 0x44fbd0};      // thiscall(this, flags)
constexpr ref::Addr kPcx8Draw16 = {0x44f940, 0x44fe10};       // thiscall(this, sx, sy, w, h, dst, dx, dy, dW, dH, pitch, skip0)
constexpr ref::Addr kPcx24Ctor = {0x44ea20, 0x44f2f0};        // thiscall(this, name, w, h, data, dataSize)
constexpr ref::Addr kPcx24Destroy = {0x44e9f0, 0x44f2c0};
constexpr ref::Addr kPcx24Draw16 = {0x44ece0, 0x44f410};      // thiscall(this, sx, sy, w, h, dst, dx, dy, dW, dH, pitch)
// Format globals (written by SetPixelFormat).
constexpr ref::Addr kRShift = {0x69e5e4, 0x69d604}, kGShift = {0x69e5e0, 0x69d600}, kBShift = {0x69e5d8, 0x69c8cc};
constexpr ref::Addr kRBits = {0x69e5dc, 0x69c8d0}, kGBits = {0x69e5d0, 0x69c8c4}, kBBits = {0x69e5f0, 0x69d610};
constexpr ref::Addr kRMask = {0x69ccb0, 0x69bcd4}, kGMask = {0x69ccac, 0x69bcd0}, kBMask = {0x69ccb4, 0x69bcd8};
}  // namespace a

uint32_t G(uint32_t addr) { uint32_t v; std::memcpy(&v, reinterpret_cast<void*>(addr), 4); return v; }

void RefSetFormat(const PixelFormat& f) { ref::CallFast<void>(a::kSetPixelFormat, f.rMask, f.gMask, f.bMask); }

// H3Palette888 object (0x31c): colors from +0x1c.
struct RefPal888 {
    alignas(4) uint8_t obj[0x31c];
    explicit RefPal888(const Palette888& p) {
        std::memset(obj, 0xA5, sizeof(obj));
        ref::CallThis<void*>(a::kPal888Initiate, static_cast<void*>(obj));
        std::memcpy(obj + 0x1c, p.data(), 0x300);
    }
};

Palette16 ReadPal16(const uint8_t* colors) { Palette16 p; std::memcpy(p.data(), colors, 0x200); return p; }

std::string DataPath(const char* n) { return test::OriginalDir() + "/Data/" + n; }

std::vector<PixelFormat> Formats(std::mt19937& rng) {
    std::vector<PixelFormat> v = {PixelFormat::Rgb565(), PixelFormat::FromMasks(0x7C00, 0x03E0, 0x001F),
                                  PixelFormat::FromMasks(0, 0, 0), PixelFormat::FromMasks(0xFF0000, 0xFF00, 0xFF),
                                  PixelFormat::FromMasks(0x001F, 0x07E0, 0xF800), PixelFormat::FromMasks(0xFFF00000, 0x000FFC00, 0x3FF)};
    for (int i = 0; i < 300; ++i) {
        auto contiguous = [&]() { int s = rng() % 32, l = rng() % 33; uint64_t m = ((1ull << l) - 1) << s; return uint32_t(m); };
        if (i % 3 == 0) v.push_back(PixelFormat::FromMasks(rng(), rng(), rng()));  // "ragged" masks
        else v.push_back(PixelFormat::FromMasks(contiguous(), contiguous(), contiguous()));
    }
    return v;
}

}  // namespace

TEST(Diff_Pcx_SetPixelFormat) {
    std::mt19937 rng(1);
    int bad = 0;
    for (const auto& f : Formats(rng)) {
        RefSetFormat(f);
        bool same = int(G(a::kRShift)) == f.rShift && int(G(a::kGShift)) == f.gShift && int(G(a::kBShift)) == f.bShift &&
                    int(G(a::kRBits)) == f.rBits && int(G(a::kGBits)) == f.gBits && int(G(a::kBBits)) == f.bBits &&
                    G(a::kRMask) == f.rMask && G(a::kGMask) == f.gMask && G(a::kBMask) == f.bMask;
        if (!same && bad++ < 5) test::Fail(__FILE__, __LINE__, "masks " + std::to_string(f.rMask) + "/" + std::to_string(f.gMask) + "/" + std::to_string(f.bMask));
    }
    CHECK_EQ(bad, 0);
}

TEST(Diff_Pcx_PaletteFromBits) {
    std::mt19937 rng(2);
    int bad = 0;
    for (int n = 0; n < test::Cases(2000); ++n) {
        Palette888 p;
        for (auto& c : p) c = uint8_t(rng());
        int args[6];
        for (int i = 0; i < 6; ++i) args[i] = (i % 2 == 0) ? int(rng() % 34) : int(rng() % 32);
        if (n % 4 == 0) { args[0] = 5; args[1] = 11; args[2] = 6; args[3] = 5; args[4] = 5; args[5] = 0; }  // 565
        RefPal888 src(p);
        alignas(4) uint8_t dst[0x21c];
        std::memset(dst, 0xA5, sizeof(dst));
        ref::CallThis<void*>(a::kPalFromBits, static_cast<void*>(dst), static_cast<void*>(src.obj), args[0], args[1], args[2], args[3], args[4], args[5]);
        if (ReadPal16(dst + 0x1c) != PaletteFromBits(p, args[0], args[1], args[2], args[3], args[4], args[5]) && bad++ < 5)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(n));
    }
    CHECK_EQ(bad, 0);
}

TEST(Diff_Pcx_PaletteFromMasks) {
    std::mt19937 rng(3);
    int bad = 0;
    for (const auto& f : Formats(rng)) {
        Palette888 p;
        for (auto& c : p) c = uint8_t(rng());
        RefSetFormat(f);
        RefPal888 src(p);
        alignas(4) uint8_t dst[0x21c];
        std::memset(dst, 0xA5, sizeof(dst));
        ref::CallThis<void*>(a::kPalFromMasks, static_cast<void*>(dst), static_cast<void*>(src.obj));
        if (ReadPal16(dst + 0x1c) != PaletteFromMasks(p, f) && bad++ < 5) test::Fail(__FILE__, __LINE__, "masks " + std::to_string(f.rMask));
    }
    CHECK_EQ(bad, 0);
}

TEST(Diff_Pcx8_AllFiles) {
    LodArchive lod;
    if (!lod.Open(DataPath("H3bitmap.lod"))) SKIP("no H3bitmap.lod");
    const PixelFormat fmt = PixelFormat::Rgb565();
    RefSetFormat(fmt);
    std::mt19937 rng(4);
    std::vector<uint8_t> data;
    int files = 0, bad = 0, draws = 0;
    for (int i = 0; i < int(lod.Entries().size()); ++i) {
        const LodEntry& e = lod.Entries()[i];
        if (e.type != 0x10 || !lod.Read(i, data)) continue;
        Pcx8 mine;
        if (!ParsePcx8(data.data(), data.size(), e.name, fmt, mine)) { if (bad++ < 5) test::Fail(__FILE__, __LINE__, std::string("parse ") + e.name); continue; }
        ++files;
        // Reference: as in H3LoadedPcx::Load: 565 palette from format globals, constructor, then SetPalette888.
        PcxHeader h;
        std::memcpy(&h, data.data(), sizeof(h));
        RefPal888 p888(mine.pal888);
        alignas(4) uint8_t p565[0x21c];
        ref::CallThis<void*>(a::kPalFromBits, static_cast<void*>(p565), static_cast<void*>(p888.obj), G(a::kRBits), G(a::kRShift),
                             G(a::kGBits), G(a::kGShift), G(a::kBBits), G(a::kBShift));
        alignas(4) uint8_t obj[0x56c];
        std::memset(obj, 0xA5, sizeof(obj));
        ref::CallThis<void*>(a::kPcx8Ctor, static_cast<void*>(obj), e.name, h.width, h.height,
                             static_cast<const void*>(data.data() + sizeof(h)), static_cast<void*>(p565), h.size);
        ref::CallThis<void>(a::kPcx8SetPal888, static_cast<void*>(obj), static_cast<void*>(p888.obj));
        uint8_t* buf;
        std::memcpy(&buf, obj + 0x30, 4);
        bool same = std::string(reinterpret_cast<char*>(obj + 4)) == mine.name && G(uintptr_t(obj + 0x24)) == uint32_t(mine.width) &&
                    G(uintptr_t(obj + 0x28)) == uint32_t(mine.height) && G(uintptr_t(obj + 0x2c)) == uint32_t(mine.scanline) &&
                    G(uintptr_t(obj + 0x1c)) == mine.bufSize && std::memcmp(buf, mine.pixels.data(), mine.bufSize) == 0 &&
                    ReadPal16(obj + 0x50) == mine.pal16 && std::memcmp(obj + 0x26c, mine.pal888.data(), 0x300) == 0;
        if (!same && bad++ < 5) test::Fail(__FILE__, __LINE__, std::string("fields ") + e.name);
        // Drawing 8->16 on some files: a random source rectangle inside the picture, a random destination point.
        if (files % 8 == 0 && mine.width > 0 && mine.height > 0) {
            for (int t = 0; t < 4; ++t) {
                int sw = 1 + int(rng() % mine.width), sh = 1 + int(rng() % mine.height);
                int sx = int(rng() % (mine.width - sw + 1)), sy = int(rng() % (mine.height - sh + 1));
                int dW = 1 + int(rng() % 120), dH = 1 + int(rng() % 120), pitch = dW * 2 + int(rng() % 3) * 2;
                int dx = int(rng() % 160) - 40, dy = int(rng() % 160) - 40;
                bool skip0 = rng() % 2;
                std::vector<uint16_t> d1(size_t(pitch / 2) * dH + 8, 0xBEEF), d2 = d1;
                ref::CallThis<void>(a::kPcx8Draw16, static_cast<void*>(obj), sx, sy, sw, sh, static_cast<void*>(d1.data()), dx, dy,
                                    dW, dH, pitch, char(skip0));
                DrawPcx8To16(mine, sx, sy, sw, sh, d2.data(), dx, dy, dW, dH, pitch, skip0);
                ++draws;
                if (d1 != d2 && bad++ < 5) test::Fail(__FILE__, __LINE__, std::string("drawing ") + e.name);
            }
        }
        ref::CallThis<void>(a::kPcx8Destroy, static_cast<void*>(obj), 0);
    }
    std::printf("  compared %d PCX (8 bit), %d drawings\n", files, draws);
    CHECK(files > 4000);
    CHECK_EQ(bad, 0);
}

TEST(Diff_Pcx24_AllFiles) {
    LodArchive lod;
    if (!lod.Open(DataPath("H3bitmap.lod"))) SKIP("no H3bitmap.lod");
    std::mt19937 rng(5);
    std::vector<uint8_t> data;
    int files = 0, bad = 0;
    const PixelFormat formats[] = {PixelFormat::Rgb565(), PixelFormat::FromMasks(0x7C00, 0x03E0, 0x001F)};
    for (int i = 0; i < int(lod.Entries().size()); ++i) {
        const LodEntry& e = lod.Entries()[i];
        if (e.type != 0x11 || !lod.Read(i, data)) continue;
        Pcx24 mine;
        if (!ParsePcx24(data.data(), data.size(), e.name, mine)) { if (bad++ < 5) test::Fail(__FILE__, __LINE__, std::string("parse ") + e.name); continue; }
        ++files;
        PcxHeader h;
        std::memcpy(&h, data.data(), sizeof(h));
        alignas(4) uint8_t obj[0x30];
        std::memset(obj, 0xA5, sizeof(obj));
        ref::CallThis<void*>(a::kPcx24Ctor, static_cast<void*>(obj), e.name, h.width, h.height,
                             static_cast<const void*>(data.data() + sizeof(h)), h.size);
        uint8_t* buf;
        std::memcpy(&buf, obj + 0x2c, 4);
        bool same = G(uintptr_t(obj + 0x24)) == uint32_t(mine.width) && G(uintptr_t(obj + 0x28)) == uint32_t(mine.height) &&
                    G(uintptr_t(obj + 0x1c)) == mine.bufSize && std::memcmp(buf, mine.pixels.data(), mine.bufSize) == 0;
        if (!same && bad++ < 5) test::Fail(__FILE__, __LINE__, std::string("fields ") + e.name);
        for (const auto& f : formats) {
            RefSetFormat(f);
            for (int t = 0; t < 3; ++t) {
                int sw = mine.width, sh = mine.height, sx = 0, sy = 0, dW = mine.width, dH = mine.height, dx = 0, dy = 0;
                if (t > 0) {
                    sw = 1 + int(rng() % mine.width); sh = 1 + int(rng() % mine.height);
                    sx = int(rng() % (mine.width - sw + 1)); sy = int(rng() % (mine.height - sh + 1));
                    dW = 1 + int(rng() % 200); dH = 1 + int(rng() % 200); dx = int(rng() % 240) - 40; dy = int(rng() % 240) - 40;
                }
                int pitch = dW * 2;
                std::vector<uint16_t> d1(size_t(dW) * dH + 8, 0xBEEF), d2 = d1;
                ref::CallThis<void>(a::kPcx24Draw16, static_cast<void*>(obj), sx, sy, sw, sh, static_cast<void*>(d1.data()), dx, dy, dW, dH, pitch);
                DrawPcx24To16(mine, sx, sy, sw, sh, d2.data(), dx, dy, dW, dH, pitch, f);
                if (d1 != d2 && bad++ < 5) test::Fail(__FILE__, __LINE__, std::string("drawing ") + e.name);
            }
        }
        ref::CallThis<void>(a::kPcx24Destroy, static_cast<void*>(obj), 0);
    }
    std::printf("  compared %d PCX (24 bit)\n", files);
    CHECK(files > 100);
    CHECK_EQ(bad, 0);
}
