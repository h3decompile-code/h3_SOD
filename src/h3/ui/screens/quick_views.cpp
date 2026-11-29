#include "h3/ui/screens/quick_views.h"

#include <cstdio>
#include <string>

#include "h3/map/player_record.h"
#include "h3/adv/ai_equip.h"
#include "h3/adv/economy.h"
#include "h3/adv/object_visit.h"
#include "h3/core/crt.h"
#include "h3/game/hero_skills.h"
#include "h3/game/victory.h"
#include "h3/map/quest_texts.h"
#include "h3/town/recruit.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/thieves_guild.h"

namespace h3::ui::screens {
using namespace hero_screen_ids;  // Bld, kCreatureIconFrame0 (hero_screen.h)
namespace {
// g_skillLoc 0x640688: the primary skills' values in the hero window.
constexpr int kSkillLoc[4][2] = {{74, 62}, {101, 62}, {129, 62}, {157, 62}};
// g_armyPos 0x682378 (the hero window) and g_quickTownArmyPositions 0x6823b8 (the town window): the same places.
constexpr int kArmyPos[7][2] = {{45, 84}, {81, 84}, {117, 84}, {27, 132}, {63, 132}, {99, 132}, {135, 132}};
constexpr int kDisguiseAdvanced = 2, kDisguiseExpert = 3;
constexpr int kMonsterCountMask = 0xfff, kMonsterNeverFlees = 0x20000;  // a monster cell's setup (H3MapitemMonster)
constexpr int kFortId = Raw(Bld::Fort), kCitadelId = Raw(Bld::Citadel), kCastleId = Raw(Bld::Castle),
              kTownHallId = Raw(Bld::TownHall), kCityHallId = Raw(Bld::CityHall), kCapitolId = Raw(Bld::Capitol),
              kSiloId = Raw(Bld::ResourceSilo), kGold = Raw(content::Resource::Gold);
constexpr int kTextQuickJoin = 244, kTextQuickJoinCost = 245, kTextQuickFlee = 246, kTextQuickAttack = 247;
constexpr int kArrayArmySizes = 14;  // Arraytxt block: gArmySizeNames
constexpr int kScreenW = 800, kScreenH = 600, kWhite = 4;  // kWhite: font::WHITE
bool Built(const game::TownState& t, int id, bool included) {
    return ((included ? t.builtIncluded : t.built) >> id) & 1;
}

// armyGroup::getArmySizeName 0x44ade0 (count, form): Arraytxt's army sizes, 9 rows of 3 forms.
const char* ArmySizeName(const ScreenWorld& w, int count, int form) {
    static const int kLimits[8] = {5, 10, 20, 50, 100, 250, 500, 1000};
    int row = 8;
    for (int i = 0; i < 8; ++i)
        if (count < kLimits[i]) {
            row = i;
            break;
        }
    return ArrayText(w.db->texts, kArrayArmySizes, row * 3 + form);
}

// The army count's text in the quick windows: the number below 10000, else thousands with "k".
std::string CountText(int count) {
    char buf[32];
    if (count < 10000)
        std::snprintf(buf, sizeof buf, "%d", count);
    else
        std::snprintf(buf, sizeof buf, "%dk", count / 1000);
    return buf;
}

int AiValue(const QuickViewWorld& w, int creature) {
    const auto& c = *w.screens->heroTables->creatures;
    if (creature == -1) return w.aiValueBeforeTable;
    if (creature < 0 || size_t(creature) >= c.size()) {
        w.screens->Refuse(__LINE__);  // a creature past the table: the original reads on
        return 0;
    }
    return c[size_t(creature)].aiValue;
}

// game::getAlignment(creature): the creature's town (none for the base elementals in RoE).
int Alignment(const QuickViewWorld& w, int creature) {
    if (w.screens->game->mapKind == 0 && creature >= 0x70 && creature <= 0x73) return -1;
    return (*w.screens->heroTables->creatures)[size_t(creature)].town;
}

int Limit(int lo, int v, int hi) { return v < lo ? lo : v > hi ? hi : v; }

uint32_t PointOf(int x, int y, int z) {
    return (uint32_t(x) & 0x3ff) | (uint32_t(y) & 0x3ff) << 16 | (uint32_t(z) & 0xf) << 26;
}
}  // namespace

// ---- TQuickHeroWindow ----

// TQuickHeroWindow::TQuickHeroWindow GOG 0x52ead0.
QuickHeroWindow::QuickHeroWindow(const QuickViewWorld& qw, const game::HeroState& hero, int viewLevel)
    : Window(*qw.screens->ui, 200, 200, 194, 186, 0x12) {
    // heroWindow::heroWindow 0x5fe9f0, bitmapBorder::bitmapBorder 0x4502d0, iconWidget::iconWidget 0x4ea720,
    // textWidget::textWidget 0x5bc280: our Window and widgets; the widget vector's reserve / push_back 0x404140,
    // 0x54d120 its std::vector; the count's ostrstream (ios_base 0x4515c0) is snprintf here; armyGroup::getNumArmies
    // 0x44acc0 and game::getLocalPlayerGamePos 0x4cea20 (the world's localPlayer) inlined.
    const ScreenWorld& w = *qw.screens;
    widgets.reserve(25);
    BitmapBorder* background = Own(std::make_unique<BitmapBorder>(ui, 0, 0, 194, 186, kBackground, "heroqvbk.pcx", 0x800));
    background->SetPlayerColors(hero.owner >= 0 ? hero.owner : w.localPlayer);
    Own(std::make_unique<BitmapBorder>(ui, 12, 13, 58, 64, kPortrait,
                                       w.Portrait(hero.picture, true), 0x800));
    const std::string name = game::HeroNameText(hero);
    Own(std::make_unique<TextWidget>(ui, 75, 13, 107, 17, name.c_str(), "smalfont.fnt", kWhite, kName, 0, 0, 8));
    if (viewLevel >= kViewAll) {
        int id = kPrimary1;
        for (int stat = 0; stat < 4; ++stat) {
            char buf[16];
            std::snprintf(buf, sizeof buf, "%d", PrimarySkill(hero, stat));  // hero::getPrimarySkill
            Own(std::make_unique<TextWidget>(ui, kSkillLoc[stat][0], kSkillLoc[stat][1], 23, 16, buf, "smalfont.fnt", kWhite,
                                             id++, 1, 0, 8));
        }
        char mana[16];
        std::snprintf(mana, sizeof mana, "%d", hero.spellPoints);
        Own(std::make_unique<TextWidget>(ui, 154, 104, 27, 13, mana, "tiny.fnt", kWhite, kMana, 1, 0, 8));
        const int morale = Limit(-3, w.HeroMorale(hero), 3);  // hero::getMorale(0, 0, 1)
        Own(std::make_unique<IconWidget>(ui, 14, 86, 22, 12, kMorale, "imrl22.def", morale + 3, 0, false, 0, 0x10));
        const int luck = Limit(-3, w.HeroLuck(hero), 3);  // hero::getLuck(0, 0, 1)
        Own(std::make_unique<IconWidget>(ui, 14, 103, 22, 12, kLuck, "ilck22.def", luck + 3, 0, false, 0, 0x10));
    }
    int armies = 0;  // armyGroup::getNumArmies
    for (int slot = 0; slot < game::kArmySlotCount; ++slot) armies += hero.armyTypes[slot] != -1 ? 1 : 0;
    if (viewLevel >= kViewSome && armies > 0) {
        int disguise = -1;
        const int level = hero.disguisePower;  // m_disguiseLevel
        if (level != -1 && level <= kDisguiseAdvanced) {
            // The slot ordinal is compared with -1 (always unequal), not the creature: an empty slot takes part too.
            for (int slot = 0; slot < game::kArmySlotCount; ++slot) {
                const int creature = hero.armyTypes[slot];
                if (disguise == -1 || AiValue(qw, creature) > AiValue(qw, disguise)) disguise = creature;
            }
        } else if (level == kDisguiseExpert) {
            int creature = w.game->mapKind ? 145 : 118;  // kNumCreatureTypes
            const int owner = hero.owner;
            while (creature--) {
                const int townType = Alignment(qw, creature);
                const int alignment = owner >= 0 ? qw.alignment[size_t(owner & 7)] : -1;
                if (townType == alignment && (disguise == -1 || AiValue(qw, creature) > AiValue(qw, disguise)))
                    disguise = creature;
            }
        }
        int id = kArmy1, display = 0;
        for (int slot = 0; slot < game::kArmySlotCount; ++slot) {
            int creature = hero.armyTypes[slot];
            if (creature == -1) continue;
            if (disguise != -1) creature = disguise;
            Own(std::make_unique<IconWidget>(ui, kArmyPos[display][0], kArmyPos[display][1], 32, 32, id++, "cprsmall.def",
                                             creature + kCreatureIconFrame0, 0, false, 0, 0x10));
            const int count = level >= kDisguiseAdvanced ? 0 : hero.armyCounts[slot];
            const std::string text = viewLevel >= kViewAll ? CountText(count) : std::string(ArmySizeName(w, count, 0));
            Own(std::make_unique<TextWidget>(ui, kArmyPos[display][0], kArmyPos[display][1] + 34, 32, 11, text.c_str(),
                                             "tiny.fnt", kWhite, id++, 1, 0, 8));
            ++display;
        }
    }
    for (Widget* wd : widgets)
        if (wd) AddWidget(wd, -1);
}

// TQuickHeroWindow::~TQuickHeroWindow GOG 0x52f3d0 (heroWindow::~heroWindow 0x5fea80: Window's destructor).
QuickHeroWindow::~QuickHeroWindow() { DeleteWidgets(); }

// ---- TQuickTownWindow ----

// TQuickTownWindow::TQuickTownWindow(town, viewLevel) GOG 0x530120.
QuickTownWindow::QuickTownWindow(const QuickViewWorld& qw, const game::TownState& town, int viewLevel)
    : Window(*qw.screens->ui, 200, 200, 194, 186, 0x12), world_(qw) {
    // heroWindow::heroWindow 0x5fe9f0, bitmapBorder::bitmapBorder 0x4502d0, iconWidget::iconWidget 0x4ea720,
    // textWidget::textWidget 0x5bc280: our Window and widgets; the widget vector's reserve / push_back 0x404140,
    // 0x54d120 its std::vector; the count's ostrstream (ios_base 0x4515c0) is snprintf here; armyGroup::getNumArmies
    // 0x44acc0 and game::getLocalPlayerGamePos 0x4cea20 (the world's localPlayer) inlined.
    // town::getPortraitFrame 0x5bd700 and town::getSiloIncome 0x5c1280: game::TownPortraitFrame, adv::TownSiloIncome.
    const ScreenWorld& w = *qw.screens;
    widgets.reserve(25);
    BitmapBorder* background = Own(std::make_unique<BitmapBorder>(ui, 0, 0, 194, 186, kBackground, "townqvbk.pcx", 0x800));
    background->SetPlayerColors(town.owner != -1 ? town.owner : w.localPlayer);
    const int frame = game::TownPortraitFrame(town, false);
    Own(std::make_unique<IconWidget>(ui, 12, 13, 58, 64, kPortrait, "itpt.def", frame, 0, false, 0, 0x10));
    Own(std::make_unique<TextWidget>(ui, 75, 12, 107, 16, town.name.c_str(), "smalfont.fnt", kWhite, kName, 0, 0, 8));
    int hallLevel;
    if (Built(town, kTownHallId, false))
        hallLevel = 1;
    else if (Built(town, kCityHallId, false))
        hallLevel = 2;
    else if (Built(town, kCapitolId, false))  // town::isCapitol
        hallLevel = 3;
    else
        hallLevel = 0;
    // g_townSizeNames[hallLevel] is copied into a string the window does not show.
    if (viewLevel >= kViewAll) {
        Own(std::make_unique<IconWidget>(ui, 76, 42, 34, 34, kHallLevel, "itmtls.def", hallLevel, 0, false, 0, 0x10));
        if (town.garrisonHero != -1)
            Own(std::make_unique<BitmapBorder>(ui, 158, 86, 22, 30, kGarrisonHero, "townqkgh.pcx", 0x800));
        if (Built(town, kSiloId, true)) {
            const std::array<int32_t, 7>* siloRow = adv::TownSiloIncome(town);
            if (!siloRow) {
                w.Refuse(__LINE__);  // g_siloIncome[type] past the table
            } else {
                const std::array<int32_t, 7>& silo = *siloRow;
                int resource[3] = {0, 0, 0};
                int count = 0;
                for (resource[0] = 0; resource[0] <= 6; ++resource[0])
                    if (silo[size_t(resource[0])]) {
                        ++count;
                        if (count < 3) resource[count] = resource[0];
                        else w.Refuse(__LINE__);  // a third resource writes past the array
                    }
                if (count == 2) {
                    Own(std::make_unique<IconWidget>(ui, 15, 86, 20, 18, kResourceBonus, "smalres.def", resource[1], 0, false,
                                                     0, 0x10));
                    Own(std::make_unique<IconWidget>(ui, 15, 98, 20, 18, kResourceBonus, "smalres.def", resource[2], 0, false,
                                                     0, 0x10));
                } else if (count == 1) {
                    Own(std::make_unique<IconWidget>(ui, 15, 92, 22, 18, kResourceBonus, "smalres.def", resource[1], 0, false,
                                                     0, 0x10));
                }
            }
        }
        char gold[16];
        std::snprintf(gold, sizeof gold, "%d", int(int16_t(adv::GoldIncome(town, true))));  // town::getGoldIncome(1)
        Own(std::make_unique<TextWidget>(ui, 153, 65, 27, 11, gold, "tiny.fnt", kWhite, kGoldPerDay, 1, 0, 8));
    }
    int castleLevel;
    if (Built(town, kFortId, false))
        castleLevel = 0;
    else if (Built(town, kCitadelId, false))
        castleLevel = 1;
    else if (Built(town, kCastleId, false))
        castleLevel = 2;
    else
        castleLevel = 3;
    Own(std::make_unique<IconWidget>(ui, 114, 42, 34, 34, kCastleLevel, "itmcls.def", castleLevel, 0, false, 0, 0x10));
    // town::getArmy GOG 0x5c1460: the garrison hero's army when there is one.
    if (town.garrisonHero >= 0) {
        if (size_t(town.garrisonHero) >= w.game->heroes.size()) {
            w.Refuse(__LINE__);
        } else {
            const game::HeroState& h = w.game->heroes[size_t(town.garrisonHero)];
            InitializeArmyDisplay(h.armyTypes, h.armyCounts, viewLevel);
        }
    } else {
        InitializeArmyDisplay(town.garrisonTypes, town.garrisonCounts, viewLevel);
    }
    for (Widget* wd : widgets)
        if (wd) AddWidget(wd, -1);
}

// TQuickTownWindow::TQuickTownWindow(garrison, viewLevel) GOG 0x5307d0: the frame is 188 x 182, the background
// 194 x 186 (both as the original sizes them); objnames.txt's line 33 as the name.
QuickTownWindow::QuickTownWindow(const QuickViewWorld& qw, const map::Garrison& garrison, int viewLevel)
    : Window(*qw.screens->ui, 200, 200, 188, 182, 0x12), world_(qw) {
    // heroWindow::heroWindow 0x5fe9f0, bitmapBorder 0x4502d0, textWidget 0x5bc280, push_back 0x54d120: ours.
    const ScreenWorld& w = *qw.screens;
    Own(std::make_unique<BitmapBorder>(ui, 0, 0, 194, 186, kBackground, "townqvbk.pcx", 0x800));
    Own(std::make_unique<TextWidget>(ui, 77, 13, 110, 24, TextLine(w.db->texts, game::TextFileId::AdvObjNames, 33),
                                     "smalfont.fnt", kWhite, kName, 0, 0, 8));
    InitializeArmyDisplay(garrison.army.types, garrison.army.counts, viewLevel);
    for (Widget* wd : widgets)
        if (wd) AddWidget(wd, -1);
}

// TQuickTownWindow::~TQuickTownWindow GOG 0x530920 (heroWindow::~heroWindow 0x5fea80: Window's destructor).
QuickTownWindow::~QuickTownWindow() { DeleteWidgets(); }

// TQuickTownWindow::initializeArmyDisplay GOG 0x530990: the sizes' texts take ids only at the army-sizes level (the
// numbers of the full view have id -1).
void QuickTownWindow::InitializeArmyDisplay(const int32_t types[game::kArmySlotCount], const int32_t counts[game::kArmySlotCount], int viewLevel) {
    // armyGroup::getNumArmies 0x44acc0 inlined; iconWidget 0x4ea720, textWidget 0x5bc280, push_back 0x54d120 and the
    // ostrstream (ios_base 0x4515c0) are ours.
    int armies = 0;
    for (int slot = 0; slot < game::kArmySlotCount; ++slot) armies += types[slot] != -1 ? 1 : 0;
    if (armies <= 0 || viewLevel < kViewArmyTypes) return;
    int id = kArmy1, display = 0;
    for (int slot = 0; slot < game::kArmySlotCount; ++slot) {
        const int creature = types[slot];
        if (creature == -1) continue;
        Own(std::make_unique<IconWidget>(ui, kArmyPos[display][0], kArmyPos[display][1], 32, 32, id++, "cprsmall.def",
                                         creature + kCreatureIconFrame0, 0, false, 0, 0x10));
        if (viewLevel >= kViewArmySizes) {
            const int count = counts[slot];
            if (viewLevel >= kViewAll) {
                Own(std::make_unique<TextWidget>(ui, kArmyPos[display][0], kArmyPos[display][1] + 34, 32, 13,
                                                 CountText(count).c_str(), "tiny.fnt", kWhite, -1, 1, 0, 8));
            } else {
                Own(std::make_unique<TextWidget>(ui, kArmyPos[display][0], kArmyPos[display][1] + 34, 32, 13,
                                                 ArmySizeName(*world_.screens, count, 0), "tiny.fnt", kWhite, id++, 1, 0, 8));
            }
        }
        ++display;
    }
}

// TQuickTownWindow::center GOG 0x530ca0.
void QuickTownWindow::Center(int newX, int newY) {
    x = Limit(width / 2, newX, kScreenW - width / 2 - 1) - width / 2;
    y = Limit(height / 2, newY, kScreenH - height / 2 - 1) - height / 2;
}

// ---- TQuickCreatureWindow ----

// TQuickCreatureWindow::TQuickCreatureWindow GOG 0x52f8c0.
QuickCreatureWindow::QuickCreatureWindow(const QuickViewWorld& qw, int viewLevel, int creature, int count,
                                         int disposition, int cost)
    : DialogBox(*qw.screens->ui, 0, 0, 256, 256, 0x12) {
    // TDialogBox::TDialogBox 0x48fdc0 (DialogBox), iconWidget 0x4ea720, textWidget 0x5bc280, the vector's reserve /
    // push_back 0x404140, 0x54d120: ours. The destructor 0x52fd20 is DialogBox's (TDialogBox::~TDialogBox 0x48fe90).
    const ScreenWorld& w = *qw.screens;
    widgets.reserve(widgets.size() + 3);
    AddWidget(Own(std::make_unique<IconWidget>(ui, 99, 26, 58, 64, 1000, "TwCrPort.def", creature + kCreatureIconFrame0, 0, false, 0, 0x10)),
              -1);
    char text[512];
    if (viewLevel == kViewAll) {
        if (count < 1000)
            std::snprintf(text, sizeof text, "%d %s", count, ArmyName(w, creature, count));
        else
            std::snprintf(text, sizeof text, "%dk %s", count / 1000, ArmyName(w, creature, count));
    } else {
        std::snprintf(text, sizeof text, "%s %s", ArmySizeName(w, count, 1), ArmyName(w, creature, 0));
    }
    AddWidget(Own(std::make_unique<TextWidget>(ui, 16, 110, 224, 36, text, "smalfont.fnt", 1, 1001, 1, 0, 8)), -1);
    if (viewLevel == kViewAll) {
        std::string line;
        switch (disposition) {
        case kFlee: line = w.General(kTextQuickFlee); break;
        case kAttack: line = w.General(kTextQuickAttack); break;
        case kJoin: line = w.General(kTextQuickJoin); break;
        case kJoinPrice: {
            const std::optional<std::string> f = map::FormatText(w.General(kTextQuickJoinCost), {int32_t(cost)});
            if (!f) w.Refuse(__LINE__);
            line = f.value_or("");
            break;
        }
        }
        AddWidget(Own(std::make_unique<TextWidget>(ui, 16, 156, 224, 74, line.c_str(), "smalfont.fnt", 1, 1001, 1, 0, 8)),
                  -1);
    }
}

// ---- advManager ----

// advManager::getIdentifyLevel (static; inlined into heroQuickView, townQuickView and garrisonQuickView).
std::optional<int> IdentifyLevel(const QuickViewWorld& w, uint32_t point) {
    const map::NewMapGame& g = *w.screens->game;
    int result = -1;
    if (w.curWatchPlayer < 0 || w.curWatchPlayer >= game::kPlayerCount) return std::nullopt;
    const map::PlayerState& player = g.players[size_t(w.curWatchPlayer)];
    for (int i = 0; i < player.heroCount; ++i) {
        // m_heroes[i] unchecked: a hacked count reads the record's next fields (map::PlayerHeroAt).
        const std::optional<int32_t> slot = map::PlayerHeroAt(player.heroes, w.curWatchPlayer, i);
        if (!slot) return std::nullopt;
        const int32_t id = *slot;
        if (id < 0 || size_t(id) >= g.heroes.size()) return std::nullopt;
        const game::HeroState& h = g.heroes[size_t(id)];
        const int level = game::IdentifyLevel(h);
        if (level > result) {
            const std::optional<bool> in = game::InIdentifyRange(h, point, *w.spells);
            if (!in) return std::nullopt;
            if (*in) result = game::IdentifyLevel(h);
        }
    }
    return result;
}

// heroQuickView's level.
std::optional<int> HeroQuickViewLevel(const QuickViewWorld& w, const game::HeroState& hero) {
    const std::optional<int> identify = IdentifyLevel(w, PointOf(hero.x, hero.y, hero.z));  // hero::getLocation
    if (!identify) return std::nullopt;
    if (game::OnSameTeam(*w.screens->game, hero.owner, w.screens->localPlayer) || *identify >= 2 || w.debugViewAll)
        return QuickHeroWindow::kViewAll;
    return QuickHeroWindow::kViewSome;
}

// townQuickView's level (game::getNumThievesGuilds 0x4cce30 is NumThievesGuilds).
std::optional<int> TownQuickViewLevel(const QuickViewWorld& w, const game::TownState& town) {
    const std::optional<int> identify = IdentifyLevel(w, PointOf(town.x, town.y, town.z));  // town::getLocation
    if (!identify) return std::nullopt;
    const int player = w.screens->localPlayer;
    if (game::OnSameTeam(*w.screens->game, town.owner, player) || *identify == 3) return QuickTownWindow::kViewAll;
    const int guilds = NumThievesGuilds(*w.screens, player);  // game::getNumThievesGuilds
    if (guilds >= 2) return QuickTownWindow::kViewArmySizes;
    return NumThievesGuilds(*w.screens, player) >= 1 ? QuickTownWindow::kViewArmyTypes : QuickTownWindow::kViewNone;
}

// garrisonQuickView's level (game::getNumThievesGuilds 0x4cce30 is NumThievesGuilds).
std::optional<int> GarrisonQuickViewLevel(const QuickViewWorld& w, const map::Garrison& garrison) {
    std::optional<int> identify = IdentifyLevel(w, PointOf(garrison.x, garrison.y, garrison.z));
    if (!identify) return std::nullopt;
    if (game::OnSameTeam(*w.screens->game, int8_t(garrison.owner), w.curWatchPlayer) || w.debugViewAll) identify = 3;
    if (*identify == 3) return QuickTownWindow::kViewAll;
    if (NumThievesGuilds(*w.screens, w.curWatchPlayer) >= 2) return QuickTownWindow::kViewArmySizes;
    if (NumThievesGuilds(*w.screens, w.curWatchPlayer) >= 1) return QuickTownWindow::kViewArmyTypes;
    return QuickTownWindow::kViewNone;
}

// monsterQuickView's choice: getLikeModifier and aiApproximateStrength are called.
std::optional<MonsterView> MonsterQuickViewChoice(const QuickViewWorld& w, const map::MapCell& cell, int cellx, int celly) {
    const ScreenWorld& sw = *w.screens;
    const map::NewMapGame& g = *sw.game;
    const int count = int(cell.setup & kMonsterCountMask);
    const int type = cell.objectSubtype;
    MonsterView v;
    const int32_t heroId = g.players[size_t(sw.localPlayer)].currentHero;
    if (heroId == -1) return v;  // game::getHero(-1) is NULL
    if (heroId < 0 || size_t(heroId) >= g.heroes.size()) return std::nullopt;
    const game::HeroState& h = g.heroes[size_t(heroId)];
    const uint32_t point = PointOf(w.radarOriginX + cellx, w.radarOriginY + celly, w.radarOriginZ);
    const std::optional<bool> in = game::InIdentifyRange(h, point, *w.spells);
    if (!in) return std::nullopt;
    if (!((*in && game::IdentifyLevel(h) != -1) || w.debugViewAll)) return v;
    const auto& creatures = *sw.heroTables->creatures;
    if (type < 0 || size_t(type) >= creatures.size()) return std::nullopt;
    const int like = adv::LikeModifier(h, type, *sw.heroTables, g.mapKind);
    const int diplomacy = h.secSkill[4];  // hero::getSecondarySkill(Diplomacy)
    const float ratio = float(AiApproximateStrength(sw, h)) / float(int32_t(uint32_t(creatures[size_t(type)].aiValue) * uint32_t(count)));
    const int force = adv::ForceModifier(ratio);
    const int disposition = int32_t(cell.setup << 15) >> 27;
    int mood;
    if (disposition > force + diplomacy + like)
        mood = QuickCreatureWindow::kAttack;
    else if (disposition <= diplomacy + like + 1)
        mood = QuickCreatureWindow::kJoin;
    else if (disposition <= like + 2 * diplomacy + 1)
        mood = QuickCreatureWindow::kJoinPrice;
    else if ((cell.setup & kMonsterNeverFlees) || disposition == force + diplomacy + like)
        mood = QuickCreatureWindow::kAttack;
    else
        mood = QuickCreatureWindow::kFlee;
    v.viewLevel = QuickCreatureWindow::kViewAll;
    v.disposition = mood;
    v.cost = int32_t(uint32_t(creatures[size_t(type)].cost[kGold]) * uint32_t(count));
    return v;
}

void PlaceQuickView(Window& window, int px, int py, bool shadow) {
    window.x = Limit(window.width / 2, px, kScreenW - 1 - window.width / 2) - window.width / 2;
    window.y = Limit(window.height / 2, py, kScreenH - 1 - window.height / 2) - window.height / 2;
    if (!shadow) window.type &= ~uint32_t(kWinShadowed);
}

// advManager::heroQuickView GOG 0x416590.
bool HeroQuickView(const QuickViewWorld& w, int heroId, int x, int y, bool shadow) {
    // getIdentifyLevel inlined: hero::getIdentifyLevel 0x4e5de0, hero::isInIdentifyRange 0x4e5e10 through IdentifyLevel.
    const map::NewMapGame& g = *w.screens->game;
    if (heroId < 0 || size_t(heroId) >= g.heroes.size()) return false;
    const game::HeroState& hero = g.heroes[size_t(heroId)];
    const std::optional<int> level = HeroQuickViewLevel(w, hero);
    if (!level) return false;
    QuickHeroWindow window(w, hero, *level);
    PlaceQuickView(window, x, y, shadow);
    window.ui.wm->DoQuickView(&window);  // TQuickHeroWindow::quickWindowWait
    return true;
}

// advManager::townQuickView's debug text (inside GOG 0x4167a0): m_debugViewAll (the "view all" item of the cheat
// menus h3_game shows with the NWCGRAIL command-line switch) and another player's town: the town's name, its garrison
// hero and army, its built legal buildings, the owner's resources and, after game::calculateProduction, the owner's
// income, in a quick dialog (normalDialog(text, 4, ...)). Inlined: town::getArmy 0x5c1460 (TownArmy),
// town::hasBuilding 0x4305a0, town::isLegalBuilding 0x5c12a0, getArmyName, formatString 0x50c600 ("%i %s").
// nullopt: not reproduced (a town owner outside 0..7: playerData[-1] is the game object's bytes before the players;
// TownArmy's or calculateProduction's refusals).
std::optional<std::string> TownDebugText(const QuickViewWorld& w, const game::TownState& town) {
    map::NewMapGame& g = *w.screens->game;
    const ScreenWorld& sw = *w.screens;
    if (town.owner < 0 || town.owner >= game::kPlayerCount) return std::nullopt;
    auto pair = [](int32_t n, const char* name) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%i ", n);
        return std::string(buf) + name;
    };
    std::string msg = town.name;
    msg += "\n\n";
    bool first = true;
    if (town.garrisonHero >= 0) {
        if (size_t(town.garrisonHero) >= g.heroes.size()) return std::nullopt;
        msg += game::HeroNameText(g.heroes[size_t(town.garrisonHero)]);
        first = false;
    }
    game::TownState& mutableTown = g.towns[size_t(&town - g.towns.data())];
    const std::optional<town::ArmyRef> army = town::TownArmy(g, mutableTown);
    if (!army) return std::nullopt;
    for (int i = 0; i < 7; ++i) {
        if (army->types[i] == -1) continue;
        if (!first) msg += ", ";
        first = false;
        msg += pair(army->counts[i], ArmyName(sw, army->types[i], army->counts[i]));
    }
    if (!first) msg += "\n\n";
    first = true;
    for (int b = 0; b < 44; ++b) {
        if (!game::IsBuildingBuilt(town, b, false) || !game::IsLegalBuilding(town, b)) continue;
        if (!first) msg += ", ";
        first = false;
        msg += BuildingName(sw.db->texts, town.type, b);
    }
    msg += "\n\n";
    const map::PlayerState& owner = g.players[size_t(town.owner)];
    for (int i = 0; i < 7; ++i) {
        if (i > 0) msg += ", ";
        msg += pair(owner.resources[size_t(i)], TextLine(sw.db->texts, game::TextFileId::ResourceNames, i));
    }
    msg += "\n\nIncome:\n";
    first = true;
    // game::calculateProduction GOG 0x4b8af0: every living player's income.
    adv::EconomyContext ec = adv::EconomyOf(g, sw.heroTables->specialties, sw.levelConstants);
    if (adv::CalculateProduction(ec) == map::kNotReproduced) return std::nullopt;
    for (int i = 0; i < 7; ++i) {
        if (owner.income[size_t(i)] <= 0) continue;
        if (!first) msg += ", ";
        first = false;
        msg += pair(owner.income[size_t(i)], TextLine(sw.db->texts, game::TextFileId::ResourceNames, i));
    }
    return msg;
}

