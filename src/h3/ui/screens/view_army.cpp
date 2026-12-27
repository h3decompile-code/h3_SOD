#include "h3/ui/screens/view_army.h"
#include "h3/map/overlaid_player.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <optional>
#include <vector>

#include "h3/adv/ai_start_turn.h"
#include "h3/combat/damage.h"
#include "h3/combat/turn.h"
#include "h3/game/database.h"
#include "h3/mod/options.h"
#include "h3/town/upgrade.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/morale_texts.h"

namespace h3::ui::screens {

namespace {
using Cr = content::CreatureId;  using Sp = content::SpellId;  using Res = content::Resource;
// genrltxt.txt lines.
constexpr int kTextDismissPrompt = 13, kTextSpeed = 194, kTextShots = 199, kTextDamage = 200, kTextHealthLeft = 201,
              kTextUpgradePrompt = 208, kTextHealth = 389, kTextSpellRounds = 611, kTextSpellForever = 680,
              kTextSpellBind = 681, kTextSpellBerserk = 682, kTextSpellDisruptingRay = 683;
constexpr int kHelpBlockViewArmy = 9;  // Help.txt's "View Army" (g_viewArmyHelp 0x6a7458, 15 rows)
constexpr int kHelpBlockCombatWindow = 7, kCombatSpellHelp = 6;  // Help.txt's "Combat Window", the spell book button
constexpr int kMoraleHelpId = 9, kLuckHelpId = 10;
constexpr int kBallista = Raw(Cr::Ballista), kFaerieDragon = Raw(Cr::FaerieDragon), kCatapult = Raw(Cr::Catapult), kAmmoCart = Raw(Cr::AmmoCart);
constexpr int kAngelicAlliance = Raw(content::ArtifactId::AngelicAlliance), kGems = Raw(Res::Gems), kGold = Raw(Res::Gold);
constexpr int kSpellBind = Raw(Sp::Bind), kSpellBerserk = Raw(Sp::Berserk), kSpellDisruptingRay = Raw(Sp::DisruptingRay);
constexpr uint32_t kShooter = 0x4, kNoMorale = combat::kNoMorale;  // CTA attribute bits of the traits

// isSiegeWeapon GOG 0x47b180 (creature): catapult (145) to ammo cart (148).
bool IsSiegeWeapon(int creature) { return creature >= kCatapult && creature <= kAmmoCart; }
constexpr int kDelay = 100;         // VIEW_ARMY_DELAY
// g_creatureBackgroundNames GOG 0x68290c: by the creature's town + 1 (-1 neutral).
const char* const kCreatureBackgrounds[10] = {"CrBkgNeu.pcx", "CrBkgCas.pcx", "CrBkgRam.pcx", "CrBkgTow.pcx",
                                              "CrBkgInf.pcx", "CrBkgNec.pcx", "CrBkgDun.pcx", "CrBkgStr.pcx",
                                              "CrBkgFor.pcx", "CrBkgEle.pcx"};

std::string Printf(const char* format, int a) {
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, format, a);
    return buffer;
}
std::string Printf(const char* format, int a, int b) {
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, format, a, b);
    return buffer;
}

const game::CreatureInfo* Creature(const ScreenWorld& w, int type) {
    const auto& c = *w.heroTables->creatures;
    if (type < 0 || size_t(type) >= c.size()) return nullptr;
    return &c[size_t(type)];
}

// game::getAlignment GOG 0x4c6690: an RoE map's base elementals have no town.
int Alignment(const ScreenWorld& w, int type, const game::CreatureInfo& info) {
    if (w.game->mapKind == 0 && type >= 112 && type <= 115) return -1;
    return info.town;
}

combat::TownBuildings BuildingsOf(const game::TownState& t) {
    combat::TownBuildings b;
    b.type = t.type;
    b.built[0] = uint32_t(t.built);
    b.built[1] = uint32_t(t.built >> 32);
    b.built2[0] = uint32_t(t.builtIncluded);
    b.built2[1] = uint32_t(t.builtIncluded >> 32);
    return b;
}

// The screens' world as the morale and luck functions read it (screen.cpp's TownsOf).
combat::LuckMoraleWorld TownsOf(const ScreenWorld& w) {
    combat::LuckMoraleWorld lw;
    for (const game::TownState& t : w.game->towns) lw.towns.push_back(BuildingsOf(t));
    for (size_t p = 0; p < lw.players.size(); ++p) {
        lw.players[p].townsCount = w.game->players[p].townCount;
        for (size_t k = 0; k < map::kPlayerTownCapacity; ++k) lw.players[p].towns[k] = w.game->playerTowns[p].towns[k];
    }
    lw.masks = w.buildingMasks;
    lw.mapKind = w.game->mapKind;
    map::NewMapGame* game = w.game;  // QR1-T12a: an owner 8..127's record over the hero records
    lw.overlaidByte = [game](int32_t player, uint32_t off) { return map::OverlaidPlayer(*game, player).I8(off); };
    return lw;
}

struct ScreenContext {
    std::vector<combat::CreatureStats> creatures;
    combat::CombatContext c;
    explicit ScreenContext(const ScreenWorld& w) {
        for (const game::CreatureInfo& info : *w.heroTables->creatures) creatures.push_back(combat::StatsFromInfo(info));
        c.tables = w.heroTables;
        c.creatures = &creatures;
        c.spells = &w.db->spells;
        c.constants = w.combatConstants;
        c.attack = w.attackConstants;
        c.mapKind = w.game->mapKind;
    }
};

// SoD_SP's numbers in the window (its LoHooks 0x5f3c43, 0x5f439b, 0x5f6be2; single player only): the morale and the
// luck on their icons, the rounds left under each spell's icon.
bool SodSpNumbers() { return mod::SodSpLoaded() && !mod::Multiplayer(); }
constexpr int kSodSpSpell0 = 3000, kSodSpMorale = 0xbbe, kSodSpLuck = 0xbbf;  // the added texts' ids
constexpr int kSodSpSpells = 3, kSodSpNumberSize = 20, kSodSpNumberY = 209, kSodSpMoraleX = 48, kSodSpLuckX = 101;
constexpr int kSodSpRoundsY = 202, kSodSpRoundsW = 46;
constexpr int kSodSpColor = 4, kSodSpBottomRight = 10, kSodSpTextStyle = 8;
constexpr int kSodSpCastX = 21, kSodSpCastY = 235;
constexpr int kSodSpAbilityX = 72, kSodSpAbilityY = 232, kSodSpAbilityW = 140, kSodSpAbilityH = 41;
constexpr int kSpellRoundsHelpId = 11, kCastHelpId = 15;
std::string Signed(int value) { return Printf(value > 0 ? "+%d" : "%d", value); }

