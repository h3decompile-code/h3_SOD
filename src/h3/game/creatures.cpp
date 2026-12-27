#include "h3/game/creatures.h"

#include <cstring>
#include <utility>

#include "h3/core/crt.h"

namespace h3::game {

bool LoadCreatureTable(const res::ExeImage& exe, uint32_t tableVa, const res::TextTable& crtraits,
                       std::vector<CreatureInfo>& out) {
    out.assign(kCreatureCount, CreatureInfo{});
    // Static part: town, level, sound, DEF, flags, initial value of horde growth.
    for (int i = 0; i < kCreatureCount; ++i) {
        const uint8_t* e = exe.At(tableVa + uint32_t(i) * 0x74, 0x74);
        if (!e) return false;
        auto u32 = [&](int off) { uint32_t v; std::memcpy(&v, e + off, 4); return v; };
        CreatureInfo& c = out[i];
        c.town = int32_t(u32(0x00));
        c.level = int32_t(u32(0x04));
        c.soundName = exe.CString(u32(0x08));
        c.defName = exe.CString(u32(0x0c));
        c.flags = u32(0x10);
        c.hordeGrow = int32_t(u32(0x48));
    }
    // The original's check: ((end - begin) & ~3) > 0x2cb, i.e. at least 179 rows.
    if (crtraits.Rows() < 179) return false;
    // Inlined here: ResourceManager::GetSpreadsheet GOG 0x55c0a0 (crtraits.txt is loaded by the caller, LoadTextTable, and passed in)
    static const int kBlocks[] = {14, 14, 14, 14, 14, 14, 14, 14, 6, 14, 13, 5};
    size_t row = 2;
    int id = 0;
    for (size_t b = 0; b < sizeof(kBlocks) / sizeof(kBlocks[0]); ++b) {
        if (b) row += 3;
        for (int k = 0; k < kBlocks[b]; ++k, ++row, ++id) {
            // Inlined here: initializeCreatureTypeTraits GOG 0x47b480 (one creature's row: names, costs, stats).
            if (row >= crtraits.Rows() || crtraits.Columns(row) < 24) return false;
            auto cell = [&](size_t col) { return crtraits.Cell(row, col); };
            auto num = [&](size_t col) { return Atoi(cell(col)); };
            CreatureInfo& c = out[id];
            c.nameSingular = cell(0);
            c.namePlural = cell(1);
            for (int r = 0; r < kResourceCount; ++r) c.cost[r] = num(2 + r);
            c.fightValue = num(9);
            c.aiValue = num(10);
            c.grow = num(11);
            c.hordeGrow = int32_t((uint32_t(c.hordeGrow) & 0xFFFF0000u) | uint16_t(num(12)));
            c.hitPoints = num(13);
            c.speed = num(14);
            c.attack = num(15);
            c.defence = num(16);
            c.damageLow = num(17);
            c.damageHigh = num(18);
            c.shots = num(19);
            c.spellCharges = num(20);
            c.advMapLow = num(21);
            c.advMapHigh = num(22);
            c.description = cell(23);
        }
    }
    return true;
}

bool LoadCreatureAnimationTable(const res::TextTable& cranim, std::vector<CreatureAnimation>& out) {
    if (cranim.Rows() < 184) return false;
    // Inlined here: ResourceManager::GetSpreadsheet GOG 0x55c0a0 (cranim.txt is loaded by the caller, LoadTextTable, and passed in)
    std::vector<CreatureAnimation> t(kCreatureAnimationCount);
    static const int kBlocks[] = {14, 14, 14, 14, 14, 14, 14, 14, 6, 14, 13, 4};
    size_t row = 2;
    int id = 0;
    for (size_t b = 0; b < sizeof(kBlocks) / sizeof(kBlocks[0]); ++b) {
        if (b) row += 3;
        for (int k = 0; k < kBlocks[b]; ++k, ++row, ++id) {
            if (cranim.Columns(row) < 24) return false;
            auto cell = [&](size_t col) { return cranim.Cell(row, col); };
            CreatureAnimation& a = t[id];
            // Order as in 0x50cbf0: the four times first (x87: atof * constant, then _ftol).
            a.timeBetweenFidgets = Ftol(Atof(cell(0)) * 9000.0);
            a.walkAnimationTime = Ftol(Atof(cell(1)) * 500.0);
            a.attackAnimationTime = Ftol(Atof(cell(2)) * 500.0);
            a.flightAnimationDistance = Ftol(Atof(cell(3)) * 115.0);
            for (int m = 0; m < 3; ++m)
                for (int j = 0; j < 2; ++j) a.missileOffset[m][j] = int16_t(Atoi(cell(4 + 2 * m + j)));
            for (int f = 0; f < 12; ++f) a.missileFrameAngles[f] = float(Atof(cell(10 + f)));
            a.troopCountOffset = Atoi(cell(22));
            a.attackClimaxFrame = Atoi(cell(23));
        }
    }
    out = std::move(t);
    return true;
}

}  // namespace h3::game
