// Diff tests of the new week and the new month (h3/adv/new_week.*): on every user map game::newMap runs on both sides
// (newmap_stand.h) and, when both hold the same game, a few rounds follow on that state:
//  - synthetic changes on both sides (towns: forts, castles, the grail, the summoning portal, hordes, dwellings and
//    their upgrades, dwelling bonuses, recruits, garrisons; heroes: the Statue of Legion and its pieces; the dwellings'
//    owners), written into the image from ours;
//  - town::getGrowthRate of every town and level, town::setSummoningGenerator and game::giveTroopsToNeutralTown on
//    random towns (also owned ones with full armies), each compared with the image's own call;
//  - game::perWeek from a random week (and the 4th, which allows no week of a creature), then — as game::perDay does
//    when the week passes 4 — week := 1 and game::perMonth; after each everything is compared: the towns, dwellings,
//    heroes, cells, templates and objects (new monsters), the players, the rumour, the merchant, the date, the week and
//    month globals and the RNG. The image's perMonth calls advManager::completeDraw through a no-op thunk.
// The rounds seed both RNGs differently, so every week type (the imp's through the synthetic Inferno grails) and month
// type is met; the counts are printed. A map whose newMap differs is counted and left (Diff_NewMap_UserMaps reports
// it).
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ui_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/throw_catch.h"
#include "difftest/rng_trace.h"
#include "h3/res/exe_image.h"
#include "h3/game/town_past.h"
#include "h3/adv/economy.h"
#include "h3/adv/new_week.h"
#include "h3/adv/pathfinder.h"
#include "h3/game/town_data.h"
#include "h3/res/gzip.h"
#include "test.h"
#ifdef H3_HD_STAND
#include "difftest/hd_options.h"
#endif

using namespace h3::map;
using h3::game::HeroState;
using h3::game::TownState;
using h3mtest::At;
using h3mtest::I32At;
using h3mtest::Ptr;
using h3mtest::U32At;
using nmtest::Eng;

