#pragma once
// The battles of a human side in the end-to-end games (diff_object_visit.cpp E2eGames), fought to their end by both
// sides as the original's quick combat: the computer plays every stack. The image's doCombat runs its own setupCombat
// and, in the place of executive::callManager, combatManager::open, main until it ends the battle and close; ours runs
// the engine's in the order h3_game does (app/combat.cpp FightBattle). The results window is a stand-in recorded on both
// sides (nobody presses its button: it only gives way to what follows), the questions and the pages go to the games'
// recorded dialogs. After every message of main the stacks are kept, and a battle whose steps part is named with its
// first step apart; its outcome (armies, heroes, gold, the generator) is the games' own comparison.
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "difftest/ai_turn_stand.h"
#include "h3/adv/object_visit.h"
#include "h3/game/victory.h"
#include "h3/play/ai_turn.h"
#include "h3/play/game_state.h"

namespace humanbattle {

struct Access;

struct Counts {
    int fought = 0, won = 0, lost = 0, drawn = 0, sieges = 0, heroes = 0, defended = 0, retreats = 0, surrenders = 0;
    int raised = 0, steps = 0, imageFought = 0;
};

class Stand {
public:
    // image: a dialog the image's side shows (the results window). ours: the same for ours. answer: normalDialog's answer
    // of ours' script; extended: a page of what was learned or looted (extendedDialog), recorded and answered.
    struct Host {
        std::function<void(const h3::game::EndGameDialog&)> image, ours;
        std::function<int32_t()> answer;
        std::function<void(const std::string&, const std::vector<std::pair<int32_t, int32_t>>&, int32_t)> extended;
    };
    Stand(const h3::res::ExeImage& exe, const h3::game::GameDatabase& db, uint8_t* imageGame);
    ~Stand();
    Stand(const Stand&) = delete;
    Stand& operator=(const Stand&) = delete;
    const std::string& Error() const { return error_; }
    // doCombat's callManager in the image.
    static void AddPatches(aiturn::Patches& p);
    // Ours (VisitWorld::humanCombat).
    std::optional<h3::adv::VisitWorld::HumanBattleResult> Fight(h3::play::GameState& st, const h3::play::AiData& ai,
                                                                const h3::adv::VisitWorld::HumanBattle& in);
    // After a command or a turn ran on both sides: the battles' steps compared, "" when alike; forgotten either way.
    std::string Compare();
    void Forget();
    Host host;
    Counts counts;

private:
    friend struct Access;
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::string error_;
};

}  // namespace humanbattle
