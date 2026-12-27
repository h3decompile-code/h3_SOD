#include "h3/res/snd.h"

#include <cstring>

#include "h3/core/text.h"
#include "h3/res/lodset.h"

namespace h3::res {

// deleteSoundHeaders GOG 0x5986e0: each archive's file closed and its entries freed.
SndArchive::~SndArchive() {
    if (file_) std::fclose(file_);
}

bool SndArchive::Open(const std::string& path) {
    if (file_) std::fclose(file_);
    file_ = std::fopen(path.c_str(), "rb");
    entries_.clear();
    if (!file_) return false;
    uint32_t count = 0;
    if (std::fread(&count, 4, 1, file_) != 1) return true;
    // The original reads count*0x30 bytes without a check; if the file is too short, the entries stay uninitialized.
    std::vector<SndEntry> e(count);
    const size_t got = count ? std::fread(e.data(), sizeof(SndEntry), count, file_) : 0;
    e.resize(got);
    entries_ = std::move(e);
    return true;
}

bool SndArchive::Read(size_t index, std::vector<uint8_t>& out) const {
    if (!file_ || index >= entries_.size()) return false;
    const SndEntry& e = entries_[index];
    out.assign(e.size, 0);
    if (std::fseek(file_, long(e.offset), SEEK_SET) != 0) return true;
    if (e.size) std::fread(out.data(), 1, e.size, file_);
    return true;
}

bool SoundSet::Open(const std::string& gameDir, int mode) {
    const std::string base = gameDir.empty() || gameDir.back() == '\\' || gameDir.back() == '/' ? gameDir : gameDir + '\\';
    if (!slots_[1].Open(base + "data\\heroes3.snd")) return false;
    // A missing h3ab_ahd.snd in modes 1 and 3 is the same error as a missing heroes3.snd (the message box and 0;
    // Diff_SoundArchiveFiles).
    if ((mode == 1 || mode == 3) && !slots_[2].Open(base + "data\\h3ab_ahd.snd")) return false;
    return true;
}

std::string SoundSet::DiscFallbackPath(const std::string& gameDir) {
    const std::string base = gameDir.empty() || gameDir.back() == '\\' || gameDir.back() == '/' ? gameDir : gameDir + '\\';
    const std::string path = base + "_HD3_Data\\CD Data\\heroes3.snd";
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return {};
    std::fclose(f);
    return path;
}

bool SoundSet::Find(int mode, const char* name, std::vector<uint8_t>& out) const {
    std::string key = name;
    const size_t dot = key.find('.');
    if (dot != std::string::npos) key.erase(dot);
    for (int i = 0; i < LodSet::ListSize(mode, LodList::Mixed); ++i) {
        const int slot = LodSet::ListItem(mode, LodList::Mixed, i);
        if (slot < 0 || slot >= kSlots) continue;
        const std::vector<SndEntry>& es = slots_[slot].Entries();
        for (size_t j = 0; j < es.size(); ++j) {
            char n[sizeof(es[j].name) + 1] = {};
            std::memcpy(n, es[j].name, sizeof(es[j].name));
            if (StrCmpI(n, key.c_str()) == 0) return slots_[slot].Read(j, out);
        }
    }
    return false;
}

}  // namespace h3::res
