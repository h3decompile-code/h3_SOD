#include "h3/adv/hero_magic.h"

#include <cstdlib>

#include "h3/adv/pathfinder.h"
#include "h3/mod/hdplus.h"

namespace h3::adv {

namespace {

using content::ObjectType;
using content::Raw;
using content::SecondarySkill;
// The spell schools (the spell table's school bits).
constexpr uint32_t kSchoolAir = 1, kSchoolFire = 2, kSchoolWater = 4, kSchoolEarth = 8, kSchoolAll = 0xf;
constexpr int kAirMagic = Raw(SecondarySkill::AirMagic), kFireMagic = Raw(SecondarySkill::FireMagic),
              kWaterMagic = Raw(SecondarySkill::WaterMagic), kEarthMagic = Raw(SecondarySkill::EarthMagic);
constexpr int32_t kExpert = Raw(content::SecondarySkillLevel::Expert);
constexpr int32_t kArmageddon = Raw(content::SpellId::Armageddon);
constexpr int32_t kTitansLightningBolt = Raw(content::SpellId::TitansLightningBolt);
constexpr int32_t kArmageddonsBlade = Raw(content::ArtifactId::ArmageddonsBlade);

int32_t Sx10(int32_t v) { return int32_t(int16_t(uint16_t(uint32_t(v) << 6))) >> 6; }
int32_t Sx4(int32_t v) { return int32_t(int8_t(uint8_t(uint32_t(v) << 4))) >> 4; }

// The cell at (x, y, z) by the map's size (H3MainSetup::GetMapItem: no checks); null past the cells.
const map::MapCell* CellAt(const map::MapBody& m, int32_t x, int32_t y, int32_t z) {
    const int64_t n = m.size;
    const int64_t i = (int64_t(z) * n + y) * n + x;
    if (i < 0 || i >= int64_t(m.cells.size())) return nullptr;
    return &m.cells[size_t(i)];
}

// The hero's position fields as a type_point's x, y and z: true when they are the "no position" values.
bool NoPosition(const game::HeroState& h) {
    return (uint32_t(h.x) & kPointCoordBits) == kPointCoordBits && (uint32_t(h.y) & kPointCoordBits) == kPointCoordBits &&
           (uint32_t(h.z) & kPointLevelBits) == kPointLevelBits;
}

// armyGroup::isMember GOG 0x44ab80: a slot holds the creature.
bool HasCreature(const int32_t* types, int32_t creature) {
    for (int k = 0; k < game::kArmySlotCount; ++k)
        if (types[k] == creature) return true;
    return false;
}

}  // namespace

std::optional<int32_t> MagicTerrainType(const map::MapCell& c, const map::MapObjects& s, const std::vector<HeroUnder>& heroes) {
    const std::optional<int32_t> special = SpecialTerrain(c, s, heroes);
    if (!special) return std::nullopt;
    switch (content::FromRaw<ObjectType>(*special)) {
    case ObjectType::MagicPlains1: return int32_t(kMagicPlainsTerrain);
    case ObjectType::FieryFields: return int32_t(kFieryFieldsTerrain);
    case ObjectType::LucidPools: return int32_t(kLucidPoolsTerrain);
    case ObjectType::MagicClouds: return int32_t(kMagicCloudsTerrain);
    case ObjectType::Rocklands: return int32_t(kRocklandsTerrain);
    default: return int32_t(kNoMagicTerrain);
    }
}

std::optional<int32_t> SpecialSpellTerrain(const game::HeroState& h, const map::MapBody& m, const map::MapObjects& s,
                                           const std::vector<HeroUnder>& heroes) {
    if (NoPosition(h)) return -1;
    const map::MapCell* c = CellAt(m, Sx10(h.x), Sx10(h.y), Sx4(h.z));
    if (!c) return std::nullopt;
    return MagicTerrainType(*c, s, heroes);
}

std::optional<int32_t> SpecialTerrainObjectType(const game::HeroState& h, const map::MapBody& m,
                                                const map::MapObjects& s, const std::vector<HeroUnder>& heroes) {
    if (NoPosition(h)) return 0;
    const map::MapCell* c = CellAt(m, Sx10(h.x), Sx10(h.y), Sx4(h.z));
    if (!c) return std::nullopt;
    return SpecialTerrain(*c, s, heroes);
}

int32_t SpellSchoolLevel(const game::HeroState& h, uint32_t schools, int32_t terrain) {
    uint32_t covered = 0;
    switch (terrain) {
    case kMagicPlainsTerrain: covered = kSchoolAll; break;
    case kLucidPoolsTerrain: covered = kSchoolWater; break;
    case kFieryFieldsTerrain: covered = kSchoolFire; break;
    case kRocklandsTerrain: covered = kSchoolEarth; break;
    case kMagicCloudsTerrain: covered = kSchoolAir; break;
    default: break;
    }
    if (schools & covered) return kExpert;
    int32_t level = 0;
    if ((schools & kSchoolAir) && h.secSkill[kAirMagic] > 0) level = h.secSkill[kAirMagic];
    if ((schools & kSchoolFire) && h.secSkill[kFireMagic] > level) level = h.secSkill[kFireMagic];
    if ((schools & kSchoolEarth) && h.secSkill[kEarthMagic] > level) level = h.secSkill[kEarthMagic];
    if ((schools & kSchoolWater) && h.secSkill[kWaterMagic] > level) level = h.secSkill[kWaterMagic];
    return level;
}

std::optional<int32_t> SpellExpertise(const game::HeroState& h, int32_t spell, int32_t terrain, const game::HeroTables& t) {
    if (spell == kArmageddon) {  // expert with Armageddon's Blade
        for (const game::HeroArtifact& a : h.bodyArtifacts)
            if (a.id == kArmageddonsBlade) return kExpert;
        if (t.artifacts->size() <= kArmageddonsBlade) return std::nullopt;
        const int32_t combo = (*t.artifacts)[kArmageddonsBlade].partOfCombo;
        if (combo != -1 && game::WearsArtifact(h, t.combinations[combo].id, t)) return kExpert;
    }
    if (spell < 0 || size_t(spell) >= t.spells->size()) return std::nullopt;
    return SpellSchoolLevel(h, (*t.spells)[size_t(spell)].school, terrain);
}

std::optional<int32_t> SpellExpertiseWithoutHero(int32_t spell, int32_t terrain, const game::HeroTables& t) {
    if (mod::HdPlus()) {  // HD+'s HiHook 0x4e52f0 (HD_SOD 0x01089d70): no hero, 2
        constexpr int32_t kLevelWithoutHero = 2;
        mod::NoteChange("HD+: a spell's level without a hero");
        return kLevelWithoutHero;
    }
    if (spell == kArmageddon) return std::nullopt;  // the Armageddon's Blade test reads the hero's artifacts
    if (spell < 0 || size_t(spell) >= t.spells->size()) return std::nullopt;
    uint32_t covered = 0;
    switch (terrain) {
    case kMagicPlainsTerrain: covered = kSchoolAll; break;
    case kLucidPoolsTerrain: covered = kSchoolWater; break;
    case kFieryFieldsTerrain: covered = kSchoolFire; break;
    case kRocklandsTerrain: covered = kSchoolEarth; break;
    case kMagicCloudsTerrain: covered = kSchoolAir; break;
    default: break;
    }
    if ((*t.spells)[size_t(spell)].school & covered) return kExpert;
    return std::nullopt;  // m_skillLevel of the null hero
}

std::optional<int32_t> SpellCost(const game::HeroState& h, int32_t spell, const int32_t* opponentTypes, int32_t terrain,
                                 const game::HeroTables& t) {
    if (spell == kTitansLightningBolt) return 0;
    const std::optional<int32_t> level = SpellExpertise(h, spell, terrain, t);
    if (!level || spell < 0 || size_t(spell) >= t.spells->size()) return std::nullopt;
    // m_manaCost[level] unchecked: a school level past expert reads the record's next fields (game::SpellWord).
    const std::optional<int32_t> base = game::SpellCostAt(*t.spells, spell, *level);
    if (!base) return std::nullopt;
    int32_t cost = *base;
    if (opponentTypes) {
        if (HasCreature(opponentTypes, 20) || HasCreature(opponentTypes, 21)) cost += 2;
        if (HasCreature(h.armyTypes, 34) || HasCreature(h.armyTypes, 35)) cost -= 2;
    }
    return cost < 1 ? 1 : cost;
}

int32_t FindSummonableBoat(const game::HeroState& h, const std::vector<map::Boat>& boats, int32_t player) {
    for (size_t i = 0; i < boats.size(); ++i) {  // game::getHeroBoat(hero, 0)
        const map::Boat& b = boats[i];
        if (b.active && b.hero == h.id && b.unknown24 == 0) return int32_t(i);
    }
    int32_t best = -1, bestDistance = 0;
    for (size_t i = 0; i < boats.size(); ++i) {
        const map::Boat& b = boats[i];
        if (!b.active || b.unknown24 != 0) continue;
        if (int32_t(int8_t(b.owner)) != player && b.owner != 0xff) continue;
        const int32_t d = std::abs(int32_t(int16_t(b.y)) - h.y) + std::abs(int32_t(int16_t(b.x)) - h.x);
        if (best == -1 || d <= bestDistance) {
            best = int32_t(i);
            bestDistance = d;
        }
    }
    return best;
}

int32_t NewBoatId(std::vector<map::Boat>& boats) {
    for (size_t i = 0; i < boats.size(); ++i)
        if (!boats[i].active) return int32_t(i);
    if (boats.size() >= 64) return -1;
    // Inlined here: type_obscuring_object::type_obscuring_object GOG 0x4d7470 (its initialize: the next lines)
    map::Boat b;
    b.x = b.y = b.z = 0xffff;
    b.obscuring = 0;
    b.cellObjectType = 0;
    b.cellEntrance = 0;
    b.cellSetup = 0;
    b.active = 0;
    b.px = b.py = 0;
    b.pz = 0;
    b.index = b.subtype = b.unknown1b = b.owner = 0;
    b.hero = 0;
    b.unknown24 = 0;
    boats.push_back(b);
    return int32_t(boats.size()) - 1;
}

std::optional<bool> CanSummonBoat(const game::HeroState& h, const map::MapBody& m, map::MapObjects& s,
                                  const std::vector<HeroUnder>& heroes, const game::HeroTables& t, int32_t player) {
    if (!h.availableSpells[kSpellSummonBoat]) return false;
    if (t.spells->empty()) return std::nullopt;
    const game::SpellInfo& spell = (*t.spells)[kSpellSummonBoat];
    const int32_t plain = SpellSchoolLevel(h, spell.school, -1);
    int32_t terrain = -1;
    if (!NoPosition(h)) {
        // Inlined here: NewfullMap::zCell GOG 0x408770 (the hero's cell, the packed coordinates sign-extended).
        const map::MapCell* c = CellAt(m, Sx10(h.x), Sx10(h.y), Sx4(h.z));
        if (!c) return std::nullopt;
        const std::optional<int32_t> magic = MagicTerrainType(*c, s, heroes);
        if (!magic) return std::nullopt;
        terrain = *magic;
    }
    const int32_t level = SpellSchoolLevel(h, spell.school, terrain);
    const std::optional<int32_t> base = game::SpellCostAt(*t.spells, kSpellSummonBoat, level);  // unchecked
    if (!base) return std::nullopt;
    int32_t cost = *base;
    if (cost < 1) cost = 1;
    if (h.spellPoints < cost) return false;
    if (FindSummonableBoat(h, s.boats, player) != -1) return true;
    if (plain < 2) return false;
    return NewBoatId(s.boats) != -1;
}

}  // namespace h3::adv
