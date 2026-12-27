#include "h3/mod/hdplus.h"
#include "h3/ui/combat/combat_screen.h"
#include "h3/combat/hd_quick_finish.h"
#include "h3/ui/combat/hd_hover.h"
#include "h3/core/refusal.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

#include "h3/combat/ai_targets.h"
#include "h3/combat/battle_start.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/spell_effects.h"
#include "h3/combat/turn.h"
#include "h3/game/hero_level.h"
#include "h3/mod/options.h"
#include "h3/res/hsv.h"
#include "h3/ui/sprite.h"
#include "h3/ui/widgets.h"

namespace h3::ui {

using combat::Battle;
using combat::BattleStack;
using combat::StackRef;
using combat::kHexCount;

namespace {

constexpr int32_t kRowStride = combat::kHexColumns, kLastColumn = combat::kHexColumns - 1, kGateRow = 5;
constexpr int32_t kDrawbridgeDown = combat::kDrawbridgeDown, kDrawbridgeUp = combat::kDrawbridgeUp;
constexpr int32_t kWallHexWidth = 44, kArcherXBias = 196, kArcherYBias = 267;
constexpr int32_t kWalk = combat::kSeqWalk, kFidget = combat::kSeqFidget, kWait = combat::kSeqWait;  // sequences
constexpr uint32_t kFlying = 0x2, kImmobilized = 0x200000, kRedColoring = 0x20000000, kGreyColoring = 0x40000000;
using content::CreatureId;
constexpr uint8_t kCellBlocked = 0x02, kCellObstacleOrigin = 0x01;
constexpr int32_t kStoneGaze = combat::kSpellStoneGaze;  // the petrified spell slot (army +0x198 + 4 * 70)
constexpr int32_t kArrowTowerType = Raw(CreatureId::ArrowTower);
constexpr int8_t kTownStronghold = int8_t(Raw(content::TownType::Stronghold));

bool ValidHex(int32_t hex) { return hex >= 0 && hex < kHexCount; }
bool InvisibleColumn(int32_t hex) {
    if (!ValidHex(hex)) return false;
    const int32_t column = hex % kRowStride;
    return column == 0 || column == kLastColumn;
}
int32_t RowIsOdd(int32_t hex) { return (hex / kRowStride) & 1; }

int32_t CellUlx(const Battle& b, int32_t i) { return b.squareRect[size_t(i)][0]; }
int32_t CellUly(const Battle& b, int32_t i) { return b.squareRect[size_t(i)][1]; }
CombatLimits CellLimits(const Battle& b, int32_t i) {
    const auto& r = b.squareRect[size_t(i)];
    return {r[0], r[1], r[2], r[4]};
}
bool CellHasArmy(const Battle& b, int32_t i) { return b.field.cellSide[size_t(i)] >= 0; }
StackRef CellArmy(const Battle& b, int32_t i) {
    return {b.field.cellSide[size_t(i)], b.field.cellIndex[size_t(i)]};
}

const res::DefFrame* Frame(const res::Def* d, int seq, int frame) { return d ? SpriteFrame(*d, seq, frame) : nullptr; }

res::PixelFormat UiFormat() {
    return res::PixelFormat::FromMasks(Bitmap16::masks.r, Bitmap16::masks.g, Bitmap16::masks.b);
}

uint16_t SystemColor(const CombatScreen& s, int index) {
    return s.ui->systemPalette ? (*s.ui->systemPalette)[size_t(index)] : 0;
}

const game::WallSection* WallTraits(const CombatScreen& s, const Battle& b, int32_t wall) {
    const size_t i = size_t(int8_t(b.field.townType)) * kWallSections + size_t(wall);
    if (int8_t(b.field.townType) < 0 || i >= s.data.db->walls.size()) return nullptr;
    return &s.data.db->walls[i];
}

// A refusal of the screen: what the original reads outside its arrays (counted, nothing drawn).
void RefuseAt(CombatScreen& s, int line) {
    ::h3::refusal::Note("ui/combat/combat_screen.cpp", line);
    if (!s.refused++) s.refusedAt = line, s.refusedFile = "combat_screen.cpp";
}
#define Refuse(s) RefuseAt(s, __LINE__)

// combatManager::computeExtent: the frame's cropped rectangle at (x, y) (mirrored inside the sprite's width), clipped
// to the combat area, into limits; with saveBiggestExtent also into the extent.
bool ComputeExtent(CombatScreen& s, const res::Def& sprite, int seq, int frame, int x, int y, CombatLimits* limits,
                   bool flipped, bool saveBiggest) {
    const res::DefFrame* f = SpriteFrame(sprite, seq, frame);
    if (!f) {
        Refuse(s);
        return false;
    }
    CombatLimits dummy;
    if (!limits) limits = &dummy;
    if (flipped) {
        limits->minX = x + int32_t(sprite.width) - f->left - f->frameW;
        limits->maxX = x + int32_t(sprite.width) - f->left - 1;
    } else {
        limits->minX = x + f->left;
        limits->maxX = x + f->left + f->frameW - 1;
    }
    limits->minY = y + f->top;
    limits->maxY = y + f->top + f->frameH - 1;
    limits->Clip(kCombatAreaLimits);
    if (saveBiggest) s.extent.Include(*limits);
    return true;
}

// The shared front of drawArcher / drawCreature / drawCombatHero: the extent, then the limit test; true: draw.
bool CreatureExtent(CombatScreen& s, const res::Def& sprite, int seq, int frame, int x, int y, CombatLimits* limits,
                    bool flipped) {
    CombatLimits computed;
    if (!limits) limits = &computed;
    if (s.saveBiggestExtent || s.limitToExtent) {
        if (!ComputeExtent(s, sprite, seq, frame, x, y, limits, flipped, s.saveBiggestExtent != 0)) return false;
        if (s.computeExtentOnly) return false;
    }
    if (s.limitToExtent && !limits->Intersects(s.extent)) return false;
    return true;
}

int DrawArcher(CombatScreen& s, const res::Def& sprite, int seq, int frame, int x, int y, CombatLimits* limits,
               bool flipped, bool colorRow) {
    if (!CreatureExtent(s, sprite, seq, frame, x, y, limits, flipped)) return 0;
    SpriteDrawCreature(sprite, s.ui->blend, seq, frame, 0, 0, int(sprite.width), 232, s.ui->Screen(), x, y, flipped,
                       SystemColor(s, colorRow ? 96 : 0));
    return 1;
}

int DrawCreature(CombatScreen& s, const res::Def& sprite, int seq, int frame, int x, int y, CombatLimits* limits,
                 bool flipped, uint16_t color) {
    if (!CreatureExtent(s, sprite, seq, frame, x, y, limits, flipped)) return 0;
    SpriteDrawCreature(sprite, s.ui->blend, seq, frame, 0, 0, int(sprite.width), int(sprite.height), s.ui->Screen(), x,
                       y, flipped, color);
    return 1;
}

int DrawCombatHero(CombatScreen& s, const res::Def& sprite, int seq, int frame, int x, int y, CombatLimits* limits,
                   bool flipped) {
    // CSprite::DrawCreature reads s[seq]->f[frame] unchecked: a picture without that group or frame (QR1-T11a: a spell
    // animation or an obstacle drawn as the hero, its fidget or cast sequence) is not reproduced.
    if (!SpriteFrame(sprite, seq, frame)) {
        Refuse(s);
        return 0;
    }
    if (!CreatureExtent(s, sprite, seq, frame, x, y, limits, flipped)) return 0;
    SpriteDrawCreature(sprite, s.ui->blend, seq, frame, 0, 0, int(sprite.width), int(sprite.height), s.ui->Screen(), x,
                       y, flipped, 0);
    return 1;
}

// The sprite's rectangle at (x, y) clipped to the combat area into the extent; true: draw it.
bool ObjectExtent(CombatScreen& s, CombatLimits& limits) {
    limits.Clip(kCombatAreaLimits);
    if (s.saveBiggestExtent) s.extent.Include(limits);
    if (s.computeExtentOnly) return false;
    if (s.limitToExtent && !limits.Intersects(s.extent)) return false;
    return true;
}

int DrawSpellEffect(CombatScreen& s, const res::Def& sprite, int frame, int x, int y, bool flipped, bool alpha) {
    CombatLimits limits{x, y, x + int32_t(sprite.width) - 1, y + int32_t(sprite.height) - 1};
    if (!ObjectExtent(s, limits)) return 0;
    // Inlined here: CSprite::DrawSpellEffect GOG 0x47c170 (the sequence's frame; DefDrawTransparent is the frame's)
    if (const res::DefFrame* f = SpriteFrame(sprite, 0, frame)) {
        Bitmap16& screen = s.ui->Screen();
        const res::DefBlit bl = BlitTo(screen, 0, 0, int32_t(sprite.width), limits.maxY - y + 1, x, y);
        res::DefDrawTransparent(*f, bl, sprite.pal16, s.ui->blend, flipped, alpha);
    } else {
        Refuse(s);
    }
    return 1;
}

int DrawSpriteObject(CombatScreen& s, const res::Def& sprite, int frame, int x, int y, bool flipped) {
    CombatLimits limits{x, y, x + int32_t(sprite.width) - 1, y + int32_t(sprite.height) - 1};
    if (!ObjectExtent(s, limits)) return 0;
    if (!SpriteFrame(sprite, 0, frame)) Refuse(s);
    int toX = x, toY = y;  // unclipped at the field's edge, as DrawObject's
    Bitmap16& surface = s.ui->wm->Surface(toX, toY);
    SpriteDraw(sprite, s.ui->blend, 0, frame, 0, 0, int(sprite.width), limits.maxY - y + 1, surface, toX, toY, flipped,
               true);
    return 1;
}

int DrawWall(CombatScreen& s, const res::Pcx8& image, int x, int y, int width, int height, int dx, int dy) {
    CombatLimits limits{dx, dy, dx + width - 1, dy + height - 1};
    if (!ObjectExtent(s, limits)) return 0;
    int toX = dx, toY = dy;  // unclipped at the field's edge, as DrawObject's
    Bitmap16& surface = s.ui->wm->Surface(toX, toY);
    DrawPcx8(image, x, y, width, limits.maxY - dy + 1, surface, toX, toY, true);
    return 1;
}

int DrawObject(CombatScreen& s, const res::Pcx8Resource* image, int x, int y) {
    if (!image) {  // the original dereferences null
        Refuse(s);
        return 0;
    }
    CombatLimits limits{x, y, x + image->pcx.width - 1, y + image->pcx.height - 1};
    if (!ObjectExtent(s, limits)) return 0;
    int toX = x, toY = y;  // HD moves the picture and does not clip it at the field's edge (HD_SOD 0x010134e0)
    Bitmap16& surface = s.ui->wm->Surface(toX, toY);
    DrawPcx8(image->pcx, 0, 0, image->pcx.width, limits.maxY - y + 1, surface, toX, toY, true);
    return 1;
}

// drawObstacle GOG 0x495730 and its copies inlined in drawFrame; dx, dy: SoD_SP's AnchorBug shift of drawFrame's
// copies (DrawObstacleAt).
int DrawObstacle(CombatScreen& s, const Battle& b, int32_t hex, int32_t dx = 0, int32_t dy = 0) {
    const int32_t index = b.obstacleIndex[size_t(hex)];
    if (index < 0 || size_t(index) >= b.obstacles.size() || size_t(index) >= s.obstacleSprites.size() ||
        !s.obstacleSprites[size_t(index)]) {
        Refuse(s);
        return 0;
    }
    const Battle::Obstacle& o = b.obstacles[size_t(index)];
    const res::Def& sprite = *s.obstacleSprites[size_t(index)];
    if (o.shape < 0 || o.shape >= kShapeCount) {
        Refuse(s);
        return 0;
    }
    const int32_t yOffset = 42 * (s.data.tables->shapes[size_t(o.shape)].minRow - 1);
    const int32_t frames = SpriteFrames(sprite, 0);
    if (frames == 0) {  // a division by zero in the original
        Refuse(s);
        return 0;
    }
    return DrawSpriteObject(s, sprite, b.obstacleFrame % frames, CellUlx(b, hex) - dx, CellUly(b, hex) - yOffset + dy,
                            false);
}

// drawFrame's visibility test of a hidden obstacle (a mine, quicksand): its owner's local human sees it, a side that is
// not a local human sees the enemy's.
bool ObstacleShown(const Battle& b, const Battle::Obstacle& o) {
    const int32_t side = b.currentActiveSide;
    const bool local = (side == 0 || side == 1) ? b.localHuman[size_t(side)] != 0 : false;
    return o.triggered || (o.ownerSide == side && local) || (o.ownerSide != side && !local) || b.debugFlags[1];
}

// drawObstacleAt / the underlay pass: the obstacle anchored at the hex.
void DrawObstacleAt(CombatScreen& s, const Battle& b, int32_t hex, bool underlay) {
    if (!(b.field.obstacleBits[size_t(hex)] & kCellObstacleOrigin)) return;
    const int32_t index = b.obstacleIndex[size_t(hex)];
    if (index < 0 || size_t(index) >= b.obstacles.size()) {
        Refuse(s);
        return;
    }
    const Battle::Obstacle& o = b.obstacles[size_t(index)];
    if (o.shape < 0 || o.shape >= kShapeCount) {
        Refuse(s);
        return;
    }
    if ((s.data.tables->shapes[size_t(o.shape)].underlay != 0) != underlay) return;
    if (!ObstacleShown(b, o)) return;
    // SoD_SP's AnchorBug (LoHooks 0x4941fe in the underlay pass, 0x494523 in the main one; handler 0x100031d0): in
    // single player an obstacle of a listed shape drawn from a cell with the bits 0x01 and 0x02 (the cell
    // AnchorBugMove gave the bit 0x01) is drawn at the anchor's place.
    mod::AnchorMove m;
    if (mod::AnchorBugOn() && (b.field.obstacleBits[size_t(hex)] & kCellBlocked) && mod::AnchorMoveOf(o.shape, m)) {
        mod::NoteChange("AnchorBug: drawFrame");
        DrawObstacle(s, b, hex, m.dx, m.dy);
        return;
    }
    DrawObstacle(s, b, hex);
}

int DrawMoatOverlay(CombatScreen& s, const Battle& b, int32_t index) {
    if (!Layout().Plain()) return 0;  // HD.UI.HiRezCore makes the function a bare return (0x495590: `ret 4`)
    const game::WallSection* traits = WallTraits(s, b, kWallMoat);
    if (!traits) {
        Refuse(s);
        return 0;
    }
    CombatLimits moat{CellUlx(b, index), CellUly(b, index) + 36, CellUlx(b, index) + 43, CellUly(b, index) + 41};
    moat.Clip(kCombatAreaLimits);
    const res::Pcx8Resource* image = s.wallImages[kWallMoat][0];
    if (!image) return 0;
    const CombatLimits imageExtent{traits->x, traits->y, traits->x + image->pcx.width - 1,
                                   traits->y + image->pcx.height - 1};
    moat.Clip(imageExtent);
    if (moat.Empty()) return 0;
    if (s.saveBiggestExtent) s.extent.Include(moat);
    if (s.computeExtentOnly) return 0;
    if (s.limitToExtent && !moat.Intersects(s.extent)) return 0;
    int32_t sx, sy;
    if (traits->x < moat.minX) {
        sx = moat.minX - traits->x;
    } else {
        sx = 0;
        moat.minX = traits->x;
    }
    if (traits->y < moat.minY) {
        sy = moat.minY - traits->y;
    } else {
        sy = 0;
        moat.minY = traits->y;
    }
    DrawPcx8(image->pcx, sx, sy, moat.Width(), moat.Height(), s.ui->Screen(), moat.minX, moat.minY, true);
    return 1;
}

// The x where an archer's sprite is drawn (drawWallAt and computeMaxExtent).
int32_t ArcherX(const CombatScreen& s, const combat::TowerState& a, const res::Def& sprite) {
    const bool wide = a.kind >= 0 && size_t(a.kind) < s.data.db->creatures.size() &&
                      (s.data.db->creatures[size_t(a.kind)].flags & combat::kDoubleWide);
    int32_t x;
    if (!a.orientation) {
        x = a.x - int32_t(sprite.width) + kArcherXBias;
        if (wide) x += kWallHexWidth;
        if (a.kind == 76) x -= 5;  // the medusa
    } else {
        x = a.x - kArcherXBias;
        if (wide) x -= kWallHexWidth;
        if (a.kind == 76) x += 5;
    }
    return x;
}

void DrawWallAt(CombatScreen& s, Battle& b, int32_t hexIndex, int32_t dx) {
    for (int32_t wall = kWallDoor; wall < kWallSections; ++wall) {
        const game::WallSection* traits = WallTraits(s, b, wall);
        if (!traits) {
            Refuse(s);
            return;
        }
        const int32_t wallHex = traits->hex;
        const int32_t frame = b.wallFrame[size_t(wall)];
        if (frame < 0 || frame >= 5) {
            Refuse(s);
            continue;
        }
        const res::Pcx8Resource* image = s.wallImages[size_t(wall)][size_t(frame)];
        if (wallHex == -1 || !image) continue;
        const bool building = wall == kWallMainBuilding || wall == kWallMainBuildingCover || wall == kWallLowerTower ||
                              wall == kWallLowerTowerCover || wall == kWallUpperTower ||
                              wall == kWallUpperTowerCover || wall == kWallGate;
        if (!building) {
            if (!ValidHex(wallHex)) {
                Refuse(s);
                continue;
            }
            const int32_t ulx = CellUlx(b, wallHex);
            if (hexIndex == wallHex + dx * kRowStride - RowIsOdd(wallHex) || (hexIndex == wallHex && !(wallHex / kRowStride))) {
                const int32_t sw = ulx - traits->x;
                if (sw > 0) DrawWall(s, image->pcx, 0, 0, sw, image->pcx.height, traits->x, traits->y);
            } else if (hexIndex == wallHex - dx * kRowStride - RowIsOdd(wallHex) + 1) {
                const int32_t sw = image->pcx.width - ulx + traits->x - kWallHexWidth;
                if (sw > 0)
                    DrawWall(s, image->pcx, ulx - traits->x + kWallHexWidth, 0, sw, image->pcx.height,
                             ulx + kWallHexWidth, traits->y);
            }
            if (hexIndex == wallHex) {
                int32_t width = kWallHexWidth;
                int32_t sourceX = ulx - traits->x;
                int32_t destX = ulx;
                if (sourceX < 0) {
                    width += sourceX;
                    destX = traits->x;
                    sourceX = 0;
                }
                const int32_t remaining = image->pcx.width - sourceX;
                if (width > remaining) width = remaining;
                DrawWall(s, image->pcx, sourceX, 0, width, image->pcx.height, destX, traits->y);
            }
        } else {
            if (hexIndex != wallHex) continue;
            if (wall == kWallMainBuildingCover || wall == kWallLowerTowerCover || wall == kWallUpperTowerCover) {
                const size_t q = wall == kWallMainBuildingCover ? 0 : wall == kWallLowerTowerCover ? 1 : 2;
                const combat::TowerState& a = b.towers[q];
                if (const res::Def* sprite = s.archerSprites[q]) {
                    const bool active = a.defGroup == 2 && b.currentMonSide == 1 && b.currentMonIndex == a.armySlot;
                    DrawArcher(s, *sprite, a.defGroup, a.frame, ArcherX(s, a, *sprite), a.y - kArcherYBias, nullptr,
                               !a.orientation, active);
                }
            }
            DrawWall(s, image->pcx, 0, 0, image->pcx.width, image->pcx.height, traits->x, traits->y);
        }
    }
}

void DrawOccupant(CombatScreen& s, Battle& b, int32_t index, int32_t priority, bool numBoxOnly) {
    if (!ValidHex(index)) return;
    // Inlined here: hexcell::getArmy GOG 0x4e7170 (CellArmy)
    const StackRef r = CellArmy(b, index);
    if (r.side < 0 || r.side > 1 || r.index < 0 || r.index >= combat::kStacksPerSide) {
        Refuse(s);
        return;
    }
    BattleStack& occupant = b.At(r);
    if (priority != kDrawAny && priority != occupant.state) return;
    if (stackfield::NotHere(occupant)) return;
    if (b.field.cellSecondHex[size_t(index)] == occupant.orientation) return;
    DrawStack(s, b, r, b.squareX[size_t(index)], b.squareY[size_t(index)], numBoxOnly);
    if (!b.field.hasMoat) return;
    const int32_t row = index / kRowStride;
    if (row == kGateRow && b.field.siegeKind != kDrawbridgeUp) return;
    if (priority == kDrawSinglePass) return;
    const auto& t = *s.data.tables;
    if (index == t.moat[size_t(row)] || (b.moatSecond && index == t.innerMoat[size_t(row)]))
        DrawMoatOverlay(s, b, index);
    if (occupant.info.flags & combat::kDoubleWide) {
        const int32_t front = index + (occupant.orientation ? 1 : -1);
        if (front == t.moat[size_t(row)] || (b.moatSecond && front == t.innerMoat[size_t(row)]))
            DrawMoatOverlay(s, b, front);
    }
    DrawStack(s, b, r, b.squareX[size_t(index)], b.squareY[size_t(index)], true);
}

double Karma(const CombatScreen& s, const BattleStack& st) {
    if (st.activeSpellCount == 0) return 0.0;
    int32_t sum = 0, absSum = 0;
    const auto& spells = s.data.db->spells;
    for (int i = 0; i < combat::kSpellSlots; ++i) {
        if (st.spellDuration[size_t(i)] == 0) continue;
        const int32_t k = size_t(i) < spells.size() ? spells[size_t(i)].target : 0;
        sum += k;
        absSum += k < 0 ? -k : k;
    }
    if (absSum == 0) return 0.0;
    return double(sum) / double(absSum);
}

}  // namespace

void CombatLimits::Clip(const CombatLimits& o) {
    if (minX < o.minX) minX = o.minX;
    if (minY < o.minY) minY = o.minY;
    if (maxX > o.maxX) maxX = o.maxX;
    if (maxY > o.maxY) maxY = o.maxY;
}

void CombatLimits::Include(const CombatLimits& o) {
    if (minX > o.minX) minX = o.minX;
    if (minY > o.minY) minY = o.minY;
    if (maxX < o.maxX) maxX = o.maxX;
    if (maxY < o.maxY) maxY = o.maxY;
}

namespace stackfield {
float PaletteEffect(const BattleStack& st) {
    float f;
    std::memcpy(&f, &st.unk450, 4);
    return f;
}
void SetPaletteEffect(BattleStack& st, float v) { std::memcpy(&st.unk450, &v, 4); }
int32_t ExtraCountX(const BattleStack& st) {
    int32_t v;
    std::memcpy(&v, st.creatureAnimation + 0x3c, 4);
    return v;
}
}  // namespace stackfield

CombatScreenExeData CombatScreenExeData::Rus() {
    CombatScreenExeData d;
    for (uint32_t* p : {&d.heroSprites, &d.obstacles, &d.quicksand, &d.overlays, &d.moat, &d.speedMod, &d.archers,
                        &d.siegeNames, &d.magicNames, &d.terrainNames})
        *p -= 0x1020;
    d.spellEffects = 0x640df8;
    d.monFrameInfo = d.victorTiffIfd = 0;  // UI round 22: not located in RUS
    return d;
}

const uint8_t* MonFrameInfoOutside(const CombatScreenTables& t, int32_t type) {
    if (!t.monFrameInfo || t.victorTiffIfdBytes.size() != kVictorTiffIfdSize) return nullptr;
    const uint32_t va = t.monFrameInfo + uint32_t(type) * kMonFrameInfoSize;
    if (va < t.victorTiffIfd || va > t.victorTiffIfd + kVictorTiffIfdSize - kMonFrameInfoSize) return nullptr;
    return t.victorTiffIfdBytes.data() + (va - t.victorTiffIfd);
}

uint32_t ShapeAddress(const CombatScreenExeData& d, int32_t shape) {
    if (shape < kShapeQuicksand) return d.obstacles + 0x14 * uint32_t(shape);
    if (shape == kShapeQuicksand) return d.quicksand;
    if (shape == kShapeLandMine) return d.quicksand + 0x18;
    return d.quicksand + 0x30 + 0x14 * uint32_t(shape - kShapeWalls);
}

bool LoadCombatScreenTables(const res::ExeImage& exe, const CombatScreenExeData& d, CombatScreenTables& out) {
    auto str = [&](uint32_t va) { return exe.CString(exe.U32(va)); };
    out.monFrameInfo = d.monFrameInfo;
    out.victorTiffIfd = d.victorTiffIfd;
    out.victorTiffIfdBytes.clear();
    if (d.victorTiffIfd)
        if (const uint8_t* p = exe.At(d.victorTiffIfd, kVictorTiffIfdSize))
            out.victorTiffIfdBytes.assign(p, p + kVictorTiffIfdSize);
    for (int t = 0; t < kCombatTowns; ++t)
        for (int sex = 0; sex < 2; ++sex) {
            const uint32_t e = d.heroSprites + 0x20 * t + 0x10 * sex;
            out.heroSprites[size_t(t)][size_t(sex)] = str(e);
            out.heroCast[size_t(t)][size_t(sex)] = {int32_t(exe.U32(e + 4)), int32_t(exe.U32(e + 8)),
                                                    int32_t(exe.U32(e + 0xc))};
        }
    auto shape = [&](uint32_t va, CombatScreenTables::Shape& s) {
        const uint8_t* p = exe.At(va, 0x14);
        if (!p) return false;
        s.minRow = p[4];
        s.underlay = p[7];
        s.sprite = str(va + 0x10);
        return true;
    };
    for (int i = 0; i < kShapeQuicksand; ++i)
        if (!shape(d.obstacles + 0x14 * uint32_t(i), out.shapes[size_t(i)])) return false;
    // s_quicksandInfo 0x63cee8, s_landMineInfo 0x63cf00, s_wallObstacleInfo[5] 0x63cf18 (0x14 each).
    for (int i = 0; i < kShapeCount - kShapeQuicksand; ++i)
        if (!shape(ShapeAddress(d, kShapeQuicksand + i), out.shapes[size_t(kShapeQuicksand + i)])) return false;
    for (int i = 0; i < 34; ++i) {
        const uint8_t* p = exe.At(d.overlays + 0x44 * uint32_t(i), 0x44);
        if (!p) return false;
        std::memcpy(&out.overlays[size_t(i)].x, p + 4, 4);
        std::memcpy(&out.overlays[size_t(i)].y, p + 8, 4);
        out.overlays[size_t(i)].name = str(d.overlays + 0x44 * uint32_t(i) + 0x40);
    }
    const uint8_t* moat = exe.At(d.moat, 0x17);
    const uint8_t* speed = exe.At(d.speedMod, 12);
    if (!moat || !speed) return false;
    std::memcpy(out.moat.data(), moat, combat::kHexRows);
    std::memcpy(out.innerMoat.data(), moat + 0xc, combat::kHexRows);
    std::memcpy(out.speedMod.data(), speed, 12);
    for (int i = 0; i < kMagicAnimations; ++i) {
        const uint8_t* p = exe.At(d.spellEffects + 0xc * uint32_t(i), 0xc);
        if (!p) return false;
        out.spellEffects[size_t(i)].sprite = str(d.spellEffects + 0xc * uint32_t(i));
        out.spellEffects[size_t(i)].name = str(d.spellEffects + 0xc * uint32_t(i) + 4);
        std::memcpy(&out.spellEffects[size_t(i)].flags, p + 8, 4);
    }
    for (int t = 0; t < kCombatTowns; ++t) {
        const uint8_t* p = exe.At(d.archers + 0x20 * uint32_t(t), 0x20);
        if (!p) return false;
        std::memcpy(&out.archerTypes[size_t(t)], p, 4);
        out.archerMissiles[size_t(t)] = str(d.archers + 0x20 * uint32_t(t) + 0x1c);
        out.siegeNames[size_t(t)] = str(d.siegeNames + 4 * uint32_t(t));
    }
    for (int i = 0; i < kMagicBackgrounds; ++i) out.magicNames[size_t(i)] = str(d.magicNames + 4 * uint32_t(i));
    for (int i = 0; i < kTerrainBackgrounds; ++i) out.terrainNames[size_t(i)] = str(d.terrainNames + 4 * uint32_t(i));
    return true;
}

namespace {

// The background's file name by the code getBackgroundName chose (h3/combat/battle_start.h).
std::string BackgroundFile(const CombatScreen& s, int32_t code) {
    const auto& t = *s.data.tables;
    if (code >= combat::kSiegeBackground && code < combat::kSiegeBackground + kCombatTowns)
        return t.siegeNames[size_t(code - combat::kSiegeBackground)];
    if (code >= combat::kMagicBackground && code < combat::kMagicBackground + kMagicBackgrounds)
        return t.magicNames[size_t(code - combat::kMagicBackground)];
    if (code == combat::kBoatBackground) return "CmBkBoat.pcx";
    if (code == combat::kDeckBackground) return "CmBkDeck.pcx";
    if (code == combat::kBeachBackground) return "CmBkBch.pcx";
    if (code >= 0 && code < kTerrainBackgrounds) return t.terrainNames[size_t(code)];
    return std::string();
}

void Release(Ui& ui, res::ResourceItem*& item) {
    if (item) ui.Dispose(item);
    item = nullptr;
}
template <class T>
void ReleaseAs(Ui& ui, T*& item) {
    res::ResourceItem* p = item;
    Release(ui, p);
    item = nullptr;
}

}  // namespace

void LoadStackResources(CombatScreen& s, Battle& b, StackRef r) {
    if (b.field.hidden) return;
    BattleStack& st = b.At(r);
    const int32_t type = st.type;
    const auto& db = *s.data.db;
    // UI round 22: a type outside the table (a hacked army's int16 slot) reads the exe's row (akCreatureTypeTraits,
    // copied by army::initialize) and g_monFrameInfo[type] unchecked.
    const bool inTable = type >= 0 && size_t(type) < db.creatures.size();
    std::string defName;
    if (inTable) {
        defName = db.creatures[size_t(type)].defName;
    } else {
        const game::HeroTables* ht = s.data.heroTables;
        const uint8_t* row = ht ? game::CreatureRowAt(*ht, type) : nullptr;
        if (!row || !ht->exe) {  // the row is unknown memory
            Refuse(s);
            return;
        }
        uint32_t prefix, def;
        std::memcpy(&prefix, row + 0x08, 4);
        std::memcpy(&def, row + 0x0c, 4);
        // The samples' sprintf("%smove.82M", prefix) (the samples are the host's) and GetSprite(the DEF name) read the
        // row's pointers: outside the image they fault (row -1849's prefix 5: GOG 0x61da42).
        if (!ht->exe->At(prefix, 1) || !ht->exe->At(def, 1)) {
            Refuse(s);
            return;
        }
        defName = ht->exe->CString(def);
    }
    // g_monFrameInfo[type] (0x54) into +0x110; the walk cycle time into +0x68.
    if (type >= 0 && type < kMonFrameInfoRows && size_t(type) >= db.creatureAnimations.size()) {
        std::memset(st.creatureAnimation, 0, sizeof st.creatureAnimation);  // the table's rows cranim.txt leaves zero
        st.unk68 = 0;
    } else if (type < 0 || size_t(type) >= db.creatureAnimations.size()) {
        // Outside the table's 150 rows: the exe's data there (UI round 22: the Victor TIFF IFD template for -596),
        // else unknown memory (the .bss after the table is written at run time: refused).
        const uint8_t* info = MonFrameInfoOutside(*s.data.tables, type);
        if (!info) {
            Refuse(s);
            return;
        }
        std::memcpy(st.creatureAnimation, info, kMonFrameInfoSize);
        std::memcpy(&st.unk68, info + 0x48, 4);
    } else {
        const game::CreatureAnimation& a = db.creatureAnimations[size_t(type)];
        uint8_t* p = st.creatureAnimation;
        std::memcpy(p, a.missileOffset, 12);
        std::memcpy(p + 0x0c, a.missileFrameAngles, 48);
        std::memcpy(p + 0x3c, &a.troopCountOffset, 4);
        std::memcpy(p + 0x40, &a.attackClimaxFrame, 4);
        std::memcpy(p + 0x44, &a.timeBetweenFidgets, 4);
        std::memcpy(p + 0x48, &a.walkAnimationTime, 4);
        std::memcpy(p + 0x4c, &a.attackAnimationTime, 4);
        std::memcpy(p + 0x50, &a.flightAnimationDistance, 4);
        st.unk68 = a.walkAnimationTime;
    }
    res::Def*& icon = s.stackSprites[size_t(r.side)][size_t(r.index)];
    icon = s.ui->GetSprite(defName.c_str());
    st.resources[0] = icon ? 1 : 0;
    const res::DefFrame* f = Frame(icon, kWait, 0);
    if (!f) {
        Refuse(s);
    } else {
        stackfield::ImageHeight(st) = uint32_t(267 - f->top);
    }
    res::Def*& missile = s.missileSprites[size_t(r.side)][size_t(r.index)];
    missile = nullptr;
    st.resources[1] = 0;
    if (st.info.flags & combat::kShooter) {
        const char* name = nullptr;
        switch (content::FromRaw<CreatureId>(type)) {
        case CreatureId::Archer: case CreatureId::Marksman: name = "plcbowx.def"; break;
        case CreatureId::Monk: case CreatureId::Zealot: name = "cprzeax.def"; break;
        case CreatureId::WoodElf: case CreatureId::GrandElf: case CreatureId::Sharpshooter: name = "pelfx.def"; break;
        case CreatureId::MasterGremlin: name = "cprgre.def"; break;
        case CreatureId::Halfling: name = "Phalf.def"; break;
        case CreatureId::Gog: case CreatureId::Magog: name = "cprgogx.def"; break;
        case CreatureId::Lich: case CreatureId::PowerLich: name = "PLICH.def"; break;
        case CreatureId::Medusa: case CreatureId::MedusaQueen: name = "pmedusx.def"; break;
        case CreatureId::Orc: case CreatureId::OrcChieftain: name = "porchx.def"; break;
        case CreatureId::Cyclops: case CreatureId::CyclopsKing: name = "PCYCLBX.def"; break;
        case CreatureId::Lizardman: case CreatureId::LizardWarrior: name = "pplizax.def"; break;
        case CreatureId::Ballista: name = "SMBalx.def"; break; case CreatureId::Catapult: name = "SMCatx.def"; break;
        case CreatureId::Mage: case CreatureId::ArchMage: case CreatureId::Beholder: case CreatureId::EvilEye:
        case CreatureId::Enchanter: name = "pmagex.def"; break;
        case CreatureId::IceElemental: name = "PiceE.def"; break;
        case CreatureId::Titan: case CreatureId::StormElemental: name = "cprgtix.def"; break;
        default: break;
        }
        // The default arm (GOG 0x43ddfa: a shooter outside the switch, only a hacked type) never sets missileName: it
        // loads [ebp-4], the prologue's `push ecx` slot (this, never written), so GetSprite reads the army record's
        // first bytes as the name. No archive holds it: two "could not find" boxes (the host's onMissing) and NULL; the
        // battle goes on with no missile (+0x168 = NULL), refused only where a shot uses it (BT-Q8-1).
        std::array<uint8_t, combat::kBattleStackSize> record{};
        if (!name) combat::StackToBytes(st, record.data());
        if (!name && !std::memchr(record.data(), 0, record.size())) {
            Refuse(s);  // the name runs past the record: memory after it
        } else {
            missile = s.ui->GetSprite(name ? name : reinterpret_cast<const char*>(record.data()));
            st.resources[1] = missile ? 1 : 0;
        }
    }
}

void LoadArcherSprites(CombatScreen& s, const Battle& b) {
    for (size_t q = 0; q < kArrowTowers; ++q) {
        s.archerSprites[q] = s.archerMissiles[q] = nullptr;
        const combat::TowerState& a = b.towers[q];
        if (!a.sprites) continue;
        const int8_t town = int8_t(b.field.townType);
        if (town < 0 || town >= kCombatTowns || a.kind < 0 || size_t(a.kind) >= s.data.db->creatures.size()) {
            Refuse(s);
            continue;
        }
        s.archerSprites[q] = s.ui->GetSprite(s.data.db->creatures[size_t(a.kind)].defName.c_str());
        s.archerMissiles[q] = s.ui->GetSprite(s.data.tables->archerMissiles[size_t(town)].c_str());
    }
}

void LoadObstacleSprite(CombatScreen& s, const Battle& b, size_t obstacle) {
    if (s.obstacleSprites.size() < b.obstacles.size()) s.obstacleSprites.resize(b.obstacles.size(), nullptr);
    const Battle::Obstacle& o = b.obstacles[obstacle];
    if (!o.present || o.shape < 0 || o.shape >= kShapeCount) {
        if (o.present) Refuse(s);
        return;
    }
    s.obstacleSprites[obstacle] = s.ui->GetSprite(s.data.tables->shapes[size_t(o.shape)].sprite.c_str());
}

std::optional<int32_t> CombatHeroTown(const CombatScreen& s, const game::HeroState& h) {
    const auto& db = *s.data.db;
    if (h.id < 0 || size_t(h.id) >= db.heroes.size()) return H3_REFUSED;
    const int32_t sex = db.heroes[size_t(h.id)].female;
    if (sex < 0 || sex > 1) return H3_REFUSED;
    int32_t town;
    if (h.heroClass >= 0 && size_t(h.heroClass) < db.heroClasses.size()) {
        town = db.heroClasses[size_t(h.heroClass)].town;
    } else {
        // A class past the 18 rows (a hacked save's int32): the bytes the original reads there (oor-close-siege).
        if (!s.data.start) return H3_REFUSED;
        const combat::HeroSpriteName r = combat::HeroSpriteRead(*s.data.start, h.heroClass, sex);
        if (r.read != combat::OorRead::Runs) return H3_REFUSED;
        town = r.town;
    }
    if (town < 0 || town >= kCombatTowns) return H3_REFUSED;
    return town;
}

std::optional<CombatHeroSprite> CombatHeroSpriteOf(const CombatScreen& s, const game::HeroState& h) {
    const auto& db = *s.data.db;
    if (h.id < 0 || size_t(h.id) >= db.heroes.size()) return H3_REFUSED;
    const int32_t sex = db.heroes[size_t(h.id)].female;
    if (sex < 0 || sex > 1) return H3_REFUSED;
    if (const std::optional<int32_t> town = CombatHeroTown(s, h))
        return CombatHeroSprite{s.data.tables->heroSprites[size_t(*town)][size_t(sex)],
                                s.data.tables->heroCast[size_t(*town)][size_t(sex)]};
    if ((h.heroClass >= 0 && size_t(h.heroClass) < db.heroClasses.size()) || !s.data.start) return H3_REFUSED;
    const combat::HeroSpriteRecord r = combat::HeroSpriteRecordRead(*s.data.start, h.heroClass, sex);
    if (!r.known) return H3_REFUSED;
    CombatHeroSprite out{r.name, std::nullopt};
    if (r.castKnown) out.cast = CombatScreenTables::HeroCast{r.castX, r.castY, r.castFrame};
    return out;
}

void OpenCombatScreen(CombatScreen& s, Battle& b) {
    s.preGrid = std::make_unique<Bitmap16>(683, 472);
    s.postGrid = std::make_unique<Bitmap16>(800, 600);
    s.mouseBackground = std::make_unique<Bitmap16>(855, 52);
    // loadIcons.
    Ui& ui = *s.ui;
    s.cellGrid = ui.GetBitmap816("ccellgrd.pcx");
    s.cellShadow = ui.GetBitmap816("ccellshd.pcx");
    s.numBox = ui.GetBitmap816("CmNumWin.pcx");
    for (auto& row : s.wallImages) row.fill(nullptr);
    if (b.field.siege > 0) {
        for (int32_t wall = 0; wall < kWallSections; ++wall) {
            const game::WallSection* traits = WallTraits(s, b, wall);
            if (!traits) {
                Refuse(s);
                break;
            }
            for (int icon = 0; icon < 5; ++icon) {
                const std::string& name = traits->images[icon];
                if ((s.data.mapKind >= 2 || int8_t(b.field.townType) != kTownStronghold || wall != kWallMoat) && !name.empty())
                    s.wallImages[size_t(wall)][size_t(icon)] = ui.GetBitmap816(name.c_str());
            }
        }
    }
    for (size_t side = 0; side < combat::kSides; ++side) {
        b.heroFrameType[side] = 0;
        b.heroFrameIndex[side] = 0;
        s.heroSprites[side] = s.flagSprites[side] = nullptr;
        const game::HeroState* h = b.field.heroes[side];
        if (!h) continue;
        const std::optional<CombatHeroSprite> picture = CombatHeroSpriteOf(s, *h);
        if (!picture) {
            Refuse(s);
            continue;
        }
        s.heroSprites[side] = ui.GetSprite(picture->name.c_str());
        // A name past the records that is no DEF: GetSprite gives 0 and drawCombatHero dereferences it.
        if (!s.heroSprites[side]) Refuse(s);
        s.flagSprites[side] = ui.GetSprite(side == 0 ? "CmFlagL.def" : "CmFlagR.def");
        if (s.flagSprites[side] && ui.playerPalette)
            // Inlined here: CSprite::GetPalette GOG 0x47bcc0 (pal16)
            SetPlayerPaletteColors(s.flagSprites[side]->pal16, *ui.playerPalette, b.playerIds[side]);
    }
    LoadArcherSprites(s, b);
    // army::loadResources for the stacks combatManager::loadArmies GOG 0x463600 placed: every army group slot and war
    // machine. The arrow towers it adds last (type 149 on the pseudo-hexes 0xfb / 0xfe / 0xff) are initialised there
    // without it (their archers have the sprites). A group slot of type 149 (a hex-edited army) is loaded like any
    // other: row 149's DEF name is "", GetSprite gives 0 and GetFrame faults in the original - refused here
    // (oor-recheck-combat, Diff_OorCombat_TowerSlot).
    for (int side = 0; side < combat::kSides; ++side)
        for (int i = 0; i < b.stackCount[size_t(side)] && i < combat::kStacksPerSide; ++i) {
            const BattleStack& x = b.stacks[size_t(side)][size_t(i)];
            if (x.type == kArrowTowerType && (x.position < 0 || x.position >= combat::kHexCount)) continue;
            LoadStackResources(s, b, {int8_t(side), int8_t(i)});
        }
    s.obstacleSprites.assign(b.obstacles.size(), nullptr);
    for (size_t i = 0; i < b.obstacles.size(); ++i) LoadObstacleSprite(s, b, i);
    s.lastDrawGridShade.fill(0);
    b.gridShade.fill(0);
    s.backgroundDrawn = 0;
    s.powSprite = nullptr;
    s.powSpellEffect = -1;
}

void CloseCombatScreen(CombatScreen& s, Battle& b) {
    (void)b;
    Ui& ui = *s.ui;
    for (auto& row : s.wallImages)
        for (auto& p : row) ReleaseAs(ui, p);
    for (auto& p : s.obstacleSprites) ReleaseAs(ui, p);
    s.obstacleSprites.clear();
    for (size_t side = 0; side < combat::kSides; ++side) {
        ReleaseAs(ui, s.heroSprites[side]);
        ReleaseAs(ui, s.flagSprites[side]);
        for (auto& p : s.stackSprites[side]) ReleaseAs(ui, p);
        for (auto& p : s.missileSprites[side]) ReleaseAs(ui, p);
    }
    for (size_t q = 0; q < kArrowTowers; ++q) {
        ReleaseAs(ui, s.archerSprites[q]);
        ReleaseAs(ui, s.archerMissiles[q]);
    }
    ReleaseAs(ui, s.powSprite);
    ReleaseAs(ui, s.numBox);
    ReleaseAs(ui, s.cellGrid);
    ReleaseAs(ui, s.cellShadow);
    ReleaseAs(ui, s.hdReachShadow);
    s.preGrid.reset();
    s.postGrid.reset();
    s.mouseBackground.reset();
}

void ResetLimitCreature(CombatScreen& s, Battle& b) {
    std::fill(b.redraw.begin(), b.redraw.begin() + kRedrawHero, uint8_t(0));  // m_creatureEffect
    b.redraw[kRedrawHero] = b.redraw[kRedrawHero + 1] = 0;                    // m_heroEffect
    b.redraw[kRedrawFlag] = b.redraw[kRedrawFlag + 1] = 0;                    // m_flagEffect
    b.redraw[kRedrawArcher] = b.redraw[kRedrawArcher + 1] = b.redraw[kRedrawArcher + 2] = 0;  // m_archerEffect
    s.extent = kNullLimits;
}

void UpdateCombatArea(CombatScreen& s, const Battle& b) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden, set from its inputs at the start)
    if (!b.field.hidden && s.combatShowIt) s.ui->wm->UpdateScreen(0, 0, kCombatAreaLimits.Width(), kCombatAreaLimits.Height());
}

