#pragma once
// Read primitives of .h3m scenario maps. Reference: ENG SoD 3.2 HD (RUS in parentheses); spec — re/notes/h3m.md §1.
//   TAbstractFile: vtable {[0] scalar deleting destructor, [1] int read(void*, int)}; TGzFile::read 0x4d6fe0 (0x4d6cf0)
//   passes gzread's result through (count, 0 at the end, -1 on a stream error, sticky).
//   NewSMapHeader::readString 0x4c5cd0 (0x4c5dd0), readLengthPrefixedString 0x4858b0 (0x485f00).
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "h3/res/gzip.h"

namespace h3::map {

// Same vtable shape as the game's TAbstractFile for slots 0 and 1 (MSVC x86), so a MapFile can also be handed to the
// original code in the diff-test stand.
class MapFile {
public:
    virtual ~MapFile() = default;
    // gzread semantics: bytes read (fewer than n — end of data), 0 — end, -1 — stream error.
    virtual int Read(void* buf, int n) = 0;
};

// A map file through our zlib 1.1.3 gzread port.
class GzMapFile : public MapFile {
public:
    bool Open(const std::string& path) { return gz_.Open(path); }
    void OpenMemory(const uint8_t* data, size_t len) { gz_.OpenMemory(data, len); }
    int Read(void* buf, int n) override { return gz_.Read(buf, unsigned(n)); }

private:
    res::GzReader gz_;
};

// Uncompressed bytes in memory with an optional stream error at a byte offset: a read that reaches failAt returns the
// bytes before it (if any), every later read returns -1 (like gzread after a corrupt deflate block).
class MemoryMapFile : public MapFile {
public:
    explicit MemoryMapFile(std::vector<uint8_t> data, size_t failAt = SIZE_MAX) : data_(std::move(data)), failAt_(failAt) {}
    int Read(void* buf, int n) override;
    size_t Position() const { return pos_; }
    void Seek(size_t pos) { pos_ = pos; }  // the error state stays as it is

private:
    std::vector<uint8_t> data_;
    size_t failAt_;
    size_t pos_ = 0;
    bool failed_ = false;
};

// readString: u32 len (unsigned check: -1 from gzread passes as success, and then len is uninitialized stack garbage —
// here that case returns -1 and sets *undefinedLen). len <= 0 or len >= 0xFFFF (signed): the string is cleared and len
// is returned WITHOUT reading the bytes (the file then desyncs). Otherwise len bytes are read (signed check: a short read
// or -1 → -1, the buffer leaks, the string is untouched) and the string gets everything up to the first '\0'.
int ReadString(MapFile& f, std::string& s, bool* undefinedLen = nullptr);

// readLengthPrefixedString: u32 len (zeroed first, the read is not checked), then len bytes in chunks of <= 0x200 into
// a stack buffer, copied without checking the reads (on a short read the original copies stale stack bytes — here
// zeros; not comparable). The string length is len, embedded '\0' are kept. false: len == 0xFFFFFFFF (std::_Xlen,
// length_error) or len larger than limit (the original's allocation would throw bad_alloc or read garbage).
bool ReadLengthPrefixedString(MapFile& f, std::string& out, uint32_t limit = 0x10000000);

}  // namespace h3::map
