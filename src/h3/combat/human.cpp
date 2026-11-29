#include "h3/combat/human.h"

#include <cstdlib>
#include <utility>

#include "h3/combat/ai_melee.h"
#include "h3/combat/ai_retreat.h"
#include "h3/combat/ai_spellcaster.h"
#include "h3/combat/ai_targets.h"
#include "h3/combat/cast_spell.h"
#include "h3/adv/hero_magic.h"
#include "h3/combat/damage.h"
#include "h3/combat/siege.h"
#include "h3/combat/spell_effects.h"
#include "h3/combat/turn.h"

namespace h3::combat {

namespace {

constexpr int32_t kArchangel = 0x0d, kPitLord = 0x33, kFaerieDragon = 0x86;
constexpr int32_t kBallista = 0x92, kFirstAidTent = 0x93;
constexpr uint32_t kFlyingFlag = 1u << 1, kCatapultFlag = 1u << 5;
constexpr int kArtillerySkill = 20, kBallisticsSkill = 10, kFirstAidSkill = 27;
constexpr int kAttackAngles = 12;

bool OnField(int32_t hex) { return hex >= 0 && hex < kHexCount; }
bool InvisibleColumn(int32_t hex) { return hex % kHexColumns == 0 || hex % kHexColumns == kHexColumns - 1; }
bool ValidSlot(int32_t side, int32_t index) { return side >= 0 && side <= 1 && index >= 0 && index < kStacksPerSide; }

// army::offsetToFront(-1): towards the head of a double-wide stack.
int32_t OffsetToFront(const BattleStack& s) { return s.orientation ? 1 : -1; }
// army::needToTurn(direction).
bool NeedToTurn(const BattleStack& s, int32_t direction) {
    return direction < kHexDirections && (s.orientation == 0) != (direction >= 3);
}

// SLimitData::contains: inclusive.
struct Limits {
    int32_t minX, minY, maxX, maxY;
    bool Contains(int32_t x, int32_t y) const { return minX <= x && x <= maxX && minY <= y && y <= maxY; }
};
// combatManager::s_leftHeroLimits, s_rightHeroLimits, s_mainBuildingLimits, s_upperTowerLimits (GOG 0x694f08,
// 0x694ef0, 0x694ea8, 0x694ed8; set by the static initialisers).
constexpr Limits kLeftHero{0, 16, 57, 127}, kRightHero{741, 16, 799, 127}, kMainBuilding{742, 160, 799, 337},
                 kUpperTower{564, 0, 651, 85};

}  // namespace

std::optional<bool> DialogAnswers::Ask(int32_t textId) {
    shown.push_back(textId);
    if (next >= answers.size()) return std::nullopt;
    return answers[next++] != 0;
}

std::optional<bool> IsComputerAction(const Battle& b, StackRef stack) {
    if (b.field.hidden) return true;
    if (stack.Null() || stack.Bad()) return std::nullopt;
    const BattleStack& s = b.At(stack);
    const CombatOptions& o = b.options;
    const game::HeroState* owner = Controller(s, b.field);
    const bool solo = o.goSolo && b.thisNetHasControl;
    switch (s.type) {
    case kBallista:
    case kArrowTower:
        if (b.tacticsPhase) return false;
        if (b.autoCombat && o.ballista) return true;
        if (!owner || owner->secSkill[kArtillerySkill] == 0) return true;
        if (solo) return true;
        break;
    case kCatapult:
        if (b.tacticsPhase) return false;
        if (b.autoCombat && o.catapult) return true;
        if (!owner) return std::nullopt;  // the skill of a null hero
        if (owner->secSkill[kBallisticsSkill] == 0) return true;
        if (solo) return true;
        break;
    case kFirstAidTent:
        if (b.tacticsPhase) return false;
        if (b.autoCombat && o.firstAidTent) return true;
        if (!owner) return std::nullopt;
        if (owner->secSkill[kFirstAidSkill] == 0) return true;
        if (solo) return true;
        break;
    default:
        if (b.autoCombat && o.autoCreatures) return true;
        if (solo) return true;
        break;
    }
    const int32_t side = ControllingSide(s);
    if (side < 0 || side > 1) return std::nullopt;
    // player == -1 || !game::isHuman(player): setupCombat filled +0x54a4 from the same players.
    return b.playerIds[size_t(side)] == -1 || !b.notAi[size_t(side)];
}

std::optional<bool> IsComputerAction(const Battle& b) {
    if (b.field.hidden) return true;
    if (!ValidSlot(b.currentMonSide, b.currentMonIndex)) return std::nullopt;
    return IsComputerAction(b, StackRef{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)});
}

