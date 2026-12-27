// SoD_SP's order of moves for the panel beside the battle (sodsp_queue.h).
#include "h3/ui/combat/sodsp_queue.h"

#include <xmmintrin.h>

#include <algorithm>
#include <utility>

#include "h3/combat/siege.h"
#include "h3/combat/turn.h"
#include "h3/ui/combat/sodsp_sort.h"

namespace h3::ui {

namespace {

using combat::Battle;
using combat::BattleStack;
using combat::StackRef;
using content::SpellId;

enum : int32_t {
    kCatapult = 0x91, kBallista = 0x92, kFirstAidTent = 0x93, kAmmoCart = 0x94, kArrowTower = 0x95,
    // the pseudo-hexes of the towers
    kLowerTowerHex = 0xfb, kKeepHex = 0xfe, kUpperTowerHex = 0xff,
};
enum : int32_t {
    kBlind = Raw(SpellId::Blind), kStone = Raw(SpellId::Stone), kParalyze = Raw(SpellId::Paralyze),
    kPrayer = Raw(SpellId::Prayer), kHaste = Raw(SpellId::Haste), kSlow = Raw(SpellId::Slow),
};
constexpr uint32_t kWaited = 0x1000000, kSecondWait = 0x2000000, kActed = 0x4000000;
constexpr uint32_t kNotAlive = 0x200040;  // a siege weapon or a stack the tent leaves alone
constexpr int32_t kNoPlayer = 8;

// The phase of a round a move belongs to.
enum : int32_t { kActing = 1, kToMove = 2, kWaiting = 3, kWaitingLast = 4, kMovesLast = 5 };

struct Move {
    StackRef stack;
    int32_t index = 0, group = 0, speed = 0, round = 0, order = 0, player = 0;
};

// The war machines and towers act in this order before and after the stacks (0 to 6).
int32_t ClassOrder(const BattleStack& s) {
    enum : int32_t { kFirst, kUpper, kLower, kCatapults, kCreatures, kBallistas, kTents };
    switch (s.type) {
    case kArrowTower: return s.position == kLowerTowerHex ? kLower : s.position == kUpperTowerHex ? kUpper : kFirst;
    case kCatapult: return kCatapults;
    case kBallista: return kBallistas;
    case kFirstAidTent: return kTents;
    default: return kCreatures;
    }
}

bool TowerStands(const Battle& b, const BattleStack& s) {
    constexpr int32_t kLowerSection = 13, kKeepSection = 14, kUpperSection = 5;
    const int32_t section = s.position == kLowerTowerHex ? kLowerSection : s.position == kKeepHex ? kKeepSection
                            : s.position == kUpperTowerHex ? kUpperSection : -1;
    return section >= 0 && b.wallLevel[size_t(section)] != 0;
}

// Whether the catapult has anything left to shoot at: the fort's kind decides which targets there are.
bool CatapultHasTarget(const Battle& b) {
    constexpr int32_t kFort = 1, kCastle = 3;
    const int32_t kind = b.field.siege;
    if (kind == 0) return false;
    for (int32_t i = 0; i < combat::kWallTargetCount; ++i) {
        const bool tower = i == combat::kTargetUpperTower || i == combat::kTargetLowerTower;
        if (kind != kCastle && tower) continue;
        if (kind == kFort && i == combat::kTargetKeep) continue;
        if (b.wallLevel[size_t(combat::kWallTargets[size_t(i)].wall)] > 0) return true;
    }
    return false;
}

// The speed in a later round: without the effects that end before it.
int32_t LaterSpeed(const BattleStack& s, int32_t round) {
    if (s.info.flags & combat::kSiegeWeapon) return 0;
    int32_t speed = s.info.speed;
    if (s.spellDuration[kHaste] <= round) speed -= s.hasteEffect;
    if (s.spellDuration[kPrayer] <= round) speed -= s.prayer;
    if (s.spellDuration[kSlow] > round) speed = _mm_cvttss_si32(_mm_set_ss(float(speed) * s.slowEffect));  // its own SSE code
    return std::max(speed, 1);
}

bool Moves(const Battle& b, const BattleStack& s, int32_t side, int32_t round) {
    if (s.type == kArrowTower) {
        if (!TowerStands(b, s)) return false;
    } else if (s.count == 0 || s.type == kAmmoCart) {
        return false;
    }
    if (round == 0 && (s.info.flags & kActed)) return false;
    if (s.spellDuration[kBlind] > round || s.spellDuration[kParalyze] > round || s.spellDuration[kStone] > round)
        return false;
    if (s.type == kCatapult && !CatapultHasTarget(b)) return false;
    if (b.tacticsPhase && (side != b.currentActiveSide || (s.info.flags & combat::kSiegeWeapon))) return false;
    return true;
}

std::array<Move, kQueueMoves> Collect(const Battle& b) {
    std::array<Move, kQueueMoves> v{};
    size_t n = 0;
    for (int32_t round = 0; round < kQueueMoves; ++round)
        for (int32_t side = 0; side < combat::kSides; ++side)
            for (int32_t slot = 0; slot < combat::kStacksPerSide; ++slot) {
                const BattleStack& s = b.stacks[size_t(side)][size_t(slot)];
                if (!Moves(b, s, side, round)) continue;
                Move& m = v[n];
                m.stack = {int8_t(side), int8_t(slot)};
                m.index = slot + side * combat::kStacksPerSide;
                m.round = round;
                m.order = ClassOrder(s);
                m.player = b.playerIds[size_t(side)] == -1 ? kNoPlayer : b.playerIds[size_t(side)];
                m.group = kToMove;
                m.speed = round == 0 ? combat::StackSpeed(s) : LaterSpeed(s, round);
                if (round == 0) {
                    const int32_t late = (b.waitPhase + ((s.info.flags & kSecondWait) ? 1 : 0)) * 2 + 2 -
                                         ((s.info.flags & kWaited) ? 1 : 0);
                    m.group = std::max(late, int32_t(kToMove));
                    if (b.activeStack.side == side && b.activeStack.index == slot) m.group = kActing;
                }
                if (++n == v.size()) return v;
            }
    return v;
}

int32_t Compare(const Move& a, const Move& b) {
    if (a.round != b.round) return a.round - b.round;
    if (a.group != b.group) return a.group - b.group;
    if (a.order != b.order) return a.order - b.order;
    if (a.speed == b.speed) return a.index - b.index;
    if (a.group == kToMove || a.group == kMovesLast) return b.speed - a.speed;
    if (a.group == kWaiting || a.group == kWaitingLast) return a.speed - b.speed;
    return 1;
}

void Order(std::array<Move, kQueueMoves>& v) {
    RuntimeSort(v, Compare);
    // Equal moves: the sides take turns, the lower slot of a side first.
    auto side = [&v](size_t i) { return v[i].index / combat::kStacksPerSide; };
    for (size_t i = 1; i < v.size(); ++i) {
        size_t p = i;
        for (size_t j = i + 1; j < v.size(); ++j) {
            const Move &a = v[p], &o = v[j];
            if (a.round != o.round || a.group != o.group || a.speed != o.speed || a.order != o.order) continue;
            if (side(p) == side(j) ? a.index > o.index : side(p) == side(i - 1)) p = j;
        }
        if (p != i) std::swap(v[i], v[p]);
    }
}

bool TentHasPatient(const Battle& b, int32_t side) {
    const int32_t count = std::min(b.stackCount[size_t(side)], int32_t(combat::kStacksPerSide));
    for (int32_t i = 0; i < count; ++i) {
        const BattleStack& s = b.stacks[size_t(side)][size_t(i)];
        if (s.healthLost != 0 && (s.info.flags & kNotAlive) == 0) return true;
    }
    return false;
}

}  // namespace

SodSpQueueTexts& SodSpQueueText() {
    static SodSpQueueTexts t;
    return t;
}

void SodSpQueue(const Battle& b, QueueCells& cells) {
    std::array<Move, kQueueMoves> v = Collect(b);
    Order(v);
    size_t n = 0;
    for (const Move& m : v) {
        if (m.stack.Null()) continue;
        if (b.At(m.stack).type == kFirstAidTent && !TentHasPatient(b, m.stack.side)) continue;
        cells[n] = {m.stack, m.round, m.player};
        if (++n == cells.size()) return;
    }
}

std::string SodSpShortNumber(int32_t v) {
    constexpr uint32_t kShown = 10000, kThousand = 1000, kStep = 100, kHalfStep = kStep / 2;
    constexpr int32_t kGroup = 3;  // figures of a thousand
    uint32_t rest = v < 0 ? 0u - uint32_t(v) : uint32_t(v);
    if (rest < kShown) return std::to_string(v);
    uint32_t last = 0;
    size_t power = 0;
    for (; rest >= kThousand; ++power) {
        last = rest;
        rest /= kThousand;
    }
    last += kHalfStep;
    last -= last % kStep;
    const std::string figures = std::to_string(last);
    const int32_t n = int32_t(figures.size());
    int32_t place = (n / kGroup) * kGroup - n + kGroup - 1;
    std::string s = v < 0 ? "-" : "";
    for (size_t i = 0; i < figures.size(); ++i) {
        s += figures[i];
        if (place == 1) {
            s += '.';
            if (i + 1 < figures.size()) s += figures[i + 1];
            break;
        }
        place = (place + 1) % kGroup;
    }
    return s + "\0kMB"[power];
}

std::string SodSpQueueCellText(const BattleStack& s, bool showCell) {
    switch (s.position) {
    case kLowerTowerHex: return SodSpQueueText().bottom;
    case kKeepHex: return SodSpQueueText().middle;
    case kUpperTowerHex: return SodSpQueueText().top;
    default: break;
    }
    if (showCell) {
        // A place off the field gives any character; the zero one is left out.
        const char row = char(s.position / combat::kHexColumns + 'A');
        return (row ? std::string(1, row) : std::string()) + std::to_string(s.position % combat::kHexColumns);
    }
    return SodSpShortNumber(s.count);
}

}  // namespace h3::ui
