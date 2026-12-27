#pragma once
// Our own Bink 1 video decoder, revision 'b' (the only one in the game's archives: every .bik of Video.vid and
// h3ab_ahd.vid is "BIKb", without audio tracks), for the x64 build, which cannot load the game's 32-bit binkw32.dll
// (x64 blocker N7, decided 2026-11-30; x86 keeps the DLL). Written from the public description of the format (the
// MultimediaWiki "Bink Container" and "Bink Video" pages: the header and frame index, YUV 4:2:0 planes of 8 x 8 blocks,
// the per-row value bundles, the block kinds - skip, run-length pattern fill, intra DCT, motion with residue, motion
// with inter DCT, fill, two-colour pattern, motion copy, raw - and the coefficient coding) and checked frame by frame
// against binkw32.dll on x86 (tests/unit/test_media.cpp). The format's constant tables (the 16 pattern scans, the
// coefficient scan, the quantizer seeds and factors) are the format's own, read off the game's binkw32.dll.
// No code of other decoders is used.
//
// Not supported: the later revisions ('d'..'i': Huffman-coded bundles, alpha planes) and Bink audio - none is in the
// game's data; Open refuses them.
#include <cstdint>
#include <vector>

#include "app/media/bitreader.h"
#include "app/media/codec_util.h"

namespace app::media {

class BinkDecoder {
public:
    static constexpr int kBlockSide = 8, kBlockPixels = kBlockSide * kBlockSide;
    static constexpr int kPlanes = 3;  // luma and two chroma planes
    // The whole .bik (an archive entry). false: not a Bink 'b' file, or audio tracks, or truncated.
    bool Open(std::vector<uint8_t> file);
    bool IsOpen() const { return open_; }

    uint32_t Width() const { return width_; }
    uint32_t Height() const { return height_; }
    uint32_t Frames() const { return frames_; }
    double FrameMs() const { return frameMs_; }

    // Decodes frame `index` (0-based) over the current planes (the frames are deltas of the previous one; the first
    // frame after Open or Reset is the key frame). false: a damaged frame.
    bool DecodeFrame(uint32_t index);
    void Reset();  // the planes black, the next frame the key frame

    // The planes: luma at the block-aligned size, the two chroma planes at half of it (4:2:0). Plane 1 and plane 2
    // are the second and third planes of the stream.
    const uint8_t* Plane(int i) const { return planes_[i].data(); }
    uint32_t Stride(int i) const { return i ? cstride_ : ystride_; }

    // A block's DCT coefficients through the format's inverse transform (public for the tests): put - the 8 x 8
    // result written; add - added to the pixels (both wrap to 8 bits as the format's decoder does).
    static void IdctPut(uint8_t* dst, int32_t stride, const int32_t coeffs[kBlockPixels]);
    static void IdctAdd(uint8_t* dst, int32_t stride, const int32_t coeffs[kBlockPixels]);

private:
    bool DecodePlane(BitReader& br, int plane, bool chroma);

    std::vector<uint8_t> file_;
    bool open_ = false;
    uint32_t width_ = 0, height_ = 0, frames_ = 0;
    double frameMs_ = 0;
    std::vector<uint32_t> offsets_;  // frames + 1 entries (the key-frame bit cleared)
    std::vector<uint8_t> planes_[kPlanes];
    uint32_t ystride_ = 0, yrows_ = 0, cstride_ = 0, crows_ = 0;
    bool first_ = true;  // the next frame decodes as the key frame
};

// The planes into 16-bit pixels (RGB565 when green6, else RGB555) at dst (the picture's top-left pixel, pitch bytes):
// binkw32's YUV to RGB (bink.cpp).
// The whole frame is converted (binkw32's BinkCopyToBuffer without BINKCOPYALL redraws only the areas it marks as
// changed; its picture differs from a full copy in rare stale pixels).
void BinkToRgb32(const BinkDecoder& d, uint8_t* dst, int32_t pitch);
void BinkToRgb16(const BinkDecoder& d, uint8_t* dst, int32_t pitch, bool green6);
// The same as 24-bit pixels (blue, green, red bytes).
void BinkToRgb24(const BinkDecoder& d, uint8_t* dst, int32_t pitch);

}  // namespace app::media
