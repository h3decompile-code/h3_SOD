// The model pilot (re/notes/model-facade-pilot.md): the facade (h3/model/game.h) over the classic records and the
// extended storage, with the daily economy (h3/adv/economy.h) as the rules on top.
//  - Model_ClassicExtendedEquivalence: random classic economies (hacked values included) and their extended copies
//    (model::ToExtended) give the same incomes, daily gold, artifact counts and refusals - the facade adds nothing.
//    The classic side itself is diff-tested against the image (Diff_Economy_Production, Diff_Economy_NullListIds).
//  - Model_TwelvePlayers: a 12-player extended game (no file format yet): players 8..11 get their income by the same
//    rules, a player index past the game's players is refused (refuse-past-limit).
#include <array>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

#include "h3/adv/economy.h"
#include "h3/model/game.h"
#include "test.h"

using namespace h3;

namespace {

struct ClassicCase {
    std::array<map::PlayerState, 8> players{};
    std::array<map::PlayerTowns, 8> playerTowns{};
    std::vector<game::HeroState> heroes;
    std::vector<game::TownState> towns;
    std::vector<map::Mine> mines;
    std::array<uint8_t, 8> isDead{};
    std::array<int8_t, 8> handicap{};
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
        return model::Game::Classic(s);
    }
};

std::vector<game::HeroSpecialty> RandomSpecialties(std::mt19937& r, size_t n) {
    std::vector<game::HeroSpecialty> v(n);
    for (game::HeroSpecialty& s : v) {
        s.type = int32_t(r() % 4);
        s.bonusId = int32_t(r() % 15);
    }
    return v;
}

// A random classic economy in the shape Diff_Economy_Production builds, with some hacked values (an Estates level
// outside 0..3, an owner past the players, a mine type past the table, a town list entry -1).
void BuildClassic(std::mt19937& r, ClassicCase& c) {
    const bool hack = r() % 4 == 0;  // one economy in four carries hacked values
    const int32_t kArts[] = {0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x8c};
    c.heroes.assign(156, game::HeroState{});
    for (size_t i = 0; i < c.heroes.size(); ++i) {
        game::HeroState& h = c.heroes[i];
        h.owner = r() % 3 == 0 ? int8_t(-1) : int8_t(r() % 8);
        if (hack && r() % 200 == 0) h.owner = int8_t(8 + r() % 100);
        h.secSkill[13] = int8_t(r() % 4);
        if (hack && r() % 20 == 0) h.secSkill[13] = int8_t(r());
        h.id = r() % 10 == 0 ? int32_t(r() % 156) : int32_t(i);
        h.level = int16_t(1 + r() % 40);
        for (int k = 0; k < 7; ++k) {
            h.armyTypes[k] = r() % 8 == 0 ? adv::kCrystalDragon : int32_t(r() % 150);
            h.armyCounts[k] = int32_t(r() % 30);
        }
        for (game::HeroArtifact& a : h.bodyArtifacts) a.id = r() % 4 == 0 ? kArts[r() % 10] : -1;
    }
    c.towns.clear();
    const size_t nt = r() % 12;
    for (size_t i = 0; i < nt; ++i) {
        game::TownState t;
        t.owner = int8_t(r() % 4 == 0 ? -1 : int(r() % 8));
        t.type = uint8_t(r() % 9);
        t.built = r();
        t.builtIncluded = (uint64_t(r()) << 32) | r();
        t.mysticPondCount = int8_t(r() % 3 || !hack ? r() % 5 : r());
        t.mysticPondType = int32_t(hack && r() % 20 == 0 ? 9 : r() % 7);
        t.garrisonHero = r() % 3 == 0 ? int32_t(r() % 156) : -1;
        for (int k = 0; k < 7; ++k) {
            t.garrisonTypes[k] = r() % 6 == 0 ? adv::kCrystalDragon : (r() % 2 ? -1 : int32_t(r() % 150));
            t.garrisonCounts[k] = int32_t(r() % 20);
        }
        c.towns.push_back(t);
    }
    c.mines.clear();
    const size_t nm = r() % 16;
    for (size_t i = 0; i < nm; ++i) {
        map::Mine m;
        m.owner = uint8_t(r() % 3 == 0 ? 0xFF : r() % 8);
        if (hack && r() % 20 == 0) m.owner = uint8_t(8 + r() % 200);
        m.type = uint8_t(r() % 8 == 0 ? 100 : r() % 7);
        c.mines.push_back(m);
    }
    for (int p = 0; p < 8; ++p) {
        map::PlayerState& ps = c.players[size_t(p)];
        ps = map::PlayerState{};
        ps.owner = int8_t(p);
        ps.heroCount = int8_t(r() % 9);
        for (int k = 0; k < 8; ++k) ps.heroes[size_t(k)] = int32_t(r() % 156);
        map::PlayerTowns& pt = c.playerTowns[size_t(p)];
        pt.count = int8_t(nt ? r() % (nt + 1) : 0);
        for (size_t k = 0; k < pt.towns.size(); ++k) pt.towns[k] = int8_t(nt ? r() % nt : 0);
        if (hack && pt.count > 0 && r() % 10 == 0) pt.towns[r() % size_t(pt.count)] = -1;
        ps.townCount = pt.count;
        for (int32_t& v : ps.resources) v = int32_t(r() % 50000);
        for (int32_t& v : ps.income) v = int32_t(r());
        ps.human = uint8_t(r() % 2);
        c.isDead[size_t(p)] = uint8_t(r() % 5 == 0);
        c.handicap[size_t(p)] = int8_t(r() % 3);
    }
    c.difficulty = int8_t(r() % 5);
    c.day = uint16_t(1 + r() % 7);
}

