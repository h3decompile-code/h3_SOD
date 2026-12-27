// The turn loop, the players' end-of-game rules and the town growth on the model facade
// (re/notes/facade-play-game.md): the rules h3/play (turn order, the day loop), h3/game/victory (the players, teams,
// checkPlayerLoss's step) and h3/adv/new_week (getGrowthRate, increasePopulation, hasGivenArtifact) run on both
// storages.
//  - ModelPlay_ClassicExtendedEquivalence: random classic games (hacked values included) and their extended copies
//    give the same answers - the classic side is the diff-tested code (Diff_NewWeek_*, the victory and E2E stands).
//  - ModelPlay_TwelvePlayerDays: a 12-player extended game runs 14 whole days with the same rules: the turn order, the
//    daily income, the weekly growth, eliminations (no heroes and no towns; the seven days without a town).
//  - ModelPlay_FacadeTiming: the cost of the moved hot rules, classic and extended (printed).
#include <array>
#include <chrono>
#include <cstdio>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "h3/adv/economy.h"
#include "h3/adv/new_week.h"
#include "h3/game/town_data.h"
#include "h3/game/victory.h"
#include "h3/model/game.h"
#include "h3/play/ai_turn.h"
#include "h3/play/turn_worlds.h"
#include "h3/play/headless.h"
#include "h3/play/next_player.h"
#include "test.h"

using namespace h3;

namespace {

constexpr int32_t kStatueOfLegion = 133;
constexpr int kFirstDwelling = 30, kCastle = 9, kGrail = 26;

// The tables the growth reads: creatures with a growth each, the artifacts (no combination parts but the Statue of
// Legion's), the hordes.
struct Tables {
    std::vector<game::CreatureInfo> creatures;
    std::vector<game::ArtifactInfo> artifacts;
    game::TownConstants townConstants;
    game::HeroTables heroTables;

    Tables() {
        creatures.resize(150);
        for (size_t c = 0; c < creatures.size(); ++c) creatures[c].grow = int32_t(2 + c % 13);
        artifacts.resize(144);
        int32_t statue = -1;
        for (int k = 0; k < game::kCombinationArtifactCount; ++k)
            if (game::kCombinationArtifacts[k].id == kStatueOfLegion) statue = k;
        for (int32_t a = 118; a <= 122; ++a) artifacts[size_t(a)].partOfCombo = statue;
        for (int t = 0; t < game::kTownTypeCount; ++t)
            for (int k = 0; k < 2; ++k) {
                game::Horde& h = townConstants.hordes[t][k];
                h.bonus = h.upgradedBonus = int16_t(3 + t + k);
                h.level = int16_t(1 + k);
                h.upgradedLevel = int16_t(h.level + 7);
            }
        const int32_t hordeBuildings[5] = {18, 19, 24, 25, 0};
        for (int k = 0; k < 5; ++k) townConstants.hordeBuildings[k] = hordeBuildings[k];
        heroTables.creatures = &creatures;
        heroTables.artifacts = &artifacts;
    }

    adv::GrowthWorld Growth(const model::Game& g) const {
        adv::GrowthWorld w;
        w.creatures = &creatures;
        w.townConstants = &townConstants;
        w.tables = &heroTables;
        w.game = g;
        return w;  // no map body: no hero standing in a town's entrance (both storages alike)
    }
};

const Tables& Shared() {
    static const Tables t;
    return t;
}

// A classic game laid out as the port holds it (the game object's arrays of 8).
struct ClassicCase {
    std::array<map::PlayerState, 8> players{};
    std::array<map::PlayerTowns, 8> playerTowns{};
    std::vector<game::HeroState> heroes;
    std::vector<game::TownState> towns;
    std::vector<map::Mine> mines;
    std::array<uint8_t, 8> isDead{};
    std::array<int8_t, 8> handicap{};
    std::array<uint8_t, 8> teams{};
    int8_t difficulty = 0;
    uint16_t day = 1;

