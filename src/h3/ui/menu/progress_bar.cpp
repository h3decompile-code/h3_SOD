#include "h3/ui/menu/progress_bar.h"

#include "h3/ui/sprite.h"

namespace h3::ui {

namespace {
constexpr int kFirstX = 395, kY = 548, kStep = 18, kMaxSegments = 20, kStripWidth = 358, kStripHeight = 16;
}  // namespace

void DrawProgressCount(Ui& ui, const LoadingProgressBar& bar) {
    if (!bar.dots) return;
    for (int i = 0; i < bar.count; ++i)  // CSprite::Draw GOG 0x47bcf0
        SpriteDraw(*bar.dots, ui.blend, 0, i, 0, 0, int(bar.dots->width), int(bar.dots->height), ui.Screen(),
                   kFirstX + i * kStep, kY, false, false);
}

void IncProgressBar(Ui& ui, LoadingProgressBar& bar, bool update) {
    if (!bar.dots) return;
    ++bar.count;
    if (bar.count > kMaxSegments) bar.count = kMaxSegments;
    DrawProgressCount(ui, bar);
    if (update) ui.wm->UpdateScreen(kFirstX, kY, kStripWidth, kStripHeight);
}

void ShowProgressBar(Ui& ui, LoadingProgressBar& bar) {
    if (!bar.loadBar) {
        bar.loadBar = ui.GetBitmap16("loadbar.pcx");
        bar.dots = ui.GetSprite("loadprog.def");
        bar.count = 0;
    }
    if (bar.loadBar) {
        Bitmap16 src;
        src.Reference(bar.loadBar->width, bar.loadBar->height, bar.loadBar->width * 2,
                      bar.loadBar->pixels.empty() ? nullptr : bar.loadBar->pixels.data());
        src.Draw(0, 0, bar.loadBar->width, bar.loadBar->height, ui.Screen(), 0, 0, false);
        DrawProgressCount(ui, bar);
        ui.wm->UpdateScreen(0, 0, 800, 600);
    }
}

void UnloadProgressBar(Ui& ui, LoadingProgressBar& bar) {
    if (bar.loadBar) ui.Dispose(bar.loadBar);
    if (bar.dots) ui.Dispose(bar.dots);
    bar.count = 0;
    bar.dots = nullptr;
    bar.loadBar = nullptr;
}

}  // namespace h3::ui
