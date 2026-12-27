#pragma once
// Resource loaders with the shared cache (the game's resource manager). Reference: ENG SoD 3.2 HD
// (_HD3_Data\Heroes3.exe):
//   H3LoadedDef::Load 0x55c9c0, H3LoadedPcx::Load 0x55aa10, H3LoadedPcx16::Load 0x55b1e0 (-> 0x55ae50),
//   H3Palette565::Load 0x55b5f0 (-> 0x55b270), palette 888 0x55b680, H3TextFile::Load 0x55bda0,
//   H3TextTable::Load 0x55c2b0 (-> 0x55c070), "not found" message box 0x559750.
// RUS (Original\Heroes3.exe) only lacks the "file from disk" branch (ResourceContext::diskPrefix is empty).
//
// Common scheme: cache by key (12 characters, case-insensitive) -> AddRef; otherwise the file prefix+name from disk
// (ENG only), otherwise the first archive of the current mode's bitmap list (LodList::Bitmaps; for DEF - sprites); on a
// miss - the message box onMissing(func, type, name) and a fallback resource (default.pcx, dfault24.pcx, default.pal;
// for DEF - a repeated lookup of the same name), created under the requested name; then adding to the cache and AddRef
// (ref = 1).
//
// Not implemented / differences (UB or branches absent in the reference installation):
//   - the disk branch of PCX and Pcx16 reads a ZSoft PCX through Victor (h3/res/victor.h), which refuses what the
//     original reads undefined memory for;
//   - a resource of another class under the same key (the original returns it as a resource of the needed class)
//     gives nullptr;
//   - when a LOD entry lacks data the original reads past the buffer; here the missing part is zeros or parsing fails.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "h3/res/def.h"
#include "h3/res/font.h"
#include "h3/res/lodset.h"
#include "h3/res/overlay.h"
#include "h3/res/pcx.h"
#include "h3/res/resources.h"
#include "h3/res/snd.h"
#include "h3/res/text.h"

