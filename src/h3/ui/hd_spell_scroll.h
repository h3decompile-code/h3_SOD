#pragma once
// HD.UI.Ext.SpellScroll's pictures (block B2 part 2, re/notes/hd_mod.md "HD.UI.Ext.SpellScroll"): a spell scroll shows its
// spell's picture where the original shows the one scroll picture of artifact.def. HD makes the DEF "def.SpScrArt" at
// start-up (HD_SOD 0x01039830) from the game's SpellScr.def, frame by frame: the spell's frame drawn over a grey
// picture of SpellScr's size, scaled to 45 x 34 with a cubic B-spline (0x010d5110), sharpened (0x010d48a0, 0.18),
// placed at row 5 of a 45 x 44 picture whose top and bottom 5 rows and right edge get the colour 3, which the drawing
// skips (CSpriteFrame::Draw's HiHook: Bitmap16Bit::Draw with the key 3). Its frames are pictures, not DEF frames
// (res::DefFrame::bitmap). The pixels are 16-bit (565) or, with HD.True32, 32-bit.
//
// The arithmetic is HD's own: doubles, the x87 rounding of each step (53-bit precision, no fused operations), the
// results truncated (FISTP with the rounding control set to chop), C truncation of the source positions (_ftol2).
// The 16-bit path places the source sample half a pixel lower than the 32-bit one (FSUB 0.5 there, FADD 0.5 here).
#include <cstdint>
#include <memory>
#include <vector>

#include "h3/res/def.h"

namespace h3::ui {

// HD's picture object (its CreateBitmap 0x010d3ce0 over the game's H3LoadedPcx16): w x h pixels, rows of pitch bytes
// (16 bits: the row rounded up to 4 bytes; 32 bits: w * 4).
struct HdPicture {
    int w = 0, h = 0, pitch = 0;
    bool deep = false;
    std::vector<uint8_t> pixels;
    HdPicture(int width, int height, bool deepPixels);
    uint8_t* Row(int y) { return pixels.data() + size_t(y) * size_t(pitch); }
    const uint8_t* Row(int y) const { return pixels.data() + size_t(y) * size_t(pitch); }
};

// 0x010d6570: the rectangle filled with the colour (a dword in 32 bits, its low word in 16), only when it lies inside.
void HdFill(HdPicture& p, uint32_t color, int x, int y, int w, int h);
// 0x010d5110: src's (0, 0, srcW, srcH) scaled into dst's (dx, dy, dw, dh), a 4 x 4 cubic B-spline per pixel.
void HdResample(HdPicture& dst, const HdPicture& src, int srcW, int srcH, int dx, int dy, int dw, int dh);
// 0x010d48a0: the inner pixels convolved with (0, -a, 0; -a, 4a + 1, -a; 0, -a, 0), each channel clamped.
void HdSharpen(HdPicture& p, double amount);
// 0x010d5820: rows y + h - 1 .. y + 1 (not y), columns x .. right moved `shift` pixels left, each vacated pixel `fill`.
void HdShiftLeft(HdPicture& p, int x, int y, int w, int h, int shift, uint32_t fill);

// The bytes HD's B-spline weight function 0x010d5000 returns for x (tested against HD's own on the HD stand).
double HdCubicWeight(double x);

// HD_SOD 0x01039830's frames from SpellScr.def (its group 0, one picture per frame); deep: 32-bit pixels.
std::vector<HdPicture> HdSpellScrollPictures(const res::Def& spellScr, const res::BlendMasks& masks, bool deep);

// The DEF "def.SpScrArt" (type 0x47, 44 x 44, group 0 with a frame per picture) made of the pictures.
std::unique_ptr<res::Def> HdSpellScrollDef(const std::vector<HdPicture>& pictures);

struct Ui;
// The game's "def.SpScrArt": made from the game's SpellScr.def at the first use (HD makes it at start-up; nothing reads
// it before), again when the screen's depth has changed since. Null without SpellScr.def.
const res::Def* HdSpellScrollArt(Ui& ui);

// The DEF's name in HD's resource manager; an IconWidget made with it shows HdSpellScrollArt.
inline constexpr const char* kHdSpellScrollArt = "def.SpScrArt";
inline constexpr int kHdSpellScroll = 1;  // the artifact
inline constexpr int kArtifactPointers = 4;  // the pointer set of artifact.def

// The pointer (0x50cea0 -> HD_SOD 0x01039f30): the frame of def.SpScrArt it shows, a held scroll's spell, when the
// artifacts' set is asked for the scroll; -1: the set's own frame. held: the artifact the window on top holds.
int HdPointerScroll(int set, int frame, int heldId, int heldSpell);

class IconWidget;
// HD's writes into an icon widget: the scroll's picture of the spell, or artifact.def again.
void HdShowSpellScroll(IconWidget* icon, int spell);
void HdHideSpellScroll(IconWidget* icon);

}  // namespace h3::ui
