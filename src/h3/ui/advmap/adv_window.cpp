#include "h3/ui/advmap/adv_window.h"

#include "h3/ui/sprite.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

#include "h3/map/player_record.h"
#include "h3/adv/economy.h"
#include "h3/content/text.h"
#include "h3/adv/object_visit.h"
#include "h3/game/hero_skills.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"
#include "h3/ui/hd_spell_scroll.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/screens/hero_screen.h"

namespace h3::ui::advmap {

namespace {
constexpr int kHeroRolloverFormat = 16;  // genrltxt: "%s, %s" (name, class)
constexpr int kCalendarWeek = 64, kCalendarDay = 65, kAllies = 391, kEnemies = 392, kCurrentPlayerIs = 631;
constexpr int kTownHall = 11, kCityHall = 12, kCapitol = 13, kFort = 7, kCitadel = 8, kCastle = 9, kSilo = 15;
constexpr int kBackgroundId = 0x7d0, kTextId = 0x834, kEnemyTurnId = 0x88e;
constexpr int kColorPrimary = 1, kColorWhite = 4, kColorChat = 13;
constexpr uint32_t kJustifyLeft = 0, kJustifyCenter = 1, kJustifyBottom = 8;
constexpr uint32_t kJustifyMiddle = 5;  // centred across and down

std::string Fmt(const char* f, int v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}

int FrameCount(const res::Def* d) {
    return d && !d->groups.empty() ? static_cast<int>(d->groups[0].frames.size()) : 0;
}

void SetVisible(Widget* w, bool on) { w->SendMessage(on ? kCmdSetStatus : kCmdClearStatus, kStDrawn); }
void ForceUpdate(Widget* w) { w->SendMessage(kCmdSetStatus, kStUpdate); }

// game::getCurrHero / getCurrTown of the current player: nullptr for none (the original dereferences it).
game::HeroState* CurrentHero(const screens::ScreenWorld& sw) {
    const int id = sw.game->players[size_t(sw.currentPlayer)].currentHero;
    if (id < 0 || size_t(id) >= sw.game->heroes.size()) return nullptr;
    return &sw.game->heroes[size_t(id)];
}
game::TownState* CurrentTown(const screens::ScreenWorld& sw) {
    const int id = uint8_t(sw.game->players[size_t(sw.currentPlayer)].currentTown);
    if (id == 0xff || size_t(id) >= sw.game->towns.size()) return nullptr;
    return &sw.game->towns[size_t(id)];
}
}  // namespace

namespace {
// HD's small buttons say what the adventure options window's say (its block of Help.txt): the row, -1: not one of them.
constexpr int kAdventureOptionsHelp = 6;
int SmallButtonHelp(int id) {
    if (!Lists().Long()) return -1;
    switch (id) {
    case kViewWorldId: return 0;
    case kPuzzleId: return 1;
    case kScenarioInfoId: return 2;
    case kDigId: return 3;
    case kReplayId: return 4;
    }
    return -1;
}
}  // namespace

const char* AdvHelpText(const screens::ScreenWorld& w, int helpId, bool rclick) {
    return screens::HelpText(w.db->texts, 4, helpId, rclick);
}

// ---- the bottom views ----

BottomView::BottomView(AdvWindowWorld& w, AdvWindow* parent) : world(w) {
    Initialize(614 + Layout().dx, Lists().Long() ? 464 : 400, 176, 166, parent);  // HD: 64 lower under its long lists
}

// type_bottom_view_window::~type_bottom_view_window GOG 0x450d50; the derived views' destructors are the base's: GOG 0x451120, 0x4517a0, 0x451a30, 0x452170, 0x452b00, 0x4531d0, 0x453670
BottomView::~BottomView() {
    for (auto& item : owned)
        if (item) parent->RemoveWidget(item.get());
}

void BottomView::AddAll() {
    for (auto& item : owned)
        if (item) AddWidget(item.get(), -1);
}

// TBottomViewNewTurn::TBottomViewNewTurn GOG 0x450dd0
BottomViewNewTurn::BottomViewNewTurn(AdvWindowWorld& w, AdvWindow* parent) : BottomView(w, parent) {
    Ui& ui = *w.sw->ui;
    int id = kBackgroundId;
    Push(std::make_unique<BitmapBorder>(ui, 0, 0, 176, 166, id++, "AdStatOt.pcx", 0x800));
    frame = 0;
    static const char* const kWeekIcons[4] = {"NewWeek1.def", "NewWeek2.def", "NewWeek3.def", "NewWeek4.def"};
    const map::GameDate& d = w.sw->game->date;
    const char* iconName;
    std::string line;
    if (d.day == 1 && !(d.week == 1 && d.month == 1)) {
        if (d.week < 1 || d.week > 4) {  // names[week - 1] past the table
            refused = true;
            iconName = "NewDay.def";
        } else {
            iconName = kWeekIcons[d.week - 1];
        }
        // Inlined here: formatString GOG 0x50c600 (the "%s %d" line: the text, a space and the number).
        line = std::string(w.sw->General(kCalendarWeek)) + " " + std::to_string(d.week);
    } else {
        iconName = "NewDay.def";
        line = std::string(w.sw->General(kCalendarDay)) + " " + std::to_string(d.day);
        w.host->LaunchSample("newday.wav", 30000, 3);
    }
    icon = Push(std::make_unique<IconWidget>(ui, 0, 0, 175, 166, id++, iconName, 0, 0, false, 0, 0x10));
    icon->SetIconFrame(0);
    frameDelay = 100;
    text = Push(std::make_unique<TextWidget>(ui, 10, 10, 148, 146, line.c_str(), "medfont.fnt", kColorWhite, id++,
                                             kJustifyCenter, 0, 8));
    AddAll();
    lastStepTime = ui.Time();
}

void BottomViewNewTurn::Animate() {
    Ui& ui = *world.sw->ui;
    if (frame == FrameCount(icon->sprite) - 1) return;
    const uint32_t lastStep = lastStepTime;
    if (static_cast<long>(ui.Time() - lastStep) < frameDelay) return;
    ++frame;
    icon->SetIconFrame(frame);
    icon->Draw();
    text->Draw();
    ForceUpdate(icon);
    lastStepTime = ui.Time();
}

// TBottomViewResourceMessage::TBottomViewResourceMessage GOG 0x451220
BottomViewResourceMessage::BottomViewResourceMessage(AdvWindowWorld& w, AdvWindow* parent, int res, int quantity,
                                                     const std::string& message)
    : BottomView(w, parent) {
    Build(res, quantity, message);
}

BottomViewResourceMessage::BottomViewResourceMessage(AdvWindowWorld& w, AdvWindow* parent, int res, int quantity,
                                                     const std::string& message, HdStatusIconRecord* hdIcons)
    : BottomView(w, parent) {
    if (!hdIcons || (res >= 0 && res <= 6)) {
        Build(res, quantity, message);
        return;
    }
    if (hdIcons[0].captionNull) {  // String::assign(" ", 1) on icon 0's caption before the original
        hdIcons[0].captionNull = false;
        hdIcons[0].caption = " ";
    }
    Build(0, 0, message);
    if (!refused) ApplyHd(res, hdIcons);
}

namespace {
void SetRect(HdStatusWidget& s, int x, int y, int w, int h) {
    s.x = int16_t(x), s.y = int16_t(y), s.width = int16_t(w), s.height = int16_t(h);
}
int Bottom(const HdStatusWidget& s) { return int(s.y) + int(uint16_t(s.height)); }
}  // namespace

// HD_SOD 0x010b20a0 after the original constructor (res 0): the C division of the asm (cdq; sub; sar / idiv) is C++'s.
HdStatusLayoutResult HdStatusLayout(const HdStatusInput& in) {
    HdStatusLayoutResult r;
    if (in.type >= 0 && in.type <= 6) return r;
    r.hd = true;
    r.fillCaption = in.icons[0].captionNull;
    const std::string caption0 = in.icons[0].captionNull ? std::string(" ") : in.icons[0].caption;
    const HdStatusIconRecord& second = in.icons[1];
    HdStatusWidget& t = r.text;
    HdStatusWidget& i = r.icon;
    HdStatusWidget& q = r.quantity;
    t = in.text, i = in.icon, q = in.quantity;
    if (in.type == -1) {
        SetRect(t, in.x + 4, in.y + 4, in.width - 8, in.height - 8);
        t.fontSet = true, t.font = "tiny.fnt";
        t.justifySet = true, t.justify = kJustifyMiddle;
        i.cleared |= 6;
        q.cleared |= 6;
        return r;
    }
    // icon 0: its sprite and frame
    if (in.icons[0].defNull) {
        r.refused = true;
        return r;
    }
    i.spriteSet = true, i.sprite = in.icons[0].def, i.frame = in.icons[0].frame;
    int w0 = 0, h0 = 0;
    if (!in.spriteSize || !in.spriteSize(i.sprite, w0, h0)) {
        r.refused = true;
        return r;
    }
    HdStatusWidget& j = r.secondIcon;
    HdStatusWidget& k = r.secondText;
    if (second.type == -1) {
        SetRect(i, (0xb0 - w0) / 2 + in.x, in.y - 0xc + (0xa6 - h0) / 2, w0, h0);
    } else {
        r.second = true;
        if (second.defNull) {
            r.refused = true;
            return r;
        }
        r.secondSprite = second.def, r.secondFrame = second.frame;
        int w1 = 0, h1 = 0;
        if (!in.spriteSize || !in.spriteSize(second.def, w1, h1)) {  // HD reads the null sprite's size
            r.refused = true;
            return r;
        }
        // the constructor's (0, 0, 0, 0), then the sprite's size, then TSubWindow::addWidget's move
        SetRect(j, in.x, in.y, w1, h1);
        const int gap = (0xb0 - w0 - w1) / 3;
        SetRect(i, in.x + gap, (0xa6 - h0) / 2 + in.y, w0, h0);
        SetRect(j, in.x + gap * 2 + int(uint16_t(i.width)), (0xa6 - h1) / 2 + in.y, w1, h1);
    }
    if (in.type == kHdStatusTypeCaptionAsText) {
        t.textSet = true, t.text = caption0;
        q.cleared |= 6;
    } else {
        q.textSet = true, q.text = caption0;
    }
    if (second.type == -1) {
        SetRect(q, in.x, Bottom(i), 0xb0, in.y + 0xa6 - t.y);
    } else {
        const int bottom = Bottom(i) > Bottom(j) ? Bottom(i) : Bottom(j);
        SetRect(q, in.x, bottom, 0x58, in.y + 0xa6 - t.y);
        r.secondCaptionNull = second.captionNull;
        r.secondCaption = second.captionNull ? std::string() : second.caption;
        r.secondFont = in.quantityFont;
        SetRect(k, in.x + 0x58, q.y, 0x58, q.height);
    }
    i.y = int16_t(i.y + 8);
    q.y = int16_t(q.y + 8);
    if (r.second) {
        j.y = int16_t(j.y + 8);
        k.y = int16_t(k.y + 8);
    }
    if (in.type == kHdStatusTypeCaptionAcross) {
        SetRect(q, in.x + 4, in.y + 4, in.width - 8, in.height - 8);
        q.justifySet = true, q.justify = kJustifyMiddle;
        i.cleared |= 6;
    }
    return r;
}

void BottomViewResourceMessage::ApplyHd(int type, HdStatusIconRecord* hdIcons) {
    Ui& ui = *world.sw->ui;
    auto find = [&](int id) -> Widget* {
        for (auto& wd : owned)
            if (wd && wd->id == id) return wd.get();
        return nullptr;
    };
    auto* text = static_cast<TextWidget*>(find(kTextId));
    auto* icon = static_cast<IconWidget*>(find(0x837));
    auto* quantity = static_cast<TextWidget*>(find(0x836));
    if (!text || !icon || !quantity) {
        refused = true;
        return;
    }
    auto state = [](const Widget& wd) {
        HdStatusWidget s;
        s.x = wd.x, s.y = wd.y, s.width = wd.width, s.height = wd.height;
        return s;
    };
    HdStatusInput in;
    in.x = x, in.y = y, in.width = width, in.height = height;
    in.type = type;
    in.icons[0] = hdIcons[0], in.icons[1] = hdIcons[1];
    in.text = state(*text), in.icon = state(*icon), in.quantity = state(*quantity);
    in.spriteSize = [&ui](const std::string& name, int& w, int& h) {
        if (name == kHdSpellScrollArt) {
            const res::Def* art = HdSpellScrollArt(ui);
            if (art) w = int(art->width), h = int(art->height);
            return art != nullptr;
        }
        res::Def* d = ui.GetSprite(name.c_str());
        if (!d) return false;
        w = int(d->width), h = int(d->height);
        ui.Dispose(d);
        return true;
    };
    const HdStatusLayoutResult r = HdStatusLayout(in);
    if (r.refused) {
        refused = true;
        return;
    }
    auto apply = [&ui](Widget& wd, const HdStatusWidget& s) {
        if (auto* t = dynamic_cast<TextWidget*>(&wd)) {
            if (s.fontSet) {
                if (t->font) ui.Dispose(t->font);
                t->font = ui.GetFont(s.font.c_str());
            }
            if (s.justifySet) t->justify = s.justify;
            if (s.textSet) t->SetText(s.text.c_str());
        }
        if (auto* ic = dynamic_cast<IconWidget*>(&wd)) {
            if (s.spriteSet) {
                if (ic->sprite) ui.Dispose(ic->sprite);
                ic->sprite = ui.GetSprite(s.sprite.c_str());
                ic->frame = s.frame;
            }
        }
        wd.x = s.x, wd.y = s.y, wd.width = s.width, wd.height = s.height;
        if (s.cleared) wd.SendMessage(kCmdClearStatus, s.cleared);
    };
    // The order of HD's writes does not change the end state (each widget's fields are its own); the clears are
    // plain flag clears (no dim, no update).
    apply(*text, r.text);
    apply(*icon, r.icon);
    apply(*quantity, r.quantity);
    if (r.second) {
        IconWidget* j = Push(std::make_unique<IconWidget>(ui, 0, 0, 0, 0, kHdStatusSecondIconId, r.secondSprite.c_str(),
                                                          r.secondFrame, 0, false, 0, 0x10));
        AddWidget(j, -1);
        apply(*j, r.secondIcon);
        TextWidget* k = Push(std::make_unique<TextWidget>(ui, 0, 0, 1, 1,
                                                          r.secondCaptionNull ? nullptr : r.secondCaption.c_str(),
                                                          r.secondFont.c_str(), kColorPrimary, kHdStatusSecondTextId,
                                                          kJustifyCenter, 0, 0));
        AddWidget(k, -1);
        apply(*k, r.secondText);
    }
}

void BottomViewResourceMessage::Build(int res, int quantity, const std::string& message) {
    AdvWindowWorld& w = world;
    Ui& ui = *w.sw->ui;
    Push(std::make_unique<BitmapBorder>(ui, 0, 0, 176, 166, kBackgroundId, "AdStatOt.pcx", 0x800));
    Push(std::make_unique<TextWidget>(ui, 10, 10, 156, 146, message.c_str(), "smalfont.fnt", kColorWhite, kTextId,
                                      kJustifyCenter, 0, 8));
    if (res >= 0) {
        res::Def* sprite = ui.GetSprite("resour82.def");
        const int sw = sprite ? int(sprite->width) : 0, sh = sprite ? int(sprite->height) : 0;
        if (!sprite) refused = true;
        Push(std::make_unique<IconWidget>(ui, (width - sw) / 2, 50, sw, sh, 0x837, "resour82.def", res, 0, false, 0,
                                          0x10));
        const std::string q = std::to_string(quantity);
        res::Font* font = ui.GetFont("smalfont.fnt");
        const int textWidth = font ? font->LineWidth(q.c_str()) : 0;
        const int fontHeight = font ? font->Height() : 0;
        Push(std::make_unique<TextWidget>(ui, (width - textWidth) / 2, sh + 55, textWidth, fontHeight, q.c_str(),
                                          "smalfont.fnt", kColorPrimary, 0x836, kJustifyCenter, 0, 8));
        if (font) ui.Dispose(font);
        if (sprite) ui.Dispose(sprite);
    }
    AddAll();
}

// TBottomViewMessage::TBottomViewMessage GOG 0x451820
BottomViewMessage::BottomViewMessage(AdvWindowWorld& w, AdvWindow* parent, const std::string& message)
    : BottomView(w, parent) {
    Ui& ui = *w.sw->ui;
    Push(std::make_unique<BitmapBorder>(ui, 0, 0, 176, 166, kBackgroundId, "AdStatOt.pcx", 0x800));
    Push(std::make_unique<TextWidget>(ui, 10, 10, 148, 146, message.c_str(), "smalfont.fnt", kColorWhite, kTextId,
                                      kJustifyCenter, 0, 8));
    AddAll();
}

// TBottomViewHero::TBottomViewHero GOG 0x451ab0
BottomViewHero::BottomViewHero(AdvWindowWorld& w, AdvWindow* parent) : BottomView(w, parent) {
    static const int kStatCoords[4][2] = {{65, 51}, {92, 51}, {120, 51}, {148, 51}};
    static const int kArmyCoords[7][2] = {{36, 73}, {72, 73}, {108, 73}, {18, 121}, {54, 121}, {90, 121}, {126, 121}};
    Ui& ui = *w.sw->ui;
    Push(std::make_unique<BitmapBorder>(ui, 0, 0, 176, 166, kBackgroundId, "AdStatHr.pcx", 0x800));
    game::HeroState* who = CurrentHero(*w.sw);
    if (!who || who->picture >= w.sw->db->heroPortraits.size()) {
        refused = true;
        AddAll();
        return;
    }
    Push(std::make_unique<BitmapBorder>(ui, 3, 2, 58, 64, 0x7d1, game::HeroPortraitName(*w.sw->db, who->picture, true),
                                        0x800));
    const std::string name = game::HeroNameText(*who);
    Push(std::make_unique<TextWidget>(ui, 66, 2, 107, 17, name.c_str(), "smalfont.fnt", kColorWhite, 0x7d2,
                                      kJustifyLeft, 0, 8));
    for (int i = 0; i < game::kPrimarySkillCount; i++) {
        const std::string& t = w.sw->G(std::to_string(screens::PrimarySkill(*who, i)));
        Push(std::make_unique<TextWidget>(ui, kStatCoords[i][0], kStatCoords[i][1], 23, 16, t.c_str(), "smalfont.fnt",
                                          kColorWhite, 0x7d3 + i, kJustifyCenter, 0, 8));
    }
    const std::string& mana = w.sw->G(std::to_string(who->spellPoints));
    Push(std::make_unique<TextWidget>(ui, 145, 93, 27, 14, mana.c_str(), "tiny.fnt", kColorWhite, 0x7da, kJustifyCenter,
                                      0, 8));
    Push(std::make_unique<IconWidget>(ui, 5, 74, 22, 12, 0x7d8, "imrl22.def", w.sw->HeroMorale(*who) + 3, 0, false, 0,
                                      0x10));
    Push(std::make_unique<IconWidget>(ui, 5, 91, 22, 12, 0x7d9, "ilck22.def", w.sw->HeroLuck(*who) + 3, 0, false, 0,
                                      0x10));
    int numStacks = 0;
    for (int n = 0; n < game::kArmySlotCount; n++)
        if (who->armyTypes[n] != -1) numStacks++;
    if (numStacks > 0) {
        int id = 0x7db;
        for (int j = 0; j < game::kArmySlotCount; j++) {
            const int type = who->armyTypes[j];
            if (type == -1) continue;
            Push(std::make_unique<IconWidget>(ui, kArmyCoords[j][0], kArmyCoords[j][1], 32, 32, id++, "cprsmall.def",
                                              type + 2, 0, false, 0, 0x10));
            const int count = who->armyCounts[j];
            // Inlined here: formatString GOG 0x50c600 (Fmt: "%d" or "%dk").
            const std::string t = count < 10000 ? Fmt("%d", count) : Fmt("%dk", count / 1000);
            Push(std::make_unique<TextWidget>(ui, kArmyCoords[j][0], kArmyCoords[j][1] + 34, 32, 13, t.c_str(),
                                              "tiny.fnt", kColorWhite, id++, kJustifyCenter, 0, 8));
        }
    }
    AddAll();
}

// TBottomViewTown::TBottomViewTown GOG 0x4521f0
BottomViewTown::BottomViewTown(AdvWindowWorld& w, AdvWindow* parent) : BottomView(w, parent) {
    static const int kArmyCoords[7][2] = {{36, 73}, {72, 73}, {108, 73}, {18, 121}, {54, 121}, {90, 121}, {126, 121}};
    Ui& ui = *w.sw->ui;
    Push(std::make_unique<BitmapBorder>(ui, 0, 0, 176, 166, kBackgroundId, "AdStatCs.pcx", 0x800));
    game::TownState* which = CurrentTown(*w.sw);
    if (!which) {
        refused = true;
        AddAll();
        return;
    }
    const int portrait = game::TownPortraitFrame(*which, false);  // town::getPortraitFrame GOG 0x5bd700
    Push(std::make_unique<IconWidget>(ui, 3, 2, 58, 64, 0x7d1, "itpt.def", portrait, 0, false, 0, 0x10));
    Push(std::make_unique<TextWidget>(ui, 66, 1, 107, 16, which->name.c_str(), "smalfont.fnt", kColorWhite, 0x7d2,
                                      kJustifyLeft, 0, 8));
    int hallLevel = 0;
    if (game::IsBuildingBuilt(*which, kTownHall, false))
        hallLevel = 1;
    else if (game::IsBuildingBuilt(*which, kCityHall, false))
        hallLevel = 2;
    else if (game::IsBuildingBuilt(*which, kCapitol, false))
        hallLevel = 3;
    Push(std::make_unique<IconWidget>(ui, 67, 31, 34, 34, 0x7d3, "itmtls.def", hallLevel, 0, false, 0, 0x10));
    int fortLevel;
    if (game::IsBuildingBuilt(*which, kFort, false))
        fortLevel = 0;
    else if (game::IsBuildingBuilt(*which, kCitadel, false))
        fortLevel = 1;
    else if (game::IsBuildingBuilt(*which, kCastle, false))
        fortLevel = 2;
    else
        fortLevel = 3;
    Push(std::make_unique<IconWidget>(ui, 105, 31, 34, 34, 0x7d4, "itmcls.def", fortLevel, 0, false, 0, 0x10));
    if (which->garrisonHero != -1)
        Push(std::make_unique<BitmapBorder>(ui, 149, 76, 22, 30, 0x7d8, "townqkgh.pcx", 0x800));
    if (game::IsBuildingBuilt(*which, kSilo, true)) {
        // town::getSiloIncome GOG 0x5c1280 of the signed type byte (9..127: the .data past the rows, TH-Q1)
        const std::optional<std::array<int32_t, 7>> siloRow = adv::SiloIncomeRow(int8_t(which->type));
        const std::array<int32_t, 7>* silo = siloRow ? &*siloRow : nullptr;
        if (!silo) {
            refused = true;  // g_siloIncome before the table (a negative type)
        } else {
            const std::array<int32_t, 7>& income = *silo;
            int resource[3] = {};
            int found = 0;
            for (resource[0] = 0; resource[0] <= game::kResourceCount - 1; resource[0]++) {
                if (income[size_t(resource[0])] != 0) {
                    ++found;
                    if (found > 2) {  // resource[3] past the array
                        refused = true;
                        break;
                    }
                    resource[found] = resource[0];
                }
            }
            if (found == 2) {
                Push(std::make_unique<IconWidget>(ui, 6, 75, 20, 18, 0x7d7, "smalres.def", resource[1], 0, false, 0, 0x10));
                Push(std::make_unique<IconWidget>(ui, 6, 87, 20, 18, 0x7d7, "smalres.def", resource[2], 0, false, 0, 0x10));
            } else if (found == 1) {
                Push(std::make_unique<IconWidget>(ui, 6, 81, 20, 18, 0x7d7, "smalres.def", resource[1], 0, false, 0, 0x10));
            }
        }
    }
    const std::optional<int32_t> income = adv::GoldIncome(*which, true);
    if (!income) refused = true;  // g_siloIncome before the table (a negative type)
    const std::string& gold = w.sw->G(std::to_string(int(int16_t(income.value_or(0)))));
    Push(std::make_unique<TextWidget>(ui, 144, 54, 28, 12, gold.c_str(), "tiny.fnt", kColorWhite, 0x7d6, kJustifyCenter,
                                      0, 8));
    // Inlined here: town::getArmy GOG 0x5c1460 (the garrison hero's army when there is one).
    const int32_t* armyTypes = which->garrisonTypes;
    const int32_t* armyCounts = which->garrisonCounts;
    if (which->garrisonHero >= 0) {
        if (size_t(which->garrisonHero) >= w.sw->game->heroes.size()) {
            refused = true;
            AddAll();
            return;
        }
        armyTypes = w.sw->game->heroes[size_t(which->garrisonHero)].armyTypes;
        armyCounts = w.sw->game->heroes[size_t(which->garrisonHero)].armyCounts;
    }
    // Inlined here: armyGroup::getNumArmies GOG 0x44acc0 (the slots whose type is not -1).
    int armies = 0;
    for (int k = 0; k < game::kArmySlotCount; ++k)
        if (armyTypes[k] != -1) ++armies;
    if (armies > 0) {
        int id = 0x7d9;
        int displaySlot = 0;
        for (int i = 0; i < game::kArmySlotCount; i++) {
            const int creature = armyTypes[i];
            // HD's patches 0x452708 / 0x452723: each stack in its own place (its panel moves them, h3/adv/hd_adv_input.h).
            if (mod::Current().hd.extAdvMgr) displaySlot = i;
            if (creature == -1) continue;
            Push(std::make_unique<IconWidget>(ui, kArmyCoords[displaySlot][0], kArmyCoords[displaySlot][1], 32, 32, id++,
                                              "cprsmall.def", creature + 2, 0, false, 0, 0x10));
            const int count = armyCounts[i];
            // Inlined here: formatString GOG 0x50c600 ("%d" or "%dk").
            const std::string t = count < 10000 ? std::to_string(count) : std::to_string(count / 1000) + "k";
            Push(std::make_unique<TextWidget>(ui, kArmyCoords[displaySlot][0], kArmyCoords[displaySlot][1] + 34, 32, 13,
                                              t.c_str(), "tiny.fnt", kColorWhite, id++, kJustifyCenter, 0, 8));
            ++displaySlot;
        }
    }
    AddAll();
}

// TBottomViewKingdom::TBottomViewKingdom GOG 0x452b80
BottomViewKingdom::BottomViewKingdom(AdvWindowWorld& w, AdvWindow* parent) : BottomView(w, parent) {
    Ui& ui = *w.sw->ui;
    const screens::ScreenWorld& sw = *w.sw;
    int id = kBackgroundId;
    Push(std::make_unique<BitmapBorder>(ui, 0, 0, 176, 166, id++, "AdStatin.pcx", 0x800));
    int townCount[4] = {};
    const int player = mod::ShownPlayer(sw.currentPlayer, sw.watchPlayer);  // HD+ (0x45298a, 0x4529a2)
    const map::PlayerTowns& pt = sw.game->playerTowns[size_t(player)];
    for (int i = 0; i < pt.count; i++) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, player, i);  // unchecked: past 48
        if (!slot) {
            refused = true;
            break;
        }
        const int t = *slot;
        if (t < 0 || size_t(t) >= sw.game->towns.size()) {
            refused = true;
            continue;
        }
        const game::TownState& which = sw.game->towns[size_t(t)];
        if (game::IsBuildingBuilt(which, kCapitol, true))
            townCount[3]++;
        else if (game::IsBuildingBuilt(which, kCityHall, true))
            townCount[2]++;
        else if (game::IsBuildingBuilt(which, kTownHall, true))
            townCount[1]++;
        else
            townCount[0]++;
    }
    for (int i = 0; i < 4; i++) {
        Push(std::make_unique<IconWidget>(ui, 42 * i + 6, 11, 38, 38, id++, "itmtl.def", i, 0, false, 0, 0x10));
        if (townCount[i] > 0)
            Push(std::make_unique<TextWidget>(ui, 42 * i + 7, 56, 37, 17, std::to_string(townCount[i]).c_str(),
                                              "smalfont.fnt", kColorWhite, -1, kJustifyCenter, 0, 8));
    }
    // Inlined here: formatString GOG 0x50c600 (the counts' "%d", the "%s:" captions).
    std::string text = std::string(sw.General(kAllies)) + ":";
    Push(std::make_unique<TextWidget>(ui, 10, 103, 57, 20, text.c_str(), "smalfont.fnt", kColorWhite, -1, kJustifyLeft,
                                      0, 8));
    text = std::string(sw.General(kEnemies)) + ":";
    Push(std::make_unique<TextWidget>(ui, 10, 134, 57, 20, text.c_str(), "smalfont.fnt", kColorWhite, -1, kJustifyLeft,
                                      0, 8));
    int allyX = 67, enemyX = 67;
    for (int i = 0; i < game::kPlayerCount; i++) {
        if (w.isDead[size_t(i)]) continue;
        // game::onSameTeam(i, g_curWatchPlayer): false for a negative player.
        if (sw.watchPlayer > game::kPlayerCount - 1) refused = true;
        const bool same = sw.watchPlayer >= 0 && w.teams[size_t(i)] == w.teams[size_t(sw.watchPlayer & 7)];
        if (same) {
            Push(std::make_unique<IconWidget>(ui, allyX, 102, 15, 20, id++, "itgflags.def", i, 0, false, 0, 0x10));
            allyX += 15;
        } else {
            Push(std::make_unique<IconWidget>(ui, enemyX, 133, 15, 20, id++, "itgflags.def", i, 0, false, 0, 0x10));
            enemyX += 15;
        }
    }
    AddAll();
}

