#include "h3/combat/battle.h"
#include "h3/core/refusal.h"

#include <cstring>
#include <optional>

namespace h3::combat {

namespace {

// A double-wide stack's attack directions: the 6 hex sides and 6, 7 (its two ends).
constexpr int32_t kWideDirections = 8;
// Bits 6 and 7 of an attack mask: the two ends, never valid for a single-hex stack.
constexpr uint32_t kWideEndDirectionBits = 0xc0u;
// The castle's tower stacks' positions and their redraw marks (+0x2c..0x2e: turretAnimation[keep, lower, upper]).
constexpr int32_t kLowerTowerHex = 0xfb, kKeepHex = 0xfe, kUpperTowerHex = 0xff;
constexpr size_t kRedrawKeep = 0x2c, kRedrawLowerTower = 0x2d, kRedrawUpperTower = 0x2e;

// A cast rather than Raw(): a call here (Wears is inlined into its callers) could change MSVC's inlining.
bool Wears(const game::HeroState& h, ArtifactId artifact, const CombatContext& c) {
    return game::WearsArtifact(h, static_cast<int32_t>(artifact), *c.tables);
}

bool OnGrid(int32_t hex) { return hex >= 0 && hex < kHexCount; }

// The stack at flat index side * 21 + index of army[2][21] (nullptr outside the array).
const BattleStack* Flat(const Battle& b, int32_t flat) {
    if (flat < 0 || flat >= kSides * kStacksPerSide) return nullptr;
    return &b.stacks[size_t(flat / kStacksPerSide)][size_t(flat % kStacksPerSide)];
}

bool Contains(const std::vector<StackRef>& v, StackRef r) {
    for (const StackRef& x : v)
        if (x == r) return true;
    return false;
}

}  // namespace

AttackExeData AttackExeData::Rus() {
    AttackExeData d;
    d.circleIndex = 0x65f8a8;
    d.circleDir = 0x65f8c8;
    d.resistance = 0x63da28;
    d.luck = 0x63d978;
    d.morale = 0x63d988;
    return d;
}

bool LoadAttackConstants(const res::ExeImage& exe, const AttackExeData& d, AttackConstants& out) {
    auto read = [&](uint32_t va, void* dst, size_t size) {
        const uint8_t* p = exe.At(va, size);
        if (!p) return false;
        std::memcpy(dst, p, size);
        return true;
    };
    return read(d.circleIndex, out.circleIndex, sizeof out.circleIndex) &&
           read(d.circleDir, out.circleDir, sizeof out.circleDir) &&
           read(d.resistance - 128 * 4, out.resistance, sizeof out.resistance) &&
           read(d.luck - 128 * 4, out.luck, sizeof out.luck) && read(d.morale - 128 * 4, out.morale, sizeof out.morale);
}

// combatManager::setupAdjacencyArray 0x463c80 (0x464230).
void SetupAdjacency(Battle& b) {
    for (int32_t hex = 0; hex < kHexCount; ++hex) {
        const int32_t row = hex / kHexColumns, col = hex % kHexColumns;
        const bool even = (row & 1) == 0;
        for (int32_t d = 0; d < kHexDirections; ++d) {
            int16_t& out = b.adjacency[size_t(hex * kHexDirections + d)];
            // The edge columns only get the neighbours on their inner side (column 0: 0..2, column 16: 3..5).
            if ((col == 0 && d >= 3) || (col == kHexColumns - 1 && d < 3)) {
                out = -1;
                continue;
            }
            int32_t n = 0;
            switch (d) {
            case 0: n = even ? hex - (kHexColumns - 1) : hex - kHexColumns; break;
            case 1: n = hex + 1; break;
            case 2: n = even ? hex + (kHexColumns + 1) : hex + kHexColumns; break;
            case 3: n = even ? hex + kHexColumns : hex + (kHexColumns - 1); break;
            case 4: n = hex - 1; break;
            default: n = even ? hex - kHexColumns : hex - (kHexColumns + 1); break;
            }
            out = (n < 0 || n >= kHexCount || n % kHexColumns == 0 || n % kHexColumns == kHexColumns - 1)
                      ? int16_t(-1)
                      : int16_t(n);
        }
    }
}

namespace {
// The direction mapping of directions 6 and 7 by orientation (getAdjacentHex, HexRelativePosition, validAttack's
// single-hex branch): 6 -> 5 (orientation 1) or 0; 7 -> 3 or 2.
int32_t MapDirection(int32_t dir, int32_t orientation) {
    if (dir == 6) return orientation == 1 ? 5 : 0;
    if (dir == 7) return orientation == 1 ? 3 : 2;
    return dir;
}
// The table read as the two functions below read it: no check of the direction. getAttackDirection's -1 (the stacks do
// not touch) gives the last neighbour of the hex before; HD+'s berserkAttack leads there in ordinary battles. Refused
// only outside the table.
std::optional<int32_t> NeighbourUnchecked(const Battle& b, int32_t hex, int32_t slot) {
    const int32_t at = hex * kHexDirections + slot;
    if (at < 0 || at >= int32_t(b.adjacency.size())) return H3_REFUSED;
    return b.adjacency[size_t(at)];
}
}  // namespace

// army::getAdjacentHex 0x5242e0 (0x524120).
std::optional<int32_t> AdjacentHex(const BattleStack& s, const Battle& b, int32_t hex, int32_t dir) {
    if (s.info.flags & kDoubleWide) {
        if (s.orientation == 0) {
            if (dir >= 3) --hex;
        } else if ((dir >= 0 && dir <= 2) || dir >= 6) {
            ++hex;
        }
    }
    if (!OnGrid(hex)) return -1;
    return NeighbourUnchecked(b, hex, MapDirection(dir, s.orientation));
}

// army::getAdjacentCellIndex [HexRelativePosition] 0x524280 (0x5240c0).
std::optional<int32_t> RelativeHex(const BattleStack& s, const Battle& b, int32_t hex, int32_t dir) {
    if (!OnGrid(hex)) return -1;
    return NeighbourUnchecked(b, hex, MapDirection(dir, s.orientation));
}

// getAdjacentCellIndexNoArmy 0x524370 (0x5241b0).
std::optional<int32_t> AdjacentHexNoArmy(const Battle& b, int32_t hex, int32_t dir) {
    if (!OnGrid(hex)) return -1;
    const int32_t slot = dir == 6 ? 5 : dir == 7 ? 3 : dir;
    if (slot < 0 || slot >= kHexDirections) return H3_REFUSED;
    return Neighbour(b, hex, slot);
}

// combatManager::isAdjacent 0x4670a0 (0x467650).
bool HexesAdjacent(const Battle& b, int32_t a, int32_t c) {
    if (!OnGrid(a) || !OnGrid(c)) return false;
    for (int32_t d = 0; d < kHexDirections; ++d)
        if (Neighbour(b, a, d) == c) return true;
    return false;
}

// hexcell::getArmy 0x4e7230 (0x4e6f10): &army[0][0] + side * 21 + index.
StackRef CellStack(const Battle& b, int32_t hex) {
    return StackOf(b.field.cellSide[size_t(hex)], b.field.cellIndex[size_t(hex)]);
}

StackRef StackOf(int8_t side, int8_t slot) {
    StackRef r;
    if (side < 0) return r;
    const int32_t flat = side * kStacksPerSide + slot;
    if (flat < 0 || flat >= kSides * kStacksPerSide) {
        r.side = kBadSide;
        return r;
    }
    r.side = int8_t(flat / kStacksPerSide);
    r.index = int8_t(flat % kStacksPerSide);
    return r;
}

std::optional<int8_t> DeadRowByte(const Battle& b, int32_t hex, int32_t row, int32_t i) {
    if (i < 0) return std::nullopt;
    const int64_t at = int64_t(row) * kDeadPerHex + i;  // from +0x20
    const DeadList& d = b.dead[size_t(hex)];
    if (at < kDeadPerHex) return d.side[size_t(at)];
    if (at < 2 * kDeadPerHex) return d.index[size_t(at - kDeadPerHex)];
    if (at < 3 * kDeadPerHex) return d.second[size_t(at - 2 * kDeadPerHex)];
    switch (at - 3 * kDeadPerHex) {
    case 0: return int8_t(b.availableLeft[size_t(hex)]);     // +0x4a
    case 1: return int8_t(b.availableRight[size_t(hex)]);    // +0x4b
    case 2: return int8_t(b.mouseShaded[size_t(hex)]);       // +0x4c
    case 3: return b.backgroundOffset[size_t(hex)];          // +0x4d
    default: return std::nullopt;
    }
}

StackRef DeadStack(int32_t side, int32_t slot) {
    StackRef r;
    const int32_t flat = side * kStacksPerSide + slot;
    if (flat < 0 || flat >= kSides * kStacksPerSide) {
        r.side = kBadSide;
        return r;
    }
    r.side = int8_t(flat / kStacksPerSide);
    r.index = int8_t(flat % kStacksPerSide);
    return r;
}

// army::isEnemy 0x4425a0 (0x442e20).
bool IsEnemy(const BattleStack& s, StackRef self, StackRef other, const Battle& b) {
    if (other.Null() || other == self) return false;
    const BattleStack& o = b.At(other);
    if (s.spellDuration[kSpellBerserk] != 0 || o.spellDuration[kSpellBerserk] != 0) return true;
    return ControllingSide(s) != o.side;
}

bool StackIsAdjacent(const Battle& b, const BattleStack& s, int32_t hex) {
    if (HexesAdjacent(b, s.position, hex)) return true;
    return (s.info.flags & kDoubleWide) && HexesAdjacent(b, SecondHex(s), hex);
}

// combatManager::enemyIsAdjacent 0x4691e0 (0x469790).
std::optional<bool> EnemyAdjacentToHex(const Battle& b, StackRef self, int32_t hex, StackRef except) {
    if (!OnGrid(hex)) return H3_REFUSED;
    const BattleStack& s = b.At(self);
    for (int32_t d = 0; d < kHexDirections; ++d) {
        const int32_t n = Neighbour(b, hex, d);
        if (n < 0) continue;
        const StackRef o = CellStack(b, n);
        if (o.Bad()) return H3_REFUSED;
        if (IsEnemy(s, self, o, b) && o != except) return true;
    }
    return false;
}

// army::enemyIsAdjacent 0x442710 (0x442f90).
std::optional<bool> EnemyAdjacent(const Battle& b, StackRef self, StackRef except) {
    const BattleStack& s = b.At(self);
    const std::optional<bool> a = EnemyAdjacentToHex(b, self, s.position, except);
    if (!a || *a) return a;
    if (!(s.info.flags & kDoubleWide)) return false;
    return EnemyAdjacentToHex(b, self, SecondHex(s), except);
}

// army::canShoot 0x442610 (0x442e90).
std::optional<bool> CanShoot(const Battle& b, StackRef self, StackRef except, const CombatContext& c) {
    const BattleStack& s = b.At(self);
    if (IsCreature(s, CreatureId::Ballista) || s.type == kArrowTower) return true;
    if (!(s.info.flags & kShooter) || s.info.shots <= 0) return false;
    const game::HeroState* h = Controller(s, b.field);
    if (!h || !Wears(*h, ArtifactId::BowOfTheSharpshooter, c)) {  // it lets a stack shoot next to enemies
        std::optional<bool> adj = EnemyAdjacentToHex(b, self, s.position, except);
        if (!adj) return H3_REFUSED;
        if (*adj) return false;
        if (s.info.flags & kDoubleWide) {
            adj = EnemyAdjacentToHex(b, self, SecondHex(s), except);
            if (!adj) return H3_REFUSED;
            if (*adj) return false;
        }
    }
    if (s.spellDuration[kSpellForgetfulness] != 0 && s.forgetfulnessLevel >= Raw(SecondarySkillLevel::Advanced))
        return false;
    return true;
}

// army::isIncapacitated 0x41f500 (0x41f430).
bool Incapacitated(const BattleStack& s) {
    return s.spellDuration[kSpellBlind] != 0 || s.spellDuration[kSpellStoneGaze] != 0 ||
           s.spellDuration[kSpellParalyze] != 0;
}

// army::validAttack 0x5240a0 (0x523ee0).
std::optional<bool> ValidAttack(const Battle& b, StackRef self, int32_t hex, int32_t dir, int32_t mode, int32_t target,
                                int32_t* cell) {
    if (!OnGrid(hex)) return false;
    const BattleStack& s = b.At(self);
    int32_t n = 0;
    if (s.info.flags & kDoubleWide) {
        if (dir == 6 || dir == 7) {
            // Note the double-wide mapping: direction 6 is 0 with orientation 1 (5 otherwise), 7 is 2 or 3.
            const int32_t slot = dir == 6 ? (s.orientation != 0 ? 0 : 5) : (s.orientation != 0 ? 2 : 3);
            n = Neighbour(b, hex, slot);
        } else {
            int32_t from = hex;
            if (s.orientation == 0) {
                if (dir >= 3) from = Neighbour(b, hex, 4);
            } else if (s.orientation == 1 && dir <= 2) {
                from = Neighbour(b, hex, 1);
            }
            if (from == -1) return false;  // the cell is not written
            if (!OnGrid(from)) {
                n = -1;
            } else {
                if (dir < 0 || dir >= kHexDirections) return H3_REFUSED;
                n = Neighbour(b, from, dir);
            }
        }
    } else {
        const int32_t slot = MapDirection(dir, s.orientation);
        if (slot < 0 || slot >= kHexDirections) return H3_REFUSED;
        n = Neighbour(b, hex, slot);
    }
    if (cell) *cell = n;
    if (!OnGrid(n) || (target != -1 && n != target)) return false;
    const int8_t side = b.field.cellSide[size_t(n)];
    switch (mode) {
    case 0:
        return side == s.targetSide && b.field.cellIndex[size_t(n)] == s.targetIndex;
    case 1: {
        if (side < 0) return false;
        const StackRef o = CellStack(b, n);
        if (o.Bad()) return H3_REFUSED;
        return IsEnemy(s, self, o, b);
    }
    case 2:
        return side >= 0;
    default:
        return false;
    }
}

// army::getAttackMask 0x524010 (0x523e50).
std::optional<uint32_t> AttackMask(const Battle& b, StackRef self, int32_t hex, int32_t mode, int32_t target) {
    const bool wide = (b.At(self).info.flags & kDoubleWide) != 0;
    uint32_t mask = wide ? 0u : kWideEndDirectionBits;
    const int32_t n = wide ? kWideDirections : kHexDirections;
    for (int32_t d = 0; d < n; ++d) {
        const std::optional<bool> v = ValidAttack(b, self, hex, d, mode, target);
        if (!v) return H3_REFUSED;
        if (!*v) mask |= 1u << d;
    }
    return mask;
}

// army::getAttackDirection(hex, target, targetHex) 0x445560 (0x445de0).
std::optional<int32_t> DirectionToHex(const Battle& b, const BattleStack& s, int32_t hex, const BattleStack& target,
                                      int32_t targetHex) {
    const int32_t other =
        (target.info.flags & kDoubleWide) ? targetHex + (target.orientation != 0 ? 1 : -1) : targetHex;
    for (int32_t d = 0; d < kWideDirections; ++d) {
        if (d >= kHexDirections && !(s.info.flags & kDoubleWide)) continue;
        const std::optional<int32_t> n = AdjacentHex(s, b, hex, d);
        if (!n) return H3_REFUSED;
        if (*n == targetHex || *n == other) return d;
    }
    return -1;
}

// army::getAttackDirection(hex, target) 0x4455d0 (0x445e50).
std::optional<int32_t> DirectionToStack(const Battle& b, const BattleStack& s, int32_t hex, StackRef target) {
    int32_t found = -1;
    for (int32_t d = 0; d < kWideDirections; ++d) {
        if (d >= kHexDirections && !(s.info.flags & kDoubleWide)) continue;
        const std::optional<int32_t> n = AdjacentHex(s, b, hex, d);
        if (!n) return H3_REFUSED;
        if (!OnGrid(*n)) continue;
        const StackRef o = CellStack(b, *n);
        if (o.Bad()) return H3_REFUSED;
        if (o != target) continue;
        if (d > kHexDirections - 1 || (s.orientation == 0) == (d >= 3)) return d;
        if (found == -1) found = d;
    }
    return found;
}

// army::turn 0x446440 (0x446cc0) without the animation.
// drawing only: army::playAnimation GOG 0x446940 - the turn's frames: TurnShown plays them (BattleView::PlayAnimation)
// around this.
bool TurnStack(Battle& b, StackRef self) {
    BattleStack& s = b.At(self);
    auto& second = b.field.cellSecondHex;
    if (s.orientation == 0) {
        s.orientation = 1;
        if (s.info.flags & kDoubleWide) {
            const int32_t p = s.position - 1;
            if (!OnGrid(p) || !OnGrid(p + 1)) return false;
            s.position = p;
            second[size_t(p)] = 0;
            second[size_t(p + 1)] = 1;
        }
    } else {
        s.orientation = 0;
        if (s.info.flags & kDoubleWide) {
            const int32_t p = s.position + 1;
            if (!OnGrid(p) || !OnGrid(p - 1)) return false;
            s.position = p;
            second[size_t(p)] = 1;
            second[size_t(p - 1)] = 0;
        }
    }
    return true;
}

// combatManager::resetHitByCreature 0x465bc0 (0x466170): stacks 0..19 of each side.
void ResetHitByCreature(Battle& b) {
    for (auto& side : b.stacks)
        for (int i = 0; i < kSideStacks; ++i) side[size_t(i)].hitThisAttack = 0;
}

// combatManager::resetLimitCreature 0x493290 (0x4934e0).
void ResetLimitCreature(Battle& b) {
    b.redraw.fill(0);
    if (Shown(b)) b.view->NullExtent();
}

std::optional<uint8_t> OffGridCellByte(const Battle& b, int32_t hex, uint32_t field) {
    constexpr int64_t kCellsOffset = 0x1c4, kCellSize = 0x70;
    if (hex >= 0 && hex < kHexCount) return std::nullopt;
    const int64_t at = kCellsOffset + int64_t(hex) * kCellSize + int64_t(field);
    if (at < int64_t(kStacksOffset)) return std::nullopt;
    const int64_t flat = (at - int64_t(kStacksOffset)) / int64_t(kBattleStackSize);
    if (flat >= int64_t(kSides) * int64_t(kStacksPerSide)) return std::nullopt;
    const uint32_t offset = uint32_t((at - int64_t(kStacksOffset)) % int64_t(kBattleStackSize));
    if ((offset >= kSpellQueueOffset && offset < kSpellQueueOffset + kSpellQueueSize) ||
        (offset >= kStackVectorsOffset && offset < kStackVectorsOffset + kStackVectorsSize))
        return std::nullopt;  // the containers' heap pointers
    uint8_t bytes[kBattleStackSize] = {};
    StackToBytes(b.stacks[size_t(flat / kStacksPerSide)][size_t(flat % kStacksPerSide)], bytes);
    return bytes[offset];
}

// combatManager::markTowerForEffect 0x46a040 (0x46a5f0).
void MarkTower(Battle& b, const BattleStack& tower) {
    switch (tower.position) {
    case kLowerTowerHex: b.redraw[kRedrawLowerTower] = 1; break;
    case kKeepHex: b.redraw[kRedrawKeep] = 1; break;
    case kUpperTowerHex: b.redraw[kRedrawUpperTower] = 1; break;
    default: break;
    }
}

bool MarkRedraw(Battle& b, int32_t side, int32_t index) {
    const BattleStack* s = Flat(b, side * kStacksPerSide + index);
    if (!s) return false;
    if (s->type == kArrowTower) {
        MarkTower(b, *s);
        return true;
    }
    const int32_t flat = side * kSideStacks + index;
    if (flat < 0 || flat >= int32_t(b.redraw.size())) return false;
    b.redraw[size_t(flat)] = 1;
    return true;
}

// combatManager::clearEffects 0x5a69c0 (0x5a6b00).
void ClearEffects(Battle& b) { b.massSpellTarget.fill(0); }

// combatManager::turnOffSelector(true) 0x477490 (0x477af0).
bool TurnOffSelector(Battle& b) {
    if (b.activeStack.Null()) return true;
    ResetLimitCreature(b);
    const BattleStack& a = b.At(b.activeStack);
    if (!(a.info.flags & kStackGone) && !MarkRedraw(b, a.side, a.sideIndex)) return false;
    b.activeStack = StackRef{};
    if (Shown(b)) b.view->DrawFrame(true, true, false, 0, true, false);
    return true;
}

// combatManager::turnOffHighlighter(true) 0x477740 (0x477da0).
bool TurnOffHighlighter(Battle& b) {
    if (!b.blueHighlight) return true;
    ResetLimitCreature(b);
    const int32_t hex = b.creatureAtMousePos;
    if (!OnGrid(hex)) return false;
    const int32_t side = b.field.cellSide[size_t(hex)], index = b.field.cellIndex[size_t(hex)];
    if (side == -1 && index == -1) {
        // R-3: the highlighted cell emptied. markCreatureEffect(-1, -1) reads m_armies[-1][-1].m_creatureType (memory
        // before the manager: never the arrow tower's 149 in practice) and writes m_creatureEffect[-1][-1] = 1, the
        // byte at +0x13feb: the high byte of m_wallFrame[16].
        constexpr size_t kOverlaidWallFrame = 16;
        constexpr uint32_t kLowThreeBytes = 0x00ffffffu, kHighByteSet = 0x01000000u;  // the byte at +0x13feb = 1
        b.wallFrame[kOverlaidWallFrame] =
            int32_t((uint32_t(b.wallFrame[kOverlaidWallFrame]) & kLowThreeBytes) | kHighByteSet);
    } else if (!MarkRedraw(b, side, index)) {
        return false;
    }
    b.blueHighlight = 0;
    b.creatureAtMousePos = -1;
    if (Shown(b)) b.view->DrawFrame(true, true, false, 0, true, false);
    return true;
}

// eraseItem 0x43e720 (0x43efa0).
void EraseLink(std::vector<StackRef>& v, StackRef r) {
    for (size_t k = v.size(); k-- > 0;)
        if (v[k] == r) {
            v.erase(v.begin() + ptrdiff_t(k));
            return;
        }
}

// army::addAura 0x43e790 (0x43f010).
bool AddAura(Battle& b, StackRef self) {
    const BattleStack& s = b.At(self);
    const bool unicorn = IsCreature(s, CreatureId::Unicorn) || IsCreature(s, CreatureId::WarUnicorn);
    for (int32_t d = (s.info.flags & kDoubleWide) ? kWideDirections - 1 : kHexDirections - 1; d >= 0; --d) {
        const std::optional<int32_t> n = AdjacentHex(s, b, s.position, d);
        if (!n) return false;
        if (!OnGrid(*n)) continue;
        const StackRef o = CellStack(b, *n);
        if (o.Bad()) return false;
        if (o.Null()) continue;
        const BattleStack& u = b.At(o);
        if ((IsCreature(u, CreatureId::Unicorn) || IsCreature(u, CreatureId::WarUnicorn)) &&
            ControllingSide(u) == s.side && !(u.info.flags & kStackGone)) {
            if (!Contains(b.Links(o).auraTargets, self)) b.Links(o).auraTargets.push_back(self);
            if (!Contains(b.Links(self).auraSources, o)) b.Links(self).auraSources.push_back(o);
        }
        if (unicorn && u.side == ControllingSide(s) && !(u.info.flags & kStackGone)) {
            if (!Contains(b.Links(o).auraSources, self)) b.Links(o).auraSources.push_back(self);
            if (!Contains(b.Links(self).auraTargets, o)) b.Links(self).auraTargets.push_back(o);
        }
    }
    return true;
}

}  // namespace h3::combat
