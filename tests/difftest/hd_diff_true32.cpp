// Block C0 (docs/true32.md): our 32-bit drawing against HD Mod's own, HD.True32 (HD_TC2.dll), on the HD stand. Its
// hooks replace the image's functions with the original's calling conventions, so each is called at its address in the
// image with HD.True32's injections alone. Colours are compared, not the unused fourth byte. Needs a copy of the game
// with a 32-bit <Graphics.Mode> (4): Reference/HD_Stand/game_tc32.
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "difftest/hd_stand.h"
#include "difftest/ref_image.h"
#include "h3/res/def.h"
#include "h3/res/font.h"
#include "h3/res/hsv.h"
#include "h3/res/lod.h"
#include "h3/res/pcx.h"
#include "h3/res/pixel.h"
#include "h3/ui/bitmap16.h"
#include "test.h"

using namespace h3::res;
using h3::ui::Bitmap16;

namespace {

constexpr ref::Addr Eng(uint32_t a) { return {a, 0}; }

constexpr ref::Addr kDraw = Eng(0x44df80), kGrab = Eng(0x44e0c0), kFillRect = Eng(0x44e190), kFrameRect = Eng(0x44e210);
constexpr ref::Addr kDarken = Eng(0x44e2c0), kDarkenMask = Eng(0x44e370), kColorize = Eng(0x44e450);
constexpr ref::Addr kColorizeHs = Eng(0x44e610), kPcx24Draw = Eng(0x44ece0), kPcx8Draw = Eng(0x44f940);
constexpr ref::Addr kFrameCtor = Eng(0x47bc80), kFrameDtor = Eng(0x47bd50);
constexpr ref::Addr kFrameDraw[8] = {Eng(0x47be90), Eng(0x47c300), Eng(0x47e880), Eng(0x47d660),
                                     Eng(0x47e140), Eng(0x47c9c0), Eng(0x47ce10), Eng(0x47d250)};
constexpr ref::Addr kFontCtor = Eng(0x4b4dd0), kFontDtor = Eng(0x4b4e70), kDrawChar = Eng(0x4b4f00);
constexpr ref::Addr kPal888Ctor = Eng(0x523370), kPalFromBits = Eng(0x522bc0), kPalDtor = Eng(0x522e30);
constexpr ref::Addr kCycle = Eng(0x522e40), kSaturation = Eng(0x522f00), kAdjustHsv = Eng(0x523040), kGray = Eng(0x523240);
constexpr int kWidePalette = 0x218;    // TPalette16: HD's 32-bit table (over the last two 16-bit entries)
constexpr int kWidePcx8 = 0x24c;       // Bitmap816: the same of its palette
constexpr int kWideFont = 0x1254;      // font: the same of its palette
constexpr uint32_t kColour = 0xffffff;

using Pixels = std::vector<uint32_t>;

// HD.True32's injections (re/patchmap/hd_injections.csv).
const std::vector<uint32_t>& True32() {
    static const std::vector<uint32_t> list = [] {
        std::vector<uint32_t> a;
        std::ifstream f(std::string(H3_REPO_DIR) + "/re/patchmap/hd_injections.csv");
        for (std::string line; std::getline(f, line);)
            if (line.find(",HD.True32,text,") != std::string::npos) a.push_back(uint32_t(std::strtoul(line.c_str(), nullptr, 16)));
        return a;
    }();
    return list;
}

// Whether the stand's copy runs HD.True32: its hook stands at Bitmap16Bit::Draw.
bool Installed() {
    return GetModuleHandleA("HD_TC2.dll") && *reinterpret_cast<const uint8_t*>(uintptr_t(uint32_t(kDraw))) == 0xe9;
}

struct RefBitmap {
    alignas(4) uint8_t raw[0x56c] = {};
    RefBitmap(int w, int h, int pitch, const void* map) {
        const int size = pitch * h;
        std::memcpy(raw + 0x1c, &size, 4);
        std::memcpy(raw + 0x20, &size, 4);
        std::memcpy(raw + 0x24, &w, 4);
        std::memcpy(raw + 0x28, &h, 4);
        std::memcpy(raw + 0x2c, &pitch, 4);
        std::memcpy(raw + 0x30, &map, 4);
    }
    void* p() { return raw; }
};

struct Surface {
    int w, h;
    Pixels px;
    Surface(std::mt19937& rng, int width, int height) : w(width), h(height), px(size_t(width) * height) {
        for (uint32_t& p : px) p = rng() % 8 == 0 ? (rng() % 2 ? 1u : kOpaque) : kOpaque | (rng() & kColour);
    }
    int Pitch() const { return w * 4; }
    uint8_t* Bytes() { return reinterpret_cast<uint8_t*>(px.data()); }
};

int Between(std::mt19937& rng, int lo, int hi) { return lo + int(rng() % uint32_t(hi - lo + 1)); }

// The largest difference of a channel; at: the first pixel that differs.
int Difference(const Pixels& a, const Pixels& b, size_t& at) {
    int worst = 0;
    for (size_t i = 0; i < a.size(); ++i)
        for (int shift : {0, 8, 16}) {
            const int d = std::abs(int(a[i] >> shift & 0xff) - int(b[i] >> shift & 0xff));
            if (d && !worst) at = i;
            worst = d > worst ? d : worst;
        }
    return worst;
}

struct Tally {
    int calls = 0, drawn = 0, different = 0, worst = 0;
    std::string first;
    void Add(const Pixels& before, const Pixels& hd, const Pixels& ours, const std::string& what) {
        ++calls;
        if (hd != before) ++drawn;
        size_t at = 0;
        const int d = Difference(hd, ours, at);
        if (!d) return;
        if (!different++) {
            char t[128];
            std::snprintf(t, sizeof t, ": pixel %zu was %08x HD %08x ours %08x", at, before[at], hd[at], ours[at]);
            first = what + t;
        }
        if (d > worst) worst = d;
    }
    void Print(const char* name) const {
        std::printf("  %-18s %6d calls, %6d drew, %5d differ (by up to %d) %s\n", name, calls, drawn, different, worst, first.c_str());
    }
};

Palette16 RandomPalette(std::mt19937& rng) {
    Palette888 p;
    for (uint8_t& c : p) c = uint8_t(rng());
    return PaletteFromBits(p, PixelFormat::Rgb565());
}

// A TPalette16 as HD.True32 has it.
struct RefPalette {
    alignas(4) uint8_t raw[0x21c] = {};
    uint32_t wide[256];
    explicit RefPalette(const Palette16& p) {
        std::memcpy(raw + 0x1c, p.data(), 0x200);
        std::memcpy(wide, p.deep.data(), sizeof wide);
        void* w = wide;
        std::memcpy(raw + kWidePalette, &w, 4);
    }
};

}  // namespace

