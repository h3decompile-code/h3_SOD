#include "h3/res/deflate.h"

#include <cstring>
#include <new>
#include <vector>

namespace h3::res::zlib {

namespace {

// deflate.h / trees.c constants (1.1.3).
constexpr int kLengthCodes = 29;                       // length codes, not counting END_BLOCK
constexpr int kLiterals = 256;
constexpr int kLCodes = kLiterals + 1 + kLengthCodes;  // 286 literal/length codes
constexpr int kDCodes = 30;
constexpr int kBlCodes = 19;
constexpr int kHeapSize = 2 * kLCodes + 1;  // 573
constexpr int kMaxBits = 15;
constexpr int kMaxBlBits = 7;
constexpr int kEndBlock = 256;
constexpr int kRep3_6 = 16, kRepz3_10 = 17, kRepz11_138 = 18;
constexpr int kBufSize = 16;  // Buf_size: bits in bi_buf
constexpr int kStoredBlock = 0, kStaticTrees = 1, kDynTrees = 2;
constexpr int kSmallest = 1;  // index of the smallest element in the heap
constexpr unsigned kMinMatch = 3, kMaxMatch = 258;
constexpr unsigned kMinLookahead = kMaxMatch + kMinMatch + 1;  // 262
constexpr unsigned kTooFar = 4096;
constexpr int kMaxMemLevel = 9;
constexpr int kInitState = 42, kBusyState = 113, kFinishState = 666;
constexpr unsigned kNil = 0;
constexpr uint32_t kBase = 65521;  // adler32: the largest prime smaller than 65536
constexpr unsigned kNmax = 5552;   // adler32: the largest n with 255n(n+1)/2 + (n+1)(BASE-1) <= 2^32-1

enum BlockState { kNeedMore, kBlockDone, kFinishStarted, kFinishDone };

// CVE-2018-25032 (zlib before 1.2.12): d_buf and l_buf overlay the pending buffer, and on inputs with many distant
// matches the compressed block can overtake the symbols compress_block has not read yet. The garbage symbols then cost
// up to 48 bits each, and a block can write up to 6 * lit_bufsize + ~600 bytes - past the 4 * lit_bufsize bytes of
// pending_buf (heap corruption in the game). The port keeps the overlay as it is but allocates this much more, so that
// such a block stays inside the allocation. Not compared with the game: its heap does not survive these inputs.
constexpr size_t kPendingSlack(unsigned lit_bufsize) { return 2 * size_t(lit_bufsize) + 1024; }

// z_errmsg; ERR_MSG(err) = z_errmsg[Z_NEED_DICT - err].
const char* const kErrMsg[10] = {"need dictionary",     "stream end",   "",
                                 "file error",          "stream error", "data error",
                                 "insufficient memory", "buffer error", "incompatible version",
                                 ""};
const char* ErrMsg(int err) { return kErrMsg[kNeedDict - err]; }

struct StaticTreeDesc {
    const CtData* static_tree;  // static tree or nullptr
    const int32_t* extra_bits;  // extra bits for each code or nullptr
    int extra_base;             // base index for extra_bits
    int elems;                  // max number of elements in the tree
    int max_length;             // max bit length for the codes
};

// The static data. trees.h of the game is precomputed; here it is generated once by tr_static_init (the diff test
// compares the result with the image's .rdata).
unsigned BiReverse(unsigned code, int len);
void GenCodes(CtData* tree, int max_code, const uint16_t* bl_count);

struct Statics {
    TreeTables t{};
    Config config[10];
    StaticTreeDesc l_desc, d_desc, bl_desc;

    Statics()
        : config{{0, 0, 0, 0},   {4, 4, 8, 4},       {4, 5, 16, 8},      {4, 6, 32, 32},      {4, 4, 16, 16},
                 {8, 16, 32, 32}, {8, 16, 128, 128}, {8, 32, 128, 256}, {32, 128, 258, 1024}, {32, 258, 258, 4096}} {
        static const int32_t kExtraLbits[kLengthCodes] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                          2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const int32_t kExtraDbits[kDCodes] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                                     6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        static const int32_t kExtraBlbits[kBlCodes] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 3, 7};
        static const uint8_t kBlOrder[kBlCodes] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        std::memcpy(t.extra_lbits, kExtraLbits, sizeof(kExtraLbits));
        std::memcpy(t.extra_dbits, kExtraDbits, sizeof(kExtraDbits));
        std::memcpy(t.extra_blbits, kExtraBlbits, sizeof(kExtraBlbits));
        std::memcpy(t.bl_order, kBlOrder, sizeof(kBlOrder));

        // tr_static_init: the mapping length (0..255) -> length code (0..28).
        int length = 0, code, n;
        for (code = 0; code < kLengthCodes - 1; code++) {
            t.base_length[code] = length;
            for (n = 0; n < (1 << t.extra_lbits[code]); n++) t.length_code[length++] = uint8_t(code);
        }
        // Length 255 (match length 258) can be code 284 + 5 bits or code 285: the latter is used.
        t.length_code[length - 1] = uint8_t(code);
        // The mapping dist (0..32K) -> dist code (0..29).
        int dist = 0;
        for (code = 0; code < 16; code++) {
            t.base_dist[code] = dist;
            for (n = 0; n < (1 << t.extra_dbits[code]); n++) t.dist_code[dist++] = uint8_t(code);
        }
        dist >>= 7;  // from now on, all distances are divided by 128
        for (; code < kDCodes; code++) {
            t.base_dist[code] = dist << 7;
            for (n = 0; n < (1 << (t.extra_dbits[code] - 7)); n++) t.dist_code[256 + dist++] = uint8_t(code);
        }
        // The static literal tree; codes 286 and 287 do not exist but complete the canonical tree.
        uint16_t bl_count[kMaxBits + 1] = {};
        n = 0;
        while (n <= 143) t.static_ltree[n++].dl = 8, bl_count[8]++;
        while (n <= 255) t.static_ltree[n++].dl = 9, bl_count[9]++;
        while (n <= 279) t.static_ltree[n++].dl = 7, bl_count[7]++;
        while (n <= 287) t.static_ltree[n++].dl = 8, bl_count[8]++;
        GenCodes(t.static_ltree, kLCodes + 1, bl_count);
        for (n = 0; n < kDCodes; n++) {
            t.static_dtree[n].dl = 5;
            t.static_dtree[n].fc = uint16_t(BiReverse(unsigned(n), 5));
        }
        l_desc = {t.static_ltree, t.extra_lbits, kLiterals + 1, kLCodes, kMaxBits};
        d_desc = {t.static_dtree, t.extra_dbits, 0, kDCodes, kMaxBits};
        bl_desc = {nullptr, t.extra_blbits, 0, kBlCodes, kMaxBlBits};
    }
};

const Statics& St() {
    static const Statics s;  // thread-safe initialization
    return s;
}

}  // namespace

struct TreeDesc {
    CtData* dyn_tree;  // the dynamic tree
    int max_code;      // largest code with non zero frequency
    const StaticTreeDesc* stat_desc;
};

