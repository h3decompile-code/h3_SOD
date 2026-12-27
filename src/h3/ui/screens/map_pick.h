#pragma once
// The adventure spells' windows (homm3-decomp dimensiondoorwindow.cpp, towngatewindow.cpp; GOG addresses).
//   TDimensionDoorWindow (0x64, a CAdvPopup over the screen): constructor 0x4916f0, destructor 0x491890,
//   windowHandler 0x491900, exitDialog 0x491ac0. TSkuttleBoatWindow (the same shape): constructor 0x491af0,
//   destructor 0x491c90, windowHandler 0x491d00, exitDialog 0x491eb0. The window covers the adventure map with an
//   invisible border; the hovered cell of the map (advManager's m_lastHoverX / Y) picks the target, the pointer shows
//   whether it may be picked, a click on an allowed cell ends the window with m_dialogReturn 1 (else 0).
//   TTownGateWindow (0x7c, a CAdvPopup at 247, 65): constructor 0x5c1ab0, destructor 0x5c2370, addTown 0x5c2400,
//   updateTownLocator 0x5c25b0, updateTownLocators (inlined), doModal 0x5c2770, windowHandler 0x5c2840,
//   townGateSliderCallback 0x5c2980: a list of towns (Town Portal's destinations, or Inferno's Castle Gate's), the
//   choice's town in m_dialogReturn (-1 cancel).
#include <cstdint>
#include <functional>
#include <vector>

#include "h3/map/h3m_map.h"
#include "h3/ui/screens/adv_popup.h"
#include "h3/ui/widgets.h"

namespace h3::ui::screens {

// What the cell picking windows read of the adventure manager.
struct MapPickWorld {
    int mapX = 0, mapY = 0, mapWidth = 0, mapHeight = 0;  // m_advWindow->m_mapWidget's rectangle (inMapArea)
    int32_t* lastHoverX = nullptr;                         // advManager::m_lastHoverX (+0xec)
    int32_t* lastHoverY = nullptr;                         // advManager::m_lastHoverY (+0xf0)
    uint32_t radarOrigin = 0;                              // advManager::m_radarOrigin (+0xe4)
    int cellsWide = 0, cellsHigh = 0;                      // g_mapWidth, g_mapHeight (getCell's validity)
    const map::MapBody* body = nullptr;                    // m_fullMap's cells
    // advManager::completeDraw(0) 0x40f870 and advManager::updateScreen(0, 0) 0x40f270 (the map's animation).
    std::function<void()> completeDraw;
    // The animation's timer the window tests (g_timers[0]); null: the UI's timers[0].
    const uint32_t* animationTimer = nullptr;
};

class MapPickWindow : public AdvPopup {
public:
    enum Kind : int { kDimensionDoor = 0, kSkuttleBoat = 1 };
    MapPickWindow(ScreenWorld& world, const MapPickWorld& pick, Kind kind);
    ~MapPickWindow() override;
    int WindowHandler(Message& msg) override;
    int ExitDialog(Message& msg) override;
    void PlaceFrom(const ScreenLayout& was, int& x, int& y) const override;  // the map's cells

    const MapPickWorld& pick;
    Kind kind;

private:
    // advManager::getCell(get_mouse_map_point()): the hovered cell, cell (0, 0, 0) off the map. nullptr: past the
    // cells (refused).
    const map::MapCell* HoveredCell() const;
};

class TownGateWindow : public AdvPopup {
public:
    enum : int {
        kBackground = 0, kTitle = 1, kSelectText = 2, kIcon = 3, kTown0 = 4, kTown8 = 12, kSelector = 13,
        kSlider = 14, kTownEntries = 9, kOk = 0x7802, kCancel = 0x7801
    };
    // adventureSpell: Town Portal (the spell's name and scroll), else the Castle Gate (no title, the hall's picture).
    TownGateWindow(ScreenWorld& world, bool adventureSpell);
    ~TownGateWindow() override;
    void AddTown(int town);
    // doModal: the slider's range, the list, the OK button disabled, heroWindow::doModal(0). Returns m_dialogReturn
    // (the town, or -1).
    int Run();
    int WindowHandler(Message& msg) override;
    void UpdateTownLocators();

    std::vector<int> towns;  // m_towns (+0x60)
    int topTown = 0;         // m_topTown
    int selectedTown = -1;   // m_selectedTown
    bool adventureSpell;     // m_adventureSpell

private:
    void UpdateTownLocator(int i);
};

}  // namespace h3::ui::screens
