#include "h3/core/crt.h"

#include <cstdint>
#include <cstring>

namespace h3 {

int Atoi(const char* s) {
    auto space = [](unsigned c) { return c == 0x20 || (c >= 0x09 && c <= 0x0D); };
    const unsigned char* p = reinterpret_cast<const unsigned char*>(s);
    while (space(*p)) ++p;
    unsigned c = *p++;
    const unsigned sign = c;
    if (c == '-' || c == '+') c = *p++;
    uint32_t total = 0;
    while (c >= '0' && c <= '9') {
        total = 10u * total + (c - '0');
        c = *p++;
    }
    return int(sign == '-' ? 0u - total : total);
}

namespace {

// CRT 12-byte long double (_LDOUBLE): u16 xt @0, u32 manlo @2, u32 manhi @6, u16 exp|sign @10 — 80-bit mantissa
// (explicit top bit), exponent bias 0x3fff. The same 12 bytes as three u32: lo @0, med @4, hi @8.
struct Ld12 {
    uint8_t b[12] = {};
    uint16_t U16(int off) const { uint16_t v; std::memcpy(&v, b + off, 2); return v; }
    uint32_t U32(int off) const { uint32_t v; std::memcpy(&v, b + off, 4); return v; }
    void SetU16(int off, uint16_t v) { std::memcpy(b + off, &v, 2); }
    void SetU32(int off, uint32_t v) { std::memcpy(b + off, &v, 4); }
};
constexpr int kXt = 0, kManLo = 2, kManHi = 6, kExp = 10;
constexpr int kLo = 0, kMed = 4, kHi = 8;

// Powers of 10 (tenpow.c): 10^1..10^7, 10^8..10^56, 10^64..10^448, 10^512..10^3584, 10^4096 — byte for byte as in
// the image (ENG 0x690f70 and 0x6910d0, RUS 0x68ff90 and 0x6900f0). Entries with xt >= 0x8000 are rounded up;
// __multtenpow12 decrements their manlo by 1 before multiplying. Values: {xt, manlo, manhi, exp}, relative error in
// parentheses.
struct Pow10 {
    uint16_t xt;
    uint32_t lo, hi;
    uint16_t exp;
};
constexpr Pow10 kPow10Pos[29] = {
    {0x0000, 0x00000000, 0xa0000000, 0x4002},  // 1e1 (0.0e+00)
    {0x0000, 0x00000000, 0xc8000000, 0x4005},  // 1e2 (0.0e+00)
    {0x0000, 0x00000000, 0xfa000000, 0x4008},  // 1e3 (0.0e+00)
    {0x0000, 0x00000000, 0x9c400000, 0x400c},  // 1e4 (0.0e+00)
    {0x0000, 0x00000000, 0xc3500000, 0x400f},  // 1e5 (0.0e+00)
    {0x0000, 0x00000000, 0xf4240000, 0x4012},  // 1e6 (0.0e+00)
    {0x0000, 0x00000000, 0x98968000, 0x4016},  // 1e7 (0.0e+00)
    {0x0000, 0x00000000, 0xbebc2000, 0x4019},  // 1e8 (0.0e+00)
    {0x0000, 0x04000000, 0x8e1bc9bf, 0x4034},  // 1e16 (0.0e+00)
    {0x0000, 0xcceda100, 0xd3c21bce, 0x404e},  // 1e24 (0.0e+00)
    {0xf020, 0x2b70b59e, 0x9dc5ada8, 0x4069},  // 1e32 (8.8e-20)
    {0x5dd0, 0x1ae525fd, 0xeb194f8e, 0x4083},  // 1e40 (3.0e-25)
    {0x9671, 0x0e4395d7, 0xaf298d05, 0x409e},  // 1e48 (7.9e-20)
    {0xbff9, 0x81ed44a0, 0x82818f12, 0x40b9},  // 1e56 (1.1e-19)
    {0x3cbf, 0xffcfa6d5, 0xc2781f49, 0x40d3},  // 1e64 (-4.6e-25)
    {0xc66f, 0x80e98ce0, 0x93ba47c9, 0x41a8},  // 1e128 (9.4e-20)
    {0x85bc, 0x3927556b, 0xe070f78d, 0x427c},  // 1e192 (6.2e-20)
    {0xddbc, 0x9df9de8e, 0xaa7eebfb, 0x4351},  // 1e256 (8.1e-20)
    {0xe6a1, 0xf2cce376, 0x81842f29, 0x4426},  // 1e320 (1.1e-19)
    {0x1028, 0xaef8aa17, 0xc4c5e310, 0x44fa},  // 1e384 (1.7e-28)
    {0xa7eb, 0xebf7f3d4, 0x957a4ae1, 0x45cf},  // 1e448 (9.3e-20)
    {0xcc65, 0xa60e91c7, 0xe319a0ae, 0x46a3},  // 1e512 (6.1e-20)
    {0x650d, 0x81750c17, 0xc9767586, 0x4d48},  // 1e1024 (-2.5e-25)
    {0x4258, 0x3993a7e4, 0xb2b8353b, 0x53ed},  // 1e1536 (3.9e-25)
    {0xa74d, 0xc53d5de5, 0x9e8b3b5d, 0x5a92},  // 1e2048 (8.8e-20)
    {0x5dff, 0x20a1f0a6, 0x8ca554c0, 0x6137},  // 1e2560 (2.8e-25)
    {0xfdd1, 0xd88b5a8b, 0xf9895d25, 0x67db},  // 1e3072 (5.6e-20)
    {0x95aa, 0xbf27f3f8, 0xdd5dc8a2, 0x6e80},  // 1e3584 (6.3e-20)
    {0xc94c, 0x8a20979b, 0xc4605202, 0x7525},  // 1e4096 (7.1e-20)
};
constexpr Pow10 kPow10Neg[29] = {
    {0xcccd, 0xcccccccd, 0xcccccccc, 0x3ffb},  // 1e-1 (6.8e-20)
    {0x3d71, 0x70a3d70a, 0xa3d70a3d, 0x3ff8},  // 1e-2 (4.7e-25)
    {0x645a, 0x8d4fdf3b, 0x83126e97, 0x3ff5},  // 1e-3 (-1.8e-25)
    {0xd3c3, 0xe219652c, 0xd1b71758, 0x3ff1},  // 1e-4 (6.6e-20)
    {0x0fd0, 0x1b478423, 0xa7c5ac47, 0x3fee},  // 1e-5 (6.3e-25)
    {0xa640, 0xaf6c69b6, 0x8637bd05, 0x3feb},  // 1e-6 (1.0e-19)
    {0x3d33, 0xe57a42bc, 0xd6bf94d5, 0x3fe7},  // 1e-7 (4.3e-25)
    {0xfdc2, 0x8461cefd, 0xabcc7711, 0x3fe4},  // 1e-8 (8.1e-20)
    {0x4c2f, 0xc44de15b, 0xe69594be, 0x3fc9},  // 1e-16 (2.4e-25)
    {0xc492, 0x44753b53, 0x9abe14cd, 0x3faf},  // 1e-24 (9.0e-20)
    {0x67de, 0x453994ba, 0xcfb11ead, 0x3f94},  // 1e-32 (-9.9e-26)
    {0x2324, 0xbabce2c6, 0x8b61313b, 0x3f7a},  // 1e-40 (5.0e-25)
    {0x5561, 0xb17ec159, 0xbb127c53, 0x3f5f},  // 1e-48 (2.8e-25)
    {0xeed7, 0xbe068d2f, 0xfb158592, 0x3f44},  // 1e-56 (5.5e-20)
    {0x3f24, 0xa539e9a5, 0xa87fea27, 0x3f2a},  // 1e-64 (5.1e-25)
    {0xac7d, 0x64bce4a1, 0xddd0467c, 0x3e55},  // 1e-128 (6.3e-20)
    {0x7b63, 0x5423cc06, 0x91ff8377, 0x3d81},  // 1e-192 (-3.8e-26)
    {0xfa91, 0x637a193a, 0xc0314325, 0x3cac},  // 1e-256 (7.2e-20)
    {0x8921, 0x478238d1, 0xfd00b897, 0x3bd7},  // 1e-320 (5.5e-20)
    {0x88dc, 0xb11b0858, 0xa686e3e8, 0x3b03},  // 1e-384 (8.3e-20)
    {0x84c6, 0xb6074245, 0xdb377599, 0x3a2e},  // 1e-448 (6.3e-20)
    {0x7133, 0xdb23d21c, 0x9049ee32, 0x395a},  // 1e-512 (2.6e-25)
    {0x87a6, 0xda57c0be, 0xa2a682a5, 0x32b5},  // 1e-1024 (8.5e-20)
    {0x68e2, 0x52a711b2, 0xb759449f, 0x2c10},  // 1e-1536 (9.3e-26)
    {0x4925, 0x34362de4, 0xceae534f, 0x256b},  // 1e-2048 (-7.5e-26)
    {0x598f, 0xdec0a404, 0xe8fb7dc2, 0x1ec6},  // 1e-2560 (6.9e-26)
    {0xe79e, 0x91575a88, 0x8350bf3c, 0x1822},  // 1e-3072 (1.1e-19)
    {0x4b4e, 0x83fd6265, 0x9406af8f, 0x117d},  // 1e-3584 (1.6e-25)
    {0x2de4, 0xd2ce9fde, 0xa6dd04c8, 0x0ad8},  // 1e-4096 (6.3e-25)
};

// __addl: sum and carry.
bool AddL(uint32_t x, uint32_t y, uint32_t* sum) {
    const uint32_t r = x + y;
    *sum = r;
    return r < x || r < y;
}

// __add_12: 96-bit addition (the carry out of hi is lost).
void Add12(Ld12& x, const Ld12& y) {
    uint32_t lo = x.U32(kLo), med = x.U32(kMed), hi = x.U32(kHi);
    if (AddL(lo, y.U32(kLo), &lo) && AddL(med, 1, &med)) ++hi;
    if (AddL(med, y.U32(kMed), &med)) ++hi;
    AddL(hi, y.U32(kHi), &hi);
    x.SetU32(kLo, lo);
    x.SetU32(kMed, med);
    x.SetU32(kHi, hi);
}

void Shl12(Ld12& x) {
    const uint32_t lo = x.U32(kLo), med = x.U32(kMed), hi = x.U32(kHi);
    x.SetU32(kLo, lo << 1);
    x.SetU32(kMed, med << 1 | lo >> 31);
    x.SetU32(kHi, hi << 1 | med >> 31);
}

void Shr12(Ld12& x) {
    const uint32_t lo = x.U32(kLo), med = x.U32(kMed), hi = x.U32(kHi);
    x.SetU32(kMed, med >> 1 | hi << 31);
    x.SetU32(kHi, hi >> 1);
    x.SetU32(kLo, lo >> 1 | med << 31);
}

// __mtold12: decimal digits (values 0..10, see the rounding of the 24th digit) -> 96-bit integer -> normalized so
// that bit 79 becomes the top bit; the exponent is written over the upper 16 bits.
void Mtold12(const signed char* man, unsigned len, Ld12& ld) {
    uint16_t expn = 0x3ffe + 80;
    ld = Ld12();
    for (; len > 0; --len, ++man) {
        Ld12 tmp = ld;
        Shl12(ld);
        Shl12(ld);
        Add12(ld, tmp);
        Shl12(ld);  // * 10
        tmp = Ld12();
        tmp.SetU32(kLo, uint32_t(int32_t(*man)));
        Add12(ld, tmp);
    }
    while (ld.U32(kHi) == 0) {
        const uint32_t lo = ld.U32(kLo), med = ld.U32(kMed);
        ld.SetU32(kHi, med >> 16);
        ld.SetU32(kMed, med << 16 | lo >> 16);
        ld.SetU32(kLo, lo << 16);
        expn = uint16_t(expn - 16);
    }
    while ((ld.U32(kHi) & 0x8000) == 0) {
        Shl12(ld);
        --expn;
    }
    ld.SetU16(kExp, expn);
}

void PutInf(Ld12& x, uint16_t sign) {
    x.SetU32(kLo, 0);
    x.SetU32(kMed, 0);
    x.SetU32(kHi, sign ? 0xffff8000u : 0x7fff8000u);
}

void PutZero(Ld12& x) { x = Ld12(); }

bool IsZero12(const Ld12& x) { return (x.U32(kHi) & 0x7fffffff) == 0 && x.U32(kMed) == 0 && x.U32(kLo) == 0; }

// ___ld12mul: x *= y. Product of 16-bit parts (only the upper 5x5 triangle), rounding to nearest
// by xt (> 0x8000, or exactly 0x8000 when the low bit of manlo is odd).
void Ld12Mul(Ld12& x, const Ld12& y) {
    uint16_t expx = x.U16(kExp), expy = y.U16(kExp);
    const uint16_t sign = (expx ^ expy) & 0x8000;
    expx &= 0x7fff;
    expy &= 0x7fff;
    uint16_t expsum = uint16_t(expx + expy);
    if (expx >= 0x7fff || expy >= 0x7fff || expsum > 0x7fff + 0x3ffe) {
        PutInf(x, sign);
        return;
    }
    if (expsum <= 0x3ffe - 63) {
        PutZero(x);
        return;
    }
    if (expx == 0) {
        ++expsum;  // denormal
        if (IsZero12(x)) {
            x.SetU16(kExp, 0);
            return;
        }
    }
    if (expy == 0) {
        ++expsum;
        if (IsZero12(y)) {
            PutZero(x);
            return;
        }
    }
    Ld12 t;
    int roffs = 0;
    for (int i = 0; i < 5; ++i) {
        int poffs = i << 1, qoffs = 8;
        for (int j = 5 - i; j > 0; --j) {
            const uint32_t prod = uint32_t(x.U16(poffs)) * uint32_t(y.U16(qoffs));
            uint32_t r = t.U32(roffs);
            const bool carry = AddL(r, prod, &r);
            t.SetU32(roffs, r);
            if (carry) t.SetU16(roffs + 4, uint16_t(t.U16(roffs + 4) + 1));
            poffs += 2;
            qoffs -= 2;
        }
        roffs += 2;
    }
    expsum = uint16_t(expsum - 0x3ffe);
    while (int16_t(expsum) > 0 && (t.U32(kHi) & 0x80000000u) == 0) {
        Shl12(t);
        --expsum;
    }
    if (int16_t(expsum) <= 0) {
        --expsum;
        int sticky = 0;
        while (int16_t(expsum) < 0) {
            if (t.U16(kXt) & 1) ++sticky;
            Shr12(t);
            ++expsum;
        }
        if (sticky) t.SetU16(kXt, uint16_t(t.U16(kXt) | 1));
    }
    if (t.U16(kXt) > 0x8000 || (t.U32(kLo) & 0x1ffff) == 0x18000) {
        if (t.U32(kManLo) == 0xffffffffu) {
            t.SetU32(kManLo, 0);
            if (t.U32(kManHi) == 0xffffffffu) {
                t.SetU32(kManHi, 0);
                if (t.U16(kExp) == 0xffff) {
                    t.SetU16(kExp, 0x8000);
                    ++expsum;
                } else {
                    t.SetU16(kExp, uint16_t(t.U16(kExp) + 1));
                }
            } else {
                t.SetU32(kManHi, t.U32(kManHi) + 1);
            }
        } else {
            t.SetU32(kManLo, t.U32(kManLo) + 1);
        }
    }
    if (expsum >= 0x7fff) {
        PutInf(x, sign);
        return;
    }
    x.SetU16(kXt, t.U16(2));
    x.SetU32(kManLo, t.U32(kMed));
    x.SetU32(kManHi, t.U32(kHi));
    x.SetU16(kExp, uint16_t(expsum | sign));
}

// __multtenpow12: x *= 10^pow by the octal digits of pow. Without mult12, xt is zeroed (mantissa truncated to 64 bits).
void MultTenPow12(Ld12& x, int pow, bool mult12) {
    if (pow == 0) return;
    const Pow10* table = kPow10Pos;
    if (pow < 0) {
        pow = -pow;
        table = kPow10Neg;
    }
    if (!mult12) x.SetU16(kXt, 0);
    for (int group = 0; pow; ++group) {
        const int last3 = pow & 7;
        pow >>= 3;
        if (last3 == 0) continue;
        const Pow10& p = table[group * 7 + last3 - 1];
        Ld12 y;
        y.SetU16(kXt, p.xt);
        y.SetU32(kManLo, p.xt >= 0x8000 ? p.lo - 1 : p.lo);  // "undo the rounding"
        y.SetU32(kManHi, p.hi);
        y.SetU16(kExp, p.exp);
        Ld12Mul(x, y);
    }
}

enum : unsigned { kSldUnderflow = 1, kSldOverflow = 2, kSldNoDigits = 4 };

// __strgtold12(pld, &end, str, mult12 = 0, scale = 0, decpt = 0, implicit_E = 0) — as _fltin2 (atof) calls it.
// Separator is *__decimal_point ('.'), isdigit uses the ctype table of the "C" locale.
unsigned Strgtold12(Ld12& out, const char* str) {
    enum State { kInit, kEat0L, kSignM, kGetL, kGetR, kPoint, kE, kSignE, kEat0E, kGetE, kEnd, kEImplicit };
    constexpr unsigned kMaxManLen = 24;  // LD_MAX_MAN_LEN
    constexpr int kTMax10 = 5200, kTMin10 = -5200;
    auto nzdigit = [](signed char c) { return c > '0' && c <= '9'; };
    auto digit = [](signed char c) { return c >= '0' && c <= '9'; };

    signed char buf[kMaxManLen + 1] = {};
    signed char* manp = buf;
    uint16_t manSign = 0;
    int expSign = 1;
    unsigned manlen = 0;
    bool foundDigit = false, foundDecpoint = false, foundExponent = false, overflow = false, underflow = false;
    int pow = 0, expAdj = 0;
    unsigned flags = 0;
    State state = kInit;
    const signed char* p = reinterpret_cast<const signed char*>(str);
    const signed char* savedp;
    for (savedp = p; *p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'; ++p) {
    }
    signed char c;
    while (state != kEnd) {
        c = *p++;
        switch (state) {
        case kInit:
            if (nzdigit(c)) {
                state = kGetL;
                --p;
            } else if (c == '.') {
                state = kPoint;
            } else if (c == '0') {
                state = kEat0L;
            } else if (c == '+') {
                state = kSignM;
                manSign = 0;
            } else if (c == '-') {
                state = kSignM;
                manSign = 0x8000;
            } else {
                state = kEnd;
                --p;
            }
            break;
        case kEat0L:
            foundDigit = true;
            if (nzdigit(c)) {
                state = kGetL;
                --p;
            } else if (c == '.') {
                state = kGetR;
            } else if (c == '0') {
                state = kEat0L;
            } else if (c == 'E' || c == 'e' || c == 'D' || c == 'd') {
                state = kE;
            } else if (c == '+' || c == '-') {
                --p;
                state = kEImplicit;
            } else {
                state = kEnd;
                --p;
            }
            break;
        case kSignM:
            if (nzdigit(c)) {
                state = kGetL;
                --p;
            } else if (c == '.') {
                state = kPoint;
            } else if (c == '0') {
                state = kEat0L;
            } else {
                state = kEnd;
                p = savedp;
            }
            break;
        case kGetL:
            foundDigit = true;
            for (; digit(c); c = *p++) {
                if (manlen < kMaxManLen + 1) {
                    ++manlen;
                    *manp++ = static_cast<signed char>(c - '0');
                } else {
                    ++expAdj;
                }
            }
            if (c == '.') {
                state = kGetR;
            } else if (c == 'E' || c == 'e' || c == 'D' || c == 'd') {
                state = kE;
            } else if (c == '+' || c == '-') {
                --p;
                state = kEImplicit;
            } else {
                state = kEnd;
                --p;
            }
            break;
        case kGetR:
            foundDigit = true;
            foundDecpoint = true;
            if (manlen == 0)
                for (; c == '0'; c = *p++) --expAdj;
            for (; digit(c); c = *p++) {
                if (manlen < kMaxManLen + 1) {
                    ++manlen;
                    *manp++ = static_cast<signed char>(c - '0');
                    --expAdj;
                }
            }
            if (c == 'E' || c == 'e' || c == 'D' || c == 'd') {
                state = kE;
            } else if (c == '+' || c == '-') {
                --p;
                state = kEImplicit;
            } else {
                state = kEnd;
                --p;
            }
            break;
        case kPoint:
            foundDecpoint = true;
            if (digit(c)) {
                state = kGetR;
                --p;
            } else {
                state = kEnd;
                p = savedp;
            }
            break;
        case kE:
            savedp = p - 2;  // character before 'E'
            if (nzdigit(c)) {
                state = kGetE;
                --p;
            } else if (c == '0') {
                state = kEat0E;
            } else if (c == '-' || c == '+') {
                if (c == '-') expSign = -1;
                state = kSignE;
            } else {
                state = kEnd;
                p = savedp;
            }
            break;
        case kEat0E:
            foundExponent = true;
            for (; c == '0'; c = *p++) {
            }
            if (nzdigit(c)) {
                state = kGetE;
                --p;
            } else {
                state = kEnd;
                --p;
            }
            break;
        case kSignE:
            if (nzdigit(c)) {
                state = kGetE;
                --p;
            } else if (c == '0') {
                state = kEat0E;
            } else {
                state = kEnd;
                p = savedp;
            }
            break;
        case kGetE: {
            foundExponent = true;
            long longpow = 0;
            for (; digit(c); c = *p++) {
                longpow = longpow * 10 + (c - '0');
                if (longpow > kTMax10) {
                    longpow = kTMax10 + 1;  // guaranteed overflow
                    break;
                }
            }
            pow = int(longpow);
            for (; digit(c); c = *p++) {
            }
            state = kEnd;
            --p;
            break;
        }
        case kEImplicit:  // implicit_E == 0
            state = kEnd;
            --p;
            break;
        case kEnd:
            break;
        }
    }

    uint16_t xt = 0, uexp = 0;
    uint32_t ul0 = 0, ul1 = 0;
    if (foundDigit) {
        if (manlen > kMaxManLen) {
            // "Rounding" of the 24th digit by itself (no carry: the digit may become 10); the 25th is dropped.
            if (buf[kMaxManLen - 1] >= 5) ++buf[kMaxManLen - 1];
            manlen = kMaxManLen;
            --manp;
            ++expAdj;
        }
        if (manlen > 0) {
            for (--manp; *manp == 0; --manp) {  // trailing zeros
                --manlen;
                ++expAdj;
            }
            Ld12 tmp;
            Mtold12(buf, manlen, tmp);
            if (expSign < 0) pow = -pow;
            pow += expAdj;  // scale and decpt = 0
            if (pow > kTMax10)
                overflow = true;
            else if (pow < kTMin10)
                underflow = true;
            else
                MultTenPow12(tmp, pow, false);
            xt = tmp.U16(kXt);
            ul0 = tmp.U32(kManLo);
            ul1 = tmp.U32(kManHi);
            uexp = tmp.U16(kExp);
        }
    }
    if (!foundDigit) {
        xt = 0;
        ul0 = ul1 = uexp = 0;
        flags |= kSldNoDigits;
    } else if (overflow) {
        xt = 0;
        ul0 = 0;
        ul1 = 0x80000000u;
        uexp = 0x7fff;
        flags |= kSldOverflow;
    } else if (underflow) {
        xt = 0;
        ul0 = ul1 = uexp = 0;
        flags |= kSldUnderflow;
    }
    out.SetU16(kXt, xt);
    out.SetU32(kManLo, ul0);
    out.SetU32(kManHi, ul1);
    out.SetU16(kExp, uint16_t(uexp | manSign));
    return flags;
}

// _ld12cvt mantissa (intrncvt.c): man[0] is the most significant word, bit 0 is the top bit of man[0].
bool ZeroTail(const uint32_t* man, int nbit) {
    // Checks the bits after nbit (not bit nbit itself): RoundMan(prec) calls ZeroTail(prec + 1), so bit prec + 1
    // does not take part in the "tie".
    const int nl = nbit / 32;
    const int nb = 31 - nbit % 32;
    if (man[nl] & ~(0xffffffffu << nb)) return false;
    for (int i = nl + 1; i < 3; ++i)
        if (man[i]) return false;
    return true;
}

bool IncMan(uint32_t* man, int nbit) {
    int nl = nbit / 32;
    const int nb = 31 - nbit % 32;
    bool carry = AddL(man[nl], 1u << nb, &man[nl]);
    for (--nl; nl >= 0 && carry; --nl) carry = AddL(man[nl], 1, &man[nl]);
    return carry;
}

// Rounding to precision bits: up only if bit precision is set and the tail after precision + 1 is non-zero
// (an exact half rounds down). Bit precision remains after masking.
bool RoundMan(uint32_t* man, int precision) {
    const int nl = precision / 32;
    const int nb = 31 - precision % 32;
    bool ret = false;
    if ((man[nl] & (1u << nb)) && !ZeroTail(man, precision + 1)) ret = IncMan(man, precision - 1);
    man[nl] &= 0xffffffffu << nb;
    for (int i = nl + 1; i < 3; ++i) man[i] = 0;
    return ret;
}

void ShrMan(uint32_t* man, int n) {
    const int nl = n / 32, nb = n % 32;
    uint32_t carry = 0;
    for (int i = 0; i < 3; ++i) {
        const uint32_t v = man[i];
        man[i] = v >> nb | carry;
        carry = (v & ~(0xffffffffu << nb)) << ((32 - nb) & 31);
    }
    for (int i = 2; i >= 0; --i) man[i] = i < nl ? 0 : man[i - nl];
}

// _ld12tod -> _ld12cvt with DoubleFormat {max_exp 1024, min_exp -1023, precision 53, exp_width 11, 64, bias 1023}.
double Ld12ToDouble(const Ld12& ld) {
    constexpr int kMaxExp = 1024, kMinExp = -1023, kPrecision = 53, kExpWidth = 11, kBias = 1023;
    const uint16_t e = ld.U16(kExp);
    int exponent = int(e & 0x7fff) - 0x3fff;
    uint32_t man[3] = {ld.U32(kManHi), ld.U32(kManLo), uint32_t(ld.U16(kXt)) << 16};
    uint32_t bexp = 0;
    if (exponent == -0x3fff) {
        if (man[0] | man[1] | man[2]) man[0] = man[1] = man[2] = 0;  // long double denormal -> 0
    } else {
        uint32_t saved[3] = {man[0], man[1], man[2]};
        if (RoundMan(man, kPrecision)) ++exponent;
        if (exponent < kMinExp - kPrecision) {
            man[0] = man[1] = man[2] = 0;
        } else if (exponent <= kMinExp) {
            // Denormal: shift the original mantissa, round again to 53 bits from the start, then shift by 12 —
            // the lowest of the 53 bits is cut off without rounding.
            std::memcpy(man, saved, sizeof(man));
            ShrMan(man, kMinExp - exponent);
            RoundMan(man, kPrecision);
            ShrMan(man, kExpWidth + 1);
        } else if (exponent >= kMaxExp) {
            man[0] = 0x80000000u;
            man[1] = man[2] = 0;
            ShrMan(man, kExpWidth);
            bexp = uint32_t(kMaxExp + kBias);
        } else {
            man[0] &= 0x7fffffffu;
            bexp = uint32_t(exponent + kBias);
            ShrMan(man, kExpWidth);
        }
    }
    const uint32_t msw = man[0] | bexp << (31 - kExpWidth) | ((e & 0x8000) ? 0x80000000u : 0u);
    const uint64_t bits = uint64_t(msw) << 32 | man[1];
    double d;
    std::memcpy(&d, &bits, sizeof(d));
    return d;
}

}  // namespace

double Atof(const char* s) {
    auto space = [](unsigned c) { return c == 0x20 || (c >= 0x09 && c <= 0x0D); };  // ctype _SPACE, "C" locale
    const unsigned char* p = reinterpret_cast<const unsigned char*>(s);
    while (space(*p)) ++p;
    Ld12 ld;
    if (Strgtold12(ld, reinterpret_cast<const char*>(p)) & kSldNoDigits) return 0.0;  // _fltin2: +0.0
    return Ld12ToDouble(ld);
}

int32_t Ftol(double x) {
    if (!(x >= -9223372036854775808.0 && x < 9223372036854775808.0)) return 0;  // NaN, outside int64
    return int32_t(uint32_t(uint64_t(int64_t(x))));
}

}  // namespace h3
