// Diff tests of the town's game logic as the human player uses it (h3/town/*): on the test maps game::newMap runs on
// both sides (newmap_stand.h) and, when both hold the same game, rounds follow with a random player (ai_turn_stand.h:
// resources, recruits, garrisons, buildings, the local player); the action under test runs on both sides — the
// image's function with its screen calls patched to recorders or no-op thunks — and its results and the whole game
// must match.
#include <numeric>
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai_artifact_stand.h"
#include "difftest/ai_turn_stand.h"
#include "difftest/hd_plus_watch.h"
#include "difftest/newmap_stand.h"
#include "difftest/throw_catch.h"
#include "h3/mod/hdplus.h"
#include "h3/game/hero_level.h"
#include "h3/mod/options.h"
#include "h3/town/hd_qam.h"
#include "h3/town/market.h"
#include "h3/town/recruit.h"
#include "h3/town/town_rules.h"
#include "h3/town/strips.h"
#include "h3/town/town_services.h"
#include "h3/town/transformer.h"
#include "h3/town/upgrade.h"
#include "test.h"

// The i-th cell of a sampled walk over a grid of factors: a golden-ratio stride prime to the grid, so that a run of
// consecutive i meets every factor's values and their pairs (a stride near a multiple of a factor's product does not:
// 7919 is -1 modulo 720 and 7920 = 9 x 44 x 20).
static int GoldenCell(int64_t i, int grid) {
    int m = int(grid * 0.6180339887);
    while (std::gcd(m, grid) != 1) ++m;
    return int(i * m % grid);
}

using namespace h3::map;
using h3::game::TownState;
using h3mtest::At;

using namespace aiturn;

namespace {

constexpr ref::Addr kCanEverBuild = {0x5c1260, 0};    // thiscall town::canEverBuild(b) -> bool
constexpr ref::Addr kCostList = {0x5c1580, 0};        // thiscall town::getBuildCost(b, types*, amounts*) -> short
constexpr ref::Addr kUpgradedDwelling = {0x5c18a0, 0};  // static town::upgradedDwellingID(id): id in ecx
constexpr ref::Addr kDestroyCapitol = {0x5bf060, 0};  // thiscall town::destroyExtraCapitol()
constexpr ref::Addr kUpdateShipyard = {0x5bf610, 0};  // thiscall town::updateShipyard()
constexpr ref::Addr kSetupCastle = {0x460d70, 0};     // thiscall townManager::setupCastle(heroWindow*, isReset)
constexpr ref::Addr kWatchPlayer = {0x6977dc, 0};     // the watched player: whose purse HD+ counts (0x46133e)
constexpr ref::Addr kBroadcast = {0x5ff3a0, 0};       // thiscall heroWindow::broadcastMessage(message&)
constexpr ref::Addr kBuildOrder = {0x694ec0, 0};      // g_castleBuildOrder: u8[18]
constexpr ref::Addr kHallSlots = {0x66cf98, 0};       // g_townSpecStructScreen: u8[9][18]
constexpr ref::Addr kHallCounts = {0x66d03c, 0};      // g_numOfTownSpecStrScreen: u8[9]
constexpr uint32_t kTutorial = 0x1f69d;
constexpr uint32_t kImageCells = 0x1fc40;

// heroWindow::broadcastMessage's messages: codeX (+4), codeY (+8), extra (+0x18).
struct Msg {
    int32_t codeX, codeY, extra;
};
std::vector<Msg> g_messages;
void __fastcall RecordBroadcast(void*, void*, const uint8_t* m) {
    g_messages.push_back({h3mtest::I32At(m + 4), h3mtest::I32At(m + 8), h3mtest::I32At(m + 0x18)});
}

// A window's widget (and any object with virtual calls of one argument): every slot of its vtable a no-op `ret 4`.
void __fastcall NoOp1(void*, void*, int) {}
void __fastcall NoOp2(void*, void*, int, int) {}
void __fastcall NoOp3(void*, void*, int, int, int) {}
struct FakeWidget {
    std::array<const void*, 64> vtable;
    std::vector<uint8_t> object;
    FakeWidget() : object(0x400, 0) {
        vtable.fill(reinterpret_cast<const void*>(&NoOp1));
        nmtest::Put32(object.data(), uint32_t(uintptr_t(vtable.data())));
    }
    uint8_t* p() { return object.data(); }
};

// A message (+0 id, +4 codeX, +8 codeY, +0xc qualifier, +0x18 extra).
std::array<uint32_t, 12> Message(uint32_t id, uint32_t codeX, uint32_t codeY) {
    std::array<uint32_t, 12> m{};
    m[0] = id;
    m[1] = codeX;
    m[2] = codeY;
    return m;
}

int g_dialogs = 0;
void __fastcall CountDialog(const char*, int, int, int, int, int, int, int, int, int, int, int) { ++g_dialogs; }
void __fastcall NoBroadcast(void*, void*, void*) {}

// g_townCommand (GOG 0x6a5d84: the town screen's formats, char*[]): the stand does not load the town texts, so the
// sprintf calls of the town screen get "%s" for the test's duration.
constexpr ref::Addr kTownCommand = {0x6a5dec, 0};
struct FakeTownTexts {
    std::array<uint32_t, 40> saved{};
    FakeTownTexts() {
        static const char kFormat[] = "%s";
        for (size_t k = 0; k < saved.size(); ++k) {
            saved[k] = At<uint32_t>(kTownCommand)[k];
            At<uint32_t>(kTownCommand)[k] = uint32_t(uintptr_t(kFormat));
        }
    }
    ~FakeTownTexts() {
        for (size_t k = 0; k < saved.size(); ++k) At<uint32_t>(kTownCommand)[k] = saved[k];
    }
};

uint8_t* ImageCell(uint8_t* g, const MapBody& b, int32_t x, int32_t y, int32_t z) {
    return const_cast<uint8_t*>(h3mtest::Ptr(g + kImageCells)) + ((int64_t(z) * b.size + y) * b.size + x) * 0x26;
}

}  // namespace

