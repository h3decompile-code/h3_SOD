#include "h3/play/game_calls.h"

#include <array>

#include "h3/ui/screens/thieves_guild.h"

namespace h3::play {

std::function<std::optional<int32_t>(int32_t, int32_t)> CategoryStatCall(map::NewMapGame& g, const game::HeroTables& t) {
    return [&g, &t](int32_t category, int32_t player) -> std::optional<int32_t> {
        ui::screens::ScreenWorld w;
        w.game = &g;
        w.heroTables = &t;
        // One player's value (players 8 and 9 of a save's m_numPlayers 9 / 10 from their overlaid records).
        return ui::screens::PlayerCategoryStat(w, category, player);
    };
}

}  // namespace h3::play
