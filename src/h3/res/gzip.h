#pragma once
// Reading gzip like gzopen/gzread/gzclose of zlib 1.1.3 (__fastcall in the game; ENG 0x6067e0/0x606cb0/0x607080,
// RUS 0x605880/0x605d50/0x606120). Maps (.h3m) and saved games are read this way.
// gzio.c's reading side ported literally over the game's inflate (h3/res/zinflate.h): the file is fread in 16384-byte
// pieces (Z_BUFSIZE), check_header skips the gzip header, gzread inflates (Z_NO_FLUSH) into the caller's buffer.
// What follows from it:
//   - a file without the 1f 8b signature is read "transparently", as is;
//   - after a gzip member CRC-32 is checked (ISIZE is read but not compared); the next member is check_header again:
//     another gzip is concatenated, and any other remaining bytes are returned as is;
//   - method other than 8 or reserved flag bits - error; FEXTRA/FNAME/FCOMMENT/FHCRC are skipped;
//   - truncation inside the compressed stream is a normal end (gzread returns 0), truncation in the header or
//     trailer is an error;
//   - on error gzread first returns what it already decompressed in that call, then -1; how much comes out before a
//     corrupt spot is zlib's (its window runs ahead of the output).
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "h3/res/zinflate.h"

namespace h3::res {

class GzReader {
public:
    GzReader() = default;
    ~GzReader();
    GzReader(const GzReader&) = delete;
    GzReader& operator=(const GzReader&) = delete;

    // gzopen(path, "rb"): false - the file did not open (NULL in zlib). Format errors show up in Read.
    bool Open(const std::string& path);
    void OpenMemory(const uint8_t* data, size_t len);

    // gzread: number of bytes read (less than len - end), 0 - end, -1 - error (after returning the decompressed data).
    int Read(void* buf, unsigned len);

    // All contents and the outcome (for tests and whole-file reading): a separate gzread of 64K pieces to the end.
    const std::vector<uint8_t>& Data() const;
    bool HasError() const;

private:
    void OpenStream();             // gz_open's reading setup and check_header
    size_t FRead(uint8_t* dst, size_t n);
    int GetByte();            // get_byte
    void CheckHeader();       // check_header
    uint32_t GetLong();       // getLong
    void Drain() const;

    struct CloseFile {
        void operator()(std::FILE* f) const { std::fclose(f); }
    };
    std::unique_ptr<std::FILE, CloseFile> disk_;  // Open: fread in pieces as gzread goes on (the lists of saves and
                                                  // maps read the beginning of each file only)
    std::string path_;                            // Open's, for Data()
    std::vector<uint8_t> file_;                   // OpenMemory: the file's bytes
    size_t filePos_ = 0;
    std::vector<uint8_t> inbuf_;
    zlib::InflateStream stream_;
    bool inflateOpen_ = false;
    int zErr_ = 0;
    bool zEof_ = false;
    uint32_t crc_ = 0;
    bool transparent_ = false;
    mutable bool drained_ = false;
    mutable bool error_ = false;
    mutable std::vector<uint8_t> data_;
};

}  // namespace h3::res
