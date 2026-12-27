#include "h3/res/vid.h"

#include <cstring>
#include <utility>

#include "h3/core/text.h"

namespace h3::res {

// deleteAnimHeaders GOG 0x598440 (the entry arrays, freed with the archive) and the file handles videoShutDown GOG
// 0x597c70 closes (h3/av/video: VideoHost::CloseVideoArchives).
VidArchive::~VidArchive() {
    if (file_) std::fclose(file_);
}

bool VidArchive::Open(const std::string& path) {
    if (file_) std::fclose(file_);
    file_ = std::fopen(path.c_str(), "rb");
    entries_.clear();
    fileSize_ = 0;
    path_.clear();
    if (!file_) return false;
    path_ = path;
    if (_fseeki64(file_, 0, SEEK_END) == 0) fileSize_ = uint64_t(_ftelli64(file_));
    std::fseek(file_, 0, SEEK_SET);
    uint32_t count = 0;  // ReadFile into a u32 from BSS: with a short file - whatever was read
    const size_t got = std::fread(&count, 1, 4, file_);
    if (got < 4) count &= (1u << (8 * got)) - 1;
    if (count == 0) return true;
    std::vector<VidEntry> e(count);
    e.resize(std::fread(e.data(), sizeof(VidEntry), count, file_));
    entries_ = std::move(e);
    return true;
}

bool VidArchive::Range(size_t index, uint64_t& begin, uint64_t& end) const {
    if (index >= entries_.size()) return false;
    begin = entries_[index].offset;
    end = index + 1 < entries_.size() ? entries_[index + 1].offset : fileSize_;
    return true;
}

bool VideoSet::Open(const std::string& gameDir, int mode) {
    const std::string base = gameDir.empty() || gameDir.back() == '\\' || gameDir.back() == '/' ? gameDir : gameDir + '\\';
    if ((mode == 1 || mode == 3) && !slots_[2].Open(base + "data\\h3ab_ahd.vid")) return false;
    return slots_[1].Open(base + "data\\Video.vid");
}

std::string VideoSet::DiscFallbackPath(const std::string& gameDir) {
    const std::string base =
        gameDir.empty() || gameDir.back() == '\\' || gameDir.back() == '/' ? gameDir : gameDir + '\\';
    for (const char* rel : {"_HD3_Data\\CD Data\\heroes3.vid", "_HD3_Data\\CD Data\\heroes3\\data\\heroes3.vid", "_HD3_Data\\CD Data\\data\\heroes3.vid",
                            "data\\heroes3.vid"}) {
        const std::string path = base + rel;
        if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
            std::fclose(f);
            return path;
        }
    }
    return {};
}

bool VideoSet::Find(int mode, const char* name, const char* ext, VidHit& hit) const {
    const size_t len = std::strlen(name) + std::strlen(ext);
    if (len >= 40) return false;
    char key[40];
    std::strcpy(key, name);
    std::strcat(key, ext);
    auto search = [&](int slot) {
        const std::vector<VidEntry>& es = slots_[slot].Entries();
        for (size_t j = 0; j < es.size(); ++j) {
            char n[sizeof(es[j].name) + 1] = {};
            std::memcpy(n, es[j].name, sizeof(es[j].name));
            if (StrCmpI(n, key) == 0) {
                hit = {slot, j, es[j].offset};
                return true;
            }
        }
        return false;
    };
    if (mode == 1 && search(2)) return true;
    if (search(1)) return true;
    if (slots_[0].IsOpen() && search(0)) return true;
    if (mode == 3 && search(2)) return true;
    return false;
}

}  // namespace h3::res
