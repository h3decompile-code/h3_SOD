// h3_game's own sound and video playback (av_own.h).
#include "app/av_own.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <thread>
#include <vector>

#include "app/media/bink.h"
#include "app/media/codec_util.h"
#include "app/media/smacker.h"
#include "app/media/wav.h"
#include "app/platform/audio.h"
#include "h3/res/vid.h"


namespace app {

namespace {

// AIL_sample_status / AIL_stream_status values (Miles' SMP_DONE, SMP_PLAYING, SMP_STOPPED).
constexpr int32_t kDone = h3::av::kSampleFree, kPlaying = h3::av::kSamplePlaying, kStopped = h3::av::kSampleStopped;
constexpr int32_t kMaxVolume = 127;  // Miles' volume scale
// The music decoder keeps this much decoded ahead.
constexpr uint32_t kStreamAheadMs = 1000;
constexpr uint32_t kDecoderPollMs = 10;

double NowMs() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

uint32_t U32(const uint8_t* p) { return media::ReadLe32(p); }
bool FileExists(const std::string& path) {
    std::error_code e;
    return std::filesystem::exists(path, e);
}
// Fixed point: gains in 16.16, source positions in 32.32.
constexpr int kGainShift = 16, kPosShift = 32, kFracShift = 16;
constexpr int32_t kGainOne = int32_t(1) << kGainShift;
constexpr uint32_t kFracMask = 0xffff;
constexpr int32_t kSampleMax = 32767, kSampleMin = -32768;
constexpr int kMaxChannels = 2;
constexpr int64_t kMsPerSecond = 1000;

// Linear resampling of a source (frames of srcCh channels at srcRate) into acc (outCh channels): from source frame
// position pos (32.32 fixed), `frames` output frames at most; returns how many were made (fewer: the source ran out).
template <class Get>
uint32_t MixLinear(int32_t* acc, uint32_t frames, int outCh, uint64_t& pos, uint64_t step, size_t avail, int srcCh,
                   int32_t gain, Get get) {
    uint32_t n = 0;
    for (; n < frames; ++n) {
        const size_t i = size_t(pos >> kPosShift);
        if (i >= avail) break;
        const int32_t frac = int32_t((pos >> kFracShift) & kFracMask);
        for (int c = 0; c < outCh; ++c) {
            const int sc = c < srcCh ? c : srcCh - 1;
            const int32_t a = get(i, sc);
            const int32_t b = i + 1 < avail ? get(i + 1, sc) : a;
            const int32_t v = a + int32_t((int64_t(b - a) * frac) >> kFracShift);
            acc[size_t(n) * size_t(outCh) + size_t(c)] += int32_t((int64_t(v) * gain) >> kGainShift);
        }
        pos += step;
    }
    return n;
}

uint64_t Step(uint32_t srcRate, uint32_t outRate) { return outRate ? (uint64_t(srcRate) << kPosShift) / outRate : 0; }

// A gain in 16.16 from a 0..127 volume and the master volume.
int32_t Gain(int32_t volume, int32_t master) {
    volume = std::clamp(volume, 0, kMaxVolume);
    master = std::clamp(master, 0, kMaxVolume);
    return int32_t((int64_t(volume) * master << kGainShift) / (kMaxVolume * kMaxVolume));
}

}  // namespace

// --- the mixer ---

class OwnMixer {
public:
    struct Voice {
        virtual ~Voice() = default;
        // Adds this voice's next `frames` output frames into acc (under the mixer's lock).
        virtual void Mix(int32_t* acc, uint32_t frames, uint32_t outRate, int outCh, int32_t master) = 0;
    };

    // A sample handle (HSAMPLE): a decoded WAVE file played from memory.
    struct Sample : Voice {
        int32_t status = kDone, volume = kMaxVolume, loops = 1;
        media::PcmSound pcm;
        uint64_t pos = 0;
        void Mix(int32_t* acc, uint32_t frames, uint32_t outRate, int outCh, int32_t master) override {
            if (status != kPlaying || pcm.samples.empty()) return;
            const int ch = pcm.channels;
            const size_t avail = pcm.Frames();
            const int32_t gain = Gain(volume, master);
            const uint64_t step = Step(pcm.rate, outRate);
            while (frames) {
                const uint32_t n = MixLinear(acc, frames, outCh, pos, step, avail, ch, gain, [&](size_t i, int c) {
                    return int32_t(pcm.samples[i * size_t(ch) + size_t(c)]);
                });
                acc += size_t(n) * size_t(outCh);
                frames -= n;
                if (!frames) break;
                // The end: another round (loop count 0: for ever), or done.
                if (loops == 0 || loops > 1) {
                    if (loops > 1) --loops;
                    pos -= uint64_t(avail) << kPosShift;
                } else {
                    status = kDone;
                    break;
                }
            }
        }
    };

