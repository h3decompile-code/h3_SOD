#include "h3/res/loader.h"

#include "h3/core/text.h"
#include "h3/mod/options.h"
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

// ResourceContext::spare's file for a name found nowhere else.
const std::string* SpareFile(const ResourceContext& ctx, const std::string& name) {
    const mod::Options::Hd& hd = mod::Current().hd;
    return ctx.spare && hd.loaded && !hd.commonFiles ? ctx.spare->Find(name.c_str()) : nullptr;
}

// Lookup in the mode's list (PointToBitmapResource GOG 0x55cfe0 / PointToSpriteResource GOG 0x55cf50: the first
// archive of the list holding the name) and reading the whole entry (ReadFromBitmapResource GOG 0x55d0d0 and the LOD
// adapter t_lod_file_adapter::read GOG 0x559110 are LODFile::read). false - not in the LOD (or the entry cannot be
// read).
bool ReadFromLods(ResourceContext& ctx, LodList list, const char* name, std::vector<uint8_t>& out) {
    int entry = -1;
    // Inlined here: LODFile::pointAt GOG 0x4faa70 (the lookup: Find's FindIndex; the seek: Read's ReadRaw)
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
bool ReadWholeFile(const char* path, std::vector<uint8_t>& out) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out.assign(size > 0 ? size_t(size) : 0, 0);
    if (!out.empty()) out.resize(std::fread(out.data(), 1, out.size(), f));
    std::fclose(f);
    return true;
}

bool ReadFromDisk(const ResourceContext& ctx, const char* name, std::vector<uint8_t>& out) {
    return !ctx.diskPrefix.empty() && ReadWholeFile((ctx.diskPrefix + name).c_str(), out);
}

// The pictures' probe for a disk file is an fopen too: HD answers it for every name of its index.
bool DiskFileExists(const ResourceContext& ctx, const char* name) {
    if (ctx.diskPrefix.empty()) return false;
    const std::string* loose = LooseFilesOf(ctx).Find(name);
    std::FILE* f = std::fopen((loose ? *loose : ctx.diskPrefix + name).c_str(), "rb");
    if (f) std::fclose(f);
    return f != nullptr;
}

// The file the pictures' importer reads. pcxinfo opens it by itself (kernel32 OpenFile, which HD does not hook), so a
// picture that only HD's folders hold passes the probe above and is then not found: pcxinfo reports an error, as it
// does for a header it refuses - these zeros - and the bitmap stays 0 x 0.
constexpr size_t kPcxHeaderSize = 128;
std::vector<uint8_t> ImporterFile(const ResourceContext& ctx, const char* name) {
    std::vector<uint8_t> file;
    if (!ReadFromDisk(ctx, name, file)) file.assign(kPcxHeaderSize, 0);
    return file;
}

// The disk branch of the palette, text, sample and font loaders: HD's fopen HiHook 0x619691 (HD_SOD 0x01014420) opens
// the overlay's file for every name it holds (and does not go back to the game's folder when that fails). Not here: the
// pictures' disk branch (ImporterFile) and HD.File.RMG, the random map template picked in HD.TE's scenario window:
// the generator's host reads that one (menu::LobbyHost::ReadRmgTable).
bool ReadLooseFile(const ResourceContext& ctx, const char* name, std::vector<uint8_t>& out) {
    const std::string* path = ctx.diskPrefix.empty() ? nullptr : LooseFilesOf(ctx).Find(name);
    if (!path) return ReadFromDisk(ctx, name, out);
    if (!ReadWholeFile(path->c_str(), out)) return false;
    mod::NoteChange("HD.SoD: a loose file");
    return true;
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
    if (!ReadLooseFile(ctx, name, d) && !ReadWithFallback(ctx, name, "default.pal", "GetPalette", res_type::kPalette, d)) return false;
    out = PaletteFromPal(d);
    return true;
}

constexpr char kDefaultDef[] = "default.def";

// HD's LoHook in GetSprite 0x55ca26 (HD_SOD 0x01015270), after the cache and before the archives: the overlay's file
// for the name ("" and ".def": default.def's). The DEF keeps the requested name. false: the archives are asked.
bool ReadOverlayDef(const ResourceContext& ctx, const char* name, std::vector<uint8_t>& out) {
    const std::string* path = LooseFilesOf(ctx).Find(!*name || StrCmpI(name, ".def") == 0 ? kDefaultDef : name);
    if (!path || !ReadWholeFile(path->c_str(), out)) return false;
    mod::NoteChange("HD.SoD: a loose DEF");
    return true;
}

