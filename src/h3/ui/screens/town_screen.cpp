#include "h3/ui/screens/town_screen.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <optional>
#include <utility>
#include "h3/ui/normal_dialog.h"
#include "h3/map/player_record.h"
#include "h3/adv/ai_value.h"
#include "h3/adv/economy.h"
#include "h3/adv/garrison.h"
#include "h3/adv/new_week.h"
#include "h3/adv/ownership.h"
#include "h3/adv/town_buy.h"
#include "h3/combat/battle_end.h"
#include "h3/content/text.h"
#include "h3/game/player_did.h"
#include "h3/game/town_data.h"
#include "h3/map/newmap_heroes.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"
#include "h3/town/strips.h"
#include "h3/town/town_rules.h"
#include "h3/town/upgrade.h"
#include "h3/ui/screens/blacksmith.h"
#include "h3/ui/screens/castle_window.h"
#include "h3/ui/screens/hd_backpack.h"
#include "h3/ui/screens/hd_buy_all_window.h"
#include "h3/ui/screens/hero_meeting.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/mage_guild.h"
#include "h3/ui/screens/market_window.h"
#include "h3/ui/screens/recruit_window.h"
#include "h3/ui/screens/tavern.h"
#include "h3/ui/screens/thieves_guild.h"
#include "h3/ui/sprite.h"

