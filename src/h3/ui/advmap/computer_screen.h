#pragma once
// The hot-seat handover ("blackout") screen and the computer's turn screen (homm3-decomp game.cpp; GOG addresses):
//   game::waitForPlayer 0x4ca840 - between two human players of one machine (g_blackoutPlayer, more than one human,
//   no network) the map is drawn without the shroud's player, the hero and town lists emptied, the resource bar
//   cleared, the heroes' logo over the radar, NewWeek.wav plays and the next player's flag waits in a message box;
//   game::showComputerScreen 0x4ca5b0 - a computer's turn: the four turn buttons off, the screen drawn (with "Blackout
//   Computer" the map as if the computer were local; the GOG build then clears the player's local flag instead of
//   restoring it), the logo;
//   game::cancelComputerScreen 0x4ca530 - complete drawing on again, the radar, the buttons on.
// setComputerScreenWidgetsEnabled (the Mac's helper) is inlined into both. game::showHeroesLogo 0x4ca780 is
// adv_radar.cpp's ShowHeroesLogo, TResourceDisplay::clear 0x559020 screens::ResourceDisplay::Clear.
#include <cstdint>
#include <functional>

#include "h3/ui/advmap/adv_window.h"

namespace h3::ui::advmap {

// What the three functions read and call besides the adventure window. The map drawing, the radar, the logo and the
// sounds are the host's (each diff-tested elsewhere: Diff_AdvMap, Diff_AdvMapControl).
struct ComputerScreen {
    AdvWindow* window = nullptr;               // g_advManager->m_advWindow (+0x44)
    BottomViewState* bottomView = nullptr;     // g_advManager's bottom view state
    int32_t* completeDrawEnabled = nullptr;    // g_completeDrawEnabled 0x6989c0
    // g_completeDrawAllCells 0x699538 is window->world.completeDrawAllCells (the host's completeDraw reads it there).
    bool blackoutComputer = false;  // g_config.m_blackoutComputer 0x698790
    int32_t blackoutPlayer = 0;     // g_blackoutPlayer 0x6993dc
    int32_t numHumanPlayers = 0;    // g_numHumanPlayers 0x699274
    int32_t remoteOn = 0;           // g_remoteOn 0x69954c
    int32_t* playSounds = nullptr;  // g_soundManager->m_playSounds (+0x84)
    std::function<void(bool force)> completeDraw;   // advManager::completeDraw(force) GOG 0x40f870
    std::function<void()> updateRadar;              // advManager::updateRadar(1, 1, 0, 0, 0) GOG 0x413790
    std::function<void(int a, int b)> advUpdateScreen;  // advManager::updateScreen(a, b) GOG 0x40f270
    std::function<void()> showHeroesLogo;           // game::showHeroesLogo GOG 0x4ca780 (ShowHeroesLogo)
    std::function<void()> stopMp3;                  // soundManager::stopMP3 GOG 0x59b010
    std::function<uint64_t(const char* name)> loadPlaySample;     // loadPlaySample GOG 0x59a470 (a SAMPLE2)
    std::function<void(uint64_t sample, int time)> waitEndSample;  // waitEndSample GOG 0x59a4c0
};

void CancelComputerScreen(ComputerScreen& c);
void ShowComputerScreen(ComputerScreen& c);
// waitForPlayer(text, player): nothing unless g_blackoutPlayer, more than one human and no network game; the
// dialog's answer is not read.
void WaitForPlayer(ComputerScreen& c, const char* text, int player);

}  // namespace h3::ui::advmap
