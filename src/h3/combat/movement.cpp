#include "h3/combat/movement.h"
#include "h3/core/refusal.h"

#include <cstring>

#include "h3/combat/attack.h"
#include "h3/combat/damage.h"
#include "h3/combat/spell_effects.h"
#include "h3/combat/turn.h"
#include "h3/mod/hdplus.h"

namespace h3::combat {

namespace {

constexpr int32_t kSpellLandMine = Raw(SpellId::LandMine), kSpellFireWall = Raw(SpellId::FireWall);
// The obstacle bits of a cell (BattleField::obstacleBits; cast_spell.cpp names them too).
constexpr int32_t kCellObstacleOrigin = 0x01, kCellQuicksand = 0x04, kCellLandMine = 0x08, kCellFireWall = 0x10;
constexpr int32_t kCellObstacleMask = 0x3f;  // the anchor, blocked and the magic obstacles
// A dead list's square bytes +0x20..+0x4b (RemoveCorpse): side[14], index[14], second[14], availableLeft,
// availableRight.
constexpr int32_t kDeadIndexAt = kDeadPerHex, kDeadSecondAt = 2 * kDeadPerHex, kDeadLeftAt = 3 * kDeadPerHex,
                  kDeadRightAt = 3 * kDeadPerHex + 1, kDeadBytes = 3 * kDeadPerHex + 2;
constexpr int32_t kRebirthShare = 5;  // a fifth of the phoenixes rise (the remainder by a 1-in-5 roll each)

bool OnField(int32_t hex) { return hex >= 0 && hex < kHexCount; }
bool ValidRef(StackRef r) { return r.side >= 0 && r.side <= 1 && r.index >= 0 && r.index < kStacksPerSide; }
int32_t TailOffset(const BattleStack& s) { return s.orientation != 0 ? 1 : -1; }

bool SetCell(Battle& b, int32_t hex, int8_t side, int8_t index, int8_t second) {
    if (!OnField(hex)) return false;
    b.field.cellSide[size_t(hex)] = side;
    b.field.cellIndex[size_t(hex)] = index;
    b.field.cellSecondHex[size_t(hex)] = second;
    return true;
}

bool GateFree(const Battle& b, int32_t hex) {
    return b.field.cellSide[size_t(hex)] < 0 && b.dead[size_t(hex)].count == 0;
}

// Erases the last entry naming r (the original searches from the end).
void EraseLast(std::vector<StackRef>& v, StackRef r) {
    // Inlined here: eraseItem GOG 0x43ea00 (removeAura's, inlined in walkTo).
    for (size_t k = v.size(); k-- > 0;)
        if (v[k] == r) {
            v.erase(v.begin() + std::ptrdiff_t(k));
            return;
        }
}

}  // namespace

bool PlaceInGrid(Battle& b, StackRef self, int32_t hex) {
    const BattleStack& s = b.At(self);
    const int8_t side = int8_t(s.side), index = int8_t(s.sideIndex);
    if (!SetCell(b, hex, side, index, -1)) return false;
    if (!(s.info.flags & kDoubleWide)) return true;
    b.field.cellSecondHex[size_t(hex)] = int8_t(s.orientation == 0 ? 1 : 0);
    return SetCell(b, hex + TailOffset(s), side, index, int8_t(s.orientation != 0 ? 1 : 0));
}

bool RemoveFromGrid(Battle& b, StackRef self) {
    const BattleStack& s = b.At(self);
    if (!SetCell(b, s.position, -1, -1, -1)) return false;
    if (s.info.flags & kDoubleWide) return SetCell(b, s.position + TailOffset(s), -1, -1, -1);
    return true;
}

bool ShouldLowerDoor(const Battle& b, const BattleStack& s, int32_t hex) {
    if (ControllingSide(s) != 1 || b.field.siege == kSiegeNone || b.field.siegeKind != kDrawbridgeUp) return false;
    auto gate = [](int32_t h) { return h == kGateOuter || h == kGateInner || h == kGateFront; };
    if (gate(hex)) return true;
    return (s.info.flags & kDoubleWide) && gate(hex + TailOffset(s));
}

bool LowerDoor(Battle& b) {
    // The drawbridge's sample with its frames (the view's DoorFrames, a virtual of BattleView):
    // covers: loadPlaySample GOG 0x59a470 via DoorFrames -> playSound
    // covers: waitEndSample GOG 0x59a4c0 via DoorFrames -> waitSound
    if (Shown(b)) {  // the drawbridge's frames, then the pathfinder's gate is no longer moat
        b.view->DoorFrames(true, &b.field.siegeKind);
        if (CombatSearch* s = b.view->SearchArray()) SearchLowerDoor(*s);
        return true;
    }
    if (!b.field.hidden) return false;
    b.field.siegeKind = kDrawbridgeDown;
    return true;
}

bool TestRaiseDoor(Battle& b) {
    // covers: loadPlaySample GOG 0x59a470 via DoorFrames -> playSound
    // covers: waitEndSample GOG 0x59a4c0 via DoorFrames -> waitSound
    if (!b.field.hidden && !Shown(b)) return false;
    if (!b.field.hasTown || b.field.siegeKind != kDrawbridgeDown) return true;
    if (!GateFree(b, kGateOuter) || !GateFree(b, kGateInner)) return true;
    if (b.field.townType == kFortress && !GateFree(b, kGateFront)) return true;
    if (Shown(b))
        b.view->DoorFrames(false, &b.field.siegeKind);  // raiseDoor
    else
        b.field.siegeKind = kDrawbridgeUp;
    return true;
}

void SearchLowerDoor(CombatSearch& s) {
    s.moat[size_t(kGateInner)] = 0;
    s.moat[size_t(kGateFront)] = 0;
}

bool BeginObstacleTraversal(Battle& b, StackRef self) {
    const BattleStack& s = b.At(self);
    b.traversed.fill(0);
    if (!OnField(s.position)) return false;
    b.traversed[size_t(s.position)] = 1;
    if (s.info.flags & kDoubleWide) {
        const int32_t second = SecondHex(s);
        if (!OnField(second)) return false;
        b.traversed[size_t(second)] = 1;
    }
    return true;
}

bool TurnShown(Battle& b, StackRef self, bool animate) {
    if (!animate || !Shown(b)) return TurnStack(b, self);
    BattleView& v = *b.view;
    const bool fromZero = b.At(self).orientation == 0;  // m_facing == FACING_ATTACKER
    if (!v.PlayAnimation(self, fromZero ? kSeqTurnLeftB : kSeqTurnLeftA, -1, 0)) return false;
    if (!TurnStack(b, self)) return false;
    if (!v.PlayAnimation(self, fromZero ? kSeqTurnRightA : kSeqTurnRightB, -1, 0)) return false;
    return v.PlayAnimation(self, kSeqWait, 1, 0);
}

bool EndWalk(Battle& b, StackRef self) {
    if (!Shown(b)) return true;
    BattleView& v = *b.view;
    v.PlaySample(self, kSamplePostWalk);
    v.StopSample(self, kSampleWalk);
    return v.PlayAnimation(self, kSeqStopMoving, -1, 0) && v.PlayAnimation(self, kSeqWait, 1, 0);
}

bool Walk(Battle& b, StackRef self, int32_t dir, bool last, bool initial) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown(b))
    const bool shown = Shown(b);
    if ((!b.field.hidden && !shown) || !ValidRef(self)) return false;
    if (shown && initial && !b.view->SetupAnimation(self)) return false;
    {
        const BattleStack& s = b.At(self);
        if (dir < kHexDirections && ((s.orientation == 0) != (dir > 2)) && !TurnShown(b, self, initial)) return false;
    }
    BattleStack& s = b.At(self);
    const std::optional<int32_t> next = RelativeHex(s, b, s.position, dir);
    if (!next) return false;
    if (shown) b.view->StepStart();
    s.unk48 = dir;
    if (dir == 0 || dir == 5) s.state = 3;  // the draw priority while stepping up or down
    if (dir == 2 || dir == 3) s.state = 7;
    if (shown) {
        BattleView& v = *b.view;
        if (initial) {
            v.PlaySample(self, kSamplePreWalk);
            if (!v.PlayAnimation(self, kSeqStartMoving, -1, 0)) return false;
            v.PlaySample(self, kSampleWalk);
        }
        if (!v.PlayAnimation(self, kSeqWalk, -1, 0)) return false;
    }
    BattleStack& t = b.At(self);
    if (!RemoveFromGrid(b, self)) return false;
    t.position = *next;
    if (!PlaceInGrid(b, self, *next)) return false;
    t.state = 4;
    return !last || EndWalk(b, self);
}

