// Diff tests of the in-game hero (h3/game/hero_state.*) and the new-game setup around the map reader
// (h3/map/game_setup.*): hero::hero, hero::initialize, game::setupOrigData and the first hero loop of game::newMap,
// plus their callees on their own (giveSS, giveArtifact and the artifact helpers, getMobility, setRandomHeroArmies).
// The image runs its own functions on the records of a game object made by the game's constructor, with the trait
// tables its own loaders read; our side uses our loaders on the same files. Every comparison is field by field over
// the whole 0x492-byte record (the biography by content) and of the RNG state afterwards (one more rand on each side).
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/hero_stand.h"
#include "difftest/throw_catch.h"
#include "difftest/rng_trace.h"
#include "h3/adv/ai_start_turn.h"
#include "h3/core/refusal.h"
#include "h3/adv/economy.h"
#include "h3/adv/new_day.h"
#include "h3/game/town_state.h"
#include "h3/map/game_memory.h"
#include "h3/map/game_setup.h"
#include "h3/map/player_record.h"
#include "h3/play/game_state.h"
#include "h3/map/newmap_recruits.h"
#include "h3/town/town_rules.h"
#include "test.h"

using namespace h3::game;
using namespace herotest;
using h3mtest::At;
using h3mtest::Ptr;
using h3mtest::U32At;
using h3mtest::VcStr;

namespace {

// The RNG state after a comparison: one more rand on each side.
bool SameRng(h3::Random& rng) { return rngtrace::SameRng(hs::kRand, rng); }

void Seed(h3::Random& rng, uint32_t seed) {
    ref::CallCdecl<void>(hs::kSrand, seed);
    rng.Seed(seed);
}

// Runs the image's game::newMap up to the end of its first hero loop: the instruction after the loop is patched to
// the function's epilogue (POP EDI/ESI/EBX, MOV ESP,EBP, POP EBP, RET 0x10) for the call.
bool ImageNewMapLoop(uint8_t* g) {
    uint8_t* site = At<uint8_t>(uint32_t(hs::kNewMap) + hs::kNewMapLoopEnd);
    static const uint8_t kExpect[10] = {0x8B, 0x45, 0x14, 0xC6, 0x83, 0x34, 0xF6, 0x01, 0x00, 0x08};
    uint8_t code[sizeof kExpect];
    cov::ReadCode(uint32_t(uintptr_t(site)), code, sizeof code);
    if (std::memcmp(code, kExpect, sizeof kExpect) != 0) return false;
    static const uint8_t kReturn[9] = {0x5F, 0x5E, 0x5B, 0x8B, 0xE5, 0x5D, 0xC2, 0x10, 0x00};
    uint8_t saved[sizeof kReturn];
    std::memcpy(saved, site, sizeof saved);
    std::memcpy(site, kReturn, sizeof kReturn);
    ref::CallThis<void>(hs::kNewMap, static_cast<void*>(g), static_cast<void*>(nullptr), static_cast<void*>(nullptr),
                        static_cast<void*>(nullptr), -1);
    std::memcpy(site, saved, sizeof saved);
    const bool flag = *At<int32_t>(hs::kNewMapFlag) == 1;  // newMap sets it before the loop
    *At<int32_t>(hs::kNewMapFlag) = 0;
    return flag;
}

// Our side of a comparison over all 156 heroes: fails (at most 5 messages) and counts the bad heroes.
int CompareHeroes(uint8_t* g, const std::vector<HeroState>& ours, const char* what, int& reported) {
    int bad = 0;
    for (int i = 0; i < kHeroCount; ++i) {
        const std::string d = DiffHero(HeroAt(g, i), ours[size_t(i)]);
        if (d.empty()) continue;
        ++bad;
        if (reported++ < 5) test::Fail(__FILE__, __LINE__, std::string(what) + ", hero " + std::to_string(i) + ": " + d);
    }
    return bad;
}

// Where each field of OrigData lives in the image.
struct OrigSlot {
    const char* name;
    size_t offset;  // in OrigData
    uint8_t* image;
    size_t size;
};
std::vector<OrigSlot> OrigSlots(uint8_t* g) {
    using h3::map::OrigData;
    uint8_t* adv = const_cast<uint8_t*>(Ptr(At<uint8_t>(hs::kAdvManager)));
    std::vector<OrigSlot> v = {
        {"gameWon", offsetof(OrigData, gameWon), At<uint8_t>(hs::kGameWon), 1},
        {"grailFinder", offsetof(OrigData, grailFinder), At<uint8_t>(hs::kGrailFinder), 4},
        {"monthType", offsetof(OrigData, monthType), At<uint8_t>(hs::kMonthType), 4},
        {"monthCreature", offsetof(OrigData, monthCreature), At<uint8_t>(hs::kMonthCreature), 4},
        {"weekType", offsetof(OrigData, weekType), At<uint8_t>(hs::kWeekType), 4},
        {"weekCreature", offsetof(OrigData, weekCreature), At<uint8_t>(hs::kWeekCreature), 4},
        {"advManager20c", offsetof(OrigData, advManager20c), adv + 0x20c, 1},
        {"lobbyHeroes", offsetof(OrigData, lobbyHeroes), At<uint8_t>(hs::kLobby), 32},
        {"unk1f454", offsetof(OrigData, unk1f454), g + 0x1f454, 2},
        {"name1f4d5", offsetof(OrigData, name1f4d5), g + 0x1f4d5, 0x15f},
        {"isDead", offsetof(OrigData, isDead), g + 0x1f636, 8},
        {"day", offsetof(OrigData, day), g + 0x1f63e, 2},
        {"week", offsetof(OrigData, week), g + 0x1f640, 2},
        {"month", offsetof(OrigData, month), g + 0x1f642, 2},
        {"grailX", offsetof(OrigData, grailX), g + 0x1f690, 2},
        {"grailY", offsetof(OrigData, grailY), g + 0x1f692, 2},
        {"grailZ", offsetof(OrigData, grailZ), g + 0x1f694, 1},
        {"grail1f695", offsetof(OrigData, grail1f695), g + 0x1f695, 1},
        {"grailPresent", offsetof(OrigData, grailPresent), g + 0x1f696, 1},
        {"isCheater", offsetof(OrigData, isCheater), g + 0x1f69c, 1},
        {"obeliskCount", offsetof(OrigData, obeliskCount), g + 0x4e3e8, 1},
        {"obeliskVisited", offsetof(OrigData, obeliskVisited), g + 0x4e3e9, 48},
        {"visitedCartographers", offsetof(OrigData, visitedCartographers), g + 0x4e372, 3},
    };
    for (size_t k = 0; k < 8; ++k) v.push_back({"unk1f644", offsetof(OrigData, unk1f644) + k, g + 0x1f644 + 4 * k, 1});
    return v;
}

// The image's ScenarioState parts setupOrigData writes, from ours (setups without the biography bytes, the biography
// through the image's string).
void PutScenario(uint8_t* g, const h3::map::ScenarioState& s) {
    using h3::map::kBiographyOffset;
    using h3::map::kHeroSetupSize;
    for (int i = 0; i < kHeroCount; ++i) {
        uint8_t* e = g + hs::kSetups + size_t(i) * kHeroSetupSize;
        const uint8_t* m = s.Setup(i);
        std::memcpy(e, m, kBiographyOffset);
        std::memcpy(e + kBiographyOffset + 16, m + kBiographyOffset + 16, kHeroSetupSize - kBiographyOffset - 16);
        PutVcStr(e + kBiographyOffset, s.biographies[size_t(i)]);
    }
    std::memcpy(g + hs::kHeroOwner, s.heroOwner.data(), s.heroOwner.size());
    std::memcpy(g + hs::kHiredBy, s.heroMayBeHiredBy.data(), 4 * s.heroMayBeHiredBy.size());
    std::memcpy(g + hs::kDisabledShrines, s.disabledShrines.data(), s.disabledShrines.size());
    std::memcpy(g + hs::kDisabledSpells, s.disabledSpells.data(), s.disabledSpells.size());
}
std::string DiffScenario(const uint8_t* g, const h3::map::ScenarioState& s) {
    using h3::map::kBiographyOffset;
    using h3::map::kHeroSetupSize;
    for (int i = 0; i < kHeroCount; ++i) {
        const uint8_t* e = g + hs::kSetups + size_t(i) * kHeroSetupSize;
        const uint8_t* m = s.Setup(i);
        for (size_t k = 0; k < kHeroSetupSize; ++k)
            if ((k < kBiographyOffset || k >= kBiographyOffset + 16) && e[k] != m[k])
                return "setup " + std::to_string(i) + " +" + std::to_string(k);
        if (VcStr(e + kBiographyOffset) != s.biographies[size_t(i)]) return "setup biography " + std::to_string(i);
    }
    if (std::memcmp(g + hs::kHeroOwner, s.heroOwner.data(), s.heroOwner.size()) != 0) return "heroOwner";
    if (std::memcmp(g + hs::kHiredBy, s.heroMayBeHiredBy.data(), 4 * s.heroMayBeHiredBy.size()) != 0) return "hiredBy";
    if (std::memcmp(g + hs::kDisabledShrines, s.disabledShrines.data(), s.disabledShrines.size()) != 0) return "shrines";
    if (std::memcmp(g + hs::kDisabledSpells, s.disabledSpells.data(), s.disabledSpells.size()) != 0) return "spells";
    return {};
}

// genrltxt.txt line 12 as the image has it.
std::string ImageGeneralLine(int line) {
    const uint8_t* res = Ptr(At<uint8_t>(hs::kGeneralText));
    if (!res) return {};
    const uint8_t* lines = Ptr(res + 0x20);
    const char* p = reinterpret_cast<const char*>(Ptr(lines + 4 * line));
    return p ? p : "";
}
}  // namespace

// The field table covers the record (the biography apart), the constants equal the image's.
TEST(Diff_HeroState_Layout) {
    uint32_t at = 0;
    for (const HeroField& f : HeroFields()) {
        if (at == kHeroBiographyOffset) at += 16;
        if (f.offset != at) test::Fail(__FILE__, __LINE__, std::string("field ") + f.name + " is not at the expected offset");
        at = f.offset + f.size;
    }
    CHECK_EQ(at, uint32_t(kHeroStateSize));
    CHECK(std::memcmp(At<void>(hs::kOne), &kOne, 4) == 0);
    CHECK(std::memcmp(At<void>(hs::kIntelligenceSpec), &kIntelligenceSpecialty, 4) == 0);
    CHECK(std::memcmp(At<void>(hs::kLogisticsPerLevel), &kLogisticsPerLevel, 4) == 0);
    CHECK(std::memcmp(At<void>(hs::kLighthouseMask), kLighthouseMask, 8) == 0);
    for (int n = 0; n < 16; ++n) {
        int bits = 0;
        for (int k = 0; k < 4; ++k) bits += (n >> k) & 1;
        CHECK_EQ(int(At<int8_t>(hs::kNibbleBits)[n]), bits);
    }
    CHECK_EQ(*At<char>(hs::kEmptyString), '\0');
    h3::res::ExeImage exe;
    if (!exe.Open(ref::ExePath())) SKIP("no exe");
    const HeroExeData data = ref::ExeFor<HeroExeData>();
    HeroConstants c;
    CHECK(LoadHeroConstants(exe, data, c));
    CHECK(std::memcmp(At<void>(data.intelligence - 512), c.intelligence, sizeof c.intelligence) == 0);
    CHECK(std::memcmp(At<void>(data.logistics - 512), c.logistics, sizeof c.logistics) == 0);
    CHECK(std::memcmp(At<void>(data.artifactPrimary), c.artifactPrimary, sizeof c.artifactPrimary) == 0);
    CHECK(std::memcmp(At<void>(data.creatureUpgrades), c.creatureUpgrades, sizeof c.creatureUpgrades) == 0);
    std::printf("  %zu fields; intelligence %g %g %g %g, logistics %g %g %g %g\n", HeroFields().size(),
                double(c.intelligence[128]), double(c.intelligence[129]), double(c.intelligence[130]),
                double(c.intelligence[131]), double(c.logistics[128]), double(c.logistics[129]), double(c.logistics[130]),
                double(c.logistics[131]));
}

