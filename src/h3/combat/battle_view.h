#pragma once
// What a visible battle shows. The logic (h3/combat) calls these where the original draws, plays a sound or waits in
// a battle that is not a quick combat (combatManager::isQuickCombat false): Battle::view is set and the field is not
// hidden. The combat screen implements them (h3/ui/combat/combat_view.h); a hidden battle has no view and the logic
// takes its quick-combat paths. The calls are the original's, in its order: army::setupAnimation / playAnimation,
// combatManager::drawFrame, the stacks' samples, the waits; the sequences that only draw (the attack and wince frames
// of powEffect, a missile's flight, a flight across the field, the drawbridge) are one call each.
#include <array>
#include <cstdarg>
#include <functional>
#include <optional>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "h3/combat/combat_ids.h"

namespace h3 {
class Random;
}

namespace h3::combat {

struct StackRef;
struct CombatSearch;
struct BoltArgs;

// army::TSampleID: the stack's sounds (army +0x174..).
enum StackSample : int32_t {
    kSampleWalk = 0,
    kSampleAttack = 1,
    kSampleWince = 2,
    kSampleShoot = 3,
    kSampleDie = 4,
    kSampleDefend = 5,
    kSamplePreWalk = 6,
    kSamplePostWalk = 7,
};

// The creatures' animation sequences (cs_*).
enum StackSequence : int32_t {
    kSeqWalk = 0,
    kSeqFidget = 1,
    kSeqWait = 2,
    kSeqWince = 3,
    kSeqDefend = 4,
    kSeqDeath = 5,
    kSeqTurnLeftA = 7,
    kSeqTurnRightA = 8,
    kSeqTurnLeftB = 9,
    kSeqTurnRightB = 10,
    kSeqAttackUp = 11,
    kSeqAttack = 12,
    kSeqAttackDown = 13,
    kSeqShootUp = 14,
    kSeqShoot = 15,
    kSeqShootDown = 16,
    kSeqSpecialUp = 17,
    kSeqSpecial = 18,
    kSeqSpecialDown = 19,
    kSeqStartMoving = 20,
    kSeqStopMoving = 21,
};

class BattleView {
public:
    virtual ~BattleView() = default;
    // The diff tests' view: a visible branch not ported yet refuses (the logic returns its refusal) instead of running
    // as in a hidden battle without its drawing (the game's view).
    bool strict = false;
    // army::setupAnimation: the battlefield without the stack saved for the frames that follow.
    virtual bool SetupAnimation(StackRef r) = 0;
    // army::playAnimation(sequence, frames, start); frames -1: to the sequence's end.
    virtual bool PlayAnimation(StackRef r, int32_t sequence, int32_t frames, int32_t start) = 0;
    // m_stdIcon->GetNumFrames(sequence) and IsValidSeq (the stack's sprite; none: 0 / false).
    virtual int32_t SequenceFrames(StackRef r, int32_t sequence) = 0;
    virtual bool ValidSequence(StackRef r, int32_t sequence) = 0;
    // combatManager::drawFrame(update, limitCreatureEffect, limitDraw, delay, refreshBackground, doDelayTil).
    virtual void DrawFrame(bool update, bool limitCreatureEffect, bool limitDraw, int32_t delay, bool refresh,
                           bool delayTil) = 0;
    // combatManager::m_extent = s_nullLimits.
    virtual void NullExtent() = 0;
    // army::walk's step: g_walkingYMod = 0 (the walking globals g_walkingFrom.. are written but never read).
    virtual void StepStart() = 0;
    // army::playSample / stopSample / waitSample (nothing without the sample); HasSample: m_armySample[id] set.
    virtual void PlaySample(StackRef r, int32_t sample) = 0;
    virtual void StopSample(StackRef r, int32_t sample) = 0;
    virtual void WaitSample(StackRef r, int32_t sample) = 0;
    virtual bool HasSample(StackRef r, int32_t sample) = 0;
    // GameTime::delay(ms), GameTime::get.
    virtual void Delay(int32_t ms) = 0;
    virtual uint32_t Time() = 0;
    // combatManager::computeMaxExtent: the extent of the marked creatures.
    virtual void ComputeMaxExtent() = 0;
    // s_combatSpeedMod[g_config.m_combatSpeed].
    virtual float SpeedMod() = 0;
    // The drawbridge (combatManager::lowerDoor / raiseDoor): its sample, the gate's extent (s_drawbridgeLimits), the
    // drawbridge state (*siegeKind) stepped from up (3) to down (1) or back, each frame drawn with a 100 ms delay, the
    // sample waited for.
    virtual void DoorFrames(bool lower, int32_t* siegeKind) = 0;
    // g_searchArray (the visible lowerDoor updates its moat).
    virtual CombatSearch* SearchArray() = 0;
    // army::fly's flap loop: the stack (already out of the grid, still at its cell) drawn moving from its cell's
    // reference point to dest's, flightPixelSpan pixels per walk cycle, paced by the walk cycle time.
    virtual bool FlyFrames(StackRef r, int32_t dest) = 0;