bool RemoveAura(Battle& b, StackRef self) {
    if (!ValidRef(self)) return false;
    StackLinks& l = b.Links(self);
    for (size_t k = l.auraSources.size(); k-- > 0;) {
        if (!ValidRef(l.auraSources[k])) return false;
        EraseLast(b.Links(l.auraSources[k]).auraTargets, self);
    }
    l.auraSources.clear();
    for (size_t k = l.auraTargets.size(); k-- > 0;) {
        if (!ValidRef(l.auraTargets[k])) return false;
        EraseLast(b.Links(l.auraTargets[k]).auraSources, self);
    }
    l.auraTargets.clear();
    return true;
}

bool RemoveCorpse(Battle& b, int32_t hex, int32_t side, int32_t index) {
    if (!OnField(hex)) return false;
    DeadList& d = b.dead[size_t(hex)];
    // The square's bytes +0x20..+0x4b: side[14], index[14], second[14], availableLeft, availableRight.
    uint8_t buf[kDeadBytes];
    std::memcpy(buf, d.side, kDeadPerHex);
    std::memcpy(buf + kDeadIndexAt, d.index, kDeadPerHex);
    std::memcpy(buf + kDeadSecondAt, d.second, kDeadPerHex);
    buf[kDeadLeftAt] = b.availableLeft[size_t(hex)];
    buf[kDeadRightAt] = b.availableRight[size_t(hex)];
    const int32_t count = d.count;
    int32_t i = 0;
    for (; i < count; ++i) {
        if (i + kDeadIndexAt >= kDeadBytes) return false;
        if (int8_t(buf[i]) == side && int8_t(buf[kDeadIndexAt + i]) == index) break;
    }
    if (i < count) {
        do {
            if (kDeadSecondAt + 1 + i >= kDeadBytes) return false;
            buf[i] = buf[i + 1];
            buf[kDeadIndexAt + i] = buf[kDeadIndexAt + 1 + i];
            buf[kDeadSecondAt + i] = buf[kDeadSecondAt + 1 + i];
            ++i;
        } while (i < count);
    }
    if (i < 0 || kDeadIndexAt + i >= kDeadBytes) return false;
    buf[i] = 0xff;
    buf[kDeadIndexAt + i] = 0xff;
    d.count = count - 1;
    std::memcpy(d.side, buf, kDeadPerHex);
    std::memcpy(d.index, buf + kDeadIndexAt, kDeadPerHex);
    std::memcpy(d.second, buf + kDeadSecondAt, kDeadPerHex);
    b.availableLeft[size_t(hex)] = buf[kDeadLeftAt];
    b.availableRight[size_t(hex)] = buf[kDeadRightAt];
    return true;
}

