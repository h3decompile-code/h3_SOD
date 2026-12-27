// A shot's visible part: army::animateMissile (the shooting sequence, then the missile's flight),
// combatManager::getMissileStartingPosition, shootMissile and shootAnimatedMissile (the enchanter's magic arrow).
// Ported from homm3-decomp (army.cpp, cmbtmgr.cpp, spells.cpp animateMagicArrow), then the asm and the
// Diff_CombatSequence_* tests. The rays' combatManager::doBolt is DoBolt (combat_bolts.cpp).
#include <cmath>
#include "h3/core/refusal.h"
#include <cstdlib>
#include <cstring>
#include <functional>

#include "h3/combat/battle.h"
#include "h3/combat/battle_view.h"
#include "h3/combat/siege.h"
#include "h3/mod/options.h"
#include "h3/ui/combat/combat_screen.h"
#include "h3/ui/sprite.h"

namespace h3::ui {

using combat::Battle;
using combat::BattleStack;
using combat::StackRef;

namespace {

using content::CreatureId;
constexpr int32_t kEnchanter = Raw(CreatureId::Enchanter), kArrowTowerType = combat::kArrowTower;
constexpr uint32_t kShootsRay = 0x800;
// The enchanter's magic arrow (spells.cpp g_magicArrowSprites GOG 0x6421ec, g_magicArrowAngles 0x642200).
const char* const kMagicArrowSprites[5] = {"c20spx0.def", "c20spx1.def", "c20spx2.def", "c20spx3.def", "c20spx4.def"};
const float kMagicArrowAngles[5] = {0.0f, -16.0f, -34.0f, -56.0f, -83.0f};

void RefuseAt(CombatScreen& s, int line) {
    ::h3::refusal::Note("ui/combat/combat_missiles.cpp", line);
    if (!s.refused++) s.refusedAt = line, s.refusedFile = "combat_missiles.cpp";
}
#define Refuse(s) RefuseAt(s, __LINE__)

int16_t MissileOffset(const uint8_t* info, int i) {
    int16_t v;
    std::memcpy(&v, info + 2 * i, 2);
    return v;
}
float ArrowAngle(const uint8_t* info, int i) {
    float v;
    std::memcpy(&v, info + 0x0c + 4 * i, 4);
    return v;
}

// The missile's frame by the flight's angle (shootMissile / shootAnimatedMissile: the double stored, then narrowed;
// an angle never below the averages takes the last frame).
int32_t AngleIndex(int32_t deltaX, int32_t deltaY, int32_t count, const float* angles) {
    if (deltaX == 0) return deltaY > 0 ? count - 1 : 0;
    const double degrees = deltaX < 0 ? std::atan(double(deltaY) / deltaX) * 57.2957763671875
                                      : std::atan(double(deltaY) / -deltaX) * 57.2957763671875;
    const float angle = float(degrees);
    int32_t index;
    for (index = 1; index < count; ++index)
        if ((angles[index - 1] + angles[index]) / 2.0f < angle) break;
    return index < count ? index - 1 : count - 1;
}

// The flight loop of shootMissile and shootAnimatedMissile: steps of (addX, addY); each step the saved pixels back,
// the missile drawn over the new place, the union of the old and new rectangles shown, then paced.
// restoreFieldOnly: army::animateMissile's copy of the loop, where HD puts the saved pixels back inside the 800x600
// field only (0x43f413, 0x43f57a: HD_SOD 0x01013300), so that what the missile left beyond the edge stays, as in HD.
void Flight(CombatScreen& s, const res::Def& missile, int32_t startX, int32_t startY, int32_t deltaX, int32_t deltaY,
            int32_t nframes, int32_t frame, bool animated, bool restoreFieldOnly = false) {
    Ui& ui = *s.ui;
    const bool flipped = deltaX < 0;
    int32_t addX, addY;
    if (nframes > 0) {
        addX = deltaX / nframes;
        addY = deltaY / nframes;
    } else {
        addX = deltaX;
        addY = deltaY;
    }
    const int32_t width = int32_t(missile.width), height = int32_t(missile.height);
    int32_t x = startX - width / 2, y = startY - height / 2;
    Bitmap16 saved(width, height);
    const auto restore = [&](Bitmap16& to, int offX, int offY, int32_t left, int32_t top) {
        if (!restoreFieldOnly || Layout().Plain()) {
            saved.Draw(0, 0, width, height, to, offX + left, offY + top, false);
            return;
        }
        const int32_t x0 = std::max(left, 0), y0 = std::max(top, 0);
        const int32_t w = std::min(left + width, 800) - x0, h = std::min(top + height, 600) - y0;
        if (w > 0 && h > 0) saved.Draw(x0 - left, y0 - top, w, h, to, offX + x0, offY + y0, false);
    };
    CombatLimits area = kNullLimits;
    const int32_t delay = combat::Ftol(double(CombatSpeedFactor(s).value_or(1.0f)) * 33.0);
    int offX = 0, offY = 0;  // the missile flies over the whole surface: HD clips it at no edge of the field
    Bitmap16& screen = ui.wm->Surface(offX, offY);
    for (int32_t step = 0; step < nframes; ++step) {
        const uint32_t next = ui.Time() + uint32_t(delay);
        if (step != 0) {
            restore(screen, offX, offY, x, y);
            area = {x, y, x + width - 1, y + height - 1};
            x += addX;
            y += addY;
        }
        saved.Grab(screen, offX + x, offY + y);
        SpriteDraw(missile, ui.blend, 0, frame, 0, 0, width, height, screen, offX + x, offY + y, flipped, true);
        area.Include({x, y, x + width - 1, y + height - 1});
        area.Clip(kCombatAreaLimits);
        ui.wm->UpdateScreen(area.minX, area.minY, area.Width(), area.Height());
        if (animated && ++frame >= SpriteFrames(missile, 0)) frame = 0;
        ui.DelayTil(next);
    }
    restore(screen, offX, offY, x, y);
    // No step ran: the original draws its fresh heap bitmap back (garbage; ours zeros) - only a host's note.
    if (nframes <= 0 && ui.host) ui.host->UnsetPixels();
    ui.wm->UpdateScreen(x, y, width, height);
}

}  // namespace

void MissileStart(const uint8_t* info, int32_t x, int32_t y, int32_t facing, int32_t destX, int32_t destY,
                  const res::Def* missile, int32_t* startX, int32_t* startY, int32_t* armyDir, int32_t* missileFrame) {
    *startX = facing ? x + MissileOffset(info, 2) : x - MissileOffset(info, 2);
    *startY = y + MissileOffset(info, 3);
    const int32_t deltaX = destX - *startX, deltaY = destY - *startY;
    float angle;
    if (!deltaX)
        angle = deltaY > 0 ? 90.0f : -90.0f;
    else
        angle = float(std::atan(-double(deltaY) / std::fabs(double(deltaX))) * 57.29577951471995);
    if (missile) {
        const int32_t frames = SpriteFrames(*missile, 0);
        int32_t frame = 1;
        while (frame < frames && (ArrowAngle(info, frame - 1) + ArrowAngle(info, frame)) / 2.0f >= angle) ++frame;
        *missileFrame = frame - 1;
    } else {
        *missileFrame = 0;
    }
    int offset;
    if (angle > 25.0) {
        *armyDir = combat::kSeqShootUp;
        offset = 0;
    } else if (angle > -25.0) {
        *armyDir = combat::kSeqShoot;
        offset = 1;
    } else {
        *armyDir = combat::kSeqShootDown;
        offset = 2;
    }
    *startX = facing ? x + MissileOffset(info, 2 * offset) : x - MissileOffset(info, 2 * offset);
    *startY = y + MissileOffset(info, 2 * offset + 1);
}

// combatManager::shootMissile GOG 0x468220: a frame drawn, then the missile's flight (Flight).
bool ShootMissile(CombatScreen& s, Battle& b, int32_t startX, int32_t startY, int32_t destX, int32_t destY,
                  const float* angles, const res::Def& missile) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden)
    // Inlined here: GameTime::get GOG 0x4f82e0 (Ui::Time in Flight)
    if (b.field.hidden) return true;
    const int32_t deltaX = destX - startX, deltaY = destY - startY;
    const int32_t distance = int32_t(std::sqrt(double(deltaY * deltaY + deltaX * deltaX)));
    const int32_t frame = AngleIndex(deltaX, deltaY, SpriteFrames(missile, 0), angles);
    DrawFrame(s, b, false, false, false, 0, true, false);
    Flight(s, missile, startX, startY, deltaX, deltaY, (distance + 20) / 40, frame, false);
    return true;
}

