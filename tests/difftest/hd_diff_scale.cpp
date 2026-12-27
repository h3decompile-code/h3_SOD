// HD Mod's twelve scaling filters: the whole picture through HD_MCR.dll's own functions (one thread, as its shipped
// Graphics.Threads=0) and through ours (app/hd_scale.h), pixel by pixel; and HD's table of brightness.
#include <algorithm>
#include <cstdio>
#include <mmintrin.h>
#include <random>
#include <string>
#include <vector>
#include <windows.h>

#include "app/hd_scale.h"
#include "difftest/hd_stand.h"
#include "test.h"

namespace {

// Offsets in HD_MCR.dll of HD Mod 5.0 RC76.
constexpr uint32_t kFilterTable = 0x1f92f0, kMakeBrightness = 0x1ba050, kBrightness = 0x2b58c0;
constexpr uint32_t kGameW = 0x2b5870, kGameH = 0x2b5874, kShownW = 0x2b586c, kShownH = 0x2b5878, kThreads = 0x2b58c8;
constexpr uint32_t kSource = 0x2b5880, kScaled = 0x2b5884, kOutput = 0x2b5898, kDoubled = 0x2b58ac, kWindowDc = 0x2b58b8;
constexpr int kBorder = 3;  // HD's buffers are three pixels wider and higher than their picture

// HD's buffer object.
struct Buffer {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    int w, h, stride, pitch;
    uint32_t* bits;
    int size;
    std::vector<uint32_t> memory;

    Buffer(int width, int height) : w(width), h(height), stride(width + kBorder), pitch(stride * 4) {
        memory.assign(size_t(stride) * size_t(h + kBorder) + 16, 0);
        bits = reinterpret_cast<uint32_t*>((reinterpret_cast<uintptr_t>(memory.data()) + 31) & ~uintptr_t(31));
        size = pitch * (h + kBorder);
    }
    std::vector<uint32_t> Picture() const {
        std::vector<uint32_t> p;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) p.push_back(bits[y * stride + x] & 0xffffff);
        return p;
    }
};

uint8_t* Mcr() {
    static uint8_t* const m = [] {
        const std::string path = hd::HdDir() + "\\HD_MCR.dll";
        return reinterpret_cast<uint8_t*>(LoadLibraryExA(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH));
    }();
    return m;
}
template <class T>
T& Var(uint32_t offset) {
    return *reinterpret_cast<T*>(Mcr() + offset);
}
const int* HdTable() {
    if (!Var<void*>(kBrightness)) reinterpret_cast<void (*)()>(Mcr() + kMakeBrightness)();
    return *Var<int**>(kBrightness);
}

std::vector<uint32_t> ByHd(int filter, const std::vector<uint32_t>& picture, int w, int h, int outW, int outH) {
    Buffer source(w, h), scaled(outW, outH), output(outW, outH), doubled(w * 2, h * 2);
    for (int y = 0; y < h; ++y) std::copy_n(&picture[size_t(y * w)], w, source.bits + y * source.stride);
    HdTable();
    Var<int>(kGameW) = w, Var<int>(kGameH) = h, Var<int>(kShownW) = outW, Var<int>(kShownH) = outH, Var<int>(kThreads) = 1;
    Var<Buffer*>(kSource) = &source, Var<Buffer*>(kScaled) = &scaled, Var<Buffer*>(kOutput) = &output;
    Var<Buffer*>(kDoubled) = &doubled, Var<HDC>(kWindowDc) = nullptr;  // its BitBlt to the window fails
    const int whole[4] = {0, 0, w, h};
    using Filter = int(__stdcall*)(void*, const int*, int, int, int, int);
    Var<Filter>(kFilterTable + uint32_t(filter) * 4)(nullptr, whole, 0, 0, 0, 0);
    _mm_empty();
    Var<Buffer*>(kSource) = Var<Buffer*>(kScaled) = Var<Buffer*>(kOutput) = Var<Buffer*>(kDoubled) = nullptr;
    return output.Picture();
}

