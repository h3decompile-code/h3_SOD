// The rays (homm3-decomp spells.cpp; GOG addresses): combatManager::doBolt 0x5a5c20 with addBolt 0x5a5a90, drawBolt
// 0x5a5440 and resetBoltAngle 0x5a5260 - a bolt walked pixel by pixel towards its target, its angle wandering by the
// game's RNG, forking now and then, drawn straight into the screen in a span of colours. The original computes on the
// x87 (sin, cos and atan2 by fsin, fcos and fpatan at the process's 53-bit precision, floats stored between the
// steps); the port does the same so the pixels and the RNG's rolls match. Tested by Diff_CombatSequence_Spell (Chain
// Lightning) and Diff_CombatSequence_Attack (the shooters' rays).
#include <cmath>
#include "h3/core/refusal.h"
#include <cstdlib>
#include <vector>

#include "h3/combat/battle.h"
#include "h3/combat/battle_view.h"
#include "h3/mod/hdplus.h"
#include "h3/ui/combat/combat_screen.h"
#include "h3/ui/sprite.h"

namespace h3::ui {

using combat::Battle;
using combat::BattleStack;

namespace {

// The bolts' colours (combatManager::EBoltColor); any other value is a raw 16-bit pixel.
constexpr int32_t kBoltSpectrum = 0x12c, kBoltGreen = 0x12e, kBoltSpectrumReversed = 0x12f, kBoltWhite = 0x130,
                  kBoltChainLightning = 0x131;
// g_boltGreenSpanColors GOG 0x68833c, g_boltWhiteSpanColors 0x68834c, g_boltSpectrumColors 0x68835c.
const uint8_t kGreenSpan[5][3] = {
    {0x98, 0xbc, 0x18}, {0x7c, 0xd8, 0x7c}, {0x24, 0xb4, 0x24}, {0x0c, 0x84, 0x0c}, {0x00, 0x60, 0x00}};
const uint8_t kWhiteSpan[5][3] = {
    {0xc0, 0xc0, 0xc0}, {0xd0, 0xd0, 0xd0}, {0xe0, 0xe0, 0xe0}, {0xf0, 0xf0, 0xf0}, {0xff, 0xff, 0xff}};
const uint8_t kSpectrum[15][3] = {
    {0xb4, 0x24, 0x24}, {0xbc, 0x38, 0x38}, {0xe0, 0x84, 0x2c}, {0xec, 0xb8, 0x60}, {0xf4, 0xd0, 0x7c},
    {0xf0, 0xdc, 0x6c}, {0xe8, 0xcc, 0x34}, {0xe0, 0xc4, 0x00}, {0xa4, 0xd0, 0x00}, {0x68, 0xb0, 0x5c},
    {0x70, 0xb0, 0xbc}, {0x40, 0x4c, 0xb4}, {0x20, 0x30, 0x98}, {0x70, 0x44, 0x94}, {0x5c, 0x30, 0x80}};

// SBolt (0x6c).
struct Bolt {
    int32_t sourceX = 0, sourceY = 0, destX = 0, destY = 0;
    int32_t splitFrequency = 0, thickness = 0, color = 0;
    int32_t segmentLength = 0;
    float x = 0, y = 0;
    int32_t pixelX = 0, pixelY = 0;
    int32_t shallow = 0;
    float angle = 0, distortedAngle = 0;
    int32_t atDestination = 0, done = 0;
    int32_t closestDistance = 0;
    int32_t startThickness = 0, endThickness = 0;
    int32_t spanFirst = 0, spanLast = 0;
    int32_t angleDistortMin = 0, angleDistortMax = 0;
    int32_t totalLength = 0;
    float progress = 0;
    int32_t startX = 0, startY = 0;
    int32_t distortAlways = 0;
};

// The x87's fsin, fcos and fpatan (the original's CRT sin, cos and atan2 on doubles). x64 has no inline asm and no
// x87 code: there the CRT's functions stand in (the low bits may differ; the x64 build is not diff-tested,
// re/notes/x64-blockers.md).
#if defined(_M_IX86)
double X87Sin(double v) {
    double r;
    __asm {
        fld v
        fsin
        fstp r
    }
    return r;
}
double X87Cos(double v) {
    double r;
    __asm {
        fld v
        fcos
        fstp r
    }
    return r;
}
double X87Atan2(double y, double x) {
    double r;
    __asm {
        fld y
        fld x
        fpatan
        fstp r
    }
    return r;
}
#else
double X87Sin(double v) { return std::sin(v); }
double X87Cos(double v) { return std::cos(v); }
double X87Atan2(double y, double x) { return std::atan2(y, x); }
#endif

// rgBto16 (wingraph.h): a colour component scaled into its mask of the screen's pixel format.
uint16_t Rgb16(int r, int g, int b) {
    const ChannelMasks m = Bitmap16::masks;
    uint32_t c = (uint32_t(r) * m.r / 255) & m.r;
    c |= (uint32_t(g) * m.g / 255) & m.g;
    c |= (uint32_t(b) * m.b / 255) & m.b;
    return uint16_t(c);
}

}  // namespace

float DistortedBoltAngle(float angle, float progress, int32_t distortMin, int32_t distortMax) {
    // GOG 0x5a537c..0x5a53bc: the average distortion (min + max) / 200 as an int, then a float; the wobble
    // (2.5 - progress) / 2.0 * avg stored as a float (FSTP dword [ebp+8]) before the angle is added (DI-Q8-4).
    const float distortAvg = float((distortMin + distortMax) / 200);
    const float wobble = float((2.5 - double(progress)) / 2.0 * double(distortAvg));
    return float(double(angle) + double(wobble));
}

namespace {

bool InArea(int32_t x, int32_t y) { return x >= 0 && x < 800 && y >= 0 && y < 556; }

struct Bolts {
    CombatScreen& s;
    Battle& b;
    Random& rng;

