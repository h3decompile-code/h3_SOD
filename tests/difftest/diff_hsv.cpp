// Diff test of the HSV adjustment, the "Fisher-Price" cheat (h3/res/hsv.h): the original's RGBToHSV, HSVToRGB and three
// AdjustHSV on random colors and parameters; floats are compared bitwise.
#include <cmath>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/hsv.h"
#include "test.h"

using namespace h3::res;

namespace {
namespace a {
constexpr ref::Addr kRgbToHsv = {0x523680, 0x5234c0};      // fastcall(r, g, b, float* h, float* s, float* v)
constexpr ref::Addr kHsvToRgb = {0x5237e0, 0x523620};      // fastcall(u32* r, u32* g, float h, float s, float v, u32* b)
constexpr ref::Addr kAdjust888 = {0x523470, 0x5232b0};     // thiscall(pal888, hueTarget, hueMix, satK, valK)
constexpr ref::Addr kAdjustPcx24 = {0x44ee60, 0x44f590};   // thiscall(pcx24, x, y, w, h, 4 float)
constexpr ref::Addr kAdjust16 = {0x523040, 0x522e80};      // thiscall(pal16, 4 float)
constexpr ref::Addr kSetPixelFormat = {0x55a8f0, 0x55ae50};  // fastcall(R, G, [B])
}  // namespace a

uint32_t Bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

std::vector<HsvAdjust> Params(std::mt19937& rng) {
    std::vector<HsvAdjust> v = {HsvAdjust::FisherPrice(), {-1, -1, 1, 1}, {0.5f, 0.25f, 0.5f, 0.8f}, {0.9f, 1, 2, 3},
                                {0.1f, 0.6f, 1.5f, 1.2f}, {0, 0, 0, 0}, {1, 2, -0.5f, 0.3f}, {0.75f, 0.5f, 1.0001f, 1}};
    static const float kMix[] = {-1, 0, 0.3f, 0.5f, 1, 2};
    static const float kK[] = {-1, 0, 0.25f, 0.5f, 1, 1.2f, 1.5f, 3, 100};
    for (int i = 0; i < 24; ++i)
        v.push_back({float(rng() % 1001) / 1000.0f, kMix[rng() % 6], kK[rng() % 9], kK[rng() % 9]});
    return v;
}
}  // namespace

TEST(Diff_Hsv_Convert) {
    std::mt19937 rng(71);
    int bad = 0, n = 0;
    // RGBToHSV: channels c * 0x808080 (as the callers do) and arbitrary u32.
    for (int i = 0; i < 200000; ++i, ++n) {
        uint32_t c[3];
        for (uint32_t& x : c) x = i % 3 == 2 ? uint32_t(rng()) : uint32_t(rng() % 256) * 0x808080u;
        if (i % 7 == 0) c[rng() % 3] = c[(rng() % 2) + 1 == 1 ? 1 : 2];  // equal channels
        float h1, s1, v1, h2, s2, v2;
        ref::CallFast<void>(a::kRgbToHsv, c[0], c[1], c[2], &h1, &s1, &v1);
        RgbToHsv(c[0], c[1], c[2], h2, s2, v2);
        if ((Bits(h1) != Bits(h2) || Bits(s1) != Bits(s2) || Bits(v1) != Bits(v2)) && bad++ < 5)
            test::Fail(__FILE__, __LINE__, "RGBToHSV " + std::to_string(c[0]) + "," + std::to_string(c[1]) + "," + std::to_string(c[2]));
    }
    // HSVToRGB: h in [-0.5, 1.5] (including exactly 0 and 1), s and v in [0, 1], edge values.
    static const float kEdge[] = {0.0f, 1.0f, 0.5f, 1.0f / 6, 5.0f / 6, 0.99999994f, -0.0f, 1e-30f, 2.0f, -1.0f};
    for (int i = 0; i < 200000; ++i, ++n) {
        auto rnd = [&](float lo, float hi) { return lo + (hi - lo) * float(rng() % 1000001) / 1000000.0f; };
        float h = i % 5 == 0 ? kEdge[rng() % 10] : rnd(-0.5f, 1.5f);
        float s = i % 7 == 0 ? kEdge[rng() % 10] : rnd(0, 1);
        float v = i % 11 == 0 ? kEdge[rng() % 10] : rnd(0, 1);
        uint32_t r1 = 0xdeadbeef, g1 = 0xdeadbeef, b1 = 0xdeadbeef, r2 = r1, g2 = g1, b2 = b1;
        ref::CallFast<void>(a::kHsvToRgb, &r1, &g1, h, s, v, &b1);
        HsvToRgb(h, s, v, r2, g2, b2);
        if ((r1 != r2 || g1 != g2 || b1 != b2) && bad++ < 5)
            test::Fail(__FILE__, __LINE__, "HSVToRGB " + std::to_string(h) + "," + std::to_string(s) + "," + std::to_string(v));
    }
    std::printf("  compared %d conversions\n", n);
    CHECK_EQ(bad, 0);
}