// drawing only: ResourceManager::GetSprite GOG 0x55c7b0 - the resurrection's effect DEF (BattleView::ResurrectFrames)
bool ResurrectTarget(Battle& b, StackRef self, int32_t hitPoints, bool temporary) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown(b))
    // host: BattleView::ResurrectFrames — playImmEffect GOG 0x4b69f0 (the combat screen's immersion callback)
    const bool shown = Shown(b);
    if ((!b.field.hidden && !shown) || !ValidRef(self)) return false;
    BattleStack& t = b.At(self);
    const int32_t pos = t.position;
    const int32_t before = t.count;
    const int32_t living = before != 0 ? TotalHitPoints(t) : 0;
    const int32_t hp = t.info.hitPoints;
    if (hp == 0) return false;
    const int32_t n = (hp - 1 + living + hitPoints) / hp;
    t.count = n;
    t.healthLost = n * hp - (living + hitPoints);
    if (t.startCount < n) {
        t.count = t.startCount;
        t.healthLost = 0;
    }
    if (temporary) {
        t.foreverDead += t.count - before;  // +0x54: the creatures raised for this battle only
        if (t.foreverDead > t.startCount) t.foreverDead = t.startCount;
    }
    if (before < 1) {
        if (!AddAura(b, self) || !PlaceInGrid(b, self, pos)) return false;
        if (!RemoveCorpse(b, t.position, t.side, t.sideIndex)) return false;
        if ((t.info.flags & kDoubleWide) && !RemoveCorpse(b, SecondHex(t), t.side, t.sideIndex)) return false;
    }
    if (t.orientation != 1 - t.side && !TurnStack(b, self)) return false;
    if (shown && !b.view->ResurrectFrames(self, b.At(self).count - before)) return false;
    BattleStack& u = b.At(self);
    u.info.flags &= ~kStackGone;
    u.fireShieldAnimation = 0;
    if (shown) b.view->DrawFrame(true, false, false, 0, true, false);
    return true;
}

