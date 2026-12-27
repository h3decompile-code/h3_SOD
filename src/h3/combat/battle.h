#pragma once
// The battle state the attack procedures work on: both sides' stacks (combatManager +0x54cc), their aura and binding
// links (the four vector<army*> of each stack), the grid cells (squares, 0x70 each from +0x1c4) and the adjacency
// table, and the combat manager fields a hidden battle's attack touches. Reference is ENG SoD 3.2 HD (RUS in
// parentheses); every function is ported from the instructions of both builds (identical code):
//  - combatManager::setupAdjacencyArray 0x463c80 (0x464230): SetupAdjacency;
//  - army::getAdjacentHex 0x5242e0 (0x524120), army::getAdjacentCellIndex [H3API HexRelativePosition] 0x524280
//    (0x5240c0), getAdjacentCellIndexNoArmy 0x524370 (0x5241b0), combatManager::isAdjacent 0x4670a0 (0x467650);
//  - army::isEnemy 0x4425a0 (0x442e20), combatManager::enemyIsAdjacent 0x4691e0 (0x469790), army::enemyIsAdjacent
//    0x442710 (0x442f90), army::canShoot 0x442610 (0x442e90), army::isIncapacitated 0x41f500 (0x41f430);
//  - army::validAttack 0x5240a0 (0x523ee0), army::getAttackMask 0x524010 (0x523e50), army::getAttackDirection
//    0x445560 (0x445de0) and 0x4455d0 (0x445e50), army::turn 0x446440 (0x446cc0, without the animation);
//  - army::addAura 0x43e790 (0x43f010), eraseItem 0x43e720 (0x43efa0);
//  - combatManager::resetHitByCreature 0x465bc0 (0x466170), resetLimitCreature 0x493290 (0x4934e0, without the
//    update rectangle it copies from the screen globals), markTowerForEffect 0x46a040 (0x46a5f0), clearEffects
//    0x5a69c0 (0x5a6b00), turnOffSelector 0x477490 (0x477af0), turnOffHighlighter 0x477740 (0x477da0) (with the
//    redraw argument; Refresh does nothing in a hidden battle).
#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <vector>

#include "h3/combat/battle_stack.h"
#include "h3/combat/battle_view.h"

