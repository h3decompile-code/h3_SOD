#include "h3/ui/screens/map_pick.h"

#include "h3/adv/pathfinder.h"
#include "h3/mod/options.h"
#include "h3/ui/normal_dialog.h"

namespace h3::ui::screens {

namespace {
constexpr int kCloseKey = 1;                       // DIALOG_CLOSE_KEY (Escape)
constexpr int kArrowPointer = 0, kDimensionDoorPointer = 41, kSkuttleBoatPointer = 42;
constexpr int kAdventureSet = 1;                   // mouseManager::ADVENTURE_SET
constexpr uint16_t kBlockedCell = 0x100, kTrigger = 0x1000;  // NewmapCell's flags: m_flags0011 bit 8, m_isTrigger
constexpr int32_t kBoatObject = 8;
constexpr int kCellSize = 32, kCellShift = 5;
constexpr int kTextSelectDestination = 687;        // genrltxt.txt
constexpr int kTownPortal = 9;                     // SPELL_TOWN_PORTAL
constexpr int kInfernoPortalBuilding = 22;         // EXTRA_1_ID (the Castle Gate)
constexpr int kColorPrimaryHighlight = 2, kColorHeading = 7;  // font::PRIMARY_HIGHLIGHT, font::HEADING

// HD.DimDoor.CX0 / CX1 / CY0 / CY1: the cells of the 800x600 view around the centre cell.
bool InDoorReach(int cellX, int cellY) {
    const int left = Layout().viewCX - 10, top = Layout().viewCY - 9;
    return cellX > left && cellX < left + 20 && cellY > top && cellY < top + 19;
}
bool g_inDoorReach = false;  // HD_SOD 0x011145c0: the last move was inside (kept from one window to the next)

TownGateWindow* g_townGateWindow = nullptr;  // g_townGateWindow 0x6aa608
const RegisterWindowGlobal kRegister_g_townGateWindow(&g_townGateWindow);

// townGateSliderCallback GOG 0x5c2980: the list's top follows the slider.
void TownGateSliderCallback(int state, Window*) {
    if (!g_townGateWindow) return;
    g_townGateWindow->topTown = state;
    g_townGateWindow->UpdateTownLocators();
    g_townGateWindow->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}
}  // namespace

// ---- TDimensionDoorWindow / TSkuttleBoatWindow ----

// TDimensionDoorWindow::TDimensionDoorWindow GOG 0x4916f0 / TSkuttleBoatWindow::TSkuttleBoatWindow GOG 0x491af0.
MapPickWindow::MapPickWindow(ScreenWorld& w, const MapPickWorld& p, Kind k)
    : AdvPopup(w, 0, 0, Layout().w, Layout().h, 1), pick(p), kind(k) {
    fullScreen = true;  // over the adventure map, in its coordinates
    // CAdvPopup::CAdvPopup 0x41b040 is AdvPopup's, border 0x44ff10 ours; the vector's reserve / push_back (0x54d120)
    // std::vector. not needed: memError 0x4f42c0 (an allocation failure: std::bad_alloc here).
    widgets.reserve(2);
    Own(std::make_unique<Border>(ui, pick.mapX, pick.mapY, pick.mapWidth, pick.mapHeight, 0, 1));
    for (Widget* wd : widgets)
        if (wd) AddWidget(wd, -1);
    mod::HdDimDoorRect() = true;  // HD_SOD 0x010161f0 on both constructor calls (0x41d326, 0x41cfa8)
}

// TDimensionDoorWindow::~TDimensionDoorWindow GOG 0x491890 / ~TSkuttleBoatWindow GOG 0x491c90: the vector's widgets
// (Window's destructor), then CAdvPopup::~CAdvPopup 0x41b120.
MapPickWindow::~MapPickWindow() { mod::HdDimDoorRect() = false; }  // HD_SOD 0x01016220 (0x41d346, 0x41cfcb)

void MapPickWindow::PlaceFrom(const ScreenLayout& was, int& px, int& py) const {
    px += (Layout().viewCX - was.viewCX) * ScreenLayout::kTile;
    py += (Layout().viewCY - was.viewCY) * ScreenLayout::kTile;
}

const map::MapCell* MapPickWindow::HoveredCell() const {
    // advManager::get_mouse_map_point and getCell(point) 0x412bd0 (inlined): an invalid point gives cell (0, 0, 0).
    const uint32_t p = adv::MouseMapPoint(pick.radarOrigin, *pick.lastHoverX, *pick.lastHoverY);
    const map::MapBody& body = *pick.body;
    size_t at = 0;
    if (adv::PointX(p) >= 0 && adv::PointX(p) < pick.cellsWide && adv::PointY(p) >= 0 && adv::PointY(p) < pick.cellsHigh)
        at = size_t((int64_t(adv::PointZ(p)) * body.size + adv::PointY(p)) * body.size + adv::PointX(p));
    if (at >= body.cells.size()) {
        world.Refuse(__LINE__);  // a level past the map's cells
        return nullptr;
    }
    return &body.cells[at];
}

// TDimensionDoorWindow::windowHandler GOG 0x491900 / TSkuttleBoatWindow::windowHandler GOG 0x491d00: the map's
// animation caught up, then Escape (0), a hovered map cell (1 when it may be picked, with the spell's pointer), a click
// on an allowed cell (ends the window), a right click on the map or the cancel command (0). The skuttle boat's has no
// cancel arm, and it picks a boat's trigger cell instead of a free one.
int MapPickWindow::WindowHandler(Message& msg) {
    // CAdvPopup::windowHandler 0x41b1c0 is AdvPopup's; advManager::completeDraw / updateScreen the host's;
    // host: Time — GameTime::get GOG 0x4f82e0 (Ui::Time / ElapsedSince / IsPast: the app's clock)
    // Inlined here: advManager::inMapArea GOG 0x407ac0 (x tested against the widget's y + width, the original's);
    // advManager::get_mouse_map_point 0x407b10 (HoveredCell) and mouseManager::setPointer 0x50cca0 (the host's).
    // HD: on a larger screen the two spells reach as far as at 800x600 (HD_SOD 0x01015b30 over both window handlers, ENG
    // 0x491480 and 0x491880): a move or a click outside that rectangle never comes to the handler; leaving it gives
    // the arrow once and forgets the hovered cell.
    if (!Layout().Plain() && (msg.id == kMsgMouseMove || (msg.id == kMsgWidget && msg.codeX == kEvSelect))) {
        const bool inside = InDoorReach(msg.mouseX >> kCellShift, msg.mouseY >> kCellShift);
        if (!inside && g_inDoorReach) {
            world.host->SetPointer(kArrowPointer, kAdventureSet);
            *pick.lastHoverX = *pick.lastHoverY = 0;
        }
        g_inDoorReach = inside;
        if (!inside) return kConsume;
    }
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    if (ui.ElapsedSince(pick.animationTimer ? *pick.animationTimer : ui.timers[0]) > 0 && pick.completeDraw)
        pick.completeDraw();
    const int mouseX = msg.mouseX, mouseY = msg.mouseY;
    bool exitFlag = false;
    switch (msg.id) {
    case kMsgKeyDown:
        if (msg.codeX == kCloseKey) {
            ui.wm->dialogReturn = 0;
            exitFlag = true;
        }
        break;
    case kMsgMouseMove:
        if (mouseX >= pick.mapX && mouseX < pick.mapY + pick.mapWidth && mouseY >= pick.mapY &&
            mouseY < pick.mapY + pick.mapHeight) {
            const int cellX = mouseX / kCellSize, cellY = mouseY / kCellSize;
            if (*pick.lastHoverX != cellX || *pick.lastHoverY != cellY) {
                *pick.lastHoverX = cellX;
                *pick.lastHoverY = cellY;
                const map::MapCell* cell = HoveredCell();
                if (!cell) break;
                const bool allowed = kind == kDimensionDoor ? !(cell->flags & kBlockedCell) && !(cell->flags & kTrigger)
                                                            : cell->objectType == kBoatObject && (cell->flags & kTrigger);
                if (allowed) {
                    ui.wm->dialogReturn = 1;
                    world.host->SetPointer(kind == kDimensionDoor ? kDimensionDoorPointer : kSkuttleBoatPointer,
                                           kAdventureSet);
                } else {
                    ui.wm->dialogReturn = 0;
                    world.host->SetPointer(kArrowPointer, kAdventureSet);
                }
            }
        } else {
            ui.wm->dialogReturn = 0;
            world.host->SetPointer(kArrowPointer, kAdventureSet);
        }
        break;
    case kMsgWidget:
        switch (msg.codeX) {
        case kEvSelect:
            if (msg.codeY != 0 || ui.wm->dialogReturn != 1) break;
            msg.id = kMsgWidget;
            msg.codeX = msg.codeY = kEvEndDialog;
            return kForward;
        case kEvDeselect:
            if (kind == kDimensionDoor && msg.codeY == kReturnCancel) {
                ui.wm->dialogReturn = 0;
                exitFlag = true;
            }
            break;
        case kEvRightSelect:
            if (msg.codeY == 0) {
                ui.wm->dialogReturn = 0;
                exitFlag = true;
            }
            break;
        default: break;
        }
        break;
    default: break;
    }
    if (exitFlag) {
        msg.id = kMsgWidget;
        msg.codeX = msg.codeY = kEvEndDialog;
        return kForward;
    }
    return kConsume;
}

// TDimensionDoorWindow::exitDialog GOG 0x491ac0 / TSkuttleBoatWindow::exitDialog GOG 0x491eb0 (the turn's expiry):
// the window ends with 0.
int MapPickWindow::ExitDialog(Message& msg) {
    msg.id = kMsgWidget;
    msg.codeX = msg.codeY = kEvEndDialog;
    ui.wm->dialogReturn = 0;
    return kForward;
}

// ---- TTownGateWindow ----

// TTownGateWindow::TTownGateWindow GOG 0x5c1ab0.
TownGateWindow::TownGateWindow(ScreenWorld& w, bool spell) : AdvPopup(w, 247, 65, 306, 469, 18), adventureSpell(spell) {
    // CAdvPopup::CAdvPopup 0x41b040 is AdvPopup's; bitmapBorder 0x4502d0, textWidget 0x5bc280, iconWidget 0x4ea720,
    // slider 0x5960d0 and button 0x455ef0 ours; game::getNumAllies (the vector's reserve) and the vectors' reserve /
    // push_back (0x404140, 0x54d120) are std::vector's; game::getLocalPlayerGamePos 0x4cea20 the world's.
    g_townGateWindow = this;
    const char* title = adventureSpell && size_t(kTownPortal) < world.db->spells.size()
                            ? world.db->spells[size_t(kTownPortal)].name.c_str()
                            : nullptr;
    const char* selectTown = adventureSpell ? world.General(kTextSelectDestination) : nullptr;
    widgets.reserve(17);
    Own(std::make_unique<BitmapBorder>(ui, 0, 0, width, height, kBackground, "TPGate.pcx", kPictureBorder));
    Own(std::make_unique<TextWidget>(ui, 0, 15, width, 30, title, "bigfont.fnt", kColorHeading, kTitle, 1, 0, kTextKind));
    Own(std::make_unique<TextWidget>(ui, 14, 125, 262, 20, selectTown, "smalfont.fnt", kColorPrimary, kSelectText, 1, 0, kTextKind));
    for (int i = 0; i < kTownEntries; ++i)
        Own(std::make_unique<TextWidget>(ui, 14, 155 + 25 * i, 262, 20, nullptr, "smalfont.fnt", kColorPrimary, kTown0 + i,
                                         1, 0, kTextKind));
    Own(std::make_unique<BitmapBorder>(ui, 14, 151, 262, 24, kSelector, "TPGateS.pcx", kPictureBorder));
    if (adventureSpell)
        Own(std::make_unique<IconWidget>(ui, 111, 44, 83, 61, kIcon, "SpellScr.def", 9, 0, false, 0, IconWidget::kPlain));
    else
        Own(std::make_unique<IconWidget>(ui, 78, 40, 150, 70, kIcon, "hallinfr.def", 22, 0, false, 0, IconWidget::kPlain));
    Own(std::make_unique<Slider>(ui, 277, 120, 16, 258, kSlider, 10, &TownGateSliderCallback, Slider::kBrown, kTownEntries,
                                 false));
    Own(std::make_unique<Button>(ui, 15, 402, 64, 30, kOk, "iOkay.def", 0, 1, false, 28, kButtonStyle));
    Own(std::make_unique<Button>(ui, 228, 402, 64, 30, kCancel, "iCancel.def", 0, 1, false, 1, kButtonStyle));
    for (Widget* wd : widgets)
        if (wd) AddWidget(wd, -1);
    BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, kBackground, world.localPlayer);
    BroadcastMessage(kMsgWidget, kCmdClearStatus, kSelector, kStActive | kStDrawn);
    exitCommand = -1;
}

