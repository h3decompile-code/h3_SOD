// The adventure manager's input (see adv_manager.h). Checked against the instructions of the GOG exe: where homm3-decomp's
// source and the exe differ, the exe wins (noted at the place).
#include "h3/adv/adv_manager.h"

#include <algorithm>
#include "h3/map/player_record.h"
#include "h3/adv/adv_ids.h"
#include "h3/adv/hd_adv_input.h"
#include "h3/adv/sodsp_adv_input.h"

#include "h3/game/player_did.h"
#include "h3/game/victory.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"
#include "h3/ui/layout.h"

namespace h3::adv {

namespace {

constexpr int kKeyEscape = 0x01, kKeyT = 0x14, kKeyI = 0x17, kKeyP = 0x19, kKeyEnter = 0x1c, kKeyS = 0x1f, kKeyD = 0x20,
              kKeyL = 0x26, kKeyV = 0x2f, kKeyN = 0x31, kKeySpace = 0x39;
// The keypad (the arrows share its scan codes): the direction of each key, 0 up then clockwise.
constexpr int kKeypad[8] = {0x48, 0x49, 0x4d, 0x51, 0x50, 0x4f, 0x4b, 0x47};
// g_normalDirTable 0x678150.
constexpr int8_t kDirTable[8][2] = {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}};
constexpr int kDialogAccept = 0x7805, kDialogOkCancel = 2;  // the answer; the kind of dialog
constexpr int kTextRestart = 68, kTextQuit = 69;             // genrltxt.txt: "are you sure"
constexpr int kScenInfoRestart = 0x6f;  // SYSOPT_COMMAND_111: the scenario info's and the options' restart button
constexpr int kWidgetUpdateDimmed = 0x4008;
constexpr int kMoveButtonStatus = 5;    // WIDGET_SET_STATUS
constexpr int kModControlKeys = 0xc;
using content::ObjectType;
using content::Raw;
constexpr int kObjectGarrison = Raw(ObjectType::Garrison), kObjectHero = Raw(ObjectType::Hero),
              kObjectMonster = Raw(ObjectType::Monster), kObjectShipyard = Raw(ObjectType::Shipyard),
              kObjectTown = Raw(ObjectType::Town);
constexpr int kObjectAnchor = Raw(ObjectType::AnchorPoint);  // the trigger cell type SPACE does not visit
constexpr int kMapSmall = 36, kMapMedium = 72, kMapLarge = 108;  // the map sides S, M, L (the radar's scale)

map::PlayerState& Player(const AdvInputWorld& w, int32_t p) { return w.game->players[size_t(p & 7)]; }

// HD+'s HiHook on advManager::main (handler 0x0109d7e0): Space does nothing for a hero on the entrance of a
// town of nobody or of another team that no hero visits and that has troops (its garrison hero's, else its own).
bool HdSpaceStays(const AdvInputWorld& w) {
    const int32_t hero = w.game->players[size_t(w.localPlayer & 7)].currentHero;
    if (hero < 0 || size_t(hero) >= w.game->heroes.size()) return false;
    const game::HeroState& h = w.game->heroes[size_t(hero)];
    for (const game::TownState& t : w.game->towns) {  // game::getTownId ENG 0x4bb530: the first at the point
        if (uint8_t(t.x) != h.x || uint8_t(t.y) != h.y || uint8_t(t.z) != h.z) continue;
        if (t.visitingHero != -1) return false;
        constexpr uint32_t kHeaderTeams = 0x0d;  // mapInfo +0x0d: the players' team bytes
        const auto team = [&w](int32_t p) { return w.game->map.header.U8(kHeaderTeams + uint32_t(p)); };
        if (t.owner != -1 && team(h.owner) == team(t.owner)) return false;
        const bool garrisoned = t.garrisonHero >= 0 && size_t(t.garrisonHero) < w.game->heroes.size();
        const int32_t* types = garrisoned ? w.game->heroes[size_t(t.garrisonHero)].armyTypes : t.garrisonTypes;
        return std::any_of(types, types + game::kArmySlotCount, [](int32_t type) { return type != -1; });
    }
    return false;
}

// playerData::isLocalHuman GOG 0x4bad80 of player p (false outside 0..7).
bool IsLocalHuman(const AdvInputWorld& w, int32_t p) {
    return p >= 0 && p < 8 && w.game->players[size_t(p)].human && w.isLocal[size_t(p)];
}
// hideRoute's guard: the local human, or the debug view of the AI's moves.
bool RouteOwner(const AdvInputWorld& w) {
    return IsLocalHuman(w, w.currentPlayer) || (w.debugLevel && w.aiHeroMoveActive);
}

game::HeroState* Hero(const AdvInputWorld& w, int32_t id) {
    if (id < 0 || size_t(id) >= w.game->heroes.size()) return nullptr;
    return &w.game->heroes[size_t(id)];
}

const char* General(const AdvInputWorld& w, size_t row) {
    return w.general && row < w.generalCount && w.general[row] ? w.general[row] : "";
}

bool Valid(const AdvInputWorld& w, uint32_t p) {  // type_point::isValid
    const int x = PointX(p), y = PointY(p);
    return x >= 0 && x < w.mapWidth && y >= 0 && y < w.mapHeight;
}

// getCell(point): the cell of a valid point, else the first cell (the map's cells pointer). The index runs over the
// map's square size, as the exe's (z·size + y)·size + x.
int32_t CellIndex(const AdvInputWorld& w, uint32_t p) {
    if (!Valid(w, p)) return 0;
    const int32_t size = w.game->map.map.body.size;
    return (PointZ(p) * size + PointY(p)) * size + PointX(p);
}

const map::MapCell* Cell(const AdvInputWorld& w, int32_t index) {
    const std::vector<map::MapCell>& cells = w.game->map.map.body.cells;
    if (index < 0 || size_t(index) >= cells.size()) return nullptr;
    return &cells[size_t(index)];
}

// getMapExtra GOG 0x4f79b0, unchecked in the original. nullopt: past the vision array (heap not modelled).
std::optional<uint16_t> MapExtra(const AdvInputWorld& w, uint32_t p) {
    const std::vector<uint8_t>& t = w.game->map.map.body.tileVision;
    const int64_t i = (int64_t(w.mapHeight) * PointZ(p) + PointY(p)) * w.mapWidth + PointX(p);
    if (i < 0 || size_t(i) * 2 + 1 >= t.size()) return std::nullopt;
    return uint16_t(t[size_t(i) * 2] | t[size_t(i) * 2 + 1] << 8);
}

// The view's centre (getMapCenter: the origin + (9, 8)).
uint32_t MapCenter(const AdvInputState& s) {
    return MakePoint(PointX(s.radarOrigin) + ui::Layout().viewCX, PointY(s.radarOrigin) + ui::Layout().viewCY, PointZ(s.radarOrigin));
}

void CompleteDraw(const AdvInputState& s, AdvInputHost& host) {  // completeDraw(0)
    // host: CompleteDraw - advManager::completeDraw GOG 0x40f3f0 (the radar origin's x, y, z, 0, 1)
    host.CompleteDraw(PointX(s.radarOrigin), PointY(s.radarOrigin), PointZ(s.radarOrigin), false, true);
}

// The player's heroes array (+0x08, 8 entries) read unchecked; past it the record's next fields (+0x28 the tavern
// heroes, ...: map::PlayerHeroAt). nullopt: unknown memory (the shipyards' vector at +0x8c).
std::optional<int32_t> PlayerHero(const map::PlayerState& p, int player, int index) {
    return map::PlayerHeroAt(p.heroes, player, index);
}

void Terminate(ui::Message& msg) {
    msg.id = ui::kMsgExecutive;
    msg.codeX = 1;  // EXECUTIVE_COMMAND_TERMINATE_LOOP
}

}  // namespace

