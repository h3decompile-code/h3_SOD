// HD stand diff tests of SoD_SP's growth options on game::perWeek and game::perMonth (h3/adv/new_week.*): on the test
// maps game::newMap runs on both sides (newmap_stand.h) with the image as the original (hd::OriginalWith) and ours
// without the mod; where both hold the same game, rounds of perWeek (from a random week) and perMonth follow with
// SoD_SP's injections in these two functions in place (the Range hooks 0x4c848e and 0x4c8c1e, the monster growth
// 0x4c8872) and SoD_SP's DisablePlague, DisableDoubleGrowth and DisableWeeklyGrowth bytes and h3::mod's options set
// alike at random per round, single player or hot seat (game::isMultiplayer); ours with SoD_SP loaded. The image's
// perMonth calls advManager::completeDraw through a no-op thunk.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#include "difftest/newmap_stand.h"
#include "h3/adv/new_week.h"
#include "h3/mod/options.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using h3mtest::At;

namespace {

constexpr ref::Addr kPerWeek = {0x4c8440, 0x4c8540};       // thiscall game::perWeek()
constexpr ref::Addr kPerMonth = {0x4c8c00, 0x4c8d00};      // thiscall game::perMonth()
constexpr ref::Addr kCompleteDraw = {0x40f7d0, 0x40f8d0};  // thiscall advManager::completeDraw(bool)
constexpr ref::Addr kWeekType = {0x6977a0, 0x6967c0};
constexpr ref::Addr kWeekCreature = {0x69844c, 0x69746c};
constexpr ref::Addr kMonthType = {0x698884, 0x6978a4};
constexpr ref::Addr kMonthCreature = {0x697798, 0x6967b8};

void __fastcall NoDraw(void*, void*, int) {}

// SoD_SP's injections in perWeek and perMonth.
const std::vector<uint32_t> kGrowthHooks = {0x4c848e, 0x4c8872, 0x4c8c1e};

bool GuardedThis(ref::Addr fn, void* g) {
    __try {
        ref::CallThis<void>(fn, g);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void WriteWeekGlobals(const NewMapGame& game) {
    *At<int32_t>(kWeekType) = game.weekType;
    *At<int32_t>(kWeekCreature) = game.weekCreature;
    *At<int32_t>(kMonthType) = game.monthType;
    *At<int32_t>(kMonthCreature) = game.monthCreature;
}

std::string CompareWeekGlobals(const NewMapGame& game) {
    if (*At<int32_t>(kWeekType) != game.weekType || *At<int32_t>(kWeekCreature) != game.weekCreature)
        return "week " + std::to_string(*At<int32_t>(kWeekType)) + "/" + std::to_string(*At<int32_t>(kWeekCreature)) +
               " ours " + std::to_string(game.weekType) + "/" + std::to_string(game.weekCreature);
    if (*At<int32_t>(kMonthType) != game.monthType || *At<int32_t>(kMonthCreature) != game.monthCreature)
        return "month " + std::to_string(*At<int32_t>(kMonthType)) + "/" + std::to_string(*At<int32_t>(kMonthCreature)) +
               " ours " + std::to_string(game.monthType) + "/" + std::to_string(game.monthCreature);
    return {};
}

}  // namespace

TEST(HdSodSp_Growth_PerWeekPerMonth) {
    hdopt::SodSpRun sodsp;
    if (!sodsp.Ok()) SKIP("SoD_SP.dll not loaded");
    hd::OriginalWith original;
    struct IgnoreDefRefs {
        IgnoreDefRefs() { nmtest::g_ignoreDefRefs = true; }
        ~IgnoreDefRefs() { nmtest::g_ignoreDefRefs = false; }
    } ignoreDefRefs;
    CHECK_EQ(hd::UseOriginal(kGrowthHooks), int(kGrowthHooks.size()));  // the hooks are in the stand
    hd::UseOriginal();
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    nmtest::CallPatch drawPatch(kPerMonth, kCompleteDraw, 0x300, 0x378, reinterpret_cast<const void*>(&NoDraw));
    if (!session.Ok() || !drawPatch.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    nmtest::Saved<int32_t> weekType(kWeekType), weekCreature(kWeekCreature), monthType(kMonthType),
        monthCreature(kMonthCreature);
    uint8_t* g = s.ls->g;

    NewMapGame game;
    int bad = 0, maps0 = 0, weeks = 0, months = 0, changedWeeks = 0, changedMonths = 0, hotSeat = 0;
    std::map<std::string, int> skipped;
    std::map<int, int> weekTypes, monthTypes;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    const size_t step = test::Full() ? 1 : 4;
    for (size_t mi = 0; mi < maps.size(); mi += step) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        {
            hdopt::SodSpState plain;
            plain.loaded = false;
            sodsp.Set(plain);
        }
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        const nmtest::MapRun::Status st = run.Run();
        if (st != nmtest::MapRun::kRan) {
            ++skipped[st == nmtest::MapRun::kNotLoaded ? "not loaded"
                      : st == nmtest::MapRun::kFaulted ? "newMap faulted in the image"
                                                       : std::string("newMap not reproduced at ") +
                                                             (run.ctx.failedStep ? run.ctx.failedStep : "?")];
            continue;
        }
        if (const std::string d = run.Compare(true); !d.empty()) {
            ++skipped["newMap differs"];
            if (skipped["newMap differs"] <= 3) std::printf("    %s: newMap differs: %s\n", name.c_str(), d.c_str());
            continue;
        }
        ++maps0;
        std::mt19937 r(uint32_t(mi * 977 + 5));
        run.ctx.categoryStat = [](int32_t category, int32_t player) -> std::optional<int32_t> {
            int32_t values[8] = {};
            int8_t order[8] = {};
            ref::CallFast<void>(nmtest::nm::kCategoryStats, category, static_cast<void*>(values), static_cast<void*>(order));
            return values[player];
        };
        h3::adv::WeekContext wc;
        wc.game = &run.ctx;
        wc.completeDraw = [] {};
        std::string where;
        for (int round = 0; round < 4 && where.empty(); ++round) {
            hdopt::SodSpState o;
            o.disablePlague = r() % 2 != 0;
            o.disableDoubleGrowth = r() % 2 != 0;
            o.disableWeeklyGrowth = r() % 2 != 0;
            o.hotSeat = r() % 4 == 0;
            sodsp.Set(o);
            hotSeat += o.hotSeat;
            game.date.day = 1;
            game.date.week = uint16_t(round == 0 ? 1 + r() % 3 : 1 + r() % 4);
            game.date.month = uint16_t(1 + r() % 5);
            std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
            WriteWeekGlobals(game);
            // The same week and month with the options off on a copy of ours: whether they changed anything.
            const uint32_t seed = uint32_t(r());
            bool weekOk = false;
            for (int attempt = 0; attempt < 4 && !weekOk; ++attempt) {
                const NewMapGame saved = game;
                const uint32_t sd = seed + uint32_t(attempt) * 7919u;
                {
                    NewMapGame plain = game;
                    sodsp.SetOurs({});
                    plain.rng.Seed(sd);
                    const bool plainOk = h3::adv::PerWeek(plain, wc) == 0;
                    sodsp.SetOurs(o);
                    game.rng.Seed(sd);
                    weekOk = h3::adv::PerWeek(game, wc) == 0;
                    if (weekOk && plainOk && plain.weekType != game.weekType) ++changedWeeks;
                }
                if (weekOk) {
                    ref::CallCdecl<void>(h3mtest::o::kSrand, sd);
                    break;
                }
                const std::string stepName = wc.failedStep ? wc.failedStep : "?";
                ++skipped["perWeek not reproduced at " + stepName];
                if (stepName != "rumour") break;
                game = saved;
            }
            if (!weekOk) {
                where = "-";
                break;
            }
            hd::UseOriginal(kGrowthHooks);
            const bool weekRan = GuardedThis(kPerWeek, g);
            hd::UseOriginal();
            if (!weekRan) {
                where = "perWeek faulted in the image";
                break;
            }
            ++weeks;
            ++weekTypes[game.weekType];
            std::string d = run.Compare(false);
            if (const std::string wg = CompareWeekGlobals(game); !wg.empty()) d += (d.empty() ? "" : "; ") + wg;
            if (!d.empty()) {
                where = "perWeek (" + o.Describe() + "): " + d;
                break;
            }
            if (game.date.week <= 4) continue;
            game.date.week = 1;
            std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
            {
                // The copy's new monsters must not reach the library the real run uses.
                const ObjectLibrary library = *run.ctx.load.map.library;
                NewMapGame plain = game;
                sodsp.SetOurs({});
                if (h3::adv::PerMonth(plain, wc) != 0) plain.monthType = -1;
                *run.ctx.load.map.library = library;
                sodsp.SetOurs(o);
                if (h3::adv::PerMonth(game, wc) != 0) {
                    ++skipped[std::string("perMonth not reproduced at ") + (wc.failedStep ? wc.failedStep : "?")];
                    where = "-";
                    break;
                }
                if (plain.monthType != game.monthType) ++changedMonths;
            }
            hd::UseOriginal(kGrowthHooks);
            const bool monthRan = GuardedThis(kPerMonth, g);
            hd::UseOriginal();
            if (!monthRan) {
                where = "perMonth faulted in the image";
                break;
            }
            ++months;
            ++monthTypes[game.monthType];
            d = run.Compare(false);
            if (const std::string mg = CompareWeekGlobals(game); !mg.empty()) d += (d.empty() ? "" : "; ") + mg;
            if (!d.empty()) where = "perMonth (" + o.Describe() + "): " + d;
        }
        sodsp.Set({});
        if (!where.empty() && where != "-") fail(name + ": " + where);
    }
    std::printf("  %d maps after newMap; %d weeks (types:", maps0, weeks);
    for (const auto& e : weekTypes) std::printf(" %d:%d", e.first, e.second);
    std::printf("), %d months (types:", months);
    for (const auto& e : monthTypes) std::printf(" %d:%d", e.first, e.second);
    std::printf("); %d rounds in hot seat; the options changed %d weeks and %d months\n", hotSeat, changedWeeks,
                changedMonths);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK_EQ(bad, 0);
    CHECK(maps0 > 0);
    CHECK(changedMonths > 0);
}



// SoD_SP's Hireable through hero::placeInMap (LoHook 0x4d7bf0): game::newMap places the map's and the towns' heroes
// with it. The image runs as the original but this injection and SoD_SP's other fixes without an option (the movement
// records of hero::initialize among them), ours with SoD_SP loaded; Hireable and the game mode (single player, hot
// seat) at random per map. heroMayBeHiredBy (game+0x4dfb4) is compared besides newMap's state.
TEST(HdSodSp_Hireable_NewMapPlaceHero) {
    hdopt::SodSpRun sodsp;
    if (!sodsp.Ok()) SKIP("SoD_SP.dll not loaded");
    const std::vector<uint32_t>& hooks = hdopt::LoadedInjections();
    hd::OriginalWith original(hooks);
    CHECK_EQ(original.Found(), int(hooks.size()));
    struct IgnoreDefRefs {
        IgnoreDefRefs() { nmtest::g_ignoreDefRefs = true; }
        ~IgnoreDefRefs() { nmtest::g_ignoreDefRefs = false; }
    } ignoreDefRefs;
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
    int bad = 0, compared = 0, changed = 0;
    std::map<std::string, int> skipped;
    std::map<std::string, int> states;
    std::mt19937 r(0x41AB);
    const size_t step = test::Full() ? 1 : 4;
    for (size_t mi = 0; mi < maps.size(); mi += step) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        hdopt::SodSpState o;
        o.hireable = r() % 2 != 0;
        o.hotSeat = r() % 3 == 0;
        sodsp.Set(o);
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        const nmtest::MapRun::Status st = run.Run();
        if (st != nmtest::MapRun::kRan) {
            ++skipped[st == nmtest::MapRun::kNotLoaded ? "not loaded"
                      : st == nmtest::MapRun::kFaulted ? "newMap faulted in the image"
                                                       : std::string("newMap not reproduced at ") +
                                                             (run.ctx.failedStep ? run.ctx.failedStep : "?")];
            continue;
        }
        std::string d = run.Compare(true);
        const auto& hired = game.map.scenario.heroMayBeHiredBy;
        if (std::memcmp(g + 0x4dfb4, hired.data(), 4 * hired.size()) != 0)
            d += std::string(d.empty() ? "" : "; ") + "heroMayBeHiredBy";
        ++compared;
        ++states[o.Describe()];
        if (!d.empty()) {
            if (bad++ < 10) test::Fail(__FILE__, __LINE__, name + " (" + o.Describe() + "): " + d);
            continue;
        }
        // The maps with heroes placed where SoD_SP leaves the bits unset (the original would set them).
        bool anyHero = false;
        for (const auto& p : game.players) anyHero |= p.heroCount > 0;
        changed += anyHero && !h3::mod::MarkHeroHired();
    }
    std::printf("  %d maps compared (option states:", compared);
    for (const auto& e : states) std::printf(" %s %d,", e.first.c_str(), e.second);
    std::printf(") %d of them with heroes placed where the bit is not set\n", changed);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK_EQ(bad, 0);
    CHECK(changed > 0);
}