namespace h3::ui::screens {

namespace {

#include "h3/ui/screens/town_screen_data.inc"

using namespace town_screen_ids;  // the building ids, town types and the other content ids (town_screen.h)
// genrltxt.txt lines (homm3-decomp's GENERAL_TEXT_* where it names them).
constexpr int kTextHeroLimit = 19, kTextHeroNeedsArmy = 20;
constexpr int kTextTownScreen = 51, kTextBoatBlocked = 52;
constexpr int kTextTownGateVisitor = 127;
constexpr int kTextSpellbookCannotAfford = 214, kTextSpellbookPrompt = 215;
constexpr int kTextDailyIncome = 256;
constexpr int kTextVisitingHeroOnly = 274;  // "%s" with the artifact merchants' / freelancers' name
constexpr int kTextGarrisonNoRoom = 276;
constexpr int kTextGrowthPerWeek = 589, kTextWeeklyGrowth = 590, kTextBasicGrowth = 591, kTextExternalDwellings = 592;
constexpr int kTextGrailPrompt = 598, kTextGrailNoFaith = 674;
constexpr int kTextMysticPondEmpty = 678, kTextMysticPondReward = 679;
constexpr int kTextYogRejectsMagic = 737;
constexpr int kHelpAdventureWindow = 4;
constexpr int kResourceHelp[8] = {19, 20, 21, 22, 23, 24, 18, 25};  // g_resourceHelpIndices 0x642e70
constexpr int kStatusLimit = 0x50;  // m_statusText
// The widget ids of the strips' cells, the growth bonuses and the resource display (case labels).
constexpr int kGarSlot0 = TownScreenWindow::kGarrisonSelector0, kHeroSlot0 = TownScreenWindow::kHeroSelector0;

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
// (map::PlayerTownAt). nullopt: refused - an unknown slot (the shipyards' vector) or no record, and a town id -1 (a
// hacked list: getTown(-1) is NULL, which TQuickTownWindow 0x53022e / setupTown fault on) or past m_towns (heap;
// BT-Q8-4). Every caller shows or opens the town.
std::optional<int> TownSlot(const ScreenWorld& w, int player, int index) {
    const std::optional<int8_t> id = map::PlayerTownAt(w.game->playerTowns[size_t(player)].towns, player, index);
    if (id && *id == -1) w.Crash(__LINE__);  // getTown(-1): the NULL the original dereferences
    if (!id || *id < 0 || size_t(*id) >= w.game->towns.size()) return std::nullopt;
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

// townObject::townObject GOG 0x5c2ea0 (townType, objPos, basename): the building's sprite at its position, a border
// for a clickable one.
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
    if (world.ui->hd) {  // HD's call at 0x5aa0b6 (0x010140e0): the whole town and what lies right of and below it
        const int right = world.ui->wm->CanvasX() + 800, bottom = world.ui->wm->CanvasY() + 600;  // (a width and a height)
        world.ui->wm->UpdateScreen(0, 0, right, bottom);
        return;
    }
    world.ui->wm->UpdateScreen(x, y, 494, 64);
}

// strip::drawIcons GOG 0x5a9db0 (drawNumber inlined: the count text and its status).
void Strip::DrawIcons(bool update, int divideCreature) {
    DrawOwner(iconFrame);
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        if (!group) {
            DrawMonster(i, 0);
            continue;
        }
        const int type = group->types[i];
        if (type != -1 && group->counts[i] > 0) {
            DrawMonster(i, type + kCreatureIconFrame0);
            world.G(std::to_string(group->counts[i]));
            Message m;
            m.id = kMsgWidget;
            m.codeX = kCmdSetText;
            m.codeY = pos == 0 ? i + TownScreenWindow::kGarrisonCount0 : i + TownScreenWindow::kHeroCount0;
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
            Send(*win, kCmdClearStatus, TownScreenWindow::kCrest, kStDrawn);
            Send(*win, kCmdClearStatus, TownScreenWindow::kGarrisonPortrait, kStDrawn);
        } else if (icons == 0xa1) {
            Send(*win, kCmdSetIconFrame, TownScreenWindow::kCrest, frame);
            Send(*win, kCmdSetStatus, TownScreenWindow::kCrest, kStDrawn);
            Send(*win, kCmdClearStatus, TownScreenWindow::kGarrisonPortrait, kStDrawn);
        } else {
            Send(*win, kCmdSetImage, TownScreenWindow::kGarrisonPortrait, 0, portrait(frame));
            Send(*win, kCmdSetStatus, TownScreenWindow::kGarrisonPortrait, kStDrawn);
            Send(*win, kCmdClearStatus, TownScreenWindow::kCrest, kStDrawn);
        }
        Send(*win, kCmdClearStatus, TownScreenWindow::kGarrisonPortraitSelector, kStDrawn);
        return;
    }
    if (iconFrame == -1) {
        Send(*win, kCmdClearStatus, TownScreenWindow::kPortrait, kStDrawn);
    } else {
        Send(*win, kCmdSetImage, TownScreenWindow::kPortrait, 0, portrait(frame));
        Send(*win, kCmdSetStatus, TownScreenWindow::kPortrait, kStDrawn);
    }
    Send(*win, kCmdClearStatus, TownScreenWindow::kVisitingPortraitSelector, kStDrawn);
}

// strip::drawMonster GOG 0x5aa230.
void Strip::DrawMonster(int i, int frame) {
    const int icon = pos == 0 ? i + TownScreenWindow::kGarrisonCreature0 : i + TownScreenWindow::kHeroCreature0;
    if (frame == 0) {
        Send(*win, kCmdClearStatus, icon, kStDrawn);
        Send(*win, kCmdClearStatus, pos == 0 ? i + TownScreenWindow::kGarrisonCount0 : i + TownScreenWindow::kHeroCount0, kStDrawn);
    } else {
        Send(*win, kCmdSetIconFrame, icon, frame);
        Send(*win, kCmdSetStatus, icon, kStDrawn);
    }
    Send(*win, kCmdClearStatus, pos == 0 ? i + TownScreenWindow::kGarrisonSelector0 : i + TownScreenWindow::kHeroSelector0, kStDrawn);
}

// strip::drawSelector (inlined into drawIcons in GOG).
void Strip::DrawSelector(int i) {
    int id;
    if (pos == 0)
        id = i == 0 ? TownScreenWindow::kGarrisonPortraitSelector : i + (TownScreenWindow::kGarrisonSelector0 - 1);
    else
        id = i == 0 ? TownScreenWindow::kVisitingPortraitSelector : i + (TownScreenWindow::kHeroSelector0 - 1);
    Send(*win, kCmdSetStatus, id, kStDrawn);
}

// ---- TTownScreenWindow ----

// TTownScreenWindow::TTownScreenWindow GOG 0x5c34d0
TownScreenWindow::TownScreenWindow(ScreenWorld& w, int currentTown)
    : Window(*w.ui, 0, 0, 800, 600, 1), world(w), currentTownIndex(currentTown) {
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (players[w.localPlayer], host-supplied).
    // Inlined here: playerData::findTown GOG 0x4baa10 (TownManager::Open's FindTown gives currentTown).
    const map::PlayerState& local = w.game->players[size_t(w.localPlayer)];
    topTown = currentTown - 1;
    if (topTown > local.townCount - 3) topTown = local.townCount - 3;
    if (topTown < 0) topTown = 0;
    zBuffer.assign(size_t(height) * size_t(width), 0);
    Ui& u = ui;
    // HD_SOD 0x0101fd90 on a larger screen: its own panel picture and status line, the map dimmed behind the town.
    hdLook = kHdTown;
    if (u.hd) type &= ~uint32_t(kWinFixedLayer);  // (the window's type written there: 0x15c, 0x124 at 800x600)
    mouseOutside = true;  // HD_SOD 0x01020240: beside the town the mouse is outside it
    const bool hd = u.HdScreens();
    if (u.hd) {  // at every size: the creature panel's cells, then the castle's icon
        constexpr int kCellW = 0x30, kCellH = 0x22, kColumns[] = {0xe, 0x45, 0x7c, 0xb3}, kRows[] = {0x1ca, 0x1fa};
        constexpr int kCastleIconX = 0x7a, kCastleIconY = 0x19d, kCastleIconSize = 0x26;
        for (int y0 : kRows)
            for (int x0 : kColumns) hdPanel.Add(x0, y0, kCellW, kCellH);
        hdPanel.Add(kCastleIconX, kCastleIconY, kCastleIconSize, kCastleIconSize);
    }
    auto icon = [&](int x0, int y0, int w0, int h0, int id0, const char* def, int frame) {
        return Own(std::make_unique<IconWidget>(u, x0, y0, w0, h0, id0, def, frame, 0, false, 0, IconWidget::kPlain));
    };
    Own(std::make_unique<Border>(u, 0, 0, 800, 375, kPanorama, 1));
    Own(std::make_unique<BitmapBorder>(u, 0, 374, 800, 226, kBottom, u.HdPicture("townscrn.pcx", "hd_towns.pcx"), kPictureBorder));
    icon(241, 387, 58, 64, kCrest, "crest58.def", 0);
    Own(std::make_unique<BitmapBorder>(u, 241, 387, 58, 64, kGarrisonPortrait, nullptr, kPictureBorder));
    icon(241, 387, 58, 64, kGarrisonPortraitSelector, "twcrport.def", 1);
    Own(std::make_unique<BitmapBorder>(u, 241, 483, 58, 64, kPortrait, nullptr, kPictureBorder));
    icon(241, 483, 58, 64, kVisitingPortraitSelector, "twcrport.def", 1);
    icon(744, 430, 48, 32, kTown0, "ITPA.def", 0);
    icon(744, 462, 48, 32, kTown0 + 1, "ITPA.def", 0);
    icon(744, 494, 48, 32, kTown0 + 2, "ITPA.def", 0);
    icon(744, 494, 48, 32, kSelector, "ITPA.def", 1);
    icon(15, 387, 58, 64, kTownPortrait, "itpt.def", 0);
    icon(80, 413, 38, 38, kHallIcon, "itmtl.def", 0);
    icon(122, 413, 38, 38, kCastleIcon, "itmcl.def", 0);
    Own(std::make_unique<TextWidget>(u, 163, 434, 64, 18, nullptr, "smalfont.fnt", 1, kIncome, 5, 0, kTextKind));
    // HD_SOD 0x0100c680 (block B5): the panel's texts in tiny.fnt, two pixels lower.
    const bool available = mod::Current().hd.extTownMgr && mod::Current().hd.showAvailable;
    for (int i = 0; i < 8; ++i) {
        growthBonusIcon[size_t(i)] = Own(std::make_unique<IconWidget>(u, kGrowthIconPos[i][0], kGrowthIconPos[i][1], 32, 32,
                                                                      kBonus0 + i, "cprsmall.def", 0, 0, false, 0,
                                                                      IconWidget::kPlain));
        growthBonusText[size_t(i)] = Own(std::make_unique<TextWidget>(u, kGrowthIconPos[i][0], kGrowthIconPos[i][1] + 32 + (available ? 2 : 0),
                                                                      32, 20, "", available ? "tiny.fnt" : "smalfont.fnt",
                                                                      4, kBonusText0 + i,
                                                                      1, 0, kTextKind));
    }
    for (int row = 0; row < 2; ++row) {
        const int y0 = row == 0 ? 387 : 483, id0 = row == 0 ? kGarrisonCreature0 : kHeroCreature0;
        for (int k = 0; k < game::kArmySlotCount; ++k) icon(305 + 62 * k, y0, 58, 64, id0 + k, "twcrport.def", 0);
        for (int k = 0; k < game::kArmySlotCount; ++k)
            Own(std::make_unique<TextWidget>(u, 305 + 62 * k, y0 + 49, 58, 20, "0", "Verd10B.fnt", 4, id0 + 7 + k, 2, 0, kTextKind));
        for (int k = 0; k < game::kArmySlotCount; ++k) icon(305 + 62 * k, y0, 58, 64, id0 + 14 + k, "twcrport.def", 1);
    }
    Own(std::make_unique<Button>(u, 744, 414, 48, 16, kUpArrow, "iam014.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 744, 526, 48, 16, kDownArrow, "iam015.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 744, 382, 48, 30, kDivide, "tsbtns.def", 0, 1, false, 32, kButtonStyle));
    Button* exit = Own(std::make_unique<Button>(u, 744, 544, 48, 30, kExit, "tsbtns.def", 4, 5, true, 28, kButtonStyle));
    exit->SetHotkey(1);
    if (hd)
        Own(std::make_unique<BitmapBackedTextWidget>(u, HdStatusLine::kX, HdStatusLine::kY, HdStatusLine::kTownW, HdStatusLine::kH, nullptr, "smalfont.fnt",
                                                     u.HdPicture("TStatBar.pcx", "hd_tstat.pcx"), 1, kStatusText, 1, 0));
    else
        Own(std::make_unique<BitmapBackedTextWidget>(u, 7, 555, 734, 19, nullptr, "smalfont.fnt", "TStatBar.pcx", 1,
                                                     kStatusText, 1, 0));
    Own(std::make_unique<TextWidget>(u, 85, 387, 147, 20, nullptr, "medfont.fnt", 1, kTownName, 0, 0, kTextKind));
    for (Widget* wd : widgets) AddWidget(wd, -1);
    if (mod::Current().hd.extTownMgr) HdMakeChat();
}

void TownScreenWindow::MakeExchangeButton() {
    exchangeButton = Own(std::make_unique<ExchangeButton>(ui));
    AddWidget(exchangeButton, -1);
}

void TownScreenWindow::HdMakeChat() {
    // (HD also writes 0 to the adventure manager's status, which is "suspended" here; every reader asks for 1.)
    constexpr int kX = 0x28, kY = 0x16, kWidth = 0x2d0, kHeight = 0x140, kChatColour = 0xd;
    constexpr int kMaxText = 0x7f, kFieldColour = 4, kFieldMargin = 8;
    hdChatText = Own(std::make_unique<TextWidget>(ui, kX, kY, kWidth, kHeight, "", "medfont.fnt", kChatColour, kHdChatText, 8, 0, kTextKind));
    AddWidget(hdChatText, -1);
    const auto* line = static_cast<const BitmapBackedTextWidget*>(GetWidget(kStatusText));
    hdChatEdit = Own(std::make_unique<GameChatEdit>(world, line->x, line->y, line->width - kFieldMargin, line->height, kMaxText, "",
                                                    "smalfont.fnt", kFieldColour, 0, line->image ? line->image->Name() : nullptr, 0,
                                                    kHdChatEdit, 0x100, 0, 7, 5));
    AddWidget(hdChatEdit, -1);
}

void TownScreenWindow::HdDrawChat() {
    if (!hdChatText || !world.chat || !world.chatHost) return;
    constexpr int kLines = 15;
    world.chat->UpdateWidget(hdChatText, true, kLines, *world.chatHost);
    hdChatText->Draw();
}

void TownScreenWindow::UpdateTownLocator(int i) {
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (players[world.localPlayer])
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
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (players[world.localPlayer] for the down arrow)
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
    a.type = kMbPopup;
    a.x = w->x + w->width;
    a.y = w->y;
    a.res1 = kResMonster;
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
    gw.game = model::GameOf(*world.game);
    gw.body = &world.game->map.map.body;
    bonusCreatures.fill(-1);
    int count = 0;
    std::string helpText, rightText;
    const auto castleBonus = [&](int creature) { return adv::CastleGrowthBonus(t, creature, gw).value_or(0); };
    for (int i = 0; i < game::kDwellingLevelCount; ++i) {
        if (!Active(t, kDwelling0 + i)) continue;
        int slot = i;
        if (Active(t, kDwellingUpg0 + i)) slot = i + kDwellingUpgradeStep;
        const int creature = game::kTownCreatures[t.type][slot];
        const int growth = CreatureOf(world, creature).grow;
        const std::optional<int16_t> rate = adv::GrowthRate(t, slot, gw);
        if (!rate) {
            world.Refuse(__LINE__);
            return;
        }
        int offsetToMon = *rate - growth;
        const char* name = ArmyName(world, creature, 1);
        // Inlined here: formatString GOG 0x50c600 (Vfmt's vsnprintf of the growth texts)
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
                    case 1: artifact = kLegsOfLegion; break;
                    case 2: artifact = kLoinsOfLegion; break;
                    case 3: artifact = kTorsoOfLegion; break;
                    case 4: artifact = kArmsOfLegion; break;
                    case 5: artifact = kHeadOfLegion; break;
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
        icon->SetIconFrame(creature + kCreatureIconFrame0);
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
            icon->SetIconFrame(t.portalCreature + kCreatureIconFrame0);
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
            buffer = cell(special, type * kSpecialTextRows + kSpecialTextSiloRow);
        else
            buffer = cell(neutral, building);
    } else if (building < kDwelling0) {
        buffer = cell(special, type * kSpecialTextRows + building - kSpecial);
        if (type == kRampart && extended && (building == kExtra0 || building == kSpecial)) {
            if (building == kExtra0) buffer += "\n\n" + cell(special, kRampart * kSpecialTextRows + 0);
            buffer += "\n\n";
            if (t.mysticPondCount == 0)
                buffer += world.General(kTextMysticPondEmpty);
            // Inlined here: formatString GOG 0x50c600 (Vfmt's vsnprintf of the pond's reward)
            else
                buffer += Vfmt(world.General(kTextMysticPondReward), int(t.mysticPondCount),
                               TextLine(tx, game::TextFileId::ResourceNames, t.mysticPondType));
        }
    } else {
        return cell(tx.Table(game::TextTableId::Dwellings).b, type * kDwellingTextRows + building - kDwelling0);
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
        // SoD_SP's LoHook 0x5c380c: every dwelling first, whatever the town's type may build, without its special effect.
        for (int i = kDwelling0; mod::SodSpLoaded() && i < game::kBuildingCount; ++i)
            if (!Active(t, i) &&
                (!tw.services || adv::BuildBuilding(g, world.townToView, i, false, false, *tw.services->buy) != 0))
                world.Refuse(__LINE__);
        for (int i = 0; i < game::kBuildingCount; ++i) {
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
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (players[world.localPlayer] for findTown)
    // Inlined here: GameTime::get GOG 0x4f82e0 (ui.Time() for the animation timer)
    // not ported: CDPlayHeroes::getNetMsgHandler GOG 0x5537a0 — the same network handler swap (g_remoteOn only).
    // not ported: CNetMsgHandler::CNetMsgHandler GOG 0x5577f0 — the swapped-in handler's base (the same swap).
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
    // host: MouseThread - startMouseThread GOG 0x577790
    world.host->MouseThread(true);
    // not ported: game::checkHeroConsistency (a debug check with no effect in the retail build).
    ui.host->PollSound();  // pollSound GOG 0x4ed490
    std::array<uint8_t, map::kPlayerRecordSize> record{};
    const bool hasRecord = world.host && world.host->PlayerRecord(world.localPlayer, record);
    const std::optional<int> index =
        FindTown(world.game->players[size_t(world.localPlayer)], world.game->playerTowns[size_t(world.localPlayer)],
                 Town().number, hasRecord ? record.data() : nullptr);
    if (!index) world.Refuse(__LINE__);
    const int found = index.value_or(-1);
    townWindow = std::make_unique<TownScreenWindow>(world, found);
    if (tw.exchangeButton) townWindow->MakeExchangeButton();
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
    resourceDisplay = std::make_unique<ResourceDisplay>(world, townWindow.get(), false, ResourceDisplay::HdBar::kTown);
    SetupTown(true);
    // host: MouseThread - stopMouseThread GOG 0x577810
    world.host->MouseThread(false);
    status = 1;
    ui.input->Flush();
    game::TownState& t = Town();
    for (int hero : {t.garrisonHero, t.visitingHero}) {
        if (hero == -1 || world.lookOnly) continue;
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
    world.host->TurnTimerPause();  // g_turnDuration.pause() GOG 0x5c6870's first call
    // host: TurnTimerPause — CTurnDuration::pause GOG 0x557dd0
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
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (its result unused), getLocalPlayerGamePos GOG 0x4cea20
    msg.extra = world.localPlayer;
    win.BroadcastMessage(msg);
    if (!fade) win.DrawWindow(false, TownScreenWindow::kBottom, TownScreenWindow::kTownPortrait);
    if (loadedTownType != t.type) {
        if (loadedTownType != -1) UnloadTown();
        resourceDisplay->Update(true, false);
        panorama = std::make_unique<BitmapBorder16>(ui, 0, 0, 800, 374, TownScreenWindow::kPanorama,
                                                    (std::string(kTownBackgroundPrefix[t.type]) + "Back.pcx").c_str(),
                                                    kPictureBorder);
        townObjectCount = 0;
        for (int i = 0; i < game::kBuildingCount; ++i) {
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
        for (int i = 0; i < game::kBuildingCount; ++i) {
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
    for (int slot = 0; slot < game::kDwellingLevelCount; ++slot) {
        state.currentDwelling[size_t(slot)] = uint8_t(Active(t, kDwellingUpg0 + slot) ? slot + kDwellingUpgradeStep : slot);
        monPix[size_t(slot)] =
            ui.GetSprite(CreatureOf(world, game::kTownCreatures[t.type][state.currentDwelling[size_t(slot)]]).defName.c_str());
    }
    RedrawTownScreen();
    if (fade) ui.wm->FadeScreen(0, 4, false);
    world.host->TurnTimerResume();  // g_turnDuration.resume()
    // host: TurnTimerResume — CTurnDuration::resume GOG 0x557df0
}

void TownManager::NewStrips() {
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer)
    // Inlined here: town::getArmy GOG 0x5c1460 (the garrison's types and counts when no garrison hero)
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
                hp.scenario = &g.map.scenario;  // giveSpells: a hacked hero id reads the setups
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
    // changeTown (inlined in townManager::main GOG 0x5d3240):
    // host: MouseThread - startMouseThread GOG 0x577790
    world.host->MouseThread(true);
    SetupExtraStuff();
    SetupTown(fade);
    Message msg;
    msg.id = kMsgWidget;
    msg.codeY = -1;
    SetCommandAndText(msg);
    // host: MouseThread - stopMouseThread GOG 0x577810
    world.host->MouseThread(false);
}

void TownManager::UpdateTownInfo() {
    ShowExchangeButton();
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
    const std::optional<int32_t> income = adv::GoldIncome(t, true);
    if (!income) world.Refuse(__LINE__);
    world.G(std::to_string(int(int16_t(income.value_or(0)))));
    msg.codeX = kCmdSetText;
    msg.codeY = TownScreenWindow::kIncome;
    msg.text = world.gText.c_str();
    win.BroadcastMessage(msg);
    win.SetBonusDisplay(t);
    if (mod::Current().hd.extTownMgr && mod::Current().hd.showAvailable) HdShowAvailable();
}

void TownManager::DrawTown(bool update, int incFrame, bool drawHotspots) {
    if (drawHotspots) std::fill(townWindow->zBuffer.begin(), townWindow->zBuffer.end(), uint16_t(0));
    panorama->Draw2();
    world.ui->host->PollSound();  // pollSound GOG 0x4ed490 after the panorama and after each object
    for (int i = 0; i < townObjectCount; ++i) {
        townObjects[size_t(i)]->Draw(*this, incFrame, drawHotspots);
        world.ui->host->PollSound();
    }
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
    win.HdDrawChat();  // HD.TE's LoHook 0x5d590d
    world.ui->wm->UpdateSurface();  // (HD's patches 0x5d5914, 0x5d5919)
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
    if (ShowExchangeButton()) townWindow->exchangeButton->Redraw();  // a hero went into the garrison or out of it
}

void TownManager::SetStatus(std::string text) {
    if (text.size() >= size_t(kStatusLimit)) world.Refuse(__LINE__);
    statusText = std::move(text);
}

void TownManager::ShowText() {
    Send(*townWindow, kCmdSetText, TownScreenWindow::kStatusText, 0, statusText.c_str());
    DrawStatusLine();
}

void TownManager::DrawStatusLine() {
    TownScreenWindow& win = *townWindow;
    win.DrawWindow(false, TownScreenWindow::kStatusText, TownScreenWindow::kStatusText);
    if (world.ui->HdScreens())  // HD_SOD 0x01020030
        world.ui->wm->UpdateScreen(HdStatusLine::kX, HdStatusLine::kY, HdStatusLine::kTownW, HdStatusLine::kH);
    else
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
        command = kDoViewHero;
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
            command = kDoHeroFromGarrison;
            return;
        }
        if (owner(t.garrisonHero) == owner(t.visitingHero)) {
            SetStatus(Vfmt(TownCommand(world, 7), name(t.garrisonHero).c_str(), name(t.visitingHero).c_str()));
            command = kDoSwapHeroes;
            return;
        }
    } else if (owner(t.visitingHero) == t.owner) {
        if (t.garrisonHero == -1) {
            SetStatus(Vfmt(TownCommand(world, 6), name(t.visitingHero).c_str()));
            command = kDoHeroToGarrison;
            return;
        }
        SetStatus(Vfmt(TownCommand(world, 7), name(t.visitingHero).c_str(), name(t.garrisonHero).c_str()));
        command = kDoSwapHeroes;
        return;
    }
    SetStatus(TownCommand(world, 9));
}

void TownManager::SetArmyCommand(bool splitEnabled) {
    if (mod::Current().hd.extTownMgr && HdSetArmyCommand(splitEnabled)) return;  // HD's HiHook 0x5c7800 (block B5)
    command = -1;
    bool restricted = false;
    if (town::NumArmies(*srcStrip->group) == 1) {
        if ((srcStrip == heroStrip.get() || Town().garrisonHero != -1) && destStrip != srcStrip) restricted = true;
    }
    if (srcStrip == destStrip && srcIndex == destIndex) {
        SetStatus(Vfmt(TownCommand(world, 4), ArmyName(world, srcStrip->group->types[srcIndex], 2)));
        command = kDoViewArmy;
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
            command = kDoSplit;
            return;
        }
        if (restricted) {
            SetStatus(TownCommand(world, 1));
            return;
        }
        SetStatus(Vfmt(TownCommand(world, 2), ArmyName(world, sel, 1)));
        command = kDoMerge;
        return;
    }
    if (splitEnabled) {
        if (anchor == -1) {
            SetStatus(Vfmt(TownCommand(world, 3), ArmyName(world, sel, 1)));
            command = kDoSplit;
            return;
        }
    } else if (anchor == -1) {
        if (restricted) {
            SetStatus(TownCommand(world, 5));
            return;
        }
        SetStatus(Vfmt(TownCommand(world, 6), ArmyName(world, sel, 2)));
        command = kDoMoveOrSwap;
        return;
    }
    if (destStrip->owner != selOwner) {
        SelectArmy(destStrip, destIndex, false);
        return;
    }
    SetStatus(Vfmt(TownCommand(world, 7), ArmyName(world, sel, 2), ArmyName(world, anchor, 2)));
    command = kDoMoveOrSwap;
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
    command = kDoSelect;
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
    outlinedObjectId = inBand && code >= 0 && code <= kDwelling6Upg ? code : -1;
    if (outlinedObjectId != -1) world.host->ImmEffect("GuiPop");  // playImmEffect("GuiPop", 1) GOG 0x4b69f0
    // host: ImmEffect — playImmEffect GOG 0x4b69f0 (force feedback; no device: nothing)
    command = -2;
    TownScreenWindow& win = *townWindow;
    const auto hordeCreature = [&](const uint8_t (&table)[game::kTownTypeCount][2], int index) {
        return game::kTownCreatures[t.type][table[t.type][index]];
    };
    switch (code) {
    case -1:
    case TownScreenWindow::kPanorama: SetStatus(""); break;
    case kMageGuild1: case kMageGuild2: case kMageGuild3: case kMageGuild4: case kMageGuild5: SetStatus(TownCommand(world, 14)); break;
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
                command = kDoSelect;
            }
        }
        break;
    case kGarSlot0 + 0: case kGarSlot0 + 1: case kGarSlot0 + 2: case kGarSlot0 + 3: case kGarSlot0 + 4: case kGarSlot0 + 5: case kGarSlot0 + 6:
        ArmyCommand(garrisonStrip.get(), code - kGarSlot0, msg.qualifier & kModShiftKeys);
        break;
    case TownScreenWindow::kPortrait:
    case TownScreenWindow::kVisitingPortraitSelector:
        // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer)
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
            command = kDoSelect;
        }
        break;
    case kHeroSlot0 + 0: case kHeroSlot0 + 1: case kHeroSlot0 + 2: case kHeroSlot0 + 3: case kHeroSlot0 + 4: case kHeroSlot0 + 5: case kHeroSlot0 + 6:
        ArmyCommand(heroStrip.get(), code - kHeroSlot0, msg.qualifier & kModShiftKeys);
        break;
    case 50: SetStatus(TownCommand(world, 25)); break;
    case TownScreenWindow::kDivide:
        if (srcIndex == -2 || srcIndex < 0)
            SetStatus(TownCommand(world, 3));
        else
            SetStatus(Vfmt(TownCommand(world, 0), ArmyName(world, srcStrip->group->types[srcIndex], 2)));
        break;
    case kDwelling0 + 0: case kDwelling0 + 1: case kDwelling0 + 2: case kDwelling0 + 3: case kDwelling0 + 4: case kDwelling0 + 5: case kDwelling0 + 6:
    case kDwellingUpg0 + 0: case kDwellingUpg0 + 1: case kDwellingUpg0 + 2: case kDwellingUpg0 + 3: case kDwellingUpg0 + 4: case kDwellingUpg0 + 5: case kDwellingUpg0 + 6:
        SetStatus(Vfmt(TownCommand(world, 21), ArmyName(world, game::kTownCreatures[t.type][code - kDwelling0], 2)));
        break;
    case TownScreenWindow::kTown0:
    case TownScreenWindow::kTown0 + 1:
    case TownScreenWindow::kTown0 + 2: {
        // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (world.localPlayer's towns)
        const int id = TownSlot(world, world.localPlayer, win.topTown + code - TownScreenWindow::kTown0).value_or(-1);
        if (id < 0 || size_t(id) >= world.game->towns.size()) {
            world.Refuse(__LINE__);
            break;
        }
        SetStatus(Vfmt(TownCommand(world, 4), world.game->towns[size_t(id)].name.c_str()));
        break;
    }
    case kBonusIcon0 + 0: case kBonusIcon0 + 1: case kBonusIcon0 + 2: case kBonusIcon0 + 3: case kBonusIcon0 + 4: case kBonusIcon0 + 5: case kBonusIcon0 + 6: {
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
    case kBonusText0 + 0: case kBonusText0 + 1: case kBonusText0 + 2: case kBonusText0 + 3: case kBonusText0 + 4: case kBonusText0 + 5: case kBonusText0 + 6: {
        const char* help = win.growthBonusIcon[size_t(code - TownScreenWindow::kBonusText0)]->HelpText();
        SetStatus(help ? help : "");
        break;
    }
    case kResText0 + 0: case kResText0 + 1: case kResText0 + 2: case kResText0 + 3: case kResText0 + 4: case kResText0 + 5: case kResText0 + 6: case kResText0 + 7:
        SetStatus(HelpText(tx, kHelpAdventureWindow, kResourceHelp[code - kResText0], false));
        break;
    case kResBorder0 + 0: case kResBorder0 + 1: case kResBorder0 + 2: case kResBorder0 + 3: case kResBorder0 + 4: case kResBorder0 + 5: case kResBorder0 + 6:
        SetStatus(HelpText(tx, kHelpAdventureWindow, kResourceHelp[code - kResBorder0], false));
        break;
    case TownScreenWindow::kExit: SetStatus(TownCommand(world, 8)); break;
    case ExchangeButton::kId: 
        SetStatus(ExchangeAllowed() ? HdWindowText("ours.town.exchange", "Exchange between the heroes (E)")
                                    : HdWindowText("ours.town.exchangeNot", "Exchange: one hero in the garrison and another at the gates are needed"));
        break;
    default: SetStatus(""); break;
    }
    ShowText();
}

void TownManager::BuildingPopup(int building, bool rightClick) {
    const game::TownState& t = Town();
    NormalDialogArgs a;
    a.text = BuildingInfo(world, t, building, true, true);
    a.type = rightClick ? kMbPopup : kMbOk;
    a.res1 = t.type + kResBuilding0;
    a.extra1 = building;
    world.host->NormalDialog(a);
}

void TownManager::DoCommand(int inCommand) {
    if (mod::Current().hd.extTownMgr && HdDoCommand(inCommand)) return;  // HD's HiHook 0x5d5010 (block B5)
    game::TownState& t = Town();
    const bool localHuman = world.LocalHuman(world.currentPlayer);
    const auto heroOf = [](const Strip* s) { return s->hero; };
    switch (inCommand) {
    case kDoSelect:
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
    case kDoViewArmy:
        if (!destStrip) return;
        world.host->ViewArmyOf(*destStrip->group, destIndex, heroOf(destStrip), world.townToView, 0x77, 0x14,
                               !world.castleOpen && (destStrip->hero == -1 || town::NumArmies(*destStrip->group) > 1),
                               false);
        world.Unknown();
        resourceDisplay->Update(true, true);
        ResetStrips();
        break;
    case kDoMerge:
        if (!srcStrip || !destStrip) return;
        if (localHuman) {
            town::MergeStacks(*srcStrip->group, srcIndex, *destStrip->group, destIndex, destStrip == srcStrip);
            ResetStrips();
        }
        break;
    case kDoMoveOrSwap:
        if (localHuman) {
            town::SwapStacks(*srcStrip->group, srcIndex, *destStrip->group, destIndex);
            ResetStrips();
        }
        break;
    case kDoViewHero:
        world.host->HeroView(srcStrip->pos ? t.visitingHero : t.garrisonHero, 1, 0, false);
        world.Unknown();
        ResetStrips();
        break;
    case kDoSplit:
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
    case kDoHeroToGarrison:
        if (localHuman) {
            if (!MoveHeroToGarrison()) return;
            ResetStrips();
        }
        break;
    case kDoHeroFromGarrison:
        if (localHuman) {
            if (!MoveHeroFromGarrison()) return;
            ResetStrips();
        }
        break;
    case kDoSwapHeroes:
        if (localHuman) {
            if (!SwapHeroes()) return;
            ResetStrips();
        }
        break;
    }
    state.lastHover = -1;
}

// townManager::moveHeroToGarrison GOG 0x5d5150: for the local human current player, playerData::addGarrisonHero of
// the town's owner; a refusal shows genrltxt 276, else the strips are rebuilt. false: not reproduced (refused).
bool TownManager::MoveHeroToGarrison() {
    if (!world.LocalHuman(world.currentPlayer)) return true;
    const adv::OwnershipContext* own = tw.services ? tw.services->buy->own : nullptr;
    bool refused = false;
    if (!own || town::MoveHeroToGarrison(*world.game, world.townToView, true, *own, refused) != 0) {
        world.Refuse(__LINE__);
        return false;
    }
    if (refused) {
        NormalDialogArgs a;
        a.text = world.General(kTextGarrisonNoRoom);
        world.host->NormalDialog(a);
    } else {
        heroStrip.reset();
        garrisonStrip.reset();
        NewStrips();
    }
    return true;
}

// townManager::moveHeroFromGarrison GOG 0x5d5220: refused with eight heroes of the town's owner (genrltxt 19) or a
// garrison without troops (genrltxt 20), else town::removeGarrisonHero and the strips rebuilt.
bool TownManager::MoveHeroFromGarrison() {
    map::NewMapGame& g = *world.game;
    game::TownState& t = Town();
    if (!world.LocalHuman(world.currentPlayer)) return true;
    const adv::OwnershipContext* own = tw.services ? tw.services->buy->own : nullptr;
    const map::PlayerState& p = g.players[size_t(t.owner)];
    const std::optional<town::ArmyRef> army = town::TownArmy(g, t);
    if (!army || !own) {
        world.Refuse(__LINE__);
        return false;
    }
    if (p.heroCount >= kHeroLimit) {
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
            return false;
        }
        heroStrip.reset();
        garrisonStrip.reset();
        NewStrips();
    }
    return true;
}

