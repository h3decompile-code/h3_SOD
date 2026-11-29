// The visible parts of combatManager::castSpell and its helpers (homm3-decomp spells.cpp; GOG addresses): the hero's
// casting frames, showMassSpell's frames, the tints of Stone and Bloodlust, Armageddon's sheet of fire, the spells'
// missiles, the fizzles of Teleport and Remove Obstacle. Ported from homm3-decomp, then the asm and
// Diff_CombatSequence_Spell.
#include <algorithm>
#include <cstring>

#include "h3/combat/battle.h"
#include "h3/combat/battle_view.h"
#include "h3/combat/siege.h"
#include "h3/ui/combat/combat_screen.h"
#include "h3/ui/sprite.h"

namespace h3::ui {

using combat::Battle;
using combat::BattleStack;
using combat::StackRef;
using combat::kSideStacks;

namespace {

constexpr int32_t kArrowTowerType = combat::kArrowTower, kHeroCastSequence = kHeroCast;
constexpr uint32_t kRedColoring = 0x20000000, kGreyColoring = 0x40000000;

// g_magicArrowSprites GOG 0x6421ec / g_magicArrowAngles 0x642200, g_iceBoltSprites 0x642234 / g_iceBoltAngles
// 0x642248, g_disruptingRaySprites 0x64225c / g_disruptingRayAngles 0x642260.
const char* const kMagicArrowSprites[5] = {"c20spx0.def", "c20spx1.def", "c20spx2.def", "c20spx3.def", "c20spx4.def"};
const float kMagicArrowAngles[5] = {0.0f, -16.0f, -34.0f, -56.0f, -83.0f};
const char* const kIceBoltSprites[5] = {"c08spw0.def", "c08spw1.def", "c08spw2.def", "c08spw3.def", "c08spw4.def"};
const float kIceBoltAngles[5] = {0.0f, -16.0f, -34.0f, -56.0f, -83.0f};
const char* const kDisruptingRaySprites[1] = {"c07spA0.def"};
const float kDisruptingRayAngles[1] = {0.0f};

void RefuseAt(CombatScreen& s, int line) {
    if (!s.refused++) s.refusedAt = line;
}
#define Refuse(s) RefuseAt(s, __LINE__)

// markCreatureEffect: the stack's redraw mark (an arrow tower's turret instead).
void MarkEffect(Battle& b, int32_t side, int32_t slot) {
    BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
    if (st.type == kArrowTowerType)
        combat::MarkTower(b, st);
    else
        b.redraw[size_t(side * kSideStacks + slot)] = 1;
}

bool Count(CombatScreen& s, const Battle& b, int side, int32_t& n) {
    n = b.stackCount[size_t(side)];
    if (n < 0 || n > combat::kStacksPerSide) {
        Refuse(s);
        return false;
    }
    return true;
}

// m_stdIcon->GetNumFrames(seq): read without a null test in the original.
bool Frames(CombatScreen& s, int side, int slot, int32_t seq, int32_t& out) {
    const res::Def* d = s.stackSprites[size_t(side)][size_t(slot)];
    if (!d) {
        Refuse(s);
        return false;
    }
    out = SpriteFrames(*d, seq);
    return true;
}

bool Effected(const Battle& b, int side, int slot) { return b.massSpellTarget[size_t(side * kSideStacks + slot)] != 0; }

void Sample(CombatScreen& s, int side, int slot, int32_t id) {
    if (s.playSample) s.playSample(StackRef{int8_t(side), int8_t(slot)}, id);
}

// g_combatHeroSprites[akHeroClassTraits[class].m_townType][akHeroTraits[id].m_sex] of the side's hero.
const CombatScreenTables::HeroCast* HeroCastOf(CombatScreen& s, const Battle& b, int32_t side) {
    const game::HeroState* h = b.field.heroes[size_t(side)];
    const std::optional<int32_t> town = h ? CombatHeroTown(s, *h) : std::nullopt;
    if (!town) {
        Refuse(s);
        return nullptr;
    }
    const int32_t sex = s.data.db->heroes[size_t(h->id)].female;
    return &s.data.tables->heroCast[size_t(*town)][size_t(sex)];
}

}  // namespace

// combatManager::castSpell GOG 0x59fe30, the caster's frames before the spell: the cast point (the hero's hand: the
// table's x less 43 on the left, mirrored over the right hero's picture plus 693; y less 19), then the hero's cast
// sequence (4) up to the table's cast frame, each a frame of 100 ms.
bool HeroCastStart(CombatScreen& s, Battle& b, int32_t side, int32_t& castX, int32_t& castY) {
    const CombatScreenTables::HeroCast* cast = HeroCastOf(s, b, side);
    if (!cast) return false;
    if (side == 0) {
        castX = cast->x - 43;
    } else {
        const res::Def* right = s.heroSprites[1];
        if (!right) {  // m_creatureSprites[1]->GetWidth() of a null sprite
            Refuse(s);
            return false;
        }
        castX = int32_t(right->width) - cast->x + 693;
    }
    castY = cast->y - 19;
    b.heroFrameType[size_t(side)] = kHeroCastSequence;
    for (int32_t frame = 0; frame < cast->frame; ++frame) {
        b.heroFrameIndex[size_t(side)] = frame;
        DrawFrame(s, b, true, false, false, 100, true, true);
    }
    return true;
}

// castSpell's end for a hero or an artifact: the rest of the cast sequence from the cast frame, then the hero back to
// its first frame.
bool HeroCastEnd(CombatScreen& s, Battle& b, int32_t side) {
    const res::Def* hero = s.heroSprites[size_t(side)];
    const CombatScreenTables::HeroCast* cast = HeroCastOf(s, b, side);
    if (!hero || !cast) {
        if (!hero) Refuse(s);
        return false;
    }
    const int32_t frames = SpriteFrames(*hero, kHeroCastSequence);
    for (int32_t frame = cast->frame; frame < frames; ++frame) {
        b.heroFrameIndex[size_t(side)] = frame;
        DrawFrame(s, b, true, false, false, 100, true, true);
    }
    b.heroFrameType[size_t(side)] = 0;
    b.heroFrameIndex[size_t(side)] = 0;
    DrawFrame(s, b, true, false, false, 0, true, false);
    return true;
}

// combatManager::showMassSpell GOG 0x5a67c0, the visible part (loadSpellEffect GOG 0x5a92f0 inlined): the effect over
// every marked stack (m_effected), each marked stack wincing or dying when asked, the frames as long as the longest of
// them, then the effect taken off.
bool MassSpellFrames(CombatScreen& s, Battle& b, int32_t effect, bool wince) {
    if (b.field.hidden) return true;
    const res::Def* pow = LoadSpellEffect(s, effect);
    int32_t frames = pow ? SpriteFrames(*pow, 0) : 0;
    int32_t n[combat::kSides];
    if (!Count(s, b, 0, n[0]) || !Count(s, b, 1, n[1])) return false;
    for (int side = 0; side < combat::kSides; ++side)
        for (int32_t i = 0; i < n[side]; ++i) {
            BattleStack& st = b.stacks[size_t(side)][size_t(i)];
            const bool marked = Effected(b, side, i);
            if (marked && pow) stackfield::ShowPowEffect(st) = 1;
            if (wince && marked && stackfield::FrameType(st) != combat::kSeqWince) {
                int32_t f;
                if (st.count <= 0) {
                    if (!Frames(s, side, i, combat::kSeqDeath, f)) return false;
                    frames = std::max(frames, f);
                    Sample(s, side, i, combat::kSampleDie);
                } else {
                    if (!Frames(s, side, i, combat::kSeqWince, f)) return false;
                    frames = std::max(frames, f);
                    Sample(s, side, i, combat::kSampleWince);
                }
            }
        }
    for (int side = 0; side < combat::kSides; ++side)
        for (int32_t i = 0; i < n[side]; ++i) {
            BattleStack& st = b.stacks[size_t(side)][size_t(i)];
            if (!wince || !Effected(b, side, i)) continue;
            const int32_t want = st.count <= 0 ? combat::kSeqDeath : combat::kSeqWince;
            if (stackfield::FrameType(st) == want) continue;
            stackfield::FrameType(st) = want;
            stackfield::FrameIndex(st) = 0;
        }
    // playImmEffect(g_spellEffectTraits[effect].m_immName, 1): an effect outside the table reads the exe past it.
    if (s.immersion && effect >= 0 && effect < 83) s.immersion(s.data.tables->spellEffects[size_t(effect)].name.c_str());
    for (int32_t frame = 0; frame < frames; ++frame) {
        for (int side = 0; side < combat::kSides; ++side)
            for (int32_t i = 0; i < n[side]; ++i) {
                BattleStack& st = b.stacks[size_t(side)][size_t(i)];
                if (wince && Effected(b, side, i)) {
                    const int32_t seq = stackfield::FrameType(st);
                    int32_t f;
                    if (!Frames(s, side, i, seq, f)) return false;
                    if (stackfield::FrameIndex(st) < f - 1) {
                        ++stackfield::FrameIndex(st);
                    } else if (seq == combat::kSeqWince) {
                        stackfield::FrameType(st) = combat::kSeqWait;
                        stackfield::FrameIndex(st) = 0;
                    }
                }
                if (pow && frame + 1 < SpriteFrames(*pow, 0)) s.powFrameIndex = frame;
            }
        DrawFrame(s, b, true, false, false, 100, true, true);
    }
    for (int side = 0; side < combat::kSides; ++side)
        for (int32_t i = 0; i < n[side]; ++i) stackfield::ShowPowEffect(b.stacks[size_t(side)][size_t(i)]) = 0;
    return true;
}

// castSpell's Stone (grey, fading out) and Bloodlust (red, fading in and out) over the given stacks: the colouring
// flag set and the stacks marked for a redraw limited to them, the palette effect stepped by tenths each 100 ms frame,
// the flag cleared and a last frame.
bool TintFrames(CombatScreen& s, Battle& b, const std::vector<StackRef>& targets, bool red) {
    if (b.field.hidden) return true;
    const uint32_t flag = red ? kRedColoring : kGreyColoring;
    ResetLimitCreature(s, b);
    for (const StackRef r : targets) {
        b.At(r).info.flags |= flag;
        MarkEffect(b, r.side, r.index);
    }
    ComputeMaxExtent(s, b);
    auto step = [&](int32_t frame) {
        for (const StackRef r : targets) stackfield::SetPaletteEffect(b.At(r), float(frame * 0.1));
        DrawFrame(s, b, true, true, false, 100, true, true);
    };
    if (red)
        for (int32_t frame = 0; frame < 10; ++frame) step(frame);
    for (int32_t frame = 10; frame > 0; --frame) step(frame);
    for (const StackRef r : targets) b.At(r).info.flags &= ~flag;
    DrawFrame(s, b, true, true, false, 0, true, false);
    return true;
}

// combatManager::armageddon GOG 0x5a4bc0, the visible part: every marked stack winces or dies, the effect's sheet tiled
// over the battlefield frame by frame on a drawn frame, the combat area shown.
bool ArmageddonFrames(CombatScreen& s, Battle& b, int32_t effect) {
    if (b.field.hidden) return true;
    const res::Def* pow = LoadSpellEffect(s, effect);
    int32_t maxFrames = pow ? SpriteFrames(*pow, 0) : 0;
    int32_t n[combat::kSides];
    if (!Count(s, b, 0, n[0]) || !Count(s, b, 1, n[1])) return false;
    for (int side = 0; side < combat::kSides; ++side)
        for (int32_t i = 0; i < n[side]; ++i) {
            BattleStack& st = b.stacks[size_t(side)][size_t(i)];
            if (!Effected(b, side, i)) continue;
            const int32_t seq = st.count <= 0 ? combat::kSeqDeath : combat::kSeqWince;
            int32_t f;
            if (!Frames(s, side, i, seq, f)) return false;
            maxFrames = std::max(maxFrames, f);
            stackfield::FrameType(st) = seq;
            Sample(s, side, i, st.count <= 0 ? combat::kSampleDie : combat::kSampleWince);
            stackfield::FrameIndex(st) = 0;
        }
    if (!pow) {  // m_powSprite->GetWidth() of a null sprite
        Refuse(s);
        return false;
    }
    const int32_t tw = int32_t(pow->width), th = int32_t(pow->height);
    if (tw <= 0 || th <= 0) {  // an integer division by zero
        Refuse(s);
        return false;
    }
    const int32_t xtiles = (tw + 799) / tw, ytiles = (th + 599) / th;
    for (int32_t frame = 0; frame < maxFrames; ++frame) {
        for (int side = 0; side < combat::kSides; ++side)
            for (int32_t i = 0; i < n[side]; ++i) {
                BattleStack& st = b.stacks[size_t(side)][size_t(i)];
                if (!Effected(b, side, i)) continue;
                int32_t f;
                if (!Frames(s, side, i, stackfield::FrameType(st), f)) return false;
                if (stackfield::FrameIndex(st) < f - 1) {
                    ++stackfield::FrameIndex(st);
                } else if (stackfield::FrameType(st) == combat::kSeqWince) {
                    stackfield::FrameType(st) = combat::kSeqWait;
                    stackfield::FrameIndex(st) = 0;
                }
            }
        DrawFrame(s, b, false, false, false, 100, true, true);
        if (frame < SpriteFrames(*pow, 0)) {
            const res::DefFrame* f = SpriteFrame(*pow, 0, frame);
            if (!f) {
                Refuse(s);
                return false;
            }
            Bitmap16& screen = s.ui->Screen();
            for (int32_t ty = 0; ty < ytiles; ++ty) {
                const int32_t dy = ty * th;
                const int32_t sh = th <= 556 - dy ? th : 556 - dy;
                for (int32_t tx = 0; tx < xtiles; ++tx) {
                    const int32_t dx = tx * tw;
                    const int32_t sw = tw > 800 - dx ? 800 - dx : tw;
                    res::DefBlit bl;
                    bl.sx = 0;
                    bl.sy = 0;
                    bl.sw = sw;
                    bl.sh = sh;
                    bl.dst = reinterpret_cast<uint8_t*>(screen.Map(0, 0));
                    bl.dx = dx;
                    bl.dy = dy;
                    bl.dW = screen.Width();
                    bl.dH = screen.Height();
                    bl.pitch = screen.Pitch();
                    res::DefDrawTransparent(*f, bl, pow->pal16, s.ui->blend, false, false);
                }
            }
        }
        UpdateCombatArea(s, b);
    }
    return true;
}

// The spells' missiles from the cast point to the target's middle: animateMagicArrow GOG 0x59fde0 (five pictures by
// the angle), Ice Bolt's and Disrupting Ray's shootAnimatedMissile.
bool SpellMissile(CombatScreen& s, Battle& b, int32_t kind, int32_t x, int32_t y, StackRef target) {
    // Inlined here: isQuickCombat 0x46a4a0 (hidden), army::midX 0x446660 / midY 0x446630 (StackMidX / StackMidY),
    // shootAnimatedMissile 0x467db0.
    if (b.field.hidden) return true;
    const BattleStack& t = b.At(target);
    if (t.position < 0 || t.position >= combat::kHexCount) {
        Refuse(s);
        return false;
    }
    const int32_t tx = StackMidX(b, t), ty = StackMidY(b, t);
    switch (kind) {
    case combat::kMissileMagicArrow: return ShootAnimatedMissile(s, b, x, y, tx, ty, 5, kMagicArrowAngles, kMagicArrowSprites);
    case combat::kMissileIceBolt: return ShootAnimatedMissile(s, b, x, y, tx, ty, 5, kIceBoltAngles, kIceBoltSprites);
    default: return ShootAnimatedMissile(s, b, x, y, tx, ty, 1, kDisruptingRayAngles, kDisruptingRaySprites);
    }
}

void VanishStart(CombatScreen& s, Battle& b) {
    if (b.field.hidden) return;
    ResetLimitCreature(s, b);
    for (int side = 0; side < combat::kSides; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)] && i < combat::kStacksPerSide; ++i)
            if (b.vanish[size_t(side * kSideStacks + i)]) MarkEffect(b, side, i);
    ComputeMaxExtent(s, b);
    s.vanishArea = {s.extent.minX, s.extent.minY, s.extent.Width(), s.extent.Height()};
}

