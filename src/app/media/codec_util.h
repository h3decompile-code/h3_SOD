#pragma once
// Small helpers shared by our own decoders (app/media): little-endian reads (Smacker, Bink and WAVE files are
// little-endian; the reads assemble the bytes, whatever the host's order), byte and PCM conversions, the 16-bit pixel
// packing of the game's screen. The decoders are plain portable C++ (no platform header).
#include <cstdint>
#include <cstring>

namespace app::media {

constexpr int kByteBits = 8;
constexpr uint32_t kByteMask = 0xff;
constexpr int kRgbBytes = 3;            // a palette entry or a 24-bit pixel: red, green, blue
constexpr int kPaletteEntries = 256;
constexpr int kPaletteBytes = kPaletteEntries * kRgbBytes;
constexpr int kRgb16Bytes = 2;          // a 16-bit pixel
constexpr int kRgb32Bytes = 4;          // a 32-bit pixel: blue, green, red, 0xff
constexpr int kRedByte = 0, kGreenByte = 1, kBlueByte = 2;  // a palette entry's order
constexpr int32_t kMaxLevel = 255;      // an 8-bit component's top
inline uint8_t Clamp8(int32_t v) { return uint8_t(v < 0 ? 0 : v > kMaxLevel ? kMaxLevel : v); }

inline uint16_t ReadLe16(const uint8_t* p) { return uint16_t(p[0] | p[1] << kByteBits); }
inline uint32_t ReadLe32(const uint8_t* p) {
    constexpr int kHalf = 2 * kByteBits;
    return uint32_t(ReadLe16(p)) | uint32_t(ReadLe16(p + sizeof(uint16_t))) << kHalf;
}
inline uint8_t LowByte(uint32_t v) { return uint8_t(v & kByteMask); }
inline uint8_t SecondByte(uint32_t v) { return uint8_t((v >> kByteBits) & kByteMask); }

// Unsigned 8-bit PCM (silence 128) widened to signed 16-bit.
constexpr int32_t kPcm8Silence = 128;
inline int16_t Pcm8To16(uint32_t v) { return int16_t((int32_t(v & kByteMask) - kPcm8Silence) << kByteBits); }

// An 8-bit-per-component colour packed as the screen's 16-bit pixel: RGB565 (green6) or RGB555.
inline uint16_t PackRgb16(uint32_t r, uint32_t g, uint32_t b, bool green6) {
    constexpr int kDrop5 = kByteBits - 5, kDrop6 = kByteBits - 6;  // the low bits a 5- / 6-bit field loses
    constexpr int kRed565 = 11, kRed555 = 10, kGreen = 5;          // the fields' positions
    return green6 ? uint16_t((r >> kDrop5) << kRed565 | (g >> kDrop6) << kGreen | (b >> kDrop5))
                  : uint16_t((r >> kDrop5) << kRed555 | (g >> kDrop5) << kGreen | (b >> kDrop5));
}

inline uint32_t PackRgb32(uint32_t r, uint32_t g, uint32_t b) {
    constexpr int kRed = 2 * kByteBits, kAlpha = 3 * kByteBits;
    return kByteMask << kAlpha | r << kRed | g << kByteBits | b;
}

}  // namespace app::media
