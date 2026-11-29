// HD stand diff tests of SoD_SP's options: the image's function with HD Mod and SoD_SP loaded (SoD_SP's own option
// byte set to each state) against ours with the same h3::mod option.
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/game/hero_skills.h"
#include "h3/mod/options.h"
#include "test.h"

namespace {

constexpr ref::Addr kGiveResource = {0x4e3870, 0};  // thiscall hero::giveResource(resource, amount)
constexpr uint32_t kGame = 0x699538;                // game* g_game
constexpr uint32_t kCurrentPlayer = 0x69ccfc;       // playerData* g_currentPlayer
constexpr uint32_t kRemoteOn = 0x69959c;            // g_remoteOn (game::isMultiplayer 0x4ce950)
constexpr uint32_t kNetProtocol = 0x698a40;         // g_mpNetProtocol: 3 hot seat
constexpr uint32_t kPlayers = 0x20ad0, kPlayerSize = 0x168, kResources = 0x9c;
constexpr uint32_t kGameSize = 0x4e7c8;             // sizeof(game) (operator new in WinMain), with room to spare
constexpr int kHeroOwner = 0x22;

// SoD_SP 1.19.3.x keeps its [options] as bytes at its image +0x66688 + index (hd_sodsp_options.py).
constexpr uint32_t kSodSpOptions = 0x66688;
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
