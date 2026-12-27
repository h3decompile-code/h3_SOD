#pragma once
// What a player would work out on paper: the battle on the screen copied and played on many times by the ported rules
// (h3/combat), with our own orders tried and the enemy's chosen by the original's computer. The copies draw from a
// generator of their own: the game's is neither read nor moved, so what the dice will say stays unknown.
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "h3/combat/battle.h"
#include "h3/combat/battle_loop.h"

namespace app::control {

struct LabSetup {
    int32_t ms = 1000;             // how long to search
    uint32_t seed = 1;
    std::vector<int32_t> spells;   // the hero's spells it may cast
    int32_t manaFloor = 0;         // spell points that must be left
    std::vector<int32_t> casts;    // the only hexes to aim at (none: near the acting stack)
    std::vector<int32_t> moves;    // the only cells to move to; then stacks strike from where they stand (none: any)
    // A plan for one stack and a wall spell (spells[0]) instead of the search, 3 numbers a round: the wall beside the
    // cell (1), one further (2) or none; the cell to fly to (0: stay); 0 strike what a blow kills, 1 wait first, 2 defend,
    // 3 strike the weakest; 10 more: all of it at the round's end, after a wait.
    std::vector<int32_t> plan;
    int32_t plays = 0;             // a plan's plays (0: by the time)
    double loss = 0.5;             // what the loss of the whole army takes from a win's 1
    std::vector<double> weights;   // per stack of ours (its letter's order): a unit's worth; none: its hit points
    std::vector<int32_t> start;    // per stack of ours: its count when the battle began; none: as it is now
    std::vector<int32_t> place;    // per stack of ours: the cell it stands at when the copies start (-1: where it stands)
    // The play-outs hold the line: nobody walks, shooters shoot, casters cast on our own, the rest strike what stands beside
    // them and defend. 2: the first round all wait first, and the strikers may fly out to strike and come home again.
    int32_t hold = 0;
    double computer = 0.3;         // how often a play-out lets the original's computer choose for us
    bool own = false;              // the tree's orders are ours to give: the computer's choice is not one of them
    bool planThenComputer = false; // past the plan's rounds the computer plays for us (it may not cast below manaFloor)
    int32_t rounds = 40;           // a longer battle counts as lost
    double explore = 0.35;
    int32_t next = 0;              // LabResult::states tells how a play ended; 1: a plan's plays end at our next turn
};

struct LabOrder {
    std::string kind;              // move, attack, shoot, creature_spell, heal, wait, defend, cast, computer
    int32_t hex = -1, from = -1, spell = -1;
    int32_t visits = 0, wins = 0, clean = 0;  // clean: won and nothing lost
    double value = 0;
};

struct LabResult {
    int32_t plays = 0, refused = 0, wins = 0, clean = 0;
    double value = 0;
    std::map<std::string, int32_t> states;  // 'next': the stacks then, and how often
    std::string refusal;           // why the first play given up was
    std::vector<LabOrder> orders;  // the first order's choices, the most tried first
};

LabResult SearchBattle(const h3::combat::Battle& b, const h3::combat::LoopInputs& in,
                       const h3::combat::CombatContext& c, const LabSetup& setup);

}  // namespace app::control