    // combatManager::resetBoltAngle GOG 0x5a5260: the progress and thickness along the way, the angle to the target and
    // its distortion (a random wander while further than one and a half segments).
    void ResetAngle(Bolt& t) {
        if (t.done) return;
        const int32_t dx = std::abs(t.destX - t.pixelX), dy = std::abs(t.destY - t.pixelY);
        const int32_t remaining = int32_t(std::sqrt(double(dx * dx + dy * dy)));
        if (remaining > t.totalLength)
            t.progress = 0;
        else
            t.progress = float(double(float(t.totalLength - remaining)) / double(float(t.totalLength)));
        if (t.startThickness != t.endThickness) {
            int32_t span = t.endThickness - t.startThickness;
            if (span > 0)
                ++span;
            else
                --span;
            int32_t thickness = combat::Ftol(double(float(span)) * double(t.progress)) + t.startThickness;
            if (thickness < 1) thickness = 1;
            t.thickness = thickness;
        }
        t.spanFirst = -(t.thickness >> 1);
        t.spanLast = t.spanFirst + t.thickness - 1;
        const float angle = float(X87Atan2(double(t.destX - t.pixelX), double(t.destY - t.pixelY)));
        t.angle = angle;
        // The CRT atan2 GOG 0x61a0f0 computes under control word 0x27f (53-bit precision), so its ST0 result stored as
        // a float equals the double rounded to float.
        t.distortedAngle = DistortedBoltAngle(angle, t.progress, t.angleDistortMin, t.angleDistortMax);
        if (t.angleDistortMin == 0 && t.angleDistortMax == 0) return;
        if (double(remaining) > double(t.segmentLength) * 1.5 || t.distortAlways) {
            float scaled;
            if (t.angleDistortMin == t.angleDistortMax)
                scaled = float(double(float(t.angleDistortMin)) / 100.0);
            else
                scaled = float(double(float(mod::ShownStream(rng).Range(t.angleDistortMin, t.angleDistortMax))) / 100.0);
            const float step = float((2.0 - double(t.progress)) / 1.5 * double(scaled));
            t.angle = float(double(step) + double(t.angle));
        }
    }

