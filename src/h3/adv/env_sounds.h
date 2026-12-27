#pragma once
// The adventure map's environment sounds (homm3-decomp advmgr.cpp; GOG addresses): which looping sample each map
// object near the view's centre plays, at which volume, and which samples stay cached.
//  - advManager::getSoundId GOG 0x418620: a cell's looping sound;
//  - advManager::insertSound GOG 0x418c10 with the inlined checkLoadSample: a cell's sound into the four playing slots;
//  - advManager::setEnvironmentOrigin GOG 0x4183d0: the rings of cells around a point, nearest first;
//  - advManager::trimLoopingSounds GOG 0x41a1e0: the cached samples beyond a budget disposed.
// Sound is not cloned (docs/handoff.md): the decisions (which sample, which volume, which slot, when stopped, loaded or
// disposed) are the original's and diff-tested (Diff_EnvSounds); the playback goes to EnvSoundHost.
#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "h3/map/newmap.h"

namespace h3::adv {

constexpr int kEnvSoundCount = 70;      // max_environment_sounds
constexpr int kEnvSoundSlots = 4;       // ADVENTURE_ACTIVE_SOUND_COUNT
constexpr int32_t kNoEnvSound = -1;     // invalid_sound
constexpr int32_t kEnvSlotIdle = 0x7f;  // a slot's priority after setEnvironmentOrigin's reset

// The looping samples' file names (g_loopingSoundNames 0x65f794), by sound id.
extern const std::array<const char*, kEnvSoundCount> kLoopingSoundNames;
// g_soundVolumes 0x63a64c: the volume of each priority (ring distance).
extern const std::array<int32_t, 8> kEnvSoundVolumes;

// advManager +0x224..+0x35f: the slots and the sample cache.
struct EnvSounds {
    struct Slot {
        int32_t soundId = kNoEnvSound;  // +0x228 + 8·i: soundNode::m_soundId
        int32_t priority = kEnvSlotIdle;  // m_priority (open sets 0x7f)
    };
    int32_t touched = 0;                        // +0x224: m_touchedSounds, one bit per sound id (shifts mod 32)
    std::array<Slot, kEnvSoundSlots> slots{};   // +0x228
    std::array<bool, kEnvSoundCount> loaded{};  // +0x248: m_loopedSample[id] is not null
    // The sample fields insertSound writes before memorySample (memSample.memVolume / memLooping / memCindex).
    std::array<int32_t, kEnvSoundCount> volume{}, looping{}, channel{};
};

// The sound manager and the resource manager as the environment sounds use them (the sample of a sound id).
class EnvSoundHost {
public:
    virtual ~EnvSoundHost() = default;
    virtual void StopSample(int32_t id) = 0;                    // soundManager::stopSample(memHSample)
    virtual void ModifySample(int32_t id, int function, int32_t value) = 0;  // soundManager::modifySample
    virtual void MemorySample(int32_t id) = 0;                  // soundManager::memorySample (starts it)
    virtual bool LoadSample(int32_t id) = 0;                    // ResourceManager::GetSample(kLoopingSoundNames[id])
    virtual void DisposeSample(int32_t id) = 0;                 // resource::dispose
};

struct EnvSoundWorld {
    const map::NewMapGame* game = nullptr;
    int32_t mapWidth = 0, mapHeight = 0;  // g_mapWidth 0x6783c8 / g_mapHeight 0x6783cc
    int32_t playSounds = 1;               // g_soundManager->m_playSounds (+0x84)
    int32_t soundVolume = 1;              // g_config.m_soundVolume 0x698764
    int32_t highMemBuffer = 5;            // g_highMemBuffer 0x67f570
    EnvSoundHost* host = nullptr;
    const game::HeroTables* tables = nullptr;  // a first dwelling's subtype past the table (Generator1CreatureAt)
};

// advManager::getSoundId GOG 0x418620 (x, y, z): the sound of the cell of the game's map (the map's own size): shore
// for water with a ground frame (signed) below 21; a trigger's object by its type (a creature bank and a mine by kind,
// an abandoned mine, a garrison or the fourth dwellings by subtype, a first dwelling by its creature, any creature
// past the switch the swordsman's); a plain cell on cursed ground or magic plains, the volcano; else kNoEnvSound.
// A first dwelling's subtype past the table reads the exe there (tables: game::Generator1CreatureAt). nullopt: the
// cell or a mine past the tables, or a dwelling subtype past the table without the exe model.
std::optional<int32_t> GetSoundId(const map::NewMapGame& g, int32_t x, int32_t y, int32_t z,
                                  const game::HeroTables* tables = nullptr);

// advManager::eventSound GOG 0x4ab410 (eventID, extraInfo): the sample advManager::doEvent plays before a visit (then
// launchSample(name, -1, 3) when there is one): a mine by its guards (mystery.wav when its army has a creature, else
// flagmine.wav; getMine(extraInfo) reads the game's mine record), the other objects by their type (homm3-decomp
// events.cpp; the names are the exe's own string constants at 0x67776c..0x677898). nullptr: no sample for the type.
// nullopt: a mine record past the game's mines (the original reads past the vector).
std::optional<const char*> EventSoundName(const map::NewMapGame& g, int32_t eventId, uint32_t extraInfo);

// advManager::fizzleCenter GOG 0x4acbb0's sound (also inlined in eraseAndFizzle, heroLoses, the hero screen's
// dismissal, moveHero's boarding): nothing without g_completeDrawEnabled; the kill fade "killfade.82M"; the pickup
// "pickup%02d.82M" of random(1, 7); launchSample(name, -1, 3) (the host's, h3/av/game_sound.h). The fizzle's drawing
// is the screen's.
enum class FizzleSound { kKillFade = 0, kPickup = 1 };
void FizzleCenterSound(bool completeDrawEnabled, int whichSound, Random& rng);
// The pickup sample's name for a drawn number (also doCombat's necromancy and the battle's looted pages).
std::string PickupSampleName(int32_t drawn);

// advManager::insertSound GOG 0x418c10 (x, y, z, soundPriority, soundsType): off the map (z is not checked) or no sound:
// nothing; a sound already playing takes the nearer priority (and its touched bit); else, unless soundsType 1, the
// farthest slot farther than this one is taken - its sample stopped, the sample loaded (checkLoadSample: when not
// cached, trimLoopingSounds(4) first), its volume, no looping, channel 3, memorySample, the touched bit toggled.
// 0, or kNotReproduced: a cell past the arrays.
int InsertSound(const EnvSoundWorld& w, EnvSounds& s, int32_t x, int32_t y, int32_t z, int32_t soundPriority,
                int32_t soundsType);

// advManager::setEnvironmentOrigin GOG 0x4183d0 (point, reset): nothing without m_playSounds; every playing slot idle
// (reset: stopped and freed); then, for a point with x ≠ -1 and the sound volume on, the touched bits cleared, the
// point and three rings around it inserted twice (soundsType 1 keeps the playing ones, 2 adds new ones); the slots
// farther than 5 stopped and freed, the touched ones get their priority's volume (modifySample 100). 0 or
// kNotReproduced.
int SetEnvironmentOrigin(const EnvSoundWorld& w, EnvSounds& s, int32_t x, int32_t y, int32_t z, int32_t reset);

// advManager::trimLoopingSounds GOG 0x41a1e0 (maxSoundsAllowed): the budget grows by g_highMemBuffer / 100 and by one
// below the extra large map width (144); the playing sounds are kept, then cached ones up to the budget in id order;
// every other cached sample is disposed. Nothing when the budget reaches 70.
void TrimLoopingSounds(const EnvSoundWorld& w, EnvSounds& s, int32_t maxSoundsAllowed);

}  // namespace h3::adv
