#include "h3/adv/hero_context.h"
#include "h3/map/player_record.h"

#include <vector>

#include "h3/adv/terrain_cost.h"
#include "h3/game/victory.h"
#include "h3/mod/options.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/layout.h"

namespace h3::adv {

namespace {

using game::HeroState;
using map::kNotReproduced;

constexpr int32_t kHeroObject = 34, kBoatCursor = 8;
constexpr uint32_t kBoatFlag = 0x40000;
constexpr int32_t kNomad = 0x8e;

map::PlayerState* PlayerAt(map::NewMapGame& g, int32_t p) {
    return p >= 0 && p < map::kPlayerCount ? &g.players[size_t(p)] : nullptr;
}

HeroState* HeroAt(map::NewMapGame& g, int32_t id) {
    return id >= 0 && size_t(id) < g.heroes.size() ? &g.heroes[size_t(id)] : nullptr;
}

// The record of player p for the context: the overlaid current player's (HeroContextWorld::overlaidRecord) when p is
// that player outside 0..7.
map::PlayerState* PlayerAt(HeroContextWorld& w, int32_t p) {
    if (w.overlaidRecord && p == w.currentPlayer && (p < 0 || p >= map::kPlayerCount)) return w.overlaidRecord;
    return PlayerAt(*w.game, p);
}

bool IsLocalHuman(const HeroContextWorld& w, int32_t p) {
    if (w.overlaidRecord && p == w.currentPlayer && (p < 0 || p >= map::kPlayerCount)) return w.overlaidLocalHuman;
    return p >= 0 && p < map::kPlayerCount && w.game->players[size_t(p)].human && w.isLocal[size_t(p)];
}

// The player record the context acts on: the local player's when waiting, else g_currentPlayer's.
int32_t ContextPlayer(const HeroContextWorld& w, bool waitingPlayer) {
    return waitingPlayer ? w.localPlayer : w.currentPlayer;
}

// getMapExtra(x, y, z): the visibility word of a cell ((H·z + y)·W + x with the global map size).
std::optional<uint16_t> MapExtra(const HeroContextWorld& w, int32_t x, int32_t y, int32_t z) {
    const map::MapBody& b = w.game->map.map.body;
    const int64_t i = (int64_t(w.sw->mapHeight) * z + y) * w.sw->mapWidth + x;
    if (i < 0 || size_t(i) * 2 + 1 >= b.tileVision.size()) return std::nullopt;
    return uint16_t(b.tileVision[size_t(i) * 2] | b.tileVision[size_t(i) * 2 + 1] << 8);
}

// advManager::getCell(curr->getLocation()) GOG 0x412bd0: hero::getLocation packs the position into a type_point (10-bit
// x and y, 4-bit z: a hacked save's x of 1024 or more wraps), type_point::isValid 0x4b1330 tests x and y against the
// map (not z) and cell (0, 0, 0) stands for an invalid point. nullptr: a level past the cells (unknown memory).
const map::MapCell* HeroCell(const HeroContextWorld& w, const HeroState& h) {
    const map::MapBody& b = w.game->map.map.body;
    const int64_t i = AdvCellIndex(MakePoint(h.x, h.y, h.z), w.sw->mapWidth, w.sw->mapHeight, b.size);
    return i >= 0 && i < int64_t(b.cells.size()) ? &b.cells[size_t(i)] : nullptr;
}


// The ambient terrain and the hover at the end of setHeroContext / setTownContext.
void AmbientAndHover(HeroContextWorld& w, const map::MapCell& cell, bool update, bool checkMoving) {
    AdvContext& a = *w.adv;
    const int32_t terrain = int8_t(cell.terrain);
    if (terrain != a.lastTerrain && update) {
        a.lastTerrain = terrain;
        if (w.terrainMusic) w.terrainMusic(terrain);  // soundManager::switchAmbientMusic GOG 0x59a1e0
    }
    if ((!checkMoving || !a.heroMoving) && update) {
        if (w.forceMouseMove) w.forceMouseMove();  // inputManager::forceMouseMove GOG 0x4ecc00
        a.lastHoverX = 0;
    }
}

}  // namespace

// advManager::getMapCenter: the radar origin + (9, 8).
uint32_t MapCenterOf(const AdvContext& a) {
    return MakePoint(PointX(a.radarOrigin) + ui::Layout().viewCX, PointY(a.radarOrigin) + ui::Layout().viewCY, PointZ(a.radarOrigin));
}

Reveal g_reveal = Reveal::kOff;

namespace {
std::optional<bool> SeenByTeam(const HeroContextWorld& w, int32_t x, int32_t y, int32_t z) {
    const std::optional<uint16_t> here = MapExtra(w, x, y, z);
    if (!here) return std::nullopt;
    if (*here & w.visibilityBit) return true;
    for (int32_t cx = x - 1; cx <= x + 1; ++cx) {
        if (cx < 0 || cx >= w.sw->mapWidth) continue;
        for (int32_t cy = y - 1; cy <= y + 1; ++cy) {
            if (cy < 0 || cy >= w.sw->mapHeight) continue;
            const std::optional<uint16_t> e = MapExtra(w, cx, cy, z);
            if (!e) return std::nullopt;
            if (*e & w.visibilityBit) return true;
        }
    }
    return false;
}
}  // namespace

std::optional<bool> SeenAround(const HeroContextWorld& w, int32_t x, int32_t y, int32_t z) {
    const std::optional<bool> seen = SeenByTeam(w, x, y, z);
    return seen && g_reveal != Reveal::kOff ? std::optional<bool>(true) : seen;
}

int32_t ShownAt(const HeroContextWorld& w, int32_t x, int32_t y, int32_t z, int32_t dx, int32_t dy) {
    if (g_reveal == Reveal::kOff) return 1;
    if (g_reveal == Reveal::kOnOverBlackout && !IsLocalHuman(w, w.currentPlayer)) return kShownToViewer;
    const bool seen = SeenByTeam(w, x, y, z).value_or(false) ||
                      ((dx || dy) && SeenByTeam(w, x + dx, y + dy, z).value_or(false));
    return seen ? 1 : kShownToViewer;
}

int32_t CurrentStandSequence(HeroContextWorld& w) {
    const map::PlayerState* p = PlayerAt(w, w.currentPlayer);
    const HeroState* h = p && p->currentHero != -1 ? HeroAt(*w.game, p->currentHero) : nullptr;
    return h ? ui::advmap::StandSequence(int8_t(h->unk47)) : kNoHeroSequence;
}

void StopCursor(HeroContextWorld& w, bool standEnd) {
    if (standEnd) {
        // Inlined here: hero::getStandSequence GOG 0x4d9110 (ui::advmap::StandSequence of the hero's facing)
        w.adv->cursorSequence = CurrentStandSequence(w);
        w.adv->cursorFrameCount = 0;  // the stand sequence: the screen's
        // host: walkSampleStop - soundManager::stopSample GOG 0x599e80 (g_walkSample), g_walkSample = 0
        if (w.walkSampleStop) w.walkSampleStop();
        w.adv->newWalkSample = -1;                // g_newWalkSample = 0
    }
    w.adv->cursorTurning = 0;
}

int DemobilizeCurrHero(HeroContextWorld& w, bool waitingPlayer, bool drawChanges) {
    // host: completeDraw - heroWindowManager::updateScreen GOG 0x602bd0 (DemobilizeHero's, the inlined updateScreen)
    // host: completeDraw - process1WindowsMessage GOG 0x4f7fb0 (the same: Game::AdvUpdateScreen pumps the messages)
    if (waitingPlayer) return 0;
    map::PlayerState* p = PlayerAt(w, w.currentPlayer);
    if (!p) return 0;
    return DemobilizeHero(w, p->currentHero, drawChanges);
}

int DemobilizeHero(HeroContextWorld& w, int32_t heroId, bool drawChanges) {
    if (heroId == -1 || !w.adv->curHeroMobile) return 0;
    // not needed: type_point::isValid GOG 0x4b1330 - demobilizeCurrHero's getCell(the hero's point) is never used
    w.adv->curHeroMobile = 0;
    HeroState* h = HeroAt(*w.game, heroId);
    if (!h) return kNotReproduced;
    StopCursor(w, true);
    // The same hero as stopCursor's getCurrHero; an overlaid player's record is known to the caller only.
    w.adv->cursorSequence = ui::advmap::StandSequence(int8_t(h->unk47));
    if (ObscureCell(*h, *w.sw) != 0) return kNotReproduced;  // obscureCell(HERO, id)
    h->unk47 = uint8_t(w.adv->cursorDirection);
    w.adv->drawCursor = 0;
    // host: completeDraw — advManager::completeDraw GOG 0x40f3f0 and the inlined updateScreen with its animation tick
    // (GameTime::get GOG 0x4f82e0: the adventure map's frame counter, drawing only).
    if (!w.adv->inViewWorld && drawChanges && w.adv->completeDrawEnabled && w.completeDraw) w.completeDraw();
    return 0;
}

int DeactivateCurrTown(HeroContextWorld& w, bool waitingPlayer) {
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (the local player's record when waiting: ContextPlayer).
    map::PlayerState* p = PlayerAt(w, ContextPlayer(w, waitingPlayer));
    if (!p) return kNotReproduced;
    p->currentTown = -1;
    return 0;
}

// town::view GOG 0x5be210's end (the screen before it is the town screen's: h3/play/human_turn). Inlined here:
// game::getHero GOG 0x4ce6f0-like id lookup (the hero's owner byte +0x22, sign-extended, against g_curWatchPlayer).
int TownViewEnd(HeroContextWorld& w, int32_t visitor, int32_t curWatchPlayer) {
    // not called: executive::callManager GOG 0x4b0c70 (the town screen; the host runs it before this end).
    if (visitor == -1) return 0;
    const map::NewMapGame& g = *w.game;
    if (visitor < 0 || size_t(visitor) >= g.heroes.size()) return kNotReproduced;
    if (int32_t(g.heroes[size_t(visitor)].owner) != curWatchPlayer) return 0;
    // SoD_SP (LoHook 0x5be69a, handler 0x10004a70) in this branch: the visitor's maximum movement is getMobility()
    // again (a stables or lighthouse bought in the town).
    if (mod::SodSpLoaded() && w.maxMovementAgain && !w.maxMovementAgain(*w.game, visitor)) return kNotReproduced;
    return SetHeroContext(w, visitor, 0, false, true);
}

int SetHeroContext(HeroContextWorld& w, int32_t hero, int32_t inMove, bool waitingPlayer, bool drawChanges) {
    // not ported: advManager::redrawAdvScreen GOG 0x417420 - the screen (h3_game's input host draws it,
    // app/adventure.cpp).
    if (hero == -1) return 0;
    AdvContext& a = *w.adv;
    if (DeactivateCurrTown(w, waitingPlayer) != 0) return kNotReproduced;
    map::PlayerState* p = PlayerAt(w, ContextPlayer(w, waitingPlayer));
    if (!waitingPlayer && drawChanges && (IsLocalHuman(w, w.currentPlayer) ||
                                          (a.debugLevel && w.aiHeroMoveActive && *w.aiHeroMoveActive)))
        a.routeShown = 0;  // hideRoute(0, 0, 1)
    if (DemobilizeCurrHero(w, waitingPlayer, false) != 0) return kNotReproduced;
    p->currentHero = -1;
    if (!waitingPlayer) a.curHeroMobile = 1;
    p->currentHero = hero;
    HeroState* h = HeroAt(*w.game, hero);
    if (!h) return kNotReproduced;
    const map::MapCell* cell = HeroCell(w, *h);
    if (!cell) return kNotReproduced;
    if (!waitingPlayer) {
        a.cursorType = (h->flags & kBoatFlag) ? kBoatCursor : kHeroObject;
        a.cursorDirection = h->unk47;
        a.cursorFrameCount = 0;
        a.cursorSequence = ui::advmap::StandSequence(int8_t(h->unk47));
        // The network arm (advmgr.cpp:7573-7581): another machine's player keeps its hero on its cell.
        if (w.remoteOn && !w.followPlayerMode && !a.messageBypass) {
            const int32_t cp = w.currentPlayer;
            // g_currentPlayer->isHuman() of an overlaid record (outside 0..7) is not modelled here.
            if (cp < 0 || cp >= map::kPlayerCount) return kNotReproduced;
            // Inlined here: playerData::isHuman GOG 0x4bada0 (the record's human byte)
            if (w.game->players[size_t(cp)].human) {
                if (!IsLocalHuman(w, cp)) return 0;
            } else if (!w.goSolo && !game::IsLastHuman(*w.game, w.localGamePos)) {
                return 0;
            }
        }
        if (RestoreCell(*h, *w.sw) != 0) return kNotReproduced;
    }
    const int32_t playerId = ContextPlayer(w, waitingPlayer);
    if (IsLocalHuman(w, playerId) || !a.blackoutComputer) {
        const std::optional<bool> seen = SeenAround(w, h->x, h->y, h->z);
        if (!seen) return kNotReproduced;
        if (*seen) {
            const int32_t shown = ShownAt(w, h->x, h->y, h->z);
            if (drawChanges && (shown == 1 || !a.completeDrawEnabled)) a.completeDrawEnabled = shown;
            if (!waitingPlayer && drawChanges) a.drawCursor = 1;
            a.radarOrigin = MakePoint(h->x - ui::Layout().viewCX, h->y - ui::Layout().viewCY, h->z);
            if (w.elevationImage) w.elevationImage(h->z, true);  // setElevationToggleImage, redrawAdvScreen(0, 0)
        }
    }
    if (drawChanges && !inMove && (a.status == 1 || IsLocalHuman(w, w.currentPlayer))) {
        a.seeding.calculated = 0;  // Inlined here: advManager::reseed GOG 0x40ec80
        if (h->destX >= 0 && SeedTo(w, MakePoint(h->destX, h->destY, h->destZ)) != 0) return kNotReproduced;
        if (ShowRoute(w) != 0) return kNotReproduced;  // showRoute(0, 0, 1)
    }
    if (IsLocalHuman(w, w.currentPlayer)) a.drawCursor = 1;
    // The screen with drawChanges (the view draws the cursor's stand sequence itself):
    // host: heroContextShown - TAdventureMapWindow::updateSpellButton GOG 0x403bf0, updateSleepButton GOG 0x403ba0
    // host: heroContextShown - TAdventureMapWindow::setSleepImage GOG 0x403cc0
    // host: heroContextShown - the move button's heroWindowManager::broadcastMessage GOG 0x602370
    // host: heroContextShown - advManager::updBottomView GOG 0x415de0
    // host: heroContextShown - heroWindowManager::updateScreen GOG 0x602bd0
    // host: heroContextShown - hero::getStandSequence GOG 0x4d9110
    // host: heroContextShown - advManager::updateRadar GOG 0x412c40 (0, 1, 0, 0, 0) with drawChanges and
    // g_completeDrawEnabled (a computer's: only showHeroesLogo, already shown by the computer screen)

    // host: heroContextShown - playerData::findHero GOG 0x4ba9e0 (the hero locator's slot)
    // host: heroContextShown - advManager::completeDraw GOG 0x40f3f0 (drawChanges and g_completeDrawEnabled)
    // host: heroContextShown - TAdventureMapWindow::updateResourceDisplay GOG 0x403f00 (1, 0)
    // The full set (a local human's own context, drawn) is heroContextShown's; any other combination of the original's
    // conditions goes to contextScreen piece by piece (ADV-F44: a computer's hero in view was not drawn).
    const bool localCurrent = IsLocalHuman(w, w.currentPlayer);
    const bool localPlayer = IsLocalHuman(w, playerId);
    const bool full = drawChanges && !waitingPlayer && localCurrent && !a.messageBypass && a.completeDrawEnabled &&
                      localPlayer;
    if (full) {
        if (w.heroContextShown) w.heroContextShown(hero, !inMove);
    } else if (w.contextScreen) {
        HeroContextWorld::ContextScreen s;
        s.locators = waitingPlayer || (drawChanges && localCurrent && !a.messageBypass);
        s.drawChanges = drawChanges;
        s.route = drawChanges && !inMove && localCurrent;  // showRoute draws for the local human only
        s.routeShown = a.routeShown != 0;
        s.bottomView = localPlayer && drawChanges && !a.messageBypass;
        s.draw = drawChanges && a.completeDrawEnabled;
        // Inlined here: playerData::findHero GOG 0x4ba9e0 (the slot in the context player's list; -1 -> 0)
        for (int k = 0; k < p->heroCount; ++k) {
            const std::optional<int32_t> id = map::PlayerHeroAt(p->heroes, playerId, k);
            if (!id) break;
            if (*id == hero) {
                s.found = k;
                break;
            }
        }
        // host: contextScreen - advManager::completeDraw GOG 0x40f3f0 (s.draw)
        if (s.locators || s.route || s.bottomView || s.draw) w.contextScreen(hero, s);
    }
    if (w.environmentOrigin) w.environmentOrigin(MapCenterOf(*w.adv), 1);  // setEnvironmentOrigin(getMapCenter(), 1)
    AmbientAndHover(w, *cell, drawChanges, true);
    return 0;
}

int SetTownContext(HeroContextWorld& w, int32_t town, bool waitingPlayer, bool update) {
    // Inlined here: advManager::deactivateCurrHero GOG 0x4175a0 (demobilize, then the record's current hero -1).
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (deactivateCurrHero's waiting record: ContextPlayer).
    if (DemobilizeCurrHero(w, waitingPlayer, false) != 0) return kNotReproduced;
    map::PlayerState* p = PlayerAt(w, ContextPlayer(w, waitingPlayer));
    if (!p) return kNotReproduced;
    p->currentHero = -1;
    p->currentTown = int8_t(town);
    if (town < 0 || size_t(town) >= w.game->towns.size()) return kNotReproduced;
    const game::TownState& t = w.game->towns[size_t(town)];
    w.adv->radarOrigin = MakePoint(t.x - ui::Layout().viewCX, t.y - ui::Layout().viewCY, t.z);
    if (w.elevationImage) w.elevationImage(t.z, false);  // setElevationToggleImage(m_radarOrigin.m_z)
    HeroState place;  // the town's entrance as a position
    place.x = t.x;
    place.y = t.y;
    place.z = t.z;
    const map::MapCell* cell = HeroCell(w, place);
    if (!cell) return kNotReproduced;
    // hideRoute(0, 0, 1): for a local human (or the AI's moves in debug mode) no route.
    if (IsLocalHuman(w, w.currentPlayer) || (w.adv->debugLevel && w.aiHeroMoveActive && *w.aiHeroMoveActive))
        w.adv->routeShown = 0;
    // The screen: the locators and buttons for the waiting player or a local human, the move button and
    // redrawAdvScreen(update, 0) (the computers' own town contexts draw nothing here: their screen is the computer
    // screen's).
    // host: townContextShown - TAdventureMapWindow::updateSpellButton GOG 0x403bf0, updateSleepButton GOG 0x403ba0
    // host: townContextShown - hideRoute's heroWindowManager::broadcastMessage GOG 0x602370
    // host: townContextShown - advManager::redrawAdvScreen GOG 0x417420
    // host: townContextShown - TAdventureMapWindow::updateTownLocators GOG 0x403420 (slot, 1, 0)
    // host: townContextShown - TAdventureMapWindow::updateHeroLocators GOG 0x4032e0 (-1, 1, 0)
    if ((waitingPlayer || IsLocalHuman(w, w.currentPlayer)) && w.townContextShown) {
        int32_t slot = 0;
        const map::PlayerTowns& towns = w.game->playerTowns[size_t(ContextPlayer(w, waitingPlayer) & 7)];
        for (int32_t i = 0; i < towns.count; ++i)
            if (towns.towns[size_t(i)] == town) slot = i;
        w.townContextShown(slot, update);
    }
    if (w.environmentOrigin) w.environmentOrigin(MapCenterOf(*w.adv), 1);  // setEnvironmentOrigin(getMapCenter(), 1)
    AmbientAndHover(w, *cell, true, false);
    return 0;
}

std::optional<bool> HeroIsMobile(const HeroState& h, HeroContextWorld& w) {
    const map::MapCell* cell = HeroCell(w, h);
    if (!cell) return std::nullopt;
    int32_t nomads = 0;  // Inlined here: armyGroup::getCreatureTotal GOG 0x44adc0 (the Nomads)
    for (int k = 0; k < game::kArmySlotCount; ++k)
        if (h.armyTypes[k] == kNomad) nomads += h.armyCounts[k];
    const bool boat = (h.flags & kBoatFlag) != 0;
    std::vector<HeroUnder> under(w.game->heroes.size());
    for (size_t i = 0; i < under.size(); ++i) {
        const HeroState& x = w.game->heroes[i];
        under[i] = {x.isVisible, x.objectTypeUnder, x.objectBelowFlag};
    }
    // Inlined here: minimumTerrainCost GOG 0x4b1880 (calcTerrainCost with the cell's own road and terrain)
    const std::optional<int32_t> cost =
        CalcTerrainCost(*cell, 0, h.movement, h.secSkill[0], cell->road, boat ? -1 : h.flyPower,
                        boat ? -1 : h.waterwalkPower, int8_t(cell->terrain), uint8_t(nomads > 0),
                        w.game->map.map.objects, under,
                        w.sw && w.sw->tables ? w.sw->tables->constants : nullptr);
    if (!cost) return std::nullopt;
    return h.movement >= *cost;
}

int SeedTo(HeroContextWorld& w, uint32_t target) {
    if (!IsLocalHuman(w, w.currentPlayer)) return 0;
    map::PlayerState* p = PlayerAt(w, w.currentPlayer);
    if (!p || p->currentHero == -1) return 0;
    HeroState* h = HeroAt(*w.game, p->currentHero);
    if (!h || !w.search) return kNotReproduced;
    AdvContext& a = *w.adv;
    uint8_t resume = 0;
    if (a.seeding.calculated) {
        if (a.seeding.complete) return 0;
        resume = 1;
    }
    constexpr int32_t kRouteLimit = 59999, kNormalSearch = 0;
    return SeedPosition(*w.search, *w.sw, p->currentHero, MakePoint(h->x, h->y, h->z), target, kRouteLimit,
                        uint8_t(a.cursorType == kBoatCursor), kNormalSearch, h->movement, resume, a.seeding);
}

// The steps of g_searchArray's path (the last step first): getStep's directions, the costs from the cells' spent points.
static void KeepRoute(AdvContext& a, const SearchArray& search) {
    a.route.clear();
    constexpr uint32_t kDirectionShift = 12, kDirectionMask = 0xf;
    a.routeMade = true;
    for (size_t i = 0; i < search.path.size(); ++i) {
        const uint32_t index = search.path[i];
        if (index >= search.cells.size()) return;
        const PathCell& c = search.cells[index];
        const bool first = i + 1 >= search.path.size() || search.path[i + 1] >= search.cells.size();
        a.route.push_back({int32_t((c.flags >> kDirectionShift) & kDirectionMask), c.cost - (first ? 0 : search.cells[search.path[i + 1]].cost)});
    }
}

int ShowRoute(HeroContextWorld& w) {
    // The screen of showRoute(updateScreen, reseed, changeButton) is its callers' host (this is the route's state):
    // ui only: completeDraw GOG 0x40f3f0 with updateScreen 1 (checkDimHero's heroDimmed, the walk's walkStarting)
    // ui only: the move button's heroWindowManager::broadcastMessage GOG 0x602370 with changeButton 1 (the hosts'
    // RouteArrows / routeEnded, heroContextShown's showRoute(0, 0, 1)); this is the route's state only.
    if (!IsLocalHuman(w, w.currentPlayer)) return 0;
    map::PlayerState* p = PlayerAt(w, w.currentPlayer);
    if (!p) return kNotReproduced;
    AdvContext& a = *w.adv;
    if (p->currentHero == -1) {
        a.routeShown = 0;  // hideRoute(update, 0, 1)
        return 0;
    }
    HeroState* h = HeroAt(*w.game, p->currentHero);
    if (!h) return kNotReproduced;
    auto hide = [&] {  // hideRoute(update, 1, 1)
        h->destX = -1;
        h->destY = -1;
        a.routeShown = 0;
    };
    if (h->destX == -1) {
        hide();
        return 0;
    }
    if (SeedTo(w, MakePoint(h->destX, h->destY, h->destZ)) != 0 || !w.search) return kNotReproduced;
    constexpr int32_t kRouteLimit = 59999;
    const int steps = BuildPath(*w.search, *w.sw, *h, kRouteLimit);
    if (steps == kNotReproduced) return kNotReproduced;
    // The arrows and the move button: the screen (ui::advmap draws the route from the path).
    // drawing only: getTerrainCost GOG 0x4b18c0 along the path (testMobility, a local: the arrows' colour)
    // drawing only: type_point::type_point GOG 0x4192b0 (the arrows' point)
    // drawing only: armyGroup::getNativeTerrain GOG 0x44c590 (the arrows' terrain costs)
    if (!w.search->path.empty() && steps > 0) {
        a.routeShown = 1;
        KeepRoute(a, *w.search);
    } else {
        hide();
    }
    return 0;
}

std::optional<bool> NextHeroButtonEnabled(HeroContextWorld& w, int32_t p) {
    if (!IsLocalHuman(w, p)) return false;
    // Inlined here: playerData::hasMobileHero GOG 0x4bab90 (nextHero() != -1).
    const std::optional<int32_t> next = NextHero(w, p);
    if (!next) return std::nullopt;
    return *next != -1;
}

std::optional<int32_t> NextHero(HeroContextWorld& w, int32_t p) {
    const map::PlayerState* ps = PlayerAt(w, p);
    if (!ps) return std::nullopt;
    // The overlaid player's record (p outside 0..7) keeps its own guard; a player's list up to the count unchecked:
    // a hacked count reads the record's next fields (player_record.h).
    const bool overlaid = p < 0 || p >= map::kPlayerCount;
    if (overlaid && ps->heroCount > 8) return std::nullopt;
    auto slot = [&](int i) -> std::optional<int32_t> {
        if (overlaid) return int32_t(ps->heroes[size_t(i)]);
        return map::PlayerHeroAt(ps->heroes, p, i);
    };
    // findHero (inlined, 0x4baa51 `cmp esi,-1; je`): no current hero is not searched for, so a -1 slot in a hacked
    // list is not matched (BT-Q8-11); the walk then starts at slot 0 and a -1 slot faults in hero::isMobile (refused).
    int32_t cur = -1;
    for (int i = 0; ps->currentHero != -1 && i < ps->heroCount; ++i) {
        const std::optional<int32_t> id = slot(i);
        if (!id) return std::nullopt;
        if (*id == ps->currentHero) {
            cur = i;
            break;
        }
    }
    auto pick = [&](int i) -> std::optional<bool> {
        const std::optional<int32_t> id = slot(i);
        if (!id) return std::nullopt;
        const HeroState* h = HeroAt(*w.game, *id);
        if (!h) return std::nullopt;
        const std::optional<bool> mobile = HeroIsMobile(*h, w);
        if (!mobile) return std::nullopt;
        return *mobile && !h->isSleeping;
    };
    for (int i = cur + 1; i < ps->heroCount; ++i) {
        const std::optional<bool> ok = pick(i);
        if (!ok) return std::nullopt;
        if (*ok) return slot(i);
    }
    for (int i = 0; i <= cur; ++i) {
        const std::optional<bool> ok = pick(i);
        if (!ok) return std::nullopt;
        if (*ok) return slot(i);
    }
    return -1;
}

int MobilizeCurrHero(HeroContextWorld& w, int32_t inMove, bool waitingPlayer, bool drawChanges) {
    if (!waitingPlayer && w.adv->curHeroMobile) return 0;
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (waitingPlayer: ContextPlayer).
    map::PlayerState* p = PlayerAt(w, ContextPlayer(w, waitingPlayer));
    if (!p) return kNotReproduced;
    if (p->currentHero != -1) return SetHeroContext(w, p->currentHero, inMove, waitingPlayer, drawChanges);
    // Inlined here: playerData::nextHero GOG 0x4baa40 (the heroes after the current one, findHero: -1 here, then
    // from the first).
    // The lists up to their counts unchecked: a hacked count reads the record's next fields (player_record.h).
    const int32_t owner = ContextPlayer(w, waitingPlayer);
    int32_t next = -1;
    for (int i = 0; i < p->heroCount && next == -1; ++i) {
        const std::optional<int32_t> id = map::PlayerHeroAt(p->heroes, owner, i);
        if (!id) return kNotReproduced;
        const HeroState* h = HeroAt(*w.game, *id);
        if (!h) return kNotReproduced;
        const std::optional<bool> mobile = HeroIsMobile(*h, w);
        if (!mobile) return kNotReproduced;
        if (*mobile && !h->isSleeping) next = *id;
    }
    // Inlined here: playerData::nextTown GOG 0x4bab40 (by g_currentPlayer's current town).
    int32_t nextTown = -1;
    const map::PlayerTowns& pt = w.game->playerTowns[size_t(ContextPlayer(w, waitingPlayer))];
    if (pt.count > 0) {
        const map::PlayerState* cur = PlayerAt(w, w.currentPlayer);
        if (!cur) return kNotReproduced;
        if (cur->currentTown == -1) {
            nextTown = pt.towns[0];
        } else {
            for (int i = 0; i < pt.count; ++i) {
                const std::optional<int8_t> town = map::PlayerTownAt(pt.towns, owner, i);
                if (!town) return kNotReproduced;
                if (cur->currentTown == *town) {
                    const std::optional<int8_t> after = map::PlayerTownAt(pt.towns, owner, (i + 1) % pt.count);
                    if (!after) return kNotReproduced;
                    nextTown = *after;
                    break;
                }
            }
        }
    }
    if (next != -1) return SetHeroContext(w, next, inMove, waitingPlayer, drawChanges);
    if (nextTown != -1) return SetTownContext(w, nextTown, waitingPlayer, drawChanges);
    return 0;
}

}  // namespace h3::adv
