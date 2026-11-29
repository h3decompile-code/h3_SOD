// HD stand diff tests of SoD_SP's options: the image's function with HD Mod and SoD_SP loaded (SoD_SP's own option
// byte set to each state) against ours with the same h3::mod option.
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/hd_options.h"
#include "difftest/ref_image.h"
#include "h3/game/hero_skills.h"
#include "h3/mod/options.h"
#include "test.h"

namespace {

constexpr ref::Addr kGiveResource = {0x4e3870, 0};  // thiscall hero::giveResource(resource, amount)
constexpr ref::Addr kArmySwap = {0x44aa30, 0};      // thiscall armyGroup::swap(srcIndex, dest*, destIndex)
constexpr uint32_t kGame = 0x699538;                // game* g_game
constexpr uint32_t kCurrentPlayer = 0x69ccfc;       // playerData* g_currentPlayer
constexpr uint32_t kRemoteOn = 0x69959c;            // g_remoteOn (game::isMultiplayer 0x4ce950)
constexpr uint32_t kNetProtocol = 0x698a40;         // g_mpNetProtocol: 3 hot seat
constexpr uint32_t kPlayers = 0x20ad0, kPlayerSize = 0x168, kResources = 0x9c;
constexpr uint32_t kGameSize = 0x4e7c8;             // sizeof(game) (operator new in WinMain), with room to spare
constexpr int kHeroOwner = 0x22;

// SoD_SP 1.19.3.x keeps its [options] as bytes at its image +0x66688 + index (hd_sodsp_options.py).
constexpr uint32_t kSodSpOptions = 0x66688;
constexpr int kFixCreaturesOverflow = 4;
constexpr int kFixResourcesOverflow = 5;

template <class T>
T* At(uint32_t a) { return reinterpret_cast<T*>(uintptr_t(a)); }

uint8_t* SodSpOption(int index) {
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    return m ? reinterpret_cast<uint8_t*>(m) + kSodSpOptions + index : nullptr;
}

// Restores a dword of the image on scope exit.
struct Saved {
    uint32_t* p;
    uint32_t v;
    explicit Saved(uint32_t a) : p(At<uint32_t>(a)), v(*p) {}
    ~Saved() { *p = v; }
};

}  // namespace

// hero::giveResource with SoD_SP's FixResourcesOverflow off and on, single player and multiplayer (remote, hot seat).
TEST(HdSodSp_FixResourcesOverflow_GiveResource) {
    uint8_t* option = SodSpOption(kFixResourcesOverflow);
    if (!option) SKIP("SoD_SP.dll not loaded");
    const uint8_t savedOption = *option;
    Saved game(kGame), current(kCurrentPlayer), remote(kRemoteOn), protocol(kNetProtocol);
    std::vector<uint8_t> gameMem(kGameSize), heroMem(0x492);
    *At<uint32_t>(kGame) = uint32_t(uintptr_t(gameMem.data()));
    *At<uint32_t>(kCurrentPlayer) = 0;  // no current player: the resource bar is not redrawn
    h3::mod::Current().sodsp.loaded = true;
    std::mt19937 r(0x5D5F);
    const int cases = test::Cases(40000);
    int compared = 0, differ = 0, changedByOption = 0;
    for (int i = 0; i < cases && differ < 5; ++i) {
        const bool on = i % 2 != 0;
        const int mp = int(r() % 4);  // 0, 1: single player; 2: remote; 3: hot seat
        *option = on ? 1 : 0;
        h3::mod::Current().sodsp.fixResourcesOverflow = on;
        *At<uint32_t>(kRemoteOn) = mp == 2 ? 1 : 0;
        *At<uint32_t>(kNetProtocol) = mp == 3 ? 3 : 0;
        const int owner = int(r() % 8);
        heroMem[kHeroOwner] = uint8_t(owner);
        std::array<int32_t, 7> res;
        uint8_t* pr = gameMem.data() + kPlayers + kPlayerSize * owner + kResources;
        for (int k = 0; k < 7; ++k) {
            switch (r() % 4) {
            case 0: res[size_t(k)] = int32_t(r()); break;
            case 1: res[size_t(k)] = int32_t(0x7fffffff - r() % 5000); break;  // near the top: the overflow cases
            default: res[size_t(k)] = int32_t(r() % 100000);
            }
            std::memcpy(pr + 4 * k, &res[size_t(k)], 4);
        }
        const int resource = int(r() % 9) - 1;
        int32_t amount;
        switch (r() % 4) {
        case 0: amount = int32_t(r()); break;
        case 1: amount = int32_t(r() % 10000); break;
        case 2: amount = int32_t(0x7fffffff - r() % 3); break;
        default: amount = int32_t(r() % 20000) - 10000;
        }
        std::array<int32_t, 7> plain = res;
        {
            h3::mod::Current().sodsp.fixResourcesOverflow = false;
            h3::game::GiveResource(plain, resource, amount, mp >= 2);
            h3::mod::Current().sodsp.fixResourcesOverflow = on;
        }
        ref::CallThis<void>(kGiveResource, static_cast<void*>(heroMem.data()), resource, amount);
        h3::game::GiveResource(res, resource, amount, mp >= 2);
        ++compared;
        if (std::memcmp(pr, res.data(), sizeof res) != 0) {
            ++differ;
            int32_t theirs[7];
            std::memcpy(theirs, pr, sizeof theirs);
            std::printf("    case %d: option %d, multiplayer %d, resource %d, amount %d: theirs %d, ours %d\n", i, on,
                        mp, resource, amount, resource >= 0 && resource < 7 ? theirs[resource] : 0,
                        resource >= 0 && resource < 7 ? res[size_t(resource)] : 0);
        }
        if (plain != res) ++changedByOption;
    }
    *option = savedOption;
    h3::mod::Current() = h3::mod::Options{};
    std::printf("    %d cases, %d where the option changed the result\n", compared, changedByOption);
    CHECK(differ == 0);
    CHECK(changedByOption > 0);  // the option's state really reached both sides
}

