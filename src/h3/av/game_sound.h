#pragma once
// The game logic's calls into the sound manager that change no game state (the computer's turn music of game.cpp:
// startAITheme GOG 0x4c6f40, game::turnOnAIMusic GOG 0x4c6f80, game::turnOffAIMusic GOG 0x4c6fd0). The logic keeps
// its part (the random draw of the theme) and hands the playback here: to the playback host when one is set (h3_game
// with sound), to nobody otherwise (the tests, the headless game). Sound is not cloned (docs/handoff.md).
#include <cstdint>

namespace h3::av {

class GameSoundSink {
public:
    virtual ~GameSoundSink() = default;
    // startAITheme's soundManager::startMP3("AITheme<drawn - 1>", 0, 1); drawn is the logic's random(1, 3).
    virtual void PlayAiTheme(int32_t drawn) = 0;
    // soundManager::m_playSounds: 0 by turnOnAIMusic (the computer's turn is silent), 1 by turnOffAIMusic.
    virtual void SetPlaySounds(int32_t on) = 0;
};

// The sink in use (null: none). Set by the playback host, process-wide.
inline GameSoundSink*& GameSound() {
    static GameSoundSink* sink = nullptr;
    return sink;
}

}  // namespace h3::av