// hero::hero (on zeroed memory, as the game constructor runs it for the 156 records) gives HeroState{}.
TEST(Diff_HeroState_Construct) {
    uint8_t* g = NewGame();
    int bad = 0, reported = 0;
    std::vector<HeroState> ours(kHeroCount);
    bad += CompareHeroes(g, ours, "hero::hero", reported);
    CHECK_EQ(bad, 0);
}

// hero::initialize for all 156 heroes from random records, many seeds, the installed tables.
TEST(Diff_HeroState_Initialize) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    const HeroTables t = s.Tables();
    std::mt19937 r(11);
    h3::Random rng;
    int bad = 0, reported = 0, runs = 0, rngBad = 0;
    for (uint32_t seed = 0; seed < 48; ++seed) {
        for (int i = 0; i < kHeroCount; ++i) {
            HeroState h = RandomHero(r);
            uint8_t* e = HeroAt(s.g, i);
            WriteHero(e, h);
            const uint32_t rs = seed * 7919u + uint32_t(i) * 104729u;
            Seed(rng, rs);
            ref::CallThis<void>(hs::kInitialize, static_cast<void*>(e), int32_t(i));
            InitializeHero(h, int16_t(i), t, rng);
            ++runs;
            const std::string d = DiffHero(e, h);
            if (!d.empty()) {
                ++bad;
                if (reported++ < 5) test::Fail(__FILE__, __LINE__, "hero " + std::to_string(i) + ": " + d);
            }
            if (!SameRng(rng)) ++rngBad;
        }
    }
    const HeroState h0 = ReadHero(HeroAt(s.g, 0));
    std::printf("  %d runs; hero 0: class %d, spell points %d, aggressiveness %.6f, primary %d/%d/%d/%d\n", runs,
                h0.heroClass, h0.spellPoints, double(h0.aiAggressiveness), h0.primarySkill[0], h0.primarySkill[1],
                h0.primarySkill[2], h0.primarySkill[3]);
    CHECK_EQ(bad, 0);
    CHECK_EQ(rngBad, 0);
}

// game::setupOrigData from random state: everything it writes (OrigData, the hero setups, owners, availability,
// disabled spells and shrines, the 156 heroes) and the RNG.
TEST(Diff_HeroState_SetupOrigData) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    const HeroTables t = s.Tables();
    std::vector<uint8_t> adv(0x400, 0);  // advManager: setupOrigData clears its byte +0x20c
    uint32_t* advSlot = At<uint32_t>(hs::kAdvManager);
    const uint32_t savedAdv = *advSlot;
    *advSlot = uint32_t(uintptr_t(adv.data()));
    const std::string line12 = s.st.gen && s.st.gen->text.Count() > 12 ? s.st.gen->text.Line(12) : std::string();
    CHECK(line12 == ImageGeneralLine(12));
    std::mt19937 r(21);
    h3::Random rng;
    int bad = 0, reported = 0;
    for (int round = 0; round < 6; ++round) {
        h3::map::ScenarioState sc;
        for (uint8_t& b : sc.heroSetups) b = uint8_t(r());
        for (std::string& bio : sc.biographies) bio = r() % 2 ? std::string() : RandomText(r, 30);
        for (uint8_t& o : sc.heroOwner) o = uint8_t(r());
        for (int32_t& m : sc.heroMayBeHiredBy) m = int32_t(r());
        for (uint8_t& b : sc.disabledShrines) b = uint8_t(r());
        for (uint8_t& b : sc.disabledSpells) b = uint8_t(r());
        PutScenario(s.g, sc);
        h3::map::OrigData d;
        uint8_t* raw = reinterpret_cast<uint8_t*>(&d);
        for (size_t k = 0; k < sizeof d; ++k) raw[k] = uint8_t(r());
        for (const OrigSlot& slot : OrigSlots(s.g)) std::memcpy(slot.image, raw + slot.offset, slot.size);
        std::vector<HeroState> heroes(kHeroCount);
        for (int i = 0; i < kHeroCount; ++i) {
            heroes[size_t(i)] = RandomHero(r);
            WriteHero(HeroAt(s.g, i), heroes[size_t(i)]);
        }
        Seed(rng, 1000u + uint32_t(round));
        // The visited kinds of objects and the keymasters of the last game: left as they are, or cleared by HD+'s link
        // on the function (a run on the HD stand with HD+.MapRules).
        constexpr size_t kInfoFlags = 0x4e344, kKeymasters = 0x4e364;
        auto game = std::make_unique<h3::map::NewMapGame>();
        for (uint8_t& b : game->visits.infoFlags) b = uint8_t(0x40 + round);
        for (uint8_t& b : game->visits.keymasters) b = uint8_t(0x80 + round);
        std::memcpy(s.g + kInfoFlags, game->visits.infoFlags.data(), game->visits.infoFlags.size());
        std::memcpy(s.g + kKeymasters, game->visits.keymasters.data(), game->visits.keymasters.size());
        ref::CallThis<void>(hs::kSetupOrigData, static_cast<void*>(s.g));
        h3::map::ApplyOrigData(d, *game);
        if (std::memcmp(s.g + kInfoFlags, game->visits.infoFlags.data(), game->visits.infoFlags.size()) != 0 ||
            std::memcmp(s.g + kKeymasters, game->visits.keymasters.data(), game->visits.keymasters.size()) != 0) {
            ++bad;
            if (reported++ < 5) test::Fail(__FILE__, __LINE__, "setupOrigData: the last game's visits");
        }
        h3::map::SetupOrigData(sc, heroes, d, line12, t, rng);
        for (const OrigSlot& slot : OrigSlots(s.g))
            if (std::memcmp(slot.image, raw + slot.offset, slot.size) != 0) {
                ++bad;
                if (reported++ < 5) test::Fail(__FILE__, __LINE__, std::string("setupOrigData: ") + slot.name);
            }
        const std::string sd = DiffScenario(s.g, sc);
        if (!sd.empty()) {
            ++bad;
            if (reported++ < 5) test::Fail(__FILE__, __LINE__, "setupOrigData: " + sd);
        }
        bad += CompareHeroes(s.g, heroes, "setupOrigData", reported);
        if (!SameRng(rng)) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "setupOrigData: RNG state");
        }
    }
    *advSlot = savedAdv;
    std::printf("  6 rounds; genrltxt line 12 has %zu bytes\n", line12.size());
    CHECK_EQ(bad, 0);
}

// The first hero loop of game::newMap (the image runs newMap itself, stopped after the loop) on heroes after
// hero::initialize and on random game states (owners, boats, skills, artifacts), in random worlds (the map kind before
// newMap sets it, difficulty, players, lighthouses, towns, the campaign case of hero 45).
TEST(Diff_HeroState_NewMap) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    const HeroTables t = s.Tables();
    std::mt19937 r(31);
    h3::Random rng;
    int bad = 0, reported = 0, rounds = 0, notModelled = 0, machines = 0, boats = 0, campaign45 = 0;
    for (int round = 0; round < 48; ++round) {
        HeroWorld w = RandomWorld(r);
        if (round % 4 == 1) {
            w.campaign = true;
            w.bigCampaignIndex = r() % 2 ? 14 : int32_t(r() % 20);
            w.campaignMapIndex = int8_t(r() % 3);
            if (w.bigCampaignIndex == 14 && w.campaignMapIndex != 0) ++campaign45;
        }
        WorldBuffers wb;
        PutWorld(s.g, w, wb);
        const bool init = round % 2 == 0;
        std::vector<HeroState> heroes(kHeroCount);
        for (int i = 0; i < kHeroCount; ++i) {
            heroes[size_t(i)] = init ? RandomHero(r) : GameHero(r, true);
            WriteHero(HeroAt(s.g, i), heroes[size_t(i)]);
        }
        Seed(rng, 5000u + uint32_t(round));
        if (init)
            for (int i = 0; i < kHeroCount; ++i) {
                ref::CallThis<void>(hs::kInitialize, static_cast<void*>(HeroAt(s.g, i)), int32_t(i));
                InitializeHero(heroes[size_t(i)], int16_t(i), t, rng);
            }
        if (!ImageNewMapLoop(s.g)) {
            test::Fail(__FILE__, __LINE__, "newMap: the patch site or the flag");
            break;
        }
        if (!h3::map::NewMapHeroes(heroes, t, w, rng)) {
            ++notModelled;
            continue;
        }
        ++rounds;
        for (const HeroState& h : heroes) {
            if (h.bodyArtifacts[13].id == 4 || h.bodyArtifacts[15].id == 6) ++machines;
            if ((h.flags >> 18) & 1) ++boats;
        }
        bad += CompareHeroes(s.g, heroes, init ? "newMap after initialize" : "newMap on game states", reported);
        if (!SameRng(rng)) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "newMap: RNG state, round " + std::to_string(round));
        }
        ClearWorld(s.g);
    }
    std::printf("  %d rounds x 156 heroes (%d not modelled); war machines %d, in a boat %d, campaign hero 45 rounds %d\n",
                rounds, notModelled, machines, boats, campaign45);
    CHECK_EQ(notModelled, 0);
    CHECK_EQ(bad, 0);
}

// Random hero, class, specialty and creature tables and movement globals (within the ranges the tables can have:
// skills NONE or twice the same, levels up to 5, no spellbook, starting spell -1, war machines and -1 in the troops,
// troop ranges in any order, names up to 20 bytes, aggressiveness 0/huge/inf, creature towns -1..8): hero::initialize
// and the newMap loop for all 156 heroes.
TEST(Diff_HeroState_Synthetic) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    std::mt19937 r(41);
    h3::Random rng;
    int bad = 0, reported = 0, rounds = 0;
    for (int round = 0; round < 24; ++round) {
        SyntheticTables st(r, s);
        TablePointer p1(hs::kHeroInfoPtr, st.heroes.data()), p2(hs::kClassPtr, st.classes.data()),
            p3(hs::kSpecPtr, st.specs.data()), p4(hs::kCreaturesPtr, st.creatures.data());
        const HeroTables t = st.Tables(s.Tables());
        HeroWorld w = RandomWorld(r);
        WorldBuffers wb;
        PutWorld(s.g, w, wb);
        std::vector<HeroState> heroes(kHeroCount);
        for (int i = 0; i < kHeroCount; ++i) {
            heroes[size_t(i)] = RandomHero(r);
            WriteHero(HeroAt(s.g, i), heroes[size_t(i)]);
        }
        Seed(rng, 9000u + uint32_t(round));
        for (int i = 0; i < kHeroCount; ++i) {
            ref::CallThis<void>(hs::kInitialize, static_cast<void*>(HeroAt(s.g, i)), int32_t(i));
            InitializeHero(heroes[size_t(i)], int16_t(i), t, rng);
        }
        bad += CompareHeroes(s.g, heroes, "synthetic initialize", reported);
        if (!ImageNewMapLoop(s.g)) {
            test::Fail(__FILE__, __LINE__, "newMap: the patch site or the flag");
            break;
        }
        if (!h3::map::NewMapHeroes(heroes, t, w, rng)) {
            test::Fail(__FILE__, __LINE__, "synthetic newMap: not modelled");
            ++bad;
            continue;
        }
        ++rounds;
        bad += CompareHeroes(s.g, heroes, "synthetic newMap", reported);
        if (!SameRng(rng)) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "synthetic: RNG state, round " + std::to_string(round));
        }
        ClearWorld(s.g);
    }
    std::printf("  %d rounds x 156 heroes\n", rounds);
    CHECK_EQ(bad, 0);
}

