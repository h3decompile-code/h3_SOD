#pragma once
// The adventure options window (homm3-decomp adventureoptionswindow.cpp; GOG addresses): TAdventureOptionsWindow (a
// CAdvPopup at 255, 106, 289 x 387, type 0x12): constructor 0x4051d0, destructor 0x4056c0, windowHandler 0x405730
// (convertID2HelpID inlined), the hover latch g_lastImHoverId 0x65f46c. The view world, puzzle, dig, scenario info and
// replay buttons end the dialog with their id (the caller, advManager::doAdventureOptions, acts on it); the right
// click shows the button's help (Help.txt's adventure options block).
#include <memory>

#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class AdventureOptionsWindow : public AdvPopup {
public:
    enum : int { kViewWorld = 1, kViewPuzzle = 2, kViewScenario = 3, kDig = 4, kReplay = 5, kBackground = 200,
                 kRollover = 201, kAccept = 0x7802 };
    // hasCurrentHero: g_game->getCurrHeroId() != -1 (the dig button); replayAvailable: game::replayAvailable (another
    // player's recorded events); localHuman: g_currentPlayer->isLocalHuman (else no dig nor replay). lastHoverId:
    // g_lastImHoverId, kept by the caller across windows.
    AdventureOptionsWindow(ScreenWorld& world, bool hasCurrentHero, bool replayAvailable, bool localHuman, int& lastHoverId);
    ~AdventureOptionsWindow() override;
    int WindowHandler(Message& msg) override;

    TextWidget* rollover = nullptr;  // m_rolloverWidget
    int& lastHoverId;
};

}  // namespace h3::ui::screens
