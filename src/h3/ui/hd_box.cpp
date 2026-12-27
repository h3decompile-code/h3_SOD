#include "h3/ui/hd_box.h"

#include <algorithm>

#include "h3/ui/sprite.h"

namespace h3::ui {

namespace {
constexpr int kMostPlayers = 9;  // HD takes the colour 0..9
// dialgbox.def's frames.
enum EdgeFrame : int {
    kTopLeft = 0, kTopRight = 1, kBottomLeft = 2, kBottomRight = 3, kLeft = 4, kRight = 5, kTop = 6, kBottom = 7,
    kBarBottomLeft = 8, kBarBottomRight = 9, kBarBottom = 10
};

void Colour(res::Def* edge, const Ui& u, int player) {
    if (!edge) return;
    const int colour = std::clamp(player, 0, kMostPlayers);
    SetPlayerPaletteColors(edge->pal16, *u.playerPalette, colour);
    SetPlayerPaletteColors(edge->pal888, *u.playerPalette24, colour);
}
}  // namespace

HdBox::HdBox(Ui& u, int x0, int y0, int w, int h, int id0, int player, bool bottomBar)
    : Border(u, x0, y0, w, h, id0, 0x800), bottomBar_(bottomBar) {
    back_ = u.GetBitmap816("DiBoxBck.pcx");
    edge_ = u.GetSprite("dialgbox.def");
    Colour(edge_, u, player);
}

HdBox::HdBox(Ui& u, int x0, int y0, int w, int h, int id0) : Border(u, x0, y0, w, h, id0, 0x800), bottomBar_(false) {
    back_ = u.GetBitmap816("DlgBluBk.pcx");
    edge_ = u.GetSprite("DlgBluBo.def");
}

HdBox::~HdBox() {
    ui.Dispose(back_);
    ui.Dispose(edge_);
}

void HdBox::Draw() const { Paint(ui.Screen(), ui, back_, edge_, ScreenX(), ScreenY(), width, height, bottomBar_); }

void HdBox::DrawOn(Bitmap16& to, Ui& ui, int left, int top, int w, int h, int player, bool bottomBar) {
    res::Pcx8Resource* back = ui.GetBitmap816("DiBoxBck.pcx");
    res::Def* edge = ui.GetSprite("dialgbox.def");
    Colour(edge, ui, player);
    Paint(to, ui, back, edge, left, top, w, h, bottomBar);
    ui.Dispose(back);
    ui.Dispose(edge);
}

void HdBox::EdgesOn(Bitmap16& to, Ui& ui, int left, int top, int w, int h, int player) {
    res::Def* edge = ui.GetSprite("dialgbox.def");
    if (!edge) return;
    Colour(edge, ui, player);
    PaintEdges(to, ui, *edge, left, top, w, h, false);
    ui.Dispose(edge);
}

void HdBox::Paint(Bitmap16& screen, const Ui& ui, const res::Pcx8Resource* back, const res::Def* sprite, int left, int top,
                  int width, int height, bool bottomBar) {
    if (!back || !sprite) return;
    const int tileW = back->pcx.width, tileH = back->pcx.height;
    for (int y = 0; y < height; y += tileH)
        for (int x = 0; x < width; x += tileW)
            DrawPcx8(back->pcx, 0, 0, std::min(tileW, width - x), std::min(tileH, height - y), screen, left + x, top + y,
                     false);
    PaintEdges(screen, ui, *sprite, left, top, width, height, bottomBar);
}

void HdBox::PaintEdges(Bitmap16& screen, const Ui& ui, const res::Def& sprite, int left, int top, int width, int height,
                       bool bottomBar) {
    const int cellW = int(sprite.width), cellH = int(sprite.height);
    auto edge = [&](EdgeFrame frame, int x, int y) {
        SpriteDraw(sprite, ui.blend, 0, frame, 0, 0, cellW, cellH, screen, left + x, top + y, false, true);
    };
    for (int x = width - 2 * cellW; x > 0; x -= cellW) {
        edge(kTop, x, 0);
        edge(bottomBar ? kBarBottom : kBottom, x, height - cellH);
    }
    for (int y = height - 2 * cellH; y > 0; y -= cellH) {
        edge(kLeft, 0, y);
        edge(kRight, width - cellW, y);
    }
    edge(kTopLeft, 0, 0);
    edge(kTopRight, width - cellW, 0);
    edge(bottomBar ? kBarBottomLeft : kBottomLeft, 0, height - cellH);
    edge(bottomBar ? kBarBottomRight : kBottomRight, width - cellW, height - cellH);
}

}  // namespace h3::ui