int BottomViewEnemyTurn::SumMobility(int player) {
    const screens::ScreenWorld& sw = *world.sw;
    const map::PlayerState& p = sw.game->players[size_t(player)];
    int total = 1000;
    const game::HeroWorld hw = sw.HeroWorld();
    for (int i = 0; i < p.heroCount; i++) {
        const std::optional<int32_t> slot = map::PlayerHeroAt(p.heroes, player, i);  // unchecked: past 8
        if (!slot) {
            refused = true;
            break;
        }
        const int id = *slot;
        if (id < 0 || size_t(id) >= sw.game->heroes.size()) {
            refused = true;
            continue;
        }
        const std::optional<int32_t> m = game::CalcMaxMovement(sw.game->heroes[size_t(id)], *sw.heroTables, hw);
        if (!m) refused = true;
        total += m.value_or(0);
    }
    return total;
}

// The crest, the last position and the mobility follow g_netLocalGamePos (sw.NetLocalPlayer(): the acting player), not
// getLocalPlayerGamePos (a hot-seat game on a computer's turn shows the last human's colours, the computer's crest).
// TBottomViewEnemyTurn::TBottomViewEnemyTurn GOG 0x453250
BottomViewEnemyTurn::BottomViewEnemyTurn(AdvWindowWorld& w, AdvWindow* parent) : BottomView(w, parent) {
    Ui& ui = *w.sw->ui;
    const screens::ScreenWorld& sw = *w.sw;
    int id = kEnemyTurnId;
    Push(std::make_unique<BitmapBorder>(ui, 0, 0, 176, 166, id++, "AdStatNx.pcx", 0x800));
    crest = Push(std::make_unique<IconWidget>(ui, 20, 51, 58, 64, id++, "crest58.def", sw.NetLocalPlayer(), 0, false, 0, 0x10));
    sand = Push(std::make_unique<IconWidget>(ui, 98, 51, 58, 64, id++, "HourSand.def", 0, 0, false, 0, 0x10));
    sand->SetIconFrame(0);
    frame = 0;
    frameDelay = 50;
    hourGlass = Push(std::make_unique<IconWidget>(ui, 98, 51, 58, 64, id++, "HourGlas.def", 0, 0, false, 0, 0x10));
    step = 0;
    lastPlayerPos = sw.NetLocalPlayer();
    // Inlined here: playerData::isHuman GOG 0x4bada0 (PlayerState::human).
    for (int i = 0; i < game::kPlayerCount; i++) {
        if (w.isDead[size_t(i)] || sw.game->players[size_t(i)].human)
            mobility[size_t(i)] = 0;
        else
            mobility[size_t(i)] = SumMobility(i);
    }
    const map::PlayerState& cur = sw.game->players[size_t(sw.currentPlayer)];
    if (cur.human) {
        Push(std::make_unique<TextWidget>(ui, 0, 20, 176, 31, sw.General(kCurrentPlayerIs), "medfont.fnt", kColorPrimary,
                                          -1, kJustifyCenter, 0, 8));
        const std::string name(cur.name.data(), strnlen(cur.name.data(), cur.name.size()));
        Push(std::make_unique<TextWidget>(ui, 0, 123, 176, 31, name.c_str(), "medfont.fnt", kColorPrimary, -1,
                                          kJustifyCenter, 0, 8));
    }
    AddAll();
    // Inlined here: GameTime::get GOG 0x4f82e0 (Ui::Time).
    lastStepTime = ui.Time();
}

