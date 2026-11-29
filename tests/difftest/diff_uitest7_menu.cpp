// UI round 7 (menu / lobby / campaign tier, re/notes/uitest7-menu.md): direct diff tests of the menu-side functions
// whose rarer arms the screen tests do not reach (GOG only).
//   Diff_Uitest7_LoadPcx - loadpcx GOG 0x603e00 over an image allocimage made (the 1-bit mode with victorInsertBits,
//     the two-colour palette check, data that ends before the last row), the image's block filled with the same
//     random bytes on both sides first, so the rows loadpcx leaves are defined;
//   Diff_Uitest7_RandomMapName - getRandomMapName GOG 0x5879a0 in a folder whose random_maps holds no map, some of the
//     fifteen names (any case), other maps, all fifteen with equal or distinct times.
#include <io.h>

#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

#include "app/win.h"
#include "difftest/ref_image.h"
#include "h3/res/victor.h"
#include "h3/ui/menu/lobby.h"
#include "test.h"

namespace {

namespace g {  // GOG addresses
constexpr uint32_t kAllocImage = 0x603590, kFreeImage = 0x6037a0, kLoadPcx = 0x603e00;
constexpr uint32_t kGetRandomMapName = 0x5879a0;
constexpr uint32_t kOperatorDelete = 0x60ab30;  // cdecl operator delete
}  // namespace g

// imgdes (homm3-decomp include/pcx.h).
struct ImgDes {
    uint8_t* ibuff;
    uint32_t stx, sty, endx, endy, buffwidth;
    uint8_t* palette;
    int32_t colors, imgtype;
    uint8_t* bmh;
    void* bitmap;
};
static_assert(sizeof(ImgDes) == 44, "imgdes");

uint32_t U32(const uint8_t* p) {
    uint32_t v = 0;
    std::memcpy(&v, p, 4);
    return v;
}

// A VC6 std::string the image returned (+4 the buffer after its reference count byte, +8 the length), freed.
std::string TakeVcString(uint8_t* s) {
    const char* p = reinterpret_cast<const char*>(uintptr_t(U32(s + 4)));
    const std::string v = p ? std::string(p, U32(s + 8)) : std::string();
    if (p) ref::CallCdecl<void>(g::kOperatorDelete, const_cast<char*>(p - 1));
    std::memset(s, 0, 16);
    return v;
}

void Put16(std::vector<uint8_t>& f, size_t o, int v) {
    f[o] = uint8_t(v);
    f[o + 1] = uint8_t(v >> 8);
}

// A PCX file: the header (palette bytes 16..63 random, the first two entries made equal or different in one channel
// when `pair` says so), run-length data of all rows (cut after `keep` encoded bytes when keep >= 0), an optional
// 256-colour tail.
std::vector<uint8_t> MakeFile(std::mt19937& r, int version, int bpp, int planes, int w, int h, int bpl, int pair,
                              bool tail, long keep) {
    std::vector<uint8_t> f(128, 0);
    f[0] = 10;
    f[1] = uint8_t(version);
    f[2] = 1;
    f[3] = uint8_t(bpp);
    Put16(f, 8, w - 1);
    Put16(f, 10, h - 1);
    for (int i = 16; i < 64; ++i) f[size_t(i)] = uint8_t(r());
    if (pair >= 0) {
        // pair 0: equal; 1..3: the R, G or B byte differs (the check compares B, then G, then R).
        for (int k = 0; k < 3; ++k) f[size_t(19 + k)] = f[size_t(16 + k)];
        if (pair > 0) f[size_t(19 + pair - 1)] = uint8_t(f[size_t(16 + pair - 1)] ^ (1 + r() % 255));
    }
    f[65] = uint8_t(planes);
    Put16(f, 66, bpl);
    Put16(f, 68, 1);
    std::vector<uint8_t> raw(size_t(bpl) * size_t(planes) * size_t(h));
    for (size_t i = 0; i < raw.size();) {
        const uint8_t v = uint8_t(r() % 4 == 0 ? 0xc0 + r() % 64 : r());
        size_t n = r() % 3 == 0 ? 1 + r() % 40 : 1;
        for (; n && i < raw.size(); --n) raw[i++] = v;
    }
    std::vector<uint8_t> enc;
    for (size_t i = 0; i < raw.size();) {
        size_t n = 1;
        while (i + n < raw.size() && raw[i + n] == raw[i] && n < 63) ++n;
        if (n == 1 && raw[i] < 0xc0) {
            enc.push_back(raw[i]);
        } else {
            enc.push_back(uint8_t(0xc0 | n));
            enc.push_back(raw[i]);
        }
        i += n;
    }
    if (keep >= 0 && size_t(keep) < enc.size()) enc.resize(size_t(keep));
    f.insert(f.end(), enc.begin(), enc.end());
    if (tail) {
        f.push_back(12);
        for (int i = 0; i < 768; ++i) f.push_back(uint8_t(r()));
    }
    return f;
}

}  // namespace

