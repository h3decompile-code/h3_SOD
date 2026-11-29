#pragma once
// Writing gzip like gzopen(path, "w...")/gzwrite/gzclose of zlib 1.1.3 (__fastcall in the game; ENG (RUS): gz_open
// 0x6067f0 (0x605890), gzwrite 0x606ef0 (0x605f90), do_flush 0x606f80 (0x606020), gzclose 0x607080 (0x606120),
// putLong 0x6070d0 (0x606170), destroy 0x606c00 (0x605ca0)). The game writes through TGzFile (constructor 0x4d6eb0 =
// gzopen(name, mode) or TOpenFailure, write 0x4d7000 = gzwrite, destructor 0x4d6fc0 = gzclose):
//   game::saveGame 0x4beb60 - mode "wb6+", or "wb0+" (level 0, stored blocks) when its fourth argument is false: the
//   multiplayer "orig.dat"; game::transmitSaveGame and TRandomMapRequest::generate - "wb6" (data\diff.dat, maps).
// Output: the header 1f 8b 08 00 00000000 00 0b (fprintf "%c" x 10, OS_CODE 0x0b = WIN32), raw deflate (deflateInit2
// with windowBits -15, memLevel 8, level and strategy from the mode; see deflate.h), then CRC-32 and ISIZE
// (total_in), LSB first (fputc). The compressed data leave in 16 KiB fwrite chunks (Z_BUFSIZE).
// 1.1.3 quirks, ported literally:
//   - the mode: 'w' or 'a' - write ('r' after them makes it a read mode - not handled here, see GzReader), a digit -
//     the level (default 6), 'f' - Z_FILTERED, 'h' - Z_HUFFMAN_ONLY, every other character goes to fopen ("wb6+" ->
//     "wb+"); without 'b' the CRT opens the file in text mode and expands 0x0a into 0d 0a (OpenMemory does not);
//   - gzwrite feeds deflate with Z_NO_FLUSH and adds the whole len to the CRC even when deflate stopped early;
//     gzwrite(nullptr, 0) resets the CRC to 0 (crc32 returns 0 for a NULL buffer) - so the game's saves store the
//     CRC of only the data after the last write with a NULL buffer (most likely an empty vector: VC6's begin() is
//     NULL), and 1.1.3's own gzread reports a CRC error at their end; the same writes give the same trailer here;
//   - gzclose: do_flush(Z_FINISH); on its error the trailer is not written; the result is that of destroy (deflateEnd,
//     fclose -> Z_ERRNO, a negative z_err wins).
// The bytes depend on the sequence of gzwrite lengths only at level 0 (a stored block is cut when strstart -
// block_start reaches MAX_DIST, so the cuts follow the input chunks); at levels 1..9 deflate processes a position only
// with full lookahead until the final flush, and the stream is the same for any split (checked on the saves).
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "h3/res/deflate.h"

namespace h3::res {

class GzWriter {
public:
    GzWriter() = default;
    ~GzWriter();  // gzclose if still open (as TGzFile's destructor)
    GzWriter(const GzWriter&) = delete;
    GzWriter& operator=(const GzWriter&) = delete;

    // gzopen(path, mode) for writing. false - NULL in zlib: no write mode, or fopen failed.
    bool Open(const std::string& path, const char* mode);
    // The same, the output goes to Data() (as if the file were opened in binary mode).
    bool OpenMemory(const char* mode);
    bool IsOpen() const { return open_; }

    // gzwrite: the number of bytes consumed (less than len if deflate or fwrite failed); -2 if not open.
    int Write(const void* buf, unsigned len);
    // gzclose: 0 or a zlib error code (-1 - I/O error); -2 if not open.
    int Close();

    const std::vector<uint8_t>& Data() const { return mem_; }

private:
    static constexpr unsigned kBufSize = 16384;  // Z_BUFSIZE

    bool OpenImpl(const char* path, const char* mode);
    size_t Put(const uint8_t* p, size_t n);  // fwrite or append
    int DoFlush(int flush);
    void PutLong(uint32_t x);
    int Destroy();

    zlib::Stream stream_;
    int z_err_ = 0;
    std::FILE* file_ = nullptr;
    bool memory_ = false;
    bool open_ = false;
    std::vector<uint8_t> outbuf_;
    uint32_t crc_ = 0;
    char mode_ = 0;
    std::vector<uint8_t> mem_;
};

}  // namespace h3::res
