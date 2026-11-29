// Diff test of a hero leaving the game and a town changing hands during play (h3/adv/ownership.*): on the test maps
// game::newMap runs on both sides (newmap_stand.h) and, when both hold the same game, a few operations follow on both
// sides from the same RNG seed: hero::deallocate(gameLoaded, remoteMove), advManager::heroLoses(hero, sound) and
// game::claimTown(town, owner, false, checkEndGame) of random heroes and towns, with random session globals (the
// retreat and surrender flags, the local player, the fizzle, play or setup), random "lose a hero" and "capture a town"
// conditions, heroes put into a town's garrison slot or a boat. The image's calls of the adventure screen go to no-op
// thunks (checkEndGame to a counter). After each operation the whole game state is compared (MapRun::Compare: heroes,
// towns, players, cells and visibility, the lists, the records, the header, the RNG).
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai_artifact_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/throw_catch.h"
#include "h3/adv/hero_magic.h"
#include "h3/adv/ownership.h"
#include "h3/combat/ai_spell_value.h"
#include "h3/combat/auto_combat.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using h3::game::HeroState;
using h3::game::TownState;
using h3mtest::At;

namespace {

constexpr ref::Addr kDeallocate = {0x4da130, 0};      // thiscall hero::deallocate(bool gameLoaded, bool remoteMove)
constexpr ref::Addr kHeroLoses = {0x4ac620, 0};       // thiscall advManager::heroLoses(hero*, int sound)
constexpr ref::Addr kClaimTown = {0x4c5ea0, 0};       // thiscall game::claimTown(id, owner, remote, checkEndGame)
constexpr ref::Addr kTownDeallocate = {0x5be6d0, 0};  // thiscall town::deallocate()
// The adventure screen's calls (no-op thunks).
constexpr ref::Addr kMobilize = {0x417540, 0};        // thiscall advManager::mobilizeCurrHero(3)
constexpr ref::Addr kHideRoute = {0x419260, 0};       // thiscall advManager::hideRoute(3)
constexpr ref::Addr kHeroLocators = {0x4032e0, 0};    // thiscall advWindow::updateHeroLocators(3)
constexpr ref::Addr kTownLocators = {0x403420, 0};    // thiscall advWindow::updateTownLocators(3)
constexpr ref::Addr kCompleteDraw = {0x40f7d0, 0};    // thiscall advManager::completeDraw(1)
constexpr ref::Addr kUpdateScreen = {0x40f1d0, 0};    // thiscall advManager::updateScreen(2)
constexpr ref::Addr kUpdateRadar = {0x4136f0, 0};     // thiscall advManager::updateRadar(5)
constexpr ref::Addr kLaunchSample = {0x59a890, 0};    // fastcall launchSample(name, -1, channel)
constexpr ref::Addr kHidePointer = {0x50d740, 0};     // thiscall mouseManager::hidePointer()
constexpr ref::Addr kShowPointer = {0x50d7b0, 0};     // thiscall mouseManager::showPointer(1)
constexpr ref::Addr kSaveFizzle = {0x603280, 0};      // thiscall windowManager::saveFizzleSourceX(4)
constexpr ref::Addr kFizzle = {0x603380, 0};          // thiscall windowManager::fizzleForwardX(5)
constexpr ref::Addr kCheckEndGame = {0x4f3370, 0};    // fastcall checkEndGame(0)
// Globals.
constexpr ref::Addr kRetreated = {0x6985f3, 0};       // u8 g_combatRetreated
constexpr ref::Addr kSurrendered = {0x697794, 0};     // u8 g_combatSurrendered
constexpr ref::Addr kCompleteDrawOn = {0x698a10, 0};  // i32 g_completeDrawEnabled
constexpr ref::Addr kInCampaignFlag = {0x69779c, 0};  // u8 g_inCampaign
constexpr uint32_t kBoats = 0x4e3b8;                  // game -> vector<boat> (0x28)

void __fastcall Nop0(void*, void*) {}
void __fastcall Nop1(void*, void*, int) {}
void __fastcall Nop2(void*, void*, int, int) {}
void __fastcall Nop3(void*, void*, int, int, int) {}
void __fastcall Nop4(void*, void*, int, int, int, int) {}
void __fastcall Nop5(void*, void*, int, int, int, int, int) {}
void __fastcall NoSample(void*, int, int) {}
int g_imageEnds = 0;
void __fastcall ImageEndGame(int) { ++g_imageEnds; }

template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The patches of the three functions' screen calls.
struct Patches {
    std::vector<std::unique_ptr<nmtest::CallPatch>> all;
    void Add(ref::Addr func, ref::Addr target, uint32_t from, uint32_t to, const void* thunk) {
        all.push_back(std::make_unique<nmtest::CallPatch>(func, target, from, to, thunk));
    }
    bool Ok() const {
        for (const auto& p : all)
            if (!p->Ok()) return false;
        return true;
    }
};

const void* T(void (__fastcall* f)(void*, void*)) { return reinterpret_cast<const void*>(f); }
template <class... A>
const void* T(void (__fastcall* f)(void*, void*, A...)) { return reinterpret_cast<const void*>(f); }

// heroLoses' and town::deallocate's screen calls, checkEndGame in heroLoses and claimTown.
void AddScreenPatches(Patches& p) {
    p.Add(kDeallocate, kMobilize, 0, 0x4d3, T(&Nop3));
    p.Add(kDeallocate, kHideRoute, 0, 0x4d3, T(&Nop3));
    p.Add(kDeallocate, kHeroLocators, 0, 0x4d3, T(&Nop3));
    p.Add(kHeroLoses, kCompleteDraw, 0, 0x30, T(&Nop1));
    p.Add(kHeroLoses, kUpdateScreen, 0, 0x163, T(&Nop2));
    p.Add(kHeroLoses, kLaunchSample, 0, 0x163, reinterpret_cast<const void*>(&NoSample));
    p.Add(kHeroLoses, kHidePointer, 0, 0x163, T(&Nop0));
    p.Add(kHeroLoses, kSaveFizzle, 0, 0x163, T(&Nop4));
    p.Add(kHeroLoses, kCompleteDraw, 0xd0, 0xf0, T(&Nop1));
    p.Add(kHeroLoses, kFizzle, 0, 0x163, T(&Nop5));
    p.Add(kHeroLoses, kShowPointer, 0, 0x163, T(&Nop1));
    p.Add(kHeroLoses, kUpdateRadar, 0, 0x163, T(&Nop5));
    p.Add(kHeroLoses, kHeroLocators, 0, 0x163, T(&Nop3));
    p.Add(kHeroLoses, kCheckEndGame, 0, 0x163, reinterpret_cast<const void*>(&ImageEndGame));
    p.Add(kTownDeallocate, kTownLocators, 0, 0xb3, T(&Nop3));
    p.Add(kClaimTown, kCheckEndGame, 0, 0x4a8, reinterpret_cast<const void*>(&ImageEndGame));
}

struct Counts {
    int deallocs = 0, loses = 0, claims = 0, refused = 0, nullTowns = 0;
    int retreats = 0, surrenders = 0, tavernSwaps = 0, boats = 0, garrisons = 0, losses = 0, victories = 0;
    int ownedClaims = 0, records = 0, pickupSounds = 0, builtReset = 0;
    int campaignDeallocs = 0, keptHero = 0;  // cov19
    int hackedIds = 0;                       // cov21: records whose id field says 150
};

}  // namespace

