#include "h3/ui/menu/campaign_window.h"

#include <cstdio>
#include <cstdlib>
#include <memory>

#include "h3/ui/menu/menu_system_options.h"
#include "h3/ui/screens/sodsp_options_window.h"

namespace h3::ui::menu {

namespace {
// g_campaignFileNames 0x66cadc.
constexpr const char* kCampaignFiles[20] = {
    "Good1.h3c",  "Good2.h3c",   "Neutral1.h3c", "Good3.h3c", "Evil1.h3c", "Evil2.h3c",  "Secret1.h3c",
    "AB.h3c",     "blood.h3c",   "slayer.h3c",   "festival.h3c", "fool.h3c", "fire.h3c", "crag.h3c",
    "yog.h3c",    "gem.h3c",     "gelu.h3c",     "sandro.h3c", "final.h3c", "secret.h3c"};
// g_campaignPreviews 0x66c498 (0x50 each; the Bink state they keep is the video's).
struct Preview {
    int video, x, y, textX, textY, textWidth;
    const char* image;
    int widgetId;
};
constexpr Preview kPreviews[20] = {
    {7, 90, 72, 58, 192, 270, "campgd1s.pcx", 108},   {8, 42, 244, 8, 364, 270, "campgd2s.pcx", 109},
    {10, 313, 244, 276, 364, 270, "campneus.pcx", 110}, {9, 33, 414, 0, 532, 270, "campgd3s.pcx", 111},
    {11, 539, 72, 504, 192, 270, "campev1s.pcx", 112}, {12, 585, 244, 565, 364, 235, "campev2s.pcx", 113},
    {13, 404, 414, 368, 532, 270, "campscts.pcx", 114}, {14, 90, 72, 58, 192, 270, "camp1ab7.pcx", 115},
    {15, 539, 72, 504, 192, 270, "Camp1DB2.pcx", 116}, {16, 42, 244, 8, 364, 270, "camp1ds1.pcx", 117},
    {17, 313, 244, 276, 364, 270, "camp1fl3.pcx", 118}, {18, 33, 414, 0, 532, 270, "camp1fw1.pcx", 119},
    {19, 585, 244, 565, 364, 235, "camp1pf2.pcx", 120}, {20, 42, 244, 8, 364, 270, "camphs1.pcx", 121},
    {21, 585, 244, 565, 364, 235, "campbb1.pcx", 122}, {22, 90, 72, 58, 192, 270, "campnb1.pcx", 123},
    {23, 539, 72, 504, 192, 270, "campel1.pcx", 124}, {24, 313, 244, 276, 364, 270, "camprn1.pcx", 125},
    {25, 33, 414, 0, 532, 270, "campua1.pcx", 126},   {26, 404, 414, 368, 532, 270, "campsp1.pcx", 127}};
constexpr int kPreviewWidth = 200, kPreviewHeight = 116;
constexpr int kAbSealed = 11;
constexpr int kHelpCampaignWindow = 12;  // Help.txt: g_campaignWindowHelp
constexpr int kHeadingHighlight = 8;

CampaignWindow* g_campaignWindow = nullptr;  // 0x694e2c
const RegisterWindowGlobal kRegister_g_campaignWindow(&g_campaignWindow);

void Hide(Widget* w) { w->SendMessage(kCmdClearStatus, kStActive | kStDrawn); }
void Show(Widget* w) { w->SendMessage(kCmdSetStatus, kStActive | kStDrawn); }
}  // namespace

void SelectCampaign(campaign::CampaignState& c, int index, const char* file, int scenarioCount) {
    // not called here: CampaignHeaderStruct::load GOG 0x488880 - the caller's host->ScenarioCount reads the header
    // (scenarioCount).
    // not ported: freeData GOG 0x4887e0 - memory only (the local header's destructor; the host's bytes are a vector).
    c.results.clear();
    c.currentCampaign = index;
    c.currentMap = 0;
    c.crossoverIndex = -1;
    c.fileName = file;
    c.heroPools.clear();
    for (int i = 0; i < scenarioCount; ++i) c.results.push_back(campaign::ScenarioResult{});
}

// TCampaignWindow::TCampaignWindow GOG 0x45ea40
CampaignWindow::CampaignWindow(CampaignWorld& w, bool newGame, int set)
    : Window(*w.menu->screens->ui, 0, 0, 800, 600, 0), world(w) {
    g_campaignWindow = this;
    hdLook = kHdMenu;
    campaign::CampaignState& c = *w.campaign;
    // Inlined here: SCampaign::SCampaign GOG 0x489500 (CampaignState{}'s member initializers, assigned when newGame).
    if (newGame) c = campaign::CampaignState{};
    const auto done = [&](int i) { return c.completed[size_t(i)] != 0; };
    int last = 0;
    switch (set) {
    case kRoE:
        firstCampaign = 0;
        available[0] = available[2] = available[4] = 1;
        if (done(0) && done(2) && done(4)) available[1] = available[5] = 1;
        if (done(1) && done(5)) available[3] = 1;
        if (done(3)) available[6] = 1;
        last = 6;
        break;
    case kAB:
        firstCampaign = 7;
        for (int i : {7, 8, 9, 10, 12, kAbSealed}) available[size_t(i)] = 1;
        for (int chain = 7; chain <= 12; ++chain)
            if (!done(chain) && chain != kAbSealed) {
                available[kAbSealed] = 0;
                break;
            }
        last = 12;
        break;
    case kSoD:
        firstCampaign = 13;
        for (int i : {13, 14, 15, 16}) available[size_t(i)] = 1;
        if (done(13) && done(14) && done(15) && done(16)) available[17] = 1;
        if (done(17)) available[18] = 1;
        if (done(18)) available[19] = 1;
        last = 19;
        break;
    default:
        w.menu->screens->Refuse(__LINE__);  // `last` as the stack had it
        break;
    }
    Own(std::make_unique<BitmapBorder16>(ui, 0, 0, 800, 600, kBackground, set == kSoD ? "campbkx2.pcx" : "campback.pcx", kPictureBorder));
    Own(std::make_unique<Button>(ui, 658, 480, 132, 106, kCancel, "cmpscan.def", 0, 1, false, 0, kButtonStyle));
    for (int row = 0; row < 20; ++row) {
        if (!available[size_t(row)]) continue;
        const Preview& p = kPreviews[row];
        // Inlined here: TCampaignWindow::openPreview GOG 0x45e7c0 (the video, its kept state, the picture)
        world.menu->Screens().VideoOpen(p.video, p.x, p.y, kPreviewWidth, kPreviewHeight, 1, 0, 1);
        w.host->PreviewKeep(row);
        BitmapBorder16* picture =
            Own(std::make_unique<BitmapBorder16>(ui, p.x, p.y, kPreviewWidth, kPreviewHeight, p.widgetId, p.image, kPictureBorder));
        if (!picture->image) w.menu->screens->Refuse(__LINE__);  // the resource manager's error box (a game without it)
    }
    if ((set == kRoE && !available[6]) || set == kAB || (set == kSoD && !available[19]))
        Own(std::make_unique<BitmapBorder16>(ui, 385, 401, 238, 143, kBackground, "campnosc.pcx", kPictureBorder));
    if (!available[kAbSealed] && set == kAB)
        Own(std::make_unique<BitmapBorder16>(ui, 30, 414, 204, 119, kBackground, "camp1fwX.pcx", kPictureBorder));
    const game::GameTexts& texts = w.menu->screens->db->texts;
    for (int i = firstCampaign; i <= last; ++i) {
        const Preview& p = kPreviews[i];
        if (done(i))
            Own(std::make_unique<BitmapBorder>(ui, p.x + 6, p.y + 74, 42, 40, i - firstCampaign + kCheckFirst, "CampChk.pcx", kPictureBorder));
        Own(std::make_unique<TextWidget>(ui, p.textX, p.textY, p.textWidth, 34,
                                         screens::HelpText(texts, kHelpCampaignWindow, i + 1, false), "medfont.fnt",
                                         kHeadingHighlight, i - firstCampaign + kPreviewFirst, 5, 0, kTextKind));
    }
    for (Widget* wd : widgets) AddWidget(wd, -1);
    HideText();
}

// TCampaignWindow::~TCampaignWindow GOG 0x45f210
CampaignWindow::~CampaignWindow() {
    world.host->PreviewsClose();
    g_campaignWindow = nullptr;
    DeleteWidgets();
}

void CampaignWindow::HideText() {
    for (int line = kPreviewFirst; line <= kPreviewLast; ++line)
        if (Widget* text = GetWidget(line)) Hide(text);
}

void CampaignWindow::DoModal(bool) {
    world.menu->Screens().StartMusic("MainMenu");
    ui.wm->DoDialog(this, &CampaignWindow::CampaignHandler, 0);
}

int CampaignWindow::CampaignHandler(Message& msg) {
    CampaignWindow* w = g_campaignWindow;
    CampaignWorld& cw = w->world;
    Ui& ui = w->ui;
    screens::SodSpOptionsKey(cw.menu->Screens(), msg, kMsgKeyUp);
    bool exitFlag = false;
    if (cw.host->PreviewNeedsUpdate()) {
        w->DrawWindow(false, 0x80, 0x86);
        int x = 0, y = 0, width = 0, height = 0;
        cw.host->PreviewRect(x, y, width, height);
        ui.wm->UpdateScreen(x, y, width, height);
    }
    if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvDeselect) {
            const int id = msg.codeY;
            if (id >= kCampaignFirst && id <= kCampaignLast) {
                const int index = id - kCampaignFirst;
                const std::optional<int> count = cw.host->ScenarioCount(kCampaignFiles[index]);
                if (!count) cw.menu->screens->Refuse(__LINE__);
                SelectCampaign(*cw.campaign, index, kCampaignFiles[index], count ? *count : 0);
                cw.host->PreviewPause();
                exitFlag = true;
            } else if (id == kCancel) {
                exitFlag = true;
            }
        }
    } else if (msg.id == kMsgKeyDown) {
        if (msg.codeX == kKeyEscape) {
            exitFlag = true;
            msg.codeY = kCancel;
        }
    } else if (msg.id == kMsgMouseMove) {
        const int hover = w->FindWidget(msg.mouseX, msg.mouseY);
        if (hover != cw.lastHover) {
            cw.lastHover = hover;
            if (hover >= kCampaignFirst && hover <= kCampaignLast) {
                w->HideText();
                Show(w->GetWidget(hover - w->firstCampaign - 7));
                cw.host->PreviewPlay(hover - kCampaignFirst);
            } else {
                cw.host->PreviewPause();
                w->HideText();
            }
            w->GetWidget(kCancel)->SendMessage(hover == kCancel ? kCmdSetStatus : kCmdClearStatus, kStHighlighted);
            w->DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
            ui.wm->UpdateScreen();
        }
    }
    if (!exitFlag) return kConsume;
    msg.id = kMsgWidget;
    ui.wm->dialogReturn = msg.codeY;
    msg.codeY = kEvEndDialog;
    msg.codeX = kEvEndDialog;
    return kForward;
}

