// Our own Smacker and Bink decoders (src/app/media, the x64 build's video): on x86 frame by frame against the game's
// smackw32.dll / binkw32.dll (loaded from the game folder, read only), on both builds against checksums of the first
// frames recorded from that comparison. H3_MEDIA_PRINT=1 prints the checksums (to record them again).
#include <algorithm>
#include <cstdio>
#include <map>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <type_traits>
#include <vector>

#include "app/media/bink.h"
#include "app/media/smacker.h"
#include "app/media/wav.h"
#include "h3/res/snd.h"
#include "h3/res/vid.h"
#include "test.h"

#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <msacm.h>

using app::media::BinkDecoder;
using app::media::SmackerDecoder;

namespace {

std::string VideoArchive() { return test::OriginalDir() + "/Data/VIDEO.VID"; }

// An entry of the archive: its bytes (to the next entry) and its offset.
bool ReadEntry(const char* name, std::vector<uint8_t>& out, uint32_t& offset) {
    h3::res::VidArchive vid;
    if (!vid.Open(VideoArchive())) return false;
    for (size_t i = 0; i < vid.Entries().size(); ++i) {
        if (_stricmp(vid.Entries()[i].name, name) != 0) continue;
        uint64_t b = 0, e = 0;
        if (!vid.Range(i, b, e)) return false;
        std::FILE* f = std::fopen(VideoArchive().c_str(), "rb");
        if (!f) return false;
        out.resize(size_t(e - b));
        _fseeki64(f, int64_t(b), SEEK_SET);
        const size_t got = std::fread(out.data(), 1, out.size(), f);
        std::fclose(f);
        offset = uint32_t(b);
        return got == out.size();
    }
    return false;
}

uint32_t Crc32(const void* data, size_t size, uint32_t crc = 0) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    crc = ~crc;
    for (size_t i = 0; i < size; ++i) {
        crc ^= p[i];
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
    }
    return ~crc;
}

bool Print() {
    const char* e = std::getenv("H3_MEDIA_PRINT");
    return e && e[0] == '1';
}

// Our frames 0..n-1 as RGB565 (the buffer the game's screen gets), each one's checksum chained.
uint32_t SmackerChecksum(SmackerDecoder& d, uint32_t n) {
    std::vector<uint8_t> rgb(size_t(d.Width()) * d.Height() * 2);
    uint32_t crc = 0;
    for (uint32_t f = 0; f < n && f < d.Frames(); ++f) {
        d.DecodeFrame(f, 0);
        app::media::SmackerToRgb16(d, rgb.data(), int32_t(d.Width() * 2), true, true);
        crc = Crc32(rgb.data(), rgb.size(), crc);
    }
    return crc;
}
uint32_t BinkChecksum(BinkDecoder& d, uint32_t n) {
    std::vector<uint8_t> rgb(size_t(d.Width()) * d.Height() * 2);
    uint32_t crc = 0;
    for (uint32_t f = 0; f < n && f < d.Frames(); ++f) {
        d.DecodeFrame(f);
        app::media::BinkToRgb16(d, rgb.data(), int32_t(d.Width() * 2), true);
        crc = Crc32(rgb.data(), rgb.size(), crc);
    }
    return crc;
}

struct Recorded {
    const char* name;
    uint32_t frames;
    uint32_t crc;
};
// Recorded on x86 from our decoders where Media_SmackerVsDll / Media_BinkVsDll show them bit-exact with the DLLs
// (every frame of these videos): the x64 build must give the same pictures.
constexpr Recorded kSmackerRecorded[] = {
    {"3DOLOGO.SMK", 8, 0xfaaa027f},
    {"HSLOOP.SMK", 8, 0xf879eb22},
    {"CREDITS.SMK", 8, 0xdb260fd3},
    {"PGTRNLFT.SMK", 8, 0x5e6c73c1},
};
constexpr Recorded kBinkRecorded[] = {
    {"TAVERN.BIK", 8, 0x352a55ec},
    {"LBSTART.BIK", 8, 0xe44b88af},
    {"Birth.bik", 8, 0x5888a678},
    {"credits.bik", 8, 0x9dc94d16},
};

}  // namespace