// hero::getMobility directly: random game states of heroes (owners 0..7 too, boats, the speed cheat, stables, skill
// levels, movement artifacts and combinations) in random worlds, with the installed tables and with synthetic creature,
// specialty and movement tables; upgradedCreatureType for every creature.
TEST(Diff_HeroState_Movement) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    std::mt19937 r(51);
    int bad = 0, runs = 0, boats = 0, ai = 0, cheats = 0;
    auto run = [&](const HeroTables& t, int count) {
        for (int c = 0; c < kCreatureCount; ++c) {
            const int32_t theirs = ref::CallFast<int32_t>(hs::kUpgrade, c);
            if (theirs != CreatureUpgrade(c, t) && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "upgradedCreatureType " + std::to_string(c));
        }
        for (int it = 0; it < count; ++it) {
            const HeroWorld w = RandomWorld(r);
            WorldBuffers wb;
            PutWorld(s.g, w, wb);
            HeroState h = GameHero(r, true);
            // Every 7th: a Navigation level past expert (a hacked map): m_sea[] read past the table (SeaMovement).
            static constexpr int8_t kNavigation[] = {4, 5, 6, 7, 8, -1, -5, -21, -22};
            if (it % 7 == 3) h.secSkill[5] = kNavigation[size_t(it / 7) % std::size(kNavigation)];
            uint8_t* e = HeroAt(s.g, int(r() % kHeroCount));
            WriteHero(e, h);
            const int32_t theirs = ref::CallThis<int32_t>(hs::kMobility, static_cast<void*>(e));
            const std::optional<int32_t> ours = CalcMaxMovement(h, t, w);
            ++runs;
            if ((h.flags >> 18) & 1) ++boats;
            if (h.flags & 0x1000000u) ++cheats;
            if (h.owner >= 0 && h.owner < 6 && !w.players[size_t(h.owner)].isHuman && w.difficulty > 2) ++ai;
            if (!ours || *ours != theirs) {
                if (bad++ < 5)
                    test::Fail(__FILE__, __LINE__, "getMobility: image " + std::to_string(theirs) + ", ours " +
                                                       (ours ? std::to_string(*ours) : std::string("none")));
            }
        }
        ClearWorld(s.g);
    };
    run(s.Tables(), 20000);
    for (int round = 0; round < 4; ++round) {
        SyntheticTables st(r, s);
        TablePointer p3(hs::kSpecPtr, st.specs.data()), p4(hs::kCreaturesPtr, st.creatures.data());
        run(st.Tables(s.Tables()), 5000);
    }
    std::printf("  %d runs: in a boat %d, speed cheat %d, AI bonus %d\n", runs, boats, cheats, ai);
    CHECK_EQ(bad, 0);
}

// The artifact and skill helpers directly on random game states of heroes without an owner 0..7: giveArtifact (body,
// backpack, Titan's Thunder, combinations, spells), canEquipArtifactInEmptySlot for every slot and -1,
// isWieldingArtifact, updateSpellList and giveSS; with the installed artifact tables and with synthetic ones (positions,
// combinations, parts, spell flags, slot positions), in random worlds (map kind).
TEST(Diff_HeroState_Artifacts) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    std::mt19937 r(61);
    int bad = 0, runs = 0;
    int results[4] = {};
    auto run = [&](const HeroTables& t, int count) {
        for (int it = 0; it < count; ++it) {
            HeroWorld w = RandomWorld(r);
            w.mines.clear();
            w.towns.clear();
            WorldBuffers wb;
            PutWorld(s.g, w, wb);
            HeroState h = GameHero(r, false);
            uint8_t* e = HeroAt(s.g, int(r() % kHeroCount));
            WriteHero(e, h);
            std::string what;
            bool same = true;
            switch (it % 5) {
            case 0: {
                HeroArtifact art{int32_t(r() % kArtifactCount), -1};
                if (art.id == 1) art.extra = int32_t(r() % kHeroSpellCount);
                else if (r() % 2) art.extra = int32_t(r());
                if (r() % 8 == 0) art.id = 135;
                const uint8_t theirs = ref::CallThis<uint8_t>(hs::kGiveArtifact, static_cast<void*>(e), static_cast<void*>(&art), 0, 0);
                const GiveArtifactResult ours = GiveArtifact(h, art, t, w);
                ++results[int(ours)];
                same = ours != GiveArtifactResult::NotModelled &&
                       (theirs != 0) == (ours == GiveArtifactResult::Body || ours == GiveArtifactResult::Backpack);
                what = "giveArtifact " + std::to_string(art.id);
                break;
            }
            case 1: {
                const int id = int(r() % kArtifactCount), slot = int(r() % 20) - 1;
                const uint8_t theirs = ref::CallThis<uint8_t>(hs::kCanEquip, static_cast<void*>(e), id, slot);
                same = (theirs != 0) == CanPlaceArtifact(h, id, slot, t, w);
                what = "canEquip " + std::to_string(id) + " slot " + std::to_string(slot);
                break;
            }
            case 2: {
                const int id = int(r() % kArtifactCount);
                const uint8_t theirs = ref::CallThis<uint8_t>(hs::kWielding, static_cast<void*>(e), id);
                same = (theirs != 0) == WearsArtifact(h, id, t);
                what = "isWielding " + std::to_string(id);
                break;
            }
            case 3:
                ref::CallThis<void>(hs::kUpdateSpells, static_cast<void*>(e));
                UpdateAvailableSpells(h, t);
                what = "updateSpellList";
                break;
            default: {
                const int skill = int(r() % kSecondarySkillCount), increase = int(int8_t(r()));
                const int theirs = ref::CallThis<int>(hs::kGiveSS, static_cast<void*>(e), skill, increase);
                same = theirs == LearnSecondarySkill(h, skill, increase);
                what = "giveSS " + std::to_string(skill) + " +" + std::to_string(increase);
                break;
            }
            }
            ++runs;
            const std::string d = DiffHero(e, h);
            if (!same || !d.empty()) {
                if (bad++ < 5) test::Fail(__FILE__, __LINE__, what + (same ? "" : ": result") + " " + d);
            }
        }
        ClearWorld(s.g);
    };
    run(s.Tables(), 20000);
    for (int round = 0; round < 6; ++round) {
        SyntheticArtifacts sa(r, s);
        TablePointer p1(hs::kArtifactsPtr, sa.arts.data()), p2(hs::kArtSlotsPtr, sa.slots.data()),
            p3(hs::kCombosPtr, sa.combos.data());
        run(sa.Tables(s.Tables()), 4000);
    }
    std::printf("  %d runs; giveArtifact: none %d, body %d, backpack %d, not modelled %d\n", runs, results[0], results[1],
                results[2], results[3]);
    CHECK_EQ(bad, 0);
}

// ADV-F09: hero::updateSpellList with a spell scroll whose spell is past 0..69 (a hacked map's scroll): the unchecked
// m_availableSpells[spell] = 1 writes the byte at +0x430 + spell of the contiguous records of game::m_heroes - the
// hero's later fields or another hero's record, before or after it - and, outside the records, the game object's byte
// there (past hero 155's record the tail from m_heroAvailability: heroOwner, ...; before hero 0's the player records).
// The tables are bound to the game as the game path binds them (map::BindHeroRecords, the App's). All 156 records on
// both sides, compared whole after every call; a write outside them compares the game's byte there (set to the same
// random value on both sides first). A byte the game model does not hold (heap pointers, the biographies' VC6
// strings) is refused on our side and the original is not called for it. The visitor's and the written record are
// made anew after each call: a byte written into another hero's artifact id would send that hero's next
// updateSpellList past the artifact tables.
TEST(Diff_HeroState_ScrollPastSpells) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    std::mt19937 r(909);
    h3::map::NewMapGame game;
    game.heroes.assign(kHeroCount, HeroState{});
    std::vector<HeroState>& heroes = game.heroes;
    const auto resync = [&] {
        for (int i = 0; i < kHeroCount; ++i) {
            heroes[size_t(i)] = GameHero(r, true);
            WriteHero(HeroAt(s.g, i), heroes[size_t(i)]);
        }
    };
    resync();
    HeroTables t = s.Tables();
    h3::map::BindHeroRecords(t, game);
    h3::map::GameMemory mem(game);
    constexpr int32_t kScroll = 1;  // the spell scroll artifact
    constexpr int64_t kAvailable = 0x430, kBiography = kHeroBiographyOffset, kBiographyBytes = 16;
    std::vector<int32_t> spells;
    for (int32_t sp = 70; sp <= 1000; sp += 7) spells.push_back(sp);
    for (int32_t sp : {70, 71, 0x61, 0x62, 0x63, 192, 0x492, 0x492 * 3 + 5, 0xe245, -1, -2, -0x45, -0x430, -0x431, -0x492,
                       -0x492 * 7})
        spells.push_back(sp);
    int bad = 0, runs = 0, refused = 0, others = 0, intoGame = 0;
    for (int32_t sp : spells) {
        for (int rep = 0; rep < 4; ++rep) {
            // The last repetition takes the first or the last hero: its write leaves the records sooner.
            const int i = rep < 3 ? int(r() % kHeroCount) : sp < 0 ? 0 : kHeroCount - 1;
            HeroState& h = heroes[size_t(i)];
            const int slot = int(r() % 19);
            h.bodyArtifacts[slot] = HeroArtifact{kScroll, sp};
            uint8_t* e = HeroAt(s.g, i);
            WriteHero(e, h);
            const int64_t total = int64_t(i) * kHeroStateSize + kAvailable + sp;
            const int64_t at = ((total % kHeroStateSize) + kHeroStateSize) % kHeroStateSize;
            const bool past = total < 0 || total >= int64_t(kHeroCount) * kHeroStateSize;
            const int64_t gameOff = int64_t(kGameHeroes) + total;
            // The game's byte there, the same random value on both sides; not held: refused.
            bool outside = past ? !mem.Held(gameOff) : (at >= kBiography && at < kBiography + kBiographyBytes);
            if (past && !outside) {
                const uint8_t v = uint8_t(r() % 2 ? 0 : r());
                if (mem.PutU8(gameOff, v)) s.g[gameOff] = v;
                else outside = true;
            }
            h3::refusal::Clear();
            if (!outside) ref::CallThis<void>(hs::kUpdateSpells, static_cast<void*>(e));
            UpdateAvailableSpells(h, t);
            const bool noted = h3::refusal::Count() > 0;
            ++runs;
            if (outside) {
                ++refused;
                if (!noted && bad++ < 5) test::Fail(__FILE__, __LINE__, "spell " + std::to_string(sp) + ": not refused");
                resync();
                continue;
            }
            if (noted && bad++ < 5) test::Fail(__FILE__, __LINE__, "spell " + std::to_string(sp) + ": refused");
            if (past) {
                ++intoGame;
                const std::optional<uint8_t> ours = mem.U8(gameOff);
                if ((!ours || *ours != s.g[gameOff]) && bad++ < 5)
                    test::Fail(__FILE__, __LINE__, "spell " + std::to_string(sp) + " hero " + std::to_string(i) +
                                                       ": game+" + std::to_string(gameOff) + " ours " +
                                                       (ours ? std::to_string(*ours) : "unheld") + ", image " +
                                                       std::to_string(s.g[gameOff]));
            } else if (total / kHeroStateSize != i) {
                ++others;
            }
            for (int k = 0; k < kHeroCount; ++k) {
                const std::string d = DiffHero(HeroAt(s.g, k), heroes[size_t(k)]);
                if (!d.empty() && bad++ < 5)
                    test::Fail(__FILE__, __LINE__, "spell " + std::to_string(sp) + " hero " + std::to_string(i) +
                                                       " slot " + std::to_string(slot) + ": record " + std::to_string(k) + " " + d);
            }
            if (bad) {
                resync();
                continue;
            }
            heroes[size_t(i)] = GameHero(r, true);
            WriteHero(HeroAt(s.g, i), heroes[size_t(i)]);
            if (!past) {
                const int64_t k = total / kHeroStateSize;
                heroes[size_t(k)] = GameHero(r, true);
                WriteHero(HeroAt(s.g, int(k)), heroes[size_t(k)]);
            }
        }
    }
    std::printf("  %d runs: refused %d, into another record %d, into the game past the records %d\n", runs, refused,
                others, intoGame);
    CHECK_EQ(bad, 0);
    CHECK(intoGame > 0);
}