    model::Game Game() {
        model::ClassicStore s;
        s.players = &players;
        s.playerTowns = &playerTowns;
        s.heroes = &heroes;
        s.towns = &towns;
        s.mines = &mines;
        s.isDead = &isDead;
        s.handicap = &handicap;
        s.difficulty = &difficulty;
        s.dayOfWeek = &day;
        s.teams = teams.data();
        return model::Game::Classic(s);
    }
};

void BuildClassic(std::mt19937& r, ClassicCase& c) {
    const bool hack = r() % 4 == 0;
    c.heroes.assign(156, game::HeroState{});
    for (size_t i = 0; i < c.heroes.size(); ++i) {
        game::HeroState& h = c.heroes[i];
        h.owner = r() % 3 == 0 ? int8_t(-1) : int8_t(r() % 8);
        h.id = int32_t(i);
        for (game::HeroArtifact& a : h.bodyArtifacts) a.id = -1;
        if (r() % 6 == 0) h.bodyArtifacts[r() % 17].id = r() % 3 == 0 ? kStatueOfLegion : int32_t(118 + r() % 5);
    }
    c.towns.clear();
    const size_t nt = r() % 14;
    for (size_t i = 0; i < nt; ++i) {
        game::TownState t;
        t.owner = int8_t(r() % 4 == 0 ? -1 : int(r() % 8));
        t.type = uint8_t(hack && r() % 10 == 0 ? 9 + r() % 200 : r() % 9);
        t.built = (uint64_t(r()) << 32) | r();
        t.builtIncluded = t.built | (uint64_t(r()) << 32) | r();
        if (r() % 3) t.builtIncluded &= ~(uint64_t(1) << kGrail);
        t.garrisonHero = r() % 3 == 0 ? int32_t(r() % 156) : -1;
        t.visitingHero = r() % 3 == 0 ? int32_t(r() % 156) : -1;
        if (hack && r() % 8 == 0) t.visitingHero = int32_t(156 + r() % 10);  // past the heroes: refused
        for (int k = 0; k < 14; ++k) {
            t.recruits[k] = int16_t(r() % 3 == 0 ? r() : r() % 40);
            t.dwellingBonus[k] = int32_t(r() % 4 == 0 ? r() : r() % 3);
        }
        c.towns.push_back(t);
    }
    for (int p = 0; p < 8; ++p) {
        map::PlayerState& ps = c.players[size_t(p)];
        ps = map::PlayerState{};
        ps.owner = int8_t(p);
        ps.human = uint8_t(r() % 3 == 0);
        ps.heroCount = int8_t(r() % 9);
        if (hack && r() % 10 == 0) ps.heroCount = int8_t(9 + r() % 20);  // past the 8 slots: refused
        for (int k = 0; k < 8; ++k) ps.heroes[size_t(k)] = r() % 30 == 0 ? -1 : int32_t(r() % 156);
        ps.tavernHeroes = {r() % 2 ? -1 : int32_t(r() % 156), -1};
        map::PlayerTowns& pt = c.playerTowns[size_t(p)];
        pt.count = int8_t(nt ? r() % (nt + 1) : 0);
        for (size_t k = 0; k < pt.towns.size(); ++k) pt.towns[k] = int8_t(nt ? r() % nt : 0);
        if (hack && pt.count > 0 && r() % 10 == 0) pt.towns[r() % size_t(pt.count)] = -1;
        ps.townCount = pt.count;
        c.isDead[size_t(p)] = uint8_t(r() % 5 == 0);
        c.teams[size_t(p)] = uint8_t(r() % 4 == 0 ? 0xFF : r() % 4);
    }
}

std::string Case(int it, const char* what, int32_t a = 0, int32_t b = 0) {
    return "case " + std::to_string(it) + ": " + what + " " + std::to_string(a) + " " + std::to_string(b);
}

}  // namespace

