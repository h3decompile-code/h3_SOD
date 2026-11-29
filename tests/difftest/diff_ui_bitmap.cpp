// The 16-bit drawing primitives (h3/ui/bitmap16.h, GOG only): the image's Bitmap16Bit functions run on a stand-in
// object over one copy of a random surface, the port on another; the pixels must be equal. Both pixel formats the
// game supports (565 and 555) are covered; rectangles stay inside what the original handles without undefined writes
// (FillRect/FrameRect/Darken/Colorize do not clip a negative x or y).
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/ui/bitmap16.h"
#include "test.h"

using h3::ui::Bitmap16;

namespace {
namespace g {  // GOG addresses
constexpr uint32_t kRemap = 0x44e130, kDraw = 0x44e2b0, kGrab = 0x44e3f0, kFillRect = 0x44e4c0;
constexpr uint32_t kFrameRect = 0x44e540, kDarken = 0x44e5f0, kDarkenMask = 0x44e6a0;
constexpr uint32_t kColorize = 0x44e780, kColorizeHs = 0x44e940;
constexpr uint32_t kRedMask = 0x694d68, kGreenMask = 0x694d60, kBlueMask = 0x694d64;
}  // namespace g

// A stand-in Bitmap16Bit (or Bitmap816: the same header fields) over a buffer.
struct RefBitmap {
    alignas(4) uint8_t raw[0x56c] = {};
    RefBitmap(int w, int h, int pitch, void* map) {
        std::memcpy(raw + 0x24, &w, 4);
        std::memcpy(raw + 0x28, &h, 4);
        std::memcpy(raw + 0x2c, &pitch, 4);
        std::memcpy(raw + 0x30, &map, 4);
    }
    void* p() { return raw; }
};

void SetMasks(uint32_t r, uint32_t gm, uint32_t b) {
    *reinterpret_cast<uint32_t*>(g::kRedMask) = r;
    *reinterpret_cast<uint32_t*>(g::kGreenMask) = gm;
    *reinterpret_cast<uint32_t*>(g::kBlueMask) = b;
    Bitmap16::masks = {r, gm, b};
}

struct Surface {
    int w, h, pitch;  // pitch in bytes (may exceed 2*w)
    std::vector<uint16_t> px;
};

Surface RandomSurface(std::mt19937& rng, int maxW, int maxH) {
    Surface s;
    s.w = 1 + int(rng() % maxW);
    s.h = 1 + int(rng() % maxH);
    s.pitch = s.w * 2 + 2 * int(rng() % 3);
    s.px.resize(size_t(s.pitch / 2) * s.h);
    for (auto& p : s.px) p = rng() % 4 == 0 ? uint16_t(rng() % 3) : uint16_t(rng());
    return s;
}

int Between(std::mt19937& rng, int lo, int hi) { return lo + int(rng() % uint32_t(hi - lo + 1)); }

}  // namespace

