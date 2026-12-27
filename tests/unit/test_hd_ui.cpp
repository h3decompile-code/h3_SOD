// Block B0: HD.UI.MapGrid's grid (ui/advmap/adv_draw.cpp DrawMapGrid). The pixels against HD's own handler are the
// HD stand's HdUi_MapGrid; here the toggle and the lines' places.
#include <cstdint>
#include <vector>

#include "h3/mod/options.h"
#include "h3/ui/advmap/adv_view.h"
#include "h3/ui/bitmap16.h"
#include "test.h"

TEST(HdUi_MapGridToggle) {
    std::vector<uint16_t> buf(800 * 600, 0xffff);
    h3::ui::Bitmap16 screen;
    screen.Reference(800, 600, 1600, buf.data());
    h3::mod::HdDrawMapGrid() = false;
    h3::ui::advmap::DrawMapGrid(screen, 0, 0);
    for (uint16_t p : buf) CHECK_EQ(p, 0xffff);  // HD.DrawMapGrid off: nothing
    h3::mod::HdDrawMapGrid() = true;
    h3::ui::advmap::DrawMapGrid(screen, 0, 0);
    h3::mod::HdDrawMapGrid() = false;
    const uint16_t half = 0x7bef;  // 565 white halved per channel
    CHECK_EQ(buf[40 * 800 + 8], half);    // the first row, from x 8
    CHECK_EQ(buf[40 * 800 + 7], 0xffff);
    CHECK_EQ(buf[40 * 800 + 599], half);  // 592 wide
    CHECK_EQ(buf[40 * 800 + 600], 0xffff);
    CHECK_EQ(buf[520 * 800 + 100], half);  // the last row (552 excluded)
    CHECK_EQ(buf[552 * 800 + 100], 0xffff);
    CHECK_EQ(buf[8 * 800 + 32], half);     // the first column, from y 8
    CHECK_EQ(buf[551 * 800 + 576], half);  // the last column, 544 high
    CHECK_EQ(buf[552 * 800 + 576], 0xffff);
    CHECK_EQ(buf[100 * 800 + 608], 0xffff);
    CHECK_EQ(buf[40 * 800 + 32], uint16_t((half >> 1) & half));  // a crossing darkened twice
}
