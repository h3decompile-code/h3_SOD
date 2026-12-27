// Block B1 part 1: HD.TE's quick finish of a battle and AskQB (h3/combat/hd_quick_finish.h). HD's handlers against
// ours are the HD stand's HdCombat_* tests; here the sequence a battle goes through: the doCombat state, Q's Yes
// hiding the battle, the human hero's spell turns skipped, the 30-round stop and the end at main's return 2.
#include <memory>
#include <string>
#include <vector>

#include "h3/combat/ai_retreat.h"
#include "h3/combat/ai_melee.h"
#include "h3/combat/battle.h"
#include "h3/combat/combat_path.h"
#include "h3/combat/hd_quick_finish.h"
#include "h3/mod/options.h"
#include "h3/ui/combat/hd_hover.h"
#include "test.h"

using namespace h3::combat;

namespace {
struct OptionsScope {
    h3::mod::Options saved = h3::mod::Current();
    ~OptionsScope() { h3::mod::Current() = saved; }
};
}  // namespace

TEST(HdCombat_QuickFinishSequence) {
    OptionsScope scope;
    h3::mod::Current().hd.extCombatMgr = true;
    HdQuickFinish q;
    // The local human (player 2) attacks a computer's hero (player 5).
    HdDoCombatInput in;
    in.leftHero = in.rightHero = true;
    in.leftOwner = 2;
    in.rightOwner = 5;
    in.rightPlayer = 5;
    in.localPlayer = 2;
    in.human[2] = 1;
    HdDoCombatEntry(in, q);
    CHECK(q.mine && q.minePlayer == 2 && q.mineHero == 1);
    CHECK(q.other && q.otherPlayer == 5 && q.otherHero == 2 && !q.otherHuman);
    CHECK(q.bottomViewHero);
    q.human = in.human;
    // AskQB: network only, quick combat on, the option.
    q.ownQuickCombat = 1;
    CHECK(!HdAsksQuickBattle(q, true));
    h3::mod::Current().hd.askQuickBattle = true;
    CHECK(!HdAsksQuickBattle(q, false));
    CHECK(HdAsksQuickBattle(q, true));
    CHECK(HdAskQuickBattleText("Quick Combat") == "Quick Combat?");
    CHECK_EQ(HdAskQuickBattleLine(600), size_t(0x23f));
    CHECK_EQ(HdAskQuickBattleLine(0x23f), size_t(0));
    q.ownQuickCombat = 0;

    auto b = std::make_unique<Battle>();
    q.haveHiddenInput = true;
    q.hiddenInput.quickCombat = 0;
    b->field.hidden = false;
    b->playerIds = {2, 5};
    b->currentActiveSide = 0;
    b->turnNumber = 3;
    // Not Q, or No: nothing.
    int asks = 0;
    HdQuickFinishBeforeMain(q, *b, kHdMsgKeyDown, 0x11, [&](const char*) { return ++asks, kHdDialogYes; });
    HdQuickFinishBeforeMain(q, *b, kHdMsgKeyDown, kHdQuickFinishKey, [&](const char*) { return ++asks, 0x7806; });
    CHECK(asks == 1 && !q.finishing && !b->field.hidden);
    CHECK(!HdQuickFinishSkipsSpellAi(q, *b));
    // Q, Yes: hidden from now on, the human's hero casts nothing; the computer's side is untouched.
    HdQuickFinishBeforeMain(q, *b, kHdMsgKeyDown, kHdQuickFinishKey, [](const char* t) {
        CHECK(std::string(t) == kHdQuickFinishBattleEn);
        return kHdDialogYes;
    });
    CHECK(q.finishing && q.ownQuickCombat == 1 && b->field.hidden);
    CHECK(HdQuickFinishSkipsSpellAi(q, *b));
    b->currentActiveSide = 1;
    CHECK(!HdQuickFinishSkipsSpellAi(q, *b));
    // HD tests all of isHuman's EAX: players 6 and 7 count as human whatever their flag.
    b->playerIds[1] = 6;
    CHECK(HdQuickFinishSkipsSpellAi(q, *b));
    b->playerIds[1] = 5;
    // The question is not asked again (quick combat is on).
    HdQuickFinishBeforeMain(q, *b, kHdMsgKeyDown, kHdQuickFinishKey, [&](const char*) { return ++asks, kHdDialogYes; });
    CHECK_EQ(asks, 1);
    // Rounds 4..30 go on hidden; past 30 the finish stops and the round counter restarts.
    b->turnNumber = 30;
    HdQuickFinishCheckWin(q, *b);
    CHECK(q.finishing && b->turnNumber == 30 && b->field.hidden);
    b->turnNumber = 31;
    HdQuickFinishCheckWin(q, *b);
    CHECK(!q.finishing && q.ownQuickCombat == 0 && b->turnNumber == 1 && !b->field.hidden);
    // A second finish ended by main's return 2: the prefs twice, quick combat off.
    HdQuickFinishBeforeMain(q, *b, kHdMsgKeyDown, kHdQuickFinishKey, [](const char*) { return kHdDialogYes; });
    CHECK(q.finishing);
    CHECK_EQ(HdQuickFinishAfterMain(q, b.get(), 1), 0);
    CHECK_EQ(HdQuickFinishAfterMain(q, nullptr, kHdMainForward), 2);
    CHECK(!q.finishing && q.ownQuickCombat == 0 && b->field.hidden);  // the host refreshes after the results
    HdRefreshHidden(q, *b);
    CHECK(!b->field.hidden);
    CHECK_EQ(HdQuickFinishAfterMain(q, b.get(), kHdMainForward), 1);
    // A tutorial is never hidden: Q's Yes leaves the battle on the screen, and the human's hero keeps its spell turns
    // (HD skips them only where the AI would cast: here under auto combat with auto spells).
    q.hiddenInput.tutorial = 1;
    b->currentActiveSide = 0;
    HdQuickFinishBeforeMain(q, *b, kHdMsgKeyDown, kHdQuickFinishKey, [](const char*) { return kHdDialogYes; });
    CHECK(q.finishing && !b->field.hidden && !HdQuickFinishSkipsSpellAi(q, *b));
    b->autoCombat = 1;
    b->options.autoSpells = 1;
    CHECK(HdQuickFinishSkipsSpellAi(q, *b));
    // Off: nothing at all.
    h3::mod::Current().hd.extCombatMgr = false;
    CHECK(!HdQuickFinishSkipsSpellAi(q, *b));
    CHECK_EQ(HdQuickFinishAfterMain(q, b.get(), kHdMainForward), 0);
    b->turnNumber = 40;
    HdQuickFinishCheckWin(q, *b);
    CHECK_EQ(b->turnNumber, 40);
}