void BottomViewEnemyTurn::Animate() {
    Ui& ui = *world.sw->ui;
    const screens::ScreenWorld& sw = *world.sw;
    const uint32_t lastStep = lastStepTime;
    if (static_cast<long>(ui.Time() - lastStep) < frameDelay) return;
    const int numFrames = FrameCount(hourGlass->sprite);
    lastStepTime = ui.Time();
    // Inlined here: playerData::isHuman GOG 0x4bada0 (cur.human, g_currentPlayer's).
    const map::PlayerState& cur = sw.game->players[size_t(sw.currentPlayer)];
    if (lastPlayerPos != sw.NetLocalPlayer()) {
        lastPlayerPos = sw.NetLocalPlayer();
        crest->SetIconFrame(sw.NetLocalPlayer());
        crest->Draw();
        ForceUpdate(crest);
        if (cur.human) {
            SetVisible(hourGlass, false);
            SetVisible(sand, false);
            return;
        }
        SetVisible(hourGlass, true);
        SetVisible(sand, true);
        mobility[size_t(sw.NetLocalPlayer())] = SumMobility(sw.NetLocalPlayer());
        step = 0;
    }
    if (cur.human) return;
    int movePointsLeft = 0;
    for (int i = 0; i < cur.heroCount; i++) {
        const std::optional<int32_t> slot = map::PlayerHeroAt(cur.heroes, sw.currentPlayer, i);  // unchecked: past 8
        if (!slot) {
            refused = true;
            break;
        }
        const int hid = *slot;
        if (hid < 0 || size_t(hid) >= sw.game->heroes.size()) {
            refused = true;
            continue;
        }
        movePointsLeft += sw.game->heroes[size_t(hid)].movement;
    }
    const int total = mobility[size_t(sw.NetLocalPlayer())];
    if (movePointsLeft > total) movePointsLeft = total;
    int target;
    if (total == 0)
        target = numFrames - 1;
    else
        target = (total - movePointsLeft) * (numFrames - 1) / total;
    if (step < target) step++;
    frame++;
    if (frame >= FrameCount(sand->sprite)) frame = 0;
    hourGlass->SetIconFrame(step);
    sand->SetIconFrame(frame);
    sand->Draw();
    hourGlass->Draw();
    ForceUpdate(hourGlass);
    crest->SetIconFrame(sw.NetLocalPlayer());
    crest->Draw();
    ForceUpdate(crest);
}