bool CheckChangeSelector(Battle& b) {
    if (b.field.hidden || !ValidSlot(b.currentMonSide, b.currentMonIndex)) return true;
    const StackRef cur{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
    if (b.activeStack == cur) return true;
    if (b.view && !b.view->UpdateGrid(false, true)) return false;
    b.activeStack = cur;
    BattleStack& s = b.At(cur);
    if (!(s.info.flags & kStackGone) && s.animation != 2) {
        s.animation = 2;
        s.animationFrame = 0;
    }
    if (b.view) b.view->DrawFrame(true, false, false, 0, true, false);
    return true;
}

std::optional<bool> GetControl(Battle& b, CombatSearch& s, const RetreatWorld& w, const PathConstants& k,
                               const CombatContext& c, Random& rng) {
    b.lastCellIndex = -1;
    b.lastCommand = -99;
    if (Shown(b)) b.view->ControlStart();
    if (!CheckChangeSelector(b)) return std::nullopt;
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return std::nullopt;
    const auto human = [&](int32_t k) { return b.playerIds[size_t(k)] >= 0 && b.notAi[size_t(k)] != 0; };
    // game::isHuman of the sides' players (+0x54a4 holds it for each side's player) and isLocalHuman (+0x54a6).
    if (b.options.network && b.playerIds[0] != -1 && b.playerIds[1] != -1 && human(1) &&
        (human(0) || b.playerIds[1] != 0) && human(side) && !b.localHuman[size_t(side)])
        b.thisNetHasControl = 0;
    else
        b.thisNetHasControl = 1;
    if (Shown(b)) b.view->ControlButtons();
    ResetMouse(b);
    b.nextAction = 0;
    return DoSpellAi(b, s, w, k, c, rng);
}

void ResetMouse(Battle& b) {
    if (b.field.hidden) return;
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return;
    const bool human = b.thisNetHasControl && b.playerIds[size_t(side)] >= 0 && b.notAi[size_t(side)];
    if (human) b.lastCellIndex = -1;
    if (Shown(b)) b.view->MouseReset(human);
}

int32_t GridIndex(int32_t x, int32_t y) {
    if (kLeftHero.Contains(x, y)) return kHexAttackerHero;
    if (kRightHero.Contains(x, y)) return kHexDefenderHero;
    if (kMainBuilding.Contains(x, y)) return kHexKeep;
    if (kUpperTower.Contains(x, y)) return kHexUpperTower;
    int32_t px = x - 14;
    const int32_t py = y - 86;
    int32_t row = py / 42;
    if (!(row & 1)) px -= 22;
    int32_t col = px / 44;
    if (px < 0 || px >= 748 || py < 0 || py >= 472) return -1;
    const int32_t depth = py % 42;
    if (depth < 10) {
        const int32_t across = px % 44;
        if (depth < std::abs(across - 22) / 2) {
            --row;
            if (across < 22) {
                if (!(row & 1)) --col;
            } else if (row & 1) {
                ++col;
            }
        }
    }
    if (row < 0 || row >= 11 || col < 0 || col >= kHexColumns) return -1;
    return row * kHexColumns + col;
}

std::optional<int32_t> GetCommand(Battle& b, CombatSearch& s, int32_t hex, const PathConstants& k,
                                  const CombatContext& c) {
    if (hex == -1) return kCommandNone;
    if (b.options.network && b.thisNetHasControl == 0) {
        if (OnField(hex)) return b.field.cellSide[size_t(hex)] >= 0 ? kCommandViewArmy : kCommandHover;
        // The heroes' and the towers' pseudo-hexes (0xfc..0xff from getGridIndex): the original reads
        // m_cells[hex].hasArmy() (m_armySide >= 0; hexcells of 0x70 bytes from combatManager +0x1c4, the side at
        // +0x18) past the 187 cells, i.e. a byte of the stacks' array (army[2][21] at +0x54cc): stack [0][5]'s bytes
        // for these four (uitest8: ours refused).
        if (hex < 0 || hex > 0xff) return std::nullopt;
        constexpr uint32_t kCellsOffset = 0x1c4, kCellSize = 0x70, kCellArmySide = 0x18;
        const uint32_t at = kCellsOffset + uint32_t(hex) * kCellSize + kCellArmySide;
        if (at < kStacksOffset) return std::nullopt;  // the combat manager's own fields: not modelled here
        const uint32_t flat = (at - kStacksOffset) / uint32_t(kBattleStackSize);
        if (flat >= 2u * uint32_t(kStacksPerSide)) return std::nullopt;
        uint8_t bytes[kBattleStackSize] = {};
        StackToBytes(b.stacks[flat / uint32_t(kStacksPerSide)][flat % uint32_t(kStacksPerSide)], bytes);
        const int8_t armySide = int8_t(bytes[(at - kStacksOffset) % uint32_t(kBattleStackSize)]);
        return armySide >= 0 ? kCommandViewArmy : kCommandHover;  // hexcell::hasArmy
    }
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return std::nullopt;
    if (hex == kHexDefenderHero) {
        if (!b.field.heroes[1]) return kCommandNone;
        return side == 1 ? kCommandSpellBook : kCommandViewOtherHero;
    }
    if (hex == kHexAttackerHero) {
        if (!b.field.heroes[0]) return kCommandNone;
        return side == 0 ? kCommandSpellBook : kCommandViewOtherHero;
    }
    if (!ValidSlot(b.currentMonSide, b.currentMonIndex)) return std::nullopt;
    const StackRef self{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
    BattleStack& cur = b.At(self);
    auto tower = [&](int32_t wall) -> std::optional<int32_t> {
        if ((cur.info.flags & kCatapultFlag) && side == 0 && !b.tacticsPhase && *ValidWallTarget(b, wall)) {
            cur.targetIndex = hex;
            cur.targetSide = -1;
            return kCommandBombardWall;
        }
        return kCommandViewTowers;
    };
    if (b.field.siege >= 3 && hex == kHexUpperTower) return tower(0);
    if (b.field.siege >= 2 && hex == kHexKeep) return tower(7);
    if (!OnField(hex) || InvisibleColumn(hex)) return kCommandNone;
    cur.targetSide = -1;
    cur.targetIndex = -1;
    if (b.field.cellSide[size_t(hex)] >= 0 && cur.type != kCatapult) {
        const StackRef t = CellStack(b, hex);
        if (t.Bad()) return std::nullopt;
        const BattleStack& target = b.At(t);
        const int32_t targetSide = target.side;  // getOwningSide
        if (b.tacticsPhase || t == self) return kCommandViewArmy;
        if (cur.type == kFaerieDragon) {
            const std::optional<bool> can = CreatureCanCastAt(b, self, hex, c);
            if (!can) return std::nullopt;
            if (*can) return kCommandCreatureSpell;
        }
        if (targetSide == side) {
            const std::optional<bool> can = CreatureCanCastAt(b, self, hex, c);
            if (!can) return std::nullopt;
            if (*can) return kCommandCreatureSpell;
            if (cur.type == kFirstAidTent && target.healthLost > 0 && !(target.info.flags & kSiegeWeapon))
                return kCommandFirstAid;
            return kCommandViewArmy;
        }
        cur.targetSide = b.field.cellSide[size_t(hex)];
        cur.targetIndex = b.field.cellIndex[size_t(hex)];
        const std::optional<bool> shoots = CanShoot(b, self, StackRef{}, c);
        if (!shoots) return std::nullopt;
        if (*shoots) {
            if (cur.type == kArrowTower) return kCommandShoot;
            if (ShotThroughWall(cur, cur.position, hex, c) || ShotNotOptimal(cur, target, c))
                return kCommandShootPenalty;
            return kCommandShoot;
        }
        const std::optional<bool> path = ValidPath(b, s, self, hex, k);
        if (!path) return std::nullopt;
        if (*path) return cur.type == kBallista ? kCommandShoot : kCommandAttack;
        cur.targetSide = -1;
        cur.targetIndex = -1;
        return kCommandNone;
    }
    if ((cur.info.flags & kCatapultFlag) && b.field.siege > 0 && side == 0 && !b.tacticsPhase) {
        for (int32_t wall = 0; wall < kWallTargetCount; ++wall) {
            if (hex != kWallTargets[size_t(wall)].targetHex) continue;
            if (*ValidWallTarget(b, wall)) {
                cur.targetIndex = hex;
                cur.targetSide = -1;
                return kCommandBombardWall;
            }
            break;
        }
    }
    if (!b.tacticsPhase && (cur.type == kArchangel || cur.type == kPitLord) && cur.info.spellCharges > 0) {
        const std::optional<bool> raise = CreatureCanCastAt(b, self, hex, c);  // canCastResurrect(hex)
        if (!raise) return std::nullopt;
        if (*raise) return kCommandCreatureSpell;
    }
    if (!b.tacticsPhase || !OutsidePlacement(b, cur.side, hex)) {
        const std::optional<bool> seeded =
            SeedCombatPosition(b, s, self, side, cur.info.speed, b.tacticsPhase != 0, -1, k, c);
        if (!seeded) return std::nullopt;
        if (b.availableLeft[size_t(hex)] || b.availableRight[size_t(hex)])
            return (cur.info.flags & kFlyingFlag) ? kCommandFly : kCommandWalk;
    }
    if (hex == kWallTargets[6].targetHex && b.field.siege == 3) return kCommandViewTowers;
    return kCommandNone;
}

std::optional<bool> SetCombatDirections(Battle& b, CombatSearch& s, int32_t hex, const PathConstants& k,
                                        const CombatContext& c) {
    const std::optional<bool> computer = IsComputerAction(b);
    if (!computer) return std::nullopt;
    if (*computer) return false;
    if (!OnField(hex)) return std::nullopt;  // the adjacency table read past its end
    const StackRef self{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
    BattleStack& cur = b.At(self);
    const int32_t oldSide = cur.targetSide, oldSlot = cur.targetIndex;
    cur.targetSide = -1;
    cur.targetIndex = -1;
    if (!SeedCombatPosition(b, s, self, b.currentActiveSide, StackSpeed(cur), false, -1, k, c)) return std::nullopt;
    auto& dirs = b.combatDirections;
    for (int i = 0; i < kAttackAngles; ++i) {
        dirs[0][size_t(i)] = 0;
        dirs[1][size_t(i)] = -1;
    }
    const bool wide = (cur.info.flags & kDoubleWide) != 0;
    // A cell the stack can attack from: reached, fits, not the moat (nor its tail).
    auto usable = [&](int32_t at) -> std::optional<bool> {
        if (!OnField(at)) return std::nullopt;  // the squares or the moat bytes read outside
        if (!b.availableLeft[size_t(at)]) return false;
        const std::optional<bool> fits = CanFit(b, self, at);
        if (!fits) return std::nullopt;
        if (!*fits || s.moat[size_t(at)]) return false;
        if (wide) {
            const int32_t tail = at + OffsetToFront(cur);
            if (!OnField(tail)) return std::nullopt;
            if (s.moat[size_t(tail)]) return false;
        }
        return true;
    };
    for (int32_t angle = 0; angle < kAttackAngles; ++angle) {
        const int32_t targetIndex = angle / 2;
        int32_t firstHex = Neighbour(b, hex, targetIndex);
        if (!OnField(firstHex)) continue;
        std::optional<bool> first = usable(firstHex);
        if (!first) return std::nullopt;
        bool firstValid = *first;
        int32_t group = (targetIndex + 3) % 6;
        if (firstValid) {
            dirs[1][size_t(angle)] = firstHex;
            dirs[0][size_t(angle)] = group + 7;
        }
        if (!wide) continue;
        int32_t secondHex = firstHex - OffsetToFront(cur);
        const std::optional<bool> second = usable(secondHex);
        if (!second) return std::nullopt;
        bool secondValid = *second;
        if (!firstValid && !secondValid) continue;
        dirs[0][size_t(angle)] = group + 7;
        if (targetIndex == 1 || targetIndex == 4) {
            if (secondValid) dirs[1][size_t(angle)] = secondHex;
            continue;
        }
        if (NeedToTurn(cur, targetIndex)) {
            std::swap(firstHex, secondHex);
            std::swap(firstValid, secondValid);
        }
        group = targetIndex >= 2 && targetIndex <= 3 ? 13 : 14;
        if (firstValid && secondValid) {
            if (angle == 5 || angle == 6 || angle == 0 || angle == 11)
                firstValid = false;
            else
                secondValid = false;
        }
        if (firstValid) {
            dirs[1][size_t(angle)] = firstHex;
        } else {
            dirs[1][size_t(angle)] = secondHex;
            dirs[0][size_t(angle)] = group;
        }
    }
    for (int32_t i = 0; i < kAttackAngles; ++i) {
        if (dirs[0][size_t(i)]) continue;
        int32_t closest = kAttackAngles;
        for (int32_t j = 0; j < kAttackAngles; ++j) {
            if (i == j) continue;
            int32_t distance = std::abs(i - j);
            if (distance > 6) distance = 6 - distance;  // the original's wrap-around: negative
            if (dirs[0][size_t(j)] && distance < closest) {
                closest = distance;
                dirs[0][size_t(i)] = dirs[0][size_t(j)];
                dirs[1][size_t(i)] = dirs[1][size_t(j)];
            }
        }
    }
    cur.targetSide = oldSide;
    cur.targetIndex = oldSlot;
    return true;
}

std::optional<bool> CheckSetMouseDirection(Battle& b, int32_t x, int32_t y, int32_t hex) {
    const std::optional<bool> computer = IsComputerAction(b);
    if (!computer) return std::nullopt;
    if (*computer) return false;
    const int32_t row = hex / kHexColumns;
    int32_t dx = x - (hex % kHexColumns - 1) * 44 - 58;
    if (!(row & 1)) dx -= 22;
    dx -= 22;
    int32_t dy = y - 86 - row * 42 - 26;
    int32_t direction = 0;
    if (dx < 0)
        direction = dy < 0 ? 9 : 6;
    else if (dy >= 0)
        direction = 3;
    dx = std::abs(dx);
    dy = std::abs(dy);
    const float slope = dy == 0 ? 100.0f : float(dx) / float(dy);
    if (direction == 0 || direction == 6) {
        if (double(slope) > 1.73)
            direction += 2;
        else if (double(slope) > 0.58)
            ++direction;
    } else {
        if (double(slope) < 0.58)
            direction += 2;
        else if (double(slope) < 1.73)
            ++direction;
    }
    b.lastMoveToIndex = b.combatDirections[1][size_t(direction)];
    if (b.combatDirections[0][size_t(direction)] == b.lastAttackCursor) return false;
    b.lastAttackCursor = b.combatDirections[0][size_t(direction)];
    return true;  // mouseManager::setPointer: drawing
}

std::optional<bool> DoCommand(Battle& b, int32_t command) {
    if (!ValidSlot(b.currentMonSide, b.currentMonIndex)) return std::nullopt;
    const BattleStack& cur = b.At(StackRef{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)});
    switch (command) {
    case kCommandWalk:
    case kCommandFly:
        if (!OnField(b.lastCellIndex)) return std::nullopt;
        b.nextAction = 2;
        b.nextActionGridIndex = b.lastCellIndex;
        if ((cur.info.flags & kDoubleWide) && b.availableRight[size_t(b.lastCellIndex)])
            b.nextActionGridIndex = b.lastCellIndex - OffsetToFront(cur);
        b.nextActionExtra = -1;
        break;
    case kCommandShoot:
    case kCommandShootPenalty:
        b.nextAction = 7;
        b.nextActionGridIndex = b.lastCellIndex;
        b.nextActionExtra = -1;
        break;
    case kCommandCreatureSpell:
        b.nextAction = 10;
        b.nextActionGridIndex = b.lastCellIndex;
        b.nextActionExtra = -1;
        break;
    case kCommandAttack:
        b.nextActionGridIndex = b.lastCellIndex;
        b.nextAction = 6;
        b.nextActionExtra = b.lastMoveToIndex;
        break;
    case kCommandSpellBook:
        if (b.tacticsPhase) break;
        return std::nullopt;  // the spell book and the target: CastHeroSpell
    case kCommandViewTowers:
        ResetMouse(b);  // viewCastleBallista: a window
        break;
    case kCommandViewArmy:
        if (!OnField(b.lastCellIndex)) break;
        ResetMouse(b);  // viewArmy: a window
        break;
    case kCommandBombardWall:
        b.nextAction = 9;
        b.nextActionGridIndex = b.lastCellIndex;
        b.nextActionExtra = -1;
        break;
    case kCommandFirstAid:
        b.nextAction = 11;
        b.nextActionGridIndex = b.lastCellIndex;
        b.nextActionExtra = -1;
        break;
    default:
        break;
    }
    return true;
}

std::optional<bool> ClickCell(Battle& b, CombatSearch& s, int32_t x, int32_t y, const PathConstants& k,
                              const CombatContext& c) {
    const std::optional<bool> computer = IsComputerAction(b);
    if (!computer) return std::nullopt;
    if ((b.autoCombat || b.options.goSolo) && *computer) return true;
    const int32_t hex = GridIndex(x, y);
    if (hex == b.lastCellIndex && hex != -1) {
        if (b.combatCommand == kCommandAttack && !CheckSetMouseDirection(b, x, y, hex)) return std::nullopt;
    } else {
        b.lastCellIndex = hex;
        b.lastCommand = -99;
        const std::optional<int32_t> command = GetCommand(b, s, hex, k, c);
        if (!command) return std::nullopt;
        b.combatCommand = *command;
        b.lastAttackCursor = 6;
        if (b.combatCommand == kCommandAttack) {
            if (!SetCombatDirections(b, s, hex, k, c)) return std::nullopt;
            if (!CheckSetMouseDirection(b, x, y, hex)) return std::nullopt;
        }
    }
    b.lastCommand = b.combatCommand;  // the hint line follows the command
    if (!b.thisNetHasControl) return true;
    return DoCommand(b, b.combatCommand);
}

namespace {

enum : int32_t {
    kQuicksand = 10, kLandMine = 11, kForceField = 12, kFireWall = 13, kEarthquake = 14, kChainLightning = 19,
    kFrostRing = 20, kFireball = 21, kInferno = 22, kMeteorShower = 23, kDispel = 35, kSacrifice = 40,
    kBerserkSpell = 59, kTeleport = 63, kRemoveObstacle = 64, kCloneSpell = 65, kSummonFire = 66, kSummonAir = 69,
};
constexpr int32_t kOrbOfInhibition = 0x7e, kRecantersCloak = 0x53;
constexpr int32_t kCursedGround = 2;  // COMBAT_SPELL_RESTRICTION_NO_CREATURE_SPELLS
// General texts of the spell book's and the cast's messages.
enum : int32_t {
    kTextGarrisonNoMagic = 685, kTextAntiMagicArtifact = 684, kTextCursedGroundLevel = 748,
    kTextArtifactBlocksLevel = 537, kTextNoValidTarget = 186, kTextEarthquakeNoWalls = 183,
    kTextWillNotAffect = 713, kTextSummonLimit = 184, kTextElementalLimit = 539,
};
// The spells initiateSpell aims at a stack or a hex through handleCastSpell (with validity first).
bool AimedSpell(int32_t spell) {
    switch (spell) {
    case 15: case 16: case 17: case 18: case 19: case 24: case 25: case 26: case 27: case 28: case 29: case 30:
    case 31: case 32: case 33: case 34: case 35: case 36: case 37: case 38: case 39: case 41: case 42: case 43:
    case 44: case 45: case 46: case 47: case 48: case 49: case 50: case 51: case 52: case 53: case 54: case 55:
    case 56: case 57: case 58: case 60: case 61: case 62:
        return true;
    default:
        return false;
    }
}

bool Wearing(const game::HeroState* h, int32_t artifact, const CombatContext& c) {
    return h && game::WearsArtifact(*h, artifact, *c.tables);
}

// The modal target loops: each click is a mouse move onto the cell (the handler checks it when it differs from the
// cell it holds) and a left click (taken when the cell held is valid); -1 is a right click. The cell taken, -1 for a
// cancel, nullopt when the clicks ran out or a check was refused.
template <class Valid>
std::optional<int32_t> TargetLoop(const SpellClicks& clicks, size_t& next, TargetDialog kind, Valid valid) {
    if (clicks.dialog) {  // the screen's dialog: its handler took a cell it checked (the same checks), or cancelled
        const std::optional<int32_t> hex = clicks.dialog(kind);
        if (!hex || *hex == -1) return hex;
        const std::optional<bool> ok = valid(*hex);
        if (!ok || !*ok) return std::nullopt;
        return hex;
    }
    int32_t held = -1;
    while (next < clicks.hexes.size()) {
        const int32_t hex = clicks.hexes[next++];
        if (hex == -1) return -1;
        if (hex != held) {
            const std::optional<bool> ok = valid(hex);
            if (!ok) return std::nullopt;
            held = *ok ? hex : -1;
        }
        if (held != -1) return held;
    }
    return std::nullopt;
}

// The two-click casts' handlers (heroWindowManager::doDialog's message handlers; their held cells are statics reset
// on every exit). Each mouse move onto a new cell checks it; the hover's hint line and the pointer are drawing. The
// cell taken, -1 for a cancel (the order 0), nullopt as TargetLoop.

// handleCastTeleport GOG 0x5a3570: the stack to move, a cell validSpellTarget accepts (Teleport, first target).
std::optional<int32_t> HandleCastTeleport(const Battle& b, int32_t mastery, int32_t side, const SpellClicks& clicks,
                                          size_t& next, const CombatContext& c) {
    // not ported: spellTargetMessage GOG 0x5a8690, displayFailureReason GOG 0x5a2c60, the pointer and the highlighter — the hover's
    // hint line (drawing).
    return TargetLoop(clicks, next, TargetDialog::kTeleport, [&](int32_t hex) {
        return ValidSpellTarget(b, kTeleport, mastery, hex, side, true, 0, c);
    });
}
// handleGetTeleportDestination GOG 0x5a37d0: the destination, a cell isValidTeleport accepts for the source stack.
std::optional<int32_t> HandleGetTeleportDestination(const Battle& b, StackRef source, const SpellClicks& clicks,
                                                    size_t& next, const CombatContext& c) {
    // not ported: spellTargetMessage GOG 0x5a8690, combatMessage GOG 0x472e90, the pointer and the highlighter — the hover's
    // hint line (drawing).
    return TargetLoop(clicks, next, TargetDialog::kTeleportDestination,
                      [&](int32_t hex) { return ValidTeleport(b, source, hex, c); });
}
// handleSacrificeBeneficiary GOG 0x5a2d00: the stack to raise, a cell validSpellTarget accepts (Sacrifice, first
// target: a resurrection target).
std::optional<int32_t> HandleSacrificeBeneficiary(const Battle& b, int32_t mastery, int32_t side,
                                                  const SpellClicks& clicks, size_t& next, const CombatContext& c) {
    // not ported: spellTargetMessage GOG 0x5a8690, displayFailureReason GOG 0x5a2c60, the pointer and the highlighter — the hover's
    // hint line (drawing).
    return TargetLoop(clicks, next, TargetDialog::kSacrificeBeneficiary, [&](int32_t hex) {
        return ValidSpellTarget(b, kSacrifice, mastery, hex, side, true, 0, c);
    });
}
// handleCastSacrifice GOG 0x5a2e90: the victim, a cell validSpellTarget accepts (Sacrifice, second target) whose stack
// is not the beneficiary cell's (m_cells[nextActionGridIndex].getArmy(): null for a corpse).
std::optional<int32_t> HandleCastSacrifice(const Battle& b, int32_t mastery, int32_t side, StackRef beneficiary,
                                           const SpellClicks& clicks, size_t& next, const CombatContext& c) {
    // not ported: spellTargetMessage GOG 0x5a8690, displayFailureReason GOG 0x5a2c60, the pointer and the highlighter — the hover's
    // hint line (drawing).
    return TargetLoop(clicks, next, TargetDialog::kSacrifice, [&](int32_t hex) -> std::optional<bool> {
        const std::optional<bool> ok = ValidSpellTarget(b, kSacrifice, mastery, hex, side, false, 0, c);
        if (!ok || !*ok) return ok;
        const StackRef t = CellStack(b, hex);
        if (t.Bad()) return std::nullopt;
        return t != beneficiary;
    });
}

}  // namespace

// clearAreaHighlights (handleCastSpell's accept and cancel): army::setInsideAreaEffect(0) of every stack not gone —
// the area highlight (+0x4f1) cleared and the stack marked for a redraw when it was set. false: a redraw mark outside
// the arrays.
bool ClearAreaHighlights(Battle& b) {
    for (int side = 0; side < 2; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)] && i < kStacksPerSide; ++i) {
            BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            if ((s.info.flags & kStackGone) || s.highlightContour == 0) continue;
            s.highlightContour = 0;
            if (!MarkRedraw(b, s.side, s.sideIndex)) return false;
        }
    return true;
}