bool CheckRebirth(Battle& b, Random& rng) {
    constexpr int32_t kPhoenix = Raw(CreatureId::Phoenix);
    for (int side = 0; side < kSides; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            if (i >= kStacksPerSide) return false;
            BattleStack& t = b.stacks[size_t(side)][size_t(i)];
            if (t.type != kPhoenix || !(t.info.flags & kStackGone) || t.info.spellCharges <= 0 ||
                (t.info.flags & kClone))
                continue;
            t.count = 0;
            t.healthLost = 0;
            const int32_t start = t.startCount;
            --t.info.spellCharges;
            if (start < 0) return false;  // a negative remainder: the loop runs 2^32 times
            int32_t n = start / kRebirthShare;
            for (int32_t k = start % kRebirthShare; k != 0; --k)
                if (rng.Next() % kRebirthShare == 0) ++n;
            if (n == 0) continue;
            t.info.flags |= kSkipsTurn;
            if (Shown(b)) b.view->LaunchSound(b.view->SpellSound(kSpellResurrection));
            if (!ResurrectTarget(b, StackRef{int8_t(side), int8_t(i)}, t.info.hitPoints * n)) return false;
        }
    return true;
}

bool RemoveObstacle(Battle& b, int32_t index) {
    if (index < 0 || size_t(index) >= b.obstacles.size()) return true;
    Battle::Obstacle& o = b.obstacles[size_t(index)];
    if (!o.present) return false;  // the released DEF's vtable through NULL
    const int32_t anchor = o.anchor;
    for (int8_t off : o.cells) {
        int32_t h = int32_t(off) + anchor;
        if (((anchor / kHexColumns) & 1) && !((h / kHexColumns) & 1)) --h;
        if (!OnField(h)) return false;
        b.field.obstacleBits[size_t(h)] &= uint8_t(~kCellObstacleMask);
        b.obstacleIndex[size_t(h)] = -1;
    }
    if (!OnField(anchor)) return false;
    b.obstacleIndex[size_t(anchor)] = -1;
    b.field.obstacleBits[size_t(anchor)] &= uint8_t(~kCellObstacleOrigin);
    o.present = false;
    if (mod::HdPlus()) {  // HD+'s HiHook 0x466710 (HD_SOD 0x010985c0): a removed obstacle's rounds do not run out again
        mod::NoteChange("HD+: a removed obstacle's rounds");
        o.duration = -1;
    }
    return true;
}

