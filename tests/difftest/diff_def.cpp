// DEF diff tests (spec: re\notes\def.md): blend masks 0x47c400, GroupsByType 0x47c170, objects
// H3LoadedDef (Init 0x47b8c0, AddDefGroup 0x47ba90, AddFrameToGroup 0x47bb00) and H3DefFrame (0x47c300) on all DEFs
// from H3sprite.lod, eight frame decoders with random rectangles, flags and colors.
// Load 0x55c7a0 is not called as a whole (it needs the resource manager from _cinit): its loop over groups and frames
// is repeated here with calls to the pure parts, as in re\notes\def.md §4.1.
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/core/text.h"
#include "h3/res/def.h"
#include "h3/res/lod.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"
#include "h3/res/resources.h"
#include "test.h"

using namespace h3::res;

namespace {

namespace a {
constexpr ref::Addr kDefLoad = {0x55c9c0, 0x55c7a0};         // H3LoadedDef::Load: ECX = name
constexpr ref::Addr kSetPixelFormat = {0x55a8f0, 0x55ae50};  // fastcall(R, G, [B]) — also calls 0x47c400
constexpr ref::Addr kBlendMasks = {0x47bd80, 0x47c400};      // fastcall(R, G, [B]) -> u16 [0x695914], [0x69591a]
constexpr ref::Addr kGroupsByType = {0x47baf0, 0x47c170};    // fastcall(type)
constexpr ref::Addr kPalFromBits = {0x522bc0, 0x522a00};     // thiscall(pal565, pal888obj, rB, rS, gB, gS, bB, bS)
constexpr ref::Addr kPal888Ctor = {0x523370, 0x5231b0};      // thiscall(pal888obj, const u8 rgb[768])
constexpr ref::Addr kDefInit = {0x47b240, 0x47b8c0};         // thiscall(def, name, type, w, h)
constexpr ref::Addr kDefAddGroup = {0x47b410, 0x47ba90};     // thiscall(def, id, count)
constexpr ref::Addr kDefAddFrame = {0x47b480, 0x47bb00};     // thiscall(def, id, frame)
constexpr ref::Addr kDefDtor = {0x47b360, 0x47b9e0};         // thiscall(def): groups, palettes, active; not this
                                                             // and not the frames
constexpr ref::Addr kFrameCtor = {0x47bc80, 0x47c300};       // thiscall(fr, name, fullW, fullH, data, size, comp, w, h, left, top)
constexpr ref::Addr kFrameDtor = {0x47bd50, 0x47c3d0};       // thiscall(fr): rawData; not this
constexpr ref::Addr kDraw[8] = {{0x47be90, 0x47c510}, {0x47c300, 0x47c980}, {0x47e880, 0x47ef00}, {0x47d660, 0x47dce0}, {0x47e140, 0x47e7c0}, {0x47c9c0, 0x47d040}, {0x47ce10, 0x47d490}, {0x47d250, 0x47d8d0}};
constexpr ref::Addr kBlendHalf = {0x6968f4, 0x695914}, kBlendQuarter = {0x6968fa, 0x69591a}, kRawCode = {0x6968f6, 0x695916};
constexpr ref::Addr kLatch1 = {0x696907, 0x695927}, kLatch2 = {0x696904, 0x695924}, kLatch3 = {0x6968f7, 0x695917};  // "static was read" flags, bit 0
constexpr ref::Addr kRBits = {0x69e5dc, 0x69c8d0}, kRShift = {0x69e5e4, 0x69d604}, kGBits = {0x69e5d0, 0x69c8c4}, kGShift = {0x69e5e0, 0x69d600}, kBBits = {0x69e5f0, 0x69d610},
                    kBShift = {0x69e5d8, 0x69c8cc};
}  // namespace a

const char* const kDrawNames[8] = {"DrawToPcx16", "DrawSpecial", "DrawTransparent", "Draw02",
                                   "Shadow2",     "Draw3",       "Draw3Half",       "Shadow3"};

uint32_t G32(uint32_t addr) { uint32_t v; std::memcpy(&v, reinterpret_cast<void*>(addr), 4); return v; }
uint16_t G16(uint32_t addr) { uint16_t v; std::memcpy(&v, reinterpret_cast<void*>(addr), 2); return v; }
template <class T> T F(const uint8_t* obj, int off) { T v; std::memcpy(&v, obj + off, sizeof(T)); return v; }

std::string DataPath(const char* n) { return test::OriginalDir() + "/Data/" + n; }

// Raw-segment byte of format 1 (written by the C++ initializer 0x47c200, and the test stand does not call those) and
// a reset of the flags under which three decoders remember this byte on the first call; then the pixel format and
// blend masks.
void PrepareImage(const PixelFormat& f) {
    *reinterpret_cast<uint8_t*>(uint32_t(a::kRawCode)) = kDefRawCode1;
    *reinterpret_cast<uint8_t*>(uint32_t(a::kLatch1)) &= 0xFE;
    *reinterpret_cast<uint8_t*>(uint32_t(a::kLatch2)) &= 0xFE;
    *reinterpret_cast<uint8_t*>(uint32_t(a::kLatch3)) &= 0xFE;
    ref::CallFast<void>(a::kSetPixelFormat, f.rMask, f.gMask, f.bMask);
}

struct KeyLess {
    bool operator()(const std::string& x, const std::string& y) const { return h3::StrCmpI(x.c_str(), y.c_str()) < 0; }
};

// Fast source of "garbage" for the destination.
struct Noise {
    std::vector<uint8_t> block;
    explicit Noise(std::mt19937& rng) : block(1 << 18) { for (auto& b : block) b = uint8_t(rng()); }
    void Fill(std::vector<uint8_t>& v, std::mt19937& rng) const {
        size_t at = rng() % (block.size() / 2);
        for (size_t i = 0; i < v.size(); ++i) v[i] = block[(at + i) % block.size()];
    }
};

uint32_t RandFlag(std::mt19937& rng, bool on) {  // flags are tested as a byte: the high bytes are garbage
    uint32_t v = rng() & 0xFFFFFF00u;
    if (on) v |= 1 + rng() % 255;
    return v;
}

DefBlit RandomBlit(const DefFrame& f, std::mt19937& rng, bool mirror) {
    DefBlit b;
    const int L = f.left, T = f.top, FW = f.frameW > 0 ? f.frameW : 1, FH = f.frameH > 0 ? f.frameH : 1;
    const int W = f.fullW > 0 ? f.fullW : 1, H = f.fullH > 0 ? f.fullH : 1;
    b.dW = 1 + int(rng() % 160);
    b.dH = 1 + int(rng() % 160);
    switch (rng() % 4) {
    case 0:  // full frame, the non-empty part falls into the destination window
        b.sx = 0; b.sy = 0; b.sw = f.fullW; b.sh = f.fullH;
        b.dx = -(mirror ? f.fullW - L - FW : L) + int(rng() % 48) - 24;
        b.dy = -T + int(rng() % 48) - 24;
        break;
    case 1:  // part of the non-empty rectangle
        b.sx = L - 8 + int(rng() % (FW + 16)); b.sy = T - 8 + int(rng() % (FH + 16));
        b.sw = 1 + int(rng() % (FW + 16)); b.sh = 1 + int(rng() % (FH + 16));
        b.dx = int(rng() % (b.dW + 48)) - 32; b.dy = int(rng() % (b.dH + 48)) - 32;
        break;
    case 2:  // anything, including empty and negative sizes
        b.sx = int(rng() % (2 * W + 64)) - W - 32; b.sy = int(rng() % (2 * H + 64)) - H - 32;
        b.sw = int(rng() % (W + 64)) - 16; b.sh = int(rng() % (H + 64)) - 16;
        b.dx = int(rng() % 400) - 200; b.dy = int(rng() % 400) - 200;
        break;
    default:  // srcX = 0 and a partial width — the branches with the srcX := srcW bug draw something
        b.sx = 0; b.sy = 0; b.sw = 1 + int(rng() % W); b.sh = f.fullH;
        b.dx = -L + int(rng() % 32) - 16; b.dy = -T + int(rng() % 32) - 16;
        break;
    }
    b.pitch = b.dW * 2 + int(rng() % 5);  // including an odd one
    return b;
}

void RefDraw(int fn, uint8_t* fr, const DefBlit& b, uint8_t* pal, uint32_t f1, uint32_t f2, uint32_t f3) {
    const uint32_t ad = a::kDraw[fn];
    void* t = fr;
    void* d = b.dst;
    switch (fn) {  // argument count strictly by RET n: the callee cleans the stack itself
    case 1:  // DrawSpecial: mirror, color, half (RET 0x38)
        ref::CallThis<void>(ad, t, b.sx, b.sy, b.sw, b.sh, d, b.dx, b.dy, b.dW, b.dH, b.pitch, static_cast<void*>(pal), f1, f2, f3);
        break;
    case 7:  // Shadow3: mirror (RET 0x30)
        ref::CallThis<void>(ad, t, b.sx, b.sy, b.sw, b.sh, d, b.dx, b.dy, b.dW, b.dH, b.pitch, static_cast<void*>(pal), f1);
        break;
    default:
        ref::CallThis<void>(ad, t, b.sx, b.sy, b.sw, b.sh, d, b.dx, b.dy, b.dW, b.dH, b.pitch, static_cast<void*>(pal), f1, f2);
        break;
    }
}

// Our call with the same arguments (flags — low byte, color — low 16 bits).
void MyDraw(int fn, const DefFrame& f, const DefBlit& b, const Palette16& pal, const BlendMasks& m, uint32_t f1,
            uint32_t f2, uint32_t f3) {
    auto on = [](uint32_t v) { return uint8_t(v) != 0; };
    switch (fn) {
    case 0: DefDrawToPcx16(f, b, pal, m, on(f1), on(f2)); break;
    case 1: DefDrawSpecial(f, b, pal, m, on(f1), uint16_t(f2), on(f3)); break;
    case 2: DefDrawTransparent(f, b, pal, m, on(f1), on(f2)); break;
    case 3: DefDraw02(f, b, pal, m, on(f1), on(f2)); break;
    case 4: DefShadow2(f, b, m, on(f1), on(f2)); break;
    case 5: DefDraw3(f, b, pal, m, on(f1), uint16_t(f2)); break;
    case 6: DefDraw3Half(f, b, pal, m, uint16_t(f1), on(f2)); break;
    case 7: DefShadow3(f, b, m, on(f1)); break;
    }
}

// Random valid frame of format comp: all run codes (including ones absent from the game data), raw segments.
std::vector<uint8_t> RandomFrameData(int comp, int w, int h, std::mt19937& rng) {
    std::vector<uint8_t> d;
    auto put16 = [&](size_t at, uint32_t v) { d[at] = uint8_t(v); d[at + 1] = uint8_t(v >> 8); };
    auto put32 = [&](size_t at, uint32_t v) { for (int i = 0; i < 4; ++i) d[at + i] = uint8_t(v >> (8 * i)); };
    if (comp == 0) {
        for (int i = 0; i < w * h; ++i) d.push_back(uint8_t(rng()));
        return d;
    }
    const int blocks = comp == 3 ? w / 32 : 1;
    d.resize(size_t(h) * blocks * (comp == 1 ? 4 : 2));
    for (int y = 0; y < h; ++y) {
        if (comp == 1) put32(size_t(y) * 4, uint32_t(d.size()));
        int x = 0;
        while (x < w) {
            if (comp == 3 && x % 32 == 0) put16((size_t(y) * blocks + x / 32) * 2, uint32_t(d.size()));
            else if (comp == 2 && x == 0) put16(size_t(y) * 2, uint32_t(d.size()));
            int limit = comp == 3 ? 32 - x % 32 : w - x;
            if (comp != 1 && limit > 32) limit = 32;
            if (limit > 256) limit = 256;
            const int len = 1 + int(rng() % uint32_t(limit));
            const bool raw = rng() % 3 == 0;
            if (comp == 1) {
                const uint8_t code = raw ? kDefRawCode1 : uint8_t(rng() % 4 == 0 ? rng() % 255 : rng() % 10);
                d.push_back(code);
                d.push_back(uint8_t(len - 1));
            } else {
                const uint8_t code = raw ? 7 : uint8_t(rng() % 7);
                d.push_back(uint8_t(code << 5 | (len - 1)));
            }
            if (raw) for (int i = 0; i < len; ++i) d.push_back(uint8_t(rng()));
            x += len;
        }
    }
    return d;
}

}  // namespace

