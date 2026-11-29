#pragma once
// The end-to-end comparisons of the integration (diff_e2e.cpp): the image's game::save of its own game object against
// game::save of our shared state (h3/play/game_state.h), byte for byte with the write calls (the bytes the save format
// leaves undefined are masked: ours reports them), and on a difference the first category that differs, named by
// writing each part of both saved games on its own.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "difftest/save_stand.h"
#include "h3/play/game_state.h"

namespace e2etest {

struct SaveDiff {
    std::string bytes;  // CompareRecordings of the whole saves ("" when equal)
    std::string field;  // the first category of the saved games that differs (or "" when the parts are all equal)
    int ours = 0;       // our SaveFromState's result
    int image = 0;      // the image's game::save's
};

// The image's game object g (and the globals game::save reads) saved by the image and the state saved by ours.
SaveDiff CompareSaves(uint8_t* g, const h3::play::GameState& st);

// The first category in which two saved-game states differ when each part is written on its own: the header, the
// setup options, the campaign, the scalars, the scenario, the map (header-level, then cells, objects, events), the
// players, the towns, the heroes, the lists, the records. "" when all are equal.
std::string FirstDifference(const h3::save::SaveGameState& image, const h3::save::SaveGameState& ours);

// What the original leaves as stack garbage (the newMap and load tests mask the same bits): ours takes the image's.
// The heroes' position words outside x:10, y:10 (bit 16), z:4 (bit 26) (img: the image's state read now).
void AdoptHeroBits(const h3::save::SaveGameState& img, h3::play::GameState& st);
// After newMap: the heroes' and boats' position bits, the lists' packed points' stack bits, the monster quests' heap
// bits, the show-hero records' position bits, the seer huts' reward bytes TSeerHut::read does not write.
void AdoptGarbage(uint8_t* g, h3::play::GameState& st);
// The same on the shared model alone (boatBits: the boats' extra bits to set, or null).
void AdoptGarbage(uint8_t* g, h3::map::NewMapGame& game, std::vector<uint32_t>* boatBits);
// The event records' packed points keep the stack bits of the callers' type_point slots outside x, y, z (the move
// records' source and destination, the boats' locations, the erased point, the show-hero positions).
void AdoptRecordBits(const h3::save::SaveGameState& img, h3::play::GameState& st);
void AdoptRecordBits(const h3::save::SaveGameState& img, h3::map::NewMapGame& game);
// The bytes of a NewSMapHeader (mapInfo) its constructor leaves as the stack had them: a header read into a stack
// object keeps them (rebuildRandomMapPlayerSetup's, getHeaders' row, game::load's SavedGameHeader).
bool UndefinedHeaderByte(size_t off);
// The fields of the shared model that neither a saved game nor game::load touch (the hero setups with their
// biographies, the disabled shrines and spells, game+0x90, the tutorial byte, game+0x4e375..+0x4e377, sRand's seed,
// the lobby's heroes and bonuses):
// the image's (a
// previous game's in the original), for a test that loads a save into both sides.
void AdoptUnsaved(const uint8_t* g, h3::map::NewMapGame& game);
// After game::load: the bytes the load leaves as its allocation had them (heap or stack) - each CObject's random byte
// (+0x0a; the save does not hold it), the map header's undefined bytes (the SavedGameHeader's stack), the quests' value bytes the type's load does not read (the whole word for types
// 3 and 4, the bytes past a 16-bit read for 1 and 8, past the byte for 9), the move records' restore facing (+0x10;
// not serialized). The records are matched in order (after a load every record is a play record).
void AdoptLoadGarbage(const uint8_t* g, h3::map::NewMapGame& game);
// The visits' state newMap does not touch (it keeps the previous game's in the original), from the image's state
// before newMap.
void AdoptVisits(const h3::save::SaveGameState& before, h3::map::NewMapGame& game);

// setSpecialRumour's first attempt with category 9 sorts its frame's uninitialized value[8] (what perWeek's callees,
// the C runtime and Windows left there; it differs from process to process: re/notes/integration.md, Part 5). Our
// side takes it from the image's run (NewMapContext::uninitializedStats): while this object lives the image's
// getCategoryStats (GOG 0x5dee70) is entered through a thunk that keeps the incoming value[] of the first call after
// Reset(). Not available for the RUS image (no address): the category stays refused there.
class RumourFrame {
public:
    RumourFrame();
    ~RumourFrame();
    RumourFrame(const RumourFrame&) = delete;
    RumourFrame& operator=(const RumourFrame&) = delete;
    void Reset();  // before the image's perDay
    // The first call's incoming value[] when its category was 9 (the special rumour's first attempt), else nullopt.
    std::optional<std::array<int32_t, 8>> Values() const;
    bool Called() const;  // a call since Reset()
    // The value[] of the last call (where its caller's array is), nullptr before any.
    int32_t* LastArray() const;
};

}  // namespace e2etest
