#pragma once
// The output options of h3_game and the pure parts of the GPU output (our own code, not a port): the settings from
// the command line and h3_game.ini, the letterboxed viewport, the window-to-surface mouse mapping and the conversion
// of a surface row to 32-bit BGRA. Nothing here knows the surface's size or depth: the ported software drawing is a
// 16-bit 800x600 buffer today, the HD version grows it to 32-bit and any size (re/notes/gpu-output.md).
#include <cstdint>
#include <string>
#include <vector>

namespace app {

// Which output presents the software surface: the GDI blit (StretchDIBits, the first output of h3_game) or ours on
// Direct3D 11 (the buffer as a texture, scaled by a shader).
enum class OutputMode { kGdi, kD3D11 };
// The D3D11 output's scaling filter: nearest texels, bilinear, or "sharp" (nearest at the integer part of the scale,
// a one-pixel bilinear blend at the texel borders: crisp and even at any window size).
enum class OutputFilter { kNearest, kLinear, kSharp };
// The software surface's pixel format.
enum class SurfaceFormat { kRgb565, kRgb555, kXrgb8888 };

struct OutputSettings {
    OutputMode mode = OutputMode::kGdi;  // the default stays GDI until decided otherwise
    OutputFilter filter = OutputFilter::kSharp;
    bool fullscreen = false;  // borderless, the window's monitor (D3D11 only)
    bool vsync = true;        // D3D11 only
    bool keepAspect = true;   // letterbox (D3D11 only); off: stretch to the window
    bool fps = false;         // a frame counter over the image (both outputs; for comparing them)
};

// The textual options as given (empty: not given). The command line overrides the ini key by key.
struct OutputArgs {
    std::string mode, filter, fullscreen, vsync, aspect, fps;
};

// One value applied to `s`; false (and `error` set) when the value is not understood.
bool ApplyOutputOption(OutputSettings& s, const std::string& key, const std::string& value, std::string& error);
// The settings: the defaults, then the ini's keys (`ini` read from [Output]), then the command line's.
// Unknown values are skipped with a line in `warnings`.
OutputSettings ResolveOutputSettings(const OutputArgs& ini, const OutputArgs& cmd, std::vector<std::string>& warnings);
std::string Describe(const OutputSettings& s);

// The rectangle of the window's client area the surface is drawn into.
struct Viewport {
    int x = 0, y = 0, w = 0, h = 0;
};
// The surface fitted into the client area: centred with its aspect kept (bars on two sides), or stretched.
Viewport FitViewport(int clientW, int clientH, int srcW, int srcH, bool keepAspect);
// A client point to the surface's pixel (clamped to the surface: a point on a bar lands on the nearest edge pixel).
void MapToSurface(const Viewport& v, int srcW, int srcH, int cx, int cy, int& sx, int& sy);

// One row of `width` pixels in `format` to BGRA8 (alpha 255); 5/6-bit channels widened by bit replication.
void ConvertRow(const void* src, SurfaceFormat format, int width, uint32_t* dst);
int BytesPerPixel(SurfaceFormat format);

}  // namespace app
