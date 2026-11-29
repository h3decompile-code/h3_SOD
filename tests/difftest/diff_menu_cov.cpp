// UI coverage of the main menu, the lobby and the campaign screens (re/notes/branch_coverage.md, "UI round 2"): direct
// diff tests of the functions the screen tests reach only at one value - the image's function and ours over every
// value the branches look at.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/ui/menu/lobby.h"
#include "test.h"

namespace {
using h3::ui::menu::VersionCompatible;
}  // namespace

// TSingleSelectionWindow::isVersionCompatible GOG 0x589d30 (a joining peer's version against the lobby's
// m_gameVersion, +0x1874): every pair of the versions its comparisons name (1.0 as the lower bound, the Complete group
// 1.4 / 3.2 / 4.0, the classic group 1.3 / 3.1), their neighbours, case and length variants and the empty string.
TEST(Diff_LobbyVersionCompatible) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    constexpr uint32_t kIsVersionCompatible = 0x589d30, kGameVersion = 0x1874;
    static const char* kVersions[] = {"",    "0",   "0.9", "1.0", "1.00", "1.1", "1.3",  "1.30", "1.4", "1.4a", "3.1",
                                      "3.2", "3.3", "4.0", "4.1", "4.0 ", "A",   "a",    "Z",    "z",   "1.",   "3",
                                      "4",   "9.9", "13",  "31",  "1.3\x01", " 4.0", "4.00", "40",  "AB",  "ab"};
    std::vector<uint8_t> window(0x2000, 0);
    int bad = 0, cases = 0, compatible = 0;
    for (const char* mine : kVersions)
        for (const char* other : kVersions) {
            std::memset(window.data() + kGameVersion, 0, 20);
            std::strncpy(reinterpret_cast<char*>(window.data() + kGameVersion), mine, 19);
            char peer[21] = {};
            std::strncpy(peer, other, 20);
            const bool ref = ref::CallThis<uint8_t>(kIsVersionCompatible, window.data(), peer) != 0;
            const bool ours = VersionCompatible(mine, peer);
            ++cases;
            compatible += ours;
            if (ref != ours && bad++ < 8)
                test::Fail(__FILE__, __LINE__, std::string("'") + mine + "' / '" + other + "': " + std::to_string(ref) +
                                                   " vs " + std::to_string(ours));
        }
    std::printf("  %d version pairs, %d compatible\n", cases, compatible);
    CHECK_EQ(bad, 0);
}
