#pragma once
// The pictures the viewer's tests have it write, read again and compared.
#include <windows.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace test {

namespace fs = std::filesystem;

struct Picture {
    int w = 0, h = 0;
    std::vector<uint8_t> rows;  // 24 bits, from the top
    int pitch = 0;
};

inline Picture ReadBmp(const fs::path& path) {
    Picture p;
    std::ifstream f(path, std::ios::binary);
    BITMAPFILEHEADER file{};
    BITMAPINFOHEADER info{};
    f.read(reinterpret_cast<char*>(&file), sizeof file).read(reinterpret_cast<char*>(&info), sizeof info);
    if (!f || (info.biBitCount != 24 && info.biBitCount != 32)) return p;
    p.w = info.biWidth, p.h = std::abs(info.biHeight);
    const int bytes = info.biBitCount / 8, pitch = (p.w * bytes + 3) / 4 * 4;
    std::vector<uint8_t> all(size_t(pitch) * size_t(p.h));
    f.seekg(file.bfOffBits).read(reinterpret_cast<char*>(all.data()), std::streamsize(all.size()));
    p.pitch = p.w * 3;
    p.rows.resize(size_t(p.pitch) * size_t(p.h));
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) std::memcpy(&p.rows[size_t(y * p.pitch + x * 3)], &all[size_t((info.biHeight > 0 ? p.h - 1 - y : y) * pitch + x * bytes)], 3);
    return p;
}

// The share of the pixels that differ plainly.
inline double Apart(const Picture& a, const Picture& b) {
    if (a.w != b.w || a.h != b.h || !a.w) return 1;
    constexpr int kEvery = 3, kPlain = 24;
    int seen = 0, other = 0;
    for (int y = 0; y < a.h; y += kEvery)
        for (int x = 0; x < a.w; x += kEvery, ++seen) {
            const uint8_t *const p = &a.rows[size_t(y * a.pitch + x * 3)], *const q = &b.rows[size_t(y * b.pitch + x * 3)];
            for (int c = 0; c < 3; ++c)
                if (std::abs(p[c] - q[c]) > kPlain) {
                    ++other;
                    break;
                }
        }
    return double(other) / seen;
}

inline std::vector<std::string> Lines(const fs::path& path) {
    std::vector<std::string> all;
    std::ifstream f(path);
    for (std::string line; std::getline(f, line);) all.push_back(line);
    return all;
}

}  // namespace test
