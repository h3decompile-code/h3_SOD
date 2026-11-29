#include "h3/play/headless.h"

#include <string_view>

#include "h3/adv/new_week.h"

namespace h3::play {

bool TakesTurn(const model::Game& g, int32_t p) {
    if (!g.IsPlayer(p)) return false;
    const model::Player pl = g.PlayerAt(p);
    if (pl.IsDead()) return false;
    return pl.HeroCount() > 0 || pl.TownCount() > 0;
}

bool TakesTurn(const map::NewMapGame& g, int32_t p) {
    return TakesTurn(model::GameOf(g), p);
}

int RunDays(const model::Game& game, int32_t days, LoopHooks& hooks, const std::function<int()>& perDay,
            const std::function<void(int32_t player)>& setCurrent, LoopResult& r) {
    r = LoopResult{};
    for (int32_t day = 0; day < days; ++day) {
        for (const model::Player pl : game.Players()) {
            const int32_t p = pl.Index();
            if (!TakesTurn(game, p)) continue;
            if (setCurrent) setCurrent(p);
            const int t = hooks.turn ? hooks.turn(p, day) : 0;
            if (t != 0) {
                r.result = t;
                r.stopped = t == kStop ? "stopped" : "turn";
                r.player = p;
                return t;
            }
            ++r.turns;
        }
        if (perDay && perDay() != 0) {
            r.result = map::kNotReproduced;
            r.stopped = "perDay";
            return r.result;
        }
        r.days = day + 1;
        if (hooks.afterDay && hooks.afterDay(r.days) != 0) {
            r.result = kStop;
            r.stopped = "stopped";
            return kStop;
        }
    }
    return 0;
}

int RunDays(GameState& st, adv::NewDayContext& dc, int32_t days, LoopHooks& hooks, LoopResult& r) {
    const int v = RunDays(
        model::GameOf(st.game), days, hooks, [&] { return adv::PerDay(st.game, dc); },
        [&](int32_t p) { st.currentPlayer = p; }, r);
    if (r.stopped && std::string_view(r.stopped) == "perDay") r.perDayStep = dc.week ? dc.week->failedStep : nullptr;
    return v;
}

}  // namespace h3::play