// hero::getPrimarySkill(0): the attack clamped to 0..99.
int HeroAttack(const game::HeroState& h) { return std::clamp(int(h.primarySkill[0]), 0, 99); }

}  // namespace

// viewArmyCastSpellHandler GOG 0x5f5030: a left-button release ends the window with OK_ID (the Faerie Dragon's cast).
int CastSpellHandler(Message& m) {
    if (m.codeX == kEvDeselect && !(m.qualifier & kModRight)) {
        m.id = kMsgWidget;
        m.codeX = kEvEndDialog;
        m.codeY = ViewArmyWindow::kOk;
        return kForward;
    }
    return 0;
}

// ---- the widget builders ----

// createBackgroundWidget (inlined): the plate in the hero owner's colours, else the local player's.
void ViewArmyWindow::CreateBackground(const game::HeroState* hero) {
    BitmapBorder* plate = Own(std::make_unique<BitmapBorder>(ui, 0, 0, 298, 311, kBackground, "CrStkPU.pcx", kPictureBorder));
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer, host-supplied).
    plate->SetPlayerColors(hero && hero->owner >= 0 ? hero->owner : world.localPlayer);
}

// createNameWidget (inlined).
void ViewArmyWindow::CreateName(const char* name) {
    Own(std::make_unique<TextWidget>(ui, 20, 21, 258, 19, name, "smalfont.fnt", 7, kName, 5, 0, kTextKind));
}

// createPortraitWidget GOG 0x5f5060: the town's backdrop, the creature's sprite, the count (Verd10B) when above 0.
void ViewArmyWindow::CreatePortrait(const char* sprite, int townType, int count) {
    if (townType < -1 || townType > content::IdTraits<content::TownType>::kOriginalCount - 1) {  // g_creatureBackgroundNames read past its ends
        world.Refuse(__LINE__);
        townType = -1;
    }
    Own(std::make_unique<BitmapBorder>(ui, 21, 48, 100, 130, kSpriteBackground, kCreatureBackgrounds[townType + 1],
                                       kPictureBorder));
    spriteWidget = Own(std::make_unique<IconWidget>(ui, 21, 48, 100, 130, kSprite, sprite, 0, 2, false, 0,
                                                    IconWidget::kCreature));
    if (count > 0) {
        world.G(Printf("%d", count));
        Own(std::make_unique<TextWidget>(ui, 21, 160, 100, 20, world.gText.c_str(), "Verd10B.fnt", 4, kNumber, 10, 0,
                                         kTextKind));
    }
}

// createAttackWidget GOG 0x5f5340: the label, then "%d" or "%d(%d)" (base, current).
void ViewArmyWindow::CreateAttack(int normal, int current) {
    Own(std::make_unique<TextWidget>(ui, 154, 48, 122, 17,
                                     TextLine(world.db->texts, game::TextFileId::PrimaryStatNames, 0), "smalfont.fnt", 1,
                                     kAttackLabel, 4, 0, kTextKind));
    world.G(normal == current ? Printf("%d", normal) : Printf("%d(%d)", normal, current));
    Own(std::make_unique<TextWidget>(ui, 154, 48, 122, 17, world.gText.c_str(), "smalfont.fnt", 1, kAttack, 6, 0, kTextKind));
}

// createDefenseWidget GOG 0x5f55d0.
void ViewArmyWindow::CreateDefense(int normal, int current) {
    Own(std::make_unique<TextWidget>(ui, 154, 66, 122, 17,
                                     TextLine(world.db->texts, game::TextFileId::PrimaryStatNames, 1), "smalfont.fnt", 1,
                                     kDefenseLabel, 4, 0, kTextKind));
    world.G(normal == current ? Printf("%d", normal) : Printf("%d(%d)", normal, current));
    Own(std::make_unique<TextWidget>(ui, 154, 66, 122, 17, world.gText.c_str(), "smalfont.fnt", 1, kDefense, 6, 0, kTextKind));
}

// createDamageWidget GOG 0x5f5860 (traits, hero): the ballista's bounds times the hero's attack + 1; one number when
// the bounds agree, else "%d - %d".
void ViewArmyWindow::CreateDamage(int low, int high, const game::HeroState* hero) {
    Own(std::make_unique<TextWidget>(ui, 154, 104, 122, 17, world.General(kTextDamage), "smalfont.fnt", 1, kDamageLabel,
                                     4, 0, kTextKind));
    if (hero && armyType == kBallista) {
        low *= HeroAttack(*hero) + 1;
        high *= HeroAttack(*hero) + 1;
    }
    world.G(low == high ? Printf("%d", low) : Printf("%d - %d", low, high));
    Own(std::make_unique<TextWidget>(ui, 154, 103, 122, 17, world.gText.c_str(), "smalfont.fnt", 1, kDamage, 6, 0, kTextKind));
}

// createShotsWidget GOG 0x5f5b30: only for a shooter.
void ViewArmyWindow::CreateShots(uint32_t flags, int normal, int current) {
    if (!(flags & kShooter)) return;
    Own(std::make_unique<TextWidget>(ui, 154, 85, 122, 17, world.General(kTextShots), "smalfont.fnt", 1, kShotsLabel, 4,
                                     0, kTextKind));
    world.G(normal == current ? Printf("%d", normal) : Printf("%d(%d)", normal, current));
    Own(std::make_unique<TextWidget>(ui, 154, 85, 122, 17, world.gText.c_str(), "smalfont.fnt", 1, kShots, 6, 0, kTextKind));
}