std::array<int32_t, 7> Income(const model::Player& p) {
    std::array<int32_t, 7> v{};
    for (int k = 0; k < 7; ++k) v[size_t(k)] = p.Income(model::Resource(k));
    return v;
}

}  // namespace

TEST(Model_Limits) {
    const model::Limits& c = model::Limits::Classic();
    CHECK_EQ(c.players, 8);
    CHECK_EQ(c.heroes, 156);
    CHECK_EQ(c.townsPerPlayer, 48);
    CHECK_EQ(c.armySlots, 7);
    CHECK(c.FitsClassic());
    model::Limits twelve = c;
    twelve.players = 12;
    CHECK(!twelve.FitsClassic());
    ClassicCase cc;
    CHECK(cc.Game().IsClassic());
    CHECK_EQ(cc.Game().GetLimits().players, 8);
}

TEST(Model_HeroView) {
    game::HeroState h;
    h.flags = (1u << 18) | 2u;
    h.owner = int8_t(-1);
    h.secSkill[13] = int8_t(-3);
    const model::Hero v = model::Hero::Of(h);
    CHECK(v.Has(model::HeroFlag::InBoat));
    CHECK(v.Has(model::HeroFlag::Stables));
    CHECK(!v.Has(model::HeroFlag::SpeedCheat));
    CHECK_EQ(v.Owner(), -1);
    CHECK_EQ(int(v.SkillLevel(model::SecondarySkill::Estates)), -3);
    CHECK_EQ(int(v.ArmyTypes().size()), 7);
    CHECK_EQ(int(v.Body().size()), 19);
    map::Mine m;
    m.owner = 0xFF;
    m.type = 0x80;
    CHECK_EQ(model::Mine::Of(m).Owner(), -1);   // the original's movsx
    CHECK_EQ(model::Mine::Of(m).Type(), -128);
}