void VanishEnd(CombatScreen& s, Battle& b) {
    if (b.field.hidden) return;
    const CombatLimits& a = s.vanishArea;
    s.ui->wm->SaveFizzleSourceX(a.minX, a.minY, a.maxX, a.maxY);
    DrawFrame(s, b, false, false, true, 0, true, false);
    const int32_t speed = s.prefs.speed;
    const float mod = speed >= 0 && speed < 3 ? s.data.tables->speedMod[size_t(speed)] : 1.0f;
    s.ui->wm->FizzleForwardX(a.minX, a.minY, a.maxX, a.maxY, combat::Ftol(double(mod) * 150.0));
}

bool FizzleIn(CombatScreen& s, Battle& b, StackRef r) {
    // The rest of addArmy is the logic's (h3/combat/cast_spell AddArmy: army::init 0x43d8b0, army::loadResources
    // 0x43d9f0 through the view before this); isQuickCombat 0x46a4a0 is the hidden field.
    if (b.field.hidden) return true;
    ResetLimitCreature(s, b);
    MarkEffect(b, r.side, r.index);
    ComputeMaxExtent(s, b);
    const CombatLimits e = s.extent;
    s.ui->wm->SaveFizzleSourceX(e.minX, e.minY, e.Width(), e.Height());
    DrawFrame(s, b, false, false, false, 0, true, false);
    s.ui->wm->FizzleForwardX(e.minX, e.minY, e.Width(), e.Height(), 75);
    return true;
}

