// HD.Af's repair of the map (HD_SOD 0x01002c00; h3/adv/hd_map_repair.h): HD's own function on the image's game against
// ours, from user maps after newMap whose heroes, towns, players and cells are then made to contradict each other.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "h3/adv/ai_hire.h"
#include "h3/adv/hd_map_repair.h"
#include "h3/adv/ownership.h"
#include "h3/mod/options.h"
#include "h3/res/gzip.h"
#include "test.h"

namespace {

using h3::game::HeroState;
using h3::game::TownState;
using h3::map::MapCell;
using h3::map::NewMapGame;

constexpr uintptr_t kHdRepair = 0x2c00;  // in HD_SOD.dll
constexpr uint32_t kImageLocalPos = 0x4ce6e0;  // game::getLocalPlayerGamePos
constexpr int32_t kHeroObject = 0x22, kTownObject = 0x62;

// One contradiction on ours. Which: the statistics' name.
class Breaker {
public:
    Breaker(NewMapGame& g, std::mt19937& r) : g_(g), r_(r) {}
    const char* Break() {
        HeroState& h = g_.heroes[Below(g_.heroes.size())];
        HeroState* placed = Placed();
        if (!placed) placed = &h;
        const size_t p = Below(8), q = Below(8);
        TownState* t = g_.towns.empty() ? nullptr : &g_.towns[Below(g_.towns.size())];
        switch (Below(24)) {
        case 0: g_.players[p].heroes[Below(8)] = int32_t(Below(156)); return "a hero of another in a list";
        case 1: g_.players[p].heroes[Below(8)] = placed->id; return "a placed hero in a list";
        case 2: g_.players[p].heroes[Below(8)] = -1; return "a hole in a list";
        case 3: g_.players[p].heroes = g_.players[q].heroes; return "a list of another player";
        case 4: g_.players[p].tavernHeroes[Below(2)] = placed->id; return "a placed hero in a tavern";
        case 5: placed->owner = int8_t(int(Below(9)) - 1); return "another owner of a placed hero";
        case 6: h.owner = int8_t(int(Below(9)) - 1); return "another owner of a hero";
        case 7: g_.isDead[p] = uint8_t(Below(2)); return "a player dead or not";
        case 8: placed->armyTypes[Below(7)] = -1; return "a stack without a type";
        case 9:
            h.secSkill[Below(28)] = int8_t(Below(4));
            return "a skill without a place";
        case 10:
            for (int k = 0; k < 3; ++k) {
                const size_t s = Below(28);
                h.secSkill[s] = int8_t(1 + Below(3));
                h.secSkillPosition[s] = int8_t(1 + Below(3));
            }
            h.secSkillCount = 3;
            return "skills on one place";
        case 11: placed->x = int16_t(Below(size_t(Size()))); return "a hero elsewhere";
        case 12: placed->isVisible ^= 1; return "a hero on the map or not";
        case 13: placed->objectTypeUnder = Below(2) ? kTownObject : kHeroObject; return "what lies under a hero";
        case 14: placed->objectBelowSetup = uint32_t(Below(60)); return "the number under a hero";
        case 15: if (t) t->garrisonHero = Some(placed->id); return "a town's garrison hero";
        case 16: if (t) t->visitingHero = Some(placed->id); return "a town's visitor";
        case 17: if (t) t->garrisonHero = t->visitingHero = placed->id; return "one hero twice in a town";
        case 18: if (t) t->garrisonTypes[Below(7)] = -1; return "a town's stack without a type";
        case 19:
            if (t) {  // a hero at a town
                placed->x = t->x, placed->y = t->y, placed->z = t->z;
                if (Below(2)) t->visitingHero = placed->id;
                if (Below(2)) placed->isVisible = 0, placed->owner = -1;
                if (Below(2))
                    for (int k = 0; k < 7; ++k) placed->armyTypes[k] = k ? -1 : 0, placed->armyCounts[k] = k ? 0 : 1;
                if (Below(2)) SetCell(CellOf(*t), kHeroObject, uint32_t(placed->id));
            }
            return "a hero at a town";
        case 20: if (t) SetCell(CellOf(*t), kTownObject, uint32_t(Below(g_.towns.size()))); return "a town cell's number";
        case 21: if (t) SetCell(CellOf(*t), int32_t(Below(100)), 0), CellOf(*t).flags &= uint16_t(~0x1000); return "a town cell's object";
        case 22: SetCell(AnyCell(), kHeroObject, uint32_t(Below(4) ? placed->id : h.id)); return "a cell with a hero elsewhere";
        default: if (t) SetCell(CellOf(*t), kHeroObject, uint32_t(placed->id)); return "a town cell with a hero";
        }
    }

private:
    size_t Below(size_t n) { return r_() % n; }
    int32_t Size() const { return g_.map.map.body.size; }
    int32_t Some(int32_t id) { return Below(4) ? id : int32_t(Below(156)); }
    HeroState* Placed() {
        std::vector<HeroState*> on;
        for (HeroState& h : g_.heroes)
            if (h.isVisible) on.push_back(&h);
        return on.empty() ? nullptr : on[Below(on.size())];
    }
    MapCell& AnyCell() { return g_.map.map.body.cells[Below(g_.map.map.body.cells.size())]; }
    MapCell& CellOf(const TownState& t) {
        return g_.map.map.body.cells[size_t((t.z * Size() + t.y) * Size() + t.x)];
    }
    static void SetCell(MapCell& c, int32_t type, uint32_t setup) { c.objectType = type, c.setup = setup; }

