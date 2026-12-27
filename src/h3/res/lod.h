#pragma once
// The game's LOD archive (H3bitmap.lod, H3sprite.lod). Reference in Heroes3.exe (RUS):
//   H3Lod::Load 0x4fac50          - 0x5c-byte header, then count entries of 0x20 bytes each;
//   binary search 0x4faa10         - StrCmpI, on a range of < 5 entries - linear scan (see FindIndex);
//   H3Lod::FindFileInLod 0x4fae20, H3Lod::LoadFileFromLod 0x4fa9c0.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace h3::res {

#pragma pack(push, 1)
struct LodHeader {          // 0x5c bytes, read as a whole (H3Lod +0x11c)
    char magic[4];          // "LOD\0"
    uint32_t type;          // 200 for H3bitmap/H3sprite (the H3Lod constructor sets 500 before loading)
    uint32_t count;         // number of entries
    uint8_t reserved[80];
};
struct LodEntry {           // 0x20 bytes
    char name[16];          // name with NUL; there may be garbage after the NUL
    uint32_t offset;        // data offset from the file start
    uint32_t size;          // size of the decompressed data
    uint32_t type;          // resource type (16 - PCX, 2 - TXT, 64..79 - DEF etc.)
    uint32_t packedSize;    // 0 - data not compressed, otherwise size of the zlib stream
};
#pragma pack(pop)
static_assert(sizeof(LodHeader) == 0x5c, "LodHeader");
static_assert(sizeof(LodEntry) == 0x20, "LodEntry");

class LodArchive {
public:
    // LODFile::LODFile GOG 0x4fa780: closed, no entries.
    LodArchive() = default;
    // LODFile::~LODFile GOG 0x4fa800: clear().
    ~LodArchive();
    LodArchive(const LodArchive&) = delete;
    LodArchive& operator=(const LodArchive&) = delete;

    // Like H3Lod::Load: true on success. The original has no format checks - neither does this.
    bool Open(const std::string& path);
    void Close();
    bool IsOpen() const { return file_ != nullptr; }

    const LodHeader& Header() const { return header_; }
    const std::vector<LodEntry>& Entries() const { return entries_; }

    // LODFile::getItemIndex GOG 0x4fa610: the entry index by name or -1 (a closed archive has no entries).
    int FindIndex(const char* name) const;
    // LODFile::Find GOG 0x4fa660 over [lo, hi) (RUS 0x4faa10).
    static int FindIndex(const LodEntry* entries, uint32_t lo, uint32_t hi, const char* name);

    // Raw entry data (as stored in the file: packedSize bytes if compressed, otherwise size).
    bool ReadRaw(int index, std::vector<uint8_t>& out) const;
    // Decompressed data (size bytes). false on a read or decompression error.
    bool Read(int index, std::vector<uint8_t>& out) const;
    // LODFile::read GOG 0x4fab20 of count bytes after pointAt, as ReadFromBitmapResource's reads take them: an
    // uncompressed entry is fread from the archive at its offset, so past a short entry the bytes that follow it in
    // the file come in (GF-IO13-B5: an object's .msk). false where the original's read is not deterministic: a
    // compressed entry shorter than count (memcpy past the inflated buffer) and a read past the file's end (fread
    // leaves the rest of the destination as it was).
    bool ReadStream(int index, size_t count, std::vector<uint8_t>& out) const;

private:
    std::FILE* file_ = nullptr;
    std::string path_;
    // LODFile's constructor GOG 0x4fa780 writes "LOD", 500 and zeroes; open reads over it (a short read leaves the
    // rest, also what an earlier open read: clear() does not reset the header).
    LodHeader header_{{'L', 'O', 'D', 0}, 500, 0, {}};
    std::vector<LodEntry> entries_;
};

}  // namespace h3::res
