#include "h3/ui/screens/university_window.h"

#include <cstdio>
#include <optional>
#include <string>

#include "h3/game/hero_state.h"
#include "h3/game/player_did.h"
#include "h3/mod/options.h"

namespace h3::ui::screens {

namespace {
// genrltxt.txt lines.
constexpr int kTextResourcesHelp = 243, kTextUniversity = 603, kTextIntroduction = 604, kTextAlreadyKnows = 605,
              kTextCannotLearn = 606, kTextNoMoreSkills = 607, kTextCost = 608, kTextTuition = 609,
              kTextPurchase = 610, kTextGold = 626;
constexpr int kHelpUniversity = 22;  // Help.txt's "University Window" block (g_universityWindowHelp)
constexpr int kNoSkill = game::kSecondarySkillCount;         // kNumSecSkills: the purchase's button before a skill is chosen
constexpr int kGold = Raw(content::Resource::Gold);
// g_topBarPositions 0x643b60, g_buttonPositions 0x643b80.
constexpr int kTopBar[4][2] = {{26, 212}, {130, 212}, {234, 212}, {338, 212}};
constexpr int kButtonPos[4][2] = {{54, 234}, {158, 234}, {261, 234}, {365, 234}};

std::string Format(const char* f, const char* a, const char* b = nullptr, int n = 0) {
    char buf[1024];
    std::snprintf(buf, sizeof buf, f ? f : "", a, b, n);
    return buf;
}

const char* Level0(const ScreenWorld& w) { return TextLine(w.db->texts, game::TextFileId::SkillLevelNames, 0); }

// akSSkillTraits[skill]'s dword `field` read unchecked (QR-F-8, SkillTraitsCell: -1 and 28..71 read the strings around
// the table). A zero dword prints "(null)" under formatString / sprintf; refused where the memory is not modelled.
const char* SkillField(const ScreenWorld& w, int skill, int field) {
    const std::optional<const char*> cell = SkillTraitsCell(*w.db, skill, field);
    if (!cell) {
        w.Refuse(__LINE__);  // akSSkillTraits[skill] outside what is modelled
        return "";
    }
    return *cell ? *cell : "(null)";
}

const char* SkillName(const ScreenWorld& w, int skill) { return SkillField(w, skill, 0); }

// hero::getSecondarySkill(skill): the signed byte m_secondarySkills[skill] (+0xc9 + skill) of the hero's record, read
// unchecked (GOG 0x5f07d0: skill -1 is +0xc8, 28..71 the order bytes and the count after it). nullopt: outside the
// records.
std::optional<int8_t> SkillLevelByte(const ScreenWorld& w, const game::HeroState& h, int skill) {
    constexpr int64_t kSkillLevels = 0xc9;
    const std::optional<uint8_t> b = game::HeroRecordByte(w.game->heroes, h, kSkillLevels + skill);
    if (!b) return std::nullopt;
    return int8_t(*b);
}

// akHeroClassTraits[class].m_gainSecondarySkillChance[skill] (GOG 0x5f084a: [class * 0x40 + skill + 0x18] over the
// table pointer) for any class and skill: game::HeroClassTableByte. nullopt: not modelled (a name pointer's byte).
std::optional<uint8_t> ClassChanceByte(const ScreenWorld& w, const game::HeroState& h, int skill) {
    constexpr int64_t kRow = 0x40, kChances = 0x18;
    return game::HeroClassTableByte(w.db->heroClasses, int64_t(h.heroClass) * kRow + kChances + skill);
}

// The skills the window can run with: (skill + 1) * 3 is the button's frame, so -1 and above; past 71 the name reads
// memory after heroClassStrings (not modelled). Below -1 the negative frame draws before the DEF's frames.
bool SkillInRange(int skill) { return skill >= -1 && skill < 72; }

void Hide(Widget* w) { w->SendMessage(kCmdClearStatus, kStActive | kStDrawn); }
void Show(Widget* w) { w->SendMessage(kCmdSetStatus, kStActive | kStDrawn); }

UniversityWindow& Of(const Message& msg) { return *static_cast<UniversityWindow*>(msg.window); }

int CancelClick(Message& msg) {
    UniversityWindow& win = Of(msg);
    if (msg.codeX == kEvRightSelect) {
        NormalDialogArgs a;
        a.text = HelpText(win.world.db->texts, kHelpUniversity, 0, true);
        a.type = 4;
        win.world.host->NormalDialog(a);
        return 1;
    }
    if (msg.codeX == kEvDeselect && !(msg.qualifier & kModRight)) {
        win.SetSelectionMode();
        win.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        return 1;
    }
    return 0;
}

int ExitClick(Message& msg) {
    UniversityWindow& win = Of(msg);
    if (msg.codeX == kEvRightSelect) {
        NormalDialogArgs a;
        a.text = HelpText(win.world.db->texts, kHelpUniversity, 1, true);
        a.type = 4;
        win.world.host->NormalDialog(a);
        return 1;
    }
    if (msg.codeX == kEvDeselect && !(msg.qualifier & kModRight)) {
        msg.id = kMsgWidget;
        win.ui.wm->dialogReturn = 0;
        msg.codeX = msg.codeY = kEvEndDialog;
        return kForward;
    }
    return 0;
}

int PurchaseClick(Message& msg) {
    UniversityWindow& win = Of(msg);
    ScreenWorld& w = win.world;
    const int skill = win.selected.skill;
    if (msg.codeX == kEvRightSelect) {
        NormalDialogArgs a;
        a.text = Format(HelpText(w.db->texts, kHelpUniversity, 2, true), Level0(w), SkillName(w, skill),
                        UniversityWindow::kTuition);
        a.type = 4;
        a.res1 = 20;
        a.extra1 = skill * 3 + 3;
        w.host->NormalDialog(a);
        return 1;
    }
    if (msg.codeX == kEvDeselect && !(msg.qualifier & kModRight)) {
        game::HeroState& h = w.game->heroes[size_t(win.hero)];
        // Inlined here: hero::getPlayer GOG 0x4e56b0 (players[owner]).
        if (h.owner < 0 || h.owner >= game::kPlayerCount) {
            w.Refuse(__LINE__);  // getPlayer() of no owner
            return 1;
        }
        const game::Doing doing(game::Did::kLearnSkill, win.hero);
        w.game->players[size_t(h.owner)].resources[kGold] -= UniversityWindow::kTuition;
        if (skill >= 0 && skill < game::kSecondarySkillCount) {
            game::LearnSecondarySkill(h, skill, 1);
        } else if (!game::GiveSecondarySkillRaw(w.game->heroes, h, skill, 1)) {
            w.Refuse(__LINE__);  // giveSS past the skills: a byte outside the records
            return 1;
        }
        win.SetSelectionMode();
        win.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        return 1;
    }
    return 0;
}
}  // namespace

UniversitySkillButton::UniversitySkillButton(Ui& u, int x0, int y0, int w0, int h0, int id0, int skill0, ScreenWorld& w)
    : IconWidget(u, x0, y0, w0, h0, id0, "SecSkill.def", skill0 * 3, 0, false, 0, IconWidget::kPlain), skill(skill0),
      world(w) {}

bool UniversitySkillButton::HandleClick(bool down, bool right) {
    if (!down) return false;
    if (right) {
        NormalDialogArgs a;
        a.text = SkillField(world, skill, 1);  // akSSkillTraits[skill].m_levelNames[0]
        a.type = 4;
        world.host->NormalDialog(a);
        return true;
    }
    if (click) return true;
    static_cast<UniversityWindow*>(parent)->SkillClick(skill);
    return true;
}

UniversityWindow::UniversityWindow(ScreenWorld& w, int heroId, const std::array<int32_t, 4>& offered, bool townUniversity)
    : AdvPopup(w, 0, 0, 800, 600, 0), hero(heroId) {
    Ui& u = *w.ui;
    const game::GameTexts& tx = w.db->texts;
    int id = 100;
    x = 135;
    y = 206;
    width = 465;
    height = 388;
    type = 18;
    const auto sel = [&](Widget* wd) { selectionWidgets.push_back(wd); };
    const auto pur = [&](Widget* wd) { purchaseWidgets.push_back(wd); };
    BitmapBorder* background = Own(std::make_unique<BitmapBorder>(u, 0, 0, 465, 388, id++, "univers1.pcx", kPictureBorder));
    background->SetPlayerColors(w.localPlayer);
    sel(background);
    sel(Own(std::make_unique<TextWidget>(u, 21, 16, 422, 20, w.General(kTextUniversity), "medfont.fnt", 7, id++, 1, 0, kTextKind)));
    if (townUniversity)
        sel(Own(std::make_unique<IconWidget>(u, 157, 41, 150, 70, id++, "hallelem.def", 21, 0, false, 0, IconWidget::kPlain)));
    else
        sel(Own(std::make_unique<BitmapBorder>(u, 175, 36, 114, 80, id++, "univbldg.pcx", kPictureBorder)));
    sel(Own(std::make_unique<TextWidget>(u, 27, 129, 410, 70, w.General(kTextIntroduction), "smalfont.fnt", 1, id++, 1, 0, kTextKind)));
    for (int i = 0; i < 4; ++i) {
        Skill& s = skills[size_t(i)];
        s.skill = offered[size_t(i)];
        s.button = Own(std::make_unique<UniversitySkillButton>(u, kButtonPos[i][0], kButtonPos[i][1], 44, 44, id++, s.skill, w));
        sel(s.button);
        s.topBar = Own(std::make_unique<IconWidget>(u, kTopBar[i][0], kTopBar[i][1], 100, 18, id++, "Univcolr.def", 0, 0,
                                                    false, 0, IconWidget::kPlain));
        sel(s.topBar);
        s.bottomBar = Own(std::make_unique<IconWidget>(u, kTopBar[i][0], kTopBar[i][1] + 70, 100, 18, id++, "Univcolr.def",
                                                       0, 0, false, 0, IconWidget::kPlain));
        sel(s.bottomBar);
        s.text = Own(std::make_unique<TextWidget>(u, s.topBar->x, s.topBar->y, s.topBar->width, s.topBar->height,
                                                  SkillName(w, s.skill), "smalfont.fnt", 1, -1, 1, 0, kTextKind));
        sel(s.text);
        sel(Own(std::make_unique<TextWidget>(u, s.bottomBar->x, s.bottomBar->y, s.bottomBar->width, s.bottomBar->height,
                                             Level0(w), "smalfont.fnt", 1, -1, 1, 0, kTextKind)));
    }
    sel(Own(std::make_unique<BitmapBorder>(u, 199, 312, 66, 32, -1, "box64x30.pcx", kPictureBorder)));
    FuncButton* exit = Own(std::make_unique<FuncButton>(u, 200, 313, 64, 30, id++, "iOkay.def", &ExitClick, 0, 1));
    exit->SetHotkey(1);
    exit->SetHotkey(28);
    exit->SetHelpText(HelpText(tx, kHelpUniversity, 1, false), nullptr, true);
    sel(exit);
    pur(Own(std::make_unique<BitmapBorder>(u, 0, 0, 465, 388, id++, "univers2.pcx", kPictureBorder)));
    selected.text = Own(std::make_unique<TextWidget>(u, 179, 27, 100, 16, "", "smalfont.fnt", 1, id++, 1, 0, kTextKind));
    pur(selected.text);
    selected.button = Own(std::make_unique<UniversitySkillButton>(u, 210, 50, 44, 44, id++, kNoSkill, w));
    pur(selected.button);
    pur(Own(std::make_unique<TextWidget>(u, 179, 97, 100, 16, Level0(w), "smalfont.fnt", 1, id++, 1, 0, kTextKind)));
    purchaseText = Own(std::make_unique<TextWidget>(u, 28, 133, 409, 67, "", "smalfont.fnt", 1, id++, 1, 0, kTextKind));
    pur(purchaseText);
    IconWidget* gold = Own(std::make_unique<IconWidget>(u, 216, 208, 32, 32, id++, "resource.def", 0, 0, false, 0,
                                                        IconWidget::kPlain));
    gold->SetIconFrame(6);
    gold->SetHelpText(w.General(kTextGold), w.General(kTextResourcesHelp), true);
    pur(gold);
    w.G(std::to_string(kTuition));
    pur(Own(std::make_unique<TextWidget>(u, 196, 259, 69, 17, w.gText.c_str(), "smalfont.fnt", 1, id++, 1, 0, kTextKind)));
    pur(Own(std::make_unique<BitmapBorder>(u, 147, 299, 66, 34, -1, "box64x32.pcx", kPictureBorder)));
    purchaseButton = Own(std::make_unique<FuncButton>(u, 148, 300, 64, 32, id++, "iBuy30.def", &PurchaseClick, 0, 1));
    pur(purchaseButton);
    pur(Own(std::make_unique<BitmapBorder>(u, 251, 299, 66, 34, -1, "box64x32.pcx", kPictureBorder)));
    FuncButton* cancel = Own(std::make_unique<FuncButton>(u, 252, 300, 64, 32, id++, "iCancel.def", &CancelClick, 0, 1));
    cancel->SetHelpText(HelpText(tx, kHelpUniversity, 0, false), nullptr, true);
    cancel->SetHotkey(1);
    pur(cancel);
    rollover = Own(std::make_unique<TextWidget>(u, 8, 362, 448, 18, "", "smalfont.fnt", 1, id, 1, 0, kTextKind));
    for (Widget* wd : widgets) AddWidget(wd, -1);
    if (!mod::Current().hd.cosmetic) return;
    // HD.Fix.Cosmetic (HD_SOD 0x01037f90): the purchase page in the player's colours, its buttons' boxes of the
    // buttons' height.
    for (Widget* wd : widgets) {
        auto* border = dynamic_cast<BitmapBorder*>(wd);
        if (!border || !border->image) continue;
        constexpr int kBoxHeight = 0x20;
        if (_stricmp(border->image->Name(), "univers2.pcx") == 0) {
            border->SetPlayerColors(w.localPlayer);
        } else if (_stricmp(border->image->Name(), "box64x32.pcx") == 0) {
            border->SetImage("box64x30.pcx");
            border->height = kBoxHeight;
        }
    }
}

void UniversityWindow::SetSelectionMode() {
    for (Widget* wd : purchaseWidgets) Hide(wd);
    for (Widget* wd : selectionWidgets) Show(wd);
    for (Skill& s : skills) UpdateSkillButton(s);
    selected.skill = -1;
}

void UniversityWindow::UpdateSkillButton(Skill& s) {
    const game::HeroState& h = world.game->heroes[size_t(hero)];
    std::string text;
    const auto frames = [&](int f) {
        if (!s.topBar || !s.bottomBar) {
            world.Refuse(__LINE__);  // the purchase's skill has no bars (NULL)
            return;
        }
        s.topBar->SetIconFrame(f);
        s.bottomBar->SetIconFrame(f);
    };
    if (!SkillInRange(s.skill)) {
        world.Refuse(__LINE__);  // a skill whose frame or name is not modelled
        return;
    }
    // The level byte and the class's chance byte read unchecked (QR-F-8); the chance only for a level of 0 or below.
    const std::optional<int8_t> level = SkillLevelByte(world, h, s.skill);
    std::optional<uint8_t> chance;
    if (level && *level <= 0) chance = ClassChanceByte(world, h, s.skill);
    if (!level || (*level <= 0 && !chance)) {
        world.Refuse(__LINE__);  // a byte of the hero's or the class's memory not modelled
        return;
    }
    if (*level > 0) {
        text = world.General(kTextAlreadyKnows);
        frames(0);
    } else if (*chance == 0) {
        text = world.General(kTextCannotLearn);
        frames(2);
    } else if (h.secSkillCount == 8) {
        text = world.General(kTextNoMoreSkills);
        frames(2);
    } else {
        text = Format(world.General(kTextCost), Level0(world), SkillName(world, s.skill), kTuition);
        if (s.topBar) s.topBar->SetIconFrame(1);
        if (s.bottomBar) s.bottomBar->SetIconFrame(1);
    }
    s.button->SetIconFrame((s.skill + 1) * 3);
    s.button->SetHelpText(text.c_str(), nullptr, true);
}

void UniversityWindow::DoModal(bool fade) {
    SetSelectionMode();
    AdvPopup::DoModal(fade);
}

void UniversityWindow::SkillClick(int skill) {
    const game::HeroState& h = world.game->heroes[size_t(hero)];
    if (!SkillInRange(skill)) {
        world.Refuse(__LINE__);
        return;
    }
    // skillClick GOG 0x5f0afa / 0x5f0b62: the same unchecked level and chance bytes as updateSkillButton (QR-F-8).
    const std::optional<int8_t> level = SkillLevelByte(world, h, skill);
    if (!level) {
        world.Refuse(__LINE__);
        return;
    }
    NormalDialogArgs a;
    if (*level > 0) {
        a.text = world.General(kTextAlreadyKnows);
        world.host->NormalDialog(a);
        return;
    }
    const std::optional<uint8_t> chance = ClassChanceByte(world, h, skill);
    if (!chance) {
        world.Refuse(__LINE__);
        return;
    }
    if (*chance == 0) {
        a.text = world.General(kTextCannotLearn);
        world.host->NormalDialog(a);
        return;
    }
    if (h.secSkillCount == 8) {
        a.text = world.General(kTextNoMoreSkills);
        world.host->NormalDialog(a);
        return;
    }
    for (Widget* wd : selectionWidgets) Hide(wd);
    for (Widget* wd : purchaseWidgets) Show(wd);
    const char* name = SkillName(world, skill);
    std::string text = Format(world.General(kTextTuition), Level0(world), name, kTuition);
    selected.skill = skill;
    selected.button->skill = skill;
    selected.button->click = 1;
    selected.text->SetText(name);
    purchaseText->SetText(text.c_str());
    text = Format(world.General(kTextPurchase), name);
    purchaseButton->SetHelpText(text.c_str(), nullptr, true);
    UpdateSkillButton(selected);
    // Inlined here: hero::getPlayer GOG 0x4e56b0 (players[owner]).
    if (h.owner < 0 || h.owner >= game::kPlayerCount) {
        world.Refuse(__LINE__);  // getPlayer() of no owner
        return;
    }
    purchaseButton->Enable(world.game->players[size_t(h.owner)].resources[kGold] >= kTuition);
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

int UniversityWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    if (msg.id == kMsgMouseMove) return ui.wm->ConvertToHover(msg);
    return 0;
}

void UniversityWindow::HandleWidgetHover(Widget* w) {
    const char* help = w->HelpText();
    rollover->SetText(help ? help : "");
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

int UniversityWindow::ExitDialog(Message& msg) {
    msg.id = kMsgWidget;
    ui.wm->dialogReturn = 0;
    msg.codeX = msg.codeY = kEvEndDialog;
    return kForward;
}

void RunUniversity(ScreenWorld& world, int hero, const std::array<int32_t, 4>& skills, bool townUniversity) {
    UniversityWindow window(world, hero, skills, townUniversity);
    window.CenterWindow(-1, -1);
    window.DoModal(false);
}

std::array<int32_t, kUniversitySkillCount> TownUniversitySkills() {
    using content::SecondarySkill;
    return {int32_t(SecondarySkill::FireMagic), int32_t(SecondarySkill::AirMagic), int32_t(SecondarySkill::WaterMagic),
            int32_t(SecondarySkill::EarthMagic)};
}

// doUniversity creates the window on its stack and calls doModal(0) without centring it (the constructor centres).
void RunTownUniversity(ScreenWorld& world, int hero) {
    UniversityWindow window(world, hero, TownUniversitySkills(), true);
    window.DoModal(false);
}

}  // namespace h3::ui::screens
