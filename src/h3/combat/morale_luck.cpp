#include "h3/combat/morale_luck.h"
#include "h3/core/refusal.h"

#include <cstring>

#include "h3/combat/battle.h"
#include "h3/map/player_record.h"

namespace h3::combat {

namespace {

constexpr uint32_t kCreatureUndead = 1u << 18;  // creature flag: undead (spell_effects.h kUndead)
// Hero flags (HeroState::flags) the cheat codes set: luck / morale +500 (adv_cheat.cpp).
constexpr uint32_t kLuckCheat = 0x400000u, kMoraleCheat = 0x800000u;
constexpr int32_t kCheatBonus = 500;
constexpr int32_t kMoraleLuckLimit = 3;  // h3::Clamp: luck and morale stay in -3..3

// A cast rather than Raw(): a call here (Wears is inlined into its callers) could change MSVC's inlining.
bool Wears(const game::HeroState& h, ArtifactId artifact, const CombatContext& c) {
    return game::WearsArtifact(h, static_cast<int32_t>(artifact), *c.tables);
}

// town::hasBuilding(building, second) [H3Town::IsBuildingBuilt].
bool HasBuilding(const TownBuildings& t, int building, bool second, const BuildingMasks& m) {
    const uint32_t* bits = second ? t.built2 : t.built;
    return ((bits[0] & m.mask[building][0]) | (bits[1] & m.mask[building][1])) != 0;
}

int32_t Clamp3(int32_t v) {
    return v < -kMoraleLuckLimit ? -kMoraleLuckLimit : v > kMoraleLuckLimit ? kMoraleLuckLimit : v;
}

// The skill table value with the skill's specialty: ftol((float(level) * 0.05f + 1) * float(value)). A save's hero id
// 156..255 reads the rows past the table (game::ExtendSpecialtiesPastTable); nullopt for an id outside them (a legacy
// crossover hero's int32 id: unknown memory).
std::optional<int32_t> SkillValue(const game::HeroState& h, const int32_t* table, int skill, const CombatContext& c) {
    const int8_t level = h.secSkill[skill];
    int32_t v = table[level + kSignedByteBias];
    if (level > 0) {
        if (h.id < 0 || size_t(h.id) >= c.tables->specialties->size()) return H3_REFUSED;
        const game::HeroSpecialty& spec = (*c.tables->specialties)[size_t(h.id)];
        if (spec.type == Raw(SpecialtyType::Skill) && spec.bonusId == skill)
            v = Ftol((double(float(h.level)) * double(kLevelStep) + double(kOneF)) * double(float(v)));
    }
    return v;
}

// The owner's towns: true (in `found`) when one of the given type has the building's built2 bit.
std::optional<bool> OwnerHasTown(const game::HeroState& h, uint8_t type, int building, const LuckMoraleWorld& w) {
    if (h.owner < 0) return false;
    const std::optional<int8_t> count = OwnerTownCount(w, h.owner);
    if (!count) return H3_REFUSED;
    for (int i = 0; i < *count; ++i) {
        // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
        const std::optional<int8_t> slot = OwnerTownAt(w, h.owner, i);
        if (!slot) return H3_REFUSED;
        const int8_t idx = *slot;
        if (idx < 0 || size_t(idx) >= w.towns.size()) return H3_REFUSED;  // -1: a null town is read
        const TownBuildings& t = w.towns[size_t(idx)];
        if (HasBuilding(t, building, true, *w.masks) && t.type == type) return true;
    }
    return false;
}

bool Contains(const int32_t* types, int32_t a, int32_t b) {
    for (int i = 0; i < kHeroArmySlots; ++i)
        if (types[i] == a) return true;
    for (int i = 0; i < kHeroArmySlots; ++i)
        if (types[i] == b) return true;
    return false;
}

}  // namespace

std::optional<int8_t> OwnerTownCount(const LuckMoraleWorld& w, int32_t owner) {
    constexpr uint32_t kNumTowns = 0x3e;  // playerData::m_numTowns
    if (owner >= 0 && size_t(owner) < w.players.size()) return w.players[size_t(owner)].townsCount;
    if (owner < 0 || !w.overlaidByte) return std::nullopt;
    return w.overlaidByte(owner, kNumTowns);
}

std::optional<int8_t> OwnerTownAt(const LuckMoraleWorld& w, int32_t owner, int k) {
    constexpr uint32_t kTownIds = 0x40;  // playerData::m_townIds
    if (owner >= 0 && size_t(owner) < w.players.size()) return map::PlayerTownAt(w.players[size_t(owner)].towns, owner, k);
    if (owner < 0 || k < 0 || !w.overlaidByte) return std::nullopt;
    return w.overlaidByte(owner, kTownIds + uint32_t(k));
}

bool TownHasBuilding(const TownBuildings& t, int building, bool second, const BuildingMasks& m) {
    return HasBuilding(t, building, second, m);
}

std::optional<bool> HasSomeUndead(const int32_t types[kHeroArmySlots], const CombatContext& c) {
    for (int i = 0; i < kHeroArmySlots; ++i) {
        const int32_t t = types[i];
        if (t == -1) continue;
        const std::optional<CreatureStats> row = CreatureStatsAt(c, t);  // the exe's row past the table (UI round 22)
        if (!row) return H3_REFUSED;
        if (row->flags & kCreatureUndead) return true;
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
    if (!(h.flags & kLuckCheat)) {
        if (cursedGround) return 0;
        if (Wears(h, ArtifactId::HourglassOfTheEvilHour, c)) return 0;
        if (enemy && Wears(*enemy, ArtifactId::HourglassOfTheEvilHour, c)) return 0;
    }
    const std::optional<int32_t> skill = SkillValue(h, c.attack->luck, Raw(SecondarySkill::Luck), c);
    if (!skill) return H3_REFUSED;
    int32_t v = *skill;
    if (Wears(h, ArtifactId::PendantOfCourage, c)) v += 3;
    if (Wears(h, ArtifactId::StillEyeOfTheDragon, c)) ++v;
    if (Wears(h, ArtifactId::CloverOfFortune, c)) ++v;
    if (Wears(h, ArtifactId::CardsOfProphecy, c)) ++v;
    if (Wears(h, ArtifactId::LadybirdOfLuck, c)) ++v;
    const std::optional<bool> town = OwnerHasTown(h, uint8_t(Raw(TownType::Rampart)), Raw(BuildingId::Grail), w);
    if (!town) return H3_REFUSED;
    if (*town) v += 2;
    v += h.luckBonus;
    if (h.flags & kLuckCheat) v += kCheatBonus;
    // Inlined here: tLimit GOG 0x4e6750 (Clamp3: limit(-3, v, 3))
    return clamp ? Clamp3(v) : v;
}

// H3Hero::GetMoraleBonus 0x4e3c20 (0x4e3900).
std::optional<int32_t> HeroMoraleBonus(const game::HeroState& h, const game::HeroState* enemy, bool cursedGround,
                                       bool clamp, const CombatContext& c, const LuckMoraleWorld& w) {
    (void)enemy;  // not read
    if (cursedGround) return 0;
    const std::optional<int32_t> skill = SkillValue(h, c.attack->morale, Raw(SecondarySkill::Leadership), c);
    if (!skill) return H3_REFUSED;
    int32_t v = *skill;
    if (Wears(h, ArtifactId::PendantOfCourage, c)) v += 3;
    if (Wears(h, ArtifactId::StillEyeOfTheDragon, c)) ++v;
    if (Wears(h, ArtifactId::BadgeOfCourage, c)) ++v;
    if (Wears(h, ArtifactId::CrestOfValor, c)) ++v;
    if (Wears(h, ArtifactId::GlyphOfGallantry, c)) ++v;
    const std::optional<bool> town = OwnerHasTown(h, uint8_t(Raw(TownType::Castle)), Raw(BuildingId::Grail), w);
    if (!town) return H3_REFUSED;
    if (*town) v += 2;
    v += h.moraleBonus;
    if (h.flags & kMoraleCheat) v += kCheatBonus;
    return clamp ? Clamp3(v) : v;
}

// armyGroup::getAlignments [H3Army::NumberAlignments] 0x44a880 (0x44b110).
std::optional<int32_t> GroupAlignments(const int32_t types[kHeroArmySlots], int8_t towns[kAlignmentTowns],
                                       const CombatContext& c, int32_t mapKind) {
    std::memset(towns, 0, kAlignmentTowns);
    for (int i = 0; i < kHeroArmySlots; ++i) {
        const int32_t t = types[i];
        if (t == -1) continue;
        const std::optional<CreatureStats> row = CreatureStatsAt(c, t);  // the exe's row past the table (UI round 22)
        if (!row) return H3_REFUSED;
        if (row->flags & kSiegeWeapon) continue;
        const int32_t town = (mapKind == 0 && t >= Raw(CreatureId::AirElemental) &&
                              t <= Raw(CreatureId::WaterElemental))
                                 ? -1
                                 : row->town;
        if (town < Raw(TownType::Neutral) || town > Raw(TownType::Conflux)) return H3_REFUSED;
        ++towns[town + 1];
    }
    int32_t n = 0;
    for (int i = 0; i < kAlignmentTowns; ++i)
        if (towns[i] != 0) ++n;
    return n;
}

// armyGroup::getLuck 0x44afa0 (0x44b830).
std::optional<int32_t> GroupLuck(const game::HeroState* hero, const TownBuildings* town, const game::HeroState* enemy,
                                 const int32_t* enemyTypes, bool cursedGround, bool clamp, const CombatContext& c,
                                 const LuckMoraleWorld& w) {
    if (cursedGround) return 0;
    if ((hero && Wears(*hero, ArtifactId::HourglassOfTheEvilHour, c)) ||
        (enemy && Wears(*enemy, ArtifactId::HourglassOfTheEvilHour, c)))
        return 0;
    int32_t v = 0;
    if (hero) {
        const std::optional<int32_t> b = HeroLuckBonus(*hero, enemy, false, false, c, w);
        if (!b) return H3_REFUSED;
        v = *b;
    }
    if (enemyTypes && Contains(enemyTypes, Raw(CreatureId::Devil), Raw(CreatureId::ArchDevil))) --v;
    if (town && town->type == Raw(TownType::Rampart) &&
        HasBuilding(*town, Raw(BuildingId::RampartFountainOfFortune), true, *w.masks))
        v += 2;
    return clamp ? Clamp3(v) : v;
}

// armyGroup::getMorale 0x44ab30 (0x44b3c0).
std::optional<int32_t> GroupMorale(const int32_t types[kHeroArmySlots], const game::HeroState* hero,
                                   const TownBuildings* town, const game::HeroState* enemy, const int32_t* enemyTypes,
                                   bool cursedGround, bool mixedAlignments, bool clamp, const CombatContext& c,
                                   const LuckMoraleWorld& w) {
    if (cursedGround) return 0;
    int32_t v = 0;
    if (hero) {
        const std::optional<int32_t> b = HeroMoraleBonus(*hero, enemy, false, false, c, w);
        if (!b) return H3_REFUSED;
        v = *b;
    }
    int8_t towns[kAlignmentTowns];
    std::optional<int32_t> n = GroupAlignments(types, towns, c, w.mapKind);
    if (!n) return H3_REFUSED;
    if (mixedAlignments) {
        // A function-local bitset<9> of the towns 0, 1, 2, 6, 7: those present count as one alignment.
        constexpr uint32_t kOneAlignment = (1u << Raw(TownType::Castle)) | (1u << Raw(TownType::Rampart)) |
                                           (1u << Raw(TownType::Tower)) | (1u << Raw(TownType::Stronghold)) |
                                           (1u << Raw(TownType::Fortress));
        int32_t k = 0;
        for (int t = 0; t < kAlignmentTowns - 1; ++t)
            if (towns[t + 1] != 0 && (kOneAlignment & (1u << t))) ++k;
        if (k > 1) *n += 1 - k;
    }
    v += 2 - *n;
    const std::optional<bool> undead = HasSomeUndead(types, c);
    if (!undead) return H3_REFUSED;
    if (*undead) --v;
    // Constants, not Raw() calls in the expressions: those calls change MSVC's inlining of this function.
    constexpr int32_t kAngel = Raw(CreatureId::Angel), kArchangel = Raw(CreatureId::Archangel);
    constexpr int32_t kTavern = Raw(BuildingId::Tavern);
    if (Contains(types, kAngel, kArchangel)) ++v;
    if (enemyTypes && Contains(enemyTypes, Raw(CreatureId::BoneDragon), Raw(CreatureId::GhostDragon))) --v;
    if (town) {
        if (HasBuilding(*town, kTavern, false, *w.masks)) ++v;
        if (town->type == Raw(TownType::Castle) &&
            HasBuilding(*town, Raw(BuildingId::CastleBrotherhoodOfTheSword), true, *w.masks))
            v += 2;
    }
    return clamp ? Clamp3(v) : v;
}

}  // namespace h3::combat