TEST(Media_SmackerChecksums) {
    std::vector<uint8_t> file;
    uint32_t offset = 0;
    if (!ReadEntry(kSmackerRecorded[0].name, file, offset)) SKIP("no " + VideoArchive());
    for (const Recorded& r : kSmackerRecorded) {
        if (!ReadEntry(r.name, file, offset)) {
            test::Fail(__FILE__, __LINE__, std::string("no entry ") + r.name);
            continue;
        }
        SmackerDecoder d;
        CHECK(d.Open(file));
        const uint32_t crc = SmackerChecksum(d, r.frames);
        if (Print()) std::printf("    {\"%s\", %u, 0x%08x},\n", r.name, r.frames, crc);
        CHECK_EQ(crc, r.crc);
    }
}

TEST(Media_BinkChecksums) {
    std::vector<uint8_t> file;
    uint32_t offset = 0;
    if (!ReadEntry(kBinkRecorded[0].name, file, offset)) SKIP("no " + VideoArchive());
    for (const Recorded& r : kBinkRecorded) {
        if (!ReadEntry(r.name, file, offset)) {
            test::Fail(__FILE__, __LINE__, std::string("no entry ") + r.name);
            continue;
        }
        BinkDecoder d;
        CHECK(d.Open(file));
        const uint32_t crc = BinkChecksum(d, r.frames);
        if (Print()) std::printf("    {\"%s\", %u, 0x%08x},\n", r.name, r.frames, crc);
        CHECK_EQ(crc, r.crc);
    }
}

TEST(Media_SmackerHeader) {
    std::vector<uint8_t> file;
    uint32_t offset = 0;
    if (!ReadEntry("HSLOOP.SMK", file, offset)) SKIP("no " + VideoArchive());
    SmackerDecoder d;
    CHECK(d.Open(file));
    CHECK_EQ(d.Width(), 800u);
    CHECK_EQ(d.Height(), 600u);
    CHECK(d.HasRingFrame());
    CHECK(d.FrameMs() > 99.9 && d.FrameMs() < 100.1);
    CHECK(d.Track(0).present && d.Track(0).compressed && d.Track(0).bits16 && d.Track(0).stereo);
    CHECK_EQ(d.Track(0).rate, 22050u);
    // The audio of the first frames: decoded, stereo, and continuous across the chunk boundary (a wrong first-sample
    // byte order shows as a jump there).
    CHECK(d.DecodeFrame(0, 1));
    const std::vector<int16_t> a0 = d.Audio(0);
    CHECK(!a0.empty() && a0.size() % 2 == 0);
    CHECK(d.DecodeFrame(1, 1));
    const std::vector<int16_t>& a1 = d.Audio(0);
    if (!a0.empty() && !a1.empty()) {
        const int jump = std::abs(int(a1[0]) - int(a0[a0.size() - 2]));
        if (Print()) std::printf("    audio %zu + %zu samples, jump %d\n", a0.size(), a1.size(), jump);
        CHECK(jump < 4096);
    }
    // A damaged file is refused, not read past.
    std::vector<uint8_t> cut(file.begin(), file.begin() + 200);
    CHECK(!d.Open(cut));
}

TEST(Media_BinkIdct) {
    // A lone DC coefficient fills the block evenly: (dc * 2^8 + 0x7f) >> 8 = dc... per the transform's scale.
    int32_t c[64] = {};
    c[0] = 100 << 3;
    uint8_t px[64] = {};
    BinkDecoder::IdctPut(px, 8, c);
    for (uint8_t p : px) CHECK_EQ(p, px[0]);
    uint8_t add[64];
    std::memset(add, 10, sizeof add);
    BinkDecoder::IdctAdd(add, 8, c);
    CHECK_EQ(int(add[0]), (10 + px[0]) & 0xff);
}

