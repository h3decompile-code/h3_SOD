// Diff tests of the adventure AI in a town and of what its heroes wear (h3/adv/ai_equip.*): on the test maps
// game::newMap runs on both sides (newmap_stand.h) and, when both hold the same game, rounds follow with a random
// computer player (ai_turn_stand.h: resources, recruits, garrisons, the AI's reserve and demand); the heroes get random
// artifacts on their bodies and in their backpacks on both sides, then the step under test runs on both. Afterwards
// the whole game (MapRun::Compare), g_aiPlayers and the player's AI block must match.
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <malloc.h>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai_artifact_stand.h"
#include "difftest/ai_turn_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/image_timed.h"
#include "h3/adv/ai_artifact.h"
#include "h3/core/refusal.h"
#include "h3/game/victory.h"
#include "difftest/throw_catch.h"
#include "h3/adv/ai_creatures.h"
#include "h3/adv/ai_equip.h"
#include "h3/adv/ai_town_visit.h"
#include "h3/adv/hero_meeting.h"
#include "h3/adv/new_week.h"
#include "h3/adv/pathfinder.h"
#include "h3/game/hero_level.h"
#include "test.h"

using namespace h3::map;
using h3::game::HeroArtifact;
using h3::game::HeroState;
using h3mtest::At;

using namespace aiturn;

namespace {

constexpr ref::Addr kEquip = {0x433b40, 0};  // fastcall aiEquipArtifacts(hero*)
constexpr ref::Addr kSwap = {0x433fe0, 0};   // fastcall aiSwapArtifacts(hero* source, hero* dest)
constexpr ref::Addr kFriendlyMeeting = {0x5262a0, 0};  // fastcall aiFriendlyHeroMeeting(hero* current, hero* second)
constexpr ref::Addr kEnterTown = {0x5258b0, 0};   // fastcall aiEnterTown(hero*, town*)
constexpr ref::Addr kDemobilize = {0x4175e0, 0};  // thiscall advManager::demobilizeCurrHero(waiting, draw)
constexpr ref::Addr kBlacksmith = {0x6aaa60, 0};  // g_blacksmithArtifacts: {artifact, ?}[9]
// AI-22 diagnostics: a line in the refusal trace (tools/scripts/refusal_trace.py's build, H3_REFUSE_TRACE).
void TraceMark(const char* text) {
    static const char* path = std::getenv("H3_REFUSE_TRACE");
    if (!path) return;
    if (std::FILE* o = std::fopen(path, "a")) {
        std::fprintf(o, "%s\n", text);
        std::fclose(o);
    }
}

constexpr ref::Addr kConsiderGarrisoning = {0x5256e0, 0};  // fastcall considerGarrisoning(hero*, town*)
constexpr ref::Addr kBuyCreatures = {0x42ba60, 0};  // thiscall type_AI_player::buyCreatures(hero*, town*)
constexpr ref::Addr kBuyMageGuild = {0x42beb0, 0};  // thiscall type_AI_player::buyMageGuild(hero*, town*)
constexpr ref::Addr kBuyArtifacts = {0x525ec0, 0};  // fastcall buyArtifacts(hero*, town*)
constexpr ref::Addr kArrangeForCombat = {0x42db20, 0};  // fastcall aiArrangeArmyForCombat(hero*, hero* enemy; army&)
constexpr ref::Addr kSplitArmy = {0x42dd70, 0};  // fastcall splitArmy(armyGroup*, short index; short limit, short open)

int g_imageDemobilized = 0;
void __fastcall ImageDemobilize(void*, void*, int, int) { ++g_imageDemobilized; }

// H3_ENTER_DEBUG: the current player's resources in the image before aiEnterTown's steps.
void PrintImageResources(const char* step) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(uintptr_t(*At<uint32_t>(nmtest::nm::kActivePlayer)));
    std::printf("      image before %s:", step);
    for (int k = 0; k < 7; ++k) std::printf(" %d", h3mtest::I32At(p + 0x9c + 4 * k));
    std::printf("\n");
}
void __fastcall DebugBuyCreatures(void* ai, void*, void* hero, void* town) {
    PrintImageResources("buyCreatures");
    ref::CallThis<void>(kBuyCreatures, ai, hero, town);
}
void __fastcall DebugBuyMageGuild(void* ai, void*, void* hero, void* town) {
    PrintImageResources("buyMageGuild");
    ref::CallThis<void>(kBuyMageGuild, ai, hero, town);
}
void __fastcall DebugBuyArtifacts(void* hero, void* town) {
    PrintImageResources("buyArtifacts");
    ref::CallFast<void>(kBuyArtifacts, hero, town);
}


// Random artifacts on a hero (hero::equipArtifact into a free slot, the rest into the backpack): no scrolls, no Grail.
void RandomArtifacts(HeroState& h, const h3::game::HeroTables& t, const h3::game::HeroWorld& hw, std::mt19937& r) {
    // The test's own preparation: the image gets the hero's bytes, so no look around with HD+.MapRules here.
    const h3::game::HeroLook quiet{[](const HeroState&) {}};
    const int worn = int(r() % 8);
    for (int k = 0; k < worn; ++k) {
        int32_t id = int32_t(3 + r() % 138);
        if (r() % 6 == 0) id = 0;  // the spellbook
        h3::game::EquipArtifact(h, {id, -1}, -1, t, hw);
    }
    const int packed = r() % 5 == 0 ? int(60 + r() % 5) : int(r() % 6);
    for (int k = 0; k < packed; ++k) h3::game::AddToBackpack(h, {int32_t(7 + r() % 134), -1});
}

}  // namespace

// aiEquipArtifacts of a random hero of the player, and aiSwapArtifacts between two heroes of the player (now and then
// a garrison hero), with random artifacts.
TEST(Diff_AiEquipArtifacts) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the session");
        return;
    }
    Globals globals;
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, equips = 0, swaps = 0, refused = 0, changed = 0, garrisonHeroes = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 9001, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        const int rounds = test::Full() ? 8 : 4;
        for (int round = 0; round < rounds; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) return {};
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) return prep;
            World w;
            MakeWorld(w, s, av, run, game, g, rd, rd.p, globals.oneUse);
            std::vector<int32_t> ids;
            const PlayerState& ps = game.players[size_t(rd.p)];
            for (int k = 0; k < ps.heroCount && k < 8; ++k)
                if (ps.heroes[size_t(k)] >= 0) ids.push_back(ps.heroes[size_t(k)]);
            for (const TownState& t : game.towns)
                if (t.owner == rd.p && t.garrisonHero >= 0) ids.push_back(t.garrisonHero);
            if (ids.empty()) continue;
            for (const int32_t id : ids)
                if (r() % 2) {
                    HeroState& h = game.heroes[size_t(id)];
                    RandomArtifacts(h, s.tables, w.hw, r);
                    nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                }
            h3::adv::EquipWorld ew;
            ew.game = &game;
            ew.artifacts = &av.w;
            ew.heroWorld = &w.hw;
            const int32_t a = ids[r() % ids.size()];
            const int32_t b = ids[r() % ids.size()];
            const bool swap = a != b && r() % 2;
            const std::vector<uint8_t> before(nmtest::HeroAt(g, a), nmtest::HeroAt(g, a) + h3::game::kHeroStateSize);
            int ours = 0;
            if (swap) ours = h3::adv::AiSwapArtifacts(game.heroes[size_t(a)], game.heroes[size_t(b)], ew);
            else ours = h3::adv::AiEquipArtifacts(game.heroes[size_t(a)], ew);
            if (ours != 0) {
                ++refused;
                return std::string("-") + (swap ? "aiSwapArtifacts" : "aiEquipArtifacts") + " not reproduced";
            }
            if (!Guarded([&] {
                    if (swap)
                        ref::CallFast<void>(kSwap, static_cast<void*>(nmtest::HeroAt(g, a)),
                                            static_cast<void*>(nmtest::HeroAt(g, b)));
                    else
                        ref::CallFast<void>(kEquip, static_cast<void*>(nmtest::HeroAt(g, a)));
                }))
                return "round " + std::to_string(round) + " faulted in the image";
            (swap ? swaps : equips) += 1;
            changed += std::memcmp(before.data(), nmtest::HeroAt(g, a), before.size()) != 0;
            const std::string d = rd.Compare(run, 0);
            if (!d.empty())
                return "round " + std::to_string(round) + (swap ? " swap " : " equip ") + std::to_string(a) + "/" +
                       std::to_string(b) + ": " + d;
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d aiEquipArtifacts, %d aiSwapArtifacts (%d changed the hero), %d not "
                "reproduced\n",
                maps0, equips, swaps, changed, refused);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(equips > 30 && swaps > 10 && changed > 20);
    CHECK_EQ(bad, 0);
}

