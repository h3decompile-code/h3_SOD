#include "h3/ui/screens/adv_popup.h"

#include <cstdio>

#include "h3/mod/number_text.h"
#include "h3/ui/sprite.h"

namespace h3::ui::screens {

namespace {
constexpr int kResourceDisplayOrder[7] = {0, 1, 2, 3, 4, 5, 6};  // 0x641008: wood, mercury, ore, sulfur, crystal, gems, gold
constexpr int kTextMonth = 63, kTextWeek = 64, kTextDay = 65;
}  // namespace

// ---- CAdvPopup ----

int AdvPopup::ExitDialog(Message& msg) {
    ui.wm->dialogReturn = exitCommand;
    msg.id = exitId;
    msg.codeX = exitCodeX;
    msg.codeY = 10;
    return kForward;
}

// CAdvPopup::windowHandler GOG 0x41b1c0: the turn timer, then in a network game the session's messages (checkHandleNet
// in a popup; a message that aborts popups closes it). A null handler with a message received is a null read in the
// original (it cannot happen: the flag is set only by a handler).
int AdvPopup::WindowHandler(Message& msg) {
    const int ret = WindowEx::WindowHandler(msg);
    if (ret) return ret;
    if (world.host->TurnExpired()) return ExitDialog(msg);
    if (world.remoteOn) {
        uint8_t msgReceived = 0;
        // Inlined here: CDPlayHeroes::getNetMsgHandler GOG 0x5537a0 (world.netPump, host-supplied).
        if (world.netPump) world.netPump->CheckHandleNet(1, &msgReceived);
        if (msgReceived && world.netPump->AbortPopupMsg()) return ExitDialog(msg);
    }
    return 0;
}

// ---- the lower rows' places (BarPlaces) ----
namespace {
constexpr int kButtonsX = 744, kNowhereY = 576, kStatusY = 565, kHdStatusY = 585, kItemH = 0x12, kNumberW = 0x32, kGold = 6;
constexpr int kHdBarY = 0x22a, kHdItemsY = kHdBarY + 3, kHdNumberX = 5 + 0x2d, kHdIconX = 5 + 0x10, kHdIconW = 0x1d;
constexpr int kItemsY = 0x23f + 3;
struct BarRow { int numberX, spacing, iconW, dateX, dateW; };  // the constructor's below
constexpr BarRow kWide = {3 + 0x25, 0x54, 0x1e, 3 + 0x25f, 0xb4}, kNarrow = {7 + 0x1d, 0x4c, 0x1a, 7 + 0x22b, 0xb2};
}  // namespace

Window::Whose BarPlaces::ToOriginal(int& x, int& y) const {
    if (x >= kButtonsX || y < kHdBarY) return Window::Whose::kSame;
    if (!hd) return Window::Whose::kMoved;  // as it is
    const BarRow& r = small ? kNarrow : kWide;
    if (spacing && y >= kHdItemsY && y < kHdItemsY + kItemH) {
        const int k = (x - kHdNumberX) / spacing, dx = (x - kHdNumberX) % spacing;
        if (x >= kHdIconX && x < kHdIconX + kHdIconW) {
            x = r.numberX + kGold * r.spacing, y = kItemsY + (y - kHdItemsY);
            return Window::Whose::kMoved;
        }
        if (x >= kHdNumberX && k <= kGold && dx < kNumberW) {
            x = r.numberX + k * r.spacing + dx, y = kItemsY + (y - kHdItemsY);
            return Window::Whose::kMoved;
        }
    }
    if (y >= HdStatusLine::kY) y = kStatusY;
    else if (y >= firstRow) y = kNowhereY;
    return Window::Whose::kMoved;
}

void BarPlaces::ToHere(int& x, int& y) const {
    if (!hd || x >= kButtonsX || y < kHdBarY) return;
    if (y < firstRow) return void(y = kHdBarY - 1);  // the overview's mines: HD's bar lies over their lowest pixels
    const BarRow& r = small ? kNarrow : kWide;
    if (spacing && y >= kItemsY && y < kItemsY + kItemH) {
        const int from = x - (r.numberX - r.iconW), k = from / r.spacing, dx = from % r.spacing - r.iconW;
        const bool date = x >= r.dateX && x < r.dateX + r.dateW;
        if (date || (from >= 0 && k <= kGold && dx < kNumberW)) {
            x = kHdNumberX + (date ? kGold : k) * spacing + (date || dx < 0 ? 0 : dx), y = kHdItemsY + (y - kItemsY);
            return;
        }
    }
    y = y >= kStatusY + 10 ? kNowhereY : kHdStatusY;
}

BarPlaces ResourceDisplay::PlacesOf(const Ui& ui, bool isSmall, HdBar bar) {
    constexpr int kTownSpacing = 0x65, kOverviewSpacing = 0x50, kOverviewRow = 563;  // the overview's mines reach lower
    BarPlaces p;
    p.small = isSmall, p.hd = ui.HdScreens();
    p.spacing = bar == HdBar::kTown ? kTownSpacing : bar == HdBar::kOverview ? kOverviewSpacing : 0;
    if (bar == HdBar::kOverview) p.firstRow = kOverviewRow;
    return p;
}

// ---- TResourceDisplay ----

namespace {
// The bar's picture. On a larger screen HD's one is made to its size (h3/ui/hd_pictures.h; with the wide date box it
// ends where that begins, in the panel's corner); the game's own has its date box drawn wider.
class ResourceBar : public BitmapBorder {
public:
    using BitmapBorder::BitmapBorder;
    void Draw() const override {
        if (!image || ui.hd || width <= image->pcx.width) return BitmapBorder::Draw();
        constexpr PcxBand kDateBox{650, 750};
        const res::Pcx8& p = image->pcx;
        DrawPcx8Stretched(p, kDateBox, {0, int(p.height)}, width, int(p.height), ui.Screen(), ScreenX(), ScreenY(), true);
    }
};
}  // namespace

// TResourceDisplay::TResourceDisplay GOG 0x558ba0
ResourceDisplay::ResourceDisplay(ScreenWorld& w, Window* p, bool small, HdBar hdBar) : world(w), isSmall(small) {
    // The town's screens and the overview only with room for HD's borders; the puzzle map's has none at any size.
    if (hdBar == HdBar::kPuzzle || (hdBar != HdBar::kSame && w.ui->HdScreens())) {
        MakeHdBar(p, hdBar);
        return;
    }
    // HD's places on a larger screen (HD_SOD 0x0103ac30): the bar along the bottom edge, the date at its right end.
    const ScreenLayout grown = !isSmall && p->fullScreen ? Layout() : ScreenLayout();
    if (isSmall)
        Initialize(7, 0x23f, 0x2e2, 0x16, p);
    else
        Initialize(3, 0x23f + grown.dy, 0x31a + grown.dx, 0x16, p);
    Ui& ui = *world.ui;
    background = std::make_unique<ResourceBar>(ui, 0, 0, isSmall ? 0x2e2 : 0x31a + grown.dx, 0x16, 1000,
                                                 isSmall                     ? "kresbar.pcx"
                                                 : ui.hd && p->fullScreen && hdBar == HdBar::kSame ? "hd_aresb.pcx"  // the map's
                                                                          : "aresbar.pcx",
                                                 0x800);
    // HD_SOD 0x01005390: HD's bar is as wide as its picture (the wide date box leaves the screen's last 50 pixels out).
    if (ui.hd && background->image) background->width = int16_t(background->image->pcx.width);
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer, host-supplied).
    background->SetPlayerColors(world.localPlayer);
    AddWidget(background.get(), -1);
    int textX = isSmall ? 0x1d : 0x25;
    const int spacing = isSmall ? 0x4c : 0x54;
    const int borderWidth = isSmall ? 0x1a : 0x1e;
    const int firstIcon = textX - borderWidth;
    for (int i = 0; i < 7; ++i) {
        resources[size_t(i)] = std::make_unique<TextWidget>(ui, textX, 3, 0x32, 0x12, nullptr, "smalfont.fnt", 4,
                                                            kTextId + i, 0, 0, kTextKind);
        AddWidget(resources[size_t(i)].get(), -1);
        icons[size_t(i)] = std::make_unique<Border>(ui, ui.hd ? firstIcon : textX - borderWidth, 3, borderWidth, 0x12, kBorderId + i, 1);
        AddWidget(icons[size_t(i)].get(), -1);
        textX += spacing;
    }
    if (isSmall)
        day = std::make_unique<TextWidget>(ui, 0x22b, 3, 0xb2, 0x12, nullptr, "smalfont.fnt", 4, kDayId, 1, 0, kTextKind);
    else if (ui.hd && grown.WideDate())
        day = std::make_unique<TextWidget>(ui, 0x254, 3, grown.w - 0x290, 0x12, nullptr, "smalfont.fnt", 4, kDayId, 2, 0,
                                           kTextKind);
    else
        day = std::make_unique<TextWidget>(ui, 0x25f + grown.dx, 3, 0xb4, 0x12, nullptr, "smalfont.fnt", 4, kDayId, 1, 0, kTextKind);
    AddWidget(day.get(), -1);
}

