// What the control API works out for the AI player from a battle (app/control/battle_look.h): the orders of a stack, the
// pixel that gives an attack its cell, the damage and the kills, the field as text. No game data: a hand-made battle.
#include <algorithm>
#include <memory>

#include "app/control/battle_look.h"
#include "h3/combat/human.h"
#include "test.h"

using namespace h3::combat;
using namespace app::control;

namespace {
struct Field {
    std::unique_ptr<Battle> b = std::make_unique<Battle>();
    PathConstants path;
    CombatConstants constants;
    AttackConstants attack;
    h3::game::HeroTables tables;
    std::vector<CreatureStats> creatures;
    std::vector<h3::game::SpellInfo> spells;
    CombatContext c;

    Field() {
        SetupAdjacency(*b);
        b->field.hidden = false;
        b->field.cellSide.fill(-1);
        b->field.cellIndex.fill(-1);
        b->notAi = {1, 0};
        b->localHuman = {1, 0};
        b->playerIds = {0, 1};
        b->thisNetHasControl = 1;
        c.field = &b->field;
        c.tables = &tables;
        c.creatures = &creatures;
        c.spells = &spells;
        c.constants = &constants;
        c.attack = &attack;
    }
    StackRef Put(int side, int type, int count, int hex, uint32_t flags, int speed) {
        const int i = b->stackCount[size_t(side)]++;
        BattleStack& s = b->stacks[size_t(side)][size_t(i)];
        ConstructStack(s);
        s.type = type;
        s.count = s.startCount = count;
        s.position = hex;
        s.side = side;
        s.sideIndex = i;
        s.orientation = 1 - side;
        s.retaliations = 1;
        s.info.flags = flags;
        s.info.hitPoints = 10;
        s.info.speed = speed;
        s.info.attack = s.info.defence = 5;
        s.info.damageLow = 2;
        s.info.damageHigh = 3;
        s.info.shots = flags & kShooter ? 12 : 0;
        b->field.cellSide[size_t(hex)] = int8_t(side);
        b->field.cellIndex[size_t(hex)] = int8_t(i);
        return {int8_t(side), int8_t(i)};
    }
};
constexpr int kPikeman = 0;
constexpr uint8_t kBlockedCell = 2;
}  // namespace

TEST(PlayLook_HexPixels) {
    for (int hex = 0; hex < kHexCount; ++hex) {
        const auto p = HexPixel(hex);
        const int column = hex % kHexColumns;
        if (column == 0 || column == kHexColumns - 1) continue;  // the edge columns: under the heroes, half seen
        CHECK(p.has_value());
        if (p) CHECK_EQ(GridIndex(p->first, p->second), hex);
    }
    CHECK(!HexPixel(-1));
    CHECK(!HexPixel(kHexCount));
}

TEST(PlayLook_MovesAndAttack) {
    Field f;
    constexpr int kStart = 5 * kHexColumns + 5, kEnemy = kStart + 3;
    const StackRef me = f.Put(0, kPikeman, 10, kStart, kAlive, 4);
    const StackRef foe = f.Put(1, kPikeman, 4, kEnemy, kAlive, 4);
    const StackOrders o = OrdersOf(*f.b, me, f.path, f.c);
    CHECK(o.ok);
    // Every hex up to 4 steps away and free, no other.
    for (int hex = 0; hex < kHexCount; ++hex) {
        const int column = hex % kHexColumns;
        const bool inside = column > 0 && column < kHexColumns - 1;
        const bool can = std::find(o.moves.begin(), o.moves.end(), hex) != o.moves.end();
        if (can) CHECK(inside && hex != kStart && hex != kEnemy && HexDistance(kStart, hex) <= 4);
        if (inside && hex != kStart && HexDistance(kStart, hex) <= 2) CHECK(can);
    }
    CHECK_EQ(o.targets.size(), size_t(1));
    const TargetOrder& t = o.targets.at(0);
    CHECK_EQ(t.hex, kEnemy);
    CHECK(t.target == foe);
    CHECK_EQ(t.command, int(kCommandAttack));
    CHECK_EQ(t.damage.low, 20);
    CHECK_EQ(t.damage.high, 30);
    CHECK_EQ(t.kills.low, 2);
    CHECK_EQ(t.kills.high, 3);
    CHECK_EQ(t.retaliation.low, 2);   // one left
    CHECK_EQ(t.retaliation.high, 6);  // two left
    // A pixel for every cell of the attack, and the game's own reading of it gives that cell.
    CHECK(!t.from.empty());
    for (const AttackFrom& from : t.from) {
        CHECK_EQ(HexDistance(from.hex, kEnemy), 1);
        const auto p = AttackPixel(*f.b, kEnemy, from.hex, f.path, f.c);
        CHECK(p.has_value());
        if (!p) continue;
        Battle copy = *f.b;
        CombatSearch search;
        CHECK(ClickCell(copy, search, p->first, p->second, f.path, f.c).value_or(false));
        CHECK_EQ(copy.nextAction, 6);
        CHECK_EQ(copy.nextActionGridIndex, kEnemy);
        CHECK_EQ(copy.nextActionExtra, from.hex);
    }
    // A cell that is not beside the target.
    CHECK(!AttackPixel(*f.b, kEnemy, kStart - 1, f.path, f.c));
}

TEST(PlayLook_ChangesNothing) {
    Field f;
    const StackRef me = f.Put(0, kPikeman, 10, 90, kAlive | kShooter, 6);
    const StackRef foe = f.Put(1, kPikeman, 4, 97, kAlive, 7);
    std::vector<uint8_t> before(kBattleStackSize), after(kBattleStackSize);
    StackToBytes(f.b->At(me), before.data());
    const StackOrders mine = OrdersOf(*f.b, me, f.path, f.c);
    const StackOrders theirs = OrdersOf(*f.b, foe, f.path, f.c);
    StackToBytes(f.b->At(me), after.data());
    CHECK(before == after);
    CHECK_EQ(f.b->currentMonSide, 0);
    CHECK_EQ(f.b->nextAction, 0);
    // A shooter shoots; the enemy's reach is asked as if it were its turn.
    CHECK(!mine.targets.empty() && mine.targets[0].command == kCommandShoot);
    CHECK(!theirs.moves.empty());
}

TEST(PlayLook_KillsAndField) {
    Field f;
    const StackRef me = f.Put(0, kPikeman, 10, 90, kAlive, 6);
    BattleStack& s = f.b->At(me);
    s.healthLost = 9;
    CHECK_EQ(KillsOf(s, 1), 1);
    CHECK_EQ(KillsOf(s, 0), 0);
    CHECK_EQ(KillsOf(s, 100000), 10);
    f.b->field.obstacleBits[20] = kBlockedCell;
    const std::vector<std::string> rows = FieldMap(*f.b);
    CHECK_EQ(rows.size(), size_t(11));
    CHECK_EQ(rows[5][5], 'A');
    CHECK_EQ(rows[1][3], '#');
    CHECK_EQ(rows[1][4], '.');
}
