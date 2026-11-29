#include "h3/ui/advmap/adv_control.h"

#include <algorithm>
#include <cstring>

#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/sprite.h"

namespace h3::ui::advmap {

// The eight move directions (north, then clockwise).
constexpr int kDirectionCount = 8;
const int8_t kRouteArrowFrames[kDirectionCount][kDirectionCount] = {
    {8, 0, 0, 0, 8, 16, 16, 16},     {17, 9, 1, 1, 1, 9, 17, 17},    {18, 18, 10, 2, 2, 2, 10, 18},
    {19, 19, 19, 11, 3, 3, 3, 11},   {12, 20, 20, 20, 12, 4, 4, 4},  {5, 13, 21, 21, 21, 13, 5, 5},
    {6, 6, 14, 22, 22, 22, 14, 6},   {7, 7, 7, 15, 23, 23, 23, 15}};

const int8_t kDirectionSteps[kDirectionCount][2] = {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}};

namespace {

constexpr int kMessageWidget = 0x200, kSetStatus = 5, kClearStatus = 6, kMoveButton = 7;
constexpr int kUpdateDimmed = 0x4000 | 8;
constexpr int kScrollPointer = 32;

void Broadcast(const AdvMapHost& host, int status) {
    if (host.broadcast) host.broadcast(kMessageWidget, status, kMoveButton, kUpdateDimmed);
}

void Redraw(AdvMapView& v, const AdvMapWorld& w, const AdvMapHost& host) {
    CompleteDraw(v, w, false);
    UpdateAdvScreen(v, w, host);
}

}  // namespace

Point MapCenter(const AdvMapView& v) { return Point::Make(v.radarOrigin.x + 9, v.radarOrigin.y + 8, v.radarOrigin.z); }

void UpdateAdvScreen(AdvMapView& v, const AdvMapWorld& w, const AdvMapHost& host) {
    TickHost t;
    t.time = host.time;
    t.processMessage = host.processMessage;
    uint32_t unused = 0;
    UpdateScreen(v, w, host.animationTimer ? *host.animationTimer : unused, t);
}

void HideRoute(AdvMapView& v, const AdvMapWorld& w, const AdvControlWorld& c, const AdvMapHost& host,
               bool updateScreen, bool removeTarget, bool changeButton) {
    if (!w.currentPlayerLocalHuman && (!c.debugLevel || !c.aiHeroMoveActive)) return;
    if (changeButton) Broadcast(host, kSetStatus);
    if (removeTarget && w.currentHero != -1) {
        if (w.currentHero < 0 || size_t(w.currentHero) >= w.game->heroes.size()) return void(++v.undefined);
        game::HeroState& h = w.game->heroes[size_t(w.currentHero)];
        h.destX = -1;
        h.destY = -1;
    }
    if (!v.showRoute) return;
    v.showRoute = 0;
    if (!updateScreen) return;
    Redraw(v, w, host);
}

void ShowRoute(AdvMapView& v, const AdvMapWorld& w, const AdvControlWorld& c, const AdvMapHost& host,
               bool updateScreen, bool, bool changeButton) {
    if (!w.currentPlayerLocalHuman) return;
    if (w.currentHero == -1) {
        HideRoute(v, w, c, host, updateScreen, false, true);
        return;
    }
    if (w.currentHero < 0 || size_t(w.currentHero) >= w.game->heroes.size()) return void(++v.undefined);
    const game::HeroState& h = w.game->heroes[size_t(w.currentHero)];
    if (h.destX == -1) {
        HideRoute(v, w, c, host, updateScreen, true, true);
        return;
    }
    if (host.seedTo) host.seedTo(Point::Make(h.destX, h.destY, h.destZ));
    const int steps = host.buildPath ? host.buildPath() : 0;
    const std::vector<int> path = host.pathSteps ? host.pathSteps() : std::vector<int>();
    if (!path.empty() && steps > 0) {
        const size_t cells = size_t(c.levels) * size_t(w.mapWidth) * size_t(w.mapHeight);
        if (!v.routeArray || cells > v.routeCount) return void(++v.undefined);
        std::memset(v.routeArray, 0, cells * sizeof(uint16_t));
        v.showRoute = 1;
        int mobility = h.movement;
        Point point = Point::Make(h.x, h.y, h.z);
        bool moveAvail = false;
        for (int i = int(path.size()) - 1; i >= 0; --i) {
            const int dir = path[size_t(i)];
            if (dir < 0 || dir > kDirectionCount - 1) return void(++v.undefined);
            mobility -= host.terrainCost ? host.terrainCost(h, point, dir, mobility) : 0;
            point = Point::Make(point.x + kDirectionSteps[dir][0], point.y + kDirectionSteps[dir][1], point.z);
            const int64_t at = (int64_t(point.z) * w.mapHeight + point.y) * w.mapWidth + point.x;
            if (at < 0 || size_t(at) >= v.routeCount) return void(++v.undefined);
            uint16_t& cell = v.routeArray[size_t(at)];
            if (i == 0) {
                cell = 1;
            } else {
                const int next = path[size_t(i - 1)];
                if (next < 0 || next > kDirectionCount - 1) return void(++v.undefined);
                cell = uint16_t(kRouteArrowFrames[next][dir] + 2);
            }
            if (mobility < 0)
                cell = uint16_t(cell + 25);
            else
                moveAvail = true;
        }
        if (changeButton) Broadcast(host, moveAvail ? kClearStatus : kSetStatus);
    } else {
        HideRoute(v, w, c, host, updateScreen, true, true);
    }
    if (updateScreen) Redraw(v, w, host);
}

