#include "h3/ui/advmap/adv_window.h"

#include <cstdio>
#include <cstring>

#include "h3/map/player_record.h"
#include "h3/adv/economy.h"
#include "h3/game/hero_skills.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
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

const char* AdvHelpText(const screens::ScreenWorld& w, int helpId, bool rclick) {
    return screens::HelpText(w.db->texts, 4, helpId, rclick);
}

// ---- the bottom views ----

BottomView::BottomView(AdvWindowWorld& w, AdvWindow* parent) : world(w) { Initialize(614, 400, 176, 166, parent); }

BottomView::~BottomView() {
    for (auto& item : owned)
        if (item) parent->RemoveWidget(item.get());
}

void BottomView::AddAll() {
    for (auto& item : owned)
        if (item) AddWidget(item.get(), -1);
}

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

BottomViewResourceMessage::BottomViewResourceMessage(AdvWindowWorld& w, AdvWindow* parent, int res, int quantity,
                                                     const std::string& message)
    : BottomView(w, parent) {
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

BottomViewMessage::BottomViewMessage(AdvWindowWorld& w, AdvWindow* parent, const std::string& message)
    : BottomView(w, parent) {
    Ui& ui = *w.sw->ui;
    Push(std::make_unique<BitmapBorder>(ui, 0, 0, 176, 166, kBackgroundId, "AdStatOt.pcx", 0x800));
    Push(std::make_unique<TextWidget>(ui, 10, 10, 148, 146, message.c_str(), "smalfont.fnt", kColorWhite, kTextId,
                                      kJustifyCenter, 0, 8));
    AddAll();
}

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
            const std::string t = count < 10000 ? Fmt("%d", count) : Fmt("%dk", count / 1000);
            Push(std::make_unique<TextWidget>(ui, kArmyCoords[j][0], kArmyCoords[j][1] + 34, 32, 13, t.c_str(),
                                              "tiny.fnt", kColorWhite, id++, kJustifyCenter, 0, 8));
        }
    }
    AddAll();
}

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
        const std::array<int32_t, 7>* silo = adv::TownSiloIncome(*which);  // town::getSiloIncome GOG 0x5c1280
        if (!silo) {
            refused = true;  // g_siloIncome[type] past the table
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
    const std::string& gold = w.sw->G(std::to_string(adv::GoldIncome(*which, true)));
    Push(std::make_unique<TextWidget>(ui, 144, 54, 28, 12, gold.c_str(), "tiny.fnt", kColorWhite, 0x7d6, kJustifyCenter,
                                      0, 8));
    // town::getArmy 0x5c1460: the garrison hero's army when there is one.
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
    int armies = 0;
    for (int k = 0; k < game::kArmySlotCount; ++k)
        if (armyTypes[k] != -1) ++armies;
    if (armies > 0) {
        int id = 0x7d9;
        int displaySlot = 0;
        for (int i = 0; i < game::kArmySlotCount; i++) {
            const int creature = armyTypes[i];
            if (creature == -1) continue;
            Push(std::make_unique<IconWidget>(ui, kArmyCoords[displaySlot][0], kArmyCoords[displaySlot][1], 32, 32, id++,
                                              "cprsmall.def", creature + 2, 0, false, 0, 0x10));
            const int count = armyCounts[i];
            const std::string t = count < 10000 ? std::to_string(count) : std::to_string(count / 1000) + "k";
            Push(std::make_unique<TextWidget>(ui, kArmyCoords[displaySlot][0], kArmyCoords[displaySlot][1] + 34, 32, 13,
                                              t.c_str(), "tiny.fnt", kColorWhite, id++, kJustifyCenter, 0, 8));
            ++displaySlot;
        }
    }
    AddAll();
}

