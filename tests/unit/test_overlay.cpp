// HD Mod's loose files over the archives (h3/res/overlay.h, block D1) without any game data: the index of the folders,
// the pictures' name rule, the .bmp decoders, and the loaders with the option on and off. HD's own code is compared by
// tests/difftest/hd_diff_resources.cpp.
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "h3/mod/options.h"
#include "h3/res/loader.h"
#include "test.h"

using namespace h3::res;
namespace fs = std::filesystem;

namespace {

struct Folder {
    fs::path path;
    explicit Folder(const char* name) : path(fs::temp_directory_path() / test::TempName(name)) { fs::create_directories(path); }
    ~Folder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    void Write(const char* name, const std::vector<uint8_t>& d) const {
        std::ofstream f(path / name, std::ios::binary);
        f.write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
    }
};

template <class T>
void Put(std::vector<uint8_t>& d, size_t at, T v) {
    std::memcpy(d.data() + at, &v, sizeof v);
}

// A .bmp whose pixel byte i (in file order) is i + 1; the palette entry k is {b = k, g = 2k, r = 255 - k}.
std::vector<uint8_t> Bmp(int bits, int32_t w, int32_t h) {
    const uint32_t at = 0x36 + (bits == 8 ? 0x400 : 0);
    const size_t row = (size_t(w) * size_t(bits) + 31) / 32 * 4;
    std::vector<uint8_t> d(at + row * size_t(h < 0 ? -h : h));
    d[0] = 'B', d[1] = 'M';
    Put<uint32_t>(d, 10, at);
    Put<uint32_t>(d, 14, 0x28);
    Put<int32_t>(d, 18, w);
    Put<int32_t>(d, 22, h);
    Put<uint16_t>(d, 28, uint16_t(bits));
    if (bits == 8)
        for (int k = 0; k < 256; ++k) {
            d[0x36 + size_t(k) * 4] = uint8_t(k);
            d[0x37 + size_t(k) * 4] = uint8_t(2 * k);
            d[0x38 + size_t(k) * 4] = uint8_t(255 - k);
        }
    for (size_t i = at; i < d.size(); ++i) d[i] = uint8_t(i - at + 1);
    return d;
}

struct ScopedOptions {
    h3::mod::Options saved = h3::mod::Current();
    ~ScopedOptions() { h3::mod::Current() = saved; }
};

}  // namespace

TEST(Overlay_IndexAndNames) {
    Folder a("h3_overlay_a"), b("h3_overlay_b");
    a.Write("One.bmp", {1});
    a.Write("two.def", {2});
    a.Write(".hidden", {3});
    fs::create_directories(a.path / "sub");
    b.Write("ONE.BMP", {4});
    FileOverlay o;
    CHECK_EQ(o.AddFolder((a.path / "nothing here").string()), 0);
    CHECK(o.Find("one.bmp") == nullptr && o.Find(nullptr) == nullptr);
    CHECK_EQ(o.AddFolder(a.path.string()), 2);
    CHECK(o.Find("ONE.bmp") && *o.Find("ONE.bmp") == a.path.string() + "\\One.bmp");
    CHECK(o.Find("x\\y\\Two.DEF") != nullptr);
    CHECK(o.Find(".hidden") == nullptr && o.Find("sub") == nullptr);
    // a later folder wins
    CHECK_EQ(o.AddFolder(b.path.string()), 1);
    CHECK(o.Find("one.bmp") && *o.Find("one.bmp") == b.path.string() + "\\ONE.BMP");
    CHECK_EQ(o.Size(), size_t(2));

    CHECK(OverlayPictureName("SpelBk2.pcx") == "SpelBk2.bmp");
    CHECK(OverlayPictureName("advmap_date.pcx") == "advmap_dabmp");
    CHECK(OverlayPictureName("ab") == "mp");
    CHECK(OverlayPictureName("").empty());
}