// createHitpointsWidget GOG 0x5f5dd0.
void ViewArmyWindow::CreateHitpoints(int normal, int current) {
    Own(std::make_unique<TextWidget>(ui, 154, 123, 122, 17, world.General(kTextHealth), "smalfont.fnt", 1, kHealthLabel,
                                     4, 0, kTextKind));
    world.G(normal == current ? Printf("%d", normal) : Printf("%d(%d)", normal, current));
    Own(std::make_unique<TextWidget>(ui, 154, 123, 122, 17, world.gText.c_str(), "smalfont.fnt", 1, kHealth, 6, 0, kTextKind));
}

// createHitpointsLeftWidget GOG 0x5f6070.
void ViewArmyWindow::CreateHitpointsLeft(int left) {
    Own(std::make_unique<TextWidget>(ui, 154, 142, 122, 17, world.General(kTextHealthLeft), "smalfont.fnt", 1,
                                     kHealthLeftLabel, 4, 0, kTextKind));
    world.G(Printf("%d", left));
    Own(std::make_unique<TextWidget>(ui, 154, 142, 122, 17, world.gText.c_str(), "smalfont.fnt", 1, kHealthLeft, 6, 0,
                                     kTextKind));
}

// createSpeedWidget GOG 0x5f62f0: both values at least 0.
void ViewArmyWindow::CreateSpeed(int normal, int current) {
    Own(std::make_unique<TextWidget>(ui, 154, 161, 122, 17, world.General(kTextSpeed), "smalfont.fnt", 1, kSpeedLabel,
                                     4, 0, kTextKind));
    normal = std::max(0, normal);
    current = std::max(0, current);
    world.G(normal == current ? Printf("%d", normal) : Printf("%d(%d)", normal, current));
    Own(std::make_unique<TextWidget>(ui, 154, 161, 122, 17, world.gText.c_str(), "smalfont.fnt", 1, kSpeed, 6, 0, kTextKind));
}

// createMoraleWidget / createLuckWidget (inlined): the value kept, the icon's frame limit(-3, v, 3) + 3 (tLimit GOG
// 0x4e6750: std::clamp).
void ViewArmyWindow::CreateMorale(int value) {
    morale = value;
    Own(std::make_unique<IconWidget>(ui, 23, 189, 42, 38, kMorale, "imrl42.def", std::clamp(morale, -3, 3) + 3, 0,
                                     false, 0, IconWidget::kPlain));
}
void ViewArmyWindow::CreateLuck(int value) {
    luck = value;
    Own(std::make_unique<IconWidget>(ui, 77, 189, 42, 38, kLuck, "ilck42.def", std::clamp(luck, -3, 3) + 3, 0, false, 0,
                                     IconWidget::kPlain));
    if (!SodSpNumbers()) return;
    Own(std::make_unique<TextWidget>(ui, kSodSpMoraleX, kSodSpNumberY, kSodSpNumberSize, kSodSpNumberSize,
                                     Signed(morale).c_str(), "tiny.fnt", kSodSpColor, kSodSpMorale, kSodSpBottomRight, 0,
                                     kSodSpTextStyle));
    Own(std::make_unique<TextWidget>(ui, kSodSpLuckX, kSodSpNumberY, kSodSpNumberSize, kSodSpNumberSize, Signed(luck).c_str(),
                                     "tiny.fnt", kSodSpColor, kSodSpLuck, kSodSpBottomRight, 0, kSodSpTextStyle));
    mod::NoteChange("SoD_SP: the creature window's morale and luck numbers");
}

// createSpellInfluenceWidgets GOG 0x5f65b0: the last three spells of the stack's queue (front first), each with its
// remaining rounds; the empty slots -1.
void ViewArmyWindow::CreateSpellInfluence(const combat::BattleStack& s) {
    int x = 127, id = kSpell0;
    const int size = int(s.spellQueue.size());
    unsigned spell = unsigned(std::max(0, size - 3));
    for (int xp = 0; xp < 3; ++xp) {
        if (spell < unsigned(size)) {
            influence[size_t(xp)] = s.spellQueue[spell];
            const int sp = influence[size_t(xp)];
            if (sp < 0 || sp >= combat::kSpellSlots) {  // army::getSpellTime reads past m_spellInfluence
                world.Refuse(__LINE__);
                duration[size_t(xp)] = 0;
            } else {
                duration[size_t(xp)] = s.spellDuration[size_t(sp)];
            }
            Own(std::make_unique<IconWidget>(ui, x, 186, 48, 36, id, "spellint.def", sp + 1, 0, false, 0,
                                             IconWidget::kPlain));
        } else {
            influence[size_t(xp)] = -1;
        }
        if (SodSpNumbers() && influence[size_t(xp)] >= 0 && influence[size_t(xp)] != kSpellDisruptingRay) {
            Own(std::make_unique<TextWidget>(ui, x, kSodSpRoundsY, kSodSpRoundsW, kSodSpNumberSize,
                                             Printf("x%d", duration[size_t(xp)]).c_str(), "tiny.fnt", kSodSpColor,
                                             kSodSpSpell0 + xp, kSodSpBottomRight, 0, kSodSpTextStyle));
            mod::NoteChange("SoD_SP: the creature window's spell rounds");
        }
        ++id;
        ++spell;
        x += 52;
    }
}

// createOkWidget GOG 0x5f6870: the border and iOKAY (hotkeys Escape and Enter).
void ViewArmyWindow::CreateOk() {
    Own(std::make_unique<BitmapBorder>(ui, 215, 237, 66, 32, kOkBorder, "Box64x30.pcx", kPictureBorder));
    Button* accept = Own(std::make_unique<Button>(ui, 216, 238, 64, 30, kAccept, "iOKAY.def", 0, 1, false, 0, kButtonStyle));
    accept->SetHotkey(1);
    accept->SetHotkey(28);
}

// createUpgradeWidget GOG 0x5f6ae0 (hotkey U).
void ViewArmyWindow::CreateUpgrade() {
    Own(std::make_unique<BitmapBorder>(ui, 74, 236, 48, 34, -1, "Box46x32.pcx", kPictureBorder));
    Button* b = Own(std::make_unique<Button>(ui, 75, 237, 46, 32, kUpgrade, "iViewCr.def", 0, 1, false, 0, kButtonStyle));
    b->SetHotkey(22);
}

