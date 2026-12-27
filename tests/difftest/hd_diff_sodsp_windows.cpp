// SoD_SP's hooks in the creature window, the hero screen and the heroes' meeting on the HD stand (re/notes/hd_mod.md
// "SoD_SP's last functions"). The whole windows run in their diff tests' cases with the DLL's hooks kept in the image;
// a handler that only takes a click is called alone.
//   HdSodSp_ViewArmyWindow, HdSodSp_ViewArmyBattle  the ten hooks of TViewArmyWindow (0x5f3c43 .. 0x5f6be2);
//   HdSodSp_HeroLook      the hero screen as 0x10022990 opens it from a battle: nothing can be changed;
//   HdSodSp_HeroClicks    windowHandler's HiHook 0x4dd540;
//   HdSodSp_MeetingClicks swapManager::main's HiHook 0x5b0100;
//   HdSodSp_EventHero     heroView's HiHook 0x4e1a70: the hero of an open event.
#include <windows.h>

#include <functional>
#include <map>

#include "difftest/hd_options.h"
#include "difftest/hd_sodsp_combat.h"
#include "h3/mod/sodsp_event_hero.h"
#include "h3/ui/screens/hero_meeting.h"
#include "h3/ui/screens/hero_screen.h"

void ViewArmyBattleCases(const std::function<void(uint32_t activeStack)>& sodsp);  // diff_view_army_battle.cpp
void ViewArmyWindowCases(const std::function<void()>& sodsp);                      // diff_view_army.cpp
void HeroScreenCases(const std::function<void()>& viewOnly);                       // diff_hero_screen.cpp

namespace {
using namespace combat_stand;
constexpr uint32_t kDevelopment = 0x6666d, kCurrentPlayer = 0x69ccfc, kActiveStack = 0x132c8, kCombatManager = 0x699420;

const std::vector<uint32_t> kCreatureWindow = {0x5f3c43, 0x5f3d60, 0x5f3dd2, 0x5f439b, 0x5f4b05,
                                               0x5f4c99, 0x5f50f8, 0x5f522a, 0x5f5320, 0x5f6be2,
                                               0x5f3d9f, 0x5f3da4, 0x5f3df5, 0x5f3dfa};  // the last four: the moved cast button

struct WindowMode {
    hdopt::OwnMode mode;
    OptionState options;
    bool developmentWas = DllAt<uint8_t>(kDevelopment) != 0;
    // isMultiplayer answers alone: a real hot seat would also choose another local player, a network game would poll
    // DirectPlay.
    bool multiplayerNow = false;
    calltrap::Traps traps;
    WindowMode() { traps.Add(0x4ce950, 0, Conv::Callee, [this](const Call&) { return uint32_t(multiplayerNow); }); }
    std::mt19937 r{0x5f3d60};
    int development = 0, multiplayer = 0;
    void Next() {
        const bool dev = r() % 2, mp = r() % 4 == 0;
        DllAt<uint8_t>(kDevelopment) = dev;
        h3::mod::Current().sodsp.development = dev;
        multiplayerNow = mp;
        h3::mod::Multiplayer() = mp;
        development += dev, multiplayer += mp;
    }
    ~WindowMode() { DllAt<uint8_t>(kDevelopment) = developmentWas; }
};

// SoD_SP unprotects the code it changes with PAGE_EXECUTE_WRITECOPY, which the stand's private memory refuses (the DLL
// then leaves the change out): its import of VirtualProtect gets what the game's mapped image would give.
BOOL WINAPI ProtectAsMapped(void* at, SIZE_T size, DWORD protect, DWORD* old) {
    return VirtualProtect(at, size, protect == PAGE_EXECUTE_WRITECOPY ? PAGE_EXECUTE_READWRITE : protect, old);
}
class MappedImage {
public:
    MappedImage() { Set(Addr32(reinterpret_cast<void*>(&ProtectAsMapped))); }
    ~MappedImage() { Set(was_); }

private:
    void Set(uint32_t to) {
        DWORD old = 0;
        uint32_t& import = DllAt<uint32_t>(0x55028);
        VirtualProtect(&import, 4, PAGE_READWRITE, &old);
        import = to;
        VirtualProtect(&import, 4, old, &old);
    }
    uint32_t was_ = DllAt<uint32_t>(0x55028);
};
}  // namespace

TEST(HdSodSp_ViewArmyWindow) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    hd::OriginalWith original(kCreatureWindow);
    CHECK_EQ(original.Found(), int(kCreatureWindow.size()));
    WindowMode mode;
    ViewArmyWindowCases([&] { mode.Next(); });
    std::printf("HdSodSp_ViewArmyWindow: %d cases with Development, %d in multiplayer\n", mode.development, mode.multiplayer);
}

TEST(HdSodSp_ViewArmyBattle) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    hd::OriginalWith original(kCreatureWindow);
    WindowMode mode;
    ViewArmyBattleCases([&](uint32_t activeStack) {
        mode.Next();
        if (const uint32_t cm = Mem<uint32_t>(kCombatManager)) Mem<uint32_t>(cm + kActiveStack) = activeStack;
    });
    std::printf("HdSodSp_ViewArmyBattle: %d cases with Development, %d in multiplayer\n", mode.development, mode.multiplayer);
}