namespace {

namespace nw {
constexpr ref::Addr kPerWeek = {0x4c8440, 0x4c8540};           // thiscall game::perWeek()
constexpr ref::Addr kPerMonth = {0x4c8c00, 0x4c8d00};          // thiscall game::perMonth()
constexpr ref::Addr kCompleteDraw = {0x40f7d0, 0x40f8d0};      // thiscall advManager::completeDraw(bool)
constexpr ref::Addr kGrowthRate = {0x5bff60, 0x5c0340};        // thiscall town::getGrowthRate(short) -> short
constexpr ref::Addr kSummoning = {0x5bdb50, 0x5bdf60};         // thiscall town::setSummoningGenerator()
constexpr ref::Addr kNeutralTroops = {0x4bf230, 0x4bf330};     // thiscall game::giveTroopsToNeutralTown(int)
constexpr ref::Addr kWeekType = {0x6977a0, 0x6967c0};
constexpr ref::Addr kWeekCreature = {0x69844c, 0x69746c};
constexpr ref::Addr kMonthType = {0x698884, 0x6978a4};
constexpr ref::Addr kMonthCreature = {0x697798, 0x6967b8};
constexpr ref::Addr kLevelWeights = {0x6779b0, 0x6769d0};      // i32[6]
constexpr ref::Addr kMonthCreatures = {0x63e678, 0x63d658};    // i8[12]
constexpr ref::Addr kHordeBuildings = {0x642e30, 0x641e08};    // i32[4]
}  // namespace nw

// The town's small queries (h3/game/town_state.h, h3/adv/new_week.h, economy.h, pathfinder.h).
constexpr ref::Addr kPortraitFrame = {0x5bdb00, 0};     // thiscall town::getPortraitFrame(bool) -> int
constexpr ref::Addr kHasGarrison = {0x5be3e0, 0};       // thiscall town::hasGarrison() -> int
constexpr ref::Addr kCanBuildDock = {0x5bf8e0, 0};      // thiscall town::canBuildDock() -> bool
constexpr ref::Addr kNumArchers = {0x5bf8f0, 0};        // thiscall town::calcNumLevelArchers(int*, int*)
constexpr ref::Addr kHorde = {0x5bfad0, 0};             // thiscall town::getHorde(long) -> building
constexpr ref::Addr kHordeBonus = {0x5bfb70, 0};        // thiscall town::getHordeBonus(long) -> long
constexpr ref::Addr kLegionBonus = {0x5bfc10, 0};       // thiscall town::getAssembledLegionBonus(long) -> long
constexpr ref::Addr kCastleBonus = {0x5bf970, 0};       // thiscall town::getCastleGrowthBonus(creature) -> long
constexpr ref::Addr kHordeEffect = {0x5c1630, 0};       // thiscall town::getHordeEffect(building) -> effect*
constexpr ref::Addr kSiloIncome = {0x5c1680, 0};        // thiscall town::getSiloIncome() -> int*
constexpr ref::Addr kNativeTerrain = {0x5c1840, 0};     // thiscall town::getNativeTerrain() -> terrain
constexpr ref::Addr kTypeName = {0x5c1850, 0};          // thiscall town::getTypeName() -> const char*
constexpr ref::Addr kHordeTable = {0x6887f0, 0};        // type_horde_effect[9][4]
constexpr ref::Addr kSiloTable = {0x688f04, 0};         // int[9][7]
constexpr ref::Addr kTownTypeNames = {0x6a7558, 0};     // const char*[10]

int g_draws = 0;
// perMonth's CALL advManager::completeDraw(false) goes here (thiscall with one argument: the callee pops it).
void __fastcall NoDraw(void*, void*, int) { ++g_draws; }

template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool GuardedThis(ref::Addr fn, void* g) {
    return Guarded([&] { ref::CallThis<void>(fn, g); });
}
bool GuardedThisArg(ref::Addr fn, void* g, int a) {
    return Guarded([&] { ref::CallThis<void>(fn, g, a); });
}

uint8_t* ImageTown(uint8_t* g, size_t i) {
    return const_cast<uint8_t*>(Ptr(g + nmtest::nm::kTowns + 4)) + i * h3::game::kTownStateSize;
}

void WriteWeekGlobals(const NewMapGame& game) {
    *At<int32_t>(nw::kWeekType) = game.weekType;
    *At<int32_t>(nw::kWeekCreature) = game.weekCreature;
    *At<int32_t>(nw::kMonthType) = game.monthType;
    *At<int32_t>(nw::kMonthCreature) = game.monthCreature;
}

std::string CompareWeekGlobals(const NewMapGame& game) {
    if (*At<int32_t>(nw::kWeekType) != game.weekType || *At<int32_t>(nw::kWeekCreature) != game.weekCreature)
        return "week " + std::to_string(*At<int32_t>(nw::kWeekType)) + "/" + std::to_string(*At<int32_t>(nw::kWeekCreature)) +
               " ours " + std::to_string(game.weekType) + "/" + std::to_string(game.weekCreature);
    if (*At<int32_t>(nw::kMonthType) != game.monthType || *At<int32_t>(nw::kMonthCreature) != game.monthCreature)
        return "month " + std::to_string(*At<int32_t>(nw::kMonthType)) + "/" + std::to_string(*At<int32_t>(nw::kMonthCreature)) +
               " ours " + std::to_string(game.monthType) + "/" + std::to_string(game.monthCreature);
    return {};
}

// Our dwellings' fields into the image's generator records (+0x00..+0x58).
void WriteDwellings(uint8_t* g, const std::vector<Dwelling>& ds) {
    uint8_t* b = const_cast<uint8_t*>(Ptr(g + nmtest::nm::kDwellings + 4));
    for (size_t i = 0; i < ds.size(); ++i) {
        uint8_t* e = b + i * 0x5c;
        const Dwelling& d = ds[i];
        e[0] = d.type;
        e[1] = d.subtype;
        for (int k = 0; k < 4; ++k) {
            nmtest::Put32(e + 4 + 4 * k, uint32_t(d.creatures[k]));
            std::memcpy(e + 0x14 + 2 * k, &d.counts[k], 2);
        }
        for (int k = 0; k < 7; ++k) {
            nmtest::Put32(e + 0x1c + 4 * k, uint32_t(d.guards.types[k]));
            nmtest::Put32(e + 0x38 + 4 * k, uint32_t(d.guards.counts[k]));
        }
        e[0x57] = d.owner;
    }
}

// Synthetic changes on our side (see the file comment); the caller writes them into the image. grails: the grail
// building may be toggled (a built Inferno grail makes the week of the imp).
void Perturb(std::mt19937& r, NewMapGame& game, std::vector<bool>& heroChanged, bool grails) {
    using h3::game::BuildingBit;
    for (TownState& t : game.towns) {
        if (r() % 3 == 0) continue;
        for (int b : {7, 8, 9, 18, 19, 22, 24, 25, 26})
            if (r() % 5 == 0 && (grails || b != 26)) t.built ^= BuildingBit(b);
        for (int b : {18, 19, 24, 25, 26})
            if (r() % 5 == 0) t.builtIncluded ^= BuildingBit(b);
        for (int b = 30; b <= 43; ++b)
            if (r() % 4 == 0) t.builtIncluded ^= BuildingBit(b);
        if (r() % 6 == 0) t.type = uint8_t(r() % 2 ? 3 : 5);  // more Infernos and Dungeons
        for (int k = 0; k < 14; ++k) {
            if (r() % 4 == 0) t.dwellingBonus[k] = int32_t(r() % 4 == 0 ? r() : r() % 7);
            if (r() % 3 == 0) t.recruits[k] = int16_t(r() % 4 == 0 ? r() : r() % 60);
        }
        if (r() % 4 == 0)
            for (int k = 0; k < 7; ++k) {
                t.garrisonTypes[k] = r() % 3 == 0 ? -1 : int32_t(r() % 145);
                t.garrisonCounts[k] = t.garrisonTypes[k] < 0 ? 0 : int32_t(1 + r() % 50);
            }
    }
    // The Statue of Legion and its pieces on the players' heroes.
    for (const PlayerState& p : game.players)
        for (int i = 0; i < p.heroCount && i < 8; ++i) {
            const int32_t id = p.heroes[size_t(i)];
            if (id < 0 || id >= h3::game::kHeroCount || r() % 2) continue;
            HeroState& h = game.heroes[size_t(id)];
            const int32_t art = r() % 3 == 0 ? h3::adv::kStatueOfLegion : int32_t(118 + r() % 5);
            h.bodyArtifacts[9 + r() % 4].id = art;
            heroChanged[size_t(id)] = true;
        }
    for (Dwelling& d : game.map.map.objects.dwellings)
        if (r() % 3 == 0) d.owner = uint8_t(r() % 3 == 0 ? 0xff : r() % 8);
}

// The town's small queries of the image (on its record, or on a scratch record holding a mutated copy: a random
// type, also past 0..8 for the queries that read no table, built masks, the dock site, the visitor, the garrison hero
// and the owner) against ours. "" or the first difference. n: the queries compared.
int pastTypeGrowth = 0;  // TH-Q1: getGrowthRate compared for a type past 0..8

std::string CompareTownQueries(uint8_t* g, const NewMapGame& game, const nmtest::Stand& s, std::mt19937& r, int& n,
                               int& refused) {
    using h3::game::TownState;
    h3::adv::GrowthWorld w;
    w.creatures = &s.db.creatures;
    w.townConstants = &s.townConsts;
    w.tables = &s.tables;
    w.game = h3::model::GameOf(game);
    w.body = &game.map.map.body;
    const h3::game::TownConstants& c = s.townConsts;
    alignas(4) static uint8_t scratch[h3::game::kTownStateSize];
    for (size_t i = 0; i < game.towns.size(); ++i) {
        for (int pass = 0; pass < 3; ++pass) {
            TownState t = game.towns[i];
            uint8_t* e = ImageTown(g, i);
            if (pass > 0) {
                t.type = uint8_t(pass == 2 && r() % 2 ? r() % 256 : r() % 9);
                t.builtThisTurn = uint8_t(r() % 3 == 0 ? r() % 256 : 0);
                t.boatX = uint8_t(r() % 2 ? 0xff : r() % 256);
                t.built = (uint64_t(r()) << 32 | r()) & (r() % 2 ? ~0ull : 0xfffffffffffull);
                t.builtIncluded = t.built | (r() % 2 ? (uint64_t(r()) << 32 | r()) : 0);
                t.buildable = uint64_t(r()) << 32 | r();
                t.visitingHero = r() % 3 == 0 ? int32_t(r() % h3::game::kHeroCount) : -1;
                t.garrisonHero = r() % 3 == 0 ? int32_t(r() % h3::game::kHeroCount) : -1;
                t.owner = int8_t(int32_t(r() % 9) - 1);
                for (int k = 0; k < 7; ++k) t.garrisonTypes[k] = r() % 3 == 0 ? int32_t(r() % 145) : -1;
                std::memcpy(scratch, e, sizeof scratch);
                uint8_t buf[h3::game::kTownStateSize];
                h3::game::TownToBytes(t, buf);
                std::memcpy(scratch, buf, h3::game::kTownNameOffset);  // the name stays the image's
                std::memcpy(scratch + h3::game::kTownNameOffset + 16, buf + h3::game::kTownNameOffset + 16,
                            sizeof scratch - h3::game::kTownNameOffset - 16);
                e = scratch;
            }
            void* te = e;
            const std::string where = "town " + std::to_string(i) + " pass " + std::to_string(pass) + " type " +
                                      std::to_string(t.type) + ": ";
            const bool validType = int8_t(t.type) >= 0 && int8_t(t.type) < h3::game::kTownTypeCount;
            for (int small = 0; small < 2; ++small) {
                ++n;
                const int32_t theirs = ref::CallThis<int32_t>(kPortraitFrame, te, small);
                if (theirs != h3::game::TownPortraitFrame(t, small != 0)) return where + "getPortraitFrame";
            }
            ++n;
            if ((ref::CallThis<uint32_t>(kCanBuildDock, te) & 0xff) != uint32_t(h3::game::TownCanBuildDock(t)))
                return where + "canBuildDock";
            {
                int32_t num = 0, level = 0, ourNum = 0, ourLevel = 0;
                ref::CallThis<void>(kNumArchers, te, &num, &level);
                h3::game::CalcNumLevelArchers(t, ourNum, ourLevel);
                ++n;
                if (num != ourNum || level != ourLevel) return where + "calcNumLevelArchers";
            }
            {
                const std::optional<bool> ours = h3::adv::TownHasGarrison(t, game.heroes);
                if (!ours) {
                    ++refused;
                } else {
                    ++n;
                    if ((ref::CallThis<int32_t>(kHasGarrison, te) != 0) != *ours) return where + "hasGarrison";
                }
            }
            for (int32_t b = -1; b <= 45; ++b) {
                const int32_t slot = h3::game::TownHordeEffect(b, c);
                const uintptr_t theirs = ref::CallThis<uintptr_t>(kHordeEffect, te, b);
                const uintptr_t expect =
                    slot < 0 ? 0 : uintptr_t(At<uint8_t>(kHordeTable)) + uintptr_t(int8_t(t.type) * 0x20 + slot * 8);
                ++n;
                if (theirs != expect) return where + "getHordeEffect " + std::to_string(b);
            }
            {
                const uintptr_t theirs = ref::CallThis<uintptr_t>(kSiloIncome, te);
                // The signed type byte: 9..127 read the .data past the rows (TH-Q1; the image's run-time bytes
                // there against the exe file's, game::PastSiloIncome).
                const std::optional<std::array<int32_t, 7>> row = h3::adv::SiloIncomeRow(int8_t(t.type));
                const std::array<int32_t, 7>* ours = row ? &*row : nullptr;
                ++n;
                if (ours ? theirs != uintptr_t(At<uint8_t>(kSiloTable)) + uintptr_t(int8_t(t.type) * 28) ||
                               std::memcmp(reinterpret_cast<const void*>(theirs), ours->data(), 28) != 0
                         : validType)
                    return where + "getSiloIncome";
            }
            // TH-Q1: getGrowthRate of every dwelling, the signed type 9..127 reading g_dwellingType's and
            // s_constHordeEffects' .data past their rows (game::TownCreatureAt, PastHordeEffect).
            for (int16_t level = 0; level < 14; ++level) {
                const std::optional<int16_t> ours = h3::adv::GrowthRate(t, level, w);
                if (!ours) {
                    ++refused;
                    continue;
                }
                ++n;
                pastTypeGrowth += !validType;
                if (int16_t(ref::CallThis<uint32_t>(nw::kGrowthRate, te, level)) != *ours)
                    return where + "getGrowthRate " + std::to_string(level);
            }
            {
                const std::optional<int32_t> ours = h3::adv::TownNativeTerrain(t);
                if (!ours) {
                    ++refused;
                } else {
                    ++n;
                    if (ref::CallThis<int32_t>(kNativeTerrain, te) != *ours) return where + "getNativeTerrain";
                }
            }
            {
                const int32_t index = h3::game::TownTypeNameIndex(t);
                if (index < 0 || index >= 10) {
                    ++refused;
                } else {
                    ++n;
                    if (ref::CallThis<uint32_t>(kTypeName, te) != At<uint32_t>(kTownTypeNames)[index])
                        return where + "getTypeName";
                }
            }
            for (int32_t d = 0; d <= 33; ++d) {
                const std::optional<int32_t> horde = h3::game::TownHorde(t, d, c);
                const std::optional<int32_t> bonus = h3::game::TownHordeBonus(t, d, c);
                if (!horde || !bonus) {
                    ++refused;
                    continue;
                }
                n += 2;
                if (ref::CallThis<int32_t>(kHorde, te, d) != *horde) return where + "getHorde " + std::to_string(d);
                if (ref::CallThis<int32_t>(kHordeBonus, te, d) != *bonus) return where + "getHordeBonus " + std::to_string(d);
                if (d >= 14) continue;
                const std::optional<int32_t> legion = h3::adv::AssembledLegionBonus(t, d, w);
                if (!legion) {
                    ++refused;
                    continue;
                }
                ++n;
                if (ref::CallThis<int32_t>(kLegionBonus, te, d) != *legion)
                    return where + "getAssembledLegionBonus " + std::to_string(d);
            }
            for (int k = 0; k < 4; ++k) {
                const int32_t creature = int32_t(r() % 150);
                const std::optional<int32_t> ours = h3::adv::CastleGrowthBonus(t, creature, w);
                if (!ours) {
                    ++refused;
                    continue;
                }
                ++n;
                if (ref::CallThis<int32_t>(kCastleBonus, te, creature) != *ours) return where + "getCastleGrowthBonus";
            }
        }
    }
    return {};
}

}  // namespace

