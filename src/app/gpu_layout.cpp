#include "app/gpu_layout.h"
#include "h3/content/text.h"

#include <algorithm>
#include <cctype>
#include <cstring>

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

// 16-bit pixel -> BGRA8, one table per 16-bit format (built on first use).
const uint32_t* Table(SurfaceFormat f) {
    static std::vector<uint32_t> t565, t555;
    std::vector<uint32_t>& t = f == SurfaceFormat::kRgb565 ? t565 : t555;
    if (t.empty()) {
        t.resize(65536);
        for (uint32_t p = 0; p < 65536; ++p) {
            uint32_t r, g, b;
            if (f == SurfaceFormat::kRgb565) {
                r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
                g = (g << 2) | (g >> 4);
            } else {
                r = (p >> 10) & 31, g = (p >> 5) & 31, b = p & 31;
                g = (g << 3) | (g >> 2);
            }
            r = (r << 3) | (r >> 2);
            b = (b << 3) | (b >> 2);
            t[p] = 0xff000000u | (r << 16) | (g << 8) | b;
        }
    }
    return t.data();
}
}  // namespace

bool ApplyOutputOption(OutputSettings& s, const std::string& key, const std::string& value, std::string& error) {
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
        else if (v == "sharp") s.filter = OutputFilter::kSharp;
        else
            return error = h3::content::CoreText("settings.output.badFilter", {{"value", value}}), false;
        return true;
    }
    bool b = false;
    if (!ParseBool(value, b))
        return error = h3::content::CoreText("settings.output.badSwitch", {{"key", key}, {"value", value}}), false;
    if (key == "fullscreen") s.fullscreen = b;
    else if (key == "vsync") s.vsync = b;
    else if (key == "aspect") s.keepAspect = b;
    else if (key == "fps") s.fps = b;
    else
        return error = h3::content::CoreText("settings.output.unknownKey", {{"key", key}}), false;
    return true;
}

OutputSettings ResolveOutputSettings(const OutputArgs& ini, const OutputArgs& cmd, std::vector<std::string>& warnings) {
    OutputSettings s;
    for (const OutputArgs* a : {&ini, &cmd}) {
        const std::pair<const char*, const std::string*> keys[] = {{"mode", &a->mode},
                                                                   {"filter", &a->filter},
                                                                   {"fullscreen", &a->fullscreen},
                                                                   {"vsync", &a->vsync},
                                                                   {"aspect", &a->aspect},
                                                                   {"fps", &a->fps}};
        for (const auto& k : keys) {
            if (k.second->empty()) continue;
            std::string error;
            if (!ApplyOutputOption(s, k.first, *k.second, error))
                warnings.push_back(h3::content::CoreText(
                    a == &ini ? "settings.badValue.ini" : "settings.badValue.commandLine", {{"error", error}}));
        }
    }
    return s;
}

std::string Describe(const OutputSettings& s) {
    if (s.mode == OutputMode::kGdi) return s.fps ? "gdi, fps counter" : "gdi";
    std::string d = "d3d11, filter ";
    d += s.filter == OutputFilter::kNearest ? "nearest" : s.filter == OutputFilter::kLinear ? "linear" : "sharp";
    d += s.fullscreen ? ", fullscreen" : ", windowed";
    d += s.vsync ? ", vsync on" : ", vsync off";
    d += s.keepAspect ? ", aspect kept" : ", stretched";
    if (s.fps) d += ", fps counter";
    return d;
}

Viewport FitViewport(int clientW, int clientH, int srcW, int srcH, bool keepAspect) {
    Viewport v;
    if (clientW <= 0 || clientH <= 0 || srcW <= 0 || srcH <= 0) return v;
    if (!keepAspect) {
        v.w = clientW, v.h = clientH;
        return v;
    }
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
    sx = std::max(0, std::min(sx, srcW - 1));
    sy = std::max(0, std::min(sy, srcH - 1));
}

int BytesPerPixel(SurfaceFormat format) { return format == SurfaceFormat::kXrgb8888 ? 4 : 2; }

void ConvertRow(const void* src, SurfaceFormat format, int width, uint32_t* dst) {
    if (format == SurfaceFormat::kXrgb8888) {
        const uint32_t* s = static_cast<const uint32_t*>(src);
        for (int x = 0; x < width; ++x) dst[x] = s[x] | 0xff000000u;
        return;
    }
    const uint32_t* t = Table(format);
    const uint16_t* s = static_cast<const uint16_t*>(src);
    for (int x = 0; x < width; ++x) dst[x] = t[s[x]];
}

}  // namespace app
