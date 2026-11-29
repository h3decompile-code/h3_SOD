#include "h3/game/heroes.h"

#include <cstring>

#include "h3/core/crt.h"

namespace h3::game {

namespace {
uint32_t U32(const uint8_t* e, int off) {
    uint32_t v;
    std::memcpy(&v, e + off, 4);
    return v;
}
}  // namespace

bool LoadSecondarySkillTable(const res::TextTable& sstraits, std::vector<SecondarySkillText>& out) {
    out.assign(kSecondarySkillCount, SecondarySkillText{});
    // The original's check: ((end - begin) & ~3) >= 0x78, i.e. at least 30 rows.
    if (sstraits.Rows() < 30) return false;
    for (int i = 0; i < kSecondarySkillCount; ++i) {
        const size_t row = 2 + size_t(i);
        if (sstraits.Columns(row) < 4) return false;
        SecondarySkillText& s = out[i];
        s.name = sstraits.Cell(row, 0);
        for (int k = 0; k < kSkillMasteryCount; ++k) s.description[k] = sstraits.Cell(row, 1 + k);
    }
    return true;
}

bool LoadHeroTable(const res::ExeImage& exe, uint32_t tableVa, const res::TextTable& hotraits, std::vector<HeroInfo>& out) {
    out.assign(kHeroCount, HeroInfo{});
    for (int i = 0; i < kHeroCount; ++i) {
        const uint8_t* e = exe.At(tableVa + uint32_t(i) * 0x5c, 0x5c);
        if (!e) return false;
        HeroInfo& h = out[i];
        h.female = int32_t(U32(e, 0x00));
        h.race = int32_t(U32(e, 0x04));
        h.heroClass = int32_t(U32(e, 0x08));
        for (int k = 0; k < kHeroStartingSkills; ++k)
            for (int j = 0; j < 2; ++j) h.skill[k][j] = int32_t(U32(e, 0x0c + 8 * k + 4 * j));
        h.hasSpellbook = e[0x1c];
        h.startingSpell = int32_t(U32(e, 0x20));
        for (int k = 0; k < kHeroStartingStacks; ++k) h.armyType[k] = int32_t(U32(e, 0x24 + 4 * k));
        h.smallPortrait = exe.CString(U32(e, 0x30));
        h.largePortrait = exe.CString(U32(e, 0x34));
        h.roe = e[0x38];
        h.expansion = e[0x39];
        h.campaign = e[0x3a];
        h.unk3c = int32_t(U32(e, 0x3c));
    }
    // The original's check: at least 158 rows.
    if (hotraits.Rows() < 158) return false;
    for (int i = 0; i < kHeroCount; ++i) {
        const size_t row = 2 + size_t(i);
        if (hotraits.Columns(row) < 9) return false;
        auto num = [&](size_t col) { return Atoi(hotraits.Cell(row, col)); };
        HeroInfo& h = out[i];
        h.name = hotraits.Cell(row, 0);
        for (int k = 0; k < kHeroStartingStacks; ++k) {
            h.armyLow[k] = num(1 + 3 * k);
            h.armyHigh[k] = num(2 + 3 * k);
        }
    }
    return true;
}

bool LoadHeroPortraits(const res::ExeImage& exe, uint32_t tableVa, std::vector<HeroPortrait>& out) {
    out.assign(kHeroPortraitCount, HeroPortrait{});
    for (int i = 0; i < kHeroPortraitCount; ++i) {
        const uint8_t* e = exe.At(tableVa + uint32_t(i) * 0x5c, 0x5c);
        if (!e) return false;
        out[size_t(i)].small = exe.CString(U32(e, 0x30));
        out[size_t(i)].large = exe.CString(U32(e, 0x34));
    }
    return true;
}

bool LoadHeroClassTable(const res::ExeImage& exe, uint32_t tableVa, const res::TextTable& hctraits,
                        std::vector<HeroClassInfo>& out) {
    out.assign(kHeroClassCount, HeroClassInfo{});
    for (int i = 0; i < kHeroClassCount; ++i) {
        const uint8_t* e = exe.At(tableVa + uint32_t(i) * 0x40, 4);
        if (!e) return false;
        out[i].town = int32_t(U32(e, 0));
    }
    // The original's check: at least 20 rows.
    if (hctraits.Rows() < 20) return false;
    for (int i = 0; i < kHeroClassCount; ++i) {
        const size_t row = 2 + size_t(i);
        if (hctraits.Columns(row) < 51) return false;
        auto byte = [&](size_t col) { return uint8_t(Atoi(hctraits.Cell(row, col))); };
        HeroClassInfo& c = out[i];
        c.name = hctraits.Cell(row, 0);
        c.aggression = float(Atof(hctraits.Cell(row, 1)));  // FSTP m32: round double -> float to nearest
        for (int k = 0; k < kPrimarySkillCount; ++k) {
            c.primaryStart[k] = byte(2 + k);
            c.primaryLow[k] = byte(6 + k);
            c.primaryHigh[k] = byte(10 + k);
        }
        for (int k = 0; k < kSecondarySkillCount; ++k) c.secondaryChance[k] = byte(14 + k);
        for (int k = 0; k < kTownTypeCount; ++k) c.tavernChance[k] = byte(42 + k);
    }
    return true;
}

bool LoadHeroSpecialtyTable(const res::ExeImage& exe, uint32_t tableVa, const res::TextTable& herospec,
                            std::vector<HeroSpecialty>& out) {
    out.assign(kHeroCount, HeroSpecialty{});
    for (int i = 0; i < kHeroCount; ++i) {
        const uint8_t* e = exe.At(tableVa + uint32_t(i) * 0x28, 0x1c);
        if (!e) return false;
        HeroSpecialty& s = out[i];
        s.type = int32_t(U32(e, 0x00));
        s.bonusId = int32_t(U32(e, 0x04));
        s.attackBonus = int32_t(U32(e, 0x08));
        s.defenseBonus = int32_t(U32(e, 0x0c));
        s.damageBonus = int32_t(U32(e, 0x10));
        s.upgrade2 = int32_t(U32(e, 0x14));
        s.upgradeTo = int32_t(U32(e, 0x18));
    }
    // The original's check: ((end - begin) & ~3) > 0x277, i.e. at least 158 rows.
    if (herospec.Rows() < 158) return false;
    for (int i = 0; i < kHeroCount; ++i) {
        const size_t row = 2 + size_t(i);
        if (herospec.Columns(row) < 3) return false;
        out[i].shortName = herospec.Cell(row, 0);
        out[i].fullName = herospec.Cell(row, 1);
        out[i].description = herospec.Cell(row, 2);
    }
    return true;
}

bool ExtendSpecialtiesPastTable(const res::ExeImage& exe, uint32_t specialtyVa, uint32_t heroVa,
                                const std::vector<HeroInfo>& heroes, std::vector<HeroSpecialty>& specialties) {
    if (specialties.size() != size_t(kHeroCount) || heroes.size() != size_t(kHeroCount)) return false;
    const uint32_t first = specialtyVa + uint32_t(kHeroCount) * 0x28;
    const uint32_t size = uint32_t(kSpecialtyRowsWithPast - kHeroCount) * 0x28;
    const uint8_t* file = exe.At(first, size);
    if (!file || heroVa < first) return false;
    // The bytes as the game holds them; known[i] 0 for a byte of a heap pointer.
    std::vector<uint8_t> bytes(file, file + size), known(size, 1);
    auto put = [&](uint32_t va, uint32_t v, bool isKnown) {
        for (uint32_t k = 0; k < 4; ++k) {
            if (va + k < first || va + k >= first + size) continue;
            bytes[va + k - first] = uint8_t(v >> (8 * k));
            known[va + k - first] = isKnown ? 1 : 0;
        }
    };
    for (int i = 0; i < kHeroCount; ++i) {
        const uint32_t rec = heroVa + uint32_t(i) * 0x5c;
        if (rec >= first + size) break;
        const HeroInfo& h = heroes[size_t(i)];
        put(rec + 0x40, 0, false);  // the name: a pointer into the loaded HOTRAITS.TXT
        for (int k = 0; k < kHeroStartingStacks; ++k) {
            put(rec + 0x44 + 8 * uint32_t(k), uint32_t(h.armyLow[k]), true);
            put(rec + 0x48 + 8 * uint32_t(k), uint32_t(h.armyHigh[k]), true);
        }
    }
    for (int r = kHeroCount; r < kSpecialtyRowsWithPast; ++r) {
        const size_t at = size_t(r - kHeroCount) * 0x28;
        HeroSpecialty s;
        s.pastTable = true;
        int32_t* fields[7] = {&s.type, &s.bonusId, &s.attackBonus, &s.defenseBonus, &s.damageBonus, &s.upgrade2,
                              &s.upgradeTo};
        for (int k = 0; k < 7; ++k) {
            const size_t o = at + size_t(4 * k);
            if (known[o] && known[o + 1] && known[o + 2] && known[o + 3]) {
                *fields[k] = int32_t(U32(bytes.data(), int(o)));
            } else {
                *fields[k] = kUnknownSpecialtyDword;
                s.unknown = uint8_t(s.unknown | (1u << k));
            }
        }
        specialties.push_back(std::move(s));
    }
    return true;
}

}  // namespace h3::game