// The game's sounds (Heroes3.snd: IMA ADPCM mono / stereo, 8-bit PCM) through our WAVE decoder, against Windows' own
// ACM codecs (the IMA ADPCM one, msacm32) decoding the same files to 16-bit PCM: sample for sample.
TEST(Media_WavVsAcm) {
    h3::res::SndArchive snd;
    if (!snd.Open(test::OriginalDir() + "/Data/Heroes3.snd")) SKIP("no Heroes3.snd");
    std::vector<uint8_t> file;
    int decoded = 0, compared = 0, riff = 0;
    for (size_t e = 0; e < snd.Entries().size(); ++e) {
        if (!snd.Read(e, file) || file.size() < 12 || std::memcmp(file.data(), "RIFF", 4) != 0) continue;
        ++riff;
        app::media::PcmSound pcm;
        if (!app::media::DecodeWav(file.data(), file.size(), pcm)) continue;
        ++decoded;
        if (!test::Full() && e % 16) continue;
        // The fmt and data chunks for the ACM.
        const uint8_t* fmt = nullptr;
        const uint8_t* body = nullptr;
        uint32_t fmtSize = 0, bodySize = 0;
        for (size_t at = 12; at + 8 <= file.size();) {
            const uint32_t len = uint32_t(file[at + 4] | file[at + 5] << 8 | file[at + 6] << 16 | file[at + 7] << 24);
            const uint32_t n = uint32_t(std::min<size_t>(len, file.size() - at - 8));
            if (!std::memcmp(&file[at], "fmt ", 4)) fmt = &file[at + 8], fmtSize = n;
            if (!std::memcmp(&file[at], "data", 4)) body = &file[at + 8], bodySize = n;
            at += 8 + n + (n & 1);
        }
        if (!fmt || !body) continue;
        std::vector<uint8_t> src(std::max<size_t>(fmtSize, sizeof(WAVEFORMATEX)), 0);
        std::memcpy(src.data(), fmt, fmtSize);
        WAVEFORMATEX* sf = reinterpret_cast<WAVEFORMATEX*>(src.data());
        if (fmtSize < sizeof(WAVEFORMATEX)) sf->cbSize = 0;
        WAVEFORMATEX df{};
        df.wFormatTag = WAVE_FORMAT_PCM;
        df.nChannels = sf->nChannels;
        df.nSamplesPerSec = sf->nSamplesPerSec;
        df.wBitsPerSample = 16;
        df.nBlockAlign = WORD(2 * df.nChannels);
        df.nAvgBytesPerSec = df.nSamplesPerSec * df.nBlockAlign;
        HACMSTREAM as = nullptr;
        if (acmStreamOpen(&as, nullptr, sf, &df, nullptr, 0, 0, ACM_STREAMOPENF_NONREALTIME)) continue;
        // Whole blocks only (the ACM leaves a partial last block out).
        const uint32_t whole = sf->nBlockAlign > 1 ? bodySize / sf->nBlockAlign * sf->nBlockAlign : bodySize;
        DWORD outSize = 0;
        acmStreamSize(as, whole, &outSize, ACM_STREAMSIZEF_SOURCE);
        std::vector<uint8_t> in(body, body + whole), out(outSize + 16);
        ACMSTREAMHEADER hdr{};
        hdr.cbStruct = sizeof hdr;
        hdr.pbSrc = in.data();
        hdr.cbSrcLength = whole;
        hdr.pbDst = out.data();
        hdr.cbDstLength = DWORD(out.size());
        acmStreamPrepareHeader(as, &hdr, 0);
        acmStreamConvert(as, &hdr, ACM_STREAMCONVERTF_BLOCKALIGN | ACM_STREAMCONVERTF_START | ACM_STREAMCONVERTF_END);
        const size_t samples = hdr.cbDstLengthUsed / 2;
        acmStreamUnprepareHeader(as, &hdr, 0);
        acmStreamClose(as, 0);
        ++compared;
        if (samples > pcm.samples.size() ||
            std::memcmp(out.data(), pcm.samples.data(), samples * 2) != 0) {
            test::Fail(__FILE__, __LINE__, std::string("sound ") + snd.Entries()[e].name + " differs from the ACM");
        }
    }
    if (Print()) std::printf("    %d RIFF sounds, %d decoded, %d compared with the ACM\n", riff, decoded, compared);
    CHECK_EQ(decoded, riff);
    CHECK(compared > 0);
}

