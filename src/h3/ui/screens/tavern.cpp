#include "h3/ui/screens/tavern.h"

#include <cstdio>
#include <cstring>

#include "h3/game/hero_skills.h"
#include "h3/mod/hd_invite.h"
#include "h3/mod/options.h"
#include "h3/ui/screens/hero_screen.h"

namespace h3::ui::screens {

namespace {
constexpr int kTextHeroSummary = 216, kTextRumor = 217;
constexpr int kGold = content::Raw(content::Resource::Gold);
const char* TavernInfo(const ScreenWorld& w, int line) { return TextLine(w.db->texts, game::TextFileId::TavernInfo, line); }

std::string HeroName(const game::HeroState& h) { return game::HeroNameText(h); }

// The selected hero's line: name, level, class and artifact count; with one artifact the last two characters become
// "." (the plural's ending cut). Not reproduced: a line shorter than two characters (the original writes before
// g_text).
std::string HeroSummary(const ScreenWorld& w, const game::HeroState& h) {
    const int artifacts = game::BackpackArtifactCount(h, false) + game::EquippedArtifactCount(h, false);
    char buf[768];
    std::snprintf(buf, sizeof buf, w.General(kTextHeroSummary), HeroName(h).c_str(), int(h.level),
                  HeroClassName(w, h).c_str(), artifacts);
    if (artifacts == 1) {
        const size_t end = std::strlen(buf);
        if (end < 2) {
            w.Refuse(__LINE__);
            return buf;
        }
        buf[end - 2] = '.';
        buf[end - 1] = 0;
    }
    return buf;
}
}  // namespace

// TTavernWindow::TTavernWindow GOG 0x5d70b0
TavernWindow::TavernWindow(ScreenWorld& w, int x0, int y0)
    : AdvPopup(w, x0, y0, 0x18b, 0x1f8, 0x12), hdMouse_(w.ui->input, mod::HdInviteOn()) {
    Ui& u = *w.ui;
    Own(std::make_unique<BitmapBorder>(u, 0, 0, width, height, 0, "TPTavern.pcx", kPictureBorder));
    Own(std::make_unique<BitmapBorder>(u, 29, 372, 234, 36, 10, "TPTavDes.pcx", kPictureBorder));
    Own(std::make_unique<BitmapBorder>(u, 7, 478, 381, 19, 13, "TPTavRol.pcx", kPictureBorder));
    Own(std::make_unique<BitmapBorder>(u, 70, 297, 62, 68, int(kSelector0), "TPTavSel.pcx", kPictureBorder));
    Own(std::make_unique<BitmapBorder>(u, 160, 297, 62, 68, int(kSelector1), "TPTavSel.pcx", kPictureBorder));
    Own(std::make_unique<TextWidget>(u, 0, 20, width, 30, nullptr, "bigfont.fnt", 7, 1, 1, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 35, 188, 326, 80, nullptr, "smalfont.fnt", 1, int(kRumorText), 1, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 29, 271, 233, 30, nullptr, "bigfont.fnt", 7, 3, 1, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 273, 320, 94, 20, nullptr, "smalfont.fnt", 1, int(kPrice), 1, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 29, 372, 234, 40, nullptr, "smalfont.fnt", 1, int(kSummary), 1, 0, kTextKind));
    rolloverText = Own(std::make_unique<TextWidget>(u, 7, 478, 381, 20, nullptr, "smalfont.fnt", 1, 14, 1, 0, kTextKind));
    Own(std::make_unique<BitmapBorder>(u, 72, 299, 58, 64, kRecruit0, nullptr, kPictureBorder));
    Own(std::make_unique<BitmapBorder>(u, 162, 299, 58, 64, kRecruit1, nullptr, kPictureBorder));
    Own(std::make_unique<Border>(u, 272, 285, 96, 54, kRumor, 1));
    Own(std::make_unique<Button>(u, 272, 355, 96, 54, kHire, "TPTav01.def", 0, 1, false, 28, kButtonStyle));
    Own(std::make_unique<Button>(u, 22, 428, 64, 30, kThievesGuild, "TPTav02.def", 0, 1, false, 20, kButtonStyle));
    Own(std::make_unique<Button>(u, 310, 428, 64, 30, kCancel, mod::SodSpCancelPicture(), 0, 1, true, 1, kButtonStyle));
    for (Widget* wd : widgets) AddWidget(wd, -1);
    HdMakeWidgets();
}

int TavernWindow::Open(int newPriority, bool update) {
    world.host->VideoOpen(6, 0x110, 0x68, 0, 0, 1, 1, 1);
    const int result = AdvPopup::Open(newPriority, update);
    if (result) world.host->VideoClose();
    return result;
}

void TavernWindow::Close(bool update) {
    world.host->VideoClose();
    AdvPopup::Close(update);
}

void TavernWindow::SetRolloverText(int codeY) {
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (players[world.localPlayer], host-supplied).
    const map::PlayerState& local = world.game->players[size_t(world.localPlayer)];
    std::string text;
    switch (codeY) {
    case kRecruit0:
    case kRecruit1: {
        const int32_t id = local.tavernHeroes[size_t(codeY - kRecruit0)];
        if (id != -1) text = Format1(TavernInfo(world, 4), HeroName(world.game->heroes[size_t(id)]).c_str());
        break;
    }
    case kThievesGuild:
        text = TavernInfo(world, 5);
        break;
    case kHire:
        if (world.LocalHuman(world.currentPlayer)) {
            const map::PlayerState& cur = world.game->players[size_t(world.currentPlayer)];
            if (cur.resources[kGold] < kHeroGoldCost) {
                text = TavernInfo(world, 0);
            } else if (cur.heroCount == 8) {
                char buf[768];
                std::snprintf(buf, sizeof buf, TavernInfo(world, 1), 8);
                text = buf;
            } else if (!mapTavern && world.Town().visitingHero != -1) {
                text = TavernInfo(world, 2);
            } else if (local.tavernHeroes[size_t(selectedRecruit)] != -1) {
                const game::HeroState& recruit = world.game->heroes[size_t(local.tavernHeroes[size_t(selectedRecruit)])];
                char buf[768];
                std::snprintf(buf, sizeof buf, TavernInfo(world, 3), HeroName(recruit).c_str(), HeroClassName(world, recruit).c_str());
                text = buf;
            }
        } else {
            // The text is left as it was: the original's g_text holds what the last sprintf wrote.
            world.Refuse(__LINE__);
        }
        break;
    case kRumor:
        text = TavernInfo(world, 6);
        break;
    case kCancel:
        text = TavernInfo(world, 7);
        break;
    }
    rolloverText->SetText(text.c_str());
    DrawWindow(false, 13, 14);
}

int TavernWindow::HandleOriginal(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    const map::PlayerState& local = world.game->players[size_t(world.localPlayer)];
    switch (msg.id) {
    case kMsgWidget:
        if (msg.codeX == kEvDeselect) {
            switch (msg.codeY) {
            case kThievesGuild:
                world.host->VideoPause();
                world.host->ThievesGuild(-1);
                world.host->VideoResume();
                break;
            case kHire:
            case kCancel:
                ui.wm->dialogReturn = msg.codeY;
                msg.codeX = msg.codeY = kEvEndDialog;
                return kForward;
            }
        } else if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            if (msg.codeY >= kRecruit0 && msg.codeY <= kRecruit1) {
                selectedRecruit = msg.codeY - kRecruit0;
                const int32_t recruitId = local.tavernHeroes[size_t(selectedRecruit)];
                if (recruitId != -1) {
                    BroadcastMessage(kMsgWidget, kCmdSetStatus, selectedRecruit + kSelector0, kStDrawn);
                    BroadcastMessage(kMsgWidget, kCmdClearStatus, kSelector1 - selectedRecruit, kStDrawn);
                    tavernHero = recruitId;
                    const std::string summary = HeroSummary(world, world.game->heroes[size_t(recruitId)]);
                    Message m;
                    m.id = kMsgWidget;
                    m.codeX = kCmdSetText;
                    m.codeY = 7;
                    m.text = summary.c_str();
                    BroadcastMessage(m);
                    if (msg.qualifier & kModRight) {
                        world.host->VideoPause();
                        world.host->HeroView(local.tavernHeroes[size_t(selectedRecruit)], 1, 0, true);
                        world.host->VideoResume();
                    }
                }
                if (!ui.host->VideoPlaying()) world.host->VideoOpen(6, 0x110, 0x68, 0, 0, 1, 1, 1);
                DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            }
        }
        break;
    case kMsgMouseMove:
        ui.wm->ConvertToHover(msg);
        if (msg.codeY != lastHover || msg.qualifier != lastQualifier) {
            lastHover = msg.codeY;
            lastQualifier = msg.qualifier;
            SetRolloverText(msg.codeY);
        }
        break;
    }
    return 1;
}