// canEverBuild and getBuildCost(types, amounts) of every building, upgradedDwellingID, the hall page (setupCastle:
// the slots, masks and each slot's state and frame), destroyExtraCapitol with two capitols of a player and
// updateShipyard with random boat cells.
TEST(Diff_TownRules) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    for (int t = 0; t < 9; ++t) {
        int count = 0;
        std::array<uint8_t, 18> slots{};
        for (int i = 0; i < 18; ++i) slots[size_t(i)] = At<uint8_t>(kHallSlots)[t * 18 + i];
        count = At<uint8_t>(kHallCounts)[t];
        // The port's tables against the image's: a town with nothing built shows the bare slots.
        TownState bare;
        bare.type = uint8_t(t);
        bare.owner = 0;
        bare.built = bare.builtIncluded = 0;
        bare.builtThisTurn = 1;
        NewMapGame empty;
        const std::optional<h3::town::HallView> v =
            h3::town::SetupHall(bare, empty, 0, s.townConsts, s.db.buildingCosts);
        CHECK(v.has_value());
        if (!v) continue;
        CHECK_EQ(v->count, count);
        for (int i = 0; i < count; ++i) CHECK_EQ(int(v->order[size_t(i)]), int(slots[size_t(i)]));
    }
    nmtest::Session session(s);
    Patches patches;
    // The six calls at +0x50, +0x690, +0x741, +0x81b, +0x854, +0x8a8.
    const uint32_t bounds[] = {0, 0x60, 0x700, 0x800, 0x840, 0x880, 0x91c};
    for (int k = 0; k < 6; ++k)
        patches.Add(kSetupCastle, kBroadcast, bounds[k], bounds[k + 1], reinterpret_cast<const void*>(&RecordBroadcast));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, everBuild = 0, costLists = 0, halls = 0, capitols = 0, capitolsLost = 0, nullLists = 0, nullCells = 0, shipyards = 0,
        boatsBuilt = 0, refused = 0, garrisonHeroes = 0;
    std::array<int, 5> states{};
    std::map<std::string, int> skipped;
    for (int id = 0; id < 64; ++id)
        CHECK_EQ(ref::CallFast<int32_t>(kUpgradedDwelling, id, 0), h3::town::UpgradedDwellingId(id));
    ForEachMap(s, session, game, 4441, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        nmtest::CallPatch defPatch(kConvertObject, kDefLoad, 0, 0x43a, reinterpret_cast<const void*>(&FakeDefLoad));
        if (!defPatch.Ok()) return "the DEF patch";
        g_fakeDefMap = s.ls->fm;
        g_fakeDefs.clear();
        const int rounds = test::Full() ? 6 : 3;
        for (int round = 0; round < rounds; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            rd.RandomBuildings(r);
            game.tutorial = r() % 6 == 0;
            g[kTutorial] = uint8_t(game.tutorial);
            for (size_t i = 0; i < game.towns.size(); ++i) {  // boat cells now and then off the map's water
                TownState& t = game.towns[i];
                if (r() % 5 == 0) t.boatX = uint8_t(r() % 3 == 0 ? 0xff : r() % uint32_t(game.map.map.body.size));
                nmtest::WriteTown(g, i, t);
            }
            for (size_t i = 0; i < game.towns.size(); ++i) {
                const TownState& t = game.towns[i];
                uint8_t* it = ImageTown(g, i);
                for (int b = 0; b < h3::game::kBuildingCount; ++b) {
                    const std::optional<bool> ever = h3::town::CanEverBuild(t, b, game, s.townConsts);
                    if (!ever) {
                        ++refused;
                    } else {
                        const bool theirs = ref::CallThis<uint8_t>(kCanEverBuild, static_cast<void*>(it), b) != 0;
                        ++everBuild;
                        if (theirs != *ever)
                            return "town " + std::to_string(i) + " canEverBuild(" + std::to_string(b) + ")";
                    }
                    const std::optional<h3::town::CostList> list =
                        h3::town::BuildCostList(t, b, s.db.buildingCosts, &s.townConsts);
                    if (!list) continue;
                    std::array<int32_t, 7> types{}, amounts{};
                    types.fill(-7);
                    amounts.fill(-7);
                    const int16_t count = ref::CallThis<int16_t>(kCostList, static_cast<void*>(it), b,
                                                                 static_cast<void*>(types.data()),
                                                                 static_cast<void*>(amounts.data()));
                    ++costLists;
                    bool same = count == list->count && amounts == list->amounts;
                    for (int k = 0; k < count && same; ++k) same = types[size_t(k)] == list->types[size_t(k)];
                    if (!same) return "town " + std::to_string(i) + " getBuildCost(" + std::to_string(b) + ")";
                }
                if (t.owner < 0 || t.owner >= 8) continue;
                const std::optional<h3::town::HallView> ours =
                    h3::town::SetupHall(t, game, h3::mod::ShownPlayer(rd.local, *At<int32_t>(kWatchPlayer)), s.townConsts, s.db.buildingCosts);
                if (!ours) {
                    ++skipped["setupCastle not reproduced"];
                    continue;
                }
                std::vector<uint8_t> manager(0x400, 0);
                nmtest::Put32(manager.data() + 0x38, uint32_t(uintptr_t(it)));
                nmtest::Put32(manager.data() + 0x1a0, 0x11111111);
                nmtest::Put32(manager.data() + 0x1a8, 0x22222222);
                uint8_t window[0x40] = {};
                g_messages.clear();
                if (!Guarded([&] {
                        ref::CallThis<void>(kSetupCastle, static_cast<void*>(manager.data()), static_cast<void*>(window), 0);
                    }))
                    return "setupCastle faulted in the image";
                ++halls;
                uint64_t canBuy = 0, canBuild = 0;
                std::memcpy(&canBuy, manager.data() + 0x1a0, 8);
                std::memcpy(&canBuild, manager.data() + 0x1a8, 8);
                if (canBuy != ours->canBuy || canBuild != ours->canBuild)
                    return "town " + std::to_string(i) + " setupCastle's masks";
                for (int k = 0; k < ours->count; ++k)
                    if (At<uint8_t>(kBuildOrder)[k] != ours->order[size_t(k)])
                        return "town " + std::to_string(i) + " setupCastle's slot " + std::to_string(k);
                for (int k = 0; k < ours->count; ++k) {
                    int state = -1, frame = -1;
                    for (const Msg& m : g_messages) {
                        if (m.codeY == 0x320 + k && m.codeX == 4) state = m.extra;
                        if (m.codeY == 0x190 + k && m.codeX == 4) frame = m.extra;
                    }
                    ++states[size_t(ours->state[size_t(k)] + 1)];
                    if (state != ours->state[size_t(k)] || frame != ours->frame[size_t(k)])
                        return "town " + std::to_string(i) + " setupCastle's slot " + std::to_string(k) + " state " +
                               std::to_string(state) + "/" + std::to_string(ours->state[size_t(k)]) + " frame " +
                               std::to_string(frame) + "/" + std::to_string(ours->frame[size_t(k)]);
                }
            }
            // Two capitols of a player: destroyExtraCapitol of one of them.
            {
                const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
                if (pt.count >= 2 || (pt.count == 1 && r() % 2)) {
                    const int32_t a = pt.towns[r() % uint32_t(pt.count)], b = pt.towns[r() % uint32_t(pt.count)];
                    for (const int32_t k : {a, b}) {
                        TownState& t = game.towns[size_t(k)];
                        t.built |= h3::game::BuildingBit(13);
                        t.builtIncluded |= h3::game::BuildingBit(13);
                        nmtest::WriteTown(g, size_t(k), t);
                    }
                    const h3::map::RandomObjectsContext objects = h3::adv::PlayObjectsContext(game, run.ctx);
                    // One round in four (its own stream): a hacked save's -1 first in the owner's town list. The
                    // original's getTown(-1) is NULL and it reads the town's buildings from it: the image must fault,
                    // ours must refuse; then the list is put back.
                    std::mt19937 rn(uint32_t(round * 7919 + maps0 * 31 + rd.p));
                    if (rn() % 4 == 0 && game.towns[size_t(a)].number != 0xFF) {
                        PlayerTowns& own = game.playerTowns[size_t(game.towns[size_t(a)].owner)];
                        uint8_t* e = nmtest::PlayerAt(g, game.towns[size_t(a)].owner);
                        const int8_t keep = own.towns[0];
                        const uint8_t keepImage = e[0x40];
                        own.towns[0] = -1;
                        e[0x40] = 0xFF;
                        const int ours = h3::town::DestroyExtraCapitol(game, a, &objects);
                        const uint32_t fault = throwcatch::CallGuarded(
                            [&] { ref::CallThis<void>(kDestroyCapitol, static_cast<void*>(ImageTown(g, size_t(a)))); });
                        own.towns[0] = keep;
                        e[0x40] = keepImage;
                        if (ours != h3::map::kNotReproduced) return "destroyExtraCapitol with -1 in the town list: ours runs";
                        if (!fault) return "destroyExtraCapitol with -1 in the town list: the image runs";
                        ++nullLists;
                    }
                    // One round in five with two capitols (its own stream): the town's own entrance cell carries -1 as
                    // its data (a hacked save). game::convertObject (RefreshMapItemAppearance) takes getTown(-1),
                    // NULL, and reads its buildings: the image must fault, ours must refuse; both games are then
                    // partly changed, so the map ends here.
                    const TownState& ta = game.towns[size_t(a)];
                    MapBody& tb = game.map.map.body;
                    const int64_t ci = (int64_t(ta.z) * tb.size + ta.y) * tb.size + ta.x;
                    if (a != b && rn() % 5 == 0 && ci >= 0 && size_t(ci) < tb.cells.size() &&
                        tb.cells[size_t(ci)].objectType == 98) {
                        MapCell& cell = tb.cells[size_t(ci)];
                        cell.setup = 0xffffffffu;
                        uint8_t* ic = const_cast<uint8_t*>(h3mtest::Ptr(s.ls->fm + 0xd0)) + size_t(ci) * 0x26;
                        std::memcpy(ic, &cell.setup, 4);
                        const int ours = h3::town::DestroyExtraCapitol(game, a, &objects);
                        const uint32_t fault = throwcatch::CallGuarded(
                            [&] { ref::CallThis<void>(kDestroyCapitol, static_cast<void*>(ImageTown(g, size_t(a)))); });
                        if (ours != h3::map::kNotReproduced) return "destroyExtraCapitol over a town cell -1: ours runs";
                        if (!fault) return "destroyExtraCapitol over a town cell -1: the image runs";
                        ++nullCells;
                        return "-a town cell -1 (convertObject's crash case; the map ends)";
                    }
                    if (h3::town::DestroyExtraCapitol(game, a, &objects) != 0) return "-destroyExtraCapitol not reproduced";
                    if (!Guarded([&] { ref::CallThis<void>(kDestroyCapitol, static_cast<void*>(ImageTown(g, size_t(a)))); }))
                        return "destroyExtraCapitol faulted in the image";
                    ++capitols;
                    capitolsLost += !(game.towns[size_t(a)].built & h3::game::BuildingBit(13));
                    const std::string d = run.Compare(false);
                    if (!d.empty()) return "destroyExtraCapitol of town " + std::to_string(a) + ": " + d;
                }
            }
            // updateShipyard of the towns with a boat cell: the shipyard, the boat building and the cell at random.
            for (size_t i = 0; i < game.towns.size(); ++i) {
                TownState& t = game.towns[i];
                if (t.boatX == 0xff || r() % 2) continue;
                MapBody& body = game.map.map.body;
                if (t.boatX >= body.size || t.boatY >= body.size) continue;
                if (r() % 3) t.built |= h3::game::BuildingBit(6);
                if (r() % 2) t.built |= h3::game::BuildingBit(20);
                else t.built &= ~h3::game::BuildingBit(20);
                if (r() % 3 == 0) t.builtIncluded |= h3::game::BuildingBit(20);
                t.builtIncluded |= t.built;
                nmtest::WriteTown(g, i, t);
                MapCell& c = body.cells[size_t((int64_t(t.z & 0xf) * body.size + t.boatY) * body.size + t.boatX)];
                uint8_t* ic = ImageCell(g, body, t.boatX, t.boatY, t.z & 0xf);
                if (r() % 2) {
                    c.flags = uint16_t(r() % 2 ? c.flags | 0x1000 : c.flags & ~0x1000);
                    c.objectType = r() % 2 ? 8 : r() % 2 ? 34 : int32_t(r() % 100);
                    std::memcpy(ic + 0xc, &c.flags, 2);
                    std::memcpy(ic + 0x1e, &c.objectType, 4);
                }
                if (h3::town::UpdateShipyard(game, int32_t(i), s.townConsts, s.db.creatures) != 0)
                    return "-updateShipyard not reproduced";
                if (!Guarded([&] { ref::CallThis<void>(kUpdateShipyard, static_cast<void*>(ImageTown(g, i))); }))
                    return "updateShipyard faulted in the image";
                ++shipyards;
                boatsBuilt += (t.built & h3::game::BuildingBit(20)) != 0;
            }
            const std::string d = run.Compare(false);
            if (!d.empty()) return "round " + std::to_string(round) + " after updateShipyard: " + d;
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d canEverBuild, %d getBuildCost lists (%d refused), %d hall pages (states "
                "-1/0/1/2: %d/%d/%d/%d), %d destroyExtraCapitol (%d lost it, %d with -1 in the list), %d updateShipyard (%d with the boat)\n",
                maps0, everBuild, costLists, refused, halls, states[0], states[1], states[2], states[3], capitols,
                capitolsLost, nullLists, shipyards, boatsBuilt);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(halls > 100 && everBuild > 1000 && capitolsLost > 5 && shipyards > 10);
    CHECK_EQ(bad, 0);
}

namespace {

constexpr ref::Addr kRecruitCtor = {0x551960, 0};    // thiscall recruitUnit::recruitUnit(town*, dwelling, inMain)
constexpr ref::Addr kRecruitUpdate = {0x5507a0, 0};  // thiscall recruitUnit::update(newMonster, slot)
constexpr ref::Addr kRecruitMain = {0x550d40, 0};    // thiscall recruitUnit::main(message&) -> int
constexpr ref::Addr kRecruitWindow = {0x69d638, 0};  // TRecruitWindow* g_recruitWindow
constexpr ref::Addr kTimers = {0x6989e8, 0};         // g_timers[0]: the recruit dialog's animation
constexpr ref::Addr kRemoteOn = {0x69959c, 0};       // the network game flag
constexpr ref::Addr kSystemPalette = {0x6aad18, 0};  // g_systemPalette: the widgets' colours

// Our dialog's fields against the image's recruitUnit (the stock pointers as offsets into their town's record).
std::string CompareRecruit(const uint8_t* e, const h3::town::RecruitUnit& u, const uint8_t* imageTown,
                           const TownState& ours) {
    auto ptr = [&](uint32_t image, const int16_t* p) {
        if (!p) return image == 0;
        const int64_t theirs = int64_t(image) - int64_t(uintptr_t(imageTown));
        if (p == &ours.portalCount) return theirs == 0x40;
        return theirs == 0x16 + 2 * int64_t(p - ours.recruits);
    };
    if (h3mtest::I32At(e + 0x48) != u.source) return "source";
    if (e[0x4c] != u.viewOnly) return "viewOnly";
    if (h3mtest::I32At(e + 0x50) != u.monsterType) return "monsterType";
    if (!ptr(h3mtest::U32At(e + 0x54), u.numAvail)) return "numAvail";
    if (h3mtest::I32At(e + 0x58) != u.selected) return "selected";
    for (int k = 0; k < 4; ++k) {
        if (h3mtest::I32At(e + 0x5c + 4 * k) != u.monTypes[size_t(k)]) return "monTypes";
        if (!ptr(h3mtest::U32At(e + 0x6c + 4 * k), u.available[size_t(k)])) return "available";
    }
    if (h3mtest::I32At(e + 0x84) != u.goldPerTroop) return "goldPerTroop";
    if (h3mtest::I32At(e + 0x88) != u.altResource) return "altResource";
    if (h3mtest::I32At(e + 0x8c) != u.resourcesPerTroop) return "resourcesPerTroop";
    if (h3mtest::I32At(e + 0xac) != u.maxAvail) return "maxAvail";
    if (h3mtest::I32At(e + 0xb0) != u.totalGold) return "totalGold";
    if (h3mtest::I32At(e + 0xb4) != u.totalResources) return "totalResources";
    if (h3mtest::I32At(e + 0xb8) != u.numberToBuy) return "numberToBuy";
    return {};
}

constexpr ref::Addr kDoPortal = {0x5d2d50, 0};       // thiscall townManager::doPortalOfSummoning()
constexpr ref::Addr kDoDialog = {0x4b0770, 0};       // thiscall executive::doDialog(manager*)

// The portal's dialog in the image: doDialog runs the same steps as the test (update, the slider, accept) on the
// image's recruitUnit and keeps its fields after the slider and after accepting.
struct PortalSteps {
    int32_t quantity = 0;
    std::array<std::vector<uint8_t>, 2> snapshots;
    int result = 0;
    bool ran = false;
};
PortalSteps g_portal;
// The image's recruitUnit is 0xc0 bytes (its last field, the opener's tag, at +0xbc): the snapshots copy that much into
// 0x100-byte buffers (the rest 0xcd, as the constructor case's buffer). Copying 0x100 read past the image's heap block
// and faulted when the block ended a committed region (a crash that depended on the tests before, cov24).
constexpr size_t kRecruitUnitSize = 0xc0;
void Snapshot(std::vector<uint8_t>& out, const uint8_t* unit) {
    out.assign(0x100, 0xcd);
    std::memcpy(out.data(), unit, kRecruitUnitSize);
}
void __fastcall PortalDialog(void*, void*, uint8_t* unit) {
    g_portal.ran = true;
    for (uint32_t off : {0xacu, 0xb0u, 0xb4u, 0xb8u}) nmtest::Put32(unit + off, 0);
    ref::CallThis<void>(kRecruitUpdate, static_cast<void*>(unit), 1, -1);
    nmtest::Put32(unit + 0xb8, uint32_t(g_portal.quantity));
    ref::CallThis<void>(kRecruitUpdate, static_cast<void*>(unit), 0, -1);
    Snapshot(g_portal.snapshots[0], unit);
    std::array<uint32_t, 12> m = Message(0x200, 0xd, 0x7802);
    g_portal.result = ref::CallThis<int>(kRecruitMain, static_cast<void*>(unit), static_cast<void*>(m.data()));
    Snapshot(g_portal.snapshots[1], unit);
}

}  // namespace

// The recruit dialog of a town's dwelling (recruitUnit): the constructor, the creature choice of an upgraded dwelling,
// the slider or the maximum button, and accepting, on random dwellings, stocks, garrisons (now and then a garrison
// hero, now and then full) and resources of the current player.
TEST(Diff_TownRecruit) {
    namespace hdqam = h3::town::hdqam;
    const bool autoSet = h3::mod::Current().hd.recruitAutoSet;
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    Patches patches;
    patches.Entry(kBroadcast, reinterpret_cast<const void*>(&NoBroadcast));
    patches.Entry(kNormalDialog, reinterpret_cast<const void*>(&CountDialog));
    patches.Entry(kDoDialog, reinterpret_cast<const void*>(&PortalDialog));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    FakeTownTexts texts;  // the portal's "no creature" message
    FakeWidget townManager;
    nmtest::Saved<uint32_t> savedWindow{kRecruitWindow};
    nmtest::Saved<uint32_t> savedTimer{kTimers};
    nmtest::Saved<uint32_t> savedPalette{kSystemPalette};
    FakeWidget widget, window, palette;
    *At<uint32_t>(kSystemPalette) = uint32_t(uintptr_t(palette.p()));
    for (uint32_t off : {0x50u, 0x54u, 0x58u}) nmtest::Put32(window.p() + off, uint32_t(uintptr_t(widget.p())));
    window.vtable[0x14 / 4] = reinterpret_cast<const void*>(&NoOp3);  // drawWindow(update, from, to)
    *At<uint32_t>(kRecruitWindow) = uint32_t(uintptr_t(window.p()));
    CHECK_EQ(*At<uint32_t>(kRemoteOn), 0u);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, dialogs = 0, accepted = 0, bought = 0, refusedByDialog = 0, notReproduced = 0,
        garrisonHeroes = 0, baseFromUpgraded = 0, portals = 0, portalsRolled = 0, portalsEmpty = 0, pastTable = 0;
    std::map<std::string, int> skipped;
    // Creature types past the table (151..181) whose row (the exe's bytes after akCreatureTypeTraits) has a gold
    // cost (and not a war machine): the portal offers one now and then (cov25: recruitUnit::update's getArmyName "" arm; a zero gold cost
    // would divide by zero in both).
    std::vector<int32_t> pastTableTypes;
    for (int32_t type = 151; type <= 181; ++type) {
        // Not a war machine (attributes bit 0x40): the portal's dialog has no hero (the original reads NULL).
        const std::optional<int32_t> gold = h3::game::CreatureRowI32(s.tables, type, 0x38);
        const std::optional<int32_t> flags = h3::game::CreatureRowI32(s.tables, type, 0x10);
        if (gold && *gold != 0 && flags && !(*flags & 0x40)) pastTableTypes.push_back(type);
    }
    ForEachMap(s, session, game, 5113, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        const int rounds = test::Full() ? 12 : 5;
        for (int round = 0; round < rounds; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            if (r() % 3) {
                rd.local = rd.p;
                *At<int32_t>(nmtest::nm::kCurrentPlayer) = rd.p;
            }
            SetCurrent(g, rd.p);
            PlayerState& ps = game.players[size_t(rd.p)];
            for (int k = 0; k < 7; ++k) {  // now and then poor in one resource
                if (r() % 5 == 0) ps.resources[size_t(k)] = int32_t(r() % 8);
                nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x9c + 4 * k, uint32_t(ps.resources[size_t(k)]));
            }
            const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
            if (pt.count <= 0) continue;
            const int32_t town = pt.towns[r() % uint32_t(pt.count)];
            TownState& t = game.towns[size_t(town)];
            const int32_t dwelling = int32_t(r() % 14);
            if (r() % 4 == 0 && t.garrisonHero < 0) {  // a full garrison now and then
                for (int k = 0; k < 7; ++k)
                    if (t.garrisonTypes[k] == -1) {
                        t.garrisonTypes[k] = SomeCreature(av.stats, r);
                        t.garrisonCounts[k] = int32_t(1 + r() % 9);
                    }
                nmtest::WriteTown(g, size_t(town), t);
            }
            h3::town::RecruitWorld w;
            w.game = &game;
            w.creatures = &s.db.creatures;
            w.tables = &s.tables;
            w.localPlayer = rd.local;
            w.currentPlayer = rd.p;
            if (h3::mod::Current().hd.plus) {  // HD+ counts with the watched player's resources
                static std::mt19937 watched(0x55097e);
                w.watchPlayer = watched() % 2 ? int32_t(watched() % 8) : rd.p;
                *At<int32_t>(ref::Addr{0x6977dc, 0}) = w.watchPlayer;
                hdopt::HdPlusWatch();
            }
            std::optional<h3::town::RecruitUnit> u = h3::town::TownRecruit(w, town, dwelling, 1);
            if (!u) {
                ++notReproduced;
                continue;
            }
            std::vector<uint8_t> e(0x100, 0xcd);
            uint8_t* it = ImageTown(g, size_t(town));
            if (!Guarded([&] {
                    ref::CallThis<void>(kRecruitCtor, static_cast<void*>(e.data()), static_cast<void*>(it), dwelling, 1);
                }))
                return "the recruit dialog's constructor faulted in the image";
            *At<uint32_t>(kTimers) = 0x7fffffff;  // no animation frame in main
            // numberToBuy, maxAvail and the totals are set by open(): both start from 0.
            for (uint32_t off : {0xacu, 0xb0u, 0xb4u, 0xb8u}) nmtest::Put32(e.data() + off, 0);
            const std::string at = "town " + std::to_string(town) + " dwelling " + std::to_string(dwelling);
            std::string d = CompareRecruit(e.data(), *u, it, t);
            if (!d.empty()) return at + " constructor: " + d;
            ++dialogs;
            if (h3::town::Update(*u, w, -1) != 0) {
                ++notReproduced;
                continue;
            }
            if (!Guarded([&] { ref::CallThis<void>(kRecruitUpdate, static_cast<void*>(e.data()), 1, -1); }))
                return at + " update faulted in the image";
            d = CompareRecruit(e.data(), *u, it, t);
            if (!d.empty()) return at + " update: " + d;
            int theirs = 0;
            auto send = [&](uint32_t codeX, uint32_t codeY) {
                std::array<uint32_t, 12> m = Message(0x200, codeX, codeY);
                return Guarded([&] {
                    theirs = ref::CallThis<int>(kRecruitMain, static_cast<void*>(e.data()), static_cast<void*>(m.data()));
                });
            };
            if (dwelling >= 7 && r() % 2) {  // the base creature of an upgraded dwelling
                const int32_t before = u->numberToBuy;
                const bool other = u->selected != 1;
                if (h3::town::Select(*u, w, 1) != 0) return "-select not reproduced";
                // HD.UI.RecruitDlg.AutoSet's hook on recruitUnit::main (ours: RecruitManager::Main): the amount stays.
                if (autoSet && other &&
                    h3::town::Quantity(*u, w, hdqam::RecruitClamp(hdqam::RecruitKeepOnSwitch(before), u->maxAvail)) != 0)
                    return "-select's amount not reproduced";
                if (!send(0xc, 0x21b)) return at + " select faulted in the image";
                d = CompareRecruit(e.data(), *u, it, t);
                if (!d.empty()) return at + " select: " + d;
                ++baseFromUpgraded;
            }
            if (r() % 3 == 0) {
                const int32_t toggled = hdqam::RecruitMaxToggle(u->numberToBuy, u->maxAvail);
                if (h3::town::Maximum(*u, w) != 0) return "-maximum not reproduced";
                if (autoSet && h3::town::Quantity(*u, w, hdqam::RecruitClamp(toggled, u->maxAvail)) != 0)
                    return "-maximum's amount not reproduced";
                if (!send(0xd, 0x214)) return at + " maximum faulted in the image";
            } else {
                const int32_t n = r() % 5 == 0 ? 0 : int32_t(r() % uint32_t(u->maxAvail + 2));
                if (h3::town::Quantity(*u, w, n) != 0) return "-quantity not reproduced";
                nmtest::Put32(e.data() + 0xb8, uint32_t(n));
                if (!Guarded([&] { ref::CallThis<void>(kRecruitUpdate, static_cast<void*>(e.data()), 0, -1); }))
                    return at + " quantity faulted in the image";
            }
            d = CompareRecruit(e.data(), *u, it, t);
            if (!d.empty()) return at + " quantity: " + d;
            const int dialogsBefore = g_dialogs;
            const int32_t toBuy = u->numberToBuy;
            const std::optional<h3::town::AcceptResult> res = h3::town::Accept(*u, w);
            if (!res) return "-accept not reproduced";
            if (!send(0xd, 0x7802)) return at + " accept faulted in the image";
            ++accepted;
            const bool imageRefused = g_dialogs != dialogsBefore;
            refusedByDialog += imageRefused;
            if (imageRefused != (*res == h3::town::AcceptResult::Refused)) return at + " accept: the refusal";
            if ((theirs == 2) != (*res == h3::town::AcceptResult::Closed))
                return at + " accept: closed " + std::to_string(theirs);
            if (*res == h3::town::AcceptResult::Closed) bought += toBuy > 0;
            d = CompareRecruit(e.data(), *u, it, t);
            if (!d.empty()) return at + " accept: " + d;
            d = run.Compare(false);
            if (!d.empty()) return at + " accept: " + d;
            // The Portal of Summoning of the same town (now and then without a creature yet: rolled from the map's
            // dwellings of the owner).
            if (r() % 2) {
                if (r() % 3 == 0) {
                    t.portalCreature = -1;
                } else if (r() % 2) {
                    t.portalCreature = SomeCreature(av.stats, r);
                    t.portalCount = int16_t(r() % 30);
                }
                // Own stream (no draw): every fourth portal with a creature offers a type past the table.
                if (t.portalCreature != -1 && portals % 4 == 3 && !pastTableTypes.empty()) {
                    t.portalCreature = pastTableTypes[size_t(portals / 4) % pastTableTypes.size()];
                    ++pastTable;
                }
                nmtest::WriteTown(g, size_t(town), t);
                rd.Seed(r);
                w.rng = &game.rng;
                const bool rolled = t.portalCreature == -1;
                bool none = false;
                std::optional<h3::town::RecruitUnit> pu = h3::town::PortalRecruit(w, town, none);
                if (pu) h3::town::HdPlusTownPortal(*pu, w, town);
                if (!pu && !none) return "-the portal not reproduced";
                g_portal = PortalSteps{};
                if (pu) {
                    if (h3::town::Update(*pu, w, -1) != 0) return "-the portal's update";
                    g_portal.quantity = r() % 3 == 0 ? pu->maxAvail : int32_t(r() % uint32_t(pu->maxAvail + 2));
                }
                nmtest::Put32(townManager.p() + 0x38, uint32_t(uintptr_t(it)));
                const int dialogsBefore2 = g_dialogs;
                if (!Guarded([&] { ref::CallThis<void>(kDoPortal, static_cast<void*>(townManager.p())); }))
                    return at + " doPortalOfSummoning faulted in the image";
                ++portals;
                portalsRolled += rolled;
                if (!pu) {
                    ++portalsEmpty;
                    if (g_portal.ran || g_dialogs == dialogsBefore2) return "the portal without a creature";
                } else {
                    if (!g_portal.ran) return "the portal's dialog";
                    if (h3::town::Quantity(*pu, w, g_portal.quantity) != 0) return "-the portal's quantity";
                    d = CompareRecruit(g_portal.snapshots[0].data(), *pu, it, t);
                    if (!d.empty()) return at + " the portal's quantity: " + d;
                    const std::optional<h3::town::AcceptResult> pr = h3::town::Accept(*pu, w);
                    if (!pr) return "-the portal's accept";
                    if ((g_portal.result == 2) != (*pr == h3::town::AcceptResult::Closed)) return "the portal's accept";
                    d = CompareRecruit(g_portal.snapshots[1].data(), *pu, it, t);
                    if (!d.empty()) return at + " the portal's accept: " + d;
                }
                d = run.Compare(false);
                if (!d.empty()) return at + " the portal: " + d;
            }
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d dialogs (%d not reproduced), %d accepted (%d bought, %d refused by a "
                "message), %d base creatures from an upgraded dwelling, %d garrison heroes; %d portals (%d rolled, "
                "%d without a creature, %d past the table)\n",
                maps0, dialogs, notReproduced, accepted, bought, refusedByDialog, baseFromUpgraded, garrisonHeroes,
                portals, portalsRolled, portalsEmpty, pastTable);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(accepted > 100 && bought > 30 && refusedByDialog > 3 && baseFromUpgraded > 10 && portals > 50 && pastTable > 3);
    CHECK_EQ(bad, 0);
}

// TH-G2 (the recruit part): the dwelling's dialog over a grid - dwelling 0..13 x stock {0, 1, 5, 32760} x count {0,
// 1, the maximum button (max affordable), maxAvail, maxAvail + 1} x the garrison {room, full without the creature,
// full with it in slot 3} x the gold {plenty, one troop's, none} = 2520 cases (every fourth sampled, one stream),
// each accepted and compared as Diff_TownRecruit does (the dialog's fields, then the whole game).
TEST(Diff_TownRecruitGrid) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    Patches patches;
    patches.Entry(kBroadcast, reinterpret_cast<const void*>(&NoBroadcast));
    patches.Entry(kNormalDialog, reinterpret_cast<const void*>(&CountDialog));
    patches.Entry(kDoDialog, reinterpret_cast<const void*>(&PortalDialog));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    FakeTownTexts texts;
    nmtest::Saved<uint32_t> savedWindow{kRecruitWindow};
    nmtest::Saved<uint32_t> savedTimer{kTimers};
    nmtest::Saved<uint32_t> savedPalette{kSystemPalette};
    FakeWidget widget, window, palette;
    *At<uint32_t>(kSystemPalette) = uint32_t(uintptr_t(palette.p()));
    for (uint32_t off : {0x50u, 0x54u, 0x58u}) nmtest::Put32(window.p() + off, uint32_t(uintptr_t(widget.p())));
    window.vtable[0x14 / 4] = reinterpret_cast<const void*>(&NoOp3);
    *At<uint32_t>(kRecruitWindow) = uint32_t(uintptr_t(window.p()));
    CHECK_EQ(*At<uint32_t>(kRemoteOn), 0u);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    constexpr int kStocks[4] = {0, 1, 5, 32760};
    constexpr int kGrid = 14 * 4 * 5 * 3 * 3;
    const int step = test::Full() ? 1 : 4;
    int bad = 0, maps0 = 0, next = 0, ran = 0, accepted = 0, bought = 0, refusedByDialog = 0, notReproduced = 0,
        garrisonHeroes = 0;
    std::array<int, 5> boughtByCount{};
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 5117, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        for (int k = 0; k < (test::Full() ? 400 : 120) && next * step < kGrid; ++k) {
            const int cell = GoldenCell(next, kGrid);
            ++next;
            int rest = cell;
            const int32_t dwelling = rest % 14;
            rest /= 14;
            const int stock = kStocks[rest % 4];
            rest /= 4;
            const int countKind = rest % 5;
            rest /= 5;
            const int army = rest % 3;
            const int gold = rest / 3;
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            rd.local = rd.p;
            *At<int32_t>(nmtest::nm::kCurrentPlayer) = rd.p;
            SetCurrent(g, rd.p);
            const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
            if (pt.count <= 0) {
                --next;  // (the cell again on the next round)
                continue;
            }
            const int32_t town = pt.towns[r() % uint32_t(pt.count)];
            TownState& t = game.towns[size_t(town)];
            h3::town::RecruitWorld w;
            w.game = &game;
            w.creatures = &s.db.creatures;
            w.tables = &s.tables;
            w.localPlayer = rd.local;
            w.currentPlayer = rd.p;
            if (h3::mod::Current().hd.plus) {  // HD+'s watched player: the one in turn here
                w.watchPlayer = rd.p;
                *At<int32_t>(ref::Addr{0x6977dc, 0}) = rd.p;
                hdopt::HdPlusWatch();
            }
            // The dwelling's creature and price first (a probe dialog), then the cell's stock, garrison and gold.
            std::optional<h3::town::RecruitUnit> probe = h3::town::TownRecruit(w, town, dwelling, 1);
            if (!probe) {
                ++notReproduced;
                continue;
            }
            const int32_t creature = probe->monsterType;
            t.recruits[dwelling] = int16_t(stock);
            if (army > 0 && t.garrisonHero < 0) {
                for (int j = 0; j < 7; ++j) {
                    int32_t type = SomeCreature(av.stats, r);
                    while (type == creature || (probe->monTypes[0] >= 0 && type == probe->monTypes[0]) ||
                           (probe->monTypes[1] >= 0 && type == probe->monTypes[1]))
                        type = SomeCreature(av.stats, r);
                    t.garrisonTypes[j] = type;
                    t.garrisonCounts[j] = int32_t(1 + r() % 9);
                }
                if (army == 2 && creature >= 0) t.garrisonTypes[3] = creature;
            }
            nmtest::WriteTown(g, size_t(town), t);
            PlayerState& ps = game.players[size_t(rd.p)];
            for (int j = 0; j < 7; ++j) {
                ps.resources[size_t(j)] = gold == 0 ? 100000 : j == 6 ? (gold == 1 ? probe->goldPerTroop : 0) : 100000;
                if (gold == 1 && j != 6 && probe->altResource == j) ps.resources[size_t(j)] = probe->resourcesPerTroop;
                nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x9c + 4 * j, uint32_t(ps.resources[size_t(j)]));
            }
            std::optional<h3::town::RecruitUnit> u = h3::town::TownRecruit(w, town, dwelling, 1);
            if (!u) {
                ++notReproduced;
                continue;
            }
            std::vector<uint8_t> e(0x100, 0xcd);
            uint8_t* it = ImageTown(g, size_t(town));
            if (!Guarded([&] {
                    ref::CallThis<void>(kRecruitCtor, static_cast<void*>(e.data()), static_cast<void*>(it), dwelling, 1);
                }))
                return "the recruit dialog's constructor faulted in the image";
            *At<uint32_t>(kTimers) = 0x7fffffff;
            for (uint32_t off : {0xacu, 0xb0u, 0xb4u, 0xb8u}) nmtest::Put32(e.data() + off, 0);
            const std::string at = "cell " + std::to_string(cell) + " town " + std::to_string(town) + " dwelling " +
                                   std::to_string(dwelling);
            std::string d = CompareRecruit(e.data(), *u, it, t);
            if (!d.empty()) return at + " constructor: " + d;
            if (h3::town::Update(*u, w, -1) != 0) {
                ++notReproduced;
                continue;
            }
            if (!Guarded([&] { ref::CallThis<void>(kRecruitUpdate, static_cast<void*>(e.data()), 1, -1); }))
                return at + " update faulted in the image";
            d = CompareRecruit(e.data(), *u, it, t);
            if (!d.empty()) return at + " update: " + d;
            int theirs = 0;
            auto send = [&](uint32_t codeX, uint32_t codeY) {
                std::array<uint32_t, 12> m = Message(0x200, codeX, codeY);
                return Guarded([&] {
                    theirs = ref::CallThis<int>(kRecruitMain, static_cast<void*>(e.data()), static_cast<void*>(m.data()));
                });
            };
            if (countKind == 2) {
                if (h3::town::Maximum(*u, w) != 0) return "-maximum not reproduced";
                if (!send(0xd, 0x214)) return at + " maximum faulted in the image";
            } else {
                const int32_t n = countKind == 0 ? 0 : countKind == 1 ? 1 : countKind == 3 ? u->maxAvail : u->maxAvail + 1;
                if (h3::town::Quantity(*u, w, n) != 0) return "-quantity not reproduced";
                nmtest::Put32(e.data() + 0xb8, uint32_t(n));
                if (!Guarded([&] { ref::CallThis<void>(kRecruitUpdate, static_cast<void*>(e.data()), 0, -1); }))
                    return at + " quantity faulted in the image";
            }
            d = CompareRecruit(e.data(), *u, it, t);
            if (!d.empty()) return at + " quantity: " + d;
            const int dialogsBefore = g_dialogs;
            const int32_t toBuy = u->numberToBuy;
            const std::optional<h3::town::AcceptResult> res = h3::town::Accept(*u, w);
            if (!res) return "-accept not reproduced";
            if (!send(0xd, 0x7802)) return at + " accept faulted in the image";
            ++accepted;
            const bool imageRefused = g_dialogs != dialogsBefore;
            refusedByDialog += imageRefused;
            if (imageRefused != (*res == h3::town::AcceptResult::Refused)) return at + " accept: the refusal";
            if ((theirs == 2) != (*res == h3::town::AcceptResult::Closed))
                return at + " accept: closed " + std::to_string(theirs);
            if (*res == h3::town::AcceptResult::Closed && toBuy > 0) {
                ++bought;
                ++boughtByCount[size_t(countKind)];
            }
            d = CompareRecruit(e.data(), *u, it, t);
            if (!d.empty()) return at + " accept: " + d;
            d = run.Compare(false);
            if (!d.empty()) return at + " accept: " + d;
            ++ran;
        }
        return {};
    });
    std::printf("  TH-G2 recruit grid: %d maps, %d cells run (%d of %d), %d accepted (%d bought: by count kind %d/%d/%d/%d/%d; "
                "%d refused by a message), %d not reproduced, %d garrison heroes\n",
                maps0, ran, next, (kGrid + step - 1) / step, accepted, bought, boughtByCount[0], boughtByCount[1],
                boughtByCount[2], boughtByCount[3], boughtByCount[4], refusedByDialog, notReproduced, garrisonHeroes);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(next * step >= kGrid);
    CHECK(bought > 0 && refusedByDialog > 0);
    CHECK_EQ(notReproduced, 0);
    CHECK_EQ(bad, 0);
}

