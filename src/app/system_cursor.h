#pragma once
// HD Mod's Graphics.SystemCursors (HD_SCX2.dll): the game's pointer shown by Windows. The pointer's DEF frame becomes a
// 32-bit cursor with an alpha mask, at the scale the game's picture has on the screen, so it follows the mouse whatever
// the game is doing. Pure but for MakeCursor / DestroyCursor (user32); app/platform.cpp shows it.
//
// Compared with HD_SCX2's own (tests/difftest/hd_diff_sprites.cpp): the picture at the game's own size, pixel for
// pixel, the size and the hot spot at every scale. The enlarged picture is ours, by the output's scaling filter: HD's
// goes through an enlarger of its own (0x02002a90, 0x02005420, 0x02004e60).
#include <array>
#include <cstdint>
#include <vector>

#include "app/gpu_layout.h"
#include "h3/res/def.h"
#include "h3/res/loader.h"

namespace app {

struct CursorPicture {
    int w = 0, h = 0;              // the DEF's canvas
    int hotX = 0, hotY = 0;
    std::vector<uint32_t> pixels;  // 0xAARRGGBB, from the top row; 0: nothing there
};

// HD's 0x02001550 at the game's own size: the frame drawn over the colour key in a 64x64 surface of the screen's pixels
// (Bitmap16::deep), the key left out and the rest opaque. An empty picture: no such frame.
CursorPicture CursorFromFrame(const h3::res::Def& def, const h3::res::BlendMasks& masks, int frame, int hotX, int hotY);

// g_mouseHotSpots' point of a pointer (5 sets of 144). The artifacts' DEF has two frames more than the table; the original
// reads what lies after it, HD (0x02002141) takes the set's first point, and so do we.
std::array<int32_t, 2> PointerHotSpot(const std::vector<std::array<int32_t, 2>>& table, int set, int frame);

// HD's 0x020019f0: the cursor's size where a surface of `surface` is shown as `shown` (128 pixels at most, the sides'
// proportion kept), and the hot spot moved with it.
CursorPicture ScaleCursor(const CursorPicture& p, Size surface, Size shown, OutputFilter filter);

void* MakeCursor(const CursorPicture& p);  // an HCURSOR; null: nothing to show or no cursor could be made
void DestroyCursor(void* cursor);

}  // namespace app
