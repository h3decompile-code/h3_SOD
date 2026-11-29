#include "h3/ui/screens/view_world.h"

#include <algorithm>

namespace h3::ui::screens {

namespace {
constexpr int kHeading = 7;  // font::HEADING
// genrltxt.txt: the title, the legend's lines.
constexpr int kTextViewWorld = 612;
constexpr float kScaleFar = 7.68f, kScaleMid = 11.84f, kScaleFull = 16.0f;  // VIEW_WORLD_TILE_SCALE_*
constexpr int kLevelButtonClick = 13;  // the func button's click code

ViewWorldWindow* g_viewWorld = nullptr;  // the handlers' window (msg.m_window in the original)
const RegisterWindowGlobal kRegister_g_viewWorld(&g_viewWorld);

// viewWorldSurfaceHandler GOG 0x5fbdf0 / viewWorldUndergroundHandler GOG 0x5fbec0.
int LevelHandler(Message& msg, int z) {
    if (msg.codeX != kLevelButtonClick || (msg.qualifier & kModRight)) return 0;
    g_viewWorld->SetLevel(z);
    return 1;
}
int SurfaceHandler(Message& msg) { return LevelHandler(msg, 0); }
int UndergroundHandler(Message& msg) { return LevelHandler(msg, 1); }

void Hide(Widget* w) { w->SendMessage(kCmdClearStatus, kStActive | kStDrawn); }
void Show(Widget* w) { w->SendMessage(kCmdSetStatus, kStActive | kStDrawn); }
}  // namespace

// TViewWorldWindow::TViewWorldWindow GOG 0x5fa600 (CAdvPopup 0x41b040, bitmapBorder, border, textWidget, iconWidget,
// button and type_func_button are ours; ResourceManager::del_Spr_from_Cache only empties the sprite cache).
ViewWorldWindow::ViewWorldWindow(ScreenWorld& w, ViewWorldHost& h, int z) : AdvPopup(w, 0, 0, 800, 600, 0), host(h), originZ(z) {
    // bitmapBorder 0x4502d0, border 0x44ff10, textWidget 0x5bc280, iconWidget 0x4ea720, button 0x455ef0,
    // type_func_button 0x456d30 and the vector's 0x404140 / 0x48d940 / 0x54d120 are ours; memError 0x4f42c0 cannot
    // happen; game::getLocalPlayerGamePos 0x4cea20 is the world's.
    Ui& u = *w.ui;
    g_viewWorld = this;
    widgets.reserve(40);
    Own(std::make_unique<BitmapBorder>(u, 607, 195, 190, 381, 14, "VWorld.pcx", 0x800));
    Own(std::make_unique<Border>(u, 630, 26, 144, 144, kRadar, 1));
    Own(std::make_unique<TextWidget>(u, 608, 194, 188, 49, w.General(kTextViewWorld), "bigfont.fnt", kHeading, 15, 1, 0, 8));
    const int firstFrame = w.localPlayer * 19;
    static const int kSymbols[19][2] = {{612, 254}, {612, 274}, {612, 294}, {612, 314}, {612, 334}, {612, 378}, {612, 398},
                                        {612, 418}, {612, 438}, {612, 458}, {612, 478}, {612, 498}, {761, 378}, {761, 398},
                                        {761, 418}, {761, 438}, {761, 458}, {761, 478}, {761, 498}};
    for (int k = 0; k < 19; ++k)
        Own(std::make_unique<IconWidget>(u, kSymbols[k][0], kSymbols[k][1], 32, 32, 21, "VWsymbol.def", firstFrame + k, 0,
                                         false, 0, 16));
    // {x, y, w, h, line, id, justify}.
    static const int kLegend[14][7] = {
        {650, 260, 130, 20, 613, 0, 4},  {650, 280, 130, 20, 614, 1, 4},  {650, 300, 130, 20, 615, 2, 4},
        {650, 320, 130, 20, 616, 3, 4},  {650, 340, 130, 20, 617, 4, 4},  {614, 368, 60, 18, 618, 12, 0},
        {722, 368, 70, 18, 619, 13, 2},  {648, 384, 120, 20, 620, 6, 5},  {648, 404, 120, 20, 621, 7, 5},
        {648, 424, 120, 20, 622, 8, 5},  {648, 444, 120, 20, 623, 9, 5},  {648, 464, 120, 20, 624, 10, 5},
        {648, 484, 120, 20, 625, 11, 5}, {648, 504, 120, 20, 626, 5, 5}};
    for (const auto& l : kLegend)
        Own(std::make_unique<TextWidget>(u, l[0], l[1], l[2], l[3], w.General(l[4]), "Calli10R.fnt", kColorPrimary, l[5],
                                         uint32_t(l[6]), 0, 8));
    Own(std::make_unique<Button>(u, 608, 218, 60, 32, kMagnifyFar, "VWMag1.def", 0, 1, false, 2, 2));
    Own(std::make_unique<Button>(u, 671, 218, 60, 32, kMagnifyMid, "VWMag2.def", 0, 1, false, 3, 2));
    Own(std::make_unique<Button>(u, 735, 218, 60, 32, kMagnifyFull, "VWMag4.def", 0, 1, false, 5, 2));
    Own(std::make_unique<BitmapBorder>(u, 611, 537, 68, 34, -1, "box66x32.pcx", 0x800));
    Own(std::make_unique<Button>(u, 612, 538, 66, 32, kPuzzle, "VWPuz.def", 0, 1, false, 25, 2));
    undergroundButton = Own(std::make_unique<FuncButton>(u, 686, 538, 32, 32, -1, "iam010.def", &UndergroundHandler, 0, 1));
    surfaceButton = Own(std::make_unique<FuncButton>(u, 686, 538, 32, 32, -1, "iam003.def", &SurfaceHandler, 0, 1));
    Own(std::make_unique<BitmapBorder>(u, 725, 537, 68, 34, -1, "box66x32.pcx", 0x800));
    Button* ok = Own(std::make_unique<Button>(u, 726, 538, 66, 32, kAccept, "iOkay32.def", 0, 1, false, 1, 2));
    ok->SetHotkey(28);
    for (Widget* wd : widgets) AddWidget(wd, -1);
    BroadcastMessage(kMsgWidget, kCmdSetStatus, kMagnifyMid, kStHighlighted);  // the middle scale's button
    undergroundButton->SendMessage(kCmdSetPlayerColors, w.localPlayer);
    surfaceButton->SendMessage(kCmdSetPlayerColors, w.localPlayer);
    if (originZ == 1 || host.levels == 1) Hide(undergroundButton);
    if (originZ == 0) Hide(surfaceButton);
}

// TViewWorldWindow::~TViewWorldWindow GOG 0x5fbd60 (g_memoryBuffer and g_csVwIcons are the caller's).
ViewWorldWindow::~ViewWorldWindow() {
    DeleteWidgets();  // then CAdvPopup::~CAdvPopup 0x41b120
    g_viewWorld = nullptr;
}

void ViewWorldWindow::SetLevel(int z) {
    originZ = z;
    if (z == 0) {
        Hide(surfaceButton);
        Show(undergroundButton);
        undergroundButton->Draw();
    } else {
        Show(surfaceButton);
        Hide(undergroundButton);
        surfaceButton->Draw();
    }
    DrawMap();
    host.updateRadar(originX, originY, originZ, true);
    ui.wm->UpdateScreen(0, 0, 800, 600);
}

// TViewWorldWindow::init GOG 0x5fc240 (the layout is the host's advmap::ViewWorldInit).
void ViewWorldWindow::Init(int x, int y, int z, bool updateFlag) {
    host.layout(x, y, z, viewableWidth, viewableHeight, originX, originY);
    originZ = z;
    world.host->SetPointer(0, 1);  // mouseManager::setPointer(0, ADVENTURE_SET)
    host.updateRadar(originX, originY, originZ, updateFlag);
    if (host.levels > 1) {
        if (originZ == 1) {
            Hide(undergroundButton);
            Show(surfaceButton);
        } else {
            Hide(surfaceButton);
            Show(undergroundButton);
        }
    }
}

void ViewWorldWindow::DrawMap() {
    host.completeDraw(originX, originY, originZ, viewableWidth, viewableHeight);  // advManager::vwCompleteDraw 0x5fc4c0
}

// TViewWorldWindow::updateViewWorld GOG 0x5fc7a0.
void ViewWorldWindow::UpdateViewWorld(const Message& msg) {
    // advManager::vwCompleteDraw 0x5fc4c0 through DrawMap.
    for (int i = 0; i < 3; ++i) BroadcastMessage(kMsgWidget, kCmdClearStatus, i + 16, 16);
    BroadcastMessage(kMsgWidget, kCmdSetStatus, msg.codeY, 16);
    Init(originX + host.halfWidth, originY + host.halfHeight, originZ, true);
    DrawMap();
    DrawWindow(true, int(0xffff0001), 0xffff);
    ui.wm->UpdateScreen(0, 0, 800, 600);
}

// TViewWorldWindow::updateRadar GOG 0x5fc8f0 (the radar widget's rectangle is the adventure window's).
void ViewWorldWindow::RadarMove(int mrx, int mry, float radarDivisor) {
    // advManager::updateRadar 0x412c40 and vwCompleteDraw 0x5fc4c0 through the host.
    const int rx = 630, ry = 26, rw = 144, rh = 144;
    if (mrx < rx) mrx = rx;
    if (mrx >= rx + rw) mrx = rx + host.mapWidth * 2 - 1;
    if (mry < ry) mry = ry;
    if (mry >= ry + rh) mry = ry + host.mapHeight * 2 - 1;
    originX = int(float(mrx - rx) / radarDivisor) - host.halfWidth;
    originY = int(float(mry - ry) / radarDivisor) - host.halfHeight;
    originX = std::max(originX, 0);
    originY = std::max(originY, 0);
    originX = std::min(originX, host.mapWidth - viewableWidth);
    originY = std::min(originY, host.mapHeight - viewableHeight);
    host.updateRadar(originX, originY, originZ, true);
    DrawMap();
    ui.wm->UpdateScreen(8, 8, 592, 544);
}

// TViewWorldWindow::windowHandler GOG 0x5fcb10 (the ambient music's switch is not modelled).
int ViewWorldWindow::WindowHandler(Message& msg) {
    // not ported: soundManager::musicPlaying 0x59a3f0 and switchAmbientMusic 0x59a1e0 — the music. The puzzle's
    // advManager::viewPuzzle 0x41a7f0 and heroWindowManager::fadeScreen 0x602c50 are the host's; vwCompleteDraw
    // 0x5fc4c0 is DrawMap's.
    const int handled = AdvPopup::WindowHandler(msg);  // CAdvPopup::windowHandler 0x41b1c0
    if (handled) return handled;
    if (msg.id == kMsgKeyDown) {
        if (msg.codeX == kKeyEscape || msg.codeX == 28) {
            ui.wm->dialogReturn = msg.codeY;
            msg.codeX = msg.codeY = kEvEndDialog;
            return kForward;
        }
    } else if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvSelect) {
            if (msg.codeY != kRadar) return kConsume;
            if (viewableWidth == host.mapWidth && viewableHeight == host.mapHeight) return kConsume;
            float divisor;
            switch (host.mapHeight) {
            case 36: divisor = 4.0f; break;
            case 72: divisor = 2.0f; break;
            case 108: divisor = 1.3333f; break;
            default: divisor = 1.0f; break;
            }
            RadarMove(msg.mouseX, msg.mouseY, divisor);
            Message r, save;
            do {
                ui.host->ProcessWindowsMessage();
                save = r = ui.input->GetEvent();
                while (r.id != kMsgLeftUp && r.id != kMsgNone) {
                    if (r.id == kMsgMouseMove) save = r;
                    ui.host->ProcessWindowsMessage();
                    r = ui.input->GetEvent();
                }
                if (save.id == kMsgMouseMove) RadarMove(save.codeX, save.codeY, divisor);
            } while (r.id != kMsgLeftUp);
        } else if (msg.codeX == kEvDeselect) {
            switch (msg.codeY) {
            case kMagnifyFar:
                host.setScale(7, kScaleFar);
                UpdateViewWorld(msg);
                return kConsume;
            case kMagnifyMid:
                host.setScale(11, kScaleMid);
                UpdateViewWorld(msg);
                return kConsume;
            case kMagnifyFull:
                host.setScale(16, kScaleFull);
                UpdateViewWorld(msg);
                return kConsume;
            case kPuzzle:
                host.fadeScreen();
                host.viewPuzzle();
                host.fadeScreen();
                host.redrawAdvScreen();
                DrawWindow(false, int(0xffff0001), 0xffff);
                Init(originX + host.halfWidth, originY + host.halfHeight, originZ, false);
                DrawMap();
                ui.wm->UpdateScreen(0, 0, 800, 600);
                return kConsume;
            case kAccept:
                ui.wm->dialogReturn = msg.codeY;
                msg.codeX = msg.codeY = kEvEndDialog;
                return kForward;
            }
        }
    }
    return kConsume;
}

// advManager::viewWorld's window part (the reveal switch, g_csVwIcons, g_memoryBuffer, the demobilizing, the radar
// and the redraw after are the caller's; the colour cycling is not modelled).
void RunViewWorld(ScreenWorld& w, ViewWorldHost& host, int cx, int cy, int cz, int originZ) {
    host.setScale(11, kScaleMid);
    {
        ViewWorldWindow window(w, host, originZ);  // m_origin.m_z before init: the frame's old bytes
        window.Init(cx, cy, cz, false);
        window.DrawMap();
        window.DoModal(false);
    }
}

}  // namespace h3::ui::screens
