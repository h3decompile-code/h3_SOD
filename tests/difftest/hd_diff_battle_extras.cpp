// HD Mod's save before each battle (h3/adv/battle_saver.h), its replay of a battle (h3/combat/hd_replay.h) against
// HD's own handlers of HD_SOD.dll on the HD stand:
//   HdExtras_BattleSaver    the walk's, the step's, the event's, Dimension Door's and the battle's handlers over random
//                           maps: when the game is saved into memory or to the disk and with which movement.
//   HdExtras_ReplayBattle   doCombat's handler around an "original" that changes every byte of the heroes, the armies
//                           and the gold: how many fights, on the screen or quick, and what is put back.
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hd_stand.h"
#include "difftest/hero_stand.h"
#include "h3/adv/battle_saver.h"
#include "h3/adv/pathfinder.h"
#include "h3/combat/auto_combat.h"
#include "h3/combat/hd_replay.h"
#include "h3/game/hero_level.h"
#include "test.h"

namespace {

using calltrap::Call;
using calltrap::Conv;
using h3::game::HeroArtifact;
using h3::game::HeroState;

// ENG addresses.
constexpr uint32_t kGame = 0x699538, kCurrentPlayer = 0x69ccfc, kAdvManager = 0x6992b8, kSearchArray = 0x6992d4;
constexpr uint32_t kHeroesAt = 0x21620, kHeroSize = 0x492, kGameSize = 0x60000;
constexpr uint32_t kPlayers = 0x20ad0, kPlayerSize = 0x168, kPlayerGold = 0xb4;
constexpr uint32_t kBoxes = 0x1fbc4, kGarrisons = 0x4e3ac, kTeams = 0x1f879;
constexpr size_t kHeaderTeams = 0x0d;  // CMapHeaderData's teams (ours, raw)
constexpr uint32_t kQuickCombat = 0x6987cc, kRemoteOn = 0x69959c, kProtocol = 0x698a40;
// HD_SOD.dll.
constexpr uint32_t kWalkRva = 0x88c60, kStepRva = 0x881e0, kEventRva = 0x88980, kDoorRva = 0x88af0, kCombatRva = 0x887e0;
constexpr uint32_t kFlushRva = 0x4e570, kSavedRva = 0x1189b8, kHeldRva = 0x1189bc, kToMemoryRva = 0x1189c0;
constexpr uint32_t kReplayRva = 0x89da0, kReplayStateRva = 0x119278, kCallerRva = 0x4e40;

uint8_t* HdSod() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }
uint32_t U(const void* p) { return uint32_t(uintptr_t(p)); }
template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
int32_t& HdAt(uint32_t rva) { return *reinterpret_cast<int32_t*>(HdSod() + rva); }
template <class T>
void Put(std::vector<uint8_t>& v, size_t at, T x) {
    std::memcpy(&v[at], &x, sizeof x);
}
int32_t* HdVar(const char* name) {
    using Get = int32_t*(__thiscall*)(void*, const char*);
    return reinterpret_cast<Get>(HdSod() + 0x4b30)(*reinterpret_cast<void**>(HdSod() + 0x1167c4), name);
}

struct KeepWords {
    std::vector<std::pair<int32_t*, int32_t>> saved;
    explicit KeepWords(std::initializer_list<int32_t*> l) {
        for (int32_t* p : l) saved.push_back({p, *p});
    }
    ~KeepWords() {
        for (auto& s : saved) *s.first = s.second;
    }
};

struct FakeHook {
    void** vtable = nullptr;
    std::vector<void*> slots;
    FakeHook(calltrap::Traps& traps, void* original) : slots(16, nullptr) {
        for (void*& s : slots) s = traps.Thunk(1, Conv::Callee, [](const Call&) { return 0u; });
        slots[0x2c / 4] = traps.Thunk(1, Conv::Callee, [original](const Call&) { return U(original); });
        vtable = slots.data();
    }
};

}  // namespace