void ScreenScroll(AdvMapView& v, const AdvMapWorld& w, const AdvMapHost& host, int dir, bool changeMouse) {
    int32_t speed = host.scrollSpeed ? *host.scrollSpeed : 0;
    speed = std::min(std::max(speed, 0), 2);
    if (host.scrollSpeed) *host.scrollSpeed = speed;
    static const int kInc[3] = {1, 2, 3};  // g_scrollSpeedInc 0x63a66c
    const int inc = kInc[speed];
    int x = v.radarOrigin.x, y = v.radarOrigin.y;
    if (host.lastScrollTime) *host.lastScrollTime = host.time ? host.time() : 0;
    switch (dir) {
    case 0: y -= inc; break;
    case 1: x += inc; y -= inc; break;
    case 2: x += inc; break;
    case 3: x += inc; y += inc; break;
    case 4: y += inc; break;
    case 5: x -= inc; y += inc; break;
    case 6: x -= inc; break;
    case 7: x -= inc; y -= inc; break;
    }
    if (changeMouse && host.setPointer) host.setPointer(dir + kScrollPointer);
    if (x < -9) x = -9;
    if (x > w.mapWidth - 10) x = w.mapWidth - 10;
    if (y < -8) y = -8;
    if (y > w.mapHeight - 9) y = w.mapHeight - 9;
    if (x != v.radarOrigin.x || y != v.radarOrigin.y) {
        if (host.demobilizeCurrHero) host.demobilizeCurrHero();
        v.radarOrigin = Point::Make(x, y, v.radarOrigin.z);
        UpdateRadar(v, w, true, true, false, false, false);
        CompleteDraw(v, w, false);
        UpdateAdvScreen(v, w, host);
    }
}

void CheckScreenScroll(AdvMapView& v, const AdvMapWorld& w, const AdvMapHost& host) {
    constexpr int kNone = 100;
    int dir = kNone, x = 0, y = 0;
    if (host.mouseCoords) host.mouseCoords(x, y);
    if (x >= 0 && x < 800 && y >= 0 && y < 600) {
        if (x < 16)
            dir = y < 16 ? 7 : y > 584 ? 5 : 6;
        else if (x > 784)
            dir = y < 16 ? 1 : y > 584 ? 3 : 2;
        else if (y < 16)
            dir = 0;
        else if (y > 584)
            dir = 4;
    }
    uint32_t unused = 0;
    uint32_t& last = host.lastScrollTime ? *host.lastScrollTime : unused;
    if (dir != kNone) {
        const uint32_t now = host.time ? host.time() : 0;
        if (now - last < 70) return;
        last += 70;
        if (now - last >= 70) last = now - 70;
        const int origX = v.radarOrigin.x, origY = v.radarOrigin.y;
        ScreenScroll(v, w, host, dir, true);
        const int frame = host.pointerFrame ? host.pointerFrame() : 0;
        if (frame >= kScrollPointer && frame <= kScrollPointer + 7 && origX == v.radarOrigin.x &&
            origY == v.radarOrigin.y && host.setPointer)
            host.setPointer(0);
    } else {
        last = host.time ? host.time() : 0;
    }
}