BottomViewKingdom::BottomViewKingdom(AdvWindowWorld& w, AdvWindow* parent) : BottomView(w, parent) {
    Ui& ui = *w.sw->ui;
    const screens::ScreenWorld& sw = *w.sw;
    int id = kBackgroundId;
    Push(std::make_unique<BitmapBorder>(ui, 0, 0, 176, 166, id++, "AdStatin.pcx", 0x800));
    int townCount[4] = {};
    const map::PlayerTowns& pt = sw.game->playerTowns[size_t(sw.currentPlayer)];
    for (int i = 0; i < pt.count; i++) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, sw.currentPlayer, i);  // unchecked: past 48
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
    lastStepTime = ui.Time();
}

void BottomViewEnemyTurn::Animate() {
    Ui& ui = *world.sw->ui;
    const screens::ScreenWorld& sw = *world.sw;
    const uint32_t lastStep = lastStepTime;
    if (static_cast<long>(ui.Time() - lastStep) < frameDelay) return;
    const int numFrames = FrameCount(hourGlass->sprite);
    lastStepTime = ui.Time();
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

AdvChatEdit::AdvChatEdit(AdvWindowWorld& w, Ui& ui)
    : ChatEdit(ui, 8, 556, 592, 18, 127, "", "smalfont.fnt", kColorWhite, kJustifyLeft, "AdRollvr.pcx", 0, kChatEditId,
               0x100, 0, 7, 5),
      world(w) {
    sendChat = [](ChatEdit& edit, const char* chat, int toWho) {
        AdvWindowWorld& wd = static_cast<AdvChatEdit&>(edit).world;
        std::string line = chat;
        if (!wd.multiplayer) wd.host->CheckCheatCode(line);
        if (line == "gosolo") {
            if (!wd.remoteOn && wd.mapVisibilityBit) *wd.mapVisibilityBit = 0xff;
            wd.goSolo = 1;
            wd.soloPos = wd.sw->localPlayer;
            wd.goSoloConfig = true;
        }
        wd.host->SendChat(line.c_str(), toWho);
        edit.SendChatCleanup();
    };
}

// ---- the window ----

AdvWindow::AdvWindow(AdvWindowWorld& w) : Window(*w.sw->ui, 0, 0, 800, 600, 1), world(w) {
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
    Own(std::make_unique<Button>(u, 609, 196, 64, 16, kHeroUpId, "iam012.def", 0, 1, false, 0, 2));
    Own(std::make_unique<Button>(u, 609, 372, 64, 16, kHeroDownId, "iam013.def", 0, 1, false, 0, 2));
    for (int i = 0; i < kHeroButtons; ++i)
        heroPortraits[size_t(i)] = Own(std::make_unique<BitmapBorder>(u, 617, 212 + 32 * i, 48, 32, kHero0Id + i, nullptr, 0x800));
    for (int i = 0; i < kHeroButtons; ++i)
        heroLocators[size_t(i)] =
            Own(std::make_unique<BitmapBorder>(u, 617, 212 + 32 * i, 48, 32, kHeroLocator0Id + i, nullptr, 0x800));
    for (int i = 0; i < kHeroButtons; ++i)
        Own(std::make_unique<IconWidget>(u, 610, 213 + 32 * i, 8, 32, kHeroMovement0Id + i, "imobil.def", 0, 0, false, 0, 0x10));
    for (int i = 0; i < kHeroButtons; ++i)
        Own(std::make_unique<IconWidget>(u, 666, 213 + 32 * i, 8, 32, kHeroMana0Id + i, "imana.def", 0, 0, false, 0, 0x10));
    Own(std::make_unique<Button>(u, 747, 196, 48, 16, kTownUpId, "iam014.def", 0, 1, false, 0, 2));
    Own(std::make_unique<Button>(u, 747, 372, 48, 16, kTownDownId, "iam015.def", 0, 1, false, 0, 2));
    for (int i = 0; i < kTownButtons; ++i)
        Own(std::make_unique<IconWidget>(u, 747, 212 + 32 * i, 48, 32, kTown0Id + i, "itpa.def", 0, 0, false, 0, 0x10));
    rolloverTextWidget = Own(std::make_unique<BitmapBackedTextWidget>(u, 8, 556, 592, 18, nullptr, "smalfont.fnt",
                                                                      "AdRollvr.pcx", kColorPrimary, kRolloverTextId,
                                                                      kJustifyCenter, 8));
    chatTextWidget = Own(std::make_unique<TextWidget>(u, 54, 100, 520, 440, nullptr, "medfont.fnt", kColorChat, kChatTextId,
                                                      kJustifyBottom, 0, 8));
    chatEdit = Own(std::make_unique<AdvChatEdit>(w, u));
    for (Widget* wd : widgets) AddWidget(wd, -1);
    resourceDisplay = std::make_unique<screens::ResourceDisplay>(*w.sw, this, false);
}

AdvWindow::~AdvWindow() {
    resourceDisplay.reset();
    bottomView.reset();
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
    if ((!inBackground || animateInBackground) && bottomView) bottomView->Animate();
}

void AdvWindow::DrawBottomView(bool update) {
    if (!bottomView) return;
    bottomView->Draw(false, kAllWidgetsLow, kAllWidgetsHigh);
    if (update) ui.wm->UpdateScreen(bottomView->x, bottomView->y, bottomView->width, bottomView->height);
}

void AdvWindow::SetBottomView(std::unique_ptr<BottomView> view) {
    ClearBottomView();
    bottomView = std::move(view);
    if (bottomView && bottomView->refused) world.sw->Refuse(__LINE__);
}

int AdvWindow::ConvertId2HelpId(int id) {
    if (id < 0) return -1;
    if (id >= kRadarId && id <= kHeroDownId) return id - 1;  // radar 0 .. hero down 13
    if ((id >= kHero0Id && id <= kHeroMana0Id + 4) || (id >= kHeroLocator0Id && id <= kHeroLocator0Id + 4)) return 14;
    if (id == kTownUpId) return 15;
    if (id == kTownDownId) return 16;
    if (id >= kTown0Id && id <= kTown0Id + 4) return 17;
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

bool AdvWindow::ProcessRightSelect(int id) {
    screens::ScreenWorld& sw = *world.sw;
    const map::PlayerState& player = LocalPlayer();
    if ((id >= kHero0Id && id <= kHero0Id + 4) || (id >= kHeroLocator0Id && id <= kHeroLocator0Id + 4)) {
        const int slot = id >= kHeroLocator0Id ? id - kHeroLocator0Id : id - kHero0Id;
        Widget* portrait = GetWidget(id);
        if (!portrait) return false;
        if (topHero + slot >= player.heroCount) return false;
        world.host->HeroQuickView(PlayerHero(topHero + slot), 508, portrait->y + portrait->height / 2, false);
        return true;
    }
    if (id >= kTown0Id && id <= kTown0Id + 4) {
        Widget* portrait = GetWidget(id);
        if (!portrait) return false;
        world.host->TownQuickView(PlayerTown(topTown + id - kTown0Id), 508, portrait->y + portrait->height / 2, false);
        return true;
    }
    const int helpId = ConvertId2HelpId(id);
    if (helpId < 0) return false;
    const char* text = AdvHelpText(sw, helpId, true);
    res::Font* font = ui.GetFont("medfont.fnt");
    int width = 0, height = 0;
    if (font) {
        QuickviewSize(ui, text, *font, width, height);
        ui.Dispose(font);
    }
    screens::NormalDialogArgs a;
    a.text = text ? text : "";
    a.type = kMbPopup;
    a.x = 592 - width;
    a.y = (600 - height) / 2 - 10;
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
    if (hoverId == -1) {
        sw.host->SetPointer(0, 1);  // mouseManager::ADVENTURE_SET
    } else if (hoverId <= kHeroLocator0Id + 4) {
        const bool heroArm = hoverId >= kHeroLocator0Id || (hoverId >= kHero0Id && hoverId <= kHeroMana0Id + 4);
        const bool townArm = hoverId >= kTown0Id && hoverId <= kTown0Id + 4;
        if (heroArm) {
            int heroId;
            if (hoverId >= kHero0Id && hoverId <= kHero0Id + 4)
                heroId = PlayerHero(topHero + hoverId - kHero0Id);
            else if (hoverId >= kHeroMovement0Id && hoverId <= kHeroMovement0Id + 4)
                heroId = PlayerHero(topHero + hoverId - kHeroMovement0Id);
            else if (hoverId >= kHeroMana0Id && hoverId <= kHeroMana0Id + 4)
                heroId = PlayerHero(topHero + hoverId - kHeroMana0Id);
            else
                heroId = PlayerHero(topHero + hoverId - kHeroLocator0Id);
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
                }
            }
        } else if (townArm) {
            const int townId = PlayerTown(topTown + hoverId - kTown0Id);
            if (townId != -1) {
                if (townId < 0 || size_t(townId) >= sw.game->towns.size()) {
                    sw.Refuse(__LINE__);
                } else {
                    const game::TownState& t = sw.game->towns[size_t(townId)];
                    const char* typeName = screens::ArrayText(sw.db->texts, 19, t.type + 1);
                    rollover = sw.G(t.name + ", " + (typeName ? typeName : ""));
                }
            }
        } else {
            genericHelp();
        }
    } else if (hoverId < kHelpWidget1001Id || hoverId > kHelpWidget1015Id) {
        genericHelp();
    }
    SetText(kRolloverTextId, rollover.c_str());
    DrawWindow(false, kRolloverTextId, kRolloverTextId);
    ui.wm->UpdateScreen(x + rolloverTextWidget->x, y + rolloverTextWidget->y, rolloverTextWidget->width,
                        rolloverTextWidget->height);
    return true;
}