// For the other files' tests on a 32-bit surface.
namespace hd {
const std::vector<uint32_t>& True32Injections() { return True32(); }
}  // namespace hd

TEST(HdTrue32_Bitmap) {
    if (!Installed()) SKIP("HD.True32 is not installed on this stand");
    hd::OriginalWith only(True32());
    CHECK_EQ(only.Found(), int(True32().size()));
    std::mt19937 rng(3201);
    const char* const names[] = {"Draw", "Grab", "FillRect", "FrameRect", "Darken", "Darken by mask", "Colorize 565", "Colorize HS"};
    Tally tally[std::size(names)];
    for (int i = 0; i < test::Cases(40000); ++i) {
        const Surface base(rng, 1 + int(rng() % 48), 1 + int(rng() % 40));
        Surface mine = base, theirs = base;
        RefBitmap rb(base.w, base.h, base.Pitch(), theirs.px.data());
        Bitmap16 mb;
        mb.ReferenceBytes(base.w, base.h, base.Pitch(), mine.Bytes(), true);
        const int op = i % int(std::size(names));
        const int x = Between(rng, 0, base.w - 1), y = Between(rng, 0, base.h - 1);
        const int w = Between(rng, 1, base.w - x), h = Between(rng, 1, base.h - y);
        std::string what;
        if (op == 0 || op == 1) {
            Surface src(rng, 1 + int(rng() % 60), 1 + int(rng() % 60));
            Bitmap16 ms;
            ms.ReferenceBytes(src.w, src.h, src.Pitch(), src.Bytes(), true);
            RefBitmap rs(src.w, src.h, src.Pitch(), src.px.data());
            if (op == 0) {
                const int sx = Between(rng, 0, src.w - 1), sy = Between(rng, 0, src.h - 1);
                const int sw = Between(rng, 0, src.w - sx), sh = Between(rng, 0, src.h - sy);
                const int dx = Between(rng, -src.w, base.w + 2), dy = Between(rng, -src.h, base.h + 2);
                const bool key = rng() % 2;
                ref::CallThis<void>(kDraw, rs.p(), sx, sy, sw, sh, static_cast<void*>(theirs.px.data()), dx, dy, base.w, base.h, base.Pitch(), int(key));
                ms.Draw(sx, sy, sw, sh, mb, dx, dy, key);
                what = key ? "with the key" : "whole";
            } else {
                const int sx = Between(rng, -base.w, src.w), sy = Between(rng, -base.h, src.h);
                ref::CallThis<void>(kGrab, rb.p(), static_cast<const void*>(src.px.data()), sx, sy, src.w, src.h, src.Pitch());
                mb.Grab(ms, sx, sy);
            }
        } else if (op == 2 || op == 3) {
            const uint32_t c = rng() & 0xffff;
            // HD stores FillRect's 565 number itself as a 32-bit pixel (the game's own fills are 0 and the key 1).
            if (op == 2) {
                ref::CallThis<void>(kFillRect, rb.p(), x, y, w, h, int(c));
                mb.FillRect(x, y, w, h, uint16_t(c));
            } else {
                ref::CallThis<void>(kFrameRect, rb.p(), x, y, w, h, int(c));
                mb.FrameRect(x, y, w, h, uint16_t(c));
            }
            what = "colour " + std::to_string(c);
        } else if (op == 4) {
            ref::CallThis<void>(kDarken, rb.p(), x, y, w, h);
            mb.Darken(x, y, w, h);
        } else if (op == 5) {
            Pcx8 mask;
            mask.width = mask.scanline = base.w + 8;
            mask.height = base.h + 8;
            mask.pixels.resize(size_t(mask.width) * mask.height);
            for (auto& m : mask.pixels) m = rng() % 2 ? 0 : uint8_t(rng());
            const int sx = Between(rng, 0, 6), sy = Between(rng, 0, 6);
            RefBitmap rm(mask.width, mask.height, mask.scanline, mask.pixels.data());
            ref::CallThis<void>(kDarkenMask, rb.p(), x, y, w, h, rm.p(), sx, sy);
            mb.Darken(x, y, w, h, mask, sx, sy);
        } else if (op == 6) {
            const uint32_t c = rng() % 4 ? rng() & 0xffff : rng() % 2 ? rng() & 0xff : rng() & 0xff00;
            ref::CallThis<void>(kColorize, rb.p(), x, y, w, h, int(c));
            mb.Colorize(x, y, w, h, uint16_t(c));
            what = "colour " + std::to_string(c);
        } else {
            const float hue = float(rng() % 100000) / 100000.0f, sat = float(rng() % 100000) / 100000.0f;
            ref::CallThis<void>(kColorizeHs, rb.p(), x, y, w, h, hue, sat);
            mb.Colorize(x, y, w, h, hue, sat);
        }
        tally[op].Add(base.px, theirs.px, mine.px, what);
    }
    for (size_t i = 0; i < std::size(names); ++i) {
        tally[i].Print(names[i]);
        CHECK(tally[i].drawn > 0);
        CHECK_EQ(tally[i].different, 0);
    }
}