// TTownGateWindow::~TTownGateWindow GOG 0x5c2370 (Window's destructor: the vector's widgets; CAdvPopup::~CAdvPopup
// 0x41b120 AdvPopup's).
TownGateWindow::~TownGateWindow() {
    if (g_townGateWindow == this) g_townGateWindow = nullptr;
}

// TTownGateWindow::addTown GOG 0x5c2400 (the vector's push_back with its growth 0x404140 / 0x48d940: std::vector).
void TownGateWindow::AddTown(int town) { towns.push_back(town); }

// TTownGateWindow::updateTownLocator GOG 0x5c25b0: the list's line i shows the town topTown + i (its name; dimmed and
// inactive unless it can be travelled to: the Castle Gate built or the spell, and no visitor), the selector at the
// selected town's line.
void TownGateWindow::UpdateTownLocator(int i) {
    // game::getTownName and game::getTown (inlined), town::hasBuilding: the game's.
    Message msg;
    msg.id = kMsgWidget;
    msg.codeY = kTown0 + i;
    msg.extra = kStActive | kStDrawn;
    if (uint32_t(topTown + i) >= towns.size()) {
        msg.codeX = kCmdClearStatus;
    } else {
        msg.codeX = kCmdSetStatus;
        BroadcastMessage(msg);
        const int id = towns[size_t(topTown + i)];
        if (id < 0 || size_t(id) >= world.game->towns.size()) {
            world.Refuse(__LINE__);  // a town past the vector
            return;
        }
        const game::TownState& t = world.game->towns[size_t(id)];
        world.G(t.name);
        msg.codeX = kCmdSetText;
        msg.text = world.gText.c_str();
        BroadcastMessage(msg);
        msg.codeX = kCmdSetColor;
        if ((((t.builtIncluded >> kInfernoPortalBuilding) & 1) || adventureSpell) && t.visitingHero < 0) {
            msg.extra = kColorPrimary;
            if (topTown + i == selectedTown) {
                BroadcastMessage(msg);
                msg.codeX = kCmdSetStatus;
                msg.codeY = kSelector;
                msg.extra = kStDrawn;
                BroadcastMessage(msg);
                msg.codeX = kCmdSetY;
                msg.extra = 25 * i + 151;
            }
        } else {
            msg.extra = kColorPrimaryHighlight;
            BroadcastMessage(msg);
            msg.codeX = kCmdClearStatus;
            msg.extra = kStActive;
        }
    }
    BroadcastMessage(msg);
}