// combatManager::shootAnimatedMissile GOG 0x467db0: the picture by the angle, a frame drawn, the animated flight.
bool ShootAnimatedMissile(CombatScreen& s, Battle& b, int32_t startX, int32_t startY, int32_t destX, int32_t destY,
                          int32_t count, const float* angles, const char* const* names) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden)
    // Inlined here: GameTime::get GOG 0x4f82e0 (Ui::Time in Flight)
    if (b.field.hidden) return true;
    const int32_t deltaX = destX - startX, deltaY = destY - startY;
    const int32_t distance = int32_t(std::sqrt(double(deltaY * deltaY + deltaX * deltaX)));
    const int32_t index = AngleIndex(deltaX, deltaY, count, angles);
    res::Def* missile = s.ui->GetSprite(names[index]);
    if (!missile) {
        Refuse(s);
        return false;
    }
    DrawFrame(s, b, false, false, false, 0, true, false);
    Flight(s, *missile, startX, startY, deltaX, deltaY, (distance + 15) / 31, 0, true);
    s.ui->Dispose(missile);
    return true;
}

// combatManager::shootBallisticMissile GOG 0x467a00. Inlined here: combatManager::scrollTo (the fixed viewport's
// stub: false), updateCombatArea(SLimitData) (g_windowManager->updateScreen of the rectangle).
void ShootBallisticMissile(CombatScreen& s, const Battle& b, int32_t startX, int32_t startY, int32_t destX,
                           int32_t destY, const res::Def& missile) {
    if (b.field.hidden) return;  // isQuickCombat
    Ui& ui = *s.ui;
    const int32_t deltaX = int32_t(uint32_t(destX) - uint32_t(startX));
    const int32_t deltaY = int32_t(uint32_t(destY) - uint32_t(startY));
    const int32_t distance =
        int32_t(std::sqrt(double(int32_t(uint32_t(deltaY) * uint32_t(deltaY) + uint32_t(deltaX) * uint32_t(deltaX)))));
    const int32_t nframes = (distance + 10) / 20;
    const double flatness = 2.0 * std::abs(deltaX) / double(nframes);
    const int32_t width = int32_t(missile.width), height = int32_t(missile.height);
    startX -= width / 2;
    startY -= height / 2;
    int32_t x = startX, y = startY;
    Bitmap16 saved(width, height);
    CombatLimits area = kNullLimits;
    const int32_t period = combat::Ftol(double(CombatSpeedFactor(s).value_or(1.0f)) * 100.0);
    int offX = 0, offY = 0;  // as Flight's
    Bitmap16& screen = ui.wm->Surface(offX, offY);
    int32_t frame = 0;
    for (int32_t step = 0; step < nframes; ++step) {
        const uint32_t next = ui.Time() + uint32_t(period);
        if (step != 0) {
            area = {x, y, x + width - 1, y + height - 1};
            x = startX + deltaX * step / nframes;
            y = combat::Ftol((deltaY - flatness * (nframes - step)) * step / double(nframes) + startY);
        }
        saved.Grab(screen, offX + x, offY + y);
        SpriteDraw(missile, ui.blend, 0, frame, 0, 0, width, height, screen, offX + x, offY + y, false, true);
        area.Include({x, y, x + width - 1, y + height - 1});
        area.Clip(kCombatAreaLimits);
        ui.wm->UpdateScreen(area.minX, area.minY, area.Width(), area.Height());
        saved.Draw(0, 0, width, height, screen, offX + x, offY + y, false);
        if (++frame >= SpriteFrames(missile, 0)) frame = 0;
        ui.DelayTil(next);
    }
}

