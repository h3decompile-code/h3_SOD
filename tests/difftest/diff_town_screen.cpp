// Diff tests of the town screen itself and its last windows (src/h3/ui/screens): the blacksmith, the shipyard, the
// thieves' guild and the town screen (TTownScreenWindow with townManager). As diff_town_screens.cpp: each window runs
// with the image's code and with ours over the same game (screen_stand.h); the screens, the update rectangles, the
// message boxes, other windows' calls and the game afterwards are compared.
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "difftest/chat_lines.h"
#include "difftest/blank_text.h"
#include "difftest/cache_guard.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/hero_stand.h"
#include "difftest/screen_stand.h"
#include "difftest/throw_catch.h"
#include "difftest/town_stand.h"
#include "difftest/rng_trace.h"
#include "app/control/image_file.h"
#include "h3/map/game_memory.h"
#include "h3/game/town_data.h"
#include "h3/ui/screens/blacksmith.h"
#include "h3/ui/screens/thieves_guild.h"
#include "h3/ui/screens/town_exchange.h"
#include "h3/ui/screens/town_screen.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;

namespace {

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

struct Rect {
    int x, y, w, h;
};

// A mouse move, then optionally a left or right click, at a random point of a rectangle.
void PostAt(std::mt19937& r, scrstand::Screens& s, const Rect& t, int kind) {
    Message m;
    m.codeX = m.mouseX = t.x + Between(r, 0, t.w - 1);
    m.codeY = m.mouseY = t.y + Between(r, 0, t.h - 1);
    m.id = kMsgMouseMove;
    s.Post(m);
    if (kind == 1) {
        m.id = kMsgLeftDown;
        s.Post(m);
        m.id = kMsgLeftUp;
        s.Post(m);
    } else if (kind == 2) {
        m.id = kMsgRightDown;
        s.Post(m);
        m.id = kMsgRightUp;
        s.Post(m);
    }
}

// The players' resources and the local player (human, local, current or not).
int RandomPlayers(std::mt19937& r, scrstand::Screens& s, int goldLow, int goldHigh) {
    h3::map::NewMapGame& g = s.game;
    g.players = {};
    g.playerTowns = {};
    const int local = int(r() % 8);
    for (auto& p : g.players) {
        for (auto& v : p.resources) v = int32_t(r() % 60);
        p.resources[6] = Between(r, goldLow, goldHigh);
    }
    s.world.playerIsLocal = {};
    s.world.playerIsLocal[size_t(local)] = 1;
    g.players[size_t(local)].human = 1;
    const int current = r() % 4 == 0 ? int(r() % 8) : local;
    s.SetPlayers(local, local, current);
    return local;
}

constexpr uistand::GogAddr kDoBlacksmith = 0x5d1d30, kDoShipyard = 0x5d2720, kBlacksmithArtifactsVa = 0x6aa9f8;
constexpr int kWarMachineSlot[3] = {13, 15, 14};  // ballista (4), first aid tent (6), ammo cart (5): the body slots

}  // namespace

// The blacksmith (doBlacksmith with TBlacksmithWindow): every town type's machine, a visiting hero with or without
// it, the local player's gold around the price, the current player local or not, no hero (the message); hovers,
// right clicks (the machine's description), buying or leaving; the hero, the gold and the message box after.
TEST(Diff_TownBlacksmith) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    // g_blacksmithArtifacts as the CRT initializer 0x5c2e20 leaves it (the stand does not run it): {artifact, -1}.
    for (int k = 0; k < 9; ++k) {
        s.st.SetGlobal(kBlacksmithArtifactsVa + 8 * k, uint32_t(kBlacksmithArtifacts[size_t(k)]));
        s.st.SetGlobal(kBlacksmithArtifactsVa + 8 * k + 4, uint32_t(-1));
    }
    std::mt19937 r(7171);
    int bad = 0, cases = 0, refused = 0, bought = 0, noHero = 0, dimmed = 0, blankCases = 0;
    const int n = test::Cases(240);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        const int local = RandomPlayers(r, s, 0, 3000);
        h3::game::TownState town;
        town.type = uint8_t(r() % 9);
        town.owner = int8_t(local);
        const int hero = r() % 8 == 0 ? -1 : int(r() % h3::game::kHeroCount);
        town.visitingHero = hero;
        if (hero != -1) {
            g.heroes[size_t(hero)] = h3::game::HeroState();
            g.heroes[size_t(hero)].id = hero;
            g.heroes[size_t(hero)].owner = int8_t(local);
            const int machine = kBlacksmithArtifacts[town.type];
            if (r() % 3 == 0) g.heroes[size_t(hero)].bodyArtifacts[kWarMachineSlot[machine == 4 ? 0 : machine == 6 ? 1 : 2]] = {machine, -1};
        } else {
            ++noHero;
        }
        g.towns.assign(1, town);
        s.SyncGame();
        s.ViewTown(0);
        s.Reset(uint32_t(r()));
        s.FillNewFrom(kDoBlacksmith, kDoBlacksmith + 0x1be);
        // oor-close-hero (a stream of its own): one case in three with the war machines' ARTRAITS.TXT descriptions empty
        // on both sides (an edited LOD): the right click shows getDescription's empty string, a string without a
        // buffer (TBlacksmithWindow::setRightClickText's c_str arm, GOG 0x5d1aec).
        static std::mt19937 blankStream(0x5d1aec);
        blanktext::BlankArtifactDescriptions blank(s.port.db.artifacts, blankStream() % 3 == 0,
                                                   [](int id) { return id >= 3 && id <= 6; });
        blankCases += blank.On();

        const Rect buy{235 + 42, 106 + 312, 64, 30}, cancel{235 + 224, 106 + 312, 64, 30}, machineRect{235 + 64, 106 + 50, 200, 150};
        const std::vector<Rect> targets{buy, cancel, machineRect, {235, 106, 329, 388}};
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        for (int i = Between(r, 0, 10); i > 0; --i) PostAt(r, s, targets[r() % targets.size()], r() % 3 == 0 ? 2 : 0);
        if (r() % 2) PostAt(r, s, buy, 1);
        s.escapeWhenDone = true;
        for (int k = 0; k < 4; ++k) s.Answer(0x7801);

        h3::map::OwnedArtifactContext art;
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        art.tables = &s.port.heroTables;
        art.world = &hw;
        art.players = &g.players;
        art.header = &g.map.header;
        art.isDead = &g.isDead;
        art.currentPlayer = s.world.currentPlayer;
        art.localPlayer = local;

        const int32_t gold0 = g.players[size_t(s.world.currentPlayer)].resources[6];
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        ref::CallFast<void>(kDoBlacksmith, hero, int(town.type));
        uistand::g_clock = clock0;
        s.AfterRefusal([&] { RunBlacksmith(s.world, hero, town.type, &art); });

        std::string d = s.Compare();
        if (d.empty()) d = s.CompareHeroes();
        for (int p = 0; p < 8 && d.empty(); ++p) {
            const uint8_t* pl = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p;
            for (int k = 0; k < 7; ++k)
                if (h3mtest::U32At(pl + 0x9c + 4 * k) != uint32_t(g.players[size_t(p)].resources[size_t(k)]))
                    d = "resources of player " + std::to_string(p);
        }
        if (d.empty() && uistand::At<uint32_t>(uistand::g::kTimers) != s.st.ui.timers[0]) d = "the animation timer";
        ++cases;
        bought += g.players[size_t(s.world.currentPlayer)].resources[6] != gold0;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
        dimmed += hero != -1 && g.players[size_t(local)].resources[6] < 1000;
    }
    s.FillNewFrom(0, 0);
    std::printf("  %d blacksmiths (%d not reproduced, %d without a hero, %d bought, %d short of gold)\n", cases, refused,
                noHero, bought, dimmed);
    std::printf("  oor-close-hero: %d blacksmiths with the machines' descriptions empty\n", blankCases);
    CHECK(bought > 0 && noHero > 0 && blankCases > 0);
    CHECK_EQ(bad, 0);
}

// The shipyard (doShipyard with TShipWindow): the towns with a boat of their own (Castle, Necropolis, Fortress,
// Conflux), the local player's gold and wood around the price, the current player local or not; hovers, right
// clicks, the boat's animation, buying or leaving (the window manager's return).
TEST(Diff_TownShipyard) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    std::mt19937 r(7272);
    int bad = 0, cases = 0, refused = 0, bought = 0, longWaits = 0;
    static const int kTypes[4] = {0, 4, 7, 8};
    const int n = test::Cases(160);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        const int local = RandomPlayers(r, s, 500, 1500);
        g.players[size_t(local)].resources[0] = Between(r, 5, 15);
        h3::game::TownState town;
        town.type = uint8_t(kTypes[r() % 4]);
        town.owner = int8_t(local);
        g.towns.assign(1, town);
        s.SyncGame();
        s.ViewTown(0);
        s.Reset(uint32_t(r()));
        const Rect buy{235 + 42, 106 + 312, 64, 30}, cancel{235 + 224, 106 + 312, 64, 30};
        const std::vector<Rect> targets{buy, cancel, {235, 106, 329, 388}};
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        for (int i = Between(r, 0, 12); i > 0; --i) PostAt(r, s, targets[r() % targets.size()], r() % 3 == 0 ? 2 : 0);
        // uitest13 (a stream of its own): a third of the windows stay open for 40..80 more key presses of a key no
        // widget takes (the animation runs on the messages other than the mouse moves), long enough for the boat's
        // animation to wrap to its first frame (windowHandler GOG 0x5d2622).
        static std::mt19937 waitStream(4813);
        if (waitStream() % 3 == 0) {
            for (int i = 40 + int(waitStream() % 41); i > 0; --i) {
                Message k;
                k.id = kMsgKeyDown;
                k.codeX = 0x30;  // B
                s.Post(k);
                k.id = kMsgKeyUp;
                s.Post(k);
            }
            ++longWaits;
        }
        if (r() % 2) PostAt(r, s, buy, 1);
        s.escapeWhenDone = true;

        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        uistand::At<uint32_t>(uistand::g::kTimers) = clock0;
        ref::CallFast<void>(kDoShipyard, int(town.type));
        uistand::g_clock = clock0;
        s.st.ui.timers[0] = clock0;
        RunShipyard(s.world, town.type);

        std::string d = s.Compare();
        int32_t refHover;
        std::memcpy(&refHover, s.st.refWm + 0x3c, 4);
        if (d.empty() && refHover != s.st.wm->lastHover) d = "last hover";
        if (d.empty() && uistand::At<uint32_t>(uistand::g::kTimers) != s.st.ui.timers[0]) d = "the animation timer";
        ++cases;
        if (s.st.wm->dialogReturn == ShipWindow::kBuy) ++bought;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d shipyards (%d not reproduced, %d bought, %d kept open longer)\n", cases, refused, bought, longWaits);
    CHECK(bought > 0);
    CHECK_EQ(bad, 0);
}

namespace {
namespace tg {  // GOG addresses
constexpr uistand::GogAddr kCtor = 0x5c8190, kDtor = 0x5c9690;
constexpr uint32_t kPlayerCount = 0x1f634, kIsDead = 0x1f636, kObelisks = 0x4e3e9;
}  // namespace tg

// A random hero of a player: army, primary skills, artifacts on the body and in the backpack.
void RandomHero(std::mt19937& r, scrstand::Screens& s, int id, int owner) {
    h3::game::HeroState& h = s.game.heroes[size_t(id)];
    h = h3::game::HeroState();
    h.id = id;
    h.owner = int8_t(owner);
    h.picture = uint8_t(r() % h3::game::kHeroCount);
    for (int k = 0; k < 7; ++k) {
        h.armyTypes[k] = r() % 3 == 0 ? -1 : scrstand::RealCreature(s.port, int(r() % 145));
        h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : int32_t(r() % 6 == 0 ? 0 : 1 + r() % 200);
    }
    for (int k = 0; k < 4; ++k) h.primarySkill[k] = int8_t(r() % 5 == 0 ? int(r() % 256) - 128 : int(r() % 30));
    for (int k = 0; k < 19; ++k)
        if (r() % 4 == 0) h.bodyArtifacts[k] = {int32_t(r() % 3 == 0 ? r() % 7 : 7 + r() % 120), -1};
    const int pack = int(r() % 5);
    for (int k = 0; k < pack; ++k) h.backpack[k] = {int32_t(r() % 3 == 0 ? 3 + r() % 4 : 7 + r() % 120), -1};
    h.backpackCount = uint8_t(pack);
}
}  // namespace

