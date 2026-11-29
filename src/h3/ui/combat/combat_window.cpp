#include "h3/ui/combat/combat_window.h"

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

CombatBarSubWindow::CombatBarSubWindow(Ui& ui, CombatWindow& parent, const char* backgroundName)
    : SubWindow(0, 556, 800, 44, &parent), ui_(ui), window_(parent) {
    const CombatWindowWorld& w = parent.world;
    auto* background = Add(std::make_unique<BitmapBorder>(ui, 0, 0, 800, 44, kCombatBackground, backgroundName, 0x800));
    background->SetPlayerColors(w.panelPlayer >= 0 ? w.panelPlayer : w.localPlayer);
    // The hotkeys are scan codes: S, R, O, A, C, W, then D and Space.
    struct Spec {
        int x, id;
        const char* image;
        int help, hotkey;
    };
    static const Spec kButtons[] = {{54, kCombatSurrender, "icm001.def", 0, 0x1f}, {105, kCombatRetreat, "icm002.def", 1, 0x13},
                                    {3, kCombatOptions, "icm003.def", 2, 0x18},    {156, kCombatAuto, "icm004.def", 3, 0x1e},
                                    {645, kCombatSpell, "icm005.def", 6, 0x2e},    {696, kCombatWait, "icm006.def", 7, 0x11},
                                    {747, kCombatDefend, "icm007.def", 8, 0x20}};
    for (const Spec& s : kButtons) {
        auto* b = Add(std::make_unique<Button>(ui, s.x, 5, 48, 36, s.id, s.image, 0, 1, false, 0, 2));
        b->SetHelpText(Help(w, s.help, false), Help(w, s.help, true), true);
        b->SetHotkey(s.hotkey);
        if (s.id == kCombatDefend) b->SetHotkey(kKeySpace);
    }
    AddAll(0);
    if (w.bothHuman) parent.WidgetSetStatus(kCombatAuto, kStDimmedNoDraw);
}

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