namespace {

// The common tail: the damage (and a land mine's removal), powEffect, checkRebirth.
// The hit of a fire wall, land mine (removeIndex: the mine) or moat (the callers stopped a walking stack's walk sample
// first): the damage with its message (attacker: the spell or the moat's text), the mine's explosion (sound, the
// effect over the stack), powEffect, the walk sample again for the survivors, checkRebirth.
enum class Trap { FireWall, LandMine, Moat };
bool Hurt(Battle& b, StackRef self, int32_t damage, const CombatContext& c, Random& rng, Trap trap, bool walking,
          int32_t removeIndex = -1) {
    const bool shown = Shown(b);
    const std::optional<int32_t> killed = ApplyPhysicalDamage(b.At(self), damage);
    if (!killed) return false;
    if (shown) {
        BattleView& v = *b.view;
        const std::string attacker = trap == Trap::Moat     ? v.MoatName(int32_t(int8_t(b.field.townType)))
                                     : trap == Trap::LandMine ? v.SpellName(kSpellLandMine)
                                                              : v.SpellName(kSpellFireWall);
        v.DamageMessage(attacker, 1, damage, self, *killed);
    }
    if (removeIndex >= 0 && !RemoveObstacle(b, removeIndex)) return false;
    int32_t sound = -1;
    if (shown && trap == Trap::LandMine) {
        sound = b.view->PlaySound("landkill.wav");
        b.At(self).fireShieldAnimation = 1;  // +0x20: show the effect
    }
    if (!AfterHit(b, c, rng, trap == Trap::LandMine ? kEffectLandMineExplosion : -1, true)) return false;
    if (shown) {
        if (trap == Trap::LandMine) b.view->WaitSound(sound);
        if (b.At(self).count > 0 && walking) b.view->PlaySample(self, kSampleWalk);
    }
    return CheckRebirth(b, rng);
}

// checkFireWall GOG 0x59fcd0 (bit 4) and checkLandmine (bit 3; not the owner's side, not yet triggered; removed after).
std::optional<bool> ObstacleSpell(Battle& b, int32_t hex, StackRef self, bool mine, bool walking,
                                  const CombatContext& c, Random& rng) {
    if (b.At(self).count == 0) return false;
    if (!(b.field.obstacleBits[size_t(hex)] & (mine ? kCellLandMine : kCellFireWall))) return false;
    const int32_t idx = b.obstacleIndex[size_t(hex)];
    if (idx < 0 || size_t(idx) >= b.obstacles.size()) return H3_REFUSED;
    const Battle::Obstacle& ob = b.obstacles[size_t(idx)];
    if (mine && (b.At(self).side == ob.ownerSide || ob.triggered)) return false;
    if (ob.ownerSide < 0 || ob.ownerSide > 1) return H3_REFUSED;  // the hero array read outside its entries
    const int32_t spell = mine ? kSpellLandMine : kSpellFireWall;
    // army::getController GOG 0x442690 not called: modifySpellDamage's affectedHero argument, which it never reads
    const std::optional<double> chance = CastWorkChance(b, spell, ob.ownerSide, self, false, true, c);
    if (!chance) return H3_REFUSED;
    if (mine ? !(*chance > 0.0) : *chance <= 0.0) return false;
    // army::stopSample(walk) before modifySpellDamage's message (GOG 0x59fb40 / 0x59fcd0; parity P4: ours stopped it
    // after the message).
    if (walking && Shown(b)) b.view->StopSample(self, kSampleWalk);
    const std::optional<int32_t> d =
        SpellDamageOnTarget(ob.damage, spell, b.field.heroes[size_t(ob.ownerSide)], &b.At(self), c);
    if (d && Shown(b)) b.view->SpellDamageMessage(self, ob.damage, *d);  // printResult
    if (!d || !Hurt(b, self, *d, c, rng, mine ? Trap::LandMine : Trap::FireWall, walking, mine ? idx : -1))
        return H3_REFUSED;
    return true;
}

// applyMoatDamage: SoD maps, a moat hex, the town's damage (the 0x63bd18 table).
std::optional<bool> MoatDamage(Battle& b, int32_t hex, StackRef self, bool walking, const CombatContext& c,
                               const PathConstants& k, Random& rng) {
    // Inlined here: combatManager::applyMoatDamage GOG 0x469e50 (this helper is its body).
    if (c.mapKind <= 1 || b.At(self).count == 0) return false;
    // A moat without a town: isInMoat (past the first row) or the damage reads the town's type through NULL.
    if (b.field.hasMoat && !b.field.hasTown) return H3_REFUSED;
    if (!InMoat(hex, b.field, *c.constants)) return false;
    if (walking && Shown(b)) b.view->StopSample(self, kSampleWalk);  // before the town's damage is read
    const int32_t amount = k.siegeHitPoints[size_t(int32_t(int8_t(b.field.townType)) + 128)];
    if (amount == 0) return false;
    if (!Hurt(b, self, amount, c, rng, Trap::Moat, walking)) return H3_REFUSED;
    return true;
}

}  // namespace

std::optional<bool> ArmyCheckObstacleAttacks(Battle& b, StackRef self, const CombatContext& c, const PathConstants& k,
                                             Random& rng, bool walking) {
    if (b.At(self).type == kArrowTower) return false;
    return CheckObstacleAttacks(b, self, c, k, rng, walking);
}

std::optional<bool> CheckObstacleAttacks(Battle& b, StackRef self, const CombatContext& c, const PathConstants& k,
                                         Random& rng, bool walking) {
    // Inlined here: combatManager::checkLandmine GOG 0x59fb40 (ObstacleSpell with mine = true).
    if ((!b.field.hidden && !Shown(b)) || !ValidRef(self)) return H3_REFUSED;
    bool hit = false, moat = false;
    const int32_t pos = b.At(self).position;
    if (!OnField(pos)) return H3_REFUSED;
    if (!b.traversed[size_t(pos)]) {
        b.traversed[size_t(pos)] = 1;
        for (bool mine : {false, true}) {
            const std::optional<bool> r = ObstacleSpell(b, pos, self, mine, walking, c, rng);
            if (!r) return H3_REFUSED;
            if (*r) hit = true;
        }
        const std::optional<bool> m = MoatDamage(b, pos, self, walking, c, k, rng);
        if (!m) return H3_REFUSED;
        if (*m) hit = moat = true;
    }
    if (b.At(self).info.flags & kDoubleWide) {
        const int32_t second = SecondHex(b.At(self));
        if (!OnField(second)) return H3_REFUSED;
        if (!b.traversed[size_t(second)]) {
            b.traversed[size_t(second)] = 1;
            for (bool mine : {false, true}) {
                const std::optional<bool> r = ObstacleSpell(b, second, self, mine, walking, c, rng);
                if (!r) return H3_REFUSED;
                if (*r) hit = true;
            }
            if (!moat) {
                const std::optional<bool> m = MoatDamage(b, second, self, walking, c, k, rng);
                if (!m) return H3_REFUSED;
                if (*m) return true;
            }
        }
    }
    return hit;
}

