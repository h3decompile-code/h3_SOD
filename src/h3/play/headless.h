#pragma once
// The headless game loop (the integration block): a game without UI on the shared state (game_state.h).
//
// The original's loop is the adventure manager's main loop: game::nextPlayer hands the turn to each player in turn
// (a computer player's turn is philAI::doAI) and after the last one game::doNewTurn runs game::perDay. Here the same
// sequence for the players of a game: each day the players 0..7 in order — the dead ones (isDead) and the ones with
// neither heroes nor towns skipped — get their turn, then perDay (with perWeek and perMonth) runs; the loop stops at
// the day limit, when the game is over (the turn's or the day's hook says so), or at the first step that is not
// reproduced. What a turn is (the AI's doAI with its worlds, or a scripted human) is the caller's: the turn hook.
#include <cstdint>
#include <functional>

#include "h3/adv/new_day.h"
#include "h3/model/game.h"
#include "h3/play/game_state.h"

namespace h3::play {

struct LoopHooks {
    // A living player's turn: 0, kStop (the game is over or the caller stops), or map::kNotReproduced.
    std::function<int(int32_t player, int32_t day)> turn;
    // After the day's perDay (day: the days played so far): 0 or kStop.
    std::function<int(int32_t day)> afterDay;
    // RunGame (next_player.h): after each nextPlayer (also one that ended the game; before afterDay): 0 or kStop.
    std::function<int(bool dayPassed, bool gameOver)> afterNextPlayer;
};
constexpr int kStop = 1;

struct LoopResult {
    int32_t days = 0;    // the days played (perDay done)
    int32_t turns = 0;   // the players' turns played
    int result = 0;      // 0 (the day limit), kStop, or map::kNotReproduced
    const char* stopped = nullptr;  // "turn" or "perDay" when not reproduced; "stopped" for kStop
    int32_t player = -1;            // the player whose turn stopped the loop
    const char* perDayStep = nullptr;  // perWeek / perMonth's failed step (WeekContext::failedStep)
};

// Whether player p takes a turn: a player of the game, alive, with a hero or a town.
bool TakesTurn(const model::Game& g, int32_t p);
bool TakesTurn(const map::NewMapGame& g, int32_t p);

// The day loop on the model facade (both storages; the classic RunDays below runs it): each day the game's players in
// order (TakesTurn; setCurrent before the turn), then perDay (0, or map::kNotReproduced: stopped at "perDay").
int RunDays(const model::Game& game, int32_t days, LoopHooks& hooks, const std::function<int()>& perDay,
            const std::function<void(int32_t player)>& setCurrent, LoopResult& r);

// The days of the game: up to `days` days of turns and perDay (dc: perDay's context; its week context's failedStep is
// reported). Returns LoopResult::result.
int RunDays(GameState& st, adv::NewDayContext& dc, int32_t days, LoopHooks& hooks, LoopResult& r);

}  // namespace h3::play