// army::attackWall(wall, levelsDestroyed) GOG 0x445fd0, the visible path (after isQuickCombat): the shooting pose
// from the angle to the section's impact point (the straight pair of missile offsets first, then the pose's), the
// attack cycle, the stone's arc (shootBallisticMissile), then the rock (a miss, CSGRCK.DEF) or the explosion
// (SGEXPL.DEF) over the impact point, the wall damaged on the explosion's frame 5. Inlined here: resetLimitCreature
// 0x493710, markCreatureEffect, ResourceManager::GetSprite 0x55c7b0 / Dispose, CSprite::Draw 0x47bcf0, scrollTo (the
// fixed screen never scrolls), updateCombatArea(SLimitData); the samples are the host's (WallMiss.82m / WallHit.82m,
// the stack's shoot sample; shootWaited: waitSample of the shoot sample, before the hit sample's).
bool WallShotFrames(CombatScreen& s, Battle& b, StackRef self, int32_t wall, int32_t levels,
                    const std::function<void()>& damage, const std::function<void()>& shootWaited) {
    if (b.field.hidden) {
        damage();
        return true;
    }
    Ui& ui = *s.ui;
    BattleStack& st = b.At(self);
    const res::Def* icon = s.stackSprites[size_t(self.side)][size_t(self.index)];
    const res::Def* missile = s.missileSprites[size_t(self.side)][size_t(self.index)];
    if (!icon || !missile || wall < 0 || wall >= combat::kWallTargetCount || st.position < 0 ||
        st.position >= combat::kHexCount) {  // the original reads the null sprites, the tables out of range
        Refuse(s);
        return false;
    }
    const uint8_t* info = st.creatureAnimation;
    const int32_t destX = combat::kWallTargets[size_t(wall)].hitX, destY = combat::kWallTargets[size_t(wall)].hitY;
    const int32_t refX = b.squareX[size_t(st.position)], refY = b.squareY[size_t(st.position)];
    int32_t startX = st.orientation == 1 ? refX + MissileOffset(info, 2) : refX - MissileOffset(info, 2);
    int32_t startY = refY + MissileOffset(info, 3);
    int32_t dx = destX - startX;
    if (dx < 0) dx = -dx;
    const int32_t dy = destY - startY;
    float angle;
    if (dx == 0)
        angle = float(dy > 0 ? -90 : 90);
    else
        angle = float(std::atan(double(dy) / double(dx)) * 57.2957763671875);
    int32_t pose;
    if (angle > 25.0f) {
        stackfield::FrameType(st) = combat::kSeqShootUp;
        pose = 0;
    } else if (angle > -25.0f) {
        stackfield::FrameType(st) = combat::kSeqShoot;
        pose = 1;
    } else {
        stackfield::FrameType(st) = combat::kSeqShootDown;
        pose = 2;
    }
    startX = st.orientation == 1 ? refX + MissileOffset(info, 2 * pose) : refX - MissileOffset(info, 2 * pose);
    startY = refY + MissileOffset(info, 2 * pose + 1);
    const char* sampleName = levels == 0 ? "WallMiss.82m" : "WallHit.82m";
    ResetLimitCreature(s, b);
    if (st.type == kArrowTowerType)  // markCreatureEffect
        combat::MarkTower(b, st);
    else if (st.side >= 0 && st.side <= 1 && st.sideIndex >= 0 && st.sideIndex < combat::kSideStacks)
        b.redraw[size_t(st.side * combat::kSideStacks + st.sideIndex)] = 1;
    ComputeMaxExtent(s, b);
    // host: playSample — soundManager::memorySample GOG 0x59a210 (the stack's shoot sample)
    if (s.playSample) s.playSample(self, combat::kSampleShoot);
    const int32_t attackFrames = stackfield::FrameInfo(st, 0x40);
    const int32_t frames = attackFrames > 0 ? attackFrames : SpriteFrames(*icon, stackfield::FrameType(st));
    if (frames == 0) {  // an integer division by zero
        Refuse(s);
        return false;
    }
    const int32_t delay = stackfield::FrameInfo(st, 0x4c) / frames;
    for (stackfield::FrameIndex(st) = 0; stackfield::FrameIndex(st) < frames; ++stackfield::FrameIndex(st))
        DrawFrame(s, b, true, true, false, delay, true, true);
    stackfield::FrameType(st) = combat::kSeqWait;
    stackfield::FrameIndex(st) = 0;
    ShootBallisticMissile(s, b, startX, startY, destX, destY, *missile);
    // host: playSound — ResourceManager::GetSample GOG 0x55c720 (WallMiss / WallHit, then its memorySample).
    // HD.Option.AsyncSounds (re/notes/hd_mod.md "Block D2"): GetSample's call a no-op that keeps the name (HiHook
    // 0x445eb9 -> 0x010365a0), the memorySample a launchSample(name, -1, 3) (0x445fe8 -> 0x010365b0); its wait and the
    // dispose NOPed (0x4461e7, 31 bytes: also attackWall's pop esi / pop ebx - its one caller, 0x445be0 / GOG 0x445ec0,
    // restores its own registers at once, so nothing follows from it).
    const bool async = mod::Current().hd.asyncSounds;
    int32_t hit = -1;
    if (async) {
        if (s.launchSound) s.launchSound(sampleName);
    } else if (s.playSound) {
        hit = s.playSound(sampleName);
    }
    res::Def* blast = ui.GetSprite(levels == 0 ? "CSGRCK.DEF" : "SGEXPL.DEF");
    if (!blast) {
        Refuse(s);
        return false;
    }
    const int32_t w = int32_t(blast->width), h = int32_t(blast->height);
    s.extent = CombatLimits{destX - w / 2, destY - h / 2, destX - w / 2 + w - 1, destY - h / 2 + h - 1};
    s.extent.Clip(kCombatAreaLimits);
    for (int32_t frame = 0; frame < SpriteFrames(*blast, 0); ++frame) {
        if (frame == 5 && levels != 0) damage();  // combatManager::WALL_EXPLOSION_HIT_FRAME
        DrawFrame(s, b, false, false, true, 100, false, true);
        int toX = destX - w / 2, toY = destY - h / 2;
        Bitmap16& surface = ui.wm->Surface(toX, toY);
        SpriteDraw(*blast, ui.blend, 0, frame, 0, 0, s.extent.Width(), s.extent.Height(), surface, toX, toY, false,
                   true);
        UpdateCombatArea(s, b, s.extent);
    }
    ui.Dispose(blast);
    DrawFrame(s, b, true, false, false, 0, true, false);
    if (shootWaited) shootWaited();
    // host: waitSound — soundManager::waitSample GOG 0x599ec0 (the hit sample's; shootWaited the shoot sample's)
    if (s.waitSound && !async) s.waitSound(hit);
    return true;
}