bool RunTavern(ScreenWorld& world, bool mapTavern, int& tavernHero, bool look) {
    mapTavern |= look;
    world.castleOpen = 1;
    bool hire;
    {
        TavernWindow window(world, 0xca, 0x30);
        window.mapTavern = mapTavern;
        SetWinText(world, window, 0x16);
        // One message record reused as the original does: a field set for one widget stays for the next.
        Message msg;
        msg.id = kMsgWidget;
        msg.codeX = kCmdSetPlayerColors;
        msg.codeY = 0;
        // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer, host-supplied).
        msg.extra = world.localPlayer;
        window.BroadcastMessage(msg);
        std::string rumour;
        if (!look && world.LocalHuman(world.currentPlayer)) {
            // a map rumour longer than its buffer runs on over the canned rumours' flags (map::RumourCString)
            const std::string text = h3::map::RumourCString(world.game->rumour).value_or(world.game->rumour.text);
            rumour = Format1(world.General(kTextRumor), text.c_str());
            msg.codeX = kCmdSetText;
            msg.codeY = TavernWindow::kRumorText;
            msg.text = rumour.c_str();
            window.BroadcastMessage(msg);
        }
        const std::string price = std::to_string(kHeroGoldCost);
        msg.text = price.c_str();
        msg.codeY = TavernWindow::kPrice;
        window.BroadcastMessage(msg);
        // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (world.localPlayer's record)
        const map::PlayerState& local = world.game->players[size_t(world.localPlayer)];
        tavernHero = -1;
        int recruit = local.tavernHeroes[0];
        if (recruit == -1) {
            window.WidgetClearStatus(TavernWindow::kSelector0, kStDrawn);
        } else {
            tavernHero = recruit;
            window.WidgetClearStatus(TavernWindow::kSelector1, kStDrawn);
            msg.codeX = kCmdSetImage;
            msg.codeY = TavernWindow::kRecruit0;
            msg.text = world.Portrait(world.game->heroes[size_t(recruit)].picture, true);
            window.BroadcastMessage(msg);
        }
        recruit = local.tavernHeroes[1];
        // With the first slot empty the message still has the last command: for a current player other than the
        // local human it sets the second portrait's player colours from the portrait name's address.
        // SoD_SP's LoHook 0x5d84d0 sets the command: the second portrait is shown.
        if (recruit != -1 && mod::SodSpLoaded()) msg.codeX = kCmdSetImage;
        if (recruit != -1 && local.tavernHeroes[0] == -1 && msg.codeX == kCmdSetPlayerColors) world.Refuse(__LINE__);
        if (recruit == -1) {
            window.WidgetClearStatus(TavernWindow::kSelector1, kStDrawn);
        } else {
            msg.codeY = TavernWindow::kRecruit1;
            msg.text = world.Portrait(world.game->heroes[size_t(recruit)].picture, true);
            window.BroadcastMessage(msg);
            if (tavernHero == -1) tavernHero = recruit;
        }
        std::string summary;
        if (tavernHero != -1) {
            summary = HeroSummary(world, world.game->heroes[size_t(tavernHero)]);
            msg.codeX = kCmdSetText;
            msg.codeY = TavernWindow::kSummary;
            msg.text = summary.c_str();
            window.BroadcastMessage(msg);
        }
        if (local.resources[6] < kHeroGoldCost || tavernHero == -1 || local.heroCount >= 8 ||
            (!mapTavern && world.Town().visitingHero != -1)) {
            Message dim;
            dim.id = kMsgWidget;
            dim.codeX = kCmdSetStatus;
            dim.codeY = TavernWindow::kHire;
            dim.extra = kStDimmedNoDraw;
            window.BroadcastMessage(dim);
        }
        if (look || !world.LocalHuman(world.currentPlayer)) window.GetWidget(TavernWindow::kHire)->Enable(false);
        window.tavernHero = tavernHero;
        window.DoModal(false);
        tavernHero = window.tavernHero;
        hire = world.ui->wm->dialogReturn == TavernWindow::kHire;
    }
    world.castleOpen = 0;
    return hire;
}

}  // namespace h3::ui::screens
