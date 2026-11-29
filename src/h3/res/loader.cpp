#include "h3/res/loader.h"

#include "h3/res/hsv.h"
#include "h3/res/res_types.h"
#include "h3/res/victor.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace h3::res {
namespace {

// A resource in the cache by key: AddRef is done before the class check (like ref++ in the original before the NULL
// check), but if the class differs the original would return a foreign object - here nullptr without AddRef
// (see loader.h).
template <class T>
bool FindCached(ResourceContext& ctx, const char* name, T*& out) {
    ResourceItem* it = ctx.cache->Find(name);
    out = nullptr;
    if (!it) return false;
    out = dynamic_cast<T*>(it);
    if (out) out->AddRef();
    return true;
}

// ResourceManager::AddToCache GOG 0x5594b0: adding a new resource to the cache and AddRef (ref = 1). The key may be
// taken - then the resource stays outside the cache, as in the original (the map's insert keeps the old node).
template <class T>
T* Publish(ResourceContext& ctx, std::unique_ptr<T> r) {
    if (!r) return nullptr;
    T* raw = r.release();
    ctx.cache->Add(raw);
    raw->AddRef();
    return raw;
}

const HsvAdjust* FisherPrice(const ResourceContext& ctx) {
    static const HsvAdjust kFisherPrice = HsvAdjust::FisherPrice();
    return ctx.fisherPrice ? &kFisherPrice : nullptr;
}

// reportMissingResource (inlined into both reporters): the message text.
std::string MissingText(const char* caller, const char* typeName, const char* name) {
    return std::string("ResourceManager::") + caller + " could not find the \"" + typeName + "\" resource \"" + name +
           "\".";
}

// The default arm of both reporters: an ostringstream with "0x" << std::hex << type.
std::string HexType(int type) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%x", static_cast<unsigned>(type));
    return buf;
}

}  // namespace

// reportMissingTypedResource GOG 0x559510.
std::string MissingTypedResourceText(const char* caller, int type, const char* name) {
    const char* n = nullptr;
    switch (type) {
    case res_type::kNone: n = "null"; break;
    case res_type::kData: n = "data"; break;
    case res_type::kText: n = "text"; break;
    case res_type::kBitmap: n = "bitmap8"; break;
    case res_type::kBitmap24: n = "bitmap24"; break;
    case res_type::kBitmap16: n = "bitmap16"; break;
    case res_type::kBitmap565: n = "bitmap565"; break;
    case res_type::kBitmap555: n = "bitmap555"; break;
    case res_type::kBitmap1555: n = "bitmap1555"; break;
    case res_type::kMidi: n = "midi"; break;
    case res_type::kFont: n = "font"; break;
    case res_type::kPalette: n = "palette"; break;
    }
    return MissingText(caller, n ? n : HexType(type).c_str(), name);
}

// reportMissingSpriteResource GOG 0x5599e0.
std::string MissingSpriteResourceText(const char* caller, int type, const char* name) {
    const char* n = nullptr;
    switch (type) {
    case res_type::kSprite: n = "sprite"; break;
    case res_type::kSpriteDefinition: n = "spritedef"; break;
    case res_type::kCreature: n = "creature"; break;
    case res_type::kAdventureObject: n = "advobj"; break;
    case res_type::kHero: n = "hero"; break;
    case res_type::kTileset: n = "tileset"; break;
    case res_type::kPointer: n = "pointer"; break;
    case res_type::kInterface: n = "interface"; break;
    case res_type::kSpriteFrame: n = "sprite frame"; break;
    case res_type::kCombatHero: n = "combat hero"; break;
    case res_type::kAdventureMask: n = "advmask"; break;
    }
    return MissingText(caller, n ? n : HexType(type).c_str(), name);
}

std::string MissingResourceText(const char* func, int type, const char* name) {
    const char* f = func ? func : "";
    const char* n = name ? name : "";
    if (std::strcmp(f, "GetSprite") == 0) return MissingSpriteResourceText(f, type, n);
    if (std::strcmp(f, "GetSample") == 0) return MissingText(f, "sfx", n);  // loadSample's reportMissingSample
    return MissingTypedResourceText(f, type, n);
}

