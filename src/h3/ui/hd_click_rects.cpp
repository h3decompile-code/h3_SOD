#include "h3/ui/hd_click_rects.h"

namespace h3::ui {

int HdClickRects::Find(int x, int y) const {
    for (size_t i = 0; i < rects_.size(); ++i) {
        const Rect& r = rects_[i];
        if (r.x <= x && r.y <= y && x <= r.x + r.w && y <= r.y + r.h) return int(i);
    }
    return -1;
}

void HdClickRects::Restore(Ui& ui) {
    if (pressed_ < 0 || !under_) return;
    const Rect& r = rects_[size_t(pressed_)];
    under_->Draw(0, 0, r.w, r.h, ui.Screen(), r.x, r.y, false);
    ui.wm->UpdateScreen(r.x, r.y, r.w, r.h);
}

int HdClickRects::Press(Ui& ui, int x, int y) {
    Restore(ui);
    pressed_ = Find(x, y);
    if (pressed_ < 0) return -1;
    const Rect& r = rects_[size_t(pressed_)];
    under_ = std::make_unique<Bitmap16>(r.w, r.h);
    under_->Grab(ui.Screen(), r.x, r.y);
    Bitmap16 in(r.w, r.h);
    under_->Draw(0, 0, r.w - 1, r.h - 1, in, 1, 1, false);
    in.FillRect(0, 0, r.w, 1, 0);
    in.FillRect(0, 0, 1, r.h, 0);
    in.Darken(0, 1, r.w, 1);
    in.Darken(1, 0, 1, r.h);
    in.Darken(0, r.h - 1, r.w, 1);
    in.Darken(r.w - 1, 0, 1, r.h);
    in.Draw(0, 0, r.w, r.h, ui.Screen(), r.x, r.y, false);
    ui.wm->UpdateScreen(r.x, r.y, r.w, r.h);
    if (ui.clickSample) ui.host->ClickSound();
    return pressed_;
}

int HdClickRects::Release(Ui& ui, int x, int y) {
    if (pressed_ < 0) return -1;
    Restore(ui);
    const int was = pressed_;
    pressed_ = -1;
    return Find(x, y) == was ? was : -1;
}

}  // namespace h3::ui