namespace {

constexpr ref::Addr kViewArmy = {0x4c6910, 0};       // thiscall game::viewArmy(group&, iarmy, hero*, town*, x, y,
                                                     // showDismiss, isQuickView)
constexpr ref::Addr kViewArmyCtor = {0x5f3ef0, 0};   // thiscall TViewArmyWindow::TViewArmyWindow(group*, ... 10 args)
constexpr ref::Addr kViewArmyModal = {0x5f4ba0, 0};  // thiscall TViewArmyWindow::doModal()
constexpr ref::Addr kWindowManager = {0x6992d0, 0};  // g_windowManager: +0x38 the dialog's return
constexpr ref::Addr kHillFortWindow = {0x6991e4, 0};  // THillFortWindow* g_hillFortWindow
constexpr ref::Addr kHillFortRecalc = {0x4e7f70, 0};  // thiscall THillFortWindow::recalculate(drawDimmed)
constexpr ref::Addr kHillFortHandler = {0x4e8910, 0};  // fastcall hillFortWindowHandler(message&)
constexpr ref::Addr kPollSound = {0x4edb20, 0};       // pollSound()
constexpr uint32_t kMapKind = 0x1f698;

int32_t g_viewArmyUpgrade = -2, g_viewArmyChoice = 0;
uint8_t* g_fakeWindowManager = nullptr;
const void* g_noVtable[4] = {reinterpret_cast<const void*>(&NoOp1), reinterpret_cast<const void*>(&NoOp1),
                             reinterpret_cast<const void*>(&NoOp1), reinterpret_cast<const void*>(&NoOp1)};
void* __fastcall FakeViewArmy(void* self, void*, void*, int, void*, void*, int, int, int upgrade, int, int, int) {
    g_viewArmyUpgrade = upgrade;
    *static_cast<const void**>(self) = g_noVtable;
    return self;
}
void __fastcall FakeViewArmyModal(void*, void*) { nmtest::Put32(g_fakeWindowManager + 0x38, uint32_t(g_viewArmyChoice)); }
void NoPollSound() {}

std::string CompareHillFort(const uint8_t* e, const h3::town::HillFort& f) {
    for (int i = 0; i < 7; ++i) {
        const uint8_t* s = e + 0x4c + 0x50 * i;
        const h3::town::HillFortSlot& o = f.slot[size_t(i)];
        for (int r = 0; r < 7; ++r)
            if (h3mtest::I32At(s + 0x20 + 4 * r) != o.cost[size_t(r)]) return "slot " + std::to_string(i) + " cost";
        if (h3mtest::I32At(s + 0x3c) != o.resourceIndex) return "slot " + std::to_string(i) + " resource";
        if (h3mtest::I32At(s + 0x40) != o.type || h3mtest::I32At(s + 0x44) != o.count)
            return "slot " + std::to_string(i) + " creature";
        if (h3mtest::I32At(s + 0x48) != o.level) return "slot " + std::to_string(i) + " level";
        if (h3mtest::I32At(s + 0x4c) != o.state) return "slot " + std::to_string(i) + " state";
    }
    for (int r = 0; r < 7; ++r)
        if (h3mtest::I32At(e + 0x27c + 4 * r) != f.totalCost[size_t(r)]) return "total cost";
    if (h3mtest::I32At(e + 0x298) != f.allState) return "upgrade-all state";
    return {};
}

}  // namespace

// Upgrades: game::viewArmy on a stack of the town's garrison or of a hero in the town (the upgrade offered by the
// town's dwellings and the hero's specialty; then the window's choice: upgrade when it can be paid, dismiss or
// nothing), and the Hill Fort (recalculate, one slot or all, recalculate) on the current hero's random army, now and
// then on an RoE map.
TEST(Diff_TownUpgrade) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    for (int k = 0; k < 7; ++k)
        CHECK_EQ(At<float>(ref::Addr{0x63eb4c, 0})[k], h3::town::kUpgradeCostFactor[size_t(k)]);
    nmtest::Session session(s);
    Patches patches;
    patches.Entry(kBroadcast, reinterpret_cast<const void*>(&NoBroadcast));
    patches.Entry(kNormalDialog, reinterpret_cast<const void*>(&CountDialog));
    patches.Entry(kPollSound, reinterpret_cast<const void*>(&NoPollSound));
    patches.Add(kViewArmy, kViewArmyCtor, 0x240, 0x250, reinterpret_cast<const void*>(&FakeViewArmy));
    patches.Add(kViewArmy, kViewArmyModal, 0x260, 0x26a, reinterpret_cast<const void*>(&FakeViewArmyModal));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    nmtest::Saved<uint32_t> savedManager{kWindowManager};
    nmtest::Saved<uint32_t> savedHillFort{kHillFortWindow};
    FakeWidget manager, fort;
    g_fakeWindowManager = manager.p();
    *At<uint32_t>(kWindowManager) = uint32_t(uintptr_t(manager.p()));
    fort.vtable[0x14 / 4] = reinterpret_cast<const void*>(&NoOp3);  // drawWindow(update, from, to)
    *At<uint32_t>(kHillFortWindow) = uint32_t(uintptr_t(fort.p()));
    const std::vector<h3::game::CreatureInfo>& creatures = s.db.creatures;
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, views = 0, offered = 0, upgraded = 0, dismissed = 0, specialties = 0, forts = 0,
        fortUpgrades = 0, roe = 0, garrisonHeroes = 0, pastIds = 0, pastOffered = 0, pastCompared = 0, bigForts = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 6007, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        const int32_t savedKind = game.mapKind;
        auto restoreKind = [&] {
            game.mapKind = savedKind;
            nmtest::Put32(g + kMapKind, uint32_t(savedKind));
        };
        const int rounds = test::Full() ? 12 : 5;
        for (int round = 0; round < rounds; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            SetCurrent(g, rd.p);
            game.mapKind = r() % 4 == 0 ? 0 : savedKind;
            nmtest::Put32(g + kMapKind, uint32_t(game.mapKind));
            roe += game.mapKind == 0;
            PlayerState& ps = game.players[size_t(rd.p)];
            const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
            if (pt.count <= 0) continue;
            const int32_t townId = pt.towns[r() % uint32_t(pt.count)];
            TownState& t = game.towns[size_t(townId)];
            if (t.type < 9) {  // the town's own creatures in the garrison, some upgraded dwellings
                if (r() % 4) {
                    for (int k = 0; k < 7; ++k)
                        if (r() % 2) {
                            t.garrisonTypes[k] = h3::game::kTownCreatures[t.type][r() % 14];
                            t.garrisonCounts[k] = int32_t(1 + r() % 40);
                        }
                }
                for (int b = 37; b < 44; ++b)
                    if (r() % 2) t.built |= h3::game::BuildingBit(b);
                t.builtIncluded = t.built;
                for (int b = 0; b < h3::game::kBuildingCount; ++b)
                    if (t.built & h3::game::BuildingBit(b))
                        t.builtIncluded |= s.townConsts.included[t.type * h3::game::kBuildingCount + b];
            }
            nmtest::WriteTown(g, size_t(townId), t);
            // The strip: the town's army (the garrison hero's, if any) or a hero of the player.
            std::vector<int32_t> heroes;
            for (int k = 0; k < ps.heroCount && k < 8; ++k)
                if (ps.heroes[size_t(k)] >= 0) heroes.push_back(ps.heroes[size_t(k)]);
            h3::game::HeroState* hero = nullptr;
            std::optional<h3::town::ArmyRef> army;
            uint8_t* imageGroup = nullptr;
            if (heroes.empty() || r() % 2) {
                army = h3::town::TownArmy(game, t);
                if (!army) return "-town::getArmy";
                if (t.garrisonHero >= 0) {
                    hero = &game.heroes[size_t(t.garrisonHero)];
                    imageGroup = nmtest::HeroAt(g, t.garrisonHero) + 0x91;
                } else {
                    imageGroup = ImageTown(g, size_t(townId)) + 0xe0;
                }
            } else {
                hero = &game.heroes[size_t(heroes[r() % heroes.size()])];
                if (r() % 3 == 0) {  // now and then a hero with the creature upgrade specialty, whoever owns it
                    std::vector<int32_t> upgraders;
                    for (const h3::game::HeroState& x : game.heroes)
                        if ((*s.tables.specialties)[size_t(x.id)].type == 6) upgraders.push_back(x.id);
                    if (!upgraders.empty()) hero = &game.heroes[size_t(upgraders[r() % upgraders.size()])];
                }
                army = h3::town::ArmyRef{hero->armyTypes, hero->armyCounts};
                imageGroup = nmtest::HeroAt(g, hero->id) + 0x91;
            }
            if (hero && r() % 2) {  // a creature of the hero's specialty
                const h3::game::HeroSpecialty& sp = (*s.tables.specialties)[size_t(hero->id)];
                if (sp.type == 6) {
                    const int k = int(r() % 7);
                    army->types[k] = r() % 2 ? sp.bonusId : sp.upgrade2;
                    army->counts[k] = int32_t(1 + r() % 30);
                    ++specialties;
                }
            }
            // oor-recheck-game: now and then the hero's id byte (hero::load reads it unsigned) past the 156 heroes on
            // both sides: viewArmy reads g_heroSpecificAbilities[m_id] past its table (row 167: a creature upgrade
            // specialty, Halberdier 1 -> Archer 2 - a halberdier put in a slot for it). Restored after the call.
            const int32_t heroSlot = hero ? hero->id : -1;
            if (hero && r() % 5 == 0) {
                hero->id = r() % 2 ? 167 : 156 + int32_t(r() % 100);
                if (hero->id == 167) {
                    const int k = int(r() % 7);
                    army->types[k] = 1;
                    army->counts[k] = int32_t(1 + r() % 30);
                }
                ++pastIds;
            }
            if (hero) nmtest::WriteHero(nmtest::HeroAt(g, heroSlot), *hero);
            else nmtest::WriteTown(g, size_t(townId), t);
            struct RestoreId {
                h3::game::HeroState* hero;
                int32_t slot;
                uint8_t* g;
                void Now() {
                    if (hero && hero->id != slot) {
                        hero->id = slot;
                        nmtest::WriteHero(nmtest::HeroAt(g, slot), *hero);
                    }
                }
                ~RestoreId() { Now(); }
            } restoreId{hero, heroSlot, g};
            std::vector<int> slots;
            for (int k = 0; k < 7; ++k)
                if (army->types[k] != -1) slots.push_back(k);
            if (slots.empty()) continue;
            const int slot = slots[r() % slots.size()];
            const TownState* town = r() % 4 ? &t : nullptr;
            const std::optional<int32_t> upgrade =
                h3::town::ViewArmyUpgrade(*army, slot, hero, town, game.mapKind, creatures, *s.tables.specialties,
                                          s.tables.specialtiesPast);
            if (!upgrade) {
                ++skipped["viewArmy's upgrade not reproduced"];
                continue;
            }
            int32_t choice = r() % 8 == 0 ? h3::town::kViewArmyDismiss : 0;
            if (*upgrade != -1 && r() % 4) {
                const std::optional<bool> pay = h3::town::CanPayUpgrade(*army, slot, *upgrade, ps, creatures);
                if (!pay) return "-the upgrade's cost not reproduced";
                if (*pay) choice = h3::town::kViewArmyUpgrade;
            }
            if (h3::town::ViewArmyResult(*army, slot, *upgrade, choice, ps, creatures) != 0) return "-viewArmy not reproduced";
            g_viewArmyUpgrade = -2;
            g_viewArmyChoice = choice;
            if (!Guarded([&] {
                    ref::CallThis<void>(kViewArmy, static_cast<void*>(g), static_cast<void*>(imageGroup), slot,
                                        static_cast<void*>(hero ? nmtest::HeroAt(g, heroSlot) : nullptr),
                                        static_cast<void*>(town ? ImageTown(g, size_t(townId)) : nullptr), 0x77, 0x14,
                                        1, 0);
                }))
                return "viewArmy faulted in the image";
            ++views;
            offered += *upgrade != -1;
            pastOffered += hero && hero->id >= 156 && *upgrade != -1;
            pastCompared += hero && hero->id >= 156;  // TH-Q2: unknown specialty rows compared, not refused
            upgraded += choice == h3::town::kViewArmyUpgrade;
            dismissed += choice == h3::town::kViewArmyDismiss;
            if (g_viewArmyUpgrade != *upgrade)
                return "viewArmy's upgrade " + std::to_string(g_viewArmyUpgrade) + "/" + std::to_string(*upgrade);
            std::string d = run.Compare(false);
            if (!d.empty()) return "viewArmy: " + d;
            restoreId.Now();

            // The Hill Fort of the player's current hero.
            if (heroes.empty()) continue;
            h3::game::HeroState& h = game.heroes[size_t(heroes[r() % heroes.size()])];
            ps.currentHero = h.id;
            nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 4, uint32_t(h.id));
            for (int k = 0; k < 7; ++k) {
                if (r() % 3 == 0) continue;
                const int kind = int(r() % 4);
                h.armyTypes[k] = kind == 3 ? -1 : kind == 2 ? int32_t(r() % 150)
                                                            : h3::game::kTownCreatures[r() % 9][r() % 14];
                h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : int32_t(r() % 6 == 0 ? 0 : 1 + r() % 60);
            }
            // TH-G10 (a stream of its own): one fort in three with every stack's count from {1, 1000, 32767, 65535}:
            // gold costs past 2^24, where recalculate's `fild; fstp dword; fld dword; fmul dword [factor]; _ftol`
            // (GOG 0x4e8079) rounds the cost to a float first (ours: float(gold), HillFortRecalculate).
            static std::mt19937 bigCounts(0x4e8079);
            if (bigCounts() % 3 == 0) {
                static const int32_t kCounts[] = {1, 1000, 32767, 65535};
                for (int k = 0; k < 7; ++k)
                    if (h.armyTypes[k] != -1) h.armyCounts[k] = kCounts[bigCounts() % 4];
                ++bigForts;
            }
            nmtest::WriteHero(nmtest::HeroAt(g, h.id), h);
            h3::town::HillFort f;
            for (int i = 0; i < 7; ++i) {  // an empty slot keeps the state the window had
                f.slot[size_t(i)].state = int32_t(r() % 3);
                nmtest::Put32(fort.p() + 0x4c + 0x50 * i + 0x4c, uint32_t(f.slot[size_t(i)].state));
            }
            if (h3::town::HillFortRecalculate(f, h, ps, game.mapKind, creatures) != 0) {
                ++skipped["the Hill Fort not reproduced"];
                restoreKind();
                continue;
            }
            if (!Guarded([&] { ref::CallThis<void>(kHillFortRecalc, static_cast<void*>(fort.p()), 0); }))
                return "the Hill Fort's recalculate faulted in the image";
            ++forts;
            d = CompareHillFort(fort.p(), f);
            if (!d.empty()) return "the Hill Fort's recalculate: " + d;
            std::array<int32_t, 7> typesBefore{};
            std::memcpy(typesBefore.data(), h.armyTypes, 28);
            const bool all = r() % 3 == 0;
            const int which = int(r() % 7);
            const int ours = all ? h3::town::HillFortUpgradeAll(f, h, ps, game.mapKind, creatures)
                                 : h3::town::HillFortUpgradeSlot(f, which, h, ps, game.mapKind, creatures);
            if (ours != 0 || h3::town::HillFortRecalculate(f, h, ps, game.mapKind, creatures) != 0)
                return "-the Hill Fort's upgrade not reproduced";
            std::array<uint32_t, 12> m = Message(0x200, 0xd, all ? 0xcc : uint32_t(0x105 + which));
            if (!Guarded([&] { ref::CallFast<int>(kHillFortHandler, static_cast<void*>(m.data())); }))
                return "the Hill Fort's handler faulted in the image";
            d = CompareHillFort(fort.p(), f);
            if (!d.empty()) return "the Hill Fort after the upgrade: " + d;
            fortUpgrades += std::memcmp(typesBefore.data(), h.armyTypes, 28) != 0;
            d = run.Compare(false);
            if (!d.empty()) return std::string("the Hill Fort's ") + (all ? "upgrade all" : "upgrade") + ": " + d;
            restoreKind();
        }
        restoreKind();
        return {};
    });
    std::printf("  %d maps after newMap; %d viewArmy (%d offered an upgrade, %d upgraded, %d dismissed, %d specialty "
                "creatures), %d Hill Forts (%d upgraded), %d RoE rounds\n",
                maps0, views, offered, upgraded, dismissed, specialties, forts, fortUpgrades, roe);
    std::printf("  %d hero id bytes past the heroes (%d compared, %d offered an upgrade from the exe's row)\n", pastIds,
                pastCompared, pastOffered);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    std::printf("  TH-G10: %d Hill Forts with counts 1 / 1000 / 32767 / 65535\n", bigForts);
    CHECK(views > 100 && offered > 20 && upgraded > 10 && forts > 50 && fortUpgrades > 10);
    CHECK(bigForts > 0);
    CHECK_EQ(bad, 0);
}

