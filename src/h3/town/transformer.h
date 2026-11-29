#pragma once
// The Necropolis' skeleton transformer (type_skeleton_window, opened by townManager::doSkeletonTransformer). Reference
// is the original English GOG exe (GOG addresses, ENG HD in parentheses); ported from homm3-decomp's source
// (src/sacrifice_window.cpp, townmgr.cpp), checked against the instructions and the diff test Diff_TownTransformer
// (tests/difftest/diff_town_actions.cpp), which runs the image's handlers on a fake window:
//  - townManager::doSkeletonTransformer 0x5d2f90 (0x5d3390): which army goes in;
//  - type_skeleton_window::creatureClick 0x566490 (0x566710), allCreatures 0x5669f0 (0x566ca0), exitClick 0x566b30
//    (0x566de0) with the inlined moveAllArmies, sacrifice 0x566c20 (0x566ed0) with g_deathCreature 0x6412fc
//    (0x64130c).
#include <array>
#include <cstdint>
#include <optional>

#include "h3/game/game_ids.h"
#include "h3/map/newmap.h"
#include "h3/town/recruit.h"

namespace h3::game {
struct HeroTables;
}

namespace h3::town {

// g_deathCreature: what each creature 0..144 becomes (the skeleton; the dragons and the hydras the bone dragon).
constexpr int kDeathCreatureRows = 145;  // creatures 0..144 (the table stops before the war machines' 145..)
extern const std::array<int32_t, kDeathCreatureRows> kDeathCreature;

// The window's state: the army brought in (m_armies[0]) and the transformer's own group (m_armies[1], empty at the
// start), the selected slot.
struct Transformer {
    ArmyRef army;
    std::array<int32_t, game::kArmySlotCount> types{-1, -1, -1, -1, -1, -1, -1};  // m_selectedCreatures (+0xb4)
    std::array<int32_t, game::kArmySlotCount> counts{};
    int32_t selectedGroup = -1, selectedIndex = -1;            // +0x6c, +0x70
    ArmyRef Side(int32_t side) { return side == 0 ? army : ArmyRef{types.data(), counts.data()}; }
};

// doSkeletonTransformer: the visitor's army, else the town's (town::getArmy); the town's when the selected strip is
// the garrison's (garrisonSelected). nullopt: TownArmy's refusals or a visitor past the heroes.
std::optional<ArmyRef> TransformerArmy(map::NewMapGame& g, game::TownState& t, bool garrisonSelected);

// creatureClick GOG 0x566490 (side, slot, rightClick): a right click or the selected slot again opens the creature's
// window (nothing changes); with nothing selected the slot is selected; else the selected stack joins the clicked one
// when they are the same creature (armyGroup::add at that slot, the selected slot dismissed) or the two exchange
// places, and the selection ends.
void TransformerClick(Transformer& t, int32_t side, int32_t slot, bool rightClick);
// allCreatures GOG 0x5669f0: every stack of the army into the transformer (moveAllArmies: the same slot when it is
// empty, else armyGroup::add's choice; the source slot dismissed even when nothing took it). exitClick: everything
// back.
void TransformerAll(Transformer& t);
void TransformerExit(Transformer& t);
// g_deathCreature[type] (GOG 0x6412fc, 145 entries) as the original reads it, unchecked: the table's entry for 0..144,
// else the exe's constant data at the address (HeroTables::exe, deathCreature; .rdata: e.g. 145..148, the war
// machines, read code addresses past 150). nullopt: unknown memory or no exe (refused).
std::optional<int32_t> DeathCreatureAt(const game::HeroTables* tables, int32_t type);
// sacrifice GOG 0x566c20: every stack of the transformer becomes its g_deathCreature (DeathCreatureAt). false: a type
// whose entry is not reproduced.
bool TransformerSacrifice(Transformer& t, const game::HeroTables* tables = nullptr);

}  // namespace h3::town
