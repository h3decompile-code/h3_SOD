#pragma once
// The extended storage (docs/architecture-plan.md 3.4): a plain dynamic model with no fixed counts, behind the same
// facade (h3/model/game.h) as the classic layout-true records. Used only when a structural mod changes the limits
// (e.g. 12 players). Model pilot: the fields of the pilot's rules (the daily economy) only; no file format yet.
//
// Collections the rules loop over keep the classic element type (game::HeroArtifact, int32 army types and counts)
// so the facade hands out one span type for both storages. Field semantics follow the classic records where the
// rules depend on them (a secondary skill level is a signed byte: the out-of-range windows index it as one); counts
// and ids are int32 (no byte wrap-around), -1 is "none".
#include <array>
#include <cstdint>
#include <vector>

#include "h3/game/hero_state.h"
#include "h3/model/ids.h"
#include "h3/model/limits.h"

namespace h3::model::ext {

struct Hero {
    int32_t id = -1;             // the hero type (specialty, portrait); classic hero +0x1a
    int32_t owner = -1;          // a player index, -1 none
    int32_t level = 0;
    uint32_t flags = 0;          // HeroFlag bits
    std::vector<int8_t> secondary;     // Limits::secondarySkills levels (signed, as the classic byte)
    std::vector<game::HeroArtifact> body;  // Limits::artifactSlots (id -1: empty), as the classic slots
    std::vector<int32_t> armyTypes;    // Limits::armySlots, -1 empty
    std::vector<int32_t> armyCounts;
};

struct Town {
    int32_t owner = -1;
    int32_t type = 0;
    std::vector<bool> built;           // by building bit
    std::vector<bool> builtIncluded;   // built plus what they include
    int32_t garrisonHero = -1;         // a hero index, -1 none
    int32_t visitingHero = -1;
    std::vector<int32_t> garrisonTypes;   // Limits::armySlots, -1 empty
    std::vector<int32_t> garrisonCounts;
    int32_t mysticPondType = -1;
    int32_t mysticPondCount = 0;
    std::vector<int16_t> recruits;       // kDwellingGrades * Limits::armySlots: by level, then upgraded (classic int16)
    std::vector<int32_t> dwellingBonus;  // per town creature (kDwellingGrades * Limits::armySlots)
};

struct Mine {
    int32_t owner = -1;
    int32_t type = 0;                  // 0..6 a resource, 100 a lighthouse, ...
};

struct Player {
    bool dead = false;
    bool human = false;
    int32_t handicap = 0;              // 0, 1 (15%), 2 (30%)
    int32_t team = 0;                  // the scenario's team, -1 none
    int32_t currentHero = -1, currentTown = -1;
    int8_t deathCountDown = -1;        // the days left without a town (-1: none counting; classic playerData +0x3d)
    std::array<int32_t, kTavernHeroSlots> tavernHeroes{-1, -1};
    std::vector<int32_t> heroes;       // hero indices (the classic list holds at most Limits::heroesPerPlayer)
    std::vector<int32_t> towns;        // town indices
    std::array<int32_t, kClassicResourceCount> resources{};
    std::array<int32_t, kClassicResourceCount> income{};
};

struct Game {
    Limits limits;
    std::vector<Player> players;       // Limits::players
    std::vector<Hero> heroes;
    std::vector<Town> towns;
    std::vector<Mine> mines;
    int32_t difficulty = 0;
    int32_t dayOfWeek = 1;
    int32_t week = 1, month = 1;

    // Empty records sized by `limits` (players, heroes; no towns or mines).
    static Game Make(const Limits& limits);
    Hero MakeHero() const;             // an unowned hero with its vectors sized by `limits`
    Town MakeTown() const;
};

}  // namespace h3::model::ext
