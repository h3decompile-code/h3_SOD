#pragma once
// The game object (gpGame, 0x4e7c0+ bytes) as the port holds it, byte by byte (players-oor block,
// re/notes/players-oor.md). The original indexes its arrays without bounds in many places: a player index outside 0..7
// (an int8 owner from a hacked map or save, a hacked current player), a hero id past 155, an alignment byte, a hacked
// list count. Those reads and writes land on other fields of the same object, at fixed offsets, so they are
// deterministic wherever the bytes there are map or game data. This model answers "which byte is at game+off" from the
// fields of NewMapGame that own that byte in the exe's layout, and writes it back into them.
//
// Held (game offsets; homm3-decomp include/game.h):
//   +0x00a4 .. +0x1f454  m_heroSetup[156] (ScenarioState::heroSetups; the biography strings are VC6 std::string: heap)
//   +0x1f634             m_numPlayers, +0x1f635 m_numDeadPlayers (unk1f635), +0x1f636 m_playerDisabled[8] (isDead)
//   +0x1f63e             m_day, m_week, m_month (u16)
//   +0x1f664             m_marketArtifacts[7] (the artifact merchant, int32)
//   +0x1f690             the grail (x, y: i16; z, radius, present: u8)
//   +0x1f698             m_gameVersion (mapKind, int32), +0x1f69d m_isTutorial
//   +0x1f6a0 .. +0x1f86c SGameSetupOptions (setupRecord with the live fields over it: handicap, town types, difficulty,
//                        the first heroes, the starting bonus)
//   +0x1f86c .. +0x1fb70 NewSMapHeader (mapInfo) outside its containers (VC6 vectors / map / strings)
//   +0x20ad0 .. +0x21610 the eight playerData records (the registered record source and sink, player_record.h), but
//                        each record's shipyards vector (+0x8c, 16 bytes)
//   +0x21620 .. +0x4df18 the 156 hero records (game::HeroToBytes / HeroFromBytes) but their biographies (+0x3da, 16)
//   +0x4df18 .. +0x4e378 m_heroAvailability, m_heroPoolMap, m_artifactUsed, m_artifactDisabled, the info flags, the
//                        keymaster bytes (GameTailByte)
//   +0x1fc4c .. +0x20ad0 the library's 232 object-type vectors (NewfullMap+0xDC): _First, _Last, _End of a class
//                        with no template are NULL (read only), when a library is registered (SetGameObjectLibrary)
// Unknown (nullopt / false; the caller refuses the step): everything else - the VC6 containers' allocator bytes and
// heap pointers (the scenario towns +0x94, the black markets +0x1f680, the world map's 13 lists and the 232 object-type
// index vectors +0x1fb70 .. +0x20ad0, m_towns +0x21610, the sign and object pools from +0x4e378), the paddings no code
// writes, and the fields the port does not keep as bytes (the campaign record +0x1f458, the save name, the unique
// system id, the rumours from +0x4e419, ...).
#include <cstdint>
#include <optional>

#include "h3/map/h3m_library.h"
#include "h3/map/newmap.h"

