#include "h3/ui/screens/blacksmith.h"

#include <cstdio>

#include "h3/adv/ai_value.h"
#include "h3/game/player_did.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/sprite.h"

namespace h3::ui::screens {

namespace {
// genrltxt.txt lines.
constexpr int kTextVisitingHeroOnly = 274, kTextBuildNew = 275, kTextBuild = 596, kTextDoNotBuild = 597,
              kTextBuildShip = 599, kTextDoNotBuildShip = 600;
constexpr int kTownCommandBought = 31;  // TCommand.txt
constexpr int kBlacksmithBuilding = Raw(content::BuildingId::Blacksmith), kGold = Raw(content::Resource::Gold);
// g_boatDefNames 0x68a340.
const char* const kBoatDefNames[9] = {"AB02_.def", "", "", "", "AB01_.def", "", "", "AB03_.def", "AB01_.def"};

std::string Fmt(const char* f, const char* a) {
    char buf[768];
    std::snprintf(buf, sizeof buf, f ? f : "", a);
    return buf;
}

const game::CreatureInfo& Machine(const ScreenWorld& w, int townType) {
    return (*w.heroTables->creatures)[size_t(kBlacksmithMachines[size_t(townType)])];
}

// The status line: SET_TEXT to the line, drawWindow(0, border, line), updateScreen over the 0x138 x 0x11 strip.
void StatusLine(ScreenWorld& w, AdvPopup& win, const std::string& text, int border, int line) {
    w.G(text);
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetText;
    m.codeY = line;
    m.text = w.gText.c_str();
    win.BroadcastMessage(m);
    win.DrawWindow(false, border, line);
    w.ui->wm->UpdateScreen(win.x + 8, win.y + 0x16b, 0x138, 0x11);
}

// The buy button dimmed (SET_STATUS dimmed-no-draw, then CLEAR_STATUS active through the same record).
void DimBuy(Window& win, int id) {
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetStatus;
    m.codeY = id;
    m.extra = kStDimmedNoDraw;
    win.BroadcastMessage(m);
    m.codeX = kCmdClearStatus;
    m.extra = kStActive;
    win.BroadcastMessage(m);
}
}  // namespace

// ---- TBlacksmithWindow ----

// TBlacksmithWindow::TBlacksmithWindow GOG 0x5d1360.
BlacksmithWindow::BlacksmithWindow(ScreenWorld& w, int heroId, int type)
    : AdvPopup(w, 235, 106, 329, 388, 0x12), townType(type) {
    (void)heroId;
    Ui& u = *w.ui;
    const game::CreatureInfo& machine = Machine(w, townType);
    const int cost = machine.cost[6];
    Own(std::make_unique<BitmapBorder>(u, 0, 0, width, height, 0, "TPSmith.pcx", kPictureBorder));
    const std::string title = Fmt(w.General(kTextBuildNew), machine.nameSingular.c_str());
    w.G(title);
    Own(std::make_unique<TextWidget>(u, 0, 15, width, 30, title.c_str(), "bigfont.fnt", 7, kTitle, 1, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 0, 210, width, 30, nullptr, "medfont.fnt", 1, 2, 1, 0, kTextKind));
    // Inlined here: formatString GOG 0x50c600 ("%d" of the cost: std::to_string)
    Own(std::make_unique<TextWidget>(u, 129, 284, 69, 17, std::to_string(cost).c_str(), "smalfont.fnt", 1, kCost, 5, 0, kTextKind));
    Own(std::make_unique<IconWidget>(u, 147, 244, 32, 32, 4, "resource.def", 6, 0, false, 0, IconWidget::kPlain));
    Own(std::make_unique<BitmapBorder>(u, 64, 50, 200, 150, 5, "tpsmitbk.pcx", kPictureBorder));
    machineIcon = Own(std::make_unique<IconWidget>(u, 64, 50, 200, 150, kMachine, machine.defName.c_str(), 0, 2, false, 0,
                                                   IconWidget::kCreature));
    Own(std::make_unique<BitmapBorder>(u, 8, 363, 312, 17, kStatusBorder, "StatBar.pcx", kPictureBorder));
    Own(std::make_unique<TextWidget>(u, 8, 363, 312, 17, nullptr, "smalfont.fnt", 1, kStatusText, 1, 0, kTextKind));
    Own(std::make_unique<Button>(u, 42, 312, 64, 30, kBuy, "iBUY30.def", 0, 1, true, 28, kButtonStyle));
    Own(std::make_unique<Button>(u, 224, 312, 64, 30, kCancel, "iCancel.def", 0, 1, true, 1, kButtonStyle));
    for (Widget* wd : widgets) AddWidget(wd, -1);
    if (!w.LocalHuman(w.currentPlayer)) GetWidget(kBuy)->Enable(false);
    SetWinText(w, *this, 25);
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (the screen world's localPlayer)
    BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, 0, w.localPlayer);
    const game::TownState& viewed = w.Town();
    const map::PlayerState& local = w.game->players[size_t(w.localPlayer)];
    bool dim = local.resources[kGold] < cost;
    if (!dim) {
        // hasArtifact on getHero(visitingHeroId): no visitor reads through the record before the heroes.
        if (viewed.visitingHero < 0 || size_t(viewed.visitingHero) >= w.game->heroes.size())
            w.Refuse(__LINE__);
        else
            dim = adv::HasArtifact(w.game->heroes[size_t(viewed.visitingHero)], kBlacksmithArtifacts[size_t(townType)]);
    }
    if (dim) DimBuy(*this, kBuy);
    // host: Time - GameTime::get GOG 0x4f82e0 (Ui::Time: the app's clock)
    u.timers[0] = u.Time() + 100;
}

void BlacksmithWindow::SetRightClickText() {
    NormalDialogArgs a;
    a.text = ArtifactDescription(world, {kBlacksmithArtifacts[size_t(townType)], -1});
    a.type = 4;
    a.y = 28;
    world.host->NormalDialog(a);
}

void BlacksmithWindow::SetRolloverText(int id) {
    std::string text;
    const char* name = Machine(world, townType).nameSingular.c_str();
    if (id == kCancel)
        text = Fmt(world.General(kTextDoNotBuild), name);
    else if (id == kBuy)
        text = Fmt(world.General(kTextBuild), name);
    StatusLine(world, *this, text, kStatusBorder, kStatusText);
}

int BlacksmithWindow::WindowHandler(Message& msg) {
    // host: Time — GameTime::get GOG 0x4f82e0 (Ui::Time / ElapsedSince / IsPast: the app's clock)
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvRightSelect) SetRightClickText();
    } else if (msg.id == kMsgMouseMove) {
        ui.wm->ConvertToHover(msg);
        if (msg.codeY != lastHover) {
            lastHover = msg.codeY;
            SetRolloverText(msg.codeY);
        }
        return 1;
    }
    const long elapsed = static_cast<long>(ui.Time() - ui.timers[0]);
    if (elapsed >= 0) {
        ui.timers[0] += uint32_t(elapsed > 100 ? elapsed : 100);
        machineIcon->SetIconFrame(machineIcon->frame + 1);
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    }
    return 1;
}

