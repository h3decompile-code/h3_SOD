#include "h3/ui/screens/town_screen.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <optional>

#include "h3/map/player_record.h"
#include "h3/adv/ai_value.h"
#include "h3/adv/economy.h"
#include "h3/adv/garrison.h"
#include "h3/adv/new_week.h"
#include "h3/adv/ownership.h"
#include "h3/adv/town_buy.h"
#include "h3/combat/battle_end.h"
#include "h3/game/town_data.h"
#include "h3/map/newmap_heroes.h"
#include "h3/town/strips.h"
#include "h3/town/town_rules.h"
#include "h3/ui/screens/blacksmith.h"
#include "h3/ui/screens/castle_window.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/mage_guild.h"
#include "h3/ui/screens/market_window.h"
#include "h3/ui/screens/recruit_window.h"
#include "h3/ui/screens/tavern.h"
#include "h3/ui/sprite.h"

namespace h3::ui::screens {

namespace {

#include "h3/ui/screens/town_screen_data.inc"

// Building ids.
constexpr int kMageGuild5 = 4, kTavern = 5, kDock = 6, kFort = 7, kCitadel = 8, kCastle = 9, kVillageHall = 10,
              kTownHall = 11, kCityHall = 12, kCapitol = 13, kMarketplace = 14, kSilo = 15, kBlacksmith = 16,
              kSpecial = 17, kHorde = 18, kHordeUpg = 19, kDockWithBoat = 20, kExtra0 = 21, kExtra1 = 22,
              kExtra2 = 23, kHorde2 = 24, kHorde2Upg = 25, kGrail = 26, kExtra3 = 27, kExtra4 = 28, kExtra5 = 29,
              kDwelling0 = 30, kDwellingUpg0 = 37, kDwelling6Upg = 43;
// Town types.
constexpr int kCastleTown = 0, kRampart = 1, kTower = 2, kInferno = 3, kNecropolis = 4, kDungeon = 5,
              kStronghold = 6, kFortress = 7, kConflux = 8;
// genrltxt.txt lines.
constexpr int kTextHeroLimit = 19, kTextHeroNeedsArmy = 20, kTextTownScreen = 51, kTextBoatBlocked = 52,
              kTextTownGateVisitor = 127, kTextDailyIncome = 256, kTextGarrisonNoRoom = 276, kTextGrowthPerWeek = 589,
              kTextWeeklyGrowth = 590, kTextBasicGrowth = 591, kTextExternalDwellings = 592, kTextGrailPrompt = 0,
              kTextMysticPondEmpty = 678, kTextMysticPondReward = 679;
constexpr int kHelpAdventureWindow = 4;
constexpr int kResourceHelp[8] = {19, 20, 21, 22, 23, 24, 18, 25};  // g_resourceHelpIndices 0x642e70
constexpr int kStatusLimit = 0x50;  // m_statusText
constexpr int kStatueOfLegion = 133;
constexpr int kAdventureSet = 1;

using game::BuildingBit;

bool Built(const game::TownState& t, int b) { return (t.built & BuildingBit(b)) != 0; }
bool Active(const game::TownState& t, int b) { return (t.builtIncluded & BuildingBit(b)) != 0; }

std::string Vfmt(const char* f, ...) {
    char buf[1024];
    va_list a;
    va_start(a, f);
    std::vsnprintf(buf, sizeof buf, f ? f : "", a);
    va_end(a);
    return buf;
}

const char* TownCommand(const ScreenWorld& w, int line) {
    return TextLine(w.db->texts, game::TextFileId::TownCommand, line);
}

// The horde table as s_constHordeEffects reads it: slot 0..3 = the first horde, its upgrade, the second, its upgrade.
void HordeEntry(const game::TownConstants& c, int type, int slot, int& bonus, int& dwelling) {
    const game::Horde& h = c.hordes[type][slot / 2];
    if (slot % 2) {
        bonus = h.upgradedBonus;
        dwelling = h.upgradedLevel;
    } else {
        bonus = h.bonus;
        dwelling = h.level;
    }
}

void Send(Window& win, int codeX, int codeY, int extra, const char* text = nullptr) {
    Message m;
    m.id = kMsgWidget;
    m.codeX = codeX;
    m.codeY = codeY;
    m.extra = extra;
    m.text = text;
    win.BroadcastMessage(m);
}

const game::CreatureInfo& CreatureOf(const ScreenWorld& w, int type) { return (*w.heroTables->creatures)[size_t(type)]; }

// playerData::m_townIds[index] of `player`, unchecked: the town screen's locators and keys index the list by topTown +
// row and the current index, which a hacked town count (above 48) moves past the 48 slots into the record's next fields
// (map::PlayerTownAt). nullopt: refused - an unknown slot (the shipyards' vector) or no record.
std::optional<int> TownSlot(const ScreenWorld& w, int player, int index) {
    const std::optional<int8_t> id = map::PlayerTownAt(w.game->playerTowns[size_t(player)].towns, player, index);
    if (!id) return std::nullopt;
    return int(*id);
}

}  // namespace

// playerData::findTown GOG 0x4baa10: the first index of the town in the player's list (m_numTowns entries, signed),
// -1 for none or for the id -1. The list is unchecked: m_townIds has 72 bytes (+0x40; the model keeps the first 48,
// the rest is in the record), and a count up to 127 reads on over +0x88.. (the placement flag, the padding, the
// shipyards' vector, the resources) — those bytes come from `record`, the player's whole 0x168-byte record. nullopt:
// an index past 48 without a record, or one that reads the shipyards' vector (+0x8c..+0x9b: an allocator byte and heap
// pointers, which the model cannot hold).
std::optional<int> FindTown(const map::PlayerState& player, const map::PlayerTowns& towns, int id,
                            const uint8_t* record) {
    if (id != -1)
        for (int i = 0; i < player.townCount; ++i) {
            int8_t v;
            if (i < map::kPlayerTownCapacity) {
                v = towns.towns[size_t(i)];
            } else {
                const int offset = 0x40 + i;
                if (!record || (offset >= 0x8c && offset < 0x9c)) return std::nullopt;
                v = int8_t(record[offset]);
            }
            if (id == v) return i;
        }
    return -1;
}

void ZBufferDraw(const res::Pcx8& p, int sx, int sy, int sw, int sh, uint16_t* dst, int dx, int dy, int id) {
    constexpr int dw = 800, dh = 600;
    if (dx < 0) {
        sx -= dx;
        sw += dx;
        dx = 0;
    }
    if (dy < 0) {
        sy -= dy;
        sh += dy;
        dy = 0;
    }
    if (dx + sw > dw) sw = dw - dx;
    if (dy + sh > dh) sh = dh - dy;
    if (sw <= 0 || sh <= 0) return;
    for (int y = 0; y < sh; ++y) {
        const uint8_t* in = p.pixels.data() + size_t(sy + y) * size_t(p.scanline) + size_t(sx);
        uint16_t* out = dst + size_t(dy + y) * dw + size_t(dx);
        for (int x = 0; x < sw; ++x)
            if (in[x]) out[x] = uint16_t(id);
    }
}

// ---- townObject ----

TownObject::TownObject(Ui& u, int townType, int objPos, const char* basename) : ui(u) {
    const int slot = objPos + 44 * townType;
    x = kTownObjectPositions[slot][1];
    y = kTownObjectPositions[slot][2];
    objId = objPos;
    icon = ui.GetSprite((std::string(basename) + ".def").c_str());
    numFrames = SpriteFrames(*icon, 0);
    w = int(icon->width);
    h = int(icon->height);
    if (objPos != -1) border = std::make_unique<Border>(ui, x, y, w, h, objPos, 1);
    const char* mask = kTownObjectNames[slot];
    if (mask[0]) {
        std::string name = std::string(mask) + ".pcx";
        outline = ui.GetBitmap816(name.c_str());
        name[1] = 'Z';
        hotspot = ui.GetBitmap816(name.c_str());
    }
}

TownObject::~TownObject() {
    border.reset();
    ui.Dispose(icon);
    if (outline) ui.Dispose(outline);
    if (hotspot) ui.Dispose(hotspot);
}

void TownObject::Draw(const TownManager& m, int incFrame, bool drawHotspots) {
    if (!visible) return;
    const game::TownState& t = m.Town();
    Bitmap16& screen = ui.Screen();
    auto draw = [&](int frame) {
        SpriteDraw(*icon, ui.blend, 0, frame, 0, 0, int(icon->width), int(icon->height), screen, x, y, false, true);
    };
    if (t.type == kDungeon && objId == kExtra0) {
        constexpr int kLitFirst = 10, kLitEnd = 20;
        if (Built(t, kMageGuild5)) {
            draw(kLitFirst);
            if (currFrame != kLitFirst) draw(currFrame);
            if (incFrame == 1 && ++currFrame == kLitEnd) currFrame = kLitFirst;
        } else {
            draw(0);
            if (currFrame != 0) draw(currFrame);
            if (incFrame == 1 && ++currFrame == kLitFirst) currFrame = 0;
        }
    } else {
        if (t.type == kCastleTown && (objId == kDock || objId == kDockWithBoat)) currFrame = Active(t, kCitadel) ? 1 : 0;
        if (numFrames > 2) {
            draw(0);
            if (currFrame != 0) draw(currFrame);
            if (incFrame == 1 && ++currFrame == numFrames) currFrame = 0;
        } else {
            draw(numFrames == 0 ? 0 : currFrame);
        }
    }
    if (m.outlinedObjectId == objId && outline && m.world.townOutlines)
        DrawPcx8(outline->pcx, 0, 0, w, h, screen, x, y, true);
    if (drawHotspots && hotspot)
        ZBufferDraw(hotspot->pcx, 0, 0, w, h, m.Window().zBuffer.data(), x, y, objId + 1);
}

// ---- strip ----

// strip::strip GOG 0x5a9d20: the fields (m_current -2), then drawIcons(update, no divide creature).
Strip::Strip(::h3::ui::Window& window, int x0, int y0, int pos0, int icons0, int iconFrame0, int owner0, int hero0,
             std::optional<town::ArmyRef> group0, bool update, ScreenWorld& w)
    : x(x0), y(y0), pos(pos0), owner(owner0), icons(icons0), win(&window), group(group0), iconFrame(iconFrame0),
      hero(hero0), world(w) {
    DrawIcons(update, -1);
}

// strip::draw GOG 0x5a9d80.
void Strip::Draw(int divideCreature) {
    DrawIcons(true, divideCreature);
    world.ui->wm->UpdateScreen(x, y, 494, 64);
}

// strip::drawIcons GOG 0x5a9db0 (drawNumber inlined: the count text and its status).
void Strip::DrawIcons(bool update, int divideCreature) {
    DrawOwner(iconFrame);
    for (int i = 0; i < 7; ++i) {
        if (!group) {
            DrawMonster(i, 0);
            continue;
        }
        const int type = group->types[i];
        if (type != -1 && group->counts[i] > 0) {
            DrawMonster(i, type + 2);
            world.G(std::to_string(group->counts[i]));
            Message m;
            m.id = kMsgWidget;
            m.codeX = kCmdSetText;
            m.codeY = pos == 0 ? i + 108 : i + 133;
            m.text = world.gText.c_str();
            win->BroadcastMessage(m);
            m.codeX = kCmdSetStatus;
            m.extra = kStDrawn;
            win->BroadcastMessage(m);
            if (divideCreature == type && i != current) DrawSelector(i + 1);
        } else {
            DrawMonster(i, 0);
            if (divideCreature != -1) DrawSelector(i + 1);
        }
    }
    if (divideCreature == -1 && current > -2) DrawSelector(current + 1);
    if (update) win->DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
}

// strip::drawOwner GOG 0x5aa060.
void Strip::DrawOwner(int frame) {
    const auto portrait = [&](int f) { return world.Portrait(f, true); };
    if (pos == 0) {
        if (iconFrame == -1) {
            Send(*win, kCmdClearStatus, 100, kStDrawn);
            Send(*win, kCmdClearStatus, 122, kStDrawn);
        } else if (icons == 0xa1) {
            Send(*win, kCmdSetIconFrame, 100, frame);
            Send(*win, kCmdSetStatus, 100, kStDrawn);
            Send(*win, kCmdClearStatus, 122, kStDrawn);
        } else {
            Send(*win, kCmdSetImage, 122, 0, portrait(frame));
            Send(*win, kCmdSetStatus, 122, kStDrawn);
            Send(*win, kCmdClearStatus, 100, kStDrawn);
        }
        Send(*win, kCmdClearStatus, 123, kStDrawn);
        return;
    }
    if (iconFrame == -1) {
        Send(*win, kCmdClearStatus, 124, kStDrawn);
    } else {
        Send(*win, kCmdSetImage, 124, 0, portrait(frame));
        Send(*win, kCmdSetStatus, 124, kStDrawn);
    }
    Send(*win, kCmdClearStatus, 125, kStDrawn);
}

// strip::drawMonster GOG 0x5aa230.
void Strip::DrawMonster(int i, int frame) {
    const int icon = pos == 0 ? i + 101 : i + 126;
    if (frame == 0) {
        Send(*win, kCmdClearStatus, icon, kStDrawn);
        Send(*win, kCmdClearStatus, pos == 0 ? i + 108 : i + 133, kStDrawn);
    } else {
        Send(*win, kCmdSetIconFrame, icon, frame);
        Send(*win, kCmdSetStatus, icon, kStDrawn);
    }
    Send(*win, kCmdClearStatus, pos == 0 ? i + 115 : i + 140, kStDrawn);
}

// strip::drawSelector (inlined into drawIcons in GOG).
void Strip::DrawSelector(int i) {
    int id;
    if (pos == 0)
        id = i == 0 ? 123 : i + 114;
    else
        id = i == 0 ? 125 : i + 139;
    Send(*win, kCmdSetStatus, id, kStDrawn);
}

// ---- TTownScreenWindow ----

TownScreenWindow::TownScreenWindow(ScreenWorld& w, int currentTown)
    : Window(*w.ui, 0, 0, 800, 600, 1), world(w), currentTownIndex(currentTown) {
    const map::PlayerState& local = w.game->players[size_t(w.localPlayer)];
    topTown = currentTown - 1;
    if (topTown > local.townCount - 3) topTown = local.townCount - 3;
    if (topTown < 0) topTown = 0;
    zBuffer.assign(size_t(height) * size_t(width), 0);
    Ui& u = ui;
    auto icon = [&](int x0, int y0, int w0, int h0, int id0, const char* def, int frame) {
        return Own(std::make_unique<IconWidget>(u, x0, y0, w0, h0, id0, def, frame, 0, false, 0, IconWidget::kPlain));
    };
    Own(std::make_unique<Border>(u, 0, 0, 800, 375, kPanorama, 1));
    Own(std::make_unique<BitmapBorder>(u, 0, 374, 800, 226, kBottom, "townscrn.pcx", 0x800));
    icon(241, 387, 58, 64, kCrest, "crest58.def", 0);
    Own(std::make_unique<BitmapBorder>(u, 241, 387, 58, 64, kGarrisonPortrait, nullptr, 0x800));
    icon(241, 387, 58, 64, kGarrisonPortraitSelector, "twcrport.def", 1);
    Own(std::make_unique<BitmapBorder>(u, 241, 483, 58, 64, kPortrait, nullptr, 0x800));
    icon(241, 483, 58, 64, kVisitingPortraitSelector, "twcrport.def", 1);
    icon(744, 430, 48, 32, kTown0, "ITPA.def", 0);
    icon(744, 462, 48, 32, kTown0 + 1, "ITPA.def", 0);
    icon(744, 494, 48, 32, kTown0 + 2, "ITPA.def", 0);
    icon(744, 494, 48, 32, kSelector, "ITPA.def", 1);
    icon(15, 387, 58, 64, kTownPortrait, "itpt.def", 0);
    icon(80, 413, 38, 38, kHallIcon, "itmtl.def", 0);
    icon(122, 413, 38, 38, kCastleIcon, "itmcl.def", 0);
    Own(std::make_unique<TextWidget>(u, 163, 434, 64, 18, nullptr, "smalfont.fnt", 1, kIncome, 5, 0, 8));
    for (int i = 0; i < 8; ++i) {
        growthBonusIcon[size_t(i)] = Own(std::make_unique<IconWidget>(u, kGrowthIconPos[i][0], kGrowthIconPos[i][1], 32, 32,
                                                                      kBonus0 + i, "cprsmall.def", 0, 0, false, 0,
                                                                      IconWidget::kPlain));
        growthBonusText[size_t(i)] = Own(std::make_unique<TextWidget>(u, kGrowthIconPos[i][0], kGrowthIconPos[i][1] + 32,
                                                                      32, 20, "", "smalfont.fnt", 4, kBonusText0 + i,
                                                                      1, 0, 8));
    }
    for (int row = 0; row < 2; ++row) {
        const int y0 = row == 0 ? 387 : 483, id0 = row == 0 ? 101 : 126;
        for (int k = 0; k < 7; ++k) icon(305 + 62 * k, y0, 58, 64, id0 + k, "twcrport.def", 0);
        for (int k = 0; k < 7; ++k)
            Own(std::make_unique<TextWidget>(u, 305 + 62 * k, y0 + 49, 58, 20, "0", "Verd10B.fnt", 4, id0 + 7 + k, 2, 0, 8));
        for (int k = 0; k < 7; ++k) icon(305 + 62 * k, y0, 58, 64, id0 + 14 + k, "twcrport.def", 1);
    }
    Own(std::make_unique<Button>(u, 744, 414, 48, 16, kUpArrow, "iam014.def", 0, 1, false, 0, 2));
    Own(std::make_unique<Button>(u, 744, 526, 48, 16, kDownArrow, "iam015.def", 0, 1, false, 0, 2));
    Own(std::make_unique<Button>(u, 744, 382, 48, 30, kDivide, "tsbtns.def", 0, 1, false, 32, 2));
    Button* exit = Own(std::make_unique<Button>(u, 744, 544, 48, 30, kExit, "tsbtns.def", 4, 5, true, 28, 2));
    exit->SetHotkey(1);
    Own(std::make_unique<BitmapBackedTextWidget>(u, 7, 555, 734, 19, nullptr, "smalfont.fnt", "TStatBar.pcx", 1,
                                                 kStatusText, 1, 0));
    Own(std::make_unique<TextWidget>(u, 85, 387, 147, 20, nullptr, "medfont.fnt", 1, kTownName, 0, 0, 8));
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

void TownScreenWindow::UpdateTownLocator(int i) {
    const map::PlayerState& local = world.game->players[size_t(world.localPlayer)];
    Message msg;
    msg.id = kMsgWidget;
    msg.codeY = i + kTown0;
    if (i >= local.townCount) {
        msg.codeX = kCmdSetIconFrame;
        msg.extra = 0;
        BroadcastMessage(msg);
        msg.codeX = kCmdClearStatus;
        msg.extra = kStActive;
        BroadcastMessage(msg);
        return;
    }
    const std::optional<int> slot = TownSlot(world, world.localPlayer, i + topTown);
    if (!slot || *slot < 0 || size_t(*slot) >= world.game->towns.size()) {  // getTown(-1): NULL, the original crashes
        world.Refuse(__LINE__);
        return;
    }
    const int townId = *slot;
    msg.codeX = kCmdSetStatus;
    msg.extra = kStActive;
    BroadcastMessage(msg);
    const game::TownState& t = world.game->towns[size_t(townId)];
    msg.codeX = kCmdSetIconFrame;
    msg.extra = game::TownPortraitFrame(t, true);  // town::getPortraitFrame GOG 0x5bd700
    BroadcastMessage(msg);
    if (i + topTown != currentTownIndex) return;
    msg.codeX = kCmdSetStatus;
    msg.codeY = kSelector;
    msg.extra = kStDrawn;
    BroadcastMessage(msg);
    msg.codeX = kCmdSetY;
    msg.extra = (i << 5) + 0x1ae;
    BroadcastMessage(msg);
}

void TownScreenWindow::UpdateTownLocators() {
    BroadcastMessage(kMsgWidget, kCmdClearStatus, kSelector, kStActive | kStDrawn);
    for (int i = 0; i < 3; ++i) UpdateTownLocator(i);
    BroadcastMessage(kMsgWidget, topTown == 0 ? kCmdSetStatus : kCmdClearStatus, kUpArrow, kStDimmedNoDraw);
    const map::PlayerState& local = world.game->players[size_t(world.localPlayer)];
    BroadcastMessage(kMsgWidget, topTown >= local.townCount - 3 ? kCmdSetStatus : kCmdClearStatus, kDownArrow,
                     kStDimmedNoDraw);
    DrawWindow(false, kTown0, kSelector);
}

void TownScreenWindow::DoTownKnob(bool up) {
    const map::PlayerState& local = world.game->players[size_t(world.localPlayer)];
    if (up) {
        if (topTown > 0) --topTown;
    } else if (topTown < local.townCount - 3) {
        ++topTown;
    }
    UpdateTownLocators();
}

void TownScreenWindow::BonusRightClick(int id) {
    const int creature = bonusCreatures[size_t(id)];
    if (creature == -1) return;
    IconWidget* w = growthBonusIcon[size_t(id)];
    NormalDialogArgs a;
    a.text = w->RclickText() ? w->RclickText() : "";
    a.type = 4;
    a.x = w->x + w->width;
    a.y = w->y;
    a.res1 = 0x15;
    a.extra1 = creature;
    world.host->NormalDialog(a);
}

void TownScreenWindow::SetBonusDisplay(game::TownState& t) {
    const game::GameTexts& tx = world.db->texts;
    const game::TownConstants& tc = *world.townConstants;
    adv::GrowthWorld gw;
    gw.creatures = world.heroTables->creatures;
    gw.townConstants = world.townConstants;
    gw.tables = world.heroTables;
    gw.heroes = &world.game->heroes;
    gw.towns = &world.game->towns;
    gw.players = &world.game->players;
    gw.playerTowns = &world.game->playerTowns;
    gw.body = &world.game->map.map.body;
    bonusCreatures.fill(-1);
    int count = 0;
    std::string helpText, rightText;
    const auto castleBonus = [&](int creature) { return adv::CastleGrowthBonus(t, creature, gw).value_or(0); };
    for (int i = 0; i < 7; ++i) {
        if (!Active(t, kDwelling0 + i)) continue;
        int slot = i;
        if (Active(t, kDwellingUpg0 + i)) slot = i + 7;
        const int creature = game::kTownCreatures[t.type][slot];
        const int growth = CreatureOf(world, creature).grow;
        const std::optional<int16_t> rate = adv::GrowthRate(t, slot, gw);
        if (!rate) {
            world.Refuse(__LINE__);
            return;
        }
        int offsetToMon = *rate - growth;
        const char* name = ArmyName(world, creature, 1);
        helpText = Vfmt(world.General(kTextGrowthPerWeek), name);
        rightText = Vfmt(world.General(kTextWeeklyGrowth), name, offsetToMon + growth);
        if (offsetToMon > 0) {
            rightText += Vfmt(world.General(kTextBasicGrowth), growth);
            if (castleBonus(creature) > 0) {
                const int b = Built(t, kCastle) ? kCastle : Built(t, kCitadel) ? kCitadel : kFort;
                rightText += Vfmt("\n%s %+d", BuildingName(tx, t.type, b), castleBonus(creature));
                offsetToMon -= castleBonus(creature);
            }
            if (t.owner >= 0) {
                const std::optional<int32_t> legion = adv::AssembledLegionBonus(t, slot, gw);
                if (!legion) {
                    world.Refuse(__LINE__);
                    return;
                }
                const int assembled = *legion;
                if (assembled > 0) {
                    rightText += Vfmt("\n%s +%d", (*world.heroTables->artifacts)[kStatueOfLegion].name.c_str(), assembled);
                    offsetToMon -= assembled;
                }
                const std::optional<int32_t> pieces = adv::LegionBonus(t, slot, gw);
                if (!pieces) {
                    world.Refuse(__LINE__);
                    return;
                }
                if (*pieces > 0) {
                    int artifact = -1;
                    switch (i) {
                    case 1: artifact = 0x76; break;
                    case 2: artifact = 0x77; break;
                    case 3: artifact = 0x78; break;
                    case 4: artifact = 0x79; break;
                    case 5: artifact = 0x7a; break;
                    }
                    if (artifact == -1) {
                        world.Refuse(__LINE__);  // akArtifactTraits[-1]
                        return;
                    }
                    rightText += Vfmt("\n%s +%d", (*world.heroTables->artifacts)[size_t(artifact)].name.c_str(), *pieces);
                    offsetToMon -= *pieces;
                }
            }
            const std::optional<int32_t> hordeBonus = game::TownHordeBonus(t, slot, tc);
            if (!hordeBonus) {
                world.Refuse(__LINE__);
                return;
            }
            if (*hordeBonus > 0) {
                const std::optional<int32_t> hordeBuilding = game::TownHorde(t, slot, tc);
                if (!hordeBuilding) {
                    world.Refuse(__LINE__);
                    return;
                }
                rightText += Vfmt("\n%s +%d", BuildingName(tx, t.type, *hordeBuilding), *hordeBonus);
                offsetToMon -= *hordeBonus;
            }
            const int generator = t.dwellingBonus[slot];
            if (generator > 0) {
                rightText += Vfmt(world.General(kTextExternalDwellings), generator);
                offsetToMon -= generator;
            }
            if (offsetToMon > 0 && Active(t, kGrail))
                rightText += Vfmt("\n%s %+d", BuildingName(tx, t.type, kGrail), offsetToMon);
        }
        IconWidget* icon = growthBonusIcon[size_t(count)];
        icon->SetIconFrame(creature + 2);
        icon->SetHelpText(helpText.c_str(), rightText.c_str(), true);
        icon->SendMessage(kCmdSetStatus, kStDrawn);
        world.G(Vfmt("+%d", int(*rate)));
        TextWidget* text = growthBonusText[size_t(count)];
        text->SetText(world.gText.c_str());
        text->SetHelpText(helpText.c_str(), rightText.c_str(), true);
        text->SendMessage(kCmdSetStatus, kStDrawn);
        bonusCreatures[size_t(count)] = creature;
        ++count;
    }
    if (t.type == kDungeon && Built(t, kExtra1)) {
        if (t.portalCreature == -1) {
            if (!rng || !adv::SetSummoningGenerator(t, world.game->map.map.objects.dwellings, *world.heroTables->creatures,
                                                    *rng)) {
                world.Refuse(__LINE__);
                return;
            }
        }
        if (t.portalCreature != -1) {
            const char* name = ArmyName(world, t.portalCreature, 1);
            helpText = Vfmt(world.General(kTextGrowthPerWeek), name);
            rightText = Vfmt(world.General(kTextWeeklyGrowth), name, 0);
            IconWidget* icon = growthBonusIcon[size_t(count)];
            icon->SetIconFrame(t.portalCreature + 2);
            icon->SetHelpText(helpText.c_str(), rightText.c_str(), true);
            icon->SendMessage(kCmdSetStatus, kStDrawn);
            TextWidget* text = growthBonusText[size_t(count)];
            text->SetText("+0");
            text->SetHelpText(helpText.c_str(), rightText.c_str(), true);
            text->SendMessage(kCmdSetStatus, kStDrawn);
            bonusCreatures[size_t(count)] = t.portalCreature;
            ++count;
        }
    }
    for (int i = count; i < 8; ++i) {
        growthBonusIcon[size_t(i)]->SendMessage(kCmdClearStatus, kStDrawn);
        growthBonusIcon[size_t(i)]->SetHelpText("", "", true);
        growthBonusText[size_t(i)]->SendMessage(kCmdClearStatus, kStDrawn);
        growthBonusText[size_t(i)]->SetHelpText("", "", true);
    }
}

// ---- getBuildingInfo ----

std::string BuildingInfo(const ScreenWorld& world, const game::TownState& t, int building, bool includeTitle,
                         bool extended) {
    const game::GameTexts& tx = world.db->texts;
    const auto cell = [](const std::vector<const char*>& v, int i) -> std::string {
        return i >= 0 && size_t(i) < v.size() && v[size_t(i)] ? v[size_t(i)] : "";
    };
    const auto& neutral = tx.Table(game::TextTableId::NeutralBuildings).b;
    const auto& special = tx.Table(game::TextTableId::SpecialBuildings).b;
    const int type = t.type;
    std::string buffer;
    if (building < kSpecial) {
        if (building == kBlacksmith)
            buffer = cell(neutral, type + 19);
        else if (building == kSilo)
            buffer = cell(special, type * 11 + 10);
        else
            buffer = cell(neutral, building);
    } else if (building < kDwelling0) {
        buffer = cell(special, type * 11 + building - 17);
        if (type == kRampart && extended && (building == kExtra0 || building == kSpecial)) {
            if (building == kExtra0) buffer += "\n\n" + cell(special, 11 + 0);
            buffer += "\n\n";
            if (t.mysticPondCount == 0)
                buffer += world.General(kTextMysticPondEmpty);
            else
                buffer += Vfmt(world.General(kTextMysticPondReward), int(t.mysticPondCount),
                               TextLine(tx, game::TextFileId::ResourceNames, t.mysticPondType));
        }
    } else {
        return cell(tx.Table(game::TextTableId::Dwellings).b, type * 14 + building - 30);
    }
    if (includeTitle) return Vfmt("{%s}\n\n", BuildingName(tx, type, building)) + buffer;
    return buffer;
}

// ---- townManager ----

TownManager::TownManager(ScreenWorld& w, TownScreenWorld& t) : world(w), tw(t) {
    world.castleOpen = 0;
    world.townObjToBuild = &objToBuild;  // buyBuild's m_objToBuild (RunBuyBuild through the host)
    world.townManager = this;
}

TownManager::~TownManager() {
    if (world.townObjToBuild == &objToBuild) world.townObjToBuild = nullptr;
    if (world.townManager == this) world.townManager = nullptr;
}

void TownManager::SetupExtraStuff() {
    map::NewMapGame& g = *world.game;
    game::TownState& t = Town();
    if (tw.buildAllBuildings) {
        for (int i = 0; i < 44; ++i) {
            if (Active(t, i) || !(world.townConstants->allowed[t.type] & BuildingBit(i))) continue;
            if (!tw.services || adv::BuildBuilding(g, world.townToView, i, false, true, *tw.services->buy) != 0)
                world.Refuse(__LINE__);
        }
        return;
    }
    int b = -1;
    switch (t.type) {
    case kCastleTown:
    case kFortress: b = kExtra2; break;
    case kStronghold: b = kExtra3; break;
    case kConflux: b = kExtra1; break;
    }
    if (b != -1 && !game::CreateBuilding(t, b, *world.townConstants, *world.heroTables->creatures)) world.Refuse(__LINE__);
}

int TownManager::Open() {
    // not ported: CDPlayHeroes::setNetMsgHandler GOG 0x553770 — the network messages (no multiplayer).
    Ui& ui = *world.ui;
    // UI round 21: a town type outside 0..8 (a hacked save's byte) indexes every per-type table of the screen unchecked;
    // for all 247 such values the original faults building the town's objects (townObject's sprintf of the building
    // name, GOG 0x61da42, or GetNumFrames of a DEF that is not found, 0x5c2f1d; Diff_TownScreen's uitest21 probe),
    // before updateTownInfo's setBonusDisplay (its dwelling-loop "" arm, 0x5c5c75, needs such a type). Not reproduced.
    if (Town().type >= game::kTownTypeCount) {
        world.Crash(__LINE__);
        return -1;
    }
    ui.input->Flush();
    world.host->SetPointer(1, kAdventureSet);  // startMouseThread
    std::array<uint8_t, 0x168> record{};
    const bool hasRecord = world.host && world.host->PlayerRecord(world.localPlayer, record);
    const std::optional<int> index =
        FindTown(world.game->players[size_t(world.localPlayer)], world.game->playerTowns[size_t(world.localPlayer)],
                 Town().number, hasRecord ? record.data() : nullptr);
    if (!index) world.Refuse(__LINE__);
    const int found = index.value_or(-1);
    townWindow = std::make_unique<TownScreenWindow>(world, found);
    townWindow->rng = tw.recruit ? tw.recruit->rng : nullptr;
    ui.timers[0] = ui.Time() + 150;
    objToBuild = -1;
    monPix.fill(nullptr);
    currIndex = srcIndex = destIndex = -1;
    command = -1;
    loadedTownType = -1;
    world.castleOpen = 0;
    state.lastHover = -1;
    state.lastQualifier = 0;
    townObjectCount = 0;
    currStrip = srcStrip = destStrip = nullptr;
    divideStatus = 0;
    statusText.clear();
    outlinedObjectId = -1;
    townWindow->currentTownIndex = found;
    SetupExtraStuff();
    resourceDisplay = std::make_unique<ResourceDisplay>(world, townWindow.get(), false);
    SetupTown(true);
    world.host->SetPointer(0, kAdventureSet);  // stopMouseThread
    status = 1;
    ui.input->Flush();
    game::TownState& t = Town();
    for (int hero : {t.garrisonHero, t.visitingHero}) {
        if (hero == -1) continue;
        if (!tw.services || adv::ApplySpecialBuildingEffect(*world.game, t, world.game->heroes[size_t(hero)],
                                                             *tw.services->buy) != 0)
            world.Refuse(__LINE__);
    }
    return 0;
}

void TownManager::SetupTown(bool fade) {
    Ui& ui = *world.ui;
    TownScreenWindow& win = *townWindow;
    game::TownState& t = Town();
    if (town::UpdateShipyard(*world.game, world.townToView, *world.townConstants, *world.heroTables->creatures) != 0)
        world.Refuse(__LINE__);
    if (t.name.find('%') != std::string::npos) world.Refuse(__LINE__);  // sprintf(g_text, name)
    Message msg;
    msg.id = kMsgWidget;
    world.G(t.name);
    msg.codeX = kCmdSetText;
    msg.codeY = TownScreenWindow::kTownName;
    msg.text = world.gText.c_str();
    win.BroadcastMessage(msg);
    world.G(world.General(kTextTownScreen));
    msg.codeY = TownScreenWindow::kStatusText;
    msg.text = world.gText.c_str();
    win.BroadcastMessage(msg);
    msg.codeX = kCmdSetIconFrame;
    msg.codeY = TownScreenWindow::kTownPortrait;
    msg.extra = game::TownPortraitFrame(t, false);  // town::getPortraitFrame GOG 0x5bd700
    win.BroadcastMessage(msg);
    msg.codeX = kCmdSetStatus;
    msg.extra = kStDimmedNoDraw;
    msg.codeY = TownScreenWindow::kDivide;
    win.BroadcastMessage(msg);
    msg.codeX = kCmdSetPlayerColors;
    msg.codeY = TownScreenWindow::kBottom;
    msg.extra = world.localPlayer;
    win.BroadcastMessage(msg);
    if (!fade) win.DrawWindow(false, TownScreenWindow::kBottom, TownScreenWindow::kTownPortrait);
    if (loadedTownType != t.type) {
        if (loadedTownType != -1) UnloadTown();
        resourceDisplay->Update(true, false);
        panorama = std::make_unique<BitmapBorder16>(ui, 0, 0, 800, 374, TownScreenWindow::kPanorama,
                                                    (std::string(kTownBackgroundPrefix[t.type]) + "Back.pcx").c_str(),
                                                    0x800);
        townObjectCount = 0;
        for (int i = 0; i < 44; ++i) {
            const int obj = kTownBuildOrder[t.type][i];
            if (obj == -1) continue;
            auto o = std::make_unique<TownObject>(ui, t.type, obj, kTownBuildingSprites[t.type][obj]);
            if (o->border) {
                if (!Built(t, obj)) {
                    o->border->status &= ~kStActive;
                    o->visible = false;
                }
                win.AddWidget(o->border.get(), -1);
            }
            townObjects[size_t(townObjectCount++)] = std::move(o);
        }
        if (fade && !ui.wm->waitingForFadeIn) ui.wm->FadeScreen(1, 4, true);
        ui.wm->AddWindow(&win, 0, true);
    } else {
        townObjectCount = 0;
        for (int i = 0; i < 44; ++i) {
            const int obj = kTownBuildOrder[t.type][i];
            if (obj == -1) continue;
            TownObject& o = *townObjects[size_t(townObjectCount)];
            if (o.border) {
                if (!Built(t, obj)) {
                    o.border->status &= ~kStActive;
                    o.visible = false;
                } else {
                    o.border->status |= kStActive;
                    o.visible = true;
                }
            }
            o.currFrame = 0;
            ++townObjectCount;
        }
        if (fade && !ui.wm->waitingForFadeIn) ui.wm->FadeScreen(1, 4, true);
        heroStrip.reset();
        garrisonStrip.reset();
    }
    win.UpdateTownLocators();
    world.host->StartMusic(kTownMusic[t.type]);
    NewStrips();
    loadedTownType = t.type;
    destStrip = srcStrip = currStrip = nullptr;
    destIndex = srcIndex = currIndex = -2;
    for (int slot = 0; slot < 7; ++slot) {
        state.currentDwelling[size_t(slot)] = uint8_t(Active(t, kDwellingUpg0 + slot) ? slot + 7 : slot);
        monPix[size_t(slot)] =
            ui.GetSprite(CreatureOf(world, game::kTownCreatures[t.type][state.currentDwelling[size_t(slot)]]).defName.c_str());
    }
    RedrawTownScreen();
    if (fade) ui.wm->FadeScreen(0, 4, false);
}

void TownManager::NewStrips() {
    map::NewMapGame& g = *world.game;
    game::TownState& t = Town();
    TownScreenWindow& win = *townWindow;
    if (t.garrisonHero != -1) {
        game::HeroState& h = g.heroes[size_t(t.garrisonHero)];
        garrisonStrip = std::make_unique<Strip>(win, 0xf1, 0x183, 0, 0xa2, h.picture, t.owner, t.garrisonHero,
                                                town::ArmyRef{h.armyTypes, h.armyCounts}, false, world);
    } else {
        garrisonStrip = std::make_unique<Strip>(win, 0xf1, 0x183, 0, 0xa1, t.owner, t.owner, -1,
                                                town::ArmyRef{t.garrisonTypes, t.garrisonCounts}, false, world);
    }
    if (t.visitingHero != -1) {
        game::HeroState& h = g.heroes[size_t(t.visitingHero)];
        heroStrip = std::make_unique<Strip>(win, 0xf1, 0x1e3, 1, 0xa2, h.picture, h.owner, t.visitingHero,
                                            town::ArmyRef{h.armyTypes, h.armyCounts}, false, world);
        if (Active(t, 0)) {
            if (!tw.services) {
                world.Refuse(__LINE__);
            } else {
                map::TownWorld townWorld = adv::PlayTownWorld(g, *tw.services->buy->own);
                townWorld.spells = world.heroTables->spells;
                map::HeroPlacement hp;
                hp.towns = &townWorld;
                hp.heroes = &g.heroes;
                hp.rus = tw.services->buy->own->rus;
                if (map::GiveTownSpells(t, -1, hp) != 0) world.Refuse(__LINE__);
            }
        }
    } else {
        heroStrip = std::make_unique<Strip>(win, 0xf1, 0x1e3, 1, 0xa2, -1, world.localPlayer, -1, std::nullopt, false,
                                            world);
    }
    destStrip = srcStrip = nullptr;
    destIndex = srcIndex = -1;
}

void TownManager::UnloadTown() {
    for (res::Def*& d : monPix)
        if (d) world.ui->Dispose(d);
    heroStrip.reset();
    garrisonStrip.reset();
    for (int i = 0; i < townObjectCount; ++i) {
        townWindow->RemoveWidget(townObjects[size_t(i)]->border.get());
        townObjects[size_t(i)].reset();
    }
    panorama.reset();
}

void TownManager::Close() {
    // not ported: CDPlayHeroes::setNetMsgHandler GOG 0x553770 — the network messages (no multiplayer).
    Ui& ui = *world.ui;
    UnloadTown();
    if (townWindow) {
        ui.wm->RemoveWindow(townWindow.get());
        townWindow.reset();
    }
    resourceDisplay.reset();
    ui.wm->FadeScreen(1, 4, true);
    status = 0;
}

void TownManager::ChangeTown(bool fade) {
    // As Open: another town of a type outside 0..8 faults the original in setupTown's objects. Not reproduced: the
    // dialog ends (Main).
    if (Town().type >= game::kTownTypeCount) {
        world.Crash(__LINE__);
        badTownType = true;
        return;
    }
    world.host->SetPointer(1, kAdventureSet);
    SetupExtraStuff();
    SetupTown(fade);
    Message msg;
    msg.id = kMsgWidget;
    msg.codeY = -1;
    SetCommandAndText(msg);
    world.host->SetPointer(0, kAdventureSet);
}

void TownManager::UpdateTownInfo() {
    game::TownState& t = Town();
    TownScreenWindow& win = *townWindow;
    Message msg;
    msg.id = kMsgWidget;
    int frame = 0;
    if (Built(t, kTownHall))
        frame = 1;
    else if (Built(t, kCityHall))
        frame = 2;
    else if (Built(t, kCapitol))
        frame = 3;
    msg.extra = frame;
    msg.codeX = kCmdSetIconFrame;
    msg.codeY = TownScreenWindow::kHallIcon;
    win.BroadcastMessage(msg);
    frame = 3;
    if (Built(t, kFort))
        frame = 0;
    else if (Built(t, kCitadel))
        frame = 1;
    else if (Built(t, kCastle))
        frame = 2;
    msg.extra = frame;
    msg.codeY = TownScreenWindow::kCastleIcon;
    win.BroadcastMessage(msg);
    world.G(std::to_string(int(int16_t(adv::GoldIncome(t, true)))));
    msg.codeX = kCmdSetText;
    msg.codeY = TownScreenWindow::kIncome;
    msg.text = world.gText.c_str();
    win.BroadcastMessage(msg);
    win.SetBonusDisplay(t);
}

void TownManager::DrawTown(bool update, int incFrame, bool drawHotspots) {
    if (drawHotspots) std::fill(townWindow->zBuffer.begin(), townWindow->zBuffer.end(), uint16_t(0));
    panorama->Draw2();
    for (int i = 0; i < townObjectCount; ++i) townObjects[size_t(i)]->Draw(*this, incFrame, drawHotspots);
    if (update) world.ui->wm->UpdateScreen(0, 0, 800, 374);
}

void TownManager::RedrawTownScreen() {
    DrawTown(false, 1, true);
    TownScreenWindow& win = *townWindow;
    Send(win, kCmdSetText, TownScreenWindow::kStatusText, 0, statusText.c_str());
    int creature = -1;
    if (divideStatus) {
        // setupTown (a change of town by the arrow keys or the town list) clears m_srcStrip but not m_divideStatus:
        // with the split mode on the original reads m_srcStrip->m_group through NULL here (GOG 0x5d54bc) and faults.
        if (!srcStrip || !srcStrip->group) {
            world.Crash(__LINE__);
            return;
        }
        creature = srcStrip->group->types[srcIndex];
    }
    resourceDisplay->Update(true, false);
    garrisonStrip->DrawIcons(false, creature);
    heroStrip->DrawIcons(false, creature);
    UpdateTownInfo();
    win.DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    world.ui->wm->UpdateScreen();
}

void TownManager::ResetStrips() {
    if (srcStrip) srcStrip->current = -2;
    if (destStrip) destStrip->current = -2;
    divideStatus = 0;
    heroStrip->Draw(-1);
    garrisonStrip->Draw(-1);
    destStrip = srcStrip = nullptr;
    destIndex = srcIndex = -2;
    world.ui->wm->BroadcastMessage(kMsgWidget, kCmdSetStatus, TownScreenWindow::kDivide, kStUpdate | kStDimmed);
}

void TownManager::SetStatus(std::string text) {
    if (text.size() >= size_t(kStatusLimit)) world.Refuse(__LINE__);
    statusText = std::move(text);
}

void TownManager::ShowText() {
    TownScreenWindow& win = *townWindow;
    Send(win, kCmdSetText, TownScreenWindow::kStatusText, 0, statusText.c_str());
    win.DrawWindow(false, TownScreenWindow::kStatusText, TownScreenWindow::kStatusText);
    world.ui->wm->UpdateScreen(7, 0x22b, 0x2de, 0x13);
}

void TownManager::SetHeroCommand() {
    if (!srcStrip || !destStrip) return;
    const game::TownState& t = Town();
    const auto name = [&](int hero) -> std::string {
        if (hero < 0) {
            world.Refuse(__LINE__);  // getHero(-1)->m_name
            return "";
        }
        return game::HeroNameText(world.game->heroes[size_t(hero)]);  // m_name: strlen to the NUL
    };
    if (srcStrip == destStrip) {
        SetStatus(Vfmt(TownCommand(world, 4), name(srcStrip->pos ? t.visitingHero : t.garrisonHero).c_str()));
        command = 4;
        return;
    }
    const auto owner = [&](int hero) {
        if (hero < 0) {
            world.Refuse(__LINE__);
            return -1;
        }
        return int(world.game->heroes[size_t(hero)].owner);
    };
    if (!srcStrip->pos) {
        if (t.visitingHero == -1) {
            SetStatus(Vfmt(TownCommand(world, 6), name(t.garrisonHero).c_str()));
            command = 8;
            return;
        }
        if (owner(t.garrisonHero) == owner(t.visitingHero)) {
            SetStatus(Vfmt(TownCommand(world, 7), name(t.garrisonHero).c_str(), name(t.visitingHero).c_str()));
            command = 9;
            return;
        }
    } else if (owner(t.visitingHero) == t.owner) {
        if (t.garrisonHero == -1) {
            SetStatus(Vfmt(TownCommand(world, 6), name(t.visitingHero).c_str()));
            command = 7;
            return;
        }
        SetStatus(Vfmt(TownCommand(world, 7), name(t.visitingHero).c_str(), name(t.garrisonHero).c_str()));
        command = 9;
        return;
    }
    SetStatus(TownCommand(world, 9));
}

void TownManager::SetArmyCommand(bool splitEnabled) {
    command = -1;
    bool restricted = false;
    if (town::NumArmies(*srcStrip->group) == 1) {
        if ((srcStrip == heroStrip.get() || Town().garrisonHero != -1) && destStrip != srcStrip) restricted = true;
    }
    if (srcStrip == destStrip && srcIndex == destIndex) {
        SetStatus(Vfmt(TownCommand(world, 4), ArmyName(world, srcStrip->group->types[srcIndex], 2)));
        command = 1;
        return;
    }
    const int selOwner = srcStrip->owner;
    if (selOwner != world.localPlayer) {
        SelectArmy(destStrip, destIndex, false);
        return;
    }
    if (!destStrip->group) {
        world.Refuse(__LINE__);  // m_group->m_armies through NULL
        return;
    }
    const int anchor = destStrip->group->types[destIndex];
    const int sel = srcStrip->group->types[srcIndex];
    if (anchor == sel && selOwner == destStrip->owner) {
        if (splitEnabled) {
            SetStatus(Vfmt(TownCommand(world, 0), ArmyName(world, sel, 1)));
            command = 5;
            return;
        }
        if (restricted) {
            SetStatus(TownCommand(world, 1));
            return;
        }
        SetStatus(Vfmt(TownCommand(world, 2), ArmyName(world, sel, 1)));
        command = 2;
        return;
    }
    if (splitEnabled) {
        if (anchor == -1) {
            SetStatus(Vfmt(TownCommand(world, 3), ArmyName(world, sel, 1)));
            command = 5;
            return;
        }
    } else if (anchor == -1) {
        if (restricted) {
            SetStatus(TownCommand(world, 5));
            return;
        }
        SetStatus(Vfmt(TownCommand(world, 6), ArmyName(world, sel, 2)));
        command = 3;
        return;
    }
    if (destStrip->owner != selOwner) {
        SelectArmy(destStrip, destIndex, false);
        return;
    }
    SetStatus(Vfmt(TownCommand(world, 7), ArmyName(world, sel, 2), ArmyName(world, anchor, 2)));
    command = 3;
}

void TownManager::SelectArmy(Strip* from, int slot, bool isOwnerCell) {
    currStrip = from;
    currIndex = slot;
    if (!from->group || from->group->types[slot] < 0) {
        SetStatus(TownCommand(world, 11));
        command = -2;
        return;
    }
    const char* name = ArmyName(world, from->group->types[slot], from->group->counts[slot]);
    if (isOwnerCell)
        SetStatus(Vfmt(TownCommand(world, from->pos ? 34 : 33), name));
    else
        SetStatus(Vfmt(TownCommand(world, from->pos ? 32 : 12), name));
    command = 0;
}

void TownManager::ArmyCommand(Strip* which, int i, int shift) {
    if (!which->group) return;
    if (srcIndex >= 0 && srcStrip->owner == world.localPlayer) {
        destStrip = which;
        destIndex = i;
        SetArmyCommand(divideStatus || shift);
    } else {
        SelectArmy(which, i, false);
    }
}

int TownManager::Hover(const Message& msg) const {
    int code = msg.codeY;
    if (code >= 0 && code <= kDwelling6Upg) {
        const int at = msg.mouseY * 800 + msg.mouseX;
        if (at < 0 || at >= 800 * 600) {
            world.Refuse(__LINE__);
            return -1;
        }
        code = townWindow->zBuffer[size_t(at)] - 1;
    }
    return code;
}

void TownManager::SetCommandAndText(Message& msg) {
    const game::TownState& t = Town();
    const game::GameTexts& tx = world.db->texts;
    int code = msg.codeY;
    const bool inBand = code >= 0 && code <= kDwelling6Upg;
    if (inBand) code = Hover(msg);
    outlinedObjectId = inBand && code >= 0 && code <= kDwelling6Upg ? code : -1;  // playImmEffect("GuiPop", 1)
    command = -2;
    TownScreenWindow& win = *townWindow;
    const auto hordeCreature = [&](const uint8_t (&table)[9][2], int index) {
        return game::kTownCreatures[t.type][table[t.type][index]];
    };
    switch (code) {
    case -1:
    case TownScreenWindow::kPanorama: SetStatus(""); break;
    case 0: case 1: case 2: case 3: case 4: SetStatus(TownCommand(world, 14)); break;
    case kTavern: SetStatus(TownCommand(world, 16)); break;
    case kDock:
    case kDockWithBoat: SetStatus(TownCommand(world, 17)); break;
    case kCastle: SetStatus(TownCommand(world, 18)); break;
    case kBlacksmith: SetStatus(TownCommand(world, 19)); break;
    case kCityHall: SetStatus(TownCommand(world, 23)); break;
    case kCapitol: SetStatus(TownCommand(world, 24)); break;
    case kMarketplace: SetStatus(TownCommand(world, 26)); break;
    case kSilo: SetStatus(TownCommand(world, 27)); break;
    case kHorde:
    case kHordeUpg:
        SetStatus(Vfmt(TownCommand(world, 21), ArmyName(world, hordeCreature(kHordeDwelling, code - kHorde), 2)));
        break;
    case kHorde2:
    case kHorde2Upg:
        SetStatus(Vfmt(TownCommand(world, 21), ArmyName(world, hordeCreature(kHorde2Dwelling, code - kHorde2), 2)));
        break;
    case kSpecial:
    case kExtra0:
    case kExtra1:
    case kExtra2:
    case kGrail: SetStatus(BuildingName(tx, t.type, code)); break;
    case TownScreenWindow::kCrest:
    case TownScreenWindow::kGarrisonPortrait:
    case TownScreenWindow::kGarrisonPortraitSelector:
        if (srcIndex == -1) {
            destStrip = garrisonStrip.get();
            destIndex = -1;
            SetHeroCommand();
        } else {
            currStrip = garrisonStrip.get();
            currIndex = -1;
            if (t.garrisonHero == -1) {
                SetStatus(TownCommand(world, 11));
                command = -2;
            } else {
                SetStatus(Vfmt(TownCommand(world, 12), game::HeroNameText(world.game->heroes[size_t(t.garrisonHero)]).c_str()));
                command = 0;
            }
        }
        break;
    case 115: case 116: case 117: case 118: case 119: case 120: case 121:
        ArmyCommand(garrisonStrip.get(), code - 115, msg.qualifier & 3);
        break;
    case TownScreenWindow::kPortrait:
    case TownScreenWindow::kVisitingPortraitSelector:
        if (srcIndex == -1 && heroStrip->owner == world.localPlayer) {
            destStrip = heroStrip.get();
            destIndex = -1;
            SetHeroCommand();
        } else if (t.visitingHero == -1) {
            SetStatus(TownCommand(world, 11));
        } else {
            currStrip = heroStrip.get();
            currIndex = -1;
            SetStatus(Vfmt(TownCommand(world, 32), game::HeroNameText(world.game->heroes[size_t(t.visitingHero)]).c_str()));
            command = 0;
        }
        break;
    case 140: case 141: case 142: case 143: case 144: case 145: case 146:
        ArmyCommand(heroStrip.get(), code - 140, msg.qualifier & 3);
        break;
    case 50: SetStatus(TownCommand(world, 25)); break;
    case TownScreenWindow::kDivide:
        if (srcIndex == -2 || srcIndex < 0)
            SetStatus(TownCommand(world, 3));
        else
            SetStatus(Vfmt(TownCommand(world, 0), ArmyName(world, srcStrip->group->types[srcIndex], 2)));
        break;
    case 30: case 31: case 32: case 33: case 34: case 35: case 36:
    case 37: case 38: case 39: case 40: case 41: case 42: case 43:
        SetStatus(Vfmt(TownCommand(world, 21), ArmyName(world, game::kTownCreatures[t.type][code - kDwelling0], 2)));
        break;
    case TownScreenWindow::kTown0:
    case TownScreenWindow::kTown0 + 1:
    case TownScreenWindow::kTown0 + 2: {
        const int id = TownSlot(world, world.localPlayer, win.topTown + code - TownScreenWindow::kTown0).value_or(-1);
        if (id < 0 || size_t(id) >= world.game->towns.size()) {
            world.Refuse(__LINE__);
            break;
        }
        SetStatus(Vfmt(TownCommand(world, 4), world.game->towns[size_t(id)].name.c_str()));
        break;
    }
    case 164: case 165: case 166: case 167: case 168: case 169: case 170: {
        const char* help = win.growthBonusIcon[size_t(code - TownScreenWindow::kBonus0)]->HelpText();
        SetStatus(help ? help : "");
        break;
    }
    case TownScreenWindow::kHallIcon:
        if (Built(t, kVillageHall)) {
    case kVillageHall:
            SetStatus(TownCommand(world, 20));
        } else if (Built(t, kTownHall)) {
    case kTownHall:
            SetStatus(TownCommand(world, 22));
        } else if (Built(t, kCityHall)) {
            SetStatus(TownCommand(world, 23));
        } else {
            SetStatus(TownCommand(world, 24));
        }
        break;
    case TownScreenWindow::kCastleIcon:
        if (Built(t, kFort)) {
    case kFort:
            SetStatus(TownCommand(world, 28));
        } else if (Built(t, kCitadel)) {
    case kCitadel:
            SetStatus(TownCommand(world, 29));
        } else if (Built(t, kCastle)) {
            SetStatus(TownCommand(world, 18));
        } else {
            SetStatus("");
        }
        break;
    case TownScreenWindow::kIncome: SetStatus(world.General(kTextDailyIncome)); break;
    case 172: case 173: case 174: case 175: case 176: case 177: case 178: {
        const char* help = win.growthBonusIcon[size_t(code - TownScreenWindow::kBonusText0)]->HelpText();
        SetStatus(help ? help : "");
        break;
    }
    case 0x3e9: case 0x3ea: case 0x3eb: case 0x3ec: case 0x3ed: case 0x3ee: case 0x3ef: case 0x3f0:
        SetStatus(HelpText(tx, kHelpAdventureWindow, kResourceHelp[code - 0x3e9], false));
        break;
    case 0x3f1: case 0x3f2: case 0x3f3: case 0x3f4: case 0x3f5: case 0x3f6: case 0x3f7:
        SetStatus(HelpText(tx, kHelpAdventureWindow, kResourceHelp[code - 0x3f1], false));
        break;
    case TownScreenWindow::kExit: SetStatus(TownCommand(world, 8)); break;
    default: SetStatus(""); break;
    }
    ShowText();
}

void TownManager::BuildingPopup(int building, bool rightClick) {
    const game::TownState& t = Town();
    NormalDialogArgs a;
    a.text = BuildingInfo(world, t, building, true, true);
    a.type = rightClick ? 4 : 1;
    a.res1 = t.type + 0x16;
    a.extra1 = building;
    world.host->NormalDialog(a);
}

void TownManager::DoCommand(int inCommand) {
    map::NewMapGame& g = *world.game;
    game::TownState& t = Town();
    const bool localHuman = world.LocalHuman(world.currentPlayer);
    const adv::OwnershipContext* own = tw.services ? tw.services->buy->own : nullptr;
    const auto rebuild = [&]() {
        heroStrip.reset();
        garrisonStrip.reset();
        NewStrips();
    };
    const auto heroOf = [](const Strip* s) { return s->hero; };
    switch (inCommand) {
    case 0:
        if (!currStrip) return;
        srcStrip = currStrip;
        srcIndex = currIndex;
        garrisonStrip->current = -2;
        heroStrip->current = -2;
        srcStrip->current = srcIndex;
        garrisonStrip->Draw(-1);
        heroStrip->Draw(-1);
        world.ui->wm->BroadcastMessage(kMsgWidget,
                                       srcStrip->owner == world.localPlayer && currIndex > -1 ? kCmdClearStatus : kCmdSetStatus,
                                       TownScreenWindow::kDivide, kStUpdate | kStDimmed);
        break;
    case 1:
        if (!destStrip) return;
        world.host->ViewArmyOf(*destStrip->group, destIndex, heroOf(destStrip), world.townToView, 0x77, 0x14,
                               !world.castleOpen && (destStrip->hero == -1 || town::NumArmies(*destStrip->group) > 1),
                               false);
        world.Unknown();
        resourceDisplay->Update(true, true);
        ResetStrips();
        break;
    case 2:
        if (!srcStrip || !destStrip) return;
        if (localHuman) {
            town::MergeStacks(*srcStrip->group, srcIndex, *destStrip->group, destIndex, destStrip == srcStrip);
            ResetStrips();
        }
        break;
    case 3:
        if (localHuman) {
            town::SwapStacks(*srcStrip->group, srcIndex, *destStrip->group, destIndex);
            ResetStrips();
        }
        break;
    case 4:
        world.host->HeroView(srcStrip->pos ? t.visitingHero : t.garrisonHero, 1, 0, false);
        world.Unknown();
        ResetStrips();
        break;
    case 5:
        if (localHuman) {
            divideStatus = 0;
            const bool garrisonHero = t.garrisonHero != -1;
            world.host->SplitStacks(srcStrip->hero, srcStrip->hero == -1 ? world.townToView : -1, srcIndex,
                                    destStrip->hero, destStrip->hero == -1 ? world.townToView : -1, destIndex,
                                    srcStrip != garrisonStrip.get() || garrisonHero,
                                    destStrip != garrisonStrip.get() || garrisonHero);
            world.Unknown();
            ResetStrips();
        }
        break;
    case 7:
        if (localHuman) {
            bool refused = false;
            if (!own || town::MoveHeroToGarrison(g, world.townToView, true, *own, refused) != 0) {
                world.Refuse(__LINE__);
                return;
            }
            if (refused) {
                NormalDialogArgs a;
                a.text = world.General(kTextGarrisonNoRoom);
                world.host->NormalDialog(a);
            } else {
                rebuild();
            }
            ResetStrips();
        }
        break;
    case 8:
        if (localHuman) {
            const map::PlayerState& p = g.players[size_t(t.owner)];
            const std::optional<town::ArmyRef> army = town::TownArmy(g, t);
            if (!army || !own) {
                world.Refuse(__LINE__);
                return;
            }
            if (p.heroCount >= 8) {
                NormalDialogArgs a;
                a.text = Vfmt(world.General(kTextHeroLimit), int(p.heroCount));
                world.host->NormalDialog(a);
            } else if (town::NumArmies(*army) == 0) {
                NormalDialogArgs a;
                a.text = world.General(kTextHeroNeedsArmy);
                world.host->NormalDialog(a);
            } else {
                bool refused = false;
                if (town::MoveHeroFromGarrison(g, world.townToView, true, *own, refused) != 0) {
                    world.Refuse(__LINE__);
                    return;
                }
                rebuild();
            }
            ResetStrips();
        }
        break;
    case 9:
        if (localHuman) {
            if (!own || town::SwapTownHeroes(g, world.townToView, true, world.currentPlayer, *own) != 0) {
                world.Refuse(__LINE__);
                return;
            }
            rebuild();
            ResetStrips();
        }
        break;
    }
    state.lastHover = -1;
}

void TownManager::CycleOutline(int objectIndex, int x0, int y0, int w0, int h0) {
    Ui& ui = *world.ui;
    TownObject& o = *townObjects[size_t(objectIndex)];
    outlinedObjectId = o.objId;
    if (!o.outline) {
        world.Refuse(__LINE__);
        return;
    }
    uint16_t& entry = o.outline->pcx.pal16[96];
    const uint16_t saved = entry;
    for (int i = 128; i < 135; ++i) {
        const uint32_t next = ui.Time() + 100;
        entry = (*ui.systemPalette)[size_t(i)];
        DrawTown(false, 1, true);
        ui.wm->UpdateScreen(x0, y0, w0, h0);
        ui.DelayTil(next);
    }
    entry = saved;
    DrawTown(false, 1, true);
    ui.wm->UpdateScreen(x0, y0, w0, h0);
}

void TownManager::BuildObj(int buildingId) {
    game::TownState& t = Town();
    if (Active(t, buildingId)) return;
    if (!tw.services) {
        world.Refuse(__LINE__);
        return;
    }
    DrawTown(true, 1, false);
    // createBuilding's result (town::createBuilding GOG 0x5be930, its mask steps in order): a horde building becomes
    // the upgraded horde with the upgraded dwelling there, an upgraded dwelling turns its horde into the upgraded one.
    // The last horde slot's "next" is the word after g_hordeBuildings (GOG 0x642e30: a code address): the original
    // indexes g_bitNumber with it and faults.
    const game::TownConstants& tc = *world.townConstants;
    int newBuilding = buildingId;
    {
        if (int8_t(t.type) < 0 || t.type >= game::kTownTypeCount) {
            world.Refuse(__LINE__);
            return;
        }
        uint64_t mask = (t.built | BuildingBit(buildingId)) & ~tc.included[t.type * game::kBuildingCount + buildingId];
        for (int slot = 0; slot < 4; ++slot) {
            int bonus, dwelling;
            HordeEntry(tc, t.type, slot, bonus, dwelling);
            if (dwelling < 0 || kDwellingUpg0 + dwelling >= 64) {  // past g_bitNumber
                world.Refuse(__LINE__);
                return;
            }
            const int next = slot < 3 ? tc.hordeBuildings[slot + 1] : -1;
            if (buildingId == tc.hordeBuildings[slot]) {
                mask &= ~BuildingBit(kDwelling0 + dwelling);
                if (dwelling < 7 && (mask & BuildingBit(kDwellingUpg0 + dwelling))) {
                    if (next == -1) {
                        world.Crash(__LINE__);
                        return;
                    }
                    mask &= ~(BuildingBit(buildingId) | BuildingBit(kDwellingUpg0 + dwelling));
                    newBuilding = next;
                    mask |= BuildingBit(next);
                }
            }
            if ((mask & BuildingBit(tc.hordeBuildings[slot])) && buildingId == kDwellingUpg0 + dwelling) {
                if (next == -1) {
                    world.Crash(__LINE__);
                    return;
                }
                mask &= ~(BuildingBit(buildingId) | BuildingBit(tc.hordeBuildings[slot]));
                newBuilding = next;
                mask |= BuildingBit(next);
            }
        }
    }
    if (adv::BuildBuilding(*world.game, world.townToView, buildingId, true, true, *tw.services->buy) != 0) {
        world.Refuse(__LINE__);
        return;
    }
    for (int j = 0; j < townObjectCount; ++j) {
        TownObject& o = *townObjects[size_t(j)];
        o.visible = Built(t, o.objId);
        if (o.visible)
            o.border->status |= kStActive;
        else
            o.border->status &= ~kStActive;
    }
    int builtIndex = -1;
    for (int k = 0; k < townObjectCount; ++k)
        if (townObjects[size_t(k)]->objId == newBuilding) builtIndex = k;
    if (builtIndex == -1) {
        world.Refuse(__LINE__);  // m_townObjects[-1]
        return;
    }
    int32_t sample = -1;  // SAMPLE2 sample (loadPlaySample's)
    WindowManager& wm = *world.ui->wm;
    TownObject& built = *townObjects[size_t(builtIndex)];
    if ((t.type == kRampart || t.type == kNecropolis) && buildingId > kVillageHall && buildingId <= kCapitol) {
        int extraId = -1;
        switch (newBuilding) {
        case kTownHall: extraId = kExtra3; break;
        case kCityHall: extraId = kExtra4; break;
        case kCapitol: extraId = kExtra5; break;
        }
        int extraIndex = -1;
        for (int m = 0; m < townObjectCount; ++m)
            if (townObjects[size_t(m)]->objId == extraId) extraIndex = m;
        if (extraId == -1 || extraIndex == -1) {
            world.Refuse(__LINE__);
            return;
        }
        const TownObject& extra = *townObjects[size_t(extraIndex)];
        const int boxX = std::min(built.x, extra.x), boxY = std::min(built.y, extra.y);
        const int boxW = std::max(built.x + built.w, extra.x + extra.w) - boxX;
        const int boxH = std::max(built.y + built.h, extra.y + extra.h) - boxY;
        wm.SaveFizzleSourceX(boxX, boxY, boxW, boxH);
        DrawTown(false, 1, true);
        sample = world.host->LoadPlaySample("buildtwn.82M");  // loadPlaySample GOG 0x59a470
        wm.FizzleForwardX(boxX, boxY, boxW, boxH, -1);
        CycleOutline(builtIndex, boxX, boxY, boxW, boxH);
    } else {
        if (t.type == kDungeon && newBuilding == kMageGuild5 && Built(t, kExtra0)) townObjects[19]->currFrame += 10;
        wm.SaveFizzleSourceX(built.x, built.y, built.w, built.h);
        DrawTown(false, 1, true);
        sample = world.host->LoadPlaySample("buildtwn.82M");  // loadPlaySample GOG 0x59a470
        wm.FizzleForwardX(built.x, built.y, built.w, built.h, 0x42);
        CycleOutline(builtIndex, built.x, built.y, built.w, built.h);
    }
    // The sample plays through the fizzle and the outline's cycle; then the wait for its end and the poll.
    world.host->WaitEndSample(sample);  // waitEndSample GOG 0x59a4c0
    world.ui->host->PollSound();        // pollSound GOG 0x4ed490
    outlinedObjectId = -1;
    objToBuild = -1;
    wm.BroadcastMessage(kMsgWidget, kCmdClearStatus, TownScreenWindow::kExit, kStUpdate | kStDimmed);
    for (int q = 0; q < 7; ++q) state.currentDwelling[size_t(q)] = uint8_t(Active(t, kDwellingUpg0 + q) ? q + 7 : q);
    RedrawTownScreen();
}

void TownManager::DoHall() {
    RunHall(world, state);
    RedrawTownScreen();
    if (objToBuild != -1) BuildObj(objToBuild);
    townWindow->UpdateTownLocators();
    RedrawTownScreen();
}

void TownManager::HandleHallClick() {
    map::NewMapGame& g = *world.game;
    game::TownState& t = Town();
    const int heroId = t.visitingHero != -1 ? t.visitingHero : t.garrisonHero;
    game::HeroState* h = heroId >= 0 ? &g.heroes[size_t(heroId)] : nullptr;
    if (h && adv::HasArtifact(*h, 2) && !Built(t, kGrail) && world.LocalHuman(world.currentPlayer)) {
        if (game::IsLegalBuilding(t, kGrail)) {
            NormalDialogArgs a;
            a.text = world.General(598);
            a.type = 2;
            world.host->NormalDialog(a);
            if (world.ui->wm->dialogReturn == 0x7805) {
                if (!tw.services) {
                    world.Refuse(__LINE__);
                    return;
                }
                combat::RemoveArtifactById(*h, 2, *world.heroTables);
                BuildObj(kGrail);
                const std::optional<bool> won = town::GrailBuildingWin(*tw.services);
                if (!won) {
                    world.Refuse(__LINE__);
                    return;
                }
                if (*won) {
                    adv::OwnershipContext& own = *tw.services->buy->own;
                    ++own.checkEndGameCalls;
                    if (!own.checkEndGame || own.checkEndGame() != 0) world.Refuse(__LINE__);
                }
                return;
            }
        } else if (!g.flag90) {
            NormalDialogArgs a;
            a.text = world.General(674);
            world.host->NormalDialog(a);
            g.flag90 = 1;
        }
    }
    DoHall();
}

void TownManager::DoMageGuild() {
    map::NewMapGame& g = *world.game;
    game::TownState& t = Town();
    const int heroId = t.visitingHero != -1 ? t.visitingHero : t.garrisonHero;
    game::HeroState* h = heroId >= 0 ? &g.heroes[size_t(heroId)] : nullptr;
    if (h && !adv::HasArtifact(*h, 0) && world.LocalHuman(world.currentPlayer)) {
        map::PlayerState& p = g.players[size_t(world.currentPlayer)];
        NormalDialogArgs a;
        if (tw.services && tw.services->inCampaign && h->id == 45 && g.bigCampaignIndex == 14) {
            a.text = world.General(737);
            world.host->NormalDialog(a);
            return;
        }
        if (p.resources[6] < 500) {
            a.text = world.General(214);
            a.res1 = 8;
            world.host->NormalDialog(a);
            return;
        }
        a.text = world.General(215);
        a.type = 2;
        a.res1 = 8;
        world.host->NormalDialog(a);
        if (world.ui->wm->dialogReturn == 0x7806) return;
        if (!tw.artifacts || map::GiveArtifactToHero(*h, {0, -1}, true, true, *tw.artifacts) != 0) {
            world.Refuse(__LINE__);
            return;
        }
        p.resources[6] -= 500;
    }
    RunMageGuild(world);
}

void TownManager::DoCastle() {
    if (!tw.recruit) {
        world.Refuse(__LINE__);
        return;
    }
    RunCastle(world, state, *tw.recruit);
    world.castleOpen = 0;  // after doModal (0x5d3667; not in homm3-decomp's source)
}

void TownManager::DoRecruit(int dwelling) {
    if (!tw.recruit || RunTownRecruit(world, *tw.recruit, world.townToView, dwelling, 1) < 0) world.Refuse(__LINE__);
}

void TownManager::DoPortalOfSummoning() {
    game::TownState& t = Town();
    if (t.portalCreature == -1) {
        if (!tw.recruit || !tw.recruit->rng ||
            !adv::SetSummoningGenerator(t, world.game->map.map.objects.dwellings, *world.heroTables->creatures,
                                        *tw.recruit->rng)) {
            world.Refuse(__LINE__);
            return;
        }
    }
    if (t.portalCreature != -1) {
        bool none = false;
        std::optional<town::RecruitUnit> unit = town::PortalRecruit(*tw.recruit, world.townToView, none);
        if (!unit) {
            world.Refuse(__LINE__);
            return;
        }
        world.ui->timers[0] = world.ui->Time() + 100;  // the recruitUnit constructor's
        RunRecruit(world, *unit, *tw.recruit);
    } else {
        NormalDialogArgs a;
        a.text = TownCommand(world, 30);
        world.host->NormalDialog(a);
    }
}

void TownManager::DoSkeletonTransformer() {
    const game::TownState& t = Town();
    int hero = t.visitingHero >= 0 ? t.visitingHero : t.garrisonHero;  // town::getArmy: the garrison hero's army
    if (srcStrip && srcStrip == garrisonStrip.get()) hero = t.garrisonHero;
    world.host->SkeletonTransformer(hero, world.townToView);
    world.Unknown();
    ResetStrips();
    RedrawTownScreen();
}

void TownManager::DoUniversity() {
    const game::TownState& t = Town();
    int hero = t.visitingHero >= 0 ? t.visitingHero : t.garrisonHero >= 0 ? t.garrisonHero : -1;
    if (srcStrip && srcStrip == garrisonStrip.get() && t.garrisonHero >= 0) hero = t.garrisonHero;
    if (hero == -1) {
        BuildingPopup(kExtra0, false);
    } else {
        world.host->University(hero);
        world.Unknown();
    }
}

void TownManager::DoTownTavern() {
    int tavernHero = -1;
    if (!RunTavern(world, false, tavernHero)) return;
    if (!tw.services || !tw.services->hire ||
        adv::TownHire(*world.game, world.townToView, tavernHero, world.localPlayer, *tw.services->hire) != 0) {
        world.Refuse(__LINE__);
        return;
    }
    RedrawTownScreen();
    WindowManager& wm = *world.ui->wm;
    wm.SaveFizzleSourceX(0xf1, 0x1e3, 0x1ee, 0x40);
    game::TownState& t = Town();
    game::HeroState& visitor = world.game->heroes[size_t(t.visitingHero)];
    game::HeroState& hired = world.game->heroes[size_t(tavernHero)];
    heroStrip = std::make_unique<Strip>(*townWindow, 0xf1, 0x1e3, 1, 0xa2, visitor.picture, world.localPlayer, tavernHero,
                                        town::ArmyRef{hired.armyTypes, hired.armyCounts}, false, world);
    const int32_t sample = world.host->LoadPlaySample("buildtwn.82M");  // loadPlaySample GOG 0x59a470
    divideStatus = 0;
    townWindow->DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    garrisonStrip->DrawIcons(false, -1);
    heroStrip->DrawIcons(false, -1);
    wm.FizzleForwardX(0xf1, 0x1e3, 0x1ee, 0x40, -1);
    world.host->WaitEndSample(sample);  // waitEndSample GOG 0x59a4c0
    if (adv::ApplySpecialBuildingEffect(*world.game, t, visitor, *tw.services->buy) != 0) world.Refuse(__LINE__);
}

void TownManager::DoMarket(int which) {
    if (!tw.market || !tw.marketState) {
        world.Refuse(__LINE__);
        return;
    }
    town::Market& m = *tw.marketState;
    const game::TownState& t = Town();
    std::optional<bool> open;
    if (which == 0)
        open = town::OpenMarketplace(m, *tw.market, t);
    else if (which == 1)
        open = town::OpenArtifactMerchants(m, *tw.market, t);
    else
        open = town::OpenFreelancersGuild(m, *tw.market, t);
    if (!open) {
        world.Refuse(__LINE__);
        return;
    }
    if (*open) {
        RunMarket(world, m, *tw.market);
    } else {
        // doArtifactMerchants GOG 0x5e9d20 / doFreelancersGuild(town) GOG 0x5e9ea0 without a visiting hero:
        // sprintf(g_text, genrltxt[274], g_specialBuildingNames[type][0 / 4]) (the building 17 / 21's name).
        NormalDialogArgs a;
        a.text = Vfmt(world.General(274), BuildingName(world.db->texts, t.type, which == 1 ? kSpecial : kExtra0));
        world.G(a.text);
        world.host->NormalDialog(a);
    }
}

void TownManager::DoDock() {
    map::NewMapGame& g = *world.game;
    game::TownState& t = Town();
    WindowManager& wm = *world.ui->wm;
    wm.BroadcastMessage(kMsgWidget, kCmdSetStatus, TownScreenWindow::kExit, kStUpdate | kStDimmed);
    if (town::BoatsBuilt(g) < 0x40) {
        RunShipyard(world, t.type);
        resourceDisplay->Update(true, true);
        if (wm.dialogReturn == ShipWindow::kBuy) {
            if (!tw.services) {
                world.Refuse(__LINE__);
                return;
            }
            int32_t id = -1;
            if (adv::CreateBoat(g, t.boatX, t.boatY, t.z, world.localPlayer, false, 1, *tw.services->buy->own, id) != 0) {
                world.Refuse(__LINE__);
                return;
            }
            if (id != -1) {
                BuildObj(kDockWithBoat);
                map::PlayerState& p = g.players[size_t(world.localPlayer)];
                p.resources[6] -= 1000;
                p.resources[0] -= 10;
                resourceDisplay->Update(true, true);
            }
        }
    } else {
        NormalDialogArgs a;
        a.text = world.General(kTextBoatBlocked);
        a.x = 208;
        a.y = 40;
        world.host->NormalDialog(a);
    }
    wm.BroadcastMessage(kMsgWidget, kCmdClearStatus, TownScreenWindow::kExit, kStUpdate | kStDimmed);
}

int TownManager::Main(Message& msg) {
    Ui& ui = *world.ui;
    map::NewMapGame& g = *world.game;
    bool exit = false;
    if (badTownType) {  // ChangeTown to a town the original faults on (UI round 21): the dialog ends
        msg.id = kMsgExecutiveId;
        msg.codeX = 1;
        return kForward;
    }
    if (world.host->TurnExpired()) {
        ui.wm->dialogReturn = TownScreenWindow::kExit;
        msg.id = kMsgExecutiveId;
        msg.codeX = 1;
        msg.codeY = 10;
        return kForward;
    }
    const bool rclick = (msg.qualifier & kModRight) != 0;
    int build = tw.pendingBuild;
    if (build != -1) {
        tw.pendingBuild = -1;
        const game::TownState& t = Town();
        // `mask & (1 << build)`: an int shift (by build mod 32), sign-extended to the 64-bit mask.
        const auto eligible = [&](int b) {
            const int64_t bit = int64_t(int32_t(1u << (b & 31)));
            return (world.townConstants->allowed[t.type] & uint64_t(bit)) != 0 || b == 0x37;
        };
        if (build == 100) {
            for (build = 0; build < 44; ++build)
                if (eligible(build)) BuildObj(build);
        } else if (eligible(build)) {
            BuildObj(build);
        }
    }
    const long delta = ui.ElapsedSince(ui.timers[0]);
    if (delta >= 0) {
        ui.timers[0] += uint32_t(delta > 150 ? delta : 150);
        DrawTown(true, 1, false);
    }
    game::TownState& t = Town();
    TownScreenWindow& win = *townWindow;
    if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            const int code = Hover(msg);
            outlinedObjectId = -1;  // every click drops the outline (0x5d34b0; homm3-decomp's source lacks it)
            switch (code) {
            case 30: case 31: case 32: case 33: case 34: case 35: case 36:
            case 37: case 38: case 39: case 40: case 41: case 42: case 43:
                if (rclick) {
                    world.host->QuickViewRecruit(game::kTownCreatures[t.type][code - kDwelling0], t.recruits[code - kDwelling0]);
                } else {
                    DoRecruit(code - kDwelling0);
                    RedrawTownScreen();
                }
                break;
            case kHorde:
            case kHordeUpg:
            case kHorde2:
            case kHorde2Upg: {
                const int dwelling = code < kHorde2 ? kHordeDwelling[t.type][code - kHorde] : kHorde2Dwelling[t.type][code - kHorde2];
                if (rclick) {
                    world.host->QuickViewRecruit(game::kTownCreatures[t.type][dwelling], t.recruits[dwelling]);
                } else {
                    DoRecruit(dwelling);
                    RedrawTownScreen();
                }
                break;
            }
            case kVillageHall:
            case kTownHall:
            case kCityHall:
            case kCapitol:
                if (rclick)
                    BuildingPopup(code, true);
                else
                    HandleHallClick();
                break;
            case 0: case 1: case 2: case 3: case 4:
                if (rclick) {
                    BuildingPopup(code, true);
                } else {
                    DoMageGuild();
                    if (tw.services) {
                        map::TownWorld townWorld = adv::PlayTownWorld(g, *tw.services->buy->own);
                        townWorld.spells = world.heroTables->spells;
                        map::HeroPlacement hp;
                        hp.towns = &townWorld;
                        hp.heroes = &g.heroes;
                        hp.rus = tw.services->buy->own->rus;
                        if (map::GiveTownSpells(t, -1, hp) != 0) world.Refuse(__LINE__);
                    } else {
                        world.Refuse(__LINE__);
                    }
                    RedrawTownScreen();
                }
                break;
            case kFort:
            case kCitadel:
            case kCastle:
                if (rclick) {
                    BuildingPopup(code, true);
                } else {
                    DoCastle();
                    RedrawTownScreen();
                }
                break;
            case kTavern:
                if (rclick) {
                    BuildingPopup(code, true);
                } else {
                    DoTownTavern();
                    RedrawTownScreen();
                }
                break;
            case kDock:
                if (rclick)
                    BuildingPopup(code, true);
                else
                    DoDock();
                break;
            case kDockWithBoat: break;
            case kMarketplace:
                if (rclick) {
                    BuildingPopup(code, true);
                } else if (world.LocalHuman(world.currentPlayer) && t.owner == world.localPlayer) {
                    DoMarket(0);
                    resourceDisplay->Update(true, true);
                    ResetStrips();
                }
                break;
            case kSilo:
                if (rclick) {
                    BuildingPopup(code, true);
                } else {
                    NormalDialogArgs a;
                    a.text = BuildingInfo(world, t, kSilo, true, true);
                    if (a.text.find('%') != std::string::npos) world.Refuse(__LINE__);  // sprintf(text, info)
                    a.res1 = t.type + 0x16;
                    a.extra1 = kSilo;
                    world.host->NormalDialog(a);
                }
                break;
            case kBlacksmith:
                if (rclick) {
                    BuildingPopup(code, true);
                } else {
                    RunBlacksmith(world, t.visitingHero, t.type, tw.artifacts);
                    resourceDisplay->Update(true, true);
                }
                break;
            case kExtra0:
                if (rclick) {
                    BuildingPopup(code, true);
                } else if (t.type == kStronghold) {
                    DoMarket(2);
                    resourceDisplay->Update(true, true);
                    ResetStrips();
                } else if (t.type == kConflux) {
                    DoUniversity();
                    resourceDisplay->Update(true, true);
                } else {
                    BuildingPopup(code, false);
                }
                break;
            case kExtra1:
                if (rclick) {
                    BuildingPopup(code, true);
                    break;
                }
                switch (t.type) {
                case kCastleTown:
                    DoTownTavern();
                    RedrawTownScreen();
                    break;
                case kInferno:
                    if (t.visitingHero == -1) {
                        NormalDialogArgs a;
                        a.text = world.General(kTextTownGateVisitor);
                        world.host->NormalDialog(a);
                    } else {
                        // townManager::doTownGate 0x5d8480 (the host's): moved to another town, the screen
                        // changes to it (m_townToView, changeTown(1)).
                        const int to = world.host->TownGate(world.townToView);
                        world.Unknown();
                        if (to >= 0 && to != world.townToView && size_t(to) < world.game->towns.size()) {
                            world.townToView = to;
                            ChangeTown(true);
                        } else {
                            RedrawTownScreen();  // cancelled (m_dialogReturn == -1)
                        }
                    }
                    break;
                case kStronghold:
                    RunBlacksmith(world, t.visitingHero, 0, tw.artifacts);
                    resourceDisplay->Update(true, true);
                    break;
                case kNecropolis: DoSkeletonTransformer(); break;
                case kDungeon:
                    DoPortalOfSummoning();
                    RedrawTownScreen();
                    break;
                default: BuildingPopup(code, false); break;
                }
                break;
            case kExtra2:
                if (t.type == kTower || t.type == kInferno || t.type == kDungeon || t.type == kStronghold)
                    BuildingPopup(code, rclick);
                break;
            case kSpecial:
                if (rclick) {
                    BuildingPopup(code, true);
                } else if (t.type == kTower || t.type == kDungeon || t.type == kConflux) {
                    DoMarket(1);
                    resourceDisplay->Update(true, true);
                    ResetStrips();
                } else {
                    BuildingPopup(code, false);
                }
                break;
            case kGrail: BuildingPopup(code, rclick); break;
            case TownScreenWindow::kTown0:
            case TownScreenWindow::kTown0 + 1:
            case TownScreenWindow::kTown0 + 2: {
                const int index = win.topTown + msg.codeY - TownScreenWindow::kTown0;
                if (rclick) {
                    const std::optional<int> id = TownSlot(world, world.currentPlayer, index);
                    if (!id) {
                        world.Refuse(__LINE__);
                        break;
                    }
                    world.host->QuickTown(*id);
                    world.Unknown();
                } else if (win.currentTownIndex != index) {
                    const std::optional<int> id = TownSlot(world, world.localPlayer, index);
                    if (!id) {
                        world.Refuse(__LINE__);
                        break;
                    }
                    win.currentTownIndex = index;
                    world.townToView = *id;
                    ChangeTown(true);
                }
                break;
            }
            case 164: case 165: case 166: case 167: case 168: case 169: case 170:
                if (rclick) win.BonusRightClick(code - TownScreenWindow::kBonus0);
                break;
            case TownScreenWindow::kUpArrow:
            case TownScreenWindow::kDownArrow: {
                NormalDialogArgs a;
                a.text = HelpText(world.db->texts, kHelpAdventureWindow, code - 0x89, true);
                a.type = rclick ? 4 : 1;
                world.host->NormalDialog(a);
                break;
            }
            case 0x3e9: case 0x3ea: case 0x3eb: case 0x3ec: case 0x3ed: case 0x3ee: case 0x3ef: case 0x3f0:
            case 0x3f1: case 0x3f2: case 0x3f3: case 0x3f4: case 0x3f5: case 0x3f6: case 0x3f7: {
                NormalDialogArgs a;
                a.text = HelpText(world.db->texts, kHelpAdventureWindow,
                                  kResourceHelp[code >= 0x3f1 ? code - 0x3f1 : code - 0x3e9], true);
                a.type = rclick ? 4 : 1;
                world.host->NormalDialog(a);
                break;
            }
            case TownScreenWindow::kHallIcon:
                if (rclick) {
                    const int b = Built(t, kVillageHall) ? kVillageHall : Built(t, kTownHall) ? kTownHall
                                : Built(t, kCityHall) ? kCityHall : kCapitol;
                    BuildingPopup(b, true);
                }
                break;
            case TownScreenWindow::kCastleIcon:
                if (rclick) {
                    if (Built(t, kFort))
                        BuildingPopup(kFort, true);
                    else if (Built(t, kCitadel))
                        BuildingPopup(kCitadel, true);
                    else if (Built(t, kCastle))
                        BuildingPopup(kCastle, true);
                }
                break;
            case 172: case 173: case 174: case 175: case 176: case 177: case 178:
                if (rclick) win.BonusRightClick(code - TownScreenWindow::kBonusText0);
                break;
            case 115: case 116: case 117: case 118: case 119: case 120: case 121:
            case TownScreenWindow::kGarrisonPortraitSelector:
            case TownScreenWindow::kPortrait:
            case TownScreenWindow::kVisitingPortraitSelector:
            case 140: case 141: case 142: case 143: case 144: case 145: case 146:
                if (!rclick) {
                    DoCommand(command);
                    SetCommandAndText(msg);
                    break;
                }
                if (msg.codeY == TownScreenWindow::kVisitingPortraitSelector && t.visitingHero != -1) {
                    world.host->QuickHero(t.visitingHero);
                    world.Unknown();
                } else if (msg.codeY == TownScreenWindow::kGarrisonPortraitSelector && t.garrisonHero != -1) {
                    world.host->QuickHero(t.garrisonHero);
                    world.Unknown();
                } else {
                    bool found = false;
                    if (msg.codeY >= 115 && msg.codeY <= 121) {
                        currStrip = garrisonStrip.get();
                        currIndex = msg.codeY - 115;
                        found = true;
                    }
                    if (msg.codeY >= 140 && msg.codeY <= 146) {
                        currStrip = heroStrip.get();
                        currIndex = msg.codeY - 140;
                    } else if (!found) {
                        break;
                    }
                    if (currStrip->group && currStrip->group->types[currIndex] != -1) {
                        world.host->ViewArmyOf(*currStrip->group, currIndex, currStrip->hero, world.townToView, 0x77,
                                               0x14, false, true);
                        world.Unknown();
                    }
                }
                break;
            }
        } else if (msg.codeX == kEvDeselect) {
            switch (msg.codeY) {
            case TownScreenWindow::kDownArrow:
                win.DoTownKnob(false);
                RedrawTownScreen();
                break;
            case TownScreenWindow::kUpArrow:
                win.DoTownKnob(true);
                RedrawTownScreen();
                break;
            case TownScreenWindow::kDivide: {
                divideStatus = 1;
                if (!srcStrip || !srcStrip->group) {  // the original's NULL read (see RedrawTownScreen)
                    world.Crash(__LINE__);
                    break;
                }
                const int id = srcStrip->group->types[srcIndex];
                garrisonStrip->Draw(id);
                heroStrip->Draw(id);
                break;
            }
            case TownScreenWindow::kExit:
                if (!rclick) exit = true;
                break;
            }
        } else if (msg.codeX == kEvEndDialog) {
            exit = true;
        }
    } else if (msg.id == kMsgMouseMove) {
        ui.wm->ConvertToHover(msg);
        const int hover = Hover(msg);
        if (hover != state.lastHover || msg.qualifier != state.lastQualifier) {
            state.lastHover = hover;
            state.lastQualifier = msg.qualifier;
            SetCommandAndText(msg);
        }
    } else if (msg.id == kMsgKeyUp) {
        const map::PlayerState& local = g.players[size_t(world.localPlayer)];
        switch (msg.codeX) {
        case 0x39:
            if (t.visitingHero != -1 && t.garrisonHero != -1) DoCommand(9);
            break;
        case kKeyKp2:
            if (win.currentTownIndex < local.townCount - 1) {
                const std::optional<int> id = TownSlot(world, world.localPlayer, win.currentTownIndex + 1);
                if (!id) {
                    world.Refuse(__LINE__);
                    break;
                }
                win.DoTownKnob(false);
                ++win.currentTownIndex;
                world.townToView = *id;
                ChangeTown(true);
            }
            break;
        case kKeyKp8:
            if (win.currentTownIndex > 0) {
                const std::optional<int> id = TownSlot(world, world.localPlayer, win.currentTownIndex - 1);
                if (!id) {
                    world.Refuse(__LINE__);
                    break;
                }
                win.DoTownKnob(true);
                --win.currentTownIndex;
                world.townToView = *id;
                ChangeTown(true);
            }
            break;
        }
    }
    if (exit) {
        msg.id = kMsgExecutiveId;
        msg.codeX = 1;
        return kForward;
    }
    return kConsume;
}

}  // namespace h3::ui::screens