#if defined(_M_IX86)
namespace {

// The game's libraries (stdcall exports), as app/av_dlls.cpp binds them.
struct Rad {
    HMODULE smack = nullptr, bink = nullptr;
    uint32_t(__stdcall* SmackOpen)(const char*, uint32_t, uint32_t) = nullptr;
    void(__stdcall* SmackClose)(uint32_t) = nullptr;
    uint32_t(__stdcall* SmackDoFrame)(uint32_t) = nullptr;
    void(__stdcall* SmackNextFrame)(uint32_t) = nullptr;
    void(__stdcall* SmackToBuffer)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, void*, uint32_t) = nullptr;
    uint32_t(__stdcall* BinkOpen)(const char*, uint32_t) = nullptr;
    void(__stdcall* BinkClose)(uint32_t) = nullptr;
    int32_t(__stdcall* BinkDoFrame)(uint32_t) = nullptr;
    void(__stdcall* BinkNextFrame)(uint32_t) = nullptr;
    int32_t(__stdcall* BinkCopyToBuffer)(uint32_t, void*, int32_t, uint32_t, uint32_t, uint32_t, uint32_t) = nullptr;
    bool Load() {
        const std::string dir = test::OriginalDir() + "\\";
        smack = LoadLibraryExA((dir + "SMACKW32.DLL").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        bink = LoadLibraryExA((dir + "BINKW32.DLL").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!smack || !bink) return false;
        auto bind = [](HMODULE m, const char* n, auto& to) {
            to = reinterpret_cast<std::remove_reference_t<decltype(to)>>(GetProcAddress(m, n));
            return to != nullptr;
        };
        return bind(smack, "_SmackOpen@12", SmackOpen) && bind(smack, "_SmackClose@4", SmackClose) &&
               bind(smack, "_SmackDoFrame@4", SmackDoFrame) && bind(smack, "_SmackNextFrame@4", SmackNextFrame) &&
               bind(smack, "_SmackToBuffer@28", SmackToBuffer) && bind(bink, "_BinkOpen@8", BinkOpen) &&
               bind(bink, "_BinkClose@4", BinkClose) && bind(bink, "_BinkDoFrame@4", BinkDoFrame) &&
               bind(bink, "_BinkNextFrame@4", BinkNextFrame) && bind(bink, "_BinkCopyToBuffer@28", BinkCopyToBuffer);
    }
    // BinkClose (binkw32 0x10005e40) waits for the video's own thread only when it already runs (state 2 at +0x210); one
    // BinkOpen has just made (state 1) is left alone, wakes up in the freed video and calls its zeroed pointer +0x104:
    // c0000005 at address 0 in half the runs on a busy machine. So the thread is let in first.
    void CloseBink(uint32_t bnk) const {
        constexpr uint32_t kThreadState = 0x210, kThreadCreated = 1;
        const volatile uint32_t* state = reinterpret_cast<const volatile uint32_t*>(uintptr_t(bnk) + kThreadState);
        while (*state == kThreadCreated) Sleep(1);
        BinkClose(bnk);
    }
    // The DLLs stay loaded: that thread may still be on its last instructions after BinkClose.
};

// The archive opened as the game opens it, at the entry.
HANDLE OpenAt(uint32_t offset) {
    HANDLE h = CreateFileA(VideoArchive().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) SetFilePointer(h, LONG(offset), nullptr, FILE_BEGIN);
    return h;
}

constexpr uint32_t kSmackFileHandle = 0x1000, kSmackBuffer565 = 0xc0000000u, kBinkFileHandle = 0x08000000u;
// This binkw32's surface types: 3 RGB565 (4 is a 6-5-5 layout), 9 YV12; BINKCOPYALL redraws the whole frame.
constexpr uint32_t kBinkSurface565 = 3, kBinkSurfaceYv12 = 9, kBinkCopyAll = 0x04000000u;

const char* const kSmackerNames[] = {"3DOLOGO.SMK", "HSLOOP.SMK", "CREDITS.SMK", "PGTRNLFT.SMK", "PGTRNRGH.SMK",
                                     "ProgressBar.smk", "BukaLogo.smk"};
const char* const kBinkNames[] = {"TAVERN.BIK", "LBSTART.BIK", "Birth.bik", "credits.bik", "WIN3.BIK",
                                  "defendall.bik", "LOSECSTL.BIK", "unholy.bik"};

uint32_t FramesToCompare(uint32_t frames) {
    const uint32_t n = test::Full() ? frames : 40;
    return n < frames ? n : frames;
}

}  // namespace

