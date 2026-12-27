#pragma once
// RIFF WAVE sound files as the game's sound archives (Heroes3.snd, h3ab_ahd.snd) hold them, decoded to 16-bit PCM for
// the x64 build's own mixer (app/av_own.h; the x86 build hands the files to mss32.dll). The archives hold IMA ADPCM
// (format 0x11, mono and stereo, the 4-bit Microsoft block layout) and 8-bit PCM; 16-bit PCM is read too. Written
// from the public format descriptions (Microsoft's RIFF WAVE and IMA ADPCM specifications).
#include <cstddef>
#include <cstdint>
#include <vector>

namespace app::media {

struct PcmSound {
    uint32_t rate = 0;
    int channels = 0;
    std::vector<int16_t> samples;  // interleaved
    size_t Frames() const { return channels ? samples.size() / size_t(channels) : 0; }
};

// false: not a WAVE file, or a format other than PCM (8 / 16 bits) and IMA ADPCM, or no data.
bool DecodeWav(const uint8_t* data, size_t size, PcmSound& out);

}  // namespace app::media