TEST(Diff_Def_Synthetic) {
    std::mt19937 rng(24);
    const Noise noise(rng);
    std::vector<uint8_t> buf1, buf2;
    int frames = 0, bad = 0, invalid = 0;
    int calls[8] = {}, drawn[8] = {};
    for (int n = 0; n < test::Cases(4000); ++n) {
        const PixelFormat fmt = n % 2 ? PixelFormat::Rgb565() : PixelFormat::FromMasks(0x7C00, 0x03E0, 0x001F);
        PrepareImage(fmt);
        const BlendMasks masks = BlendMasks::FromFormat(fmt);
        const int comp = int(rng() % 4);
        const int w = comp == 3 ? 32 * (1 + int(rng() % 3)) : 1 + int(rng() % 70);
        const int h = 1 + int(rng() % 40);
        const std::vector<uint8_t> d = RandomFrameData(comp, w, h, rng);
        if (comp == 2 && d.size() > 0xFFFF) continue;
        const int left = int(rng() % 24) - 4, top = int(rng() % 24) - 4;
        const int fullW = w + left + int(rng() % 24) - 4, fullH = h + top + int(rng() % 24) - 4;
        const DefFrame f("synthetic", fullW, fullH, d.data(), d.size(), uint32_t(d.size()), comp, w, h, left, top);
        if (!ValidateDefFrame(f)) { if (invalid++ < 3) test::Fail(__FILE__, __LINE__, "frame failed validation"); continue; }
        alignas(4) uint8_t rf[0x48];
        ref::CallThis<void*>(a::kFrameCtor, static_cast<void*>(rf), "synthetic", fullW, fullH, static_cast<const void*>(d.data()),
                             uint32_t(d.size()), comp, w, h, left, top);
        alignas(4) uint8_t pal565[0x21c];
        Palette16 pal;
        for (auto& c : pal) c = uint16_t(rng());
        std::memcpy(pal565 + 0x1c, pal.data(), 0x200);
        ++frames;
        for (int fn = 0; fn < 8; ++fn) {
            if (fn == 4 && (comp == 1 || comp == 3)) continue;
            if ((fn == 6 || fn == 7) && comp != 3) continue;
            for (int t = 0; t < 4; ++t) {
                const bool mirror = rng() % 2;
                uint32_t f1 = RandFlag(rng, mirror), f2 = RandFlag(rng, rng() % 2), f3 = RandFlag(rng, false);
                const uint32_t color = (rng() & 0xFFFF0000u) | (rng() % 3 == 0 ? 0u : rng() & 0xFFFFu);
                if (fn == 1) { f2 = color; f3 = RandFlag(rng, comp == 1 && rng() % 2); }
                if (fn == 5) f2 = color;
                if (fn == 6) { f2 = f1; f1 = color; }
                DefBlit b = RandomBlit(f, rng, mirror);
                const size_t size = size_t(b.dH + 4) * size_t(b.pitch) + 64;
                const size_t at = size_t(2 * b.pitch + 16 + int(rng() % 2));
                buf1.resize(size);
                noise.Fill(buf1, rng);
                buf2 = buf1;
                const std::vector<uint8_t> before = buf1;
                b.dst = buf1.data() + at;
                RefDraw(fn, rf, b, pal565, f1, f2, f3);
                b.dst = buf2.data() + at;
                MyDraw(fn, f, b, pal, masks, f1, f2, f3);
                ++calls[fn];
                if (buf1 != before) ++drawn[fn];
                if (buf1 != buf2 && bad++ < 5)
                    test::Fail(__FILE__, __LINE__, std::string(kDrawNames[fn]) + " comp " + std::to_string(comp) + " " +
                                                       std::to_string(w) + "x" + std::to_string(h) + " case " + std::to_string(n));
            }
        }
        ref::CallThis<void>(a::kFrameDtor, static_cast<void*>(rf));
    }
    std::printf("  synthetic frames %d\n", frames);
    for (int fn = 0; fn < 8; ++fn) std::printf("    %-16s calls %6d, %6d of them drew\n", kDrawNames[fn], calls[fn], drawn[fn]);
    CHECK_EQ(invalid, 0);
    CHECK_EQ(bad, 0);
}

