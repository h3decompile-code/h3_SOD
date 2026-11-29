#pragma once
// The combat options window (homm3-decomp combatoptionswindow.cpp; GOG addresses): TCombatOptionsWindow's constructor
// 0x46e3b0 (with the inlined highlight helpers), destructor 0x46f700, doModal 0x46f780 and
// combatOptionsWindowHandler 0x46f7b0 (with convertID2HelpID and updateCombatOptions inlined). The options are
// g_config's (h3/game/prefs.h): the volumes, the combat speed, the auto combat options, the creature info level, the
// grid, the shadows and the spellbook animation; Default runs setDefaultCombatOptions 0x50b700. A right click shows
// Help.txt's "Combat Options" text; a volume set from 0 without DirectSound shows "audio unavailable".
#include <cstdint>
#include <functional>

#include "h3/game/prefs.h"
#include "h3/game/texts.h"
#include "h3/ui/widgets.h"
#include "h3/ui/window.h"

namespace h3::ui {

struct CombatOptionsInputs {
    game::Config* config = nullptr;           // g_config (changed by the window)
    const game::GameTexts* texts = nullptr;
    int32_t panelPlayer = 0;                  // m_playerIds[m_currentSide]: the background's colours
    bool directSound = true;                  // g_soundManager->m_ds
    // normalDialog(text, 1, ...): the "audio unavailable" message.
    std::function<void(const char* text)> message;
    std::function<void()> adjustMusicVolumes, adjustSoundVolumes, writePrefs;  // the sound manager's, writePrefs
};

class CombatOptionsWindow : public Window {
public:
    enum : int {
        kBackground = 200, kDefault = 201, kMusicVolume0 = 202, kEffectsVolume0 = 212, kAutoCreatures = 225,
        kAutoSpells, kAutoCatapult, kAutoBallista, kAutoFirstAidTent, kCombatSpeed0, kCombatSpeed1, kCombatSpeed2,
        kInfoVerbose, kInfoCompact, kShowGrid, kMovementShadow, kMouseShadow, kAnimateSpellbook, kAccept = 0x7802
    };
    CombatOptionsWindow(Ui& ui, const CombatOptionsInputs& in);
    ~CombatOptionsWindow() override;
    // doModal: the dialog with combatOptionsWindowHandler, then writePrefs when anything changed.
    void RunModal();
    static int OptionsHandler(Message& msg);

    bool prefsChanged = false;  // +0x4c
    bool refused = false;       // the background's colours of no player (not reproduced)

private:
    void HighlightCombatSpeed();
    void SetFrame(int id, int frame);
    void ShowVolume(int first, int volume);
    CombatOptionsInputs in_;
};

}  // namespace h3::ui
