// townManager::buyBuild GOG 0x5d5f30 with TBuyBuildWindow (h3/ui/screens/buy_build: the constructor, destructor,
// setPrerequisiteText and windowHandler): the image's and ours run on the screens' stand (screen_stand.h; its recorder
// of buyBuild taken off for this test) with the player's choice posted as keys. Cases: every town type, buildings 0..43
// (one to seven resources in the cost), the current player's resources around the price, info-only and quick views,
// Enter (BUY's hotkey), Escape, hovers over the window, the network-local player owning the town or not, a network game
// (g_remoteOn with the session's message handler: CAdvPopup's popup latch and pump). Compared: the screens and blits,
// buyBuild's return, m_objToBuild, every player's resources, the latch.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/h3m_stand.h"
#include "difftest/screen_stand.h"
#include "h3/adv/town_buy.h"
#include "h3/town/town_rules.h"
#include "h3/town/town_services.h"
#include "h3/ui/screens/buy_build.h"
#include "test.h"

using namespace h3::ui;

namespace {
constexpr uistand::GogAddr kBuyBuild = 0x5d5f30;      // thiscall townManager::buyBuild(building, infoOnly, quickView) -> int
constexpr uint32_t kObjToBuild = 0x1b8;       // townManager::m_objToBuild
constexpr uint32_t kStablesBonusEng = 0x698ae4;
constexpr uistand::GogAddr kDPlayPtr = 0x69d808;             // g_dPlay
constexpr uistand::GogAddr kPauseHandlerVtable = 0x640f04;  // CNetMsgHandlerPause
// Ours: CNetMsgHandlerPause's behaviour (h3/net NetMsgHandlerPause: checkHandleNet does nothing).
class PausePump : public h3::ui::screens::NetPopupPump {
public:
    uint8_t& InPopup() override { return inPopup; }
    void CheckHandleNet(uint8_t, uint8_t*) override {}
    bool AbortPopupMsg() override { return false; }
    uint8_t inPopup = 0;
};
int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }
}  // namespace

