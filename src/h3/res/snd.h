#pragma once
// .snd sound archives. Reference: ENG SoD 3.2 HD (RUS in parentheses per eng_rus_map): loadSoundHeaders 0x5987a0
// (opening), ResourceManager::GetSoundFile 0x55c340 (lookup and reading), slot table 0x69e538 (filled by the C++
// initializer 0x5594f0): slot 0 - the archive on the game disc (path built by getDriveArchivePath 0x598000; not
// supported), slot 1 - data\heroes3.snd, slot 2 - data\h3ab_ahd.snd (opened only in modes 1 and 3).
// Format: u32 count, then count entries of 0x30 bytes {char name[40] - name without extension; u32 offset; u32 size}.
// Lookup: everything from the first dot is cut off the name; slots follow the mode's mixed list (LodList::Mixed: in
// mode 3 it is [1, 0], so h3ab_ahd.snd is opened but not searched), inside - linearly, _strcmpi.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace h3::res {

struct SndEntry {
    char name[40];
    uint32_t offset;
    uint32_t size;
};
static_assert(sizeof(SndEntry) == 0x30, "SndEntry");

class SndArchive {
public:
    SndArchive() = default;
    ~SndArchive();
    SndArchive(const SndArchive&) = delete;
    SndArchive& operator=(const SndArchive&) = delete;

    bool Open(const std::string& path);  // false - no file (the directory is then empty)
    bool IsOpen() const { return file_ != nullptr; }
    const std::vector<SndEntry>& Entries() const { return entries_; }
    // Entry data: size bytes from offset (if the file is too short the missing part is zeros; the original leaves
    // garbage).
    bool Read(size_t index, std::vector<uint8_t>& out) const;

private:
    std::FILE* file_ = nullptr;
    std::vector<SndEntry> entries_;
};

class SoundSet {
public:
    static constexpr int kSlots = 3;
    // loadSoundHeaders GOG 0x5984a0: game directory + data\heroes3.snd and (modes 1, 3) data\h3ab_ahd.snd. false - no
    // heroes3.snd, or (modes 1, 3) no h3ab_ahd.snd (the original shows a message box and does not start).
    // not ported: getDriveArchivePath GOG 0x597d00 - the CD drive's heroes3.snd (platform: the disc's drive from the
    // registry); the caller opens a disc archive with OpenDisc (h3_game has none).
    bool Open(const std::string& gameDir, int mode);
    // Slot 0: loadSoundHeaders' third archive, getDriveArchivePath's name with ".snd" (opened when the file exists;
    // h3_game has no disc, the diff tests open a crafted one).
    bool OpenDisc(const std::string& path) { return slots_[0].Open(path); }
    // HD's stand-in for the disc, as VideoSet::DiscFallbackPath: <game>\_HD3_Data\CD Data\heroes3.snd (its CreateFileA
    // hook, HD_SOD 0x010141a0, when the drive's file does not open); empty - none.
    static std::string DiscFallbackPath(const std::string& gameDir);
    const SndArchive& Slot(int i) const { return slots_[i]; }
    // GetSoundFile GOG 0x55c130.
    bool Find(int mode, const char* name, std::vector<uint8_t>& out) const;

private:
    SndArchive slots_[kSlots];
};

}  // namespace h3::res