// The same rules on the classic records and on their extended copy.
TEST(ModelPlay_ClassicExtendedEquivalence) {
    std::mt19937 r(4242);
    int bad = 0, runs = 0, refusedRates = 0, rates = 0, overlaidPlayers = 0;
    auto fail = [&](const std::string& s) {
        ++bad;
        test::Fail(__FILE__, __LINE__, s);
    };
    for (int it = 0; it < 2000 && bad < 8; ++it) {
        ClassicCase c;
        BuildClassic(r, c);
        const model::Game classic = c.Game();
        model::ext::Game e = model::ToExtended(classic);
        const model::Game extended = model::Game::Extended(e);
        ++runs;
        // The players: isHuman, isLastHuman, getNextHumanPlayer, onSameTeam, getEnemyCount, takesTurn, turn order.
        for (int32_t p = -2; p <= 9; ++p) {
            if (game::IsHuman(classic, p) != game::IsHuman(extended, p)) fail(Case(it, "isHuman", p));
            if (game::IsLastHuman(classic, p) != game::IsLastHuman(extended, p)) fail(Case(it, "isLastHuman", p));
            if (play::TakesTurn(classic, p) != play::TakesTurn(extended, p)) fail(Case(it, "takesTurn", p));
            if (p >= -1 && game::NextHumanPlayer(classic, p) != game::NextHumanPlayer(extended, p))
                fail(Case(it, "nextHumanPlayer", p));
            if (p >= -1 && p < 8 && game::EnemyCount(classic, p) != game::EnemyCount(extended, p))
                fail(Case(it, "enemyCount", p));
        }
        for (int32_t a = -1; a < 8; ++a)
            for (int32_t b = -1; b < 8; ++b)
                if (game::OnSameTeam(classic, a, b) != game::OnSameTeam(extended, a, b)) fail(Case(it, "onSameTeam", a, b));
        for (int32_t team = -1; team < 5; ++team)
            if (game::TeamHasHuman(classic, team) != game::TeamHasHuman(extended, team)) fail(Case(it, "teamHuman", team));
        if (play::FirstHuman(classic) != play::FirstHuman(extended)) fail(Case(it, "firstHuman"));
        bool anyAlive = false;
        for (const model::Player p : classic.Players()) anyAlive |= !p.IsDead();
        if (anyAlive)
            for (int32_t prev = 0; prev < 8; ++prev) {
                int days[2] = {0, 0};
                int32_t next[2] = {-1, -1};
                play::AdvanceTurn(classic, prev, [&] { return ++days[0], 0; }, next[0]);
                play::AdvanceTurn(extended, prev, [&] { return ++days[1], 0; }, next[1]);
                if (next[0] != next[1] || days[0] != days[1]) fail(Case(it, "advanceTurn", prev, next[0]));
                for (int kind = 0; kind < 2; ++kind)
                    if (play::NextOfKind(classic, prev, kind != 0) != play::NextOfKind(extended, prev, kind != 0))
                        fail(Case(it, "nextOfKind", prev, kind));
            }
        // checkPlayerLoss's step for every player and countdown.
        for (const model::Player p : classic.Players()) {
            const model::Player x = extended.PlayerAt(p.Index());
            for (int8_t cd = -1; cd <= 7; ++cd)
                if (game::PlayerLossStep(p.HeroCount(), p.TownCount(), cd) !=
                    game::PlayerLossStep(x.HeroCount(), x.TownCount(), cd))
                    fail(Case(it, "playerLossStep", p.Index(), cd));
        }
        // The growth: hasGivenArtifact, getGrowthRate of every level, increasePopulation.
        const Tables& t = Shared();
        const adv::GrowthWorld gc = t.Growth(classic), ge = t.Growth(extended);
        // A hero count past the list's 8 slots (a hacked save) has no extended copy (model::ToExtended keeps the slots):
        // the classic side answers from the slots or refuses at the ninth entry, the copy answers for its slots - such a
        // player is not compared (overlaid: the original reads playerData's next fields there).
        auto overlaid = [&](int32_t p) { return classic.IsPlayer(p) && classic.PlayerAt(p).HeroCount() > 8; };
        int overlaidSeen = 0;
        for (int32_t p = -1; p <= 8; ++p) {
            if (overlaid(p)) {
                ++overlaidSeen;
                continue;
            }
            for (int32_t art : {kStatueOfLegion, 118, 120, 7})
                if (adv::HasGivenArtifact(p, art, gc) != adv::HasGivenArtifact(p, art, ge)) fail(Case(it, "hasGiven", p, art));
        }
        overlaidPlayers += overlaidSeen;
        for (int32_t i = 0; i < classic.TownCount(); ++i) {
            const bool skip = overlaid(classic.TownAt(i).Owner());
            for (int32_t level = -1; level <= 15; ++level) {
                const std::optional<int16_t> a = adv::GrowthRate(classic.TownAt(i), level, gc);
                const std::optional<int16_t> b = adv::GrowthRate(extended.TownAt(i), level, ge);
                ++rates;
                refusedRates += !a;
                if (!skip && a != b) fail(Case(it, "growthRate", i, level));
            }
            if (skip) continue;
            const int32_t c1 = int32_t(r() % 150), c2 = int32_t(r() % 150), bonus = int32_t(r() % 7);
            const int ra = adv::IncreasePopulation(classic.TownAt(i), c1, c2, bonus, gc);
            const int rb = adv::IncreasePopulation(extended.TownAt(i), c1, c2, bonus, ge);
            if (ra != rb) fail(Case(it, "increasePopulation", i, ra));
            const model::Span<int16_t> xa = classic.TownAt(i).Recruits(), xb = extended.TownAt(i).Recruits();
            for (size_t k = 0; k < xa.size(); ++k)
                if (xa[k] != xb[k]) {
                    fail(Case(it, "recruits", i, int32_t(k)));
                    break;
                }
        }
    }
    std::printf("  %d games, %d of %d growth rates refused on both sides, %d overlaid hero lists skipped\n", runs,
                refusedRates, rates, overlaidPlayers);
    CHECK(refusedRates > 0 && refusedRates < rates);
    CHECK_EQ(bad, 0);
}