namespace {

// tradpost.cpp's globals in the image (ENG HD addresses).
constexpr ref::Addr kMarketSelected = {0x6aaaf8, 0}, kMarketLeft = {0x6aab34, 0}, kMarketLeftDenominated = {0x6aab14, 0},
                    kMarketInverted = {0x6aaae8, 0}, kMarketMaxUnits = {0x6aaafc, 0}, kMarketGive = {0x6aab28, 0},
                    kMarketRight = {0x6aab18, 0}, kMarketCount = {0x6aab00, 0}, kMarketHero = {0x6aaae0, 0},
                    kMarketArtifacts = {0x6aaadc, 0}, kMarketBackpack = {0x6aaad8, 0}, kMarketWindow = {0x6aab0c, 0},
                    kMarketSource = {0x6aab2c, 0};
constexpr ref::Addr kTownManager = {0x69954c, 0};     // townManager* g_townManager (+0x38 the town)
constexpr ref::Addr kMouseManager = {0x6992b0, 0};    // mouseManager* g_mouseManager
constexpr ref::Addr kSetPointer = {0x50cea0, 0};      // thiscall mouseManager::setPointer(frame, set)
constexpr ref::Addr kShowPointer = {0x50d7b0, 0};     // thiscall mouseManager::showPointer(show)
constexpr ref::Addr kPopupHandler = {0x41b120, 0};    // thiscall CAdvPopup::windowHandler(message&) -> int
constexpr ref::Addr kDoMarket = {0x5ea530, 0};        // doMarket()
constexpr ref::Addr kDoMarketplace = {0x5ea3e0, 0}, kDoTradingPost = {0x5ea4c0, 0}, kDoMerchants = {0x5ea120, 0},
                    kDoFreelancersTown = {0x5ea2a0, 0}, kDoFreelancersHero = {0x5ea260, 0},
                    kDoBlackMarket = {0x5ea500, 0};
// The five windows: constructor (x, y), update(bool), windowHandler, slider callback (fastcall state, window).
constexpr ref::Addr kWindowCtor[5] = {{0x5df9f0, 0}, {0x5e1ac0, 0}, {0x5e3b30, 0}, {0x5e5b30, 0}, {0x5e8080, 0}};
constexpr ref::Addr kWindowUpdate[5] = {{0x5eaae0, 0}, {0x5eb350, 0}, {0x5ebaa0, 0}, {0x5ec280, 0}, {0x5ec950, 0}};
constexpr ref::Addr kWindowHandler[5] = {{0x5ed3e0, 0}, {0x5ed950, 0}, {0x5edde0, 0}, {0x5ee360, 0}, {0x5eec90, 0}};
constexpr ref::Addr kSlider[5] = {{0x5e1a00, 0}, {0x5e3a70, 0}, {0, 0}, {0, 0}, {0x5ea060, 0}};

int __fastcall NoPopup(void*, void*, void*) { return 0; }
void NoDoMarket() {}

// The give window's gift to a human with g_remoteOn: TGiveResourceWindow::windowHandler's transmitRemoteData
// (GOG 0x5545f0; the handler is 0x292 bytes): the recipient and the message's bytes.
constexpr ref::Addr kTransmitRemote = {0x5549e0, 0};
constexpr ref::Addr kMpNetProtocol = {0x698a40, 0};  // g_mpNetProtocol (g_remoteOn: kRemoteOn above)
std::vector<std::pair<int32_t, std::vector<uint8_t>>> g_imageGiftSends;
int __fastcall ImageGiftTransmit(const uint8_t* msg, int32_t toWho, int32_t, int32_t) {
    g_imageGiftSends.push_back({toWho, std::vector<uint8_t>(msg, msg + h3mtest::U32At(msg + 0xc))});
    return 1;
}

// doMarket's windows: the constructor gives the window a vtable whose doModal (+0x18) records the state the window
// opens with and ends the market (0x7802); the scalar deleting destructor (+0) does nothing.
struct MarketOpen {
    int32_t selected = 0, left = 0, rightAmount = 0, leftDenominated = 0, backpack = 0, recipientCount = -1;
    std::array<int32_t, 7> recipients{};
    bool seen = false;
};
MarketOpen g_marketOpen;
void __fastcall FakeMarketModal(void* self, void*, int) {
    g_marketOpen.seen = true;
    g_marketOpen.selected = *At<int32_t>(kMarketSelected);
    g_marketOpen.left = *At<int32_t>(kMarketLeft);
    g_marketOpen.rightAmount = *At<int32_t>(kMarketRight);
    g_marketOpen.leftDenominated = *At<int32_t>(kMarketLeftDenominated);
    g_marketOpen.backpack = *At<uint8_t>(kMarketBackpack);
    if (*At<int32_t>(kMarketWindow) == 1) {
        g_marketOpen.recipientCount = h3mtest::I32At(static_cast<uint8_t*>(self) + 0x60);
        for (int k = 0; k < 7; ++k)
            g_marketOpen.recipients[size_t(k)] = h3mtest::I32At(static_cast<uint8_t*>(self) + 0x64 + 4 * k);
    }
    nmtest::Put32(g_fakeWindowManager + 0x38, 0x7802);
}
const void* g_marketVtable[8] = {reinterpret_cast<const void*>(&NoOp1),          reinterpret_cast<const void*>(&NoOp1),
                                 reinterpret_cast<const void*>(&NoOp1),          reinterpret_cast<const void*>(&NoOp1),
                                 reinterpret_cast<const void*>(&NoOp1),          reinterpret_cast<const void*>(&NoOp3),
                                 reinterpret_cast<const void*>(&FakeMarketModal), reinterpret_cast<const void*>(&NoOp1)};
void* __fastcall FakeMarketWindow(void* self, void*, int, int) {
    *static_cast<const void**>(self) = g_marketVtable;
    return self;
}

void PutMarket(const h3::town::Market& m) {
    *At<int32_t>(kMarketSelected) = m.selected;
    *At<int32_t>(kMarketLeft) = m.left;
    *At<int32_t>(kMarketLeftDenominated) = m.leftDenominated;
    *At<int32_t>(kMarketInverted) = m.ratioInverted;
    *At<int32_t>(kMarketMaxUnits) = m.maxTradeUnits;
    *At<int32_t>(kMarketGive) = m.giveQuantity;
    *At<int32_t>(kMarketRight) = m.rightAmount;
    *At<int32_t>(kMarketCount) = m.count;
    *At<uint8_t>(kMarketBackpack) = m.backpackStart;
    *At<int32_t>(kMarketWindow) = m.window;
    *At<int32_t>(kMarketSource) = m.source;
}

// The image's globals against ours (the hero and artifact list as pointers to theirs).
std::string CompareMarket(const h3::town::Market& m, uint8_t* g, const NewMapGame& game, const int32_t* ourList,
                          const int32_t* imageList) {
    if (const int32_t at = *At<int32_t>(kMarketSelected); at != m.selected) return "selected " + std::to_string(at) + " vs " + std::to_string(m.selected);
    if (*At<int32_t>(kMarketLeft) != m.left) return "left";
    if (*At<int32_t>(kMarketLeftDenominated) != m.leftDenominated) return "leftDenominated";
    if (*At<int32_t>(kMarketInverted) != m.ratioInverted) return "ratioInverted";
    if (*At<int32_t>(kMarketMaxUnits) != m.maxTradeUnits) return "maxTradeUnits";
    if (*At<int32_t>(kMarketGive) != m.giveQuantity) return "giveQuantity";
    if (*At<int32_t>(kMarketRight) != m.rightAmount) return "rightAmount";
    if (*At<int32_t>(kMarketCount) != m.count) return "count";
    if (*At<uint8_t>(kMarketBackpack) != m.backpackStart) return "backpackStart";
    if (*At<int32_t>(kMarketWindow) != m.window) return "window";
    if (*At<int32_t>(kMarketSource) != m.source) return "source";
    const uint32_t hero = *At<uint32_t>(kMarketHero);
    if (hero != (m.hero < 0 ? 0u : uint32_t(uintptr_t(nmtest::HeroAt(g, m.hero))))) return "hero";
    const uint32_t list = *At<uint32_t>(kMarketArtifacts);
    const uint32_t expected = m.artifacts == game.merchant.data() ? uint32_t(uintptr_t(g + 0x1f664))
                              : m.artifacts == ourList            ? uint32_t(uintptr_t(imageList))
                                                                  : 0xffffffffu;
    if (list != expected) return "artifact list";
    return {};
}

}  // namespace