    NewMapGame& g_;
    std::mt19937& r_;
};

// The broken fields of ours into the image.
void WriteAll(uint8_t* g, const uint8_t* fm, const NewMapGame& game) {
    for (size_t i = 0; i < game.heroes.size(); ++i) nmtest::WriteHero(nmtest::HeroAt(g, int(i)), game.heroes[i]);
    for (size_t i = 0; i < game.towns.size(); ++i) nmtest::WriteTown(g, i, game.towns[i]);
    for (int p = 0; p < 8; ++p) {
        uint8_t* e = nmtest::PlayerAt(g, p);
        const h3::map::PlayerState& o = game.players[size_t(p)];
        e[1] = uint8_t(o.heroCount);
        std::memcpy(e + 8, o.heroes.data(), 32);
        std::memcpy(e + 0x28, o.tavernHeroes.data(), 8);
        g[0x1f636 + p] = game.isDead[size_t(p)];
    }
    constexpr size_t kCellSize = 0x26;
    uint8_t* cells = *reinterpret_cast<uint8_t* const*>(fm + 0xd0);
    for (size_t i = 0; i < game.map.map.body.cells.size(); ++i) {
        const MapCell& c = game.map.map.body.cells[i];
        uint8_t* e = cells + i * kCellSize;
        std::memcpy(e, &c.setup, 4);
        std::memcpy(e + 0xc, &c.flags, 2);
        std::memcpy(e + 0x1e, &c.objectType, 4);
    }
}

}  // namespace

TEST(HdAdv_MapRepair) {
    const auto hdsod = reinterpret_cast<uintptr_t>(GetModuleHandleA("HD_SOD.dll"));
    int32_t* replaying = hdopt::HdVariable("HD.Af.ReplayingTurn");
    int32_t* log = hdopt::HdVariable("HD.Func.LOG_WRITE");
    if (!hdsod || !replaying || !log) SKIP("HD_SOD.dll not loaded");
    struct Keep {
        int32_t *a, *b, va, vb;
        Keep(int32_t* x, int32_t* y) : a(x), b(y), va(*x), vb(*y) { *a = *b = 0; }
        ~Keep() { *a = va, *b = vb, h3::mod::Current() = h3::mod::Options{}, nmtest::g_ignoreDefRefs = false; }
    } keep(replaying, log);
    nmtest::g_ignoreDefRefs = true;
    // HD's guards of restoreCell / obscureCell are in force with the repair in the game.
    const std::vector<uint32_t> guards = {0x4d7950, 0x4d7840};
    hd::OriginalWith original(guards);
    CHECK_EQ(original.Found(), int(guards.size()));

    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(test::OriginalDir());
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* g = s.ls->g;
    NewMapGame game;
    std::mt19937 r(0xAF);
    int bad = 0, healthy = 0, healthyChanged = 0, broken = 0, refused = 0, recruits = 0;
    std::map<std::string, int> kinds, skipped;
    constexpr int kRounds = 12;
    for (size_t mi = 0; mi < maps.size() && bad < 10; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        h3::mod::Current() = {};
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan) {
            ++skipped["newMap"];
            continue;
        }
        if (const std::string d = run.Compare(true); !d.empty()) {
            ++skipped["newMap differs"];
            continue;
        }
        h3::mod::Current().hd.sodCellGuards = true;
        for (int round = 0; round < kRounds; ++round) {
            std::string what;
            if (round > 0)
                for (int k = 1 + int(r() % 6); k > 0; --k) {
                    const char* kind = Breaker(game, r).Break();
                    ++kinds[kind];
                    what += std::string(what.empty() ? "" : ", ") + kind;
                }
            WriteAll(g, s.ls->fm, game);
            const int32_t player = ref::CallThis<int32_t>(ref::Addr{kImageLocalPos, 0}, g);
            if (player < 0 || player > 7) break;
            *h3mtest::At<int32_t>(nmtest::nm::kCurrentPlayer) = player;
            *h3mtest::At<uint32_t>(nmtest::nm::kActivePlayer) = uint32_t(uintptr_t(nmtest::PlayerAt(g, player)));
            h3::adv::OwnershipContext oc;
            oc.tables = &s.tables;
            oc.localPlayer = player;
            h3::adv::TownBuyContext buy;
            buy.own = &oc;
            h3::adv::HireWorld hire;
            hire.buy = &buy;
            const NewMapGame before = game;
            const int ours = h3::adv::HdRepairMap(game, player, [&](int32_t p, int32_t slot) {
                ++recruits;
                return h3::adv::ReplaceRecruit(game, p, slot, hire);
            });
            if (ours != 0) {  // an id outside the arrays: HD reads what lies there
                ++refused;
                break;
            }
            if (throwcatch::CallGuarded([&] { reinterpret_cast<void(__cdecl*)()>(hdsod + kHdRepair)(); })) {
                ++bad;
                test::Fail(__FILE__, __LINE__, name + ": HD's repair faulted after " + what);
                break;
            }
            (round ? broken : healthy) += 1;
            if (!round) {
                bool changed = game.players[size_t(player)].tavernHeroes != before.players[size_t(player)].tavernHeroes;
                for (size_t i = 0; i < game.heroes.size(); ++i)
                    changed |= game.heroes[i].isVisible != before.heroes[i].isVisible;
                healthyChanged += changed;
            }
            if (const std::string d = run.Compare(false); !d.empty()) {
                ++bad;
                test::Fail(__FILE__, __LINE__, name + " round " + std::to_string(round) + " (" + what + "): " + d);
                break;
            }
        }
    }
    std::printf("  %d maps as newMap left them (%d with heroes or a tavern changed), %d broken games, %d refused, %d tavern "
                "heroes replaced\n", healthy, healthyChanged, broken, refused, recruits);
    for (const auto& e : kinds) std::printf("    %s: %d\n", e.first.c_str(), e.second);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK_EQ(bad, 0);
    CHECK(healthy > 0 && broken > 100 && recruits > 0);
}