bool TowerShotStart(CombatScreen& s, Battle& b, int32_t archer, StackRef target, const uint8_t* info, int32_t& armyDir,
                    int32_t& delay) {
    if (b.field.hidden) return true;
    if (archer < 0 || archer > kArrowTowers - 1 || target.Null() || target.Bad()) {
        Refuse(s);
        return false;
    }
    combat::TowerState& a = b.towers[size_t(archer)];
    const res::Def* sprite = s.archerSprites[size_t(archer)];
    const res::Def* missile = s.archerMissiles[size_t(archer)];
    const BattleStack& t = b.At(target);
    if (!sprite || !missile || t.position < 0 || t.position >= combat::kHexCount) {  // read without a null test
        Refuse(s);
        return false;
    }
    const int32_t destX = StackMidX(b, t), destY = StackMidY(b, t);
    a.orientation = destX < a.x ? 0 : 1;
    int32_t startX = 0, startY = 0, missileFrame = 0;
    MissileStart(info, a.x, a.y, a.orientation, destX, destY, missile, &startX, &startY, &armyDir, &missileFrame);
    int32_t attackFrames = 0, cycle = 0;
    std::memcpy(&attackFrames, info + 0x40, 4);
    std::memcpy(&cycle, info + 0x4c, 4);
    const int32_t frames = attackFrames > 0 ? attackFrames : SpriteFrames(*sprite, armyDir);
    a.defGroup = armyDir;
    if (frames == 0) {  // an integer division by zero
        Refuse(s);
        return false;
    }
    delay = cycle / frames;
    ResetLimitCreature(s, b);
    b.redraw[size_t(kRedrawArcher + archer)] = 1;  // m_archerEffect[archer]
    for (a.frame = 0; a.frame < frames; ++a.frame) DrawFrame(s, b, true, true, false, delay, true, true);
    if (a.frame > 0) --a.frame;
    float angles[12];
    std::memcpy(angles, info + 0x0c, sizeof angles);
    return ShootMissile(s, b, startX, startY, destX, destY, angles, *missile);
}

