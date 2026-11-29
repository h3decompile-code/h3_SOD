#include "h3/ui/advmap/adv_options.h"

#include <cstdio>

namespace h3::ui::advmap {

namespace {
constexpr int kAdventureSet = 1;          // mouseManager::ADVENTURE_SET
constexpr int32_t kAccept = 0x7805;       // DIALOG_RETURN_ACCEPT
constexpr int kYesNo = 2;                 // normalDialog's type
constexpr int kHeroSamplesDisposed = 10;  // m_heroSamples[0..9] disposed
constexpr int kHeroSamplesLoaded = 11;    // getCursorSampleSet: horse00..horse10
}  // namespace

// advManager::doAdventureOptions GOG 0x41ab00.
void DoAdventureOptions(AdvOptionsHost& host, const AdvOptionsState& s) {
    host.TrimLoopingSounds(4);
    host.SetPointer(0, kAdventureSet);
    const uint8_t saveMobile = s.curHeroMobile;
    host.DemobilizeCurrHero(false, true);
    // The host's: TAdventureOptionsWindow::TAdventureOptionsWindow GOG 0x4051d0, heroWindow::doModal GOG 0x5ff460,
    // TAdventureOptionsWindow::~TAdventureOptionsWindow GOG 0x4056c0.
    host.AdventureOptionsWindow();
    switch (host.DialogReturn()) {
    case kAdvOptViewWorld: host.ViewWorld(0, 0); break;
    case kAdvOptViewPuzzle: host.ViewPuzzle(); break;
    case kAdvOptReplay: host.PlayRecordedEvents(); break;
    case kAdvOptViewScenario: host.ShowScenInfo(); break;
    case kAdvOptDig: host.ProcessSearch(-1, -1, -1); break;
    default: break;
    }
    if (saveMobile) host.MobilizeCurrHero(false, false, true);
}

// advManager::doSystemOptions GOG 0x41ac00. Inlined here: advManager::getCursorSampleSet (sprintf GOG 0x61741e into
// g_text, ResourceManager::GetSample GOG 0x55c720).
bool DoSystemOptions(AdvOptionsHost& host, const AdvOptionsState& s) {
    int32_t result = -1;
    host.TrimLoopingSounds(4);
    host.SetPointer(0, kAdventureSet);
    const uint8_t saveMobile = s.curHeroMobile;
    const int32_t walkSpeed = *s.walkSpeed;
    host.DemobilizeCurrHero(false, true);
    // The host's: TSystemOptionsWindow::TSystemOptionsWindow GOG 0x5b1790, its doModal GOG 0x5b30b0,
    // TSystemOptionsWindow::~TSystemOptionsWindow GOG 0x5b3040.
    host.SystemOptionsWindow();
    switch (host.DialogReturn()) {
    case kSysOptRestart: {
        result = host.DialogReturn();
        screens::NormalDialogArgs a;
        a.text = s.restartPrompt ? s.restartPrompt : "";
        a.type = kYesNo;
        host.NormalDialog(a);
        if (host.DialogReturn() != kAccept) result = -1;
        break;
    }
    case kSysOptLoad:
    case kSysOptQuit:
    case kSysOptMainMenu: result = host.DialogReturn(); break;
    case kSysOptSave: host.SaveGame(false); break;
    default: break;
    }
    if (saveMobile) host.MobilizeCurrHero(false, false, true);
    if (*s.walkSpeed != walkSpeed) {
        for (int i = 0; i < kHeroSamplesDisposed; ++i) host.DisposeHeroSample(i);
        for (int i = 0; i < kHeroSamplesLoaded; ++i) {
            char name[16];
            std::snprintf(name, sizeof name, "horse%02d.wav", i);
            host.GetHeroSample(i, name);
        }
    }
    if (saveMobile) host.MobilizeCurrHero(false, false, true);
    if (result != -1) {
        *s.gameCommand = result;
        return true;
    }
    return false;
}

}  // namespace h3::ui::advmap