TEST(HdExtras_BattleSaver) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    KeepWords keep{&At<int32_t>(kGame), &At<int32_t>(kCurrentPlayer), &At<int32_t>(kAdvManager),
                   &At<int32_t>(kSearchArray), &HdAt(kSavedRva), &HdAt(kHeldRva)};
    hd::OriginalWith original({});
    constexpr int kSide = 12;
    h3::map::NewMapGame g;
    g.heroes.resize(156);
    g.map.map.body.size = kSide;
    auto& cells = g.map.map.body.cells;
    cells.resize(kSide * kSide);
    auto& vision = g.map.map.body.tileVision;
    vision.assign(kSide * kSide * 2, 0);
    std::vector<uint8_t> game(kGameSize, 0), raw(cells.size() * 0x26, 0), boxes, garrisons, adv(0x400, 0), search(0x80, 0);
    int32_t player[2] = {}, other[2] = {};
    At<uint32_t>(kGame) = U(game.data());
    At<uint32_t>(kCurrentPlayer) = U(player);
    At<uint32_t>(kAdvManager) = U(adv.data());
    At<uint32_t>(kSearchArray) = U(search.data());
    int32_t localPlayer = 0;
    bool own = true;
    std::vector<std::string> hd, ours;
    calltrap::Traps traps;
    traps.Add(0x4ce670, 0, Conv::Callee, [&](const Call&) { return own ? U(player) : U(other); });
    traps.Add(0x4ce6e0, 0, Conv::Callee, [&](const Call&) { return uint32_t(localPlayer); });
    traps.Add(0x4086d0, 3, Conv::Callee, [&](const Call& c) {
        const bool inside = c.I(0) >= 0 && c.I(0) < kSide && c.I(1) >= 0 && c.I(1) < kSide && c.I(2) == 0;
        return U(&raw[size_t(inside ? c.I(1) * kSide + c.I(0) : 0) * 0x26]);
    });
    traps.Add(0x4f8040, 1, Conv::Callee, [&](const Call& c) {
        const size_t i = size_t(c.edx * kSide + c.ecx) * 2;
        return i + 1 < vision.size() ? uint32_t(vision[i] | vision[i + 1] << 8) : 0u;
    });
    traps.Add(0x44aa70, 0, Conv::Callee, [](const Call& c) {
        const int32_t* t = reinterpret_cast<const int32_t*>(uintptr_t(c.ecx));
        return uint32_t(std::count_if(t, t + 7, [](int32_t x) { return x != -1; }));
    });
    traps.Add(0x54d2b0, 0, Conv::Callee, [&](const Call& c) {
        const uint32_t* v = reinterpret_cast<const uint32_t*>(uintptr_t(c.ecx));
        return (v[2] - v[1]) / 4;
    });
    size_t heroAt = 0;
    traps.Add(0x4beb60, 5, Conv::Callee, [&](const Call& c) {
        int32_t movement;
        std::memcpy(&movement, &game[heroAt + 0x4d], 4);
        hd.push_back((HdAt(kToMemoryRva) ? "memory " : "disk ") +
                     std::string(reinterpret_cast<const char*>(uintptr_t(c.A(0)))) + " " + std::to_string(movement));
        return 0u;
    });
    DWORD old = 0;
    VirtualProtect(HdSod() + kFlushRva, 16, PAGE_EXECUTE_READWRITE, &old);
    traps.Add(U(HdSod() + kFlushRva), 0, Conv::Callee, [&](const Call&) { return hd.push_back("flush"), 0u; });
    FakeHook step(traps, traps.Thunk(7, Conv::Callee, [](const Call&) { return 0u; }));
    FakeHook event(traps, traps.Thunk(2, Conv::Callee, [](const Call&) { return 0u; }));
    FakeHook combat(traps, traps.Thunk(10, Conv::Callee, [](const Call&) { return 0u; }));

    std::mt19937 r(24120);
    int bad = 0, counts[5] = {}, memory = 0, disk = 0, flushed = 0;
    HeroState* h = nullptr;
    h3::adv::BattleSaver saver;
    h3::adv::BattleSaverWorld w;
    w.game = &g, w.mapWidth = w.mapHeight = kSide;
    w.saveToDisk = [&] { ours.push_back("disk BATTLE " + std::to_string(h->movement)); };
    w.saveToMemory = [&] { ours.push_back("memory BATTLE " + std::to_string(h->movement)); };
    w.writeToDisk = [&] { ours.push_back("flush"); };
    const int n = test::Cases(400);
    for (int it = 0; it < n && bad < 10; ++it) {
        // A map: guards, events and garrisons about a hero.
        boxes.assign(16 * 0xe4, 0), garrisons.assign(16 * 0x40, 0);
        auto& ob = g.map.map.objects;
        ob.blackBoxes.assign(16, {}), ob.garrisons.assign(16, {});
        for (int p = 0; p < 8; ++p) game[kTeams + p] = g.map.header.raw[kHeaderTeams + size_t(p)] = uint8_t(r() % 3);
        const auto army = [&](h3::map::Army& a) {
            if (r() % 3 != 0) a.types[r() % 7] = int32_t(r() % 100), a.counts[0] = 1;
        };
        for (size_t k = 0; k < 16; ++k) {
            ob.blackBoxes[k].treasure.hasGuards = uint8_t(r() % 3 != 0), army(ob.blackBoxes[k].treasure.guards);
            boxes[k * 0xe4 + 0x10] = ob.blackBoxes[k].treasure.hasGuards;
            std::memcpy(&boxes[k * 0xe4 + 0x14], ob.blackBoxes[k].treasure.guards.types, 28);
            ob.garrisons[k].owner = uint8_t(int(r() % 9) - 1), army(ob.garrisons[k].army);
            garrisons[k * 0x40] = ob.garrisons[k].owner;
            std::memcpy(&garrisons[k * 0x40 + 4], ob.garrisons[k].army.types, 28);
        }
        Put(game, kBoxes, U(boxes.data())), Put(game, kGarrisons, U(garrisons.data()));
        for (size_t k = 0; k < cells.size(); ++k) {
            h3::map::MapCell& c = cells[k];
            c.setup = r() % 16, c.objectType = r() % 4 == 0 ? 0x1a : r() % 4 == 0 ? 0x21 : int32_t(r() % 100);
            c.flags = uint16_t(r());
            std::memcpy(&raw[k * 0x26], &c.setup, 4), std::memcpy(&raw[k * 0x26 + 0xc], &c.flags, 2);
            std::memcpy(&raw[k * 0x26 + 0x1e], &c.objectType, 4);
            vision[k * 2 + 1] = uint8_t(r() % 6 == 0), vision[k * 2] = uint8_t(r());
        }
        localPlayer = int32_t(r() % 8);
        own = r() % 10 != 0;
        w.localPlayer = localPlayer, w.currentPlayer = own ? localPlayer : (localPlayer + 1) % 8;
        const int id = int(r() % 156);
        heroAt = kHeroesAt + size_t(id) * kHeroSize;
        h = &g.heroes[size_t(id)];
        h->id = id, g.players[size_t(w.currentPlayer)].currentHero = id, player[1] = other[1] = id;
        Put(game, heroAt + 0x1a, id);
        HdAt(kSavedRva) = saver.saved = false, HdAt(kHeldRva) = saver.inMemory = false;
        hd.clear(), ours.clear();
        std::string what;
        for (int turn = 0; turn < 12; ++turn) {
            h->x = int16_t(1 + r() % (kSide - 2)), h->y = int16_t(1 + r() % (kSide - 2)), h->z = 0;
            h->movement = int32_t(r() % 2000);
            Put(game, heroAt, h->x), Put(game, heroAt + 2, h->y), Put(game, heroAt + 4, h->z);
            Put(game, heroAt + 0x4d, h->movement);
            // The combat's hook reads the movement a step or an event stored: a step comes first.
            const int kind = turn == 0 ? 1 : int(r() % 5);
            ++counts[kind];
            what += " " + std::to_string(kind);
            if (kind == 0) {
                std::vector<uint32_t> way, at;
                std::vector<std::array<uint32_t, 8>> path(r() % 6);
                const bool flying = r() % 3 != 0;
                for (auto& p : path) {
                    way.push_back(h3::adv::MakePoint(int32_t(r() % kSide), int32_t(r() % kSide), 0));
                    p[0] = way.back(), p[1] = flying ? h3::adv::kCellFly : 0;
                    at.push_back(U(p.data()));
                }
                Put(search, 0x48 + 4, U(at.data())), Put(search, 0x48 + 8, U(at.data() + at.size()));
                reinterpret_cast<int(__stdcall*)(void*, void*)>(HdSod() + kWalkRva)(nullptr, nullptr);
                saver.WalkStarts(w, way, flying);
            } else if (kind == 1) {
                const int direction = int(r() % 8);
                reinterpret_cast<int(__stdcall*)(void*, void*, int, int, int, int, int, int, int)>(
                    HdSod() + kStepRva)(&step, adv.data(), direction, 0, 0, 0, 0, 0, 0);
                saver.Step(w, direction);
            } else if (kind == 2) {
                reinterpret_cast<void(__stdcall*)(void*, void*, int, int)>(HdSod() + kEventRva)(&event, adv.data(), 0, 0);
                saver.Event(w);
            } else if (kind == 3) {
                const uint32_t to = h3::adv::MakePoint(int32_t(r() % kSide), int32_t(r() % kSide), 0);
                std::vector<uint32_t> frame(16, to), context(16, U(&frame[8]));
                reinterpret_cast<int(__stdcall*)(void*, void*)>(HdSod() + kDoorRva)(nullptr, context.data());
                saver.DimensionDoor(w, to);
            } else {
                reinterpret_cast<int(__stdcall*)(void*, void*, int, int, int, int, int, int, int, int, int, int)>(
                    HdSod() + kCombatRva)(&combat, adv.data(), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
                saver.Combat(w);
            }
        }
        for (const std::string& s : hd) memory += s[0] == 'm', disk += s[0] == 'd', flushed += s[0] == 'f';
        if (hd != ours || (HdAt(kSavedRva) != 0) != saver.saved || (HdAt(kHeldRva) != 0) != saver.inMemory) {
            ++bad;
            std::string t = "case " + std::to_string(it) + ", hooks" + what + "\n    HD:";
            for (const std::string& s : hd) t += " [" + s + "]";
            t += "\n    ours:";
            for (const std::string& s : ours) t += " [" + s + "]";
            test::Fail(__FILE__, __LINE__, t);
        }
    }
    std::printf("HdExtras_BattleSaver: %d maps, hooks %d %d %d %d %d; %d saves to memory, %d to the disk, %d written\n", n,
                counts[0], counts[1], counts[2], counts[3], counts[4], memory, disk, flushed);
    CHECK_EQ(bad, 0);
    CHECK(memory > 0 && disk > 0 && flushed > 0);
}

