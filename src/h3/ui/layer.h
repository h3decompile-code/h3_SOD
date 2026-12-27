#pragma once
// Not the original's: pictures our windows make at run time from the player's own files (the main menu's entries,
// h3/ui/menu/menu_art.h; the buttons and the enlarged background of our windows, h3/ui/mods/button_art.h), in full
// colours whatever the screen's format is.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "h3/res/def.h"
#include "h3/ui/bitmap16.h"

namespace h3::ui {

constexpr float kFull = 255.0f;

struct Rgb {
    float r = 0, g = 0, b = 0;
};
// One channel over a rectangle.
struct Plane {
    int w = 0, h = 0;
    std::vector<float> v;
    Plane() = default;
    Plane(int width, int height, float fill = 0) : w(width), h(height), v(size_t(width) * size_t(height), fill) {}
    float& At(int x, int y) { return v[size_t(y) * size_t(w) + size_t(x)]; }
    float At(int x, int y) const { return v[size_t(y) * size_t(w) + size_t(x)]; }
    bool Has(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h; }
};
// A picture; cover 0 (nothing) .. 1.
struct Layer {
    int w = 0, h = 0;
    std::vector<Rgb> rgb;
    Plane cover;
    Layer() = default;
    Layer(int width, int height) : w(width), h(height), rgb(size_t(width) * size_t(height)), cover(width, height) {}
    Rgb& At(int x, int y) { return rgb[size_t(y) * size_t(w) + size_t(x)]; }
    const Rgb& At(int x, int y) const { return rgb[size_t(y) * size_t(w) + size_t(x)]; }
};

Rgb FromDeep(uint32_t c);
uint32_t ToDeep(const Rgb& c);
float Furthest(const Rgb& a, const Rgb& b);  // the largest difference of a channel
Rgb Mix(const Rgb& under, const Rgb& over, float k);

// A frame of a sprite in full colours; what it leaves transparent has cover 0.
Layer ReadFrame(const res::Def& def, const res::BlendMasks& blend, int frame);
// A picture drawn on a surface of the screen's format.
Layer ReadSurface(const Bitmap16& surface);
Plane Blur(const Plane& p, float sigma);
Plane Widen(const Plane& p, int by);
Plane Placed(const Plane& p, int w, int h, int x, int y);
Layer Scaled(const Layer& p, float scale);  // Catmull-Rom, each colour weighed by its cover
Layer Cropped(const Layer& p);              // the part that shows something

// A text's coverage, 0..255 a pixel; the capitals stand on row `baseline`.
struct LetterMask {
    int w = 0, h = 0, baseline = 0;
    std::vector<uint8_t> cover;
};
// Draws UTF-8 text in the face of the original's lettered pictures, `size` pixels to the em, `spacing` more between the
// letters; false: it cannot.
using LetterMaker = std::function<bool(const std::string& text, int size, int spacing, LetterMask& out)>;
constexpr float kCapHeight = 0.66f;  // of the em

// An opaque picture kept in the screen's format.
struct ScreenPicture {
    int w = 0, h = 0;
    bool deep = false;
    std::vector<uint8_t> pixels;
    ScreenPicture() = default;
    explicit ScreenPicture(const Layer& l);
    bool Fits(const Bitmap16& screen) const { return !pixels.empty() && deep == screen.Deep(); }
    void Draw(Bitmap16& screen, int x, int y) const;
};

}  // namespace h3::ui
