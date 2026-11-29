#pragma once
// game::validateVictoryLossConditions(bool full) 0x4bf440 (0x4bf540), checked against the instructions of both builds
// (identical code; no HD Mod patch). Its callers: readVictoryCondition 0x4c2ec0 (0x4c2fc0) with full = false
// (ValidateVictoryOnRead, h3m_header.h) and game::newMap 0x4bfb30 (0x4bfc30) with full = true, after the towns and
// heroes are on the map; spec — re/notes/h3m.md §13.
//
// It works on pH3Main's mapInfo (the header) and reads the heroes, towns, cells and players of the game object. The
// heroes are modelled (h3/game/hero_state.h); the towns (game+0x21610, made by game::processOnMapTowns) and the players
// are not yet, so they come in as the few fields read.
#include <array>
#include <cstdint>
#include <vector>

#include "h3/game/game_ids.h"
#include "h3/game/hero_state.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_map.h"

namespace h3::map {

// The fields of a town (H3Town, 0x168; the vector game+0x21610, begin at +0x21614) the check reads.
struct VictoryTown {
    int8_t owner = -1;            // +0x01
    uint8_t x = 0, y = 0, z = 0;  // +0x05, +0x06, +0x07
};

struct VictoryLossContext {
    // The part that also runs with full = false (ValidateVictoryOnRead).
    std::array<uint8_t, game::kPlayerCount> isDead{};  // game+0x1f636
    bool campaign = false;            // u8 [0x69779c] (0x6967bc)
    int32_t bigCampaignIndex = 0;     // game+0x1f45c
    int8_t campaignMapIndex = 0;      // game+0x1f45a
    // full = true:
    std::array<uint8_t, game::kPlayerCount> human{};   // pH3Main->playersInfo[p].is_human2 (game+0x20ad0 + p·0x168 + 0xE2)
    const std::vector<game::HeroState>* heroes = nullptr;  // game+0x21620: 156 heroes (x, y, z, owner)
    const std::vector<VictoryTown>* towns = nullptr;       // game+0x21614
    const MapBody* body = nullptr;  // NewfullMap +0xD0 (cells), +0xD4 (size): the monster of "defeat monster"
};

// validateVictoryLossConditions(full): the first part as ValidateVictoryOnRead (victory types 0, 4, 10 and 5: the
// "normal victory allowed" flag +0x31). With full, a team t counts as human if a player p with team byte
// mapInfo+0x0D+p == t (signed) has is_human2; then:
//  - victory 5 (defeat hero): the first hero (0..155) at the position (x, y & 0x3ff, z & 0xf against the hero's words)
//    becomes the target +0x64 — unless its owner, compared as a team number (not converted), is a human team: then,
//    or without a hero there, the condition is dropped (+0x30 = 0xFF);
//  - victory 7 (defeat monster): a monster (54) entrance cell at the position gives its subtype in +0x38; otherwise the
//    condition is dropped, +0x38 = −1 and +0x31 = 1;
//  - victory 6 (capture town): the condition is dropped if the town's owner's team (mapInfo+0x0D+owner, owners < 0 as
//    they are) is human;
//  - loss 1 (lose hero): +0x98 = −1; the first hero at the position is the hero to keep (+0x98) when at most one team
//    is human and the hero's team is negative or human; otherwise, or without a hero, the condition is dropped (+0x7C =
//    0xFF);
//  - loss 0 (lose town): dropped when more than one team is human, when the town's owner has a team that is not human,
//    or when the owner byte is 0xFF.
// 0, or kNotReproduced (the state is then partly changed): defeat/lose hero without the 156 heroes, a monster position
// outside the cell array, capture town without a town at the position (the original reads the owner through NULL),
// lose town without a town there and at most one human team (the same).
int ValidateVictoryLossConditions(MapHeader& h, bool full, const VictoryLossContext& ctx);

}  // namespace h3::map
