#pragma once
// The hero's small skill, backpack and view helpers outside towns and map objects. Reference is the original English
// GOG exe (GOG addresses; the ENG HD ones in parentheses); ported from homm3-decomp's source (src/hero.cpp) and checked
// against the instructions and the diff test Diff_HeroSkills (tests/difftest/diff_hero_skills.cpp):
//  - hero::setSS 0x4e2210 (0x4e2480), hero::takeSS 0x4e2250 (0x4e24c0), hero::getNthSS 0x4e23a0 (0x4e2610);
//  - hero::getEquippedArtifacts 0x4d9070 (0x4d92e0), hero::getNumberInBackpack 0x4d90c0 (0x4d9330),
//    hero::getLastBackpackIndex 0x4dbd90 (0x4dc000), hero::rotateBackpackLeft 0x4dbdb0 (0x4dc020),
//    hero::rotateBackpackRight 0x4dbe10 (0x4dc080);
//  - hero::getHighestSchool 0x4e51c0 (0x4e5430), hero::getMobilityFrame 0x4e5330 (0x4e55a0), hero::getManaFrame
//    0x4e5380 (0x4e55f0), hero::visitedArena 0x4e53c0 (0x4e5630), hero::setVisitedArena 0x4e53e0 (0x4e5650);
//  - hero::getIdentifyLevel 0x4e5de0 (0x4e6050) with armyGroup::getCreatureTotal 0x44adc0, hero::isInIdentifyRange
//    0x4e5e10 (0x4e6080).
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/game/hero_state.h"

namespace h3::game {

// hero::takeSS GOG 0x4e2250 (skill, levels): a known skill (level > 0) loses `levels` (byte arithmetic; a result with
// the sign bit set becomes 0); at 0 the skills displayed after it move up one place (an unsigned byte comparison over
// all 28), its place becomes 0 and the count drops. Returns the old level minus the new one. skill: 0..27.
int TakeSecondarySkill(HeroState& h, int skill, int levels);

// hero::setSS GOG 0x4e2210 (skill, level): level 0 takes 3 levels (takeSS); an unknown skill (level 0) is learned
// (giveSS); else the level is stored as given (its low byte). skill: 0..27.
void SetSecondarySkill(HeroState& h, int skill, int level);

// hero::getNthSS GOG 0x4e23a0 (n): the first skill displayed at place n + 1 (the place read as an unsigned byte), else
// -1.
int32_t NthSecondarySkill(const HeroState& h, int n);

// hero::getEquippedArtifacts GOG 0x4d9070 (countWarMachines): the body slots 0..18 holding an artifact other than the
// spellbook (0) and the war machines 3..6. The original's condition also requires !countWarMachines: with it set the
// count is 0.
int32_t EquippedArtifactCount(const HeroState& h, bool countWarMachines);

// hero::getNumberInBackpack GOG 0x4d90c0 (countWarMachines): the backpack count byte, or the entries with an artifact
// other than the war machines 3..6.
int32_t BackpackArtifactCount(const HeroState& h, bool countWarMachines);

// hero::getLastBackpackIndex GOG 0x4dbd90: the last backpack entry with an artifact, or -1.
int32_t LastBackpackIndex(const HeroState& h);

// hero::rotateBackpackLeft / Right: the entries 0..last move one place right (the last goes to 0) or left (entry 0
// goes to the last); nothing for an empty backpack (Right: also for a single used entry at 0).
void RotateBackpackLeft(HeroState& h);
void RotateBackpackRight(HeroState& h);

// hero::getHighestSchool GOG 0x4e51c0 (mask): among the schools of the mask (air 1, fire 2, earth 8, water 4, checked
// in that order) the one of the highest skill level (air 15, fire 14, earth 17, water 16; a strictly higher signed
// level wins, starting from -1). No school passes (levels below 0): the mask itself (homm3-decomp's source leaves the
// local uninitialized; the asm's register holds the mask there). Always engaged.
std::optional<uint32_t> HighestSchool(const HeroState& h, uint32_t mask);

// hero::getMobilityFrame GOG 0x4e5330: 0 for no movement, movement / 100 below 2300, 23 below 2500, else 24 (25 from
// 2800).
int32_t MobilityFrame(const HeroState& h);

// hero::getManaFrame GOG 0x4e5380: (mana + 4) / 5 below 116 (truncated toward zero), 23 below 145, else 24 (25 from
// 170).
int32_t ManaFrame(const HeroState& h);

// hero::visitedArena(cell) / setVisitedArena(cell): bit `extraInfo` (the cell's dword, the shift count taken mod 32)
// of the dword at +0x73 (visitedObjects[7]).
bool VisitedArena(const HeroState& h, uint32_t extraInfo);
void SetVisitedArena(HeroState& h, uint32_t extraInfo);

// hero::getPrimarySkillTotal 0x4e5960: the four primary skills, each clamped as getPrimarySkill does (at most 99; at
// least 0 for attack and defense, 1 for power and knowledge), summed as a short.
int16_t PrimarySkillTotal(const HeroState& h);

// hero::giveResource(resource, amount) 0x4e3600 (0x4e3870): for a resource 0..6 the owner's amount (playerData +0x9c)
// grows by `amount` (wrapping), and a negative result becomes 0. Not modelled: the adventure screen's resource bar,
// redrawn when the owner is the current player. Mod option SoD_SP FixResourcesOverflow (h3/mod/options.h): the gain
// stops at 2^31 - 1 unless `multiplayer` (game::isMultiplayer). The visits call it through adv::GiveResource.
void GiveResource(std::array<int32_t, kResourceCount>& resources, int resource, int32_t amount, bool multiplayer = false);
void GiveResource(int32_t (&resources)[kResourceCount], int resource, int32_t amount, bool multiplayer = false);

// armyGroup::getCreatureTotal(type): the counts of the stacks of that type, summed.
int32_t CreatureTotal(const HeroState& h, int32_t type);

// armyGroup::add GOG 0x44ace0 (type, count, index) on an army's 7 types and counts: index -1 picks the slot holding
// that type, else the first empty one (-1); with no slot nothing changes (false). The slot gets the type, a negative
// count there starts from 0, and the count grows (wrapping).
bool ArmyGroupAdd(int32_t* types, int32_t* counts, int32_t type, int32_t count, int32_t index = -1);

// armyGroup::swap GOG 0x44ad60 (srcIndex, dest, destIndex): the types exchanged; the source's old count reaches the
// destination as a short (sign-extended; whole with SoD_SP's FixCreaturesOverflow), the destination's whole.
void ArmyGroupSwap(int32_t* srcTypes, int32_t* srcCounts, int32_t srcIndex, int32_t* destTypes, int32_t* destCounts,
                   int32_t destIndex);

// hero::getIdentifyLevel GOG 0x4e5de0: the hero's Visions level (+0x129); below 3 with any Rogues (143) in the army: 3.
int32_t IdentifyLevel(const HeroState& h);

// hero::isInIdentifyRange GOG 0x4e5e10 (point): the radius is Visions' (spell 2) effect at the identify level times the
// power (clamped to 1..99), at least 3; the point (x bits 0..9, y bits 16..25, z bits 26..29, each signed) is on the
// hero's level (the word at +4) and its squared distance to the hero (the 10-bit signed x and y) is below the radius
// squared. An identify level outside 0..3 reads past the effects as the original does (SpellEffectAt). nullopt: such a
// read landing on a heap pointer or past the exe data around the table.
std::optional<bool> InIdentifyRange(const HeroState& h, uint32_t point, const std::vector<SpellInfo>& spells);

}  // namespace h3::game
