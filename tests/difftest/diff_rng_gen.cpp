// RNG generators of re/tasks/rng.md (q7-rng-gen): grids of states and seeds driven through the GOG image and our port,
// comparing the state, the RNG (state and the trace of draws, rng_trace.h) and the host effects where a step has any.
//
// Diff_RngWeekMonth (RNG-G3): game::perWeek / game::perMonth on four user maps after newMap (small and large, with and
// without neutral towns): weeks 1..4 x months 1..12 x seeds (2 in the sampled run, 5 under H3_FULL). Before each case
// the neutral towns' fort, citadel and castle are toggled at random (perWeek's troop roll depends on them). The game
// runs on from case to case (the towns grow, the months add monsters), so later cases see a busier map. A special
// rumour of category 9 sorts the image's uninitialized frame: ours takes it from the image's run (e2etest::RumourFrame),
// the image's perWeek runs first when ours asks for it.
//
// Diff_RngTavernPool (RNG-G8): game::setWeeklyRecruits over a grid of tavern states (see the test).
// The other generators sit next to their stands: Diff_RngQuickCombat (G7, diff_ownership.cpp), Diff_RngRmgTemplates
// (G6, diff_rmg_generate.cpp), Diff_RngRandomObjects (G4, diff_h3m_random.cpp).
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/e2e_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/rng_trace.h"
#include "difftest/throw_catch.h"
#include "h3/adv/new_week.h"
#include "h3/map/map_ids.h"
#include "h3/map/newmap_recruits.h"
#include "h3/play/game_calls.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using h3::game::TownState;
using h3mtest::At;

namespace {

namespace rg {
constexpr ref::Addr kPerWeek = {0x4c8440, 0x4c8540};       // thiscall game::perWeek()
constexpr ref::Addr kPerMonth = {0x4c8c00, 0x4c8d00};      // thiscall game::perMonth()
constexpr ref::Addr kCompleteDraw = {0x40f7d0, 0x40f8d0};  // thiscall advManager::completeDraw(bool)
constexpr ref::Addr kWeekType = {0x6977a0, 0x6967c0};
constexpr ref::Addr kWeekCreature = {0x69844c, 0x69746c};
constexpr ref::Addr kMonthType = {0x698884, 0x6978a4};
constexpr ref::Addr kMonthCreature = {0x697798, 0x6967b8};
}  // namespace rg

int g_imageDraws = 0;
void __fastcall NoDraw(void*, void*, int) { ++g_imageDraws; }

template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void WriteWeekGlobals(const NewMapGame& game) {
    *At<int32_t>(rg::kWeekType) = game.weekType;
    *At<int32_t>(rg::kWeekCreature) = game.weekCreature;
    *At<int32_t>(rg::kMonthType) = game.monthType;
    *At<int32_t>(rg::kMonthCreature) = game.monthCreature;
}

std::string CompareWeekGlobals(const NewMapGame& game) {
    const int32_t wt = *At<int32_t>(rg::kWeekType), wc = *At<int32_t>(rg::kWeekCreature);
    const int32_t mt = *At<int32_t>(rg::kMonthType), mc = *At<int32_t>(rg::kMonthCreature);
    if (wt != game.weekType || wc != game.weekCreature)
        return "week " + std::to_string(wt) + "/" + std::to_string(wc) + " ours " + std::to_string(game.weekType) + "/" +
               std::to_string(game.weekCreature);
    if (mt != game.monthType || mc != game.monthCreature)
        return "month " + std::to_string(mt) + "/" + std::to_string(mc) + " ours " + std::to_string(game.monthType) +
               "/" + std::to_string(game.monthCreature);
    return {};
}

// The map's size from the .h3m header (version, any players, size).
int32_t HeaderSize(const std::vector<uint8_t>& b) {
    if (b.size() < 9) return 0;
    int32_t v;
    std::memcpy(&v, b.data() + 5, 4);
    return v;
}

}  // namespace

