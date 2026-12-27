#pragma once
// The loading screen's progress bar (homm3-decomp kb.cpp; GOG addresses): loadbar.pcx under the window manager's
// screen and up to twenty segments of loadprog.def at (395 + 18·i, 548). Its state is kb.obj's g_loadBar 0x69956c,
// g_progDots 0x699570 and g_progressCount 0x699574 (LoadingProgressBar). Diff_LoadingProgressBar runs both sides.
#include <cstdint>

#include "h3/ui/window.h"

namespace h3::ui {

// The segments' place: the original's, the Russian MegaPack's (SUPER_RUS.DLL: 0x4ed8d8..0x4eda93 and the copies inlined
// in oldmain, 0x4ef913..0x4efe5a).
struct ProgressStripPlace {
    int x, y;
};
inline constexpr ProgressStripPlace kProgressStripPlaces[2] = {{395, 548}, {334, 528}};

struct LoadingProgressBar {
    res::Pcx16Resource* loadBar = nullptr;  // g_loadBar: loadbar.pcx
    res::Def* dots = nullptr;               // g_progDots: loadprog.def
    int32_t count = 0;                      // g_progressCount: the segments lit
};

// drawProgressCount GOG 0x4ed230: without the sprite nothing; else frames 0..count-1 of sequence 0 at (395 + 18·i, 548)
// onto the screen.
void DrawProgressCount(Ui& ui, const LoadingProgressBar& bar);
// incProgressBar GOG 0x4ed2a0 (update): without the sprite nothing; one segment more (at most 20), drawn, and with
// update the bar's strip (395, 548, 358 x 16) to the screen.
void IncProgressBar(Ui& ui, LoadingProgressBar& bar, bool update);
// showProgressBar GOG 0x4ed350: the first time loadbar.pcx and loadprog.def loaded and the count 0; with the backdrop the
// whole of it drawn at (0, 0), the segments over it, the whole screen updated. frame: HD's picture around it (oldmain's
// inlined copy for a scored campaign scenario goes without).
void ShowProgressBar(Ui& ui, LoadingProgressBar& bar, bool frame = true);
// unloadProgressBar GOG 0x4ed450: both resources disposed, the state cleared.
void UnloadProgressBar(Ui& ui, LoadingProgressBar& bar);

}  // namespace h3::ui