// ResourceManager::GetSprite GOG 0x55c7b0: the cache, then the mode's sprite archives (PointToSpriteResource
// GOG 0x55cf50); a miss reports through reportMissingSpriteResource GOG 0x5599e0 and looks the same name up again.
// `report` false: HD's HiHooks on the two report calls (0x55caa4, 0x55cb23) that do nothing.
Def* GetSprite(ResourceContext& ctx, const char* name, bool report) {
    Def* d;
    if (FindCached(ctx, name, d)) return d;
    std::vector<uint8_t> buf;
    const auto spare = [&] {
        const std::string* path = name ? SpareFile(ctx, name) : nullptr;
        return path && ReadWholeFile(path->c_str(), buf);
    };
    if (!ReadOverlayDef(ctx, name, buf) && !ReadFromLods(ctx, LodList::Sprites, name, buf) && !spare()) {
        if (report) Missing(ctx, "GetSprite", res_type::kSprite, name);
        if (!ReadFromLods(ctx, LodList::Sprites, name, buf)) {  // repeated lookup of the same name
            if (report) Missing(ctx, "GetSprite", res_type::kSprite, name);
            return nullptr;
        }
    }
    return Publish(ctx, ParseDef(buf.data(), buf.size(), name, ctx.format, ctx.cache, FisherPrice(ctx)));
}

// HD.Misc.Misc's frame fixes on a freshly loaded DEF (HD_SOD 0x010147d0): two frames of the first group change places
// when the first of them is the one the original archives have there by mistake. HD does not check the frame count (a
// shorter DEF of these names: undefined memory; here left alone).
void FixDefFrames(Def& d) {
    static const struct {
        const char* def;
        size_t at;          // the wrong frame's place
        const char* frame;  // its name
        size_t with;        // the place it belongs to
    } kFixes[] = {{"spells.def", 3, "Sp04VwEr.pcx", 5},
                  {"CPRSMALL.def", 62, "CPrS060N.pcx", 63},
                  {"FlagPort.def", 19, "Flag088S.pcx", 39},
                  {"FlagPort.def", 14, "Flag050I.pcx", 40}};
    for (const auto& fix : kFixes) {
        if (StrCmpI(d.Name(), fix.def) != 0 || d.groups.empty()) continue;
        std::vector<DefFrame*>& frames = d.groups[0].frames;
        if (frames.size() <= std::max(fix.at, fix.with) || StrCmpI(frames[fix.at]->Name(), fix.frame) != 0) continue;
        std::swap(frames[fix.at], frames[fix.with]);
        mod::NoteChange("HD.Misc.Misc: DEF frames swapped");
    }
}

}  // namespace

LooseFiles LooseFilesOf(const ResourceContext& ctx) {
    const mod::Options::Hd& hd = mod::Current().hd;
    return {ctx.packs, hd.commonFiles ? ctx.russianFonts : nullptr, hd.cosmetic ? ctx.cosmetic : nullptr,
            hd.commonFiles ? ctx.overlay : nullptr};
}

// GetSprite, and with Options::Hd::defFallback HD's HiHook over it (0x55c9c0 -> HD_SOD 0x010147d0): a missing DEF is
// default.def. HD keeps the first default.def it got in a static and only counts it up later: the same object while it
// is cached (once released to 0 HD's pointer is dangling; here it is loaded again). Without any default.def HD calls
// itself without end; here nullptr.
Def* LoadDef(ResourceContext& ctx, const char* name) {
    if (!mod::Current().hd.defFallback) return GetSprite(ctx, name, true);
    if (!name) name = kDefaultDef;  // HD: IsBadReadPtr(name, 12)
    Def* d = GetSprite(ctx, name, false);
    if (!d) {
        if (StrCmpI(name, kDefaultDef) == 0) return nullptr;
        mod::NoteChange("HD.Misc.Misc: a missing DEF");
        if (ctx.onDefaultDef) ctx.onDefaultDef(name);
        return LoadDef(ctx, kDefaultDef);
    }
    if (d->Refs() == 1) FixDefFrames(*d);
    return d;
}

