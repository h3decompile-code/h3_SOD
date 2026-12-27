#pragma once
// Writing a saved game: game::save 0x4be0b0 (0x4be1b0) and everything it calls, checked against the instructions
// (the code of both builds is identical; RUS addresses in parentheses). H3Main::SaveGame 0x4beb60 (0x4bec60) opens
// the file (TGzFile, "wb6+", or "wb0+" when its fourth argument is false) and calls game::save, which writes the
// whole game through TAbstractFile::write (vtable +8) in the order below; spec — re/notes/h3m.md §14.
//
// SaveGameState holds what game::save reads. Where our models exist they are used (MapHeader, ScenarioState,
// MapBody, MapObjects, the events, HeroState, TownState, GrailState, UndergroundGates, ShroudRecord, RumourState,
// GameDate); the structures
// not modelled yet are kept as byte images of the original's records and are marked RAW (replace them when they get a
// model).
//
// Undefined values of the original: two blocks are stack garbage (the 32 bytes after the map kind and the bytes after
// the save name's NUL in its 0x15f-byte buffer, both in SavedGameHeader::save); ours writes the state's copies of them
// (0 unless read from a save) and reports them to SaveFile::Undefined. A few fields hold heap or stack bits in the
// original's records (a monster quest's position word, a boat's position bitfield word); they are state here
// (SaveGameState::extras), set from the image in the tests.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "h3/game/game_ids.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/map/h3m_load.h"
#include "h3/map/newmap_gates_grail.h"
#include "h3/map/newmap_tail.h"
#include "h3/map/town_setup.h"
#include "h3/res/gzip_writer.h"
#include "h3/save/save_ids.h"
#include "h3/save/sodsp_save.h"

