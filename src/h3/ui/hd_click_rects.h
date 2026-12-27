#pragma once
// HD Mod's click rectangles over a finished picture (HD_SOD's object 0x0111a1d4): places on a screen that press in
// like a button without being widgets. The town screen's creature panel uses them.
//   Find 0x010cd440, Press 0x010cd5e0, Release 0x010cda60, Restore 0x010cd920.
#include <memory>
#include <vector>

#include "h3/ui/bitmap16.h"
#include "h3/ui/window.h"

namespace h3::ui {

class HdClickRects {
public:
    struct Rect {
        int x, y, w, h;
    };
    void Clear() { rects_.clear(); }
    void Add(int x, int y, int w, int h) { rects_.push_back({x, y, w, h}); }
    // The first rectangle at the point, -1: none. HD counts the right and the lower edge in.
    int Find(int x, int y) const;
    // Presses the rectangle at the point in: its picture a pixel lower and to the right, a dark edge, the click's sound.
    int Press(Ui& ui, int x, int y);
    // Puts the picture back. The pressed rectangle when the point is still in it, else -1.
    int Release(Ui& ui, int x, int y);

private:
    void Restore(Ui& ui);
    std::vector<Rect> rects_;
    int pressed_ = -1;
    std::unique_ptr<Bitmap16> under_;
};

}  // namespace h3::ui
