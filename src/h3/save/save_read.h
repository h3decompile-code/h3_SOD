#pragma once
// Reading the decompressed data of a saved game back into SaveGameState: the inverse of the writers in save_game.h,
// field by field. It is a parser of the save format (to check the writers against the test saves and to load their
// state into our models), not a port of game::load 0x4bca60 (0x4bcb60), which also rebuilds what the save leaves out.
//
// Reading then writing gives the same bytes for every save the game writes (the stack garbage is kept in the state).
// Values the writer truncates are stored as the bytes read (an identifier written as a byte becomes its sign-extended
// value). What the format does not hold stays at its default: the parts of records the save skips, the empty vectors'
// buffer flags (SaveExtras: they show only in gzwrite's CRC, not in the data), the objects' data and +0A.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "h3/map/quest_texts.h"
#include "h3/save/save_game.h"

namespace h3::res {
class ExeImage;
}

namespace h3::save {

enum class SaveDialect {
    Plain,    // the game as it is (what the ported game::save writes)
    HdSodSp,  // with HD Mod and SoD_SP: dword pool counts, HD+'s block after the records (SaveGameState::sodSpCounts)
    SodSp,    // SoD_SP loaded, as its hooks read (h3/save/sodsp_save.h): the counts from the header and the event
};

// Fills s from data[0..size): 0, or −1 with *error set (the data ends early or holds something the writers cannot
// produce: a wrong magic, different copies of the setup options' first 8 bytes, a non-zero padding byte, a record type
// outside 1..11, a negative count). *consumed: the bytes read (HdSodSp: all, the rest after the records is the HD+
// block; Plain: up to the end of the records).
int ReadSavedGame(const uint8_t* data, size_t size, SaveDialect dialect, SaveGameState& s, size_t* consumed,
                  std::string* error);

// g_legacyCampaignScenarioIndices (int[7][4], GOG 0x63d8c8) and the exe's words around it: a legacy save's campaign
// byte (signed) and scenario count index it unchecked at [campaign * 4 + scenario] (DI-Q8-5 (3)). lowBytes[i - first]:
// the low byte of word i, or -1 where the word is not constant (outside .rdata, or the import table).
struct LegacyScenarioWords {
    static constexpr int32_t kFirst = -128 * 4;              // campaign -128, scenario 0
    static constexpr int32_t kEnd = 127 * 4 + 0x10000 + 1;   // campaign 127, the reader's largest scenario count
    std::vector<int16_t> lowBytes;                           // [kFirst, kEnd)
};
// The words from the exe (tableVa: the table's address in that exe, ENG HD 0x63d8c8, RUS 0x63c8a8, GOG 0x63d8c8).
// false: the table itself is not in the exe's constant data.
bool LoadLegacyScenarioWords(const res::ExeImage& exe, uint32_t tableVa, LegacyScenarioWords& out);

// What game::load's reading takes and gives besides the state (LoadSavedGameData).
struct LoadReadContext {
    // Inputs.
    bool forcedBinkLow = false;  // *[0x69928c] (g_videoGameState) == 2: SavedGameHeader::load refuses an AB game
    // The legacy seer huts (version < 28) build their artifact quest with setDefaultText (texts, artifact names).
    const map::QuestTextContext* questTexts = nullptr;
    // gzread fails at this offset of the data (a corrupt or cut gzip header, deflate block or trailer): a read that
    // reaches it gets the bytes before it, later reads −1. Without it the data simply ends (a stream cut inside the
    // compressed data reads as a normal end).
    size_t streamErrorAt = SIZE_MAX;
    // The legacy campaign record (versions below 28): SCampaign::load converts its crossover heroes into copies of a
    // stack hero that hero::hero leaves partly uninitialized (the original's stack bytes); the caller gives that hero
    // as hero::hero leaves it (null: a record with heroes is refused as undefined). Their equipArtifact reads the
    // tables, the build (rus) and the previous game's map kind.
    const game::HeroState* legacyCampaignHero = nullptr;
    const game::HeroTables* tables = nullptr;
    bool rus = false;
    // The legacy record's scenario index words past the 28 the table holds (null: an index past it is refused).
    const LegacyScenarioWords* legacyScenarioWords = nullptr;
    // SavedGameHeader::load(0) of the load window's list (set by LoadSavedGameHeader): getHeaders reads every file
    // into one header, so a header tail cut short keeps the previous file's dead and human flags (previousDead,
    // previousHuman; null: the header has none, its bytes are the stack's).
    bool headerOnly = false;
    const std::array<uint8_t, game::kPlayerCount>* previousDead = nullptr;
    const std::array<uint32_t, game::kPlayerCount>* previousHuman = nullptr;
    // incProgressBar(1) GOG 0x4ed2a0 of the map's load: after the cells, the templates, the objects and at the end; the
    // three around the templates' sprites are play::LoadTemplateSprites' (ours loads them after the read).
    std::function<void()> progress;
    // Outputs.
    int32_t version = 0;                  // the header's version
    std::array<uint32_t, game::kPlayerCount> humanFlags{};  // the header's human flags (dwords, for [0x69fe00])
    int32_t questRandCalls = 0;           // rand() calls of type_quest's constructor (one per quest made)
    // NewfullMap::loadMapObjects' random(0, 255) draws (GOG 0x504b70): the resize's default CObject once the object
    // count is read (0x504f31), then one per object loaded whole (0x504fda; a failed loadObject makes none).
    int32_t objectRandCalls = 0;
    // SavedGameHeader::load failed (-1): game::load returned before applySavedGameHeader, the header's fields keep
    // the game's values (GF-IO-27).
    bool headerFailed = false;
    // Where the reads of the lists' zone's last parts begin in the data (GF-IO-28, for the tests' cuts): the hero pool,
    // the map-extra plane (the vision), the universities' count and the creature banks' count; 0 when not reached.
    size_t heroPoolAt = 0, visionAt = 0, universitiesAt = 0, banksAt = 0;
    // The bytes a whole load read; what follows is HD's tail and our chunk (save_extension.h). 0 after a failed one.
    size_t consumed = 0;
    // LoadSavedGameHeader: a read or a count went past the data given. Given only a file's beginning, the caller reads
    // more of it and loads the header again.
    bool pastEnd = false;
};

// The reading part of game::load 0x4bca60 (0x4bcb60): SavedGameHeader::load (GOG 0x4bc750) and the loaders it calls, with every branch on the save version. The versions it takes are 16..18 and 25..42; the
// older ones are converted on the way as the original does (the hero ids 0x80/0x81 of versions below 25, the cells'
// bit fields of versions below 25, the RoE/AB layouts of the header, the seer huts and quests, the mines, garrisons,
// boat records). s holds the game before the load: what an older version does not hold keeps its value (the heroes'
// sex and biography and the artifact tables below 25, the heroes 128..155 below 25, the blocked slots below 32, the
// combination bits of the players below 37, the monolith pools 3..7 below 32, the hero pool bits below 31).
// Unlike ReadSavedGame it checks only what the original checks. 0, −1 (the original's −1: a version it does not take,
// a record type outside 1..11, the data ending — every read past the end leads to one of the original's checked
// reads) or kNotReproduced (undefined behaviour of the original: a buffer overrun by a string, a negative count
// resized, more than 7 stacks of a black box, an index past a table; the state is then partial).
int LoadSavedGameData(const uint8_t* data, size_t size, SaveGameState& s, LoadReadContext& c, std::string* error);

// The records CCombatInitMsg::read GOG 0x4ad1f0 loads after its scalars (the current version, 42): armyGroup::load
// GOG 0x44aa40 twice, town::load GOG 0x5bcd60, hero::load GOG 0x4d7a20 twice, from data[pos..size). pos advances
// past what was read. 0, -1 (the data ends) or kNotReproduced (as LoadSavedGameData).
struct NetCombatRecords {
    map::Army leftArmy, rightArmy;
    game::TownState town;
    game::HeroState leftHero, rightHero;
};
int LoadNetCombatRecords(const uint8_t* data, size_t size, size_t& pos, NetCombatRecords& out);

// SavedGameHeader::load (GOG 0x4bc750) alone: what the load window's list reads of each save (the version, the map
// header, the setup options, the campaign, the save name, the dead and human players, the current player). Results as
// LoadSavedGameData's.
int LoadSavedGameHeader(const uint8_t* data, size_t size, SaveGameState& s, LoadReadContext& c, std::string* error);

// The network's serialized headers (a memory file inside a message): NewSMapHeader::load GOG 0x4c5630 at `version`
// (CNewMapHeaderInfoMsg / GameSelectionHeadersStruct::read pass 42) and SavedGameHeader::load GOG 0x4bc750, from
// data[pos..size); pos advances past what was read. 0, -1 (the data ends, a version not taken) or kNotReproduced.
// The map header's load reads as the memory file does (t_memory_file::read GOG 0x512b30): a short read copies what is
// left and the load stops there (the fields after it as the constructor made them). kept: the caller keeps the header
// (a short unchecked read - the hero level cap, a slot's alignments - leaves stack bytes in it: kNotReproduced);
// false: the header is dropped (CNewMapHeaderInfoMsg), the garbage does not matter.
int LoadMapHeaderAt(const uint8_t* data, size_t size, size_t& pos, map::MapHeader& h, int32_t version,
                    bool kept = true);
// The saved header the same way (SavedGameHeader::load GOG 0x4bc750 over the memory file): a cut in one of its
// unchecked reads (all but the magic, the map header's and the setup's last) leaves stack bytes: kNotReproduced.
int LoadSavedGameHeaderAt(const uint8_t* data, size_t size, size_t& pos, SaveGameState& s, LoadReadContext& c);

// SavedGameHeader::SavedGameHeader GOG 0x4bc0e0: the magic "H3SVG" (campaign 0) and version 42, its members'
// constructors (NewSMapHeader, SGameSetupOptions, SCampaign's defaults: CampaignInfo); the rest is stack garbage the
// load overwrites. SaveGameState's member initializers.
inline SaveGameState NewSavedGameHeader() {
    // Inlined here: SCampaign::SCampaign GOG 0x489500 (the members' initializers)
    // Inlined here: VictoryConditionStruct::VictoryConditionStruct GOG 0x4bc340 (the members' initializers)
    // Inlined here: LossConditionStruct::LossConditionStruct GOG 0x45bac0 (the members' initializers)
    return SaveGameState{};
}

}  // namespace h3::save