// The thieves' guild (TThievesGuildWindow with setupThievesGuild): random games of 8 players (some dead, humans and
// computers with personalities), towns with taverns and the Castle's brotherhood, heroes with armies, skills and
// artifacts, garrisons, resources, obelisks; the guild count given or the local player's (-1); every category's
// ranking with ties, the best heroes and creatures; then hovers and right clicks (the descriptions, the local
// player's hero and creature).
TEST(Diff_TownThievesGuild) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    const uint8_t* orig = s.port.exe.At(tg::kCtor, 5);
    if (!orig) SKIP("no constructor bytes");
    uistand::BytePatch realCtor(tg::kCtor, std::vector<uint8_t>(orig, orig + 5));  // undo the stand's fake
    std::mt19937 r(7373);
    int bad = 0, cases = 0, refused = 0, views = 0, heroesShown = 0, creaturesShown = 0, allNine = 0, wild = 0;
    int idProbes = 0, idRefused = 0, idFaults = 0;
    std::map<int, int> refusedAt;
    const int n = test::Cases(160);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        const int local = RandomPlayers(r, s, 0, 30000);
        for (auto& p : g.players) {
            for (auto& v : p.resources) v = int32_t(r() % 4 == 0 ? r() % 5 : r() % 40);
            p.resources[6] = int32_t(r() % 3 == 0 ? (r() % 4) * 1000 : r() % 50000);
            p.human = uint8_t(r() % 3 == 0);
            p.aiType = int32_t(r() % 4);
            p.heroCount = 0;
            p.heroes.fill(-1);
        }
        g.players[size_t(local)].human = 1;
        g.playerCount = 8;
        g.isDead = {};
        for (int p = 0; p < 8; ++p)
            if (p != local && r() % 4 == 0) g.isDead[size_t(p)] = 1;
        for (auto& o : g.visits.obelisks) o = uint8_t(r() % 3 == 0 ? r() : 0);
        for (size_t i = 0; i < g.heroes.size(); ++i) {
            g.heroes[i] = h3::game::HeroState();
            g.heroes[i].id = int(i);
        }
        int nextHero = int(r() % 40);
        for (int p = 0; p < 8; ++p) {
            if (g.isDead[size_t(p)]) continue;
            const int count = int(r() % 5);
            for (int k = 0; k < count && nextHero < h3::game::kHeroCount; ++k) {
                RandomHero(r, s, nextHero, p);
                g.players[size_t(p)].heroes[size_t(k)] = nextHero;
                g.players[size_t(p)].heroCount = int8_t(k + 1);
                nextHero += 1 + int(r() % 3);
            }
        }
        g.towns.clear();
        for (int t = 0, towns = int(r() % 10); t < towns; ++t) {
            h3::game::TownState town;
            town.type = uint8_t(r() % 9);
            town.number = uint8_t(t);
            const int owner = r() % 5 == 0 ? -1 : int(r() % 8);
            town.owner = int8_t(owner >= 0 && g.isDead[size_t(owner)] ? -1 : owner);
            if (r() % 2) town.built |= h3::game::BuildingBit(5);
            if (r() % 3 == 0) town.built |= h3::game::BuildingBit(22);
            if (r() % 4 == 0) town.builtIncluded |= h3::game::BuildingBit(5);
            town.builtIncluded |= town.built;
            for (int k = 0; k < 7; ++k) {
                town.garrisonTypes[k] = r() % 3 ? -1 : scrstand::RealCreature(s.port, int(r() % 145));
                town.garrisonCounts[k] = town.garrisonTypes[k] == -1 ? 0 : int32_t(1 + r() % 100);
            }
            if (r() % 5 == 0) town.visitingHero = int(r() % 8);
            g.towns.push_back(town);
            if (town.owner >= 0) {
                auto& pl = g.players[size_t(town.owner)];
                g.playerTowns[size_t(town.owner)].towns[size_t(pl.townCount)] = t;
                ++pl.townCount;
            }
        }
        // BT-Q7-8: a hacked army slot type outside the table (a save can carry any int32): the original reads
        // akCreatureTypeTraits[type] unchecked - static exe rows (-8..-1 and past 150) count in the strength ranks
        // and the best creature; ours reads them through game::CreatureRowI32, refusing only unknown memory.
        // The best creature (4+ guilds) of a type outside the table draws TwCrPort.def frame type+2 from heap memory
        // in the image (a fault there): wild types other than -2 (AI value 0, never the best) keep the guilds below 4.
        bool lowGuilds = false;
        if (r() % 4 == 0) {
            static const int32_t kWild[] = {-2, -3, -5, -8, 150, 151, 153, 160, 300, 555, -300};
            const int32_t type = kWild[r() % (sizeof kWild / sizeof kWild[0])];
            lowGuilds = type != -2;
            std::vector<int> heroes;
            for (int p = 0; p < 8; ++p)
                for (int k = 0; k < g.players[size_t(p)].heroCount; ++k) heroes.push_back(g.players[size_t(p)].heroes[size_t(k)]);
            if (!heroes.empty() && r() % 2) {
                h3::game::HeroState& h = g.heroes[size_t(heroes[r() % heroes.size()])];
                const int slot = int(r() % 7);
                h.armyTypes[slot] = type;
                h.armyCounts[slot] = int32_t(1 + r() % 50);
                ++wild;
            } else if (!g.towns.empty()) {
                h3::game::TownState& t = g.towns[r() % g.towns.size()];
                const int slot = int(r() % 7);
                t.garrisonTypes[slot] = type;
                t.garrisonCounts[slot] = int32_t(1 + r() % 50);
                ++wild;
            }
        }
        s.SyncGame();
        uint8_t* game = s.refGame;
        game[tg::kPlayerCount] = g.playerCount;
        std::memcpy(game + tg::kIsDead, g.isDead.data(), 8);
        std::memcpy(game + tg::kObelisks, g.visits.obelisks.data(), 48);
        for (int p = 0; p < 8; ++p)
            scrstand::Put32(game + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p + 0x34,
                            uint32_t(g.players[size_t(p)].aiType));
        s.Reset(uint32_t(r()));
        const int guilds = lowGuilds ? int(r() % 4) : r() % 3 == 0 ? -1 : int(r() % 7);
        allNine += guilds >= 5 || (guilds == -1 && NumThievesGuilds(s.world, local) >= 5);

        // QR-F-12, a stream of its own (one case in six): every listed hero's record id (+0x1a) set past the heroes
        // array (156..2^31-1, a hacked save). setupThievesGuild's getHero(id) then reads a record past the array: its
        // portrait index is heap or unmapped (re/notes/q7-asm-qr.md). Ours must refuse without reading past
        // game->heroes; the image runs under CallGuarded only where ours refused.
        static std::mt19937 idStream(0x5de0f9);
        if (idStream() % 6 == 0) {
            const int probeGuilds = int(1 + idStream() % 6);  // the best heroes are listed from one guild on
            const int32_t probeId = idStream() % 2 ? int32_t(156 + idStream() % 100) : int32_t(idStream() >> 1);
            std::vector<std::pair<int, int32_t>> saved;
            for (int p = 0; p < 8; ++p)
                for (int k = 0; k < g.players[size_t(p)].heroCount; ++k) {
                    const int hi = g.players[size_t(p)].heroes[size_t(k)];
                    saved.push_back({hi, g.heroes[size_t(hi)].id});
                    g.heroes[size_t(hi)].id = probeId;
                    scrstand::Put32(s.RefHero(hi) + 0x1a, uint32_t(probeId));
                }
            s.world.refused = s.world.crashed = false;
            { ThievesGuildWindow mine(s.world, probeGuilds); }
            const bool myRefused = s.world.refused;
            if (myRefused && !saved.empty()) {
                std::vector<uint8_t> pwin(0x100, 0);
                const uint32_t fault = throwcatch::CallGuarded(
                    [&] { ref::CallThis<void*>(tg::kCtor, static_cast<void*>(pwin.data()), probeGuilds); });
                idFaults += fault != 0;
                ++idRefused;
            }
            for (const auto& [hi, id] : saved) {
                g.heroes[size_t(hi)].id = id;
                scrstand::Put32(s.RefHero(hi) + 0x1a, uint32_t(id));
            }
            s.world.refused = s.world.crashed = false;
            idProbes += !saved.empty();
            continue;
        }

        std::vector<Rect> targets;
        for (int k = 0; k < 8; ++k) {
            targets.push_back({66 * k + 0x104, 0x168, 0x30, 0x20});
            targets.push_back({66 * k + 0xff, 0x1de, 0x3a, 0x40});
            targets.push_back({66 * k + 0x102, 0x18c, 0x35, 0x2c});
        }
        targets.push_back({747, 556, 48, 40});
        targets.push_back({0, 0, 800, 600});
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        for (int i = Between(r, 0, 14); i > 0; --i) PostAt(r, s, targets[r() % targets.size()], r() % 3 == 0 ? 2 : 0);
        s.escapeWhenDone = true;
        for (int k = 0; k < 16; ++k) s.Answer(0x7801);

        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        std::vector<uint8_t> rwin(0x100, 0);
        ref::CallThis<void*>(tg::kCtor, static_cast<void*>(rwin.data()), guilds);
        const int refCalls = s.RunRef(rwin.data(), 400);
        ref::CallThis<void>(tg::kDtor, static_cast<void*>(rwin.data()));
        uistand::g_clock = clock0;
        int myCalls = 0;
        {
            ThievesGuildWindow mine(s.world, guilds);
            for (int k = 0; k < 8; ++k) {
                heroesShown += mine.GetWidget(ThievesGuildWindow::kHero0 + k) != nullptr;
                creaturesShown += mine.GetWidget(ThievesGuildWindow::kCreature0 + k) != nullptr;
            }
            if (!s.world.refused) myCalls = s.RunMine(mine, 400);
        }
        views += int(s.host.calls.size());
        std::string d = s.Compare();
        if (d.empty() && refCalls != myCalls) d = "handler calls " + std::to_string(refCalls) + " vs " + std::to_string(myCalls);
        ++cases;
        if (s.Refused()) {
            ++refused;
            ++refusedAt[s.world.refused ? s.world.refusedAt : 0];
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    for (const auto& [line, k] : refusedAt) std::printf("  refused at line %d: %d\n", line, k);
    std::printf("  %d with a hacked army type\n", wild);
    std::printf("  %d guilds (%d not reproduced, %d with all nine rows), %d heroes and %d creatures shown, %d views\n",
                cases, refused, allNine, heroesShown, creaturesShown, views);
    std::printf("  QR-F-12: %d hero-id probes, %d refused by ours (%d of them faulted in the image)\n", idProbes,
                idRefused, idFaults);
    CHECK(heroesShown > 0 && creaturesShown > 0 && allNine > 0);
    CHECK_EQ(idRefused, idProbes);
    CHECK_EQ(bad, 0);
}

// OORR-Q7-5: getCategoryStats with m_numPlayers 9 or 10 (a save's raw byte): "players" 8 and 9 are the bytes after
// m_players[7] (player 8: m_towns' vector, then hero 0; player 9: hero 0), their m_playerDisabled bytes the date's
// day word. Random thieves'-guild games as above with hero 0's bytes under player 9's hero and town lists made valid
// lists (or hacked counts); every category 0..8 of ours (PlayerCategoryStat per player) against the image's
// getCategoryStats over 9 or 10 players. The image runs only where ours reproduces every player (a refusal of ours is
// an id the original turns into NULL or an unknown byte).
TEST(Diff_CategoryStatsTenPlayers) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    constexpr ref::Addr kCategoryStats = {0x5df270, 0x5df650};  // fastcall getCategoryStats(cat, i32* values, i8* order)
    constexpr uint32_t kSetupHandicap = 0x1f6a0 + 8;
    // Player 9's record on hero 0 (game +0x21778 - +0x21620): +0x01 count, +0x08 ids, +0x3e town count, +0x40 towns.
    constexpr size_t kP9 = 0x21778 - 0x21620;
    std::mt19937 r(5150);
    int bad = 0, compared = 0, refused = 0, alive8 = 0, alive9 = 0, listed9 = 0;
    const int n = test::Cases(240);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        RandomPlayers(r, s, 0, 30000);
        for (auto& p : g.players) {
            for (auto& v : p.resources) v = int32_t(r() % 40);
            p.resources[6] = int32_t(r() % 50000);
            p.human = uint8_t(r() % 3 == 0);
            p.heroCount = 0;
            p.heroes.fill(-1);
        }
        g.isDead = {};
        for (int p = 0; p < 8; ++p) g.isDead[size_t(p)] = uint8_t(r() % 4 == 0);
        for (auto& o : g.visits.obelisks) o = uint8_t(r() % 3 == 0 ? r() : 0);
        for (size_t i = 0; i < g.heroes.size(); ++i) {
            g.heroes[i] = h3::game::HeroState();
            g.heroes[i].id = int(i);
        }
        int nextHero = 1 + int(r() % 20);
        for (int p = 0; p < 8; ++p) {
            if (g.isDead[size_t(p)]) continue;
            const int count = int(r() % 4);
            for (int k = 0; k < count && nextHero < h3::game::kHeroCount; ++k) {
                RandomHero(r, s, nextHero, p);
                g.players[size_t(p)].heroes[size_t(k)] = nextHero;
                g.players[size_t(p)].heroCount = int8_t(k + 1);
                nextHero += 1 + int(r() % 3);
            }
        }
        g.towns.clear();
        for (int t = 0, towns = int(r() % 8); t < towns; ++t) {
            h3::game::TownState town;
            town.type = uint8_t(r() % 9);
            town.number = uint8_t(t);
            town.owner = int8_t(r() % 4 == 0 ? -1 : r() % 9 == 0 ? 9 : int(r() % 8));
            if (r() % 2) town.built |= h3::game::BuildingBit(5);
            town.builtIncluded |= town.built;
            for (int k = 0; k < 7; ++k) {
                town.garrisonTypes[k] = r() % 3 ? -1 : scrstand::RealCreature(s.port, int(r() % 145));
                town.garrisonCounts[k] = town.garrisonTypes[k] == -1 ? 0 : int32_t(1 + r() % 100);
            }
            g.towns.push_back(town);
        }
        // Hero 0's bytes under player 9's lists: up to 3 heroes and 2 towns of the game, or a hacked count.
        RandomHero(r, s, 0, -1);
        std::array<uint8_t, h3::game::kHeroStateSize> b{};
        h3::game::HeroToBytes(g.heroes[0], b.data());
        const int heroes9 = r() % 6 == 0 ? int(int8_t(r())) : int(r() % 4);
        b[kP9 + 1] = uint8_t(heroes9);
        for (int k = 0; k < 4; ++k) {
            const uint32_t id = uint32_t(1 + r() % (h3::game::kHeroCount - 1));
            std::memcpy(b.data() + kP9 + 8 + 4 * k, &id, 4);
        }
        b[kP9 + 0x3e] = uint8_t(g.towns.empty() ? 0 : r() % 3);
        for (int k = 0; k < 2; ++k) b[kP9 + 0x40 + k] = uint8_t(g.towns.empty() ? 0 : r() % g.towns.size());
        h3::game::HeroFromBytes(b.data(), g.heroes[0]);
        std::array<uint8_t, h3::game::kHeroStateSize> back{};
        h3::game::HeroToBytes(g.heroes[0], back.data());
        if (std::memcmp(back.data() + kP9, b.data() + kP9, 0x60) != 0) {
            test::Fail(__FILE__, __LINE__, "hero 0's bytes under player 9 do not round-trip");
            break;
        }
        // The day word: its low byte disables player 8, the high byte player 9.
        static const uint16_t kDays[] = {0, 0x100, 3, 0x103, 5};
        g.date.day = kDays[r() % 5];
        const int count = 9 + int(r() % 2);
        g.playerCount = uint8_t(count);
        s.SyncGame();
        uint8_t* game = s.refGame;
        game[tg::kPlayerCount] = uint8_t(count);
        std::memcpy(game + tg::kIsDead, g.isDead.data(), 8);
        std::memcpy(game + tg::kObelisks, g.visits.obelisks.data(), 48);
        h3::map::GameMemory m(g);
        for (int p = 8; p < 10; ++p) game[kSetupHandicap + p] = m.U8(int64_t(kSetupHandicap) + p).value_or(0);
        alive8 += (g.date.day & 0xff) == 0;
        alive9 += count == 10 && (g.date.day >> 8) == 0;
        listed9 += count == 10 && (g.date.day >> 8) == 0 && heroes9 > 0;
        for (int category = 0; category <= 8; ++category) {
            std::array<int32_t, 10> ours{};
            bool ok = true;
            for (int p = 0; p < count && ok; ++p) {
                const std::optional<int32_t> v = h3::ui::screens::PlayerCategoryStat(s.world, category, p);
                if (!v) ok = false;
                else ours[size_t(p)] = *v;
            }
            if (!ok) {
                ++refused;
                continue;
            }
            int32_t values[10] = {};
            int8_t order[10] = {};
            ref::CallFast<void>(kCategoryStats, category, static_cast<void*>(values), static_cast<void*>(order));
            ++compared;
            for (int p = 0; p < count; ++p)
                if (values[p] != ours[size_t(p)] || order[p] != p) {
                    if (bad++ < 8)
                        test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " category " + std::to_string(category) +
                                                           " player " + std::to_string(p) + ": " + std::to_string(values[p]) +
                                                           " / " + std::to_string(ours[size_t(p)]));
                    break;
                }
        }
    }
    std::printf("  %d category runs compared, %d not reproduced; player 8 alive %d, player 9 alive %d (%d with heroes)\n",
                compared, refused, alive8, alive9, listed9);
    CHECK(compared > 0 && alive9 > 0 && listed9 > 0);
    CHECK_EQ(bad, 0);
}

namespace {
h3::game::TownState RandomTown(std::mt19937& r, const h3::game::TownConstants& tc) {
    h3::game::TownState t;
    t.type = uint8_t(r() % 9);
    t.buildable = tc.allowed[t.type];
    for (int k = 0; k < 64; ++k)
        if (r() % 6 == 0) t.buildable &= ~h3::game::BuildingBit(k);
    t.built = 0;
    for (int k = 0; k < 44; ++k)
        if (r() % 3 == 0) t.built |= h3::game::BuildingBit(k);
    t.builtIncluded = t.built;
    if (r() % 3 == 0) t.builtIncluded |= h3::game::BuildingBit(26);
    for (int l = 0; l < 5; ++l) {
        t.guildSpells[l] = uint8_t(r() % 4 == 0 ? 0 : r() % 7);
        for (int k = 0; k < 6; ++k) t.spells[l][k] = int32_t(r() % 70);
    }
    return t;
}
void HeroArmy(std::mt19937& r, h3::game::HeroState& h, const scrstand::PortData& d) {
    for (int k = 0; k < 7; ++k) {
        h.armyTypes[k] = r() % 3 ? -1 : int32_t(r() % 145);
        if (h.armyTypes[k] != -1) h.armyTypes[k] = scrstand::RealCreature(d, h.armyTypes[k]);
        h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : int32_t(1 + r() % 50);
    }
}
bool SameRng(h3::Random& rng) {
    return rngtrace::SameRng(ref::Addr{0x61842c, 0}, rng);
}
}  // namespace

