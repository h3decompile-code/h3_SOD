#pragma once
// SoD_SP's order of moves for its panel beside the battle (BattleQueuePanel, BattleQueueText): SoD_SP.dll 1.19.3
// 0x100161a0 (image base 0x10000000), which runs
//  - 0x10015e50: the moves of this round and of the next ones, up to 84;
//  - 0x10016db0: their order (comparison 0x10016d30, then the sides take turns among equal stacks);
//  - 0x10015b10: the first twelve that can act (a first aid tent only with a stack to heal);
// and a cell's text 0x10015990. Nothing here changes the battle. The panel itself: sodsp_panels.h.
#include <array>
#include <cstdint>
#include <string>

#include "h3/combat/battle.h"

namespace h3::ui {

// SoD_SP's Lang texts of the panel (Lang\eng.json, rus.json combat.battlequeue_*), set by the host (app.cpp).
struct SodSpQueueTexts {
    std::string top = "Top", middle = "Keep", bottom = "Bot";
};
SodSpQueueTexts& SodSpQueueText();

constexpr int32_t kQueueCells = 12, kQueueMoves = 84;
// One cell of the panel (0x14 bytes in the DLL with its two widgets).
struct QueueCell {
    combat::StackRef stack;  // null: an empty cell
    int32_t round = 0;       // from the current one
    int32_t player = 0;      // the side's player, 8 without one
    bool operator==(const QueueCell& o) const {
        return stack.side == o.stack.side && stack.index == o.stack.index && round == o.round && player == o.player;
    }
};
using QueueCells = std::array<QueueCell, kQueueCells>;

// The twelve next moves. The cells past the last one keep what they held, as in the DLL.
void SodSpQueue(const combat::Battle& b, QueueCells& cells);
// The text under a cell's picture: a tower's name, the count, or with BattleQueueText the stack's cell ("C7").
std::string SodSpQueueCellText(const combat::BattleStack& s, bool showCell);
// 0x10036da0: a number of at most four figures or so: 9999, "12.3k", "1.2M".
std::string SodSpShortNumber(int32_t v);

}  // namespace h3::ui
