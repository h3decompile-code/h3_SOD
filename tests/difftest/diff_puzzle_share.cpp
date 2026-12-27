// DI-Q7-3: game::setupPuzzlePieces(player, countOnly) GOG 0x4baf00 (ENG 0x4babc0) - the share of the other obelisks'
// pieces, (p + 1) * p / 2 of the share p found, on the x87 stack - against SetupPuzzlePieces (h3/adv/puzzle.cpp) for
// every obelisk count byte (game+0x4e3e8, signed: 0x80..0xff only in a hacked save) and every number of obelisks the
// player visited (0..48: the flags at game+0x4e3e9 read by getNumObelisks through g_game), with and without the
// player's extra pieces (playerData +0x38). countOnly: the count alone, no board, no sRand.
#include <cstdio>
#include <cstring>
#include <vector>

#include "difftest/newmap_stand.h"
#include "h3/adv/puzzle.h"
#include "h3/core/random.h"
#include "h3/map/newmap.h"
#include "test.h"

namespace {
constexpr ref::Addr kSetupPuzzlePieces = {0x4babc0, 0};  // thiscall game::setupPuzzlePieces(player, countOnly)
constexpr uint32_t kObeliskCountAt = 0x4e3e8, kObeliskFlagsAt = 0x4e3e9, kExtraPiecesAt = 0x38;
}  // namespace

TEST(Diff_PuzzleShare) {
    std::vector<uint8_t> game(h3mtest::a::kGameSize, 0);
    nmtest::Saved<uint32_t> savedMain(h3mtest::a::kMain);
    const uint32_t gameAt = uint32_t(uintptr_t(game.data()));
    std::memcpy(h3mtest::At<void>(h3mtest::a::kMain), &gameAt, 4);
    h3::map::NewMapGame g;
    h3::adv::PuzzleWorld w;
    h3::Random rng;
    int cases = 0, bad = 0, hacked = 0;
    const int player = 3;
    for (int n = -128; n < 128; ++n) {
        for (int k = 0; k <= h3::adv::kPuzzlePieces; ++k) {
            for (const int extra : {0, 2}) {
                std::memset(game.data() + kObeliskFlagsAt, 0, h3::adv::kPuzzlePieces);
                w.obeliskVisits.fill(0);
                for (int i = 0; i < k; ++i) {
                    game[kObeliskFlagsAt + size_t(i)] = uint8_t(1u << player);
                    w.obeliskVisits[size_t(i)] = int8_t(1 << player);
                }
                game[kObeliskCountAt] = uint8_t(n);
                g.lists.obeliskCount = int8_t(n);
                game[nmtest::nm::kPlayers + nmtest::nm::kPlayerSize * uint32_t(player) + kExtraPiecesAt] = uint8_t(extra);
                w.extraPieces.fill(0);
                w.extraPieces[size_t(player)] = int8_t(extra);
                const int32_t theirs =
                    ref::CallThis<int32_t>(kSetupPuzzlePieces, static_cast<void*>(game.data()), player, 1);
                const std::optional<int32_t> ours = h3::adv::SetupPuzzlePieces(player, true, g, w, rng);
                ++cases;
                hacked += n < 0;
                if (!ours || *ours != theirs) {
                    if (bad++ < 8) {
                        char buf[160];
                        std::snprintf(buf, sizeof buf, "obelisks %d, visited %d, extra %d: image %d, ours %d", n, k,
                                      extra, theirs, ours ? *ours : -999);
                        test::Fail(__FILE__, __LINE__, buf);
                    }
                }
            }
        }
    }
    std::printf("  %d counts compared (%d with a hacked obelisk count), %d differ\n", cases, hacked, bad);
    CHECK(cases > 0);
    CHECK_EQ(bad, 0);
}
