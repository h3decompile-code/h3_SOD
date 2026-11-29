#pragma once
// The adventure AI's choice of what its heroes wear. Reference is the original English GOG exe (the same addresses in
// ENG HD; RUS not checked); ported from homm3-decomp's source (src/ai_player.cpp, armygrp.cpp, hero.cpp), checked
// against the instructions and the diff test Diff_AiEquipArtifacts (tests/difftest/diff_ai_enter_town.cpp):
//  - getFullValue 0x433c60 with armyGroup::getArmyMorale 0x44b100, armyGroup::getArmyLuck 0x44b3c0 and
//    hero::getCombatValueModifier 0x4e5400;
//  - removeNegativeArtifacts 0x433bb0, addArtifact 0x433e20, aiEquipArtifacts 0x433b40, aiSwapArtifacts 0x433fe0,
//    with hero::getLastBackpackIndex 0x4dbd80 and hero::removeBackpackArtifact 0x4e2ea0 (h3/game/hero_state.h).
#include <cstdint>
#include <optional>

#include "h3/adv/ai_artifact.h"
#include "h3/map/newmap.h"

namespace h3::adv {

// What these functions read besides the hero.
struct EquipWorld {
    map::NewMapGame* game = nullptr;      // playerData::hasGivenArtifact (the players' heroes and garrison heroes)
    AiArtifactWorld* artifacts = nullptr;  // aiGetValueOfArtifact, type_spellvalue, the towns' luck and morale
    const game::HeroWorld* heroWorld = nullptr;  // hero::equipArtifact
};

// hero::getCombatValueModifier 0x4e5400: sqrt((attack · 0.05 + 1) · (defense · 0.05 + 1)) as a float.
float CombatValueModifier(const game::HeroState& h);

// getFullValue(hero): each stack's AI value · count weighed by (aiValueOfMorale(0, its morale) + 1) · (aiValueOfLuck(0,
// its luck) + 1) (getArmyMorale / getArmyLuck without town or magic ground; the Angelic Alliance of the owner, or worn
// by an unowned hero), summed as doubles and truncated; times the combat value modifier (the sum as a float); plus
// the best spell values of the classes but special and of the special class; plus the worn artifacts' values
// (equipped, exact). nullopt: not reproduced (the valuations' refusals, a creature past the table).
std::optional<int32_t> GetFullValue(const game::HeroState& h, const EquipWorld& w);

// removeNegativeArtifacts(hero): getFullValue; unless the backpack is full, each worn artifact of slots 0..16 is taken
// off: into the backpack when the hero is worth more without it (stopping when the backpack fills), else put back.
// Returns the last value.
std::optional<int32_t> RemoveNegativeArtifacts(game::HeroState& h, const EquipWorld& w);

// addArtifact(hero, artifact, &baseValue, sourceHero, sourceSlot, &sourceValue, bestChange): nothing with a full
// backpack; over slots 0..16 that can take the artifact (stopping after the first empty one), the gain of wearing it
// there (and, with a source hero, of handing the replaced artifact back to its slot) above bestChange picks the slot;
// the replaced artifact goes to the source hero (a swap) or the backpack, the artifact is worn, baseValue updated.
// result: 1 when worn. 0 or kNotReproduced.
int AddArtifact(game::HeroState& h, const game::HeroArtifact& artifact, int32_t& baseValue, game::HeroState* source,
                int32_t sourceSlot, int32_t* sourceValue, int32_t bestChange, const EquipWorld& w, uint8_t& result);

// aiEquipArtifacts(hero): removeNegativeArtifacts, then the backpack from its last used entry down: what addArtifact
// wears leaves the backpack. 0 or kNotReproduced.
int AiEquipArtifacts(game::HeroState& h, const EquipWorld& w);

// aiSwapArtifacts(source, dest): removeNegativeArtifacts of both; each worn artifact of the source's slots 0..16 is
// taken off and offered to dest with the source's loss as the bar (refused: put back on the source anywhere); then
// the source's backpack from its last used entry down. 0 or kNotReproduced.
int AiSwapArtifacts(game::HeroState& source, game::HeroState& dest, const EquipWorld& w);

}  // namespace h3::adv