namespace {

// The 12-player game of ModelPlay_TwelvePlayerDays: player p has hero p, town p (type p % 9, the first two dwellings
// and the village hall built) and a gold mine; teams p % 4; players 2 and 9 are human.
model::ext::Game TwelvePlayers() {
    model::Limits limits = model::Limits::Classic();
    limits.players = 12;
    limits.heroes = 24;
    model::ext::Game e = model::ext::Game::Make(limits);
    e.difficulty = 2;
    e.dayOfWeek = 1;
    for (int32_t p = 0; p < 12; ++p) {
        model::ext::Player& pl = e.players[size_t(p)];
        pl.human = p == 2 || p == 9;
        pl.team = p % 4;
        model::ext::Hero& h = e.heroes[size_t(p)];
        h.id = p;
        h.owner = p;
        h.level = 1;
        pl.heroes = {p};
        model::ext::Town t = e.MakeTown();
        t.owner = p;
        t.type = p % 9;
        for (int b : {10, kFirstDwelling, kFirstDwelling + 1}) t.built[size_t(b)] = t.builtIncluded[size_t(b)] = true;
        e.towns.push_back(t);
        pl.towns = {p};
        e.mines.push_back({p, int32_t(model::Resource::Gold)});
    }
    // Player 11's hero carries the Statue of Legion: its towns grow faster (hasGivenArtifact past player 7).
    e.heroes[11].body[0].id = kStatueOfLegion;
    return e;
}

}  // namespace