    // The combat log: TCombatWindow::combatMessage(text, keep, priority).
    virtual void Message(const std::string& text, bool keep = true, bool priority = false) = 0;
    // normalDialog(text, 1 - an OK box, -1 ...) GOG 0x4f6570 shown by the battle (castSpell's incantation without
    // effect). false: no host for it (the caller refuses).
    virtual bool NoticeDialog(const std::string& text) { return (void)text, false; }
    // combatManager::damageMessage(attacker, attackerQty, damage, defender, deaths) (a null defender: "creatures").
    virtual void DamageMessage(const std::string& attacker, int32_t attackerQty, int32_t damage, StackRef defender,
                               int32_t deaths) = 0;
    // combatManager::modifySpellDamage's printResult: the target takes damage - base more (or less) than the spell's.
    virtual void SpellDamageMessage(StackRef target, int32_t base, int32_t damage) = 0;
    // GENRLTXT.TXT's line (g_generalText).
    virtual std::string GeneralText(int32_t line) = 0;
    // combatManager::spellEffect(effect, army, delay, wince) and spellEffect(effect, hex, delay, leaveLastFrame).
    virtual bool SpellEffect(int32_t effect, StackRef target, int32_t delay, bool wince) = 0;
    virtual bool SpellEffectAtHex(int32_t effect, int32_t hex, int32_t delay, bool leaveLastFrame) = 0;
    // army::animateMissile(target): the shooting sequence and the missile's flight (an arrow, the enchanter's magic
    // arrow, a ray).
    virtual bool AnimateMissile(StackRef self, StackRef target, Random& rng) = 0;
    // army::getName(count) (count -1: the stack's count), akSpellTraits[spell].m_name, g_moatDamageMessages[town].
    virtual std::string StackName(StackRef r, int32_t count = -1) = 0;
    virtual std::string SpellName(int32_t spell) = 0;
    virtual std::string MoatName(int32_t town) = 0;
    // Sounds (the host's): loadPlaySample (a handle for waitEndSample), launchSample, akSpellTraits[spell].m_sample.
    virtual int32_t PlaySound(const std::string& name) = 0;
    virtual void WaitSound(int32_t sound) = 0;
    virtual void LaunchSound(const std::string& name) = 0;
    virtual void StopAllSamples() {}  // soundManager::stopAllSamples(0) (HD.TE's, see StopSoundsBefore)
    // A sample resource played by memorySample: ResourceManager::GetSample(name) once (OpenSoundResource), then per
    // use g_soundManager->memorySample(resource) (PlayResourceSound, a handle) and waitSample(handle, -1)
    // (WaitResourceSound); ResourceManager::Dispose(resource) after (CloseSoundResource). Land Mine's and Quicksand's
    // placements (castSpell GOG 0x5a0140's arms). The defaults fall back on loadPlaySample.
    virtual void OpenSoundResource(const std::string& name) { (void)name; }
    virtual int32_t PlayResourceSound(const std::string& name) { return PlaySound(name); }
    virtual void WaitResourceSound(int32_t sound) { WaitSound(sound); }
    virtual void CloseSoundResource(const std::string& name) { (void)name; }
    // The name a null sample pointer passes (akSpellTraits[spell].m_sample 0: Land Mine's, Quicksand's): launchSample
    // returns at once on it; the host records it as a null name.
    static const std::string& NullSoundName() {
        static const std::string kNull(1, '\0');
        return kNull;
    }
    virtual std::string SpellSound(int32_t spell) = 0;

    // combatManager::powEffect(effect, resetLimitCreature): the frames before the post-pow spells and the deaths (the
    // attack, shooting, wince, defend and death sequences of the stacks hit or attacking, the effect over the marked
    // ones), then PowSettle: every sequence run to its end (the dead stay on their last death frame) and the limit
    // reset.
    virtual bool PowFrames(int32_t effect, bool resetLimit) = 0;
    virtual bool PowSettle(bool resetLimit) = 0;
    // combatManager::resurrect's visible part: the "rise" message for the raised count and the resurrection's effect
    // over the stack (its death sequence played backwards).
    virtual bool ResurrectFrames(StackRef r, int32_t raised) = 0;