namespace {
namespace wr {
constexpr ref::Addr kSetWeeklyRecruits = {0x4c8110, 0x4c8210};  // thiscall game::setWeeklyRecruits(player)
constexpr ref::Addr kGetNewHeroId = {0x4bb2a0, 0x4bb3b0};       // thiscall game::getNewHeroId(player, class, bool, class)
constexpr ref::Addr kRemoveBackpack = {0x4e2fc0, 0x4e2cc0};     // thiscall hero::removeBackpackArtifact(short)
constexpr ref::Addr kResourceModePtr = {0x69928c, 0x6982b4};    // int*
constexpr uint32_t kTownType = 0x1f6b0, kTutorial = 0x1f69d, kDay = 0x1f640;
}  // namespace wr

// A random tavern state on both sides: heroes (mostly free, a few owned or in a tavern), who may hire whom, the
// players' town types (sometimes −1 or Conflux), tavern slots (empty or holding a hero), the tutorial flag and day,
// the resource mode and mapKind.
struct TavernCase {
    std::vector<HeroState> heroes;
    h3::map::ScenarioState sc;
    h3::map::RecruitWorld rw;
    HeroWorld w;
};
TavernCase RandomTavern(std::mt19937& r, uint8_t* g, const HeroTables& t, WorldBuffers& wb) {
    TavernCase c;
    c.w = RandomWorld(r);
    c.w.mines.clear();
    c.w.towns.clear();
    PutWorld(g, c.w, wb);
    const uint32_t fill = r() % 4;  // how many heroes are taken (3: all)
    for (int i = 0; i < kHeroCount; ++i) {
        HeroState h = GameHero(r, false);
        h.heroClass = r() % 40 == 0 ? int32_t(r() % 18) : (*t.heroes)[size_t(i)].heroClass;
        h.primarySkill[3] = int8_t(r() % 8 == 0 ? r() : r() % 20);
        h.id = r() % 30 == 0 ? int32_t(r() % kHeroCount) : i;
        c.heroes.push_back(h);
        WriteHero(HeroAt(g, i), h);
        const uint32_t k = r() % 10;
        c.sc.heroOwner[size_t(i)] = fill == 3 ? 0x40 : k < 6 + fill ? 0xFF : (k == 9 ? 0x40 : uint8_t(r() % 8));
        c.sc.heroMayBeHiredBy[size_t(i)] = r() % 4 ? 0xFF : int32_t(r() & 0xFF);
        g[hs::kHeroOwner + size_t(i)] = c.sc.heroOwner[size_t(i)];
        Put32(g + hs::kHiredBy + 4 * size_t(i), uint32_t(c.sc.heroMayBeHiredBy[size_t(i)]));
    }
    for (int p = 0; p < 8; ++p) {
        c.rw.townType[size_t(p)] = r() % 12 == 0 ? -1 : int32_t(r() % 9);
        Put32(g + wr::kTownType + 4 * size_t(p), uint32_t(c.rw.townType[size_t(p)]));
        for (int k = 0; k < 2; ++k) {
            c.rw.recruits[size_t(p)][size_t(k)] = r() % 3 ? -1 : int32_t(r() % kHeroCount);
            Put32(g + hs::kPlayers + 0x168 * size_t(p) + 0x28 + 4 * size_t(k), uint32_t(c.rw.recruits[size_t(p)][size_t(k)]));
        }
    }
    c.rw.resourceMode = r() % 2 ? 2 : 3;
    c.rw.tutorial = r() % 8 == 0;
    c.rw.day = uint16_t(r() % 4);
    g[wr::kTutorial] = c.rw.tutorial ? 1 : 0;
    std::memcpy(g + wr::kDay, &c.rw.day, 2);
    int* mode = *At<int*>(wr::kResourceModePtr);
    *mode = c.rw.resourceMode;
    return c;
}

std::string CompareTavern(uint8_t* g, const TavernCase& c) {
    for (int i = 0; i < kHeroCount; ++i) {
        const std::string d = DiffHero(HeroAt(g, i), c.heroes[size_t(i)]);
        if (!d.empty()) return "hero " + std::to_string(i) + ": " + d;
        if (g[hs::kHeroOwner + size_t(i)] != c.sc.heroOwner[size_t(i)]) return "heroOwner " + std::to_string(i);
    }
    for (int p = 0; p < 8; ++p)
        for (int k = 0; k < 2; ++k)
            if (I32(g + hs::kPlayers + 0x168 * size_t(p) + 0x28 + 4 * size_t(k)) != c.rw.recruits[size_t(p)][size_t(k)])
                return "recruit slot " + std::to_string(p) + "/" + std::to_string(k);
    return {};
}
}  // namespace

// hero::removeBackpackArtifact on random backpacks (gaps, full, empty entries, every index).
TEST(Diff_HeroState_RemoveBackpack) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    std::mt19937 r(808);
    int bad = 0;
    for (int it = 0; it < 20000 && bad < 8; ++it) {
        HeroState h = GameHero(r, false);
        for (int k = 0; k < kBackpackSize; ++k)
            if (r() % 6 == 0) h.backpack[k].id = r() % 2 ? -1 : int32_t(r() % kArtifactCount);
        h.backpackCount = uint8_t(r());
        uint8_t* e = HeroAt(s.g, int(r() % kHeroCount));
        WriteHero(e, h);
        const int16_t index = int16_t(r() % kBackpackSize);
        ref::CallThis<void>(wr::kRemoveBackpack, static_cast<void*>(e), int32_t(index));
        RemoveBackpackArtifact(h, index);
        const std::string d = DiffHero(e, h);
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "iteration " + std::to_string(it) + ": " + d);
    }
    CHECK_EQ(bad, 0);
}

// getNewHeroId with random parameters, and setWeeklyRecruits for random players, on random tavern states.
TEST(Diff_HeroState_Recruits) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    const HeroTables t = s.Tables();
    int* mode = *At<int*>(wr::kResourceModePtr);
    const int savedMode = *mode;
    std::mt19937 r(4140);
    h3::Random rng;
    int bad = 0, ids = 0, none = 0, recruits = 0, skipped = 0, tutorial = 0, spells = 0, belowMinusOne = 0;
    for (int it = 0; it < 3000 && bad < 8; ++it) {
        WorldBuffers wb;
        TavernCase c = RandomTavern(r, s.g, t, wb);
        Seed(rng, uint32_t(it * 977 + 1));
        if (std::getenv("H3_TRACE")) {
            std::printf("  [trace] case %d\n", it);
            std::fflush(stdout);
        }
        std::string d;
        if (it % 2 == 0) {
            // GF-IO-14: now and then a player below -1 (rehomeCampaignHeroSetup's setup owner byte): with no free hero
            // the original returns heroIdNone (otherwise the pool's bitset throws: ours refuses).
            const int32_t player = r() % 10 == 0 ? -1 : r() % 8 == 0 ? -2 - int32_t(r() % 127) : int32_t(r() % 8);
            const int32_t exclude = r() % 3 == 0 ? 18 : int32_t(r() % 18);
            const bool native = r() % 2 != 0;
            const int32_t forced = r() % 2 ? 18 : int32_t(r() % 19);
            const std::optional<int32_t> ours =
                h3::map::GetNewHeroId(player, exclude, native, forced, c.heroes, c.sc, c.rw, t, c.w, rng);
            if (!ours) {
                ++skipped;
                continue;
            }
            const int32_t theirs = ref::CallThis<int32_t>(wr::kGetNewHeroId, static_cast<void*>(s.g), player, exclude,
                                                          uint32_t(native ? 1 : 0), forced);
            if (theirs != *ours) d = "getNewHeroId " + std::to_string(theirs) + "/" + std::to_string(*ours);
            ids += *ours >= 0;
            none += *ours < 0;
            belowMinusOne += player < -1;
        } else {
            const int32_t player = int32_t(r() % 8);
            const auto before = c.rw.recruits[size_t(player)];
            if (h3::map::SetWeeklyRecruits(player, c.heroes, c.sc, c.rw, t, c.w, rng) != 0) {
                ++skipped;
                // Ours may have changed heroes: the next case writes every hero anew.
                continue;
            }
            ref::CallThis<void>(wr::kSetWeeklyRecruits, static_cast<void*>(s.g), player);
            d = CompareTavern(s.g, c);
            for (int k = 0; k < 2; ++k) {
                const int32_t id = c.rw.recruits[size_t(player)][size_t(k)];
                if (before[size_t(k)] < 0 && id >= 0) {
                    ++recruits;
                    spells += c.heroes[size_t(id)].secSkill[kIntelligenceSkill] > 0;
                }
            }
            tutorial += c.rw.tutorial && c.rw.day <= 2;
        }
        if (d.empty() && !SameRng(rng)) d = "RNG state";
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": " + d);
    }
    *mode = savedMode;
    ClearWorld(s.g);
    std::printf("  getNewHeroId: %d heroes found, %d none (%d for a player below -1); setWeeklyRecruits: %d recruits (%d "
                "with Intelligence), %d tutorial cases; %d not reproduced\n", ids, none, belowMinusOne, recruits, spells,
                tutorial, skipped);
    CHECK(belowMinusOne > 0);
    CHECK_EQ(bad, 0);
}

// GF-GAME-05: game::getNewHeroId GOG 0x4bb5e0 with the values the original reads unchecked - the player -128, -2, -1,
// 8, 9, 127, 255; the excluded class -2, -1, 17..19, 255; the forced class -1, 0, 17..19, 255; a hacked hero table's
// classes -128, -1, 18, 19, 127 on some heroes; the player's town type -2, 9, 255 - each dimension at min, max and
// one past max, the others in range. Where ours gives a hero both sides must agree (the id and the RNG); where ours
// refuses for the player the image must throw (std::out_of_range); the other refusals read the frame's undefined
// slots (the caller's saved registers or frame) and the image's outcome there is only counted.
TEST(Diff_GfGame05_NewHeroIdOor) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    const HeroTables t = s.Tables();
    int* mode = *At<int*>(wr::kResourceModePtr);
    const int savedMode = *mode;
    std::mt19937 r(50505);
    h3::Random rng;
    static const int32_t kPlayers[] = {-128, -2, -1, 0, 7, 8, 9, 127, 255};
    static const int32_t kExcludes[] = {-2, -1, 0, 17, 18, 19, 255};
    static const int32_t kForced[] = {-1, 0, 17, 18, 19, 255};
    static const int32_t kClasses[] = {-128, -1, 18, 19, 127};
    static const int32_t kTowns[] = {-2, -1, 0, 8, 9, 255};
    int bad = 0, compared = 0;
    std::map<std::string, int> outcomes;
    const int rounds = test::Full() ? 1200 : 240;
    for (int it = 0; it < rounds && bad < 8; ++it) {
        WorldBuffers wb;
        TavernCase c = RandomTavern(r, s.g, t, wb);
        const int dim = it % 5;
        int32_t player = int32_t(r() % 8), exclude = r() % 3 == 0 ? 18 : int32_t(r() % 18),
                forced = r() % 2 ? 18 : int32_t(r() % 19);
        const bool native = r() % 2 != 0;
        if (dim == 0) player = kPlayers[(it / 5) % 9];
        if (dim == 1) exclude = kExcludes[(it / 5) % 7];
        if (dim == 2) forced = kForced[(it / 5) % 6];
        if (dim == 3)
            for (int k = 0; k < 3; ++k) {  // a hacked hero table: three heroes' classes
                const size_t h = r() % c.heroes.size();
                c.heroes[h].heroClass = kClasses[(it / 5 + size_t(k)) % 5];
                WriteHero(HeroAt(s.g, int(h)), c.heroes[h]);
            }
        if (dim == 4) {
            c.rw.townType[size_t(player)] = kTowns[(it / 5) % 6];
            Put32(s.g + wr::kTownType + 4 * size_t(player), uint32_t(c.rw.townType[size_t(player)]));
        }
        Seed(rng, uint32_t(it * 131 + 7));
        const std::optional<int32_t> ours =
            h3::map::GetNewHeroId(player, exclude, native, forced, c.heroes, c.sc, c.rw, t, c.w, rng);
        if (ours) {
            const int32_t theirs = ref::CallThis<int32_t>(wr::kGetNewHeroId, static_cast<void*>(s.g), player, exclude,
                                                          uint32_t(native ? 1 : 0), forced);
            ++compared;
            std::string d;
            if (theirs != *ours) d = std::to_string(theirs) + "/" + std::to_string(*ours);
            else if (!SameRng(rng)) d = "RNG state";
            if (!d.empty() && bad++ < 8)
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " dim " + std::to_string(dim) + ": " + d);
            continue;
        }
        const throwcatch::Outcome o = throwcatch::Classify([&] {
            ref::CallThis<int32_t>(wr::kGetNewHeroId, static_cast<void*>(s.g), player, exclude, uint32_t(native ? 1 : 0),
                                   forced);
        });
        static const char* const kDims[] = {"player", "excluded class", "forced class", "hero class", "town type"};
        ++outcomes[std::string(kDims[dim]) + ": " + throwcatch::OutcomeName(o)];
        // A player outside -1..7 with a free hero: bitset::test's std::out_of_range. Every other refusal is a read of
        // the frame's undefined slots (the caller's saved registers or frame): the image's outcome is only counted.
        const bool playerOut = player < -1 || player > 7;
        if (playerOut && o != throwcatch::Outcome::Threw && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " (" + kDims[dim] + "): ours refuses, the image does not throw (player " +
                                               std::to_string(player) + ", exclude " + std::to_string(exclude) +
                                               ", forced " + std::to_string(forced) + ")");
    }
    *mode = savedMode;
    ClearWorld(s.g);
    std::printf("  %d of %d cases compared alike\n", compared, rounds);
    for (const auto& [what, n] : outcomes) std::printf("  refused, the image %s: %d\n", what.c_str(), n);
    CHECK_EQ(bad, 0);
    CHECK(compared > 0);
}