// createDismissWidget GOG 0x5f6d50 (hotkey D).
void ViewArmyWindow::CreateDismiss() {
    Own(std::make_unique<BitmapBorder>(ui, 19, 236, 48, 34, -1, "Box46x32.pcx", kPictureBorder));
    Button* b = Own(std::make_unique<Button>(ui, 20, 237, 46, 32, kDismiss, "iViewCr2.def", 0, 1, false, 0, kButtonStyle));
    b->SetHotkey(32);
}

// The special-ability blurb (the constructors' textWidget at 20, 232). The constructors test the traits' pointer
// (special_ability), which every loaded row sets (an empty text too): the widget is always there.
// The Russian exe has more room for it in the battle stack's window only (RUS 0x5f4264).
void ViewArmyWindow::CreateAbility(const char* text, bool rus) {
    constexpr int kAbilityY = 232, kAbilityW = 192, kAbilityH = 41;
    constexpr int kRusAbilityY = 229, kRusAbilityW = 196, kRusAbilityH = 50;
    Own(std::make_unique<TextWidget>(ui, 20, rus ? kRusAbilityY : kAbilityY, rus ? kRusAbilityW : kAbilityW,
                                     rus ? kRusAbilityH : kAbilityH, text, "smalfont.fnt", 4, -1, 0, 0, kTextKind));
}

// createRolloverWidget (inlined): the VARBack strip.
void ViewArmyWindow::CreateRollover() {
    rolloverWidget = Own(std::make_unique<BitmapBackedTextWidget>(ui, 7, 285, 284, 19, nullptr, "smalfont.fnt",
                                                                  "VARBack.pcx", 1, kRollover, 1, 8));
}