TEST(HdExtras_ReplayBattle) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    int32_t* quickSetting = HdVar("HD.QuickCombat");
    KeepWords keep{&At<int32_t>(kGame), &At<int32_t>(kQuickCombat), &At<int32_t>(kRemoteOn), &At<int32_t>(kProtocol),
                   &HdAt(kReplayStateRva), quickSetting, HdVar("HD+.ReplayableQB")};
    *HdVar("HD+.ReplayableQB") = 1;
    hd::OriginalWith original({});
    std::vector<uint8_t> game(kGameSize, 0);
    At<uint32_t>(kGame) = U(game.data());
    std::mt19937 r(24121);
    std::array<uint8_t, 8> human{};
    int32_t localPlayer = 0;
    calltrap::Traps traps;
    // playerData::isHuman and isLocalHuman-like tests of the handler: the player's record.
    const auto humanOf = [&](const Call& c) {
        const uint32_t p = (c.ecx - U(game.data()) - kPlayers) / kPlayerSize;
        return p < 8 ? uint32_t(human[p]) : 0u;
    };
    traps.Add(0x4baa60, 0, Conv::Callee, humanOf);
    traps.Add(0x4baa40, 0, Conv::Callee, humanOf);
    traps.Add(0x4ce6e0, 0, Conv::Callee, [&](const Call&) { return uint32_t(localPlayer); });
    traps.Add(0x50c7b0, 0, Conv::Callee, [](const Call&) { return 0u; });
    std::vector<std::string> hd, ours;
    int answers = 0;
    std::vector<uint8_t> leftRec, rightRec;
    int32_t rightArmy[14] = {};
    uint32_t noise = 0;
    // The sides as a fight meets and leaves them: [the fight's number].
    struct Sides {
        HeroState left, right;
        std::array<int32_t, 14> army{};
        std::array<int32_t, 8> gold{};
    };
    std::vector<Sides> met, leftBehind;
    const auto read = [&](const Call& c) {
        Sides s;
        if (c.A(1)) s.left = herotest::ReadHero(reinterpret_cast<uint8_t*>(uintptr_t(c.A(1))));
        if (c.A(5)) s.right = herotest::ReadHero(reinterpret_cast<uint8_t*>(uintptr_t(c.A(5))));
        if (c.A(6)) std::memcpy(s.army.data(), reinterpret_cast<void*>(uintptr_t(c.A(6))), 56);
        for (int p = 0; p < 8; ++p) std::memcpy(&s.gold[size_t(p)], &game[kPlayers + p * kPlayerSize + kPlayerGold], 4);
        return s;
    };
    // The fight (the point, the left hero and army, the right player, the town, the right hero and army, ...): every byte
    // of the sides but the names and owners changes.
    void* fight = traps.Thunk(10, Conv::Callee, [&](const Call& c) {
        hd.push_back(std::string(At<int32_t>(kQuickCombat) ? "quick" : "screen") + " state " +
                     std::to_string(HdAt(kReplayStateRva)));
        met.push_back(read(c));
        std::mt19937 n(noise + uint32_t(hd.size()));
        for (uint32_t rec : {c.A(1), c.A(5)})
            if (rec) {
                uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(rec));
                HeroState h = herotest::ReadHero(p);
                h.experience += 100, h.level = 9, h.spellPoints = 1, h.movement = 3, h.maxMovement = 5;
                h.moraleBonus = 2, h.luckBonus = -2, h.waterwalkPower = 0x12345678, h.secSkillCount = 8;
                for (auto& a : h.bodyArtifacts) a = {int32_t(n() % 100), -1};
                for (auto& a : h.backpack) a = {int32_t(n() % 100), -1};
                h.backpackCount = 64;
                for (auto& x : h.blockedSlots) x = uint8_t(n());
                for (auto& x : h.secSkill) x = int8_t(n() % 4);
                for (auto& x : h.secSkillPosition) x = int8_t(n() % 9);
                for (auto& x : h.primarySkill) x = int8_t(n() % 50);
                for (auto& x : h.learnedSpells) x = uint8_t(n() % 2);
                for (auto& x : h.availableSpells) x = uint8_t(n() % 2);
                h.flags ^= 2, h.flyPower = 77;  // not put back
                herotest::WriteHero(p, h);
            }
        for (uint32_t a : {c.A(2), c.A(6)})
            if (a)
                for (int k = 0; k < 14; ++k) reinterpret_cast<int32_t*>(uintptr_t(a))[k] = int32_t(n() % 100);
        for (int p = 0; p < 8; ++p) Put(game, kPlayers + p * kPlayerSize + kPlayerGold, int32_t(n() % 100000));
        leftBehind.push_back(read(c));
        const int32_t state = HdAt(kReplayStateRva);
        if ((state == 1 || state == 4) && answers > 0) --answers, HdAt(kReplayStateRva) = 2;  // the window's Cancel
        return 0u;
    });
    FakeHook hook(traps, fight);
    // The hook's chain for the caller's address: none.
    DWORD old = 0;
    VirtualProtect(HdSod() + kCallerRva, 16, PAGE_EXECUTE_READWRITE, &old);
    traps.Add(U(HdSod() + kCallerRva), 1, Conv::Callee, [](const Call&) { return 0u; });
    int bad = 0, replays = 0, none = 0, forced = 0;
    const int n = test::Cases(1500);
    for (int it = 0; it < n && bad < 10; ++it) {
        for (uint8_t& b : human) b = uint8_t(r() % 3 == 0);
        localPlayer = int32_t(r() % 8);
        human[size_t(localPlayer)] = 1;
        const bool rightHero = r() % 2;
        const int leftOwner = r() % 3 ? localPlayer : int(r() % 8);
        int rightOwner = r() % 3 == 0 ? localPlayer : int(r() % 8);
        if (rightOwner == leftOwner) rightOwner = (leftOwner + 1) % 8;
        if (!human[size_t(leftOwner)] && !human[size_t(rightOwner)]) rightOwner = localPlayer;
        const int rightPlayer = rightHero || r() % 2 ? rightOwner : -1;
        if (rightPlayer < 0 && !human[size_t(leftOwner)]) continue;  // not a battle of a human
        const bool hotSeat = r() % 3 == 0, quick = r() % 2;
        h3::map::NewMapGame g;
        g.heroes.resize(2);
        HeroState &left = g.heroes[0], &right = g.heroes[1];
        for (HeroState* h : {&left, &right}) {
            h->id = int(h - &left), h->experience = int32_t(r() % 100000), h->level = int16_t(1 + r() % 20);
            h->movement = int32_t(r() % 2000), h->maxMovement = 2000, h->spellPoints = int16_t(r() % 300);
            h->waterwalkPower = int32_t(r()), h->backpackCount = 1, h->backpack[0] = {int32_t(r() % 100), -1};
            for (int k = 0; k < 7; ++k) h->armyTypes[k] = int32_t(r() % 100), h->armyCounts[k] = int32_t(1 + r() % 100);
            for (auto& x : h->primarySkill) x = int8_t(r() % 20);
            for (auto& x : h->learnedSpells) x = uint8_t(r() % 2);
        }
        left.owner = int8_t(leftOwner), right.owner = int8_t(rightOwner);
        std::fill(game.begin(), game.end(), uint8_t(0));
        Put(game, 0x1f698, int32_t(2));
        uint8_t *lp = &game[kHeroesAt], *rp = &game[kHeroesAt + kHeroSize];
        herotest::WriteHero(lp, left), herotest::WriteHero(rp, right);
        for (int p = 0; p < 8; ++p) {
            g.players[size_t(p)].resources[6] = int32_t(r() % 100000);
            Put(game, kPlayers + p * kPlayerSize + kPlayerGold, g.players[size_t(p)].resources[6]);
        }
        h3::combat::AiArmy army;
        for (size_t k = 0; k < 7; ++k) {
            army.types[k] = rightHero ? right.armyTypes[k] : int32_t(r() % 100);
            army.counts[k] = rightHero ? right.armyCounts[k] : int32_t(1 + r() % 50);
            rightArmy[k] = army.types[k], rightArmy[k + 7] = army.counts[k];
        }
        int32_t* theirArmy = rightHero ? reinterpret_cast<int32_t*>(rp + 0x91) : rightArmy;
        const int wanted = int(r() % 4);
        noise = r();
        At<int32_t>(kRemoteOn) = 0, At<int32_t>(kProtocol) = hotSeat ? 3 : 0, *quickSetting = quick;
        hd.clear(), ours.clear(), met.clear(), leftBehind.clear(), answers = wanted;
        const h3::combat::HdBattleSnapshot before(&left, rightHero ? &right : nullptr, army, g);
        reinterpret_cast<int(__stdcall*)(void*, void*, uint32_t, void*, void*, int, void*, void*, void*, int, int, int)>(
            HdSod() + kReplayRva)(&hook, nullptr, 0, lp, lp + 0x91, rightPlayer, nullptr, rightHero ? rp : nullptr,
                                  theirArmy, 5, 1, 0);
        // Ours: the rule, and the sides after the last restore (HD's last fight changes them again: compared through
        // one more restore-free fight's input below).
        h3::combat::HdQuickFinish sides;
        h3::combat::HdDoCombatInput in;
        in.leftHero = true, in.leftOwner = left.owner, in.rightHero = rightHero, in.rightOwner = right.owner;
        in.rightPlayer = rightPlayer, in.localPlayer = localPlayer, in.human = human;
        h3::combat::HdReplaySides(in, sides);
        bool isQuick = quick;
        if (h3::combat::HdHumansFightOnScreen(sides)) isQuick = false, forced += quick;
        const h3::combat::HdReplayRule rule = h3::combat::HdReplayFor(sides, hotSeat, isQuick);
        int left_ = wanted;
        bool offered = rule.offered;
        int state = rule.offered ? 1 : 0;
        for (;;) {
            ours.push_back(std::string(isQuick ? "quick" : "screen") + " state " + std::to_string(state));
            if (!offered || left_ == 0) break;
            --left_, isQuick = false, offered = rule.repeats, state = rule.repeats ? 4 : 3;
        }
        replays += ours.size() > 1, none += !rule.offered;
        std::string d;
        if (hd != ours) d = " the fights";
        if (!d.empty()) {
            ++bad;
            std::string t = "case " + std::to_string(it) + ":" + d + " (owners " + std::to_string(leftOwner) + " " +
                            std::to_string(rightOwner) + " player " + std::to_string(rightPlayer) + " local " +
                            std::to_string(localPlayer) + " hot seat " + std::to_string(hotSeat) + ") HD";
            for (auto& s : hd) t += " [" + s + "]";
            t += " ours";
            for (auto& s : ours) t += " [" + s + "]";
            test::Fail(__FILE__, __LINE__, t);
        }
        // What the next fight meets: HD's restore and ours of what the fight before it left.
        for (size_t k = 1; k < met.size() && bad < 10; ++k) {
            Sides s = leftBehind[k - 1];
            h3::combat::AiArmy a;
            for (size_t i = 0; i < 7; ++i) a.types[i] = s.army[i], a.counts[i] = s.army[i + 7];
            for (size_t p = 0; p < 8; ++p) g.players[p].resources[6] = s.gold[p];
            before.Restore(&s.left, rightHero ? &s.right : nullptr, a, g);
            const auto bytes = [](const HeroState& h) {
                std::vector<uint8_t> b(kHeroSize, 0);
                h3::game::HeroToBytes(h, b.data());
                return b;
            };
            std::string diff;
            const auto compare = [&](const char* side, const HeroState& theirs, const HeroState& mine) {
                const std::vector<uint8_t> x = bytes(theirs), y = bytes(mine);
                for (size_t i = 0; i < x.size(); ++i)
                    if (x[i] != y[i]) {
                        diff += std::string(" ") + side + " +" + std::to_string(i);
                        break;
                    }
            };
            compare("left hero", met[k].left, s.left);
            if (rightHero) compare("right hero", met[k].right, s.right);
            for (size_t i = 0; i < 7; ++i)
                if (met[k].army[i] != a.types[i] || met[k].army[i + 7] != a.counts[i]) diff += " army " + std::to_string(i);
            for (int owner : {leftOwner, rightHero ? rightOwner : leftOwner})
                if (met[k].gold[size_t(owner)] != g.players[size_t(owner)].resources[6]) diff += " gold " + std::to_string(owner);
            if (!diff.empty()) ++bad, test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " restore:" + diff);
        }
    }
    std::printf("HdExtras_ReplayBattle: %d battles, %d replayed, %d without the button, %d forced on the screen\n", n,
                replays, none, forced);
    CHECK_EQ(bad, 0);
    CHECK(replays > 0 && none > 0 && forced > 0);
}
