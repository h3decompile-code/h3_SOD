#include "h3/res/overlay.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <vector>

#include "h3/core/text.h"
#include "h3/res/loader.h"
#include "h3/res/pixel.h"
#include "h3/res/res_types.h"

namespace h3::res {
namespace {

constexpr size_t kNameChars = 12;       // a resource's name
constexpr uint16_t kBmpMagic = 0x4d42;  // "BM"
constexpr size_t kBmpFileHeader = 14, kBmpInfoHeader = 0x28;
constexpr size_t kBmpPaletteAt = 0x36;  // HD reads the palette there whatever the header's size field says
constexpr size_t kPaletteEntries = 256;

struct BmpHeader {
    uint32_t pixelsAt = 0;
    int32_t width = 0, height = 0;
};

// The whole file; false: it cannot be opened.
bool ReadFile(const std::string& path, std::vector<uint8_t>& out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out.assign(size > 0 ? size_t(size) : 0, 0);
    if (!out.empty()) out.resize(std::fread(out.data(), 1, out.size(), f));
    std::fclose(f);
    return true;
}

// Both decoders' checks: "BM", no compression, the bit count, a positive size (0x010d6770 / 0x010d3ce0 refuse the
// rest: a top-down .bmp has a negative height). Not reproduced: a file cut inside its headers (HD goes on with
// undefined stack bytes) and a size whose pixels are not in the file (undefined heap bytes); such pixels are 0 here
// while the row data can still exist, and a picture over 2^31 bytes is refused, as HD's allocation fails.
bool ParseBmpHeader(const std::vector<uint8_t>& d, int bits, BmpHeader& h) {
    if (d.size() < kBmpFileHeader + kBmpInfoHeader) return false;
    uint16_t magic, bitCount;
    uint32_t compression;
    std::memcpy(&magic, d.data(), 2);
    std::memcpy(&h.pixelsAt, d.data() + 10, 4);
    std::memcpy(&h.width, d.data() + kBmpFileHeader + 4, 4);
    std::memcpy(&h.height, d.data() + kBmpFileHeader + 8, 4);
    std::memcpy(&bitCount, d.data() + kBmpFileHeader + 14, 2);
    std::memcpy(&compression, d.data() + kBmpFileHeader + 16, 4);
    if (magic != kBmpMagic || compression != 0 || bitCount != bits) return false;
    if (h.width < 1 || h.height < 1) return false;
    const int64_t row = (int64_t(h.width) * bits + 31) / 32 * 4;
    return row * h.height <= INT32_MAX;
}

// The bytes [at, at + size) of the file; what is past its end stays 0.
void CopyFrom(const std::vector<uint8_t>& d, uint64_t at, uint8_t* out, size_t size) {
    if (at >= d.size()) return;
    const size_t have = size_t(d.size() - at);
    std::memcpy(out, d.data() + at, size < have ? size : have);
}

uint16_t To565(uint8_t r, uint8_t g, uint8_t b) { return uint16_t((r >> 3) << 11 | (g >> 2) << 5 | b >> 3); }

}  // namespace

bool FileOverlay::NameLess::operator()(const std::string& a, const std::string& b) const {
    return StrCmpI(a.c_str(), b.c_str()) < 0;
}

int FileOverlay::AddFolder(const std::string& folder) {
    int n = 0;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type;
        if (it->is_directory(type) || type) continue;
        std::string name;
        try {
            name = it->path().filename().string();
        } catch (const std::system_error&) {
            continue;  // not in the system's code page: no resource name matches it
        }
        if (name.empty() || name[0] == '.') continue;
        files_[name] = folder + "\\" + name;
        ++n;
    }
    return n;
}

const std::string* FileOverlay::Find(const char* name) const {
    if (!name) return nullptr;
    const char* slash = std::strrchr(name, '\\');
    const auto it = files_.find(slash ? slash + 1 : name);
    return it == files_.end() ? nullptr : &it->second;
}

std::string OverlayPictureName(const char* name) {
    std::string s;
    while (s.size() < kNameChars && name[s.size()]) s += name[s.size()];
    static const char kExt[] = {'b', 'm', 'p'};
    for (int i = 0; i < 3; ++i) {
        const int at = int(s.size()) - 3 + i;
        if (at >= 0) s[size_t(at)] = kExt[i];
    }
    return s;
}

std::unique_ptr<Pcx8Resource> LoadBmp8(const std::string& path, const char* name) {
    std::vector<uint8_t> d;
    BmpHeader h;
    if (!ReadFile(path, d) || !ParseBmpHeader(d, 8, h)) return nullptr;
    auto res = std::make_unique<Pcx8Resource>(name, res_type::kNone);
    Pcx8& p = res->pcx;
    p.name = res->Name();
    p.width = h.width;
    p.height = h.height;
    p.scanline = int32_t((int64_t(h.width) * 8 + 31) / 32 * 4);
    p.bufSize = uint32_t(p.scanline) * uint32_t(p.height);
    uint8_t quads[kPaletteEntries * 4] = {};
    CopyFrom(d, kBmpPaletteAt, quads, sizeof quads);
    for (size_t i = 0; i < kPaletteEntries; ++i) {
        const uint8_t b = quads[i * 4], g = quads[i * 4 + 1], r = quads[i * 4 + 2];
        uint8_t* rgb = &p.pal888[i * kRgbBytes];
        *rgb++ = r, *rgb++ = g, *rgb = b;
        p.pal16[i] = To565(r, g, b);
        p.pal16.deep[i] = DeepRgb(r, g, b);
    }
    p.pixels.assign(p.bufSize, 0);
    const size_t row = size_t(p.scanline);
    for (int32_t y = 0; y < p.height; ++y)  // the file's rows go bottom up
        CopyFrom(d, uint64_t(h.pixelsAt) + uint64_t(row) * uint32_t(y), p.pixels.data() + size_t(p.height - 1 - y) * row,
                 row);
    return res;
}

std::unique_ptr<Pcx16Resource> LoadBmp16(const std::string& path, const char* name) {
    std::vector<uint8_t> d;
    BmpHeader h;
    if (!ReadFile(path, d) || !ParseBmpHeader(d, 24, h)) return nullptr;
    auto res = std::make_unique<Pcx16Resource>(name, res_type::kNone);  // HD leaves the type field undefined
    const size_t w = size_t(h.width), rows = size_t(h.height);
    const size_t fileRow = (w * 24 + 31) / 32 * 4;
    res->width = h.width;
    res->height = h.height;
    res->scanline = int32_t((w * 16 + 31) / 32 * 4);
    res->bufSize = uint32_t(res->scanline) * uint32_t(h.height);
    res->pixels.assign(res->bufSize / 2, 0);
    res->deep.assign(res->pixels.size(), 0);
    std::vector<uint8_t> file(fileRow * rows, 0);
    CopyFrom(d, h.pixelsAt, file.data(), file.size());
    for (size_t y = 0; y < rows; ++y)
        for (size_t x = 0; x < w; ++x) {
            const uint8_t* s = file.data() + (rows - 1 - y) * fileRow + x * 3;
            res->pixels[y * w + x] = To565(s[2], s[1], s[0]);
            res->deep[y * w + x] = DeepRgb(s[2], s[1], s[0]);
        }
    return res;
}

}  // namespace h3::res