TEST(Diff_RngWeekMonth) {
    const std::string gameDir = test::OriginalDir();
    // All maps: the four kinds are picked from the whole list (the first map of each kind that runs alike).
    std::vector<std::filesystem::path> maps;
    {
        std::error_code ec;
        for (auto it = std::filesystem::recursive_directory_iterator(gameDir + "/Maps", ec);
             !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
            if (it->is_regular_file() && _stricmp(it->path().extension().string().c_str(), ".h3m") == 0)
                maps.push_back(it->path());
    }
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    nmtest::CallPatch drawPatch(rg::kPerMonth, rg::kCompleteDraw, 0x300, 0x378, reinterpret_cast<const void*>(&NoDraw));
    if (!session.Ok() || !drawPatch.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    nmtest::Saved<int32_t> weekType(rg::kWeekType), weekCreature(rg::kWeekCreature), monthType(rg::kMonthType),
        monthCreature(rg::kMonthCreature);
    e2etest::RumourFrame frame;
    uint8_t* g = s.ls->g;
    const int kSeeds = test::Full() ? 5 : 2;

    NewMapGame game;
    int bad = 0, cases = 0, weeks = 0, months = 0, rumourFrames = 0, fortToggles = 0;
    bool kindDone[4] = {};
    std::map<int, int> weekTypes, monthTypes;
    std::vector<std::string> used;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size() && bad < 10; ++mi) {
        if (kindDone[0] && kindDone[1] && kindDone[2] && kindDone[3]) break;
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const int32_t size = HeaderSize(gz.Data());
        const bool large = size >= 108;
        if (size <= 0 || (kindDone[large * 2] && kindDone[large * 2 + 1])) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(true).empty()) continue;
        int neutral = 0;
        for (const TownState& t : game.towns) neutral += t.owner < 0;
        const int kind = large * 2 + (neutral > 0);
        if (kindDone[kind]) continue;
        kindDone[kind] = true;
        used.push_back(name + (large ? " (large, " : " (small, ") + std::to_string(neutral) + " neutral towns)");

        run.ctx.categoryStat = h3::play::CategoryStatCall(game, s.tables);
        h3::adv::WeekContext wc;
        wc.game = &run.ctx;
        int ourDraws = 0;
        wc.completeDraw = [&ourDraws] { ++ourDraws; };
        std::mt19937 r(uint32_t(mi * 7919 + 3));
        std::string where;
        for (int month = 1; month <= 12 && where.empty(); ++month)
            for (int week = 1; week <= 4 && where.empty(); ++week)
                for (int seedIndex = 0; seedIndex < kSeeds && where.empty(); ++seedIndex) {
                    ++cases;
                    const std::string at = "month " + std::to_string(month) + " week " + std::to_string(week) +
                                           " seed " + std::to_string(seedIndex) + ": ";
                    // Neutral towns fortified or open.
                    for (size_t i = 0; i < game.towns.size(); ++i) {
                        TownState& t = game.towns[i];
                        if (t.owner >= 0 || r() % 2) continue;
                        for (int b : {7, 8, 9})
                            if (r() % 3 == 0) {
                                t.built ^= h3::game::BuildingBit(b);
                                ++fortToggles;
                            }
                        nmtest::WriteTown(g, i, t);
                    }
                    game.date.day = 1;
                    game.date.week = uint16_t(week);
                    game.date.month = uint16_t(month);
                    std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
                    WriteWeekGlobals(game);
                    const uint32_t seed = uint32_t(r());
                    ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                    game.rng.Seed(seed);
                    bool imageRan = false, imageOk = true;
                    auto runImageWeek = [&] {
                        if (imageRan) return;
                        imageRan = true;
                        frame.Reset();
                        imageOk = Guarded([&] { ref::CallThis<void>(rg::kPerWeek, static_cast<void*>(g)); });
                    };
                    run.ctx.uninitializedStats = [&]() -> std::optional<std::array<int32_t, kPlayerCount>> {
                        runImageWeek();
                        std::optional<std::array<int32_t, kPlayerCount>> v = frame.Values();
                        if (v) ++rumourFrames;
                        return v;
                    };
                    const int ours = h3::adv::PerWeek(game, wc);
                    run.ctx.uninitializedStats = nullptr;
                    runImageWeek();
                    if (ours != 0) {
                        where = at + "perWeek not reproduced at " + (wc.failedStep ? wc.failedStep : "?");
                        break;
                    }
                    if (!imageOk) {
                        where = at + "perWeek faulted in the image";
                        break;
                    }
                    ++weeks;
                    ++weekTypes[game.weekType];
                    std::string d = run.Compare(false);
                    if (d.empty()) d = CompareWeekGlobals(game);
                    if (d.empty() && !rngtrace::SameRng(h3mtest::o::kRand, game.rng)) d = "RNG (" + rngtrace::LastReport() + ")";
                    if (!d.empty()) {
                        where = at + "perWeek: " + d;
                        break;
                    }
                    if (game.date.week <= 4) continue;
                    // As perDay does past the 4th week: week 1 and the month's events.
                    game.date.week = 1;
                    std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
                    const int drawsBefore = g_imageDraws;
                    ourDraws = 0;
                    if (h3::adv::PerMonth(game, wc) != 0) {
                        where = at + "perMonth not reproduced at " + (wc.failedStep ? wc.failedStep : "?");
                        break;
                    }
                    if (!Guarded([&] { ref::CallThis<void>(rg::kPerMonth, static_cast<void*>(g)); })) {
                        where = at + "perMonth faulted in the image";
                        break;
                    }
                    ++months;
                    ++monthTypes[game.monthType];
                    d = run.Compare(false);
                    if (d.empty()) d = CompareWeekGlobals(game);
                    if (d.empty() && (g_imageDraws - drawsBefore != 1 || ourDraws != 1)) d = "completeDraw (host effect)";
                    if (d.empty() && !rngtrace::SameRng(h3mtest::o::kRand, game.rng)) d = "RNG (" + rngtrace::LastReport() + ")";
                    if (!d.empty()) where = at + "perMonth: " + d;
                }
        if (!where.empty()) fail(name + ": " + where);
    }
    for (const std::string& u : used) std::printf("  map %s\n", u.c_str());
    std::printf("  %d cases: %d weeks (types:", cases, weeks);
    for (const auto& e : weekTypes) std::printf(" %d:%d", e.first, e.second);
    std::printf("), %d months (types:", months);
    for (const auto& e : monthTypes) std::printf(" %d:%d", e.first, e.second);
    std::printf("); %d fort toggles on neutral towns, %d special rumours sorted the image's frame\n", fortToggles,
                rumourFrames);
    CHECK(used.size() >= 3);
    CHECK(weeks > 0 && months > 0);
    CHECK_EQ(bad, 0);
}

