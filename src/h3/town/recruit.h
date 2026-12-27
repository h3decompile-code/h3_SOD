#pragma once
// Recruiting creatures: the recruit dialog (recruitUnit) as the human player drives it in a town's dwelling (and the
// same dialog over a hero's army). Reference is the original English GOG exe (GOG addresses, ENG HD in parentheses);
// ported from homm3-decomp's source (src/recruit.cpp, armygrp.cpp, town.cpp), checked against the instructions and
// the diff test Diff_TownRecruit (tests/difftest/diff_town_actions.cpp):
//  - recruitUnit::recruitUnit(town*, dwelling, inTownMainScreen) 0x551560 (0x551960) with the inlined updateCost and
//    town::getArmy 0x5c1460 (0x5c1860);
//  - recruitUnit::update 0x5503a0 (0x5507a0) (what it computes; the widgets are the screen's);
//  - recruitUnit::main 0x550940 (0x550d40): selecting one of the four creatures, the maximum button, accepting (war
//    machines as artifacts, armyGroup::canJoin 0x44ac50 (0x44a920) and armyGroup::add 0x44ace0 (0x44a9b0), the
//    payment from g_currentPlayer, the dwelling's stock), cancelling; recruitSliderCallback 0x54e800 (the slider);
//  - the Portal of Summoning: townManager::doPortalOfSummoning 0x5d2950 (0x5d2d50) with town::setSummoningGenerator
//    (h3/adv/new_week.h) and recruitUnit::recruitUnit(armyGroup*, isGarrison, 4 creatures and stocks) 0x551350
//    (ENG 0x551750).
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/game/creatures.h"
#include "h3/game/hero_state.h"
#include "h3/map/newmap.h"
#include "h3/map/newmap_tail.h"

