#pragma once
// The adventure map view's control code around the drawing (homm3-decomp advmgr.cpp; GOG addresses): the selected
// hero's route arrows - showRoute 0x418dd0, hideRoute 0x419300 -, the scrolling - screenScroll 0x4195c0 and
// checkScreenScroll 0x419820 with the pointer's scroll zones (mouseInScrollZone, inlined into processHover) - and the
// full redraw of the screen, redrawAdvScreen 0x417420 (the frame AdvMap.pcx in the local player's colours, the window,
// the map and the radar).
//
// The pathfinder (searchArray::seedPosition / buildPath, h3/adv/pathfinder.h), the terrain costs (getTerrainCost,
// h3/adv/adv_step.cpp), the hero context (demobilizeCurrHero, h3/adv/hero_context.h), the mouse and the adventure
// window's widgets are the host's (AdvMapHost).
#include <cstdint>
#include <functional>
#include <vector>

#include "h3/ui/advmap/adv_view.h"

namespace h3::ui::advmap {

// g_routeArrowFrames 0x6782ac: the arrow of a cell from the step into it (column) and the step out of it (row); the
// route array holds frame + 2 (1: the destination's cross), + 25 for the steps past the hero's movement points.
extern const int8_t kRouteArrowFrames[8][8];
// g_normalDirTable 0x678150: the eight directions' steps, north first, clockwise.
extern const int8_t kDirectionSteps[8][2];

// What the control code calls outside the view.
struct AdvMapHost {
    std::function<uint32_t()> time;                       // GameTime::get
    std::function<void()> processMessage;                 // process1WindowsMessage GOG 0x4f7fb0
    uint32_t* animationTimer = nullptr;                   // g_timers[0]: the animation tick's deadline
    int32_t* scrollSpeed = nullptr;                       // g_config.m_windowScrollSpeed (0..2, clamped in place)
    uint32_t* lastScrollTime = nullptr;                   // g_lastMapScrollTime 0x691674
    std::function<void(int& x, int& y)> mouseCoords;      // mouseManager::mouseCoords GOG 0x50d500
    std::function<int()> pointerFrame;                    // mouseManager::getFrame
    std::function<void(int frame)> setPointer;            // mouseManager::setPointer GOG 0x50cca0 (frame, ADVENTURE_SET)
    std::function<void()> demobilizeCurrHero;             // advManager::demobilizeCurrHero(0, 0)
    // g_windowManager->broadcastMessage(MESSAGE_WIDGET 0x200, status (5 set, 6 clear), id, flags).
    std::function<void(int msg, int status, int id, int flags)> broadcast;
    // showRoute's search: seedTo(the hero's destination), then buildPath(hero, 59999) - its result and the path's
    // directions, the last step first (searchArray::getStep(i) for i = 0 .. count - 1).
    std::function<void(Point target)> seedTo;
    std::function<int()> buildPath;
    std::function<std::vector<int>()> pathSteps;
    // getTerrainCost(hero, start, direction, moveLeft).
    std::function<int(const game::HeroState& h, Point start, int direction, int moveLeft)> terrainCost;
    // redrawAdvScreen's window parts, in the original's order: updateButtons(0, 0), updateHeroLocators(-1, 0, 0),
    // updateTownLocators(-1, 0, 0), updateQuestLogButton(0), updBottomView(1, 0, 0), updateResourceDisplay(1, 0),
    // drawWindow(0, -65535, 65535), highlightLocators(0).
    std::function<void()> redrawWindow;
};

// What the control code reads besides the drawing's world.
struct AdvControlWorld {
    int32_t debugLevel = 0;        // g_debugLevel 0x6989c8: hideRoute also acts for the computer while
    int32_t aiHeroMoveActive = 0;  // g_aiHeroMoveActive 0x69ccd4 is set
    int32_t levels = 1;            // game::getNumMapLevels
};

// The view's centre (advManager::getMapCenter): the origin + (9, 8).
Point MapCenter(const AdvMapView& v, const AdvMapWorld& w);
// AdvMap.pcx over the screen; larger than 800x600: grown to the layout's size (redrawAdvScreen's first draw).
void DrawAdvFrame(const res::Pcx8& frame, const ScreenLayout& layout, Bitmap16& screen);

// advManager::updateScreen(0, 0) through the host.
void UpdateAdvScreen(AdvMapView& v, const AdvMapWorld& w, const AdvMapHost& host);

// hideRoute(updateScreen, removeTarget, changeButton): for a local human (or the AI's moves in debug mode) the move
// button dimmed, the current hero's destination dropped (removeTarget), no route; with updateScreen the map redrawn.
void HideRoute(AdvMapView& v, const AdvMapWorld& w, const AdvControlWorld& c, const AdvMapHost& host,
               bool updateScreen, bool removeTarget, bool changeButton);
// showRoute(updateScreen, reseed, changeButton): for a local human, the current hero's route to its destination - the
// arrows along the path (their frames from the steps into and out of each cell, + 25 past the movement points, the
// cross at the end), the move button enabled while any step can be made; no hero, destination or path: hideRoute.
// reseed is not read. With updateScreen the map redrawn.
void ShowRoute(AdvMapView& v, const AdvMapWorld& w, const AdvControlWorld& c, const AdvMapHost& host,
               bool updateScreen, bool reseed, bool changeButton);

// screenScroll(dir, changeMouse): the origin one step (1, 2 or 3 cells by the scroll speed) in direction dir (0 north,
// clockwise; the pointer's frame dir + 32), clamped to -9 .. W - 10 and -8 .. H - 9; if it moved, the hero
// demobilized, the radar and the map redrawn.
void ScreenScroll(AdvMapView& v, const AdvMapWorld& w, const AdvMapHost& host, int dir, bool changeMouse);
// checkScreenScroll: the pointer within 16 pixels of the screen's edges scrolls once every 70 ms (the pointer reset
// when the view could not move).
void CheckScreenScroll(AdvMapView& v, const AdvMapWorld& w, const AdvMapHost& host);
// mouseInScrollZone: the pointer on the screen within the scroll margins.
bool MouseInScrollZone(const AdvMapHost& host);

// setInitialMapOrigin 0x419990: the view of a player's turn. A local human with a current town looks at the town
// (origin = its cell - (9, 8)), a local human without one mobilizes its current hero (mobilizeCurrHero(0, 0, 0)); for
// another player the local player's first hero, else first town, else (0, 0, 0). Then the elevation button, the
// ambient terrain of the view's centre (lastTerrain, the terrain's music - g_terrainMusicIds 0x678330 has nine
// entries: rock reads the byte after it), the environment sounds' origin, reseed and the next-hero button.
struct InitialOriginHost {
    std::function<void()> mobilizeCurrHero;                // advManager::mobilizeCurrHero(0, 0, 0)
    std::function<void(int level)> setElevationToggleImage;  // TAdventureMapWindow::setElevationToggleImage GOG 0x403c40
    std::function<void(int music)> switchAmbientMusic;     // g_soundManager->switchAmbientMusic
    std::function<void(Point center)> setEnvironmentOrigin;  // advManager::setEnvironmentOrigin(center, 1)
    // checkDimNextHeroBut: the next-hero button (11) enabled while the local human current player has a mobile hero.
    std::function<bool()> hasMobileHero;                   // g_currentPlayer->hasMobileHero()
    // heroWindow::widgetSetStatus GOG 0x5feed0 / widgetClearStatus GOG 0x5fef60 (11, 0x4008)
    std::function<void(bool dimmed)> nextHeroButton;
    const uint8_t* terrainMusic = nullptr;                 // g_terrainMusicIds (10 bytes read)
};
struct InitialOriginState {  // advManager fields setInitialMapOrigin writes besides the view's
    int32_t lastTerrain = 0;   // +0x58
    int32_t seedingValid = 0;  // +0x50 (reseed clears it)
};
// false: not reproduced (a town, hero or cell past the lists).
bool SetInitialMapOrigin(AdvMapView& v, const AdvMapWorld& w, const InitialOriginHost& host, InitialOriginState& s);

// redrawAdvScreen(update, forceSaveBorder): AdvMap.pcx in the local player's colours (its cached palette's entries
// 224..255 changed for good), the window (AdvMapHost::redrawWindow), completeDraw(0), updateRadar(0, 1, 0, 0, 0), the
// whole screen with update. forceSaveBorder is not read.
void RedrawAdvScreen(AdvMapView& v, const AdvMapWorld& w, const AdvMapHost& host, const res::Palette16& playerPalette,
                     bool update, bool forceSaveBorder);

// advManager::animateMove GOG 0x480380's frames (the logic has moved the hero and the origin, adv::AnimateMove):
// startCursor(direction)'s walk sequence, the view scrolled from the old cell in steps of the walk speed
// (g_walkSpeedPixels 0x63d6c8, the 10-pixel speed's middle step 12) with completeDraw(0), the map's update (0, 8, 608,
// 544) and GameTime::delayTil (g_scrollDelayValues 0x63d6dc) each frame; the instant speed (and any out of range) draws
// once. dx, dy: the step's -1..1.
struct WalkHost {
    std::function<uint32_t()> time;             // GameTime::get
    std::function<void(uint32_t)> delayTil;     // GameTime::delayTil
    std::function<void()> drawn;                // after each completeDraw (the step's sample)
    int smoothPeriod = 0;  // ms between the pictures of HD's smooth movement; 0: the original's steps
};
void WalkFrames(AdvMapView& v, const AdvMapWorld& w, const WalkHost& host, int speed, int direction, int dx, int dy);

}  // namespace h3::ui::advmap