    // combatManager::drawBolt GOG 0x5a5440: drawLength steps along the angle, each new pixel drawn with the span across
    // the bolt (its colours by the distance from the edge); close to the target the bolt is done, and it arrives when
    // it stops getting closer.
    void Draw(Bolt& t, int32_t drawLength) {
        int32_t lastX = combat::Ftol(double(t.x)), lastY = combat::Ftol(double(t.y));
        const int32_t spanFirst = t.spanFirst, spanLast = t.spanLast;
        mod::ShownStream(rng).Range(7, 12);  // useThicknessStopOffset: rolled, never used
        Bitmap16& screen = s.ui->Screen();
        for (int32_t i = 0; i < drawLength; ++i) {
            t.x = float(X87Sin(double(t.angle)) + double(t.x));
            t.y = float(X87Cos(double(t.angle)) + double(t.y));
            t.pixelX = combat::Ftol(double(t.x));
            t.pixelY = combat::Ftol(double(t.y));
            if (t.pixelX < 0) t.pixelX = 0, t.x = 0;
            if (t.pixelX > 799) t.pixelX = 799, t.x = 799;
            if (t.pixelY < 0) t.pixelY = 0, t.y = 0;
            if (t.pixelY > 555) t.pixelY = 555, t.y = 555;
            int32_t x = t.pixelX, y = t.pixelY;
            if (t.pixelX == lastX && t.pixelY == lastY) continue;
            lastX = t.pixelX;
            lastY = t.pixelY;
            for (int32_t k = spanFirst; k <= spanLast; ++k) {
                if (t.shallow)
                    y = t.pixelY + k;
                else
                    x = t.pixelX + k;
                if (!InArea(x, y)) continue;
                const int32_t fromEdge = k < 0 ? k - spanFirst : spanLast - k;
                uint16_t color;
                switch (t.color) {
                case kBoltWhite: color = Rgb16(kWhiteSpan[fromEdge][0], kWhiteSpan[fromEdge][1], kWhiteSpan[fromEdge][2]); break;
                case kBoltGreen: color = Rgb16(kGreenSpan[fromEdge][0], kGreenSpan[fromEdge][1], kGreenSpan[fromEdge][2]); break;
                case kBoltSpectrum: {
                    const uint8_t* c = kSpectrum[k - spanFirst];
                    color = Rgb16(c[0], c[1], c[2]);
                    break;
                }
                case kBoltSpectrumReversed: {
                    const uint8_t* c = kSpectrum[14 - (k - spanFirst)];
                    color = Rgb16(c[0], c[1], c[2]);
                    break;
                }
                case kBoltChainLightning:
                    color = fromEdge == 0   ? Rgb16(255, 255, 255)
                            : fromEdge == 1 ? Rgb16(240, 240, 255)
                            : fromEdge == 2 ? Rgb16(224, 224, 255)
                            : fromEdge == 3 ? Rgb16(216, 216, 255)
                            : fromEdge == 4 ? Rgb16(200, 200, 255)
                                            : Rgb16(192, 192, 255);
                    break;
                default: color = uint16_t(t.color); break;
                }
                screen.SetPixel(x, y, color);
            }
            const int32_t remaining = std::abs(t.destY - t.pixelY) + std::abs(t.destX - t.pixelX);
            if (t.done) {
                if (remaining > t.closestDistance + 1 || remaining <= 2) {
                    t.atDestination = 1;
                    return;
                }
                if (remaining < t.closestDistance) t.closestDistance = remaining;
            } else if (remaining < 15) {
                t.done = 1;
                t.closestDistance = remaining;
            }
        }
    }