// Ours (no such function in the original): LoadPcx8's lookups without the load and without a message.
bool HasPcx8(const ResourceContext& ctx, const char* name) {
    if (ctx.cache->Find(name)) return true;
    if (const std::string* path = LooseFilesOf(ctx).Find(OverlayPictureName(name).c_str()); path && LoadBmp8(*path, name)) return true;
    if (DiskFileExists(ctx, name) || ctx.lods->Find(ctx.mode, LodList::Bitmaps, name) >= 0) return true;
    const std::string* spare = SpareFile(ctx, OverlayPictureName(name));
    return spare && LoadBmp8(*spare, name);
}

// ResourceManager::GetBitmap816 GOG 0x55a800.
// HD's HiHook over it (HD_SOD 0x01014510): the cache asked with the whole name (one past 12 characters never matches
// its 12-character key, so each call makes a new picture outside the cache), then the overlay's .bmp, else the original.
Pcx8Resource* LoadPcx8(ResourceContext& ctx, const char* name) {
    Pcx8Resource* r;
    if (const LooseFiles files = LooseFilesOf(ctx)) {
        if (!name) return nullptr;
        if (std::strlen(name) <= 12 && FindCached(ctx, name, r)) return r;
        if (const std::string* path = files.Find(OverlayPictureName(name).c_str()))
            if (std::unique_ptr<Pcx8Resource> p = LoadBmp8(*path, name)) {
                mod::NoteChange("HD.SoD: a loose picture");
                return Publish(ctx, std::move(p));
            }
    }
    if (FindCached(ctx, name, r)) return r;
    if (DiskFileExists(ctx, name)) {
        // The file in the data directory: Bitmap816::Bitmap816(name, path, bits, shifts) GOG 0x44f8d0, a ZSoft PCX
        // through Victor (no Fisher-Price adjustment on this branch); cached even when the import failed (0 x 0).
        const std::vector<uint8_t> file = ImporterFile(ctx, name);
        std::optional<victor::DiskPcx8> p = victor::ImportPcx8(file, ctx.diskPrefix, name, ctx.format);
        if (!p) return nullptr;  // not reproduced (h3/res/victor.h)
        auto res = std::make_unique<Pcx8Resource>(name);
        res->pcx = std::move(p->pcx);
        res->pal888Undefined = p->pal888Undefined;
        return Publish(ctx, std::move(res));
    }
    if (ctx.lods->Find(ctx.mode, LodList::Bitmaps, name) < 0)
        if (const std::string* spare = SpareFile(ctx, OverlayPictureName(name)))
            if (std::unique_ptr<Pcx8Resource> p = LoadBmp8(*spare, name)) return Publish(ctx, std::move(p));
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
        const std::vector<uint8_t> file = ImporterFile(ctx, name);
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
        res->deep.assign(res->pixels.size(), 0);
        DrawPcx24(p24, 0, 0, p24.width, p24.height,
                  {reinterpret_cast<uint8_t*>(res->deep.data()), res->width, res->height, res->width * int(sizeof(uint32_t)), true}, 0, 0, ctx.format);
    }
    return res;
}

// ResourceManager::GetBitmap16 GOG 0x55afd0: the cache, else loadBitmap16 and AddToCache.
Pcx16Resource* LoadPcx16(ResourceContext& ctx, const char* name) {
    Pcx16Resource* r;
    if (FindCached(ctx, name, r)) return r;
    // HD's HiHook on the loadBitmap16 call 0x55b22a (HD_SOD 0x010146d0): the overlay's 24-bit .bmp, else the original.
    if (const std::string* path = LooseFilesOf(ctx).Find(OverlayPictureName(name).c_str()))
        if (std::unique_ptr<Pcx16Resource> p = LoadBmp16(*path, name)) {
            mod::NoteChange("HD.SoD: a loose picture");
            return Publish(ctx, std::move(p));
        }
    if (!DiskFileExists(ctx, name) && ctx.lods->Find(ctx.mode, LodList::Bitmaps, name) < 0)
        if (const std::string* spare = SpareFile(ctx, OverlayPictureName(name)))
            if (std::unique_ptr<Pcx16Resource> p = LoadBmp16(*spare, name)) return Publish(ctx, std::move(p));
    return Publish(ctx, LoadBitmap16(ctx, name));
}

