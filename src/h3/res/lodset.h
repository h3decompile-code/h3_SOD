#pragma once
// The game's set of LOD archives and the resource lookup order. Reference in Heroes3.exe (RUS):
//   8 H3Lod objects of 0x190 bytes each from 0x69c8d8 (the archive is the inner object at +4, used by Load/Find);
//   names are set by dynamic initialization (push name; mov ecx, object; call H3Lod::Create 0x559620);
//   lookup lists - 0x559760: 4 modes of 0x18 bytes from 0x69d5a0, each with 3 pairs (count, pointer to LOD indices);
//   current mode - *(int*)(*(int**)0x6982b4);
//   file lookup over list 1 of the current mode - 0x55cfd0 (the TXT/PCX loaders do the same internally).
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "h3/res/lod.h"

namespace h3::res {

enum class LodList : int {
    Sprites = 0,  // DEF etc. (H3sprite, h3ab_spr, ...)
    Bitmaps = 1,  // PCX, TXT (H3bitmap, h3ab_bmp, ...)
    Mixed = 2,    // sprites, then bitmaps
};

class LodSet {
public:
    static constexpr int kLodCount = 8;
    static constexpr int kModeCount = 4;
    // File names in the order of the H3Lod objects (as in the exe, lowercase).
    static const char* const kFileNames[kLodCount];

    // Opens all 8 archives from the data directory; missing files are not an error (as in the game: the archive is
    // simply empty).
    void Open(const std::string& dataDir);
    // An archive by its number in the lookup lists: 0..7 the game's, from kFirstPackArchive the packs'.
    const LodArchive& Lod(int index) const {
        return index < kFirstPackArchive ? lods_[index] : *packs_[size_t(index - kFirstPackArchive)];
    }

    // The packs' archives (HD Mod's H3.LodTable.dll 0x100015a0 / 0x10001310 / 0x10001df0, block D1 part 2): the plugin
    // moves the archive objects into a table of 1000 and puts each new archive's number at the FRONT of the sprite and
    // the bitmap list of every mode, so the last opened archive is asked first; the mixed list (sound, video) stays.
    // Its first number is 9 (its counter starts at 8 and is raised before use).
    static constexpr int kFirstPackArchive = 9, kArchiveLimit = 1000;
    // Opens every file of the folder whose extension begins with "lod" or "pac" (any case; ".lodx" too), in the
    // folder's own order. The plugin asks fopen for the bare name in the current folder, and only HD's fopen hook turns
    // it into a path: the one HD's index has for the name (looseArchive). So when two packs have an archive of the same
    // name, the later pack's is opened both times. A file that does not open (a name HD's index leaves out, one that
    // begins with a dot) is passed over and its number used again. Returns how many opened.
    int AddPackFolder(const std::string& folder);
    int PackArchives() const { return int(packs_.size()); }
    static bool IsPackArchiveName(const std::string& fileName);

    // List of archive numbers for a mode and a list (as in table 0x559760).
    static int ListSize(int mode, LodList list);
    static int ListItem(int mode, LodList list, int i);

    // Port of 0x55cfd0 (after the packs' archives, see AddPackFolder): the first archive of the list where FindFileInLod finds the name; -1 - nowhere. entry - the
    // entry index.
    int Find(int mode, LodList list, const char* name, int* entry = nullptr) const;

    // Mode selection at startup (ENG 0x4ed280, RUS 0x4ecf80): if the game directory has all Armageddon's Blade files -
    // h3blade.exe, data\h3ab_bmp.lod, data\h3ab_spr.lod, data\h3ab_ahd.snd, data\h3ab_ahd.vid (GetFileAttributesA:
    // a directory with such a name also qualifies) - mode 3, otherwise the mode is unchanged (current). Path:
    // directory + backslash if the directory does not end with one, + name. The names in the exe are XOR-encrypted
    // and decrypted for the duration of the check (0x4ecdc0).
    static int SelectMode(const std::string& gameDir, int current);

    // ResourceManager::Open (GOG 0x55a250, ENG 0x55a490, RUS 0x55a9f0; fastcall(openSprites, openBitmaps, int*
    // error), earlySetup passes 1, 1): opens the archives of the mode's sprite list, then of its bitmap list, in list
    // order, each as resourcePath + file name (resourcePath is ResourceManager::SetPath's _fullpath result, ending
    // with a backslash). The first failure stops: the result is false and *errorCode is 1 when the archive is the
    // required one (h3sprite.lod in the sprite list, h3bitmap.lod in the bitmap list), otherwise 0. Archives opened
    // before the failure stay open (the original's cleanup vector is never filled). With Options::Hd::lodNotFoundOff only
    // the required archive's failure stops. `open` opens archive i at a path
    // (H3Lod::Load: fails only when fopen does); OpenArchives(...) below uses this set's archives.
    static bool OpenArchives(const std::string& resourcePath, int mode, bool openSprites, bool openBitmaps,
                             int* errorCode, const std::function<bool(int, const std::string&)>& open);
    bool OpenArchives(const std::string& resourcePath, int mode, bool openSprites, bool openBitmaps, int* errorCode);

    // Archives opened from another file than resourcePath + name by the OpenArchives above, for every set of the
    // process (index -> path; empty: none): a stand that mounts a replacement archive, as HD Mod's compatibility packs
    // replace the empty AB LODs of some installations (Diff_E2EMenu's AB campaign case). Not a part of the original.
    static std::string pathOverride[kLodCount];

    // HD's fopen hook 0x619691 for the archives themselves: OpenArchives takes a file of HD's folders with an
    // archive's name instead of the game's (no way back when it does not open), and AddPackFolder takes nothing else.
    // Set before OpenArchives.
    std::function<const std::string*(const char* fileName)> looseArchive;

private:
    LodArchive lods_[kLodCount];
    std::vector<std::unique_ptr<LodArchive>> packs_;  // in the order they were opened
};

}  // namespace h3::res