TEST(Diff_HeroLossAndTownClaim) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    {
        const std::string d = s.CheckTables();
        if (!d.empty()) test::Fail(__FILE__, __LINE__, d);
    }
    nmtest::Session session(s);
    Patches patches;
    AddScreenPatches(patches);
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    nmtest::Saved<uint8_t> retreated(kRetreated), surrendered(kSurrendered);
    nmtest::Saved<int32_t> completeDrawOn(kCompleteDrawOn);
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;

    NewMapGame game;
    int bad = 0, maps0 = 0;
    Counts n;
    std::map<std::string, int> skipped;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        const nmtest::MapRun::Status st = run.Run();
        if (st != nmtest::MapRun::kRan) {
            ++skipped[st == nmtest::MapRun::kNotLoaded ? "not loaded" : "newMap not run or not reproduced"];
            continue;
        }
        if (!run.Compare(true).empty()) {
            ++skipped["newMap differs"];
            continue;
        }
        ++maps0;
        std::mt19937 r(uint32_t(mi * 7919 + 3));
        const h3mtest::ImageVec imageBoats = h3mtest::Vec(g + kBoats, 0x28);
        const size_t boatBase = imageBoats.count - game.map.map.objects.boats.size();
        std::string where;
        const int ops = test::Full() ? 24 : 12;
        for (int op = 0; op < ops && where.empty(); ++op) {
            h3::adv::OwnershipContext c;
            c.tables = &s.tables;
            c.townConstants = &s.townConsts;
            c.combatRetreated = r() % 4 == 0;
            c.combatSurrendered = r() % 6 == 0;
            c.localPlayer = int32_t(r() % 8);
            c.activePlayer = r() % 8 != 0;
            c.completeDraw = r() % 2 == 0;
            c.checkEndGame = [] { return 0; };
            *At<uint8_t>(kRetreated) = uint8_t(c.combatRetreated);
            *At<uint8_t>(kSurrendered) = uint8_t(c.combatSurrendered);
            *At<int32_t>(kCompleteDrawOn) = c.completeDraw;
            *At<int32_t>(nmtest::nm::kCurrentPlayer) = c.localPlayer;
            *At<uint32_t>(nmtest::nm::kActivePlayer) =
                c.activePlayer ? uint32_t(uintptr_t(nmtest::PlayerAt(g, c.localPlayer))) : 0;
            *At<uint8_t>(nmtest::nm::kReplaying) = 0;
            game.newMapFlag = r() % 8 == 0;
            *At<uint8_t>(nmtest::nm::kNewMapFlag) = uint8_t(game.newMapFlag);
            uint8_t* hdr = g + h3mtest::a::kMapInfo;
            auto setHeader = [&](size_t off, const void* v, size_t len) {
                std::memcpy(game.map.header.raw.data() + off, v, len);
                std::memcpy(hdr + off, v, len);
            };

            // The owned heroes (by the players' lists).
            std::vector<int32_t> owned;
            for (const PlayerState& p : game.players)
                for (int i = 0; i < p.heroCount && i < 8; ++i)
                    if (p.heroes[size_t(i)] >= 0 && p.heroes[size_t(i)] < h3::game::kHeroCount &&
                        game.heroes[size_t(p.heroes[size_t(i)])].owner >= 0 &&
                        game.heroes[size_t(p.heroes[size_t(i)])].owner < kPlayerCount)
                        owned.push_back(p.heroes[size_t(i)]);
            const int kind = owned.empty() ? 2 : int(r() % 3);
            const uint32_t seed = uint32_t(r());
            int ours = 0, endsBefore = g_imageEnds;
            int ourEnds = 0;
            bool ran = false;
            if (kind < 2) {
                const int32_t id = owned[r() % owned.size()];
                HeroState& h = game.heroes[size_t(id)];
                bool heroChanged = false;
                // A garrison: the hero into an empty garrison slot of a town of its owner.
                if (r() % 4 == 0 && !game.towns.empty()) {
                    const size_t ti = r() % game.towns.size();
                    TownState& t = game.towns[ti];
                    // (A visible hero keeps its cell: restoreCell uses the packed position, not x, y, z.)
                    if (t.owner == h.owner && t.garrisonHero < 0) {
                        h.x = t.x;
                        h.y = t.y;
                        h.z = t.z;
                        t.garrisonHero = h.id;
                        nmtest::WriteTown(g, ti, t);
                        heroChanged = true;
                        ++n.garrisons;
                    }
                }
                // A boat: one of the map's boats taken by the hero (none of the image's earlier boats matches).
                if (r() % 5 == 0 && !game.map.map.objects.boats.empty()) {
                    bool clash = false;
                    for (size_t k = 0; k < boatBase; ++k) {
                        const uint8_t* e = imageBoats.At(k, 0x28);
                        if (e[0x18] && h3mtest::I32At(e + 0x20) == h.id && e[0x24] == 1) clash = true;
                    }
                    const size_t bi = r() % game.map.map.objects.boats.size();
                    Boat& b = game.map.map.objects.boats[bi];
                    if (!clash) {
                        b.active = 1;
                        b.hero = h.id;
                        b.unknown24 = 1;
                        uint8_t* e = const_cast<uint8_t*>(imageBoats.At(boatBase + bi, 0x28));
                        e[0x18] = 1;
                        nmtest::Put32(e + 0x20, uint32_t(h.id));
                        e[0x24] = 1;
                        h.flags |= 0x40000;
                        heroChanged = true;
                        ++n.boats;
                    }
                }
                if (r() % 3 == 0) {  // the loss condition on this hero
                    const uint8_t type = 1;
                    setHeader(0x7c, &type, 1);
                    setHeader(0x98, &h.id, 4);
                }
                if (heroChanged) nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                game.rng.Seed(seed);
                const size_t recordsBefore = game.playRecords.size();
                // One deallocate in six (its own stream): a hacked save's hero standing on a town entrance whose kept
                // cell data is -1. The inlined restoreCell's getTown(-1) is NULL and it writes the town's visiting
                // hero through it: the image must fault, ours must refuse; the map ends there (both states partial).
                std::mt19937 rb(uint32_t(op) * 131u + uint32_t(maps0) * 7919u);
                if (kind == 0 && rb() % 6 == 0) {
                    h.objectTypeUnder = 98;
                    h.objectBelowFlag = 1;
                    h.objectBelowSetup = 0xffffffffu;
                    nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                    const bool loaded = r() % 3 != 0, remote = r() % 4 == 0;
                    ours = h3::adv::DeallocateHero(game, id, loaded, remote, c);
                    const uint32_t fault = throwcatch::CallGuarded([&] {
                        ref::CallThis<void>(kDeallocate, static_cast<void*>(nmtest::HeroAt(g, id)), int(loaded), int(remote));
                    });
                    if (ours == 0) where = name + ": deallocate of a hero on a town -1: ours runs";
                    else if (!fault) where = name + ": deallocate of a hero on a town -1: the image runs";
                    ++n.nullTowns;
                    break;
                }
                if (kind == 0) {
                    const bool loaded = r() % 3 != 0, remote = r() % 4 == 0;
                    // cov19 (its own stream): one deallocate in three inside a campaign (g_inCampaign, game+0x1f45c):
                    // the campaigns that keep a hero for the next map, 8 by the portrait 0x9e (given to the hero now
                    // and then) and 12 by hero 150 (GOG 0x4da28e, 0x4da29c). Put back after the call.
                    std::mt19937 cq(uint32_t(op) * 2711u + uint32_t(maps0) * 613u + 9u);
                    const bool inCampaign = cq() % 3 == 0;
                    const bool savedCampaign = game.campaign;
                    const int32_t savedIndex = game.bigCampaignIndex;
                    if (inCampaign) {
                        game.campaign = true;
                        game.bigCampaignIndex = cq() % 2 ? 8 : 12;
                        *At<uint8_t>(kInCampaignFlag) = 1;
                        nmtest::Put32(g + 0x1f45c, uint32_t(game.bigCampaignIndex));
                        if (game.bigCampaignIndex == 8 && cq() % 2) {
                            h.picture = 0x9e;
                            nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                        }
                        // cov21: in campaign 12 one time in two the record's own id field (+0x1a) says 150 (a hacked
                        // save's record; deallocate reads the id from the record on both sides): the kept hero's
                        // arm (GOG 0x4da28e). The field is put back after the call.
                        if (game.bigCampaignIndex == 12 && id != 150 && cq() % 2) {
                            h.id = 150;
                            nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                            ++n.hackedIds;
                        }
                        ++n.campaignDeallocs;
                        n.keptHero += (game.bigCampaignIndex == 8 && h.picture == 0x9e) ||
                                      (game.bigCampaignIndex == 12 && h.id == 150);
                    }
                    ours = h3::adv::DeallocateHero(game, id, loaded, remote, c);
                    if (ours == 0)
                        ran = Guarded([&] { ref::CallThis<void>(kDeallocate, static_cast<void*>(nmtest::HeroAt(g, id)), int(loaded), int(remote)); });
                    if (h.id != id) {
                        h.id = id;
                        nmtest::Put32(nmtest::HeroAt(g, id) + 0x1a, uint32_t(id));
                    }
                    if (inCampaign) {
                        game.campaign = savedCampaign;
                        game.bigCampaignIndex = savedIndex;
                        *At<uint8_t>(kInCampaignFlag) = uint8_t(savedCampaign);
                        nmtest::Put32(g + 0x1f45c, uint32_t(savedIndex));
                    }
                    ++n.deallocs;
                } else {
                    const int sound = int(r() % 3) - 1;
                    ours = h3::adv::HeroLoses(game, id, sound, c);
                    if (ours == 0)
                        ran = Guarded([&] { ref::CallThis<void>(kHeroLoses, static_cast<void*>(s.adv.data()), static_cast<void*>(nmtest::HeroAt(g, id)), sound); });
                    ++n.loses;
                    n.pickupSounds += c.completeDraw && sound == 1;
                }
                n.retreats += c.combatRetreated;
                n.surrenders += c.combatSurrendered;
                n.records += int(game.playRecords.size() - recordsBefore);
            } else if (!game.towns.empty()) {
                const int32_t ti = int32_t(r() % game.towns.size());
                const int32_t owner = int32_t(r() % 9) - 1;
                const bool check = r() % 2 == 0;
                if (r() % 3 == 0) {  // the capture-town victory on this town
                    const uint8_t type = 6, applies = uint8_t(r() % 2);
                    const TownState& t = game.towns[size_t(ti)];
                    const int32_t xyz[3] = {t.x, t.y, t.z};
                    setHeader(0x30, &type, 1);
                    setHeader(0x32, &applies, 1);
                    setHeader(0x48, &xyz[0], 4);
                    setHeader(0x4c, &xyz[1], 4);
                    setHeader(0x50, &xyz[2], 4);
                }
                if (r() % 3 == 0) game.towns[size_t(ti)].builtThisTurn = uint8_t(1 + r() % 3);
                nmtest::WriteTown(g, size_t(ti), game.towns[size_t(ti)]);
                const bool wasOwned = game.towns[size_t(ti)].owner >= 0 && game.towns[size_t(ti)].owner != owner;
                const uint8_t builtBefore = game.towns[size_t(ti)].builtThisTurn;
                ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                game.rng.Seed(seed);
                const size_t recordsBefore = game.playRecords.size();
                ours = h3::adv::ClaimTown(game, ti, owner, check, c);
                if (ours == 0)
                    ran = Guarded([&] { ref::CallThis<void>(kClaimTown, static_cast<void*>(g), ti, owner, 0, int(check)); });
                ++n.claims;
                n.ownedClaims += wasOwned;
                n.builtReset += builtBefore != 0 && game.towns[size_t(ti)].builtThisTurn == 0;
                n.records += int(game.playRecords.size() - recordsBefore);
            } else {
                continue;
            }
            ourEnds = c.checkEndGameCalls;
            if (ours != 0) {
                ++n.refused;
                ++skipped[std::string(kind == 0 ? "deallocate" : kind == 1 ? "heroLoses" : "claimTown") + " not reproduced"];
                std::printf("  not reproduced: %s op %d kind %d campaign %d/%d\n", name.c_str(), op, kind,
                            int(game.campaign), game.bigCampaignIndex);
                break;  // our state is partly changed
            }
            if (!ran) {
                where = name + ": op " + std::to_string(op) + " faulted in the image";
                break;
            }
            const int imageEnds = g_imageEnds - endsBefore;
            if (imageEnds != ourEnds) {
                where = name + ": op " + std::to_string(op) + " checkEndGame " + std::to_string(imageEnds) + "/" +
                        std::to_string(ourEnds);
                break;
            }
            if (kind < 2) n.losses += ourEnds;
            else n.victories += ourEnds;
            const std::string d = run.Compare(false);
            if (!d.empty())
                where = name + ": op " + std::to_string(op) + " (" +
                        (kind == 0 ? "deallocate" : kind == 1 ? "heroLoses" : "claimTown") + "): " + d;
        }
        if (!where.empty()) fail(where);
    }
    std::printf("  %d maps after newMap; %d deallocate, %d heroLoses, %d claimTown (%d of owned towns), %d not "
                "reproduced, %d heroes on a town -1 (the image faulted, ours refused)\n",
                maps0, n.deallocs, n.loses, n.claims, n.ownedClaims, n.refused, n.nullTowns);
    std::printf("  retreats %d, surrenders %d, garrisons %d, boats %d, losses %d, victories %d, records %d, pickup "
                "sounds %d, builtThisTurn reset %d\n",
                n.retreats, n.surrenders, n.garrisons, n.boats, n.losses, n.victories, n.records, n.pickupSounds,
                n.builtReset);
    std::printf("  %d deallocate in campaigns 8 / 12 (%d of the kept hero, %d by a record id of 150)\n",
                n.campaignDeallocs, n.keptHero, n.hackedIds);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(n.deallocs > 10);
    CHECK(n.loses > 10);
    CHECK(n.claims > 10);
    CHECK(n.ownedClaims > 3);
    CHECK(n.retreats + n.surrenders > 5);
    CHECK(n.garrisons > 0);
    CHECK(n.boats > 0);
    CHECK(n.losses > 0);
    CHECK(n.victories > 0);
    CHECK(n.records > 10);
    CHECK_EQ(bad, 0);
}