// A 12-player extended game runs whole days on the same rules as the classic game.
TEST(ModelPlay_TwelvePlayerDays) {
    model::ext::Game e = TwelvePlayers();
    const model::Game g = model::Game::Extended(e);
    CHECK_EQ(g.PlayerCount(), 12);
    CHECK(!g.GetLimits().FitsClassic());
    const Tables& tables = Shared();
    const adv::GrowthWorld gw = tables.Growth(g);
    std::vector<game::HeroSpecialty> specialties(24);
    for (game::HeroSpecialty& s : specialties) s.type = 3;  // no specialty income
    adv::EconomyContext economy{g, &specialties, nullptr};

    // The players: past 8 by the game's count.
    CHECK(game::IsHuman(g, 9));
    CHECK(!game::IsHuman(g, 11));
    CHECK(game::IsLastHuman(g, 9));
    CHECK(!game::IsLastHuman(g, 2));
    CHECK(game::NextHumanPlayer(g, 9) == std::optional<int32_t>(2));   // wraps modulo 12
    CHECK(game::NextHumanPlayer(g, 11) == std::optional<int32_t>(2));
    CHECK(game::NextHumanPlayer(g, 2) == std::optional<int32_t>(9));
    CHECK(game::OnSameTeam(g, 1, 9));                     // team 1
    CHECK(!game::OnSameTeam(g, 1, 10));
    CHECK_EQ(game::EnemyCount(g, 10), 9);                 // 12 alive, team 2 = {2, 6, 10}
    CHECK_EQ(play::FirstHuman(g), 2);
    CHECK(!play::TakesTurn(g, 12));
    CHECK(!adv::HasGivenArtifact(12, kStatueOfLegion, gw));
    CHECK(adv::HasGivenArtifact(11, kStatueOfLegion, gw) == std::optional<bool>(true));
    CHECK(adv::HasGivenArtifact(10, kStatueOfLegion, gw) == std::optional<bool>(false));

    // nextPlayer's order: the humans (2, 9), then the computers 0..11 without 2 and 9, a new day before the humans.
    {
        std::vector<int32_t> order;
        int newDays = 0;
        int32_t p = 2;
        for (int k = 0; k < 24; ++k) {
            CHECK_EQ(play::AdvanceTurn(g, p, [&] { return ++newDays, 0; }, p), 0);
            order.push_back(p);
        }
        const std::vector<int32_t> cycle = {9, 0, 1, 3, 4, 5, 6, 7, 8, 10, 11, 2};
        std::vector<int32_t> expected = cycle;
        expected.insert(expected.end(), cycle.begin(), cycle.end());
        CHECK(order == expected);
        CHECK_EQ(newDays, 2);
    }

    // The day loop: every living player's turn; at the end of a turn checkEndGame's sweep (checkPlayerLoss for every
    // living player) and the current player's countdown (EndOfTurnChecks); perDay: calculateProduction and the
    // income, the date, a new week's growth (increasePopulation).
    std::vector<int> turns(12, 0);
    std::vector<int32_t> order;
    int weeks = 0;
    auto playerDead = [&](int32_t p) {  // playerDead's model part: dead, its mines released (claimMine(-1))
        g.PlayerAt(p).SetDead(true);
        for (model::ext::Mine& m : e.mines)
            if (m.owner == p) m.owner = -1;
    };
    auto sweep = [&] {
        for (const model::Player pl : g.Players()) {
            if (pl.IsDead()) continue;
            int8_t& countdown = e.players[size_t(pl.Index())].deathCountDown;
            const game::LossStep step = game::PlayerLossStep(pl.HeroCount(), pl.TownCount(), countdown);
            if (step == game::LossStep::Eliminated || step == game::LossStep::CountdownExpired) playerDead(pl.Index());
            countdown = game::StepCountdown(step, countdown);
        }
    };
    play::LoopHooks hooks;
    hooks.turn = [&](int32_t p, int32_t day) -> int {
        order.push_back(p);
        ++turns[size_t(p)];
        if (day == 1 && p == 5) {  // player 5 loses its hero and its town
            e.heroes[5].owner = -1;
            e.players[5].heroes.clear();
            e.towns[5].owner = -1;
            e.players[5].towns.clear();
        }
        if (day == 1 && p == 7) {  // player 7's town is taken by player 8: seven days to take one back
            e.towns[7].owner = 8;
            e.players[7].towns.clear();
            e.players[8].towns.push_back(7);
        }
        sweep();
        int8_t& own = e.players[size_t(p)].deathCountDown;
        if (!g.PlayerAt(p).IsDead() && own > 0) --own;
        return 0;
    };
    std::vector<std::array<int32_t, 7>> gold;  // after each day
    hooks.afterDay = [&](int32_t) -> int {
        std::array<int32_t, 7> v{};
        for (int k = 0; k < 7; ++k) v[size_t(k)] = g.PlayerAt(k == 6 ? 11 : k).Resource(model::Resource::Gold);
        gold.push_back(v);
        return 0;
    };
    auto perDay = [&]() -> int {
        if (adv::CalculateProduction(economy) != 0) return map::kNotReproduced;
        adv::AddIncomeToResources(g);
        if (++e.dayOfWeek > 7) {
            e.dayOfWeek = 1;
            ++e.week;
            ++weeks;
            for (const model::Town t : g.Towns())
                if (adv::IncreasePopulation(t, -1, -1, 0, gw) != 0) return map::kNotReproduced;
        }
        return 0;
    };
    int32_t current = -1;
    play::LoopResult r;
    const int v = play::RunDays(g, 14, hooks, perDay, [&](int32_t p) { current = p; }, r);
    CHECK_EQ(v, 0);
    CHECK_EQ(r.days, 14);
    CHECK_EQ(weeks, 2);
    // Turns: players 8..11 play every day; player 5 is eliminated at the end of its turn on day 1 (no heroes, no
    // towns); player 7's countdown starts at the end of its day-1 turn (7, then 6), runs out after its day-7 turn and
    // the next turn's sweep (player 8's) eliminates it.
    for (int32_t p : {0, 1, 2, 3, 4, 6, 8, 9, 10, 11}) CHECK_EQ(turns[size_t(p)], 14);
    CHECK_EQ(turns[5], 2);
    CHECK_EQ(turns[7], 8);
    CHECK(g.PlayerAt(5).IsDead());
    CHECK(g.PlayerAt(7).IsDead());
    CHECK_EQ(current, 11);
    CHECK_EQ(r.turns, 10 * 14 + 2 + 8);
    CHECK_EQ(order[0], 0);
    CHECK_EQ(order[11], 11);
    CHECK_EQ(game::EnemyCount(g, 10), 7);  // 10 alive, team 2 = {2, 6, 10}
    CHECK(!play::TakesTurn(g, 5));
    // Income: player 11 gains the same each day (its gold mine and village hall); player 5's stopped with its death
    // (its mine released: no income while dead either way).
    CHECK_EQ(int(gold.size()), 14);
    const int32_t daily = gold[1][6] - gold[0][6];
    CHECK(daily > 0);
    for (size_t d = 1; d < gold.size(); ++d) CHECK_EQ(gold[d][6] - gold[d - 1][6], daily);
    CHECK_EQ(gold[13][6], 14 * daily);
    for (size_t d = 2; d < gold.size(); ++d) CHECK_EQ(gold[d][5], gold[1][5]);
    CHECK(gold[1][5] > 0);
    // Growth: two new weeks. Town 11 (player 11, the Statue of Legion) grows by its rate twice; town 5 (neutral since
    // day 1) by half its rate; town 10 (no statue) slower than town 11's same-level rate would be without it.
    for (int32_t level = 0; level < 2; ++level) {
        const std::optional<int16_t> rate11 = adv::GrowthRate(g.TownAt(11), level, gw);
        const std::optional<int16_t> rate5 = adv::GrowthRate(g.TownAt(5), level, gw);
        CHECK(rate11 && *rate11 > 0);
        CHECK(rate5 && *rate5 > 0);
        if (rate11) CHECK_EQ(int32_t(e.towns[11].recruits[size_t(level)]), 2 * int32_t(*rate11));
        if (rate5) CHECK_EQ(int32_t(e.towns[5].recruits[size_t(level)]), 2 * (int32_t(*rate5) / 2));
        CHECK_EQ(int32_t(e.towns[11].recruits[size_t(level) + 2]), 0);  // not built
    }
    // The statue's share: town 11 with the owner's statue against the same town with the statue taken off.
    const std::optional<int16_t> with = adv::GrowthRate(g.TownAt(11), 0, gw);
    e.heroes[11].body[0].id = -1;
    const std::optional<int16_t> without = adv::GrowthRate(g.TownAt(11), 0, gw);
    CHECK(with && without && *with > *without);
    // A town owned past the game's players: refused (no neighbouring records in the extended storage).
    e.towns[11].owner = 12;
    CHECK(!adv::GrowthRate(g.TownAt(11), 0, gw));
}