TEST(Overlay_BmpReaders) {
    Folder f("h3_overlay_bmp");
    const std::string path = (f.path / "p.bmp").string();
    f.Write("p.bmp", Bmp(8, 3, 2));
    auto p = LoadBmp8(path, "Picture name.pcx");
    CHECK(p != nullptr);
    if (p) {
        CHECK(std::string(p->Name()) == "Picture name");
        CHECK_EQ(p->Type(), 0);
        CHECK(p->pcx.width == 3 && p->pcx.height == 2 && p->pcx.scanline == 4 && p->pcx.bufSize == 8);
        // the file's first row is the bottom one
        CHECK(p->pcx.pixels == (std::vector<uint8_t>{5, 6, 7, 8, 1, 2, 3, 4}));
        CHECK(p->pcx.pal888[3] == 254 && p->pcx.pal888[4] == 2 && p->pcx.pal888[5] == 1);
        CHECK_EQ(int(p->pcx.pal16[8]), (247 >> 3) << 11 | (16 >> 2) << 5 | 8 >> 3);
    }
    CHECK(LoadBmp16(path, "p") == nullptr);
    // 24 bits, an odd width: the rows follow each other without the padding the row size counts
    f.Write("p.bmp", Bmp(24, 1, 2));
    auto q = LoadBmp16(path, "p");
    CHECK(q != nullptr);
    if (q) {
        CHECK(q->width == 1 && q->height == 2 && q->scanline == 4 && q->bufSize == 8 && q->pixels.size() == 4);
        CHECK_EQ(int(q->pixels[0]), (7 >> 3) << 11 | (6 >> 2) << 5 | 5 >> 3);
        CHECK_EQ(int(q->pixels[1]), (3 >> 3) << 11 | (2 >> 2) << 5 | 1 >> 3);
    }
    CHECK(LoadBmp8(path, "p") == nullptr);
    // refused: 32 bits, a top-down picture, a file cut inside its headers, no file
    f.Write("p.bmp", Bmp(32, 2, 2));
    CHECK(LoadBmp8(path, "p") == nullptr && LoadBmp16(path, "p") == nullptr);
    f.Write("p.bmp", Bmp(8, 2, -2));
    CHECK(LoadBmp8(path, "p") == nullptr);
    f.Write("p.bmp", {'B', 'M', 0});
    CHECK(LoadBmp8(path, "p") == nullptr);
    CHECK(LoadBmp8((f.path / "none.bmp").string(), "p") == nullptr);
}

// The loaders without archives: a loose picture is taken only with the option on, and nothing without a folder.
TEST(Overlay_Loaders) {
    ScopedOptions options;
    Folder f("h3_overlay_load");
    f.Write("p.bmp", Bmp(8, 3, 2));
    FileOverlay overlay;
    overlay.AddFolder(f.path.string());
    LodSet lods;
    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &lods;
    ctx.mode = 0;
    int missing = 0;
    ctx.onMissing = [&](const char*, int, const char*) { ++missing; };
    h3::mod::Options::Hd& hd = h3::mod::Current().hd;

    ctx.overlay = &overlay;
    hd.commonFiles = false;
    CHECK(LoadPcx8(ctx, "p.pcx") == nullptr);
    CHECK(missing > 0);
    hd.commonFiles = true;
    ctx.overlay = nullptr;
    CHECK(LoadPcx8(ctx, "p.pcx") == nullptr);
    ctx.overlay = &overlay;
    missing = 0;
    Pcx8Resource* p = LoadPcx8(ctx, "p.pcx");
    CHECK(p && p->pcx.width == 3 && missing == 0);
    CHECK(p && LoadPcx8(ctx, "P.PCX") == p && p->Refs() == 2);
    if (p) p->Release(cache), p->Release(cache);
    CHECK_EQ(cache.Size(), size_t(0));

    // a missing DEF: two messages in the original; silent with HD's fallback, and no default.def ends the search
    hd.defFallback = false;
    CHECK(LoadDef(ctx, "x.def") == nullptr);
    CHECK_EQ(missing, 2);
    missing = 0;
    hd.defFallback = true;
    CHECK(LoadDef(ctx, "x.def") == nullptr);
    CHECK_EQ(missing, 0);
}

TEST(Overlay_LodNotFound) {
    ScopedOptions options;
    LodSet lods;
    int error = -1, asked = 0;
    const auto all = [&](int missing) {
        asked = 0;
        error = -1;
        return lods.OpenArchives("", 3, true, true, &error, [&](int i, const std::string&) { return ++asked, i != missing; });
    };
    h3::mod::Current().hd.lodNotFoundOff = false;
    CHECK(all(-1));
    const int total = asked;
    const int extra = LodSet::ListItem(3, LodList::Sprites, 0) != 1 ? LodSet::ListItem(3, LodList::Sprites, 0)
                                                                    : LodSet::ListItem(3, LodList::Sprites, 1);
    CHECK(!all(extra) && error == 0);
    CHECK(!all(1) && error == 1);
    h3::mod::Current().hd.lodNotFoundOff = true;
    CHECK(all(extra) && asked == total && error == -1);
    CHECK(!all(1) && error == 1);
}