// ADV-F33: the image memory past the tables the adventure code reads at a hacked index, against the exe file's bytes
// (after start-up and after the maps were played). Each range: bytes compared, bytes outside the file (.bss or past
// the image), bytes that differ, and the first differing runs. A range read 1:1 from the file must stay at 0 differing.
struct PastProbe {
    const char* name;
    uint32_t from, to;
};
std::vector<PastProbe> PastProbes() {
    const uint32_t artifacts = *reinterpret_cast<const uint32_t*>(uintptr_t(0x660b68));  // g_artifactTraits
    const uint32_t spells = *reinterpret_cast<const uint32_t*>(uintptr_t(0x687f58));     // akSpellTraits
    return {
        {"g_experienceForLevel below level -63 (i16, levels -32768..-64)", 0x679c88 - 0x10000, 0x679c88 - 0x80},
        {"g_terrainMusicIds before it (index -0x44..-1)", 0x678330 - 0x44, 0x678330},
        {"g_terrainMusicIds past its 12 bytes (index 12..255)", 0x678330 + 12, 0x678330 + 0x100},
        {"g_creatureGenerator4Types past its 2 rows (subtypes 2..1023)", 0x677938 + 0x20, 0x677938 + 0x4000},
        {"g_creatureGenerator4Types before its rows (subtypes -1024..-1)", 0x677938 - 0x4000, 0x677938},
        {"g_artifactTraits past its 144 rows (ids 144..1023)", artifacts + 144 * 0x20, artifacts + 1024 * 0x20},
        {"akSpellTraits past its 81 rows (ids 81..255)", spells + 81 * 0x88, spells + 256 * 0x88},
    };
}
void ProbePastTables(const char* when) {
    h3::res::ExeImage exe;
    if (!exe.Open(ref::ExePath())) return;
    for (const PastProbe& p : PastProbes()) {
        uint32_t outside = 0, differ = 0, runs = 0;
        std::string first;
        uint32_t runStart = 0, runEnd = 0;
        for (uint32_t a = p.from; a < p.to; ++a) {
            const uint8_t* f = exe.At(a, 1);
            if (!f || a >= 0x692000) {  // .data's file part ends at 0x692000 (.bss after it)
                ++outside;
                continue;
            }
            const uint8_t m = *reinterpret_cast<const uint8_t*>(uintptr_t(a));
            if (m == *f) continue;
            ++differ;
            if (runs == 0 || a > runEnd + 8) {
                if (runs > 0 && runs <= 12) first += " " + std::to_string(runStart) + ".." + std::to_string(runEnd);
                ++runs;
                runStart = a;
            }
            runEnd = a;
        }
        if (runs > 0 && runs <= 12) first += " " + std::to_string(runStart) + ".." + std::to_string(runEnd);
        std::printf("  ADV-F33 probe (%s): %s: %u bytes, %u outside the file, %u differ in %u runs%s\n", when, p.name,
                    p.to - p.from, outside, differ, runs, first.c_str());
    }
    // The bytes around g_terrainMusicIds the port reads (game::TerrainMusicPastByte) equal the image's.
    const uint32_t music = ref::ExeFor<h3::game::TownPastTables>().terrainMusic;
    int modelled = 0;
    for (int32_t i = -0x48; i < 0x108; ++i) {
        const std::optional<uint8_t> ours = h3::game::TerrainMusicPastByte(i);
        if (!ours) continue;
        ++modelled;
        const uint8_t m = *reinterpret_cast<const uint8_t*>(uintptr_t(int64_t(music) + i));
        if (*ours != m)
            test::Fail(__FILE__, __LINE__, std::string("g_terrainMusicIds[") + std::to_string(i) + "] differs (" + when + ")");
    }
    std::printf("  ADV-F33 (%s): %d bytes around g_terrainMusicIds modelled, all equal to the image's\n", when, modelled);
    // The rows around g_creatureGenerator4Types the port reads (game::Generator4CreaturesPast) equal the image's.
    const uint32_t gen4 = ref::ExeFor<h3::game::TownPastTables>().generator4;
    int rows = 0;
    for (int32_t sub = -128; sub < 128; ++sub) {
        const std::optional<std::array<int32_t, 4>> ours = h3::game::Generator4CreaturesPast(sub);
        if (!ours) continue;
        ++rows;
        if (std::memcmp(ours->data(), reinterpret_cast<const void*>(uintptr_t(int64_t(gen4) + sub * 16)), 16) != 0)
            test::Fail(__FILE__, __LINE__, "g_creatureGenerator4Types row " + std::to_string(sub) + " differs (" + when + ")");
    }
    std::printf("  ADV-F33 (%s): %d rows around g_creatureGenerator4Types modelled, all equal to the image's\n", when, rows);
}