std::optional<bool> WalkTo(Battle& b, CombatSearch& s, StackRef self, int32_t dest, bool turnBack,
                           const CombatContext& c, const PathConstants& k, Random& rng) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown(b); endWalk's test is EndWalk's)
    const bool shown = Shown(b);
    if ((!b.field.hidden && !shown) || !ValidRef(self)) return H3_REFUSED;
    {
        BattleStack& a = b.At(self);
        a.targetIndex = -1;
        a.targetSide = -1;
    }
    const std::optional<bool> found = FindPath(b, s, self, dest, false, k);
    if (!found) return H3_REFUSED;
    if (!*found) return false;
    const int32_t orientation = b.At(self).orientation;
    // Inlined here: eraseItem GOG 0x43ea00 (GOG inlines removeAura here; ours: RemoveAura -> EraseLast).
    if (!RemoveAura(b, self) || !RemoveBinding(b, self)) return H3_REFUSED;
    bool ok = true;
    const int32_t length = int32_t(s.path.size());
    int32_t last = 0;
    if (!b.tacticsPhase) {
        last = length - StackSpeed(b.At(self));
        if (last < 0) last = 0;
    }
    int32_t i = length - 1;
    bool first = true;
    b.At(self).skipCountDraw = 1;  // +0x30: moving
    b.At(self).hexesTraveled = i - last + 1;
    // A step's hex (and a double-wide stack's tail there) stops the walk on a moat or quicksand/landmine cell.
    auto stops = [&](int32_t hex) -> std::optional<bool> {
        if (!OnField(hex)) return H3_REFUSED;
        if (s.moat[size_t(hex)]) return true;
        if (b.field.obstacleBits[size_t(hex)] & kCellQuicksand) {
            const int32_t o = b.obstacleIndex[size_t(hex)];
            if (o < 0 || size_t(o) >= b.obstacles.size()) return H3_REFUSED;
            b.obstacles[size_t(o)].triggered = 1;
            return true;
        }
        return false;
    };
    for (; i >= last; --i) {
        const int32_t pathHex = s.path[size_t(i)];
        if (!OnField(pathHex)) return H3_REFUSED;
        const int32_t dir = int32_t((s.cells[size_t(pathHex)].flags >> kCombatCellDirShift) & kCombatCellDirMask);
        BattleStack& a = b.At(self);
        const std::optional<int32_t> next = RelativeHex(a, b, a.position, dir);
        if (!next) return H3_REFUSED;
        if (ShouldLowerDoor(b, a, *next)) {
            if (!first) {
                if (!EndWalk(b, self)) return H3_REFUSED;
                b.At(self).animation = kSeqWait;
                b.At(self).animationFrame = 0;
                if (shown) b.view->DrawFrame(true, false, false, 0, true, false);
            }
            LowerDoor(b);
            if (shown) b.view->NullExtent();
            first = true;
        }
        std::optional<bool> stop = stops(*next);
        if (!stop) return H3_REFUSED;
        if (*stop) {
            last = i;
            ok = false;
        }
        if (a.info.flags & kDoubleWide) {
            const std::optional<int32_t> head = RelativeHex(a, b, a.position, dir);
            if (!head) return H3_REFUSED;
            stop = stops(*head + TailOffset(a));
            if (!stop) return H3_REFUSED;
            if (*stop) {
                last = i;
                ok = false;
            }
        }
        if (!Walk(b, self, dir, i == last, first)) return H3_REFUSED;
        first = false;
        if (!ArmyCheckObstacleAttacks(b, self, c, k, rng, i != last)) return H3_REFUSED;
        if (b.At(self).count <= 0) {
            ok = false;
            break;
        }
    }
    if (b.At(self).count > 0) {
        if (b.At(self).orientation != orientation && turnBack && !TurnShown(b, self, true)) return H3_REFUSED;
        if (!AddAura(b, self)) return H3_REFUSED;
        b.At(self).animation = kSeqWait;
        b.At(self).animationFrame = 0;
    }
    b.At(self).skipCountDraw = 0;
    if (shown) b.view->DrawFrame(true, false, false, 0, true, false);
    TestRaiseDoor(b);
    return ok;
}