// Pictures that take the enlargers through their cases: noise of a few near and far colours, figures with slanted
// edges, and noise of any colours.
std::vector<uint32_t> Picture(int kind, int w, int h) {
    std::mt19937 rnd(uint32_t(kind * 7919 + 1));
    std::vector<uint32_t> p(size_t(w * h));
    uint32_t colours[6];
    for (uint32_t& c : colours) c = rnd() & 0xffffff;
    colours[1] = (colours[0] & 0xf0f0f0) | 0x050505;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint32_t& c = p[size_t(y * w + x)];
            switch (kind) {
            case 0: c = rnd() & 0xffffff; break;
            case 1: c = colours[rnd() % 2 * 2]; break;
            case 2: c = colours[rnd() % 3]; break;
            case 3: c = colours[(x * 2 + y * 3) / 17 % 3 + (x * x + y * y < h * h / 3 ? 3 : 0)]; break;
            case 4: c = colours[((x + y) / 5 + (x - y + h) / 7 + (x * 3 + y) / 23) % 6]; break;
            default: c = uint32_t(x * 255 / w) << 16 | uint32_t(y * 255 / h) << 8 | (((x / 6) ^ (y / 4)) & 1 ? 0xc0 : 0x10); break;
            }
        }
    return p;
}

}  // namespace

TEST(HdScale_Brightness) {
    if (!Mcr()) SKIP("no HD_MCR.dll");
    const int* hd = HdTable();
    int differ = 0, most = 0;
    for (uint32_t c = 0; c < 0x1000000; ++c) {
        const int apart = std::abs(hd[c] - app::HdBrightness(c));
        differ += apart != 0, most = std::max(most, apart);
    }
    std::printf("HdScale_Brightness: 16777216 colours, %d differ, by %d at most\n", differ, most);
    CHECK(most <= 1);
    CHECK(differ < 200);  // x87 numbers of 64 bits there, of 53 here
}

TEST(HdScale_Filters) {
    if (!Mcr()) SKIP("no HD_MCR.dll");
    struct Case {
        int w, h, outW, outH;
    };
    const Case cases[] = {{96, 72, 144, 108}, {96, 72, 192, 144}, {97, 61, 131, 82}, {101, 64, 303, 192}, {120, 90, 128, 96}, {64, 48, 64, 48}};
    int pictures = 0, bad = 0;
    for (int filter = 0; filter < app::kHdFilters; ++filter)
        for (const Case& c : cases)
            for (int kind = 0; kind < 6; ++kind) {
                if (c.w == c.outW && filter != 0) continue;  // HD copies the picture then and calls no filter
                const std::vector<uint32_t> picture = Picture(kind, c.w, c.h);
                const std::vector<uint32_t> hd = ByHd(filter, picture, c.w, c.h, c.outW, c.outH);
                const std::vector<uint32_t> ours = app::HdScale(filter, picture, c.w, c.h, c.outW, c.outH);
                ++pictures;
                int differ = 0, first = -1;
                for (size_t i = 0; i < hd.size(); ++i)
                    if (hd[i] != ours[i]) {
                        if (first < 0) first = int(i);
                        ++differ;
                    }
                if (!differ) continue;
                if (bad++ < 30)
                    test::Fail(__FILE__, __LINE__, "filter " + std::to_string(filter) + " picture " + std::to_string(kind) + " " + std::to_string(c.w) +
                                                       "x" + std::to_string(c.h) + " to " + std::to_string(c.outW) + "x" + std::to_string(c.outH) + ": " +
                                                       std::to_string(differ) + " pixels differ, the first at " + std::to_string(first % c.outW) + "," +
                                                       std::to_string(first / c.outW) + ": HD " + std::to_string(hd[size_t(first)]) + ", ours " +
                                                       std::to_string(ours[size_t(first)]));
            }
    std::printf("HdScale_Filters: %d pictures through 12 filters, %d differ\n", pictures, bad);
    CHECK_EQ(bad, 0);
}
