#pragma once
// The adventure screen's two option buttons (homm3-decomp advmgr.cpp; GOG addresses):
//   advManager::doAdventureOptions 0x41ab00 - TAdventureOptionsWindow, then its choice: the view world, the puzzle,
//   the replay (game::playRecordedEvents 0x49d7a0), the scenario's information (game::showScenInfo 0x513740), the dig
//   (advManager::processSearch(-1, -1, -1) 0x40ec90);
//   advManager::doSystemOptions 0x41ac00 - TSystemOptionsWindow, then the restart's question (genrltxt 68, yes / no),
//   the save (saveGame(0) 0x418160), the load / quit / restart / main menu as g_gameCommand; a changed hero walk speed
//   disposes the ten hero step samples and loads the eleven horse%02d.wav again (getCursorSampleSet, inlined).
// Both start with trimLoopingSounds(4), the pointer (setPointer(0, ADVENTURE_SET)) and demobilizeCurrHero(0, 1) and
// mobilize the hero again at the end when it was mobile (doSystemOptions twice: the original calls it twice).
// The windows and the arms' functions are the host's (each ported and diff-tested on its own).
#include <cstdint>

#include "h3/ui/screens/screen.h"

namespace h3::ui::advmap {

class AdvOptionsHost {
public:
    virtual ~AdvOptionsHost() = default;
    virtual void TrimLoopingSounds(int max) = 0;                       // advManager::trimLoopingSounds GOG 0x41a1e0
    virtual void SetPointer(int frame, int set) = 0;                   // mouseManager::setPointer GOG 0x50cca0
    virtual void DemobilizeCurrHero(bool a, bool b) = 0;               // advManager::demobilizeCurrHero GOG 0x417680
    virtual void MobilizeCurrHero(bool a, bool b, bool c) = 0;         // advManager::mobilizeCurrHero GOG 0x4175e0
    // The windows built, run modally and destroyed; the window manager's m_dialogReturn is the host's DialogReturn.
    virtual void AdventureOptionsWindow() = 0;  // TAdventureOptionsWindow GOG 0x4051d0, doModal(0) 0x5ff460, ~ 0x4056c0
    virtual void SystemOptionsWindow() = 0;     // TSystemOptionsWindow GOG 0x5b1790, doModal 0x5b30b0, ~ 0x5b3040
    virtual int32_t& DialogReturn() = 0;        // g_windowManager->m_dialogReturn
    virtual void ViewWorld(int a, int b) = 0;   // advManager::viewWorld GOG 0x5fbf90
    virtual void ViewPuzzle() = 0;              // advManager::viewPuzzle GOG 0x41a7f0
    virtual void PlayRecordedEvents() = 0;      // game::playRecordedEvents GOG 0x49d7a0
    virtual void ShowScenInfo() = 0;            // game::showScenInfo GOG 0x513740
    virtual void ProcessSearch(int a, int b, int c) = 0;  // advManager::processSearch GOG 0x40ec90
    virtual void NormalDialog(const screens::NormalDialogArgs& a) = 0;  // normalDialog GOG 0x4f6570 (sets DialogReturn)
    virtual void SaveGame(bool campaignWinMode) = 0;                    // saveGame GOG 0x418160
    virtual void DisposeHeroSample(int index) = 0;  // m_heroSamples[index]->dispose (virtual +4)
    // ResourceManager::GetSample GOG 0x55c720 of the name into m_heroSamples[index].
    virtual void GetHeroSample(int index, const char* name) = 0;
};

struct AdvOptionsState {
    uint8_t curHeroMobile = 0;            // advManager::m_curHeroMobile (+0x20c)
    int32_t* walkSpeed = nullptr;         // g_config.m_walkSpeed[1] (0x69875c): the window may change it
    int32_t* gameCommand = nullptr;       // g_gameCommand 0x6976d8
    const char* restartPrompt = "";       // genrltxt 68 (g_generalText)
};

// The dialog return's ids (TAdventureOptionsWindow; the system options' commands).
enum : int32_t {
    kAdvOptViewWorld = 1, kAdvOptViewPuzzle = 2, kAdvOptViewScenario = 3, kAdvOptDig = 4, kAdvOptReplay = 5,
    kSysOptLoad = 102, kSysOptQuit = 105, kSysOptSave = 106, kSysOptRestart = 107, kSysOptMainMenu = 108
};

void DoAdventureOptions(AdvOptionsHost& host, const AdvOptionsState& s);
// true: g_gameCommand was set (the game leaves the adventure screen).
bool DoSystemOptions(AdvOptionsHost& host, const AdvOptionsState& s);

}  // namespace h3::ui::advmap
