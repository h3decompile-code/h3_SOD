#pragma once
// HSV adjustment of images and palettes - the "Fisher-Price" cheat (nwcphisherprice). Reference: ENG SoD 3.2 HD
// (RUS in parentheses): RGBToHSV 0x523680 (0x5234c0), HSVToRGB 0x5237e0 (0x523620), TPalette24::AdjustHSV 0x523470
// (0x5232b0), Bitmap24Bit::AdjustHSV 0x44ee60 (0x44f590; RGB<->HSV inlined), TPalette16::AdjustHSV 0x523040 (0x522e80).
// Arithmetic is x87 with 53-bit precision: every operation is rounded to double, intermediate values that the original
// stores in float variables - to float. A channel 0..255 is converted to c * 0x808080 (u32), back - by integer division
// by 0x808080; rounding to integer uses the x + 1.5*2^52 trick (to nearest, ties to even).
#include <cstdint>

#include "h3/res/pcx.h"

namespace h3::res {

struct HsvAdjust {
    float hueTarget = -1.0f;  // target hue
    float hueMix = -1.0f;     // < 0 - hue is left untouched
    float satK = 1.5f;
    float valK = 1.2f;
    static HsvAdjust FisherPrice() { return {-1.0f, -1.0f, 1.5f, 1.2f}; }
};

// r, g, b - channels * 0x808080. h in [0, 1), s, v in [0, 1].
void RgbToHsv(uint32_t r, uint32_t g, uint32_t b, float& h, float& s, float& v);
// false - sector floor(h*6) (via _ftol) outside 0..5: outputs are unchanged (happens at h = 1 and outside [0, 1)).
bool HsvToRgb(float h, float s, float v, uint32_t& r, uint32_t& g, uint32_t& b);

// TPalette24::AdjustHSV GOG 0x522f80: colors 10..255; hue, then V (valK), then S (satK; with satK > 1, V > 0.75 and S <
// 0.25 - S = (1-V)*S*satK*4).
void AdjustHsv888(Palette888& pal, const HsvAdjust& a);
// Bitmap24Bit::AdjustHSV GOG 0x44f190: rectangle (x, y, w, h) of a 24-bit image (B, G, R), the same formula. The
// original does not check bounds; here a rectangle outside the image gives false and nothing changes.
bool AdjustHsvPcx24(Pcx24& pic, int x, int y, int w, int h, const HsvAdjust& a);
// TPalette16::AdjustHSV: colors 10..255 of a 16-bit palette; channel = (c & mask) * (0x7fffffff / mask), S and V
// without the special case, first S (satK), then V (valK); back - (channel / k) & mask. Masks are those of the pixel
// format (in the original - SetPixelFormat globals); a zero mask in the original is a division by 0 (here false).
bool AdjustHsv16(Palette16& pal, const PixelFormat& f, const HsvAdjust& a);
// TPalette16::AdjustSaturation GOG 0x522a10: colors 10..255, S only (S * amount up to 1, else 1 - (1 - S) / amount).
bool AdjustSaturation16(Palette16& pal, const PixelFormat& f, float amount);
// TPalette16::Gray GOG 0x522d50: colors 10..255 become the grey of their brightest channel.
bool Gray16(Palette16& pal, const PixelFormat& f);

}  // namespace h3::res