// updateTownLocators (inlined into its callers): the selector hidden, the nine lines, the window drawn.
void TownGateWindow::UpdateTownLocators() {
    BroadcastMessage(kMsgWidget, kCmdClearStatus, kSelector, kStDrawn);
    for (int i = 0; i < kTownEntries; ++i) UpdateTownLocator(i);
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

// TTownGateWindow::doModal GOG 0x5c2770.
int TownGateWindow::Run() {
    // heroWindow::doModal 0x5ff460 and heroWindow::getWidget are ours.
    BroadcastMessage(kMsgWidget, kCmdSetSliderResolution, kSlider, int(towns.size()) - (kTownEntries - 1));
    UpdateTownLocators();
    GetWidget(kOk)->Enable(false);
    DoModal(false);
    return ui.wm->dialogReturn;
}

// TTownGateWindow::windowHandler GOG 0x5c2840: a line's click selects its town (the OK button enabled for a local
// human current player), OK ends with the town, cancel with -1.
int TownGateWindow::WindowHandler(Message& msg) {
    // CAdvPopup::windowHandler 0x41b1c0 is AdvPopup's; playerData::isLocalHuman 0x4bad80 the world's (g_currentPlayer).
    const int handled = AdvPopup::WindowHandler(msg);
    if (handled) return handled;
    if (msg.id == kMsgWidget) {
        switch (msg.codeX) {
        case kEvSelect:
            if (msg.codeY >= kTown0 && msg.codeY <= kTown8) {
                selectedTown = topTown + msg.codeY - kTown0;
                if (world.LocalHuman(world.currentPlayer)) GetWidget(kOk)->Enable(true);
                UpdateTownLocators();
            }
            break;
        case kEvDeselect:
            switch (msg.codeY) {
            case kCancel:
                ui.wm->dialogReturn = -1;
                msg.codeX = msg.codeY = kEvEndDialog;
                return kForward;
            case kOk:
                if (selectedTown < 0 || size_t(selectedTown) >= towns.size()) {
                    world.Refuse(__LINE__);  // m_towns[m_selectedTown] past the vector
                    ui.wm->dialogReturn = -1;
                } else {
                    ui.wm->dialogReturn = towns[size_t(selectedTown)];
                }
                msg.codeX = msg.codeY = kEvEndDialog;
                return kForward;
            default: return kConsume;
            }
        default: break;
        }
    }
    return kConsume;
}

}  // namespace h3::ui::screens
