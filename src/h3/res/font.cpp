#include "h3/res/font.h"

#include <cstring>

#include "h3/mod/options.h"
#include "h3/res/pixel.h"
#include "h3/res/res_types.h"
#include "h3/res/text_color.h"

namespace h3::res {
namespace {
inline void St16(uint8_t* p, uint16_t v) { std::memcpy(p, &v, 2); }
constexpr uint8_t kGlyphText = 0xFF;      // a glyph pixel in the text's colour
constexpr size_t kGlyphShadeColour = 32;  // the palette colour of any other glyph pixel
inline bool IsBrace(uint8_t c) { return c == '{' || c == '}'; }
inline const mod::Options::Hd& HdOptions() { return mod::Current().hd; }
}  // namespace

int& HdFontHighlight() {
    static int highlight = 0;
    return highlight;
}

Font::Font(const char* name, const FontSpec& spec, const uint8_t* bitmap, size_t bitmapSize)
    : ResourceItem(name, res_type::kFont), spec_(spec), bitmap_(bitmap, bitmap + bitmapSize) {}

std::unique_ptr<Font> Font::Parse(const char* name, const uint8_t* data, size_t len) {
    if (len < sizeof(FontSpec)) return nullptr;  // in the original - new with a negative size
    FontSpec spec;
    std::memcpy(&spec, data, sizeof(spec));
    return std::make_unique<Font>(name, spec, data + sizeof(spec), len - sizeof(spec));
}

// font::GetCharacterWidth GOG 0x4b57a0
int Font::CharacterWidth(uint8_t c) const { return Adv(c); }

// font::get_string_width GOG 0x4b57d0: every byte's width up to the NUL.
int Font::StringWidth(const char* s) const {
    int w = 0;
    for (const uint8_t* p = reinterpret_cast<const uint8_t*>(s); *p; ++p) w += Adv(*p);
    return w;
}

// font::LineWidth GOG 0x4b5920: the width without the braces; on '\n' the original loops forever (hung).
int Font::LineWidth(const char* s, bool* hung) const {
    if (hung) *hung = false;
    int w = 0;
    for (const uint8_t* p = reinterpret_cast<const uint8_t*>(s); *p; ++p) {
        if (*p == '\n') {  // original: the index does not advance - infinite loop
            if (hung) *hung = true;
            return w;
        }
        if (!IsBrace(*p)) w += Adv(*p);
    }
    return w;
}

// font::LongestLineWidth GOG 0x4b5990: the widest piece between '\n's, without the braces.
int Font::LongestLineWidth(const char* s) const {
    int best = 0, cur = 0;
    for (const uint8_t* p = reinterpret_cast<const uint8_t*>(s); *p; ++p) {
        if (*p == '\n') {
            if (cur > best) best = cur;
            cur = 0;
        } else if (!IsBrace(*p)) {
            cur += Adv(*p);
        }
    }
    return cur > best ? cur : best;
}

// font::longest_word_length GOG 0x4b5a10: the widest word (separators ' ' and '\n'), without the braces.
int Font::LongestWordLength(const char* s) const {
    int best = 0, cur = 0;
    for (const uint8_t* p = reinterpret_cast<const uint8_t*>(s); *p; ++p) {
        if (*p == ' ' || *p == '\n') {
            if (cur > best) best = cur;
            cur = 0;
        } else if (!IsBrace(*p)) {
            cur += Adv(*p);
        }
    }
    return cur > best ? cur : best;
}

namespace {
// Common wrapping scheme of LineLength / LongestWrappedLineWidth (§7.1). countLines - LineLength, else - maximum width.
template <class Font_>
int WrapScan(const Font_& f, const char* str, int w, bool countLines, bool* hung) {
    if (hung) *hung = false;
    const uint8_t* s = reinterpret_cast<const uint8_t*>(str);
    auto at = [&](int i) -> uint8_t { return i < 0 ? 0 : s[i]; };
    const int len = int(std::strlen(str));
    int i = 0, lines = 0, best = 0;
    if (len <= 0) return 0;
    do {
        uint8_t c = at(i);
        if (c == 0) return countLines ? lines : best;
        int width = 0;
        const int start = i;
        bool wrap = false;
        for (;;) {
            if (c == '\n') break;
            if (width > w) { wrap = true; break; }
            if (!IsBrace(c)) width += f.CharacterWidth(c);
            c = at(++i);
            if (c == 0) break;
        }
        if (wrap || width > w) {
            int fb = 0;
            c = at(--i);
            if (c != ' ')
                for (;;) {
                    if (i < start) break;
                    if (!IsBrace(c)) {
                        width -= f.CharacterWidth(c);
                        if (fb == 0 && width < w) fb = i;
                    }
                    c = at(--i);
                    if (c == ' ') break;
                }
            if (i <= start) i = fb;
            if (!countLines && at(i) == ' ') width -= f.CharacterWidth(' ');
        }
        ++lines;
        if (width > best) best = width;
        ++i;
        if (i <= start) {  // the index went back: the state will repeat - the original hangs
            if (hung) *hung = true;
            return countLines ? lines : best;
        }
    } while (i < len);
    return countLines ? lines : best;
}
}  // namespace

// font::LineLength GOG 0x4b5820 (str, boxWidth): the number of wrapped lines (WrapScan's count).
int Font::LineCount(const char* s, int w, bool* hung) const { return WrapScan(*this, s, w, true, hung); }
int Font::LongestWrappedLineWidth(const char* s, int w, bool* hung) const { return WrapScan(*this, s, w, false, hung); }

// font::fillLinesVector GOG 0x4b5b90
std::vector<std::string> Font::FillLines(const char* str, int w, bool* hung) const {
    if (hung) *hung = false;
    std::vector<std::string> out;
    std::string line;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(str);
    if (*p == 0) return out;
    int lineW = 0;
    do {
        int nsp = 0, pendW = 0;
        const int sp = Adv(' ');
        while (*p == ' ' || *p == '\n') {
            if (*p == '\n') {
                out.push_back(line);
                line.clear();
                lineW = nsp = pendW = 0;
            } else {
                ++nsp;
                pendW += sp;
            }
            ++p;
        }
        const uint8_t* q = p;
        int wordW = 0;
        while (*q && *q != ' ' && *q != '\n') wordW += Adv(*q++);
        if (wordW + pendW + lineW > w) {
            if (lineW > 0) {
                out.push_back(line);
                line.clear();
                lineW = 0;
            }
            nsp = pendW = 0;  // spaces at the wrap point are dropped
            while (wordW > w) {  // word longer than the line - character by character
                bool moved = false;
                while (*p && *p != ' ' && *p != '\n' && Adv(*p) + lineW <= w) {
                    line.push_back(char(*p));
                    wordW -= Adv(*p);
                    lineW += Adv(*p);
                    ++p;
                    moved = true;
                }
                out.push_back(line);
                line.clear();
                lineW = 0;
                if (!moved) {  // the very first character is wider than w: the original hangs adding empty lines
                    if (hung) *hung = true;
                    return out;
                }
            }
        }
        line.append(size_t(nsp), ' ');
        lineW += pendW;
        line.append(reinterpret_cast<const char*>(p), reinterpret_cast<const char*>(q));
        p = q;
        lineW += wordW;
    } while (*p);
    if (lineW > 0) out.push_back(line);
    return out;
}

void Font::DrawCharacter(int ch, const TextSurface& dst, int x, int y, int colorIndex) const {
    if (ch < 0 || ch >= 256) return;
    const int S = spec_.width[ch].span, H = spec_.height;
    size_t src = spec_.offset[ch];
    // HD.Fix.Font.HighlightedText: HiHook 0x4b4f00, handler HD_SOD 0x01036660.
    if (HdOptions().fixFontHighlight) colorIndex += HdFontHighlight();
    const size_t index = size_t(colorIndex) & 0xFF;  // original does not bound the index (UB past the palette)
    int32_t colour = TextColours::kNone;             // a colour of the text itself, in the surface's format
    if (HdOptions().textColors) colour = HdTextColours().Colour();
    if (dst.deep) {
        DrawDeepCharacter(ch, dst, x, y, colour != TextColours::kNone ? uint32_t(colour) : palette.deep[index]);
        return;
    }
    const uint16_t fg = colour != TextColours::kNone ? uint16_t(colour) : palette[index];
    uint8_t* row = dst.buf + intptr_t(dst.pitch) * y + intptr_t(L(uint8_t(ch)) + x) * 2;
    for (int r = H; r > 0; --r) {
        uint8_t* d = row;
        for (int k = S; k > 0; --k) {
            if (src >= bitmap_.size()) return;
            const uint8_t b = bitmap_[src++];
            if (b) St16(d, b == kGlyphText ? fg : palette[kGlyphShadeColour]);
            d += 2;
        }
        row += dst.pitch;
    }
}

bool Font::plainDeep = false;

GlyphStyle Font::Style() const {
    if (plainDeep) return GlyphStyle::kPlain;
    char head[5] = {};
    for (int i = 0; i < 4 && Name()[i]; ++i) {
        const char c = Name()[i];
        head[i] = c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c;
    }
    if (!std::strcmp(head, "SMAL")) return GlyphStyle::kShade;
    if (!std::strcmp(head, "MEDF") || !std::strcmp(head, "BIGF")) return GlyphStyle::kShadow;
    if (!std::strcmp(head, "VERD") || !std::strcmp(head, "CHAM")) return GlyphStyle::kOutline;
    return GlyphStyle::kPlain;
}

// HD.True32's glyphs. The shadow and the outline go under the text: a later pixel of the glyph covers them (the outline
// is a pass of its own for that). A text colour of 0 without alpha (no palette of the game holds one, but the cursor of an
// empty line can read it from the colour list H3.TextColor left) has shades of its own: a light outline, and a shadow that
// lightens.
namespace {
constexpr uint32_t kBlackTextOutline = 0x404040;
// HD's bytes `(c - 1) * 2` of the three colours, each cut to 8 bits; the alpha stays.
uint32_t LightenedPixel(uint32_t p) {
    uint32_t out = p & kOpaque;
    constexpr int kChannelBits = 8, kColourBits = 3 * kChannelBits;
    constexpr uint32_t kChannel = 0xff;
    for (int shift = 0; shift < kColourBits; shift += kChannelBits) out |= ((((p >> shift) & kChannel) - 1u) * 2u & kChannel) << shift;
    return out;
}
}  // namespace

void Font::DrawDeepCharacter(int ch, const TextSurface& dst, int x, int y, uint32_t color) const {
    constexpr int kPixel = 4;
    const int S = spec_.width[ch].span, H = spec_.height;
    const GlyphStyle style = Style();
    uint8_t* const at = dst.buf + intptr_t(dst.pitch) * y + intptr_t(L(uint8_t(ch)) + x) * kPixel;
    // Every pixel of the glyph that is not transparent: fn(destination, glyph byte).
    auto walk = [&](auto&& fn) {
        size_t src = spec_.offset[ch];
        for (int r = 0; r < H; ++r)
            for (int k = 0; k < S; ++k) {
                if (src >= bitmap_.size()) return;
                if (const uint8_t b = bitmap_[src++]) fn(at + intptr_t(dst.pitch) * r + k * kPixel, b);
            }
    };
    auto inside = [&](const uint8_t* p) { return p >= dst.buf && (!dst.end || p < dst.end); };
    if (style == GlyphStyle::kPlain) {
        const uint32_t shade = plainDeep ? palette.deep[kGlyphShadeColour] : color ? kOpaque : 0u;
        walk([&](uint8_t* d, uint8_t b) { StorePixel(d, b == kGlyphText ? color : shade); });
        return;
    }
    if (style == GlyphStyle::kOutline)
        walk([&](uint8_t* d, uint8_t b) {
            if (b != kGlyphText) return;
            for (uint8_t* side : {d - dst.pitch, d + dst.pitch, d - kPixel, d + kPixel})
                if (inside(side)) StorePixel(side, color ? kOpaque : kBlackTextOutline);
        });
    walk([&](uint8_t* d, uint8_t b) {
        if (b != kGlyphText) return;
        uint8_t* const below = d + dst.pitch + kPixel;
        if (style != GlyphStyle::kOutline && inside(below))
            StorePixel(below, !color ? LightenedPixel(LoadPixel<uint32_t>(below))
                              : style == GlyphStyle::kShade ? HalfPixel(LoadPixel<uint32_t>(below), kDeepHalf)
                                                            : kOpaque);
        StorePixel(d, color);
    });
}

void Font::DrawStringExecute(const char* str, int len, const TextSurface& dst, int x, int y, int color, int cx, int cy,
                             int cw, int ch, int cursor) const {
    const uint8_t* s = reinterpret_cast<const uint8_t*>(str);
    const int H = spec_.height;
    y += spec_.yOffset;
    if (s[0] && L(s[0]) < 0) x -= L(s[0]);  // the first glyph is not left of x
    if (y < cy || H + y > cy + ch) return;  // the whole line vertically
    while (len > 0 && L(*s) + x < cx) {     // drop what is left of cx ({} are not special here)
        x += Adv(*s);
        ++s;
        --len;
    }
    const int c2 = ColorIndex(color);
    if (len == 0 && cursor != -1) {
        DrawCharacter('_', dst, x, y, c2);
        return;
    }
    // HD.Fix.Font.HighlightedText (LoHooks 0x4b50a8, 0x4b50b5): the braces set the string's flag instead of the line's.
    const bool stringHighlight = HdOptions().fixFontHighlight;
    int hl = 0, i = 0;
    while (len > 0) {
        const uint8_t c = *s;
        if (c == '{') {
            (stringHighlight ? HdFontHighlight() : hl) = 1;
        } else if (c == '}') {
            (stringHighlight ? HdFontHighlight() : hl) = 0;
        } else {
            if (Adv(c) + x > cx + cw) break;  // does not fit on the right - end of line
            DrawCharacter(c, dst, x, y, c2 + hl);
            if (cursor == i) DrawCharacter('_', dst, x, y, c2);
            x += Adv(c);
        }
        ++s;
        --len;
        ++i;
        HdTextColours().NextCharacter();
    }
    if (cursor == i) DrawCharacter('_', dst, x, y, c2 + hl);
}

void Font::DrawBoundedString(const char* str, const TextSurface& dst, int x, int y, int w, int h, int color,
                             uint32_t align, int cursor, bool* hung, bool* notReproduced) const {
    if (hung) *hung = false;
    if (notReproduced) *notReproduced = false;
    // The original's signed index for a character from 0x80 with a negative field: memory before the object.
    auto outside = [&](uint8_t ch) {
        // HD.Fix.Font.NegativeShift: MOVSX -> MOVZX at 0x4b5349 and 0x4b53e5.
        if (!signedIndex_ || ch < 0x80 || HdOptions().fixFontNegativeShift) return false;
        if (notReproduced) *notReproduced = true;
        return true;
    };
    if (HdOptions().fixFontHighlight) HdFontHighlight() = 0;               // LoHook 0x4b51f0
    if (HdOptions().textColors) str = HdTextColours().Begin(str, dst.deep);          // LoHook 0x4b51fa
    if (!str) return;
    const uint8_t* s = reinterpret_cast<const uint8_t*>(str);
    auto at = [&](int i) -> uint8_t { return i < 0 ? 0 : s[i]; };  // the original sometimes reads s[-1]
    const int len = int(std::strlen(str));
    const int H = spec_.height;
    int yOff = 0;
    if (len == 0) {
        if (cursor != -1) DrawCharacter('_', dst, x, y, ColorIndex(color));
        return;
    }
    if (align & kAlignVCenter) {
        align &= ~uint32_t(kAlignVCenter);
        bool hang = false;
        const int n = LineCount(str, w, &hang);
        if (hang) { if (hung) *hung = true; return; }
        if (n * H < h) yOff = (h - n * H) / 2;
        else if (h < 2 * H) yOff = (h - H) / 2;
    }
    if (align & kAlignBottom) {
        align &= ~uint32_t(kAlignBottom);
        bool hang = false;
        const int t = LineCount(str, w, &hang) * H;
        if (hang) { if (hung) *hung = true; return; }
        if (t < h) yOff = h - t;
    }
    int i = 0;
    for (int guard = 0;; ++guard) {
        if (at(i) == 0) return;
        if (H + yOff > h && yOff != 0) return;  // the first line (yOff == 0) is always tried
        if (guard > (1 << 22)) { if (hung) *hung = true; return; }
        const int start = i;
        int width = 0;
        while (IsBrace(at(i))) ++i;  // leading braces
        uint8_t c = at(i);
        if (c) {
            if (L(c) < 0) {
                if (outside(c)) return;
                width = -L(c);
            }
            while (c && c != '\n' && width <= w) {
                if (!IsBrace(c)) width += Adv(c);
                c = at(++i);
            }
        }
        int j = i - 1;
        while (IsBrace(at(j)) && j > start) --j;
        if (i > 0 && R(at(j)) < 0) width -= R(at(j));  // the last glyph is not right of the edge
        int k = i;  // no wrap: line [start, i), then i+1
        if (width > w) {
            const int saved = width;
            int fb = 0;
            if (R(at(j)) < 0) {
                if (outside(at(j))) return;
                width += R(at(j));
            }
            k = j;
            if (at(j) != ' ')
                for (;;) {  // back to a space
                    if (k < start) break;
                    const uint8_t cc = at(k);
                    if (!IsBrace(cc)) {
                        width -= Adv(cc);
                        if (yOff + 2 * H > h && width < w) break;  // last line: cut in the middle of a word
                        if (fb == 0 && width < w) fb = k;
                    }
                    if (at(--k) == ' ') break;
                }
            if (k <= start) {
                k = fb;
                width = saved;
            }
            if (at(k) == ' ') width -= Adv(' ');
        }
        const int dx = align == kAlignCenter ? (w - width) / 2 : align == kAlignRight ? w - width : 0;
        HdTextColours().StartLine(start);  // the option's state; nothing reads it with the option off
        DrawStringExecute(str + start, k - start, dst, x + dx, y + yOff, color, x, y, w, h, cursor);
        yOff += H;
        i = k + 1;
        if (!(i < len)) return;
    }
}

}  // namespace h3::res