int CommandOfKey(int scanCode) {
    switch (scanCode) {
    case kKeyN: return kGameCommandNewGame;
    case kKeyL: return kGameCommandLoadGame;
    case kKeyEscape: return kGameCommandMainMenu;
    default: return -1;
    }
}

int32_t NextTown(const map::NewMapGame& g, int32_t p, int32_t currentPlayer) {
    const map::PlayerTowns& pt = g.playerTowns[size_t(p & 7)];
    if (pt.count <= 0) return -1;
    const int32_t current = g.players[size_t(currentPlayer & 7)].currentTown;
    if (current == -1) return pt.towns[0];
    // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
    for (int i = 0; i < pt.count; ++i) {
        const std::optional<int8_t> town = map::PlayerTownAt(pt.towns, p & 7, i);
        if (!town) return kTownListRefused;
        if (current == *town) {
            const std::optional<int8_t> next = map::PlayerTownAt(pt.towns, p & 7, (i + 1) % pt.count);
            return next ? int32_t(*next) : kTownListRefused;
        }
    }
    return -1;
}

void UpdateScreen(AdvInputState& s, AdvInputHost& host, bool runsWhenPaused) {
    host.WmUpdateScreen(0, ui::ScreenLayout::kMapShownY, ui::Layout().MapShownW(), ui::Layout().MapShownH());
    const uint32_t now = host.Time();
    if (int32_t(now - s.animationTimer) >= 0 && (s.animCtrPaused != 0) == runsWhenPaused) {
        ++s.animCtr;
        const int32_t elapsed = int32_t(now - s.animationTimer);
        s.animationTimer += uint32_t(elapsed > 180 ? elapsed : 180);
    }
    host.ProcessMessage();
}

void HideRoute(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, bool updateScreen, bool removeTarget,
               bool changeButton, bool runsWhenPaused) {
    if (!RouteOwner(w)) return;
    if (changeButton) host.Broadcast(ui::kMsgWidget, kMoveButtonStatus, kAdvMoveId, kWidgetUpdateDimmed);
    if (removeTarget) {
        const int32_t id = Player(w, w.currentPlayer).currentHero;
        if (id != -1)
            if (game::HeroState* h = Hero(w, id)) h->destX = h->destY = -1;
    }
    if (!s.showRoute) return;
    s.showRoute = 0;
    if (!updateScreen) return;
    CompleteDraw(s, host);
    UpdateScreen(s, host, runsWhenPaused);
}