// ---- the chat edit ----

// CAdventurMapChatEdit::sendChat GOG 0x4022e0 is the sendChat lambda set here.
AdvChatEdit::AdvChatEdit(AdvWindowWorld& w, Ui& ui)
    : ChatEdit(ui, 8, 556, 592, 18, 127, "", "smalfont.fnt", kColorWhite, kJustifyLeft, "AdRollvr.pcx", 0, kChatEditId,
               0x100, 0, 7, 5),
      world(w) {
    // Inlined here: CChatEdit::CChatEdit GOG 0x5541a0 (the base initializer above; GOG inlines this class's
    // constructor into TAdventureMapWindow's)
    sendChat = [](ChatEdit& edit, const char* chat, int toWho) {
        AdvWindowWorld& wd = static_cast<AdvChatEdit&>(edit).world;
        std::string line = chat;
        // Inlined here: game::isMultiplayer GOG 0x4cec90 (wd.multiplayer: g_remoteOn or the hot seat).
        if (!wd.multiplayer) wd.host->CheckCheatCode(line);
        if (line == "gosolo") {
            if (!wd.remoteOn && wd.mapVisibilityBit) *wd.mapVisibilityBit = 0xff;
            wd.goSolo = 1;
            // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (the world's localPlayer).
            wd.soloPos = wd.sw->localPlayer;
            wd.goSoloConfig = true;
        }
        wd.host->SendChat(line.c_str(), toWho);
        edit.SendChatCleanup();
    };
}

// ---- the window ----

namespace {
// AdRollvr.pcx as wide as the line: its two edges stay, what is between them is repeated.
void DrawLineBack(const res::Pcx8& p, int width, int height, Bitmap16& screen, int x, int y) {
    DrawPcx8Stretched(p, {1, int(p.width) - 1}, {0, int(p.height)}, width, std::min(height, int(p.height)), screen, x, y,
                      false);
}
// The status line.
class RolloverBar : public BitmapBackedTextWidget {
public:
    using BitmapBackedTextWidget::BitmapBackedTextWidget;
    void Draw() const override {
        const res::Pcx8& p = image->pcx;
        if (width <= p.width) return BitmapBackedTextWidget::Draw();
        DrawLineBack(p, width, height, ui.Screen(), ScreenX(), ScreenY());
        TextWidget::Draw();
    }
};
}  // namespace

// The chat line's background on a larger screen: TextEntry::Draw takes a rectangle of the box's width from the picture,
// which is only as wide as the original's line.
void AdvChatEdit::Draw() const {
    if (!(status & kStDrawn)) return;
    if (!textBack || boxWidth <= textBack->pcx.width) return ChatEdit::Draw();
    DrawLineBack(textBack->pcx, width, boxHeight, ui.Screen(), ScreenX(), ScreenY());
    AdvChatEdit& self = const_cast<AdvChatEdit&>(*this);  // the text over it without the original's background
    res::Pcx8Resource* back = std::exchange(self.textBack, nullptr);
    ChatEdit::Draw();
    self.textBack = back;
}

// HD.UI.HiRezCore's places (HD_SOD 0x01019190, after the original's constructor): the map and the chat text grow with
// the screen, the chat line and the status line widen and go down with its bottom edge, everything right of the map
// moves with its right edge.
void AdvWindow::PlaceForLayout() {
    const ScreenLayout& l = Layout();
    if (l.Original()) return;
    for (Widget* w : {mapWidget, static_cast<Widget*>(chatTextWidget)}) {
        w->width = int16_t(w->width + l.dx);
        w->height = int16_t(w->height + l.dy);
    }
    for (Widget* w : {static_cast<Widget*>(rolloverTextWidget), static_cast<Widget*>(chatEdit)}) {
        w->width = int16_t(w->width + l.dx);
        w->y = int16_t(w->y + l.dy);
    }
    chatEdit->boxWidth = int16_t(chatEdit->boxWidth + l.dx);  // the edit's text box moves with it
    chatEdit->boxY = int16_t(chatEdit->boxY + l.dy);
    constexpr int kMapRight = 599, kPanelsBottom = 0x23f;
    for (Widget* w : widgets)
        if (w->x > kMapRight && w->y < kPanelsBottom) w->x = int16_t(w->x + l.dx);
}

namespace {
constexpr int kRowHeight = 32;  // a line of the lists
}  // namespace

void AdvWindow::AddTownArrows() {
    const int down = Lists().Long() ? 372 + 2 * kRowHeight : 372;
    Own(std::make_unique<Button>(ui, 747, 196, 48, 16, kTownUpId, "iam014.def", 0, 1, false, 0, 2));
    Own(std::make_unique<Button>(ui, 747, down, 48, 16, kTownDownId, "iam015.def", 0, 1, false, 0, 2));
}

