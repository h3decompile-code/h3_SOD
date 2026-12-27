#pragma once
// The view world window (homm3-decomp viewwrld.cpp; GOG addresses): TViewWorldWindow (a CAdvPopup over the whole
// screen): constructor 0x5fa600, destructor 0x5fbd60, viewWorldSurfaceHandler 0x5fbdf0, viewWorldUndergroundHandler
// 0x5fbec0, init 0x5fc240, drawWindow (inlined: advManager::vwCompleteDraw), updateViewWorld 0x5fc7a0, the radar's
// drag and windowHandler 0x5fcb10 (the addresses above each port); advManager::viewWorld runs it. The map's drawing (vwCompleteDraw and its
// passes, the layout of init, the radar) is the adventure map view's (h3/ui/advmap/adv_view.h), reached through the
// host below.
#include <functional>
#include <memory>

#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

struct ViewWorldHost {
    int mapWidth = 0, mapHeight = 0, levels = 1;  // g_mapWidth, g_mapHeight, game::getNumMapLevels
    int scale = 11;                               // g_viewWorldScale (7, 11 or 16)
    // TViewWorldWindow::init's layout for the scale (advmap::ViewWorldInit): the viewable cells and the origin
    // around the centre; it also sets the layout globals.
    std::function<void(int x, int y, int z, int& viewableWidth, int& viewableHeight, int& originX, int& originY)> layout;
    std::function<void(int scale, float scaleFloat)> setScale;  // g_viewWorldScale, g_viewWorldScaleFloat
    // advManager::updateRadar(origin, update, 1, g_viewMines, g_viewHeroes, g_viewTowns).
    std::function<void(int x, int y, int z, bool update)> updateRadar;
    // advManager::vwCompleteDraw GOG 0x5fc4c0 (x, y, z, w, h).
    std::function<void(int x, int y, int z, int w, int h)> completeDraw;
    std::function<void()> viewPuzzle;       // advManager::viewPuzzle
    std::function<void()> redrawAdvScreen;  // advManager::redrawAdvScreen(0, 0)
    std::function<void()> fadeScreen;       // heroWindowManager::fadeScreen(1, 4, 0)
    // soundManager::musicPlaying GOG 0x59a3f0 (null: not playing) and switchAmbientMusic GOG 0x59a1e0 of
    // g_terrainMusicIds[m_lastTerrain] (null: none): the handler switches the music back while none plays.
    std::function<bool()> musicPlaying;
    std::function<void()> ambientMusic;
    int halfWidth = 0, halfHeight = 0;      // g_viewHalfWidth, g_viewHalfHeight (the layout's)
};

class ViewWorldWindow : public AdvPopup {
public:
    enum : int { kMagnifyFar = 16, kMagnifyMid = 17, kMagnifyFull = 18, kPuzzle = 19, kRadar = 20, kAccept = 0x7802 };
    // originZ: m_origin.m_z as the constructor finds it (the window's memory before init: the caller's).
    ViewWorldWindow(ScreenWorld& world, ViewWorldHost& host, int originZ);
    ~ViewWorldWindow() override;
    int WindowHandler(Message& msg) override;
    Whose OriginalPlace(int& x, int& y) const override;  // a recording's places (window.h)
    void PlaceHere(int& x, int& y) const override;
    void Init(int x, int y, int z, bool updateFlag);
    void DrawMap();  // drawWindow (inlined): vwCompleteDraw over the view
    void UpdateViewWorld(const Message& msg);
    void RadarMove(int mrx, int mry, float radarDivisor);  // updateRadar
    void SetLevel(int z);  // the surface / underground buttons' handlers

    ViewWorldHost& host;
    int originX = 0, originY = 0, originZ = 0;  // m_origin
    // HD's growth of the window past 800x600 (HD_SOD 0x01020190, the map's area 0x0103f0a0; 0 without its pictures).
    int growX = 0, growY = 0;
    int viewableWidth = 0, viewableHeight = 0;   // m_viewableWidth, m_viewableHeight
    FuncButton* undergroundButton = nullptr;
    FuncButton* surfaceButton = nullptr;
};

// advManager::viewWorld's window part, after its reveal switch (advmap::ViewWorldReveal) and the hero's demobilizing:
// the window over the map's centre, then the adventure screen back. originZ: the window's m_origin.m_z before init -
// in the original the stack frame's old bytes (bits 10..13 of the word at the frame's -0x1e); the constructor hides the
// level buttons by it (the surface button stays shown on a one-level map unless it is 0).
void RunViewWorld(ScreenWorld& world, ViewWorldHost& host, int centerX, int centerY, int centerZ, int originZ = 0);

}  // namespace h3::ui::screens