// The marketplace family: an entry point (marketplace, trading post, artifact merchants, the Freelancer's Guild in a
// town and on the map, a black market) with doMarket's window opening, then random messages to the window's handler
// (selections, the slider, the maximum, the trade, the backpack arrows, the tabs), on random resources, market counts,
// merchant artifacts, hero armies and artifacts.
TEST(Diff_TownMarket) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    for (int k = 0; k < 11; ++k) {
        CHECK_EQ(At<float>(ref::Addr{0x678370, 0})[k], h3::town::kArtifactPurchaseEfficiency[size_t(k)]);
        CHECK_EQ(At<float>(ref::Addr{0x67839c, 0})[k], h3::town::kCreatureSaleEfficiency[size_t(k)]);
    }
    for (int k = 0; k < 7; ++k)
        CHECK_EQ(int(At<uint16_t>(ref::Addr{0x68c4e2, 0})[k]), h3::town::kArtifactMarketValues[size_t(k)]);
    nmtest::Session session(s);
    Patches patches;
    patches.Entry(kBroadcast, reinterpret_cast<const void*>(&NoBroadcast));
    patches.Entry(kNormalDialog, reinterpret_cast<const void*>(&CountDialog));
    patches.Entry(kPopupHandler, reinterpret_cast<const void*>(&NoPopup));
    patches.Entry(kSetPointer, reinterpret_cast<const void*>(&NoOp2));  // (frame, set)
    patches.Entry(kShowPointer, reinterpret_cast<const void*>(&NoOp1));
    for (int k = 0; k < 5; ++k) {
        patches.Entry(kWindowUpdate[k], reinterpret_cast<const void*>(&NoOp1));
        patches.Entry(kWindowCtor[k], reinterpret_cast<const void*>(&FakeMarketWindow));
    }
    patches.Add(kWindowHandler[1], kTransmitRemote, 0, 0x292, reinterpret_cast<const void*>(&ImageGiftTransmit));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    nmtest::Saved<uint32_t> savedManager{kWindowManager};
    nmtest::Saved<uint32_t> savedTownManager{kTownManager};
    nmtest::Saved<uint32_t> savedMouse{kMouseManager};
    FakeWidget manager, townManager, mouse, widget;
    g_fakeWindowManager = manager.p();
    *At<uint32_t>(kWindowManager) = uint32_t(uintptr_t(manager.p()));
    *At<uint32_t>(kTownManager) = uint32_t(uintptr_t(townManager.p()));
    *At<uint32_t>(kMouseManager) = uint32_t(uintptr_t(mouse.p()));
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, opened = 0, messages = 0, executed = 0, refusedSlots = 0, garrisonHeroes = 0;
    int hackedTownLists = 0;  // cov19: rounds with every town of the game in the player's list
    int pastTableStacks = 0;  // QR1-T10: sell windows with a stack of a type past the creature table
    int remoteGifts = 0;      // gifts to a human with g_remoteOn (CGiftMsg sent)
    std::mt19937 giftStream(0x5ed550);  // its own stream: the other draws stay as they were
    nmtest::Saved<uint32_t> savedRemoteOn{kRemoteOn};
    nmtest::Saved<uint32_t> savedProtocol{kMpNetProtocol};
    std::array<int, 5> trades{}, windows{};
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 7331, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        const int rounds = test::Full() ? 16 : 6;
        for (int round = 0; round < rounds; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            if (r() % 2) {
                rd.local = rd.p;
                *At<int32_t>(nmtest::nm::kCurrentPlayer) = rd.p;
            }
            SetCurrent(g, rd.p);
            PlayerState& ps = game.players[size_t(rd.p)];
            const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
            if (pt.count <= 0) continue;
            // cov19 (its own stream): one round in four on a map with eleven towns or more, a hacked save's town list
            // of the player holding every town of the game (up to 47), all with marketplaces: countMarkets' cap of
            // ten (doArtifactMerchants GOG 0x5e9e05, doFreelancersGuild 0x5e9f88). Put back after the round.
            struct TownListBack {
                PlayerTowns& ours;
                int8_t& mirror;  // PlayerState::townCount
                uint8_t* image;
                PlayerTowns saved;
                int8_t savedMirror;
                std::array<uint8_t, 0x31> bytes{};
                TownListBack(PlayerTowns& o, int8_t& m, uint8_t* i) : ours(o), mirror(m), image(i), saved(o), savedMirror(m) {
                    std::memcpy(bytes.data(), i + 0x3e, 0x31);
                }
                ~TownListBack() { ours = saved, mirror = savedMirror, std::memcpy(image + 0x3e, bytes.data(), 0x31); }
            };
            std::optional<TownListBack> townListBack;
            bool allMarkets = false;
            {
                std::mt19937 mq(uint32_t(round) * 3301u + uint32_t(maps0) * 977u + uint32_t(rd.p) + 7u);
                if (mq() % 4 == 0 && game.towns.size() >= 11) {
                    PlayerTowns& lt = game.playerTowns[size_t(rd.p)];
                    uint8_t* ip = nmtest::PlayerAt(g, rd.p);
                    townListBack.emplace(lt, game.players[size_t(rd.p)].townCount, ip);
                    const int n = int(std::min<size_t>(game.towns.size(), 47));  // slot 47 is kept apart by the whole compare
                    lt.count = int8_t(n);
                    game.players[size_t(rd.p)].townCount = int8_t(n);
                    for (int i = 0; i < n; ++i) lt.towns[size_t(i)] = int8_t(i);
                    ip[0x3e] = uint8_t(n);
                    for (int i = 0; i < n; ++i) ip[0x40 + i] = uint8_t(i);
                    allMarkets = true;
                    ++hackedTownLists;
                }
            }
            for (int i = 0; i < pt.count; ++i) {  // marketplaces in some of the player's towns
                TownState& t = game.towns[size_t(pt.towns[size_t(i)])];
                if (r() % 2 || allMarkets) t.builtIncluded |= h3::game::BuildingBit(14);
                else t.builtIncluded &= ~h3::game::BuildingBit(14);
                nmtest::WriteTown(g, size_t(pt.towns[size_t(i)]), t);
            }
            for (int k = 0; k < 8; ++k) {  // some players out of the game (the give window's recipients)
                game.isDead[size_t(k)] = uint8_t(r() % 5 == 0);
                g[0x1f636 + k] = game.isDead[size_t(k)];
            }
            for (int k = 0; k < 7; ++k) {
                game.merchant[size_t(k)] = r() % 6 == 0 ? -1 : int32_t(7 + r() % 134);
                std::memcpy(g + 0x1f664 + 4 * k, &game.merchant[size_t(k)], 4);
            }
            std::array<int32_t, 7> ourBlack{}, imageBlack{};
            for (int k = 0; k < 7; ++k) ourBlack[size_t(k)] = imageBlack[size_t(k)] = int32_t(7 + r() % 134);
            // A hero of the player with a random army and artifacts.
            std::vector<int32_t> heroes;
            for (int k = 0; k < ps.heroCount && k < 8; ++k)
                if (ps.heroes[size_t(k)] >= 0) heroes.push_back(ps.heroes[size_t(k)]);
            const int32_t heroId = heroes.empty() ? -1 : heroes[r() % heroes.size()];
            if (heroId >= 0) {
                h3::game::HeroState& h = game.heroes[size_t(heroId)];
                for (int k = 0; k < 7; ++k) {
                    h.armyTypes[k] = r() % 3 == 0 ? -1 : SomeCreature(av.stats, r);
                    h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : int32_t(1 + r() % (r() % 3 ? 20 : 400));
                }
                const h3::game::HeroWorld hw = HeroWorldOf(game, false);
                for (int k = 0; k < 6; ++k) h3::game::EquipArtifact(h, {int32_t(7 + r() % 134), -1}, -1, s.tables, hw);
                const int packed = int(r() % 9);
                for (int k = 0; k < packed; ++k) h3::game::AddToBackpack(h, {int32_t(7 + r() % 134), -1});
                nmtest::WriteHero(nmtest::HeroAt(g, heroId), h);
            }
            const int32_t townId = pt.towns[r() % uint32_t(pt.count)];
            TownState& t = game.towns[size_t(townId)];
            nmtest::Put32(townManager.p() + 0x38, uint32_t(uintptr_t(ImageTown(g, size_t(townId)))));
            h3::map::OwnedArtifactContext oc;
            const h3::game::HeroWorld hw = HeroWorldOf(game, false);
            oc.tables = &s.tables;
            oc.world = &hw;
            oc.players = &game.players;
            oc.header = &game.map.header;
            oc.isDead = &game.isDead;
            oc.activePlayerSet = true;
            oc.currentPlayer = rd.local;
            rd.oc.tables = &s.tables;  // (rd.look: with HD+.MapRules a Speculum bought sees at once)
            rd.oc.townConstants = &s.townConsts;
            rd.oc.localPlayer = rd.local;
            oc.bigCampaignIndex = game.bigCampaignIndex;
            oc.campaignMapIndex = game.campaignMapIndex;
            h3::town::MarketWorld w;
            w.game = &game;
            w.currentPlayer = rd.p;
            w.localPlayer = rd.local;
            w.localGamePos = *At<int32_t>(ref::Addr{0x6995a4, 0x6985cc});  // g_localGamePos
            w.tables = &s.tables;
            w.artifacts = &oc;

            // The entry point (the visiting hero is the market hero of the town's entries).
            if (r() % 2 && heroId >= 0 && t.visitingHero < 0) {
                t.visitingHero = heroId;
                nmtest::WriteTown(g, size_t(townId), t);
            }
            h3::town::Market m;
            m.count = int32_t(r() % 11);
            m.hero = heroId;
            m.artifacts = game.merchant.data();
            m.window = int32_t(r() % 5);
            PutMarket(m);
            *At<uint32_t>(kMarketHero) = heroId < 0 ? 0u : uint32_t(uintptr_t(nmtest::HeroAt(g, heroId)));
            *At<uint32_t>(kMarketArtifacts) = uint32_t(uintptr_t(g + 0x1f664));
            const int entry = int(r() % 6);
            std::optional<bool> ok = true;
            bool faulted = false;
            {
            EntryPatch noMarket(kDoMarket, reinterpret_cast<const void*>(&NoDoMarket));  // the entries end in doMarket
            switch (entry) {
            case 0:
                ok = h3::town::OpenMarketplace(m, w, t);
                faulted = !Guarded([&] { ref::CallCdecl<void>(kDoMarketplace); });
                break;
            case 1:
                h3::town::OpenTradingPost(m, w);
                faulted = !Guarded([&] { ref::CallCdecl<void>(kDoTradingPost); });
                break;
            case 2:
                ok = h3::town::OpenArtifactMerchants(m, w, t);
                faulted = !Guarded([&] { ref::CallCdecl<void>(kDoMerchants); });
                break;
            case 3:
                ok = h3::town::OpenFreelancersGuild(m, w, t);
                faulted = !Guarded([&] { ref::CallFast<void>(kDoFreelancersTown, static_cast<void*>(ImageTown(g, size_t(townId)))); });
                break;
            case 4:
                if (heroId < 0) continue;
                h3::town::OpenFreelancersGuild(m, w, heroId);
                faulted = !Guarded([&] { ref::CallFast<void>(kDoFreelancersHero, static_cast<void*>(nmtest::HeroAt(g, heroId))); });
                break;
            default:
                if (heroId < 0) continue;
                h3::town::OpenBlackMarket(m, w, heroId, ourBlack.data());
                faulted = !Guarded([&] {
                    ref::CallFast<void>(kDoBlackMarket, static_cast<void*>(nmtest::HeroAt(g, heroId)),
                                        static_cast<void*>(imageBlack.data()));
                });
                break;
            }
            }
            if (!ok) return "-the market's entry not reproduced";
            if (faulted) return "the market's entry " + std::to_string(entry) + " faulted in the image";
            std::string d = CompareMarket(m, g, game, ourBlack.data(), imageBlack.data());
            if (!d.empty()) return "the market's entry " + std::to_string(entry) + ": " + d;
            if (!*ok) continue;  // a visitor was needed
            ++opened;
            if (m.hero < 0 && (m.window != h3::town::kTradeWindow && m.window != h3::town::kGiveWindow)) continue;
            // The window the player goes to (the entry's, or another by its tabs); doMarket opens it (the reset, the
            // give window's recipients).
            const int32_t window = r() % 4 == 0           ? int32_t(r() % 5)
                                   : entry == 2 || entry == 5 ? int32_t(2 + r() % 2)
                                   : entry == 3 || entry == 4 ? int32_t(r() % 3 ? 4 : 3)
                                                              : int32_t(r() % 2);
            if (m.hero < 0 && window >= 2) continue;
            m.window = window;
            // The sell window with a stack of a type past the creature table now and then (a hacked save; QR1-T10:
            // computeTradeRatios reads that row's gold cost): a type whose row ours knows.
            if (window == h3::town::kSellCreatureWindow && heroId >= 0 && r() % 3 == 0) {
                h3::game::HeroState& h = game.heroes[size_t(heroId)];
                const int slot = int(r() % 7);
                for (int tries = 0; tries < 50 && h.armyTypes[slot] >= 0; ++tries) {
                    const int32_t type = int32_t(150 + r() % 1200);
                    if (!h3::game::CreatureRowI32(s.tables, type, 0x38)) continue;
                    h.armyTypes[slot] = type;
                    nmtest::WriteHero(nmtest::HeroAt(g, heroId), h);
                    ++pastTableStacks;
                    break;
                }
            }
            *At<int32_t>(kMarketWindow) = window;
            h3::town::OpenWindow(m, w);
            g_marketOpen = MarketOpen{};
            if (!Guarded([&] { ref::CallCdecl<void>(kDoMarket); })) return "doMarket faulted in the image";
            if (!g_marketOpen.seen) return "doMarket did not open the window";
            if (g_marketOpen.selected != m.selected || g_marketOpen.left != m.left ||
                g_marketOpen.rightAmount != m.rightAmount || g_marketOpen.leftDenominated != m.leftDenominated ||
                g_marketOpen.backpack != m.backpackStart)
                return "doMarket's reset";
            if (m.window == h3::town::kGiveWindow) {
                if (g_marketOpen.recipientCount != m.recipientCount) return "doMarket's recipients";
                for (int k = 0; k < m.recipientCount; ++k)
                    if (g_marketOpen.recipients[size_t(k)] != m.recipients[size_t(k)]) return "doMarket's recipients";
            }
            *At<int32_t>(kMarketWindow) = window;  // doMarket leaves the exit id (0x7802) there
            ++windows[size_t(window)];
            // The window object.
            FakeWidget win;
            for (uint32_t off : {0x60u, 0x84u}) nmtest::Put32(win.p() + off, uint32_t(uintptr_t(widget.p())));
            if (window == h3::town::kGiveWindow) {
                nmtest::Put32(win.p() + 0x60, uint32_t(m.recipientCount));
                for (int k = 0; k < 7; ++k) nmtest::Put32(win.p() + 0x64 + 4 * k, uint32_t(m.recipients[size_t(k)]));
            }
            const bool scripted = r() % 3 != 0;
            const int steps = scripted ? 4 * int(1 + r() % 3) : int(3 + r() % 8);
            for (int step = 0; step < steps; ++step) {
                // Now and then the slider first (where the window has one).
                if (kSlider[window].eng && r() % 2 && m.maxTradeUnits > 0) {
                    const int32_t state = int32_t(r() % uint32_t(m.maxTradeUnits + 1));
                    h3::town::Slider(m, state);
                    if (!Guarded([&] { ref::CallFast<void>(kSlider[window], state, static_cast<void*>(win.p())); }))
                        return "the slider faulted in the image";
                }
                // A message the window understands, and ours.
                int32_t giftTo = -1;
                uint8_t giftHuman0 = 0;
                std::vector<std::pair<int32_t, std::vector<uint8_t>>> ourGiftSends;
                g_imageGiftSends.clear();
                uint32_t codeX = 0xc, codeY = 0;
                int ours = 0;
                bool execute = false, arrow = false;
                // Mostly a whole trade in order (what is given, what is received, the amount, the trade).
                const int kind = scripted ? (step % 4 == 0 ? 0 : step % 4 == 1 ? 4 : step % 4 == 2 ? 6 : 9)
                                          : int(r() % 10);
                const int32_t res = int32_t(r() % 7);
                const int32_t amount = m.rightAmount;
                const h3::game::HeroState* h = m.hero >= 0 ? &game.heroes[size_t(m.hero)] : nullptr;
                switch (window) {
                case h3::town::kTradeWindow:
                    if (kind < 3) { codeY = 0x1c + res; ours = h3::town::TradeSelectSell(m, w, res); }
                    else if (kind < 6) { codeY = 0x3f + res; ours = h3::town::TradeSelectBuy(m, w, res); }
                    else if (kind < 7) { codeX = 0xd; codeY = 7; h3::town::TradeMaximum(m); }
                    else { codeX = 0xd; codeY = 5; execute = true; ours = h3::town::TradeExecute(m, w); }
                    break;
                case h3::town::kGiveWindow:
                    if (kind < 3) { codeY = 0x1c + res; ours = h3::town::GiveSelectResource(m, w, res); }
                    else if (kind < 6) {
                        if (m.recipientCount == 0) continue;
                        const int32_t slot = int32_t(r() % uint32_t(m.recipientCount));
                        codeY = 0x46 + uint32_t(slot);
                        ours = h3::town::GiveSelectRecipient(m, w, slot);
                    } else if (kind < 7) { codeX = 0xd; codeY = 7; h3::town::GiveMaximum(m); }
                    else {
                        codeX = 0xd; codeY = 5; execute = true;
                        // One gift in two with g_remoteOn (a network game), the recipient human one time in two,
                        // the protocol the hot seat (3) or another (the giver: getLocalPlayerGamePos).
                        if (m.left >= 0 && m.left < m.recipientCount && giftStream() % 2 == 0) {
                            giftTo = m.recipients[size_t(m.left)];
                            if (giftTo >= 0 && giftTo < 8) {
                                giftHuman0 = game.players[size_t(giftTo)].human;
                                const uint8_t human = uint8_t(giftStream() % 2 ? 1 : giftHuman0);
                                game.players[size_t(giftTo)].human = human;
                                nmtest::PlayerAt(g, giftTo)[0xe2] = human;
                                const uint32_t protocol = giftStream() % 3 == 0 ? 3u : 0u;
                                *At<uint32_t>(kRemoteOn) = 1;
                                *At<uint32_t>(kMpNetProtocol) = protocol;
                                w.remoteOn = true;
                                w.mpProtocol = int32_t(protocol);
                                w.transmit = [&ourGiftSends](const std::vector<uint8_t>& msg, int32_t toWho) {
                                    ourGiftSends.push_back({toWho, msg});
                                };
                            } else {
                                giftTo = -1;
                            }
                        }
                        ours = h3::town::GiveExecute(m, w);
                    }
                    break;
                case h3::town::kBuyWindow:
                    if (kind < 4) { codeY = 0x1c + res; ours = h3::town::BuySelectResource(m, w, res); }
                    else if (kind < 7) {
                        const int32_t slot = int32_t(r() % 7);
                        if (m.artifacts[slot] < 0) continue;  // an empty slot reads the record before the table
                        codeY = 0x3f + uint32_t(slot);
                        ours = h3::town::BuySelectArtifact(m, w, slot);
                    } else { codeX = 0xd; codeY = 5; execute = true; ours = h3::town::BuyExecute(m, w); }
                    break;
                case h3::town::kSellArtifactWindow: {
                    if (kind < 3) { codeY = 0x3f + res; ours = h3::town::SellArtifactSelectResource(m, w, res); }
                    else if (kind < 7) {
                        const int32_t slot = int32_t(r() % 23);
                        const bool refused = slot >= 13 && slot <= 17;
                        if (!refused) {
                            const h3::game::HeroArtifact& a = slot < 18 ? h->bodyArtifacts[slot] : h->backpack[slot - 18];
                            if (a.id < 0 || (slot >= 18 && slot - 18 >= int8_t(h->backpackCount))) continue;
                        }
                        codeY = 0x6b + uint32_t(slot);
                        const std::optional<bool> sel = h3::town::SellArtifactSelectSlot(m, w, slot);
                        if (!sel) return "-sell artifact's slot not reproduced";
                        refusedSlots += !*sel;
                    } else if (kind < 8) {
                        if (m.selected < 0 || m.left < 0) continue;  // the arrows compute whatever is selected
                        arrow = true;
                        codeX = 0xd;
                        codeY = r() % 2 ? 0x83 : 0x82;
                        ours = h3::town::SellArtifactArrow(m, w, codeY == 0x83);
                    } else { codeX = 0xd; codeY = 5; execute = true; ours = h3::town::SellArtifactExecute(m, w); }
                    break;
                }
                default:
                    if (kind < 3) { codeY = 0x3f + res; ours = h3::town::SellCreatureSelectResource(m, w, res); }
                    else if (kind < 6) {
                        const int32_t slot = int32_t(r() % 7);
                        if (h->armyTypes[slot] < 0) continue;
                        codeY = 0x8b + uint32_t(slot);
                        ours = h3::town::SellCreatureSelectStack(m, w, slot);
                    } else if (kind < 7) { codeX = 0xd; codeY = 7; h3::town::SellCreatureMaximum(m); }
                    else { codeX = 0xd; codeY = 5; execute = true; ours = h3::town::SellCreatureExecute(m, w); }
                    break;
                }
                if (ours != 0)
                    return "-the market's message not reproduced (window " + std::to_string(window) + ", count " +
                           std::to_string(m.count) + ")";
                std::array<uint32_t, 12> msg = Message(0x200, codeX, codeY);
                if (!Guarded([&] { ref::CallThis<int>(kWindowHandler[window], static_cast<void*>(win.p()), static_cast<void*>(msg.data())); }))
                    return "window " + std::to_string(window) + " message " + std::to_string(codeY) + " faulted in the image";
                ++messages;
                if (giftTo >= 0) {  // the gift's messages, then the flags back
                    *At<uint32_t>(kRemoteOn) = savedRemoteOn.v;
                    *At<uint32_t>(kMpNetProtocol) = savedProtocol.v;
                    w.remoteOn = false;
                    w.mpProtocol = 0;
                    w.transmit = nullptr;
                    game.players[size_t(giftTo)].human = giftHuman0;
                    nmtest::PlayerAt(g, giftTo)[0xe2] = giftHuman0;
                    remoteGifts += int(ourGiftSends.size());
                    if (g_imageGiftSends != ourGiftSends)
                        return "the give window's gift to a remote human: the messages (" +
                               std::to_string(g_imageGiftSends.size()) + " vs " + std::to_string(ourGiftSends.size()) +
                               ")";
                }
                d = CompareMarket(m, g, game, ourBlack.data(), imageBlack.data());
                if (!d.empty())
                    return "window " + std::to_string(window) + " message " + std::to_string(codeX) + "/" +
                           std::to_string(codeY) + (arrow ? " (arrow)" : "") + ": " + d;
                if (execute) {
                    ++executed;
                    trades[size_t(window)] += amount != 0;
                    if (ourBlack != imageBlack) return "the black market's artifacts";
                    d = run.Compare(false);
                    if (!d.empty()) return "window " + std::to_string(window) + " trade: " + d;
                }
            }
            d = run.Compare(false);
            if (!d.empty()) return "window " + std::to_string(window) + ": " + d;
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d markets opened, windows %d/%d/%d/%d/%d, %d messages, %d executed (trades "
                "%d/%d/%d/%d/%d), %d untradeable slots\n",
                maps0, opened, windows[0], windows[1], windows[2], windows[3], windows[4], messages, executed, trades[0],
                trades[1], trades[2], trades[3], trades[4], refusedSlots);
    std::printf("  %d rounds with a hacked town list of every town (countMarkets' cap)\n", hackedTownLists);
    std::printf("  %d sell windows with a stack past the creature table\n", pastTableStacks);
    std::printf("  %d gifts to a human with g_remoteOn (CGiftMsg)\n", remoteGifts);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(opened > 100 && messages > 500);
    for (int k = 0; k < 5; ++k) CHECK(trades[size_t(k)] > 5);
    CHECK(remoteGifts > 0);
    CHECK_EQ(bad, 0);
}