// deflate_state (0x16b8 bytes in the game; the offsets are given for reference).
struct DeflateState {
    Stream* strm;               // +0x00
    int status;                 // +0x04 INIT_STATE / BUSY_STATE / FINISH_STATE
    uint8_t* pending_buf;       // +0x08 output still pending
    uint32_t pending_buf_size;  // +0x0c
    uint8_t* pending_out;       // +0x10 next pending byte to output to the stream
    int pending;                // +0x14 number of bytes in the pending buffer
    int noheader;               // +0x18 suppress zlib header and adler32 (-1 after the trailer is written)
    uint8_t data_type;          // +0x1c UNKNOWN, BINARY or ASCII (calloc: 0 = BINARY, so set_data_type never runs)
    uint8_t method;             // +0x1d
    int last_flush;             // +0x20 value of flush param for previous deflate call
    unsigned w_size;            // +0x24 LZ77 window size (32K by default)
    unsigned w_bits;            // +0x28 log2(w_size)  (8..16)
    unsigned w_mask;            // +0x2c w_size - 1
    uint8_t* window;            // +0x30 2*w_size bytes
    uint32_t window_size;       // +0x34 actual size of window: 2*wSize
    uint16_t* prev;             // +0x38 link to older string with same hash index (w_size entries)
    uint16_t* head;             // +0x3c heads of the hash chains or NIL
    unsigned ins_h;             // +0x40 hash index of string to be inserted
    unsigned hash_size;         // +0x44 number of elements in hash table
    unsigned hash_bits;         // +0x48 log2(hash_size)
    unsigned hash_mask;         // +0x4c hash_size-1
    unsigned hash_shift;        // +0x50
    int32_t block_start;        // +0x54 window position at the beginning of the current output block
    unsigned match_length;      // +0x58 length of best match
    unsigned prev_match;        // +0x5c previous match
    int match_available;        // +0x60 set if previous match exists
    unsigned strstart;          // +0x64 start of string to insert
    unsigned match_start;       // +0x68 start of matching string
    unsigned lookahead;         // +0x6c number of valid bytes ahead in window
    unsigned prev_length;       // +0x70 length of the best match at previous step
    unsigned max_chain_length;  // +0x74
    unsigned max_lazy_match;    // +0x78 (max_insert_length in deflate_fast)
    int level;                  // +0x7c
    int strategy;               // +0x80
    unsigned good_match;        // +0x84
    int nice_match;             // +0x88
    CtData dyn_ltree[kHeapSize];        // +0x8c literal and length tree
    CtData dyn_dtree[2 * kDCodes + 1];  // +0x980 distance tree
    CtData bl_tree[2 * kBlCodes + 1];   // +0xa74 Huffman tree for bit lengths
    TreeDesc l_desc;                    // +0xb10
    TreeDesc d_desc;                    // +0xb1c
    TreeDesc bl_desc;                   // +0xb28
    uint16_t bl_count[kMaxBits + 1];    // +0xb34 number of codes at each bit length for an optimal tree
    int heap[2 * kLCodes + 1];          // +0xb54 heap used to build the Huffman trees
    int heap_len;                       // +0x1448 number of elements in the heap
    int heap_max;                       // +0x144c element of largest frequency
    uint8_t depth[2 * kLCodes + 1];     // +0x1450 depth of each subtree
    uint8_t* l_buf;                     // +0x1690 buffer for literals or lengths
    unsigned lit_bufsize;               // +0x1694
    unsigned last_lit;                  // +0x1698 running index in l_buf
    uint16_t* d_buf;                    // +0x169c buffer for distances (overlays pending_buf)
    uint32_t opt_len;                   // +0x16a0 bit length of current block with optimal trees
    uint32_t static_len;                // +0x16a4 bit length of current block with static trees
    unsigned matches;                   // +0x16a8 number of string matches in current block (stays 0)
    int last_eob_len;                   // +0x16ac bit length of EOB code for last block
    uint16_t bi_buf;                    // +0x16b0 output buffer, bits are inserted starting at the bottom
    int bi_valid;                       // +0x16b4 number of valid bits in bi_buf

    // The memory of window / prev / head / pending_buf (calloc in the game: zeroed).
    std::vector<uint8_t> windowMem;
    std::vector<uint16_t> prevMem, headMem, overlayMem;
};

