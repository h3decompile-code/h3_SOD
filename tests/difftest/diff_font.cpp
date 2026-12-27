// Font diff test (h3/res/font.h, spec re\notes\fnt.md): objects of all FNT from LOD and HD packs, measurements,
// fillLinesVector, output (DrawCharacter/DrawStringExecute/DrawBoundedString) and the GetFont loader with the cache.
// In ENG, HD.SoD fix #67/#68 (MOVSX -> MOVZX in DrawBoundedString) is set first: the reference is what runs with HD.
// Inputs on which the original loops forever are flagged by our model (hung); they are skipped.
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/core/text.h"
#include "h3/res/loader.h"
#include "test.h"

using namespace h3::res;

namespace {
namespace a {
constexpr ref::Addr kCtor = {0x4b4dd0, 0x4b4ea0};       // thiscall(this, name, spec*, dataSize, data*)
constexpr ref::Addr kDtor = {0x4b4e70, 0x4b4f40};       // thiscall(this)
constexpr ref::Addr kDrawChar = {0x4b4f00, 0x4b4fd0};   // (ch, pcx, x, y, color)
constexpr ref::Addr kDrawExec = {0x4b4fc0, 0x4b5090};   // (s, len, pcx, x, y, color, cx, cy, cw, ch, cursor)
constexpr ref::Addr kDrawBound = {0x4b51f0, 0x4b52d0};  // (s, pcx, x, y, w, h, color, align, cursor)
constexpr ref::Addr kCharW = {0x4b5500, 0x4b55f0};
constexpr ref::Addr kStrW = {0x4b5530, 0x4b5620};
constexpr ref::Addr kLineLength = {0x4b5580, 0x4b5670};
constexpr ref::Addr kLineWidth = {0x4b5680, 0x4b5770};
constexpr ref::Addr kLongestLine = {0x4b56f0, 0x4b57e0};
constexpr ref::Addr kLongestWord = {0x4b5770, 0x4b5860};
constexpr ref::Addr kLongestWrapped = {0x4b57e0, 0x4b58d0};
constexpr ref::Addr kFillLines = {0x4b58f0, 0x4b59e0};  // (s, w, vector<string>*)
constexpr ref::Addr kGetFont = {0x55bd10, 0x55bdf0};    // fastcall(name)
constexpr ref::Addr kSetPixelFormat = {0x55a8f0, 0x55ae50};
constexpr ref::Addr kResError = {0x559750, 0x5599e0};
constexpr uint32_t kHdFixEng[] = {0x4b534a, 0x4b53e6};  // byte BE -> B6 (ENG only)
}  // namespace a

using Bytes = std::vector<uint8_t>;

Bytes ReadAll(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

void ApplyHdFix() {
    static bool done = false;
    if (done || ref::CurrentBuild() != ref::Build::Eng) return;  // the HD build only
    done = true;
    for (uint32_t ad : a::kHdFixEng) {
        uint8_t* p = reinterpret_cast<uint8_t*>(ad);
        if (*p == 0xBE) *p = 0xB6;
    }
}

// The original's object in its own block; before it, 0x800 zero bytes (in case of reads before the object).
struct RefFont {
    std::vector<uint8_t> block = std::vector<uint8_t>(0x800 + 0x1260 + 0x40, 0);
    uint8_t* obj() { return block.data() + 0x800; }
    RefFont(const char* name, const Bytes& file) {
        const uint8_t* data = file.data() + 0x1020;
        ref::CallThis<void*>(a::kCtor, static_cast<void*>(obj()), name, static_cast<const void*>(file.data()),
                             int(file.size() - 0x1020), static_cast<const void*>(data));
    }
    ~RefFont() { ref::CallThis<void>(a::kDtor, static_cast<void*>(obj())); }
};

struct Pcx16Stub {  // only +0x2c (pitch) and +0x30 (buffer) are needed
    uint8_t raw[0x38] = {};
    Pcx16Stub(uint8_t* buf, int pitch) {
        std::memcpy(raw + 0x2c, &pitch, 4);
        std::memcpy(raw + 0x30, &buf, 4);
    }
};

// A string with a zero before it (the original sometimes reads s[-1]) and spare zeros after it.
struct CStr {
    std::vector<char> b;
    explicit CStr(const std::string& s) : b(s.size() + 16, 0) { std::memcpy(b.data() + 1, s.data(), s.size()); }
    const char* c() const { return b.data() + 1; }
};

std::string RandomText(std::mt19937& rng, const Font& f) {
    static const char kWords[][8] = {"a", "ab", "the", "jump", "fox", "Vw", "fly", "J.", "AWAY", "test"};
    std::string s;
    const int n = int(rng() % 40);
    for (int i = 0; i < n; ++i) {
        switch (rng() % 10) {
        case 0: s += ' '; break;
        case 1: s += "  "; break;
        case 2: s += '\n'; break;
        case 3: s += rng() % 2 ? '{' : '}'; break;
        case 4: s += char(0xC0 + rng() % 64); break;  // cp1251 Cyrillic
        case 5: s += char(1 + rng() % 255); break;
        case 6: {  // a character with a negative margin
            for (int k = 0; k < 20; ++k) {
                const uint8_t c = uint8_t(32 + rng() % 224);
                if (f.Spec().width[c].left < 0 || f.Spec().width[c].right < 0) { s += char(c); break; }
            }
            break;
        }
        default: s += kWords[rng() % 10]; break;
        }
    }
    return s;
}

std::vector<std::string> RefFillLines(uint8_t* font, const char* s, int w) {
    alignas(4) uint8_t vec[16] = {};
    ref::CallThis<void>(a::kFillLines, static_cast<void*>(font), s, w, static_cast<void*>(vec));
    std::vector<std::string> out;
    uint8_t* first;
    uint8_t* last;
    std::memcpy(&first, vec + 4, 4);
    std::memcpy(&last, vec + 8, 4);
    for (uint8_t* e = first; e && e < last; e += 0x10) {
        const char* p;
        uint32_t n;
        std::memcpy(&p, e + 4, 4);
        std::memcpy(&n, e + 8, 4);
        out.emplace_back(p ? std::string(p, n) : std::string());
    }
    return out;  // the vector's memory is in the image's heap and is not freed (test)
}

std::vector<std::pair<std::string, Bytes>> AllFonts() {
    std::vector<std::pair<std::string, Bytes>> fonts;
    LodArchive lod;
    if (lod.Open(test::OriginalDir() + "/Data/H3bitmap.lod")) {
        Bytes d;
        for (int i = 0; i < int(lod.Entries().size()); ++i)
            if (lod.Entries()[i].type == 0x50 && lod.Read(i, d)) fonts.emplace_back(lod.Entries()[i].name, d);
    }
    std::error_code ec;
    for (const auto& e : std::filesystem::recursive_directory_iterator(test::OriginalDir() + "/_HD3_Data", ec)) {
        std::string ext = e.path().extension().string();
        for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (e.is_regular_file() && ext == ".fnt") fonts.emplace_back("hd_" + e.path().filename().string(), ReadAll(e.path()));
    }
    return fonts;
}
}  // namespace

TEST(Diff_Font_ObjectsAndMeasures) {
    ApplyHdFix();
    const auto fonts = AllFonts();
    if (fonts.empty()) SKIP("no fonts");
    std::mt19937 rng(81);
    int bad = 0, measures = 0, hungSkipped = 0, fillCompared = 0;
    for (const auto& [name, file] : fonts) {
        std::unique_ptr<Font> mine = Font::Parse(name.c_str(), file.data(), file.size());
        CHECK(mine != nullptr);
        if (!mine) continue;
        RefFont r(name.c_str(), file);
        uint8_t* o = r.obj();
        const uint8_t* bmp;
        int32_t bsize, type, refc;
        std::memcpy(&bmp, o + 0x1258, 4);
        std::memcpy(&bsize, o + 0x125c, 4);
        std::memcpy(&type, o + 0x14, 4);
        std::memcpy(&refc, o + 0x18, 4);
        const bool same = std::string(reinterpret_cast<char*>(o + 4)) == mine->Name() && type == mine->Type() &&
                          refc == mine->Refs() && std::memcmp(o + 0x1c, &mine->Spec(), 0x1020) == 0 &&
                          size_t(bsize) == mine->Bitmap().size() && std::memcmp(bmp, mine->Bitmap().data(), size_t(bsize)) == 0;
        if (!same && bad++ < 5) test::Fail(__FILE__, __LINE__, "object " + name);
        for (int c = 0; c < 256; ++c) {
            ++measures;
            if (ref::CallThis<int>(a::kCharW, static_cast<void*>(o), c) != mine->CharacterWidth(uint8_t(c)) && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "character width " + std::to_string(c) + " in " + name);
        }
        for (int t = 0; t < 400; ++t) {
            const CStr s(RandomText(rng, *mine));
            const int w = rng() % 8 == 0 ? int(rng() % 8) - 2 : 1 + int(rng() % 300);
            auto cmp = [&](int theirs, int ours, const char* what) {
                ++measures;
                if (theirs != ours && bad++ < 5)
                    test::Fail(__FILE__, __LINE__, std::string(what) + " in " + name + ": " + std::to_string(theirs) + " vs " + std::to_string(ours));
            };
            void* fo = static_cast<void*>(o);
            cmp(ref::CallThis<int>(a::kStrW, fo, s.c()), mine->StringWidth(s.c()), "get_string_width");
            cmp(ref::CallThis<int>(a::kLongestLine, fo, s.c()), mine->LongestLineWidth(s.c()), "LongestLineWidth");
            cmp(ref::CallThis<int>(a::kLongestWord, fo, s.c()), mine->LongestWordLength(s.c()), "longest_word_length");
            bool hung = false;
            const int lw = mine->LineWidth(s.c(), &hung);
            if (!hung) cmp(ref::CallThis<int>(a::kLineWidth, fo, s.c()), lw, "LineWidth");
            const int lc = mine->LineCount(s.c(), w, &hung);
            if (hung) ++hungSkipped;
            else cmp(ref::CallThis<int>(a::kLineLength, fo, s.c(), w), lc, "LineLength");
            const int lww = mine->LongestWrappedLineWidth(s.c(), w, &hung);
            if (hung) ++hungSkipped;
            else cmp(ref::CallThis<int>(a::kLongestWrapped, fo, s.c(), w), lww, "LongestWrappedLineWidth");
            const std::vector<std::string> lines = mine->FillLines(s.c(), w, &hung);
            if (hung) {
                ++hungSkipped;
            } else {
                ++fillCompared;
                if (RefFillLines(o, s.c(), w) != lines && bad++ < 5) test::Fail(__FILE__, __LINE__, "fillLinesVector in " + name);
            }
        }
    }
    std::printf("  fonts %zu, measurements compared %d, fillLinesVector %d, hangs skipped %d\n", fonts.size(), measures,
                fillCompared, hungSkipped);
    CHECK_EQ(bad, 0);
}

TEST(Diff_Font_Draw) {
    ApplyHdFix();
    const auto fonts = AllFonts();
    if (fonts.empty()) SKIP("no fonts");
    std::mt19937 rng(82);
    constexpr int kW = 400, kH = 260, kMargin = 220;
    constexpr int kPitchPx = kW + 2 * kMargin + 3;
    int bad = 0, draws = 0, drawn = 0, hungSkipped = 0, notReproduced = 0;
    std::vector<uint16_t> b1, b2;
    for (const auto& [name, file] : fonts) {
        std::unique_ptr<Font> mine = Font::Parse(name.c_str(), file.data(), file.size());
        if (!mine) continue;
        RefFont r(name.c_str(), file);
        mine->SetSignedIndex(ref::CurrentBuild() == ref::Build::Gog);  // the original English exe (no HD patch)
        for (int i = 0; i < 256; ++i) mine->palette[i] = uint16_t(0x4000 | i);
        std::memcpy(r.obj() + 0x1058, mine->palette.data(), 0x200);
        for (int t = 0; t < 300; ++t) {
            b1.assign(size_t(kPitchPx) * (kH + 2 * kMargin), 0xFFFF);
            b2 = b1;
            const int pitch = kPitchPx * 2;
            uint8_t* o1 = reinterpret_cast<uint8_t*>(b1.data() + kMargin * kPitchPx + kMargin);
            uint8_t* o2 = reinterpret_cast<uint8_t*>(b2.data() + kMargin * kPitchPx + kMargin);
            Pcx16Stub pcx(o1, pitch);
            const TextSurface mineSurf{o2, pitch};
            const CStr s(RandomText(rng, *mine));
            const int color = rng() % 4 == 0 ? int(0x100 | (rng() % 200)) : int(rng() % 40);
            const int cursor = rng() % 3 == 0 ? -1 : int(rng() % 12);
            const int kind = int(rng() % 3);
            void* fo = static_cast<void*>(r.obj());
            if (kind == 0) {
                const int ch = int(rng() % 260) - 2, x = int(rng() % (kW - 60)), y = int(rng() % (kH - 40));
                const int ci = int(rng() % 200);
                ref::CallThis<void>(a::kDrawChar, fo, ch, static_cast<void*>(pcx.raw), x, y, ci);
                mine->DrawCharacter(ch, mineSurf, x, y, ci);
            } else if (kind == 1) {
                const int cx = int(rng() % 200), cy = int(rng() % 120), cw = int(rng() % (kW - cx)), chh = int(rng() % (kH - cy));
                const int x = cx + int(rng() % 40) - 10, y = cy + int(rng() % 40) - 10;
                const int len = int(std::strlen(s.c())) + int(rng() % 3) - 1;
                ref::CallThis<void>(a::kDrawExec, fo, s.c(), len, static_cast<void*>(pcx.raw), x, y, color, cx, cy, cw, chh, cursor);
                mine->DrawStringExecute(s.c(), len, mineSurf, x, y, color, cx, cy, cw, chh, cursor);
            } else {
                const int x = int(rng() % 200), y = int(rng() % 120);
                const int w = rng() % 10 == 0 ? int(rng() % 6) : int(rng() % (kW - x));
                const int h = rng() % 10 == 0 ? int(rng() % 30) - 5 : int(rng() % (kH - y));
                const uint32_t align = uint32_t(rng() % 16) | (rng() % 8 == 0 ? 0x10u : 0u);
                bool hung = false, outside = false;
                mine->DrawBoundedString(s.c(), mineSurf, x, y, w, h, color, align, cursor, &hung, &outside);
                if (hung) { ++hungSkipped; continue; }
                if (outside) { ++notReproduced; continue; }  // the original reads before the font object
                ref::CallThis<void>(a::kDrawBound, fo, s.c(), static_cast<void*>(pcx.raw), x, y, w, h, color, align, cursor);
            }
            ++draws;
            if (b1 != std::vector<uint16_t>(b1.size(), 0xFFFF)) ++drawn;
            if (b1 != b2 && bad++ < 5) test::Fail(__FILE__, __LINE__, "draw " + std::to_string(kind) + " in " + name + " '" + s.c() + "'");
        }
    }
    std::printf("  draw calls %d (drew something %d), hangs skipped %d, not reproduced %d\n", draws, drawn, hungSkipped,
                notReproduced);
    CHECK_EQ(bad, 0);
}

namespace {
std::vector<std::tuple<std::string, int, std::string>> g_fontMissing;
void __fastcall RecordFontMissing(const char* func, int type, const char* name) {
    g_fontMissing.emplace_back(func ? func : "", type, name ? name : "");
}
}  // namespace

// A cached resource's reference count (+0x18).
static int32_t Refs(const void* item) {
    int32_t r = 0;
    std::memcpy(&r, static_cast<const uint8_t*>(item) + 0x18, 4);
    return r;
}

TEST(Diff_Font_Load) {
    LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(0).IsOpen()) SKIP("no H3bitmap.lod");
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    ref::SetRefMode(3);
    const PixelFormat fmt = PixelFormat::Rgb565();
    ref::CallFast<void>(a::kSetPixelFormat, fmt.rMask, fmt.gMask, fmt.bMask);
    // "not found" message box -> record the arguments; the image's bytes come back when the test ends (the jump was
    // once left in place for the rest of the run: every later "not found" report went to this test's recorder).
    struct ResErrorPatch {
        uint8_t* p = reinterpret_cast<uint8_t*>(uint32_t(a::kResError));
        uint8_t saved[5];
        ResErrorPatch() {
            std::memcpy(saved, p, 5);
            const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&RecordFontMissing) - (uint32_t(a::kResError) + 5));
            p[0] = 0xE9;
            std::memcpy(p + 1, &rel, 4);
        }
        ~ResErrorPatch() { std::memcpy(p, saved, 5); }
    } resErrorPatch;
    g_fontMissing.clear();
    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &set;
    ctx.mode = 3;
    ctx.format = fmt;
    std::vector<std::tuple<std::string, int, std::string>> myMissing;
    ctx.onMissing = [&](const char* f, int t, const char* n) { myMissing.emplace_back(f, t, n); };
    std::vector<std::string> names;
    for (const LodEntry& e : set.Lod(0).Entries())
        if (e.type == 0x50) names.push_back(e.name);
    names.push_back("nosuch.fnt");
    names.push_back("SMALFONT.FNT");  // different case: a cache hit
    // What the image's cache held before (an earlier test's fonts, with its references; none in a fresh process):
    // the counts compared are what this test added - entries it holds more references to than before.
    std::map<void*, int32_t> before;
    for (const ref::RefCacheEntry& e : ref::RefCacheItems()) before[e.item] = Refs(e.item);
    auto touched = [&] {
        size_t n = 0;
        for (const ref::RefCacheEntry& e : ref::RefCacheItems()) {
            const auto it = before.find(e.item);
            n += Refs(e.item) > (it == before.end() ? 0 : it->second);
        }
        return n;
    };
    std::vector<std::pair<uint8_t*, Font*>> held;
    int bad = 0;
    for (const std::string& n : names) {
        uint8_t* r = ref::CallFast<uint8_t*>(a::kGetFont, n.c_str());
        Font* m = LoadFont(ctx, n.c_str());
        if ((r == nullptr) != (m == nullptr)) { test::Fail(__FILE__, __LINE__, n + ": only one is nullptr"); ++bad; continue; }
        if (!r) continue;
        held.push_back({r, m});
        int32_t refc;
        std::memcpy(&refc, r + 0x18, 4);
        const bool same = std::memcmp(r + 0x1c, &m->Spec(), 0x1020) == 0 && std::memcmp(r + 0x1058, m->palette.data(), 0x200) == 0 &&
                          refc - (before.count(r) ? before[r] : 0) == m->Refs() &&
                          // A font the cache held before keeps the spelling of the earlier test that loaded it (the
                          // key is case-insensitive); one this test loaded has the name it asked for.
                          (before.count(r) ? _stricmp(reinterpret_cast<char*>(r + 4), m->Name()) == 0
                                           : std::string(reinterpret_cast<char*>(r + 4)) == m->Name());
        if (!same && bad++ < 5)
            test::Fail(__FILE__, __LINE__,
                       "GetFont " + n + ": spec " + std::to_string(std::memcmp(r + 0x1c, &m->Spec(), 0x1020) == 0) +
                           " palette " + std::to_string(std::memcmp(r + 0x1058, m->palette.data(), 0x200) == 0) +
                           " refs " + std::to_string(refc) + "-" + std::to_string(before.count(r) ? before[r] : 0) +
                           " vs " + std::to_string(m->Refs()) + " name " + reinterpret_cast<char*>(r + 4));
        if (touched() != cache.Size() && bad++ < 5)
            test::Fail(__FILE__, __LINE__, "cache after " + n + ": " + std::to_string(touched()) + " vs " + std::to_string(cache.Size()));
    }
    if (g_fontMissing != myMissing && bad++ < 5) test::Fail(__FILE__, __LINE__, "\"not found\" message boxes");
    for (auto& h : held) {
        ref::CallThis<void>(*reinterpret_cast<uint32_t*>(*reinterpret_cast<uint32_t*>(h.first) + 4), static_cast<void*>(h.first));
        cache.Release(h.second);
    }
    CHECK_EQ(touched(), cache.Size());
    std::printf("  GetFont: %zu names, \"not found\" message boxes %zu\n", names.size(), myMissing.size());
    CHECK_EQ(bad, 0);
}
