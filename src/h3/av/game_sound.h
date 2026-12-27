#pragma once
// The game logic's calls into the sound manager that change no game state: the computer's turn music of game.cpp
// (startAITheme GOG 0x4c6f40, game::turnOnAIMusic GOG 0x4c6f80, game::turnOffAIMusic GOG 0x4c6fd0) and the samples
// the adventure logic plays (launchSample GOG 0x59a590, loadPlaySample GOG 0x59a470 with waitEndSample GOG 0x59a4c0:
// the pickups' and the fizzles' sounds, the teleports, the adventure spells, the dig, the new week...; the table of
// call sites is re/notes/sound-call-sites.md). The logic keeps its part (the random draws, the conditions) and hands
// the playback here: to the playback host when one is set (h3_game with sound), to a recorder in the diff tests, to
// nobody otherwise (the headless game). Sound is not cloned (docs/handoff.md).
#include <cstdint>

namespace h3::av {

class GameSoundSink {
public:
    virtual ~GameSoundSink() = default;
    // startAITheme's soundManager::startMP3("AITheme<drawn - 1>", 0, 1); drawn is the logic's random(1, 3).
    virtual void PlayAiTheme(int32_t drawn) = 0;
    // soundManager::m_playSounds: 0 by turnOnAIMusic (the computer's turn is silent), 1 by turnOffAIMusic.
    virtual void SetPlaySounds(int32_t on) = 0;
    // launchSample(name, maxTime, channel): the sample starts and plays on its own.
    virtual void LaunchSample(const char* name, int32_t maxTime, int32_t channel) {
        (void)name, (void)maxTime, (void)channel;
    }
    // loadPlaySample(name): the sample starts; the handle (negative: none) is for WaitEndSample.
    virtual int32_t LoadPlaySampleHandle(const char* name) { return (void)name, -1; }
    // waitEndSample(sample, milliWait): until it ends (-1: the manager's own limit), then released.
    virtual void WaitEndSampleHandle(int32_t handle, int32_t milliWait) { (void)handle, (void)milliWait; }
    // clearMemSample(sample): stopped and released at once.
    virtual void ClearSampleHandle(int32_t handle) { (void)handle; }
};

// The sink in use (null: none). Set by the playback host, process-wide.
inline GameSoundSink*& GameSound() {
    static GameSoundSink* sink = nullptr;
    return sink;
}

// The logic's calls (nothing without a sink).
inline void LaunchSample(const char* name, int32_t maxTime, int32_t channel) {
    if (GameSoundSink* s = GameSound()) s->LaunchSample(name, maxTime, channel);
}
// A null name is requested too (teleportTo's loadPlaySample(NULL) of a computer's teleport without a sample: the
// original's loadPlaySample returns g_nullSample2 for it); the sinks play nothing for it.
inline int32_t LoadPlaySample(const char* name) {
    GameSoundSink* s = GameSound();
    return s ? s->LoadPlaySampleHandle(name) : -1;
}
inline void WaitEndSample(int32_t handle, int32_t milliWait) {
    if (GameSoundSink* s = GameSound(); s && handle >= 0) s->WaitEndSampleHandle(handle, milliWait);
}
inline void ClearMemSample(int32_t handle) {
    if (GameSoundSink* s = GameSound(); s && handle >= 0) s->ClearSampleHandle(handle);
}
// The channel the adventure logic's launchSample calls use (Windows retail passes 3; the Mac 2).
constexpr int32_t kSampleChannel = 3;
constexpr int32_t kNoTimeLimit = -1;

}  // namespace h3::av