TEST(Diff_TownBuyBuild) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    // The stand jumps from buyBuild's entry to its recorder: the original bytes for this test (the entry's coverage
    // int3 put back too; its handler restores the byte again on a hit).
    uint8_t* entry = reinterpret_cast<uint8_t*>(uintptr_t(kBuyBuild));
    uint8_t patched[5];
    std::memcpy(patched, entry, 5);
    {
        const uint8_t* orig = s.port.exe.At(kBuyBuild, 5);
        if (!orig) SKIP("no exe bytes");
        std::memcpy(entry, orig, 5);
        if (cov::Active()) entry[0] = 0xCC;
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    int32_t* netLocal = reinterpret_cast<int32_t*>(uintptr_t(scrstand::g::kNetLocalGamePos));
    const int32_t savedNetLocal = *netLocal;
    int32_t* remoteOn = reinterpret_cast<int32_t*>(uintptr_t(scrstand::g::kRemoteOn));
    uint32_t* dplay = reinterpret_cast<uint32_t*>(uintptr_t(kDPlayPtr));
    const int32_t savedRemote = *remoteOn;
    const uint32_t savedDPlay = *dplay;
    alignas(4) static uint8_t refHandler[0x10], refDPlay[0x100];
    PausePump myPump;
    int remotes = 0;
    std::mt19937 r(5930);
    int bad = 0, cases = 0, refused = 0, bought = 0, quick = 0, info = 0, tutorialCases = 0;
    std::vector<int> byCount(8, 0);
    const int n = test::Cases(1600);  // 1.8 s per 100 cases
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        const int current = r() % 5 == 0 ? int(r() % 8) : local;
        s.SetPlayers(local, local, current);
        h3::game::TownState town;
        town.type = uint8_t(r() % 9);
        town.owner = int8_t(r() % 6 == 0 ? int(r() % 8) : local);
        int b = int(r() % 44);
        // uitest13 (a stream of its own): a twelfth of the cases are the tutorial's Castle dwelling 2 (the requirement
        // text leaves the blacksmith out: setPrerequisiteText GOG 0x5d5c2f).
        static std::mt19937 tutorialStream(5179);
        const bool tutorialCastle = tutorialStream() % 12 == 0;
        if (tutorialCastle) {
            town.type = 0;
            b = 32;
            ++tutorialCases;
        }
        // setPrerequisiteText's other arms (uitest5), from a stream of its own (the cases' other draws stay as they
        // were): a town that may build (its legal mask) with some or all of the building's requirements built, the
        // tutorial's Castle dwelling 2 without the blacksmith, a second town of the owner with the Capitol, a town
        // without a boat site for the shipyard.
        static std::mt19937 prereq(4407);
        bool tutorial = false, secondCapitol = false;
        if (prereq() % 2 == 0) {
            const h3::game::TownConstants& tc = s.port.townConstants;
            town.buildable = ~uint64_t(0);
            for (int k = int(prereq() % 3); k > 0; --k) town.buildable &= ~h3::game::BuildingBit(int(prereq() % 44));
            const uint64_t req = tc.requirements[town.type][b];
            const uint32_t how = prereq() % 3;  // all, some, or none of the requirements
            for (int i = 0; i < 44; ++i)
                if ((req & h3::game::BuildingBit(i)) && (how == 0 || (how == 1 && prereq() % 2)))
                    town.built |= h3::game::BuildingBit(i);
            town.builtIncluded = town.built;
            for (int i = 0; i < 44; ++i)
                if (town.built & h3::game::BuildingBit(i)) town.builtIncluded |= tc.included[town.type * 44 + i];
            tutorial = prereq() % 6 == 0;
            secondCapitol = b == 13 && prereq() % 2 == 0;
            if (b == 6 && prereq() % 3 == 0) town.boatX = 0xff;
        }
        if (tutorialCastle) tutorial = true;
        // The cost (the port's list) and the current player's resources around it.
        h3::adv::OwnershipContext own;
        own.tables = &s.port.heroTables;
        own.townConstants = &s.port.townConstants;
        own.localPlayer = local;
        own.activePlayer = true;
        own.checkEndGame = [] { return 0; };
        h3::adv::TownBuyContext buy;
        buy.own = &own;
        buy.costs = &s.port.db.buildingCosts;
        buy.stablesBonus = uistand::At<int32_t>(ref::Addr{kStablesBonusEng, 0});
        for (auto& p : g.players)
            for (auto& v : p.resources) v = Between(r, 0, 40);
        const std::optional<h3::town::CostList> cost =
            h3::town::BuildCostList(town, b, *buy.costs, own.townConstants);
        if (cost) {
            ++byCount[size_t(std::min<int>(cost->count, 7))];
            auto& res = g.players[size_t(current)].resources;
            for (int i = 0; i < cost->count; ++i) {
                const int k = cost->types[size_t(i)];
                res[size_t(k)] = std::max(0, cost->amounts[size_t(i)] + Between(r, -3, 3) * (k == 6 ? 500 : 1));
            }
        }
        g.towns.assign(1, town);
        if (secondCapitol && town.owner >= 0) {
            h3::game::TownState other = town;
            other.number = 1;
            other.built = other.builtIncluded = h3::game::BuildingBit(13);
            g.towns.push_back(other);
            auto& pt = g.playerTowns[size_t(town.owner)];
            pt.towns[size_t(pt.count++)] = 1;
            g.players[size_t(town.owner)].townCount = pt.count;
        }
        g.tutorial = tutorial;
        s.SyncGame();
        s.refGame[0x1f69d] = uint8_t(tutorial);
        s.ViewTown(0);
        s.Reset(uint32_t(r()));
        *netLocal = r() % 5 == 0 ? int32_t(r() % 8) : int32_t(town.owner);
        const bool quickView = r() % 6 == 0;
        const bool infoOnly = !quickView && r() % 4 == 0;
        const int choice = int(r() % 3);  // 0 Enter, 1 Escape, 2 hovers then Enter
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        if (choice == 2)
            for (int i = Between(r, 1, 8); i > 0; --i) {
                Message m;
                m.id = kMsgMouseMove;
                m.codeX = m.mouseX = 0xca + Between(r, 0, 0x18a);
                m.codeY = m.mouseY = 0x28 + Between(r, 0, 0x207);
                s.Post(m);
            }
        if (!quickView) {
            Message k;
            k.id = kMsgKeyDown;
            k.codeX = choice == 1 ? kKeyEscape : 0x1c;
            s.Post(k);
            k.id = kMsgKeyUp;
            s.Post(k);
        }
        s.escapeWhenDone = true;
        s.escapeAlsoRightUp = quickView;
        // A network game now and then: g_remoteOn with a session whose message handler is the image's own
        // CNetMsgHandlerPause (its checkHandleNet does nothing) - the popup latch and the pump's calls.
        const bool remote = r() % 4 == 0;
        const uint8_t pumpLatch = uint8_t(r() % 2);
        std::memset(refHandler, 0, sizeof refHandler);
        scrstand::Put32(refHandler, kPauseHandlerVtable);
        refHandler[4] = pumpLatch;
        std::memset(refDPlay, 0, sizeof refDPlay);
        scrstand::Put32(refDPlay + 0xf0, uint32_t(uintptr_t(refHandler)));
        *remoteOn = remote ? 1 : 0;
        *dplay = remote ? uint32_t(uintptr_t(refDPlay)) : 0;
        scrstand::Put32(s.refTownManager.data() + kObjToBuild, 0x5a5a5a5a);
        const bool trace = std::getenv("H3_TRACE") != nullptr;
        if (trace) std::fprintf(stderr, "case %d b %d remote %d quick %d info %d choice %d image\n", c, b, int(remote), int(quickView), int(infoOnly), choice);
        const int ret = ref::CallThis<int>(kBuyBuild, static_cast<void*>(s.refTownManager.data()), b, int(infoOnly),
                                           int(quickView));
        *remoteOn = 0;
        *dplay = 0;
        // Ours: the window and the payment (h3/ui/screens/buy_build) over the same posted input.
        s.world.netLocalPlayer = *netLocal;
        int myObj = 0x5a5a5a5a;
        s.world.townObjToBuild = &myObj;
        s.world.remoteOn = remote;
        s.world.netPump = remote ? &myPump : nullptr;
        myPump.inPopup = pumpLatch;
        if (trace) std::fprintf(stderr, "  ours\n");
        const int ours = s.AfterRefusal([&] { return h3::ui::screens::RunBuyBuild(s.world, b, infoOnly, quickView); });
        s.escapeAlsoRightUp = false;
        s.world.remoteOn = false;
        s.world.netPump = nullptr;
        s.world.townObjToBuild = nullptr;
        const bool buys = ret == 1;
        ++cases;
        quick += quickView;
        info += infoOnly;
        remotes += remote;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        std::string d = s.Compare();
        if (ret != ours) d += "return " + std::to_string(ret) + " vs " + std::to_string(ours) + " ";
        const int32_t obj = int32_t(h3mtest::U32At(s.refTownManager.data() + kObjToBuild));
        if (obj != myObj) d += "m_objToBuild " + std::to_string(obj) + " vs " + std::to_string(myObj) + " ";
        if (remote && refHandler[4] != myPump.inPopup) d += "the popup latch ";
        for (int p = 0; p < 8 && d.empty(); ++p) {
            const uint8_t* pl = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p;
            for (int k = 0; k < 7; ++k)
                if (h3mtest::U32At(pl + 0x9c + 4 * k) != uint32_t(g.players[size_t(p)].resources[size_t(k)]))
                    d += "resources of player " + std::to_string(p) + " ";
        }
        bought += buys;
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " (type " + std::to_string(town.type) +
                                               ", building " + std::to_string(b) + "): " + d);
    }
    *netLocal = savedNetLocal;
    *remoteOn = savedRemote;
    *dplay = savedDPlay;
    s.refGame[0x1f69d] = 0;
    s.game.tutorial = false;
    std::memcpy(entry, patched, 5);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    std::printf("  %d purchases (%d not reproduced, %d bought, %d quick views, %d info only, %d network), costs of 1..7 "
                "kinds:", cases, refused, bought, quick, info, remotes);
    for (int k = 1; k <= 7; ++k) std::printf(" %d", byCount[size_t(k)]);
    std::printf("\n");
    std::printf("  %d tutorial Castle dwelling 2 cases\n", tutorialCases);
    CHECK(bought > 0);
    CHECK_EQ(bad, 0);
}

