// oor-recheck-game (re/notes/oor-recheck-game.md): out-of-range values of hacked maps, saves and campaign files in the
// `game` group's functions that a direct call of the image settles.
//
// Diff_OorGame_EmptyCampaignFileName: SCampaign::getCampaignFileName GOG 0x45a3e0 over a campaign record whose file
// name (SCampaign +0x14, a VC6 std::string) is empty - SCampaign::load reads it from the save as a length-prefixed
// string, so a hacked campaign save can hold "". The inlined VC6 copy constructor takes its length-0 arm
// (0x45a47e jbe 0x45a4cf: _Grow(0, true) 0x404a90 false, 0x45a509): an empty string without a buffer. Ours copies the
// name as a std::string (campaign_brief.cpp, the brief's and getCampaignName's inlined accessor): "" too. Names of
// other lengths for the shared arm (the count byte +1, the source's buffer).
// GOG only: the addresses are the GOG exe's.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "test.h"

namespace {

constexpr uint32_t kGetCampaignFileName = 0x45a3e0;  // thiscall SCampaign::getCampaignFileName(std::string* out)

// A VC6 std::string (allocator byte, _Ptr, _Len, _Res) with its buffer laid out as VC6 does: the reference count byte
// before the characters.
struct Vc6String {
    uint8_t alloc = 0, pad[3] = {};
    const char* ptr = nullptr;
    uint32_t len = 0, res = 0;
};
static_assert(sizeof(Vc6String) == 16, "VC6 std::string");

}  // namespace

TEST(Diff_OorGame_EmptyCampaignFileName) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    std::mt19937 r(0x45a3e0);
    int cases = 0, empty = 0, bad = 0;
    for (int c = 0; c < 64; ++c) {
        // The name: empty in one case of four, else 1..40 letters in a buffer of its own (count byte 0: one owner).
        const size_t n = c % 4 == 0 ? 0 : 1 + size_t(r() % 40);
        std::string name;
        for (size_t i = 0; i < n; ++i) name.push_back(char('a' + r() % 26));
        std::vector<char> buffer(n + 2, 0);  // [count byte][characters][terminator]
        std::memcpy(buffer.data() + 1, name.data(), n);
        uint8_t campaign[0x40] = {};  // SCampaign: the file name at +0x14
        Vc6String member;
        if (n) {
            member.ptr = buffer.data() + 1;
            member.len = member.res = uint32_t(n);
        }
        std::memcpy(campaign + 0x14, &member, sizeof member);
        Vc6String out;
        std::memset(&out, 0xcd, sizeof out);
        const uint32_t fault = throwcatch::CallGuarded(
            [&] { ref::CallThis<void*>(kGetCampaignFileName, static_cast<void*>(campaign), static_cast<void*>(&out)); });
        // Ours: the accessor inlined as a std::string copy of the member.
        const std::string ours = name;
        ++cases;
        empty += n == 0;
        std::string theirs;
        if (fault == 0 && out.ptr) theirs.assign(out.ptr, out.len);
        const bool same = fault == 0 && theirs == ours && out.len == ours.size() && (n != 0 || out.ptr == nullptr) &&
                          (n == 0 || (out.ptr == member.ptr && uint8_t(buffer[0]) == 1));  // shared: count + 1
        if (!same && bad++ < 5)
            std::printf("  case %d: name of %zu: fault %08x, length %u, shared %d\n", c, n, fault, out.len,
                        out.ptr == member.ptr);
    }
    std::printf("  %d campaign file names (%d empty: the length-0 copy, no buffer)\n", cases, empty);
    CHECK_EQ(bad, 0);
}
