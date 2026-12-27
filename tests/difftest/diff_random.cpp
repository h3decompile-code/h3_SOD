// Random number generator diff test (h3/core/random.h): the image's CRT srand/rand and the game wrappers 0x50c7c0,
// MultiplayerRandom 0x50b3c0 (normal branch; network branch uses timeGetTime, tested elsewhere by swapping the flag).
#include <cstring>
#include <random>
#include <string>

#include "difftest/ref_image.h"
#include "h3/core/random.h"
#include "h3/mod/hdplus.h"
#include "test.h"

namespace {
namespace a {
constexpr ref::Addr kSrand = {0x61841f, 0x6174af};        // cdecl(seed)
constexpr ref::Addr kRand = {0x61842c, 0x6174bc};         // cdecl() -> int
constexpr ref::Addr kRange = {0x50c7c0, 0x50b0f0};        // fastcall(min, max)
constexpr ref::Addr kMultiplayer = {0x50b3c0, 0x50b090};  // fastcall(min, max)
constexpr ref::Addr kNetworkFlag = {0x69959c, 0x6985c4};  // u8 (read as a dword)
}  // namespace a
}  // namespace

TEST(Diff_Random) {
    std::mt19937 rng(41);
    uint32_t flag;
    std::memcpy(&flag, reinterpret_cast<void*>(uint32_t(a::kNetworkFlag)), 4);
    CHECK_EQ(flag, 0u);  // the test stand does not enable network play: MultiplayerRandom goes through rand
    int bad = 0, calls = 0;
    for (int s = 0; s < 300 && bad < 5; ++s) {
        const uint32_t seed = s < 3 ? uint32_t(s) : rng();
        ref::CallCdecl<void>(a::kSrand, seed);
        h3::Random mine;
        mine.Seed(seed);
        for (int i = 0; i < 200; ++i) {
            int lo = 0, hi = 0;
            switch (rng() % 5) {
            case 0: lo = int(rng() % 10); hi = lo + int(rng() % 10); break;
            case 1: lo = int(rng() % 100) - 50; hi = int(rng() % 100) - 50; break;  // including hi < lo
            case 2: lo = int(rng()); hi = lo; break;
            case 3: lo = -int(rng() % 100000); hi = int(rng() % 100000); break;
            default: lo = int(rng() >> 2); hi = lo + int(rng() >> 2); break;  // wide ranges
            }
            int theirs, ours;
            const int op = int(rng() % 3);
            if (op == 0) { theirs = ref::CallCdecl<int>(a::kRand); ours = mine.Next(); }
            else if (op == 1) { theirs = ref::CallFast<int>(a::kRange, lo, hi); ours = mine.Range(lo, hi); }
            else { theirs = ref::CallFast<int>(a::kMultiplayer, lo, hi); ours = h3::MultiplayerRandom(h3::mod::SafeStream(mine), lo, hi, false, nullptr); }
            ++calls;
            if (theirs != ours && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "seed " + std::to_string(seed) + " op " + std::to_string(op) + " [" +
                                                   std::to_string(lo) + ", " + std::to_string(hi) + "]: " +
                                                   std::to_string(theirs) + " vs " + std::to_string(ours));
        }
    }
    // uitest12: safeRandom's (MultiplayerRandom) network arms with max == min and max < min (GOG 0x50b205 / 0x50b20c):
    // the flag set, ranges that return before the clock is read (the game's two callers in the combat screen pass
    // (0, 100) and (0, frequency > 0) only; called here directly as a hacked caller would).
    const uint32_t one = 1;
    std::memcpy(reinterpret_cast<void*>(uint32_t(a::kNetworkFlag)), &one, 4);
    int netCalls = 0;
    for (int i = 0; i < 400; ++i) {
        const int lo = int(rng()) >> (rng() % 31);
        const int hi = (i & 1) ? lo : lo - 1 - int(rng() % 1000);
        const int theirs = ref::CallFast<int>(a::kMultiplayer, lo, hi);
        h3::Random mine;
        const int ours = h3::MultiplayerRandom(mine, lo, hi, true, nullptr);
        ++netCalls;
        if (theirs != ours && bad++ < 5)
            test::Fail(__FILE__, __LINE__, "network [" + std::to_string(lo) + ", " + std::to_string(hi) + "]: " +
                                               std::to_string(theirs) + " vs " + std::to_string(ours));
    }
    std::memcpy(reinterpret_cast<void*>(uint32_t(a::kNetworkFlag)), &flag, 4);
    std::printf("  compared %d calls, %d network calls\n", calls, netCalls);
    CHECK_EQ(bad, 0);
}