TEST(Diff_UiBitmap16) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    std::mt19937 rng(1601);
    int bad = 0, cases = 0;
    const int n = test::Cases(40000);
    const uint32_t formats[2][3] = {{0xF800, 0x07E0, 0x001F}, {0x7C00, 0x03E0, 0x001F}};
    for (int i = 0; i < n && bad < 8; ++i) {
        const auto& f = formats[i % 2];
        SetMasks(f[0], f[1], f[2]);
        Surface base = RandomSurface(rng, 48, 40);
        Surface mine = base, theirs = base;
        RefBitmap rb(theirs.w, theirs.h, theirs.pitch, theirs.px.data());
        Bitmap16 mb;
        mb.Reference(mine.w, mine.h, mine.pitch, mine.px.data());
        const int op = int(rng() % 9);
        const int x = Between(rng, 0, base.w + 2), y = Between(rng, 0, base.h + 2);
        int w = Between(rng, -2, base.w + 4), h = Between(rng, -2, base.h + 4);
        std::string what = "op " + std::to_string(op);
        switch (op) {
        case 0: {  // Draw into another surface
            Surface src = RandomSurface(rng, 40, 40);
            const int sx = Between(rng, 0, src.w - 1), sy = Between(rng, 0, src.h - 1);
            const int sw = Between(rng, 0, src.w - sx), sh = Between(rng, 0, src.h - sy);
            const int dx = Between(rng, -src.w, base.w + 2), dy = Between(rng, -src.h, base.h + 2);
            // Reads past the source's own rectangle when the destination is larger stay inside the buffer: the clip
            // only shrinks the copy, it never grows it beyond (sw, sh).
            const bool key = rng() % 2;
            RefBitmap rs(src.w, src.h, src.pitch, src.px.data());
            ref::CallThis<void>(g::kDraw, rs.p(), sx, sy, sw, sh, static_cast<void*>(theirs.px.data()), dx, dy, theirs.w,
                                theirs.h, theirs.pitch, int(key));
            Bitmap16 ms;
            ms.Reference(src.w, src.h, src.pitch, src.px.data());
            ms.Draw(sx, sy, sw, sh, mine.px.data(), dx, dy, mine.w, mine.h, mine.pitch, key);
            break;
        }
        case 1: {  // Grab from another surface
            Surface src = RandomSurface(rng, 60, 60);
            const int sx = Between(rng, -base.w, src.w), sy = Between(rng, -base.h, src.h);
            ref::CallThis<void>(g::kGrab, rb.p(), static_cast<const void*>(src.px.data()), sx, sy, src.w, src.h, src.pitch);
            mb.Grab(src.px.data(), sx, sy, src.w, src.h, src.pitch);
            break;
        }
        case 2: {
            const int c = int(rng() & 0xffff);
            ref::CallThis<void>(g::kFillRect, rb.p(), x, y, w, h, c);
            mb.FillRect(x, y, w, h, uint16_t(c));
            break;
        }
        case 3: {
            const int c = int(rng() & 0xffff);
            const int fx = Between(rng, 0, base.w - 1), fy = Between(rng, 0, base.h - 1);
            const int fw = Between(rng, 1, base.w + 3), fh = Between(rng, -1, base.h + 3);
            ref::CallThis<void>(g::kFrameRect, rb.p(), fx, fy, fw, fh, c);
            mb.FrameRect(fx, fy, fw, fh, uint16_t(c));
            break;
        }
        case 4:
            ref::CallThis<void>(g::kDarken, rb.p(), x, y, w, h);
            mb.Darken(x, y, w, h);
            break;
        case 5: {  // masked Darken: the mask covers every byte the original reads
            h3::res::Pcx8 mask;
            mask.width = mask.scanline = base.w + 8;
            mask.height = base.h + 8;
            mask.pixels.resize(size_t(mask.width) * mask.height);
            for (auto& m : mask.pixels) m = rng() % 2 ? 0 : uint8_t(rng());
            const int sx = Between(rng, 0, 6), sy = Between(rng, 0, 6);
            RefBitmap rm(mask.width, mask.height, mask.scanline, mask.pixels.data());
            ref::CallThis<void>(g::kDarkenMask, rb.p(), x, y, w, h, rm.p(), sx, sy);
            mb.Darken(x, y, w, h, mask, sx, sy);
            break;
        }
        case 6: {
            // Black and white too: Colorize's top == 0 and saturation == 0 arms (GOG 0x44e882, 0x44e895).
            const int c = rng() % 8 == 0 ? (rng() % 2 ? 0 : 0xffff) : int(rng() & 0xffff);
            ref::CallThis<void>(g::kColorize, rb.p(), x, y, w, h, c);
            mb.Colorize(x, y, w, h, uint16_t(c));
            what += " colour " + std::to_string(c);
            break;
        }
        case 7: {
            const float hue = rng() % 10 == 0 ? float(rng() % 1000) / 500.0f - 0.5f : float(rng() % 100000) / 100000.0f;
            const float sat = rng() % 10 == 0 ? float(rng() % 300) / 100.0f : float(rng() % 100000) / 100000.0f;
            ref::CallThis<void>(g::kColorizeHs, rb.p(), x, y, w, h, hue, sat);
            mb.Colorize(x, y, w, h, hue, sat);
            what += " hue " + std::to_string(hue) + " sat " + std::to_string(sat);
            break;
        }
        case 8: {
            const int old = rng() % 2 ? 6 : 5;
            ref::CallThis<void>(g::kRemap, rb.p(), old);
            mb.Remap(old);
            break;
        }
        }
        ++cases;
        if (mine.px != theirs.px && bad++ < 8) {
            size_t k = 0;
            while (mine.px[k] == theirs.px[k]) ++k;
            test::Fail(__FILE__, __LINE__,
                       what + " case " + std::to_string(i) + ": pixel " + std::to_string(k) + " " +
                           std::to_string(theirs.px[k]) + " vs " + std::to_string(mine.px[k]));
        }
    }
    SetMasks(0xF800, 0x07E0, 0x001F);
    std::printf("  %d primitive calls\n", cases);
}