namespace {

// ---- trees.c ------------------------------------------------------------------------------------------------------

void PutByte(DeflateState* s, unsigned c) { s->pending_buf[s->pending++] = uint8_t(c); }

// put_short: LSB first.
void PutShort(DeflateState* s, unsigned w) {
    PutByte(s, w & 0xff);
    PutByte(s, uint16_t(w) >> 8);
}

// send_bits: bi_buf takes the low bits first; a full 16 bits go out as a short.
void SendBits(DeflateState* s, unsigned value, int length) {
    const int len = length;
    if (s->bi_valid > kBufSize - len) {
        const unsigned val = value;
        s->bi_buf = uint16_t(s->bi_buf | (val << s->bi_valid));
        PutShort(s, s->bi_buf);
        s->bi_buf = uint16_t(uint16_t(val) >> (kBufSize - s->bi_valid));
        s->bi_valid += len - kBufSize;
    } else {
        s->bi_buf = uint16_t(s->bi_buf | (value << s->bi_valid));
        s->bi_valid += len;
    }
}

void SendCode(DeflateState* s, int c, const CtData* tree) { SendBits(s, tree[c].fc, tree[c].dl); }

unsigned DCode(unsigned dist) {
    const TreeTables& t = St().t;
    return dist < 256 ? t.dist_code[dist] : t.dist_code[256 + (dist >> 7)];
}

// bi_reverse 0x608d00 (0x607da0).
unsigned BiReverse(unsigned code, int len) {
    unsigned res = 0;
    do {
        res |= code & 1;
        code >>= 1, res <<= 1;
    } while (--len > 0);
    return res >> 1;
}

// gen_codes 0x607ea0 (0x606f40).
void GenCodes(CtData* tree, int max_code, const uint16_t* bl_count) {
    uint16_t next_code[kMaxBits + 1];  // next code value for each bit length
    uint16_t code = 0;
    for (int bits = 1; bits <= kMaxBits; bits++) next_code[bits] = code = uint16_t((code + bl_count[bits - 1]) << 1);
    for (int n = 0; n <= max_code; n++) {
        const int len = tree[n].dl;
        if (len == 0) continue;
        tree[n].fc = uint16_t(BiReverse(next_code[len]++, len));
    }
}

// init_block 0x607410 (0x6064b0).
void InitBlock(DeflateState* s) {
    for (int n = 0; n < kLCodes; n++) s->dyn_ltree[n].fc = 0;
    for (int n = 0; n < kDCodes; n++) s->dyn_dtree[n].fc = 0;
    for (int n = 0; n < kBlCodes; n++) s->bl_tree[n].fc = 0;
    s->dyn_ltree[kEndBlock].fc = 1;
    s->opt_len = s->static_len = 0;
    s->last_lit = s->matches = 0;
}

// _tr_init 0x607390 (0x606430).
void TrInit(DeflateState* s) {
    const Statics& st = St();
    s->l_desc.dyn_tree = s->dyn_ltree;
    s->l_desc.stat_desc = &st.l_desc;
    s->d_desc.dyn_tree = s->dyn_dtree;
    s->d_desc.stat_desc = &st.d_desc;
    s->bl_desc.dyn_tree = s->bl_tree;
    s->bl_desc.stat_desc = &st.bl_desc;
    s->bi_buf = 0;
    s->bi_valid = 0;
    s->last_eob_len = 8;  // enough lookahead for inflate
    InitBlock(s);
}

// smaller(): a tie on frequency is broken by the subtree depth.
bool Smaller(const CtData* tree, int n, int m, const uint8_t* depth) {
    return tree[n].fc < tree[m].fc || (tree[n].fc == tree[m].fc && depth[n] <= depth[m]);
}

// pqdownheap 0x607ba0 (0x606c40): restores the heap property moving down from node k.
void PqDownHeap(DeflateState* s, const CtData* tree, int k) {
    const int v = s->heap[k];
    int j = k << 1;  // left son of k
    while (j <= s->heap_len) {
        if (j < s->heap_len && Smaller(tree, s->heap[j + 1], s->heap[j], s->depth)) j++;
        if (Smaller(tree, v, s->heap[j], s->depth)) break;
        s->heap[k] = s->heap[j];
        k = j;
        j <<= 1;
    }
    s->heap[k] = v;
}

// gen_bitlen 0x607c80 (0x606d20): bit lengths from the tree (dl = father), clamped to max_length; opt_len and
// static_len get the cost of the block.
void GenBitlen(DeflateState* s, TreeDesc* desc) {
    CtData* tree = desc->dyn_tree;
    const int max_code = desc->max_code;
    const CtData* stree = desc->stat_desc->static_tree;
    const int32_t* extra = desc->stat_desc->extra_bits;
    const int base = desc->stat_desc->extra_base;
    const int max_length = desc->stat_desc->max_length;
    int h, n, m, bits, xbits;
    uint16_t f;
    int overflow = 0;  // number of elements with bit length too large

    for (bits = 0; bits <= kMaxBits; bits++) s->bl_count[bits] = 0;
    // First pass: the optimal bit lengths (may overflow for the bit length tree).
    tree[s->heap[s->heap_max]].dl = 0;  // root of the heap
    for (h = s->heap_max + 1; h < kHeapSize; h++) {
        n = s->heap[h];
        bits = tree[tree[n].dl].dl + 1;
        if (bits > max_length) bits = max_length, overflow++;
        tree[n].dl = uint16_t(bits);  // overwrites tree[n].Dad which is no longer needed
        if (n > max_code) continue;   // not a leaf node
        s->bl_count[bits]++;
        xbits = 0;
        if (n >= base) xbits = extra[n - base];
        f = tree[n].fc;
        s->opt_len += uint32_t(f) * uint32_t(bits + xbits);
        if (stree) s->static_len += uint32_t(f) * uint32_t(stree[n].dl + xbits);
    }
    if (overflow == 0) return;
    // Find the first bit length which could increase.
    do {
        bits = max_length - 1;
        while (s->bl_count[bits] == 0) bits--;
        s->bl_count[bits]--;       // move one leaf down the tree
        s->bl_count[bits + 1] += 2;  // move one overflow item as its brother
        s->bl_count[max_length]--;
        overflow -= 2;
    } while (overflow > 0);
    // Recompute all bit lengths, scanning in increasing frequency (h is HEAP_SIZE here).
    for (bits = max_length; bits != 0; bits--) {
        n = s->bl_count[bits];
        while (n != 0) {
            m = s->heap[--h];
            if (m > max_code) continue;
            if (tree[m].dl != unsigned(bits)) {
                s->opt_len += uint32_t((int32_t(bits) - int32_t(tree[m].dl)) * int32_t(tree[m].fc));
                tree[m].dl = uint16_t(bits);
            }
            n--;
        }
    }
}

// build_tree 0x607970 (0x606a10): Huffman tree for one descriptor, then its lengths and codes.
void BuildTree(DeflateState* s, TreeDesc* desc) {
    CtData* tree = desc->dyn_tree;
    const CtData* stree = desc->stat_desc->static_tree;
    const int elems = desc->stat_desc->elems;
    int n, m;
    int max_code = -1;  // largest code with non zero frequency
    int node;           // new node being created

    s->heap_len = 0, s->heap_max = kHeapSize;
    for (n = 0; n < elems; n++) {
        if (tree[n].fc != 0) {
            s->heap[++(s->heap_len)] = max_code = n;
            s->depth[n] = 0;
        } else {
            tree[n].dl = 0;
        }
    }
    // At least two codes of non zero frequency (pkzip needs one distance code and one bit even for one code).
    while (s->heap_len < 2) {
        node = s->heap[++(s->heap_len)] = (max_code < 2 ? ++max_code : 0);
        tree[node].fc = 1;
        s->depth[node] = 0;
        s->opt_len--;
        if (stree) s->static_len -= stree[node].dl;
    }
    desc->max_code = max_code;
    for (n = s->heap_len / 2; n >= 1; n--) PqDownHeap(s, tree, n);
    // Combine the two least frequent nodes until one is left.
    node = elems;
    do {
        n = s->heap[kSmallest];  // pqremove
        s->heap[kSmallest] = s->heap[s->heap_len--];
        PqDownHeap(s, tree, kSmallest);
        m = s->heap[kSmallest];  // node of next least frequency
        s->heap[--(s->heap_max)] = n;  // keep the nodes sorted by frequency
        s->heap[--(s->heap_max)] = m;
        tree[node].fc = uint16_t(tree[n].fc + tree[m].fc);
        s->depth[node] = uint8_t((s->depth[n] >= s->depth[m] ? s->depth[n] : s->depth[m]) + 1);
        tree[n].dl = tree[m].dl = uint16_t(node);
        s->heap[kSmallest] = node++;
        PqDownHeap(s, tree, kSmallest);
    } while (s->heap_len >= 2);
    s->heap[--(s->heap_max)] = s->heap[kSmallest];
    GenBitlen(s, desc);
    GenCodes(tree, max_code, s->bl_count);
}

// scan_tree 0x607f80 (0x607020): frequencies of the bit length codes needed to send a tree.
void ScanTree(DeflateState* s, CtData* tree, int max_code) {
    int prevlen = -1;         // last emitted length
    int curlen;               // length of current code
    int nextlen = tree[0].dl;  // length of next code
    int count = 0;            // repeat count of the current code
    int max_count = 7, min_count = 4;
    if (nextlen == 0) max_count = 138, min_count = 3;
    tree[max_code + 1].dl = 0xffff;  // guard
    for (int n = 0; n <= max_code; n++) {
        curlen = nextlen;
        nextlen = tree[n + 1].dl;
        if (++count < max_count && curlen == nextlen) {
            continue;
        } else if (count < min_count) {
            s->bl_tree[curlen].fc = uint16_t(s->bl_tree[curlen].fc + count);
        } else if (curlen != 0) {
            if (curlen != prevlen) s->bl_tree[curlen].fc++;
            s->bl_tree[kRep3_6].fc++;
        } else if (count <= 10) {
            s->bl_tree[kRepz3_10].fc++;
        } else {
            s->bl_tree[kRepz11_138].fc++;
        }
        count = 0;
        prevlen = curlen;
        if (nextlen == 0) {
            max_count = 138, min_count = 3;
        } else if (curlen == nextlen) {
            max_count = 6, min_count = 3;
        } else {
            max_count = 7, min_count = 4;
        }
    }
}

// send_tree 0x6082d0 (0x607370): a tree in compressed form with the bit length codes.
void SendTree(DeflateState* s, const CtData* tree, int max_code) {
    int prevlen = -1;
    int curlen;
    int nextlen = tree[0].dl;
    int count = 0;
    int max_count = 7, min_count = 4;
    // tree[max_code+1].dl = -1: the guard is already set by scan_tree.
    if (nextlen == 0) max_count = 138, min_count = 3;
    for (int n = 0; n <= max_code; n++) {
        curlen = nextlen;
        nextlen = tree[n + 1].dl;
        if (++count < max_count && curlen == nextlen) {
            continue;
        } else if (count < min_count) {
            do { SendCode(s, curlen, s->bl_tree); } while (--count != 0);
        } else if (curlen != 0) {
            if (curlen != prevlen) {
                SendCode(s, curlen, s->bl_tree);
                count--;
            }
            SendCode(s, kRep3_6, s->bl_tree);
            SendBits(s, unsigned(count - 3), 2);
        } else if (count <= 10) {
            SendCode(s, kRepz3_10, s->bl_tree);
            SendBits(s, unsigned(count - 3), 3);
        } else {
            SendCode(s, kRepz11_138, s->bl_tree);
            SendBits(s, unsigned(count - 11), 7);
        }
        count = 0;
        prevlen = curlen;
        if (nextlen == 0) {
            max_count = 138, min_count = 3;
        } else if (curlen == nextlen) {
            max_count = 6, min_count = 3;
        } else {
            max_count = 7, min_count = 4;
        }
    }
}

// build_bl_tree 0x607f10 (0x606fb0): returns the index in bl_order of the last bit length code to send.
int BuildBlTree(DeflateState* s) {
    ScanTree(s, s->dyn_ltree, s->l_desc.max_code);
    ScanTree(s, s->dyn_dtree, s->d_desc.max_code);
    BuildTree(s, &s->bl_desc);
    // At least 4 bit length codes are sent.
    int max_blindex;
    for (max_blindex = kBlCodes - 1; max_blindex >= 3; max_blindex--)
        if (s->bl_tree[St().t.bl_order[max_blindex]].dl != 0) break;
    s->opt_len += 3 * (max_blindex + 1) + 5 + 5 + 4;
    return max_blindex;
}

// send_all_trees 0x608060 (0x607100).
void SendAllTrees(DeflateState* s, int lcodes, int dcodes, int blcodes) {
    SendBits(s, unsigned(lcodes - 257), 5);
    SendBits(s, unsigned(dcodes - 1), 5);
    SendBits(s, unsigned(blcodes - 4), 4);
    for (int rank = 0; rank < blcodes; rank++) SendBits(s, s->bl_tree[St().t.bl_order[rank]].dl, 3);
    SendTree(s, s->dyn_ltree, lcodes - 1);
    SendTree(s, s->dyn_dtree, dcodes - 1);
}

// bi_flush 0x608d20 (0x607dc0): writes out complete bytes, keeps at most 7 bits.
void BiFlush(DeflateState* s) {
    if (s->bi_valid == 16) {
        PutShort(s, s->bi_buf);
        s->bi_buf = 0;
        s->bi_valid = 0;
    } else if (s->bi_valid >= 8) {
        PutByte(s, uint8_t(s->bi_buf));
        s->bi_buf >>= 8;
        s->bi_valid -= 8;
    }
}

// bi_windup 0x608db0 (0x607e50): flushes the remaining bits, aligning on a byte.
void BiWindup(DeflateState* s) {
    if (s->bi_valid > 8) {
        PutShort(s, s->bi_buf);
    } else if (s->bi_valid > 0) {
        PutByte(s, uint8_t(s->bi_buf));
    }
    s->bi_buf = 0;
    s->bi_valid = 0;
}

// copy_block 0x608e30 (0x607ed0): a stored block, optionally with the LEN/NLEN header.
void CopyBlock(DeflateState* s, const uint8_t* buf, unsigned len, int header) {
    BiWindup(s);
    s->last_eob_len = 8;  // enough lookahead for inflate
    if (header) {
        PutShort(s, uint16_t(len));
        PutShort(s, uint16_t(~len));
    }
    while (len--) PutByte(s, *buf++);
}

// _tr_stored_block 0x607480 (0x606520).
void TrStoredBlock(DeflateState* s, const uint8_t* buf, uint32_t stored_len, int eof) {
    SendBits(s, unsigned((kStoredBlock << 1) + eof), 3);
    CopyBlock(s, buf, unsigned(stored_len), 1);
}

// _tr_align 0x607530 (0x6065d0): an empty static block for Z_PARTIAL_FLUSH; a second one when inflate could lack
// lookahead (1 + last_eob_len + 10 - bi_valid < 9).
void TrAlign(DeflateState* s) {
    const CtData* ltree = St().t.static_ltree;
    SendBits(s, kStaticTrees << 1, 3);
    SendCode(s, kEndBlock, ltree);
    BiFlush(s);
    if (1 + s->last_eob_len + 10 - s->bi_valid < 9) {
        SendBits(s, kStaticTrees << 1, 3);
        SendCode(s, kEndBlock, ltree);
        BiFlush(s);
    }
    s->last_eob_len = 7;
}

// set_data_type 0x608c90 (0x607d30). Never reached in the game (data_type starts as 0 = BINARY, not UNKNOWN).
void SetDataType(DeflateState* s) {
    int n = 0;
    unsigned ascii_freq = 0, bin_freq = 0;
    while (n < 7) bin_freq += s->dyn_ltree[n++].fc;
    while (n < 128) ascii_freq += s->dyn_ltree[n++].fc;
    while (n < kLiterals) bin_freq += s->dyn_ltree[n++].fc;
    s->data_type = uint8_t(bin_freq > (ascii_freq >> 2) ? kBinary : kAscii);
}

// compress_block 0x608850 (0x6078f0): the symbols of the block with the given trees.
void CompressBlock(DeflateState* s, const CtData* ltree, const CtData* dtree) {
    const TreeTables& t = St().t;
    unsigned dist;    // distance of matched string
    int lc;           // match length or unmatched char (if dist == 0)
    unsigned lx = 0;  // running index in l_buf
    unsigned code;
    int extra;
    if (s->last_lit != 0) do {
        dist = s->d_buf[lx];
        lc = s->l_buf[lx++];
        if (dist == 0) {
            SendCode(s, lc, ltree);  // a literal byte
        } else {
            // lc is the match length - MIN_MATCH
            code = t.length_code[lc];
            SendCode(s, int(code) + kLiterals + 1, ltree);
            extra = t.extra_lbits[code];
            if (extra != 0) {
                lc -= t.base_length[code];
                SendBits(s, unsigned(lc), extra);
            }
            dist--;  // the match distance - 1
            code = DCode(dist);
            SendCode(s, int(code), dtree);
            extra = t.extra_dbits[code];
            if (extra != 0) {
                dist -= unsigned(t.base_dist[code]);
                SendBits(s, dist, extra);
            }
        }
    } while (lx < s->last_lit);
    SendCode(s, kEndBlock, ltree);
    s->last_eob_len = ltree[kEndBlock].dl;
}

// _tr_flush_block 0x607780 (0x606820): stored, static or dynamic, whichever is shortest (stored needs the data
// still in the window: buf != nullptr); level 0 always stores.
void TrFlushBlock(DeflateState* s, const uint8_t* buf, uint32_t stored_len, int eof) {
    const Statics& st = St();
    uint32_t opt_lenb, static_lenb;  // opt_len and static_len in bytes
    int max_blindex = 0;             // index of last bit length code of non zero freq
    if (s->level > 0) {
        if (s->data_type == kUnknown) SetDataType(s);
        BuildTree(s, &s->l_desc);
        BuildTree(s, &s->d_desc);
        max_blindex = BuildBlTree(s);
        opt_lenb = (s->opt_len + 3 + 7) >> 3;
        static_lenb = (s->static_len + 3 + 7) >> 3;
        if (static_lenb <= opt_lenb) opt_lenb = static_lenb;
    } else {
        opt_lenb = static_lenb = stored_len + 5;  // force a stored block
    }
    if (stored_len + 4 <= opt_lenb && buf != nullptr) {
        TrStoredBlock(s, buf, stored_len, eof);
    } else if (static_lenb == opt_lenb) {
        SendBits(s, unsigned((kStaticTrees << 1) + eof), 3);
        CompressBlock(s, st.t.static_ltree, st.t.static_dtree);
    } else {
        SendBits(s, unsigned((kDynTrees << 1) + eof), 3);
        SendAllTrees(s, s->l_desc.max_code + 1, s->d_desc.max_code + 1, max_blindex + 1);
        CompressBlock(s, s->dyn_ltree, s->dyn_dtree);
    }
    InitBlock(s);
    if (eof) BiWindup(s);
}

// _tr_tally_lit / _tr_tally_dist (inline macros of deflate.h): true when the block must be flushed.
bool TallyLit(DeflateState* s, uint8_t c) {
    s->d_buf[s->last_lit] = 0;
    s->l_buf[s->last_lit++] = c;
    s->dyn_ltree[c].fc++;
    return s->last_lit == s->lit_bufsize - 1;
}

bool TallyDist(DeflateState* s, unsigned distance, unsigned length) {
    const uint8_t len = uint8_t(length);
    uint16_t dist = uint16_t(distance);
    s->d_buf[s->last_lit] = dist;
    s->l_buf[s->last_lit++] = len;
    dist--;
    s->dyn_ltree[St().t.length_code[len] + kLiterals + 1].fc++;
    s->dyn_dtree[DCode(dist)].fc++;
    return s->last_lit == s->lit_bufsize - 1;
}

// ---- deflate.c ----------------------------------------------------------------------------------------------------

unsigned MaxDist(const DeflateState* s) { return s->w_size - kMinLookahead; }

// UPDATE_HASH / INSERT_STRING: inserts window[str .. str+2] into the dictionary; match_head - the previous head of
// its hash chain.
void UpdateHash(const DeflateState* s, unsigned& h, unsigned c) { h = ((h << s->hash_shift) ^ c) & s->hash_mask; }

void InsertString(DeflateState* s, unsigned str, unsigned& match_head) {
    UpdateHash(s, s->ins_h, s->window[str + (kMinMatch - 1)]);
    match_head = s->prev[str & s->w_mask] = s->head[s->ins_h];
    s->head[s->ins_h] = uint16_t(str);
}

// CLEAR_HASH.
void ClearHash(DeflateState* s) {
    s->head[s->hash_size - 1] = kNil;
    std::memset(s->head, 0, (s->hash_size - 1) * sizeof(*s->head));
}

// putShortMSB 0x605330 (0x6043d0).
void PutShortMSB(DeflateState* s, unsigned b) {
    PutByte(s, uint8_t(b >> 8));
    PutByte(s, uint8_t(b & 0xff));
}

// flush_pending 0x605360 (0x604400): as much pending output as fits into next_out.
void FlushPending(Stream* strm) {
    DeflateState* s = strm->state;
    unsigned len = unsigned(s->pending);
    if (len > strm->avail_out) len = strm->avail_out;
    if (len == 0) return;
    std::memcpy(strm->next_out, s->pending_out, len);
    strm->next_out += len;
    s->pending_out += len;
    strm->total_out += len;
    strm->avail_out -= len;
    s->pending -= int(len);
    if (s->pending == 0) s->pending_out = s->pending_buf;
}

// lm_init 0x605460 (0x604500).
void LmInit(DeflateState* s) {
    s->window_size = 2u * s->w_size;
    ClearHash(s);
    const Config& c = St().config[s->level];
    s->max_lazy_match = c.max_lazy;
    s->good_match = c.good_length;
    s->nice_match = c.nice_length;
    s->max_chain_length = c.max_chain;
    s->strstart = 0;
    s->block_start = 0;
    s->lookahead = 0;
    s->match_length = s->prev_length = kMinMatch - 1;
    s->match_available = 0;
    s->ins_h = 0;
}

// read_buf 0x605770 (0x604810): input into buf, the Adler-32 is updated unless noheader.
unsigned ReadBuf(Stream* strm, uint8_t* buf, unsigned size) {
    unsigned len = strm->avail_in;
    if (len > size) len = size;
    if (len == 0) return 0;
    strm->avail_in -= len;
    if (!strm->state->noheader) strm->adler = Adler32(strm->adler, strm->next_in, len);
    std::memcpy(buf, strm->next_in, len);
    strm->next_in += len;
    strm->total_in += len;
    return len;
}

// longest_match 0x605b10 (0x604bb0): the longest match starting at cur_match along the hash chain; sets match_start.
// Byte compares (no UNALIGNED_OK); the compare loop may run past the lookahead into stale window bytes - the result
// is clamped to lookahead at the end.
unsigned LongestMatch(DeflateState* s, unsigned cur_match) {
    unsigned chain_length = s->max_chain_length;
    const uint8_t* scan = s->window + s->strstart;  // current string
    const uint8_t* match;                           // matched string
    int len;
    int best_len = int(s->prev_length);  // best match length so far
    int nice_match = s->nice_match;      // stop if match long enough
    const unsigned limit = s->strstart > MaxDist(s) ? s->strstart - MaxDist(s) : kNil;
    const uint16_t* prev = s->prev;
    const unsigned wmask = s->w_mask;
    const uint8_t* strend = s->window + s->strstart + kMaxMatch;
    uint8_t scan_end1 = scan[best_len - 1];
    uint8_t scan_end = scan[best_len];

    if (s->prev_length >= s->good_match) chain_length >>= 2;  // do not waste too much time on a good match
    if (unsigned(nice_match) > s->lookahead) nice_match = int(s->lookahead);

    do {
        match = s->window + cur_match;
        // Skip unless the match can be longer than best_len and its first two bytes match.
        if (match[best_len] != scan_end || match[best_len - 1] != scan_end1 || *match != *scan ||
            *++match != scan[1])
            continue;
        // scan[2] and match[2] are equal for equal hash keys (HASH_BITS >= 8).
        scan += 2, match++;
        do {
        } while (*++scan == *++match && *++scan == *++match && *++scan == *++match && *++scan == *++match &&
                 *++scan == *++match && *++scan == *++match && *++scan == *++match && *++scan == *++match &&
                 scan < strend);
        len = int(kMaxMatch) - int(strend - scan);
        scan = strend - kMaxMatch;
        if (len > best_len) {
            s->match_start = cur_match;
            best_len = len;
            if (len >= nice_match) break;
            scan_end1 = scan[best_len - 1];
            scan_end = scan[best_len];
        }
    } while ((cur_match = prev[cur_match & wmask]) > limit && --chain_length != 0);

    if (unsigned(best_len) <= s->lookahead) return unsigned(best_len);
    return s->lookahead;
}

// fill_window 0x605650 (0x6046f0): reads input while the lookahead is short; slides the window by w_size when
// strstart reaches w_size + MAX_DIST.
void FillWindow(DeflateState* s) {
    unsigned n, m;
    uint16_t* p;
    unsigned more;  // amount of free space at the end of the window
    const unsigned wsize = s->w_size;
    do {
        more = unsigned(s->window_size - s->lookahead - s->strstart);
        if (more == 0 && s->strstart == 0 && s->lookahead == 0) {
            more = wsize;  // the 64K limit of 16-bit machines
        } else if (more == unsigned(-1)) {
            more--;
        } else if (s->strstart >= wsize + MaxDist(s)) {
            std::memcpy(s->window, s->window + wsize, wsize);
            s->match_start -= wsize;
            s->strstart -= wsize;  // we now have strstart >= MAX_DIST
            s->block_start -= int32_t(wsize);
            n = s->hash_size;
            p = &s->head[n];
            do {
                m = *--p;
                *p = uint16_t(m >= wsize ? m - wsize : kNil);
            } while (--n);
            n = wsize;
            p = &s->prev[n];
            do {
                m = *--p;
                *p = uint16_t(m >= wsize ? m - wsize : kNil);
            } while (--n);
            more += wsize;
        }
        if (s->strm->avail_in == 0) return;
        n = ReadBuf(s->strm, s->window + s->strstart + s->lookahead, more);
        s->lookahead += n;
        // Initialize the hash value now that we have some input.
        if (s->lookahead >= kMinMatch) {
            s->ins_h = s->window[s->strstart];
            UpdateHash(s, s->ins_h, s->window[s->strstart + 1]);
        }
    } while (s->lookahead < kMinLookahead && s->strm->avail_in != 0);
}

// FLUSH_BLOCK_ONLY: the current block up to strstart (buf - nullptr if the block start slid out of the window).
void FlushBlockOnly(DeflateState* s, int eof) {
    TrFlushBlock(s, s->block_start >= 0 ? s->window + unsigned(s->block_start) : nullptr,
                 uint32_t(int32_t(s->strstart) - s->block_start), eof);
    s->block_start = int32_t(s->strstart);
    FlushPending(s->strm);
}

// FLUSH_BLOCK: false - the output is full, the caller returns (eof ? finish_started : need_more).
bool FlushBlock(DeflateState* s, int eof) {
    FlushBlockOnly(s, eof);
    return s->strm->avail_out != 0;
}

// deflate_stored 0x605500 (0x6045a0), level 0: the input as stored blocks of at most min(0xffff,
// pending_buf_size - 5) bytes; a block is also cut when strstart - block_start reaches MAX_DIST (before a slide), so
// the block sizes depend on how much input fill_window got per call.
BlockState DeflateStored(DeflateState* s, int flush) {
    uint32_t max_block_size = 0xffff;
    uint32_t max_start;
    if (max_block_size > s->pending_buf_size - 5) max_block_size = s->pending_buf_size - 5;
    for (;;) {
        if (s->lookahead <= 1) {
            FillWindow(s);
            if (s->lookahead == 0 && flush == kNoFlush) return kNeedMore;
            if (s->lookahead == 0) break;  // flush the current block
        }
        s->strstart += s->lookahead;
        s->lookahead = 0;
        // Emit a stored block if pending_buf will be full.
        max_start = uint32_t(s->block_start) + max_block_size;
        if (s->strstart == 0 || s->strstart >= max_start) {
            s->lookahead = s->strstart - max_start;
            s->strstart = max_start;
            if (!FlushBlock(s, 0)) return kNeedMore;
        }
        // Flush if we may have to slide, otherwise block_start may become negative.
        if (s->strstart - unsigned(s->block_start) >= MaxDist(s)) {
            if (!FlushBlock(s, 0)) return kNeedMore;
        }
    }
    if (!FlushBlock(s, flush == kFinish)) return flush == kFinish ? kFinishStarted : kNeedMore;
    return flush == kFinish ? kFinishDone : kBlockDone;
}

// deflate_fast 0x6057e0 (0x604880), levels 1..3: no lazy evaluation; strings inside a match are inserted only for
// matches up to max_lazy_match. hash_head keeps its value from the previous step when lookahead < MIN_MATCH.
BlockState DeflateFast(DeflateState* s, int flush) {
    unsigned hash_head = kNil;  // head of the hash chain
    bool bflush;                // set if current block must be flushed
    for (;;) {
        // Enough lookahead for the next match plus MIN_MATCH bytes to insert the following string.
        if (s->lookahead < kMinLookahead) {
            FillWindow(s);
            if (s->lookahead < kMinLookahead && flush == kNoFlush) return kNeedMore;
            if (s->lookahead == 0) break;  // flush the current block
        }
        if (s->lookahead >= kMinMatch) InsertString(s, s->strstart, hash_head);
        // Matches with the string of window index 0 are not looked for (hash_head == NIL).
        if (hash_head != kNil && s->strstart - hash_head <= MaxDist(s)) {
            if (s->strategy != kHuffmanOnly) s->match_length = LongestMatch(s, hash_head);
        }
        if (s->match_length >= kMinMatch) {
            bflush = TallyDist(s, s->strstart - s->match_start, s->match_length - kMinMatch);
            s->lookahead -= s->match_length;
            if (s->match_length <= s->max_lazy_match && s->lookahead >= kMinMatch) {
                s->match_length--;  // string at strstart already in hash table
                do {
                    s->strstart++;
                    InsertString(s, s->strstart, hash_head);
                } while (--s->match_length != 0);
                s->strstart++;
            } else {
                s->strstart += s->match_length;
                s->match_length = 0;
                s->ins_h = s->window[s->strstart];
                UpdateHash(s, s->ins_h, s->window[s->strstart + 1]);
                // If lookahead < MIN_MATCH, ins_h is garbage; it is recomputed at the next fill_window.
            }
        } else {
            bflush = TallyLit(s, s->window[s->strstart]);  // no match, a literal byte
            s->lookahead--;
            s->strstart++;
        }
        if (bflush && !FlushBlock(s, 0)) return kNeedMore;
    }
    if (!FlushBlock(s, flush == kFinish)) return flush == kFinish ? kFinishStarted : kNeedMore;
    return flush == kFinish ? kFinishDone : kBlockDone;
}

// deflate_slow 0x605c80 (0x604d20), levels 4..9: lazy evaluation - a match is used only if the next position has no
// longer one. Matches of length 3 farther than TOO_FAR, and with Z_FILTERED all matches up to 5, are dropped.
BlockState DeflateSlow(DeflateState* s, int flush) {
    unsigned hash_head = kNil;
    bool bflush;
    for (;;) {
        if (s->lookahead < kMinLookahead) {
            FillWindow(s);
            if (s->lookahead < kMinLookahead && flush == kNoFlush) return kNeedMore;
            if (s->lookahead == 0) break;  // flush the current block
        }
        if (s->lookahead >= kMinMatch) InsertString(s, s->strstart, hash_head);
        // Find the longest match, discarding those <= prev_length.
        s->prev_length = s->match_length, s->prev_match = s->match_start;
        s->match_length = kMinMatch - 1;
        if (hash_head != kNil && s->prev_length < s->max_lazy_match && s->strstart - hash_head <= MaxDist(s)) {
            if (s->strategy != kHuffmanOnly) s->match_length = LongestMatch(s, hash_head);
            if (s->match_length <= 5 && (s->strategy == kFiltered ||
                                         (s->match_length == kMinMatch && s->strstart - s->match_start > kTooFar))) {
                // If prev_match is also MIN_MATCH, match_start is garbage but the current match is ignored anyway.
                s->match_length = kMinMatch - 1;
            }
        }
        // A match at the previous step that is not worse than the current one is output.
        if (s->prev_length >= kMinMatch && s->match_length <= s->prev_length) {
            const unsigned max_insert = s->strstart + s->lookahead - kMinMatch;  // no inserts beyond this
            bflush = TallyDist(s, s->strstart - 1 - s->prev_match, s->prev_length - kMinMatch);
            // Insert all strings up to the end of the match (strstart-1 and strstart are already inserted).
            s->lookahead -= s->prev_length - 1;
            s->prev_length -= 2;
            do {
                if (++s->strstart <= max_insert) InsertString(s, s->strstart, hash_head);
            } while (--s->prev_length != 0);
            s->match_available = 0;
            s->match_length = kMinMatch - 1;
            s->strstart++;
            if (bflush && !FlushBlock(s, 0)) return kNeedMore;
        } else if (s->match_available) {
            // No match at the previous position, or the current one is longer: output a single literal.
            bflush = TallyLit(s, s->window[s->strstart - 1]);
            if (bflush) FlushBlockOnly(s, 0);
            s->strstart++;
            s->lookahead--;
            if (s->strm->avail_out == 0) return kNeedMore;
        } else {
            // Nothing to compare with yet: wait for the next step to decide.
            s->match_available = 1;
            s->strstart++;
            s->lookahead--;
        }
    }
    if (s->match_available) {
        TallyLit(s, s->window[s->strstart - 1]);
        s->match_available = 0;
    }
    if (!FlushBlock(s, flush == kFinish)) return flush == kFinish ? kFinishStarted : kNeedMore;
    return flush == kFinish ? kFinishDone : kBlockDone;
}

BlockState CallCompressFunc(DeflateState* s, int flush) {
    // configuration_table[level].func
    if (s->level == 0) return DeflateStored(s, flush);
    if (s->level <= 3) return DeflateFast(s, flush);
    return DeflateSlow(s, flush);
}

}  // namespace

