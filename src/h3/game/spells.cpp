#include "h3/game/spells.h"

#include <cstring>

#include "h3/core/crt.h"

namespace h3::game {

namespace {
SpellTextSource g_textSource = nullptr;
}  // namespace

void SetSpellTextSource(SpellTextSource source) { g_textSource = source; }

std::optional<int32_t> SpellWord(const std::vector<SpellInfo>& spells, int32_t spell, int64_t offset) {
    if (spells.empty() || !spells[0].edges) return std::nullopt;
    const SpellTableEdges& e = *spells[0].edges;
    const int64_t n = int64_t(spells.size()) * 0x88;
    const int64_t at = int64_t(spell) * 0x88 + offset;  // from the table's start
    for (const auto& r : kSpellRunTimeWritten)
        if (at + 4 > r[0] && at < r[1]) return std::nullopt;
    auto word = [](const std::vector<uint8_t>& v, int64_t i) -> std::optional<int32_t> {
        if (i < 0 || i + 4 > int64_t(v.size())) return std::nullopt;
        int32_t x;
        std::memcpy(&x, v.data() + i, 4);
        return x;
    };
    if (at < 0) return word(e.before, int64_t(e.before.size()) + at);
    if (at >= n) return word(e.after, at - n);
    if (at % 4) return std::nullopt;  // the indexes read whole fields
    const SpellInfo& r = spells[size_t(at / 0x88)];
    const int32_t o = int32_t(at % 0x88);
    auto text = [&](int k) -> std::optional<int32_t> {
        if (!g_textSource) return int32_t(r.textVa[k]);
        const std::optional<uint32_t> va = g_textSource(int32_t(at / 0x88), k);
        if (!va) return std::nullopt;
        return int32_t(*va);
    };
    if (o >= 0x20 && o < 0x30) return r.cost[(o - 0x20) / 4];
    if (o >= 0x34 && o < 0x44) return r.effect[(o - 0x34) / 4];
    if (o >= 0x44 && o < 0x68) return r.chance[(o - 0x44) / 4];
    if (o >= 0x68 && o < 0x78) return r.aiValue[(o - 0x68) / 4];
    if (o >= kSpellDescriptionTextField) return text(kSpellDescriptionText + (o - kSpellDescriptionTextField) / int32_t(sizeof(uint32_t)));
    switch (o) {
    case 0x00: return r.target;
    case 0x04: return int32_t(r.soundNameVa);
    case 0x08: return r.animation;
    case 0x0c: return int32_t(r.flags);
    case 0x18: return r.level;
    case 0x1c: return int32_t(r.school);
    case kSpellNameTextField: return text(kSpellNameText);
    case kSpellShortNameTextField: return text(kSpellShortNameText);
    case 0x30: return r.power;
    default: return std::nullopt;
    }
}

bool LoadSpellTable(const res::ExeImage& exe, uint32_t tableVa, const res::TextTable& sptraits, std::vector<SpellInfo>& out) {
    out.assign(kSpellCount, SpellInfo{});
    for (int i = 0; i < kSpellCount; ++i) {
        const uint8_t* e = exe.At(tableVa + uint32_t(i) * 0x88, 0x10);
        if (!e) return false;
        auto u32 = [&](int off) { uint32_t v; std::memcpy(&v, e + off, 4); return v; };
        SpellInfo& s = out[i];
        s.target = int32_t(u32(0x00));
        s.soundName = exe.CString(u32(0x04));
        s.soundNameVa = u32(0x04);
        s.animation = int32_t(u32(0x08));
        s.flags = u32(0x0c);
        for (int k = 0; k < kSpellTextCount; ++k)
            s.textVa[k] = kSpellTextStandIn + uint32_t(i) * kSpellTextStandInRecord + uint32_t(k) * kSpellTextStandInText;
    }
    {
        auto edges = std::make_shared<SpellTableEdges>();
        const uint8_t* before = exe.At(tableVa - kSpellEdge, kSpellEdge);
        const uint8_t* after = exe.At(tableVa + uint32_t(kSpellCount) * 0x88, kSpellEdge);
        if (before) edges->before.assign(before, before + kSpellEdge);
        if (after) edges->after.assign(after, after + kSpellEdge);
        for (SpellInfo& s : out) s.edges = edges;
    }
    // The original's check: ((end - begin) & ~3) > 0x16f, i.e. at least 92 rows.
    if (sptraits.Rows() < 92) return false;
    static const int kBlocks[][2] = {{5, 10}, {18, 60}, {81, 11}};  // {first row, spell count}
    int id = 0;
    for (const auto& b : kBlocks) {
        for (int k = 0; k < b[1]; ++k, ++id) {
            const size_t row = size_t(b[0] + k);
            if (sptraits.Columns(row) < 33) return false;
            auto cell = [&](size_t col) { return sptraits.Cell(row, col); };
            auto num = [&](size_t col) { return Atoi(cell(col)); };
            auto flag = [&](size_t col) { return cell(col)[0] != '\0' && cell(col)[0] != ' '; };
            SpellInfo& s = out[id];
            s.name = cell(0);
            s.shortName = cell(1);
            s.level = num(2);
            s.school = 0;
            if (flag(3)) s.school = kSpellSchoolEarth;
            if (flag(4)) s.school |= kSpellSchoolWater;
            if (flag(5)) s.school |= kSpellSchoolFire;
            if (flag(6)) s.school |= kSpellSchoolAir;
            for (int j = 0; j < kSpellMasteryCount; ++j) s.cost[j] = num(7 + j);
            s.power = num(11);
            for (int j = 0; j < kSpellMasteryCount; ++j) s.effect[j] = num(12 + j);
            for (int j = 0; j < kTownTypeCount; ++j) s.chance[j] = num(16 + j);
            for (int j = 0; j < kSpellMasteryCount; ++j) s.aiValue[j] = num(25 + j);
            for (int j = 0; j < kSpellMasteryCount; ++j) s.description[j] = cell(29 + j);
        }
    }
    return true;
}

namespace {
using A = content::ArtifactId;
using content::Raw;
constexpr int kTomeOfFireMagic = Raw(A::TomeOfFireMagic), kTomeOfAirMagic = Raw(A::TomeOfAirMagic),
              kTomeOfWaterMagic = Raw(A::TomeOfWaterMagic), kTomeOfEarthMagic = Raw(A::TomeOfEarthMagic),
              kSeaCaptainsHat = Raw(A::SeaCaptainsHat), kSpellbindersHat = Raw(A::SpellbindersHat),
              kArmageddonsBlade = Raw(A::ArmageddonsBlade), kTitansThunder = Raw(A::TitansThunder);
constexpr size_t kSummonBoat = Raw(content::SpellId::SummonBoat), kScuttleBoat = Raw(content::SpellId::ScuttleBoat),
                 kArmageddon = Raw(content::SpellId::Armageddon),
                 kTitansLightningBolt = Raw(content::SpellId::TitansLightningBolt);
constexpr int32_t kTopSpellLevel = 5;
}  // namespace

SpellSet ArtifactSpells(int artifact, const std::vector<SpellInfo>& spells) {
    SpellSet out;
    auto bySchool = [&](uint32_t bit) {
        for (int s = 0; s < kHeroSpellCount; ++s)
            if (spells[size_t(s)].school & bit) out.set(size_t(s));
    };
    switch (artifact) {
    case kTomeOfFireMagic: bySchool(kSpellSchoolFire); break;
    case kTomeOfAirMagic: bySchool(kSpellSchoolAir); break;
    case kTomeOfWaterMagic: bySchool(kSpellSchoolWater); break;
    case kTomeOfEarthMagic: bySchool(kSpellSchoolEarth); break;
    case kSeaCaptainsHat:
        out.set(kSummonBoat);
        out.set(kScuttleBoat);
        break;
    case kSpellbindersHat:
        for (int s = 0; s < kHeroSpellCount; ++s)
            if (spells[size_t(s)].level == kTopSpellLevel) out.set(size_t(s));
        break;
    case kArmageddonsBlade: out.set(kArmageddon); break;
    case kTitansThunder: out.set(kTitansLightningBolt); break;
    default: break;
    }
    if (artifact != kTitansThunder) out.reset(kTitansLightningBolt);
    return out;
}

}  // namespace h3::game