// TH-G8: the five market windows over a grid: the window {trade resources, give resources to a player, buy an
// artifact, sell an artifact, sell creatures} x the market count 0..10 (g_marketCount: the efficiency row) x what is
// given 0..6 x what is received 0..6 (a resource, a recipient slot, a merchant's slot, a hero's artifact slot - worn
// 0..4 or backpack - or stack; stack 0 is the hero's only one) x the amount {0, 1, the maximum, the maximum + 1} (the
// buy window: the player's resource 0, 1 or plenty) = 10780 cases, every 4th unless H3_FULL. Each case opens the
// window (doMarket's reset), selects both sides, sets the slider (or Maximum), trades; the globals (the rate,
// leftDenominated, ratioInverted, maxTradeUnits, rightAmount) after every message and the whole game after the trade
// are compared.
TEST(Diff_TownMarketRates) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    Patches patches;
    patches.Entry(kBroadcast, reinterpret_cast<const void*>(&NoBroadcast));
    patches.Entry(kNormalDialog, reinterpret_cast<const void*>(&CountDialog));
    patches.Entry(kPopupHandler, reinterpret_cast<const void*>(&NoPopup));
    patches.Entry(kSetPointer, reinterpret_cast<const void*>(&NoOp2));
    patches.Entry(kShowPointer, reinterpret_cast<const void*>(&NoOp1));
    for (int k = 0; k < 5; ++k) {
        patches.Entry(kWindowUpdate[k], reinterpret_cast<const void*>(&NoOp1));
        patches.Entry(kWindowCtor[k], reinterpret_cast<const void*>(&FakeMarketWindow));
    }
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    nmtest::Saved<uint32_t> savedManager{kWindowManager};
    nmtest::Saved<uint32_t> savedTownManager{kTownManager};
    nmtest::Saved<uint32_t> savedMouse{kMouseManager};
    FakeWidget manager, townManager, mouse, widget;
    g_fakeWindowManager = manager.p();
    *At<uint32_t>(kWindowManager) = uint32_t(uintptr_t(manager.p()));
    *At<uint32_t>(kTownManager) = uint32_t(uintptr_t(townManager.p()));
    *At<uint32_t>(kMouseManager) = uint32_t(uintptr_t(mouse.p()));
    uint8_t* g = s.ls->g;
    NewMapGame game;
    constexpr int kGrid = 5 * 11 * 7 * 7 * 4;
    const int step = test::Full() ? 1 : 4;
    int bad = 0, maps0 = 0, next = 0, cases = 0, messages = 0, noHero = 0, emptySide = 0, garrisonHeroes = 0;
    int sales = 0, passed = 0, fixed = 0;
    std::array<int, 5> trades{};
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 8833, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        for (int op = 0; op < 120 && next * step < kGrid; ++op) {
            const int c = GoldenCell(next, kGrid);
            ++next;
            const int window = c % 5, count = c / 5 % 11, a = c / 55 % 7, b = c / 385 % 7, amountKind = c / 2695 % 4;
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            rd.local = r() % 2 ? rd.p : rd.local;
            *At<int32_t>(nmtest::nm::kCurrentPlayer) = rd.local;
            SetCurrent(g, rd.p);
            PlayerState& ps = game.players[size_t(rd.p)];
            for (int k = 0; k < 7; ++k) {
                ps.resources[size_t(k)] = int32_t(r() % (k == 6 ? 30000u : 60u));
                if (window == h3::town::kBuyWindow && k == a)
                    ps.resources[size_t(k)] = amountKind == 0 ? 0 : amountKind == 1 ? 1 : (k == 6 ? 200000 : 400);
                nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x9c + 4 * k, uint32_t(ps.resources[size_t(k)]));
            }
            for (int k = 0; k < 8; ++k) {
                game.isDead[size_t(k)] = uint8_t(r() % 6 == 0);
                g[0x1f636 + k] = game.isDead[size_t(k)];
            }
            for (int k = 0; k < 7; ++k) {
                game.merchant[size_t(k)] = int32_t(7 + r() % 134);
                std::memcpy(g + 0x1f664 + 4 * k, &game.merchant[size_t(k)], 4);
            }
            int32_t heroId = -1;
            for (int k = 0; k < ps.heroCount && k < 8 && heroId < 0; ++k) heroId = ps.heroes[size_t(k)];
            if (heroId < 0 && window >= 2) {
                ++noHero;
                continue;
            }
            if (heroId >= 0) {
                h3::game::HeroState& h = game.heroes[size_t(heroId)];
                for (int k = 0; k < 7; ++k) {
                    h.armyTypes[k] = SomeCreature(av.stats, r);
                    static const int32_t kStack[] = {1, 2, 7, 100, 32767};
                    h.armyCounts[k] = kStack[r() % 5];
                }
                if (window == h3::town::kSellCreatureWindow && b == 0)  // the hero's only stack
                    for (int k = 1; k < 7; ++k) h.armyTypes[k] = -1, h.armyCounts[k] = 0;
                const h3::game::HeroWorld hw = HeroWorldOf(game, false);
                for (int k = 0; k < 5; ++k)
                    if (h.bodyArtifacts[k].id < 0)
                        h3::game::EquipArtifact(h, {int32_t(7 + r() % 134), -1}, k, s.tables, hw);
                while (h.backpackCount < 2) h3::game::AddToBackpack(h, {int32_t(7 + r() % 134), -1});
                nmtest::WriteHero(nmtest::HeroAt(g, heroId), h);
            }
            h3::map::OwnedArtifactContext oc;
            const h3::game::HeroWorld hw = HeroWorldOf(game, false);
            oc.tables = &s.tables;
            oc.world = &hw;
            oc.players = &game.players;
            oc.header = &game.map.header;
            oc.isDead = &game.isDead;
            oc.activePlayerSet = true;
            oc.currentPlayer = rd.local;
            rd.oc.tables = &s.tables;  // (rd.look: with HD+.MapRules a Speculum bought sees at once)
            rd.oc.townConstants = &s.townConsts;
            rd.oc.localPlayer = rd.local;
            oc.bigCampaignIndex = game.bigCampaignIndex;
            oc.campaignMapIndex = game.campaignMapIndex;
            h3::town::MarketWorld w;
            w.game = &game;
            w.currentPlayer = rd.p;
            w.localPlayer = rd.local;
            w.localGamePos = *At<int32_t>(ref::Addr{0x6995a4, 0x6985cc});
            w.tables = &s.tables;
            w.artifacts = &oc;
            h3::town::Market m;
            m.count = count;
            m.hero = window >= 2 ? heroId : -1;
            m.artifacts = game.merchant.data();
            m.window = window;
            m.source = window == h3::town::kBuyWindow ? h3::town::kMarketplace : int32_t(r() % 2);
            PutMarket(m);
            *At<uint32_t>(kMarketHero) = m.hero < 0 ? 0u : uint32_t(uintptr_t(nmtest::HeroAt(g, m.hero)));
            *At<uint32_t>(kMarketArtifacts) = uint32_t(uintptr_t(g + 0x1f664));
            h3::town::OpenWindow(m, w);
            g_marketOpen = MarketOpen{};
            if (!Guarded([&] { ref::CallCdecl<void>(kDoMarket); })) return "doMarket faulted in the image";
            if (!g_marketOpen.seen) return "doMarket did not open the window";
            if (const std::string sd = run.Compare(false); !sd.empty())
                return "case " + std::to_string(c) + " (window " + std::to_string(window) + "): before the trade: " + sd;
            *At<int32_t>(kMarketWindow) = window;
            FakeWidget win;
            for (uint32_t off : {0x60u, 0x84u}) nmtest::Put32(win.p() + off, uint32_t(uintptr_t(widget.p())));
            if (window == h3::town::kGiveWindow) {
                nmtest::Put32(win.p() + 0x60, uint32_t(m.recipientCount));
                for (int k = 0; k < 7; ++k) nmtest::Put32(win.p() + 0x64 + 4 * k, uint32_t(m.recipients[size_t(k)]));
                if (m.recipientCount == 0) {
                    ++emptySide;
                    continue;
                }
            }
            const std::string at = "case " + std::to_string(c) + " (window " + std::to_string(window) + ", count " +
                                   std::to_string(count) + ", " + std::to_string(a) + " -> " + std::to_string(b) +
                                   ", amount " + std::to_string(amountKind) + ")";
            // One message on both sides; "" or a failure.
            auto send = [&](uint32_t codeX, uint32_t codeY) -> std::string {
                std::array<uint32_t, 12> msg = Message(0x200, codeX, codeY);
                if (!Guarded([&] { ref::CallThis<int>(kWindowHandler[window], static_cast<void*>(win.p()), static_cast<void*>(msg.data())); }))
                    return at + ": message " + std::to_string(codeY) + " faulted in the image";
                ++messages;
                const std::string d = CompareMarket(m, g, game, nullptr, nullptr);
                return d.empty() ? d : at + ": message " + std::to_string(codeX) + "/" + std::to_string(codeY) + ": " + d;
            };
            auto slider = [&](int32_t state) -> std::string {
                h3::town::Slider(m, state);
                if (!Guarded([&] { ref::CallFast<void>(kSlider[window], state, static_cast<void*>(win.p())); }))
                    return at + ": the slider faulted in the image";
                return {};
            };
            // The amount: the slider 0 / 1 / Maximum / the maximum + 1 (the windows with one).
            auto amount = [&](void (*maximum)(h3::town::Market&)) -> std::string {
                if (amountKind == 2) {
                    maximum(m);
                    return send(0xd, 7);
                }
                const int32_t v = amountKind == 0 ? 0 : amountKind == 1 ? 1 : m.maxTradeUnits + 1;
                return slider(v);
            };
            std::string d;
            int ours = 0;
            int32_t nearEnd = -1, nearBefore = 0;
            const int32_t localPosWas = w.localGamePos;
            auto setNearEnd = [&](int32_t value, int32_t local) {
                game.players[size_t(rd.p)].resources[size_t(nearEnd)] = value;
                nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x9c + 4 * nearEnd, uint32_t(value));
                *At<int32_t>(ref::Addr{0x6995a4, 0x6985cc}) = w.localGamePos = local;
            };
            const h3::game::HeroState* h = heroId >= 0 ? &game.heroes[size_t(heroId)] : nullptr;
            switch (window) {
            case h3::town::kTradeWindow:
                if ((ours = h3::town::TradeSelectSell(m, w, a)) != 0) { ++skipped["trade sell, count " + std::to_string(count) + ", window " + std::to_string(window)]; if (const std::string sd = run.Compare(false); !sd.empty()) return at + ": after the skip: " + sd; continue; }
                if ((d = send(0xc, 0x1c + uint32_t(a))).size()) return d;
                if ((ours = h3::town::TradeSelectBuy(m, w, b)) != 0) { ++skipped["trade buy, count " + std::to_string(count) + ", window " + std::to_string(window)]; if (const std::string sd = run.Compare(false); !sd.empty()) return at + ": after the skip: " + sd; continue; }
                if ((d = send(0xc, 0x3f + uint32_t(b))).size()) return d;
                if ((d = amount(&h3::town::TradeMaximum)).size()) return d;
                trades[0] += m.rightAmount != 0;
                ours = h3::town::TradeExecute(m, w);
                break;
            case h3::town::kGiveWindow: {
                const int32_t slot = b % m.recipientCount;
                if ((ours = h3::town::GiveSelectResource(m, w, a)) != 0) { ++skipped["give resource, count " + std::to_string(count) + ", window " + std::to_string(window)]; if (const std::string sd = run.Compare(false); !sd.empty()) return at + ": after the skip: " + sd; continue; }
                if ((d = send(0xc, 0x1c + uint32_t(a))).size()) return d;
                if ((ours = h3::town::GiveSelectRecipient(m, w, slot)) != 0) { ++skipped["give recipient, count " + std::to_string(count) + ", window " + std::to_string(window)]; if (const std::string sd = run.Compare(false); !sd.empty()) return at + ": after the skip: " + sd; continue; }
                if ((d = send(0xc, 0x46 + uint32_t(slot))).size()) return d;
                if ((d = amount(&h3::town::GiveMaximum)).size()) return d;
                trades[1] += m.rightAmount != 0;
                ours = h3::town::GiveExecute(m, w);
                break;
            }
            case h3::town::kBuyWindow:
                if ((ours = h3::town::BuySelectResource(m, w, a)) != 0) { ++skipped["buy resource, count " + std::to_string(count) + ", window " + std::to_string(window)]; if (const std::string sd = run.Compare(false); !sd.empty()) return at + ": after the skip: " + sd; continue; }
                if ((d = send(0xc, 0x1c + uint32_t(a))).size()) return d;
                if ((ours = h3::town::BuySelectArtifact(m, w, b)) != 0) { ++skipped["buy artifact, count " + std::to_string(count) + ", window " + std::to_string(window)]; if (const std::string sd = run.Compare(false); !sd.empty()) return at + ": after the skip: " + sd; continue; }
                if ((d = send(0xc, 0x3f + uint32_t(b))).size()) return d;
                trades[2] += m.rightAmount != 0;
                ours = h3::town::BuyExecute(m, w);
                break;
            case h3::town::kSellArtifactWindow: {
                const int32_t slot = b < 5 && h->bodyArtifacts[b].id >= 0 ? b : 18 + b % 2;  // (an occupied slot: worn or the backpack's first two)
                if ((ours = h3::town::SellArtifactSelectResource(m, w, a)) != 0) { ++skipped["sell artifact resource, count " + std::to_string(count) + ", window " + std::to_string(window)]; if (const std::string sd = run.Compare(false); !sd.empty()) return at + ": after the skip: " + sd; continue; }
                if ((d = send(0xc, 0x3f + uint32_t(a))).size()) return d;
                const std::optional<bool> sel = h3::town::SellArtifactSelectSlot(m, w, slot);
                if (!sel) { ++skipped["sell artifact slot, count " + std::to_string(count) + ", window " + std::to_string(window)]; if (const std::string sd = run.Compare(false); !sd.empty()) return at + ": after the skip: " + sd; continue; }
                if ((d = send(0xc, 0x6b + uint32_t(slot))).size()) return d;
                trades[3] += m.rightAmount != 0;
                // SoD_SP's FixResourcesOverflow (0x1000e3d0): two sales of three pass 2^31, one of them by a player that is
                // not the local one (no fix there); the resource and g_localGamePos are put back after the compare.
                if (++sales % 3 && m.left >= 0 && m.left < 7 && m.ratioInverted) {
                    nearEnd = m.left, nearBefore = game.players[size_t(rd.p)].resources[size_t(m.left)];
                    setNearEnd(0x7fffffff - m.giveQuantity / 2, sales % 3 == 1 ? rd.p : (rd.p + 1) % 8);
                }
                ours = h3::town::SellArtifactExecute(m, w);
                break;
            }
            default:
                if ((ours = h3::town::SellCreatureSelectResource(m, w, a)) != 0) { ++skipped["sell creature resource, count " + std::to_string(count) + ", window " + std::to_string(window)]; if (const std::string sd = run.Compare(false); !sd.empty()) return at + ": after the skip: " + sd; continue; }
                if ((d = send(0xc, 0x3f + uint32_t(a))).size()) return d;
                if (h->armyTypes[b] < 0) {
                    ++emptySide;
                    continue;
                }
                if ((ours = h3::town::SellCreatureSelectStack(m, w, b)) != 0) { ++skipped["sell creature stack, count " + std::to_string(count) + ", window " + std::to_string(window)]; if (const std::string sd = run.Compare(false); !sd.empty()) return at + ": after the skip: " + sd; continue; }
                if ((d = send(0xc, 0x8b + uint32_t(b))).size()) return d;
                if ((d = amount(&h3::town::SellCreatureMaximum)).size()) return d;
                trades[4] += m.rightAmount != 0;
                ours = h3::town::SellCreatureExecute(m, w);
                break;
            }
            if (ours != 0) return "-the trade not reproduced";  // (ours changed the game before refusing: the map ends)
            if ((d = send(0xd, 5)).size()) return d;
            ++cases;
            d = run.Compare(false);
            if (!d.empty()) return at + ": the trade: " + d;
            if (nearEnd >= 0) {
                ++passed;
                fixed += game.players[size_t(rd.p)].resources[size_t(nearEnd)] == 0x7fffffff;
                setNearEnd(nearBefore, localPosWas);
            }
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d cases of %d (%d without a hero, %d without a recipient or stack), %d "
                "messages, trades with an amount %d/%d/%d/%d/%d\n  %d artifact sales past 2^31, %d set to 2^31 - 1\n",
                maps0, cases, (kGrid + step - 1) / step, noHero, emptySide, messages, trades[0], trades[1], trades[2],
                trades[3], trades[4], passed, fixed);
    CHECK(passed > 10);
    CHECK_EQ(fixed > 0, h3::mod::SodSp(&h3::mod::Options::SodSp::fixResourcesOverflow) && !h3::mod::Multiplayer());
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(next * step >= kGrid);
    for (int k = 0; k < 5; ++k) CHECK(trades[size_t(k)] > 5);
    CHECK_EQ(bad, 0);
}

namespace {

constexpr ref::Addr kDoBlacksmith = {0x5d2130, 0};       // fastcall doBlacksmith(heroId, townType)
constexpr ref::Addr kBlacksmithCtor = {0x5d1760, 0};     // thiscall TBlacksmithWindow::TBlacksmithWindow(hero, type)
constexpr ref::Addr kMageGuildClick = {0x5ce960, 0};     // thiscall townManager::handleMageGuildClick()
constexpr ref::Addr kMageGuildCtor = {0x5ccd80, 0};      // thiscall TMageGuildWindow::TMageGuildWindow()
constexpr ref::Addr kSetupMage = {0x5d72f0, 0};          // thiscall townManager::setupMage(heroWindow*)
constexpr ref::Addr kResourceDisplayCtor = {0x558df0, 0};  // thiscall TResourceDisplay::TResourceDisplay(window, x)
constexpr ref::Addr kResourceDisplayUpdate = {0x559170, 0};  // thiscall TResourceDisplay::update(a, b)
constexpr ref::Addr kUpdateScreen = {0x603190, 0};       // thiscall windowManager::updateScreen(x, y, w, h)
constexpr ref::Addr kGiveSpells = {0x5be430, 0};         // thiscall town::giveSpells(hero*)
constexpr ref::Addr kInCampaign = {0x69779c, 0};         // u8
constexpr ref::Addr kBlacksmithArtifacts = {0x6aaa60, 0};  // g_blacksmithArtifacts: {artifact, -1}[9]

int32_t g_dialogChoice = 0;
void __fastcall ChooseDialog(const char*, int, int, int, int, int, int, int, int, int, int, int) {
    ++g_dialogs;
    nmtest::Put32(g_fakeWindowManager + 0x38, uint32_t(g_dialogChoice));
}
void __fastcall NoOp4(void*, void*, int, int, int, int) {}
int32_t g_modalChoice = 0;
void __fastcall ModalChoice(void*, void*, int) { nmtest::Put32(g_fakeWindowManager + 0x38, uint32_t(g_modalChoice)); }
const void* g_serviceVtable[8] = {reinterpret_cast<const void*>(&NoOp1), reinterpret_cast<const void*>(&NoOp1),
                                  reinterpret_cast<const void*>(&NoOp1), reinterpret_cast<const void*>(&NoOp1),
                                  reinterpret_cast<const void*>(&NoOp1), reinterpret_cast<const void*>(&NoOp3),
                                  reinterpret_cast<const void*>(&ModalChoice), reinterpret_cast<const void*>(&NoOp1)};
void* __fastcall FakeService0(void* self, void*) {
    *static_cast<const void**>(self) = g_serviceVtable;
    return self;
}
void* __fastcall FakeService2(void* self, void*, int, int) {
    *static_cast<const void**>(self) = g_serviceVtable;
    return self;
}

}  // namespace

// The town's services: doBlacksmith after its window (bought or not, for the local human or not; the machines of
// every town type, the hero with or without the machine) and handleMageGuildClick with the spellbook's prompt (bought,
// declined, too poor, the campaign refusal) followed by the town's giveSpells, on random heroes, gold and guilds.
TEST(Diff_TownServices) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    {
        const h3::town::ServicesWorld defaults;
        for (int k = 0; k < 9; ++k)
            CHECK_EQ(At<int32_t>(ref::Addr{0x642ea0, 0})[k], defaults.blacksmithMachines[size_t(k)]);
    }
    nmtest::Session session(s);
    Patches patches;
    patches.Entry(kBroadcast, reinterpret_cast<const void*>(&NoBroadcast));
    patches.Entry(kNormalDialog, reinterpret_cast<const void*>(&ChooseDialog));
    patches.Entry(kCheckEndGame, reinterpret_cast<const void*>(&ImageEndGame));
    patches.Entry(kBlacksmithCtor, reinterpret_cast<const void*>(&FakeService2));
    patches.Entry(kMageGuildCtor, reinterpret_cast<const void*>(&FakeService0));
    patches.Entry(kSetupMage, reinterpret_cast<const void*>(&NoOp1));
    patches.Entry(kResourceDisplayCtor, reinterpret_cast<const void*>(&FakeService2));
    patches.Entry(kResourceDisplayUpdate, reinterpret_cast<const void*>(&NoOp2));
    patches.Entry(kUpdateScreen, reinterpret_cast<const void*>(&NoOp4));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    nmtest::Saved<uint32_t> savedManager{kWindowManager};
    nmtest::Saved<uint8_t> savedCampaign{kInCampaign};
    FakeTownTexts texts;  // g_townCommand[31]: the bought machine's message
    FakeWidget manager, townManager;
    g_fakeWindowManager = manager.p();
    *At<uint32_t>(kWindowManager) = uint32_t(uintptr_t(manager.p()));
    {  // g_blacksmithArtifacts as the CRT initializer leaves it (the stand does not run it)
        const h3::town::ServicesWorld defaults;
        for (int k = 0; k < 9; ++k) {
            At<int32_t>(kBlacksmithArtifacts)[2 * k] = defaults.blacksmithArtifacts[size_t(k)];
            At<int32_t>(kBlacksmithArtifacts)[2 * k + 1] = -1;
        }
    }
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, smiths = 0, machines = 0, guilds = 0, garrisonHeroes = 0;
    std::array<int, 5> offers{};
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 8191, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        const int rounds = test::Full() ? 12 : 5;
        for (int round = 0; round < rounds; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            if (r() % 4) {
                rd.local = rd.p;
                *At<int32_t>(nmtest::nm::kCurrentPlayer) = rd.p;
            }
            SetCurrent(g, rd.p);
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) return prep;
            PlayerState& ps = game.players[size_t(rd.p)];
            const bool localHuman = r() % 5 != 0;
            ps.human = uint8_t(localHuman ? 1 : r() % 2);
            uint8_t* pe = nmtest::PlayerAt(g, rd.p);
            pe[0xe2] = ps.human;
            pe[0xe1] = uint8_t(localHuman);
            if (r() % 3 == 0) {
                ps.resources[6] = int32_t(r() % 3000);
                nmtest::Put32(pe + 0xb4, uint32_t(ps.resources[6]));
            }
            std::vector<int32_t> heroes;
            for (int k = 0; k < ps.heroCount && k < 8; ++k)
                if (ps.heroes[size_t(k)] >= 0) heroes.push_back(ps.heroes[size_t(k)]);
            const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
            if (pt.count <= 0) continue;
            const int32_t townId = pt.towns[r() % uint32_t(pt.count)];
            TownState& t = game.towns[size_t(townId)];
            h3::map::OwnedArtifactContext oc;
            const h3::game::HeroWorld hw = HeroWorldOf(game, false);
            oc.tables = &s.tables;
            oc.world = &hw;
            oc.players = &game.players;
            oc.header = &game.map.header;
            oc.isDead = &game.isDead;
            oc.activePlayerSet = true;
            oc.currentPlayer = rd.local;
            rd.oc.tables = &s.tables;  // (rd.look: with HD+.MapRules a Speculum bought sees at once)
            rd.oc.townConstants = &s.townConsts;
            rd.oc.localPlayer = rd.local;
            oc.bigCampaignIndex = game.bigCampaignIndex;
            oc.campaignMapIndex = game.campaignMapIndex;
            h3::town::ServicesWorld w;
            w.game = &game;
            w.buy = &rd.buy;
            w.artifacts = &oc;
            w.currentPlayer = rd.p;
            w.currentLocalHuman = localHuman && ps.human;
            w.localPlayer = rd.local;
            w.inCampaign = r() % 4 == 0;
            *At<uint8_t>(kInCampaign) = uint8_t(w.inCampaign);
            game.campaign = game.start.campaign = w.inCampaign;  // the model's mirror of the global

            // The blacksmith (a hero of the player, now and then none).
            {
                const int32_t hero = heroes.empty() || r() % 6 == 0 ? -1 : heroes[r() % heroes.size()];
                const int32_t type = int32_t(r() % 9);
                if (hero >= 0 && r() % 3 == 0)  // the hero has the machine already
                    h3::game::AddToBackpack(game.heroes[size_t(hero)], {w.blacksmithArtifacts[size_t(type)], -1});
                if (hero >= 0) nmtest::WriteHero(nmtest::HeroAt(g, hero), game.heroes[size_t(hero)]);
                const bool bought = r() % 3 != 0;
                if (h3::town::Blacksmith(w, hero, type, bought) != 0) {
                    ++skipped["the blacksmith not reproduced"];
                    return "-the blacksmith";
                }
                g_modalChoice = bought ? 0x7802 : 0x7801;
                const int endsBefore = g_imageEnds;
                if (!Guarded([&] { ref::CallFast<void>(kDoBlacksmith, hero, type); }))
                    return "doBlacksmith faulted in the image";
                if (g_imageEnds != endsBefore) return "doBlacksmith: the image ended the game";
                ++smiths;
                machines += bought && hero >= 0 && w.currentLocalHuman;
                const std::string d = run.Compare(false);
                if (!d.empty()) return "doBlacksmith(" + std::to_string(hero) + ", " + std::to_string(type) + "): " + d;
            }
            // The mage guild: the visitor or the garrison hero, the spellbook now and then taken away.
            {
                if (!heroes.empty() && t.visitingHero < 0 && r() % 2) {
                    t.visitingHero = heroes[r() % heroes.size()];
                    nmtest::WriteTown(g, size_t(townId), t);
                }
                const int32_t hid = t.visitingHero != -1 ? t.visitingHero : t.garrisonHero;
                if (hid >= 0 && r() % 2) {
                    h3::game::HeroState& h = game.heroes[size_t(hid)];
                    if (h.bodyArtifacts[17].id == 0) h3::map::RemoveArtifact(h, 17, s.tables);
                    nmtest::WriteHero(nmtest::HeroAt(g, hid), h);
                }
                if (r() % 3 == 0) {  // mage guild levels
                    t.built |= h3::game::BuildingBit(int(r() % 5));
                    t.builtIncluded = t.built;
                    for (int b = 0; b < h3::game::kBuildingCount; ++b)
                        if (t.built & h3::game::BuildingBit(b))
                            t.builtIncluded |= s.townConsts.included[t.type * h3::game::kBuildingCount + b];
                    for (int lv = 4; lv >= 0; --lv)
                        if (t.builtIncluded & h3::game::BuildingBit(lv)) {
                            t.mageLevel = int8_t(lv + 1);
                            break;
                        }
                    nmtest::WriteTown(g, size_t(townId), t);
                }
                const bool accept = r() % 4 != 0;
                const std::optional<h3::town::SpellbookOffer> offer = h3::town::MageGuild(w, townId, accept);
                if (!offer) return "-the mage guild not reproduced";
                g_dialogChoice = accept ? 0x7805 : 0x7806;
                nmtest::Put32(townManager.p() + 0x38, uint32_t(uintptr_t(ImageTown(g, size_t(townId)))));
                nmtest::Put32(townManager.p() + 0x140, 0);
                nmtest::Put32(townManager.p() + 0x1b0, 0);
                if (!Guarded([&] {
                        ref::CallThis<void>(kMageGuildClick, static_cast<void*>(townManager.p()));
                        ref::CallThis<void>(kGiveSpells, static_cast<void*>(ImageTown(g, size_t(townId))), nullptr);
                    }))
                    return "handleMageGuildClick faulted in the image";
                ++guilds;
                ++offers[size_t(*offer)];
                const std::string d = run.Compare(false);
                if (!d.empty()) return "the mage guild of town " + std::to_string(townId) + ": " + d;
            }
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d blacksmiths (%d machines bought), %d mage guilds (spellbook: none %d, "
                "refused %d, too poor %d, declined %d, bought %d)\n",
                maps0, smiths, machines, guilds, offers[0], offers[1], offers[2], offers[3], offers[4]);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(smiths > 100 && machines > 20 && guilds > 100 && offers[4] > 10 && offers[3] > 3);
    CHECK_EQ(bad, 0);
}

