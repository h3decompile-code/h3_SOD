#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "h3/res/def.h"
#include "h3/res/lod.h"
#include "test.h"

using namespace h3::res;

namespace {

std::string DataPath(const char* name) { return test::OriginalDir() + "/Data/" + name; }

Palette16 TagPalette() {  // pal[i] = 0x4000 | i: the index is visible from the pixel
    Palette16 p;
    for (int i = 0; i < 256; ++i) p[i] = uint16_t(0x4000 | i);
    return p;
}

void Put32(std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back(uint8_t(x >> (8 * i))); }
void Put16(std::vector<uint8_t>& v, uint16_t x) { v.push_back(uint8_t(x)); v.push_back(uint8_t(x >> 8)); }

// Draws a frame into a w x h buffer (filled with 0xFFFF), returns the pixels.
template <class Fn>
std::vector<uint16_t> Render(int w, int h, Fn&& fn) {
    std::vector<uint16_t> px(size_t(w) * h, 0xFFFF);
    DefBlit b;
    b.dst = reinterpret_cast<uint8_t*>(px.data());
    b.dW = w; b.dH = h; b.pitch = w * 2;
    fn(b);
    return px;
}

}  // namespace

TEST(Def_BlendMasks) {
    BlendMasks m565 = BlendMasks::FromMasks(0xF800, 0x07E0, 0x001F);
    CHECK_EQ(m565.half, 0x7BEF);
    CHECK_EQ(m565.quarter, 0x39E7);
    BlendMasks m555 = BlendMasks::FromMasks(0x7C00, 0x03E0, 0x001F);
    CHECK_EQ(m555.half, 0x3DEF);
    CHECK_EQ(m555.quarter, 0x1CE7);
}

TEST(Def_Format1) {
    // Full frame 8x2, non-empty part 4x2 with a left margin of 2. Row 0: raw [10, 11], a run of code 0 of length 2;
    // row 1: a run of code 5 of length 4.
    std::vector<uint8_t> d;
    Put32(d, 8);
    Put32(d, 14);
    d.insert(d.end(), {0xFF, 0x01, 10, 11, 0x00, 0x01});
    d.insert(d.end(), {0x05, 0x03});
    DefFrame f("test.pcx", 8, 2, d.data(), d.size(), uint32_t(d.size()), 1, 4, 2, 2, 0);
    const Palette16 pal = TagPalette();
    const BlendMasks m = BlendMasks::FromMasks(0xF800, 0x07E0, 0x001F);
    auto draw = [&](bool mirror, bool skip) {
        return Render(8, 2, [&](DefBlit& b) { b.sw = 8; b.sh = 2; DefDrawToPcx16(f, b, pal, m, mirror, skip); });
    };
    const uint16_t X = 0xFFFF;
    CHECK(draw(false, false) == (std::vector<uint16_t>{X, X, 0x400A, 0x400B, 0x4000, 0x4000, X, X,
                                                       X, X, 0x4005, 0x4005, 0x4005, 0x4005, X, X}));
    CHECK(draw(false, true) == (std::vector<uint16_t>{X, X, 0x400A, 0x400B, X, X, X, X, X, X, X, X, X, X, X, X}));
    CHECK(draw(true, false) == (std::vector<uint16_t>{X, X, 0x4000, 0x4000, 0x400B, 0x400A, X, X,
                                                      X, X, 0x4005, 0x4005, 0x4005, 0x4005, X, X}));
    // Clipping: source from x = 3, destination shifted by -1, so pixel x = 4 is drawn first.
    auto part = Render(4, 1, [&](DefBlit& b) { b.sx = 3; b.sw = 4; b.sh = 1; b.dx = -1; DefDrawToPcx16(f, b, pal, m, false, false); });
    CHECK(part == (std::vector<uint16_t>{0x4000, 0x4000, X, X}));
    // Shadows (DrawSpecial, color = 0): code 0 is not drawn, code 5 is skipped; raw pixels use the palette.
    auto sp = Render(8, 2, [&](DefBlit& b) { b.sw = 8; b.sh = 2; DefDrawSpecial(f, b, pal, m, false, 0, false); });
    CHECK(sp == (std::vector<uint16_t>{X, X, 0x400A, 0x400B, X, X, X, X, X, X, X, X, X, X, X, X}));
    // color != 0: code 5 is the outline color.
    auto sc = Render(8, 2, [&](DefBlit& b) { b.sw = 8; b.sh = 2; DefDrawSpecial(f, b, pal, m, false, 0x1234, false); });
    CHECK(sc == (std::vector<uint16_t>{X, X, 0x400A, 0x400B, X, X, X, X, X, X, 0x1234, 0x1234, 0x1234, 0x1234, X, X}));
}