    // Decoded audio queued by a producer (the music decoder, a video): played as it comes.
    struct Queue : Voice {
        std::deque<int16_t> pcm;
        uint32_t rate = 0;
        int channels = 0;
        uint64_t pos = 0;
        uint64_t consumed = 0;  // source frames played since the last reset
        // Plays from the queue; returns false when the queue ran dry before `frames`.
        bool Pull(int32_t* acc, uint32_t frames, uint32_t outRate, int outCh, int32_t gain) {
            if (!channels || !rate) return pcm.empty();
            const size_t avail = pcm.size() / size_t(channels);
            const uint32_t n = MixLinear(acc, frames, outCh, pos, Step(rate, outRate), avail, channels, gain,
                                         [&](size_t i, int c) { return int32_t(pcm[i * size_t(channels) + size_t(c)]); });
            const size_t done = std::min(size_t(pos >> kPosShift), avail);
            pcm.erase(pcm.begin(), pcm.begin() + ptrdiff_t(done * size_t(channels)));
            pos -= uint64_t(done) << kPosShift;
            consumed += done;
            return n == frames;
        }
    };

    // A video's audio track.
    struct VideoAudio : Queue {
        int32_t gain16 = kGainOne;  // the video's volume (SmackVolumePan: 32768 normal)
        void Mix(int32_t* acc, uint32_t frames, uint32_t outRate, int outCh, int32_t master) override {
            Pull(acc, frames, outRate, outCh, int32_t((int64_t(gain16) * Gain(kMaxVolume, master)) >> kGainShift));
        }
    };

    // A music stream (HSTREAM): an MP3 file decoded ahead by the decoder thread.
    struct Stream : Queue {
        std::string path;
        int32_t status = kStopped, volume = kMaxVolume;
        int32_t loops = 1;        // the plays left (0: for ever); the decoder counts them down at each file end
        bool eof = false;         // the decoder reached the end with no play left
        bool failed = false;
        bool closed = false;
        int64_t seekMs = -1;      // a position to go to (the decoder does it)
        int64_t baseMs = 0;       // the position of the queue's start of play (consumed == 0)
        uint64_t pushed = 0;      // source frames queued since the last seek
        std::deque<uint64_t> loopMarks;  // queue positions (in pushed frames) where the file starts again
        // The decoder thread's own.
        std::unique_ptr<platform::MusicDecoder> decoder;
        void Mix(int32_t* acc, uint32_t frames, uint32_t outRate, int outCh, int32_t master) override {
            if (status != kPlaying) return;
            const bool full = Pull(acc, frames, outRate, outCh, Gain(volume, master));
            while (!loopMarks.empty() && consumed >= loopMarks.front()) {
                baseMs = -int64_t(loopMarks.front() * kMsPerSecond / std::max<uint32_t>(rate, 1));
                loopMarks.pop_front();
            }
            if (!full && eof && pcm.empty()) status = kDone;
        }
        int32_t PositionMs() const {
            return int32_t(baseMs + int64_t(consumed * kMsPerSecond / std::max<uint32_t>(rate, 1)));
        }
    };

    ~OwnMixer() { Close(); }

    bool Open(uint32_t rate, int channels) {
        Close();
        rate_ = rate;
        channels_ = channels;
        output_ = platform::CreateAudioOutput();
        stop_ = false;
        if (!output_->Open(rate, channels, [this](int16_t* out, uint32_t frames) { Fill(out, frames); })) {
            output_.reset();
            return false;
        }
        decoder_ = std::thread([this] { DecoderLoop(); });
        return true;
    }

    void Close() {
        if (!output_) return;
        stop_ = true;
        decoderWake_.notify_all();
        output_->Close();
        if (decoder_.joinable()) decoder_.join();
        output_.reset();
        std::lock_guard<std::mutex> lock(m);
        voices.clear();
    }
    bool IsOpen() const { return output_ != nullptr; }
    uint32_t Rate() const { return rate_; }

    // A new voice: its handle is its address.
    uintptr_t Add(std::shared_ptr<Voice> v) {
        std::lock_guard<std::mutex> lock(m);
        const uintptr_t h = reinterpret_cast<uintptr_t>(v.get());
        voices[h] = std::move(v);
        return h;
    }
    void Remove(uintptr_t h) {
        std::shared_ptr<Voice> keep;  // released outside the lock
        std::lock_guard<std::mutex> lock(m);
        auto it = voices.find(h);
        if (it == voices.end()) return;
        keep = std::move(it->second);
        voices.erase(it);
        if (auto* s = dynamic_cast<Stream*>(keep.get())) s->closed = true;
    }
    // The voice of a handle as T (under the lock), or null.
    template <class T>
    T* Find(uintptr_t h) {
        auto it = voices.find(h);
        return it == voices.end() ? nullptr : dynamic_cast<T*>(it->second.get());
    }
    void WakeDecoder() { decoderWake_.notify_all(); }

    std::mutex m;  // the voices and all their state
    std::map<uintptr_t, std::shared_ptr<Voice>> voices;
    std::atomic<int32_t> master{kMaxVolume};

private:
    void Fill(int16_t* out, uint32_t frames) {
        acc_.assign(size_t(frames) * size_t(channels_), 0);
        {
            std::lock_guard<std::mutex> lock(m);
            const int32_t mv = master.load();
            for (auto& [handle, v] : voices) v->Mix(acc_.data(), frames, rate_, channels_, mv);
        }
        for (size_t i = 0; i < acc_.size(); ++i) out[i] = int16_t(std::clamp(acc_[i], kSampleMin, kSampleMax));
    }

