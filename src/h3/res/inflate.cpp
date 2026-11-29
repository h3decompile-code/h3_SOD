#include "h3/res/inflate.h"

#include "h3/res/deflate.h"

namespace h3::res {
namespace {

constexpr int kMaxBits = 15;       // maximum deflate code length
constexpr int kMaxLitCodes = 286;  // literals/lengths
constexpr int kMaxDistCodes = 30;  // distances

// Canonical Huffman code: the number of codes of each length and the symbols ordered by code.
struct Huffman {
    uint16_t count[kMaxBits + 1];
    uint16_t symbol[kMaxLitCodes + 2];
};

struct State {
    const uint8_t* in;
    size_t inLen;
    size_t inPos = 0;
    uint32_t bitBuf = 0;
    int bitCnt = 0;
    uint8_t* out;
    size_t outCap;
    size_t outPos = 0;
    bool inOverrun = false;  // the input ended before the stream
};

int Bits(State& s, int need) {
    uint32_t v = s.bitBuf;
    while (s.bitCnt < need) {
        if (s.inPos == s.inLen) { s.inOverrun = true; return 0; }
        v |= static_cast<uint32_t>(s.in[s.inPos++]) << s.bitCnt;
        s.bitCnt += 8;
    }
    s.bitBuf = v >> need;
    s.bitCnt -= need;
    return static_cast<int>(v & ((1u << need) - 1));
}

// Builds the table; returns false for an oversubscribed code (more codes than the lengths allow).
// An incomplete code is allowed (as in zlib for single-symbol distance codes).
bool Build(Huffman& h, const uint16_t* lengths, int n) {
    for (int len = 0; len <= kMaxBits; ++len) h.count[len] = 0;
    for (int sym = 0; sym < n; ++sym) h.count[lengths[sym]]++;
    if (h.count[0] == n) return true;
    int left = 1;
    for (int len = 1; len <= kMaxBits; ++len) {
        left <<= 1;
        left -= h.count[len];
        if (left < 0) return false;
    }
    uint16_t offs[kMaxBits + 1];
    offs[1] = 0;
    for (int len = 1; len < kMaxBits; ++len) offs[len + 1] = static_cast<uint16_t>(offs[len] + h.count[len]);
    for (int sym = 0; sym < n; ++sym)
        if (lengths[sym] != 0) h.symbol[offs[lengths[sym]]++] = static_cast<uint16_t>(sym);
    return true;
}

// Decodes one symbol (deflate codes are written most significant bit first). -1 - no such code, -2 - input ran out.
int Decode(State& s, const Huffman& h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= kMaxBits; ++len) {
        code |= Bits(s, 1);
        if (s.inOverrun) return -2;
        int count = h.count[len];
        if (code - count < first) return h.symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

constexpr uint16_t kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                   35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint16_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
                                    1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint16_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

InflateStatus Codes(State& s, const Huffman& lit, const Huffman& dist) {
    for (;;) {
        int sym = Decode(s, lit);
        if (sym == -2) return InflateStatus::BufError;
        if (sym < 0) return InflateStatus::DataError;
        if (sym < 256) {
            if (s.outPos == s.outCap) return InflateStatus::BufError;
            s.out[s.outPos++] = static_cast<uint8_t>(sym);
        } else if (sym == 256) {
            return InflateStatus::Ok;
        } else {
            sym -= 257;
            if (sym >= 29) return InflateStatus::DataError;
            size_t len = kLenBase[sym] + Bits(s, kLenExtra[sym]);
            int dsym = Decode(s, dist);
            if (dsym == -2 || s.inOverrun) return InflateStatus::BufError;
            if (dsym < 0 || dsym >= 30) return InflateStatus::DataError;
            size_t d = kDistBase[dsym] + Bits(s, kDistExtra[dsym]);
            if (s.inOverrun) return InflateStatus::BufError;
            if (d > s.outPos) return InflateStatus::DataError;
            if (s.outCap - s.outPos < len) return InflateStatus::BufError;
            for (; len; --len, ++s.outPos) s.out[s.outPos] = s.out[s.outPos - d];
        }
    }
}

InflateStatus Stored(State& s) {
    s.bitBuf = 0;  // byte alignment
    s.bitCnt = 0;
    if (s.inLen - s.inPos < 4) return InflateStatus::BufError;
    size_t len = s.in[s.inPos] | (s.in[s.inPos + 1] << 8);
    size_t nlen = s.in[s.inPos + 2] | (s.in[s.inPos + 3] << 8);
    s.inPos += 4;
    if (len != (~nlen & 0xffff)) return InflateStatus::DataError;
    if (s.inLen - s.inPos < len) return InflateStatus::BufError;
    if (s.outCap - s.outPos < len) return InflateStatus::BufError;
    for (size_t i = 0; i < len; ++i) s.out[s.outPos++] = s.in[s.inPos++];
    return InflateStatus::Ok;
}

InflateStatus Fixed(State& s) {
    static Huffman lit, dist;
    static bool ready = false;
    if (!ready) {
        uint16_t lengths[288];
        int sym = 0;
        for (; sym < 144; ++sym) lengths[sym] = 8;
        for (; sym < 256; ++sym) lengths[sym] = 9;
        for (; sym < 280; ++sym) lengths[sym] = 7;
        for (; sym < 288; ++sym) lengths[sym] = 8;
        Build(lit, lengths, 288);
        for (sym = 0; sym < 30; ++sym) lengths[sym] = 5;
        Build(dist, lengths, 30);
        ready = true;
    }
    return Codes(s, lit, dist);
}

InflateStatus Dynamic(State& s) {
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    uint16_t lengths[kMaxLitCodes + kMaxDistCodes];
    int nlen = Bits(s, 5) + 257;
    int ndist = Bits(s, 5) + 1;
    int ncode = Bits(s, 4) + 4;
    if (s.inOverrun) return InflateStatus::BufError;
    if (nlen > kMaxLitCodes || ndist > kMaxDistCodes) return InflateStatus::DataError;
    int i = 0;
    for (; i < ncode; ++i) lengths[order[i]] = static_cast<uint16_t>(Bits(s, 3));
    for (; i < 19; ++i) lengths[order[i]] = 0;
    if (s.inOverrun) return InflateStatus::BufError;
    Huffman lencode, distcode;
    if (!Build(lencode, lengths, 19)) return InflateStatus::DataError;
    int index = 0;
    while (index < nlen + ndist) {
        int sym = Decode(s, lencode);
        if (sym == -2) return InflateStatus::BufError;
        if (sym < 0) return InflateStatus::DataError;
        if (sym < 16) {
            lengths[index++] = static_cast<uint16_t>(sym);
        } else {
            uint16_t len = 0;
            int rep;
            if (sym == 16) {
                if (index == 0) return InflateStatus::DataError;
                len = lengths[index - 1];
                rep = 3 + Bits(s, 2);
            } else if (sym == 17) {
                rep = 3 + Bits(s, 3);
            } else {
                rep = 11 + Bits(s, 7);
            }
            if (s.inOverrun) return InflateStatus::BufError;
            if (index + rep > nlen + ndist) return InflateStatus::DataError;
            while (rep--) lengths[index++] = len;
        }
    }
    if (lengths[256] == 0) return InflateStatus::DataError;  // no end-of-block code
    if (!Build(lencode, lengths, nlen)) return InflateStatus::DataError;
    if (!Build(distcode, lengths + nlen, ndist)) return InflateStatus::DataError;
    return Codes(s, lencode, distcode);
}

}  // namespace

InflateStatus Uncompress(uint8_t* dest, size_t* destLen, const uint8_t* source, size_t sourceLen) {
    State s{source, sourceLen};
    s.out = dest;
    s.outCap = *destLen;
    *destLen = 0;
    if (sourceLen < 2) return InflateStatus::BufError;
    // zlib header: method 8 (deflate), window <= 32K, header checksum, preset dictionary not supported.
    uint8_t cmf = source[0], flg = source[1];
    if ((cmf & 0x0f) != 8 || (cmf >> 4) > 7 || ((cmf << 8) | flg) % 31 != 0 || (flg & 0x20)) return InflateStatus::DataError;
    s.inPos = 2;
    int last;
    do {
        last = Bits(s, 1);
        int type = Bits(s, 2);
        if (s.inOverrun) return InflateStatus::BufError;
        InflateStatus st = type == 0 ? Stored(s) : type == 1 ? Fixed(s) : type == 2 ? Dynamic(s) : InflateStatus::DataError;
        if (st != InflateStatus::Ok) { *destLen = s.outPos; return st; }
    } while (!last);
    *destLen = s.outPos;
    // Adler-32 after the stream (big-endian), from a byte boundary.
    if (s.inLen - s.inPos < 4) return InflateStatus::BufError;
    uint32_t want = (uint32_t(s.in[s.inPos]) << 24) | (uint32_t(s.in[s.inPos + 1]) << 16) |
                    (uint32_t(s.in[s.inPos + 2]) << 8) | s.in[s.inPos + 3];
    if (want != zlib::Adler32(1, dest, unsigned(s.outPos))) return InflateStatus::DataError;
    return InflateStatus::Ok;
}

InflateStatus InflateRaw(uint8_t* dest, size_t* destLen, const uint8_t* source, size_t sourceLen, size_t* consumed,
                         bool* inputEnded) {
    State s{source, sourceLen};
    struct Report {  // inputEnded - set on function exit
        State& s;
        bool* flag;
        ~Report() { if (flag) *flag = s.inOverrun; }
    } report{s, inputEnded};
    s.out = dest;
    s.outCap = *destLen;
    *destLen = 0;
    *consumed = 0;
    int last;
    do {
        last = Bits(s, 1);
        int type = Bits(s, 2);
        if (s.inOverrun) { *consumed = s.inPos; return InflateStatus::BufError; }
        InflateStatus st = type == 0 ? Stored(s) : type == 1 ? Fixed(s) : type == 2 ? Dynamic(s) : InflateStatus::DataError;
        if (st != InflateStatus::Ok) { *destLen = s.outPos; *consumed = s.inPos; return st; }
    } while (!last);
    *destLen = s.outPos;
    *consumed = s.inPos;
    return InflateStatus::Ok;
}

uint32_t Crc32(const uint8_t* p, size_t n, uint32_t crc) {
    struct Table {
        uint32_t v[256];
        Table() {
            for (uint32_t i = 0; i < 256; ++i) {
                uint32_t c = i;
                for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                v[i] = c;
            }
        }
    };
    static const Table t;  // thread-safe initialization
    const uint32_t* table = t.v;
    crc = ~crc;
    while (n--) crc = table[(crc ^ *p++) & 0xff] ^ (crc >> 8);
    return ~crc;
}

}  // namespace h3::res