TEST(Diff_Hsv_Adjust) {
    std::mt19937 rng(72);
    const std::vector<HsvAdjust> params = Params(rng);
    int bad = 0, runs = 0;
    // TPalette24: object 0x31c, colors from +0x1c.
    for (const HsvAdjust& p : params)
        for (int k = 0; k < 8; ++k, ++runs) {
            std::vector<uint8_t> obj(0x31c, 0xa5);
            Palette888 mine;
            for (auto& c : mine) c = uint8_t(rng());
            std::memcpy(obj.data() + 0x1c, mine.data(), mine.size());
            ref::CallThis<void>(a::kAdjust888, static_cast<void*>(obj.data()), p.hueTarget, p.hueMix, p.satK, p.valK);
            AdjustHsv888(mine, p);
            if (std::memcmp(obj.data() + 0x1c, mine.data(), mine.size()) != 0 && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "TPalette24 " + std::to_string(p.hueMix) + " " + std::to_string(p.satK) + " " + std::to_string(p.valK));
        }
    // Bitmap24Bit: object 0x30 (+0x24 width, +0x28 height, +0x2c pixels), a random rectangle inside.
    for (const HsvAdjust& p : params)
        for (int k = 0; k < 6; ++k, ++runs) {
            Pcx24 pic;
            pic.width = 1 + int(rng() % 40);
            pic.height = 1 + int(rng() % 30);
            pic.pixels.resize(size_t(pic.width) * pic.height * 3);
            for (auto& c : pic.pixels) c = uint8_t(rng());
            std::vector<uint8_t> theirs = pic.pixels;
            const int x = int(rng() % uint32_t(pic.width)), y = int(rng() % uint32_t(pic.height));
            const int w = int(rng() % uint32_t(pic.width - x + 1)), h = int(rng() % uint32_t(pic.height - y + 1));
            std::vector<uint8_t> obj(0x30, 0);
            std::memcpy(obj.data() + 0x24, &pic.width, 4);
            std::memcpy(obj.data() + 0x28, &pic.height, 4);
            uint8_t* px = theirs.data();
            std::memcpy(obj.data() + 0x2c, &px, 4);
            ref::CallThis<void>(a::kAdjustPcx24, static_cast<void*>(obj.data()), x, y, w, h, p.hueTarget, p.hueMix, p.satK, p.valK);
            CHECK(AdjustHsvPcx24(pic, x, y, w, h, p));
            if (theirs != pic.pixels && bad++ < 5) test::Fail(__FILE__, __LINE__, "Bitmap24Bit " + std::to_string(p.satK));
        }
    // TPalette16: object 0x21c, u16 colors from +0x1c; masks: SetPixelFormat globals (565, 555 and a "ragged" format).
    const PixelFormat formats[] = {PixelFormat::Rgb565(), PixelFormat::FromMasks(0x7c00, 0x03e0, 0x001f),
                                   PixelFormat::FromMasks(0x001f, 0x07e0, 0xf800), PixelFormat::FromMasks(0x0f0f, 0x30f0, 0xc000)};
    for (const PixelFormat& f : formats) {
        ref::CallFast<void>(a::kSetPixelFormat, f.rMask, f.gMask, f.bMask);
        for (const HsvAdjust& p : params)
            for (int k = 0; k < 4; ++k, ++runs) {
                std::vector<uint8_t> obj(0x21c, 0x5a);
                Palette16 mine;
                for (auto& c : mine) c = uint16_t(rng());
                std::memcpy(obj.data() + 0x1c, mine.data(), sizeof(mine));
                ref::CallThis<void>(a::kAdjust16, static_cast<void*>(obj.data()), p.hueTarget, p.hueMix, p.satK, p.valK);
                CHECK(AdjustHsv16(mine, f, p));
                if (std::memcmp(obj.data() + 0x1c, mine.data(), sizeof(mine)) != 0 && bad++ < 5)
                    test::Fail(__FILE__, __LINE__, "TPalette16 masks " + std::to_string(f.rMask) + " " + std::to_string(p.satK));
            }
    }
    const PixelFormat f565 = PixelFormat::Rgb565();
    ref::CallFast<void>(a::kSetPixelFormat, f565.rMask, f565.gMask, f565.bMask);
    std::printf("  runs %d (parameter sets %zu)\n", runs, params.size());
    CHECK_EQ(bad, 0);
}
