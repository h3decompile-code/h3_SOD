#include "h3/game/heroes.h"

#include <cstring>

#include "h3/core/crt.h"
#include "h3/game/town_past.h"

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
    // Inlined here: ResourceManager::GetSpreadsheet GOG 0x55c0a0 (sstraits.txt is loaded by the caller, LoadTextTable, and passed in)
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
    // Inlined here: ResourceManager::GetSpreadsheet GOG 0x55c0a0 (hotraits.txt is loaded by the caller, LoadTextTable, and passed in)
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

PortraitRef StaticNameAt(const res::ExeImage& exe, uint32_t va) {
    PortraitRef r;
    const uint8_t* f = exe.At(va, 4);
    if (!f) return r;  // .bss or outside the image
    const uint32_t p = U32(f, 0);
    if (p == 0) {
        r.kind = PortraitKind::Null;
    } else if (exe.ReadOnlyString(p, r.name)) {
        r.kind = PortraitKind::Name;
    } else if (exe.At(p, 1)) {
        r.kind = PortraitKind::Name;
        r.name = exe.CString(p);
    }
    return r;
}

bool ExtendPortraitsPastTable(const res::ExeImage& exe, uint32_t heroVa, uint32_t classVa,
                              const std::vector<HeroClassInfo>& classes, std::vector<HeroPortraitPast>& out) {
    out.clear();
    if (classes.size() != size_t(kHeroClassCount)) return false;
    constexpr uint32_t kClassSize = 0x40, kNameField = 0x04;
    // akHeroClassTraits' fields hctraits.txt fills; akHeroTraits' portrait names; a dword's size.
    constexpr uint32_t kTownField = 0x00, kAggressionField = 0x08, kPrimaryStartField = 0x0c, kPrimaryLowField = 0x10,
                       kPrimaryHighField = 0x14, kSecondaryChanceField = 0x18, kTavernChanceField = 0x34;
    constexpr uint32_t kHeroRecordSize = 0x5c, kSmallPortraitField = 0x30, kLargePortraitField = 0x34, kDword = 4;
    const uint32_t classEnd = classVa + uint32_t(kHeroClassCount) * kClassSize;
    // A class record's dword as hctraits.txt leaves it; nameOf: the class whose name pointer it is, else -1.
    auto classDword = [&](uint32_t va, int& nameOf) -> uint32_t {
        const uint32_t k = (va - classVa) / kClassSize, o = (va - classVa) % kClassSize;
        const HeroClassInfo& c = classes[k];
        uint8_t rec[kClassSize] = {};
        if (const uint8_t* f = exe.At(classVa + k * kClassSize, kClassSize)) std::memcpy(rec, f, kClassSize);
        std::memcpy(rec + kTownField, &c.town, sizeof c.town);
        std::memcpy(rec + kAggressionField, &c.aggression, sizeof c.aggression);
        std::memcpy(rec + kPrimaryStartField, c.primaryStart, sizeof c.primaryStart);
        std::memcpy(rec + kPrimaryLowField, c.primaryLow, sizeof c.primaryLow);
        std::memcpy(rec + kPrimaryHighField, c.primaryHigh, sizeof c.primaryHigh);
        std::memcpy(rec + kSecondaryChanceField, c.secondaryChance, sizeof c.secondaryChance);
        std::memcpy(rec + kTavernChanceField, c.tavernChance, sizeof c.tavernChance);
        nameOf = o == kNameField ? int(k) : -1;
        return U32(rec, int(o));
    };
    auto resolve = [&](uint32_t va) {
        PortraitRef r;
        int nameOf = -1;
        uint32_t p = 0;
        if (va >= classVa && va + kDword <= classEnd) {
            p = classDword(va, nameOf);
        } else if (const uint8_t* f = exe.At(va, kDword)) {
            p = U32(f, 0);
        } else {
            return r;  // .bss or outside the image: run-time bytes not modelled
        }
        if (nameOf >= 0) {
            r.kind = PortraitKind::Name;
            r.name = classes[size_t(nameOf)].name;
        } else if (p == 0) {
            r.kind = PortraitKind::Null;
        } else if (p >= classVa && p < classEnd) {
            // a string inside the class records (run-time bytes): not modelled, Fault
        } else if (exe.ReadOnlyString(p, r.name)) {
            r.kind = PortraitKind::Name;
        } else if (exe.At(p, 1)) {
            r.kind = PortraitKind::Name;  // herodefs' .data: the portrait names and the records' leading fields
            r.name = exe.CString(p);
        }
        return r;
    };
    for (int i = kHeroPortraitCount; i < kHeroPortraitRowsWithPast; ++i) {
        const uint32_t row = heroVa + uint32_t(i) * kHeroRecordSize;
        out.push_back({resolve(row + kSmallPortraitField), resolve(row + kLargePortraitField)});
    }
    return true;
}

