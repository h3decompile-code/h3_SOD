#pragma once
// The callbacks of the ported steps that are real calls on the shared state now (the integration block): each
// returns the std::function the step's context takes, bound to the game it reads.
#include <cstdint>
#include <functional>
#include <optional>

#include "h3/game/hero_state.h"
#include "h3/map/newmap.h"

namespace h3::play {

// setSpecialRumour's getCategoryStats(category, values, order) for one player (RumourContext::categoryStat,
// NewMapContext::categoryStat): the port of getCategoryStats 0x5dee70 (h3/ui/screens/thieves_guild.h) on g. nullopt:
// what it refuses.
std::function<std::optional<int32_t>(int32_t category, int32_t player)> CategoryStatCall(map::NewMapGame& g,
                                                                                         const game::HeroTables& t);

}  // namespace h3::play