namespace h3::town {

// armyGroup: seven creature types, then seven counts.
struct ArmyRef {
    int32_t* types = nullptr;
    int32_t* counts = nullptr;
};

// The dialog's state (recruitUnit, the fields past baseManager). Pointers point into the game (the dwelling's stock,
// the army); hero is the hero's index (thisHero) or -1.
struct RecruitUnit {
    int32_t source = 0;                 // +0x48: 0x62 a town's dwelling (RECRUIT_SOURCE_TOWN), -1 the other dialogs
    uint8_t viewOnly = 0;               // +0x4c: a town owned by another than the local player
    int32_t monsterType = -1;           // +0x50
    int16_t* numAvail = nullptr;        // +0x54
    int32_t selected = 0;               // +0x58
    std::array<int32_t, 4> monTypes{};  // +0x5c
    std::array<int16_t*, 4> available{};  // +0x6c
    int32_t hero = -1;                  // +0x7c
    int32_t goldPerTroop = 0;           // +0x84
    int32_t altResource = -1;           // +0x88
    int32_t resourcesPerTroop = 0;      // +0x8c
    int32_t inTownMainScreen = 0;       // +0x90
    ArmyRef army;                       // +0x98
    uint8_t armyIsTownGarrison = 0;     // +0x9c
    int32_t maxAvail = 0;               // +0xac
    int32_t totalGold = 0;              // +0xb0
    int32_t totalResources = 0;         // +0xb4
    int32_t numberToBuy = 0;            // +0xb8
};

// What the dialog reads besides the game.
struct RecruitWorld {
    map::NewMapGame* game = nullptr;
    const std::vector<game::CreatureInfo>* creatures = nullptr;  // cost, attributes (the war machines)
    int32_t localPlayer = 0;      // g_netLocalGamePos (viewOnly)
    int32_t currentPlayer = 0;    // g_currentPlayer: whose resources pay
    int32_t watchPlayer = -1;     // g_curWatchPlayer (HD+: whose resources the window counts with); -1: currentPlayer
    map::OwnedArtifactContext* artifacts = nullptr;  // hero::giveArtifact of the war machines
    Random* rng = nullptr;        // setSummoningGenerator (the portal)
    // A creature type past the table: the original reads akCreatureTypeTraits[type] unchecked (the cost, the
    // attributes); game::CreatureRowAt gives the exe's bytes there. Unset (or unknown memory): refused.
    const game::HeroTables* tables = nullptr;
};

// armyGroup::canJoin(type): a slot of the type or an empty one (type -1). armyGroup::getNumArmies: the slots with a
// type other than -1.
bool CanJoin(const ArmyRef& a, int32_t type);
int32_t NumArmies(const ArmyRef& a);
// town::getArmy GOG 0x5c1460: the garrison hero's army, else the town's garrison. nullopt: a garrison hero past the
// heroes.
std::optional<ArmyRef> TownArmy(map::NewMapGame& g, game::TownState& t);

// recruitUnit::recruitUnit(town, dwelling, inTownMainScreen): the dwelling's creature (kTownCreatures) and stock
// (recruits[dwelling]); an upgraded dwelling (7..13) offers the base creature second from the same stock; the cost
// (updateCost: gold, and the first other resource with a cost). nullopt: a town index or type outside the tables, a
// dwelling outside 0..13, TownArmy's refusals, a creature past the table.
std::optional<RecruitUnit> TownRecruit(const RecruitWorld& w, int32_t town, int32_t dwelling, int32_t inTownMainScreen);

// doPortalOfSummoning: a town without a portal creature rolls one (setSummoningGenerator over the map's dwellings);
// none: nullopt with `none` set (the message). Else recruitUnit(town::getArmy, 1, the creature, &portalCount, the
// rest -1/NULL): source -1, the town's army, one creature. nullopt (none unset): not reproduced.
std::optional<RecruitUnit> PortalRecruit(const RecruitWorld& w, int32_t town, bool& none);
// HD+'s LoHook in doPortalOfSummoning (0x5d2ddc, 0x010999d0): the portal of another's town is only looked at. In the
// town's own screen only: the fort's window and the kingdom overview make their unit without it.
void HdPlusTownPortal(RecruitUnit& u, const RecruitWorld& w, int32_t town);

// recruitUnit(armyGroup*, isGarrison, 4 creatures and stocks) 0x551350 (0x551750) and recruitUnit(hero, 4 creatures
// and stocks) 0x551460 (0x551860): source -1 (RECRUIT_SOURCE_NONE), not view only, the first creature selected, the
// army (the hero constructor: none, the hero) and updateCost. nullopt: the first creature past the table.
std::optional<RecruitUnit> ArmyRecruit(const RecruitWorld& w, const ArmyRef& army, bool isGarrison, int32_t hero,
                                       const std::array<int32_t, 4>& types, const std::array<int16_t*, 4>& stocks);

// recruitUnit::update(newMonster, slot) — the numbers it computes: the cost of the current creature, the stock of the
// slot (slot -1: the selected one); a war machine's stock is 1 unless the hero has it; the most the current player can
// pay for (gold, and the other resource) up to the stock; numberToBuy at most that; the totals. 0 or kNotReproduced
// (a creature past the table whose row is unknown memory, a zero price (the original divides by it), a war machine without a hero).
int Update(RecruitUnit& u, const RecruitWorld& w, int32_t slot);

// The messages of recruitUnit::main the player sends. Select(slot): another creature (its numberToBuy 0, update);
// the selected one again opens the creature's window (nothing changes). Maximum: numberToBuy = maxAvail, update.
// Quantity (the slider): numberToBuy = n, update. 0 or kNotReproduced (Update's refusals).
int Select(RecruitUnit& u, const RecruitWorld& w, int32_t slot);
int Maximum(RecruitUnit& u, const RecruitWorld& w);
int Quantity(RecruitUnit& u, const RecruitWorld& w, int32_t n);

// recruitUnit::main's accept button: nothing to buy with one creature offered closes the dialog; a war machine (the
// hero's backpack plus numberToBuy must stay within 64, else a message) is given as numberToBuy artifacts (the
// ballista, first aid tent and ammo cart; a catapult gives nothing but is paid for); another creature joins the army
// if it can (armyGroup::add, even with 0 bought), else a message (the garrison is full / insufficient provisions)
// and nothing is paid; then the current player pays, the stock drops by numberToBuy (as a short) and numberToBuy is 0;
// a town's dialog or one with a single creature closes, another updates (update(true, selected)).
enum class AcceptResult { Closed, Refused, Stays };
// nullopt: not reproduced (a hero past the heroes, the war machine's giveArtifact or Update not reproduced).
std::optional<AcceptResult> Accept(RecruitUnit& u, const RecruitWorld& w);

}  // namespace h3::town
