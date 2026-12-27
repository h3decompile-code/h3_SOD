#include "h3/ui/screens/overview.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

#include "h3/map/player_record.h"
#include "h3/adv/economy.h"
#include "h3/adv/new_day.h"
#include "h3/adv/new_week.h"
#include "h3/game/hero_skills.h"
#include "h3/game/town_data.h"
#include "h3/game/town_past.h"
#include "h3/game/adventure_data.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/recruit_window.h"
#include "h3/ui/screens/spellbook.h"
#include "h3/ui/sprite.h"
#include "h3/mod/options.h"
#include "h3/ui/hd_spell_scroll.h"

namespace h3::ui::screens {

namespace {
using game::HeroArtifact;
using game::HeroState;
using game::TownState;
using namespace overview_ids;  // the object, town type and building ids (overview.h)
constexpr int kRows = 4, kRowSlots = 70, kRowStride = 200, kRowFirstId = 200;
constexpr int kNone = -1, kSpellbook = content::Raw(content::ArtifactId::Spellbook);
constexpr int kDialog = 1, kQuickDialog = 4;
constexpr int kTextRed = 7;  // font::HEADING
constexpr int kJustifyLeft = 0, kJustifyCenter = 1, kJustifyRight = 2;
using namespace hero_screen_ids;  // kCreatureIconFrame0
// kTownObject, kDungeon, kFortId .. kDwelling0UpgId, kGenerator1: overview_ids (overview.h), from
// h3/content/ids.h (the .cpp's line numbers are recorded by its refusals).
constexpr int kDwellingUpgradeStep = kDwelling0UpgId - kDwelling0Id;  // 7
constexpr int kLighthouseMine = 100;  // map::Mine::type of a lighthouse (the mines' list holds them)
constexpr int kLastResource = game::kResourceCount - 1;  // a mine type that counts as a resource (0..6)

// type_obscuring_object::getObscuredTown GOG 0x4d7490 (a hero's): valid, a town (98) under it with its entrance bit,
// and game::getTown of its data not null (-1 gives null).
bool ObscuredTown(const HeroState& h) {
    return h.isVisible && h.objectTypeUnder == kTownObject && h.objectBelowFlag && int32_t(h.objectBelowSetup) != -1;
}
// The ids of the rows' widgets (row id = 200 + 200 * row, plus these).
enum : int {
    kTownExit = 4, kTownGarrisonArmy0 = 5, kTownGarrisonArmy2nd0 = 12, kTownRecruit0 = 19, kTownRecruit2nd0 = 33,
    kTownAvailableLabel = 47, kTownVisitingLeft = 48, kTownVisitingRight = 50, kTownHall = 51, kTownCastle = 52,
    kTownGarrisonHero = 53, kTownVisitingArmy0 = 54, kTownVisitingArmy2nd0 = 61, kTownGoldIncome = 68,
    kTownGrowthIcon0 = 69, kTownGrowthText0 = 83, kTownBonusLabel = 97, kTownSummoningGrowthIcon = 99,
    kTownSummoningGrowthText = 100, kTownSummoningIcon = 101, kTownSummoningText = 102, kRowSlot = 2, kTownName = 3,
    kTownPortrait = 4, kHeroPortrait = 103, kHeroName = 186, kHeroArmy0 = 105, kHeroArmy2nd0 = 112,
    kHeroArtifact0 = 119, kHeroPage1 = 128, kHeroPage2 = 129, kHeroBackpack0 = 130, kHeroPage3 = 138,
    kHeroArtifactsLabel = 139, kHeroPrimaryText0 = 154, kHeroSkill0 = 158, kHeroPrimary0 = 182, kHeroLuck = 187,
    kHeroMorale = 188, kHeroLevel = 189, kHeroExperience = 190, kHeroMana = 191, kHeroManaText = 192,
    kHeroSpecialty = 193, kHeroBackpackLeft = 194, kHeroBackpackRight = 195
};
enum : int { kPageEquipped1 = 0, kPageEquipped2 = 1, kPageBackpack = 2 };
enum : int { kFlaggableHome = 0, kFlaggablePrevious = 1, kFlaggableNext = 2, kFlaggableEnd = 3 };
constexpr int kHelpFirst = 1001, kHelpSecondFirst = 1009;
// g_overviewHelpIds 0x640300: the adventure window's help entries of the two help bands.
constexpr int kOverviewHelpIds[8] = {19, 20, 21, 22, 23, 24, 18, 25};
constexpr int kAdventureHelpBlock = 4;  // Help.txt's gAdventureWindowHelp
// genrltxt.txt lines.
constexpr int kTextExperienceDetails = 3, kTextHeroRollover = 16, kTextSpellPointsDetails = 206,
              kTextDailyIncome = 256, kTextArtifacts = 259, kTextEquipped = 260, kTextMiscellaneous = 262,
              kTextBackpack = 263, kTextCreatureBonuses = 266, kTextCreaturesAvailable = 267,
              kTextGrowthPerWeek = 589;
constexpr int kArmyX[7] = {0, 36, 72, 108, 18, 54, 90};
constexpr int kArmyY[7] = {0, 0, 0, 0, 37, 37, 37};

bool Built(const TownState& t, int id, bool included) {
    return ((included ? t.builtIncluded : t.built) >> id) & 1;
}

std::string Sprintf(const char* format, ...) {
    char buf[768];
    va_list a;
    va_start(a, format);
    std::vsnprintf(buf, sizeof buf, format ? format : "", a);
    va_end(a);
    return buf;
}

std::string Name(const HeroState& h) { return game::HeroNameText(h); }

const char* OverviewText(const ScreenWorld& w, int line) { return TextLine(w.db->texts, game::TextFileId::Overview, line); }
const char* HeroScreenText(const ScreenWorld& w, int line) {
    return TextLine(w.db->texts, game::TextFileId::HeroScreen, line);
}

int Limit(int lo, int v, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// A drawn icon whose frame the DEF does not have: the original's CSpriteFrame::Draw reads past the frame table (a
// crash or garbage); refused.
void CheckFrame(const ScreenWorld& w, const IconWidget& icon) {
    if (icon.frame != -1 && (!icon.Shown() || !SpriteFrame(*icon.Shown(), icon.seqId, icon.frame))) w.Refuse(__LINE__);
}

// hero::getClassName (HeroClassName): the campaign override first, then akHeroClassTraits[class].m_name (+4) read
// unchecked. Class 18's +4 is the akHeroClassTraits reference cell (static .data): it points at class 0's m_townType,
// 0 (Castle), so the name is "" (QR-F-7). Classes 19..99 read ".PCX" of the portrait-name literals (0x5843502e, outside
// the image: unknown memory); the rows before the table are akHeroTraits records the HOTRAITS parser fills: refused.
std::string ClassName(const ScreenWorld& w, const HeroState& h) {
    constexpr int32_t kReferenceRow = 18;
    const bool overridden = h.id == 27 && w.game->campaign && w.game->bigCampaignIndex == 15;
    if (!overridden && h.heroClass == kReferenceRow) return "";
    if (!overridden && (h.heroClass < 0 || size_t(h.heroClass) >= w.heroTables->classes->size())) {
        w.Refuse(__LINE__);
        return "";
    }
    return HeroClassName(w, h);
}

// The overview object the slider's callback reaches (overviewSliderCallback works on the globals).
Overview* g_overview = nullptr;
const RegisterWindowGlobal kRegister_g_overview(&g_overview);

// overviewSliderCallback GOG 0x51fa20: the page's top follows the slider; the rows rebuilt and drawn.
void SliderCallback(int state, Window*) {
    if (!g_overview) return;
    g_overview->s.top[size_t(g_overview->s.type)] = state;
    g_overview->SetupDynamicStuff(true, false);
}

// The secondary skill's level text: g_secondarySkillLevels[level - 1] (0x6a7570) read unchecked at 0x5210fd (the signed
// save byte, movsx at 0x5210ee): the texts the image holds around the table (SkillLevelNameCell, QR-F-6); a zero cell
// prints "(null)"; the rest (heap objects, unmapped) refused.
std::string SkillLevelText(const ScreenWorld& w, int level) {
    const std::optional<const char*> cell = SkillLevelNameCell(w.db->texts, level);
    if (!cell) {
        w.Refuse(__LINE__);
        return "";
    }
    return *cell ? *cell : "(null)";
}
}  // namespace

// ---- TOverviewWindow ----

// TOverviewWindow::TOverviewWindow GOG 0x51fa40.
OverviewWindow::OverviewWindow(Overview& o) : AdvPopup(o.world, 0, 0, 800, 600, 0), overview(o) {
    // CAdvPopup::CAdvPopup 0x41b040 is AdvPopup's; bitmapBorder 0x4502d0, iconWidget 0x4ea720, textWidget 0x5bc280,
    // border 0x44ff10, button 0x455ef0 and slider 0x5960d0 are ours; the vectors' reserve / push_back (0x404140,
    // 0x54d120 and the item records' insert 0x5223f0) are std::vector; ResourceManager::del_Spr_from_Cache is empty
    // in the retail build; memError 0x4f42c0 (an allocation failure) cannot happen here. addFlaggableItem (inlined)
    // is AddFlaggableItem; game::getLocalPlayerGamePos 0x4cea20 the world's localPlayer.
    Ui& u = ui;
    hdLook = kHdOverview;  // HD_SOD 0x01012dd0
    mouseOutside = true;   // HD_SOD 0x01012f40 (WindowHandler)
    const bool hd = u.HdScreens();
    widgets.reserve(100);
    Own(std::make_unique<BitmapBorder>(u, 0, 0, width, height, 0, u.HdPicture("OvCast.pcx", "hd_ovcas.pcx"), kPictureBorder));
    Own(std::make_unique<BitmapBorder>(u, 22, 4, 702, 20, kTitleBar, "OvTitle.pcx", kPictureBorder));
    Own(std::make_unique<IconWidget>(u, 23, 25, 701, 113, 201, "OVSlot.def", 0, 0, false, 0, IconWidget::kPlain));
    Own(std::make_unique<IconWidget>(u, 23, 141, 701, 113, 401, "OVSlot.def", 1, 0, false, 0, IconWidget::kPlain));
    Own(std::make_unique<IconWidget>(u, 23, 257, 701, 113, 601, "OVSlot.def", 2, 0, false, 0, IconWidget::kPlain));
    Own(std::make_unique<IconWidget>(u, 23, 373, 701, 113, 801, "OVSlot.def", 3, 0, false, 0, IconWidget::kPlain));
    Own(std::make_unique<BitmapBorder>(u, 731, 45, 66, 398, kFlagBack, "FlagBack.pcx", kPictureBorder));
    for (int i = 0; i < 7; ++i) {
        Own(std::make_unique<IconWidget>(u, 739, i * 57 + 47, 50, 50, kFlaggable0 + i, "FlagPort.def", 0, 0, false, 0,
                                         IconWidget::kPlain));
        TextWidget* count = Own(std::make_unique<TextWidget>(u, 739, i * 57 + 81, 50, 16, "", "smalfont.fnt",
                                                             kColorPrimary, -1, kJustifyRight, 0, kTextKind));
        countWidgets.push_back(count);
    }
    for (int i = 0; i < 7; ++i)
        Own(std::make_unique<IconWidget>(u, 20 + 80 * i, 494, 68, 54, kMine0 + i, "OvMines.def", i, 0, false, 0,
                                         IconWidget::kPlain));
    for (int i = 0; i < 7; ++i)
        Own(std::make_unique<TextWidget>(u, 20 + 80 * i, 539, 68, 20, nullptr, "smalfont.fnt", kColorPrimary,
                                         kMineCount0 + i, kJustifyCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 590, 539, 126, 20, nullptr, "smalfont.fnt", kColorPrimary, kDailyIncome,
                                     kJustifyCenter, 0, kTextKind));
    Own(std::make_unique<Border>(u, 590, 505, 126, 57, kResourceTotal, 1));
    const int statusX = hd ? HdStatusLine::kX : 9, statusW = hd ? HdStatusLine::kOverviewW : 730;
    Own(std::make_unique<BitmapBorder>(u, statusX, hd ? HdStatusLine::kY : 555, statusW, 19, kStatusBar,
                                       u.HdPicture("TStatBar.pcx", "hd_tstat.pcx"), kPictureBorder));
    Own(std::make_unique<TextWidget>(u, statusX, hd ? HdStatusLine::kY : 556, statusW, hd ? HdStatusLine::kOverviewH : 18, nullptr, "smalfont.fnt", kColorPrimary, kStatusText,
                                     kJustifyCenter, 0, kTextKind));
    Own(std::make_unique<Button>(u, 733, 4, 61, 18, kHome, "OvButn4.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 733, 466, 61, 18, kEnd, "OvButn4.def", 2, 3, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 733, 24, 61, 18, kPrevious, "OvButn4.def", 4, 5, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 733, 446, 61, 18, kNext, "OvButn4.def", 6, 7, false, 0, kButtonStyle));
    slider = Own(std::make_unique<Slider>(u, 4, 4, 16, 482, kSlider, 2, &SliderCallback, Slider::kBrown, 4, false));
    Own(std::make_unique<Button>(u, 748, 493, 48, 32, kSelectHeroes, "OvButn1.def", 0, 1, false, 35, kButtonStyle));
    Own(std::make_unique<Button>(u, 748, 528, 48, 32, kSelectTowns, "OvButn6.def", 0, 1, false, 20, kButtonStyle));
    Button* exit = Own(std::make_unique<Button>(u, 748, 563, 48, 32, kExit, "OvButn1.def", 3, 4, true, 28, kButtonStyle));
    // wzx_HW's HiHook on this constructor (0x51ff00, handler 0x10004d20): Esc closes the window too.
    constexpr int kEscape = 1;
    if (mod::Current().hd.plus) exit->SetHotkey(kEscape);
    for (Widget* wd : widgets)
        if (wd) AddWidget(wd, -1);

    map::NewMapGame& g = *world.game;
    const int local = world.localPlayer;
    for (const map::Mine& m : g.map.map.objects.mines) {
        if (int8_t(m.owner) != local) continue;
        if (m.abandoned)
            AddFlaggableItem('U');
        else if (m.type == kLighthouseMine)
            AddFlaggableItem('R');
    }
    for (map::Dwelling& d : g.map.map.objects.dwellings) {
        if (int8_t(d.owner) != local) continue;
        // The original assigns the class here instead of comparing it (`m_genClass = CREATURE_GENERATOR_1`): every
        // owned dwelling becomes an object 17 and adds its subtype; the elemental conflux and golem factory arms
        // ('P', 'Q') are dead.
        if (!mod::Current().hd.kingdomDwellings) d.type = kGenerator1;  // HD (0x520da0, 0x520dc6): the class stays, 'P' / 'Q' live
        AddFlaggableItem(d.type == kGenerator4 ? d.subtype + 'P' : d.subtype);
    }
    const map::MapBody& body = g.map.map.body;
    for (const map::Garrison& gar : g.map.map.objects.garrisons) {
        if (int8_t(gar.owner) != local) continue;
        // NewfullMap::cell(x, y, z) (inlined): the garrison's subtype tells the two garrisons apart.
        const size_t cell = (size_t(gar.z) * size_t(body.size) + gar.y) * size_t(body.size) + gar.x;
        if (cell >= body.cells.size()) {
            world.Refuse(__LINE__);
            continue;
        }
        AddFlaggableItem(body.cells[cell].objectSubtype == 0 ? 'S' : 'T');
    }
    if (local < 0 || local >= map::kPlayerCount) {
        world.Refuse(__LINE__);
        return;
    }
    for (size_t i = 0; i < g.players[size_t(local)].shipyards.size(); ++i) AddFlaggableItem('W');
}

// TOverviewWindow::~TOverviewWindow GOG 0x520d90: the vector's widgets deleted (Window's destructor: the owned ones),
// then CAdvPopup::~CAdvPopup 0x41b120 (AdvPopup's).
OverviewWindow::~OverviewWindow() = default;

// addFlaggableItem (inlined into the constructor): the entry of the type counts one more; a new type is appended.
void OverviewWindow::AddFlaggableItem(int itemType) {
    int item = int(items.size());
    while (item--)
        if (items[size_t(item)].type == itemType) break;
    if (item < 0) {
        item = int(items.size());
        items.push_back({itemType, 0});
    }
    ++items[size_t(item)].count;
}

// TOverviewWindow::updateFlaggableIcon GOG 0x51e670: the strip's place i shows the entry flaggableTop + i or nothing.
void OverviewWindow::UpdateFlaggableIcon(int i) {
    // formatString 0x51e640 (inlined "%i") is snprintf here; textWidget::setText (virtual) and widget::hide / show
    // (header inlines: the active and drawn status) are ours.
    OverviewState& s = overview.s;
    Message msg;
    msg.id = kMsgWidget;
    msg.codeY = i + kFlaggable0;
    if (uint32_t(s.flaggableTop + i) >= items.size()) {
        msg.codeX = kCmdClearStatus;
        msg.extra = kStDrawn;
        BroadcastMessage(msg);
        countWidgets[size_t(i)]->SendMessage(kCmdClearStatus, kStActive | kStDrawn);
    } else {
        msg.codeX = kCmdSetStatus;
        msg.extra = kStDrawn;
        BroadcastMessage(msg);
        msg.codeX = kCmdSetIconFrame;
        msg.extra = items[size_t(s.flaggableTop + i)].type;
        BroadcastMessage(msg);
        if (const auto* icon = dynamic_cast<const IconWidget*>(GetWidget(msg.codeY))) CheckFrame(world, *icon);
        char buf[16];
        std::snprintf(buf, sizeof buf, "%i", items[size_t(s.flaggableTop + i)].count);
        // Inlined here: formatString GOG 0x50c600 ("%i": snprintf)
        countWidgets[size_t(i)]->SetText(buf);
        countWidgets[size_t(i)]->SendMessage(kCmdSetStatus, kStActive | kStDrawn);
    }
}

// TOverviewWindow::updateFlaggableIcons GOG 0x51e7c0.
void OverviewWindow::UpdateFlaggableIcons() {
    for (int i = 0; i < 7; ++i) UpdateFlaggableIcon(i);
    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
}

// TOverviewWindow::doFlaggableButtons GOG 0x51e7f0: the strip's paging (the size compares are unsigned).
void OverviewWindow::DoFlaggableButtons(int which) {
    int32_t& top = overview.s.flaggableTop;
    switch (which) {
    case kFlaggableHome: top = 0; break;
    case kFlaggablePrevious:
        if (top > 0) --top;
        break;
    case kFlaggableNext:
        if (uint32_t(top) < uint32_t(items.size() - 7)) ++top;
        break;
    case kFlaggableEnd:
        if (uint32_t(top) < uint32_t(items.size() - 7)) top = int32_t(items.size() - 7);
        break;
    }
    UpdateFlaggableIcons();
    ui.wm->UpdateScreen(731, 45, 66, 398);
}

// TOverviewWindow::doRollover GOG 0x520e30 (updateRollover expanded): the status line's text for the widget id.
void OverviewWindow::DoRollover(int codeY) {
    // type_artifact::getRolloverText GOG 0x4db350 is ArtifactRollover, hero::getClassName HeroClassName, getArmyName
    // 0x44a990 ArmyName (hero_screen.h); game::getHero / getTown and getLastBackpackIndex 0x5225d0 inlined.
    OverviewState& s = overview.s;
    std::string text;
    if (codeY >= 200 && codeY <= 999) {
        const int top = s.top[size_t(s.type)];
        const int slot = (codeY - 200) / 200;
        if (top + slot > s.itemCounts[size_t(s.type)]) return;
        codeY = (codeY - 200) % 200;
        const int index = top + slot;
        if (s.type == 0) {
            auto hero = [&]() -> HeroState* { return overview.RowHero(index); };
            if (codeY == kHeroPage1) {
                text = OverviewText(world, 13);
            } else if (codeY == kHeroPage2) {
                text = OverviewText(world, 14);
            } else if (codeY == kHeroPage3) {
                text = OverviewText(world, 15);
            } else if (codeY == kHeroPortrait || codeY == kHeroPortrait + 1) {
                if (HeroState* h = hero())
                    text = Sprintf(world.General(kTextHeroRollover), Name(*h).c_str(), ClassName(world, *h).c_str());
            } else if (codeY >= kHeroArmy0 && codeY < kHeroArmy0 + 2 * game::kArmySlotCount) {
                if (HeroState* h = hero())
                    text = Format1(HeroScreenText(world, 1),
                                   ArmyName(world, h->armyTypes[(codeY - kHeroArmy0) % game::kArmySlotCount], 2));
            } else if (codeY >= kHeroPrimary0 && codeY < kHeroPrimary0 + game::kPrimarySkillCount) {
                text = Format1(HeroScreenText(world, 1),
                               TextLine(world.db->texts, game::TextFileId::PrimaryStatNames, codeY - kHeroPrimary0));
            } else if (codeY == kHeroMorale) {
                if (HeroState* h = hero()) {
                    const int m = world.HeroMorale(*h);
                    text = HeroScreenText(world, m > 0 ? 3 : m == 0 ? 4 : 5);
                }
            } else if (codeY == kHeroLuck) {
                if (HeroState* h = hero()) {
                    const int l = world.HeroLuck(*h);
                    text = HeroScreenText(world, l > 0 ? 6 : l == 0 ? 7 : 8);
                }
            } else if (codeY == kHeroSpecialty) {
                text = HeroScreenText(world, 27);
            } else if (codeY == kHeroLevel) {
                text = HeroScreenText(world, 9);
            } else if (codeY == kHeroMana) {
                text = HeroScreenText(world, 22);
            } else if (codeY >= kHeroSkill0 && codeY < kHeroSkill0 + 8) {
                if (HeroState* h = hero()) {
                    const int nth = codeY - kHeroSkill0;
                    if (nth < h->secSkillCount) {
                        const int skill = game::NthSecondarySkill(*h, nth);
                        if (skill < 0 || size_t(skill) >= world.db->secondarySkills.size()) {
                            world.Refuse(__LINE__);
                        } else {
                            text = Sprintf(HeroScreenText(world, 21), SkillLevelText(world, h->secSkill[skill]).c_str(),
                                           world.db->secondarySkills[size_t(skill)].name.c_str());
                        }
                    } else if (world.gTextKnown) {
                        text = world.gText;  // g_text is left as it was
                    } else {
                        world.Refuse(__LINE__);
                    }
                }
            } else if (codeY >= kHeroArtifact0 && codeY < kHeroArtifact0 + 9) {
                if (HeroState* h = hero())
                    text = ArtifactRollover(world, h->bodyArtifacts[(codeY - kHeroArtifact0 + 9 * s.artifactPage[size_t(index)]) % 18]);
            } else if (codeY >= kHeroBackpack0 && codeY < kHeroBackpack0 + 8) {
                if (HeroState* h = hero()) {
                    const int last = overview.LastBackpackIndex(index) + 1;
                    if (last)
                        text = ArtifactRollover(world, h->backpack[(s.backpackStart[size_t(index)] + codeY - kHeroBackpack0) % last]);
                }
            }
        } else {
            auto town = [&]() -> TownState* { return overview.RowTown(index); };
            auto heroOf = [&](int id) -> HeroState* {
                if (id < 0 || id >= game::kHeroCount) {
                    world.Refuse(__LINE__);
                    return nullptr;
                }
                return &world.game->heroes[size_t(id)];
            };
            if (codeY == kTownVisitingLeft || codeY == kTownVisitingRight) {
                if (TownState* t = town())
                    if (t->visitingHero >= 0)
                        if (HeroState* h = heroOf(t->visitingHero))
                            text = Sprintf(world.General(kTextHeroRollover), Name(*h).c_str(), ClassName(world, *h).c_str());
            } else if (codeY == kTownGarrisonHero) {
                if (TownState* t = town())
                    if (t->garrisonHero >= 0)
                        if (HeroState* h = heroOf(t->garrisonHero))
                            text = Sprintf(world.General(kTextHeroRollover), Name(*h).c_str(), ClassName(world, *h).c_str());
            } else if (codeY >= kTownGarrisonArmy0 && codeY < kTownGarrisonArmy0 + 2 * game::kArmySlotCount) {
                if (TownState* t = town()) {
                    // town::getArmy: the garrison hero's army when there is one.
                    if (const std::optional<town::ArmyRef> army = town::TownArmy(*world.game, *t))
                        text = Format1(HeroScreenText(world, 1), ArmyName(world, army->types[(codeY - kTownGarrisonArmy0) % game::kArmySlotCount], 2));
                    else
                        world.Refuse(__LINE__);
                }
            } else if (codeY >= kTownVisitingArmy0 && codeY < kTownVisitingArmy0 + 2 * game::kArmySlotCount) {
                if (TownState* t = town())
                    if (t->visitingHero >= 0)
                        if (HeroState* h = heroOf(t->visitingHero))
                            text = Format1(HeroScreenText(world, 1),
                                           ArmyName(world, h->armyTypes[(codeY - kTownVisitingArmy0) % game::kArmySlotCount], 2));
            } else if (codeY >= kTownRecruit0 && codeY < kTownRecruit0 + 2 * game::kTownCreatureCount) {
                if (TownState* t = town()) {
                    const std::optional<int32_t> c =
                        game::TownCreatureAt(int8_t(t->type), (codeY - kTownRecruit0) % game::kTownCreatureCount);
                    if (c)
                        text = Format1(HeroScreenText(world, 1), ArmyName(world, *c, 1));
                    else
                        world.Refuse(__LINE__);  // g_dwellingType before the table (a negative type)
                }
            } else if (codeY >= kTownGrowthIcon0 && codeY < kTownGrowthIcon0 + 28) {
                if (TownState* t = town()) {
                    const std::optional<int32_t> c = game::TownCreatureAt(int8_t(t->type), (codeY - kTownGrowthIcon0) % 14);
                    if (c)
                        text = Format1(world.General(kTextGrowthPerWeek), ArmyName(world, *c, 1));
                    else
                        world.Refuse(__LINE__);  // g_dwellingType before the table (a negative type)
                }
            } else if (codeY == kTownSummoningGrowthIcon || codeY == kTownSummoningGrowthText) {
                if (TownState* t = town())
                    text = Format1(world.General(kTextGrowthPerWeek), ArmyName(world, t->portalCreature, 1));
            } else if (codeY == kTownSummoningIcon || codeY == kTownSummoningText) {
                if (TownState* t = town())
                    text = Format1(HeroScreenText(world, 1), ArmyName(world, t->portalCreature, 1));
            }
        }
    } else {
        switch (codeY) {
        case kSelectHeroes: text = OverviewText(world, 11); break;
        case kSelectTowns: text = OverviewText(world, 12); break;
        case kResourceTotal: text = world.General(kTextDailyIncome); break;
        default:
            if (codeY >= kMine0 && codeY < kMine0 + game::kResourceCount) {
                text = TextLine(world.db->texts, game::TextFileId::MineNames, codeY - kMine0);
            } else if (codeY >= kFlaggable0 && codeY < kFlaggable0 + 7) {
                const uint32_t item = uint32_t(s.flaggableTop + codeY - kFlaggable0);
                if (item < items.size()) {
                    const int itemType = items[item].type;
                    if (itemType < 80) {
                        if (itemType < 0)
                            world.Refuse(__LINE__);  // g_creatureGenerator1Types[type] before the table
                        else
                            text = ArmyName(world, game::kDwellingCreatures[itemType], 2);
                    } else {
                        switch (itemType) {
                        case 'R': text = BuildingName(world.db->texts, kCastleTown, kLighthouseId); break;  // g_specialBuildingNames[0][0]
                        case 'P': text = "Elementals"; break;
                        case 'Q': text = "Golems"; break;
                        case 'S':
                        case 'T': text = TextLine(world.db->texts, game::TextFileId::AdvObjNames, kGarrisonObject); break;
                        case 'U': text = TextLine(world.db->texts, game::TextFileId::MineNames, 7); break;
                        case 'W': text = BuildingName(world.db->texts, 0, 20); break;  // g_specialBuildingNames[0][3]
                        default: break;
                        }
                    }
                }
            } else if (codeY >= kHelpFirst && codeY < kHelpFirst + 8) {
                text = HelpText(world.db->texts, kAdventureHelpBlock, kOverviewHelpIds[codeY - kHelpFirst], false);
            } else if (codeY >= kHelpSecondFirst && codeY < kHelpSecondFirst + 7) {
                text = HelpText(world.db->texts, kAdventureHelpBlock, kOverviewHelpIds[codeY - kHelpSecondFirst], false);
            }
            break;
        }
    }
    world.G(text);
    // updateRollover (inlined): the status line's text, drawn.
    Message msg;
    msg.id = kMsgWidget;
    msg.codeX = kCmdSetText;
    msg.codeY = kStatusText;
    msg.text = world.gText.c_str();
    BroadcastMessage(msg);
    DrawWindow(true, kStatusBar, kStatusText);
}

// TOverviewWindow::windowHandler GOG 0x521960.
int OverviewWindow::WindowHandler(Message& msg) {
    // CAdvPopup::windowHandler 0x41b1c0 is AdvPopup's; setHeroArtifactPage, clearButtons, incrementBackpackStart and
    // decrementBackpackStart are expanded (here: the arms and the Overview methods); getLastBackpackIndex inlined;
    // Inlined here: game::getHero 0x4317d0. windowManager::convertToHover is ours.
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    // Beside the window on a larger screen (HD_SOD 0x01012f40): the popup's part only, the status line keeps its text.
    if (msg.id == kMsgMouseMove &&
        (msg.mouseX < x || msg.mouseY < y || msg.mouseX >= x + width || msg.mouseY >= y + height))
        return result;
    OverviewState& s = overview.s;
    int res = 0;
    bool rightMouse = false;
    if (msg.id == kMsgWidget) {
        switch (msg.codeX) {
        case kEvRightSelect:
            rightMouse = true;
            [[fallthrough]];
        case kEvSelect:
            if (msg.qualifier & kModRight) rightMouse = true;
            res = overview.ProcessIconSelect(msg.codeY, rightMouse);
            break;
        case kEvDeselect: {
            const int id = msg.codeY;
            if (id == kSelectHeroes) {
                if (s.type != 0) overview.SetupNewOverviewType(0, true);
                ui.wm->UpdateScreen(0, 0, 800, 600);
            } else if (id == kSelectTowns) {
                if (s.type != 1) overview.SetupNewOverviewType(1, true);
                ui.wm->UpdateScreen(0, 0, 800, 600);
            } else if (id >= kRowFirstId && id < kRowFirstId + kRows * kRowStride) {
                const int row = (id - kRowFirstId) / kRowStride, code = (id - kRowFirstId) % kRowStride;
                if (code == kHeroPage1 || code == kHeroPage2) {
                    // setHeroArtifactPage (expanded).
                    if (s.type == 0) {
                        if (s.top[0] + row < 0 || s.top[0] + row >= 8) {
                            world.Refuse(__LINE__);  // a byte of the globals around the pages
                        } else {
                            s.artifactPage[size_t(s.top[0] + row)] = uint8_t(code == kHeroPage1 ? kPageEquipped1 : kPageEquipped2);
                            overview.SetupNewOverviewType(0, true);
                        }
                    }
                } else if (code == kHeroPage3) {
                    if (s.type == 0) {
                        if (s.top[0] + row < 0 || s.top[0] + row >= 8) {
                            world.Refuse(__LINE__);
                        } else if (s.artifactPage[size_t(s.top[0] + row)] != kPageBackpack) {
                            s.artifactPage[size_t(s.top[0] + row)] = kPageBackpack;
                            overview.SetupNewOverviewType(0, true);
                        }
                    }
                } else if (code == kHeroBackpackRight) {
                    if (s.type == 0) overview.IncrementBackpackStart(row);
                } else if (code == kHeroBackpackLeft) {
                    if (s.type == 0) overview.DecrementBackpackStart(row);
                }
            } else if (id == kHome) {
                // covers: TOverviewWindow::updateFlaggableIcons GOG 0x51e7c0 via DoFlaggableButtons -> UpdateFlaggableIcons (retail
                // inlines doFlaggableButtons at one of these arms)
                DoFlaggableButtons(kFlaggableHome);
            } else if (id == kPrevious) {
                DoFlaggableButtons(kFlaggablePrevious);
            } else if (id == kNext) {
                DoFlaggableButtons(kFlaggableNext);
            } else if (id == kEnd) {
                DoFlaggableButtons(kFlaggableEnd);
            } else if (id == kControl14) {
                res = 1;
                ui.wm->dialogReturn = msg.codeY;
            }
            break;
        }
        default: break;
        }
    }
    if (msg.id == kMsgMouseMove) {
        ui.wm->ConvertToHover(msg);
        if (ui.wm->lastHover == msg.codeY) return kConsume;
        ui.wm->lastHover = msg.codeY;
        DoRollover(msg.codeY);
        return kConsume;
    }
    if (msg.id == kMsgKeyDown) {
        int32_t& top = s.top[size_t(s.type)];
        const int count = s.itemCounts[size_t(s.type)];
        switch (msg.codeX) {
        case kKeyKp9:
            top -= 4;
            if (top < 0) top = 0;
            overview.SetupDynamicStuff(true, false);
            break;
        case kKeyKp3:
            top += 4;
            if (top > count - 4) top = count - 4;
            overview.SetupDynamicStuff(true, false);
            break;
        case kKeyKp7:
            top = 0;
            overview.SetupDynamicStuff(true, false);
            break;
        case kKeyKp1:
            top = count - 4;
            overview.SetupDynamicStuff(true, false);
            break;
        default: break;
        }
    }
    if (res == 1) {
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        return kForward;
    }
    return kConsume;
}

// ---- game:: ----

Overview::Overview(const OverviewWorld& ow)
    : w(ow), world(*ow.screens), s(*ow.state), texts_(40 * kRowSlots), icons_(40 * kRowSlots),
      bitmaps_(40 * kRowSlots), buttons_(40 * 2), textButtons_(40 * 3) {
    // game::overview's arrays (the window, TOverviewWindow::TOverviewWindow 0x51fa40, is made by Run).
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer, host-supplied; the rows' reads).
}

Overview::~Overview() {
    if (g_overview == this) g_overview = nullptr;
}

template <class T>
void Overview::Store(std::vector<std::unique_ptr<T>>& v, size_t slot, std::unique_ptr<T> widget) {
    // `array[slot] = new ...; addWidget(array[slot], -1)`: an overwritten pointer's widget stays in the window.
    if (v[slot]) leaked_.push_back(std::move(v[slot]));
    v[slot] = std::move(widget);
    window->AddWidget(v[slot].get(), -1);
}

template <class T>
void Overview::Clear(std::vector<std::unique_ptr<T>>& v, size_t slot) {
    if (!v[slot]) return;
    window->RemoveWidget(v[slot].get());
    v[slot].reset();
}

// g_overviewHeroIds[index] with the globals around it: [-2] is g_overviewFlaggableTop, [-1] g_lastDynamicType (-1,
// game::getHero's null: the original's crash), [8] an unknown dword. The rows past the roster's ends (the keys'
// paging below 0) are refused: their pages and backpack starts are other globals' bytes too.
game::HeroState* Overview::RowHero(int index) {
    const int32_t id = index >= 0 && index < 8 ? s.heroIds[size_t(index)] : -1;
    if (id < 0 || id >= game::kHeroCount) {
        world.Refuse(__LINE__);
        return nullptr;
    }
    return &world.game->heroes[size_t(id)];
}

// playerData::m_townIds[index] (signed bytes at +0x40): [-1] is the current town (+0x3f), [-2] the town count (+0x3e);
// past the 48 slots (a hacked town count) the record's next fields (map::PlayerTownAt); unknown memory is refused.
int Overview::HeroIndex(const HeroState* h) const { return int(h - &world.game->heroes[0]); }

int32_t Overview::TownId(int index) const {
    const int local = world.localPlayer;
    if (index == -1) return world.game->players[size_t(local)].currentTown;
    if (index == -2) return world.game->players[size_t(local)].townCount;
    const std::optional<int8_t> id = map::PlayerTownAt(world.game->playerTowns[size_t(local)].towns, local, index);
    if (!id) {
        world.Refuse(__LINE__);
        return -1;
    }
    return *id;
}

game::TownState* Overview::RowTown(int index) {
    const int32_t id = TownId(index);
    if (id < 0 || size_t(id) >= world.game->towns.size()) {
        world.Refuse(__LINE__);  // game::getTown(-1) is null (the original crashes), a town past the vector
        return nullptr;
    }
    return &world.game->towns[size_t(id)];
}

// getLastBackpackIndex GOG 0x5225d0 (heroNumber): 0 past the local player's heroes, else the hero's last backpack
// entry (hero::getLastBackpackIndex 0x4dbd90; game::getLocalPlayer 0x4ce9b0 the world's localPlayer).
int32_t Overview::LastBackpackIndex(int heroNumber) const {
    const map::PlayerState& p = world.game->players[size_t(world.localPlayer)];
    if (heroNumber >= p.heroCount) return 0;
    // m_heroes[heroNumber] unchecked: past 8 the record's next fields (map::PlayerHeroAt).
    const std::optional<int32_t> id = map::PlayerHeroAt(p.heroes, world.localPlayer, heroNumber);
    if (!id || *id < 0 || *id >= game::kHeroCount) {
        world.Refuse(__LINE__);
        return 0;
    }
    return game::LastBackpackIndex(world.game->heroes[size_t(*id)]);
}

// updateBackpack GOG 0x522470 (slot): the row's eight backpack icons from the hero's start, drawn.
void Overview::UpdateBackpack(int slot) {
    const int slotOff = slot * kRowStride + kRowFirstId;
    const int heroNumber = s.top[size_t(s.type)] + slot;
    HeroState* h = RowHero(heroNumber);
    if (!h) return;
    const int last = game::LastBackpackIndex(*h) + 1;
    Message msg;
    msg.id = kMsgWidget;
    msg.codeX = kCmdSetIconFrame;
    for (int i = 0; i < 8 && i < last; ++i) {
        msg.codeY = i + slotOff + kHeroBackpack0;
        const HeroArtifact a = h->backpack[(s.backpackStart[size_t(heroNumber)] + i) % last];
        msg.extra = a.id;
        // HD.UI.Ext.SpellScroll's LoHook 0x5229ff (HD_SOD 0x0103a9a0): a scroll's icon shows its spell, any other
        // artifact.def; the frame goes by the same message.
        if (mod::Current().hd.spellScroll)
            if (auto* icon = dynamic_cast<IconWidget*>(window->GetWidget(msg.codeY))) {
                HdHideSpellScroll(icon);
                if (a.id == kHdSpellScroll) HdShowSpellScroll(icon, a.extra), msg.extra = a.extra;
            }
        window->BroadcastMessage(msg);
        if (a.id == kNone)
            window->WidgetClearStatus(i + slotOff + kHeroBackpack0, kStDrawn);
        else
            window->WidgetSetStatus(i + slotOff + kHeroBackpack0, kStDrawn);
    }
    window->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    window->DrawWindow(false, slotOff + kHeroBackpack0, slotOff + kHeroBackpack0 + 7);
    world.ui->wm->UpdateScreen(293, slot * 116 + 91, 428, 46);
}

// incrementBackpackStart (expanded into the handler): with more than eight entries the row's start moves on by one.
void Overview::IncrementBackpackStart(int slot) {
    const int heroNumber = s.top[size_t(s.type)] + slot;
    const int last = LastBackpackIndex(heroNumber) + 1;
    if (last > 8) {
        s.backpackStart[size_t(heroNumber)] = uint8_t((s.backpackStart[size_t(heroNumber)] + 1) % last);
        UpdateBackpack(slot);
    }
}

// decrementBackpackStart (expanded): the same backwards, modulo the last index itself (not the count: the original's).
void Overview::DecrementBackpackStart(int slot) {
    const int heroNumber = s.top[size_t(s.type)] + slot;
    const int last = LastBackpackIndex(heroNumber);
    if (last > 8) {
        s.backpackStart[size_t(heroNumber)] = uint8_t((s.backpackStart[size_t(heroNumber)] + last - 1) % last);
        UpdateBackpack(slot);
    }
}

// game::setupDynamicStuff GOG 0x51bd50 (update, forceUpdate): the rows' widgets deleted and made again for the page's
// four rows from its top. g_lastDynamicType / Top are never set after game::overview's -1: the early return never
// happens.
void Overview::SetupDynamicStuff(bool update, bool forceUpdate) {
    // windowManager::updateScreen 0x602bd0, heroWindow::drawWindow 0x5ff020, heroWindow::addWidget / removeWidget and
    // the widgets' constructors (iconWidget 0x4ea720, textWidget 0x5bc280, bitmapBorder 0x4502d0, button 0x455ef0,
    // textButton::textButton 0x456a50) are ours.
    if (!forceUpdate && s.type == s.lastDynamicType && s.lastDynamicType >= 0 && s.lastDynamicType < 2 &&
        s.top[size_t(s.lastDynamicType)] == s.lastDynamicTop)
        return;
    world.Unknown();  // g_text: the rows' texts go through it
    for (int row = 0; row < kRows; ++row) {
        for (int item = 0; item < kRowSlots; ++item) {
            const size_t slot = size_t(row * kRowSlots + item);
            Clear(texts_, slot);
            Clear(icons_, slot);
            Clear(bitmaps_, slot);
        }
        for (int item = 0; item < 2; ++item) Clear(buttons_, size_t(row * 2 + item));
        for (int item = 0; item < 3; ++item) Clear(textButtons_, size_t(row * 3 + item));
    }
    for (int row = 0; row < kRows; ++row) {
        const int rowId = row * kRowStride + kRowFirstId;
        if (s.top[size_t(s.type)] + row >= s.itemCounts[size_t(s.type)]) break;
        if (!(s.type == 1 ? TownRow(row, rowId) : HeroRow(row, rowId))) break;
    }
    if (update) {
        window->DrawWindow(false, 110, 999);
        world.ui->wm->UpdateScreen(0, 0, 800, 600);
    }
}

// A town's row of setupDynamicStuff. false: not reproduced (refused).
bool Overview::TownRow(int row, int rowId) {
    const ScreenWorld::OwnRefusals own(world);
    // town::getPortraitFrame 0x5bd700, town::isCapitol, town::hasBuilding, town::getGoldIncome 0x5bfa00
    // (adv::GoldIncome), town::getArmy 0x5c1460 (town::TownArmy), town::getGrowthRate 0x5bfb60 (adv::GrowthRate),
    // town::setSummoningGenerator 0x5c0e60 (adv::SetSummoningGenerator) and game::getHero / getTown (inlined) are the
    // ported ones; the widgets' constructors ours.
    Ui& u = *world.ui;
    TownState* tp = RowTown(s.top[size_t(s.type)] + row);
    if (!tp) return false;
    TownState& t = *tp;
    // QR-F-5: the type is the signed byte. 9..127 read the type tables' .data past their rows (game::TownCreatureAt,
    // adv::GrowthRate, adv::GoldIncome); the portrait's frame (type * 2, + 18 without a fort) exists for 9..17 with a
    // fort and for -9..-1 without one (CheckFrame refuses the others); a negative type's dwelling or silo reads the
    // run-time globals before the tables (refused there).
    const int y = row * 116;
    const size_t base = size_t(row * kRowSlots);
    size_t curBitmap = 0, curText = 0;
    auto icon = [&](int x, int iy, int iw, int ih, int id, const char* def, int frame) {
        Store(icons_, base + curBitmap, std::make_unique<IconWidget>(u, x, iy, iw, ih, id, def, frame, 0, false, 0,
                                                                      IconWidget::kPlain));
        CheckFrame(world, *icons_[base + curBitmap]);
    };
    auto text = [&](int x, int ty, int tw, int th, const std::string& str, const char* font, int color, int id,
                    int justify) {
        Store(texts_, base + curText, std::make_unique<TextWidget>(u, x, ty, tw, th, str.c_str(), font, color,
                                                                    id, uint32_t(justify), 0, kTextKind));
    };
    icon(22, y + 24, 701, 113, rowId + kRowSlot, "OVSlot.def", 6);
    ++curBitmap;
    text(96, y + 32, 132, 19, t.name, "smalfont.fnt", kColorPrimary, rowId + kTownName, kJustifyLeft);  // the image's (not centred)
    ++curText;
    const int frame = game::TownPortraitFrame(t, false);
    icon(27, y + 30, 58, 64, rowId + kTownPortrait, "itpt.def", frame);
    ++curBitmap;
    // The hall's frame: 1 town hall, 2 city hall, 3 capitol (homm3-decomp's source has the constants the other way
    // round; the image draws these).
    int lookup;
    if (Built(t, kTownHallId, false))
        lookup = 1;
    else if (Built(t, kCityHallId, false))
        lookup = 2;
    else if (Built(t, kCapitolId, false))  // town::isCapitol
        lookup = 3;
    else
        lookup = 0;
    icon(91, y + 55, 38, 38, rowId + kTownHall, "itmtl.def", lookup);
    ++curBitmap;
    if (Built(t, kFortId, false))
        lookup = 0;
    else if (Built(t, kCitadelId, false))
        lookup = 1;
    else if (Built(t, kCastleId, false))
        lookup = 2;
    else
        lookup = 3;
    icon(133, y + 55, 38, 38, rowId + kTownCastle, "itmcl.def", lookup);
    ++curBitmap;
    const std::optional<int32_t> income = adv::GoldIncome(t, true);
    if (!income) {
        world.Refuse(__LINE__);  // g_siloIncome before the table
        return false;
    }
    // sprintf("%d", the short getGoldIncome returns)
    text(180, y + 77, 62, 20, std::to_string(int(int16_t(*income))), "smalfont.fnt", kColorPrimary,
         rowId + kTownGoldIncome, kJustifyCenter);
    ++curText;
    auto heroAt = [&](int32_t id) -> HeroState* {
        if (id == -1) return nullptr;
        if (id < 0 || id >= game::kHeroCount) {
            world.Refuse(__LINE__);
            return nullptr;
        }
        return &world.game->heroes[size_t(id)];
    };
    auto portrait = [&](size_t slot, int x, int id, const HeroState& h) {
        Store(bitmaps_, base + slot,
              std::make_unique<BitmapBorder>(u, x, y + 30, 58, 64, id,
                                             world.Portrait(h.picture, true), kPictureBorder));
    };
    if (HeroState* g = heroAt(t.garrisonHero)) portrait(0, 265, rowId + kTownGarrisonHero, *g);
    if (world.refused) return false;
    const std::optional<town::ArmyRef> army = town::TownArmy(*world.game, t);
    if (!army) {
        world.Refuse(__LINE__);
        return false;
    }
    for (int item = 0; item < game::kArmySlotCount; ++item) {
        if (army->types[item] == -1 || army->counts[item] <= 0) continue;
        icon(kArmyX[item] + 336, kArmyY[item] + y + 27, 32, 32, rowId + item + kTownGarrisonArmy0, "cprsmall.def",
             army->types[item] + kCreatureIconFrame0);
        ++curBitmap;
        text(kArmyX[item] + 347, kArmyY[item] + y + 48, 20, 11, std::to_string(army->counts[item]), "tiny.fnt",
             kColorPrimary, rowId + item + kTownGarrisonArmy2nd0, kJustifyRight);
        ++curText;
    }
    if (HeroState* v = heroAt(t.visitingHero)) {
        portrait(1, 497, rowId + kTownVisitingLeft, *v);
        for (int item = 0; item < game::kArmySlotCount; ++item) {
            if (v->armyTypes[item] == -1 || v->armyCounts[item] <= 0) continue;
            icon(kArmyX[item] + 568, kArmyY[item] + y + 27, 32, 32, rowId + item + kTownVisitingArmy0, "cprsmall.def",
                 v->armyTypes[item] + kCreatureIconFrame0);
            ++curBitmap;
            text(kArmyX[item] + 571, kArmyY[item] + y + 48, 28, 11, std::to_string(v->armyCounts[item]), "tiny.fnt",
                 kColorPrimary, rowId + item + kTownVisitingArmy2nd0, kJustifyRight);
            ++curText;
        }
    }
    if (world.refused) return false;
    text(26, y + 102, 54, 32, world.General(kTextCreatureBonuses), "smalfont.fnt", kTextRed, rowId + kTownBonusLabel,
         kJustifyLeft);
    ++curText;
    text(373, y + 102, 56, 32, world.General(kTextCreaturesAvailable), "smalfont.fnt", kTextRed,
         rowId + kTownAvailableLabel, kJustifyLeft);
    ++curText;
    adv::GrowthWorld gw;
    gw.creatures = world.heroTables->creatures;
    gw.townConstants = world.townConstants;
    gw.tables = world.heroTables;
    gw.game = model::GameOf(*world.game);
    gw.body = &world.game->map.map.body;
    int offsetToMon = 0;
    for (int item = 0; item < game::kDwellingLevelCount; ++item) {
        if (!Built(t, kDwelling0Id + item, true)) continue;
        lookup = item;
        if (Built(t, kDwelling0UpgId + item, true)) lookup = item + kDwellingUpgradeStep;
        const std::optional<int32_t> creatureWord = game::TownCreatureAt(int8_t(t.type), lookup);
        if (!creatureWord) {
            world.Refuse(__LINE__);  // g_dwellingType before the table (a negative type)
            return false;
        }
        const int creature = *creatureWord;
        icon(offsetToMon * 37 + 78, y + 102, 32, 32, rowId + lookup + kTownGrowthIcon0, "cprsmall.def", creature + kCreatureIconFrame0);
        ++curBitmap;
        const std::optional<int16_t> growth = adv::GrowthRate(t, lookup, gw);
        if (!growth) {
            world.Refuse(__LINE__);
            return false;
        }
        text(offsetToMon * 37 + 81, y + 123, 28, 11, "+" + std::to_string(*growth), "tiny.fnt", kColorPrimary,
             rowId + lookup + kTownGrowthText0, kJustifyRight);
        ++curText;
        icon(offsetToMon * 37 + 431, y + 102, 32, 32, rowId + lookup + kTownRecruit0, "cprsmall.def", creature + kCreatureIconFrame0);
        ++curBitmap;
        text(offsetToMon * 37 + 434, y + 123, 28, 11, std::to_string(t.recruits[lookup]), "tiny.fnt", kColorPrimary,
             rowId + lookup + kTownRecruit2nd0, kJustifyRight);
        ++curText;
        ++offsetToMon;
    }
    if (t.type == kDungeon && Built(t, kPortalId, true)) {
        if (t.portalCreature == -1) {
            if (!w.recruit || !w.recruit->rng ||
                !adv::SetSummoningGenerator(t, world.game->map.map.objects.dwellings, *world.heroTables->creatures,
                                            *w.recruit->rng)) {
                world.Refuse(__LINE__);
                return false;
            }
        }
        if (t.portalCreature != -1) {
            icon(offsetToMon * 37 + 78, y + 102, 32, 32, rowId + kTownSummoningGrowthIcon, "cprsmall.def",
                 t.portalCreature + kCreatureIconFrame0);
            ++curBitmap;
            text(offsetToMon * 37 + 81, y + 123, 28, 11, "+0", "tiny.fnt", kColorPrimary, rowId + kTownSummoningGrowthText,
                 kJustifyRight);
            ++curText;
            icon(offsetToMon * 37 + 431, y + 102, 32, 32, rowId + kTownSummoningIcon, "cprsmall.def",
                 t.portalCreature + kCreatureIconFrame0);
            text(offsetToMon * 37 + 434, y + 123, 28, 11, std::to_string(t.portalCount), "tiny.fnt", kColorPrimary,
                 rowId + kTownSummoningText, kJustifyRight);
        }
    }
    return true;
}

// A hero's row of setupDynamicStuff. false: not reproduced (refused).
bool Overview::HeroRow(int row, int rowId) {
    // hero::getPrimarySkill 0x5bde40 (PrimarySkill), hero::getLuck / getMorale (the world's), hero::getMaxMana
    // 0x4d9840 (adv::MaxSpellPoints), hero::getNthSS 0x4e23a0, hero::getLastBackpackIndex 0x4dbd90 and game::getHero
    // (inlined) are the ported ones; the widgets' constructors ours.
    Ui& u = *world.ui;
    const int heroNumber = s.top[size_t(s.type)] + row;
    HeroState* hp = RowHero(heroNumber);
    if (!hp) return false;
    HeroState& h = *hp;
    const int y = row * 116;
    const size_t base = size_t(row * kRowSlots);
    size_t curBitmap = 0, curText = 0;
    auto icon = [&](int x, int iy, int iw, int ih, int id, const char* def, int frame) {
        Store(icons_, base + curBitmap, std::make_unique<IconWidget>(u, x, iy, iw, ih, id, def, frame, 0, false, 0,
                                                                      IconWidget::kPlain));
        CheckFrame(world, *icons_[base + curBitmap]);
        ++curBitmap;
    };
    auto text = [&](int x, int ty, int tw, int th, const std::string& str, const char* font, int id, int justify) {
        Store(texts_, base + curText, std::make_unique<TextWidget>(u, x, ty, tw, th, str.c_str(), font,
                                                                    kColorPrimary, id, uint32_t(justify), 0, kTextKind));
        ++curText;
    };
    const int page = s.artifactPage[size_t(heroNumber)];
    icon(22, y + 24, 701, 113, rowId + kRowSlot, "OVSlot.def", 4 + (page == kPageBackpack));
    text(97, y + 31, 185, 20, Name(h), "smalfont.fnt", rowId + kHeroName, kJustifyLeft);
    Store(bitmaps_, base + curBitmap,
          std::make_unique<BitmapBorder>(u, 27, y + 30, 58, 64, rowId + kHeroPortrait,
                                         world.Portrait(h.picture, true), kPictureBorder));
    ++curBitmap;
    for (int item = 0; item < 4; ++item) {
        text(item * 36 + 102, y + 82, 30, 20, std::to_string(PrimarySkill(h, item)), "smalfont.fnt",
             rowId + item + kHeroPrimaryText0, kJustifyCenter);
        icon(item * 36 + 100, y + 50, 32, 32, rowId + item + kHeroPrimary0, "pskil32.def", item);
    }
    const int luck = Limit(-3, world.HeroLuck(h), 3);
    icon(246, y + 52, 30, 20, rowId + kHeroLuck, "ILCK30.def", luck + 3);
    const int morale = Limit(-3, world.HeroMorale(h), 3);
    icon(246, y + 77, 30, 20, rowId + kHeroMorale, "IMRL30.def", morale + 3);
    int offsetToMon = 39;
    for (int item = 0; item < 7; ++item) {
        if (h.armyTypes[item] == -1 || h.armyCounts[item] <= 0) continue;
        icon(offsetToMon - 11, y + 101, 32, 32, rowId + item + kHeroArmy0, "cprsmall.def", h.armyTypes[item] + kCreatureIconFrame0);
        text(offsetToMon, y + 122, 20, 11, std::to_string(h.armyCounts[item]), "tiny.fnt", rowId + item + kHeroArmy2nd0,
             kJustifyRight);
        offsetToMon += 36;
    }
    icon(398, y + 30, 32, 32, rowId + kHeroSpecialty, "un32.def", h.id);
    icon(352, y + 29, 32, 32, rowId + kHeroLevel, "pskil32.def", 4);
    text(346, y + 49, 48, 20, h.experience < 10000 ? Sprintf("%d", h.experience) : Sprintf("%dk", h.experience / 1000),
         "tiny.fnt", rowId + kHeroExperience, kJustifyCenter);
    icon(302, y + 29, 32, 32, rowId + kHeroMana, "pskil32.def", 5);
    const std::optional<int32_t> maxMana = adv::MaxSpellPoints(h, *world.heroTables);
    if (!maxMana) {
        world.Refuse(__LINE__);
        return false;
    }
    text(294, y + 49, 48, 20, Sprintf("%d/%d", int(h.spellPoints), *maxMana), "tiny.fnt", rowId + kHeroManaText,
         kJustifyCenter);
    for (int item = 0; item < 8; ++item) {
        const int skill = game::NthSecondarySkill(h, item);
        if (skill == -1) continue;
        icon(item * 36 + 433, y + 29, 32, 32, rowId + item + kHeroSkill0, "secsk32.def", skill * 3 + h.secSkill[skill] + 2);
    }
    // An artifact's icon. HD.UI.Ext.SpellScroll's LoHooks 0x51e21a / 0x51e241 (the backpack) and 0x51e452 / 0x51e476
    // (the worn ones), HD_SOD 0x0103a9a0: a scroll's icon is made with def.SpScrArt and the spell's frame.
    auto artifactIcon = [&](int ax, int id, const HeroArtifact& a) {
        const bool scroll = a.id == kHdSpellScroll && mod::Current().hd.spellScroll;
        if (scroll) mod::NoteChange("spellScroll");
        icon(ax, y + 90, 44, 44, id, scroll ? kHdSpellScrollArt : "artifact.def", scroll ? a.extra : a.id);
    };
    text(294, y + 71, 93, 20, world.General(kTextArtifacts), "smalfont.fnt", rowId + kHeroArtifactsLabel, kJustifyCenter);
    if (page == kPageBackpack) {
        const int last = game::LastBackpackIndex(h) + 1;
        int x = 316;
        for (int item = 0; item < 8 && item < last; ++item) {
            const HeroArtifact a = h.backpack[(s.backpackStart[size_t(heroNumber)] + item) % last];
            artifactIcon(x, rowId + item + kHeroBackpack0, a);
            if (a.id == kNone) window->WidgetClearStatus(rowId + item + kHeroBackpack0, kStDrawn);
            x += 48;
        }
        // Stored at [row * 3] and [row * 3 + 1]; the clearing loops walk [row * 2 + i] (the original's). The left
        // arrow is hsbtns3.def, the right one hsbtns5.def (homm3-decomp has them the other way round).
        Store(buttons_, size_t(row * 3),
              std::make_unique<Button>(u, 291, y + 90, 22, 46, rowId + kHeroBackpackLeft, "hsbtns3.def", 0, 1, false, 0, kButtonStyle));
        Store(buttons_, size_t(row * 3 + 1),
              std::make_unique<Button>(u, 697, y + 90, 22, 46, rowId + kHeroBackpackRight, "hsbtns5.def", 0, 1, false, 0,
                                       kButtonStyle));
    } else {
        int x = 292;
        for (int item = 0; item < 9; ++item) {
            const HeroArtifact a = h.bodyArtifacts[(item + 9 * page) % 18];
            artifactIcon(x, rowId + item + kHeroArtifact0, a);
            if (a.id == kNone) window->BroadcastMessage(kMsgWidget, kCmdClearStatus, rowId + item + kHeroArtifact0, kStDrawn);
            x += 48;
        }
    }
    auto pageButton = [&](int slot, int x, int id, int line) {
        Store(textButtons_, size_t(row * 3 + slot),
              std::make_unique<TextButton>(u, x, y + 70, 108, 16, rowId + id, "OvButn3.def", world.General(line),
                                           "smalfont.fnt", 0, 1, false, 0, 2, kTextRed));
    };
    pageButton(0, 386, kHeroPage1, kTextEquipped);
    pageButton(1, 498, kHeroPage2, kTextMiscellaneous);
    pageButton(2, 610, kHeroPage3, kTextBackpack);
    switch (page) {
    case kPageEquipped1: window->BroadcastMessage(kMsgWidget, kCmdSetStatus, rowId + kHeroPage1, kStHighlighted); break;
    case kPageEquipped2: window->BroadcastMessage(kMsgWidget, kCmdSetStatus, rowId + kHeroPage2, kStHighlighted); break;
    case kPageBackpack: window->BroadcastMessage(kMsgWidget, kCmdSetStatus, rowId + kHeroPage3, kStHighlighted); break;
    default: break;
    }
    return true;
}

// game::setupNewOverviewType GOG 0x51e330 (type, update): the page, its top kept inside the list, the slider, the page
// buttons' states, the titles, the rows.
void Overview::SetupNewOverviewType(int type, bool update) {
    Ui& u = *world.ui;
    const map::PlayerState& p = world.game->players[size_t(world.localPlayer)];
    s.type = type;
    s.itemCount = s.type == 0 ? p.heroCount : p.townCount;
    int32_t& top = s.top[size_t(s.type)];
    if (top > s.itemCount - 4) top = s.itemCount - 4;
    if (top < 0) top = 0;
    if (s.itemCounts[size_t(s.type)] > 4) {
        window->slider->SetResolution(s.itemCounts[size_t(s.type)] - 3);
        window->slider->SetState(top);
    } else {
        window->slider->SetResolution(1);
    }
    window->BroadcastMessage(kMsgWidget, kCmdClearStatus, OverviewWindow::kSelectHeroes + (s.type != 1), kStDimmed);
    window->BroadcastMessage(kMsgWidget, kCmdSetStatus, OverviewWindow::kSelectHeroes + (s.type != 0), kStDimmed);
    static const int kTitleX[2][3] = {{28, 435, 459}, {28, 266, 499}};
    static const int kTitleW[2][3] = {{250, 287, 241}, {230, 213, 213}};
    for (auto& title : titles_)
        if (title) {
            window->RemoveWidget(title.get());
            title.reset();
        }
    const int titles = s.type == 0 ? 2 : 3, first = s.type == 0 ? 0 : 3;
    for (int title = 0; title < titles; ++title) {
        world.G(OverviewText(world, title + first));
        titles_[size_t(title)] = std::make_unique<TextWidget>(u, kTitleX[s.type][title], 3, kTitleW[s.type][title], 20,
                                                              world.gText.c_str(), "medfont.fnt", kColorPrimary,
                                                              title + 110, kJustifyCenter, 0, kTextKind);
        window->AddWidget(titles_[size_t(title)].get(), -1);
    }
    SetupDynamicStuff(false, false);
    if (update) window->DrawWindow(true, 100, 999);
}

// The artifact of a row's click (showArtifact, expanded twice): the spellbook's window, or the description box.
void Overview::ShowArtifact(HeroState& h, const HeroArtifact& a, bool rightMouse) {
    // TSpellbookWindow::TSpellbookWindow 0x59bdf0, heroWindow::doModal and ~TSpellbookWindow 0x59c8f0 are
    // RunSpellbook's; hero::getSpecialTerrain 0x4e4fa0 the host's; type_artifact::getDescription 0x4db3e0
    // ArtifactDescription.
    if (a.id == kSpellbook) {
        RunSpellbook(world, HeroIndex(&h), world.host->HeroMagicTerrain(HeroIndex(&h)));
        world.Unknown();
    } else if (a.id != kNone) {
        NormalDialogArgs d;
        d.text = ArtifactDescription(world, a);
        d.type = rightMouse ? kQuickDialog : kDialog;
        d.y = world.InfoBoxY();
        world.host->NormalDialog(d);
    }
}

// game::processIconSelect GOG 0x51ee50 (codeY, rightMouse): a row's or a fixed widget's click. 1: the dialog ends
// (a town's portrait: returnAction 2).
int Overview::ProcessIconSelect(int codeY, bool rightMouse) {
    // heroView 0x4e1800, game::viewArmy 0x4c6c50, game::showMoraleInfo 0x4f32a0 / showLuckInfo 0x4f3540 and
    // quickViewRecruit 0x551750 / 0x551780 are the host's; recruitUnit 0x551560 / 0x551350 with executive::doDialog
    // 0x4b0a10 RunTownRecruit / RunRecruit (recruit_window.h); normalDialog 0x4f6570 the host's; hero::getExperience
    // 0x4da690 (game::ExperienceForLevel), hero::getMaxMana, hero::getNthSS, armyGroup::getNumArmies 0x44acc0
    // (town::NumArmies), TResourceDisplay::update 0x558f20 and game::getHero / getTown (inlined) are the ported ones.
    // host: QuickViewRecruit — quickViewRecruit GOG 0x551750 (its right click on a dwelling)
    // host: RunTownRecruit — executive::doDialog GOG 0x4b0a10 (a dwelling's recruitUnit loop: RunTownRecruit's
    // ExecutiveDialog)
    const int type = s.type;
    auto dialog = [&](const std::string& text, int dtype) {
        NormalDialogArgs d;
        d.text = text;
        d.type = dtype;
        world.host->NormalDialog(d);
    };
    const int statType = rightMouse ? kQuickDialog : kDialog;
    auto redraw = [&] {
        SetupDynamicStuff(false, true);
        window->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        world.ui->wm->UpdateScreen(0, 0, 800, 600);
    };
    if (codeY >= 200 && codeY <= 999) {
        const int slot = (codeY - 200) / 200;
        const int selectedIndex = s.top[size_t(type)] + slot;
        if (selectedIndex > s.itemCounts[size_t(type)]) return 0;
        codeY = (codeY - 200) % 200;
        if (type == 0) {
            auto hero = [&]() -> HeroState* { return RowHero(selectedIndex); };
            if (codeY == kHeroPage1 || codeY == kHeroPage2 || codeY == kHeroPage3) {
                if (rightMouse) dialog(OverviewText(world, codeY == kHeroPage1 ? 8 : codeY == kHeroPage2 ? 9 : 10), kQuickDialog);
            } else if (codeY == kHeroPortrait || codeY == kHeroPortrait + 1) {
                if (HeroState* h = hero()) {
                    world.host->HeroView(HeroIndex(h), 1, 1, false);
                    world.Unknown();
                    redraw();
                }
            } else if (codeY >= kHeroArmy0 && codeY < kHeroArmy0 + 2 * game::kArmySlotCount) {
                if (HeroState* h = hero()) {
                    const int armySlot = (codeY - kHeroArmy0) % 7;
                    world.host->ViewArmyOf({h->armyTypes, h->armyCounts}, armySlot, HeroIndex(h), -1, 119, 20,
                                           town::NumArmies({h->armyTypes, h->armyCounts}) > 1, rightMouse);
                    world.Unknown();
                    if (!rightMouse) SetupDynamicStuff(true, true);
                }
            } else if (codeY >= kHeroSkill0 && codeY < kHeroSkill0 + 8) {
                if (HeroState* h = hero()) {
                    const int skill = game::NthSecondarySkill(*h, codeY - kHeroSkill0);
                    const int level = skill >= 0 ? h->secSkill[skill] : 0;
                    if (skill < 0 || size_t(skill) >= world.db->secondarySkills.size() || level < 1 || level > 3) {
                        world.Refuse(__LINE__);  // akSSkillTraits[-1] or a level name past the three
                    } else {
                        NormalDialogArgs d;
                        d.text = world.db->secondarySkills[size_t(skill)].description[level - 1];
                        d.type = statType;
                        d.res1 = 20;
                        d.extra1 = skill * 3 + level + 2;
                        world.host->NormalDialog(d);
                    }
                }
            } else if (codeY >= kHeroArtifact0 && codeY < kHeroArtifact0 + 9) {
                if (HeroState* h = hero()) {
                    const HeroArtifact a =
                        h->bodyArtifacts[(codeY - kHeroArtifact0 + 9 * s.artifactPage[size_t(selectedIndex)]) % 18];
                    ShowArtifact(*h, a, rightMouse);
                }
            } else if (codeY >= kHeroBackpack0 && codeY < kHeroBackpack0 + 8) {
                const int last = LastBackpackIndex(selectedIndex) + 1;
                if (last) {
                    if (HeroState* h = hero()) {
                        const HeroArtifact a =
                            h->backpack[(s.backpackStart[size_t(selectedIndex)] + codeY - kHeroBackpack0) % last];
                        ShowArtifact(*h, a, rightMouse);
                    }
                }
            } else if (codeY >= kHeroPrimary0 && codeY < kHeroPrimary0 + game::kPrimarySkillCount) {
                if (hero()) {
                    NormalDialogArgs d;
                    d.text = ArrayText(world.db->texts, 0, codeY - kHeroPrimary0);  // g_statDesc
                    d.type = statType;
                    world.host->NormalDialog(d);
                }
            } else if (codeY == kHeroMorale) {
                if (HeroState* h = hero()) {
                    world.host->MoraleInfo(HeroIndex(h), statType);
                    world.Unknown();
                }
            } else if (codeY == kHeroLuck) {
                if (HeroState* h = hero()) {
                    world.host->LuckInfo(HeroIndex(h), statType);
                    world.Unknown();
                }
            } else if (codeY == kHeroLevel) {
                if (HeroState* h = hero()) {
                    const std::optional<int32_t> next = game::ExperienceForLevel(h->level + 1, *world.levelConstants);
                    if (!next)
                        world.Refuse(__LINE__);
                    else
                        dialog(world.G(Sprintf(world.General(kTextExperienceDetails), int(h->level), *next, h->experience)),
                               statType);
                }
            } else if (codeY == kHeroMana) {
                if (HeroState* h = hero()) {
                    const std::optional<int32_t> maxMana = adv::MaxSpellPoints(*h, *world.heroTables);
                    if (!maxMana)
                        world.Refuse(__LINE__);
                    else
                        dialog(world.G(Sprintf(world.General(kTextSpellPointsDetails), Name(*h).c_str(),
                                               int(h->spellPoints), *maxMana)),
                               statType);
                }
            } else if (codeY == kHeroSpecialty) {
                if (HeroState* h = hero()) {
                    if (h->id < 0 || size_t(h->id) >= world.heroTables->specialties->size() ||
                        (*world.heroTables->specialties)[size_t(h->id)].pastTable)
                        world.Refuse(__LINE__);  // g_heroSpecificAbilities[id] past the table
                    else
                        dialog(world.G((*world.heroTables->specialties)[size_t(h->id)].description), statType);
                }
            }
        }
        if (type == 1) {
            auto town = [&]() -> TownState* { return RowTown(selectedIndex); };
            auto heroAt = [&](int32_t id) -> HeroState* {
                if (id < 0 || id >= game::kHeroCount) {
                    world.Refuse(__LINE__);
                    return nullptr;
                }
                return &world.game->heroes[size_t(id)];
            };
            // hero::getOccupiedTown: the town under the hero (ObscuredTown); its pointer is heroView's noDismiss.
            auto occupied = [&](const HeroState& h) { return ObscuredTown(h); };
            if (codeY == kTownExit) {
                const int32_t id = TownId(selectedIndex);
                s.returnAction = 2;
                s.returnExtra = id;
                return 1;
            }
            if (codeY == kTownVisitingLeft || codeY == kTownVisitingRight || codeY == kTownGarrisonHero) {
                if (TownState* t = town()) {
                    const int32_t id = codeY == kTownGarrisonHero ? t->garrisonHero : t->visitingHero;
                    if (id != -1) {
                        s.returnExtra = id;
                        if (HeroState* h = heroAt(id)) {
                            world.host->HeroView(id, occupied(*h) ? 1 : 0, 1, false);
                            world.Unknown();
                            redraw();
                        }
                    }
                }
            } else if (codeY >= kTownGarrisonArmy0 && codeY < kTownGarrisonArmy0 + 2 * game::kArmySlotCount) {
                if (TownState* t = town()) {
                    const int armySlot = (codeY - kTownGarrisonArmy0) % 7;
                    HeroState* garrison = t->garrisonHero == -1 ? nullptr : heroAt(t->garrisonHero);
                    // town::getArmy: the garrison hero's army, else the town's.
                    const std::optional<town::ArmyRef> army = town::TownArmy(*world.game, *t);
                    if (!army) {
                        world.Refuse(__LINE__);
                    } else {
                        world.host->ViewArmyOf(*army, armySlot, -1, int(t - world.game->towns.data()), 119, 20,
                                               !garrison || town::NumArmies({garrison->armyTypes, garrison->armyCounts}) > 1,
                                               rightMouse);
                        world.Unknown();
                        if (!rightMouse) SetupDynamicStuff(true, true);
                    }
                }
            } else if (codeY >= kTownVisitingArmy0 && codeY < kTownVisitingArmy0 + 2 * game::kArmySlotCount) {
                // viewArmy(the visitor's army, slot, hero NULL, the town, ...): no hero is passed.
                if (TownState* t = town()) {
                    HeroState* visitor = t->visitingHero == -1 ? nullptr : heroAt(t->visitingHero);
                    if (!visitor) {  // getHero(-1)->m_army: a read before the heroes
                        world.Refuse(__LINE__);
                        return 0;
                    }
                    world.host->ViewArmyOf({visitor->armyTypes, visitor->armyCounts}, (codeY - kTownVisitingArmy0) % game::kArmySlotCount, -1,
                                           int(t - world.game->towns.data()), 119, 20, true, rightMouse);
                    world.Unknown();
                    if (!rightMouse) SetupDynamicStuff(true, true);
                }
            } else if (codeY >= kTownRecruit0 && codeY < kTownRecruit0 + 2 * game::kTownCreatureCount) {
                if (TownState* t = town()) {
                    const int dwelling = (codeY - kTownRecruit0) % 14;
                    if (rightMouse) {
                        // quickViewRecruit(g_dwellingType[type][dwelling]) with the type a signed byte (MC-Q8-6): types
                        // 9..127 read the .data after the 9 rows (dwellingTypeRows); a negative type the run-time
                        // globals before the table (refused).
                        const int townType = int8_t(t->type);
                        const size_t row = size_t(townType) * game::kTownCreatureCount + size_t(dwelling);
                        int32_t creature;
                        if (townType >= 0 && townType < game::kTownTypeCount)
                            creature = game::kTownCreatures[size_t(townType)][size_t(dwelling)];
                        else if (townType >= 0 && w.dwellingTypeRows && row < w.dwellingTypeRows->size())
                            creature = (*w.dwellingTypeRows)[row];
                        else {
                            world.Refuse(__LINE__);
                            return 0;
                        }
                        world.host->QuickViewRecruit(creature, t->recruits[dwelling]);
                        world.Unknown();
                    } else {
                        if (!w.recruit || RunTownRecruit(world, *w.recruit, TownId(selectedIndex), dwelling, 0) < 0)
                            world.Refuse(__LINE__);
                        world.Unknown();
                        bank->Update(true, false);
                        SetupDynamicStuff(true, true);
                    }
                }
            } else if (codeY == kTownSummoningIcon || codeY == kTownSummoningText) {
                if (TownState* t = town()) {
                    if (rightMouse) {
                        world.host->QuickViewRecruit(t->portalCreature, t->portalCount);
                        world.Unknown();
                    } else {
                        bool none = false;
                        std::optional<town::RecruitUnit> unit;
                        // Inlined here: recruitUnit::recruitUnit GOG 0x551350 (the portal's unit: PortalRecruit's fields, g_timers[0] below)
                        if (w.recruit && t->portalCreature != -1) unit = town::PortalRecruit(*w.recruit, TownId(selectedIndex), none);
                        if (!unit) {
                            world.Refuse(__LINE__);
                        } else {
                            world.ui->timers[0] = world.ui->Time() + 100;  // the recruitUnit constructor's
                            RunRecruit(world, *unit, *w.recruit);
                        }
                        world.Unknown();
                        bank->Update(true, false);
                        SetupDynamicStuff(true, true);
                    }
                }
            }
        }
    } else {
        if (codeY == OverviewWindow::kSelectHeroes) {
            if (rightMouse) dialog(OverviewText(world, 6), kQuickDialog);
        } else if (codeY == OverviewWindow::kSelectTowns) {
            if (rightMouse) dialog(OverviewText(world, 7), kQuickDialog);
        } else if ((codeY >= kHelpFirst && codeY < kHelpFirst + 8) ||
                   (codeY >= kHelpSecondFirst && codeY < kHelpSecondFirst + 7)) {
            const int entry = codeY < kHelpSecondFirst ? kOverviewHelpIds[codeY - kHelpFirst]
                                                       : kOverviewHelpIds[codeY - kHelpSecondFirst];
            dialog(world.G(HelpText(world.db->texts, kAdventureHelpBlock, entry, true)), rightMouse ? kQuickDialog : kDialog);
        }
    }
    return 0;
}

// game::overview GOG 0x51e8d0.
void Overview::Run() {
    // windowManager::fadeScreen 0x602c50 is ours; mouseManager::setPointer 0x50cca0 the host's; setWinText 0x5ffa30
    // SetWinText (hero_screen.h); TResourceDisplay 0x558ba0 / update 0x558f20 / ~TResourceDisplay 0x558e80
    // ResourceDisplay; game::computeDailyGold 0x4c76f0 adv::ComputeDailyGold; heroWindow::doModal ours; the arrays'
    // operator new / delete std::vector; sprintf the strings'.
    Ui& u = *world.ui;
    map::NewMapGame& g = *world.game;
    const int local = world.localPlayer;
    s.returnAction = -1;
    s.returnExtra = -1;
    if (w.trimLoopingSounds) w.trimLoopingSounds(4);
    if (w.demobilizeCurrHero) w.demobilizeCurrHero();
    u.wm->FadeScreen(1, 4, true);
    s.lastDynamicType = -1;
    s.lastDynamicTop = -1;
    const map::PlayerState& player = g.players[size_t(local)];
    s.itemCounts[0] = 0;
    for (int slot = 0; slot < player.heroCount; ++slot) {
        if (slot >= 8) {
            // g_overviewHeroIds past its eight entries: the original writes the globals after it (0x69cc0c..). Not
            // reproduced (they are other screens' state); the read of the list itself would be map::PlayerHeroAt.
            world.Refuse(__LINE__);
            break;
        }
        s.heroIds[size_t(s.itemCounts[0])] = player.heroes[size_t(slot)];
        ++s.itemCounts[0];
    }
    s.itemCounts[1] = player.townCount;
    for (int i = 0; i < s.itemCounts[0]; ++i) s.backpackStart[size_t(i)] = 0, s.artifactPage[size_t(i)] = 0;
    world.host->SetPointer(0, 0);
    g_overview = this;
    window = std::make_unique<OverviewWindow>(*this);
    window->BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, 0, local);
    window->BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, OverviewWindow::kTitleBar, local);
    SetWinText(world, *window, 9);
    bank = std::make_unique<ResourceDisplay>(world, window.get(), true, ResourceDisplay::HdBar::kOverview);
    bank->Update(true, false);
    int8_t res[game::kResourceCount] = {};
    for (const map::Mine& m : g.map.map.objects.mines)
        if (int8_t(m.owner) == local && !m.abandoned && m.type <= kLastResource) ++res[m.type];
    for (int r = 0; r < game::kResourceCount; ++r) {
        Message msg;
        msg.id = kMsgWidget;
        msg.codeX = kCmdSetText;
        msg.text = world.G(std::to_string(res[r])).c_str();
        msg.codeY = r + OverviewWindow::kMineCount0;
        window->BroadcastMessage(msg);
    }
    s.flaggableTop = 0;
    window->UpdateFlaggableIcons();
    {
        adv::EconomyContext ec = adv::EconomyOf(g, world.heroTables->specialties);
        const std::optional<int32_t> gold = adv::ComputeDailyGold(local, true, ec);
        if (!gold) world.Refuse(__LINE__);
        Message msg;
        msg.id = kMsgWidget;
        msg.codeX = kCmdSetText;
        msg.codeY = OverviewWindow::kDailyIncome;
        msg.text = world.G(std::to_string(gold.value_or(0))).c_str();
        window->BroadcastMessage(msg);
    }
    SetupNewOverviewType(s.type, false);
    window->DoModal(true);
    u.wm->FadeScreen(1, 4, true);
    for (int row = 0; row < kRows; ++row) {
        for (int item = 0; item < kRowSlots; ++item) {
            const size_t slot = size_t(row * kRowSlots + item);
            texts_[slot].reset();
            icons_[slot].reset();
            bitmaps_[slot].reset();
        }
        for (int item = 0; item < 2; ++item) buttons_[size_t(row * 2 + item)].reset();
        for (int item = 0; item < 3; ++item) textButtons_[size_t(row * 3 + item)].reset();
    }
    for (auto& title : titles_) title.reset();
    window.reset();
    bank.reset();
    // What the original leaks (row 3's arrows, the overwritten pointers) goes after the window here.
    for (auto& b : buttons_) b.reset();
    leaked_.clear();
    g_overview = nullptr;
}

void RunOverview(const OverviewWorld& w) {
    Overview o(w);
    o.Run();
}

Window::Whose OverviewWindow::OriginalPlace(int& px, int& py) const {
    return ResourceDisplay::PlacesOf(ui, true, ResourceDisplay::HdBar::kOverview).ToOriginal(px, py);
}
void OverviewWindow::PlaceHere(int& px, int& py) const { ResourceDisplay::PlacesOf(ui, true, ResourceDisplay::HdBar::kOverview).ToHere(px, py); }

}  // namespace h3::ui::screens