// ResourceManager::loadPalette GOG 0x55b060 (no cache): the .pal (disk, LOD, default.pal), the Fisher-Price
// adjustment, TPalette16::TPalette16(name, p24, bits, shifts) GOG 0x522770.
std::unique_ptr<Palette565Resource> LoadPaletteResource(ResourceContext& ctx, const char* name) {
    // Inlined here: LODFile::pointAt GOG 0x4faa70 - through ReadPalette's ReadFromLods (LodArchive::Read's
    // ReadRaw), a chain the audit does not walk.
    Palette888 p888;
    if (!ReadPalette(ctx, name, p888)) return nullptr;
    if (ctx.fisherPrice) AdjustHsv888(p888, HsvAdjust::FisherPrice());
    auto res = std::make_unique<Palette565Resource>(name);
    res->colors = PaletteFromBits(p888, ctx.format);
    return res;
}

namespace {
// HD+'s HiHook on GetPalette (0x55b5f0, HD_SOD 0x0104f890): the twelve colours of the names and of some texts in
// game.pal. The 16-bit values are for 5-6-5 pixels whatever the screen's format is, as HD writes them.
struct TextColour {
    uint16_t pixel;
    uint32_t rgb;
};
constexpr size_t kFirstTextColour = 0xf2;
constexpr TextColour kHdPlusTextColours[] = {
    {0xff9b, 0xf9f2da}, {0x870e, 0x84e270}, {0x870e, 0x84e270}, {0xf2eb, 0xf15c58}, {0xa65e, 0xa0c8f0}, {0x870e, 0x84e270},
    {0xff9b, 0xf9f2da}, {0xa514, 0xa0a0a4}, {0xff9b, 0xf9f2da}, {0xf471, 0xf58c89}, {0xff9b, 0xf9f2da}, {0xf2eb, 0xf15c58}};
constexpr const char* kGamePalette = "game.pal";
void SetHdPlusTextColours(Palette16& to) {
    for (size_t i = 0; i < std::size(kHdPlusTextColours); ++i) {
        to[kFirstTextColour + i] = kHdPlusTextColours[i].pixel;
        to.deep[kFirstTextColour + i] = kHdPlusTextColours[i].rgb;
    }
}
}  // namespace

// ResourceManager::GetPalette GOG 0x55b3e0: the cache, else loadPalette and AddToCache.
Palette565Resource* LoadPalette565(ResourceContext& ctx, const char* name) {
    Palette565Resource* r;
    if (!FindCached(ctx, name, r)) r = Publish(ctx, LoadPaletteResource(ctx, name));
    if (r && mod::Current().hd.plus && _stricmp(name, kGamePalette) == 0) SetHdPlusTextColours(r->colors);
    return r;
}

void RefreshTextColours(ResourceContext& ctx) {
    std::unique_ptr<Palette565Resource> game = LoadPaletteResource(ctx, kGamePalette);
    if (!game) return;
    if (mod::Current().hd.plus) SetHdPlusTextColours(game->colors);
    const auto take = [&](Palette16& to) {
        for (size_t i = kFirstTextColour; i < kFirstTextColour + std::size(kHdPlusTextColours); ++i) {
            to[i] = game->colors[i];
            to.deep[i] = game->colors.deep[i];
        }
    };
    for (ResourceItem* it : ctx.cache->MutableItems()) {
        if (auto* font = dynamic_cast<Font*>(it)) take(font->palette);
        auto* palette = dynamic_cast<Palette565Resource*>(it);
        if (palette && _stricmp(palette->Name(), kGamePalette) == 0) take(palette->colors);
    }
}

// ResourceManager::GetPalette24 GOG 0x55b470 (no cache).
bool LoadPalette888(ResourceContext& ctx, const char* name, Palette888& out) {
    // Inlined here: LODFile::pointAt GOG 0x4faa70 - through ReadPalette's ReadFromLods (LodArchive::Read's
    // ReadRaw), a chain the audit does not walk.
    if (!ReadPalette(ctx, name, out)) return false;
    if (ctx.fisherPrice) AdjustHsv888(out, HsvAdjust::FisherPrice());
    return true;
}