void CheckDimNextHeroBut(const AdvInputWorld& w, AdvInputHost& host) {
    if (IsLocalHuman(w, w.currentPlayer) && host.HasMobileHero(w.currentPlayer))
        host.WidgetClearStatus(kAdvNextHeroId, kWidgetUpdateDimmed);
    else
        host.WidgetSetStatus(kAdvNextHeroId, kWidgetUpdateDimmed);
}

void ForceNewHover(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host) {
    if (!IsLocalHuman(w, w.currentPlayer)) return;
    int x = 0, y = 0;
    host.MouseCoords(x, y);
    s.lastHoverX = -1;
    host.ProcessHover(x, y);
}

// HD.UI.Ext.AdvMgr bit 1.
static bool HdManager() { return mod::Current().hd.extAdvMgr; }

int AdvMain(AdvInputState& s, AdvInputWorld& w, AdvInputHost& host, ui::Message& msg) {
    // HD+'s HiHook on the whole function (0x408710): nothing at all happens for such a Space.
    if (mod::HdMapRules() && msg.id == ui::kMsgKeyDown && msg.codeX == kKeySpace && w.localPlayer == w.currentPlayer &&
        HdSpaceStays(w)) {
        mod::NoteChange("HD+: Space at a defended town");
        return 0;
    }
    if (s.status == 2) return 0;
    if (HdManager() && HdMouse(host, msg)) return 0;
    if (w.gameOver) {
        Terminate(msg);
        return ui::kForward;
    }
    // Inlined here: CTurnDuration::isExpired GOG 0x557aa0 (the host's TurnDuration::IsExpired, read into turnExpired)
    if (w.turnExpired) {
        host.TurnExpiredDialog(General(w, 202));
        host.ClearTurnDuration();
        host.NextPlayer();
        return 0;
    }
    if (w.netMsgHandler) host.CheckHandleNet();
    const bool solo = w.goSolo && w.netLocalGamePos == w.soloPos;
    if ((!w.game->players[size_t(w.currentPlayer & 7)].human || solo) && (!w.remoteOn || game::IsLastHuman(*w.game, w.localPlayer) || solo)) {
        map::PlayerState& cur = Player(w, w.currentPlayer);
        if (solo) {
            cur.human = 0;
            w.isLocal[size_t(w.currentPlayer & 7)] = 0;
        }
        host.DoAI(w.netLocalGamePos);  // host: DoAI — philAI::doAI GOG 0x525e80
        if (solo) {
            cur.human = 1;
            w.isLocal[size_t(w.currentPlayer & 7)] = 1;
            if (!w.remoteOn) s.mapVisibilityBit = 0xff;
        }
        host.NextPlayer();  // host: NextPlayer — game::nextPlayer GOG 0x4c6fe0
        return ui::kConsume;
    }
    if (w.foregroundApp) host.CheckScreenScroll();
    if (!w.noSound && w.musicVolume && s.forceSwitchMusic &&
        int32_t(host.Time() - s.forceSwitchMusic) > 6000) {
        s.forceSwitchMusic = 0;
        host.SwitchAmbientMusic(w.terrainMusic ? w.terrainMusic[s.lastTerrain] : 0);
        host.SetEnvironmentOrigin(MapCenter(s), 1);
    }
    int result = ui::kConsume;
    s.exitFlag = false;
    int32_t eventCell = -1;
    uint32_t triggerPoint = 0;  // the original's is uninitialized; every path that sets a cell sets it
    switch (msg.id) {
    case ui::kMsgNone: {
        const uint32_t timer = s.animationTimer;
        if (int32_t(host.Time() - timer) >= 0) {
            s.cursorFrameCount = 0;
            CompleteDraw(s, host);
            UpdateScreen(s, host);
        }
        break;
    }
    case ui::kMsgKeyDown: {
        const int key = msg.codeX;
        if (mod::SodSpLoaded())
            if (const std::optional<int> done = SodSpKeyBefore(s, w, host, msg)) {
                result = *done;
                break;
            }
        result = ProcessKeyPress(s, w, host, msg, triggerPoint, eventCell);
        if (result != 0 && HdManager()) HdKeyPressed(w, host, msg);
        if (mod::Current().hd.suits) HdSuitKey(w, host, msg);
        // SoD_SP's hook of the call was put last: it is around HD's, its end sees the hero in the new costume
        if (mod::SodSpLoaded()) SodSpKeyAfter(s, w, host, key);
        break;
    }
    case ui::kMsgMouseMove:
        result = host.ProcessHover(msg.mouseX, msg.mouseY);
        break;
    case ui::kMsgWidget:
        if (msg.codeX == ui::kEvSelect) {
            SodSpPanelSelect panel(s, w, msg);
            if (panel.Eats()) return 0;
            result = ProcessSelect(s, w, host, msg, triggerPoint, eventCell);
            panel.After(s, host);
        } else if (msg.codeX == ui::kEvDeselect) {
            if (!(msg.qualifier & ui::kModRight)) result = ProcessDeSelect(s, w, host, msg, triggerPoint, eventCell);
        } else if (msg.codeX == ui::kEvRightSelect) {
            if ((msg.qualifier & ui::kModRight) && !(HdManager() && HdRightSelect(s, w, host, msg)) &&
                !host.ProcessRightSelect(msg))
                result = ProcessSelect(s, w, host, msg, triggerPoint, eventCell);
        }
        break;
    default:
        break;
    }
    if (s.refused) return result;
    if (eventCell != -1) host.DoEvent(eventCell, triggerPoint);
    if (w.gameOver || s.exitFlag) {
        Terminate(msg);
        return ui::kForward;
    }
    return result;
}