namespace {
namespace cal {
constexpr uint32_t kMapKind = 0x1f698, kTutorial = 0x1f69d;  // game +: i32, u8
// The C runtime's rand() from a seed, as h3::Random without its observer (the seed search must not touch the trace).
struct Lcg {
    uint32_t state;
    int Next() {
        state = state * 214013u + 2531011u;
        return int((state >> 16) & 0x7fff);
    }
    int Range(int lo, int hi) { return hi == lo ? hi : hi < lo ? lo : Next() % (hi - lo + 1) + lo; }
};
// perWeek's week creature from a seed (new_week.cpp PerWeek's first draws: Range(0, 14), the roll Range(1, 4), then
// rand() % the eligible count); -1 when the roll is not 1.
int32_t WeekCreatureOf(uint32_t seed, const std::vector<h3::game::CreatureInfo>& cr, bool roe) {
    Lcg l{seed};
    l.Range(0, 14);
    if (l.Range(1, 4) != 1) return -1;
    const int32_t last = roe ? 117 : 144;
    auto skipped = [&](int32_t i) { return roe && i >= 112 && i <= 115; };
    int32_t count = 0;
    for (int32_t i = last; i >= 0; --i)
        if (!skipped(i) && cr[size_t(i)].town != -1 && cr[size_t(i)].level >= 0) ++count;
    if (count == 0) return -1;
    int32_t k = l.Next() % count;
    for (int32_t i = last; i >= 0; --i) {
        if (skipped(i) || cr[size_t(i)].town == -1 || cr[size_t(i)].level < 0) continue;
        if (roe && cr[size_t(i)].town == 8) continue;
        if (k-- <= 0) return i;
    }
    return -1;
}
// perMonth's kind from a seed: 0..9 the ordinary month's creature roll (type 0), 10 + i the month of
// kMonthCreatures[i] (type 1), 30 the plague (type 2) - without the tutorial and the imp's week.
int32_t MonthKindOf(uint32_t seed) {
    Lcg l{seed};
    const int r = l.Range(1, 10);
    if (r <= 5) return l.Range(0, 9);
    if (r <= 9) return 10 + l.Range(0, 11);
    return 30;
}
uint32_t FindSeed(uint32_t from, const std::function<bool(uint32_t)>& want) {
    for (uint32_t s = from; s < from + 4000000u; ++s)
        if (want(s)) return s;
    return 0;
}
}  // namespace cal
}  // namespace