namespace {

// fly and teleport: whether the stack turns (it faces away from the destination's column).
bool TurnsFor(const BattleStack& a, int32_t hex) {
    const int32_t to = hex % kHexColumns, from = a.position % kHexColumns;
    if (to < from) return a.orientation == 1;
    if (from < to) return a.orientation == 0;
    return false;
}

// The landing of fly and teleport: a stack facing away turns (a double-wide one lands one cell nearer), leaves its
// cells (the hidden fly does not: the original's removeArmyFromGrid is inside its visible branch) and takes the
// destination. Visible: the setup, the turn's animation, the take-off and landing sequences around the move.
bool Land(Battle& b, StackRef self, int32_t hex, bool leave, bool fly) {
    const bool shown = Shown(b);
    BattleStack& a = b.At(self);
    const bool turns = TurnsFor(a, hex);
    if ((a.info.flags & kDoubleWide) && turns) hex += TailOffset(a);
    if (shown && !b.view->SetupAnimation(self)) return false;
    if (turns && !TurnShown(b, self, true)) return false;
    if (shown) {
        BattleView& v = *b.view;
        if (fly) b.At(self).skipCountDraw = 1;
        v.PlaySample(self, kSamplePreWalk);
        if (!v.PlayAnimation(self, kSeqStartMoving, -1, 0)) return false;
        if (fly) {
            v.PlaySample(self, kSampleWalk);
            if (!RemoveFromGrid(b, self) || !v.FlyFrames(self, hex)) return false;
        }
    }
    // HD+'s HiHook 0x4b4b84 on the flight's placeArmyInGrid (HD_SOD 0x01097ae0): in a hidden battle the stack leaves its
    // cells here too, so a flyer is no longer found where it came from.
    if (fly && !shown && mod::HdPlus()) {
        mod::NoteChange("HD+: a hidden flight leaves its cells");
        leave = true;
    }
    if (leave && !RemoveFromGrid(b, self)) return false;
    if (!PlaceInGrid(b, self, hex)) return false;
    b.At(self).position = hex;
    if (shown) {
        BattleView& v = *b.view;
        v.PlaySample(self, kSamplePostWalk);
        if (fly) {
            if (!v.HasSample(self, kSampleWalk)) return false;  // stopSample without a null test
            v.StopSample(self, kSampleWalk);
        }
        if (!v.PlayAnimation(self, kSeqStopMoving, -1, 0) || !v.PlayAnimation(self, kSeqWait, 1, 0)) return false;
        if (fly) b.At(self).skipCountDraw = 0;
    }
    return CancelSpellType(b, self, 0);
}

}  // namespace

// ui only: army::drawToBuffer GOG 0x43e140, heroWindowManager::updateScreen GOG 0x602bd0 (the flight's frames)
// ui only: GameTime::get GOG 0x4f82e0 (the flight's frame pacing): the view's FlyFrames (Land).
bool Fly(Battle& b, StackRef self, int32_t hex) {
    const bool shown = Shown(b);
    if ((!b.field.hidden && !shown) || !ValidRef(self)) return false;
    BattleStack& a = b.At(self);
    if (ShouldLowerDoor(b, a, hex)) {
        a.animation = kSeqWait;
        a.animationFrame = 0;
        if (shown) b.view->DrawFrame(true, false, false, 0, true, false);
        LowerDoor(b);
    }
    return Land(b, self, hex, false, true);
}

bool Teleport(Battle& b, StackRef self, int32_t hex) {
    if ((!b.field.hidden && !Shown(b)) || !ValidRef(self)) return false;
    return Land(b, self, hex, true, false);
}