int ProcessKeyPress(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg,
                    uint32_t& triggerPoint, int32_t& eventCell) {
    if (w.chatHasFocus) return 0;
    map::PlayerState& local = Player(w, w.localPlayer);
    const bool waiting = !IsLocalHuman(w, w.currentPlayer);
    game::HeroState* currHero = local.currentHero != -1 ? Hero(w, local.currentHero) : nullptr;
    if (local.currentHero != -1 && !currHero) {
        s.refused = "processKeyPress: the local player's hero past the heroes";
        return 1;
    }
    int moveDir = -1;
    for (int d = 0; d < 8; ++d)
        if (msg.codeX == kKeypad[d]) {
            if (msg.qualifier & kModControlKeys) {
                host.ScreenScroll(d, 0);
                return 1;
            }
            moveDir = d;
        }
    switch (msg.codeX) {
    case kKeySpace: {
        if (!currHero || waiting) break;
        if (!s.curHeroMobile) {
            HideRoute(s, w, host, true, false, true);
            host.SetHeroContext(local.currentHero, 0, false, true);
        }
        const uint32_t at = MakePoint(currHero->x, currHero->y, currHero->z);
        // Inlined here: NewfullMap::zCell GOG 0x408770 (getCell's cell index of the hero's point).
        const int32_t index = CellIndex(w, at);
        const map::MapCell* cell = Cell(w, index);
        if (!cell) {
            s.refused = "processKeyPress: SPACE on a cell past the map";
            return 1;
        }
        if (!(cell->flags & cell_flag::kTrigger)) break;
        if (cell->objectType == kObjectAnchor) break;
        host.DoEvent(index, at);
        return 1;
    }
    case kKeyD:
        if (waiting) break;
        if (Player(w, w.currentPlayer).currentHero == -1) break;
        host.ProcessSearch(-1, -1, -1);
        return 1;
    case kKeyP:
        host.ViewPuzzle();
        return 1;
    case kKeyV:
        host.ViewWorld(0, 0);
        return 1;
    case kKeyN:
    case kKeyL:
        // host: IsMultiplayer — game::isMultiplayer GOG 0x4cec90 (g_remoteOn or hot seat).
        if (host.IsMultiplayer()) break;
        if (host.NormalDialog(General(w, msg.codeX == kKeyN ? kTextRestart : kTextQuit), kDialogOkCancel) != kDialogAccept) break;
        s.exitFlag = true;
        s.gameCommand = msg.codeX == kKeyN ? kGameCommandNewGame : kGameCommandLoadGame;
        return 1;
    case kKeyEscape: {
        host.VideoPause();
        const int32_t r = host.NormalDialog(General(w, 70), 2);
        host.VideoResume();
        if (r != kDialogAccept) break;
        s.exitFlag = true;
        s.gameCommand = kGameCommandMainMenu;
        return 1;
    }
    case kKeyS:
        host.SaveGame(false);
        return 1;
    case kKeyI:
        host.SetPointer(0, 1);
        if (host.ShowScenInfo() != kScenInfoRestart) break;
        if (host.NormalDialog(General(w, kTextRestart), kDialogOkCancel) != kDialogAccept) break;
        s.gameCommand = kGameCommandQuit;
        s.exitFlag = true;
        return 1;
    case kKeyT: {
        const int32_t town = host.NextTown(w.localPlayer);
        if (town == kTownListRefused) {
            s.refused = "processKeyPress: the next town past the town list (unknown memory)";
            return 1;
        }
        if (town == -1) break;
        if (!waiting) HideRoute(s, w, host, true, false, true);
        host.SetTownContext(town, waiting, true);
        return 1;
    }
    case kKeyEnter:
        if (local.currentTown != -1) {
            s.advCommand = kAdvCommandViewTown;
            host.DoAdvCommand(triggerPoint);
            return 1;
        }
        if (local.currentHero == -1) break;
        if (s.curHeroMobile) {
            s.advCommand = kAdvCommandViewHero;
            host.DoAdvCommand(triggerPoint);
            return 1;
        }
        if (!waiting) HideRoute(s, w, host, true, false, true);
        host.SetHeroContext(local.currentHero, 0, waiting, true);
        return 1;
    default:
        break;
    }
    if (moveDir < 0 || waiting) return 1;
    // The keypad's step (the current player's current hero).
    const int32_t id = Player(w, w.currentPlayer).currentHero;
    if (id == -1) return 1;
    game::HeroState* walker = Hero(w, id);
    if (!walker) {
        s.refused = "processKeyPress: the current hero past the heroes";
        return 1;
    }
    if (!host.ValidMove(id, moveDir)) return 1;
    HideRoute(s, w, host, true, true, true);
    host.HidePointer();
    walker->destX = walker->x + kDirTable[moveDir][0];
    walker->destZ = walker->z;
    walker->destY = walker->y + kDirTable[moveDir][1];
    uint32_t walkTrigger = 0;
    eventCell = host.MoveHero(moveDir, true, walkTrigger);
    host.UpdateHeroLocator(-1, 1, 1);
    host.ShowPointer(1);
    host.SwitchAmbientMusic(w.terrainMusic ? w.terrainMusic[s.lastTerrain] : 0);
    if (eventCell != -1) {
        host.StopCursor(true);
        host.DoEvent(eventCell, walkTrigger);
        eventCell = -1;
    }
    s.seedingValid = 0;  // reseed(0, 0)
    ForceNewHover(s, w, host);
    host.UpdBottomView(1, 1, 1);
    // checkDimHero.
    if (!IsLocalHuman(w, w.currentPlayer)) return 1;
    const int32_t now = Player(w, w.currentPlayer).currentHero;
    if (now == -1) return 1;
    if (host.IsMobile(now)) return 1;
    host.ShowRoute(1, 0, 0);
    host.UpdateHeroLocators(-1, 1, 1);
    CheckDimNextHeroBut(w, host);
    return 1;
}

