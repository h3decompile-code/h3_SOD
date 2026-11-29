#include "h3/rmg/rmg_template.h"

#include <algorithm>

#include "h3/core/crt.h"

namespace h3::rmg {

namespace {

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

void ReadZones(const res::TextTable& sheet, Template& t, size_t firstRow, size_t endRow, int32_t humans,
               int32_t computers, int32_t mapVersion) {
    for (size_t row = firstRow; row < endRow; ++row) {
        const size_t cells = sheet.Columns(row);
        if (!(cells >= 3 && IsSet(Cell(sheet, row, 3)) && cells > 75)) continue;
        auto v = [&](size_t col) { return Cell(sheet, row, col); };
        auto zone = std::make_unique<TemplateZone>();
        TemplateZone& z = *zone;
        z.zoneIndex = Atoi(v(3));
        z.kind = kZoneTreasure;
        if (IsSet(v(4))) z.kind = kZoneHuman;
        if (IsSet(v(5))) z.kind = kZoneComputer;
        if (IsSet(v(6))) z.kind = kZoneTreasure;
        if (IsSet(v(7))) z.kind = kZoneJunction;
        z.size = Atoi(v(8));
        z.minimumHumanPlayers = Atoi(v(9));
        z.maximumHumanPlayers = Atoi(v(10));
        z.minimumPlayers = Atoi(v(11));
        z.maximumPlayers = Atoi(v(12));
        if (z.minimumHumanPlayers > humans || z.maximumHumanPlayers < humans || z.minimumPlayers > humans + computers ||
            z.maximumPlayers < humans + computers)
            continue;
        z.playerIndex = Atoi(v(13)) - 1;
        for (int i = 0; i < 8; ++i) z.townPlacement[i] = Atoi(v(14 + i));
        z.neutralTownsMatchZone = IsSet(v(22)) ? 1 : 0;
        int townCount;
        if (mapVersion >= kMapAb) {
            townCount = 9;
        } else {
            townCount = 8;
            z.allowedTowns[8] = 0;
        }
        while (townCount--) z.allowedTowns[townCount] = IsSet(v(23 + townCount)) ? 1 : 0;
        for (int i = 0; i < 7; ++i) z.mineCounts[i] = Atoi(v(32 + i));
        for (int i = 0; i < 7; ++i) z.mineDensities[i] = Atoi(v(39 + i));
        z.useNativeTerrain = IsSet(v(46));
        bool anyTerrain = false;
        for (int i = 0; i < 8; ++i) {
            z.allowedTerrain[i] = IsSet(v(47 + i));
            if (z.allowedTerrain[i]) anyTerrain = true;
        }
        if (!anyTerrain) z.allowedTerrain[0] = 1;
        switch (ToLower(v(55)[0])) {
        case 'n': z.monsterStrength = 0; break;
        case 'w': z.monsterStrength = 2; break;
        case 's': z.monsterStrength = 4; break;
        default: z.monsterStrength = 3; break;
        }
        z.guardsMatchZone = IsSet(v(56));
        for (int i = 0; i < 10; ++i) z.allowedMonsters[i] = IsSet(v(57 + i));
        if (mapVersion < kMapAb) z.allowedMonsters[8] = 0;
        for (int i = 0; i < 3; ++i) {
            z.treasure[i].minimum = Atoi(v(67 + 3 * i));
            z.treasure[i].maximum = Atoi(v(68 + 3 * i));
            z.treasure[i].density = Atoi(v(69 + 3 * i));
        }
        t.zones.push_back(std::move(zone));
    }
}

void ReadConnections(const res::TextTable& sheet, Template& t, size_t firstRow, size_t endRow, int32_t humans,
                     int32_t computers) {
    for (size_t row = firstRow; row < endRow; ++row) {
        if (sheet.Columns(row) <= 84) continue;
        auto v = [&](size_t col) { return sheet.Cell(row, col); };
        if (!v(76)[0] || v(76)[0] == ' ' || !v(77)[0]) continue;
        TemplateZone* first = t.FindZone(Atoi(v(76)));
        TemplateZone* second = t.FindZone(Atoi(v(77)));
        if (!first || !second) continue;
        ZoneConnection c;
        c.destination = second;
        c.value = Atoi(v(78));
        c.unguarded = v(79)[0] && v(79)[0] != ' ';
        c.placeBorderObjects = v(80)[0] && v(80)[0] != ' ';
        c.minimumHumanPlayers = Atoi(v(81));
        c.maximumHumanPlayers = Atoi(v(82));
        c.minimumPlayers = Atoi(v(83));
        c.maximumPlayers = Atoi(v(84));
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
    std::vector<std::unique_ptr<Template>> out;
    int32_t mapSize = request.width * request.height * request.levels / 1296;
    if (request.waterContent == kWaterIslands) mapSize = std::max(mapSize / 2, 1);
    size_t row = 3;
    while (row < sheet.Rows()) {
        if (sheet.Columns(row) < 2) {
            ++row;
            continue;
        }
        auto t = std::make_unique<Template>();
        t->minimumSize = Atoi(Cell(sheet, row, 1));
        t->maximumSize = Atoi(Cell(sheet, row, 2));
        t->name = sheet.Cell(row, 0);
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
