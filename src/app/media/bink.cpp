// Our own Bink 'b' decoder (bink.h).
#include "app/media/bink.h"

#include <algorithm>
#include <cmath>
#include <array>
#include <cstring>

namespace app::media {

namespace {

// The 16 pattern scans (block kind 1): pixel positions (y * 8 + x) in fill order.
constexpr uint8_t kPatterns[16][64] = {
    {
         0,  8, 16, 24, 32, 40, 48, 56, 57, 49, 41, 33, 25, 17,  9,  1,
         2, 10, 18, 26, 34, 42, 50, 58, 59, 51, 43, 35, 27, 19, 11,  3,
         4, 12, 20, 28, 36, 44, 52, 60, 61, 53, 45, 37, 29, 21, 13,  5,
         6, 14, 22, 30, 38, 46, 54, 62, 63, 55, 47, 39, 31, 23, 15,  7,
    },
    {
        59, 58, 57, 56, 48, 49, 50, 51, 43, 42, 41, 40, 32, 33, 34, 35,
        27, 26, 25, 24, 16, 17, 18, 19, 11, 10,  9,  8,  0,  1,  2,  3,
         4,  5,  6,  7, 15, 14, 13, 12, 20, 21, 22, 23, 31, 30, 29, 28,
        36, 37, 38, 39, 47, 46, 45, 44, 52, 53, 54, 55, 63, 62, 61, 60,
    },
    {
        25, 17, 18, 26, 27, 19, 11,  3,  2, 10,  9,  1,  0,  8, 16, 24,
        32, 40, 48, 56, 57, 49, 41, 42, 50, 58, 59, 51, 43, 35, 34, 33,
        29, 21, 22, 30, 31, 23, 15,  7,  6, 14, 13,  5,  4, 12, 20, 28,
        36, 44, 52, 60, 61, 53, 45, 46, 54, 62, 63, 55, 47, 39, 38, 37,
    },
    {
         3, 11,  2, 10,  1,  9,  0,  8, 16, 24, 17, 25, 18, 26, 19, 27,
        35, 43, 34, 42, 33, 41, 32, 40, 48, 56, 49, 57, 50, 58, 51, 59,
        60, 52, 61, 53, 62, 54, 63, 55, 47, 39, 46, 38, 45, 37, 44, 36,
        28, 20, 29, 21, 30, 22, 31, 23, 15,  7, 14,  6, 13,  5, 12,  4,
    },
    {
        24, 25, 16, 17,  8,  9,  0,  1,  2,  3, 10, 11, 18, 19, 26, 27,
        28, 29, 20, 21, 12, 13,  4,  5,  6,  7, 14, 15, 22, 23, 30, 31,
        39, 38, 47, 46, 55, 54, 63, 62, 61, 60, 53, 52, 45, 44, 37, 36,
        35, 34, 43, 42, 51, 50, 59, 58, 57, 56, 49, 48, 41, 40, 33, 32,
    },
    {
         0,  1,  2,  3,  8,  9, 10, 11, 16, 17, 18, 19, 24, 25, 26, 27,
        32, 33, 34, 35, 40, 41, 42, 43, 48, 49, 50, 51, 56, 57, 58, 59,
         4,  5,  6,  7, 12, 13, 14, 15, 20, 21, 22, 23, 28, 29, 30, 31,
        36, 37, 38, 39, 44, 45, 46, 47, 52, 53, 54, 55, 60, 61, 62, 63,
    },
    {
         6,  7, 15, 14, 13,  5, 12,  4,  3, 11,  2, 10,  9,  1,  0,  8,
        16, 24, 17, 25, 18, 26, 19, 27, 20, 28, 21, 29, 22, 30, 23, 31,
        39, 47, 38, 46, 37, 45, 36, 44, 35, 43, 34, 42, 33, 41, 32, 40,
        49, 48, 56, 57, 58, 50, 59, 51, 60, 52, 61, 53, 54, 55, 63, 62,
    },
    {
         0,  1,  2,  3,  4,  5,  6,  7, 15, 14, 13, 12, 11, 10,  9,  8,
        16, 17, 18, 19, 20, 21, 22, 23, 31, 30, 29, 28, 27, 26, 25, 24,
        32, 33, 34, 35, 36, 37, 38, 39, 47, 46, 45, 44, 43, 42, 41, 40,
        48, 49, 50, 51, 52, 53, 54, 55, 63, 62, 61, 60, 59, 58, 57, 56,
    },
    {
         0,  8,  9,  1,  2,  3, 11, 10, 18, 19, 27, 26, 25, 17, 16, 24,
        32, 40, 41, 33, 34, 35, 43, 42, 50, 49, 48, 56, 57, 58, 59, 51,
        52, 60, 61, 62, 63, 55, 54, 53, 45, 44, 36, 37, 38, 46, 47, 39,
        31, 23, 22, 30, 29, 28, 20, 21, 13, 12,  4,  5,  6, 14, 15,  7,
    },
    {
        24, 25, 16, 17,  8,  9,  0,  1,  2,  3, 10, 11, 18, 19, 26, 27,
        28, 29, 20, 21, 12, 13,  4,  5,  6,  7, 14, 15, 22, 23, 30, 31,
        38, 39, 46, 47, 54, 55, 62, 63, 60, 61, 52, 53, 44, 45, 36, 37,
        34, 35, 42, 43, 50, 51, 58, 59, 56, 57, 48, 49, 40, 41, 32, 33,
    },
    {
         0,  8,  1,  9,  2, 10,  3, 11, 19, 27, 18, 26, 17, 25, 16, 24,
        32, 40, 33, 41, 34, 42, 35, 43, 51, 59, 50, 58, 49, 57, 48, 56,
        60, 52, 61, 53, 62, 54, 63, 55, 47, 39, 46, 38, 45, 37, 44, 36,
        31, 23, 30, 22, 29, 21, 28, 20, 12,  4, 13,  5, 14,  6, 15,  7,
    },
    {
         0,  8, 16, 24, 25, 26, 27, 19, 11,  3,  2,  1,  9, 17, 18, 10,
         4, 12, 20, 28, 29, 30, 31, 23, 15,  7,  6,  5, 13, 21, 22, 14,
        36, 44, 52, 60, 61, 62, 63, 55, 47, 39, 38, 37, 45, 53, 54, 46,
        32, 40, 48, 56, 57, 58, 59, 51, 43, 35, 34, 33, 41, 49, 50, 42,
    },
    {
         0,  8,  9,  1,  2,  3, 11, 10, 19, 27, 26, 18, 17, 16, 24, 25,
        33, 32, 40, 41, 42, 34, 35, 43, 51, 59, 58, 50, 49, 57, 56, 48,
        52, 60, 61, 53, 54, 62, 63, 55, 47, 39, 38, 46, 45, 44, 36, 37,
        29, 28, 20, 21, 22, 30, 31, 23, 14, 15,  7,  6,  5, 13, 12,  4,
    },
    {
        24, 16,  8,  0,  1,  2,  3, 11, 19, 27, 26, 25, 17, 10,  9, 18,
        28, 20, 12,  4,  5,  6,  7, 15, 23, 31, 30, 29, 21, 14, 13, 22,
        60, 52, 44, 36, 37, 38, 39, 47, 55, 63, 62, 61, 53, 46, 45, 54,
        56, 48, 40, 32, 33, 34, 35, 43, 51, 59, 58, 57, 49, 42, 41, 50,
    },
    {
         0,  8,  9,  1,  2, 10, 18, 17, 16, 24, 25, 26, 27, 19, 11,  3,
         7,  6, 14, 15, 23, 22, 21, 13,  5,  4, 12, 20, 28, 29, 30, 31,
        63, 62, 54, 55, 47, 46, 45, 53, 61, 60, 52, 44, 36, 37, 38, 39,
        56, 48, 49, 57, 58, 50, 42, 41, 40, 32, 33, 34, 35, 43, 51, 59,
    },
    {
         0,  1,  8,  9, 16, 17, 24, 25, 32, 33, 40, 41, 48, 49, 56, 57,
        58, 59, 50, 51, 42, 43, 34, 35, 26, 27, 18, 19, 10, 11,  2,  3,
         4,  5, 12, 13, 20, 21, 28, 29, 36, 37, 44, 45, 52, 53, 60, 61,
        62, 63, 54, 55, 46, 47, 38, 39, 30, 31, 22, 23, 14, 15,  6,  7,
    },
};
// The coefficient scan: coefficient positions in coding order (2 x 2 groups).
constexpr uint8_t kScan[64] = {
     0,  1,  8,  9,  2,  3, 10, 11,  4,  5, 12, 13,  6,  7, 14, 15,
    20, 21, 28, 29, 22, 23, 30, 31, 16, 17, 24, 25, 32, 33, 40, 41,
    34, 35, 42, 43, 48, 49, 56, 57, 50, 51, 58, 59, 18, 19, 26, 27,
    36, 37, 44, 45, 38, 39, 46, 47, 52, 53, 60, 61, 54, 55, 62, 63,
};
// The quantizer seeds by coefficient position (intra, inter) and the 16 quantizer factors num / den.
constexpr uint8_t kIntraSeed[64] = {
    16, 16, 16, 19, 16, 19, 22, 22, 22, 22, 26, 24, 26, 22, 22, 27,
    27, 27, 26, 26, 26, 29, 29, 29, 27, 27, 27, 26, 34, 34, 34, 29,
    29, 29, 27, 27, 37, 34, 34, 32, 32, 29, 29, 38, 37, 35, 35, 34,
    35, 40, 40, 40, 38, 38, 48, 48, 46, 46, 58, 56, 56, 69, 69, 83,
};
constexpr uint8_t kInterSeed[64] = {
    16, 17, 17, 18, 18, 18, 19, 19, 19, 19, 20, 20, 20, 20, 20, 21,
    21, 21, 21, 21, 21, 22, 22, 22, 22, 22, 22, 22, 23, 23, 23, 23,
    23, 23, 23, 23, 24, 24, 24, 25, 24, 24, 24, 25, 26, 26, 26, 26,
    25, 27, 27, 27, 27, 27, 28, 28, 28, 28, 30, 30, 30, 31, 31, 33,
};
constexpr uint8_t kQuantNum[16] = {
     1,  4,  5,  2,  7,  8,  3,  7,  4,  9,  5,  6,  7,  8,  9, 10,
};
constexpr uint8_t kQuantDen[16] = {
     1,  3,  3,  1,  3,  3,  1,  2,  1,  2,  1,  1,  1,  1,  1,  1,
};

// The header (little-endian): "BIKb", the file size - 8, frames, the largest frame, frames, width, height, the frame
// rate as dividend / divisor, video flags, the number of audio tracks; then (no audio) the frame index: frames + 1
// offsets, bit 0 marking a key frame.
constexpr size_t kOffFrames = 8, kOffWidth = 20, kOffHeight = 24, kOffRateNum = 28, kOffRateDen = 32,
                 kOffTracks = 40, kOffIndex = 44;
constexpr uint32_t kKeyFrameBit = 1;

uint32_t U32(const uint8_t* p) { return ReadLe32(p); }
constexpr double kMsPerSecond = 1000.0;

// The value bundles: each block row first refills every bundle whose values are used up (a 13-bit count, then that
// many values of the bundle's width; signed ones stored with an offset of half the range); a count of 0 ends the
// bundle for the rest of the plane.
enum BundleId { kBlockTypes, kColours, kPattern, kXOff, kYOff, kIntraDc, kInterDc, kIntraQ, kInterQ, kInterCoefs, kBundles };
constexpr int kBundleBits[kBundles] = {4, 8, 8, 5, 5, 11, 11, 4, 4, 7};
constexpr bool kBundleSigned[kBundles] = {false, false, false, true, true, false, true, false, false, false};
constexpr int kBundleCountBits = 13;

struct Bundle {
    std::vector<int32_t> values;
    size_t next = 0;
    bool ended = false;
    void Start() {
        values.clear();
        next = 0;
        ended = false;
    }
    void Refill(BitReader& br, int id) {
        if (ended || next < values.size()) return;
        const uint32_t count = br.Bits(kBundleCountBits);
        if (!count) {
            ended = true;
            return;
        }
        const int bits = kBundleBits[id];
        const int32_t bias = kBundleSigned[id] ? int32_t(1) << (bits - 1) : 0;
        for (uint32_t i = 0; i < count; ++i) values.push_back(int32_t(br.Bits(bits)) - bias);
    }
    int32_t Get() { return next < values.size() ? values[next++] : 0; }
};

// The block kinds (the block-type bundle's values).
enum BlockKind : int32_t { kSkip = 0, kRunFill, kIntraDct, kResidue, kInterDct, kFill, kTwoColour, kMotion, kRaw };
constexpr int kBlockSide = BinkDecoder::kBlockSide, kBlockPixels = BinkDecoder::kBlockPixels;
constexpr int kChromaArea = 2 * kBlockSide;  // a chroma block covers 16 x 16 pixels
constexpr int kQuantizers = 16;
constexpr int kTopBitBits = 4, kResidueTopBits = 3, kPatternBits = 4;  // the widths of a block's leading fields
constexpr int kDequantShift = 11;  // the dequantizers and the transform's constants are in units of 2^-11
// The key frame's vertical motion offsets are biased by this.
constexpr int32_t kKeyFrameYBias = -15;

// The bits of a pattern-fill run at position i: enough to count the 64 - i positions left.
int RunBits(int i) {
    int n = 0;
    while ((1 << n) < kBlockPixels - i) ++n;
    return n;
}

// The dequantizers by quantizer index and scan position: the seed of the coefficient position times the inverse
// transform's scale factor of that position (2^30 a(x) a(y), a(0) = 1, a(k) = sqrt(2) cos(k pi / 16)) times the factor
// num / den, in units of 2^-11 (the products are shifted down by 11 after the multiplication).
struct Quant {
    uint32_t intra[kQuantizers][kBlockPixels];
    uint32_t inter[kQuantizers][kBlockPixels];
    Quant() {
        const double pi = std::acos(-1.0);
        constexpr double kSqrt2 = 1.4142135623730951, kDcScale = 1.0, kHalfTurns = 2.0 * kBlockSide;
        double a[kBlockSide];
        a[0] = kDcScale;
        for (int k = 1; k < kBlockSide; ++k) a[k] = kSqrt2 * std::cos(k * pi / kHalfTurns);
        uint8_t inverseScan[kBlockPixels];
        for (int i = 0; i < kBlockPixels; ++i) inverseScan[kScan[i]] = uint8_t(i);
        constexpr int64_t kScaleOne = int64_t(1) << 30, kQuantUnit = int64_t(1) << 18;
        for (int q = 0; q < kQuantizers; ++q)
            for (int i = 0; i < kBlockPixels; ++i) {
                const int64_t s = std::llround(double(kScaleOne) * a[i % kBlockSide] * a[i / kBlockSide]);
                const int k = inverseScan[i];
                intra[q][k] = uint32_t(kIntraSeed[i] * s * kQuantNum[q] / (kQuantDen[q] * kQuantUnit));
                inter[q][k] = uint32_t(kInterSeed[i] * s * kQuantNum[q] / (kQuantDen[q] * kQuantUnit));
            }
    }
};
const Quant& Quantizers() {
    static const Quant q;
    return q;
}

// The coefficient coding shared by the DCT blocks and the residue: bit planes from the top down; a list of entries
// (a scan position and a state) is walked once per plane, a set bit advancing an entry:
//  - a group of 20 positions (4 groups of 4 after the entry's own first group): its first group of 4 is coded now,
//    the entry becomes the group of 16 that follows and is looked at again at once;
//  - a group of 16: queues its last three groups of 4 at the back, becomes the first one and is looked at again;
//  - a group of 4: each position either waits (a set bit: a single entry at the front, for the next planes) or is
//    significant now; the entry is spent;
//  - a single position: significant now; the entry is spent.
// A significant position's value is read by the caller's callback (false: stop decoding the block).
class CoefficientList {
public:
    explicit CoefficientList(bool residue) {
        constexpr int32_t kGroup20Starts[] = {4, 24, 44};
        for (int32_t at : kGroup20Starts) Append(at, kGroup20);
        if (residue) {
            Append(0, kGroup4);
        } else {
            for (int32_t at = 1; at < kGroupSize; ++at) Append(at, kSingle);  // the DC's own group, but the DC
        }
    }
    template <class F>
    bool Walk(BitReader& br, F significant) {
        for (int at = first_; at < end_;) {
            Item& it = items_[at];
            if (it.state == kSpent || !br.Bit()) {
                ++at;
                continue;
            }
            const int32_t pos = it.pos;
            switch (it.state) {
            case kGroup20:
                it = {pos + kGroupSize, kGroup16};
                if (!Group4(br, pos, significant)) return false;
                break;
            case kGroup16:
                it.state = kGroup4;
                for (int g = 1; g < kGroupsOf16; ++g) Append(pos + kGroupSize * g, kGroup4);
                break;
            case kGroup4:
                it.state = kSpent;
                ++at;
                if (!Group4(br, pos, significant)) return false;
                break;
            default:  // kSingle
                it.state = kSpent;
                ++at;
                if (!significant(pos)) return false;
                break;
            }
        }
        return true;
    }

private:
    enum State : uint8_t { kSpent, kGroup20, kGroup16, kGroup4, kSingle };
    struct Item {
        int32_t pos;
        State state;
    };
    void Append(int32_t pos, State s) { items_[end_++] = {pos, s}; }
    template <class F>
    bool Group4(BitReader& br, int32_t base, F significant) {
        for (int32_t i = 0; i < kGroupSize; ++i) {
            if (br.Bit())
                items_[--first_] = {base + i, kSingle};
            else if (!significant(base + i))
                return false;
        }
        return true;
    }
    static constexpr int kGroupSize = 4, kGroupsOf16 = 4;
    // Entries are pushed at both ends: the singles to the front, the groups to the back.
    static constexpr int kListMiddle = kBlockPixels, kListSize = 2 * kBlockPixels;
    Item items_[kListSize] = {};
    int first_ = kListMiddle, end_ = kListMiddle;
};

// A DCT block's coefficients (natural order), dequantized; coeffs[0] holds the DC on entry.
void ReadDct(BitReader& br, int32_t coeffs[kBlockPixels], const uint32_t quant[kBlockPixels]) {
    int32_t coded[kBlockPixels];
    int count = 0;
    CoefficientList list(false);
    for (int bits = int(br.Bits(kTopBitBits)) - 1; bits >= 0; --bits)
        list.Walk(br, [&](int32_t pos) {
            int32_t v;
            if (!bits) {
                v = br.Bit() ? -1 : 1;
            } else {
                v = int32_t(br.Bits(bits) | (1u << bits));
                if (br.Bit()) v = -v;
            }
            coeffs[kScan[pos]] = v;
            coded[count++] = pos;
            return true;
        });
    auto dequant = [](int32_t c, uint32_t q) { return int32_t((int64_t(c) * int64_t(q)) >> kDequantShift); };
    coeffs[0] = dequant(coeffs[0], quant[0]);
    for (int i = 0; i < count; ++i) coeffs[kScan[coded[i]]] = dequant(coeffs[kScan[coded[i]]], quant[coded[i]]);
}

// A residue block: bit planes from 1 << (3 bits) down to 1; each plane first refines the significant coefficients
// (a set bit moves one away from zero by the plane's value), then finds new ones (the plane's value, a sign bit).
// The budget (the inter-coefficient bundle's value) counts the changes; past it the block ends.
void ReadResidue(BitReader& br, int32_t block[kBlockPixels], int32_t budget) {
    int32_t nonzero[kBlockPixels];
    int count = 0;
    CoefficientList list(true);
    for (int32_t mask = int32_t(1) << br.Bits(kResidueTopBits); mask; mask >>= 1) {
        for (int i = 0; i < count; ++i) {
            if (!br.Bit()) continue;
            int32_t& c = block[nonzero[i]];
            c += c < 0 ? -mask : mask;
            if (--budget < 0) return;
        }
        if (!list.Walk(br, [&](int32_t pos) {
                const int32_t at = kScan[pos];
                nonzero[count++] = at;
                block[at] = br.Bit() ? -mask : mask;
                return --budget >= 0;
            }))
            return;
    }
}

// --- the inverse transform ---

constexpr int32_t kA1 = 2896, kA2 = 2217, kA3 = 3784, kA4 = -5352;  // 2^12 times the rotation constants
int32_t Mul(int32_t x, int32_t c) { return int32_t(uint32_t(x) * uint32_t(c)) >> kDequantShift; }
constexpr int32_t kRowRound = 0x7f, kRowShift = 8;  // the row pass's result rounded down by 8 bits

// One 8-point pass over in[0], in[step], ..., in[7 step]; out(i, value).
template <class Out>
void Transform(const int32_t* in, int step, Out out) {
    std::array<int32_t, kBlockSide> s;
    for (int i = 0; i < kBlockSide; ++i) s[size_t(i)] = in[i * step];
    const auto [s0, s1, s2, s3, s4, s5, s6, s7] = s;
    const int32_t a0 = s0 + s4, a1 = s0 - s4, a2 = s2 + s6, a3 = Mul(s2 - s6, kA1);
    const int32_t a4 = s5 + s3, a5 = s5 - s3, a6 = s1 + s7, a7 = s1 - s7;
    const int32_t b0 = a4 + a6, b1 = Mul(a5 + a7, kA3);
    const int32_t b2 = Mul(a5, kA4) - b0 + b1;
    const int32_t b3 = Mul(a6 - a4, kA1) - b2;
    const int32_t b4 = Mul(a7, kA2) + b3 - b1;
    const int32_t o[kBlockSide] = {a0 + a2 + b0, a1 + a3 - a2 + b2, a1 - a3 + a2 + b3, a0 - a2 - b4,
                                   a0 - a2 + b4, a1 - a3 + a2 - b3, a1 + a3 - a2 - b2, a0 + a2 - b0};
    for (int i = 0; i < kBlockSide; ++i) out(i, o[i]);
}

// Columns, then rows (rounded down by 8 bits).
void Idct(const int32_t coeffs[kBlockPixels], int32_t result[kBlockPixels]) {
    int32_t cols[kBlockPixels];
    for (int x = 0; x < kBlockSide; ++x)
        Transform(coeffs + x, kBlockSide, [&](int i, int32_t v) { cols[i * kBlockSide + x] = v; });
    for (int y = 0; y < kBlockSide; ++y)
        Transform(cols + y * kBlockSide, 1,
                  [&](int i, int32_t v) { result[y * kBlockSide + i] = (v + kRowRound) >> kRowShift; });
}

}  // namespace

void BinkDecoder::IdctPut(uint8_t* dst, int32_t stride, const int32_t coeffs[kBlockPixels]) {
    int32_t r[kBlockPixels];
    Idct(coeffs, r);
    for (int y = 0; y < kBlockSide; ++y)
        for (int x = 0; x < kBlockSide; ++x) dst[ptrdiff_t(y) * stride + x] = uint8_t(r[y * kBlockSide + x]);
}

void BinkDecoder::IdctAdd(uint8_t* dst, int32_t stride, const int32_t coeffs[kBlockPixels]) {
    int32_t r[kBlockPixels];
    Idct(coeffs, r);
    for (int y = 0; y < kBlockSide; ++y)
        for (int x = 0; x < kBlockSide; ++x) {
            uint8_t& p = dst[ptrdiff_t(y) * stride + x];
            p = uint8_t(p + r[y * kBlockSide + x]);
        }
}

// --- the file ---

bool BinkDecoder::Open(std::vector<uint8_t> file) {
    *this = BinkDecoder();
    file_ = std::move(file);
    const uint8_t* f = file_.data();
    static constexpr char kMagic[] = "BIKb";
    if (file_.size() < kOffIndex || std::memcmp(f, kMagic, sizeof kMagic - 1) != 0) return false;
    frames_ = U32(f + kOffFrames);
    width_ = U32(f + kOffWidth);
    height_ = U32(f + kOffHeight);
    const uint32_t num = U32(f + kOffRateNum), den = U32(f + kOffRateDen);
    constexpr uint32_t kMaxSide = 4096, kMaxFrames = 1u << 20;
    if (!width_ || !height_ || width_ > kMaxSide || height_ > kMaxSide || !frames_ || frames_ > kMaxFrames) return false;
    if (U32(f + kOffTracks) != 0) return false;
    if (!num || !den) return false;
    frameMs_ = kMsPerSecond * den / num;
    if (file_.size() < kOffIndex + sizeof(uint32_t) * (size_t(frames_) + 1)) return false;
    offsets_.resize(size_t(frames_) + 1);
    for (size_t i = 0; i <= frames_; ++i) {
        offsets_[i] = U32(f + kOffIndex + sizeof(uint32_t) * i) & ~kKeyFrameBit;
        if (offsets_[i] > file_.size() || (i && offsets_[i] < offsets_[i - 1])) return false;
    }
    // The luma plane in 8 x 8 blocks, the chroma planes in 8 x 8 blocks of 16 x 16 pixels each.
    auto blocks = [](uint32_t pixels, uint32_t area) { return (pixels + area - 1) / area * kBlockSide; };
    ystride_ = blocks(width_, kBlockSide);
    yrows_ = blocks(height_, kBlockSide);
    cstride_ = blocks(width_, kChromaArea);
    crows_ = blocks(height_, kChromaArea);
    Reset();
    open_ = true;
    return true;
}

void BinkDecoder::Reset() {
    planes_[0].assign(size_t(ystride_) * yrows_, 0);
    for (int i = 1; i < kPlanes; ++i) planes_[i].assign(size_t(cstride_) * crows_, 0);
    first_ = true;
}

bool BinkDecoder::DecodeFrame(uint32_t index) {
    if (!open_ || index >= frames_) return false;
    const uint8_t* p = file_.data() + offsets_[index];
    const size_t size = offsets_[size_t(index) + 1] - offsets_[index];
    BitReader br(p, size);
    bool ok = true;
    for (int plane = 0; plane < kPlanes && ok; ++plane) {
        ok = DecodePlane(br, plane, plane != 0);
        br.AlignTo32();
        if (br.Position() >= br.SizeBits()) break;
    }
    first_ = false;
    return ok;
}

// The plane in rows of 8 x 8 blocks; the bundles refilled at each row. Motion vectors point into the same plane as
// it is being decoded (the rows above already hold this frame's pixels); a block whose source falls outside the plane
// keeps its pixels.
bool BinkDecoder::DecodePlane(BitReader& br, int plane, bool chroma) {
    std::vector<uint8_t>& pixels = planes_[plane];
    const int32_t stride = int32_t(chroma ? cstride_ : ystride_);
    const int32_t rows = int32_t(chroma ? crows_ : yrows_);
    const int32_t bw = stride / kBlockSide, bh = rows / kBlockSide;
    const int32_t planeSize = stride * rows;
    const int32_t ybias = first_ ? kKeyFrameYBias : 0;
    const Quant& quant = Quantizers();
    Bundle bundles[kBundles];
    for (Bundle& b : bundles) b.Start();
    auto get = [&](BundleId id) { return bundles[id].Get(); };
    // The motion source (an offset into the plane) copied to the block through a temporary, so that overlapping
    // source and destination read the old pixels.
    auto copyFrom = [&](int32_t dstOff) {
        const int32_t xoff = get(kXOff), yoff = get(kYOff) + ybias;
        const int32_t src = dstOff + xoff + yoff * stride;
        if (src < 0 || src + (kBlockSide - 1) * stride + kBlockSide > planeSize) return;
        uint8_t tmp[kBlockPixels];
        for (int y = 0; y < kBlockSide; ++y) std::memcpy(tmp + y * kBlockSide, &pixels[size_t(src + y * stride)], kBlockSide);
        for (int y = 0; y < kBlockSide; ++y) std::memcpy(&pixels[size_t(dstOff + y * stride)], tmp + y * kBlockSide, kBlockSide);
    };
    for (int32_t by = 0; by < bh; ++by) {
        for (int id = 0; id < kBundles; ++id) bundles[id].Refill(br, id);
        if (br.Overrun()) return false;
        for (int32_t bx = 0; bx < bw; ++bx) {
            const int32_t off = by * kBlockSide * stride + bx * kBlockSide;
            uint8_t* dst = &pixels[size_t(off)];
            auto at = [&](int pos) -> uint8_t& { return dst[(pos / kBlockSide) * stride + pos % kBlockSide]; };
            switch (get(kBlockTypes)) {
            case kSkip:
                break;
            case kRunFill: {
                const uint8_t* scan = kPatterns[br.Bits(kPatternBits)];
                int i = 0;
                do {
                    const bool same = br.Bit() != 0;
                    const int run = int(br.Bits(RunBits(i))) + 1;
                    if (i + run > kBlockPixels) return false;
                    if (same) {
                        const uint8_t v = uint8_t(get(kColours));
                        for (int j = 0; j < run; ++j) at(scan[i + j]) = v;
                    } else {
                        for (int j = 0; j < run; ++j) at(scan[i + j]) = uint8_t(get(kColours));
                    }
                    i += run;
                } while (i < kBlockPixels - 1);
                if (i == kBlockPixels - 1) at(scan[i]) = uint8_t(get(kColours));
                break;
            }
            case kIntraDct: {
                int32_t coeffs[kBlockPixels] = {};
                coeffs[0] = get(kIntraDc);
                const int32_t q = get(kIntraQ) % kQuantizers;
                ReadDct(br, coeffs, quant.intra[q]);
                IdctPut(dst, stride, coeffs);
                break;
            }
            case kResidue: {
                copyFrom(off);
                int32_t block[kBlockPixels] = {};
                ReadResidue(br, block, get(kInterCoefs));
                for (int pos = 0; pos < kBlockPixels; ++pos) at(pos) = uint8_t(at(pos) + block[pos]);
                break;
            }
            case kInterDct: {
                copyFrom(off);
                int32_t coeffs[kBlockPixels] = {};
                coeffs[0] = get(kInterDc);
                const int32_t q = get(kInterQ) % kQuantizers;
                ReadDct(br, coeffs, quant.inter[q]);
                IdctAdd(dst, stride, coeffs);
                break;
            }
            case kFill: {
                const uint8_t v = uint8_t(get(kColours));
                for (int y = 0; y < kBlockSide; ++y) std::memset(dst + y * stride, v, kBlockSide);
                break;
            }
            case kTwoColour: {
                const uint8_t c0 = uint8_t(get(kColours)), c1 = uint8_t(get(kColours));
                for (int y = 0; y < kBlockSide; ++y) {
                    uint32_t bits = uint32_t(get(kPattern));
                    for (int x = 0; x < kBlockSide; ++x, bits >>= 1) dst[y * stride + x] = (bits & 1) ? c1 : c0;
                }
                break;
            }
            case kMotion:
                copyFrom(off);
                break;
            case kRaw:
                for (int pos = 0; pos < kBlockPixels; ++pos) at(pos) = uint8_t(get(kColours));
                break;
            default:
                return false;
            }
            if (br.Overrun()) return false;
        }
    }
    return true;
}

namespace {
// binkw32's YUV to RGB (its YUV_init tables): every term a multiple of 1/32768 truncated toward zero, the sum clamped
// to 0..255; luma (Y - 16) * 1.16437 and 0 at Y <= 16; red adds 2.01724 times the third plane, blue 1.59598 times
// the second, green 0.81299 times 128 minus the second and 0.39175 times 128 minus the third (each centred on 128).
struct ColourTables {
    static constexpr int kLevels = 256, kTermUnit = 32768, kBlack = 16, kZero = 128;
    int16_t luma[kLevels], red[kLevels], blue[kLevels], green1[kLevels], green2[kLevels];
    ColourTables() {
        constexpr int32_t kLuma = 38154, kRed = 66101, kBlue = 52299, kGreen1 = 26639, kGreen2 = 12837;
        auto term = [](int32_t x, int32_t k) { return int16_t(x * k / kTermUnit); };  // truncated toward zero
        for (int i = 0; i < kLevels; ++i) {
            luma[i] = i > kBlack ? term(i - kBlack, kLuma) : int16_t(0);
            red[i] = term(i - kZero, kRed);
            blue[i] = term(i - kZero, kBlue);
            green1[i] = term(kZero - i, kGreen1);
            green2[i] = term(kZero - i, kGreen2);
        }
    }
};
const ColourTables& Colours() {
    static const ColourTables t;
    return t;
}
}  // namespace

void BinkToRgb24(const BinkDecoder& d, uint8_t* dst, int32_t pitch) {
    const ColourTables& t = Colours();
    const uint8_t* yp = d.Plane(0);
    const uint8_t* p1 = d.Plane(1);
    const uint8_t* p2 = d.Plane(2);
    const uint32_t ys = d.Stride(0), cs = d.Stride(1);
    for (uint32_t y = 0; y < d.Height(); ++y) {
        uint8_t* row = dst + ptrdiff_t(y) * pitch;
        for (uint32_t x = 0; x < d.Width(); ++x) {
            const int32_t l = t.luma[yp[y * ys + x]];
            const uint8_t a = p1[(y >> 1) * cs + (x >> 1)], b = p2[(y >> 1) * cs + (x >> 1)];
            uint8_t* px = row + size_t(x) * kRgbBytes;  // blue, green, red
            px[kRgbBytes - 1 - kRedByte] = Clamp8(l + t.red[b]);
            px[kRgbBytes - 1 - kGreenByte] = Clamp8(l + t.green1[a] + t.green2[b]);
            px[kRgbBytes - 1 - kBlueByte] = Clamp8(l + t.blue[a]);
        }
    }
}

namespace {
// The frame as pixels of type Pixel; pack makes one of (red, green, blue).
template <class Pixel, class Pack>
void BinkToPixels(const BinkDecoder& d, uint8_t* dst, int32_t pitch, Pack&& pack) {
    const ColourTables& t = Colours();
    const uint8_t* yp = d.Plane(0);
    const uint8_t* p1 = d.Plane(1);
    const uint8_t* p2 = d.Plane(2);
    const uint32_t ys = d.Stride(0), cs = d.Stride(1);
    for (uint32_t y = 0; y < d.Height(); ++y) {
        Pixel* row = reinterpret_cast<Pixel*>(dst + ptrdiff_t(y) * pitch);
        for (uint32_t x = 0; x < d.Width(); ++x) {
            const int32_t l = t.luma[yp[y * ys + x]];
            const uint8_t a = p1[(y >> 1) * cs + (x >> 1)], b = p2[(y >> 1) * cs + (x >> 1)];
            const uint32_t r = Clamp8(l + t.red[b]), g = Clamp8(l + t.green1[a] + t.green2[b]), bl = Clamp8(l + t.blue[a]);
            row[x] = pack(r, g, bl);
        }
    }
}
}  // namespace

void BinkToRgb16(const BinkDecoder& d, uint8_t* dst, int32_t pitch, bool green6) {
    BinkToPixels<uint16_t>(d, dst, pitch, [&](uint32_t r, uint32_t g, uint32_t b) { return PackRgb16(r, g, b, green6); });
}

void BinkToRgb32(const BinkDecoder& d, uint8_t* dst, int32_t pitch) { BinkToPixels<uint32_t>(d, dst, pitch, PackRgb32); }

}  // namespace app::media
