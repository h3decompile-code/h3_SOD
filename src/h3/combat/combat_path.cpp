#include "h3/combat/combat_path.h"
#include "h3/core/refusal.h"

#include <cstring>

#include "h3/combat/human.h"
#include "h3/combat/spell_effects.h"
#include "h3/combat/turn.h"
#include "h3/mod/hdplus.h"

namespace h3::combat {

namespace {

constexpr int32_t kDevil = Raw(CreatureId::Devil), kArchDevil = Raw(CreatureId::ArchDevil);
// The obstacle bits of a cell (BattleField::obstacleBits; cast_spell.cpp names them too).
constexpr int32_t kCellBlocked = 0x02, kCellQuicksand = 0x04;
constexpr uint32_t kFlyer = 1u << 1;
constexpr size_t kOpenLimit = 500;
constexpr int32_t kMoatGate = 5;  // the moat rows' entry in front of the gate

bool OnField(int32_t hex) { return hex >= 0 && hex < kHexCount; }
int32_t Sx10(uint32_t v) { return int32_t(int16_t(uint16_t(v << 6))) >> 6; }

// H3CombatSquare::GetCreature: the stack the cell names (side >= 0). Bad() for an index past the array.
StackRef CellCreature(const Battle& b, int32_t hex) {
    const int8_t side = b.field.cellSide[size_t(hex)];
    if (side < 0) return {};
    const int8_t index = b.field.cellIndex[size_t(hex)];
    if (side > 1 || index < 0 || index >= kStacksPerSide) return StackRef{kBadSide, 0};
    return StackRef{side, index};
}

// SoD_SP's gate over HD+'s LoHook 0x4b352f (0x1000c6d0): with BerserkAI on in single player the original's test for a
// berserk acting stack and while a side other than the local human's acts.
bool HdPlusGroundAttacks(const Battle& b) {
    if (mod::HdPlusInPlaceOf(&mod::Options::SodSp::berserkAi)) return true;
    if (b.activeStack.Null() || b.activeStack.Bad()) return true;
    if (b.At(b.activeStack).spellDuration[kSpellBerserk] != 0) return false;
    const int32_t side = b.currentActiveSide;
    return side >= 0 && side < kSides && b.localHuman[size_t(side)] != 0;
}

class Search {
public:
    Search(Battle& b, CombatSearch& s, StackRef self, const PathConstants& k, bool computer)
        : b_(b), s_(s), self_(self), a_(b.At(self)), k_(k), computer_(computer), hdPlus_(mod::HdPlusBehind()),
          groundAttacks_(hdPlus_ && HdPlusGroundAttacks(b)) {}

