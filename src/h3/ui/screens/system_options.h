#pragma once
// The system options window (homm3-decomp systemoptionswindow.cpp; GOG addresses): TSystemOptionsWindow (a CAdvPopup
// at 159, 56, 481 x 487, type 0x12): constructor 0x5b1790, destructor 0x5b3040, doModal 0x5b30b0, windowHandler
// 0x5b3140 (convertID2HelpID and updateSystemOptions inlined). The six command buttons (load, save, restart, main
// menu, quit, return) end the dialog with their id (load, main menu and quit after the "unsaved game" question); the
// rest set g_config's walk speeds, scroll speed, video quality, volumes and switches, and doModal writes the
// preferences when one changed. The caller is advManager::doSystemOptions (the save, the restart's question).
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "h3/ui/layer.h"
#include "h3/game/prefs.h"
#include "h3/ui/mods/own_check.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

// What the window changes and calls outside itself.
struct SystemOptionsWorld {
    game::Config* config = nullptr;  // g_config
    bool tutorial = false;           // g_game->m_isTutorial: the reminder and quick combat are dimmed
    bool remoteOn = false;           // g_remoteOn: the network's arms (the restart and load disabled, CCombatTypeMsg)
    bool soundAvailable = false;     // g_soundManager->m_ds: a volume above 0 can be set
    // button::s_clickSample through soundManager::memorySample GOG 0x59a210
    std::function<void()> clickSample;
    std::function<void()> adjustMusicVolumes;  // soundManager::adjustMusicVolumes GOG 0x59a1b0
    std::function<void()> adjustSoundVolumes;  // soundManager::adjustSoundVolumes GOG 0x59a0c0
    std::function<void()> writePrefs;          // writePrefs 0x50c1b0
    // The network's quick combat: game::getLocalPlayer GOG 0x4ce9b0 ->m_quickCombat (+0xe4) set, then
    // transmitRemoteData GOG 0x5545f0 of CCombatTypeMsg (RS_COMBAT_TYPE 0x3f1, 0x18 bytes) to every player (0x7f),
    // not compressed, guaranteed.
    std::function<void(int32_t quickCombat)> setLocalQuickCombat;
    std::function<void(const uint8_t* msg, uint32_t size, int32_t toWho, bool compress, bool guaranteed)> transmit;
    // The mod version's Mods button (not the original's): shown when set, it opens the Mods window
    // (h3/ui/mods/mods_window.h) over this one. With it or the next one the window is a row of buttons taller.
    std::function<void()> openMods;
    // Its graphics button over it: the graphics settings window (h3/ui/mods/graphics_window.h). True: this window closes
    // too, as by "return" (the screen is made anew with no window open).
    std::function<bool()> openGraphics;
    LetterMaker letters;  // the words on the two buttons
    // The mod version's check box "Record the replay", the seventh under the original's six: there when `get` is set.
    // The setter may ask the player and leave the option as it was: the box shows `get` after it. The texts are in the
    // game's code page; the popup of the right click is the label as a heading and `about` under it.
    using OwnCheck = mods::OwnCheck;
    OwnCheck recording;
    // Block B0 part 3, HD.TE's check box (Options::Hd::loaded): its click sets HD.UI.AdvMgr.SkipMapMsgs and writes the
    // ini (FUN_01007c20 "UI.AdvMgr.SkipMapMsgs"): ours sets the skipMapMessages row and saves h3_mod.ini. Unset: the
    // option alone changes.
    std::function<void(bool on)> setSkipMapMessages;
    // HD.TE's Quick Combat box (Options::Hd::plus): the same for HD.QuickCombat, our row quickCombat.
    std::function<void(bool on)> setQuickCombat;
    // HD.Misc.Misc (Options::Hd::restartCheck): the scenario's (not a campaign's) map file is gone. Unset: it is there.
    std::function<bool()> mapFileGone;
    // In a watched replay: a way out by its button's id is the viewer's own, its question too. Restart and save are dimmed, `closed` says why.
    std::function<bool(int command)> leaves;
    std::string closed;
    bool russian = false;  // HD.Language starts with "#ru": the label and the popup in Russian
};

// Block B0 part 3: HD.TE's texts of the check box (HD_SOD 0x0110da30 / "Show object messages", the popup's 0x0110bf0c /
// 0x0110bf2c), cp1251.
const char* HdObjectMessagesLabel(bool russian);
const char* HdObjectMessagesPopup(bool russian);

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
    // The mod version's buttons (SystemOptionsWorld::openMods, openGraphics) and its check box with its label.
    enum : int { kMods = 250, kGraphics = 251, kRecording = 252, kRecordingLabel = 253 };
    SystemOptionsWindow(ScreenWorld& world, SystemOptionsWorld& options);
    ~SystemOptionsWindow() override;
    void DoModal(bool fadeIn) override;
    int WindowHandler(Message& msg) override;
    Whose OriginalPlace(int& x, int& y) const override;
    void PlaceHere(int& x, int& y) const override;

    SystemOptionsWorld& options;
    int32_t quickCombatSave = 0;  // m_quickCombatSave
    bool prefsChanged = false;    // m_prefsChanged

private:
    bool OwnCheckMessage(const Message& msg);
    void UpdateSystemOptions(bool firstUpdate);
    void ShowHdBoxes();
    void Select(int first, int last, int chosen, int status);
    // Where the original has its widgets, for those of its own that the taller window or the closer check boxes moved.
    struct Stand {
        const Widget* widget;
        int x, y;
    };
    std::vector<Stand> theirs_;
};

}  // namespace h3::ui::screens