void AdvWindow::SetRolloverLine(const char* text) {
    SetText(kRolloverTextId, text);
    DrawWindow(false, kRolloverTextId, kRolloverTextId);
    ui.wm->UpdateScreen(x + rolloverTextWidget->x, y + rolloverTextWidget->y, rolloverTextWidget->width,
                        rolloverTextWidget->height);
}

void AdvWindow::DoHeroKnob(bool up) {
    const map::PlayerState& player = LocalPlayer();
    if (up) {
        if (topHero > 0) topHero--;
    } else {
        if (topHero < player.heroCount - kHeroButtons) topHero++;
    }
    UpdateHeroLocators(-1, true, true);
}

void AdvWindow::DoTownKnob(bool up) {
    const map::PlayerTowns& towns = world.sw->game->playerTowns[size_t(world.sw->localPlayer)];
    if (up) {
        if (topTown > 0) topTown--;
    } else {
        if (topTown < towns.count - kTownButtons) topTown++;
    }
    UpdateTownLocators(-1, true, true);
}

void AdvWindow::UpdateHeroLocators(int top, bool drawWin, bool update) {
    const map::PlayerState& player = LocalPlayer();
    if (!player.human) return;
    if (top >= 0 && (top < topHero || top >= topHero + kHeroButtons)) {
        if (top > player.heroCount - kHeroButtons) top = player.heroCount - kHeroButtons;
        if (top < 0) top = 0;
        topHero = top;
    }
    int i;
    for (i = 0; i < kHeroButtons; i++) UpdateHeroLocator(i, false, false);
    if (!topHero)
        WidgetSetStatus(kHeroUpId, kStDimmed);
    else
        WidgetClearStatus(kHeroUpId, kStDimmed);
    if (player.heroCount <= topHero + kHeroButtons)
        WidgetSetStatus(kHeroDownId, kStDimmed);
    else
        WidgetClearStatus(kHeroDownId, kStDimmed);
    if (drawWin) {
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        for (i = 0; i < kHeroButtons; i++) {
            const int heroId = PlayerHero(topHero + i);
            if (heroId != -1 && !world.completeDrawAllCells && heroId == player.currentHero) {
                SetVisible(heroLocators[size_t(i)], true);
                heroLocators[size_t(i)]->SetImage("hpsyyy.pcx");
                heroLocators[size_t(i)]->Draw();
                break;
            }
        }
    }
    if (update) ui.wm->UpdateScreen();
}

