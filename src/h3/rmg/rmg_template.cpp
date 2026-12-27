#include "h3/rmg/rmg_template.h"

#include <algorithm>

#include "h3/core/crt.h"
#include "h3/rmg/rmg_ids.h"

namespace h3::rmg {

namespace {

// rmg.txt columns (homm3-decomp's ERmgTemplateColumn). A template's first row holds its name and size range; any row
// may also hold one zone and one connection.
constexpr int kColName = 0, kColMinimumSize = 1, kColMaximumSize = 2;
constexpr int kColZoneIndex = 3, kColKindHuman = 4, kColKindComputer = 5, kColKindTreasure = 6, kColKindJunction = 7,
              kColSize = 8;
constexpr int kColMinimumHumanPlayers = 9, kColMaximumHumanPlayers = 10, kColMinimumPlayers = 11,
              kColMaximumPlayers = 12;
constexpr int kColPlayerIndex = 13, kColTownPlacement = 14 /* 8 columns */, kColNeutralTownsMatchZone = 22;
constexpr int kColAllowedTowns = 23;                     // one per town type
constexpr int kColMineCounts = 32, kColMineDensities = 39;  // one per resource
constexpr int kColUseNativeTerrain = 46, kColAllowedTerrain = 47;  // one per land terrain
constexpr int kColMonsterStrength = 55, kColGuardsMatchZone = 56, kColAllowedMonsters = 57;  // neutral, then per town
constexpr int kColTreasureMinimum = 67, kColTreasureMaximum = 68, kColTreasureDensity = 69, kTreasureColumns = 3,
              kColLastTreasureDensity = 75;
constexpr int kColConnectionFirstZone = 76, kColConnectionSecondZone = 77, kColConnectionValue = 78,
              kColConnectionUnguarded = 79, kColConnectionBorderGuard = 80, kColConnectionMinimumHumanPlayers = 81,
              kColConnectionMaximumHumanPlayers = 82, kColConnectionMinimumPlayers = 83,
              kColConnectionMaximumPlayers = 84;
// TemplateZone::monsterStrength from the strength column: none, weak, average, strong.
constexpr int32_t kZoneMonstersNone = 0, kZoneMonstersWeak = 2, kZoneMonstersAverage = 3, kZoneMonstersStrong = 4;

// A row's cell; past the row's end the original reads beyond its vector (rmg.txt has no such rows): "" here.
const char* Cell(const res::TextTable& sheet, size_t row, size_t col) {
    return col < sheet.Columns(row) ? sheet.Cell(row, col) : "";
}

// isRmgTemplateFieldSet: a non-empty cell that does not start with a space.
bool IsSet(const char* value) { return value && value[0] && value[0] != ' '; }

// The CRT's tolower in the C locale on a sign-extended char.
int ToLower(char c) {
    const int v = c;
    return v >= 'A' && v <= 'Z' ? v + ('a' - 'A') : v;
}

// readRmgTemplateZones GOG 0x538480: the zone rows of one template.
void ReadZones(const res::TextTable& sheet, Template& t, size_t firstRow, size_t endRow, int32_t humans,
               int32_t computers, int32_t mapVersion) {
    for (size_t row = firstRow; row < endRow; ++row) {
        const size_t cells = sheet.Columns(row);
        if (!(cells >= 3 && IsSet(Cell(sheet, row, kColZoneIndex)) && cells > kColLastTreasureDensity)) continue;
        auto v = [&](size_t col) { return Cell(sheet, row, col); };
        auto zone = std::make_unique<TemplateZone>();
        TemplateZone& z = *zone;
        z.zoneIndex = Atoi(v(kColZoneIndex));
        z.kind = kZoneTreasure;
        if (IsSet(v(kColKindHuman))) z.kind = kZoneHuman;
        if (IsSet(v(kColKindComputer))) z.kind = kZoneComputer;
        if (IsSet(v(kColKindTreasure))) z.kind = kZoneTreasure;
        if (IsSet(v(kColKindJunction))) z.kind = kZoneJunction;
        z.size = Atoi(v(kColSize));
        z.minimumHumanPlayers = Atoi(v(kColMinimumHumanPlayers));
        z.maximumHumanPlayers = Atoi(v(kColMaximumHumanPlayers));
        z.minimumPlayers = Atoi(v(kColMinimumPlayers));
        z.maximumPlayers = Atoi(v(kColMaximumPlayers));
        if (z.minimumHumanPlayers > humans || z.maximumHumanPlayers < humans || z.minimumPlayers > humans + computers ||
            z.maximumPlayers < humans + computers)
            continue;
        z.playerIndex = Atoi(v(kColPlayerIndex)) - 1;
        for (int i = 0; i < kTownPlacementCount; ++i) z.townPlacement[i] = Atoi(v(kColTownPlacement + i));
        z.neutralTownsMatchZone = IsSet(v(kColNeutralTownsMatchZone)) ? 1 : 0;
        int townCount;
        if (mapVersion >= kMapAb) {
            townCount = kRmgTownTypeCount;
        } else {
            townCount = kRmgRoeTownTypeCount;
            z.allowedTowns[kRmgRoeTownTypeCount] = 0;  // Conflux
        }
        while (townCount--) z.allowedTowns[townCount] = IsSet(v(kColAllowedTowns + townCount)) ? 1 : 0;
        for (int i = 0; i < kRmgResourceCount; ++i) z.mineCounts[i] = Atoi(v(kColMineCounts + i));
        for (int i = 0; i < kRmgResourceCount; ++i) z.mineDensities[i] = Atoi(v(kColMineDensities + i));
        z.useNativeTerrain = IsSet(v(kColUseNativeTerrain));
        bool anyTerrain = false;
        for (int i = 0; i < kRmgLandTerrainCount; ++i) {
            z.allowedTerrain[i] = IsSet(v(kColAllowedTerrain + i));
            if (z.allowedTerrain[i]) anyTerrain = true;
        }
        if (!anyTerrain) z.allowedTerrain[0] = 1;
        switch (ToLower(v(kColMonsterStrength)[0])) {
        case 'n': z.monsterStrength = kZoneMonstersNone; break;
        case 'w': z.monsterStrength = kZoneMonstersWeak; break;
        case 's': z.monsterStrength = kZoneMonstersStrong; break;
        default: z.monsterStrength = kZoneMonstersAverage; break;
        }
        z.guardsMatchZone = IsSet(v(kColGuardsMatchZone));
        for (int i = 0; i < kRmgMonsterAlignments; ++i) z.allowedMonsters[i] = IsSet(v(kColAllowedMonsters + i));
        // As the original: index 8 is the Fortress's monsters (neutral is index 0, Conflux 9).
        if (mapVersion < kMapAb) z.allowedMonsters[8] = 0;
        for (int i = 0; i < kRmgTreasureBands; ++i) {
            z.treasure[i].minimum = Atoi(v(kColTreasureMinimum + kTreasureColumns * i));
            z.treasure[i].maximum = Atoi(v(kColTreasureMaximum + kTreasureColumns * i));
            z.treasure[i].density = Atoi(v(kColTreasureDensity + kTreasureColumns * i));
        }
        t.zones.push_back(std::move(zone));
    }
}

void ReadConnections(const res::TextTable& sheet, Template& t, size_t firstRow, size_t endRow, int32_t humans,
                     int32_t computers) {
    for (size_t row = firstRow; row < endRow; ++row) {
        if (sheet.Columns(row) <= kColConnectionMaximumPlayers) continue;
        auto v = [&](size_t col) { return sheet.Cell(row, col); };
        if (!v(kColConnectionFirstZone)[0] || v(kColConnectionFirstZone)[0] == ' ' || !v(kColConnectionSecondZone)[0])
            continue;
        TemplateZone* first = t.FindZone(Atoi(v(kColConnectionFirstZone)));
        TemplateZone* second = t.FindZone(Atoi(v(kColConnectionSecondZone)));
        if (!first || !second) continue;
        ZoneConnection c;
        c.destination = second;
        c.value = Atoi(v(kColConnectionValue));
        c.unguarded = v(kColConnectionUnguarded)[0] && v(kColConnectionUnguarded)[0] != ' ';
        c.placeBorderObjects = v(kColConnectionBorderGuard)[0] && v(kColConnectionBorderGuard)[0] != ' ';
        c.minimumHumanPlayers = Atoi(v(kColConnectionMinimumHumanPlayers));
        c.maximumHumanPlayers = Atoi(v(kColConnectionMaximumHumanPlayers));
        c.minimumPlayers = Atoi(v(kColConnectionMinimumPlayers));
        c.maximumPlayers = Atoi(v(kColConnectionMaximumPlayers));
        c.connected = 0;
        if (c.minimumHumanPlayers <= humans && c.maximumHumanPlayers >= humans &&
            c.minimumPlayers <= humans + computers && c.maximumPlayers >= humans + computers) {
            first->connections.push_back(c);
            c.destination = first;
            second->connections.push_back(c);
        }
    }
}

}  // namespace

// TRmgTemplate::~TRmgTemplate GOG 0x532fe0: every owned zone slot deleted (unique_ptr here), then the vector and the
// name.
Template::~Template() {}

TemplateZone* Template::FindZone(int32_t zoneIndex) const {
    for (const auto& z : zones)
        if (z->zoneIndex == zoneIndex) return z.get();
    return nullptr;
}

// The original counts the human zones, then keeps counting the computer ones into the same total.
bool Template::HasPlayerSlots(int32_t humanPlayers, int32_t computerPlayers) const {
    int32_t slots = 0;
    for (const auto& z : zones)
        if (z->kind == kZoneHuman) ++slots;
    if (slots < humanPlayers) return false;
    for (const auto& z : zones)
        if (z->kind == kZoneComputer) ++slots;
    return slots >= humanPlayers + computerPlayers;
}

std::vector<std::unique_ptr<Template>> LoadTemplates(const res::TextTable& sheet, const TemplateRequest& request) {
    // Inlined here: ResourceManager::GetSpreadsheet GOG 0x55c0a0 (rmg.txt, loaded once: the caller passes data.rmgTxt)
    std::vector<std::unique_ptr<Template>> out;
    int32_t mapSize = request.width * request.height * request.levels / 1296;
    if (request.waterContent == kWaterIslands) mapSize = std::max(mapSize / 2, 1);
    size_t row = kRmgFirstDataRow;
    while (row < sheet.Rows()) {
        if (sheet.Columns(row) < 2) {
            ++row;
            continue;
        }
        auto t = std::make_unique<Template>();
        t->minimumSize = Atoi(Cell(sheet, row, kColMinimumSize));
        t->maximumSize = Atoi(Cell(sheet, row, kColMaximumSize));
        t->name = sheet.Cell(row, kColName);
        const size_t firstRow = row++;
        while (row < sheet.Rows() && (!sheet.Cell(row, 0)[0] || sheet.Cell(row, 0)[0] == ' ')) ++row;
        bool accepted = mapSize >= t->minimumSize && mapSize <= t->maximumSize;
        if (accepted) {
            ReadZones(sheet, *t, firstRow, row, request.humanPlayers, request.computerPlayers, request.mapVersion);
            ReadConnections(sheet, *t, firstRow, row, request.humanPlayers, request.computerPlayers);
            accepted = t->HasPlayerSlots(request.humanPlayers, request.computerPlayers);
        }
        if (accepted) {
            for (size_t i = 0; i < t->zones.size(); ++i) t->zones[i]->zoneIndex = int32_t(i);
            out.push_back(std::move(t));
        }
    }
    return out;
}

}  // namespace h3::rmg