    std::optional<bool> Run(int32_t side, int32_t dest, bool tactics, int32_t maxCost, int32_t speed) {
        bool avoidMoat = false;
        if (b_.field.hasTown && computer_) {  // isComputerAction(stack): always in a hidden battle
            if (side == 1 || b_.field.siegeKind != kDrawbridgeUp) avoidMoat = true;
            const int32_t limit = k_.siegeHitPoints[size_t(int32_t(int8_t(b_.field.townType)) + kSignedByteBias)];
            const int32_t hp = TotalHitPoints(a_);
            bool second = true;
            if (hp <= limit * 4) avoidMoat = true;
            else if (!avoidMoat) second = false;
            if (second && hp > limit * 40) avoidMoat = false;
        }
        b_.availableLeft.fill(0);
        b_.availableRight.fill(0);
        if (tactics) {
            maxCost = speed = 1000;
        } else {
            if (speed < 0) speed = StackSpeed(a_);
            if (speed == 0 || a_.spellDuration[kSpellBinding] != 0) maxCost = 0;
        }
        const int32_t start = a_.position;
        if (!SetMoat(b_, s_, self_, k_)) return H3_REFUSED;
        const bool wide = (a_.info.flags & kDoubleWide) != 0;
        const int32_t off = a_.orientation != 0 ? 1 : -1;
        int32_t best = 800, bestHex = -1;
        s_.path.clear();
        s_.open.clear();
        s_.cells.fill(CombatPathCell{});
        found_ = -1;
        Push(start, a_.orientation != 0 ? 1 : 4, 0, 0, maxCost);
        for (;;) {
            CombatPathCell cur;
            bool have = false;
            while (!s_.open.empty()) {
                cur = s_.open.back();
                s_.open.pop_back();
                if (int32_t(cur.cost) <= maxCost) {
                    have = true;
                    break;
                }
            }
            if (!have) break;
            const int32_t curCost = cur.cost;
            const int32_t curHex = Sx10(cur.pos);
            if (OnField(dest) && (cur.flags & kCombatCellStepsBits) == 0) {
                const int32_t d = HexDistance(curHex, dest);
                if (d < best) {
                    best = d;
                    bestHex = curHex;
                    if (d == 0) break;
                }
            }
            for (int32_t dir = 0; dir < kHexDirections && s_.path.empty(); ++dir) {
                const std::optional<int32_t> next = RelativeHex(a_, b_, curHex, dir);
                if (!next) return H3_REFUSED;
                const int32_t nh = *next;
                if (!OnField(nh)) continue;
                bool moatHere = false;
                if (!wide) {
                    moatHere = s_.moat[size_t(nh)] != 0;
                } else {
                    const int32_t tail = nh + off;
                    if (!OnField(tail)) return H3_REFUSED;  // the moat array is read outside its 187 bytes
                    if (s_.moat[size_t(nh)] && nh != curHex + off) moatHere = true;
                    if (s_.moat[size_t(tail)] && tail != curHex) moatHere = true;
                }
                int32_t step = 1;
                if (moatHere && speed > 0) step = speed - curCost % speed;
                const std::optional<bool> fits = CanFit(b_, self_, nh);
                if (!fits) return H3_REFUSED;
                if (*fits && !(avoidMoat && moatHere)) {
                    Push(nh, dir, curCost + step, 0, maxCost);
                    continue;
                }
                // Blocked: an enemy there can be attacked from here.
                const bool moatCur = s_.moat[size_t(curHex)] != 0;
                const int32_t attackCost = curCost + (moatCur ? speed : 0);
                bool stops = false;
                if (maxCost <= speed) {
                    if (moatCur) stops = true;
                    if (wide) {
                        const int32_t t = curHex + off;
                        if (!OnField(t)) return H3_REFUSED;
                        if (s_.moat[size_t(t)]) stops = true;
                    }
                }
                uint32_t steps = 0;
                // HD+'s LoHook 0x4b352f (0x01097b30): no attack from a cell the stack only flies over.
                if (groundAttacks_ && (cur.flags & kCombatCellStepsBits) != 0) stops = true;
                if (attackCost <= maxCost && !stops) {
                    const std::optional<bool> hit = MarkEnemyAt(nh, side, attackCost);
                    if (!hit) return H3_REFUSED;
                    if (*hit && nh == dest) {
                        Found(nh, dir, cur);
                        break;
                    }
                    if (wide) {
                        const int32_t t = nh + off;
                        if (OnField(t)) {
                            const std::optional<bool> hit2 = MarkEnemyAt(t, side, attackCost);
                            if (!hit2) return H3_REFUSED;
                            if (*hit2 && t == dest) {
                                Found(nh, dir, cur);
                                break;
                            }
                        }
                    }
                }
                if ((a_.info.flags & kFlyer) || a_.type == kDevil || a_.type == kArchDevil) {
                    steps = (cur.flags >> kCombatCellStepsShift) + 1;
                    if (int32_t(steps) < StackSpeed(a_)) Push(nh, dir, curCost + step, steps, maxCost);
                }
            }
            if (!s_.path.empty()) {
                bestHex = Sx10(s_.cells[size_t(s_.path.front())].parent);
                break;
            }
        }
        if (!OnField(dest)) return false;
        if (a_.targetSide == -1) {
            if (bestHex != dest) return false;
        } else if (s_.path.empty()) {
            return false;
        }
        int32_t h = bestHex;
        for (int guard = 0; h != start; ++guard) {
            if (!OnField(h) || guard > kHexCount) return H3_REFUSED;
            s_.path.push_back(h);
            const int32_t dir = int32_t((s_.cells[size_t(h)].flags >> kCombatCellDirShift) & kCombatCellDirMask);
            const std::optional<int32_t> prev = RelativeHex(a_, b_, h, OppositeDirection(dir));
            if (!prev) return H3_REFUSED;
            h = *prev;
        }
        return !s_.path.empty();
    }

