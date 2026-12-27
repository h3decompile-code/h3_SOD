#include "h3/ui/screens/buy_build.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>

#include "h3/res/font.h"
#include "h3/town/town_rules.h"
#include "h3/ui/screens/town_screen.h"
#include "h3/ui/sprite.h"

namespace h3::ui::screens {

namespace {
// genrltxt.txt lines.
constexpr int kTextRequires = 53, kTextPrerequisitesMet = 220, kTextBuild = 596, kTextDoNotBuild = 597;
constexpr int kTextNoCapitol = 0, kTextNoDock = 1, kTextNever = 2;  // hallinfo.txt (g_hallInfo)
constexpr int kBuildingTypes = game::kBuildingCount, kDwelling2 = content::Raw(content::BuildingId::Dwelling3);  // MAX_BUILDING_TYPE
using namespace town_screen_ids;  // kHorde, kHorde2, kBlacksmith, kCapitol, kDock (town_screen.h)
// g_townBuildingSpriteNames 0x67f578.
const char* const kBuildingPictures[9] = {"HALLCSTL.def", "HALLRAMP.def", "HALLtowr.def", "HALLINFR.def", "HALLNECR.def",
                                          "HALLDUNG.def", "HALLSTRN.def", "HALLFORT.def", "HALLelem.def"};

std::string Fmt(const char* f, const char* a) {
    char buf[768];
    std::snprintf(buf, sizeof buf, f ? f : "", a);
    return buf;
}
const char* HallInfo(const ScreenWorld& w, int line) { return TextLine(w.db->texts, game::TextFileId::HallInfo, line); }
uint64_t Bit(int i) { return uint64_t(1) << i; }  // g_bitNumber
}  // namespace

// TBuyBuildWindow::TBuyBuildWindow GOG 0x5d55c0.
BuyBuildWindow::BuyBuildWindow(ScreenWorld& w, int x, int y, int building)
    : AdvPopup(w, x, y, 0x18b, 0x208, 0x12), buildingId(building) {
    Ui& u = *w.ui;
    const game::TownState& t = w.Town();
    const char* name = BuildingName(w.db->texts, t.type, buildingId);
    Own(std::make_unique<BitmapBorder>(u, 0, 0, width, height, 1, "TPuBuild.pcx", kPictureBorder));
    Own(std::make_unique<IconWidget>(u, 124, 49, 150, 70, 2, kBuildingPictures[t.type % 9], buildingId, 0, false, 0,
                                     IconWidget::kPlain));
    w.G(Fmt(w.General(kTextBuild), name));
    Own(std::make_unique<TextWidget>(u, 0, 20, width, 30, w.gText.c_str(), "bigfont.fnt", 7, 3, 1, 0, kTextKind));
    const std::string info = BuildingInfo(w, t, buildingId, false, false);
    Own(std::make_unique<TextWidget>(u, 32, 134, 332, 70, info.c_str(), "medfont.fnt", 1, 4, 5, 0, kTextKind));
    rolloverText = Own(std::make_unique<TextWidget>(u, 32, 215, 332, 70, "", "smalfont.fnt", 1, kRollover, 5, 0, kTextKind));
    Own(std::make_unique<BitmapBorder>(u, 7, 494, 381, 19, kStatusBorder, "StatBar.pcx", kPictureBorder));
    Own(std::make_unique<TextWidget>(u, 7, 494, 381, 19, nullptr, "smalfont.fnt", 1, kStatusText, 1, 0, kTextKind));
    Own(std::make_unique<BitmapBorder>(u, 44, 445, 66, 32, 8, "Box64x30.pcx", kPictureBorder));
    Own(std::make_unique<Button>(u, 45, 446, 64, 30, kBuy, "iBUY30.def", 0, 1, true, 28, kButtonStyle));
    Own(std::make_unique<BitmapBorder>(u, 289, 445, 66, 32, 9, "Box64x30.pcx", kPictureBorder));
    Own(std::make_unique<Button>(u, 290, 446, 64, 30, kCancel, "iCancel.def", 0, 1, true, 1, kButtonStyle));
    for (Widget* wd : widgets) AddWidget(wd, -1);
    if ((w.remoteOn && !w.LocalHuman(w.currentPlayer)) || t.owner != w.NetLocalPlayer() || w.lookOnly)
        GetWidget(kBuy)->Enable(false);
    SetPrerequisiteText(t, buildingId);
}

// TBuyBuildWindow::setPrerequisiteText GOG 0x5d5be0. town::getBuildingMask inlined (m_fullBuildingMask, +0x158).
void BuyBuildWindow::SetPrerequisiteText(const game::TownState& t, int building) {
    const game::TownConstants& c = *world.townConstants;
    const int type = t.type;
    if (type < 0 || type >= game::kTownTypeCount || building < 0 || building >= kBuildingTypes) {
        world.Refuse(__LINE__);  // the original reads past g_hierarchyMask
        return;
    }
    int count = 0;
    uint64_t mask = c.requirements[type][building];  // g_hierarchyMask
    // The tutorial (game +0x1f69d) drops the blacksmith from the Castle's DWELLING_2_ID (32: the asm compares 0x20).
    if (world.game->tutorial && building == kDwelling2 && type == 0) mask &= ~Bit(kBlacksmith);
    mask &= ~t.builtIncluded;
    for (int i = 0; i < kBuildingTypes; ++i)
        if ((Bit(i) & mask) != 0 && i != kHorde && i != kHorde2) mask &= ~c.included[type * kBuildingTypes + i];
    // g_text: the names comma-separated; a name or a comma that takes the line past the rollover's width turns the
    // separator before the name into a line break.
    std::string text;
    size_t lineStart = 0, namePos = 0;
    const res::Font& font = *rolloverText->font;
    const int width = rolloverText->width;
    const auto lineWidth = [&] { return font.StringWidth(text.c_str() + lineStart); };
    for (int j = 0; j < kBuildingTypes; ++j) {
        if ((Bit(j) & mask) == 0) continue;
        if (count == 0) {
            text = world.General(kTextRequires);
            text += "\n";
            lineStart = 0;
        } else {
            text += ",";
            if (lineWidth() > width) {
                text[namePos - 1] = '\n';
                lineStart = namePos;
            }
            text += "  ";
        }
        ++count;
        namePos = lineStart + std::strlen(text.c_str() + lineStart);
        text += BuildingName(world.db->texts, type, j);
        if (lineWidth() > width) {
            text[namePos - 1] = '\n';
            lineStart = namePos;
        }
    }
    if (count) world.G(text);
    if (building == kCapitol) {
        const std::optional<bool> capitol = town::HasCapitol(*world.game, t.owner);
        if (!capitol) {
            world.Refuse(__LINE__);
            return;
        }
        if (*capitol) {
            rolloverText->SetText(HallInfo(world, kTextNoCapitol));
            return;
        }
    }
    // Inlined here: town::canBuildDock GOG 0x5bf4e0 on the viewed town (boatX != the no-dock value).
    if (building == kDock && world.Town().boatX == game::kNoDock) {
        rolloverText->SetText(HallInfo(world, kTextNoDock));
        return;
    }
    const std::optional<bool> ever = town::CanEverBuild(world.Town(), building, *world.game, c);
    if (!ever) {
        world.Refuse(__LINE__);
        return;
    }
    if (!*ever) {
        rolloverText->SetText(HallInfo(world, kTextNever));
        return;
    }
    rolloverText->SetText(count ? world.gText.c_str() : world.General(kTextPrerequisitesMet));
}

// TBuyBuildWindow::setRolloverText (inlined into the handler).
void BuyBuildWindow::SetRolloverText(int codeY) {
    const char* name = BuildingName(world.db->texts, world.Town().type, buildingId);
    if (codeY == kBuy)
        world.G(Fmt(world.General(kTextBuild), name));
    else if (codeY == kCancel)
        world.G(Fmt(world.General(kTextDoNotBuild), name));
    else
        world.G("");
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetText;
    m.codeY = kStatusText;
    m.text = world.gText.c_str();
    BroadcastMessage(m);
    DrawWindow(true, kStatusBorder, kStatusText);
}

// TBuyBuildWindow::windowHandler GOG 0x5d6810 (setRightClickText is empty).
int BuyBuildWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);  // CAdvPopup::windowHandler GOG 0x41b1c0
    if (result) return result;
    if (msg.id == kMsgMouseMove) {
        ui.wm->ConvertToHover(msg);
        if (msg.codeY == ui.wm->lastHover) return 1;
        ui.wm->lastHover = msg.codeY;
        SetRolloverText(msg.codeY);
    }
    return 1;
}