void AdvWindow::UpdateTownLocators(int top, bool drawWin, bool update) {
    const map::PlayerState& player = LocalPlayer();
    const map::PlayerTowns& towns = world.sw->game->playerTowns[size_t(world.sw->localPlayer)];
    if (!player.human) return;
    if (top >= 0 && (top < topTown || top >= topTown + kTownButtons)) {
        if (top > towns.count - kTownButtons) top = towns.count - kTownButtons;
        if (top < 0) top = 0;
        topTown = top;
    }
    int i;
    for (i = 0; i < kTownButtons; i++) UpdateTownLocator(i, false, false);
    if (!topTown)
        WidgetSetStatus(kTownUpId, kStDimmed);
    else
        WidgetClearStatus(kTownUpId, kStDimmed);
    if (towns.count <= topTown + kTownButtons)
        WidgetSetStatus(kTownDownId, kStDimmed);
    else
        WidgetClearStatus(kTownDownId, kStDimmed);
    if (drawWin) {
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        for (i = 0; i < kTownButtons; i++) {
            const int townId = PlayerTown(topTown + i);
            if (townId != -1 && !world.completeDrawAllCells && townId == player.currentTown) {
                BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kTown0Id + i, 1);
                DrawWindow(false, kTown0Id + i, kTown0Id + i);
                break;
            }
        }
    }
    if (update) ui.wm->UpdateScreen();
}

