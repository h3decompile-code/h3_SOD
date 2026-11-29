#pragma once
// The overlaid player (oor-player block, re/notes/oor-player.md): a player index outside 0..7 - a hacked save's
// current player (SavedGameHeader::m_currentPlayer, which game::load puts into g_netLocalGamePos unchecked) and the
// next one nextPlayer hands the turn to from there - makes the original use `g_currentPlayer = &m_players[p]`, a
// playerData of 0x168 bytes laid over the game object at game +0x20ad0 + p * 0x168 with no check. Its fields are then
// the bytes of whatever lies there.
//
// The model: the record's bytes are read and written through the fields of our state that own those bytes in the
// exe's layout. Covered are the 156 hero records (game +0x21620 + i * 0x492, game::HeroToBytes / HeroFromBytes): players
// 9..514 lie entirely over them, player 8 from its +0x10 on (its first 16 bytes are the m_towns vector at +0x21610).
// Every other byte - the m_towns vector's allocator and heap pointers, a hero's biography (a VC6 std::string with a heap
// pointer), the world map and the fields before the players (players -1 and below) - is unknown here: a read or write
// of it is refused (nullopt / false) and the caller refuses the step. The players 0..7 are not overlaid (their records
// are the model's PlayerState and play::GameState::rest).
#include <cstdint>
#include <optional>
#include <string>

#include "h3/map/newmap.h"
#include "h3/map/player_record.h"  // kPlayerRecordSize (playerData)

namespace h3::map {

constexpr uint32_t kGamePlayers = 0x20ad0;      // game -> playerData[8]
// The playerData fields the overlaid record's users read and write (H3API H3Player).
namespace player_field {
constexpr uint32_t kColor = 0x00;           // m_color (char): getName's g_colors index
constexpr uint32_t kHeroCount = 0x01;       // m_numHeroes (char)
constexpr uint32_t kCurrentHero = 0x04;     // m_currHeroId (int)
constexpr uint32_t kHeroes = 0x08;          // m_heroes[8] (int)
constexpr uint32_t kTavernHeroes = 0x28;    // m_recruits[2] (int)
constexpr uint32_t kDeathCountDown = 0x3d;  // m_deathCountDown (char)
constexpr uint32_t kTownCount = 0x3e;       // m_numTowns (char)
constexpr uint32_t kCurrentTown = 0x3f;     // m_currTownId (char)
constexpr uint32_t kTowns = 0x40;           // m_townIds[48] (char)
constexpr uint32_t kShipyards = 0x8c;       // the owned shipyards (a VC6 vector, 16 bytes)
constexpr uint32_t kResources = kShipyards + 0x10;  // m_resources[7] (int) at +0x9c
constexpr uint32_t kName = 0xcc;            // m_name[21]: read to its NUL with no bound
constexpr uint32_t kLocal = 0xe1;           // m_isLocal
constexpr uint32_t kHuman = 0xe2;           // m_isHuman
}  // namespace player_field

inline bool IsOverlaid(int32_t p) { return p < 0 || p >= kPlayerCount; }

// 1 << p as the original computes a player's bit (g_curPlayerBit, the AI's and the visits' player bits): x86 masks the
// shift count to 5 bits, so players 32..39, 64..71, ... give the bits of 0..7 and the others 0 in the byte.
constexpr uint32_t kShiftCountMask = 31;
inline uint8_t PlayerBit(int32_t p) { return uint8_t(1u << (uint32_t(p) & kShiftCountMask)); }

// The overlaid record of player p (IsOverlaid(p)) over the game state g. Offsets are relative to the record and may
// run past its 0x168 bytes (the original's unbounded reads: the name, a hero count above 8).
class OverlaidPlayer {
public:
    OverlaidPlayer(NewMapGame& g, int32_t p);
    int32_t Index() const { return player_; }
    std::optional<uint8_t> U8(uint32_t off) const;
    std::optional<int8_t> I8(uint32_t off) const;
    std::optional<int32_t> I32(uint32_t off) const;
    bool PutU8(uint32_t off, uint8_t v);
    bool PutI32(uint32_t off, int32_t v);
    // The bytes from off to the first NUL (a C string the original reads with no bound); nullopt when an unknown byte
    // comes first.
    std::optional<std::string> CString(uint32_t off) const;
    // m_isHuman, isLocalHuman (m_isHuman && m_isLocal).
    std::optional<bool> Human() const;
    std::optional<bool> LocalHuman() const;

private:
    // The hero record and its offset holding the game object's byte at the record's offset off; false when no
    // modelled field holds it.
    bool Locate(uint32_t off, size_t& hero, uint32_t& at) const;
    NewMapGame& g_;
    int32_t player_;
    int64_t base_;  // the record's offset in the game object
};

}  // namespace h3::map