TEST(Diff_Def_BlendMasks) {
    std::mt19937 rng(21);
    int bad = 0;
    for (int n = 0; n < test::Cases(3000); ++n) {
        uint32_t r = rng(), g = rng(), b = rng();
        if (n % 3 == 0) { r = 0xF800; g = 0x07E0; b = 0x001F; }
        if (n % 3 == 1) {  // contiguous masks of different lengths
            auto m = [&]() { int s = rng() % 32, l = rng() % 33; return uint32_t(((1ull << l) - 1) << s); };
            r = m(); g = m(); b = m();
        }
        ref::CallFast<void>(a::kBlendMasks, r, g, b);
        BlendMasks mine = BlendMasks::FromMasks(r, g, b);
        if ((G16(a::kBlendHalf) != mine.half || G16(a::kBlendQuarter) != mine.quarter) && bad++ < 5)
            test::Fail(__FILE__, __LINE__, "masks " + std::to_string(r) + "/" + std::to_string(g) + "/" + std::to_string(b));
    }
    CHECK_EQ(bad, 0);
    CHECK_EQ(BlendMasks::FromFormat(PixelFormat::Rgb565()).half, 0x7BEF);
    CHECK_EQ(BlendMasks::FromFormat(PixelFormat::Rgb565()).quarter, 0x39E7);
}