namespace h3::map {

// Game-object offsets of the regions above.
namespace game_offset {
constexpr int64_t kHeroSetups = 0xa4;
constexpr int64_t kHeroSetupsEnd = 0x1f454;
constexpr int64_t kNumPlayers = 0x1f634;
constexpr int64_t kNumDeadPlayers = 0x1f635;
constexpr int64_t kPlayerDisabled = 0x1f636;
constexpr int64_t kDate = 0x1f63e;
constexpr int64_t kMarketArtifacts = 0x1f664;
constexpr int64_t kBlackMarkets = 0x1f680;
constexpr int64_t kGrail = 0x1f690;
constexpr int64_t kGameVersion = 0x1f698;
constexpr int64_t kTutorial = 0x1f69d;
constexpr int64_t kSetup = 0x1f6a0;
constexpr int64_t kHeader = 0x1f86c;
constexpr int64_t kWorldMap = 0x1fb70;
constexpr int64_t kPlayers = 0x20ad0;
constexpr int64_t kTowns = 0x21610;
constexpr int64_t kHeroes = 0x21620;
constexpr int64_t kHeroAvailability = 0x4df18;
constexpr int64_t kSigns = 0x4e378;
}  // namespace game_offset

// The object-type library (game::earlySetup's objects.txt, NewfullMap+0xDC) GameMemory reads the empty classes'
// pointers from; null: none (those bytes unknown). The library lives for the whole process like the original's.
void SetGameObjectLibrary(const ObjectLibrary* library);
const ObjectLibrary* CurrentGameObjectLibrary();
struct ScopedGameObjectLibrary {
    explicit ScopedGameObjectLibrary(const ObjectLibrary* library) : saved(CurrentGameObjectLibrary()) {
        SetGameObjectLibrary(library);
    }
    ~ScopedGameObjectLibrary() { SetGameObjectLibrary(saved); }
    ScopedGameObjectLibrary(const ScopedGameObjectLibrary&) = delete;
    ScopedGameObjectLibrary& operator=(const ScopedGameObjectLibrary&) = delete;
    const ObjectLibrary* saved;
};

class GameMemory {
public:
    explicit GameMemory(NewMapGame& g) : g_(g) {}
    std::optional<uint8_t> U8(int64_t off) const;
    std::optional<int8_t> I8(int64_t off) const;
    std::optional<int16_t> I16(int64_t off) const;
    std::optional<int32_t> I32(int64_t off) const;
    // Writes: all bytes held or nothing written.
    bool PutU8(int64_t off, uint8_t v);
    bool PutI32(int64_t off, int32_t v);
    bool Held(int64_t off) const { return U8(off).has_value(); }
    // Whether the n bytes from off can be written (the pre-check of a step that must refuse before its first change).
    bool Writable(int64_t off, int64_t n) const;

    // The game offset of playerData p (any p: m_players[p] unchecked) and of hero record id (m_heroes[id] unchecked).
    static int64_t PlayerOffset(int64_t p) { return game_offset::kPlayers + p * int64_t(kPlayerRecordSize); }
    static int64_t HeroOffset(int64_t id);

private:
    NewMapGame& g_;
};

// The game's hero tables bound to game g (ADV-F09): t.records = g.heroes for hero::updateSpellList's unchecked
// m_availableSpells[scroll spell] writes into the contiguous records, and t.gameByte = g's byte at a game offset for
// such a write outside them (past hero 155's record the tail from m_heroAvailability: heroOwner, ...; before hero 0's
// the player records), as the original's write lands there. The game path (the App) and the stands use it alike.
void BindHeroRecords(game::HeroTables& t, NewMapGame& g);

// A player's town count (playerData +0x3e) and town slot k (+0x40 + k) for any player index, as the original reads
// m_players[p] unchecked: 0..7 from the model (PlayerTowns; a slot past its 48 from the record source,
// map::PlayerTownAt), other players from their overlaid record (ADV-F12). nullopt: a byte not held.
std::optional<int8_t> AnyPlayerTownCount(const NewMapGame& g, int32_t p);
std::optional<int8_t> AnyPlayerTownAt(const NewMapGame& g, int32_t p, int k);

// A field of hero record `id` read unchecked (&m_heroes[id], ADV-F11a): an id outside the model's heroes lands on the
// game object's other bytes (156: the game's tail from m_heroAvailability, +0x000..+0x45f held, +0x460.. the sign /
// mine vectors' heap pointers; 157.. heap; negative ids the player records and before). nullopt: a byte not held, or
// id -1 (game::getHero's NULL: the original faults). An id inside the model reads the model.
std::optional<int32_t> HeroRecordI32(const NewMapGame& g, int32_t id, uint32_t off);
// The army of such a record (armyGroup at +0x91: seven types, then seven counts at +0xad).
bool HeroRecordArmy(const NewMapGame& g, int32_t id, int32_t types[7], int32_t counts[7]);

}  // namespace h3::map
