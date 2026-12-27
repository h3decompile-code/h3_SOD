// Diff test of the computer player's turn values (h3/adv/ai_turn.*): on the test maps game::newMap runs on both sides
// (newmap_stand.h) and, when both hold the same game, philAI::getTurnAIVars(player) runs a few times on both sides
// with a random current player whose heroes get random armies, skills, spells, spell points and artifacts, a random
// difficulty and the AI's resource values at random: aiSetHeroBonuses of each hero (its AI turn values), the average
// artifact value and the attack bonuses must match the image's (and the heroes, which aiGetValueOfArtifact may change,
// and the RNG).
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai_artifact_stand.h"
#include "difftest/hd_army_bias.h"
#include "difftest/newmap_stand.h"
#include "difftest/rng_trace.h"
#include "h3/adv/ai_turn.h"
#include "h3/adv/hero_magic.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using h3::game::HeroState;
using h3mtest::At;

namespace {

constexpr ref::Addr kTurnVars = {0x527e40, 0};      // thiscall philAI::getTurnAIVars(player)
constexpr ref::Addr kHeroGoldCost = {0x67814c, 0};
constexpr ref::Addr kAiPlayers = {0x6929a0, 0};     // g_aiPlayers: 0x98 each, +0x60 the resource values
constexpr ref::Addr kComputerBonus = {0x6604f8, 0};  // float
constexpr ref::Addr kHumanBonus = {0x6604fc, 0};     // float
constexpr ref::Addr kQuarter = {0x64059c, 0}, kThreeQuarters = {0x640598, 0};  // GOG 0x64058c, 0x640588
constexpr uint32_t kDifficulty = 0x1f6d8;

template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int32_t FastCreature(const std::vector<h3::combat::CreatureStats>& stats, std::mt19937& r) {
    for (;;) {
        const int32_t t = int32_t(r() % 145);
        if (stats[size_t(t)].speed > 0) return t;
    }
}

// A caster at random: army, power and knowledge, the magic schools, spells, spell points, a spellbook, artifacts.
void RandomCaster(HeroState& h, const std::vector<h3::combat::CreatureStats>& stats, std::mt19937& r) {
    for (int k = 0; k < 7; ++k) {
        h.armyTypes[k] = r() % 3 == 0 ? -1 : FastCreature(stats, r);
        h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : int32_t(1 + r() % (r() % 4 == 0 ? 500 : 40));
    }
    hdbias::BiasArmy(h.armyTypes, h.armyCounts, 7, r, false);  // the HD stand's H3_HD_ARMY_BIAS (QCoverflow)
    for (int k = 0; k < 4; ++k) h.primarySkill[k] = int8_t(r() % 25);
    h.level = int16_t(1 + r() % 30);
    for (const int skill : {14, 15, 16, 17, 24, 25, 7})  // the schools, Intelligence, Sorcery, Wisdom
        if (r() % 3 == 0) {
            if (h.secSkill[skill] == 0 && h.secSkillCount < 8) h.secSkillPosition[skill] = int8_t(++h.secSkillCount);
            if (h.secSkillPosition[skill] != 0) h.secSkill[skill] = int8_t(1 + r() % 3);
        }
    for (int k = 0; k < 70; ++k) {
        h.learnedSpells[k] = uint8_t(r() % 4 == 0);
        h.availableSpells[k] = uint8_t(h.learnedSpells[k] || r() % 10 == 0);
    }
    h.bodyArtifacts[17] = {r() % 5 ? 0 : -1, -1};  // the spellbook
    for (int k = 0; k < 13; ++k)
        if (r() % 5 == 0) h.bodyArtifacts[k] = {int32_t(7 + r() % 120), -1};
    h.spellPoints = int16_t(r() % 4 == 0 ? r() % 400 : r() % 60);
}

}  // namespace