namespace {

constexpr ref::Addr kQuickCombat = {0x4270c0, 0};   // fastcall aiQuickCombat(hero*, hero*, group&, town*, cell*)
constexpr ref::Addr kHeroGoldCost = {0x67814c, 0};
constexpr ref::Addr kAiPlayers = {0x6929a0, 0};     // g_aiPlayers: 0x98 each, +0x90 the value of gold
constexpr ref::Addr kTerrainStats = {0x6818b0, 0};  // aiExamineMap: double[4]

int32_t FastCreature(const std::vector<h3::combat::CreatureStats>& stats, std::mt19937& r) {
    for (;;) {
        const int32_t t = int32_t(r() % 145);
        if (stats[size_t(t)].speed > 0) return t;
    }
}

// The fields of a hero the quick battle reads and writes, at random (the owner and the position are kept).
void RandomFighter(HeroState& h, bool strong, const std::vector<h3::combat::CreatureStats>& stats, std::mt19937& r) {
    for (int k = 0; k < 7; ++k) {
        h.armyTypes[k] = r() % 3 == 0 ? -1 : FastCreature(stats, r);
        h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : int32_t(1 + r() % (strong ? 300 : 30));
    }
    if (h.armyTypes[0] == -1) {
        h.armyTypes[0] = FastCreature(stats, r);
        h.armyCounts[0] = int32_t(1 + r() % 20);
    }
    for (const int skill : {7, 11, 12, 21})  // Wisdom, Eagle Eye, Necromancy, Learning
        if (r() % 3 == 0) {
            if (h.secSkill[skill] == 0 && h.secSkillCount < 8) h.secSkillPosition[skill] = int8_t(++h.secSkillCount);
            if (h.secSkillPosition[skill] != 0) h.secSkill[skill] = int8_t(1 + r() % 3);
        }
    for (int k = 0; k < 70; ++k) {
        h.learnedSpells[k] = uint8_t(r() % 5 == 0);
        h.availableSpells[k] = uint8_t(h.learnedSpells[k] || r() % 8 == 0);
    }
    h.bodyArtifacts[17] = {r() % 3 ? 0 : -1, -1};  // the spellbook
    for (int k = 0; k < 13; ++k)
        if (r() % 4 == 0) h.bodyArtifacts[k] = {r() % 10 == 0 ? 2 : int32_t(7 + r() % 120), -1};
    const int pack = int(r() % 6 == 0 ? 64 : r() % 8);
    // One backpack artifact in eight is the Grail (a dug one): transferArtifacts keeps it, so an artifact before it
    // taken from the backpack shifts the rest down (GOG 0x4e24e5, coverage round 20).
    for (int k = 0; k < h3::game::kBackpackSize; ++k)
        h.backpack[k] = {k < pack ? int32_t(r() % 8 == 0 ? 2 : 7 + r() % 120) : -1, -1};
    h.backpackCount = uint8_t(pack);
    h.aiAggressiveness = float(75 + r() % 51) / 100.0f;
    h.spellPoints = int16_t(r() % 60);
}

struct QuickCounts {
    int battles = 0, refused = 0, won = 0, lost = 0, heroDefenders = 0, townDefenders = 0, garrisonHeroes = 0;
    int heroesLost = 0, townsClaimed = 0, eagleEyes = 0, levelUps = 0;
};

uint8_t* ImageTown(uint8_t* g, int32_t i) {
    return const_cast<uint8_t*>(h3mtest::Ptr(g + nmtest::nm::kTowns + 4)) + size_t(i) * h3::game::kTownStateSize;
}

}  // namespace

