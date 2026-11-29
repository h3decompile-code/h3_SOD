// zlib 1.1.3's inflate, ported literally (see zinflate.h). The structure, the state names and the macros are zlib's,
// so each piece can be read next to the original source; comments note what matters for the game's behaviour.
#include "h3/res/zinflate.h"

#include <cstdlib>
#include <cstring>

namespace h3::res::zlib {

namespace {

using Byte = uint8_t;
using uInt = unsigned;
using uLong = unsigned long;

void* ZAlloc(uInt items, uInt size) { return std::calloc(items, size); }  // zcalloc
void ZFree(void* p) { std::free(p); }                                     // zcfree

constexpr uInt kMany = 1440;  // MANY: the hufts of one dynamic block's trees
constexpr int kBmax = 15;     // BMAX: the longest code

const uInt kInflateMask[17] = {0x0000, 0x0001, 0x0003, 0x0007, 0x000f, 0x001f, 0x003f, 0x007f, 0x00ff,
                               0x01ff, 0x03ff, 0x07ff, 0x0fff, 0x1fff, 0x3fff, 0x7fff, 0xffff};

// ---- inftrees.c ----

const uInt kCplens[31] = {3,  4,  5,  6,  7,  8,  9,  10, 11, 13,  15,  17,  19,  23,  27, 31,
                          35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258, 0, 0};
const uInt kCplext[31] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                          3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0, 112, 112};  // 112: invalid
const uInt kCpdist[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,    65,    97,    129,
                          193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const uInt kCpdext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

// huft_build: the multi-level decoding tables of a code. Z_OK, Z_BUF_ERROR (incomplete, tables built anyway),
// Z_DATA_ERROR (oversubscribed), Z_MEM_ERROR (past the hufts space).
int HuftBuild(const uInt* b, uInt n, uInt s, const uInt* d, const uInt* e, Huft** t, uInt* m, Huft* hp, uInt* hn,
              uInt* v) {
    uInt a;               // counter for codes of length k
    uInt c[kBmax + 1];    // bit length count table
    uInt f;               // i repeats in table every f entries
    int g;                // maximum code length
    int h;                // table level
    uInt i;               // counter, current code
    uInt j;               // counter
    int k;                // number of bits in current code
    int l;                // bits per table (returned in m)
    uInt mask;            // (1 << w) - 1
    const uInt* p;        // pointer into c[], b[], or v[]
    Huft* q;              // points to current table
    Huft r{};             // table entry for structure assignment (its base is kept between entries)
    Huft* u[kBmax];       // table stack
    int w;                // bits before this table == (l * h)
    uInt x[kBmax + 1];    // bit offsets, then code stack
    uInt* xp;             // pointer into x
    int y;                // number of dummy codes added
    uInt z;               // number of entries in current table

    for (int ci = 0; ci <= kBmax; ++ci) c[ci] = 0;
    p = b;
    i = n;
    do {
        c[*p++]++;
    } while (--i);
    if (c[0] == n) {  // null input: all zero length codes
        *t = nullptr;
        *m = 0;
        return kOk;
    }
    // Find minimum and maximum length, bound *m by those.
    l = int(*m);
    for (j = 1; j <= uInt(kBmax); j++)
        if (c[j]) break;
    k = int(j);  // minimum code length
    if (uInt(l) < j) l = int(j);
    for (i = kBmax; i; i--)
        if (c[i]) break;
    g = int(i);  // maximum code length
    if (uInt(l) > i) l = int(i);
    *m = uInt(l);
    // Adjust last length count to fill out codes, if needed.
    for (y = 1 << j; j < i; j++, y <<= 1)
        if ((y -= int(c[j])) < 0) return kDataError;
    if ((y -= int(c[i])) < 0) return kDataError;
    c[i] += uInt(y);
    // Generate starting offsets into the value table for each length.
    x[1] = j = 0;
    const uInt* pc = c + 1;
    xp = x + 2;
    while (--i) *xp++ = (j += *pc++);  // i == g from above
    // Make a table of values in order of bit lengths.
    p = b;
    i = 0;
    do {
        if ((j = *p++) != 0) v[x[j]++] = i;
    } while (++i < n);
    n = x[g];  // set n to length of v
    // Generate the Huffman codes and for each, make the table entries.
    x[0] = i = 0;  // first Huffman code is zero
    p = v;         // grab values in bit order
    h = -1;        // no tables yet: level -1
    w = -l;        // bits decoded == (l * h)
    u[0] = nullptr;
    q = nullptr;
    z = 0;
    for (; k <= g; k++) {
        a = c[k];
        while (a--) {
            // Here i is the Huffman code of length k bits for value *p; make tables up to the required level.
            while (k > w + l) {
                h++;
                w += l;  // previous table always l bits
                // Compute the minimum size table less than or equal to l bits.
                z = uInt(g - w);
                z = z > uInt(l) ? uInt(l) : z;  // table size upper limit
                if ((f = 1u << (j = uInt(k - w))) > a + 1) {  // try a k-w bit table
                    f -= a + 1;  // deduct codes from patterns left
                    uInt* cp = c + k;
                    if (j < z)
                        while (++j < z) {  // try smaller tables up to z bits
                            if ((f <<= 1) <= *++cp) break;  // enough codes to use up j bits
                            f -= *cp;  // else deduct codes from patterns
                        }
                }
                z = 1u << j;  // table entries for j-bit table
                if (*hn + z > kMany) return kMemError;
                u[h] = q = hp + *hn;
                *hn += z;
                if (h) {  // connect to the last table
                    x[h] = i;  // save pattern for backing up
                    r.bits = Byte(l);  // bits to dump before this table
                    r.exop = Byte(j);  // bits in this table
                    j = i >> (w - l);
                    r.base = uInt(q - u[h - 1] - j);  // offset to this table
                    u[h - 1][j] = r;
                } else {
                    *t = q;  // first table is returned result
                }
            }
            // Set up the table entry in r.
            r.bits = Byte(k - w);
            if (p >= v + n) {
                r.exop = 128 + 64;  // out of values: invalid code (base kept from the last entry)
            } else if (*p < s) {
                r.exop = Byte(*p < 256 ? 0 : 32 + 64);  // 256 is end-of-block
                r.base = *p++;
            } else {
                r.exop = Byte(e[*p - s] + 16 + 64);  // non-simple: look up in lists
                r.base = d[*p++ - s];
            }
            // Fill code-like entries with r.
            f = 1u << (k - w);
            for (j = i >> w; j < z; j += f) q[j] = r;
            // Backwards increment the k-bit code i.
            for (j = 1u << (k - 1); i & j; j >>= 1) i ^= j;
            i ^= j;
            // Back up over finished tables.
            mask = (1u << w) - 1;
            while ((i & mask) != x[h]) {
                h--;
                w -= l;
                mask = (1u << w) - 1;
            }
        }
    }
    return y != 0 && g != 1 ? kBufError : kOk;  // Z_BUF_ERROR: an incomplete table
}

int InflateTreesBits(uInt* c, uInt* bb, Huft** tb, Huft* hp, InflateStream* z) {
    uInt hn = 0;
    uInt* v = static_cast<uInt*>(ZAlloc(19, sizeof(uInt)));
    int r = HuftBuild(c, 19, 19, nullptr, nullptr, tb, bb, hp, &hn, v);
    if (r == kDataError) {
        z->msg = "oversubscribed dynamic bit lengths tree";
    } else if (r == kBufError || *bb == 0) {
        z->msg = "incomplete dynamic bit lengths tree";
        r = kDataError;
    }
    ZFree(v);
    return r;
}

int InflateTreesDynamic(uInt nl, uInt nd, uInt* c, uInt* bl, uInt* bd, Huft** tl, Huft** td, Huft* hp,
                        InflateStream* z) {
    uInt hn = 0;
    uInt* v = static_cast<uInt*>(ZAlloc(288, sizeof(uInt)));
    int r = HuftBuild(c, nl, 257, kCplens, kCplext, tl, bl, hp, &hn, v);
    if (r != kOk || *bl == 0) {
        if (r == kDataError) {
            z->msg = "oversubscribed literal/length tree";
        } else if (r != kMemError) {
            z->msg = "incomplete literal/length tree";
            r = kDataError;
        }
        ZFree(v);
        return r;
    }
    r = HuftBuild(c + nl, nd, 0, kCpdist, kCpdext, td, bd, hp, &hn, v);
    if (r != kOk || (*bd == 0 && nl > 257)) {
        if (r == kDataError) {
            z->msg = "oversubscribed distance tree";
        } else if (r == kBufError) {
            z->msg = "incomplete distance tree";
            r = kDataError;
        } else if (r != kMemError) {
            z->msg = "empty distance tree with lengths";
            r = kDataError;
        }
        ZFree(v);
        return r;
    }
    ZFree(v);
    return kOk;
}

// The fixed tables (inffixed.h was made by huft_build from these lengths).
struct FixedTables {
    Huft mem[544];
    Huft* tl = nullptr;
    Huft* td = nullptr;
    uInt bl = 9, bd = 5;
    FixedTables() {
        std::memset(mem, 0, sizeof mem);
        uInt c[288], v[288], f = 0;
        int k = 0;
        for (; k < 144; k++) c[k] = 8;
        for (; k < 256; k++) c[k] = 9;
        for (; k < 280; k++) c[k] = 7;
        for (; k < 288; k++) c[k] = 8;
        HuftBuild(c, 288, 257, kCplens, kCplext, &tl, &bl, mem, &f, v);
        for (k = 0; k < 30; k++) c[k] = 5;
        HuftBuild(c, 30, 0, kCpdist, kCpdext, &td, &bd, mem, &f, v);
    }
};
const FixedTables& FixedCodes() {
    static const FixedTables t;
    return t;
}

// ---- infblock.h / infcodes.c state ----

enum BlockMode { TYPE, LENS, STORED, TABLE, BTREE, DTREE, CODES, DRY, BDONE, BBAD };
enum CodesMode { START, LEN, LENEXT, DIST, DISTEXT, COPY, LIT, WASH, CEND, BADCODE };

struct CodesState {
    CodesMode mode;
    uInt len;
    struct {
        const Huft* tree;  // LEN, DIST: where in the tree
        uInt need;         // bits needed
    } code;
    uInt lit;
    struct {
        uInt get;   // bits to get for extra
        uInt dist;  // distance back to copy from
    } copy;
    Byte lbits, dbits;
    const Huft* ltree;
    const Huft* dtree;
};

using CheckFn = uint32_t (*)(uint32_t, const uint8_t*, unsigned);

struct BlocksState {
    BlockMode mode;
    uInt left;  // STORED: bytes left to copy
    struct {
        uInt table;      // table lengths (14 bits)
        uInt index;      // index into blens (or border)
        uInt* blens;     // bit lengths of codes
        uInt bb;         // bit length tree depth
        Huft* tb;        // bit length decoding tree
    } trees;
    CodesState* codes;
    uInt last;
    uInt bitk;
    uLong bitb;
    Huft* hufts;
    Byte* window;
    Byte* end;
    Byte* read;
    Byte* write;
    CheckFn checkfn;
    uLong check;
};

CodesState* InflateCodesNew(uInt bl, uInt bd, const Huft* tl, const Huft* td) {
    CodesState* c = static_cast<CodesState*>(ZAlloc(1, sizeof(CodesState)));
    if (c) {
        c->mode = START;
        c->lbits = Byte(bl);
        c->dbits = Byte(bd);
        c->ltree = tl;
        c->dtree = td;
    }
    return c;
}

// ---- infutil.c ----

// inflate_flush: copy as much as possible from the sliding window to the output area.
int InflateFlush(BlocksState* s, InflateStream* z, int r) {
    uInt n;
    Byte* p = z->next_out;
    Byte* q = s->read;
    n = uInt((q <= s->write ? s->write : s->end) - q);
    if (n > z->avail_out) n = z->avail_out;
    if (n && r == kBufError) r = kOk;
    z->avail_out -= n;
    z->total_out += n;
    if (s->checkfn) z->adler = s->check = s->checkfn(uint32_t(s->check), q, n);
    std::memcpy(p, q, n);
    p += n;
    q += n;
    if (q == s->end) {  // more to copy at the beginning of the window
        q = s->window;
        if (s->write == s->end) s->write = s->window;
        n = uInt(s->write - q);
        if (n > z->avail_out) n = z->avail_out;
        if (n && r == kBufError) r = kOk;
        z->avail_out -= n;
        z->total_out += n;
        if (s->checkfn) z->adler = s->check = s->checkfn(uint32_t(s->check), q, n);
        std::memcpy(p, q, n);
        p += n;
        q += n;
    }
    z->next_out = p;
    s->read = q;
    return r;
}

// infutil.h's macros.
#define UPDBITS { s->bitb = b; s->bitk = k; }
#define UPDIN { z->avail_in = n; z->total_in += uInt(p - z->next_in); z->next_in = p; }
#define UPDOUT { s->write = q; }
#define UPDATE { UPDBITS UPDIN UPDOUT }
#define LEAVE { UPDATE return InflateFlush(s, z, r); }
#define LOADIN { p = z->next_in; n = z->avail_in; b = s->bitb; k = s->bitk; }
#define NEEDBYTE { if (n) r = kOk; else LEAVE }
#define NEXTBYTE (n--, *p++)
#define NEEDBITS(j) { while (k < (j)) { NEEDBYTE; b |= uLong(NEXTBYTE) << k; k += 8; } }
#define DUMPBITS(j) { b >>= (j); k -= (j); }
#define WAVAIL uInt(q < s->read ? s->read - q - 1 : s->end - q)
#define LOADOUT { q = s->write; m = WAVAIL; }
#define WRAP { if (q == s->end && s->read != s->window) { q = s->window; m = WAVAIL; } }
#define FLUSH { UPDOUT r = InflateFlush(s, z, r); LOADOUT }
#define NEEDOUT { if (m == 0) { WRAP if (m == 0) { FLUSH WRAP if (m == 0) LEAVE } } r = kOk; }
#define OUTBYTE(a) { *q++ = Byte(a); m--; }
#define LOAD { LOADIN LOADOUT }

// ---- inffast.c ----

#define GRABBITS(j) { while (k < (j)) { b |= uLong(NEXTBYTE) << k; k += 8; } }
#define UNGRAB { c = z->avail_in - n; c = (k >> 3) < c ? k >> 3 : c; n += c; p -= c; k -= c << 3; }

// inflate_fast: called with at least 258 bytes of window space and 10 input bytes.
int InflateFast(uInt bl, uInt bd, const Huft* tl, const Huft* td, BlocksState* s, InflateStream* z) {
    const Huft* t;
    uInt e;
    uLong b;
    uInt k;
    const Byte* p;
    uInt n;
    Byte* q;
    uInt m;
    uInt ml, md;
    uInt c;
    uInt d;
    const Byte* r;

    LOAD
    ml = kInflateMask[bl];
    md = kInflateMask[bd];
    do {
        GRABBITS(20)  // max bits for literal/length code
        if ((e = (t = tl + (uInt(b) & ml))->exop) == 0) {
            DUMPBITS(t->bits)
            *q++ = Byte(t->base);
            m--;
            continue;
        }
        do {
            DUMPBITS(t->bits)
            if (e & 16) {
                // Extra bits for the length.
                e &= 15;
                c = t->base + (uInt(b) & kInflateMask[e]);
                DUMPBITS(e)
                // The distance base.
                GRABBITS(15)
                e = (t = td + (uInt(b) & md))->exop;
                do {
                    DUMPBITS(t->bits)
                    if (e & 16) {
                        e &= 15;
                        GRABBITS(e)  // up to 13 extra bits
                        d = t->base + (uInt(b) & kInflateMask[e]);
                        DUMPBITS(e)
                        // The copy.
                        m -= c;
                        if (uInt(q - s->window) >= d) {  // offset before dest: just copy
                            r = q - d;
                            *q++ = *r++;
                            c--;
                            *q++ = *r++;
                            c--;
                        } else {  // offset after destination (the window's end: zeroes before the first wrap)
                            e = d - uInt(q - s->window);
                            r = s->end - e;
                            if (c > e) {
                                c -= e;
                                do {
                                    *q++ = *r++;
                                } while (--e);
                                r = s->window;
                            }
                        }
                        do {
                            *q++ = *r++;
                        } while (--c);
                        break;
                    } else if ((e & 64) == 0) {
                        t += t->base;
                        e = (t += (uInt(b) & kInflateMask[e]))->exop;
                    } else {
                        z->msg = "invalid distance code";
                        UNGRAB
                        UPDATE
                        return kDataError;
                    }
                } while (true);
                break;
            }
            if ((e & 64) == 0) {
                t += t->base;
                if ((e = (t += (uInt(b) & kInflateMask[e]))->exop) == 0) {
                    DUMPBITS(t->bits)
                    *q++ = Byte(t->base);
                    m--;
                    break;
                }
            } else if (e & 32) {
                UNGRAB
                UPDATE
                return kStreamEnd;
            } else {
                z->msg = "invalid literal/length code";
                UNGRAB
                UPDATE
                return kDataError;
            }
        } while (true);
    } while (m >= 258 && n >= 10);
    UNGRAB
    UPDATE
    return kOk;
}

// ---- infcodes.c ----

int InflateCodes(BlocksState* s, InflateStream* z, int r) {
    uInt j;
    const Huft* t;
    uInt e;
    uLong b;
    uInt k;
    const Byte* p;
    uInt n;
    Byte* q;
    uInt m;
    Byte* f;
    CodesState* c = s->codes;

    LOAD
    while (true) switch (c->mode) {
        case START:
            if (m >= 258 && n >= 10) {
                UPDATE
                r = InflateFast(c->lbits, c->dbits, c->ltree, c->dtree, s, z);
                LOAD
                if (r != kOk) {
                    c->mode = r == kStreamEnd ? WASH : BADCODE;
                    break;
                }
            }
            c->code.need = c->lbits;
            c->code.tree = c->ltree;
            c->mode = LEN;
            [[fallthrough]];
        case LEN:
            j = c->code.need;
            NEEDBITS(j)
            t = c->code.tree + (uInt(b) & kInflateMask[j]);
            DUMPBITS(t->bits)
            e = uInt(t->exop);
            if (e == 0) {  // literal
                c->lit = t->base;
                c->mode = LIT;
                break;
            }
            if (e & 16) {  // length
                c->copy.get = e & 15;
                c->len = t->base;
                c->mode = LENEXT;
                break;
            }
            if ((e & 64) == 0) {  // next table
                c->code.need = e;
                c->code.tree = t + t->base;
                break;
            }
            if (e & 32) {  // end of block
                c->mode = WASH;
                break;
            }
            c->mode = BADCODE;
            z->msg = "invalid literal/length code";
            r = kDataError;
            LEAVE
        case LENEXT:
            j = c->copy.get;
            NEEDBITS(j)
            c->len += uInt(b) & kInflateMask[j];
            DUMPBITS(j)
            c->code.need = c->dbits;
            c->code.tree = c->dtree;
            c->mode = DIST;
            [[fallthrough]];
        case DIST:
            j = c->code.need;
            NEEDBITS(j)
            t = c->code.tree + (uInt(b) & kInflateMask[j]);
            DUMPBITS(t->bits)
            e = uInt(t->exop);
            if (e & 16) {  // distance
                c->copy.get = e & 15;
                c->copy.dist = t->base;
                c->mode = DISTEXT;
                break;
            }
            if ((e & 64) == 0) {  // next table
                c->code.need = e;
                c->code.tree = t + t->base;
                break;
            }
            c->mode = BADCODE;
            z->msg = "invalid distance code";
            r = kDataError;
            LEAVE
        case DISTEXT:
            j = c->copy.get;
            NEEDBITS(j)
            c->copy.dist += uInt(b) & kInflateMask[j];
            DUMPBITS(j)
            c->mode = COPY;
            [[fallthrough]];
        case COPY:
            f = uInt(q - s->window) < c->copy.dist ? s->end - (c->copy.dist - uInt(q - s->window)) : q - c->copy.dist;
            while (c->len) {
                NEEDOUT
                OUTBYTE(*f++)
                if (f == s->end) f = s->window;
                c->len--;
            }
            c->mode = START;
            break;
        case LIT:
            NEEDOUT
            OUTBYTE(c->lit)
            c->mode = START;
            break;
        case WASH:
            if (k > 7) {  // return the unused byte, if any
                k -= 8;
                n++;
                p--;
            }
            FLUSH
            if (s->read != s->write) LEAVE
            c->mode = CEND;
            [[fallthrough]];
        case CEND:
            r = kStreamEnd;
            LEAVE
        case BADCODE:
            r = kDataError;
            LEAVE
        default:
            r = kStreamError;
            LEAVE
    }
}

// ---- infblock.c ----

const uInt kBorder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

void InflateBlocksReset(BlocksState* s, InflateStream* z, uLong* c) {
    if (c) *c = s->check;
    if (s->mode == BTREE || s->mode == DTREE) ZFree(s->trees.blens);
    if (s->mode == CODES) ZFree(s->codes);
    s->mode = TYPE;
    s->bitk = 0;
    s->bitb = 0;
    s->read = s->write = s->window;
    if (s->checkfn) z->adler = s->check = s->checkfn(0, nullptr, 0);
}

BlocksState* InflateBlocksNew(InflateStream* z, CheckFn c, uInt w) {
    BlocksState* s = static_cast<BlocksState*>(ZAlloc(1, sizeof(BlocksState)));
    if (!s) return s;
    s->hufts = static_cast<Huft*>(ZAlloc(sizeof(Huft), kMany));
    s->window = static_cast<Byte*>(ZAlloc(1, w));  // zeroed: a distance past the output's start reads zeroes
    s->end = s->window + w;
    s->checkfn = c;
    s->mode = TYPE;
    InflateBlocksReset(s, z, nullptr);
    return s;
}

int InflateBlocks(BlocksState* s, InflateStream* z, int r) {
    uInt t;
    uLong b;
    uInt k;
    const Byte* p;
    uInt n;
    Byte* q;
    uInt m;

    LOAD
    while (true) switch (s->mode) {
        case TYPE:
            NEEDBITS(3)
            t = uInt(b) & 7;
            s->last = t & 1;
            switch (t >> 1) {
                case 0:  // stored
                    DUMPBITS(3)
                    t = k & 7;  // go to the byte boundary
                    DUMPBITS(t)
                    s->mode = LENS;
                    break;
                case 1: {  // fixed
                    const FixedTables& fx = FixedCodes();
                    s->codes = InflateCodesNew(fx.bl, fx.bd, fx.tl, fx.td);
                    DUMPBITS(3)
                    s->mode = CODES;
                    break;
                }
                case 2:  // dynamic
                    DUMPBITS(3)
                    s->mode = TABLE;
                    break;
                case 3:  // illegal
                    DUMPBITS(3)
                    s->mode = BBAD;
                    z->msg = "invalid block type";
                    r = kDataError;
                    LEAVE
            }
            break;
        case LENS:
            NEEDBITS(32)
            if ((((~b) >> 16) & 0xffff) != (b & 0xffff)) {
                s->mode = BBAD;
                z->msg = "invalid stored block lengths";
                r = kDataError;
                LEAVE
            }
            s->left = uInt(b) & 0xffff;
            b = k = 0;  // dump bits
            s->mode = s->left ? STORED : (s->last ? DRY : TYPE);
            break;
        case STORED:
            if (n == 0) LEAVE
            NEEDOUT
            t = s->left;
            if (t > n) t = n;
            if (t > m) t = m;
            std::memcpy(q, p, t);
            p += t;
            n -= t;
            q += t;
            m -= t;
            if ((s->left -= t) != 0) break;
            s->mode = s->last ? DRY : TYPE;
            break;
        case TABLE:
            NEEDBITS(14)
            s->trees.table = t = uInt(b) & 0x3fff;
            if ((t & 0x1f) > 29 || ((t >> 5) & 0x1f) > 29) {
                s->mode = BBAD;
                z->msg = "too many length or distance symbols";
                r = kDataError;
                LEAVE
            }
            t = 258 + (t & 0x1f) + ((t >> 5) & 0x1f);
            s->trees.blens = static_cast<uInt*>(ZAlloc(t, sizeof(uInt)));
            DUMPBITS(14)
            s->trees.index = 0;
            s->mode = BTREE;
            [[fallthrough]];
        case BTREE:
            while (s->trees.index < 4 + (s->trees.table >> 10)) {
                NEEDBITS(3)
                s->trees.blens[kBorder[s->trees.index++]] = uInt(b) & 7;
                DUMPBITS(3)
            }
            while (s->trees.index < 19) s->trees.blens[kBorder[s->trees.index++]] = 0;
            s->trees.bb = 7;
            t = uInt(InflateTreesBits(s->trees.blens, &s->trees.bb, &s->trees.tb, s->hufts, z));
            if (t != kOk) {
                ZFree(s->trees.blens);
                s->trees.blens = nullptr;  // see DTREE below
                r = int(t);
                if (r == kDataError) s->mode = BBAD;
                LEAVE
            }
            s->trees.index = 0;
            s->mode = DTREE;
            [[fallthrough]];
        case DTREE:
            while (t = s->trees.table, s->trees.index < 258 + (t & 0x1f) + ((t >> 5) & 0x1f)) {
                const Huft* h;
                uInt i, j, c;
                t = s->trees.bb;
                NEEDBITS(t)
                h = s->trees.tb + (uInt(b) & kInflateMask[t]);
                t = h->bits;
                c = h->base;  // the entry's operation is not tested (an invalid entry repeats its base)
                if (c < 16) {
                    DUMPBITS(t)
                    s->trees.blens[s->trees.index++] = c;
                } else {  // c == 16..18
                    i = c == 18 ? 7 : c - 14;
                    j = c == 18 ? 11 : 3;
                    NEEDBITS(t + i)
                    DUMPBITS(t)
                    j += uInt(b) & kInflateMask[i];
                    DUMPBITS(i)
                    i = s->trees.index;
                    t = s->trees.table;
                    if (i + j > 258 + (t & 0x1f) + ((t >> 5) & 0x1f) || (c == 16 && i < 1)) {
                        ZFree(s->trees.blens);
                        s->mode = BBAD;
                        z->msg = "invalid bit length repeat";
                        r = kDataError;
                        LEAVE
                    }
                    c = c == 16 ? s->trees.blens[i - 1] : 0;
                    do {
                        s->trees.blens[i++] = c;
                    } while (--j);
                    s->trees.index = i;
                }
            }
            s->trees.tb = nullptr;
            {
                uInt bl = 9, bd = 6;  // must be <= 9 for lookahead assumptions
                Huft *tl, *td;
                t = s->trees.table;
                t = uInt(InflateTreesDynamic(257 + (t & 0x1f), 1 + ((t >> 5) & 0x1f), s->trees.blens, &bl, &bd, &tl,
                                             &td, s->hufts, z));
                ZFree(s->trees.blens);
                // 1.1.3 leaves the freed pointer here: a Z_MEM_ERROR (trees past MANY hufts) keeps the mode DTREE and
                // inflate_blocks_reset frees it again (CVE-2002-0059, a double free: undefined). Not reproduced.
                s->trees.blens = nullptr;
                if (t != kOk) {
                    if (t == uInt(kDataError)) s->mode = BBAD;
                    r = int(t);
                    LEAVE
                }
                s->codes = InflateCodesNew(bl, bd, tl, td);
            }
            s->mode = CODES;
            [[fallthrough]];
        case CODES:
            UPDATE
            if ((r = InflateCodes(s, z, r)) != kStreamEnd) return InflateFlush(s, z, r);
            r = kOk;
            ZFree(s->codes);
            LOAD
            if (!s->last) {
                s->mode = TYPE;
                break;
            }
            s->mode = DRY;
            [[fallthrough]];
        case DRY:
            FLUSH
            if (s->read != s->write) LEAVE
            s->mode = BDONE;
            [[fallthrough]];
        case BDONE:
            r = kStreamEnd;
            LEAVE
        case BBAD:
            r = kDataError;
            LEAVE
        default:
            r = kStreamError;
            LEAVE
    }
}

void InflateBlocksFree(BlocksState* s, InflateStream* z) {
    InflateBlocksReset(s, z, nullptr);
    ZFree(s->window);
    ZFree(s->hufts);
    ZFree(s);
}

#undef UPDBITS
#undef UPDIN
#undef UPDOUT
#undef UPDATE
#undef LEAVE
#undef LOADIN
#undef NEEDBYTE
#undef NEXTBYTE
#undef NEEDBITS
#undef DUMPBITS
#undef WAVAIL
#undef LOADOUT
#undef WRAP
#undef FLUSH
#undef NEEDOUT
#undef OUTBYTE
#undef LOAD
#undef GRABBITS
#undef UNGRAB

}  // namespace

// ---- inflate.c ----

enum InflateMode { METHOD, FLAG, DICT4, DICT3, DICT2, DICT1, DICT0, BLOCKS, CHECK4, CHECK3, CHECK2, CHECK1, DONE, BAD };

struct InflateState {
    InflateMode mode;
    uInt method;  // FLAG: the method byte
    struct {
        uLong was;   // computed check value
        uLong need;  // stream check value
    } check;
    uInt marker;
    int nowrap;
    uInt wbits;
    BlocksState* blocks;
};

int InflateReset(InflateStream* z) {
    if (!z || !z->state) return kStreamError;
    z->total_in = z->total_out = 0;
    z->msg = nullptr;
    z->state->mode = z->state->nowrap ? BLOCKS : METHOD;
    InflateBlocksReset(z->state->blocks, z, nullptr);
    return kOk;
}

int InflateEnd(InflateStream* z) {
    if (!z || !z->state) return kStreamError;
    if (z->state->blocks) InflateBlocksFree(z->state->blocks, z);
    ZFree(z->state);
    z->state = nullptr;
    return kOk;
}

int InflateInit2(InflateStream* z, int w) {
    if (!z) return kStreamError;
    z->msg = nullptr;
    z->state = static_cast<InflateState*>(ZAlloc(1, sizeof(InflateState)));
    z->state->blocks = nullptr;
    z->state->nowrap = 0;
    if (w < 0) {
        w = -w;
        z->state->nowrap = 1;
    }
    if (w < 8 || w > 15) {
        InflateEnd(z);
        return kStreamError;
    }
    z->state->wbits = uInt(w);
    z->state->blocks = InflateBlocksNew(z, z->state->nowrap ? nullptr : &Adler32, 1u << w);
    InflateReset(z);
    return kOk;
}

int InflateInit(InflateStream* z) { return InflateInit2(z, kMaxWbits); }

#define NEEDBYTE { if (z->avail_in == 0) return r; r = f; }
#define NEXTBYTE (z->avail_in--, z->total_in++, *z->next_in++)

int Inflate(InflateStream* z, int f) {
    int r;
    uInt b;
    if (!z || !z->state || !z->next_in) return kStreamError;
    f = f == kFinish ? kBufError : kOk;
    r = kBufError;
    while (true) switch (z->state->mode) {
        case METHOD:
            NEEDBYTE
            if (((z->state->method = NEXTBYTE) & 0xf) != kDeflated) {
                z->state->mode = BAD;
                z->msg = "unknown compression method";
                z->state->marker = 5;
                break;
            }
            if ((z->state->method >> 4) + 8 > z->state->wbits) {
                z->state->mode = BAD;
                z->msg = "invalid window size";
                z->state->marker = 5;
                break;
            }
            z->state->mode = FLAG;
            [[fallthrough]];
        case FLAG:
            NEEDBYTE
            b = NEXTBYTE;
            if (((z->state->method << 8) + b) % 31) {
                z->state->mode = BAD;
                z->msg = "incorrect header check";
                z->state->marker = 5;
                break;
            }
            if (!(b & 0x20)) {  // PRESET_DICT
                z->state->mode = BLOCKS;
                break;
            }
            z->state->mode = DICT4;
            [[fallthrough]];
        case DICT4:
            NEEDBYTE
            z->state->check.need = uLong(NEXTBYTE) << 24;
            z->state->mode = DICT3;
            [[fallthrough]];
        case DICT3:
            NEEDBYTE
            z->state->check.need += uLong(NEXTBYTE) << 16;
            z->state->mode = DICT2;
            [[fallthrough]];
        case DICT2:
            NEEDBYTE
            z->state->check.need += uLong(NEXTBYTE) << 8;
            z->state->mode = DICT1;
            [[fallthrough]];
        case DICT1:
            NEEDBYTE
            z->state->check.need += uLong(NEXTBYTE);
            z->adler = uint32_t(z->state->check.need);
            z->state->mode = DICT0;
            return kNeedDict;
        case DICT0:
            z->state->mode = BAD;
            z->msg = "need dictionary";
            z->state->marker = 0;
            return kStreamError;
        case BLOCKS:
            r = InflateBlocks(z->state->blocks, z, r);
            if (r == kDataError) {
                z->state->mode = BAD;
                z->state->marker = 0;
                break;
            }
            if (r == kOk) r = f;
            if (r != kStreamEnd) return r;
            r = f;
            InflateBlocksReset(z->state->blocks, z, &z->state->check.was);
            if (z->state->nowrap) {
                z->state->mode = DONE;
                break;
            }
            z->state->mode = CHECK4;
            [[fallthrough]];
        case CHECK4:
            NEEDBYTE
            z->state->check.need = uLong(NEXTBYTE) << 24;
            z->state->mode = CHECK3;
            [[fallthrough]];
        case CHECK3:
            NEEDBYTE
            z->state->check.need += uLong(NEXTBYTE) << 16;
            z->state->mode = CHECK2;
            [[fallthrough]];
        case CHECK2:
            NEEDBYTE
            z->state->check.need += uLong(NEXTBYTE) << 8;
            z->state->mode = CHECK1;
            [[fallthrough]];
        case CHECK1:
            NEEDBYTE
            z->state->check.need += uLong(NEXTBYTE);
            if (z->state->check.was != z->state->check.need) {
                z->state->mode = BAD;
                z->msg = "incorrect data check";
                z->state->marker = 5;
                break;
            }
            z->state->mode = DONE;
            [[fallthrough]];
        case DONE:
            return kStreamEnd;
        case BAD:
            return kDataError;
        default:
            return kStreamError;
    }
}

#undef NEEDBYTE
#undef NEXTBYTE

// uncompr.c: uncompress.
int Uncompress(uint8_t* dest, uint32_t* destLen, const uint8_t* source, uint32_t sourceLen) {
    InflateStream stream;
    stream.next_in = source;
    stream.avail_in = sourceLen;
    stream.next_out = dest;
    stream.avail_out = *destLen;
    int err = InflateInit(&stream);
    if (err != kOk) return err;
    err = Inflate(&stream, kFinish);
    if (err != kStreamEnd) {
        InflateEnd(&stream);
        return err == kOk ? kBufError : err;
    }
    *destLen = stream.total_out;
    err = InflateEnd(&stream);
    return err;
}

const Huft* FixedLiteralTable() { return FixedCodes().tl; }
const Huft* FixedDistanceTable() { return FixedCodes().td; }

}  // namespace h3::res::zlib