    // combatManager::open's visible steps: before the battle is set up, the start sample (battle%02d.wav) and the
    // fade out; after the luck and morale, the combat window (in the placement bar while placing), the first frame,
    // the fade in and the music (combat%02d); the placement help for a local human placing (its player's flag).
    // combatManager::updateGrid(postGridIsClean, setupGrid): the shaded cells of the acting stack (its search).
    virtual bool UpdateGrid(bool postGridIsClean, bool setupGrid) { return (void)postGridIsClean, (void)setupGrid, true; }
    // getControl's visible part before checkChangeSelector: the input flushed (no auto combat), the pointer; after the
    // net control: the window's control buttons for the acting side.
    virtual void ControlStart() {}
    virtual void ControlButtons() {}
    // resetMouse: for a human side with the control, the log's passing lines cleared and a mouse move forced, else the
    // pointer reset.
    virtual void MouseReset(bool humanSide) { (void)humanSide; }
    // combatManager::open's inputManager::flush after resetCycleTimers.
    virtual void InputFlush() {}
    // processNextAction's visible start: the log's passing lines cleared, the info panels hidden, the pointer (with an
    // action), the mouse grid shading off, the grid shade cleared, updateGrid(0, 0) and a frame when it changed.
    // false: refused.
    virtual bool ActionStart(bool hasAction) { return (void)hasAction, true; }
    // castSpell's visible parts (spells.cpp): the hero's cast frames before the spell, with the cast point
    // (HeroCastStart) and after it (HeroCastEnd); showMassSpell's frames over the marked stacks (m_effected,
    // Battle::massSpellTarget), wincing or dying when asked; Stone's (grey) and Bloodlust's (red) tints; Armageddon's
    // frames; a spell's missile (SpellMissileKind) from the cast point to the target; the fizzles of Teleport (the
    // whole battlefield) and Remove Obstacle (the obstacle's extent). The defaults draw nothing.
    virtual bool HeroCastStart(int32_t side, int32_t& castX, int32_t& castY) {
        return (void)side, castX = castY = 0, true;
    }
    virtual bool HeroCastEnd(int32_t side) { return (void)side, true; }
    virtual bool MassSpellFrames(int32_t effect, bool wince) { return (void)effect, (void)wince, true; }
    virtual bool TintFrames(const std::vector<StackRef>& targets, bool red) { return (void)targets, (void)red, true; }
    virtual bool ArmageddonFrames(int32_t effect) { return (void)effect, true; }
    // combatManager::earthquake's visible parts: the shake (the pointer hidden, the battlefield redrawn shifted 45
    // times, a frame), the blasts over the walls hit (damage(i) of each such wall at the blast's impact frame), the
    // pointer shown again.
    virtual bool EarthquakeShake() { return true; }
    virtual bool EarthquakeBlast(const std::array<int32_t, 8>& /*counts*/, const std::function<void(int32_t)>& damage) {
        for (int32_t i = 0; i < 8; ++i) damage(i);
        return true;
    }
    virtual void ShowPointer() {}
    // mouseManager::hidePointer GOG 0x50d540 (Chain Lightning hides the pointer while its bolts run).
    virtual void HidePointer() {}
    // castSpell's widgetSetStatus(0x7d8, 0x4008) on the combat window: a human hero's spell button dimmed after the
    // cast (unless m_debugNoSpellLimit).
    virtual void SpellButtonDimmed() {}
    // army::attackWall(wall, levelsDestroyed)'s visible path: the shooter's attack cycle, the stone's arc, the rock or
    // the explosion over the wall section's impact point; damage() (damageWall) on the explosion's frame 5 when levels
    // is not 0 (a miss damages nothing).
    virtual bool WallShot(const StackRef& self, int32_t wall, int32_t levels, const std::function<void()>& damage) {
        (void)self, (void)wall;
        if (levels != 0) damage();
        return true;
    }
    // army::castSpell GOG 0x448260's visible frames (after the battlefield is saved and the caster turned): the caster
    // marked and its extent computed, its special sequence by the angle of (dx, dy) - the target cell's reference point
    // less the caster's middle, taken before the turn - (the attack one when the DEF lacks it), the shoot sample, the
    // frames at attackStartCycleTime / frames each; the last frame left showing.
    virtual bool CreatureCastFrames(const StackRef& self, int32_t dx, int32_t dy) {
        return (void)self, (void)dx, (void)dy, true;
    }
    // combatManager::keepAttack GOG 0x465ad0's visible parts. TowerShotStart, before the damage: the archer of the
    // tower (towers[archer]) turned to the target's middle, the shot sample ("%sshot.82m" of the archer's creature; its
    // handle in sample), its attack frames over the turret (its archer effect marked) and the arrow's flight
    // (shootMissile). TowerShotEnd, after powEffect: the archer's sequence run to its last frame.
    virtual bool TowerShotStart(int32_t archer, const StackRef& target, int32_t& sample) {
        return (void)archer, (void)target, (void)sample, true;
    }
    virtual bool TowerShotEnd(int32_t archer) { return (void)archer, true; }
    // army::rangeAttack's clouds (the Magog's fireball, the Lich's death cloud): the effect's frames over the target's
    // middle, each on a drawn frame paced by delay, then a frame without it.
    virtual bool CloudFrames(int32_t effect, const StackRef& target, int32_t delay) {
        return (void)effect, (void)target, (void)delay, true;
    }
    // combatManager::doBolt: the bolt drawn on the screen (its wander and forks roll the game's RNG).
    virtual bool Bolt(const BoltArgs& a, Random& rng) { return (void)a, (void)rng, true; }
    virtual bool SpellMissile(int32_t kind, int32_t x, int32_t y, const StackRef& target) {
        return (void)kind, (void)x, (void)y, (void)target, true;
    }
    virtual void SaveFizzle(int32_t x, int32_t y, int32_t w, int32_t h) { (void)x, (void)y, (void)w, (void)h; }
    virtual void FizzleForward(int32_t x, int32_t y, int32_t w, int32_t h, int32_t effect) {
        (void)x, (void)y, (void)w, (void)h, (void)effect;
    }
    virtual void ObstacleFizzleStart(int32_t hex) { (void)hex; }
    // A spell's obstacle added at the end of Battle::obstacles (its sprite: ResourceManager::GetSprite).
    virtual void ObstacleAdded(size_t index) { (void)index; }
    virtual void ObstacleFizzleEnd(int32_t effect) { (void)effect; }
    // getArmyName(type, count): the creature's name, singular for 1.
    virtual std::string TypeName(int32_t type, int32_t count) { return (void)type, (void)count, std::string(); }
    // combatManager::makeCreaturesVanish's visible part: before the cells are cleared, the vanishing stacks (the dead
    // marks, Battle::vanish) marked and their extent computed; after, that area saved as the fizzle's source, a frame
    // without them limited to it and the fizzle (speed * 150 ms).
    virtual void VanishStart() {}
    // combatManager::addArmy's visible parts: army::loadResources of the new stack (fizzle false), then, fizzled in,
    // the stack marked, its extent saved as the fizzle's source, a frame and the fizzle (75 ms).
    virtual bool StackAdded(const StackRef& r, bool fizzle) { return (void)r, (void)fizzle, true; }
    virtual void VanishEnd() {}
    // akArtifactTraits[artifact].m_name.
    virtual std::string ArtifactName(int32_t artifact) { return (void)artifact, std::string(); }
    virtual void BattleOpening(int32_t sample) { (void)sample; }
    virtual void BattleOpened(int32_t music) { (void)music; }
    virtual void PlacementHelp(int32_t player) { (void)player; }
    // resetRound's end of a computer side's placement: TCombatWindow::endPlacementPhase GOG 0x4731f0 (the control
    // bar instead of the placement bar, the window drawn, the screen updated).
    virtual void PlacementEnded() {}
};

// combatManager::doBolt's arguments (the ray of a shooter, Chain Lightning's strikes).
struct BoltArgs {
    bool handleResets = false;  // the pointer hidden around it, the acting stack's attack run out after it
    int32_t sourceX = 0, sourceY = 0, destX = 0, destY = 0;
    int32_t splitFrequency = 0, maxSplitLength = 0, startThickness = 0, endThickness = 0, color = 0;
    int32_t distortMin = 0, distortMax = 0, segmentLength = 1, distortAlways = 0, delay = 0;
};
// The bolts' colours (combatManager::EBoltColor); another value is a raw 16-bit pixel.
constexpr int32_t kBoltGreen = 0x12e, kBoltWhite = 0x130, kBoltChainLightning = 0x131;

// The spells' missiles (castSpell): Magic Arrow (animateMagicArrow), Ice Bolt, Disrupting Ray.
enum SpellMissileKind : int32_t { kMissileMagicArrow = 0, kMissileIceBolt = 1, kMissileDisruptingRay = 2 };

// Spell effects (TSpellEffectID) the logic names.
constexpr int32_t kEffectGoodMorale = Raw(MagicAnimation::Mirth), kEffectBadMorale = Raw(MagicAnimation::Sorrow);
constexpr int32_t kEffectFireShield = Raw(MagicAnimation::FireShield), kEffectFortune = Raw(MagicAnimation::Fortune),
                  kEffectLightningDust = Raw(MagicAnimation::LightningDust),
                  kEffectLandMineExplosion = Raw(MagicAnimation::LandMineExplosion),
                  kEffectDeathBlow = Raw(MagicAnimation::DeathBlow);

// sprintf over one of the game's format strings (the original's g_text-sized buffer).
inline std::string FormatGameText(const char* format, ...) {
    char buffer[768];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    return buffer;
}

// sprintf(format, record->field) where the record pointer is null: the original passes the field's offset as the
// address (m_heroes[side]->m_name of no hero: 0x23). The format decides what that does: no conversion prints the text
// alone, one int-sized numeric conversion prints the address as a number; a string conversion (%s) reads the
// address and faults, as do %n and the conversions that read more than the one argument: nullopt there.
inline std::optional<std::string> FormatNullRecordField(const char* format, uint32_t address) {
    int conversions = 0;
    bool numeric = true;
    for (const char* p = format; *p; ++p) {
        if (*p != '%') continue;
        ++p;
        if (*p == '%') continue;
        while (*p && std::strchr("-+ #0", *p)) ++p;
        if (*p == '*') return std::nullopt;  // the width read from the arguments
        while (*p >= '0' && *p <= '9') ++p;
        if (*p == '.') {
            ++p;
            if (*p == '*') return std::nullopt;
            while (*p >= '0' && *p <= '9') ++p;
        }
        while (*p && std::strchr("hlwLI", *p)) {
            if (*p == 'L' || (*p == 'l' && p[1] == 'l') || (*p == 'I' && p[1] == '6')) return std::nullopt;  // 8 bytes
            ++p;
        }
        if (!*p) break;
        ++conversions;
        if (!std::strchr("cCdiouxXp", *p)) numeric = false;
    }
    if (conversions > 1 || !numeric) return std::nullopt;
    return FormatGameText(format, address);
}

// sprintf(format, record->field, s1, s2) where the record pointer is null: the first conversion gets the field's offset
// as the address (as FormatNullRecordField), the next ones the strings. A first conversion that reads a string or more
// than the one argument faults in the original: nullopt; so does a later one that is not a string (ours does not
// model what the original prints for a string pointer read as a number) or one past the strings given.
inline std::optional<std::string> FormatNullRecordFirst(const char* format, uint32_t address, const char* s1,
                                                        const char* s2 = nullptr) {
    int conversions = 0;
    const int strings = s2 ? 2 : 1;
    for (const char* p = format; *p; ++p) {
        if (*p != '%') continue;
        ++p;
        if (*p == '%') continue;
        while (*p && std::strchr("-+ #0", *p)) ++p;
        if (*p == '*') return std::nullopt;
        while (*p >= '0' && *p <= '9') ++p;
        if (*p == '.') {
            ++p;
            if (*p == '*') return std::nullopt;
            while (*p >= '0' && *p <= '9') ++p;
        }
        while (*p && std::strchr("hlwLI", *p)) {
            if (*p == 'L' || (*p == 'l' && p[1] == 'l') || (*p == 'I' && p[1] == '6')) return std::nullopt;
            ++p;
        }
        if (!*p) break;
        if (conversions == 0 ? !std::strchr("cCdiouxXp", *p) : (*p != 's' || conversions > strings)) return std::nullopt;
        ++conversions;
    }
    return FormatGameText(format, address, s1, s2 ? s2 : "");
}

// The logic runs: a hidden battle, or a visible one with its view (the parts whose drawing is not ported yet run as in
// a hidden battle).
template <class B>
inline bool Runs(const B& b) {
    return b.field.hidden || b.view != nullptr;
}

// The battle shows its moves (a view and not hidden).
template <class B>
inline bool Shown(const B& b) {
    return b.view != nullptr && !b.field.hidden;
}

}  // namespace h3::combat
