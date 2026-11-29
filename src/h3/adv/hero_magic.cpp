#include "h3/adv/hero_magic.h"

#include <cstdlib>

namespace h3::adv {

namespace {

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
    return (uint32_t(h.x) & 0x3ff) == 0x3ff && (uint32_t(h.y) & 0x3ff) == 0x3ff && (uint32_t(h.z) & 0xf) == 0xf;
}

// armyGroup::isMember GOG 0x44ab80: a slot holds the creature.
bool HasCreature(const int32_t* types, int32_t creature) {
    for (int k = 0; k < 7; ++k)
        if (types[k] == creature) return true;
    return false;
}

}  // namespace

std::optional<int32_t> MagicTerrainType(const map::MapCell& c, const map::MapObjects& s, const std::vector<HeroUnder>& heroes) {
    const std::optional<int32_t> special = SpecialTerrain(c, s, heroes);
    if (!special) return std::nullopt;
    switch (*special) {
    case 0x2e: return 1;
    case 0xe2: return 7;
    case 0xe4: return 6;
    case 0xe5: return 9;
    case 0xe7: return 8;
    default: return -1;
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
    case 1: covered = 0xf; break;
    case 6: covered = 4; break;
    case 7: covered = 2; break;
    case 8: covered = 8; break;
    case 9: covered = 1; break;
    default: break;
    }
    if (schools & covered) return 3;
    int32_t level = 0;
    if ((schools & 1) && h.secSkill[15] > 0) level = h.secSkill[15];       // Air Magic
    if ((schools & 2) && h.secSkill[14] > level) level = h.secSkill[14];   // Fire Magic
    if ((schools & 8) && h.secSkill[17] > level) level = h.secSkill[17];   // Earth Magic
    if ((schools & 4) && h.secSkill[16] > level) level = h.secSkill[16];   // Water Magic
    return level;
}

std::optional<int32_t> SpellExpertise(const game::HeroState& h, int32_t spell, int32_t terrain, const game::HeroTables& t) {
    if (spell == 26) {  // Armageddon: expert with Armageddon's Blade
        for (const game::HeroArtifact& a : h.bodyArtifacts)
            if (a.id == 128) return 3;
        if (t.artifacts->size() <= 128) return std::nullopt;
        const int32_t combo = (*t.artifacts)[128].partOfCombo;
        if (combo != -1 && game::WearsArtifact(h, t.combinations[combo].id, t)) return 3;
    }
    if (spell < 0 || size_t(spell) >= t.spells->size()) return std::nullopt;
    return SpellSchoolLevel(h, (*t.spells)[size_t(spell)].school, terrain);
}

std::optional<int32_t> SpellExpertiseWithoutHero(int32_t spell, int32_t terrain, const game::HeroTables& t) {
    if (spell == 26) return std::nullopt;  // the Armageddon's Blade test reads the hero's artifacts
    if (spell < 0 || size_t(spell) >= t.spells->size()) return std::nullopt;
    uint32_t covered = 0;
    switch (terrain) {
    case 1: covered = 0xf; break;
    case 6: covered = 4; break;
    case 7: covered = 2; break;
    case 8: covered = 8; break;
    case 9: covered = 1; break;
    default: break;
    }
    if ((*t.spells)[size_t(spell)].school & covered) return 3;
    return std::nullopt;  // m_skillLevel of the null hero
}

std::optional<int32_t> SpellCost(const game::HeroState& h, int32_t spell, const int32_t* opponentTypes, int32_t terrain,
                                 const game::HeroTables& t) {
    if (spell == 57) return 0;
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
    map::Boat b;  // type_obscuring_object::type_obscuring_object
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