void AdvWindow::AddLists() {
    Ui& u = ui;
    const AdvLists& l = Lists();
    // HD's long lists begin where the original has the arrow up; the heroes' ones have no arrows.
    const int heroesY = l.Long() ? 196 : 212;
    auto iconRow = [&](int count, int x, int y, int w, int id, const char* def) {
        for (int i = 0; i < count; ++i)
            Own(std::make_unique<IconWidget>(u, x, y + kRowHeight * i, w, 32, id + i, def, 0, 0, false, 0, 0x10));
    };
    if (!l.Long()) {
        Own(std::make_unique<Button>(u, 609, 196, 64, 16, kHeroUpId, "iam012.def", 0, 1, false, 0, 2));
        Own(std::make_unique<Button>(u, 609, 372, 64, 16, kHeroDownId, "iam013.def", 0, 1, false, 0, 2));
    }
    for (int i = 0; i < l.heroes; ++i)
        heroPortraits.push_back(Own(std::make_unique<BitmapBorder>(u, 617, heroesY + kRowHeight * i, 48, 32,
                                                                   l.portrait0 + i, nullptr, 0x800)));
    for (int i = 0; i < l.heroes; ++i)
        heroLocators.push_back(Own(std::make_unique<BitmapBorder>(u, 617, heroesY + kRowHeight * i, 48, 32,
                                                                  l.locator0 + i, nullptr, 0x800)));
    iconRow(l.heroes, 610, heroesY + 1, 8, l.movement0, "imobil.def");
    iconRow(l.heroes, 666, heroesY + 1, 8, l.mana0, "imana.def");
    if (!l.Long()) AddTownArrows();
    iconRow(l.towns, 747, 212, 48, l.town0, "itpa.def");
}

// HD.UI.Ext.AdvMgr bit 2 (HD_SOD 0x01019320, after the original's constructor; in the original's coordinates, the
// screen's growth is added by PlaceForLayout): the lists made anew at the end of the window, the buttons between them
// two lines lower, HD's five small ones in the freed place. The adventure options button gives its place to the
// scenario's one and keeps its key.
void AdvWindow::PlaceLongLists() {
    Ui& u = ui;
    constexpr int kButtonsLeft = 678, kButtonsRight = 742, kButtonsTop = 0xe3, kButtonsBottom = 0x185;
    for (Widget* w : widgets)
        if (w->x >= kButtonsLeft && w->x <= kButtonsRight && w->y > kButtonsTop && w->y < kButtonsBottom)
            w->y = int16_t(w->y + 2 * kRowHeight);
    const auto options = std::find_if(widgets.begin(), widgets.end(), [](Widget* w) { return w->id == kAdventureOptionsId; });
    Widget* button = *options;
    widgets.erase(options);
    widgets.insert(widgets.begin(), button);
    button->width = button->height = 0;
    AddLists();
    struct SmallButton {
        int x, y, id;
        const char* image;
    };
    static const SmallButton kSmall[] = {{679, 228, kViewWorldId, "iam_view.def"}, {711, 228, kReplayId, "iam_turn.def"},
                                         {679, 260, kPuzzleId, "iam_puz.def"},     {711, 260, kDigId, "iam_dig.def"},
                                         {679, 356, kScenarioInfoId, "iam008.def"}};
    for (const SmallButton& b : kSmall) Own(std::make_unique<Button>(u, b.x, b.y, 32, 32, b.id, b.image, 0, 1, false, 0, 2));
}

// TAdventureMapWindow::TAdventureMapWindow GOG 0x401510
AdvWindow::AdvWindow(AdvWindowWorld& w) : Window(*w.sw->ui, 0, 0, Layout().w, Layout().h, 1), world(w) {
    fullScreen = true;
    Ui& u = ui;
    mapWidget = Own(std::make_unique<Border>(u, 8, 8, 592, 544, kMapId, 1));
    radarWidget = Own(std::make_unique<Border>(u, 630, 26, 144, 144, kRadarId, 1));
    Own(std::make_unique<Border>(u, 605, 389, 188, 182, kSelectionWindowId, 1));
    struct ButtonSpec {
        int x, y, w, h, id;
        const char* image;
        int hotkey;
    };
    static const ButtonSpec kButtons[] = {
        {679, 196, 32, 32, kKingdomOverviewId, "iam002.def", 0x25}, {711, 196, 32, 32, kElevationToggleId, "iam010.def", 0x16},
        {679, 228, 32, 32, kQuestLogId, "iam004.def", 0x10},        {711, 228, 32, 32, kSleepId, "iam005.def", 0x2c},
        {679, 260, 32, 32, kMoveId, "iam006.def", 0x32},            {711, 260, 32, 32, kCastSpellId, "iam007.def", 0x2e},
        {679, 292, 32, 32, kAdventureOptionsId, "iam008.def", 0x1e}, {711, 292, 32, 32, kSystemOptionsId, "iam009.def", 0x18},
        {679, 324, 64, 32, kNextHeroId, "iam000.def", 0x23},        {679, 356, 64, 32, kEndTurnId, "iam001.def", 0x12},
    };
    for (const ButtonSpec& b : kButtons) {
        Button* button = Own(std::make_unique<Button>(u, b.x, b.y, b.w, b.h, b.id, b.image, 0, 1, false, 0, 2));
        button->SetHotkey(b.hotkey);
    }
    if (Lists().Long())
        AddTownArrows();
    else
        AddLists();
    rolloverTextWidget = Own(std::make_unique<RolloverBar>(u, 8, 556, 592, 18, nullptr, "smalfont.fnt",
                                                                      "AdRollvr.pcx", kColorPrimary, kRolloverTextId,
                                                                      kJustifyCenter, 8));
    // HD_SOD 0x0101ebe0 writes the name "cham.fnt" here (ENG 0x401f65), but what it has cached under it is medfont.fnt; its own file of that name is never read.
    chatTextWidget = Own(std::make_unique<TextWidget>(u, 54, 100, 520, 440, nullptr, "medfont.fnt", kColorChat, kChatTextId,
                                                      kJustifyBottom, 0, 8));
    chatEdit = Own(std::make_unique<AdvChatEdit>(w, u));
    if (Lists().Long()) PlaceLongLists();
    PlaceForLayout();
    for (Widget* wd : widgets) AddWidget(wd, -1);
    resourceDisplay = std::make_unique<screens::ResourceDisplay>(*w.sw, this, false);
}

// TAdventureMapWindow::~TAdventureMapWindow GOG 0x402b10
AdvWindow::~AdvWindow() {
    resourceDisplay.reset();
    bottomView.reset();  // clearBottomView
    DeleteWidgets();
}

map::PlayerState& AdvWindow::LocalPlayer() const { return world.sw->game->players[size_t(world.sw->localPlayer)]; }

// playerData::heroes[index] / townIds[index] unchecked: a hacked count lets the scroll reach the record's next fields
// (map::PlayerHeroAt / PlayerTownAt, player_record.h); the shipyards' vector and past are unknown memory: refused.
int AdvWindow::PlayerHero(int index) const {
    const map::PlayerState& p = LocalPlayer();
    const std::optional<int32_t> id = map::PlayerHeroAt(p.heroes, world.sw->localPlayer, index);
    if (!id) {
        world.sw->Refuse(__LINE__);
        return -1;
    }
    return *id;
}

int AdvWindow::PlayerTown(int index) const {
    const map::PlayerTowns& t = world.sw->game->playerTowns[size_t(world.sw->localPlayer)];
    const std::optional<int8_t> id = map::PlayerTownAt(t.towns, world.sw->localPlayer, index);
    if (!id) {
        world.sw->Refuse(__LINE__);
        return -1;
    }
    return *id;
}

void AdvWindow::SetText(int id, const char* text) {
    Message msg;
    msg.id = kMsgWidget;
    msg.codeX = kCmdSetText;
    msg.codeY = id;
    msg.text = text;
    BroadcastMessage(msg);
}

void AdvWindow::AnimateBottomView(bool inBackground) {
    // (The widgets that draw themselves outside DrawWindow: on this window's canvas, whatever window is on top.)
    const WindowManager::CanvasScope canvas(ui.wm, OwnCanvas());
    if ((!inBackground || animateInBackground) && bottomView) bottomView->Animate();
}

void AdvWindow::DrawBottomView(bool update) {
    if (!bottomView) return;
    bottomView->Draw(false, kAllWidgetsLow, kAllWidgetsHigh);
    if (update) ui.wm->UpdateFull(bottomView->x, bottomView->y, bottomView->width, bottomView->height);
}

void AdvWindow::SetBottomView(std::unique_ptr<BottomView> view) {
    ClearBottomView();
    bottomView = std::move(view);
    if (bottomView && bottomView->refused) world.sw->Refuse(__LINE__);
}

int AdvWindow::ConvertId2HelpId(int id) {
    if (id < 0) return -1;
    if (id >= kRadarId && id <= kHeroDownId) return id - 1;  // radar 0 .. hero down 13
    if (Lists().HeroSlot(id) >= 0) return 14;
    if (id == kTownUpId) return 15;
    if (id == kTownDownId) return 16;
    if (Lists().TownSlot(id) >= 0) return 17;
    switch (id) {
    case 1007: case 1015: return 18;
    case 1001: case 1009: return 19;
    case 1002: case 1010: return 20;
    case 1003: case 1011: return 21;
    case 1004: case 1012: return 22;
    case 1005: case 1013: return 23;
    case 1006: case 1014: return 24;
    case 1008: return 25;
    case kRolloverTextId: return 26;
    }
    return -1;
}

// HD.TE's right click on a hero's movement bar (0x010bd8a0): normalDialog(MovementPoints1, 4).
bool AdvWindow::ShowHdMovement(int id) {
    screens::ScreenWorld& sw = *world.sw;
    const int slot = AdvLists::Slot(id, Lists().movement0, Lists().heroes);
    const int hero = slot >= 0 ? PlayerHero(topHero + slot) : -1;
    if (hero < 0 || size_t(hero) >= sw.game->heroes.size()) return false;  // HD reads before the heroes for an empty row
    const game::HeroState& h = sw.game->heroes[size_t(hero)];
    screens::NormalDialogArgs a;
    a.text = game::HeroNameText(h) + "\r\n\r\n" +
             content::CoreGameText("hd.movement.box", {{"now", std::to_string(h.movement)}, {"max", std::to_string(h.maxMovement)}});
    a.type = kMbPopup;
    sw.host->NormalDialog(a);
    return true;
}