bool CloudFrames(CombatScreen& s, Battle& b, int32_t effect, StackRef target, int32_t delay) {
    // Inlined here: isQuickCombat 0x46a4a0 (hidden), ResourceManager::GetSprite 0x55c7b0 / Dispose, army::midX 0x446660
    // / midY 0x446630, scrollTo (the fixed screen never scrolls), drawSpellEffect, updateCombatArea.
    if (b.field.hidden) return true;
    if (effect < 0 || effect >= 83) {
        Refuse(s);
        return false;
    }
    res::Def* spr = s.ui->GetSprite(s.data.tables->spellEffects[size_t(effect)].sprite.c_str());
    const BattleStack& t = b.At(target);
    if (!spr || t.position < 0 || t.position >= combat::kHexCount) {
        if (spr) s.ui->Dispose(spr);
        Refuse(s);
        return false;
    }
    const int32_t x = StackMidX(b, t) - int32_t(spr->width) / 2, y = StackMidY(b, t) - int32_t(spr->height) / 2;
    for (int32_t frame = 0; frame < SpriteFrames(*spr, 0); ++frame) {
        DrawFrame(s, b, false, false, false, delay, true, true);
        DrawEffectFrame(s, *spr, frame, x, y, false, false);
        UpdateCombatArea(s, b);
    }
    DrawFrame(s, b, true, false, false, 0, true, false);
    s.ui->Dispose(spr);
    return true;
}

