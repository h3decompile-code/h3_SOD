#include "h3/play/headless.h"

#include "h3/adv/new_week.h"

namespace h3::play {

bool TakesTurn(const map::NewMapGame& g, int32_t p) {
    if (p < 0 || p >= map::kPlayerCount || g.isDead[size_t(p)]) return false;
    return g.players[size_t(p)].heroCount > 0 || g.playerTowns[size_t(p)].count > 0;
}

int RunDays(GameState& st, adv::NewDayContext& dc, int32_t days, LoopHooks& hooks, LoopResult& r) {
    r = LoopResult{};
    for (int32_t day = 0; day < days; ++day) {
        for (int32_t p = 0; p < map::kPlayerCount; ++p) {
            if (!TakesTurn(st.game, p)) continue;
            st.currentPlayer = p;
            const int t = hooks.turn ? hooks.turn(p, day) : 0;
            if (t != 0) {
                r.result = t;
                r.stopped = t == kStop ? "stopped" : "turn";
                r.player = p;
                return t;
            }
            ++r.turns;
        }
        if (adv::PerDay(st.game, dc) != 0) {
            r.result = map::kNotReproduced;
            r.stopped = "perDay";
            r.perDayStep = dc.week ? dc.week->failedStep : nullptr;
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

}  // namespace h3::play
