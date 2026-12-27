#include "h3/ui/screens/hd_artifact_view.h"

#include <algorithm>

#include "h3/ui/hd_box.h"

namespace h3::ui::screens {

namespace {
constexpr int kSide = 0xa4, kTile = 32;
constexpr int kLeftOfCell = 0x42;  // the box's middle over the cell's
constexpr int kWordY = 0x18, kWordH = 0x20, kPictureAt = 0x3c;
constexpr int kNameX = 0x10, kNameY = 0x5e, kNameH = 0x40;
constexpr int kWordId = 100, kNameId = 101, kPictureId = 200, kMiddle = 5;
}  // namespace

HdArtifactView::HdArtifactView(ScreenWorld& w, int artifact, const std::string& word, int cellX, int cellY)
    : AdvPopup(w, 0, 0, kSide, kSide, kWinSaveBackground | kWinShadowed) {
    fullScreen = true;
    x = std::max(0, cellX * kTile - kLeftOfCell);
    y = std::max(0, cellY * kTile - kLeftOfCell);
    if (y + kSide >= Layout().h - 1) y = Layout().h - 1 - kSide;
    Own(std::make_unique<HdBox>(ui, 0, 0, width, height, 0, world.localPlayer, false));
    Own(std::make_unique<TextWidget>(ui, 0, kWordY, width, kWordH, world.G("{" + word + "}").c_str(), "medfont.fnt", 1,
                                     kWordId, kMiddle, 0, 0));
    IconWidget* icon = Own(std::make_unique<IconWidget>(ui, kPictureAt, kPictureAt, 0, 0, kPictureId, "Artifact.def",
                                                        artifact, 0, false, 0, IconWidget::kPlain));
    if (icon->sprite) icon->width = int16_t(icon->sprite->width), icon->height = uint16_t(icon->sprite->height);
    Own(std::make_unique<TextWidget>(ui, kNameX, kNameY, width - 2 * kNameX, kNameH,
                                     world.db->artifacts[size_t(artifact)].name.c_str(), "smalfont.fnt", 1, kNameId,
                                     kMiddle, 0, 0));
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

}  // namespace h3::ui::screens
