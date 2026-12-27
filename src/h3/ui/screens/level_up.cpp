#include "h3/ui/screens/level_up.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "h3/mod/options.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/screens/hero_screen.h"

namespace h3::ui::screens {

namespace {

constexpr int kTextLevelUpOr = 5, kTextSingleChoice = 204, kTextChoice = 205, kTextTitle = 445, kTextHero = 446;
constexpr int kBorderColor = 45;  // g_systemPalette->Palette[45]
constexpr int kKeyLeft = 2, kKeyRight = 3;  // LEVELUP_SELECT_LEFT_KEY / RIGHT_KEY: the keys 1 and 2
constexpr int kAcceptHotkey1 = 1, kAcceptHotkey2 = 28;

std::string Format(const char* format, ...) {
    char b[1024];
    va_list a;
    va_start(a, format);
    std::vsnprintf(b, sizeof b, format, a);
    va_end(a);
    return b;
}

// g_secondarySkillLevels[choice % 3] and akSSkillTraits[choice / 3 - 1].m_name of a secskill.def frame.
std::string LevelName(const ScreenWorld& w, int choice) {
    return TextLine(w.db->texts, game::TextFileId::SkillLevelNames, choice % 3);
}
std::string SkillName(const ScreenWorld& w, int choice) {
    const int skill = choice / 3 - 1;
    return skill >= 0 && size_t(skill) < w.db->secondarySkills.size() ? w.db->secondarySkills[size_t(skill)].name
                                                                       : std::string();
}

}  // namespace

// TLevelUpWindow::TLevelUpWindow GOG 0x4f8880 (CAdvPopup's constructor, bitmapBorder, textWidget, iconWidget,
// coloredBorderFrame and button are ours; the pointer set to the adventure arrow; g_dialogDeadline is the caller's).
LevelUpWindow::LevelUpWindow(ScreenWorld& w, const game::HeroState& hero, int gainedSkill, int firstChoice,
                             int secondChoice, uint32_t dl)
    : AdvPopup(w, 205, 65, 385, 470, 0x12), leftSkill(firstChoice), rightSkill(secondChoice), deadline(dl), hd_(mod::Current().hd.levelUpWindow), heroId_(hero.id) {
    // CAdvPopup::CAdvPopup 0x41b040 is AdvPopup's; bitmapBorder 0x4502d0, textWidget 0x5bc280, iconWidget 0x4ea720,
    // coloredBorderFrame 0x450130 and button 0x455ef0 are ours; m_widgets' growth 0x404140, 0x48d940, 0x54d120
    // (std::vector).
    Ui& u = *w.ui;
    widgets.reserve(25);
    w.host->SetPointer(0, 1);  // mouseManager::setPointer(0, ADVENTURE_SET)
    auto text = [&](int x, int y, int wd, int h, const std::string& t, const char* font, int id, uint32_t justify) {
        Own(std::make_unique<TextWidget>(u, x, y, wd, h, t.c_str(), font, kColorPrimary, id, justify, 0, kTextKind));
    };
    BitmapBorder* background = Own(std::make_unique<BitmapBorder>(u, 0, 0, 385, 470, kBackground, "lvlupbkg.pcx", kPictureBorder));
    background->SetPlayerColors(hero.owner);
    const char* const known = game::HeroPortraitName(*w.db, hero.picture, true);
    const std::string portrait = known ? known : "";
    Own(std::make_unique<BitmapBorder>(u, 171, 66, 58, 64, kPortrait, portrait.c_str(), kPictureBorder));
    const std::string name = game::HeroNameText(hero);
    text(23, 22, 339, 23, Format(w.General(kTextTitle), name.c_str()), "medfont.fnt", kText1, 5);
    text(23, 151, 339, 23, Format(w.General(kTextHero), name.c_str(), int(hero.level), HeroClassName(w, hero).c_str()),
         "medfont.fnt", kText2, 5);
    text(23, 242, 339, 23,
         Format("%s +1", TextLine(w.db->texts, game::TextFileId::PrimaryStatNames, gainedSkill)), "medfont.fnt",
         kText3, 5);
    Own(std::make_unique<IconWidget>(u, 174, 190, 42, 42, kPrimarySkill, "pskil42.def", gainedSkill, 0, false, 0, 0x10));
    const int color = (*u.systemPalette)[kBorderColor];
    if (secondChoice != -1) {
        const bool rus = mod::Current().russianPlaces;  // RUS 0x4f90a2, 0x4f90a9
        constexpr int kChoiceY = 270, kChoiceH = 52, kRusChoiceY = 260, kRusChoiceH = 68;
        text(23, rus ? kRusChoiceY : kChoiceY, 339, rus ? kRusChoiceH : kChoiceH,
             Format(w.General(kTextChoice), LevelName(w, firstChoice).c_str(), SkillName(w, firstChoice).c_str(),
                    LevelName(w, secondChoice).c_str(), SkillName(w, secondChoice).c_str()),
             "medfont.fnt", kText4, 1);
        text(169, 325, 50, 46, w.General(kTextLevelUpOr), "medfont.fnt", kText5, 5);
        Own(std::make_unique<ColoredBorderFrame>(u, 122, 325, 47, 46, kSkillBorder1, color, 0x400))->status &= ~kStDrawn;
        Own(std::make_unique<ColoredBorderFrame>(u, 220, 325, 47, 46, kSkillBorder2, color, 0x400))->status &= ~kStDrawn;
        Own(std::make_unique<IconWidget>(u, 124, 326, 44, 44, kSkillIcon1, "secskill.def", firstChoice, 0, false, 0, 0x10));
        Own(std::make_unique<IconWidget>(u, 222, 326, 44, 44, kSkillIcon2, "secskill.def", secondChoice, 0, false, 0, 0x10));
        text(102, 375, 87, 40, LevelName(w, firstChoice) + "\n" + SkillName(w, firstChoice), "smalfont.fnt", kText6, 5);
        text(200, 375, 87, 40, LevelName(w, secondChoice) + "\n" + SkillName(w, secondChoice), "smalfont.fnt", kText7, 5);
    } else if (firstChoice != -1) {
        text(23, 270, 339, 52,
             Format(w.General(kTextSingleChoice), LevelName(w, firstChoice).c_str(), SkillName(w, firstChoice).c_str()),
             "medfont.fnt", kText4, 1);
        Own(std::make_unique<ColoredBorderFrame>(u, 169, 325, 47, 46, kSkillBorder1, color, 0x400));
        Own(std::make_unique<IconWidget>(u, 170, 326, 44, 44, kSkillIcon1, "secskill.def", firstChoice, 0, false, 0, 0x10));
        text(149, 375, 87, 40, LevelName(w, firstChoice) + "\n" + SkillName(w, firstChoice), "smalfont.fnt", kText6, 5);
        selected = kSkillIcon1;
    }
    Button* accept = Own(std::make_unique<Button>(u, 296, 413, 64, 30, kAccept, "iokay.def", 0, 1, false, 0, kButtonStyle));
    accept->SetHotkey(kAcceptHotkey1);
    accept->SetHotkey(kAcceptHotkey2);
    accept->Enable(firstChoice == -1 || secondChoice == -1);
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

// TLevelUpWindow::~TLevelUpWindow GOG 0x4f9730.
LevelUpWindow::~LevelUpWindow() {
    DeleteWidgets();  // then CAdvPopup::~CAdvPopup 0x41b120 (AdvPopup's)
}

// TLevelUpWindow::TLevelUpWindow GOG 0x4f8880, the g_dialogDeadline lines (the first after g_levelUpWindow is set,
// the others after the widgets): playerData::isLocalHuman 0x4bad80, CTurnDuration::isOn 0x557a80, isClose 0x557d00,
// GameTime::get 0x4f82e0.
uint32_t LevelUpDeadline(uint32_t current, const LevelUpTimes& t) {
    if (t.remoteOn && !t.currentLocalHuman) current = t.turnWorld.time() + 15000;
    if (t.turn && t.turn->IsOn(t.turnWorld) && t.turn->IsClose(t.turnWorld, 15000)) current = t.turnWorld.time() + 15000;
    if (t.goSolo) current = t.turnWorld.time() + 2000;
    return current;
}

uint32_t CheckLevelDeadline(uint32_t deadline, bool multiplayer, const std::function<bool()>& turnExpired) {
    if (multiplayer && turnExpired && turnExpired()) return kCheckLevelExpiredDeadline;
    return deadline;
}

// The selection tail of the handler: one border shown, the other hidden, the accept button enabled, the window drawn.
void LevelUpWindow::Select(int border) {
    const bool left = border == kSkillBorder1;
    if (Widget* l = GetWidget(kSkillBorder1)) {
        if (left) l->status |= kStDrawn;
        else l->status &= ~kStDrawn;
    }
    if (Widget* r = GetWidget(kSkillBorder2)) {
        if (left) r->status &= ~kStDrawn;
        else r->status |= kStDrawn;
    }
    selected = left ? kSkillIcon1 : kSkillIcon2;
    if (Widget* a = GetWidget(kAccept)) a->Enable(true);
    DrawWindow(true, -65535, 65535);
}

// HD Mod's 0x010387c0 around it (HD.UI.Ext.LvlUpDlg).
int LevelUpWindow::WindowHandler(Message& msg) {
    if (!hd_ || msg.id != kMsgWidget) return WindowHandlerOriginal(msg);
    if (msg.codeX == kEvRightSelect && msg.codeY == kPortrait) world.host->HeroView(heroId_, 1, 1, true);
    if (msg.codeX == kEvSelect) {
        if (msg.codeY == kPortrait) world.host->HeroView(heroId_, 1, 1, false);
        if (msg.codeY >= kSkillIcon1 && msg.codeY <= kSkillBorder2) {
            // HD's own statics: the first click of a pair may have been in the window before.
            static bool first = false;
            static uint32_t at = 0;
            const uint32_t now = ui.Time();
            if (ui.host->DoubleClick(first && now - at < kDoubleClick)) {
                first = false;
                msg = Message{};
                msg.id = kMsgWidget;
                msg.codeX = kEvDeselect;
                msg.codeY = kAccept;
                return WindowHandlerOriginal(msg);
            }
            first = true;
            at = now;
        }
    }
    return WindowHandlerOriginal(msg);
}
// TLevelUpWindow::windowHandler GOG 0x4f9780.
int LevelUpWindow::WindowHandlerOriginal(Message& msg) {
    if (!deadline) {
        const int result = AdvPopup::WindowHandler(msg);  // CAdvPopup::windowHandler 0x41b1c0
        if (result) {
            if (world.host->TurnExpired()) ui.wm->dialogReturn = kTimeout;  // g_turnDuration.isExpired 0x557aa0
            return result;
        }
    }
    ui.host->PollSound();
    if (deadline && ui.IsPast(deadline)) {
        msg.id = kMsgWidget;
        ui.wm->dialogReturn = kTimeout;
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        deadline = 0;
        return kForward;
    }
    if (msg.id == kMsgKeyDown) {
        if (msg.codeX == kKeyRight && rightSkill != -1) {
            Select(kSkillBorder2);
            return kConsume;
        }
        if (msg.codeX == kKeyLeft && leftSkill != -1) {
            // The left key shows the left border and hides the right one only when there is one.
            if (Widget* l = GetWidget(kSkillBorder1)) l->status |= kStDrawn;
            if (rightSkill != -1)
                if (Widget* r = GetWidget(kSkillBorder2)) r->status &= ~kStDrawn;
            selected = kSkillIcon1;
            if (Widget* a = GetWidget(kAccept)) a->Enable(true);
            DrawWindow(true, -65535, 65535);
            return kConsume;
        }
    } else if (msg.id == kMsgMouseMove) {
        const int hover = FindWidget(msg.mouseX, msg.mouseY);
        if (hover != lastHoverId) {
            lastHoverId = hover;
            if (hover != -1) world.host->SetPointer(0, 1);
        }
    } else if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvRightSelect) {
            int skill = -1;
            if (msg.codeY == kSkillIcon1 || msg.codeY == kSkillBorder1) skill = leftSkill;
            if (msg.codeY == kSkillIcon2 || msg.codeY == kSkillBorder2) skill = rightSkill;
            if (skill != -1) {
                // normalDialog(akSSkillTraits[skill / 3 - 1].m_levelNames[skill % 3], 4, ...): the level's description.
                const int index = skill / 3 - 1;
                NormalDialogArgs a;
                if (index >= 0 && size_t(index) < world.db->secondarySkills.size())
                    a.text = world.db->secondarySkills[size_t(index)].description[skill % 3];
                a.type = kMbPopup;
                world.host->NormalDialog(a);
            }
        }
        // The right click falls through into the selection (WIDGET_DESELECT) arm.
        if (msg.codeX == kEvRightSelect || msg.codeX == kEvDeselect) {
            if (msg.qualifier & kModRight) return 0;
            switch (msg.codeY) {
            case kSkillIcon1:
            case kSkillBorder1: {
                Widget* r = GetWidget(kSkillBorder2);
                if (Widget* l = GetWidget(kSkillBorder1)) l->status |= kStDrawn;
                if (r) r->status &= ~kStDrawn;
                selected = kSkillIcon1;
                if (Widget* a = GetWidget(kAccept)) a->Enable(true);
                DrawWindow(true, -65535, 65535);
                return kConsume;
            }
            case kSkillIcon2:
            case kSkillBorder2:
                Select(kSkillBorder2);
                return kConsume;
            case kAccept:
                msg.id = kMsgWidget;
                ui.wm->dialogReturn = selected;
                msg.codeY = kEvEndDialog;
                msg.codeX = kEvEndDialog;
                return kForward;
            default:
                return 0;
            }
        }
    }
    return 0;
}

}  // namespace h3::ui::screens