// advManager::townQuickView GOG 0x4167a0.
bool TownQuickView(const QuickViewWorld& w, int townId, int x, int y, bool shadow) {
    // getIdentifyLevel inlined: hero::getIdentifyLevel 0x4e5de0, hero::isInIdentifyRange 0x4e5e10; game::
    // getNumThievesGuilds 0x4cce30 through TownQuickViewLevel; the debug view's text through TownDebugText and
    // normalDialog 0x4f6570 (the host's).
    if (townId == -1) return true;
    const map::NewMapGame& g = *w.screens->game;
    if (townId < 0 || size_t(townId) >= g.towns.size()) return false;
    const game::TownState& town = g.towns[size_t(townId)];
    if (w.debugViewAll && town.owner != w.netLocalGamePos) {
        const std::optional<std::string> text = TownDebugText(w, town);
        if (!text) return false;
        NormalDialogArgs a;
        a.text = *text;
        a.type = 4;
        w.screens->host->NormalDialog(a);
        return true;
    }
    const std::optional<int> level = TownQuickViewLevel(w, town);
    if (!level) return false;
    QuickTownWindow window(w, town, *level);
    PlaceQuickView(window, x, y, shadow);
    window.ui.wm->DoQuickView(&window);  // TQuickTownWindow::quickWindowWait 0x530d30
    return true;
}

