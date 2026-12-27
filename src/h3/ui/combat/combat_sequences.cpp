// The visible sequences inside the battle's logic: powEffect's frames, a flight, the drawbridge, a resurrection.
// Ported from homm3-decomp (cmbtmgr.cpp powEffect, lowerDoor, raiseDoor; fly.cpp army::fly; spells.cpp
// combatManager::resurrect), then the asm and the Diff_CombatSequence_* tests.
#include <algorithm>
#include "h3/core/refusal.h"
#include <cmath>
#include <cstring>

#include "h3/combat/battle.h"
#include "h3/combat/battle_view.h"
#include "h3/ui/combat/combat_screen.h"
#include "h3/ui/sprite.h"

namespace h3::ui {

using combat::Battle;
using combat::BattleStack;
using combat::StackRef;

namespace {

constexpr uint32_t kImmobilized = 0x200000, kDefending = 0x8000000;
constexpr int32_t kArrowTowerType = combat::kArrowTower;
constexpr CombatLimits kDrawbridgeLimits{365, 211, 542, 380};  // combatManager::s_drawbridgeLimits (GOG 0x694f30)

void RefuseAt(CombatScreen& s, int line) {
    ::h3::refusal::Note("ui/combat/combat_sequences.cpp", line);
    if (!s.refused++) s.refusedAt = line, s.refusedFile = "combat_sequences.cpp";
}
#define Refuse(s) RefuseAt(s, __LINE__)

// markCreatureEffect: the stack's redraw mark (an arrow tower's turret instead).
void MarkCreatureEffect(Battle& b, int32_t side, int32_t slot) {
    BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
    if (st.type == kArrowTowerType)
        combat::MarkTower(b, st);
    else
        b.redraw[size_t(side * combat::kSideStacks + slot)] = 1;
}

uint32_t NextFrameTime(Ui& ui, uint32_t thisFrame, int32_t interval) {
    int32_t lag = int32_t(ui.Time() - thisFrame);
    if (interval > lag) lag = interval;
    return thisFrame + uint32_t(lag);
}

const res::Def* Icon(const CombatScreen& s, int side, int slot) {
    return s.stackSprites[size_t(side)][size_t(slot)];
}

// m_stdIcon->GetNumFrames(seq): the original reads the sprite without a null test.
bool Frames(CombatScreen& s, int side, int slot, int32_t seq, int32_t& out) {
    const res::Def* d = Icon(s, side, slot);
    if (!d) {
        Refuse(s);
        return false;
    }
    out = SpriteFrames(*d, seq);
    return true;
}

// The stacks powEffect walks: m_numArmies[side] of each side (at most the array's 21).
bool Count(CombatScreen& s, const Battle& b, int side, int32_t& n) {
    n = b.stackCount[size_t(side)];
    if (n < 0 || n > combat::kStacksPerSide) {
        Refuse(s);
        return false;
    }
    return true;
}

void Sample(CombatScreen& s, int side, int slot, int32_t id) {
    if (s.playSample) s.playSample(StackRef{int8_t(side), int8_t(slot)}, id);
}

}  // namespace

int8_t stackfield::RemainingFrames(const BattleStack& st) {
    int8_t v;
    std::memcpy(&v, &st.unk04, 1);
    return v;
}
void stackfield::SetRemainingFrames(BattleStack& st, int8_t v) { std::memcpy(&st.unk04, &v, 1); }
int32_t stackfield::PowSequenceComplete(const BattleStack& st) {
    int32_t v;
    std::memcpy(&v, st.unk108, 4);
    return v;
}
void stackfield::SetPowSequenceComplete(BattleStack& st, int32_t v) { std::memcpy(st.unk108, &v, 4); }
int32_t stackfield::FrameInfo(const BattleStack& st, uint32_t offset) {
    int32_t v;
    std::memcpy(&v, st.creatureAnimation + offset, 4);
    return v;
}

bool PowFrames(CombatScreen& s, Battle& b, int32_t effect, bool resetLimit) {
    if (b.field.hidden) return true;
    const int refused = s.refused;
    for (int side = 0; side < combat::kSides; ++side) {
        int32_t n;
        if (!Count(s, b, side, n)) return false;
        for (int32_t slot = 0; slot < n; ++slot) {
            BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
            const int32_t ft = stackfield::FrameType(st);
            stackfield::ShowRangeFrames(st) = uint8_t(ft == combat::kSeqShootUp || ft == combat::kSeqShoot ||
                                                      ft == combat::kSeqShootDown);
            stackfield::NextFrameType(st) = -1;
            if (st.hasLosses || stackfield::ShowAttackFrames(st)) {
                int32_t next;
                if (stackfield::ShowAttackFrames(st))
                    next = stackfield::AttackFrameType(st);
                else if (st.isDead)
                    next = combat::kSeqDeath;
                else if (st.info.flags & kDefending)
                    next = combat::kSeqDefend;
                else
                    next = combat::kSeqWince;
                stackfield::NextFrameType(st) = int8_t(next);
                int32_t frames;
                if (!Frames(s, side, slot, next, frames)) return false;
                int8_t remaining = int8_t(frames);
                if (next == ft) --remaining;
                stackfield::SetRemainingFrames(st, remaining);
                if (stackfield::DrawPriority(st) < 5) stackfield::DrawPriority(st) = 5;
            }
            stackfield::SetPowSequenceComplete(st, 0);
        }
    }
    bool showPow = false;
    if (effect != -1)
        for (int side = 0; side < combat::kSides; ++side)
            for (int32_t slot = 0; slot < b.stackCount[size_t(side)]; ++slot)
                if (stackfield::ShowPowEffect(b.stacks[size_t(side)][size_t(slot)])) showPow = true;
    if (showPow && !LoadSpellEffect(s, effect)) showPow = false;
    int32_t numFrames = showPow ? SpriteFrames(*s.powSprite, 0) : 0;
    int32_t attackFrames = 0, winceFrames = 0;
    for (int side = 0; side < combat::kSides; ++side)
        for (int32_t slot = 0; slot < b.stackCount[size_t(side)]; ++slot) {
            BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
            int32_t f;
            if (stackfield::ShowAttackFrames(st)) {
                if (!Frames(s, side, slot, stackfield::AttackFrameType(st), f)) return false;
                attackFrames = std::max(attackFrames, f);
            } else if (st.isDead) {
                if (!Frames(s, side, slot, combat::kSeqDeath, f)) return false;
                winceFrames = std::max(winceFrames, f);
            } else if (st.hasLosses) {
                if (!Frames(s, side, slot, combat::kSeqWince, f)) return false;
                winceFrames = std::max(winceFrames, f);
            }
        }
    numFrames = std::max(std::max(numFrames, winceFrames), attackFrames);
    numFrames = std::max(numFrames, winceFrames + attackFrames - 1);
    if (resetLimit) ResetLimitCreature(s, b);
    for (int side = 0; side < combat::kSides; ++side)
        for (int32_t slot = 0; slot < b.stackCount[size_t(side)]; ++slot) {
            BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
            if (!(st.info.flags & kImmobilized) &&
                (st.hasLosses || stackfield::ShowAttackFrames(st) || stackfield::ShowRangeFrames(st)))
                MarkCreatureEffect(b, side, slot);
        }
    ComputeMaxExtent(s, b);
    if (effect != -1 && s.immersion && effect >= 0 && effect < kMagicAnimations)
        s.immersion(s.data.tables->spellEffects[size_t(effect)].name.c_str());
    for (int32_t frameCount = 0; frameCount < numFrames; ++frameCount) {
        const int32_t winceStartOffset = numFrames - frameCount - 1;
        for (int side = 0; side < combat::kSides; ++side)
            for (int32_t slot = 0; slot < b.stackCount[size_t(side)]; ++slot) {
                BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
                int32_t& ft = stackfield::FrameType(st);
                int32_t& fi = stackfield::FrameIndex(st);
                if (stackfield::ShowRangeFrames(st) && ft != combat::kSeqWait) {
                    int32_t f;
                    if (!Frames(s, side, slot, ft, f)) return false;
                    if (fi < f - 1) {
                        ++fi;
                    } else {
                        ft = combat::kSeqWait;
                        fi = 0;
                    }
                }
                const int32_t next = stackfield::NextFrameType(st);
                if (next == -1 || stackfield::PowSequenceComplete(st)) continue;
                bool step = stackfield::ShowAttackFrames(st) || winceStartOffset <= stackfield::RemainingFrames(st) ||
                            (attackFrames && frameCount >= attackFrames - 1);
                if (!step && !attackFrames) {
                    if (ft != combat::kSeqWince) {
                        step = true;
                    } else {
                        int32_t f;
                        if (!Frames(s, side, slot, ft, f)) return false;
                        step = fi < f - 1;
                    }
                }
                if (!step) continue;
                if (ft != next) {
                    if (stackfield::ShowAttackFrames(st))
                        Sample(s, side, slot, combat::kSampleAttack);
                    else if (next == combat::kSeqWince)
                        Sample(s, side, slot, combat::kSampleWince);
                    else if (next == combat::kSeqDeath)
                        Sample(s, side, slot, combat::kSampleDie);
                    else if (next == combat::kSeqDefend)
                        Sample(s, side, slot, combat::kSampleDefend);
                    ft = next;
                    fi = 0;
                    continue;
                }
                int32_t f;
                if (!Frames(s, side, slot, ft, f)) return false;
                if (fi < f - 1) {
                    ++fi;
                } else if (ft != combat::kSeqWait && ft != combat::kSeqDeath) {
                    ft = combat::kSeqWait;
                    fi = 0;
                    stackfield::SetPowSequenceComplete(st, 1);
                }
            }
        if (showPow && frameCount < SpriteFrames(*s.powSprite, 0)) s.powFrameIndex = frameCount;
        DrawFrame(s, b, false, true, false, 100, true, true);
        UpdateCombatArea(s, b, s.extent);
    }
    return s.refused == refused;
}

bool PowSettle(CombatScreen& s, Battle& b, bool resetLimit) {
    if (b.field.hidden) return true;
    const int refused = s.refused;
    for (bool changed = true; changed;) {
        changed = false;
        for (int side = 0; side < combat::kSides; ++side)
            for (int32_t slot = 0; slot < b.stackCount[size_t(side)]; ++slot) {
                BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
                int32_t& ft = stackfield::FrameType(st);
                if (ft == combat::kSeqWait) continue;
                int32_t f;
                if (!Frames(s, side, slot, ft, f)) return false;
                if (stackfield::FrameIndex(st) < f - 1) {
                    ++stackfield::FrameIndex(st);
                    changed = true;
                } else if (ft != combat::kSeqDeath) {
                    ft = combat::kSeqWait;
                    stackfield::FrameIndex(st) = 0;
                    changed = true;
                }
            }
        if (changed) DrawFrame(s, b, true, true, false, 100, true, true);
    }
    if (resetLimit) ResetLimitCreature(s, b);
    return s.refused == refused;
}

bool FlyFrames(CombatScreen& s, Battle& b, StackRef r, int32_t dest) {
    if (b.field.hidden) return true;
    Ui& ui = *s.ui;
    BattleStack& st = b.At(r);
    const res::Def* icon = Icon(s, r.side, r.index);
    if (!icon || st.position < 0 || st.position >= combat::kHexCount || dest < 0 || dest >= combat::kHexCount) {
        Refuse(s);
        return false;
    }
    const int32_t startX = b.squareX[size_t(st.position)], startY = b.squareY[size_t(st.position)];
    const int32_t spanX = b.squareX[size_t(dest)] - startX, spanY = b.squareY[size_t(dest)] - startY;
    int32_t loops = int32_t(std::sqrt(double(spanX * spanX + spanY * spanY)));
    const int32_t pixelSpan = stackfield::FrameInfo(st, 0x50);
    if (pixelSpan > 0)
        loops = (loops + pixelSpan / 2) / pixelSpan;
    else
        loops = 1;
    // CRANIM's flight distance is 1.00 for every flier: a span of 115 pixels, so a flight shorter than 58 pixels (one
    // hex: 44 or 47) has no loop. The original's steps are then a float division by zero (x87, masked: infinities)
    // that nothing reads: the loop does not run, nothing is drawn and the stack lands (2026-11-30: ours refused here,
    // which stopped every visible battle in which a flier moved one hex).
    const float stepX = loops ? float(spanX) / float(loops) : 0.0f, stepY = loops ? float(spanY) / float(loops) : 0.0f;
    stackfield::FrameType(st) = combat::kSeqWalk;
    const int32_t flaps = SpriteFrames(*icon, combat::kSeqWalk);
    const std::optional<float> speedFactor = CombatSpeedFactor(s);
    if (!speedFactor) {  // s_combatSpeedMod indexed unchecked
        Refuse(s);
        return false;
    }
    // No flap frames: the period's float division by zero is never used (the inner loop only resets the frame index).
    if (loops == 0) return true;
    if (flaps == 0) return stackfield::FrameIndex(st) = 0, true;
    if (ui.battleFrameMissed) DrawFrame(s, b, false, false, false, 0, true, false);
    float x = float(startX), y = float(startY);
    const int32_t period = combat::Ftol(double(float(stackfield::FrameInfo(st, 0x48))) *
                                        double(*speedFactor) / double(float(flaps)));
    for (int32_t loop = 0; loop < loops; ++loop)
        for (stackfield::FrameIndex(st) = 0; stackfield::FrameIndex(st) < flaps; ++stackfield::FrameIndex(st)) {
            CombatLimits total = s.extent;
            // The steps per flap are float (GOG 0x4b4c7b stores each quotient once, before the loop), so the
            // sums in float are the original's (parity P4 checked the asm).
            x += stepX / float(flaps);
            y += stepY / float(flaps);
            s.postGrid->Draw(s.extent.minX, s.extent.minY, s.extent.Width(), s.extent.Height(), ui.Screen(),
                             s.extent.minX, s.extent.minY, false);
            s.extent = kNullLimits;
            s.saveBiggestExtent = 1;
            DrawStack(s, b, r, int32_t(x), int32_t(y), false);
            s.saveBiggestExtent = 0;
            total.Include(s.extent);
            ui.DelayTil(ui.timers[0]);
            ui.timers[0] = NextFrameTime(ui, ui.timers[0], period);
            UpdateCombatArea(s, b, total);
        }
    return true;
}

void DoorFrames(CombatScreen& s, Battle& b, bool lower, int32_t* siegeKind) {
    const int32_t sound = s.playSound ? s.playSound("drawbrg.82m") : -1;
    s.extent = kDrawbridgeLimits;
    if (lower) {
        for (int32_t state = combat::kDrawbridgeUp; state >= combat::kDrawbridgeDown; --state) {
            *siegeKind = state;
            DrawFrame(s, b, true, false, true, 100, true, true);
        }
    } else {
        for (int32_t state = combat::kDrawbridgeDown; state <= combat::kDrawbridgeUp; ++state) {
            *siegeKind = state;
            DrawFrame(s, b, true, false, true, 100, true, true);
        }
    }
    if (s.waitSound) s.waitSound(sound);
}

bool ResurrectFrames(CombatScreen& s, Battle& b, StackRef r, int32_t effect) {
    if (b.field.hidden) return true;
    BattleStack& st = b.At(r);
    LoadSpellEffect(s, effect);
    const int32_t powFrames = s.powSprite ? SpriteFrames(*s.powSprite, 0) : 0;
    int32_t deathFrames;
    if (!Frames(s, r.side, r.index, combat::kSeqDeath, deathFrames)) return false;
    const int32_t frames = std::max(powFrames, deathFrames);
    stackfield::ShowPowEffect(st) = 1;
    if (s.immersion && effect >= 0 && effect < 83) s.immersion(s.data.tables->spellEffects[size_t(effect)].name.c_str());
    for (int32_t i = 0; i < frames; ++i) {
        s.powFrameIndex = i;
        if (stackfield::FrameType(st) == combat::kSeqDeath) {
            if (i < deathFrames) {
                stackfield::FrameIndex(st) = deathFrames - i - 1;
            } else {
                stackfield::FrameType(st) = combat::kSeqWait;
                stackfield::FrameIndex(st) = 0;
            }
        }
        DrawFrame(s, b, true, false, false, 100, true, true);
    }
    return true;
}

}  // namespace h3::ui