    // The music: each stream's file opened by the platform's music decoder, decoded up to a second ahead, seeks and
    // the loop restarts done here.
    void DecoderLoop() {
        const std::unique_ptr<platform::MusicThread> thread = platform::EnterMusicThread();
        while (!stop_) {
            std::vector<std::shared_ptr<Stream>> streams;
            {
                std::lock_guard<std::mutex> lock(m);
                for (auto& [h, v] : voices)
                    if (auto s = std::dynamic_pointer_cast<Stream>(v)) streams.push_back(s);
            }
            for (auto& s : streams) Service(*s);
            streams.clear();
            std::unique_lock<std::mutex> lock(wakeMutex_);
            decoderWake_.wait_for(lock, std::chrono::milliseconds(kDecoderPollMs));
        }
        // The decoders released on this thread, before its music set-up ends.
        std::lock_guard<std::mutex> lock(m);
        for (auto& [h, v] : voices)
            if (auto* s = dynamic_cast<Stream*>(v.get())) s->decoder.reset();
    }

    bool OpenDecoder(Stream& s) {
        auto d = platform::CreateMusicDecoder();
        if (!d->Open(s.path) || d->Channels() < 1 || d->Channels() > kMaxChannels) return false;
        std::lock_guard<std::mutex> lock(m);
        s.rate = d->Rate();
        s.channels = d->Channels();
        s.decoder = std::move(d);
        return true;
    }

    void Service(Stream& s) {
        {
            std::lock_guard<std::mutex> lock(m);
            if (s.closed || s.failed) return;
        }
        if (!s.decoder && !OpenDecoder(s)) {
            std::lock_guard<std::mutex> lock(m);
            s.failed = s.eof = true;
            return;
        }
        int64_t seek;
        {
            std::lock_guard<std::mutex> lock(m);
            seek = s.seekMs;
            s.seekMs = -1;
            if (seek >= 0) {
                s.pcm.clear();
                s.loopMarks.clear();
                s.pos = 0;
                s.consumed = s.pushed = 0;
                s.baseMs = seek;
                s.eof = false;
            }
        }
        if (seek >= 0) s.decoder->Seek(seek);
        std::vector<int16_t> piece;
        for (;;) {
            {
                std::lock_guard<std::mutex> lock(m);
                if (s.closed || s.eof || s.seekMs >= 0) return;
                if (s.pcm.size() / size_t(s.channels) >= size_t(s.rate) * kStreamAheadMs / kMsPerSecond) return;
            }
            piece.clear();
            const platform::MusicDecoder::Read r = s.decoder->Next(piece);
            {
                std::lock_guard<std::mutex> lock(m);
                s.pcm.insert(s.pcm.end(), piece.begin(), piece.end());
                s.pushed += piece.size() / size_t(s.channels);
                if (r == platform::MusicDecoder::Read::kError) {
                    s.failed = s.eof = true;
                    return;
                }
            }
            if (r == platform::MusicDecoder::Read::kEnd) {
                bool again;
                {
                    std::lock_guard<std::mutex> lock(m);
                    again = s.loops == 0 || s.loops > 1;
                    if (s.loops > 1) --s.loops;
                    if (again)
                        s.loopMarks.push_back(s.pushed);
                    else
                        s.eof = true;
                }
                if (!again) return;
                s.decoder->Seek(0);
            }
        }
    }