CombatControlSubWindow::CombatControlSubWindow(Ui& ui, CombatWindow& parent)
    : CombatBarSubWindow(ui, parent, "cbar.pcx") {
    const CombatWindowWorld& w = parent.world;
    const size_t first = widgets_.size();
    rollover = Add(std::make_unique<BitmapBackedTextWidget>(ui, 214, 7, 400, 32, "", "smalfont.fnt", "cRollovr.pcx",
                                                            kColorPrimary, kCombatRollover, kJustifyCenter, 8));
    rollover->SetHelpText(Help(w, 4, false), Help(w, 4, true), true);
    logUp = Add(std::make_unique<FuncButton>(ui, 624, 5, 18, 17, kCombatLogUp, "ComSlide.def", &CombatWindow::ScrollUp, 0, 1));
    logUp->SetHelpText(Help(w, 5, false), Help(w, 5, true), true);
    logUp->disabledFrame = 1;
    logUp->SetHotkey(kKeyKp8);
    logDown = Add(std::make_unique<FuncButton>(ui, 624, 24, 18, 17, kCombatLogDown, "ComSlide.def", &CombatWindow::ScrollDown,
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

CombatPlacementSubWindow::CombatPlacementSubWindow(Ui& ui, CombatWindow& parent)
    : CombatBarSubWindow(ui, parent, "CoPlacbr.pcx") {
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
    if (side < 0 || side > 1) return std::nullopt;
    const game::HeroState* h = b.field.heroes[size_t(side)];
    if (!h) return std::nullopt;
    const game::HeroState* other = b.field.heroes[size_t(1 - side)];
    const bool cursed = b.field.specialTerrain == kCursedGround;
    HeroPanelValues v;
    v.owner = h->owner;
    if (h->picture >= db.heroPortraits.size()) return std::nullopt;  // akHeroTraits[portrait] past the table
    v.portrait = db.heroPortraits[h->picture].large;
    auto skill = [h](int i) {  // hero::getPrimarySkill 0x5bde40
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
    if (!morale || !luck || !maxMana) return std::nullopt;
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
    if (!c.creatures) return std::nullopt;
    // akCreatureTypeTraits[m_creatureType] unchecked (oor-battle): a type outside the table reads the exe's row (the
    // -596 stack: its attack and defense words are pointers into advmgr's DEF name tables); an unknown row: refused.
    const std::optional<combat::CreatureStats> traits = combat::CreatureStatsAt(c, st.type);
    if (!traits) return std::nullopt;
    CreaturePanelValues v;
    v.owner = ownerPlayer >= 0 ? ownerPlayer : localPlayer;
    v.type = st.type;
    const std::optional<bool> shoots = combat::CanShoot(b, r, combat::StackRef{}, c);
    if (!shoots) return std::nullopt;
    std::optional<int32_t> attack = combat::AdjustedAttack(st, nullptr, *shoots, c);
    if (!attack) return std::nullopt;
    if (*shoots) {
        const std::optional<int32_t> melee = combat::AdjustedAttack(st, nullptr, false, c);
        if (!melee) return std::nullopt;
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

CombatHeroSubWindow::CombatHeroSubWindow(Ui& ui, const CombatWindowWorld& w, int x0, int y0, int width0, int height0,
                                         Window* parent0)
    : SubWindow(x0, y0, width0, height0, parent0), ui_(ui) {
    auto add = [&](std::unique_ptr<Widget> p) {
        Widget* raw = p.get();
        widgets_.push_back(std::move(p));
        return raw;
    };
    background_ = static_cast<BitmapBorder*>(add(std::make_unique<BitmapBorder>(ui, 0, 0, 78, 202, 0x834, "CHrPop.pcx", 0x800)));
    portrait_ = static_cast<BitmapBorder*>(add(std::make_unique<BitmapBorder>(ui, 10, 6, 58, 64, 0x835, nullptr, 0x800)));
    auto text = [&](int y, int id, const char* t, int color, uint32_t justify) {
        return static_cast<TextWidget*>(
            add(std::make_unique<TextWidget>(ui, 9, y, 60, 12, t, "tiny.fnt", color, id, justify, 0, 8)));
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
    morale_ = static_cast<IconWidget*>(add(std::make_unique<IconWidget>(ui, 47, 131, 22, 12, 0x83f, "imrls.def", 0, 0, false, 0, kIconPlain)));
    text(143, 0x840, Label(w, kTextLuck).c_str(), kColorPrimary, kJustifyLeft);
    luck_ = static_cast<IconWidget*>(add(std::make_unique<IconWidget>(ui, 47, 143, 22, 12, 0x841, "ilcks.def", 0, 0, false, 0, kIconPlain)));
    mana_ = static_cast<TextWidget*>(
        add(std::make_unique<TextWidget>(ui, 7, 165, 64, 30, nullptr, "tiny.fnt", kColorWhite, 0x842, 5, 0, 8)));
    AddHidden(*this, widgets_);
    world_ = &w;
}

CombatHeroSubWindow::~CombatHeroSubWindow() = default;

void CombatHeroSubWindow::Update(const HeroPanelValues& v) {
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

void CombatHeroSubWindow::Show() {
    if (shown) return;
    SaveBackground();
    ShowWidgets(widgets_, true);
    Draw(false, kAllWidgetsLow, kAllWidgetsHigh);
    ui_.wm->UpdateScreen(x + parent->x, y + parent->y, width + 1, height);
    shown = true;
}

void CombatHeroSubWindow::UnShow() {
    if (!shown) return;
    ShowWidgets(widgets_, false);
    RestoreBackground();
    shown = false;
}

CombatCreatureSubWindow::CombatCreatureSubWindow(Ui& ui, const CombatWindowWorld& w, int x0, int y0, int width0,
                                                 int height0, Window* parent0, int level)
    : SubWindow(x0, y0, width0, height0, parent0), viewLevel(level), ui_(ui), world_(w) {
    auto add = [&](std::unique_ptr<Widget> p) {
        Widget* raw = p.get();
        widgets_.push_back(std::move(p));
        return raw;
    };
    auto text = [&](int y, int id, const char* t, uint32_t justify) {
        return static_cast<TextWidget*>(
            add(std::make_unique<TextWidget>(ui, 9, y, 60, 12, t, "tiny.fnt", kColorWhite, id, justify, 0, 8)));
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
        morale_ = static_cast<IconWidget*>(add(std::make_unique<IconWidget>(ui, 47, 131, 22, 12, 0x8a3, "imrls.def", 0, 0, false, 0, kIconPlain)));
        text(143, 0x8a4, Label(w, kTextLuck).c_str(), kJustifyLeft);
        luck_ = static_cast<IconWidget*>(add(std::make_unique<IconWidget>(ui, 47, 143, 22, 12, 0x8a5, "ilcks.def", 0, 0, false, 0, kIconPlain)));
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
        spellY += 38;
    }
    spellText_ = static_cast<TextWidget*>(
        add(std::make_unique<TextWidget>(ui, 15, textY, 48, 36, "", "tiny.fnt", kColorPrimary, 0x8aa, kJustifyCenter, 0, 8)));
    AddHidden(*this, widgets_);
}

CombatCreatureSubWindow::~CombatCreatureSubWindow() = default;

void CombatCreatureSubWindow::Update(const CreaturePanelValues& v) {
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
    for (int icon = 0; icon < kShownSpells; ++icon, ++spell)
        spells_[icon]->SetIconFrame(spell < v.spells.size() ? v.spells[spell] + 1 : 0);
    spellText_->SetText(v.spells.empty() ? General(world_, kTextNoSpells) : "");
}

void CombatCreatureSubWindow::Show() {
    if (shown) return;
    SaveBackground();
    ShowWidgets(widgets_, true);
    Draw(false, kAllWidgetsLow, kAllWidgetsHigh);
    // combatManager::updateCombatArea(x, y, w, h): a visible battle shown on the screen only.
    if (!world_.quickCombat && world_.showIt) ui_.wm->UpdateScreen(x + parent->x, y + parent->y, width, height);
    shown = true;
}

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
    sendChat = [](advmap::ChatEdit& edit, const char* text, int toWho) {
        CombatChatEdit& self = static_cast<CombatChatEdit&>(edit);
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
        ui.wm->UpdateScreen(x + parent->x, y + parent->y, width, height);
    }
}

// ---- The window ----

CombatWindow::CombatWindow(Ui& u, CombatWindowWorld& w, bool placement) : Window(u, 0, 0, 800, 600, 1), world(w) {
    Widget* border = Own(std::make_unique<Border>(u, 0, 0, 800, 556, 0, 1));
    chatWidget = Keep(std::make_unique<TextWidget>(u, 75, 100, 520, 440, nullptr, "medfont.fnt", kColorChat, 1,
                                                   kJustifyBottom, 0, 8));
    chatEdit = Own(std::make_unique<CombatChatEdit>(u, *this));
    widgets.push_back(chatWidget);
    for (Widget* p : {border, static_cast<Widget*>(chatEdit), static_cast<Widget*>(chatWidget)}) AddWidget(p, -1);
    if (placement) {
        bar = std::make_unique<CombatPlacementSubWindow>(u, *this);
        WidgetSetStatus(kCombatSpell, kStDimmed);
        WidgetSetStatus(kCombatWait, kStDimmed);
        WidgetSetStatus(kCombatDefend, kStDimmed);
    } else {
        bar = std::make_unique<CombatControlSubWindow>(u, *this);
    }
    heroPanels[0] = std::make_unique<CombatHeroSubWindow>(u, w, 1, 135, 78, 202, this);
    heroPanels[1] = std::make_unique<CombatHeroSubWindow>(u, w, 721, 135, 78, 202, this);
    creaturePanels[0] = std::make_unique<CombatCreatureSubWindow>(u, w, 1, 267, 78, 288, this, 1);
    creaturePanels[1] = std::make_unique<CombatCreatureSubWindow>(u, w, 721, 267, 78, 288, this, 1);
    creaturePanels[2] = std::make_unique<CombatCreatureSubWindow>(u, w, 1, 429, 78, 126, this, 2);
    creaturePanels[3] = std::make_unique<CombatCreatureSubWindow>(u, w, 721, 429, 78, 126, this, 2);
}

CombatWindow::~CombatWindow() {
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
    if (world.rightClickHelp) world.rightClickHelp(Help(world, help, true), -1, -1);
    return true;
}

void CombatWindow::SetRollover(const char* text) {
    if (bar && !chatEdit->hasFocus) bar->SetRollover(text);
}

void CombatWindow::HandleWidgetHover(Widget* w) {
    const char* text = w->HelpText();
    if (messageCount > 0 && (!text || w->id == kCombatLogUp || w->id == kCombatLogDown)) return;
    SetRollover(text ? text : "");
}

void CombatWindow::ClearCombatMessages() {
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
    bar = std::make_unique<CombatControlSubWindow>(ui, *this);
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    ui.wm->UpdateScreen();
}

void CombatWindow::DrawChatText(bool update) {
    if (!chatWidget) return;
    if (world.chat && world.chatHost) world.chat->UpdateWidget(chatWidget, true, 20, *world.chatHost);
    chatWidget->Draw();
    if (update) ui.wm->UpdateScreen(chatWidget->x, chatWidget->y, chatWidget->width, chatWidget->height);
}

void CombatWindow::DrawChatEdit(bool update) {
    if (chatEdit && chatEdit->hasFocus) {
        chatEdit->Draw();
        if (update) ui.wm->UpdateScreen(chatEdit->x, chatEdit->y, chatEdit->width, chatEdit->height);
    }
}

void CombatWindow::DrawWindow(bool update, int lowId, int highId) {
    Window::DrawWindow(update, lowId, highId);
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

void CombatWindowLink::DrawSubwindows() {
    for (auto& p : window.heroPanels)
        if (p && p->shown) p->Draw(false, kAllWidgetsLow, kAllWidgetsHigh);
    for (auto& p : window.creaturePanels)
        if (p && p->shown) p->Draw(false, kAllWidgetsLow, kAllWidgetsHigh);
}

}  // namespace h3::ui