void ViewArmyWindow::AddAll() {
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

// ---- the constructors ----

// TViewArmyWindow::TViewArmyWindow(int armyType, x0, y0, showOk) GOG 0x5f4210.
ViewArmyWindow::ViewArmyWindow(ScreenWorld& w, int creature, int x0, int y0, bool showOk)
    : AdvPopup(w, x0, y0, 298, 311, 0x12), armyType(creature), showingOkButton(showOk) {
    const game::CreatureInfo* info = Creature(w, creature);
    if (!info) {  // akCreatureTypeTraits[armyType] past the table
        w.Refuse(__LINE__);
        info = &(*w.heroTables->creatures)[0];
    }
    CreateBackground(nullptr);
    CreateName(info->namePlural.c_str());
    CreatePortrait(info->defName.c_str(), Alignment(w, creature, *info), 0);
    CreateAttack(info->attack, info->attack);
    CreateDefense(info->defence, info->defence);
    CreateShots(info->flags, info->shots, info->shots);
    CreateDamage(info->damageLow, info->damageHigh, nullptr);
    CreateHitpoints(info->hitPoints, info->hitPoints);
    CreateSpeed(info->speed, info->speed);
    if (showOk) CreateOk();
    CreateAbility(info->description.c_str());
    CreateRollover();
    influence = {-1, -1, -1};
    AddAll();
}

// TViewArmyWindow::TViewArmyWindow(group, iarmy, hero, town, x0, y0, upgrade, showDismiss, showOk, groupAlignments)
// GOG 0x5f3b50: the table's row copied and the hero's bonuses folded into the copy (hero::applyCreatureStatBonuses
// GOG 0x4e6120); the morale (armyGroup::getArmyMorale GOG 0x44b100 without the limits) and its description
// (armyGroup::getMoraleDescription GOG 0x44b960), the luck (armyGroup::getArmyLuck GOG 0x44b3c0, limited) and its
// description (armyGroup::getLuckDescription GOG 0x44c1c0); the upgrade button dimmed when the current player cannot
// pay getUpgradeCost GOG 0x54e750.
ViewArmyWindow::ViewArmyWindow(ScreenWorld& w, const town::ArmyRef& group, int slot, const game::HeroState* hero,
                               const game::TownState* town, int x0, int y0, int up, bool showDismiss, bool showOk,
                               bool groupAlignments)
    : AdvPopup(w, x0, y0, 298, 311, 0x12), showingOkButton(showOk) {
    armyType = group.types[slot];
    armySize = group.counts[slot];
    if (!showOk) {
        up = -1;
        showDismiss = false;
    }
    upgrade = up;
    const game::CreatureInfo* info = Creature(w, armyType);
    if (!info) {
        w.Refuse(__LINE__);
        info = &(*w.heroTables->creatures)[0];
    }
    ScreenContext sc(w);
    const combat::CreatureStats& table = sc.creatures[size_t(info - w.heroTables->creatures->data())];
    combat::CreatureStats traits = table;

    CreateBackground(hero);
    CreateName(ArmyName(w, armyType, 2));
    CreatePortrait(info->defName.c_str(), Alignment(w, armyType, *info), group.counts[slot]);
    if (hero && !combat::ApplyCreatureStatBonuses(*hero, armyType, traits, sc.c)) w.Refuse(__LINE__);
    CreateAttack(table.attack, traits.attack);
    CreateDefense(table.defence, traits.defence);
    CreateShots(traits.flags, traits.shots, traits.shots);
    CreateDamage(traits.damageLow, traits.damageHigh, hero);
    CreateHitpoints(table.hitPoints, traits.hitPoints);
    CreateSpeed(table.speed, traits.speed);

    const combat::LuckMoraleWorld towns = TownsOf(w);
    std::optional<combat::TownBuildings> ownTown;
    if (town) ownTown = BuildingsOf(*town);
    const combat::TownBuildings* tb = ownTown ? &*ownTown : nullptr;
    const MoraleTexts texts = MoraleTextsOf(w);
    // armyGroup::getArmyMorale(iarmy, hero, town, -1, groupAlignments, 0).
    int armyMorale = 0;
    if (!(traits.flags & kNoMorale)) {  // CTA no morale (the table row's attributes; the bonuses keep them)
        const std::optional<int32_t> m =
            combat::GroupMorale(group.types, hero, tb, nullptr, nullptr, false, groupAlignments, false, sc.c, towns);
        if (!m) w.Refuse(__LINE__);
        armyMorale = m.value_or(0);
        if ((armyType == 0x4e || armyType == 0x4f) && armyMorale < 1) armyMorale = 1;  // minotaurs
        if (hero && game::WearsArtifact(*hero, 0x54, *w.heroTables) && armyMorale > 0) armyMorale = 0;  // oppression
    }
    CreateMorale(armyMorale);
    const std::optional<std::string> md = GroupMoraleDescription(group.types, armyType, morale, hero, tb, nullptr,
                                                                 nullptr, -1, groupAlignments, texts, sc.c, towns);
    if (!md) w.Refuse(__LINE__);
    moraleHelp = md.value_or("");
    // armyGroup::getArmyLuck(iarmy, hero, town, -1, 1).
    const std::optional<int32_t> l = combat::GroupLuck(hero, tb, nullptr, nullptr, false, false, sc.c, towns);
    if (!l) w.Refuse(__LINE__);
    int armyLuck = l.value_or(0);
    if (armyType == 0x8a && armyLuck < 1) armyLuck = 1;  // halflings
    CreateLuck(std::clamp(armyLuck, -3, 3));
    const std::optional<std::string> ld =
        GroupLuckDescription(armyType, luck, hero, tb, nullptr, nullptr, -1, texts, sc.c, towns);
    if (!ld) w.Refuse(__LINE__);
    luckHelp = ld.value_or("");

    if (showOk) CreateOk();
    if (up != -1) {
        CreateUpgrade();
        showingUpgradeButton = true;
    }
    if (showDismiss) {
        CreateDismiss();
        showingDismissButton = true;
    } else if (up == -1) {
        CreateAbility(info->description.c_str());
    }
    CreateRollover();
    influence = {-1, -1, -1};
    AddAll();
    if (up != -1) {
        const std::optional<std::array<int32_t, 7>> cost =
            town::UpgradeCost(armyType, up, armySize, *w.heroTables->creatures);
        if (!cost) {
            w.Refuse(__LINE__);
            return;
        }
        const map::PlayerState& payer = w.game->players[size_t(w.currentPlayer)];
        for (int i = 0; i < 7; ++i)
            if (payer.resources[size_t(i)] < (*cost)[size_t(i)]) {
                WidgetSetStatus(kUpgrade, kStDimmed);
                break;
            }
    }
}

// TViewArmyWindow::TViewArmyWindow(const army*, x0, y0, showOk) GOG 0x5f3360: the stack's own traits (army +0x74)
// against the table's; the attack (army::getAdjustedAttack GOG 0x442410, the shooting one when the stack can shoot
// (army::canShoot GOG 0x4428f0) and the higher of the two), the defense (army::getAdjustedDefense GOG 0x442590 (0,
// 1)), the speed (army::getSpeed GOG 0x448cd0), the hit points left, the morale and luck as the stack keeps them with
// the owning group's descriptions (the battle's heroes, the defending town for side 1, the magic ground, the Angelic
// Alliance), the spells on it, and the Faerie Dragon's cast button when it is the stack's controller's turn outside the
// tactics phase and it still has its spell.
ViewArmyWindow::ViewArmyWindow(ScreenWorld& w, const combat::Battle& b, combat::StackRef ref, int x0, int y0,
                               bool showOk, const combat::CombatContext& c, const combat::LuckMoraleWorld& towns)
    : AdvPopup(w, x0, y0, 298, 311, 0x12), showingOkButton(showOk) {
    const combat::BattleStack& s = b.stacks[size_t(ref.side)][size_t(ref.index)];
    armyType = s.type;
    armySize = s.count;
    const combat::CreatureStats& stack = s.info;
    const game::CreatureInfo* info = Creature(w, s.type);
    // A type outside the table (oor-battle): createPortraitWidget's g_creatureBackgroundNames[townType + 1] with the
    // row's town - for -596 a pointer, the read lands far past the image (0x02002730: unmapped on the stand, the
    // heap in a game): no game state determines it, so it stays refused (re/notes/oor-battle.md).
    if (!info || s.side < 0 || s.side > 1) {
        w.Refuse(__LINE__);
        info = &(*w.heroTables->creatures)[0];
    }
    const combat::CreatureStats type = combat::StatsFromInfo(*info);
    const std::optional<bool> shooting = combat::CanShoot(b, ref, combat::StackRef{}, c);
    if (!shooting) w.Refuse(__LINE__);
    std::optional<int32_t> attack = combat::AdjustedAttack(s, nullptr, shooting.value_or(false), c);
    const int32_t defense = combat::AdjustedDefense(s, nullptr, true, c);
    // HD+ (NOPs at 0x5f37ea, 0x5f37f8, 0x5f3800): the shooting attack alone, not the higher of the two.
    if (attack && shooting.value_or(false) && !mod::Current().hd.plus) {
        const std::optional<int32_t> melee = combat::AdjustedAttack(s, nullptr, false, c);
        attack = melee ? std::optional<int32_t>(std::max(*attack, *melee)) : std::nullopt;
    }
    if (!attack) w.Refuse(__LINE__);

    const game::HeroState* controller = combat::Controller(s, b.field);
    CreateBackground(controller);
    CreateName(ArmyName(w, s.type, s.count));
    CreatePortrait(info->defName.c_str(), stack.town, s.count);
    CreateAttack(type.attack, attack.value_or(0));
    CreateDefense(type.defence, defense);
    CreateShots(stack.flags, type.shots, stack.shots);
    CreateDamage(stack.damageLow, stack.damageHigh, controller);
    CreateHitpoints(type.hitPoints, stack.hitPoints);
    CreateHitpointsLeft(stack.hitPoints - s.healthLost);
    CreateSpeed(type.speed, combat::StackSpeed(s));

    CreateMorale(s.morale);
    // Inlined here: army::getOwner GOG 0x4426d0 (the owning side's hero), army::getOwningSide (the stack's side).
    const int side = s.side & 1;
    const game::HeroState* own = b.field.heroes[size_t(side)];
    const game::HeroState* enemyHero = b.field.heroes[size_t(1 - side)];
    if (!b.hasArmyGroup[size_t(side)]) w.Refuse(__LINE__);  // m_armyGroups[side] null
    const int32_t* enemies = b.hasArmyGroup[size_t(1 - side)] ? b.armyGroupTypes[size_t(1 - side)].data() : nullptr;
    std::optional<combat::TownBuildings> ownTown;
    if (side == 1 && b.field.hasTown) {
        combat::TownBuildings t;
        t.type = b.field.townType;
        t.built[0] = uint32_t(b.field.townBuilt);
        t.built[1] = uint32_t(b.field.townBuilt >> 32);
        t.built2[0] = uint32_t(b.field.townBuilt2);
        t.built2[1] = uint32_t(b.field.townBuilt2 >> 32);
        ownTown = t;
    }
    const combat::TownBuildings* tb = ownTown ? &*ownTown : nullptr;
    const MoraleTexts texts = MoraleTextsOf(w);
    const std::optional<std::string> md =
        GroupMoraleDescription(b.armyGroupTypes[size_t(side)].data(), s.type, morale, own, tb, enemyHero, enemies,
                               b.field.specialTerrain, b.angelicAlliance[size_t(side)] != 0, texts, c, towns);
    if (!md) w.Refuse(__LINE__);
    moraleHelp += md.value_or("");
    CreateLuck(s.luck);
    const std::optional<std::string> ld =
        GroupLuckDescription(s.type, luck, own, tb, enemyHero, enemies, b.field.specialTerrain, texts, c, towns);
    if (!ld) w.Refuse(__LINE__);
    luckHelp += ld.value_or("");

    CreateSpellInfluence(s);
    if (showOk) CreateOk();
    CreateRollover();
    // SoD_SP's Development (LoHook 0x5f3d60): the cast button only for the stack whose turn it is, not for every
    // Faerie Dragon of its side.
    const bool othersTurn = mod::SodSp(&mod::Options::SodSp::development) &&
                            (b.activeStack.side != ref.side || b.activeStack.index != ref.index);
    if (showOk && combat::ControllingSide(s) == b.currentActiveSide && s.type == kFaerieDragon &&
        stack.spellCharges > 0 && !b.tacticsPhase && !othersTurn) {
        // SoD_SP moves both to the left (its writes 0x5f3d9f, 0x5f3da4, 0x5f3df5, 0x5f3dfa).
        const bool moved = mod::SodSpLoaded();
        Own(std::make_unique<BitmapBorder>(ui, moved ? kSodSpCastX : 74, moved ? kSodSpCastY : 236, 48, 34, -1,
                                           "Box46x32.pcx", kPictureBorder));
        if (mod::SodSpLoaded()) {  // SoD_SP (LoHook 0x5f3dd2): the ability's text beside the button
            Own(std::make_unique<TextWidget>(ui, kSodSpAbilityX, kSodSpAbilityY, kSodSpAbilityW, kSodSpAbilityH,
                                             info->description.c_str(), "smalfont.fnt", kSodSpColor, -1, 0, 0,
                                             kSodSpTextStyle));
            mod::NoteChange("SoD_SP: the Faerie Dragon's ability text beside its cast button");
        }
        Own(std::make_unique<FuncButton>(ui, moved ? kSodSpCastX : 75, moved ? kSodSpCastY : 237, 48, 36, kOk, "icm005.def", &CastSpellHandler, 0, 1));
    } else {
        CreateAbility(info->description.c_str(), mod::Current().russianPlaces);
    }
    AddAll();
}

// ---- input ----

// convertID2HelpID GOG 0x5f46c0.
int ViewArmyWindow::HelpId(int id) {
    if (id < 0) return -1;
    switch (id) {
    case kName: return 0;
    case kNumber: return 1;
    case kAttackLabel: case kAttack: return 2;
    case kDefenseLabel: case kDefense: return 3;
    case kShotsLabel: case kShots: return 4;
    case kDamageLabel: case kDamage: return 5;
    case kHealthLabel: case kHealth: return 6;
    case kHealthLeftLabel: case kHealthLeft: return 7;
    case kSpeedLabel: return 7;  // the original's (the speed label shows the hit points left's help)
    case kSpeed: return 8;
    case kMorale: return 9;
    case kLuck: return 10;
    case kSpell0: case kSpell1: case kSpell2: return 11;
    case kDismiss: return 12;
    case kUpgrade: return 13;
    case kAccept: return 14;
    case kOk: return 15;
    default: break;
    }
    if (!SodSpNumbers()) return -1;  // SoD_SP's LoHook 0x5f4b05: its numbers have their icons' help
    if (id == kSodSpMorale) return kMoraleHelpId;
    if (id == kSodSpLuck) return kLuckHelpId;
    return id >= kSodSpSpell0 && id < kSodSpSpell0 + kSodSpSpells ? kSpellRoundsHelpId : -1;
}

const char* ViewArmyWindow::Help(int helpId, bool rclick) const {
    if (helpId == kCastHelpId && mod::SodSpLoaded()) {  // SoD_SP (LoHooks 0x5f4c99, 0x5f5320): the combat bar's spell button's
        mod::NoteChange("SoD_SP: the cast button's help");
        return HelpText(world.db->texts, kHelpBlockCombatWindow, kCombatSpellHelp, false);  // the short text both times
    }
    if (helpId == 15)  // g_viewArmyHelp[15] is g_mineDescriptions[0], [1]
        return TextLine(world.db->texts, game::TextFileId::MineNames, rclick ? 1 : 0);
    return HelpText(world.db->texts, kHelpBlockViewArmy, helpId, rclick);
}

// doModal GOG 0x5f47f0.
void ViewArmyWindow::RunModal() {
    // Inlined here: GameTime::get GOG 0x4f82e0 (Ui::Time).
    ui.timers[0] = ui.Time() + kDelay;
    if (!world.LocalHuman(world.currentPlayer)) {
        if (Widget* action = GetWidget(kUpgrade)) action->Enable(false);
        if (Widget* action = GetWidget(kDismiss)) action->Enable(false);
    }
    DoModal(false);
}

// SoD_SP's LoHook 0x5f50f8: a left click on the morale or the luck (the icon or the number) opens its description, with
// the value's picture. A value of 0 shows the luck's "no modifiers" line for the morale too, as SoD_SP does.
void ViewArmyWindow::SodSpExplain(int id) {
    const bool isMorale = id == kMorale || id == kSodSpMorale;
    if (!isMorale && id != kLuck && id != kSodSpLuck) return;
    constexpr int kMoraleTexts = 7, kLuckTexts = 6, kHeading = 3, kNoLuckModifiers = 18, kGood = 0, kNeutral = 1, kBad = 2;
    constexpr int kGoodMorale = 14, kBadMorale = 15, kGoodLuck = 11, kBadLuck = 12;  // normalDialog's pictures
    const game::GameTexts& tx = world.db->texts;
    const int value = isMorale ? morale : luck, block = isMorale ? kMoraleTexts : kLuckTexts;
    constexpr size_t kHeadingSize = 4096;
    char heading[kHeadingSize];
    std::snprintf(heading, sizeof heading, ArrayText(tx, block, kHeading),
                  ArrayText(tx, block, value > 0 ? kGood : value == 0 ? kNeutral : kBad));
    NormalDialogArgs a;
    a.text = heading;
    a.text += value == 0 ? std::string(ArrayText(tx, kLuckTexts, kNoLuckModifiers)) : isMorale ? moraleHelp : luckHelp;
    a.type = 1;
    a.res1 = isMorale ? (value > 0 ? kGoodMorale : kBadMorale) : (value > 0 ? kGoodLuck : kBadLuck);
    a.extra1 = value < 0 ? -value : value;
    world.host->NormalDialog(a);
    mod::NoteChange("SoD_SP: a left click explains the creature's morale or luck");
}

// windowHandler GOG 0x5f4850: the right-click help (the morale and luck boxes built here), the upgrade and dismiss
// prompts, the rollover strip (the spells' durations), then the sprite's animation.
int ViewArmyWindow::WindowHandler(Message& msg) {
    ui.host->PollSound();
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    bool exitFlag = false;
    if (msg.qualifier & kModRight) {
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            const int helpId = HelpId(msg.codeY);
            int resType = -1;
            std::string text;
            const game::GameTexts& tx = world.db->texts;
            // Inlined here: formatString GOG 0x50c600 (head's snprintf of the morale and luck headings)
            auto head = [](const char* format, const char* arg) {
                char buffer[4096];
                std::snprintf(buffer, sizeof buffer, format, arg);
                return std::string(buffer);
            };
            if (helpId == kMoraleHelpId) {
                const int line = morale > 0 ? 0 : morale == 0 ? 1 : 2;
                text = head(ArrayText(tx, 7, 3), ArrayText(tx, 7, line));
                resType = 14 + line;
                text += moraleHelp.empty() ? std::string(ArrayText(tx, 7, 23)) : moraleHelp;
            } else if (helpId == kLuckHelpId) {
                const int line = luck > 0 ? 0 : luck == 0 ? 1 : 2;
                text = head(ArrayText(tx, 6, 3), ArrayText(tx, 6, line));
                resType = 11 + line;
                text += luckHelp.empty() ? std::string(ArrayText(tx, 6, 18)) : luckHelp;
            } else if (helpId >= 0) {
                text = Help(helpId, true);
            }
            if (!text.empty()) {
                NormalDialogArgs a;
                a.text = text;
                a.type = 4;
                a.res1 = resType;
                world.host->NormalDialog(a);
            }
        }
    } else if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvDeselect) {
            if (mod::SodSpLoaded()) SodSpExplain(msg.codeY);
            switch (msg.codeY) {
            case kUpgrade: {
                const std::optional<std::array<int32_t, 7>> cost =
                    town::UpgradeCost(armyType, upgrade, armySize, *world.heroTables->creatures);
                if (!cost) {
                    world.Refuse(__LINE__);
                    break;
                }
                int resource = kGems;
                for (; resource >= 0; --resource)
                    if ((*cost)[size_t(resource)] > 0) break;
                NormalDialogArgs a;
                a.text = world.General(kTextUpgradePrompt);
                a.type = 2;
                a.res1 = kGold;
                a.extra1 = (*cost)[kGold];
                a.res2 = resource;
                a.extra2 = resource >= 0 ? (*cost)[size_t(resource)] : 0;
                world.host->NormalDialog(a);
                if (ui.wm->dialogReturn == 0x7805) exitFlag = true;
                break;
            }
            case kDismiss: {
                NormalDialogArgs a;
                a.text = world.General(kTextDismissPrompt);
                a.type = 2;
                world.host->NormalDialog(a);
                if (ui.wm->dialogReturn == 0x7805) exitFlag = true;
                break;
            }
            case kAccept:
                exitFlag = true;
                break;
            default:
                break;
            }
        }
    } else if (msg.id == kMsgMouseMove) {
        int hoverId = FindWidget(msg.mouseX, msg.mouseY);
        if (hoverId != world.viewArmyHover) {
            const char* rollover = "";
            world.viewArmyHover = hoverId;
            if (hoverId != -1) {
                world.host->SetPointer(1, 0);
                // SoD_SP (LoHook 0x5f522a): over its numbers the icon's own line; the latch keeps the number's id.
                if (SodSpNumbers()) {
                    if (hoverId >= kSodSpSpell0 && hoverId < kSodSpSpell0 + kSodSpSpells) hoverId = kSpell0 + hoverId - kSodSpSpell0;
                    if (hoverId == kSodSpMorale) hoverId = kMorale;
                    if (hoverId == kSodSpLuck) hoverId = kLuck;
                }
                const int helpId = HelpId(hoverId);
                if (helpId >= 0) {
                    const int k = hoverId - kSpell0;
                    if (hoverId >= kSpell0 && hoverId <= kSpell2 && influence[size_t(k)] != -1) {
                        const int spell = influence[size_t(k)];
                        const auto& spells = world.db->spells;
                        if (spell < 0 || size_t(spell) >= spells.size()) {  // akSpellTraits past the table
                            world.Refuse(__LINE__);
                        } else {
                            const char* name = spells[size_t(spell)].name.c_str();
                            char buffer[4096];
                            const char* what = spell == kSpellBind              ? world.General(kTextSpellBind)
                                               : spell == kSpellBerserk         ? world.General(kTextSpellBerserk)
                                               : spell == kSpellDisruptingRay ? world.General(kTextSpellDisruptingRay)
                                                                                 : nullptr;
                            if (what)
                                std::snprintf(buffer, sizeof buffer, world.General(kTextSpellForever), name, what);
                            else
                                std::snprintf(buffer, sizeof buffer, world.General(kTextSpellRounds), name,
                                              duration[size_t(k)]);
                            rollover = world.G(buffer).c_str();
                        }
                    } else {
                        rollover = Help(helpId, false);
                    }
                }
            } else {
                world.host->SetPointer(0, 0);
            }
            rolloverWidget->SetText(rollover);
            DrawWindow(false, kRollover, kRollover);
            ui.wm->UpdateScreen(x + rolloverWidget->x, y + rolloverWidget->y, rolloverWidget->width,
                                rolloverWidget->height);
        }
    }
    if (exitFlag) {
        msg.id = kMsgWidget;
        ui.wm->dialogReturn = msg.codeY;
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        return kForward;
    }
    if (ui.IsPast(ui.timers[0])) {
        if (IsSiegeWeapon(armyType))
            spriteWidget->NextRandomSiegeEngineFrame(*ui.rng);
        else
            spriteWidget->NextRandomFrame(*ui.rng);
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        const long lag = static_cast<long>(ui.Time() - ui.timers[0]);
        ui.timers[0] += uint32_t(kDelay > lag ? kDelay : lag);
    }
    return kConsume;
}

