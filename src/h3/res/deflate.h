#pragma once
// Compression side of the zlib 1.1.3 copy linked into the game (static, __fastcall; deflate.c + trees.c + adler32.c +
// compress.c), ported literally from the instructions. Users in the game: gzopen/gzwrite/gzclose (saved games, see
// gzip_writer.h) and compress2 (multiplayer messages, CDPlayHeroes::compressMsg ENG 0x5536b0, level 6).
// Addresses ENG (RUS): deflateInit_ 0x604df0 (0x603e90), deflateInit2_ 0x604e10 (0x603eb0), deflateReset 0x605010
// (0x6040b0), deflate 0x605080 (0x604120), deflateEnd 0x6053d0 (0x604470), deflate_stored 0x605500 (0x6045a0),
// fill_window 0x605650 (0x6046f0), deflate_fast 0x6057e0 (0x604880), longest_match 0x605b10 (0x604bb0), deflate_slow
// 0x605c80 (0x604d20), adler32 0x607260 (0x606300), compress2 0x607100 (0x6061a0), _tr_init 0x607390 (0x606430),
// _tr_flush_block 0x607780 (0x606820). The code of both builds is identical.
// Build options as the instructions show them: not FASTEST (both deflate_fast and deflate_slow), no UNALIGNED_OK
// (byte compares in longest_match), the trees.h tables are precomputed (tr_static_init is an empty function), the
// inline _tr_tally_lit/_tr_tally_dist macros (no TRUNCATE_BLOCK heuristic, `matches` is never counted),
// compressed_len/bits_sent only under DEBUG (absent: the state is 0x16b8 bytes), MAX_MEM_LEVEL 9, MAX_WBITS 15,
// TOO_FAR 4096, the configuration table of stock 1.1.3. Memory comes from calloc (zcalloc), so the window, prev, head
// and the pending buffer start zeroed - the port zeroes them too (matches may run into stale window bytes past the
// input; their contents must be the same).
// Not reproduced: windowBits 8 (1.1.3 accepts it, but MAX_DIST underflows and the code reads and writes outside the
// window - undefined behaviour, fixed in 1.1.4 by rejecting 8); allocation failures (Z_MEM_ERROR paths); the heap
// overflow of CVE-2018-25032 (memLevel 1 with many long distant matches): the pending buffer gets slack instead, see
// kPendingSlack in deflate.cpp.
#include <cstddef>
#include <cstdint>

namespace h3::res::zlib {

// Return codes, flush values, strategies (zlib.h 1.1.3).
constexpr int kOk = 0, kStreamEnd = 1, kNeedDict = 2, kErrno = -1, kStreamError = -2, kDataError = -3, kMemError = -4,
              kBufError = -5, kVersionError = -6;
constexpr int kNoFlush = 0, kPartialFlush = 1, kSyncFlush = 2, kFullFlush = 3, kFinish = 4;
constexpr int kDefaultStrategy = 0, kFiltered = 1, kHuffmanOnly = 2;
constexpr int kBinary = 0, kAscii = 1, kUnknown = 2;
constexpr int kDeflated = 8;
constexpr int kDefaultCompression = -1;
constexpr int kMaxWbits = 15, kDefMemLevel = 8;

struct DeflateState;

// z_stream without the allocator fields (the port allocates with new; the game uses calloc/free).
struct Stream {
    const uint8_t* next_in = nullptr;  // next input byte
    unsigned avail_in = 0;             // number of bytes available at next_in
    uint32_t total_in = 0;             // total number of input bytes read so far
    uint8_t* next_out = nullptr;       // next output byte
    unsigned avail_out = 0;            // remaining free space at next_out
    uint32_t total_out = 0;            // total number of bytes output so far
    const char* msg = nullptr;         // last error message (z_errmsg strings), nullptr if none
    DeflateState* state = nullptr;
    int data_type = 0;                 // set to kUnknown by deflateReset; 1.1.3 deflate never updates it
    uint32_t adler = 0;                // Adler-32 of the input read so far (zlib wrapper only)
};

// deflateInit2_ (version and stream_size checks of the original are not needed here). windowBits < 0 - raw deflate
// without the zlib header and trailer (the gzip writer uses -15).
int DeflateInit2(Stream* strm, int level, int method, int windowBits, int memLevel, int strategy);
// deflateInit_: DeflateInit2(strm, level, kDeflated, kMaxWbits, kDefMemLevel, kDefaultStrategy).
int DeflateInit(Stream* strm, int level);
int DeflateReset(Stream* strm);
int Deflate(Stream* strm, int flush);
int DeflateEnd(Stream* strm);

// compress2(dest, &destLen, source, sourceLen, level): one Z_FINISH call; a too small dest - kBufError.
int Compress2(uint8_t* dest, uint32_t* destLen, const uint8_t* source, uint32_t sourceLen, int level);

// adler32(adler, buf, len); buf == nullptr returns 1 (the initial value).
uint32_t Adler32(uint32_t adler, const uint8_t* buf, unsigned len);

// The static data of deflate.c/trees.c (for the diff test against the image's .rdata).
struct Config {
    uint16_t good_length;  // reduce lazy search above this match length
    uint16_t max_lazy;     // do not perform lazy search above this match length
    uint16_t nice_length;  // quit search above this match length
    uint16_t max_chain;
};
const Config& Configuration(int level);  // levels 0..9; 0 - deflate_stored, 1..3 - deflate_fast, 4..9 - deflate_slow

// ct_data: a Huffman tree node. fc - frequency count, or the bit string once the codes are generated; dl - the
// father node while the tree is built, then the length of the bit string.
struct CtData {
    uint16_t fc;
    uint16_t dl;
};

struct TreeTables {
    CtData static_ltree[288];       // {code, len} of the fixed literal/length tree
    CtData static_dtree[30];        // {code, len} of the fixed distance tree
    uint8_t dist_code[512];         // distance -> code: [dist] for dist < 256, [256 + (dist >> 7)] otherwise
    uint8_t length_code[256];       // match length - 3 -> code
    int32_t base_length[29];        // first normalized length for each code
    int32_t base_dist[30];          // first normalized distance for each code
    int32_t extra_lbits[29];
    int32_t extra_dbits[30];
    int32_t extra_blbits[19];
    uint8_t bl_order[19];
};
const TreeTables& StaticTables();

}  // namespace h3::res::zlib