// aiQuickCombat with its whole aftermath (type_AI_combat_data::doAftermath) on the test maps after newMap: an owned
// hero with a random army against monsters, another owned hero, or a town (its garrison, or its garrison hero); the
// heroes left without creatures are lost (advManager::heroLoses), won towns claimed (game::claimTown). Our port runs
// with hooks into h3/adv/ownership, the image's aiQuickCombat with the same screen patches as above. The result, the
// whole game state (MapRun::Compare) and the monsters' army group must match.
TEST(Diff_AiQuickCombatAftermath) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    h3::game::HeroLevelConstants levelConsts;
    if (!av.ok || !h3::game::LoadHeroLevelConstants(s.exe, ref::ExeFor<h3::game::HeroLevelExeData>(), levelConsts)) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    Patches patches;
    AddScreenPatches(patches);
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    nmtest::Saved<uint8_t> retreated(kRetreated), surrendered(kSurrendered);
    nmtest::Saved<int32_t> completeDrawOn(kCompleteDrawOn);
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;
    const uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);

    NewMapGame game;
    int bad = 0, maps0 = 0;
    QuickCounts n;
    std::map<std::string, int> skipped;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan) {
            ++skipped["newMap not run"];
            continue;
        }
        if (!run.Compare(true).empty()) {
            ++skipped["newMap differs"];
            continue;
        }
        ++maps0;
        std::mt19937 r(uint32_t(mi * 6007 + 17));
        std::string where;
        const int ops = test::Full() ? 24 : 12;
        for (int op = 0; op < ops && where.empty(); ++op) {
            std::vector<int32_t> owned;
            for (const PlayerState& p : game.players)
                for (int i = 0; i < p.heroCount && i < 8; ++i) {
                    const int32_t id = p.heroes[size_t(i)];
                    if (id >= 0 && id < h3::game::kHeroCount && game.heroes[size_t(id)].owner >= 0 &&
                        game.heroes[size_t(id)].owner < kPlayerCount)
                        owned.push_back(id);
                }
            if (owned.empty()) break;
            h3::adv::OwnershipContext oc;
            oc.tables = &s.tables;
            oc.townConstants = &s.townConsts;
            oc.combatRetreated = r() % 6 == 0;
            oc.combatSurrendered = r() % 8 == 0;
            oc.localPlayer = int32_t(r() % 8);
            oc.activePlayer = true;
            oc.completeDraw = r() % 2 == 0;
            oc.checkEndGame = [] { return 0; };
            *At<uint8_t>(kRetreated) = uint8_t(oc.combatRetreated);
            *At<uint8_t>(kSurrendered) = uint8_t(oc.combatSurrendered);
            *At<int32_t>(kCompleteDrawOn) = oc.completeDraw;
            *At<int32_t>(nmtest::nm::kCurrentPlayer) = oc.localPlayer;
            *At<uint32_t>(nmtest::nm::kActivePlayer) = uint32_t(uintptr_t(nmtest::PlayerAt(g, oc.localPlayer)));
            *At<uint8_t>(nmtest::nm::kReplaying) = 0;
            game.newMapFlag = false;
            *At<uint8_t>(nmtest::nm::kNewMapFlag) = 0;

            const int32_t aid = owned[r() % owned.size()];
            HeroState& att = game.heroes[size_t(aid)];
            RandomFighter(att, true, av.stats, r);
            nmtest::WriteHero(nmtest::HeroAt(g, aid), att);
            // The defender: 0 monsters, 1 another owned hero, 2 a town.
            int kind = int(r() % 3);
            int32_t did = -1, ti = -1;
            if (kind == 1) {
                for (int k = 0; k < 8 && did < 0; ++k) {
                    const int32_t o = owned[r() % owned.size()];
                    if (o != aid && game.heroes[size_t(o)].owner != att.owner) did = o;
                }
                if (did < 0) kind = 0;
            }
            if (kind == 2) {
                for (int k = 0; k < 8 && ti < 0; ++k) {
                    const int32_t t = game.towns.empty() ? -1 : int32_t(r() % game.towns.size());
                    if (t >= 0 && game.towns[size_t(t)].owner != att.owner && game.towns[size_t(t)].garrisonHero != aid)
                        ti = t;
                }
                if (ti < 0) kind = 0;
            }
            std::vector<uint8_t> group(0x38, 0);  // the monsters' army group in the image
            h3::combat::AiArmy defArmy;
            h3::combat::AiTown town;
            if (kind == 0) {
                for (int k = 0; k < 7; ++k) {
                    defArmy.types[size_t(k)] = r() % 3 == 0 ? -1 : FastCreature(av.stats, r);
                    defArmy.counts[size_t(k)] = defArmy.types[size_t(k)] == -1 ? 0 : int32_t(1 + r() % 40);
                }
            } else if (kind == 1) {
                RandomFighter(game.heroes[size_t(did)], false, av.stats, r);
                nmtest::WriteHero(nmtest::HeroAt(g, did), game.heroes[size_t(did)]);
                ++n.heroDefenders;
            } else {
                TownState& t = game.towns[size_t(ti)];
                if (t.garrisonHero < 0 && t.owner >= 0 && r() % 2 == 0)  // a hero of the owner into the garrison slot
                    for (const int32_t o : owned) {
                        HeroState& gh = game.heroes[size_t(o)];
                        if (o == aid || gh.owner != t.owner) continue;
                        gh.x = t.x;
                        gh.y = t.y;
                        gh.z = t.z;
                        t.garrisonHero = o;
                        nmtest::WriteTown(g, size_t(ti), t);
                        break;
                    }
                if (t.garrisonHero >= 0 && t.garrisonHero < h3::game::kHeroCount) {
                    did = t.garrisonHero;
                    RandomFighter(game.heroes[size_t(did)], false, av.stats, r);
                    nmtest::WriteHero(nmtest::HeroAt(g, did), game.heroes[size_t(did)]);
                    ++n.garrisonHeroes;
                } else {
                    for (int k = 0; k < 7; ++k) {
                        t.garrisonTypes[k] = r() % 3 == 0 ? -1 : FastCreature(av.stats, r);
                        t.garrisonCounts[k] = t.garrisonTypes[k] == -1 ? 0 : int32_t(1 + r() % 40);
                    }
                    nmtest::WriteTown(g, size_t(ti), t);
                }
                town.built = t.built;
                town.owner = t.owner;
                town.number = t.number;
                ++n.townDefenders;
            }
            HeroState* def = did >= 0 ? &game.heroes[size_t(did)] : nullptr;
            if (def) {
                for (int k = 0; k < 7; ++k) {
                    defArmy.types[size_t(k)] = def->armyTypes[k];
                    defArmy.counts[size_t(k)] = def->armyCounts[k];
                }
            } else if (kind == 2) {
                for (int k = 0; k < 7; ++k) {
                    defArmy.types[size_t(k)] = game.towns[size_t(ti)].garrisonTypes[k];
                    defArmy.counts[size_t(k)] = game.towns[size_t(ti)].garrisonCounts[k];
                }
            }
            for (int k = 0; k < 7; ++k) {
                nmtest::Put32(group.data() + 4 * k, uint32_t(defArmy.types[size_t(k)]));
                nmtest::Put32(group.data() + 0x1c + 4 * k, uint32_t(defArmy.counts[size_t(k)]));
            }

            // Our world from the image (equal to our game).
            av.Read(g);
            av.w.heroes = &game.heroes;
            h3::combat::AiCombatWorld cw;
            cw.victoryType = int8_t(g[0x1f89c]);
            cw.victoryForComputer = int8_t(g[0x1f89e]);
            cw.victoryHeroId = h3mtest::I32At(g + 0x1f8d0);
            cw.lossType = int8_t(g[0x1f8e8]);
            cw.lossHeroId = h3mtest::I32At(g + 0x1f904);
            for (int p = 0; p < 8; ++p) {
                cw.teams[size_t(p)] = int8_t(g[0x1f879 + p]);
                cw.isHuman[size_t(p)] = nmtest::PlayerAt(g, p)[0xe2];
            }
            cw.localPlayer = oc.localPlayer;
            cw.difficulty = game.difficulty;
            cw.heroGoldCost = *At<int32_t>(kHeroGoldCost);
            cw.levels = &levelConsts;
            cw.towns = av.w.towns;
            const h3::game::HeroWorld hw = HeroWorldOf(game, false);
            h3::game::HeroLevelWorld lev;
            lev.tables = &s.tables;
            lev.constants = &levelConsts;
            lev.world = &hw;
            lev.bannedSkills = game.map.scenario.bannedSkills.data();
            lev.maxHeroLevel = game.map.header.U8(0x0b);
            std::memcpy(lev.terrain, At<void>(kTerrainStats), sizeof lev.terrain);
            lev.rng = &game.rng;
            lev.lastSeed = game.lastSeed;
            lev.inSetup = 0;
            for (int p = 0; p < 8; ++p) {
                const uint8_t* pe = nmtest::PlayerAt(g, p);
                lev.localHuman[size_t(p)] = uint8_t(pe[0xe2] && pe[0xe1]);
                std::memcpy(&lev.goldValue[size_t(p)], aiPlayers + 0x98 * p + 0x90, 8);
            }
            std::vector<h3::adv::HeroUnder> under(game.heroes.size());
            for (size_t i = 0; i < under.size(); ++i)
                under[i] = {game.heroes[i].isVisible, game.heroes[i].objectTypeUnder, game.heroes[i].objectBelowFlag};
            const h3::combat::CombatContext& cc = av.w.c;
            lev.schoolValue = [&](const HeroState& hh, int skill) -> std::optional<int32_t> {
                const std::optional<int32_t> t =
                    h3::adv::SpecialSpellTerrain(hh, game.map.map.body, game.map.map.objects, under);
                if (!t) return std::nullopt;
                return h3::combat::SchoolValue(hh, skill, *t, cc);
            };
            int lostHeroes = 0, claimed = 0;
            h3::combat::QuickCombatHooks hooks;
            hooks.heroLoses = [&](HeroState& h) {
                ++lostHeroes;
                return h3::adv::HeroLoses(game, int(&h - game.heroes.data()), 0, oc) == 0;
            };
            hooks.claimTown = [&](int32_t number, int32_t owner) {
                ++claimed;
                return h3::adv::ClaimTown(game, number, owner, true, oc) == 0;
            };
            hooks.townArmy = kind == 2;
            const HeroState attBefore = att;
            const uint32_t seed = uint32_t(r());
            ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
            game.rng.Seed(seed);
            const int endsBefore = g_imageEnds;
            const std::optional<bool> ours = h3::combat::AiQuickCombat(att, def, defArmy, kind == 2 ? &town : nullptr,
                                                                       std::nullopt, cw, lev, cc, game.rng, &hooks);
            game.lastSeed = lev.lastSeed;
            if (!ours) {
                ++n.refused;
                ++skipped["aiQuickCombat not reproduced"];
                break;  // our state is partly changed
            }
            if (kind == 2 && !def) {  // our copy of the town's garrison
                TownState& t = game.towns[size_t(ti)];
                for (int k = 0; k < 7; ++k) {
                    t.garrisonTypes[k] = defArmy.types[size_t(k)];
                    t.garrisonCounts[k] = defArmy.counts[size_t(k)];
                }
            }
            uint8_t* imageGroup = group.data();
            if (did >= 0) imageGroup = nmtest::HeroAt(g, did) + 0x91;
            else if (kind == 2) imageGroup = ImageTown(g, ti) + 0xe0;
            void* imageTown = kind == 2 ? static_cast<void*>(ImageTown(g, ti)) : nullptr;
            void* imageDefender = did >= 0 ? static_cast<void*>(nmtest::HeroAt(g, did)) : nullptr;
            uint8_t theirs = 0;
            const bool ran = Guarded([&] {
                theirs = ref::CallFast<uint8_t>(kQuickCombat, static_cast<void*>(nmtest::HeroAt(g, aid)), imageDefender,
                                                static_cast<void*>(imageGroup), imageTown, static_cast<void*>(nullptr));
            });
            ++n.battles;
            if (!ran) {
                where = name + ": op " + std::to_string(op) + " faulted in the image";
                break;
            }
            n.won += *ours;
            n.lost += !*ours;
            n.heroesLost += lostHeroes;
            n.townsClaimed += claimed;
            n.levelUps += att.level != attBefore.level;
            for (int k = 0; k < 70; ++k) n.eagleEyes += att.learnedSpells[k] && !attBefore.learnedSpells[k];
            std::string d;
            if (theirs != uint8_t(*ours)) d = "result " + std::to_string(theirs) + "/" + std::to_string(int(*ours));
            if (d.empty() && g_imageEnds - endsBefore != oc.checkEndGameCalls) d = "checkEndGame";
            if (d.empty() && kind == 0)
                for (int k = 0; k < 7; ++k)
                    if (h3mtest::I32At(group.data() + 4 * k) != defArmy.types[size_t(k)] ||
                        h3mtest::I32At(group.data() + 0x1c + 4 * k) != defArmy.counts[size_t(k)])
                        d = "monsters' slot " + std::to_string(k);
            if (d.empty()) d = run.Compare(false);
            if (!d.empty())
                where = name + ": op " + std::to_string(op) + " (defender kind " + std::to_string(kind) + ", hero " +
                        std::to_string(aid) + " against " + std::to_string(did) + " town " + std::to_string(ti) +
                        ", won " + std::to_string(int(*ours)) + ", lost heroes " + std::to_string(lostHeroes) + "): " + d;
        }
        if (!where.empty()) fail(where);
    }
    std::printf("  %d maps after newMap; %d battles (won %d, lost %d; hero defenders %d, towns %d with %d garrison "
                "heroes), %d not reproduced\n",
                maps0, n.battles, n.won, n.lost, n.heroDefenders, n.townDefenders, n.garrisonHeroes, n.refused);
    std::printf("  heroes lost %d, towns claimed %d, level-ups %d, Eagle Eye spells %d\n", n.heroesLost, n.townsClaimed,
                n.levelUps, n.eagleEyes);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(n.battles > 50);
    CHECK(n.won > 10 && n.lost > 3);
    CHECK(n.heroDefenders > 5 && n.townDefenders > 5 && n.garrisonHeroes > 3);
    CHECK(n.heroesLost > 5 && n.townsClaimed > 3 && n.eagleEyes > 0);
    CHECK(n.levelUps > 0);
    CHECK_EQ(bad, 0);
}