    uint32_t rate_ = 0;
    int channels_ = kMaxChannels;
    std::unique_ptr<platform::AudioOutput> output_;
    std::atomic<bool> stop_{false};
    std::thread decoder_;
    std::mutex wakeMutex_;
    std::condition_variable decoderWake_;
    std::vector<int32_t> acc_;
};

// --- the libraries ---

OwnAvLibraries::OwnAvLibraries() = default;
OwnAvLibraries::~OwnAvLibraries() { Unload(); }

bool OwnAvLibraries::Load(const std::string& gameDir, std::string& report) {
    Unload();
    mixer = std::make_unique<OwnMixer>();
    hasVideo_ = FileExists(gameDir + "/data/Video.vid");
    report += "own sound and video code (our mixer on the platform's output and music decoder, Smacker / Bink decoders); ";
    loaded_ = true;
    return true;
}

void OwnAvLibraries::Unload() {
    mixer.reset();
    loaded_ = false;
    smackSound = false;
}

void OwnAvLibraries::SetMasterVolume(h3::av::MilesHandle driver, int32_t volume) {
    if (mixer && driver) mixer->master = std::clamp(volume, 0, kMaxVolume);
}
int32_t OwnAvLibraries::MasterVolume(h3::av::MilesHandle driver) { return mixer && driver ? mixer->master.load() : 0; }

// --- MilesApi ---

OwnMilesApi::~OwnMilesApi() = default;

int32_t OwnMilesApi::SetPreference(uint32_t number, int32_t value) {
    if (number >= std::size(preferences_)) return 0;
    const int32_t old = preferences_[number];
    preferences_[number] = value;
    return old;
}
int32_t OwnMilesApi::GetPreference(uint32_t number) {
    return number < std::size(preferences_) ? preferences_[number] : 0;
}

// The PCMWAVEFORMAT the sound manager built: our mixer's output format (16-bit samples whatever it asks for).
int32_t OwnMilesApi::WaveOutOpen(h3::av::MilesHandle* driver, int32_t, const uint8_t* format) {
    if (!l_.mixer || !driver || !format) return -1;
    const int channels = format[2] | format[3] << 8;
    const uint32_t rate = U32(format + 4);
    if (channels < 1 || channels > kMaxChannels || !rate || !l_.mixer->Open(rate, channels)) return -1;
    *driver = reinterpret_cast<h3::av::MilesHandle>(l_.mixer.get());
    return 0;
}
void OwnMilesApi::WaveOutClose(h3::av::MilesHandle driver) {
    if (l_.mixer && driver) l_.mixer->Close();
}
void OwnMilesApi::DigitalConfiguration(h3::av::MilesHandle, char* string) {
    if (string) std::strcpy(string, "our mixer");
}

h3::av::MilesHandle OwnMilesApi::AllocateSampleHandle(h3::av::MilesHandle driver) {
    if (!l_.mixer || !l_.mixer->IsOpen() || !driver) return 0;
    return l_.mixer->Add(std::make_shared<OwnMixer::Sample>());
}

#define OWN_SAMPLE(h)                                       \
    if (!l_.mixer) return;                                  \
    std::lock_guard<std::mutex> lock(l_.mixer->m);          \
    OwnMixer::Sample* smp = l_.mixer->Find<OwnMixer::Sample>(h); \
    if (!smp) return

void OwnMilesApi::InitSample(h3::av::MilesHandle s) {
    OWN_SAMPLE(s);
    smp->status = kDone;
    smp->volume = kMaxVolume;
    smp->loops = 1;
    smp->pos = 0;
    smp->pcm = media::PcmSound();
}
// The game's sample data is the WAVE file as in the archive: its size is the RIFF chunk's.
void OwnMilesApi::SetSampleFile(h3::av::MilesHandle s, const void* file, int32_t) {
    media::PcmSound pcm;
    if (file) {
        const uint8_t* p = static_cast<const uint8_t*>(file);
        static constexpr char kRiff[] = "RIFF";
        constexpr size_t kTag = sizeof kRiff - 1, kRiffHeader = kTag + sizeof(uint32_t);
        if (std::memcmp(p, kRiff, kTag) == 0) media::DecodeWav(p, U32(p + kTag) + kRiffHeader, pcm);
    }
    OWN_SAMPLE(s);
    smp->pcm = std::move(pcm);
    smp->pos = 0;
    smp->status = kDone;
}
void OwnMilesApi::SetSampleLoopCount(h3::av::MilesHandle s, int32_t count) {
    OWN_SAMPLE(s);
    smp->loops = count;
}
void OwnMilesApi::SetSampleVolume(h3::av::MilesHandle s, int32_t volume) {
    OWN_SAMPLE(s);
    smp->volume = volume;
}
void OwnMilesApi::StartSample(h3::av::MilesHandle s) {
    OWN_SAMPLE(s);
    smp->pos = 0;
    smp->status = smp->pcm.samples.empty() ? kDone : kPlaying;
}
void OwnMilesApi::StopSample(h3::av::MilesHandle s) {
    OWN_SAMPLE(s);
    if (smp->status == kPlaying) smp->status = kStopped;
}
void OwnMilesApi::ResumeSample(h3::av::MilesHandle s) {
    OWN_SAMPLE(s);
    if (smp->status == kStopped) smp->status = kPlaying;
}
void OwnMilesApi::EndSample(h3::av::MilesHandle s) {
    OWN_SAMPLE(s);
    smp->status = kDone;
}
int32_t OwnMilesApi::SampleStatus(h3::av::MilesHandle s) {
    if (!l_.mixer) return 0;
    std::lock_guard<std::mutex> lock(l_.mixer->m);
    const OwnMixer::Sample* smp = l_.mixer->Find<OwnMixer::Sample>(s);
    return smp ? smp->status : 0;
}
int32_t OwnMilesApi::SampleVolume(h3::av::MilesHandle s) {
    if (!l_.mixer) return 0;
    std::lock_guard<std::mutex> lock(l_.mixer->m);
    const OwnMixer::Sample* smp = l_.mixer->Find<OwnMixer::Sample>(s);
    return smp ? smp->volume : 0;
}
#undef OWN_SAMPLE

// The relative "mp3\<name>.mp3" against the game folder (the original's current directory); a missing file is no
// stream, as AIL_open_stream answers.
h3::av::MilesHandle OwnMilesApi::OpenStream(h3::av::MilesHandle driver, const char* name, int32_t) {
    if (!l_.mixer || !l_.mixer->IsOpen() || !driver || !name) return 0;
    const bool absolute = name[0] && (name[1] == ':' || name[0] == '\\' || name[0] == '/');
    lastStream = absolute ? std::string(name) : gameDir_ + "/" + name;
    if (!FileExists(lastStream)) return 0;
    auto s = std::make_shared<OwnMixer::Stream>();
    s->path = lastStream;
    const uintptr_t h = l_.mixer->Add(std::move(s));
    l_.mixer->WakeDecoder();
    return h;
}

#define OWN_STREAM(h)                                       \
    if (!l_.mixer) return;                                  \
    std::lock_guard<std::mutex> lock(l_.mixer->m);          \
    OwnMixer::Stream* st = l_.mixer->Find<OwnMixer::Stream>(h); \
    if (!st) return

void OwnMilesApi::CloseStream(h3::av::MilesHandle s) {
    if (l_.mixer) l_.mixer->Remove(s);
}
void OwnMilesApi::StartStream(h3::av::MilesHandle s) {
    OWN_STREAM(s);
    st->status = st->failed ? kDone : kPlaying;
}
void OwnMilesApi::PauseStream(h3::av::MilesHandle s, int32_t onoff) {
    OWN_STREAM(s);
    if (onoff && st->status == kPlaying) st->status = kStopped;
    if (!onoff && st->status == kStopped) st->status = kPlaying;
}
int32_t OwnMilesApi::StreamStatus(h3::av::MilesHandle s) {
    if (!l_.mixer) return 0;
    std::lock_guard<std::mutex> lock(l_.mixer->m);
    const OwnMixer::Stream* st = l_.mixer->Find<OwnMixer::Stream>(s);
    return st ? st->status : 0;
}
void OwnMilesApi::SetStreamVolume(h3::av::MilesHandle s, int32_t volume) {
    OWN_STREAM(s);
    st->volume = volume;
}
int32_t OwnMilesApi::StreamVolume(h3::av::MilesHandle s) {
    if (!l_.mixer) return 0;
    std::lock_guard<std::mutex> lock(l_.mixer->m);
    const OwnMixer::Stream* st = l_.mixer->Find<OwnMixer::Stream>(s);
    return st ? st->volume : 0;
}
void OwnMilesApi::SetStreamLoopCount(h3::av::MilesHandle s, int32_t count) {
    OWN_STREAM(s);
    st->loops = count;
}
int32_t OwnMilesApi::StreamPosition(h3::av::MilesHandle s) {
    if (!l_.mixer) return 0;
    std::lock_guard<std::mutex> lock(l_.mixer->m);
    const OwnMixer::Stream* st = l_.mixer->Find<OwnMixer::Stream>(s);
    return st ? st->PositionMs() : 0;
}
void OwnMilesApi::SetStreamPosition(h3::av::MilesHandle s, int32_t offset) {
    {
        OWN_STREAM(s);
        st->seekMs = std::max(offset, 0);
    }
    l_.mixer->WakeDecoder();
}
#undef OWN_STREAM

// --- the videos ---

// An open video: a Smacker or Bink decoder, where its frames go and when the next one is due.
class OwnVideo {
public:
    bool smacker = true;
    media::SmackerDecoder smk;
    media::BinkDecoder bik;
    uint32_t frameNum = 0;       // Smacker: 0-based; Bink: 1-based
    int64_t decoded = -1;        // the frame the picture holds (frameNum's numbering), -1 none
    uint32_t left = 0, top = 0, pitch = 0, destHeight = 0, bufferFlags = 0;
    h3::av::ScreenAddress buffer = 0;
    bool havePending = false;    // a rectangle drawn and not yet handed out (SmackToBufferRect)
    int32_t px0 = 0, py0 = 0, px1 = 0, py1 = 0;
    h3::av::SmackView view;
    bool paused = false;
    double due = 0;              // when the next frame may be shown
    uint32_t audioMask = 0;      // the Smacker tracks played
    uintptr_t audio = 0;         // their mixer voice
    std::vector<uint8_t> rgb;    // Bink: the converted frame

