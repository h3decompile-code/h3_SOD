#pragma once
// combatManager::castSpell GOG 0x59fe30 (ENG HD 0x5a0140, RUS 0x5a0280) in a hidden (quick combat) battle, ported from
// homm3-decomp's source and confirmed by Diff_CombatAttack_CastSpell on the original GOG exe. Part 1: the caster's
// prologue (a hero's mastery, mana, power and duration bonus; a creature's level and power; magic plains), the target,
// Magic Mirror's redirection, the resistance check, the single-target spells (the damage of Magic Arrow, Ice Bolt,
// Lightning Bolt, Titan's bolt and Implosion; the influence spells, Stone, Bloodlust, Poison, Bind, Age, Dispel,
// Dispel helpful, the acid breath) and the tail (the stacks' flags, the heroes' frames, the familiars' mana).
// Part 2: Eagle Eye, setMassSpellInfluence with showMassSpell, mass Dispel and Cure, single Cure.
// Part 3: the area spells, Chain Lightning, Death Ripple, Destroy Undead, Armageddon, Berserk.
// Part 4: Disrupting Ray, Teleport, Remove Obstacle (not the fizzling ones).
// Part 5: the expertise rules of spellCastWorkChance, addArmy, the elementals, Clone.
// Part 6: the resurrection targets, Resurrection, Animate Dead, Sacrifice.
// Part 7: Earthquake, Quicksand, Land Mine, Force Field, Fire Wall (placeObstacle).
// Not yet: the fizzling Remove Obstacle; spells outside the combat list
// spells — they return nullopt.
// UI-only parts not ported (skipped in a hidden battle): the cast animation, sounds, messages, spell effects.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/combat/battle.h"
#include "h3/core/random.h"
#include "h3/game/hero_state.h"