void AdvWindow::UpdateHeroLocator(int which, bool drawWinSect, bool update) {
    screens::ScreenWorld& sw = *world.sw;
    const map::PlayerState& player = LocalPlayer();
    if (which < 0) {
        if (player.currentHero != -1) {
            for (int slot = 0; slot < kHeroButtons; slot++)
                if (player.currentHero == PlayerHero(topHero + slot)) {
                    which = slot;
                    break;
                }
        }
        if (which < 0) return;
    }
    if (which >= kHeroButtons) {  // the window's arrays past their end
        sw.Refuse(__LINE__);
        return;
    }
    const int heroId = PlayerHero(topHero + which);
    const bool shown = heroId != -1 && !world.completeDrawAllCells;
    if (shown) {
        if (heroId < 0 || size_t(heroId) >= sw.game->heroes.size()) {
            sw.Refuse(__LINE__);
            return;
        }
        const game::HeroState& h = sw.game->heroes[size_t(heroId)];
        WidgetSetStatus(kHero0Id + which, kStActive);
        if (h.picture >= sw.db->heroPortraits.size()) {
            sw.Refuse(__LINE__);
            return;
        }
        heroPortraits[size_t(which)]->SetImage(game::HeroPortraitName(*sw.db, h.picture, false));
        WidgetSetStatus(kHeroMovement0Id + which, kStActive);
        BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kHeroMovement0Id + which, game::MobilityFrame(h));
        WidgetSetStatus(kHeroMana0Id + which, kStActive);
        BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kHeroMana0Id + which, game::ManaFrame(h));
    } else {
        heroPortraits[size_t(which)]->SetImage("hpsxxx.pcx");
        WidgetClearStatus(kHero0Id + which, kStActive);
        BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kHeroMovement0Id + which, 0);
        WidgetClearStatus(kHeroMovement0Id + which, kStActive);
        BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kHeroMana0Id + which, 0);
        WidgetClearStatus(kHeroMana0Id + which, kStActive);
    }
    const bool current = shown && heroId == player.currentHero;
    SetVisible(heroLocators[size_t(which)], current);
    if (drawWinSect) {
        DrawWindow(false, kHero0Id + which, kHero0Id + which);
        DrawWindow(false, kHeroMovement0Id + which, kHeroMovement0Id + which);
        DrawWindow(false, kHeroMana0Id + which, kHeroMana0Id + which);
        if (current) {
            heroLocators[size_t(which)]->SetImage("hpsyyy.pcx");
            SetVisible(heroLocators[size_t(which)], true);
            heroLocators[size_t(which)]->Draw();
        }
        if (update) ui.wm->UpdateScreen(0x261, 32 * which + 0xd4, 0x30, 0x20);
    }
}