// 0x10022990 changes the hero screen's code, moves the current player's pointer by a byte and calls heroView: the
// screen's cases run in heroView's place.
TEST(HdSodSp_HeroLook) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    hd::OriginalWith original({});
    OptionState options;
    const MappedImage mapped;
    int players = 0, opened = 0;
    bool moved = false;
    std::vector<uint8_t> mouse(0x100, 0), hero(0x492, 0);
    const uint32_t mouseWas = Mem<uint32_t>(0x6992b0), playerWas = Mem<uint32_t>(kCurrentPlayer);
    Mem<uint32_t>(0x6992b0) = Addr32(mouse.data());
    Put32(mouse.data() + 0x4c, 3), Put32(mouse.data() + 0x50, 2);
    Put32(hero.data() + 0x1a, 77);
    std::vector<std::vector<int>> pointers;
    {
        calltrap::Traps traps;
        traps.Add(0x50cea0, 2, Conv::Callee, [&](const Call& c) { return pointers.push_back({c.I(0), c.I(1)}), 0u; });
        traps.Add(0x4e1a70, 2, Conv::Callee, [&](const Call& c) {
            ++opened;
            CHECK_EQ(int(c.ecx), 77);
            CHECK_EQ(int(c.edx) | c.I(0) | c.I(1), 0);
            moved = Mem<uint32_t>(kCurrentPlayer) == playerWas + 1;
            Mem<uint32_t>(0x6992b0) = mouseWas;
            HeroScreenCases([&] {
                ++Mem<uint32_t>(kCurrentPlayer);
                ++players;
            });
            Mem<uint32_t>(0x6992b0) = Addr32(mouse.data());
            Mem<uint32_t>(kCurrentPlayer) = playerWas + 1;
            return 0u;
        });
        reinterpret_cast<void(__fastcall*)(void*, void*)>(Dll() + 0x22990)(hero.data(), nullptr);
    }
    Mem<uint32_t>(0x6992b0) = mouseWas;
    CHECK(moved);
    CHECK_EQ(opened, 1);
    CHECK_EQ(Mem<uint32_t>(kCurrentPlayer), playerWas);
    Mem<uint32_t>(kCurrentPlayer) = playerWas;
    CHECK(pointers == (std::vector<std::vector<int>>{{0, 0}, {2, 3}}));  // the arrow, then the pointer that was there
    std::printf("HdSodSp_HeroLook: %d screens\n", players);
}

namespace {
// Heroes whose army slots hold every mix of a creature and a count.
void RandomArmies(std::mt19937& r, h3::game::HeroState& ours, uint8_t* theirs) {
    for (int k = 0; k < h3::game::kArmySlotCount; ++k) {
        ours.armyTypes[k] = r() % 3 == 0 ? -1 : int32_t(r() % 150) - (r() % 20 == 0 ? 140 : 0);
        ours.armyCounts[k] = r() % 2 ? int32_t(r() % 5) - 2 : int32_t(r());
        Put32(theirs + 0x91 + 4 * size_t(k), uint32_t(ours.armyTypes[k]));
        Put32(theirs + 0xad + 4 * size_t(k), uint32_t(ours.armyCounts[k]));
    }
}
h3::ui::Message RandomClick(std::mt19937& r, std::initializer_list<int> firsts) {
    h3::ui::Message m;
    m.id = r() % 8 ? h3::ui::kMsgWidget : int32_t(1 << r() % 10);
    m.codeX = r() % 8 ? int32_t(12 + r() % 3) : int32_t(r() % 32);
    m.codeY = *(firsts.begin() + r() % firsts.size()) + int32_t(r() % 9) - 1;
    static const int kHeld[] = {5, 5, 5, 1, 4, 0, 0x25, 0x205};
    m.qualifier = kHeld[r() % 8];
    return m;
}
}  // namespace

TEST(HdSodSp_HeroClicks) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    hd::OriginalWith original({});
    OptionState options;
    calltrap::Traps traps;
    int originals = 0, taken = 0, bad = 0;
    FakeHook hook(traps, traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++originals, 7u; }));
    std::vector<uint8_t> theirs(0x492, 0);
    h3::game::HeroState ours;
    constexpr uint32_t kShownHero = 0x698b70;
    const uint32_t was = Mem<uint32_t>(kShownHero);
    Mem<uint32_t>(kShownHero) = Addr32(theirs.data());
    std::mt19937 r(0x67f0);
    for (int c = 0; c < 4000; ++c) {
        RandomArmies(r, ours, theirs.data());
        options.SetMultiplayer(r() % 4 == 0);  // the DLL does not ask
        const h3::ui::Message m = RandomClick(r, {0x44});
        uistand::RefMessage rm = uistand::ToRef(m, 0);
        originals = 0;
        const int got = reinterpret_cast<int(__stdcall*)(void*, void*, void*)>(Dll() + 0x67f0)(&hook, nullptr, &rm);
        const bool mine = h3::ui::screens::SodSpEatsHeroClick(m, ours);
        bad += mine != (originals == 0) || got != (mine ? 0 : 7);
        taken += mine;
    }
    Mem<uint32_t>(kShownHero) = was;
    options.SetMultiplayer(false);
    std::printf("HdSodSp_HeroClicks: 4000 messages, %d taken, %d differ\n", taken, bad);
    CHECK(taken > 200);
    CHECK_EQ(bad, 0);
}