TEST(Def_Format3) {
    // Frame 32x1: block 0 at offset 2; raw [1, 2], then a run of code 5 of length 30.
    std::vector<uint8_t> d;
    Put16(d, 2);
    d.insert(d.end(), {uint8_t(7 << 5 | 1), 1, 2, uint8_t(5 << 5 | 29)});
    DefFrame f("t3", 32, 1, d.data(), d.size(), uint32_t(d.size()), 3, 32, 1, 0, 0);
    const Palette16 pal = TagPalette();
    const BlendMasks m = BlendMasks::FromMasks(0xF800, 0x07E0, 0x001F);
    auto full = Render(32, 1, [&](DefBlit& b) { b.sw = 32; b.sh = 1; DefDraw3(f, b, pal, m, false, 0x1234); });
    std::vector<uint16_t> want(32, 0x1234);
    want[0] = 0x4001;
    want[1] = 0x4002;
    CHECK(full == want);
    auto none = Render(32, 1, [&](DefBlit& b) { b.sw = 32; b.sh = 1; DefDraw3(f, b, pal, m, false, 0); });
    std::vector<uint16_t> want0(32, 0xFFFF);
    want0[0] = 0x4001;
    want0[1] = 0x4002;
    CHECK(none == want0);
    // Starting mid-block: segment skipping goes from the start of the block (x0 & ~31).
    auto mid = Render(4, 1, [&](DefBlit& b) { b.sx = 1; b.sw = 4; b.sh = 1; DefDraw3(f, b, pal, m, false, 0x1234); });
    CHECK(mid == (std::vector<uint16_t>{0x4002, 0x1234, 0x1234, 0x1234}));
    // Shadow: code 5 is not drawn in Shadow3, raw pixels are skipped.
    auto sh = Render(32, 1, [&](DefBlit& b) { b.sw = 32; b.sh = 1; DefShadow3(f, b, m, false); });
    CHECK(sh == std::vector<uint16_t>(32, 0xFFFF));
}

TEST(Def_ParseAll) {
    LodArchive lod;
    if (!lod.Open(DataPath("H3sprite.lod"))) SKIP("no H3sprite.lod");
    std::vector<uint8_t> data;
    int defs = 0, failed = 0;
    size_t slots = 0;
    std::set<std::pair<uint32_t, int32_t>> typeComp;
    for (int i = 0; i < int(lod.Entries().size()); ++i) {
        const LodEntry& e = lod.Entries()[i];
        if (e.type < 0x40 || e.type > 0x49) continue;
        CHECK(lod.Read(i, data));
        std::unique_ptr<Def> def = ParseDef(data.data(), data.size(), e.name, PixelFormat::Rgb565());
        if (!def) {
            if (failed++ < 5) test::Fail(__FILE__, __LINE__, std::string("parse ") + e.name);
            continue;
        }
        ++defs;
        CHECK_EQ(def->groups.size(), size_t(DefGroupsByType(uint32_t(def->Type()))));
        for (const DefGroup& g : def->groups) {
            if (!g.active) continue;
            CHECK_EQ(g.frames.size(), size_t(g.capacity));
            slots += g.frames.size();
            for (const DefFrame* f : g.frames) typeComp.insert({uint32_t(def->Type()), f->comp});
        }
    }
    std::printf("  DEF: %d, frame slots: %zu\n", defs, slots);
    CHECK_EQ(defs, 2565);
    CHECK_EQ(failed, 0);
    // Formats by type (re\notes\def.md §2): 0x43/0x44: 3, 0x45: 0 and 2, the rest: 1.
    for (auto& tc : typeComp) {
        const int want = (tc.first == 0x43 || tc.first == 0x44) ? 3 : tc.first == 0x45 ? -1 : 1;
        if (want >= 0) CHECK_EQ(tc.second, want);
        else CHECK(tc.second == 0 || tc.second == 2);
    }
}