std::optional<uint8_t> HeroClassTableByte(const std::vector<HeroClassInfo>& classes, int64_t offset) {
    constexpr int64_t kRow = 0x40;
    constexpr int64_t kTown = 0x00, kName = 0x04, kAggression = 0x08, kPrimaryStart = 0x0c, kPrimaryLow = 0x10,
                      kPrimaryHigh = 0x14, kSecondary = 0x18, kTavern = 0x34, kPadding = kTavern + kTownTypeCount;
    if (offset < 0) return std::nullopt;
    if (offset >= int64_t(classes.size()) * kRow) return HeroClassTailByte(offset);
    const HeroClassInfo& c = classes[size_t(offset / kRow)];
    const int64_t at = offset % kRow;
    const auto byteOf = [](const void* field, int64_t k) { return static_cast<const uint8_t*>(field)[k]; };
    if (at < kName) return byteOf(&c.town, at - kTown);
    if (at < kAggression) return std::nullopt;  // m_name: heroClassStrings' heap copy
    if (at < kPrimaryStart) return byteOf(&c.aggression, at - kAggression);
    if (at < kPrimaryLow) return c.primaryStart[at - kPrimaryStart];
    if (at < kPrimaryHigh) return c.primaryLow[at - kPrimaryLow];
    if (at < kSecondary) return c.primaryHigh[at - kPrimaryHigh];
    if (at < kTavern) return c.secondaryChance[at - kSecondary];
    if (at < kPadding) return c.tavernChance[at - kTavern];
    return uint8_t(0);
}