TEST(HdSodSp_MeetingClicks) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    hd::OriginalWith original({});
    OptionState options;
    calltrap::Traps traps;
    int originals = 0, taken = 0, bad = 0;
    FakeHook hook(traps, traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++originals, 7u; }));
    std::vector<uint8_t> manager(0x100, 0), theirs[2] = {std::vector<uint8_t>(0x492, 0), std::vector<uint8_t>(0x492, 0)};
    h3::game::HeroState ours[2];
    Put32(manager.data() + 0x40, Addr32(theirs[0].data())), Put32(manager.data() + 0x44, Addr32(theirs[1].data()));
    std::mt19937 r(0x71d0);
    for (int c = 0; c < 6000; ++c) {
        for (int side = 0; side < 2; ++side) RandomArmies(r, ours[side], theirs[side].data());
        options.SetMultiplayer(r() % 4 == 0);
        const h3::ui::Message m = RandomClick(r, {0xd, 0x14, 0x1ae, 0x1b8});
        uistand::RefMessage rm = uistand::ToRef(m, 0);
        originals = 0;
        const int got = reinterpret_cast<int(__stdcall*)(void*, void*, void*)>(Dll() + 0x71d0)(&hook, manager.data(), &rm);
        const bool mine = h3::ui::screens::SodSpEatsSwapClick(m, &ours[0], &ours[1]);
        bad += mine != (originals == 0) || got != (mine ? h3::ui::kConsume : 7);
        taken += mine;
    }
    options.SetMultiplayer(false);
    std::printf("HdSodSp_MeetingClicks: 6000 messages, %d taken, %d differ\n", taken, bad);
    CHECK(taken > 200);
    CHECK_EQ(bad, 0);
}

TEST(HdSodSp_EventHero) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    hd::OriginalWith original({});
    OptionState options;
    calltrap::Traps traps;
    std::vector<int> passed;
    // The hook as the DLL uses it here: its slot 0x30 gives the original, kept at 0x10069e08.
    void* const heroView = traps.Thunk(2, Conv::Callee, [&](const Call& c) {
        return passed = {int(c.ecx), int(c.edx), c.I(0), c.I(1)}, 7u;
    });
    void* const get = traps.Thunk(1, Conv::Callee, [&](const Call&) { return Addr32(heroView); });
    void* vtable[16] = {};
    vtable[0x2c / 4] = vtable[0x30 / 4] = get;
    void* hook[16] = {vtable};
    uint32_t& kept = DllAt<uint32_t>(0x69e08);
    const uint32_t keptWas = kept;
    kept = 0;
    int32_t& theirs = DllAt<int32_t>(hdopt::SodSpGameState::kEventBugHero);
    int32_t& ours = h3::mod::SodSpSessionState().eventBugHero;
    const int32_t theirsWas = theirs, oursWas = ours;
    std::vector<uint8_t> players(0x168 * 8, 0);
    const uint32_t playerWas = Mem<uint32_t>(kCurrentPlayer);
    h3::map::NewMapGame g;
    std::mt19937 r(0x3810);
    int changed = 0;
    for (int c = 0; c < 500; ++c) {
        const int p = int(r() % 8);
        for (int k = 0; k < 8; ++k) {
            g.players[size_t(k)].currentHero = int32_t(r() % 157) - 1;
            Put32(&players[size_t(k) * 0x168 + 4], uint32_t(g.players[size_t(k)].currentHero));
        }
        theirs = ours = r() % 2 ? -1 : int32_t(r() % 156);
        Mem<uint32_t>(kCurrentPlayer) = Addr32(&players[size_t(p) * 0x168]);
        const int before = g.players[size_t(p)].currentHero;
        const int args[4] = {int(r() % 156), int(r() % 2), int(r() % 2), int(r() % 2)};
        const int got = reinterpret_cast<int(__stdcall*)(void*, int, int, int, int)>(Dll() + 0x23810)(&hook, args[0], args[1],
                                                                                                     args[2], args[3]);
        h3::mod::SodSpEventHero(g, p);
        changed += g.players[size_t(p)].currentHero != before;
        CHECK_EQ(got, 7);
        CHECK(passed == (std::vector<int>{args[0], args[1], args[2], args[3]}));
        for (int k = 0; k < 8; ++k)
            CHECK_EQ(int32_t(U32At(&players[size_t(k) * 0x168 + 4])), g.players[size_t(k)].currentHero);
    }
    Mem<uint32_t>(kCurrentPlayer) = playerWas;
    theirs = theirsWas, ours = oursWas, kept = keptWas;
    CHECK(changed > 100);
}
