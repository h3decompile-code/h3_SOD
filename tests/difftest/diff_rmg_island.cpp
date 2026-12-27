// The water zone island's noise (h3/rmg/connections.cpp IslandMask, GOG only): generateRmgIslandMask GOG 0x53ed00
// with subdivideRmgNoiseRegion 0x53e9e0, called directly in the image (fastcall: the mask in ECX, the width in EDX,
// the height on the stack) and in the port from the same CRT seed, over masks of every size up to 12 by 12 and
// random larger ones. Compared: the mask bytes (the cells the subdivision never writes keep the fill) and the RNG
// state. The masks one cell wide or high make the subdivision's third push grow the pending vector at size 0 or 1
// (VC6's max(size, 1): GOG 0x53eb6d, which the generator's requests did not meet).
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "difftest/rng_trace.h"
#include "h3/core/random.h"
#include "h3/rmg/generator.h"
#include "test.h"

namespace {
constexpr uint32_t kSrand = 0x617e4f, kRand = 0x617e5c;  // GOG CRT srand / rand
constexpr uint32_t kIslandMask = 0x53ed00;              // GOG generateRmgIslandMask(mask, width, height)
}  // namespace

TEST(Diff_RmgIslandMask) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    std::mt19937 r(0x53ed00);
    int cases = 0, bad = 0, narrow = 0;
    auto run = [&](int32_t width, int32_t height, uint32_t seed) {
        const size_t size = size_t(width) * size_t(height);
        const uint8_t fill = uint8_t(r());
        std::vector<uint8_t> theirs(size, fill), ours(size, fill);
        ref::CallCdecl<void>(kSrand, seed);
        h3::Random rng;
        rng.Seed(seed);
        const uint32_t fault = throwcatch::CallGuarded(
            [&] { ref::CallFast<void>(kIslandMask, theirs.data(), width, height); });
        h3::rmg::IslandMask(ours.data(), width, height, rng);
        ++cases;
        narrow += width == 1 || height == 1;
        const bool sameRng = rngtrace::SameRng(kRand, rng);
        if (fault != 0 || theirs != ours || !sameRng) {
            if (++bad <= 5)
                std::printf("  differs: %d x %d seed %u (fault %08x, mask %s, rng %s)\n", width, height, seed, fault,
                            theirs == ours ? "same" : "differs", sameRng ? "same" : "differs");
        }
    };
    for (int32_t w = 1; w <= 12; ++w)
        for (int32_t h = 1; h <= 12; ++h) run(w, h, r());
    for (int i = 0; i < test::Cases(400); ++i) {
        const int32_t w = int32_t(1 + r() % 48), h = int32_t(1 + r() % 48);
        run(r() % 4 == 0 ? 1 : w, r() % 4 == 0 ? 1 : h, r());
    }
    std::printf("  %d masks (%d one cell wide or high), %d differ\n", cases, narrow, bad);
    CHECK_EQ(bad, 0);
}
