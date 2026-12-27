// Block C0 (docs/true32.md): every drawing operation in 32 bits, narrowed to 565, is the 16-bit result where nothing is
// blended; blended pixels differ by the low bits the 16-bit pixel does not have. Also on every DEF and PCX of the game.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "h3/res/def.h"
#include "h3/res/font.h"
#include "h3/res/hsv.h"
#include "h3/res/lod.h"
#include "h3/res/pcx.h"
#include "h3/res/pixel.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/sprite.h"
#include "test.h"

using namespace h3::res;
using h3::ui::Bitmap16;

namespace {

const PixelFormat k565 = PixelFormat::Rgb565();
const BlendMasks kBlend = BlendMasks::FromFormat(PixelFormat::Rgb565());

// Surfaces of the given format while it lives.
struct Depth {
    explicit Depth(bool deep) { Bitmap16::deep = deep; }
    ~Depth() { Bitmap16::deep = false; }
};

uint32_t Noise(uint32_t& s) { return s = s * 1664525u + 1013904223u, s >> 8; }

Palette888 NoisePalette(uint32_t seed) {
    Palette888 p;
    for (uint8_t& c : p) c = uint8_t(Noise(seed));
    return p;
}

// A pair of equal surfaces, one of each format, filled with the same picture.
struct Pair {
    std::unique_ptr<Bitmap16> low, deep;
    Pair(int w, int h, uint32_t seed = 7) {
        {
            Depth d(false);
            low = std::make_unique<Bitmap16>(w, h);
        }
        {
            Depth d(true);
            deep = std::make_unique<Bitmap16>(w, h);
        }
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const uint32_t c = Noise(seed) & 0xffffff;
                *deep->Row<uint32_t>(x, y) = kOpaque | c;
                *low->Map(x, y) = Narrow565(c);
            }
    }
    template <class F>
    void Each(F&& fn) {
        fn(*low);
        fn(*deep);
    }
    // The largest difference of a channel, in 565 levels.
    int Difference() const {
        int worst = 0;
        for (int y = 0; y < low->Height(); ++y)
            for (int x = 0; x < low->Width(); ++x) {
                const int a = *low->Map(x, y), b = Narrow565(*deep->Row<uint32_t>(x, y));
                worst = std::max({worst, std::abs((a >> 11) - (b >> 11)), std::abs((a >> 5 & 63) - (b >> 5 & 63)),
                                  std::abs((a & 31) - (b & 31))});
            }
        return worst;
    }
};

}  // namespace

TEST(True32_Pixel) {
    for (uint32_t c = 0; c < 0x10000; ++c) CHECK_EQ(Narrow565(Widen565(c)), c);
    CHECK_EQ(Widen565(0xffff), 0xfff8fcf8u);  // HD's: no repeated high bits
    CHECK_EQ(DeepRgb(1, 2, 3), 0xff010203u);
}

TEST(True32_Palette) {
    const Palette888 p = NoisePalette(1);
    for (const Palette16& pal : {PaletteFromBits(p, k565), PaletteFromMasks(p, k565)})
        for (size_t i = 0; i < 256; ++i) {
            CHECK_EQ(pal.deep[i], DeepRgb(p[i * 3], p[i * 3 + 1], p[i * 3 + 2]));
            CHECK_EQ(pal[i], Narrow565(pal.deep[i]));
        }
    Palette16 pal = PaletteFromBits(p, k565);
    const Palette16 before = pal;
    CyclePalette16(pal, 10, 20, 3);
    CHECK_EQ(pal.deep[10], before.deep[13]);
    CHECK_EQ(pal[20], before[12]);
    CyclePalette16(pal, 10, 20, -3);
    CHECK(pal == before && pal.deep == before.deep);
    pal.Set(224, before, 32, 32);
    CHECK_EQ(pal.deep[255], before.deep[63]);
    CHECK_EQ(pal[255], before[63]);
    // The adjustments work on 8-bit channels: near the 16-bit result, not equal to it.
    pal = before;
    Gray16(pal, k565);
    for (size_t i = 10; i < 256; ++i) {
        const uint32_t was = before.deep[i];
        const int grey = int(std::max({was & 0xff, was >> 8 & 0xff, was >> 16 & 0xff}));
        for (int shift : {0, 8, 16}) CHECK(std::abs(int(pal.deep[i] >> shift & 0xff) - grey) <= 1);  // rounded down
    }
    pal = before;
    AdjustSaturation16(pal, k565, 1.0f);
    int lost = 0;
    for (size_t i = 0; i < 256; ++i) {
        const uint32_t was = before.deep[i], red = was >> 16 & 0xff, green = was >> 8 & 0xff, blue = was & 0xff;
        // HD.True32's own fault, kept: red and blue equal and the brightest lose the blue (HdTrue32_Palettes).
        const bool faulty = red == blue && red > green;
        for (int shift : {0, 8, 16}) {
            const bool near = std::abs(int(pal.deep[i] >> shift & 0xff) - int(was >> shift & 0xff)) <= 1;
            CHECK(near || (faulty && shift == 0));
            lost += !near;
        }
    }
    CHECK(lost > 0);
}