TEST(Media_SmackerVsDll) {
    Rad rad;
    if (!rad.Load()) SKIP("no SMACKW32.DLL / BINKW32.DLL in " + test::OriginalDir());
    for (const char* name : kSmackerNames) {
        std::vector<uint8_t> file;
        uint32_t offset = 0;
        if (!ReadEntry(name, file, offset)) continue;  // another language's archive
        SmackerDecoder d;
        CHECK(d.Open(file));
        HANDLE h = OpenAt(offset);
        const uint32_t smk = rad.SmackOpen(static_cast<const char*>(h), kSmackFileHandle, 0);
        CHECK(smk != 0);
        if (!smk) {
            CloseHandle(h);
            continue;
        }
        const uint32_t w = d.Width(), ht = d.Height();
        std::vector<uint16_t> theirs(size_t(w) * ht, 0x1234), ours(size_t(w) * ht, 0x1234);
        rad.SmackToBuffer(smk, 0, 0, w * 2, ht, theirs.data(), kSmackBuffer565);
        // Past the end (the full run): the ring frame back into frame 0, then on.
        const uint32_t n = FramesToCompare(d.Frames()) + (test::Full() && d.HasRingFrame() ? 3 : 0);
        int bad = 0;
        for (uint32_t f = 0; f < n; ++f) {
            rad.SmackDoFrame(smk);
            const uint32_t stored = f < d.Frames() ? f : f == d.Frames() ? d.Frames() : f - d.Frames();
            CHECK(d.DecodeFrame(stored, 0));
            app::media::SmackerToRgb16(d, reinterpret_cast<uint8_t*>(ours.data()), int32_t(w * 2), true, true);
            size_t diff = 0, first = 0;
            for (size_t i = 0; i < ours.size(); ++i)
                if (ours[i] != theirs[i] && !diff++) first = i;
            if (diff) {
                if (bad++ < 3)
                    std::printf("    %s frame %u: %zu pixels differ, first at (%zu, %zu): ours %04x dll %04x\n", name,
                                f, diff, first % w, first / w, ours[first], theirs[first]);
            }
            rad.SmackNextFrame(smk);
        }
        if (bad) test::Fail(__FILE__, __LINE__, std::string(name) + ": " + std::to_string(bad) + " frames differ");
        rad.SmackClose(smk);
        CloseHandle(h);
    }
}

// The decoded planes against binkw32's own (its YV12 output: the luma, then the third and the second plane), and our
// RGB565 of them against its RGB565 (BINKCOPYALL: the whole frame; without it the DLL redraws only the areas it marks
// as changed). The planes are bit-exact except where binkw32's floating-point inverse DCT rounds a pixel the other way
// than the format's integer one (ours): a few pixels of detailed blocks, +-1 (defendall.bik).
TEST(Media_BinkVsDll) {
    Rad rad;
    if (!rad.Load()) SKIP("no SMACKW32.DLL / BINKW32.DLL in " + test::OriginalDir());
    for (const char* name : kBinkNames) {
        std::vector<uint8_t> file;
        uint32_t offset = 0;
        if (!ReadEntry(name, file, offset)) continue;
        BinkDecoder d;
        CHECK(d.Open(file));
        HANDLE h = OpenAt(offset);
        const uint32_t bnk = rad.BinkOpen(static_cast<const char*>(h), kBinkFileHandle);
        CHECK(bnk != 0);
        if (!bnk) {
            CloseHandle(h);
            continue;
        }
        const uint32_t w = d.Width(), ht = d.Height(), cw = w / 2, ch = ht / 2;
        const bool floatIdct = !std::strcmp(name, "defendall.bik");
        std::vector<uint8_t> yv12(size_t(w) * ht * 2);
        std::vector<uint16_t> theirs(size_t(w) * ht), ours(size_t(w) * ht);
        const uint32_t n = FramesToCompare(d.Frames());
        int inexact = 0, colourBad = 0, worst = 0;
        size_t worstCount = 0;
        for (uint32_t f = 0; f < n; ++f) {
            rad.BinkDoFrame(bnk);
            CHECK(d.DecodeFrame(f));
            rad.BinkCopyToBuffer(bnk, yv12.data(), int32_t(w), ht, 0, 0, kBinkSurfaceYv12);
            const uint8_t* planes[3] = {yv12.data(), yv12.data() + size_t(w) * ht + size_t(cw) * ch,
                                        yv12.data() + size_t(w) * ht};
            size_t count = 0;
            int maxd = 0;
            for (int p = 0; p < 3; ++p) {
                const uint32_t pw = p ? cw : w, ph = p ? ch : ht;
                for (uint32_t y = 0; y < ph; ++y)
                    for (uint32_t x = 0; x < pw; ++x) {
                        const int dv = std::abs(int(planes[p][y * pw + x]) - int(d.Plane(p)[y * d.Stride(p) + x]));
                        if (dv) ++count, maxd = std::max(maxd, dv);
                    }
            }
            if (count) ++inexact;
            worst = std::max(worst, maxd);
            worstCount = std::max(worstCount, count);
            if (!count) {
                rad.BinkCopyToBuffer(bnk, theirs.data(), int32_t(w * 2), ht, 0, 0, kBinkSurface565 | kBinkCopyAll);
                app::media::BinkToRgb16(d, reinterpret_cast<uint8_t*>(ours.data()), int32_t(w * 2), true);
                if (ours != theirs && colourBad++ < 3) {
                    size_t i = 0;
                    while (ours[i] == theirs[i]) ++i;
                    std::printf("    %s frame %u: RGB565 differs at (%zu, %zu): ours %04x dll %04x\n", name, f, i % w,
                                i / w, ours[i], theirs[i]);
                }
            }
            rad.BinkNextFrame(bnk);
        }
        if (Print())
            std::printf("    %s: %u frames, %d with plane differences (at most %zu pixels, by %d), %d colour\n", name, n,
                        inexact, worstCount, worst, colourBad);
        if (floatIdct) {
            CHECK(worst <= 2);
            CHECK(worstCount < size_t(w) * ht / 50);
        } else if (inexact) {
            test::Fail(__FILE__, __LINE__, std::string(name) + ": " + std::to_string(inexact) + " frames' planes differ");
        }
        if (colourBad) test::Fail(__FILE__, __LINE__, std::string(name) + ": RGB565 differs");
        rad.CloseBink(bnk);
        CloseHandle(h);
    }
}
#endif

