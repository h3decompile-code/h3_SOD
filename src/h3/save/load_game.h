#pragma once
// Loading a saved game: game::load 0x4bca60 (0x4bcb60) (GOG 0x4bcda0) for every version it takes (16..18, 25..42):
// the data is read by LoadSavedGameData (save_read.h: the version checks, the per-version layouts and conversions,
// the error paths), then what game::load rebuilds: game::setupShipyards 0x4bc7f0 (0x4bc8f0), the player globals,
// game::setupAdjacentMons (newmap_tail.h) and aiExamineMap (terrain_cost.h). Checked against the instructions.
// Not modelled (other objects): clearEventRecords before the read, the sprites of the object templates
// (loadMapObjects), searchArray::close of the pathfinder and advManager->centeredHero = 0 after it, the C runtime's
// rand() state (LoadReadContext::objectRandCalls and questRandCalls count the calls: LoadRandCalls).
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "h3/adv/terrain_cost.h"
#include "h3/game/adventure_data.h"
#include "h3/save/save_game.h"
#include "h3/save/save_read.h"

namespace h3::save {

// game::load's rand() calls while it reads (GF-IO-25: made by a load that fails later too, in the reading's order: the
// objects' random(0, 255) draws, then a rand() per quest created).
inline int32_t LoadRandCalls(const LoadReadContext& c) { return c.objectRandCalls + c.questRandCalls; }

struct LoadContext {
    // Inputs.
    // The players' human flags (playersInfo +0xE2) before the load: game::load does not touch them.
    std::array<uint8_t, game::kPlayerCount> previousHuman{};
    int32_t g69959c = 0;      // [0x69959c] (0x6985c4): when 0, the viewing player follows the current player
    int32_t viewPlayer = 0;   // [0x6977dc] (0x6967fc) before the load
    const std::vector<game::ObjectTypeTraits>* objectTypes = nullptr;  // exitTop (setupAdjacentMons)
    bool forcedBinkLow = false;  // *[0x69928c] == 2: an AB game is refused
    const map::QuestTextContext* questTexts = nullptr;  // the legacy seer huts' quests (version < 28)
    size_t streamErrorAt = SIZE_MAX;  // LoadReadContext::streamErrorAt (LoadGameFile sets it)
    // The legacy campaign record's heroes (version < 28): see LoadReadContext::legacyCampaignHero.
    const game::HeroState* legacyCampaignHero = nullptr;
    const game::HeroTables* tables = nullptr;
    bool rus = false;
    const LegacyScenarioWords* legacyScenarioWords = nullptr;  // LoadReadContext::legacyScenarioWords

    // Outputs.
    int32_t version = 0;    // the save's version
    LoadReadContext read;   // the reading's (rand() calls)
    // The saved human flags go to the global [0x69fe00] (0x69ee1c) instead (8 dwords).
    std::array<uint32_t, game::kPlayerCount> humanFlags{};
    // applySavedGameHeader ran (the header read whole): the saved current player, dead and human flags are the
    // game's even when a later read fails (GF-IO-27).
    bool headerApplied = false;
    int32_t mapWidth = 0, mapHeight = 0;    // [0x6783c8], [0x6783cc]: the map size (mapInfo +0x18)
    uint8_t currentPlayerMask = 0;          // [0x69cd10] (0x69bd34): 1 << currentPlayer
    uint8_t viewPlayerMask = 0;             // [0x69cd08] (0x69bd2c): 1 << viewPlayer
    uint8_t localHuman = 0;                 // [0x698a10] (0x697a30): game::isLocalHuman(currentPlayer)
    // The active player [0x69ccfc] (0x69bd20) is players + currentPlayer (no range check).
    // game::setupShipyards: per player (playerData +0x8c), the packed positions (x:10, y:10 at 16, z:4 at 26; the
    // other bits are stack garbage, 0 here) of the shipyard entrances it owns, levels, rows, columns.
    std::array<std::vector<uint32_t>, game::kPlayerCount> shipyards;
    adv::AiTerrainStats terrain;            // aiExamineMap
    std::string error;                      // why the load failed
};

// game::load(file) GOG 0x4bcda0 on the decompressed plain save data. s is the game before the load (what older versions do not
// hold keeps its value, see LoadSavedGameData). 0, −1 (the original's −1: a version it does not take, the data
// ending, a bad record type) or map::kNotReproduced (a step the original runs with undefined behaviour: the reading's
// (LoadSavedGameData), a hero or boat cell past the lists, a hero cell with data −1, a town past the towns, a cell
// outside the map; the state is then partial).
int LoadGame(const uint8_t* data, size_t size, SaveGameState& s, LoadContext& ctx);

// The same from the saved file as H3Main's load opens it (TGzFile "rb": gzread of zlib 1.1.3, res::GzReader): a file
// cut inside its compressed data reads as data that ends (−1); a gzip error (a bad or cut header, a corrupt block, a
// cut trailer) comes after the data gzread returned — harmless when game::load has read everything by then, else
// the original goes on with −1 results its checks let through (kNotReproduced).
int LoadGameFile(const uint8_t* file, size_t size, SaveGameState& s, LoadContext& ctx);

// game::loadGame's file name (its callers in app/ build it with this; Diff_LoadGamePath checks the image's): a name starting with "RMT" (any case: strnicmp; the network's received
// save, g_config.m_rcFile) is read from ".\DATA\", any other from the games folder (g_gamesDirectoryPrefix, the
// image's string at 0x63e65c; the caller gives ours). sprintf("%s%s") of the two.
inline std::string LoadGamePath(const std::string& filename, const std::string& gamesPrefix) {
    auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
    const bool remote = filename.size() >= 3 && lower(filename[0]) == 'r' && lower(filename[1]) == 'm' &&
                        lower(filename[2]) == 't';
    return (remote ? std::string(".\\DATA\\") : gamesPrefix) + filename;
}

}  // namespace h3::save
