#include "h3/ui/combat/combat_window.h"
#include "h3/mod/options.h"
#include "h3/ui/hd_box.h"
#include "h3/ui/hd_pictures.h"
#include "h3/res/resources.h"
#include "h3/core/refusal.h"

#include <algorithm>
#include <cstdio>

#include "h3/adv/new_day.h"
#include "h3/combat/damage.h"
#include "h3/combat/human.h"
#include "h3/ui/screens/screen.h"

namespace h3::ui {

namespace {

constexpr int kColorWhite = 4, kColorChat = 13;
constexpr uint32_t kJustifyLeft = 0, kJustifyCenter = 1, kJustifyRight = 2, kJustifyBottom = 8;
constexpr int kIconPlain = 0x10;
constexpr int kHelpBlockCombatWindow = 7;  // Help.txt "Combat Window" (11 entries)
constexpr int kKeySpace = 0x39;            // the Defend and placement Wait buttons' hotkey (scan code)
// The creature portrait DEF (TwCrPort): creature t is frame t + 2 (0 and 1: the empty slot, the random one).
constexpr int32_t kPortraitFrameBias = 2;
constexpr int32_t kPrimarySkillCap = 99;   // hero::getPrimarySkill's ceiling
// genrltxt lines.
constexpr int kTextAttack = 381, kTextDefense = 382, kTextPower = 383, kTextKnowledge = 384, kTextMorale = 385,
              kTextLuck = 386, kTextDamage = 387, kTextSpellPoints = 388, kTextHealth = 390, kTextNoSpells = 675;

const char* Help(const CombatWindowWorld& w, int entry, bool rclick) {
    return w.texts ? screens::HelpText(*w.texts, kHelpBlockCombatWindow, entry, rclick) : "";
}
const char* General(const CombatWindowWorld& w, int line) {
    return w.texts ? screens::TextLine(*w.texts, game::TextFileId::General, line) : "";
}
std::string Label(const CombatWindowWorld& w, int line) { return std::string(General(w, line)) + ":"; }

void ForceUpdate(Widget* w) { w->SendMessage(kCmdSetStatus, kStUpdate); }

}  // namespace

// ---- The bottom bar ----

constexpr CombatBarLook kOriginalBar = {"cbar.pcx", "CoPlacbr.pcx", 5, 54, 105, 3, 156, 645, 696, 747, 214, 7, 624, 5, 24, false};
constexpr CombatBarLook kCosmeticBar = {"hd_cbar.pcx", "hd_copla.pcx", 4, 0x37, 0x6a, 4, 0x9d, 0x286, 0x2b9, 0x2ec, 0xd7, 6, 0x271, 4, 0x17, false};

CombatBarLook CombatBarLook::Of(const Ui& ui) {
    CombatBarLook l = kOriginalBar;
    if (!ui.hd) return l;
    const auto have = [&ui](const char* a, const char* b) { return res::HasPcx8(*ui.res, a) && res::HasPcx8(*ui.res, b); };
    const mod::Options::Hd& hd = mod::Current().hd;
    if (hd.cosmeticCombatBar && have(kCosmeticBar.control, kCosmeticBar.placement)) {
        l = kCosmeticBar;
        mod::NoteChange("HD.Fix.Cosmetic: the combat bar");
    }
    if (hd.bigCombatBar && Layout().TallHdWindows() && have("hd3_cbar.pcx", "hd3_copl.pcx")) {
        l.control = "hd3_cbar.pcx", l.placement = "hd3_copl.pcx";
        l.tall = true;
        mod::NoteChange("HD.UI.Ext.CombatMgr: the taller combat bar");
    }
    return l;
}

// type_combat_sub_window::type_combat_sub_window GOG 0x46b610
CombatBarSubWindow::CombatBarSubWindow(Ui& ui, CombatWindow& parent, const CombatBarLook& look, const char* backgroundName)
    : SubWindow(0, 556, 800, 44, &parent), ui_(ui), window_(parent) {
    const CombatWindowWorld& w = parent.world;
    auto* background = Add(std::make_unique<BitmapBorder>(ui, 0, 0, 800, 44, kCombatBackground, backgroundName, 0x800));
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (w.localPlayer, host-supplied).
    background->SetPlayerColors(w.panelPlayer >= 0 ? w.panelPlayer : w.localPlayer);
    // The hotkeys are scan codes: S, R, O, A, C, W, then D and Space.
    struct Spec {
        int x, id;
        const char* image;
        int help, hotkey;
    };
    const Spec buttons[] = {{look.surrenderX, kCombatSurrender, "icm001.def", 0, 0x1f}, {look.retreatX, kCombatRetreat, "icm002.def", 1, 0x13},
                            {look.optionsX, kCombatOptions, "icm003.def", 2, 0x18}, {look.autoX, kCombatAuto, "icm004.def", 3, 0x1e},
                            {look.spellX, kCombatSpell, "icm005.def", 6, 0x2e}, {look.waitX, kCombatWait, "icm006.def", 7, 0x11},
                            {look.defendX, kCombatDefend, "icm007.def", 8, 0x20}};
    for (const Spec& s : buttons) {
        auto* b = Add(std::make_unique<Button>(ui, s.x, look.buttonY, 48, 36, s.id, s.image, 0, 1, false, 0, 2));
        b->SetHelpText(Help(w, s.help, false), Help(w, s.help, true), true);
        b->SetHotkey(s.hotkey);
        if (s.id == kCombatDefend) b->SetHotkey(kKeySpace);
    }
    AddAll(0);
    if (w.bothHuman) parent.WidgetSetStatus(kCombatAuto, kStDimmedNoDraw);
}

// type_combat_sub_window::~type_combat_sub_window GOG 0x46bbb0; the bars' destructors are the base's: TCombatControlSubWindow GOG 0x46bed0, TCombatPlacementSubWindow GOG 0x46c210
CombatBarSubWindow::~CombatBarSubWindow() {
    for (auto& w : widgets_)
        if (w) parent->RemoveWidget(w.get());
}

void CombatBarSubWindow::AddAll(size_t from) {
    for (size_t i = from; i < widgets_.size(); ++i)
        if (widgets_[i]) AddWidget(widgets_[i].get(), -1);
}

void CombatBarSubWindow::DisableAllButtons() {
    for (int id : {kCombatSurrender, kCombatRetreat, kCombatOptions, kCombatAuto, kCombatSpell, kCombatWait, kCombatDefend})
        parent->WidgetSetStatus(id, kStDimmedNoDraw);
    parent->DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    ui_.wm->UpdateScreen(x, y, width, height);
}

// TCombatControlSubWindow::TCombatControlSubWindow GOG 0x46bc30
CombatControlSubWindow::CombatControlSubWindow(Ui& ui, CombatWindow& parent, const CombatBarLook& look)
    : CombatBarSubWindow(ui, parent, look, look.control) {
    const CombatWindowWorld& w = parent.world;
    const size_t first = widgets_.size();
    rollover = Add(std::make_unique<BitmapBackedTextWidget>(ui, look.logX, look.logY, 400, 32, "", "smalfont.fnt", "cRollovr.pcx",
                                                            kColorPrimary, kCombatRollover, kJustifyCenter, 8));
    rollover->SetHelpText(Help(w, 4, false), Help(w, 4, true), true);
    logUp = Add(std::make_unique<FuncButton>(ui, look.scrollX, look.scrollUpY, 18, 17, kCombatLogUp, "ComSlide.def", &CombatWindow::ScrollUp, 0, 1));
    logUp->SetHelpText(Help(w, 5, false), Help(w, 5, true), true);
    logUp->disabledFrame = 1;
    logUp->SetHotkey(kKeyKp8);
    logDown = Add(std::make_unique<FuncButton>(ui, look.scrollX, look.scrollDownY, 18, 17, kCombatLogDown, "ComSlide.def", &CombatWindow::ScrollDown,
                                               2, 3));
    logDown->SetHelpText(Help(w, 5, false), Help(w, 5, true), true);
    logDown->SetHotkey(kKeyKp2);
    logDown->disabledFrame = 3;
    AddAll(first);
    logUp->SendMessage(kCmdSetStatus, kStDimmed);
    logDown->SendMessage(kCmdSetStatus, kStDimmed);
}

void CombatControlSubWindow::SetRollover(const char* text) {
    rollover->SetText(text);
    rollover->SendMessage(kCmdDraw, 0);
    ForceUpdate(rollover);
}

// TCombatPlacementSubWindow::TCombatPlacementSubWindow GOG 0x46c050
CombatPlacementSubWindow::CombatPlacementSubWindow(Ui& ui, CombatWindow& parent, const CombatBarLook& look)
    : CombatBarSubWindow(ui, parent, look, look.placement) {
    const CombatWindowWorld& w = parent.world;
    const size_t first = widgets_.size();
    auto* wait = Add(std::make_unique<Button>(ui, 213, 4, 198, 36, kCombatPlacementWait, "ICM011.def", 0, 1, false,
                                              int(kKeySpace), 2));
    wait->SetHelpText(Help(w, 9, false), Help(w, 9, true), true);
    auto* done = Add(std::make_unique<Button>(ui, 419, 4, 198, 36, kCombatPlacementDone, "ICM012.def", 0, 1, false, 0x1c, 2));
    done->SetHelpText(Help(w, 10, false), Help(w, 10, true), true);
    AddAll(first);
}

void CombatPlacementSubWindow::DisableAllButtons() {
    parent->WidgetSetStatus(kCombatPlacementWait, kStDimmedNoDraw);
    parent->WidgetSetStatus(kCombatPlacementDone, kStDimmedNoDraw);
    CombatBarSubWindow::DisableAllButtons();
}

// ---- The info panels ----

std::optional<HeroPanelValues> HeroPanelValuesOf(const combat::Battle& b, int32_t side, const combat::CombatContext& c,
                                                 const combat::LuckMoraleWorld& w, const game::GameDatabase& db) {
    constexpr int32_t kCursedGround = combat::kSpecialCursedGround;  // COMBAT_SPELL_RESTRICTION_NO_CREATURE_SPELLS
    if (side < 0 || side > 1) return H3_REFUSED;
    const game::HeroState* h = b.field.heroes[size_t(side)];
    if (!h) return H3_REFUSED;
    const game::HeroState* other = b.field.heroes[size_t(1 - side)];
    const bool cursed = b.field.specialTerrain == kCursedGround;
    HeroPanelValues v;
    v.owner = h->owner;
    // akHeroTraits[portrait] past the table (QR1-T1, game::HeroPortraitAt): a 0 name faults in setImage's strcmp, a
    // name GetBitmap816 does not find draws default.pcx (smaller than the border: a read past its heap buffer), any
    // other value faults reading the name: refused.
    if (h->picture >= db.heroPortraits.size()) return H3_REFUSED;
    v.portrait = db.heroPortraits[h->picture].large;
    // Inlined here: hero::getPrimarySkill GOG 0x5bde40
    auto skill = [h](int i) {
        const int32_t s = h->primarySkill[i];
        return s > kPrimarySkillCap ? kPrimarySkillCap
               : s > 0              ? s
               : i >= Raw(content::PrimarySkill::SpellPower) ? 1 : 0;  // power and knowledge: at least 1
    };
    v.attack = skill(Raw(content::PrimarySkill::Attack));
    v.defense = skill(Raw(content::PrimarySkill::Defense));
    v.power = skill(Raw(content::PrimarySkill::SpellPower));
    v.knowledge = skill(Raw(content::PrimarySkill::Knowledge));
    const std::optional<int32_t> morale = combat::HeroMoraleBonus(*h, other, cursed, true, c, w);
    const std::optional<int32_t> luck = combat::HeroLuckBonus(*h, other, cursed, true, c, w);
    const std::optional<int32_t> maxMana = adv::MaxSpellPoints(*h, *c.tables);
    if (!morale || !luck || !maxMana) return H3_REFUSED;
    v.morale = *morale;
    v.luck = *luck;
    v.mana = h->spellPoints;
    v.maxMana = *maxMana;
    return v;
}

std::optional<CreaturePanelValues> CreaturePanelValuesOf(const combat::Battle& b, combat::StackRef r,
                                                         int32_t ownerPlayer, int32_t localPlayer,
                                                         const combat::CombatContext& c) {
    const combat::BattleStack& st = b.At(r);
    if (!c.creatures) return H3_REFUSED;
    // akCreatureTypeTraits[m_creatureType] unchecked (oor-battle): a type outside the table reads the exe's row (the
    // -596 stack: its attack and defense words are pointers into advmgr's DEF name tables); an unknown row: refused.
    const std::optional<combat::CreatureStats> traits = combat::CreatureStatsAt(c, st.type);
    if (!traits) return H3_REFUSED;
    CreaturePanelValues v;
    v.owner = ownerPlayer >= 0 ? ownerPlayer : localPlayer;
    v.type = st.type;
    const std::optional<bool> shoots = combat::CanShoot(b, r, combat::StackRef{}, c);
    if (!shoots) return H3_REFUSED;
    std::optional<int32_t> attack = combat::AdjustedAttack(st, nullptr, *shoots, c);
    if (!attack) return H3_REFUSED;
    if (*shoots) {
        const std::optional<int32_t> melee = combat::AdjustedAttack(st, nullptr, false, c);
        if (!melee) return H3_REFUSED;
        attack = std::max(*attack, *melee);
    }
    v.attack = *attack;
    v.defense = combat::AdjustedDefense(st, nullptr, true, c);
    v.baseAttack = traits->attack;
    v.baseDefense = traits->defence;
    v.damageLow = st.info.damageLow;
    v.damageHigh = st.info.damageHigh;
    v.hitPoints = st.info.hitPoints;
    v.morale = std::clamp(st.morale, -3, 3);
    v.luck = std::clamp(st.luck, -3, 3);
    v.count = st.previousCount == -1 ? st.count : st.previousCount;
    v.spells = st.spellQueue;
    for (const int32_t spell : v.spells)
        v.durations.push_back(spell >= 0 && spell < combat::kSpellSlots ? st.spellDuration[spell] : 0);
    return v;
}

namespace {
// The panels' widgets start hidden (not active, not drawn) and go into the parent window.
template <class Panel>
void AddHidden(Panel& p, std::vector<std::unique_ptr<Widget>>& widgets) {
    for (auto& w : widgets) {
        w->status = int16_t(w->status & ~(kStActive | kStDrawn));
        p.AddWidget(w.get(), -1);
    }
}
void ShowWidgets(std::vector<std::unique_ptr<Widget>>& widgets, bool on) {
    for (auto& w : widgets) {
        if (on)
            w->status = int16_t(w->status | kStActive | kStDrawn);
        else
            w->status = int16_t(w->status & ~(kStActive | kStDrawn));
    }
}
}  // namespace

namespace {
constexpr int kLeftPanelX = 1, kRightPanelX = 0x2d1;
constexpr int kBesideLeft = 5, kBesideRight = 0x2d7, kHdBorder = 4;  // HD's distances from the field and its border
// HD's place of a side panel on a larger screen (HD_SOD 0x01039510, 0x01039610): beside the field, as far as the screen
// reaches.
// SoD_SP's panels stand between them and the field (its LoHooks 0x46bec5, 0x46ca05 on the subwindows' constructors).
int BesideX(const Ui& ui, const SodSpPanelSet& panels, int x, int width) {
    if (!ui.hd) return x;
    const int margin = Layout().centerX;
    if (x == kLeftPanelX)
        return std::max(-(width + kBesideLeft), -margin) - (panels.quick ? SodSpPanels::kQuickRoom : 0);
    if (x == kRightPanelX)
        return std::min(width + kBesideRight, kScreenWidth - width + margin) + (panels.queue ? SodSpPanels::kQueueRoom : 0);
    return x;
}
bool RoomBeside(const Ui& ui, int width) { return ui.hd && width <= Layout().centerX; }
int HeroPanelY(const Ui& ui, int y, int width) { return RoomBeside(ui, width) ? std::max(-kHdBorder, -Layout().centerY) : y; }
int CreaturePanelY(const Ui& ui, int y, int width) {
    return RoomBeside(ui, width) ? std::min(y + kHdBorder, Layout().centerY + kScreenHeight) : y;
}
const PanelPlaces& PanelTexts() {
    const mod::Options& o = mod::Current();
    return o.russianPlaces && !o.superRus ? kPanelPlacesRus : kPanelPlaces[o.superRus];
}
}  // namespace

// TCombatHeroSubWindow::TCombatHeroSubWindow GOG 0x46c370
CombatHeroSubWindow::CombatHeroSubWindow(Ui& ui, const CombatWindowWorld& w, int x0, int y0, int width0, int height0,
                                         Window* parent0)
    : SubWindow(BesideX(ui, w.panels, x0, width0), HeroPanelY(ui, y0, width0), width0, height0, parent0), ui_(ui) {
    beside = ui.hd != nullptr;
    const PanelPlaces& p = PanelTexts();
    auto add = [&](std::unique_ptr<Widget> widget) {
        Widget* raw = widget.get();
        widgets_.push_back(std::move(widget));
        return raw;
    };
    // HD's own picture for the right panel (HD_SOD 0x01039610). HD compares the place inside the field with the middle of
    // the whole screen: wider than 1689 both panels share one picture, and showing the right one redraws the left one's
    // frame in the right hero's colours. As HD does it; it compares the place before SoD_SP moves the panel past its own.
    const int hdX = x - (x0 == kRightPanelX && w.panels.queue ? SodSpPanels::kQueueRoom : 0);
    const bool right = ui.hd && hdX + width / 2 > Layout().w / 2;
    const char* picture = right ? "CHrPo2.pcx" : "CHrPop.pcx";
    background_ = static_cast<BitmapBorder*>(add(std::make_unique<BitmapBorder>(ui, 0, 0, 78, 202, 0x834,
                                                                                  picture, 0x800)));
    portrait_ = static_cast<BitmapBorder*>(add(std::make_unique<BitmapBorder>(ui, 10, 6, 58, 64, 0x835, nullptr, 0x800)));
    auto text = [&](int y, int id, const char* t, int color, uint32_t justify) {
        return static_cast<TextWidget*>(
            add(std::make_unique<TextWidget>(ui, p.textX, y, p.textW, 12, t, "tiny.fnt", color, id, justify, 0, 8)));
    };
    text(75, 0x836, Label(w, kTextAttack).c_str(), kColorWhite, kJustifyLeft);
    attack_ = text(75, 0x837, nullptr, kColorWhite, kJustifyRight);
    text(87, 0x838, Label(w, kTextDefense).c_str(), kColorWhite, kJustifyLeft);
    defense_ = text(87, 0x839, nullptr, kColorWhite, kJustifyRight);
    text(99, 0x83a, Label(w, kTextPower).c_str(), kColorWhite, kJustifyLeft);
    power_ = text(99, 0x83b, nullptr, kColorWhite, kJustifyRight);
    text(111, 0x83c, Label(w, kTextKnowledge).c_str(), kColorWhite, kJustifyLeft);
    knowledge_ = text(111, 0x83d, nullptr, kColorWhite, kJustifyRight);
    text(131, 0x83e, Label(w, kTextMorale).c_str(), kColorPrimary, kJustifyLeft);
    morale_ = static_cast<IconWidget*>(add(std::make_unique<IconWidget>(ui, p.iconX, 131, 22, 12, 0x83f, "imrls.def", 0, 0, false, 0, kIconPlain)));
    text(143, 0x840, Label(w, kTextLuck).c_str(), kColorPrimary, kJustifyLeft);
    luck_ = static_cast<IconWidget*>(add(std::make_unique<IconWidget>(ui, p.iconX, 143, 22, 12, 0x841, "ilcks.def", 0, 0, false, 0, kIconPlain)));
    mana_ = static_cast<TextWidget*>(
        add(std::make_unique<TextWidget>(ui, 7, p.manaY, 64, p.manaH, nullptr, "tiny.fnt", kColorWhite, 0x842, 5, 0, 8)));
    AddHidden(*this, widgets_);
    world_ = &w;
}

CombatHeroSubWindow::~CombatHeroSubWindow() = default;

void CombatHeroSubWindow::TakeOut() {
    for (auto& w : widgets_) RemoveWidget(w.get());
}
void CombatCreatureSubWindow::TakeOut() {
    for (auto& w : widgets_) RemoveWidget(w.get());
}

// TCombatHeroSubWindow::update GOG 0x46cc10
void CombatHeroSubWindow::Update(const HeroPanelValues& v) {
    values = v;
    char buffer[64];
    background_->SetPlayerColors(v.owner);
    portrait_->SetImage(v.portrait.c_str());
    std::snprintf(buffer, sizeof buffer, "%d", v.attack);
    attack_->SetText(buffer);
    std::snprintf(buffer, sizeof buffer, "%d", v.defense);
    defense_->SetText(buffer);
    std::snprintf(buffer, sizeof buffer, "%d", v.power);
    power_->SetText(buffer);
    std::snprintf(buffer, sizeof buffer, "%d", v.knowledge);
    knowledge_->SetText(buffer);
    morale_->SetIconFrame(v.morale + 3);
    luck_->SetIconFrame(v.luck + 3);
    std::snprintf(buffer, sizeof buffer, "%s\n%d/%d", General(*world_, kTextSpellPoints), v.mana, v.maxMana);
    mana_->SetText(buffer);
}

// TCombatHeroSubWindow::show GOG 0x46cdf0
void CombatHeroSubWindow::Show() {
    if (shown) return;
    SaveBackground();
    ShowWidgets(widgets_, true);
    Draw(false, kAllWidgetsLow, kAllWidgetsHigh);
    UpdateScreen(width + 1, height);
    shown = true;
}

bool CombatWindowWorld::HeroInfoStays() const {
    return Layout().w > HdHeroInfo::kWiderThan && mod::Current().hd.alwaysHeroInfo && infoLevel && infoLevel() != 0;
}

bool HdHeroInfo::Refresh(int side, uint16_t manaNow, bool& shown, bool stays) {
    if (mana[side] != manaNow) shown = false;
    mana[side] = manaNow;
    return !shown && stays;
}

// TCombatHeroSubWindow::unShow GOG 0x46ce70
void CombatHeroSubWindow::UnShow() {
    if (world_->HeroInfoStays()) return;
    if (!shown) return;
    ShowWidgets(widgets_, false);
    RestoreBackground();
    shown = false;
}

// SoD_SP's duration texts: ids 0xbbb.., the yellow of the fonts' colour 4, in the icon's lower right corner.
constexpr int kFirstDuration = 0xbbb, kDurationColor = 4, kDurationJustify = 10;

// TCombatCreatureSubWindow::TCombatCreatureSubWindow GOG 0x46ceb0
CombatCreatureSubWindow::CombatCreatureSubWindow(Ui& ui, const CombatWindowWorld& w, int x0, int y0, int width0,
                                                 int height0, Window* parent0, int level)
    : SubWindow(BesideX(ui, w.panels, x0, width0), CreaturePanelY(ui, y0, width0), width0, height0, parent0), viewLevel(level), ui_(ui),
      world_(w) {
    beside = ui.hd != nullptr;
    const PanelPlaces& p = PanelTexts();
    auto add = [&](std::unique_ptr<Widget> widget) {
        Widget* raw = widget.get();
        widgets_.push_back(std::move(widget));
        return raw;
    };
    auto text = [&](int y, int id, const char* t, uint32_t justify) {
        return static_cast<TextWidget*>(
            add(std::make_unique<TextWidget>(ui, p.textX, y, p.textW, 12, t, "tiny.fnt", kColorWhite, id, justify, 0, 8)));
    };
    int spellY;
    if (level == 1) {
        background_ = static_cast<BitmapBorder*>(add(std::make_unique<BitmapBorder>(ui, 0, 0, 78, 288, 0x898, "CCrPop.pcx", 0x800)));
        icon_ = static_cast<IconWidget*>(add(std::make_unique<IconWidget>(ui, 10, 6, 58, 64, 0x899, "TwCrPort.def", 0, 0, false, 0, kIconPlain)));
        text(75, 0x89a, Label(w, kTextAttack).c_str(), kJustifyLeft);
        attack_ = text(75, 0x89b, nullptr, kJustifyRight);
        text(87, 0x89c, Label(w, kTextDefense).c_str(), kJustifyLeft);
        defense_ = text(87, 0x89d, nullptr, kJustifyRight);
        text(99, 0x89e, Label(w, kTextDamage).c_str(), kJustifyLeft);
        damage_ = text(99, 0x89f, nullptr, kJustifyRight);
        text(111, 0x8a0, Label(w, kTextHealth).c_str(), kJustifyLeft);
        health_ = text(111, 0x8a1, nullptr, kJustifyRight);
        text(131, 0x8a2, Label(w, kTextMorale).c_str(), kJustifyLeft);
        morale_ = static_cast<IconWidget*>(add(std::make_unique<IconWidget>(ui, p.iconX, 131, 22, 12, 0x8a3, "imrls.def", 0, 0, false, 0, kIconPlain)));
        text(143, 0x8a4, Label(w, kTextLuck).c_str(), kJustifyLeft);
        luck_ = static_cast<IconWidget*>(add(std::make_unique<IconWidget>(ui, p.iconX, 143, 22, 12, 0x8a5, "ilcks.def", 0, 0, false, 0, kIconPlain)));
        count_ = static_cast<TextWidget*>(
            add(std::make_unique<TextWidget>(ui, 10, 8, 58, 64, nullptr, "Verd10B.fnt", kColorWhite, 0x8a6, 10, 0, 8)));
        spellY = 169;
    } else {
        background_ = static_cast<BitmapBorder*>(add(std::make_unique<BitmapBorder>(ui, 0, 0, 78, 126, 0x898, "SpellInf.pcx", 0x800)));
        spellY = 7;
    }
    const int textY = spellY;
    for (int i = 0; i < kShownSpells; ++i) {
        spells_[i] = static_cast<IconWidget*>(
            add(std::make_unique<IconWidget>(ui, 15, spellY, 48, 36, 0x8a7 + i, "spellint.def", 0, 0, false, 0, kIconPlain)));
        // SoD_SP loaded, single player (LoHooks 0x46d12b, 0x46d4cb): the spell's rounds left over the icon.
        if (mod::SodSpLoaded() && !mod::Multiplayer())
            durations_[i] = static_cast<TextWidget*>(add(std::make_unique<TextWidget>(
                ui, 15, spellY + 16, 46, 20, "", "tiny.fnt", kDurationColor, kFirstDuration + i, kDurationJustify, 0, 8)));
        spellY += 38;
    }
    spellText_ = static_cast<TextWidget*>(
        add(std::make_unique<TextWidget>(ui, 15, textY, 48, 36, "", "tiny.fnt", kColorPrimary, 0x8aa, kJustifyCenter, 0, 8)));
    AddHidden(*this, widgets_);
}

CombatCreatureSubWindow::~CombatCreatureSubWindow() = default;

// TCombatCreatureSubWindow::update GOG 0x46dc30
void CombatCreatureSubWindow::Update(const CreaturePanelValues& v) {
    values = v;
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (v.owner: CreaturePanelValuesOf gives the local player
    // for a stack without a hero).
    char buffer[64];
    background_->SetPlayerColors(v.owner);
    if (viewLevel == 1) {
        icon_->SetIconFrame(v.type + kPortraitFrameBias);
        std::snprintf(buffer, sizeof buffer, "%d(%d)", v.baseAttack, v.attack);
        attack_->SetText(buffer);
        std::snprintf(buffer, sizeof buffer, "%d(%d)", v.baseDefense, v.defense);
        defense_->SetText(buffer);
        if (v.damageLow != v.damageHigh)
            std::snprintf(buffer, sizeof buffer, "%d-%d", v.damageLow, v.damageHigh);
        else
            std::snprintf(buffer, sizeof buffer, "%d", v.damageLow);
        damage_->SetText(buffer);
        std::snprintf(buffer, sizeof buffer, "%d", v.hitPoints);
        health_->SetText(buffer);
        morale_->SetIconFrame(v.morale + 3);
        luck_->SetIconFrame(v.luck + 3);
        std::snprintf(buffer, sizeof buffer, "%d", v.count);
        count_->SetText(buffer);
    }
    // The last three spells cast, oldest first.
    size_t spell = size_t(std::max(0, int(v.spells.size()) - kShownSpells));
    const bool durations = mod::SodSpLoaded() && !mod::Multiplayer();  // SoD_SP's LoHook 0x46d9f0
    for (int icon = 0; icon < kShownSpells; ++icon, ++spell) {
        const int32_t frame = spell < v.spells.size() ? v.spells[spell] + 1 : 0;
        spells_[icon]->SetIconFrame(frame);
        if (!durations) continue;
        // Disrupting Ray lasts to the battle's end: no number.
        durationText = frame < 1 || frame == Raw(content::SpellId::DisruptingRay) + 1
                           ? std::string()
                           : "x" + std::to_string(v.durations[spell]);
        if (durations_[icon]) durations_[icon]->SetText(durationText.c_str());
        mod::NoteChange("SoD_SP loaded: the spells' durations");
    }
    spellText_->SetText(v.spells.empty() ? General(world_, kTextNoSpells) : "");
}

// TCombatCreatureSubWindow::show GOG 0x46df00
void CombatCreatureSubWindow::Show() {
    if (shown) return;
    SaveBackground();
    ShowWidgets(widgets_, true);
    Draw(false, kAllWidgetsLow, kAllWidgetsHigh);
    // combatManager::updateCombatArea(x, y, w, h): a visible battle shown on the screen only.
    if (!world_.quickCombat && world_.showIt) UpdateScreen(width, height);
    shown = true;
}

// TCombatCreatureSubWindow::unShow GOG 0x46df80
void CombatCreatureSubWindow::UnShow() {
    if (!shown) return;
    ShowWidgets(widgets_, false);
    RestoreBackground();
    shown = false;
}

// ---- The chat line ----

CombatChatEdit::CombatChatEdit(Ui& ui, CombatWindow& w)
    : advmap::ChatEdit(ui, 214, 563, 400, 32, 127, "", "smalfont.fnt", kColorWhite, kJustifyLeft, "cRollovr.pcx", 0, 2,
                       0x100, TextEntry::kReadInset, 3, 0),
      window(w) {
    // Inlined here: CChatEdit::CChatEdit GOG 0x5541a0 (the base initializer above; GOG inlines this class's
    // constructor into TCombatWindow's)
    sendChat = [](advmap::ChatEdit& edit, const char* text, int toWho) {
        CombatChatEdit& self = static_cast<CombatChatEdit&>(edit);
        // host: self.window.world.sendChat - game::isMultiplayer GOG 0x4cec90 (app/combat.cpp: host.multiplayer, the
        // remote or hotseat game, before checkCombatCheatCode)
        if (self.window.world.sendChat) self.window.world.sendChat(edit, text, toWho);
        self.activated = 0;
        self.parent->SetFocus(-1);
        self.SetFocus(false);
        self.window.OnChatActivate(false);
    };
}

int CombatChatEdit::OnKeyPress(Message& msg) {
    if (activated) return advmap::ChatEdit::OnKeyPress(msg);
    if (CharPressed(msg) == kKeyTab) {
        window.OnChatActivate(true);
        activated = 1;
        SetFocus(true);
        parent->SetFocus(id);
        Draw();
        ui.wm->UpdateScreen(x + parent->x, y + parent->y, width, height);
        return 1;
    }
    return 0;
}

int CombatChatEdit::OnEscape(const Message& msg) {
    (void)msg;
    activated = 0;
    parent->SetFocus(-1);
    SetFocus(false);
    Draw();
    window.OnChatActivate(false);
    return 1;
}

void CombatChatEdit::UpdateScreen() {
    if (activated) {
        Draw();
        // covers: heroWindowManager::updateScreen GOG 0x602bd0 via WindowManager::UpdateScreen
        ui.wm->UpdateScreen(x + parent->x, y + parent->y, width, height);
    }
}

// ---- The window ----

constexpr int kHintX = 4, kHintY = 600, kHintW = 0x318, kHintH = 0x12, kHintJustify = 5;  // the taller bar's hint line
constexpr int kWindowShadow = 8;

CombatWindow::CombatWindow(Ui& u, CombatWindowWorld& w, bool placement)
    : Window(u, 0, 0, 800, 600, 1), look(CombatBarLook::Of(u)), world(w) {
    hdLook = kHdScreen;  // HD_SOD 0x010218b0
    inBattle = true;
    Widget* border = Own(std::make_unique<Border>(u, 0, 0, 800, 556, 0, 1));
    chatWidget = Keep(std::make_unique<TextWidget>(u, 75, 100, 520, 440, nullptr, "medfont.fnt", kColorChat, 1,
                                                   kJustifyBottom, 0, 8));
    chatEdit = Own(std::make_unique<CombatChatEdit>(u, *this));
    widgets.push_back(chatWidget);
    for (Widget* p : {border, static_cast<Widget*>(chatEdit), static_cast<Widget*>(chatWidget)}) AddWidget(p, -1);
    if (placement) {
        bar = std::make_unique<CombatPlacementSubWindow>(u, *this, look);
        WidgetSetStatus(kCombatSpell, kStDimmed);
        WidgetSetStatus(kCombatWait, kStDimmed);
        WidgetSetStatus(kCombatDefend, kStDimmed);
    } else {
        bar = std::make_unique<CombatControlSubWindow>(u, *this, look);
    }
    MakePanels();
    if (look.tall) {  // HD_SOD 0x01021950, after the original's constructor
        height = ScreenLayout::kTallCombatH;
        BitmapBorder* background = static_cast<BitmapBorder*>(GetWidget(kCombatBackground));
        // This bar only: the one after the placement phase keeps the original's 44 lines.
        if (background->image) background->height = uint16_t(background->image->pcx.height);
        hint = Own(std::make_unique<BitmapBackedTextWidget>(u, kHintX, kHintY, kHintW, kHintH, "", "smalfont.fnt", "hd_tstat.pcx",
                                                            kColorPrimary, kHintId, kHintJustify, 0));
        AddWidget(hint, -1);
    }
    if (inBattle && u.wm) u.wm->SetBattleHeight(height);
    if (w.panels.quick || w.panels.queue)
        panels = std::make_unique<SodSpPanels>(u, *this, w.panels, w.sodSpArchive);
}

void CombatWindow::MakePanels() {
    heroPanels[0] = std::make_unique<CombatHeroSubWindow>(ui, world, 1, 135, 78, 202, this);
    heroPanels[1] = std::make_unique<CombatHeroSubWindow>(ui, world, 721, 135, 78, 202, this);
    creaturePanels[0] = std::make_unique<CombatCreatureSubWindow>(ui, world, 1, 267, 78, 288, this, 1);
    creaturePanels[1] = std::make_unique<CombatCreatureSubWindow>(ui, world, 721, 267, 78, 288, this, 1);
    creaturePanels[2] = std::make_unique<CombatCreatureSubWindow>(ui, world, 1, 429, 78, 126, this, 2);
    creaturePanels[3] = std::make_unique<CombatCreatureSubWindow>(ui, world, 721, 429, 78, 126, this, 2);
}

void CombatWindow::Resized() {
    std::optional<HeroPanelValues> heroes[combat::kSides];
    std::optional<CreaturePanelValues> creatures[kCreaturePanels];
    for (size_t i = 0; i < std::size(heroPanels); ++i) {
        if (heroPanels[i]->shown) heroes[i] = heroPanels[i]->values;
        heroPanels[i]->TakeOut();
    }
    for (size_t i = 0; i < std::size(creaturePanels); ++i) {
        if (creaturePanels[i]->shown) creatures[i] = creaturePanels[i]->values;
        creaturePanels[i]->TakeOut();
    }
    MakePanels();
    for (size_t i = 0; i < std::size(heroPanels); ++i)
        if (heroes[i]) heroPanels[i]->Update(*heroes[i]), heroPanels[i]->owed = true;
    for (size_t i = 0; i < std::size(creaturePanels); ++i)
        if (creatures[i]) creaturePanels[i]->Update(*creatures[i]), creaturePanels[i]->owed = true;
    if (panels ? panels->set.quick == world.panels.quick && panels->set.queue == world.panels.queue : !world.panels.quick && !world.panels.queue) return;
    if (panels) panels->TakeOut();
    panels.reset();
    if (world.panels.quick || world.panels.queue) panels = std::make_unique<SodSpPanels>(ui, *this, world.panels, world.sodSpArchive);
}

std::vector<Window::Part> CombatWindow::PartsBeside() const {
    std::vector<Part> all;
    const auto shown = [&](const auto& p) {
        if (p && (p->shown || p->owed)) all.push_back({p->x, p->y, p->width, p->height});
    };
    for (const auto& p : heroPanels) shown(p);
    for (const auto& p : creaturePanels) shown(p);
    if (panels)
        for (const auto& r : panels->Places()) all.push_back(r);
    return all;
}

void CombatWindow::ShowOwedPanels() {
    for (auto& p : heroPanels)
        if (std::exchange(p->owed, false)) p->Show();
    for (auto& p : creaturePanels)
        if (std::exchange(p->owed, false)) p->Show();
}

CombatWindow::~CombatWindow() {
    if (ui.wm) ui.wm->SetBattleHeight(kScreenHeight);
    bar.reset();
    for (auto& p : heroPanels) p.reset();
    for (auto& p : creaturePanels) p.reset();
}

void CombatWindow::Close(bool update) {
    bar.reset();
    Window::Close(update);
}

bool CombatWindow::ProcessRightSelect(const Message& msg) {
    int help;
    switch (msg.codeY) {
    case kCombatSurrender: help = 0; break;
    case kCombatRetreat: help = 1; break;
    case kCombatOptions: help = 2; break;
    case kCombatAuto: help = 3; break;
    case kCombatRollover: help = 4; break;
    case kCombatLogUp:
    case kCombatLogDown: help = 5; break;
    case kCombatSpell: help = 6; break;
    case kCombatWait: help = 7; break;
    case kCombatDefend: help = 8; break;
    case kCombatPlacementWait: help = 9; break;
    case kCombatPlacementDone: help = 10; break;
    default: return false;
    }
    if (msg.codeY < 0) return false;
    // host: world.rightClickHelp - getQuickviewSize GOG 0x4f62a0 (app/combat.cpp: the popup's size, then normalDialog
    // centred on the screen)
    // host: rightClickHelp — normalDialog GOG 0x4f6570 (type 4, centred)
    if (world.rightClickHelp) world.rightClickHelp(Help(world, help, true), -1, -1);
    return true;
}

void CombatWindow::SetRollover(const char* text) {
    if (bar && !chatEdit->hasFocus) bar->SetRollover(text);
}

void CombatWindow::HandleWidgetHover(Widget* w) {
    const char* text = w->HelpText();
    if (messageCount > 0 && (!text || w->id == kCombatLogUp || w->id == kCombatLogDown)) return;
    if (hint) return SetHint(text ? text : "");  // HD_SOD 0x01021a40
    SetRollover(text ? text : "");
}

void CombatWindow::SetHint(const char* text) {
    hint->SetText(text);
    hint->Draw();
    ui.wm->UpdateScreen(x + hint->x, y + hint->y, hint->width, hint->height);
}

bool CombatWindow::OverLog(int mouseX, int mouseY) {
    const Widget* log = GetWidget(kCombatRollover);
    if (!log) return false;
    // HD's test takes the right and the bottom edge in too.
    return mouseX >= log->x && mouseY >= log->y && mouseX <= log->x + log->width && mouseY <= log->y + log->height;
}

// HD_SOD 0x010cd5e0: the picture a pixel to the right and down, a dark line at its left and top, the edges darkened.
bool CombatWindow::PressLog(int mouseX, int mouseY) {
    if (!OverLog(mouseX, mouseY)) return false;
    const Widget& log = *GetWidget(kCombatRollover);
    const WindowManager::CanvasScope canvas(ui.wm, OwnCanvas());
    Bitmap16& screen = ui.Screen();
    const int w = log.width, h = log.height, left = x + log.x, top = y + log.y;
    if (!underLog_) {
        underLog_ = std::make_unique<Bitmap16>(w, h);
        underLog_->Grab(screen, left, top);
    }
    Bitmap16 pressed(w, h);
    underLog_->Draw(0, 0, w, h, pressed, 0, 0, false);
    underLog_->Draw(0, 0, w - 1, h - 1, pressed, 1, 1, false);
    pressed.FillRect(0, 0, w, 1, 0);
    pressed.FillRect(0, 0, 1, h, 0);
    pressed.Darken(0, 1, w, 1);
    pressed.Darken(1, 0, 1, h);
    pressed.Darken(0, h - 1, w, 1);
    pressed.Darken(w - 1, 0, 1, h);
    pressed.Draw(0, 0, w, h, screen, left, top, false);
    ui.wm->UpdateScreen(left, top, w, h);
    if (ui.clickSample) ui.host->ClickSound();
    return true;
}

bool CombatWindow::ReleaseLog(int mouseX, int mouseY) {
    if (!underLog_) return false;
    if (const Widget* log = GetWidget(kCombatRollover)) {
        const WindowManager::CanvasScope canvas(ui.wm, OwnCanvas());
        underLog_->Draw(0, 0, log->width, log->height, ui.Screen(), x + log->x, y + log->y, false);
        ui.wm->UpdateScreen(x + log->x, y + log->y, log->width, log->height);
    }
    underLog_.reset();
    return OverLog(mouseX, mouseY);
}

constexpr int kLogWindowW = 600, kLogWindowH = 480;
constexpr int kLogTextX = 0x20, kLogTextY = 0x30, kLogTextW = 0x218, kLogTextH = 0x160;
constexpr int kLogButtonX = 0x10c, kLogButtonY = 0x198, kLogButtonW = 0x40, kLogButtonH = 0x1e, kLogButtonStyle = 2;
constexpr int kLogClose = 0x7801, kLogKeyEsc = 1, kLogKeyEnter = 0x1c;

CombatLogWindow::CombatLogWindow(Ui& u, const std::vector<std::string>& lines, int localPlayer)
    : Window(u, 0, 0, kLogWindowW, kLogWindowH, kWinSaveBackground | kWinShadowed) {
    CenterWindow(-1, -1);
    Own(std::make_unique<HdBox>(u, 0, 0, width, height, 0, localPlayer, false));
    std::string all;
    for (const std::string& line : lines) all += line + "\n";
    text = Own(std::make_unique<TextScroller>(u, all.c_str(), kLogTextX, kLogTextY, kLogTextW, kLogTextH, "medfont.fnt", kColorPrimary,
                                              Slider::Graphics(0)));
    if (text->slider) {
        text->slider->SetState(text->slider->numStates - 1);
        text->slider->Enable(text->slider->numStates > 1);
    }
    Own(std::make_unique<Button>(u, kLogButtonX, kLogButtonY, kLogButtonW, kLogButtonH, kLogClose, "iCancel.def", 0, 1, false,
                                 kLogKeyEnter, kLogButtonStyle));
    for (Widget* w : widgets) AddWidget(w, -1);
}

// HD_SOD 0x01021480: the first message shows the text's last lines (the constructor moved the slider only); then the
// original's heroWindow way out (GOG 0x491640's twin) for the button, Enter and Esc.
int CombatLogWindow::HandleMessage(Message& msg) {
    if (!scrolled_) {
        scrolled_ = true;
        if (text->slider) {
            text->slider->SendMessage(kCmdSetStatus, kStActive | kStDrawn);
            text->slider->OnValueChanged();
        }
    }
    if (!Closes(msg)) return 0;
    ui.wm->dialogReturn = 0;
    return kForward;
}

bool CombatLogWindow::Closes(Message& msg) {
    const bool key = msg.id == kMsgKeyUp && (msg.codeX == kLogKeyEsc || msg.codeX == kLogKeyEnter);
    const bool button = msg.id == kMsgWidget && msg.codeX == kEvDeselect && msg.codeY == kLogClose;
    if (!key && !button) return false;
    msg.id = kMsgWidget;
    msg.codeX = msg.codeY = kEvEndDialog;
    return true;
}

void CombatWindow::ClearCombatMessages() {
    // Inlined here: GameTime::get GOG 0x4f82e0 (GameTime::elapsedSince: Ui::ElapsedSince over Ui::Time)
    if (messageCount && ui.ElapsedSince(messageTime) >= 3000) {
        messageCount = 0;
        CombatMessage("", false, false);
    }
}

void CombatWindow::ShowMessages(int32_t start) {
    if (start < 0 || size_t(start) >= messages.size()) return;  // an unsigned compare in the original
    messageStart = start;
    std::string result = messages[size_t(start)];
    if (size_t(start) + 1 < messages.size()) {
        result += '\n';
        result += messages[size_t(start) + 1];
    }
    SetRollover(result.c_str());
    // Inlined here: GameTime::get GOG 0x4f82e0 (Ui::Time)
    messageTime = ui.Time();
}

void CombatWindow::ScrollRollover(int32_t delta) {
    if (!bar) return;
    int32_t start = messageStart + delta;
    const int32_t last = int32_t(messages.size()) - 2;
    if (start > last) start = last;
    if (start < 0) start = 0;
    ShowMessages(start);
}

int CombatWindow::ScrollUp(Message& msg) {
    if (msg.codeX == kEvDeselect && !(msg.qualifier & kModRight)) {
        static_cast<CombatWindow*>(msg.window)->ScrollRollover(-1);
        return 1;
    }
    return 0;
}

int CombatWindow::ScrollDown(Message& msg) {
    if (msg.codeX == kEvDeselect && !(msg.qualifier & kModRight)) {
        static_cast<CombatWindow*>(msg.window)->ScrollRollover(1);
        return 1;
    }
    return 0;
}

void CombatWindow::CombatMessage(const char* text, bool keep, bool priority) {
    if (hint) {  // HD_SOD 0x01021b40: a passing line at once, whatever the battle's state; an empty one is not kept
        if (!keep) return SetHint(text);
        if (!*text) return;
    }
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (world.quickCombat: false, the window exists only for a
    // shown battle)
    // Inlined here: GameTime::get GOG 0x4f82e0 (Ui::Time, Ui::ElapsedSince)
    if (world.quickCombat || !bar || !bar->rollover || !world.showIt || world.battleOver) return;
    if (!keep) {
        if (messageCount > 0 && ui.ElapsedSince(messageTime) < 3000 && !priority) return;
        SetRollover(text);
        return;
    }
    std::string temp(text);
    const size_t split = temp.find('\n');
    messageTime = ui.Time();
    ++messageCount;
    if (split == std::string::npos) {
        messages.push_back(temp);
    } else {
        temp[split] = ' ';
        const res::Font* font = bar->rollover->font;
        if (font && font->LineCount(temp.c_str(), bar->rollover->width) < 2) {
            messages.push_back(temp);
        } else {
            ++messageCount;
            messages.push_back(temp.substr(0, split));
            messages.push_back(temp.substr(split + 1));
        }
    }
    if (messageCount > 2) messageCount = 2;
    ShowMessages(int32_t(messages.size()) - messageCount);
}

void CombatWindow::EndPlacementPhase() {
    bar.reset();
    bar = std::make_unique<CombatControlSubWindow>(ui, *this, look);
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    ui.wm->UpdateFull(0, 0, Layout().w, Layout().h);  // HD patches the limits to the surface (0x4725e4, 0x472604)
}

// updateScreen(x, y, w, h) with a chat widget's own place: under HD the battle's window lies in the middle of a larger
// surface and these two calls (GOG 0x4732d8, 0x47333e) are not moved there. HD puts another part of the surface on the
// screen, so after a redraw of the whole window the line being typed is seen again only at the next key.
static void ShowChatPlace(Ui& ui, const Widget& w) {
    if (ui.hd)
        ui.wm->UpdateFull(w.x, w.y, w.width, w.height);
    else
        ui.wm->UpdateScreen(w.x, w.y, w.width, w.height);
}

void CombatWindow::DrawChatText(bool update) {
    if (!chatWidget) return;
    if (world.chat && world.chatHost) world.chat->UpdateWidget(chatWidget, true, 20, *world.chatHost);
    chatWidget->Draw();
    if (update) ShowChatPlace(ui, *chatWidget);
}

void CombatWindow::DrawChatEdit(bool update) {
    if (chatEdit && chatEdit->hasFocus) {
        chatEdit->Draw();
        if (update) ShowChatPlace(ui, *chatEdit);
    }
}

void CombatWindow::DrawWindow(bool update, int lowId, int highId) {
    Window::DrawWindow(update, lowId, highId);
    if (update && ui.hd) ui.wm->UpdateSurface();  // the window type HD gives it (0x5e) shows the whole screen
    DrawChatEdit(update);
}

void CombatWindow::OnChatActivate(bool active) {
    if (!active) {
        if (bar) {
            if (bar->rollover) bar->rollover->SendMessage(kCmdSetStatus, kStActive | kStDrawn);  // widget::show
            bar->Draw(true, -0xffff, 0xffff);
        }
    } else if (bar && bar->rollover) {
        bar->rollover->SendMessage(kCmdClearStatus, kStActive | kStDrawn);  // widget::hide
    }
}

void CombatControlButtons(CombatWindow& w, const combat::Battle& b, bool localHuman,
                          const combat::TownBuildings* defendingTown, const combat::BuildingMasks& masks,
                          const game::HeroTables& tables) {
    if (!w.bar) return;
    static constexpr int kDimmed = 0x1000, kHighlighted = 0x10;
    constexpr int32_t kTownStronghold = Raw(content::TownType::Stronghold);
    constexpr int32_t kEscapeTunnel = Raw(content::BuildingId::StrongholdEscapeTunnel);
    constexpr int32_t kSpellBook = Raw(content::ArtifactId::Spellbook);
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return;
    const std::optional<bool> computer = combat::IsComputerAction(b);
    const int32_t player = b.playerIds[size_t(side)];
    if ((b.autoCombat || b.options.goSolo) && computer && *computer) {
        w.bar->DisableAllButtons();
        if (b.autoCombat && b.notAi[size_t(side)]) {
            w.WidgetClearStatus(kCombatAuto, kDimmed);
            w.WidgetSetStatus(kCombatAuto, kHighlighted);
        }
        return;
    }
    if (player < 0 || !localHuman) {
        w.bar->DisableAllButtons();
        return;
    }
    w.BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, kCombatBackground, player);
    const game::HeroState* own = b.field.heroes[size_t(side)];
    const bool defender = side == 1 && defendingTown;
    auto dim = [&w](int id, bool off) {
        if (off)
            w.WidgetSetStatus(id, kDimmed);
        else
            w.WidgetClearStatus(id, kDimmed);
    };
    dim(kCombatSurrender, !b.field.heroes[size_t(1 - side)] || !own || defender);
    dim(kCombatRetreat, !own || (defender && (defendingTown->type != kTownStronghold ||
                                              !combat::TownHasBuilding(*defendingTown, kEscapeTunnel, true, masks))));
    w.WidgetClearStatus(kCombatOptions, kDimmed);
    w.WidgetClearStatus(kCombatAuto, kHighlighted);
    dim(kCombatAuto, b.notAi[0] && b.notAi[1]);
    if (b.tacticsPhase) {
        w.WidgetClearStatus(kCombatPlacementWait, kDimmed);
        w.WidgetClearStatus(kCombatPlacementDone, kDimmed);
    } else {
        w.WidgetClearStatus(kCombatLogUp, kDimmed);
        w.WidgetClearStatus(kCombatLogDown, kDimmed);
        const bool book = own && game::WearsArtifact(*own, kSpellBook, tables);
        dim(kCombatSpell, !((!b.spellsCast[size_t(side)] || b.debugFlags[0]) && book));
        dim(kCombatWait, b.waitPhase != 0);
        // The original then clears defend (its placement arm sets wait: not taken here).
        w.WidgetClearStatus(kCombatDefend, kDimmed);
    }
    if (w.ui.skipBattleFrames) return;
    w.DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    w.ui.wm->UpdateScreen(0, 556, 800, 44);
}

bool CombatWindowLink::ChatChanged() {
    const advmap::ChatManager* chat = window.world.chat;
    return chat && (chat->changed || chat->chatKilled);
}

CombatLimits CombatWindowLink::ChatRect() {
    const TextWidget* w = window.chatWidget;
    if (!w) return {};
    return {w->x, w->y, w->width, w->height};
}

// combatManager::drawCreatureAndHeroSubwindows GOG 0x495650
void CombatWindowLink::DrawSubwindows() {
    for (auto& p : window.heroPanels)
        if (p && p->shown) p->Draw(false, kAllWidgetsLow, kAllWidgetsHigh);
    for (auto& p : window.creaturePanels)
        if (p && p->shown) p->Draw(false, kAllWidgetsLow, kAllWidgetsHigh);
}

}  // namespace h3::ui
