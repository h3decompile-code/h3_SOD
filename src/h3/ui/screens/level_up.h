#pragma once
// The hero's level-up window (homm3-decomp levelupwindow.cpp; GOG addresses): TLevelUpWindow (a CAdvPopup at 205, 65,
// 385 x 470, type 0x12): constructor 0x4f8880, destructor 0x4f9730, windowHandler 0x4f9780 with g_levelUpWindow
// 0x699634 (this window) and the hover latch g_lastImHoverId 0x67fa34; g_dialogDeadline 0x697784 (the turn timer's
// and the solo seat's timeout). hero::checkLevel (h3/game/hero_level.h) opens it for a local human: the gained
// primary skill, and up to two secondary skills to choose from (icons: skill * 3 + 3 + level).
#include <cstdint>
#include <functional>
#include <string>

#include "h3/adv/turn_duration.h"
#include "h3/game/hero_state.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class LevelUpWindow : public AdvPopup {
public:
    enum : int {
        kBackground = 2000, kPortrait, kText1, kText2, kText3, kText4, kText5, kText6, kText7, kPrimarySkill,
        kSkillIcon1, kSkillIcon2, kSkillBorder1, kSkillBorder2, kAccept = 0x7802,
    };
    enum : int { kTimeout = 9999 };
    // gainedSkill: the primary skill (0..3); firstChoice / secondChoice: secskill.def frames (-1: none). deadline:
    // g_dialogDeadline as the constructor leaves it (the caller's: 15 s with the turn timer close or a remote
    // player, 2 s for the solo seat; 0 none).
    LevelUpWindow(ScreenWorld& world, const game::HeroState& hero, int gainedSkill, int firstChoice, int secondChoice,
                  uint32_t deadline);
    ~LevelUpWindow() override;
    // TLevelUpWindow::windowHandler inside HD.UI.Ext.LvlUpDlg's (HD_SOD 0x010387c0, mod::Options::Hd::levelUpWindow): the
    // portrait opens the hero screen, two clicks on a skill within kDoubleClick take it.
    int WindowHandler(Message& msg) override;
    int WindowHandlerOriginal(Message& msg);
    static constexpr uint32_t kDoubleClick = 300;

    int leftSkill, rightSkill, selected = 0;
    uint32_t deadline;
    int lastHoverId = -1;  // g_lastImHoverId 0x67fa34 (the original's is static: -1 at the start)

private:
    void Select(int border);
    const bool hd_;     // HD's constructor hook 0x01038710 ran: the window knows its hero
    const int heroId_;
};

// What the constructor reads for g_dialogDeadline.
struct LevelUpTimes {
    bool remoteOn = false;                 // g_remoteOn 0x69954c
    bool currentLocalHuman = true;         // g_currentPlayer->isLocalHuman() 0x4bad80
    const adv::TurnDuration* turn = nullptr;  // g_turnDuration 0x69d630
    adv::TurnDurationWorld turnWorld;      // its world; time() is GameTime::get 0x4f82e0
    bool goSolo = false;                   // g_goSolo 0x691209
};

// The constructor's g_dialogDeadline (TLevelUpWindow::TLevelUpWindow GOG 0x4f8880, its two parts): now + 15 s in a
// network game when the current player is not a local human, now + 15 s when the turn timer is on with less than 15 s
// left, now + 2 s for the solo seat; otherwise the global as it was (`current`). Each "now" is a clock read.
uint32_t LevelUpDeadline(uint32_t current, const LevelUpTimes& t);

// hero::checkLevel GOG 0x4da720 between the window's constructor and doModal: with game::isMultiplayer() (g_remoteOn or
// the hot seat) and g_turnDuration.isExpired() (read only then), g_dialogDeadline = 15000 - an absolute tick (asm
// GOG 0x4daa7f, 0x4daaf6, 0x4dac0a: `mov [0x697784], 3A98h`), long past: the window times out at its first check and
// the AI's choice is taken (9999).
constexpr uint32_t kCheckLevelExpiredDeadline = 15000;
uint32_t CheckLevelDeadline(uint32_t deadline, bool multiplayer, const std::function<bool()>& turnExpired);

}  // namespace h3::ui::screens