TEST(Diff_NewWeek_UserMaps) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    {
        const std::string d = s.CheckTables();
        if (!d.empty()) test::Fail(__FILE__, __LINE__, d);
    }
    // QR-F-5 / TH-Q1: the .data past the town tables' 9 rows (types 9..127), which the port reads from the exe file
    // (game::TownCreatureAt, PastHordeEffect, PastSiloIncome), equals the image's run-time bytes after its start-up.
    {
        h3::res::ExeImage exe;
        if (exe.Open(ref::ExePath())) {
            const h3::game::TownPastTables tp = ref::ExeFor<h3::game::TownPastTables>();
            struct Range {
                uint32_t from, to;
                const char* name;
            };
            const Range ranges[] = {{tp.dwellingType + 9 * 14 * 4, tp.dwellingType + 128 * 14 * 4, "g_dwellingType"},
                                    {tp.hordes + 9 * 0x20, tp.hordes + 128 * 0x20, "s_constHordeEffects"},
                                    {tp.siloIncome + 9 * 28, tp.siloIncome + 128 * 28, "g_siloIncome"}};
            int differ = 0;
            for (const Range& rg : ranges)
                for (uint32_t a = rg.from; a < rg.to; ++a) {
                    const uint8_t* f = exe.At(a, 1);
                    const uint8_t m = *reinterpret_cast<const uint8_t*>(uintptr_t(a));
#ifdef H3_HD_STAND
                    if (hdopt::SodSpPictureSlot(a)) continue;
#endif
                    if ((!f || *f != m) && differ++ < 8)
                        test::Fail(__FILE__, __LINE__, std::string(rg.name) + " past its rows differs at " +
                                                           std::to_string(a) + " (run time " + std::to_string(m) + ")");
                }
            CHECK_EQ(differ, 0);
        }
    }
    // TH-Q1: g_includedMask (GOG 0x6a8bb8) and the dwelling costs after it as the image holds them after start-up,
    // against TownConstants::included (the 396 entries and the 441 qwords of costs a type 9..18 reads).
    {
        const uint32_t kGogIncluded = uistand::ImageAddress(0x6a8bb8);
        int differ = 0;
        for (size_t k = 0; k < std::size(s.townConsts.included); ++k) {
            uint64_t m;
            std::memcpy(&m, reinterpret_cast<const void*>(uintptr_t(kGogIncluded + 8 * k)), 8);
            if (m != s.townConsts.included[k] && differ++ < 8)
                test::Fail(__FILE__, __LINE__, "included / dwelling costs differ at entry " + std::to_string(k));
        }
        CHECK_EQ(differ, 0);
    }
    ProbePastTables("after start-up");
    // Our constant tables equal the exe's.
    for (int k = 0; k < 6; ++k) CHECK_EQ(At<int32_t>(nw::kLevelWeights)[k], h3::adv::kNeutralTroopLevelWeights[size_t(k)]);
    for (int k = 0; k < 12; ++k) CHECK_EQ(int(At<int8_t>(nw::kMonthCreatures)[k]), int(h3::adv::kMonthCreatures[size_t(k)]));
    for (int k = 0; k < 4; ++k) CHECK_EQ(At<int32_t>(nw::kHordeBuildings)[k], s.townConsts.hordeBuildings[k]);
    nmtest::Session session(s);
    nmtest::CallPatch drawPatch(nw::kPerMonth, nw::kCompleteDraw, 0x300, 0x378, reinterpret_cast<const void*>(&NoDraw));
    if (!session.Ok() || !drawPatch.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    nmtest::Saved<int32_t> weekType(nw::kWeekType), weekCreature(nw::kWeekCreature), monthType(nw::kMonthType),
        monthCreature(nw::kMonthCreature);
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;

    NewMapGame game;
    int bad = 0, maps0 = 0, weeks = 0, months = 0, growthCalls = 0, legionNullCells = 0, summonCalls = 0, troopCalls = 0;
    int townQueries = 0, townRefused = 0, crashCases = 0;
    std::map<std::string, int> skipped;
    std::map<int, int> weekTypes, monthTypes;
    size_t newMonsters = 0, neutralTowns = 0, portals = 0;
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
            ++skipped[st == nmtest::MapRun::kNotLoaded      ? "not loaded"
                      : st == nmtest::MapRun::kFaulted      ? "newMap faulted in the image"
                      : std::string("newMap not reproduced at ") + (run.ctx.failedStep ? run.ctx.failedStep : "?")];
            continue;
        }
        if (!run.Compare(true).empty()) {
            ++skipped["newMap differs"];
            continue;
        }
        ++maps0;
        std::mt19937 r(uint32_t(mi * 977 + 5));
        // The image's getCategoryStats on the image's state (equal to ours before the step).
        run.ctx.categoryStat = [](int32_t category, int32_t player) -> std::optional<int32_t> {
            int32_t values[8] = {};
            int8_t order[8] = {};
            ref::CallFast<void>(nmtest::nm::kCategoryStats, category, static_cast<void*>(values), static_cast<void*>(order));
            return values[player];
        };
        h3::adv::WeekContext wc;
        wc.game = &run.ctx;
        int ourDraws = 0;
        wc.completeDraw = [&ourDraws] { ++ourDraws; };
        std::string where;
        for (int round = 0; round < 3 && where.empty(); ++round) {
            // Synthetic changes on both sides.
            std::vector<bool> heroChanged(h3::game::kHeroCount, false);
            Perturb(r, game, heroChanged, round > 0);
            for (size_t i = 0; i < game.towns.size(); ++i) nmtest::WriteTown(g, i, game.towns[i]);
            for (int i = 0; i < h3::game::kHeroCount; ++i)
                if (heroChanged[size_t(i)]) nmtest::WriteHero(nmtest::HeroAt(g, i), game.heroes[size_t(i)]);
            WriteDwellings(g, game.map.map.objects.dwellings);

            // The town's small queries.
            {
                const std::string d = CompareTownQueries(g, game, s, r, townQueries, townRefused);
                if (!d.empty()) {
                    where = d;
                    break;
                }
            }
            // getGrowthRate of every town and level.
            {
                const h3::adv::GrowthWorld gw = [&] {
                    h3::adv::GrowthWorld w;
                    w.creatures = &s.db.creatures;
                    w.townConstants = &s.townConsts;
                    w.tables = &s.tables;
                    w.game = h3::model::GameOf(game);
                    w.body = &game.map.map.body;
                    return w;
                }();
                for (size_t i = 0; i < game.towns.size() && where.empty(); ++i) {
                    // One town in four without a visiting hero (its own stream): its entrance cell made a hero cell
                    // whose data is -1 (a hacked save). getLegionBonus' getHero(-1) is NULL and the original counts
                    // no visitor (no crash: the pointer is tested); put back after the levels.
                    MapBody& body = game.map.map.body;
                    const TownState& tw = game.towns[i];
                    std::mt19937 rc(uint32_t(i * 7 + size_t(round) * 131 + size_t(maps0) * 977));
                    const int64_t at = (int64_t(tw.z & 0xf) * body.size + tw.y) * body.size + tw.x;
                    const bool hackCell = rc() % 4 == 0 && tw.visitingHero < 0 && at >= 0 && size_t(at) < body.cells.size();
                    MapCell keepCell{};
                    uint8_t keepImage[0x26] = {};
                    uint8_t* ic = hackCell ? const_cast<uint8_t*>(h3mtest::Ptr(ls.fm + 0xd0)) + size_t(at) * 0x26 : nullptr;
                    if (hackCell) {
                        MapCell& c = body.cells[size_t(at)];
                        keepCell = c;
                        std::memcpy(keepImage, ic, sizeof keepImage);
                        c.objectType = 34;
                        c.setup = 0xffffffffu;
                        std::memcpy(ic, &c.setup, 4);
                        std::memcpy(ic + 0x1e, &c.objectType, 4);
                        ++legionNullCells;
                    }
                    for (int level = 0; level <= 14; ++level) {
                        const std::optional<int16_t> ours = h3::adv::GrowthRate(game.towns[i], level, gw);
                        if (!ours) {
                            ++skipped["getGrowthRate not reproduced"];
                            continue;
                        }
                        const int16_t theirs =
                            int16_t(ref::CallThis<uint32_t>(nw::kGrowthRate, static_cast<void*>(ImageTown(g, i)), level));
                        ++growthCalls;
                        if (theirs != *ours) {
                            where = "getGrowthRate town " + std::to_string(i) + " level " + std::to_string(level) +
                                    (hackCell ? " (entrance hero cell -1)" : "") + ": " + std::to_string(theirs) + "/" +
                                    std::to_string(*ours);
                            break;
                        }
                    }
                    if (hackCell) {
                        body.cells[size_t(at)] = keepCell;
                        std::memcpy(ic, keepImage, sizeof keepImage);
                    }
                }
            }
            // setSummoningGenerator and giveTroopsToNeutralTown on random towns.
            for (int k = 0; k < 3 && where.empty() && !game.towns.empty(); ++k) {
                const size_t i = r() % game.towns.size();
                const uint32_t seed = uint32_t(r());
                ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                game.rng.Seed(seed);
                const bool summon = r() % 2 == 0;
                if (summon) {
                    if (!h3::adv::SetSummoningGenerator(game.towns[i], game.map.map.objects.dwellings, s.db.creatures,
                                                        game.rng)) {
                        ++skipped["setSummoningGenerator not reproduced"];
                        where = "-";
                        break;
                    }
                    if (!GuardedThis(nw::kSummoning, ImageTown(g, i))) where = "setSummoningGenerator faulted";
                    ++summonCalls;
                } else {
                    h3::adv::NeutralTroopsWorld tw;
                    tw.creatures = &s.db.creatures;
                    tw.heroes = &game.heroes;
                    tw.date = game.date;
                    tw.rng = &game.rng;
                    if (h3::adv::GiveTroopsToNeutralTown(game.towns[i], tw) != 0) {
                        ++skipped["giveTroopsToNeutralTown not reproduced"];
                        where = "-";
                        break;
                    }
                    if (!GuardedThisArg(nw::kNeutralTroops, g, int(i))) where = "giveTroopsToNeutralTown faulted";
                    ++troopCalls;
                }
                if (where.empty()) {
                    std::string d = nmtest::CompareTowns(g, game.towns);
                    if (d.empty()) d = nmtest::CompareHeroes(g, game.heroes);
                    if (d.empty() && !rngtrace::SameRng(h3mtest::o::kRand, game.rng)) d = "RNG";
                    if (!d.empty()) where = std::string(summon ? "setSummoningGenerator" : "giveTroopsToNeutralTown") + ": " + d;
                }
            }
            if (!where.empty()) break;

            // The week, then (from week 4) the month.
            game.date.day = 1;
            game.date.week = uint16_t(round == 0 ? 1 + r() % 3 : 4);
            game.date.month = uint16_t(1 + r() % 3);
            std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
            WriteWeekGlobals(game);
            // A special rumour of category 9 is not reproduced (the original sorts uninitialized values): such a week is
            // taken back on our side and tried again with another seed (the image has not run yet).
            bool weekOk = false;
            for (int attempt = 0; attempt < 4 && !weekOk; ++attempt) {
                const NewMapGame saved = game;
                const uint32_t seed = uint32_t(r());
                ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                game.rng.Seed(seed);
                weekOk = h3::adv::PerWeek(game, wc) == 0;
                if (weekOk) break;
                const std::string step = wc.failedStep ? wc.failedStep : "?";
                ++skipped["perWeek not reproduced at " + step + (step == "rumour" ? " (retried)" : "")];
                if (step != "rumour") break;
                game = saved;
            }
            if (!weekOk) {
                where = "-";
                break;
            }
            if (!GuardedThis(nw::kPerWeek, g)) {
                where = "perWeek faulted in the image";
                break;
            }
            ++weeks;
            ++weekTypes[game.weekType];
            for (const TownState& t : game.towns) neutralTowns += t.owner < 0;
            for (const TownState& t : game.towns) portals += t.portalCreature >= 0;
            std::string d = run.Compare(false);
            const std::string wg = CompareWeekGlobals(game);
            if (!wg.empty()) d += (d.empty() ? "" : "; ") + wg;
            if (!d.empty()) {
                where = "perWeek: " + d;
                break;
            }
            if (game.date.week <= 4) continue;
            game.date.week = 1;
            std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
            const size_t objectsBefore = game.map.map.objects.objects.size();
            const int drawsBefore = g_draws;
            ourDraws = 0;
            if (h3::adv::PerMonth(game, wc) != 0) {
                ++skipped[std::string("perMonth not reproduced at ") + (wc.failedStep ? wc.failedStep : "?")];
                where = "-";
                break;
            }
            if (!GuardedThis(nw::kPerMonth, g)) {
                where = "perMonth faulted in the image";
                break;
            }
            ++months;
            ++monthTypes[game.monthType];
            newMonsters += game.map.map.objects.objects.size() - objectsBefore;
            d = run.Compare(false);
            const std::string mg = CompareWeekGlobals(game);
            if (!mg.empty()) d += (d.empty() ? "" : "; ") + mg;
            if (g_draws - drawsBefore != 1 || ourDraws != 1) d += (d.empty() ? "" : "; ") + std::string("completeDraw");
            if (!d.empty()) where = "perMonth: " + d;
        }
        // Last on the map (it changes the game): a hacked save's hero cell (type 34 with the entrance bit) whose data
        // is -1, or -1 inside a living player's town list: perWeek's inlined getHero / getTown(-1) is NULL and the
        // next call or read faults; ours refuses. The image runs under throwcatch::CallGuarded.
        if (where.empty()) {
            const bool cell = maps0 % 2 == 0;
            MapBody& body = game.map.map.body;
            bool set = false;
            if (cell) {
                const size_t index = r() % body.cells.size();
                MapCell& c = body.cells[index];
                c.objectType = 34;
                c.flags |= 0x1000;
                c.setup = 0xffffffffu;
                uint8_t* ic = const_cast<uint8_t*>(h3mtest::Ptr(ls.fm + 0xd0)) + index * 0x26;
                std::memcpy(ic, &c.setup, 4);
                std::memcpy(ic + 0x0c, &c.flags, 2);
                std::memcpy(ic + 0x1e, &c.objectType, 4);
                set = true;
            } else {
                for (int p = 0; p < 8 && !set; ++p) {
                    if (game.isDead[size_t(p)]) continue;
                    h3::map::PlayerTowns& pt = game.playerTowns[size_t(p)];
                    if (pt.count < 0 || pt.count >= h3::map::kPlayerTownCapacity - 1) continue;
                    pt.towns[size_t(pt.count)] = -1;
                    ++pt.count;
                    game.players[size_t(p)].townCount = pt.count;
                    uint8_t* e = nmtest::PlayerAt(g, p);
                    e[0x3e] = uint8_t(pt.count);
                    e[0x40 + pt.count - 1] = 0xff;
                    set = true;
                }
            }
            if (set) {
                // Ours asks the image's getCategoryStats (the rumours), which reads the same lists: guarded here, a
                // fault there is a refusal of ours.
                run.ctx.categoryStat = [](int32_t category, int32_t player) -> std::optional<int32_t> {
                    int32_t values[8] = {};
                    int8_t order[8] = {};
                    const uint32_t f = throwcatch::CallGuarded([&] {
                        ref::CallFast<void>(nmtest::nm::kCategoryStats, category, static_cast<void*>(values),
                                            static_cast<void*>(order));
                    });
                    if (f != 0) return std::nullopt;
                    return values[player];
                };
                game.date.day = 1;
                game.date.week = 2;
                std::memcpy(g + nmtest::nm::kDate, &game.date, 6);
                const uint32_t seed = uint32_t(r());
                ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                game.rng.Seed(seed);
                const int ours = h3::adv::PerWeek(game, wc);
                const uint32_t fault =
                    throwcatch::CallGuarded([&] { ref::CallThis<void>(nw::kPerWeek, static_cast<void*>(g)); });
                ++crashCases;
                if (ours == 0 || fault != EXCEPTION_ACCESS_VIOLATION)
                    where = std::string(cell ? "a hero cell -1" : "a town list -1") + ": ours " + std::to_string(ours) +
                            " (" + (wc.failedStep ? wc.failedStep : "-") + "), the image's fault " + std::to_string(fault);
            }
        }
        if (!where.empty() && where != "-") fail(name + ": " + where);
    }
    ProbePastTables("after the maps");
    std::printf("  %d crash cases (perWeek over a hero cell or a town list with -1: the image faulted, ours refused)\n",
                crashCases);
    std::printf("  %d maps after newMap; %d weeks (types:", maps0, weeks);
    for (const auto& e : weekTypes) std::printf(" %d:%d", e.first, e.second);
    std::printf("), %d months (types:", months);
    for (const auto& e : monthTypes) std::printf(" %d:%d", e.first, e.second);
    std::printf("); %zu new monsters, %zu neutral towns after the weeks, %zu summoning portals set; %d getGrowthRate, "
                "%d setSummoningGenerator, %d giveTroopsToNeutralTown calls compared\n",
                newMonsters, neutralTowns, portals, growthCalls, summonCalls, troopCalls);
    std::printf("  %d getGrowthRate towns with an entrance hero cell -1\n", legionNullCells);
    std::printf("  %d town queries alike (%d refused: types or dwellings past the tables; TH-Q1: %d growth rates of a "
                "type past 0..8)\n", townQueries, townRefused, pastTypeGrowth);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK_EQ(bad, 0);
}