namespace {
namespace ts {  // GOG addresses
constexpr uistand::GogAddr kManagerCtor = 0x5c3310, kDoDialog = 0x4b0a10, kAddManager = 0x4b0b20, kExecutive = 0x699500;
constexpr uistand::GogAddr kStartMouseThread = 0x577790, kStopMouseThread = 0x577810, kServiceSounds = 0x59a7d0,
                   kStartMp3 = 0x59acb0, kLoadPlaySample = 0x59a470, kWaitEndSample = 0x59a4c0,
                   kQuickViewRecruit = 0x551750, kTownOutlines = 0x698784, kPendingBuild = 0x67832c, kBlacksmithArtifacts = 0x6aa9f8;
constexpr uint32_t kCells = 0x1fc40, kMapSize = 0x1fc44;
constexpr ref::Addr kStablesBonus = {0x698ae4, 0};
constexpr uistand::GogAddr kInCampaign = 0x69774c;
constexpr int kMapEdge = 36;
// The market's globals (doMarket's windows) and the game's merchant artifacts and dead players.
constexpr uistand::GogAddr kDoMarket = 0x5ea130, kMkWindow = 0x6aaaa4, kMkSource = 0x6aaac4, kMkCount = 0x6aaa98, kMkHero = 0x6aaa78,
                   kMkArtifacts = 0x6aaa74, kMkBackpackStart = 0x6aaa70, kMkSelected = 0x6aaa90, kMkLeft = 0x6aaacc,
                   kMkLeftDenominated = 0x6aaaac, kMkRatioInverted = 0x6aaa80, kMkGiveQuantity = 0x6aaac0,
                   kMkMaxTradeUnits = 0x6aaa94, kMkRightAmount = 0x6aaab0;
constexpr uint32_t kGameMerchant = 0x1f664, kGameIsDead = 0x1f636;
}  // namespace ts

// H3_TRACE: the image's townManager::main traced through a copy of its vtable.
uint32_t g_managerVtable[8];
int __fastcall TracedManagerMain(void* self, void*, uistand::RefMessage* msg) {
    int remap = -2;
    if (msg->id == 0x200 && msg->codeY >= 0 && msg->codeY <= 43) {
        const uint8_t* win = reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(static_cast<uint8_t*>(self) + 0x118)));
        const uint16_t* z = reinterpret_cast<const uint16_t*>(uintptr_t(h3mtest::U32At(win + 0x50)));
        remap = z[msg->mouseY * 800 + msg->mouseX] - 1;
    }
    std::printf("    ref main %x %x %x %x (%d)\n", msg->id, msg->codeX, msg->codeY, msg->qualifier, remap);
    std::fflush(stdout);
    return ref::CallThis<int>(uistand::ImageAddress(0x5d3240), self, static_cast<void*>(msg));
}

void DumpStuck() {
    scrstand::Screens* s = scrstand::Current();
    const uint8_t* wm = s->st.refWm;
    std::printf("    [stuck] wm:");
    for (int k = 0; k < 0x60; k += 4) std::printf(" %08x", h3mtest::U32At(wm + k));
    std::printf("\n");
    const uint8_t* mgr = s->refTownManager.data();
    std::printf("    [stuck] mgr:");
    for (int k = 0; k < 0x40; k += 4) std::printf(" %08x", h3mtest::U32At(mgr + k));
    std::printf("\n");
    const uint8_t* win = reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(mgr + 0x118)));
    std::printf("    [stuck] town window %p:", static_cast<const void*>(win));
    for (int k = 0; k < 0x50; k += 4) std::printf(" %08x", h3mtest::U32At(win + k));
    std::printf("\n");
    void* exit = ref::CallThis<void*>(uistand::ImageAddress(0x5feff0), const_cast<uint8_t*>(win), 0x7800);
    const uint8_t* b = static_cast<const uint8_t*>(exit);
    std::printf("    [stuck] exit button %p:", exit);
    for (int k = 0; b && k < 0x30; k += 4) std::printf(" %08x", h3mtest::U32At(b + k));
    std::printf("\n");
    std::fflush(stdout);
}

void RecordRef(const std::string& c) {
    if (scrstand::Screens* s = scrstand::Current()) s->refCalls.push_back(c);
}
// TH-F4/F5: the image's pollSound, serviceSounds, g_turnDuration.pause / resume and playImmEffect, in order.
std::vector<std::string> g_refEffects, g_myEffects;
void __cdecl RefPollSound() { g_refEffects.push_back("poll"); }
void __fastcall RefServiceSounds(void*, void*) { g_refEffects.push_back("service"); }
void __fastcall RefTurnPause(void*, void*) { g_refEffects.push_back("turn pause"); }
void __fastcall RefTurnResume(void*, void*) { g_refEffects.push_back("turn resume"); }
void __fastcall RefKbChangeMenu(uint32_t) {  // TH-T6: the menu change with the blits so far (UiStandHost's record)
    if (uistand::Stand* st = uistand::Current()) g_refEffects.push_back("menu " + std::to_string(st->refBlits.size()));
}
uint8_t __fastcall RefImmEffect(const char* name, int) {
    g_refEffects.push_back(std::string("imm ") + (name ? name : ""));
    return 0;
}
void __cdecl FakeStartMouseThread() { uistand::Current()->refPointers.push_back(1 | (1 << 16)); }
void __cdecl FakeStopMouseThread() { uistand::Current()->refPointers.push_back(0 | (1 << 16)); }
void __fastcall FakeStartMp3(void*, void*, const char* name, int, int) { RecordRef(std::string("music ") + name); }
uint64_t __fastcall FakeLoadPlaySample(const char* name) {
    RecordRef(std::string("sample ") + name);
    return 0;
}
void __fastcall FakeQuickViewRecruit(const uint8_t* town, int dwelling) {
    int16_t count;
    std::memcpy(&count, town + 0x16 + 2 * dwelling, 2);
    RecordRef("quickRecruit " + std::to_string(h3::game::kTownCreatures[town[4]][dwelling]) + " " + std::to_string(count));
}

// A near call at a call site of the image (E8 rel32) to a stand-in.
std::vector<uint8_t> CallTo(uint32_t at, const void* to) {
    std::vector<uint8_t> b(5, 0xE8);
    const uint32_t rel = uint32_t(uintptr_t(to)) - (at + 5);
    std::memcpy(b.data() + 1, &rel, 4);
    return b;
}
// The windows of other blocks the town's buildings open, at their doModal calls inside townManager's functions (the
// windows are built and destroyed by the image): recorded as our host's calls are.
int RefHeroIndexOf(const uint8_t* p) {
    scrstand::Screens* s = scrstand::Current();
    const uint8_t* h0 = s->RefHero(0);
    if (p < h0 || p >= h0 + size_t(h3::game::kHeroCount) * h3::game::kHeroStateSize) return -1;
    return int(size_t(p - h0) / h3::game::kHeroStateSize);
}
int RefViewedTown() {
    scrstand::Screens* s = scrstand::Current();
    return s->RefTownIndexOf(reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(s->refTownManager.data() + 0x38))));
}
// type_university_window::doModal(fade) in doUniversity: m_currentHero +0x60.
void __fastcall FakeUniversityModal(const uint8_t* self, void*, int) {
    RecordRef("university " + std::to_string(RefHeroIndexOf(reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(self + 0x60))))));
}
// type_skeleton_window's doModal(fade) in doSkeletonTransformer: m_armies[0] +0xac is the hero's or the town's army.
void __fastcall FakeSkeletonModal(const uint8_t* self, void*, int) {
    RecordRef("transformer " + std::to_string(RefHeroIndexOf(reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(self + 0xac))))) +
              " " + std::to_string(RefViewedTown()));
}
// TTownGateWindow::addTown in doTownGate (the towns offered) and its doModal: cancelled, or a town taken (g_gatePick;
// the move's adventure-game parts are stand-ins, Diff_E2E's human turns run them); the list recorded with the call.
std::vector<int> g_gateTowns;
void __fastcall FakeGateAddTown(void*, void*, int town) { g_gateTowns.push_back(town); }
// handleHallClick's checkEndGame(0) (its tail jump, GOG 0x5d31e0): recorded, the game not ended (as ours).
int g_hallCheckEndGame = 0;
void __fastcall FakeHallCheckEndGame(int) { ++g_hallCheckEndGame; }
// town::buildBuilding's game::convertObject(the town's cell) (GOG 0x5bf0b8: a new fort or capitol changes the town on
// the map; the stand has no map objects): recorded with the viewed town, as ours' stand-in (TownBuyContext::convertObject).
void __fastcall FakeConvertObject(void*, void*, void*) { RecordRef("convertObject " + std::to_string(RefViewedTown())); }
// L1-06: the choice (as TestHost::gatePick): -1 cancels, otherwise the offered town at g_gatePick % count.
int g_gatePick = -1;
void __fastcall FakeGateModal(void*, void*) {
    std::string c = "townGate " + std::to_string(RefViewedTown());
    for (const int id : g_gateTowns) c += " " + std::to_string(id);
    const int32_t ret = g_gatePick < 0 || g_gateTowns.empty() ? -1 : g_gateTowns[size_t(g_gatePick) % g_gateTowns.size()];
    g_gateTowns.clear();
    RecordRef(c);
    std::memcpy(scrstand::Current()->st.refWm + 0x38, &ret, 4);
}
// L1-06: doTownGate's moveHero (GOG 0x5d8626 advManager::teleportTo(hero, point, 0, 0, 0, 0), 0x5d862e the new town's
// giveSpells(0)) is the adventure game's: stand-ins on both sides (TestHost::TownGate). The visitor recorded and put
// on the new town's entrance (m_townToView already set) as its visitor; giveSpells recorded.
void __fastcall FakeGateTeleport(void*, void*, uint8_t* hero, uint32_t point, int, int, int, int) {
    scrstand::Screens* s = scrstand::Current();
    const int id = RefHeroIndexOf(hero), to = RefViewedTown();
    const int x = int(point & 0x3ff), y = int((point >> 16) & 0x3ff), z = int((point >> 26) & 0xf);
    RecordRef("teleport " + std::to_string(id) + " " + std::to_string(x) + " " + std::to_string(y) + " " +
              std::to_string(z));
    g_refEffects.push_back("gate moved");
    const int16_t xyz[3] = {int16_t(x), int16_t(y), int16_t(z)};
    std::memcpy(hero, xyz, 6);
    const uint32_t mixed = (h3mtest::U32At(hero + 7) & ~0x3c0f03ffu) | (point & 0x3c0f03ffu);
    std::memcpy(hero + 7, &mixed, 4);
    const int32_t none = -1;
    for (size_t ti = 0; ti < s->game.towns.size(); ++ti)
        if (h3mtest::I32At(s->RefTown(int(ti)) + 0x10) == id && int(ti) != to) std::memcpy(s->RefTown(int(ti)) + 0x10, &none, 4);
    std::memcpy(s->RefTown(to) + 0x10, &id, 4);
}
void __fastcall FakeGateGiveSpells(const uint8_t* town, void*, int) {
    RecordRef("giveSpells " + std::to_string(scrstand::Current()->RefTownIndexOf(town)));
}

// A VC6 std::string (allocator byte, _Ptr, _Len, _Res) over a buffer whose byte before the text is the reference count.
void PutVc6String(uint8_t* at, const std::string& v, std::vector<std::vector<char>>& keep) {
    if (v.empty()) {  // an empty VC6 string has no buffer: _Ptr NULL (its c_str is the shared "")
        std::memset(at, 0, 16);
        return;
    }
    keep.emplace_back(v.size() + 2, '\0');
    std::vector<char>& b = keep.back();
    std::memcpy(b.data() + 1, v.data(), v.size());
    const uint32_t ptr = uint32_t(uintptr_t(b.data() + 1)), len = uint32_t(v.size());
    std::memset(at, 0, 16);
    std::memcpy(at + 4, &ptr, 4);
    std::memcpy(at + 8, &len, 4);
    std::memcpy(at + 12, &len, 4);
}

const char* const kTownNames[] = {"Arran", "Brem", "Cyrdan", "Duneth", "Erathia", "Fort Vel", "Gelu", "Hagar"};
}  // namespace

// The boats in play on both sides (game +0x4e3b8, a VC6 vector of type_obscuring_object 0x28 in the image's heap):
// `count` active boats away from the towns (no cell saved under them), the image's earlier list freed.
constexpr uint32_t kGameBoats = 0x4e3b8, kBoatSize = 0x28;
constexpr ref::Addr kImageNew = {0x617492, 0x616532}, kImageFree = {0x60b0f0, 0x60a190};
void SetBoats(scrstand::Screens& s, h3::map::NewMapGame& g, int count, std::mt19937& r) {
    uint8_t* v = s.refGame + kGameBoats;
    if (const uint32_t old = h3mtest::U32At(v + 4)) ref::CallCdecl<void>(kImageFree, old);
    std::vector<h3::map::Boat>& boats = g.map.map.objects.boats;
    boats.clear();
    uint8_t* buf = nullptr;
    if (count > 0) {
        buf = static_cast<uint8_t*>(ref::CallCdecl<void*>(kImageNew, unsigned(count * kBoatSize)));
        std::memset(buf, 0, size_t(count) * kBoatSize);
    }
    for (int i = 0; i < count; ++i) {
        h3::map::Boat b;
        b.x = uint16_t(r() % ts::kMapEdge);
        b.y = uint16_t(r() % ts::kMapEdge);
        b.z = 0;
        b.px = b.x;
        b.py = b.y;
        b.pz = 0;
        b.active = 1;
        b.index = uint8_t(i);
        b.subtype = uint8_t(r() % 3);
        b.unknown1b = 2;
        b.owner = uint8_t(r() % 8);
        b.hero = -1;
        boats.push_back(b);
        uint8_t* e = buf + size_t(i) * kBoatSize;
        std::memcpy(e, &b.x, 2);
        std::memcpy(e + 2, &b.y, 2);
        std::memcpy(e + 4, &b.z, 2);
        scrstand::Put32(e + 7, uint32_t(b.px) | uint32_t(b.py) << 16 | uint32_t(b.pz) << 26);
        e[0x18] = b.active;
        e[0x19] = b.index;
        e[0x1a] = b.subtype;
        e[0x1b] = b.unknown1b;
        e[0x1c] = b.owner;
        scrstand::Put32(e + 0x20, uint32_t(b.hero));
    }
    scrstand::Put32(v + 4, uint32_t(uintptr_t(buf)));
    scrstand::Put32(v + 8, uint32_t(uintptr_t(buf ? buf + size_t(count) * kBoatSize : nullptr)));
    scrstand::Put32(v + 12, uint32_t(uintptr_t(buf ? buf + size_t(count) * kBoatSize : nullptr)));
}
// A boat game::getNewBoatId appends keeps the stack's old bytes in the fields type_obscuring_object's constructor
// leaves (the position bitfields' other bits, the flags): ours take the image's for the boats appended (as
// aiturn::AdoptNewBoats). Returns the number adopted.
int AdoptNewBoats(scrstand::Screens& s, h3::map::NewMapGame& g, size_t before) {
    const h3mtest::ImageVec v = h3mtest::Vec(s.refGame + kGameBoats, kBoatSize);
    std::vector<h3::map::Boat>& boats = g.map.map.objects.boats;
    int n = 0;
    for (size_t i = before; i < boats.size() && i < v.count; ++i, ++n) {
        const uint8_t* e = v.At(i, kBoatSize);
        h3::map::Boat& b = boats[i];
        const uint32_t packed = h3mtest::U32At(e + 7);
        b.px = uint16_t(packed & 0x3ff);
        b.py = uint16_t((packed >> 16) & 0x3ff);
        b.pz = uint8_t((packed >> 26) & 0xf);
        b.index = e[0x19];
        b.subtype = e[0x1a];
        b.unknown1b = e[0x1b];
        b.owner = e[0x1c];
        b.hero = h3mtest::I32At(e + 0x20);
        b.unknown24 = e[0x24];
    }
    return n;
}
// game::createBoat's show-boat record of a boat getNewBoatId just appended (type 6, game +0x4e7ac): its "before" fields
// (+0x0d occupied, +0x10 / +0x14 heroes) are that boat's stack bytes: ours take the image's, in order (as e2e_stand).
void AdoptFreshBoatRecords(scrstand::Screens& s, h3::map::NewMapGame& g) {
    constexpr ref::Addr kRecordVtables = {0x63de8c, 0x63ce6c};
    const h3mtest::ImageVec v = h3mtest::Vec(s.refGame + 0x4e7ac, 4);
    size_t k = 0;
    for (h3::map::PlayRecord& r : g.playRecords) {
        if (r.kind != h3::map::PlayRecord::kShowBoat) continue;
        const uint8_t* e = nullptr;
        for (; k < v.count && !e; ++k) {
            const uint8_t* p = reinterpret_cast<const uint8_t*>(uintptr_t(h3mtest::U32At(v.At(k, 4))));
            if (p && h3mtest::U32At(p) == uint32_t(kRecordVtables) + 0x18 * 5) e = p;
        }
        if (!e) return;
        if (!r.boat.fresh) continue;
        r.boat.previousOccupied = e[0x0d];
        std::memcpy(&r.boat.occupyingHero, e + 0x10, 4);
        std::memcpy(&r.boat.previousHero, e + 0x14, 4);
    }
}

