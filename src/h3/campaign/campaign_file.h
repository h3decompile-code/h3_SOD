#pragma once
// Campaign files (.h3c): TCampaignBrief::CampaignHeaderStruct::load GOG 0x488880 (ENG 0x4883c0) with
// ScenarioStruct::read 0x487e40 (0x487980), MapTextStruct::read, readLengthPrefixedString 0x485d90 (0x4858b0), the
// start options' readers (bonus 0x485190, crossover 0x4857b0, hero 0x485b60), the eight bonus readers,
// ScenarioStruct::loadMapHeader 0x487d30 and the map header's application (TCampaignStartBonusOption::setTown 0x4853c0,
// TCampaignBuildingBonus::setTown 0x4847e0, the placeholders and the crossover hero counts). Spec: re/notes/campaign.md.
//
// A campaign file is a run of gzip members: the first holds the campaign header and the scenario records, each
// scenario with a map then has its own member (its compressed size is the record's map data size). The original reads
// the first member through TGzInflateBuf, whose 512-byte windows decide where the stream stands afterwards: the maps
// start there.
#include <array>
#include <bitset>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/game/game_ids.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_io.h"

namespace h3::res {
class ExeImage;
}

namespace h3::campaign {

constexpr int kCampaignMapCount = 21;       // g_campaignMapTraits
// The region byte's range: CampaignHeaderStruct::load reads g_campaignMapTraits[byte].m_numRegions unchecked, entries
// 21..255 being the .data bytes after the table (GF-CAMP-02).
constexpr int kRegionByteCount = 256;
constexpr int32_t kNoCampaign = kCampaignMapCount;  // the current campaign: none (SCampaign, g_game->m_campaign)
constexpr int kCrossoverCreatures = 145;    // bitset<145>
constexpr int kCrossoverArtifacts = 144;    // bitset<144>; files before version 6 hold 129 bits
constexpr int kTownTypeCount = 9, kEventBuildingCount = 41;

// Static exe data (ENG addresses; Rus() for RUS).
struct CampaignExeData {
    uint32_t mapTraits = 0x663538;       // TCampaignMapTraits[21] (0x10 each: +8 the number of regions)
    uint32_t eventBuildings = 0x688910;  // i32[9][41] g_eventBuildingIds: .h3m building -> building id
    static CampaignExeData Rus();
};
// GF-CAMP-03: TCampaignBuildingBonus::setTown reads g_eventBuildingIds[town][building] with both unchecked: the flat
// index town * 41 + building over the exe's words around the table. kEventBuildingFlatFirst..Last covers a main town
// type -1..9 and a building byte 0..255: words of constant tables (Diff_Campaign_BuildingBonusTown checks every one
// against the running image). Further on (town 10..255) the .data holds globals the game writes (heap pointers):
// refused.
constexpr int32_t kEventBuildingFlatFirst = -kEventBuildingCount, kEventBuildingFlatLast = 9 * kEventBuildingCount + 255;
struct CampaignConstants {
    std::array<int32_t, kRegionByteCount> numRegions{};  // [21..255]: the exe's .data words past the table
    std::array<std::array<int32_t, kEventBuildingCount>, kTownTypeCount> eventBuildings{};
    // The words at flat indexes kEventBuildingFlatFirst.. (the file's initialized data; past it, the .bss, none).
    std::vector<int32_t> eventBuildingsFlat;
};
bool LoadCampaignConstants(const res::ExeImage& exe, const CampaignExeData& d, CampaignConstants& out);
struct Bonus;
// TCampaignBuildingBonus::setTown GOG 0x4847e0 (campaign_file.cpp). false: not reproduced.
bool SetBuildingBonusTown(Bonus& b, int32_t town, const CampaignConstants& k);

// ECampaignBonusType.
enum BonusType : int32_t {
    kBonusSpell = 0,
    kBonusCreature = 1,
    kBonusBuilding = 2,
    kBonusArtifact = 3,
    kBonusSpellScroll = 4,
    kBonusPrimarySkill = 5,
    kBonusSecondarySkill = 6,
    kBonusResource = 7,
};

// One TCampaignBonus. hero: the hero selector (-3 the strongest, -2 the first, -1 none, else a hero id) for the hero
// bonuses. value: the spell, creature, building, artifact, secondary skill or resource; amount: the creature count,
// the skill level or the resource amount. town: the building bonus's town (set from the map header; 0 before).
struct Bonus {
    Bonus() = default;
    Bonus(const Bonus&) = default;
    Bonus& operator=(const Bonus&) = default;
    ~Bonus();  // TCampaignBonus::~TCampaignBonus GOG 0x485370
    int32_t type = 0;
    int32_t hero = 0;
    int32_t value = 0;
    int32_t amount = 0;
    int32_t town = 0;
    std::array<int8_t, game::kPrimarySkillCount> skills{};  // the primary skill bonus
};

// ECampaignStartOptionType: 0 none, 1 bonuses, 2 crossover heroes, 3 starting heroes.
enum StartOptionType : int32_t {
    kStartOptionNone = 0,
    kStartOptionBonus = 1,
    kStartOptionCrossover = 2,
    kStartOptionHero = 3,
};
struct StartOption {
    StartOption();  // TCampaignStartHeroOption::TCampaignStartHeroOption GOG 0x4883d0 (the others are expanded)
    StartOption(const StartOption&) = default;
    StartOption(StartOption&&) = default;
    StartOption& operator=(const StartOption&) = default;
    StartOption& operator=(StartOption&&) = default;
    ~StartOption();
    int32_t type = 0;
    int32_t player = 0;                                   // the bonus option's player
    std::vector<Bonus> bonuses;                           // type 1
    std::vector<std::pair<int8_t, int8_t>> crossovers;    // type 2: (player, scenario)
    std::vector<std::pair<int32_t, int32_t>> heroes;      // type 3: (player, hero id)
};

struct MapText {  // MapTextStruct
    int32_t video = 0;
    int32_t audio = 0;
    std::string subtitles;
};

// TCampaignBrief::ScenarioStruct.
struct Scenario {
    Scenario();  // ScenarioStruct::ScenarioStruct GOG 0x485f50
    Scenario(const Scenario&) = default;
    Scenario(Scenario&&) = default;
    Scenario& operator=(const Scenario&) = default;
    Scenario& operator=(Scenario&&) = default;
    ~Scenario();  // ScenarioStruct::~ScenarioStruct GOG 0x485fe0
    std::string name;
    int32_t offset = 0;        // the map's member in the file (set by load)
    int32_t mapDataSize = 0;   // its compressed size; > 0: the scenario has a map
    std::vector<uint8_t> prerequisites;
    int8_t regionColor = 0, difficulty = 0;
    std::string regionDesc;
    std::optional<MapText> prologue, epilogue;
    bool retainXp = false, retainPrimary = false, retainSecondary = false, retainSpellbook = false,
         retainArtifacts = false;
    std::array<int32_t, game::kPlayerCount> crossoverHeroCount{};  // m_heroesStatus: the map header's default placeholders per player
    std::vector<int32_t> placeholders;            // the map header's hero placeholders
    std::bitset<kCrossoverCreatures> crossoverCreatures;
    std::bitset<kCrossoverArtifacts> crossoverArtifacts;
    StartOption options;