namespace h3::combat {

constexpr int kHexDirections = 6;
constexpr int kDeadPerHex = 14;
constexpr int32_t kArrowTower = Raw(CreatureId::ArrowTower);

// A pointer to a stack of the combat manager: stacks[side][index]; side -1 is null, kBadSide a pointer outside
// army[2][21] (a grid cell with an index past the array: not reproduced by the callers).
constexpr int8_t kBadSide = 99;
struct StackRef {
    int8_t side = -1, index = -1;
    bool Null() const { return side < 0; }
    bool Bad() const { return side == kBadSide; }
    bool operator==(const StackRef& o) const { return side == o.side && index == o.index; }
    bool operator!=(const StackRef& o) const { return !(*this == o); }
};

// The four vector<army*> of a stack (army +0x4f4, +0x504, +0x514, +0x524; VC6 {allocator, first, last, end}).
struct StackLinks {
    std::vector<StackRef> binds;        // +0x4f4: the stacks this dendroid binds
    std::vector<StackRef> boundBy;      // +0x504: the dendroids binding this stack
    std::vector<StackRef> auraTargets;  // +0x514: the stacks this unicorn protects
    std::vector<StackRef> auraSources;  // +0x524: the unicorns protecting this stack
};
constexpr uint32_t kBindsOffset = 0x4f4, kBoundByOffset = 0x504, kAuraTargetsOffset = 0x514,
                   kAuraSourcesOffset = 0x524;

// The dead stacks a grid cell lists (squares[i] +0x1c: count, +0x20 side, +0x2e index, +0x3c second-hex flag).
struct DeadList {
    int32_t count = 0;
    int8_t side[kDeadPerHex] = {}, index[kDeadPerHex] = {}, second[kDeadPerHex] = {};
};

// Creature flag bits the attack code tests beyond the ones battle_stack.h names.
enum AttackFlag : uint32_t {
    kAttacksTwoHexes = 1u << 3,    // dragon breath: the hex behind the target too
    kMultiHead = 1u << 19,         // attacks every adjacent enemy (hydras, the Cerberus' three heads)
    kStackGone = 1u << 21,         // army::processDeath sets it (the stack left the field)
    kVanishes = (1u << 22) | (1u << 28),  // summoned/temporary: processDeath removes them from the grid later
};

// The arrow towers' state rangeAttack/keepAttack touch (combatManager towers[3] +0x13d78, 0x24 each).
struct TowerState {
    int32_t kind = 0;         // +0x00: combatManager::initializeArchers copies the town's archer traits (+0x00)
    bool sprites = false;     // +0x04, +0x08: the archer's and its missile's DEFs (loaded by initializeArchers)
    int32_t x = 0, y = 0;     // +0x0c, +0x10: the archer's screen position (the town's archer traits)
    int32_t orientation = 0;  // +0x14
    int32_t defGroup = 0;     // +0x18
    int32_t frame = 0;        // +0x1c (a pointer in the original; keepAttack zeroes it)
    int32_t armySlot = 0;     // +0x20: the tower's stack in army[1] (damageWall disables it)
};

// The preferences and globals a visible battle's control reads (not in the combat manager): g_config's combat options
// (configStruct GOG 0x698758 / ENG 0x6987a8: +0x3c auto creatures, +0x40 auto spells, +0x44 catapult, +0x48 ballista,
// +0x4c first aid tent), g_goSolo (GOG 0x691209 / ENG 0x691259) and g_remoteOn (ENG 0x69959c).
struct CombatOptions {
    int32_t autoCreatures = 0, autoSpells = 0, catapult = 0, ballista = 0, firstAidTent = 0;
    uint8_t goSolo = 0;
    int32_t network = 0;
};

// The combat manager parts the attack procedures read and write.
struct Battle {
    BattleField field;  // heroes, terrain, grid occupancy (cellSide/cellIndex/cellSecondHex), obstacles, hidden
    std::array<std::array<BattleStack, kStacksPerSide>, kSides> stacks{};  // +0x54cc
    std::array<std::array<StackLinks, kStacksPerSide>, kSides> links{};
    std::array<int32_t, kSides> stackCount{};         // +0x54bc heroMonCount
    std::array<int16_t, kHexCount * kHexDirections> adjacency{};  // +0x13468: 6 neighbours per hex, -1 none
    std::array<int16_t, kHexCount> squareX{};    // squares[i] +0x00: the cell's screen x (rangeAttack turns by it)
    std::array<int16_t, kHexCount> squareY{};    // squares[i] +0x02: the cell's screen y (army::midY)
    std::array<DeadList, kHexCount> dead{};
    // +0x547c [2][20]: also the splash shots' "already hit" marks.
    std::array<uint8_t, kSides * kSideStacks> massSpellTarget{};
    // +0x107 m_curDrawGridShade: drawing state (setupGridForArmy leaves it alone in a quick combat), read as "cell -1"
    // (its attributes are the dword at +0x164) by shouldStayInCastle.
    std::array<uint8_t, kHexCount> gridShade{};
    std::array<uint8_t, 4> heroReaction{};       // +0x53dc..+0x53df: processDeath's random hero reactions
    // +0x14000..+0x1402e: redrawCreatureFrame[2][20], heroAnimation[2], heroFlagAnimation[2], turretAnimation[3]
    // (one array: the stack indexes are not checked against 20).
    std::array<uint8_t, 0x2f> redraw{};
    std::array<uint8_t, kSides * kSideStacks> vanish{};  // +0x13438 [2][20]: processDeath marks summoned stacks
    uint8_t removeDeadCreatures = 0;             // +0x13460
    int32_t currentMonSide = 0, currentMonIndex = 0, currentActiveSide = 0;  // +0x132b8, +0x132bc, +0x132c0
    StackRef activeStack;                        // +0x132c8 (the selector)
    uint8_t blueHighlight = 0;                   // +0x132cc
    int32_t creatureAtMousePos = -1;             // +0x132d0
    std::array<TowerState, 3> towers{};
    // The pathfinder's parts (combat_path.h).
    std::array<uint8_t, kHexCount> availableLeft{}, availableRight{};  // squares[i] +0x4a, +0x4b
    std::array<int32_t, kHexCount> obstacleIndex{};  // squares[i] +0x14: the obstacle on the cell (obstacles below)
    struct Obstacle {          // combatManager +0x13d58: vector<H3Obstacle> (0x18 each)
        bool present = true;    // +0x00: the DEF (removeObstacle releases it and stores NULL)
        uint8_t anchor = 0;     // +0x08: the anchor hex
        int8_t ownerSide = -1;  // +0x09
        uint8_t triggered = 0;  // +0x0a
        int32_t damage = 0;     // +0x0c: a fire wall's or land mine's damage
        int32_t duration = 0;      // +0x10: the rounds a spell obstacle lasts (force field, fire wall: 2)
        int32_t dispelEffect = 0;  // +0x14: the effect Remove Obstacle plays (-1: the obstacle fizzles out)
        // +0x04: the shape (TObstacleInfo*) as an index: 0..90 s_obstacleInfo, 91 quicksand, 92 land mine, 93..97
        // s_wallObstacleInfo (force field 2 / 3 hexes, their wide pictures, the fire wall); -1 unknown.
        int16_t shape = -1;
        std::vector<int8_t> cells;  // +0x04 -> H3ObstacleInfo: +0x06 the count, +0x08 the hex offsets from the anchor
    };
    std::vector<Obstacle> obstacles;
    uint8_t moatSecond = 0;    // +0x53a9: the second moat row (hasMoat is +0x53a8)
    std::array<int32_t, 18> wallLevel{}, wallFrame{};
    // Spell casting (cast_spell.h).
    uint8_t antiMagicGarrison = 0;               // +0x53c4
    std::array<int32_t, kSides> spellPower{};         // +0x53d4: the heroes' spell power
    std::array<int32_t, kSides> heroFrameType{}, heroFrameIndex{};  // +0x53e4, +0x53ec: the heroes' animation
    std::array<int32_t, kSides> spellsCast{};         // +0x54b4: the side's hero cast this round
    std::array<std::set<int32_t>, kSides> eagleEye;   // +0x545c: set<SpellID> per side, the spells Eagle Eye learned
    // +0x54c4: armyGroup* per side — the army SpellCost looks at (types only; null: none).
    std::array<bool, kSides> hasArmyGroup{};
    // +0x13f60, +0x13fa8: the wall sections' strength and frame.
    std::array<std::array<int32_t, kHeroArmySlots>, kSides> armyGroupTypes{};
    std::array<uint8_t, kHexCount> traversed{};  // +0x14031: the hexes a moving stack already crossed (movement.h)
    // The battle loop's flags (turn.h).
    std::array<uint8_t, kSides> notAi{};              // +0x54a4: the side is not played by the computer
    std::array<uint8_t, kSides> f132b0{}, f132b2{};   // +0x132b0, +0x132b2: per side; either set for the enemy wins
    std::array<int32_t, kSides> summonedElemental{};  // +0x132a8: the elemental type the side's hero summoned
    std::array<uint8_t, kSides> onNativeTerrain{};    // +0x1329c: the side fights on its native terrain (sees mines)
    // The turn's control (next_army.h).
    int32_t nextAction = 0;                      // +0x3c: the action the AI or the player chose (2 move, 3 defend,
                                                 // 6 move and attack, 8 wait, 10 cast)
    int32_t nextActionExtra = 0;                 // +0x40
    int32_t nextActionGridIndex = 0, nextActionGridIndex2 = 0;  // +0x44, +0x48
    std::array<uint8_t, kSides> artifactCast{};       // +0x54b0: the side's hero still casts its artifacts' spells
    std::array<int32_t, kSides> turnSinceLastEnchanter{};  // +0x132a0: rounds since the side's enchanters cast
    int32_t thisNetHasControl = 0;               // +0x132b4
    int32_t lastCellIndex = 0, lastCommand = 0;  // +0x132d4, +0x132dc
    uint8_t tacticsPhase = 0;                    // +0x13d68
    int32_t placementDepth = 0;                  // +0x13d70: the tactics placement area's depth
    uint8_t waitPhase = 0;                       // +0x13de4 (a BOOL read as a byte)
    // The battle loop (battle_loop.h).
    int32_t turnNumber = 0;                      // +0x13d6c: resetRound counts the rounds (the end of tactics sets 0)
    uint8_t anyActionTaken = 0;                  // +0x14030: a stack acted this round
    uint8_t castleAttackDone = 0;                // +0x132e4
    std::array<uint8_t, 4> reactionPlayed{};     // +0x53e0..+0x53e3: the heroes' reactions played this round
    std::array<uint32_t, kSides> heroFidgetTime{};    // +0x53fc: GameTime::get when resetCycleTimers ran
    // The end of the battle (battle_end.h).
    std::array<uint8_t, kSides> localHuman{};         // +0x54a6: the side is the local human player
    std::array<uint8_t, kSides> angelicAlliance{};    // +0x54b2: the side's hero wears the Angelic Alliance (morale)
    std::array<int32_t, kSides> playerIds{};          // +0x54a8: the sides' players (-1 none)
    // The army groups' counts (armyGroup +0x1c).
    std::array<std::array<int32_t, kHeroArmySlots>, kSides> armyGroupCounts{};
    int32_t originalAttack = 0, originalDefense = 0, originalPower = 0, originalMana = 0;  // +0x13de8..+0x13df4
    int32_t raisedCount = 0, raisedType = 0;     // +0x13d4c, +0x13d50: necromancy
    int32_t battleOver = 0, winner = 0;          // +0x132f8, +0x13d48
    // The battle's start (battle_start.h).
    uint32_t mapPoint = 0;                       // +0x13ff0: the adventure map point (packed type_point)
    uint8_t autoRetreat = 0;                     // +0x1402f
    uint8_t surrounded = 0;                      // +0x53c5: no obstacles, the surrounded deployment
    uint8_t onBoats = 0;                         // +0x53c6
    int32_t largeObstacle = 0;                   // +0x53a0: the elevation overlay placed (-1 none)
    int32_t obstacleFrame = 0;                   // +0x13ffc
    // +0x13464: the background PCX (the image stores the name's pointer; see BackgroundCode in battle_start.h).
    int32_t background = 0;
    int32_t combatCycleType = 0, combatFringe = 0;  // +0x539c, +0x5398
    std::array<uint8_t, 3> debugFlags{};         // +0x13d74..+0x13d76
    // debugFlags' cheat-menu switches.
    enum DebugFlag : size_t { kDebugFreeCasts = 0, kDebugObstaclesVisible = 1, kDebugBlockedHexes = 2 };
    int32_t autoCombat = 0;                      // +0x132c4
    std::array<int32_t, kSides> heroFlagFrame{};      // +0x5414
    // squares[i] +0x04..+0x0c: the hex's rectangle (left, top, right, bottom, bottom with the stack's foot room).
    std::array<std::array<int16_t, 5>, kHexCount> squareRect{};
    std::array<uint8_t, kHexCount> mouseShaded{};      // squares[i] +0x4c
    std::array<int8_t, kHexCount> backgroundOffset{};  // squares[i] +0x4d
    // The human side's input (human.h).
    int32_t lastMoveToIndex = 0;                 // +0x132d8: the hex the attack cursor's direction moves to
    int32_t combatCommand = 0;                   // +0x132e0: the command under the mouse (CombatCommand)
    // +0x133cc [2][12]: per attack angle the cursor frame (0 none) and the hex the attacker moves to (-1 none).
    std::array<std::array<int32_t, 12>, kSides> combatDirections{};
    int32_t lastAttackCursor = 0;                // +0x1342c
    CombatOptions options;                       // not in the combat manager
    // A visible battle's screen (battle_view.h): set with field.hidden false, the logic draws through it.
    BattleView* view = nullptr;

