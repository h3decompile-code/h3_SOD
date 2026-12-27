#pragma once
// Our own Smacker (SMK2) decoder for the x64 build, which cannot load the game's 32-bit smackw32.dll (x64 blocker N7,
// decided 2026-11-30: own decoders on x64; x86 keeps the DLL). Written from the public description of the format
// (the MultimediaWiki "Smacker" page: header, frame size and type tables, the four Huffman-coded "big trees" with their
// three-entry recent-value caches, the 4x4 block kinds, the palette deltas, the DPCM audio) and checked frame by frame
// against smackw32.dll on x86 (tests/unit/test_media.cpp). No code of other decoders is used.
//
// What the game's videos need: SMK2, 8-bit palettized frames, the ring frame (header flag 1), audio tracks with
// Huffman-coded DPCM (8 / 16 bits, mono / stereo). Not supported (absent from the game's data): SMK4's extra block
// modes, the interlaced / doubled Y flags (the frame is decoded at its stored height), Bink audio in Smacker files.
#include <array>
#include <cstdint>
#include <vector>

#include "app/media/bitreader.h"
#include "app/media/codec_util.h"

namespace app::media {

class SmackerDecoder {
public:
    static constexpr int kAudioTracks = 7;
    static constexpr uint32_t kBlockSide = 4;  // the picture's blocks: 4 x 4 pixels
    struct AudioTrack {
        bool present = false;     // a track with data (the header's rate word, bit 30)
        bool compressed = false;  // Huffman DPCM (bit 31)
        bool stereo = false;      // bit 28
        bool bits16 = false;      // bit 29
        uint32_t rate = 0;        // samples per second (bits 0..23)
    };

    // The whole .smk (an archive entry from its offset to the next one). false: not a Smacker 2 file or truncated.
    bool Open(std::vector<uint8_t> file);
    bool IsOpen() const { return open_; }

    uint32_t Width() const { return width_; }
    uint32_t Height() const { return height_; }
    uint32_t Frames() const { return frames_; }           // the video's frames (the ring frame not counted)
    bool HasRingFrame() const { return (flags_ & 1) != 0; }
    double FrameMs() const { return frameMs_; }            // the frame period from the header's rate
    const AudioTrack& Track(int i) const { return tracks_[size_t(i)]; }

    // Decodes stored frame `index` (0..Frames()-1; Frames() is the ring frame) over the current picture: the palette
    // delta, the audio chunks of the tracks in `audioMask` (bit i: track i), the blocks. false: a damaged frame (the
    // picture keeps what was decoded).
    bool DecodeFrame(uint32_t index, uint32_t audioMask);
    // Back to the state before frame 0 (black picture and palette).
    void Reset();

    const uint8_t* Pixels() const { return pixels_.data(); }  // Width() x Height(), one palette index each
    const std::array<uint8_t, kPaletteBytes>& Palette() const { return palette_; }  // 256 x (r, g, b), 8 bits each
    bool PaletteChanged() const { return paletteChanged_; }
    // The changed area of the last DecodeFrame in pixels: x0 <= x < x1, y0 <= y < y1 (empty when x1 <= x0), and
    // which 4 x 4 blocks it decoded (the skipped ones keep their pixels - also on screen: smackw32 redraws only the
    // decoded blocks, a new palette does not repaint the others).
    int32_t dirtyX0 = 0, dirtyY0 = 0, dirtyX1 = 0, dirtyY1 = 0;
    bool BlockChanged(uint32_t bx, uint32_t by) const { return changed_[size_t(by) * (width_ / kBlockSide) + bx] != 0; }
    // The last DecodeFrame's audio of track i: 16-bit signed samples (8-bit tracks widened), interleaved if stereo.
    const std::vector<int16_t>& Audio(int i) const { return audio_[size_t(i)]; }

    // A Huffman tree of the format: nodes with two children or a leaf value (public for the tests).
    static constexpr int kCacheSlots = 3;
    struct Tree {
        struct Node {
            static constexpr int kChildren = 2;
            int32_t child[kChildren] = {-1, -1};  // -1: a leaf
            uint32_t value = 0;
        };
        std::vector<Node> nodes;  // node 0 is the root; empty: every code is the value 0 with no bits
        int32_t cache[kCacheSlots] = {-1, -1, -1};  // the leaves holding the three recent values (big trees)
        uint32_t Decode(BitReader& br);
        uint32_t DecodeBig(BitReader& br);  // Decode, then the recent-value rotation
        void ResetCache();
    };

private:
    bool ReadSmallTree(BitReader& br, Tree& t, int depth);
    bool ReadBigTree(BitReader& br, Tree& t);
    bool ReadBigNode(BitReader& br, Tree& t, Tree& lo, Tree& hi, const uint32_t esc[kCacheSlots], int depth);
    bool DecodePalette(const uint8_t* p, size_t size);
    bool DecodeAudio(int track, const uint8_t* p, size_t size);
    bool DecodeVideo(const uint8_t* p, size_t size);

    std::vector<uint8_t> file_;
    bool open_ = false;
    uint32_t width_ = 0, height_ = 0, frames_ = 0, flags_ = 0;
    double frameMs_ = 0;
    std::array<AudioTrack, kAudioTracks> tracks_{};
    std::vector<uint32_t> frameOffset_, frameSize_;
    std::vector<uint8_t> frameType_;
    Tree mmap_, mclr_, full_, type_;
    std::vector<uint8_t> pixels_;
    std::vector<uint8_t> changed_;
    std::array<uint8_t, kPaletteBytes> palette_{};
    bool paletteChanged_ = false;
    std::array<std::vector<int16_t>, kAudioTracks> audio_;
};

// The 8-bit picture through its palette into 16-bit pixels: RGB565 (green6) or RGB555, as SmackToBuffer's
// SMACKBUFFER565 / 555 writes them. dst points at the picture's top-left pixel; pitch in bytes. onlyChanged: the
// blocks the last frame decoded (as smackw32 draws a frame), else the whole picture (a redraw).
// 32-bit pixels: the 565 ones widened, as HD.True32 shows what the DLL drew.
void SmackerToRgb32(const SmackerDecoder& d, uint8_t* dst, int32_t pitch, bool onlyChanged);
void SmackerToRgb16(const SmackerDecoder& d, uint8_t* dst, int32_t pitch, bool green6, bool onlyChanged);

}  // namespace app::media
