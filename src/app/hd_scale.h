#pragma once
// HD Mod's twelve scaling filters (Graphics.ComplexFilter, HD_MCR.dll of 5.0: Graphics.Mode 5): what steps each is made
// of, and the steps on the processor. The game draws them with shaders made of the same text (hd_scale_stages.inc,
// gpu_output.cpp); this one is the measure for them and is itself compared with HD's code (hd_diff_scale.cpp).
#include <cstdint>
#include <vector>

namespace app {

constexpr int kHdFilters = 12;        // in HD's order; 0 is "Off", the nearest texel
constexpr int kHdShippedFilter = 2;   // "Bilinear 2xSharper": what HD's own #default#.ini has

enum class HdStep { kNearest, kBilinear, kSharpen, kSharpenTwice, kUnsharp, kScale2x, kSmoothSai, kXbrz };

struct HdStage {
    HdStep step;
    int gain = 0, shift = 0;    // kSharpen
    int centre = 0, side = 0;   // kUnsharp, 16.16
    // HD leaves the last row as it is where it sharpens while it enlarges, the last row and column of a doubled picture.
    bool keepLastRow = false, keepLastColumn = false;
    bool Doubles() const { return step == HdStep::kScale2x || step == HdStep::kSmoothSai || step == HdStep::kXbrz; }
};
// The steps of a filter; an enlarger makes twice the input's size, the others after it the output's.
const std::vector<HdStage>& HdStages(int filter);

struct Size;
// The size of the picture a step makes of one of `in` on the way to `shown`.
Size HdStageSize(const HdStage& stage, Size in, Size shown);

// A picture of w x h pixels 0x00RRGGBB scaled to outW x outH. The same size: the picture itself, as in HD.
std::vector<uint32_t> HdScale(int filter, const std::vector<uint32_t>& picture, int w, int h, int outW, int outH);

// HD's brightness of a colour (0x00RRGGBB) that the enlargers compare.
int HdBrightness(uint32_t colour);

}  // namespace app