    int32_t found_ = -1;

private:
    // searchArray::pushCombatPoint GOG 0x4b3bb0 (hex, dir, cost, steps, maxCost).
    void Push(int32_t hex, int32_t dir, int32_t cost, uint32_t steps, int32_t maxCost) {
        if (!OnField(hex) || cost > maxCost) return;
        CombatPathCell& cell = s_.cells[size_t(hex)];
        if ((cell.flags & kCombatCellReached) && cost >= int32_t(cell.cost)) return;
        if (s_.open.size() >= kOpenLimit) return;
        // Binary search: the open list is kept by cost descending, a new record goes before the equal ones.
        int32_t hi = int32_t(s_.open.size()), lo = 0, mid = hi / 2;
        if (hi > 0) {
            int32_t h = hi;
            do {
                int32_t next = mid;
                if (cost < int32_t(s_.open[size_t(mid)].cost)) {
                    lo = mid + 1;
                    next = h;
                }
                mid = (lo + next) / 2;
                h = next;
            } while (lo < h);
        }
        CombatPathCell rec;
        rec.pos = uint32_t(hex) & kCombatCellHexMask;
        rec.flags = (uint32_t(dir) & kCombatCellDirMask) << kCombatCellDirShift | kCombatCellReached |
                    steps << kCombatCellStepsShift;
        rec.cost = uint16_t(cost);
        s_.open.insert(s_.open.begin() + mid, rec);
        cell = rec;
    }
    // The square's +0x4a mark and the cell's cost for the cheapest attack on the stack there (both halves).
    std::optional<bool> MarkEnemyAt(int32_t hex, int32_t side, int32_t cost) {
        const StackRef e = CellCreature(b_, hex);
        if (e.Bad()) return H3_REFUSED;
        if (e.Null()) return false;
        const BattleStack& en = b_.At(e);
        if (en.side == side) return false;
        if (!Mark(en.position, cost)) return H3_REFUSED;
        if ((en.info.flags & kDoubleWide) && !Mark(SecondHex(en), cost)) return H3_REFUSED;
        return true;
    }
    bool Mark(int32_t hex, int32_t cost) {
        if (!OnField(hex)) return false;
        uint8_t& av = b_.availableLeft[size_t(hex)];
        uint16_t& c = s_.cells[size_t(hex)].cost;
        if (!av || int32_t(c) > cost) {
            av = 1;
            c = uint16_t(cost);
        }
        return true;
    }
    void Found(int32_t hex, int32_t dir, const CombatPathCell& cur) {
        CombatPathCell& cell = s_.cells[size_t(hex)];
        cell.pos = (cell.pos & ~kCombatCellHexMask) | (uint32_t(hex) & kCombatCellHexMask);
        // HD+ takes the direction's store out (NOPs at 0x4b37a5 and 0x4b37bc): the way back through a cell flown over
        // before keeps its own direction. SoD_SP's stub for BerserkAI (0x1000c790) puts the store back at +0xe, not at
        // +4: a field no combat search reads.
        if (!hdPlus_)
            cell.flags = (cell.flags & ~(kCombatCellDirMask << kCombatCellDirShift)) |
                         (uint32_t(dir) & kCombatCellDirMask) << kCombatCellDirShift;
        cell.parent = cur.pos;
        s_.path.push_back(hex);
        found_ = hex;
    }

