#pragma once
// The combat screen's drawing primitives called directly (Diff_CombatScreen_Primitives, mode 9 of
// diff_combat_screen.cpp's ScreenTest; the steps live in diff_combat_ui2.cpp): on a visible battle drawn by both
// sides, the image's functions and ours with random arguments the sequences do not give - doBolt's rays and forks of
// every colour, thickness and wander from anywhere on the screen (addBolt's clamps, resetBoltAngle's quadrants),
// the spell effects at the field's edges, the frame drawn with every flag.
#include "difftest/combat_input.h"

namespace combat_ui2 {

// The image's screen pixel format (g_pixelFormat GOG 0x68c850, set from the DirectDraw surface in the game; zero in
// the stand): its RGB masks as ours (h3::ui::Bitmap16::masks), which rgBto16 reads (the bolts' colours).
void Arm(uistand::Stand& st);
void Steps(combat_input::Case& c);
void Report();

}  // namespace combat_ui2