bool AdvWindow::ProcessRightSelect(int id) {
    screens::ScreenWorld& sw = *world.sw;
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (LocalPlayer(): players[localPlayer]).
    const map::PlayerState& player = LocalPlayer();
    const AdvLists& lists = Lists();
    // HD's processRightSelect (0x0101ccf0) shows the lists' quick views 16 to the left, with their shadow.
    const bool hdLists = mod::Current().hd.extAdvMgr;
    // So does HD.Fix.Cosmetic without it (0x402f00, 0x402f49: the screen's growth + 0x1ec).
    const int listViewX = (hdLists || mod::Current().hd.cosmetic ? 492 : 508) + Layout().dx;
    if (mod::Current().hd.advMovementHints && ShowHdMovement(id)) return true;
    // HD gives a row without a hero to the original, for which the rows past its five have the ids of other widgets.
    const int heroSlot = std::max(lists.PortraitSlot(id), lists.LocatorSlot(id));
    const bool pastOriginal = heroSlot >= AdvLists::kRows && topHero + heroSlot >= player.heroCount;
    if (const int slot = heroSlot; slot >= 0 && !pastOriginal) {
        Widget* portrait = GetWidget(id);
        if (!portrait) return false;
        if (topHero + slot >= player.heroCount) return false;
        world.host->HeroQuickView(PlayerHero(topHero + slot), listViewX, portrait->y + portrait->height / 2, hdLists);
        return true;
    }
    if (const int slot = lists.TownSlot(id); slot >= 0) {
        Widget* portrait = GetWidget(id);
        if (!portrait) return false;
        world.host->TownQuickView(PlayerTown(topTown + slot), listViewX, portrait->y + portrait->height / 2, hdLists);
        return true;
    }
    const int helpId = ConvertId2HelpId(id);
    const char* text = nullptr;
    if (const int row = SmallButtonHelp(id); row >= 0)
        text = screens::HelpText(sw.db->texts, kAdventureOptionsHelp, row, true);
    else if (helpId >= 0)
        text = AdvHelpText(sw, helpId, true);
    else
        return false;
    res::Font* font = ui.GetFont("medfont.fnt");
    int width = 0, height = 0;
    if (font) {
        QuickviewSize(ui, text, *font, width, height);
        ui.Dispose(font);
    }
    screens::NormalDialogArgs a;
    a.text = text ? text : "";
    a.type = kMbPopup;
    a.x = Layout().Plain() ? 592 - width : -1;  // HD: in the middle
    a.y = (Layout().h - height) / 2 - 10;
    sw.host->NormalDialog(a);
    return true;
}

bool AdvWindow::ProcessHover(int hx, int hy) {
    screens::ScreenWorld& sw = *world.sw;
    [[maybe_unused]] const map::PlayerState& player = LocalPlayer();
    if (chatEdit->hasFocus) return true;
    const int hoverId = FindWidget(hx, hy);
    if (hoverId == world.lastHover) return true;
    std::string rollover;
    world.lastHover = hoverId;
    auto genericHelp = [&] {
        const int helpId = ConvertId2HelpId(hoverId);
        if (helpId >= 0) rollover = AdvHelpText(sw, helpId, false);
    };
    // HD's processHover (0x0101d330) takes the chat line for the empty frame.
    if (hoverId == -1 || (hoverId == kChatEditId && mod::Current().hd.extAdvMgr)) {
        sw.host->SetPointer(0, 1);  // mouseManager::ADVENTURE_SET
    } else if (const int row = SmallButtonHelp(hoverId); row >= 0) {
        rollover = screens::HelpText(sw.db->texts, kAdventureOptionsHelp, row, false);
    } else if (hoverId < kHelpWidget1001Id) {
        const int heroSlot = Lists().HeroSlot(hoverId), townSlot = Lists().TownSlot(hoverId);
        if (heroSlot >= 0) {
            const int heroId = PlayerHero(topHero + heroSlot);
            if (heroId != -1) {
                if (size_t(heroId) >= sw.game->heroes.size()) {
                    sw.Refuse(__LINE__);
                } else {
                    const game::HeroState& h = sw.game->heroes[size_t(heroId)];
                    const std::string name = game::HeroNameText(h);
                    char buf[768];
                    std::snprintf(buf, sizeof buf, sw.General(kHeroRolloverFormat), name.c_str(),
                                  screens::HeroClassName(sw, h).c_str());
                    rollover = sw.G(buf);
                    if (mod::Current().hd.advMovementHints)  // HD.TE's processHover (0x010bd4c0)
                        rollover += content::CoreGameText("hd.movement.line", {{"now", std::to_string(h.movement)},
                                                                               {"max", std::to_string(h.maxMovement)}});
                }
            }
        } else if (townSlot >= 0) {
            const int townId = PlayerTown(topTown + townSlot);
            if (townId != -1) {
                if (townId < 0 || size_t(townId) >= sw.game->towns.size()) {
                    sw.Refuse(__LINE__);
                } else {
                    const game::TownState& t = sw.game->towns[size_t(townId)];
                    // Inlined here: town::getTypeName GOG 0x5c1450 (the row of the type as a signed char + 1).
                    const char* typeName = screens::ArrayText(sw.db->texts, 19, game::TownTypeNameIndex(t));
                    rollover = sw.G(t.name + ", " + (typeName ? typeName : ""));
                }
            }
        } else {
            genericHelp();
        }
    } else if (hoverId > kHelpWidget1015Id) {
        genericHelp();
    }
    SetText(kRolloverTextId, rollover.c_str());
    DrawWindow(false, kRolloverTextId, kRolloverTextId);
    ui.wm->UpdateFull(x + rolloverTextWidget->x, y + rolloverTextWidget->y, rolloverTextWidget->width,
                        rolloverTextWidget->height);
    return true;
}

// advManager::drawRolloverText GOG 0x40b0e0 (the window's part of it).
void AdvWindow::SetRolloverLine(const char* text) {
    SetText(kRolloverTextId, text);  // heroWindow::broadcastMessage's SET_TEXT 3 to the status line
    DrawWindow(false, kRolloverTextId, kRolloverTextId);
    // covers: heroWindowManager::updateScreen GOG 0x602bd0 via WindowManager::UpdateScreen
    ui.wm->UpdateFull(x + rolloverTextWidget->x, y + rolloverTextWidget->y, rolloverTextWidget->width,
                        rolloverTextWidget->height);
}

void AdvWindow::SetRolloverLineAsleep(const char* text) {
    const WindowManager::CanvasScope canvas(ui.wm, OwnCanvas());
    rolloverTextWidget->SetText(text);
    rolloverTextWidget->Draw();
    ui.wm->UpdateFull(x + rolloverTextWidget->x, y + rolloverTextWidget->y, rolloverTextWidget->width,
                        rolloverTextWidget->height);
}

void AdvWindow::DoHeroKnob(bool up) {
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (LocalPlayer(): players[localPlayer]).
    const map::PlayerState& player = LocalPlayer();
    if (up) {
        if (topHero > 0) topHero--;
    } else {
        // The original's five rows with HD's eight too: HD leaves this function alone.
        if (topHero < player.heroCount - AdvLists::kRows) topHero++;
    }
    UpdateHeroLocators(-1, true, true);
}

