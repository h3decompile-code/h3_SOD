#pragma once
// The luck and morale of an army group: the inputs of army::setLuck / setMorale (battle_stack.h). Reference is ENG
// SoD 3.2 HD (RUS in parentheses); every function is ported from the instructions of both builds (identical code):
//  - armyGroup::getLuck 0x44afa0 (0x44b830), armyGroup::getMorale 0x44ab30 (0x44b3c0), armyGroup::getAlignments
//    [H3API H3Army::NumberAlignments] 0x44a880 (0x44b110);
//  - hero luck/morale bonus [H3API H3Hero::GetLuckBonus 0x4e3930 (0x4e3610), GetMoraleBonus 0x4e3c20 (0x4e3900)],
//    town::hasBuilding [H3Town::IsBuildingBuilt] 0x4305a0 (0x4302a0), h3::Clamp 0x4e6800 (0x4e64e0).
// The game state they read (the owner's towns, the town of the battle) is an explicit LuckMoraleWorld.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/combat/battle_stack.h"

namespace h3::combat {

// armyGroup::getAlignments' town counts: towns[town + 1] for the towns -1 (neutral)..8.
constexpr int32_t kAlignmentTowns = 10;

// The town fields these functions read (H3Town, 0x168).
struct TownBuildings {
    uint8_t type = 0;                // +0x04
    uint32_t built[2] = {};          // +0x150 bitset<64>
    uint32_t built2[2] = {};         // +0x158 bitset<64>
};

// The building masks (bitset<64> per building, [0x66cd98] (0x66bdb8)); town::hasBuilding(b, second) tests built2 when
// `second`, else built.
constexpr int kBuildingMaskCount = 44;
struct BuildingMasks {
    uint32_t mask[kBuildingMaskCount][2] = {};
};
constexpr uint32_t kBuildingMasksEng = 0x66cd98, kBuildingMasksRus = 0x66bdb8;
bool LoadBuildingMasks(const res::ExeImage& exe, uint32_t va, BuildingMasks& out);

struct LuckMoraleWorld {
    std::vector<TownBuildings> towns;  // game +0x21614 (vector of H3Town)
    struct Player {                    // game +0x20ad0 + p * 0x168
        int8_t townsCount = 0;         // +0x3e
        int8_t towns[48] = {};         // +0x40: indexes into towns, -1 none
    };
    std::array<Player, 8> players{};
    const BuildingMasks* masks = nullptr;
    int32_t mapKind = 2;               // game +0x1f698 (getAlignments: Conflux elementals have no town on RoE maps)
    // QR1-T12a: a hacked owner 8..127's playerData, laid over the hero records past the players (map::OverlaidPlayer):
    // its byte at `off` (m_numTowns +0x3e, m_townIds +0x40..), nullopt where the bytes are unknown. Unset: refused.
    std::function<std::optional<int8_t>(int32_t player, uint32_t off)> overlaidByte;
};

// The owner's town count and its k-th town id as the original reads them (m_players[owner] unchecked): the players
// 0..7 from `players` (a hacked count reads the record's next fields: map::PlayerTownAt), the owners 8..127 through
// overlaidByte. nullopt: unknown memory.
std::optional<int8_t> OwnerTownCount(const LuckMoraleWorld& w, int32_t owner);
std::optional<int8_t> OwnerTownAt(const LuckMoraleWorld& w, int32_t owner, int k);

// town::hasBuilding(building, second) [H3Town::IsBuildingBuilt]: the building's mask against built2 when `second`, else
// built.
bool TownHasBuilding(const TownBuildings& t, int building, bool second, const BuildingMasks& m);
// armyGroup::hasSomeUndead (inlined in getMorale and getMoraleDescription): a slot's creature (not -1) is undead.
// nullopt: a creature past the table.
std::optional<bool> HasSomeUndead(const int32_t types[kHeroArmySlots], const CombatContext& c);

// H3Hero::GetLuckBonus(enemy, cursedGround, clamp): 0 on cursed ground or with the Hourglass of the Evil Hour (85)
// worn by either hero (both skipped with hero flag bit 22); the Luck skill table (the Luck specialty: x (1 + 0.05 *
// level), truncated), +3 (108), +1 each for 45, 46, 47, 48, +2 for an owned Rampart with building 26 built2, the
// hero's luck bonus, +500 with flag bit 22; clamped to -3..3. nullopt (not reproduced): an owner past the 8 players,
// a town entry -1 or past the towns (a null or wild read).
std::optional<int32_t> HeroLuckBonus(const game::HeroState& h, const game::HeroState* enemy, bool cursedGround,
                                     bool clamp, const CombatContext& c, const LuckMoraleWorld& w);
// H3Hero::GetMoraleBonus(enemy, cursedGround, clamp): 0 on cursed ground; the Leadership table (specialty as above),
// +3 (108), +1 each for 45, 49, 50, 51, +2 for an owned Castle with building 26 built2, the morale bonus, +500 with
// flag bit 23; clamped to -3..3. nullopt: as HeroLuckBonus.
std::optional<int32_t> HeroMoraleBonus(const game::HeroState& h, const game::HeroState* enemy, bool cursedGround,
                                       bool clamp, const CombatContext& c, const LuckMoraleWorld& w);

// armyGroup::getAlignments(towns): the number of different towns (-1 neutral .. 8) among the group's creatures
// (siege weapons not counted; Conflux elementals 112..115 neutral on RoE maps); towns[town + 1] counts them.
// nullopt: a creature town outside -1..8.
std::optional<int32_t> GroupAlignments(const int32_t types[kHeroArmySlots], int8_t towns[kAlignmentTowns],
                                       const CombatContext& c, int32_t mapKind);

// armyGroup::getLuck(hero, town, enemyHero, enemyGroup, cursedGround, clamp): 0 on cursed ground or with the
// Hourglass on either hero; the hero's luck bonus, -1 for devils (54, 55) in the enemy group, +2 in a Rampart with
// building 21 built2; clamped to -3..3.
std::optional<int32_t> GroupLuck(const game::HeroState* hero, const TownBuildings* town, const game::HeroState* enemy,
                                 const int32_t* enemyTypes, bool cursedGround, bool clamp, const CombatContext& c,
                                 const LuckMoraleWorld& w);
// armyGroup::getMorale(hero, town, enemyHero, enemyGroup, cursedGround, mixedAlignments, clamp): 0 on cursed ground;
// the hero's morale bonus + 2 - the number of alignments (with mixedAlignments the towns 0, 1, 2, 6, 7 count as one),
// -1 for undead in the group, +1 for angels (12, 13), -1 for bone/ghost dragons (68, 69) in the enemy group, +1 for
// building 5 in the town, +2 in a Castle with building 22 built2; clamped to -3..3.
std::optional<int32_t> GroupMorale(const int32_t types[kHeroArmySlots], const game::HeroState* hero,
                                   const TownBuildings* town, const game::HeroState* enemy, const int32_t* enemyTypes,
                                   bool cursedGround, bool mixedAlignments, bool clamp, const CombatContext& c,
                                   const LuckMoraleWorld& w);

}  // namespace h3::combat
