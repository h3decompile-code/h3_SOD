#pragma once
// The AI's appraisal of a hero's spells (type_spellvalue), shared by the combat AI (hasRangedAdvantage) and the
// adventure AI. Reference is the original English GOG exe (ENG HD and RUS addresses in parentheses); ported from
// homm3-decomp's source, confirmed by Diff_CombatAi_SpellValue:
//  - type_spellvalue: the constructor GOG 0x526d40 (ENG 0x527220, RUS 0x527070) with fillCreatureValueList,
//    getDamageSpellValue 0x5270e0 (0x5275c0, 0x527410), getMassDamageSpellValue 0x5271c0 (0x5276a0, 0x5274f0),
//    getEnchantmentValue 0x527290 (0x527770, 0x5275c0), getRawSpellValue 0x5273d0 (0x5278b0, 0x527700),
//    getBestSpellValue 0x5275b0 (0x527a90, 0x5278e0), getSummoningValue.
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/combat/battle_stack.h"
#include "h3/game/hero_state.h"

namespace h3::combat {

// The spell classes of the spell table's flags.
enum SpellValueClass : uint32_t {
    kSpellValueDamage = 0x8000,
    kSpellValueDamageOnce = 0x10000,
    kSpellValueMassDamage = 0x20000,
    kSpellValueEnchantment = 0x40000,
    kSpellValueSummoning = 0x80000,
    kSpellValueSpecial = 0x100000,
    kSpellValueAnyDamage = 0x38000,
    kSpellValueClassMask = 0x1f8000,
};
// Other bits of the spell table's flags the AI reads (H3API's names in parentheses).
enum SpellInfoFlag : uint32_t {
    kSpellBattle = 0x1,           // castable in combat (battlefieldSpell)
    kSpellTargetsStacks = 0x70,   // cast on stacks: singleTarget | singleShootingStack | expertMassVersion
    kSpellDamage = 0x200,         // a damage spell (damageSpell)
    kSpellCaliph = 0x800,         // one the master genie (caliph) casts (friendlyMass)
    kSpellDefensive = 0x4000,     // shields, protections, Anti-Magic, Magic Mirror, Stone Skin, Counterstrike
};

// type_creature_value (12 bytes): a slot of the hero's army.
struct CreatureValue {
    int32_t type = -1;
    int32_t value = 0;   // AI value * amount
    int16_t amount = 0;  // the slot's count as a short
};

// type_spellvalue (0x24 bytes).
struct SpellValue {
    const game::HeroState* hero = nullptr;  // +0x00
    int32_t stackValue = 0;                  // +0x04: the army's AI value
    int32_t power = 0;                       // +0x08: spell power (clamped 1..99)
    int32_t duration = 0;                    // +0x0c: power + the duration artifacts
    int32_t mana = 0;                        // +0x10: the maximum spell points
    std::vector<CreatureValue> list;         // +0x14: the army's slots, the most valuable first
    int32_t magicTerrain = -1;  // not in the object: the magic ground under the hero (hero::getSpecialTerrain, read by
                                // getSpellLevel(spell); -1 off the map)
};

// type_spellvalue::type_spellvalue GOG 0x526d40: nothing (all 0) without a spellbook or with the Orb of Inhibition; else the army's value, power,
// duration, maximum mana and the slots sorted by value (VC6's sort, greater first). nullopt: not reproduced.
std::optional<SpellValue> MakeSpellValue(const game::HeroState& hero, int32_t magicTerrain, const CombatContext& c);
// type_spellvalue::getRawSpellValue GOG 0x5273d0 (spell): by the spell's class (flags 0x1f8000), at the hero's expertise on the ground under it,
// when its cost (anywhere) fits the mana; 1 for no class.
std::optional<int32_t> RawSpellValue(const SpellValue& v, int32_t spell, const CombatContext& c);
// getBestSpellValue GOG 0x5275b0 (bits): the best raw value of the available spells of those classes (the Recanter's
// Cloak keeps to levels 1 and 2); 0 without power.
std::optional<int32_t> BestSpellValue(const SpellValue& v, uint32_t bits, const CombatContext& c);
// getSchoolValue(hero, skill) GOG 0x524d20 (ENG 0x525200): the best spell value of every class with the school skill one
// level up (from none: expert) less the value at its level (one type_spellvalue for both). magicTerrain: the magic
// ground under the hero (hero::getSpecialTerrain). nullopt: not reproduced.
std::optional<int32_t> SchoolValue(const game::HeroState& hero, int skill, int32_t magicTerrain, const CombatContext& c);

}  // namespace h3::combat