// The town screen's surroundings on the image's side, for this file's test and hd_diff_exchange.cpp's.
namespace townstand {
void PatchHost(scrstand::Screens& s, std::vector<uint8_t>& exec, std::vector<uint8_t>& adv) {
    uistand::Stand& st = s.st;
    st.SetGlobal(ts::kExecutive, uint32_t(uintptr_t(exec.data())));
    st.SetGlobal(uistand::g::kAdvManager, uint32_t(uintptr_t(adv.data())));
    st.SetGlobal(ts::kTownOutlines, 1);
    for (int k = 0; k < 9; ++k) {
        st.SetGlobal(ts::kBlacksmithArtifacts + 8 * k, uint32_t(kBlacksmithArtifacts[size_t(k)]));
        st.SetGlobal(ts::kBlacksmithArtifacts + 8 * k + 4, uint32_t(-1));
    }
    st.SetGlobal(ts::kPendingBuild, uint32_t(-1));
    st.Patch(ts::kStartMouseThread, uistand::Jump(ts::kStartMouseThread, reinterpret_cast<const void*>(&FakeStartMouseThread)));
    st.Patch(ts::kStopMouseThread, uistand::Jump(ts::kStopMouseThread, reinterpret_cast<const void*>(&FakeStopMouseThread)));
    st.Patch(ts::kServiceSounds, uistand::Jump(ts::kServiceSounds, reinterpret_cast<const void*>(&RefServiceSounds)));
    st.Patch(uistand::g::kPollSound, uistand::Jump(uistand::g::kPollSound, reinterpret_cast<const void*>(&RefPollSound)));
    st.Patch(uistand::ImageAddress(0x557dd0), uistand::Jump(uistand::ImageAddress(0x557dd0), reinterpret_cast<const void*>(&RefTurnPause)));    // CTurnDuration::pause
    st.Patch(uistand::ImageAddress(0x557df0), uistand::Jump(uistand::ImageAddress(0x557df0), reinterpret_cast<const void*>(&RefTurnResume)));   // CTurnDuration::resume
    st.Patch(uistand::ImageAddress(0x4b69f0), uistand::Jump(uistand::ImageAddress(0x4b69f0), reinterpret_cast<const void*>(&RefImmEffect)));    // playImmEffect
    st.Patch(uistand::ImageAddress(0x4f8180), uistand::Jump(uistand::ImageAddress(0x4f8180), reinterpret_cast<const void*>(&RefKbChangeMenu)));  // kbChangeMenu
    st.Patch(ts::kStartMp3, uistand::Jump(ts::kStartMp3, reinterpret_cast<const void*>(&FakeStartMp3)));
    st.Patch(ts::kLoadPlaySample, uistand::Jump(ts::kLoadPlaySample, reinterpret_cast<const void*>(&FakeLoadPlaySample)));
    st.Patch(ts::kWaitEndSample, {0xC2, 0x08, 0x00});
    st.Patch(ts::kQuickViewRecruit, uistand::Jump(ts::kQuickViewRecruit, reinterpret_cast<const void*>(&FakeQuickViewRecruit)));
    for (uint32_t a : {ts::kMkWindow, ts::kMkSource, ts::kMkCount, ts::kMkHero, ts::kMkArtifacts, ts::kMkBackpackStart,
                       ts::kMkSelected, ts::kMkLeft, ts::kMkLeftDenominated, ts::kMkRatioInverted, ts::kMkGiveQuantity,
                       ts::kMkMaxTradeUnits, ts::kMkRightAmount})
        st.SetGlobal(a, uistand::At<uint32_t>(a));
    // The windows townmgr.cpp and tradpost.cpp build (the blacksmith's, the tavern's, the markets'): their last
    // hovered widget is left unset by the constructors (the heap's old bytes; the ports start at -1).
    s.FillNewFrom(uistand::ImageAddress(0x5c2ea0), ts::kDoMarket + 0x49c);
    st.Patch(uistand::ImageAddress(0x5d2f39), CallTo(uistand::ImageAddress(0x5d2f39), reinterpret_cast<const void*>(&FakeUniversityModal)));
    st.Patch(uistand::ImageAddress(0x5d3020), CallTo(uistand::ImageAddress(0x5d3020), reinterpret_cast<const void*>(&FakeSkeletonModal)));
    st.Patch(uistand::ImageAddress(0x5d8573), CallTo(uistand::ImageAddress(0x5d8573), reinterpret_cast<const void*>(&FakeGateModal)));
    st.Patch(uistand::ImageAddress(0x5d855a), CallTo(uistand::ImageAddress(0x5d855a), reinterpret_cast<const void*>(&FakeGateAddTown)));
    st.Patch(uistand::ImageAddress(0x5d8626), CallTo(uistand::ImageAddress(0x5d8626), reinterpret_cast<const void*>(&FakeGateTeleport)));
    st.Patch(uistand::ImageAddress(0x5d862e), CallTo(uistand::ImageAddress(0x5d862e), reinterpret_cast<const void*>(&FakeGateGiveSpells)));
    // L1-06: the dialogs' order against the screen's updates (the Castle Gate's special effect after the fade).
    s.refEffects = &g_refEffects;
    s.host.dialogMarks = true;
    st.Patch(uistand::ImageAddress(0x5d31e0), uistand::Jump(uistand::ImageAddress(0x5d31e0), reinterpret_cast<const void*>(&FakeHallCheckEndGame)));
    st.Patch(uistand::ImageAddress(0x5bf0b8), CallTo(uistand::ImageAddress(0x5bf0b8), reinterpret_cast<const void*>(&FakeConvertObject)));
}
std::vector<std::string>& RefEffects() { return g_refEffects; }
std::vector<std::string>& MyEffects() { return g_myEffects; }
h3::game::TownState MadeTown(std::mt19937& r, const h3::game::TownConstants& tc) { return RandomTown(r, tc); }
void PutTownName(uint8_t* town, const std::string& name, std::vector<std::vector<char>>& keep) {
    PutVc6String(town + h3::game::kTownNameOffset, name, keep);
}
}  // namespace townstand