int ProcessSelect(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg,
                  uint32_t& triggerPoint, int32_t& eventCell) {
    map::PlayerState& local = Player(w, w.localPlayer);
    const bool waiting = !IsLocalHuman(w, w.currentPlayer);
    const int id = msg.codeY;
    if (HdManager() && HdSelect(s, w, host, msg)) return 1;
    const ui::AdvLists& lists = ui::Lists();
    if (const int slot = std::max(lists.PortraitSlot(id), lists.LocatorSlot(id)); slot >= 0) {
        const std::optional<int32_t> read = PlayerHero(local, w.localPlayer, w.topHero + slot);
        if (slot < local.heroCount && !read) {
            s.refused = "processSelect: the hero button's slot past the hero list (unknown memory)";
            return 1;
        }
        const int32_t hero = read.value_or(-1);
        if (slot < local.heroCount) {
            if (hero == local.currentHero) {
                s.advCommand = kAdvCommandViewHero;
                host.DoAdvCommand(triggerPoint);
            } else {
                host.SetHeroContext(hero, 0, waiting, true);
            }
        }
    } else if (const int line = lists.TownSlot(id); line >= 0) {
        // No check against the town count: an empty button acts on the list's next byte.
        const int index = w.topTown + line;
        const map::PlayerTowns& pt = w.game->playerTowns[size_t(w.localPlayer & 7)];
        const std::optional<int8_t> read = map::PlayerTownAt(pt.towns, w.localPlayer & 7, index);
        if (!read) {
            s.refused = "processSelect: the town button's slot past the town list (unknown memory)";
            return 1;
        }
        const int32_t town = *read;
        if (!waiting) HideRoute(s, w, host, true, false, true, HdManager());  // (HD_SOD 0x0101cbf4)
        if (town == local.currentTown) {
            s.advCommand = kAdvCommandViewTown;
            eventCell = host.DoAdvCommand(triggerPoint);
        } else {
            host.SetTownContext(town, waiting, true);
        }
    } else if (id == kAdvMapId || id == kAdvChatTextId) {
        ProcessMapSelect(s, w, host, msg, triggerPoint, eventCell);
    } else if (id == kAdvRadarId) {
        ProcessRadarSelect(s, w, host, msg);
    }
    if (s.refused) return 1;
    if ((msg.qualifier & ui::kModRight) && id >= kAdvHelpFirstId && id <= kAdvHelpLastId) host.NormalDialog(General(w, 110), 4);
    return 1;
}

// HD's five buttons beside its long lists (HD_SOD 0x0101bef0): the adventure options' actions without its window.
static bool ProcessSmallButton(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, int id) {
    const bool ownTurn = w.localPlayer == w.currentPlayer;
    switch (id) {
    case kAdvHdViewWorldId: host.ViewWorld(0, 0); return true;
    case kAdvHdReplayId:
        if (ownTurn) host.ReplayEvents();
        return true;
    case kAdvHdPuzzleId: host.ViewPuzzle(); return true;
    case kAdvHdDigId:
        if (ownTurn) host.ProcessSearch(-1, 0, 0);
        return true;
    case kAdvHdScenarioInfoId:
        if (host.ShowScenInfo() == kScenInfoRestart && host.NormalDialog(General(w, kTextRestart), kDialogOkCancel) == kDialogAccept) {
            s.gameCommand = kGameCommandQuit;
            s.exitFlag = true;
        }
        return true;
    }
    return false;
}

