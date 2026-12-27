#include "h3/ui/advmap/adv_control.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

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

Point MapCenter(const AdvMapView& v, const AdvMapWorld& w) {
    return Point::Make(v.radarOrigin.x + w.layout.viewCX, v.radarOrigin.y + w.layout.viewCY, v.radarOrigin.z);
}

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
    // The view's centre stays on the map (-9 .. width - 10 and -8 .. height - 9 at 800x600).
    const int cx = w.layout.viewCX, cy = w.layout.viewCY;
    if (x < -cx) x = -cx;
    if (x > w.mapWidth - cx - 1) x = w.mapWidth - cx - 1;
    if (y < -cy) y = -cy;
    if (y > w.mapHeight - cy - 1) y = w.mapHeight - cy - 1;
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
    const int right = w.layout.w - 16, bottom = w.layout.h - 16;
    if (x >= 0 && x < w.layout.w && y >= 0 && y < w.layout.h) {
        if (x < 16)
            dir = y < 16 ? 7 : y > bottom ? 5 : 6;
        else if (x > right)
            dir = y < 16 ? 1 : y > bottom ? 3 : 2;
        else if (y < 16)
            dir = 0;
        else if (y > bottom)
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
    const int w = Layout().w, h = Layout().h;
    if (x < 0 || x >= w || y < 0 || y >= h) return false;
    if (x >= 16 && x <= w - 16 && y >= 16 && y <= h - 16) return false;
    return true;
}

// With HD's files AdvMap.pcx is HD's own, as large as the screen (h3/ui/hd_pictures.h). Without them: the game's one with
// its plain stretches repeated - the edges between the corners, and the leather of the lower right panel.
void DrawAdvFrame(const res::Pcx8& frame, const ScreenLayout& layout, Bitmap16& screen) {
    constexpr PcxBand kColumns{60, 480}, kRows{430, 500};
    if (frame.width == layout.w && frame.height == layout.h)
        DrawPcx8(frame, 0, 0, frame.width, frame.height, screen, 0, 0, false);
    else
        DrawPcx8Stretched(frame, kColumns, kRows, layout.w, layout.h, screen, 0, 0, false);
}

void RedrawAdvScreen(AdvMapView& v, const AdvMapWorld& w, const AdvMapHost& host, const res::Palette16& playerPalette,
                     bool update, bool) {
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (w.localPlayer, host-supplied).
    const int player = w.localPlayer;
    res::Pcx8Resource* bmp = w.res ? res::LoadPcx8(*w.res, "AdvMap.pcx") : nullptr;
    if (bmp) {
        if (player < 0 || player > kPlayerCount - 1) return void(++v.undefined);
        // Inlined here: setPlayerPaletteColors GOG 0x5ffe20 (the player's 32 colours at 224)
        bmp->pcx.pal16.Set(224, playerPalette, size_t(player) * 32, 32);
        DrawAdvFrame(bmp->pcx, w.layout, *w.screen);
        w.res->cache->Release(bmp);
        v.heroLogoShowing = 0;
    }
    // host: redrawWindow - TAdventureMapWindow::updateButtons GOG 0x403f60, updateHeroLocators GOG 0x4032e0,
    // host: redrawWindow - updateTownLocators GOG 0x403420, updateQuestLogButton GOG 0x4039b0,
    // host: redrawWindow - updateResourceDisplay GOG 0x403f00, highlightLocators GOG 0x4038c0 (with updBottomView)
    if (host.redrawWindow) host.redrawWindow();
    CompleteDraw(v, w, false);
    UpdateRadar(v, w, false, true, false, false, false);
    if (update && w.updateScreen) w.updateScreen(0, 0, w.layout.w, w.layout.h);
}

}  // namespace h3::ui::advmap