// ---- public API ---------------------------------------------------------------------------------------------------

const Config& Configuration(int level) { return St().config[level]; }
const TreeTables& StaticTables() { return St().t; }

// adler32 0x607260 (0x606300).
uint32_t Adler32(uint32_t adler, const uint8_t* buf, unsigned len) {
    uint32_t s1 = adler & 0xffff;
    uint32_t s2 = (adler >> 16) & 0xffff;
    if (buf == nullptr) return 1;
    while (len > 0) {
        unsigned k = len < kNmax ? len : kNmax;
        len -= k;
        while (k != 0) {
            s1 += *buf++;
            s2 += s1;
            --k;
        }
        s1 %= kBase;
        s2 %= kBase;
    }
    return (s2 << 16) | s1;
}

// deflateReset 0x605010 (0x6040b0).
int DeflateReset(Stream* strm) {
    if (strm == nullptr || strm->state == nullptr) return kStreamError;
    strm->total_in = strm->total_out = 0;
    strm->msg = nullptr;
    strm->data_type = kUnknown;
    DeflateState* s = strm->state;
    s->pending = 0;
    s->pending_out = s->pending_buf;
    if (s->noheader < 0) s->noheader = 0;  // was set to -1 by deflate(..., Z_FINISH)
    s->status = s->noheader ? kBusyState : kInitState;
    strm->adler = 1;
    s->last_flush = kNoFlush;
    TrInit(s);
    LmInit(s);
    return kOk;
}