namespace {

// --- HD.Fix.Crit.TextFilesBugs: HD's HiHooks on GetSpreadsheet 0x55c2b0 (HD_SOD 0x010353b0) and GetText 0x55bfe0
// (0x010349f0), on a file just loaded (one reference) ---

// Its cell accessors: past the table there is no cell; as an index -1 stands for cell 0.
int TableColumns(const TextTable& t) { return t.Rows() ? int(t.Columns(0)) : 0; }

// crtraits.txt of a newer edition with a third plural column: that column ("Plural2") goes to the end of the row.
void FixCreatureColumns(TextTable& t) {
    constexpr int kOwnColumns = 25;
    constexpr char kThirdPlural[] = "Plural2";
    const int columns = TableColumns(t);
    if (columns <= kOwnColumns) return;
    int third = 0;
    while (third < columns && !(t.HasCell(1, size_t(third)) &&
                                StrCmpI(std::string(t.Cell(1, size_t(third))).substr(0, std::strlen(kThirdPlural)).c_str(),
                                        kThirdPlural) == 0))
        ++third;
    if (third == columns) return;
    for (size_t row = 0; row < t.Rows(); ++row)
        for (int col = third - 1; col < columns - third; ++col)
            if (t.HasCell(row, size_t(col + 1))) t.SwapCells(row, size_t(std::max(col, 0)), size_t(col + 1));
    mod::NoteChange("HD.Fix.Crit.TextFilesBugs: crtraits.txt");
}

// hctraits.txt: a decimal comma in the aggression column becomes a point (the first one of the cell).
void FixDecimalCommas(TextTable& t) {
    constexpr size_t kFirstRow = 2, kColumn = 1;
    for (size_t row = kFirstRow; row < t.Rows(); ++row)
        if (t.HasCell(row, kColumn))
            if (char* comma = std::strchr(t.MutableCell(row, kColumn), ',')) {
                *comma = '.';
                mod::NoteChange("HD.Fix.Crit.TextFilesBugs: hctraits.txt");
            }
}

// The places of a line's %s and of its %d in their common order: "%d of %s %s" -> {1, 2} and {0}.
struct Placeholders {
    std::vector<int> strings, numbers;
    explicit Placeholders(const char* line) {
        int n = 0;
        for (; *line; ++line) {
            if (line[0] != '%') continue;
            if (line[1] == 's') strings.push_back(n++);
            if (line[1] == 'd') numbers.push_back(n++);
        }
    }
    bool operator==(const Placeholders& o) const { return strings == o.strings && numbers == o.numbers; }
};

}  // namespace

// ResourceManager::GetSpreadsheet GOG 0x55c0a0 over loadSpreadsheet GOG 0x55be60.
TextTableResource* LoadTextTable(ResourceContext& ctx, const char* name) {
    TextTableResource* r;
    if (FindCached(ctx, name, r)) return r;
    std::vector<uint8_t> d;
    if (!ReadLooseFile(ctx, name, d) && !ReadFromLods(ctx, LodList::Bitmaps, name, d)) {
        Missing(ctx, "GetSpreadsheet", res_type::kText, name);
        return nullptr;
    }
    auto res = std::make_unique<TextTableResource>(name);
    res->table.Parse(d.data(), d.size());
    if (mod::Current().hd.textFilesBugs) {
        if (StrCmpI(name, "crtraits.txt") == 0) FixCreatureColumns(res->table);
        if (StrCmpI(name, "hctraits.txt") == 0) FixDecimalCommas(res->table);
    }
    return Publish(ctx, std::move(res));
}

// ResourceManager::loadText GOG 0x55bb90 (no cache).
std::unique_ptr<TextFileResource> LoadTextFile(ResourceContext& ctx, const char* name) {
    // Inlined here: LODFile::getItemIndex GOG 0x4fa610 and LODFile::pointAt GOG 0x4faa70 - through
    // ReadFromLods (LodSet::Find's FindIndex, LodArchive::Read's ReadRaw), a chain the audit does not walk.
    std::vector<uint8_t> d;
    if (!ReadLooseFile(ctx, name, d) && !ReadFromLods(ctx, LodList::Bitmaps, name, d)) {
        Missing(ctx, "GetText", res_type::kText, name);
        return nullptr;
    }
    auto res = std::make_unique<TextFileResource>(name);
    res->text.Parse(d.data(), d.size());
    return res;
}

