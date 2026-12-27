#include "h3/ui/menu/progress_bar.h"

#include "h3/mod/options.h"
#include "h3/ui/sprite.h"

namespace h3::ui {

namespace {
const ProgressStripPlace& StripPlace() { return kProgressStripPlaces[mod::Current().superRus]; }
constexpr int kStep = 18, kMaxSegments = 20, kStripWidth = 358, kStripHeight = 16;
}  // namespace

void DrawProgressCount(Ui& ui, const LoadingProgressBar& bar) {
    if (!bar.dots) return;
    for (int i = 0; i < bar.count; ++i)  // CSprite::Draw GOG 0x47bcf0
        SpriteDraw(*bar.dots, ui.blend, 0, i, 0, 0, int(bar.dots->width), int(bar.dots->height), ui.Screen(),
                   StripPlace().x + i * kStep, StripPlace().y, false, false);
}

void IncProgressBar(Ui& ui, LoadingProgressBar& bar, bool update) {
    if (!bar.dots) return;
    const WindowManager::CentredScope centred(*ui.wm);
    ++bar.count;
    if (bar.count > kMaxSegments) bar.count = kMaxSegments;
    DrawProgressCount(ui, bar);
    if (update) ui.wm->UpdateScreen(StripPlace().x, StripPlace().y, kStripWidth, kStripHeight);
}

void ShowProgressBar(Ui& ui, LoadingProgressBar& bar, bool frame) {
    const WindowManager::CentredScope centred(*ui.wm);
    if (!bar.loadBar) {
        bar.loadBar = ui.GetBitmap16("loadbar.pcx");
        bar.dots = ui.GetSprite("loadprog.def");
        bar.count = 0;
    }
    if (bar.loadBar) {
        DrawPcx16(*bar.loadBar, bar.loadBar->width, bar.loadBar->height, ui.Screen(), 0, 0);
        DrawProgressCount(ui, bar);
        ui.wm->UpdateScreen(0, 0, 800, 600);
    }
    if (frame) ui.wm->HdFrame(false);  // HD.UI.HiRezCore: HiHook 0x4ed9e0 (HD_SOD 0x01013750), after the original's
}

void UnloadProgressBar(Ui& ui, LoadingProgressBar& bar) {
    if (bar.loadBar) ui.Dispose(bar.loadBar);
    if (bar.dots) ui.Dispose(bar.dots);
    bar.count = 0;
    bar.dots = nullptr;
    bar.loadBar = nullptr;
}

}  // namespace h3::ui