namespace h3::res {

struct ResourceContext {
    ResourceCache* cache = nullptr;
    const LodSet* lods = nullptr;
    int mode = 2;  // resource mode (2 by default; 3 if all expansion files are present)
    PixelFormat format = PixelFormat::Rgb565();
    // ENG: path prefix (string 0x69e528 = the game data directory, also used to open the LODs): the file prefix + name
    // from disk takes priority over the LOD. Empty - no such branch (RUS).
    std::string diskPrefix;
    // Message box "ResourceManager: could not find the … resource" (0x559750; RUS 0x5599e0): func, type, name.
    // Sound (loadSample) has its own message box, via MessageBoxA directly, but with the same data: "GetSample",
    // 0x20, name.
    std::function<void(const char* func, int type, const char* name)> onMissing;
    // LoadDef put default.def in the place of a missing DEF (the host's log).
    std::function<void(const char* name)> onDefaultDef;
    // HD Mod's loose files (_HD3_Data\Common), asked before the archives while Options::Hd::commonFiles is on
    // (h3/res/overlay.h). Null: none.
    const FileOverlay* overlay = nullptr;
    // The app's: with HD Mod on and Options::Hd::commonFiles off the same files, asked last, for names that neither the
    // archives nor the game's folder hold. HD's own windows keep their pictures, the game's stay the game's. Null: none.
    const FileOverlay* spare = nullptr;
    // Its folder Fix.Cosmetic, used while Options::Hd::cosmetic is on: town buildings, the phoenix, a few windows'
    // pictures, sounds the archives do not have. Null: none.
    const FileOverlay* cosmetic = nullptr;
    // Its folder Rus.Fonts, used with a Russian game while Options::Hd::commonFiles is on. Null: another language.
    const FileOverlay* russianFonts = nullptr;
    // The files of the packs the player switched on (later pack over earlier). Null: no pack.
    const FileOverlay* packs = nullptr;
    // HD.Fix.Crit.TextFilesBugs: genrltxt.txt has fewer lines than HD's reference: HD shows a message and ends the
    // game. The host's part; the resource is returned as it is.
    std::function<void()> onGeneralTextTooShort;
    const SoundSet* sounds = nullptr;  // .snd archives (for LoadSample)
    // The Fisher-Price cheat (u8 [0x69e600], RUS [0x69d620]): DEF, PCX and palette loads adjust the 888 palette (and
    // 24-bit pictures) with HsvAdjust::FisherPrice() before converting them to 16 bits.
    bool fisherPrice = false;
};

// H3LoadedPcx (0x56C, type 0x10).
class Pcx8Resource : public ResourceItem {
public:
    explicit Pcx8Resource(const char* name, int type = 0x10) : ResourceItem(name, type) {}
    Pcx8 pcx;
    // Loaded from a file on disk (Bitmap816's disk constructor): the 888 palette was never set (TPalette24's default
    // constructor), so ResetPalette / the Fisher-Price cheat would read undefined bytes.
    bool pal888Undefined = false;
};

// H3LoadedPcx16 (0x38, type 0x12): 16-bit image, row stride 2*width.
class Pcx16Resource : public ResourceItem {
public:
    explicit Pcx16Resource(const char* name, int type = 0x12) : ResourceItem(name, type) {}
    int32_t width = 0, height = 0, scanline = 0;
    uint32_t bufSize = 0;  // width*height*2 (HD's .bmp: scanline*height, the row padded to 4 bytes)
    std::vector<uint16_t> pixels;
    std::vector<uint32_t> deep;  // the same pixels for a 32-bit surface (h3/res/pixel.h), width * height
};

// H3Palette565 with a name (0x21C, type 0x60).
class Palette565Resource : public ResourceItem {
public:
    explicit Palette565Resource(const char* name) : ResourceItem(name, 0x60) {}
    Palette16 colors{};
};

// H3TextFile / H3TextTable as resources (type 2).
class TextFileResource : public ResourceItem {
public:
    explicit TextFileResource(const char* name) : ResourceItem(name, 2) {}
    TextFile text;
};
class TextTableResource : public ResourceItem {
public:
    explicit TextTableResource(const char* name) : ResourceItem(name, 2) {}
    TextTable table;
};

// Sound (class sample, resource type 0x20; constructor 0x567050): WAV data copy and three parameters (0, 0x7f, 1).
class SampleResource : public ResourceItem {
public:
    // sample::sample GOG 0x566da0 (name, data, len, 0, 127, 1), loadSample's only form: channel 0, volume 127, loop
    // count 1 (the members' initializers); the data is moved in by the caller.
    explicit SampleResource(const char* name) : ResourceItem(name, 0x20) {}
    std::vector<uint8_t> data;
    // memSample: +0x28 the channel (memCindex), +0x2c the volume (memVolume), +0x30 the loop count (memLooping).
    int32_t param0 = 0, param1 = 0x7f, param2 = 1;
    // +0x1c memHSample: the Miles handle soundManager::memorySample played it on (an h3::av::MilesHandle:
    // pointer-sized, x64 blocker N6).
    uintptr_t hsample = 0;
    // sample::~sample GOG 0x566e60: the data (a std::vector here) frees itself; then resource::~resource GOG 0x5587a0
    // (ResourceItem's destructor).
};

// HD's files in force for this context (Options::Hd::commonFiles gates Common; the packs are there when chosen).
LooseFiles LooseFilesOf(const ResourceContext& ctx);

// The text of the "could not find" message box (caption "ResourceManager"; the box itself is the host's onMissing):
// "ResourceManager::<caller> could not find the \"<type>\" resource \"<name>\".".
// reportMissingTypedResource GOG 0x559510: type names of the common resources (0 null, 1 data, 2 text, 0x10 bitmap8,
// 0x11 bitmap24, 0x12 bitmap16, 0x13 bitmap565, 0x14 bitmap555, 0x15 bitmap1555, 0x30 midi, 0x50 font, 0x60 palette);
// reportMissingSpriteResource GOG 0x5599e0: the sprite family (0x40 sprite, 0x41 spritedef, 0x42 creature,
// 0x43 advobj, 0x44 hero, 0x45 tileset, 0x46 pointer, 0x47 interface, 0x48 sprite frame, 0x49 combat hero,
// 0x4f advmask). Any other type is "0x" and its lowercase hex digits (a negative one as 32 bits; 0x20 "sample" has no
// name in either: loadSample's own reporter (inlined there) names it "sfx").
std::string MissingTypedResourceText(const char* caller, int type, const char* name);
std::string MissingSpriteResourceText(const char* caller, int type, const char* name);
// The text the original shows for one onMissing(func, type, name) call: GetSprite (the only caller of the sprite
// reporter) uses the sprite names, GetSample "sfx", every other loader the common ones.
std::string MissingResourceText(const char* func, int type, const char* name);

// Loaders with the cache: the result is in the cache (if the key is free), ref incremented; nullptr - neither the
// resource nor the fallback exists.
Def* LoadDef(ResourceContext& ctx, const char* name);
Pcx8Resource* LoadPcx8(ResourceContext& ctx, const char* name);
// Whether LoadPcx8 finds the picture itself (the cache, HD's files, the disk, the archives) and not its placeholder.
bool HasPcx8(const ResourceContext& ctx, const char* name);
Pcx16Resource* LoadPcx16(ResourceContext& ctx, const char* name);
Palette565Resource* LoadPalette565(ResourceContext& ctx, const char* name);
// The HD Mod group switched in the running program (HD itself is there from the start or not at all): HD+'s text colours
// put into the cached game.pal and the loaded fonts, or the file's back (Options::Hd::plus).
void RefreshTextColours(ResourceContext& ctx);
TextTableResource* LoadTextTable(ResourceContext& ctx, const char* name);
// A bitmap-list entry read whole (CampaignHeaderStruct::load's LOD source): PointToBitmapResource GOG 0x55cfe0 (the
// first archive of the mode's bitmap list holding the name), GetBitmapResourceSize GOG 0x55d070, ReadFromBitmapResource
// GOG 0x55d0d0 (LODFile::read). false: in no archive (the original's size walk has no end there: it is only asked
// after PointToBitmapResource found the name).
int64_t GetBitmapResourceSize(const ResourceContext& ctx, const char* name);
bool ReadBitmapResource(const ResourceContext& ctx, const char* name, std::vector<uint8_t>& out);
// Without the cache: ResourceManager::loadBitmap16 GOG 0x55ac40 and loadPalette GOG 0x55b060 (ref 0, not cached).
std::unique_ptr<Pcx16Resource> LoadBitmap16(ResourceContext& ctx, const char* name);
std::unique_ptr<Palette565Resource> LoadPaletteResource(ResourceContext& ctx, const char* name);
// The Fisher-Price cheat over the cache (key order), after ctx.fisherPrice was switched (checkAdvCheatCode):
// SaturateGraphics GOG 0x55a020 - the 16-bit bitmaps loaded again and drawn over the cached ones, the sprites
// (types 0x42..0x47, 0x49; not 0x40) and 8-bit bitmaps' 888 palettes adjusted and their 16-bit ones made again by
// the masks, the fonts' palettes from game.pal and the palettes loaded again; RemapGraphics GOG 0x559e30 - the same
// without the adjustment (the sprites and 8-bit bitmaps keep the adjusted 888 palettes: they stay saturated, as in
// the original). false: not reproduced (a disk bitmap's undefined 888 palette).
bool RemapGraphics(ResourceContext& ctx);
bool SaturateGraphics(ResourceContext& ctx);
// ResourceManager::GetFont 0x55bd10 -> loadFont 0x55bae0 -> loadFontData 0x55b960: cache; file from disk (ENG); LOD; on
// a miss - message box, lookup of default.fnt and a second message box, nullptr (if default.fnt is found the original
// crashes - here nullptr). Palette: copy of game.pal in 16 bits (via the cache: LoadPalette565 and Release).
Font* LoadFont(ResourceContext& ctx, const char* name);
// ResourceManager::GetText 0x55bfe0: cache over LoadTextFile.
TextFileResource* LoadTextFileCached(ResourceContext& ctx, const char* name);
// ResourceManager::GetSample 0x55c930 -> loadSample 0x55c5d0: cache; file from disk (ENG); .snd archives
// (SoundSet::Find); on a miss - message box and default.wav (from the archives), otherwise nullptr.
SampleResource* LoadSample(ResourceContext& ctx, const char* name);
// No cache: H3TextFile::Load creates a new object on every call (ref = 0); palette 888 0x55b680 is unnamed.
std::unique_ptr<TextFileResource> LoadTextFile(ResourceContext& ctx, const char* name);
bool LoadPalette888(ResourceContext& ctx, const char* name, Palette888& out);

}  // namespace h3::res
