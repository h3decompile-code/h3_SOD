#include "h3/ui/sprite.h"

#include <algorithm>
#include <vector>

namespace h3::ui {

res::DefBlit BlitTo(Bitmap16& dst, int sx, int sy, int sw, int sh, int dx, int dy) {
    res::DefBlit b;
    b.sx = sx;
    b.sy = sy;
    b.sw = sw;
    b.sh = sh;
    b.dst = dst.Bytes(0, 0);
    b.dx = dx;
    b.dy = dy;
    b.dW = dst.Width();
    b.dH = dst.Height();
    b.pitch = dst.Pitch();
    b.deep = dst.Deep();
    return b;
}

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
    const res::DefFrame* f = SpriteFrame(d, seq, frame);
    if (!f) return;
    if (!f->bitmap.empty()) {
        // HD.UI.Ext.SpellScroll's HiHook on CSpriteFrame::Draw ENG 0x47be90 (HD_SOD 0x01039b90): a frame of type 0x12
        // is drawn by Bitmap16Bit::Draw(sx, sy, sw, sh, dst, dx, dy, dw, dh, pitch, 3); the mirror and tblit unused.
        Bitmap16 picture;
        picture.ReferenceBytes(f->fullW, f->fullH, f->bitmapPitch, const_cast<uint8_t*>(f->bitmap.data()),
                               f->bitmapDeep);
        constexpr uint16_t kHdPictureKey = 3;  // the colour HD's pictures leave out
        picture.DrawKey(sx, sy, sw, sh, dst, dx, dy, kHdPictureKey);
        return;
    }
    res::DefDrawToPcx16(*f, BlitTo(dst, sx, sy, sw, sh, dx, dy), d.pal16, m, hflip, tblit);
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
        res::DefDrawSpecial(*f, BlitTo(dst, sx, sy, sw, sh, dx, dy), d.pal16, m, hflip, outColor, false);
}

// CSprite::DrawAdvObj GOG 0x47bdc0: sequence 0, DrawAdvObjImpl with colour 0.
void SpriteDrawAdvObj(const res::Def& d, const res::BlendMasks& m, int frame, int sx, int sy, int sw, int sh,
                      Bitmap16& dst, int dx, int dy, bool hflip) {
    if (const res::DefFrame* f = SpriteFrame(d, 0, frame))
        res::DefDraw3(*f, BlitTo(dst, sx, sy, sw, sh, dx, dy), d.pal16, m, hflip, 0);
}

// CSprite::DrawHero GOG 0x47c080.
void SpriteDrawHero(const res::Def& d, const res::BlendMasks& m, int seq, int frame, int sx, int sy, int sw, int sh,
                    Bitmap16& dst, int dx, int dy, bool hflip) {
    if (const res::DefFrame* f = SpriteFrame(d, seq, frame))
        res::DefDraw3(*f, BlitTo(dst, sx, sy, sw, sh, dx, dy), d.pal16, m, hflip, 0);
}

// CSprite::DrawTile GOG 0x47bf50.
void SpriteDrawTile(const res::Def& d, const res::BlendMasks& m, int frame, int sx, int sy, int sw, int sh,
                    Bitmap16& dst, int dx, int dy, bool hflip, bool vflip) {
    if (const res::DefFrame* f = SpriteFrame(d, 0, frame))
        res::DefDraw02(*f, BlitTo(dst, sx, sy, sw, sh, dx, dy), d.pal16, m, hflip, vflip);
}

// CSprite::DrawPointer GOG 0x47beb0: sequence 0, the whole frame through CSpriteFrame::Draw with tblit.
void SpriteDrawPointer(const res::Def& d, const res::BlendMasks& m, int frame, Bitmap16& dst, int dx, int dy, bool hflip) {
    const res::DefFrame* f = SpriteFrame(d, 0, frame);
    if (!f) return;
    // A held spell scroll's frame is a picture (SpriteDraw): the frame's width and height (+0x28, +0x2c) are the
    // picture's height and row size there, so HD draws the pointer without the picture's last column. (Its rows go on
    // past the picture's end into whatever stands there; ours end with the picture.)
    SpriteDraw(d, m, 0, frame, 0, 0, f->bitmap.empty() ? f->fullW : f->fullH, f->fullH, dst, dx, dy, hflip, true);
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
    res::DrawPcx8(p, sx, sy, sw, sh, dst.Target(), dx, dy, tblit);
}

void DrawPcx16(const res::Pcx16Resource& p, int w, int h, Bitmap16& dst, int dx, int dy) {
    if (p.pixels.empty()) return;
    const bool deep = dst.Deep() && !p.deep.empty();
    const void* pixels = deep ? static_cast<const void*>(p.deep.data()) : p.pixels.data();
    Bitmap16 src;
    src.ReferenceBytes(p.width, p.height, p.width * int(deep ? sizeof(uint32_t) : sizeof(uint16_t)),
                       static_cast<uint8_t*>(const_cast<void*>(pixels)), deep);  // only read
    src.Draw(0, 0, w, h, dst, dx, dy, false);
}

namespace {
struct PcxRun {
    int from = 0, length = 0, to = 0;  // in the picture, its length, in the target
};
std::vector<PcxRun> PcxRuns(PcxBand band, int size, int target) {
    std::vector<PcxRun> runs;
    const int tail = size - band.to, end = target - tail;
    if (band.to <= band.from || end < band.from) return {{0, std::min(size, target), 0}};
    if (band.from > 0) runs.push_back({0, band.from, 0});
    for (int at = band.from; at < end; at += band.to - band.from)
        runs.push_back({band.from, std::min(band.to - band.from, end - at), at});
    if (tail > 0) runs.push_back({band.to, tail, end});
    return runs;
}
}  // namespace

void DrawPcx8Stretched(const res::Pcx8& p, PcxBand columns, PcxBand rows, int width, int height, Bitmap16& dst, int dx,
                       int dy, bool tblit) {
    const std::vector<PcxRun> across = PcxRuns(columns, int(p.width), width);
    for (const PcxRun& r : PcxRuns(rows, int(p.height), height))
        for (const PcxRun& c : across) DrawPcx8(p, c.from, r.from, c.length, r.length, dst, dx + c.to, dy + r.to, tblit);
}

}  // namespace h3::ui
