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
#include "difftest/hd_army_bias.h"
#include "difftest/newmap_stand.h"
#include "difftest/throw_catch.h"
#include "h3/map/overlaid_player.h"
#include "h3/adv/ai_event.h"
#include "h3/adv/hero_magic.h"
#include "h3/adv/pathfinder.h"
#include "h3/adv/terrain_cost.h"
#include "h3/map/player_record.h"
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
    hdbias::BiasArmy(h.armyTypes, h.armyCounts, 7, r, true);  // the HD stand's H3_HD_ARMY_BIAS (QCoverflow)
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
    // The players' records as the image holds them (DI-Q8-11: a resource 7..15 reads the record past m_resources).
    h3::map::ScopedPlayerRecordSource recordSource([g](int p, h3::map::PlayerRecordBytes& rec) {
        std::memcpy(rec.data(), nmtest::PlayerAt(g, p), rec.size());
        return true;
    });
    int oddResources = 0;  // DI-Q8-11: priced artifacts and campfires of a resource 7..15

    NewMapGame game;
    int bad = 0, maps0 = 0, calls = 0, refused = 0, rngDiff = 0, defended = 0, priced = 0, noneArtifacts = 0, luckHuts = 0, f04Hacks = 0, f04Mine7 = 0, f04Scrolls = 0;
    int swanWraps = 0;  // OOR-12a: swan ponds valued with a movement near INT_MAX
    int townModeCounts[4] = {};  // cov20: the forced town entrances valued, by TownRound's mode
    int displacedTowns = 0;      // oor-recheck: town records moved off their entrance
    int hillFortCosts = 0;       // L1-01: Hill Fort valuations with a modded upgrade cost
    int ownerlessCompared = 0, ownerlessNonTrigger = 0, ownerlessRefused = 0, ownerlessFaults = 0;  // OORR-Q7-10
    std::map<int32_t, int> ownerlessGaps;  // OORR-Q7-10: ours refused, the image ran, by object type
    int spoiledMaps = 0;  // maps left after an image fault (its half-done work stays in the image's game)
    // AI-11: the synthetic entrances by object type (compared / both refused or faulted / ours refused, the image ran /
    // the image faulted, ours ran), and the donors' share.
    std::map<int32_t, std::array<int, 4>> synthByType;
    int synthDonor = 0, synthBare = 0, synthListed = 0, synthDwellings = 0, synthNoList = 0;  // AI-11: bare setups indexing a list, dwellings moved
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
        // AI-11: the map's entrance cells by object type (the donors of the synthetic entrances) and its plain land
        // cells (the hosts).
        std::map<int32_t, std::vector<size_t>> donors;
        std::vector<size_t> hosts;
        for (size_t i = 0; i < body.cells.size(); ++i) {
            const MapCell& c = body.cells[i];
            if (c.flags & 0x1000) donors[c.objectType].push_back(i);
            else if (c.objectType == 0 && c.terrain < 8 && (i * 2654435761u >> 24) % 16 == 0) hosts.push_back(i);
        }
        std::string where;
        // A fault of the image (CallGuarded) drops its stack without unwinding: what aiValueOfEvent had half done
        // (canReplaceArtifactInSlot's artifacts taken off the heroes) stays in the image's game, so the map ends there.
        bool spoiled = false;
        for (int round = 0; round < 3 && where.empty() && !spoiled; ++round) {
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
                // AI-F04 (a stream of its own): one seer hut in five rewards a secondary skill past the 28 or a spell
                // past the 70 (getSeerSkillRewardValue / valueOfLearning read the hero record unchecked).
                static std::mt19937 f04Huts(0xa1f04);
                for (size_t i = 0; i < objects.seerHuts.size() && i < hutCount; ++i) {
                    if (f04Huts() % 5) continue;
                    h3::map::SeerHut& hut = objects.seerHuts[i];
                    static const int32_t kSkills[] = {28, 29, 40, 56, 100, -1, -10};
                    static const int32_t kSpells[] = {70, 75, 80, 81, -1, -5};
                    if (f04Huts() % 2) {
                        hut.rewardType = 7;
                        hut.reward = kSkills[f04Huts() % 7];
                        hut.reward2 = int32_t(1 + f04Huts() % 3);
                    } else {
                        hut.rewardType = 9;
                        hut.reward = kSpells[f04Huts() % 6];
                    }
                    std::memcpy(huts + i * 19 + 5, &hut.rewardType, 4);
                    std::memcpy(huts + i * 19 + 9, &hut.reward, 4);
                    std::memcpy(huts + i * 19 + 13, &hut.reward2, 4);
                    ++f04Hacks;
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
            // AI-F04 (a stream of its own): one mine / lighthouse and one garrison in three owned by a player byte past
            // 7 (onSameTeam reads the map header's next bytes: header+0x0d+owner).
            {
                static std::mt19937 f04Owners(0xa1f05);
                static const uint8_t kOwners[] = {8, 10, 15, 18, 40, 100, 127};
                auto hackOwners = [&](uint32_t vecOff, auto& list) {
                    const uint8_t* base = reinterpret_cast<const uint8_t*>(uintptr_t(I32At(g + vecOff + 4)));
                    const size_t n = base ? size_t(I32At(g + vecOff + 8) - I32At(g + vecOff + 4)) / 0x40 : 0;
                    for (size_t i = 0; i < list.size() && i < n; ++i) {
                        if (f04Owners() % 3) continue;
                        const uint8_t owner = kOwners[f04Owners() % 7];
                        list[i].owner = owner;
                        const_cast<uint8_t*>(base)[i * 0x40] = owner;
                        ++f04Hacks;
                    }
                };
                hackOwners(0x4e388, objects.mines);
                hackOwners(0x4e3a8, objects.garrisons);
                // q6 (a stream of its own): one mine in three of type 7 (valueOfMine reads the exe word after
                // g_mineCharacteristics and the player record's bytes after rv[6]).
                static std::mt19937 f04Mines(0xa1f06);
                const uint8_t* mineBase = reinterpret_cast<const uint8_t*>(uintptr_t(I32At(g + 0x4e388 + 4)));
                const size_t mineCount = mineBase ? size_t(I32At(g + 0x4e388 + 8) - I32At(g + 0x4e388 + 4)) / 0x40 : 0;
                for (size_t i = 0; i < objects.mines.size() && i < mineCount; ++i) {
                    if (f04Mines() % 3 || objects.mines[i].type > 6) continue;
                    objects.mines[i].type = 7;
                    const_cast<uint8_t*>(mineBase)[i * 0x40 + 1] = 7;
                    ++f04Hacks;
                    ++f04Mine7;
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
                // OORR-Q7-10 (its own stream): one hero in four of a hacked save with an owner byte 0x80..0xFF:
                // hero::getPlayer GOG 0x4e56b0 gives NULL (block 0x4e56b7), which aiValueOfEvent stores first
                // (0x52804d) and reads only in the arms that use the player.
                static std::mt19937 ownerless(0x4e56b7);
                if (ownerless() % 4 == 0) {
                    static const int8_t kOwners[] = {-1, -1, -128, -50, -2};
                    h.owner = kOwners[ownerless() % 5];
                }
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
            // OORR-Q7-10: an ownerless hero's playerData over the game object (both sides' bytes are the same).
            av.w.overlaidPlayerByte = [&game](int32_t p, uint32_t off) { return h3::map::OverlaidPlayer(game, p).U8(off); };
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
            gw.game = h3::model::GameOf(game);
            gw.body = &body;
            w.growth = &gw;

            for (const int id : heroIds) {
                const HeroState& h = game.heroes[size_t(id)];
                uint8_t* he = nmtest::HeroAt(g, id);
                for (size_t pi = 0; pi < points.size() + townRound.points.size() && where.empty() && !spoiled; ++pi) {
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
                        const uint32_t price = kPrices[rx() % 5];
                        uint32_t resource = rx() % 7;
                        // DI-Q8-11 (its own stream): one time in three a hacked resource 7..15 (the 4-bit field).
                        std::mt19937 rq(seed ^ 0x529810u);
                        if (price >= 4 && rq() % 3 == 0) {
                            resource = 7 + rq() % 9;
                            ++oddResources;
                        }
                        const uint32_t s2 = (savedSetup & ~0x0001e00fu) | price | (resource << 13);
                        body.cells[cellIndex].setup = s2;
                        std::memcpy(imageCell, &s2, 4);
                        ++priced;
                    } else if (cell.objectType == 12 && (cell.flags & 0x1000)) {
                        // DI-Q8-11 (its own stream): a campfire of a hacked resource 7..15 one time in two.
                        std::mt19937 rq(seed ^ 0x12c4u);
                        if (rq() % 2 == 0) {
                            const uint32_t s2 = (savedSetup & ~0xfu) | (7 + rq() % 9);
                            body.cells[cellIndex].setup = s2;
                            std::memcpy(imageCell, &s2, 4);
                            ++oddResources;
                        }
                    } else if (cell.objectType == 93 && (cell.flags & 0x1000) && int32_t(cell.setup) >= 0) {
                        // q6 AI-F04 (a stream of its own): a spell scroll of a spell past the 70 one time in two
                        // (valueOfScroll's spellIsAvailable and aiGetValueOfArtifact read the hero record unchecked).
                        std::mt19937 rs(seed ^ 0x5c7011u);
                        static const uint32_t kSpells[] = {70, 72, 75, 80, 81, 100, 127, 200, 255};
                        if (rs() % 2 == 0) {
                            const uint32_t s2 = kSpells[rs() % 9];
                            body.cells[cellIndex].setup = s2;
                            std::memcpy(imageCell, &s2, 4);
                            ++f04Scrolls;
                        }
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
                    // L1-01 (a stream of its own): at a Hill Fort, one time in two, a modded creature table where the
                    // first upgradable stack's upgrade is cheaper in a resource than its base and the second's costs
                    // more of it than the current player has: getUpgradeCost GOG 0x54e750 gives the cheaper one 0
                    // (the second stays unaffordable); an unclamped negative cost would raise the funds and buy it.
                    struct CostPatch {
                        int32_t type, resource, ours, theirs;
                        uint8_t* image;
                    };
                    std::vector<CostPatch> costPatches;
                    std::mt19937 rh(seed ^ 0x54e750u);
                    if (cell.objectType == 35 && (cell.flags & 0x1000) && rh() % 2 == 0) {
                        uint8_t* table = *At<uint8_t*>(ref::Addr{0x6747b0, 0x6737d0});
                        const int resource = int(rh() % 6);  // not gold (its upgrade factor)
                        const int32_t funds = w.players[size_t(cp)].resources[size_t(resource)];
                        int slots[2] = {-1, -1}, found = 0;
                        int32_t ups[2] = {-1, -1};
                        for (int k = 0; k < 7 && found < 2; ++k) {
                            const int32_t t = h.armyTypes[k];
                            if (t < 0 || t >= 145 || h.armyCounts[k] <= 0 || h.armyCounts[k] > 10000) continue;
                            if (w.mapKind == 0 && t >= 112 && t <= 115) continue;  // RoE elementals: no upgrade
                            const int32_t up = h3::game::CreatureUpgrade(t, av.tables);
                            if (up < 0 || up >= 145 || (found == 1 && (up == ups[0] || t == ups[0] ||
                                                                       up == h.armyTypes[slots[0]])))
                                continue;
                            slots[found] = k;
                            ups[found++] = up;
                        }
                        if (found == 2 && funds >= 0 && funds < 1000000) {
                            const int32_t n0 = h.armyCounts[slots[0]], n1 = h.armyCounts[slots[1]];
                            const int32_t base0 = av.stats[size_t(h.armyTypes[slots[0]])].cost[resource];
                            const int32_t base1 = av.stats[size_t(h.armyTypes[slots[1]])].cost[resource];
                            const int32_t need1 = funds / n1 + 1;              // > funds for the second stack
                            const int32_t give0 = (need1 * n1 - funds) / n0 + 1;  // what an unclamped first adds back
                            const int32_t newCost[2] = {base0 - give0, base1 + need1};
                            for (int j = 0; j < 2; ++j) {
                                uint8_t* p = table + size_t(ups[j]) * 0x74 + 0x20 + 4 * size_t(resource);
                                int32_t theirs;
                                std::memcpy(&theirs, p, 4);
                                costPatches.push_back({ups[j], resource, av.stats[size_t(ups[j])].cost[resource], theirs, p});
                                av.stats[size_t(ups[j])].cost[resource] = newCost[j];
                                std::memcpy(p, &newCost[j], 4);
                            }
                            ++hillFortCosts;
                        }
                    }
                    struct RestoreCosts {
                        std::vector<CostPatch>& v;
                        std::vector<h3::combat::CreatureStats>& stats;
                        ~RestoreCosts() {
                            for (auto it = v.rbegin(); it != v.rend(); ++it) {
                                stats[size_t(it->type)].cost[it->resource] = it->ours;
                                std::memcpy(it->image, &it->theirs, 4);
                            }
                        }
                    } restoreCosts{costPatches, av.stats};
                    // aiGetValueOfArtifact's canReplaceArtifactInSlot takes artifacts off our heroes (av.w.heroes) and
                    // puts them back: a refusal half way leaves them changed while the image does not run - our heroes
                    // as they were then.
                    const std::vector<HeroState> heroesBefore = game.heroes;
                    const std::optional<int32_t> ours = h3::adv::AiValueOfEvent(h, point, ourCost, w);
                    if (!ours && h.owner < 0) {
                        // OORR-Q7-10: an ownerless hero's refusal must be the image's fault through the NULL player.
                        game.heroes = heroesBefore;
                        ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                        int32_t theirCost = cost0;
                        const uint32_t fault = throwcatch::CallGuarded([&] {
                            ref::CallFast<int32_t>(kValueOfEvent, static_cast<void*>(he), static_cast<void*>(&theirCost),
                                                   point);
                        });
                        // OORR-Q7-10: an ownerless hero's refusal: the image's fault through the NULL player (alike; the
                        // map ends), or a gap where the image reads on (counted by type, as the test's other refusals).
                        ++ownerlessRefused;
                        ownerlessFaults += fault != 0;
                        if (fault) spoiled = true;
                        else ++ownerlessGaps[cell.objectType];
                        continue;
                    }
                    if (!ours) {
                        game.heroes = heroesBefore;
                        ++tc.refused;
                        ++refused;
                        continue;
                    }
                    ownerlessCompared += h.owner < 0;
                    ownerlessNonTrigger += h.owner < 0 && !(cell.flags & 0x1000);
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
                    // OOR-12a: a swan pond with a hacked save's movement near INT_MAX (the image's moveCost + 200 by LEA
                    // wraps; the larger of cost and movement after it): value and cost compared once more.
                    if (where.empty() && cell.objectType == 14 && (cell.flags & 0x1000)) {
                        std::mt19937 rw(seed ^ 0x5a4a11u);
                        HeroState& hm = game.heroes[size_t(id)];
                        const int32_t savedMove = hm.movement;
                        const int32_t move = INT32_MAX - int32_t(rw() % 300);
                        const int32_t cost1 = move - int32_t(rw() % 400) + 100;
                        hm.movement = move;
                        std::memcpy(he + 0x4d, &move, 4);
                        int32_t ourCost1 = cost1, theirCost1 = cost1;
                        ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                        game.rng.Seed(seed);
                        const std::optional<int32_t> ours1 = h3::adv::AiValueOfEvent(hm, point, ourCost1, w);
                        if (ours1) {
                            ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                            const int32_t theirs1 = ref::CallFast<int32_t>(kValueOfEvent, static_cast<void*>(he),
                                                                           static_cast<void*>(&theirCost1), point);
                            ++swanWraps;
                            if (theirs1 != *ours1 || theirCost1 != ourCost1)
                                where = name + ": swan pond, movement " + std::to_string(move) + " cost " +
                                        std::to_string(cost1) + ": ours " + std::to_string(*ours1) + " (cost " +
                                        std::to_string(ourCost1) + "), theirs " + std::to_string(theirs1) +
                                        " (cost " + std::to_string(theirCost1) + ")";
                        }
                        hm.movement = savedMove;
                        std::memcpy(he + 0x4d, &savedMove, 4);
                    }
                }
                // AI-11 (re/tasks/ai.md; its own stream, the main stream's cases unchanged): synthetic entrances of every
                // object type 0..231 in turn on a plain land cell of the map (four per hero and round; 12 under
                // H3_FULL), so the types no sampled map holds are valued too. The cell takes the type with the
                // subtype and setup of a donor (an entrance of that type elsewhere on the map: its records are the
                // map's own) or, without one, subtype 0..7 and setup 0..3 (the first records of the type's list).
                // The players' visit flags, resources and the heroes' armies are the round's random ones. Value, cost
                // and the RNG compared; the image runs guarded: a fault of the image where ours refuses is alike, a
                // fault where ours runs is counted (a type whose records the bare setup misses).
                static std::mt19937 synth(0xa111);
                static uint32_t synthNext = 0;
                for (int k = 0; k < (test::Full() ? 12 : 4) && where.empty() && !spoiled && !hosts.empty(); ++k) {
                    const int32_t type = int32_t(synthNext++ % 232);
                    const size_t ci = hosts[synth() % hosts.size()];
                    MapCell& hc = body.cells[ci];
                    uint8_t* ic = const_cast<uint8_t*>(h3mtest::Ptr(g + h3mtest::o::kFullMap + 0xD0)) +
                                  ci * h3::map::kCellSize;
                    const MapCell savedCell = hc;
                    std::array<uint8_t, 0x26> savedImage{};
                    std::memcpy(savedImage.data(), ic, savedImage.size());
                    bool noList = false;
                    const auto donor = donors.find(type);
                    if (donor != donors.end() && !donor->second.empty()) {
                        const MapCell& dc = body.cells[donor->second[synth() % donor->second.size()]];
                        hc.objectSubtype = dc.objectSubtype;
                        hc.setup = dc.setup;
                        ++synthDonor;
                    } else {
                        hc.objectSubtype = int16_t(synth() % 8);
                        hc.setup = synth() % 4;
                        // A type whose setup indexes a record list: a record of this map (the original reads past
                        // the vector for an index beyond it - heap memory, not reproduced).
                        auto index = [&](size_t n, uint32_t shift) {
                            if (n) hc.setup = uint32_t(synth() % n) << shift;
                            else noList = true;
                            ++synthListed;
                        };
                        switch (type) {
                        case 6: index(std::min<size_t>(objects.blackBoxes.size(), 0x400), 0); break;
                        case 7: index(game.lists.blackMarkets.size(), 0); break;
                        case 16: case 24: case 25: case 84: case 85:
                            index(std::min<size_t>(game.lists.creatureBanks.size(), 0x1000), 13);
                            break;
                        case 33: case 219: index(objects.garrisons.size(), 0); break;
                        case 42: case 53: case 220: index(objects.mines.size(), 0); break;
                        case 83: index(objects.seerHuts.size(), 0); break;
                        case 104: index(std::min<size_t>(game.lists.universities.size(), 0x1000), 13); break;
                        default: break;
                        }
                        ++synthBare;
                    }
                    if (noList || ((type == 17 || type == 20) && objects.dwellings.empty())) {
                        hc = savedCell;  // no record of the type's list on this map
                        ++synthNoList;
                        continue;
                    }
                    // Dwellings (17, 20) are found by their entrance: one of the map's moved onto the cell, both
                    // sides, put back after the case.
                    struct MovedDwelling {
                        h3::map::Dwelling* d = nullptr;
                        uint8_t* image = nullptr;
                        uint8_t was[3] = {};
                        ~MovedDwelling() {
                            if (!d) return;
                            d->x = was[0];
                            d->y = was[1];
                            d->z = was[2];
                            std::memcpy(image, was, 3);
                        }
                    } moved;
                    if ((type == 17 || type == 20) && !objects.dwellings.empty()) {
                        const h3mtest::ImageVec v = h3mtest::Vec(g + 0x4e398, 0x5c);
                        const size_t di = synth() % objects.dwellings.size();
                        if (v.count == objects.dwellings.size()) {
                            moved.d = &objects.dwellings[di];
                            moved.image = const_cast<uint8_t*>(v.At(di, 0x5c)) + 0x54;
                            std::memcpy(moved.was, moved.image, 3);
                            const size_t hi = size_t(&hc - body.cells.data());
                            moved.d->x = uint8_t(hi % size_t(size));
                            moved.d->y = uint8_t(hi / size_t(size) % size_t(size));
                            moved.d->z = uint8_t(hi / (size_t(size) * size_t(size)));
                            const uint8_t xyz[3] = {moved.d->x, moved.d->y, moved.d->z};
                            std::memcpy(moved.image, xyz, 3);
                            ++synthDwellings;
                        }
                    }
                    hc.objectType = type;
                    hc.flags = uint16_t(hc.flags | 0x1000);
                    std::memcpy(ic, &hc.setup, 4);
                    std::memcpy(ic + 0x0c, &hc.flags, 2);
                    std::memcpy(ic + 0x1e, &hc.objectType, 4);
                    std::memcpy(ic + 0x22, &hc.objectSubtype, 2);
                    struct RestoreCell {
                        MapCell& c;
                        const MapCell& was;
                        uint8_t* image;
                        const std::array<uint8_t, 0x26>& bytes;
                        ~RestoreCell() {
                            c = was;
                            std::memcpy(image, bytes.data(), bytes.size());
                        }
                    } restoreCell{hc, savedCell, ic, savedImage};
                    const int32_t x = int32_t(ci % size_t(size)), y = int32_t(ci / size_t(size) % size_t(size)),
                                  z = int32_t(ci / (size_t(size) * size_t(size)));
                    const uint32_t point = h3::adv::MakePoint(x, y, z);
                    const int32_t cost0 = int32_t(synth() % 3000);
                    int32_t ourCost = cost0, theirCost = cost0;
                    const uint32_t seed = synth();
                    ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                    game.rng.Seed(seed);
                    const std::vector<HeroState> heroesBefore = game.heroes;
                    const std::optional<int32_t> ours = h3::adv::AiValueOfEvent(h, point, ourCost, w);
                    const int ourRand = ref::CallCdecl<int>(h3mtest::o::kRand);
                    if (!ours) game.heroes = heroesBefore;
                    ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
                    int32_t theirs = 0;
                    const uint32_t fault = throwcatch::CallGuarded([&] {
                        theirs = ref::CallFast<int32_t>(kValueOfEvent, static_cast<void*>(he),
                                                        static_cast<void*>(&theirCost), point);
                    });
                    const int theirRand = ref::CallCdecl<int>(h3mtest::o::kRand);
                    std::array<int, 4>& st = synthByType[type];
                    if (fault) spoiled = true;
                    if (ours && !fault) {
                        ++st[0];
                        if (theirs != *ours || theirCost != ourCost || ourRand != theirRand)
                            where = name + ": AI-11 synthetic type " + std::to_string(type) + "/" +
                                    std::to_string(hc.objectSubtype) + " setup " + std::to_string(hc.setup) +
                                    " hero " + std::to_string(id) + ": ours " + std::to_string(*ours) + " (cost " +
                                    std::to_string(ourCost) + "), theirs " + std::to_string(theirs) + " (cost " +
                                    std::to_string(theirCost) + ")" + (ourRand != theirRand ? ", rand" : "");
                    } else if (!ours && fault) {
                        ++st[1];
                    } else if (!ours) {
                        ++st[2];
                    } else {
                        ++st[3];
                    }
                }
            }
        }
        spoiledMaps += spoiled;
        if (!where.empty()) fail(where);
    }
    *bitSlot = savedBit;
    *setupSlot = savedSetup;
    std::memcpy(aiPlayers, savedAi.data(), savedAi.size());
    std::copy(savedVisibility.begin(), savedVisibility.end(), visibility);
    std::printf("  %d maps after newMap; %d values compared, %d not reproduced; %d artifacts made defended, %d priced, %d "
                "of subtype -1\n", maps0, calls, refused, defended, priced, noneArtifacts);
    std::printf("  %d seer huts made luck rewards (uitest14)\n", luckHuts);
    std::printf("  AI-F04: %d mines, garrisons and seer huts given an owner or an id past their arrays\n", f04Hacks);
    std::printf("  AI-F04: %d mines of type 7\n", f04Mine7);
    std::printf("  AI-F04: %d spell scrolls of a spell past 69 valued\n", f04Scrolls);
    std::printf("  OOR-12a: %d swan ponds valued with a movement near INT_MAX\n", swanWraps);
    CHECK(f04Mine7 > 0);
    std::printf("  town states (cov20): %d visited enemy towns, %d grail / transport victory towns, %d capture targets by "
                "a town's id byte valued\n", townModeCounts[1], townModeCounts[2], townModeCounts[3]);
    std::printf("  oor-recheck: %d town records moved off their entrance (valueOfTown's no-town return)\n", displacedTowns);
    CHECK(displacedTowns > 0);
    std::printf("  DI-Q8-11: %d priced artifacts and campfires of a resource past the seven\n", oddResources);
    CHECK(oddResources > 0);
    std::printf("  L1-01: %d Hill Fort valuations with a cheaper and a dearer upgrade cost\n", hillFortCosts);
    CHECK(hillFortCosts > 0);
    std::printf("  OORR-Q7-10: ownerless heroes' values compared %d (on cells without a trigger %d); ours refused %d, "
                "the image faulted there %d\n", ownerlessCompared, ownerlessNonTrigger, ownerlessRefused, ownerlessFaults);
    CHECK(ownerlessCompared > 0 && ownerlessNonTrigger > 0);
    {
        std::string gaps;
        for (const auto& e : ownerlessGaps) gaps += " " + std::to_string(e.first) + ":" + std::to_string(e.second);
        std::printf("  OORR-Q7-10: ours refused where the image ran, by type:%s; maps ended at an image fault %d\n",
                    gaps.c_str(), spoiledMaps);
    }
    {
        int types = 0, compared = 0, alike = 0, refusedRan = 0, faultedRan = 0;
        std::string refusedTypes, faultedTypes;
        for (const auto& e : synthByType) {
            types += e.second[0] > 0;
            compared += e.second[0];
            alike += e.second[1];
            refusedRan += e.second[2];
            faultedRan += e.second[3];
            if (e.second[2] && refusedTypes.size() < 300) refusedTypes += " " + std::to_string(e.first);
            if (e.second[3] && faultedTypes.size() < 300) faultedTypes += " " + std::to_string(e.first);
        }
        std::printf("  AI-11: bare setups of a listed type %d (a record of the map), dwellings moved onto the cell %d, "
                    "skipped without a record of the list %d\n", synthListed, synthDwellings, synthNoList);
        std::printf("  AI-11: synthetic entrances: %d types compared (%d values; %d from a donor, %d bare), %d both "
                    "refused / faulted, %d ours refused where the image ran (types%s), %d the image faulted where ours "
                    "ran (types%s)\n", types, compared, synthDonor, synthBare, alike, refusedRan, refusedTypes.c_str(),
                    faultedRan, faultedTypes.c_str());
        CHECK(types >= (test::Full() ? 200 : 100));
    }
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