// Real sprites through the eight decoders, whole and clipped by the surface's edges.
TEST(HdTrue32_Sprites) {
    if (!Installed()) SKIP("HD.True32 is not installed on this stand");
    LodArchive lod;
    if (!lod.Open(test::OriginalDir() + "/Data/H3sprite.lod")) SKIP("no H3sprite.lod");
    hd::OriginalWith only(True32());
    std::mt19937 rng(3202);
    const char* const names[8] = {"Draw", "DrawSpecial", "DrawTransparent", "DrawTile", "DrawTileShadow", "DrawAdvObj", "DrawAdvObj flag", "DrawAdvObj shadow"};
    const BlendMasks masks = BlendMasks::FromFormat(PixelFormat::Rgb565());
    Tally tally[8];
    const int step = test::Cases(8) >= 8 ? 1 : 4, first = int(rng() % uint32_t(step));  // and every tile set
    for (int e = 0; e < int(lod.Entries().size()); ++e) {
        std::vector<uint8_t> d;
        const std::string file = lod.Entries()[size_t(e)].name;
        if (file.size() < 4 || _stricmp(file.c_str() + file.size() - 4, ".def") || !lod.Read(e, d)) continue;
        const std::unique_ptr<Def> def = ParseDef(d.data(), d.size(), file.c_str(), PixelFormat::Rgb565());
        if (!def) continue;
        const bool tiles = def->groups.size() && !def->groups[0].frames.empty() && def->groups[0].frames[0] && def->groups[0].frames[0]->comp == 2;
        if (!tiles && e % step != first) continue;
        const Palette16 pal = rng() % 2 ? def->pal16 : RandomPalette(rng);
        RefPalette rp(pal);
        for (const DefGroup& group : def->groups) {
          for (size_t n = 0; n < group.frames.size(); ++n) {
            if (n && !tiles) break;  // of the tile sets every frame, of the others each group's first
            if (!group.frames[n]) continue;
            const DefFrame& f = *group.frames[n];
            if (!ValidateDefFrame(f) || f.fullW > 900 || f.fullH > 700) continue;
            alignas(4) uint8_t rf[0x48];
            ref::CallThis<void*>(kFrameCtor, static_cast<void*>(rf), "frame", f.fullW, f.fullH, static_cast<const void*>(f.data.data()),
                                 uint32_t(f.data.size()), f.comp, f.frameW, f.frameH, f.left, f.top);
            for (int fn = 0; fn < 8; ++fn) {
                if (fn == 4 && (f.comp == 1 || f.comp == 3)) continue;
                if (fn >= 6 && f.comp != 3) continue;
                const Surface base(rng, std::max(8, f.fullW - int(rng() % 24)), std::max(8, f.fullH - int(rng() % 24)));
                Surface mine = base, theirs = base;
                const bool mirror = rng() % 2, flag = rng() % 2;
                const uint32_t color = rng() % 3 ? rng() & 0xffff : 0;
                DefBlit b;
                b.sx = b.sy = 0, b.sw = f.fullW, b.sh = f.fullH;
                b.dx = Between(rng, -20, 20), b.dy = Between(rng, -20, 20);
                b.dW = base.w, b.dH = base.h, b.pitch = base.Pitch();
                b.deep = true;
                b.dst = mine.Bytes();
                void* const t = rf;
                void* const to = theirs.px.data();
                void* const p = rp.raw;
                const ref::Addr at = kFrameDraw[fn];
                auto call = [&](auto... rest) {
                    ref::CallThis<void>(at, t, b.sx, b.sy, b.sw, b.sh, to, b.dx, b.dy, b.dW, b.dH, b.pitch, p, rest...);
                };
                switch (fn) {
                case 0: call(int(mirror), int(flag)); DefDrawToPcx16(f, b, pal, masks, mirror, flag); break;
                case 1: call(int(mirror), int(color), int(flag && f.comp == 1)); DefDrawSpecial(f, b, pal, masks, mirror, uint16_t(color), flag && f.comp == 1); break;
                case 2: call(int(mirror), int(flag)); DefDrawTransparent(f, b, pal, masks, mirror, flag); break;
                case 3: call(int(mirror), int(flag)); DefDraw02(f, b, pal, masks, mirror, flag); break;
                case 4: call(int(mirror), int(flag)); DefShadow2(f, b, masks, mirror, flag); break;
                case 5: call(int(mirror), int(color)); DefDraw3(f, b, pal, masks, mirror, uint16_t(color)); break;
                case 6: call(int(color), int(mirror)); DefDraw3Half(f, b, pal, masks, uint16_t(color), mirror); break;
                case 7: call(int(mirror)); DefShadow3(f, b, masks, mirror); break;
                }
                tally[fn].Add(base.px, theirs.px, mine.px, file + " comp " + std::to_string(f.comp) + " " + std::to_string(f.fullW) + "x" +
                              std::to_string(f.fullH) + " at " + std::to_string(b.dx) + "," + std::to_string(b.dy) + (mirror ? " mirrored" : "") +
                              (flag ? " flag" : "") + " colour " + std::to_string(color));
            }
            ref::CallThis<void>(kFrameDtor, static_cast<void*>(rf));
          }
        }
    }
    for (int fn = 0; fn < 8; ++fn) {
        tally[fn].Print(names[fn]);
        CHECK(tally[fn].drawn > 0);
        CHECK_EQ(tally[fn].different, 0);
    }
}