// deflateInit2_ 0x604e10 (0x603eb0).
int DeflateInit2(Stream* strm, int level, int method, int windowBits, int memLevel, int strategy) {
    int noheader = 0;
    if (strm == nullptr) return kStreamError;
    strm->msg = nullptr;
    if (level == kDefaultCompression) level = 6;
    if (windowBits < 0) {  // undocumented feature: suppress the zlib header
        noheader = 1;
        windowBits = -windowBits;
    }
    if (memLevel < 1 || memLevel > kMaxMemLevel || method != kDeflated || windowBits < 8 || windowBits > 15 ||
        level < 0 || level > 9 || strategy < 0 || strategy > kHuffmanOnly) {
        return kStreamError;
    }
    DeflateState* s = new (std::nothrow) DeflateState();  // value-initialized: zeroed like calloc
    if (s == nullptr) return kMemError;
    strm->state = s;
    s->strm = strm;
    s->noheader = noheader;
    s->w_bits = unsigned(windowBits);
    s->w_size = 1u << s->w_bits;
    s->w_mask = s->w_size - 1;
    s->hash_bits = unsigned(memLevel) + 7;
    s->hash_size = 1u << s->hash_bits;
    s->hash_mask = s->hash_size - 1;
    s->hash_shift = (s->hash_bits + kMinMatch - 1) / kMinMatch;
    s->lit_bufsize = 1u << (memLevel + 6);  // 16K elements by default
    try {
        s->windowMem.assign(size_t(s->w_size) * 2, 0);
        s->prevMem.assign(s->w_size, 0);
        s->headMem.assign(s->hash_size, 0);
        // The pending buffer: lit_bufsize * (sizeof(ush) + 2) bytes; d_buf and l_buf overlay its upper part. Plus
        // slack the game does not have, see kPendingSlack.
        s->overlayMem.assign(size_t(s->lit_bufsize) * 2 + kPendingSlack(s->lit_bufsize) / 2, 0);
    } catch (const std::bad_alloc&) {
        // The game calls deflateEnd here, which refuses the state (status 0) and leaks it.
        strm->msg = ErrMsg(kMemError);
        delete s;
        strm->state = nullptr;
        return kMemError;
    }
    s->window = s->windowMem.data();
    s->prev = s->prevMem.data();
    s->head = s->headMem.data();
    uint16_t* overlay = s->overlayMem.data();
    s->pending_buf = reinterpret_cast<uint8_t*>(overlay);
    s->pending_buf_size = s->lit_bufsize * (sizeof(uint16_t) + 2);
    s->d_buf = overlay + s->lit_bufsize / sizeof(uint16_t);
    s->l_buf = s->pending_buf + (1 + sizeof(uint16_t)) * s->lit_bufsize;
    s->level = level;
    s->strategy = strategy;
    s->method = uint8_t(method);
    return DeflateReset(strm);
}

