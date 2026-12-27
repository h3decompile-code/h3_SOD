#pragma once
// The logic of SoD_SP's quick spells (QuickSpellPanel): ten slots with a spell and a target each, cast by the keys 1
// to 0. SoD_SP.dll 1.19.3, image base 0x10000000: the slots 0x10065900, the cast's checks 0x10009010, the target set
// with Shift 0x10008e40, the texts 0x100094a0 and 0x10009890, the cells shown for a slot 0x10007700. The state is
// mod::SodSpSession::quickSpells (kept in saves by save/sodsp_save.h). The panel: sodsp_panels.h.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "h3/combat/battle.h"

namespace h3::ui {

// SoD_SP's Lang texts of the quick spells, set by the host (app.cpp).
struct SodSpQuickTexts {
    std::string targetCreature = "Quick Spell target {\"%d\"} set to {\"%s\"} at {\"%c%d\"}.";
    std::string targetHex = "Quick Spell target {\"%d\"} set to {\"%c%d\"}.";
    std::string noSpell = "You do not have the {\"%s\"} spell.";
    std::string newCreature =
        "A creature has risen from the dead...\nWould you like to set it as Quick Spell target {\"%d\"}?";
    std::string setSpell = "Quick Spell {\"%d\"} set to {\"%s\"}.\nKeep Quick Spell {\"%d\"} target?";
    std::string listTitle = "Quick Spells List";
    std::string resetConfirmation = "Are you sure you want to reset Quick Spell {\"%d\"} target?";
};
SodSpQuickTexts& SodSpQuickText();

constexpr int32_t kQuickSlots = 10;
// A slot's digit on the keyboard: 1 to 9, then 0.
constexpr int32_t QuickDigit(int32_t slot) { return (slot + 1) % kQuickSlots; }

struct QuickSlot {
    int32_t spell = -1;       // -1: none
    int32_t hex = -1;         // the target's cell, -1: none
    combat::StackRef stack;   // the target stack, null: the cell itself
};
QuickSlot GetQuickSlot(int32_t slot);
void SetQuickSlot(int32_t slot, const QuickSlot& s);

// The spell under the pointer in the book, which a digit then puts into a slot (0x100658fc; -1: none).
int32_t& SodSpArmedSpell();
void SodSpArmSpell(int32_t spell, const std::vector<game::SpellInfo>& spells);
// The digit of a slot pressed in the book: the slot takes that spell. The question whether it keeps its target ("no":
// ForgetQuickTarget); nullopt: no spell under the pointer.
std::optional<std::string> SodSpBookDigit(int32_t slot, const std::vector<game::SpellInfo>& spells);
void ForgetQuickTarget(int32_t slot);

// The names the texts take from the game: a creature's (count 1: singular, 2: plural) and the word for no spell
// (objnames.txt's first line).
struct QuickNames {
    std::function<std::string(int32_t type, int32_t count)> creature;
    std::function<std::string(int32_t line)> general;  // genrltxt.txt
    std::string none;
};

// A spell a hero casts in a battle (0x10008e10; the low byte of the number counts).
bool QuickSpellAllowed(int32_t spell, const combat::CombatContext& c);

// What stops a slot's cast, in SoD_SP's order.
enum class QuickCheck {
    kSilent,         // nothing happens: no spell, the placement, the computer's side, a spell cast this round, no hero
    kGarrison,       // an anti-magic garrison
    kInhibition,     // the Orb of Inhibition
    kNoSpell,        // the hero does not know it
    kCursedGround,   // above the first level on cursed ground
    kRecanter,       // above the second level with the Recanter's Cloak
    kMana,           // cost and mana in the result
    kInitiate,       // no target needed or none kept: the game's own way (initiateSpell)
    kCast,           // at the slot's target at once
};
struct QuickResult {
    QuickCheck check = QuickCheck::kSilent;
    int32_t spell = -1, mastery = 0, hex = -1;
    int32_t cost = 0, mana = 0;
    int32_t wearer = -1;  // the side of the hero with the artifact
};
// The checks, and the slot's hex brought to where its stack stands now. nullopt: refused by the logic.
std::optional<QuickResult> CheckQuickSpell(const combat::Battle& b, int32_t slot, const combat::CombatContext& c);

// What the player reads when a slot's cast is stopped (kGarrison to kMana).
std::string QuickRefusal(const combat::Battle& b, const QuickResult& r, const combat::CombatContext& c,
                         const QuickNames& names);

// Shift and a digit (0x10008e40): the slot's target becomes the cell. The message, or nullopt: not a cell of the field.
std::optional<std::string> SetQuickTarget(const combat::Battle& b, int32_t slot, int32_t hex,
                                          const QuickNames& names);

// The hint of a slot: its digit, the spell and the target.
std::string QuickSlotHint(const combat::Battle& b, int32_t slot, const combat::CombatContext& c,
                          const QuickNames& names);
// Alt and a right click on the spell button: all ten.
std::string QuickSlotList(const combat::Battle& b, const combat::CombatContext& c, const QuickNames& names);

// The cells darkened while the pointer is on a slot, in the DLL's order (a cell may come twice; off the field: not
// drawn). nullopt: the field is not redrawn.
std::optional<std::vector<int32_t>> QuickSlotCells(const combat::Battle& b, int32_t slot,
                                                   const combat::CombatContext& c);

}  // namespace h3::ui
