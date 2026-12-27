#pragma once
// SoD_SP's HeroFusion (option 37; re/notes/hd-logic-specs.md 5 "HeroFusion"): the guards that keep two heroes off one
// cell. Its one piece of state is a byte of the exe's object traits table: the Border Gate's (type 212) blocksLanding,
// written from the option at newMap / loadGame and after a save's SoD_SP event (SodSpSession::fusionTraits), read by
// hero::canLand, the pathfinder, the AI's danger grid and the cursor. The guards themselves are in the ported
// functions (adv_step.cpp, pathfinder.cpp, object_visit*.cpp, split_window.cpp).
#include <cstdint>
#include <string>

#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"

namespace h3::mod {

inline constexpr int32_t kFusionBorderGate = 212;

// The option with SoD_SP loaded (the shipyard's and canLand's hooks: no multiplayer test).
inline bool HeroFusionOn() { return SodSp(&Options::SodSp::heroFusion); }
// The option in single player (the other guards).
inline bool HeroFusionSp() { return HeroFusionOn() && !Multiplayer(); }

// akAdvObjectTypeTraits[type].blocksLanding as the exe holds it: the table's value, but the Border Gate's byte is
// SoD_SP's while it is loaded (its newMap / loadGame hooks write it either way).
inline uint8_t BlocksLanding(int32_t type, uint8_t tableValue) {
    if (type != kFusionBorderGate || !SodSpLoaded()) return tableValue;
    const uint8_t v = SodSpSessionState().fusionTraits;
    if (v != tableValue) NoteChange("HeroFusion: the Border Gate blocks landing");
    return v;
}

// The prison's message when HeroFusion keeps a hero standing on the prison out (dispatchEvent's HiHook 0x4a992c,
// handler 0x1001bb10): SoD_SP's Lang key `prison_fusion` (its eng.json; the host may set the language's text).
inline std::string& PrisonFusionText() {
    static std::string s = "{Hero Fusion} is disabled.\nPlease move off the Prison and try again.";
    return s;
}

}  // namespace h3::mod