// ---- the callers ----

void HdViewArmyArguments(const std::vector<game::HeroState>& heroes, const town::ArmyRef& group, const game::TownState* town,
                         int localPlayer, const game::HeroState*& hero, bool& showDismiss) {
    if (!hero && town)
        for (const int32_t id : {town->visitingHero, town->garrisonHero})
            if (id >= 0 && size_t(id) < heroes.size() && group.types == heroes[size_t(id)].armyTypes) hero = &heroes[size_t(id)];
    if (!hero) return;
    int armies = 0;
    for (int slot = 0; slot < game::kArmySlotCount; ++slot) armies += group.types[slot] != -1 ? 1 : 0;
    showDismiss = hero->owner == localPlayer && armies > 1;
}

// game::viewArmy GOG 0x4c6c50.
void ViewArmy(ScreenWorld& w, const town::ArmyRef& group, int slot, const game::HeroState* hero,
              const game::TownState* town, int x, int y, bool showDismiss, bool quickView) {
    const std::optional<int32_t> up = town::ViewArmyUpgrade(group, slot, hero, town, w.game->mapKind,
                                                            *w.heroTables->creatures, *w.heroTables->specialties,
                                                            w.heroTables->specialtiesPast);
    if (!up) {
        w.Refuse(__LINE__);
        return;
    }
    // playerData::hasGivenArtifact(ARTIFACT_ANGELIC_ALLIANCE) of the town's owner, else of the hero's owner, else the
    // hero's own.
    std::optional<bool> alliance = false;
    if (town) {
        if (town->owner >= 0) alliance = adv::HasGivenArtifact(*w.game, town->owner, kAngelicAlliance, *w.heroTables);
    } else if (hero) {
        if (hero->owner >= 0)
            alliance = adv::HasGivenArtifact(*w.game, hero->owner, kAngelicAlliance, *w.heroTables);
        else
            alliance = game::WearsArtifact(*hero, kAngelicAlliance, *w.heroTables);
    }
    if (!alliance) {
        w.Refuse(__LINE__);
        return;
    }
    const int32_t type = group.types[slot], count = group.counts[slot];
    int dialogReturn = 0;
    {
        ViewArmyWindow window(w, group, slot, hero, town, x, y, *up, showDismiss, !quickView, *alliance);
        if (quickView) {
            w.ui->wm->DoQuickView(&window);
            return;
        }
        window.RunModal();
        dialogReturn = w.ui->wm->dialogReturn;
    }
    (void)type;
    (void)count;
    if (town::ViewArmyResult(group, slot, *up, dialogReturn, w.game->players[size_t(w.currentPlayer)],
                             *w.heroTables->creatures) != 0)
        w.Refuse(__LINE__);
}

