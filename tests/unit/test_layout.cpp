// The screen's layout (h3/ui/layout.h, docs/hires-layout.md) and the canvases of the window manager on a surface larger
// than 800x600. The numbers are HD Mod's own (its _HD3_.dll's variables at these sizes; re/notes/hd_mod.md "Block C1").
#include <vector>

#include "h3/ui/advmap/adv_view.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/layout.h"
#include "h3/ui/sprite.h"
#include "h3/ui/screens/adv_popup.h"
#include "test.h"

using h3::ui::ScreenLayout;

TEST(Layout_Original) {
    const ScreenLayout d, o = ScreenLayout::Of(800, 600);
    CHECK(d.Original() && o.Original());
    CHECK(o.w == d.w && o.h == d.h && o.dx == 0 && o.dy == 0 && o.centerX == 0 && o.centerY == 0);
    CHECK_EQ(o.viewW, 19);
    CHECK_EQ(o.viewH, 17);
    CHECK_EQ(o.viewCX, 9);
    CHECK_EQ(o.viewCY, 8);
    CHECK_EQ(d.viewW, 19);
    CHECK_EQ(d.viewH, 17);
    CHECK_EQ(d.viewCX, 9);
    CHECK_EQ(d.viewCY, 8);
}

TEST(Layout_HdSizes) {
    struct Case {
        int w, h, viewW, viewH, cx, cy, centerX, centerY;
    };
    for (const Case& c : {Case{1024, 768, 26, 23, 12, 11, 112, 84}, Case{1707, 1067, 47, 32, 23, 15, 453, 233}}) {
        const ScreenLayout l = ScreenLayout::Of(c.w, c.h);
        CHECK_EQ(l.viewW, c.viewW);
        CHECK_EQ(l.viewH, c.viewH);
        CHECK_EQ(l.viewCX, c.cx);
        CHECK_EQ(l.viewCY, c.cy);
        CHECK_EQ(l.centerX, c.centerX);
        CHECK_EQ(l.centerY, c.centerY);
    }
    // HD.PuzzDlg, HD.CampInfo (Center + TpRank) and what the border's tiles add.
    const ScreenLayout big = ScreenLayout::Of(1707, 1067), o;
    CHECK(big.PuzzleX() == 448 && big.PuzzleY() == 224 && big.GuildX() == 400 && big.GuildY() == 200);
    CHECK(o.PuzzleX() == 0 && o.PuzzleY() == 0);
    CHECK(o.BorderBiasX() == 16 && o.BorderBiasY() == 16);
    for (int w = 801; w <= 4000; w += 7) {  // no border cell of a view takes a negative remainder
        const ScreenLayout l = ScreenLayout::Of(w, 600 + (w - 800) / 2);
        CHECK(l.BorderBiasX() >= l.viewCX && l.BorderBiasY() >= l.viewCY);
        CHECK(l.GuildX() >= 0 && l.GuildX() <= l.centerX && l.GuildY() >= 0 && l.GuildY() <= l.centerY);
    }
    CHECK(!ScreenLayout::Valid(799, 600) && !ScreenLayout::Valid(800, 599));
    CHECK(ScreenLayout::Valid(4000, 4000) && !ScreenLayout::Valid(4001, 600));
}

// A picture grown by its band keeps its two ends and repeats the band; at its own size it is the picture.
TEST(Layout_StretchedPicture) {
    h3::res::Pcx8 p;
    p.width = 6;
    p.height = 1;
    p.scanline = 6;
    p.bufSize = 6;
    p.pixels = {1, 2, 3, 4, 5, 6};
    for (int i = 0; i < 256; ++i) p.pal16[size_t(i)] = uint16_t(i);
    auto draw = [&](int width) {
        h3::ui::Bitmap16 b(width, 1);
        h3::ui::DrawPcx8Stretched(p, {2, 4}, {0, 1}, width, 1, b, 0, 0, false);
        std::vector<int> out;
        for (int x = 0; x < width; ++x) out.push_back(*b.Map(x, 0));
        return out;
    };
    CHECK(draw(6) == (std::vector<int>{1, 2, 3, 4, 5, 6}));
    CHECK(draw(11) == (std::vector<int>{1, 2, 3, 4, 3, 4, 3, 4, 3, 5, 6}));
}