TEST(Diff_AiTurnVars) {
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    CHECK(*At<float>(kQuarter) == h3::adv::kQuarter);
    CHECK(*At<float>(kThreeQuarters) == h3::adv::kThreeQuarters);
    aitest::ArtifactValueStand av(s.exe, s.tables);
    h3::game::HeroLevelConstants levelConsts;
    if (!av.ok || !h3::game::LoadHeroLevelConstants(s.exe, ref::ExeFor<h3::game::HeroLevelExeData>(), levelConsts)) {
        test::Fail(__FILE__, __LINE__, "the valuation stand");
        return;
    }
    nmtest::Session session(s);
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    nmtest::Saved<float> computerBonus(kComputerBonus), humanBonus(kHumanBonus);
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;

    NewMapGame game;
    int bad = 0, maps0 = 0, calls = 0, refused = 0, heroesValued = 0, withBook = 0, wells = 0, springs = 0;
    std::map<std::string, int> skipped;
    std::map<int, int> difficulties;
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
        std::mt19937 r(uint32_t(mi * 4241 + 9));
        std::string where;
        for (int round = 0; round < 3 && where.empty(); ++round) {
            const int cp = int(r() % 8);
            const int player = r() % 4 == 0 ? int(r() % 8) : cp;
            const PlayerState& ps = game.players[size_t(cp)];
            bool usable = ps.heroCount <= 8;
            for (int i = 0; i < ps.heroCount && i < 8; ++i)
                if (ps.heroes[size_t(i)] < 0 || ps.heroes[size_t(i)] >= h3::game::kHeroCount) usable = false;
            if (!usable) {
                ++skipped["a player's hero list with -1"];
                continue;
            }
            for (int i = 0; i < ps.heroCount; ++i) {
                const int32_t id = ps.heroes[size_t(i)];
                RandomCaster(game.heroes[size_t(id)], av.stats, r);
                nmtest::WriteHero(nmtest::HeroAt(g, id), game.heroes[size_t(id)]);
            }
            for (int p = 0; p < 8; ++p)
                for (int k = 0; k < 7; ++k) {  // g_aiPlayers' resource values (aiGetValueOfArtifact)
                    const double v = k == 6 ? double(1 + r() % 4000) / 1e6 : double(r() % 4000) / 1000.0;
                    std::memcpy(aiPlayers + 0x98 * p + 0x60 + 8 * k, &v, 8);
                }
            game.difficulty = int8_t(r() % 5);
            g[kDifficulty] = uint8_t(game.difficulty);
            ++difficulties[game.difficulty];
            *At<int32_t>(nmtest::nm::kCurrentPlayer) = cp;
            *session.active.p = uint32_t(uintptr_t(nmtest::PlayerAt(g, cp)));

            av.Read(g);
            av.w.heroes = &game.heroes;
            std::vector<h3::adv::HeroUnder> under(game.heroes.size());
            for (size_t i = 0; i < under.size(); ++i)
                under[i] = {game.heroes[i].isVisible, game.heroes[i].objectTypeUnder, game.heroes[i].objectBelowFlag};
            av.w.magicTerrain = [&](const HeroState& hh) {
                return h3::adv::SpecialSpellTerrain(hh, game.map.map.body, game.map.map.objects, under);
            };
            h3::combat::AiCombatWorld cw;
            cw.heroGoldCost = *At<int32_t>(kHeroGoldCost);
            cw.levels = &levelConsts;
            h3::adv::TurnVarsWorld tw;
            tw.artifacts = &av.w;
            tw.combat = &cw;
            tw.heroes = &game.heroes;
            tw.heroCount = ps.heroCount;
            tw.heroIds = ps.heroes;
            tw.difficulty = game.difficulty;
            const uint32_t seed = uint32_t(r());
            ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
            game.rng.Seed(seed);
            if (!h3::adv::GetTurnAIVars(player, tw)) {
                ++refused;
                ++skipped["getTurnAIVars not reproduced"];
                break;  // our heroes may be partly changed
            }
            const bool ran = Guarded([&] { ref::CallThis<void>(kTurnVars, static_cast<void*>(g), player); });
            ++calls;
            if (!ran) {
                where = name + ": round " + std::to_string(round) + " faulted in the image";
                break;
            }
            heroesValued += ps.heroCount;
            for (int i = 0; i < ps.heroCount; ++i) {
                const HeroState& h = game.heroes[size_t(ps.heroes[size_t(i)])];
                withBook += h.bodyArtifacts[17].id == 0;
                wells += h.aiExtraSpellPointsEffectiveness != 0;
                springs += h.aiDoubleSpellPointsEffectiveness != 0;
            }
            std::string d;
            float theirsAvg;
            std::memcpy(&theirsAvg, nmtest::PlayerAt(g, cp) + 0x164, 4);
            if (theirsAvg != tw.turnValueOfAvgArtifact)
                d = "average artifact value " + std::to_string(theirsAvg) + "/" + std::to_string(tw.turnValueOfAvgArtifact);
            if (d.empty() && (*At<float>(kComputerBonus) != tw.attackComputerBonus ||
                              *At<float>(kHumanBonus) != tw.attackHumanBonus))
                d = "attack bonuses";
            if (d.empty()) d = nmtest::CompareHeroes(g, game.heroes);
            if (d.empty() && !rngtrace::SameRng(h3mtest::o::kRand, game.rng)) d = "RNG";
            if (!d.empty())
                where = name + ": round " + std::to_string(round) + " player " + std::to_string(player) + "/" +
                        std::to_string(cp) + ": " + d;
        }
        if (!where.empty()) fail(where);
    }
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::printf("  %d maps after newMap; %d calls, %d heroes valued (%d with a spellbook, %d wells, %d springs), %d not "
                "reproduced\n",
                maps0, calls, heroesValued, withBook, wells, springs, refused);
    for (const auto& e : difficulties) std::printf("  difficulty %d: %d\n", e.first, e.second);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    CHECK(calls > 50);
    CHECK(heroesValued > 50 && withBook > 20 && wells > 10 && springs > 10);
    CHECK(difficulties.size() == 5);
    CHECK_EQ(bad, 0);
}