// GF-GAME-08: the calendar with its rolls forced. On user maps after newMap (the sample: a small map with neutral
// towns; H3_FULL: four maps - small / large, with / without neutral towns) both sides run game::perWeek with the week's
// roll set by a seed found for it (the C runtime's generator is known): every creature as the week's creature (those
// the map kind allows: RoE without Conflux and 112..115; the sample every 8th), also on week 4 (no creature) and
// with an Inferno grail town (the imp's week); then game::perMonth with the month's roll set the same way: every
// ordinary month's creature roll 0..9, each of the 12 month creatures, the plague; the tutorial flag on and off and
// the map kind RoE / AB / SoD by turns. The whole state, the week / month globals and the RNG compared after each.
TEST(Diff_CalendarSweep) {
    const std::string gameDir = test::OriginalDir();
    std::vector<std::filesystem::path> maps;
    {
        std::error_code ec;
        for (auto it = std::filesystem::recursive_directory_iterator(gameDir + "/Maps", ec);
             !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
            if (it->is_regular_file() && _stricmp(it->path().extension().string().c_str(), ".h3m") == 0)
                maps.push_back(it->path());
    }
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    nmtest::CallPatch drawPatch(rg::kPerMonth, rg::kCompleteDraw, 0x300, 0x378, reinterpret_cast<const void*>(&NoDraw));
    if (!session.Ok() || !drawPatch.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    nmtest::Saved<int32_t> weekType(rg::kWeekType), weekCreature(rg::kWeekCreature), monthType(rg::kMonthType),
        monthCreature(rg::kMonthCreature);
    e2etest::RumourFrame frame;
    uint8_t* g = s.ls->g;
    const bool full = test::Full();
    const size_t every = full ? 1 : 8;
    NewMapGame game;
    int bad = 0, weeks = 0, months = 0, notFound = 0, mapsUsed = 0;
    std::map<int32_t, int> weekCreatures, monthKinds;
    int imps = 0, tutorials = 0, fourth = 0;
    bool kindDone[4] = {};
    const int wantKinds = full ? 4 : 1;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size() && bad < 10 && mapsUsed < wantKinds; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const int32_t size = HeaderSize(gz.Data());
        const bool large = size >= 108;
        if (size <= 0 || (kindDone[large * 2] && kindDone[large * 2 + 1])) continue;
        if (!full && large) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(true).empty()) continue;
        int neutral = 0;
        for (const TownState& t : game.towns) neutral += t.owner < 0;
        const int kind = large * 2 + (neutral > 0);
        if (kindDone[kind] || (!full && neutral == 0)) continue;
        kindDone[kind] = true;
        ++mapsUsed;
        std::printf("  map %s (%s, %d neutral towns)\n", name.c_str(), large ? "large" : "small", neutral);
        run.ctx.categoryStat = h3::play::CategoryStatCall(game, s.tables);
        h3::adv::WeekContext wc;
        wc.game = &run.ctx;
        wc.completeDraw = [] {};
        const std::vector<h3::game::CreatureInfo>& cr = *s.tables.creatures;
        uint32_t seedFrom = uint32_t(mi * 100003u + 1);
        std::string where;
        // One step of both sides from `seed`: perWeek (month false) or perMonth.
        auto step = [&](bool month, uint32_t seed, const std::string& at) {
            ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
            game.rng.Seed(seed);
            bool imageRan = false, imageOk = true;
            auto runImage = [&] {
                if (imageRan) return;
                imageRan = true;
                frame.Reset();
                imageOk = Guarded([&] { ref::CallThis<void>(month ? rg::kPerMonth : rg::kPerWeek, static_cast<void*>(g)); });
            };
            run.ctx.uninitializedStats = [&]() -> std::optional<std::array<int32_t, kPlayerCount>> {
                runImage();
                return frame.Values();
            };
            const int ours = month ? h3::adv::PerMonth(game, wc) : h3::adv::PerWeek(game, wc);
            run.ctx.uninitializedStats = nullptr;
            runImage();
            if (ours != 0) return at + (month ? "perMonth" : "perWeek") + " not reproduced at " + (wc.failedStep ? wc.failedStep : "?");
            if (!imageOk) return at + "the image faulted";
            std::string d = run.Compare(false);
            if (d.empty()) d = CompareWeekGlobals(game);
            if (d.empty() && !rngtrace::SameRng(h3mtest::o::kRand, game.rng)) d = "RNG (" + rngtrace::LastReport() + ")";
            return d.empty() ? std::string() : at + d;
        };
        auto setCalendar = [&](int week, int mapKind, bool tutorial) {
            game.date.day = 1;
            game.date.week = uint16_t(week);
            std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
            game.mapKind = mapKind;
            nmtest::Put32(g + cal::kMapKind, uint32_t(mapKind));
            game.tutorial = tutorial;
            g[cal::kTutorial] = uint8_t(tutorial);
            WriteWeekGlobals(game);
        };
        // The weeks: every creature the kind allows as the week's creature, by turns RoE / AB / SoD.
        size_t ci = 0;
        for (int mapKind : {0, 1, 2})
            for (int32_t target = 0; target < 145 && where.empty(); ++target) {
                const bool roe = mapKind == 0;
                if (target > (roe ? 117 : 144) || (roe && target >= 112 && target <= 115)) continue;
                if (cr[size_t(target)].town == -1 || cr[size_t(target)].level < 0 || (roe && cr[size_t(target)].town == 8))
                    continue;
                if (ci++ % every != mi % every) continue;
                const uint32_t seed = cal::FindSeed(seedFrom, [&](uint32_t x) { return cal::WeekCreatureOf(x, cr, roe) == target; });
                if (!seed) {
                    ++notFound;
                    continue;
                }
                seedFrom = seed + 1;
                const bool tutorial = ci % 5 == 0;
                int week = 1 + int(ci % 3);
                // The tutorial's first two weeks give every living player heroes of fixed classes (week 1: class 1
                // in both slots, week 2: classes 6 and 7); with too few free heroes of them (a large map with many
                // players) the image takes "hero 156", the fields after the heroes, which ours refuses
                // (newmap_recruits.cpp). Such a week moves to week 3; the small maps cover the tutorial days.
                if (tutorial && week <= 2) {
                    int living = 0, free1 = 0, free6 = 0, free7 = 0;
                    for (int p = 0; p < kPlayerCount; ++p) living += !game.isDead[size_t(p)];
                    for (size_t i = 0; i < size_t(h3::game::kHeroCount); ++i) {
                        bool inTavern = false;
                        for (int p = 0; p < kPlayerCount; ++p)
                            for (int32_t id : game.players[size_t(p)].tavernHeroes) inTavern = inTavern || id == int32_t(i);
                        if (game.map.scenario.heroOwner[i] != h3::map::kHeroOwnerNone && !inTavern) continue;
                        const int32_t c = game.heroes[i].heroClass;
                        free1 += c == 1, free6 += c == 6, free7 += c == 7;
                    }
                    if (free1 < 2 * living || free6 < living || free7 < living) week = 3;
                }
                setCalendar(week, mapKind, tutorial);
                where = step(false, seed, "week of creature " + std::to_string(target) + " kind " + std::to_string(mapKind) + ": ");
                if (!where.empty()) break;
                ++weeks;
                tutorials += tutorial;
                ++weekCreatures[game.weekType == 2 ? -2 : game.weekCreature];
                imps += game.weekType == 2;
            }
        // Week 4 (no creature).
        for (int k = 0; k < 2 && where.empty(); ++k) {
            setCalendar(4, 2 * k, k == 1);
            where = step(false, seedFrom + uint32_t(k), "week 4: ");
            ++fourth;
        }
        // The months: each kind of roll; the tutorial (forces an ordinary month) and the map kinds by turns.
        for (int32_t want = 0; want <= 30 && where.empty(); ++want) {
            if (want > 21 && want < 30) continue;
            for (int tutorial = 0; tutorial < 2 && where.empty(); ++tutorial) {
                if (tutorial && want % 3) continue;
                const uint32_t seed = cal::FindSeed(seedFrom, [&](uint32_t x) { return cal::MonthKindOf(x) == want; });
                if (!seed) {
                    ++notFound;
                    continue;
                }
                seedFrom = seed + 1;
                game.weekType = 0;  // (the imp's week forces the month; met through the grail towns' weeks above)
                setCalendar(1, int(want % 3), tutorial != 0);
                where = step(true, seed, "month roll " + std::to_string(want) + (tutorial ? " tutorial" : "") + ": ");
                if (!where.empty()) break;
                ++months;
                ++monthKinds[game.monthType * 100 + game.monthCreature];
            }
        }
        if (!where.empty()) fail(name + ": " + where);
    }
    std::printf("  %d maps, %d forced weeks (%zu creatures as the week's, %d imp weeks, %d with the tutorial flag), %d "
                "fourth weeks, %d forced months (%zu kinds), %d rolls without a seed\n",
                mapsUsed, weeks, weekCreatures.size(), imps, tutorials, fourth, months, monthKinds.size(), notFound);
    CHECK(mapsUsed > 0);
    CHECK(weeks > 0 && months > 0);
    CHECK_EQ(bad, 0);
}

