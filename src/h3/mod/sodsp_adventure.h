// SoD_SP 1.19.3.15's adventure fixes (task A3, re/notes/hd-logic-specs.md section 4) that need the map: helpers the
// ported visits and the path search call when SoD_SP is loaded (mod::SodSpLoaded(); no option byte).
#pragma once

#include <cstdint>
#include <vector>

#include "h3/game/hero_state.h"
#include "h3/map/h3m_map.h"

namespace h3::mod {

// SoD_SP's monoliths of WoG's subtypes (8 and above), single player only. game::getRandomLith's HiHook 0x4cd840
// (handler 0x10015010) takes as the source the cell under g_currentPlayer's current hero; searchArray::enterLith's
// HiHook 0x56a6d0 (handler 0x10014ec0) the search record's cell. When that cell's subtype (signed 16 bits) is above 7
// the exits are not the pool's: FUN_10014dc0 scans the map (level 0..underground, row, column) for every entrance
// other than the source that is of cellType, or a hero standing on one (getHero of its data: -1 none, else read
// unchecked), with the same subtype; the original then runs over that list with nothing excluded (-2).
// getRandomLith's handler tests its result pointer against 0x6f where it meant the type: whirlpools are not left out
// there (enterLith's test is right: the caller passes whirlpoolsToo = false).
//
// The source cell index (level·size + y)·size + x (GetMapItem 0x4086d0, unchecked) is given; the result: 1 the list
// applies (exits filled), 0 the original's pool, kWogLithBad a read past the cells or the heroes (not reproduced).
constexpr int kWogLithBad = -1;
// heroes: null refuses where a hero is read.
int WogLithExits(const map::MapBody& body, const std::vector<game::HeroState>* heroes, int64_t source,
                 int32_t cellType, bool whirlpoolsToo, std::vector<uint32_t>& exits);

// GetMapItem's index of a point (x bits 0..9, y bits 16..25, level bit 26), as the handlers decode it.
inline int64_t WogLithCellOfPoint(const map::MapBody& body, uint32_t point) {
    return (int64_t((point >> 26) & 1) * body.size + ((point >> 16) & 0x3ff)) * body.size + (point & 0x3ff);
}

}  // namespace h3::mod