bool LoadHeroClassTable(const res::ExeImage& exe, uint32_t tableVa, const res::TextTable& hctraits,
                        std::vector<HeroClassInfo>& out) {
    out.assign(kHeroClassCount, HeroClassInfo{});
    // Inlined here: ResourceManager::GetSpreadsheet GOG 0x55c0a0 (hctraits.txt is loaded by the caller, LoadTextTable, and passed in)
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
    // Inlined here: ResourceManager::GetSpreadsheet GOG 0x55c0a0 (herospec.txt is loaded by the caller, LoadTextTable, and passed in)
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
    // akHeroTraits' record: its size, the name pointer and the starting stacks' low / high counts (8 bytes a stack);
    // akHeroSpecialty's text pointers; a dword.
    constexpr uint32_t kHeroRecordSize = 0x5c, kHeroNameField = 0x40, kArmyLowField = 0x44, kArmyHighField = 0x48,
                       kArmyStride = 8;
    constexpr uint32_t kShortTextField = 0x1c, kDescriptionField = 0x24, kDword = 4, kBitsPerByte = 8;
    constexpr int kSpecialtyDwords = 7;  // type, bonus id, attack, defense, damage, upgrade2, upgradeTo
    const uint32_t first = specialtyVa + uint32_t(kHeroCount) * 0x28;
    const uint32_t size = uint32_t(kSpecialtyRowsWithPast - kHeroCount) * 0x28;
    const uint8_t* file = exe.At(first, size);
    if (!file || heroVa < first) return false;
    // The bytes as the game holds them; known[i] 0 for a byte of a heap pointer.
    std::vector<uint8_t> bytes(file, file + size), known(size, 1);
    auto put = [&](uint32_t va, uint32_t v, bool isKnown) {
        for (uint32_t k = 0; k < kDword; ++k) {
            if (va + k < first || va + k >= first + size) continue;
            bytes[va + k - first] = uint8_t(v >> (kBitsPerByte * k));
            known[va + k - first] = isKnown ? 1 : 0;
        }
    };
    auto dwordKnown = [&](size_t o) {
        for (uint32_t k = 0; k < kDword; ++k)
            if (!known[o + k]) return false;
        return true;
    };
    for (int i = 0; i < kHeroCount; ++i) {
        const uint32_t rec = heroVa + uint32_t(i) * kHeroRecordSize;
        if (rec >= first + size) break;
        const HeroInfo& h = heroes[size_t(i)];
        put(rec + kHeroNameField, 0, false);  // the name: a pointer into the loaded HOTRAITS.TXT
        for (int k = 0; k < kHeroStartingStacks; ++k) {
            put(rec + kArmyLowField + kArmyStride * uint32_t(k), uint32_t(h.armyLow[k]), true);
            put(rec + kArmyHighField + kArmyStride * uint32_t(k), uint32_t(h.armyHigh[k]), true);
        }
    }
    for (int r = kHeroCount; r < kSpecialtyRowsWithPast; ++r) {
        const size_t at = size_t(r - kHeroCount) * 0x28;
        HeroSpecialty s;
        s.pastTable = true;
        int32_t* fields[kSpecialtyDwords] = {&s.type,        &s.bonusId,  &s.attackBonus, &s.defenseBonus,
                                             &s.damageBonus, &s.upgrade2, &s.upgradeTo};
        for (int k = 0; k < kSpecialtyDwords; ++k) {
            const size_t o = at + size_t(kDword) * size_t(k);
            if (dwordKnown(o)) {
                *fields[k] = int32_t(U32(bytes.data(), int(o)));
            } else {
                *fields[k] = kUnknownSpecialtyDword;
                s.unknown = uint8_t(s.unknown | (1u << k));
            }
        }
        // The texts' char*: a hero's name pointer (+0x40 of akHeroTraits' record) is that name; a known dword is
        // read like any static name, except a pointer into the hero records (bytes the game rewrites: Fault).
        auto text = [&](uint32_t offset) {
            const uint32_t va = first + uint32_t(at) + offset;
            PortraitRef t;
            if (va >= heroVa && (va - heroVa) % kHeroRecordSize == kHeroNameField &&
                (va - heroVa) / kHeroRecordSize < uint32_t(kHeroCount)) {
                t.kind = PortraitKind::Name;
                t.name = heroes[size_t((va - heroVa) / kHeroRecordSize)].name;
                return t;
            }
            const size_t o = at + offset;
            if (!dwordKnown(o)) return t;
            const uint32_t p = U32(bytes.data(), int(o));
            if (p == 0) {
                t.kind = PortraitKind::Null;
            } else if (p >= heroVa && p < heroVa + uint32_t(kHeroCount) * kHeroRecordSize) {
                // a string inside the hero records (run-time bytes): Fault
            } else if (exe.ReadOnlyString(p, t.name)) {
                t.kind = PortraitKind::Name;
            } else if (exe.At(p, 1)) {
                t.kind = PortraitKind::Name;
                t.name = exe.CString(p);
            }
            return t;
        };
        s.shortPast = text(kShortTextField);
        s.descriptionPast = text(kDescriptionField);
        specialties.push_back(std::move(s));
    }
    return true;
}

}  // namespace h3::game