std::optional<bool> SpellBookOpens(const Battle& b, DialogAnswers* log, const CombatContext& c) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return std::nullopt;
    const game::HeroState* hero = b.field.heroes[size_t(side)];
    if (!hero) return false;
    if (b.spellsCast[size_t(side)] && !b.debugFlags[0]) return false;
    if (!log) return std::nullopt;
    if (b.antiMagicGarrison) {
        log->Tell(kTextGarrisonNoMagic);
        return false;
    }
    for (int k = 0; k < 2; ++k)
        if (Wearing(b.field.heroes[size_t(k)], kOrbOfInhibition, c)) {
            log->Tell(kTextAntiMagicArtifact);
            return false;
        }
    return true;
}

int32_t SpellBlockerHero(const Battle& b, bool recantersCloak, const CombatContext& c) {
    for (int k = 0; k < 2; ++k)
        if (Wearing(b.field.heroes[size_t(k)], recantersCloak ? kRecantersCloak : kOrbOfInhibition, c)) return k;
    return -1;
}

std::optional<int32_t> ViewSpells(const Battle& b, int32_t chosen, DialogAnswers* log, const CombatContext& c) {
    const std::optional<bool> opens = SpellBookOpens(b, log, c);
    if (!opens) return std::nullopt;
    if (!*opens) return -1;
    if (chosen == -1) return -1;  // the book closed
    if (chosen < 0 || size_t(chosen) >= c.spells->size()) return std::nullopt;
    const int32_t level = (*c.spells)[size_t(chosen)].level;
    if (level > 1 && b.field.specialTerrain == kCursedGround) {
        log->Tell(kTextCursedGroundLevel);
        return -1;
    }
    if (level > 2)
        for (int k = 0; k < 2; ++k)
            if (Wearing(b.field.heroes[size_t(k)], kRecantersCloak, c)) {
                log->Tell(kTextArtifactBlocksLevel);
                return -1;
            }
    return chosen;
}