void RunBlacksmith(ScreenWorld& world, int heroId, int townType, map::OwnedArtifactContext* artifacts) {
    const game::GameTexts& tx = world.db->texts;
    if (heroId == -1) {
        NormalDialogArgs a;
        a.text = Fmt(world.General(kTextVisitingHeroOnly), BuildingName(tx, 0, kBlacksmithBuilding));
        world.G(a.text);
        world.host->NormalDialog(a);
        return;
    }
    const ScreenWorld::OwnRefusals own(world);
    {
        BlacksmithWindow window(world, heroId, townType);
        if (world.refused) return;
        window.DoModal(false);
    }
    if (!world.LocalHuman(world.currentPlayer) || world.ui->wm->dialogReturn != BlacksmithWindow::kBuy) return;
    const game::Doing doing(game::Did::kBuyMachine, heroId);
    game::HeroState& h = world.game->heroes[size_t(heroId)];
    if (!artifacts || map::GiveArtifactToHero(h, {kBlacksmithArtifacts[size_t(townType)], -1}, true, true, *artifacts) != 0) {
        world.Refuse(__LINE__);
        return;
    }
    const game::CreatureInfo& machine = Machine(world, townType);
    map::PlayerState& p = world.game->players[size_t(world.currentPlayer)];
    for (int r = 0; r < game::kResourceCount; ++r) p.resources[kGold] -= machine.cost[r];
    NormalDialogArgs a;
    a.text = Fmt(TextLine(tx, game::TextFileId::TownCommand, kTownCommandBought), machine.nameSingular.c_str());
    world.G(a.text);
    world.host->NormalDialog(a);
}