// TH-F16: town::buildBuilding's library arm of a Tower whose stored mage level is above 5 (a hacked save): the
// original's inlined setSpellsAvailable reads the guild table past its five levels, scans past the spells array and
// writes past guildSpells into the town's name (its heap string): ours refuses there (the image is not run). Levels
// 0..5 go on past that point (the control: their refusal, if any, is elsewhere and the same for every level).
TEST(Diff_TownLibraryMageLevel) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    h3::adv::OwnershipContext own;
    own.tables = &s.port.heroTables;
    own.townConstants = &s.port.townConstants;
    own.checkEndGame = [] { return 0; };
    h3::adv::TownBuyContext buy;
    buy.own = &own;
    buy.costs = &s.port.db.buildingCosts;
    buy.convertObject = [](int32_t) { return 0; };
    constexpr int kTower = 2, kLibrary = 22;
    int refusedPast = 0, past = 0, inRange = 0, inRangeRefused = 0;
    for (const int level : {0, 1, 3, 5, 6, 7, 20, 64, 127}) {
        h3::game::TownState t;
        t.type = kTower;
        t.owner = 0;
        t.mageLevel = int8_t(level);
        t.built = t.builtIncluded = h3::game::BuildingBit(0) | h3::game::BuildingBit(10);
        for (auto& row : t.spells)
            for (auto& v : row) v = -1;
        s.game.towns.assign(1, t);
        const int ret = h3::adv::BuildBuilding(s.game, 0, kLibrary, false, false, buy);
        if (level > 5) {
            ++past;
            refusedPast += ret == h3::map::kNotReproduced;
        } else {
            ++inRange;
            inRangeRefused += ret == h3::map::kNotReproduced;
        }
    }
    std::printf("  TH-F16: %d of %d mage levels past 5 refused; %d of %d levels 0..5 refused (elsewhere)\n", refusedPast,
                past, inRangeRefused, inRange);
    CHECK_EQ(refusedPast, past);
    CHECK_EQ(inRangeRefused, 0);
}