TEST(True32_Surface) {
    Pair a(40, 30), b(50, 20, 99);
    auto both = [&](const std::function<void(Bitmap16&, Bitmap16&)>& fn) {
        fn(*a.low, *b.low);
        fn(*a.deep, *b.deep);
    };
    both([](Bitmap16& s, Bitmap16& t) { s.Draw(3, 4, 30, 20, t, -2, 5, false); });
    CHECK_EQ(b.Difference(), 0);
    both([](Bitmap16& s, Bitmap16& t) { s.Grab(t, -3, 4); });
    CHECK_EQ(a.Difference(), 0);
    a.Each([](Bitmap16& s) { s.FillColour(5, 5, 10, 90, 0x1234); });
    a.Each([](Bitmap16& s) { s.FrameRect(20, 2, 12, 9, 0xa4a5); });
    a.Each([](Bitmap16& s) { s.SetPixel(1, 1, 0xf81f); });
    CHECK_EQ(a.Difference(), 0);
    a.Each([](Bitmap16& s) { s.Darken(8, 0, 90, 90); });
    CHECK_EQ(a.Difference(), 0);
    // HD.True32's own ways with a 565 number (h3_hdstand HdTrue32_Bitmap): the fill stores it as it is, the colouring
    // turns the place grey.
    Pair own(6, 6, 7);
    own.deep->FillRect(0, 0, 3, 6, 0x1234);
    CHECK_EQ(*own.deep->Row<uint32_t>(2, 5), 0x1234u);
    const uint32_t was = *own.deep->Row<uint32_t>(4, 4);
    own.deep->Colorize(3, 0, 3, 6, uint16_t(0x8a20));
    const uint32_t top = std::max({was & 0xff, was >> 8 & 0xff, was >> 16 & 0xff});
    CHECK_EQ(*own.deep->Row<uint32_t>(4, 4) & 0xffffff, top * 0x10101);
    // The transparent colour of a copy.
    Pair key(8, 8), under(8, 8, 5);
    key.Each([](Bitmap16& s) { s.FillRect(2, 2, 4, 4, Bitmap16::kKey); });
    const uint32_t kept = *under.deep->Row<uint32_t>(3, 3);
    key.low->Draw(0, 0, 8, 8, *under.low, 0, 0, true);
    key.deep->Draw(0, 0, 8, 8, *under.deep, 0, 0, true);
    CHECK_EQ(under.Difference(), 0);
    CHECK_EQ(*under.deep->Row<uint32_t>(3, 3), kept);
    CHECK_EQ(*under.deep->Row<uint32_t>(0, 0), *key.deep->Row<uint32_t>(0, 0));
    // From one format to the other.
    Pair c(8, 8, 11), d(8, 8, 12);
    c.low->Draw(0, 0, 8, 8, *d.deep, 0, 0, false);
    c.deep->Draw(0, 0, 8, 8, *d.low, 0, 0, false);
    CHECK_EQ(d.Difference(), 0);
}

TEST(True32_Font) {
    FontSpec spec{};
    spec.height = 3;
    spec.width['A'] = {0, 3, 0};
    const uint8_t glyph[] = {0, 0, 0, 0, 0xff, 7, 0, 0, 0};  // one pixel of the text and one of another colour
    const Palette16 pal = PaletteFromBits(NoisePalette(3), k565);
    const auto draw = [&](const char* name, Pair& p) {
        Font f(name, spec, glyph, sizeof glyph);
        f.palette = pal;
        p.Each([&](Bitmap16& s) { f.DrawCharacter('A', s.Text(), 2, 2, 40); });
        CHECK_EQ(*p.deep->Row<uint32_t>(3, 3), pal.deep[40]);
    };
    const auto at = [](Pair& p, int x, int y) { return *p.deep->Row<uint32_t>(x, y) & 0xffffff; };
    Pair plain(10, 10), same(10, 10), shade(10, 10), shadow(10, 10), outline(10, 10);
    Font::plainDeep = true;
    draw("smalfont.fnt", plain);
    Font::plainDeep = false;
    CHECK_EQ(plain.Difference(), 0);
    const uint32_t under = at(shade, 4, 4), beside = at(shade, 4, 3);
    draw("timesfnt.fnt", same);
    CHECK_EQ(at(same, 4, 3), 0u);  // the glyph's other colour is black
    draw("smalfont.fnt", shade);
    CHECK_EQ(at(shade, 4, 4), under >> 1 & 0x7f7f7f);
    CHECK_EQ(at(shade, 4, 3), beside);
    draw("MedFont.fnt", shadow);
    CHECK_EQ(at(shadow, 4, 4), 0u);
    draw("Verd10b.fnt", outline);
    CHECK_EQ(at(outline, 2, 3) | at(outline, 4, 3) | at(outline, 3, 2) | at(outline, 3, 4), 0u);
    CHECK_EQ(at(outline, 4, 4), under);
    // A glyph at the surface's end writes nothing past it.
    Font f("bigfont.fnt", spec, glyph, sizeof glyph);
    f.palette = pal;
    Pair edge(10, 10);
    f.DrawCharacter('A', edge.deep->Text(), 8, 8, 40);
}