    // combatManager::addBolt GOG 0x5a5a90: the ends clamped to the battlefield, the pen at the source, the run's
    // direction (the spectrum's flashes by where they start), the length, the first angle.
    void Add(Bolt& t, int32_t sx, int32_t sy, int32_t dx, int32_t dy, int32_t splitFrequency, int32_t startThickness,
             int32_t endThickness, int32_t color, int32_t distortMin, int32_t distortMax, int32_t segmentLength,
             int32_t distortAlways) {
        sx = sx < 0 ? 0 : sx > 799 ? 799 : sx;
        sy = sy < 0 ? 0 : sy > 555 ? 555 : sy;
        dx = dx < 0 ? 0 : dx > 799 ? 799 : dx;
        dy = dy < 0 ? 0 : dy > 555 ? 555 : dy;
        t.sourceX = sx;
        t.sourceY = sy;
        t.destX = dx;
        t.destY = dy;
        t.splitFrequency = splitFrequency;
        t.thickness = startThickness;
        t.startThickness = startThickness;
        t.endThickness = endThickness;
        t.color = color;
        t.angleDistortMin = distortMin;
        t.angleDistortMax = distortMax;
        t.segmentLength = segmentLength;
        t.x = float(sx);
        t.y = float(sy);
        t.pixelX = sx;
        t.pixelY = sy;
        t.startX = sx;
        t.startY = sy;
        t.atDestination = 0;
        t.done = 0;
        t.progress = 0;
        t.distortAlways = distortAlways;
        if (color == kBoltSpectrum || color == kBoltSpectrumReversed)
            t.shallow = sx > 0 && sx < 799 ? 0 : 1;
        else
            t.shallow = std::abs(dx - sx) > std::abs(dy - sy);
        const int32_t ax = std::abs(dx - sx), ay = std::abs(dy - sy);
        t.totalLength = int32_t(std::sqrt(double(ax * ax + ay * ay)));
        ResetAngle(t);
    }
};

uint32_t NextFrameTime(Ui& ui, uint32_t thisFrame, int32_t interval) {
    int32_t lag = int32_t(ui.Time() - thisFrame);
    if (interval > lag) lag = interval;
    return thisFrame + uint32_t(lag);
}

}  // namespace

// combatManager::doBolt GOG 0x5a5c20 (visible battles only): the bolt and its forks drawn a segment at a time, each
// pass paced by the delay (times the combat speed) and shown over the area it touched, until every fork arrived. With
// handleResets the pointer is hidden around it and afterwards a frame is drawn and the acting stack's attack sequence
// run out to its last frame. Inlined here: isQuickCombat 0x46a4a0 (the hidden field), GameTime::get 0x4f82e0 and
// delayTil 0x4f82f0 (Ui), nextFrameTime, updateCombatArea with heroWindowManager::updateScreen 0x602bd0 (scrollTo of
// the fixed screen never scrolls), mouseManager::hidePointer / showPointer (the host's).
bool DoBolt(CombatScreen& s, Battle& b, Random& rng, bool handleResets, int32_t sourceX, int32_t sourceY,
            int32_t destX, int32_t destY, int32_t splitFrequency, int32_t maxSplitLength, int32_t startThickness,
            int32_t endThickness, int32_t color, int32_t distortMin, int32_t distortMax, int32_t segmentLength,
            int32_t distortAlways, int32_t delay) {
    if (b.field.hidden) return true;
    Ui& ui = *s.ui;
    if (segmentLength == 0) {  // an integer division by zero
        ::h3::refusal::Note("ui/combat/combat_bolts.cpp", __LINE__);
        if (!s.refused++) s.refusedAt = __LINE__, s.refusedFile = "combat_bolts.cpp";
        return false;
    }
    if (handleResets) ui.host->HidePointer();
    const int32_t drawsPerSegment = (segmentLength - 1) / segmentLength + 1;
    const int32_t splitChanceTimes100 = splitFrequency * 100 / segmentLength;
    if (sourceX > destX) {
        distortMin = -distortMin;
        distortMax = -distortMax;
    }
    if (distortMin > distortMax) std::swap(distortMin, distortMax);
    std::vector<Bolt> bolts(25);
    const int32_t halfThickness = (startThickness > endThickness ? startThickness : endThickness) >> 1;
    Bolts w{s, b, rng};
    w.Add(bolts[0], sourceX, sourceY, destX, destY, splitFrequency, startThickness, endThickness, color, distortMin,
          distortMax, segmentLength, distortAlways);
    const float mod = CombatSpeedFactor(s).value_or(1.0f);
    delay = combat::Ftol(double(float(delay)) * double(mod));
    uint32_t delayTil = ui.Time() + uint32_t(delay);
    int32_t maxBolt = 1;
    bool complete = false;
    do {
        for (int32_t j = 0; j < drawsPerSegment; ++j) {
            complete = true;
            int32_t tlY = 9999, tlX = 9999, brY = -1, brX = -1;
            for (int32_t i = 0; i < maxBolt; ++i) {
                Bolt& t = bolts[size_t(i)];
                if (t.atDestination) continue;
                brX = std::max(brX, t.pixelX), tlX = std::min(tlX, t.pixelX);
                brY = std::max(brY, t.pixelY), tlY = std::min(tlY, t.pixelY);
                w.Draw(t, segmentLength);
                brX = std::max(brX, t.pixelX), tlX = std::min(tlX, t.pixelX);
                brY = std::max(brY, t.pixelY), tlY = std::min(tlY, t.pixelY);
            }
            tlX -= halfThickness;
            brX += halfThickness;
            brY += halfThickness;
            tlY -= halfThickness;
            if (tlX < 0) tlX = 0;
            if (tlY < 0) tlY = 0;
            if (brX > 799) brX = 799;
            if (brY > 555) brY = 555;
            ui.DelayTil(delayTil);
            delayTil = NextFrameTime(ui, delayTil, delay);
            UpdateCombatArea(s, b, CombatLimits{tlX, tlY, brX, brY});
            for (int32_t i = 0; i < maxBolt; ++i)
                if (!bolts[size_t(i)].atDestination) complete = false;
            if (complete) break;
            if (splitFrequency) {
                const int32_t count = maxBolt;
                for (int32_t i = 0; i < count; ++i) {
                    Bolt& t = bolts[size_t(i)];
                    if (t.atDestination) continue;
                    const int32_t absDist = std::abs(t.destX - t.pixelX) + std::abs(t.destY - t.pixelY);
                    if (!(maxBolt < 25 && absDist > segmentLength * 2 && mod::ShownStream(rng).Range(0, splitChanceTimes100) < 100))
                        continue;
                    if (t.startX != 0 &&
                        !(double(std::abs(t.startY - t.pixelY) + std::abs(t.startX - t.pixelX)) >=
                          double(splitFrequency) * 0.75))
                        continue;
                    t.startX = t.pixelX;
                    t.startY = t.pixelY;
                    float offset = float(double(float(mod::ShownStream(rng).Range(50, 80))) / 100.0);
                    if (mod::ShownStream(rng).Range(0, 1)) offset = -offset;
                    float angle = t.distortedAngle;
                    angle = float(double(angle) + double(offset));
                    int32_t drawLength = mod::ShownStream(rng).Range(maxSplitLength >> 1, maxSplitLength);
                    if (drawLength > (absDist >> 1)) drawLength = absDist >> 1;
                    const int32_t splitX = combat::Ftol(X87Sin(double(angle)) * double(drawLength) + double(t.pixelX));
                    const int32_t splitY = combat::Ftol(X87Cos(double(angle)) * double(drawLength) + double(t.pixelY));
                    int32_t splitThickness = t.thickness;
                    if (t.endThickness < t.startThickness) --splitThickness;
                    w.Add(bolts[size_t(maxBolt)], t.pixelX, t.pixelY, splitX, splitY, splitFrequency, splitThickness, 1,
                          color, combat::Ftol(double(distortMin) * 0.66 - 20.0),
                          combat::Ftol(double(distortMax) * 0.66 + 20.0), segmentLength, t.distortAlways);
                    ++maxBolt;
                }
            }
        }
        if (complete) break;
        for (int32_t i = 0; i < maxBolt; ++i)
            if (!bolts[size_t(i)].atDestination) w.ResetAngle(bolts[size_t(i)]);
    } while (!complete);
    if (handleResets) {
        DrawFrame(s, b, true, false, false, 0, true, false);
        const int32_t side = b.currentMonSide, slot = b.currentMonIndex;  // getCurrentArmy
        if (side < 0 || side > 1 || slot < 0 || slot >= combat::kStacksPerSide) {
            ::h3::refusal::Note("ui/combat/combat_bolts.cpp", __LINE__);
            if (!s.refused++) s.refusedAt = __LINE__, s.refusedFile = "combat_bolts.cpp";
            return false;
        }
        BattleStack& st = b.stacks[size_t(side)][size_t(slot)];
        if (stackfield::FrameInfo(st, 0x40)) {  // m_monFrameInfo.m_attackFrames
            const res::Def* icon = s.stackSprites[size_t(side)][size_t(slot)];
            if (!icon) {
                ::h3::refusal::Note("ui/combat/combat_bolts.cpp", __LINE__);
                if (!s.refused++) s.refusedAt = __LINE__, s.refusedFile = "combat_bolts.cpp";
                return false;
            }
            const int32_t frames = SpriteFrames(*icon, stackfield::FrameType(st));
            if (frames == 0) {  // an integer division by zero
                ::h3::refusal::Note("ui/combat/combat_bolts.cpp", __LINE__);
                if (!s.refused++) s.refusedAt = __LINE__, s.refusedFile = "combat_bolts.cpp";
                return false;
            }
            const int32_t frameDelay = stackfield::FrameInfo(st, 0x4c) / frames;
            while (stackfield::FrameIndex(st) < frames) {
                DrawFrame(s, b, stackfield::FrameIndex(st) != frames - 1, true, false, frameDelay, true, true);
                ++stackfield::FrameIndex(st);
            }
            stackfield::FrameIndex(st) = SpriteFrames(*icon, stackfield::FrameType(st)) - 1;
        }
        ui.host->ShowPointer(false);
    }
    return true;
}

}  // namespace h3::ui
