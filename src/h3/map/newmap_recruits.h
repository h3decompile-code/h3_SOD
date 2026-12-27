#pragma once
// The heroes in the players' taverns: game::setWeeklyRecruits 0x4c8110 (0x4c8210) with game::getNewHeroId 0x4bb2a0
// (0x4bb3b0), checked against the instructions (identical in both builds). game::newMap calls setWeeklyRecruits for
// every player that is not dead; the new week calls it too.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/core/random.h"
#include "h3/game/game_ids.h"
#include "h3/game/hero_state.h"
#include "h3/map/h3m_scenario.h"

namespace h3::map {

// What the two functions read and write besides the heroes, heroOwner and heroMayBeHiredBy.
struct RecruitWorld {
    std::array<int32_t, game::kPlayerCount> townType{};                 // game+0x1f6b0: playersInfo.townType
    std::array<std::array<int32_t, 2>, game::kPlayerCount> recruits{};  // playersInfo (game+0x20ad0 + p·0x168) +0x28, +0x2c
    int32_t resourceMode = 3;                          // *[0x69928c] (0x6982b4)
    bool tutorial = false;                             // game+0x1f69d
    uint16_t day = 0;                                  // game+0x1f640
};

constexpr int kHeroClassCount = 18;

// getNewHeroId(player, excludeClass, preferNative, forcedClass): among the heroes not owned (heroOwner 0xFF) and, for
// player ≥ 0, hirable by the player, a class is drawn with the weights of the player's town type (hctraits' tavern
// chances; player −1 or a negative town type reads the byte before them) over the classes present — without the
// Conflux classes 16, 17 (unless forced) on SoD maps in resource mode 2 when other classes are left and the town is not
// Conflux, without excludeClass when other heroes are left, and with preferNative only the town's own classes if they
// have weight —, unless forcedClass (< 18) has weight; then the n-th such hero of the class, n = Range(1, count).
// −1 if no hero is free (whatever the player). Unchecked values as the image's frame holds them (GF-GAME-05): any town
// type (the class table's bytes), hero classes 18..36 (counted into the weights or the total), a forced class -1
// (weights[-1] is counts[17]) or 19 (the game pointer: always taken). nullopt: a player outside −1..7 with a free hero
// (bitset::test throws; in RUS also −1: that build has no test for −1), a table byte not modelled, a hero class below
// 0 or past 36, an excluded class below 0, a forced class below -1 or past 19, or forced -1 taken (the caller's
// saved registers, the game pointer and the caller's frame).
std::optional<int32_t> GetNewHeroId(int32_t player, int32_t excludeClass, bool preferNative, int32_t forcedClass,
                                    const std::vector<game::HeroState>& heroes, const ScenarioState& sc,
                                    const RecruitWorld& rw, const game::HeroTables& t, const game::HeroWorld& w,
                                    Random& rng);

// setWeeklyRecruits(player): each empty tavern slot (first slot 0, then 1) gets a hero — in the tutorial on days 0..2
// the first free hero of class 1 (day 1) or 6/7, otherwise getNewHeroId(player, the other slot's hero class or 18,
// slot == 0, 18). A hero found becomes heroOwner 0x40, moves what it can of its backpack (from the end) onto its body,
// gets spell points trunc((intelligence power) · 10 · knowledge (1..99)) and random troops (setRandomHeroArmies).
// 0 or kNotReproduced (what GetNewHeroId, IntelligencePower or SetRandomHeroArmies do not reproduce, a player outside
// 0..7, no free hero of the tutorial class, or another slot's hero past the heroes).
int SetWeeklyRecruits(int32_t player, std::vector<game::HeroState>& heroes, ScenarioState& sc, RecruitWorld& rw,
                      const game::HeroTables& t, const game::HeroWorld& w, Random& rng);

}  // namespace h3::map