// The cost of the moved rules (printed, not checked): getGrowthRate over every town and level, the turn order and
// takesTurn over the players, classic and extended.
TEST(ModelPlay_FacadeTiming) {
    std::mt19937 r(77);
    ClassicCase c;
    BuildClassic(r, c);
    while (c.towns.size() < 8) BuildClassic(r, c);
    const model::Game classic = c.Game();
    model::ext::Game e = model::ToExtended(classic);
    const model::Game extended = model::Game::Extended(e);
    const Tables& t = Shared();
    auto growth = [&](const model::Game& g) {
        const adv::GrowthWorld w = t.Growth(g);
        const auto t0 = std::chrono::steady_clock::now();
        int32_t sum = 0;
        for (int i = 0; i < 2000; ++i)
            for (int32_t k = 0; k < g.TownCount(); ++k)
                for (int32_t level = 0; level < 14; ++level) sum += adv::GrowthRate(g.TownAt(k), level, w).value_or(0);
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
        return us / 2000 / double(g.TownCount() * 14) + double(sum & 0);
    };
    auto turns = [&](const model::Game& g) {
        const auto t0 = std::chrono::steady_clock::now();
        int32_t sum = 0;
        for (int i = 0; i < 20000; ++i)
            for (int32_t p = 0; p < g.PlayerCount(); ++p) sum += play::TakesTurn(g, p) + game::IsHuman(g, p);
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
        return us * 1000 / 20000 / double(g.PlayerCount()) + double(sum & 0);
    };
    growth(classic);
    std::printf("  getGrowthRate: classic %.3f us, extended %.3f us per call\n", growth(classic), growth(extended));
    std::printf("  takesTurn + isHuman: classic %.1f ns, extended %.1f ns per player\n", turns(classic), turns(extended));
    CHECK(true);
}