void AdvWindow::DoTownKnob(bool up) {
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (the local player's town count, playerTowns[localPlayer]).
    const map::PlayerTowns& towns = world.sw->game->playerTowns[size_t(world.sw->localPlayer)];
    if (up) {
        if (topTown > 0) topTown--;
    } else {
        if (topTown < towns.count - Lists().towns) topTown++;
    }
    UpdateTownLocators(-1, true, true);
}

int AdvWindow::RowHero(int row) const { return PlayerHero(Lists().Long() ? row : topHero + row); }

// The yellow frame of the current hero's row, over the drawn list.
void AdvWindow::ShowCurrentHeroFrame() {
    const map::PlayerState& player = LocalPlayer();
    for (int i = 0; i < Lists().heroes; i++) {
        const int heroId = RowHero(i);
        if (heroId == -1 || world.completeDrawAllCells || heroId != player.currentHero) continue;
        SetVisible(heroLocators[size_t(i)], true);
        heroLocators[size_t(i)]->SetImage("hpsyyy.pcx");
        heroLocators[size_t(i)]->Draw();
        return;
    }
}

void AdvWindow::UpdateHeroLocators(int top, bool drawWin, bool update) {
    const WindowManager::CanvasScope canvas(ui.wm, OwnCanvas());
    const map::PlayerState& player = LocalPlayer();
    if (!player.human) return;
    if (Lists().Long()) {  // HD's own (HD_SOD 0x0101a7b0): `top` is not read, the arrows keep their state
        for (int row = 0; row < Lists().heroes; row++) UpdateHeroLocator(row, false, false);
        if (drawWin) {
            DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
            ShowCurrentHeroFrame();
        }
        if (update) ui.wm->UpdateFull(0, 0, Layout().w, Layout().h);
        return;
    }
    if (top >= 0 && (top < topHero || top >= topHero + Lists().heroes)) {
        if (top > player.heroCount - Lists().heroes) top = player.heroCount - Lists().heroes;
        if (top < 0) top = 0;
        topHero = top;
    }
    int i;
    for (i = 0; i < Lists().heroes; i++) UpdateHeroLocator(i, false, false);
    if (!topHero)
        WidgetSetStatus(kHeroUpId, kStDimmed);
    else
        WidgetClearStatus(kHeroUpId, kStDimmed);
    if (player.heroCount <= topHero + Lists().heroes)
        WidgetSetStatus(kHeroDownId, kStDimmed);
    else
        WidgetClearStatus(kHeroDownId, kStDimmed);
    if (drawWin) {
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        ShowCurrentHeroFrame();
    }
    if (update) ui.wm->UpdateFull(0, 0, Layout().w, Layout().h);
}

void AdvWindow::UpdateTownLocators(int top, bool drawWin, bool update) {
    const map::PlayerState& player = LocalPlayer();
    const map::PlayerTowns& towns = world.sw->game->playerTowns[size_t(world.sw->localPlayer)];
    if (!player.human) return;
    if (top >= 0 && (top < topTown || top >= topTown + Lists().towns)) {
        if (top > towns.count - Lists().towns) top = towns.count - Lists().towns;
        if (top < 0) top = 0;
        topTown = top;
    }
    int i;
    for (i = 0; i < Lists().towns; i++) UpdateTownLocator(i, false, false);
    if (!topTown)
        WidgetSetStatus(kTownUpId, kStDimmed);
    else
        WidgetClearStatus(kTownUpId, kStDimmed);
    if (towns.count <= topTown + Lists().towns)
        WidgetSetStatus(kTownDownId, kStDimmed);
    else
        WidgetClearStatus(kTownDownId, kStDimmed);
    if (drawWin) {
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        for (i = 0; i < Lists().towns; i++) {
            const int townId = PlayerTown(topTown + i);
            if (townId != -1 && !world.completeDrawAllCells && townId == player.currentTown) {
                BroadcastMessage(kMsgWidget, kCmdSetIconFrame, Lists().town0 + i, 1);
                DrawWindow(false, Lists().town0 + i, Lists().town0 + i);
                break;
            }
        }
    }
    if (update) ui.wm->UpdateFull(0, 0, Layout().w, Layout().h);
}

void AdvWindow::UpdateHeroLocator(int which, bool drawWinSect, bool update) {
    const WindowManager::CanvasScope canvas(ui.wm, OwnCanvas());
    screens::ScreenWorld& sw = *world.sw;
    const map::PlayerState& player = LocalPlayer();
    if (which < 0) {
        // HD's (0x0101a280) also finds the first empty row when no hero is current.
        if (player.currentHero != -1 || Lists().Long()) {
            for (int slot = 0; slot < Lists().heroes; slot++)
                if (player.currentHero == RowHero(slot)) {
                    which = slot;
                    break;
                }
        }
        if (which < 0) return;
    }
    if (which >= Lists().heroes) {  // the window's arrays past their end
        sw.Refuse(__LINE__);
        return;
    }
    const int heroId = RowHero(which);
    const bool shown = heroId != -1 && !world.completeDrawAllCells;
    if (shown) {
        if (heroId < 0 || size_t(heroId) >= sw.game->heroes.size()) {
            sw.Refuse(__LINE__);
            return;
        }
        const game::HeroState& h = sw.game->heroes[size_t(heroId)];
        WidgetSetStatus(Lists().portrait0 + which, kStActive);
        if (h.picture >= sw.db->heroPortraits.size()) {
            sw.Refuse(__LINE__);
            return;
        }
        heroPortraits[size_t(which)]->SetImage(game::HeroPortraitName(*sw.db, h.picture, false));
        WidgetSetStatus(Lists().movement0 + which, kStActive);
        BroadcastMessage(kMsgWidget, kCmdSetIconFrame, Lists().movement0 + which, game::MobilityFrame(h));
        WidgetSetStatus(Lists().mana0 + which, kStActive);
        BroadcastMessage(kMsgWidget, kCmdSetIconFrame, Lists().mana0 + which, game::ManaFrame(h));
    } else {
        heroPortraits[size_t(which)]->SetImage("hpsxxx.pcx");
        WidgetClearStatus(Lists().portrait0 + which, kStActive);
        BroadcastMessage(kMsgWidget, kCmdSetIconFrame, Lists().movement0 + which, 0);
        WidgetClearStatus(Lists().movement0 + which, kStActive);
        BroadcastMessage(kMsgWidget, kCmdSetIconFrame, Lists().mana0 + which, 0);
        WidgetClearStatus(Lists().mana0 + which, kStActive);
    }
    const bool current = shown && heroId == player.currentHero;
    SetVisible(heroLocators[size_t(which)], current);
    if (drawWinSect) {
        DrawWindow(false, Lists().portrait0 + which, Lists().portrait0 + which);
        DrawWindow(false, Lists().movement0 + which, Lists().movement0 + which);
        DrawWindow(false, Lists().mana0 + which, Lists().mana0 + which);
        if (current) {
            heroLocators[size_t(which)]->SetImage("hpsyyy.pcx");
            SetVisible(heroLocators[size_t(which)], true);
            heroLocators[size_t(which)]->Draw();
        }
        if (update) ui.wm->UpdateFull(0x261 + Layout().dx, 32 * which + (Lists().Long() ? 0xc4 : 0xd4), 0x30, 0x20);
    }
}

void AdvWindow::UpdateTownLocator(int which, bool drawWinSect, bool update) {
    screens::ScreenWorld& sw = *world.sw;
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (LocalPlayer(): players[sw.localPlayer]).
    const map::PlayerState& player = LocalPlayer();
    const map::PlayerTowns& towns = sw.game->playerTowns[size_t(sw.localPlayer)];
    const int townId = PlayerTown(topTown + which);
    // HD's (0x01019da0) counts the row from the top of the list, the original from the window's.
    const int counted = Lists().Long() ? topTown + which : which;
    const bool shown = counted < towns.count && !world.completeDrawAllCells;
    if (shown) {
        if (townId < 0 || size_t(townId) >= sw.game->towns.size()) {
            sw.Refuse(__LINE__);
            return;
        }
        const game::TownState& t = sw.game->towns[size_t(townId)];
        WidgetSetStatus(Lists().town0 + which, kStActive);
        BroadcastMessage(kMsgWidget, kCmdSetIconFrame, Lists().town0 + which, game::TownPortraitFrame(t, true));
    } else {
        BroadcastMessage(kMsgWidget, kCmdSetIconFrame, Lists().town0 + which, 0);
        WidgetClearStatus(Lists().town0 + which, kStActive);
    }
    if (drawWinSect && Lists().Long()) {  // HD: the current town's frame instead of its picture, `topTown` rows too many
        if (shown && townId == player.currentTown) BroadcastMessage(kMsgWidget, kCmdSetIconFrame, Lists().town0 + which, 1);
        DrawWindow(false, Lists().town0 + which, Lists().town0 + which + topTown);
        if (update) ui.wm->UpdateFull(0x2eb + Layout().dx, 32 * which + 0xd4, 0x30, 0x20);
        return;
    }
    if (drawWinSect) {
        DrawWindow(false, Lists().town0 + which, Lists().town0 + which);
        if (shown && townId == player.currentTown) {
            BroadcastMessage(kMsgWidget, kCmdSetIconFrame, Lists().town0 + which, 1);
            DrawWindow(false, Lists().town0 + which, Lists().town0 + which);
        }
        // HD left this update's x (ENG 0x4038a4) at the 800 pixel screen's: on a wide screen lower than 664 pixels (no
        // long lists) the row shows with the next update that covers it.
        if (update) ui.wm->UpdateFull(0x2eb, 32 * which + 0xd4, 0x30, 0x20);
    }
}

void AdvWindow::HighlightLocators(bool update) {
    const WindowManager::CanvasScope canvas(ui.wm, OwnCanvas());
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (LocalPlayer(): players[localPlayer]).
    const map::PlayerState& player = LocalPlayer();
    int i;
    for (i = 0; i < Lists().towns; i++) {
        const int townId = PlayerTown(topTown + i);
        if (townId != -1 && !world.completeDrawAllCells && townId == player.currentTown) {
            BroadcastMessage(kMsgWidget, kCmdSetIconFrame, Lists().town0 + i, 1);
            DrawWindow(update, Lists().town0 + i, Lists().town0 + i);
            break;
        }
    }
    for (i = 0; i < Lists().heroes; i++) SetVisible(heroLocators[size_t(i)], false);
    ShowCurrentHeroFrame();
}

void AdvWindow::UpdateQuestLogButton(bool update) {
    const WindowManager::CanvasScope canvas(ui.wm, OwnCanvas());
    const screens::ScreenWorld& sw = *world.sw;
    bool enabled = false;
    if (sw.LocalHuman(sw.localPlayer)) enabled = world.host->QuestActive(sw.localPlayer);
    Widget* questButton = GetWidget(kQuestLogId);
    if (questButton) {
        questButton->Enable(enabled);
        questButton->Draw();
        if (update) ui.wm->UpdateFull(questButton->x, questButton->y, questButton->width, questButton->height);
    }
}

void AdvWindow::UpdateSleepButton(int thisHero) {
    bool enabled = thisHero != -1;
    if (!world.sw->LocalHuman(world.sw->currentPlayer)) enabled = false;
    BroadcastMessage(kMsgWidget, enabled ? kCmdClearStatus : kCmdSetStatus, kSleepId, kStUpdate | kStDimmed);
}

void AdvWindow::UpdateSpellButton(int thisHero) {
    bool enabled = false;
    if (world.sw->LocalHuman(world.sw->currentPlayer) && thisHero != -1) {
        if (size_t(thisHero) >= world.sw->game->heroes.size()) {
            world.sw->Refuse(__LINE__);
            return;
        }
        if (world.sw->game->heroes[size_t(thisHero)].owner < 0) return;
        enabled = true;
    }
    BroadcastMessage(kMsgWidget, enabled ? kCmdClearStatus : kCmdSetStatus, kCastSpellId, kStUpdate | kStDimmed);
}

bool AdvWindow::SetElevationToggleImage(int level) {
    static const char* const kIcons[2] = {"iam010.def", "iam003.def"};
    if (level == world.elevationLevel) return false;
    world.elevationLevel = level;
    if (level < 0 || level > 1) {  // the icon table past its end
        world.sw->Refuse(__LINE__);
        return true;
    }
    Message msg;
    msg.id = kMsgWidget;
    msg.codeX = kCmdSetIconName;
    msg.codeY = kElevationToggleId;
    msg.text = kIcons[level];
    BroadcastMessage(msg);
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (the screen world's localPlayer)
    BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, kElevationToggleId, world.sw->localPlayer);
    BroadcastMessage(kMsgWidget, kCmdDraw, kElevationToggleId, 0);
    WidgetSetStatus(kElevationToggleId, kStUpdate);
    return true;
}

void AdvWindow::SetSleepImage(int image) {
    static const char* const kIcons[2] = {"iam005.def", "iam011.def"};
    static const int kHotkeys[2] = {44, 17};
    if (image == world.sleepImage) return;
    world.sleepImage = image;
    if (image < 0 || image > 1) {
        world.sw->Refuse(__LINE__);
        return;
    }
    Message msg;
    msg.id = kMsgWidget;
    msg.codeX = kCmdSetIconName;
    msg.codeY = kSleepId;
    msg.text = kIcons[image];
    BroadcastMessage(msg);
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.sw->localPlayer, host-supplied).
    BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, kSleepId, world.sw->localPlayer);
    BroadcastMessage(kMsgWidget, kCmdDraw, kSleepId, 0);
    WidgetSetStatus(kSleepId, kStUpdate);
    Button* sleepButton = static_cast<Button*>(GetWidget(kSleepId));
    sleepButton->hotKeys.clear();
    sleepButton->SetHotkey(kHotkeys[image]);
}

