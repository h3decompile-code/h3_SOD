#pragma once
// The platform's sound: an output device fed with 16-bit PCM, and a decoder of compressed music files (the game's
// MP3s) to 16-bit PCM. Our own sound code (app/av_own: the mixer, the Miles calls' semantics) sees only this
// interface; each platform implements it once (audio_win.cpp: waveOut and Media Foundation). A port to another
// system writes its own implementation of these few functions and nothing else of the sound code
// (docs/architecture-plan.md 3.11).
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace app::platform {

// A sound output stream: interleaved signed 16-bit samples, `channels` per frame, at `rate` frames a second.
class AudioOutput {
public:
    // Fills `frames` frames at out; called on the output's own thread, a few milliseconds ahead of the playback.
    using Fill = std::function<void(int16_t* out, uint32_t frames)>;
    virtual ~AudioOutput() = default;
    // false: no device (the caller plays nothing).
    virtual bool Open(uint32_t rate, int channels, Fill fill) = 0;
    virtual void Close() = 0;  // stops the calls to fill before it returns
};

// A compressed music file decoded to interleaved signed 16-bit samples. Used from one thread (inside a
// MusicThread's lifetime on that thread).
class MusicDecoder {
public:
    enum class Read { kData, kEnd, kError };
    virtual ~MusicDecoder() = default;
    virtual bool Open(const std::string& path) = 0;  // false: unreadable or not a music file
    virtual uint32_t Rate() const = 0;
    virtual int Channels() const = 0;                // 1 or 2
    virtual Read Next(std::vector<int16_t>& out) = 0;  // appends the next decoded piece
    virtual bool Seek(int64_t ms) = 0;
};

// The per-thread set-up a music decoder needs (held for the thread's life).
class MusicThread {
public:
    virtual ~MusicThread() = default;
};

std::unique_ptr<AudioOutput> CreateAudioOutput();
std::unique_ptr<MusicThread> EnterMusicThread();
std::unique_ptr<MusicDecoder> CreateMusicDecoder();

}  // namespace app::platform