// RNG-G2 (re/tasks/rng.md): town::setSummoningGenerator's draws on crafted dwelling sets. For the towns of user maps
// (after newMap, on both sides): the town's owner (each player and neutral) owning 0..all of the map's dwellings, the
// dwellings' creature slots 0..4 filled, 3 seeds per set. Compared: the towns, the heroes, the RNG (state and the
// trace of draws, rng_trace.h). Stops after ~240 sets (every 8th map unless H3_FULL).
TEST(Diff_RngPortal) {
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
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;
    NewMapGame game;
    int bad = 0, sets = 0, calls = 0, emptyOwned = 0, set = 0, mapsUsed = 0;
    const int kSets = test::Full() ? 1200 : 240;
    for (size_t mi = 0; mi < maps.size() && sets < kSets && bad < 8; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(true).empty()) continue;
        std::vector<Dwelling>& ds = game.map.map.objects.dwellings;
        if (game.towns.empty() || ds.empty()) continue;
        ++mapsUsed;
        std::mt19937 r(uint32_t(mi * 131 + 17));
        // The creatures the map's dwellings hold (real ones by construction).
        std::vector<int32_t> pool;
        for (const Dwelling& d : ds)
            for (int32_t c : d.creatures)
                if (c >= 0) pool.push_back(c);
        if (pool.empty()) pool = {0, 1, 14, 28, 42};
        for (int k = 0; k < 40 && sets < kSets && bad < 8; ++k, ++sets) {
            const size_t i = r() % game.towns.size();
            const int8_t owner = int8_t(k % 9 == 8 ? -1 : k % 9);
            game.towns[i].owner = owner;
            nmtest::WriteTown(g, i, game.towns[i]);
            // 0..all dwellings owned by the town's owner (k cycles through the counts); the rest by another owner.
            const size_t own = size_t(k) % (ds.size() + 1);
            std::vector<size_t> order(ds.size());
            for (size_t j = 0; j < order.size(); ++j) order[j] = j;
            std::shuffle(order.begin(), order.end(), r);
            for (size_t j = 0; j < order.size(); ++j) {
                Dwelling& d = ds[order[j]];
                d.owner = uint8_t(j < own ? owner : int8_t(owner == 7 ? -1 : owner + 1));
                const int filled = int(r() % 5);
                for (int slot = 0; slot < 4; ++slot)
                    d.creatures[slot] = slot < filled || (r() % 4 == 0 && slot >= filled)
                                            ? pool[r() % pool.size()]
                                            : -1;
            }
            WriteDwellings(g, ds);
            for (int seedIndex = 0; seedIndex < 3 && bad < 8; ++seedIndex) {
                const uint32_t seed = uint32_t(r());
                ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                game.rng.Seed(seed);
                if (!h3::adv::SetSummoningGenerator(game.towns[i], ds, s.db.creatures, game.rng)) {
                    if (bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": setSummoningGenerator not reproduced");
                    break;
                }
                std::string d;
                if (!GuardedThis(nw::kSummoning, ImageTown(g, i))) d = "setSummoningGenerator faulted";
                ++calls;
                emptyOwned += own == 0 && owner != -1;
                set += game.towns[i].portalCreature >= 0;
                if (d.empty()) d = nmtest::CompareTowns(g, game.towns);
                if (d.empty() && !rngtrace::SameRng(h3mtest::o::kRand, game.rng)) d = "RNG (" + rngtrace::LastReport() + ")";
                if (!d.empty() && bad++ < 8)
                    test::Fail(__FILE__, __LINE__,
                               name + " town " + std::to_string(i) + " owner " + std::to_string(owner) + " owning " +
                                   std::to_string(own) + "/" + std::to_string(ds.size()) + " seed " +
                                   std::to_string(seedIndex) + ": " + d);
            }
        }
    }
    std::printf("  %d maps, %d dwelling sets, %d setSummoningGenerator calls (%d with no dwelling owned, %d portals set)\n",
                mapsUsed, sets, calls, emptyOwned, set);
    CHECK(calls > 0);
    CHECK_EQ(bad, 0);
}
