#pragma once
// Field-by-field codecs of the records the save writes and reads as blocks (hero artifacts, armies, resources, bit
// sets, creature counts, shroud entries, seer hut rewards, packed position vectors). Each record has an encoder (the
// record's fields into its file bytes) and a decoder (the bytes back into the fields); the save writer (save_game.cpp,
// save_map.cpp) and the reader (save_read.cpp) go through them, so the file bytes no longer depend on the in-memory
// layout of our records (x64, padding, byte order). Each writer still makes the original's single write of the block,
// so the write boundaries and the checks on their results are unchanged. Inventory: re/notes/io-struct-copies.md.
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "h3/game/hero_state.h"
#include "h3/io/le.h"
#include "h3/map/h3m_quests.h"
#include "h3/map/town_setup.h"
#include "h3/save/save_game.h"

namespace h3::save::rec {

// H3Artifact: id, extra (dwords). Hero +0x12d (19 body slots, 0x98 bytes) and +0x1d4 (64 backpack entries, 0x200).
constexpr size_t kArtifactSize = 8;
void EncodeArtifacts(const game::HeroArtifact* a, size_t n, uint8_t* out);
void DecodeArtifacts(const uint8_t* in, size_t n, game::HeroArtifact* a);

// A shroud record's entry (map::ShroudEntry): x, yz, before, after (words).
constexpr size_t kShroudEntrySize = 8;
void EncodeShroudEntry(const map::ShroudEntry& e, uint8_t* out);
map::ShroudEntry DecodeShroudEntry(const uint8_t* in);

// TSeerHut's reward (+0x05): type, value, second value (dwords).
constexpr size_t kSeerHutRewardSize = 0xc;
void EncodeSeerHutReward(const map::SeerHut& h, uint8_t* out);
void DecodeSeerHutReward(const uint8_t* in, map::SeerHut& h);

// An integral array (resources, armies' types and counts, creature counts, town spells, a bitset<64>, packed
// positions): n values of sizeof(T) little-endian bytes each.
template <class T>
std::vector<uint8_t> EncodeInts(const T* a, size_t n) {
    std::vector<uint8_t> out(n * sizeof(T));
    ::h3::io::PutLeArray(out.data(), a, n);
    return out;
}
template <class T>
void DecodeInts(const uint8_t* in, T* a, size_t n) {
    ::h3::io::GetLeArray(in, a, n);
}

// A block write of encoded bytes: SaveFile::Write(data, size) once, as the original's single write. An empty block is
// written from a non-NULL pointer (a NULL data pointer resets gzwrite's CRC, which only an empty vector without a
// buffer does: SaveVector).
int32_t WriteBlock(SaveFile& f, const std::vector<uint8_t>& bytes);

template <class T>
int32_t WriteInts(SaveFile& f, const T* a, size_t n) {
    return WriteBlock(f, EncodeInts(a, n));
}
template <class T, size_t N>
int32_t WriteInts(SaveFile& f, const T (&a)[N]) {
    return WriteInts(f, a, N);
}
template <class T, size_t N>
int32_t WriteInts(SaveFile& f, const std::array<T, N>& a) {
    return WriteInts(f, a.data(), N);
}
int32_t WriteArtifacts(SaveFile& f, const game::HeroArtifact* a, size_t n);

}  // namespace h3::save::rec