TEST(HdTrue32_Pictures) {
    if (!Installed()) SKIP("HD.True32 is not installed on this stand");
    LodArchive lod;
    if (!lod.Open(test::OriginalDir() + "/Data/H3bitmap.lod")) SKIP("no H3bitmap.lod");
    hd::OriginalWith only(True32());
    std::mt19937 rng(3203);
    const PixelFormat f565 = PixelFormat::Rgb565();
    Tally t8, t24;
    for (int e = 0; e < int(lod.Entries().size()); e += 5) {
        std::vector<uint8_t> d;
        const std::string file = lod.Entries()[size_t(e)].name;
        if (file.size() < 4 || _stricmp(file.c_str() + file.size() - 4, ".pcx") || !lod.Read(e, d)) continue;
        Pcx8 p8;
        Pcx24 p24;
        const bool is8 = ParsePcx8(d.data(), d.size(), file, f565, p8);
        if (!is8 && !ParsePcx24(d.data(), d.size(), file, p24)) continue;
        const int w = is8 ? p8.width : p24.width, h = is8 ? p8.height : p24.height;
        if (w < 1 || h < 1 || (is8 ? p8.pixels.size() < size_t(w) * h : p24.pixels.size() < size_t(w) * h * 3)) continue;
        const Surface base(rng, w + 3, h + 2);
        Surface mine = base, theirs = base;
        const int dx = Between(rng, -10, 10), dy = Between(rng, -10, 10);
        const PixelTarget to{mine.Bytes(), base.w, base.h, base.Pitch(), true};
        if (is8) {
            const bool key = rng() % 2;
            RefBitmap r(w, h, p8.scanline, p8.pixels.data());
            const void* wide = p8.pal16.deep.data();
            std::memcpy(r.raw + kWidePcx8, &wide, 4);
            ref::CallThis<void>(kPcx8Draw, r.p(), 0, 0, w, h, static_cast<void*>(theirs.px.data()), dx, dy, base.w, base.h, base.Pitch(), int(key));
            DrawPcx8(p8, 0, 0, w, h, to, dx, dy, key);
            t8.Add(base.px, theirs.px, mine.px, file);
        } else {
            RefBitmap r(w, h, w * 3, p24.pixels.data());
            const void* map = p24.pixels.data();
            std::memcpy(r.raw + 0x2c, &map, 4);  // Bitmap24Bit has no pitch: its map is here
            ref::CallThis<void>(kPcx24Draw, r.p(), 0, 0, w, h, static_cast<void*>(theirs.px.data()), dx, dy, base.w, base.h, base.Pitch());
            DrawPcx24(p24, 0, 0, w, h, to, dx, dy, f565);
            t24.Add(base.px, theirs.px, mine.px, file);
        }
    }
    t8.Print("Bitmap816::Draw");
    t24.Print("Bitmap24::Draw");
    CHECK(t8.drawn > 0 && t24.drawn > 0);
    CHECK_EQ(t8.different + t24.different, 0);
}

