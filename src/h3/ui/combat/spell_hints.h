#pragma once
// The hint line of a spell's target choice in a visible battle: what the cast would hit under the pointer, and why a
// cell is refused. Reference is the original English GOG exe; ported from homm3-decomp's src/spells.cpp, confirmed by
// Diff_CombatHuman_SpellHints:
//  - combatManager::getFailureReason GOG 0x5a2880, combatManager::spellTargetMessage GOG 0x5a8690;
//  - combatManager::showCreatureSpellError GOG 0x4922f0 (Diff_CombatHuman_CreatureSpellError).
// displayFailureReason GOG 0x5a2c60 shows getFailureReason's text in the combat log (TCombatWindow::combatMessage(text,
// 0, 0)); the target handlers that call both on a mouse move are human.cpp's (their hover is not wired to the
// window's hint line yet).
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "h3/combat/battle.h"

namespace h3::ui {

// The texts the hints read.
struct SpellHintTexts {
    std::function<const char*(int line)> general;                  // genrltxt.txt (g_generalText)
    std::function<const char*(int creature, int count)> armyName;  // getArmyName GOG 0x440100 (type 0..150, else "")
};

// combatManager::getFailureReason GOG 0x5a2880 (spell, msg, hex): for a spell aimed at a stack (flags 0x70) the
// stack on the hex — protected by Anti-Magic above the spell's level (171), a harmful spell on the caster's own side
// (172), a beneficial one on the enemy's (178), no chance with the current side's hero (the resurrection spells 180,
// the rest 181) —, else msg; Fire Wall and Force Field "no room" (182); any other spell msg. nullopt: a spell past
// the table, a text past formatString's 512 bytes.
std::optional<std::string> FailureReason(const combat::Battle& b, int32_t spell, const char* msg, int32_t hex,
                                         const SpellHintTexts& t, const combat::CombatContext& c);
// displayFailureReason GOG 0x5a2c60: the failure reason as the combat log's passing message.
std::optional<std::string> DisplayFailureReason(const combat::Battle& b, int32_t spell, const char* msg, int32_t hex,
                                                const SpellHintTexts& t, const combat::CombatContext& c);

// combatManager::spellTargetMessage GOG 0x5a8690 (spell, hex, first), the text it gives the combat log (nothing in a
// quick combat: the caller's test): Sacrifice's raised stack (549, findResurrectionTarget) and victim (550), Teleport's
// stack or, once the source is picked (g_teleportSourcePicked GOG 0x6a3cac), its destination (26), Remove Obstacle
// (551), the resurrection targets, the walls and the area spells without a target; else "cast <spell> on <stack>"
// (28) or "cast <spell>" (27). nullopt: a spell past the table, a hex past the cells, Sacrifice's target missing (a
// null read in the original), a text past g_text.
std::optional<std::string> SpellTargetMessage(const combat::Battle& b, int32_t spell, int32_t hex, bool first,
                                              bool teleportSourcePicked, const SpellHintTexts& t,
                                              const combat::CombatContext& c);

// combatManager::showCreatureSpellError GOG 0x4922f0 (buffer, currentArmy), the tail of combatMessage's hints: for the
// current archangel, pit lord or ogre mage over a valid hex, the hex's stack (or, on a free cell that is not blocked,
// the newest corpse of the acting side): on the acting side, an ogre mage's target not immobilized, a pit lord's
// immobilized (a corpse) - the caster without its spell (697/698 by its count), cursed ground (699), the anti-magic
// garrison (700), the Orb of Inhibition on either hero (701), then by caster: Bloodlust's immunity (181), the pit
// lord's living corpses only (702) or too few demons (703/704), the archangel's living only (705) or too weak
// (706/707) on a target that lost creatures. shown: the text in g_text (true returned); refused: a text past g_text,
// a corpse past the stacks, the resurrection size's division by zero.
struct CreatureSpellErrorResult {
    bool refused = false, shown = false;
    std::string text;
};
CreatureSpellErrorResult CreatureSpellError(const combat::Battle& b, combat::StackRef cur, const SpellHintTexts& t,
                                            const combat::CombatContext& c);

}  // namespace h3::ui