// deflateInit_ 0x604df0 (0x603e90).
int DeflateInit(Stream* strm, int level) {
    return DeflateInit2(strm, level, kDeflated, kMaxWbits, kDefMemLevel, kDefaultStrategy);
}

// deflate 0x605080 (0x604120).
int Deflate(Stream* strm, int flush) {
    if (strm == nullptr || strm->state == nullptr || flush > kFinish || flush < 0) return kStreamError;
    DeflateState* s = strm->state;
    if (strm->next_out == nullptr || (strm->next_in == nullptr && strm->avail_in != 0) ||
        (s->status == kFinishState && flush != kFinish)) {
        strm->msg = ErrMsg(kStreamError);
        return kStreamError;
    }
    if (strm->avail_out == 0) {
        strm->msg = ErrMsg(kBufError);
        return kBufError;
    }
    s->strm = strm;  // just in case
    const int old_flush = s->last_flush;
    s->last_flush = flush;

    // The zlib header.
    if (s->status == kInitState) {
        unsigned header = (kDeflated + ((s->w_bits - 8) << 4)) << 8;
        unsigned level_flags = unsigned((s->level - 1) >> 1);  // SAR: level 0 gives -1, clamped to 3
        if (level_flags > 3) level_flags = 3;
        header |= (level_flags << 6);
        if (s->strstart != 0) header |= 0x20;  // PRESET_DICT (never: deflateSetDictionary is not in the game)
        header += 31 - (header % 31);
        s->status = kBusyState;
        PutShortMSB(s, header);
        if (s->strstart != 0) {
            PutShortMSB(s, strm->adler >> 16);
            PutShortMSB(s, strm->adler & 0xffff);
        }
        strm->adler = 1;
    }

    // Flush as much pending output as possible.
    if (s->pending != 0) {
        FlushPending(strm);
        if (strm->avail_out == 0) {
            // avail_out is 0, deflate will be called again with more output space: not a BUF_ERROR then.
            s->last_flush = -1;
            return kOk;
        }
    } else if (strm->avail_in == 0 && flush <= old_flush && flush != kFinish) {
        // Nothing to do, or a duplicate flush.
        strm->msg = ErrMsg(kBufError);
        return kBufError;
    }
    // No more input after the first FINISH.
    if (s->status == kFinishState && strm->avail_in != 0) {
        strm->msg = ErrMsg(kBufError);
        return kBufError;
    }

    // Start a new block or continue the current one.
    if (strm->avail_in != 0 || s->lookahead != 0 || (flush != kNoFlush && s->status != kFinishState)) {
        const BlockState bstate = CallCompressFunc(s, flush);
        if (bstate == kFinishStarted || bstate == kFinishDone) s->status = kFinishState;
        if (bstate == kNeedMore || bstate == kFinishStarted) {
            if (strm->avail_out == 0) s->last_flush = -1;  // avoid BUF_ERROR next call
            return kOk;
            // With flush != NO_FLUSH and avail_out == 0 the next call must repeat the flush; at most one empty block
            // is emitted then.
        }
        if (bstate == kBlockDone) {
            if (flush == kPartialFlush) {
                TrAlign(s);
            } else {  // FULL_FLUSH or SYNC_FLUSH
                TrStoredBlock(s, nullptr, 0, 0);
                if (flush == kFullFlush) ClearHash(s);  // forget history
            }
            FlushPending(strm);
            if (strm->avail_out == 0) {
                s->last_flush = -1;  // avoid BUF_ERROR at next call
                return kOk;
            }
        }
    }
    if (flush != kFinish) return kOk;
    if (s->noheader) return kStreamEnd;

    // The zlib trailer (adler32), written only once.
    PutShortMSB(s, strm->adler >> 16);
    PutShortMSB(s, strm->adler & 0xffff);
    FlushPending(strm);
    s->noheader = -1;
    return s->pending != 0 ? kOk : kStreamEnd;
}

// deflateEnd 0x6053d0 (0x604470): Z_DATA_ERROR if the stream was freed in the middle (BUSY_STATE).
int DeflateEnd(Stream* strm) {
    if (strm == nullptr || strm->state == nullptr) return kStreamError;
    const int status = strm->state->status;
    if (status != kInitState && status != kBusyState && status != kFinishState) return kStreamError;
    delete strm->state;
    strm->state = nullptr;
    return status == kBusyState ? kDataError : kOk;
}

// compress2 0x607100 (0x6061a0).
int Compress2(uint8_t* dest, uint32_t* destLen, const uint8_t* source, uint32_t sourceLen, int level) {
    Stream stream;
    stream.next_in = source;
    stream.avail_in = sourceLen;
    stream.next_out = dest;
    stream.avail_out = *destLen;
    int err = DeflateInit(&stream, level);
    if (err != kOk) return err;
    err = Deflate(&stream, kFinish);
    if (err != kStreamEnd) {
        DeflateEnd(&stream);
        return err == kOk ? kBufError : err;
    }
    *destLen = stream.total_out;
    return DeflateEnd(&stream);
}

}  // namespace h3::res::zlib
