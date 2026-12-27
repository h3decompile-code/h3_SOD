#include "h3/ui/screens/hd_adv_menu.h"

#include <algorithm>

#include "h3/content/text.h"
#include "h3/mod/options.h"
#include "h3/ui/hd_box.h"

namespace h3::ui::screens {

namespace {
constexpr int kRightButtonUp = 0x205, kMiddleButtonUp = 0x208;  // WM_RBUTTONUP, WM_MBUTTONUP (kMsgHdMouse)
constexpr int kWidth = 0x68;  // the box
// Its shadow right and below: an outer strip kShadow wide from kShadow in, an inner one a pixel narrower from a pixel
// further in, both darkened (so twice where they overlap), the inner bottom strip ending with the inner right one.
constexpr int kShadow = 8, kInner = kShadow - 1, kInnerAt = kShadow + 1;
constexpr int kRoomW = 0x70, kRoomH = 0xf6;                     // what HD keeps free to the right and below
constexpr int kButtonAt = 0x14, kButtonW = 0x40, kButtonH = 0x20, kStep = 0x22, kUnderLast = 0x34;
constexpr int kButtonStyle = 2;
constexpr int kOn = 2;  // the frame of a switched-on button; the pressed frame is 1
constexpr int kStatusLineY = 556;  // the adventure screen's status line at 800x600: ours keeps the box above it
}  // namespace

// HD's window covers the whole screen (0x010cc3e0(0, 0, width, height, 2, ...)): it saves and redraws all of it, and the
// box and its buttons sit in it at the pointer.
int HdAdvMenu::BoxX(const ScreenLayout& l, int pointerX) const { return std::min(pointerX, l.w - kRoomW); }
int HdAdvMenu::BoxY(const ScreenLayout& l, int pointerY) const { return std::min(pointerY, (asHd ? l.h : kStatusLineY + l.dy) - kRoomH); }

// The pointer was over the same cell of the map there.
void HdAdvMenu::PlaceFrom(const ScreenLayout& was, int& px, int& py) const {
    const ScreenLayout& now = Layout();
    px += boxX - BoxX(was, pointerX_ - (now.viewCX - was.viewCX) * ScreenLayout::kTile);
    py += boxY - BoxY(was, pointerY_ - (now.viewCY - was.viewCY) * ScreenLayout::kTile);
}

HdAdvMenu::HdAdvMenu(ScreenWorld& w, const Setup& s)
    : AdvPopup(w, 0, 0, 0, 0, kWinSaveBackground), pointerX_(s.x), pointerY_(s.y), asHd(s.asHd), quickCombat(s.quickCombat), hint(s.hint) {
    fullScreen = true;
    exitCommand = 0;  // HD's vtable 0x011149e0 takes TDimensionDoorWindow::exitDialog (GOG 0x491ac0): returns 0
    const ScreenLayout& l = Layout();
    width = l.w, height = l.h;
    boxX = BoxX(l, s.x);
    boxY = BoxY(l, s.y);
    struct Spec {
        int id;
        const char* def;
        bool on;
    };
    std::vector<Spec> buttons = {{kMarketplace, "TPMrkBu5.def", false},
                                 {kThievesGuild, "tptav02.def", false},
                                 {kQuickCombat, "qcb.def", s.quickCombat}};
    if (!l.Original()) buttons.push_back({kDimensionDoorRect, "ddb.def", mod::HdDimDoorRect()});
    if (mod::Current().hd.mapGrid) buttons.push_back({kMapGrid, "mapgrid.def", mod::HdDrawMapGrid()});
    if (mod::Current().hd.replayOwnTurn && s.ownTurn) buttons.push_back({kReplayOwnTurn, "repmt.def", false});
    boxH = kButtonAt + kStep * (int(buttons.size()) - 1) + kUnderLast;
    Own(std::make_unique<HdBox>(ui, boxX, boxY, kWidth, boxH, 0, world.localPlayer, false));
    int at = kButtonAt;
    for (const Spec& b : buttons) {
        Own(std::make_unique<Button>(ui, boxX + kButtonAt, boxY + at, kButtonW, kButtonH, b.id, b.def, b.on ? kOn : 0, 1,
                                     false, 0, kButtonStyle));
        at += kStep;
    }
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

int HdAdvMenu::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    const bool mouseUp = msg.id == kMsgRightUp ||
                         (msg.id == kMsgHdMouse && (msg.codeX == kRightButtonUp || msg.codeX == kMiddleButtonUp));
    if (mouseUp) return ExitDialog(msg);
    if (!asHd) {
        if (msg.id == kMsgKeyDown && msg.codeX == kKeyEscape) return ExitDialog(msg);
        if (msg.id == kMsgLeftDown) pressedBeside = !InBox(msg.mouseX, msg.mouseY);
        if (msg.id == kMsgLeftUp && pressedBeside) return ExitDialog(msg);
        if (msg.id == kMsgMouseMove && hint) {
            const int id = FindWidget(msg.mouseX, msg.mouseY);
            const int button = id >= kMarketplace && id <= kMapGrid ? id : kNothing;
            if (button != hinted) hint(HintOf(hinted = button));
        }
    }
    if (msg.id == kMsgWidget && msg.codeX == kEvDeselect) {
        choice = msg.codeY;
        return ExitDialog(msg);
    }
    return result ? result : kConsume;
}

bool HdAdvMenu::InBox(int mouseX, int mouseY) const {
    return mouseX >= boxX && mouseX < boxX + kWidth && mouseY >= boxY && mouseY < boxY + boxH;
}

std::string HdAdvMenu::HintOf(int id) const {
    auto onOff = [](const char* key, bool on) {
        return content::CoreGameText(key) + content::CoreGameText(on ? "hd.advmenu.on" : "hd.advmenu.off");
    };
    switch (id) {
    case kMarketplace: return content::CoreGameText("hd.advmenu.marketplace");
    case kThievesGuild: return content::CoreGameText("hd.advmenu.thievesGuild");
    case kQuickCombat: return onOff("hd.advmenu.quickCombat", quickCombat);
    case kDimensionDoorRect: return onOff("hd.advmenu.dimensionDoor", mod::HdDimDoorRect());
    case kMapGrid: return onOff("hd.advmenu.mapGrid", mod::HdDrawMapGrid());
    case kReplayOwnTurn: return content::CoreGameText("hd.advmenu.replay");
    default: return {};
    }
}

int HdAdvMenu::Open(int newPriority, bool update) {
    if (asHd) return AdvPopup::Open(newPriority, update);
    // The shadow after the background is saved, so it goes with the box; one update of the screen for both.
    const int failed = AdvPopup::Open(newPriority, false);
    if (failed) return failed;
    DrawShadow();
    if (update) ui.wm->UpdateScreen(x, y, width, height);
    return 0;
}

void HdAdvMenu::DrawShadow() {
    const WindowManager::CanvasScope whole(ui.wm, Canvas::kWhole);  // the box is placed on the whole screen
    Bitmap16& screen = ui.Screen();
    screen.Darken(boxX + kWidth, boxY + kInnerAt, kInner, boxH - kInnerAt);
    screen.Darken(boxX + kWidth, boxY + kShadow, kShadow, boxH - kShadow);
    screen.Darken(boxX + kInnerAt, boxY + boxH, kWidth + kInner - kInnerAt, kInner);
    screen.Darken(boxX + kShadow, boxY + boxH, kWidth, kShadow);
}

int HdAdvMenu::Run() {
    // HD darkens the shadow straight on the screen before its window saves the background (FUN_01005880 before
    // DoModal), so the shadow outlives the menu until the caller's redraw of the adventure screen.
    if (asHd) DrawShadow();
    world.host->SetPointer(0, 0);  // 0x50cea0(0, 0): the plain pointer
    DoModal(false);
    return choice;
}

void DoHdAdvMenuChoice(int choice, const HdAdvMenuActions& a) {
    switch (choice) {
    case HdAdvMenu::kMarketplace:
        if (a.marketplace) a.marketplace();
        break;
    case HdAdvMenu::kThievesGuild:
        if (a.thievesGuild) a.thievesGuild();
        break;
    case HdAdvMenu::kDimensionDoorRect: mod::HdDimDoorRect() = !mod::HdDimDoorRect(); break;
    case HdAdvMenu::kQuickCombat:
        if (a.quickCombat) *a.quickCombat = 1 - *a.quickCombat;
        if (a.saveConfig) a.saveConfig();
        break;
    case HdAdvMenu::kReplayOwnTurn:
        if (a.replayOwnTurn) a.replayOwnTurn();
        break;
    case HdAdvMenu::kMapGrid: mod::HdDrawMapGrid() = !mod::HdDrawMapGrid(); break;
    default: break;
    }
}

}  // namespace h3::ui::screens
