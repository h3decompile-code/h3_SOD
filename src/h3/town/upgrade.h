#pragma once
// Upgrading creatures: in a town (the creature's window opened from the town screen's strips) and at the Hill Fort.
// Reference is the original English GOG exe (GOG addresses, ENG HD in parentheses); ported from homm3-decomp's source
// (src/game.cpp, creaturetype.cpp, recruit.cpp, hillfortwindow.cpp, viewarmywindow.cpp), checked against the
// instructions and the diff test Diff_TownUpgrade (tests/difftest/diff_town_actions.cpp):
//  - isBaseCreature 0x47b120 (0x47aa50) and upgradedCreatureType 0x47b1a0 (0x47aad0) with Complete's RoE check
//    (game::isBaseCreature / game::upgradedCreatureType inlined: no elemental 112..115 upgrades on an RoE map);
//  - getUpgradeCost 0x54e750 (0x54eb50);
//  - game::viewArmy 0x4c6c50 (0x4c6910): the upgrade the creature's window offers (the town's upgraded dwelling, the
//    hero's creature specialty) and what its buttons do (dismiss, upgrade); the window greys the upgrade button out
//    when the current player cannot pay (TViewArmyWindow::TViewArmyWindow 0x5f3b50, not diff-tested: the widgets);
//    not ported: its hero::applyCreatureStatBonuses GOG 0x4e6120 (the stats the window shows: UI);
//  - THillFortWindow::recalculate 0x4e7eb0 (0x4e7f70), upgradeSlot 0x4e8500 (0x4e85c0) and the inlined upgradeAll
//    of hillFortWindowHandler 0x4e8850 (0x4e8910).
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/game/creatures.h"
#include "h3/game/game_ids.h"
#include "h3/game/heroes.h"
#include "h3/map/newmap.h"
#include "h3/town/recruit.h"

namespace h3::town {

// The creature record the original reads for type -1 (the static data before the creature table: town -1, level 0).
constexpr int32_t kNoCreatureTown = -1, kNoCreatureLevel = 0;

// isBaseCreature(type): the creature is its town's base creature of its level; game::isBaseCreature adds the RoE
// check (mapKind 0: not the elementals 112..115). upgradedCreatureType(type): the town's upgrade of a base creature,
// else -1 (RoE elementals -1). nullopt: a type past the table (other than -1) or a level outside 0..13.
// (isBaseCreature GOG 0x47b120, upgradedCreatureType GOG 0x47b1a0.)
// `past` (QR1-T9): a type past the table reads akCreatureTypeTraits' row there for its town and level
// (game::CreatureRowI32; such a type is never its town's dwelling creature, so never base); without it, nullopt.
std::optional<bool> IsBaseCreature(int32_t type, int32_t mapKind, const std::vector<game::CreatureInfo>& creatures,
                                   const game::HeroTables* past = nullptr);
std::optional<int32_t> UpgradedCreature(int32_t type, int32_t mapKind, const std::vector<game::CreatureInfo>& creatures);

// getUpgradeCost GOG 0x54e750 (creature, upgrade, amount): each resource the upgrade costs more than the creature,
// times amount. nullopt: a type outside the table.
std::optional<std::array<int32_t, game::kResourceCount>> UpgradeCost(int32_t creature, int32_t upgrade, int32_t amount,
                                                  const std::vector<game::CreatureInfo>& creatures);

// The upgrade game::viewArmy offers for the slot's creature: with a town whose type is the creature's (RoE elementals
// have none), the first dwelling 30..36 of that creature whose upgraded dwelling is built or included; then a hero
// with the creature upgrade specialty (type 6) of the creature, its alternative (+0x14) or their upgrades gives the
// specialty's result (+0x18). -1: none. nullopt: a creature outside the tables, or a hero id past the specialties
// and the `past` rows (the exe's rows 156..255 for a hacked hero id byte: g_heroSpecificAbilities[m_id] unchecked).
std::optional<int32_t> ViewArmyUpgrade(const ArmyRef& group, int32_t slot, const game::HeroState* hero,
                                       const game::TownState* town, int32_t mapKind,
                                       const std::vector<game::CreatureInfo>& creatures,
                                       const std::vector<game::HeroSpecialty>& specialties,
                                       const std::vector<game::HeroSpecialty>* past = nullptr);

// TViewArmyWindow's upgrade button: enabled unless the current player lacks a resource of the upgrade's cost.
std::optional<bool> CanPayUpgrade(const ArmyRef& group, int32_t slot, int32_t upgrade, const map::PlayerState& payer,
                                  const std::vector<game::CreatureInfo>& creatures);

// What game::viewArmy does after the window: dialogReturn 0x7803 (dismiss) empties the slot; 0x12c (upgrade) makes the
// payer pay getUpgradeCost and the slot the upgrade; anything else nothing. 0 or kNotReproduced (UpgradeCost's
// refusals).
constexpr int32_t kViewArmyUpgrade = 0x12c, kViewArmyDismiss = 0x7803;
int ViewArmyResult(ArmyRef group, int32_t slot, int32_t upgrade, int32_t dialogReturn, map::PlayerState& payer,
                   const std::vector<game::CreatureInfo>& creatures);

// The Hill Fort window (THillFortWindow): per slot of the current hero's army the type, count, level, the cost (base
// creatures: getUpgradeCost with the gold scaled by g_afUpgradeCostFactor 0x63eb4c (level 0 free), the last other
// resource it needs) and the state (0 nothing to upgrade, 1 affordable, 2 too expensive; an empty slot keeps the old
// one); the total and the upgrade-all state.
struct HillFortSlot {
    std::array<int32_t, game::kResourceCount> cost{};  // +0x20
    int32_t resourceIndex = -1;     // +0x3c
    int32_t type = -1;              // +0x40
    int32_t count = 0;              // +0x44
    int32_t level = 0;              // +0x48
    int32_t state = 0;              // +0x4c
};
struct HillFort {
    std::array<HillFortSlot, game::kArmySlotCount> slot{};  // +0x4c, 0x50 each
    std::array<int32_t, game::kResourceCount> totalCost{};  // +0x27c
    int32_t allState = 0;                // +0x298
};
extern const std::array<float, game::kDwellingLevelCount> kUpgradeCostFactor;  // per creature level

// THillFortWindow::recalculate for the hero and the payer (g_currentPlayer). 0 or kNotReproduced (a creature outside
// the tables; with `past`, a type past the table whose row or dwelling read is unknown - QR1-T9).
int HillFortRecalculate(HillFort& f, const game::HeroState& hero, const map::PlayerState& payer, int32_t mapKind,
                        const std::vector<game::CreatureInfo>& creatures, const game::HeroTables* past = nullptr);
// THillFortWindow::upgradeSlot(which): an affordable slot with a base creature becomes its upgrade in the hero's
// army and the payer pays its cost. upgradeAll (the handler's button): with the upgrade-all state affordable, every
// slot. Neither recalculates (the handler does afterwards). 0 or kNotReproduced.
int HillFortUpgradeSlot(HillFort& f, int32_t which, game::HeroState& hero, map::PlayerState& payer, int32_t mapKind,
                        const std::vector<game::CreatureInfo>& creatures);
int HillFortUpgradeAll(HillFort& f, game::HeroState& hero, map::PlayerState& payer, int32_t mapKind,
                       const std::vector<game::CreatureInfo>& creatures);

}  // namespace h3::town
