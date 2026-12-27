// SP-07: advManager::townGate GOG 0x41d360 reads movementCost[level] with no range check (GOG 0x41d3d5,
// [ebp + level * 4 - 0x40]): a hacked save's school level past 0..3 takes a word of townGate's frame or of its
// callers' (HumanTurn::TownGateFrameWord). The words the code fixes, the process addresses and the host's words.
// Also game::SpellWord's text addresses (+0x10, +0x14, +0x78..+0x84) as SpellInfo::textVa.
#include <cstdint>
#include <memory>
#include <vector>

#include "h3/game/spells.h"
#include "h3/play/human_turn.h"
#include "test.h"

using namespace h3;

TEST(TownGate_FrameWords) {
    play::HumanTurn::SpellWindows c;
    c.gate.advManager = 0x11110000;
    c.gate.game = 0x22220000;
    c.gate.spellTraits = 0x33330000;
    c.gate.checkFrame = 0x0019f000;
    auto word = [&](int32_t level) { return play::HumanTurn::TownGateFrameWord(c, level, 5); };
    CHECK_EQ(word(0), 300u);
    CHECK_EQ(word(2), 300u);
    CHECK_EQ(word(3), 200u);
    CHECK_EQ(word(4), 0x11110000u);                     // this
    CHECK_EQ(word(5), 0x33330000u + 9 * 0x88u);         // &akSpellTraits[TOWN_PORTAL]
    CHECK_EQ(word(14), 0x6279abu);                      // the SEH handler
    CHECK_EQ(word(15), 0xffffffffu);                    // the try level
    CHECK_EQ(word(17), 0x41c861u);                      // the return address
    CHECK_EQ(word(18), 18u);                            // the argument
    CHECK_EQ(word(20), 0x22220000u + 0x21620 + 5 * 0x492u);  // castSpell's saved ESI: the hero's record
    CHECK_EQ(word(-34), uint32_t(-34));                 // townGate's saved EDI: the level
    CHECK_EQ(word(26), 9u);                             // castSpell's argument
    // No host words: the stack stand-ins and 0 for the uninitialized words.
    CHECK_EQ(word(13), 0x0019f000u - 0xc);
    CHECK_EQ(word(16), 0x0019f000u - 0xec);
    CHECK_EQ(word(24), 0x0019f000u);
    CHECK_EQ(word(-1), 0u);
    CHECK_EQ(word(127), 0u);
    // With host words: every slot the code does not fix, the fixed ones kept.
    c.gate.word = [](int32_t level) { return uint32_t(1000 + level); };
    CHECK_EQ(word(-1), 999u);
    CHECK_EQ(word(127), 1127u);
    CHECK_EQ(word(13), 1013u);
    CHECK_EQ(word(4), 0x11110000u);
}

TEST(SpellWord_TextAddresses) {
    std::vector<game::SpellInfo> spells(game::kSpellCount);
    auto edges = std::make_shared<game::SpellTableEdges>();
    edges->before.assign(game::kSpellEdge, 0);
    edges->after.assign(game::kSpellEdge, 0);
    for (size_t i = 0; i < spells.size(); ++i) {
        spells[i].edges = edges;
        for (int k = 0; k < 6; ++k) spells[i].textVa[k] = uint32_t(0x01000000 + i * 0x100 + k);
    }
    // m_manaCost[level] (+0x20 + 4 level): level -4 reads +0x10 (the name), -3 +0x14, 22..25 +0x78..+0x84.
    CHECK_EQ(game::SpellCostAt(spells, 9, -4).value_or(-1), int32_t(0x01000000 + 9 * 0x100 + 0));
    CHECK_EQ(game::SpellCostAt(spells, 9, -3).value_or(-1), int32_t(0x01000000 + 9 * 0x100 + 1));
    CHECK_EQ(game::SpellCostAt(spells, 9, 22).value_or(-1), int32_t(0x01000000 + 9 * 0x100 + 2));
    CHECK_EQ(game::SpellCostAt(spells, 9, 25).value_or(-1), int32_t(0x01000000 + 9 * 0x100 + 5));
    // Level 127 lands in record 12's +0x84 (0x20 + 0x1fc = 3 records + 0x84).
    CHECK_EQ(game::SpellCostAt(spells, 9, 127).value_or(-1), int32_t(0x01000000 + 12 * 0x100 + 5));
}
