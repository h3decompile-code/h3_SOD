#pragma once
// .h3m hero objects — 34 (hero), 62 (prison), 70 (random hero): NewfullMap::readHeroData 0x502810 (0x502530) with
// readHeroId 0x4b9e80 (0x4b9f90) and game::getStartingHeroId 0x4bb0c0 (0x4bb1d0), checked against the instructions;
// spec — re/notes/h3m.md §6.6.
//
// The reader picks a hero index (the file's hero, the player's lobby hero or a random free hero of the player's town),
// sets CObject.setup to it and writes that hero's setup (ScenarioState::heroSetups, the byte image: the name's strcpy
// and the skill and backpack lists run over the following fields as in the original), its biography, heroOwner, the
// player's first hero (playersInfo.heroMaybe) and the lobby slot it used.
#include <array>
#include <cstdint>

#include "h3/core/random.h"
#include "h3/game/heroes.h"
#include "h3/map/h3m_objects.h"

namespace h3::map {

constexpr int kPlayerCount = 8;

// The game state besides ScenarioState that hero objects read and write: what the lobby, game::initNewGame and
// game::newMap leave before the map body is read.
struct GameStart {
    std::array<int32_t, kPlayerCount> townType{};  // game+0x1f6b0: playersInfo.townType (0 Castle .. 8 Conflux)
    std::array<int32_t, kPlayerCount> heroMaybe{-1, -1, -1, -1, -1, -1, -1, -1};  // game+0x1f844: playersInfo.heroMaybe,
                                                                                 // the first hero of each player
    int32_t heroMaybeBefore = 0;  // game+0x1f840 (playersInfo+0x1a0: 3 unknown bytes and turnDuration): what the reader
                                  // takes for heroMaybe[−1] — prisons usually have owner 0xFF
    std::array<int32_t, kPlayerCount> lobbyHeroes{-1, -1, -1, -1, -1, -1, -1, -1};  // 0x69fb80 (0x69eb9c): the hero
                                                                                   // each player chose in the lobby
    std::array<int32_t, game::kHeroCount> heroClasses{};  // game+0x21650 + i*0x492: H3Hero class (hero::initialize
                                                          // 0x4d8990 copies H3HeroInfo.heroClass in setupOrigData)
    bool campaign = false;  // 0x69779c (0x6967bc)
    bool rus = false;       // the RUS build (secondary reference): an AB hero spell 0xFF throws there (re/notes/h3m.md §8)
};

// game::getStartingHeroId GOG 0x4bb400 (townType, player, experience) — the experience is not used. The free heroes
// (heroOwner 0xFF) the player may hire (bit `player` of heroMayBeHiredBy) of the two classes of the town type (types
// outside 0..8 — those of Castle), or of any class if there are none; then the Range(1, n)-th of them. −1 (not
// reproduced): the player is not 0..7 while a hero is free (the bitset access throws std::out_of_range) or no hero
// qualifies (the original returns an element of its stack array that was never written).
int32_t StartingHeroId(const ScenarioState& s, const GameStart& g, int32_t townType, int32_t player, Random& rng);

// readHeroData GOG 0x5021c0 (uses ctx.scenario, ctx.start, ctx.rng and ctx.filePointer): 0, −1 (the final padding
// check, the only checked read) or kNotReproduced (an uninitialized value used as an index or a count, a write past the
// hero setups or into a biography string, the AB spell exception, a name length outside 0..159, a template larger than
// 8×6).
int ReadHeroObject(MapFile& f, MapObject& o, const ObjectTemplate& t, const ObjectReadContext& ctx);

}  // namespace h3::map
