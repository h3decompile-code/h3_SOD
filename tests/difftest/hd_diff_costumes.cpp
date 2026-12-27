// HD Mod's costumes (h3/game/hd_suits.h) against HD's own handlers of HD_SOD.dll on the HD stand:
//   HdExtras_Costumes       the sets remembered and put on by random heroes.
#include "difftest/hd_town_stand.h"
#include "h3/game/hd_suits.h"
#include "h3/game/hero_level.h"

namespace {

using h3::game::HeroArtifact;
using h3::game::HeroState;

constexpr uint32_t kHeroSize = 0x492;
constexpr uint32_t kRememberRva = 0xafc50, kWearRva = 0xafcd0, kSuitsRva = 0x119298;  // HD_SOD.dll

}  // namespace

TEST(HdExtras_Costumes) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    OursOnly o;
    if (!o.ok) SKIP("no game data");
    hd::OriginalWith original({});
    const h3::game::HeroTables& t = o.port->heroTables;
    calltrap::Traps traps;
    const auto onHero = [](uint32_t at, const auto& f) {
        uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(at));
        HeroState h = herotest::ReadHero(e);
        const uint32_t r = uint32_t(f(h));
        herotest::WriteHero(e, h);
        return r;
    };
    const auto artifact = [](uint32_t p) {
        const int32_t* v = reinterpret_cast<const int32_t*>(uintptr_t(p));
        return HeroArtifact{v[0], v[1]};
    };
    traps.Add(0x4e2c70, 2, Conv::Callee, [&](const Call& c) {
        const HeroArtifact a = artifact(c.A(0));
        return onHero(c.ecx, [&](HeroState& h) { return h3::game::EquipArtifact(h, a, c.I(1), t, o.world.HeroWorld()); });
    });
    traps.Add(0x4e3200, 2, Conv::Callee, [&](const Call& c) {
        const HeroArtifact a = artifact(c.A(0));
        return onHero(c.ecx, [&](HeroState& h) { return h3::game::AddToBackpack(h, a, c.I(1)) == 1; });
    });
    traps.Add(0x4e2e40, 1, Conv::Callee, [&](const Call& c) {
        return onHero(c.ecx, [&](HeroState& h) { return h3::game::RemoveArtifact(h, c.I(0), t); });
    });
    const std::vector<uint8_t> keep(HdSod() + kSuitsRva, HdSod() + kSuitsRva + 0x98 * 10);
    const auto remember = reinterpret_cast<void(__stdcall*)(int, void*)>(HdSod() + kRememberRva);
    const auto wear = reinterpret_cast<void(__stdcall*)(int, void*, int)>(HdSod() + kWearRva);
    std::mt19937 r(24122);
    int bad = 0, worn = 0, moved = 0;
    h3::game::HdSuitStore store;
    const int n = test::Cases(400);
    for (int it = 0; it < n && bad < 10; ++it) {
        store = {};
        for (int s = 0; s < 10; ++s)
            for (int k = 0; k < 19; ++k) {
                int32_t* v = reinterpret_cast<int32_t*>(HdSod() + kSuitsRva + s * 0x98 + k * 8);
                v[0] = -1, v[1] = 0;
            }
        HeroState h;
        h.id = 0;
        for (int k = int(r() % 40); k > 0; --k) {
            const int id = 7 + int(r() % 134);
            h3::game::GiveArtifact(h, {id, -1}, t, o.world.HeroWorld());
        }
        if (r() % 8 == 0)  // a full backpack
            for (int k = 0; k < 64; ++k) h3::game::AddToBackpack(h, {7 + int(r() % 134), -1});
        std::vector<uint8_t> e(kHeroSize + 0x20, 0);
        herotest::WriteHero(e.data(), h);
        std::string what;
        for (int turn = 0; turn < 10 && bad < 10; ++turn) {
            if (r() % 3 == 0) {
                const int s = int(r() % 9);
                remember(s, e.data()), store.Remember(s, h);
                what += " keep" + std::to_string(s);
            } else if (r() % 4 == 0) {  // the player takes something off or puts something on
                const int slot = int(r() % 13);
                if (h.bodyArtifacts[slot].id != -1) {
                    const HeroArtifact a = h.bodyArtifacts[slot];
                    h3::game::RemoveArtifact(h, slot, t), h3::game::AddToBackpack(h, a);
                    herotest::WriteHero(e.data(), h);
                }
            } else {
                const int s = int(r() % 10);
                const bool free = r() % 2;
                wear(s, e.data(), free), store.Wear(s, h, free, t, o.world.HeroWorld());
                what += (free ? " wear" : " over") + std::to_string(s);
                ++worn;
            }
            std::vector<uint8_t> x(kHeroSize, 0), y(kHeroSize, 0);
            h3::game::HeroToBytes(herotest::ReadHero(e.data()), x.data()), h3::game::HeroToBytes(h, y.data());
            for (size_t i = 0; i < x.size(); ++i)
                if (x[i] != y[i]) {
                    ++bad;
                    test::Fail(__FILE__, __LINE__,
                               "case " + std::to_string(it) + ":" + what + ", the hero's byte +" + std::to_string(i));
                    break;
                }
            moved += h.backpackCount > 0;
        }
    }
    std::memcpy(HdSod() + kSuitsRva, keep.data(), keep.size());
    std::printf("HdExtras_Costumes: %d heroes, %d sets put on\n", n, worn);
    CHECK_EQ(bad, 0);
    CHECK(worn > 0 && moved > 0);
}