namespace {

constexpr ref::Addr kDoCommand = {0x5d5010, 0};        // thiscall townManager::doCommand(cmd, isGarrison, window)
constexpr ref::Addr kSetArmyCommand = {0x5c7800, 0};   // thiscall townManager::setArmyCommand(split, joinDialog)
constexpr ref::Addr kSelectArmyCall = {0x5c8480, 0};   // thiscall townManager::selectArmy(strip*, slot, joinDialog)
constexpr ref::Addr kStripDraw = {0x5aa090, 0};        // thiscall strip::draw(creature)
constexpr ref::Addr kManagerBroadcast = {0x602930, 0};  // thiscall windowManager::broadcastMessage(id, x, y, extra)
constexpr ref::Addr kNewStrips = {0x5c7210, 0};        // thiscall townManager::newStrips()
constexpr ref::Addr kSplitCtor = {0x449460, 0};        // thiscall TSplitWindow::TSplitWindow(x, y, creature)

int g_selectArmies = 0;
void __fastcall CountSelectArmy(void*, void*, void*, int, int) { ++g_selectArmies; }
void __fastcall NoOp0(void*, void*) {}
int32_t g_splitChoice = 0, g_splitReturn = 0x7802;
uint8_t* g_splitWindow = nullptr;
void __fastcall SplitModal(void* self, void*, int) {
    g_splitWindow = static_cast<uint8_t*>(self);
    nmtest::Put32(static_cast<uint8_t*>(self) + 0x74, uint32_t(g_splitChoice));
    nmtest::Put32(g_fakeWindowManager + 0x38, uint32_t(g_splitReturn));
}
const void* g_splitVtable[8] = {reinterpret_cast<const void*>(&NoOp1), reinterpret_cast<const void*>(&NoOp1),
                                reinterpret_cast<const void*>(&NoOp1), reinterpret_cast<const void*>(&NoOp1),
                                reinterpret_cast<const void*>(&NoOp1), reinterpret_cast<const void*>(&NoOp3),
                                reinterpret_cast<const void*>(&SplitModal), reinterpret_cast<const void*>(&NoOp1)};
uint8_t* g_splitEntry = nullptr;
void* __fastcall FakeSplitWindow(void* self, void*, int, int, int) {
    *static_cast<const void**>(self) = g_splitVtable;
    nmtest::Put32(static_cast<uint8_t*>(self) + 0x68, uint32_t(uintptr_t(g_splitEntry)));
    return self;
}

}  // namespace

// The town screen's strips: setArmyCommand's choice for random clicks (the restricted last stack, other owners) and
// doCommand's merge, swap and split (with a random amount, accepted or not) between the garrison (town::getArmy) and
// the visitor's army, and the hero commands (into the garrison, out of it, the swap) with their refusals.
TEST(Diff_TownStrips) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    Patches patches;
    patches.Entry(kBroadcast, reinterpret_cast<const void*>(&NoBroadcast));
    patches.Entry(kNormalDialog, reinterpret_cast<const void*>(&CountDialog));
    patches.Entry(kStripDraw, reinterpret_cast<const void*>(&NoOp1));
    patches.Entry(kManagerBroadcast, reinterpret_cast<const void*>(&NoOp4));
    patches.Entry(kNewStrips, reinterpret_cast<const void*>(&NoOp0));
    patches.Entry(kSplitCtor, reinterpret_cast<const void*>(&FakeSplitWindow));
    patches.Entry(kSelectArmyCall, reinterpret_cast<const void*>(&CountSelectArmy));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    nmtest::Saved<uint32_t> savedManager{kWindowManager};
    FakeTownTexts texts;  // setArmyCommand's status line
    FakeWidget manager, townManager, garrisonStrip, heroStrip, entry;
    g_fakeWindowManager = manager.p();
    g_splitEntry = entry.p();
    *At<uint32_t>(kWindowManager) = uint32_t(uintptr_t(manager.p()));
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, clicks = 0, merges = 0, swaps = 0, splits = 0, heroMoves = 0, refusals = 0,
        garrisonHeroes = 0;
    std::array<int, 7> commands{};
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 9311, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        const int rounds = test::Full() ? 14 : 6;
        for (int round = 0; round < rounds; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            if (r() % 4) {
                rd.local = rd.p;
                *At<int32_t>(nmtest::nm::kCurrentPlayer) = rd.p;
            }
            SetCurrent(g, rd.p);
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) return prep;
            PlayerState& ps = game.players[size_t(rd.p)];
            const bool localHuman = r() % 6 != 0;
            ps.human = uint8_t(localHuman);
            uint8_t* pe = nmtest::PlayerAt(g, rd.p);
            pe[0xe2] = ps.human;
            pe[0xe1] = uint8_t(localHuman);
            const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
            if (pt.count <= 0) continue;
            const int32_t townId = pt.towns[r() % uint32_t(pt.count)];
            TownState& t = game.towns[size_t(townId)];
            // A visitor: a hero of the player not in a town's slot.
            std::vector<int32_t> free;
            for (int k = 0; k < ps.heroCount && k < 8; ++k) {
                const int32_t id = ps.heroes[size_t(k)];
                bool used = false;
                for (const TownState& o : game.towns) used |= o.garrisonHero == id || o.visitingHero == id;
                if (id >= 0 && !used) free.push_back(id);
            }
            if (t.visitingHero < 0 && !free.empty() && r() % 4) t.visitingHero = free[r() % free.size()];
            if (t.visitingHero >= 0) {
                h3::game::HeroState& v = game.heroes[size_t(t.visitingHero)];
                const std::optional<h3::town::ArmyRef> g0 = h3::town::TownArmy(game, t);
                for (int k = 0; k < 7; ++k) {
                    if (r() % 2) continue;
                    v.armyTypes[k] = r() % 4 == 0 ? -1 : SomeCreature(av.stats, r);
                    if (g0 && r() % 2) v.armyTypes[k] = g0->types[r() % 7];  // the garrison's creatures (merges)
                    v.armyCounts[k] = v.armyTypes[k] == -1 ? 0 : int32_t(1 + r() % (r() % 8 ? 50 : 60000));
                }
                {  // A crafted save (uitest6, its own stream): a stack of a type past 150 with no creatures, or of
                   // type -2 with creatures (setArmyCommand / setCommandAndText / selectArmy name them through
                   // getArmyName's "" arm; strip::drawIcons skips the first and draws the second as frame 0).
                    std::mt19937 rh(uint32_t(maps0) * 31337u + uint32_t(round) * 7u + 11u);
                    if (rh() % 5 == 0) {
                        const int k = int(rh() % 7);
                        if (rh() % 2) v.armyTypes[k] = int32_t(151 + rh() % 2000), v.armyCounts[k] = -int32_t(rh() % 3);
                        else v.armyTypes[k] = -2, v.armyCounts[k] = int32_t(1 + rh() % 40);
                    }
                }
                nmtest::WriteHero(nmtest::HeroAt(g, t.visitingHero), v);
            }
            nmtest::WriteTown(g, size_t(townId), t);
            const std::optional<h3::town::ArmyRef> garrisonArmy = h3::town::TownArmy(game, t);
            if (!garrisonArmy) return "-town::getArmy";
            uint8_t* it = ImageTown(g, size_t(townId));
            uint8_t* garrisonImage = t.garrisonHero >= 0 ? nmtest::HeroAt(g, t.garrisonHero) + 0x91 : it + 0xe0;
            h3::town::ArmyRef heroArmy{};
            uint8_t* heroImage = nullptr;
            if (t.visitingHero >= 0) {
                heroArmy = {game.heroes[size_t(t.visitingHero)].armyTypes, game.heroes[size_t(t.visitingHero)].armyCounts};
                heroImage = nmtest::HeroAt(g, t.visitingHero) + 0x91;
            }
            const int32_t owner = t.owner;
            nmtest::Put32(townManager.p() + 0x38, uint32_t(uintptr_t(it)));
            nmtest::Put32(garrisonStrip.p() + 0x28, uint32_t(r() % 8 == 0 ? (owner + 1) % 8 : owner));
            nmtest::Put32(garrisonStrip.p() + 0x6c, uint32_t(uintptr_t(garrisonImage)));
            nmtest::Put32(heroStrip.p() + 0x28, uint32_t(owner));
            nmtest::Put32(heroStrip.p() + 0x6c, uint32_t(uintptr_t(heroImage)));
            const int steps = int(2 + r() % 6);
            for (int step = 0; step < steps; ++step) {
                const int kind = int(r() % 12);
                if (kind < 10) {  // a click: setArmyCommand, then doCommand when it gives a command
                    const bool srcHero = heroImage && r() % 2, destHero = heroImage && r() % 2;
                    h3::town::StripClick c;
                    c.src = srcHero ? heroArmy : *garrisonArmy;
                    c.dest = destHero ? heroArmy : *garrisonArmy;
                    std::vector<int> filled;
                    for (int k = 0; k < 7; ++k)
                        if (c.src.types[k] != -1) filled.push_back(k);
                    if (filled.empty()) continue;
                    c.srcIndex = filled[r() % filled.size()];
                    c.destIndex = int32_t(r() % 7);
                    if (r() % 2) {  // mostly a slot of the same creature or an empty one (merge, split, move)
                        std::vector<int> fitting;
                        for (int k = 0; k < 7; ++k)
                            if ((c.dest.types[k] == c.src.types[c.srcIndex] || (r() % 3 == 0 && c.dest.types[k] == -1)) &&
                                !(srcHero == destHero && k == c.srcIndex))
                                fitting.push_back(k);
                        if (!fitting.empty()) c.destIndex = fitting[r() % fitting.size()];
                    }
                    uint8_t* srcStrip = srcHero ? heroStrip.p() : garrisonStrip.p();
                    uint8_t* destStrip = destHero ? heroStrip.p() : garrisonStrip.p();
                    c.srcOwner = h3mtest::I32At(srcStrip + 0x28);
                    c.destOwner = h3mtest::I32At(destStrip + 0x28);
                    c.sameStrip = srcStrip == destStrip;
                    c.srcIsHeroStrip = srcHero;
                    c.inTown = true;
                    c.townGarrisonHero = t.garrisonHero != -1;
                    const bool split = r() % 3 == 0;
                    const int32_t ours = h3::town::StripCommand(c, split, rd.local);
                    nmtest::Put32(townManager.p() + 0x11c, uint32_t(uintptr_t(garrisonStrip.p())));
                    nmtest::Put32(townManager.p() + 0x120, uint32_t(uintptr_t(heroStrip.p())));
                    nmtest::Put32(townManager.p() + 0x12c, uint32_t(uintptr_t(srcStrip)));
                    nmtest::Put32(townManager.p() + 0x130, uint32_t(c.srcIndex));
                    nmtest::Put32(townManager.p() + 0x134, uint32_t(uintptr_t(destStrip)));
                    nmtest::Put32(townManager.p() + 0x138, uint32_t(c.destIndex));
                    const int selectsBefore = g_selectArmies;
                    if (!Guarded([&] { ref::CallThis<void>(kSetArmyCommand, static_cast<void*>(townManager.p()), int(split), 0); }))
                        return "setArmyCommand faulted in the image";
                    ++clicks;
                    const int32_t theirs =
                        g_selectArmies != selectsBefore ? h3::town::kSelectArmy : h3mtest::I32At(townManager.p() + 0x19c);
                    if (theirs != ours) return "setArmyCommand " + std::to_string(theirs) + "/" + std::to_string(ours);
                    ++commands[size_t(ours == -2 ? 0 : ours == -1 ? 1 : ours == 5 ? 5 : ours + 1)];
                    if (ours < 2) continue;
                    // doCommand.
                    int32_t destIndex = c.destIndex;
                    h3::town::SplitLimits limits;
                    if (localHuman) {
                        if (ours == 2) {
                            h3::town::MergeStacks(c.src, c.srcIndex, c.dest, destIndex, c.sameStrip);
                            ++merges;
                        } else if (ours == 3) {
                            h3::town::SwapStacks(c.src, c.srcIndex, c.dest, c.destIndex);
                            ++swaps;
                        } else {
                            const bool srcRestricted = srcStrip != garrisonStrip.p() || t.garrisonHero != -1;
                            const bool destRestricted = destStrip != garrisonStrip.p() || t.garrisonHero != -1;
                            limits = h3::town::SplitArmyLimits(c.src, c.srcIndex, c.dest, c.destIndex, srcRestricted,
                                                               destRestricted);
                            g_splitChoice = int32_t(r() % uint32_t(limits.total + 3)) - 1;
                            g_splitReturn = r() % 5 ? 0x7802 : 0x7801;
                            if (g_splitReturn == 0x7802)
                                h3::town::SplitArmyAccept(c.src, c.srcIndex, c.dest, c.destIndex, limits, g_splitChoice);
                            ++splits;
                        }
                    }
                    g_splitWindow = nullptr;
                    if (!Guarded([&] { ref::CallThis<void>(kDoCommand, static_cast<void*>(townManager.p()), ours, 0, nullptr); }))
                        return "doCommand " + std::to_string(ours) + " faulted in the image";
                    if (g_splitWindow && (g_splitWindow[0x78] != uint8_t(limits.minimumTransfer) ||
                                          g_splitWindow[0x79] != uint8_t(limits.sourceMustKeep) ||
                                          h3mtest::I32At(g_splitWindow + 0x6c) != limits.total))
                        return "the split window's limits";
                } else {  // the hero commands (the strips gone: they are rebuilt by newStrips)
                    const int32_t cmd = int32_t(7 + r() % 3);
                    bool refused = false;
                    int ours = 0;
                    if (cmd == 7) ours = h3::town::MoveHeroToGarrison(game, townId, localHuman, rd.oc, refused);
                    else if (cmd == 8) ours = h3::town::MoveHeroFromGarrison(game, townId, localHuman, rd.oc, refused);
                    else {
                        if (t.garrisonHero < 0 || t.visitingHero < 0) continue;  // the button needs both
                        ours = h3::town::SwapTownHeroes(game, townId, localHuman, rd.p, rd.oc);
                    }
                    if (ours != 0) return "-the hero command not reproduced";
                    nmtest::Put32(townManager.p() + 0x11c, 0);
                    nmtest::Put32(townManager.p() + 0x120, 0);
                    nmtest::Put32(townManager.p() + 0x12c, 0);
                    nmtest::Put32(townManager.p() + 0x134, 0);
                    const int dialogsBefore = g_dialogs;
                    if (!Guarded([&] { ref::CallThis<void>(kDoCommand, static_cast<void*>(townManager.p()), cmd, 0, nullptr); }))
                        return "doCommand " + std::to_string(cmd) + " faulted in the image";
                    if ((g_dialogs != dialogsBefore) != refused) return "the hero command's refusal";
                    refusals += refused;
                    heroMoves += !refused && localHuman;
                    const std::string d = run.Compare(false);
                    if (!d.empty()) return "hero command " + std::to_string(cmd) + ": " + d;
                    break;  // the strips changed: a new round
                }
                const std::string d = run.Compare(false);
                if (!d.empty()) return "strip command: " + d;
            }
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d clicks (select %d, none %d, view %d, merge %d, swap %d, split %d), %d "
                "merges, %d swaps, %d splits, %d hero moves (%d refused)\n",
                maps0, clicks, commands[0], commands[1], commands[2], commands[3], commands[4], commands[5],
                merges, swaps, splits, heroMoves, refusals);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(clicks > 300 && merges > 10 && swaps > 50 && splits > 20 && heroMoves > 20 && refusals > 3);
    CHECK_EQ(bad, 0);
}