namespace h3::ui::advmap {

namespace {
// HD.SmoothMovement: HD_VGL.dll 0x600098d0 over animateMove's loop. The map moves at every refresh of the display, by the
// speed's pixels a refresh, and is drawn when its place in whole pixels changed.
void SmoothWalk(AdvMapView& v, const WalkHost& host, int speed, int dx, int dy, const std::function<void()>& frame) {
    static const float kPixelsPer50Ms[4] = {4, 8, 12, 16};
    constexpr int kTile = ScreenLayout::kTile, kLastWalkFrame = 7;
    const float step = float(host.smoothPeriod) * kPixelsPer50Ms[speed] / 50.0f;
    const int drawsPerFrame = std::max(1, int(std::nearbyint(50.0 / host.smoothPeriod)));
    static int draws = 0;  // 0x6000c44c, never reset
    v.scrollX = dx * kTile, v.scrollY = dy * kTile;
    float x = float(v.scrollX), y = float(v.scrollY);
    const auto show = [&](int toX, int toY) {
        const uint32_t next = host.time() + uint32_t(host.smoothPeriod);
        const bool moved = toX != v.scrollX || toY != v.scrollY;
        v.scrollX = toX, v.scrollY = toY;
        if (moved) {
            frame();
            // completeDraw took the hero's next frame: taken back unless its 50 ms are over.
            if (draws++ % drawsPerFrame) v.cursorFrameCount = v.cursorFrameCount == 0 ? kLastWalkFrame : v.cursorFrameCount - 1;
        }
        host.delayTil(next);
    };
    constexpr double kCell = 32;  // pixels
    for (int left = int(std::ceil(kCell / step)) - 1; left > 0; --left) {
        x -= float(dx) * step, y -= float(dy) * step;
        show(int(std::ceil(x)), int(std::ceil(y)));
    }
    show(0, 0);
}
}  // namespace

void WalkFrames(AdvMapView& v, const AdvMapWorld& w, const WalkHost& host, int speed, int direction, int dx, int dy) {
    static const int kWalkPixels[5] = {2, 8, 10, 16, 32};
    static const int kDelays[5] = {100, 50, 50, 50, 100};
    constexpr int kInstant = 4, kIrregular = 10, kIrregularMiddle = 12, kTile = ScreenLayout::kTile;
    v.cursorSequence = StandSequence(direction) + kWalkSequence;
    v.heroMoving = 1;
    v.scrollX = v.scrollY = 0;
    const auto frame = [&] {
        CompleteDraw(v, w, false);
        if (host.drawn) host.drawn();
        if (w.updateScreen) w.updateScreen(0, 8, 608 + w.layout.dx, 544 + w.layout.dy);
    };
    if (speed < 0 || speed >= kInstant) {
        frame();
    } else if (host.smoothPeriod > 0) {
        SmoothWalk(v, host, speed, dx, dy, frame);
    } else {
        const int step = kWalkPixels[speed], frames = kTile / step;
        v.scrollX = dx * kTile;
        v.scrollY = dy * kTile;
        for (int i = 0; i < frames; ++i) {
            const uint32_t next = host.time() + uint32_t(kDelays[speed]);
            const int by = step == kIrregular && i == 1 ? kIrregularMiddle : step;
            v.scrollX -= dx * by;
            v.scrollY -= dy * by;
            frame();
            host.delayTil(next);
        }
    }
    v.heroMoving = 0;
}

bool SetInitialMapOrigin(AdvMapView& v, const AdvMapWorld& w, const InitialOriginHost& host, InitialOriginState& s) {
    v.lastHoverX = v.lastHoverY = 0;
    // Inlined here: playerData::isLocalHuman GOG 0x4bad80 (w.currentPlayerLocalHuman, g_currentPlayer's).
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (players[w.localPlayer] in the computer's arm).
    // Inlined here: type_point::isValid GOG 0x4b1330 (CellOfPoint: getCell's cell 0 for an invalid centre).
    const int32_t current = w.currentPlayer;
    const map::NewMapGame& g = *w.game;
    if (current < 0 || current >= 8) return false;
    const int8_t currentTown = g.players[size_t(current)].currentTown;
    if (w.currentPlayerLocalHuman && currentTown != -1) {
        if (currentTown < 0 || size_t(currentTown) >= g.towns.size()) return false;
        const game::TownState& t = g.towns[size_t(currentTown)];
        v.radarOrigin = Point::Make(t.x - w.layout.viewCX, t.y - w.layout.viewCY, t.z);
    } else if (w.currentPlayerLocalHuman) {
        // host: mobilizeCurrHero - advManager::mobilizeCurrHero GOG 0x4175e0 (0, 0, 0) in the turn's hero context.
        if (host.mobilizeCurrHero) host.mobilizeCurrHero();
    } else {
        const int32_t local = w.localPlayer;
        if (local < 0 || local >= 8) return false;
        const map::PlayerState& p = g.players[size_t(local)];
        if (p.heroCount > 0) {
            const int32_t id = p.heroes[0];
            if (id < 0 || size_t(id) >= g.heroes.size()) return false;
            const game::HeroState& h = g.heroes[size_t(id)];
            v.radarOrigin = Point::Make(h.x - w.layout.viewCX, h.y - w.layout.viewCY, h.z);
        } else if (g.playerTowns[size_t(local)].count > 0) {
            const int id = g.playerTowns[size_t(local)].towns[0];
            if (id < 0 || size_t(id) >= g.towns.size()) return false;
            const game::TownState& t = g.towns[size_t(id)];
            v.radarOrigin = Point::Make(t.x - w.layout.viewCX, t.y - w.layout.viewCY, t.z);
        } else {
            v.radarOrigin = Point::Make(0, 0, 0);
        }
    }
    if (host.setElevationToggleImage) host.setElevationToggleImage(v.radarOrigin.z);
    const Point center = MapCenter(v, w);
    const map::MapCell* cell = CellOfPoint(w, center);
    if (!cell) return false;
    s.lastTerrain = int8_t(cell->terrain);
    if (s.lastTerrain < 0 || s.lastTerrain > kTerrainCount - 1 || !host.terrainMusic) return false;
    if (host.switchAmbientMusic) host.switchAmbientMusic(host.terrainMusic[s.lastTerrain]);
    // host: setEnvironmentOrigin - advManager::setEnvironmentOrigin GOG 0x4183d0 (center, 1)
    if (host.setEnvironmentOrigin) host.setEnvironmentOrigin(center);
    s.seedingValid = 0;
    // checkDimNextHeroBut GOG 0x419450, inline. host: hasMobileHero - playerData::hasMobileHero GOG 0x4bab90.
    const bool mobile = w.currentPlayerLocalHuman && host.hasMobileHero && host.hasMobileHero();
    if (host.nextHeroButton) host.nextHeroButton(!mobile);
    return true;
}

}  // namespace h3::ui::advmap
