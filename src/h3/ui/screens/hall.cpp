#include "h3/ui/screens/hall.h"

#include <cstdio>

#include "h3/mod/hdplus.h"
#include "h3/town/town_rules.h"

namespace h3::ui::screens {

namespace {
// HD's pictures of the page and its status line on a larger screen (HD_SOD 0x01044e47..0x01044fe0).
const char* HdBackground(int town) {
    return town == 0 ? "hd_thbcs.pcx" : town == 1 || town >= 7 ? "hd_thbrm.pcx" : "hd_thbtw.pcx";
}
constexpr int kHdStatusY = HdStatusLine::kY;
constexpr int kSlotX[7] = {34, 131, 228, 325, 422, 519, 616};
constexpr int kSlotY[5] = {37, 141, 245, 349, 453};
constexpr int kHallX[9][18] = {
    {0, 2, 4, 6, 1, 3, 5, 3, 4, 5, 1, 2, 0, 6, 4, 2, 0, 0}, {0, 2, 4, 6, 1, 3, 5, 3, 4, 1, 2, 0, 6, 5, 3, 1, 5, 0},
    {0, 2, 4, 6, 1, 3, 5, 2, 4, 4, 0, 2, 0, 6, 5, 3, 6, 1}, {0, 2, 4, 6, 1, 3, 5, 2, 4, 0, 2, 0, 6, 3, 6, 1, 4, 5},
    {0, 2, 4, 6, 1, 3, 5, 2, 4, 6, 0, 2, 0, 6, 5, 4, 3, 1}, {0, 2, 4, 6, 1, 3, 5, 2, 4, 0, 2, 0, 6, 5, 1, 4, 6, 3},
    {0, 2, 4, 6, 1, 3, 5, 2, 4, 0, 2, 0, 6, 5, 1, 3, 4, 6}, {0, 2, 4, 6, 1, 3, 5, 3, 4, 5, 1, 2, 0, 6, 5, 3, 1, 0},
    {0, 2, 4, 6, 1, 3, 5, 3, 4, 5, 1, 2, 0, 6, 5, 3, 1, 0}};
constexpr int kHallY[9][18] = {
    {3, 3, 3, 3, 4, 4, 4, 1, 0, 1, 1, 0, 0, 0, 2, 2, 0, 0}, {3, 3, 3, 3, 4, 4, 4, 1, 0, 1, 0, 0, 0, 2, 2, 2, 1, 0},
    {3, 3, 3, 3, 4, 4, 4, 1, 0, 1, 1, 0, 0, 0, 2, 2, 1, 2}, {3, 3, 3, 3, 4, 4, 4, 1, 0, 1, 0, 0, 0, 2, 1, 2, 1, 2},
    {3, 3, 3, 3, 4, 4, 4, 1, 0, 1, 1, 0, 0, 0, 2, 1, 2, 2}, {3, 3, 3, 3, 4, 4, 4, 1, 0, 1, 0, 0, 0, 2, 2, 1, 1, 2},
    {3, 3, 3, 3, 4, 4, 4, 1, 0, 1, 0, 0, 0, 2, 2, 2, 1, 1}, {3, 3, 3, 3, 4, 4, 4, 1, 0, 1, 1, 0, 0, 0, 2, 2, 2, 0},
    {3, 3, 3, 3, 4, 4, 4, 1, 0, 1, 1, 0, 0, 0, 2, 2, 2, 0}};
// Each town type's background, building pictures and number of slots (the constructor's switch).
struct HallKind {
    const char* background;
    const char* pictures;
    int slots;
};
constexpr HallKind kKinds[9] = {{"TPTHBkCs.pcx", "hallcstl.def", 16}, {"TPTHBkRm.pcx", "hallramp.def", 17},
                                {"TPTHBkTw.pcx", "halltowr.def", 18}, {"TPTHBkTw.pcx", "hallinfr.def", 18},
                                {"TPTHBkTw.pcx", "hallnecr.def", 18}, {"TPTHBkTw.pcx", "halldung.def", 18},
                                {"TPTHBkTw.pcx", "hallstrn.def", 18}, {"TPTHBkRm.pcx", "hallfort.def", 17},
                                {"TPTHBkRm.pcx", "hallelem.def", 17}};
// g_hallHelpIndices 0x63bcc8: the resource bar's entries of gAdventureWindowHelp (Help.txt block 4).
constexpr int kHallHelp[8] = {19, 20, 21, 22, 23, 24, 18, 25};
constexpr int kAdventureHelpBlock = 4;
constexpr int kTextAlreadyBuilt = 224, kTextHall = 593;

const char* HallInfo(const ScreenWorld& w, int line) { return TextLine(w.db->texts, game::TextFileId::HallInfo, line); }
using namespace hall_ids;  // the building ids (hall.h)
// The buildings whose slots answer hovers and clicks (the handler's case lists: not 20, 26, 27, 28, 29).
bool HallBuilding(int b) { return b >= 0 && b <= kLastBuilding && b != kShip && b != kGrail && b != kDecor27 && b != kDecor28 && b != kDecor29; }
}  // namespace

// THallWindow::THallWindow GOG 0x5c9be0
HallWindow::HallWindow(ScreenWorld& w, TownManagerState& t, int which) : AdvPopup(w, 0, 0, 800, 600, 0), town(t) {
    mouseOutside = true;
    Ui& u = *w.ui;
    if (which >= 0 && which < 9) {
        const HallKind& k = kKinds[which];
        Own(std::make_unique<BitmapBorder>(u, 0, 0, 800, 600, 0, u.HdPicture(k.background, HdBackground(which)), kPictureBorder));
        for (int i = 0; i < k.slots; ++i) {
            const int x = kSlotX[kHallX[which][i]], y = kSlotY[kHallY[which][i]];
            Own(std::make_unique<IconWidget>(u, x - 1, y + 71, 150, 17, kFrame0 + i, "TPTHBar.def", 0, 0, false, 0, 0x10));
            Own(std::make_unique<TextWidget>(u, which == 0 ? x : x - 1, y + 71, 150, 17, nullptr, "smalfont.fnt", 1,
                                             kName0 + i, 1, 0, kTextKind));
            Own(std::make_unique<IconWidget>(u, x, y, 150, 70, kIcon0 + i, k.pictures, 0, 0, false, 0, 0x10));
            Own(std::make_unique<IconWidget>(u, x + 135, y + 54, 16, 16, kButton0 + i, "TPTHChk.def", 0, 0, false, 0, 0x10));
        }
    }
    const int statusY = u.HdScreens() ? kHdStatusY : 555;
    Own(std::make_unique<BitmapBorder>(u, 3, statusY, 741, 18, kRolloverFirst, u.HdPicture("TStatBar.pcx", "hd_tstat.pcx"),
                                       kPictureBorder));
    Own(std::make_unique<TextWidget>(u, 3, statusY, 741, 18, nullptr, "smalfont.fnt", 1, kRolloverText, 1, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 0, 0, 800, 30, w.General(kTextHall), "bigfont.fnt", 1, 503, 1, 0, kTextKind));
    // Inlined here: TTextResource::GetText GOG 0x5cc8d0 (General)
    Button* exit = Own(std::make_unique<Button>(u, 748, 556, 48, 40, kExit, "TPMage1.def", 0, 1, true, 28, kButtonStyle));
    exit->SetHotkey(1);
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

void SetupCastle(ScreenWorld& world, TownManagerState& town, Window& window) {
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer)
    window.BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, 0, world.localPlayer);
    const game::TownState& t = world.Town();
    const std::optional<town::HallView> v =
        town::SetupHall(t, *world.game, mod::ShownPlayer(world.NetLocalPlayer(), world.watchPlayer), *world.townConstants,
                        world.db->buildingCosts);  // HD+ (0x46133e): the watched player's resources
    if (!v) {
        world.Refuse(__LINE__);
        return;
    }
    town.buildOrder = v->order;
    town.canBuild = v->canBuild;
    town.canBuy = v->canBuy;
    for (int i = 0; i < v->count; ++i)
        window.BroadcastMessage(kMsgWidget, kCmdSetIconFrame, HallWindow::kIcon0 + i, v->order[size_t(i)]);
    for (int i = 0; i < v->count; ++i) {
        Message m;
        m.id = kMsgWidget;
        m.codeX = kCmdSetText;
        m.codeY = HallWindow::kName0 + i;
        m.text = BuildingName(world.db->texts, t.type, v->order[size_t(i)]);
        window.BroadcastMessage(m);
    }
    for (int i = 0; i < v->count; ++i) {
        const int state = v->state[size_t(i)];
        if (state != -1) {
            window.BroadcastMessage(kMsgWidget, kCmdSetStatus, HallWindow::kButton0 + i, kStDrawn);
            window.BroadcastMessage(kMsgWidget, kCmdSetIconFrame, HallWindow::kButton0 + i, state);
        } else {
            window.BroadcastMessage(kMsgWidget, kCmdClearStatus, HallWindow::kButton0 + i, kStDrawn);
        }
        window.BroadcastMessage(kMsgWidget, kCmdSetIconFrame, HallWindow::kFrame0 + i, v->frame[size_t(i)]);
    }
}

int HallWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    int building = -1;
    bool closeRequested = false;
    if (msg.id == kMsgMouseMove || msg.id == kMsgWidget) {
        const bool hover = msg.id == kMsgMouseMove;
        if (hover) ui.wm->ConvertToHover(msg);
        const int id = msg.codeY;
        if (id >= kName0 && id < kName0 + kSlots)
            building = id - kName0;
        else if (id >= kIcon0 && id < kIcon0 + kSlots)
            building = id - kIcon0;
        else if (id >= kButton0 && id < kButton0 + kSlots)
            building = id - kButton0;
        if (building != -1) building = town.buildOrder[size_t(building)];
        if (hover) {
            if (town.lastHover == msg.codeY) return kConsume;
            town.lastHover = msg.codeY;
            const game::TownState& t = world.Town();
            const uint64_t bit = game::BuildingBit(building);
            if (HallBuilding(building)) {
                // game::townAlreadyBuiltOn(town::m_id): the id is a signed byte.
                const int number = int8_t(t.number);
                if (number < 0 || number >= int(world.game->towns.size())) {
                    world.Refuse(__LINE__);
                } else if (world.game->towns[size_t(number)].builtThisTurn) {
                    world.G(world.General(kTextAlreadyBuilt));
                } else if (game::IsBuildingBuilt(t, building, false)) {
                    world.G(Format1(HallInfo(world, 4), BuildingName(world.db->texts, t.type, building)));
                } else if (!(town.canBuild & bit)) {
                    bool done = false;
                    if (building == kCapitol) {
                        const std::optional<bool> capitol = town::HasCapitol(*world.game, t.owner);
                        if (!capitol) world.Refuse(__LINE__);
                        if (capitol.value_or(false)) world.G(HallInfo(world, 0)), done = true;
                    } else if (building == kShipyard) {
                        // town::canBuildDock: the town has a boat site.
                        if (!game::TownCanBuildDock(t)) world.G(HallInfo(world, 1)), done = true;
                    }
                    if (!done) {
                        const std::optional<bool> ever = town::CanEverBuild(t, building, *world.game, *world.townConstants);
                        if (!ever) world.Refuse(__LINE__);
                        if (!ever.value_or(false))
                            world.G(HallInfo(world, 2));
                        else
                            world.G(Format1(HallInfo(world, 5), BuildingName(world.db->texts, t.type, building)));
                    }
                } else if (!(town.canBuy & bit)) {
                    world.G(Format1(HallInfo(world, 6), BuildingName(world.db->texts, t.type, building)));
                } else {
                    world.G(Format1(HallInfo(world, 7), BuildingName(world.db->texts, t.type, building)));
                }
            } else if (building == -1) {
                if (id >= kResourceText0 && id < kResourceText0 + 8)
                    world.G(HelpText(world.db->texts, kAdventureHelpBlock, kHallHelp[id - kResourceText0], false));
                else if (id >= kResourceBorder0 && id < kResourceBorder0 + 7)
                    world.G(HelpText(world.db->texts, kAdventureHelpBlock, kHallHelp[id - kResourceBorder0], false));
                else if (id == kExit)
                    world.G(HallInfo(world, 8));
                else
                    world.G(HallInfo(world, 9));
            } else if (!world.gTextKnown) {
                // A slot of building 20, 26..29: g_text as it was.
                world.Refuse(__LINE__);
            }
            Message m;
            m.id = kMsgWidget;
            m.codeX = kCmdSetText;
            m.codeY = kRolloverText;
            const std::string text = world.gText;
            m.text = text.c_str();
            BroadcastMessage(m);
            DrawWindow(false, kRolloverFirst, kRolloverText);
            ui.wm->UpdateScreen(8, ui.HdScreens() ? kHdStatusY : 0x22c, 0x2de, 0x12);
            return kConsume;
        }
    }
    if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvDeselect) {
            if (msg.codeY == kExit) closeRequested = true;
        } else if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            const bool quickView = (msg.qualifier & kModRight) != 0;
            if (HallBuilding(building)) {
                const game::TownState& t = world.Town();
                const uint64_t bit = game::BuildingBit(building);
                const bool infoOnly = game::IsBuildingBuilt(t, building, true) || !(town.canBuild & bit) || !(town.canBuy & bit);
                closeRequested = world.host->BuyBuild(building, infoOnly, quickView) != 0;
                world.Unknown();
            } else if (building == -1) {
                const int id = msg.codeY;
                int entry = -1;
                if (id >= kResourceBorder0 && id < kResourceBorder0 + 7) entry = kHallHelp[id - kResourceBorder0];
                if (id >= kResourceText0 && id < kResourceText0 + 8) entry = kHallHelp[id - kResourceText0];
                if (entry >= 0) {
                    NormalDialogArgs a;
                    a.text = world.G(HelpText(world.db->texts, kAdventureHelpBlock, entry, true));
                    a.type = quickView ? 4 : 1;
                    world.host->NormalDialog(a);
                }
            }
        }
    }
    if (closeRequested) {
        msg.codeX = msg.codeY = kEvEndDialog;
        return kForward;
    }
    return kConsume;
}

void RunHall(ScreenWorld& world, TownManagerState& town) {
    HallWindow window(world, town, world.Town().type);
    SetupCastle(world, town, window);
    ResourceDisplay bank(world, &window, true, ResourceDisplay::HdBar::kTown);
    bank.Update(true, false);
    window.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    world.ui->wm->UpdateScreen();
    window.DoModal(false);
}

Window::Whose HallWindow::OriginalPlace(int& px, int& py) const {
    return ResourceDisplay::PlacesOf(ui, true, ResourceDisplay::HdBar::kTown).ToOriginal(px, py);
}
void HallWindow::PlaceHere(int& px, int& py) const { ResourceDisplay::PlacesOf(ui, true, ResourceDisplay::HdBar::kTown).ToHere(px, py); }

}  // namespace h3::ui::screens