// advManager::garrisonQuickView GOG 0x416f80.
bool GarrisonQuickView(const QuickViewWorld& w, int id, int x, int y) {
    // hero::getIdentifyLevel 0x4e5de0, hero::isInIdentifyRange 0x4e5e10, game::getNumThievesGuilds 0x4cce30 through
    // GarrisonQuickViewLevel; TQuickTownWindow 0x5307d0, quickWindowWait 0x530d30, ~TQuickTownWindow 0x530920.
    if (id == -1) return true;
    const std::vector<map::Garrison>& list = w.screens->game->map.map.objects.garrisons;
    if (id < 0 || size_t(id) >= list.size()) return false;
    const std::optional<int> level = GarrisonQuickViewLevel(w, list[size_t(id)]);
    if (!level) return false;
    QuickTownWindow window(w, list[size_t(id)], *level);
    window.Center(x, y);
    window.ui.wm->DoQuickView(&window);
    return true;
}

// advManager::monsterQuickView GOG 0x417150.
bool MonsterQuickView(const QuickViewWorld& w, const map::MapCell& cell, int cellx, int celly) {
    // game::getLocalPlayer 0x4ce9b0 and getLocalPlayerGamePos 0x4cea20 the world's;
    // hero::getIdentifyLevel 0x4e5de0, hero::isInIdentifyRange 0x4e5e10; TQuickCreatureWindow 0x52f8c0 with
    // quickWindowWait 0x530d30 (all through MonsterQuickViewChoice and the window).
    const std::optional<MonsterView> v = MonsterQuickViewChoice(w, cell, cellx, celly);
    if (!v) return false;
    QuickCreatureWindow window(w, v->viewLevel, cell.objectSubtype, int(cell.setup & kMonsterCountMask), v->disposition, v->cost);
    window.x = Limit(window.width / 2, cellx * 32, kScreenW - 1 - window.width / 2) - window.width / 2;
    window.y = Limit(window.height / 2, celly * 32, kScreenH - 1 - window.height / 2) - window.height / 2;
    window.ui.wm->DoQuickView(&window);
    return true;
}

}  // namespace h3::ui::screens