    bool HasMap() const { return mapDataSize > 0; }
};

// CampaignHeaderStruct::EFileError.
enum FileError : int32_t { kFileOk = 0, kFileOpenFailed = 1, kFileVersionUnsupported = 2 };

struct Campaign {
    Campaign();  // CampaignHeaderStruct::CampaignHeaderStruct GOG 0x4885d0
    Campaign(const Campaign&) = default;
    Campaign(Campaign&&) = default;
    Campaign& operator=(const Campaign&) = default;
    Campaign& operator=(Campaign&&) = default;
    ~Campaign();  // CampaignHeaderStruct::~CampaignHeaderStruct GOG 0x4886a0
    int32_t fileError = kFileOk;
    int32_t version = 0;
    int32_t regionMap = 0;
    std::string name, description;
    bool variableDifficulty = false;
    int32_t music = 0;
    std::vector<Scenario> scenarios;
};

// CampaignHeaderStruct::getNumMaps GOG 0x488850: the scenarios with a map.
int32_t NumMaps(const Campaign& c);

// ScenarioStruct::read(file, numScenarios, version). false: not reproduced — a short read (the original keeps stack
// garbage), a bonus type past 7 (an uninitialized pointer is called) or a negative hero option count (the loop runs
// about 2^32 times).
bool ReadScenario(map::MapFile& f, int32_t numScenarios, int32_t version, Scenario& s);

// What load takes from outside the file.
struct LoadContext {
    const CampaignConstants* constants = nullptr;
    map::HeaderReadContext header;  // the map headers' context (campaignMapArg is set per scenario)
    std::string unnamedText;        // genrltxt.txt line 509: the name of a campaign without one
};

// CampaignHeaderStruct::load GOG 0x488880 on the file's bytes (the maps directory or the bitmap LODs). nullopt: not
// reproduced (a refused scenario or map header, a header block whose 512-byte windows do not end with the member, a
// region map past the table, a player or town outside the tables the map header application reads).
std::optional<Campaign> LoadCampaign(const std::vector<uint8_t>& file, const LoadContext& ctx);

}  // namespace h3::campaign
