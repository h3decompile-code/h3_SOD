#pragma once
// New-game setup around the map reader: game::setupOrigData 0x4bee60 (0x4bef60) with HeroExtra::reset 0x4b8150
// (0x4b8260), and the first loop of game::newMap(file, heroes, campaign, mapKind) 0x4bfb30 (0x4bfc30) over the 156
// heroes. Checked against the instructions of both builds (identical code). HD+ hooks setupOrigData (0x4bee60) and
// several plugins hook newMap (hd_sodsp_patches.csv); the hooks are not ported.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "h3/core/random.h"
#include "h3/game/hero_state.h"
#include "h3/map/h3m_scenario.h"

namespace h3::map {

// What setupOrigData writes besides ScenarioState and the heroes. The names of the globals are guesses from their
// users (the comment says which).
struct OrigData {
    uint8_t gameWon = 0;          // u8 [0x69956c] (0x698594): set by checkEndGame, read by the score functions
    int32_t grailFinder = 0;      // [0x69955c] (0x698584): set when a human player digs up the grail (processSearch)
    int32_t monthType = 0;        // [0x698884] (0x6978a4): game::perMonth
    int32_t monthCreature = 0;    // [0x697798] (0x6967b8): game::perMonth
    int32_t weekType = 0;         // [0x6977a0] (0x6967c0): game::perWeek
    int32_t weekCreature = 0;     // [0x69844c] (0x69746c): game::perWeek
    uint8_t advManager20c = 0;    // byte +0x20c of advManager [0x6992b8] (0x6982e0)
    std::array<int32_t, 8> lobbyHeroes{};  // 0x69fb80 (0x69eb9c): GameStart::lobbyHeroes
    // The game object (H3API H3Main).
    uint16_t unk1f454 = 0;        // +0x1f454 (SavedGameHeader::reset copies it)
    char name1f4d5[0x15f] = {};   // +0x1f4d5: a string SavedGameHeader::reset copies
    uint8_t isDead[8] = {};       // +0x1f636
    uint16_t day = 0, week = 0, month = 0;  // +0x1f63e
    uint8_t unk1f644[8] = {};     // the low bytes of the 8 dwords at +0x1f644
    uint16_t grailX = 0, grailY = 0;        // +0x1f690
    uint8_t grailZ = 0, grail1f695 = 0, grailPresent = 0;  // +0x1f694..+0x1f696
    uint8_t isCheater = 0;        // +0x1f69c
    uint8_t obeliskCount = 0;     // +0x4e3e8
    uint8_t obeliskVisited[48] = {};        // +0x4e3e9
    uint8_t visitedCartographers[3] = {};   // +0x4e372
};

// HeroExtra::reset GOG 0x4b8450 (hero): the hero's setup (the byte image in s.heroSetups) to "not customized": owner
// 0xFF, +4 the hero, +8 0, the custom flags (+0xc name, +0x1a experience, +0x20 picture, +0x22 skills, +0x38 creatures,
// +0x66 formation, +0x67 artifacts, +0x306 biography, +0x31c spells, +0x32c primary skills) 0, the position dword
// +0x301 hero | 0x3fff03ff, the patrol radius +0x305 0xFF, +0x318 (female) -1, the biography empty.
void ResetHeroSetup(ScenarioState& s, int hero);

// setupOrigData: the globals and fields of OrigData (grail at -1/-1/0xFF/0x7F, date 1/1/1, lobby heroes -1, the name
// from genrltxt.txt line 12 via strncpy of 0x15f bytes with the last one 0), every hero owner 0xFF and every
// heroMayBeHiredBy 0xFF, for each hero i: ResetHeroSetup and hero::initialize (InitializeHero: two Range calls each),
// then the disabled shrines and spells cleared. heroes: 156 entries.
void SetupOrigData(ScenarioState& s, std::vector<game::HeroState>& heroes, OrigData& d, const std::string& genrltxtLine12,
                   const game::HeroTables& t, Random& rng);

// game::newMap's first loop (after it sets the global [0x698450] (0x697470) to 1; it is 0 again at the end of newMap):
// for each hero i: experience = Range(0, 50) + 40, setRandomHeroArmies(i, _, false), movement = maxMovement =
// CalcMaxMovement, levelSeed = Range(1, 255), +0x90 and +0x3f cleared. w.mapKind is the value before newMap sets it (it
// does so right after this loop). false: not reproduced (SetRandomHeroArmies or CalcMaxMovement); heroes are partly
// updated.
bool NewMapHeroes(std::vector<game::HeroState>& heroes, const game::HeroTables& t, const game::HeroWorld& w, Random& rng);

}  // namespace h3::map