namespace {
namespace ec {
constexpr ref::Addr kCalculateProduction = {0x4b87f0, 0x4b8900};  // thiscall game::calculateProduction()
constexpr ref::Addr kComputeDailyGold = {0x4c75f0, 0x4c76f0};     // thiscall game::computeDailyGold(player, bool)
constexpr ref::Addr kGoldIncome = {0x5bfa00, 0x5bfde0};           // thiscall H3Town::GoldIncome(bool) -> int
constexpr ref::Addr kGeneratedGold = {0x4e4600, 0x4e42e0};        // thiscall H3Hero::GetGeneratedGold() -> int
constexpr ref::Addr kNumOfGivenArtifact = {0x4ba890, 0x4ba9a0};   // thiscall playerData::numOfGivenArtifact(art)
constexpr ref::Addr kMineTable = {0x677978, 0x676998};
constexpr ref::Addr kSiloTable = {0x688f04, 0x687f24};
constexpr ref::Addr kEstatesTable = {0x63ea18, 0x63d9f8};
constexpr ref::Addr kHandicapTable = {0x677998, 0x6769b8};
constexpr uint32_t kIsDead = 0x1f636, kHandicap = 0x1f6a8, kDay = 0x1f63e, kMines = 0x4e388;
}  // namespace ec

// A random economy on both sides: players with heroes and towns, the 156 heroes (owners, armies with crystal dragons,
// Estates, gold/resource artifacts), towns (owners, halls, silo, grail, Rampart's treasury and pond, garrison heroes),
// mines, dead players, handicaps, difficulty and the day of the week.
struct EconomyCase {
    std::array<h3::map::PlayerState, 8> players{};
    std::array<h3::map::PlayerTowns, 8> playerTowns{};
    std::vector<HeroState> heroes;
    std::vector<TownState> towns;
    std::vector<h3::map::Mine> mines;
    std::array<uint8_t, 8> isDead{};
    std::array<int8_t, 8> handicap{};
    int8_t difficulty = 0;
    uint16_t day = 1;
    h3::adv::EconomyContext ctx;  // the model facade over the records above
    std::vector<uint8_t> townBuf, mineBuf;
};
void BuildEconomy(std::mt19937& r, uint8_t* g, const HeroTables& t, EconomyCase& c,
                  const h3::game::HeroLevelConstants* levels = nullptr) {
    const int32_t kArts[] = {0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x8c};
    // Estates levels a custom editor or a hex edit can leave (the original indexes its table unchecked).
    static const int8_t kHacked[] = {4, 5, 7, 22, 100, 127, -1, -2, -100, -128};
    c.heroes.clear();
    for (int i = 0; i < kHeroCount; ++i) {
        HeroState h = GameHero(r, true);
        h.owner = r() % 3 == 0 ? int8_t(-1) : int8_t(r() % 8);
        h.secSkill[13] = int8_t(r() % 4);
        if (levels && r() % 6 == 0) h.secSkill[13] = kHacked[r() % std::size(kHacked)];
        h.id = r() % 10 == 0 ? int32_t(r() % kHeroCount) : i;
        h.level = int16_t(1 + r() % 40);
        for (int k = 0; k < 7; ++k)
            if (r() % 8 == 0) h.armyTypes[k] = h3::adv::kCrystalDragon;
        for (HeroArtifact& a : h.bodyArtifacts)
            if (r() % 4 == 0) a.id = kArts[r() % 10];
        c.heroes.push_back(h);
        WriteHero(HeroAt(g, i), h);
    }
    c.towns.clear();
    const size_t nt = r() % 12;
    c.townBuf.assign(nt * kTownStateSize + kTownStateSize, 0);
    for (size_t i = 0; i < nt; ++i) {
        TownState tw;
        tw.number = uint8_t(i);
        tw.owner = int8_t(r() % 4 == 0 ? -1 : int(r() % 8));
        tw.type = uint8_t(r() % 9);
        tw.built = 0;
        for (int b : {h3::adv::kTownHall, h3::adv::kCityHall, h3::adv::kCapitol, h3::adv::kResourceSilo})
            if (r() % 2) tw.built |= uint64_t(1) << b;
        tw.builtIncluded = tw.built;
        for (int b : {h3::adv::kMysticPond, h3::adv::kTreasury, h3::adv::kGrailBuilding})
            if (r() % 3 == 0) tw.builtIncluded |= uint64_t(1) << b;
        tw.mysticPondCount = int8_t(r() % 3 ? r() % 5 : 0);
        tw.mysticPondType = int32_t(r() % 7);
        tw.garrisonHero = r() % 3 == 0 ? int32_t(r() % kHeroCount) : -1;
        for (int k = 0; k < 7; ++k) {
            tw.garrisonTypes[k] = r() % 6 == 0 ? h3::adv::kCrystalDragon : (r() % 2 ? -1 : int32_t(r() % 150));
            tw.garrisonCounts[k] = int32_t(r() % 20);
        }
        c.towns.push_back(tw);
        TownToBytes(tw, c.townBuf.data() + i * kTownStateSize);
    }
    Put32(g + kGameTowns + 4, nt ? uint32_t(uintptr_t(c.townBuf.data())) : 0);
    Put32(g + kGameTowns + 8, nt ? uint32_t(uintptr_t(c.townBuf.data() + nt * kTownStateSize)) : 0);
    c.mines.clear();
    const size_t nm = r() % 16;
    c.mineBuf.assign(nm * 0x40 + 0x40, 0);
    for (size_t i = 0; i < nm; ++i) {
        h3::map::Mine m;
        m.owner = uint8_t(r() % 3 == 0 ? 0xFF : r() % 8);
        m.type = uint8_t(r() % 8 == 0 ? 100 : r() % 7);
        c.mines.push_back(m);
        c.mineBuf[0x40 * i] = m.owner;
        c.mineBuf[0x40 * i + 1] = m.type;
    }
    Put32(g + ec::kMines + 4, nm ? uint32_t(uintptr_t(c.mineBuf.data())) : 0);
    Put32(g + ec::kMines + 8, nm ? uint32_t(uintptr_t(c.mineBuf.data() + nm * 0x40)) : 0);
    for (int p = 0; p < 8; ++p) {
        h3::map::PlayerState& ps = c.players[size_t(p)];
        ps = h3::map::PlayerState{};
        ps.owner = int8_t(p);
        ps.heroCount = int8_t(r() % 9);
        for (int k = 0; k < 8; ++k) ps.heroes[size_t(k)] = int32_t(r() % kHeroCount);
        h3::map::PlayerTowns& pt = c.playerTowns[size_t(p)];
        pt.count = int8_t(nt ? r() % (nt + 1) : 0);
        for (size_t k = 0; k < pt.towns.size(); ++k) pt.towns[k] = int8_t(nt ? r() % nt : 0);
        ps.townCount = pt.count;
        for (int32_t& v : ps.resources) v = int32_t(r() % 50000);
        for (int32_t& v : ps.income) v = int32_t(r());
        ps.human = uint8_t(r() % 2);
        uint8_t* e = g + hs::kPlayers + 0x168 * size_t(p);
        e[0] = uint8_t(ps.owner);
        e[1] = uint8_t(ps.heroCount);
        std::memcpy(e + 8, ps.heroes.data(), 32);
        e[0x3e] = uint8_t(pt.count);
        std::memcpy(e + 0x40, pt.towns.data(), pt.towns.size());
        std::memcpy(e + 0x9c, ps.resources.data(), 28);
        std::memcpy(e + 0x108, ps.income.data(), 28);
        e[0xe2] = ps.human;
        c.isDead[size_t(p)] = uint8_t(r() % 5 == 0);
        // GF-GAME-10: now and then a hacked save's handicap outside 0..2 (g_productionHandicap read past its table).
        c.handicap[size_t(p)] = int8_t(r() % 16 ? int(r() % 3) : int(int8_t(r())));
        g[ec::kIsDead + size_t(p)] = c.isDead[size_t(p)];
        g[ec::kHandicap + size_t(p)] = uint8_t(c.handicap[size_t(p)]);
    }
    c.difficulty = int8_t(r() % 5);
    c.day = uint16_t(1 + r() % 7);
    g[hs::kDifficulty] = uint8_t(c.difficulty);
    std::memcpy(g + ec::kDay, &c.day, 2);
    h3::model::ClassicStore store;
    store.players = &c.players;
    store.playerTowns = &c.playerTowns;
    store.towns = &c.towns;
    store.heroes = &c.heroes;
    store.mines = &c.mines;
    store.isDead = &c.isDead;
    store.handicap = &c.handicap;
    store.difficulty = &c.difficulty;
    store.dayOfWeek = &c.day;
    c.ctx.game = h3::model::Game::Classic(store);
    c.ctx.specialties = t.specialties;
    c.ctx.levels = levels;
}

std::string CompareIncome(const uint8_t* g, const EconomyCase& c) {
    for (int p = 0; p < 8; ++p) {
        const uint8_t* e = g + hs::kPlayers + 0x168 * size_t(p);
        for (int k = 0; k < 7; ++k)
            if (I32(e + 0x108 + 4 * k) != c.players[size_t(p)].income[size_t(k)])
                return "player " + std::to_string(p) + " income " + std::to_string(k) + ": " +
                       std::to_string(I32(e + 0x108 + 4 * k)) + "/" + std::to_string(c.players[size_t(p)].income[size_t(k)]);
    }
    return {};
}
}  // namespace

// The economy tables against the exe's.
TEST(Diff_Economy_Tables) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    for (int k = 0; k < 7; ++k) CHECK_EQ(I32(At<const uint8_t>(ec::kMineTable) + 4 * k), h3::adv::kMineProduction[size_t(k)]);
    for (int t = 0; t < 9; ++t)
        for (int k = 0; k < 7; ++k)
            CHECK_EQ(I32(At<const uint8_t>(ec::kSiloTable) + 0x1c * t + 4 * k), h3::adv::kSiloIncome[size_t(t)][size_t(k)]);
    for (int k = 0; k < 4; ++k) CHECK_EQ(I32(At<const uint8_t>(ec::kEstatesTable) + 4 * k), h3::adv::kEstatesGold[size_t(k)]);
    for (int k = 0; k < 3; ++k) {
        double v;
        std::memcpy(&v, At<const uint8_t>(ec::kHandicapTable) + 8 * k, 8);
        CHECK(v == h3::adv::kHandicapLoss[size_t(k)]);
    }
}

