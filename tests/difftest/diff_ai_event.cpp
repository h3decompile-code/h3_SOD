// Diff test of the adventure AI's value of a map object (h3/adv/ai_event.*): on the test maps game::newMap runs on
// both sides (newmap_stand.h) and, when both hold the same game, a few rounds follow: the AI's per-turn values of
// every player (playerData's AI resource values, average resource and artifact values, the magus hut values), the
// players' resources and visit flags, the current player, the day of the week and a few heroes (owner, movement,
// skills, army, spells, artifacts, visited objects, the AI's turn values of experience, power, knowledge, wells) are
// set on both sides at random; then aiValueOfEvent(hero, point, &moveCost) of the map's entrance cells (and a few other
// cells) with a random movement cost is compared with the image's (the value, the movement cost it leaves and the RNG).
// The counts by object type are printed; what the port does not reproduce (nullopt) is counted and left.
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ai_artifact_stand.h"
#include "difftest/newmap_stand.h"
#include "h3/adv/ai_event.h"
#include "h3/adv/hero_magic.h"
#include "h3/adv/pathfinder.h"
#include "h3/adv/terrain_cost.h"
#include "h3/combat/ai_spell_value.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::map;
using h3::game::HeroState;
using h3mtest::At;
using h3mtest::I32At;

