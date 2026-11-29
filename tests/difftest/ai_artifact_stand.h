#pragma once
// The adventure AI's artifact values (h3/adv/ai_artifact) as an input of other diff tests: the state
// aiGetValueOfArtifact(artifact, player) reads is taken from the image's game object (the players' heroes and towns,
// the heroes, the towns, the AI's resource values, the victory condition, the map kind), so that our port can stand in
// for the image's function where a model takes the value as an input (RetreatWorld::artifactValue, the search's
// quests). The image's effect table is built too (initializeArtifactEffects), so both sides value the same effects.
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/adv/ai_artifact.h"
#include "h3/combat/battle.h"
#include "h3/game/hero_state.h"
#include "h3/res/exe_image.h"

namespace aitest {

struct ArtifactValueStand {
    h3::game::HeroTables tables;
    h3::adv::ArtifactEffects effects;
    h3::combat::CombatConstants constants;
    h3::combat::AttackConstants attack;
    h3::combat::BuildingMasks masks;
    std::vector<h3::combat::CreatureStats> stats;
    h3::combat::BattleField field;
    h3::combat::LuckMoraleWorld towns;
    std::vector<h3::game::HeroState> heroes;
    h3::game::HeroWorld heroWorld;
    h3::adv::AiArtifactWorld w;
    bool ok = false;

    // tables: specialties, creatures, artifacts, spells and the hero constants (the dwellings' creatures).
    ArtifactValueStand(const h3::res::ExeImage& exe, const h3::game::HeroTables& tables);
    // The image's state now (game: the game object).
    void Read(const uint8_t* game);
    // aiGetValueOfArtifact(artifact, player) with the state read last.
    std::optional<int32_t> Value(const h3::game::HeroArtifact& a, int32_t player);
};

}  // namespace aitest