// HD_SOD 0x0103ae30, modes 3, 4 and -1: the same widgets; the date has no place, and without a bar nothing has.
// In every mode HD leaves the seven icons' mouse areas on the first icon's place (0x0103af86, 0x0103b0c9, 0x0103b21c,
// 0x0103b3ca): the first icon answers as the last resource, the others not at all.
void ResourceDisplay::MakeHdBar(Window* p, HdBar bar) {
    Ui& ui = *world.ui;
    const bool shown = bar != HdBar::kNone && bar != HdBar::kPuzzle;
    constexpr int kTextX = 0x2d, kIconX = 0x10, kIconW = 0x1d;
    const int spacing = bar == HdBar::kTown ? 0x65 : 0x50;
    if (shown)
        Initialize(5, 0x22a, 0x2e2, 0x16, p);
    else
        Initialize(0, 0, 0, 0, p);
    background = std::make_unique<BitmapBorder>(ui, 0, shown ? 2 : 0, 0, 0, 1000,
                                                bar == HdBar::kTown   ? "hd_kres4.pcx"
                                                : shown               ? "hd_kresb.pcx"
                                                                      : nullptr,
                                                kPictureBorder);
    if (background->image) {
        background->width = int16_t(background->image->pcx.width);
        background->height = int16_t(background->image->pcx.height);
        background->SetPlayerColors(world.localPlayer);
    }
    AddWidget(background.get(), -1);
    for (int i = 0; i < 7; ++i) {
        const int at = i * spacing;
        resources[size_t(i)] =
            shown ? std::make_unique<TextWidget>(ui, kTextX + at, 3, 0x32, 0x12, nullptr, "smalfont.fnt", 4, kTextId + i, 0, 0, kTextKind)
                  : std::make_unique<TextWidget>(ui, 0, 0, 0, 0, nullptr, "smalfont.fnt", 4, kTextId + i, 0, 0, kTextKind);
        AddWidget(resources[size_t(i)].get(), -1);
        icons[size_t(i)] = shown ? std::make_unique<Border>(ui, kIconX, 3, kIconW, 0x12, kBorderId + i, 1)
                                 : std::make_unique<Border>(ui, 0, 0, 0, 0, kBorderId + i, 1);
        AddWidget(icons[size_t(i)].get(), -1);
        if (!shown) resources[size_t(i)]->SendMessage(kCmdClearStatus, kStDrawn);
    }
    day = std::make_unique<TextWidget>(ui, 0, 0, 0, 0, nullptr, "smalfont.fnt", 4, kDayId, 1, 0, kTextKind);
    AddWidget(day.get(), -1);
    day->SendMessage(kCmdClearStatus, kStDrawn);
}

