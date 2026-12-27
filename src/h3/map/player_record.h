#pragma once
// A player's hero list and town list as the original reads them past their counts (re/notes/oor-player-lists.md).
//
// playerData (H3Player, 0x168 bytes; the eight records are contiguous at game+0x20ad0) holds numHeroes (+0x01, int8),
// heroes[8] (+0x08, int32), numTowns (+0x3e, int8) and townIds[48] (+0x40, int8). Every loop of the original runs
// `for (i = 0; i < count; ++i) ... list[i]` without a range check, so a hacked map or save with a count above the list
// (int8: up to 127) reads the record's next fields as ids:
//   hero slot k reads the dword at +0x08 + 4k: 8, 9 the tavern heroes (+0x28, +0x2c), 10 +0x30, 11 the AI type
//   (+0x34), 12 the puzzle pieces and three bytes of the puzzle guess (+0x38), 13 its last byte, the death countdown,
//   numTowns and the current town (+0x3c), 14..25 the town ids (+0x40..+0x6f), 26..31 the town row past the 48 slots
//   (+0x70..+0x87; playerData::init clears 0x48 bytes there), 32 the placement help (+0x88);
//   town slot k reads the byte at +0x40 + k: 48..71 the row past the slots, 72..75 the placement help.
// Slot 33 (hero) and 76 (town) reach +0x8c, the shipyards' VC6 vector (allocator byte, three heap pointers): unknown
// memory. A loop that gets there is refused (std::nullopt), so the next player's record (+0x168) is never reached by a
// hero or town loop. A negative count runs no loop; the sites that index count - 1 say what they do.
//
// The model keeps only part of the record (map::PlayerState, PlayerTowns, VisitState::Player); the bytes past the lists
// come from the record source: the owner of the whole state (the game's play::GameState: its saved record bytes with
// the model's fields over them, play::PutPlayerRecord; a test stand: the record it wrote into the image) registers it.
// Without a source a slot past the model's list is refused.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>