bool MouseInScrollZone(const AdvMapHost& host) {
    int x = 0, y = 0;
    if (host.mouseCoords) host.mouseCoords(x, y);
    if (x < 0 || x >= 800 || y < 0 || y >= 600) return false;
    if (x >= 16 && x <= 784 && y >= 16 && y <= 584) return false;
    return true;
}

void RedrawAdvScreen(AdvMapView& v, const AdvMapWorld& w, const AdvMapHost& host, const res::Palette16& playerPalette,
                     bool update, bool) {
    const int player = w.localPlayer;
    res::Pcx8Resource* bmp = w.res ? res::LoadPcx8(*w.res, "AdvMap.pcx") : nullptr;
    if (bmp) {
        if (player < 0 || player > kPlayerCount - 1) return void(++v.undefined);
        std::memcpy(bmp->pcx.pal16.data() + 224, playerPalette.data() + player * 32, 32 * sizeof(uint16_t));
        DrawPcx8(bmp->pcx, 0, 0, bmp->pcx.width, bmp->pcx.height, *w.screen, 0, 0, false);
        w.res->cache->Release(bmp);
        v.heroLogoShowing = 0;
    }
    if (host.redrawWindow) host.redrawWindow();
    CompleteDraw(v, w, false);
    UpdateRadar(v, w, false, true, false, false, false);
    if (update && w.updateScreen) w.updateScreen(0, 0, 800, 600);
}

}  // namespace h3::ui::advmap

namespace h3::ui::advmap {

bool SetInitialMapOrigin(AdvMapView& v, const AdvMapWorld& w, const InitialOriginHost& host, InitialOriginState& s) {
    v.lastHoverX = v.lastHoverY = 0;
    const int32_t current = w.currentPlayer;
    const map::NewMapGame& g = *w.game;
    if (current < 0 || current >= 8) return false;
    const int8_t currentTown = g.players[size_t(current)].currentTown;
    if (w.currentPlayerLocalHuman && currentTown != -1) {
        if (currentTown < 0 || size_t(currentTown) >= g.towns.size()) return false;
        const game::TownState& t = g.towns[size_t(currentTown)];
        v.radarOrigin = Point::Make(t.x - 9, t.y - 8, t.z);
    } else if (w.currentPlayerLocalHuman) {
        if (host.mobilizeCurrHero) host.mobilizeCurrHero();
    } else {
        const int32_t local = w.localPlayer;
        if (local < 0 || local >= 8) return false;
        const map::PlayerState& p = g.players[size_t(local)];
        if (p.heroCount > 0) {
            const int32_t id = p.heroes[0];
            if (id < 0 || size_t(id) >= g.heroes.size()) return false;
            const game::HeroState& h = g.heroes[size_t(id)];
            v.radarOrigin = Point::Make(h.x - 9, h.y - 8, h.z);
        } else if (g.playerTowns[size_t(local)].count > 0) {
            const int id = g.playerTowns[size_t(local)].towns[0];
            if (id < 0 || size_t(id) >= g.towns.size()) return false;
            const game::TownState& t = g.towns[size_t(id)];
            v.radarOrigin = Point::Make(t.x - 9, t.y - 8, t.z);
        } else {
            v.radarOrigin = Point::Make(0, 0, 0);
        }
    }
    if (host.setElevationToggleImage) host.setElevationToggleImage(v.radarOrigin.z);
    const Point center = MapCenter(v);
    const map::MapCell* cell = CellOfPoint(w, center);
    if (!cell) return false;
    s.lastTerrain = int8_t(cell->terrain);
    if (s.lastTerrain < 0 || s.lastTerrain > kTerrainCount - 1 || !host.terrainMusic) return false;
    if (host.switchAmbientMusic) host.switchAmbientMusic(host.terrainMusic[s.lastTerrain]);
    if (host.setEnvironmentOrigin) host.setEnvironmentOrigin(center);
    s.seedingValid = 0;
    const bool mobile = w.currentPlayerLocalHuman && host.hasMobileHero && host.hasMobileHero();
    if (host.nextHeroButton) host.nextHeroButton(!mobile);
    return true;
}

}  // namespace h3::ui::advmap
