#pragma once
// SoD_SP's map maker's blob (re/notes/hd-logic-specs.md, "SoD_SP map maker's blob"): a Random Resource marker whose
// TreasureData message carries base64 (three times) data from the Unleashed editor. NewfullMap::readResourceData's
// LoHook 0x4ffbdd (handler 0x1001a990) decodes it into the map's option locks and features and keeps it; game::newMap's
// HiHook 0x4bfcbe around randomizeEvents (handler 0x1001acd0) applies its object records and hero level seeds, then
// frees it. Loaded only.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace h3::mod {

// SoD_SP's base64 decoder (FUN_10017d40): the 64 letters and '=' (value 0) count, every other byte is skipped; the
// count must be a non-zero multiple of 4 (else false). Groups of 4 make 3 bytes into an allocation of count / 4 * 3;
// at the first group with a '=' seen (in it or before) the size is the bytes written less the '=' count (1 or 2; 3 or
// more: false). `out` gets the whole allocation, `size` the decoded size.
bool SodSpBase64Decode(const uint8_t* p, size_t n, std::vector<uint8_t>& out, int32_t& size);

// The decoder's result for a marker's message.
enum class SodSpBlobTake {
    NotMarker,   // a blob is already held: the resource is read as any other
    Taken,       // the marker: its message emptied, no TreasureData appended (kept as a blob when valid)
    Undefined,   // the checks read outside the decoded block (not reproduced)
};
// The marker's message (FUN_1001a990 after the template checks): decoded with FUN_10017f70 (base64 three times); a
// valid blob sets the features (& 1), the locks (% 3) and the 40 option bytes of the locks != 2 for the session and
// is kept for newMap; an invalid one is dropped. The message is emptied either way.
SodSpBlobTake SodSpTakeMapBlob(std::string& message);

// Whether a blob is held (DAT_10069a54) and its object record count.
bool SodSpBlobHeld();
int32_t SodSpBlobRecordCount();
// newMap's applier after randomizeEvents (FUN_1001acd0), the object records first: the blob's 16-byte records at
// o4 + 4, copied (the map side applies them: h3/map/sodsp_records.h). A count of 0 or below gives none (the loop runs
// while 0 < count). false: they reach past the decoded data (not reproduced).
bool SodSpMapBlobRecords(std::vector<std::array<uint8_t, 16>>& records);
// Then the hero block: per hero h below `heroCount` (the immediate at 0x4bd145: 156) the byte o3 + 2h + 1, which when
// non-zero becomes hero h's levelSeed (seeds[h]; 0 keeps it). false: the block lies outside the decoded data (not
// reproduced). The caller then frees the blob (SodSpDropMapBlob).
bool SodSpMapBlobHeroSeeds(std::vector<uint8_t>& seeds, int heroCount);
// Drops a held blob (FUN_1001a6b0).
void SodSpDropMapBlob();

}  // namespace h3::mod
