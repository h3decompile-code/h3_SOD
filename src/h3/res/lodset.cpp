#include "h3/res/lodset.h"

#include <filesystem>
#include <system_error>

#include "h3/core/text.h"
#include "h3/mod/options.h"

namespace h3::res {
namespace {

// Table 0x559760 (the index data are constants in .rdata 0x640018..0x640074).
struct List {
    int count;
    int items[3];
};
constexpr List kLists[LodSet::kModeCount][3] = {
    {{2, {5, 1}}, {2, {4, 0}}, {2, {1, 0}}},
    {{3, {7, 3, 1}}, {3, {6, 2, 0}}, {3, {2, 1, 0}}},
    {{1, {1}}, {1, {0}}, {2, {1, 0}}},
    {{2, {1, 3}}, {2, {0, 2}}, {2, {1, 0}}},
};

}  // namespace

std::string LodSet::pathOverride[kLodCount];

const char* const LodSet::kFileNames[kLodCount] = {
    "h3bitmap.lod", "h3sprite.lod", "h3ab_bmp.lod", "h3ab_spr.lod",
    "h3pbitma.lod", "h3psprit.lod", "h3abp_bm.lod", "h3abp_sp.lod",
};

// The eight TResourceLODSlot::TResourceLODSlot GOG 0x5591e0 (the archive name, LODFile::LODFile GOG 0x4fa780) are
// lods_'s default constructors; this opens every archive of the data directory (tests and tools; the game opens the
// mode's lists through OpenArchives).
void LodSet::Open(const std::string& dataDir) {
    // Inlined here: LODFile::open GOG 0x4fa8a0 is LodArchive::Open (a member call the audit's by-name walk does not resolve)
    for (int i = 0; i < kLodCount; ++i) lods_[i].Open(dataDir + "/" + kFileNames[i]);
}

int LodSet::ListSize(int mode, LodList list) { return kLists[mode][int(list)].count; }
int LodSet::ListItem(int mode, LodList list, int i) { return kLists[mode][int(list)].items[i]; }

bool LodSet::IsPackArchiveName(const std::string& fileName) {
    constexpr size_t kExtension = 3;  // compared characters: whatever follows them is ignored
    const size_t dot = fileName.rfind('.');
    if (dot == std::string::npos || dot == 0) return false;
    const std::string extension = fileName.substr(dot + 1, kExtension);
    return StrCmpI(extension.c_str(), "lod") == 0 || StrCmpI(extension.c_str(), "pac") == 0;
}

int LodSet::AddPackFolder(const std::string& folder) {
    int opened = 0;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type;
        if (it->is_directory(type) || type) continue;
        std::string name;
        try {
            name = it->path().filename().string();
        } catch (const std::system_error&) {
            continue;  // not in the system's code page
        }
        if (!IsPackArchiveName(name)) continue;
        if (kFirstPackArchive + PackArchives() >= kArchiveLimit) break;
        const std::string* path = looseArchive ? looseArchive(name.c_str()) : nullptr;
        auto archive = std::make_unique<LodArchive>();
        if (!path || !archive->Open(*path)) continue;
        packs_.push_back(std::move(archive));
        ++opened;
    }
    return opened;
}

int LodSet::Find(int mode, LodList list, const char* name, int* entry) const {
    if (list != LodList::Mixed)
        for (int i = PackArchives() - 1; i >= 0; --i)
            if (const int idx = packs_[size_t(i)]->FindIndex(name); idx >= 0) {
                if (entry) *entry = idx;
                mod::NoteChange("H3.LodTable: a pack's archive");
                return kFirstPackArchive + i;
            }
    const List& l = kLists[mode][int(list)];
    for (int i = 0; i < l.count; ++i) {
        const LodArchive& lod = lods_[l.items[i]];
        // FindFileInLod (0x4fae20): an archive that did not open finds nothing.
        if (!lod.IsOpen()) continue;
        // Inlined here: LODFile::pointAt GOG 0x4faa70 (its lookup; the seek is the reader's ReadRaw / ReadStream)
        int idx = lod.FindIndex(name);
        if (idx >= 0) {
            if (entry) *entry = idx;
            return l.items[i];
        }
    }
    return -1;
}

int LodSet::SelectMode(const std::string& gameDir, int current) {
    static const char* const kFiles[] = {"h3blade.exe", "data\\h3ab_bmp.lod", "data\\h3ab_spr.lod", "data\\h3ab_ahd.snd",
                                         "data\\h3ab_ahd.vid"};
    const std::string base = (!gameDir.empty() && gameDir.back() == '\\') ? gameDir : gameDir + '\\';
    for (const char* f : kFiles) {
        std::error_code ec;
        if (!std::filesystem::exists(std::filesystem::path(base + f), ec)) return current;
    }
    return 3;
}

bool LodSet::OpenArchives(const std::string& resourcePath, int mode, bool openSprites, bool openBitmaps,
                          int* errorCode, const std::function<bool(int, const std::string&)>& open) {
    // {flag, list, the archive whose failure means "Files from Heroes III are missing"}
    const struct {
        bool on;
        LodList list;
        int required;
    } kPasses[] = {{openSprites, LodList::Sprites, 1}, {openBitmaps, LodList::Bitmaps, 0}};
    for (const auto& pass : kPasses) {
        if (!pass.on) continue;
        const List& l = kLists[mode][int(pass.list)];
        for (int i = 0; i < l.count; ++i) {
            const int index = l.items[i];
            if (!open(index, resourcePath + kFileNames[index])) {
                // HD.Fix.LodNotFoundExeptionOff: the throw for an archive that is not the required one (0x55a5e6,
                // 0x55a6a1) does nothing, the walk goes on; the required one's throw stays.
                if (index != pass.required && mod::Current().hd.lodNotFoundOff) {
                    mod::NoteChange("HD.Fix.LodNotFoundExeptionOff");
                    continue;
                }
                if (errorCode) *errorCode = index == pass.required ? 1 : 0;
                return false;
            }
        }
    }
    return true;
}

bool LodSet::OpenArchives(const std::string& resourcePath, int mode, bool openSprites, bool openBitmaps,
                          int* errorCode) {
    return OpenArchives(resourcePath, mode, openSprites, openBitmaps, errorCode,
                        [this](int index, const std::string& path) {
                            const std::string* loose = looseArchive ? looseArchive(kFileNames[index]) : nullptr;
                            if (loose) return lods_[index].Open(*loose);
                            return lods_[index].Open(pathOverride[index].empty() ? path : pathOverride[index]);
                        });
}

}  // namespace h3::res