// H3Hero::GetSpellPointsRestored with Mysticism levels a custom editor or a hex edit can leave (past expert, negative):
// the original reads g_mysticismBonuses[level] unchecked, ours the exe's window around it.
TEST(Diff_HeroState_MysticismLevels) {
    constexpr ref::Addr kSpellPointsRestored = {0x4e41b0, 0x4e3e90};  // thiscall H3Hero::GetSpellPointsRestored()
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    const HeroTables t = s.Tables();
    h3::game::HeroLevelConstants levels;
    if (!h3::game::LoadHeroLevelConstants(s.exe, ref::ExeFor<h3::game::HeroLevelExeData>(), levels)) {
        test::Fail(__FILE__, __LINE__, "the level constants");
        return;
    }
    static const int8_t kLevels[] = {0, 1, 2, 3, 4, 5, 7, 22, 100, 127, -1, -2, -100, -128};
    std::mt19937 r(4417);
    int bad = 0, runs = 0, hacked = 0;
    for (int it = 0; it < 3000 && bad < 8; ++it) {
        const int i = int(r() % kHeroCount);
        HeroState h = GameHero(r, true);
        h.id = i;
        h.level = int16_t(1 + r() % 40);
        h.secSkill[8] = kLevels[r() % std::size(kLevels)];
        WriteHero(HeroAt(s.g, i), h);
        const std::optional<int32_t> ours = h3::adv::SpellPointsRestored(h, t, &levels);
        ++runs;
        hacked += h.secSkill[8] < 0 || h.secSkill[8] > 3;
        if (!ours) {
            test::Fail(__FILE__, __LINE__, "level " + std::to_string(h.secSkill[8]) + ": refused");
            ++bad;
            continue;
        }
        const int32_t theirs = ref::CallThis<int32_t>(kSpellPointsRestored, static_cast<void*>(HeroAt(s.g, i)));
        if (theirs != *ours) {
            test::Fail(__FILE__, __LINE__, "level " + std::to_string(h.secSkill[8]) + ": " + std::to_string(theirs) +
                                               "/" + std::to_string(*ours));
            ++bad;
        }
    }
    std::printf("  %d heroes, %d with a level outside 0..3\n", runs, hacked);
    CHECK(hacked > 100);
    CHECK_EQ(bad, 0);
}

// calculateProduction, computeDailyGold, GoldIncome, GetGeneratedGold and numOfGivenArtifact on random economies.
TEST(Diff_Economy_Production) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    const HeroTables t = s.Tables();
    h3::game::HeroLevelConstants levels;
    if (!h3::game::LoadHeroLevelConstants(s.exe, ref::ExeFor<h3::game::HeroLevelExeData>(), levels)) {
        test::Fail(__FILE__, __LINE__, "the level constants");
        return;
    }
    std::mt19937 r(2711);
    int bad = 0, runs = 0, skipped = 0, nonzero = 0, hackedHandicaps = 0;
    for (int it = 0; it < 4000 && bad < 8; ++it) {
        EconomyCase c;
        BuildEconomy(r, s.g, t, c, &levels);
        std::string d;
        const int kind = it % 5;
        if (kind == 0) {
            ++runs;
            if (h3::adv::CalculateProduction(c.ctx) != 0) {
                ++skipped;
                continue;
            }
            ref::CallThis<void>(ec::kCalculateProduction, static_cast<void*>(s.g));
            d = CompareIncome(s.g, c);
            for (int p = 0; p < 8; ++p) hackedHandicaps += !c.isDead[size_t(p)] && (c.handicap[size_t(p)] < 0 || c.handicap[size_t(p)] > 2);
            for (const auto& p : c.players) nonzero += p.income[6] != 0;
        } else if (kind == 1) {
            const int32_t p = int32_t(r() % 8);
            const bool silo = r() % 2 != 0;
            const std::optional<int32_t> ours = h3::adv::ComputeDailyGold(p, silo, c.ctx);
            ++runs;
            if (!ours) {
                ++skipped;
                continue;
            }
            const int32_t theirs = ref::CallThis<int32_t>(ec::kComputeDailyGold, static_cast<void*>(s.g), p, uint32_t(silo));
            if (theirs != *ours) d = "computeDailyGold " + std::to_string(theirs) + "/" + std::to_string(*ours);
        } else if (kind == 2) {
            if (c.towns.empty()) continue;
            const size_t i = r() % c.towns.size();
            const bool silo = r() % 2 != 0;
            ++runs;
            const int32_t theirs = ref::CallThis<int32_t>(ec::kGoldIncome, static_cast<void*>(c.townBuf.data() + i * kTownStateSize),
                                                          uint32_t(silo));
            const std::optional<int32_t> ours = h3::adv::GoldIncome(c.towns[i], silo);
            if (!ours) d = "GoldIncome refused for a loaded town";
            else if (theirs != *ours) d = "GoldIncome " + std::to_string(theirs) + "/" + std::to_string(*ours);
        } else if (kind == 3) {
            const int i = int(r() % kHeroCount);
            const std::optional<int32_t> ours = h3::adv::GeneratedGold(h3::model::Hero::Of(c.heroes[size_t(i)]), c.ctx);
            ++runs;
            if (!ours) {
                ++skipped;
                continue;
            }
            const int32_t theirs = ref::CallThis<int32_t>(ec::kGeneratedGold, static_cast<void*>(HeroAt(s.g, i)));
            if (theirs != *ours) d = "GetGeneratedGold " + std::to_string(theirs) + "/" + std::to_string(*ours);
        } else {
            const int p = int(r() % 8);
            const int32_t art = int32_t(0x6d + r() % 32);
            const std::optional<int32_t> ours = h3::adv::NumOfGivenArtifact(p, art, c.ctx);
            ++runs;
            if (!ours) {
                ++skipped;
                continue;
            }
            const int32_t theirs = ref::CallThis<int32_t>(ec::kNumOfGivenArtifact,
                                                          static_cast<void*>(s.g + hs::kPlayers + 0x168 * size_t(p)), art);
            if (theirs != *ours) d = "numOfGivenArtifact " + std::to_string(theirs) + "/" + std::to_string(*ours);
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": " + d);
    }
    for (uint32_t off : {kGameTowns + 4, kGameTowns + 8, ec::kMines + 4, ec::kMines + 8}) Put32(s.g + off, 0);
    std::printf("  %d runs (%d players with gold income), %d not reproduced; %d productions with a handicap outside 0..2 "
                "(GF-GAME-10)\n", runs, nonzero, skipped, hackedHandicaps);
    CHECK(hackedHandicaps > 0);
    CHECK_EQ(bad, 0);
}

