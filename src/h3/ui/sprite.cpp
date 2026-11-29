#include "h3/ui/sprite.h"

namespace h3::ui {

namespace {

res::DefBlit Blit(int sx, int sy, int sw, int sh, Bitmap16& dst, int dx, int dy) {
    res::DefBlit b;
    b.sx = sx;
    b.sy = sy;
    b.sw = sw;
    b.sh = sh;
    b.dst = reinterpret_cast<uint8_t*>(dst.Map(0, 0));
    b.dx = dx;
    b.dy = dy;
    b.dW = dst.Width();
    b.dH = dst.Height();
    b.pitch = dst.Pitch();
    return b;
}

}  // namespace

int SpriteFrames(const res::Def& d, int seq) {
    if (seq < 0 || seq >= static_cast<int>(d.groups.size()) || !d.groups[seq].active) return 0;
    return static_cast<int>(d.groups[seq].frames.size());
}

const res::DefFrame* SpriteFrame(const res::Def& d, int seq, int frame) {
    if (frame < 0 || frame >= SpriteFrames(d, seq)) return nullptr;
    return d.groups[seq].frames[frame];
}

// CSprite::Draw GOG 0x47bcf0.
void SpriteDraw(const res::Def& d, const res::BlendMasks& m, int seq, int frame, int sx, int sy, int sw, int sh,
                Bitmap16& dst, int dx, int dy, bool hflip, bool tblit) {
    if (const res::DefFrame* f = SpriteFrame(d, seq, frame))
        res::DefDrawToPcx16(*f, Blit(sx, sy, sw, sh, dst, dx, dy), d.pal16, m, hflip, tblit);
}

// CSprite::DrawInterface GOG 0x47bf00: sequence 0 through CSpriteFrame::Draw with tblit.
void SpriteDrawInterface(const res::Def& d, const res::BlendMasks& m, int frame, int sx, int sy, int sw, int sh,
                         Bitmap16& dst, int dx, int dy, bool hflip) {
    SpriteDraw(d, m, 0, frame, sx, sy, sw, sh, dst, dx, dy, hflip, true);
}

// CSprite::DrawCreature GOG 0x47bd60.
void SpriteDrawCreature(const res::Def& d, const res::BlendMasks& m, int seq, int frame, int sx, int sy, int sw, int sh,
                        Bitmap16& dst, int dx, int dy, bool hflip, uint16_t outColor) {
    if (const res::DefFrame* f = SpriteFrame(d, seq, frame))
        res::DefDrawSpecial(*f, Blit(sx, sy, sw, sh, dst, dx, dy), d.pal16, m, hflip, outColor, false);
}

// CSprite::DrawAdvObj GOG 0x47bdc0: sequence 0, DrawAdvObjImpl with colour 0.
void SpriteDrawAdvObj(const res::Def& d, const res::BlendMasks& m, int frame, int sx, int sy, int sw, int sh,
                      Bitmap16& dst, int dx, int dy, bool hflip) {
    if (const res::DefFrame* f = SpriteFrame(d, 0, frame))
        res::DefDraw3(*f, Blit(sx, sy, sw, sh, dst, dx, dy), d.pal16, m, hflip, 0);
}

// CSprite::DrawHero GOG 0x47c080.
void SpriteDrawHero(const res::Def& d, const res::BlendMasks& m, int seq, int frame, int sx, int sy, int sw, int sh,
                    Bitmap16& dst, int dx, int dy, bool hflip) {
    if (const res::DefFrame* f = SpriteFrame(d, seq, frame))
        res::DefDraw3(*f, Blit(sx, sy, sw, sh, dst, dx, dy), d.pal16, m, hflip, 0);
}

// CSprite::DrawTile GOG 0x47bf50.
void SpriteDrawTile(const res::Def& d, const res::BlendMasks& m, int frame, int sx, int sy, int sw, int sh,
                    Bitmap16& dst, int dx, int dy, bool hflip, bool vflip) {
    if (const res::DefFrame* f = SpriteFrame(d, 0, frame))
        res::DefDraw02(*f, Blit(sx, sy, sw, sh, dst, dx, dy), d.pal16, m, hflip, vflip);
}

// CSprite::DrawPointer GOG 0x47beb0: sequence 0, the whole frame through CSpriteFrame::Draw with tblit.
void SpriteDrawPointer(const res::Def& d, const res::BlendMasks& m, int frame, Bitmap16& dst, int dx, int dy, bool hflip) {
    if (const res::DefFrame* f = SpriteFrame(d, 0, frame))
        res::DefDrawToPcx16(*f, Blit(0, 0, f->fullW, f->fullH, dst, dx, dy), d.pal16, m, hflip, true);
}

// CSprite::SetPalette GOG 0x47bb80 (TPalette16::TPalette16(colours) GOG 0x5226a0: a copy).
void SpriteSetPalette(res::Def& d, const res::Palette16& colors) { d.pal16 = colors; }

// CSprite::ResetPalette GOG 0x47bc00: TPalette16(TPalette24(p24)) (TPalette16::TPalette16(p24) GOG 0x522810) set as the
// palette.
void SpriteResetPalette(res::Def& d, const res::PixelFormat& f) { SpriteSetPalette(d, res::PaletteFromMasks(d.pal888, f)); }

// CSprite::ColorCycle GOG 0x47bcd0.
void SpriteColorCycle(res::Def& d, int begin, int end, int step) { res::CyclePalette16(d.pal16, begin, end, step); }

// Bitmap816::SetPalette(colors) GOG 0x44fe40.
void Pcx8SetPalette(res::Pcx8& p, const res::Palette16& colors) { p.pal16 = colors; }

// Bitmap816::ResetPalette GOG 0x44fe80: TPalette16(GetPalette24()) by the masks, then SetPalette.
bool Pcx8ResetPalette(res::Pcx8Resource& p, const res::PixelFormat& f) {
    if (p.pal888Undefined) return false;
    Pcx8SetPalette(p.pcx, res::PaletteFromMasks(p.pcx.pal888, f));
    return true;
}

// Bitmap816::Draw GOG 0x44fdb0 onto a Bitmap16Bit: Bitmap816::Draw GOG 0x44fc70 with its buffer.
void DrawPcx8(const res::Pcx8& p, int sx, int sy, int sw, int sh, Bitmap16& dst, int dx, int dy, bool tblit) {
    res::DrawPcx8To16(p, sx, sy, sw, sh, dst.Map(0, 0), dx, dy, dst.Width(), dst.Height(), dst.Pitch(), tblit);
}

}  // namespace h3::ui
