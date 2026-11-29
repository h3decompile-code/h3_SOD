#pragma once
// The save-game diff a network game sends instead of the whole save (homm3-decomp diff.cpp; GOG addresses):
// game::transmitSaveGame diffs the new save against data\orig.dat (CDiffMaker), game::receiveSaveGame rebuilds it
// (CDiffFile::apply). The diff is a size word (the new save's length) and records of a 12-byte CDiffHeader
// {numBytes, oldNumBytes, copy} - copy 1: numBytes new bytes follow and oldNumBytes old ones are skipped; copy 0:
// numBytes bytes are taken from the old save. The header's three padding bytes are the original's stack garbage
// (ours are zero). Diff-tested by Diff_NetSaveDiff.
#include <cstdint>
#include <optional>
#include <vector>

namespace h3::net {

constexpr int kDiffHeaderSize = 12;  // sizeof(CDiffHeader)

// CDiffMaker (0x10): the two saves.
struct DiffMaker {
    const uint8_t* oldData = nullptr;  // +0x00
    const uint8_t* newData = nullptr;  // +0x04
    int32_t oldSize = 0;               // +0x08
    int32_t newSize = 0;               // +0x0c
    // CDiffMaker::CDiffMaker GOG 0x491030.
    DiffMaker(const uint8_t* oldBytes, int32_t oldLen, const uint8_t* newBytes, int32_t newLen)
        : oldData(oldBytes), newData(newBytes), oldSize(oldLen), newSize(newLen) {}

    // CDiffMaker::countSameBytes (inlined into makeDiff): the run of equal bytes. The original reads one byte past
    // either save before its bounds checks; the read cannot change the count, so the port does not make it.
    int32_t CountSameBytes(int32_t oldOffset, int32_t newOffset) const;
    // CDiffMaker::findNextSame GOG 0x491050: the next place (within 64-byte windows) where 16 bytes agree.
    bool FindNextSame(int32_t oldOffset, int32_t newOffset, int32_t& oldCount, int32_t& newCount) const;
    // CDiffMaker::makeDiff GOG 0x491140: the diff (its allocation is max(oldSize, newSize) + 5000 bytes; the original
    // writes past it when the records need more - a heap overrun: nullopt).
    std::optional<std::vector<uint8_t>> MakeDiff() const;
};

// CDiffFile::apply GOG 0x490f60: the new save rebuilt from the old one. nullopt where the original reads past the
// diff or the old save (a malformed diff: unknown heap memory).
std::optional<std::vector<uint8_t>> ApplyDiff(const uint8_t* diff, size_t diffLen, const uint8_t* oldSave,
                                              size_t oldLen);

}  // namespace h3::net