TEST(HdCombat_DoCombatSides) {
    HdQuickFinish q;
    HdDoCombatInput in;
    // A computer hero attacks the local human's town without a hero (the right player is the local human).
    in.leftHero = true;
    in.leftOwner = 4;
    in.rightPlayer = 1;
    in.rightTown = true;
    in.rightTownOwner = 1;
    in.localPlayer = 1;
    in.human[1] = 1;
    HdDoCombatEntry(in, q);
    CHECK(q.mine && q.minePlayer == 1 && q.mineHero == 0);
    CHECK(q.other && q.otherPlayer == 4 && !q.otherHuman && !q.bottomViewHero);
    // Two humans: no quick finish.
    in.human[4] = 1;
    HdDoCombatEntry(in, q);
    CHECK(q.otherHuman);
    // A hot-seat battle of the other human's hero: the human side is taken as "mine".
    HdDoCombatInput hs;
    hs.leftHero = hs.rightHero = true;
    hs.leftOwner = 3;
    hs.rightOwner = 6;
    hs.rightPlayer = 6;
    hs.localPlayer = 0;
    hs.human[3] = 1;
    HdDoCombatEntry(hs, q);
    CHECK(q.mine && q.minePlayer == 3 && q.mineHero == 1 && q.otherHero == 2 && !q.otherHuman);
}