// loadpcx over an allocimage image of the file's depth: 1-bit files (versions 0, 2, 3 and 5: the header's two colours
// equal, different in one channel, or random; a grey palette for the others), and files of every mode cut before
// their last row (the rows left keep the block's bytes, then the palette work runs). The image's block and ours are
// filled with the same random bytes after the allocation; the return code, colors, imgtype and the palette and pixel
// bytes are compared (the BITMAPINFOHEADER is allocimage's, not loadpcx's).
TEST(Diff_Uitest7_LoadPcx) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    using Alloc = int(__stdcall*)(ImgDes*, int, int, int);
    using Load = int(__stdcall*)(const char*, ImgDes*);
    using Free = void(__stdcall*)(ImgDes*);
    const Alloc allocImage = reinterpret_cast<Alloc>(uintptr_t(g::kAllocImage));
    const Load loadImage = reinterpret_cast<Load>(uintptr_t(g::kLoadPcx));
    const Free freeImage = reinterpret_cast<Free>(uintptr_t(g::kFreeImage));
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / ("h3_difftest_uit7pcx_" + std::to_string(GetCurrentProcessId()));
    fs::create_directories(dir, ec);
    std::mt19937 r(60300);
    int compared = 0, refused = 0, bad = 0, mono = 0, cut = 0, equalPairs = 0;
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 6; ++c) {
        const int kind = c % 6;  // 0..2 1-bit; 3: 8-bit cut; 4: 4-bit / four planes cut; 5: 24-bit cut
        int version = 5, bpp = 8, planes = 1, pair = -1;
        bool tail = false;
        const int w = 1 + int(r() % 60), h = 1 + int(r() % 24);
        int bpl = w;
        if (kind <= 2) {
            bpp = 1;
            const int versions[4] = {0, 2, 3, 5};
            version = kind == 2 ? versions[r() % 4] : r() % 2 ? 2 : 5;
            pair = kind == 0 ? int(r() % 4) : kind == 1 ? 0 : -1;
            bpl = (w + 7) / 8 + int(r() % 3);
        } else if (kind == 3) {
            tail = r() % 2 != 0;
        } else if (kind == 4) {
            if (r() % 2) {
                bpp = 4;
                bpl = (w + 1) / 2 + int(r() % 2);
            } else {
                bpp = 1;
                planes = 4;
                version = r() % 2 ? 2 : 3;
                bpl = (w + 7) / 8 + int(r() % 2);
            }
        } else {
            planes = 3;
        }
        // Cut the data: kinds 3..5 always, 1-bit files now and then (the encoded size is at most raw * 2).
        const bool cutData = kind >= 3 || r() % 4 == 0;
        const long keep = cutData ? long(r() % (size_t(bpl) * size_t(planes) * size_t(h) + 1)) : -1;
        const std::vector<uint8_t> file = MakeFile(r, version, bpp, planes, w, h, bpl, pair, tail, keep);
        const std::string name = "u7_" + std::to_string(c) + ".pcx";
        const fs::path path = dir / name;
        {
            std::FILE* out = std::fopen(path.string().c_str(), "wb");
            if (!out) continue;
            std::fwrite(file.data(), 1, file.size(), out);
            std::fclose(out);
        }
        const int depth = bpp * planes;
        h3::res::victor::Image mine;
        const int myAlloc = h3::res::victor::AllocImage(mine, w, h, depth);
        ImgDes img{};
        const int refAlloc = allocImage(&img, w, h, depth);
        if (myAlloc != refAlloc) {
            if (bad++ < 6) test::Fail(__FILE__, __LINE__, name + ": allocimage " + std::to_string(refAlloc) + " vs " +
                                                              std::to_string(myAlloc));
            if (refAlloc == 0) freeImage(&img);
            continue;
        }
        if (refAlloc != 0) continue;
        // The same bytes in both blocks past the header (the palette allocimage set stays: both grey).
        const size_t paletteBytes = size_t(mine.colors) * 4, size = mine.block.size();
        for (size_t i = 40 + paletteBytes; i < size; ++i) mine.block[i] = img.bmh[i] = uint8_t(r());
        // A sub-rectangle now and then (the rows from sty, the columns up to endx; 1-bit: from column 0).
        if (r() % 3 == 0) {
            const uint32_t sty = uint32_t(r() % uint32_t(h)), endy = sty + uint32_t(r() % uint32_t(h - int(sty)));
            const uint32_t endx = uint32_t(r() % uint32_t(w));
            mine.sty = img.sty = sty;
            mine.endy = img.endy = endy;
            mine.endx = img.endx = endx;
        }
        uint32_t rowsLeft = 0;
        const std::optional<int> my = h3::res::victor::LoadPcx(file, mine, &rowsLeft);
        if (!my) {
            ++refused;
            freeImage(&img);
            continue;
        }
        const int ref = loadImage(path.string().c_str(), &img);
        std::string why;
        if (ref != *my) why = "return " + std::to_string(ref) + " vs " + std::to_string(*my);
        else if (img.colors != mine.colors || img.imgtype != mine.imgtype)
            why = "colors / imgtype " + std::to_string(img.colors) + " " + std::to_string(img.imgtype) + " vs " +
                  std::to_string(mine.colors) + " " + std::to_string(mine.imgtype);
        else if (std::memcmp(img.bmh + 40, mine.block.data() + 40, size - 40) != 0) {
            size_t at = 40;
            while (img.bmh[at] == mine.block[at]) ++at;
            why = "block byte " + std::to_string(at) + " of " + std::to_string(size);
        }
        if (!why.empty() && bad++ < 6)
            test::Fail(__FILE__, __LINE__, name + " (kind " + std::to_string(kind) + ", v" + std::to_string(version) +
                                               " " + std::to_string(bpp) + "x" + std::to_string(planes) + ", " +
                                               std::to_string(w) + "x" + std::to_string(h) + "): " + why);
        ++compared;
        mono += depth == 1;
        cut += rowsLeft != 0;
        equalPairs += pair == 0 && (version == 2 || version == 5);
        freeImage(&img);
    }
    fs::remove_all(dir, ec);
    std::printf("  loadpcx: %d compared (%d 1-bit, %d cut, %d equal two-colour palettes), %d not reproduced\n", compared,
                mono, cut, equalPairs, refused);
    CHECK(compared > 0 && mono > 0 && cut > 0);
    CHECK_EQ(bad, 0);
}

