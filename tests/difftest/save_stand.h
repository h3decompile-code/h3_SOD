#pragma once
// The stand of the saved-game tests (diff_save_game.cpp): a write recorder for both sides (ours through SaveFile, the
// image's through a fake TAbstractFile whose vtable +8 is ours), the image's game object laid out from a
// SaveGameState in our own memory (game::save only reads; the copies SavedGameHeader::reset makes go to the image's
// heap and are freed by it), and the inverse: a SaveGameState read from an image game object.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/save/save_game.h"

namespace savetest {

namespace s {
constexpr ref::Addr kGameSave = {0x4be0b0, 0x4be1b0};       // thiscall game::save(TAbstractFile*) -> int
constexpr ref::Addr kNil = {0x694e44, 0x693e64};            // _Tree<int, type_map_hero_info>::_Nil
constexpr ref::Addr kCampaign = {0x69779c, 0x6967bc};       // u8
constexpr ref::Addr kCurrentPlayer = {0x69ccf4, 0x69bd18};  // i32
constexpr ref::Addr kG69955c = {0x69955c, 0x698584};        // u8
constexpr ref::Addr kTileVision = {0x698a48, 0x697a68};     // u8*
constexpr ref::Addr kMapWidth = {0x6783c8, 0x6773e8};       // i32 (height at +4)
constexpr ref::Addr kMain = {0x699538, 0x698560};           // game*
constexpr ref::Addr kQuestVtables = {0x641798, 0x640770};   // type t at +0x3c·(t − 1)
constexpr ref::Addr kRecordVtables = {0x63de8c, 0x63ce6c};  // type t at +0x18·(t − 1)
constexpr ref::Addr kHeaderCtor = {0x45a480, 0x45a890};     // thiscall NewSMapHeader() (creates _Nil when needed)
}  // namespace s

// One write call: its bytes are data[offset, offset + len) (len 0 for a negative or huge length).
struct Call {
    size_t offset = 0;
    int32_t len = 0;
    bool null = false;
    uint32_t site = 0, callers = 0;  // the image's call site and caller chain (read_sites.h); 0 for ours
};

// The vectors start empty but with the capacity of an earlier recording's (a pool of given-back buffers): a save
// makes ~10^5 write calls, and growing the vectors from nothing on every save was a quarter of the e2e tests' time.
struct Recording {
    std::vector<uint8_t> data;
    std::vector<uint8_t> undefined;  // per data byte: 1 - undefined in the original (reported by ours); past its end: 0
    std::vector<Call> calls;
    int64_t failAt = -1;  // this call returns failResult instead of its length
    int32_t failResult = 0;
    int32_t Record(const void* p, int32_t len);
    void MarkUndefined(int32_t from, int32_t count);
    Recording();
    Recording(const Recording&) = default;
    Recording(Recording&&) = default;
    Recording& operator=(const Recording&) = default;
    Recording& operator=(Recording&&) = default;
    ~Recording();
};

class OurFile : public h3::save::SaveFile {
public:
    explicit OurFile(Recording& r) : r_(r) {}
    int32_t Write(const void* data, int32_t len) override { return r_.Record(data, len); }
    void Undefined(int32_t from, int32_t count) override { r_.MarkUndefined(from, count); }

private:
    Recording& r_;
};

// The image's game::save on the game object g writing into r. Returns its result.
int ImageSave(uint8_t* g, Recording& r);

// Compares the image's calls with ours: count, each length and NULL flag, the bytes but those ours marks undefined.
// Empty or the first difference.
std::string CompareRecordings(const Recording& image, const Recording& ours);

// Memory that stays put (zeroed).
class Arena {
public:
    explicit Arena(uint8_t fill = 0) : fill_(fill) {}
    uint8_t* Alloc(size_t n);  // filled with the arena's fill byte (0 unless a test asks for another)

private:
    std::vector<std::unique_ptr<uint8_t[]>> blocks_;
    uint8_t fill_;
    uint8_t* free_ = nullptr;  // the current chunk's unused part (small allocations share chunks)
    size_t left_ = 0;
};

// The image's game object for s, in our memory. While it lives, Use() points pH3Main, pH3TileVision, the map size
// and the globals game::save reads at it (Restore() puts the old values back; the destructor too).
class ImageGame {
public:
    // fill: the byte our memory holds before the object is laid out (wholecmp lays it out twice to find the bytes the
    // mapping does not write).
    explicit ImageGame(const h3::save::SaveGameState& s, uint8_t fill = 0);
    ~ImageGame();
    ImageGame(const ImageGame&) = delete;
    ImageGame& operator=(const ImageGame&) = delete;
    uint8_t* Game() { return g_; }
    Arena& Mem() { return a_; }  // more of our memory for the object (wholecmp's unsaved fields)
    void Use();
    void Restore();

private:
    Arena a_;
    uint8_t* g_ = nullptr;
    uint8_t* vision_ = nullptr;
    const h3::save::SaveGameState& s_;
    bool used_ = false;
    uint32_t saved_[8] = {};
};

// The VC6 containers the builder writes (into our memory).
void PutVcString(Arena& a, uint8_t* at, const std::string& v);
uint8_t* PutVcVector(Arena& a, uint8_t* at, size_t bytes, bool hasBuffer);  // returns begin (to fill)

// A quest object (type_quest, 0x60) as game::load makes it (one per quest; the seer huts and guards share it).
uint8_t* PutQuest(Arena& a, const h3::map::Quest& q, const h3::save::QuestTail& t);

// Everything game::save reads, from the image's game object g (and the globals). The undefined stack bytes stay 0.
void ReadImageGame(const uint8_t* g, h3::save::SaveGameState& s);

}  // namespace savetest