namespace {
// g_earthquakeShakeOffsets GOG 0x642284, g_earthquakeImpactFrame.
constexpr int32_t kShakeOffsets[15][2] = {{2, 2},   {4, 1},   {3, -2},  {0, -6},  {2, -2},  {-1, 3},  {-5, 4}, {-8, 6},
                                          {-4, 2},  {-1, 1},  {-3, -3}, {-7, -5}, {-5, -7}, {-2, -3}, {0, 0}};
constexpr int32_t kImpactFrame = 5;

int32_t SpeedTimes(const CombatScreen& s, double factor) {
    const int32_t speed = s.prefs.speed;
    const float mod = speed >= 0 && speed < 3 ? s.data.tables->speedMod[size_t(speed)] : 1.0f;
    return combat::Ftol(double(mod) * factor);
}
}  // namespace

bool EarthquakeShake(CombatScreen& s, Battle& b) {
    // Inlined here: isQuickCombat 0x46a4a0 (hidden), mouseManager::hidePointer 0x50d540 (the host's),
    // Bitmap16Bit::Grab 0x44e3f0 / Draw, GameTime::get 0x4f82e0 / delayTil, pollSound 0x4ed490 (the host's),
    // updateCombatArea.
    if (b.field.hidden) return true;
    Ui& ui = *s.ui;
    if (!s.postGrid) {
        Refuse(s);
        return false;
    }
    ui.host->HidePointer();
    Bitmap16& screen = ui.Screen();
    s.postGrid->Grab(screen, 0, 0);
    const int32_t delay = SpeedTimes(s, 15.0);
    for (int pass = 0; pass < 3; ++pass)
        for (int step = 0; step < 15; ++step) {
            const uint32_t until = ui.Time() + uint32_t(delay);
            ui.host->PollSound();
            s.postGrid->Draw(0, 0, s.postGrid->Width(), s.postGrid->Height(), screen, kShakeOffsets[step][0],
                             kShakeOffsets[step][1], false);
            UpdateCombatArea(s, b);
            ui.DelayTil(until);
        }
    s.backgroundDrawn = 0;
    DrawFrame(s, b, true, false, false, 0, true, false);
    return true;
}