void UpdateCombatArea(CombatScreen& s, const Battle& b, const CombatLimits& l) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden)
    if (!b.field.hidden && s.combatShowIt) s.ui->wm->UpdateScreen(l.minX, l.minY, l.Width(), l.Height());
}

int32_t StackMidX(const Battle& b, const BattleStack& st) {
    int32_t x = b.squareX[size_t(st.position)];
    if (st.info.flags & combat::kDoubleWide) x += st.orientation ? 22 : -22;
    return x;
}
int32_t StackTopY(const Battle& b, const BattleStack& st) {
    return b.squareY[size_t(st.position)] - int32_t(st.resources[2]);
}
int32_t StackMidY(const Battle& b, const BattleStack& st) {
    return b.squareY[size_t(st.position)] - int32_t(st.resources[2]) / 2;
}
int32_t StackBottomY(const Battle& b, const BattleStack& st) { return b.squareY[size_t(st.position)]; }

namespace {
const res::Def* StackIcon(const CombatScreen& s, const Battle& b, const BattleStack& st) {
    (void)b;
    if (st.side < 0 || st.side > 1 || st.sideIndex < 0 || st.sideIndex >= combat::kStacksPerSide) return nullptr;
    return s.stackSprites[size_t(st.side)][size_t(st.sideIndex)];
}
}  // namespace

