#pragma once
// The system options window (homm3-decomp systemoptionswindow.cpp; GOG addresses): TSystemOptionsWindow (a CAdvPopup
// at 159, 56, 481 x 487, type 0x12): constructor 0x5b1790, destructor 0x5b3040, doModal 0x5b30b0, windowHandler
// 0x5b3140 (convertID2HelpID and updateSystemOptions inlined). The six command buttons (load, save, restart, main
// menu, quit, return) end the dialog with their id (load, main menu and quit after the "unsaved game" question); the
// rest set g_config's walk speeds, scroll speed, video quality, volumes and switches, and doModal writes the
// preferences when one changed. The caller is advManager::doSystemOptions (the save, the restart's question).
#include <functional>
#include <memory>

#include "h3/game/prefs.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

// What the window changes and calls outside itself.
struct SystemOptionsWorld {
    game::Config* config = nullptr;  // g_config
    bool tutorial = false;           // g_game->m_isTutorial: the reminder and quick combat are dimmed
    bool remoteOn = false;           // g_remoteOn: the network's arms (the restart and load disabled, CCombatTypeMsg)
    bool soundAvailable = false;     // g_soundManager->m_ds: a volume above 0 can be set
    std::function<void()> clickSample;         // button::s_clickSample through soundManager::memorySample
    std::function<void()> adjustMusicVolumes;  // soundManager::adjustMusicVolumes
    std::function<void()> adjustSoundVolumes;  // soundManager::adjustSoundVolumes
    std::function<void()> writePrefs;          // writePrefs 0x50c1b0
    // The network's quick combat: game::getLocalPlayer GOG 0x4ce9b0 ->m_quickCombat (+0xe4) set, then
    // transmitRemoteData GOG 0x5545f0 of CCombatTypeMsg (RS_COMBAT_TYPE 0x3f1, 0x18 bytes) to every player (0x7f),
    // not compressed, guaranteed.
    std::function<void(int32_t quickCombat)> setLocalQuickCombat;
    std::function<void(const uint8_t* msg, uint32_t size, int32_t toWho, bool compress, bool guaranteed)> transmit;
    // The mod version's Mods button (not the original's): shown when set, it opens the Mods window
    // (h3/ui/mods/mods_window.h) over this one.
    std::function<void()> openMods;
};

class SystemOptionsWindow : public AdvPopup {
public:
    // The command buttons (TMainMenu's ids) and the return.
    enum : int { kLoadGame = 102, kQuit = 105, kSaveGame = 106, kRestart = 107, kMainMenu = 108, kReturn = 0x7802 };
    enum : int {
        kBackground = 200, kMusic0 = 201, kEffects0 = 211, kMusicTypeMidi = 223, kHeroWalk = 224, kHeroJump = 227,
        kAiCanter = 228, kAiNone = 231, kScrollSlow = 232, kScrollFast = 234, kShowPath = 235, kMoveReminder = 236,
        kQuickCombat = 237, kVideoSubtitles = 238, kVideoLow = 239, kVideoHigh = 240, kTownOutlines = 241,
        kAnimateSpellbook = 242,
    };
    enum : int { kMods = 250 };  // the mod version's Mods button (SystemOptionsWorld::openMods)
    SystemOptionsWindow(ScreenWorld& world, SystemOptionsWorld& options);
    ~SystemOptionsWindow() override;
    void DoModal(bool fadeIn) override;
    int WindowHandler(Message& msg) override;

    SystemOptionsWorld& options;
    int32_t quickCombatSave = 0;  // m_quickCombatSave
    bool prefsChanged = false;    // m_prefsChanged

private:
    void UpdateSystemOptions(bool firstUpdate);
    void Select(int first, int last, int chosen, int status);
};

}  // namespace h3::ui::screens
