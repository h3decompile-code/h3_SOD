#include "h3/ui/menu/custom_campaign.h"


#include <memory>
#include <string>

#include "h3/combat/ai_order.h"
#include "h3/content/text.h"
#include "h3/mod/options.h"
#include "h3/ui/menu/campaign_window.h"
#include "h3/ui/sprite.h"

namespace h3::ui::menu {

namespace {
constexpr int kWhite = 4, kWhiteHighlight = 5, kHeadingHighlight = 8;
constexpr int kCustomCampaign = 20;  // selectCampaign's index of a custom campaign

CustomCampaignWindow* g_customWindow = nullptr;
const RegisterWindowGlobal kRegister_g_customWindow(&g_customWindow);

// HD.UI.HiRezCore (HD.SoD's hook ENG 0x482102 -> HD_SOD 0x01014020 and its patches 0x482152..0x482627): a window
// smaller than the screen, hd_camcu.pcx (773 x 587) at (12, 4) with the game's own shadow, the picture not drawn
// before the window shows itself, the buttons 7 pixels higher, the counts' column at 17, the slider 4 pixels higher
// and one shorter. At every size.
constexpr const char* kHdPicture = "hd_camcu.pcx";
bool Hd(Ui& ui) { return ui.HdPictureAnySize("CamCust.pcx", kHdPicture) == std::string(kHdPicture); }
CustomCampaignWindow::Place PlaceOf(Ui& ui) {
    if (!Hd(ui)) return {};
    mod::NoteChange("HD.UI.HiRezCore: the custom campaigns' window");
    return CustomCampaignWindow::HdPlace();
}

void Hide(Widget* w) { w->SendMessage(kCmdClearStatus, kStActive | kStDrawn); }
void Show(Widget* w) { w->SendMessage(kCmdSetStatus, kStActive | kStDrawn); }
}  // namespace

CustomCampaignWindow::Place CustomCampaignWindow::HdPlace() {
    constexpr int kX = 12, kY = 4, kWidth = 0x305, kHeight = 0x24b;  // hd_camcu.pcx's size
    constexpr int kButtons = 0x210, kCount = 0x11, kSlider = 0x58, kSliderHeight = 0x1df;
    return {kX, kY, kWidth, kHeight, kWinSaveBackground | kWinShadowed, kButtons, kCount, kSlider, kSliderHeight};
}

// TCustomCampaignWindow::TCustomCampaignWindow GOG 0x4827b0
CustomCampaignWindow::CustomCampaignWindow(CustomCampaignWorld& w)
    : CustomCampaignWindow(w, PlaceOf(*w.menu->screens->ui)) {}

CustomCampaignWindow::CustomCampaignWindow(CustomCampaignWorld& w, const Place& p)
    : WindowEx(*w.menu->screens->ui, p.x, p.y, p.w, p.h, p.type), world(w) {
    g_customWindow = this;
    constexpr int kTitleX = 25, kTitleY = 23, kTitleW = 366, kTitleH = 22;
    constexpr int kBeginX = 414, kBackX = 584, kButtonW = 166, kButtonH = 40;
    constexpr int kRowsY = 122, kRowH = 25, kCountW = 30, kCountH = 23, kCountId = 118, kCountAlign = 2;
    constexpr int kSliderX = 376, kSliderW = 16, kSliderSteps = 2;
    int widgetId = 200;
    const bool hd = p.w != Place{}.w;
    BitmapBorder* border =
        Own(std::make_unique<BitmapBorder>(ui, 0, 0, p.w, p.h, widgetId++, hd ? kHdPicture : "CamCust.pcx", kPictureBorder));
    if (border->image && !hd) DrawPcx8(border->image->pcx, 0, 0, kScreenWidth, kScreenHeight, ui.Screen(), 0, 0, false);
    // HD takes the title from its texts (SelectCampaign of its language file).
    const std::string title = hd ? content::CoreGameText("hd.customCampaign.title") : "Select a Campaign";
    Own(std::make_unique<TextWidget>(ui, kTitleX, kTitleY, kTitleW, kTitleH, title.c_str(), "medfont.fnt", kHeadingHighlight, widgetId++, 1, 0, kTextKind));
    Own(std::make_unique<FuncButton>(ui, kBeginX, p.buttonY, kButtonW, kButtonH, widgetId++, "scnrbeg.def", &CustomCampaignWindow::BeginHandler, 0, 1));
    FuncButton* back = Own(std::make_unique<FuncButton>(ui, kBackX, p.buttonY, kButtonW, kButtonH, widgetId++, "scnrback.def",
                                                        &CustomCampaignWindow::BackHandler, 0, 1));
    back->SetHotkey(1);
    selectedName = Own(std::make_unique<TextWidget>(ui, 422, 46, 324, 30, "", "bigfont.fnt", kHeadingHighlight, widgetId++, 0, 0, kTextKind));
    description = Own(std::make_unique<TextScroller>(ui, "", 423, 107, 323, 393, "smalfont.fnt", kWhite, Slider::kBlue));
    for (int i = 0; i < kRows; ++i) {
        names[size_t(i)] = Own(std::make_unique<TextWidget>(ui, 58, kRowsY + i * kRowH, 317, kRowH, "", "smalfont.fnt", kWhite, 100 + i, 1, 0, kTextKind));
        Hide(names[size_t(i)]);
        counts[size_t(i)] =
            Own(std::make_unique<TextWidget>(ui, p.countX, kRowsY + i * kRowH, kCountW, kCountH, "", "smalfont.fnt", kWhite, kCountId + i,
                                             kCountAlign, 0, kTextKind));
        Hide(counts[size_t(i)]);
    }
    campaignSlider = Own(std::make_unique<Slider>(ui, kSliderX, p.sliderY, kSliderW, p.sliderH, widgetId, kSliderSteps, &CustomCampaignWindow::SliderMoved,
                                                  Slider::kBlue, kRows, false));
    Hide(campaignSlider);
    firstVisible = 0;
    selected = 0;
    AddWidgetsToMessageStream();
    LoadCampaignList();
    lastClickTime = ui.Time();
}

// TCustomCampaignWindow::~TCustomCampaignWindow GOG 0x482f10
CustomCampaignWindow::~CustomCampaignWindow() {
    g_customWindow = nullptr;
    DeleteWidgets();
}

void CustomCampaignWindow::LoadCampaignList() {
    const std::vector<std::string> files = world.host->CampaignFiles();
    if (files.empty()) return;
    for (const std::string& f : files) {
        bool refused = false;
        // host: LoadCampaign - TCampaignBrief::CampaignHeaderStruct::CampaignHeaderStruct GOG 0x4885d0 (the file's header)
        std::optional<CustomCampaignEntry> e = world.host->LoadCampaign(f, refused);
        // not ported: freeData GOG 0x4887e0 - memory only (the header's file bytes; the entry keeps only its texts).
        if (refused) world.menu->screens->Refuse(__LINE__);
        if (!e || e->numMaps == 0) continue;
        headers.push_back(*e);
    }
    // Inlined here: CampaignHeaderPointerLess::operator() GOG 0x483240 (the lambda: the names' order)
    combat::Vc6Sort(headers, [](const CustomCampaignEntry& a, const CustomCampaignEntry& b) { return a.name < b.name; });
    if (headers.size() > size_t(kRows)) {
        Show(campaignSlider);
        campaignSlider->SetResolution(int(headers.size()) - (kRows - 1));
    }
    UpdateList();
}

void CustomCampaignWindow::UpdateList() {
    // The rows read the host's CustomCampaignEntry, filled from the loaded header when the list was read:
    // Inlined here: CampaignHeaderStruct::getCampaignName GOG 0x45a520 (entry.name, the header's name string).
    // Inlined here: CampaignHeaderStruct::getCampaignDescription GOG 0x45a660 (entry.description).
    // Inlined here: CampaignHeaderStruct::getNumMaps GOG 0x488850 (entry.numMaps = campaign::NumMaps of the header).
    // Inlined here: formatString GOG 0x50c600 with "%i" (std::to_string of the count).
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
    // host: Time — GameTime::get GOG 0x4f82e0 (Ui::Time / ElapsedSince / IsPast: the app's clock)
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
    // Inlined here: TCampaignBrief::CampaignHeaderStruct::getFileName GOG 0x483740 (headers[index].fileName)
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