// The checks of a computer's turn (and of nextPlayer / doNewTurn, whose worlds are the same) show their messages: a hero
// the map must not lose falls to a computer and the game says so before it ends (it went to the main menu without a word).
TEST(Play_ComputersTurnShowsLossMessage) {
    constexpr size_t kLossType = 0x7c, kLossHeroId = 0x98, kLossMet = 0x9e, kVictoryType = 0x30, kTeams = 0x0d, kLossLoser = 0x9f, kHeroLost = 1;
    constexpr size_t kTextHeroLost = 254;
    constexpr int32_t kHero = 5;
    auto state = std::make_unique<play::GameState>();
    play::GameState& st = *state;
    st.game.heroes.resize(156);
    st.game.heroes[size_t(kHero)].id = int16_t(kHero);
    std::snprintf(st.game.heroes[size_t(kHero)].name, sizeof st.game.heroes[size_t(kHero)].name, "Astral");
    st.game.players[0].human = 1;
    for (size_t p = 0; p < st.game.players.size(); ++p) {
        st.game.players[p].heroCount = st.game.players[p].townCount = 1;
        st.game.isDead[p] = p > 1;  // the human and one computer
    }
    auto& raw = st.game.map.header.raw;
    raw[kVictoryType] = 0xff, raw[kTeams + 1] = 1;
    raw[kLossType] = uint8_t(kHeroLost), raw[kLossHeroId] = uint8_t(kHero), raw[kLossMet] = 1, raw[kLossLoser] = 0;
    std::vector<std::string> general(800);
    general[kTextHeroLost] = "Lost %s";
    play::AiData data;
    game::HeroTables tables = Shared().heroTables;
    const std::remove_const_t<std::remove_pointer_t<decltype(tables.movement)>> movement{};
    tables.movement = &movement;
    const std::remove_const_t<std::remove_pointer_t<decltype(map::NewMapContext::objectTypes)>> objectTypes{};
    const auto newMapHeap = std::make_unique<map::NewMapContext>();
    map::NewMapContext& newMap = *newMapHeap;
    newMap.objectTypes = &objectTypes;
    newMap.tables = &tables;
    newMap.townConstants = &Shared().townConstants;
    data.tables = &tables;
    data.newMap = &newMap;
    data.townConstants = &Shared().townConstants;
    data.creatures = &Shared().creatures;
    data.general = &general;
    data.adventureControl = true;
    const auto session = std::make_unique<play::AiSession>();
    play::AiTurnHooks hooks;
    std::vector<game::EndGameDialog> recorded;
    std::vector<std::string> shown;
    hooks.dialogs = &recorded;
    hooks.messageRecorded = [&](const game::EndGameDialog& e) { shown.push_back(e.text); };
    {
        play::AiTurn turn(st, data, *session, hooks, 1);
        CHECK(!turn.worlds().mw.GameOver());
        CHECK(game::CheckEndGame(st.game, 0, turn.worlds().vc) == 0);
        CHECK(turn.worlds().mw.GameOver());  // moveAllHeroes stops at once (it walked on: Elbow Room on the stand, 2026-12-26)
    }
    CHECK(st.gameOver == 1);
    CHECK(shown.size() == 1 && shown[0] == "Lost Astral");
}
