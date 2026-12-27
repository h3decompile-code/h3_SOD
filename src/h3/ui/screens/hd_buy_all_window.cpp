#include "h3/ui/screens/hd_buy_all_window.h"

#include <array>
#include <string>
#include <utility>

#include "h3/ui/hd_box.h"

namespace h3::ui::screens {

namespace {
using town::hdbuy::kResources;

HdBuyAllWindow* g_window = nullptr;  // the sliders' functions have no other way to it

constexpr int kColumnW = 0x6c, kMarginW = 0x24, kHeight = 0x200, kAboveCentre = 0x10, kLeastColumns = 2;
constexpr int kColumnX = 0x16, kLoneColumnX = 0x4c, kColumnY = 0x40;
constexpr int kTitleH = 0x40;
constexpr int kPictureW = 100, kPictureH = 0x82;
constexpr int kNumbersY = 0x83, kNumbersH = 0x18, kAvailableW = 0x33, kAmountX = 0x32, kAmountW = 0x34, kAmountSize = 7;
constexpr int kSliderX = 2, kSliderY = 0x9d, kSliderW = 0x60, kSliderH = 0x10, kSliderPage = 0x12;
constexpr int kLimitsY = 0xb1, kMostX = 0x32;
constexpr int kPriceIconY = 0xd6, kPriceY = 0xf9, kPriceW = 0x38, kPriceH = 0x14, kPriceTextX = -0xc;
constexpr int kPriceStep = 0x2c, kPairX = 0xc, kLoneX = 0x22, kIconSize = 0x20;
constexpr int kTotalsY = 0x10c, kTotalX = -0x10, kTotalW = 0x40, kTotalH = 0x20, kStepGap = 0xc;
constexpr int kButtonsW = 0xe0, kButtonStep = 0x50, kButtonsFromBottom = 0x50;
constexpr int kStatusX = 8, kStatusFromBottom = 0x1a, kStatusH = 0x12;
constexpr int kCentred = 5, kAcceptStyle = 2;
constexpr int kKeyAll = 0x32, kKeyBuy = 0x1c, kKeyCancel = 1;
constexpr int kTextTitle = 17, kTextAvailable = 466;               // genrltxt.txt
constexpr int kHelpRecruit = 13, kHelpAll = 0, kHelpBuy = 1, kHelpCancel = 2;  // Help.txt's block of the recruit window
constexpr uint32_t kFrameTime = 100;
// The town type's creature background (ENG 0x682960).
const char* const kBackgrounds[game::kTownTypeCount] = {"CrBkgCas.pcx", "CrBkgRam.pcx", "CrBkgTow.pcx", "CrBkgInf.pcx",
                                                        "CrBkgNec.pcx", "CrBkgDun.pcx", "CrBkgStr.pcx", "CrBkgFor.pcx",
                                                        "CrBkgEle.pcx"};

template <int kLevel>
void SliderMoved(int state, Window*) {
    if (g_window) g_window->SetAmount(kLevel, state);
}
template <int... kLevel>
constexpr std::array<Slider::Function, sizeof...(kLevel)> SliderFunctions(std::integer_sequence<int, kLevel...>) {
    return {&SliderMoved<kLevel>...};
}
constexpr auto kSliderFunctions = SliderFunctions(std::make_integer_sequence<int, HdBuyAllWindow::kLevels>());

// HD's edit field of digits: any other key stays without an effect on it and on the widgets after it.
class DigitEntry : public TextEntry {
public:
    using TextEntry::TextEntry;
    int Main(Message& msg) override {
        if ((msg.id == kMsgKeyDown || msg.id == kMsgKeyUp) && !Taken(msg.codeX)) return kConsume;
        return TextEntry::Main(msg);
    }

private:
    static bool Taken(int code) {
        constexpr int kDigit1 = 2, kDigit0 = 0xb, kBackspace = 0xe, kHome = 0x47, kUp = 0x48, kLeft = 0x4b, kRight = 0x4d,
                      kEnd = 0x4f, kDown = 0x50, kDelete = 0x53;
        if (code >= kDigit1 && code <= kDigit0) return true;
        for (int key : {kBackspace, kHome, kUp, kLeft, kRight, kEnd, kDown, kDelete})
            if (code == key) return true;
        return false;
    }
};

int Columns(const town::hdbuy::Buyer& b) {
    int n = 0;
    for (int i = 0; i < HdBuyAllWindow::kLevels; ++i) n += b.Has(i);
    return n;
}
int WindowW(const town::hdbuy::Buyer& b) {
    const int n = Columns(b);
    return (n < kLeastColumns ? kLeastColumns : n) * kColumnW + kMarginW;
}
std::string InBraces(int32_t n) { return "{" + std::to_string(n) + "}"; }
}  // namespace

HdBuyAllWindow::HdBuyAllWindow(ScreenWorld& w, const town::hdbuy::Buyer& buyer)
    : AdvPopup(w, (kScreenWidth - WindowW(buyer)) / 2, (kScreenHeight - kHeight) / 2 - kAboveCentre, WindowW(buyer), kHeight,
               kWinSaveBackground | kWinShadowed),
      order(buyer), buyer_(buyer), mayBuy_(w.localPlayer == w.currentPlayer) {
    exitCommand = 0;  // HD's vtable 0x011149e0 (hd_adv_menu.cpp)
    g_window = this;
    Own(std::make_unique<HdBox>(ui, 0, 0, width, height, 0, world.localPlayer, true));
    Own(std::make_unique<TextWidget>(ui, 0, 0, width, kTitleH, world.General(kTextTitle), "bigfont.fnt", 1, 0, kCentred, 0, 0));
    int x = Columns(buyer) == 1 ? kLoneColumnX : kColumnX;
    for (int i = 0; i < kLevels; ++i)
        if (order.has[size_t(i)]) MakeColumn(i, x), x += kColumnW;
    MakeTotals();
    MakeButtons();
    status_ = Own(std::make_unique<BitmapBackedTextWidget>(ui, kStatusX, height - kStatusFromBottom, width - 2 * kStatusX, kStatusH,
                                                           "", "smalfont.fnt", "HD_TStat.pcx", 1, kStatus, kCentred, 0));
    for (Widget* wd : widgets) AddWidget(wd, -1);
    for (int i = kLevels - 1; i >= 0; --i)
        if (order.has[size_t(i)]) {
            SetAmount(i, order.Max(i));
            break;
        }
}

HdBuyAllWindow::~HdBuyAllWindow() {
    if (g_window == this) g_window = nullptr;
}

namespace {
// HD's 0x01005390: a picture of its own size.
void AddPicture(Window& w, int x, int y, int id, const char* name) {
    BitmapBorder* b = w.Own(std::make_unique<BitmapBorder>(w.ui, x, y, 0, 0, id, name, kPictureBorder));
    if (b->image) b->width = int16_t(b->image->pcx.width), b->height = int16_t(b->image->pcx.height);
}
Button* AddButton(Window& w, int x, int y, int id, const char* def, int key) {
    Button* b = w.Own(std::make_unique<Button>(w.ui, x, y, 0, 0, id, def, 0, 1, false, key, kAcceptStyle));
    if (b->icon) b->width = int16_t(b->icon->width), b->height = int16_t(b->icon->height);
    return b;
}
}  // namespace

void HdBuyAllWindow::MakeColumn(int i, int x) {
    const size_t s = size_t(i);
    const auto& creatures = *buyer_.creatures;
    const int n = order.amount[s];
    AddPicture(*this, x - 1, kColumnY - 1, kBox0 + i, "BuyAllBk.pcx");
    Own(std::make_unique<BitmapBorder>(ui, x, kColumnY, kPictureW, kPictureH, kBackground0 + i, kBackgrounds[buyer_.town->type],
                                       kPictureBorder));
    creature_[s] = Own(std::make_unique<IconWidget>(ui, x, kColumnY, kPictureW, kPictureH, kCreature0 + i,
                                                    creatures[size_t(order.chosen[s])].defName.c_str(), 0, 0, false, 0,
                                                    IconWidget::kCreature));
    available_[s] = Own(std::make_unique<TextWidget>(ui, x, kColumnY + kNumbersY, kAvailableW, kNumbersH,
                                                     InBraces(order.stock[s] - n).c_str(), "smalfont.fnt", 1, kAvailable0 + i,
                                                     kCentred, 0, 0));
    amount_[s] = Own(std::make_unique<DigitEntry>(ui, x + kAmountX, kColumnY + kNumbersY, kAmountW, kNumbersH, kAmountSize,
                                                  std::to_string(n).c_str(), "medfont.fnt", 1, kCentred, nullptr, 0, kAmount0 + i, 0,
                                                  0, 0, 0));
    amount_[s]->autoDraw = true;
    amount_[s]->Enable(n > 0);
    slider_[s] = Own(std::make_unique<Slider>(ui, x + kSliderX, kColumnY + kSliderY, kSliderW, kSliderH, kSlider0 + i, n + 1,
                                              kSliderFunctions[i], Slider::kBrown, kSliderPage, false));
    slider_[s]->SetState(n);
    slider_[s]->Enable(n > 0);
    AddButton(*this, x, kColumnY + kLimitsY, kNone0 + i, "ircmi.def", 0);
    AddButton(*this, x + kMostX, kColumnY + kLimitsY, kMost0 + i, "ircma.def", 0);
    const int32_t* cost = order.UpgradedCost(i);
    int kinds = 0, k = 0;
    for (int r = 0; r < kResources; ++r) kinds += cost[r] != 0;
    for (int r = kResources - 1; r >= 0; --r) {
        if (cost[r] == 0) continue;
        const int at = x + (kinds == 2 ? k * kPriceStep + kPairX : kLoneX);
        Own(std::make_unique<IconWidget>(ui, at, kColumnY + kPriceIconY, kIconSize, kIconSize, kinds * kPriceIcon + i, "resource.def",
                                         r, 0, false, 0, IconWidget::kPlain));
        price_[s][k == 0 ? 0 : 1] =
            Own(std::make_unique<TextWidget>(ui, at + kPriceTextX, kColumnY + kPriceY, kPriceW, kPriceH,
                                             std::to_string(order.Price(i, r)).c_str(), "smalfont.fnt", 1,
                                             kinds * kPrice + i, kCentred, 0, 0));
        ++k;
    }
}

void HdBuyAllWindow::MakeTotals() {
    if (!order.Resources(resources_)) world.Refuse(__LINE__);
    const int n = int(resources_.size());
    int x = int(uint32_t(width - (n * kPriceStep - kStepGap)) >> 1);
    const TextWidget* small = available_[0];
    for (const TextWidget* t : available_)
        if (t) small = t;
    const int y = kColumnY + kTotalsY + (small && small->font ? small->font->Height() * 3 / 2 : 0);
    for (int k = 0; k < n; ++k, x += kPriceStep) {
        const int r = resources_[size_t(k)];
        Own(std::make_unique<IconWidget>(ui, x, y, kIconSize, kIconSize, kTotalIcon0 + k, "resource.def", r, 0, false, 0,
                                         IconWidget::kPlain));
        Own(std::make_unique<TextWidget>(ui, x + kTotalX, y + kIconSize, kTotalW, kTotalH,
                                         std::to_string(order.total[size_t(r)]).c_str(), "smalfont.fnt", 1, kTotal0 + k, kCentred,
                                         0, 0));
    }
}

void HdBuyAllWindow::MakeButtons() {
    struct {
        int id;
        const char* def;
        int key;
        bool enabled;
    } const buttons[] = {{kAll, "ircbtns.def", kKeyAll, mayBuy_}, {kBuy, "IBY6432.def", kKeyBuy, mayBuy_},
                         {kCancel, "ICN6432.def", kKeyCancel, true}};
    int x = (width - kButtonsW) / 2;
    const int y = height - kButtonsFromBottom;
    for (const auto& b : buttons) {
        AddPicture(*this, x - 1, y - 1, 0, "box64x32.pcx");
        Button* made = AddButton(*this, x, y, b.id, b.def, b.key);
        if (!b.enabled) made->Enable(false);
        x += kButtonStep;
    }
}

void HdBuyAllWindow::SetAmount(int level, int n) {
    if (!order.has[size_t(level)]) return;
    order.SetAmount(level, n);
    Refresh(level);
}

void HdBuyAllWindow::Refresh(int level) {
    const size_t s = size_t(level);
    if (order.has[s]) {
        available_[s]->SetText(InBraces(order.stock[s] - order.amount[s]).c_str());
        amount_[s]->SetText(std::to_string(order.amount[s]).c_str());
    }
    for (int i = kLevels - 1; i >= 0; --i) {
        const size_t k = size_t(i);
        if (!order.has[k]) continue;
        const int most = order.Max(i), n = order.amount[k];
        slider_[k]->SetResolution(most + 1);
        slider_[k]->SetState(n);
        slider_[k]->oldState = slider_[k]->currentState = n;
        slider_[k]->Enable(most > 0);
        amount_[k]->Enable(most > 0);
        GetWidget(kNone0 + i)->Enable(most > 0 && n > 0);
        GetWidget(kMost0 + i)->Enable(most > 0 && most > n);
    }
    if (order.has[s]) {
        const int32_t* cost = order.UpgradedCost(level);
        bool first = true;
        for (int r = kResources - 1; r >= 0; --r) {
            if (cost[r] == 0) continue;
            price_[s][first ? 0 : 1]->SetText(std::to_string(order.Price(level, r)).c_str());
            first = false;
        }
        for (size_t k = 0; k < resources_.size(); ++k)
            static_cast<TextWidget*>(GetWidget(kTotal0 + int(k)))->SetText(std::to_string(order.total[size_t(resources_[k])]).c_str());
    }
    // Also before the window is open (0x0100e1c0's first amount): it is on the screen when its background is saved, so
    // it stays there after it closes until the town's next frame.
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

// The creature's picture: the other of the level's two.
void HdBuyAllWindow::Toggle(int level) {
    const size_t s = size_t(level);
    if (!order.has[s] || order.base[s] == order.upgraded[s]) return;
    order.Choose(level, !order.takesUpgraded[s]);
    Refresh(level);
    creature_[s]->SetSprite((*buyer_.creatures)[size_t(order.chosen[s])].defName.c_str());
    if (ui.clickSample) ui.host->ClickSound();
}

void HdBuyAllWindow::Hover(const Message& msg) {
    std::string text;
    const game::GameTexts& texts = world.db->texts;
    const int id = FindWidget(msg.mouseX, msg.mouseY);
    if (id == kAll)
        text = HelpText(texts, kHelpRecruit, kHelpAll, false);
    else if (id == kBuy)
        text = HelpText(texts, kHelpRecruit, kHelpBuy, false);
    else if (id == kCancel)
        text = HelpText(texts, kHelpRecruit, kHelpCancel, false);
    else if (id >= kCreature0 && id < kCreature0 + kLevels)
        text = (*buyer_.creatures)[size_t(order.chosen[size_t(id - kCreature0)])].namePlural;
    else if (id >= kAvailable0 && id < kAvailable0 + kLevels)
        text = world.General(kTextAvailable);
    status_->SetText(text.c_str());
    status_->Draw();
    ui.wm->UpdateScreen(x + status_->x, y + status_->y, status_->width, status_->height);
}

void HdBuyAllWindow::Animate() {
    const long elapsed = ui.ElapsedSince(ui.timers[0]);
    if (elapsed < 0) return;
    for (IconWidget* c : creature_)
        if (c) c->NextRandomFrame(*ui.rng);
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    const uint32_t passed = ui.Time() - ui.timers[0];
    ui.timers[0] += int32_t(passed) < int32_t(kFrameTime) ? kFrameTime : passed;
}

int HdBuyAllWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    if (msg.id == kMsgMouseMove) {
        Hover(msg);
        return kConsume;
    }
    if (msg.id == kMsgWidget && msg.codeX == kEvDeselect) {
        const int id = msg.codeY;
        if (id == kBuy || id == kCancel) {
            bought = bought || id == kBuy;
            return ExitDialog(msg);
        }
        if (id == kAll) {
            order.All();
            for (int i = kLevels - 1; i >= 0; --i)
                if (order.has[size_t(i)]) Refresh(i);
        } else if (id >= kCreature0 && id < kCreature0 + kLevels) {
            Toggle(id - kCreature0);
        } else if (id >= kNone0 && id < kNone0 + kLevels) {
            SetAmount(id - kNone0, 0);
        } else if (id >= kMost0 && id < kMost0 + kLevels) {
            SetAmount(id - kMost0, order.Max(id - kMost0));
        }
    }
    Animate();
    return result;
}

void HdBuyAllWindow::Run() {
    DoModal(false);
    if (bought && mayBuy_) order.Pay(buyer_);
}

void RunHdBuyAll(ScreenWorld& world, const town::hdbuy::Buyer& buyer) {
    if (int32_t(buyer.town->owner) != world.localPlayer) return;
    HdBuyAllWindow window(world, buyer);
    window.Run();
}

}  // namespace h3::ui::screens