// HD.SoD's view frame on the radar (HD_SOD 0x0101790c), the numbers worked out by hand from its code.
TEST(Layout_HdRadarFrame) {
    using h3::ui::advmap::HdRadarFrameAt;
    struct Case {
        int sw, sh, map, ox, oy;
        bool viewWorld;
        float scale;
        bool shown;
        int frameW, frameH, srcX, srcY, w, h, x, y;
    };
    const Case cases[] = {
        // 608 x 560 pixels: 19 x 17.5 cells, the original's 19 x 18 on an extra large map
        {800, 600, 144, 0, 0, false, 0, true, 19, 18, 0, 0, 19, 18, 630, 26},
        {1024, 768, 36, 5, 3, false, 0, true, 104, 91, 0, 0, 104, 91, 650, 38},
        // off the map's left edge: the frame's left part cut away; cut by the radar's lower edge
        {1707, 1067, 36, -3, 20, false, 0, true, 189, 128, 12, 0, 144, 64, 630, 106},
        // both sides from 0x120: none
        {4000, 4000, 36, 0, 0, false, 0, false, 0, 0, 0, 0, 0, 0, 0, 0},
        // View World at 7.68 (7 pixels a cell): built at the cut size
        {1707, 1067, 144, 10, 10, true, 7.68f, true, 134, 134, 0, 0, 134, 134, 640, 36},
    };
    for (const Case& c : cases) {
        const auto f = HdRadarFrameAt(c.sw, c.sh, c.map, c.map, c.ox, c.oy, c.viewWorld, c.scale, 630, 26);
        CHECK_EQ(f.shown, c.shown);
        if (!c.shown) continue;
        CHECK_EQ(f.frameW, c.frameW);
        CHECK_EQ(f.frameH, c.frameH);
        CHECK_EQ(f.srcX, c.srcX);
        CHECK_EQ(f.srcY, c.srcY);
        CHECK_EQ(f.w, c.w);
        CHECK_EQ(f.h, c.h);
        CHECK_EQ(f.x, c.x);
        CHECK_EQ(f.y, c.y);
    }
}

// The places of the resource bar in a town, its pages and the overview: the original's (0x558ba0) and HD's (0x0103ae30).
TEST(Layout_BarPlaces) {
    using h3::ui::Window;
    struct Case { bool small; int spacing, firstRow, numberX, step, iconW, dateX; };
    for (const Case& c : {Case{false, 101, 555, 40, 84, 30, 610}, Case{true, 101, 555, 36, 76, 26, 562}, Case{true, 80, 563, 36, 76, 26, 562}}) {
        const h3::ui::screens::BarPlaces hd{c.small, c.spacing, c.firstRow, true}, plain{c.small, c.spacing, c.firstRow, false};
        const auto here = [&](int x, int y) { return hd.ToHere(x, y), std::make_pair(x, y); };
        const auto theirs = [&](int x, int y) { return hd.ToOriginal(x, y), std::make_pair(x, y); };
        for (int k = 0; k < 7; ++k) {
            const int x = c.numberX + k * c.step, hdX = 50 + k * c.spacing;
            for (const int dx : {0, 25, 49}) {
                CHECK(here(x + dx, 578) == std::make_pair(hdX + dx, 557) && here(x + dx, 595) == std::make_pair(hdX + dx, 574));
                CHECK(theirs(hdX + dx, 557) == std::make_pair(x + dx, 578) && theirs(hdX + dx, 574) == std::make_pair(x + dx, 595));
            }
            CHECK(here(x - c.iconW, 580) == std::make_pair(hdX, 559) && here(x - 1, 580) == std::make_pair(hdX, 559));  // the icon
        }
        CHECK(here(c.dateX, 580).second == 559 && here(c.dateX, 580).first == 50 + 6 * c.spacing);
        CHECK(theirs(21, 560) == std::make_pair(c.numberX + 6 * c.step, 581));  // HD's only answering icon is the last one's
        // Where nothing answers, nothing answers: the status lines, the bars' gaps.
        CHECK(here(300, 568).second >= 578 && theirs(300, 585).second > 562 && theirs(300, 585).second < 575);
        CHECK(here(300, 576).second > 574 && here(300, 576).second < 578 && theirs(110, 565).second > 574 && theirs(110, 565).second < 578);
        CHECK(here(300, 500) == std::make_pair(300, 500) && here(760, 560) == std::make_pair(760, 560) && theirs(760, 560) == std::make_pair(760, 560));
        CHECK(here(300, 556).second < 554 || c.firstRow == 555);  // the overview's mines, under HD's bar
        int x = 300, y = 580;
        CHECK(plain.ToOriginal(x, y) == Window::Whose::kMoved && x == 300 && y == 580);
        y = 500;
        CHECK(plain.ToOriginal(x, y) == Window::Whose::kSame);
    }
}
