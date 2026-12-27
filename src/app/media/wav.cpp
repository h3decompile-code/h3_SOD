// WAVE files to 16-bit PCM (wav.h).
#include "app/media/wav.h"

#include <algorithm>
#include <cstring>

#include "app/media/codec_util.h"

namespace app::media {

namespace {

constexpr uint16_t kFormatPcm = 1, kFormatImaAdpcm = 0x11;
constexpr size_t kRiffHeader = 12, kChunkHeader = 8, kFmtMinimum = 16;

uint16_t U16(const uint8_t* p) { return ReadLe16(p); }
uint32_t U32(const uint8_t* p) { return ReadLe32(p); }
constexpr size_t kTagBytes = 4;  // a chunk's four-letter name
constexpr size_t kFmtRate = 4, kFmtBlockAlign = 12, kFmtBits = 14, kFmtChannels = 2;  // fmt chunk fields
constexpr int kMaxChannels = 2;
constexpr uint16_t kPcm8Bits = 8, kPcm16Bits = 16, kImaBits = 4;
// IMA ADPCM: a nibble's bits (three magnitude bits, a sign), the step index's range, a block's channel header
// (the first sample as 16 bits, the step index, a reserved byte), 4-byte groups of 8 samples.
constexpr uint32_t kNibbleBit0 = 1, kNibbleBit1 = 2, kNibbleBit2 = 4, kNibbleSign = 8, kNibbleMagnitude = 7;
constexpr int kNibbleBits = 4, kNibbleMask = 15;
constexpr int kStepShift0 = 3, kStepShift1 = 2, kStepShift2 = 1;
constexpr int32_t kMaxIndex = 88, kSampleMax = 32767, kSampleMin = -32768;
constexpr size_t kChannelHeader = 4, kHeaderIndexByte = 2, kGroupBytes = 4, kGroupSamples = 8;

// The IMA ADPCM step sizes and the step index changes by the nibble's magnitude.
constexpr int16_t kStep[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
    544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
    9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
constexpr int8_t kIndexChange[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

struct ImaChannel {
    int32_t predictor = 0;
    int32_t index = 0;
    int16_t Next(uint32_t nibble) {
        const int32_t step = kStep[index];
        int32_t diff = step >> kStepShift0;
        if (nibble & kNibbleBit0) diff += step >> kStepShift1;
        if (nibble & kNibbleBit1) diff += step >> kStepShift2;
        if (nibble & kNibbleBit2) diff += step;
        predictor += (nibble & kNibbleSign) ? -diff : diff;
        predictor = std::clamp(predictor, kSampleMin, kSampleMax);
        index = std::clamp(index + kIndexChange[nibble & kNibbleMagnitude], int32_t(0), kMaxIndex);
        return int16_t(predictor);
    }
};

// Microsoft's IMA ADPCM blocks: per channel a header (the first sample, the step index, a reserved byte), then
// groups of 4 bytes per channel in turn, each 8 samples, the low nibble first.
bool DecodeIma(const uint8_t* p, size_t size, int channels, size_t blockAlign, std::vector<int16_t>& out) {
    const size_t header = kChannelHeader * size_t(channels);
    if (blockAlign <= header) return false;
    const size_t groups = (blockAlign - header) / (kGroupBytes * size_t(channels));
    for (size_t at = 0; at + header <= size; at += blockAlign) {
        const size_t block = size - at < blockAlign ? size - at : blockAlign;
        const uint8_t* b = p + at;
        ImaChannel ch[kMaxChannels];
        for (int c = 0; c < channels; ++c) {
            const uint8_t* h = b + kChannelHeader * size_t(c);
            ch[c].predictor = int16_t(U16(h));
            ch[c].index = std::min<int32_t>(h[kHeaderIndexByte], kMaxIndex);
            out.push_back(int16_t(ch[c].predictor));
        }
        const size_t base = out.size();
        const size_t blockGroups = (block - header) / (kGroupBytes * size_t(channels));
        if (blockGroups > groups) return false;
        out.resize(base + blockGroups * kGroupSamples * size_t(channels));
        for (size_t g = 0; g < blockGroups; ++g)
            for (int c = 0; c < channels; ++c) {
                const uint8_t* d = b + header + (g * size_t(channels) + size_t(c)) * kGroupBytes;
                for (size_t i = 0; i < kGroupSamples; ++i) {
                    const uint32_t nibble = (d[i / 2] >> ((i % 2) * kNibbleBits)) & kNibbleMask;  // the low nibble first
                    out[base + (g * kGroupSamples + i) * size_t(channels) + size_t(c)] = ch[c].Next(nibble);
                }
            }
    }
    return true;
}

}  // namespace

bool DecodeWav(const uint8_t* data, size_t size, PcmSound& out) {
    out = PcmSound();
    constexpr size_t kFormOffset = 8;
    if (size < kRiffHeader || std::memcmp(data, "RIFF", kTagBytes) != 0 ||
        std::memcmp(data + kFormOffset, "WAVE", kTagBytes) != 0)
        return false;
    const uint8_t* fmt = nullptr;
    const uint8_t* body = nullptr;
    size_t fmtSize = 0, bodySize = 0;
    for (size_t at = kRiffHeader; at + kChunkHeader <= size;) {
        const uint32_t len = U32(data + at + kTagBytes);
        const uint8_t* c = data + at + kChunkHeader;
        const size_t avail = size - at - kChunkHeader;
        const size_t n = len < avail ? len : avail;
        if (!std::memcmp(data + at, "fmt ", kTagBytes)) {
            fmt = c;
            fmtSize = n;
        } else if (!std::memcmp(data + at, "data", kTagBytes)) {
            body = c;
            bodySize = n;
        }
        at += kChunkHeader + n + (n & 1);
    }
    if (!fmt || fmtSize < kFmtMinimum || !body) return false;
    const uint16_t format = U16(fmt), channels = U16(fmt + kFmtChannels), blockAlign = U16(fmt + kFmtBlockAlign),
                   bits = U16(fmt + kFmtBits);
    out.rate = U32(fmt + kFmtRate);
    out.channels = channels;
    if (channels < 1 || channels > kMaxChannels || !out.rate) return false;
    if (format == kFormatPcm && bits == kPcm8Bits) {
        out.samples.resize(bodySize);
        for (size_t i = 0; i < bodySize; ++i) out.samples[i] = Pcm8To16(body[i]);
    } else if (format == kFormatPcm && bits == kPcm16Bits) {
        out.samples.resize(bodySize / sizeof(int16_t));
        for (size_t i = 0; i < out.samples.size(); ++i) out.samples[i] = int16_t(U16(body + sizeof(int16_t) * i));
    } else if (format == kFormatImaAdpcm && bits == kImaBits) {
        if (!DecodeIma(body, bodySize, channels, blockAlign, out.samples)) return false;
    } else {
        return false;
    }
    return !out.samples.empty();
}

}  // namespace app::media
