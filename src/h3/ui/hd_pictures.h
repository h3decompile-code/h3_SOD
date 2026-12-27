#pragma once
// HD Mod's own pictures of the high resolutions, put together from the small pieces in _HD3_Data\Common as its
// HD.SoD does once at start-up (HD_SOD 0x0101ebe0 -> 0x0101dc20; re/notes/hd_mod.md "Block C1 part 2"): the adventure
// screen's frame, the resource bars, the status line, the picture around an 800x600 screen and the border of a window.
//
// The composed game pictures go into the resource cache under the original's names (AdvMap.pcx, aresbar.pcx,
// AdRollvr.pcx; hd_aresb.pcx is HD's own), so whatever loads such a name gets the big one.
#include <memory>
#include <vector>

#include "h3/res/loader.h"
#include "h3/ui/layout.h"

namespace h3::res {
struct ResourceContext;
}

namespace h3::ui {

class Bitmap16;

class HdPictures {
public:
    // Puts the pictures of `layout` together and into ctx's cache, and sets the lists' length (SetLongLists) to the
    // frame's. Null with nothing changed: HD's files not used (Options::Hd::commonFiles), or a piece missing. At
    // 800x600 too: HD makes them at every size.
    static std::unique_ptr<HdPictures> Make(res::ResourceContext& ctx, const ScreenLayout& layout);
    // Takes them out of the cache again: the next screen's are put together anew. No window may hold one.
    ~HdPictures();
    HdPictures() = default;
    HdPictures(const HdPictures&) = delete;
    HdPictures& operator=(const HdPictures&) = delete;

    // hd_frame.pcx: the whole screen with a frame around the 800x600 middle, which is index 0 (transparent).
    const res::Pcx8& Frame() const { return frame_->pcx; }
    // The 4-pixel border (hd_fr_*.bmp) around the rectangle, outside of it.
    static constexpr int kBorder = 4;
    void DrawBorder(Bitmap16& dst, int x, int y, int w, int h) const;

    // HD's border and shadow need this much of a screen (HD_SOD 0x0101f4a0).
    static bool RoomForBorders(const ScreenLayout& l) {
        constexpr int kBoth = kBorder + kBorder;
        return l.w >= ScreenLayout::kBaseW + kBoth && l.h >= ScreenLayout::kBaseH + kBoth;
    }

    static bool TooSmallBothWays(const ScreenLayout& l) {
        constexpr int kBoth = kBorder + kBorder;
        return l.w < ScreenLayout::kBaseW + kBoth && l.h < ScreenLayout::kBaseH + kBoth;
    }

    // HD.SoD's view frame on the radar (adv_view.h HdRadarFrame): radar_h.bmp / radar_v.bmp, loaded at start-up
    // (HD_SOD 0x0101dba0). Without them the radar keeps radar.def's frame.
    bool HasRadarFrame() const { return radarFrame_ != nullptr; }
    // HD_SOD 0x0100c2c0 builds the frame (frameW x frameH) in its 0x120-pixel bitmap, then Bitmap816::Draw puts the
    // part (srcX, srcY, w, h) at (x, y), index 0 transparent.
    void DrawRadarFrame(Bitmap16& dst, int frameW, int frameH, int srcX, int srcY, int w, int h, int x, int y) const;

private:
    struct Border {
        std::unique_ptr<res::Pcx8Resource> lu, u, ru, l, r, ld, d, rd;
    };
    Border border_;
    std::unique_ptr<res::Pcx8Resource> frame_;
    std::unique_ptr<res::Pcx8Resource> radarH_, radarV_, radarFrame_;
    res::ResourceContext* ctx_ = nullptr;
    std::vector<res::Pcx8Resource*> cached_;
};

}  // namespace h3::ui
