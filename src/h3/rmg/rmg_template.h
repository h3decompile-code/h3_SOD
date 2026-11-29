#pragma once
// Random map generator templates: rmg.txt (a spreadsheet in H3bitmap.lod) read into templates of zones and
// connections. Reference: GOG HEROES3.EXE (homm3-decomp src/rmg.cpp); ENG HD addresses in parentheses:
//   type_random_map_generator::loadTemplates 0x537ff0 (0x5384e0), readRmgTemplateZones 0x538480 (0x538970, the
//   connection reader is inlined into loadTemplates), TRmgTemplate::findZone 0x5330a0 (0x533570),
//   TRmgTemplate::hasPlayerSlots (inlined).
// Layouts (x86): TRmgTemplate 0x38 bytes {std::string name; vector<TRmgTemplateZone*> zones; 16 unused bytes;
// int minimumSize, maximumSize}, TRmgTemplateZone 0xd4 bytes, TRmgZoneConnection 0x1c bytes.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "h3/res/text.h"
#include "h3/rmg/rmg_ids.h"

namespace h3::rmg {

enum TemplateZoneKind : int32_t { kZoneHuman = 0, kZoneComputer = 1, kZoneTreasure = 2, kZoneJunction = 3 };

enum MapVersion : int32_t { kMapRoe = 0, kMapAb = 1, kMapSod = 2 };

enum WaterContent : int32_t { kWaterNone = 0, kWaterNormal = 1, kWaterIslands = 2, kWaterRandom = 3 };

struct TemplateZone;

struct ZoneConnection {
    TemplateZone* destination = nullptr;  // +0x00
    int32_t value = 0;                    // +0x04
    uint8_t unguarded = 0;                // +0x08
    uint8_t placeBorderObjects = 0;       // +0x09
    uint8_t connected = 0;                // +0x0a
    int32_t minimumHumanPlayers = 0;      // +0x0c
    int32_t maximumHumanPlayers = 0;      // +0x10
    int32_t minimumPlayers = 0;           // +0x14
    int32_t maximumPlayers = 0;           // +0x18
};

struct TreasureRange {
    int32_t minimum = 0, maximum = 0, density = 0;
};

// TRmgTemplateZone. Fields the reader does not set are zero (the original's are whatever new returned; nothing reads
// them before they are set).
struct TemplateZone {
    int32_t zoneIndex = 0;            // +0x00: the "Id" column, then the index in the template
    int32_t kind = 0;                 // +0x04
    int32_t size = 0;                 // +0x08
    int32_t minimumHumanPlayers = 0;  // +0x0c
    int32_t maximumHumanPlayers = 0;  // +0x10
    int32_t minimumPlayers = 0;       // +0x14
    int32_t maximumPlayers = 0;       // +0x18
    int32_t playerIndex = 0;          // +0x1c
    int32_t townPlacement[kTownPlacementCount]{};  // +0x20: player towns, player castles, their densities, the same for neutrals
    uint8_t neutralTownsMatchZone = 0;  // +0x40
    uint8_t allowedTowns[kRmgTownTypeCount]{};       // +0x41
    int32_t mineCounts[kRmgResourceCount]{};         // +0x4c
    int32_t mineDensities[kRmgResourceCount]{};      // +0x68
    uint8_t useNativeTerrain = 0;       // +0x84
    uint8_t allowedTerrain[kRmgLandTerrainCount]{};  // +0x85
    int32_t monsterStrength = 0;        // +0x90
    uint8_t guardsMatchZone = 0;        // +0x94
    uint8_t allowedMonsters[kRmgMonsterAlignments]{};  // +0x95: neutral, then per town type
    TreasureRange treasure[kRmgTreasureBands];       // +0xa0
    std::vector<ZoneConnection> connections;  // +0xc4
};

struct Template {
    Template() = default;
    Template(const Template&) = delete;
    Template& operator=(const Template&) = delete;
    ~Template();  // TRmgTemplate::~TRmgTemplate GOG 0x532fe0
    std::string name;
    std::vector<std::unique_ptr<TemplateZone>> zones;
    int32_t minimumSize = 0;  // +0x30
    int32_t maximumSize = 0;  // +0x34

    TemplateZone* FindZone(int32_t zoneIndex) const;
    bool HasPlayerSlots(int32_t humanPlayers, int32_t computerPlayers) const;
};

struct TemplateRequest {
    int32_t width = 72, height = 72, levels = 1;
    int32_t waterContent = kWaterNormal;
    int32_t humanPlayers = 1, computerPlayers = 1;
    int32_t mapVersion = kMapSod;
};

// loadTemplates: the templates whose size range holds the map's size unit (width*height*levels / 1296, halved with
// a minimum of 1 for islands) and whose zones seat the players, in file order. Rows from 3 on; a template starts at a
// row with at least 2 cells and runs while the next rows' first cell is empty or starts with a space.
std::vector<std::unique_ptr<Template>> LoadTemplates(const res::TextTable& sheet, const TemplateRequest& request);

}  // namespace h3::rmg