bool TowerShotEnd(CombatScreen& s, Battle& b, int32_t archer, int32_t armyDir, int32_t delay) {
    if (b.field.hidden) return true;
    if (archer < 0 || archer > kArrowTowers - 1 || !s.archerSprites[size_t(archer)]) {
        Refuse(s);
        return false;
    }
    combat::TowerState& a = b.towers[size_t(archer)];
    while (a.frame < SpriteFrames(*s.archerSprites[size_t(archer)], armyDir) - 1) {
        ++a.frame;
        DrawFrame(s, b, true, true, false, delay, true, true);
    }
    return true;
}

bool CreatureCastFrames(CombatScreen& s, Battle& b, StackRef self, int32_t dx, int32_t dy) {
    if (b.field.hidden) return true;
    BattleStack& st = b.At(self);
    const res::Def* icon = s.stackSprites[size_t(self.side)][size_t(self.index)];
    if (!icon) {  // m_stdIcon read without a null test
        Refuse(s);
        return false;
    }
    ResetLimitCreature(s, b);
    // markCreatureEffect(group, index): the stack's own side and slot (+0xf4, +0xf8), a tower's turret instead.
    if (st.type == kArrowTowerType)
        combat::MarkTower(b, st);
    else if (st.side >= 0 && st.side <= 1 && st.sideIndex >= 0 && st.sideIndex < combat::kSideStacks)
        b.redraw[size_t(st.side * combat::kSideStacks + st.sideIndex)] = 1;
    else {
        Refuse(s);
        return false;
    }
    ComputeMaxExtent(s, b);
    if (dx < 0) dx = -dx;
    // The angle (x87: atan of the quotient times the double at GOG 0x63b8f0, stored as a float); straight up or down
    // when dx is 0 (-90 for a target below, else 90).
    const float angle = dx == 0 ? (dy > 0 ? -90.0f : 90.0f) : float(std::atan(double(dy) / double(dx)) * 57.2957763671875);
    int32_t& sequence = stackfield::FrameType(st);
    sequence = angle > 25.0f ? combat::kSeqSpecialUp : angle > -25.0f ? combat::kSeqSpecial : combat::kSeqSpecialDown;
    int32_t frames = SpriteFrames(*icon, sequence);
    if (frames == 0) {
        sequence = angle > 25.0f ? combat::kSeqAttackUp : angle > -25.0f ? combat::kSeqAttack : combat::kSeqAttackDown;
        frames = SpriteFrames(*icon, sequence);
    }
    // host: playSample - soundManager::memorySample GOG 0x59a210 (army::playSample's, inlined in castSpell)
    if (s.playSample) s.playSample(self, combat::kSampleShoot);
    stackfield::FrameIndex(st) = 0;
    if (frames == 0) {  // attackStartCycleTime / frames: an integer division by zero
        Refuse(s);
        return false;
    }
    const int32_t delay = stackfield::FrameInfo(st, 0x4c) / frames;
    for (; stackfield::FrameIndex(st) < frames; ++stackfield::FrameIndex(st))
        DrawFrame(s, b, true, true, false, delay, true, true);
    stackfield::FrameIndex(st) = frames - 1;
    return true;
}