// The mod line's stand-in for the disc's video archive (VideoSet::DiscFallbackPath, opened by h3_game's Av as slot 0):
// the first existing of the three places, its entries found after Video.vid's, and the path kept for the playback
// hosts (RadVideoApi::Seek, OwnVideoApi::ReadTrack read the stream from VidArchive::Path).
TEST(Media_DiscVideoFallback) {
    namespace fs = std::filesystem;
    const fs::path game = fs::temp_directory_path() / test::TempName("h3_disc_vid");
    std::error_code ec;
    fs::remove_all(game, ec);
    fs::create_directories(game / "data", ec);
    CHECK(h3::res::VideoSet::DiscFallbackPath(game.string()).empty());
    // A crafted archive: two entries, the second a campaign prologue a CD install's Video.vid lacks.
    auto write = [](const fs::path& p, const char* second) {
        std::FILE* f = std::fopen(p.string().c_str(), "wb");
        if (!f) return false;
        const uint32_t count = 2;
        h3::res::VidEntry e[2] = {};
        std::strcpy(e[0].name, "Credits.smk");
        std::strcpy(e[1].name, second);
        e[0].offset = 4 + sizeof e;
        e[1].offset = e[0].offset + 8;
        std::fwrite(&count, 4, 1, f);
        std::fwrite(e, sizeof e, 1, f);
        std::fwrite("SMK2....SMK2tail", 1, 16, f);
        std::fclose(f);
        return true;
    };
    CHECK(write(game / "data" / "heroes3.vid", "Good1A.smk"));
    CHECK(h3::res::VideoSet::DiscFallbackPath(game.string()) == (game / "data" / "heroes3.vid").string());
    fs::create_directories(game / "_HD3_Data" / "CD Data" / "data", ec);
    CHECK(write(game / "_HD3_Data" / "CD Data" / "data" / "heroes3.vid", "Evil1A.smk"));
    const std::string hd = h3::res::VideoSet::DiscFallbackPath(game.string() + "\\");
    CHECK(hd == (game / "_HD3_Data" / "CD Data" / "data" / "heroes3.vid").string());
    fs::create_directories(game / "_HD3_Data" / "CD Data" / "heroes3" / "data", ec);
    CHECK(write(game / "_HD3_Data" / "CD Data" / "heroes3" / "data" / "heroes3.vid", "Good2A.smk"));
    const std::string first = h3::res::VideoSet::DiscFallbackPath(game.string());
    CHECK(first == (game / "_HD3_Data" / "CD Data" / "heroes3" / "data" / "heroes3.vid").string());

    h3::res::VideoSet set;
    CHECK(!set.Open(game.string(), 0));  // no Video.vid: loadAnimHeaders fails
    CHECK(set.OpenDisc(first));
    CHECK(set.Slot(0).Path() == first);
    h3::res::VidHit hit;
    CHECK(set.Find(0, "good2a", ".smk", hit));
    CHECK_EQ(hit.slot, 0);
    CHECK_EQ(hit.index, size_t(1));
    uint64_t b = 0, e = 0;
    CHECK(set.Slot(0).Range(hit.index, b, e));
    CHECK_EQ(e - b, uint64_t(8));
    CHECK(!set.Find(0, "Good1A", ".smk", hit));
    fs::remove_all(game, ec);
}