int32_t StackFrontX(const CombatScreen& s, const Battle& b, const BattleStack& st) {
    const res::DefFrame* f = Frame(StackIcon(s, b, st), kWait, 0);
    const int32_t offset = f ? f->left + f->frameW - 196 : 0;
    return st.orientation == 0 ? b.squareX[size_t(st.position)] - offset : b.squareX[size_t(st.position)] + offset;
}

// army::drawToBuffer GOG 0x43e140
void DrawStack(CombatScreen& s, Battle& b, StackRef r, int32_t x, int32_t y, bool numBoxOnly) {
    if (b.battleOver != 0 || b.field.hidden) return;  // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0
    BattleStack& st = b.At(r);
    res::Def* icon = s.stackSprites[size_t(r.side)][size_t(r.index)];
    if (!icon) {
        Refuse(s);
        return;
    }
    y += stackfield::YSpecialMod(st);
    x += stackfield::XSpecialMod(st);
    const uint32_t flags = st.info.flags;
    if (stackfield::FrameType(st) == kWalk && !(flags & kFlying)) {
        const int32_t frames = SpriteFrames(*icon, 0);
        if (frames == 0) {  // a division by zero in the original
            Refuse(s);
            return;
        }
        const int32_t stepY = stackfield::FrameIndex(st) * 42 / frames;
        const int32_t stepX = stackfield::FrameIndex(st) * 44 / frames;
        switch (stackfield::WalkDirection(st)) {
        case 0: x += stepX / 2; y -= stepY; s.walkingYMod = -stepY; break;
        case 1: x += stepX; break;
        case 2: x += stepX / 2; y += stepY; s.walkingYMod = stepY; break;
        case 3: x -= stepX / 2; y += stepY; s.walkingYMod = stepY; break;
        case 4: x -= stepX; break;
        case 5: x -= stepX / 2; y -= stepY; s.walkingYMod = -stepY; break;
        case 6: y -= stepY; s.walkingYMod = -stepY; break;
        case 7: y += stepY; s.walkingYMod = stepY; break;
        default: break;
        }
    }
    if (!numBoxOnly) {
        int highlight = 0;
        if (b.blueHighlight && st.position == b.creatureAtMousePos) highlight = 0x70;
        if (b.activeStack == r) highlight = 0x60;
        if (stackfield::AreaEffectTarget(st)) highlight = 0x70;
        const res::Palette16 saved = icon->pal16;  // Inlined here: CSprite::GetPalette GOG 0x47bcc0
        bool restore = false;
        const res::PixelFormat fmt = UiFormat();
        const float pe = stackfield::PaletteEffect(st);
        if (flags & kRedColoring) {
            res::HsvAdjust a;
            a.hueTarget = 0.0f;
            a.hueMix = pe;
            a.satK = pe + 1.0f;
            a.valK = pe + 1.0f;
            res::AdjustHsv16(icon->pal16, fmt, a);
            restore = true;
        } else if (flags & kGreyColoring) {
            res::AdjustSaturation16(icon->pal16, fmt, pe);
            restore = true;
        } else if (st.spellDuration[kStoneGaze] > 0) {
            res::Gray16(icon->pal16, fmt);
            restore = true;
        } else if (flags & combat::kClone) {
            res::HsvAdjust a;
            a.hueTarget = 0.67f;
            a.hueMix = 1.0f;
            a.satK = 2.0f;
            a.valK = 2.0f;
            res::AdjustHsv16(icon->pal16, fmt, a);
            restore = true;
        }
        const int32_t drawX = st.orientation == 0 ? x - int32_t(icon->width) + 196 : x - 196;
        DrawCreature(s, *icon, stackfield::FrameType(st), stackfield::FrameIndex(st), drawX, y - 267, nullptr,
                     st.orientation == 0, SystemColor(s, highlight));
        if (restore) icon->pal16 = saved;
    }
    const int32_t frameType = stackfield::FrameType(st);
    if (s.computeExtentOnly ||
        (!(flags & kImmobilized) && !(flags & combat::kSiegeWeapon) && !stackfield::IsMoving(st) &&
         (frameType == kWait || frameType == kFidget))) {
        int32_t step = 1, xoff, yoff;
        if (st.orientation == 0) {
            xoff = 0x34;
            yoff = -0x1e;
        } else {
            xoff = 0x16;
            yoff = -0xf;
        }
        if (flags & combat::kDoubleWide) {
            xoff += 0x2c;
            ++step;
        }
        const int32_t neighbour = st.position + (st.orientation == 0 ? -step : step);
        if (!ValidHex(neighbour)) {  // the original reads the record before or after the cells
            Refuse(s);
            return;
        }
        bool crowded = (b.field.obstacleBits[size_t(neighbour)] & kCellBlocked) != 0;
        if (CellHasArmy(b, neighbour)) {
            const StackRef n = CellArmy(b, neighbour);  // Inlined here: hexcell::getArmy GOG 0x4e7170
            if (n.side >= 0 && n.side <= 1 && n.index >= 0 && n.index < combat::kStacksPerSide &&
                !stackfield::IsMoving(b.At(n)))
                crowded = true;
        }
        if (crowded) {
            xoff -= 0x25;
            yoff = -0xf;
        } else {
            xoff += stackfield::ExtraCountX(st);
        }
        const int32_t boxX = x + (st.orientation == 0 ? -xoff : xoff);
        const int32_t boxY = y + yoff;
        if (DrawObject(s, s.numBox, boxX, boxY)) {
            int toX = boxX, toY = boxY;  // the box beside the field's edge is whole on a larger screen (0x010203e0)
            Bitmap16& screen = s.ui->wm->Surface(toX, toY);
            if (st.activeSpellCount == 0)
                screen.Colorize(toX + 1, toY + 1, 0x1c, 9, 0.75f, 0.8f);
            else
                screen.Colorize(toX + 1, toY + 1, 0x1c, 9, float((Karma(s, st) + 1.0) * double(0.1667f)), 0.8f);
            char text[12];
            std::snprintf(text, sizeof text, "%d", stackfield::CountOverride(st) == -1 ? st.count
                                                                                         : stackfield::CountOverride(st));
            if (s.tinyFont) {
                const res::TextSurface surface = screen.Text();
                bool hung = false, notReproduced = false;
                s.tinyFont->DrawBoundedString(text, surface, toX, toY, 0x1e, 0xf, 4, 1, -1, &hung, &notReproduced);
                if (hung || notReproduced) Refuse(s);
            }
        }
    }
    if (stackfield::ShowPowEffect(st) && !numBoxOnly) {
        if (!s.powSprite) {  // the original dereferences null
            Refuse(s);
            return;
        }
        if (s.powFrameIndex < SpriteFrames(*s.powSprite, 0)) {
            if (s.powSpellEffect < 0 || s.powSpellEffect >= kMagicAnimations) {
                Refuse(s);
                return;
            }
            const uint32_t effectFlags = s.data.tables->spellEffects[size_t(s.powSpellEffect)].flags;
            const int32_t w = int32_t(s.powSprite->width), h = int32_t(s.powSprite->height);
            int32_t powX = 0, powY = 0;
            switch (effectFlags & kEffectPlacementMask) {
            case kPlaceBottom: powX = StackMidX(b, st) - w / 2; powY = StackBottomY(b, st) - h; break;
            case kPlaceMiddle: powX = StackMidX(b, st) - w / 2; powY = StackMidY(b, st) - h / 2; break;
            case kPlaceTop: powX = StackMidX(b, st) - w / 2; powY = StackTopY(b, st) - h; break;
            case kPlaceFront:
                powX = StackFrontX(s, b, st);
                if (st.orientation == 0) powX -= w;
                powY = StackMidY(b, st) - h / 2;
                break;
            default:
                // Any other placement (Firestorm 0xf, Death Cloud 0x10f, the fire walls' / land mine's 4): the switch
                // has no arm and both coordinates are the [ebp+8] slot the flags were just stored in (GOG 0x43e7e7
                // mov [ebp+8],eax; 0x43e98e mov edi / esi,[ebp+8]): the whole flags dword (uitest18; was refused).
                powX = powY = int32_t(effectFlags);
                break;
            }
            DrawSpellEffect(s, *s.powSprite, s.powFrameIndex, powX, powY, st.orientation == 0, (effectFlags >> 8) & 1);
        }
    }
}

