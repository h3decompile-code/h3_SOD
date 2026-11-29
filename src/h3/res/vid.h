#pragma once
// .vid video archives. Reference: ENG SoD 3.2 HD (RUS in parentheses): loadAnimHeaders 0x598510 (0x5986a0) opens the
// archives, lookup - openSmackerTrack 0x598a90 (0x598c20, extension ".smk") and BinkManager::getBinkFilePtr 0x44d270
// (0x44db40, ".bik"): the found entry is handed to the Smack/Bink library as a file handle set to the entry start.
// RUS has no game-disc archive: its loadAnimHeaders opens an empty path instead of getDriveArchivePath.
// Slots: 0 - the archive on the game disc (getDriveArchivePath; not supported), 1 - data\Video.vid,
// 2 - data\h3ab_ahd.vid (opened only in modes 1 and 3).
// Format: u32 count, then count entries of 0x2c bytes {char name[40] - name with extension; u32 offset}. There is no
// entry size: the library reads the stream itself (for our own decoders - up to the next offset or the end of file).
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace h3::res {

struct VidEntry {
    char name[40];
    uint32_t offset;
};
static_assert(sizeof(VidEntry) == 0x2c, "VidEntry");

class VidArchive {
public:
    VidArchive() = default;
    ~VidArchive();
    VidArchive(const VidArchive&) = delete;
    VidArchive& operator=(const VidArchive&) = delete;

    // false - no file. A short file is not an error: in the original ReadFile simply reads less (the counter from BSS
    // is 0, unread entries are H3Malloc garbage; here they are absent).
    bool Open(const std::string& path);
    bool IsOpen() const { return file_ != nullptr; }
    const std::vector<VidEntry>& Entries() const { return entries_; }
    uint64_t FileSize() const { return fileSize_; }
    // Entry bounds for our own decoders: [offset, next offset or end of file).
    bool Range(size_t index, uint64_t& begin, uint64_t& end) const;

private:
    std::FILE* file_ = nullptr;
    uint64_t fileSize_ = 0;
    std::vector<VidEntry> entries_;
};

struct VidHit {
    int slot = -1;
    size_t index = 0;
    uint32_t offset = 0;
};

class VideoSet {
public:
    static constexpr int kSlots = 3;
    // loadAnimHeaders GOG 0x598210: (modes 1, 3) data\h3ab_ahd.vid - no file: message box and false; then
    // data\Video.vid - missing: message box and false. Paths are relative to the game directory.
    bool Open(const std::string& gameDir, int mode);
    // The game disc's archive (slot 0; loadAnimHeaders opens it from getDriveArchivePath): h3_game has no disc, the
    // diff tests open a crafted one.
    bool OpenDisc(const std::string& path) { return slots_[0].Open(path); }
    const VidArchive& Slot(int i) const { return slots_[i]; }
    // Lookup of a name with extension (name + ext are copied into char[40]; longer than 39 - overflow in the original,
    // here false): mode 1 - h3ab_ahd.vid first; then Video.vid; then the disc archive; mode 3 - h3ab_ahd.vid last.
    // Inside an archive - linearly, _strcmpi; the first matching entry.
    bool Find(int mode, const char* name, const char* ext, VidHit& hit) const;

private:
    VidArchive slots_[kSlots];
};

}  // namespace h3::res
