#include "h3/play/game_calls.h"

#include <array>

#include "h3/ui/screens/thieves_guild.h"

namespace h3::play {

std::function<std::optional<int32_t>(int32_t, int32_t)> CategoryStatCall(map::NewMapGame& g, const game::HeroTables& t) {
    return [&g, &t](int32_t category, int32_t player) -> std::optional<int32_t> {
        ui::screens::ScreenWorld w;
        w.game = &g;
        w.heroTables = &t;
        std::array<int32_t, 8> value{};
        std::array<int8_t, 8> index{};
        if (!ui::screens::CategoryStats(w, category, value, index)) return std::nullopt;
        if (player < 0 || player >= 8) return std::nullopt;
        return value[size_t(player)];
    };
}

}  // namespace h3::play