std::optional<bool> SetupGridForArmy(CombatScreen& s, Battle& b, StackRef r, combat::CombatSearch& search,
                                     const combat::PathConstants& pk, const combat::CombatContext& c) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden, set from its inputs at the start)
    // Inlined here: hexcell::getArmy GOG 0x4e7170 (CellArmy)
    // not ported: army::getAttackMask GOG 0x523b20 - a pure read (mode 2, own cells) whose result is discarded
    if (b.field.hidden) return true;
    const BattleStack& st = b.At(r);
    if (st.type == kArrowTowerType) return true;
    if (!s.prefs.shadeLevel && !b.tacticsPhase) return true;
    b.gridShade.fill(0);
    const int32_t side = combat::ControllingSide(st);
    if (!combat::SeedCombatPosition(b, search, r, side, combat::StackSpeed(st), b.tacticsPhase != 0, -1, pk, c))
        return H3_REFUSED;
    const BattleStack& me = b.At(r);
    for (int32_t i = 0; i < kHexCount; ++i) {
        if (i == me.position) {
            b.gridShade[size_t(i)] = 1;
        } else if ((me.info.flags & combat::kDoubleWide) && i == me.position + (me.orientation ? 1 : -1)) {
            b.gridShade[size_t(i)] = 1;
        } else if (b.availableLeft[size_t(i)] || b.availableRight[size_t(i)]) {
            if (CellHasArmy(b, i)) {
                const StackRef o = CellArmy(b, i);
                if (o.side < 0 || o.side > 1 || o.index < 0 || o.index >= combat::kStacksPerSide) return H3_REFUSED;
                if (b.At(o).side != side) b.gridShade[size_t(i)] = 1;
            } else {
                b.gridShade[size_t(i)] = 3;
            }
        }
    }
    return true;
}

