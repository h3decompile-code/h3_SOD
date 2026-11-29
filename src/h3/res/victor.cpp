#include "h3/res/victor.h"

#include <algorithm>
#include <cstring>

namespace h3::res::victor {

namespace {

constexpr int kUnsupportedBitDepth = -26;
constexpr int kInputCapacity = 65540;  // victorPcxInputCapacity
constexpr uint32_t kHeaderBytes = 40;  // BITMAPINFOHEADER
// Bigger blocks than this are not reproduced (the original's GlobalAlloc / new[] may or may not get them).
constexpr uint64_t kMaxBlock = uint64_t(256) << 20;

enum Mode { kInvalid = -16, kIndexed = 1, kMonochrome = 2, kFourPlane = 3, kNibble = 4, kRgb = 5 };
// g_victorPcxScratchRows: decoded rows the input buffer keeps after its 65540 bytes, by mode.
constexpr int kScratchRows[5] = {1, 1, 1, 2, 2};
// g_victorPcxDefaultPalette: the 16 EGA colours.
constexpr uint8_t kDefaultPalette[48] = {0,   0,  0,   0,   0,   168, 0,   168, 0,   0,   168, 168, 168, 0,   0,   168,
                                         0,   168, 168, 84,  0,   168, 168, 168, 84,  84,  84,  84,  84,  252, 84,  252,
                                         84,  84,  252, 252, 252, 84,  84,  252, 84,  252, 252, 252, 84,  252, 252, 252};

uint16_t U16(const std::vector<uint8_t>& f, size_t off) { return uint16_t(f[off] | f[off + 1] << 8); }

// victorInitializeGrayscalePalette GOG 0x6039c0 (victorUploadPalette GOG 0x603810 after it: no GDI bitmap, nothing).
void InitializeGrayscalePalette(Image& img) {
    int step = 255;
    if (!img.allocated || img.bitCount == 24) return;
    int colors = int(img.clrUsed);
    if (!colors && img.bitCount != 24) colors = 1 << img.bitCount;
    img.colors = colors;
    if (colors > 2) {
        img.imgtype = 1;
        step = 256 / colors;
    }
    for (int i = 0, shade = 0; i < img.colors; ++i, shade += step) {
        uint8_t* q = img.Pal(i);
        q[0] = q[1] = q[2] = uint8_t(shade);
        q[3] = 0;
    }
}

}  // namespace

// allocimage GOG 0x603590 -> victorAllocateImage GOG 0x6035c0 (useDibSection 0). 1 is returned for a block this port
// does not take (not reproduced).
int AllocImage(Image& img, int width, int height, int bitsPerPixel) {
    img = Image{};
    if (bitsPerPixel == 4) bitsPerPixel = 8;
    if (bitsPerPixel != 1 && bitsPerPixel != 8 && bitsPerPixel != 24) return kUnsupportedBitDepth;
    if (!width || !height) return -1;
    img.colors = bitsPerPixel == 24 ? 0 : 1 << bitsPerPixel;
    const uint64_t paletteBytes = uint64_t(img.colors) * 4;
    const int64_t stride = ((int64_t(bitsPerPixel) * width + 31) >> 3) & ~int64_t(3);
    const int64_t imageBytes = stride * height;
    if (stride <= 0 || imageBytes <= 0 || uint64_t(imageBytes) + paletteBytes + kHeaderBytes > kMaxBlock) return 1;
    img.block.assign(size_t(kHeaderBytes + paletteBytes + uint64_t(imageBytes)), 0);  // the pixels' bytes undefined
    img.allocated = true;
    img.biWidth = width;
    img.biHeight = height;
    img.bitCount = uint16_t(bitsPerPixel);
    img.clrUsed = uint32_t(img.colors);  // biClrImportant = biClrUsed = colours
    img.compression = 0;
    InitializeGrayscalePalette(img);
    img.ibuff = uint32_t(kHeaderBytes + paletteBytes);
    img.buffwidth = uint32_t(stride);
    img.endx = uint32_t(width - 1);
    img.endy = uint32_t(height - 1);
    return 0;
}

namespace {

// victorValidateImage GOG 0x6038b0.
int ValidateImage(Image& img) {
    if (!img.allocated) return -42;  // IsBadReadPtr(m_ibuff, 1)
    const uint32_t maxWidth = img.bitCount == 1 ? 65535 : 32768;
    if (img.stx > img.endx) std::swap(img.stx, img.endx);
    if (img.sty > img.endy) std::swap(img.sty, img.endy);
    if (img.endx >= uint32_t(img.biWidth) || img.endx >= maxWidth || img.endy >= uint32_t(img.biHeight) ||
        img.endy >= 32768)
        return -1;
    if (uint32_t(int(img.bitCount) * img.biWidth / 8) > img.buffwidth) return -1;
    int status = 0;
    if (img.bitCount != 8 && img.bitCount != 24) status = kUnsupportedBitDepth;
    if (img.compression) return -12;
    return status;
}

// victorValidateBitmap GOG 0x6039a0: an unsupported depth is fine for a 1-bit image.
int ValidateBitmap(Image& img) {
    int status = ValidateImage(img);
    if (status == kUnsupportedBitDepth && img.bitCount == 1) status = 0;
    return status;
}

// victorReadPcxPalette GOG 0x6043d0: the palette of a version 3 (2) or 3.0+ (5) file that is not 24-bit: 256 colours
// from the 769 bytes at the end when they start with 12, otherwise (and for up to 16 colours) the header's 16.
int ReadPcxPalette(const std::vector<uint8_t>& file, Image& img) {
    PcxData d;
    if (PcxInfo(file, d).value_or(-16) != 0) return -16;
    int colors = 0;
    if ((d.version == 5 || d.version == 2) && (d.bitsPerPixel != 8 || d.planes != 3)) {
        colors = 1 << (d.bitsPerPixel * d.planes);
        uint8_t buffer[770] = {};
        bool fromEnd = false;
        if (colors == 256) {
            // _llseek(-769, end) fails on a shorter file: the read then starts at 0 (its first byte is 10, never 12).
            const size_t at = file.size() >= 769 ? file.size() - 769 : 0;
            const size_t n = std::min<size_t>(769, file.size() - at);
            std::memcpy(buffer, file.data() + at, n);
            if (buffer[0] == 12) fromEnd = true;
            else colors = 16;
        } else if (colors > 16) {
            colors = 16;
        }
        if (!fromEnd) {
            std::memset(buffer + 1, 0, 769);
            const size_t n = file.size() > 16 ? std::min<size_t>(size_t(colors) * 3, file.size() - 16) : 0;
            std::memcpy(buffer + 1, file.data() + 16, n);
        }
        for (int i = 0; i < colors; ++i) {
            uint8_t* q = img.Pal(i);
            q[0] = buffer[1 + 3 * i + 2];
            q[1] = buffer[1 + 3 * i + 1];
            q[2] = buffer[1 + 3 * i];
            q[3] = 0;
        }
    }
    return colors;
}

// victorUnpackFourPlanes GOG 0x604570: pixel x of four 1-bit planes (stride planeStride) to one byte each.
void UnpackFourPlanes(uint8_t* destination, const uint8_t* source, int planeStride, int pixels) {
    for (int x = 0; x < pixels; ++x) {
        const uint8_t* p = source + x / 8;
        const int bit = 7 - x % 8;
        destination[x] = uint8_t(((p[0] >> bit) & 1) | (((p[planeStride] >> bit) & 1) << 1) |
                                 (((p[2 * planeStride] >> bit) & 1) << 2) | (((p[3 * planeStride] >> bit) & 1) << 3));
    }
}

// victorConvertRgbPlanesToBgr GOG 0x6045e0: three planes of stride bytes (R, G, B) to B, G, R pixels.
void ConvertRgbPlanesToBgr(uint8_t* destination, const uint8_t* source, int stride) {
    for (int x = 0; x < stride; ++x) {
        destination[3 * x] = source[x + 2 * stride];
        destination[3 * x + 1] = source[x + stride];
        destination[3 * x + 2] = source[x];
    }
}

// The run-length decoder with the bound of the input bytes ever written: false when it would read past them.
bool DecodeChecked(uint8_t* input, size_t at, size_t written, uint8_t* destination, int count, int& consumed) {
    // The longest a call can read: two bytes per output byte.
    if (at + 2 * size_t(count > 0 ? count : 0) > written) {
        // Decode on a copy bounded by `written` to see whether it really reads past.
        size_t p = at;
        int left = count;
        while (left > 0) {
            if (p >= written) return false;
            int run = 1;
            if (input[p] > 0xc0) {
                run = input[p] & 0x3f;
                if (p + 1 >= written) return false;
                ++p;
            }
            ++p;
            left -= run;
        }
    }
    consumed = DecodeRleBytes(destination, input + at, count);
    return true;
}

}  // namespace

// loadpcx GOG 0x603e00. nullopt: not reproduced (see victor.h).
std::optional<int> LoadPcx(const std::vector<uint8_t>& file, Image& img, uint32_t* rowsLeft) {
    if (rowsLeft) *rowsLeft = 0;
    int status = ValidateBitmap(img);
    if (status) return status;
    PcxData d;
    const std::optional<int> info = PcxInfo(file, d);
    if (!info) return std::nullopt;
    if (*info) return *info;
    uint32_t height = img.endy - img.sty + 1;
    if (height > d.length) height = d.length;
    uint32_t width = img.endx - img.stx + 1;
    if (width > d.width) width = d.width;
    int mode = kInvalid;
    if (d.planes == 1) {
        if (d.bitsPerPixel == 8) mode = kIndexed;
        else if (d.bitsPerPixel == 1) mode = kMonochrome;
        else if (d.bitsPerPixel == 4) mode = kNibble;
    } else if (d.planes == 4 && d.bitsPerPixel == 1) {
        mode = kFourPlane;
    } else if (d.planes == 3 && d.bitsPerPixel == 8) {
        mode = kRgb;
    }
    if (mode == kInvalid) return int(kInvalid);
    // The 1-bit rows go in through victorInsertBits from the image's first column; only a byte-aligned first column
    // is reproduced (the importers' images start at 0).
    if (mode == kMonochrome && (img.stx & 7)) return std::nullopt;
    const int bpl = d.bytesPerLine;
    const uint32_t need =
        mode == kNibble ? (width + 1) / 2 : mode == kFourPlane || mode == kMonochrome ? (width + 7) / 8 : width;
    if (bpl <= 0 || need > uint32_t(bpl)) return std::nullopt;  // a row wider than the decoded bytes
    const int encodedRowBytes = bpl * d.planes;
    std::vector<uint8_t> input(size_t(kInputCapacity) + size_t(kScratchRows[mode - 1]) * size_t(encodedRowBytes));
    const size_t decoded = kInputCapacity, planeStart = size_t(kInputCapacity) + size_t(encodedRowBytes);
    size_t plane = planeStart;
    size_t filePos = 128;  // _llseek(file, 128, 0)
    size_t written = 0;    // the input bytes ever written by a read
    int consumed = 0, refillAt = 0, buffered = 0, planesRemaining = 3;
    const int decodeBytes = mode == kRgb ? bpl : encodedRowBytes;
    int64_t destination = int64_t(img.ibuff) + int64_t(img.biHeight - int32_t(img.sty) - 1) * img.buffwidth +
                          ((int64_t(img.bitCount) * img.stx) >> 3);
    const uint32_t copyBytes = (img.bitCount >> 3) * width;
    uint32_t rowsRemaining = height;
    while (rowsRemaining) {
        if (consumed >= refillAt) {
            const int remaining = buffered - consumed >= 0 ? buffered - consumed : 0;
            std::memmove(input.data(), input.data() + consumed, size_t(remaining));
            const size_t want = size_t(kInputCapacity - remaining);
            const size_t got = filePos < file.size() ? std::min(want, file.size() - filePos) : 0;
            std::memcpy(input.data() + remaining, file.data() + filePos, got);
            filePos += got;
            buffered = int(got) + remaining;
            written = std::max(written, size_t(buffered));
            if (!buffered) break;
            const int limit = buffered - 2 * encodedRowBytes;
            refillAt = limit <= 0 ? buffered : limit;
            consumed = 0;
        }
        int took = 0;
        if (!DecodeChecked(input.data(), size_t(consumed), written, input.data() + decoded, decodeBytes, took))
            return std::nullopt;  // run-length data past the bytes read
        consumed += took;
        const uint32_t writeBytes = mode == kMonochrome ? (width + 7) / 8 : copyBytes;
        if (destination < 0 || uint64_t(destination) + writeBytes > img.block.size()) return std::nullopt;
        uint8_t* dst = img.block.data() + destination;
        uint8_t* dec = input.data() + decoded;
        switch (mode) {
        case kNibble: {
            int pixels = int(width);
            int packed = (pixels + 1) / 2 - 1;
            do {
                int value;
                if (!(pixels & 1)) {
                    value = dec[packed] & 15;
                } else {
                    value = dec[packed] >> 4;
                    --packed;
                }
                dec[pixels - 1] = uint8_t(value);
            } while (--pixels);
            std::memcpy(dst, dec, copyBytes);
            break;
        }
        case kFourPlane:
            UnpackFourPlanes(dst, dec, bpl, int(width));
            break;
        case kMonochrome:
            InsertBits(dst, dec, int(img.stx), int(width));
            break;
        case kRgb:
            std::memcpy(input.data() + plane, dec, width);
            plane += width;
            if (--planesRemaining) continue;
            planesRemaining = 3;
            plane = planeStart;
            ConvertRgbPlanesToBgr(dec, input.data() + planeStart, int(width));
            std::memcpy(dst, dec, copyBytes);
            break;
        default:  // kIndexed
            std::memcpy(dst, dec, copyBytes);
            break;
        }
        destination -= img.buffwidth;
        --rowsRemaining;
    }
    // The data ended before the last row: the rest of the rows stay as the block held them (the importers' GlobalAlloc
    // block: undefined there, they refuse), the palette work still runs.
    if (rowsRemaining) {
        if (!rowsLeft) return std::nullopt;
        *rowsLeft = rowsRemaining;
    }
    // The palette.
    img.colors = ReadPcxPalette(file, img);
    if (img.colors == 2 && std::memcmp(img.Pal(0), img.Pal(1), 3) == 0) img.colors = 0;
    img.imgtype &= ~1;
    if (!img.colors) {
        if (mode == kFourPlane || mode == kNibble) {
            img.colors = 16;
            for (int i = 0; i < 16; ++i) {
                uint8_t* q = img.Pal(i);
                q[2] = kDefaultPalette[i * 3];
                q[1] = kDefaultPalette[i * 3 + 1];
                q[0] = kDefaultPalette[i * 3 + 2];
            }
        } else {
            InitializeGrayscalePalette(img);
        }
    }
    return 0;
}

namespace {

// victorMinimumDimensions GOG 0x603ac0.
void MinimumDimensions(const Image& a, const Image& b, uint32_t& height, uint32_t& width) {
    const uint32_t bw = b.endx - b.stx + 1, bh = b.endy - b.sty + 1;
    width = a.endx - a.stx + 1;
    height = a.endy - a.sty + 1;
    if (width > bw) width = bw;
    if (height > bh) height = bh;
}

// flipimage GOG 0x603b20 of an image onto itself (the importers' call): the rows top to bottom. 8 and 24 bits only
// here (the 1-bit path is never reached: loadpcx refuses those).
// not ported: victorExtractBits GOG 0x6047b0, victorInsertBits GOG 0x604720 — the 1-bit path: the importers refuse a
// 1-bit image before the copy (they read 8 / 24 bits per pixel of it).
int FlipImage(Image& img) {
    int status = ValidateBitmap(img);
    if (status) return status;
    uint32_t width = 0, height = 0;
    MinimumDimensions(img, img, height, width);
    const size_t rowBytes = size_t(img.bitCount >> 3) * width;
    std::vector<uint8_t> temporary(rowBytes);
    uint32_t rows = (height + 1) >> 1;
    const int64_t top0 = int64_t(img.ibuff) + int64_t(img.biHeight - int32_t(img.sty) - 1) * img.buffwidth +
                         (int64_t(img.bitCount) * img.stx) / 8;
    int64_t top = top0, bottom = top0 - int64_t(height - 1) * img.buffwidth;
    while (rows--) {
        uint8_t* t = img.block.data() + top;
        uint8_t* b = img.block.data() + bottom;
        std::memcpy(temporary.data(), t, rowBytes);
        std::memcpy(t, b, rowBytes);
        std::memcpy(b, temporary.data(), rowBytes);
        top -= img.buffwidth;
        bottom += img.buffwidth;
    }
    return 0;
}

}  // namespace

// pcxinfo GOG 0x6042a0.
std::optional<int> PcxInfo(const std::vector<uint8_t>& file, PcxData& d) {
    d = PcxData{};
    // _lread of the 128-byte header: a shorter file leaves the rest of the stack buffer as it was.
    if (file.size() < 3) return std::nullopt;
    if (file[0] != 10 || file[2] != 1) return -16;
    if (file.size() < 128) return std::nullopt;
    d.version = file[1];
    d.width = uint32_t(int(U16(file, 8)) - int(U16(file, 4)) + 1);
    d.length = uint32_t(int(U16(file, 10)) - int(U16(file, 6)) + 1);
    d.planes = file[65];
    d.bytesPerLine = U16(file, 66);
    d.paletteType = U16(file, 68);
    d.bitsPerPixel = file[3];
    d.vbitcount = d.bitsPerPixel * d.planes;
    if ((d.bitsPerPixel == 1 && d.planes == 4) || d.bitsPerPixel == 4) d.vbitcount = 8;
    return 0;
}

// victorDecodeRleBytes GOG 0x604510.
int DecodeRleBytes(uint8_t* destination, uint8_t* source, int count) {
    uint8_t* s = source;
    while (count > 0) {
        int run = 1;
        uint8_t value = *s++;
        if (value > 0xc0) {
            run = value & 0x3f;
            value = *s++;
        }
        while (run > 0) {
            if (count == 0) {
                // The run does not fit: its rest goes back over its two bytes for the next call.
                s -= 2;
                *s = uint8_t(0xc0 + run);
                return int(s - source);
            }
            --run;
            --count;
            *destination++ = value;
        }
    }
    return int(s - source);
}

// Bitmap816::Bitmap816(name, path, ...) GOG 0x44f8d0 + Bitmap816::importPCXFile GOG 0x44fa40.
std::optional<DiskPcx8> ImportPcx8(const std::vector<uint8_t>& file, const std::string& path, const std::string& name,
                                   const PixelFormat& fmt) {
    if (path.size() + name.size() + 1 > 264) return std::nullopt;  // strcpy/strcat into char[264]
    DiskPcx8 out;
    out.pcx.name = name.substr(0, 12);
    PcxData d;
    const std::optional<int> info = PcxInfo(file, d);
    if (!info) return std::nullopt;
    if (*info) return out;  // importPCXFile returns 1: the bitmap stays 0 x 0
    const int32_t w = int32_t(d.width), h = int32_t(d.length);
    if (w < 0 || h < 0 || uint64_t(w) * uint64_t(h) > kMaxBlock) return std::nullopt;  // new[] of the map
    Image img;
    // allocimage's failure (an unsupported depth, a zero size) leaves the imgdes zeroed: the palette loop below and
    // freeimage read through its null pointers.
    if (AllocImage(img, int(d.width), int(d.length), d.bitsPerPixel * d.planes) != 0) return std::nullopt;
    uint32_t rowsLeft = 0;
    const std::optional<int> loaded = LoadPcx(file, img, &rowsLeft);
    if (!loaded || rowsLeft) return std::nullopt;  // rows left as GlobalAlloc gave them
    // The copy reads the image's rows: only an 8-bit image that loadpcx filled is defined there.
    if (*loaded != 0 || FlipImage(img) != 0 || img.bitCount != 8) return std::nullopt;
    Pcx8& p = out.pcx;
    p.width = w;
    p.height = h;
    p.scanline = w;
    p.bufSize = uint32_t(w) * uint32_t(h);
    p.pixels.assign(size_t(p.bufSize), 0);
    for (int32_t y = 0; y < h; ++y)
        std::memcpy(p.pixels.data() + size_t(y) * size_t(w), img.block.data() + img.ibuff + size_t(y) * img.buffwidth,
                    size_t(w));
    {
        Palette888 rgb{};
        for (int i = 0; i < 256; ++i) {
            const uint8_t* q = img.Pal(i);
            rgb[size_t(i) * 3] = q[2];
            rgb[size_t(i) * 3 + 1] = q[1];
            rgb[size_t(i) * 3 + 2] = q[0];
        }
        p.pal16 = PaletteFromBits(rgb, fmt);  // ((c >> (8 - bits)) << shift) per channel, as TPalette16's conversion
    }
    // freeimage GOG 0x6037a0: the block goes with img.
    return out;
}

// Bitmap24Bit::Bitmap24Bit(name, path) GOG 0x44ee00 + Bitmap24Bit::importPCXFile GOG 0x44eef0.
std::optional<Pcx24> ImportPcx24(const std::vector<uint8_t>& file, const std::string& path, const std::string& name) {
    if (path.size() + name.size() + 1 > 261) return std::nullopt;  // strcpy/strcat into char[261]
    Pcx24 out;
    out.name = name.substr(0, 12);
    PcxData d;
    const std::optional<int> info = PcxInfo(file, d);
    if (!info) return std::nullopt;
    if (*info) return out;  // importPCXFile returns 1: 0 x 0
    const int32_t w = int32_t(d.width), h = int32_t(d.length);
    if (w < 0 || h < 0 || uint64_t(w) * uint64_t(h) * 3 > kMaxBlock) return std::nullopt;
    Image img;
    // allocimage's failure leaves the imgdes zeroed: freeimage reads its null header.
    if (AllocImage(img, int(d.width), int(d.length), d.bitsPerPixel * d.planes) != 0) return std::nullopt;
    uint32_t rowsLeft = 0;
    const std::optional<int> loaded = LoadPcx(file, img, &rowsLeft);
    if (!loaded || rowsLeft) return std::nullopt;  // rows left as GlobalAlloc gave them
    // GetPitch() = 3 * width bytes per row: only a 24-bit image that loadpcx filled is defined there.
    if (*loaded != 0 || FlipImage(img) != 0 || img.bitCount != 24) return std::nullopt;
    out.width = w;
    out.height = h;
    out.bufSize = uint32_t(w) * uint32_t(h) * 3u;
    out.pixels.assign(size_t(out.bufSize), 0);
    for (int32_t y = 0; y < h; ++y)
        std::memcpy(out.pixels.data() + size_t(y) * size_t(w) * 3,
                    img.block.data() + img.ibuff + size_t(y) * img.buffwidth, size_t(w) * 3);
    // freeimage GOG 0x6037a0: the block goes with img.
    return out;
}

// g_victorLeadingBits 0x644120 / g_victorTrailingBits 0x644128: the bits before / after an inclusive bit range.
static const uint8_t kVictorLeadingBits[8] = {0, 0x80, 0xc0, 0xe0, 0xf0, 0xf8, 0xfc, 0xfe};
static const uint8_t kVictorTrailingBits[8] = {0x7f, 0x3f, 0x1f, 0x0f, 7, 3, 1, 0};

// victorInsertBits GOG 0x604720 (stdcall): the destination pointer itself is not advanced by offset / 8.
void InsertBits(uint8_t* destination, const uint8_t* source, int offset, int count) {
    const int shift = offset & 7;
    const uint8_t mask = kVictorTrailingBits[(shift + count - 1) & 7];
    const uint8_t saved = uint8_t(destination[(shift + count - 1) / 8] & mask);
    *destination &= kVictorLeadingBits[shift];
    while (count > 0) {
        const uint8_t bits = uint8_t(*source >> shift);
        count += shift - 8;
        *destination |= bits;
        if (count <= 0) break;
        *++destination = uint8_t(*source << (8 - shift));
        count -= shift;
        ++source;
    }
    *destination = uint8_t((*destination & ~mask) | saved);
}

// victorExtractBits GOG 0x6047b0 (stdcall).
void ExtractBits(uint8_t* destination, const uint8_t* source, int offset, int count) {
    offset &= 7;
    const uint8_t mask = kVictorTrailingBits[(count - 1) & 7];
    while (count > 0) {
        *destination = uint8_t(*source << offset);
        count += offset - 8;
        if (count <= 0) break;
        *destination |= uint8_t(*++source >> (8 - offset));
        count -= offset;
        if (count <= 0) break;
        ++destination;
    }
    *destination &= uint8_t(~mask);
}

}  // namespace h3::res::victor