    BattleStack& At(StackRef r) { return stacks[size_t(r.side)][size_t(r.index)]; }
    const BattleStack& At(StackRef r) const { return stacks[size_t(r.side)][size_t(r.index)]; }
    StackLinks& Links(StackRef r) { return links[size_t(r.side)][size_t(r.index)]; }
    const StackLinks& Links(StackRef r) const { return links[size_t(r.side)][size_t(r.index)]; }
};

// Exe tables the attack code indexes directly. ENG addresses; Rus() for RUS.
struct AttackExeData {
    uint32_t circleIndex = 0x660878;  // int32[8]: a double-wide stack's direction -> its position on the 8-circle
    uint32_t circleDir = 0x660898;    // int32[8]: the inverse
    uint32_t resistance = 0x63ea48;   // float[4] by Resistance level (signed char index)
    uint32_t luck = 0x63e998;         // int32[4] by Luck level
    uint32_t morale = 0x63e9a8;       // int32[4] by Leadership level
    static AttackExeData Rus();
};
struct AttackConstants {
    int32_t circleIndex[8] = {}, circleDir[8] = {};
    // 256-entry windows (index level + 128) as for the hero factors in CombatConstants.
    float resistance[256] = {};
    int32_t luck[256] = {}, morale[256] = {};
};
bool LoadAttackConstants(const res::ExeImage& exe, const AttackExeData& data, AttackConstants& out);

// combatManager::setupAdjacencyArray: the 6 neighbours of each hex (0 upper right, 1 right, 2 lower right, 3 lower
// left, 4 left, 5 upper left), -1 outside the field or in the edge columns 0 and 16.
void SetupAdjacency(Battle& b);

// The neighbour table lookup: hex 0..186 and slot 0..5.
inline int32_t Neighbour(const Battle& b, int32_t hex, int32_t slot) {
    return b.adjacency[size_t(hex * kHexDirections + slot)];
}

// army::getAdjacentHex(hex, dir): for a double-wide stack the hex is first moved to its other half (orientation 0:
// directions 3.., 1: 0..2 and 6..); then -1 outside the field, else the neighbour (direction 6: 5 when the orientation
// is 1, else 0; 7: 3 or 2). nullopt: a direction outside 0..7 (the table is read outside the hex's entry).
std::optional<int32_t> AdjacentHex(const BattleStack& s, const Battle& b, int32_t hex, int32_t dir);
// army::getAdjacentCellIndex [HexRelativePosition](hex, dir): the same without the double-wide shift.
std::optional<int32_t> RelativeHex(const BattleStack& s, const Battle& b, int32_t hex, int32_t dir);
// getAdjacentCellIndexNoArmy(hex, dir): direction 6 is 5, 7 is 3.
std::optional<int32_t> AdjacentHexNoArmy(const Battle& b, int32_t hex, int32_t dir);
// combatManager::isAdjacent(a, b).
bool HexesAdjacent(const Battle& b, int32_t a, int32_t c);
// army::isAdjacent GOG 0x4466c0 (hex): the stack's hex, or a double-wide stack's second hex, next to the hex.
bool StackIsAdjacent(const Battle& b, const BattleStack& s, int32_t hex);

// hexcell::getArmy: the stack on a cell (null when its side is negative; side * 21 + index into army[2][21]). hex
// 0..186.
StackRef CellStack(const Battle& b, int32_t hex);
// The same for the two bytes of a cell read where there is none.
StackRef StackOf(int8_t side, int8_t slot);
// A corpse's stack: &m_armies[0][0] + side * 21 + slot with both bytes signed and unchecked, as every reader of
// m_deadArmySide / m_deadArmySlot does (findResurrectionTarget, findDemonicResurrectionTarget, getDeadArmy,
// showCreatureSpellError): a side-1 corpse with slot -21..-1 is side 0's stack 21 + slot. kBadSide when the flat
// index is outside army[2][21] (the combatManager's other fields or memory before it, which we do not hold).
StackRef DeadStack(int32_t side, int32_t slot);
// A cell's dead-army rows read at an index no reader checks against 14 (m_bodiesInHex is never compared with the
// arrays' size: drawFrame's corpse pass, showCreatureSpellError, the resurrection target searches): the byte at
// squares[hex] +0x20 + row * 14 + i (row 0 m_deadArmySide, 1 m_deadArmySlot, 2 m_deadPartOfDouble) from what the
// cell holds there - the next row's bytes, then +0x4a availableLeft, +0x4b availableRight, +0x4c mouseShaded,
// +0x4d backgroundOffset. nullopt: i below 0, or +0x4e on (the alignment bytes and the limit records, not modelled).
// hex 0..186.
enum DeadRow : int32_t { kDeadRowSide = 0, kDeadRowSlot = 1, kDeadRowSecond = 2 };
std::optional<int8_t> DeadRowByte(const Battle& b, int32_t hex, int32_t row, int32_t i);

// army::isEnemy(other): not for null or itself; berserk on either side makes them enemies; otherwise the
// controlling side against the other's real side.
bool IsEnemy(const BattleStack& s, StackRef self, StackRef other, const Battle& b);
// combatManager::enemyIsAdjacent(army, hex, except): an enemy stack (other than `except`) on a neighbour of hex.
// nullopt: hex outside 0..186.
std::optional<bool> EnemyAdjacentToHex(const Battle& b, StackRef self, int32_t hex, StackRef except);
// army::enemyIsAdjacent(except): for the stack's hex and, double-wide, its other hex.
std::optional<bool> EnemyAdjacent(const Battle& b, StackRef self, StackRef except);
// army::canShoot(except): the ballista and arrow towers always; shooters with shots left unless an enemy (other than
// `except`) is adjacent (ignored when the controller wears the Bow of the Sharpshooter 137), and not under
// Forgetfulness at advanced level or above.
std::optional<bool> CanShoot(const Battle& b, StackRef self, StackRef except, const CombatContext& c);
// army::isIncapacitated: blind, stone gaze or paralyzed.
bool Incapacitated(const BattleStack& s);

// army::validAttack(hex, dir, mode, target, &cell): the cell in direction dir from a stack standing on hex
// (double-wide: dir 6 means 0 with orientation 1 and 5 otherwise, 7 means 2 or 3; directions 0..5 start from the
// other half), written to cell unless that half is missing; true when the cell holds the stack's target (mode 0), an
// enemy (1) or any stack (2), and is `target` unless that is -1. nullopt: a direction the table cannot index.
std::optional<bool> ValidAttack(const Battle& b, StackRef self, int32_t hex, int32_t dir, int32_t mode, int32_t target,
                                int32_t* cell = nullptr);
// army::getAttackMask(hex, mode, target): bit i set when direction i is not a valid attack (single-hex stacks also
// get bits 6 and 7).
std::optional<uint32_t> AttackMask(const Battle& b, StackRef self, int32_t hex, int32_t mode, int32_t target);
// army::getAttackDirection(hex, target, targetHex): the first direction from hex whose neighbour is targetHex or the
// target's other half; -1 if none.
std::optional<int32_t> DirectionToHex(const Battle& b, const BattleStack& s, int32_t hex, const BattleStack& target,
                                      int32_t targetHex);
// army::getAttackDirection(hex, target): the direction from hex to a neighbour holding target, preferring one that
// does not need the stack to turn (-1 if none).
std::optional<int32_t> DirectionToStack(const Battle& b, const BattleStack& s, int32_t hex, StackRef target);

// army::turn(_): the orientation flips; a double-wide stack moves to its other half and the cells' second-hex flags
// follow (the animation only runs in a visible battle). false (not reproduced): a cell outside the grid.
bool TurnStack(Battle& b, StackRef self);

// combatManager::resetHitByCreature: the "hit by this attack" flag (army +0xf0) of stacks 0..19 of both sides.
void ResetHitByCreature(Battle& b);
// combatManager::resetLimitCreature: the redraw, hero and turret animation flags.
void ResetLimitCreature(Battle& b);
// m_cells[hex] read past the 187 cells (hexcells of 0x70 bytes from combatManager +0x1c4): the towers' and the
// heroes' pseudo-hexes (0xfc..0xff) land in the stacks' array (army[2][21] at +0x54cc). The byte at `field` of such
// a cell, taken from the stack it overlaps. nullopt: a hex on the grid (use the cell), or a byte outside the stacks'
// array (the manager's own fields, not modelled).
std::optional<uint8_t> OffGridCellByte(const Battle& b, int32_t hex, uint32_t field);
// combatManager::markTowerForEffect: an arrow tower's turret flag by its position (251, 254, 255).
void MarkTower(Battle& b, const BattleStack& tower);
// The inline "redraw this stack" of the attack code: stacks[side][index] is a tower -> MarkTower, else
// redrawCreatureFrame[side][index] = 1 (side and index from the stack's own fields). false: side/index outside the
// arrays (not reproduced).
bool MarkRedraw(Battle& b, int32_t side, int32_t index);
// combatManager::clearEffects: the mass-spell target marks.
void ClearEffects(Battle& b);
// combatManager::turnOffSelector(true) / turnOffHighlighter(true). false: a highlighted cell without a stack.
bool TurnOffSelector(Battle& b);
bool TurnOffHighlighter(Battle& b);

// eraseItem(vector, army): the last occurrence leaves the vector.
void EraseLink(std::vector<StackRef>& v, StackRef r);
// army::addAura: links the stack with adjacent unicorns of its side, and a unicorn with adjacent stacks of its
// controlling side (not ones that left the field). false (not reproduced): a neighbour lookup the table cannot do.
bool AddAura(Battle& b, StackRef self);

}  // namespace h3::combat
