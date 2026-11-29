#pragma once
// zlib stream decompression (RFC 1950 + RFC 1951). In the game: static zlib 1.1.3, call to uncompress() (0x606240).
#include <cstddef>
#include <cstdint>

namespace h3::res {

// Codes as in zlib: Z_OK = 0, Z_MEM_ERROR = -4, Z_DATA_ERROR = -3, Z_BUF_ERROR = -5.
enum class InflateStatus : int { Ok = 0, DataError = -3, MemError = -4, BufError = -5 };

// Analogue of uncompress(dest, &destLen, source, sourceLen): decompresses a whole zlib stream.
// destLen on input is the capacity of dest, on output the number of bytes written.
// BufError - not enough room in dest or the input was truncated; DataError - corrupt data or wrong Adler-32.
InflateStatus Uncompress(uint8_t* dest, size_t* destLen, const uint8_t* source, size_t sourceLen);

// Raw deflate (RFC 1951, no header and checksum) up to the end of the last block. consumed - how many input bytes
// the stream took (the rest of the last byte is discarded). BufError - not enough room in dest or the input was
// truncated (inputEnded = true - it was the input).
InflateStatus InflateRaw(uint8_t* dest, size_t* destLen, const uint8_t* source, size_t sourceLen, size_t* consumed,
                         bool* inputEnded = nullptr);

// CRC-32 (zlib crc32, polynomial 0xEDB88320): continues from crc.
uint32_t Crc32(const uint8_t* p, size_t n, uint32_t crc = 0);

}  // namespace h3::res