namespace {

constexpr ref::Addr kValueOfEvent = {0x528520, 0};   // fastcall aiValueOfEvent(hero*, long& moveCost, point) -> long
constexpr ref::Addr kAiPlayers = {0x6929a0, 0};      // g_aiPlayers: 0x98 each, +4 the magus hut value
constexpr ref::Addr kLocalPlayer = {0x69ccf4, 0};    // g_netLocalGamePos
constexpr ref::Addr kPlayerBit = {0x69cd10, 0};      // u8
constexpr ref::Addr kInCampaign = {0x69779c, 0};     // u8
constexpr ref::Addr kInSetup = {0x698450, 0};        // u8 g_inSetup (getSkillValue weighs the army outside it)
constexpr ref::Addr kHeroGoldCost = {0x67814c, 0};
constexpr ref::Addr kTerrainStats = {0x6818b0, 0};   // aiExamineMap: double[4]
constexpr ref::Addr kVisibilityValues = {0x6925fc, 0};  // g_aiEventVisibilityValues: i32[232]
constexpr uint32_t kTeams = 0x1f879, kKeymasters = 0x4e364, kObeliskCount = 0x4e3e8, kObeliskVisits = 0x4e3e9;
constexpr uint32_t kDay = 0x1f63e, kDifficulty = 0x1f6d8, kCampaignIndex = 0x1f45c, kMapKind = 0x1f698;

void Put(uint8_t* p, const void* v, size_t n) { std::memcpy(p, v, n); }
template <class T>
T Get(const uint8_t* p) {
    T v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

// The exe's constants the port has as literals.
std::string CheckConstants() {
    struct D {
        uint32_t eng;
        double v;
    };
    static const D doubles[] = {{0x63ac30, 500.0},  {0x63ac48, 5.0},    {0x63ac40, 2.0},    {0x6405a0, 1000.0},
                                {0x6405a8, 175.0},  {0x6405b0, 200.0},  {0x6405c0, 2500.0}, {0x6405c8, 1200.0},
                                {0x6405d8, 620.0},  {0x6405e8, 480.0},  {0x6405f8, 320.0},  {0x640608, 2000.0},
                                {0x63b690, 10.0},   {0x63ac28, 3.0},    {0x63ac20, 1.2}};
    for (const D& d : doubles)
        if (*At<double>(ref::Addr{d.eng, 0}) != d.v) return "double at ENG " + std::to_string(d.eng);
    struct F {
        uint32_t eng;
        float v;
    };
    static const F floats[] = {{0x6405b8, 5.0f},   {0x6405d0, 10.0f},  {0x6405d4, 20.0f},  {0x6405e0, 465.0f},
                               {0x6405f0, 320.0f}, {0x640600, 160.0f}, {0x63e4f0, 1000.0f}, {0x63b6e0, 1.0f},
                               {0x63eb4c, 0.0f},   {0x63eb50, 0.25f},  {0x63eb54, 0.5f},   {0x63eb58, 0.75f},
                               {0x63eb5c, 1.0f},   {0x63eb60, 1.0f},   {0x63eb64, 1.0f}};
    for (const F& f : floats)
        if (*At<float>(ref::Addr{f.eng, 0}) != f.v) return "float at ENG " + std::to_string(f.eng);
    static const float purchase[11] = {0.0f, 0.2f, 0.25f, 0.3f, 0.35f, 0.4f, 0.45f, 0.5f, 0.55f, 0.6f, 0.6f};
    if (std::memcmp(At<float>(ref::Addr{0x678370, 0}), purchase, sizeof purchase) != 0) return "purchase efficiency";
    static const uint16_t market[6] = {250, 500, 250, 500, 500, 500};
    if (std::memcmp(At<uint16_t>(ref::Addr{0x68c4d2, 0}), market, sizeof market) != 0) return "market values";
    static const int32_t mines[7] = {2, 1, 2, 1, 1, 1, 1000};
    if (std::memcmp(At<int32_t>(ref::Addr{0x678288, 0}), mines, sizeof mines) != 0) return "mine production";
    return "";
}

// A real creature (a speed above 0: the AI's combat estimate divides by it).
int32_t RealCreature(const std::vector<h3::combat::CreatureStats>& stats, std::mt19937& r) {
    for (;;) {
        const int32_t t = int32_t(r() % 145);
        if (stats[size_t(t)].speed > 0) return t;
    }
}

// The fields of a hero the valuations read, at random (the position and the map's cover are left alone).
void RandomHero(HeroState& h, int owner, const std::vector<h3::combat::CreatureStats>& stats, std::mt19937& r) {
    h.owner = int8_t(r() % 12 == 0 ? int(r() % 8) : owner);
    h.movement = int32_t(r() % 3000);
    h.maxMovement = int32_t(1000 + r() % 1500);
    h.flags = 0;
    for (int k = 0; k < 4; ++k) h.flags |= 1u << (r() % 30);
    if (r() % 3 == 0) h.flags = 0;
    for (uint32_t& v : h.visitedObjects) v = r() % 3 == 0 ? r() : 0;
    h.level = int16_t(1 + r() % 25);
    h.heroClass = int32_t(r() % 18);
    h.aiExperienceEffectiveness = r() % 8 == 0 ? 0.0f : float(r() % 2000) / 100.0f;
    h.aiSpellPowerEffectiveness = r() % 3000;
    h.aiSpellLengthEffectiveness = r() % 3000;
    h.aiKnowledgeEffectiveness = r() % 3000;
    h.aiDoubleSpellPointsEffectiveness = r() % 3000;
    h.aiExtraSpellPointsEffectiveness = r() % 3000;
    h.aiAggressiveness = float(75 + r() % 51) / 100.0f;
    for (int8_t& p : h.primarySkill) p = int8_t(r() % 20);
    for (int8_t& s : h.secSkill) s = 0;
    h.secSkillCount = 0;
    for (int k = int(r() % 9); k > 0; --k) {
        const int s = int(r() % h3::game::kSecondarySkillCount);
        if (h.secSkill[s] == 0) h.secSkillPosition[s] = int8_t(++h.secSkillCount);
        h.secSkill[s] = int8_t(1 + r() % 3);
    }
    for (int k = 0; k < 7; ++k) {
        h.armyTypes[k] = r() % 3 == 0 ? -1 : r() % 10 == 0 ? (r() % 2 ? 10 : 11) : RealCreature(stats, r);
        h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : int32_t(1 + r() % (r() % 4 == 0 ? 2000 : 60));
    }
    for (int k = 0; k < 70; ++k) {
        h.learnedSpells[k] = uint8_t(r() % 5 == 0);
        h.availableSpells[k] = uint8_t(h.learnedSpells[k] || r() % 8 == 0);
    }
    h.bodyArtifacts[17] = {r() % 4 ? 0 : -1, -1};  // the spellbook
    for (int k = 0; k < 13; ++k) h.bodyArtifacts[k] = {r() % 5 == 0 ? int32_t(7 + r() % 120) : -1, -1};
    for (int k = 13; k < 17; ++k) h.bodyArtifacts[k] = {r() % 3 == 0 ? 3 + (k - 13) : -1, -1};
    h.backpackCount = uint8_t(r() % 6 == 0 ? 64 : r() % 10);
    h.unk11d = int32_t(r() % 5000);  // the bounty
    if (r() % 3 == 0) {
        h.destX = int32_t(r() % 300);
        h.destY = int32_t(r() % 300);
        h.destZ = int16_t(r() % 2);
    }
}

struct TypeCount {
    int compared = 0, refused = 0, nonzero = 0, moved = 0;
};

// cov20: valueOfTown's (GOG 0x52ab80) states no map draws, on one town per round (both sides), its entrance valued by
// every hero of the round; everything is put back at the round's end.
//  mode 1: an enemy town with a visiting hero (aiValueOfCombat of the visitor's army, 0x52acb1..0x52accb);
//  mode 2: the hero carries the Grail to its own town that is the build-grail victory's town (+5000000, 0x52ad64..
//          0x52ad88), or the transport-artifact victory's town with the artifact (+5000000, 0x52adf7);
//  mode 3: the capture-town victory at town A while the hero's own town B carries A's index as its id byte (a hacked
//          save): shouldGarrisonTown takes B for the target (getTownId gives A's index, compared with B's m_id), the
//          coordinates test right after it fails: the 5000000 / towns.size() arm (0x52b029..0x52b054); the current
//          player gets two heroes and the difficulty is above 0 for the round.
struct TownRound {
    int mode = 0;
    std::vector<uint32_t> points;
    NewMapGame* game = nullptr;
    uint8_t* g = nullptr;
    std::vector<std::pair<size_t, h3::game::TownState>> towns;
    std::vector<std::pair<int, HeroState>> heroes;
    std::array<uint8_t, 0x30> header{};
    std::array<uint8_t, 0x28> player{};
    int playerIndex = -1;
    uint8_t difficulty = 0;

    void SaveTown(size_t i) { towns.emplace_back(i, game->towns[i]); }
    void SaveHero(int id) { heroes.emplace_back(id, game->heroes[size_t(id)]); }
    void SetHeader(size_t off, const void* v, size_t len) {
        std::memcpy(game->map.header.raw.data() + off, v, len);
        std::memcpy(g + h3mtest::a::kMapInfo + off, v, len);
    }
    void Victory(uint8_t type, const h3::game::TownState& t) {
        SetHeader(0x30, &type, 1);
        const int32_t xyz[3] = {t.x, t.y, t.z};
        SetHeader(0x48, xyz, 12);
    }

    void Make(NewMapGame& gm, uint8_t* image, const std::vector<int>& heroIds, int cp, std::mt19937& rv) {
        game = &gm;
        g = image;
        std::memcpy(header.data(), game->map.header.raw.data() + 0x30, header.size());
        difficulty = g[kDifficulty];
        mode = int(rv() % 4);
        std::vector<size_t> own, enemy;
        for (size_t i = 0; i < game->towns.size(); ++i) (game->towns[i].owner == cp ? own : enemy).push_back(i);
        if (mode == 1 && !enemy.empty()) {
            const size_t t = enemy[rv() % enemy.size()];
            SaveTown(t);
            game->towns[t].visitingHero = heroIds[rv() % heroIds.size()];
            nmtest::WriteTown(g, t, game->towns[t]);
            points.push_back(Entrance(game->towns[t]));
        } else if (mode == 2 && !own.empty()) {
            const size_t t = own[rv() % own.size()];
            const int id = heroIds[0];
            SaveHero(id);
            HeroState& h = game->heroes[size_t(id)];
            h.owner = int8_t(cp);
            h.backpack[0] = {2, -1};  // the Grail
            if (h.backpackCount == 0) h.backpackCount = 1;
            nmtest::WriteHero(nmtest::HeroAt(g, id), h);
            if (rv() % 2) {
                Victory(4, game->towns[t]);
            } else {
                Victory(10, game->towns[t]);
                const int32_t art = 2;
                SetHeader(0x34, &art, 4);
                const uint8_t computer = uint8_t(rv() % 2);
                SetHeader(0x32, &computer, 1);
            }
            points.push_back(Entrance(game->towns[t]));
        } else if (mode == 3 && !own.empty() && game->towns.size() >= 2) {
            const size_t b = own[rv() % own.size()];
            size_t a = rv() % game->towns.size();
            if (a == b) a = (a + 1) % game->towns.size();
            Victory(6, game->towns[a]);
            SaveTown(b);
            game->towns[b].number = uint8_t(a);
            nmtest::WriteTown(g, b, game->towns[b]);
            uint8_t* pe = nmtest::PlayerAt(g, cp);
            playerIndex = cp;
            std::memcpy(player.data(), pe, player.size());
            if (int8_t(pe[1]) < 2 && heroIds.size() >= 2) {
                pe[1] = 2;
                for (int k = 0; k < 2; ++k) std::memcpy(pe + 8 + 4 * k, &heroIds[size_t(k)], 4);
            }
            if (!g[kDifficulty]) g[kDifficulty] = uint8_t(1 + rv() % 4);
            points.push_back(Entrance(game->towns[b]));
        } else {
            mode = 0;
        }
    }
    static uint32_t Entrance(const h3::game::TownState& t) { return h3::adv::MakePoint(t.x, t.y, t.z); }

    // oor-recheck (town-ai, its own stream): a town record moved off its entrance, as a hacked save writes it (the
    // record's x byte 255, past every map; the map cells still mark the town at the old entrance). valueOfTown at the
    // old entrance: game::getTownId finds no record there, the townId < 0 return (GOG 0x52ac20). A town another mode
    // changed is left alone.
    int displaced = 0;
    void Displace(std::mt19937& dv) {
        if (game->towns.empty() || dv() % 2) return;
        const size_t t = dv() % game->towns.size();
        for (const auto& e : towns)
            if (e.first == t) return;
        SaveTown(t);
        points.push_back(Entrance(game->towns[t]));
        game->towns[t].x = 255;
        nmtest::WriteTown(g, t, game->towns[t]);
        ++displaced;
    }

    ~TownRound() {
        if (!game) return;
        for (auto& e : towns) {
            game->towns[e.first] = e.second;
            nmtest::WriteTown(g, e.first, e.second);
        }
        for (auto& e : heroes) {
            game->heroes[size_t(e.first)] = e.second;
            nmtest::WriteHero(nmtest::HeroAt(g, e.first), e.second);
        }
        SetHeader(0x30, header.data(), header.size());
        if (playerIndex >= 0) std::memcpy(nmtest::PlayerAt(g, playerIndex), player.data(), player.size());
        g[kDifficulty] = difficulty;
    }
};

}  // namespace

TEST(Diff_AiValueOfEvent) {
    if (ref::CurrentBuild() == ref::Build::Rus) SKIP("GOG and ENG addresses only");
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    {
        const std::string d = s.CheckTables();
        if (!d.empty()) test::Fail(__FILE__, __LINE__, d);
        const std::string c = CheckConstants();
        if (!c.empty()) test::Fail(__FILE__, __LINE__, c);
    }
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
    uint8_t* bitSlot = At<uint8_t>(kPlayerBit);
    uint8_t* setupSlot = At<uint8_t>(kInSetup);
    const uint8_t savedBit = *bitSlot, savedSetup = *setupSlot;
    uint8_t* aiPlayers = At<uint8_t>(kAiPlayers);
    std::vector<uint8_t> savedAi(aiPlayers, aiPlayers + 8 * 0x98);
    // g_aiEventVisibilityValues as the game's startup leaves it (the stand does not run the static initializers).
    int32_t* visibility = At<int32_t>(kVisibilityValues);
    std::vector<int32_t> savedVisibility(visibility, visibility + 232);
    {
        static const int32_t pairs[] = {2,   1,  4,   100, 5,   200, 6,   400, 8,   100, 10,  500, 11,  1,  12,  10,
                                        13,  1000, 14, 1, 15, 1,   16,  10,  17,  10,  20,  10,  22,  1,  23,  100,
                                        24,  10, 25,  10,  28,  1,   29,  5,   30,  1,   31,  1,   32,  100, 35, 1,
                                        36,  1000, 37, 200, 38, 1,  39,  1,   41,  400, 42,  10,  43,  50, 45,  100,
                                        47,  50, 48,  10,  49,  10,  51,  100, 52,  1,   53,  20,  55,  10, 56,  1,
                                        57,  10, 58,  100, 60,  100, 61,  100, 62,  200, 63,  10,  64,  1,  78,  10,
                                        79,  10, 81,  20,  82,  10,  83,  10,  84,  10,  85,  10,  86,  10, 88,  10,
                                        89,  10, 90,  10,  93,  10,  94,  10,  96,  1,   98,  200, 100, 50, 101, 20,
                                        102, 100, 104, 50, 105, 1,   106, 1,   107, 50,  108, 10,  109, 10, 110, 1,
                                        111, 50, 112, 10,  113, 50};
        std::fill(visibility, visibility + 232, 0);
        for (size_t i = 0; i + 1 < std::size(pairs); i += 2) visibility[pairs[i]] = pairs[i + 1];
    }
    h3mtest::LoadMapStand& ls = *s.ls;
    uint8_t* g = ls.g;

    NewMapGame game;
    int bad = 0, maps0 = 0, calls = 0, refused = 0, rngDiff = 0, defended = 0, priced = 0, noneArtifacts = 0, luckHuts = 0;
    int townModeCounts[4] = {};  // cov20: the forced town entrances valued, by TownRound's mode
    int displacedTowns = 0;      // oor-recheck: town records moved off their entrance
    std::map<std::string, int> skipped;
    std::map<int32_t, TypeCount> byType;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size() && bad < 10; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        const nmtest::MapRun::Status st = run.Run();
        if (st != nmtest::MapRun::kRan) {
            ++skipped[st == nmtest::MapRun::kNotLoaded ? "not loaded" : "newMap not run"];
            continue;
        }
        if (!run.Compare(true).empty()) {
            ++skipped["newMap differs"];
            continue;
        }
        ++maps0;
        std::mt19937 r(uint32_t(mi * 7919 + 11));
        std::mt19937 rv(uint32_t(mi * 7919 + 11) ^ 0x20c020c0u);  // cov20's town states
        std::mt19937 rd(uint32_t(mi * 7919 + 11) ^ 0x52ac20u);     // oor-recheck's displaced towns
        MapBody& body = game.map.map.body;
        MapObjects& objects = game.map.map.objects;
        std::vector<h3::adv::QuestState> questStates;
        // The entrance cells, a few plain ones.
        std::vector<uint32_t> points;
        const int32_t size = body.size;
        for (size_t i = 0; i < body.cells.size(); ++i) {
            const int32_t x = int32_t(i % size_t(size)), y = int32_t(i / size_t(size) % size_t(size)),
                          z = int32_t(i / (size_t(size) * size_t(size)));
            if ((body.cells[i].flags & 0x1000) || r() % 200 == 0) points.push_back(h3::adv::MakePoint(x, y, z));
        }
        std::string where;
        for (int round = 0; round < 3 && where.empty(); ++round) {
            const int cp = int(r() % 8);
            // The players' AI values, resources and visit flags.
            for (int p = 0; p < 8; ++p) {
                uint8_t* pe = nmtest::PlayerAt(g, p);
                for (int k = 0; k < 7; ++k) {
                    const double v = k == 6 ? double(1 + r() % 4000) / 1e6 : double(r() % 4000) / 1000.0;
                    Put(pe + 0x128 + 8 * k, &v, 8);
                    const int32_t res = int32_t(r() % (k == 6 ? 40000 : 40));
                    Put(pe + 0x9c + 4 * k, &res, 4);
                }
                const int32_t avg = int32_t(r() % 3000);
                const float art = float(r() % 50000) / 10.0f;
                Put(pe + 0x160, &avg, 4);
                Put(pe + 0x164, &art, 4);
                for (int k = 0; k < 4; ++k) {
                    const uint32_t flags = r() % 3 == 0 ? r() : 0;
                    Put(pe + 0xb8 + 4 * k, &flags, 4);
                }
                const int32_t magus = int32_t(r() % 20000);
                Put(aiPlayers + 0x98 * p + 4, &magus, 4);
                for (int k = 0; k < 7; ++k) {  // g_aiPlayers' resource values (aiGetValueOfArtifact, getSkillValue)
                    const double v = k == 6 ? double(1 + r() % 4000) / 1e6 : double(r() % 4000) / 1000.0;
                    Put(aiPlayers + 0x98 * p + 0x60 + 8 * k, &v, 8);
                }
            }
            for (int k = 0; k < 8; ++k) g[kKeymasters + k] = uint8_t(r() % 3 == 0 ? r() : 0);
            for (int k = 0; k < 48; ++k) g[kObeliskVisits + k] = uint8_t(r() % 3 == 0 ? r() : 0);
            const uint16_t day = uint16_t(1 + r() % 7);
            Put(g + kDay, &day, 2);
            // One round in three: the loss condition "lose the town" at one of the map's towns (valueOfEnemyTown's
            // bonus for winning back the town the player must keep).
            if (!game.towns.empty() && r() % 3 == 0) {
                const h3::game::TownState& t = game.towns[r() % game.towns.size()];
                const uint8_t type = 0;
                const int32_t xyz[3] = {t.x, t.y, t.z};
                uint8_t* hdr = g + h3mtest::a::kMapInfo;
                auto set = [&](size_t off, const void* v, size_t len) {
                    std::memcpy(game.map.header.raw.data() + off, v, len);
                    std::memcpy(hdr + off, v, len);
                };
                set(0x7c, &type, 1);
                set(0x80, &xyz[0], 4);
                set(0x84, &xyz[1], 4);
                set(0x88, &xyz[2], 4);
            }
            // A creature reward on one bank in four (the griffin conservatory's angels, the dragon fly hive's wyverns:
            // aiValueOfEvent's and valueOfBank's reward creatures; no sampled map's bank rolled one).
            {
                const uint8_t* bankBase = reinterpret_cast<const uint8_t*>(uintptr_t(I32At(g + 0x4e3d8 + 4)));
                const size_t bankCount = bankBase ? size_t(I32At(g + 0x4e3d8 + 8) - I32At(g + 0x4e3d8 + 4)) / 0x6c : 0;
                for (size_t i = 0; i < game.lists.creatureBanks.size() && i < bankCount; ++i) {
                    if (r() % 4) continue;
                    h3::map::CreatureBank& cb = game.lists.creatureBanks[i];
                    cb.rewardType = int32_t(r() % 150);
                    cb.rewardCount = uint8_t(1 + r() % 30);
                    uint8_t* rec = const_cast<uint8_t*>(bankBase) + i * 0x6c;
                    Put(rec + 0x54, &cb.rewardType, 4);
                    rec[0x58] = cb.rewardCount;
                }
            }
            // The seer huts' visits and the quests' run-time fields (type 3: who defeated the hero, 4: who killed the
            // monster).
            {
                uint8_t* fm = g + h3mtest::o::kFullMap;
                uint8_t* huts = reinterpret_cast<uint8_t*>(uintptr_t(I32At(fm + 0x64)));
                const size_t hutCount = huts ? size_t(I32At(fm + 0x68) - I32At(fm + 0x64)) / 19 : 0;
                const size_t questCount = size_t(I32At(fm + 0xB8) - I32At(fm + 0xB4)) / 4;
                if (hutCount != objects.seerHuts.size() || questCount != objects.quests.size())
                    ++skipped["quest lists differ in size"];
                for (size_t i = 0; i < objects.seerHuts.size() && i < hutCount; ++i) {
                    const uint8_t v = uint8_t(r() % 3 == 0 ? r() : 0);
                    objects.seerHuts[i].visited = v;
                    huts[i * 19 + 4] = v;
                }
                // uitest14 (a stream of its own): one hut in four rewards luck (+1..+3, an amount left at +0x0D):
                // TSeerReward::getValue's luck arm, which falls into the resource arm (0x573af1).
                static std::mt19937 luckStream(0x573af1);
                for (size_t i = 0; i < objects.seerHuts.size() && i < hutCount; ++i) {
                    if (luckStream() % 4) continue;
                    h3::map::SeerHut& hut = objects.seerHuts[i];
                    hut.rewardType = 4;
                    hut.reward = int32_t(1 + luckStream() % 3);
                    hut.reward2 = int32_t(luckStream() % 4 == 0 ? luckStream() : luckStream() % 5000);
                    std::memcpy(huts + i * 19 + 5, &hut.rewardType, 4);
                    std::memcpy(huts + i * 19 + 9, &hut.reward, 4);
                    std::memcpy(huts + i * 19 + 13, &hut.reward2, 4);
                    ++luckHuts;
                }
                const uint32_t* quests = reinterpret_cast<const uint32_t*>(uintptr_t(I32At(fm + 0xB4)));
                questStates.assign(objects.quests.size(), h3::adv::QuestState{});
                for (size_t i = 0; i < objects.quests.size() && i < questCount && quests; ++i) {
                    uint8_t* q = reinterpret_cast<uint8_t*>(uintptr_t(quests[i]));
                    h3::adv::QuestState& qs = questStates[i];
                    if (objects.quests[i].type == 3) {
                        qs.defeatedBy = r() % 2 ? r() : 0;
                        Put(q + 0x48, &qs.defeatedBy, 4);
                    } else if (objects.quests[i].type == 4) {
                        qs.killer = int32_t(r() % 10) - 1;
                        Put(q + 0x4c, &qs.killer, 4);
                    }
                }
            }
            *At<int32_t>(kLocalPlayer) = cp;
            *session.active.p = uint32_t(uintptr_t(nmtest::PlayerAt(g, cp)));
            *bitSlot = uint8_t(1u << cp);
            *setupSlot = 0;
            // The heroes: those on the map and a few others.
            std::vector<int> heroIds;
            for (int i = 0; i < h3::game::kHeroCount; ++i)
                if (game.heroes[size_t(i)].isVisible && r() % 2 == 0) heroIds.push_back(i);
            while (heroIds.size() < 2) heroIds.push_back(int(r() % h3::game::kHeroCount));
            if (heroIds.size() > 3) heroIds.resize(3);
            for (const int id : heroIds) {
                HeroState& h = game.heroes[size_t(id)];
                RandomHero(h, cp, av.stats, r);
                nmtest::WriteHero(nmtest::HeroAt(g, id), h);
            }
            // cov20 (its own stream): valueOfTown's rare states on one of the map's towns, its entrance valued by every
            // hero of the round (forced points). Restored at the round's end.
            TownRound townRound;
            townRound.Make(game, g, heroIds, cp, rv);
            townRound.Displace(rd);
            displacedTowns += townRound.displaced;
            // Our world from the image (equal to our game after newMap) and the game.
            av.Read(g);
            // aiGetValueOfArtifact's canReplaceArtifactInSlot takes artifacts off the players' heroes and puts them back
            // (not always as they were): it works on the game's heroes on both sides.
            av.w.heroes = &game.heroes;
            std::vector<h3::adv::HeroUnder> under(game.heroes.size());
            for (size_t i = 0; i < under.size(); ++i)
                under[i] = {game.heroes[i].isVisible, game.heroes[i].objectTypeUnder, game.heroes[i].objectBelowFlag};
            av.w.magicTerrain = [&](const HeroState& hh) {
                return h3::adv::SpecialSpellTerrain(hh, body, objects, under);
            };
            h3::adv::AiEventWorld w;
            w.body = &body;
            w.objects = &objects;
            w.lists = &game.lists;
            w.header = &game.map.header;
            w.mapWidth = I32At(At<uint8_t>(ref::Addr{0x6783c8, 0x6773e8}));
            w.mapHeight = I32At(At<uint8_t>(ref::Addr{0x6783cc, 0x6773ec}));
            w.heroes = &game.heroes;
            w.towns = &game.towns;
            for (int p = 0; p < 8; ++p) {
                const uint8_t* pe = nmtest::PlayerAt(g, p);
                h3::adv::AiEventWorld::Player& wp = w.players[size_t(p)];
                wp.heroCount = int8_t(pe[1]);
                for (int k = 0; k < 8; ++k) wp.heroes[size_t(k)] = Get<int32_t>(pe + 8 + 4 * k);
                wp.puzzleGuess = Get<uint32_t>(pe + 0x39);
                wp.townCount = int8_t(pe[0x3e]);
                std::memcpy(wp.towns.data(), pe + 0x40, 48);
                std::memcpy(wp.resources.data(), pe + 0x9c, 28);
                wp.gardenFlags = Get<uint32_t>(pe + 0xb8);
                wp.springFlags = Get<uint32_t>(pe + 0xbc);
                wp.deadGuyFlags = Get<uint32_t>(pe + 0xc0);
                wp.leanToFlags = Get<uint32_t>(pe + 0xc4);
                std::memcpy(wp.resourceValue.data(), pe + 0x128, 56);
                wp.averageResourceValue = Get<int32_t>(pe + 0x160);
                wp.turnValueOfAvgArtifact = Get<float>(pe + 0x164);
                w.magusHutValue[size_t(p)] = Get<int32_t>(aiPlayers + 0x98 * p + 4);
                w.teams[size_t(p)] = int8_t(g[kTeams + p]);
                w.keymasters[size_t(p)] = g[kKeymasters + p];
            }
            for (int k = 0; k < 48; ++k) w.obeliskVisits[size_t(k)] = int8_t(g[kObeliskVisits + k]);
            w.obeliskCount = int8_t(g[kObeliskCount]);
            w.grailPresent = game.grail.present;
            w.grailX = game.grail.x;
            w.grailY = game.grail.y;
            w.grailZ = game.grail.z;
            w.day = day;
            w.date = {day, game.date.week, game.date.month};
            w.questStates = &questStates;
            w.creatureInfos = &s.db.creatures;
            w.stablesBonus = s.tables.movement->bonus[4];
            w.difficulty = int8_t(g[kDifficulty]);
            w.mapKind = I32At(g + kMapKind);
            w.inCampaign = *At<uint8_t>(kInCampaign);
            w.bigCampaignIndex = I32At(g + kCampaignIndex);
            w.localPlayer = cp;
            w.currentPlayer = cp;
            w.playerBit = *bitSlot;
            w.artifacts = &av.w;
            h3::combat::AiCombatWorld cw;
            cw.victoryType = int8_t(g[0x1f89c]);
            cw.victoryForComputer = int8_t(g[0x1f89e]);
            cw.victoryHeroId = I32At(g + 0x1f8d0);
            cw.lossType = int8_t(g[0x1f8e8]);
            cw.lossHeroId = I32At(g + 0x1f904);
            for (int p = 0; p < 8; ++p) {
                cw.teams[size_t(p)] = int8_t(g[kTeams + p]);
                cw.isHuman[size_t(p)] = nmtest::PlayerAt(g, p)[0xe2];
            }
            cw.localPlayer = cp;
            cw.difficulty = int8_t(g[kDifficulty]);
            cw.heroGoldCost = *At<int32_t>(kHeroGoldCost);
            // type_AI_player's attack bonuses as the image holds them (philAI::getTurnAIVars sets them per turn; an
            // earlier map's or test's AI turn may have left other values than the exe's).
            cw.attackComputerBonus = *At<float>(ref::Addr{0x6604f8, 0});
            cw.attackHumanBonus = *At<float>(ref::Addr{0x6604fc, 0});
            cw.levels = &levelConsts;
            cw.towns = av.w.towns;
            w.combat = &cw;
            w.levels = &levelConsts;
            h3::game::HeroWorld hw;
            hw.mapKind = w.mapKind;
            h3::game::HeroLevelWorld lev;
            lev.tables = &s.tables;
            lev.constants = &levelConsts;
            lev.world = &hw;
            lev.inSetup = 0;
            std::memcpy(lev.terrain, At<void>(kTerrainStats), sizeof lev.terrain);
            for (int p = 0; p < 8; ++p) {
                const uint8_t* pe = nmtest::PlayerAt(g, p);
                lev.localHuman[size_t(p)] = uint8_t(pe[0xe2] && pe[0xe1]);
                std::memcpy(&lev.goldValue[size_t(p)], aiPlayers + 0x98 * p + 0x90, 8);
            }
            const h3::combat::CombatContext& cc = av.w.c;
            lev.schoolValue = [&](const HeroState& hh, int skill) -> std::optional<int32_t> {
                const std::optional<int32_t> t = h3::adv::SpecialSpellTerrain(hh, body, objects, under);
                if (!t) return std::nullopt;
                return h3::combat::SchoolValue(hh, skill, *t, cc);
            };
            w.level = &lev;
            h3::adv::GrowthWorld gw;
            gw.creatures = &s.db.creatures;
            gw.townConstants = &s.townConsts;
            gw.tables = &s.tables;
            gw.heroes = &game.heroes;
            gw.towns = &game.towns;
            gw.players = &game.players;
            gw.playerTowns = &game.playerTowns;
            gw.body = &body;
            w.growth = &gw;

            for (const int id : heroIds) {
                const HeroState& h = game.heroes[size_t(id)];
                uint8_t* he = nmtest::HeroAt(g, id);
                for (size_t pi = 0; pi < points.size() + townRound.points.size() && where.empty(); ++pi) {
                    const bool forced = pi >= points.size();
                    if (!forced && points.size() > 150 && r() % points.size() >= 150) continue;
                    const uint32_t point = forced ? townRound.points[pi - points.size()] : points[pi];
                    const int32_t x = h3::adv::PointX(point), y = h3::adv::PointY(point), z = h3::adv::PointZ(point);
                    const MapCell& cell = body.cells[size_t((z * size + y) * size + x)];
                    TypeCount& tc = byType[(cell.flags & 0x1000) ? cell.objectType : -1];
                    if (forced) ++townModeCounts[townRound.mode];
                    const int32_t cost0 = r() % 4 == 0 ? int32_t(r() % 300) : int32_t(r() % 3000);
                    int32_t ourCost = cost0;
                    const uint32_t seed = uint32_t(r());
                    ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                    game.rng.Seed(seed);
                    if (std::getenv("H3_AE_TRACE")) {
                        std::fprintf(stderr, "ours at (%d,%d,%d) type %d\n", x, y, z, cell.objectType);
                        std::fflush(stderr);
                    }
                    // Round 8 (its own stream): a map artifact that is not customized made "defended" one time in
                    // three (the price field 6 with a guard type and count, as a hacked map writes it): the artifact's
                    // guard fight is valued (armyGroup, aiValueOfCombat).
                    const size_t cellIndex = size_t((z * size + y) * size + x);
                    uint8_t* imageCell = const_cast<uint8_t*>(h3mtest::Ptr(g + h3mtest::o::kFullMap + 0xD0)) +
                                         cellIndex * h3::map::kCellSize;
                    const uint32_t savedSetup = body.cells[cellIndex].setup;
                    std::mt19937 rx(seed ^ 0x8d8d8d8du);
                    if (cell.objectType == 5 && (cell.flags & 0x1000) && int32_t(cell.setup) >= 0 && rx() % 3 == 0) {
                        const uint32_t type = rx() % 8 == 0 ? rx() % 512 : rx() % 145;
                        const uint32_t count = rx() % 6 == 0 ? rx() % 0x4000 : 1 + rx() % 60;
                        const uint32_t s2 = (savedSetup & 0x0001e000u) | 6u | (type << 4) | (count << 17);
                        body.cells[cellIndex].setup = s2;
                        std::memcpy(imageCell, &s2, 4);
                        ++defended;
                    } else if (cell.objectType == 5 && (cell.flags & 0x1000) && int32_t(cell.setup) >= 0 && rx() % 2 == 0) {
                        // net/debug round 2: an artifact for a price (2 / 3: Wisdom / Leadership; 1: 2000 gold; 4 / 5: gold and 3 / 5 of the
                        // resource in bits 13..16): netValueOfArtifact (the owner's gold and resource against it).
                        static const uint32_t kPrices[] = {1, 2, 3, 4, 5};
                        const uint32_t s2 = (savedSetup & ~0x0001e00fu) | kPrices[rx() % 5] | ((rx() % 7) << 13);
                        body.cells[cellIndex].setup = s2;
                        std::memcpy(imageCell, &s2, 4);
                        ++priced;
                    }
                    struct RestoreSetup {
                        MapCell& c;
                        uint8_t* image;
                        uint32_t v;
                        ~RestoreSetup() {
                            c.setup = v;
                            std::memcpy(image, &v, 4);
                        }
                    } restoreSetup{body.cells[cellIndex], imageCell, savedSetup};
                    // uitest14 (a stream of its own): one map artifact in six of a hacked map whose subtype is -1:
                    // aiGetValueOfArtifact's 0 for no artifact, raised to aiValueOfEvent's floor of 10 (0x5280fd).
                    static std::mt19937 noArtifact(0x5280fd);
                    const int16_t savedSubtype = body.cells[cellIndex].objectSubtype;
                    if (cell.objectType == 5 && (cell.flags & 0x1000) && noArtifact() % 6 == 0) {
                        const int16_t none = -1;
                        body.cells[cellIndex].objectSubtype = none;
                        std::memcpy(imageCell + 0x22, &none, 2);
                        ++noneArtifacts;
                    }
                    struct RestoreSubtype {
                        MapCell& c;
                        uint8_t* image;
                        int16_t v;
                        ~RestoreSubtype() {
                            c.objectSubtype = v;
                            std::memcpy(image + 0x22, &v, 2);
                        }
                    } restoreSubtype{body.cells[cellIndex], imageCell, savedSubtype};
                    // aiGetValueOfArtifact's canReplaceArtifactInSlot takes artifacts off our heroes (av.w.heroes) and
                    // puts them back: a refusal half way leaves them changed while the image does not run - our heroes
                    // as they were then.
                    const std::vector<HeroState> heroesBefore = game.heroes;
                    const std::optional<int32_t> ours = h3::adv::AiValueOfEvent(h, point, ourCost, w);
                    if (!ours) {
                        game.heroes = heroesBefore;
                        ++tc.refused;
                        ++refused;
                        continue;
                    }
                    const int ourRand = ref::CallCdecl<int>(h3mtest::o::kRand);
                    ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                    int32_t theirCost = cost0;
                    const int32_t theirs =
                        ref::CallFast<int32_t>(kValueOfEvent, static_cast<void*>(he), static_cast<void*>(&theirCost), point);
                    const int theirRand = ref::CallCdecl<int>(h3mtest::o::kRand);
                    ++calls;
                    ++tc.compared;
                    tc.nonzero += theirs != 0;
                    tc.moved += theirCost != cost0;
                    if (ourRand != theirRand) ++rngDiff;
                    if (theirs != *ours || theirCost != ourCost || ourRand != theirRand)
                        where = name + ": hero " + std::to_string(id) + " at (" + std::to_string(x) + ", " +
                                std::to_string(y) + ", " + std::to_string(z) + ") type " +
                                std::to_string(cell.objectType) + "/" + std::to_string(cell.objectSubtype) + " setup " +
                                std::to_string(cell.setup) + " cost " + std::to_string(cost0) + ": ours " +
                                std::to_string(*ours) + " (cost " + std::to_string(ourCost) + "), theirs " +
                                std::to_string(theirs) + " (cost " + std::to_string(theirCost) + ")" +
                                (ourRand != theirRand ? ", rand" : "");
                }
            }
        }
        if (!where.empty()) fail(where);
    }
    *bitSlot = savedBit;
    *setupSlot = savedSetup;
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::copy(savedVisibility.begin(), savedVisibility.end(), visibility);
    std::printf("  %d maps after newMap; %d values compared, %d not reproduced; %d artifacts made defended, %d priced, %d "
                "of subtype -1\n", maps0, calls, refused, defended, priced, noneArtifacts);
    std::printf("  %d seer huts made luck rewards (uitest14)\n", luckHuts);
    std::printf("  town states (cov20): %d visited enemy towns, %d grail / transport victory towns, %d capture targets by "
                "a town's id byte valued\n", townModeCounts[1], townModeCounts[2], townModeCounts[3]);
    std::printf("  oor-recheck: %d town records moved off their entrance (valueOfTown's no-town return)\n", displacedTowns);
    CHECK(displacedTowns > 0);
    for (const auto& e : byType)
        std::printf("  type %d: %d compared (%d not 0, %d moved), %d not reproduced\n", e.first, e.second.compared,
                    e.second.nonzero, e.second.moved, e.second.refused);
    for (const auto& e : skipped) std::printf("  skipped: %s: %d\n", e.first.c_str(), e.second);
    // Coverage: the valuations must have run (not only the 0 of plain cells).
    int nonzero = 0;
    for (const auto& e : byType) nonzero += e.second.nonzero;
    CHECK(calls > 1000 || !test::Full());
    CHECK(nonzero > 100);
    CHECK(byType[54].nonzero > 10);  // monsters (aiValueOfCombat)
    CHECK(byType[79].nonzero > 10);  // resources
    // The swapper and purchaser (garrisons, heroes, dwellings), towns, seer huts, observatories, sirens.
    for (const int32_t type : {17, 33, 34, 58, 83, 92, 98}) CHECK(byType[type].nonzero > 5);
    CHECK(byType[31].moved + byType[64].moved + byType[94].moved > 5);  // the movement bonuses
    CHECK_EQ(bad, 0);
}