std::optional<int32_t> UpdateGrid(CombatScreen& s, Battle& b, bool postGridIsClean, bool setupGrid,
                                  bool isComputerAction, combat::CombatSearch& search,
                                  const combat::PathConstants& pk, const combat::CombatContext& c) {
    // not called here: combatManager::isComputerAction GOG 0x474ba0 - by design: the caller passes it in
    // (CombatView::UpdateGrid / ActionStart: combat::IsComputerAction).
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden)
    if (b.field.hidden) return 0;
    if (setupGrid) {
        const StackRef current{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
        if (b.currentMonSide < 0 || b.currentMonSide > 1 || b.currentMonIndex < 0 ||
            b.currentMonIndex >= combat::kStacksPerSide)
            return H3_REFUSED;
        const int32_t side = combat::ControllingSide(b.At(current));
        if (isComputerAction || side < 0 || side > 1 || !b.localHuman[size_t(side)]) {
            if (side < 0 || side > 1) return H3_REFUSED;
            b.gridShade.fill(0);
        } else if (!SetupGridForArmy(s, b, current, search, pk, c)) {
            return H3_REFUSED;
        }
    }
    if (postGridIsClean) s.gridPosted = 0;
    if (s.ui->skipBattleFrames && !postGridIsClean) return 0;  // the whole background is drawn anew after it
    if (!s.prefs.shadeLevel && !b.tacticsPhase && !s.prefs.showGrid && !b.debugFlags[2]) return 0;
    int32_t update = 0;
    Bitmap16& post = *s.postGrid;
    if (b.debugFlags[2] && s.cellShadow) {
        for (int32_t i = 0; i < kHexCount; ++i)
            if (b.field.obstacleBits[size_t(i)] & kCellBlocked) {
                DrawPcx8(s.cellShadow->pcx, 0, 0, 45, 52, post, CellUlx(b, i), CellUly(b, i), true);
                update = 1;
            }
    }
    if (s.prefs.shadeLevel || b.tacticsPhase) {
        bool changed = false, newGrid = false, oldGrid = false;
        for (int32_t i = 0; i < kHexCount; ++i)
            if (s.lastDrawGridShade[size_t(i)] != b.gridShade[size_t(i)]) {
                changed = true;
                break;
            }
        for (int32_t i = 0; i < kHexCount; ++i)
            if (b.gridShade[size_t(i)]) {
                newGrid = true;
                break;
            }
        for (int32_t i = 0; i < kHexCount; ++i)
            if (s.lastDrawGridShade[size_t(i)]) {
                oldGrid = true;
                break;
            }
        if (!postGridIsClean) {
            if (!changed) return 0;
            if (oldGrid) {
                CombatLimits l = kNullLimits;
                for (int32_t i = 0; i < kHexCount; ++i)
                    if (s.lastDrawGridShade[size_t(i)] != b.gridShade[size_t(i)] || b.gridShade[size_t(i)])
                        l.Include(CellLimits(b, i));
                l.Clip(kGridAreaLimits);
                s.preGrid->Draw(l.minX - 58, l.minY - 86, l.Width(), l.Height(), post, l.minX, l.minY, false);
                update = 1;
            }
        }
        if (newGrid && s.cellShadow) {
            for (int32_t i = 0; i < kHexCount; ++i)
                if (b.gridShade[size_t(i)]) {
                    post.Darken(CellUlx(b, i), CellUly(b, i), 45, 52, s.cellShadow->pcx, 0, 0);
                    update = 1;
                }
        }
    }
    if (s.prefs.showGrid && (!s.gridPosted || update)) {
        if (s.cellGrid)
            for (int32_t i = 0; i < kHexCount; ++i)
                if (!InvisibleColumn(i))
                    DrawPcx8(s.cellGrid->pcx, 0, 0, s.cellGrid->pcx.width, s.cellGrid->pcx.height, post,
                             CellUlx(b, i), CellUly(b, i), true);
        update = 1;
        s.gridPosted = 1;
    }
    s.lastDrawGridShade = b.gridShade;
    return update;
}

// ResourceManager::GetBackdrop GOG 0x55cf00: GetBitmap816 (the default.pcx fallback inside), drawn whole onto dst at
// (0, 0) and disposed; when even the fallback is missing, reportMissingTypedResource("GetBackdrop", bitmap8, name)
// and nothing is drawn.
void GetBackdrop(Ui& ui, const char* name, Bitmap16& dst) {
    if (res::Pcx8Resource* bg = ui.GetBitmap816(name)) {
        DrawPcx8(bg->pcx, 0, 0, bg->pcx.width, bg->pcx.height, dst, 0, 0, false);
        ui.Dispose(bg);
    } else if (ui.res && ui.res->onMissing) {
        ui.res->onMissing("GetBackdrop", 0x10, name);
    }
}

void DrawBackground(CombatScreen& s, Battle& b) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden)
    if (b.field.hidden || s.backgroundDrawn) return;
    Ui& ui = *s.ui;
    Bitmap16& post = *s.postGrid;
    GetBackdrop(ui, BackgroundFile(s, b.background).c_str(), post);
    if (b.largeObstacle >= 0) {
        if (b.largeObstacle >= 34) {
            Refuse(s);
        } else {
            const CombatScreenTables::Overlay& o = s.data.tables->overlays[size_t(b.largeObstacle)];
            if (res::Pcx8Resource* p = ui.GetBitmap816(o.name.c_str())) {
                DrawPcx8(p->pcx, 0, 0, p->pcx.width, p->pcx.height, post, o.x, o.y, true);
                ui.Dispose(p);
            }
        }
    }
    if (b.field.siege > 0 && b.field.hasMoat) {
        for (int32_t wall : {kWallMoat, kWallMoatLip}) {
            const game::WallSection* traits = WallTraits(s, b, wall);
            const res::Pcx8Resource* image = s.wallImages[size_t(wall)][0];
            if (traits && image)
                DrawPcx8(image->pcx, 0, 0, image->pcx.width, image->pcx.height, post, traits->x, traits->y, true);
        }
    }
    post.Draw(0x3a, 0x56, 0x2ab, 0x1d8, *s.preGrid, 0, 0, false);
    combat::CombatSearch unused;
    combat::PathConstants pk;
    combat::CombatContext c;
    UpdateGrid(s, b, true, false, false, unused, pk, c);
    // HD.UI.Ext.CombatMgr bit 2: the HiHook on this updateGrid call (0x4939d3, HD_SOD 0x010b3a00) draws the reach of
    // the stack under the pointer while Ctrl / Shift is held (ui/combat/hd_hover.h).
    if (combat::HdQuickFinishOn()) HdDrawReach(s, b, s.hdSetupGrid);
    post.Draw(0, 0, 800, 556, ui.Screen(), 0, 0, false);
    s.backgroundDrawn = 1;
}

void UpdateMouseGrid(CombatScreen& s, Battle& b, int32_t newIndex, const std::vector<int32_t>& hexes,
                     bool forceUpdate) {
    if (b.battleOver || b.field.hidden || !s.prefs.showMouseHex) return;
    if (newIndex == s.lastMouseGridIndex && !forceUpdate) return;
    Bitmap16& post = *s.postGrid;
    for (int32_t hex : s.oldMouseHexes) {
        const int32_t uly = CellUly(b, hex);
        const int32_t copyHeight = uly > 504 ? 556 - uly : 52;
        s.mouseBackground->Draw(b.backgroundOffset[size_t(hex)] * 45, 0, 45, copyHeight, post, CellUlx(b, hex), uly,
                                false);
        b.backgroundOffset[size_t(hex)] = -1;
    }
    uint8_t used[19] = {};
    int32_t offset = 0;
    for (int32_t hex : hexes) {
        while (offset < 19 && used[offset]) ++offset;  // the original tests used[offset] first (one past at 19)
        b.backgroundOffset[size_t(hex)] = int8_t(offset);
        if (offset < 19) used[offset] = 1;
        const int32_t uly = CellUly(b, hex);
        const int32_t copyHeight = uly > 504 ? 556 - uly : 52;
        post.Draw(CellUlx(b, hex), uly, 45, copyHeight, *s.mouseBackground, offset * 45, 0, false);
    }
    if (s.cellShadow)
        for (int32_t hex : hexes) post.Darken(CellUlx(b, hex), CellUly(b, hex), 45, 52, s.cellShadow->pcx, 0, 0);
    const CombatLimits saveExtent = s.extent;
    const int32_t saveLimit = s.limitToExtent;
    s.extent = kNullLimits;
    s.limitToExtent = 1;
    for (int32_t hex : s.oldMouseHexes)
        s.extent.Include({CellUlx(b, hex), CellUly(b, hex), CellUlx(b, hex) + 44, CellUly(b, hex) + 51});
    for (int32_t hex : hexes)
        s.extent.Include({CellUlx(b, hex), CellUly(b, hex), CellUlx(b, hex) + 44, CellUly(b, hex) + 51});
    s.extent.Clip(kCombatAreaLimits);
    post.Draw(s.extent.minX, s.extent.minY, s.extent.Width(), s.extent.Height(), s.ui->Screen(), s.extent.minX,
              s.extent.minY, false);
    DrawFrame(s, b, false, false, false, 0, true, false);
    UpdateCombatArea(s, b, s.extent);
    s.extent = saveExtent;
    s.limitToExtent = saveLimit;
    s.lastMouseGridIndex = newIndex;
    s.oldMouseHexes = hexes;
}

