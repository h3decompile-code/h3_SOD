// Diff test of the adventure AI's creature swapper (h3/adv/ai_creatures.*): type_AI_creature_swapper::doSwap's loop
// stepped on both sides. On the test maps game::newMap runs on both sides (newmap_stand.h) and, with a random
// computer player's world (ai_turn_stand.h), the swapper's steps run on armies of the test saves and on random ones.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai_artifact_stand.h"
#include "difftest/ai_turn_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/throw_catch.h"
#include "h3/adv/ai_creatures.h"
#include "h3/game/creatures.h"
#include "h3/mod/options.h"
#include "test.h"

using namespace h3::map;
using h3mtest::At;
using namespace aiturn;

namespace {

constexpr ref::Addr kDumpExtraCreature = {0x42c5b0, 0};  // thiscall type_AI_creature_swapper::dumpExtraCreature()
constexpr ref::Addr kDoBestSwap = {0x42c280, 0};         // thiscall type_AI_creature_swapper::doBestSwap(bool) -> long

// One doSwap input: the hero's army, the source army, the swapper's morale, improvement and Angelic Alliance.
struct SwapCase {
    h3::combat::AiArmy army, source;
    int16_t morale = 0, improvement = 0;
    uint8_t alliance = 0;
    const char* name = "random";
};

// A call into the image that must throw: its _CxxThrowException is caught by throw_catch.h's stub (the image's own
// SEH frames are not registered); a fault is reported with its code.
constexpr DWORD kCppException = 0xE06D7363;
DWORD g_code = 0;
template <class F>
bool Throws(F f) {
    throwcatch::ThrowCatcher tc;
    throwcatch::g_throwFrom = 0;
    const uint32_t fault = throwcatch::CallGuarded(f);
    g_code = fault ? fault : throwcatch::g_throwFrom ? kCppException : 0;
    return g_code != 0;
}

h3::combat::AiArmy Army(std::initializer_list<std::pair<int32_t, int32_t>> slots) {
    h3::combat::AiArmy a;
    size_t k = 0;
    for (const auto& s : slots) {
        a.types[k] = s.first;
        a.counts[k] = s.second;
        ++k;
    }
    return a;
}

// The armies of the test saves where our doSwap loop did not end.
std::vector<SwapCase> SavedSwapCases() {
    std::vector<SwapCase> v;
    {  // A test save, player 5's hero 138 buying in its town on day 7/1/2 (improvement 396, morale 3, no alliance).
        SwapCase c;
        c.name = "test save hero 138";
        c.army = Army({{41, 16000}, {121, 24000}, {53, 32000}, {132, 8000}, {131, 16000}});
        c.source = Army({{136, 24000}, {65, 32000}});
        c.morale = 3;
        c.improvement = 396;
        v.push_back(c);
    }
    // RUS_Magic Apprentice v 3.4 (Extreme).h3m, a new game: players 2 and 7 value a town event (getSwapValue in
    // aiValueOfEvent's town branch) on day 1; findAllDestinations then refuses every turn.
    {
        SwapCase c;
        c.name = "Magic Apprentice (improvement 326)";
        c.army = Army({{63, 9999}, {67, 3000}, {69, 2000}, {134, 800}, {55, 2222}, {41, 2222}, {65, 4600}});
        c.source = Army({{57, 999}, {56, 999}, {60, 999}, {62, 999}, {58, 999}, {59, 999}, {64, 999}});
        c.improvement = 326;
        v.push_back(c);
    }
    {
        SwapCase c;
        c.name = "Magic Apprentice (improvement 396)";
        c.army = Army({{27, 5000}, {133, 800}, {41, 300}, {132, 700}, {26, 5000}, {95, 1000}, {83, 5000}});
        c.source = Army({{81, 100}, {80, 100}, {79, 100}, {78, 100}, {77, 100}, {76, 100}, {134, 10}});
        c.morale = 3;
        c.improvement = 396;
        v.push_back(c);
    }
    return v;
}

}  // namespace

