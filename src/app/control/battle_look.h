#pragma once
// What a player can work out from a battle's screen (the look.battle* methods): the orders a stack has, the hexes it
// can attack from, the damage the hint shows, and the pixels a click needs. All of it runs on a copy of the battle and
// reads no random generator: what the dice will say is not known here. Portable; h3_unit tests it.
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "h3/combat/battle.h"
#include "h3/combat/combat_path.h"
#include "h3/combat/damage.h"

namespace app::control {

using PixelPoint = std::pair<int, int>;

// A point of a hex on the 800x556 field that GridIndex gives the hex for, near its middle; nullopt: outside 0..186 or
// wholly under a hero or a tower.
std::optional<PixelPoint> HexPixel(int hex);

struct Range {
    int32_t low = 0, high = 0;
};
struct AttackFrom {
    int hex = -1;     // where the attacker's head stands
    int steps = 0;    // the way there (a jousting creature's bonus)
    Range damage;
    Range kills;
};
struct TargetOrder {
    int hex = -1;                     // the target's cell
    h3::combat::StackRef target;
    int command = 0;                  // CombatCommand: shoot, attack, first aid, ...
    Range damage, kills;              // of a shot, or of the first attack cell
    Range retaliation;                // the answer's damage to the attacker (0: none)
    std::vector<AttackFrom> from;     // attack only
};
struct StackOrders {
    bool ok = false;                  // false: the battle's state is not reproduced for this stack
    std::vector<int> moves;           // hexes a click sends the stack to
    std::vector<TargetOrder> targets;
};

// A copy of the battle in which the stack acts for a human player (its own side's hero, no auto combat).
h3::combat::Battle AsActing(const h3::combat::Battle& b, h3::combat::StackRef stack);
// Every order of a stack, whoever's turn it is.
StackOrders OrdersOf(const h3::combat::Battle& b, h3::combat::StackRef stack, const h3::combat::PathConstants& k,
                     const h3::combat::CombatContext& c);
// The command a click on the hex gives the acting stack; nullopt: not reproduced.
std::optional<int32_t> CommandAt(const h3::combat::Battle& b, int hex, const h3::combat::PathConstants& k,
                                 const h3::combat::CombatContext& c);
// The pixel of the target's hex whose attack angle sends the acting stack to `from`; nullopt: no angle does.
std::optional<PixelPoint> AttackPixel(const h3::combat::Battle& b, int hex, int from,
                                      const h3::combat::PathConstants& k, const h3::combat::CombatContext& c);
// The creatures a damage kills in the stack.
int32_t KillsOf(const h3::combat::BattleStack& s, int32_t damage);
// The hint's damage range of an attack; nullopt: not reproduced.
std::optional<Range> DamageRange(const h3::combat::BattleStack& s, const h3::combat::BattleStack& target, bool shooting,
                                 int32_t steps, const h3::combat::CombatContext& c);
// The field as 11 lines of 17 characters: '.' free, '#' an obstacle, a letter for a stack (A.. the attacker's side,
// a.. the defender's, by index), its tail the same letter.
std::vector<std::string> FieldMap(const h3::combat::Battle& b);
inline char StackLetter(h3::combat::StackRef r) { return char((r.side == 0 ? 'A' : 'a') + r.index); }

}  // namespace app::control