void UpdateMouseGrid(CombatScreen& s, Battle& b, int32_t newIndex, bool allowDuringAction) {
    if (combat::HdQuickFinishOn()) {
        // HD.UI.Ext.CombatMgr bit 2: the HiHook 0x493f10 (HD_SOD 0x010b4570) in place of the original
        // (ui/combat/hd_hover.h).
        const std::optional<HdMouseGridCall> c = HdMouseGridHexes(combat::HdCombatHoverState(), b, newIndex,
                                                                  allowDuringAction, s.processingAction != 0,
                                                                  s.prefs.shadeLevel != 0);
        if (!c) return Refuse(s);
        if (c->call) UpdateMouseGrid(s, b, c->hex, c->hexes, c->force);
        return;
    }
    if (s.processingAction && !allowDuringAction) return;
    std::vector<int32_t> hexes;
    if (ValidHex(newIndex) && !InvisibleColumn(newIndex))
        hexes.push_back(newIndex);
    else
        newIndex = -1;
    UpdateMouseGrid(s, b, newIndex, hexes, false);
}

// drawFrame's wait for the frame's time.
static void DelayFrame(CombatScreen& s, int32_t delay) {
    Ui& ui = *s.ui;
    ui.DelayTil(ui.timers[0]);
    const float mod = CombatSpeedFactor(s).value_or(1.0f);
    const int32_t interval = combat::Ftol(double(delay) * double(mod));
    const int32_t lag = int32_t(ui.Time() - ui.timers[0]);
    ui.timers[0] += uint32_t(interval > lag ? interval : lag);
}

void DrawFrame(CombatScreen& s, Battle& b, bool update, bool limitCreatureEffect, bool limitDraw, int32_t delay,
               bool refreshBackground, bool doDelayTil) {
    if (b.battleOver || b.field.hidden || !s.combatShowIt) return;
    Ui& ui = *s.ui;
    if (ui.skipBattleFrames) {
        if (doDelayTil) DelayFrame(s, delay);
        if (limitCreatureEffect || limitDraw) s.limitToExtent = 0;
        return;
    }
    if (doDelayTil && ui.passBattleFrame && ui.passBattleFrame()) {
        ui.battleFrameMissed = true;
        DelayFrame(s, delay);
        if (limitCreatureEffect || limitDraw) s.limitToExtent = 0;
        return;
    }
    if (std::exchange(ui.battleFrameMissed, false)) {
        limitCreatureEffect = limitDraw = false;
        s.limitToExtent = 0;
    }
    if (limitCreatureEffect) {
        ComputeMaxExtent(s, b);
        s.limitToExtent = 1;
    }
    if (s.window && s.window->ChatChanged()) {
        limitCreatureEffect = limitDraw = false;
        s.limitToExtent = 0;
        if (s.backgroundDrawn) {
            const CombatLimits r = s.window->ChatRect();
            s.postGrid->Draw(r.minX, r.minY, r.maxX, r.maxY, ui.Screen(), r.minX, r.minY, false);
        } else {
            DrawBackground(s, b);
        }
    } else if (refreshBackground) {
        if (s.backgroundDrawn) {
            if (limitCreatureEffect || limitDraw || s.limitToExtent)
                s.postGrid->Draw(s.extent.minX, s.extent.minY, s.extent.Width(), s.extent.Height(), ui.Screen(),
                                 s.extent.minX, s.extent.minY, false);
            else
                s.postGrid->Draw(0, 0, 800, 556, ui.Screen(), 0, 0, false);
        } else {
            DrawBackground(s, b);
        }
    }
    const bool fortified = b.field.siege > 0;
    // The underlay obstacles first (row by row, columns 1..15).
    for (int32_t row = 0; row < combat::kHexRows; ++row)
        for (int32_t column = 1; column < kLastColumn; ++column)
            DrawObstacleAt(s, b, row * kRowStride + column, true);
    if (fortified) {
        if (const game::WallSection* t = WallTraits(s, b, kWallBack))
            DrawObject(s, s.wallImages[kWallBack][0], t->x, t->y);
        else
            Refuse(s);
    }
    for (size_t side = 0; side < combat::kSides; ++side) {
        if (!b.field.heroes[side]) continue;
        if (s.flagSprites[side])
            DrawCombatHero(s, *s.flagSprites[side], 0, b.heroFlagFrame[side], side ? 755 : 29, 20, &s.flagLimits[side],
                           false);
        else
            Refuse(s);
        if (s.heroSprites[side])
            DrawCombatHero(s, *s.heroSprites[side], b.heroFrameType[side], b.heroFrameIndex[side], side ? 693 : -43,
                           -19, &s.heroLimits[side], side != 0);
        else
            Refuse(s);
    }
    if (fortified) DrawWallAt(s, b, 255, 1);
    for (int32_t row = 0; row < combat::kHexRows; ++row) {
        if (fortified && row == kGateRow && b.field.siegeKind != kDrawbridgeUp) {
            const int32_t state = b.field.siegeKind;
            const game::WallSection* t = WallTraits(s, b, kWallDoor);
            if (!t || state < 0 || state >= 5)
                Refuse(s);
            else
                DrawObject(s, s.wallImages[kWallDoor][size_t(state)], t->x, t->y);
        }
        int32_t xStart = 0, xStop = kRowStride, xChange = 1;
        if (fortified && row >= 6) {
            xStart = kLastColumn;
            xStop = -1;
            xChange = -1;
        }
        for (int32_t priority = 0; priority <= kDrawSinglePass; ++priority) {
            for (int32_t column = xStart; column != xStop; column += xChange) {
                const int32_t hex = row * kRowStride + column;
                if (fortified && priority == kDrawWall) {
                    DrawWallAt(s, b, hex, xChange);
                } else if (priority == kDrawCorpse) {
                    const combat::DeadList& dead = b.dead[size_t(hex)];
                    // i < m_bodiesInHex with no bound (CMB-F06): past 14 the rows read the cell's next bytes.
                    for (int32_t body = 0; body < dead.count; ++body) {
                        // Inlined here: hexcell::getDeadArmy GOG 0x4e71b0 (a side below 0 is the original's null
                        // army, read at once: refused; otherwise the flat index side * 21 + slot, unchecked)
                        const std::optional<int8_t> side = combat::DeadRowByte(b, hex, combat::kDeadRowSide, body);
                        const std::optional<int8_t> slot = combat::DeadRowByte(b, hex, combat::kDeadRowSlot, body);
                        if (!side || !slot) {  // the cell's bytes we do not hold
                            Refuse(s);
                            break;
                        }
                        const StackRef d = *side < 0 ? StackRef{int8_t(combat::kBadSide), 0} : combat::DeadStack(*side, *slot);
                        if (d.Bad()) {
                            Refuse(s);
                            continue;
                        }
                        const std::optional<int8_t> second = combat::DeadRowByte(b, hex, combat::kDeadRowSecond, body);
                        if (!second) {
                            Refuse(s);
                            break;
                        }
                        if (*second != b.At(d).orientation)
                            DrawStack(s, b, d, b.squareX[size_t(hex)], b.squareY[size_t(hex)], false);
                    }
                } else if (priority == kDrawObstacle) {
                    DrawObstacleAt(s, b, hex, false);
                }
                if (CellHasArmy(b, hex)) DrawOccupant(s, b, hex, priority, false);
            }
        }
        if (fortified && row == kGateRow && b.field.siegeKind == kDrawbridgeDown && s.wallImages[kWallDoorRope][1]) {
            if (const game::WallSection* t = WallTraits(s, b, kWallDoorRope))
                DrawObject(s, s.wallImages[kWallDoorRope][1], t->x, t->y);
        }
        if (s.pollSound) s.pollSound();  // pollSound GOG 0x4ed490 after each row (host: the screen's pollSound)
    }
    if (fortified) {
        DrawWallAt(s, b, 200, -1);
        DrawWallAt(s, b, 251, -1);
    }
    if (s.window) s.window->DrawChatText();
    // host: DrawSubwindows - combatManager::drawCreatureAndHeroSubwindows GOG 0x495650 (CombatWindowLink's)
    if (s.prefs.armyInfoLevel && s.window) s.window->DrawSubwindows();
    if (doDelayTil) DelayFrame(s, delay);
    if (update) {
        if (!limitCreatureEffect && !limitDraw) {
            UpdateCombatArea(s, b);
            return;
        }
        s.extent.Clip(kCombatAreaLimits);
        UpdateCombatArea(s, b, s.extent);
    }
    if (limitCreatureEffect || limitDraw) s.limitToExtent = 0;
}

void ComputeMaxExtent(CombatScreen& s, Battle& b) {
    for (int side = 0; side < combat::kSides; ++side)
        for (int slot = 0; slot < combat::kSideStacks; ++slot) {
            if (!b.redraw[size_t(side * combat::kSideStacks + slot)]) continue;
            const BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
            if (!ValidHex(st.position)) {
                Refuse(s);
                continue;
            }
            s.saveBiggestExtent = 1;
            s.computeExtentOnly = 1;
            DrawStack(s, b, {int8_t(side), int8_t(slot)}, b.squareX[size_t(st.position)],
                      b.squareY[size_t(st.position)], false);
            s.computeExtentOnly = 0;
            s.saveBiggestExtent = 0;
        }
    for (size_t side = 0; side < combat::kSides; ++side) {
        if (!b.redraw[kRedrawHero + side] && !b.redraw[kRedrawFlag + side]) continue;
        if (s.heroSprites[side])
            ComputeExtent(s, *s.heroSprites[side], b.heroFrameType[side], b.heroFrameIndex[side], side ? 693 : -43, -19,
                          &s.heroLimits[side], side != 0, true);
        else
            Refuse(s);
        if (s.flagSprites[side])
            ComputeExtent(s, *s.flagSprites[side], 0, b.heroFlagFrame[side], side ? 755 : 29, 20, &s.flagLimits[side],
                          false, true);
        else
            Refuse(s);
    }
    for (size_t i = 0; i < b.obstacles.size(); ++i) {
        const res::Def* sprite = i < s.obstacleSprites.size() ? s.obstacleSprites[i] : nullptr;
        if (!sprite || SpriteFrames(*sprite, 0) <= 1) continue;
        const Battle::Obstacle& o = b.obstacles[i];
        if (o.shape < 0 || o.shape >= kShapeCount) {
            Refuse(s);
            continue;
        }
        const int32_t yOffset = 42 * (s.data.tables->shapes[size_t(o.shape)].minRow - 1);
        ComputeExtent(s, *sprite, 0, b.obstacleFrame % SpriteFrames(*sprite, 0), CellUlx(b, o.anchor),
                      CellUly(b, o.anchor) - yOffset, nullptr, false, true);
    }
    for (size_t q = 0; q < kArrowTowers; ++q) {
        if (!b.redraw[kRedrawArcher + q] || !s.archerSprites[q]) continue;
        s.saveBiggestExtent = 1;
        s.computeExtentOnly = 1;
        const combat::TowerState& a = b.towers[q];
        DrawArcher(s, *s.archerSprites[q], a.defGroup, a.frame, ArcherX(s, a, *s.archerSprites[q]), a.y - kArcherYBias,
                   nullptr, !a.orientation, false);
        s.computeExtentOnly = 0;
        s.saveBiggestExtent = 0;
    }
    s.extent.Clip(kCombatAreaLimits);
}

namespace {

// TPalette16::Cycle 0x522950 with a negative step: the colours begin..end move up by one, the last to begin.
void CycleDown(res::Palette16& p, int begin, int end) { res::CyclePalette16(p, begin, end, -1); }

// markCreatureEffect: the stack's redraw mark (an arrow tower's turret instead).
void MarkCreatureEffect(Battle& b, int32_t side, int32_t slot) {
    BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
    if (st.type == kArrowTowerType)
        combat::MarkTower(b, st);
    else
        b.redraw[size_t(side * combat::kSideStacks + slot)] = 1;
}

// GameTime::nextFrameTime: the next frame after this one, interval later or now when late.
uint32_t NextFrameTime(Ui& ui, uint32_t thisFrame, int32_t interval) {
    int32_t lag = int32_t(ui.Time() - thisFrame);
    if (interval > lag) lag = interval;
    return thisFrame + uint32_t(lag);
}

int32_t FidgetFrequency(const BattleStack& st) {
    int32_t v;
    std::memcpy(&v, st.creatureAnimation + 0x44, 4);
    return v;
}

}  // namespace

// safeRandom GOG 0x50b1d0: random(min, max); in a network game (g_remoteOn) the clock instead (GameTime::get() modulo
// the range), so that the animations do not move the machines' shared random sequence.
static int32_t SafeRandom(const CombatScreen& s, Random& rng, int32_t lo, int32_t hi) {
    if (!s.remoteOn) return mod::SafeStream(rng).Range(lo, hi);
    if (hi == lo) return hi;
    if (hi < lo) return lo;
    return lo + int32_t(s.ui->Time() % uint32_t(hi - lo + 1));
}

