#pragma once
// The two pixel formats a surface can have, and the operations the drawing loops are written with (docs/true32.md).
//   uint16_t - the original's 16-bit pixel; its masks are the class statics (BlendMasks, ChannelMasks);
//   uint32_t - 0xAARRGGBB (HD.True32's: bytes B, G, R, A), the same formulas with 8-bit channels. Alpha is not read.
#include <cstdint>
#include <cstring>

namespace h3::res {

constexpr uint32_t kOpaque = 0xff000000u;
constexpr uint32_t kDeepRed = 0xff0000u, kDeepGreen = 0x00ff00u, kDeepBlue = 0x0000ffu;
constexpr uint32_t kDeepHalf = 0x7f7f7fu, kDeepQuarter = 0x3f3f3fu;  // the blend masks of 8-bit channels

constexpr int kDeepRedShift = 16, kDeepGreenShift = 8;

// The 565 fields, and how far each stands below the top bits of its 32-bit channel.
constexpr uint32_t kRed565 = 0xf800u, kGreen565 = 0x7e0u, kBlue565 = 0x1fu;
constexpr int kRed565Rise = 8, kGreen565Rise = 5, kBlue565Rise = 3;

constexpr int kQuarterShift = 2;  // a pixel's quarter: two bits down

// A pixel type of the 32-bit surface.
template <class P>
constexpr bool kDeepPixel = sizeof(P) == sizeof(uint32_t);

constexpr uint32_t DeepRgb(uint32_t r, uint32_t g, uint32_t b) { return kOpaque | r << kDeepRedShift | g << kDeepGreenShift | b; }

// A 565 colour as a 32-bit pixel: HD.True32's conversion (the channels' low bits are 0, not repeated high bits).
constexpr uint32_t Widen565(uint32_t c) {
    return kOpaque | (c & kRed565) << kRed565Rise | (c & kGreen565) << kGreen565Rise | (c & kBlue565) << kBlue565Rise;
}
// The 565 colour of a 32-bit pixel: the low bits dropped, as the game's own palette conversion.
constexpr uint16_t Narrow565(uint32_t c) {
    return uint16_t((c >> kRed565Rise & kRed565) | (c >> kGreen565Rise & kGreen565) | (c >> kBlue565Rise & kBlue565));
}

// A 565 colour argument in the surface's format.
template <class P>
constexpr P FromColor565(uint16_t c) {
    if constexpr (kDeepPixel<P>) return Widen565(c);
    else return c;
}

// Rows may start at an odd address (the original allows an odd pitch).
template <class P>
P LoadPixel(const uint8_t* p) {
    P v;
    std::memcpy(&v, p, sizeof v);
    return v;
}
template <class P>
void StorePixel(uint8_t* p, P v) { std::memcpy(p, &v, sizeof v); }

// CSpriteFrame's shadow and transparency formulas; half / quarter are the format's blend masks.
template <class P>
P HalfPixel(P d, P half) { return P((d >> 1) & half); }
template <class P>
P LightPixel(P d, P half, P quarter) { return P(((d >> kQuarterShift) & quarter) + ((d >> 1) & half)); }
template <class P>
P BlendPixels(P a, P d, P half) { return P(((a >> 1) & half) + ((d >> 1) & half)); }

}  // namespace h3::res
