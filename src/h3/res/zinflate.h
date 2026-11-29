#pragma once
// Decompression side of the zlib 1.1.3 copy linked into the game (static, __fastcall; inflate.c + infblock.c +
// infcodes.c + inffast.c + inftrees.c + infutil.c), ported literally: the streaming state machine with its own 32K
// sliding window, so a caller sees exactly what the game's inflate gives for every input - also for a truncated or
// corrupt stream (h3/res/inflate.h is a one-shot decoder that only agrees on good data). What differs from a modern
// inflate and is reproduced here:
//   - a distance past the start of the output is not an error: the copy reads the window's unwritten (calloc-zeroed)
//     end, so it yields zero bytes, then the output written so far;
//   - an incomplete literal/length or distance code is an error (no PKZIP workaround), except a code whose longest
//     length is 1; an incomplete code-length code likewise; an all-zero literal/length code is an error, an all-zero
//     distance code only when there are length codes (nl > 257); a missing end-of-block code is not checked;
//   - the code-length code's unused entries of an incomplete one-bit code repeat the previous symbol (huft_build keeps
//     its entry template, the bit-length decoder does not test the entry's operation);
//   - decoding runs ahead of the caller's output into the window (inflate_codes needs window space, not avail_out),
//     and a symbol is decoded only when all of its table's lookup bits (9 / 6 for dynamic codes, 9 / 5 fixed) or the
//     fast loop's input (10 bytes) are there - this decides how far a truncated stream gets and in which call an error
//     shows up;
//   - a stored block's bytes come out as far as the input goes.
// GOG addresses (ENG): inflateReset 0x605c30 (0x6061f0), inflateEnd 0x605c70 (0x606230), inflateInit2_ 0x605cb0
// (0x606270), inflateInit_ 0x605dd0 (0x606390), inflate 0x605df0 (0x6063b0), uncompress 0x606be0 (0x6071a0),
// zcalloc 0x606c70 (0x607230), inflate_blocks_reset 0x608910 (0x608ed0), inflate_blocks_new 0x608980 (0x608f40),
// inflate_blocks 0x608a20 (0x608fe0), inflate_blocks_free 0x6096e0 (0x609ca0), inflate_codes_new 0x609710
// (0x609cd0), inflate_codes 0x609750 (0x609d10), inflate_codes_free 0x609f00 (0x60a4c0), inflate_trees_bits 0x609f10
// (0x60a4d0), huft_build 0x609fc0 (0x60a580), inflate_trees_dynamic 0x60a490 (0x60aa50), inflate_trees_fixed
// 0x60a5f0 (0x60abb0), inflate_flush 0x60a620 (0x60abe0), inflate_fast 0x60a770 (0x60ad30); data: fixed_tl 0x68d9a0
// (0x68d9f0), inflate_mask 0x68eb90 (0x68ebe0).
// Not reproduced: allocation failures, inflateSync / inflateSetDictionary (the game never calls them), and the double
// free of CVE-2002-0059 (a dynamic block whose trees need more than MANY = 1440 table entries gives Z_MEM_ERROR, and
// 1.1.3 then frees the code lengths twice: heap corruption in the game; here the second free is a no-op).
#include <cstddef>
#include <cstdint>

#include "h3/res/deflate.h"

namespace h3::res::zlib {

struct InflateState;

// z_stream for inflate (the allocator fields left out: the port allocates zeroed memory like zcalloc).
struct InflateStream {
    const uint8_t* next_in = nullptr;
    unsigned avail_in = 0;
    uint32_t total_in = 0;
    uint8_t* next_out = nullptr;
    unsigned avail_out = 0;
    uint32_t total_out = 0;
    const char* msg = nullptr;
    InflateState* state = nullptr;
    uint32_t adler = 0;
};

// inflateInit2_: windowBits 8..15, negative for a raw deflate stream (no zlib header or Adler-32 trailer).
int InflateInit2(InflateStream* z, int windowBits);
int InflateInit(InflateStream* z);  // inflateInit_: windowBits 15
int InflateReset(InflateStream* z);
int Inflate(InflateStream* z, int flush);
int InflateEnd(InflateStream* z);

// uncompress(dest, &destLen, source, sourceLen): one Z_FINISH call; kBufError when dest is too small or the input
// ends early (kDataError for a corrupt stream).
int Uncompress(uint8_t* dest, uint32_t* destLen, const uint8_t* source, uint32_t sourceLen);

// inflate_huft (8 bytes in the game: exop, bits, two pad bytes, base).
struct Huft {
    uint8_t exop;
    uint8_t bits;
    uint16_t pad;
    uint32_t base;
};
// The fixed codes' tables (inffixed.h, the game's fixed_tl / fixed_td) as huft_build makes them: 512 and 32 entries.
const Huft* FixedLiteralTable();
const Huft* FixedDistanceTable();

}  // namespace h3::res::zlib