// philAI::getTurnAIVars over a hacked hero count (re/notes/oor-player-lists.md): the current player's numHeroes set to
// 9..33 (or past, or negative) after newMap. The original's loop values heroes[k] for every k below the count: past
// the list the record's next dwords (+0x28 the tavern heroes, ... +0x88), here set to hero ids (or -1 at random: the
// original faults on the NULL hero, ours refuses). Ours reads them through map::PlayerHeroAt from the record source
// (the image's record as the stand wrote it). Every hero record, the turn values and the RNG must match.
TEST(Diff_OorPlayerLists_AiTurnVars) {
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
    if (!session.Ok()) {
        test::Fail(__FILE__, __LINE__, "the call patches");
        return;
    }
    nmtest::Saved<float> computerBonus(kComputerBonus), humanBonus(kHumanBonus);
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;
    static const int kCounts[] = {9, 10, 11, 12, 13, 16, 20, 26, 32, 33, 34, 50, 127, -1, -8, -128};

    NewMapGame game;
    int bad = 0, maps0 = 0, compared = 0, nullRefused = 0, unknown = 0, past = 0;
    const size_t step = test::Full() ? 1 : 3;
    for (size_t mi = 0; mi < maps.size(); mi += step) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(true).empty()) continue;
        ++maps0;
        std::mt19937 r(uint32_t(mi * 7919 + 5));
        for (int round = 0; round < 3; ++round) {
            const int cp = int(r() % 8);
            const int player = r() % 4 == 0 ? int(r() % 8) : cp;
            const PlayerState& ps = game.players[size_t(cp)];
            bool usable = ps.heroCount >= 0 && ps.heroCount <= 8;
            for (int i = 0; usable && i < ps.heroCount; ++i)
                usable = ps.heroes[size_t(i)] >= 0 && ps.heroes[size_t(i)] < h3::game::kHeroCount;
            if (!usable) continue;
            // The heroes on the map (the players' lists): a hero of the pool stands nowhere, and its magic ground is
            // another out-of-range case (not this test's).
            std::vector<int32_t> onMap;
            for (const PlayerState& q : game.players)
                for (int i = 0; i < q.heroCount && i < 8; ++i)
                    if (q.heroes[size_t(i)] >= 0 && q.heroes[size_t(i)] < h3::game::kHeroCount) onMap.push_back(q.heroes[size_t(i)]);
            if (onMap.empty()) continue;
            // The record with the hacked count: the list as it is, the dwords past it hero ids (or -1).
            uint8_t* e = nmtest::PlayerAt(g, cp);
            h3::map::PlayerRecordBytes saved{}, rec{};
            std::memcpy(saved.data(), e, saved.size());
            rec = saved;
            const int count = kCounts[r() % std::size(kCounts)];
            const bool withNull = r() % 3 == 0;
            for (uint32_t off = 0x08 + 4 * uint32_t(ps.heroCount); off < 0x8c; off += 4) {
                const int32_t id = withNull && r() % 6 == 0 ? -1 : onMap[r() % onMap.size()];
                std::memcpy(rec.data() + off, &id, 4);
            }
            rec[1] = uint8_t(count);
            std::memcpy(e, rec.data(), 0x8c);
            bool nullInList = false;
            for (int k = 0; k < count && k < h3::map::kHeroSlotsReadable; ++k) {
                int32_t id;
                std::memcpy(&id, rec.data() + 8 + 4 * k, 4);
                if (id < 0) nullInList = true;
                else if (k >= ps.heroCount) {
                    RandomCaster(game.heroes[size_t(id)], av.stats, r);
                    nmtest::WriteHero(nmtest::HeroAt(g, id), game.heroes[size_t(id)]);
                }
            }
            for (int p = 0; p < 8; ++p)
                for (int k = 0; k < 7; ++k) {
                    const double v = k == 6 ? double(1 + r() % 4000) / 1e6 : double(r() % 4000) / 1000.0;
                    std::memcpy(aiPlayers + 0x98 * p + 0x60 + 8 * k, &v, 8);
                }
            game.difficulty = int8_t(r() % 5);
            g[kDifficulty] = uint8_t(game.difficulty);
            *At<int32_t>(nmtest::nm::kCurrentPlayer) = cp;
            *session.active.p = uint32_t(uintptr_t(nmtest::PlayerAt(g, cp)));
            av.Read(g);
            av.w.heroes = &game.heroes;
            std::vector<h3::adv::HeroUnder> under(game.heroes.size());
            for (size_t i = 0; i < under.size(); ++i)
                under[i] = {game.heroes[i].isVisible, game.heroes[i].objectTypeUnder, game.heroes[i].objectBelowFlag};
            av.w.magicTerrain = [&](const HeroState& hh) {
                return h3::adv::SpecialSpellTerrain(hh, game.map.map.body, game.map.map.objects, under);
            };
            h3::combat::AiCombatWorld cw;
            cw.heroGoldCost = *At<int32_t>(kHeroGoldCost);
            cw.levels = &levelConsts;
            h3::adv::TurnVarsWorld tw;
            tw.artifacts = &av.w;
            tw.combat = &cw;
            tw.heroes = &game.heroes;
            tw.currentPlayer = cp;
            tw.heroCount = int8_t(count);
            std::memcpy(tw.heroIds.data(), rec.data() + 8, 32);  // the list's empty slots got ids too
            tw.difficulty = game.difficulty;
            const h3::map::ScopedPlayerRecordSource source([&rec, cp](int q, h3::map::PlayerRecordBytes& out) {
                if (q != cp) return false;
                out = rec;
                return true;
            });
            const uint32_t seed = uint32_t(r());
            ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
            game.rng.Seed(seed);
            const bool ours = h3::adv::GetTurnAIVars(player, tw);
            past += count > 8;
            std::string d;
            if (!ours && count > h3::map::kHeroSlotsReadable) {
                ++unknown;  // the loop may reach the shipyards' vector: the image is not run
            } else if (!ours) {
                // A -1 slot: the original's hero -1 is the record laid over game+0x2118e (the last players' records,
                // the town vector) and aiSetHeroBonuses writes into it - ours refuses, the image is not run (it would
                // change the stand's records).
                ++nullRefused;
                if (!nullInList) d = "ours refused without a -1 in the list";
            } else {
                const bool ran = Guarded([&] { ref::CallThis<void>(kTurnVars, static_cast<void*>(g), player); });
                if (!ran) {
                    d = "the image faulted, ours ran";
                } else {
                    ++compared;
                    float theirsAvg;
                    std::memcpy(&theirsAvg, e + 0x164, 4);
                    if (theirsAvg != tw.turnValueOfAvgArtifact)
                        d = "average artifact value " + std::to_string(theirsAvg) + "/" +
                            std::to_string(tw.turnValueOfAvgArtifact);
                    if (d.empty() && (*At<float>(kComputerBonus) != tw.attackComputerBonus ||
                                      *At<float>(kHumanBonus) != tw.attackHumanBonus))
                        d = "attack bonuses";
                    if (d.empty()) d = nmtest::CompareHeroes(g, game.heroes);
                    if (d.empty() && !rngtrace::SameRng(h3mtest::o::kRand, game.rng)) d = "RNG";
                }
            }
            std::memcpy(e, saved.data(), saved.size());
            if (!d.empty() && bad++ < 8)
                test::Fail(__FILE__, __LINE__, name + ": round " + std::to_string(round) + " numHeroes " +
                                                   std::to_string(count) + ": " + d);
            if (!ours || !d.empty()) break;  // the heroes may differ now
        }
    }
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::printf("  %d maps; %d calls with a count past the list; %d equal, %d refused at a -1 slot, %d refused past "
                "+0x8b\n", maps0, past, compared, nullRefused, unknown);
    CHECK(compared > 5);
    CHECK_EQ(bad, 0);
}