void AdvWindow::UpdateTownLocator(int which, bool drawWinSect, bool update) {
    screens::ScreenWorld& sw = *world.sw;
    const map::PlayerState& player = LocalPlayer();
    const map::PlayerTowns& towns = sw.game->playerTowns[size_t(sw.localPlayer)];
    const int townId = PlayerTown(topTown + which);
    const bool shown = which < towns.count && !world.completeDrawAllCells;
    if (shown) {
        if (townId < 0 || size_t(townId) >= sw.game->towns.size()) {
            sw.Refuse(__LINE__);
            return;
        }
        const game::TownState& t = sw.game->towns[size_t(townId)];
        WidgetSetStatus(kTown0Id + which, kStActive);
        BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kTown0Id + which, game::TownPortraitFrame(t, true));
    } else {
        BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kTown0Id + which, 0);
        WidgetClearStatus(kTown0Id + which, kStActive);
    }
    if (drawWinSect) {
        DrawWindow(false, kTown0Id + which, kTown0Id + which);
        if (shown && townId == player.currentTown) {
            BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kTown0Id + which, 1);
            DrawWindow(false, kTown0Id + which, kTown0Id + which);
        }
        if (update) ui.wm->UpdateScreen(0x2eb, 32 * which + 0xd4, 0x30, 0x20);
    }
}

void AdvWindow::HighlightLocators(bool update) {
    const map::PlayerState& player = LocalPlayer();
    int i;
    for (i = 0; i < kTownButtons; i++) {
        const int townId = PlayerTown(topTown + i);
        if (townId != -1 && !world.completeDrawAllCells && townId == player.currentTown) {
            BroadcastMessage(kMsgWidget, kCmdSetIconFrame, kTown0Id + i, 1);
            DrawWindow(update, kTown0Id + i, kTown0Id + i);
            break;
        }
    }
    for (i = 0; i < kHeroButtons; i++) SetVisible(heroLocators[size_t(i)], false);
    for (i = 0; i < kHeroButtons; i++) {
        const int heroId = PlayerHero(topHero + i);
        if (heroId != -1 && !world.completeDrawAllCells && heroId == player.currentHero) {
            SetVisible(heroLocators[size_t(i)], true);
            heroLocators[size_t(i)]->SetImage("hpsyyy.pcx");
            heroLocators[size_t(i)]->Draw();
            break;
        }
    }
}

void AdvWindow::UpdateQuestLogButton(bool update) {
    const screens::ScreenWorld& sw = *world.sw;
    bool enabled = false;
    if (sw.LocalHuman(sw.localPlayer)) enabled = world.host->QuestActive(sw.localPlayer);
    Widget* questButton = GetWidget(kQuestLogId);
    if (questButton) {
        questButton->Enable(enabled);
        questButton->Draw();
        if (update) ui.wm->UpdateScreen(questButton->x, questButton->y, questButton->width, questButton->height);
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
    if (update) ui.wm->UpdateScreen(chatTextWidget->x, chatTextWidget->y, chatTextWidget->width, chatTextWidget->height);
}

void AdvWindow::UpdateButtons(bool draw, bool update) {
    const int player = world.sw->localPlayer;
    for (int id = kKingdomOverviewId; id <= kEndTurnId; ++id)
        if (Widget* w = GetWidget(id)) static_cast<Button*>(w)->SetPlayerColors(player);
    if (draw) DrawWindow(update, kKingdomOverviewId, kEndTurnId);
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
    win.SetBottomView(std::make_unique<BottomViewResourceMessage>(win.world, &win, s.resourceType, s.resourceQuantity,
                                                                  s.message));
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

void BvMessage(BottomViewState& s, AdvWindow& win, const char* msg) {
    s.message = msg;
    OverrideBottomView(s, win.world, BottomViewState::kMessage, -1);
    UpdBottomView(s, win, true, true, true);
}

}  // namespace h3::ui::advmap
