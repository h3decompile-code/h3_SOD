#include "h3/res/lodset.h"

#include <filesystem>
#include <system_error>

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
    for (int i = 0; i < kLodCount; ++i) lods_[i].Open(dataDir + "/" + kFileNames[i]);
}

int LodSet::ListSize(int mode, LodList list) { return kLists[mode][int(list)].count; }
int LodSet::ListItem(int mode, LodList list, int i) { return kLists[mode][int(list)].items[i]; }

int LodSet::Find(int mode, LodList list, const char* name, int* entry) const {
    const List& l = kLists[mode][int(list)];
    for (int i = 0; i < l.count; ++i) {
        const LodArchive& lod = lods_[l.items[i]];
        // FindFileInLod (0x4fae20): an archive that did not open finds nothing.
        if (!lod.IsOpen()) continue;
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
                            return lods_[index].Open(pathOverride[index].empty() ? path : pathOverride[index]);
                        });
}

}  // namespace h3::res