int32_t ShownCombatSpeed(const CombatScreen& s) { return s.ui->watchedBattleSpeed >= 0 ? s.ui->watchedBattleSpeed : s.prefs.speed; }

std::optional<float> CombatSpeedFactor(const CombatScreen& s) {
    static constexpr std::array<float, size_t(mod::kSodSpLastCombatSpeed) + 1> kSodSpSpeeds = {
        1.0f, 0.63f, 0.4f, 0.3f, 0.2f, 0.1f, 0.075f, 0.05f, 0.025f, 0.01f};
    const int32_t speed = ShownCombatSpeed(s);
    if (speed < 0 || speed > mod::LastCombatSpeed()) return std::nullopt;
    if (!mod::SodSpLoaded()) return s.data.tables->speedMod[size_t(speed)];
    if (speed > 2) mod::NoteChange("SoD_SP loaded: a combat speed past the game's three");
    return kSodSpSpeeds[size_t(speed)];
}

std::array<uint32_t, combat::kSides * combat::kStacksPerSide>& WaitingStackTimes() {
    static std::array<uint32_t, combat::kSides * combat::kStacksPerSide> times{};
    return times;
}

// H3.CombatAnimation's HiHook on cycleCombatScreen (0x495c50, handler 0x10001000), before the original: every stack
// standing in its waiting sequence (2) steps to that sequence's next frame, at most once in 95 ms and up to 10 ms
// more at random; the time of the next step may lie ahead, which the unsigned difference takes as long past, so such a
// stack steps again at once. Then a frame limited to the marked stacks. (Its LoHook in loadArmies clears the marks
// of a new battle: combat::LoadArmies.)
static void AnimateWaitingStacks(CombatScreen& s, Battle& b, Random& rng) {
    constexpr uint32_t kStepTime = 95;
    constexpr int32_t kMaxExtraTime = 10;
    for (int32_t side = 0; side < combat::kSides; ++side)
        for (int32_t slot = 0; slot < b.stackCount[size_t(side)] && slot < combat::kSideStacks; ++slot) {
            BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
            if (st.type == kArrowTowerType || (st.info.flags & kImmobilized) || combat::Incapacitated(st) ||
                st.count == 0 || stackfield::FrameType(st) != kWait)
                continue;
            const res::Def* icon = s.stackSprites[size_t(side)][size_t(slot)];
            const int32_t frames = icon ? SpriteFrames(*icon, kWait) : 0;
            if (frames == 0) continue;
            const uint32_t now = s.ui->Time();
            uint32_t& last = WaitingStackTimes()[size_t(side * combat::kStacksPerSide + slot)];
            if (now - last < kStepTime) continue;
            b.redraw[size_t(side * combat::kSideStacks + slot)] = 1;
            stackfield::FrameIndex(st) = (stackfield::FrameIndex(st) + 1) % frames;
            last = uint32_t(SafeRandom(s, rng, 0, kMaxExtraTime)) + now;
            mod::NoteChange("H3.CombatAnimation");
        }
    ComputeMaxExtent(s, b);
    DrawFrame(s, b, true, false, false, 0, true, false);
}

bool CycleCombatScreen(CombatScreen& s, Battle& b, Random& rng) {
    if (mod::SodSp(&mod::Options::SodSp::combatAnimation)) AnimateWaitingStacks(s, b, rng);
    // host: Time — GameTime::get GOG 0x4f82e0 (ui.Time: the host's clock)
    Ui& ui = *s.ui;
    ResetLimitCreature(s, b);
    for (size_t side = 0; side < combat::kSides; ++side)
        if (s.flagSprites[side] && b.field.heroes[side]) {
            const int32_t frames = SpriteFrames(*s.flagSprites[side], 0);
            if (frames == 0) return false;  // a division by zero
            b.heroFlagFrame[side] = (b.heroFlagFrame[side] + 1) % frames;
            b.redraw[kRedrawFlag + side] = 1;
        }
    int32_t selectorSide = -1, selectorIndex = -1;
    if (!b.activeStack.Null()) {
        const BattleStack& a = b.At(b.activeStack);
        selectorSide = a.side;
        selectorIndex = a.sideIndex;
    }
    int32_t highlighterSide = -1, highlighterIndex = -1;
    if (b.blueHighlight) {
        if (!ValidHex(b.creatureAtMousePos)) return false;
        highlighterSide = b.field.cellSide[size_t(b.creatureAtMousePos)];
        highlighterIndex = b.field.cellIndex[size_t(b.creatureAtMousePos)];
    }
    bool cycling = false;
    uint8_t cycle[combat::kSides][combat::kSideStacks] = {};
    for (int32_t side = 0; side < combat::kSides; ++side)
        for (int32_t slot = 0; slot < b.stackCount[size_t(side)]; ++slot) {
            if (slot >= combat::kSideStacks) return false;
            BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
            const res::Def* icon = s.stackSprites[size_t(side)][size_t(slot)];
            if (!(st.info.flags & kImmobilized) && !combat::Incapacitated(st) && st.type != kArrowTowerType) {
                bool fidget = stackfield::FrameType(st) == kFidget;
                if (!fidget && stackfield::FrameType(st) == kWait) {
                    if (!icon) return false;
                    fidget = SpriteFrames(*icon, kFidget) > 0 &&
                             int32_t(ui.Time() - st.lastAnimationTime) > FidgetFrequency(st);
                }
                if (fidget) {
                    MarkCreatureEffect(b, side, slot);
                    cycling = true;
                    cycle[side][slot] = 1;
                }
            }
            if (stackfield::AreaEffectTarget(st)) MarkCreatureEffect(b, side, slot);
        }
    if (selectorSide != -1 && selectorIndex != -1) {
        if (selectorSide < 0 || selectorSide > 1 || selectorIndex < 0 || selectorIndex >= combat::kStacksPerSide)
            return false;
        MarkCreatureEffect(b, selectorSide, selectorIndex);
    }
    if (highlighterSide != -1 && highlighterIndex != -1) {
        if (highlighterSide < 0 || highlighterSide > 1 || highlighterIndex < 0 ||
            highlighterIndex >= combat::kStacksPerSide)
            return false;
        MarkCreatureEffect(b, highlighterSide, highlighterIndex);
    }
    // The heroes: an animation playing goes on; an idle hero plays its reaction (doh / yeah, once a round, when the
    // current side's player is a local human) or fidgets after 4.5 seconds.
    int32_t nextType[combat::kSides] = {-1, -1};
    for (size_t side = 0; side < combat::kSides; ++side) {
        const res::Def* hero = s.heroSprites[side];
        if (!hero) continue;
        const int32_t type = b.heroFrameType[side];
        uint8_t& playDoh = b.heroReaction[side];
        uint8_t& playYeah = b.heroReaction[combat::kSides + side];
        uint8_t& dohPlayed = b.reactionPlayed[side];
        uint8_t& yeahPlayed = b.reactionPlayed[combat::kSides + side];
        auto localPlayer = [&]() {
            // Inlined here: game::isLocalHuman GOG 0x4ce970 (a player outside 0..7 is not; else playerData::isLocalHuman,
            // taken for each player into s.localHumanPlayers when the screen opens - neither flag changes in a battle)
            const int32_t current = b.currentActiveSide;
            const int32_t player = current == 0 || current == 1 ? b.playerIds[size_t(current)] : -1;
            return player >= 0 && player < kPlayerColors && s.localHumanPlayers[size_t(player)] != 0;
        };
        if (type == kHeroDoh || type == kHeroYeah || type == kHeroFidget) {
            b.redraw[kRedrawHero + side] = 1;
        } else if (type == kHeroIdle && !dohPlayed && playDoh) {
            const bool local = localPlayer();
            playYeah = playDoh = 0;
            if (local) {
                dohPlayed = 1;
                if (SpriteFrames(*hero, kHeroDoh) > 0) {
                    nextType[side] = kHeroDoh;
                    b.redraw[kRedrawHero + side] = 1;
                }
            }
        } else if (type == kHeroIdle && !yeahPlayed && playYeah) {
            const bool local = localPlayer();
            playYeah = playDoh = 0;
            if (local) {
                yeahPlayed = 1;
                if (SpriteFrames(*hero, kHeroYeah) > 0) {
                    b.redraw[kRedrawHero + side] = 1;
                    nextType[side] = kHeroYeah;
                }
            }
        } else if (type == kHeroIdle && int32_t(ui.Time() - b.heroFidgetTime[side]) > kHeroFidgetDelay) {
            b.redraw[kRedrawHero + side] = 1;
            nextType[side] = kHeroFidget;
        }
    }
    ComputeMaxExtent(s, b);
    if (cycling) {
        for (int32_t side = 0; side < combat::kSides; ++side)
            for (int32_t slot = 0; slot < b.stackCount[size_t(side)]; ++slot) {
                if (!cycle[side][slot]) continue;
                BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
                if (stackfield::FrameType(st) == kWait) {
                    stackfield::FrameType(st) = kFidget;
                    stackfield::FrameIndex(st) = 0;
                    continue;
                }
                const int32_t frequency = FidgetFrequency(st);
                if (frequency && SafeRandom(s, rng, 0, 100) >= 8) ++stackfield::FrameIndex(st);
                const res::Def* icon = s.stackSprites[size_t(side)][size_t(slot)];
                if (!icon) return false;
                if (stackfield::FrameIndex(st) >= SpriteFrames(*icon, kFidget)) {
                    stackfield::FrameType(st) = kWait;
                    stackfield::FrameIndex(st) = 0;
                    st.lastAnimationTime = ui.Time();
                    if (frequency > 0)
                        st.lastAnimationTime = uint32_t(combat::Ftol(
                            double(st.lastAnimationTime) +
                            (double(SafeRandom(s, rng, 0, frequency)) * 0.5 - double(frequency) * 0.25)));
                }
            }
    }
    for (size_t side = 0; side < combat::kSides; ++side) {
        if (!b.redraw[kRedrawHero + side]) continue;
        if (nextType[side] != -1) {
            b.heroFrameType[side] = nextType[side];
            b.heroFrameIndex[side] = 0;
        } else {
            if (!s.heroSprites[side]) return false;
            ++b.heroFrameIndex[side];
            if (b.heroFrameIndex[side] >= SpriteFrames(*s.heroSprites[side], b.heroFrameType[side])) {
                b.heroFrameType[side] = kHeroIdle;
                b.heroFrameIndex[side] = 0;
                b.heroFidgetTime[side] = ui.Time();
            }
        }
    }
    ++b.obstacleFrame;
    if (s.systemPalette) {
        CycleDown(*s.systemPalette, 96, 103);
        CycleDown(*s.systemPalette, 112, 119);
    }
    DrawFrame(s, b, true, true, false, 0, true, false);
    ui.Time();
    ui.timers[8] = NextFrameTime(ui, ui.timers[8], 100);
    return true;
}

bool DoAnimations(CombatScreen& s, Battle& b, Random& rng) {
    // host: Time — GameTime::get GOG 0x4f82e0 (ui.IsPast / CycleCombatScreen's ui.Time: the host's clock)
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden)
    if (b.field.hidden) return true;
    Ui& ui = *s.ui;
    if (ui.IsPast(ui.timers[0])) {
        if (s.pollSound) s.pollSound();
        const float mod = CombatSpeedFactor(s).value_or(1.0f);
        ui.timers[0] = NextFrameTime(ui, ui.timers[0], combat::Ftol(double(mod) * 100.0));  // x87: not rounded to float
    }
    if (ui.IsPast(ui.timers[8]) && !s.processingAction) {
        s.processingAction = 1;
        const bool ok = CycleCombatScreen(s, b, rng);
        s.processingAction = 0;
        return ok;
    }
    return true;
}


// ---- Animation primitives ----

void SetupAnimation(CombatScreen& s, Battle& b, StackRef r) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden)
    if (b.field.hidden) return;
    BattleStack& st = b.At(r);
    if (!ValidHex(st.position)) {
        Refuse(s);
        return;
    }
    s.extent = kNullLimits;
    s.saveBiggestExtent = 1;
    s.computeExtentOnly = 1;
    DrawStack(s, b, r, b.squareX[size_t(st.position)], b.squareY[size_t(st.position)], false);
    s.computeExtentOnly = 0;
    s.saveBiggestExtent = 0;
    stackfield::NotHere(st) = 1;
    DrawFrame(s, b, false, false, false, 0, true, false);
    stackfield::NotHere(st) = 0;
    s.ui->Screen().Draw(0, 0, 800, 600, *s.postGrid, 0, 0, false);
    s.backgroundDrawn = 0;
}