std::optional<bool> FlyTo(Battle& b, StackRef self, int32_t hex, bool turnBack, bool teleport, const CombatContext& c,
                          const PathConstants& k, Random& rng) {
    const bool shown = Shown(b);
    if ((!b.field.hidden && !shown) || !ValidRef(self)) return H3_REFUSED;
    if (!OnField(hex)) return true;
    const int32_t orientation = b.At(self).orientation;
    if (!RemoveAura(b, self) || !RemoveBinding(b, self)) return H3_REFUSED;
    if (!(teleport ? Teleport(b, self, hex) : Fly(b, self, hex))) return H3_REFUSED;
    if (!AddAura(b, self)) return H3_REFUSED;
    if (b.At(self).orientation != orientation && turnBack && !TurnShown(b, self, true)) return H3_REFUSED;
    if (shown && !b.view->PlayAnimation(self, kSeqWait, 1, 0)) return H3_REFUSED;
    if (!ArmyCheckObstacleAttacks(b, self, c, k, rng)) return H3_REFUSED;
    TestRaiseDoor(b);
    return true;
}

std::optional<bool> ValidFlight(const Battle& b, StackRef self, int32_t hex, bool ignoreTarget) {
    if (!OnField(hex)) return false;
    const BattleStack& a = b.At(self);
    if (ignoreTarget || a.targetSide == -1 || a.targetIndex == -1) {
        if (StackSpeed(a) < HexDistance(a.position, hex) && !b.tacticsPhase) return false;
        return CanFit(b, self, hex);
    }
    // findFlyerAttackCell(start, target): a neighbour of the target cell within the speed of start whose hex (shifted
    // by start's offset from the stack's head) the stack fits on.
    auto attackCell = [&](int32_t start, int32_t target) -> std::optional<bool> {
        if (!OnField(target)) return H3_REFUSED;  // the adjacency row outside the table
        for (int32_t dir = 0; dir < kHexDirections; ++dir) {
            const int32_t adjacent = b.adjacency[size_t(target) * kHexDirections + size_t(dir)];
            const int32_t h = adjacent - start + a.position;
            if (adjacent < 0 || !OnField(h) || HexDistance(start, adjacent) > StackSpeed(a)) continue;
            const std::optional<bool> fits = CanFit(b, self, h);
            if (!fits) return H3_REFUSED;
            if (*fits) return true;
        }
        return false;
    };
    auto fromStack = [&](int32_t target) -> std::optional<bool> {
        const std::optional<bool> head = attackCell(a.position, target);
        if (!head || *head || !(a.info.flags & kDoubleWide)) return head;
        return attackCell(SecondHex(a), target);
    };
    // The target (+0x10 / +0x14) is the stack attacked: its head, then a double-wide target's other cell.
    if (a.targetSide < 0 || a.targetSide > 1 || a.targetIndex < 0 || a.targetIndex >= kStacksPerSide)
        return H3_REFUSED;  // armies[side][slot] outside the array
    const BattleStack& enemy = b.stacks[size_t(a.targetSide)][size_t(a.targetIndex)];
    const std::optional<bool> head = fromStack(enemy.position);
    if (!head || *head || !(enemy.info.flags & kDoubleWide)) return head;
    return fromStack(SecondHex(enemy));
}

std::optional<bool> SimpleMove(Battle& b, CombatSearch& s, StackRef self, int32_t hex, bool turnBack,
                               const CombatContext& c, const PathConstants& k, Random& rng) {
    if ((!b.field.hidden && !Shown(b)) || !ValidRef(self)) return H3_REFUSED;
    {
        BattleStack& a = b.At(self);
        a.targetSide = -1;
        a.targetIndex = -1;
    }
    if (!OnField(hex)) return false;
    const std::optional<bool> fits = CanFit(b, self, hex);
    if (!fits) return H3_REFUSED;
    if (!*fits) return false;
    b.activeStack = StackRef{};
    if (!TurnOffHighlighter(b) || !BeginObstacleTraversal(b, self)) return H3_REFUSED;
    std::optional<bool> r = false;
    const BattleStack& a = b.At(self);
    constexpr uint32_t kFlyer = 1u << 1;
    if (!(a.info.flags & kFlyer) && !IsCreature(a, CreatureId::Devil) && !IsCreature(a, CreatureId::ArchDevil)) {
        r = WalkTo(b, s, self, hex, turnBack, c, k, rng);
    } else {
        b.At(self).destination = hex;
        const std::optional<bool> valid = ValidFlight(b, self, hex, false);
        if (!valid) return H3_REFUSED;
        if (*valid) {
            const bool teleport = !(a.info.flags & kFlyer);
            const std::optional<bool> moved = FlyTo(b, self, hex, turnBack, teleport, c, k, rng);
            if (!moved) return H3_REFUSED;
            r = true;
        }
    }
    if (!r) return H3_REFUSED;
    b.activeStack = self;
    return r;
}

}  // namespace h3::combat