std::optional<bool> InitiateSpell(Battle& b, int32_t spell, bool creatureSpell, const SpellClicks& clicks,
                                  DialogAnswers* log, const CombatContext& c, Random& rng) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return std::nullopt;
    if (b.spellsCast[size_t(side)] && !b.debugFlags[0]) return false;
    if (spell == -1) return false;
    if (spell < 0 || spell >= kSpellSlots || !log) return std::nullopt;
    b.nextAction = 0;
    b.nextActionExtra = b.nextActionGridIndex = b.nextActionGridIndex2 = -1;
    const game::HeroState* hero = b.field.heroes[size_t(side)];
    // getSpellLevel of the side's hero even when it has none (a faerie dragon's F in a hero-less garrison): the magic
    // terrain's schools answer before the hero is read (uitest21); otherwise the original reads the null hero.
    const std::optional<int32_t> level = hero ? adv::SpellExpertise(*hero, spell, b.field.specialTerrain, *c.tables)
                                              : adv::SpellExpertiseWithoutHero(spell, b.field.specialTerrain, *c.tables);
    if (!level) return std::nullopt;
    const int32_t mastery = *level;
    // updateSpellTarget GOG 0x59f700 reads the level again, 0 (none) without a hero (0x59f748), and takes the creature
    // flag from the order (10).
    const int32_t hoverMastery = hero ? mastery : 0;
    const int32_t order = creatureSpell ? 10 : 1;
    size_t next = 0;
    auto order1 = [&]() {
        b.nextAction = 1;
        b.nextActionExtra = spell;
    };
    // updateSpellTarget's check of a cell (handleCastSpell). not ported: markAreaHighlights GOG 0x59f8a0 — the area
    // spells' hover marks (army::setInsideAreaEffect's +0x4f1, the redraw marks and the stacks' fidget/wait frames by
    // their sprites, the mouse grid): drawing state, cleared again by clearAreaHighlights on the accept or cancel.
    auto spellCell = [&](int32_t hex) -> std::optional<bool> {
        if (hex < 0 || hex >= kHexCount) return false;  // validHex inside validSpellTarget (and the edge columns)
        if (hex % kHexColumns == 0 || hex % kHexColumns == kHexColumns - 1) return false;
        const std::optional<bool> ok = ValidSpellTarget(b, spell, hoverMastery, hex, side, true, b.nextAction == 10, c);
        if (!ok) return std::nullopt;
        if (!*ok) return false;
        if (spell != kChainLightning) return true;
        const StackRef t = CellStack(b, hex);
        if (t.Bad()) return std::nullopt;
        return t.Null() || b.At(t).side != side;
    };
    auto cancelled = [&](const std::optional<int32_t>& cell) -> std::optional<bool> {
        if (!cell) return std::nullopt;
        if (*cell == -1) b.nextAction = 0;
        return true;
    };
    auto hasTarget = [&](bool first) -> std::optional<bool> {
        return HasValidSpellTarget(b, spell, mastery, side, first, 0, c);
    };
    switch (spell) {
    case kQuicksand:
        order1();
        return true;
    case kLandMine:
        if (b.onNativeTerrain[size_t(1 - side)]) {
            log->Tell(kTextNoValidTarget);
            return true;
        }
        order1();
        return true;
    case kEarthquake:
        if (b.field.siege <= 0) {
            log->Tell(kTextEarthquakeNoWalls);
            return true;
        }
        order1();
        return true;
    case kFrostRing:
    case kFireball:
    case kInferno:
    case kMeteorShower:
    case kBerserkSpell: {
        b.nextAction = order;
        b.nextActionExtra = spell;
        const std::optional<int32_t> cell = TargetLoop(clicks, next, TargetDialog::kArea, spellCell);
        if (cell && *cell != -1) b.nextActionGridIndex = *cell;
        if (cell && !ClearAreaHighlights(b)) return std::nullopt;
        return cancelled(cell);
    }
    case kForceField:
    case kFireWall: {
        order1();
        const std::optional<int32_t> cell = TargetLoop(clicks, next, TargetDialog::kWall, [&](int32_t hex) {
            return ValidSpellTarget(b, spell, mastery, hex, side, true, 0, c);
        });
        if (cell && *cell != -1) b.nextActionGridIndex = *cell;
        return cancelled(cell);
    }
    case kTeleport: {
        const std::optional<bool> any = hasTarget(true);
        if (!any) return std::nullopt;
        if (!*any) {
            log->Tell(kTextNoValidTarget);
            return true;
        }
        order1();
        const std::optional<int32_t> cell = HandleCastTeleport(b, mastery, side, clicks, next, c);
        if (!cell) return std::nullopt;
        if (*cell == -1) return cancelled(cell);
        b.nextActionGridIndex = *cell;
        const StackRef source = CellStack(b, *cell);
        if (source.Bad() || source.Null()) return std::nullopt;
        const std::optional<int32_t> dest = HandleGetTeleportDestination(b, source, clicks, next, c);
        if (dest && *dest != -1) b.nextActionGridIndex2 = *dest;
        return cancelled(dest);
    }
    case kSacrifice: {
        for (bool first : {true, false}) {
            const std::optional<bool> any = hasTarget(first);
            if (!any) return std::nullopt;
            if (!*any) {
                log->Tell(kTextNoValidTarget);
                return true;
            }
        }
        order1();
        const std::optional<int32_t> raised = HandleSacrificeBeneficiary(b, mastery, side, clicks, next, c);
        if (!raised) return std::nullopt;
        if (*raised == -1) return cancelled(raised);
        b.nextActionGridIndex = *raised;
        const StackRef beneficiary = CellStack(b, *raised);
        if (beneficiary.Bad()) return std::nullopt;
        const std::optional<int32_t> victim = HandleCastSacrifice(b, mastery, side, beneficiary, clicks, next, c);
        if (victim && *victim != -1) b.nextActionGridIndex2 = *victim;
        return cancelled(victim);
    }
    case kRemoveObstacle:
    case kCloneSpell: {
        if (spell == kCloneSpell && b.stackCount[size_t(side)] >= 20) {
            log->Tell(kTextSummonLimit);
            return true;
        }
        const std::optional<bool> any = hasTarget(true);
        if (!any) return std::nullopt;
        if (!*any) {
            log->Tell(spell == kRemoveObstacle ? kTextWillNotAffect : kTextNoValidTarget);
            return true;
        }
        order1();
        const std::optional<int32_t> cell = TargetLoop(clicks, next, TargetDialog::kCastSpell, spellCell);
        if (cell && *cell != -1) b.nextActionGridIndex = *cell;
        if (cell && !ClearAreaHighlights(b)) return std::nullopt;
        return cancelled(cell);
    }
    default:
        break;
    }
    if (spell >= kSummonFire && spell <= kSummonAir) {
        // combatManager::ableToSummonElemental GOG 0x5a93a0: fewer than 20 stacks, and no elemental summoned yet or the
        // same kind.
        const int32_t type = ElementalType(spell);
        if (b.stackCount[size_t(side)] < 20 &&
            (b.summonedElemental[size_t(side)] == -1 || b.summonedElemental[size_t(side)] == type)) {
            order1();
        } else {
            log->Tell(kTextElementalLimit);
        }
        return true;
    }
    if (!AimedSpell(spell)) return true;
    const std::optional<bool> any = HasValidSpellTarget(b, spell, mastery, side, true, 0, c);
    if (!any) return std::nullopt;
    if (!*any) {
        log->Tell(kTextNoValidTarget);
        return true;
    }
    b.nextAction = order;
    b.nextActionExtra = spell;
    if (!SingleTarget((*c.spells)[size_t(spell)], mastery)) return true;
    const std::optional<int32_t> cell = TargetLoop(clicks, next, TargetDialog::kSingleArmy, spellCell);
    if (!cell || !ClearAreaHighlights(b)) return std::nullopt;
    if (*cell == -1) return cancelled(cell);
    b.nextActionGridIndex = *cell;
    // The enemy's Magic Mirror may turn the spell onto a random stack of the caster's.
    const std::optional<StackRef> target = FindSpellTarget(b, spell, side, *cell, true, 0, c);
    if (!target) return std::nullopt;
    if (target->Null() || spell == kDispel) return true;
    const BattleStack& t = b.At(*target);
    if (t.side == side || (t.info.flags & kStackGone)) return true;
    if (MagicMirrorChance(t, c) < rng.Range(1, 100)) return true;
    // TPickANumber(0, count - 1): ranks among the numbers not drawn yet, until a stack not gone nor an arrow tower.
    const int32_t count = b.stackCount[size_t(side)];
    std::vector<uint8_t> drawn(size_t(count > 0 ? count : 0), 0);
    int32_t left = count, picked = -1;
    for (;;) {
        if (left <= 0) {
            picked = -1;
            break;
        }
        int32_t skip = rng.Range(0, left - 1);
        size_t idx = 0;
        for (;; ++idx) {
            if (!drawn[idx]) {
                if (skip == 0) break;
                --skip;
            }
        }
        drawn[idx] = 1;
        --left;
        picked = int32_t(idx);
        const BattleStack& s = b.stacks[size_t(side)][idx];
        if (!(s.info.flags & kStackGone) && s.type != kArrowTower) break;
    }
    if (picked < 0) return std::nullopt;  // army[side][-1]: a read before the array
    b.nextActionGridIndex2 = b.stacks[size_t(side)][size_t(picked)].position;
    return true;
}