namespace {

// An archive of one text entry.
std::vector<uint8_t> OneTextLod(const char* name, const std::string& text) {
    LodHeader header{{'L', 'O', 'D', 0}, 200, 1, {}};
    LodEntry entry{};
    std::strncpy(entry.name, name, sizeof entry.name - 1);
    entry.offset = sizeof header + sizeof entry;
    entry.size = uint32_t(text.size());
    entry.type = 2;
    std::vector<uint8_t> d(entry.offset + text.size());
    std::memcpy(d.data(), &header, sizeof header);
    std::memcpy(d.data() + sizeof header, &entry, sizeof entry);
    std::memcpy(d.data() + entry.offset, text.data(), text.size());
    return d;
}

std::vector<uint8_t> Bytes(const std::string& s) { return {s.begin(), s.end()}; }

}  // namespace

// The packs' archives: which files are taken, the last opened first, the mixed list without them.
TEST(Overlay_PackArchives) {
    CHECK(LodSet::IsPackArchiveName("a.lod") && LodSet::IsPackArchiveName("A.PAC") && LodSet::IsPackArchiveName("a.b.lodx"));
    CHECK(!LodSet::IsPackArchiveName(".lod") && !LodSet::IsPackArchiveName("lod") && !LodSet::IsPackArchiveName("a.lo"));
    Folder one("h3_pack_one"), two("h3_pack_two");
    one.Write("a.lod", OneTextLod("same.txt", "one a"));
    one.Write("b.pac", OneTextLod("same.txt", "one b"));
    one.Write("c.txt", OneTextLod("other.txt", "not an archive's name"));
    two.Write("t.lod", OneTextLod("two.txt", "two"));
    one.Write("z.lod", OneTextLod("shadowed.txt", "never seen"));
    two.Write("z.lod", OneTextLod("two z.txt", "the later pack's, opened for both"));
    LodSet lods;
    CHECK_EQ(lods.AddPackFolder(one.path.string()), 0);  // no index: nothing is found
    FileOverlay index;
    index.AddFolder(one.path.string());
    index.AddFolder(two.path.string());
    lods.looseArchive = [&index](const char* name) { return index.Find(name); };
    CHECK_EQ(lods.AddPackFolder(one.path.string()), 3);
    CHECK_EQ(lods.AddPackFolder((one.path / "missing").string()), 0);
    CHECK_EQ(lods.AddPackFolder(two.path.string()), 2);
    CHECK_EQ(lods.PackArchives(), 5);
    for (int mode = 0; mode < LodSet::kModeCount; ++mode) {
        int entry = -1;
        CHECK_EQ(lods.Find(mode, LodList::Bitmaps, "SAME.txt", &entry), LodSet::kFirstPackArchive + 1);
        std::vector<uint8_t> d;
        CHECK(lods.Lod(LodSet::kFirstPackArchive + 1).Read(entry, d) && d == Bytes("one b"));
        CHECK_EQ(lods.Find(mode, LodList::Sprites, "two.txt"), LodSet::kFirstPackArchive + 3);
        CHECK_EQ(lods.Find(mode, LodList::Sprites, "two z.txt"), LodSet::kFirstPackArchive + 4);
        CHECK_EQ(lods.Find(mode, LodList::Bitmaps, "shadowed.txt"), -1);
        CHECK_EQ(lods.Find(mode, LodList::Bitmaps, "other.txt"), -1);
        CHECK_EQ(lods.Find(mode, LodList::Mixed, "same.txt"), -1);
    }
}

