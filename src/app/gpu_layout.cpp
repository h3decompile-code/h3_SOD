#include "app/gpu_layout.h"

#include "app/hd_scale.h"
#include "h3/content/text.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstddef>

#include "h3/ui/layout.h"

namespace app {

namespace {
std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
// on/off, yes/no, true/false, 1/0.
bool ParseBool(const std::string& v, bool& out) {
    const std::string l = Lower(v);
    if (l == "1" || l == "on" || l == "yes" || l == "true") return out = true, true;
    if (l == "0" || l == "off" || l == "no" || l == "false") return out = false, true;
    return false;
}

constexpr uint32_t kOpaqueBits = 0xff000000u;
constexpr int kRedPlace = 16, kGreenPlace = 8;
constexpr uint32_t kPixels16 = 1u << 16;

// A colour's `bits` of a 16-bit pixel at `shift` as a byte: the top bits repeated below, so that full stays full.
uint32_t Widened(uint32_t p, int shift, int bits) {
    constexpr int kByteBits = 8;
    const uint32_t v = (p >> shift) & ((1u << bits) - 1);
    return v << (kByteBits - bits) | v >> (2 * bits - kByteBits);
}

// 16-bit pixel -> BGRA8, one table per 16-bit format (built on first use).
const uint32_t* Table(SurfaceFormat f) {
    static std::vector<uint32_t> t565, t555;
    std::vector<uint32_t>& t = f == SurfaceFormat::kRgb565 ? t565 : t555;
    if (t.empty()) {
        constexpr int kBits = 5;  // of red, blue and 5-5-5's green
        const int greenBits = f == SurfaceFormat::kRgb565 ? kBits + 1 : kBits;
        t.resize(kPixels16);
        for (uint32_t p = 0; p < kPixels16; ++p)
            t[p] = kOpaqueBits | Widened(p, kBits + greenBits, kBits) << kRedPlace | Widened(p, kBits, greenBits) << kGreenPlace |
                   Widened(p, 0, kBits);
    }
    return t.data();
}
}  // namespace

namespace {
constexpr int kUnscaled = 96;  // the DPI of a desktop at 100%
bool Fits(Size s, Size room) { return s.w <= room.w && s.h <= room.h; }
bool ReadSize(const std::string& text, Size& out) {
    int end = 0;
    return std::sscanf(Lower(text).c_str(), " %5dx%5d %n", &out.w, &out.h, &end) == 2 && size_t(end) == text.size();
}
int Divided(int pixels, int scale) { return int((int64_t(pixels) * kScaleOne + scale / 2) / scale); }
Size Times(Size s, int scale) {
    const auto side = [&](int p) { return int((int64_t(p) * scale + kScaleOne / 2) / kScaleOne); };
    return {side(s.w), side(s.h)};
}
// The scale that leaves the game its smallest screen, and the one that keeps it to its largest.
int LargestScale(Size shown) {
    using h3::ui::ScreenLayout;
    return std::max(1, int(std::min(int64_t(shown.w) * kScaleOne / ScreenLayout::kBaseW, int64_t(shown.h) * kScaleOne / ScreenLayout::kBaseH)));
}
int SmallestScale(Size shown) {
    constexpr int kMost = h3::ui::ScreenLayout::kMaxSide;
    return int((int64_t(std::max(shown.w, shown.h)) * kScaleOne + kMost - 1) / kMost);
}
}  // namespace

std::string ScaleText(int scale) {
    std::string s = std::to_string(kScaleOne + scale % kScaleOne).replace(0, 1, std::to_string(scale / kScaleOne) + ".");
    s.erase(s.find_last_not_of('0') + 1);
    if (s.back() == '.') s.pop_back();
    return s;
}

bool ParseScale(const std::string& text, int& out) {
    std::string t = text;
    std::replace(t.begin(), t.end(), ',', '.');
    char* end = nullptr;
    const double v = std::strtod(t.c_str(), &end);
    constexpr double kMost = 10;
    if (t.empty() || *end || !(v >= 1 && v <= kMost)) return false;
    out = int(v * kScaleOne + 0.5);
    return true;
}

Size GameSize(Size shown, int scale) {
    using h3::ui::ScreenLayout;
    scale = std::max(SmallestScale(shown), std::min(scale, LargestScale(shown)));
    const auto side = [&](int pixels, int least) { return std::max(least, std::min(Divided(pixels, scale), int(ScreenLayout::kMaxSide))); };
    return {side(shown.w, ScreenLayout::kBaseW), side(shown.h, ScreenLayout::kBaseH)};
}

ScaleRange ScalesFor(Size shown) {
    ScaleRange r;
    r.least = std::max(kScaleOne, (SmallestScale(shown) + kScaleStep - 1) / kScaleStep * kScaleStep);
    r.most = std::max(r.least, LargestScale(shown) / kScaleStep * kScaleStep);
    return r;
}

int ScaleHolding(Size shown, Size game) {
    const int64_t w = int64_t(shown.w) * kScaleOne / game.w, h = int64_t(shown.h) * kScaleOne / game.h;
    const int most = int(std::min(w, h));
    constexpr int kFineStep = kScaleStep / 5;
    if (most <= kScaleOne) return kScaleOne;
    for (const int step : {kScaleStep, kFineStep, 1})
        for (const int up : {0, 1}) {
            const int scale = (most / step + up) * step;
            if (GameSize(shown, scale) == game) return scale;
        }
    return most;
}

void TakeGameSize(OutputSettings& s, Size game, const Desktop& desktop) {
    s.windowScale = std::max(kScaleOne, desktop.dpi * kScaleOne / kUnscaled);
    s.window = Times(game, s.windowScale);
    if (s.window.w > desktop.room.w || s.window.h > desktop.room.h) s.window = game, s.windowScale = kScaleOne;
    s.fullScale = ScaleHolding(desktop.monitor, game);
}

namespace {
// The filters in the ini file: ours, then HD's by their numbers.
constexpr const char* kFilterNames[kOutputFilters] = {
    "nearest", "linear", "sharp", "bilinear-sharper", "bilinear-2xsharper", "bilinear-sharpen", "scale2x", "scale2x-sharper",
    "smoothsai-2xsharper", "smoothsai-sharpen", "xbrz", "xbrz-sharper", "xbrz-1.5xsharper", "xbrz-sharpen"};
}  // namespace

bool ApplyOutputOption(OutputSettings& s, const std::string& key, const std::string& value, std::string& error,
                       const Desktop& desktop) {
    const std::string v = Lower(value);
    if (key == "mode") {
        if (v == "gdi" || v == "old") s.mode = OutputMode::kGdi;
        else if (v == "d3d11" || v == "gpu" || v == "new") s.mode = OutputMode::kD3D11;
        else
            return error = h3::content::CoreText("settings.output.badMode", {{"value", value}}), false;
        return true;
    }
    if (key == "filter") {
        if (v == "nearest" || v == "point") s.filter = OutputFilter::kNearest;
        else if (v == "linear" || v == "bilinear" || v == "smooth") s.filter = OutputFilter::kLinear;
        else {
            for (int i = 0; i < kOutputFilters; ++i)
                if (v == kFilterNames[i]) return s.filter = OutputFilter(i), true;
            return error = h3::content::CoreText("settings.output.badFilter", {{"value", value}}), false;
        }
        return true;
    }
    if (key == "display" || key == "lastfullscreen") {
        const bool native = v == "native", full = native || v == "scaled" || v == "full";
        if (!full && (v != "window" || key == "lastfullscreen"))
            return error = h3::content::CoreText("settings.output.badDisplay", {{"value", value}}), false;
        if (key == "display") s.display = full ? DisplayMode::kFull : DisplayMode::kWindow;
        if (native) s.fullScale = ScalesFor(desktop.monitor).least;
        return true;
    }
    if (key == "resolution" || key == "windowsize") {
        Size size;
        if (key == "resolution" ? !ParseSize(value, size) : !ReadSize(value, size) || !Fits(kSmallestWindow, size))
            return error = h3::content::CoreText("settings.output.badResolution", {{"value", value}}), false;
        if (key == "resolution") TakeGameSize(s, size, desktop);
        else s.window = size;
        return true;
    }
    if (key == "windowscale" || key == "fullscale" || key == "scale") {
        int scale = 0;
        if (!ParseScale(value, scale))
            return error = h3::content::CoreText("settings.output.badScale", {{"value", value}}), false;
        (key == "scale" ? s.Scale() : key == "fullscale" ? s.fullScale : s.windowScale) = scale;
        return true;
    }
    if (key == "colordepth") {
        if (v != "16" && v != "32")
            return error = h3::content::CoreText("settings.output.badDepth", {{"value", value}}), false;
        s.deep = v == "32";
        return true;
    }
    bool b = false;
    if (!ParseBool(value, b))
        return error = h3::content::CoreText("settings.output.badSwitch", {{"key", key}, {"value", value}}), false;
    if (key == "fullscreen") s.display = b ? DisplayMode::kFull : DisplayMode::kWindow;
    else if (key == "vsync") s.vsync = b;
    else if (key == "fps") s.fps = b;
    else if (key == "systemcursor") s.systemCursor = b;
    else if (key == "darktransitions") s.darkTransitions = b;
    else
        return error = h3::content::CoreText("settings.output.unknownKey", {{"key", key}}), false;
    return true;
}

OutputSettings ResolveOutputSettings(const OutputArgs& ini, const OutputArgs& cmd, std::vector<std::string>& warnings,
                                     const OutputSettings& base, const Desktop& desktop) {
    OutputSettings s = base;
    for (const OutputArgs* a : {&ini, &cmd}) {
        const bool carried = a == &ini && !a->windowSize.empty();
        const std::string none;
        const std::pair<const char*, const std::string*> keys[] = {{"mode", &a->mode},
                                                                   {"filter", &a->filter},
                                                                   {"fullscreen", &a->fullscreen},
                                                                   {"resolution", carried ? &none : &a->resolution},
                                                                   {"lastfullscreen", carried ? &none : &a->lastFullscreen},
                                                                   {"display", &a->display},
                                                                   {"windowsize", &a->windowSize},
                                                                   {"windowscale", &a->windowScale},
                                                                   {"fullscale", &a->fullScale},
                                                                   {"scale", &a->scale},
                                                                   {"colordepth", &a->colorDepth},
                                                                   {"vsync", &a->vsync},
                                                                   {"fps", &a->fps},
                                                                   {"systemcursor", &a->systemCursor},
                                                                   {"darktransitions", &a->darkTransitions}};
        for (const auto& k : keys) {
            if (k.second->empty()) continue;
            std::string error;
            if (!ApplyOutputOption(s, k.first, *k.second, error, desktop))
                warnings.push_back(h3::content::CoreText(
                    a == &ini ? "settings.badValue.ini" : "settings.badValue.commandLine", {{"error", error}}));
        }
        if (a == &ini) s.filter = ListedFilter(s.filter);  // a filter the list no longer has: the one most like it
        // --resolution with --scale: a window that shows the surface at that scale
        Size game;
        int scale = 0;
        if (!a->scale.empty() && ParseSize(a->resolution, game) && ParseScale(a->scale, scale) && a->windowSize.empty()) {
            s.window = Times(game, scale);
            s.windowScale = scale;
        }
    }
    return s;
}

namespace {
const char* Name(OutputMode m) { return m == OutputMode::kGdi ? "gdi" : "d3d11"; }
const char* Name(OutputFilter f) { return kFilterNames[int(f)]; }
const char* Name(DisplayMode d) {
    return d == DisplayMode::kWindow ? "window" : "full";
}
}  // namespace

std::string Describe(const OutputSettings& s) {
    std::string d = std::string(Name(s.mode)) + ", " + Name(s.display) + (s.Fullscreen() ? "" : " " + SizeText(s.window)) +
                    " at " + ScaleText(s.Scale()) +
                    (s.deep ? ", 32-bit" : ", 16-bit") + ", filter " + Name(s.filter);
    if (s.mode == OutputMode::kD3D11) d += s.vsync ? ", vsync on" : ", vsync off";
    if (s.fps) d += ", fps counter";
    return d;
}

bool operator==(const OutputSettings& a, const OutputSettings& b) {
    return a.mode == b.mode && a.filter == b.filter && a.display == b.display && a.window == b.window &&
           a.windowScale == b.windowScale && a.fullScale == b.fullScale && a.deep == b.deep && a.vsync == b.vsync &&
           a.fps == b.fps && a.systemCursor == b.systemCursor && a.darkTransitions == b.darkTransitions;
}

std::vector<std::pair<std::string, std::string>> OutputIniValues(const OutputSettings& s) {
    return {{"Mode", Name(s.mode)},
            {"Display", Name(s.display)},
            {"WindowSize", SizeText(s.window)},
            {"WindowScale", ScaleText(s.windowScale)},
            {"FullScale", ScaleText(s.fullScale)},
            {"ColorDepth", s.deep ? "32" : "16"},
            {"Filter", Name(s.filter)},
            {"VSync", s.vsync ? "1" : "0"},
            {"SystemCursor", s.systemCursor ? "1" : "0"},
            {"DarkTransitions", s.darkTransitions ? "1" : "0"},
            {"Fps", s.fps ? "1" : "0"},
            {"Resolution", ""},
            {"LastFullscreen", ""},
            {"Fullscreen", ""},
            {"Aspect", ""}};
}

void StoreChanges(const OutputSettings& before, const OutputSettings& after, OutputSettings& stored) {
    const auto take = [&](auto OutputSettings::*field) {
        if (before.*field != after.*field) stored.*field = after.*field;
    };
    take(&OutputSettings::mode);
    take(&OutputSettings::filter);
    take(&OutputSettings::display);
    take(&OutputSettings::window);
    take(&OutputSettings::windowScale);
    take(&OutputSettings::fullScale);
    take(&OutputSettings::deep);
    take(&OutputSettings::vsync);
    take(&OutputSettings::systemCursor);
    take(&OutputSettings::darkTransitions);
    take(&OutputSettings::fps);
}

std::string SetIniValues(const std::string& text, const std::string& section,
                         const std::vector<std::pair<std::string, std::string>>& values) {
    std::vector<std::string> lines;  // without their ends
    const std::string eol = text.find("\r\n") != std::string::npos || text.find('\n') == std::string::npos ? "\r\n" : "\n";
    for (size_t at = 0; at < text.size();) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
        at = end + 1;
    }
    const auto trimmed = [](const std::string& s) {
        const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    size_t first = lines.size();
    for (size_t i = 0; i < lines.size() && first == lines.size(); ++i)
        if (Lower(trimmed(lines[i])) == Lower("[" + section + "]")) first = i + 1;
    if (first == lines.size() && (lines.empty() || Lower(trimmed(lines.back())) != Lower("[" + section + "]"))) {
        lines.push_back("[" + section + "]");
        first = lines.size();
    }
    for (const auto& [key, value] : values) {
        size_t end = first, last = first;  // the section's lines; past its last line that is not blank
        bool found = false;
        for (; end < lines.size() && trimmed(lines[end]).compare(0, 1, "[") != 0; ++end) {
            const std::string line = trimmed(lines[end]);
            if (!line.empty()) last = end + 1;
            const size_t eq = line.find('=');
            if (found || line.compare(0, 1, ";") == 0 || eq == std::string::npos ||
                Lower(trimmed(line.substr(0, eq))) != Lower(key))
                continue;
            if (value.empty()) lines.erase(lines.begin() + std::ptrdiff_t(end--));
            else lines[end] = key + "=" + value;
            found = true;
        }
        if (!found && !value.empty()) lines.insert(lines.begin() + std::ptrdiff_t(last), key + "=" + value);
    }
    std::string out;
    for (const std::string& line : lines) out += line + eol;
    return out;
}

std::string SizeText(Size s) { return std::to_string(s.w) + "x" + std::to_string(s.h); }

bool ParseSize(const std::string& text, Size& out) {
    Size s;
    if (!ReadSize(text, s) || !h3::ui::ScreenLayout::Valid(s.w, s.h)) return false;
    out = s;
    return true;
}

namespace {
constexpr Size kSmallest{h3::ui::ScreenLayout::kBaseW, h3::ui::ScreenLayout::kBaseH};
// The usual sizes offered to the player; 1200x900 and 1600x1200 are the original's screen at 1.5 and 2.
constexpr Size kUsualSizes[] = {{800, 600},  {1024, 768}, {1200, 900},  {1280, 720},  {1280, 800},  {1366, 768}, {1440, 900},
                                {1600, 900}, {1600, 1200}, {1680, 1050}, {1920, 1080}, {1920, 1200}, {2560, 1440}};
bool Smaller(Size a, Size b) { return a.w != b.w ? a.w < b.w : a.h < b.h; }
// A size as large as `room` allows with the sides' proportions.
Size Within(Size s, Size room) {
    const Viewport v = FitViewport(room.w, room.h, s.w, s.h);
    return {std::max(1, v.w), std::max(1, v.h)};
}
}  // namespace

Size FitWindowSize(Size stored, Size monitor) {
    if (Fits(stored, monitor)) return stored;
    Size best = kSmallest;
    for (const Size& s : kUsualSizes)
        if (Fits(s, monitor) && Smaller(best, s)) best = s;
    return best;
}

std::vector<Size> WindowSizes(Size room, Size current) {
    std::vector<Size> out = {kSmallest, current};
    for (const Size& s : kUsualSizes)
        if (Fits(s, room)) out.push_back(s);
    std::sort(out.begin(), out.end(), Smaller);
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

int RecommendedScale(Size monitor, int dpi) {
    constexpr int kTall = 1600;
    int scale = monitor.h > kTall ? 2 * kScaleOne : kScaleOne;
    if (dpi > kUnscaled) scale = (dpi * kScaleOne / kUnscaled + kScaleStep / 2) / kScaleStep * kScaleStep;
    const ScaleRange r = ScalesFor(monitor);
    return std::max(r.least, std::min(scale, r.most));
}

OutputSettings RecommendedOutput(const Desktop& desktop, bool gpu) {
    OutputSettings s;
    s.mode = gpu ? OutputMode::kD3D11 : OutputMode::kGdi;
    s.filter = HdOutputFilter(kHdShippedFilter);
    s.display = DisplayMode::kFull;
    s.fullScale = RecommendedScale(desktop.monitor, desktop.dpi);
    s.window = WindowSizes(desktop.room, kSmallest).back();
    s.windowScale = std::min(s.fullScale, ScalesFor(s.window).most);
    s.deep = true;
    s.systemCursor = true;  // as HD's file has it
    return s;
}

Size WindowClient(Size chosen, Size room) { return Fits(chosen, room) ? chosen : Within(chosen, room); }

Viewport FitViewport(int clientW, int clientH, int srcW, int srcH) {
    Viewport v;
    if (clientW <= 0 || clientH <= 0 || srcW <= 0 || srcH <= 0) return v;
    // The larger of the two fits that stays inside: width-bound or height-bound (64-bit products, no rounding drift).
    if (int64_t(clientW) * srcH <= int64_t(clientH) * srcW) {
        v.w = clientW;
        v.h = int((int64_t(clientW) * srcH + srcW / 2) / srcW);
    } else {
        v.h = clientH;
        v.w = int((int64_t(clientH) * srcW + srcH / 2) / srcH);
    }
    v.w = std::max(1, std::min(v.w, clientW));
    v.h = std::max(1, std::min(v.h, clientH));
    // GameSize's rounding leaves bars of up to a pixel and a half of the surface: the picture takes the whole area then.
    constexpr int kHalvesOfPixel = 3, kHalves = 2;
    if (int64_t(clientW - v.w) * srcW * kHalves < int64_t(clientW) * kHalvesOfPixel) v.w = clientW;
    if (int64_t(clientH - v.h) * srcH * kHalves < int64_t(clientH) * kHalvesOfPixel) v.h = clientH;
    v.x = (clientW - v.w) / 2;
    v.y = (clientH - v.h) / 2;
    return v;
}

void MapToSurface(const Viewport& v, int srcW, int srcH, int cx, int cy, int& sx, int& sy) {
    if (v.w <= 0 || v.h <= 0) {
        sx = sy = 0;
        return;
    }
    // The pixel whose footprint holds the point's centre: floor((c - origin) * src / size); negative rounds down.
    const int64_t dx = int64_t(cx - v.x) * srcW, dy = int64_t(cy - v.y) * srcH;
    sx = int(dx >= 0 ? dx / v.w : -((-dx + v.w - 1) / v.w));
    sy = int(dy >= 0 ? dy / v.h : -((-dy + v.h - 1) / v.h));
    // A picture scaled down has fewer pixels than the surface: its last one stands for the surface's last.
    if (cx >= v.x + v.w - 1) sx = srcW - 1;
    if (cy >= v.y + v.h - 1) sy = srcH - 1;
    sx = std::max(0, std::min(sx, srcW - 1));
    sy = std::max(0, std::min(sy, srcH - 1));
}

template <class Pixel>
static void ScaleRow(const uint8_t* from, const std::vector<int>& columns, uint8_t* to) {
    const Pixel* const s = reinterpret_cast<const Pixel*>(from);
    Pixel* const d = reinterpret_cast<Pixel*>(to);
    for (size_t x = 0; x < columns.size(); ++x) d[x] = s[columns[x]];
}

void ScaleNearest(const void* src, int srcW, int srcH, int srcStride, int pixelBytes, void* dst, int w, int h, int stride) {
    if (srcW <= 0 || srcH <= 0 || w <= 0 || h <= 0) return;
    const Viewport all{0, 0, w, h};
    int column = 0, row = 0, made = -1;
    std::vector<int> columns(static_cast<size_t>(w));
    for (int x = 0; x < w; ++x) MapToSurface(all, srcW, srcH, x, 0, columns[size_t(x)], row);
    for (int y = 0; y < h; ++y) {
        uint8_t* const to = static_cast<uint8_t*>(dst) + ptrdiff_t(y) * stride;
        MapToSurface(all, srcW, srcH, 0, y, column, row);
        if (row == made) {
            std::memcpy(to, to - stride, size_t(w) * size_t(pixelBytes));
            continue;
        }
        const uint8_t* const from = static_cast<const uint8_t*>(src) + ptrdiff_t(row) * srcStride;
        pixelBytes == int(sizeof(uint32_t)) ? ScaleRow<uint32_t>(from, columns, to) : ScaleRow<uint16_t>(from, columns, to);
        made = row;
    }
}

int BytesPerPixel(SurfaceFormat format) { return int(format == SurfaceFormat::kXrgb8888 ? sizeof(uint32_t) : sizeof(uint16_t)); }

void ConvertRow(const void* src, SurfaceFormat format, int width, uint32_t* dst) {
    if (format == SurfaceFormat::kXrgb8888) {
        const uint32_t* s = static_cast<const uint32_t*>(src);
        for (int x = 0; x < width; ++x) dst[x] = s[x] | kOpaqueBits;
        return;
    }
    const uint32_t* t = Table(format);
    const uint16_t* s = static_cast<const uint16_t*>(src);
    for (int x = 0; x < width; ++x) dst[x] = t[s[x]];
}

}  // namespace app