TEST(Diff_Def_GroupsByType) {
    int bad = 0;
    std::mt19937 rng(22);
    for (uint32_t n = 0; n < 0x2000; ++n) {
        uint32_t t = n < 0x1000 ? n : rng();
        if (ref::CallFast<int>(a::kGroupsByType, t) != DefGroupsByType(t) && bad++ < 5) test::Fail(__FILE__, __LINE__, "type " + std::to_string(t));
    }
    CHECK_EQ(bad, 0);
}

TEST(Diff_Def_AllFiles) {
    LodArchive lod;
    if (!lod.Open(DataPath("H3sprite.lod"))) SKIP("no H3sprite.lod");
    std::mt19937 rng(23);
    const Noise noise(rng);
    const PixelFormat formats[] = {PixelFormat::Rgb565(), PixelFormat::FromMasks(0x7C00, 0x03E0, 0x001F)};
    std::vector<uint8_t> data, buf1, buf2;
    int defs = 0, frames = 0, invalid = 0, bad = 0, badDraw = 0;
    int calls[8] = {}, drawn[8] = {};
    for (int i = 0; i < int(lod.Entries().size()); ++i) {
        const LodEntry& e = lod.Entries()[i];
        if (e.type < 0x40 || e.type > 0x49 || !lod.Read(i, data)) continue;
        const PixelFormat& fmt = formats[defs % 2];
        PrepareImage(fmt);
        const BlendMasks masks = BlendMasks::FromFormat(fmt);
        std::unique_ptr<Def> mineDef = ParseDef(data.data(), data.size(), e.name, fmt);
        if (!mineDef) {
            if (bad++ < 5) test::Fail(__FILE__, __LINE__, std::string("parse ") + e.name);
            continue;
        }
        ++defs;
        const Def& mine = *mineDef;
        const bool trace = std::getenv("H3_TRACE") != nullptr;
        if (trace) std::printf("DEF %s\n", e.name);

        // Reference: the body of Load — Init, AddDefGroup, frame constructors (one object per key), AddFrameToGroup.
        DefFileHeader h;
        std::memcpy(&h, data.data(), sizeof(h));
        alignas(4) uint8_t def[0x38];
        std::memset(def, 0xA5, sizeof(def));
        ref::CallThis<void>(a::kDefInit, static_cast<void*>(def), e.name, h.type, h.width, h.height);
        std::map<std::string, std::unique_ptr<uint8_t[]>, KeyLess> refFrames;
        std::map<const uint8_t*, std::pair<const DefFrame*, bool>> pairs;  // reference frame -> our frame,
                                                                           // data entirely in the file
        bool ok = true;
        {
            struct GH { uint32_t id, count; size_t names, offs; };
            std::vector<GH> ghs;
            size_t p = sizeof(h);
            for (int32_t g = 0; g < h.groupCount; ++g) {
                GH gh;
                std::memcpy(&gh.id, data.data() + p, 4);
                std::memcpy(&gh.count, data.data() + p + 4, 4);
                gh.names = p + 16;
                gh.offs = gh.names + 13 * size_t(gh.count);
                p = gh.offs + 4 * size_t(gh.count);
                ghs.push_back(gh);
            }
            for (const GH& gh : ghs) {
                ref::CallThis<void>(a::kDefAddGroup, static_cast<void*>(def), gh.id, gh.count);
                for (uint32_t j = 0; j < gh.count; ++j) {
                    uint32_t off;
                    std::memcpy(&off, data.data() + gh.offs + 4 * j, 4);
                    DefFrameHeader fh;
                    std::memcpy(&fh, data.data() + off, sizeof(fh));
                    const char* fname = reinterpret_cast<const char*>(data.data() + gh.names + 13 * j);
                    char key[13] = {};
                    std::strncpy(key, fname, 12);
                    auto& slot = refFrames[key];
                    if (!slot) {
                        slot.reset(new uint8_t[0x48]);
                        std::memset(slot.get(), 0xA5, 0x48);
                        const bool inFile = size_t(off) + sizeof(fh) + fh.size <= data.size();
                        std::vector<uint8_t> padded;
                        const uint8_t* src = data.data() + off + sizeof(fh);
                        if (!inFile) {  // SGTWMTA/B: the original reads past the buffer end, we have zeros there
                            padded.assign(fh.size, 0);
                            std::memcpy(padded.data(), src, data.size() - off - sizeof(fh));
                            src = padded.data();
                        }
                        ref::CallThis<void*>(a::kFrameCtor, static_cast<void*>(slot.get()), fname, fh.fullW, fh.fullH,
                                             static_cast<const void*>(src), fh.size, fh.comp, fh.w, fh.h, fh.left, fh.top);
                        pairs[slot.get()] = {nullptr, inFile};
                    }
                    ref::CallThis<void>(a::kDefAddFrame, static_cast<void*>(def), gh.id, static_cast<void*>(slot.get()));
                }
            }
        }

        // DEF fields, groups and frame order; the mapping of reference frames to ours must be one-to-one.
        ok = ok && std::string(reinterpret_cast<char*>(def + 4)) == mine.Name() && F<uint32_t>(def, 0x14) == uint32_t(mine.Type()) &&
             F<int32_t>(def, 0x28) == int32_t(mine.groups.size()) && F<uint32_t>(def, 0x30) == mine.width &&
             F<uint32_t>(def, 0x34) == mine.height;
        std::map<const DefFrame*, const uint8_t*> back;
        for (size_t g = 0; ok && g < mine.groups.size(); ++g) {
            const uint8_t* grp = F<const uint8_t*>(F<const uint8_t*>(def, 0x1c), int(4 * g));
            const int32_t active = F<int32_t>(F<const uint8_t*>(def, 0x2c), int(4 * g));
            const DefGroup& mg = mine.groups[g];
            if ((active != 0) != mg.active || (grp != nullptr) != mg.active) { ok = false; break; }
            if (!grp) continue;
            if (F<uint32_t>(grp, 0) != mg.frames.size() || F<uint32_t>(grp, 4) != mg.capacity) { ok = false; break; }
            for (size_t j = 0; j < mg.frames.size(); ++j) {
                const uint8_t* rf = F<const uint8_t*>(F<const uint8_t*>(grp, 8), int(4 * j));
                auto it = pairs.find(rf);
                if (it == pairs.end()) { ok = false; break; }
                if (!it->second.first) it->second.first = mg.frames[j];
                auto bk = back.emplace(mg.frames[j], rf).first;
                if (it->second.first != mg.frames[j] || bk->second != rf) { ok = false; break; }
            }
        }
        // Frame fields and data.
        for (auto& kv : pairs) {
            const uint8_t* rf = kv.first;
            const DefFrame* mf = kv.second.first;  // nullptr — frame displaced by a repeated group id (same in ours)
            if (!ok || !mf) continue;
            const uint8_t* raw = F<const uint8_t*>(rf, 0x44);
            ok = std::string(reinterpret_cast<const char*>(rf + 4)) == mf->Name() && F<uint32_t>(rf, 0x14) == 0x40 &&
                 F<uint32_t>(rf, 0x1c) == mf->rawDataSize && F<uint32_t>(rf, 0x20) == mf->dataSize &&
                 F<int32_t>(rf, 0x24) == mf->comp && F<int32_t>(rf, 0x28) == mf->fullW && F<int32_t>(rf, 0x2c) == mf->fullH &&
                 F<int32_t>(rf, 0x30) == mf->frameW && F<int32_t>(rf, 0x34) == mf->frameH && F<int32_t>(rf, 0x38) == mf->left &&
                 F<int32_t>(rf, 0x3c) == mf->top && F<int32_t>(rf, 0x40) == mf->width2 &&
                 std::memcmp(raw, mf->data.data(), mf->rawDataSize) == 0;
        }
        // 16-bit palette — as in Load: H3BasePalette888(rgb) and InitiateFromPalette888 with the format globals.
        {
            alignas(4) uint8_t p888[0x31c], p565[0x21c];
            ref::CallThis<void*>(a::kPal888Ctor, static_cast<void*>(p888), static_cast<const void*>(h.pal));
            ref::CallThis<void*>(a::kPalFromBits, static_cast<void*>(p565), static_cast<void*>(p888), G32(a::kRBits),
                                 G32(a::kRShift), G32(a::kGBits), G32(a::kGShift), G32(a::kBBits), G32(a::kBShift));
            ok = ok && std::memcmp(p565 + 0x1c, mine.pal16.data(), 0x200) == 0;
        }
        if (!ok && bad++ < 5) test::Fail(__FILE__, __LINE__, std::string("objects ") + e.name);

        // Drawing: a random palette per DEF, three calls per frame (only frames lying entirely in the file).
        alignas(4) uint8_t pal565[0x21c];
        Palette16 pal;
        for (auto& c : pal) c = uint16_t(rng());
        std::memcpy(pal565 + 0x1c, pal.data(), 0x200);
        for (auto& kv : pairs) {
            if (!ok || !kv.second.first || !kv.second.second) continue;
            const DefFrame& f = *kv.second.first;
            uint8_t* rf = const_cast<uint8_t*>(kv.first);
            if (!ValidateDefFrame(f)) {  // the original would read past the frame data
                if (invalid++ < 8) std::printf("  skipped corrupted frame %s/%s\n", e.name, f.Name());
                continue;
            }
            ++frames;
            // Frames of formats 0/2 are few (tiles 0x45): they get more calls and Draw02/Shadow2 more often.
            const bool fmt02 = f.comp == 0 || f.comp == 2;
            for (int t = 0; t < (fmt02 ? 16 : 3); ++t) {
                int fn;
                for (;;) {  // only branches that do not read data of another format as their own
                    fn = fmt02 && rng() % 2 ? 3 + int(rng() % 2) : int(rng() % 8);
                    if (fn == 4 && (f.comp == 1 || f.comp == 3)) continue;
                    if ((fn == 6 || fn == 7) && f.comp != 3) continue;
                    break;
                }
                const bool mirror = rng() % 2;
                uint32_t f1 = RandFlag(rng, mirror), f2 = RandFlag(rng, rng() % 2), f3 = RandFlag(rng, false);
                const uint32_t color = (rng() & 0xFFFF0000u) | (rng() % 3 == 0 ? 0u : rng() & 0xFFFFu);
                if (fn == 1) { f2 = color; f3 = RandFlag(rng, f.comp == 1 && rng() % 2); }
                if (fn == 5) f2 = color;
                if (fn == 6) { f2 = f1; f1 = color; }  // Draw3Half(color, mirror)
                DefBlit b = RandomBlit(f, rng, mirror);
                const size_t size = size_t(b.dH + 4) * size_t(b.pitch) + 64;
                const size_t at = size_t(2 * b.pitch + 16 + int(rng() % 2));
                buf1.resize(size);
                noise.Fill(buf1, rng);
                buf2 = buf1;
                const std::vector<uint8_t> before = buf1;
                if (trace) std::printf("  %s %s comp %d src %d,%d %dx%d dst %d,%d in %dx%d p %d f %08x %08x %08x\n", kDrawNames[fn], f.Name(), f.comp, b.sx, b.sy, b.sw, b.sh, b.dx, b.dy, b.dW, b.dH, b.pitch, f1, f2, f3);
                b.dst = buf1.data() + at;
                RefDraw(fn, rf, b, pal565, f1, f2, f3);
                b.dst = buf2.data() + at;
                MyDraw(fn, f, b, pal, masks, f1, f2, f3);
                ++calls[fn];
                if (buf1 != before) ++drawn[fn];
                if (buf1 != buf2 && badDraw++ < 5)
                    test::Fail(__FILE__, __LINE__, std::string(kDrawNames[fn]) + " " + e.name + "/" + f.Name() + " comp " +
                                                       std::to_string(f.comp) + " src " + std::to_string(b.sx) + "," +
                                                       std::to_string(b.sy) + " " + std::to_string(b.sw) + "x" +
                                                       std::to_string(b.sh) + " dst " + std::to_string(b.dx) + "," +
                                                       std::to_string(b.dy) + " in " + std::to_string(b.dW) + "x" +
                                                       std::to_string(b.dH) + " mirror " + std::to_string(mirror));
            }
        }
        for (auto& kv : refFrames) ref::CallThis<void>(a::kFrameDtor, static_cast<void*>(kv.second.get()));
        ref::CallThis<void>(a::kDefDtor, static_cast<void*>(def));
    }
    std::printf("  compared %d DEF, drew %d frames, skipped corrupted %d\n", defs, frames, invalid);
    for (int fn = 0; fn < 8; ++fn) std::printf("    %-16s calls %6d, %6d of them drew\n", kDrawNames[fn], calls[fn], drawn[fn]);
    CHECK(defs > 2500);
    CHECK_EQ(bad, 0);
    CHECK_EQ(badDraw, 0);
}