// ---- TCampaignSetWindow (campaign.cpp) ----

namespace {
CampaignSetWindow* g_campaignSetWindow = nullptr;
const RegisterWindowGlobal kRegister_g_campaignSetWindow(&g_campaignSetWindow);
constexpr int kHelpSod = 735, kHelpArm = 725, kHelpRoe = 726, kHelpCus = 727, kHelpExit = 728;

// The plates' callbacks 0x457280 / 0x4572f0 / 0x457360 / 0x4573d0 / 0x457440: a right click shows the plate's help
// (normalDialog type 4), a left release ends the window with the plate's result.
int PlateHandler(Message& msg, int help, int result) {
    MenuWorld& w = g_campaignSetWindow->world;
    if (msg.codeX == kEvRightSelect) {
        screens::NormalDialogArgs a;
        a.text = w.screens->General(help);
        a.type = 4;
        w.Screens().NormalDialog(a);
        return kConsume;
    }
    if (msg.codeX == kEvDeselect && !(msg.qualifier & kModRight)) {
        msg.id = kMsgWidget;
        msg.codeY = result;
        msg.codeX = kEvEndDialog;
        return kForward;
    }
    return 0;
}
int SodHandler(Message& m) { return PlateHandler(m, kHelpSod, CampaignSetWindow::kSod); }
int ArmHandler(Message& m) { return PlateHandler(m, kHelpArm, CampaignSetWindow::kAb); }
int RoeHandler(Message& m) { return PlateHandler(m, kHelpRoe, CampaignSetWindow::kRoe); }
int CusHandler(Message& m) { return PlateHandler(m, kHelpCus, CampaignSetWindow::kCustom); }
int ExitHandler(Message& m) { return PlateHandler(m, kHelpExit, CampaignSetWindow::kCancel); }
}  // namespace

