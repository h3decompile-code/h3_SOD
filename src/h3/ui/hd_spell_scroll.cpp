#include "h3/ui/hd_spell_scroll.h"

#include <cstring>

#include "h3/mod/options.h"
#include "h3/res/res_types.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/sprite.h"
#include "h3/ui/widgets.h"
#include "h3/ui/window.h"

namespace h3::ui {

namespace {

// HD_SOD 0x01039830's constants.
constexpr int kWidth = 0x2d, kHeight = 0x2c;        // the picture
constexpr int kScaledTop = 5, kScaledHeight = 0x22;  // where SpellScr's frame lands
constexpr int kBandHeight = 5, kLowBandTop = 0x27;   // the rows of the key colour
constexpr uint32_t kKey = 3;                         // CSpriteFrame::Draw's HiHook passes 3 as Bitmap16Bit::Draw's key
constexpr uint32_t kGrey16 = 0x2082, kGrey32 = 0x201010;  // under SpellScr's frame
constexpr double kSharpen = 0.18;                    // 0x0110dc38
constexpr int kDefSize = 0x2c;                       // the DEF's width and height
// the two passes of 0x010d5820 that make the right edge's key colour: columns 4.. and 0x29.. one pixel left
constexpr int kShiftFirst = 4, kShiftSecond = 0x29, kShiftBy = 1;

// Pixels: 16 bits 565, 32 bits bytes blue, green, red, unused.
constexpr size_t kBytes16 = sizeof(uint16_t), kBytes32 = sizeof(uint32_t);
constexpr int kBlue = 0, kGreen = 1, kRed = 2, kChannels = 3;
constexpr uint32_t kRed565 = 0xf800, kGreen565 = 0x7e0, kBlue565 = 0x1f;
constexpr int kRedAt565 = 11, kGreenAt565 = 5;
constexpr int kRedWiden = 8, kGreenWiden = 5, kBlueWiden = 3;   // 565 -> 0x00RRGGBB
constexpr int kRedNarrow = 3, kGreenNarrow = 2, kBlueNarrow = 3;  // a byte -> its 565 field
constexpr int kByteBits = 8, kGreenByteAt = 8, kRedByteAt = 16;
constexpr uint32_t kByte = 0xff, kField5 = 0x1f, kField6 = 0x3f;
constexpr double kByteTop = 255.0, kField5Top = 31.0, kField6Top = 63.0;
// 0x010d3ce0's row: bits per pixel, rounded up to 32 bits (16-bit rows), in bytes
constexpr uint32_t kBits16 = 0x10, kBits32 = 0x20, kRowRound = 0x1f;
constexpr int kBitsToBytes = 3;
// The B-spline: support 2, the weights 1, -4, 6, -4 of the shifted cubes, over 6; a 4 x 4 neighbourhood from -1.
constexpr double kSupport = 2.0, kFour = 4.0, kSix = 6.0, kSixth = 0.16666666666666666, kHalf = 0.5, kNone = 0.0;
constexpr int kTapFirst = -1, kTapEnd = 3;
// The sharpening kernel's 3 x 3 neighbourhood and its centre weight's factor.
constexpr int kKernel = 3;
constexpr double kCentre = 4.0;

// FISTP with the rounding control set to chop (0x010d53be...): C truncation for the values these take.
int32_t Chop(double v) { return int32_t(v); }

// The source pixel's three channels as HD reads them: 32 bits, bytes 0..2 (blue, green, red); 16 bits, the 565 pixel
// widened to 0x00RRGGBB with ((p & 0xf800) << 8) | ((p & 0x7e0) << 5) | ((p & 0x1f) << 3), then its bytes.
void Channels(const HdPicture& p, const uint8_t* row, int x, uint32_t out[kChannels]) {
    if (p.deep) {
        const uint8_t* px = row + size_t(x) * kBytes32;
        out[kBlue] = px[kBlue], out[kGreen] = px[kGreen], out[kRed] = px[kRed];
        return;
    }
    uint16_t v;
    std::memcpy(&v, row + size_t(x) * kBytes16, kBytes16);
    const uint32_t e = ((v & kRed565) << kRedWiden) | ((v & kGreen565) << kGreenWiden) | ((v & kBlue565) << kBlueWiden);
    out[kBlue] = e & kByte, out[kGreen] = (e >> kGreenByteAt) & kByte, out[kRed] = (e >> kRedByteAt) & kByte;
}

}  // namespace

HdPicture::HdPicture(int width, int height, bool deepPixels) : w(width), h(height), deep(deepPixels) {
    // 0x010d3ce0: 32 bits w * 0x20 >> 3; 16 bits (w * 0x10 + 0x1f & ~0x1f) >> 3.
    pitch = deep ? int(uint32_t(w) * kBits32) >> kBitsToBytes : int((uint32_t(w) * kBits16 + kRowRound) & ~kRowRound) >> kBitsToBytes;
    pixels.assign(size_t(pitch) * size_t(h > 0 ? h : 0), 0);
}

void HdFill(HdPicture& p, uint32_t color, int x, int y, int w, int h) {
    if (x < 0 || y < 0 || x + w > p.w || y + h > p.h) return;
    for (int row = 0; row < h; ++row) {
        uint8_t* r = p.Row(y + row);
        for (int col = 0; col < w; ++col) {
            if (p.deep) {
                std::memcpy(r + size_t(x + col) * kBytes32, &color, kBytes32);
            } else {
                const uint16_t c = uint16_t(color);
                std::memcpy(r + size_t(x + col) * kBytes16, &c, kBytes16);
            }
        }
    }
}

// 0x010d5000: ((x+2)^3+ - 4 (x+1)^3+ + 6 x^3+ - 4 (x-1)^3+) / 6, 0 past 2; each cube (v * v) * v of a positive v.
double HdCubicWeight(double x) {
    if (kSupport < x) return kNone;
    const double below = x - 1.0, above = x + 1.0, far = x + kSupport;
    const double a = kNone < far ? far * far * far : kNone;
    const double b = kNone < above ? above * above * above : kNone;
    const double c = kNone < x ? x * x * x : kNone;
    const double d = kNone < below ? below * below * below : kNone;
    double r = a - kFour * b;
    r = r + kSix * c;
    r = r - kFour * d;
    return r * kSixth;
}

void HdResample(HdPicture& dst, const HdPicture& src, int srcW, int srcH, int dx, int dy, int dw, int dh) {
    const double xScale = double(srcW) / double(dw), yScale = double(srcH) / double(dh);
    const bool deep = dst.deep;  // HD's branch is the screen's depth; both pictures have it
    for (int y = 0; y < dh; ++y) {
        const double fy = deep ? double(y) * yScale + kHalf : double(y) * yScale - kHalf;
        const int32_t iy = int32_t(fy);  // _ftol2
        const double fracY = fy - double(iy);
        uint8_t* out = dst.Row(y + dy);
        for (int x = 0; x < dw; ++x) {
            const double fx = deep ? double(x) * xScale + kHalf : double(x) * xScale - kHalf;
            const int32_t ix = int32_t(fx);
            const double fracX = fx - double(ix);
            double acc[kChannels] = {};  // bytes 0, 1, 2 (HD's +0, +8, +0x10)
            for (int k = kTapFirst; k < kTapEnd; ++k) {
                const double wy = HdCubicWeight(fracY - double(k));
                int row = iy + k;
                if (row < 0) row = 0;
                if (row > srcH - 1) row = srcH - 1;
                const uint8_t* in = src.Row(row);
                for (int j = kTapFirst; j < kTapEnd; ++j) {
                    const double w = HdCubicWeight(double(j) - fracX) * wy;
                    int col = ix + j;
                    if (col < 0) col = 0;
                    if (col > srcW - 1) col = srcW - 1;
                    uint32_t c[kChannels];
                    Channels(src, in, col, c);
                    acc[kRed] = double(c[kRed]) * w + acc[kRed];
                    acc[kGreen] = double(c[kGreen]) * w + acc[kGreen];
                    acc[kBlue] = double(c[kBlue]) * w + acc[kBlue];
                }
            }
            const uint32_t r = uint32_t(Chop(acc[kRed])) & kByte, g = uint32_t(Chop(acc[kGreen])) & kByte,
                           b = uint32_t(Chop(acc[kBlue])) & kByte;
            if (deep) {
                uint8_t* px = out + size_t(x + dx) * kBytes32;
                px[kRed] = uint8_t(r), px[kGreen] = uint8_t(g), px[kBlue] = uint8_t(b);  // the fourth byte stays
            } else {
                const uint16_t v = uint16_t(((r >> kRedNarrow) << kRedAt565) | ((g >> kGreenNarrow) << kGreenAt565) |
                                            (b >> kBlueNarrow));
                std::memcpy(out + size_t(x + dx) * kBytes16, &v, kBytes16);
            }
        }
    }
}

void HdSharpen(HdPicture& p, double amount) {
    const double m[kKernel * kKernel] = {kNone,   -amount, kNone, -amount, amount * kCentre + 1.0,
                                         -amount, kNone,   -amount, kNone};
    const std::vector<uint8_t> copy = p.pixels;  // 0x010e38b0 (memcpy) into a picture of the same size
    auto clamp = [](double v, double top) {
        const double low = kNone <= v ? v : kNone;
        return low <= top ? low : top;
    };
    for (int y = 1; y < p.h - 1; ++y) {
        for (int x = 1; x < p.w - 1; ++x) {
            double c0 = kNone, c1 = kNone, c2 = kNone;
            for (int k = 0; k < kKernel; ++k) {
                const uint8_t* row = copy.data() + size_t(y - 1 + k) * size_t(p.pitch);
                for (int j = 0; j < kKernel; ++j) {
                    const double w = m[k * kKernel + j];
                    if (p.deep) {
                        const uint8_t* px = row + size_t(x - 1 + j) * kBytes32;
                        c2 = double(px[kRed]) * w + c2;
                        c1 = double(px[kGreen]) * w + c1;
                        c0 = double(px[kBlue]) * w + c0;
                    } else {
                        uint16_t v;
                        std::memcpy(&v, row + size_t(x - 1 + j) * kBytes16, kBytes16);
                        c2 = double((v & kRed565) >> kRedAt565) * w + c2;
                        c1 = double((v & kGreen565) >> kGreenAt565) * w + c1;
                        c0 = double(v & kBlue565) * w + c0;
                    }
                }
            }
            uint8_t* out = p.Row(y);
            if (p.deep) {
                uint8_t* px = out + size_t(x) * kBytes32;
                px[kRed] = uint8_t(Chop(clamp(c2, kByteTop)));
                px[kGreen] = uint8_t(Chop(clamp(c1, kByteTop)));
                px[kBlue] = uint8_t(Chop(clamp(c0, kByteTop)));
            } else {
                const uint16_t v = uint16_t(((uint32_t(Chop(clamp(c2, kField5Top))) & kField5) << kRedAt565) |
                                            ((uint32_t(Chop(clamp(c1, kField6Top))) & kField6) << kGreenAt565) |
                                            (uint32_t(Chop(clamp(c0, kField5Top))) & kField5));
                std::memcpy(out + size_t(x) * kBytes16, &v, kBytes16);
            }
        }
    }
}

void HdShiftLeft(HdPicture& p, int x, int y, int w, int h, int shift, uint32_t fill) {
    const int first = (x - shift > 0 ? x - shift : 0) + shift;
    const int last = p.w - 1 < first - 1 + w ? first - 1 + w : p.w - 1;  // HD takes the larger
    const int bottom = y - 1 + h < p.h - 1 ? y - 1 + h : p.h - 1;
    const size_t bytes = p.deep ? kBytes32 : kBytes16;
    for (int row = bottom; row > y; --row) {
        uint8_t* r = p.Row(row);
        for (int col = first; col <= last; ++col) {
            std::memmove(r + size_t(col - shift) * bytes, r + size_t(col) * bytes, bytes);
            if (p.deep) {
                std::memcpy(r + size_t(col) * kBytes32, &fill, kBytes32);
            } else {
                const uint16_t f = uint16_t(fill);
                std::memcpy(r + size_t(col) * kBytes16, &f, kBytes16);
            }
        }
    }
}

std::vector<HdPicture> HdSpellScrollPictures(const res::Def& spellScr, const res::BlendMasks& masks, bool deep) {
    std::vector<HdPicture> out;
    const int frames = SpriteFrames(spellScr, 0);
    const int w = int(spellScr.width), h = int(spellScr.height);
    HdPicture under(w, h, deep);
    if (w <= 0 || h <= 0) return out;  // CreateBitmap gives NULL: HD would fault on it
    for (int i = 0; i < frames; ++i) {
        HdFill(under, deep ? kGrey32 : kGrey16, 0, 0, under.w, under.h);
        // CSprite::Draw(0, i, 0, 0, width, height, under, 0, 0, under.w, under.h, pitch, no mirror, tblit)
        Bitmap16 target;
        target.ReferenceBytes(under.w, under.h, under.pitch, under.pixels.data(), deep);
        SpriteDraw(spellScr, masks, 0, i, 0, 0, w, h, target, 0, 0, false, true);
        HdPicture pic(kWidth, kHeight, deep);
        HdFill(pic, 0, 0, 0, pic.w, pic.h);
        HdResample(pic, under, under.w, under.h, 0, kScaledTop, kWidth, kScaledHeight);
        HdSharpen(pic, kSharpen);
        HdFill(pic, kKey, 0, 0, pic.w, kBandHeight);
        HdFill(pic, kKey, 0, kLowBandTop, pic.w, kBandHeight);
        HdShiftLeft(pic, kShiftFirst, 0, kShiftSecond, kHeight, kShiftBy, kKey);
        HdShiftLeft(pic, kShiftSecond, 0, kShiftFirst, kHeight, kShiftBy, kKey);
        out.push_back(std::move(pic));
    }
    return out;
}

std::unique_ptr<res::Def> HdSpellScrollDef(const std::vector<HdPicture>& pictures) {
    auto def = std::make_unique<res::Def>(kHdSpellScrollArt, uint32_t(res::res_type::kInterface), kDefSize, kDefSize);
    res::DefGroup& g = def->groups[0];  // H3LoadedDef::AddDefGroup(0, SpellScr's frame count)
    g.active = true;
    g.capacity = uint32_t(pictures.size());
    for (const HdPicture& p : pictures) {
        auto f = std::make_unique<res::DefFrame>("", p.w, p.h, nullptr, 0, 0, 0, 0, 0, 0, 0);
        f->bitmap = p.pixels;
        f->bitmapPitch = p.pitch;
        f->bitmapDeep = p.deep;
        f->AddRef();
        g.frames.push_back(f.get());
        def->ownFrames.push_back(std::move(f));
    }
    return def;
}

int HdPointerScroll(int set, int frame, int heldId, int heldSpell) {
    return set == kArtifactPointers && frame == kHdSpellScroll && heldId == kHdSpellScroll ? heldSpell : -1;
}

void HdShowSpellScroll(IconWidget* icon, int spell) {
    icon->hdSprite = HdSpellScrollArt(icon->ui);
    icon->frame = spell;
    mod::NoteChange("spellScroll");
}

void HdHideSpellScroll(IconWidget* icon) {
    icon->hdSprite = nullptr;
    if (!icon->sprite) icon->sprite = icon->ui.GetSprite("artifact.def");  // made with def.SpScrArt (the kingdom overview)
}

const res::Def* HdSpellScrollArt(Ui& ui) {
    const bool deep = ui.Screen().Deep();
    if (ui.hdSpellScroll && ui.hdSpellScrollDeep == deep) return ui.hdSpellScroll.get();
    res::Def* scr = ui.GetSprite("SpellScr.def");  // HD releases it when the pictures are made
    if (!scr) return nullptr;
    ui.hdSpellScroll = HdSpellScrollDef(HdSpellScrollPictures(*scr, ui.blend, deep));
    ui.hdSpellScrollDeep = deep;
    ui.Dispose(scr);
    return ui.hdSpellScroll.get();
}

}  // namespace h3::ui