// The same rules on the classic records and on their extended copy.
TEST(Model_ClassicExtendedEquivalence) {
    std::mt19937 r(9091);
    const std::vector<game::HeroSpecialty> specialties = RandomSpecialties(r, 156);
    static game::HeroLevelConstants levels;
    for (int32_t& v : levels.estates) v = int32_t(r() % 2000) - 1000;
    int bad = 0, runs = 0, refused = 0;
    for (int it = 0; it < 3000 && bad < 8; ++it) {
        ClassicCase c;
        BuildClassic(r, c);
        adv::EconomyContext classic{c.Game(), &specialties, r() % 4 ? &levels : nullptr};
        model::ext::Game e = model::ToExtended(classic.game);
        adv::EconomyContext extended{model::Game::Extended(e), &specialties, classic.levels};
        CHECK(!extended.game.IsClassic());
        ++runs;
        // computeDailyGold and numOfGivenArtifact before calculateProduction (which writes the incomes).
        for (int32_t p = -1; p <= 8; ++p) {
            const bool silo = r() % 2 != 0;
            if (adv::ComputeDailyGold(p, silo, classic) != adv::ComputeDailyGold(p, silo, extended)) {
                ++bad;
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": computeDailyGold " + std::to_string(p));
            }
            const int32_t art = int32_t(0x6d + r() % 32);
            if (adv::NumOfGivenArtifact(p, art, classic) != adv::NumOfGivenArtifact(p, art, extended)) {
                ++bad;
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": numOfGivenArtifact " + std::to_string(p));
            }
        }
        const int a = adv::CalculateProduction(classic), b = adv::CalculateProduction(extended);
        refused += a != 0;
        if (a != b) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": calculateProduction " + std::to_string(a) +
                                               "/" + std::to_string(b));
            continue;
        }
        if (a == 0) adv::AddIncomeToResources(classic.game);
        if (a == 0) adv::AddIncomeToResources(extended.game);
        for (int32_t p = 0; p < 8; ++p) {
            const model::Player x = classic.game.PlayerAt(p), y = extended.game.PlayerAt(p);
            bool same = Income(x) == Income(y);
            for (int k = 0; k < 7; ++k) same &= x.Resource(model::Resource(k)) == y.Resource(model::Resource(k));
            if (!same) {
                ++bad;
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": player " + std::to_string(p));
                break;
            }
        }
    }
    std::printf("  %d economies, %d refused on both sides\n", runs, refused);
    CHECK(refused > 0 && refused < runs);
    CHECK_EQ(bad, 0);
}

