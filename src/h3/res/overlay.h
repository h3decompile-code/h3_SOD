#pragma once
// HD Mod's loose files over the archives (block D1, options Options::Hd::commonFiles / defFallback): the index of
// _HD3_Data\Common and the .bmp decoders of HD's picture hooks. A small layer the loaders (loader.cpp) ask before the
// LODs; without a ResourceContext::overlay, or with the options off, nothing here runs. Reference: HD_SOD.dll and
// _HD3_.dll 5.0 R2 (addresses in their Ghidra copies: 0x01000000 and 0x10000000), re/notes/hd_mod.md "Block D1".
#include <cstdint>
#include <map>
#include <memory>
#include <string>

namespace h3::res {

class Pcx8Resource;
class Pcx16Resource;

// HD's "HD.Files" (_HD3_.dll's FileTree): file name -> path, names compared without case (_stricmp), filled at
// start-up folder by folder. A name a later folder holds too gets the later folder's path. HD's folders in order:
// Common, Common\Fix.Cosmetic (HD.Fix.Cosmetic), Common\Rus.Fonts (the Russian language on the English exe),
// Compability\<exe version>, then the <Packs> in their order.
class FileOverlay {
public:
    // The files of `folder` (no subfolders, no names starting with '.': 0x1006a950). A missing folder adds nothing.
    // Returns the number of files. Not modelled: a Files.ini that lists more files than the folder holds adds the
    // missing ones too (0x10075840); opening them fails, so the archives serve those names either way.
    int AddFolder(const std::string& folder);
    // 0x1006a910: the path for a name; a path's folders are ignored (the part after the last '\'). nullptr: none.
    const std::string* Find(const char* name) const;
    size_t Size() const { return files_.size(); }
    const auto& Files() const { return files_; }

private:
    struct NameLess {
        bool operator()(const std::string& a, const std::string& b) const;
    };
    std::map<std::string, std::string, NameLess> files_;
};

// HD keeps one index over all its folders; ours has one for each switch: the packs, chosen one by one, then
// Rus.Fonts and Common (commonFiles) with Fix.Cosmetic (cosmetic) between them. The later folder's file wins. No
// fallback from a file that does not open or decode to an earlier folder's: HD's index knows only the last one.
struct LooseFiles {
    const FileOverlay* packs = nullptr;
    const FileOverlay* russianFonts = nullptr;
    const FileOverlay* cosmetic = nullptr;
    const FileOverlay* common = nullptr;
    explicit operator bool() const { return packs || russianFonts || cosmetic || common; }
    const std::string* Find(const char* name) const {
        for (const FileOverlay* files : {packs, russianFonts, cosmetic, common})
            if (files)
                if (const std::string* path = files->Find(name)) return path;
        return nullptr;
    }
};

// The name GetBitmap816 / GetBitmap16 look up (0x01014510, 0x010146d0): the first 12 characters of the picture's name
// with the last three replaced by "bmp", whatever they are ("SpelBk2.pcx" -> "SpelBk2.bmp", a name past 12
// characters loses its end first: "advmap_date.pcx" -> "advmap_dabmp"). Under three characters HD writes the rest
// before its buffer: those letters are lost.
std::string OverlayPictureName(const char* name);

// 0x010d68b0: an 8-bit uncompressed .bmp as a Bitmap816 named `name` (rows padded to 4 bytes, the palette always as
// 565, no Fisher-Price adjustment, resource type 0: the recolouring of the cached pictures skips it). nullptr: not
// such a file (the caller goes on with the archives).
std::unique_ptr<Pcx8Resource> LoadBmp8(const std::string& path, const char* name);
// 0x010d3e30: a 24-bit uncompressed .bmp as a Bitmap16Bit in 565 (16 bpp; a 32-bit .bmp is refused). As HD, the pixels
// are stored width by width while the row size is padded to 4 bytes: a picture of an odd width comes out slanted.
std::unique_ptr<Pcx16Resource> LoadBmp16(const std::string& path, const char* name);

}  // namespace h3::res
