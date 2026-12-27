#pragma once
// Block B1 part 2: SoD_SP's combat hint line (re/notes/hd_mod.md "Block B1 part 2"). Handlers of SoD_SP.dll 1.19.3
// (image base 0x10000000; ENG addresses of the hooked code):
//  - getEstimatedDamage LoHook 0x493053 -> 0x1000b270: the attack's damage range kept for the hint, doubled for a
//    stack that strikes twice (SodSpCaptureDamage);
//  - combatMessage(command)'s last call 0x492e4f -> 0x1000b5d0: the creatures the attack kills, the target's hit
//    points (ShowHitPoints), its place in the order of moves (ShowMoveSequence) and the cells (CombatCoordinates)
//    after the game's line (SodSpCombatHint). Single player and multiplayer alike;
//  - spellTargetMessage LoHook 0x5a8bf9 -> 0x1000bbe0 and the teleport's destination 0x5a8ad5 -> 0x1000c070: a
//    spell's damage, healing or raising (SodSpSpellHint, SodSpTeleportHint). Single player only.
// The kill, damage and healing estimates are the loaded pack's (no option). The texts carry H3.TextColor's {~colour}
// tags with the colours of Options::SodSp.
#include <array>
#include <cstdint>
#include <string>

#include "h3/combat/battle.h"

namespace h3::ui {

// SoD_SP's Lang texts of the hints (Lang\eng.json, rus.json), in the game's code page; the host sets the game's
// language (app.cpp), English by default.
struct SodSpHintTexts {
    std::string kill = "kills", damage = "damage", hpRestored = "hp restored", raises = "raises", hitPoints = "hp",
                killRange = " to ";
};
SodSpHintTexts& SodSpTexts();
// Whether the fonts draw H3.TextColor's "{~Name}text}" (block B6). Off: the hints use the game's own highlight
// "{text}" in its place, so that no colour name shows in the line. The HD stand turns it on (SoD_SP's exact text).
bool& SodSpColorTags();
// The opening of a text in the colour of a SoD_SP.ini [color] name: "{~Name}", or "{" without the drawing.
std::string SodSpColorTag(const std::string& color);

// The damage range the last getEstimatedDamage left for the next hint (0x10069a2c low, 0x10069a28 high).
struct SodSpDamageRange {
    int32_t low = 0, high = 0;
};
SodSpDamageRange& SodSpDamage();

// The handler 0x1000b270 over adjustDamage's results: `low` and `high` (which the game then prints) of an attacker
// that strikes twice doubled: high always, low only for a shot (the command 3 or 15). Nothing without the pack.
void SodSpCaptureDamage(const combat::Battle& b, const combat::BattleStack& attacker, int32_t& low, int32_t& high);

// FUN_1000b380: each stack's place in the order of moves (index side * 21 + slot), 1 the acting stack. The entry sorted
// first keeps 0. The order is the C runtime's qsort with an inconsistent comparison, so its steps are reproduced.
constexpr int32_t kSodSpMoveEntries = combat::kSides * combat::kStacksPerSide;
std::array<int32_t, kSodSpMoveEntries> SodSpMoveSequence(const combat::Battle& b);

// combatMessage(command)'s line as shown. Takes the damage range (back to 0). Without the pack: `text`.
std::string SodSpCombatHint(const std::string& text, const combat::Battle& b);
// spellTargetMessage's "cast <spell> (on <stack>)". A division by zero or no casting hero (SoD_SP reads null and
// crashes; ours a faerie dragon's spell on a side without a hero): the line unchanged.
std::string SodSpSpellHint(const std::string& text, const combat::Battle& b, int32_t spell, int32_t hex,
                           const combat::CombatContext& c);
// The teleport's destination line with the cell (CombatCoordinates).
std::string SodSpTeleportHint(const std::string& text, int32_t hex);

// CombatRMBTextbox (HiHook 0x476445, handler 0x1000a980): whether a right click on a stack shows the quick view that
// closes with the button (the game's). With the option, in single player, a stack of a side the local human does not
// play gets the window that stays open.
bool SodSpQuickView(const combat::Battle& b, combat::StackRef stack);

}  // namespace h3::ui