void AdvWindow::UpdateResourceDisplay(bool draw, bool update) {
    if (!draw) update = false;
    resourceDisplay->Update(draw, update);
}

void AdvWindow::DrawChatText(bool update) {
    DrawWindow(false, kChatTextId, kChatTextId);
    if (update) ui.wm->UpdateFull(chatTextWidget->x, chatTextWidget->y, chatTextWidget->width, chatTextWidget->height);
}

void AdvWindow::UpdateButtons(bool draw, bool update) {
    const int player = world.sw->localPlayer;
    for (int id = kKingdomOverviewId; id <= kEndTurnId; ++id)
        if (Widget* w = GetWidget(id)) static_cast<Button*>(w)->SetPlayerColors(player);
    if (!Lists().Long()) {
        if (draw) DrawWindow(update, kKingdomOverviewId, kEndTurnId);
        return;
    }
    DrawWindow(false, kKingdomOverviewId, kEndTurnId);  // HD (0x01019c90): always drawn, never put on the screen
    for (int id = kViewWorldId; id <= kScenarioInfoId; ++id)  // HD draws its own after the original's, asked or not
        if (Widget* w = GetWidget(id)) static_cast<Button*>(w)->SetPlayerColors(player);
    DrawWindow(update, kViewWorldId, kScenarioInfoId);
}

bool AdvWindow::Wheel(int mx, int my, int delta) {
    const AdvLists& l = Lists();
    if (!l.Long() || !delta) return false;
    if (mx < Layout().w - 0x36 || my <= 0xc2 || my > (l.towns + 1) * kRowHeight + 0xc3) return false;
    DoTownKnob(delta > 0);
    return true;
}

// ---- advManager's bottom view ----

void OverrideBottomView(BottomViewState& s, AdvWindowWorld& w, int view, int time) {
    s.override_ = view;
    if (view != BottomViewState::kDefault && view != BottomViewState::kOff) {
        if (time < 0) {
            switch (view) {
            case BottomViewState::kResMsg: time = 5000; break;
            case BottomViewState::kNewTurn:
            case BottomViewState::kKingdom:
            case BottomViewState::kHero:
            case BottomViewState::kTown: time = 3000; break;
            }
        }
        s.deadline = w.sw->ui->Time() + uint32_t(time);
    }
}

bool UpdBottomViewEnemyTurn(BottomViewState& s, AdvWindow& win, bool) {
    if (s.type == BottomViewState::kEnemyTurn) return false;
    win.ClearBottomView();
    s.type = BottomViewState::kEnemyTurn;
    win.SetBottomView(std::make_unique<BottomViewEnemyTurn>(win.world, &win));
    return true;
}

bool UpdBottomViewNewTurn(BottomViewState& s, AdvWindow& win, bool forceUpdate) {
    if (!forceUpdate && s.type == BottomViewState::kNewTurn) {
        win.AnimateBottomView(false);
        return false;
    }
    win.ClearBottomView();
    s.type = BottomViewState::kNewTurn;
    win.SetBottomView(std::make_unique<BottomViewNewTurn>(win.world, &win));
    win.UpdateResourceDisplay(true, true);
    return true;
}

bool UpdBottomViewResMsg(BottomViewState& s, AdvWindow& win, bool forceUpdate) {
    if (!forceUpdate && s.type == BottomViewState::kResMsg) return false;
    win.ClearBottomView();
    s.type = BottomViewState::kResMsg;
    // HD.TE's constructor hook 0x450ef0 (installed whenever HD is: Options::Hd::loaded) reads its icon records.
    win.SetBottomView(std::make_unique<BottomViewResourceMessage>(win.world, &win, s.resourceType, s.resourceQuantity,
                                                                  s.message, mod::Current().hd.loaded ? s.hdIcons : nullptr));
    return true;
}

bool UpdBottomViewMessage(BottomViewState& s, AdvWindow& win, bool forceUpdate) {
    if (!forceUpdate && s.type == BottomViewState::kMessage) return false;
    win.ClearBottomView();
    s.type = BottomViewState::kMessage;
    win.SetBottomView(std::make_unique<BottomViewMessage>(win.world, &win, s.message));
    return true;
}

bool UpdBottomViewKingdom(BottomViewState& s, AdvWindow& win, bool forceUpdate) {
    if (!forceUpdate && s.type == BottomViewState::kKingdom) return false;
    win.ClearBottomView();
    s.type = BottomViewState::kKingdom;
    win.SetBottomView(std::make_unique<BottomViewKingdom>(win.world, &win));
    win.UpdateResourceDisplay(true, true);
    return true;
}

bool UpdBottomViewHero(BottomViewState& s, AdvWindow& win, bool forceUpdate) {
    if (!forceUpdate && s.type == BottomViewState::kHero) return false;
    win.ClearBottomView();
    s.type = BottomViewState::kHero;
    win.SetBottomView(std::make_unique<BottomViewHero>(win.world, &win));
    return true;
}

bool UpdBottomViewTown(BottomViewState& s, AdvWindow& win, bool forceUpdate) {
    if (!forceUpdate && s.type == BottomViewState::kTown) return false;
    win.ClearBottomView();
    s.type = BottomViewState::kTown;
    win.SetBottomView(std::make_unique<BottomViewTown>(win.world, &win));
    return true;
}

void UpdBottomView(BottomViewState& s, AdvWindow& win, bool forceUpdate, bool drawWindow, bool update) {
    const screens::ScreenWorld& sw = *win.world.sw;
    if (s.override_ == BottomViewState::kOff) return;
    // host: Time — GameTime::get GOG 0x4f82e0 (ui.IsPast: the host's clock)
    if (sw.ui->IsPast(s.deadline)) s.override_ = BottomViewState::kDefault;
    bool changed = false;
    if (s.override_ != BottomViewState::kDefault) {
        switch (s.override_) {
        case BottomViewState::kNewTurn: changed = UpdBottomViewNewTurn(s, win, forceUpdate); break;
        case BottomViewState::kKingdom: changed = UpdBottomViewKingdom(s, win, forceUpdate); break;
        case BottomViewState::kResMsg: changed = UpdBottomViewResMsg(s, win, forceUpdate); break;
        case BottomViewState::kMessage: changed = UpdBottomViewMessage(s, win, forceUpdate); break;
        case BottomViewState::kHero: changed = UpdBottomViewHero(s, win, forceUpdate); break;
        case BottomViewState::kTown: changed = UpdBottomViewTown(s, win, forceUpdate); break;
        }
    } else if (sw.LocalHuman(sw.currentPlayer) && !win.world.completeDrawAllCells) {
        const map::PlayerState& cur = sw.game->players[size_t(sw.currentPlayer)];
        if (cur.currentHero != -1)
            changed = UpdBottomViewHero(s, win, forceUpdate);
        else if (uint8_t(cur.currentTown) != 0xff)
            changed = UpdBottomViewTown(s, win, forceUpdate);
        else
            changed = UpdBottomViewNewTurn(s, win, forceUpdate);
    } else {
        changed = UpdBottomViewEnemyTurn(s, win, forceUpdate);
    }
    if (changed && drawWindow) win.DrawBottomView(update);
}

void BvResMsg(BottomViewState& s, AdvWindow& win, const char* msg, int resType, int resQty) {
    s.resourceType = resType;
    s.resourceQuantity = resQty;
    s.message = msg;
    OverrideBottomView(s, win.world, BottomViewState::kResMsg, -1);
    UpdBottomView(s, win, true, true, true);
    win.UpdateResourceDisplay(true, true);
}

void HdStatus(BottomViewState& s, AdvWindow& win, const std::string& text, int type, int value, int ms) {
    s.override_ = BottomViewState::kResMsg;
    s.deadline = win.world.sw->ui->Time() + uint32_t(ms);  // timeGetTime (0x4f8970) + ms
    s.resourceType = type;
    s.resourceQuantity = value;
    s.message = text;
    UpdBottomView(s, win, true, true, true);
}

bool MakeHdStatusRecords(Ui& ui, const adv::HdStatusMessage& m, const res::Font& smallFont, DialogTextSource* texts,
                         HdStatusIconRecord out[2]) {
    for (int k = 0; k < 2; ++k) {
        const adv::HdStatusIcon& i = m.icons[k];
        HdStatusIconRecord& r = out[k];
        r = HdStatusIconRecord();
        r.type = i.resource;
        if (i.set) {
            DialogIcon d;
            d.Set(ui, i.resource, i.qualifier, smallFont, texts);
            if (d.captionUndefined) return false;
            r.defNull = d.spriteName.empty();
            r.def = d.spriteName;
            r.captionNull = d.text.empty();
            r.caption = d.text;
            r.frame = d.frame;
        }
        if (i.spriteSet) r.defNull = false, r.def = i.sprite;
        if (i.frameSet) r.frame = i.frame;
        if (i.captionSet) r.captionNull = false, r.caption = i.caption;
    }
    return true;
}

void BvMessage(BottomViewState& s, AdvWindow& win, const char* msg) {
    s.message = msg;
    OverrideBottomView(s, win.world, BottomViewState::kMessage, -1);
    UpdBottomView(s, win, true, true, true);
}

}  // namespace h3::ui::advmap