// The town screen (townManager on executive::doDialog on both sides, TTownScreenWindow with the panorama, the strips and
// the bottom panel): random towns of every type and the local player's other towns (the locators), buildings built or
// not, garrisons, garrison and visiting heroes of the local player or others, the growth bonuses (castles, hordes,
// outside dwellings, the Statue of Legion, the grail), resources; then hovers over the panorama (the hotspots, the
// outline, the status line), the strips (selection, merge, swap, split, the heroes between the slots), the buttons,
// the locators, keys, and clicks into the buildings' windows (the hall, the mage guild, the fort, the recruit dialogs,
// the tavern, the blacksmith, the descriptions); the panorama's animation. The buildings whose windows belong to other
// blocks (markets, the shipyard, the university, the town gate, the skeleton transformer) and the special effects of
// visiting heroes are left out of the towns.
TEST(Diff_TownScreen) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    uistand::Stand& st = s.st;
    // The image keeps references the town screens never release (the faulted type-past-8 probes: 5 on iam015.def).
    // The adventure window's town-list arrows stayed cached for later tests, and Diff_UiWidgets (a text button on
    // iam015.def) and Diff_ComputerScreen (the town list's down arrow) drew the image's used copy against our fresh
    // one. Only these keys go: releasing every leftover (2321 items) left the image's live objects pointing at freed
    // ones (Diff_MapSacrificeWindow after this test drew other pixels).
    cacheguard::Guard guard(st.cache, {"iam014", "iam015"});
    std::vector<uint8_t> exec(0x100, 0), adv(0x1000, 0);
    townstand::PatchHost(s, exec, adv);
    s.host.effects = &g_myEffects;
    st.host.effects = &g_myEffects;
    struct EffectsOff {
        scrstand::Screens& s;
        ~EffectsOff() {
            s.host.effects = nullptr;
            s.st.host.effects = nullptr;
        }
    } effectsOff{s};
    const uint8_t headerVictory = s.game.map.header.U8(0x30);
    const std::array<int32_t, 3> headerGrail{s.game.map.header.I32(0x48), s.game.map.header.I32(0x4c),
                                             s.game.map.header.I32(0x50)};
    std::vector<uint8_t> cells(size_t(ts::kMapEdge) * ts::kMapEdge * h3::map::kCellSize, 0);
    s.world.townOutlines = true;
    std::mt19937 r(7474);
    h3::Random rng;
    st.ui.rng = &rng;
    int bad = 0, cases = 0, refused = 0, dialogs = 0, calls = 0, merged = 0, heroMoves = 0, changed = 0, windows = 0,
        stackBits = 0, builds = 0, aimed = 0, markets = 0, crashes = 0, boatsBought = 0, docks = 0, gates = 0, gatesListed = 0, gateMoves = 0, gateEffects = 0,
        yogs = 0, recruitClicks = 0, grails = 0, guild5 = 0, grailWins = 0, hallBuys = 0, capitols = 0;
    // HD.TE's chat over the town (only in the runs with HD's town manager): its lines and its field's keys.
    std::unique_ptr<chatstand::Lines> chat;
    if (h3::mod::Current().hd.extTownMgr) chat = std::make_unique<chatstand::Lines>(s);
    std::mt19937 chatStream(0xbfc70);
    int minusTowns = 0, minusCrashed = 0, minusRefused = 0, minusCompared = 0;  // BT-Q8-4
    std::mt19937 capitolStream(0x5d6bf8);  // uitest19: Rampart's and Necropolis' capitol (its own stream)
    int typeProbes = 0, typeImageRuns = 0, typeFaults = 0, typeRefused = 0;  // uitest21
    int oorCases[2] = {};
    int blankCases = 0;  // oor-recheck: genrltxt.txt blanked
    int effectPolls = 0, effectPops = 0, effectTimers = 0;  // TH-F4/F5
    std::map<int, int> refusedAt;
    const int n = test::Cases(320);
    // TH-G11: after the blank-text cases, a grid of town screens: town type 0..8 x the built mask {nothing, every
    // allowed building, 20 random allowed ones} (the shipyard, its boat and Dungeon's academy left out as above), the
    // local player's first town viewed; the script hovers one point of every drawn building in turn, then rests on
    // the last one for ten loop turns (the clock moves on with every read: the animation, the outline's cycle) and
    // Escape closes the screen. 27 cases, 198 under H3_FULL; compared as the others (screens, host effects).
    const int gridCases = test::Full() ? 198 : 27;
    int gridRun = 0, gridHovers = 0;
    // oor-recheck: n / 4 blank-text cases after the n random ones (the random cases' draws stay as they were).
    // H3_TS_TRACE: each case's number on stderr before it runs (a crash of the one-process suite here took the
    // process down without the crash filter's report).
    static const bool trace = std::getenv("H3_TS_TRACE") != nullptr;
    for (int c = 0; c < n + n / 4 + gridCases && bad < 8; ++c) {
        const bool gridCase = c >= n + n / 4;
        const int gc = c - (n + n / 4);
        if (trace) {
            std::fprintf(stderr, "[ts] case %d\n", c);
            std::fflush(stderr);
        }
        h3::map::NewMapGame& g = s.game;
        g.mapKind = int32_t(r() % 3);
        g.players = {};
        g.playerTowns = {};
        g.isDead = {};
        g.playerCount = 8;
        h3::map::InitMapBody(g.map.map.body, ts::kMapEdge, 0);
        const int local = int(r() % 8);
        for (auto& p : g.players) {
            for (auto& v : p.resources) v = int32_t(r() % 3 == 0 ? r() % 300 : r() % 40000);
            p.tavernHeroes = {-1, -1};
            p.heroes.fill(-1);
        }
        for (size_t i = 0; i < g.heroes.size(); ++i) {
            g.heroes[i] = h3::game::HeroState();
            g.heroes[i].id = int(i);
        }
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        int current = r() % 6 == 0 ? int(r() % 8) : local;  // a blank-text case sets it to local below
        g.towns.clear();
        const int townCount = 1 + int(r() % 6);
        int nextHero = int(r() % 30);
        for (int ti = 0; ti < townCount; ++ti) {
            h3::game::TownState t = RandomTown(r, s.port.townConstants);
            t.number = uint8_t(ti);
            t.owner = int8_t(ti == 0 || r() % 3 ? local : int(r() % 8));
            t.x = uint8_t(2 + r() % 30);
            t.y = uint8_t(2 + r() % 30);
            t.name = kTownNames[r() % 8];
            t.builtThisTurn = uint8_t(r() % 3 == 0);
            for (auto& k : t.recruits) k = int16_t(r() % 4 == 0 ? 0 : r() % 60);
            for (auto& k : t.dwellingBonus) k = r() % 6 == 0 ? int32_t(r() % 4) : 0;
            for (int k = 0; k < 7; ++k) {
                t.garrisonTypes[k] = r() % 3 ? -1 : scrstand::RealCreature(s.port, int(r() % 145));
                t.garrisonCounts[k] = t.garrisonTypes[k] == -1 ? 0 : int32_t(1 + r() % 80);
            }
            // Dungeon's Portal of Summoning with its creature already rolled (the stand's map has no dwellings to
            // roll one from): the growth panel's portal line.
            if (t.type == 5 && r() % 2) {
                t.portalCreature = h3::game::kTownCreatures[r() % 9][r() % 14];
                t.portalCount = int16_t(r() % 30);
            }
            // Rampart's Mystic Pond with its contents (uitest7, a stream of its own): getBuildingInfo's extended text
            // of the pond and the fountain names the amount and the resource (the empty pond otherwise).
            if (t.type == 1) {
                std::mt19937 rp(uint32_t(c) * 7919u + uint32_t(ti) * 104729u + 17u);
                if (rp() % 2) {
                    t.mysticPondCount = int8_t(1 + rp() % 6);
                    t.mysticPondType = int32_t(rp() % 7);
                }
            }
            // The buildings with windows and effects of their own, more often than the rest: the tavern, the
            // marketplace, the silo, the blacksmith and the towns' special buildings.
            for (int k : {5, 14, 15, 16, 17, 21, 22, 23})
                if (r() % 2) {
                    t.built |= h3::game::BuildingBit(k);
                    t.builtIncluded |= h3::game::BuildingBit(k);
                }
            // The buildings whose windows or effects belong to other blocks.
            uint64_t out = h3::game::BuildingBit(6) | h3::game::BuildingBit(20);
            // Dungeon's Battle Scholar Academy gives experience (the level-up window: Diff_ObjectVisits' stand).
            if (t.type == 5) out |= h3::game::BuildingBit(23);
            t.built &= ~out;
            t.builtIncluded &= ~out;
            if (r() % 3) t.buildable &= ~h3::game::BuildingBit(26);  // a third of the towns may build the Grail
            const auto hero = [&](int owner) {
                const int id = nextHero;
                nextHero += 1 + int(r() % 4);
                h3::game::HeroState& h = g.heroes[size_t(id)];
                h.owner = int8_t(owner);
                h.picture = uint8_t(r() % h3::game::kHeroCount);
                std::snprintf(h.name, sizeof h.name, "Hero%d", id);
                HeroArmy(r, h, s.port);
                // The Legion's pieces (118..122: +growth of the dwellings 2..6 where the hero stands) and the
                // assembled Statue of Legion (133) on a third of the heroes: the growth panel's lines.
                if (r() % 3 == 0) h.bodyArtifacts[9 + r() % 4] = {int32_t(r() % 6 == 0 ? 133 : 118 + r() % 5), -1};
                // The Grail carried into the town (the hall click offers to build it, or says the town lacks the faith).
                if (r() % 5 == 0) h.bodyArtifacts[9 + r() % 4] = {2, -1};
                // A creature without a gold cost makes the Freelancer's Guild's rate infinite: the original divides
                // by its rounding (0).
                for (int k = 0; k < 7; ++k)
                    if (h.armyTypes[k] != -1 && s.port.db.creatures[size_t(h.armyTypes[k])].cost[6] == 0) h.armyTypes[k] = 0;
                auto& pl = g.players[size_t(owner)];
                if (pl.heroCount < 8) pl.heroes[size_t(pl.heroCount++)] = id;
                return id;
            };
            if (t.owner >= 0 && r() % 3 == 0 && nextHero < 140) t.garrisonHero = hero(t.owner);
            if (r() % 2 && nextHero < 140) {
                t.visitingHero = hero(r() % 4 ? t.owner >= 0 ? t.owner : local : int(r() % 8));
                h3::game::HeroState& v = g.heroes[size_t(t.visitingHero)];  // standing on the entrance
                v.x = t.x;
                v.y = t.y;
                v.z = 0;
                v.mixedPosition = uint32_t(t.x) | uint32_t(t.y) << 16;
                v.isVisible = 1;
            }
            g.towns.push_back(t);
            if (t.owner >= 0) {
                auto& pl = g.players[size_t(t.owner)];
                g.playerTowns[size_t(t.owner)].towns[size_t(pl.townCount++)] = ti;
                g.playerTowns[size_t(t.owner)].count = int8_t(pl.townCount);  // the same +0x3e (countMarkets)
            }
        }
        // Towns without a name (uitest9, a stream of its own): a map's town with an empty custom name keeps an empty
        // VC6 string (no buffer): setupTown, setCommandAndText and the gate's locator take c_str's "" arm.
        static std::mt19937 nameStream(3571);
        for (h3::game::TownState& t : g.towns)
            if (nameStream() % 10 == 0) t.name.clear();
        // The artifact merchants' stock: a price that rounds to 0 units of a resource is a division by zero in the
        // original.
        for (auto& a : g.merchant) {
            if (r() % 4 == 0) {
                a = -1;
                continue;
            }
            do a = int32_t(7 + r() % 134);
            while ((*s.port.heroTables.artifacts)[size_t(a)].cost > 0 && (*s.port.heroTables.artifacts)[size_t(a)].cost < 100);
        }
        // TOWN_CHEAT_BUILD_ALL (100) on one case in eight: every town gets its forts, halls, shipyard and ship built
        // first (buildObj skips what is built: game::convertObject, which changes the town on the map, is not called;
        // the stand has no map objects), then main's loop builds every other eligible building of the viewed town.
        // From a stream of its own: the cases' other draws stay as they were (uitest4).
        static std::mt19937 buildAll(6113);
        const bool cheatAll = buildAll() % 8 == 0;
        if (cheatAll)
            for (h3::game::TownState& t : g.towns)
                for (int b : {6, 7, 8, 9, 10, 11, 12, 13, 20}) {
                    t.built |= h3::game::BuildingBit(b);
                    t.builtIncluded |= h3::game::BuildingBit(b);
                }
        // The shipyard (uitest5): on a third of the cases the towns that have one (Castle, Necropolis, Fortress,
        // Conflux) get the dock built without its boat, the boat's cell on the map; the dock's click opens
        // TShipWindow, a purchase runs game::createBoat (a new boat: getNewBoatId's push_back, recordShowBoat,
        // obscureCell). A quarter of those start with 64 boats in play (getBoatsBuilt: the "no more boats" message).
        // Both sides' boat lists are set here. From a stream of its own: the cases' other draws stay as they were.
        static std::mt19937 dockStream(9157);
        const bool dockCase = dockStream() % 3 == 0;
        const bool boatsFull = dockCase && dockStream() % 4 == 0;
        if (dockCase)
            for (h3::game::TownState& t : g.towns)
                if ((t.type == 0 || t.type == 4 || t.type == 7 || t.type == 8) &&
                    !(t.builtIncluded & h3::game::BuildingBit(20))) {
                    t.built |= h3::game::BuildingBit(6);
                    t.builtIncluded |= h3::game::BuildingBit(6);
                    t.boatX = uint8_t(1 + dockStream() % (ts::kMapEdge - 2));
                    t.boatY = uint8_t(1 + dockStream() % (ts::kMapEdge - 2));
                }
        SetBoats(s, g, boatsFull ? 64 : 0, dockStream);
        // Inferno's Castle Gate (uitest5): on a quarter of the cases each of the local player's towns becomes, with
        // even odds, an Inferno with the gate built (its visitor taken out of the town on a third of those): the gate's list
        // (doTownGate's addTown over the other Infernos with the gate and no visitor). From a stream of its own.
        static std::mt19937 gateStream(5521);
        g_gateTowns.clear();
        g_gatePick = s.host.gatePick = -1;
        const bool gateCase = gateStream() % 4 == 0;
        if (gateCase)
            for (int ti = 0; ti < townCount; ++ti) {
                h3::game::TownState& t = g.towns[size_t(ti)];
                if (t.owner != local || gateStream() % 2) continue;
                t.type = 3;
                t.portalCreature = -1;
                t.built |= h3::game::BuildingBit(22);
                t.builtIncluded |= h3::game::BuildingBit(22);
                if (t.visitingHero >= 0 && gateStream() % 3 == 0) t.visitingHero = -1;  // the hero stays on the map
                // L1-06 (a stream of its own): the Order of Fire (21) built on two gate towns in three, so a move
                // meets its first-visit message (+1 spell power) after changeTown's fade.
                static std::mt19937 gateFireStream(0x5d86b3);
                if (gateFireStream() % 3) {
                    t.built |= h3::game::BuildingBit(21);
                    t.builtIncluded |= h3::game::BuildingBit(21);
                }
            }
        // Yog in campaign 14 (uitest9, a stream of its own): on an eighth of the cases one of the local player's
        // towns gets hero 45 as its visitor (or garrison hero; the town's own hero moved to that id), no spell book,
        // the mage guild built, and the game is that campaign's (g_inCampaign, game+0x1f45c 14): the guild's click
        // refuses magic to him (handleMageGuildClick's campaign arm). The town is the one viewed.
        static std::mt19937 yogStream(8461);
        int yogTown = -1;
        if (yogStream() % 8 == 0 && g.heroes[45].owner == -1 && g.players[size_t(local)].townCount > 0) {
            const int ti = g.playerTowns[size_t(local)].towns[yogStream() % uint32_t(g.players[size_t(local)].townCount)];
            h3::game::TownState& t = g.towns[size_t(ti)];
            int32_t* slot = t.visitingHero >= 0 && g.heroes[size_t(t.visitingHero)].owner == local ? &t.visitingHero
                            : t.garrisonHero >= 0 && g.heroes[size_t(t.garrisonHero)].owner == local ? &t.garrisonHero
                                                                                                     : nullptr;
            if (slot) {
                const int old = *slot;
                g.heroes[45] = g.heroes[size_t(old)];
                g.heroes[45].id = 45;
                std::snprintf(g.heroes[45].name, sizeof g.heroes[45].name, "Hero%d", 45);
                g.heroes[45].bodyArtifacts[17] = {-1, -1};
                g.heroes[size_t(old)] = h3::game::HeroState();
                g.heroes[size_t(old)].id = old;
                for (auto& id : g.players[size_t(local)].heroes)
                    if (id == old) id = 45;
                *slot = 45;
                t.built |= h3::game::BuildingBit(0);
                t.builtIncluded |= h3::game::BuildingBit(0);
                yogTown = ti;
            }
        }
        // The Grail carried into the hall (uitest10, a stream of its own): on a sixth of the other cases where the
        // current player is the local one, one of its towns with a hero in it gets the Grail into that hero's misc
        // slot (the visitor's, else the garrison hero's: handleHallClick's hero), the Grail made buildable and not
        // built; the town is viewed, its hall clicked first and the offer accepted half the time (removeArtifact,
        // buildObj(26), checkForGrailBuildingWin), else declined (doHall).
        static std::mt19937 grailStream(6247);
        int grailTown = -1;
        bool grailYes = false;
        if (yogTown < 0 && grailStream() % 6 == 0 && current == local && g.players[size_t(local)].townCount > 0) {
            const int ti = g.playerTowns[size_t(local)].towns[grailStream() % uint32_t(g.players[size_t(local)].townCount)];
            h3::game::TownState& t = g.towns[size_t(ti)];
            const int heroId = t.visitingHero != -1 ? t.visitingHero : t.garrisonHero;
            if (heroId >= 0 && !(t.builtIncluded & h3::game::BuildingBit(26))) {
                g.heroes[size_t(heroId)].bodyArtifacts[9 + grailStream() % 4] = {2, -1};
                t.buildable |= h3::game::BuildingBit(26);
                grailTown = ti;
                grailYes = grailStream() % 2 == 0;
            }
        }
        // uitest13 (a stream of its own): three in four accepted Grail cases are games won by building the Grail (victory
        // 4 at any position, on both sides): handleHallClick's checkForGrailBuildingWin true and its checkEndGame
        // (the image's tail jump recorded, GOG 0x5d31dc).
        static std::mt19937 grailWinStream(3301);
        const bool grailWin = grailTown >= 0 && grailYes && grailWinStream() % 4 != 0;
        {
            g.map.header.SetU8(0x30, grailWin ? uint8_t(4) : headerVictory);
            for (int k = 0; k < 3; ++k) g.map.header.SetI32(0x48 + 4 * size_t(k), grailWin ? -1 : headerGrail[size_t(k)]);
            std::memcpy(s.refGame + h3mtest::a::kMapInfo + 0x30, g.map.header.raw.data() + 0x30, 1);
            std::memcpy(s.refGame + h3mtest::a::kMapInfo + 0x48, g.map.header.raw.data() + 0x48, 12);
            grailWins += grailWin;
        }
        // Dungeon's fifth mage guild level built (uitest10, a stream of its own, a sixth of the other cases): one of
        // the local player's towns becomes a Dungeon (its Portal of Summoning without a creature, no Academy: its
        // experience belongs to Diff_ObjectVisits) with the guild's first four levels, may build the fifth and is
        // viewed; the build cheat's latch below builds it (buildObj's Mana Vortex arm: the vortex's object +10
        // frames when it stands).
        static std::mt19937 guildStream(4409);
        int guildTown = -1;
        if (guildStream() % 6 == 0 && yogTown < 0 && grailTown < 0 && g.players[size_t(local)].townCount > 0) {
            guildTown = g.playerTowns[size_t(local)].towns[guildStream() % uint32_t(g.players[size_t(local)].townCount)];
            h3::game::TownState& t = g.towns[size_t(guildTown)];
            t.type = 5;
            t.portalCreature = -1;
            t.built &= ~(h3::game::BuildingBit(4) | h3::game::BuildingBit(23));
            t.builtIncluded &= ~(h3::game::BuildingBit(4) | h3::game::BuildingBit(23));
            for (int b = 0; b < 4; ++b) {
                t.built |= h3::game::BuildingBit(b);
                t.builtIncluded |= h3::game::BuildingBit(b);
            }
            for (int b = 0; b < 5; ++b) t.buildable |= h3::game::BuildingBit(b);
        }
        const bool guild5Case = guildTown >= 0;
        // uitest13 (a stream of its own; none of the cases above): hacked-save towns of the local player on a quarter
        // of the cases, with a short script of its own instead of the random one (the random clicks would open the
        // creature window on the crafted stacks, whose traits the original reads from the exe's data past its table).
        //  kind 0: a stack of type 151..154 with count 0 in a garrison slot (strip::drawIcons leaves it out):
        //    clicked (selectArmy's getArmyName "" arm, GOG 0x5c80e7; the screen's main gets no hover before the
        //    first click), hovered and clicked again (selected) and the divide button hovered (setCommandAndText's
        //    "" arm 0x5c7bf2);
        //  kind 1: the growth panel's lines: the towns made Dungeons whose Portal of Summoning holds creature -2
        //    (getArmyName "" 0x5c6188),
        //    the castle built (a growth bonus), and on half of them towns of the local player's list whose owner byte
        //    is -1 (no Legion lines, 0x5c5f0c).
        static std::mt19937 oorStream(9733);
        int oorKind = -1, oorSlot = 0, oorView = -1;
        if ((oorStream() % 4 == 0 || std::getenv("H3_OOR")) && yogTown < 0 && grailTown < 0 && guildTown < 0 && !gateCase && !dockCase && !cheatAll) {
            oorKind = int(oorStream() % 2);
            oorSlot = int(oorStream() % 7);
            const bool neutral = oorStream() % 2 == 0;
            for (int k = 0; k < g.players[size_t(local)].townCount; ++k) {
                h3::game::TownState& t = g.towns[size_t(g.playerTowns[size_t(local)].towns[size_t(k)])];
                if (oorKind == 0) {
                    t.garrisonTypes[oorSlot] = int32_t(151 + oorStream() % 4);
                    t.garrisonCounts[oorSlot] = 0;
                    continue;
                }
                {  // a Dungeon (no Battle Scholar Academy: its experience is Diff_ObjectVisits')
                    t.type = 5;
                    t.built &= ~h3::game::BuildingBit(23);
                    t.builtIncluded &= ~h3::game::BuildingBit(23);
                    t.portalCreature = -2;
                    t.portalCount = int16_t(oorStream() % 10);
                    t.built |= h3::game::BuildingBit(22);
                    t.builtIncluded |= h3::game::BuildingBit(22);
                }
                t.built |= h3::game::BuildingBit(9);
                t.builtIncluded |= h3::game::BuildingBit(9);
                for (int d = 0; d < 3; ++d) {
                    t.built |= h3::game::BuildingBit(30 + d);
                    t.builtIncluded |= h3::game::BuildingBit(30 + d);
                }
                if (neutral && k > 0) {  // still in the list; the town viewed
                    t.owner = -1;
                    oorView = g.playerTowns[size_t(local)].towns[size_t(k)];
                }
            }
        }
        // uitest13 (a stream of its own; a quarter of the other cases): the hall's purchase window answers "bought"
        // (buyBuild's m_objToBuild set on both sides): the hall closes and doHall builds it (buildObj, GOG 0x5d291c).
        // The forts, the capitol, the shipyard and the Grail are not offered (their map objects and boats belong to
        // other stands), nor Dungeon's academy (its experience).
        static std::mt19937 hallBuyStream(6007);
        const bool hallBuy = hallBuyStream() % 4 == 0 && oorKind < 0 && grailTown < 0;
        if (hallBuy)
            for (h3::game::TownState& t : g.towns)
                for (int b : {6, 7, 8, 9, 13, 20, 23, 26}) t.buildable &= ~h3::game::BuildingBit(b);
        scrstand::g_buyBuildReturn = hallBuy ? 1 : 0;
        scrstand::g_buyBuildSetsObj = hallBuy;
        hallBuys += hallBuy;
        g.bigCampaignIndex = yogTown >= 0 ? 14 : 21;
        uistand::At<uint8_t>(ts::kInCampaign) = uint8_t(yogTown >= 0);  // g_inCampaign
        scrstand::Put32(s.refGame + 0x1f45c, uint32_t(yogTown >= 0 ? 14 : 21));
        // oor-recheck (town-ai, its own stream): the cases after the n random ones are blank-text cases (blank_text.h,
        // below; the crafted out-of-range cases excepted). The town is shaped for the empty texts' arms: a Dungeon of
        // the local player gets its Portal of Summoning with a creature (setBonusDisplay's portal help texts GOG
        // 0x5c625f..0x5c62ad), a Rampart its Mystic Pond and Fountain with contents (getBuildingInfo's pond line
        // 0x5d2c76), and in half of them the town gets a garrison hero without a visitor while its owner holds 8 heroes
        // (moveHeroFromGarrison's hero-limit message 0x5d52f0); the view goes there.
        static std::mt19937 blankStream(0x5c605f);
        const bool blankCase = c >= n && !gridCase && oorKind < 0;
        int blankView = -1;
        bool blankLimit = false;  // a garrison hero whose owner holds 8 heroes: its portraits clicked first
        if (blankCase && yogTown < 0 && grailTown < 0 && guildTown < 0) {
            const bool limit = blankStream() % 2 == 0;
            std::vector<int> shaped;
            for (int ti = 0; ti < townCount; ++ti) {
                h3::game::TownState& t = g.towns[size_t(ti)];
                if (t.owner != local) continue;
                if (t.type == 5) {
                    t.built |= h3::game::BuildingBit(22);
                    t.builtIncluded |= h3::game::BuildingBit(22);
                    if (t.portalCreature == -1) {
                        t.portalCreature = h3::game::kTownCreatures[blankStream() % 9][blankStream() % 14];
                        t.portalCount = int16_t(blankStream() % 30);
                    }
                    shaped.push_back(ti);
                } else if (t.type == 1) {  // the Mystic Pond (17) and the Fountain of Fortune (21) built, with contents
                    t.built |= h3::game::BuildingBit(17) | h3::game::BuildingBit(21);
                    t.builtIncluded |= h3::game::BuildingBit(17) | h3::game::BuildingBit(21);
                    t.mysticPondCount = int8_t(1 + blankStream() % 6);
                    t.mysticPondType = int32_t(blankStream() % 7);
                    shaped.push_back(ti);
                }
            }
            if (!shaped.empty()) blankView = shaped[blankStream() % shaped.size()];
            if (blankView < 0) blankView = g.playerTowns[size_t(local)].towns[size_t(blankStream() % uint32_t(g.players[size_t(local)].townCount))];
            h3::game::TownState& vt = g.towns[size_t(blankView)];
            auto& pl = g.players[size_t(local)];
            if (limit && vt.visitingHero == -1) {
                for (int id = 155; pl.heroCount < 8 && id >= 141; --id) {
                    h3::game::HeroState& h = g.heroes[size_t(id)];
                    if (h.owner != -1) continue;
                    h.owner = int8_t(local);
                    std::snprintf(h.name, sizeof h.name, "Hero%d", id);
                    HeroArmy(blankStream, h, s.port);
                    for (int k = 0; k < 7; ++k)  // as hero() above: no creature without a gold cost (the guild's rate)
                        if (h.armyTypes[k] != -1 && s.port.db.creatures[size_t(h.armyTypes[k])].cost[6] == 0) h.armyTypes[k] = 0;
                    if (vt.garrisonHero == -1) vt.garrisonHero = id;
                    pl.heroes[size_t(pl.heroCount++)] = id;
                }
                blankLimit = vt.garrisonHero != -1 && pl.heroCount >= 8;
            }
        }
        // A blank-text case is the local player's own turn, and a Stronghold's Freelancer's Guild there comes with its
        // marketplace: with g_currentPlayer owning no marketplace the original divides by zero selling a creature
        // (computeTradeRatios GOG 0x5ecf33: the sale efficiency 0, an infinite ratio, _ftol's 0), a state of its own
        // (re/notes/oor-recheck-town-ai.md).
        if (blankCase)
            for (h3::game::TownState& t : g.towns)
                if (t.type == 6 && (t.built & h3::game::BuildingBit(21))) {
                    t.built |= h3::game::BuildingBit(14);
                    t.builtIncluded |= h3::game::BuildingBit(14);
                }
        if (blankCase) current = local;
        // TH-G11: the grid case's town (the local player's first; the view goes there below).
        int gridView = -1;
        if (gridCase) {
            gridView = g.playerTowns[size_t(local)].towns[0];
            h3::game::TownState& t = g.towns[size_t(gridView)];
            const int type = gc % 9, mask = gc / 9 % 3;
            const h3::game::TownConstants& tc = s.port.townConstants;
            uint64_t out = h3::game::BuildingBit(6) | h3::game::BuildingBit(20);
            if (type == 5) out |= h3::game::BuildingBit(23);
            t.type = uint8_t(type);
            t.buildable = tc.allowed[type];
            t.built = 0;
            if (mask == 1) t.built = tc.allowed[type] & ~out;
            if (mask == 2) {
                std::mt19937 rg(uint32_t(gc) * 7907u + 13u);
                for (int k = 0; k < 20; ++k) {
                    const int b = int(rg() % 44);
                    if (tc.allowed[type] & h3::game::BuildingBit(b) & ~out) t.built |= h3::game::BuildingBit(b);
                }
            }
            t.builtIncluded = t.built;
            for (int b = 0; b < h3::game::kBuildingCount; ++b)
                if (t.built & h3::game::BuildingBit(b)) t.builtIncluded |= tc.included[type * h3::game::kBuildingCount + b];
            t.builtIncluded &= ~out;
            t.mageLevel = 0;
            for (int b = 0; b < 5; ++b)
                if (t.builtIncluded & h3::game::BuildingBit(b)) t.mageLevel = int8_t(b + 1);
            t.portalCreature = type == 5 ? h3::game::kTownCreatures[gc % 9][gc % 14] : -1;
            current = local;
        }
        s.SetPlayers(local, local, current);
        // The event records (game+0x4e7ac: the shroud records game::setVisibility appends) emptied on both sides: a
        // case ours refuses is not compared, and what the image appended there would show in a later case.
        ref::CallThis<void>(uistand::ImageAddress(0x49d630), static_cast<void*>(s.refGame));  // game::clearEventRecords
        g.shroudRecords.clear();
        g.showHeroRecords.clear();
        g.playRecords.clear();
        s.SyncGame();
        std::memcpy(s.refGame + ts::kGameMerchant, g.merchant.data(), 28);
        std::memcpy(s.refGame + ts::kGameIsDead, g.isDead.data(), 8);
        for (uint32_t a : {ts::kMkSelected, ts::kMkLeft, ts::kMkLeftDenominated, ts::kMkRatioInverted, ts::kMkGiveQuantity,
                           ts::kMkMaxTradeUnits, ts::kMkRightAmount})
            uistand::At<int32_t>(a) = 0;
        std::vector<std::vector<char>> names;
        for (int ti = 0; ti < townCount; ++ti)
            PutVc6String(s.RefTown(ti) + h3::game::kTownNameOffset, g.towns[size_t(ti)].name, names);
        std::fill(cells.begin(), cells.end(), uint8_t(0));
        for (size_t k = 0; k + h3::map::kCellSize <= cells.size(); k += h3::map::kCellSize)
            std::memset(cells.data() + k + 0x22, 0xff, 4);  // no subtype, no drawn object (as InitMapBody)
        scrstand::Put32(s.refGame + ts::kCells, uint32_t(uintptr_t(cells.data())));
        scrstand::Put32(s.refGame + ts::kMapSize, ts::kMapEdge);
        int view = g.playerTowns[size_t(local)].towns[size_t(r() % uint32_t(g.players[size_t(local)].townCount))];
        if (yogTown >= 0) view = yogTown;
        if (grailTown >= 0) view = grailTown;
        if (guildTown >= 0) view = guildTown;
        if (oorView >= 0) view = oorView;
        if (blankView >= 0) view = blankView;
        if (gridView >= 0) view = gridView;
        // BT-Q8-4 (a stream of its own): one case in eight a hacked town list with a -1 appended inside the count (on
        // both sides): a locator shows it, a click or Kp2 / Kp8 onto it opens getTown(-1) = NULL, a right click
        // TQuickTownWindow(NULL) - the image faults (0x53022e, setupTown), ours must refuse as a crash first.
        static std::mt19937 minusTown(0x5d4257);
        bool minusCase = false;
        if (minusTown() % 8 == 0 && !gridCase && g.players[size_t(local)].townCount < 48) {
            h3::map::PlayerTowns& pt = g.playerTowns[size_t(local)];
            const int k = g.players[size_t(local)].townCount;
            pt.towns[size_t(k)] = -1;
            g.players[size_t(local)].townCount = int8_t(k + 1);
            pt.count = int8_t(k + 1);
            uint8_t* e = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * size_t(local);
            e[0x3e] = uint8_t(k + 1);
            e[0x40 + k] = 0xff;
            minusCase = true;
            ++minusTowns;
        }
        const uint32_t resetSeed = uint32_t(r());
        s.Reset(resetSeed);
        if (chat) s.world.chat = nullptr;  // not for the probe below: a drawing takes the old lines away
        s.SetCastleOpen(0);
        std::fill(s.refTownManager.begin(), s.refTownManager.end(), uint8_t(0));
        ref::CallThis<void*>(ts::kManagerCtor, static_cast<void*>(s.refTownManager.data()));
        if (std::getenv("H3_TRACE")) {
            const uint32_t* vt = reinterpret_cast<const uint32_t*>(uintptr_t(h3mtest::U32At(s.refTownManager.data())));
            for (int k = 0; k < 8; ++k)
                g_managerVtable[k] = vt[k] == uistand::ImageAddress(0x5d3240) ? uint32_t(uintptr_t(&TracedManagerMain)) : vt[k];
            scrstand::Put32(s.refTownManager.data(), uint32_t(uintptr_t(g_managerVtable)));
        }
        s.ViewTown(view);
        const uint32_t seed = uint32_t(r());
        ref::CallCdecl<void>(ref::Addr{0x61841f, 0}, seed);
        rng.Seed(seed);

        // The contexts of the purchases and windows.
        h3::map::OwnedArtifactContext art;
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        art.tables = &s.port.heroTables;
        art.world = &hw;
        art.players = &g.players;
        art.header = &g.map.header;
        art.isDead = &g.isDead;
        art.currentPlayer = current;
        art.localPlayer = local;
        h3::town::RecruitWorld rw;
        rw.game = &g;
        rw.creatures = &s.port.db.creatures;
        rw.tables = &s.port.heroTables;
        rw.localPlayer = local;
        rw.currentPlayer = current;
        rw.watchPlayer = s.world.watchPlayer;
        rw.artifacts = &art;
        rw.rng = &rng;
        h3::adv::OwnershipContext own;
        own.tables = &s.port.heroTables;
        own.townConstants = &s.port.townConstants;
        own.localPlayer = local;
        own.activePlayer = true;
        own.checkEndGame = [] { return 0; };
        g_hallCheckEndGame = 0;
        h3::adv::TownBuyContext buy;
        buy.convertObject = [&s](int32_t town) {
            s.host.calls.push_back("convertObject " + std::to_string(town));
            return 0;
        };
        buy.own = &own;
        buy.costs = &s.port.db.buildingCosts;
        buy.stablesBonus = uistand::At<int32_t>(ts::kStablesBonus);
        buy.effectMessage = [&s](int32_t owner, int32_t text, int32_t pictureType, int32_t pictureExtra) {
            if (owner < 0 || owner >= 8 || !s.world.LocalHuman(owner)) return;
            NormalDialogArgs a;
            a.text = s.world.General(text);
            a.res1 = pictureType;
            a.extra1 = pictureExtra;
            s.world.host->NormalDialog(a);
        };
        h3::town::ServicesWorld sw;
        sw.game = &g;
        sw.buy = &buy;
        sw.artifacts = &art;
        sw.currentPlayer = current;
        sw.currentLocalHuman = s.world.LocalHuman(current);
        sw.inCampaign = yogTown >= 0;
        sw.localPlayer = local;
        h3::town::MarketWorld mw;
        mw.game = &g;
        mw.currentPlayer = current;
        mw.localPlayer = local;
        mw.tables = &s.port.heroTables;
        mw.artifacts = &art;
        h3::town::Market market;
        TownScreenWorld tw;
        tw.recruit = &rw;
        tw.services = &sw;
        tw.market = &mw;
        tw.marketState = &market;
        tw.artifacts = &art;

        // The panorama's hotspots, from our screen opened and closed before either side runs (the game, the screens
        // and the rand state are put back): the script aims a third of its events at the buildings that are drawn.
        std::vector<std::pair<int, std::pair<int, int>>> hot;  // building, point
        std::vector<std::pair<int, int>> dockPoints;           // the dock's (dock cases)
        std::vector<std::pair<int, int>> gatePoints;           // the Castle Gate's (gate cases)
        std::vector<std::pair<int, int>> guildPoints;          // the mage guild's (Yog cases)
        std::vector<std::pair<int, int>> hallPoints;           // the town hall's (Grail cases)
        std::vector<std::pair<int, int>> dwellingPoints;       // a built dwelling's (recruit cases)
        std::vector<std::pair<int, int>> gridPoints;           // one point of every drawn building (TH-G11)
        {
            const auto towns1 = g.towns;
            const auto heroes1 = g.heroes;
            const auto players1 = g.players;
            const int castle1 = s.world.castleOpen;
            {
                TownManager probe(s.world, tw);
                if (probe.Open() == 0) {
                    const std::vector<uint16_t>& z = probe.Window().zBuffer;
                    std::map<int, std::vector<std::pair<int, int>>> at;
                    for (int y = 0; y < 374; y += 3)
                        for (int x = 0; x < 800; x += 3) {
                            const int v = z[size_t(y) * 800 + size_t(x)];
                            if (v >= 1 && v <= 44) at[v - 1].push_back({x, y});
                        }
                    if (dockCase && at.count(6)) dockPoints = at[6];  // a z-buffer value is objId + 1
                    if (gateCase && g.towns[size_t(view)].type == 3 && at.count(22)) gatePoints = at[22];
                    for (int b = 10; b < 14 && grailTown >= 0; ++b)
                        if (at.count(b)) hallPoints = at[b];
                    for (int b = 0; b < 5 && yogTown >= 0; ++b)
                        if (at.count(b)) guildPoints = at[b];
                    for (int b = 30; b < 44; ++b)
                        if (at.count(b)) dwellingPoints.insert(dwellingPoints.end(), at[b].begin(), at[b].end());
                    for (const auto& [b, pts] : at) gridPoints.push_back(pts[pts.size() / 2]);
                    for (const auto& [b, pts] : at) {
                        const bool special = b == 5 || (b >= 14 && b <= 17) || (b >= 21 && b <= 23) || (dockCase && b == 6);
                        for (int k = special ? 9 : 3; k > 0; --k) hot.push_back({b, pts[r() % pts.size()]});
                    }
                    probe.Close();
                }
            }
            g.towns = towns1;
            g.heroes = heroes1;
            g.players = players1;
            s.world.townToView = view;
            s.world.castleOpen = castle1;
            s.Reset(resetSeed);
            if (chat) chat->Fill(chatStream, chatStream() % 3 ? int(chatStream() % 24) : 0);
            s.SetCastleOpen(0);
            ref::CallCdecl<void>(ref::Addr{0x61841f, 0}, seed);
            rng.Seed(seed);
        }

        // The script: hovers and clicks over the panorama, the strips, the panel; keys.
        const std::vector<Rect> targets{{0, 0, 800, 374},     {241, 387, 58, 64},  {305, 387, 430, 64}, {241, 483, 58, 64},
                                        {305, 483, 430, 64},  {744, 382, 48, 30},  {744, 414, 48, 16},  {744, 430, 48, 96},
                                        {744, 526, 48, 16},   {15, 387, 220, 64},  {22, 459, 200, 90},  {0, 555, 800, 45},
                                        {0, 0, 800, 374},     {305, 387, 430, 64}, {305, 483, 430, 64},
                                        {80, 413, 38, 38},    {122, 413, 38, 38}};  // the hall and fort icons
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        if (blankLimit) {  // oor-recheck: the garrison hero's portrait, then the empty visitor's (moveHeroFromGarrison)
            PostAt(blankStream, s, Rect{241, 483, 58, 64}, 0);
            PostAt(blankStream, s, Rect{241, 483, 58, 64}, 1);
            PostAt(blankStream, s, Rect{241, 387, 58, 64}, 1);
        }
        // First the dock clicked, then TShipWindow's buy button (its cancel button now and then): from the dock's stream.
        if (!dockPoints.empty()) {
            // The local player's purse on three dock cases in four: enough for the boat (1000 gold, 10 wood).
            if (dockStream() % 4) {
                auto& purse = g.players[size_t(local)].resources;
                purse[6] = std::max(purse[6], int32_t(1000 + dockStream() % 4000));
                purse[0] = std::max(purse[0], int32_t(10 + dockStream() % 40));
                for (int k : {0, 6})
                    scrstand::Put32(s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * local + 0x9c + 4 * k,
                                    uint32_t(purse[size_t(k)]));
            }
            for (int k = 0; k < 2; ++k) {
                const auto& at = dockPoints[dockStream() % dockPoints.size()];
                PostAt(dockStream, s, Rect{at.first, at.second, 1, 1}, 0);  // the screen's first press is not a click
                PostAt(dockStream, s, Rect{at.first, at.second, 1, 1}, 1);
                const bool buy = dockStream() % 8 != 0;
                PostAt(dockStream, s, buy ? Rect{235 + 42, 106 + 312, 64, 30} : Rect{235 + 224, 106 + 312, 64, 30}, 1);
            }
        }
        if (!hallPoints.empty()) {  // the hall clicked first (Grail cases), the offer's answer queued first
            const auto& at = hallPoints[grailStream() % hallPoints.size()];
            PostAt(grailStream, s, Rect{at.first, at.second, 1, 1}, 0);
            PostAt(grailStream, s, Rect{at.first, at.second, 1, 1}, 1);
            s.Answer(grailYes ? 0x7805 : 0x7806);
            ++grails;
        }
        if (!guildPoints.empty()) {  // the mage guild clicked first (Yog cases)
            const auto& at = guildPoints[yogStream() % guildPoints.size()];
            PostAt(yogStream, s, Rect{at.first, at.second, 1, 1}, 0);
            PostAt(yogStream, s, Rect{at.first, at.second, 1, 1}, 1);
            ++yogs;
        }
        // A purchase in a dwelling of the screen (uitest9, a stream of its own, a third of the cases): the dwelling
        // clicked, then the recruit dialog's Maximum (M) and Recruit (Enter) keys; the dialog's close then resets
        // the screen's strips (recruitUnit::close -> townManager::resetStrips) and the resource bar.
        static std::mt19937 recruitStream(5903);
        if (recruitStream() % 3 == 0 && !dwellingPoints.empty()) {
            const auto& at = dwellingPoints[recruitStream() % dwellingPoints.size()];
            PostAt(recruitStream, s, Rect{at.first, at.second, 1, 1}, 0);
            PostAt(recruitStream, s, Rect{at.first, at.second, 1, 1}, 1);
            Message lostInDialog;  // the dialog's loop drops the first message it gets
            lostInDialog.id = kMsgMouseMove;
            lostInDialog.codeX = lostInDialog.mouseX = at.first;
            lostInDialog.codeY = lostInDialog.mouseY = at.second;
            s.Post(lostInDialog);
            for (int code : {0x32, 0x1c}) {
                Message k;
                k.id = kMsgKeyDown;
                k.codeX = code;
                s.Post(k);
                k.id = kMsgKeyUp;
                s.Post(k);
            }
            ++recruitClicks;
        }
        if (hallBuy) {  // uitest13: the hall icon clicked, then the hall's building slots (a purchase closes it)
            PostAt(hallBuyStream, s, Rect{80, 413, 38, 38}, 0);
            PostAt(hallBuyStream, s, Rect{80, 413, 38, 38}, 1);
            static const int kSlotX[7] = {34, 131, 228, 325, 422, 519, 616}, kSlotY[5] = {37, 141, 245, 349, 453};
            for (int k = 0; k < 6; ++k)
                PostAt(hallBuyStream, s, Rect{kSlotX[hallBuyStream() % 7] + 10, kSlotY[hallBuyStream() % 5] + 10, 130, 50}, 1);
        }
        if (!gatePoints.empty()) {  // the Castle Gate clicked (its window: the towns offered, cancelled)
            const auto& at = gatePoints[gateStream() % gatePoints.size()];
            PostAt(gateStream, s, Rect{at.first, at.second, 1, 1}, 0);
            PostAt(gateStream, s, Rect{at.first, at.second, 1, 1}, 1);
            // L1-06 (a stream of its own): on two gate clicks in three a town is taken when one is offered: the move,
            // changeTown(1) with the fade, then the new town's special building effects (an Order of Fire not yet
            // visited: its message after the fade).
            static std::mt19937 gatePickStream(0x5d8686);
            if (gatePickStream() % 3) g_gatePick = s.host.gatePick = int(gatePickStream() % 64);
        }
        if (chat && chatStream() % 4 == 0) chat->PostKeys(chatStream);
        if (h3::mod::Current().hd.plus)  // HD+ (0x5d4644): the watched player's town under a right click on the list
            for (int k = 0; k < 3; ++k) PostAt(chatStream, s, Rect{744, 430 + 32 * k, 48, 32}, 2);
        for (int i = Between(r, 6, 40); i > 0; --i) {
            const Rect& t = targets[r() % targets.size()];
            const int kind = int(r() % 10);
            if (!hot.empty() && r() % 3 == 0) {
                const auto& h = hot[r() % hot.size()];
                PostAt(r, s, Rect{h.second.first, h.second.second, 1, 1}, r() % 3 ? 1 : 2);
                ++aimed;
            } else if (r() % 6 == 0) {
                // Two clicks in a row on the strips: a slot and another slot (select, then merge, swap, move or the
                // split window), or the two portraits (the heroes change places).
                static const Rect kStrips[2] = {{305, 387, 430, 64}, {305, 483, 430, 64}};
                static const Rect kPortraits[2] = {{241, 387, 58, 64}, {241, 483, 58, 64}};
                const bool portraits = r() % 4 == 0;
                const int a = int(r() % 2), b = int(r() % 2);
                PostAt(r, s, portraits ? kPortraits[a] : kStrips[a], 1);
                PostAt(r, s, portraits ? kPortraits[1 - a] : kStrips[b], 1);
            } else if (kind < 4) {
                PostAt(r, s, t, 0);
            } else if (kind < 7) {
                PostAt(r, s, t, 1);
            } else if (kind < 9) {
                PostAt(r, s, t, 2);
            } else {
                Message k;
                k.id = kMsgKeyDown;
                static const int kKeys[] = {0x39, kKeyKp2, kKeyKp8, 0x1e};
                k.codeX = kKeys[r() % 4];
                s.Post(k);
                k.id = kMsgKeyUp;
                s.Post(k);
            }
        }
        for (int k = 0; k < 24; ++k) s.Answer(r() % 3 ? 0x7806 : 0x7805);
        // A third of the cases go on with input aimed at the widgets of whatever window ours shows at that moment
        // (the town screen's panel and strips, or a window a click opened: the tavern, the guild, a market, a
        // dwelling's recruit dialog); ours runs first, the image replays what ours consumed. Escapes close them.
        scrstand::WidgetClicker clicker;
        if (r() % 3 == 0) {
            clicker.r.seed(uint32_t(r()));
            clicker.budget = Between(r, 8, 48);
            clicker.keys = {0x39, kKeyKp2, kKeyKp8, 0x1e, int(kKeyEnter)};
            clicker.tail = {int(kKeyEscape), int(kKeyEscape), int(kKeyEscape)};
            clicker.wm = st.wm.get();
            s.generator = std::ref(clicker);
        }
        s.escapeWhenDone = true;
        s.onStuck = &DumpStuck;
        if (oorKind >= 0) {  // the crafted cases' own script (the random one's draws are made above)
            s.refScript.clear();
            s.myScript.clear();
            s.generator = nullptr;
            s.Post(lost);
            if (oorKind == 0) {
                const Rect slot{305 + 62 * oorSlot + 10, 387 + 10, 30, 30};
                PostAt(oorStream, s, slot, 0);
                PostAt(oorStream, s, slot, 1);
                PostAt(oorStream, s, Rect{300, 100, 200, 100}, 0);
                PostAt(oorStream, s, slot, 0);
                PostAt(oorStream, s, slot, 1);
                PostAt(oorStream, s, Rect{750, 388, 30, 15}, 0);
            } else {
                PostAt(oorStream, s, Rect{0, 0, 800, 374}, 0);
            }
            ++oorCases[oorKind];
        }
        if (gridCase) {  // TH-G11's script: every building hovered, then ten turns on the last one
            s.refScript.clear();
            s.myScript.clear();
            s.generator = nullptr;
            s.Post(lost);
            Message m;
            m.id = kMsgMouseMove;
            for (const auto& at : gridPoints) {
                m.codeX = m.mouseX = at.first;
                m.codeY = m.mouseY = at.second;
                s.Post(m);
                ++gridHovers;
            }
            for (int k = 0; k < 10; ++k) s.Post(m);
            ++gridRun;
        }
        // The build cheat's latch (main drains it): a dwelling built with buildObj's fizzle and outline cycle.
        tw.pendingBuild = -1;
        if (r() % 3 == 0) {
            const int b = 30 + int(r() % 7);
            if (!(g.towns[size_t(view)].builtIncluded & h3::game::BuildingBit(b))) tw.pendingBuild = b;
        } else if (r() % 12 == 0) {
            // Any other id: most are not eligible or built already; 0x37 is TOWN_CHEAT_BUILD_EXTRA. Not the forts and
            // halls (game::convertObject changes the town on the map: the stand has no map objects) nor
            // TOWN_CHEAT_BUILD_ALL (100), which builds them too.
            const int b = int(r() % 64);
            if (b < 6 || b > 13) tw.pendingBuild = b;
        } else if (r() % 4 == 0) {
            // The town and city halls (11, 12: no change on the map), Rampart's and Necropolis' with their extra
            // pictures (buildObj's hall arm) more often.
            const int b = 11 + int(r() % 2);
            if (!(g.towns[size_t(view)].builtIncluded & h3::game::BuildingBit(b))) tw.pendingBuild = b;
        }
        // uitest19 (its own stream): Rampart's and Necropolis' capitol (13) on a third of their cases: buildObj's hall
        // arm with the capitol's extra picture (EXTRA_5: GOG 0x5d6bf8, 0x5d6bfb, 0x5d6c52); buildBuilding's
        // game::convertObject recorded on both sides (FakeConvertObject).
        {
            const h3::game::TownState& vt = g.towns[size_t(view)];
            if ((vt.type == 1 || vt.type == 4) && capitolStream() % 3 == 0 &&
                !(vt.builtIncluded & h3::game::BuildingBit(13))) {
                tw.pendingBuild = 13;
                ++capitols;
            }
        }
        // Not in a Dungeon: its Battle Scholar Academy (23), built, gives the town's heroes experience (the level-up
        // window and its sound belong to Diff_ObjectVisits' stand).
        if (cheatAll && g.towns[size_t(view)].type != 5) tw.pendingBuild = 100;
        if (guild5Case && g.towns[size_t(view)].type == 5 && !(g.towns[size_t(view)].builtIncluded & h3::game::BuildingBit(4))) {
            tw.pendingBuild = 4;
            ++guild5;
        }
        if (oorKind >= 0 || gridCase) tw.pendingBuild = -1;
        uistand::At<int32_t>(ts::kPendingBuild) = tw.pendingBuild;
        // The Fortress shipyard with a boat (20): its hover outline TOFDck1.pcx is two pixels narrower than the sprite,
        // the original's last row reads two heap bytes past the picture (undefined; ours reads 0). The outlines
        // (the option) are off where that building may stand.
        {
            const h3::game::TownState& vt = g.towns[size_t(view)];
            const bool fortressBoat = vt.type == 7 && ((vt.built & h3::game::BuildingBit(20)) || dockCase ||
                                                        tw.pendingBuild == 20 || tw.pendingBuild == 100);
            s.world.townOutlines = !fortressBoat;
            uistand::At<int32_t>(ts::kTownOutlines) = fortressBoat ? 0 : 1;
        }
        builds += tw.pendingBuild != -1;
        const uint32_t clock0 = uint32_t(r());
        if (std::getenv("H3_TRACE"))
            std::printf("== case %d: town %d type %d built %llx local %d current %d pending %d\n", c, view,
                        g.towns[size_t(view)].type, (unsigned long long)g.towns[size_t(view)].built, local, current,
                        tw.pendingBuild);

        static const int from = std::getenv("H3_FROM") ? std::atoi(std::getenv("H3_FROM")) : 0;
        if (c < from) continue;  // debugging: the cases before are skipped (the script's randomness is drawn above)
        uistand::g_clock = clock0;
        std::memset(exec.data(), 0, exec.size());
        // g_executive holds the mouse and window managers, as in the game: a nested executive::doDialog (the recruit
        // dialogs) saves and restores only the links of the managers on its list.
        ref::CallThis<int>(ts::kAddManager, static_cast<void*>(exec.data()), static_cast<void*>(st.refMouse), -1);
        ref::CallThis<int>(ts::kAddManager, static_cast<void*>(exec.data()), static_cast<void*>(st.refWm), -1);
        // uitest21, a crash probe (re/notes/crash_proof.md; a stream of its own, one case in twelve): the viewed town's
        // type byte set to 9..255 (a hacked save). setBonusDisplay's dwelling-loop "" arm (GOG 0x5c5c75) needs
        // g_dwellingType[type][slot] outside 0..150, i.e. such a type; the image faults first, building the town's
        // objects in setupTown (townObject's sprintf of the building name 0x61da42, or GetNumFrames of a DEF not found
        // 0x5c2f1d). Ours must refuse as a crash. H3_U21_PROBE=<first type> sweeps type first + c over every case
        // (all 247 values checked on 2026-11-26, re/notes/uitest21-types.md).
        // FULL-CRASH-14: the image runs only in that sweep. Past its tables setupTown follows whatever the entries
        // hold, the heap and writable data among them (other values in every run): one that reached a long text had
        // sprintf write over the globals after g_text (g_inputManager: the next town screen died in
        // inputManager::flush) or over the stack up to its top (the CRT's write_char, 0x61dd2a), which the guard
        // cannot undo - later cases crashed at random. Every probe checks ours' refusal.
        static std::mt19937 typeStream(0x5c5c75);
        const bool typeProbe = typeStream() % 12 == 0 && !gridCase;
        const uint8_t probeType = uint8_t(9 + typeStream() % 247);
        if (typeProbe || std::getenv("H3_U21_PROBE")) {
            const int view = s.world.townToView;
            uint8_t* rt = s.RefTown(view);
            const uint8_t saved = rt[4];
            const bool sweep = std::getenv("H3_U21_PROBE") != nullptr;
            rt[4] = sweep ? uint8_t(std::atoi(std::getenv("H3_U21_PROBE")) + c) : probeType;
            g.towns[size_t(view)].type = rt[4];
            uint32_t fault = 0;
            if (sweep)
                fault = throwcatch::CallGuarded([&] {
                    ref::CallThis<int>(ts::kDoDialog, static_cast<void*>(exec.data()),
                                       static_cast<void*>(s.refTownManager.data()));
                });
            s.world.refused = s.world.crashed = false;
            {
                TownManager mine(s.world, tw);
                ExecutiveDialog(s.world, mine);
            }
            if (rt[4] < 9) {  // the sweep's wrap to real types: not a probe
                rt[4] = saved;
                g.towns[size_t(view)].type = saved;
                continue;
            }
            ++typeProbes;
            typeImageRuns += sweep;
            typeFaults += fault != 0;
            typeRefused += s.world.crashed;
            if (trace)
                std::fprintf(stderr, "[ts] probe case %d type %d: fault %08x at %08x\n", c, int(rt[4]), fault,
                             throwcatch::g_faultAt);
            if (sweep || !s.world.crashed)
                std::printf("  uitest21 probe case %d type %d: image fault %08x at %08x, ours %s\n", c, int(rt[4]), fault,
                            throwcatch::g_faultAt, s.world.crashed ? "refused" : "ran");
            rt[4] = saved;
            g.towns[size_t(view)].type = saved;
            ++cases;
            ++refused;
            continue;
        }
        // oor-recheck (town-ai): the blank-text case (decided above) with genrltxt.txt's lines all empty on both sides
        // (blank_text.h: setBonusDisplay's help texts GOG 0x5c605f..0x5c62ad, getBuildingInfo 0x5d2c76,
        // moveHeroFromGarrison 0x5d52f0).
        blanktext::BlankGeneralText blank(const_cast<h3::game::GameDatabase*>(s.world.db)->texts, blankCase);
        blankCases += blank.On();
        g_refEffects.clear();
        g_myEffects.clear();
        // Ours first: where the original faults (the split mode left on over a change of town: redrawTownScreen
        // reads m_srcStrip through NULL) ours refuses and the image is not run.
        const int view0 = s.world.townToView;
        int myView = view0;
        const std::vector<h3::game::TownState> towns0 = g.towns;
        const std::vector<h3::game::HeroState> heroes0 = g.heroes;
        int myOutlined = -1;
        {
            TownManager mine(s.world, tw);
            ExecutiveDialog(s.world, mine);
            myOutlined = mine.outlinedObjectId;
            myView = s.world.townToView;
        }
        if (s.world.crashed) {
            minusCrashed += minusCase;
            ++crashes;
            ++cases;
            ++refused;
            ++refusedAt[s.world.refusedAt];
            s.world.townToView = view0;
            continue;
        }
        uistand::g_clock = clock0;
        if (minusCase) {  // BT-Q8-4: ours did not reach the -1; the image runs guarded (a fault is a failure)
            const uint32_t fault = throwcatch::CallGuarded([&] {
                ref::CallThis<int>(ts::kDoDialog, static_cast<void*>(exec.data()), static_cast<void*>(s.refTownManager.data()));
            });
            if (fault && s.world.refused) {  // ours refused first (e.g. viewArmy's hasGivenArtifact over the -1:
                ++cases;                      // the image's getTown(-1) NULL at 0x4bad2b)
                ++refused;
                ++minusRefused;
                ++refusedAt[s.world.refusedAt];
                s.world.townToView = view0;
                continue;
            }
            if (fault) {
                ++cases;
                if (bad++ < 8)
                    test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": BT-Q8-4 the image faulted at " +
                                                       std::to_string(throwcatch::g_faultAt) + ", ours ran");
                s.world.townToView = view0;
                continue;
            }
            ++minusCompared;
        } else if (!std::getenv("H3_MINE_ONLY")) {  // debugging: our side alone
            ref::CallThis<int>(ts::kDoDialog, static_cast<void*>(exec.data()), static_cast<void*>(s.refTownManager.data()));
        }
        if (std::getenv("H3_TRACE"))
            std::printf("  outlined: image %d, ours %d\n", uistand::At<int32_t>(uistand::ImageAddress(0x6aa9e8)), myOutlined);
        for (size_t ti = 0; ti < g.towns.size(); ++ti) {
            const h3::game::TownState &a = towns0[ti], &b = g.towns[ti];
            heroMoves += a.garrisonHero != b.garrisonHero || a.visitingHero != b.visitingHero;
            merged += std::memcmp(a.garrisonTypes, b.garrisonTypes, sizeof a.garrisonTypes) != 0 ||
                      std::memcmp(a.garrisonCounts, b.garrisonCounts, sizeof a.garrisonCounts) != 0;
        }
        for (size_t hi = 0; hi < g.heroes.size(); ++hi)
            merged += std::memcmp(heroes0[hi].armyCounts, g.heroes[hi].armyCounts, sizeof g.heroes[hi].armyCounts) != 0 ||
                      std::memcmp(heroes0[hi].armyTypes, g.heroes[hi].armyTypes, sizeof g.heroes[hi].armyTypes) != 0;
        changed += myView != view0;
        s.world.townToView = view0;
        dialogs += int(s.refDialogs.size());
        calls += int(s.refCalls.size());
        for (const std::string& call : s.host.calls) {
            windows += call.rfind("music", 0) != 0;
            if (call.rfind("townGate", 0) == 0) {
                ++gates;
                gatesListed += std::count(call.begin(), call.end(), ' ') > 1;
            }
            gateMoves += call.rfind("teleport", 0) == 0;
        }
        // L1-06: the moves met by a special-building message after them (the dialog marks' order is compared above).
        {
            bool moved = false;
            for (const std::string& e : g_myEffects) {
                if (e.rfind("dialog", 0) == 0 && moved) {
                    ++gateEffects;
                    break;
                }
                moved |= e == "gate moved";
            }
        }
        const int adopted = AdoptNewBoats(s, g, boatsFull ? 64 : 0);
        boatsBought += adopted;
        if (adopted) AdoptFreshBoatRecords(s, g);
        docks += dockCase;
        std::string d = s.Compare();
        if (d.empty() && chat && chat->refSent != chat->mySent) d = "the chat lines sent";
        // Against HD's pictures the polls are not compared: HD's fades and waits take another number of rounds (its
        // 0x4edb20 callers' frames), and nothing but the sound's service depends on it.
        if (scrstand::Screens::pictures) {
            effectPolls += int(std::count(g_myEffects.begin(), g_myEffects.end(), "poll"));
            for (auto* list : {&g_refEffects, &g_myEffects}) {
                list->erase(std::remove(list->begin(), list->end(), "poll"), list->end());
                for (std::string& e : *list)
                    for (const char* kind : {"menu ", "dialog "})  // (the number is the blits so far; HD blits otherwise)
                        if (e.rfind(kind, 0) == 0) e = kind;
            }
        }
        if (d.empty() && g_refEffects != g_myEffects) {  // TH-F4/F5: polls, serviceSounds, the turn timer, GuiPop
            size_t i = 0;
            while (i < g_refEffects.size() && i < g_myEffects.size() && g_refEffects[i] == g_myEffects[i]) ++i;
            d = "host effects " + std::to_string(g_refEffects.size()) + " vs " + std::to_string(g_myEffects.size()) +
                ", first difference at " + std::to_string(i) + ": " + (i < g_refEffects.size() ? g_refEffects[i] : "-") +
                " / " + (i < g_myEffects.size() ? g_myEffects[i] : "-");
        }
        for (const std::string& e : g_myEffects) {
            effectPolls += e == "poll";
            effectPops += e == "imm GuiPop";
            effectTimers += e == "turn pause";
        }
        if (d.empty() && h3mtest::Vec(s.refGame + kGameBoats, kBoatSize).count != g.map.map.objects.boats.size())
            d = "the boats' count";
        if (d.empty() && g_hallCheckEndGame != own.checkEndGameCalls)
            d = "checkEndGame calls " + std::to_string(g_hallCheckEndGame) + " vs " + std::to_string(own.checkEndGameCalls);
        // A hero placed on the map (swapHeroes, moveHeroFromGarrison) gets a type_point built on the stack: the bits
        // outside x, y, z (0x3c0f03ff) are the stack's old bytes in the image. Taken from the image, counted.
        for (size_t hi = 0; hi < g.heroes.size(); ++hi) {
            const uint32_t theirs = h3mtest::U32At(s.RefHero(int(hi)) + 7);
            uint32_t& mine = g.heroes[hi].mixedPosition;
            if (((theirs ^ mine) & 0x3c0f03ffu) == 0 && theirs != mine) {
                mine = theirs;
                ++stackBits;
            }
        }
        if (d.empty()) d = s.CompareHeroes();
        if (std::getenv("H3_TRACE") && d.rfind("hero ", 0) == 0) {
            const int hi = std::atoi(d.c_str() + 5);
            const uint8_t* rh = s.RefHero(hi);
            const h3::game::HeroState& mh = g.heroes[size_t(hi)];
            std::printf("  ref x %d y %d z %d pos %08x / mine x %d y %d z %d pos %08x\n", *(const int16_t*)rh,
                        *(const int16_t*)(rh + 2), *(const int16_t*)(rh + 4), h3mtest::U32At(rh + 7), mh.x, mh.y, mh.z,
                        mh.mixedPosition);
            for (int ti = 0; ti < townCount; ++ti)
                std::printf("  town %d: garrison %d visitor %d at %d,%d\n", ti, g.towns[size_t(ti)].garrisonHero,
                            g.towns[size_t(ti)].visitingHero, g.towns[size_t(ti)].x, g.towns[size_t(ti)].y);
        }
        for (int ti = 0; ti < townCount && d.empty(); ++ti) {
            h3::game::TownState back;
            h3::game::TownFromBytes(s.RefTown(ti), back);
            const h3::game::TownState& t = g.towns[size_t(ti)];
            if (std::memcmp(back.recruits, t.recruits, sizeof back.recruits) != 0) d = "the stock of town " + std::to_string(ti);
            else if (std::memcmp(back.garrisonTypes, t.garrisonTypes, sizeof back.garrisonTypes) != 0 ||
                     std::memcmp(back.garrisonCounts, t.garrisonCounts, sizeof back.garrisonCounts) != 0)
                d = "the garrison of town " + std::to_string(ti);
            else if (back.garrisonHero != t.garrisonHero || back.visitingHero != t.visitingHero)
                d = "the heroes of town " + std::to_string(ti);
            else if (back.built != t.built || back.builtIncluded != t.builtIncluded)
                d = "the buildings of town " + std::to_string(ti);
        }
        for (int p = 0; p < 8 && d.empty(); ++p) {
            const uint8_t* pl = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p;
            for (int k = 0; k < 7; ++k)
                if (h3mtest::U32At(pl + 0x9c + 4 * k) != uint32_t(g.players[size_t(p)].resources[size_t(k)]))
                    d = "resources of player " + std::to_string(p);
        }
        if (d.empty() && std::memcmp(s.refGame + ts::kGameMerchant, g.merchant.data(), 28) != 0) d = "the merchant";
        markets += market.count != 0;
        if (d.empty() && uistand::At<int32_t>(scrstand::g::kCastleOpen) != s.world.castleOpen) d = "castle open";
        if (d.empty() && !SameRng(rng)) d = "the rand state";
        ++cases;
        if (s.Refused()) {
            ++refused;
            ++refusedAt[s.world.refused ? s.world.refusedAt : 0];
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    st.ui.rng = nullptr;
    scrstand::g_buyBuildReturn = 0;
    scrstand::g_buyBuildSetsObj = false;
    for (const auto& [line, k] : refusedAt) std::printf("  refused at line %d: %d\n", line, k);
    std::printf("  %d town screens (%d not reproduced, %d towns changed), %d message boxes, %d other windows' calls, %d "
                "window calls on our side, %d markets opened, %d where the original faults (not run)\n",
                cases, refused, changed, dialogs, calls, windows, markets, crashes);
    std::printf("  BT-Q8-4: %d town lists with a -1 (%d crashed and %d refused where the image faults, %d ran alike)\n",
                minusTowns, minusCrashed, minusRefused, minusCompared);
    CHECK(minusCrashed > 0);
    std::printf("  %d heroes placed with the stack's bits in their position, %d clicks aimed at buildings\n", stackBits,
                aimed);
    std::printf("  %d armies changed (merges, swaps, recruits), %d towns whose heroes moved, %d buildings built\n", merged,
                heroMoves, builds);
    std::printf("  %d cases with docks, %d boats bought, %d Castle Gate windows (%d with towns, %d moves, %d with a message after), %d Yog guild clicks, %d dwellings clicked to recruit\n",
                docks, boatsBought, gates, gatesListed, gateMoves, gateEffects, yogs, recruitClicks);
    std::printf("  %d Grail cases with the hall clicked first, %d Dungeons building the fifth guild level\n", grails, guild5);
    std::printf("  uitest13: %d out-of-range garrison stacks, %d crafted growth panels, %d Grail victories, %d cases buying "
                "in the hall\n", oorCases[0], oorCases[1], grailWins, hallBuys);
    std::printf("  uitest19: %d Rampart / Necropolis capitols chosen\n", capitols);
    std::printf("  uitest21 crash probe: %d town screens of a type past 8, %d refused by ours; the image run on %d (the "
                "sweep), %d faults\n", typeProbes, typeRefused, typeImageRuns, typeFaults);
    std::printf("  oor-recheck: %d town screens with genrltxt.txt's lines empty\n", blankCases);
    std::printf("  TH-F4/F5: %d pollSound calls, %d GuiPop effects, %d turn timer pauses compared\n", effectPolls,
                effectPops, effectTimers);
    CHECK(effectPolls > 0 && effectPops > 0 && effectTimers > 0);
    std::printf("  TH-G11: %d grid town screens (types x nothing / all / 20 random built), %d buildings hovered\n", gridRun,
                gridHovers);
    CHECK_EQ(gridRun, gridCases);
    CHECK(blankCases > 0);
    CHECK(typeProbes > 0);
    CHECK_EQ(typeFaults, typeImageRuns);
    CHECK_EQ(typeRefused, typeProbes);
    uistand::At<uint8_t>(ts::kInCampaign) = 0;  // g_inCampaign
    scrstand::Put32(s.refGame + 0x1f45c, 21u);
    s.game.bigCampaignIndex = 21;
    CHECK(dialogs > 0 && calls > 0 && windows > 0 && changed > 0 && merged > 0 && heroMoves > 0 && builds > 0);
    CHECK_EQ(bad, 0);
}

