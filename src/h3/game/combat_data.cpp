#include "h3/game/combat_data.h"

#include <cstring>
#include <utility>

#include "h3/core/crt.h"

namespace h3::game {

bool LoadWallTable(const res::ExeImage& exe, uint32_t tableVa, const res::TextTable& walls, std::vector<WallSection>& out) {
    constexpr int kCount = kWallTownCount * kWallSectionsPerTown;
    out.assign(kCount, WallSection{});
    for (int i = 0; i < kCount; ++i) {
        const uint8_t* e = exe.At(tableVa + uint32_t(i) * 0x24, 0x1c);
        if (!e) return false;
        auto i16 = [&](int off) { int16_t v; std::memcpy(&v, e + off, 2); return v; };
        auto u32 = [&](int off) { uint32_t v; std::memcpy(&v, e + off, 4); return v; };
        WallSection& w = out[i];
        w.x = i16(0);
        w.y = i16(2);
        w.hex = i16(4);
        for (int k = 0; k < kWallImageCount; ++k) w.images[k] = exe.CString(u32(8 + 4 * k));
    }
    // The original's check: ((end - begin) & ~3) > 0x2cb (at least 179 rows), but the last row read is 180.
    if (walls.Rows() < 181) return false;
    for (int t = 0; t < kWallTownCount; ++t)
        for (int k = 0; k < kWallSectionsPerTown; ++k) {
            const size_t row = size_t(3 + 20 * t + k);
            if (walls.Columns(row) < 2) return false;
            WallSection& w = out[t * kWallSectionsPerTown + k];
            w.name = walls.Cell(row, 0);
            w.hitPoints = int16_t(Atoi(walls.Cell(row, 1)));
        }
    return true;
}

bool LoadBallisticsTable(const res::TextTable& ballist, std::vector<BallisticsLevel>& out) {
    // The original's check: ((end - begin) & ~3) >= 0x18, i.e. at least 6 rows.
    if (ballist.Rows() < 6) return false;
    std::vector<BallisticsLevel> t(kBallisticsLevelCount);
    for (int l = 0; l < kBallisticsLevelCount; ++l) {
        const size_t row = 2 + size_t(l);
        if (ballist.Columns(row) < 10) return false;
        uint8_t v[8];
        for (int k = 0; k < 8; ++k) v[k] = uint8_t(Atoi(ballist.Cell(row, 2 + k)));
        t[l] = {v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]};
    }
    out = std::move(t);
    return true;
}

bool LoadMovementTable(const res::TextTable& movement, MovementTable& out) {
    // The original's check: row count (vector::size, 0x54d2b0) > 22.
    if (movement.Rows() < 23) return false;
    MovementTable m;
    for (int k = 0; k < kLandMoveRows; ++k) {
        if (movement.Columns(2 + size_t(k)) < 2) return false;
        m.land[k] = Atoi(movement.Cell(2 + size_t(k), 1));
    }
    for (int k = 0; k < kSeaMoveRows; ++k) {
        if (movement.Columns(2 + size_t(k)) < 4) return false;
        m.sea[k] = Atoi(movement.Cell(2 + size_t(k), 3));
    }
    for (int k = 0; k < kMoveBonusRows; ++k) {
        if (movement.Columns(2 + size_t(k)) < 6) return false;
        m.bonus[k] = Atoi(movement.Cell(2 + size_t(k), 5));
    }
    out = m;
    return true;
}

}  // namespace h3::game