// TH-G6: the town screen's strips over a grid: the pair {the town's garrison -> the visitor, the visitor -> the
// garrison, the visitor -> a garrison hero's army, within the visitor's strip} x the source the only stack of its
// strip or not x the destination slot {the same creature, another, empty} x the counts (source, destination) {(1, 1),
// (2, 1), (32767, 1), (32768, 32767): a 65535 sum, (65535, 1)} x the action {a plain click (merge or move / swap),
// split accepted with the destination amount 0, 1, all - 1, all, split cancelled} = 720 cases, each with fresh random
// other stacks; H3_FULL runs it four times, the default every 2nd case. setArmyCommand, then doCommand: the command,
// the split window's limits, the whole game compared (both armies; the last stack's refusal is setArmyCommand's -1).
// (The Ctrl move-one-creature click is HD Mod's, not the original's.)
TEST(Diff_TownStripsGrid) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    Patches patches;
    patches.Entry(kBroadcast, reinterpret_cast<const void*>(&NoBroadcast));
    patches.Entry(kNormalDialog, reinterpret_cast<const void*>(&CountDialog));
    patches.Entry(kStripDraw, reinterpret_cast<const void*>(&NoOp1));
    patches.Entry(kManagerBroadcast, reinterpret_cast<const void*>(&NoOp4));
    patches.Entry(kNewStrips, reinterpret_cast<const void*>(&NoOp0));
    patches.Entry(kSplitCtor, reinterpret_cast<const void*>(&FakeSplitWindow));
    patches.Entry(kSelectArmyCall, reinterpret_cast<const void*>(&CountSelectArmy));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    nmtest::Saved<uint32_t> savedManager{kWindowManager};
    FakeTownTexts texts;
    FakeWidget manager, townManager, garrisonStrip, heroStrip, entry;
    g_fakeWindowManager = manager.p();
    g_splitEntry = entry.p();
    *At<uint32_t>(kWindowManager) = uint32_t(uintptr_t(manager.p()));
    uint8_t* g = s.ls->g;
    NewMapGame game;
    constexpr int kGrid = 4 * 2 * 3 * 5 * 6;
    const int total = test::Full() ? 4 * kGrid : kGrid;
    const int step = test::Full() ? 1 : 2;
    static const int32_t kCounts[5][2] = {{1, 1}, {2, 1}, {32767, 1}, {32768, 32767}, {65535, 1}};
    int bad = 0, maps0 = 0, next = 0, cases = 0, impossible = 0, noHero = 0, garrisonHeroes = 0;
    std::array<int, 7> commands{};
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 6113, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        for (int op = 0; op < 60 && next * step < total; ++op) {
            const int c = GoldenCell(next, kGrid);
            ++next;
            const int pair = c % 4, dest = c / 8 % 3, countKind = c / 24 % 5, action = c / 120 % 6;
            const bool last = c / 4 % 2 != 0;
            const bool sameStrip = pair == 3;
            if (sameStrip && last && dest != 2) {  // one stack in the strip: the destination slot is empty
                ++impossible;
                continue;
            }
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            rd.local = rd.p;
            *At<int32_t>(nmtest::nm::kCurrentPlayer) = rd.p;
            SetCurrent(g, rd.p);
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) return prep;
            PlayerState& ps = game.players[size_t(rd.p)];
            ps.human = 1;
            uint8_t* pe = nmtest::PlayerAt(g, rd.p);
            pe[0xe2] = 1;
            pe[0xe1] = 1;
            const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
            int32_t townId = -1;
            for (int i = 0; i < pt.count && townId < 0; ++i) {
                const int32_t k = pt.towns[size_t(i)];
                if (k < 0 || size_t(k) >= game.towns.size()) continue;
                if ((pair == 2) == (game.towns[size_t(k)].garrisonHero >= 0)) townId = k;
            }
            if (townId < 0) {
                ++noHero;
                continue;
            }
            TownState& t = game.towns[size_t(townId)];
            if (t.visitingHero < 0) {
                for (int k = 0; k < ps.heroCount && k < 8 && t.visitingHero < 0; ++k) {
                    const int32_t id = ps.heroes[size_t(k)];
                    bool used = false;
                    for (const TownState& o : game.towns) used |= o.garrisonHero == id || o.visitingHero == id;
                    if (id >= 0 && !used) t.visitingHero = id;
                }
            }
            if (t.visitingHero < 0) {
                ++noHero;
                continue;
            }
            h3::game::HeroState& v = game.heroes[size_t(t.visitingHero)];
            nmtest::WriteTown(g, size_t(townId), t);
            const std::optional<h3::town::ArmyRef> garrisonArmy = h3::town::TownArmy(game, t);
            if (!garrisonArmy) return "-town::getArmy";
            const h3::town::ArmyRef heroArmy{v.armyTypes, v.armyCounts};
            const bool srcHero = pair != 0, destHero = pair == 0 || pair == 3;
            h3::town::StripClick cl;
            cl.src = srcHero ? heroArmy : *garrisonArmy;
            cl.dest = destHero ? heroArmy : *garrisonArmy;
            // The armies: random stacks, then the case's two slots.
            const int32_t x = SomeCreature(av.stats, r);
            int32_t y = SomeCreature(av.stats, r);
            while (y == x) y = SomeCreature(av.stats, r);
            for (const h3::town::ArmyRef& a : {cl.src, cl.dest})
                for (int k = 0; k < 7; ++k) {
                    int32_t z = SomeCreature(av.stats, r);
                    if (z == x) z = y;
                    a.types[k] = r() % 3 == 0 ? -1 : z;
                    a.counts[k] = a.types[k] == -1 ? 0 : int32_t(1 + r() % 40);
                }
            cl.srcIndex = int32_t(r() % 7);
            cl.destIndex = int32_t(r() % 7);
            if (sameStrip && cl.destIndex == cl.srcIndex) cl.destIndex = (cl.srcIndex + 1 + int32_t(r() % 6)) % 7;
            if (last)
                for (int k = 0; k < 7; ++k) cl.src.types[k] = -1, cl.src.counts[k] = 0;
            cl.src.types[cl.srcIndex] = x;
            cl.src.counts[cl.srcIndex] = kCounts[countKind][0];
            cl.dest.types[cl.destIndex] = dest == 0 ? x : dest == 1 ? y : -1;
            cl.dest.counts[cl.destIndex] = dest == 2 ? 0 : kCounts[countKind][1];
            nmtest::WriteHero(nmtest::HeroAt(g, t.visitingHero), v);
            if (t.garrisonHero >= 0) nmtest::WriteHero(nmtest::HeroAt(g, t.garrisonHero), game.heroes[size_t(t.garrisonHero)]);
            nmtest::WriteTown(g, size_t(townId), t);
            uint8_t* it = ImageTown(g, size_t(townId));
            uint8_t* garrisonImage = t.garrisonHero >= 0 ? nmtest::HeroAt(g, t.garrisonHero) + 0x91 : it + 0xe0;
            uint8_t* heroImage = nmtest::HeroAt(g, t.visitingHero) + 0x91;
            nmtest::Put32(townManager.p() + 0x38, uint32_t(uintptr_t(it)));
            nmtest::Put32(garrisonStrip.p() + 0x28, uint32_t(t.owner));
            nmtest::Put32(garrisonStrip.p() + 0x6c, uint32_t(uintptr_t(garrisonImage)));
            nmtest::Put32(heroStrip.p() + 0x28, uint32_t(t.owner));
            nmtest::Put32(heroStrip.p() + 0x6c, uint32_t(uintptr_t(heroImage)));
            uint8_t* srcStrip = srcHero ? heroStrip.p() : garrisonStrip.p();
            uint8_t* destStrip = destHero ? heroStrip.p() : garrisonStrip.p();
            cl.srcOwner = cl.destOwner = t.owner;
            cl.sameStrip = srcStrip == destStrip;
            cl.srcIsHeroStrip = srcHero;
            cl.inTown = true;
            cl.townGarrisonHero = t.garrisonHero != -1;
            const bool split = action != 0;
            const std::string at = "case " + std::to_string(c) + " (pair " + std::to_string(pair) +
                                   (last ? ", last stack" : "") + ", destination " + std::to_string(dest) +
                                   ", counts " + std::to_string(countKind) + ", action " + std::to_string(action) + ")";
            const int32_t ours = h3::town::StripCommand(cl, split, rd.local);
            nmtest::Put32(townManager.p() + 0x11c, uint32_t(uintptr_t(garrisonStrip.p())));
            nmtest::Put32(townManager.p() + 0x120, uint32_t(uintptr_t(heroStrip.p())));
            nmtest::Put32(townManager.p() + 0x12c, uint32_t(uintptr_t(srcStrip)));
            nmtest::Put32(townManager.p() + 0x130, uint32_t(cl.srcIndex));
            nmtest::Put32(townManager.p() + 0x134, uint32_t(uintptr_t(destStrip)));
            nmtest::Put32(townManager.p() + 0x138, uint32_t(cl.destIndex));
            const int selectsBefore = g_selectArmies;
            if (!Guarded([&] { ref::CallThis<void>(kSetArmyCommand, static_cast<void*>(townManager.p()), int(split), 0); }))
                return at + ": setArmyCommand faulted in the image";
            const int32_t theirs =
                g_selectArmies != selectsBefore ? h3::town::kSelectArmy : h3mtest::I32At(townManager.p() + 0x19c);
            if (theirs != ours) return at + ": setArmyCommand " + std::to_string(theirs) + "/" + std::to_string(ours);
            ++cases;
            ++commands[size_t(ours == -2 ? 0 : ours == -1 ? 1 : ours == 5 ? 5 : ours + 1)];
            if (ours >= 2) {
                int32_t destIndex = cl.destIndex;
                h3::town::SplitLimits limits;
                if (ours == 2) {
                    h3::town::MergeStacks(cl.src, cl.srcIndex, cl.dest, destIndex, cl.sameStrip);
                } else if (ours == 3) {
                    h3::town::SwapStacks(cl.src, cl.srcIndex, cl.dest, cl.destIndex);
                } else {
                    const bool srcRestricted = srcStrip != garrisonStrip.p() || t.garrisonHero != -1;
                    const bool destRestricted = destStrip != garrisonStrip.p() || t.garrisonHero != -1;
                    limits = h3::town::SplitArmyLimits(cl.src, cl.srcIndex, cl.dest, cl.destIndex, srcRestricted,
                                                       destRestricted);
                    const int32_t values[5] = {0, 1, limits.total - 1, limits.total, 0};
                    g_splitChoice = values[size_t(std::max(0, action - 1))];
                    g_splitReturn = action == 5 ? 0x7801 : 0x7802;
                    if (g_splitReturn == 0x7802)
                        h3::town::SplitArmyAccept(cl.src, cl.srcIndex, cl.dest, cl.destIndex, limits, g_splitChoice);
                }
                g_splitWindow = nullptr;
                if (!Guarded([&] { ref::CallThis<void>(kDoCommand, static_cast<void*>(townManager.p()), ours, 0, nullptr); }))
                    return at + ": doCommand " + std::to_string(ours) + " faulted in the image";
                if ((ours == 5) != (g_splitWindow != nullptr)) return at + ": the split window";
                if (g_splitWindow && (g_splitWindow[0x78] != uint8_t(limits.minimumTransfer) ||
                                      g_splitWindow[0x79] != uint8_t(limits.sourceMustKeep) ||
                                      h3mtest::I32At(g_splitWindow + 0x6c) != limits.total))
                    return at + ": the split window's limits";
            }
            const std::string d = run.Compare(false);
            if (!d.empty()) return at + ": " + d;
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d cases of %d (%d impossible, %d without a town or hero for the pair); "
                "commands select %d, none %d, view %d, merge %d, swap %d, split %d\n",
                maps0, cases, (total + step - 1) / step, impossible, noHero, commands[0], commands[1], commands[2],
                commands[3], commands[4], commands[5]);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(next * step >= total);
    CHECK(commands[1] > 0 && commands[3] > 0 && commands[4] > 0 && commands[5] > 0);
    CHECK_EQ(bad, 0);
}

namespace {

constexpr ref::Addr kDoTransformer = {0x5d3390, 0};      // thiscall townManager::doSkeletonTransformer()
constexpr ref::Addr kTransformerCtor = {0x565770, 0};    // thiscall type_skeleton_window(armyGroup*)
constexpr ref::Addr kTransformerDtor = {0x5661e0, 0};    // thiscall ~type_skeleton_window()
constexpr ref::Addr kHeroWindowModal = {0x5ffa20, 0};    // thiscall heroWindow::doModal(int)
constexpr ref::Addr kRedrawTown = {0x5d5810, 0};         // thiscall townManager::redrawTownScreen()
constexpr ref::Addr kTransformerClick = {0x566710, 0};   // thiscall creatureClick(side, slot, rightClick)
constexpr ref::Addr kTransformerAll = {0x566ca0, 0};     // fastcall allCreatures(message&)
constexpr ref::Addr kTransformerExit = {0x566de0, 0};    // fastcall exitClick(message&)
constexpr ref::Addr kTransformerSacrifice = {0x566ed0, 0};  // fastcall sacrifice(message&)
constexpr ref::Addr kTransformerUpdate = {0x5662b0, 0};  // thiscall update(group, index)
constexpr ref::Addr kWidgetStatus = {0x5fed80, 0};       // thiscall widget status (2 arguments)
constexpr ref::Addr kGetSample = {0x55c930, 0};          // fastcall ResourceManager::GetSample(name)
constexpr ref::Addr kMemorySample = {0x59a510, 0};       // thiscall soundManager::memorySample(sample)
constexpr ref::Addr kDeathCreatureTable = {0x64130c, 0};      // g_deathCreature: i32[145]

uint32_t g_transformerArmy = 0;
void* __fastcall FakeTransformer(void* self, void*, void* army) {
    g_transformerArmy = uint32_t(uintptr_t(army));
    return self;
}
uint8_t g_fakeSample[0x40] = {};
void* __fastcall FakeGetSample(const char*) { return g_fakeSample; }

}  // namespace

// The skeleton transformer: doSkeletonTransformer's army (the visitor's, the town's, the garrison strip's), then random
// clicks (select, join, exchange, a right click), "all creatures", the transformation and the exit, on the window's
// handlers with a fake window over both armies.
TEST(Diff_TownTransformer) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    for (int k = 0; k < 145; ++k) CHECK_EQ(At<int32_t>(kDeathCreatureTable)[k], h3::town::kDeathCreature[size_t(k)]);
    nmtest::Session session(s);
    Patches patches;
    patches.Entry(kBroadcast, reinterpret_cast<const void*>(&NoBroadcast));
    patches.Entry(kNormalDialog, reinterpret_cast<const void*>(&CountDialog));
    patches.Entry(kStripDraw, reinterpret_cast<const void*>(&NoOp1));
    patches.Entry(kManagerBroadcast, reinterpret_cast<const void*>(&NoOp4));
    patches.Entry(kTransformerCtor, reinterpret_cast<const void*>(&FakeTransformer));
    patches.Entry(kTransformerDtor, reinterpret_cast<const void*>(&NoOp0));
    patches.Add(kDoTransformer, kHeroWindowModal, 0, 0x140, reinterpret_cast<const void*>(&NoOp1));
    patches.Add(kDoTransformer, kRedrawTown, 0, 0x140, reinterpret_cast<const void*>(&NoOp0));
    patches.Entry(kTransformerUpdate, reinterpret_cast<const void*>(&NoOp2));
    patches.Entry(kWidgetStatus, reinterpret_cast<const void*>(&NoOp2));
    patches.Entry(kGetSample, reinterpret_cast<const void*>(&FakeGetSample));
    patches.Entry(kMemorySample, reinterpret_cast<const void*>(&NoOp1));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    nmtest::Saved<uint32_t> savedManager{kWindowManager};
    FakeWidget manager, townManager, garrisonStrip, button, border;
    g_fakeWindowManager = manager.p();
    *At<uint32_t>(kWindowManager) = uint32_t(uintptr_t(manager.p()));
    border.vtable[0x10 / 4] = reinterpret_cast<const void*>(&NoOp0);  // draw()
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, opened = 0, clicks = 0, joins = 0, exchanges = 0, sacrifices = 0, transformed = 0,
        garrisonHeroes = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 10301, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        const int rounds = test::Full() ? 12 : 5;
        for (int round = 0; round < rounds; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            const PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
            if (pt.count <= 0) continue;
            const int32_t townId = pt.towns[r() % uint32_t(pt.count)];
            TownState& t = game.towns[size_t(townId)];
            const PlayerState& ps = game.players[size_t(rd.p)];
            if (t.visitingHero < 0 && ps.heroCount > 0 && r() % 2) {
                const int32_t id = ps.heroes[r() % uint32_t(ps.heroCount)];
                bool used = false;
                for (const TownState& o : game.towns) used |= o.garrisonHero == id || o.visitingHero == id;
                if (id >= 0 && !used) {
                    t.visitingHero = id;
                    nmtest::WriteTown(g, size_t(townId), t);
                }
            }
            // doSkeletonTransformer: which army goes in.
            const bool garrisonSelected = r() % 4 == 0;
            const std::optional<h3::town::ArmyRef> army = h3::town::TransformerArmy(game, t, garrisonSelected);
            if (!army) return "-the transformer's army";
            uint8_t* it = ImageTown(g, size_t(townId));
            nmtest::Put32(townManager.p() + 0x38, uint32_t(uintptr_t(it)));
            nmtest::Put32(townManager.p() + 0x11c, uint32_t(uintptr_t(garrisonStrip.p())));
            nmtest::Put32(townManager.p() + 0x120, uint32_t(uintptr_t(garrisonStrip.p())));
            nmtest::Put32(townManager.p() + 0x12c, garrisonSelected ? uint32_t(uintptr_t(garrisonStrip.p())) : 0u);
            g_transformerArmy = 0;
            if (!Guarded([&] { ref::CallThis<void>(kDoTransformer, static_cast<void*>(townManager.p())); }))
                return "doSkeletonTransformer faulted in the image";
            uint8_t* imageArmy = nullptr;
            if (army->types == t.garrisonTypes) imageArmy = it + 0xe0;
            for (size_t h = 0; h < game.heroes.size() && !imageArmy; ++h)
                if (army->types == game.heroes[h].armyTypes) imageArmy = nmtest::HeroAt(g, int(h)) + 0x91;
            if (g_transformerArmy != uint32_t(uintptr_t(imageArmy))) return "doSkeletonTransformer's army";
            ++opened;
            // Random creatures in it (now and then dragons and skeletons).
            for (int k = 0; k < 7; ++k) {
                if (r() % 2) continue;
                const int pick = int(r() % 5);
                army->types[k] = pick == 0 ? -1 : pick == 1 ? int32_t(56 + 12 * (r() % 2)) : pick == 2 ? int32_t(26 + r() % 2)
                                                                                                   : SomeCreature(av.stats, r);
                army->counts[k] = army->types[k] == -1 ? 0 : int32_t(1 + r() % 30);
            }
            if (t.garrisonHero >= 0 && army->types == game.heroes[size_t(t.garrisonHero)].armyTypes)
                nmtest::WriteHero(nmtest::HeroAt(g, t.garrisonHero), game.heroes[size_t(t.garrisonHero)]);
            for (size_t h = 0; h < game.heroes.size(); ++h)
                if (army->types == game.heroes[h].armyTypes) nmtest::WriteHero(nmtest::HeroAt(g, int(h)), game.heroes[h]);
            if (army->types == t.garrisonTypes) nmtest::WriteTown(g, size_t(townId), t);
            // The window.
            h3::town::Transformer tr;
            tr.army = *army;
            FakeWidget win;
            win.vtable[0x14 / 4] = reinterpret_cast<const void*>(&NoOp3);
            nmtest::Put32(win.p() + 0x64, uint32_t(uintptr_t(button.p())));
            nmtest::Put32(win.p() + 0x68, uint32_t(uintptr_t(button.p())));
            nmtest::Put32(win.p() + 0x6c, uint32_t(-1));
            nmtest::Put32(win.p() + 0x70, uint32_t(-1));
            nmtest::Put32(win.p() + 0xac, uint32_t(uintptr_t(imageArmy)));
            nmtest::Put32(win.p() + 0xb0, uint32_t(uintptr_t(win.p() + 0xb4)));
            for (int k = 0; k < 7; ++k) nmtest::Put32(win.p() + 0xb4 + 4 * k, uint32_t(-1));
            for (int k = 0; k < 14; ++k) nmtest::Put32(win.p() + 0xec + 4 * k, uint32_t(uintptr_t(border.p())));
            std::array<uint32_t, 12> msg = Message(0x200, 0xd, 0);
            msg[7] = uint32_t(uintptr_t(win.p()));  // +0x1c: the window
            auto compare = [&](const char* what) -> std::string {
                if (h3mtest::I32At(win.p() + 0x6c) != tr.selectedGroup || h3mtest::I32At(win.p() + 0x70) != tr.selectedIndex)
                    return std::string(what) + ": the selection";
                for (int k = 0; k < 7; ++k)
                    if (h3mtest::I32At(win.p() + 0xb4 + 4 * k) != tr.types[size_t(k)] ||
                        h3mtest::I32At(win.p() + 0xd0 + 4 * k) != tr.counts[size_t(k)])
                        return std::string(what) + ": the transformer's group";
                const std::string d = run.Compare(false);
                return d.empty() ? std::string() : std::string(what) + ": " + d;
            };
            const int steps = int(4 + r() % 10);
            for (int step = 0; step < steps; ++step) {
                const int kind = int(r() % 10);
                std::string d;
                if (kind < 6) {
                    const int32_t side = int32_t(r() % 2), slot = int32_t(r() % 7);
                    const bool right = r() % 8 == 0;
                    const bool exchange = tr.selectedGroup >= 0 && !right &&
                                          !(slot == tr.selectedIndex && side == tr.selectedGroup) &&
                                          tr.Side(side).types[slot] != tr.Side(tr.selectedGroup).types[tr.selectedIndex];
                    const bool join = tr.selectedGroup >= 0 && !right && !exchange &&
                                      !(slot == tr.selectedIndex && side == tr.selectedGroup);
                    if (right || (slot == tr.selectedIndex && side == tr.selectedGroup)) continue;  // the creature window
                    h3::town::TransformerClick(tr, side, slot, false);
                    if (!Guarded([&] { ref::CallThis<void>(kTransformerClick, static_cast<void*>(win.p()), side, slot, 0); }))
                        return "creatureClick faulted in the image";
                    ++clicks;
                    joins += join;
                    exchanges += exchange;
                    d = compare("creatureClick");
                } else if (kind < 7) {
                    if (tr.selectedGroup >= 0) continue;
                    h3::town::TransformerAll(tr);
                    if (!Guarded([&] { ref::CallFast<int>(kTransformerAll, static_cast<void*>(msg.data())); }))
                        return "allCreatures faulted in the image";
                    d = compare("allCreatures");
                } else if (kind < 9) {
                    if (!h3::town::TransformerSacrifice(tr)) return "-the transformation";
                    std::array<int32_t, 7> before{};
                    std::memcpy(before.data(), win.p() + 0xb4, 28);
                    if (!Guarded([&] { ref::CallFast<int>(kTransformerSacrifice, static_cast<void*>(msg.data())); }))
                        return "sacrifice faulted in the image";
                    ++sacrifices;
                    transformed += std::memcmp(before.data(), win.p() + 0xb4, 28) != 0;
                    d = compare("sacrifice");
                } else {
                    h3::town::TransformerExit(tr);
                    if (!Guarded([&] { ref::CallFast<int>(kTransformerExit, static_cast<void*>(msg.data())); }))
                        return "exitClick faulted in the image";
                    d = compare("exitClick");
                    if (!d.empty()) return d;
                    break;
                }
                if (!d.empty()) return d;
            }
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d transformers, %d clicks (%d joins, %d exchanges), %d sacrifices (%d "
                "transformed)\n",
                maps0, opened, clicks, joins, exchanges, sacrifices, transformed);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(opened > 100 && clicks > 200 && joins > 10 && exchanges > 30 && transformed > 20);
    CHECK_EQ(bad, 0);
}