namespace {

// State comparison: held DEFs (reference/ours), their groups and frames, reference counts, the whole cache.
// The object mapping is rebuilt from scratch at every step and must be one-to-one (shared frames are shared on both).
// The image's cache entries an earlier test left (EarlySetup keeps its walls and hero portraits, a screen test its
// cursor bitmaps...): their keys in lower case. They are left out of the comparison and of the test's names (a name
// the image still holds would come back as the earlier object, loaded in another mode or format).
std::set<std::string> LeftoverKeys() {
    std::set<std::string> keys;
    for (const ref::RefCacheEntry& e : ref::RefCacheItems()) {
        std::string k = e.key;
        for (char& c : k) c = char(std::tolower(static_cast<unsigned char>(c)));
        keys.insert(k);
    }
    return keys;
}

bool CompareLoaded(const std::vector<std::pair<uint8_t*, Def*>>& held, const ResourceCache& cache,
                   const std::set<std::string>& leftovers,
                   std::string& why) {
    std::map<const void*, const void*> fwd, bwd;
    auto bind = [&](const void* r, const void* m) {
        auto a = fwd.emplace(r, m).first;
        auto b = bwd.emplace(m, r).first;
        return a->second == m && b->second == r;
    };
    for (const auto& h : held) {
        const uint8_t* r = h.first;
        const Def* m = h.second;
        if (!bind(r, m)) { why = "DEFs not one-to-one"; return false; }
        if (F<int32_t>(r, 0x18) != m->Refs()) { why = std::string("ref DEF ") + m->Name(); return false; }
        if (F<int32_t>(r, 0x28) != int32_t(m->groups.size())) { why = "groupsCount"; return false; }
        for (size_t g = 0; g < m->groups.size(); ++g) {
            const uint8_t* grp = F<const uint8_t*>(F<const uint8_t*>(r, 0x1c), int(4 * g));
            const DefGroup& mg = m->groups[g];
            if ((grp != nullptr) != mg.active) { why = "group"; return false; }
            if (!grp) continue;
            if (F<uint32_t>(grp, 0) != mg.frames.size()) { why = "frame count"; return false; }
            for (size_t j = 0; j < mg.frames.size(); ++j) {
                const uint8_t* rf = F<const uint8_t*>(F<const uint8_t*>(grp, 8), int(4 * j));
                const DefFrame* mf = mg.frames[j];
                if (!bind(rf, mf)) { why = std::string("frames not one-to-one: ") + mf->Name(); return false; }
                if (F<int32_t>(rf, 0x18) != mf->Refs() || F<uint32_t>(rf, 0x1c) != mf->rawDataSize ||
                    F<int32_t>(rf, 0x30) != mf->frameW || std::string(reinterpret_cast<const char*>(rf + 4)) != mf->Name()) {
                    why = std::string("frame ") + mf->Name() + " ref " + std::to_string(F<int32_t>(rf, 0x18)) + " vs " +
                          std::to_string(mf->Refs());
                    return false;
                }
            }
        }
    }
    // Cache: the same keys in the same order and the same objects.
    std::vector<ref::RefCacheEntry> rc;
    for (ref::RefCacheEntry& e : ref::RefCacheItems()) {
        std::string k = e.key;
        for (char& c : k) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (!leftovers.count(k)) rc.push_back(std::move(e));
    }
    std::vector<std::pair<std::string, const ResourceItem*>> mc = cache.Items();
    if (rc.size() != mc.size()) {
        why = "cache size " + std::to_string(rc.size()) + " vs " + std::to_string(mc.size());
        return false;
    }
    for (size_t i = 0; i < mc.size(); ++i) {
        const auto& re = rc[i];
        if (re.key != mc[i].first) { why = "cache key " + re.key + " vs " + mc[i].first; return false; }
        auto it = fwd.find(re.item);
        if (it == fwd.end() || it->second != mc[i].second) { why = "object in cache " + re.key; return false; }
    }
    return true;
}

void RefRelease(uint8_t* r) {
    const uint32_t vDeref = F<uint32_t>(F<const uint8_t*>(r, 0), 4);  // vftable slot 1
    ref::CallThis<void>(vDeref, static_cast<void*>(r));
}

}  // namespace