bool FinishCreaturePlacement(Battle& b) {
    if (!b.tacticsPhase) return false;
    b.tacticsPhase = 0;
    b.currentMonSide = 1;
    b.currentMonIndex = 0;
    b.turnNumber = 0;
    return true;  // the window's endPlacementPhase is drawing; resetRound follows
}

std::optional<ButtonEffect> PressButton(Battle& b, int32_t button, ButtonInputs& in, const CombatContext& c) {
    if (!b.thisNetHasControl) return ButtonEffect::None;
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return std::nullopt;
    switch (button) {
    case kButtonAutoCombat:
        b.autoCombat = !b.autoCombat;
        return b.autoCombat ? ButtonEffect::GetControl : ButtonEffect::None;
    case kButtonDefend:
        b.nextAction = 3;
        return ButtonEffect::None;
    case kButtonOptions:
        return ButtonEffect::None;  // combatSystemOptions: a window
    case kButtonCastSpell:
        if (!b.field.heroes[size_t(side)]) {
            if (in.answers) in.answers->Tell(kTextNoHeroForSpell);
            return ButtonEffect::None;
        }
        return std::nullopt;  // the spell book and the target: CastHeroSpell
    case kButtonRetreat: {
        if (!in.answers) return std::nullopt;
        const std::optional<bool> yes = in.answers->Ask(kTextRetreatPrompt);
        if (!yes) return std::nullopt;
        if (*yes) b.nextAction = 4;
        ResetMouse(b);
        return ButtonEffect::None;
    }
    case kButtonSurrender: {
        // doSurrender: the cost (the side's hero's factor), the offer names the other hero.
        if (!in.answers || !in.surrenderCost || !b.field.heroes[size_t(side)] || !b.field.heroes[size_t(1 - side)])
            return std::nullopt;
        const std::optional<int32_t> cost = SurrenderCost(b, c);
        if (!cost) return std::nullopt;
        *in.surrenderCost = *cost;
        const std::optional<bool> yes = in.answers->Ask(kTextSurrenderOffer);
        if (!yes) return std::nullopt;
        if (*yes) {
            const int32_t player = b.playerIds[size_t(side)];
            if (!in.gold || player < 0 || player > 7) return std::nullopt;
            if ((*in.gold)[size_t(player)] < *in.surrenderCost) {
                in.answers->Tell(kTextNotEnoughGold);
            } else {
                b.nextAction = 5;
                b.nextActionExtra = *in.surrenderCost;
            }
        }
        ResetMouse(b);
        return ButtonEffect::None;
    }
    case kButtonWait:
    case kButtonPlacementWait:
        b.nextAction = 8;
        return ButtonEffect::None;
    case kButtonEndPlacement:
        b.activeStack = StackRef{};
        FinishCreaturePlacement(b);
        return ButtonEffect::EndPlacement;
    default:
        return ButtonEffect::None;
    }
}

}  // namespace h3::combat
