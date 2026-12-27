#include "h3/ui/screens/sacrifice_window.h"

#include <cstdio>
#include <memory>

#include "h3/adv/ai_artifact.h"
#include "h3/combat/battle_end.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_skills.h"
#include "h3/game/player_did.h"
#include "h3/mod/options.h"
#include "h3/ui/hd_spell_scroll.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/spellbook.h"

namespace h3::ui::screens {
using namespace hero_screen_ids;  // Art, kArtifactFrameHighlight, kCreatureIconFrame0, kMapKindSod (hero_screen.h)
using game::HeroArtifact;
using game::HeroState;
using namespace sacrifice_window_ids;  // the artifact classes (sacrifice_window.h)
namespace {
// genrltxt.txt lines.
constexpr int kTextExperience = 123, kTextHeroName = 273, kTextNextLevel = 476, kTextTotalExperience = 477,
              kTextArtifactsTitle = 478, kTextCreaturesTitle = 479, kTextSourceCreatures = 480,
              kTextOfferedCreatures = 481, kTextCreature = 482, kTextCannotSacrifice = 483, kTextEmptyCreature = 484,
              kTextCreatureName = 485, kTextBackpackFull = 153, kTextBackpackFormat = 154;
// Help.txt's "Altar of Sacrifice" block (g_sacrificeWindowHelp 0x6a6638, 20 entries).
constexpr int kHelpSacrifice = 15;
enum Help {
    kHelpExit = 0, kHelpCurrentArtifact = 1, kHelpEmptyBackpack = 2, kHelpAllArtifacts = 3,
    kHelpSacrificeCreaturesButton = 4, kHelpCurrentCreatureAmount = 5, kHelpCurrentSourceCreature = 6,
    kHelpCurrentOfferingAmount = 7, kHelpCurrentOfferingCreature = 8, kHelpCreatureSlider = 9, kHelpMaxCreatures = 10,
    kHelpAllCreatures = 11, kHelpSacrificeArtifactsButton = 12, kHelpCreatureSlot = 13, kHelpEmptyOffering = 14,
    kHelpOfferingValue = 15, kHelpSacrificeArtifacts = 16, kHelpSacrificeCreatures = 17, kHelpScrollLeft = 18,
    kHelpScrollRight = 19,
};
constexpr int kHeading = 7;  // font::HEADING
constexpr int kNone = -1, kSpellbook = Raw(Art::Spellbook), kCatapult = Raw(Art::Catapult), kBallista = Raw(Art::Ballista),
              kAmmoCart = Raw(Art::AmmoCart), kFirstAidTent = Raw(Art::FirstAidTent);
constexpr int kBackpackSource = 19;  // an offering's source: the backpack
constexpr int kBackpackSlots = game::kBackpackSize;
constexpr int kTower = Raw(content::TownType::Tower), kStronghold = Raw(content::TownType::Stronghold);
// g_slotDefinitions 0x641228 (19 slots; RoE shows 18), g_rowStart 0x6412c0, g_rowSize 0x6412e8,
// g_constCreatureSources 0x6830a8, g_constSourceSizes 0x6830b8, g_constCreatureOfferings 0x6830c8.
constexpr int kSlotPos[19][2] = {{143, 18},  {202, 230}, {143, 68}, {17, 57},   {196, 172}, {143, 119}, {65, 57},
                                 {244, 172}, {149, 283}, {17, 131}, {33, 181},  {49, 232},  {65, 283},  {198, 18},
                                 {244, 18},  {244, 64},  {244, 110}, {244, 299}, {15, 283}};
constexpr int kRowStart[5][2] = {{314, 50}, {314, 120}, {314, 190}, {314, 260}, {395, 330}};
constexpr int kRowSize[5] = {5, 5, 5, 5, 2};
constexpr int kSources[2][2] = {{45, 109}, {128, 305}};
constexpr int kSourceSizes[2][2] = {{3, 2}, {1, 1}};
constexpr int kOfferings[2][2] = {{334, 109}, {417, 305}};

SacrificeWindow& Of(const Message& msg) { return *static_cast<SacrificeWindow*>(msg.window); }

// widget::setVisible GOG 0x5629b0.
void SetVisible(Widget* w, bool on) { w->SendMessage(on ? kCmdSetStatus : kCmdClearStatus, kStDrawn); }
void Hide(Widget* w) { w->SendMessage(kCmdClearStatus, kStActive | kStDrawn); }
void Show(Widget* w) { w->SendMessage(kCmdSetStatus, kStActive | kStDrawn); }

const char* Help(const ScreenWorld& w, int entry, bool rclick) {
    return HelpText(w.db->texts, kHelpSacrifice, entry, rclick);
}

// The help buttons' right click: normalDialog(the right-click text, 4).
int RightHelp(SacrificeWindow& win, int entry) {
    NormalDialogArgs a;
    a.text = Help(win.world, entry, true);
    a.type = 4;
    win.world.host->NormalDialog(a);
    return kConsume;
}

bool LeftUp(const Message& msg) { return msg.codeX == kEvDeselect && !(msg.qualifier & kModRight); }

// convertWithCommas GOG 0x562660: "%d", then a comma before every fourth character from the right (a minus sign
// counts).
std::string Commas(int32_t value) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%d", value);
    // Inlined here: formatString GOG 0x50c600 ("%d": snprintf)
    std::string s = buf;
    int digits = 0;
    size_t position = s.size();
    while (position--) {
        if (++digits == 4) {
            s.insert(s.begin() + std::ptrdiff_t(position + 1), ',');
            digits = 1;
        }
    }
    return s;
}

// akArtifactTraits[id]'s name and class as the window reads them. Ids 144 and 145 (a hacked save; artifact.def has
// 146 frames, so they are drawn) read past the 144 rows (0x6939f8, 0x20 bytes each) into the artifact slots' table
// that follows (g_artifactSlotTraitsStorage 0x694bf8: 19 x {name, m_type}, 8 bytes each): row 144 is slots 0..3, row
// 145 slots 4..7; the name (+0) is slot 4k's name, the class (+0xc) slot 4k+1's m_type. Other ids have no frame (the
// draw reads heap memory): refused (QR-F-1, QR-F-11).
struct ArtifactRow {
    const char* name = nullptr;
    int32_t artClass = 0;
};
std::optional<ArtifactRow> ArtifactRowAt(const ScreenWorld& w, int id) {
    const auto& a = *w.heroTables->artifacts;
    if (id >= 0 && size_t(id) < a.size()) return ArtifactRow{a[size_t(id)].name.c_str(), a[size_t(id)].artClass};
    constexpr int kFirstPast = 144, kFrames = 146, kSlotsPerRow = 4;  // 0x20 / 8
    const auto& slots = w.db->artifactSlots;
    if (size_t(kFirstPast) != a.size() || id < kFirstPast || id >= kFrames) return std::nullopt;
    const size_t k = size_t(id - kFirstPast) * kSlotsPerRow;
    if (k + 1 >= slots.size()) return std::nullopt;
    return ArtifactRow{slots[k].name.c_str(), slots[k + 1].position};
}

// An artifact's name (akArtifactTraits[id].m_name).
const char* ArtifactName(const ScreenWorld& w, int id) {
    const std::optional<ArtifactRow> row = ArtifactRowAt(w, id);
    if (!row) {
        w.Refuse(__LINE__);  // akArtifactTraits past the table, no frame
        return "";
    }
    return row->name;
}

bool HdScrolls() { return mod::Current().hd.spellScroll; }

// updateArtifactWidget: hidden without an artifact, else its frame and its name as the help text. spell: with HD's
// setIconFrame hook (0x4eb0d0 -> HD_SOD 0x0103a790, by its caller) what a spell scroll of an offering, of the held
// artifact or of the backpack shows; the doll's slots have it from UpdateSlot (null here).
// hdKnown: false for the call HD's hook does not know (its return address is not in the list): the icon keeps the
// pictures it had, the scrolls' too, and takes the plain frame.
void UpdateArtifactWidget(const ScreenWorld& w, IconWidget* icon, int id, const int32_t* spell = nullptr, bool hdKnown = true) {
    if (id == kNone) {
        SetVisible(icon, false);
        icon->SetHelpText(nullptr, nullptr, true);
    } else {
        if (HdScrolls() && hdKnown) HdHideSpellScroll(icon);
        if (HdScrolls() && hdKnown && spell && id == kHdSpellScroll)
            HdShowSpellScroll(icon, *spell);
        else
            icon->SetIconFrame(id);
        SetVisible(icon, true);
        icon->SetHelpText(ArtifactName(w, id), nullptr, true);
    }
}

// updateOffering(icon, value text, offering).
void UpdateOffering(const ScreenWorld& w, IconWidget* icon, TextWidget* value, const ArtifactOffering& o) {
    UpdateArtifactWidget(w, icon, o.id, &o.extra);
    if (o.id == kNone) {
        icon->SetHelpText(Help(w, kHelpEmptyOffering, false), nullptr, true);
        SetVisible(value, false);
        value->SetHelpText(nullptr, nullptr, true);
    } else {
        value->SetText(Commas(o.value).c_str());
        SetVisible(value, true);
        value->SetHelpText(Help(w, kHelpOfferingValue, false), nullptr, true);
    }
}

std::optional<double> ExperienceFactor(const ScreenWorld& w, const HeroState& h) {
    combat::CombatContext c;
    c.tables = w.heroTables;
    c.constants = w.combatConstants;
    return combat::ExperienceBonusFactor(h, c);
}

// sacrificeValue: the creature's AI value / 40 * 5. akCreatureTypeTraits[type] is read unchecked: a type outside the
// table reads the exe's data around it (game::CreatureRowAt: the -2 of a hacked army, UI round 16).
int32_t SacrificeValue(const ScreenWorld& w, int type) {
    const auto& c = *w.heroTables->creatures;
    if (type < 0 || size_t(type) >= c.size()) {
        const std::optional<int32_t> ai = game::CreatureRowI32(*w.heroTables, type, 0x40);
        if (!ai) {
            w.Refuse(__LINE__);  // unknown memory
            return 0;
        }
        return *ai / 40 * 5;
    }
    return c[size_t(type)].aiValue / 40 * 5;
}

int32_t Ftol(double v) { return int32_t(v); }

// An offering's experience: fild the integer, fstp dword (rounded to a float: past 2^24 the low bits go), fmul by
// getExperienceBonusFactor's result, _ftol (GOG 0x55fca1, 0x562e54, 0x564c6e / 0x564c8e). Without the float store
// 4999 Azure Dragons gave 49,265,145 where the original shows 49,265,144.
int32_t OfferingExperience(int32_t product, double factor) { return Ftol(double(float(product)) * factor); }

int ScrollLeft(Message& msg) {
    SacrificeWindow& win = Of(msg);
    if (msg.codeX == kEvRightSelect) return RightHelp(win, kHelpScrollLeft);
    if (!LeftUp(msg)) return 0;
    game::RotateBackpackLeft(win.Hero());
    win.UpdateBackpack();
    win.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return kConsume;
}

int ScrollRight(Message& msg) {
    SacrificeWindow& win = Of(msg);
    if (msg.codeX == kEvRightSelect) return RightHelp(win, kHelpScrollRight);
    if (!LeftUp(msg)) return 0;
    game::RotateBackpackRight(win.Hero());
    win.UpdateBackpack();
    win.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return kConsume;
}

// type_sacrifice_window::emptyBackpack GOG 0x564060 (the button's callback)
int EmptyBackpackClick(Message& msg) {
    SacrificeWindow& win = Of(msg);
    if (msg.codeX == kEvRightSelect) return RightHelp(win, kHelpEmptyBackpack);
    if (!LeftUp(msg)) return 0;
    // covers: hero::getExperienceBonusFactor GOG 0x4e4840 via EmptyBackpack -> AddArtifact -> Offering -> ExperienceFactor -> ExperienceBonusFactor
    // covers: widget::setVisible GOG 0x5629b0 via EmptyBackpack -> UpdateBackpack -> UpdateArtifactWidget -> SetVisible
    // covers: widget::setHelpText GOG 0x5fe840 via EmptyBackpack -> UpdateBackpack -> UpdateArtifactWidget -> SetHelpText
    win.EmptyBackpack(false);
    win.UpdateExperience();
    win.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return kConsume;
}

int AllArtifacts(Message& msg) {
    SacrificeWindow& win = Of(msg);
    if (msg.codeX == kEvRightSelect) return RightHelp(win, kHelpAllArtifacts);
    if (!LeftUp(msg)) return 0;
    HeroState& h = win.Hero();
    for (int slot = 0; slot < 16; ++slot) {
        const HeroArtifact a = h.bodyArtifacts[slot];
        if (a.id == kNone) continue;
        // covers: hero::getExperienceBonusFactor GOG 0x4e4840 via AddArtifact -> Offering -> ExperienceFactor -> ExperienceBonusFactor
        // covers: updateOffering GOG 0x562c70 via AddArtifact -> UpdateArtifactOffering -> UpdateOffering
        if (!win.AddArtifact(a, slot)) break;
        if (!game::RemoveArtifact(h, slot, *win.world.heroTables)) win.world.Refuse(__LINE__);
        win.UpdateSlot(slot);
    }
    // emptyBackpack is inlined in GOG's allArtifacts: its hero::removeBackpackArtifact GOG 0x4e2d50 is EmptyBackpack's.
    win.EmptyBackpack();
    win.UpdateExperience();
    win.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return kConsume;
}

// type_sacrifice_window::sacrifice GOG 0x5646a0 (the button's callback)
int SacrificeClick(Message& msg) {
    SacrificeWindow& win = Of(msg);
    if (msg.codeX == kEvRightSelect) return RightHelp(win, kHelpSacrificeArtifacts);
    if (!LeftUp(msg)) return 0;
    win.Sacrifice();
    return kConsume;
}

int SacrificeCreatures(Message& msg) {
    SacrificeWindow& win = Of(msg);
    if (msg.codeX == kEvRightSelect) return RightHelp(win, kHelpSacrificeCreaturesButton);
    if (!LeftUp(msg)) return 0;
    win.Clear();
    win.SetCreatureMode();
    win.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return kConsume;
}

int SacrificeArtifacts(Message& msg) {
    SacrificeWindow& win = Of(msg);
    if (msg.codeX == kEvRightSelect) return RightHelp(win, kHelpSacrificeArtifactsButton);
    if (!LeftUp(msg)) return 0;
    win.Clear();
    win.SetArtifactMode();
    win.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return kConsume;
}

int ExitClick(Message& msg) {
    SacrificeWindow& win = Of(msg);
    if (msg.codeX == kEvRightSelect) return RightHelp(win, kHelpExit);
    if (!LeftUp(msg)) return 0;
    win.Clear();
    msg.id = kMsgWidget;
    win.ui.wm->dialogReturn = 0;
    msg.codeY = kEvEndDialog;
    msg.codeX = kEvEndDialog;
    return kForward;
}

int AllCreatures(Message& msg) {
    SacrificeWindow& win = Of(msg);
    if (msg.codeX == kEvRightSelect) return RightHelp(win, kHelpAllCreatures);
    if (!LeftUp(msg)) return 0;
    int slot = 6;
    do {
        win.SetCreatureSacrifice(slot, win.MaxAmount(slot));
    } while (slot--);
    win.slider->SetState(win.slider->numStates - 1);
    win.UpdateExperience();
    win.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return kConsume;
}

// type_sacrifice_window::creatureSliderChange GOG 0x565380.
void SliderChange(int state, Window* parent) {
    SacrificeWindow& win = *static_cast<SacrificeWindow*>(parent);
    win.SetCreatureSacrifice(win.current.group, state);
    win.UpdateExperience();
    win.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

// type_sacrifice_window::maxCreatures GOG 0x564de0: the right-click help, or the slider at its maximum.
int MaxCreatures(Message& msg) {
    SacrificeWindow& win = Of(msg);
    if (msg.codeX == kEvRightSelect) return RightHelp(win, kHelpMaxCreatures);
    if (!LeftUp(msg)) return 0;
    const int maximum = win.slider->numStates - 1;
    win.slider->SetState(maximum);
    SliderChange(maximum, &win);
    return kConsume;
}
}  // namespace

// The buttons' callbacks by name (type_sacrifice_window::exitClick GOG 0x564a80, ::sacrificeCreatures GOG 0x564910):
// the diff tests call them directly on a window with chosen offerings.
int SacrificeExitClick(Message& msg) { return ExitClick(msg); }
int SacrificeCreaturesClick(Message& msg) { return SacrificeCreatures(msg); }

SacrificeSlot::SacrificeSlot(Ui& u, int x0, int y0, int w0, int h0, int id0, const char* image, Kind k, int s, bool left)
    : IconWidget(u, x0, y0, w0, h0, id0, image, 0, 0, false, 0, IconWidget::kPlain), kind(k), slot(s), leftPane(left) {}

bool SacrificeSlot::HandleClick(bool down, bool right) {
    if (!down) return false;
    SacrificeWindow& win = *static_cast<SacrificeWindow*>(parent);
    switch (kind) {
    case kDoll: win.ArtifactClick(slot, right); break;
    case kBackpack: win.BackpackClick(slot, right); break;
    case kOffering: win.OfferingClick(slot, right); break;
    case kArmy: win.CreatureClick(slot, right, leftPane); break;
    }
    return true;
}

// type_sacrifice_window::type_sacrifice_window GOG 0x55fdd0
SacrificeWindow::SacrificeWindow(ScreenWorld& w, int heroId, int curPlayer, GiveExperience give)
    : AdvPopup(w, 0, 0, 800, 600, 0), hero(heroId), giveExperience(std::move(give)) {
    Ui& u = *w.ui;
    x = 100;
    y = 2;
    width = 600;
    height = 593;
    type = 18;
    int id = 100;
    const bool sod = w.game->mapKind >= kMapKindSod;
    const auto art = [&](Widget* wd) { artifactWidgets.push_back(wd); };
    const auto cre = [&](Widget* wd) { creatureWidgets.push_back(wd); };

    // Inlined here: type_sacrifice_window::createArtifactWidgets GOG 0x560380.
    BitmapBorder* artBackground =
        Own(std::make_unique<BitmapBorder>(u, 0, 0, 600, 593, id++, sod ? "AltrArt2.pcx" : "AltarArt.pcx", kPictureBorder));
    artBackground->SetPlayerColors(curPlayer);
    art(artBackground);
    for (int i = 0; i < (sod ? game::kArtifactSlotCount : game::kArtifactSlotCount - 1); ++i) {
        IconWidget* back = Own(std::make_unique<IconWidget>(u, kSlotPos[i][0], kSlotPos[i][1], 44, 44, id++,
                                                            "artifact.def", 0, 0, false, 0, IconWidget::kPlain));
        slotBacks.push_back(back);
        IconWidget* doll = Own(std::make_unique<SacrificeSlot>(u, kSlotPos[i][0], kSlotPos[i][1], 44, 44, id++,
                                                               "artifact.def", SacrificeSlot::kDoll, i, false));
        slots.push_back(doll);
        art(doll);
    }
    for (int i = 0, bx = 43; i < 5; ++i, bx += 44) {
        IconWidget* b = Own(std::make_unique<SacrificeSlot>(u, bx, 352, 44, 44, id++, "artifact.def",
                                                            SacrificeSlot::kBackpack, i, false));
        backpack.push_back(b);
        art(b);
    }
    leftBackpack = Own(std::make_unique<FuncButton>(u, 20, 352, 22, 46, id++, "hsbtns3.def", &ScrollLeft, 0, 1));
    art(leftBackpack);
    rightBackpack = Own(std::make_unique<FuncButton>(u, 264, 352, 22, 46, id++, "hsbtns5.def", &ScrollRight, 0, 1));
    art(rightBackpack);
    int item = 0;
    for (int j = 0; j < 5; ++j) {
        int ix = kRowStart[j][0];
        const int iy = kRowStart[j][1];
        int tx = ix - 2;
        const int ty = iy + 47;
        for (int n = kRowSize[j]; n > 0; --n) {
            TextWidget* t = Own(std::make_unique<TextWidget>(u, tx, ty, 48, 16, "", "smalfont.fnt", kColorPrimary,
                                                             id++, 1, 0, kTextKind));
            art(t);
            offeringValues.push_back(t);
            IconWidget* o = Own(std::make_unique<SacrificeSlot>(u, ix, iy, 44, 44, id++, "artifact.def",
                                                                SacrificeSlot::kOffering, item++, false));
            art(o);
            offeringIcons.push_back(o);
            offerings.push_back(ArtifactOffering{});
            tx += 54;
            ix += 54;
        }
    }
    currentArtifactValue =
        Own(std::make_unique<TextWidget>(u, 269, 492, 66, 16, "0", "smalfont.fnt", kColorPrimary, id++, 1, 0, kTextKind));
    art(currentArtifactValue);
    currentArtifact = Own(std::make_unique<IconWidget>(u, 279, 440, 44, 44, id++, "artifact.def", 0, 0, false, 0,
                                                       IconWidget::kPlain));
    currentArtifact->SetHelpText(Help(w, kHelpCurrentArtifact, false), nullptr, true);
    art(currentArtifact);
    emptyBackpack = Own(std::make_unique<FuncButton>(u, 146, 520, 64, 32, id++, "AltEmBk.def", &EmptyBackpackClick, 0, 1));
    emptyBackpack->SetHelpText(Help(w, kHelpEmptyBackpack, false), nullptr, true);
    art(emptyBackpack);
    allArtifactsButton = Own(std::make_unique<FuncButton>(u, 392, 520, 64, 32, id++, "AltFill.def", &AllArtifacts, 0, 1));
    allArtifactsButton->SetHelpText(Help(w, kHelpAllArtifacts, false), nullptr, true);
    art(allArtifactsButton);
    creaturesButton =
        Own(std::make_unique<FuncButton>(u, 515, 421, 64, 32, id++, "AltSacC.def", &SacrificeCreatures, 0, 1));
    creaturesButton->SetHelpText(Help(w, kHelpSacrificeCreaturesButton, false), nullptr, true);
    art(creaturesButton);
    art(Own(std::make_unique<TextWidget>(u, 317, 23, 256, 18, w.General(kTextArtifactsTitle), "smalfont.fnt", kHeading,
                                         id++, 1, 0, kTextKind)));
    art(Own(std::make_unique<TextWidget>(u, 159, 415, 283, 18, w.General(kTextCreaturesTitle), "smalfont.fnt", kHeading,
                                         id++, 1, 0, kTextKind)));

    // Inlined here: type_sacrifice_window::createCreatureWidgets GOG 0x5610f0.
    BitmapBorder* monsters = Own(std::make_unique<BitmapBorder>(u, 0, 0, 600, 593, id++, "AltarMon.pcx", kPictureBorder));
    monsters->SetPlayerColors(curPlayer);
    cre(monsters);
    const HeroState& h = Hero();
    const std::string title = Format1(w.General(kTextHeroName), game::HeroNameText(h).c_str());
    cre(Own(std::make_unique<TextWidget>(u, 28, 21, 256, 18, title.c_str(), "smalfont.fnt", kHeading, id++, 1, 0, kTextKind)));
    creatureName = Own(std::make_unique<TextWidget>(u, 29, 56, 256, 42, "", "medfont.fnt", kHeading, id++, 1, 0, kTextKind));
    cre(creatureName);
    cre(Own(std::make_unique<TextWidget>(u, 317, 21, 256, 18, w.General(kTextSourceCreatures), "smalfont.fnt", kHeading,
                                         id++, 1, 0, kTextKind)));
    cre(Own(std::make_unique<TextWidget>(u, 318, 56, 256, 42, w.General(kTextOfferedCreatures), "smalfont.fnt",
                                         kHeading, id++, 1, 0, kTextKind)));
    // createCreatureIcons over the two grids (the source pane, then the offered one).
    for (int pane = 0; pane < 2; ++pane) {
        const bool left = pane == 0;
        int number = 0;
        for (int d = 0; d < 2; ++d) {
            int ix = left ? kSources[d][0] : kOfferings[d][0];
            int iy = left ? kSources[d][1] : kOfferings[d][1];
            const int columns = kSourceSizes[d][0], rows = kSourceSizes[d][1];
            int tx = ix - 4, ty = iy + 68;
            for (int row = 0; row < rows; ++row) {
                for (int column = 0; column < columns; ++column) {
                    TextWidget* t = Own(std::make_unique<TextWidget>(u, tx, ty, 66, 16, "", "smalfont.fnt",
                                                                     kColorPrimary, id++, 1, 0, kTextKind));
                    t->SetHelpText(Help(w, kHelpCreatureSlot, false), nullptr, true);
                    cre(t);
                    IconWidget* icon = Own(std::make_unique<SacrificeSlot>(u, ix, iy, 58, 64, id++, "twcrport.def",
                                                                           SacrificeSlot::kArmy, number, left));
                    cre(icon);
                    IconWidget* frame = Own(std::make_unique<SacrificeSlot>(u, ix, iy, 58, 64, id++, "TwCrPort.def",
                                                                            SacrificeSlot::kArmy, number, left));
                    cre(frame);
                    frame->SetIconFrame(1);
                    CreatureOffering& c = creatures[size_t(number)];
                    if (left) {
                        c.icon = icon;
                        c.countText = t;
                        c.sourceFrame = frame;
                    } else {
                        c.selection = icon;
                        c.experienceText = t;
                        c.offeringFrame = frame;
                    }
                    ++number;
                    tx += 83;
                    ix += 83;
                }
                tx -= columns * 83;
                ix -= columns * 83;
                ty += 98;
                iy += 98;
            }
        }
    }
    current.countText =
        Own(std::make_unique<TextWidget>(u, 145, 493, 66, 16, "", "smalfont.fnt", kColorPrimary, id++, 1, 0, kTextKind));
    current.countText->SetHelpText(Help(w, kHelpCurrentCreatureAmount, false), nullptr, true);
    cre(current.countText);
    current.icon = Own(std::make_unique<SacrificeSlot>(u, 149, 421, 58, 64, id++, "Twcrport.def", SacrificeSlot::kArmy,
                                                       -1, true));
    current.icon->SetHelpText(Help(w, kHelpCurrentSourceCreature, false), nullptr, true);
    cre(current.icon);
    current.experienceText =
        Own(std::make_unique<TextWidget>(u, 391, 493, 66, 16, "", "smalfont.fnt", kColorPrimary, id++, 1, 0, kTextKind));
    current.experienceText->SetHelpText(Help(w, kHelpCurrentOfferingAmount, false), nullptr, true);
    cre(current.experienceText);
    current.selection = Own(std::make_unique<SacrificeSlot>(u, 395, 421, 58, 64, id++, "TwCrPort.def",
                                                            SacrificeSlot::kArmy, -2, false));
    current.selection->SetHelpText(Help(w, kHelpCurrentOfferingCreature, false), nullptr, true);
    cre(current.selection);
    slider = Own(std::make_unique<Slider>(u, 230, 479, 138, 16, id++, 1, &SliderChange, Slider::kBrown, 0, false));
    slider->SetHelpText(Help(w, kHelpCreatureSlider, false), nullptr, true);
    cre(slider);
    maxCreaturesButton = Own(std::make_unique<FuncButton>(u, 146, 520, 64, 32, id++, "IrcBtns.def", &MaxCreatures, 0, 1));
    maxCreaturesButton->SetHelpText(Help(w, kHelpMaxCreatures, false), nullptr, true);
    cre(maxCreaturesButton);
    allCreaturesButton = Own(std::make_unique<FuncButton>(u, 392, 520, 64, 32, id++, "AltArmy.def", &AllCreatures, 0, 1));
    allCreaturesButton->SetHelpText(Help(w, kHelpAllCreatures, false), nullptr, true);
    cre(allCreaturesButton);
    artifactsButton = Own(std::make_unique<FuncButton>(u, 515, 421, 54, 32, id++, "AltArt.def", &SacrificeArtifacts, 0, 1));
    artifactsButton->SetHelpText(Help(w, kHelpSacrificeArtifactsButton, false), nullptr, true);
    cre(artifactsButton);

    // The constructor's own widgets.
    Own(std::make_unique<TextWidget>(u, 24, 414, 104, 50, w.General(kTextNextLevel), "smalfont.fnt", kHeading, id++, 1,
                                     0, kTextKind));
    experienceText = Own(std::make_unique<TextWidget>(u, 44, 468, 66, 16, "0", "smalfont.fnt", kColorPrimary, id++, 1, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 24, 492, 104, 42, w.General(kTextTotalExperience), "smalfont.fnt", kHeading,
                                     id++, 1, 0, kTextKind));
    experienceTotalText =
        Own(std::make_unique<TextWidget>(u, 41, 536, 66, 16, "0", "smalfont.fnt", kColorPrimary, id++, 1, 0, kTextKind));
    sacrificeButton = Own(std::make_unique<FuncButton>(u, 269, 520, 64, 32, id++, "AltSacr.def", &SacrificeClick, 0, 1));
    FuncButton* exit = Own(std::make_unique<FuncButton>(u, 515, 520, 64, 30, id++, "iOkay.def", &ExitClick, 0, 1));
    exit->SetHotkey(28);
    exit->SetHelpText(Help(w, kHelpExit, false), nullptr, true);
    rollover = Own(std::make_unique<TextWidget>(u, 8, 567, 584, 18, "", "smalfont.fnt", kColorPrimary, id++, 1, 0, kTextKind));

    // akHeroClassTraits[class].m_townType, only compared (a class past the table: its static row, QR-F-2).
    if (const std::optional<int32_t> town = game::HeroClassTownAt(*w.heroTables, h.heroClass)) {
        canSacrificeArtifacts = !(*town > kTower && *town < kStronghold);
        canSacrificeCreatures = *town > kTower;
    } else {
        w.Refuse(__LINE__);  // akHeroClassTraits past the table: run-time memory
    }
    totalExperience = 0;
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

// type_artifact_offering::set GOG 0x55fc30
ArtifactOffering SacrificeWindow::Offering(const HeroArtifact& a, int source) const {
    ArtifactOffering o;
    o.id = a.id;
    o.extra = a.extra;
    o.source = source;
    o.value = 0;
    const std::optional<ArtifactRow> row = ArtifactRowAt(world, a.id);
    if (!row) {
        world.Refuse(__LINE__);  // akArtifactTraits past the table, no frame
        return o;
    }
    switch (row->artClass) {
    case kClassTreasure: o.value = 1000; break;
    case kClassMinor: o.value = 1500; break;
    case kClassMajor: o.value = 3000; break;
    case kClassRelic: o.value = 6000; break;
    default: break;
    }
    const std::optional<double> f = ExperienceFactor(world, Hero());
    if (!f) world.Refuse(__LINE__);
    o.value = OfferingExperience(o.value, f.value_or(1.0));
    return o;
}

void SacrificeWindow::UpdateExperience() {
    const HeroState& h = Hero();
    const std::optional<int32_t> next = game::ExperienceForLevel(h.level + 1, *world.levelConstants);
    if (!next) world.Refuse(__LINE__);
    experienceText->SetText(Commas(int32_t(uint32_t(next.value_or(0)) - uint32_t(h.experience))).c_str());
    experienceTotalText->SetText(Commas(totalExperience).c_str());
    sacrificeButton->Enable(totalExperience > 0);
}

void SacrificeWindow::UpdateSlot(int slot) {
    HeroState& h = Hero();
    const HeroArtifact a = h.bodyArtifacts[slot];
    bool fits = false;
    if (holding.id != kNone) {
        const std::optional<bool> can =
            adv::CanReplaceArtifactInSlot(h, holding.id, slot, *world.heroTables, world.HeroWorld());
        if (!can) world.Refuse(__LINE__);
        fits = can.value_or(false);
    }
    if (fits) {
        UpdateArtifactWidget(world, slotBacks[size_t(slot)], a.id);
        SetVisible(slots[size_t(slot)], true);
        slots[size_t(slot)]->SetIconFrame(kArtifactFrameHighlight);  // the frame under a held artifact that fits
        slots[size_t(slot)]->SetHelpText(slotBacks[size_t(slot)]->HelpText(), nullptr, true);
    } else {
        SetVisible(slotBacks[size_t(slot)], false);
        UpdateArtifactWidget(world, slots[size_t(slot)], a.id);
    }
    // HD.UI.Ext.SpellScroll's HiHook 0x562ad0 (HD_SOD 0x0103a6d0): both of the slot's widgets show the scroll's spell,
    // the frame under a held artifact that fits too.
    if (HdScrolls())
        for (IconWidget* icon : {slotBacks[size_t(slot)], slots[size_t(slot)]}) {
            HdHideSpellScroll(icon);
            if (a.id == kHdSpellScroll) HdShowSpellScroll(icon, a.extra);
        }
    if (a.id == kNone) {
        const auto& names = world.db->artifactSlots;
        if (size_t(slot) >= names.size()) {
            world.Refuse(__LINE__);
            return;
        }
        slots[size_t(slot)]->SetHelpText(names[size_t(slot)].name.c_str(), nullptr, true);
    }
}

void SacrificeWindow::UpdateAllSlots() {
    const int count = world.game->mapKind >= 2 ? 19 : 18;
    for (int slot = 0; slot < count; ++slot) UpdateSlot(slot);
}

void SacrificeWindow::UpdateBackpack(bool hdKnown) {
    const HeroState& h = Hero();
    for (size_t i = 0; i < backpack.size(); ++i)
        UpdateArtifactWidget(world, backpack[i], h.backpack[i].id, &h.backpack[i].extra, hdKnown);
    const bool scroll = game::LastBackpackIndex(h) + 1 > int32_t(backpack.size());
    leftBackpack->Enable(scroll);
    rightBackpack->Enable(scroll);
}

void SacrificeWindow::UpdateArtifactOffering(int slot) {
    UpdateOffering(world, offeringIcons[size_t(slot)], offeringValues[size_t(slot)], offerings[size_t(slot)]);
}

void SacrificeWindow::SetArtifactMode() {
    for (Widget* w : creatureWidgets) Hide(w);
    for (Widget* w : artifactWidgets) Show(w);
    holding.id = kNone;
    UpdateAllSlots();
    for (size_t i = 0; i < offeringIcons.size(); ++i) UpdateArtifactOffering(int(i));
    UpdateBackpack();
    UpdateOffering(world, currentArtifact, currentArtifactValue, holding);
    sacrificingArtifacts = true;
    const HeroState& h = Hero();
    // Inlined here: hero::getNumberInBackpack GOG 0x4d90c0 (with 1: the signed count byte, int8_t(backpackCount)).
    emptyBackpack->Enable(int8_t(h.backpackCount) > 0);
    sacrificeButton->Enable(false);
    sacrificeButton->SetHelpText(Help(world, kHelpSacrificeArtifacts, false), nullptr, true);
    // not called: hero::getEquippedArtifacts GOG 0x4d9070 (1) - always 0 (its `!countWarMachines` term fails for
    // every slot), so `|| getEquippedArtifacts(1) > 0` adds nothing.
    allArtifactsButton->Enable(int8_t(h.backpackCount) > 0);
    creaturesButton->Enable(canSacrificeCreatures);
    UpdateExperience();
}

void SacrificeWindow::UpdateCreatureOffering(CreatureOffering& c) {
    const HeroState& h = Hero();
    int creature = kNone, available = 0;
    if (c.group < 0) {
        c.amount = 0;
    } else {
        creature = h.armyTypes[c.group];
        available = h.armyCounts[c.group];
    }
    if (creature == kNone) {
        SetVisible(c.icon, false);
        SetVisible(c.countText, false);
        SetVisible(c.selection, false);
        SetVisible(c.experienceText, false);
    } else {
        const std::optional<double> f = ExperienceFactor(world, h);
        if (!f) world.Refuse(__LINE__);
        const int32_t total =
            OfferingExperience(int32_t(uint32_t(SacrificeValue(world, creature)) * uint32_t(c.amount)), f.value_or(1.0));
        c.icon->SetIconFrame(creature + kCreatureIconFrame0);
        SetVisible(c.icon, true);
        c.countText->SetText(Commas(c.sourceFrame ? available : c.amount).c_str());
        SetVisible(c.countText, true);
        c.selection->SetIconFrame(creature + kCreatureIconFrame0);
        SetVisible(c.selection, c.amount > 0);
        // Inlined here: formatString GOG 0x50c600 (Format1's snprintf of the experience and the creature's help)
        const std::string text = Format1(world.General(kTextExperience), Commas(total).c_str());
        c.experienceText->SetText(text.c_str());
        SetVisible(c.experienceText, c.amount > 0);
    }
    if (!c.sourceFrame) return;
    if (creature == kNone) {
        c.sourceFrame->SetHelpText(nullptr, nullptr, true);
        c.offeringFrame->SetHelpText(nullptr, nullptr, true);
        return;
    }
    const std::string help = Format1(world.General(kTextCreature), ArmyName(world, creature, 0));
    c.sourceFrame->SetHelpText(help.c_str(), nullptr, true);
    c.offeringFrame->SetHelpText(help.c_str(), nullptr, true);
}

void SacrificeWindow::SetCreatureMode() {
    for (Widget* w : artifactWidgets) Hide(w);
    for (Widget* w : creatureWidgets) Show(w);
    for (int group = 0; group < 7; ++group) {
        CreatureOffering& c = creatures[size_t(group)];
        c.amount = 0;
        c.group = group;
        UpdateCreatureOffering(c);
        SetVisible(c.sourceFrame, false);
        SetVisible(c.offeringFrame, false);
    }
    current.group = -1;
    UpdateCreatureOffering(current);
    sacrificingArtifacts = false;
    maxCreaturesButton->Enable(false);
    slider->Enable(false);
    sacrificeButton->Enable(false);
    sacrificeButton->SetHelpText(Help(world, kHelpSacrificeCreatures, false), nullptr, true);
    SetVisible(creatureName, false);
    int total = 0;  // armyGroup::getCreatureTotal GOG 0x44ada0 (inlined: every stack's count)
    const HeroState& h = Hero();
    for (int k = 0; k < 7; ++k)
        if (h.armyTypes[k] != -1) total += h.armyCounts[k];
    allCreaturesButton->Enable(total > 1);
    artifactsButton->Enable(canSacrificeArtifacts);
    UpdateExperience();
}

void SacrificeWindow::PickUpArtifact(const HeroArtifact& a, int slot, bool newArtifact) {
    holding = Offering(a, slot);
    if (newArtifact) {
        totalExperience += holding.value;
        UpdateExperience();
    }
    UpdateOffering(world, currentArtifact, currentArtifactValue, holding);
    world.host->SetPointer(holding.id, 4);
    UpdateAllSlots();
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

void SacrificeWindow::PutDownArtifact(bool changeExperience) {
    if (changeExperience) {
        totalExperience -= holding.value;
        UpdateExperience();
    }
    holding.id = kNone;
    UpdateOffering(world, currentArtifact, currentArtifactValue, holding);
    world.host->SetPointer(0, 0);
    UpdateAllSlots();
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

void SacrificeWindow::ArtifactClick(int slot, bool right) {
    HeroState& h = Hero();
    const game::HeroTables& t = *world.heroTables;
    const HeroArtifact old = h.bodyArtifacts[slot];
    if (holding.id == kNone) {
        if (old.id == kNone) return;
        if (right) {
            ViewArtifact(world, old, right);
            return;
        }
        if (old.id == kSpellbook) {
            // host: HeroMagicTerrain - hero::getSpecialTerrain GOG 0x4e4fa0 (the hero's magic ground)
            RunSpellbook(world, hero, world.host->HeroMagicTerrain(hero));
            return;
        }
        if (old.id == kCatapult) {
            NormalDialogArgs a;
            a.text = world.General(kTextCannotSacrifice);
            world.host->NormalDialog(a);
            return;
        }
        if (!game::RemoveArtifact(h, slot, t)) world.Refuse(__LINE__);
        UpdateSlot(slot);
        PickUpArtifact(old, slot, true);
        return;
    }
    if (right) return;
    const std::optional<bool> can = adv::CanReplaceArtifactInSlot(h, holding.id, slot, t, world.HeroWorld());
    if (!can) world.Refuse(__LINE__);
    if (!can.value_or(false)) return;
    if (old.id != kNone && !game::RemoveArtifact(h, slot, t)) world.Refuse(__LINE__);
    game::EquipArtifact(h, HeroArtifact{holding.id, holding.extra}, slot, t, world.HeroWorld());
    UpdateSlot(slot);
    PutDownArtifact(true);
    if (old.id != kNone) PickUpArtifact(old, slot, true);
}

void SacrificeWindow::BackpackClick(int slot, bool right) {
    HeroState& h = Hero();
    const HeroArtifact old = h.backpack[slot];
    if (holding.id == kNone) {
        if (old.id == kNone) return;
        if (right) {
            ViewArtifact(world, old, right);
            return;
        }
        game::RemoveBackpackArtifact(h, int16_t(slot));
        UpdateBackpack();
        PickUpArtifact(old, kBackpackSource, true);
        return;
    }
    if (right) return;
    if (!PutInBackpack(h, HeroArtifact{holding.id, holding.extra}, slot)) {
        // Inlined here: hero::getBackpackError GOG 0x4e2ed0 (the full backpack's line, else the artifact's format)
        NormalDialogArgs a;  // hero::getBackpackError
        a.text = int8_t(h.backpackCount) >= game::kBackpackSize
                     ? std::string(world.General(kTextBackpackFull))
                     : Format1(world.General(kTextBackpackFormat), ArtifactName(world, holding.id));
        world.host->NormalDialog(a);
        return;
    }
    UpdateBackpack();
    // covers: type_sacrifice_window::updateSlot GOG 0x562840 via PutDownArtifact -> UpdateAllSlots -> UpdateSlot
    PutDownArtifact(true);
}

void SacrificeWindow::OfferingClick(int slot, bool right) {
    const ArtifactOffering old = offerings[size_t(slot)];
    if (holding.id == kNone) {
        if (old.id == kNone) return;
        if (right) {
            ViewArtifact(world, HeroArtifact{old.id, old.extra}, right);
            return;
        }
        offerings[size_t(slot)].id = kNone;
        UpdateArtifactOffering(slot);
        PickUpArtifact(HeroArtifact{old.id, old.extra}, old.source, false);
        return;
    }
    if (right) return;
    offerings[size_t(slot)] = holding;
    UpdateArtifactOffering(slot);
    // covers: type_sacrifice_window::updateSlot GOG 0x562840 via PutDownArtifact -> UpdateAllSlots -> UpdateSlot
    PutDownArtifact(false);
    if (old.id != kNone) PickUpArtifact(HeroArtifact{old.id, old.extra}, old.source, false);
}

bool SacrificeWindow::AddArtifact(const HeroArtifact& a, int source) {
    size_t i = 0;
    while (i < offerings.size() && offerings[i].id != kNone) ++i;
    if (i == offerings.size()) return false;
    offerings[i] = Offering(a, source);
    totalExperience += offerings[i].value;
    UpdateArtifactOffering(int(i));
    return true;
}

void SacrificeWindow::EmptyBackpack(bool hdKnown) {
    // ui only: normalDialog GOG 0x4f6570 - emptyBackpack's right-click help arm is EmptyBackpackClick's (RightHelp)
    HeroState& h = Hero();
    // Inlined here: hero::getNumberInBackpack GOG 0x4d90c0 (with 1: the signed count byte, int8_t(backpackCount)).
    while (int8_t(h.backpackCount) > 0) {
        HeroArtifact a;
        int i = 0;
        for (; i < kBackpackSlots; ++i) {
            a = h.backpack[i];
            if (a.id != kNone) break;
        }
        if (i == kBackpackSlots) {
            world.Refuse(__LINE__);  // a count without an artifact: the original offers the last entry read
            break;
        }
        if (!AddArtifact(a, kBackpackSource)) break;
        game::RemoveBackpackArtifact(h, int16_t(i));
    }
    UpdateBackpack(hdKnown);
}

void SacrificeWindow::ReturnArtifact(const ArtifactOffering& a) {
    HeroState& h = Hero();
    const game::HeroTables& t = *world.heroTables;
    const game::HeroWorld hw = world.HeroWorld();
    const HeroArtifact art{a.id, a.extra};
    if (a.source < kBackpackSource) {
        if (game::EquipArtifact(h, art, a.source, t, hw)) return;
        if (game::EquipArtifact(h, art, -1, t, hw)) return;
    }
    if (PutInBackpack(h, art, -1)) return;
    game::EquipArtifact(h, art, -1, t, hw);
}

void SacrificeWindow::Clear() {
    for (ArtifactOffering& o : offerings) {
        if (o.id == kNone) continue;
        ReturnArtifact(o);
        o.id = kNone;
    }
    if (holding.id != kNone) {
        ReturnArtifact(holding);
        holding.id = kNone;
    }
    totalExperience = 0;
}

void SacrificeWindow::Sacrifice() {
    HeroState& h = Hero();
    if (sacrificingArtifacts) {
        for (size_t i = 0; i < offerings.size(); ++i) {
            offerings[i].id = kNone;
            UpdateArtifactOffering(int(i));
        }
        if (holding.id != kNone) PutDownArtifact(false);
    } else {
        for (int group = 0; group < 7; ++group) {
            CreatureOffering& c = creatures[size_t(group)];
            h.armyCounts[group] -= c.amount;
            if (h.armyCounts[group] <= 0) {
                h.armyTypes[group] = -1;
                h.armyCounts[group] = 0;
                // Inlined here: armyGroup::dismiss GOG 0x44ab60
            }
            c.amount = 0;
            UpdateCreatureOffering(c);
            SetVisible(c.sourceFrame, false);
            SetVisible(c.offeringFrame, false);
        }
        current.group = -1;
        UpdateCreatureOffering(current);
        SetVisible(creatureName, false);
        int total = 0;
        for (int k = 0; k < 7; ++k)
            if (h.armyTypes[k] != -1) total += h.armyCounts[k];
        // Inlined here: armyGroup::getCreatureTotal GOG 0x44ada0
        allCreaturesButton->Enable(total > 1);
        slider->SetResolution(1);
        slider->SetState(0);
        slider->Enable(false);
        maxCreaturesButton->Enable(false);
    }
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    // host: giveExperience - hero::giveExperience GOG 0x4e33b0 (total, 1, 1): Visit::AltarOfSacrifice's callback.
    if (!giveExperience || !giveExperience(hero, totalExperience)) world.Refuse(__LINE__);
    totalExperience = 0;
    UpdateExperience();
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

void SacrificeWindow::SetCreatureSacrifice(int slot, int amount) {
    CreatureOffering& c = creatures[size_t(slot)];
    if (c.amount == amount) return;
    const HeroState& h = Hero();
    const int32_t value = SacrificeValue(world, h.armyTypes[slot]);
    const std::optional<double> f = ExperienceFactor(world, h);
    if (!f) world.Refuse(__LINE__);
    const int32_t before = OfferingExperience(int32_t(uint32_t(value) * uint32_t(c.amount)), f.value_or(1.0));
    totalExperience += OfferingExperience(int32_t(uint32_t(value) * uint32_t(amount)), f.value_or(1.0)) - before;
    c.amount = amount;
    UpdateCreatureOffering(c);
    if (current.group == slot) {
        current.amount = amount;
        UpdateCreatureOffering(current);
    }
}

int SacrificeWindow::MaxAmount(int slot) const {
    const HeroState& h = Hero();
    int amount = h.armyCounts[slot];
    if (amount <= 0) return 0;
    int other = 0;
    for (; other < 7; ++other)
        if (other != slot && creatures[size_t(other)].amount < h.armyCounts[other]) break;
    if (other == 7) --amount;
    return amount;
}

void SacrificeWindow::CreatureClick(int slot, bool right, bool leftPane) {
    const HeroState& h = Hero();
    if (right || slot == current.group || slot < 0) {
        if (slot < 0) slot = current.group;
        if (slot < 0) {
            if (right) {
                NormalDialogArgs a;
                a.text = world.General(kTextEmptyCreature);
                a.type = 4;
                world.host->NormalDialog(a);
            }
            return;
        }
        const int creature = h.armyTypes[slot];
        int amount = creatures[size_t(slot)].amount;
        if (leftPane) amount = h.armyCounts[slot] - amount;
        // host: ViewCreatureCentered - TQuickTownWindow::quickWindowWait GOG 0x530d30 (the right click's quick view)
        if (creature != kNone && amount > 0) world.host->ViewCreatureCentered(creature, 0x77, 0x20, !right, right);
        return;
    }
    if (current.group >= 0) {
        SetVisible(creatures[size_t(current.group)].offeringFrame, false);
        SetVisible(creatures[size_t(current.group)].sourceFrame, false);
    }
    current.group = slot;
    current.amount = creatures[size_t(slot)].amount;
    UpdateCreatureOffering(current);
    UpdateCreatureOffering(creatures[size_t(slot)]);
    if (h.armyTypes[slot] == kNone) {
        SetVisible(creatureName, false);
    } else {
        // Inlined here: formatString GOG 0x50c600 (Format1's snprintf)
        const std::string text = Format1(world.General(kTextCreatureName), ArmyName(world, h.armyTypes[slot], 0));
        creatureName->SetText(text.c_str());
        SetVisible(creatureName, true);
        SetVisible(creatures[size_t(slot)].offeringFrame, true);
        SetVisible(creatures[size_t(slot)].sourceFrame, true);
    }
    const int maximum = MaxAmount(slot);
    slider->SetResolution(maximum + 1);
    slider->SetState(current.amount);
    slider->Enable(maximum > 0);
    maxCreaturesButton->Enable(maximum > 0);
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

void SacrificeWindow::DoModal(bool fade) {
    if (canSacrificeArtifacts)
        SetArtifactMode();
    else
        SetCreatureMode();
    AdvPopup::DoModal(fade);
}

void SacrificeWindow::HandleWidgetHover(Widget* w) {
    const char* help = w->HelpText();
    rollover->SetText(help ? help : "");
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

int SacrificeWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    if (msg.id == kMsgMouseMove) return ui.wm->ConvertToHover(msg);
    return 0;
}

int SacrificeWindow::ExitDialog(Message& msg) {
    msg.id = kMsgWidget;
    ui.wm->dialogReturn = 0;
    msg.codeY = kEvEndDialog;
    msg.codeX = kEvEndDialog;
    if (holding.id != kNone) {
        ReturnArtifact(holding);
        holding.id = kNone;
    }
    return kForward;
}

void RunSacrifice(ScreenWorld& world, int hero, int curPlayer, SacrificeWindow::GiveExperience giveExperience) {
    const game::Doing doing(game::Did::kSacrifice, hero);
    SacrificeWindow window(world, hero, curPlayer, std::move(giveExperience));
    window.CenterWindow(-1, -1);
    window.DoModal(false);
}

}  // namespace h3::ui::screens