    uint32_t Frames() const { return smacker ? smk.Frames() : bik.Frames(); }
    double Period() const { return smacker ? smk.FrameMs() : bik.FrameMs(); }

    void Pending(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
        if (x1 <= x0 || y1 <= y0) return;
        if (!havePending) {
            px0 = x0, py0 = y0, px1 = x1, py1 = y1;
            havePending = true;
            return;
        }
        px0 = std::min(px0, x0), py0 = std::min(py0, y0), px1 = std::max(px1, x1), py1 = std::max(py1, y1);
    }
    void Advance() {
        const double now = NowMs();
        due += Period();
        if (due < now - Period()) due = now;  // late: no burst of catching-up frames
    }
};

OwnVideoApi::OwnVideoApi(OwnAvLibraries& l, const h3::res::VideoSet& videos, std::string gameDir, int mode)
    : l_(l), videos_(videos), gameDir_(std::move(gameDir)), mode_(mode) {}

OwnVideoApi::~OwnVideoApi() {
    while (!open_.empty()) {
        const uintptr_t h = open_.begin()->first;
        const bool s = open_.begin()->second->smacker;
        if (s)
            SmackClose(h);
        else
            BinkClose(h);
    }
}

void OwnVideoApi::CloseArchives() {}  // the entries are read whole when opened: no archive stays open

bool OwnVideoApi::ReadTrack(const char* stem, const char* ext, std::vector<uint8_t>& out) {
    h3::res::VidHit hit;
    // h3/res/vid's slots; the disc's (0) is the mod line's stand-in that h3_game opens (VideoSet::DiscFallbackPath).
    if (!stem || !videos_.Find(mode_, stem, ext, hit) || hit.slot < 0 || hit.slot >= h3::res::VideoSet::kSlots) {
        if (stem) missingTrack = std::string(stem) + ext;
        return false;
    }
    uint64_t begin = 0, end = 0;
    if (!videos_.Slot(hit.slot).Range(hit.index, begin, end) || end <= begin) return false;
    const std::string& path = videos_.Slot(hit.slot).Path();
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.resize(size_t(end - begin));
    _fseeki64(f, int64_t(begin), SEEK_SET);
    const size_t got = std::fread(out.data(), 1, out.size(), f);
    std::fclose(f);
    lastTrack = std::string(stem) + ext;
    return got == out.size();
}

uint32_t OwnVideoApi::SmackerHeight(const char* stem) {
    std::vector<uint8_t> file;
    media::SmackerDecoder d;
    return ReadTrack(stem, ".smk", file) && d.Open(std::move(file)) ? d.Height() : 0;
}

namespace {
// SMACKTRACK1..7: the audio tracks to play.
constexpr uint32_t kSmackTrack1 = 0x2000;
constexpr uint32_t kSmackVolumeNormal = 32768;
// Bink's FrameRects / NumRects as BinkGetRects gives them: the whole frame.
constexpr int32_t kBinkSurface32 = 1, kBinkSurface565 = 3;
}  // namespace

h3::av::VideoHandle OwnVideoApi::OpenSmackerTrack(const char* stem, uint32_t flags, uint32_t extraFlags) {
    std::vector<uint8_t> file;
    if (!ReadTrack(stem, ".smk", file)) return 0;
    if (serviceSounds) serviceSounds();  // soundManager::serviceSounds GOG 0x59a7d0
    auto v = std::make_unique<OwnVideo>();
    if (!v->smk.Open(std::move(file))) return 0;
    v->smacker = true;
    v->due = NowMs();
    const uint32_t wanted = (flags | extraFlags) / kSmackTrack1;
    for (int i = 0; i < media::SmackerDecoder::kAudioTracks; ++i)
        if ((wanted & (1u << i)) && v->smk.Track(i).present) {
            v->audioMask = 1u << i;  // one track mixed (the game's videos have one)
            break;
        }
    if (v->audioMask && l_.smackSound && l_.mixer && l_.mixer->IsOpen()) {
        int t = 0;
        while (!(v->audioMask & (1u << t))) ++t;
        auto voice = std::make_shared<OwnMixer::VideoAudio>();
        voice->rate = v->smk.Track(t).rate;
        voice->channels = v->smk.Track(t).stereo ? kMaxChannels : 1;
        v->audio = l_.mixer->Add(std::move(voice));
    } else {
        v->audioMask = 0;
    }
    const uintptr_t h = reinterpret_cast<uintptr_t>(v.get());
    open_[h] = std::move(v);
    return h;
}

h3::av::VideoHandle OwnVideoApi::GetBinkFilePtr(const char* stem, uint32_t) {
    std::vector<uint8_t> file;
    if (!ReadTrack(stem, ".bik", file)) return 0;
    if (serviceSounds) serviceSounds();
    auto v = std::make_unique<OwnVideo>();
    if (!v->bik.Open(std::move(file))) return 0;
    v->smacker = false;
    v->frameNum = 1;
    v->decoded = 0;
    v->due = NowMs();
    v->rgb.resize(size_t(v->bik.Width()) * v->bik.Height() * PixelBytes());
    const uintptr_t h = reinterpret_cast<uintptr_t>(v.get());
    open_[h] = std::move(v);
    return h;
}

h3::av::SmackView OwnVideoApi::Smack(h3::av::VideoHandle h) {
    auto it = open_.find(h);
    if (it == open_.end()) return {};
    OwnVideo& v = *it->second;
    v.view.width = v.smk.Width();
    v.view.height = v.smk.Height();
    v.view.frames = v.smk.Frames();
    v.view.frameNum = v.frameNum;
    return v.view;
}

h3::av::BinkView OwnVideoApi::Bink(h3::av::VideoHandle h) {
    auto it = open_.find(h);
    h3::av::BinkView b;
    if (it == open_.end()) return b;
    OwnVideo& v = *it->second;
    b.width = v.bik.Width();
    b.height = v.bik.Height();
    b.frames = v.bik.Frames();
    b.frameNum = v.frameNum;
    b.rects[0] = {0, 0, int32_t(b.width), int32_t(b.height)};
    b.numRects = 1;
    return b;
}

void OwnVideoApi::SmackVolumePan(h3::av::VideoHandle h, uint32_t, uint32_t volume, uint32_t) {
    auto it = open_.find(h);
    if (it == open_.end() || !it->second->audio || !l_.mixer) return;
    std::lock_guard<std::mutex> lock(l_.mixer->m);
    if (auto* a = l_.mixer->Find<OwnMixer::VideoAudio>(it->second->audio))
        a->gain16 = int32_t((uint64_t(volume) << kGainShift) / kSmackVolumeNormal);
}

void OwnVideoApi::SmackToBuffer(h3::av::VideoHandle h, uint32_t x, uint32_t y, uint32_t pitch, uint32_t height,
                                h3::av::ScreenAddress buffer, uint32_t flags) {
    auto it = open_.find(h);
    if (it == open_.end()) return;
    OwnVideo& v = *it->second;
    v.left = x, v.top = y, v.pitch = pitch, v.destHeight = height, v.buffer = buffer, v.bufferFlags = flags;
}

uint32_t OwnVideoApi::SmackToBufferRect(h3::av::VideoHandle h, uint32_t) {
    auto it = open_.find(h);
    if (it == open_.end() || !it->second->havePending) return 0;
    OwnVideo& v = *it->second;
    v.view.lastRectX = uint32_t(v.px0);
    v.view.lastRectY = uint32_t(v.py0);
    v.view.lastRectW = uint32_t(v.px1 - v.px0);
    v.view.lastRectH = uint32_t(v.py1 - v.py0);
    v.havePending = false;
    return 1;
}

// The current frame decoded (once: a second call redraws it) and drawn into the buffer: the decoded blocks, or the
// whole picture on a redraw. Going back (a loop without a ring frame, SmackGoto) decodes from the first frame.
void OwnVideoApi::SmackDoFrame(h3::av::VideoHandle h) {
    auto it = open_.find(h);
    if (it == open_.end()) return;
    OwnVideo& v = *it->second;
    media::SmackerDecoder& d = v.smk;
    bool redraw = int64_t(v.frameNum) == v.decoded;
    if (!redraw) {
        uint32_t index = v.frameNum;
        if (v.frameNum == 0 && v.decoded == int64_t(d.Frames()) - 1 && d.HasRingFrame()) {
            index = d.Frames();  // the ring frame: the last picture back into the first
        } else if (int64_t(v.frameNum) != v.decoded + 1) {
            d.Reset();
            for (uint32_t f = 0; f < v.frameNum; ++f) d.DecodeFrame(f, 0);
            redraw = true;
        }
        d.DecodeFrame(index, v.audioMask);
        v.decoded = v.frameNum;
        if (v.audio && l_.mixer) {
            int t = 0;
            while (!(v.audioMask & (1u << t))) ++t;
            const std::vector<int16_t>& a = d.Audio(t);
            std::lock_guard<std::mutex> lock(l_.mixer->m);
            if (auto* q = l_.mixer->Find<OwnMixer::VideoAudio>(v.audio)) q->pcm.insert(q->pcm.end(), a.begin(), a.end());
        }
    }
    if (!v.buffer || !v.pitch) return;
    const uint32_t w = d.Width(), ht = d.Height();
    const uint32_t kPx = PixelBytes();
    if (v.top >= v.destHeight || v.left * kPx >= v.pitch) return;
    uint8_t* dst = reinterpret_cast<uint8_t*>(v.buffer) + size_t(v.top) * v.pitch + size_t(v.left) * kPx;
    // Clipped to the buffer: the picture is drawn into a copy of the rows that fit.
    const uint32_t rows = std::min(ht, v.destHeight - v.top), cols = std::min(w, v.pitch / kPx - v.left);
    const bool green6 = (v.bufferFlags & 0x40000000u) != 0;  // SMACKBUFFER565 (else 555)
    auto toPixels = [&](uint8_t* to, int32_t pitch) {
        if (deep) media::SmackerToRgb32(d, to, pitch, !redraw);
        else media::SmackerToRgb16(d, to, pitch, green6, !redraw);
    };
    if (rows == ht && cols == w) {
        toPixels(dst, int32_t(v.pitch));
    } else {
        std::vector<uint8_t> tmp(size_t(w) * ht * kPx);
        for (uint32_t y = 0; y < rows; ++y) std::memcpy(&tmp[size_t(y) * w * kPx], dst + size_t(y) * v.pitch, size_t(cols) * kPx);
        toPixels(tmp.data(), int32_t(w * kPx));
        for (uint32_t y = 0; y < rows; ++y) std::memcpy(dst + size_t(y) * v.pitch, &tmp[size_t(y) * w * kPx], size_t(cols) * kPx);
    }
    if (redraw)
        v.Pending(int32_t(v.left), int32_t(v.top), int32_t(v.left + cols), int32_t(v.top + rows));
    else
        v.Pending(int32_t(v.left) + d.dirtyX0, int32_t(v.top) + d.dirtyY0,
                  int32_t(v.left) + std::min(d.dirtyX1, int32_t(cols)), int32_t(v.top) + std::min(d.dirtyY1, int32_t(rows)));
}

void OwnVideoApi::SmackNextFrame(h3::av::VideoHandle h) {
    auto it = open_.find(h);
    if (it == open_.end()) return;
    OwnVideo& v = *it->second;
    v.frameNum = v.frameNum + 1 >= v.smk.Frames() ? 0 : v.frameNum + 1;
    v.Advance();
}

uint32_t OwnVideoApi::SmackWait(h3::av::VideoHandle h) {
    auto it = open_.find(h);
    return it == open_.end() ? 1 : NowMs() < it->second->due ? 1 : 0;
}

void OwnVideoApi::SmackGoto(h3::av::VideoHandle h, uint32_t frame) {
    auto it = open_.find(h);
    if (it == open_.end()) return;
    OwnVideo& v = *it->second;
    v.frameNum = frame < v.smk.Frames() ? frame : 0;
    v.due = NowMs();
}

void OwnVideoApi::SmackClose(h3::av::VideoHandle h) {
    auto it = open_.find(h);
    if (it == open_.end()) return;
    if (it->second->audio && l_.mixer) l_.mixer->Remove(it->second->audio);
    open_.erase(it);
}

int32_t OwnVideoApi::BinkDDSurfaceType(uint32_t) { return deep ? kBinkSurface32 : kBinkSurface565; }

void OwnVideoApi::BinkPause(h3::av::VideoHandle h, int32_t pause) {
    auto it = open_.find(h);
    if (it == open_.end()) return;
    OwnVideo& v = *it->second;
    if (v.paused && !pause) v.due = NowMs();
    v.paused = pause != 0;
}

void OwnVideoApi::BinkClose(h3::av::VideoHandle h) { open_.erase(h); }

void OwnVideoApi::BinkDoFrame(h3::av::VideoHandle h) {
    auto it = open_.find(h);
    if (it == open_.end()) return;
    OwnVideo& v = *it->second;
    if (int64_t(v.frameNum) == v.decoded || !v.frameNum) return;
    if (int64_t(v.frameNum) != v.decoded + 1) {
        v.bik.Reset();
        for (uint32_t f = 1; f < v.frameNum; ++f) v.bik.DecodeFrame(f - 1);
    }
    v.bik.DecodeFrame(v.frameNum - 1);
    v.decoded = v.frameNum;
    const int32_t pitch = int32_t(v.bik.Width() * PixelBytes());
    if (deep) media::BinkToRgb32(v.bik, v.rgb.data(), pitch);
    else media::BinkToRgb16(v.bik, v.rgb.data(), pitch, true);
}

void OwnVideoApi::BinkCopyToBuffer(h3::av::VideoHandle h, h3::av::ScreenAddress dest, int32_t pitch, uint32_t height,
                                   uint32_t x, uint32_t y, uint32_t) {
    auto it = open_.find(h);
    if (it == open_.end() || !dest || pitch <= 0) return;
    OwnVideo& v = *it->second;
    const uint32_t w = v.bik.Width();
    const size_t kPx = PixelBytes();
    uint8_t* dst = reinterpret_cast<uint8_t*>(dest) + size_t(y) * uint32_t(pitch) + size_t(x) * kPx;
    const uint32_t rows = std::min(v.bik.Height(), height > y ? height - y : 0);
    for (uint32_t r = 0; r < rows; ++r) std::memcpy(dst + size_t(r) * uint32_t(pitch), &v.rgb[size_t(r) * w * kPx], size_t(w) * kPx);
}

void OwnVideoApi::BinkGoto(h3::av::VideoHandle h, uint32_t frame, int32_t) {
    auto it = open_.find(h);
    if (it == open_.end()) return;
    OwnVideo& v = *it->second;
    v.frameNum = frame >= 1 && frame <= v.bik.Frames() ? frame : 1;
    v.due = NowMs();
}

void OwnVideoApi::BinkNextFrame(h3::av::VideoHandle h) {
    auto it = open_.find(h);
    if (it == open_.end()) return;
    OwnVideo& v = *it->second;
    v.frameNum = v.frameNum >= v.bik.Frames() ? 1 : v.frameNum + 1;
    v.Advance();
}

void OwnVideoApi::BinkGetSummary(h3::av::VideoHandle h) {
    auto it = open_.find(h);
    if (it == open_.end()) return;
    const OwnVideo& v = *it->second;
    summary = BinkSummary{};
    summary.width = v.bik.Width();
    summary.height = v.bik.Height();
    summary.totalFrames = v.bik.Frames();
    summary.totalPlayedFrames = v.frameNum;
    summary.frameRate = summary.fileFrameRate = uint32_t(std::lround(double(kMsPerSecond) / v.bik.FrameMs()));
    summary.frameRateDiv = summary.fileFrameRateDiv = 1;
}

int32_t OwnVideoApi::BinkWait(h3::av::VideoHandle h) {
    auto it = open_.find(h);
    if (it == open_.end()) return 1;
    return it->second->paused || NowMs() < it->second->due ? 1 : 0;
}

int32_t OwnVideoApi::BinkGetRects(h3::av::VideoHandle h, uint32_t) { return open_.count(h) ? 1 : 0; }

}  // namespace app
