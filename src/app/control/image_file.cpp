#include "app/control/image_file.h"

#include <cstdio>

#ifdef _WIN32
#include <windows.h>
#endif

namespace app::control {

namespace {
constexpr int kRgb = 3, kWhole = 255, kFiveBits = 31, kSixBits = 63;
constexpr uint32_t kAdlerBase = 65521, kAdlerLow = 0xffff;
// A .bmp's both headers, the second's size, its bits of a pixel, 72 dots an inch.
constexpr uint32_t kBmpHead = 54, kBmpInfo = 40, kDotsPerMetre = 2835;
constexpr uint16_t kBmpBits = 24;
void Put32Be(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(uint8_t(v >> 24));
    out.push_back(uint8_t(v >> 16));
    out.push_back(uint8_t(v >> 8));
    out.push_back(uint8_t(v));
}
void Put32Le(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(uint8_t(v));
    out.push_back(uint8_t(v >> 8));
    out.push_back(uint8_t(v >> 16));
    out.push_back(uint8_t(v >> 24));
}
void Put16Le(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(uint8_t(v));
    out.push_back(uint8_t(v >> 8));
}
void Chunk(std::vector<uint8_t>& out, const char type[4], const std::vector<uint8_t>& data) {
    Put32Be(out, uint32_t(data.size()));
    const size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    Put32Be(out, Crc32(out.data() + start, out.size() - start));
}
}  // namespace

std::vector<uint8_t> Rgb565ToRgb(const uint16_t* pixels, int width, int height) {
    std::vector<uint8_t> rgb(size_t(width) * size_t(height) * kRgb);
    for (size_t i = 0, n = size_t(width) * size_t(height); i < n; ++i) {
        const uint16_t p = pixels[i];
        const int r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
        rgb[i * kRgb + 0] = uint8_t(r * kWhole / kFiveBits);
        rgb[i * kRgb + 1] = uint8_t(g * kWhole / kSixBits);
        rgb[i * kRgb + 2] = uint8_t(b * kWhole / kFiveBits);
    }
    return rgb;
}

std::vector<uint8_t> SurfaceToRgb(const h3::ui::Bitmap16& frame) {
    std::vector<uint8_t> rgb;
    rgb.reserve(size_t(frame.Width()) * size_t(frame.Height()) * h3::res::kRgbBytes);
    for (int y = 0; y < frame.Height(); ++y)
        for (int x = 0; x < frame.Width(); ++x) {
            const uint32_t c = frame.PixelRgb(x, y);
            for (int shift : {h3::res::kDeepRedShift, h3::res::kDeepGreenShift, 0}) rgb.push_back(uint8_t(c >> shift));
        }
    return rgb;
}

uint32_t Crc32(const uint8_t* data, size_t size, uint32_t crc) {
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t n = 0; n < 256; ++n) {
            uint32_t c = n;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
            table[n] = c;
        }
        ready = true;
    }
    crc = ~crc;
    for (size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
    return ~crc;
}

uint32_t Adler32(const uint8_t* data, size_t size, uint32_t adler) {
    uint32_t a = adler & kAdlerLow, b = adler >> 16;
    for (size_t i = 0; i < size; ++i) {
        a = (a + data[i]) % kAdlerBase;
        b = (b + a) % kAdlerBase;
    }
    return (b << 16) | a;
}

std::vector<uint8_t> EncodePng(const std::vector<uint8_t>& rgb, int width, int height) {
    // The raw scanlines: filter byte 0 (none), then the row's RGB.
    const size_t rowBytes = size_t(width) * 3;
    std::vector<uint8_t> raw;
    raw.reserve((rowBytes + 1) * size_t(height));
    for (int y = 0; y < height; ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), rgb.begin() + std::ptrdiff_t(size_t(y) * rowBytes),
                   rgb.begin() + std::ptrdiff_t(size_t(y + 1) * rowBytes));
    }
    // zlib stream: header (deflate, 32K window, no preset dictionary, fastest), stored blocks, Adler-32.
    std::vector<uint8_t> z = {0x78, 0x01};
    size_t at = 0;
    do {
        const size_t n = raw.size() - at < 65535 ? raw.size() - at : 65535;
        const bool last = at + n == raw.size();
        z.push_back(last ? 1 : 0);
        Put16Le(z, uint16_t(n));
        Put16Le(z, uint16_t(~n));
        z.insert(z.end(), raw.begin() + std::ptrdiff_t(at), raw.begin() + std::ptrdiff_t(at + n));
        at += n;
    } while (at < raw.size());
    Put32Be(z, Adler32(raw.data(), raw.size()));

    std::vector<uint8_t> out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    std::vector<uint8_t> ihdr;
    Put32Be(ihdr, uint32_t(width));
    Put32Be(ihdr, uint32_t(height));
    ihdr.push_back(8);  // bit depth
    ihdr.push_back(2);  // colour type: RGB
    ihdr.push_back(0);  // compression
    ihdr.push_back(0);  // filter
    ihdr.push_back(0);  // interlace
    Chunk(out, "IHDR", ihdr);
    Chunk(out, "IDAT", z);
    Chunk(out, "IEND", {});
    return out;
}

std::vector<uint8_t> EncodeBmp(const std::vector<uint8_t>& rgb, int width, int height) {
    const uint32_t rowBytes = (uint32_t(width) * 3 + 3) & ~3u;
    const uint32_t dataSize = rowBytes * uint32_t(height);
    std::vector<uint8_t> out = {'B', 'M'};
    Put32Le(out, kBmpHead + dataSize);  // file size
    Put32Le(out, 0);
    Put32Le(out, kBmpHead);  // pixel data offset
    Put32Le(out, kBmpInfo);
    Put32Le(out, uint32_t(width));
    Put32Le(out, uint32_t(height));  // bottom-up
    Put16Le(out, 1);
    Put16Le(out, kBmpBits);
    Put32Le(out, 0);
    Put32Le(out, dataSize);
    Put32Le(out, kDotsPerMetre);
    Put32Le(out, kDotsPerMetre);
    Put32Le(out, 0);
    Put32Le(out, 0);
    for (int y = height - 1; y >= 0; --y) {
        const size_t row = size_t(y) * size_t(width) * 3;
        for (int x = 0; x < width; ++x) {
            out.push_back(rgb[row + size_t(x) * kRgb + 2]);
            out.push_back(rgb[row + size_t(x) * kRgb + 1]);
            out.push_back(rgb[row + size_t(x) * kRgb + 0]);
        }
        for (uint32_t pad = uint32_t(width) * kRgb; pad < rowBytes; ++pad) out.push_back(0);
    }
    return out;
}

bool WriteFileBytes(const std::string& path, const std::vector<uint8_t>& bytes) {
#ifdef _WIN32
    // The path is UTF-8 (it came in JSON): opened through its UTF-16 form.
    const int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    if (n <= 0) return false;
    std::wstring wide(size_t(n), L' ');
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wide[0], n);
    FILE* f = _wfopen(wide.c_str(), L"wb");
#else
    FILE* f = std::fopen(path.c_str(), "wb");
#endif
    if (!f) return false;
    const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    return std::fclose(f) == 0 && ok;
}

}  // namespace app::control