// aiFriendlyHeroMeeting of two heroes of the player (their own or garrison heroes): random artifacts now and then,
// random primary skills (the taker of the creatures), random armies; the whole game state compared.
TEST(Diff_AiFriendlyHeroMeeting) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the session");
        return;
    }
    Globals globals;
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, meetings = 0, refused = 0, changed = 0, garrisonHeroes = 0;
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 9101, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        const int rounds = test::Full() ? 8 : 4;
        for (int round = 0; round < rounds; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) return {};
            std::vector<int32_t> ids;
            const PlayerState& ps = game.players[size_t(rd.p)];
            for (int k = 0; k < ps.heroCount && k < 8; ++k)
                if (ps.heroes[size_t(k)] >= 0) ids.push_back(ps.heroes[size_t(k)]);
            for (const TownState& t : game.towns)
                if (t.owner == rd.p && t.garrisonHero >= 0) ids.push_back(t.garrisonHero);
            if (ids.size() < 2) continue;
            const int32_t a = ids[r() % ids.size()];
            int32_t b = ids[r() % ids.size()];
            if (a == b) b = ids[(std::find(ids.begin(), ids.end(), a) - ids.begin() + 1) % ids.size()];
            for (const int32_t id : {a, b}) {
                HeroState& h = game.heroes[size_t(id)];
                if (r() % 2) for (int8_t& v : h.primarySkill) v = int8_t(r() % 12);
                for (int k = 0; k < 7; ++k)
                    if (r() % 3 == 0) {
                        h.armyTypes[k] = r() % 3 ? -1 : int32_t(r() % h3::game::kCreatureCount);
                        h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : int32_t(1 + r() % 40);
                    }
                nmtest::WriteHero(nmtest::HeroAt(g, id), h);
            }
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) return prep;
            World w;
            MakeWorld(w, s, av, run, game, g, rd, rd.p, globals.oneUse);
            for (const int32_t id : {a, b})
                if (r() % 2) {
                    HeroState& h = game.heroes[size_t(id)];
                    RandomArtifacts(h, s.tables, w.hw, r);
                    nmtest::WriteHero(nmtest::HeroAt(g, id), h);
                }
            h3::adv::EquipWorld ew;
            ew.game = &game;
            ew.artifacts = &av.w;
            ew.heroWorld = &w.hw;
            const std::vector<uint8_t> before(nmtest::HeroAt(g, a), nmtest::HeroAt(g, a) + h3::game::kHeroStateSize);
            if (h3::adv::AiFriendlyHeroMeeting(game, game.heroes[size_t(a)], game.heroes[size_t(b)], rd.cw, ew,
                                               s.tables) != 0) {
                ++refused;
                return std::string("-aiFriendlyHeroMeeting not reproduced");
            }
            if (!Guarded([&] {
                    ref::CallFast<void>(kFriendlyMeeting, static_cast<void*>(nmtest::HeroAt(g, a)),
                                        static_cast<void*>(nmtest::HeroAt(g, b)));
                }))
                return "round " + std::to_string(round) + " faulted in the image";
            ++meetings;
            changed += std::memcmp(before.data(), nmtest::HeroAt(g, a), before.size()) != 0;
            const std::string d = rd.Compare(run, 0);
            if (!d.empty())
                return "round " + std::to_string(round) + " meeting " + std::to_string(a) + "/" + std::to_string(b) +
                       ": " + d;
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d meetings (%d changed the first hero), %d not reproduced\n", maps0, meetings,
                changed, refused);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(meetings > 20 && changed > 10);
    CHECK_EQ(bad, 0);
}

// aiArrangeArmyForCombat (the computer side of a battle with a human, before callManager) of a random hero of the
// player against another hero (or no hero) and its army: random armies (many shooters now and then, every slot full,
// huge stacks for the 16-bit limits), random attack and defense for the heroes' value ratio; then splitArmy alone on
// random armies, indexes, limits (also negative) and open slots. The whole game compared after each.
TEST(Diff_AiArrangeArmyForCombat) {
    if (h3mtest::MapFiles(test::OriginalDir()).empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    if (!av.ok) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the session");
        return;
    }
    Globals globals;
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, arranged = 0, changed = 0, refused = 0, splits = 0, splitRefused = 0, garrisonHeroes = 0;
    int bigCases = 0;  // AI-05 D1: an enemy stack worth more than 2^24 against one shooter stack
    int splitCrafted = 0;  // ... with the counts chosen so the float rounding changes the pieces
    std::map<std::string, int> skipped;
    ForEachMap(s, session, game, 4243, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        const int rounds = test::Full() ? 12 : 6;
        for (int round = 0; round < rounds; ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) return {};
            std::vector<int32_t> ids;
            for (int32_t i = 0; i < int32_t(game.heroes.size()); ++i) ids.push_back(i);
            const int32_t a = ids[r() % ids.size()];
            int32_t b = ids[r() % ids.size()];
            if (a == b) b = (a + 1) % int32_t(ids.size());
            auto randomArmy = [&](HeroState& h) {
                const int kind = int(r() % 4);
                for (int k = 0; k < 7; ++k) {
                    if (kind == 0 && r() % 3 == 0) continue;
                    int32_t type = r() % 4 ? -1 : int32_t(r() % h3::game::kCreatureCount);
                    if (kind >= 2 && r() % 2) type = int32_t(r() % h3::game::kCreatureCount);  // fuller armies
                    if (kind == 3) type = int32_t(r() % h3::game::kCreatureCount);         // every slot
                    h.armyTypes[k] = type;
                    const uint32_t big = r() % 6;
#ifdef H3_HD_STAND
                    // The HD stand: a huge stack one time in four near 32767, 65535 or some 65536 above it
                    // (aiArrangeArmy's 16-bit amount, SoD_SP's FixCreaturesOverflow, HD.TE's two halves of it), from
                    // the same draw; the GOG run keeps its stream.
                    auto huge = [](uint32_t v) {
                        if (v % 4) return int32_t(1 + (v >> 2) % 30000);
                        constexpr int32_t kBase[] = {65528, 32760, 131070, 196600};
                        return int32_t(kBase[(v >> 2) % 4] + (v >> 4) % 16);
                    };
#else
                    auto huge = [](uint32_t v) { return int32_t(1 + v % 30000); };
#endif
                    h.armyCounts[k] = type == -1 ? 0
                                      : big == 0  ? huge(r())
                                      : big == 1  ? int32_t(1 + r() % 4)
                                                  : int32_t(1 + r() % 60);
                }
                for (int8_t& v : h.primarySkill) v = int8_t(r() % 3 ? r() % 20 : r() % 120);
            };
            randomArmy(game.heroes[size_t(a)]);
            randomArmy(game.heroes[size_t(b)]);
            // AI-05 D1 (its own stream): splitArmies stores each enemy stack's count * aiValue to a float before the
            // ratio (GOG 0x42dc0a): one round in three the hero has one shooter stack and the enemy one stack worth
            // more than 2^24, so the float rounding reaches the split limit (short)(5 * value).
            static std::mt19937 bigStream(0x42dc07);
            if (bigStream() % 3 == 0) {
                const auto& table = *av.w.c.creatures;  // (rd.cw is set by Prepare)
                auto pick = [&](bool shooter) {
                    for (;;) {
                        const int32_t t = int32_t(bigStream() % h3::game::kCreatureCount);
                        if (bool(table[size_t(t)].flags & 4) == shooter && table[size_t(t)].aiValue > 900) return t;
                    }
                };
                HeroState& ha = game.heroes[size_t(a)];
                HeroState& hb = game.heroes[size_t(b)];
                for (int k = 0; k < 7; ++k) {
                    ha.armyTypes[k] = hb.armyTypes[k] = -1;
                    ha.armyCounts[k] = hb.armyCounts[k] = 0;
                }
                ha.armyTypes[0] = pick(true);
                ha.armyCounts[0] = int32_t(1 + bigStream() % 200);
                hb.armyTypes[0] = pick(bigStream() % 2 == 0);
                hb.armyCounts[0] = int32_t(20000 + bigStream() % 10000);
                // Every other such round: primary skills 0 on both sides (the combat value ratio 1) and the counts
                // searched so that the split limit (short)(5 * value) differs between the exact product and its
                // float, and the shooter stack's pieces (product / limit, at most 7) differ with it.
                if (bigStream() % 2 == 0) {
                    for (int k = 0; k < 4; ++k) ha.primarySkill[k] = hb.primarySkill[k] = 0;
                    const int32_t enemyValue = table[size_t(hb.armyTypes[0])].aiValue;
                    const int32_t shooterValue = table[size_t(ha.armyTypes[0])].aiValue;
                    const int32_t start = int32_t(20000 + bigStream() % 10000);
                    for (int32_t c = start; c < start + 400000 && c * int64_t(enemyValue) < INT32_MAX; ++c) {
                        const int32_t exact = c * enemyValue;
                        const int16_t l1 = int16_t(5 * exact), l2 = int16_t(5 * int32_t(float(exact)));
                        if (l1 <= 0 || l2 <= 0 || l1 == l2) continue;
                        int32_t found = 0;
                        for (int32_t n = 1; n <= 5000 && !found; ++n) {
                            const int32_t product = shooterValue * n;
                            const int32_t p1 = std::min({product / l1, 7, n}), p2 = std::min({product / l2, 7, n});
                            if (p1 != p2 && std::max(p1, p2) >= 2) found = n;
                        }
                        if (!found) continue;
                        hb.armyCounts[0] = c;
                        ha.armyCounts[0] = found;
                        ++splitCrafted;
                        break;
                    }
                }
                ++bigCases;
            }
            for (const int32_t id : {a, b}) nmtest::WriteHero(nmtest::HeroAt(g, id), game.heroes[size_t(id)]);
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) return prep;
            const bool noEnemyHero = r() % 4 == 0;
            HeroState& h = game.heroes[size_t(a)];
            const HeroState& e = game.heroes[size_t(b)];
            h3::combat::AiArmy enemy;
            for (int k = 0; k < 7; ++k) {
                enemy.types[size_t(k)] = e.armyTypes[k];
                enemy.counts[size_t(k)] = e.armyCounts[k];
            }
            const std::vector<uint8_t> before(nmtest::HeroAt(g, a), nmtest::HeroAt(g, a) + h3::game::kHeroStateSize);
            const HeroState saved = h;
            if (!h3::adv::AiArrangeArmyForCombat(h, noEnemyHero ? nullptr : &e, enemy, rd.cw)) {
                // The original divides by zero here (an empty enemy army: splitArmy's limit 0); not run.
                h = saved;
                ++refused;
                continue;
            }
            if (!Guarded([&] {
                    ref::CallFast<void>(kArrangeForCombat, static_cast<void*>(nmtest::HeroAt(g, a)),
                                        noEnemyHero ? nullptr : static_cast<void*>(nmtest::HeroAt(g, b)),
                                        static_cast<void*>(nmtest::HeroAt(g, b) + 0x91));
                }))
                return "round " + std::to_string(round) + " faulted in the image";
            ++arranged;
            changed += std::memcmp(before.data(), nmtest::HeroAt(g, a), before.size()) != 0;
            std::string d = rd.Compare(run, 0);
            if (!d.empty())
                return "round " + std::to_string(round) + " arrange " + std::to_string(a) + " against " +
                       std::to_string(b) + (noEnemyHero ? " (no hero)" : "") + ": " + d;
            // splitArmy alone on the hero's army (armyGroup at +0x91).
            for (int k = 0; k < 4; ++k) {
                const int32_t index = int32_t(r() % 7);
                if (h.armyTypes[index] == -1) continue;
                const int16_t limit = int16_t(r() % 3 ? int32_t(1 + r() % 2000) : int32_t(r() % 65536) - 32768);
                const int16_t open = int16_t(r() % 9);
                h3::combat::AiArmy army;
                for (int m = 0; m < 7; ++m) {
                    army.types[size_t(m)] = h.armyTypes[m];
                    army.counts[size_t(m)] = h.armyCounts[m];
                }
                const std::optional<int32_t> ours = h3::adv::SplitArmy(army, index, limit, open, rd.cw);
                if (!ours) {
                    ++splitRefused;
                    continue;
                }
                int32_t theirs = 0;
                if (!Guarded([&] {
                        theirs = ref::CallFast<int32_t>(kSplitArmy, static_cast<void*>(nmtest::HeroAt(g, a) + 0x91),
                                                        int32_t(index), int32_t(limit), int32_t(open));
                    }))
                    return "splitArmy faulted in the image";
                for (int m = 0; m < 7; ++m) {
                    h.armyTypes[m] = army.types[size_t(m)];
                    h.armyCounts[m] = army.counts[size_t(m)];
                }
                ++splits;
                if (theirs != *ours) return "splitArmy's result " + std::to_string(theirs) + "/" + std::to_string(*ours);
                d = rd.Compare(run, 0);
                if (!d.empty()) return "splitArmy index " + std::to_string(index) + " limit " + std::to_string(limit) + ": " + d;
            }
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d arrangements (%d changed the army), %d not reproduced; %d splitArmy calls "
                "(%d refused)\n",
                maps0, arranged, changed, refused, splits, splitRefused);
    std::printf("  AI-05 D1: %d rounds with an enemy stack worth more than 2^24 (%d with the pieces changed by the float)\n",
                bigCases, splitCrafted);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(arranged > 20 && changed > 10);
    CHECK(bigCases > 0 && splitCrafted > 0);
    CHECK_EQ(bad, 0);
}

