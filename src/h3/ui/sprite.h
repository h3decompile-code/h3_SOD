#pragma once
// CSprite's drawing entry points (homm3-decomp csprite.h/.cpp, GOG 0x47bcf0..0x47c0c0) over the ported DEF decoders
// (h3/res/def.h): each picks the sequence's frame and passes the sprite's 16-bit palette.
//   Draw (seq, tblit)        -> CSpriteFrame::Draw 0x47c570 = DefDrawToPcx16 (tblit: runs are skipped)
//   DrawInterface            -> sequence 0, Draw with tblit
//   DrawCreature / CombatHero-> DrawCreatureImpl 0x47c9e0 = DefDrawSpecial (outline colour; combat heroes 0)
//   DrawAdvObj               -> sequence 0, DrawAdvObjImpl 0x47d0a0 = DefDraw3 (colour 0)
//   DrawHero                 -> DefDraw3 with the sequence (colour 0)
//   DrawTile                 -> sequence 0, DrawTile 0x47dd40 = DefDraw02
//   DrawPointer              -> sequence 0, the whole frame through Draw with tblit
// A frame index past the sequence's frames is a null frame in the original (a crash); here nothing is drawn.
#include <cstdint>

#include "h3/res/def.h"
#include "h3/res/loader.h"
#include "h3/ui/bitmap16.h"

namespace h3::ui {

enum SpriteType : int {
    kSpriteSprite = 0x40,
    kSpriteCreature = 0x42,
    kSpriteAdvObject = 0x43,
    kSpriteHero = 0x44,
    kSpriteTileset = 0x45,
    kSpritePointer = 0x46,
    kSpriteInterface = 0x47,
    kSpriteCombatHero = 0x49,
};

// CSprite::GetNumFrames: 0 for a sequence the sprite does not have.
int SpriteFrames(const res::Def& d, int seq);
const res::DefFrame* SpriteFrame(const res::Def& d, int seq, int frame);

// The decoders' arguments for the source rectangle drawn at (dx, dy) of a surface, in its format.
res::DefBlit BlitTo(Bitmap16& dst, int sx, int sy, int sw, int sh, int dx, int dy);

void SpriteDraw(const res::Def& d, const res::BlendMasks& m, int seq, int frame, int sx, int sy, int sw, int sh,
                Bitmap16& dst, int dx, int dy, bool hflip, bool tblit);
void SpriteDrawInterface(const res::Def& d, const res::BlendMasks& m, int frame, int sx, int sy, int sw, int sh,
                         Bitmap16& dst, int dx, int dy, bool hflip);
void SpriteDrawCreature(const res::Def& d, const res::BlendMasks& m, int seq, int frame, int sx, int sy, int sw, int sh,
                        Bitmap16& dst, int dx, int dy, bool hflip, uint16_t outColor);
void SpriteDrawAdvObj(const res::Def& d, const res::BlendMasks& m, int frame, int sx, int sy, int sw, int sh,
                      Bitmap16& dst, int dx, int dy, bool hflip);
void SpriteDrawHero(const res::Def& d, const res::BlendMasks& m, int seq, int frame, int sx, int sy, int sw, int sh,
                    Bitmap16& dst, int dx, int dy, bool hflip);
void SpriteDrawTile(const res::Def& d, const res::BlendMasks& m, int frame, int sx, int sy, int sw, int sh,
                    Bitmap16& dst, int dx, int dy, bool hflip, bool vflip);
void SpriteDrawPointer(const res::Def& d, const res::BlendMasks& m, int frame, Bitmap16& dst, int dx, int dy, bool hflip);

// CSprite::GetPalette GOG 0x47bcc0: the sprite's 16-bit palette.
inline res::Palette16& SpritePalette(res::Def& d) { return d.pal16; }
// CSprite::SetPalette GOG 0x47bb80: the 16-bit palette replaced by a copy of colours.
void SpriteSetPalette(res::Def& d, const res::Palette16& colors);
// CSprite::ResetPalette GOG 0x47bc00: the 16-bit palette made again from the 888 one by the masks.
void SpriteResetPalette(res::Def& d, const res::PixelFormat& f);
// CSprite::ColorCycle GOG 0x47bcd0: TPalette16::Cycle on the sprite's palette.
void SpriteColorCycle(res::Def& d, int begin, int end, int step);
// Bitmap816::SetPalette(colors) GOG 0x44fe40 and Bitmap816::ResetPalette GOG 0x44fe80 (by the masks). ResetPalette
// returns false for a bitmap from a disk file: its 888 palette was never set (not reproduced).
void Pcx8SetPalette(res::Pcx8& p, const res::Palette16& colors);
bool Pcx8ResetPalette(res::Pcx8Resource& p, const res::PixelFormat& f);

// Bitmap816::Draw 0x44fc70 (h3/res/pcx.h DrawPcx8To16) onto a surface.
void DrawPcx8(const res::Pcx8& p, int sx, int sy, int sw, int sh, Bitmap16& dst, int dx, int dy, bool tblit);

// Bitmap16Bit::Draw(0, 0, w, h, dst, dx, dy, false) GOG 0x44e2b0 of a 24-bit picture's resource: its 16-bit pixels, on a
// 32-bit surface the 32-bit ones.
void DrawPcx16(const res::Pcx16Resource& p, int w, int h, Bitmap16& dst, int dx, int dy);

// Not the original's: a picture drawn larger than it is, for the screens laid out past 800x600. Its columns (rows)
// outside the band keep their place at the two ends, the band [from, to) between them is repeated.
struct PcxBand {
    int from = 0, to = 0;
};
void DrawPcx8Stretched(const res::Pcx8& p, PcxBand columns, PcxBand rows, int width, int height, Bitmap16& dst, int dx,
                       int dy, bool tblit);

}  // namespace h3::ui