namespace {

void Missing(ResourceContext& ctx, const char* func, int type, const char* name) {
    if (ctx.onMissing) ctx.onMissing(func, type, name);
}

// Lookup in the mode's list (PointToBitmapResource GOG 0x55cfe0 / PointToSpriteResource GOG 0x55cf50: the first
// archive of the list holding the name) and reading the whole entry (ReadFromBitmapResource GOG 0x55d0d0 and the LOD
// adapter t_lod_file_adapter::read GOG 0x559110 are LODFile::read). false - not in the LOD (or the entry cannot be
// read).
bool ReadFromLods(ResourceContext& ctx, LodList list, const char* name, std::vector<uint8_t>& out) {
    int entry = -1;
    const int lod = ctx.lods->Find(ctx.mode, list, name, &entry);
    return lod >= 0 && ctx.lods->Lod(lod).Read(entry, out);
}

// Like ReadFromLods, but with the message box and a fallback resource under the same function name/type.
bool ReadWithFallback(ResourceContext& ctx, const char* name, const char* fallback, const char* func, int type,
                      std::vector<uint8_t>& out) {
    if (ReadFromLods(ctx, LodList::Bitmaps, name, out)) return true;
    Missing(ctx, func, type, name);
    if (fallback && ReadFromLods(ctx, LodList::Bitmaps, fallback, out)) return true;
    if (fallback) Missing(ctx, func, type, fallback);
    return false;
}

// ENG/GOG: the whole file prefix + name from disk (fopen "rb", fseek/ftell, then t_stdio_file_adapter::read
// GOG 0x5590f0 = fread). false - no file or the branch is disabled.
bool ReadFromDisk(const ResourceContext& ctx, const char* name, std::vector<uint8_t>& out) {
    if (ctx.diskPrefix.empty()) return false;
    std::FILE* f = std::fopen((ctx.diskPrefix + name).c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out.assign(size > 0 ? size_t(size) : 0, 0);
    if (!out.empty()) out.resize(std::fread(out.data(), 1, out.size(), f));
    std::fclose(f);
    return true;
}

bool DiskFileExists(const ResourceContext& ctx, const char* name) {
    if (ctx.diskPrefix.empty()) return false;
    std::FILE* f = std::fopen((ctx.diskPrefix + name).c_str(), "rb");
    if (f) std::fclose(f);
    return f != nullptr;
}

// .pal palette: 0x18-byte header (RIFF "PAL "), then 256 x {R, G, B, flags}; bytes 0..2 are taken (0x5233a0).
Palette888 PaletteFromPal(const std::vector<uint8_t>& d) {
    Palette888 p{};
    uint8_t quads[0x400] = {};
    if (d.size() > 0x18) std::memcpy(quads, d.data() + 0x18, d.size() - 0x18 < sizeof(quads) ? d.size() - 0x18 : sizeof(quads));
    for (int i = 0; i < 256; ++i) {
        p[i * 3 + 0] = quads[i * 4 + 0];
        p[i * 3 + 1] = quads[i * 4 + 1];
        p[i * 3 + 2] = quads[i * 4 + 2];
    }
    return p;
}

// Reading a palette: disk (ENG) -> LOD -> message box and default.pal.
bool ReadPalette(ResourceContext& ctx, const char* name, Palette888& out) {
    std::vector<uint8_t> d;
    if (!ReadFromDisk(ctx, name, d) && !ReadWithFallback(ctx, name, "default.pal", "GetPalette", res_type::kPalette, d)) return false;
    out = PaletteFromPal(d);
    return true;
}

}  // namespace

// ResourceManager::GetSprite GOG 0x55c7b0: the cache, then the mode's sprite archives (PointToSpriteResource
// GOG 0x55cf50); a miss reports through reportMissingSpriteResource GOG 0x5599e0 and looks the same name up again.
Def* LoadDef(ResourceContext& ctx, const char* name) {
    Def* d;
    if (FindCached(ctx, name, d)) return d;
    std::vector<uint8_t> buf;
    if (!ReadFromLods(ctx, LodList::Sprites, name, buf)) {
        Missing(ctx, "GetSprite", res_type::kSprite, name);
        if (!ReadFromLods(ctx, LodList::Sprites, name, buf)) {  // repeated lookup of the same name
            Missing(ctx, "GetSprite", res_type::kSprite, name);
            return nullptr;
        }
    }
    return Publish(ctx, ParseDef(buf.data(), buf.size(), name, ctx.format, ctx.cache, FisherPrice(ctx)));
}

// ResourceManager::GetBitmap816 GOG 0x55a800.
Pcx8Resource* LoadPcx8(ResourceContext& ctx, const char* name) {
    Pcx8Resource* r;
    if (FindCached(ctx, name, r)) return r;
    if (DiskFileExists(ctx, name)) {
        // The file in the data directory: Bitmap816::Bitmap816(name, path, bits, shifts) GOG 0x44f8d0, a ZSoft PCX
        // through Victor (no Fisher-Price adjustment on this branch); cached even when the import failed (0 x 0).
        std::vector<uint8_t> file;
        ReadFromDisk(ctx, name, file);
        std::optional<victor::DiskPcx8> p = victor::ImportPcx8(file, ctx.diskPrefix, name, ctx.format);
        if (!p) return nullptr;  // not reproduced (h3/res/victor.h)
        auto res = std::make_unique<Pcx8Resource>(name);
        res->pcx = std::move(p->pcx);
        res->pal888Undefined = p->pal888Undefined;
        return Publish(ctx, std::move(res));
    }
    std::vector<uint8_t> d;
    if (!ReadWithFallback(ctx, name, "default.pcx", "GetBitmap816", res_type::kBitmap, d)) return nullptr;
    auto res = std::make_unique<Pcx8Resource>(name);
    if (!ParsePcx8(d.data(), d.size(), name, ctx.format, res->pcx, FisherPrice(ctx))) return nullptr;
    return Publish(ctx, std::move(res));
}

// ResourceManager::loadBitmap16 GOG 0x55ac40 (no cache): the 24-bit picture (a disk file first, then the LODs with
// the dfault24.pcx fallback), the Fisher-Price adjustment, drawn into a new Bitmap16Bit (Bitmap24Bit::Draw(…,
// Bitmap16Bit*) GOG 0x44efd0 = DrawPcx24To16 over its buffer).
std::unique_ptr<Pcx16Resource> LoadBitmap16(ResourceContext& ctx, const char* name) {
    Pcx24 p24;
    if (DiskFileExists(ctx, name)) {
        // The file in the data directory: Bitmap24Bit::Bitmap24Bit(name, path) GOG 0x44ee00, a ZSoft PCX through
        // Victor (the Fisher-Price adjustment applies here too).
        std::vector<uint8_t> file;
        ReadFromDisk(ctx, name, file);
        std::optional<Pcx24> p = victor::ImportPcx24(file, ctx.diskPrefix, name);
        if (!p) return nullptr;  // not reproduced (h3/res/victor.h)
        p24 = std::move(*p);
    } else {
        std::vector<uint8_t> d;
        if (!ReadWithFallback(ctx, name, "dfault24.pcx", "GetBitmap16", res_type::kBitmap16, d)) return nullptr;
        if (!ParsePcx24(d.data(), d.size(), name, p24)) return nullptr;
    }
    if (ctx.fisherPrice) AdjustHsvPcx24(p24, 0, 0, p24.width, p24.height, HsvAdjust::FisherPrice());  // Bitmap24Bit::AdjustHSV
    auto res = std::make_unique<Pcx16Resource>(name);
    res->width = p24.width;
    res->height = p24.height;
    res->scanline = 2 * p24.width;
    res->bufSize = uint32_t(p24.width) * uint32_t(p24.height) * 2u;
    if (p24.width > 0 && p24.height > 0) {
        res->pixels.assign(size_t(p24.width) * size_t(p24.height), 0);
        DrawPcx24To16(p24, 0, 0, p24.width, p24.height, res->pixels.data(), 0, 0, res->width, res->height, res->scanline,
                      ctx.format);
    }
    return res;
}

// ResourceManager::GetBitmap16 GOG 0x55afd0: the cache, else loadBitmap16 and AddToCache.
Pcx16Resource* LoadPcx16(ResourceContext& ctx, const char* name) {
    Pcx16Resource* r;
    if (FindCached(ctx, name, r)) return r;
    return Publish(ctx, LoadBitmap16(ctx, name));
}

// ResourceManager::loadPalette GOG 0x55b060 (no cache): the .pal (disk, LOD, default.pal), the Fisher-Price
// adjustment, TPalette16::TPalette16(name, p24, bits, shifts) GOG 0x522770.
std::unique_ptr<Palette565Resource> LoadPaletteResource(ResourceContext& ctx, const char* name) {
    Palette888 p888;
    if (!ReadPalette(ctx, name, p888)) return nullptr;
    if (ctx.fisherPrice) AdjustHsv888(p888, HsvAdjust::FisherPrice());
    auto res = std::make_unique<Palette565Resource>(name);
    res->colors = PaletteFromBits(p888, ctx.format);
    return res;
}

// ResourceManager::GetPalette GOG 0x55b3e0: the cache, else loadPalette and AddToCache.
Palette565Resource* LoadPalette565(ResourceContext& ctx, const char* name) {
    Palette565Resource* r;
    if (FindCached(ctx, name, r)) return r;
    return Publish(ctx, LoadPaletteResource(ctx, name));
}

// ResourceManager::GetPalette24 GOG 0x55b470 (no cache).
bool LoadPalette888(ResourceContext& ctx, const char* name, Palette888& out) {
    if (!ReadPalette(ctx, name, out)) return false;
    if (ctx.fisherPrice) AdjustHsv888(out, HsvAdjust::FisherPrice());
    return true;
}

// ResourceManager::GetSpreadsheet GOG 0x55c0a0 over loadSpreadsheet GOG 0x55be60.
TextTableResource* LoadTextTable(ResourceContext& ctx, const char* name) {
    TextTableResource* r;
    if (FindCached(ctx, name, r)) return r;
    std::vector<uint8_t> d;
    if (!ReadFromDisk(ctx, name, d) && !ReadFromLods(ctx, LodList::Bitmaps, name, d)) {
        Missing(ctx, "GetSpreadsheet", res_type::kText, name);
        return nullptr;
    }
    auto res = std::make_unique<TextTableResource>(name);
    res->table.Parse(d.data(), d.size());
    return Publish(ctx, std::move(res));
}

// ResourceManager::loadText GOG 0x55bb90 (no cache).
std::unique_ptr<TextFileResource> LoadTextFile(ResourceContext& ctx, const char* name) {
    std::vector<uint8_t> d;
    if (!ReadFromDisk(ctx, name, d) && !ReadFromLods(ctx, LodList::Bitmaps, name, d)) {
        Missing(ctx, "GetText", res_type::kText, name);
        return nullptr;
    }
    auto res = std::make_unique<TextFileResource>(name);
    res->text.Parse(d.data(), d.size());
    return res;
}

// ResourceManager::GetText GOG 0x55bdd0.
TextFileResource* LoadTextFileCached(ResourceContext& ctx, const char* name) {
    TextFileResource* r;
    if (FindCached(ctx, name, r)) return r;
    return Publish(ctx, LoadTextFile(ctx, name));
}

// ResourceManager::GetSample GOG 0x55c720 over loadSample GOG 0x55c3c0.
SampleResource* LoadSample(ResourceContext& ctx, const char* name) {
    SampleResource* r;
    if (FindCached(ctx, name, r)) return r;
    std::vector<uint8_t> d;
    if (!ReadFromDisk(ctx, name, d)) {
        const bool found = ctx.sounds && ctx.sounds->Find(ctx.mode, name, d);
        if (!found) {
            Missing(ctx, "GetSample", res_type::kSfx, name);
            if (!ctx.sounds || !ctx.sounds->Find(ctx.mode, "default.wav", d)) {
                Missing(ctx, "GetSample", res_type::kSfx, "default.wav");
                return nullptr;
            }
        }
    }
    auto res = std::make_unique<SampleResource>(name);
    res->data = std::move(d);
    return Publish(ctx, std::move(res));
}

// ResourceManager::GetFont GOG 0x55bb00 over loadFont GOG 0x55b8d0 and loadFontData GOG 0x55b750.
Font* LoadFont(ResourceContext& ctx, const char* name) {
    Font* f;
    if (FindCached(ctx, name, f)) return f;
    std::vector<uint8_t> d;
    if (!ReadFromDisk(ctx, name, d) && !ReadFromLods(ctx, LodList::Bitmaps, name, d)) {
        Missing(ctx, "GetFont", res_type::kFont, name);
        std::vector<uint8_t> fallback;
        // The default.fnt fallback is broken: if it is found, the original reads the entry by the requested name and
        // crashes.
        if (ReadFromLods(ctx, LodList::Bitmaps, "default.fnt", fallback)) return nullptr;
        Missing(ctx, "GetFont", res_type::kFont, "default.fnt");
        return nullptr;
    }
    std::unique_ptr<Font> font = Font::Parse(name, d.data(), d.size());
    if (!font) return nullptr;
    if (Palette565Resource* pal = LoadPalette565(ctx, "game.pal")) {
        font->palette = pal->colors;
        ctx.cache->Release(pal);
    }
    return Publish(ctx, std::move(font));
}

namespace {

// The common walk of RemapGraphics and SaturateGraphics over the cache in key order, by resource type.
bool RecolourCache(ResourceContext& ctx, bool saturate) {
    for (ResourceItem* it : ctx.cache->MutableItems()) {
        switch (it->Type()) {
        case res_type::kBitmap16:  // loaded again, drawn over the cached one
            if (auto* dst = dynamic_cast<Pcx16Resource*>(it)) {
                const std::unique_ptr<Pcx16Resource> src = LoadBitmap16(ctx, it->Name());
                if (!src) break;
                // Bitmap16Bit::Draw GOG 0x44e2b0 (0, 0, its size) onto the cached bitmap at (0, 0): clipped by it.
                const int w = std::min(src->width, dst->width), h = std::min(src->height, dst->height);
                for (int y = 0; y < h; ++y)
                    if (w > 0)
                        std::memcpy(dst->pixels.data() + size_t(y) * size_t(dst->width),
                                    src->pixels.data() + size_t(y) * size_t(src->width), size_t(w) * 2);
            }
            break;
        case res_type::kCreature: case res_type::kAdventureObject: case res_type::kHero: case res_type::kTileset:
        case res_type::kPointer: case res_type::kInterface: case res_type::kCombatHero:  // the sprite types but 0x40
            if (auto* d = dynamic_cast<Def*>(it)) {
                if (saturate) AdjustHsv888(d->pal888, HsvAdjust::FisherPrice());  // TPalette24::AdjustHSV
                d->pal16 = PaletteFromMasks(d->pal888, ctx.format);  // CSprite::ResetPalette GOG 0x47bc00
            }
            break;
        case res_type::kBitmap:
            if (auto* b = dynamic_cast<Pcx8Resource*>(it)) {
                if (b->pal888Undefined) return false;  // a disk bitmap: its 888 palette was never set
                if (saturate) AdjustHsv888(b->pcx.pal888, HsvAdjust::FisherPrice());
                b->pcx.pal16 = PaletteFromMasks(b->pcx.pal888, ctx.format);  // Bitmap816::ResetPalette GOG 0x44fe80
            }
            break;
        case res_type::kFont:  // game.pal loaded again (font::SetPalette: a copy)
            if (auto* f = dynamic_cast<Font*>(it))
                if (const std::unique_ptr<Palette565Resource> p = LoadPaletteResource(ctx, "game.pal")) f->SetPalette(p->colors);
            break;
        case res_type::kPalette:  // loaded again, its colours copied
            if (auto* d = dynamic_cast<Palette565Resource*>(it))
                if (const std::unique_ptr<Palette565Resource> p = LoadPaletteResource(ctx, it->Name())) d->colors = p->colors;
            break;
        default:
            break;
        }
    }
    return true;
}

}  // namespace

// ResourceManager::GetBitmapResourceSize GOG 0x55d070: the entry's size in the first archive of the mode's bitmap
// list that has it.
int64_t GetBitmapResourceSize(const ResourceContext& ctx, const char* name) {
    int entry = -1;
    const int lod = ctx.lods->Find(ctx.mode, LodList::Bitmaps, name, &entry);  // LODFile::getItemIndex per archive
    if (lod < 0) return -1;
    return ctx.lods->Lod(lod).Entries()[size_t(entry)].size;
}

bool ReadBitmapResource(const ResourceContext& ctx, const char* name, std::vector<uint8_t>& out) {
    int entry = -1;
    const int lod = ctx.lods->Find(ctx.mode, LodList::Bitmaps, name, &entry);  // PointToBitmapResource GOG 0x55cfe0
    if (lod < 0 || GetBitmapResourceSize(ctx, name) < 0) return false;
    // ReadFromBitmapResource GOG 0x55d0d0: LODFile::read of GetBitmapResourceSize bytes (the whole entry).
    return ctx.lods->Lod(lod).Read(entry, out);
}

// ResourceManager::RemapGraphics GOG 0x559e30.
bool RemapGraphics(ResourceContext& ctx) { return RecolourCache(ctx, false); }

// ResourceManager::SaturateGraphics GOG 0x55a020.
bool SaturateGraphics(ResourceContext& ctx) { return RecolourCache(ctx, true); }

}  // namespace h3::res
