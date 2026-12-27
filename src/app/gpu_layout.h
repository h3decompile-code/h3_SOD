#pragma once
// The output options of h3_game and the pure parts of the GPU output (our own code, not a port): the settings from
// the command line and h3_game.ini, the letterboxed viewport, the window-to-surface mouse mapping and the conversion
// of a surface row to 32-bit BGRA. Nothing here knows the surface's size or depth: the ported software drawing is a
// 16-bit 800x600 buffer today, the HD version grows it to 32-bit and any size (re/notes/gpu-output.md).
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace app {

// Which output presents the software surface: the GDI blit (StretchDIBits, the first output of h3_game) or ours on
// Direct3D 11 (the buffer as a texture, scaled by a shader).
enum class OutputMode { kGdi, kD3D11 };
// The D3D11 output's scaling filter: nearest texels, bilinear, or "sharp" (nearest at the integer part of the scale,
// a one-pixel bilinear blend at the texel borders: crisp and even at any window size). After them HD Mod's own filters
// (hd_scale.h), its number 1 to 11 less one; HD's number 0, "Off", is kNearest.
enum class OutputFilter { kNearest, kLinear, kSharp, kHdFirst };
constexpr int kOwnFilters = int(OutputFilter::kHdFirst);
constexpr int kOutputFilters = kOwnFilters + 11;
constexpr OutputFilter HdOutputFilter(int number) { return OutputFilter(kOwnFilters + number - 1); }
constexpr bool IsHdFilter(OutputFilter f) { return int(f) >= kOwnFilters; }
constexpr int HdFilterNumber(OutputFilter f) { return int(f) - kOwnFilters + 1; }
// The filters the player chooses from, in the list's order; the others stay for the command line and the tests.
constexpr OutputFilter kListedFilters[] = {OutputFilter::kNearest, OutputFilter::kSharp, OutputFilter::kLinear,
                                           HdOutputFilter(2) /* HD's shipped one */, HdOutputFilter(8) /* xBRZ */};
constexpr int kListedFilterCount = int(sizeof kListedFilters / sizeof kListedFilters[0]);
// The place in the list of a filter, or of the listed one most like it: HD's bilinear ones are the shipped one,
// those that redraw the picture first (Scale2x, SaI, xBRZ) are xBRZ.
constexpr int ListedFilterIndex(OutputFilter f) {
    constexpr int kFirstRedrawing = 4, kHdBilinear = 3, kHdRedrawn = 4;
    for (int i = 0; i < kListedFilterCount; ++i)
        if (kListedFilters[i] == f) return i;
    return HdFilterNumber(f) < kFirstRedrawing ? kHdBilinear : kHdRedrawn;
}
constexpr OutputFilter ListedFilter(OutputFilter f) { return kListedFilters[ListedFilterIndex(f)]; }
// The next filter (`step` 1 or -1) in the list, round its ends: HD's Ctrl with + or - of the numeric pad.
constexpr OutputFilter NextFilter(OutputFilter f, int step) {
    return kListedFilters[(ListedFilterIndex(f) + step + kListedFilterCount) % kListedFilterCount];
}
// The software surface's pixel format.
enum class SurfaceFormat { kRgb565, kRgb555, kXrgb8888 };

// How the game stands on the desktop. Both are windows: the monitor's own mode is never changed.
//   kWindow  a window whose inside has the chosen size
//   kFull    borderless over the whole monitor
enum class DisplayMode { kWindow, kFull };

struct Size {
    int w = 0, h = 0;
    bool operator==(const Size& o) const { return w == o.w && h == o.h; }
    bool operator!=(const Size& o) const { return !(*this == o); }
};
constexpr Size kSmallestWindow{400, 300};  // half of the original's screen each way
std::string SizeText(Size s);                  // "1024x768"
bool ParseSize(const std::string& text, Size& out);  // a size the game can take (h3::ui::ScreenLayout::Valid)

// The scale in thousandths: 1500 is 1.5.
constexpr int kScaleOne = 1000, kScaleStep = 50;
std::string ScaleText(int scale);                   // "1.5"
bool ParseScale(const std::string& text, int& out);  // 1 to 10, a point or a comma

// What the game draws for a picture of `shown` pixels at a scale: both sides divided and rounded (2560x1600 at 1.5 is
// 1707x1067). The scale gives way where the game could not take the size (under 800x600, over 4000).
Size GameSize(Size shown, int scale);
// The least and the largest scale offered for a picture of `shown` pixels, in whole steps.
struct ScaleRange {
    int least = kScaleOne, most = kScaleOne;
};
ScaleRange ScalesFor(Size shown);
// The scale at which `shown` pixels hold a game of `game` pixels: the roundest one that gives exactly it, else (another
// shape) the largest that shows no less of either side. 1 at least.
int ScaleHolding(Size shown, Size game);

// The desktop the settings are for: the monitor, the room of a window's inside on it, and its DPI (96: 100%).
struct Desktop {
    static constexpr int kUnknownSide = 4000, kUsualDpi = 96;  // no monitor asked yet: room for any size
    Size monitor{kUnknownSide, kUnknownSide}, room{kUnknownSide, kUnknownSide};
    int dpi = kUsualDpi;
};

struct OutputSettings {
    OutputMode mode = OutputMode::kGdi;  // the default stays GDI until decided otherwise
    OutputFilter filter = OutputFilter::kSharp;
    DisplayMode display = DisplayMode::kWindow;
    // The picture's size on the screen is the window's inside or the whole monitor; the game draws it `scale` times
    // smaller (GameSize), so a larger scale makes everything larger. The window and the full screen each have their own.
    Size window{800, 600};
    int windowScale = kScaleOne, fullScale = kScaleOne;
    bool deep = false;          // 32 bits a pixel (docs/true32.md)
    bool vsync = true;          // D3D11 only
    // HD Mod's Graphics.SystemCursors: Windows shows the game's pointer (app/system_cursor.h), it is not drawn into the
    // picture. HD's file has it on (RecommendedOutput); off here: a hidden run's picture holds the pointer.
    bool systemCursor = false;
    // HD Mod's UI.DarkTransitions: the screen darkens between the main screens. A screen of 808x608 and more never does.
    bool darkTransitions = true;
    bool fps = false;           // a frame counter over the image (both outputs)
    bool Fullscreen() const { return display == DisplayMode::kFull; }
    int& Scale() { return Fullscreen() ? fullScale : windowScale; }
    int Scale() const { return Fullscreen() ? fullScale : windowScale; }
    Size Shown(Size monitor) const { return Fullscreen() ? monitor : window; }  // the picture's size on the screen
    Size Game(Size monitor) const { return GameSize(Shown(monitor), Scale()); }  // the surface's
};
bool operator==(const OutputSettings& a, const OutputSettings& b);
inline bool operator!=(const OutputSettings& a, const OutputSettings& b) { return !(a == b); }

// The textual options as given (empty: not given). The command line overrides the ini key by key.
// `resolution` is the surface's size: --resolution, and the ini's key of the versions until 2026-12-25, whose picture
// goes on as it was (TakeGameSize). Theirs are `lastFullscreen` and the display modes "scaled" and "native" (scale 1)
// too; a file with a window size has been carried over, and they are not read from it. `scale` is the command line's.
struct OutputArgs {
    std::string mode, filter, fullscreen, display, lastFullscreen, resolution, windowSize, windowScale, fullScale, scale,
        colorDepth, vsync, fps, systemCursor, darkTransitions;
};

// One value applied to `s`; false (and `error` set) when the value is not understood.
bool ApplyOutputOption(OutputSettings& s, const std::string& key, const std::string& value, std::string& error,
                       const Desktop& desktop = Desktop{});
// The settings that show a surface of `game` pixels as the versions with a resolution did: in the window enlarged by the
// desktop's scale where that fits, on the full screen as large as it goes.
void TakeGameSize(OutputSettings& s, Size game, const Desktop& desktop);
// The settings: `base` (the defaults), then the ini's keys (`ini` read from [Output]), then the command line's.
// Unknown values are skipped with a line in `warnings`.
OutputSettings ResolveOutputSettings(const OutputArgs& ini, const OutputArgs& cmd, std::vector<std::string>& warnings,
                                     const OutputSettings& base = OutputSettings{}, const Desktop& desktop = Desktop{});
std::string Describe(const OutputSettings& s);
// The settings as the ini's keys and values, in the file's order; then the keys no longer in use, without a value.
std::vector<std::pair<std::string, std::string>> OutputIniValues(const OutputSettings& s);
// What the player changed from `before` to `after` put into `stored`: a value that came from the command line and was
// not touched stays out of the file.
void StoreChanges(const OutputSettings& before, const OutputSettings& after, OutputSettings& stored);
// The values of [`section`] set in an ini text: its other lines, comments and sections stay byte for byte; a missing
// key goes to the section's end, a missing section to the file's. An empty value takes the key's line out.
std::string SetIniValues(const std::string& text, const std::string& section,
                         const std::vector<std::pair<std::string, std::string>>& values);

// A stored window on a monitor: itself when it fits, else the largest usual size that fits (800x600 at least).
Size FitWindowSize(Size stored, Size monitor);
// The window sizes the player may choose: the usual ones that fit the room and `current`; ascending, each once.
std::vector<Size> WindowSizes(Size room, Size current);
// The scale recommended for the full screen: the desktop's (what HD Mod and every program unaware of it get: 2560x1600
// at 150% is a game of 1707x1067, so windows and letters keep the size the desktop gives them); at 100% 1, or 2 on a
// monitor taller than 1600 pixels.
int RecommendedScale(Size monitor, int dpi);
// The settings a first start uses (and the graphics window's "Defaults"): the full screen at the recommended scale,
// 32-bit colour, Direct3D 11 where `gpu` (the start falls back to GDI by itself), HD Mod's shipped filter; for
// Alt+Enter the largest usual window at the same scale.
OutputSettings RecommendedOutput(const Desktop& desktop, bool gpu);

// The client area of a window of the chosen size: itself, or as large as fits into `room` with its proportions.
Size WindowClient(Size chosen, Size room);

// The rectangle of the window's client area the surface is drawn into.
struct Viewport {
    int x = 0, y = 0, w = 0, h = 0;
};
// The surface fitted into the client area: centred with its proportions kept (bars on two sides).
Viewport FitViewport(int clientW, int clientH, int srcW, int srcH);
// A client point to the surface's pixel (clamped to the surface: a point on a bar lands on the nearest edge
// pixel; the last pixel of the drawn picture is always the surface's last one, so its edges can be reached at any scale).
void MapToSurface(const Viewport& v, int srcW, int srcH, int cx, int cy, int& sx, int& sy);
// The picture on its viewport in whole pixels, each where MapToSurface finds it. The strides are in bytes.
void ScaleNearest(const void* src, int srcW, int srcH, int srcStride, int pixelBytes, void* dst, int w, int h, int stride);

// One row of `width` pixels in `format` to BGRA8 (alpha 255); 5/6-bit channels widened by bit replication.
void ConvertRow(const void* src, SurfaceFormat format, int width, uint32_t* dst);
int BytesPerPixel(SurfaceFormat format);

}  // namespace app