namespace h3::save {

constexpr int kNotReproduced = map::kNotReproduced;

// TAbstractFile as game::save uses it: only write (vtable +8, __thiscall(data, len) -> int). TGzFile::write 0x4d7000
// (0x4d6d10) is gzwrite: len, or 0 after an error. A NULL data pointer with len 0 (an empty VC6 vector's begin) resets
// gzwrite's CRC.
class SaveFile {
public:
    virtual ~SaveFile() = default;
    virtual int32_t Write(const void* data, int32_t len) = 0;
    // Bytes [from, from + count) of the last write are undefined in the original (stack garbage).
    virtual void Undefined(int32_t from, int32_t count) {
        (void)from;
        (void)count;
    }
};

// SCampaign (H3API H3CmpInfo), game+0x1f458; written by SCampaign::save 0x48a9d0 (0x48afd0) when the game is a
// campaign. The names follow the offsets where the meaning is unknown.
struct CampaignScenario {  // vector +0x5c (0x14 each; H3API CampaignScenarioInfo)
    uint8_t b00 = 0;       // +0x00
    int32_t i04 = 0;       // +0x04
    int32_t i08 = 0;       // +0x08
    uint8_t b0c = 0;       // +0x0c
    uint8_t b10 = 0;       // +0x10
};
struct CrossoverGroup {                        // element i of the vectors +0x3c and +0x4c (read with the same index)
    std::vector<game::HeroState> heroes;       // +0x3c: vector<vector<hero>>
    std::vector<game::HeroArtifact> artifacts; // +0x4c: vector<vector<type_artifact>> (written as two low words)
};
// The defaults are SCampaign::SCampaign's (GOG 0x489500): game::game and the load's stack SavedGameHeader construct
// the record with them, and game::load assigns the header's record to the game even when the save holds none.
struct CampaignInfo {
    uint8_t cheater = 0;                 // +0x00
    uint8_t avgScoreAbove350 = 0;        // +0x01 (secretActive)
    uint8_t mapIndex = 0xff;             // +0x02 (campaignMapIndex; the constructor: -1)
    int32_t bigCampaignIndex = 21;       // +0x04: written as its low byte (the constructor: CAMPAIGN_NONE, 21)
    int32_t i08 = -1;                    // +0x08: low byte (numMapRegions; the constructor: -1)
    uint8_t crossoverArrayIndex = 0xff;  // +0x0c (the constructor: -1)
    int32_t i10 = -1;                    // +0x10: low byte (briefingChoice; the constructor: -1)
    std::string text;                 // +0x14
    std::array<uint8_t, 0x15> b24{};  // +0x24
    std::vector<CrossoverGroup> crossover;    // as many as the hero pools (+0x3c): what SCampaign::save writes
    // The artifact pools (+0x4c) past the hero pools' count: SCampaign::selectCampaign clears only the hero pools, so
    // a campaign chosen after another keeps the previous one's artifact pools there (and completeCurrentMap's new
    // pool index follows the hero pools). In memory only: save writes and load resizes both vectors to the count.
    std::vector<std::vector<game::HeroArtifact>> artifactsPastHeroes;
    std::vector<CampaignScenario> scenarios;  // +0x5c
    std::vector<int32_t> i6c;                 // +0x6c: written as low words
};

// playerData (H3API H3Player, 0x168), game+0x20ad0 + p·0x168. RAW: playerData::save 0x4ba330 (0x4ba440) reads
// +0x00..+0xc7 and the bitset<12> at +0xe8; the header reads +0xe2 (human). map::PlayerState models some fields.
struct PlayerRecord {
    std::array<uint8_t, 0x168> raw{};
};

// H3CreatureBank (0x6c), game+0x4e3d8, written by saveObjectVector 0x4d2ba0 (0x4d25e0). RAW but the vector.
struct CreatureBank {
    std::array<uint8_t, 0x59> raw{};  // +0x00..+0x58: written as 0x38 (guards), 0x1c, 4 and 1 bytes
    std::vector<int32_t> list;        // +0x5c (VC6 vector, begin at +0x60)
    bool hasBuffer = false;           // an empty list still has a buffer (see SaveExtras)
};

// The replay records (game+0x4e7ac, vector of pointers; game::saveRecordedEvents 0x49d8d0 (0x49da00)). Each class
// writes its own fields (vtable +0x0c): RAW bytes of the record at the offsets the save reads, plus the values taken
// through its pointers.
enum RecordType : uint8_t {
    kRecordMoveHero = 1,     // type_record_move_hero, save 0x49a350 (0x49a530)
    kRecordTeleport = 2,     // type_record_teleport (the same save)
    kRecordClaimMine = 3,    // type_record_claim_mine, save 0x49a700 (0x49a8c0)
    kRecordClaimTown = 4,    // type_record_claim_town (the same save)
    kRecordHideBoat = 5,     // type_record_hide_boat, save 0x49aa00 (0x49aba0)
    kRecordShowBoat = 6,     // type_record_show_boat, save 0x49abb0 (0x49ad40)
    kRecordErase = 7,        // type_record_erase, save 0x49ae60 (0x49afb0)
    kRecordHideHero = 8,     // type_record_hide_hero, save 0x49b150 (0x49b290)
    kRecordShowHero = 9,     // type_record_show_hero, save 0x49b3c0 (0x49b4f0)
    kRecordPlayerDeath = 10, // type_record_player_death, save 0x49b6e0 (0x49b820)
    kRecordShroud = 11,      // type_record_shroud, save 0x49ba60 (0x49bb90); map::ShroudRecord
};
struct EventRecord {
    EventRecord() = default;
    EventRecord(const EventRecord&) = default;
    EventRecord(EventRecord&&) = default;
    EventRecord& operator=(const EventRecord&) = default;
    EventRecord& operator=(EventRecord&&) = default;
    ~EventRecord();
    uint8_t type = 0;                 // getType (vtable +4): 1..11
    std::array<uint8_t, 0x20> raw{};  // the record object (+0x04 the player, ...; +0x00 vtable and +0x08 pointer unused)
    int32_t hero = -1;                // types 1, 2, 8, 9: +0x1a of the hero +0x08 points at (its identifier)
    bool heroNull = false;            // types 1, 2, 8, 9: +0x08 is NULL (getHero(-1): a hacked save's hero id -1)
    uint8_t boat = 0;                 // types 5, 6: +0x19 of the boat +0x08 points at (its index)
    map::ShroudRecord shroud;         // type 11: the player (+0x04; raw[4] is not used) and the entries (+0x0c)
};

// g_recordCreators[type] (0x6776b0): the record class's create (a new record of the type, its fields empty).
// type 1..11.
EventRecord CreateEventRecord(uint8_t type);
// The record's getType (vtable +4).
uint8_t EventRecordType(const EventRecord& e);

// The extra fields of quests (type_defeat_hero_quest, type_monster_quest) the quest model does not keep.
struct QuestTail {
    uint32_t f44 = 0;  // type 3: +0x44 the hero to defeat (−1); type 4: +0x44 the monster's packed position
    uint16_t f48 = 0;  // type 3: +0x48 the players that succeeded (byte); type 4: +0x48 the creature type (−1)
    uint8_t f4c = 0;   // type 4: +0x4c the player (−1)
};
// The constructor values (type 4's position word keeps heap bits in the original; here 0x3ff).
QuestTail DefaultQuestTail(int32_t type);

// What game::save reads besides our models: per object, in parallel with the model lists, and the buffer pointers of
// empty vectors. The original writes an empty VC6 vector as write(begin, 0): begin is NULL only for a vector that
// never had a buffer (a cleared one keeps it), and such a write resets gzwrite's CRC — the saved file's trailer holds
// the CRC of the data after the last NULL write. The flags say "the empty vector has a buffer" (default: none).
struct SaveExtras {
    std::vector<QuestTail> questTails;       // per MapObjects::quests
    std::vector<uint8_t> seerHutByte12;      // per MapObjects::seerHuts: TSeerHut +0x12
    std::vector<uint32_t> boatPositionBits;  // per MapObjects::boats: the bits of the +0x07 word outside x:10, y:10
                                             // (bit 16) and z:4 (bit 26) — stack bits of obscureCell
    bool blackMarketsBuffer = false;
    std::array<bool, 8> monolithsTwoWayBuffer{}, monolithsOneWayBuffer{};
    bool whirlpoolsBuffer = false, gatePositionsBuffer = false, gateExitsBuffer = false, universitiesBuffer = false;
};

// GF-IO-26: game+0x4e7ac's storage (m_eventRecords, VC6's vector<type_event_record*>: _First +4, _Last +8, _End +0xc)
// as the game object keeps it - not saved, so it outlives a failed load, the next load and a new game. The capacity is
// what the vector's own checks see, (_End - _First) >> 2 (SAR); room is what the heap block really holds. They differ
// only after loadRecordedEvents' reserve of a count whose n * 4 wraps (a negative count: operator new(0), the
// smallest heap entry, two pointers; _End = _First + n * 4 lies before _First or far after it): the room checks then
// never grow the block and every push at index >= room writes past it (heap corruption; GF-IO-23 saw the image fault
// later in the small-block heap, GOG 0x45c8ec). No original function: the bookkeeping of that vector's three pointers.
struct RecordStorage {
    bool block = false;    // _First != NULL
    int32_t capacity = 0;  // (_End - _First) >> 2
    int32_t room = 0;      // the pointers the block holds
    // A reserve left the capacity past the block: the next push at index >= room overruns it.
    bool Poisoned() const { return block && (capacity < 0 || capacity > room); }
};
// The pointers operator new(0)'s block holds (VC6's small-block heap: a 16-byte entry with its size word at both ends).
constexpr int32_t kEmptyRecordBlockRoom = 2;
// vector::reserve(n) inlined in game::loadRecordedEvents GOG 0x49db40..0x49dbd9 (after clearEventRecords: size 0):
// capacity() (0 without a block) compared unsigned with n; below it the block is replaced by operator new(max(n, 0)
// * 4) (the product wraps) and _End = _First + n * 4. false: that block passes kHostBlockLimit (the image's operator
// new may fail and the loop write through NULL: unknown).
bool ReserveRecords(RecordStorage& st, int32_t n);
// vector::insert(end, 1, x) GOG 0x54d120 (push_back of a record) at `size`: the room check (_End - _Last) >> 2 < 1
// compared unsigned; a full vector grows to size + max(size, 1). false: the push writes at index >= room, past the
// block (only a poisoned capacity gets there).
bool PushRecord(RecordStorage& st, uint32_t size);

struct SaveGameState {
    // SavedGameHeader (built on game::save's stack by SavedGameHeader::reset 0x4bc010 (0x4bc110)).
    uint8_t campaign = 0;               // u8 [0x69779c] (0x6967bc): magic "H3SVC" instead of "H3SVG", the campaign block
    int32_t mapKind = kSaveMapKindSod;  // game+0x1f698: 0 RoE, 1 AB, 2 SoD
    std::array<uint8_t, 0x20> headerStack{};  // stack garbage written after the map kind (undefined)
    map::MapHeader mapInfo;             // game+0x1f86c
    std::array<uint8_t, 0x1cc> setupOptions{};  // game+0x1f6a0: SGameSetupOptions (H3PlayersInfo). RAW
    CampaignInfo campaignInfo;          // game+0x1f458 (written only with campaign)
    std::string saveName;               // game+0x1f4d5: a C string (H3Main::SaveGame copies the name there)
    std::array<uint8_t, 0x15f> nameBuffer{};  // the stack bytes after the name's NUL in its buffer (undefined)
    int16_t f1f454 = 0;                 // game+0x1f454 (written as a word of the sign-extended value)
    int8_t f1f635 = 0;                  // game+0x1f635
    std::array<uint8_t, game::kPlayerCount> isDead{};  // game+0x1f636
    int32_t currentPlayer = 0;          // [0x69ccf4] (0x69bd18)
    // game::save GOG 0x4be3f0.
    uint8_t g69955c = 0;                // u8 [0x69955c] (0x698584)
    map::ScenarioState scenario;        // artifactBanned, bannedSkills, rumors, heroOwner, heroMayBeHiredBy, map size
    std::array<uint8_t, game::kArtifactCount> randomArtifacts{};  // game+0x4e224
    map::RumourState rumour;            // game+0x4e419 (the current rumour, char[0x12d]), +0x4e546 (canned rumours used)
    std::vector<std::array<uint8_t, 0x1c>> blackMarkets;  // game+0x1f680 (begin +0x1f684). RAW
    map::FullMap map;                   // NewfullMap (game+0x1fb70; cells and pH3TileVision) and the game lists
    SaveExtras extras;
    uint8_t obeliskCount = 0;           // game+0x4e3e8
    std::array<uint8_t, 0x30> obeliskVisited{};  // game+0x4e3e9
    std::array<PlayerRecord, game::kPlayerCount> players;  // game+0x20ad0
    std::vector<game::TownState> towns;   // game+0x21610
    std::vector<game::HeroState> heroes;  // game+0x21620: 156
    uint8_t f1f4d4 = 0;                 // game+0x1f4d4
    uint8_t f1f634 = 0;                 // game+0x1f634
    map::GrailState grail;              // game+0x1f690..+0x1f696
    uint8_t cheater = 0;                // game+0x1f69c (H3API isCheater)
    map::GameDate date;                 // game+0x1f63e
    std::array<uint8_t, 0x20> f1f644{}; // game+0x1f644. RAW
    std::array<int32_t, 7> artifactMerchant{};  // game+0x1f664
    std::array<uint8_t, 0x20> visited{};           // game+0x4e344: players that visited, per object kind. RAW
    std::array<uint8_t, 8> keymasters{};           // game+0x4e364
    std::array<uint8_t, 6> cartographers{};        // game+0x4e36c. RAW
    std::array<uint8_t, 3> f4e372{};               // game+0x4e372. RAW
    std::array<std::vector<uint32_t>, 8> monolithsTwoWay;  // game+0x4e67c + 0x10·i (packed positions)
    std::array<std::vector<uint32_t>, 8> monolithsOneWay;  // game+0x4e6fc + 0x10·i
    std::vector<uint32_t> whirlpools;                       // game+0x4e77c
    map::UndergroundGates gates;                            // game+0x4e78c, +0x4e79c
    std::vector<std::array<uint8_t, 0x10>> universities;    // game+0x4e3c8. RAW
    std::vector<CreatureBank> creatureBanks;                // game+0x4e3d8
    std::vector<EventRecord> records;                       // game+0x4e7ac
    RecordStorage recordStorage;                            // game+0x4e7ac's block (not saved: GF-IO-26)
    // The save of the game with HD Mod and SoD_SP (the test saves). Inferred from those saves — the hooks' own code
    // lives in the plugins and is not ported: SoD_SP's LoHooks in saveSignPool 0x4b8f67, saveMinePool 0x4b926d and
    // saveGarrisonPool 0x4b95ad write the three counts as dwords, and HD+ (its HiHook of game::save) appends a block
    // after the records (ending in "HD3", "TLL"), kept here as bytes. The plain game: false and empty.
    bool sodSpCounts = false;
    std::vector<uint8_t> hdTail;
    // SoD_SP's event as NewfullMap::load's HiHook decoded it (read with SoD_SP loaded: SaveDialect::SodSp or game::load
    // with rules.sodsp loaded); applied to the session by the game's load (SodSpApplyLoadedEvent).
    SodSpLoadedEvent sodSpEvent;
};

// H3GzFile::WriteString16 0x4bb820 (0x4bb920) (__fastcall): the length as a word, then (for a positive word) the
// string's C string copied into a zeroed buffer of word + 1 bytes and written with the word as length. Returns the
// word, or −1: a failed write (the length write below 2 bytes unsigned, the data write below the word signed) or a
// negative word (the original returns the word; every caller only tests its sign). kNotReproduced: a positive word
// below the C string's length (a size above 0x7fff; the original's strcpy overruns the buffer).
int WriteString16(SaveFile& f, const std::string& s);

// armyGroup::save 0x44a6d0 (0x44af60): types (0x1c), counts (0x1c). 0 or −1.
int SaveArmy(SaveFile& f, const map::Army& a);
int SaveArmy(SaveFile& f, const int32_t (&types)[game::kArmySlotCount], const int32_t (&counts)[game::kArmySlotCount]);

// hero::save 0x4d8330 (0x4d8040) with type_obscuring_object::save 0x4d7a20 (0x4d7730). 0 or −1 (only a failure of the
// obscuring object's part is checked).
int SaveHero(SaveFile& f, const game::HeroState& h);
// town::save 0x5bd6f0 (0x5bdb00). 0 or −1.
int SaveTown(SaveFile& f, const game::TownState& t);
// playerData::save 0x4ba330 (0x4ba440). 0 or −1.
int SavePlayer(SaveFile& f, const PlayerRecord& p);

// NewSMapHeader::save 0x4c4bd0 (0x4c4cd0) with NewSMapHeader::saveVictoryCondition 0x4c3260 (0x4c3360). 0, −1 or
// kNotReproduced (a hero name of a player slot without a NUL before the slot's vector).
int SaveMapHeader(SaveFile& f, const map::MapHeader& h);
// SGameSetupOptions::save 0x4bde00 (0x4bdf00): 0 or −1.
int SaveSetupOptions(SaveFile& f, const std::array<uint8_t, 0x1cc>& o);
// SCampaign::save 0x48a9d0 (0x48afd0) (void).
void SaveCampaign(SaveFile& f, const CampaignInfo& c);
// SavedGameHeader::save GOG 0x4bc5d0 (ENG 0x4bc290, RUS 0x4bc390) of the header SavedGameHeader::reset builds.
// 0, −1 or kNotReproduced.
int SaveSavedGameHeader(SaveFile& f, const SaveGameState& s);

// NewfullMap::save 0x4fe590 (0x4fe2b0)(file, size, underground) with saveMapLayer 0x4feae0 (0x4fe800),
// saveMapObjects 0x505090 (0x504d80), saveObjectType 0x504290 (0x503f80), saveObject 0x503c90 (0x503980),
// saveBlackBox 0x5004f0 (0x500210), saveTreasureData 0x4ff560 (0x4ff280), saveMonsterData 0x501fd0 (0x501cf0),
// TSeerHut::save 0x5743a0 (0x574020), TQuestGuard::save 0x5738f0 (0x573570), the quests' save (vtable +0x34),
// saveTimedEventList 0x4fca20 (0x4fc740), saveTownEventList 0x4fce00 (0x4fcb20) and TTimedEvent::Save 0x4fcad0
// (0x4fc7f0). size and underground are mapInfo's (game+0x1f884, +0x1f888). 0, −1 or kNotReproduced (cells past the
// cell array, a quest index past the quests).
int SaveFullMap(SaveFile& f, const map::FullMap& m, const SaveExtras& x, int32_t size, uint8_t underground);

// One event record's save (vtable +0x0c) without its type byte: what SaveGame writes per record after the type.
// 1 or 0 as the original's, or kNotReproduced for a type outside 1..11.
int SaveEventRecord(SaveFile& f, const EventRecord& e);

// game::save. 0, −1 (a failed write the original checks; the file then ends there) or kNotReproduced (see the parts;
// also the tile vision shorter than (underground + 1)·width·height·2 or a record type outside 1..11).
// With SoD_SP loaded its HiHook decides first (SodSpPrepareSave: its event in the timed events, the extended format).
int SaveGame(const SaveGameState& s, SaveFile& f);
// game::save's body alone, without SoD_SP's hook: the state as it is (the diff tests' conversion of a user save).
int SaveGameData(const SaveGameState& s, SaveFile& f);

// TGzFile as H3Main::SaveGame passes it to game::save: write is gzwrite (res::GzWriter, opened with "wb6+", or "wb0+"
// when SaveGame's fourth argument is false). H3Main::SaveGame itself (the file name, the hero demobilization, the copy
// of the name into game+0x1f4d5) is not ported.
class GzSaveFile : public SaveFile {
public:
    explicit GzSaveFile(res::GzWriter& w) : w_(w) {}
    int32_t Write(const void* data, int32_t len) override { return w_.Write(data, unsigned(len)); }

private:
    res::GzWriter& w_;
};

}  // namespace h3::save