std::string ResourceDisplay::DateText() const {
    const map::GameDate& d = world.game->date;
    char buf[768];
    std::snprintf(buf, sizeof buf, "%s: %d, %s: %d, %s: %d", world.General(kTextMonth), int(d.month),
                  world.General(kTextWeek), int(d.week), world.General(kTextDay), int(d.day));
    return buf;
}

void ResourceDisplay::Update(bool drawRequested, bool update) {
    const int p = world.watchPlayer;
    if (background->image) background->SetPlayerColors(p);
    // SoD_SP's ResourcesFormat: LoHook 0x5591b9 in place of the "%d" (handler 0x1000ae20).
    const bool shortNumbers = mod::SodSpNumbers();
    for (int i = 0; i < int(std::size(kResourceDisplayOrder)); ++i) {
        const int32_t value = world.game->players[size_t(p)].resources[size_t(kResourceDisplayOrder[i])];
        const bool shortened = shortNumbers && value > mod::kSodSpPlainNumber;
        if (shortened) mod::NoteChange("resourcesFormat");
        resources[size_t(i)]->SetText((shortened ? mod::SodSpBarNumber(value) : std::to_string(value)).c_str());
    }
    for (int i = 0; i < 7; ++i)
        world.G(std::to_string(world.game->players[size_t(p)].resources[size_t(kResourceDisplayOrder[i])]));
    day->SetText(world.G(DateText()).c_str());
    if (drawRequested) SubWindow::Draw(update, kAllWidgetsLow, kAllWidgetsHigh);
}

void ResourceDisplay::Clear() {
    if (background->image) background->SetPlayerColors(world.watchPlayer);
    for (auto& r : resources) r->SetText("");
    day->SetText(world.G(DateText()).c_str());
    SubWindow::Draw(true, kAllWidgetsLow, kAllWidgetsHigh);
}

}  // namespace h3::ui::screens