bool PlayAnimation(CombatScreen& s, Battle& b, StackRef r, int32_t sequence, int32_t frames, int32_t startFrame) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden)
    if (b.field.hidden) return true;
    Ui& ui = *s.ui;
    BattleStack& st = b.At(r);
    const res::Def* icon = s.stackSprites[size_t(r.side)][size_t(r.index)];
    if (!icon || !ValidHex(st.position)) return false;
    if (frames < 0) frames = SpriteFrames(*icon, sequence) - startFrame;
    stackfield::FrameType(st) = sequence;
    const std::optional<float> factor = CombatSpeedFactor(s);
    if (!factor) return false;  // the table is indexed unchecked
    const float mod = *factor;
    int32_t delay;
    if (sequence == 0) {
        const int32_t walkFrames = SpriteFrames(*icon, 0);
        int32_t walkTime;
        std::memcpy(&walkTime, st.creatureAnimation + 0x48, 4);
        // A walk group with no frames (R-3): the x87 division by 0.0 gives an infinity (or a NaN for a zero walk
        // time), which _ftol turns into the integer indefinite, whose low word Ftol returns: 0. Then nframes is
        // -startFrame, so no frame runs unless the caller asked for some.
        delay = walkFrames == 0 ? combat::Ftol(std::numeric_limits<double>::infinity())
                                : combat::Ftol(double(float(walkTime)) * double(mod) / double(float(walkFrames)));
    } else {
        delay = combat::Ftol(double(mod) * 100.0);
    }
    CombatLimits bounds = s.extent;
    for (stackfield::FrameIndex(st) = startFrame; stackfield::FrameIndex(st) < frames + startFrame;
         ++stackfield::FrameIndex(st)) {
        CombatLimits frame = bounds;
        s.postGrid->Draw(frame.minX, frame.minY, frame.Width(), frame.Height(), ui.Screen(), frame.minX, frame.minY, false);
        s.extent = kNullLimits;
        s.saveBiggestExtent = 1;
        s.computeExtentOnly = 1;
        DrawStack(s, b, r, b.squareX[size_t(st.position)], b.squareY[size_t(st.position)], false);
        s.computeExtentOnly = 0;
        s.saveBiggestExtent = 0;
        s.extent.minX -= 17;
        s.extent.maxX += 17;
        bounds = s.extent;
        frame.Include(bounds);
        s.extent = frame;
        s.limitToExtent = 1;
        DrawFrame(s, b, false, false, false, 0, false, false);
        s.limitToExtent = 0;
        ui.DelayTil(ui.timers[0]);
        ui.timers[0] = NextFrameTime(ui, ui.timers[0], delay);
        ui.wm->UpdateScreen(frame.minX, frame.minY, frame.Width(), frame.Height());
    }
    if (frames > 0) --stackfield::FrameIndex(st);
    return true;
}

res::Def* LoadSpellEffect(CombatScreen& s, int32_t effect) {
    if (s.powSpellEffect != effect) {
        if (s.powSprite) {
            res::ResourceItem* p = s.powSprite;
            s.ui->Dispose(p);
        }
        if (effect != -1) {
            if (effect < 0 || effect >= kMagicAnimations) {
                Refuse(s);
                s.powSprite = nullptr;
            } else {
                s.powSprite = s.ui->GetSprite(s.data.tables->spellEffects[size_t(effect)].sprite.c_str());
            }
        } else {
            s.powSprite = nullptr;
        }
        s.powSpellEffect = effect;
    }
    return s.powSprite;
}

bool SpellEffectOnStack(CombatScreen& s, Battle& b, int32_t effect, StackRef target, int32_t delay, bool wince) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden, set from its inputs at the start)
    if (b.field.hidden || effect < 0 || effect >= kMagicAnimations) return true;
    if (s.data.tables->spellEffects[size_t(effect)].sprite.empty()) return true;
    BattleStack& st = b.At(target);
    if (stackfield::FrameType(st) == combat::kSeqWince) wince = false;
    if (LoadSpellEffect(s, effect)) stackfield::ShowPowEffect(st) = 1;
    const res::Def* pow = s.powSprite;
    const res::Def* icon = s.stackSprites[size_t(target.side)][size_t(target.index)];
    if (!pow || !icon) return false;  // the original reads the null sprite
    const int32_t powFrames = SpriteFrames(*pow, 0);
    int32_t frame = 0;
    if (wince) {
        stackfield::FrameType(st) = combat::kSeqWince;
        while (frame < SpriteFrames(*icon, combat::kSeqWince)) {
            stackfield::FrameIndex(st) = frame;
            s.powFrameIndex = frame < powFrames ? frame : powFrames;
            DrawFrame(s, b, true, false, false, 100, true, true);
            ++frame;
        }
        stackfield::FrameType(st) = kWait;
        stackfield::FrameIndex(st) = 0;
        if (frame >= powFrames) DrawFrame(s, b, true, false, false, 0, true, false);
    }
    // host: s.immersion - playImmEffect GOG 0x4b69f0 (the force-feedback effect by name, count 1)
    if (s.immersion) s.immersion(s.data.tables->spellEffects[size_t(effect)].name.c_str());
    while (frame < powFrames) {
        s.powFrameIndex = frame;
        DrawFrame(s, b, true, false, false, delay, true, true);
        ++frame;
    }
    stackfield::ShowPowEffect(st) = 0;
    DrawFrame(s, b, true, false, false, delay, true, true);
    return true;
}

bool SpellEffectOnHex(CombatScreen& s, Battle& b, int32_t effect, int32_t hex, int32_t delay, bool leaveLastFrame) {
    delay = mod::TurboDelay(delay, ShownCombatSpeed(s));  // SoD_SP's HiHook 0x496590 (GOG 0x496a10)
    if (b.field.hidden || effect < 0 || effect >= kMagicAnimations) return true;
    const CombatScreenTables::SpellEffect& traits = s.data.tables->spellEffects[size_t(effect)];
    if (traits.sprite.empty()) return true;
    const res::Def* pow = LoadSpellEffect(s, effect);
    if (!pow || !ValidHex(hex)) return false;
    const int32_t w = int32_t(pow->width), h = int32_t(pow->height);
    int32_t x, y;
    switch (traits.flags & kEffectPlacementMask) {
    case kPlaceBottom: x = b.squareX[size_t(hex)] - w / 2; y = CellUly(b, hex) - h + 52; break;
    case kPlaceMiddle: x = b.squareX[size_t(hex)] - w / 2; y = b.squareY[size_t(hex)] - h / 2 - 37; break;
    case kPlaceCell: x = CellUlx(b, hex); y = CellUly(b, hex) - h + 52; break;
    // Any other placement (Firestorm 0xf, Death Cloud 0x10f, the bolts' 2, Magic Resistance's 3): the original's
    // switch has no arm for it and both coordinates are the leaveLastFrame argument's dword (GOG 0x496b3d: mov ebx /
    // edi, [ebp+14h]); its callers push 0 or 1 - the effect drawn at (0, 0) or (1, 1) (uitest14; it was refused).
    default: x = y = leaveLastFrame ? 1 : 0; break;
    }
    // host: s.immersion - playImmEffect GOG 0x4b69f0 (the force-feedback effect by name, count 1)
    if (s.immersion) s.immersion(traits.name.c_str());
    for (int32_t frame = 0; frame < SpriteFrames(*pow, 0); ++frame) {
        DrawFrame(s, b, false, false, false, delay, true, true);
        if (const res::DefFrame* f = SpriteFrame(*pow, 0, frame)) {
            Bitmap16& screen = s.ui->Screen();
            const res::DefBlit bl = BlitTo(screen, 0, 0, w, h, x, y);
            res::DefDrawTransparent(*f, bl, pow->pal16, s.ui->blend, false, (traits.flags >> 8) & 1);
        }
        UpdateCombatArea(s, b);  // scrollTo never redraws on a fixed screen
    }
    if (!leaveLastFrame) DrawFrame(s, b, true, false, false, delay, true, true);
    return true;
}

// castSpell GOG 0x59fe30's Remove Obstacle, the fizzle's start (m_saveBiggestExtent and m_computeExtentOnly around
// drawObstacle(m_cells[hex]) GOG 0x495730, then saveFizzleSourceX over the extent).
void ObstacleFizzleStart(CombatScreen& s, Battle& b, int32_t hex) {
    if (b.field.hidden) return;
    s.saveBiggestExtent = 1;
    s.computeExtentOnly = 1;
    if (ValidHex(hex)) DrawObstacle(s, b, hex);
    else Refuse(s);
    s.computeExtentOnly = 0;
    s.saveBiggestExtent = 0;
    s.ui->wm->SaveFizzleSourceX(s.extent.minX, s.extent.minY, s.extent.Width(), s.extent.Height());
}

int DrawObstacleOf(CombatScreen& s, const Battle& b, int32_t hex) { return DrawObstacle(s, b, hex); }

// The fizzle's end: a frame without the obstacle (not shown), then fizzleForwardX over the extent.
void ObstacleFizzleEnd(CombatScreen& s, Battle& b, int32_t effect) {
    if (b.field.hidden) return;
    DrawFrame(s, b, false, false, false, 0, true, false);
    s.ui->wm->FizzleForwardX(s.extent.minX, s.extent.minY, s.extent.Width(), s.extent.Height(), effect);
}

int DrawEffectFrame(CombatScreen& s, const res::Def& sprite, int frame, int x, int y, bool flipped, bool alpha) {
    return DrawSpellEffect(s, sprite, frame, x, y, flipped, alpha);
}

// army::setInsideAreaEffect GOG 0x43efe0 (value): the area-effect latch (+0x4f1); false when it already holds the value.
// A change marks the stack for a redraw (markCreatureEffect) and, when raised, poses it: fidget when its sprite has
// the sequence and it is not fidgeting already, else wait.
// (side, slot): the stack's place in the arrays, for its sprite (m_stdIcon).
static bool SetInsideAreaEffect(CombatScreen& s, Battle& b, int32_t side, int32_t slot, uint8_t value) {
    BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
    if (stackfield::AreaEffectTarget(st) == value) return false;
    stackfield::AreaEffectTarget(st) = value;
    MarkCreatureEffect(b, st.side, st.sideIndex);
    if (value) {
        const res::Def* icon = s.stackSprites[size_t(side)][size_t(slot)];
        if (icon && SpriteFrames(*icon, kFidget) > 0 && stackfield::FrameType(st) != kFidget) {
            stackfield::FrameType(st) = kFidget;
            stackfield::FrameIndex(st) = 0;
        } else if (stackfield::FrameType(st) != kWait) {
            stackfield::FrameType(st) = kWait;
            stackfield::FrameIndex(st) = 0;
        }
    }
    return true;
}

std::optional<bool> MarkAreaHighlights(CombatScreen& s, Battle& b, int32_t spell, int32_t mastery, int32_t hex,
                                       const combat::CombatContext& c) {
    constexpr int32_t kFrostRing = Raw(content::SpellId::FrostRing), kInferno = Raw(content::SpellId::Inferno);
    static const int32_t kBerserkRadius[4] = {0, 0, 1, 2};  // g_berserkRadius by mastery
    if (!combat::MarkSpellArea(b, spell, hex, mastery, c)) return H3_REFUSED;
    bool changed = false;
    for (int32_t side = 0; side < combat::kSides; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            if (i >= combat::kStacksPerSide) return H3_REFUSED;
            BattleStack& st = b.stacks[size_t(side)][size_t(i)];
            if (st.info.flags & kImmobilized) continue;
            const std::optional<bool> valid =
                combat::ValidSpellTarget(b, spell, b.currentActiveSide, StackRef{int8_t(side), int8_t(i)}, true, c, 0);
            if (!valid) return H3_REFUSED;
            if (!*valid) continue;
            const size_t at = size_t(side) * combat::kSideStacks + size_t(i);  // m_effected[2][20]
            if (at >= b.massSpellTarget.size()) return H3_REFUSED;
            if (SetInsideAreaEffect(s, b, side, i, b.massSpellTarget[at])) changed = true;
        }
    if (s.prefs.showMouseHex) {
        std::vector<int32_t> hexes;
        if (spell == combat::kSpellBerserk) {
            // Inlined here: combatManager::markBerserkAreaEffect GOG 0x5a4430 (hexes): the cells within the radius,
            // on the field.
            if (mastery < 0 || mastery > 3) return H3_REFUSED;  // g_berserkRadius past its table
            const std::optional<std::vector<int32_t>> area = combat::AreaHexes(hex, kBerserkRadius[mastery], true);
            if (!area) return H3_REFUSED;
            for (int32_t h : *area)
                if (h >= 0 && h < kHexCount) hexes.push_back(h);
        } else {
            const std::optional<std::vector<int32_t>> area =
                combat::AreaHexes(hex, spell == kInferno ? 2 : 1, spell != kFrostRing);
            if (!area) return H3_REFUSED;
            hexes = *area;
        }
        for (size_t i = hexes.size(); i-- > 0;) {
            const int32_t h = hexes[i];
            if (h < 0 || h >= kHexCount) continue;
            const StackRef t = combat::CellStack(b, h);
            if (t.Bad()) return H3_REFUSED;
            if (!t.Null() && !stackfield::AreaEffectTarget(b.At(t))) hexes.erase(hexes.begin() + std::ptrdiff_t(i));
        }
        UpdateMouseGrid(s, b, hex, hexes, true);
        changed = true;
    }
    combat::ClearEffects(b);
    if (changed) DrawFrame(s, b, true, true, false, 0, true, false);
    return true;
}

}  // namespace h3::ui