// ---- TShipWindow ----

// TShipWindow::TShipWindow GOG 0x5d1ef0
ShipWindow::ShipWindow(ScreenWorld& w, int type) : AdvPopup(w, 235, 106, 329, 388, 0x12) {
    Ui& u = *w.ui;
    BitmapBorder* back = Own(std::make_unique<BitmapBorder>(u, 0, 0, width, height, 0, "TPShip.pcx", kPictureBorder));
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (w.localPlayer, host-supplied).
    back->SetPlayerColors(w.localPlayer);
    Own(std::make_unique<TextWidget>(u, 0, 15, width, 30, nullptr, "bigfont.fnt", 7, 1, 1, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 0, 210, width, 30, nullptr, "medfont.fnt", 1, 2, 1, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 84, 285, 66, 20, "1000", "smalfont.fnt", 1, 3, 1, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 179, 285, 66, 20, "10", "smalfont.fnt", 1, 4, 1, 0, kTextKind));
    Own(std::make_unique<IconWidget>(u, 101, 245, 32, 32, -1, "resource.def", 6, 0, false, 0, IconWidget::kPlain));
    Own(std::make_unique<IconWidget>(u, 196, 245, 32, 32, -1, "resource.def", 0, 0, false, 0, IconWidget::kPlain));
    Own(std::make_unique<BitmapBorder>(u, 100, 69, 128, 96, 5, "tpshipbk.pcx", kPictureBorder));
    boatIcon = Own(std::make_unique<IconWidget>(u, 116, 85, 96, 64, kBoat, kBoatDefNames[type], 0, 7, false, 0,
                                                IconWidget::kPlain));
    Own(std::make_unique<BitmapBorder>(u, 8, 363, 312, 17, kStatusBorder, "StatBar.pcx", kPictureBorder));
    Own(std::make_unique<TextWidget>(u, 8, 363, 312, 17, nullptr, "smalfont.fnt", 1, kStatusText, 1, 0, kTextKind));
    Own(std::make_unique<Button>(u, 42, 312, 64, 30, kBuy, "iBUY30.def", 0, 1, true, 28, kButtonStyle));
    Own(std::make_unique<Button>(u, 224, 312, 64, 30, kCancel, "iCancel.def", 0, 1, true, 1, kButtonStyle));
    for (Widget* wd : widgets) AddWidget(wd, -1);
    if (!w.LocalHuman(w.currentPlayer)) GetWidget(kBuy)->Enable(false);
    SetWinText(w, *this, 12);
    const map::PlayerState& local = w.game->players[size_t(w.localPlayer)];
    if (!(local.resources[kGold] >= 1000 && local.resources[0] >= 10)) DimBuy(*this, kBuy);
}

void ShipWindow::SetRolloverText(int codeY) {
    std::string text;
    if (codeY == kCancel)
        text = world.General(kTextDoNotBuildShip);
    else if (codeY == kBuy)
        text = world.General(kTextBuildShip);
    StatusLine(world, *this, text, kStatusBorder, kStatusText);
}

int ShipWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    if (msg.id == kMsgMouseMove) {
        ui.wm->ConvertToHover(msg);
        if (msg.codeY != ui.wm->lastHover) {
            ui.wm->lastHover = msg.codeY;
            SetRolloverText(msg.codeY);
        }
        return 1;
    }
    const long elapsed = static_cast<long>(ui.Time() - ui.timers[0]);
    if (elapsed >= 0) {
        ui.timers[0] += uint32_t(elapsed > 100 ? elapsed : 100);
        if (++boatFrame >= SpriteFrames(*boatIcon->sprite, 7)) boatFrame = 0;
        boatIcon->SetIconFrame(boatFrame);
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    }
    return 1;
}

void RunShipyard(ScreenWorld& world, int type) {
    // not reproduced: memError GOG 0x4f42c0 (only when operator new returns NULL; an allocation failure throws here)
    ShipWindow window(world, type);
    window.DoModal(false);
}

}  // namespace h3::ui::screens