// A 12-player extended game: the counts come from its Limits and its vectors, not from 8.
TEST(Model_TwelvePlayers) {
    model::Limits limits = model::Limits::Classic();
    limits.players = 12;
    limits.heroes = 20;
    CHECK(!limits.FitsClassic());
    model::ext::Game e = model::ext::Game::Make(limits);
    e.difficulty = 2;  // no AI bonus, no AI gold factor
    e.dayOfWeek = 3;   // no weekly crystal, treasury or pond
    CHECK_EQ(int(e.players.size()), 12);
    std::vector<game::HeroSpecialty> specialties(20);
    for (game::HeroSpecialty& s : specialties) s.type = 3;  // a spell specialty: no income
    specialties[1] = {};
    specialties[1].type = int32_t(model::SpecialtyKind::Resource);
    specialties[1].bonusId = int32_t(model::Resource::Gold);  // +350 gold (by the hero's id)
    for (int p = 0; p < 12; ++p) e.players[size_t(p)].human = p % 2 != 0;

    // Player 11 (human): a gold mine, a sawmill, a Castle with the capitol and the silo, hero 0 with advanced Estates.
    e.mines.push_back({11, int32_t(model::Resource::Gold)});
    e.mines.push_back({11, int32_t(model::Resource::Wood)});
    e.mines.push_back({10, int32_t(model::Resource::Ore)});
    e.mines.push_back({-1, int32_t(model::Resource::Gems)});
    e.mines.push_back({11, 100});  // a lighthouse: no income
    model::ext::Town castle = e.MakeTown();
    castle.owner = 11;
    castle.type = 0;
    castle.built[size_t(model::Building::Capitol)] = true;
    castle.built[size_t(model::Building::ResourceSilo)] = true;
    e.towns.push_back(castle);
    e.players[11].towns = {0};
    e.heroes[0].id = 0;
    e.heroes[0].owner = 11;
    e.heroes[0].secondary[size_t(model::SecondarySkill::Estates)] = 2;  // 250 gold
    e.players[11].heroes = {0};
    // Player 10 (computer): hero 1 with the gold specialty and an Endless Sack of Gold.
    e.heroes[1].id = 1;
    e.heroes[1].owner = 10;
    e.heroes[1].body[0].id = 0x73;
    e.players[10].heroes = {1};
    // Player 9 dead: its income stays.
    e.players[9].dead = true;
    e.players[9].income.fill(77);
    e.players[11].resources[6] = 100;

    adv::EconomyContext ctx{model::Game::Extended(e), &specialties, nullptr};
    CHECK_EQ(ctx.game.PlayerCount(), 12);
    CHECK(ctx.game.IsPlayer(11));
    CHECK(!ctx.game.IsPlayer(12));
    CHECK(adv::ComputeDailyGold(11, true, ctx) == std::optional<int32_t>(1000 + 4000 + 250));
    CHECK(adv::NumOfGivenArtifact(10, 0x73, ctx) == std::optional<int32_t>(1));
    CHECK(!adv::ComputeDailyGold(12, false, ctx));  // past the game's players
    CHECK_EQ(adv::CalculateProduction(ctx), 0);
    const std::array<int32_t, 7> p11 = {2 + 1, 0, 1, 0, 0, 0, 1000 + 4000 + 250};
    const std::array<int32_t, 7> p10 = {0, 0, 2, 0, 0, 0, 350 + 1000};
    const std::array<int32_t, 7> p9 = {77, 77, 77, 77, 77, 77, 77};
    CHECK(Income(ctx.game.PlayerAt(11)) == p11);
    CHECK(Income(ctx.game.PlayerAt(10)) == p10);
    CHECK(Income(ctx.game.PlayerAt(9)) == p9);
    for (int p = 0; p < 9; ++p) CHECK(Income(ctx.game.PlayerAt(p)) == (std::array<int32_t, 7>{}));
    adv::AddIncomeToResources(ctx.game);
    CHECK_EQ(e.players[11].resources[6], 100 + 5250);
    CHECK_EQ(e.players[9].resources[6], 0);

    // Difficulty 4: the computer player 10's gold × 1.5 and the AI's bonus resources (ore: 2 → the week's share).
    e.difficulty = 4;
    CHECK(adv::ComputeDailyGold(10, false, ctx) == std::optional<int32_t>(2025));
    CHECK_EQ(adv::CalculateProduction(ctx), 0);
    CHECK(e.players[10].income[2] > 2);
    CHECK_EQ(e.players[11].income[6], 5250);  // human: unchanged

    // An owner past the game's players: nothing to add for a hero without a resource specialty (the original writes
    // nothing for it either); with one, refused (production[k] of a record past the players: no neighbouring records
    // in the extended storage, GF-GAME-10).
    e.heroes[5].owner = 12;
    CHECK_EQ(adv::CalculateProduction(ctx), 0);
    specialties[5] = {};
    specialties[5].type = int32_t(model::SpecialtyKind::Resource);
    specialties[5].bonusId = int32_t(model::Resource::Ore);
    CHECK_EQ(adv::CalculateProduction(ctx), map::kNotReproduced);
}

// The facade's cost (printed, not checked): calculateProduction on the same economy, classic and extended.
TEST(Model_FacadeTiming) {
    std::mt19937 r(5);
    const std::vector<game::HeroSpecialty> specialties = RandomSpecialties(r, 156);
    ClassicCase c;
    do {
        BuildClassic(r, c);
        adv::EconomyContext probe{c.Game(), &specialties, nullptr};
        if (adv::CalculateProduction(probe) == 0) break;
    } while (true);
    adv::EconomyContext classic{c.Game(), &specialties, nullptr};
    model::ext::Game e = model::ToExtended(classic.game);
    adv::EconomyContext extended{model::Game::Extended(e), &specialties, nullptr};
    auto time = [](adv::EconomyContext& ctx) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 2000; ++i) adv::CalculateProduction(ctx);
        return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 2000;
    };
    time(classic);
    const double a = time(classic), b = time(extended);
    std::printf("  calculateProduction: classic %.2f us, extended %.2f us per call\n", a, b);
    CHECK(a > 0 && b > 0);
}
