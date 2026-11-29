#include "h3/ui/menu/custom_campaign.h"

#include <memory>

#include "h3/combat/ai_order.h"
#include "h3/ui/menu/campaign_window.h"
#include "h3/ui/sprite.h"

namespace h3::ui::menu {

namespace {
constexpr int kWhite = 4, kWhiteHighlight = 5, kHeadingHighlight = 8;
constexpr int kCustomCampaign = 20;  // selectCampaign's index of a custom campaign

CustomCampaignWindow* g_customWindow = nullptr;
const RegisterWindowGlobal kRegister_g_customWindow(&g_customWindow);

void Hide(Widget* w) { w->SendMessage(kCmdClearStatus, kStActive | kStDrawn); }
void Show(Widget* w) { w->SendMessage(kCmdSetStatus, kStActive | kStDrawn); }
}  // namespace

CustomCampaignWindow::CustomCampaignWindow(CustomCampaignWorld& w) : WindowEx(*w.menu->screens->ui, 0, 0, 800, 600, 0), world(w) {
    g_customWindow = this;
    int widgetId = 200;
    BitmapBorder* border = Own(std::make_unique<BitmapBorder>(ui, 0, 0, 800, 600, widgetId++, "CamCust.pcx", 0x800));
    if (border->image) DrawPcx8(border->image->pcx, 0, 0, 800, 600, ui.Screen(), 0, 0, false);
    Own(std::make_unique<TextWidget>(ui, 25, 23, 366, 22, "Select a Campaign", "medfont.fnt", kHeadingHighlight, widgetId++, 1, 0, 8));
    Own(std::make_unique<FuncButton>(ui, 414, 535, 166, 40, widgetId++, "scnrbeg.def", &CustomCampaignWindow::BeginHandler, 0, 1));
    FuncButton* back =
        Own(std::make_unique<FuncButton>(ui, 584, 535, 166, 40, widgetId++, "scnrback.def", &CustomCampaignWindow::BackHandler, 0, 1));
    back->SetHotkey(1);
    selectedName = Own(std::make_unique<TextWidget>(ui, 422, 46, 324, 30, "", "bigfont.fnt", kHeadingHighlight, widgetId++, 0, 0, 8));
    description = Own(std::make_unique<TextScroller>(ui, "", 423, 107, 323, 393, "smalfont.fnt", kWhite, Slider::kBlue));
    for (int i = 0; i < kRows; ++i) {
        names[size_t(i)] = Own(std::make_unique<TextWidget>(ui, 58, 122 + i * 25, 317, 25, "", "smalfont.fnt", kWhite, 100 + i, 1, 0, 8));
        Hide(names[size_t(i)]);
        counts[size_t(i)] = Own(std::make_unique<TextWidget>(ui, 26, 122 + i * 25, 30, 23, "", "smalfont.fnt", kWhite, 118 + i, 2, 0, 8));
        Hide(counts[size_t(i)]);
    }
    campaignSlider = Own(std::make_unique<Slider>(ui, 376, 92, 16, 480, widgetId, 2, &CustomCampaignWindow::SliderMoved,
                                                  Slider::kBlue, kRows, false));
    Hide(campaignSlider);
    firstVisible = 0;
    selected = 0;
    AddWidgetsToMessageStream();
    LoadCampaignList();
    lastClickTime = ui.Time();
}

CustomCampaignWindow::~CustomCampaignWindow() {
    g_customWindow = nullptr;
    DeleteWidgets();
}

void CustomCampaignWindow::LoadCampaignList() {
    const std::vector<std::string> files = world.host->CampaignFiles();
    if (files.empty()) return;
    for (const std::string& f : files) {
        bool refused = false;
        std::optional<CustomCampaignEntry> e = world.host->LoadCampaign(f, refused);
        if (refused) world.menu->screens->Refuse(__LINE__);
        if (!e || e->numMaps == 0) continue;
        headers.push_back(*e);
    }
    combat::Vc6Sort(headers, [](const CustomCampaignEntry& a, const CustomCampaignEntry& b) { return a.name < b.name; });
    if (headers.size() > size_t(kRows)) {
        Show(campaignSlider);
        campaignSlider->SetResolution(int(headers.size()) - (kRows - 1));
    }
    UpdateList();
}

void CustomCampaignWindow::UpdateList() {
    int i;
    for (i = 0; i < kRows && size_t(i) < headers.size() + size_t(firstVisible); ++i) {
        if (size_t(firstVisible + i) >= headers.size()) {
            world.menu->screens->Refuse(__LINE__);  // the original reads past the list (its loop adds firstVisible)
            break;
        }
        const CustomCampaignEntry& h = headers[size_t(firstVisible + i)];
        names[size_t(i)]->SetText(h.name.c_str());
        counts[size_t(i)]->SetText(std::to_string(h.numMaps).c_str());
        names[size_t(i)]->color = i == selected ? kWhiteHighlight : kWhite;
        counts[size_t(i)]->color = kWhiteHighlight;
        Show(names[size_t(i)]);
        Show(counts[size_t(i)]);
    }
    for (; i < kRows; ++i) {
        Hide(names[size_t(i)]);
        Hide(counts[size_t(i)]);
    }
    const size_t index = size_t(selected + firstVisible);
    if (index >= headers.size()) {
        description->SetText("");
    } else {
        selectedName->SetText(headers[index].name.c_str());
        description->SetText(headers[index].description.c_str());
    }
}

int CustomCampaignWindow::OnWidgetDeselect(int id, bool& exitFlag) {
    if (id < 100 || id > 135) return 0;
    selected = id >= 118 ? id - 118 : id - 100;
    if (ui.ElapsedSince(lastClickTime) < 400 && AcceptSelection()) {
        exitFlag = true;
        ui.wm->dialogReturn = 1;
        return 1;
    }
    lastClickTime = ui.Time();
    UpdateList();
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return 1;
}

bool CustomCampaignWindow::AcceptSelection() {
    const size_t index = size_t(selected + firstVisible);
    if (index >= headers.size()) return false;
    SelectCampaign(*world.campaign, kCustomCampaign, headers[index].fileName.c_str(), headers[index].scenarioCount);
    return true;
}

int CustomCampaignWindow::BeginHandler(Message& msg) {
    if (msg.codeX == kEvDeselect && !(msg.qualifier & kModRight) && g_customWindow->AcceptSelection()) {
        msg.id = kMsgWidget;
        msg.codeY = 1;
        msg.codeX = kEvEndDialog;
        return kForward;
    }
    return 0;
}

int CustomCampaignWindow::BackHandler(Message& msg) {
    if (msg.codeX == kEvDeselect && !(msg.qualifier & kModRight)) {
        msg.id = kMsgWidget;
        msg.codeY = 0;
        msg.codeX = kEvEndDialog;
        return kForward;
    }
    return kConsume;
}

void CustomCampaignWindow::SliderMoved(int state, Window* window) {
    CustomCampaignWindow* w = static_cast<CustomCampaignWindow*>(window);
    w->firstVisible = state;
    w->UpdateList();
    w->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

}  // namespace h3::ui::menu