void ViewCreature(ScreenWorld& w, int creature, int x, int y, bool showOk, bool quickView, bool center) {
    ViewArmyWindow window(w, creature, x, y, showOk);
    if (center) window.CenterWindow(-1, -1);
    if (quickView)
        w.ui->wm->DoQuickView(&window);
    else
        window.RunModal();
}

std::pair<int, int> BattleArmyPlace(int refX, int refY) {
    // The window's middle over the stack, and the last place where it is still whole on 800x600.
    constexpr int kMiddleX = 149, kMiddleY = 140, kLastX = 502, kLastY = 275;
    const ScreenLayout& l = Layout();
    return {std::clamp(refX - kMiddleX, -l.centerX, l.centerX + kLastX),
            std::clamp(refY - kMiddleY, -l.centerY, l.centerY + kLastY)};
}

// combatManager::viewArmy GOG 0x468860.
bool ViewBattleArmy(ScreenWorld& w, const combat::Battle& b, combat::StackRef stack, int refX, int refY,
                    bool quickView, const combat::CombatContext& c, const combat::LuckMoraleWorld& towns) {
    const ScreenLayout& screen = Layout();
    const auto [x, y] = BattleArmyPlace(refX, refY);
    // From the centred 800x600's corner, not the combat's.
    if (!screen.Original()) w.ui->wm->placeNext = std::make_pair(x + screen.centerX, y + screen.centerY);
    ViewArmyWindow window(w, b, stack, x, y, !quickView, c, towns);
    if (quickView) {
        w.ui->wm->DoQuickView(&window);
        return false;
    }
    window.RunModal();
    // not called here: combatManager::initiateSpell GOG 0x59ec50 - by design: true on the cast button; the caller
    // (app/combat.cpp's viewArmy) calls CombatManager::InitiateSpell(faerieDragonSpell, 1), then order 1 -> 10.
    return w.ui->wm->dialogReturn == ViewArmyWindow::kOk;
}

}  // namespace h3::ui::screens