// aiEnterTown of a random hero of the player in a random town (mostly the player's own): random movement, artifacts
// (now and then the Grail), primary and secondary skills, AI values, the capture-town and build-grail victories, the
// difficulty; the town's buildings at random (RandomBuildings), a garrison hero now and then (Randomize).
TEST(Diff_AiEnterTown) {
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
    AddBuildPatches(patches, false);
    patches.Add(kEnterTown, kDemobilize, 0, 0x60c, reinterpret_cast<const void*>(&ImageDemobilize));
    patches.Add(kEnterTown, kCheckEndGame, 0, 0x100, reinterpret_cast<const void*>(&ImageEndGame));
    if (std::getenv("H3_ENTER_DEBUG")) {
        patches.Add(kEnterTown, kBuyCreatures, 0, 0x60c, reinterpret_cast<const void*>(&DebugBuyCreatures));
        patches.Add(kEnterTown, kBuyMageGuild, 0, 0x60c, reinterpret_cast<const void*>(&DebugBuyMageGuild));
        patches.Add(kEnterTown, kBuyArtifacts, 0, 0x60c, reinterpret_cast<const void*>(&DebugBuyArtifacts));
    }
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    {  // g_blacksmithArtifacts as the CRT initializer 0x5c2e20 leaves it (the stand does not run it)
        const h3::adv::TownVisitWorld defaults;
        for (int k = 0; k < 9; ++k) {
            At<int32_t>(kBlacksmith)[2 * k] = defaults.blacksmithArtifacts[size_t(k)];
            At<int32_t>(kBlacksmith)[2 * k + 1] = -1;
        }
    }
    const bool debug = std::getenv("H3_ENTER_DEBUG") != nullptr;
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    int bad = 0, maps0 = 0, visits = 0, refused = 0, own = 0, garrisonHeroes = 0, grails = 0, built = 0, spent = 0;
    int endlessCompared = 0;  // AI-21
    int crashCompared = 0;    // AI-22
    std::map<std::string, int> policyRefusals;  // AI-22: the image returned over memory the port does not hold
    std::map<std::string, int> refusalOutcomes;  // AI-22: refusal -> the image's outcome
    int onEntrance = 0;
    std::mt19937 r22(2222);  // coverage round 22's Fortress visits (their own stream)
    int fortresses = 0;
    std::mt19937 r14(0x525a68);  // uitest14's many-marketplace rounds (their own stream)
    std::mt19937 hackedTypes(0x550360);  // oor-close-hero: town types outside 0..8 (their own stream)
    int hackedRounds = 0, hackedVisits = 0;
    int naturalCases[2] = {}, engineArms[2] = {};  // OORR-Q7-14
    int manyMarketRounds = 0;
    std::array<int, 4> numberCases{};  // BT-Q8-9: another town's number, one past the towns, refused there, elsewhere
    bool hackedNumber = false;
    std::array<int, 5> kinds{};
    std::map<std::string, int> skipped, refusals;
    const int only = std::getenv("H3_ENTER_STEP") ? std::atoi(std::getenv("H3_ENTER_STEP")) : -1;
    ForEachMap(s, session, game, 1777, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        nmtest::CallPatch defPatch(kConvertObject, kDefLoad, 0, 0x43a, reinterpret_cast<const void*>(&FakeDefLoad));
        if (!defPatch.Ok()) return "the DEF patch";
        g_fakeDefMap = s.ls->fm;
        g_fakeDefs.clear();
        const int8_t savedDifficulty = game.difficulty;
        std::string result;
        const int rounds = test::Full() ? 8 : 4;
        for (int round = 0; round < rounds && result.empty(); ++round) {
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            rd.RandomBuildings(r);
            if (r() % 3) {  // mostly the visiting player is the local one
                rd.local = rd.p;
                *At<int32_t>(nmtest::nm::kCurrentPlayer) = rd.p;
            }
            game.difficulty = int8_t(r() % 5);
            g[0x1f6d8] = uint8_t(game.difficulty);
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) {
                result = prep;
                break;
            }
            SetCurrent(g, rd.p);
            const h3::map::RandomObjectsContext objects = h3::adv::PlayObjectsContext(game, run.ctx);
            rd.buy.objects = &objects;
            World w;
            MakeWorld(w, s, av, run, game, g, rd, rd.p, globals.oneUse);
            const PlayerState& ps = game.players[size_t(rd.p)];
            std::vector<int32_t> ids;
            for (int k = 0; k < ps.heroCount && k < 8; ++k) {
                const int32_t id = ps.heroes[size_t(k)];
                bool garrison = false;  // a garrison hero does not move (and is not in the list in the game)
                for (const TownState& t : game.towns) garrison |= t.garrisonHero == id;
                if (id >= 0 && !garrison) ids.push_back(id);
            }
            if (ids.empty() || game.towns.empty()) continue;
            const int32_t hero = ids[r() % ids.size()];
            std::vector<int32_t> ownTowns;
            for (const TownState& t : game.towns)
                if (t.owner == rd.p) ownTowns.push_back(t.number);
            int32_t town =
                !ownTowns.empty() && r() % 5 ? ownTowns[r() % ownTowns.size()] : int32_t(r() % game.towns.size());
            // One case in three: a town of a type drawn among the map's town types (rare types such as the Fortress,
            // whose Cage of Warlords, building 17, the visit buys).
            if (r() % 3 == 0) {
                std::vector<int32_t> types;
                for (const TownState& t : game.towns)
                    if (std::find(types.begin(), types.end(), int32_t(t.type)) == types.end()) types.push_back(t.type);
                const int32_t type = types[r() % types.size()];
                std::vector<int32_t> same;
                for (const TownState& t : game.towns)
                    if (t.type == type && (t.owner == rd.p || ownTowns.empty())) same.push_back(t.number);
                if (same.empty())
                    for (const TownState& t : game.towns)
                        if (t.type == type) same.push_back(t.number);
                town = same[r() % same.size()];
                // Half of those: the type's special building 17 not built yet and allowed (the visit's purchase).
                TownState& ts = game.towns[size_t(town)];
                if (r() % 2 && ts.type < h3::game::kTownTypeCount) {
                    ts.built &= ~h3::game::BuildingBit(17);
                    ts.built |= s.townConsts.requirements[ts.type][17];
                    ts.buildable |= h3::game::BuildingBit(17);
                    ts.builtIncluded = ts.built;
                    for (int b = 0; b < h3::game::kBuildingCount; ++b)
                        if (ts.built & h3::game::BuildingBit(b))
                            ts.builtIncluded |= s.townConsts.included[ts.type * h3::game::kBuildingCount + b];
                    nmtest::WriteTown(g, size_t(town), ts);
                    av.Read(g);  // the valuation world's copy of the towns
                    av.w.heroes = &game.heroes;
                }
            }
            if (r22() % 3 == 0) {
                // Coverage round 22 (its own stream): a Fortress (type 7) of the visiting player with its Cage of
                // Warlords (building 17) buildable - the prerequisites built, not built on this turn, the player
                // rich enough - so that buySpecialBuilding's Fortress arm prices it against the hero's experience
                // (GOG 0x525840..0x525896).
                std::vector<int32_t> forts;
                for (const TownState& t : game.towns)
                    if (t.type == 7 && t.owner == rd.p) forts.push_back(t.number);
                if (!forts.empty()) {
                    town = forts[r22() % forts.size()];
                    TownState& ts = game.towns[size_t(town)];
                    ts.built &= ~h3::game::BuildingBit(17);
                    ts.built |= s.townConsts.requirements[ts.type][17];
                    ts.buildable |= h3::game::BuildingBit(17);
                    ts.builtIncluded = ts.built;
                    for (int b = 0; b < h3::game::kBuildingCount; ++b)
                        if (ts.built & h3::game::BuildingBit(b))
                            ts.builtIncluded |= s.townConsts.included[ts.type * h3::game::kBuildingCount + b];
                    ts.builtThisTurn = 0;
                    nmtest::WriteTown(g, size_t(town), ts);
                    PlayerState& pp = game.players[size_t(rd.p)];
                    for (int k = 0; k < 7; ++k) {
                        pp.resources[size_t(k)] = int32_t(k == 6 ? 20000 + r22() % 100000 : 20 + r22() % 100);
                        nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x9c + 4 * k, uint32_t(pp.resources[size_t(k)]));
                    }
                    av.Read(g);  // the valuation world's copy of the towns
                    av.w.heroes = &game.heroes;
                    ++fortresses;
                }
            }
            // uitest14 (a stream of its own): one round in five, when the map has a Tower or a Dungeon, buyArtifacts
            // alone at it for a player of a hacked save whose town list names that town 11..14 times (its marketplace
            // and artifact merchants built): more than 10 towns with a marketplace, the count capped at 10 (0x525a68).
            bool manyMarkets = false;
            std::vector<int8_t> savedList;
            int8_t savedCount = 0, savedListCount = 0;
            if (r14() % 5 == 0) {
                std::vector<int32_t> markets;
                for (const TownState& t : game.towns)
                    if (t.type == 2 || t.type == 5) markets.push_back(t.number);
                if (!markets.empty()) {
                    town = markets[r14() % markets.size()];
                    TownState& ts = game.towns[size_t(town)];
                    for (const int b : {14, 17}) {
                        ts.built |= h3::game::BuildingBit(b);
                        ts.builtIncluded |= h3::game::BuildingBit(b);
                    }
                    nmtest::WriteTown(g, size_t(town), ts);
                    PlayerState& pp = game.players[size_t(rd.p)];
                    h3::map::PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
                    savedCount = pp.townCount;
                    savedListCount = pt.count;
                    savedList.assign(pt.towns.begin(), pt.towns.end());
                    const int count = 11 + int(r14() % 4);
                    for (int k = 0; k < count; ++k) pt.towns[size_t(k)] = int8_t(town);
                    pt.count = int8_t(count);
                    pp.townCount = int8_t(count);
                    uint8_t* pe = nmtest::PlayerAt(g, rd.p);
                    pe[0x3e] = uint8_t(count);
                    std::memcpy(pe + 0x40, pt.towns.data(), pt.towns.size());
                    av.Read(g);  // the valuation world's copy of the towns
                    av.w.heroes = &game.heroes;
                    manyMarkets = true;
                    ++manyMarketRounds;
                }
            }
            auto restoreTowns = [&] {
                if (!manyMarkets) return;
                PlayerState& pp = game.players[size_t(rd.p)];
                h3::map::PlayerTowns& pt = game.playerTowns[size_t(rd.p)];
                pp.townCount = savedCount;
                pt.count = savedListCount;
                std::copy(savedList.begin(), savedList.end(), pt.towns.begin());
                uint8_t* pe = nmtest::PlayerAt(g, rd.p);
                pe[0x3e] = uint8_t(savedCount);
                std::memcpy(pe + 0x40, pt.towns.data(), pt.towns.size());
                manyMarkets = false;
            };
            HeroState& h = game.heroes[size_t(hero)];
            if (r() % 3 && game.towns[size_t(town)].visitingHero < 0) {
                // Mostly on the town's entrance as in the game (restoreCell, the position, obscureCell on both sides).
                const TownState& t = game.towns[size_t(town)];
                ref::CallThis<void>(kRestore, static_cast<void*>(nmtest::HeroAt(g, hero)));
                std::memcpy(nmtest::HeroAt(g, hero), std::array<int16_t, 3>{int16_t(t.x), int16_t(t.y), int16_t(t.z)}.data(), 6);
                ref::CallThis<void>(kObscure, static_cast<void*>(nmtest::HeroAt(g, hero)), 0x22, hero);
                if (h3::adv::RestoreCell(h, w.sw) != 0) return "-restoreCell";
                h.x = t.x;
                h.y = t.y;
                h.z = t.z;
                if (h3::adv::ObscureCell(h, w.sw) != 0) return "-obscureCell";
                for (size_t k = 0; k < game.towns.size(); ++k) nmtest::WriteTown(g, k, game.towns[k]);
                ++onEntrance;
            }
            h.movement = r() % 4 == 0 ? 0 : int32_t(1 + r() % 2000);
            for (int k = 0; k < 4; ++k) h.primarySkill[k] = int8_t(r() % 8 == 0 ? r() % 120 : r() % 6);
            h.secSkill[7] = int8_t(r() % 4);  // Wisdom
            RandomArtifacts(h, s.tables, w.hw, r);
            if (r() % 6 == 0) h3::game::AddToBackpack(h, {2, -1});  // the Grail
            h.aiExperienceEffectiveness = float(r() % 100) / 10.0f;
            h.aiKnowledgeEffectiveness = r() % 30000;
            h.aiSpellPowerEffectiveness = r() % 30000;
            nmtest::WriteHero(nmtest::HeroAt(g, hero), h);
            if (r() % 5 == 0) {  // a victory condition on this town: capture it, or build the grail
                const TownState& t = game.towns[size_t(town)];
                const uint8_t type = r() % 2 ? 6 : 4;
                const int32_t xyz[3] = {r() % 4 == 0 ? -1 : int32_t(t.x), int32_t(t.y), int32_t(t.z)};
                uint8_t* hdr = g + h3mtest::a::kMapInfo;
                auto set = [&](size_t off, const void* v, size_t len) {
                    std::memcpy(game.map.header.raw.data() + off, v, len);
                    std::memcpy(hdr + off, v, len);
                };
                set(0x30, &type, 1);
                set(0x48, &xyz[0], 4);
                set(0x4c, &xyz[1], 4);
                set(0x50, &xyz[2], 4);
            }
            // oor-close-hero (a stream of its own): one round in four, a hacked save's town type outside 0..8 on a town
            // of the visiting player, nothing to recruit, built on this turn (buyCreatures returns before
            // getBuildableMask, canBuild is false), a hero with moves and a difficulty above 0: aiEnterTown reaches
            // buySiegeEngine with g_blacksmithArtifacts[type] read past the table (GOG 0x525900; the type sign-extended)
            // - the dword there set to a war machine (3..6: the catapult's arm 0x55036f with no catapult worn) or
            // another artifact (siegeArtifactToCreature's -1, 0x550387, the cost from creature row -1).
            struct Hacked {
                int32_t town = -1;
                uint8_t type = 0, builtThisTurn = 0;
                std::array<int16_t, 14> recruits{};
                int32_t* engineAt = nullptr;
                int32_t engineSaved = 0, engineValue = 0;
            } hacked;
            if (hackedTypes() % 4 == 0 && !ownTowns.empty() && game.heroes[size_t(hero)].owner == rd.p) {
                hacked.town = ownTowns[hackedTypes() % ownTowns.size()];
                town = hacked.town;
                TownState& ts = game.towns[size_t(town)];
                hacked.type = ts.type;
                hacked.builtThisTurn = ts.builtThisTurn;
                std::copy(ts.recruits, ts.recruits + 14, hacked.recruits.begin());
                // Half the types 9..18 (TH-Q1: the included rows there run on into the dwelling costs, so the grail
                // and the other buildings are built as the image builds them), the rest 9..255.
                const uint32_t pick = hackedTypes();
                ts.type = uint8_t(9 + ((pick >> 16) % 2 ? pick % 10 : pick % 247));
                // OORR-Q7-14 (its own stream): one hacked round in two takes type 9 or 20 and leaves the dword past
                // the table as the image holds it: type 9 reads GOG 0x6aaa40 (0 here: no war machine, the -1 arm
                // 0x550387), type 20 reads g_marketCount 0x6aaa98, set to 3 as after a count of three markets (the
                // catapult's arm 0x55036f).
                static std::mt19937 naturalTypes(0x55036f);
                const bool natural = naturalTypes() % 2 == 0;
                if (natural) ts.type = naturalTypes() % 2 ? 9 : 20;
                std::fill(ts.recruits, ts.recruits + 14, int16_t(0));
                ts.builtThisTurn = 1;
                nmtest::WriteTown(g, size_t(town), ts);
                av.Read(g);  // the valuation world's copy of the towns
                av.w.heroes = &game.heroes;
                HeroState& hh = game.heroes[size_t(hero)];
                const int32_t engine = hackedTypes() % 3 ? int32_t(3 + hackedTypes() % 4) : int32_t(hackedTypes() % 144);
                for (int slot = 13; slot <= 16; ++slot) hh.bodyArtifacts[slot] = {-1, -1};  // no war machine worn
                if (hh.movement <= 0) hh.movement = int32_t(1 + hackedTypes() % 2000);
                nmtest::WriteHero(nmtest::HeroAt(g, hero), hh);
                hacked.engineAt = At<int32_t>(kBlacksmith) + 2 * int32_t(int8_t(ts.type));
                hacked.engineSaved = *hacked.engineAt;
                if (!natural) {
                    *hacked.engineAt = engine;
                } else if (ts.type == 20) {
                    *hacked.engineAt = 3;  // g_marketCount
                    ++naturalCases[1];
                } else {
                    naturalCases[0] += *hacked.engineAt == 0;
                }
                hacked.engineValue = *hacked.engineAt;
                if (!game.difficulty) {
                    game.difficulty = 1;
                    g[0x1f6d8] = 1;
                }
                ++hackedRounds;
            }
            auto restoreHacked = [&] {
                if (hacked.town < 0) return;
                *hacked.engineAt = hacked.engineSaved;
                TownState& ts = game.towns[size_t(hacked.town)];
                ts.type = hacked.type;
                ts.builtThisTurn = hacked.builtThisTurn;
                std::copy(hacked.recruits.begin(), hacked.recruits.end(), ts.recruits);
                nmtest::WriteTown(g, size_t(hacked.town), ts);
                av.Read(g);
                av.w.heroes = &game.heroes;
                hacked.town = -1;
            };
            RefreshCopies(rd, w.es);
            h3::adv::TownVisitWorld tw;
            // The dwords past g_blacksmithArtifacts as the image holds them (the port models none of those globals).
            tw.blacksmithPastTable = [](int32_t type) -> std::optional<int32_t> { return At<int32_t>(kBlacksmith)[2 * type]; };
            tw.game = &game;
            tw.buy = &rd.buy;
            tw.equip.game = &game;
            tw.equip.artifacts = &av.w;
            tw.equip.heroWorld = &w.hw;
            tw.creatures = &rd.cw;
            tw.ai = &rd.ai;
            tw.level = &rd.lw->lev;
            tw.currentPlayer = rd.p;
            int ourDemobilized = 0;
            tw.demobilize = [&ourDemobilized] {
                ++ourDemobilized;
                return 0;
            };
            tw.playersChanged = [&w, &rd] { RefreshCopies(rd, w.es); };
            // AI-22: giveArtifact's checkForArtifactWin as the turn has it (play/ai_turn.cpp); the image runs its own.
            h3::game::VictoryContext vc;
            vc.own = &rd.oc;
            vc.currentPlayer = rd.p;  // the stand's g_currentPlayer (SetCurrent); g_netLocalGamePos is rd.oc's local
            tw.checkArtifactWin = [&game, &vc] { return h3::game::CheckForArtifactWin(game, vc); };
            rd.Seed(r);
            const int endsBefore = g_imageEnds;
            const int demobilizedBefore = g_imageDemobilized;
            const uint64_t builtBefore = game.towns[size_t(town)].built;
            const int32_t goldBefore = ps.resources[6];
            auto dumpArmy = [&](const char* what, const int32_t* types, const int32_t* counts) {
                if (!debug) return;
                std::printf("    %s:", what);
                for (int k = 0; k < 7; ++k) std::printf(" %d x%d", types[k], counts[k]);
                std::printf("\n");
            };
            if (debug) {
                const TownState& t = game.towns[size_t(town)];
                std::printf("  round %d kind? hero %d town %d type %d owner %d garrison %d; recruits:", round, hero, town,
                            t.type, t.owner, t.garrisonHero);
                for (int k = 0; k < 14; ++k) std::printf(" %d", t.recruits[k]);
                std::printf("; gold %d\n", ps.resources[6]);
                dumpArmy("hero before", h.armyTypes, h.armyCounts);
                dumpArmy("town before", t.garrisonTypes, t.garrisonCounts);
            }
            // The whole visit, or one of its steps on its own.
            int kind = only >= 0 ? only : r() % 2 ? 0 : int(1 + r() % 4);
            if (manyMarkets) kind = 4;  // buyArtifacts alone (uitest14)
            if (hacked.town >= 0) kind = 0;  // the whole visit
            using Part = h3::adv::TownVisitPart;
            const Part parts[4] = {Part::ConsiderGarrisoning, Part::BuyCreatures, Part::BuyMageGuild, Part::BuyArtifacts};
            // BT-Q8-9 (a stream of its own): one visit in six gives the town record a hacked number on both sides
            // (game::townAlreadyBuiltOn reads m_towns[number]): another town's (compared as usual), or one past the
            // towns (towns.size(), 127, 255): ours refuses at townAlreadyBuiltOn (the image not run) or never reads
            // it. Put back at the round's end.
            struct NumberUndo {
                TownState* t = nullptr;
                uint8_t* image = nullptr;
                uint8_t was = 0;
                ~NumberUndo() {
                    if (t) t->number = was, *image = was;
                }
            } numberUndo;
            if (hacked.town < 0 && game.towns.size() > 1) {
                std::mt19937 rn(uint32_t(maps0) * 977u + uint32_t(round) * 31u + uint32_t(visits) * 7u + 0x5253u);
                if (rn() % 6 == 0) {
                    TownState& tt = game.towns[size_t(town)];
                    numberUndo = {&tt, static_cast<uint8_t*>(ImageTown(g, size_t(town))), tt.number};
                    const uint8_t past[3] = {uint8_t(game.towns.size()), 127, 255};
                    const bool inside = rn() % 2 == 0;
                    uint8_t n = inside ? uint8_t((size_t(town) + 1 + rn() % (game.towns.size() - 1)) % game.towns.size())
                                       : past[rn() % 3];
                    if (!inside && n < game.towns.size()) n = 255;
                    tt.number = n;
                    *numberUndo.image = n;
                    ++numberCases[inside ? 0 : 1];
                    hackedNumber = !inside;
                }
            }
            // AI-22: what the original reads unchecked on this visit that the port does not hold (a refusal there is
            // a policy refusal when the image returns): a town number past the towns (m_towns[number] reads the heap
            // after the vector, BT-Q8-9), a town type past the modelled rows 0..18 (the included / cost tables run on
            // into run-time globals; a negative type the globals before them), an owner outside 0..7 (its playerData
            // lies over the world map's heap vectors or past the players).
            const TownState& vt = game.towns[size_t(town)];
            const bool numberPast = size_t(int8_t(vt.number)) >= game.towns.size();
            const bool typePast = int8_t(vt.type) < 0 || int8_t(vt.type) > 18;
            const bool ownerPast = vt.owner < 0 || vt.owner >= 8;
            h3::refusal::Clear();
            TraceMark("-- visit");
            const int visitEndlessBefore = h3::adv::EndlessSwapCount();
            const int ours = kind == 0 ? h3::adv::AiEnterTown(tw, hero, town)
                                       : h3::adv::AiTownVisitPart(tw, parts[kind - 1], hero, town);
            if (hackedNumber && ours != 0 && tw.failedStep && std::strstr(tw.failedStep, "townAlreadyBuiltOn"))
                ++numberCases[2];
            if (hackedNumber && ours != 0 && !(tw.failedStep && std::strstr(tw.failedStep, "townAlreadyBuiltOn")))
                ++numberCases[3];
            if (hackedNumber) hackedNumber = false;
            if (ours != 0) {
                ++refused;
                ++refusals[std::string(hacked.town >= 0 ? "(hacked type) " : "") + (tw.failedStep ? tw.failedStep : "?")];
                if (h3::adv::EndlessSwapCount() != visitEndlessBefore) {
                    // AI-21: a doSwap loop that never ends (a state repeats): the image's step runs with its swap
                    // steps recorded and a time limit (image_timed.h); its loop must repeat through ours' states.
                    void* ih = nmtest::HeroAt(g, hero);
                    void* it = ImageTown(g, size_t(town));
                    void* ai = At<uint8_t>(kAiPlayers) + 0x98 * size_t(game.heroes[size_t(hero)].owner);
                    size_t steps = 0;
                    const std::string d = imagetimed::ProveEndlessSwap(
                        [&] {
                            switch (kind) {
                            case 0: ref::CallFast<void>(kEnterTown, ih, it); break;
                            case 1: ref::CallFast<void>(kConsiderGarrisoning, ih, it); break;
                            case 2: ref::CallThis<void>(kBuyCreatures, ai, ih, it); break;
                            case 3: ref::CallThis<void>(kBuyMageGuild, ai, ih, it); break;
                            default: ref::CallFast<void>(kBuyArtifacts, ih, it); break;
                            }
                        },
                        &steps);
                    restoreHacked();
                    if (!d.empty()) {
                        result = "round " + std::to_string(round) + " step " + std::to_string(kind) + ": " + d;
                        break;
                    }
                    ++endlessCompared;
                    std::printf("  round %d step %d: the original's doSwap loop never ends (compared: %zu steps)\n",
                                round, kind, steps);
                    result = "-the original's swap loop never ends (compared)";
                    break;
                }
                // AI-22: every other refusal runs the image with a time limit and its C++ throws caught
                // (image_timed.h): a throw or a fault is alike by the crash rule; a return is a difference.
                {
                    void* ih = nmtest::HeroAt(g, hero);
                    void* it = ImageTown(g, size_t(town));
                    void* ai = At<uint8_t>(kAiPlayers) + 0x98 * size_t(game.heroes[size_t(hero)].owner);
                    uint32_t stoppedAt = 0;
                    imagetimed::SwapRecorder recorder;  // an endless loop of the image stops at once
                    const imagetimed::Outcome o = imagetimed::CallTimed(
                        [&] {
                            switch (kind) {
                            case 0: ref::CallFast<void>(kEnterTown, ih, it); break;
                            case 1: ref::CallFast<void>(kConsiderGarrisoning, ih, it); break;
                            case 2: ref::CallThis<void>(kBuyCreatures, ai, ih, it); break;
                            case 3: ref::CallThis<void>(kBuyMageGuild, ai, ih, it); break;
                            default: ref::CallFast<void>(kBuyArtifacts, ih, it); break;
                            }
                        },
                        imagetimed::ImageLimitMs(), &stoppedAt);
                    if (throwcatch::g_fault == 0xC00000FD) _resetstkoflw();
                    const uint32_t site = o == imagetimed::Outcome::TimedOut ? stoppedAt
                                          : o == imagetimed::Outcome::Threw  ? throwcatch::g_throwFrom
                                                                             : throwcatch::g_faultAt;
                    char key[160];
                    std::snprintf(key, sizeof key, "%s%s -> the image %s at %08x",
                                  hacked.town >= 0 ? "(hacked type) " : "", tw.failedStep ? tw.failedStep : "?",
                                  imagetimed::OutcomeName(o), o == imagetimed::Outcome::Returned ? 0u : unsigned(site));
                    ++refusalOutcomes[key];
                    TraceMark((std::string("== ") + key).c_str());
                    restoreHacked();
                    // A hacked type's dwelling row (TH-Q1, modelled) naming a creature past the creature table: the
                    // image reads the heap past its traits array (faults compared; a return is a policy refusal).
                    const bool creaturePast =
                        h3::refusal::FirstText().find(h3::adv::kAiCreaturePastTable) != std::string::npos;
                    if (o == imagetimed::Outcome::Returned && (numberPast || typePast || ownerPast || creaturePast)) {
                        ++policyRefusals[numberPast ? "a town number past the towns (heap)"
                                         : typePast ? "a town type past the modelled tables (run-time globals)"
                                         : ownerPast ? "a town owner outside 0..7 (heap vectors)"
                                                     : "a dwelling creature past the creature table (heap)"];
                        result = "-aiEnterTown: ours refused a read the port does not hold (policy)";
                        break;
                    }
                    if (o == imagetimed::Outcome::Returned || o == imagetimed::Outcome::TimedOut ||
                        o == imagetimed::Outcome::EndlessSwap) {
                        result = "round " + std::to_string(round) + " step " + std::to_string(kind) + " hero " +
                                 std::to_string(hero) + " town " + std::to_string(town) + ": ours refused at " +
                                 (tw.failedStep ? tw.failedStep : "?") + " (" + h3::refusal::FirstText() +
                                 "), the image " + imagetimed::OutcomeName(o);
                        break;
                    }
                    ++crashCompared;
                }
                result = "-aiEnterTown: ours refused where the original throws or faults (compared)";
                break;
            }
            game.lastSeed = rd.lw->lev.lastSeed;
            ++kinds[size_t(kind)];
            void* ih = nmtest::HeroAt(g, hero);
            void* it = ImageTown(g, size_t(town));
            void* ai = At<uint8_t>(kAiPlayers) + 0x98 * size_t(game.heroes[size_t(hero)].owner);
            if (!Guarded([&] {
                    switch (kind) {
                    case 0: ref::CallFast<void>(kEnterTown, ih, it); break;
                    case 1: ref::CallFast<void>(kConsiderGarrisoning, ih, it); break;
                    case 2: ref::CallThis<void>(kBuyCreatures, ai, ih, it); break;
                    case 3: ref::CallThis<void>(kBuyMageGuild, ai, ih, it); break;
                    default: ref::CallFast<void>(kBuyArtifacts, ih, it); break;
                    }
                })) {
                result = "round " + std::to_string(round) + " faulted in the image";
                restoreHacked();
                break;
            }
            if (debug) {
                HeroState ih2;
                h3::game::HeroFromBytes(nmtest::HeroAt(g, hero), ih2);
                dumpArmy("hero ours", h.armyTypes, h.armyCounts);
                dumpArmy("hero image", ih2.armyTypes, ih2.armyCounts);
                dumpArmy("town ours", game.towns[size_t(town)].garrisonTypes, game.towns[size_t(town)].garrisonCounts);
                for (int q = 0; q < 8; ++q) {
                    const int32_t* theirs = reinterpret_cast<const int32_t*>(nmtest::PlayerAt(g, q) + 0x9c);
                    if (std::memcmp(theirs, game.players[size_t(q)].resources.data(), 28) == 0) continue;
                    dumpArmy(("resources ours/image of " + std::to_string(q)).c_str(),
                             game.players[size_t(q)].resources.data(), theirs);
                }
                std::printf("    backpack ours %d image %d, artifacts ours:", h.backpackCount, ih2.backpackCount);
                for (int k = 0; k < 19; ++k) std::printf(" %d/%d", h.bodyArtifacts[k].id, ih2.bodyArtifacts[k].id);
                std::printf("\n");
            }
            ++visits;
            own += game.towns[size_t(town)].owner == rd.p;
            grails += (game.towns[size_t(town)].built & h3::game::BuildingBit(26)) &&
                      !(builtBefore & h3::game::BuildingBit(26));
            built += game.towns[size_t(town)].built != builtBefore;
            spent += ps.resources[6] != goldBefore;
            std::string d;
            if (g_imageDemobilized - demobilizedBefore != ourDemobilized) d = "demobilizeCurrHero";
            if (d.empty()) d = rd.Compare(run, g_imageEnds - endsBefore);
            if (!d.empty())
                result = "round " + std::to_string(round) + " step " + std::to_string(kind) + " hero " +
                         std::to_string(hero) + " town " + std::to_string(town) +
                         (hacked.town >= 0 ? " (hacked type)" : "") + ": " + d;
            hackedVisits += hacked.town >= 0;
            if (hacked.town >= 0 && d.empty()) {
                if (hacked.engineValue == 3) ++engineArms[0];
                else if (hacked.engineValue < 3 || hacked.engineValue > 6) ++engineArms[1];
            }
            restoreHacked();
            restoreTowns();
        }
        game.difficulty = savedDifficulty;
        g[0x1f6d8] = uint8_t(savedDifficulty);
        return result;
    });
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::printf("  %d maps after newMap; %d visits (%d of own towns), %d not reproduced; %d towns built on, %d grails, "
                "%d with gold spent\n",
                maps0, visits, own, refused, built, grails, spent);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    std::printf("  heroes on the town's entrance: %d\n", onEntrance);
    std::printf("  steps: whole visits %d, considerGarrisoning %d, buyCreatures %d, buyMageGuild %d, buyArtifacts %d\n",
                kinds[0], kinds[1], kinds[2], kinds[3], kinds[4]);
    for (const auto& e : refusals) std::printf("  refused at: %s: %d\n", e.first.c_str(), e.second);
    std::printf("  endless doSwap refusals compared with the image (AI-21): %d\n", endlessCompared);
    std::printf("  other refusals where the image throws or faults (AI-22): %d\n", crashCompared);
    for (const auto& e : refusalOutcomes) std::printf("    %s: %d\n", e.first.c_str(), e.second);
    for (const auto& e : policyRefusals) std::printf("  policy refusals: %s: %d\n", e.first.c_str(), e.second);
    std::printf("  visits to a Fortress with its Cage of Warlords buildable (cov22) %d\n", fortresses);
    std::printf("  buyArtifacts with more than 10 marketplace towns (uitest14) %d\n", manyMarketRounds);
    std::printf("  oor-close-hero: town types outside 0..8: %d rounds, %d visits compared\n", hackedRounds, hackedVisits);
    std::printf("  OORR-Q7-14: type 9 with the image's 0 past the table %d, type 20 with g_marketCount 3 %d; visits "
                "compared with the catapult's arm %d, with the -1 arm %d\n", naturalCases[0], naturalCases[1],
                engineArms[0], engineArms[1]);
    CHECK(naturalCases[0] > 0 && naturalCases[1] > 0 && engineArms[0] > 0 && engineArms[1] > 0);
    std::printf("  BT-Q8-9: town numbers hacked: another town's %d, past the towns %d (refused at townAlreadyBuiltOn %d, "
                "elsewhere %d)\n", numberCases[0], numberCases[1], numberCases[2], numberCases[3]);
    CHECK(hackedVisits > 0);
    CHECK(numberCases[0] > 0 && numberCases[1] > 0);
    CHECK(visits > 50 && own > 30 && built > 5 && spent > 10);
    CHECK_EQ(bad, 0);
}

