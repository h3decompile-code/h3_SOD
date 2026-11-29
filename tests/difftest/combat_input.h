#pragma once
// The combat screen's input (Diff_CombatInput, mode 8 of diff_combat_screen.cpp's ScreenTest; the steps live in
// diff_combat_input.cpp): on a visible battle drawn by both sides, the image's TCombatWindow and ours, then random
// messages through the image's combatManager::processCombatMsg and ours (CombatManager::ProcessMessage).
#include <cstdint>
#include <random>
#include <string>

#include "difftest/combat_stand.h"
#include "difftest/ui_stand.h"
#include "h3/ui/combat/combat_screen.h"

namespace combat_input {

struct Case {
    uistand::Stand& st;
    combat_stand::AttackStand& s;
    combat_stand::World& w;
    h3::ui::CombatScreen& scr;
    uint8_t* cm;
    std::mt19937& r;
    int it;
    int32_t mapKind;
    const h3::combat::PathConstants& pk;
    combat_stand::Counter& state;  // the battle, the window, the calls after each message
    std::string& what;
};

// Arms the stand's traps for the whole test (the session's patches): writePrefs, the spell book's and the options
// window's modal loops, viewArmy, the heroes' screen rectangles, g_smallFont.
void Arm(uistand::Stand& st);
// The model's input state of a battle (the image gets it with WriteWorld): the control, the tactics phase, the spells
// cast, the anti-magic garrison, cursed ground, the info level.
void Prepare(std::mt19937& r, combat_stand::World& w, h3::ui::CombatScreen& scr);
// One battle's messages; the screen and the saved battlefields are compared by the caller afterwards.
void Steps(Case& c);
void Report();
void Release();  // the font reference Arm took

}  // namespace combat_input
