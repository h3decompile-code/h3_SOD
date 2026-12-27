#include "app/system_cursor.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <climits>
#include <cmath>

#include "h3/res/pixel.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/sprite.h"

namespace app {

namespace {
constexpr int kSurfaceSide = 64;   // the pointer's surface
constexpr int kLargestSide = 128;  // HD's cursor bitmap
constexpr uint32_t kOpaque = 0xff000000u;
constexpr uint16_t kKey = 0x07ff;
constexpr uint32_t kDeepKey = 0xffff;

// A 565 pixel as HD widens it: the channels' low bits stay 0.
constexpr uint32_t kRed565 = 0xf800, kGreen565 = 0x07e0, kBlue565 = 0x001f;
constexpr int kRedUp = 8, kGreenUp = 5, kBlueUp = 3;
uint32_t Widen565(uint16_t c) { return (c & kRed565) << kRedUp | (c & kGreen565) << kGreenUp | (c & kBlue565) << kBlueUp; }
uint32_t Shown(uint16_t c) { return c == kKey ? 0 : kOpaque | Widen565(c); }
uint32_t Shown(uint32_t c) { return (c & ~kOpaque) == kDeepKey ? 0 : kOpaque | c; }
uint16_t KeyOf(uint16_t) { return kKey; }
uint32_t KeyOf(uint32_t) { return kDeepKey; }
}  // namespace

std::array<int32_t, 2> PointerHotSpot(const std::vector<std::array<int32_t, 2>>& table, int set, int frame) {
    constexpr size_t kSetPoints = 144, kLastSet = 4;
    const int64_t at = int64_t(set) * int64_t(kSetPoints) + frame;
    if (at < 0 || table.size() <= kLastSet * kSetPoints) return {0, 0};
    return table[at < int64_t(table.size()) ? size_t(at) : kLastSet * kSetPoints];
}

CursorPicture CursorFromFrame(const h3::res::Def& def, const h3::res::BlendMasks& masks, int frame, int hotX, int hotY) {
    CursorPicture p;
    if (!h3::ui::SpriteFrame(def, 0, frame)) return p;
    p.w = std::min(int(def.width), kSurfaceSide), p.h = std::min(int(def.height), kSurfaceSide);
    if (p.w <= 0 || p.h <= 0) return CursorPicture{};
    p.hotX = hotX, p.hotY = hotY;
    p.pixels.assign(size_t(p.w) * size_t(p.h), 0);
    h3::ui::Bitmap16 surface(kSurfaceSide, kSurfaceSide);
    surface.WithPixels([&](auto type) {
        using P = decltype(type);
        for (int y = 0; y < p.h; ++y) std::fill_n(surface.Row<P>(0, y), p.w, KeyOf(P{}));
    });
    h3::ui::SpriteDraw(def, masks, 0, frame, 0, 0, int(def.width), int(def.height), surface, 0, 0, false, true);
    surface.WithPixels([&](auto type) {
        using P = decltype(type);
        for (int y = 0; y < p.h; ++y)
            for (int x = 0; x < p.w; ++x) p.pixels[size_t(y * p.w + x)] = Shown(surface.Row<P>(0, y)[x]);
    });
    return p;
}

namespace {
struct Sample {
    int first = 0, second = 0;
    double part = 0;  // of the second one
};
// The source pixels under the middle of the target's pixel `at`.
Sample SampleAt(int at, int from, int to, OutputFilter filter) {
    constexpr double kMiddle = 0.5;
    const double scale = double(to) / from, u = (at + kMiddle) / scale - kMiddle;
    const auto inside = [&](int i) { return std::min(std::max(i, 0), from - 1); };
    if (filter == OutputFilter::kNearest) {
        const int i = inside(int(std::floor(u + kMiddle)));
        return {i, i, 0};
    }
    const int i = int(std::floor(u));
    double part = u - i;
    if (filter != OutputFilter::kLinear)  // blended over one target pixel only
        part = std::min(std::max((part - kMiddle) * std::max(scale, 1.0) + kMiddle, 0.0), 1.0);
    return {inside(i), inside(i + 1), part};
}
}  // namespace

CursorPicture ScaleCursor(const CursorPicture& p, Size surface, Size shown, OutputFilter filter) {
    if (p.pixels.empty() || surface == shown || surface.w <= 0 || surface.h <= 0 || shown.w <= 0 || shown.h <= 0) return p;
    int w = p.w * shown.w / surface.w, h = p.h * shown.h / surface.h;
    if (w > h && w > kLargestSide) h = h * kLargestSide / w, w = kLargestSide;
    else if (h >= w && h > kLargestSide) w = w * kLargestSide / h, h = kLargestSide;
    constexpr int kColours = 3, kAlphaPlace = 24;
    CursorPicture out;
    if (w <= 0 || h <= 0) return out;
    out.w = w, out.h = h;
    out.hotX = w * p.hotX / p.w, out.hotY = h * p.hotY / p.h;
    out.pixels.resize(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y) {
        const Sample sy = SampleAt(y, p.h, h, filter);
        for (int x = 0; x < w; ++x) {
            const Sample sx = SampleAt(x, p.w, w, filter);
            double alpha = 0, sum[kColours] = {};  // the colours weighed by their alpha: a pixel that is not there has none
            const auto add = [&](int px, int py, double part) {
                const uint32_t c = p.pixels[size_t(py * p.w + px)];
                const double a = part * (c >> kAlphaPlace);
                alpha += a;
                for (int i = 0; i < kColours; ++i) sum[i] += a * (c >> (i * CHAR_BIT) & 0xff);
            };
            add(sx.first, sy.first, (1 - sx.part) * (1 - sy.part));
            add(sx.second, sy.first, sx.part * (1 - sy.part));
            add(sx.first, sy.second, (1 - sx.part) * sy.part);
            add(sx.second, sy.second, sx.part * sy.part);
            uint32_t c = uint32_t(std::lround(alpha)) << kAlphaPlace;
            if (c)
                for (int i = 0; i < kColours; ++i) c |= uint32_t(std::lround(sum[i] / alpha)) << (i * CHAR_BIT);
            out.pixels[size_t(y * w + x)] = c;
        }
    }
    return out;
}

#ifdef _WIN32
void* MakeCursor(const CursorPicture& p) {
    if (p.pixels.empty()) return nullptr;
    BITMAPV5HEADER h{};
    h.bV5Size = sizeof h;
    h.bV5Width = p.w;
    h.bV5Height = -p.h;
    h.bV5Planes = 1;
    h.bV5BitCount = sizeof(uint32_t) * CHAR_BIT;
    h.bV5Compression = BI_BITFIELDS;
    h.bV5RedMask = 0xff0000, h.bV5GreenMask = 0xff00, h.bV5BlueMask = 0xff, h.bV5AlphaMask = kOpaque;
    void* bits = nullptr;
    HDC dc = GetDC(nullptr);
    HBITMAP colour = CreateDIBSection(dc, reinterpret_cast<BITMAPINFO*>(&h), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, dc);
    HBITMAP mask = CreateBitmap(p.w, p.h, 1, 1, nullptr);
    HCURSOR cursor = nullptr;
    if (colour && mask) {
        std::copy(p.pixels.begin(), p.pixels.end(), static_cast<uint32_t*>(bits));
        ICONINFO info{FALSE, DWORD(p.hotX), DWORD(p.hotY), mask, colour};
        cursor = CreateIconIndirect(&info);
    }
    if (colour) DeleteObject(colour);
    if (mask) DeleteObject(mask);
    return cursor;
}
void DestroyCursor(void* cursor) {
    if (cursor) DestroyIcon(static_cast<HICON>(cursor));
}
#else
void* MakeCursor(const CursorPicture&) { return nullptr; }
void DestroyCursor(void*) {}
#endif

}  // namespace app