int ProcessDeSelect(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg,
                    uint32_t& triggerPoint, int32_t& eventCell) {
    map::PlayerState& local = Player(w, w.localPlayer);
    const bool waiting = !IsLocalHuman(w, w.currentPlayer);
    const int id = msg.codeY;
    if (HdManager() && HdDeSelect(s, w, host, msg)) return 1;
    if (ui::Lists().Long() && ProcessSmallButton(s, w, host, id)) return 1;
    switch (id) {
    case kAdvQuestLogId:
        host.QuestLog(w.localPlayer);
        break;
    case kAdvHeroUpId:
    case kAdvHeroDownId:
        host.DoHeroKnob(id == kAdvHeroUpId);
        break;
    case kAdvTownUpId:
    case kAdvTownDownId:
        host.DoTownKnob(id == kAdvTownUpId);
        break;
    case kAdvSleepId: {
        if (local.currentHero == -1) break;
        game::HeroState* sleeper = Hero(w, local.currentHero);
        if (!sleeper) {
            s.refused = "processDeSelect: the sleeping hero past the heroes";
            return 1;
        }
        {
            const game::Doing doing(game::Did::kSleep, local.currentHero);
            sleeper->isSleeping = !sleeper->isSleeping;
        }
        if (sleeper->isSleeping) {
            if (!waiting) HideRoute(s, w, host, true, false, true);
            host.SetHeroContext(host.NextHero(w.localPlayer), 0, waiting, true);
            sleeper = local.currentHero == -1 ? nullptr : Hero(w, local.currentHero);
            if (!sleeper) {  // the exe reads the flag through a null hero
                s.refused = "processDeSelect: SLEEP left no current hero";
                return 1;
            }
        }
        host.SetSleepImage(sleeper->isSleeping);
        CheckDimNextHeroBut(w, host);
        break;
    }
    case kAdvMoveId:
        s.advCommand = kAdvCommandWalkRoute;
        eventCell = host.DoAdvCommand(triggerPoint);
        break;
    case kAdvAdventureOptionsId:
        if (host.AdventureOptions() == kScenInfoRestart && host.NormalDialog(General(w, kTextRestart), kDialogOkCancel) == kDialogAccept) {
            s.gameCommand = kGameCommandQuit;
            s.exitFlag = true;
        }
        break;
    case kAdvSystemOptionsId:
        s.exitFlag = host.SystemOptions();
        break;
    case kAdvEndTurnId:  // host: NextPlayer — game::nextPlayer GOG 0x4c6fe0
        // (HD+, 0x409c84 and 0x409d68 below: the watched player's heroes)
        if (!w.tutorial && host.HasMobileHero(mod::ShownPlayer(w.currentPlayer, w.curWatchPlayer)) && w.moveReminder) {
            if (host.NormalDialog(General(w, 56), kDialogOkCancel) == kDialogAccept) host.NextPlayer();
        } else {
            host.NextPlayer();
        }
        break;
    case kAdvNextHeroId:
        if (!waiting) HideRoute(s, w, host, true, false, false);
        host.SetHeroContext(host.NextHero(mod::ShownPlayer(w.currentPlayer, w.curWatchPlayer)), 0, waiting, true);
        break;
    case kAdvKingdomOverviewId: {
        if (w.lowMemory) host.SetEnvironmentOrigin(MakePoint(-1, -1, 0), 1);
        host.TrimLoopingSounds(0);
        int32_t action = 0, town = -1;
        host.Overview(action, town);
        bool fadeOut = true;
        if (action == 2) {
            host.DemobilizeCurrHero(false, true);
            host.ShowPointer(1);
            host.SetPointer(0, 1);
            host.ViewTown(town, 1);
            fadeOut = false;
        } else if (w.lowMemory) {
            host.SetEnvironmentOrigin(MapCenter(s), 1);
        }
        host.RedrawAdvScreen(1, 0);
        if (fadeOut) host.FadeScreen(0, 4, 0);
        break;
    }
    case kAdvCastSpellId:
        host.CheckCastSpell();
        break;
    case kAdvElevationToggleId:
        if (w.levels > 1) {
            host.DemobilizeCurrHero(false, true);
            const int z = 1 - PointZ(s.radarOrigin);
            s.radarOrigin = MakePoint(PointX(s.radarOrigin), PointY(s.radarOrigin), z);
            host.SetElevationToggleImage(PointZ(s.radarOrigin));
            host.RedrawAdvScreen(1, 0);
        }
        break;
    default:
        break;
    }
    if (s.refused) return 1;
    if (id >= kAdvHelpFirstId && id <= kAdvHelpLastId) {
        // overrideBottomView: the status window's views cycle.
        int32_t next;
        if (s.bottomViewOverride == 2)
            next = 1;
        else if (s.bottomViewOverride != 0)
            next = 0;
        else if (s.bottomViewType == 2)
            next = 1;
        else
            next = 2;
        s.bottomViewOverride = next;
        if (next != 0) s.bottomViewDeadline = host.Time() + 3000;
        host.UpdBottomView(1, 1, 1);
    }
    return 1;
}