namespace {
constexpr ref::Addr kSetWeeklyRecruits = {0x4c8110, 0x4c8210};  // thiscall game::setWeeklyRecruits(player)
constexpr uint32_t kHeroOwnerA = 0x4df18, kHiredByA = 0x4dfb4;  // game +: u8[156], i32[156]
}  // namespace

// RNG-G8: game::setWeeklyRecruits (getNewHeroId's two draws per slot, setRandomHeroArmies GOG 0x4c9730's draws) on
// user maps after newMap. Cases: hero class 0..17 x 0/25/50/75/100 % of the class's free heroes taken away x how
// (hired by a player / banned by the map 0x40 / not hirable by the player: heroMayBeHiredBy's bit) x which tavern slot
// was just hired (the hero hired, the slot emptied: the first, the second, both) = 810, every 3rd unless H3_FULL; the
// player cycles through 0..7 (its own town type for getNewHeroId's native class). The whole game state and the RNG
// trace compared after each. (The new week's recruits for every living player are Diff_RngWeekMonth's; the pool's
// randomizeHeroPool, inlined in newMap, is Diff_NewMap_UserMaps'.)
TEST(Diff_RngTavernPool) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    uint8_t* g = s.ls->g;
    constexpr int kGrid = 18 * 5 * 3 * 3;
    const int step = test::Full() ? 1 : 3;
    NewMapGame game;
    int bad = 0, maps0 = 0, calls = 0, filled = 0, none = 0, taken = 0, crashAlike = 0, tutorialNoHero = 0;
    int next = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size() && next < kGrid && bad < 10; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(true).empty()) continue;
        ++maps0;
        std::mt19937 r(uint32_t(mi * 3301 + 7));
        ScenarioState& sc = game.map.scenario;
        std::string where;
        for (int op = 0; op < 30 && next < kGrid && where.empty(); ++op) {
            const int c = next;
            next += step;
            const int cls = c % 18, quarter = c / 18 % 5, how = c / 90 % 3, slots = c / 270 % 3;
            const int32_t player = int32_t((c / 18 + c) % 8);
            // The class's free heroes, a quarter at a time taken away.
            std::vector<int> freeIds;
            for (int i = 0; i < h3::game::kHeroCount; ++i)
                if (sc.heroOwner[size_t(i)] == kHeroOwnerNone && game.heroes[size_t(i)].heroClass == cls) freeIds.push_back(i);
            std::shuffle(freeIds.begin(), freeIds.end(), r);
            const size_t away = freeIds.size() * size_t(quarter) / 4;
            for (size_t k = 0; k < away; ++k) {
                const size_t i = size_t(freeIds[k]);
                if (how == 0) sc.heroOwner[i] = uint8_t(r() % 8);
                else if (how == 1) sc.heroOwner[i] = kHeroOwnerUnavailable;
                else sc.heroMayBeHiredBy[i] &= ~(int32_t(1) << player);
                ++taken;
            }
            // The hired slot(s): the hero goes to the player, the slot is emptied.
            std::array<int32_t, 2>& tavern = game.players[size_t(player)].tavernHeroes;
            for (int k = 0; k < 2; ++k) {
                if (!(slots == 2 || slots == k)) continue;
                const int32_t id = tavern[size_t(k)];
                if (id >= 0 && id < h3::game::kHeroCount) sc.heroOwner[size_t(id)] = uint8_t(player);
                tavern[size_t(k)] = -1;
            }
            // Into the image.
            for (int i = 0; i < h3::game::kHeroCount; ++i) {
                g[kHeroOwnerA + size_t(i)] = sc.heroOwner[size_t(i)];
                nmtest::Put32(g + kHiredByA + 4 * size_t(i), uint32_t(sc.heroMayBeHiredBy[size_t(i)]));
            }
            for (int k = 0; k < 2; ++k)
                nmtest::Put32(nmtest::PlayerAt(g, player) + 0x28 + 4 * k, uint32_t(tavern[size_t(k)]));

            const h3::game::HeroWorld hw = h3::map::HeroWorldOf(game, false);
            h3::map::RecruitWorld rw;
            rw.townType = game.start.townType;
            for (int p = 0; p < kPlayerCount; ++p) rw.recruits[size_t(p)] = game.players[size_t(p)].tavernHeroes;
            rw.resourceMode = run.ctx.load.map.objects.objects.resourceMode;
            rw.tutorial = game.tutorial;
            rw.day = game.date.week;
            // The tutorial in its first two weeks takes the first free hero of a fixed class (getNewHero); with none
            // left it gives 156, a "hero" made of the game object's fields past the heroes whose knowledge is a byte of a
            // heap pointer (see newmap_recruits.cpp): not reproducible, counted and left out.
            if (rw.tutorial && rw.day <= 2) {
                bool missing = false;
                for (int k = 0; k < 2; ++k) {
                    if (tavern[size_t(k)] >= 0) continue;
                    const int want = rw.day == 1 ? 1 : (k == 0 ? 6 : 7);
                    bool any = false;
                    for (int i = 0; i < h3::game::kHeroCount && !any; ++i)
                        any = game.heroes[size_t(i)].heroClass == want && sc.heroOwner[size_t(i)] == kHeroOwnerNone;
                    missing = missing || !any;
                }
                if (missing) {
                    ++tutorialNoHero;
                    continue;
                }
            }
            const uint32_t seed = uint32_t(r());
            ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
            game.rng.Seed(seed);
            const std::array<int32_t, 2> before = tavern;
            const int ours = h3::map::SetWeeklyRecruits(player, game.heroes, sc, rw, s.tables, hw, game.rng);
            for (int p = 0; p < kPlayerCount; ++p) game.players[size_t(p)].tavernHeroes = rw.recruits[size_t(p)];
            const std::string at = name + ": case " + std::to_string(c) + " (class " + std::to_string(cls) + ", " +
                                   std::to_string(quarter * 25) + "% taken by " + std::to_string(how) + ", slots " +
                                   std::to_string(slots) + ", player " + std::to_string(player) + ")";
            if (ours != 0) {
                std::string why = " (town type " + std::to_string(rw.townType[size_t(player)]) + ", tutorial " +
                                  std::to_string(int(rw.tutorial)) + ", slots " + std::to_string(rw.recruits[size_t(player)][0]) +
                                  "/" + std::to_string(rw.recruits[size_t(player)][1]) + ")";
                const uint32_t fault = throwcatch::CallGuarded(
                    [&] { ref::CallThis<void>(kSetWeeklyRecruits, static_cast<void*>(g), player); });
                if (fault != 0) {
                    ++crashAlike;
                    std::printf("  %s: ours refused%s, the image faulted (%08x)\n", at.c_str(), why.c_str(), fault);
                    break;
                }
                where = at + ": setWeeklyRecruits not reproduced" + why;
                break;
            }
            if (!Guarded([&] { ref::CallThis<void>(kSetWeeklyRecruits, static_cast<void*>(g), player); })) {
                where = at + ": faulted in the image";
                break;
            }
            ++calls;
            for (int k = 0; k < 2; ++k)
                if (before[size_t(k)] < 0) (tavern[size_t(k)] >= 0 ? filled : none)++;
            const std::string d = run.Compare(false);  // the whole game and the RNG trace
            if (!d.empty()) where = at + ": " + d;
        }
        if (!where.empty()) fail(where);
    }
    std::printf("  %d maps, %d setWeeklyRecruits calls of %d grid cases: %d slots filled, %d left empty; %d heroes "
                "taken away; %d crash cases (ours refused, the image faulted); %d tutorial cases without a free hero of the "
                "fixed class (hero 156, left out)\n",
                maps0, calls, (kGrid + step - 1) / step, filled, none, taken, crashAlike, tutorialNoHero);
    CHECK(next >= kGrid);
    CHECK(filled > 0 && none > 0);
    CHECK_EQ(bad, 0);
}
