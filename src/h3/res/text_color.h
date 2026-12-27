#pragma once
// The text colours of HD's pack H3.TextColor (Options::Hd::textColors): "{~Name}text}" or "{~#RRGGBB}text}" in a
// drawn string gives the text its own colour. The pack's DLL (preferred base 0x10000000) hooks font's output only, so
// the measurements and the wrapping made on the raw string elsewhere still count the tag:
//   LoHook 0x4b51fa (DrawBoundedString's entry, handler 0x100015c0 -> 0x10001640): Begin;
//   LoHook 0x4b54d4 (before each line's DrawStringExecute, 0x100014a0): StartLine;
//   LoHook 0x4b5196 (DrawStringExecute's loop, after each character, 0x100014c0): NextCharacter;
//   LoHook 0x4b4f74 (DrawCharacter's text colour pixel at 16 bpp, 0x100014d0): Colour.
// The pack's one-shot LoHook 0x601bcf only reads the names (H3.TextColor.ini) and picks the pixel format at the
// start; the names are built in here (kNamedTextColours). Two more patches let the tags be typed: the braces in
// textEntryWidget::getCharPressed (0x5bafb7) and '~' in a saved game's name (0x57d394).
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace h3::res {

struct NamedTextColour {
    const char* name;
    uint32_t rgb;  // 0xRRGGBB
};
// H3.TextColor.ini of the SoD_SP pack (HD 5.6): the names in its order.
extern const NamedTextColour kNamedTextColours[];
extern const int kNamedTextColourCount;
// The image's strcmpi 0x6197c0 in the C locale: names are compared without regard to case.
int CompareColourNames(const char* a, const char* b);

// The pack's 0x10001420 with the 565 screen (its mode 1): RGB 0xRRGGBB as a 16-bit pixel.
int32_t TextColourTo565(int32_t rgb);
// The same on a 32-bit screen (its mode 2): the opaque pixel. Opaque white is TextColours::kNone: the pack loses it.
int32_t TextColourTo32(int32_t rgb);

// The pack's state (one for the process, as in the DLL). The colour list and the position outlive a string: what a
// draw reads past its own string's colours is what an earlier one left there.
class TextColours {
public:
    static constexpr int32_t kNone = -1;  // the character keeps the palette's colour

    // Parses `text` (null: the previous call's result again): removes the known tags and lists each character's
    // colour, a pixel of the surface drawn on (deep: 32 bits). Returns the text to draw instead; valid until the next call.
    const char* Begin(const char* text, bool deep = false);
    // The next character drawn is the string's `start`-th.
    void StartLine(int start) { position_ = start; }
    void NextCharacter() { ++position_; }
    // The colour of the character at the current position, or kNone.
    int32_t Colour() const;
    // Another copy's state (the picture tests give ours the DLL's: the two have drawn different texts before a case).
    void Restore(std::vector<int32_t> colours, size_t used, int32_t position) {
        colours_ = std::move(colours), used_ = used, position_ = position;
    }

private:
    void Push(int32_t colour);
    std::string text_;
    std::vector<int32_t> colours_;  // the DLL's block: its size is the block's capacity, zeroed when grown
    size_t used_ = 0;
    int32_t position_ = 0;
};
TextColours& HdTextColours();

}  // namespace h3::res
