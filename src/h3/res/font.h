#pragma once
// FNT fonts and text output. Spec: re\notes\fnt.md (ENG addresses, RUS in parentheses): class font (0x1260,
// resource type 0x50; constructor 0x4b4dd0 (0x4b4ea0)), DrawCharacter 0x4b4f00 (0x4b4fd0), DrawStringExecute
// 0x4b4fc0 (0x4b5090), DrawBoundedString 0x4b51f0 (0x4b52d0), measurements 0x4b5500..0x4b57e0, fillLinesVector
// 0x4b58f0 (0x4b59e0).
// Format: 0x1020-byte descriptor {.., u8 height @5, i8 yOffset @6, {i32 left, span, right}[256] @0x20,
// u32 offset[256] @0xC20}, then the glyph bitmap (span x height bytes; 0 - transparent, 0xFF - text color,
// anything else - palette color 32).
// Table indices are unsigned, except in the original English exe (GOG, ENG without HD): DrawBoundedString tests the
// first character's left and a wrapped line's last right with an unsigned index but reads the value with a signed one
// (MOVSX at 0x4b5349 and 0x4b53e5): a character from 0x80 with a negative field reads before the font object. With
// SetSignedIndex(true) (the original) that case stops the drawing and reports notReproduced; RUS and HD.SoD's #67/#68
// patches use the unsigned index (the default).
// HD's text options (h3::mod::Options::Hd): fixFontNegativeShift is the unsigned index whatever SetSignedIndex says;
// fixFontHighlight carries the {highlight} of a string over its wrapped lines; textColors draws "{~Name}text}" in
// colour (text_color.h).
// Differences from the original (UB only): where the original loops forever (LineLength/LongestWrappedLineWidth/
// DrawBoundedString with vertical alignment at width <= 0 etc., LineWidth on '\n', fillLinesVector with a word
// containing a character wider than w), the functions stop and report it (hung = true); the byte before the string
// (the original sometimes reads s[-1]) is taken as 0; reading a glyph past the end of the bitmap stops.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "h3/res/pcx.h"
#include "h3/res/resources.h"

namespace h3::res {

#pragma pack(push, 1)
struct FontGlyphWidth {
    int32_t left, span, right;
};
struct FontSpec {             // TFontSpec, 0x1020 bytes at the file start (in the object - at +0x1C)
    uint8_t header[5];        // first/last code, 8, 0, 0 - not read by the code
    uint8_t height;           // +5: glyph height and line step
    int8_t yOffset;           // +6: added to the line's y
    uint8_t reserved[0x19];
    FontGlyphWidth width[256];  // +0x20
    uint32_t offset[256];       // +0xC20: glyph offset from the bitmap start
};
#pragma pack(pop)
static_assert(sizeof(FontSpec) == 0x1020, "FontSpec");

// Where the font draws (Bitmap16Bit): row stride in bytes (+0x2c) and buffer (+0x30). No clipping by image size.
// deep: 32-bit pixels (h3/res/pixel.h). There a glyph may touch the pixels around it (GlyphStyle), so the surface's end
// is needed too; nothing before buf or from end on is written for them.
struct TextSurface {
    uint8_t* buf = nullptr;
    int32_t pitch = 0;
    bool deep = false;
    uint8_t* end = nullptr;
};

// How HD.True32 draws a font's characters in 32 bits (HD_TC2 0x02004900, by the first four letters of its name).
enum class GlyphStyle {
    kPlain,    // other fonts: the text colour, and black where the glyph has another colour
    kShade,    // SMALFONT: the background at the lower right of each pixel halved
    kShadow,   // MEDFONT, BIGFONT: black at the lower right of each pixel
    kOutline,  // VERD10B, CHAM*: black on the four sides of each pixel
};

// DrawBoundedString alignment: bits 0..1 - horizontal (0 left, 1 center, 2 right), 4 - vertical center, 8 - bottom.
enum FontAlign : uint32_t { kAlignLeft = 0, kAlignCenter = 1, kAlignRight = 2, kAlignVCenter = 4, kAlignBottom = 8 };

// HD.Fix.Font.HighlightedText's variable (HD_SOD 0x01116888): 1 inside {}, added to every character's colour index.
// DrawBoundedString clears it, so it goes on over the string's lines (the original's own flag is one line's).
int& HdFontHighlight();

class Font : public ResourceItem {
public:
    // Constructor 0x4b4dd0: copy of the descriptor and the bitmap (does not touch the palette).
    Font(const char* name, const FontSpec& spec, const uint8_t* bitmap, size_t bitmapSize);
    // File parsing (like loadFontData without the palette): nullptr if the file is shorter than the descriptor.
    static std::unique_ptr<Font> Parse(const char* name, const uint8_t* data, size_t len);

    const FontSpec& Spec() const { return spec_; }
    const std::vector<uint8_t>& Bitmap() const { return bitmap_; }
    int Height() const { return spec_.height; }
    // font::SetPalette GOG 0x4b5180: TPalette16::operator= GOG 0x522910 (a copy of the colours).
    void SetPalette(const Palette16& colors) { palette = colors; }
    Palette16 palette{};  // +0x1058: copy of game.pal in 16 bits (SetPalette)

    // TColor -> palette index: bit 0x100 - the index as is (without the bit), otherwise color + 9.
    static int ColorIndex(int color) { return (color & 0x100) ? (color & ~0x100) : color + 9; }

    // Measurements (§7).
    int CharacterWidth(uint8_t c) const;                 // GetCharacterWidth: left + span + right
    int StringWidth(const char* s) const;                // get_string_width: all bytes up to NUL
    int LineWidth(const char* s, bool* hung = nullptr) const;  // without {}; the original hangs on '\n'
    int LongestLineWidth(const char* s) const;           // maximum over the pieces between '\n', without {}
    int LongestWordLength(const char* s) const;          // maximum over words (separators ' ' and '\n'), without {}
    int LineCount(const char* s, int w, bool* hung = nullptr) const;               // LineLength
    int LongestWrappedLineWidth(const char* s, int w, bool* hung = nullptr) const;
    std::vector<std::string> FillLines(const char* s, int w, bool* hung = nullptr) const;  // fillLinesVector

    // Output (§6). colorIndex of DrawCharacter is a palette index; color of the others is a TColor.
    // On a 32-bit surface the glyph is drawn in HD's style (Style), or as the original's with plainDeep.
    void DrawCharacter(int ch, const TextSurface& dst, int x, int y, int colorIndex) const;
    void DrawStringExecute(const char* s, int len, const TextSurface& dst, int x, int y, int color, int clipX, int clipY,
                           int clipW, int clipH, int cursor) const;
    void DrawBoundedString(const char* s, const TextSurface& dst, int x, int y, int w, int h, int color, uint32_t align,
                           int cursor, bool* hung = nullptr, bool* notReproduced = nullptr) const;
    GlyphStyle Style() const;
    static bool plainDeep;  // the original's glyphs in 32 bits too: for comparing the two formats
    // The original English exe's signed index in DrawBoundedString (see above).
    void SetSignedIndex(bool on) { signedIndex_ = on; }

private:
    void DrawDeepCharacter(int ch, const TextSurface& dst, int x, int y, uint32_t color) const;
    int Adv(uint8_t c) const { return spec_.width[c].left + spec_.width[c].span + spec_.width[c].right; }
    int L(uint8_t c) const { return spec_.width[c].left; }
    int R(uint8_t c) const { return spec_.width[c].right; }
    FontSpec spec_{};
    std::vector<uint8_t> bitmap_;
    bool signedIndex_ = false;
};

}  // namespace h3::res