bool EarthquakeBlast(CombatScreen& s, Battle& b, const std::array<int32_t, combat::kWallTargetCount>& counts,
                     const std::function<void(int32_t)>& damage) {
    // Inlined here: ResourceManager::GetSprite 0x55c7b0 / Dispose, CSprite::Draw 0x47bcf0, damageWall 0x465990 (the
    // callback), scrollTo (the fixed screen never scrolls), updateCombatArea; mouseManager::showPointer 0x50d5b0 after
    // it (the view's ShowPointer).
    if (b.field.hidden) {
        for (int32_t i = 0; i < combat::kWallTargetCount; ++i) damage(i);
        return true;
    }
    Ui& ui = *s.ui;
    const int32_t delay = SpeedTimes(s, 15.0);
    res::Def* blast = ui.GetSprite("SGEXPL.DEF");
    if (!blast) {
        Refuse(s);
        return false;
    }
    const int32_t w = int32_t(blast->width), h = int32_t(blast->height);
    for (int32_t frame = 0; frame < SpriteFrames(*blast, 0); ++frame) {
        const uint32_t until = ui.Time() + uint32_t(delay);
        DrawFrame(s, b, false, false, true, 0, false, false);
        for (int32_t i = 0; i < combat::kWallTargetCount; ++i) {
            if (counts[size_t(i)] == 0) continue;
            const int32_t x = combat::kWallTargets[size_t(i)].hitX, y = combat::kWallTargets[size_t(i)].hitY;
            s.extent = CombatLimits{x - w / 2, y - h / 2, x - w / 2 + w - 1, y - h / 2 + h - 1};
            s.extent.Clip(kCombatAreaLimits);
            if (frame == kImpactFrame) damage(i);
            SpriteDraw(*blast, ui.blend, 0, frame, 0, 0, s.extent.Width(), s.extent.Height(), ui.Screen(), x - w / 2,
                       y - h / 2, false, true);
            UpdateCombatArea(s, b, s.extent);
        }
        ui.DelayTil(until);
    }
    ui.Dispose(blast);
    DrawFrame(s, b, true, false, false, 0, true, false);
    return true;
}

}  // namespace h3::ui