// type_AI_creature_swapper::doSwap's loop stepped on both sides (the image's doSwap is not called: it would never return
// if the original's loop does not end): the hero's army consolidated, dumpExtraCreature, then doBestSwap(the source has
// more than one stack) round by round while it gains, on the armies of the test saves and on random armies with huge
// stacks (the 32-bit products wrap). After each step the swapper (its alignments, army value increase), both armies and
// the step's value must match. When the image's armies come back to a state they had, the original's loop never ends
// (a test save's player 5 hangs the plain game): our whole loop (AiSwapperLoop) must say endless exactly there, and
// otherwise end in the image's state with the image's sum.
TEST(Diff_AiDoSwapSteps) {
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
    int bad = 0, maps0 = 0, cases = 0, steps = 0, swaps = 0, loops = 0, refused = 0, garrisonHeroes = 0;
    int wholeLoops = 0, imageThrew = 0;
    std::map<std::string, int> skipped;
    int mapsLeft = test::Full() ? 6 : 2;
    ForEachMap(s, session, game, 8111, bad, maps0, skipped, [&](nmtest::MapRun& run, std::mt19937& r) -> std::string {
        (void)run;
        if (mapsLeft <= 0) return {};
        --mapsLeft;
        Round rd(s, av, game, g);
        if (!rd.Randomize(r, garrisonHeroes)) return {};
        const std::string prep = rd.Prepare(r);
        if (!prep.empty()) return prep;
        const auto& creatures = *rd.cw.c->creatures;
        auto pick = [&]() {
            for (;;) {  // not the placeholder slots ("bad1".."bad4", town -1)
                const int32_t t = int32_t(r() % h3::game::kCreatureCount);
                if (creatures[size_t(t)].town != -1 || t < 0x96) return t;
            }
        };
        std::vector<SwapCase> list = SavedSwapCases();
        const int randomCases = test::Full() ? 400 : 120;
        for (int k = 0; k < randomCases; ++k) {
            SwapCase c;
            auto fill = [&](h3::combat::AiArmy& a, bool atLeastOne) {
                const int kind = int(r() % 3);
                for (int m = 0; m < 7; ++m) {
                    const bool used = kind == 2 || (atLeastOne && m == 0) || r() % (kind == 0 ? 3 : 2) == 0;
                    if (!used) continue;
                    int32_t type = pick();
                    if (r() % 4 == 0 && m > 0 && a.types[size_t(m - 1)] != -1) type = a.types[size_t(m - 1)];  // dups
                    a.types[size_t(m)] = type;
                    const uint32_t big = r() % 5;
                    a.counts[size_t(m)] = big == 0   ? int32_t(32000 - r() % 2000)
                                          : big == 1 ? int32_t(1 + r() % 3)
                                                     : int32_t(1 + r() % (r() % 2 ? 60 : 3000));
                }
            };
            fill(c.army, true);
            fill(c.source, r() % 2 == 0);
            c.morale = int16_t(int32_t(r() % 7) - 3);
            c.improvement = int16_t(r() % 3 == 0 ? r() % 400 : r() % 40);
            c.alliance = uint8_t(r() % 5 == 0);
            list.push_back(c);
        }
        for (const SwapCase& c : list) {
            h3::combat::AiArmy army = c.army, source = c.source;
            h3::adv::AiConsolidateArmy(army);
            h3::adv::AiCreatureSwapper ours;
            ours.army = &army;
            ours.adjacent = &source;
            ours.hasAngelicAlliance = c.alliance;
            ours.morale = c.morale;
            ours.improvement = c.improvement;
            // The image's swapper (0x20 bytes) and its two armyGroups (types then counts, 0x38 bytes each).
            alignas(8) uint8_t imgSwapper[0x20] = {};
            alignas(8) uint8_t imgArmies[2][0x38] = {};
            auto put = [](uint8_t* dst, const h3::combat::AiArmy& a) {
                std::memcpy(dst, a.types.data(), 28);
                std::memcpy(dst + 28, a.counts.data(), 28);
            };
            put(imgArmies[0], army);
            put(imgArmies[1], source);
            const uint32_t pa = uint32_t(uintptr_t(imgArmies[0])), pb = uint32_t(uintptr_t(imgArmies[1]));
            std::memcpy(imgSwapper, &pa, 4);
            std::memcpy(imgSwapper + 4, &pb, 4);
            imgSwapper[8] = c.alliance;
            std::memcpy(imgSwapper + 0xa, &c.morale, 2);
            std::memcpy(imgSwapper + 0x1c, &c.improvement, 2);
            ++cases;
            auto compare = [&](const char* step, int round) -> std::string {
                uint8_t mine[2][0x38];
                put(mine[0], army);
                put(mine[1], source);
                std::string where;
                if (std::memcmp(mine[0], imgArmies[0], 0x38) != 0) where = "the hero's army";
                else if (std::memcmp(mine[1], imgArmies[1], 0x38) != 0) where = "the source army";
                else if (std::memcmp(&ours.alignmentCount, imgSwapper + 0xc, 2) != 0) where = "the alignment count";
                else if (std::memcmp(ours.alignments.data(), imgSwapper + 0xe, 10) != 0) where = "the alignments";
                else if (std::memcmp(&ours.armyValueIncrease, imgSwapper + 0x18, 4) != 0) where = "the army value increase";
                if (where.empty()) return {};
                return std::string(c.name) + " case " + std::to_string(cases) + " " + step + " round " +
                       std::to_string(round) + ": " + where;
            };
            if (!h3::adv::AiSwapperDumpExtraCreature(ours, rd.cw)) {
                // Ours refuses where the original throws (bitset::test of a creature of no town with the Angelic
                // Alliance: std::out_of_range, uncaught up to WinMain - the game ends).
                ++refused;
                if (!Throws([&] { ref::CallThis<void>(kDumpExtraCreature, static_cast<void*>(imgSwapper)); }))
                    return std::string(c.name) + " case " + std::to_string(cases) +
                           ": dumpExtraCreature refused, the image went on";
                if (g_code != kCppException) return std::string(c.name) + " dumpExtraCreature: the image faulted";
                ++imageThrew;
                continue;
            }
            if (!Guarded([&] { ref::CallThis<void>(kDumpExtraCreature, static_cast<void*>(imgSwapper)); }))
                return std::string(c.name) + " dumpExtraCreature faulted in the image";
            if (std::string d = compare("dumpExtraCreature", 0); !d.empty()) return d;
            std::vector<std::vector<uint8_t>> seen;
            bool looped = false, ended = false;
            int32_t imageTotal = 0;
            for (int round = 0;; ++round) {
                int32_t armies = 0;
                for (const int32_t t : source.types) armies += t != -1;
                const bool canTakeAll = armies > 1;
                const std::optional<int32_t> v = h3::adv::AiSwapperDoBestSwap(ours, canTakeAll, rd.cw);
                if (!v) {
                    ++refused;
                    if (!Throws([&] {
                            ref::CallThis<int32_t>(kDoBestSwap, static_cast<void*>(imgSwapper), int32_t(canTakeAll));
                        }))
                        return std::string(c.name) + " case " + std::to_string(cases) + " doBestSwap round " +
                               std::to_string(round) + ": refused, the image went on";
                    if (g_code != kCppException) return std::string(c.name) + " doBestSwap: the image faulted";
                    ++imageThrew;
                    break;
                }
                int32_t theirs = 0;
                if (!Guarded([&] {
                        theirs = ref::CallThis<int32_t>(kDoBestSwap, static_cast<void*>(imgSwapper), int32_t(canTakeAll));
                    }))
                    return std::string(c.name) + " doBestSwap faulted in the image";
                ++steps;
                if (theirs != *v)
                    return std::string(c.name) + " case " + std::to_string(cases) + " doBestSwap round " +
                           std::to_string(round) + ": value " + std::to_string(*v) + "/" + std::to_string(theirs);
                if (std::string d = compare("doBestSwap", round); !d.empty()) return d;
                imageTotal = int32_t(uint32_t(imageTotal) + uint32_t(theirs));
                if (*v <= 0) {
                    ended = true;
                    break;
                }
                ++swaps;
                // The image's armies after the round: a state seen before means every later round repeats.
                std::vector<uint8_t> state(imgArmies[0], imgArmies[0] + 2 * 0x38);
                looped = std::find(seen.begin(), seen.end(), state) != seen.end();
                if (looped || round >= 2000) break;
                seen.push_back(state);
            }
            if (!looped && !ended) continue;  // refused (counted) or undecided
            if (looped) {
                ++loops;
                if (std::string(c.name) != "random")
                    std::printf("  %s: the original's doSwap loop never ends (the armies come back to a state)\n",
                                c.name);
            }
            // Our whole loop (AiSwapperLoop: doSwap's / getSwapValue's) on the case from the start: the same end state
            // and sum, or endless where the image's states repeated.
            h3::combat::AiArmy army2 = c.army, source2 = c.source;
            h3::adv::AiConsolidateArmy(army2);
            h3::adv::AiCreatureSwapper whole;
            whole.army = &army2;
            whole.adjacent = &source2;
            whole.hasAngelicAlliance = c.alliance;
            whole.morale = c.morale;
            whole.improvement = c.improvement;
            if (!h3::adv::AiSwapperDumpExtraCreature(whole, rd.cw)) return std::string(c.name) + " dumpExtraCreature again";
            const std::optional<int32_t> total = h3::adv::AiSwapperLoop(whole, rd.cw);
            if (whole.endless != looped)
                return std::string(c.name) + " case " + std::to_string(cases) + ": our loop's endless " +
                       std::to_string(whole.endless) + ", the image's " + std::to_string(looped);
            if (ended) {
                if (!total || *total != imageTotal)
                    return std::string(c.name) + " case " + std::to_string(cases) + ": the loop's sum";
                uint8_t mine[2][0x38];
                put(mine[0], army2);
                put(mine[1], source2);
                if (std::memcmp(mine, imgArmies, sizeof mine) != 0)
                    return std::string(c.name) + " case " + std::to_string(cases) + ": the armies after the loop";
                ++wholeLoops;
            }
        }
        return {};
    });
    std::printf("  %d maps after newMap; %d cases, %d doBestSwap steps (%d swaps), %d loops ended alike, %d endless "
                "loops in both, %d not reproduced (%d where the image throws)\n",
                maps0, cases, steps, swaps, wholeLoops, loops, refused, imageThrew);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(cases > 100 && swaps > 50 && wholeLoops > 100);
    if (h3::mod::Current().hd.aiSwapper) CHECK_EQ(refused, 0);  // HD+'s cure (h3_hdstand with HD+.AiSwapper=1)
    else CHECK(loops > 0 && imageThrew > 0);
    CHECK_EQ(bad, 0);
}
