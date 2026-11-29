// computeAdvNetControl GOG 0x41a660 (h3/net ComputeAdvNetControl) against the image: a stand-in game object with random
// disabled flags and human / local players, g_remoteOn and g_netLocalGamePos random (0..7, now and then a seat out of
// the players: ours refuses), the result g_thisNetGotAdventureControl compared. Every branch of the two seat scans
// (a disabled current seat and its first living human; the last living human from two seats on) is reached.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/net/net_game.h"
#include "test.h"

namespace {
constexpr uint32_t kGame = 0x6994e8, kRemoteOn = 0x69954c, kNetLocalGamePos = 0x69cca8, kControl = 0x697788;  // GOG
constexpr uint32_t kDisabled = 0x1f636, kPlayers = 0x20ad0, kPlayerSize = 0x168, kComputeControl = 0x41a660;

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
}  // namespace

TEST(Diff_NetAdvControl) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG addresses");
    std::vector<uint8_t> game(kPlayers + 8 * kPlayerSize + 0x100, 0);
    const uint32_t savedGame = At<uint32_t>(kGame);
    const int32_t savedRemote = At<int32_t>(kRemoteOn), savedPos = At<int32_t>(kNetLocalGamePos);
    const int32_t savedControl = At<int32_t>(kControl);
    At<uint32_t>(kGame) = uint32_t(uintptr_t(game.data()));
    std::mt19937 r(0x41a660);
    int bad = 0, cases = 0, refused = 0, controls = 0, deadSeats = 0;
    for (int c = 0; c < test::Cases(4000) && bad < 8; ++c) {
        h3::net::NetGameState s;
        s.remoteOn = r() % 8 ? 1 : 0;
        s.netLocalGamePos = r() % 40 ? int32_t(r() % 8) : int32_t(r() % 3) - 1 + (r() % 2 ? 9 : 0);
        for (int p = 0; p < 8; ++p) {
            s.playerDisabled[size_t(p)] = int8_t(r() % 3 == 0);
            uint8_t* e = s.Player(p);
            e[h3::net::player_field::kIsHuman] = uint8_t(r() % 2);
            e[h3::net::player_field::kIsLocal] = uint8_t(r() % 2);
            game[kDisabled + size_t(p)] = uint8_t(s.playerDisabled[size_t(p)]);
            std::memcpy(game.data() + kPlayers + kPlayerSize * size_t(p), e, kPlayerSize);
        }
        s.thisNetGotAdventureControl = int32_t(r() % 3) - 1;
        At<int32_t>(kRemoteOn) = s.remoteOn;
        At<int32_t>(kNetLocalGamePos) = s.netLocalGamePos;
        At<int32_t>(kControl) = s.thisNetGotAdventureControl;
        ++cases;
        if (!h3::net::ComputeAdvNetControl(s)) {
            ++refused;  // a seat outside 0..7: the image reads the disabled flags with it (not run)
            continue;
        }
        if (s.remoteOn && s.playerDisabled[size_t(s.netLocalGamePos)]) ++deadSeats;
        ref::CallCdecl<void>(kComputeControl);
        controls += s.thisNetGotAdventureControl;
        if (At<int32_t>(kControl) != s.thisNetGotAdventureControl && bad++ < 8)
            test::Fail(__FILE__, __LINE__,
                       "case " + std::to_string(c) + ": control " + std::to_string(At<int32_t>(kControl)) + "/" +
                           std::to_string(s.thisNetGotAdventureControl));
    }
    At<uint32_t>(kGame) = savedGame;
    At<int32_t>(kRemoteOn) = savedRemote;
    At<int32_t>(kNetLocalGamePos) = savedPos;
    At<int32_t>(kControl) = savedControl;
    std::printf("  %d cases (%d with a disabled current seat), %d with control, %d refused\n", cases, deadSeats, controls,
                refused);
    CHECK_EQ(bad, 0);
}