// armyGroup::swap with SoD_SP's FixCreaturesOverflow off and on (its stub 0x1000f020 at 0x44aa4f) in single player:
// counts near 32767 and 65535 and random ones, the source and the destination one army or two. The stand's <HD+> = 1
// puts HD.TE's LoHook over SoD_SP's jump at the site (it moves the whole count whatever the option): SoD_SP's own jump
// is written back for the test (hdopt::InstallSodSpStubs). In multiplayer the stub jumps to HD.TE's hook:
// not modelled.
TEST(HdSodSp_FixCreaturesOverflow_Swap) {
    uint8_t* option = SodSpOption(kFixCreaturesOverflow);
    if (!option) SKIP("SoD_SP.dll not loaded");
    std::vector<hdopt::SavedSite> sites;
    const int stubs = hdopt::InstallSodSpStubs(hdopt::CreaturesOverflowStubs(), &sites);
    struct Restore {
        std::vector<hdopt::SavedSite>& s;
        ~Restore() { hdopt::RestoreStubs(s); }
    } restore{sites};
    std::printf("    SoD_SP's stubs written at %d of 4 sites\n", stubs);
    CHECK_EQ(stubs, 4);
    const uint8_t savedOption = *option;
    Saved remote(kRemoteOn), protocol(kNetProtocol);
    *At<uint32_t>(kRemoteOn) = 0;
    *At<uint32_t>(kNetProtocol) = 0;
    h3::mod::Current().sodsp.loaded = true;
    std::mt19937 r(0x44aa4f);
    auto count = [&]() -> int32_t {
        switch (r() % 6) {
        case 0: return int32_t(32760 + r() % 16);
        case 1: return int32_t(65528 + r() % 16);
        case 2: return int32_t(r());
        case 3: return -int32_t(r() % 70000);
        default: return int32_t(r() % 200000);
        }
    };
    const int cases = test::Cases(20000);
    int differ = 0, changedByOption = 0;
    for (int i = 0; i < cases && differ < 5; ++i) {
        const bool on = i % 2 != 0;
        *option = on ? 1 : 0;
        h3::mod::Current().sodsp.fixCreaturesOverflow = on;
        int32_t theirs[2][14], ours[2][14];  // armyGroup: types[7], counts[7]
        for (int a = 0; a < 2; ++a)
            for (int k = 0; k < 7; ++k) {
                theirs[a][k] = int32_t(r() % 5) - 1;
                theirs[a][7 + k] = count();
            }
        std::memcpy(ours, theirs, sizeof ours);
        const bool same = r() % 4 == 0;
        const int src = int(r() % 7), dest = int(r() % 7);
        int32_t* d = same ? theirs[0] : theirs[1];
        ref::CallThis<void>(kArmySwap, static_cast<void*>(theirs[0]), src, static_cast<void*>(d), dest);
        int32_t* od = same ? ours[0] : ours[1];
        int32_t plain[2][14];
        std::memcpy(plain, ours, sizeof plain);
        {
            h3::mod::Current().sodsp.fixCreaturesOverflow = false;
            int32_t* pd = same ? plain[0] : plain[1];
            h3::game::ArmyGroupSwap(plain[0], plain[0] + 7, src, pd, pd + 7, dest);
            h3::mod::Current().sodsp.fixCreaturesOverflow = on;
        }
        h3::game::ArmyGroupSwap(ours[0], ours[0] + 7, src, od, od + 7, dest);
        if (std::memcmp(theirs, ours, sizeof ours) != 0) {
            ++differ;
            std::printf("    case %d: option %d, %d -> %d%s: theirs %d / %d, ours %d / %d\n", i, on, src, dest,
                        same ? " (one army)" : "", theirs[0][7 + src], d[7 + dest], ours[0][7 + src], od[7 + dest]);
        }
        if (std::memcmp(plain, ours, sizeof ours) != 0) ++changedByOption;
    }
    *option = savedOption;
    h3::mod::Current() = h3::mod::Options{};
    std::printf("    %d cases, %d where the option changed the result\n", cases, changedByOption);
    CHECK(differ == 0);
    CHECK(changedByOption > 0);
}