// Our mod's button in a town (ours only: neither the original nor HD Mod has it) on the town's panel, one picture for
// all nine kinds of towns, in the colours of every player, in 16 and 32 bits: the button and the piece of the line it
// wipes are the only pixels that change; not shown, none. Its three faces differ; drawn again they stay the same.
// H3_PICTURE_DIR: the panels are written there.
TEST(Town_ExchangeButtonPanel) {
    using namespace h3::ui;
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    uistand::Stand& st = s.st;
    constexpr int kPlayers = 8, kW = 800, kH = 600, kPanelY = 374, kPanelH = 226, kPanel = 1000;
    constexpr int kLeft = 235, kRight = 309, kTop = 456, kBottom = 478;  // the button and the line's two pieces
    enum Look { kHidden, kUsable, kPressed, kUnusable, kAgain, kLooks };
    std::unique_ptr<Bitmap16> held = std::move(st.wm->screen);
    struct Back {
        uistand::Stand& st;
        std::unique_ptr<Bitmap16>& held;
        bool deep = Bitmap16::deep;
        ~Back() { st.wm->screen = std::move(held), Bitmap16::deep = deep; }
    } back{st, held};
    // The players' own colours: the stand's palettes are empty.
    const h3::res::Palette565Resource* own = h3::res::LoadPalette565(st.ctx, "Players.pal");
    CHECK(own && h3::res::LoadPalette888(st.ctx, "Players.pal", st.playerPalette24));
    if (!own) return;
    st.playerPalette = own->colors;
    std::set<uint32_t> panels;  // a pixel of the panel in each colour
    int bad = 0;
    for (const bool deep : {false, true}) {
        Bitmap16::deep = deep;
        st.wm->screen = std::make_unique<Bitmap16>(kW, kH);
        Bitmap16& screen = *st.wm->screen;
        const size_t row = size_t(kW) * size_t(screen.PixelBytes());
        std::vector<uint8_t> sheet;
        for (int player = 0; player < kPlayers; ++player) {
            BitmapBorder panel(st.ui, 0, kPanelY, kW, kPanelH, kPanel, "townscrn.pcx", 0x800);
            screens::ExchangeButton button(st.ui);
            Window win(st.ui, 0, 0, kW, kH, 0);
            win.AddWidget(&panel, -1), win.AddWidget(&button, -1);
            Message colours;
            colours.id = kMsgWidget, colours.codeX = kCmdSetPlayerColors, colours.codeY = kPanel, colours.extra = player;
            win.BroadcastMessage(colours);
            const auto shot = [&](Look look) {
                button.Show(look != kHidden, look != kUnusable);
                button.status = int16_t(look == kPressed ? button.status | kStSelected : button.status & ~kStSelected);
                if (look != kAgain) panel.Draw();
                button.Draw();
                std::vector<uint8_t> p;
                for (int y = 0; y < kH; ++y) p.insert(p.end(), screen.Bytes(0, y), screen.Bytes(0, y) + row);
                return p;
            };
            panel.Draw();
            std::vector<uint8_t> bare;
            for (int y = 0; y < kH; ++y) bare.insert(bare.end(), screen.Bytes(0, y), screen.Bytes(0, y) + row);
            constexpr int kPlainX = 238, kPlainY = 460;
            if (deep) panels.insert(screen.PixelRgb(kPlainX, kPlainY));
            std::vector<uint8_t> shots[kLooks];
            for (const Look look : {kHidden, kPressed, kUnusable, kUsable, kAgain}) shots[look] = shot(look);
            const auto fail = [&](const std::string& what) {
                if (bad++ < 8) test::Fail(__FILE__, __LINE__, "player " + std::to_string(player) + (deep ? ", 32 bits: " : ", 16 bits: ") + what);
            };
            if (shots[kHidden] != bare) fail("not shown, the panel changes");
            if (shots[kAgain] != shots[kUsable]) fail("drawn again it is another picture");
            if (shots[kUsable] == shots[kPressed] || shots[kUsable] == shots[kUnusable] || shots[kPressed] == shots[kUnusable]) fail("two faces are the same");
            for (const Look look : {kUsable, kPressed, kUnusable})
                for (int y = 0, outside = 0; y < kH && !outside; ++y)
                    for (int x = 0; x < kW && !outside; ++x) {
                        const size_t at = size_t(y) * row + size_t(x) * size_t(screen.PixelBytes());
                        if (x >= kLeft && x < kRight && y >= kTop && y < kBottom) continue;
                        if (std::memcmp(&bare[at], &shots[look][at], size_t(screen.PixelBytes()))) fail("a pixel beside it changes: " + std::to_string(x) + ", " + std::to_string(y)), outside = 1;
                    }
            constexpr int kFromX = 225, kToX = 385, kFromY = 440, kToY = 490;
            for (int y = kFromY; y < kToY; ++y)
                for (const Look look : {kUsable, kPressed, kUnusable}) {
                    Bitmap16 one;
                    one.ReferenceBytes(kW, kH, int(row), shots[look].data(), deep);
                    for (int x = kFromX; x < kToX; ++x) {
                        const uint32_t c = one.PixelRgb(x, y);
                        for (const int shift : {16, 8, 0}) sheet.push_back(uint8_t(c >> shift));
                    }
                }
            if (const char* dir = std::getenv("H3_PICTURE_DIR"); dir && player == kPlayers - 1) {
                const int w = (kToX - kFromX) * 3, h = (kToY - kFromY) * kPlayers;
                const std::vector<uint8_t> png = app::control::EncodePng(sheet, w, h);
                std::ofstream(std::string(dir) + (deep ? "/exchange_button_32.png" : "/exchange_button_16.png"), std::ios::binary)
                    .write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
            }
        }
    }
    CHECK_EQ(panels.size(), size_t(kPlayers));
    CHECK_EQ(bad, 0);
}