static void RunDefLoad(int mode) {
    LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(1).IsOpen()) SKIP("no H3sprite.lod");
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    ref::SetRefMode(mode);
    const PixelFormat fmt = PixelFormat::Rgb565();
    PrepareImage(fmt);

    // Name pool: DEFs that have frames with keys from other DEFs (shared frame cache), and random others.
    std::mt19937 rng(25 + mode);
    std::map<std::string, std::vector<std::string>, KeyLess> byFrame;
    std::vector<std::string> all;
    std::vector<uint8_t> data;
    for (int li = 0; li < LodSet::ListSize(mode, LodList::Sprites); ++li) {  // archives of the mode's sprite list
    const LodArchive& sprites = set.Lod(LodSet::ListItem(mode, LodList::Sprites, li));
    for (int i = 0; i < int(sprites.Entries().size()); ++i) {
        const LodEntry& e = sprites.Entries()[i];
        if (e.type < 0x40 || e.type > 0x49 || !sprites.Read(i, data)) continue;
        std::unique_ptr<Def> d = ParseDef(data.data(), data.size(), e.name, fmt);
        if (!d) continue;
        all.push_back(e.name);
        for (const auto& f : d->ownFrames) byFrame[f->Name()].push_back(e.name);
    }
    }
    std::set<std::string> pool;
    for (const auto& kv : byFrame)
        if (kv.second.size() > 1)
            for (const auto& n : kv.second) pool.insert(n);
    const size_t shared = pool.size();
    while (pool.size() < shared + 150) pool.insert(all[rng() % all.size()]);
    std::vector<std::string> names(pool.begin(), pool.end());

    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &set;
    ctx.mode = mode;
    ctx.format = fmt;
    const std::set<std::string> leftovers = LeftoverKeys();
    const size_t refBase = ref::RefCacheItems().size();
    {
        // (the DEFs an earlier test left in the image's cache, or whose frames it holds, are not loaded here)
        auto lower = [](std::string k) {
            for (char& c : k) c = char(std::tolower(static_cast<unsigned char>(c)));
            return k;
        };
        std::set<std::string> excluded;
        for (const auto& kv : byFrame)
            if (leftovers.count(lower(kv.first)))
                for (const auto& n : kv.second) excluded.insert(lower(n));
        names.erase(std::remove_if(names.begin(), names.end(),
                                   [&](const std::string& n) { return leftovers.count(lower(n)) || excluded.count(lower(n)); }),
                    names.end());
    }
    std::vector<std::pair<uint8_t*, Def*>> held;
    int loads = 0, releases = 0, bad = 0;
    for (int step = 0; step < 4000 && bad == 0; ++step) {
        const bool load = held.empty() || (held.size() < 120 && rng() % 100 < 60);
        std::string what;
        if (load) {
            std::string n = names[rng() % names.size()];
            if (rng() % 3 == 0)
                for (char& c : n)
                    c = char(rng() % 2 ? std::tolower(static_cast<unsigned char>(c)) : std::toupper(static_cast<unsigned char>(c)));
            uint8_t* r = ref::CallThis<uint8_t*>(a::kDefLoad, n.c_str());
            Def* m = LoadDef(ctx, n.c_str());
            ++loads;
            what = "load " + n;
            if (!r || !m) { test::Fail(__FILE__, __LINE__, what + ": nullptr"); ++bad; break; }
            held.push_back({r, m});
            // Frame data of the just-loaded DEF and the palette.
            for (size_t g = 0; g < m->groups.size(); ++g) {
                const uint8_t* grp = F<const uint8_t*>(F<const uint8_t*>(r, 0x1c), int(4 * g));
                if (!grp || !m->groups[g].active) continue;
                for (size_t j = 0; j < m->groups[g].frames.size(); ++j) {
                    const uint8_t* rf = F<const uint8_t*>(F<const uint8_t*>(grp, 8), int(4 * j));
                    const DefFrame* mf = m->groups[g].frames[j];
                    if (F<uint32_t>(rf, 0x1c) == mf->rawDataSize &&
                        std::memcmp(F<const uint8_t*>(rf, 0x44), mf->data.data(), mf->rawDataSize) != 0 && bad++ < 5)
                        test::Fail(__FILE__, __LINE__, what + ": frame data " + mf->Name());
                }
            }
            if (std::memcmp(F<const uint8_t*>(r, 0x20) + 0x1c, m->pal16.data(), 0x200) != 0 && bad++ < 5)
                test::Fail(__FILE__, __LINE__, what + ": palette");
        } else {
            const size_t k = rng() % held.size();
            what = std::string("release ") + held[k].second->Name();
            RefRelease(held[k].first);
            cache.Release(held[k].second);
            ++releases;
            held.erase(held.begin() + long(k));
        }
        std::string why;
        if (!CompareLoaded(held, cache, leftovers, why)) { test::Fail(__FILE__, __LINE__, what + ": " + why); ++bad; }
    }
    while (bad == 0 && !held.empty()) {
        RefRelease(held.back().first);
        cache.Release(held.back().second);
        held.pop_back();
        std::string why;
        if (!CompareLoaded(held, cache, leftovers, why)) { test::Fail(__FILE__, __LINE__, "final release: " + why); ++bad; }
    }
    std::printf("  pool %zu DEF (%zu with shared frame keys), loads %d, releases %d, in cache at the end: %zu / %zu\n",
                names.size(), shared, loads, releases, ref::RefCacheItems().size() - refBase, cache.Size());
    CHECK_EQ(bad, 0);
    CHECK_EQ(cache.Size(), size_t(0));
}

TEST(Diff_Def_Load_Mode2) { RunDefLoad(2); }
TEST(Diff_Def_Load_Mode3) { RunDefLoad(3); }
