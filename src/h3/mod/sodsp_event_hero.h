#pragma once
// SoD_SP's HiHook 0x4e1a70 (heroView's start, handler 0x10023810): while an event's box is open, its hero becomes the
// current player's current one.
#include "h3/map/newmap.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"

namespace h3::mod {

inline void SodSpEventHero(map::NewMapGame& g, int32_t currentPlayer) {
    const int32_t hero = SodSpSessionState().eventBugHero;
    if (!SodSpLoaded() || hero == -1 || currentPlayer < 0 || currentPlayer >= map::kPlayerCount) return;
    int32_t& current = g.players[size_t(currentPlayer)].currentHero;
    if (current != hero) NoteChange("SoD_SP: the event's hero is the current one");
    current = hero;
}

}  // namespace h3::mod