TEST(HdTrue32_Fonts) {
    if (!Installed()) SKIP("HD.True32 is not installed on this stand");
    LodArchive lod;
    if (!lod.Open(test::OriginalDir() + "/Data/H3bitmap.lod")) SKIP("no H3bitmap.lod");
    hd::OriginalWith only(True32());
    std::mt19937 rng(3204);
    int fonts = 0;
    for (int e = 0; e < int(lod.Entries().size()); ++e) {
        std::vector<uint8_t> d;
        const std::string file = lod.Entries()[size_t(e)].name;
        if (file.size() < 4 || _stricmp(file.c_str() + file.size() - 4, ".fnt") || !lod.Read(e, d)) continue;
        const std::unique_ptr<Font> ours = Font::Parse(file.c_str(), d.data(), d.size());
        if (!ours) continue;
        ++fonts;
        ours->palette = RandomPalette(rng);
        ours->palette.deep[0] = 0;  // black without alpha: the glyphs have other shades then
        std::vector<uint8_t> block(0x800 + 0x1260 + 0x40);
        uint8_t* const image = block.data() + 0x800;
        ref::CallThis<void*>(kFontCtor, static_cast<void*>(image), file.c_str(), static_cast<const void*>(d.data()),
                             int(d.size() - sizeof(FontSpec)), static_cast<const void*>(d.data() + sizeof(FontSpec)));
        uint32_t* wide;
        std::memcpy(&wide, image + kWideFont, 4);
        std::memcpy(wide, ours->palette.deep.data(), 0x400);
        Tally tally;
        for (int ch = 0; ch < 256; ++ch)
            for (int k = 0; k < 4; ++k) {
                const Surface base(rng, 96, 72);
                Surface mine = base, theirs = base;
                RefBitmap r(base.w, base.h, base.Pitch(), theirs.px.data());
                const int x = Between(rng, 8, 30), y = k == 3 ? base.h - 12 : Between(rng, 4, 20), colour = k == 2 ? 0 : int(rng() % 256);
                // At the lower edge only what stays in the buffer: the original has no clipping there.
                if (y + ours->Spec().height > base.h) continue;
                ref::CallThis<void>(kDrawChar, static_cast<void*>(image), ch, r.p(), x, y, colour);
                ours->DrawCharacter(ch, TextSurface{mine.Bytes(), base.Pitch(), true, mine.Bytes() + base.Pitch() * base.h}, x, y, colour);
                tally.Add(base.px, theirs.px, mine.px, "character " + std::to_string(ch));
            }
        ref::CallThis<void>(kFontDtor, static_cast<void*>(image));
        tally.Print(file.c_str());
        CHECK(tally.drawn > 0);
        CHECK_EQ(tally.different, 0);
    }
    CHECK(fonts > 0);
}

