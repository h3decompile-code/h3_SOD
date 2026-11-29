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
#include <string>

#include "h3/map/quest_texts.h"
#include "h3/save/save_game.h"

namespace h3::save {

enum class SaveDialect {
    Plain,    // the game as it is (what the ported game::save writes)
    HdSodSp,  // with HD Mod and SoD_SP: dword pool counts, HD+'s block after the records (SaveGameState::sodSpCounts)
};

// Fills s from data[0..size): 0, or −1 with *error set (the data ends early or holds something the writers cannot
// produce: a wrong magic, different copies of the setup options' first 8 bytes, a non-zero padding byte, a record type
// outside 1..11, a negative count). *consumed: the bytes read (HdSodSp: all, the rest after the records is the HD+
// block; Plain: up to the end of the records).
int ReadSavedGame(const uint8_t* data, size_t size, SaveDialect dialect, SaveGameState& s, size_t* consumed,
                  std::string* error);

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
    // Outputs.
    int32_t version = 0;                  // the header's version
    std::array<uint32_t, game::kPlayerCount> humanFlags{};  // the header's human flags (dwords, for [0x69fe00])
    int32_t questRandCalls = 0;           // rand() calls of type_quest's constructor (one per quest made)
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
int LoadMapHeaderAt(const uint8_t* data, size_t size, size_t& pos, map::MapHeader& h, int32_t version);
int LoadSavedGameHeaderAt(const uint8_t* data, size_t size, size_t& pos, SaveGameState& s, LoadReadContext& c);

// SavedGameHeader::SavedGameHeader GOG 0x4bc0e0: the magic "H3SVG" (campaign 0) and version 42, its members'
// constructors (NewSMapHeader, SGameSetupOptions, SCampaign's defaults: CampaignInfo); the rest is stack garbage the
// load overwrites. SaveGameState's member initializers.
inline SaveGameState NewSavedGameHeader() {
    // Inlined here: SCampaign::SCampaign GOG 0x489500, VictoryConditionStruct::VictoryConditionStruct GOG 0x4bc340 and
    // LossConditionStruct::LossConditionStruct GOG 0x45bac0 (the members' initializers).
    return SaveGameState{};
}

}  // namespace h3::save
