// The platform's sound on Windows (audio.h): waveOut for the output (winmm: no COM, no device enumeration, one call
// to open; 20 ms buffers, a few queued), Media Foundation's source reader for the music (part of Windows: the ID3
// tags, VBR files and seeking).
#include "app/platform/audio.h"

#include <atomic>
#include <thread>

#include "app/win.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mmsystem.h>

namespace app::platform {

namespace {

constexpr uint32_t kBufferMs = 20, kMsPerSecond = 1000;
constexpr int kBuffers = 4;
constexpr WORD kSampleBits = 16;
constexpr DWORD kWaitMs = 100;
constexpr LONGLONG kHundredNsPerMs = 10000;  // Media Foundation's time unit is 100 ns
constexpr UINT32 kMaxChannels = 2;

template <class T>
void SafeRelease(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

std::wstring Widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(size_t(n > 0 ? n : 1), L'\0');
    if (n > 0) MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, w.data(), n);
    w.resize(wcslen(w.c_str()));
    return w;
}

class WaveOut : public AudioOutput {
public:
    ~WaveOut() override { Close(); }

    bool Open(uint32_t rate, int channels, Fill fill) override {
        Close();
        WAVEFORMATEX wf{};
        wf.wFormatTag = WAVE_FORMAT_PCM;
        wf.nChannels = WORD(channels);
        wf.nSamplesPerSec = rate;
        wf.wBitsPerSample = kSampleBits;
        wf.nBlockAlign = WORD(channels * sizeof(int16_t));
        wf.nAvgBytesPerSec = rate * wf.nBlockAlign;
        event_ = CreateEventA(nullptr, FALSE, FALSE, nullptr);
        if (waveOutOpen(&out_, WAVE_MAPPER, &wf, DWORD_PTR(event_), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
            CloseHandle(event_);
            event_ = nullptr;
            out_ = nullptr;
            return false;
        }
        fill_ = std::move(fill);
        frames_ = rate * kBufferMs / kMsPerSecond;
        channels_ = channels;
        stop_ = false;
        thread_ = std::thread([this] { Loop(); });
        return true;
    }

    void Close() override {
        if (!out_) return;
        stop_ = true;
        SetEvent(event_);
        if (thread_.joinable()) thread_.join();
        waveOutClose(out_);
        out_ = nullptr;
        CloseHandle(event_);
        event_ = nullptr;
    }

private:
    void Loop() {
        std::vector<std::vector<int16_t>> data(kBuffers, std::vector<int16_t>(size_t(frames_) * size_t(channels_)));
        WAVEHDR hdr[kBuffers] = {};
        auto submit = [&](WAVEHDR& h, std::vector<int16_t>& d) {
            fill_(d.data(), frames_);
            waveOutWrite(out_, &h, sizeof(WAVEHDR));
        };
        for (int i = 0; i < kBuffers; ++i) {
            hdr[i].lpData = reinterpret_cast<LPSTR>(data[size_t(i)].data());
            hdr[i].dwBufferLength = DWORD(data[size_t(i)].size() * sizeof(int16_t));
            waveOutPrepareHeader(out_, &hdr[i], sizeof(WAVEHDR));
            submit(hdr[i], data[size_t(i)]);
        }
        while (!stop_) {
            WaitForSingleObject(event_, kWaitMs);
            for (int i = 0; i < kBuffers && !stop_; ++i)
                if (hdr[i].dwFlags & WHDR_DONE) submit(hdr[i], data[size_t(i)]);
        }
        waveOutReset(out_);
        for (WAVEHDR& h : hdr) waveOutUnprepareHeader(out_, &h, sizeof(WAVEHDR));
    }

    HWAVEOUT out_ = nullptr;
    HANDLE event_ = nullptr;
    Fill fill_;
    uint32_t frames_ = 0;
    int channels_ = 0;
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

class MfThread : public MusicThread {
public:
    MfThread() {
        com_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        mf_ = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    }
    ~MfThread() override {
        if (mf_) MFShutdown();
        if (com_) CoUninitialize();
    }

private:
    bool com_ = false, mf_ = false;
};

class MfDecoder : public MusicDecoder {
public:
    ~MfDecoder() override { SafeRelease(reader_); }

    bool Open(const std::string& path) override {
        SafeRelease(reader_);
        if (FAILED(MFCreateSourceReaderFromURL(Widen(path).c_str(), nullptr, &reader_))) return false;
        reader_->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        reader_->SetStreamSelection(kAudio, TRUE);
        IMFMediaType* want = nullptr;
        bool ok = SUCCEEDED(MFCreateMediaType(&want));
        if (ok) {
            want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
            want->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, kSampleBits);
            ok = SUCCEEDED(reader_->SetCurrentMediaType(kAudio, nullptr, want));
        }
        SafeRelease(want);
        IMFMediaType* got = nullptr;
        UINT32 rate = 0, channels = 0;
        if (ok && SUCCEEDED(reader_->GetCurrentMediaType(kAudio, &got))) {
            got->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
            got->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
        }
        SafeRelease(got);
        if (!ok || !rate || !channels || channels > kMaxChannels) {
            SafeRelease(reader_);
            return false;
        }
        rate_ = rate;
        channels_ = int(channels);
        return true;
    }
    uint32_t Rate() const override { return rate_; }
    int Channels() const override { return channels_; }

    Read Next(std::vector<int16_t>& out) override {
        if (!reader_) return Read::kError;
        DWORD flags = 0;
        IMFSample* sample = nullptr;
        if (FAILED(reader_->ReadSample(kAudio, 0, nullptr, &flags, nullptr, &sample))) return Read::kError;
        if (sample) {
            IMFMediaBuffer* buf = nullptr;
            if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf))) {
                BYTE* p = nullptr;
                DWORD len = 0;
                if (SUCCEEDED(buf->Lock(&p, nullptr, &len))) {
                    const int16_t* pcm = reinterpret_cast<const int16_t*>(p);
                    out.insert(out.end(), pcm, pcm + len / sizeof(int16_t));
                    buf->Unlock();
                }
                SafeRelease(buf);
            }
            SafeRelease(sample);
        }
        return (flags & MF_SOURCE_READERF_ENDOFSTREAM) ? Read::kEnd : Read::kData;
    }

    bool Seek(int64_t ms) override {
        if (!reader_) return false;
        PROPVARIANT at;
        PropVariantInit(&at);
        at.vt = VT_I8;
        at.hVal.QuadPart = ms * kHundredNsPerMs;
        return SUCCEEDED(reader_->SetCurrentPosition(GUID_NULL, at));
    }

private:
    static constexpr DWORD kAudio = DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    IMFSourceReader* reader_ = nullptr;
    uint32_t rate_ = 0;
    int channels_ = 0;
};

}  // namespace

std::unique_ptr<AudioOutput> CreateAudioOutput() { return std::make_unique<WaveOut>(); }
std::unique_ptr<MusicThread> EnterMusicThread() { return std::make_unique<MfThread>(); }
std::unique_ptr<MusicDecoder> CreateMusicDecoder() { return std::make_unique<MfDecoder>(); }

}  // namespace app::platform
