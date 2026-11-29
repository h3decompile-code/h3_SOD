// The save-game diff (save_diff.h). homm3-decomp diff.cpp; GOG addresses.
#include "h3/net/save_diff.h"

#include <algorithm>
#include <cstring>

namespace h3::net {

namespace {
// CDiffHeader's constructor (inlined): {numBytes, oldNumBytes, copy} and three padding bytes.
void PutHeader(std::vector<uint8_t>& out, size_t at, int32_t numBytes, bool copy, int32_t oldNumBytes) {
    std::memcpy(&out[at], &numBytes, 4);
    std::memcpy(&out[at + 4], &oldNumBytes, 4);
    out[at + 8] = copy ? 1 : 0;
}
}  // namespace

int32_t DiffMaker::CountSameBytes(int32_t oldOffset, int32_t newOffset) const {
    int32_t count = 0;
    for (;;) {
        // The original compares first (reading one past either end) and then checks the bounds: at an end it stops
        // with the same count whatever the extra byte was.
        if (oldOffset + count >= oldSize || newOffset + count >= newSize) break;
        if (oldData[oldOffset + count] != newData[newOffset + count]) break;
        ++count;
    }
    return count;
}

bool DiffMaker::FindNextSame(int32_t oldOffset, int32_t newOffset, int32_t& oldCount, int32_t& newCount) const {
    oldCount = 1;
    newCount = 1;
    ++oldOffset;
    ++newOffset;
    for (;;) {
        for (int32_t newDelta = 0; newDelta < 64; ++newDelta) {
            for (int32_t oldDelta = 0; oldDelta < 64; ++oldDelta) {
                if (oldOffset + oldDelta + 16 >= oldSize) return false;
                if (newOffset + newDelta + 16 >= newSize) return false;
                if (std::memcmp(newData + newOffset + newDelta, oldData + oldOffset + oldDelta, 16) == 0) {
                    newCount += newDelta;
                    oldCount += oldDelta;
                    return true;
                }
            }
        }
        oldOffset += 64;
        newOffset += 64;
        oldCount += 64;
        newCount += 64;
    }
}

// Inlined here: CDiffMaker::countSameBytes (diff.cpp:115), CDiffHeader::CDiffHeader (diff.cpp:43).
std::optional<std::vector<uint8_t>> DiffMaker::MakeDiff() const {
    const size_t capacity = size_t(std::max(oldSize, newSize)) + 5000;
    std::vector<uint8_t> out(capacity, 0);
    int32_t oldOffset = 0, newOffset = 0;
    size_t diffOffset = 4;
    auto fits = [&](size_t n) { return diffOffset + n <= capacity; };
    for (;;) {
        const int32_t sameCount = CountSameBytes(oldOffset, newOffset);
        if (!sameCount) {
            int32_t oldCount = 0, newCount = 0;
            if (FindNextSame(oldOffset, newOffset, oldCount, newCount)) {
                if (!fits(kDiffHeaderSize + size_t(newCount))) return std::nullopt;
                PutHeader(out, diffOffset, newCount, true, oldCount);
                diffOffset += kDiffHeaderSize;
                std::memcpy(&out[diffOffset], newData + newOffset, size_t(newCount));
                diffOffset += size_t(newCount);
                newOffset += newCount;
                oldOffset += oldCount;
            } else {
                const int32_t rest = newSize - newOffset;
                if (rest < 0 || !fits(kDiffHeaderSize + size_t(rest))) return std::nullopt;
                PutHeader(out, diffOffset, rest, true, 0);
                diffOffset += kDiffHeaderSize;
                if (rest) std::memcpy(&out[diffOffset], newData + newOffset, size_t(rest));
                diffOffset += size_t(rest);
                break;
            }
        } else {
            if (!fits(kDiffHeaderSize)) return std::nullopt;
            PutHeader(out, diffOffset, sameCount, false, 0);
            diffOffset += kDiffHeaderSize;
            oldOffset += sameCount;
            newOffset += sameCount;
        }
    }
    const uint32_t numBytes = uint32_t(newSize);
    std::memcpy(out.data(), &numBytes, 4);
    out.resize(diffOffset);
    return out;
}

// CDiffFile::apply GOG 0x490f60 (CDiffFile::getData inlined: the records follow the size word).
std::optional<std::vector<uint8_t>> ApplyDiff(const uint8_t* diff, size_t diffLen, const uint8_t* oldSave,
                                              size_t oldLen) {
    if (diffLen < 4) return std::nullopt;
    uint32_t numBytes;
    std::memcpy(&numBytes, diff, 4);
    std::vector<uint8_t> out(numBytes);
    const uint8_t* data = diff + 4;
    const size_t dataLen = diffLen - 4;
    uint32_t resultOffset = 0, diffOffset = 0;
    int32_t oldOffset = 0;
    while (resultOffset < numBytes) {
        if (size_t(diffOffset) + kDiffHeaderSize > dataLen) return std::nullopt;
        int32_t n, oldN;
        std::memcpy(&n, data + diffOffset, 4);
        std::memcpy(&oldN, data + diffOffset + 4, 4);
        const bool copy = data[diffOffset + 8] != 0;
        diffOffset += kDiffHeaderSize;
        if (n < 0 || size_t(resultOffset) + size_t(n) > numBytes) return std::nullopt;  // past the new save
        if (copy) {
            if (size_t(diffOffset) + size_t(n) > dataLen) return std::nullopt;
            std::memcpy(out.data() + resultOffset, data + diffOffset, size_t(n));
            diffOffset += uint32_t(n);
            resultOffset += uint32_t(n);
            oldOffset += oldN;
        } else {
            if (oldOffset < 0 || size_t(oldOffset) + size_t(n) > oldLen) return std::nullopt;
            std::memcpy(out.data() + resultOffset, oldSave + oldOffset, size_t(n));
            resultOffset += uint32_t(n);
            oldOffset += n;
        }
    }
    return out;
}

}  // namespace h3::net