// getRandomMapName: the image runs in a stand folder (its chdir("random_maps") / chdir("..") move the process's
// current directory there and back; restored after each call), ours over the folder's listing. Cases: an empty
// random_maps (random_map_1.h3m), random subsets of the fifteen names in random case with random write times (some
// equal, some the same as another), other .h3m files, and all fifteen present (the oldest replaced).
TEST(Diff_Uitest7_RandomMapName) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / ("h3_difftest_uit7rmn_" + std::to_string(GetCurrentProcessId()));
    const fs::path maps = dir / "random_maps";
    char saved[MAX_PATH] = {};
    GetCurrentDirectoryA(MAX_PATH, saved);
    std::mt19937 r(58790);
    int compared = 0, bad = 0, empty = 0, full = 0;
    const int n = test::Cases(160);
    for (int c = 0; c < n && bad < 6; ++c) {
        fs::remove_all(dir, ec);
        fs::create_directories(maps, ec);
        const int kind = c % 4;  // 0 empty, 1 a subset, 2 all fifteen, 3 a subset with other maps
        std::vector<std::pair<std::string, int32_t>> listing;
        auto add = [&](const std::string& name, int32_t time) {
            const fs::path f = maps / name;
            if (std::FILE* out = std::fopen(f.string().c_str(), "wb")) {
                std::fputc('x', out);
                std::fclose(out);
            }
            // The write time: seconds since 1970 (time_t) -> FILETIME.
            const uint64_t ft = (uint64_t(uint32_t(time)) + 11644473600ull) * 10000000ull;
            HANDLE h = CreateFileA(f.string().c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (h != INVALID_HANDLE_VALUE) {
                FILETIME w{DWORD(ft), DWORD(ft >> 32)};
                SetFileTime(h, nullptr, nullptr, &w);
                CloseHandle(h);
            }
        };
        const int32_t base = 1000000000 + int32_t(r() % 100000000);
        if (kind != 0) {
            for (int i = 1; i <= 15; ++i) {
                if (kind != 2 && r() % 3 == 0) continue;
                std::string name = "random_map_" + std::to_string(i) + ".h3m";
                if (r() % 4 == 0)
                    for (char& ch : name) ch = char(r() % 2 ? std::toupper(uint8_t(ch)) : ch);
                add(name, base + int32_t(r() % (r() % 2 ? 4 : 100000)));
            }
            if (kind == 3)
                for (int k = 0; k < 3; ++k) add("other_" + std::to_string(r() % 50) + ".h3m", base - int32_t(r() % 1000));
        }
        // Ours over the listing the folder gives (_findfirst's time_write, as the host reads it).
        {
            _finddata_t fd;
            const intptr_t h = _findfirst((maps.string() + "\\*.h3m").c_str(), &fd);
            if (h != -1) {
                do listing.push_back({fd.name, int32_t(fd.time_write)});
                while (_findnext(h, &fd) == 0);
                _findclose(h);
            }
        }
        const std::string mine = h3::ui::menu::RandomMapName(listing);
        SetCurrentDirectoryA(dir.string().c_str());
        uint8_t result[16] = {};
        ref::CallThis<void*>(g::kGetRandomMapName, result);
        char after[MAX_PATH] = {};
        GetCurrentDirectoryA(MAX_PATH, after);
        SetCurrentDirectoryA(saved);
        const std::string theirs = TakeVcString(result);
        std::string why;
        if (theirs != mine) why = theirs + " vs " + mine;
        else if (_stricmp(after, dir.string().c_str()) != 0) why = std::string("the image left the directory at ") + after;
        if (!why.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + why);
        ++compared;
        empty += listing.empty();
        full += kind == 2;
    }
    SetCurrentDirectoryA(saved);
    fs::remove_all(dir, ec);
    std::printf("  getRandomMapName: %d compared (%d empty folders, %d with all fifteen)\n", compared, empty, full);
    CHECK(empty > 0 && full > 0);
    CHECK_EQ(bad, 0);
}