// GF-GAME-10: calculateProduction's unchecked indices on a hacked save, over the game object's byte model (the app's
// path: EconomyOf(NewMapGame) with the player records' source and sink). Each case hacks one of: a Rampart's mystic
// pond (count 128..255 added unsigned; resource -128..127 or a huge int32: production[type] lands on other fields of the
// record, the next records, the hero records or the setups before them), a mine (owner 8..127, type -128..5:
// g_mineProduction[type] from the .data before the table), a town owner 8..127 (silo, treasury, pond into
// m_players[owner]) or a hero owner -128..127 other than -1 (the resource specialty's ++production[k]); crystal dragons
// there set crystalDragonIncome[owner] on the stack frame. Where ours emulates, the image runs too and the touched
// dwords are compared; where ours refuses, the target must be memory the model does not hold (or a frame write outside
// the dead bytes), and the image is not run (it would write into the stand's own memory).
TEST(Diff_Economy_ProductionOverlaid) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    const HeroTables t = s.Tables();
    h3::game::HeroLevelConstants levels;
    if (!h3::game::LoadHeroLevelConstants(s.exe, ref::ExeFor<h3::game::HeroLevelExeData>(), levels)) {
        test::Fail(__FILE__, __LINE__, "the level constants");
        return;
    }
    for (int k = -128; k < 128; ++k)
        if (k >= 0 && k < 7) CHECK_EQ(levels.mineProduction[size_t(k + 128)], h3::adv::kMineProduction[size_t(k)]);
    std::mt19937 r(10101);
    int bad = 0, compared = 0, refused = 0, kinds[4] = {};
    const int n = test::Full() ? 4000 : 1200;
    for (int it = 0; it < n && bad < 8; ++it) {
        EconomyCase c;
        BuildEconomy(r, s.g, t, c, &levels);
        const int kind = it % 4;
        // The hacked target: the dword the original writes (game offset), or none.
        std::vector<int64_t> targets;
        std::string note;  // the hacked values (failure messages)
        auto production = [](int32_t owner, int32_t k) {
            return h3::map::GameMemory::PlayerOffset(owner) + 0x108 + int64_t(int32_t(uint32_t(k) * 4u));
        };
        if (kind == 0) {
            // A Rampart with the pond on day 1.
            if (c.towns.empty()) continue;
            const size_t i = r() % c.towns.size();
            TownState& tw = c.towns[i];
            tw.type = 1;
            tw.owner = int8_t(r() % 8);
            tw.builtIncluded |= uint64_t(1) << h3::adv::kMysticPond;
            tw.mysticPondCount = int8_t(r() % 3 ? 1 + r() % 4 : 128 + r() % 128);
            const int pick = int(r() % 8);
            tw.mysticPondType = pick == 0 ? int32_t(r() % 7) : pick == 1 ? int32_t(0x40000000u + r() % 8) : int32_t(int8_t(r()));
            c.day = 1;
            std::memcpy(s.g + ec::kDay, &c.day, 2);
            TownToBytes(tw, c.townBuf.data() + i * kTownStateSize);
            targets.push_back(production(tw.owner, tw.mysticPondType));
            note = "pond owner " + std::to_string(tw.owner) + " count " + std::to_string(uint8_t(tw.mysticPondCount)) +
                   " type " + std::to_string(tw.mysticPondType) + " town " + std::to_string(i);
        } else if (kind == 1) {
            if (c.mines.empty()) continue;
            const size_t i = r() % c.mines.size();
            h3::map::Mine& m = c.mines[i];
            m.owner = uint8_t(8 + r() % 120);
            m.type = uint8_t(r() % 2 ? int(r() % 6) : int(int8_t(0x80 + r() % 128)));
            c.mineBuf[0x40 * i] = m.owner;
            c.mineBuf[0x40 * i + 1] = m.type;
            targets.push_back(production(int8_t(m.owner), int8_t(m.type)));
            note = "mine owner " + std::to_string(m.owner) + " type " + std::to_string(int8_t(m.type));
        } else if (kind == 2) {
            if (c.towns.empty()) continue;
            const size_t i = r() % c.towns.size();
            TownState& tw = c.towns[i];
            tw.owner = int8_t(8 + r() % 120);
            if (r() % 2) {
                tw.type = 1;
                tw.builtIncluded |= (uint64_t(1) << h3::adv::kMysticPond) | (uint64_t(1) << h3::adv::kTreasury);
                tw.mysticPondType = int32_t(r() % 7);
                c.day = 1;
                std::memcpy(s.g + ec::kDay, &c.day, 2);
            }
            TownToBytes(tw, c.townBuf.data() + i * kTownStateSize);
            for (int k = 0; k < 7; ++k) targets.push_back(production(tw.owner, k));
        } else {
            const int i = int(r() % kHeroCount);
            HeroState& h = c.heroes[size_t(i)];
            do h.owner = int8_t(r()); while (h.owner == -1 || (h.owner >= 0 && h.owner < 8));
            WriteHero(HeroAt(s.g, i), h);
            if (size_t(i) < t.specialties->size()) {
                const h3::game::HeroSpecialty& sp = (*t.specialties)[size_t(i)];
                if (sp.type == int32_t(h3::model::SpecialtyKind::Resource) && sp.bonusId >= 0 && sp.bonusId <= 5)
                    targets.push_back(production(h.owner, sp.bonusId));
            }
        }
        // Ours over a NewMapGame with the records' source (the image's record bytes, the model's fields over them) and
        // sink, as the app's Game::Setup registers them.
        h3::map::NewMapGame ng;
        ng.players = c.players;
        ng.playerTowns = c.playerTowns;
        ng.heroes = c.heroes;
        ng.towns = c.towns;
        ng.map.map.objects.mines = c.mines;
        ng.isDead = c.isDead;
        ng.handicap = c.handicap;
        ng.difficulty = c.difficulty;
        ng.date.day = c.day;
        std::array<h3::map::PlayerRecordBytes, 8> records;
        for (int p = 0; p < 8; ++p) std::memcpy(records[size_t(p)].data(), s.g + hs::kPlayers + 0x168 * size_t(p), 0x168);
        const h3::map::ScopedPlayerRecordSource source([&](int p, h3::map::PlayerRecordBytes& out) {
            if (p < 0 || p >= 8) return false;
            out = records[size_t(p)];
            h3::play::PutPlayerRecord(ng.players[size_t(p)], ng.playerTowns[size_t(p)], ng.visits.players[size_t(p)], out);
            return true;
        });
        const h3::map::ScopedPlayerRecordSink sink([&](int p, const h3::map::PlayerRecordBytes& in) {
            if (p < 0 || p >= 8) return false;
            records[size_t(p)] = in;
            h3::play::GetPlayerRecord(in, ng.players[size_t(p)], ng.playerTowns[size_t(p)], ng.visits.players[size_t(p)]);
            return true;
        });
        h3::map::GameMemory mem(ng);
        std::vector<std::optional<int32_t>> oursBefore, theirsBefore;
        for (const int64_t off : targets) {
            oursBefore.push_back(mem.I32(off));
            theirsBefore.push_back(off >= 0 && off + 4 <= int64_t(h3mtest::a::kGameSize) ? std::optional<int32_t>(I32(s.g + off))
                                                                                 : std::nullopt);
        }
        h3::adv::EconomyContext ctx = h3::adv::EconomyOf(ng, t.specialties, &levels);
        if (h3::adv::CalculateProduction(ctx) != 0) {
            ++refused;
            // A refusal only where a target is not held (or a crystal dragon's frame write: no target then).
            bool anyUnheld = false;
            for (const auto& v : oursBefore) anyUnheld = anyUnheld || !v;
            // A target inside a player's hero or town list (record +0x08..+0x8b): the add changes a list slot, and the
            // players' loop that follows reads that list (numOfGivenArtifact: a hero id or town index off the lists) -
            // ours refuses there.
            for (const int64_t off : targets) {
                const int64_t rel = off - int64_t(hs::kPlayers);
                if (rel >= 0 && rel < 8 * 0x168 && rel % 0x168 >= 0x08 && rel % 0x168 < 0x8c) anyUnheld = true;
                // A target over a hero record's id (+0x1a, int32; an overlaid owner's row reaches the hero records): the
                // add changes the id, and the players' loop that follows indexes the per-hero tables by it
                // (getGeneratedGold's g_heroSpecificAbilities[id], unknown memory for a changed id) - ours refuses there.
                const int64_t inHeroes = off - h3::map::GameMemory::HeroOffset(0);
                constexpr int64_t kHeroIdAt = 0x1a, kHeroIdEnd = kHeroIdAt + 4;
                if (inHeroes > -4 && inHeroes < int64_t(kHeroCount) * int64_t(h3::game::kHeroStateSize)) {
                    const int64_t at = (inHeroes + int64_t(h3::game::kHeroStateSize)) % int64_t(h3::game::kHeroStateSize);
                    for (int64_t b = 0; b < 4; ++b) {
                        const int64_t k = (at + b) % int64_t(h3::game::kHeroStateSize);
                        if (k >= kHeroIdAt && k < kHeroIdEnd) anyUnheld = true;
                    }
                }
            }
            if (!anyUnheld && kind != 2 && kind != 3) {
                if (bad++ < 8)
                    test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": refused with every target held (" + note + ")");
            }
            continue;
        }
        bool safe = true;
        for (const auto& v : theirsBefore) safe = safe && v.has_value();
        if (!safe) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ": emulated past the game object");
            continue;
        }
        ref::CallThis<void>(ec::kCalculateProduction, static_cast<void*>(s.g));
        ++compared;
        ++kinds[kind];
        std::string d;
        for (int p = 0; p < 8 && d.empty(); ++p)
            for (int k = 0; k < 7 && d.empty(); ++k)
                if (I32(s.g + hs::kPlayers + 0x168 * size_t(p) + 0x108 + 4 * size_t(k)) != ng.players[size_t(p)].income[size_t(k)])
                    d = "player " + std::to_string(p) + " income " + std::to_string(k);
        for (size_t i = 0; i < targets.size() && d.empty(); ++i) {
            const std::optional<int32_t> ours = mem.I32(targets[i]);
            const int32_t theirs = I32(s.g + targets[i]);
            // The change at the target (the before values may differ where the stand's image bytes are not ours).
            // (a target ours does not hold: the original must have left it as it was - ours would have refused a write)
            if (!ours && !oursBefore[i] && theirs == *theirsBefore[i]) continue;
            if (!ours || int32_t(uint32_t(*ours) - uint32_t(*oursBefore[i])) != int32_t(uint32_t(theirs) - uint32_t(*theirsBefore[i])))
                d = "target +0x" + [&] { char b[16]; std::snprintf(b, sizeof b, "%llx", (long long)targets[i]); return std::string(b); }() +
                    ": " + std::to_string(theirs - *theirsBefore[i]) + "/" + (ours ? std::to_string(*ours - *oursBefore[i]) : "?");
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " kind " + std::to_string(kind) + ": " + d);
    }
    for (uint32_t off : {kGameTowns + 4, kGameTowns + 8, ec::kMines + 4, ec::kMines + 8}) Put32(s.g + off, 0);
    std::printf("  %d compared (pond %d, mine %d, town owner %d, hero owner %d), %d refused\n", compared, kinds[0], kinds[1],
                kinds[2], kinds[3], refused);
    CHECK(kinds[0] > 50 && kinds[1] > 50 && kinds[2] > 50 && kinds[3] > 50);
    CHECK_EQ(bad, 0);
}

namespace {
namespace nl {
constexpr ref::Addr kHasGivenArtifact = {0x4ba970, 0};  // thiscall playerData::hasGivenArtifact(art) -> u8
constexpr ref::Addr kHasCapitol = {0x4b9c00, 0};        // thiscall playerData::hasCapitol() -> u8
constexpr ref::Addr kNextHero = {0x4ba700, 0};          // thiscall playerData::nextHero() -> int
}  // namespace nl
}  // namespace

// A hacked save's -1 inside a player's hero list (playerData +8, within the count) or town list (+0x40): the
// original's inlined getHero / getTown(-1) returns NULL and the next read faults (an access violation); ours refuses.
// The image runs under CallGuarded and must fault; the same function of ours must refuse. numOfGivenArtifact,
// computeDailyGold (its numOfGivenArtifact faults first), hasGivenArtifact, hasCapitol (towns only) and nextHero
// (heroes only; ours is NextHero of the hero context: the image only).
TEST(Diff_Economy_NullListIds) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    const HeroTables t = s.Tables();
    std::mt19937 r(1717);
    int bad = 0, faults = 0, cases[5] = {};
    for (int it = 0; it < test::Cases(400) && bad < 8; ++it) {
        EconomyCase c;
        BuildEconomy(r, s.g, t, c);
        const int p = int(r() % 8);
        h3::map::PlayerState& ps = c.players[size_t(p)];
        h3::map::PlayerTowns& pt = c.playerTowns[size_t(p)];
        uint8_t* e = s.g + hs::kPlayers + 0x168 * size_t(p);
        const int op = it % 5;
        // The -1: in the hero list (ops 0, 1, 2, 4) or the town list (ops 0, 1, 2, 3; one in two for 0..2).
        const bool inTowns = op == 3 || (op != 4 && r() % 2 == 0 && !c.towns.empty());
        if (inTowns) {
            if (c.towns.empty()) continue;
            ps.heroCount = 0;  // the hero loops come first: no hero, so the town list is read
            e[1] = 0;
            pt.count = int8_t(1 + r() % std::min<size_t>(c.towns.size(), pt.towns.size()));
            ps.townCount = pt.count;
            pt.towns[op >= 2 ? 0 : r() % size_t(pt.count)] = -1;  // the early returns come after the first
            e[0x3e] = uint8_t(pt.count);
            std::memcpy(e + 0x40, pt.towns.data(), pt.towns.size());
            for (h3::game::TownState& tw : c.towns) tw.garrisonHero = -1;  // no garrison hero reads on the way
            for (size_t i = 0; i < c.towns.size(); ++i) TownToBytes(c.towns[i], c.townBuf.data() + i * kTownStateSize);
        } else {
            ps.heroCount = int8_t(1 + r() % 8);
            ps.heroes[op >= 2 ? 0 : r() % size_t(ps.heroCount)] = -1;
            e[1] = uint8_t(ps.heroCount);
            std::memcpy(e + 8, ps.heroes.data(), 32);
            Put32(e + 4, 0xffffffffu);  // currHero: none (nextHero starts at the first)
            // nextHero's second loop (from the first hero up to the current one): the current hero last, the -1
            // first, so the first loop (after the current one) is empty.
            if (op == 4 && (it / 5) % 2 && ps.heroCount >= 2) {
                ps.heroes[size_t(ps.heroCount - 1)] = int32_t(r() % kHeroCount);
                std::memcpy(e + 8, ps.heroes.data(), 32);
                Put32(e + 4, uint32_t(ps.heroes[size_t(ps.heroCount - 1)]));
            }
        }
        h3::map::NewMapGame g;
        g.heroes = c.heroes;
        g.towns = c.towns;
        g.players = c.players;
        g.playerTowns = c.playerTowns;
        bool refused = false;
        uint32_t fault = 0;
        void* pd = e;
        switch (op) {
        case 0: {
            const int32_t art = int32_t(0x6d + r() % 32);
            refused = !h3::adv::NumOfGivenArtifact(p, art, c.ctx);
            fault = throwcatch::CallGuarded([&] { ref::CallThis<int32_t>(ec::kNumOfGivenArtifact, pd, art); });
            break;
        }
        case 1: {
            const bool silo = r() % 2 != 0;
            refused = !h3::adv::ComputeDailyGold(p, silo, c.ctx);
            fault = throwcatch::CallGuarded(
                [&] { ref::CallThis<int32_t>(ec::kComputeDailyGold, static_cast<void*>(s.g), p, uint32_t(silo)); });
            break;
        }
        case 2: {
            const int32_t art = int32_t(r() % 144);
            refused = !h3::adv::HasGivenArtifact(g, p, art, t);
            fault = throwcatch::CallGuarded([&] { ref::CallThis<uint8_t>(nl::kHasGivenArtifact, pd, art); });
            break;
        }
        case 3:
            refused = !h3::town::HasCapitol(g, p);
            fault = throwcatch::CallGuarded([&] { ref::CallThis<uint8_t>(nl::kHasCapitol, pd); });
            break;
        default:
            refused = true;  // the image only
            fault = throwcatch::CallGuarded([&] { ref::CallThis<int32_t>(nl::kNextHero, pd); });
            break;
        }
        ++cases[op];
        faults += fault != 0;
        if (!refused || fault != EXCEPTION_ACCESS_VIOLATION) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " op " + std::to_string(op) +
                                               (inTowns ? " town" : " hero") + " list: ours " +
                                               (refused ? "refused" : "ran") + ", the image's fault " +
                                               std::to_string(fault));
        }
    }
    for (uint32_t off : {kGameTowns + 4, kGameTowns + 8, ec::kMines + 4, ec::kMines + 8}) Put32(s.g + off, 0);
    for (int p = 0; p < 8; ++p) std::memset(s.g + hs::kPlayers + 0x168 * size_t(p), 0, 0x168);
    std::printf("  numOfGivenArtifact %d, computeDailyGold %d, hasGivenArtifact %d, hasCapitol %d, nextHero %d; the "
                "image faulted %d times\n", cases[0], cases[1], cases[2], cases[3], cases[4], faults);
    CHECK_EQ(bad, 0);
}

