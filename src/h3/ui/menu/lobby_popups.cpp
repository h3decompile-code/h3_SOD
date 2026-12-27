#include "h3/ui/menu/lobby_popups.h"

#include <cstdio>

#include "h3/ui/sprite.h"

namespace h3::ui::menu {

// SingleSelPopup::netPump: swapped with the game a two-game test runs.
const RegisterWindowGlobal kRegisterNetPump(&SingleSelPopup::netPump);

namespace {
constexpr int kPrimary = 1;
}  // namespace

// The widgets' default constructor leaves the id as the heap had it; here 0.
SpriteWidget::SpriteWidget(Ui& u, int x0, int y0, res::Def* s, int f) : Widget(u, x0, y0, 0, 0, 0, 0), sprite(s), frame(f) {
    width = int16_t(s->width);
    height = int16_t(s->height);
    frame %= SpriteFrames(*s, 0);
}

// CSpriteWidget::draw GOG 0x575750: frame `frame` of sequence 0 at the widget's place (tblit).
void SpriteWidget::Draw() const {
    SpriteDraw(*sprite, ui.blend, 0, frame, 0, 0, width, height, ui.Screen(), x + parent->x, y + parent->y, false, true);
}

BitmapWidget::BitmapWidget(Ui& u, int x0, int y0, res::Pcx8Resource* img) : Widget(u, x0, y0, 0, 0, 0, 0), image(img) {
    width = int16_t(img->pcx.width);
    height = int16_t(img->pcx.height);
}

// CBitmapWidget::draw GOG 0x575a20: the whole picture at the widget's place (tblit).
void BitmapWidget::Draw() const {
    DrawPcx8(image->pcx, 0, 0, image->pcx.width, image->pcx.height, ui.Screen(), x + parent->x, y + parent->y, true);
}

// CSingleSelPopup::handleMessage GOG 0x575430: in a network game the session's handler first (checkHandleNet(1, 0);
// a message that aborts popups ends this one). CDPlayHeroes::getNetMsgHandler GOG 0x5537a0 is netPump: the lobby's
// handler while the lobby runs, the adventure manager's during the game.
int SingleSelPopup::HandleMessage(Message& msg) {
    if (msg.id != kMsgRightUp) {
        if (netPump) {
            netPump->CheckHandleNet(1, nullptr);
            if (netPump->AbortPopupMsg()) {
                msg.id = kMsgWidget;
                ui.wm->dialogReturn = msg.codeY;
                msg.codeY = kEvEndDialog;
                msg.codeX = kEvEndDialog;
                return kForward;
            }
        }
        // heroWindow::handleMessage: its `return 0` body is folded with inputManager::main's in the exe.
        // Inlined here: inputManager::main GOG 0x4ec560 (return 0: Window::HandleMessage's base body).
        return Window::HandleMessage(msg);
    }
    msg.id = kMsgWidget;
    ui.wm->dialogReturn = msg.codeY;
    msg.codeY = kEvEndDialog;
    msg.codeX = kEvEndDialog;
    return kForward;
}

bool BonusDlg::CreateWin(const char* title, res::Def* sprite, int frame, const char* bottom, const char* description) {
    if (!Setup(300, 225, 200, 150)) return false;
    if (SpriteFrames(*sprite, 0) == 0) return false;
    Add(std::make_unique<TextWidget>(ui, 10, 26, width - 20, 36, title, "medfont.fnt", kPrimary, -1, 1, 0, kTextKind));
    Add(std::make_unique<SpriteWidget>(ui, (width - int(sprite->width)) / 2, 60, sprite, frame));
    Add(std::make_unique<TextWidget>(ui, 10, 95, width - 20, 18, bottom, "smalfont.fnt", kPrimary, -1, 1, 0, kTextKind));
    Add(std::make_unique<TextWidget>(ui, 15, 120, width - 30, height - 120, description, "smalfont.fnt", kPrimary, -1, 1, 0, kTextKind));
    return true;
}

bool BonusDlg::CreateWin(const char* title, res::Pcx8Resource* image, const char* bottom, const char* description) {
    if (!Setup(300, 225, 200, 150)) return false;
    Add(std::make_unique<TextWidget>(ui, 10, 26, width - 20, 36, title, "medfont.fnt", kPrimary, -1, 1, 0, kTextKind));
    Add(std::make_unique<BitmapWidget>(ui, (width - image->pcx.width) / 2, 60, image));
    Add(std::make_unique<TextWidget>(ui, 10, 95, width - 20, 18, bottom, "smalfont.fnt", kPrimary, -1, 1, 0, kTextKind));
    Add(std::make_unique<TextWidget>(ui, 15, 120, width - 30, height - 120, description, "smalfont.fnt", kPrimary, -1, 1, 0, kTextKind));
    return true;
}

bool HeroDlg::CreateWin(res::Pcx8Resource* heroPic, const char* heroName, res::Def* specialtyIcon, int frame,
                        const char* specialtyName, const char* className, const char* caption, const char* specialtyCaption) {
    if (!Setup(250, 172, 300, 256)) return false;
    if (SpriteFrames(*specialtyIcon, 0) == 0) return false;
    Add(std::make_unique<TextWidget>(ui, 30, 26, width - 60, 36, caption, "medfont.fnt", kPrimary, -1, 1, 0, kTextKind));
    Add(std::make_unique<BitmapWidget>(ui, (width - heroPic->pcx.width) / 2, 56, heroPic));
    char text[256];
    std::snprintf(text, sizeof text, "%s - %s", heroName, className);
    Add(std::make_unique<TextWidget>(ui, 30, 91, width - 60, 18, text, "smalfont.fnt", kPrimary, -1, 1, 0, kTextKind));
    Add(std::make_unique<TextWidget>(ui, 30, 122, width - 60, 36, specialtyCaption, "medfont.fnt", kPrimary, -1, 1, 0, kTextKind));
    Add(std::make_unique<SpriteWidget>(ui, (width - int(specialtyIcon->width)) / 2, 149, specialtyIcon, frame));
    Add(std::make_unique<TextWidget>(ui, 30, int(specialtyIcon->height) + 151, width - 60, 36, specialtyName, "smalfont.fnt",
                                     kPrimary, -1, 1, 0, kTextKind));
    return true;
}

bool TownDlg::CreateWin(res::Def* town, int frame, const char* townName, const char* caption, const char* creaturesCaption,
                        const int32_t* creatures, const char* const* creatureNames) {
    if (!Setup(272, 140, 256, 320)) return false;
    if (SpriteFrames(*town, 0) == 0) return false;
    Add(std::make_unique<TextWidget>(ui, 10, 26, width - 20, 36, caption, "medfont.fnt", kPrimary, -1, 1, 0, kTextKind));
    Add(std::make_unique<SpriteWidget>(ui, (width - int(town->width)) / 2, 60, town, frame));
    Add(std::make_unique<TextWidget>(ui, 10, 95, width - 20, 18, townName, "smalfont.fnt", kPrimary, -1, 1, 0, kTextKind));
    Add(std::make_unique<TextWidget>(ui, 10, 127, width - 20, 36, creaturesCaption, "medfont.fnt", kPrimary, -1, 1, 0, kTextKind));
    const int center = width / 2;
    int iconX = center - 68;
    for (int slot = 0; slot < game::kArmySlotCount; ++slot) {
        if (slot == 3) iconX = center - 88;
        const int rowY = slot < 3 ? 159 : 235;
        IconWidget* portrait = Add(std::make_unique<IconWidget>(ui, iconX, rowY, 32, 32, slot, "cprsmall.def", 0, 0, false, 0,
                                                                IconWidget::kPlain));
        portrait->SetIconFrame(creatures[slot] + 2);
        Add(std::make_unique<TextWidget>(ui, iconX - 10, slot < 3 ? 193 : 267, 52, 32, creatureNames[slot],
                                         "tiny.fnt", kPrimary, -1, 1, 0, kTextKind));
        iconX += 52;
    }
    return true;
}

bool TeamAlignmentDlg::CreateWin(const char* caption, const char* numberFormat) {
    const int dialogHeight = ((numTeams * 50 + 56) / 64 + 1) * 64;
    if (!Setup(272, (600 - dialogHeight) / 2, 256, dialogHeight)) return false;
    Add(std::make_unique<TextWidget>(ui, 10, 20, width - 20, 36, caption, "medfont.fnt", kPrimary, -1, 1, 0, kTextKind));
    for (int team = 0; team < numTeams; ++team) {
        const int rowY = team * 50 + 56;
        char text[256];
        std::snprintf(text, sizeof text, numberFormat, team + 1);
        Add(std::make_unique<TextWidget>(ui, 10, rowY, width - 20, 18, text, "smalfont.fnt", kPrimary, -1, 1, 0, kTextKind));
        int count = 0;
        for (int p = 0; p < 8; ++p)
            if (teamMasks[team] & (1 << p)) ++count;
        int xStart = (width - (count * 18 - 3)) / 2;
        for (int p = 0; p < 8; ++p) {
            if (!(teamMasks[team] & (1 << p))) continue;
            auto flag = std::make_unique<IconWidget>(ui, xStart, rowY + 20, 15, 20, -1, "itgflags.def", 0, 0, false, 0,
                                                     IconWidget::kPlain);
            flag->SendMessage(kCmdSetIconFrame, p);
            Add(std::move(flag));
            xStart += 18;
        }
    }
    return true;
}

}  // namespace h3::ui::menu