// HD's pictures switched off in the game: a picture that the game has too stays the game's, one that only HD has (its
// own windows' pictures) is still found. A yellow placeholder and "DEF NOT FOUND" stood there.
TEST(Overlay_SpareFiles) {
    ScopedOptions options;
    Folder common("h3_spare_common"), data("h3_spare_data");
    common.Write("own.bmp", Bmp(8, 4, 2));
    common.Write("both.bmp", Bmp(8, 4, 2));
    data.Write("both.pcx", Bytes("the game's"));
    FileOverlay files;
    files.AddFolder(common.path.string());
    LodSet lods;
    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &lods;
    ctx.diskPrefix = data.path.string() + "\\";
    ctx.overlay = &files;
    h3::mod::Options::Hd& hd = h3::mod::Current().hd;
    hd.loaded = true, hd.commonFiles = false;
    CHECK(!HasPcx8(ctx, "own.pcx"));
    ctx.spare = &files;
    CHECK(HasPcx8(ctx, "own.pcx"));
    Pcx8Resource* own = LoadPcx8(ctx, "own.pcx");
    CHECK(own && own->pcx.width == 4);
    if (own) cache.Release(own);
    Pcx8Resource* both = LoadPcx8(ctx, "both.pcx");
    CHECK(!both || both->pcx.width != 4);  // (the game's file, not a picture here)
    if (both) cache.Release(both);
    hd.loaded = false;
    CHECK(!HasPcx8(ctx, "own.pcx"));  // the original game asks nobody else
}

// A pack's loose file over Common's; the text fixes and the short general text.
TEST(Overlay_PackFilesAndTexts) {
    ScopedOptions options;
    Folder common("h3_pack_common"), pack("h3_pack_files"), data("h3_pack_data"), cosmetic("h3_pack_cosmetic"), fonts("h3_pack_fonts");
    common.Write("t.txt", Bytes("common\r\n"));
    pack.Write("t.txt", Bytes("pack\r\n"));
    cosmetic.Write("t.txt", Bytes("cosmetic\r\n"));
    fonts.Write("t.txt", Bytes("fonts\r\n"));
    data.Write("t.txt", Bytes("game\r\n"));
    data.Write("genrltxt.txt", Bytes("%d of %s\r\nsame %s\r\n"));
    common.Write("genrltxt.rus", Bytes("%s of %d\r\nother %s\r\nthird\r\n"));
    data.Write("hctraits.txt", Bytes("a\tb\r\nc\td\r\nHero\t1,5,5\r\n"));
    FileOverlay commonFiles, packFiles;
    commonFiles.AddFolder(common.path.string());
    packFiles.AddFolder(pack.path.string());
    LodSet lods;
    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &lods;
    ctx.diskPrefix = data.path.string() + "\\";
    ctx.overlay = &commonFiles;
    h3::mod::Options::Hd& hd = h3::mod::Current().hd;
    const auto line = [&](const char* name, size_t i) {
        const std::unique_ptr<TextFileResource> t = LoadTextFile(ctx, name);
        return t ? std::string(t->text.Line(i)) : std::string("none");
    };
    hd.commonFiles = false;
    CHECK(line("t.txt", 0) == std::string("game"));
    hd.commonFiles = true;
    CHECK(line("t.txt", 0) == std::string("common"));
    // HD's order of the folders: Common, Fix.Cosmetic (its own option), Rus.Fonts, the packs
    FileOverlay cosmeticFiles, russianFonts;
    cosmeticFiles.AddFolder(cosmetic.path.string());
    russianFonts.AddFolder(fonts.path.string());
    ctx.cosmetic = &cosmeticFiles;
    CHECK(line("t.txt", 0) == std::string("common"));
    hd.cosmetic = true;
    CHECK(line("t.txt", 0) == std::string("cosmetic"));
    ctx.russianFonts = &russianFonts;
    CHECK(line("t.txt", 0) == std::string("fonts"));
    hd.commonFiles = false;
    CHECK(line("t.txt", 0) == std::string("cosmetic"));
    hd.commonFiles = true;
    ctx.packs = &packFiles;
    CHECK(line("T.TXT", 0) == std::string("pack"));

    int tooShort = 0;
    ctx.onGeneralTextTooShort = [&] { ++tooShort; };
    for (const bool on : {false, true}) {
        hd.textFilesBugs = on;
        TextFileResource* general = LoadTextFileCached(ctx, "genrltxt.txt");
        CHECK(general != nullptr);
        if (!general) continue;
        CHECK(std::string(general->text.Line(0)) == std::string(on ? "%s of %d" : "%d of %s"));
        CHECK(std::string(general->text.Line(1)) == std::string("same %s"));
        CHECK_EQ(tooShort, on ? 1 : 0);
        general->Release(cache);
        TextTableResource* heroes = LoadTextTable(ctx, "hctraits.txt");
        CHECK(heroes != nullptr);
        if (!heroes) continue;
        CHECK(std::string(heroes->table.Cell(2, 1)) == std::string(on ? "1.5,5" : "1,5,5"));
        heroes->Release(cache);
    }
}