namespace h3::combat {

// castSpell's isMonsterSpell argument.
enum class Caster : int32_t { Hero = 0, Creature = 1, Artifact = 2 };

// SoD_SP's flag 0x10066680: castSpell runs for a quick spell, which goes to the order's end without initiateSpell. Its
// castSpell hook then rolls the target's Magic Mirror itself (AiMagicMirror in cast_spell.cpp).
bool& SodSpQuickCasting();

// combatManager::canCastSpells GOG 0x41f890 (side, heroSpell): a creature spell not on cursed ground (2); no anti-magic
// garrison; a hero spell needs the side's hero with a spellbook (artifact 0); no Orb of Inhibition (126) on either
// hero.
bool CanCastSpells(const Battle& b, int32_t side, bool heroSpell, const CombatContext& c);
// hero::getEagleEyeChance GOG 0x4e4420: the skill's factor (0, 0.4, 0.5, 0.6); with the skill, the Eagle Eye specialty
// (level * 0.05 + 1) times, the Bird of Perception (63) +0.05, the Stoic Watchman (64) +0.1, the Emblem of Cognizance
// (65) +0.15; at most 1. Any skill level reads the exe's window. nullopt: no combat constants, a hero id past the
// specialty table.
std::optional<float> EagleEyeChance(const game::HeroState& h, const CombatContext& c);
// hero::getSpellDurationBonus GOG 0x4e4db0: Collar (76) +1, Ring (77) +2, Cape of Conjuring (78) +3, Ring of the Magi (139) +50.
int32_t SpellDurationBonus(const game::HeroState& h, const CombatContext& c);

// combatManager::addArmy GOG 0x47a100 (side, type, count, hex, attributes, fizzle), hidden: the first slot of the side
// with no creature (-1) or holding a summoned stack that left the field empty (replaced: the count of stacks stays);
// none, or a stack on the hex: null. army::init with the side's hero (the cells, the aura, the retaliations; the aura
// links cleared first as army::initClean GOG 0x43d5c0 does), then the attributes; army::loadResources GOG 0x43d9f0 (the
// sprites) is left out: hidden. nullopt: not reproduced (a hex outside the cells, an InitStack refusal).
std::optional<StackRef> AddArmy(Battle& b, int32_t side, int32_t type, int32_t count, int32_t hex, uint32_t attributes,
                                const game::HeroState* hero, const CombatContext& c, bool fizzle = false);

// combatManager::markAreaEffect GOG 0x5a4170 (hex, radius, includeCenter, hexes): the cells within the radius of the
// hex (hexToPoint, getDistance and pointToHex in skewed hex coordinates; the centre unless excluded), by x then y.
// nullopt: a radius whose loop bounds overflow (undefined in the original).
std::optional<std::vector<int32_t>> AreaHexes(int32_t hex, int32_t radius, bool includeCenter);
// combatManager::markAreaEffect GOG 0x5a46f0 (hex, radius, includeCenter, targets): the cells within the radius of the hex (in
// skewed hex coordinates; the centre unless excluded), then clearEffects and, from the last cell back, every distinct
// stack on them that has not left the field, marked (+0x547c). nullopt: a stack pointer outside the arrays.
std::optional<std::vector<StackRef>> MarkAreaTargets(Battle& b, int32_t hex, int32_t radius, bool includeCenter);

// combatManager::markAreaEffect GOG 0x5a4920 (spell, hex, mastery, targets): the area of Frost Ring (no centre), Fireball, Meteor
// Shower (radius 1), Inferno (2) or Berserk (0, 0, 1, 2 by mastery; past expert the exe data after the table).
std::optional<std::vector<StackRef>> MarkSpellArea(Battle& b, int32_t spell, int32_t hex, int32_t mastery,
                                                   const CombatContext& c);
// combatManager::getNextChainLightningTarget GOG 0x5a61f0 (last, roll): the nearest stack not marked (+0x547c; by the truncated
// distance of the centres, the first on a tie) that Chain Lightning works on, judged by the side opposite to it —
// with rng a roll, without it a positive chance. Its hex, -1 for none.
std::optional<int32_t> NextChainLightningTarget(const Battle& b, const BattleStack& last, const CombatContext& c,
                                                Random* rng);

// combatManager::findResurrectionTarget GOG 0x5a3cc0 (spell, side, hex, creatureSpell) (the header selector): Animate
// Dead's undead target, else the resurrection target — the side's living stack on the hex below its starting count, or
// a corpse on the cell. Null: none. nullopt: a read outside the arrays.
std::optional<StackRef> ResurrectionTarget(const Battle& b, int32_t spell, int32_t side, int32_t hex,
                                           int32_t creatureSpell, const CombatContext& c);

// combatManager::findSpellTarget GOG 0x5a3950 (spell, side, hex, first, creatureSpell): Sacrifice's first target and
// Resurrection look for a resurrection target, Animate Dead for an undead one (FindAnimateDeadTarget's), the
// rest take the stack on the hex. Null for a hex outside the field.
std::optional<StackRef> FindSpellTarget(const Battle& b, int32_t spell, int32_t side, int32_t hex, bool first,
                                        int32_t creatureSpell, const CombatContext& c);
// combatManager::validSpellTarget GOG 0x5a39c0 (spell, mastery, hex, side, first, creatureSpell): a hex on the field;
// the spells aimed at a stack (flags 0x20070) need findSpellTarget's stack with a positive validSpellTargetArmy chance;
// Remove Obstacle (flag 0x100) an obstacle cell (below advanced not a magic one, advanced a fire wall too, expert any,
// any other mastery none); Fire Wall and Force Field their cells free (on the field, off the edge columns, no obstacle
// bits 0..5, no stack); the rest any hex. nullopt: a read outside the arrays or a refused chance rule.
std::optional<bool> ValidSpellTarget(const Battle& b, int32_t spell, int32_t mastery, int32_t hex, int32_t side,
                                     bool first, int32_t creatureSpell, const CombatContext& c);
// combatManager::getSpellWallHex(hex, row, side): a wall spell's cell of the given row (0 the hex, 1 the row above
// shifted towards the enemy, 2 two rows above).
int32_t SpellWallHexOf(int32_t hex, int32_t row, int32_t side);
// combatManager::hasValidSpellTarget GOG 0x5a40d0 (spell, mastery, side, first, creatureSpell): any hex off the edge
// columns that validSpellTarget accepts (Chain Lightning skips the caster's own stacks).
std::optional<bool> HasValidSpellTarget(const Battle& b, int32_t spell, int32_t mastery, int32_t side, bool first,
                                        int32_t creatureSpell, const CombatContext& c);

// getElementalType GOG 0x5a9360 (spell): the elemental a Summon spell raises (fire 0x72, earth 0x71, water 0x73, air
// 0x70), -1 for any other spell.
int32_t ElementalType(int32_t spell);

// combatManager::placeObstacle(obstacle, id, hex, attributes): the cells of obstacle id's shape (an odd anchor row
// shifts the cells of even rows left) get the attributes and the index, the anchor bit 0 and the index. false: a cell
// outside the squares.
bool PlaceObstacle(Battle& b, int32_t id, int32_t hex, uint8_t attributes);
// A new obstacle at the end of the vector (its DEF loaded), placed at hex with PlaceObstacle.
bool AddObstacle(Battle& b, const std::vector<int8_t>& shape, uint8_t anchor, int32_t side, uint8_t visible,
                 int32_t damage, int32_t duration, int32_t dispelEffect, int32_t hex, uint8_t attributes,
                 int16_t shapeId = -1);

// castSpell(spell, hex, caster, secondHex, level, power) by the current side (+0x132c0). heroes: the two heroes as
// mutable records (the caster pays mana, an opponent with familiars gains a fifth of it). nullopt: not reproduced (a
// visible battle, a spell or path not ported yet, a hero that cannot cast — the original shows a dialog —, an index
// outside the arrays); the state is then partial.
// combatManager::showSpellMessage GOG 0x5a8950 (a visible battle's log line of a cast; army::resetRound's poison too).
// false: a read the original does on a null hero or stack.
bool ShowSpellMessageOf(Battle& b, Caster caster, int32_t spell, StackRef target, const CombatContext& c);
// combatManager::showMassSpell GOG 0x5a67c0 (b.massSpellTarget marks the stacks): the frames in a visible battle, the
// deaths of marked stacks without creatures, the vanish and the rebirth (the tests). false: not reproduced.
bool ShowMassSpellOf(Battle& b, int32_t effect, bool wince, std::array<game::HeroState*, kSides> heroes,
                     const CombatContext& c, Random& rng);

std::optional<bool> CastSpell(Battle& b, int32_t spell, int32_t hex, Caster caster, int32_t secondHex, int32_t level,
                              int32_t power, std::array<game::HeroState*, kSides> heroes, const CombatContext& c,
                              Random& rng);

// HD+'s canFit for a clone (HiHook 0x5a70c1, 0x0109d630): the cells of the cloned stack itself, and in front of a
// double-wide one (its second half would lie on the stack), are not free.
bool HdPlusOwnCells(const Battle& b, const BattleStack& s, int32_t hex);
// HD.TE's HiHooks on castSpell (the elementals), mirrorImage and demonicResurrection: a visible battle's sounds are all
// stopped (soundManager::stopAllSamples(0), the music goes on) before the spell begins.
void StopSoundsBefore(Battle& b);

}  // namespace h3::combat