// Block B1 part 1b: the hover parts (h3/ui/combat/hd_hover.h) on hand-made fields; HD's handlers against ours are the
// stand's HdCombat_Hover* tests.
TEST(HdCombat_HoverShadowAndAttackHexes) {
    auto b = std::make_unique<Battle>();
    b->field.cellSide.fill(-1);
    b->currentMonSide = 0;
    b->currentMonIndex = 3;
    b->stacks[0][3].info.flags = kDoubleWide;
    constexpr int32_t hex = 2 * kHexColumns + 5;  // row 2, column 5
    b->field.cellSide[size_t(hex + 9)] = 0, b->field.cellIndex[size_t(hex + 9)] = 3;  // the stack itself
    HdCombatHover h;
    // Unshaded: nothing to show.
    auto c = h3::ui::HdMouseGridHexes(h, *b, hex, false, false, true);
    CHECK(c && c->call && c->hex == -1 && c->hexes.empty() && !c->force);
    // Shaded with its left cell: the attacker's two cells, the tail on the left first.
    b->gridShade[size_t(hex)] = b->gridShade[size_t(hex - 1)] = 3;
    c = h3::ui::HdMouseGridHexes(h, *b, hex, false, false, true);
    CHECK(c && c->hex == hex && c->hexes == (std::vector<int32_t>{hex - 1, hex}));
    // The left cell taken by another stack: the right one.
    b->field.cellSide[size_t(hex - 1)] = 1, b->field.cellIndex[size_t(hex - 1)] = 0;
    b->gridShade[size_t(hex + 1)] = 3;
    c = h3::ui::HdMouseGridHexes(h, *b, hex, false, false, true);
    CHECK(c && c->hexes == (std::vector<int32_t>{hex, hex + 1}));
    // Over the other stack: a forced clear while no attack shadow stands, the attack statics reset.
    c = h3::ui::HdMouseGridHexes(h, *b, hex - 1, false, false, true);
    CHECK(c && c->call && c->force && c->hex == -1);
    h.lastCursor = 8, h.lastHex = hex - 1;
    c = h3::ui::HdMouseGridHexes(h, *b, hex - 1, false, false, true);
    CHECK(c && !c->call && h.lastCursor == -1 && h.lastHex == -1);
    // While an action runs: nothing unless allowed.
    c = h3::ui::HdMouseGridHexes(h, *b, hex, false, true, true);
    CHECK(c && !c->call);
    // The attack from the right (cursor 8) of a two-hex stack: the two cells left of the target, once per change.
    b->lastAttackCursor = 8;
    c = h3::ui::HdAttackHexes(h, *b, hex);
    CHECK(c && c->call && c->force && c->hexes == (std::vector<int32_t>{hex - 2, hex - 1}));
    c = h3::ui::HdAttackHexes(h, *b, hex);
    CHECK(c && !c->call);
    // Cursor 13 (below, both cells) on an odd row: +17 and +18 less the row's parity.
    b->lastAttackCursor = 13;
    c = h3::ui::HdAttackHexes(h, *b, hex + kHexColumns);
    CHECK(c && c->hexes == (std::vector<int32_t>{hex + 2 * kHexColumns - 1, hex + 2 * kHexColumns}));
}

// aiCheckRetreat (GOG 0x41e570) reads the gold and the towns of the acting side's owner at the moment of the check. One
// step of the loop can hand the turn to the other side first: the data filled before the step were the wrong player's.
TEST(Combat_RetreatReadsTheActingSide) {
    auto b = std::make_unique<Battle>();
    auto s = std::make_unique<CombatSearch>();
    h3::game::HeroState heroes[2];
    b->field.heroes = {&heroes[0], &heroes[1]};
    RetreatWorld w;  // difficulty 0: a computer never retreats, the check ends right after the data are read
    std::vector<int32_t> asked;
    w.prepare = [&](int32_t side) { asked.push_back(side); };
    const PathConstants k{};
    const CombatContext c{};
    h3::Random rng;
    for (const int32_t side : {0, 1}) {
        b->currentActiveSide = side;
        b->notAi[size_t(side)] = 0;
        const std::optional<bool> r = AiCheckRetreat(*b, *s, w, k, c, rng);
        CHECK(r && !*r);
    }
    CHECK(asked == std::vector<int32_t>({0, 1}));
}