// army::animateMissile GOG 0x43f2c0.

// army::animateMissile GOG 0x43f2c0 (armyToAttack): the shooting pose and cycle, then the enchanter's magic arrow, the
// ray (doBolt) or the missile's flight.
bool AnimateMissile(CombatScreen& s, Battle& b, StackRef self, StackRef target, Random& rng) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden)
    // Inlined here: GameTime::get GOG 0x4f82e0 (Ui::Time: the flight's pacing in Flight, the ray's delay)
    // Inlined here: combatManager::animateMagicArrow GOG 0x59fde0 (the enchanter's ShootAnimatedMissile below)
    if (b.field.hidden) return true;
    Ui& ui = *s.ui;
    BattleStack& st = b.At(self);
    const BattleStack& t = b.At(target);
    const res::Def* icon = s.stackSprites[size_t(self.side)][size_t(self.index)];
    if (!icon || st.position < 0 || st.position >= combat::kHexCount || t.position < 0 ||
        t.position >= combat::kHexCount) {
        Refuse(s);
        return false;
    }
    const int32_t targetX = StackMidX(b, t), targetY = StackMidY(b, t);
    ResetLimitCreature(s, b);
    if (st.type == kArrowTowerType)  // markCreatureEffect
        combat::MarkTower(b, st);
    else if (st.side >= 0 && st.side <= 1 && st.sideIndex >= 0 && st.sideIndex < combat::kSideStacks)
        b.redraw[size_t(st.side * combat::kSideStacks + st.sideIndex)] = 1;
    ComputeMaxExtent(s, b);
    const res::Def* missile = s.missileSprites[size_t(self.side)][size_t(self.index)];
    int32_t startX, startY, missileFrame;
    MissileStart(st.creatureAnimation, b.squareX[size_t(st.position)], b.squareY[size_t(st.position)], st.orientation,
                 targetX, targetY, missile, &startX, &startY, &stackfield::FrameType(st), &missileFrame);
    stackfield::FrameIndex(st) = 0;
    // host: playSample — soundManager::memorySample GOG 0x59a210 (the stack's shoot sample)
    if (s.playSample) s.playSample(self, combat::kSampleShoot);
    const int32_t attackFrames = stackfield::FrameInfo(st, 0x40);
    const int32_t frames = attackFrames > 0 ? attackFrames : SpriteFrames(*icon, stackfield::FrameType(st));
    if (frames == 0) {  // an integer division by zero
        Refuse(s);
        return false;
    }
    const int32_t delay = stackfield::FrameInfo(st, 0x4c) / frames;
    for (stackfield::FrameIndex(st) = 0; stackfield::FrameIndex(st) < frames; ++stackfield::FrameIndex(st))
        DrawFrame(s, b, true, true, false, delay, true, true);
    --stackfield::FrameIndex(st);
    const int32_t deltaX = targetX - startX, deltaY = targetY - startY;
    const int32_t distance = int32_t(std::sqrt(double(deltaY * deltaY + deltaX * deltaX)));
    if (st.type == kEnchanter)
        return ShootAnimatedMissile(s, b, startX, startY, StackMidX(b, t), StackMidY(b, t), 5, kMagicArrowAngles,
                                    kMagicArrowSprites);
    if (st.info.flags & kShootsRay) {
        // The ray: green for the Arch Magi, white for the Beholders, Evil Eyes and the Psychic and Magic Elementals,
        // else a black (raw 0) bolt; 5 to 4 pixels thick, segments of a fifteenth of the way plus 15, 10 ms a pass.
        // Inlined here: GameTime::delay GOG 0x4f83c0 (delayTil of now plus the time)
        ui.DelayTil(ui.Time() + uint32_t(combat::Ftol(double(CombatSpeedFactor(s).value_or(1.0f)) * 115.0)));
        int32_t color = 0;
        switch (content::FromRaw<CreatureId>(st.type)) {
        case CreatureId::ArchMage: color = combat::kBoltGreen; break;
        case CreatureId::Beholder:
        case CreatureId::EvilEye:
        case CreatureId::PsychicElemental:
        case CreatureId::MagicElemental: color = combat::kBoltWhite; break;
        default: break;
        }
        return DoBolt(s, b, rng, true, startX, startY, targetX, targetY, 0, 0, 5, 4, color, 0, 0, distance / 15 + 15, 0,
                      10);
    }
    if (!missile) {
        Refuse(s);
        return false;
    }
    Flight(s, *missile, startX, startY, deltaX, deltaY, (distance + 20) / 40, missileFrame, false, true);
    return true;
}

}  // namespace h3::ui