// town::swapHeroes GOG 0x5be450 for the current player, then the strips rebuilt (townManager::swapHeroes without its
// local-human check: doCommand makes it; HD's Space key calls town::swapHeroes itself).
bool TownManager::SwapHeroes() {
    const adv::OwnershipContext* own = tw.services ? tw.services->buy->own : nullptr;
    if (!own || town::SwapTownHeroes(*world.game, world.townToView, true, world.currentPlayer, *own) != 0) {
        world.Refuse(__LINE__);
        return false;
    }
    heroStrip.reset();
    garrisonStrip.reset();
    NewStrips();
    return true;
}

constexpr size_t kOutlineColor = 96;  // the outline pictures' palette entry that glows

void TownManager::CycleOutline(int objectIndex, int x0, int y0, int w0, int h0) {
    Ui& ui = *world.ui;
    TownObject& o = *townObjects[size_t(objectIndex)];
    outlinedObjectId = o.objId;
    if (!o.outline) {
        world.Refuse(__LINE__);
        return;
    }
    res::Palette16& palette = o.outline->pcx.pal16;
    const res::PaletteColor saved = palette.At(kOutlineColor);
    for (int i = 128; i < 135; ++i) {
        const uint32_t next = ui.Time() + 100;
        // Inlined here: GameTime::get GOG 0x4f82e0 (ui.Time())
        palette.Set(kOutlineColor, *ui.systemPalette, size_t(i));
        DrawTown(false, 1, true);
        ui.wm->UpdateScreen(x0, y0, w0, h0);
        ui.host->PollSound();  // pollSound GOG 0x4ed490
        ui.DelayTil(next);
    }
    palette.Set(kOutlineColor, saved);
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
    // (game::CreatedBuildingId: the horde slots read only where createBuilding reads them; TH-T5.)
    const game::TownConstants& tc = *world.townConstants;
    bool crash = false;
    const std::optional<int> created = game::CreatedBuildingId(t, buildingId, tc, crash);
    if (!created) {
        if (crash) world.Crash(__LINE__);
        else world.Refuse(__LINE__);
        return;
    }
    const int newBuilding = *created;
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
    for (int q = 0; q < game::kDwellingLevelCount; ++q) state.currentDwelling[size_t(q)] = uint8_t(Active(t, kDwellingUpg0 + q) ? q + kDwellingUpgradeStep : q);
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
    if (h && adv::HasArtifact(*h, kArtGrail) && !Built(t, kGrail) && world.LocalHuman(world.currentPlayer)) {
        if (game::IsLegalBuilding(t, kGrail)) {
            NormalDialogArgs a;
            a.text = world.General(kTextGrailPrompt);
            a.type = kMbYesNo;
            world.host->NormalDialog(a);
            if (world.ui->wm->dialogReturn == kReturnAccept) {
                if (!tw.services) {
                    world.Refuse(__LINE__);
                    return;
                }
                combat::RemoveArtifactById(*h, kArtGrail, *world.heroTables);
                BuildObj(kGrail);
                // town::GrailBuildingWin writes it out with its m_gameWon / m_playerWinner writes:
                // Inlined here: VictoryConditionStruct::checkForGrailBuildingWin GOG 0x5f1ef0.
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
            a.text = world.General(kTextGrailNoFaith);
            world.host->NormalDialog(a);
            g.flag90 = 1;
        }
    }
    DoHall();
}

// townManager::handleMageGuildClick GOG 0x5ce560 (the screen's run; h3/town MageGuild is the decision alone)
void TownManager::DoMageGuild() {
    map::NewMapGame& g = *world.game;
    game::TownState& t = Town();
    const int heroId = t.visitingHero != -1 ? t.visitingHero : t.garrisonHero;
    game::HeroState* h = heroId >= 0 ? &g.heroes[size_t(heroId)] : nullptr;
    if (h && !adv::HasArtifact(*h, kArtSpellbook) && world.LocalHuman(world.currentPlayer)) {
        map::PlayerState& p = g.players[size_t(world.currentPlayer)];
        // SoD_SP (LoHooks 0x5cea83, 0x5ceacb): in a single-player game the guild opens without the book too.
        const bool openAnyway = mod::SodSpLoaded() && !mod::Multiplayer();
        NormalDialogArgs a;
        if (tw.services && tw.services->inCampaign && h->id == kNoMagicCampaignHero && g.bigCampaignIndex == kNoMagicCampaign) {
            a.text = world.General(kTextYogRejectsMagic);
            world.host->NormalDialog(a);
            return;
        }
        if (p.resources[kGold] < 500) {
            a.text = world.General(kTextSpellbookCannotAfford);
            a.res1 = kResArtifact;
            world.host->NormalDialog(a);
            if (openAnyway) RunMageGuild(world);
            return;
        }
        a.text = world.General(kTextSpellbookPrompt);
        a.type = kMbYesNo;
        a.res1 = kResArtifact;
        world.host->NormalDialog(a);
        if (world.ui->wm->dialogReturn == kReturnDecline) {
            if (openAnyway) RunMageGuild(world);
            return;
        }
        const game::Doing doing(game::Did::kBuySpellbook, h->id);
        if (!tw.artifacts || map::GiveArtifactToHero(*h, {kArtSpellbook, -1}, true, true, *tw.artifacts) != 0) {
            world.Refuse(__LINE__);
            return;
        }
        p.resources[kGold] -= 500;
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
    // host: RunRecruit — executive::doDialog GOG 0x4b0a10 (the portal's recruitUnit loop: RunRecruit's ExecutiveDialog)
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
        // Inlined here: recruitUnit::recruitUnit GOG 0x551350 (the portal's unit: PortalRecruit's fields, g_timers[0] below)
        std::optional<town::RecruitUnit> unit = town::PortalRecruit(*tw.recruit, world.townToView, none);
        if (!unit) {
            world.Refuse(__LINE__);
            return;
        }
        town::HdPlusTownPortal(*unit, *tw.recruit, world.townToView);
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

// townManager::doTownTavern GOG 0x5d82b0 (the hire and the visitor's building effects are h3/adv's, see
// town_services.h).
void TownManager::DoTownTavern() {
    // Inlined here: textWidget::dim GOG 0x5bc690 (an empty function: no effect)
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer)
    // not reproduced: memError GOG 0x4f42c0 (only when operator new returns NULL; an allocation failure throws here)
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
    // A hacked save can leave the town without a visiting hero after town::hire (its x/y/z off its own entrance, the
    // recruit's cell already obscured, the entrance naming another town): the original reads getHero(-1)->m_portrait,
    // a NULL read, and faults at 0x5d8365. Ours refuses at the same point (TH-F17).
    if (t.visitingHero < 0 || size_t(t.visitingHero) >= world.game->heroes.size()) {
        world.Refuse(__LINE__);
        return;
    }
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
    // Inlined here: doMarketplace GOG 0x5e9fe0 - town::OpenMarketplace's globals (countMarkets, the visitor, window 0,
    // source 0), then doMarket through RunMarket.
    // Inlined here: doArtifactMerchants GOG 0x5e9d20 (town::OpenArtifactMerchants' globals, then RunMarket or the message)
    // Inlined here: doFreelancersGuild GOG 0x5e9ea0 (town::OpenFreelancersGuild's globals, then RunMarket or the message)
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
        a.text = Vfmt(world.General(kTextVisitingHeroOnly), BuildingName(world.db->texts, t.type, which == 1 ? kSpecial : kExtra0));
        world.G(a.text);
        world.host->NormalDialog(a);
    }
}

void TownManager::DoDock() {
    map::NewMapGame& g = *world.game;
    game::TownState& t = Town();
    WindowManager& wm = *world.ui->wm;
    wm.BroadcastMessage(kMsgWidget, kCmdSetStatus, TownScreenWindow::kExit, kStUpdate | kStDimmed);
    if (town::BoatsBuilt(g) < kBoatLimit) {
        RunShipyard(world, t.type);
        resourceDisplay->Update(true, true);
        if (wm.dialogReturn == ShipWindow::kBuy) {
            if (!tw.services) {
                world.Refuse(__LINE__);
                return;
            }
            int32_t id = -1;
            const game::Doing doing(game::Did::kBuyBoat, -1, world.townToView);
            if (adv::CreateBoat(g, t.boatX, t.boatY, t.z, world.localPlayer, false, 1, *tw.services->buy->own, id) != 0) {
                world.Refuse(__LINE__);
                return;
            }
            if (id != -1) {
                BuildObj(kDockWithBoat);
                map::PlayerState& p = g.players[size_t(world.localPlayer)];
                p.resources[kGold] -= 1000;
                p.resources[kWood] -= 10;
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

// townManager::main GOG 0x5d3240: the original's body; the mods' hooks on it are in Main, MainWithChat and MainModes.
int TownManager::MainOriginal(Message& msg) {
    // host: RunTownRecruit — executive::doDialog GOG 0x4b0a10 (a dwelling's recruitUnit loop: DoRecruit's
    // RunTownRecruit, its ExecutiveDialog)
    Ui& ui = *world.ui;
    map::NewMapGame& g = *world.game;
    bool exit = false;
    world.host->ServiceSounds();  // g_soundManager->serviceSounds() GOG 0x59a7d0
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
            for (build = 0; build < game::kBuildingCount; ++build)
                if (eligible(build)) BuildObj(build);
        } else if (eligible(build)) {
            BuildObj(build);
        }
    }
    const long delta = ui.ElapsedSince(ui.timers[0]);
    if (delta >= 0) {
        ui.timers[0] += uint32_t(delta > 150 ? delta : 150);
        DrawTown(false, 1, false);
        townWindow->HdDrawChat();  // HD.TE's LoHook 0x5d382f
        ui.wm->UpdateScreen(0, 0, 800, 374);
    }
    game::TownState& t = Town();
    TownScreenWindow& win = *townWindow;
    if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            const int code = Hover(msg);
            outlinedObjectId = -1;  // every click drops the outline (0x5d34b0; homm3-decomp's source lacks it)
            // A look: the buildings whose windows are made only to trade, buy or change something describe themselves.
            const bool trades = code == kMarketplace || code == kDock || code == kSpecial || code == kExtra0 ||
                                code == kExtra1 || code == kBlacksmith;
            if (world.lookOnly && !rclick && trades) {
                BuildingPopup(code, false);
                return kConsume;
            }
            switch (code) {
            case kDwelling0 + 0: case kDwelling0 + 1: case kDwelling0 + 2: case kDwelling0 + 3: case kDwelling0 + 4: case kDwelling0 + 5: case kDwelling0 + 6:
            case kDwellingUpg0 + 0: case kDwellingUpg0 + 1: case kDwellingUpg0 + 2: case kDwellingUpg0 + 3: case kDwellingUpg0 + 4: case kDwellingUpg0 + 5: case kDwellingUpg0 + 6:
                // Inlined here: quickViewRecruit(town, dwelling) GOG 0x551750 - the dwelling's creature and stock to
                // the host's quickViewRecruit(type, &stock) 0x551780 (which only reads the stock).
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
            case kMageGuild1: case kMageGuild2: case kMageGuild3: case kMageGuild4: case kMageGuild5:
                if (rclick) {
                    BuildingPopup(code, true);
                } else {
                    DoMageGuild();
                    if (world.lookOnly) {
                        // The visiting hero learns nothing.
                    } else if (tw.services) {
                        map::TownWorld townWorld = adv::PlayTownWorld(g, *tw.services->buy->own);
                        townWorld.spells = world.heroTables->spells;
                        map::HeroPlacement hp;
                        hp.towns = &townWorld;
                        hp.heroes = &g.heroes;
                        hp.scenario = &g.map.scenario;  // giveSpells: a hacked hero id reads the setups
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
                    a.res1 = t.type + kResBuilding0;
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
                        // townManager::doTownGate 0x5d8480 (the window and moveHero are the host's): moved to
                        // another town, the screen changes to it (m_townToView, changeTown(1)), then the new
                        // town's applySpecialBuildingEffect(getHero(visitor)) (GOG 0x5d8686 / 0x5d86b3: after
                        // the fade, over the new town; L1-06).
                        // host: TownGate - townManager::doTownGate GOG 0x5d8480 (the window and the move)
                        const int to = world.host->TownGate(world.townToView);
                        world.Unknown();
                        if (to >= 0 && to != world.townToView && size_t(to) < world.game->towns.size()) {
                            world.townToView = to;
                            ChangeTown(true);
                            if (badTownType) break;
                            game::TownState& nt = Town();
                            // The visitor teleported in; getHero(-1) is NULL (no visitor placed: the effect faults
                            // where it reads the hero, else does nothing); a hacked id hands the effect a pointer
                            // outside the heroes (not reproduced).
                            if (nt.visitingHero == -1 && !adv::SpecialBuildingEffectReadsHero(nt)) break;
                            if (nt.visitingHero < 0 || size_t(nt.visitingHero) >= world.game->heroes.size() ||
                                !tw.services ||
                                adv::ApplySpecialBuildingEffect(*world.game, nt,
                                                                world.game->heroes[size_t(nt.visitingHero)],
                                                                *tw.services->buy) != 0)
                                world.Refuse(__LINE__);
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
                case kRampart:
                case kTower:
                case kFortress: BuildingPopup(code, false); break;
                // 0x5d3b43: MOVSX type, CMP 7, JA 0x5d4217 - a Conflux (8) or any other type past the jump table
                // returns with nothing shown (the decomp's default arm shows the popup; the asm does not).
                default: break;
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
                    const std::optional<int> id = TownSlot(world, mod::ShownPlayer(world.currentPlayer, world.watchPlayer), index);  // HD+: 0x5d4644
                    if (!id) {
                        world.Refuse(__LINE__);
                        break;
                    }
                    // HD.Fix.Crit.MpNotMeTownQV (0x5d4659 `jmp` past the window): no town in the cell, no window.
                    if (*id == -1 && mod::Current().hd.fixTownQuickView) {
                        mod::NoteChange("HD.Fix.Crit.MpNotMeTownQV");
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
            case kBonusIcon0 + 0: case kBonusIcon0 + 1: case kBonusIcon0 + 2: case kBonusIcon0 + 3: case kBonusIcon0 + 4: case kBonusIcon0 + 5: case kBonusIcon0 + 6:
                if (rclick) win.BonusRightClick(code - TownScreenWindow::kBonus0);
                break;
            case TownScreenWindow::kUpArrow:
            case TownScreenWindow::kDownArrow: {
                NormalDialogArgs a;
                a.text = HelpText(world.db->texts, kHelpAdventureWindow, code - 0x89, true);
                a.type = rclick ? kMbPopup : kMbOk;
                world.host->NormalDialog(a);
                break;
            }
            case kResText0 + 0: case kResText0 + 1: case kResText0 + 2: case kResText0 + 3: case kResText0 + 4: case kResText0 + 5: case kResText0 + 6: case kResText0 + 7:
            case kResBorder0 + 0: case kResBorder0 + 1: case kResBorder0 + 2: case kResBorder0 + 3: case kResBorder0 + 4: case kResBorder0 + 5: case kResBorder0 + 6: {
                NormalDialogArgs a;
                a.text = HelpText(world.db->texts, kHelpAdventureWindow,
                                  kResourceHelp[code >= kResBorder0 ? code - kResBorder0 : code - kResText0], true);
                a.type = rclick ? kMbPopup : kMbOk;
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
            case ExchangeButton::kId:
                if (rclick) {
                    NormalDialogArgs a;
                    a.text = HdWindowText("ours.town.exchangeHint",
                                          "{Exchange between the heroes}\n\nOpens the window where the hero in the garrison and the hero at the gates "
                                          "exchange troops, artifacts and war machines. Both must be in the town.\n\nKey: E");
                    a.type = kMbPopup;
                    world.host->NormalDialog(a);
                }
                break;
            case kBonusText0 + 0: case kBonusText0 + 1: case kBonusText0 + 2: case kBonusText0 + 3: case kBonusText0 + 4: case kBonusText0 + 5: case kBonusText0 + 6:
                if (rclick) win.BonusRightClick(code - TownScreenWindow::kBonusText0);
                break;
            case kGarSlot0 + 0: case kGarSlot0 + 1: case kGarSlot0 + 2: case kGarSlot0 + 3: case kGarSlot0 + 4: case kGarSlot0 + 5: case kGarSlot0 + 6:
            case TownScreenWindow::kGarrisonPortraitSelector:
            case TownScreenWindow::kPortrait:
            case TownScreenWindow::kVisitingPortraitSelector:
            case kHeroSlot0 + 0: case kHeroSlot0 + 1: case kHeroSlot0 + 2: case kHeroSlot0 + 3: case kHeroSlot0 + 4: case kHeroSlot0 + 5: case kHeroSlot0 + 6:
                if (!rclick) {
                    if (!SodSpUpgradeClick(msg.codeY)) DoCommand(command);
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
                    if (msg.codeY >= kGarSlot0 && msg.codeY <= kGarSlot0 + 6) {
                        currStrip = garrisonStrip.get();
                        currIndex = msg.codeY - kGarSlot0;
                        found = true;
                    }
                    if (msg.codeY >= kHeroSlot0 && msg.codeY <= kHeroSlot0 + 6) {
                        currStrip = heroStrip.get();
                        currIndex = msg.codeY - kHeroSlot0;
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
    } else if (msg.id == kMsgMouseMove && (msg.mouseX < 0 || msg.mouseX >= win.width || msg.mouseY < 0 || msg.mouseY >= win.height)) {
        // HD_SOD 0x01020240 (the LoHook at 0x5d3848): the mouse beside the town on a larger screen changes nothing. The
        // original's mouse is always inside.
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
            if (t.visitingHero != -1 && t.garrisonHero != -1) DoCommand(kDoSwapHeroes);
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

// --- Block B5: HD's town manager (HD.UI.Ext.TownMgr bit 1; HD_SOD.dll at 0x01000000, re/notes/hd_mod.md "Block B5") ---

namespace {
// The message codes HD's handlers test (scan codes; 0x20a: HD's own mouse wheel message from its window procedure).
constexpr int kHdKeySpace = 0x39, kHdKeyG = 0x22, kHdKeyB = 0x30, kHdMsgWheel = 0x20a;
constexpr int kHdQamYes = kReturnAccept;  // normalDialog's yes (0x7805)
constexpr int kHdDismissLine = 13;        // genrltxt.txt line of the dismiss question
constexpr int kTextTownCommandMove = 6, kTextTownCommandMerge = 2;  // towncmd.txt lines (setArmyCommand's)

// A strip's army or none (the image's m_group NULL).
const town::ArmyRef* GroupOf(const Strip* s) { return s && s->group ? &*s->group : nullptr; }

// The hero's owner byte (+0x22); hero -1 is the NULL pointer HD tests first (callers check).
int HeroOwner(const ScreenWorld& w, int hero) {
    if (hero < 0 || size_t(hero) >= w.game->heroes.size()) {
        w.Refuse(__LINE__);
        return -1;
    }
    return w.game->heroes[size_t(hero)].owner;
}

// The local player's town list entry (playerData +0x40, the count +0x3e signed). nullopt: a byte the model does
// not hold or a town id past the towns (refused by the caller).
std::optional<int8_t> HdLocalTown(const ScreenWorld& w, int k) {
    return map::PlayerTownAt(w.game->playerTowns[size_t(w.localPlayer)].towns, w.localPlayer, k);
}

// FUN_010caa20: the local player's (game::getLocalPlayer) towns with a tavern (building 5) or building 22 built
// (+0x150: the Castle's brotherhood, but any town type's), the list ending early at a -1 id. HD's thieves' guild key.
int HdThievesGuildTowns(const ScreenWorld& w) {
    const int count = w.game->playerTowns[size_t(w.localPlayer)].count;
    int n = 0;
    for (int k = 0; k < count; ++k) {
        const std::optional<int8_t> id = HdLocalTown(w, k);
        if (!id || (*id != -1 && (*id < 0 || size_t(*id) >= w.game->towns.size()))) {
            w.Refuse(__LINE__);
            return 0;
        }
        if (*id == -1) break;
        const game::TownState& t = w.game->towns[size_t(*id)];
        if (t.built & (BuildingBit(kTavern) | BuildingBit(kExtra1))) ++n;
    }
    return n;
}
}  // namespace

// FUN_0100f4b0.
void TownManager::HdResetSelection() {
    currStrip = nullptr;
    currIndex = -2;
    srcStrip = nullptr;
    srcIndex = -2;
    destStrip = nullptr;
    destIndex = -2;
    garrisonStrip->current = -2;
    heroStrip->current = -2;
    // strip::drawIcons(1, -1) GOG 0x5a9db0 of both strips (HD passes the manager's strips; ECX is not traced by the
    // decompiler: the garrison's, then the hero's), the divide button dimmed, the whole screen updated.
    garrisonStrip->DrawIcons(true, -1);
    heroStrip->DrawIcons(true, -1);
    world.ui->wm->BroadcastMessage(kMsgWidget, kCmdSetStatus, TownScreenWindow::kDivide, kStUpdate | kStDimmed);
    world.ui->wm->UpdateScreen();
}

// FUN_0100f5c0 (with FUN_010c8ab0: FUN_010c8a20 on the seven slot pairs).
void TownManager::HdExchangeArmies() {
    if (world.localPlayer != world.currentPlayer) return;  // getLocalPlayer() == g_currentPlayer
    const town::ArmyRef* hero = GroupOf(heroStrip.get());
    const town::ArmyRef* garrison = GroupOf(garrisonStrip.get());
    if (!hero || !garrison) return;
    uint32_t total = 0;  // armyGroup::getCreatureTotal GOG 0x44ada0 of the garrison strip's army
    for (int i = 0; i < 7; ++i)
        if (garrison->types[i] != -1) total += uint32_t(garrison->counts[i]);
    if (int32_t(total) <= 0) return;
    if (garrisonStrip->owner != heroStrip->owner) return;
    for (int i = 0; i < 7; ++i) town::hdqam::Exchange(*garrison, i, *hero, i);
}

town::hdqam::Context TownManager::HdQamContext() {
    town::hdqam::Context c;
    c.creatures = world.heroTables ? world.heroTables->creatures : nullptr;
    c.mode1 = mod::Current().hd.quickArmyMode;
    c.askDismiss = [this]() {
        // normalDialog(genrltxt[13], 2, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0) (HD takes line 0 of a table of 13 lines
        // or fewer: genrltxt.txt always has more).
        NormalDialogArgs a;
        a.text = world.General(kHdDismissLine);
        a.type = kMbYesNo;
        const int r = world.host->NormalDialog(a);
        world.Unknown();
        return r == kHdQamYes;
    };
    return c;
}

// FUN_010109b0: with no split mode, a hero's only stack of more than one creature (the source strip the local
// player's, the local player current, the two strips different) onto an empty slot or the same creature's slot
// offers moving all but one creature (towncmd lines 6 / 2 with the creature's plural name; commands 10 / 11).
bool TownManager::HdSetArmyCommand(bool splitEnabled) {
    if (!srcStrip || !destStrip) return false;
    if (srcStrip->owner != world.localPlayer || world.localPlayer != world.currentPlayer) return false;
    if (srcStrip == destStrip || srcStrip->hero == -1) return false;
    if (!srcStrip->group || !destStrip->group) return false;
    if (town::NumArmies(*srcStrip->group) != 1 || srcStrip->group->counts[srcIndex] <= 1 || splitEnabled) return false;
    const int sel = srcStrip->group->types[srcIndex];
    const auto name = [&]() -> std::string {
        // HD's own "{?}" (0x10fd178 / 0x10fd17c) for an id outside 0..[0x5c8047] (150); id 150 reads past the table
        // (ArmyName refuses it).
        if (sel < 0 || sel > game::kCreatureCount) return "{?}";
        return ArmyName(world, sel, 2);
    };
    const int anchor = destStrip->group->types[destIndex];
    if (anchor == -1) {
        SetStatus(Vfmt(TownCommand(world, kTextTownCommandMove), name().c_str()));
        command = kDoHdMoveAllButOne;
        return true;
    }
    if (sel == anchor) {
        SetStatus(Vfmt(TownCommand(world, kTextTownCommandMerge), name().c_str()));
        command = kDoHdMergeAllButOne;
        return true;
    }
    return false;
}

// FUN_01010c60 (doCommand(command, isGarrison 0, NULL) in the town screen): viewing a hero that is not the local
// player's, moving a visiting hero of another owner than the town's into the garrison, and swapping heroes unless
// both and the town are the network-local player's do nothing; commands 10 / 11 move all but one creature.
bool TownManager::HdDoCommand(int inCommand) {
    const game::TownState& t = Town();
    switch (inCommand) {
    case kDoViewHero: {
        if (!srcStrip) return true;
        const int hero = srcStrip->pos == 0 ? t.garrisonHero : t.visitingHero;
        return hero != -1 && HeroOwner(world, hero) != world.localPlayer;
    }
    case kDoHeroToGarrison:
        return heroStrip && heroStrip->hero != -1 && HeroOwner(world, heroStrip->hero) != t.owner;
    case kDoSwapHeroes:
        if (heroStrip && garrisonStrip && heroStrip->hero != -1 && garrisonStrip->hero != -1) {
            const int net = world.NetLocalPlayer();
            return HeroOwner(world, garrisonStrip->hero) != net || HeroOwner(world, heroStrip->hero) != net ||
                   t.owner != net;
        }
        return false;
    case kDoHdMoveAllButOne:
    case kDoHdMergeAllButOne:
        if (!srcStrip || !destStrip || !srcStrip->group || !destStrip->group) {
            world.Refuse(__LINE__);  // the NULL m_group HD reads
            return true;
        }
        town::hdqam::MoveAllButOne(*destStrip->group, destIndex, *srcStrip->group, srcIndex);
        HdResetSelection();
        return true;
    }
    return false;
}

// FUN_0100f670.
int TownManager::HdMain(Message& msg) {
    game::TownState& t = Town();
    // Mouse moves: over the creature panel's cells (townWindow->hdPanel, filled only by UI.HiRezCore's
    // town screen) the status line tells what a click recruits; over the panel's numbers with Town.ShowAvailableCreatures
    // the growth.
    if (msg.id == kMsgMouseMove && HdHoverPanel(msg)) return kConsume;
    if (msg.id == kMsgWidget && msg.codeX == kEvDeselect && HdPanelReleased(msg)) return kConsume;
    if (msg.id == kMsgWidget && msg.codeX == kEvSelect) {
        if (msg.codeY >= TownScreenWindow::kTown0 && msg.codeY <= TownScreenWindow::kTown0 + 2) {
            divideStatus = 0;
            HdResetSelection();
            return MainOriginal(msg);
        }
        if (townWindow->hdPanel.Press(*world.ui, msg.mouseX, msg.mouseY) >= 0) return kConsume;
        if (!(msg.qualifier & kModRight)) {
            const int id = msg.codeY;
            Strip* clicked = nullptr;
            Strip* other = nullptr;
            int slot = -1, ownerHero = -1;
            if ((id >= kGarSlot0 && id <= kGarSlot0 + 6) || id == TownScreenWindow::kGarrisonPortraitSelector) {
                slot = id == TownScreenWindow::kGarrisonPortraitSelector ? -1 : id - kGarSlot0;
                clicked = garrisonStrip.get();
                other = heroStrip.get();
                ownerHero = t.garrisonHero;
            } else if ((id >= kHeroSlot0 && id <= kHeroSlot0 + 6) || id == TownScreenWindow::kVisitingPortraitSelector) {
                slot = id == TownScreenWindow::kVisitingPortraitSelector ? -1 : id - kHeroSlot0;
                clicked = heroStrip.get();
                other = garrisonStrip.get();
                ownerHero = t.visitingHero;
            } else {
                return MainOriginal(msg);
            }
            if (slot == -1 && msg.qualifier == kModControl) {
                HdExchangeArmies();
                HdResetSelection();
                return kConsume;
            }
            const town::ArmyRef* army = GroupOf(clicked);
            if (clicked->owner != world.NetLocalPlayer() || world.localPlayer != world.currentPlayer || !army)
                return MainOriginal(msg);
            // A selection and Shift onto another slot of the same creature or from an empty one: the original's
            // split.
            if (srcIndex >= 0 && destIndex >= 0 && srcStrip && destStrip && srcStrip->group && destStrip->group &&
                (msg.qualifier & kModShift) && (srcIndex != destIndex || srcStrip != destStrip)) {
                const int src = srcStrip->group->types[srcIndex];
                if (src == destStrip->group->types[destIndex] || src == -1) return MainOriginal(msg);
            }
            town::hdqam::Context c = HdQamContext();
            const int32_t r = town::hdqam::Dispatch(c, msg.qualifier, *army, slot, GroupOf(other), ownerHero, currIndex);
            if (c.refused) world.Refuse(__LINE__);
            if (r != 0) {
                HdResetSelection();
                return kConsume;
            }
        }
    }
    const bool typing = townWindow->hdChatEdit && townWindow->hdChatEdit->hasFocus;
    if (msg.id == kMsgKeyUp && msg.codeX == kHdKeySpace && !typing) {
        // HD's Space: the visiting hero into an empty garrison, the garrison hero out to an empty square, or the two
        // swapped. Not when the key was pressed on the adventure map (it opens the town a hero stands in).
        const bool fromMap = std::exchange(world.hdSpaceFromMap, false);
        if (world.localPlayer == world.currentPlayer && !fromMap) {
            if (t.garrisonHero == -1) {
                if (heroStrip && heroStrip->hero != -1 && HeroOwner(world, heroStrip->hero) == t.owner)
                    MoveHeroToGarrison();
            } else if (t.visitingHero == -1) {
                MoveHeroFromGarrison();
            } else if (heroStrip && garrisonStrip && heroStrip->hero != -1 && garrisonStrip->hero != -1) {
                const int net = world.NetLocalPlayer();
                if (HeroOwner(world, garrisonStrip->hero) == net && HeroOwner(world, heroStrip->hero) == net &&
                    t.owner == net)
                    SwapHeroes();
            }
            HdResetSelection();
        }
        return kConsume;
    }
    if (msg.id == kHdMsgWheel) {
        // Up or down in the town list: the arrows' deselect.
        msg.codeY = msg.codeX < 1 ? TownScreenWindow::kDownArrow : TownScreenWindow::kUpArrow;
        msg.id = kMsgWidget;
        msg.codeX = kEvDeselect;
        msg.qualifier = 0;
        return MainOriginal(msg);
    }
    int r = MainOriginal(msg);
    if (msg.id == kMsgKeyDown) {
        if (msg.codeX == kHdKeyG) {
            // FUN_010cab00: the thieves' guild window (its own count, -1) when HD's count is not 0.
            if (HdThievesGuildTowns(world) != 0) {
                RunThievesGuild(world, -1);
                world.Unknown();
            }
            HdResetSelection();
            r = kConsume;
        } else if (msg.codeX == kHdKeyB) {
            if (world.localPlayer == world.currentPlayer) {
                HdMarket();
                resourceDisplay->Update(true, true);
                HdResetSelection();
            }
            r = kConsume;
        } else if (msg.codeX == kKeyF10) {
            HdExchangeArmies();
            command = -1;
            HdResetSelection();
            r = kConsume;
        }
    }
    return r;
}

// FUN_010ca980 (with FUN_010ca860): the marketplace from any town when the network-local player is the local one and
// has a town with a marketplace (included buildings, the count capped at 10; a -1 id in the list or no such town:
// nothing); the visiting hero trades only in a town with a marketplace.
void TownManager::HdMarket() {
    if (!tw.market || !tw.marketState) {
        world.Refuse(__LINE__);
        return;
    }
    HdMarketplace(world, *tw.marketState, *tw.market, &Town());
}

void HdMarketplace(ScreenWorld& world, town::Market& m, const town::MarketWorld& mw, const game::TownState* town) {
    const map::NewMapGame& g = *world.game;
    m.count = 0;
    if (world.NetLocalPlayer() != world.localPlayer) return;
    m.artifacts = world.game->merchant.data();
    const int count = g.playerTowns[size_t(world.localPlayer)].count;
    if (count < 1) return;
    int n = 0;
    for (int k = 0; k < count; ++k) {
        const std::optional<int8_t> id = HdLocalTown(world, k);
        if (!id || (*id != -1 && (*id < 0 || size_t(*id) >= g.towns.size()))) {
            world.Refuse(__LINE__);
            return;
        }
        if (*id == -1) return;
        if (g.towns[size_t(*id)].builtIncluded & BuildingBit(kMarketplace)) ++n;
    }
    if (n == 0) return;
    m.count = n > 10 ? 10 : n;
    m.hero = town && (town->builtIncluded & BuildingBit(kMarketplace)) ? town->visitingHero : -1;
    m.window = town::kTradeWindow;
    m.source = town::kMarketplace;
    RunMarket(world, m, mw);
}

void HdThievesGuild(ScreenWorld& world) {
    if (HdThievesGuildTowns(world) != 0) RunThievesGuild(world, -1);
}

namespace {
// HD's number of a text (FUN_01005ca0 parses it, FUN_01007a40 gives the first field when it is a number, else 0):
// "+12" is 12, a text with anything else in it 0.
int32_t HdTextNumber(const std::string& s) {
    size_t i = !s.empty() && (s[0] == '+' || s[0] == '-') ? 1 : 0;
    if (i == s.size()) return 0;
    int64_t v = 0;
    for (; i < s.size(); ++i) {
        if (s[i] < '0' || s[i] > '9') return 0;
        v = v * 10 + (s[i] - '0');
        if (v > INT32_MAX) return 0;
    }
    return int32_t(s[0] == '-' ? -v : v);
}
constexpr int kHdPortalLevel = 7;  // the panel's list: the Portal of Summoning after the seven dwellings
constexpr int kHdKeyE = 0x12;
}  // namespace

// FUN_0100f3c0: the level shown in the panel's cell: the levels with a dwelling (included buildings), then the
// Dungeon's Portal of Summoning; -1 none.
int TownManager::HdPanelLevel(int cell) const {
    const game::TownState& t = Town();
    int list[8], n = 0;
    std::fill(std::begin(list), std::end(list), -1);
    for (int i = 0; i < game::kDwellingLevelCount; ++i)
        if (t.builtIncluded & BuildingBit(kDwelling0 + i)) list[n++] = i;
    if ((t.builtIncluded & BuildingBit(kExtra1)) && t.type == kDungeon) list[n] = kHdPortalLevel;
    return list[cell];
}

// FUN_0100c870 (after the original setBonusDisplay): the texts' numbers (the growth) kept for the status line, then
// the texts of HdRefreshAvailable: each text becomes the creatures to recruit of its dwelling, or of the portal when it has a creature.
void TownManager::HdShowAvailable() {
    TownScreenWindow& win = *townWindow;
    for (size_t i = 0; i < hdGrowth.size(); ++i) hdGrowth[i] = HdTextNumber(win.growthBonusText[i]->text);
    HdRefreshAvailable();
}

// FUN_0100c6d0.
void TownManager::HdRefreshAvailable() {
    if (!mod::Current().hd.showAvailable) return;
    const game::TownState& t = Town();
    TownScreenWindow& win = *townWindow;
    for (int i = 0; i < 8; ++i) {
        TextWidget* text = win.growthBonusText[size_t(i)];
        const int level = HdPanelLevel(i);
        if (level == -1) {
            text->SetText("");
        } else if (level == kHdPortalLevel) {
            if (t.portalCreature != -1) text->SetText(std::to_string(int(uint16_t(t.portalCount))).c_str());
        } else {
            const uint8_t dwelling = state.currentDwelling[size_t(level)];
            if (dwelling >= game::kTownCreatureCount) {
                world.Refuse(__LINE__);
                return;
            }
            if (t.builtIncluded & BuildingBit(kDwelling0 + dwelling))
                text->SetText(std::to_string(int(uint16_t(t.recruits[dwelling]))).c_str());
        }
    }
}

// The creature of a level of the panel; nullopt: none, or not reproduced (refused).
std::optional<int> TownManager::HdPanelCreature(int level) const {
    const game::TownState& t = Town();
    if (level == kHdPortalLevel) return t.portalCreature == -1 ? std::nullopt : std::optional<int>(t.portalCreature);
    if (level < 0) return std::nullopt;
    const uint8_t dwelling = state.currentDwelling[size_t(level)];
    if (dwelling >= game::kTownCreatureCount || size_t(t.type) >= std::size(game::kTownCreatures)) {
        world.Refuse(__LINE__);
        return std::nullopt;
    }
    return game::kTownCreatures[t.type][dwelling];
}

namespace {
// HD's texts of its language file (Lang\#en.ini, #ru.ini) from ours (lang/<code>.json); the creature's name is in the
// game's code page already, so it goes in after the conversion. Without the language files: HD's English ones.
std::string HdTownText(const char* key, const char* english) {
    return content::Texts().Find(content::kCoreOwner, key) ? content::CoreGameText(key, {{"creatures", "%s"}, {"count", "%d"}})
                                                           : std::string(english);
}
constexpr int kHdPanelAll = 8;  // hdPanel's last rectangle: the castle's icon
}  // namespace

// FUN_0100f670's mouse moves: "Recruit <creatures>. {Growth: n per week.}" over a cell of the panel, without "Recruit"
// over its number (with Town.ShowAvailableCreatures), HD's hint over the castle's icon.
bool TownManager::HdHoverPanel(const Message& msg) {
    int cell = townWindow->hdPanel.Find(msg.mouseX, msg.mouseY);
    if (cell == kHdPanelAll) {
        // Longer than the manager's text field: HD gives it to the status line alone.
        const std::string text = HdTownText("hd.town.recruitAll", mod::kHdTownRecruitAll);
        Send(*townWindow, kCmdSetText, TownScreenWindow::kStatusText, 0, text.c_str());
        DrawStatusLine();
        return true;
    }
    const bool available = mod::Current().hd.showAvailable;
    bool recruits = true;
    if (available) {
        const int number = townWindow->FindWidget(msg.mouseX, msg.mouseY) - TownScreenWindow::kBonusText0;
        if (number >= 0 && number < int(hdGrowth.size())) cell = number, recruits = false;
    }
    if (cell < 0) return false;
    const int level = HdPanelLevel(cell);
    const std::optional<int> creature = HdPanelCreature(level);
    if (!creature) return false;
    constexpr int kSeveral = 2;  // the creature's plural name
    std::string name = ArmyName(world, *creature, kSeveral);
    if (recruits) name = Vfmt(HdTownText("hd.town.recruit", mod::kHdTownRecruit).c_str(), name.c_str());
    // HD fills these numbers with Town.ShowAvailableCreatures only: without it the line always tells 0.
    const int count = available ? int(hdGrowth[size_t(cell)]) : 0;
    SetStatus(Vfmt((available ? HdTownText("hd.town.growth", mod::kHdTownGrowth)
                              : HdTownText("hd.town.available", mod::kHdTownAvailable)).c_str(),
                   name.c_str(), count));
    ShowText();
    return true;
}

town::hdbuy::Buyer TownManager::HdBuyer() {
    town::hdbuy::Buyer b;
    b.town = &Town();
    b.dwelling = state.currentDwelling;
    b.creatures = world.heroTables ? world.heroTables->creatures : nullptr;
    b.resources = world.game->players[size_t(world.localPlayer)].resources.data();
    if (const town::ArmyRef* army = GroupOf(garrisonStrip.get())) b.army = *army;
    return b;
}

// FUN_0100f670's release over the panel: a cell opens its dwelling's recruit window, Ctrl recruits all the player can
// pay, Alt the same of the plain creature; the castle's icon does it for every dwelling (its own window without a key).
bool TownManager::HdPanelReleased(const Message& msg) {
    const int cell = townWindow->hdPanel.Release(*world.ui, msg.mouseX, msg.mouseY);
    if (cell < 0) return false;
    const bool most = (msg.qualifier & (kModControl | kModAlt)) != 0, upgraded = (msg.qualifier & kModControl) != 0;
    const int level = cell == kHdPanelAll ? 0 : HdPanelLevel(cell);
    if (level == -1) return true;
    const town::hdbuy::Buyer buyer = HdBuyer();
    if ((most || cell == kHdPanelAll) && !buyer.Valid()) {
        world.Refuse(__LINE__);
        return true;
    }
    const bool own = int32_t(buyer.town->owner) == world.localPlayer && world.localPlayer == world.currentPlayer;
    if (cell == kHdPanelAll && !most) {
        RunHdBuyAll(world, buyer);
        world.Unknown();
    } else if (cell == kHdPanelAll) {
        for (int i = town::hdbuy::kLevels - 1; i >= 0 && own; --i) town::hdbuy::RecruitMax(buyer, i, upgraded);
    } else if (most) {
        if (own) town::hdbuy::RecruitMax(buyer, level, upgraded);
    } else if (level == kHdPortalLevel) {
        DoPortalOfSummoning();
        RedrawTownScreen();
    } else if (HdPanelCreature(level) && (Town().builtIncluded & BuildingBit(kDwelling0 + state.currentDwelling[size_t(level)]))) {
        DoRecruit(state.currentDwelling[size_t(level)]);
    }
    resourceDisplay->Update(true, true);
    HdRefreshAvailable();
    HdResetSelection();
    return true;
}

// SoD_SP's HiHook on the town's message handler (its own 0x10007090), over HD's: a click with Shift or Ctrl on a slot whose creature has no
// troops is taken (its split and quick army would start from nothing).
bool TownManager::SodSpEatsClick(const Message& msg) const {
    if (msg.id != kMsgWidget || (msg.codeX != kEvSelect && msg.codeX != kEvDeselect) ||
        !(msg.qualifier & (kModShift | kModControl)))
        return false;
    const game::TownState& t = Town();
    const int32_t *types = nullptr, *counts = nullptr;
    int hero = -1, slot = msg.codeY - kGarSlot0;
    if (slot >= 0 && slot < game::kArmySlotCount) {
        hero = t.garrisonHero;
        types = t.garrisonTypes, counts = t.garrisonCounts;
    } else {
        slot = msg.codeY - kHeroSlot0;
        if (slot < 0 || slot >= game::kArmySlotCount || t.visitingHero < 0) return false;
        hero = t.visitingHero;
    }
    if (hero >= 0) {
        if (size_t(hero) >= world.game->heroes.size()) return false;
        const game::HeroState& h = world.game->heroes[size_t(hero)];
        types = h.armyTypes, counts = h.armyCounts;
    }
    return types[slot] != -1 && counts[slot] < 1;
}

// SoD_SP's LoHook 0x5d45fd (handler 0x10002a10): with A held, a click on a troop of the current player's town upgrades it
// if its upgraded dwelling stands and the player can pay; on a hero's portrait each troop of the army in turn, but
// skeletons (0x38). True: something was upgraded, and the click does nothing else. Single player only.
bool TownManager::SodSpUpgradeClick(int cell) {
    if (!mod::SodSpLoaded() || mod::Multiplayer() || !world.ui->host || !world.ui->host->VirtualKeyHeld('A')) return false;
    map::NewMapGame& g = *world.game;
    game::TownState& t = Town();
    if (world.localPlayer != world.currentPlayer || t.owner != world.currentPlayer) return false;
    map::PlayerState& payer = g.players[size_t(world.currentPlayer)];
    const auto army = [&](int hero, bool garrisoned) -> std::optional<town::ArmyRef> {
        if (hero >= 0 && size_t(hero) < g.heroes.size()) {
            game::HeroState& h = g.heroes[size_t(hero)];
            return town::ArmyRef{h.armyTypes, h.armyCounts};
        }
        if (garrisoned) return town::ArmyRef{t.garrisonTypes, t.garrisonCounts};
        return std::nullopt;
    };
    const auto upgrade = [&](const town::ArmyRef& a, int slot) {
        constexpr int32_t kAnyMapKind = 2;  // upgradedCreatureType 0x47aad0 itself: no Restoration of Erathia check
        const std::vector<game::CreatureInfo>& creatures = *world.heroTables->creatures;
        const int32_t type = a.types[slot];
        if (type < 0 || size_t(type) >= creatures.size()) return false;
        const std::optional<int32_t> to = town::UpgradedCreature(type, kAnyMapKind, creatures);
        if (!to || *to == -1 || creatures[size_t(type)].town != t.type) return false;
        if (!Active(t, kDwellingUpg0 + creatures[size_t(type)].level)) return false;
        const std::optional<bool> pays = town::CanPayUpgrade(a, slot, *to, payer, creatures);
        return pays && *pays && town::ViewArmyResult(a, slot, *to, town::kViewArmyUpgrade, payer, creatures) == 0;
    };
    const bool garrison = cell == TownScreenWindow::kGarrisonPortraitSelector ||
                          (cell >= kGarSlot0 && cell < kGarSlot0 + game::kArmySlotCount);
    const bool all = cell == TownScreenWindow::kGarrisonPortraitSelector || cell == TownScreenWindow::kVisitingPortraitSelector;
    const int slot = cell - (garrison ? kGarSlot0 : kHeroSlot0);
    if (!all && (slot < 0 || slot >= game::kArmySlotCount)) return false;
    const std::optional<town::ArmyRef> a = army(garrison ? t.garrisonHero : t.visitingHero, garrison);
    if (!a) return false;
    bool any = false;
    if (all) {
        for (int i = 0; i < game::kArmySlotCount; ++i)
            if (a->types[i] != content::Raw(content::CreatureId::Skeleton)) any |= upgrade(*a, i);
    } else {
        any = upgrade(*a, slot);
    }
    if (!any) return false;
    ResetStrips();
    RedrawTownScreen();
    return true;
}

int TownManager::MainModes(Message& msg) {
    return mod::Current().hd.extTownMgr ? HdMain(msg) : MainOriginal(msg);
}

// While a chat line is typed, the field stays over the status line the mouse's movement writes.
int TownManager::MainWithChat(Message& msg) {
    const bool redraw = msg.id == kMsgMouseMove && townWindow->hdChatEdit && townWindow->hdChatEdit->hasFocus;
    const int r = MainModes(msg);
    if (redraw && townWindow) townWindow->hdChatEdit->UpdateScreen();
    return r;
}

void TownManager::HdDropSelection() {
    currStrip = srcStrip = destStrip = nullptr;
    currIndex = srcIndex = destIndex = -2;
    for (Strip* strip : {garrisonStrip.get(), heroStrip.get()}) strip->current = -2;
    for (Strip* strip : {garrisonStrip.get(), heroStrip.get()}) strip->DrawIcons(true, -1);
    world.ui->wm->UpdateScreen(0, 0, 800, 600);
}

std::optional<int> TownManager::HdPlusMain(const Message& msg) {
    // A look has its own rule (MainOriginal).
    if (!mod::Current().hd.plus || msg.id != kMsgWidget || world.lookOnly) return std::nullopt;
    enum TownType : int { kInferno = 3, kNecropolis = 4, kStronghold = 6, kConflux = 8 };
    const game::TownState& t = Town();
    const int code = msg.codeY;
    // The buildings that sell to, teach or change the visiting hero, and the town's own trade.
    const bool transformer = code == 0x17 && t.type == kNecropolis;
    const bool acts = code == 0x11 || code == 0xe || code == 0x10 || transformer || (code == 0x15 && t.type == kStronghold) ||
                      (code == 0x16 && t.type == kStronghold) || (code == 0xd && t.type == kConflux) || (code == 7 && t.type == kInferno);
    const bool click = msg.codeX == kEvSelect && acts;
    if (world.localPlayer == world.currentPlayer) {
        if (!click) return std::nullopt;
        // Another player's (an ally's) hero visits, or the transformer of another's town: nothing.
        if (t.visitingHero != -1) {
            if (HeroOwner(world, t.visitingHero) != world.localPlayer) return kConsume;
        } else if (transformer && int8_t(t.owner) != world.localPlayer) {
            return kConsume;
        }
        return std::nullopt;
    }
    if (code < 0) return std::nullopt;
    if (code < game::kBuildingCount) {
        const uint32_t dx = uint32_t(msg.mouseX - townWindow->x), dy = uint32_t(msg.mouseY - townWindow->y);
        if (dx >= uint32_t(townWindow->width) || dy >= uint32_t(townWindow->height)) return std::nullopt;
    }
    if (!click) return std::nullopt;
    HdDropSelection();
    return kConsume;
}

// HD's hook on townManager::main, then the pack ExchangeHeroesCastle's around it (0x10001000): after the handler, the
// E key's release with a garrison and a visiting hero opens their meeting, the strips reset and the town redrawn. It is
// an option of our mod (h3/mod/our_mod.h), whose button does the same.
int TownManager::Main(Message& msg) {
    if (mod::SodSpLoaded() && SodSpEatsClick(msg)) return kConsume;  // SoD_SP's hook is the outermost
    // HD+'s hook lies outside HD.TE's and HD.SoD's, inside the ExchangeHeroesCastle pack's.
    const std::optional<int> plus = HdPlusMain(msg);
    const int r = plus ? *plus : MainWithChat(msg);
    const bool key = msg.id == kMsgKeyUp && msg.codeX == kHdKeyE;
    const bool button = msg.id == kMsgWidget && msg.codeX == kEvDeselect && msg.codeY == ExchangeButton::kId;
    if (r == 0 || !(key || button) || !ExchangeAllowed()) return r;
    if (!tw.heroSwap) {
        world.Refuse(__LINE__);
        return r;
    }
    ExchangeHeroes();
    return kConsume;
}

bool TownManager::ExchangeAllowed() const {
    const game::TownState& t = Town();
    return mod::Current().ours.exchangeHeroes && !world.lookOnly && t.garrisonHero != -1 && t.visitingHero != -1;
}

void TownManager::ExchangeHeroes() {
    const game::TownState& t = Town();
    tw.heroSwap(t.garrisonHero, t.visitingHero);
    world.Unknown();
    ResetStrips();
    RedrawTownScreen();
}

bool TownManager::ShowExchangeButton() {
    ExchangeButton* button = townWindow->exchangeButton;
    return button && button->Show(mod::Current().ours.exchangeHeroes, ExchangeAllowed());
}

Window::Whose TownScreenWindow::OriginalPlace(int& px, int& py) const {
    return ResourceDisplay::PlacesOf(ui, false, ResourceDisplay::HdBar::kTown).ToOriginal(px, py);
}
void TownScreenWindow::PlaceHere(int& px, int& py) const { ResourceDisplay::PlacesOf(ui, false, ResourceDisplay::HdBar::kTown).ToHere(px, py); }

}  // namespace h3::ui::screens
