#include "h3/ui/advmap/computer_screen.h"

#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::advmap {

namespace {

constexpr int kDefaultView = 0;  // overrideBottomView: BOTTOM_VIEW_DEFAULT
constexpr int kNewTurnView = 1;     // BOTTOM_VIEW_1 (the new turn)
constexpr int kForever = 9999999;   // the override's time (0x98967f ms)
constexpr int kDefaultPointerSet = 0;
constexpr int kDialogOk = 1, kFlagIcon = 10;

// setComputerScreenWidgetsEnabled (inlined): heroWindow::getWidget GOG 0x5feff0 of the cast spell (8), move (7),
// sleep (6) and end turn (12) buttons and their virtual enable (+0x24). getWidget's null is dereferenced by the
// original; the adventure window always has the four.
void SetWidgetsEnabled(AdvWindow& w, bool enabled) {
    for (int id : {kCastSpellId, kMoveId, kSleepId, kEndTurnId})
        if (Widget* p = w.GetWidget(id)) p->Enable(enabled);
}

screens::ScreenWorld& Sw(ComputerScreen& c) { return *c.window->world.sw; }
bool CurrentHuman(ComputerScreen& c) {
    screens::ScreenWorld& sw = Sw(c);
    return sw.game->players[size_t(sw.currentPlayer)].human != 0;
}

}  // namespace

// game::cancelComputerScreen GOG 0x4ca530.
void CancelComputerScreen(ComputerScreen& c) {
    *c.completeDrawEnabled = 1;
    if (c.updateRadar) c.updateRadar();  // advManager::updateRadar GOG 0x413790 (1, 1, 0, 0, 0)
    SetWidgetsEnabled(*c.window, true);
}

// game::showComputerScreen GOG 0x4ca5b0. Callees: advManager::completeDraw GOG 0x40f870, the window's
// updateHeroLocators GOG 0x4032e0, updateTownLocators GOG 0x403420, updateQuestLogButton GOG 0x4039b0,
// advManager::updBottomView GOG 0x415de0, updateResourceDisplay GOG 0x403f00, advManager::updateScreen GOG 0x40f270,
// heroWindow::drawWindow (virtual +0x14), heroWindowManager::updateScreen GOG 0x602bd0, game::showHeroesLogo GOG
// 0x4ca780; playerData::isHuman GOG 0x4bada0 inlined.
void ShowComputerScreen(ComputerScreen& c) {
    AdvWindow& w = *c.window;
    screens::ScreenWorld& sw = Sw(c);
    SetWidgetsEnabled(w, false);
    if (c.blackoutComputer && !CurrentHuman(c)) {
        // The computer drawn as if local; the GOG build writes 0 back (not the flag it found: Mac keeps it).
        sw.playerIsLocal[size_t(sw.currentPlayer)] = 1;
        w.world.completeDrawAllCells = 1;
        if (c.completeDraw) c.completeDraw(true);
        w.UpdateHeroLocators(-1, true, false);
        w.UpdateTownLocators(-1, true, false);
        w.UpdateQuestLogButton(true);
        UpdBottomView(*c.bottomView, w, true, true, true);
        w.UpdateResourceDisplay(true, true);
        if (c.advUpdateScreen) c.advUpdateScreen(0, 1);
        w.world.completeDrawAllCells = 0;
        sw.playerIsLocal[size_t(sw.currentPlayer)] = 0;
    } else {
        w.UpdateHeroLocators(-1, true, false);
        w.UpdateTownLocators(-1, true, false);
        w.UpdateQuestLogButton(true);
        UpdBottomView(*c.bottomView, w, true, true, true);
        w.UpdateResourceDisplay(true, true);
        w.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        w.ui.wm->UpdateFull(0, 0, Layout().w, Layout().h);
    }
    if (!CurrentHuman(c) && c.showHeroesLogo) c.showHeroesLogo();
}

// game::waitForPlayer GOG 0x4ca840. Callees: mouseManager::setPointer GOG 0x50cca0 (the host's SetPointer),
// playerData::isLocalHuman GOG 0x4bad80 (inlined), advManager::overrideBottomView GOG 0x415d60,
// soundManager::stopMP3 GOG 0x59b010, loadPlaySample GOG 0x59a470, advManager::completeDraw GOG 0x40f870, the window's
// updateHeroLocators GOG 0x4032e0, updateTownLocators GOG 0x403420, updateQuestLogButton GOG 0x4039b0, updateButtons
// GOG 0x403f60, TResourceDisplay::clear GOG 0x559020, game::showHeroesLogo GOG 0x4ca780,
// heroWindowManager::updateScreen GOG 0x602bd0, normalDialog GOG 0x4f6570 (the host's NormalDialog), waitEndSample GOG
// 0x59a4c0.
void WaitForPlayer(ComputerScreen& c, const char* text, int player) {
    if (!c.blackoutPlayer || c.numHumanPlayers <= 1 || c.remoteOn) return;
    AdvWindow& w = *c.window;
    screens::ScreenWorld& sw = Sw(c);
    sw.host->SetPointer(0, kDefaultPointerSet);
    w.world.completeDrawAllCells = 1;
    OverrideBottomView(*c.bottomView, w.world, sw.LocalHuman(sw.currentPlayer) ? kNewTurnView : kDefaultView,
                       kForever);
    if (c.playSounds) *c.playSounds = 1;
    if (c.stopMp3) c.stopMp3();
    const uint64_t sample = c.loadPlaySample ? c.loadPlaySample("NewWeek.wav") : 0;
    if (c.completeDraw) c.completeDraw(true);
    w.UpdateHeroLocators(0, true, false);
    w.UpdateTownLocators(0, true, false);
    w.UpdateQuestLogButton(true);
    w.UpdateButtons(true, false);
    w.resourceDisplay->Clear();
    if (c.showHeroesLogo) c.showHeroesLogo();
    w.ui.wm->UpdateFull(0, 0, Layout().w, Layout().h);
    w.world.completeDrawAllCells = 0;
    screens::NormalDialogArgs a;
    a.text = text ? text : "";
    a.type = kDialogOk;
    a.res1 = kFlagIcon;
    a.extra1 = player;
    sw.host->NormalDialog(a);
    if (c.waitEndSample) c.waitEndSample(sample, -1);
    w.UpdateHeroLocators(0, true, false);
    w.UpdateTownLocators(0, true, false);
    w.UpdateQuestLogButton(true);
}

}  // namespace h3::ui::advmap