void ProcessMapSelect(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg,
                      uint32_t& triggerPoint, int32_t& eventCell) {
    const int32_t bit = int32_t(1u << (w.localPlayer & 31));
    map::PlayerState& local = Player(w, w.localPlayer);
    const uint32_t hover = s.lastMapHover;
    if (!Valid(w, hover)) return;
    s.lastHoverX = PointX(hover) - PointX(s.radarOrigin);
    s.lastHoverY = PointY(hover) - PointY(s.radarOrigin);
    const std::optional<uint16_t> extra = MapExtra(w, hover);
    if (!extra) {
        s.refused = "processMapSelect: the vision word of a level past the map";
        return;
    }
    const bool visible = (*extra & bit) != 0;
    const int32_t cellIndex = CellIndex(w, hover);
    const map::MapCell* cell = Cell(w, cellIndex);
    if (!cell) {
        s.refused = "processMapSelect: a cell past the map";
        return;
    }
    if (msg.qualifier & ui::kModRight) {
        if (!visible) {
            host.QuickInfo(s.lastHoverX, s.lastHoverY, PointZ(hover));
            return;
        }
        int32_t type, index;
        const int32_t currHero = Player(w, w.currentPlayer).currentHero;
        if (w.currentPlayer == w.localPlayer && s.lastHoverX == ui::Layout().viewCX && s.lastHoverY == ui::Layout().viewCY && currHero != -1 &&
            s.curHeroMobile) {
            type = kObjectHero;
            index = currHero;
        } else {
            type = cell->objectType;
            index = int32_t(cell->setup);
            if (mod::SodSpLoaded() && host.SodSpDialog(cellIndex)) return;  // SoD_SP's hook 0x40a6dd
        }
        switch (type) {
        case kObjectHero:
            if (mod::SodSpLoaded() && (host.KeysHeld() & ui::kModControl)) {
                host.SodSpBiography(index);
                return;
            }
            host.HeroQuickView(index, s.lastHoverX * 32, s.lastHoverY * 32, true);
            return;
        case kObjectGarrison:
            host.GarrisonQuickView(index, s.lastHoverX * 32, s.lastHoverY * 32);
            return;
        case kObjectTown:
            host.TownQuickView(index, s.lastHoverX * 32, s.lastHoverY * 32, true);
            return;
        case kObjectMonster:
            host.MonsterQuickView(cellIndex, s.lastHoverX, s.lastHoverY);
            return;
        default:
            host.QuickInfo(s.lastHoverX, s.lastHoverY, PointZ(hover));
            return;
        }
    }
    if (!visible) return;
    game::HeroState* currHero = nullptr;
    bool heroMobile = false;
    if (local.currentHero != -1) {
        currHero = Hero(w, local.currentHero);
        if (!currHero) {
            s.refused = "processMapSelect: the local player's hero past the heroes";
            return;
        }
        heroMobile = host.IsMobile(local.currentHero);
    }
    if (currHero && currHero->z == PointZ(hover)) {
        if (currHero->x == PointX(hover) && currHero->y == PointY(hover)) {
            s.advCommand = kAdvCommandViewHero;
            host.DoAdvCommand(triggerPoint);
            return;
        }
        const bool search = host.HasSearchArray();
        if (IsLocalHuman(w, w.currentPlayer) && search && host.PathVisited(hover)) {
            if (!heroMobile || (msg.qualifier & kModControlKeys) ||
                (w.showRouteOption && (currHero->destX != PointX(hover) || currHero->destY != PointY(hover)))) {
                currHero->destX = PointX(hover);
                currHero->destY = PointY(hover);
                currHero->destZ = int16_t(PointZ(hover));
                host.ShowRoute(1, 1, 1);
                return;
            }
        }
        eventCell = host.DoAdvCommand(triggerPoint);
        return;
    }
    const int32_t myPos = w.localPlayer;
    const int32_t type = cell->objectType;
    const int32_t index = int32_t(cell->setup);
    if (type == kObjectHero) {
        if (index == local.currentHero) {
            s.advCommand = kAdvCommandViewHero;
            host.DoAdvCommand(triggerPoint);
            return;
        }
        const game::HeroState* h = Hero(w, index);
        if (!h) {
            s.refused = "processMapSelect: a hero cell's hero past the heroes";
            return;
        }
        if (myPos != h->owner) return;
        host.SetHeroContext(index, 0, !IsLocalHuman(w, w.currentPlayer), true);
        return;
    }
    if (type == kObjectTown) {
        if (index == local.currentTown) {
            s.advCommand = kAdvCommandViewTown;
            eventCell = host.DoAdvCommand(triggerPoint);
            return;
        }
        if (index == -1) return;
        if (index < 0 || size_t(index) >= w.game->towns.size()) {
            s.refused = "processMapSelect: a town cell's town past the towns";
            return;
        }
        const int32_t owner = w.game->towns[size_t(index)].owner;
        const bool waiting = !IsLocalHuman(w, w.currentPlayer);
        // [player + game + 0x1f879] for both (GOG 0x40ab18..0x40ab3a), unchecked: a player of 8.. reads mapInfo's
        // bytes after the 8 teams (BT-Q8-8); past the header refused.
        auto team = [&w](int32_t p) -> std::optional<int8_t> {
            if (p < game::kPlayerCount) return w.teams[size_t(p)];
            const map::MapHeader& hd = w.game->map.header;
            constexpr int64_t kHeaderTeams = 0x0d;  // mapInfo +0x0d: the players' team bytes
            if (size_t(kHeaderTeams + int64_t(p)) >= hd.raw.size()) return std::nullopt;
            return int8_t(hd.U8(size_t(kHeaderTeams + p)));
        };
        bool sameTeam = false;
        if (w.curWatchPlayer >= 0 && owner >= 0) {
            const std::optional<int8_t> a = team(w.curWatchPlayer), b = team(owner);
            if (!a || !b) {
                s.refused = "processMapSelect: a team byte past the map header";
                return;
            }
            sameTeam = *a == *b;
        }
        if (sameTeam || s.debugViewAll) host.SetTownContext(index, waiting, true);
        return;
    }
    if (type == kObjectShipyard) eventCell = host.DoAdvCommand(triggerPoint);
}