TEST(HdTrue32_Palettes) {
    if (!Installed()) SKIP("HD.True32 is not installed on this stand");
    hd::OriginalWith only(True32());
    std::mt19937 rng(3205);
    const PixelFormat f = PixelFormat::Rgb565();
    const char* const names[] = {"from 24 bits", "Cycle", "AdjustSaturation", "AdjustHSV", "Gray"};
    Tally tally[std::size(names)];
    for (int i = 0; i < test::Cases(4000); ++i) {
        Palette888 p;
        for (uint8_t& c : p) c = uint8_t(rng());
        alignas(4) uint8_t p888[0x31c];
        ref::CallThis<void*>(kPal888Ctor, static_cast<void*>(p888), static_cast<const void*>(p.data()));
        alignas(4) uint8_t image[0x21c] = {};
        ref::CallThis<void*>(kPalFromBits, static_cast<void*>(image), static_cast<const void*>(p888), 5, 11, 6, 5, 5, 0);
        uint32_t* wide;
        std::memcpy(&wide, image + kWidePalette, 4);
        Palette16 ours = PaletteFromBits(p, f);
        const Pixels before(ours.deep.begin(), ours.deep.end());
        const int op = i % int(std::size(names));
        if (op == 1) {
            const int first = int(rng() % 200), last = first + 1 + int(rng() % (255 - first)), step = Between(rng, -9, 9);
            ref::CallThis<void>(kCycle, static_cast<void*>(image), first, last, step);
            CyclePalette16(ours, first, last, step);
        } else if (op == 2) {
            const float amount = float(1 + rng() % 300) / 100.0f;
            ref::CallThis<void>(kSaturation, static_cast<void*>(image), amount);
            AdjustSaturation16(ours, f, amount);
        } else if (op == 3) {
            const HsvAdjust a = i % 2 ? HsvAdjust::FisherPrice()
                                      : HsvAdjust{float(rng() % 1000) / 1000.0f, float(rng() % 1000) / 1000.0f, float(rng() % 300) / 100.0f,
                                                  float(rng() % 300) / 100.0f};
            float v[4];
            static_assert(sizeof v == sizeof a);
            std::memcpy(v, &a, sizeof v);
            ref::CallThis<void>(kAdjustHsv, static_cast<void*>(image), v[0], v[1], v[2], v[3]);
            AdjustHsv16(ours, f, a);
        } else if (op == 4) {
            ref::CallThis<void>(kGray, static_cast<void*>(image));
            Gray16(ours, f);
        }
        tally[op].Add(before, Pixels(wide, wide + 256), Pixels(ours.deep.begin(), ours.deep.end()), names[op]);
        ref::CallThis<void>(kPalDtor, static_cast<void*>(image));
    }
    for (size_t i = 0; i < std::size(names); ++i) {
        tally[i].Print(names[i]);
        CHECK_EQ(tally[i].different, 0);
    }
}
