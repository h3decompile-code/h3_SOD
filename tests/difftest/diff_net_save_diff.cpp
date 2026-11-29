// Diff test of the save-game diff (h3/net/save_diff.h) against the image's CDiffMaker / CDiffFile (GOG only):
// random "old" saves and "new" ones made from them by edits (changed runs, insertions, deletions, a whole new tail,
// equal saves, empty and tiny saves, saves shorter than the 16-byte match window), diffed by the image's makeDiff and
// ours; the records must agree byte for byte except the headers' three padding bytes (the image's stack garbage).
// findNextSame is called directly at random offsets; apply rebuilds the new save from each diff on both sides.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/net/save_diff.h"
#include "test.h"

using namespace h3::net;

namespace {
constexpr uint32_t kCtor = 0x491030, kFindNextSame = 0x491050, kMakeDiff = 0x491140, kApply = 0x490f60,
                   kDelete = 0x60ab30;

struct ImageMaker {
    const uint8_t* oldData;
    const uint8_t* newData;
    int32_t oldSize, newSize;
};

// The image's diff without the headers' padding (the record walk the size word and headers describe).
std::vector<uint8_t> Masked(const uint8_t* d, size_t len) {
    std::vector<uint8_t> out(d, d + len);
    size_t at = 4;
    while (at + kDiffHeaderSize <= len) {
        int32_t n;
        std::memcpy(&n, &out[at], 4);
        const bool copy = out[at + 8] != 0;
        out[at + 9] = out[at + 10] = out[at + 11] = 0;
        at += kDiffHeaderSize + (copy ? size_t(n) : 0);
    }
    return out;
}
std::string N(int64_t v) { return std::to_string(v); }
}  // namespace

TEST(Diff_NetSaveDiff) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    std::mt19937 rng(0x490f60u);
    auto r = [&](int n) { return n <= 0 ? 0 : int(rng() % uint32_t(n)); };
    int bad = 0, diffs = 0, finds = 0, applies = 0, refused = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (int round = 0; round < 600 && bad < 10; ++round) {
        // The old save: random bytes or long equal runs (saves are mostly zeros).
        const int kind = r(8);
        std::vector<uint8_t> oldSave(size_t(kind == 0 ? r(20) : kind == 1 ? r(200) : r(6000)));
        const int alphabet = r(3) ? 2 : 256;
        for (auto& b : oldSave) b = uint8_t(r(alphabet));
        std::vector<uint8_t> newSave = oldSave;
        const int edits = r(6) == 0 ? 0 : 1 + r(12);
        for (int e = 0; e < edits; ++e) {
            const int op = r(4);
            const size_t at = size_t(r(int(newSave.size()) + 1));
            const size_t len = size_t(1 + r(r(4) ? 40 : 600));
            if (op == 0) {  // a changed run
                for (size_t i = at; i < at + len && i < newSave.size(); ++i) newSave[i] = uint8_t(r(256));
            } else if (op == 1) {  // an insertion
                std::vector<uint8_t> ins(len);
                for (auto& b : ins) b = uint8_t(r(256));
                newSave.insert(newSave.begin() + ptrdiff_t(at), ins.begin(), ins.end());
            } else if (op == 2) {  // a deletion
                newSave.erase(newSave.begin() + ptrdiff_t(at), newSave.begin() + ptrdiff_t(std::min(newSave.size(), at + len)));
            } else {  // a new tail
                newSave.resize(at);
                for (size_t i = 0; i < len; ++i) newSave.push_back(uint8_t(r(256)));
            }
        }
        // The image reads one byte past either save (countSameBytes): pad both.
        std::vector<uint8_t> oldBuf = oldSave, newBuf = newSave;
        oldBuf.resize(oldSave.size() + 16, uint8_t(r(256)));
        newBuf.resize(newSave.size() + 16, uint8_t(r(256)));
        const int32_t oldSize = int32_t(oldSave.size()), newSize = int32_t(newSave.size());

        ImageMaker im{};
        ref::CallThis<void*>(kCtor, static_cast<void*>(&im), static_cast<const void*>(oldBuf.data()), oldSize,
                             static_cast<const void*>(newBuf.data()), newSize);
        if (im.oldData != oldBuf.data() || im.newData != newBuf.data() || im.oldSize != oldSize || im.newSize != newSize)
            fail("CDiffMaker fields");
        DiffMaker ours(oldBuf.data(), oldSize, newBuf.data(), newSize);

        // findNextSame at random offsets.
        for (int k = 0; k < 4; ++k) {
            const int32_t o = r(oldSize + 1), n = r(newSize + 1);
            int32_t io = -7, in = -7, oo = -7, on = -7;
            const bool ir = ref::CallThis<bool>(kFindNextSame, static_cast<void*>(&im), o, n, &io, &in);
            const bool orr = ours.FindNextSame(o, n, oo, on);
            if (ir != orr || io != oo || in != on)
                fail("findNextSame " + N(o) + "," + N(n) + ": image " + N(ir) + " " + N(io) + "/" + N(in) + ", ours " +
                     N(orr) + " " + N(oo) + "/" + N(on));
            ++finds;
        }

        // makeDiff: only where the image's buffer holds the records (ours says so).
        const auto ourDiff = ours.MakeDiff();
        if (!ourDiff) {
            ++refused;
            continue;
        }
        uint32_t imageSize = 0xcdcdcdcd;
        uint8_t* imageDiff = ref::CallThis<uint8_t*>(kMakeDiff, static_cast<void*>(&im), &imageSize);
        const std::vector<uint8_t> theirs = Masked(imageDiff, imageSize);
        if (theirs != *ourDiff)
            fail("makeDiff round " + N(round) + ": sizes " + N(imageSize) + " / " + N(ourDiff->size()));
        ++diffs;

        // apply on both sides.
        uint8_t* rebuilt = ref::CallThis<uint8_t*>(kApply, static_cast<void*>(imageDiff), static_cast<const void*>(oldBuf.data()),
                                                   oldSize);
        const auto ourRebuilt = ApplyDiff(ourDiff->data(), ourDiff->size(), oldBuf.data(), oldSave.size());
        if (!ourRebuilt || ourRebuilt->size() != newSave.size() || std::memcmp(rebuilt, ourRebuilt->data(), newSave.size()) != 0 ||
            *ourRebuilt != newSave)
            fail("apply round " + N(round));
        ++applies;
        ref::CallCdecl<void>(kDelete, static_cast<void*>(rebuilt));
        ref::CallCdecl<void>(kDelete, static_cast<void*>(imageDiff));
    }
    std::printf("    Diff_NetSaveDiff: %d diffs, %d findNextSame, %d applies, %d past the buffer (not run)\n", diffs, finds,
                applies, refused);
}