namespace {
// The radar's map cell of a pointer offset: (int)((float)offset / scale), the quotient in the FPU's double precision.
constexpr float kRadarSize = 144.0f;
int RadarCell(int offset, float scale) { return int(double(float(offset)) / double(scale)); }
}  // namespace

float RadarScale(int32_t mapHeight) {
    // HD.SoD's LoHook 0x40a077 -> HD_SOD 0x01016290: any map size, and 108's scale unrounded.
    if (mod::Current().hd.loaded) return kRadarSize / float(mapHeight);
    switch (mapHeight) {
    case kMapSmall: return 4.0f;
    case kMapMedium: return 2.0f;
    case kMapLarge: return 1.3333f;
    default: return 1.0f;
    }
}

void ProcessRadarSelect(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg) {
    if (msg.qualifier & ui::kModRight) {
        host.NormalDialog(General(w, 55), 4);
        return;
    }
    host.DemobilizeCurrHero(false, true);
    const float scale = RadarScale(w.mapHeight);
    const int mapY = RadarCell(msg.mouseY - w.radar.y, scale);
    const int mapX = RadarCell(msg.mouseX - w.radar.x, scale);
    const int cx = ui::Layout().viewCX, cy = ui::Layout().viewCY;  // the view's centre: (9, 8) at 800x600
    int x = PointX(MakePoint(mapX - cx, 0, 0)), y = PointY(MakePoint(0, mapY - cy, 0));
    // HD widens these two tests and leaves the values behind them: past the edge the original's view centre.
    if (x < -cx) x = -ui::ScreenLayout::kBaseCX;
    if (y < -cy) y = -ui::ScreenLayout::kBaseCY;
    if (x > w.mapWidth - cx - 1) x = w.mapWidth - cx - 1;
    if (y > w.mapHeight - cy - 1) y = w.mapHeight - cy - 1;
    const int z = PointZ(s.radarOrigin);
    s.radarOrigin = MakePoint(x, y, z);
    auto redraw = [&] {
        host.UpdateRadar(s.radarOrigin, 1, 1, 0, 0, 0);
        CompleteDraw(s, host);
        UpdateScreen(s, host);
    };
    redraw();
    ui::Message drag;
    ui::Message event;
    do {
        host.ProcessMessage();
        event = host.GetEvent();
        drag = event;
        while (event.id != ui::kMsgLeftUp) {
            if (!event.id) break;
            if (event.id == ui::kMsgMouseMove) drag = event;
            host.ProcessMessage();
            event = host.GetEvent();
        }
        if (drag.id == ui::kMsgMouseMove) {
            // The pointer kept inside the radar (the original's y bound uses the width).
            if (drag.codeX < w.radar.x) drag.codeX = w.radar.x;
            if (drag.codeX >= w.radar.x + w.radar.w) drag.codeX = w.radar.x + w.radar.w - 1;
            if (drag.codeY < w.radar.y) drag.codeY = w.radar.y;
            if (drag.codeY >= w.radar.y + w.radar.h) drag.codeY = w.radar.y + w.radar.w - 1;
            host.MouseMain(drag);
            int dragY = RadarCell(drag.codeY - w.radar.y, scale);
            int dragX = RadarCell(drag.codeX - w.radar.x, scale);
            if (dragX < 0) dragX = 0;
            if (dragX > w.mapWidth - 1) dragX = w.mapWidth - 1;
            if (dragY < 0) dragY = 0;
            if (dragY > w.mapWidth - 1) dragY = w.mapWidth - 1;
            s.radarOrigin = MakePoint(dragX - cx, dragY - cy, PointZ(s.radarOrigin));
            redraw();
            drag.id = 0;
        }
    } while (event.id != ui::kMsgLeftUp);
}

}  // namespace h3::adv