// townManager::buyBuild GOG 0x5d5f30. TBuyBuildWindow::~TBuyBuildWindow GOG 0x5d5b70 at the end (the widgets the
// window owns).
int RunBuyBuild(ScreenWorld& w, int building, bool infoOnly, bool quickView) {
    const ScreenWorld::OwnRefusals own(w);
    static const int kX[7][7] = {{164, 0, 0, 0, 0, 0, 0},       {124, 204, 0, 0, 0, 0, 0},
                                 {84, 164, 244, 0, 0, 0, 0},     {44, 124, 204, 284, 0, 0, 0},
                                 {84, 164, 244, 124, 204, 0, 0}, {84, 164, 244, 84, 164, 244, 0},
                                 {44, 124, 204, 284, 84, 164, 244}};
    static const int kY[7][7] = {{340, 0, 0, 0, 0, 0, 0},       {340, 340, 0, 0, 0, 0, 0},
                                 {340, 340, 340, 0, 0, 0, 0},   {340, 340, 340, 340, 0, 0, 0},
                                 {303, 303, 303, 377, 377, 0, 0}, {303, 303, 303, 377, 377, 377, 0},
                                 {303, 303, 303, 303, 377, 377, 377}};
    const std::optional<town::CostList> cost =
        town::BuildCostList(w.Town(), building, w.db->buildingCosts, w.townConstants);
    if (!cost) {
        w.Refuse(__LINE__);
        return 0;
    }
    Ui& u = *w.ui;
    int bought = 0;
    {
        BuyBuildWindow window(w, 0xca, 0x28, building);
        if (w.refused) return 0;
        Message msg;
        msg.id = kMsgWidget;
        msg.codeX = kCmdSetPlayerColors;
        msg.codeY = 1;
        // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (the screen world's localPlayer)
        msg.extra = w.localPlayer;
        window.BroadcastMessage(msg);
        res::Def* icon = u.GetSprite("Resource.def");
        const int iconWidth = icon ? int(icon->width) : 0;
        const int n = cost->count;
        for (int i = 0; i < n; ++i) {
            const int x = kX[n - 1][i], y = kY[n - 1][i];
            const std::string amount = std::to_string(cost->amounts[size_t(i)]);
            w.G(amount);
            TextWidget* text = window.Own(
                std::make_unique<TextWidget>(u, x, y + 40, 68, 20, amount.c_str(), "smalfont.fnt", 1, -1, 1, 0, kTextKind));
            window.AddWidget(text, -1);
            IconWidget* ic = window.Own(std::make_unique<IconWidget>(u, x + 18, y, iconWidth, 32, -1, "Resource.def",
                                                                     cost->types[size_t(i)], 0, false, 0,
                                                                     IconWidget::kPlain));
            window.AddWidget(ic, -1);
        }
        if (icon) u.Dispose(icon);
        if (w.townObjToBuild) *w.townObjToBuild = -1;
        if (quickView) {
            msg.codeX = kCmdClearStatus;
            msg.extra = kStActive | kStDrawn;
            for (int id : std::initializer_list<int>{BuyBuildWindow::kBuy, 8, BuyBuildWindow::kCancel, 9, 0}) {
                msg.codeY = id;
                window.BroadcastMessage(msg);
            }
            u.wm->DoQuickView(&window);
        } else {
            if (infoOnly) {
                msg.codeX = kCmdSetStatus;
                msg.codeY = BuyBuildWindow::kBuy;
                msg.extra = kStDimmedNoDraw;
                window.BroadcastMessage(msg);
            }
            window.DoModal(false);
            if (u.wm->dialogReturn == BuyBuildWindow::kBuy) {
                if (w.townObjToBuild) *w.townObjToBuild = building;
                map::PlayerState& p = w.game->players[size_t(w.currentPlayer)];
                for (int i = 0; i < n; ++i) p.resources[size_t(cost->types[size_t(i)])] -= cost->amounts[size_t(i)];
                bought = 1;
            }
        }
    }
    if (quickView) return 0;
    return bought;
}

}  // namespace h3::ui::screens