// Hacked player list counts (re/notes/oor-player-lists.md): a save or map with numHeroes (playerData +0x01) of 9..127
// or negative, or numTowns (+0x3e) of 49..127 or negative. The original's loops read the record's next fields as ids
// (hero slot k: the dword at +0x08 + 4k; town slot k: the byte at +0x40 + k); ours reads them through
// map::PlayerHeroAt / PlayerTownAt from the record source (here the stand's records, written into the image too).
// The bytes past the lists are ids the image can follow (a hero 0..155 or a town of the list, or -1: the original's
// getHero / getTown(-1) is NULL and faults, ours refuses). A loop that reaches +0x8c (the shipyards' vector: heap
// pointers, hero slot 33 / town slot 76) is refused by ours and the image is not run.
TEST(Diff_OorPlayerLists_Economy) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    const HeroTables t = s.Tables();
    static const int kHeroCounts[] = {9, 10, 11, 12, 13, 14, 17, 20, 25, 26, 29, 31, 32, 33, 34, 40, 64, 100, 127,
                                      -1, -2, -7, -8, -100, -128};
    static const int kTownCounts[] = {49, 50, 55, 60, 71, 72, 75, 76, 77, 80, 91, 92, 127, -1, -2, -48, -128};
    std::mt19937 r(4242);
    int bad = 0, compared = 0, faulted = 0, unknown = 0, cases[4] = {};
    for (int it = 0; it < test::Cases(1600) && bad < 8; ++it) {
        EconomyCase c;
        BuildEconomy(r, s.g, t, c);
        const int p = int(r() % 8);
        const bool inTowns = it % 2 != 0;
        if (inTowns && c.towns.empty()) continue;
        std::array<h3::map::PlayerRecordBytes, 8> records{};
        for (int q = 0; q < 8; ++q) std::memcpy(records[size_t(q)].data(), s.g + hs::kPlayers + 0x168 * size_t(q), 0x168);
        h3::map::PlayerRecordBytes& rec = records[size_t(p)];
        int count = 0;
        if (!inTowns) {
            // The dwords past the hero list: hero ids or -1 (their bytes are also the town fields: a -1 at slot 13 is
            // numTowns -1, an id there numTowns 0).
            count = kHeroCounts[r() % std::size(kHeroCounts)];
            for (uint32_t off = 0x28; off < 0x8c; off += 4)
                Put32(rec.data() + off, r() % 4 == 0 ? 0xffffffffu : uint32_t(r() % kHeroCount));
            rec[1] = uint8_t(count);
        } else {
            count = kTownCounts[r() % std::size(kTownCounts)];
            rec[1] = 0;
            for (uint32_t off = 0x40; off < 0x8c; ++off) rec[off] = r() % 6 == 0 ? 0xff : uint8_t(r() % c.towns.size());
            rec[0x3e] = uint8_t(count);
        }
        std::memcpy(s.g + hs::kPlayers + 0x168 * size_t(p), rec.data(), 0x8c);  // the image's vector bytes stay
        // Ours: the model's fields from the same bytes.
        h3::map::PlayerState& ps = c.players[size_t(p)];
        h3::map::PlayerTowns& pt = c.playerTowns[size_t(p)];
        ps.heroCount = int8_t(rec[1]);
        std::memcpy(ps.heroes.data(), rec.data() + 8, 32);
        std::memcpy(ps.tavernHeroes.data(), rec.data() + 0x28, 8);
        pt.count = int8_t(rec[0x3e]);
        ps.townCount = pt.count;
        ps.currentTown = int8_t(rec[0x3f]);
        std::memcpy(pt.towns.data(), rec.data() + 0x40, 48);
        const h3::map::ScopedPlayerRecordSource source([&records](int q, h3::map::PlayerRecordBytes& out) {
            out = records[size_t(q)];
            return true;
        });
        h3::map::NewMapGame g;
        g.heroes = c.heroes;
        g.towns = c.towns;
        g.players = c.players;
        g.playerTowns = c.playerTowns;
        const int op = inTowns ? int(r() % 4) : int(r() % 3);
        void* pd = s.g + hs::kPlayers + 0x168 * size_t(p);
        std::optional<int32_t> ours;
        std::function<int32_t()> image;
        switch (op) {
        case 0: {
            const int32_t art = int32_t(0x6d + r() % 32);
            ours = h3::adv::NumOfGivenArtifact(p, art, c.ctx);
            image = [pd, art] { return ref::CallThis<int32_t>(ec::kNumOfGivenArtifact, pd, art); };
            break;
        }
        case 1: {
            const bool silo = r() % 2 != 0;
            ours = h3::adv::ComputeDailyGold(p, silo, c.ctx);
            image = [&s, p, silo] {
                return ref::CallThis<int32_t>(ec::kComputeDailyGold, static_cast<void*>(s.g), p, uint32_t(silo));
            };
            break;
        }
        case 2: {
            const int32_t art = int32_t(r() % 144);
            const std::optional<bool> v = h3::adv::HasGivenArtifact(g, p, art, t);
            if (v) ours = int32_t(*v);
            image = [pd, art] { return int32_t(ref::CallThis<uint8_t>(nl::kHasGivenArtifact, pd, art)); };
            break;
        }
        default: {
            const std::optional<bool> v = h3::town::HasCapitol(g, p);
            if (v) ours = int32_t(*v);
            image = [pd] { return int32_t(ref::CallThis<uint8_t>(nl::kHasCapitol, pd)); };
            break;
        }
        }
        ++cases[op];
        const bool pastKnown = inTowns ? count > h3::map::kTownSlotsReadable : count > h3::map::kHeroSlotsReadable;
        if (!ours && pastKnown) {
            ++unknown;  // the loop may have reached the shipyards' vector: the image is not run
            continue;
        }
        int32_t theirs = 0;
        const uint32_t fault = throwcatch::CallGuarded([&] { theirs = image(); });
        std::string d;
        if (!ours) {
            ++faulted;
            if (fault != EXCEPTION_ACCESS_VIOLATION) d = "ours refused, the image's fault " + std::to_string(fault);
        } else if (fault) {
            d = "ours " + std::to_string(*ours) + ", the image faulted " + std::to_string(fault);
        } else {
            ++compared;
            if (theirs != *ours) d = "image " + std::to_string(theirs) + ", ours " + std::to_string(*ours);
        }
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " op " + std::to_string(op) + " player " +
                                               std::to_string(p) + (inTowns ? " numTowns " : " numHeroes ") +
                                               std::to_string(count) + ": " + d);
    }
    for (uint32_t off : {kGameTowns + 4, kGameTowns + 8, ec::kMines + 4, ec::kMines + 8}) Put32(s.g + off, 0);
    for (int p = 0; p < 8; ++p) std::memset(s.g + hs::kPlayers + 0x168 * size_t(p), 0, 0x168);
    std::printf("  numOfGivenArtifact %d, computeDailyGold %d, hasGivenArtifact %d, hasCapitol %d: %d equal, %d faulted "
                "on both sides, %d refused past +0x8b\n", cases[0], cases[1], cases[2], cases[3], compared, faulted,
                unknown);
    CHECK_EQ(bad, 0);
    CHECK(compared > 0);
}

// ADV-F12a: playerData::hasCapitol GOG 0x4b9c00 of a town's hacked owner byte 8..127 (town::canEverBuild's capitol
// check: the AI's and the town screen's building rules). m_players[owner] unchecked: the record lies over m_towns'
// vector (8) and the hero records (9..127); its +0x3e count and +0x40 town ids are hero bytes, written here into the
// image's heroes and read back into ours (HeroFromBytes, a round-trip check), then ours (town::HasCapitol over
// map::GameMemory) against the image's on the same record.
TEST(Diff_OorOwnerCapitol) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    const HeroTables t = s.Tables();
    std::mt19937 r(1212);
    int bad = 0, compared = 0, refused = 0, roundTrip = 0, withCapitol = 0, faultedBoth = 0;
    for (int it = 0; it < test::Cases(1200) && bad < 8; ++it) {
        EconomyCase c;
        BuildEconomy(r, s.g, t, c);
        if (c.towns.empty()) continue;
        static const int kOwners[] = {8, 9, 10, 11, 12, 13, 50, 100, 126, 127};
        const int p = r() % 3 ? int(8 + r() % 4) : kOwners[r() % std::size(kOwners)];
        const uint32_t record = hs::kPlayers + 0x168 * uint32_t(p);
        // The count and the ids: a few listed towns (now and then a hacked count or a -1 id).
        const int count = r() % 8 == 0 ? int(int8_t(r())) : int(r() % 4);
        std::vector<std::pair<uint32_t, uint8_t>> bytes{{record + 0x3e, uint8_t(count)}};
        for (int k = 0; k < 6; ++k)
            bytes.push_back({record + 0x40 + uint32_t(k), r() % 10 == 0 ? uint8_t(0xff) : uint8_t(r() % c.towns.size())});
        std::vector<int> touched;
        for (const auto& [at, v] : bytes) {
            s.g[at] = v;
            const int h = int((at - kGameHeroes) / kHeroStateSize);
            if (std::find(touched.begin(), touched.end(), h) == touched.end()) touched.push_back(h);
        }
        bool same = true;
        for (int h : touched) {
            HeroFromBytes(HeroAt(s.g, h), c.heroes[size_t(h)]);
            std::array<uint8_t, kHeroStateSize> back{};
            HeroToBytes(c.heroes[size_t(h)], back.data());
            for (const auto& [at, v] : bytes)
                if (int((at - kGameHeroes) / kHeroStateSize) == h && back[(at - kGameHeroes) % kHeroStateSize] != v) same = false;
        }
        if (!same) {
            ++roundTrip;
            for (int h : touched) WriteHero(HeroAt(s.g, h), c.heroes[size_t(h)]);
            continue;
        }
        h3::map::NewMapGame g;
        g.heroes = c.heroes;
        g.towns = c.towns;
        g.players = c.players;
        g.playerTowns = c.playerTowns;
        const std::optional<bool> ours = h3::town::HasCapitol(g, p);
        void* pd = s.g + record;
        int32_t theirs = 0;
        const uint32_t fault = throwcatch::CallGuarded([&] { theirs = int32_t(ref::CallThis<uint8_t>(nl::kHasCapitol, pd)); });
        std::string d;
        if (!ours) {
            ++refused;
            if (fault == EXCEPTION_ACCESS_VIOLATION) ++faultedBoth;
            else if (count >= 0 && count <= 6) d = "ours refused, the image ran (" + std::to_string(theirs) + ")";
        } else if (fault) {
            d = "ours " + std::to_string(int(*ours)) + ", the image faulted " + std::to_string(fault);
        } else {
            ++compared;
            withCapitol += *ours;
            if (theirs != int32_t(*ours)) d = "image " + std::to_string(theirs) + ", ours " + std::to_string(int(*ours));
        }
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " owner " + std::to_string(p) + " count " +
                                               std::to_string(count) + ": " + d);
    }
    for (uint32_t off : {kGameTowns + 4, kGameTowns + 8, ec::kMines + 4, ec::kMines + 8}) Put32(s.g + off, 0);
    std::printf("  %d equal (%d with a capitol), %d refused (%d faulted in the image too), %d not round-tripped\n",
                compared, withCapitol, refused, faultedBoth, roundTrip);
    CHECK_EQ(bad, 0);
    CHECK(compared > 0);
    CHECK(withCapitol > 0);
}
