#include "h3/res/def.h"

#include "h3/res/hsv.h"
#include "h3/res/pixel.h"
#include "h3/res/res_types.h"

#include <cstring>
#include <map>

#include "h3/core/text.h"
#include "h3/mod/options.h"

namespace h3::res {
namespace {

std::string Key12(const char* s) {
    char k[13] = {};
    std::strncpy(k, s, 12);
    return k;
}

struct KeyLess {
    bool operator()(const std::string& a, const std::string& b) const { return StrCmpI(a.c_str(), b.c_str()) < 0; }
};

inline uint16_t Ld16(const uint8_t* p) {
    uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}

// What a decoder paints with, in the destination's format: the sprite's colours, a colour argument, the blend masks.
template <class P>
struct Paint {
    const P* colors = nullptr;
    P color = 0;
    P half = 0, quarter = 0;

    Paint(const Palette16* pal, const BlendMasks& m, uint16_t color565) : color(FromColor565<P>(color565)) {
        if (pal) colors = pal->Colors<P>();
        if constexpr (kDeepPixel<P>) {
            half = kDeepHalf;
            quarter = kDeepQuarter;
        } else {
            half = P(m.half);
            quarter = P(m.quarter);
        }
    }
    void Put(uint8_t* p, uint32_t index) const { StorePixel(p, colors[index]); }
    void PutBlended(uint8_t* p, uint32_t index) const { StorePixel(p, BlendPixels(colors[index], LoadPixel<P>(p), half)); }
    void PutColor(uint8_t* p) const { StorePixel(p, color); }
    // HD.True32's DrawAdvObjWithFlagAlpha (HD_TC2.dll 0x02003970) halves the 565 number as if it were a 32-bit pixel.
    void PutNumberBlended(uint8_t* p, uint16_t number) const { StorePixel(p, BlendPixels(P(number), LoadPixel<P>(p), half)); }
    void Darken(uint8_t* p) const { StorePixel(p, HalfPixel(LoadPixel<P>(p), half)); }
    void DarkenLight(uint8_t* p) const { StorePixel(p, LightPixel(LoadPixel<P>(p), half, quarter)); }
};

// Result of the common clipping (§7.1): column/row inside the non-empty frame rectangle and the destination area.
struct Clipped {
    uint32_t x0, y0;
    int32_t sw, sh, dx, dy;
};

// The same sequence in all decoders; only the tile decoders (format 0/2 and its shadow) have vflip.
bool Clip(const DefFrame& f, const DefBlit& b, bool mirror, bool vflip, Clipped& c) {
    int32_t sx = b.sx, sy = b.sy, sw = b.sw, sh = b.sh, dx = b.dx, dy = b.dy;
    if (mirror) sx = f.fullW - sx - sw;
    if (vflip) sy = f.fullH - sy - sh;
    if (dx < 0) { if (!mirror) sx -= dx; sw += dx; dx = 0; }
    if (dy < 0) { if (!vflip) sy -= dy; sh += dy; dy = 0; }
    if (b.dW < sw + dx) { if (mirror) sx += sw - b.dW + dx; sw = b.dW - dx; }
    if (b.dH < sh + dy) { if (vflip) sy += sh - b.dH + dy; sh = b.dH - dy; }
    if (sx < f.left) { int32_t d = f.left - sx; if (!mirror) dx += d; sw -= d; sx = f.left; }
    if (sy < f.top) { int32_t d = f.top - sy; if (!vflip) dy += d; sh -= d; sy = f.top; }
    const int32_t right = f.frameW + f.left, bottom = f.frameH + f.top;
    if (right < sx + sw) { if (mirror) dx += sx - right + sw; sw = right - sx; }
    if (bottom < sh + sy) { if (vflip) dy += sy - bottom + sh; sh = bottom - sy; }
    c.x0 = uint32_t(sx - f.left);
    c.y0 = uint32_t(sy - f.top);
    c.sw = sw; c.sh = sh; c.dx = dx; c.dy = dy;
    return sw > 0 && sh > 0;
}

// Walk over a row's segments (shared by formats 1/2/3): the stream at position pos starts at column acc; skip up to
// x0 and emit sw pixels: px(k, raw, v), v is an index (raw) or a run code. Column counting is unsigned, as in the
// original.
template <class Px>
void WalkRow(const std::vector<uint8_t>& d, size_t pos, bool fmt1, uint32_t acc, uint32_t x0, uint32_t sw, Px&& px) {
    const size_t n = d.size();
    const uint32_t raw = fmt1 ? kDefRawCode1 : 7u;
    uint32_t code = 0, len = 0;
    auto seg = [&]() -> bool {
        if (fmt1) {
            if (pos + 2 > n) return false;
            code = d[pos];
            len = d[pos + 1] + 1u;
            pos += 2;
        } else {
            if (pos + 1 > n) return false;
            code = d[pos] >> 5;
            len = (d[pos] & 31u) + 1u;
            pos += 1;
        }
        return true;
    };
    if (!seg()) return;
    while (acc + len <= x0) {
        acc += len;
        if (code == raw) pos += len;
        if (!seg()) return;
    }
    len -= x0 - acc;
    if (code == raw) pos += x0 - acc;
    uint32_t k = 0, rem = sw;
    for (;;) {
        const uint32_t cnt = len < rem ? len : rem;
        if (code == raw) {
            if (pos > n || n - pos < cnt) return;
            for (uint32_t i = 0; i < cnt; ++i) px(k + i, true, d[pos + i]);
            pos += cnt;
        } else {
            for (uint32_t i = 0; i < cnt; ++i) px(k + i, false, code);
        }
        k += cnt;
        rem -= cnt;
        if (rem == 0) break;
        if (!seg()) return;
    }
}

enum class Layout { Fmt0, Fmt1, Fmt2, Fmt3 };

// Clipping and row-by-row walk in layout lay; op(uint8_t* destination pixel, raw, v), a pixel is step bytes.
// Without mirror pixel k of a row goes to column dx+k, with mirror to dx+sw-1-k; with vflip row r goes to dy+sh-1-r.
template <class Op>
void WalkFrame(const DefFrame& f, const DefBlit& b, Layout lay, bool mirror, bool vflip, int step, Op&& op) {
    Clipped c;
    if (!Clip(f, b, mirror, vflip, c)) return;
    const std::vector<uint8_t>& d = f.data;
    for (int32_t r = 0; r < c.sh; ++r) {
        uint8_t* row = b.dst + intptr_t(vflip ? c.dy + c.sh - 1 - r : c.dy + r) * b.pitch;
        auto px = [&](uint32_t k, bool raw, uint32_t v) {
            op(row + step * intptr_t(mirror ? c.dx + c.sw - 1 - int32_t(k) : c.dx + int32_t(k)), raw, v);
        };
        const uint32_t y = c.y0 + uint32_t(r);
        switch (lay) {
        case Layout::Fmt0: {
            const uint32_t pos = c.x0 + uint32_t(f.width2) * y;
            if (pos > d.size() || d.size() - pos < uint32_t(c.sw)) return;
            for (int32_t k = 0; k < c.sw; ++k) px(uint32_t(k), true, d[pos + k]);
            break;
        }
        case Layout::Fmt1: {
            const size_t at = size_t(y) * 4;
            if (at + 4 > d.size()) return;
            uint32_t off;
            std::memcpy(&off, d.data() + at, 4);
            WalkRow(d, off, true, 0, c.x0, uint32_t(c.sw), px);
            break;
        }
        case Layout::Fmt2: {
            const size_t at = size_t(y) * 2;
            if (at + 2 > d.size()) return;
            WalkRow(d, Ld16(d.data() + at), false, 0, c.x0, uint32_t(c.sw), px);
            break;
        }
        case Layout::Fmt3: {
            const size_t at = size_t((uint32_t(f.frameW) >> 5) * y + (c.x0 >> 5)) * 2;
            if (at + 2 > d.size()) return;
            WalkRow(d, Ld16(d.data() + at), false, c.x0 & ~31u, c.x0, uint32_t(c.sw), px);
            break;
        }
        }
    }
}

// The walk with the paint of the destination's format: op(paint, destination pixel, raw, v).
template <class Op>
void Draw(const DefFrame& f, const DefBlit& b, Layout lay, bool mirror, bool vflip, const Palette16* pal,
          const BlendMasks& m, uint16_t color, Op&& op) {
    auto draw = [&](const auto& paint) {
        WalkFrame(f, b, lay, mirror, vflip, int(sizeof(paint.color)),
                  [&](uint8_t* p, bool raw, uint32_t v) { op(paint, p, raw, v); });
    };
    if (b.deep) draw(Paint<uint32_t>(pal, m, color));
    else draw(Paint<uint16_t>(pal, m, color));
}

}  // namespace

// CSprite::GetNumSeqs GOG 0x47c1d0.
int DefGroupsByType(uint32_t type) {
    switch (type) {
    case res_type::kSprite: case res_type::kAdventureObject: case res_type::kTileset: case res_type::kPointer:
    case res_type::kInterface: return 1;
    case res_type::kCreature: return 22;
    case res_type::kHero: return 18;
    case res_type::kCombatHero: return 5;
    default: return 0;
    }
}

// CSpriteFrame::SetPixelFormat GOG 0x47c460: the blend masks from the bit counts of the low 16 bits of each mask.
BlendMasks BlendMasks::FromMasks(uint32_t r, uint32_t g, uint32_t b) {
    auto bits16 = [](uint32_t v) {
        uint32_t n = 0;
        for (int i = 0; i < 16; ++i) n += (v >> i) & 1u;
        return n;
    };
    const uint32_t rb = bits16(r), gb = bits16(g), bb = bits16(b);
    const uint32_t R = (1u << rb) - 1, G = (1u << gb) - 1, B = (1u << bb) - 1;
    const uint32_t sR = (bb + gb) & 31u, sG = bb & 31u;  // SHL r32, cl
    BlendMasks m;
    m.half = uint16_t(((R / 2) << sR) | ((G / 2) << sG) | (B / 2));
    m.quarter = uint16_t(((R / 4) << sR) | ((G / 4) << sG) | (B / 4));
    return m;
}

// CSpriteFrame::CSpriteFrame GOG 0x47c360 (the cropped frame of every DEF type with sequences).
DefFrame::DefFrame(const char* name, int32_t fullW_, int32_t fullH_, const uint8_t* src, size_t avail, uint32_t size,
                   int32_t comp_, int32_t w, int32_t h, int32_t left_, int32_t top_)
    : ResourceItem(name, res_type::kSprite) {
    comp = comp_;
    frameW = w;
    frameH = h;
    width2 = w;
    fullW = fullW_;
    fullH = fullH_;
    left = left_;
    top = top_;
    dataSize = uint32_t(w) * uint32_t(h);
    rawDataSize = size ? size : dataSize;
    data.assign(rawDataSize, 0);
    std::memcpy(data.data(), src, avail < rawDataSize ? avail : rawDataSize);
}

// CSprite::CSprite GOG 0x47b920: GetNumSeqs(type) empty sequences.
Def::Def(const char* name, uint32_t type, uint32_t width_, uint32_t height_)
    : ResourceItem(name, int(type)), width(width_), height(height_) {
    groups.resize(size_t(DefGroupsByType(type)));
}

// CSprite::dispose GOG 0x55d1a0: ref--; at 0 every frame of every valid sequence is disposed, then
// resource::dispose GOG 0x55d0f0 (the second ref-- leaves 0; the cache node is erased and the sprite deleted).
void Def::Release(ResourceCache& cache) {
    DropRef();
    if (Refs() != 0 || cache.keepSprites) return;
    const int n = DefGroupsByType(uint32_t(Type()));
    for (int i = 0; i < n; ++i) {
        if (i >= int(groups.size()) || !groups[i].active) continue;
        for (DefFrame* f : groups[i].frames) {
            if (!f) continue;
            bool own = false;
            for (const auto& o : ownFrames) own = own || o.get() == f;
            if (own) f->DropRef();  // frame outside the cache: destroyed together with the DEF
            else cache.Release(f);
        }
    }
    DropRef();  // as in the original: a repeated check (ref is already 0)
    if (Refs() == 0) cache.Erase(this);
}

bool ValidateDefFrame(const DefFrame& f) {
    const std::vector<uint8_t>& d = f.data;
    const size_t n = d.size();
    if (f.frameW < 0 || f.frameH < 0) return false;
    const uint32_t w = uint32_t(f.frameW), h = uint32_t(f.frameH);
    if (f.comp == 0) return uint64_t(w) * h <= n && f.width2 == f.frameW;
    if (f.comp != 1 && f.comp != 2 && f.comp != 3) return false;
    const bool fmt1 = f.comp == 1;
    const size_t entry = fmt1 ? 4 : 2;
    const uint32_t blocks = f.comp == 3 ? w / 32 : 1;
    if (f.comp == 3 && w % 32 != 0) return false;
    if (uint64_t(h) * blocks * entry > n) return false;
    const uint32_t raw = fmt1 ? kDefRawCode1 : 7u;
    for (uint32_t y = 0; y < h; ++y) {
        size_t pos;
        if (fmt1) {
            uint32_t off;
            std::memcpy(&off, d.data() + y * 4, 4);
            pos = off;
        } else {
            pos = Ld16(d.data() + size_t(y) * blocks * 2);
        }
        uint32_t x = 0;
        while (x < w) {
            if (f.comp == 3 && x % 32 == 0 && Ld16(d.data() + (size_t(y) * blocks + x / 32) * 2) != pos) return false;
            uint32_t code, len;
            if (fmt1) {
                if (pos + 2 > n) return false;
                code = d[pos];
                len = d[pos + 1] + 1u;
                pos += 2;
            } else {
                if (pos + 1 > n) return false;
                code = d[pos] >> 5;
                len = (d[pos] & 31u) + 1u;
                pos += 1;
            }
            if (x + len > w || (f.comp == 3 && x / 32 != (x + len - 1) / 32)) return false;
            if (code == raw) {
                if (pos + len > n) return false;
                pos += len;
            }
            x += len;
        }
    }
    return true;
}

// The body of ResourceManager::GetSprite GOG 0x55c7b0 after the LOD read; it also ports CSprite::AllocateSeq
// GOG 0x47baf0 and CSprite::AddFrame GOG 0x47bb60 (inlined per sequence and frame).
// Inlined here: CSpriteFrame::CSpriteFrame GOG 0x47c2b0 (each frame's fields and the copy of its bytes)
std::unique_ptr<Def> ParseDef(const uint8_t* data, size_t len, const char* name, const PixelFormat& fmt,
                              ResourceCache* cache, const HsvAdjust* hsv) {
    if (len < sizeof(DefFileHeader)) return nullptr;
    DefFileHeader h;
    std::memcpy(&h, data, sizeof(h));
    const int groupsCount = DefGroupsByType(h.type);

    // Pass 1: all group and frame headers with bounds checks (before any cache changes).
    struct FrameRef {
        const char* name;
        uint32_t off;
        DefFrameHeader fh;
    };
    struct GroupHdr {
        uint32_t id, count;
        std::vector<FrameRef> frames;
    };
    std::vector<GroupHdr> hdrs;
    size_t p = sizeof(h);
    for (int32_t g = 0; g < h.groupCount; ++g) {
        if (len - p < 16) return nullptr;
        GroupHdr gh;
        std::memcpy(&gh.id, data + p, 4);
        std::memcpy(&gh.count, data + p + 4, 4);
        p += 16;
        if (gh.count > (len - p) / 17) return nullptr;
        // The original does not check id: a write past the group array (or via NULL for types without groups).
        if (gh.id >= uint32_t(groupsCount)) return nullptr;
        const size_t names = p, offsets = p + 13 * size_t(gh.count);
        p += 17 * size_t(gh.count);
        for (uint32_t j = 0; j < gh.count; ++j) {
            FrameRef fr;
            fr.name = reinterpret_cast<const char*>(data + names + 13 * size_t(j));
            std::memcpy(&fr.off, data + offsets + 4 * size_t(j), 4);
            if (fr.off > len || len - fr.off < sizeof(DefFrameHeader)) return nullptr;
            std::memcpy(&fr.fh, data + fr.off, sizeof(fr.fh));
            // size == 0: the constructor copies w*h bytes from an empty block - none for an empty frame (HD Mod's
            // tp_sel.def), undefined memory otherwise; size > len - a clearly corrupt file.
            if ((fr.fh.size == 0 && uint32_t(fr.fh.w) * uint32_t(fr.fh.h) != 0) || fr.fh.size > len) return nullptr;
            gh.frames.push_back(fr);
        }
        hdrs.push_back(std::move(gh));
    }

    // Pass 2: objects, as in Load.
    auto def = std::make_unique<Def>(name, h.type, h.width, h.height);
    std::map<std::string, DefFrame*, KeyLess> own;  // DEF frames outside the cache, by key
    for (const GroupHdr& gh : hdrs) {
        // Inlined here: CSprite::AllocateSeq GOG 0x47baf0 (CSequence::CSequence GOG 0x47b840 with the frame count) and,
        // per frame, CSprite::AddFrame GOG 0x47bb60:
        // Inlined here: CSequence::AddFrame GOG 0x47b8a0 (frames past the count are dropped).
        DefGroup& grp = def->groups[gh.id];  // AddDefGroup: repeated id - the old group is lost (its frame refs too)
        grp = DefGroup{};
        grp.active = true;
        grp.capacity = gh.count;
        for (const FrameRef& fr : gh.frames) {
            const std::string key = Key12(fr.name);
            auto make = [&]() {
                const size_t avail = len - fr.off - sizeof(fr.fh);
                return std::make_unique<DefFrame>(key.c_str(), int32_t(fr.fh.fullW), int32_t(fr.fh.fullH),
                                                  data + fr.off + sizeof(fr.fh), avail, fr.fh.size, int32_t(fr.fh.comp),
                                                  int32_t(fr.fh.w), int32_t(fr.fh.h), fr.fh.left, fr.fh.top);
            };
            DefFrame* frame = nullptr;
            ResourceItem* found = cache ? cache->Find(key.c_str()) : nullptr;
            if (found) frame = dynamic_cast<DefFrame*>(found);
            if (!frame && cache && !found) {  // cache miss: new frame into the cache
                std::unique_ptr<DefFrame> made = make();
                frame = made.get();
                if (cache->Add(frame)) made.release();
                else def->ownFrames.push_back(std::move(made));
            } else if (!frame) {  // no cache or a foreign resource under the key: the DEF's own frame
                DefFrame*& slot = own[key];
                if (!slot) {
                    def->ownFrames.push_back(make());
                    slot = def->ownFrames.back().get();
                }
                frame = slot;
            }
            frame->AddRef();  // before AddFrameToGroup: even when the group is full
            if (grp.frames.size() < grp.capacity) grp.frames.push_back(frame);
        }
    }
    std::memcpy(def->pal888.data(), h.pal, sizeof(h.pal));
    if (hsv) AdjustHsv888(def->pal888, *hsv);
    def->pal16 = PaletteFromBits(def->pal888, fmt);
    return def;
}

// CSpriteFrame::Draw GOG 0x47c570.
void DefDrawToPcx16(const DefFrame& f, const DefBlit& b, const Palette16& pal, const BlendMasks& m, bool mirror,
                    bool skipRuns) {
    if (f.comp == 2 || f.comp == 0) { DefDraw02(f, b, pal, m, mirror, false); return; }
    if (f.comp == 3) { DefDraw3(f, b, pal, m, mirror, 0); return; }
    Draw(f, b, Layout::Fmt1, mirror, false, &pal, m, 0, [&](const auto& paint, uint8_t* p, bool raw, uint32_t v) {
        if (raw || !skipRuns) paint.Put(p, v);
    });
}

// CSpriteFrame::DrawCreatureImpl GOG 0x47c9e0.
void DefDrawSpecial(const DefFrame& f, const DefBlit& b, const Palette16& pal, const BlendMasks& m, bool mirror,
                    uint16_t color, bool half) {
    if (!half) {
        if (f.comp == 2 || f.comp == 0) { DefDraw02(f, b, pal, m, mirror, false); return; }
        if (f.comp == 3) { DefDraw3(f, b, pal, m, mirror, color); return; }
    }
    Draw(f, b, Layout::Fmt1, mirror, false, &pal, m, color, [&](const auto& paint, uint8_t* p, bool raw, uint32_t v) {
        if (raw) {
            if (half) paint.PutBlended(p, v);
            else paint.Put(p, v);
        } else if (color == 0) {
            if (v == 1 || v == 7) paint.DarkenLight(p);
            else if (v == 4 || v == 6) paint.Darken(p);
        } else {
            if (v == 1) paint.DarkenLight(p);
            else if (v == 4) paint.Darken(p);
            else if (v >= 5 && v <= 7) paint.PutColor(p);
        }
    });
}

// CSpriteFrame::DrawSpellEffect GOG 0x47ef60.
void DefDrawTransparent(const DefFrame& f, const DefBlit& b, const Palette16& pal, const BlendMasks& m, bool mirror,
                        bool transparent) {
    if (!transparent) { DefDrawToPcx16(f, b, pal, m, mirror, true); return; }
    if (f.comp == 2 || f.comp == 0) { DefDraw02(f, b, pal, m, mirror, false); return; }
    if (f.comp == 3) { DefDraw3Half(f, b, pal, m, 0, mirror); return; }
    Draw(f, b, Layout::Fmt1, mirror, false, &pal, m, 0, [&](const auto& paint, uint8_t* p, bool raw, uint32_t v) {
        if (raw) paint.PutBlended(p, v);
    });
}

// CSpriteFrame::DrawTile GOG 0x47dd40.
void DefDraw02(const DefFrame& f, const DefBlit& b, const Palette16& pal, const BlendMasks& m, bool mirror, bool vflip) {
    if (f.comp == 1) {
        DefBlit bug = b;
        // The original's bug: srcW is put in place of srcX (SoD_SP's LoHook 0x47d69f passes srcX); vflip is lost.
        if (!mod::SodSpLoaded()) bug.sx = b.sw;
        DefDrawToPcx16(f, bug, pal, m, mirror, true);
        return;
    }
    if (f.comp == 3) { DefDraw3(f, b, pal, m, mirror, 0); return; }
    Draw(f, b, f.comp == 0 ? Layout::Fmt0 : Layout::Fmt2, mirror, vflip, &pal, m, 0,
         [&](const auto& paint, uint8_t* p, bool raw, uint32_t v) {
        if (raw) paint.Put(p, v);
    });
}

// CSpriteFrame::DrawTileShadow GOG 0x47e820.
void DefShadow2(const DefFrame& f, const DefBlit& b, const BlendMasks& m, bool mirror, bool vflip) {
    if (f.comp == 0) return;
    Draw(f, b, Layout::Fmt2, mirror, vflip, nullptr, m, 0, [&](const auto& paint, uint8_t* p, bool raw, uint32_t v) {
        if (raw) return;
        if (v == 1 || v == 2) paint.DarkenLight(p);
        else if (v == 3 || v == 4) paint.Darken(p);
    });
}

// CSpriteFrame::DrawAdvObjImpl GOG 0x47d0a0.
void DefDraw3(const DefFrame& f, const DefBlit& b, const Palette16& pal, const BlendMasks& m, bool mirror, uint16_t color) {
    if (f.comp == 1) {
        DefBlit bug = b;
        if (!mod::SodSpLoaded()) bug.sx = b.sw;  // the original's bug: srcW in place of srcX (SoD_SP: 0x47ca04)
        DefDrawSpecial(f, bug, pal, m, mirror, color, false);
        return;
    }
    if (f.comp == 2 || f.comp == 0) { DefDraw02(f, b, pal, m, mirror, false); return; }
    Draw(f, b, Layout::Fmt3, mirror, false, &pal, m, color, [&](const auto& paint, uint8_t* p, bool raw, uint32_t v) {
        if (raw) paint.Put(p, v);
        else if (v == 5 && color != 0) paint.PutColor(p);
    });
}

// CSpriteFrame::DrawAdvObjWithFlagAlpha GOG 0x47d4f0.
void DefDraw3Half(const DefFrame& f, const DefBlit& b, const Palette16& pal, const BlendMasks& m, uint16_t color,
                  bool mirror) {
    Draw(f, b, Layout::Fmt3, mirror, false, &pal, m, color, [&](const auto& paint, uint8_t* p, bool raw, uint32_t v) {
        if (raw) paint.PutBlended(p, v);
        else if (v == 5 && color != 0) paint.PutNumberBlended(p, color);
    });
}

// CSpriteFrame::DrawAdvObjShadowImpl GOG 0x47d930.
void DefShadow3(const DefFrame& f, const DefBlit& b, const BlendMasks& m, bool mirror) {
    Draw(f, b, Layout::Fmt3, mirror, false, nullptr, m, 0, [&](const auto& paint, uint8_t* p, bool raw, uint32_t v) {
        if (raw) return;
        if (v == 1) paint.DarkenLight(p);
        else if (v == 4) paint.Darken(p);
    });
}

}  // namespace h3::res
