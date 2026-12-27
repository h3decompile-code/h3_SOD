#include "h3/ui/hd_pictures.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "h3/mod/options.h"
#include "h3/res/overlay.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/sprite.h"

namespace h3::ui {

namespace {
using Picture = std::unique_ptr<res::Pcx8Resource>;

// HD's 8-bit picture calls: create 0x010d6770, fill 0x010d72e0 / 0x010d7340, blit 0x010d6c10, palette 0x010d6bd0.
class Canvas {
public:
    Canvas(const char* name, int w, int h, const res::Pcx8& palette) : res_(std::make_unique<res::Pcx8Resource>(name, 0)) {
        res::Pcx8& p = res_->pcx;
        p.name = res_->Name();
        p.width = w;
        p.height = h;
        constexpr int kAlign = 4;
        p.scanline = (w + kAlign - 1) / kAlign * kAlign;
        p.bufSize = uint32_t(p.scanline) * uint32_t(h);
        p.pixels.assign(p.bufSize, 0);
        p.pal888 = palette.pal888;
        p.pal16 = palette.pal16;
    }
    int W() const { return res_->pcx.width; }
    int H() const { return res_->pcx.height; }
    void Fill(uint8_t v, int x, int y, int w, int h) {
        for (int row = std::max(y, 0); row < std::min(y + h, H()); ++row)
            std::fill_n(Row(row) + x, std::min(w, W() - x), v);
    }
    // Clipped by the canvas; the piece's index 0 is transparent.
    void Blit(const res::Pcx8& p, int x, int y) {
        for (int row = std::max(0, -y); row < std::min(p.height, H() - y); ++row) {
            const uint8_t* s = p.pixels.data() + size_t(row) * size_t(p.scanline);
            uint8_t* d = Row(y + row);
            for (int col = std::max(0, -x); col < std::min(p.width, W() - x); ++col)
                if (s[col]) d[x + col] = s[col];
        }
    }
    // The piece repeated from `from` until its end reaches `to` (at least once; the last one is not cut).
    void Across(const res::Pcx8& p, int from, int to, int y) {
        for (int x = from;; x += p.width) {
            Blit(p, x, y);
            if (x + p.width >= to) return;
        }
    }
    void Down(const res::Pcx8& p, int x, int from, int to) {
        for (int y = from;; y += p.height) {
            Blit(p, x, y);
            if (y + p.height >= to) return;
        }
    }
    Picture Take() { return std::move(res_); }

private:
    uint8_t* Row(int y) { return res_->pcx.pixels.data() + size_t(y) * size_t(res_->pcx.scanline); }
    Picture res_;
};

// The pieces of one call, all or nothing.
class Pieces {
public:
    explicit Pieces(const res::LooseFiles& files) : files_(files) {}
    // Never null: a missing one gives an empty picture and clears Ok().
    const res::Pcx8& Get(const char* name) {
        kept_.push_back(Load(name));
        return kept_.back()->pcx;
    }
    Picture Load(const char* name) {
        const std::string* path = files_.Find(name);
        Picture p = path ? res::LoadBmp8(*path, name) : nullptr;
        if (!p || p->pcx.width < 1 || p->pcx.height < 1) {
            ok_ = false;
            p = std::make_unique<res::Pcx8Resource>(name, 0);
            p->pcx.width = p->pcx.height = 1;  // so that the repeated drawing ends; the result is thrown away
            p->pcx.scanline = 1;
            p->pcx.pixels.assign(1, 0);
        }
        return p;
    }
    bool Ok() const { return ok_; }

private:
    const res::LooseFiles files_;
    std::vector<Picture> kept_;
    bool ok_ = true;
};

Picture MakeAdvMap(Pieces& f, const ScreenLayout& l, bool longLists) {
    const res::Pcx8& fill = f.Get("advmap_fill.bmp");
    const res::Pcx8& date = f.Get(l.WideDate() ? "advmap_date2.bmp" : "advmap_date.bmp");
    const res::Pcx8& lu = f.Get("advmap_lu.bmp");
    const res::Pcx8& ru = f.Get(longLists ? "advmap_ru_v2.bmp" : "advmap_ru.bmp");  // the lists' panel
    const res::Pcx8& ld = f.Get("advmap_ld.bmp");
    const res::Pcx8& rd = f.Get("advmap_rd.bmp");
    const res::Pcx8& u = f.Get("advmap_u.bmp");
    const res::Pcx8& d = f.Get("advmap_d.bmp");
    const res::Pcx8& left = f.Get("advmap_l.bmp");
    const res::Pcx8& r = f.Get("advmap_r.bmp");
    const res::Pcx8& rr = f.Get("advmap_rr.bmp");
    constexpr int kUnderIndex = 0xdf;  // where no piece lies (under the map)
    constexpr int kBarEnd = 0xc6, kPanelLeft = 200, kCornerLeft = 0xc1;  // from the right edge
    Canvas c("AdvMap.pcx", l.w, l.h, ru);
    c.Fill(kUnderIndex, 0, 0, l.w, l.h);
    c.Blit(lu, 0, 0);
    c.Across(u, lu.width, l.w - ru.width, 0);
    c.Down(left, 0, lu.height, l.h - ld.height);
    c.Across(fill, 0, l.w - kBarEnd, l.h - d.height);
    c.Across(d, ld.width, l.w - date.width, l.h - d.height);
    c.Down(fill, l.w - date.width, ru.height, l.h);
    c.Down(rr, l.w - rr.width, ru.height, l.h);
    c.Down(r, l.w - kPanelLeft, ru.height, l.h);
    c.Blit(ru, l.w - ru.width, 0);
    c.Blit(ld, 0, l.h - ld.height);
    c.Blit(date, l.w - date.width, l.h - date.height);
    c.Blit(rd, l.w - kCornerLeft - rd.width, l.h - rd.height);
    return c.Take();
}

// 0x0101ea70: without its right end (and with it 50 pixels shorter) where the date has its wide place.
Picture MakeResourceBar(Pieces& f, const char* name, int width, bool wideDate) {
    constexpr int kEndWidth = 0x32;
    const res::Pcx8& l = f.Get("aresbar2_l.bmp");
    const res::Pcx8& r = f.Get("aresbar2_r.bmp");
    const res::Pcx8& m = f.Get("aresbar2_m.bmp");
    Canvas c(name, wideDate ? width - kEndWidth : width, l.height, l);
    c.Blit(l, 0, 0);
    c.Across(m, l.width, c.W(), 0);
    if (!wideDate) c.Blit(r, c.W() - r.width, 0);
    return c.Take();
}

Picture MakeRollover(Pieces& f, int width) {
    const res::Pcx8& b = f.Get("adrollvr_b.bmp");
    Canvas c("AdRollvr.pcx", width, b.height, b);
    c.Across(b, 0, width, 0);
    return c.Take();
}
}  // namespace

std::unique_ptr<HdPictures> HdPictures::Make(res::ResourceContext& ctx, const ScreenLayout& layout) {
    if (!mod::Current().hd.commonFiles || !ctx.overlay || !ctx.cache) return nullptr;
    constexpr int kBarWidth = 0x31a, kRolloverWidth = 0x252;  // aresbar.pcx, AdRollvr.pcx
    constexpr int kBarEnd = 0x32;
    Pieces f(res::LooseFilesOf(ctx));
    const bool longLists = layout.h >= AdvLists::kMinHeight, wideDate = layout.WideDate();
    std::vector<Picture> game;
    game.push_back(MakeAdvMap(f, layout, longLists));
    game.push_back(MakeResourceBar(f, "hd_aresb.pcx", layout.dx + kBarWidth, wideDate));
    game.push_back(MakeResourceBar(f, "aresbar.pcx", wideDate ? kBarWidth + kBarEnd : kBarWidth, wideDate));
    game.push_back(MakeRollover(f, layout.dx + kRolloverWidth));

    auto hd = std::make_unique<HdPictures>();
    Border& b = hd->border_;
    b.lu = f.Load("hd_fr_lu.bmp"), b.u = f.Load("hd_fr_u.bmp"), b.ru = f.Load("hd_fr_ru.bmp");
    b.l = f.Load("hd_fr_l.bmp"), b.r = f.Load("hd_fr_r.bmp");
    b.ld = f.Load("hd_fr_ld.bmp"), b.d = f.Load("hd_fr_d.bmp"), b.rd = f.Load("hd_fr_rd.bmp");
    // On a screen with no room for a border HD takes the game's dialog background.
    const bool room = RoomForBorders(layout);
    res::Pcx8Resource* dialogBack = room ? nullptr : res::LoadPcx8(ctx, "DiBoxBck.PCX");
    if (!room && !dialogBack) return nullptr;
    const res::Pcx8& back = room ? f.Get("hd_fr_f.bmp") : dialogBack->pcx;
    const int w = layout.w, h = layout.h;
    Canvas c("hd_frame.pcx", w, h, back);
    for (int y = 0; y < h; y += back.height) c.Across(back, 0, w, y);
    const auto lu = [&]() -> const res::Pcx8& { return b.lu->pcx; };
    if (room) {  // along the screen's edges
        c.Blit(lu(), 0, 0);
        c.Across(b.u->pcx, lu().width, w, 0);
        c.Down(b.l->pcx, 0, lu().height, h);
        c.Blit(b.ru->pcx, w - b.ru->pcx.width, 0);
        c.Blit(b.ld->pcx, 0, h - b.ld->pcx.height);
        c.Across(b.d->pcx, b.ld->pcx.width, w, h - b.u->pcx.height);
        c.Down(b.r->pcx, w - b.r->pcx.width, b.ru->pcx.height, h);
        c.Blit(b.rd->pcx, w - b.rd->pcx.width, h - b.rd->pcx.height);
    }
    // around the 800x600 middle
    const int x0 = layout.centerX, y0 = layout.centerY, x1 = x0 + ScreenLayout::kBaseW, y1 = y0 + ScreenLayout::kBaseH;
    c.Blit(lu(), x0 - lu().width, y0 - lu().height);
    c.Across(b.u->pcx, x0, x1, y0 - b.u->pcx.height);
    c.Down(b.l->pcx, x0 - b.l->pcx.width, y0, y1);
    c.Blit(b.ru->pcx, x1, y0 - b.ru->pcx.height);
    c.Blit(b.ld->pcx, x0 - b.ld->pcx.width, y1);
    c.Across(b.d->pcx, x0, x1, y1);
    c.Down(b.r->pcx, x1, y0, y1);
    c.Blit(b.rd->pcx, x1, y1);
    c.Fill(0, x0, y0, ScreenLayout::kBaseW, ScreenLayout::kBaseH);
    hd->frame_ = c.Take();
    if (dialogBack) ctx.cache->Release(dialogBack);
    if (!f.Ok()) return nullptr;
    {  // optional: HD stops at a missing one (int3 in 0x0101db50); ours keeps radar.def's frame
        Pieces radar(res::LooseFilesOf(ctx));
        Picture h = radar.Load("radar_h.bmp"), v = radar.Load("radar_v.bmp");
        if (radar.Ok()) {
            constexpr int kFrame = 0x120;  // 0x010d6770(name, 0x120, 0x120), radar_h's palette (0x010d6bd0)
            hd->radarFrame_ = Canvas("radar frame", kFrame, kFrame, h->pcx).Take();
            hd->radarH_ = std::move(h), hd->radarV_ = std::move(v);
        }
    }

    for (Picture& p : game) {  // held until ~HdPictures
        if (ctx.cache->Find(p->Name()) || !ctx.cache->Add(p.get())) continue;
        hd->cached_.push_back(p.get());
        p.release()->AddRef();
    }
    mod::NoteChange("HD.SoD: the pictures of its high resolutions");
    SetLongLists(longLists);
    SetHdLayout(true);
    hd->ctx_ = &ctx;
    return hd;
}

HdPictures::~HdPictures() {
    for (res::Pcx8Resource* p : cached_) ctx_->cache->Release(p);
    if (ctx_) SetLongLists(false), SetHdLayout(false);
}

namespace {
// HD_SOD 0x010d6dd0 (thiscall on the target): the source's (max(-x, 0), max(-y, 0)) corner, w x h, cut by the
// target's size only, at (x, y); the source's index 0 is skipped.
void CopyOpaque(res::Pcx8& dst, const res::Pcx8& src, int x, int y, int w, int h) {
    const int sx = std::max(-x, 0), sy = std::max(-y, 0), dx = std::max(x, 0), dy = std::max(y, 0);
    const int cw = std::min(dst.width - dx, w - sx), ch = std::min(dst.height - dy, h - sy);
    for (int row = 0; row < ch; ++row)
        for (int col = 0; col < cw; ++col) {
            const size_t from = size_t(sy + row) * size_t(src.scanline) + size_t(sx + col);
            const uint8_t c = from < src.pixels.size() ? src.pixels[from] : 0;
            if (c) dst.pixels[size_t(dy + row) * size_t(dst.scanline) + size_t(dx + col)] = c;
        }
}
}  // namespace

void HdPictures::DrawRadarFrame(Bitmap16& dst, int frameW, int frameH, int srcX, int srcY, int w, int h, int x,
                                int y) const {
    if (!radarFrame_) return;
    res::Pcx8& f = radarFrame_->pcx;
    std::fill(f.pixels.begin(), f.pixels.end(), uint8_t(0));  // 0x010d72e0(0)
    constexpr int kMax = 0x201;
    if (frameW < kMax && frameH < kMax) {
        CopyOpaque(f, radarH_->pcx, 0, 0, frameW, 1);
        CopyOpaque(f, radarV_->pcx, 0, 0, 1, frameH);
        CopyOpaque(f, radarH_->pcx, 0, frameH - 1, frameW, 1);
        CopyOpaque(f, radarV_->pcx, frameW - 1, 0, 1, frameH);
    }
    DrawPcx8(f, srcX, srcY, w, h, dst, x, y, true);  // Bitmap816::Draw ENG 0x44fa80
}

// 0x010cce70: a picture 4 pixels larger on each side; its corners over its sides.
void HdPictures::DrawBorder(Bitmap16& dst, int x, int y, int w, int h) const {
    auto draw = [&dst](const Picture& p, int width, int height, int dx, int dy) {
        DrawPcx8(p->pcx, 0, 0, std::min(width, int(p->pcx.width)), std::min(height, int(p->pcx.height)), dst, dx, dy, true);
    };
    for (int at = 0; at < w; at += border_.u->pcx.width) {
        draw(border_.u, w - at, kBorder, x + at, y - kBorder);
        draw(border_.d, w - at, kBorder, x + at, y + h);
    }
    for (int at = 0; at < h; at += border_.l->pcx.height) {
        draw(border_.l, kBorder, h - at, x - kBorder, y + at);
        draw(border_.r, kBorder, h - at, x + w, y + at);
    }
    draw(border_.lu, kBorder, kBorder, x - kBorder, y - kBorder);
    draw(border_.ru, kBorder, kBorder, x + w, y - kBorder);
    draw(border_.ld, kBorder, kBorder, x - kBorder, y + h);
    draw(border_.rd, kBorder, kBorder, x + w, y + h);
}

}  // namespace h3::ui