// TCampaignSetWindow::TCampaignSetWindow GOG 0x456ec0
CampaignSetWindow::CampaignSetWindow(MenuWorld& w, int videoGameState) : Window(*w.screens->ui, 0, 0, 800, 600, 0), world(w) {
    g_campaignSetWindow = this;
    hdLook = kHdMenu;
    // HD's window is not cut at the 800x600 picture: the Russian plates reach past it, over the frame.
    if (ui.hd) fullScreen = true, x = Layout().centerX, y = Layout().centerY;
    hasAb = videoGameState == 3;
    widgets.reserve(4);
    // The three tables g_campaignSetRoeRect / CusRect / ExitRect 0x63bbf0 and the constructor's own numbers. The
    // MegaPack's handler (HiHook 0x456ba0) sets the places of the ids 100 and 101 after the constructor: without
    // Armageddon's Blade id 101 is the Restoration of Erathia plate, which so gets the Blade's place.
    const MenuPlaces& p = PlacesOf(w.state->layout);
    const MenuRect& second = p.setAb;
    const MenuRect& roe = !hasAb && w.state->layout == MenuLayout::MegaPack ? second : p.setRoe;
    constexpr int kScanS = 0x1f, kScanA = 0x1e, kScanR = 0x13, kScanC = 0x2e;  // the plates' keys
    int id = kSodPlate;
    Own(std::make_unique<FuncButton>(ui, p.setSod.x, p.setSod.y, p.setSod.w, p.setSod.h, id++, "CSSsod.def", &SodHandler, 0, 1))->SetHotkey(kScanS);
    if (hasAb) Own(std::make_unique<FuncButton>(ui, second.x, second.y, second.w, second.h, id++, "CSSarm.def", &ArmHandler, 0, 1))->SetHotkey(kScanA);
    Own(std::make_unique<FuncButton>(ui, roe.x, roe.y, roe.w, roe.h, id++, "CSSroe.def", &RoeHandler, 0, 1))
        ->SetHotkey(kScanR);
    Own(std::make_unique<FuncButton>(ui, p.setCustom.x, p.setCustom.y, p.setCustom.w, p.setCustom.h, id++, "CSScus.def", &CusHandler, 0, 1))
        ->SetHotkey(kScanC);
    Own(std::make_unique<FuncButton>(ui, p.setExit.x, p.setExit.y, p.setExit.w, p.setExit.h, id, "CSSexit.def", &ExitHandler, 0, 1))
        ->SetHotkey(1);
    AddWidgetsToMessageStream();
}

