// Our own Smacker decoder (smacker.h).
#include "app/media/smacker.h"

#include <algorithm>
#include <cstring>

#include "app/media/codec_util.h"
#include "h3/res/pixel.h"

namespace app::media {

namespace {

// The file header (0x68 bytes, little-endian).
constexpr size_t kHeaderSize = 0x68;
constexpr size_t kOffWidth = 4, kOffHeight = 8, kOffFrames = 0xc, kOffRate = 0x10, kOffFlags = 0x14;
constexpr size_t kOffTreesSize = 0x34, kOffAudioRate = 0x48;
// The audio rate word's flags.
constexpr uint32_t kAudioCompressed = 0x80000000u, kAudioPresent = 0x40000000u, kAudio16 = 0x20000000u,
                   kAudioStereo = 0x10000000u, kAudioRateMask = 0x00ffffffu;
// A frame type byte: bit 0 a palette chunk, bit i + 1 an audio chunk of track i.
constexpr uint8_t kFramePalette = 1;
constexpr uint32_t kFrameAudio1 = 2;
// Compressed audio: up to two channels, a byte tree per byte of a sample per channel.
constexpr int kMaxChannels = 2, kSampleBytes16 = 2, kAudioStreams = kMaxChannels * kSampleBytes16;
// The block kinds (type code bits 0..1), the run length index (bits 2..7) and the solid colour (bits 8..15).
enum BlockKind : uint32_t { kMono = 0, kFull = 1, kVoid = 2, kSolid = 3 };
constexpr uint32_t kRunIndexShift = 2, kRunIndexMask = 0x3f, kSolidColourShift = 8;
// Huffman trees deeper than this are damaged data.
constexpr int kMaxDepth = 32;
constexpr int kEscapeBits = 16;
// The table entries before the frames: a size (4 bytes, the low two bits flags) and a type byte per frame.
constexpr size_t kFrameSizeBytes = sizeof(uint32_t), kFrameEntryBytes = kFrameSizeBytes + 1;
constexpr uint32_t kFrameSizeFlags = 3;
constexpr size_t kChunkSizeBytes = sizeof(uint32_t);  // an audio chunk's size, a compressed chunk's unpacked size
constexpr size_t kPaletteSizeUnit = 4;                // the palette chunk's size byte counts 4-byte units
// The rate: positive - milliseconds per frame; negative - units of 10 microseconds; zero - 10 frames a second.
constexpr double kRateUnitsPerMs = 100.0, kDefaultFrameMs = 100.0;
// Palette delta commands.
constexpr uint8_t kPalSkip = 0x80, kPalSkipCount = 0x7f, kPalCopy = 0x40, kPalCopyCount = 0x3f, kPal6Mask = 0x3f;
constexpr int kBlock = int(SmackerDecoder::kBlockSide);
constexpr int kHalfRow = kBlock / 2;  // a full block's row comes as two codes of two pixels

uint32_t U32(const uint8_t* p) { return ReadLe32(p); }

// The run lengths of a block code: 1..59, then 128, 256, 512, 1024, 2048.
uint32_t RunLength(uint32_t index) {
    constexpr uint32_t kShortRuns = 59, kFirstLongRun = 128;
    return index < kShortRuns ? index + 1 : kFirstLongRun << (index - kShortRuns);
}

// A 6-bit palette component widened to 8 bits (the top bits repeated below).
uint8_t Widen6(uint32_t v) {
    constexpr int kUp = 2, kDown = 4;
    return uint8_t(((v & kPal6Mask) << kUp) | ((v & kPal6Mask) >> kDown));
}

}  // namespace

// --- the trees ---

uint32_t SmackerDecoder::Tree::Decode(BitReader& br) {
    if (nodes.empty()) return 0;
    int32_t n = 0;
    while (nodes[size_t(n)].child[0] >= 0) n = nodes[size_t(n)].child[br.Bit()];
    return nodes[size_t(n)].value;
}

// The recent-value cache: three leaves (marked by the escape codes when the tree was read) hold the last three
// distinct values decoded; a value other than the newest moves in front of them.
uint32_t SmackerDecoder::Tree::DecodeBig(BitReader& br) {
    if (nodes.empty()) return 0;
    int32_t n = 0;
    while (nodes[size_t(n)].child[0] >= 0) n = nodes[size_t(n)].child[br.Bit()];
    const uint32_t v = nodes[size_t(n)].value;
    Node* c[kCacheSlots] = {};
    for (int i = 0; i < kCacheSlots; ++i) c[i] = cache[i] >= 0 ? &nodes[size_t(cache[i])] : nullptr;
    const uint32_t newest = c[0] ? c[0]->value : 0;
    if (v != newest) {
        if (c[kCacheSlots - 1]) c[kCacheSlots - 1]->value = c[1] ? c[1]->value : 0;
        if (c[1]) c[1]->value = newest;
        if (c[0]) c[0]->value = v;
    }
    return v;
}

void SmackerDecoder::Tree::ResetCache() {
    for (int32_t i : cache)
        if (i >= 0) nodes[size_t(i)].value = 0;
}

// A byte tree: bit 1 a node (its 0 and 1 subtrees follow), bit 0 a leaf with its 8-bit value.
bool SmackerDecoder::ReadSmallTree(BitReader& br, Tree& t, int depth) {
    if (depth > kMaxDepth || br.Overrun()) return false;
    const size_t at = t.nodes.size();
    t.nodes.emplace_back();
    if (!br.Bit()) {
        t.nodes[at].value = br.Bits(kByteBits);
        return true;
    }
    t.nodes[at].child[0] = int32_t(t.nodes.size());
    if (!ReadSmallTree(br, t, depth + 1)) return false;
    t.nodes[at].child[1] = int32_t(t.nodes.size());
    return ReadSmallTree(br, t, depth + 1);
}

bool SmackerDecoder::ReadBigNode(BitReader& br, Tree& t, Tree& lo, Tree& hi, const uint32_t esc[kCacheSlots],
                                 int depth) {
    if (depth > kMaxDepth || br.Overrun()) return false;
    const size_t at = t.nodes.size();
    t.nodes.emplace_back();
    if (!br.Bit()) {
        uint32_t v = lo.Decode(br);
        v |= hi.Decode(br) << kByteBits;
        for (int i = 0; i < kCacheSlots; ++i)
            if (v == esc[i]) {
                t.cache[i] = int32_t(at);
                v = 0;
                break;
            }
        t.nodes[at].value = v;
        return true;
    }
    t.nodes[at].child[0] = int32_t(t.nodes.size());
    if (!ReadBigNode(br, t, lo, hi, esc, depth + 1)) return false;
    t.nodes[at].child[1] = int32_t(t.nodes.size());
    return ReadBigNode(br, t, lo, hi, esc, depth + 1);
}

// A big tree: a presence bit; the low-byte and high-byte trees (each a presence bit, the tree, a closing 0 bit);
// the three 16-bit escape codes; the tree whose leaves are a low byte and a high byte; a closing 0 bit.
bool SmackerDecoder::ReadBigTree(BitReader& br, Tree& t) {
    t = Tree();
    if (!br.Bit()) return !br.Overrun();
    Tree lo, hi;
    for (Tree* sub : {&lo, &hi})
        if (br.Bit()) {
            if (!ReadSmallTree(br, *sub, 0)) return false;
            br.Bit();
        }
    uint32_t esc[kCacheSlots];
    for (uint32_t& e : esc) e = br.Bits(kEscapeBits);
    if (!ReadBigNode(br, t, lo, hi, esc, 0)) return false;
    br.Bit();
    // An escape code no leaf carries: its cache slot is a spare leaf no code reaches.
    for (int32_t& c : t.cache)
        if (c < 0) {
            c = int32_t(t.nodes.size());
            t.nodes.emplace_back();
        }
    return !br.Overrun();
}

// --- the file ---

bool SmackerDecoder::Open(std::vector<uint8_t> file) {
    *this = SmackerDecoder();
    file_ = std::move(file);
    const uint8_t* f = file_.data();
    static constexpr char kMagic[] = "SMK2";
    if (file_.size() < kHeaderSize || std::memcmp(f, kMagic, sizeof kMagic - 1) != 0) return false;
    width_ = U32(f + kOffWidth);
    height_ = U32(f + kOffHeight);
    frames_ = U32(f + kOffFrames);
    flags_ = U32(f + kOffFlags);
    constexpr uint32_t kMaxSide = 4096, kMaxFrames = 1u << 20;
    if (!width_ || !height_ || width_ > kMaxSide || height_ > kMaxSide || frames_ > kMaxFrames) return false;
    const int32_t rate = int32_t(U32(f + kOffRate));
    frameMs_ = rate > 0 ? double(rate) : rate < 0 ? double(-int64_t(rate)) / kRateUnitsPerMs : kDefaultFrameMs;
    for (int i = 0; i < kAudioTracks; ++i) {
        const uint32_t r = U32(f + kOffAudioRate + sizeof(uint32_t) * size_t(i));
        AudioTrack& t = tracks_[size_t(i)];
        t.present = (r & kAudioPresent) != 0;
        t.compressed = (r & kAudioCompressed) != 0;
        t.bits16 = (r & kAudio16) != 0;
        t.stereo = (r & kAudioStereo) != 0;
        t.rate = r & kAudioRateMask;
    }
    const uint32_t stored = frames_ + (HasRingFrame() ? 1 : 0);
    const uint32_t treesSize = U32(f + kOffTreesSize);
    size_t at = kHeaderSize;
    if (file_.size() < at + size_t(stored) * kFrameEntryBytes + treesSize) return false;
    frameSize_.resize(stored);
    frameType_.resize(stored);
    for (uint32_t i = 0; i < stored; ++i) frameSize_[i] = U32(f + at + kFrameSizeBytes * size_t(i)) & ~kFrameSizeFlags;
    at += size_t(stored) * kFrameSizeBytes;
    for (uint32_t i = 0; i < stored; ++i) frameType_[i] = f[at + i];
    at += stored;
    BitReader br(f + at, treesSize);
    if (!ReadBigTree(br, mmap_) || !ReadBigTree(br, mclr_) || !ReadBigTree(br, full_) || !ReadBigTree(br, type_))
        return false;
    at += treesSize;
    frameOffset_.resize(stored);
    for (uint32_t i = 0; i < stored; ++i) {
        frameOffset_[i] = uint32_t(at);
        at += frameSize_[i];
        if (at > file_.size()) return false;
    }
    pixels_.assign(size_t(width_) * height_, 0);
    changed_.assign(size_t(width_ / kBlock) * (height_ / kBlock), 0);
    open_ = true;
    return true;
}

void SmackerDecoder::Reset() {
    std::fill(pixels_.begin(), pixels_.end(), uint8_t(0));
    palette_.fill(0);
}

bool SmackerDecoder::DecodeFrame(uint32_t index, uint32_t audioMask) {
    paletteChanged_ = false;
    dirtyX0 = dirtyY0 = dirtyX1 = dirtyY1 = 0;
    for (auto& a : audio_) a.clear();
    if (!open_ || index >= frameOffset_.size()) return false;
    const uint8_t* p = file_.data() + frameOffset_[index];
    size_t left = frameSize_[index];
    const uint8_t type = frameType_[index];
    if (type & kFramePalette) {
        if (!left) return false;
        const size_t size = size_t(p[0]) * kPaletteSizeUnit;
        if (!size || size > left) return false;
        if (!DecodePalette(p + 1, size - 1)) return false;
        p += size;
        left -= size;
    }
    for (int i = 0; i < kAudioTracks; ++i) {
        if (!(type & (kFrameAudio1 << i))) continue;
        if (left < kChunkSizeBytes) return false;
        const uint32_t size = U32(p);
        if (size < kChunkSizeBytes || size > left) return false;
        if (audioMask & (1u << i)) DecodeAudio(i, p + kChunkSizeBytes, size - kChunkSizeBytes);
        p += size;
        left -= size;
    }
    return DecodeVideo(p, left);
}

// The palette delta over the previous palette: 0x80 | n - keep n + 1 entries; 0x40 | n, s - copy n + 1 entries of
// the previous palette from entry s; else three 6-bit components.
bool SmackerDecoder::DecodePalette(const uint8_t* p, size_t size) {
    const std::array<uint8_t, 768> old = palette_;
    const uint8_t* end = p + size;
    size_t i = 0;
    while (i < kPaletteEntries && p < end) {
        const uint8_t b = *p++;
        if (b & kPalSkip) {
            i += size_t(b & kPalSkipCount) + 1;
        } else if (b & kPalCopy) {
            if (p >= end) return false;
            size_t from = *p++;
            for (size_t n = size_t(b & kPalCopyCount) + 1; n && i < kPaletteEntries && from < kPaletteEntries;
                 --n, ++i, ++from)
                std::memcpy(&palette_[i * kRgbBytes], &old[from * kRgbBytes], kRgbBytes);
        } else {
            if (end - p < kRgbBytes - 1) return false;
            uint8_t* entry = &palette_[i * kRgbBytes];
            entry[0] = Widen6(b);
            for (int c = 1; c < kRgbBytes; ++c) entry[c] = Widen6(*p++);
            ++i;
        }
    }
    paletteChanged_ = true;
    return true;
}

// A compressed audio chunk: the unpacked size (bytes); a bit "data present", the stereo and 16-bit bits; a byte tree
// per byte stream (left low, left high, right low, right high as present); the first sample of each channel (16-bit
// ones stored high byte first; right before left); then each further sample is the channel's previous one plus a
// decoded difference, wrapping around.
bool SmackerDecoder::DecodeAudio(int track, const uint8_t* p, size_t size) {
    std::vector<int16_t>& out = audio_[size_t(track)];
    const AudioTrack& t = tracks_[size_t(track)];
    if (!t.compressed) {
        // Raw PCM (not used by the game's videos).
        if (t.bits16) {
            for (size_t i = 0; i + 1 < size; i += sizeof(int16_t)) out.push_back(int16_t(ReadLe16(p + i)));
        } else {
            for (size_t i = 0; i < size; ++i) out.push_back(Pcm8To16(p[i]));
        }
        return true;
    }
    if (size < kChunkSizeBytes) return false;
    const uint32_t unpacked = U32(p);
    BitReader br(p + kChunkSizeBytes, size - kChunkSizeBytes);
    if (!br.Bit()) return true;  // no data: silence
    const bool stereo = br.Bit() != 0;
    const bool bits16 = br.Bit() != 0;
    const int channels = stereo ? 2 : 1;
    const int streams = channels * (bits16 ? 2 : 1);
    Tree trees[kAudioStreams];
    for (int i = 0; i < streams; ++i)
        if (br.Bit()) {
            if (!ReadSmallTree(br, trees[i], 0)) return false;
            br.Bit();
        }
    const uint32_t samples = bits16 ? unpacked / 2 : unpacked;
    constexpr uint32_t kMaxSamples = 1u << 24;
    if (samples > kMaxSamples) return false;
    out.reserve(samples);
    if (bits16) {
        uint16_t pred[kMaxChannels] = {};
        for (int c = channels - 1; c >= 0; --c) {
            const uint32_t v = br.Bits(kSampleBytes16 * kByteBits);
            pred[c] = uint16_t(uint32_t(LowByte(v)) << kByteBits | SecondByte(v));  // stored high byte first
        }
        for (int c = 0; c < channels && uint32_t(c) < samples; ++c) out.push_back(int16_t(pred[c]));
        for (uint32_t i = uint32_t(channels); i < samples; ++i) {
            const int c = stereo ? int(i & 1) : 0;
            uint32_t d = trees[kSampleBytes16 * c].Decode(br);
            d |= trees[kSampleBytes16 * c + 1].Decode(br) << kByteBits;
            pred[c] = uint16_t(pred[c] + d);
            out.push_back(int16_t(pred[c]));
            if (br.Overrun()) return false;
        }
    } else {
        uint8_t pred[kMaxChannels] = {};
        for (int c = channels - 1; c >= 0; --c) pred[c] = uint8_t(br.Bits(kByteBits));
        for (int c = 0; c < channels && uint32_t(c) < samples; ++c) out.push_back(Pcm8To16(pred[c]));
        for (uint32_t i = uint32_t(channels); i < samples; ++i) {
            const int c = stereo ? int(i & 1) : 0;
            pred[c] = uint8_t(pred[c] + trees[c].Decode(br));
            out.push_back(Pcm8To16(pred[c]));
            if (br.Overrun()) return false;
        }
    }
    return true;
}

// The picture in 4 x 4 blocks, left to right, top to bottom: runs of one kind from the type tree.
bool SmackerDecoder::DecodeVideo(const uint8_t* p, size_t size) {
    for (Tree* t : {&mmap_, &mclr_, &full_, &type_}) t->ResetCache();
    std::fill(changed_.begin(), changed_.end(), uint8_t(0));
    BitReader br(p, size);
    const uint32_t bw = width_ / kBlock, bh = height_ / kBlock, blocks = bw * bh;
    const size_t stride = width_;
    uint32_t minBx = bw, minBy = bh, maxBx = 0, maxBy = 0;
    auto touch = [&](uint32_t blk) {
        const uint32_t bx = blk % bw, by = blk / bw;
        minBx = std::min(minBx, bx), minBy = std::min(minBy, by);
        maxBx = std::max(maxBx, bx + 1), maxBy = std::max(maxBy, by + 1);
    };
    uint32_t blk = 0;
    bool ok = true;
    while (blk < blocks) {
        if (br.Overrun()) {
            ok = false;
            break;
        }
        const uint32_t code = type_.DecodeBig(br);
        const uint32_t kind = code & 3;
        uint32_t run = RunLength((code >> kRunIndexShift) & kRunIndexMask);
        if (kind == kVoid) {
            blk += run;
            continue;
        }
        for (; run && blk < blocks; --run, ++blk) {
            uint8_t* out = pixels_.data() + size_t(blk / bw) * kBlock * stride + size_t(blk % bw) * kBlock;
            touch(blk);
            changed_[blk] = 1;
            if (kind == kMono) {
                const uint32_t colours = mclr_.DecodeBig(br);
                uint32_t map = mmap_.DecodeBig(br);
                const uint8_t lo = LowByte(colours), hi = SecondByte(colours);
                for (int y = 0; y < kBlock; ++y, out += stride)
                    for (int x = 0; x < kBlock; ++x, map >>= 1) out[x] = (map & 1) ? hi : lo;
            } else if (kind == kFull) {
                for (int y = 0; y < kBlock; ++y, out += stride) {
                    // Two codes a row: the right pair of pixels, then the left pair.
                    for (int half = kHalfRow; half >= 0; half -= kHalfRow) {
                        const uint32_t v = full_.DecodeBig(br);
                        out[half] = LowByte(v);
                        out[half + 1] = SecondByte(v);
                    }
                }
            } else {
                const uint8_t c = uint8_t(code >> kSolidColourShift);
                for (int y = 0; y < kBlock; ++y, out += stride) std::memset(out, c, kBlock);
            }
        }
    }
    if (maxBx > minBx && maxBy > minBy) {
        dirtyX0 = int32_t(minBx * kBlock);
        dirtyY0 = int32_t(minBy * kBlock);
        dirtyX1 = int32_t(maxBx * kBlock);
        dirtyY1 = int32_t(maxBy * kBlock);
    }
    return ok;
}

namespace {
// The picture (or its changed blocks) as pixels of type Pixel; pack makes one of a palette colour.
template <class Pixel, class Pack>
void SmackerToPixels(const SmackerDecoder& d, uint8_t* dst, int32_t pitch, bool onlyChanged, Pack&& pack) {
    Pixel lut[kPaletteEntries];
    const auto& pal = d.Palette();
    for (size_t i = 0; i < kPaletteEntries; ++i)
        lut[i] = pack(pal[i * kRgbBytes + kRedByte], pal[i * kRgbBytes + kGreenByte], pal[i * kRgbBytes + kBlueByte]);
    const uint32_t w = d.Width(), bw = w / kBlock, bh = d.Height() / kBlock;
    for (uint32_t by = 0; by < bh; ++by)
        for (uint32_t bx = 0; bx < bw; ++bx) {
            if (onlyChanged && !d.BlockChanged(bx, by)) continue;
            for (uint32_t y = by * kBlock; y < by * kBlock + kBlock; ++y) {
                const uint8_t* src = d.Pixels() + size_t(y) * w;
                Pixel* row = reinterpret_cast<Pixel*>(dst + ptrdiff_t(y) * pitch);
                for (uint32_t x = bx * kBlock; x < bx * kBlock + kBlock; ++x) row[x] = lut[src[x]];
            }
        }
}
}  // namespace

void SmackerToRgb16(const SmackerDecoder& d, uint8_t* dst, int32_t pitch, bool green6, bool onlyChanged) {
    SmackerToPixels<uint16_t>(d, dst, pitch, onlyChanged,
                              [&](uint32_t r, uint32_t g, uint32_t b) { return PackRgb16(r, g, b, green6); });
}

void SmackerToRgb32(const SmackerDecoder& d, uint8_t* dst, int32_t pitch, bool onlyChanged) {
    SmackerToPixels<uint32_t>(d, dst, pitch, onlyChanged, [](uint32_t r, uint32_t g, uint32_t b) {
        return h3::res::Widen565(PackRgb16(r, g, b, true));
    });
}

}  // namespace app::media