namespace {

// genrltxt.txt: a line whose %s and %d differ from the same line of HD's reference (genrltxt.rus of its Common folder)
// would print with the wrong arguments: it is replaced by the reference's. HD asks GetText for the reference and keeps
// it in the cache; none: nothing is checked.
void FixGeneralText(ResourceContext& ctx, TextFile& t) {
    const TextFileResource* reference = LoadTextFileCached(ctx, "GENRLTXT.RUS");
    if (!reference || !reference->text.Count()) return;
    const TextFile& right = reference->text;
    if (t.Count() < right.Count() && ctx.onGeneralTextTooShort) ctx.onGeneralTextTooShort();
    for (size_t i = 0; i < t.Count(); ++i) {
        const char* line = right.Line(i < right.Count() ? i : 0);
        if (Placeholders(t.Line(i)) == Placeholders(line)) continue;
        t.SetLine(i, line);
        mod::NoteChange("HD.Fix.Crit.TextFilesBugs: genrltxt.txt");
    }
}

}  // namespace

// ResourceManager::GetText GOG 0x55bdd0.
TextFileResource* LoadTextFileCached(ResourceContext& ctx, const char* name) {
    TextFileResource* r;
    if (FindCached(ctx, name, r)) return r;
    r = Publish(ctx, LoadTextFile(ctx, name));
    if (r && mod::Current().hd.textFilesBugs && StrCmpI(name, "genrltxt.txt") == 0) FixGeneralText(ctx, r->text);
    return r;
}

// ResourceManager::GetSample GOG 0x55c720 over loadSample GOG 0x55c3c0.
SampleResource* LoadSample(ResourceContext& ctx, const char* name) {
    SampleResource* r;
    if (FindCached(ctx, name, r)) return r;
    std::vector<uint8_t> d;
    if (!ReadLooseFile(ctx, name, d)) {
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
    if (!ReadLooseFile(ctx, name, d) && !ReadFromLods(ctx, LodList::Bitmaps, name, d)) {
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
    // covers: ResourceManager::TCacheMapKey::TCacheMapKey GOG 0x55ac20 via ResourceCache::Release -> ResourceItem::Release -> ResourceCache::Erase -> ResourceCache::Key
    // The cached one if there is one, not through GetPalette: HD+'s colours are in a font only when the game's own
    // palette, which stays in the cache from the start (oldmain), has them already.
    Palette565Resource* pal;
    if (!FindCached(ctx, kGamePalette, pal)) pal = Publish(ctx, LoadPaletteResource(ctx, kGamePalette));
    if (pal) {
        font->palette = pal->colors;  // Inlined here: font::SetPalette GOG 0x4b5180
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
                    if (w > 0) {
                        const size_t to = size_t(y) * size_t(dst->width), from = size_t(y) * size_t(src->width);
                        std::memcpy(dst->pixels.data() + to, src->pixels.data() + from, size_t(w) * 2);
                        if (!dst->deep.empty()) std::memcpy(dst->deep.data() + to, src->deep.data() + from, size_t(w) * sizeof(uint32_t));
                    }
            }
            break;
        case res_type::kCreature: case res_type::kAdventureObject: case res_type::kHero: case res_type::kTileset:
        case res_type::kPointer: case res_type::kInterface: case res_type::kCombatHero:  // the sprite types but 0x40
            if (auto* d = dynamic_cast<Def*>(it)) {
                if (saturate) AdjustHsv888(d->pal888, HsvAdjust::FisherPrice());  // TPalette24::AdjustHSV
                d->pal16 = PaletteFromMasks(d->pal888, ctx.format);  // Inlined here: CSprite::ResetPalette GOG 0x47bc00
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
    // covers: LODFile::getItemIndex GOG 0x4fa610 via LodSet::Find -> LodArchive::FindIndex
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
bool RemapGraphics(ResourceContext& ctx) {
    // Inlined here: Bitmap16Bit::Draw GOG 0x44e2b0 (RecolourCache's copy of the reloaded bitmap over the cached one)
    return RecolourCache(ctx, false);
}

// ResourceManager::SaturateGraphics GOG 0x55a020.
bool SaturateGraphics(ResourceContext& ctx) {
    // Inlined here: Bitmap16Bit::Draw GOG 0x44e2b0 (RecolourCache's copy of the reloaded bitmap over the cached one)
    return RecolourCache(ctx, true);
}

}  // namespace h3::res
