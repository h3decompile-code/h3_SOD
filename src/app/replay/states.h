#pragma once
// Two saved games compared by what they hold, not by their bytes: a recording made by another build may have other bytes for the same game.
#include <string>
#include <vector>

#include "app/replay/store.h"

namespace app::replay {

// What differs ("hero 0, cells 2, players"), empty: the same game. Left out as no state of the game: the save's name, the moves of the last turn
// kept for their replay, what a hero off his cell stood on, the mods' own blocks, what the original leaves of its memory. A state that cannot
// be read is told as such.
std::string StatesDiffer(const Bytes& a, const Bytes& b);

}  // namespace app::replay