    Battle& b_;
    CombatSearch& s_;
    StackRef self_;
    BattleStack& a_;
    const PathConstants& k_;
    bool computer_;
    bool hdPlus_, groundAttacks_;
};

}  // namespace

PathExeData PathExeData::Rus() {
    PathExeData d;
    d.moat = 0x63acc8;
    d.moatSecond = 0x63acd4;
    d.siegeHitPoints = 0x63acf8;
    return d;
}

bool LoadPathConstants(const res::ExeImage& exe, const PathExeData& d, PathConstants& out) {
    auto read = [&](uint32_t va, void* dst, size_t size) {
        const uint8_t* p = exe.At(va, size);
        if (!p) return false;
        std::memcpy(dst, p, size);
        return true;
    };
    return read(d.moat, out.moat.data(), out.moat.size()) && read(d.moatSecond, out.moatSecond.data(), out.moatSecond.size()) &&
           read(d.siegeHitPoints - 128 * 4, out.siegeHitPoints.data(), out.siegeHitPoints.size() * 4);
}

int32_t HexDistance(int32_t a, int32_t b) {
    const int32_t ra = a / kHexColumns, rb = b / kHexColumns, ca = a % kHexColumns, cb = b % kHexColumns;
    const int32_t u2 = ((ra + 1) / 2 - (rb + 1) / 2) - ca + cb;
    const int32_t u5 = (rb / 2 - ra / 2) - ca + cb;
    const int32_t a2 = u2 < 0 ? -u2 : u2, a5 = u5 < 0 ? -u5 : u5;
    if ((u2 < 0) == (u5 < 0)) return a5 <= a2 ? a2 : a5;
    return a2 + a5;
}

int32_t OppositeDirection(int32_t d) {
    return d < kHexDirections ? (d + kHexDirections / 2) % kHexDirections
                              : kHexDirections + (d == kHexDirections ? 1 : 0);
}

int32_t TotalHitPoints(const BattleStack& s) {
    if (s.info.flags & kClone) return 1;
    return s.info.hitPoints * s.count - s.healthLost;
}

std::optional<bool> HexBlocked(const Battle& b, int32_t hex) {
    if (!OnField(hex)) return H3_REFUSED;
    if (b.field.siege < kSiegeFort || (hex != kDrawbridgeHex && hex != kGateHex))
        return (b.field.obstacleBits[size_t(hex)] & kCellBlocked) != 0;
    if (b.field.siegeKind != kDrawbridgeUp) return false;
    if (b.currentActiveSide != 1) return true;
    if (b.field.cellSide[size_t(kGateHex)] >= 0 || b.dead[size_t(kGateHex)].count != 0) return true;
    if (b.field.cellSide[size_t(kFortressGateHex)] >= 0 || b.dead[size_t(kFortressGateHex)].count != 0) return true;
    return false;
}

std::optional<bool> CanFit(const Battle& b, StackRef self, int32_t hex) {
    const BattleStack& s = b.At(self);
    auto free = [&](int32_t h) -> std::optional<bool> {
        if (!OnField(h) || h % kHexColumns == 0 || h % kHexColumns == kHexColumns - 1) return false;
        const std::optional<bool> blocked = HexBlocked(b, h);
        if (!blocked) return H3_REFUSED;
        if (*blocked) return false;
        const int8_t side = b.field.cellSide[size_t(h)];
        return side < 0 || (side == s.side && b.field.cellIndex[size_t(h)] == s.sideIndex);
    };
    const std::optional<bool> head = free(hex);
    if (!head || !*head) return head;
    if (!(s.info.flags & kDoubleWide)) return true;
    const std::optional<int32_t> tail = RelativeHex(s, b, hex, s.orientation != 0 ? 1 : 4);
    if (!tail) return H3_REFUSED;
    return free(*tail);
}

std::optional<bool> CanFitShifting(const Battle& b, StackRef self, int32_t hex, int32_t& newHex) {
    newHex = hex;
    const BattleStack& s = b.At(self);
    auto usable = [&](int32_t h) {
        return OnField(h) && h % kHexColumns != 0 && h % kHexColumns != kHexColumns - 1;
    };
    if (!usable(hex)) return false;
    std::optional<bool> blocked = HexBlocked(b, hex);
    if (!blocked) return H3_REFUSED;
    if (*blocked) return false;
    if (b.field.cellSide[size_t(hex)] >= 0 &&
        (b.field.cellSide[size_t(hex)] != s.side || b.field.cellIndex[size_t(hex)] != s.sideIndex))
        return false;
    if (!(s.info.flags & kDoubleWide)) return true;
    const std::optional<int32_t> tail = RelativeHex(s, b, hex, s.orientation != 0 ? 1 : 4);
    if (!tail) return H3_REFUSED;
    if (!usable(*tail)) return false;
    blocked = HexBlocked(b, *tail);
    if (!blocked) return H3_REFUSED;
    if (!*blocked) {
        const int8_t side = b.field.cellSide[size_t(*tail)];
        if (side < 0 || (side == s.side && b.field.cellIndex[size_t(*tail)] == s.sideIndex)) return true;
    }
    const std::optional<int32_t> shifted = RelativeHex(s, b, hex, s.orientation != 0 ? 4 : 1);
    if (!shifted) return H3_REFUSED;
    if (!usable(*shifted)) return false;
    blocked = HexBlocked(b, *shifted);
    if (!blocked) return H3_REFUSED;
    if (*blocked) return false;
    if (b.field.cellSide[size_t(*shifted)] >= 0 && (b.field.cellSide[size_t(*shifted)] != b.currentMonSide ||
                                                     b.field.cellIndex[size_t(*shifted)] != b.currentMonIndex))
        return false;
    newHex = *shifted;
    return true;
}

bool SetMoat(const Battle& b, CombatSearch& s, StackRef self, const PathConstants& k) {
    const BattleStack& a = b.At(self);
    s.moat.fill(0);
    if ((a.info.flags & kFlyer) || a.type == kArchDevil || a.type == kDevil) return true;
    if (b.field.hasMoat) {
        for (size_t i = 0; i < size_t(kHexRows); ++i) {
            if (k.moat[i] >= kHexCount) return false;
            s.moat[k.moat[i]] = 1;
            if (b.moatSecond) {
                if (k.moatSecond[i] >= kHexCount) return false;
                s.moat[k.moatSecond[i]] = 1;
            }
        }
        if (b.field.siegeKind != kDrawbridgeUp || ControllingSide(a) == 1) {
            s.moat[k.moat[kMoatGate]] = 0;
            if (b.moatSecond) s.moat[k.moatSecond[kMoatGate]] = 0;
        }
    }
    for (int32_t i = 0; i < kHexCount; ++i) {
        if (!(b.field.obstacleBits[size_t(i)] & kCellQuicksand)) continue;
        const int32_t o = b.obstacleIndex[size_t(i)];
        if (o < 0 || size_t(o) >= b.obstacles.size()) return false;
        if (a.side == b.obstacles[size_t(o)].ownerSide || b.obstacles[size_t(o)].triggered) s.moat[size_t(i)] = 1;
    }
    // A tower a human shoots with (Ballistics, Artillery) stands off the field, at 251, 254 or 255: the original's zero
    // lands past the 187 bytes of its array, and the tower, which has no speed, reaches nothing.
    if (a.type == kArrowTower && a.position >= kHexCount) return true;
    if (!OnField(a.position)) return false;
    s.moat[size_t(a.position)] = 0;
    if (a.info.flags & kDoubleWide) {
        const int32_t second = SecondHex(a);
        if (!OnField(second)) return false;
        s.moat[size_t(second)] = 0;
    }
    return true;
}

std::optional<bool> FindCombatPath(Battle& b, CombatSearch& s, StackRef self, int32_t side, int32_t dest, bool tactics,
                                   int32_t maxCost, int32_t speed, const PathConstants& k) {
    if (self.Bad()) return H3_REFUSED;
    if (self.Null()) return false;
    const std::optional<bool> computer = IsComputerAction(b, self);
    if (!computer) return H3_REFUSED;
    // Inlined here: searchArray::getHex GOG 0x4b3b90 (Search indexes CombatSearch::cells; the array always exists)
    // Inlined here: hexcell::getArmy GOG 0x4e7170 (CellCreature in Search::MarkEnemyAt)
    Search q(b, s, self, k, *computer);
    return q.Run(side, dest, tactics, maxCost, speed);
}

std::optional<bool> FindPath(Battle& b, CombatSearch& s, StackRef self, int32_t dest, bool anySpeed,
                             const PathConstants& k) {
    if (!OnField(dest)) return false;
    if (self.Null() || self.Bad()) return H3_REFUSED;
    const BattleStack& a = b.At(self);
    int32_t speed = !b.tacticsPhase && !anySpeed ? StackSpeed(a) : 99;
    if (a.spellDuration[kSpellBinding] != 0) speed = 0;
    return FindCombatPath(b, s, self, ControllingSide(a), dest, b.tacticsPhase != 0, speed, -1, k);
}

std::optional<bool> ValidPath(Battle& b, CombatSearch& s, StackRef self, int32_t dest, const PathConstants& k) {
    if (!OnField(dest)) return false;
    if (self.Null() || self.Bad()) return H3_REFUSED;
    BattleStack& a = b.At(self);
    int32_t speed = !b.tacticsPhase ? StackSpeed(a) : 99;
    if (a.spellDuration[kSpellBinding] != 0) speed = 0;
    const std::optional<bool> r = FindCombatPath(b, s, self, ControllingSide(a), dest, b.tacticsPhase != 0, speed, -1, k);
    if (r && *r) a.destination = dest;
    return r;
}

std::optional<int32_t> TravelTime(const CombatSearch& s, const BattleStack& st, int32_t hex) {
    if (!OnField(hex)) return H3_REFUSED;
    const int32_t speed = StackSpeed(st);
    if (speed == 0) return H3_REFUSED;
    const int32_t v = (int32_t(s.cells[size_t(hex)].cost) - 1 + speed) / speed;
    return v < 1 ? 1 : v;
}

}  // namespace h3::combat