// AI-14 (re/tasks/ai.md): type_AI_player::buyCreatures (doSwap with the town's army, doPurchase from the town's
// recruits, then the dwelling the AI would build) of a hero of the round player in one of its towns over a grid: the
// town's type 0..8 x its dwellings (none / the seven basic / basic and upgraded / a random mix with hordes) x the
// population of every level 0 / 1 / 10 / 50 x the Angelic Alliance (none / worn by the hero / worn by another hero of
// the player) x resources poor / rich x the hero's army (one weak stack / seven small random stacks / seven random
// stacks up to 5000) x 2 = 5184 cases, every 16th unless H3_FULL (all), on the sampled maps after newMap (40 per map,
// 80 when full); the difficulty c % 5. The swap part's every step and endless loops are Diff_AiDoSwapSteps'. The whole
// game, g_aiPlayers, the AI block and the RNG trace compared.
TEST(Diff_AiBuyCreaturesGrid) {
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
    AddBuildPatches(patches, false);
    patches.Add(kEnterTown, kDemobilize, 0, 0x60c, reinterpret_cast<const void*>(&ImageDemobilize));
    patches.Add(kEnterTown, kCheckEndGame, 0, 0x100, reinterpret_cast<const void*>(&ImageEndGame));
    if (!session.Ok() || !patches.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    Globals globals;
    {  // g_blacksmithArtifacts as the CRT initializer 0x5c2e20 leaves it (the stand does not run it)
        const h3::adv::TownVisitWorld defaults;
        for (int k = 0; k < 9; ++k) {
            At<int32_t>(kBlacksmith)[2 * k] = defaults.blacksmithArtifacts[size_t(k)];
            At<int32_t>(kBlacksmith)[2 * k + 1] = -1;
        }
    }
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    uint8_t* g = s.ls->g;
    NewMapGame game;
    constexpr int kGrid = 9 * 4 * 4 * 3 * 2 * 3 * 2;
    const int step = test::Full() ? 1 : 16;
    const int perMap = test::Full() ? 80 : 40;
    constexpr int32_t kAlliance = 129;
    int bad = 0, maps0 = 0, cases = 0, next = 0, garrisonHeroes = 0, spent = 0, bought = 0, noTown = 0, noAlliance = 0;
    int alike = 0, hangAlike = 0, cleaned = 0;
    std::map<std::string, int> skipped;
    using h3::game::BuildingBit;
    ForEachMap(s, session, game, 1414, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        nmtest::CallPatch defPatch(kConvertObject, kDefLoad, 0, 0x43a, reinterpret_cast<const void*>(&FakeDefLoad));
        if (!defPatch.Ok()) return "the DEF patch";
        g_fakeDefMap = s.ls->fm;
        g_fakeDefs.clear();
        const int8_t savedDifficulty = game.difficulty;
        std::string result;
        for (int op = 0; op < perMap && next < kGrid && result.empty(); ++op) {
            const int c = next;
            next += step;
            const int type = c % 9, dwellings = c / 9 % 4, popKind = c / 36 % 4, alliance = c / 144 % 3,
                      rich = c / 432 % 2, armyKind = c / 864 % 3;
            Round rd(s, av, game, g);
            if (!rd.Randomize(r, garrisonHeroes)) break;
            game.difficulty = int8_t(c % 5);
            g[0x1f6d8] = uint8_t(game.difficulty);
            const std::string prep = rd.Prepare(r);
            if (!prep.empty()) {
                result = prep;
                break;
            }
            SetCurrent(g, rd.p);
            const h3::map::RandomObjectsContext objects = h3::adv::PlayObjectsContext(game, run.ctx);
            rd.buy.objects = &objects;
            World w;
            MakeWorld(w, s, av, run, game, g, rd, rd.p, globals.oneUse);
            PlayerState& ps = game.players[size_t(rd.p)];
            std::vector<int32_t> ids;
            for (int k = 0; k < ps.heroCount && k < 8; ++k) {
                const int32_t id = ps.heroes[size_t(k)];
                bool garrison = false;
                for (const TownState& t : game.towns) garrison |= t.garrisonHero == id;
                if (id >= 0 && !garrison) ids.push_back(id);
            }
            std::vector<int32_t> ownTowns;
            for (const TownState& t : game.towns)
                if (t.owner == rd.p) ownTowns.push_back(t.number);
            if (ids.empty() || ownTowns.empty()) {
                ++noTown;
                continue;
            }
            const int32_t hero = ids[r() % ids.size()];
            const int32_t town = ownTowns[r() % ownTowns.size()];
            // The town: its type, its dwellings, its population.
            TownState& ts = game.towns[size_t(town)];
            ts.type = uint8_t(type);
            for (int b = 18; b <= 25; ++b) ts.built &= ~BuildingBit(b);  // the hordes
            for (int b = 30; b <= 43; ++b) ts.built &= ~BuildingBit(b);
            if (dwellings >= 1)
                for (int b = 30; b <= 36; ++b) ts.built |= BuildingBit(b);
            if (dwellings >= 2)
                for (int b = 37; b <= 43; ++b) ts.built |= BuildingBit(b);
            if (dwellings == 3) {
                for (int b = 30; b <= 43; ++b)
                    if (r() % 2) ts.built &= ~BuildingBit(b);
                    else ts.built |= BuildingBit(b);
                for (const int b : {18, 19, 24, 25})
                    if (r() % 2) ts.built |= BuildingBit(b);
            }
            ts.buildable |= s.townConsts.allowed[type];
            ts.builtIncluded = ts.built;
            for (int b = 0; b < h3::game::kBuildingCount; ++b)
                if (ts.built & BuildingBit(b)) ts.builtIncluded |= s.townConsts.included[type * h3::game::kBuildingCount + b];
            const int16_t pops[4] = {0, 1, 10, 50};
            for (int16_t& n : ts.recruits) n = pops[popKind];
            ts.builtThisTurn = uint8_t(r() % 4 == 0);
            nmtest::WriteTown(g, size_t(town), ts);
            // The resources.
            for (int k = 0; k < 7; ++k) {
                ps.resources[size_t(k)] = rich ? (k == 6 ? 200000 : 200) : (k == 6 ? int32_t(r() % 600) : int32_t(r() % 3));
                nmtest::Put32(nmtest::PlayerAt(g, rd.p) + 0x9c + 4 * k, uint32_t(ps.resources[size_t(k)]));
            }
            // The hero's army.
            HeroState& h = game.heroes[size_t(hero)];
            for (int k = 0; k < 7; ++k) {
                h.armyTypes[k] = -1;
                h.armyCounts[k] = 0;
            }
            if (armyKind == 0) {
                h.armyTypes[0] = int32_t(2 * (r() % 9) * 7);  // a level-1 creature of some faction
                h.armyCounts[0] = 1;
            } else {
                for (int k = 0; k < 7; ++k) {
                    h.armyTypes[k] = SomeCreature(av.stats, r);
                    h.armyCounts[k] = armyKind == 1 ? int32_t(1 + r() % 20) : int32_t(1 + r() % 5000);
                }
            }
            // With the Angelic Alliance the original's alignment test throws on a creature of no town (bitset::test,
            // GOG 0x434b98): three cases in four take those out of the hero's army and the town's garrison so that the
            // purchase itself is reached; the fourth keeps them (the refusal where the image throws).
            if (alliance && r() % 4) {
                const auto& creatureInfo = *rd.cw.c->creatures;
                auto clean = [&](int32_t* types, int32_t* counts) {
                    for (int k = 0; k < 7; ++k)
                        if (types[k] >= 0 &&
                            (size_t(types[k]) >= creatureInfo.size() || creatureInfo[size_t(types[k])].town == -1)) {
                            types[k] = -1;
                            counts[k] = 0;
                        }
                };
                clean(h.armyTypes, h.armyCounts);
                bool any = false;
                for (int k = 0; k < 7; ++k) any = any || h.armyTypes[k] >= 0;
                if (!any) {
                    h.armyTypes[0] = int32_t(14 * (r() % 9));
                    h.armyCounts[0] = 1;
                }
                if (ts.garrisonHero < 0) {
                    clean(ts.garrisonTypes, ts.garrisonCounts);
                    nmtest::WriteTown(g, size_t(town), ts);
                }
                ++cleaned;
            }
            // The Angelic Alliance: worn by the hero or by another hero of the player.
            for (const int32_t id : ids) {
                HeroState& o = game.heroes[size_t(id)];
                for (int slot = 0; slot < 19; ++slot)
                    if (o.bodyArtifacts[slot].id == kAlliance) h3::game::RemoveArtifact(o, slot, s.tables);
            }
            if (alliance) {
                int32_t wearer = hero;
                if (alliance == 2) {
                    wearer = -1;
                    for (const int32_t id : ids)
                        if (id != hero) wearer = id;
                }
                if (wearer >= 0) {  // its slots and those of its parts emptied first (the war machines, the book kept)
                    HeroState& o = game.heroes[size_t(wearer)];
                    for (int slot = 0; slot < 19; ++slot)
                        if ((slot < 13 || slot == 18) && o.bodyArtifacts[slot].id != -1)
                            h3::game::RemoveArtifact(o, slot, s.tables);
                }
                if (wearer < 0 || !h3::game::EquipArtifact(game.heroes[size_t(wearer)], {kAlliance, -1}, -1, s.tables, w.hw))
                    ++noAlliance;
            }
            for (const int32_t id : ids) nmtest::WriteHero(nmtest::HeroAt(g, id), game.heroes[size_t(id)]);
            av.Read(g);  // the valuation world's copy of the towns
            av.w.heroes = &game.heroes;
            RefreshCopies(rd, w.es);
            h3::adv::TownVisitWorld tw;
            tw.blacksmithPastTable = [](int32_t t) -> std::optional<int32_t> { return At<int32_t>(kBlacksmith)[2 * t]; };
            tw.game = &game;
            tw.buy = &rd.buy;
            tw.equip.game = &game;
            tw.equip.artifacts = &av.w;
            tw.equip.heroWorld = &w.hw;
            tw.creatures = &rd.cw;
            tw.ai = &rd.ai;
            tw.level = &rd.lw->lev;
            tw.currentPlayer = rd.p;
            tw.demobilize = [] { return 0; };
            tw.playersChanged = [&w, &rd] { RefreshCopies(rd, w.es); };
            rd.Seed(r);
            const int endsBefore = g_imageEnds;
            const int32_t goldBefore = ps.resources[6];
            int32_t armyBefore = 0;
            for (int k = 0; k < 7; ++k) armyBefore += h.armyCounts[k];
            const std::string at = "case " + std::to_string(c) + " (type " + std::to_string(type) + ", dwellings " +
                                   std::to_string(dwellings) + ", population " + std::to_string(pops[popKind]) +
                                   ", alliance " + std::to_string(alliance) + (rich ? ", rich" : ", poor") + ", army " +
                                   std::to_string(armyKind) + ") hero " + std::to_string(hero) + " town " +
                                   std::to_string(town);
            const int endlessBefore = h3::adv::EndlessSwapCount();
            const int ours = h3::adv::AiTownVisitPart(tw, h3::adv::TownVisitPart::BuyCreatures, hero, town);
            void* ai = At<uint8_t>(kAiPlayers) + 0x98 * size_t(h.owner);
            if (ours != 0) {
                if (h3::adv::EndlessSwapCount() != endlessBefore) {
                    // AI-21: the swap loop never ends in the original (a state repeats): its call runs with the swap
                    // steps recorded and a time limit (image_timed.h); its loop must repeat through ours' states.
                    size_t steps = 0;
                    const std::string d = imagetimed::ProveEndlessSwap(
                        [&] {
                            ref::CallThis<void>(kBuyCreatures, ai, static_cast<void*>(nmtest::HeroAt(g, hero)),
                                                ImageTown(g, size_t(town)));
                        },
                        &steps);
                    if (!d.empty()) {
                        result = at + ": " + d;
                        break;
                    }
                    if (hangAlike++ < 6)
                        std::printf("  %s: the original's doSwap loop never ends (compared: %zu steps)\n", at.c_str(),
                                    steps);
                    result = "-the original's swap loop never ends (compared)";
                    break;
                }
                // Ours refuses where the original throws (std::out_of_range from a bitset test, uncaught: the game
                // ends) or faults: alike, counted; the map is left (the image's state is half-changed).
                const std::string step = tw.failedStep ? tw.failedStep : "?";
                throwcatch::ThrowCatcher catcher;
                throwcatch::g_throwFrom = 0;
                const uint32_t fault = throwcatch::CallGuarded([&] {
                    ref::CallThis<void>(kBuyCreatures, ai, static_cast<void*>(nmtest::HeroAt(g, hero)),
                                        ImageTown(g, size_t(town)));
                });
                if (fault == 0xC00000FD) _resetstkoflw();  // the image overflowed its stack: the guard page back
                if (fault == 0 && throwcatch::g_throwFrom == 0) {
                    result = at + ": buyCreatures not reproduced at " + step + ", the image went on";
                    break;
                }
                if (alike++ < 12)
                    std::printf("  %s: ours refused at %s, the image %s %08x\n", at.c_str(), step.c_str(),
                                fault ? "faulted" : "threw from", fault ? fault : unsigned(throwcatch::g_throwFrom));
                result = "-ours refused, the image threw or faulted";
                break;
            }
            game.lastSeed = rd.lw->lev.lastSeed;
            if (!Guarded([&] {
                    ref::CallThis<void>(kBuyCreatures, ai, static_cast<void*>(nmtest::HeroAt(g, hero)),
                                        ImageTown(g, size_t(town)));
                })) {
                result = at + ": faulted in the image";
                break;
            }
            ++cases;
            spent += ps.resources[6] != goldBefore;
            int32_t armyAfter = 0;
            for (int k = 0; k < 7; ++k) armyAfter += h.armyCounts[k];
            bought += armyAfter > armyBefore;
            const std::string d = rd.Compare(run, g_imageEnds - endsBefore);
            if (!d.empty()) result = at + ": " + d;
        }
        game.difficulty = savedDifficulty;
        g[0x1f6d8] = uint8_t(savedDifficulty);
        return result;
    });
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::printf("  %d maps after newMap; %d buyCreatures calls of %d grid cases: %d with gold spent, %d armies grown; "
                "%d rounds without a hero and a town, %d Angelic Alliances not worn; %d refusals where the image threw or "
                "faulted, %d endless swap loops; %d Alliance cases without creatures of no town\n",
                maps0, cases, (kGrid + step - 1) / step, spent, bought, noTown, noAlliance, alike, hangAlike,
                cleaned);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(next >= kGrid);
    CHECK(spent > 0 && bought > 0);
    CHECK_EQ(bad, 0);
}
