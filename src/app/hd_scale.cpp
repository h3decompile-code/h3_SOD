#include "app/hd_scale.h"

#include "app/gpu_layout.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace app {

namespace {

constexpr int kRedShift = 16, kGreenShift = 8, kByte = 0xff;
constexpr double kFixedOne = 65536.0;       // Unsharp's weights
constexpr double kBrightnessOne = 394758.0;  // a full level's brightness (HdBrightness)
constexpr int kDoubled = 2;

// HLSL's int3, for the shared text.
struct int3 {
    int r = 0, g = 0, b = 0;
};
using uint = uint32_t;
int3 operator+(int3 a, int3 b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }
int3 operator-(int3 a, int3 b) { return {a.r - b.r, a.g - b.g, a.b - b.b}; }
int3 operator*(int3 a, int k) { return {a.r * k, a.g * k, a.b * k}; }
int3 operator>>(int3 a, int k) { return {a.r >> k, a.g >> k, a.b >> k}; }
int3 min(int3 a, int k) { return {std::min(a.r, k), std::min(a.g, k), std::min(a.b, k)}; }
int3 max(int3 a, int k) { return {std::max(a.r, k), std::max(a.g, k), std::max(a.b, k)}; }
int max(int a, int b) { return std::max(a, b); }
int clamp(int v, int low, int high) { return std::min(std::max(v, low), high); }
bool Same(int3 a, int3 b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
int Pack(int3 c) { return c.r << kRedShift | c.g << kGreenShift | c.b; }

struct Stages {
    const std::vector<uint32_t>& in;
    int inW, inH, outW, outH;
    int gain, shift, centre, side;

    int3 In(int x, int y) const {
        if (x < 0 || y < 0 || x >= inW || y >= inH) return {};
        const uint32_t v = in[size_t(y) * size_t(inW) + size_t(x)];
        return {int(v >> kRedShift & kByte), int(v >> kGreenShift & kByte), int(v & kByte)};
    }
    int Brightness(int3 c) const { return HdBrightness(uint32_t(Pack(c))); }

#define H3_SHARED(...) __VA_ARGS__
#include "app/hd_scale_stages.inc"
#undef H3_SHARED

    int3 Pixel(const HdStage& s, int x, int y) {
        if ((s.keepLastRow && y == outH - 1) || (s.keepLastColumn && x == outW - 1)) return In(x, y);
        switch (s.step) {
        case HdStep::kNearest: return Nearest(x, y);
        case HdStep::kBilinear: return Bilinear(x, y);
        case HdStep::kSharpen: return Sharpen(x, y);
        case HdStep::kSharpenTwice: return SharpenTwice(x, y);
        case HdStep::kUnsharp: return Unsharp(x, y);
        case HdStep::kScale2x: return Scale2x(x, y);
        case HdStep::kSmoothSai: return SmoothSai(x, y);
        case HdStep::kXbrz: return Xbrz(x, y);
        }
        return {};
    }
};

// Sharpen's weights: the pixel counts gain / 2^shift, each of the two neighbours 1 / 2^shift.
// The gain is 2^shift + 2: the weights together are 1.
constexpr HdStage Sharper(int shift) { return {HdStep::kSharpen, (1 << shift) + 2, shift}; }
constexpr int kTwiceShift = 2, kSharperShift = 3, kSlightlyShift = 4;
constexpr HdStage kSharper = Sharper(kSharperShift), kTwiceSharper = Sharper(kTwiceShift), kSlightlySharper = Sharper(kSlightlyShift);

// The same of the doubled picture, before the bilinear step.
constexpr HdStage KeepingLastRow(HdStage s) {
    s.keepLastRow = true;
    return s;
}
constexpr HdStage OfDoubled(HdStage s) {
    s.keepLastRow = s.keepLastColumn = true;
    return s;
}

// The part of the four neighbours taken off, in thousandths.
HdStage Unsharp(int thousandths) {
    constexpr double kNeighbours = 4;
    const double k = thousandths / 1000.0;
    return {HdStep::kUnsharp, 0, 0, int((k * kNeighbours + 1) * kFixedOne), int(k * kFixedOne)};
}

}  // namespace

const std::vector<HdStage>& HdStages(int filter) {
    static const HdStage bilinear{HdStep::kBilinear}, scale2x{HdStep::kScale2x}, sai{HdStep::kSmoothSai}, xbrz{HdStep::kXbrz};
    static const HdStage inlineSharper = KeepingLastRow(kSharper), inlineTwice = KeepingLastRow({HdStep::kSharpenTwice});
    static const std::vector<HdStage> stages[kHdFilters] = {
        {{HdStep::kNearest}},                                // Off
        {bilinear, inlineSharper},                           // Bilinear Sharper
        {bilinear, inlineTwice},                             // Bilinear 2xSharper
        {bilinear, Unsharp(200)},                            // Bilinear + Sharpen
        {scale2x, bilinear},                                 // Scale2x + Bilinear
        {scale2x, bilinear, kSharper},                       // Scale2x + Bilinear Sharper
        {sai, OfDoubled(kSlightlySharper), bilinear, kTwiceSharper},  // SmoothSaI x2 + Bilinear 2xSharper
        {sai, bilinear, Unsharp(250)},                       // SmoothSaI x2 + Bilinear + Sharpen
        {xbrz, bilinear},                                    // xBRZ x2 + Bilinear
        {xbrz, bilinear, kSharper},                          // xBRZ x2 + Bilinear Sharper
        {xbrz, bilinear, kSlightlySharper, kSharper},                 // xBRZ x2 + Bilinear 1.5xSharper
        {xbrz, bilinear, Unsharp(150)},                      // xBRZ x2 + Bilinear + Sharpen
    };
    return stages[std::min(std::max(filter, 0), kHdFilters - 1)];
}

Size HdStageSize(const HdStage& stage, Size in, Size shown) {
    if (stage.Doubles()) return {in.w * kDoubled, in.h * kDoubled};
    return stage.step == HdStep::kBilinear || stage.step == HdStep::kNearest ? shown : in;
}

std::vector<uint32_t> HdScale(int filter, const std::vector<uint32_t>& picture, int w, int h, int outW, int outH) {
    if (w == outW && h == outH) return picture;
    std::vector<uint32_t> in = picture;
    int inW = w, inH = h;
    for (const HdStage& s : HdStages(filter)) {
        const auto [toW, toH] = HdStageSize(s, {inW, inH}, {outW, outH});
        Stages stages{in, inW, inH, toW, toH, s.gain, s.shift, s.centre, s.side};
        std::vector<uint32_t> out(size_t(toW) * size_t(toH));
        for (int y = 0; y < toH; ++y)
            for (int x = 0; x < toW; ++x) out[size_t(y) * size_t(toW) + size_t(x)] = uint32_t(Pack(stages.Pixel(s, x, y)));
        in = std::move(out);
        inW = toW, inH = toH;
    }
    return in;
}

int HdBrightness(uint32_t colour) {
    // BT.2020's luma and the two colour differences, as one length.
    const double r = double(colour >> kRedShift & kByte), g = double(colour >> kGreenShift & kByte), b = double(colour & kByte);
    const double y = 0.2627 * r + 0.678 * g + 0.0593 * b;
    const double cb = (b - y) * 0.5315190815350271, cr = (r - y) * 0.6781500067815001;
    return int(std::sqrt(y * y + cb * cb + cr * cr) * kBrightnessOne);
}

}  // namespace app