namespace h3::map {

constexpr uint32_t kPlayerRecordSize = 0x168;
using PlayerRecordBytes = std::array<uint8_t, kPlayerRecordSize>;

constexpr uint32_t kRecordHeroList = 0x08;     // heroes[8], int32
constexpr uint32_t kRecordTownList = 0x40;     // townIds[48], int8
constexpr uint32_t kRecordShipyards = 0x8c;
constexpr uint32_t kRecordIsHuman = 0xe2;     // the player's human flag byte (net_game.h player_field::kIsHuman)
constexpr uint32_t kRecordResources = kRecordShipyards + 0x10;  // m_resources[7], int32 (after the vector)    // VC6 vector<type_point>: allocator byte + _First, _Last, _End
constexpr int kHeroListSize = 8, kTownListSize = 48;
// The slots a loop can read before it reaches the shipyards' vector: hero 0..32, town 0..75.
constexpr int kHeroSlotsReadable = int(kRecordShipyards - kRecordHeroList) / 4;  // 33
constexpr int kTownSlotsReadable = int(kRecordShipyards - kRecordTownList);      // 76

// The whole record of player 0..7 in the original's layout; false: no record (the slot is refused).
using PlayerRecordSource = std::function<bool(int player, PlayerRecordBytes& record)>;

// The registered source (process-wide: one game state is played at a time; the stands set their own).
const PlayerRecordSource& CurrentPlayerRecordSource();
void SetPlayerRecordSource(PlayerRecordSource source);
// Sets a source for its lifetime and restores the previous one.
class ScopedPlayerRecordSource {
public:
    explicit ScopedPlayerRecordSource(PlayerRecordSource source);
    ~ScopedPlayerRecordSource();
    ScopedPlayerRecordSource(const ScopedPlayerRecordSource&) = delete;
    ScopedPlayerRecordSource& operator=(const ScopedPlayerRecordSource&) = delete;

private:
    PlayerRecordSource previous_;
};

// The writes into the records (ADV-F10: a hacked count makes the original write past a list into the record's next
// fields): the whole record of player 0..7 written back - the model's fields taken from it, the other bytes kept as the
// record's own. false: not held (the write is refused). Registered with the source by the same owner.
using PlayerRecordSink = std::function<bool(int player, const PlayerRecordBytes& record)>;
const PlayerRecordSink& CurrentPlayerRecordSink();
void SetPlayerRecordSink(PlayerRecordSink sink);
class ScopedPlayerRecordSink {
public:
    explicit ScopedPlayerRecordSink(PlayerRecordSink sink);
    ~ScopedPlayerRecordSink();
    ScopedPlayerRecordSink(const ScopedPlayerRecordSink&) = delete;
    ScopedPlayerRecordSink& operator=(const ScopedPlayerRecordSink&) = delete;

private:
    PlayerRecordSink previous_;
};
// Whether player p's record can be read and written back (0..7, a source and a sink).
bool PlayerRecordWritable(int player);
// One byte of player p's record (0..7, any offset inside the record) through the source and the sink; false: not
// writable (the caller refuses before its first change).
bool PutPlayerRecordByte(int player, uint32_t off, uint8_t v);

// `list[count] = value; ++count` past the model's list (ADV-F10a: newMap's game::claimTown and hero placement, the
// campaign's placement - a map with 49+ towns or 9+ heroes of one colour): the element (elemSize bytes, little-endian)
// at listOff + count * elemSize of player p's record, then the count byte at countOff re-read and incremented, through
// the record source and sink. Only inside the record before the shipyards' vector (a hero count 8..32 writes the
// tavern heroes, +0x30, the AI type, the puzzle, the town count and the town ids; a town count 48..75 the row past the
// 48 slots and the placement help). RecordAppendWritable is the pre-check before the step's first change.
bool RecordAppendWritable(int player, uint32_t listOff, uint32_t elemSize, int count);
bool RecordAppend(int player, uint32_t listOff, uint32_t elemSize, int count, uint32_t countOff, int32_t value);

// Hero slot k / town slot k of a record (any k: negative slots read the fields before the list); nullopt outside
// +0x00..+0x8b (the shipyards' vector and past: unknown memory, or another record).
std::optional<int32_t> HeroSlotInRecord(const PlayerRecordBytes& record, int k);
std::optional<int8_t> TownSlotInRecord(const PlayerRecordBytes& record, int k);

// The id the original reads at hero slot k of player `player`'s list (playerData::heroes[k], unchecked): k in 0..7
// from the model's list (`heroes`: the player's list or a world's copy of it), any other k from the record source.
std::optional<int32_t> PlayerHeroAt(const int32_t* heroes8, int player, int k);
inline std::optional<int32_t> PlayerHeroAt(const std::array<int32_t, 8>& heroes, int player, int k) {
    return PlayerHeroAt(heroes.data(), player, k);
}
// The same for town slot k (playerData::townIds[k]).
std::optional<int8_t> PlayerTownAt(const int8_t* towns48, int player, int k);
inline std::optional<int8_t> PlayerTownAt(const std::array<int8_t, 48>& towns, int player, int k) {
    return PlayerTownAt(towns.data(), player, k);
}

// Whether `for (k = 0; k < count; ++k) list[k]` reads only known bytes, i.e. runs to its end without a refusal: the
// pre-check of the loops that change state on the way (a refusal must come before the first change). A count <= 0 runs
// no loop.
bool PlayerHeroesReadable(int player, int count);
bool PlayerTownsReadable(int player, int count);

// The dword at byte `off` of player `player`'s record read unchecked (off may run past the record: the eight records
// are contiguous, so it lands in another player's record). nullopt: outside players 0..7, in a record's shipyards'
// vector (heap pointers), straddling two records, or no record source.
std::optional<int32_t> PlayerRecordDword(int player, int64_t off);

}  // namespace h3::map