// Every sprite and picture of the game in both formats, each decoder.
TEST(True32_GameFiles) {
    const std::string dir = test::OriginalDir() + "/Data/";
    int sprites = 0, pictures = 0, pictures24 = 0, worst = 0;
    for (const char* name : {"H3sprite.lod", "H3ab_spr.lod", "H3bitmap.lod", "H3ab_bmp.lod"}) {
        LodArchive lod;
        if (!lod.Open(dir + name)) continue;
        int n = 0;
        for (int i = 0; i < int(lod.Entries().size()); ++i) {
            const std::string file = lod.Entries()[size_t(i)].name;
            const std::string ext = file.size() > 4 ? file.substr(file.size() - 4) : "";
            std::vector<uint8_t> d;
            if (_stricmp(ext.c_str(), ".def") == 0) {
                if (++n % 5 || !lod.Read(i, d)) continue;  // every fifth sprite, its first frames
                const std::unique_ptr<Def> def = ParseDef(d.data(), d.size(), file.c_str(), k565);
                if (!def) continue;
                ++sprites;
                for (int seq = 0; seq < int(def->groups.size()); ++seq) {
                    const DefFrame* f = h3::ui::SpriteFrame(*def, seq, 0);
                    if (!f || !ValidateDefFrame(*f) || f->fullW > 800 || f->fullH > 600) continue;
                    Pair opaque(f->fullW, f->fullH), blended(f->fullW, f->fullH);
                    opaque.Each([&](Bitmap16& s) {
                        const DefBlit b = h3::ui::BlitTo(s, 0, 0, f->fullW, f->fullH, 0, 0);
                        DefDrawToPcx16(*f, b, def->pal16, kBlend, true, true);
                        DefDraw3(*f, b, def->pal16, kBlend, false, 0x1234);
                    });
                    if (f->comp != 1) CHECK_EQ(opaque.Difference(), 0);
                    blended.Each([&](Bitmap16& s) {
                        const DefBlit b = h3::ui::BlitTo(s, 0, 0, f->fullW, f->fullH, 0, 0);
                        if (f->comp == 1) DefDrawSpecial(*f, b, def->pal16, kBlend, false, 0xa4a5, false);
                        else if (f->comp == 2) DefShadow2(*f, b, kBlend, false, false);
                        else if (f->comp == 3) DefShadow3(*f, b, kBlend, false);
                        DefDrawTransparent(*f, b, def->pal16, kBlend, true, true);
                    });
                    worst = std::max(worst, blended.Difference());
                }
            } else if (_stricmp(ext.c_str(), ".pcx") == 0) {
                if (++n % 3 || !lod.Read(i, d)) continue;
                Pcx8 p8;
                Pcx24 p24;
                if (ParsePcx8(d.data(), d.size(), file, k565, p8) && p8.bufSize == uint32_t(p8.width * p8.height)) {
                    ++pictures;
                    Pair s(p8.width, p8.height);
                    s.Each([&](Bitmap16& b) { h3::ui::DrawPcx8(p8, 0, 0, p8.width, p8.height, b, 0, 0, pictures % 2 == 0); });
                    CHECK_EQ(s.Difference(), 0);
                } else if (ParsePcx24(d.data(), d.size(), file, p24) && p24.bufSize == uint32_t(p24.width * p24.height * 3)) {
                    ++pictures24;
                    Pair s(p24.width, p24.height);
                    s.Each([&](Bitmap16& b) { DrawPcx24(p24, 0, 0, p24.width, p24.height, b.Target(), 0, 0, k565); });
                    CHECK_EQ(s.Difference(), 0);
                }
            }
        }
    }
    std::printf("  %d sprites, %d + %d pictures; blended pixels differ by up to %d levels\n", sprites, pictures, pictures24, worst);
    CHECK(worst <= 2);  // two halvings one over the other
    if (std::getenv("H3_ORIGINAL_DIR")) CHECK(sprites > 0 && pictures > 0 && pictures24 > 0);
}
