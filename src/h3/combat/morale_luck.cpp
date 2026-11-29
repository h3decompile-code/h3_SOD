#include "h3/combat/morale_luck.h"

#include <cstring>

#include "h3/combat/battle.h"
#include "h3/map/player_record.h"

namespace h3::combat {

namespace {

bool Wears(const game::HeroState& h, int artifact, const CombatContext& c) {
    return game::WearsArtifact(h, artifact, *c.tables);
}

// town::hasBuilding(building, second) [H3Town::IsBuildingBuilt].
bool HasBuilding(const TownBuildings& t, int building, bool second, const BuildingMasks& m) {
    const uint32_t* bits = second ? t.built2 : t.built;
    return ((bits[0] & m.mask[building][0]) | (bits[1] & m.mask[building][1])) != 0;
}

int32_t Clamp3(int32_t v) { return v < -3 ? -3 : v > 3 ? 3 : v; }

// The skill table value with the skill's specialty: ftol((float(level) * 0.05f + 1) * float(value)). A save's hero id
// 156..255 reads the rows past the table (game::ExtendSpecialtiesPastTable); nullopt for an id outside them (a legacy
// crossover hero's int32 id: unknown memory).
std::optional<int32_t> SkillValue(const game::HeroState& h, const int32_t* table, int skill, const CombatContext& c) {
    const int8_t level = h.secSkill[skill];
    int32_t v = table[level + 128];
    if (level > 0) {
        if (h.id < 0 || size_t(h.id) >= c.tables->specialties->size()) return std::nullopt;
        const game::HeroSpecialty& spec = (*c.tables->specialties)[size_t(h.id)];
        if (spec.type == 0 && spec.bonusId == skill)
            v = Ftol((double(float(h.level)) * double(kLevelStep) + double(kOneF)) * double(float(v)));
    }
    return v;
}

// The owner's towns: true (in `found`) when one of the given type has the building's built2 bit.
std::optional<bool> OwnerHasTown(const game::HeroState& h, uint8_t type, int building, const LuckMoraleWorld& w) {
    if (h.owner < 0) return false;
    if (h.owner >= 8) return std::nullopt;
    const LuckMoraleWorld::Player& p = w.players[size_t(h.owner)];
    for (int i = 0; i < p.townsCount; ++i) {
        // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
        const std::optional<int8_t> slot = map::PlayerTownAt(p.towns, h.owner, i);
        if (!slot) return std::nullopt;
        const int8_t idx = *slot;
        if (idx < 0 || size_t(idx) >= w.towns.size()) return std::nullopt;  // -1: a null town is read
        const TownBuildings& t = w.towns[size_t(idx)];
        if (HasBuilding(t, building, true, *w.masks) && t.type == type) return true;
    }
    return false;
}

bool Contains(const int32_t* types, int32_t a, int32_t b) {
    for (int i = 0; i < 7; ++i)
        if (types[i] == a) return true;
    for (int i = 0; i < 7; ++i)
        if (types[i] == b) return true;
    return false;
}

}  // namespace

bool TownHasBuilding(const TownBuildings& t, int building, bool second, const BuildingMasks& m) {
    return HasBuilding(t, building, second, m);
}

std::optional<bool> HasSomeUndead(const int32_t types[7], const CombatContext& c) {
    for (int i = 0; i < 7; ++i) {
        const int32_t t = types[i];
        if (t == -1) continue;
        const std::optional<CreatureStats> row = CreatureStatsAt(c, t);  // the exe's row past the table (UI round 22)
        if (!row) return std::nullopt;
        if (row->flags & (1u << 18)) return true;  // undead
    }
    return false;
}

bool LoadBuildingMasks(const res::ExeImage& exe, uint32_t va, BuildingMasks& out) {
    const uint8_t* p = exe.At(va, sizeof out.mask);
    if (!p) return false;
    std::memcpy(out.mask, p, sizeof out.mask);
    return true;
}

// H3Hero::GetLuckBonus 0x4e3930 (0x4e3610).
std::optional<int32_t> HeroLuckBonus(const game::HeroState& h, const game::HeroState* enemy, bool cursedGround,
                                     bool clamp, const CombatContext& c, const LuckMoraleWorld& w) {
    if (!(h.flags & 0x400000u)) {
        if (cursedGround) return 0;
        if (Wears(h, 0x55, c)) return 0;  // the Hourglass of the Evil Hour
        if (enemy && Wears(*enemy, 0x55, c)) return 0;
    }
    const std::optional<int32_t> skill = SkillValue(h, c.attack->luck, 9, c);
    if (!skill) return std::nullopt;
    int32_t v = *skill;
    if (Wears(h, 0x6c, c)) v += 3;
    if (Wears(h, 0x2d, c)) ++v;
    if (Wears(h, 0x2e, c)) ++v;
    if (Wears(h, 0x2f, c)) ++v;
    if (Wears(h, 0x30, c)) ++v;
    const std::optional<bool> town = OwnerHasTown(h, 1, 26, w);  // a Rampart with building 26
    if (!town) return std::nullopt;
    if (*town) v += 2;
    v += h.luckBonus;
    if (h.flags & 0x400000u) v += 500;
    return clamp ? Clamp3(v) : v;
}

// H3Hero::GetMoraleBonus 0x4e3c20 (0x4e3900).
std::optional<int32_t> HeroMoraleBonus(const game::HeroState& h, const game::HeroState* enemy, bool cursedGround,
                                       bool clamp, const CombatContext& c, const LuckMoraleWorld& w) {
    (void)enemy;  // not read
    if (cursedGround) return 0;
    const std::optional<int32_t> skill = SkillValue(h, c.attack->morale, 6, c);
    if (!skill) return std::nullopt;
    int32_t v = *skill;
    if (Wears(h, 0x6c, c)) v += 3;
    if (Wears(h, 0x2d, c)) ++v;
    if (Wears(h, 0x31, c)) ++v;
    if (Wears(h, 0x32, c)) ++v;
    if (Wears(h, 0x33, c)) ++v;
    const std::optional<bool> town = OwnerHasTown(h, 0, 26, w);  // a Castle with building 26
    if (!town) return std::nullopt;
    if (*town) v += 2;
    v += h.moraleBonus;
    if (h.flags & 0x800000u) v += 500;
    return clamp ? Clamp3(v) : v;
}

// armyGroup::getAlignments [H3Army::NumberAlignments] 0x44a880 (0x44b110).
std::optional<int32_t> GroupAlignments(const int32_t types[7], int8_t towns[10], const CombatContext& c,
                                       int32_t mapKind) {
    std::memset(towns, 0, 10);
    for (int i = 0; i < 7; ++i) {
        const int32_t t = types[i];
        if (t == -1) continue;
        const std::optional<CreatureStats> row = CreatureStatsAt(c, t);  // the exe's row past the table (UI round 22)
        if (!row) return std::nullopt;
        if (row->flags & kSiegeWeapon) continue;
        const int32_t town = (mapKind == 0 && t >= 0x70 && t <= 0x73) ? -1 : row->town;
        if (town < -1 || town > 8) return std::nullopt;
        ++towns[town + 1];
    }
    int32_t n = 0;
    for (int i = 0; i < 10; ++i)
        if (towns[i] != 0) ++n;
    return n;
}

// armyGroup::getLuck 0x44afa0 (0x44b830).
std::optional<int32_t> GroupLuck(const game::HeroState* hero, const TownBuildings* town, const game::HeroState* enemy,
                                 const int32_t* enemyTypes, bool cursedGround, bool clamp, const CombatContext& c,
                                 const LuckMoraleWorld& w) {
    if (cursedGround) return 0;
    if ((hero && Wears(*hero, 0x55, c)) || (enemy && Wears(*enemy, 0x55, c))) return 0;
    int32_t v = 0;
    if (hero) {
        const std::optional<int32_t> b = HeroLuckBonus(*hero, enemy, false, false, c, w);
        if (!b) return std::nullopt;
        v = *b;
    }
    if (enemyTypes && Contains(enemyTypes, 0x36, 0x37)) --v;  // devils
    if (town && town->type == 1 && HasBuilding(*town, 21, true, *w.masks)) v += 2;
    return clamp ? Clamp3(v) : v;
}

// armyGroup::getMorale 0x44ab30 (0x44b3c0).
std::optional<int32_t> GroupMorale(const int32_t types[7], const game::HeroState* hero, const TownBuildings* town,
                                   const game::HeroState* enemy, const int32_t* enemyTypes, bool cursedGround,
                                   bool mixedAlignments, bool clamp, const CombatContext& c, const LuckMoraleWorld& w) {
    if (cursedGround) return 0;
    int32_t v = 0;
    if (hero) {
        const std::optional<int32_t> b = HeroMoraleBonus(*hero, enemy, false, false, c, w);
        if (!b) return std::nullopt;
        v = *b;
    }
    int8_t towns[10];
    std::optional<int32_t> n = GroupAlignments(types, towns, c, w.mapKind);
    if (!n) return std::nullopt;
    if (mixedAlignments) {
        // A function-local bitset<9> of the towns 0, 1, 2, 6, 7: those present count as one alignment.
        constexpr uint32_t kOneAlignment = (1u << 0) | (1u << 1) | (1u << 2) | (1u << 6) | (1u << 7);
        int32_t k = 0;
        for (int t = 0; t < 9; ++t)
            if (towns[t + 1] != 0 && (kOneAlignment & (1u << t))) ++k;
        if (k > 1) *n += 1 - k;
    }
    v += 2 - *n;
    const std::optional<bool> undead = HasSomeUndead(types, c);
    if (!undead) return std::nullopt;
    if (*undead) --v;
    if (Contains(types, 0x0c, 0x0d)) ++v;  // angels
    if (enemyTypes && Contains(enemyTypes, 0x44, 0x45)) --v;  // bone and ghost dragons
    if (town) {
        if (HasBuilding(*town, 5, false, *w.masks)) ++v;
        if (town->type == 0 && HasBuilding(*town, 22, true, *w.masks)) v += 2;
    }
    return clamp ? Clamp3(v) : v;
}

}  // namespace h3::combat