// TCampaignSetWindow::~TCampaignSetWindow GOG 0x457230
CampaignSetWindow::~CampaignSetWindow() {
    DeleteWidgets();
    g_campaignSetWindow = nullptr;
}

void CampaignSetWindow::DoModal(bool) {
    world.Screens().StartMusic("MainMenu");
    ui.wm->DoDialog(this, &CampaignSetWindow::SetHandler, 0);
}

// heroWindowHandler: the window's handleMessage.
int CampaignSetWindow::SetHandler(Message& msg) { return g_campaignSetWindow->HandleMessage(msg); }

constexpr MenuRect kPlatesUpdate = {482, 9, 308, 562};
int CampaignSetWindow::HandleMessage(Message& msg) {
    screens::SodSpOptionsKey(world.Screens(), msg, kMsgKeyUp);
    SystemOptionsHook(world, msg);
    bool hoverChanged = false;
    ui.host->PollSound();
    if (msg.id == kMsgMouseMove) {
        const int hovered = FindWidget(msg.mouseX, msg.mouseY);
        int& last = world.state->campaignSetHover;
        if (hovered != last) {
            hoverChanged = true;
            if (last != -1) GetWidget(last)->SendMessage(kCmdClearStatus, kStHighlighted);
            if (hovered != -1) GetWidget(hovered)->SendMessage(kCmdSetStatus, kStHighlighted);
            last = hovered;
        }
    }
    if (world.host->VideoNeedsUpdate() || hoverChanged) {
        DrawWindow(false, kSodPlate, hasAb ? kSodPlate + 4 : kSodPlate + 3);
        using Hd = HdMenuColumn;
        if (ui.hd) ui.wm->UpdateScreen(x + Hd::kX, y + Hd::kY, Hd::kW, Hd::kH);
        else ui.wm->UpdateScreen(kPlatesUpdate.x, kPlatesUpdate.y, kPlatesUpdate.w, kPlatesUpdate.h);
        const WindowManager::CentredScope centred(*ui.wm);  // the video lies on the 800x600
        world.host->VideoDrawRects();
    }
    return kConsume;
}

}  // namespace h3::ui::menu
